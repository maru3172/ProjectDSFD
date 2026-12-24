import csv
from bisect import bisect_right
from pathlib import Path
from statistics import fmean, median, quantiles, stdev

folder = Path(__file__).parent

def describe(label, category, durations):
    return {
        "Capture": label,
        "MetricGroup": category,
        "Count": len(durations),
        "MeanMs": f"{fmean(durations):.6f}",
        "StdevMs": f"{stdev(durations):.6f}",
        "MedianMs": f"{median(durations):.6f}",
        "P95Ms": f"{quantiles(durations, n=100, method='inclusive')[94]:.6f}",
    }

def merged_duration(intervals):
    spans = []
    for start, end in sorted(intervals):
        if not spans or start > spans[-1][1]:
            spans.append([start, end])
        else:
            spans[-1][1] = max(spans[-1][1], end)
    return sum(end - start for start, end in spans) * 1000.0

def summarize(label):
    with (folder / f"{label}-frame-fire.csv").open(newline="") as data:
        events = list(csv.DictReader(data))
    frames = sorted(
        (float(event["StartTime"]), float(event["EndTime"]))
        for event in events if event["TimerName"] == "FEngineLoop::Tick"
    )
    actor_scopes = sorted(
        (float(event["StartTime"]), float(event["EndTime"]))
        for event in events if event["TimerName"] == "ProjectPlaygroundFire"
    )
    starts = [start for start, _ in frames]
    actor_scopes_by_frame = {}
    for start, end in actor_scopes:
        index = max(0, bisect_right(starts, start) - 1)
        while index < len(frames) and frames[index][0] < end:
            frame_start, frame_end = frames[index]
            if frame_end > start:
                actor_scopes_by_frame.setdefault(index, []).append(
                    (max(start, frame_start), min(end, frame_end))
                )
            index += 1

    frame_times = [(end - start) * 1000.0 for start, end in frames]
    print(f"{label}: {len(frames)} loop ticks, {len(actor_scopes)} actor scopes, "
          f"{len(actor_scopes_by_frame)} overlapping frames")
    rows = [describe(label, "AllEngineLoopTicks", frame_times)]
    if actor_scopes_by_frame:
        overlap_times = [frame_times[index] for index in actor_scopes_by_frame]
        actor_times = [merged_duration(scopes) for scopes in actor_scopes_by_frame.values()]
        rows.append(describe(label, "EngineLoopTicksWithFireActorScope", overlap_times))
        rows.append(describe(label, "FireActorScopeUnionPerActiveFrame", actor_times))
    return rows

rows = summarize("Baseline") + summarize("Combined")
with (folder / "summary.csv").open("w", newline="") as output:
    writer = csv.DictWriter(output, fieldnames=list(rows[0]))
    writer.writeheader()
    writer.writerows(rows)
