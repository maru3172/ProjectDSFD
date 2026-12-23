using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;

public static class ProjectAiTimingReport
{
    private sealed class Span
    {
        public string Timer;
        public double Start;
        public double End;
        public double Duration;
    }

    public sealed class Row
    {
        public string Case { get; set; }
        public string Timer { get; set; }
        public int Samples { get; set; }
        public double MedianMicroseconds { get; set; }
        public double P95Microseconds { get; set; }
        public double InclusiveMsPerSecond { get; set; }
        public double WindowStartSeconds { get; set; }
        public double WindowSeconds { get; set; }
    }

    private static double Parse(string text)
    {
        return double.Parse(text, CultureInfo.InvariantCulture);
    }

    private static List<Span> Union(IEnumerable<Span> spans)
    {
        var merged = new List<Span>();
        foreach (var span in spans.OrderBy(x => x.Start))
        {
            if (merged.Count == 0 || merged[merged.Count - 1].End < span.Start)
                merged.Add(new Span { Start = span.Start, End = span.End });
            else
                merged[merged.Count - 1].End = Math.Max(merged[merged.Count - 1].End, span.End);
        }
        return merged;
    }

    private static double Intersection(List<Span> first, List<Span> second)
    {
        double duration = 0;
        int a = 0, b = 0;
        while (a < first.Count && b < second.Count)
        {
            var i = first[a];
            var j = second[b];
            duration += Math.Max(0, Math.Min(i.End, j.End) - Math.Max(i.Start, j.Start));
            if (i.End <= j.End) ++a;
            else ++b;
        }
        return duration;
    }

    private static double Percentile(double[] sorted, double fraction)
    {
        return sorted[Math.Max(0, (int)Math.Ceiling(sorted.Length * fraction) - 1)];
    }

    public static Row[] Analyze(string path, string caseName, string mannequinTimer)
    {
        const double warmup = 3;
        const double window = 10;
        const string partnerPrefix = "ProjectAI_Partner";
        var rows = new List<Span>();
        foreach (string line in File.ReadLines(path).Skip(1))
        {
            string[] fields = line.Split(',');
            if (fields.Length != 6 || fields[0] != "GameThread") continue;
            string timer = fields[1];
            if (timer != mannequinTimer && !timer.StartsWith(partnerPrefix, StringComparison.Ordinal)) continue;
            double start = Parse(fields[2]), end = Parse(fields[3]), duration = Parse(fields[4]);
            if (end < start || duration < 0) throw new InvalidDataException("Negative event duration: " + path);
            rows.Add(new Span { Timer = timer, Start = start, End = end, Duration = duration });
        }
        var mannequin = rows.Where(x => x.Timer == mannequinTimer).ToArray();
        var partner = rows.Where(x => x.Timer.StartsWith(partnerPrefix, StringComparison.Ordinal)).ToArray();
        if (mannequin.Length == 0 || partner.Length == 0)
            throw new InvalidDataException("Missing mannequin or partner traces: " + path);
        double startOfWindow = Math.Max(mannequin.Min(x => x.Start), partner.Min(x => x.Start)) + warmup;
        double endOfWindow = startOfWindow + window;
        if (mannequin.Max(x => x.End) < endOfWindow || partner.Max(x => x.End) < endOfWindow)
            throw new InvalidDataException("Timing window shorter than ten seconds: " + path);

        var active = rows.Where(x => x.Start >= startOfWindow && x.End <= endOfWindow).ToArray();
        var result = new List<Row>();
        foreach (var group in active.GroupBy(x => x.Timer).OrderBy(x => x.Key))
        {
            var ordered = group.Select(x => x.Duration).OrderBy(x => x).ToArray();
            result.Add(new Row
            {
                Case = caseName, Timer = group.Key, Samples = ordered.Length, WindowStartSeconds = startOfWindow,
                WindowSeconds = window, MedianMicroseconds = Percentile(ordered, 0.50) * 1000000,
                P95Microseconds = Percentile(ordered, 0.95) * 1000000,
                InclusiveMsPerSecond = ordered.Sum() * 1000 / window
            });
        }
        var mannUnion = Union(active.Where(x => x.Timer == mannequinTimer));
        var partnerUnion = Union(active.Where(x => x.Timer.StartsWith(partnerPrefix, StringComparison.Ordinal)));
        result.Add(new Row
        {
            Case = caseName, Timer = "MannequinScopesMinusPartnerOverlap", WindowStartSeconds = startOfWindow, WindowSeconds = window,
            InclusiveMsPerSecond = Math.Max(0, mannUnion.Sum(x => x.End - x.Start) - Intersection(mannUnion, partnerUnion)) * 1000 / window
        });
        result.Add(new Row
        {
            Case = caseName, Timer = "PartnerScopesUnion", WindowStartSeconds = startOfWindow, WindowSeconds = window,
            InclusiveMsPerSecond = partnerUnion.Sum(x => x.End - x.Start) * 1000 / window
        });
        return result.ToArray();
    }
}
