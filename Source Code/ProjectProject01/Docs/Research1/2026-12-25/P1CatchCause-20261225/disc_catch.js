// How disciplined survivor bots still get caught: node disc_catch.js <Logs dir> <folder>[,<folder>...] ...
// From [BotCaught] lines (victim's state at the catch). Each catch falls in the first matching class, in this order:
//  unseen     the catcher was never in the victim's threat memory (CatcherKnown=0)
//  otherFrozen the victim was holding another, frozen body with its stare while the catcher came (TrackedFrozen=1)
//  lookAway   the victim was in a look-away beat (LookingAway=1)
//  stale      the catcher was known but not seen for over 2 s
//  watched    the victim was tracking the catcher itself and saw it within 2 s
//  other      none of the above
const fs = require('fs'), path = require('path');
const [dir, ...groups] = process.argv.slice(2);
const kv = s => { const o = {}; for (const p of s.trim().split(/\s+/)) { const i = p.indexOf('='); if (i > 0) o[p.slice(0, i)] = p.slice(i + 1); } return o; };
for (const g of groups) {
  const rows = [];
  for (const folder of g.split(',')) {
    const d = path.join(dir, folder); if (!fs.existsSync(d)) continue;
    for (const f of fs.readdirSync(d).filter(f => f.endsWith('.log'))) {
      for (const line of fs.readFileSync(path.join(d, f), 'latin1').replace(/\0/g, '').split(/\r?\n/)) {
        const m = line.match(/\[BotCaught\] (.*)$/); if (m) rows.push(kv(m[1]));
      }
    }
  }
  const cls = r => r.CatcherKnown === '0' ? 'unseen' : r.TrackedFrozen === '1' ? 'otherFrozen' : r.LookingAway === '1' ? 'lookAway' : +r.CatcherSeenAgo > 2 ? 'stale' : r.TrackedIsCatcher === '1' ? 'watched' : 'other';
  for (const disc of ['1', '0']) {
    const R = rows.filter(r => r.Disciplined === disc); if (!R.length) continue;
    const c = {}; for (const r of R) c[cls(r)] = (c[cls(r)] || 0) + 1;
    const near = R.map(r => +r.BodiesWithin5m).sort((a, b) => a - b);
    console.log(`${g} disciplined=${disc} (${R.length}): ` + Object.entries(c).sort((a, b) => b[1] - a[1]).map(([k, n]) => `${k} ${n} (${Math.round(100 * n / R.length)}%)`).join(', ') + `, bodies within 5 m median ${near[Math.floor(near.length / 2)]}`);
  }
}
