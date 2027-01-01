// Summarize PartnerMetricsBot.csv per mode: runs, survival, cover, separations, deaths, duration.
const fs = require('fs');
const text = fs.readFileSync(process.argv[2], 'utf8').replace(/^﻿/, '');
const [head, ...lines] = text.trim().split(/\r?\n/);
const cols = head.split(',');
const rows = lines.map(l => Object.fromEntries(l.split(',').map((v, i) => [cols[i], isNaN(+v) ? v : +v])))
  .filter(r => r.ModeSwitches === 0);
const mean = a => a.reduce((s, x) => s + x, 0) / a.length;
const sd = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1));
const se = a => sd(a) / Math.sqrt(a.length);
const out = {};
for (const mode of ['SimpleFollow', 'Reactive']) {
  const r = rows.filter(x => x.StartMode === mode);
  const done = r.filter(x => x.Result !== 'Quit' && x.Result !== 'Timeout');
  const esc = done.filter(x => x.Result === 'Escaped').length;
  const p = esc / done.length;
  const blind = r.reduce((s, x) => s + x.BlindThreatSec, 0), cov = r.reduce((s, x) => s + x.CoveredSec, 0);
  const perRunCover = r.filter(x => x.BlindThreatSec > 0).map(x => 100 * x.CoveredSec / x.BlindThreatSec);
  out[mode] = {
    runs: r.length, finished: done.length, timeouts: r.filter(x => x.Result === 'Timeout').length,
    survival: (100 * p).toFixed(1), survivalSE: (100 * Math.sqrt(p * (1 - p) / done.length)).toFixed(1),
    coverPooled: (100 * cov / blind).toFixed(1), coverRunMean: mean(perRunCover).toFixed(1), coverRunSE: se(perRunCover).toFixed(1),
    blindSecMean: mean(r.map(x => x.BlindThreatSec)).toFixed(1), coveredSecMean: mean(r.map(x => x.CoveredSec)).toFixed(1),
    separations: mean(r.map(x => x.SeparationCount)).toFixed(2), separationsSE: se(r.map(x => x.SeparationCount)).toFixed(2),
    separatedSec: mean(r.map(x => x.SeparatedSec)).toFixed(1),
    deathsLost: mean(r.map(x => x.DeathsLost)).toFixed(2), deathsLostSE: se(r.map(x => x.DeathsLost)).toFixed(2),
    duration: mean(r.map(x => x.DurationSec)).toFixed(1), durationSE: se(r.map(x => x.DurationSec)).toFixed(1),
  };
}
// Difference significance (Welch t) for per-run cover and deaths lost, two-proportion z for survival.
const pick = (m, k) => rows.filter(x => x.StartMode === m).map(k);
const welch = (a, b) => (mean(a) - mean(b)) / Math.sqrt(sd(a) ** 2 / a.length + sd(b) ** 2 / b.length);
const cr = x => x.BlindThreatSec > 0 ? 100 * x.CoveredSec / x.BlindThreatSec : null;
const ca = pick('Reactive', cr).filter(v => v !== null), cb = pick('SimpleFollow', cr).filter(v => v !== null);
out.tCoverReactiveMinusSimple = welch(ca, cb).toFixed(2);
out.tDeathsReactiveMinusSimple = welch(pick('Reactive', x => x.DeathsLost), pick('SimpleFollow', x => x.DeathsLost)).toFixed(2);
out.tSeparationsReactiveMinusSimple = welch(pick('Reactive', x => x.SeparationCount), pick('SimpleFollow', x => x.SeparationCount)).toFixed(2);
const s = m => { const d = rows.filter(x => x.StartMode === m && x.Result !== 'Quit' && x.Result !== 'Timeout'); return [d.filter(x => x.Result === 'Escaped').length, d.length]; };
const [e1, n1] = s('Reactive'), [e2, n2] = s('SimpleFollow'), pp = (e1 + e2) / (n1 + n2);
out.zSurvivalReactiveMinusSimple = ((e1 / n1 - e2 / n2) / Math.sqrt(pp * (1 - pp) * (1 / n1 + 1 / n2))).toFixed(2);
console.log(JSON.stringify(out, null, 1));
