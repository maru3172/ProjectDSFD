// Durable per-run export (12-18): every [SingleSim] field + bot + derived columns; partner runs also get the partner-CSV fields.
const fs = require('fs'), path = require('path');
const [tmp, outDir, partnerCsv] = process.argv.slice(2);
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => { const r = {}; for (const m of l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)) r[m[1]] = m[2]; return r; });
const clamp = x => Math.max(0, Math.min(1, x));
const outcome = r => r.Result === 'Escaped' ? (+r.Catches === 0 ? 'EscapedClean' : 'EscapedAfterCatch') : r.Result === 'Timeout' ? 'Timeout' : 'CaughtGameOver';
const derived = r => { const sp = clamp((+r.Surround - 1) / 3), pp = clamp(+r.Pressure / 60); return { Outcome: outcome(r), Score: r.Result === 'Escaped' ? 1 : 0, LivesLost: Math.min(+r.Catches, 3), LivesOut: +r.Catches >= 3 ? 1 : 0, SurroundPart: sp.toFixed(3), PressurePart: pp.toFixed(3), EncirclementIndex: (100 * (0.7 * sp + 0.3 * pp)).toFixed(1) }; };
const pcsv = (() => { const L = fs.readFileSync(partnerCsv, 'utf8').replace(/^\uFEFF/, '').trim().split(/\r?\n/), c = L[0].split(','); return L.slice(1).map(l => Object.fromEntries(l.split(',').map((v, i) => [c[i], v]))); })();
const sets = [
  // name, dir, bot, route list with log prefixes, partner join window
  { name: 'Bot_Chase120_ShutterLong_2026-12-18', dir: 'chase', bot: 'LookBack', files: ['long_astar', 'long_twostage'] },
  { name: 'Bot_Chase120_ShutterShort_2026-12-18', dir: 'chase', bot: 'LookBack', files: ['short_astar', 'short_twostage'] },
  { name: 'Bot_Chase120_ShutterLong_NoLookBack_2026-12-18', dir: 'chase_nl', bot: 'NoLookBack', files: ['long_astar', 'long_twostage'] },
  { name: 'Bot_Chase120_ShutterShort_NoLookBack_2026-12-18', dir: 'chase_nl', bot: 'NoLookBack', files: ['short_astar', 'short_twostage'] },
  { name: 'Bot_ChaseDiag30_Shutter_2026-12-18', dir: 'chase_diag', bot: 'LookBack', files: ['short_astar', 'short_twostage', 'long_astar', 'long_twostage'] },
  { name: 'Bot_ChaseTestA30_Shutter_2026-12-18', dir: 'chase_testA', bot: 'LookBack', files: ['short_twostage', 'long_twostage'] },
  { name: 'Bot_ChaseTestB30_Shutter_2026-12-18', dir: 'chase_testB', bot: 'LookBack', files: ['short_twostage', 'long_twostage'] },
  { name: 'Bot_Partner120_ShutterLong_2026-12-17', dir: 'p120', bot: 'LookBack', files: ['long_simple', 'long_reactive'], since: '2026-12-17 22:36:06', until: '2026-12-17 23:16', stage: 0 },
  { name: 'Bot_Partner120_ShutterShort_2026-12-17', dir: 'p120', bot: 'LookBack', files: ['short_simple', 'short_reactive'], since: '2026-12-17 22:36:06', until: '2026-12-17 23:16', stage: 1 },
  { name: 'Bot_Partner120_ShutterLong_NoLookBack_2026-12-17', dir: 'p120nl', bot: 'NoLookBack', files: ['long_simple', 'long_reactive'], since: '2026-12-17 23:50:12', until: '2026-12-18 00:33', stage: 0 },
  { name: 'Bot_Partner120_ShutterShort_NoLookBack_2026-12-17', dir: 'p120nl', bot: 'NoLookBack', files: ['short_simple', 'short_reactive'], since: '2026-12-17 23:50:12', until: '2026-12-18 00:33', stage: 1 },
  { name: 'Bot_PartnerTS120_ShutterLong_2026-12-18', dir: 'p120ts/lb', bot: 'LookBack', files: ['long_simple', 'long_reactive'] },
  { name: 'Bot_PartnerTS120_ShutterShort_2026-12-18', dir: 'p120ts/lb', bot: 'LookBack', files: ['short_simple', 'short_reactive'] },
  { name: 'Bot_PartnerTS120_ShutterLong_NoLookBack_2026-12-18', dir: 'p120ts/nl', bot: 'NoLookBack', files: ['long_simple', 'long_reactive'] },
  { name: 'Bot_PartnerTS120_ShutterShort_NoLookBack_2026-12-18', dir: 'p120ts/nl', bot: 'NoLookBack', files: ['short_simple', 'short_reactive'] },
  { name: 'Bot_PartnerTSPilot_Sight2000_ShutterShort_2026-12-18', dir: 'p120ts2/pilot', bot: 'LookBack', files: ['short_Simple', 'short_Reactive'] },
  { name: 'Bot_PartnerTS120_Sight2000_ShutterLong_2026-12-18', dir: 'p120ts2/lb', bot: 'LookBack', files: ['long_simple', 'long_reactive'] },
  { name: 'Bot_PartnerTS120_Sight2000_ShutterShort_2026-12-18', dir: 'p120ts2/lb', bot: 'LookBack', files: ['short_simple', 'short_reactive'] },
  { name: 'Bot_PartnerTS120_Sight2000_ShutterLong_NoLookBack_2026-12-18', dir: 'p120ts2/nl', bot: 'NoLookBack', files: ['long_simple', 'long_reactive'] },
  { name: 'Bot_PartnerTS120_Sight2000_ShutterShort_NoLookBack_2026-12-18', dir: 'p120ts2/nl', bot: 'NoLookBack', files: ['short_simple', 'short_reactive'] }];
const summary = [];
for (const s of sets) {
  const rows = []; let keys = new Set();
  for (const f of s.files) {
    const R = read(path.join(tmp, s.dir, f + '.log'));
    let P = null;
    if (s.since) { const window = pcsv.filter(r => r.Timestamp >= s.since && r.Timestamp < s.until); const st = s.stage === 0 ? window.slice(0, 240) : window.slice(240); const mode = f.endsWith('simple') ? 'SimpleFollow' : 'Reactive'; P = st.filter(r => r.StartMode === mode); if (P.length !== R.length) throw new Error(`${s.name} ${f}: ${R.length} log vs ${P.length} csv`); }
    R.forEach((r, i) => { const { Route: RouteLengthCm, ...rest } = r; const row = { Bot: s.bot, RouteKind: f.startsWith('long') ? 'Long' : 'Short', RouteLengthCm, ...rest, ...derived(r) }; if (P) { for (const k of ['BlindThreatSec', 'CoveredSec', 'SeparatedSec', 'DeathsLost']) row[k] = P[i][k]; if (Math.abs(+P[i].CoverPercent - +r.CoverPct) > 0.15) throw new Error('mismatch ' + s.name); } Object.keys(row).forEach(k => keys.add(k)); rows.push(row); });
  }
  keys = [...keys]; const esc = v => (v === undefined ? '' : String(v).includes(',') ? '"' + v + '"' : v);
  fs.writeFileSync(path.join(outDir, s.name + '.csv'), '\uFEFF' + [keys.join(','), ...rows.map(r => keys.map(k => esc(r[k])).join(','))].join('\r\n') + '\r\n');
  // group summary
  const groups = {}; for (const r of rows) { const g = `${s.name},${r.Bot},${r.RouteKind},${r.Variant}`; (groups[g] = groups[g] || []).push(r); }
  for (const [g, G] of Object.entries(groups)) { const m = k => (G.reduce((a, r) => a + (+r[k] || 0), 0) / G.length); const n = o => G.filter(r => r.Outcome === o).length;
    summary.push([g, G.length, (100 * m('Score')).toFixed(1), n('EscapedClean'), n('EscapedAfterCatch'), n('CaughtGameOver'), n('Timeout'), m('Catches').toFixed(2), G.filter(r => r.LivesOut === 1).length, m('EncirclementIndex').toFixed(1), m('Surround').toFixed(2), m('Pressure').toFixed(2), m('Engaged').toFixed(2)].join(',')); }
  console.log(s.name, rows.length, 'rows,', keys.length, 'columns');
}
fs.writeFileSync(path.join(outDir, 'Summary_SimRuns_2026-12-18.csv'), '\uFEFF' + ['File,Bot,RouteKind,Variant,Runs,SurvivalPct(TimeoutsAsFailures),EscapedClean,EscapedAfterCatch,CaughtGameOver,Timeout,CatchesPerRun,LivesOutRuns,EncirclementIndexMean,SurroundMean,PressureSecMean,EngagedMean', ...summary].join('\r\n') + '\r\n');
console.log('summary rows', summary.length);
