// 12-25: share of catches where the victim was watching the catcher itself and the catcher was frozen ("쳐다보던 멈춘 몸에 닿음").
// usage: node frozen_touch.js <catch_pairs.tsv>   (from catch_diag.js)
const fs = require('fs'); const rows = fs.readFileSync(process.argv[2], 'utf8').trim().split(/\r?\n/); const h = rows.shift().split('\t');
const R = rows.map(l => Object.fromEntries(l.split('\t').map((v, i) => [h[i], v])));
const c = { unseen: 0, lookAway: 0, watchedFrozen: 0, watchedMoving: 0, otherFrozen: 0, otherMoving: 0 };
for (const r of R) { const k = r.CatcherKnown === '0' ? 'unseen' : r.LookingAway === '1' ? 'lookAway' : r.TrackedIsCatcher === '1' ? (r.Frozen === '1' ? 'watchedFrozen' : 'watchedMoving') : (r.Frozen === '1' ? 'otherFrozen' : 'otherMoving'); c[k]++; }
console.log('catches', R.length, Object.entries(c).map(([k, v]) => `${k} ${v} (${(100 * v / R.length).toFixed(1)}%)`).join(', '));
