// Pair each [CatchBy] with the following [BotCaught] inside one ladder run and label the victim (lead stand-in or helper).
// usage: node catch_diag.js <Logs dir> <folder>[,<folder>...]   -> prints a table of catches and writes catch_pairs.tsv in cwd
// Victim: a run with one caught survivor -> the side whose result says Caught. Two caught -> the [BotCaught] with PartnerOut=1
// is the second catch; the other is the first. Which side was first is unknown from the result line, so two-catch runs use
// the bot id seen as the sole victim elsewhere (ids repeat per side in a log); otherwise the victim stays "?".
const fs = require('fs'), path = require('path');
const [dir, groups] = process.argv.slice(2);
const kv = s => { const o = {}; for (const p of s.trim().split(/\s+/)) { const i = p.indexOf('='); if (i > 0) o[p.slice(0, i)] = p.slice(i + 1); } return o; };
const runs = [];
for (const folder of groups.split(',')) {
  const d = path.join(dir, folder); if (!fs.existsSync(d)) continue;
  for (const f of fs.readdirSync(d).filter(f => f.endsWith('.log'))) {
    const lines = fs.readFileSync(path.join(d, f), 'latin1').replace(/\0/g, '').split(/\r?\n/);
    let cur = null;
    for (const line of lines) {
      if (/Test Started\. Name=\{Run\d+\}/.test(line)) { cur = { folder, file: f, pairs: [], pending: null }; continue; }
      if (!cur) continue;
      let m;
      if ((m = line.match(/\[CatchBy\] (.*)$/))) { cur.pending = kv(m[1].replace(/EMultiplayMannequin(Activity|Command)::/g, '')); continue; }
      if ((m = line.match(/\[BotCaught\] (.*)$/))) { cur.pairs.push({ by: cur.pending, caught: kv(m[1]) }); cur.pending = null; continue; }
      if ((m = line.match(/\[BotSim\] Run=(Ladder\.\w+\.Run\d+) (.*)$/)) && !/Result=Unfinished/.test(line)) { cur.run = m[1]; cur.result = kv(m[2]); runs.push(cur); cur = null; }
    }
  }
}
// ids that were the sole victim with a known side
const side = {};
for (const r of runs) {
  const lead = (r.result.Lead || '').split('@')[0], helper = (r.result.Helper || '').split('@')[0];
  if (r.pairs.length === 1) { const v = lead === 'Caught' && helper !== 'Caught' ? 'lead' : helper === 'Caught' && lead !== 'Caught' ? 'helper' : null; if (v) side[r.pairs[0].caught.Survivor] = v; }
}
const rows = [];
for (const r of runs) for (const p of r.pairs) {
  const id = p.caught.Survivor; const v = side[id] || '?';
  rows.push({ victim: v, run: `${r.folder}/${r.run}`, ...(p.by || {}), ...p.caught });
}
const out = ['victim\trun\tActivity\tCommand\tFrozen\tViewed\tCatcherKnown\tCatcherSeenAgo\tCatcherInFront\tBodiesWithin5m\tThreats\tLookingAway\tWatchFor\tTrackedIsCatcher\tTrackedFrozen\tTrackedDist\tSeconds'];
for (const x of rows) out.push([x.victim, x.run, x.Activity, x.Command, x.Frozen, x.Viewed, x.CatcherKnown, x.CatcherSeenAgo, x.CatcherInFront, x.BodiesWithin5m, x.Threats, x.LookingAway, x.WatchFor, x.Disciplined, x.TrackedIsCatcher, x.TrackedFrozen, x.TrackedDist, x.Seconds].join('\t'));
fs.writeFileSync('catch_pairs.tsv', out.join('\n') + '\n');
const ids = {}; for (const x of rows) ids[x.Survivor] = (ids[x.Survivor] || 0) + 1;
console.log(`runs ${runs.length}, catches ${rows.length}, distinct victim ids ${Object.keys(ids).length}, labelled ids ${Object.keys(side).length}`);
const by = (f, key) => { const c = {}; for (const x of rows.filter(f)) { const k = key(x); c[k] = (c[k] || 0) + 1; } return Object.entries(c).sort((a, b) => b[1] - a[1]); };
for (const v of ['lead', 'helper', '?']) {
  const R = rows.filter(x => x.victim === v); if (!R.length) continue;
  console.log(`\n== victim ${v}: ${R.length}`);
  console.log('  catcher:', by(x => x.victim === v, x => `${x.Command}/${x.Frozen === '1' ? 'frozen' : 'moving'}`).map(([k, n]) => `${k} ${n}`).join(', '));
  const P = R.filter(x => x.Command === 'HoldPosition' && x.Frozen === '1');
  if (!P.length) continue;
  const known = P.filter(x => x.CatcherKnown === '1').length, ago = P.filter(x => x.CatcherKnown === '1').map(x => +x.CatcherSeenAgo).sort((a, b) => a - b);
  const t6 = P.filter(x => +x.Threats >= 6).length, away = P.filter(x => x.LookingAway === '1').length, front = P.filter(x => +x.CatcherInFront > .5).length;
  const tracked = P.filter(x => x.TrackedIsCatcher === '1').length, near = P.map(x => +x.BodiesWithin5m).sort((a, b) => a - b);
  console.log(`  parked frozen catches ${P.length}: catcher in memory ${known} (seen-ago median ${ago.length ? ago[Math.floor(ago.length / 2)] : '-'} s), threats at cap 6: ${t6}, looking away ${away}, catcher in front (>.5) ${front}, tracked = catcher ${tracked}, bodies within 5 m median ${near[Math.floor(near.length / 2)]}`);
  const thr = by(x => x.victim === v && x.Command === 'HoldPosition' && x.Frozen === '1', x => `threats=${x.Threats}`);
  console.log('  ' + thr.map(([k, n]) => `${k}:${n}`).join(' '));
}
