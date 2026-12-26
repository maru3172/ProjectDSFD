// 12-25: "쳐다보던 멈춘 몸에 닿음" counted the F7 way: every [BotCaught] line, disc_catch.js classes, and the 'watched'
// class split by the preceding [CatchBy] Frozen flag. usage: node frozen_touch2.js <Logs dir> <folder>[,<folder>...]
const fs = require('fs'), path = require('path'); const [dir, g] = process.argv.slice(2);
const kv = s => { const o = {}; for (const p of s.trim().split(/\s+/)) { const i = p.indexOf('='); if (i > 0) o[p.slice(0, i)] = p.slice(i + 1); } return o; };
const cls = r => r.CatcherKnown === '0' ? 'unseen' : r.TrackedFrozen === '1' ? 'otherFrozen' : r.LookingAway === '1' ? 'lookAway' : +r.CatcherSeenAgo > 2 ? 'stale' : r.TrackedIsCatcher === '1' ? 'watched' : 'other';
const c = {}; let n = 0, nb = 0; const fd = { '1': 0, '0': 0 };
for (const folder of g.split(',')) { const d = path.join(dir, folder); if (!fs.existsSync(d)) continue;
  for (const f of fs.readdirSync(d).filter(f => f.endsWith('.log'))) { let pend = null;
    for (const line of fs.readFileSync(path.join(d, f), 'latin1').replace(/\0/g, '').split(/\r?\n/)) {
      let m; if ((m = line.match(/\[CatchBy\] (.*)$/))) { pend = kv(m[1]); continue; }
      if ((m = line.match(/\[BotCaught\] (.*)$/))) { const r = kv(m[1]); n++; let k = cls(r);
        if (k === 'watched') { if (!pend) nb++; k = pend && pend.Frozen === '1' ? 'watchedFrozen' : 'watchedMoving'; if (k === 'watchedFrozen') fd[r.Disciplined]++; }
        c[k] = (c[k] || 0) + 1; pend = null; } } } }
console.log(`${g}: [BotCaught] ${n}; ` + Object.entries(c).sort((a, b) => b[1] - a[1]).map(([k, v]) => `${k} ${v} (${(100 * v / n).toFixed(1)}%)`).join(', ') + `; watchedFrozen disciplined ${fd['1']} / not ${fd['0']}; watched without CatchBy ${nb}`);
