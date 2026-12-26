// 12-25 P1 contact diagnosis: applies the decision rules fixed in Docs/WorkLogs/2026-12-25_P1_접촉_진단.md before measuring.
// usage: node near_diag.js <Logs dir> <folder>[,<folder>...]
// Contact approach: a [CatchBy] by a parked frozen body (HoldPosition, Frozen=1), its [BotCaught] victim id, and that victim's last
// [BotNearDiag] Near line within 10 s before the catch (Match seconds). W = max(LeftClear, RightClear); W < 1.0 m = chokepoint.
const fs = require('fs'), path = require('path');
const [dir, groups] = process.argv.slice(2);
const kv = s => { const o = {}; for (const p of s.trim().split(/\s+/)) { const i = p.indexOf('='); if (i > 0) o[p.slice(0, i)] = p.slice(i + 1); } return o; };
const disc = {}; const near = []; const contacts = []; let runs = 0, catches = 0;
for (const folder of groups.split(',')) {
  const d = path.join(dir, folder); if (!fs.existsSync(d)) continue;
  for (const f of fs.readdirSync(d).filter(f => f.endsWith('.log'))) {
    const lines = fs.readFileSync(path.join(d, f), 'latin1').replace(/\0/g, '').split(/\r?\n/);
    let run = null, nearRun = [], pending = null;
    for (const line of lines) {
      let m;
      if (/Test Started\. Name=\{Run\d+\}/.test(line)) { run = `${folder}/${f}:${line.match(/Run\d+/)[0]}`; nearRun = []; pending = null; continue; }
      if ((m = line.match(/\[BotNearDiag\] Disc (.*)$/))) { const o = kv(m[1]); disc[`${run}:${o.Survivor}`] = o; continue; }
      if ((m = line.match(/\[BotNearDiag\] Near (.*)$/))) { const o = kv(m[1]); o.run = run; nearRun.push(o); near.push(o); continue; }
      if ((m = line.match(/\[CatchBy\] (.*)$/))) { pending = kv(m[1].replace(/EMultiplayMannequin(Activity|Command)::/g, '')); continue; }
      if ((m = line.match(/\[BotCaught\] (.*)$/))) {
        const c = kv(m[1]); catches++;
        if (pending && pending.Command === 'HoldPosition' && pending.Frozen === '1') {
          const t = +c.Seconds; const cands = nearRun.filter(n => n.Survivor === c.Survivor && +n.Match <= t + 1 && +n.Match >= t - 10);
          contacts.push({ run, victim: c.Survivor, at: t, near: cands.length ? cands[cands.length - 1] : null, caught: c });
        }
        pending = null; continue;
      }
      if (/\[BotSim\] Run=Ladder/.test(line) && !/Result=Unfinished/.test(line)) runs++;
    }
  }
}
const sum = (a, f) => a.reduce((s, x) => s + f(x), 0);
const D = Object.values(disc); const discShare = sum(D, x => +x.DiscSec) / Math.max(1e-9, sum(D, x => +x.TotalSec));
const linked = contacts.filter(c => c.near);
const W = c => Math.max(+c.near.LeftClear, +c.near.RightClear);
const wide = linked.filter(c => W(c) >= 1.0).length, narrow = linked.length - wide;
const undisc = linked.filter(c => c.near.Disciplined === '0').length;
const baseUndisc = 1 - discShare, contactUndisc = linked.length ? undisc / linked.length : NaN;
console.log(`runs ${runs}, catches ${catches}, near lines ${near.length}, parked frozen catches ${contacts.length}, linked to a near line ${linked.length}`);
console.log(`base disciplined share ${(100 * discShare).toFixed(1)}% (undisciplined ${(100 * baseUndisc).toFixed(1)}%) over ${D.length} bot-runs, ${(sum(D, x => +x.TotalSec) / 60).toFixed(0)} bot-minutes`);
console.log(`contact approaches: wide (W >= 1.0 m) ${wide} (${(100 * wide / Math.max(1, linked.length)).toFixed(0)}%), narrow ${narrow}; undisciplined ${undisc} (${(100 * contactUndisc).toFixed(0)}%, ratio to base ${(contactUndisc / baseUndisc).toFixed(2)})`);
const nearAll = near.filter(n => n.Parked === '1');
console.log(`all near approaches to parked bodies ${nearAll.length}: undisciplined ${nearAll.filter(n => n.Disciplined === '0').length}, danger on ${nearAll.filter(n => n.Danger === '1').length}, toward > .5 ${nearAll.filter(n => +n.Toward > .5).length}, W >= 1.0 m ${nearAll.filter(n => Math.max(+n.LeftClear, +n.RightClear) >= 1).length}`);
let verdict;
if (linked.length < 10) verdict = 'NOT JUDGED: fewer than 10 contact approaches, measure 30 more games';
else if (wide / linked.length >= .6 && contactUndisc >= 1.5 * baseUndisc) verdict = 'A: bot limitation -> (다)';
else if (narrow / linked.length >= .6) verdict = 'B: chokepoint -> (가-2)';
else verdict = 'C: mixed -> report both shares and decide with the user';
console.log('verdict: ' + verdict);
const out = ['run\tvictim\tat\tdist\tdisciplined\tdanger\tprogress\ttactic\ttracked\tparked\ttoward\tspeed\tleft\tright\tgoal'];
for (const c of linked) { const n = c.near; out.push([c.run, c.victim, c.at, n.Dist, n.Disciplined, n.Danger, n.Progress, n.Tactic, n.Tracked, n.Parked, n.Toward, n.Speed, n.LeftClear, n.RightClear, n.GoalDist].join('\t')); }
fs.writeFileSync('near_contacts.tsv', out.join('\n') + '\n');
