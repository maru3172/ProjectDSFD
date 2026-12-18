// Compare TwoStage diagnostic (default numbers) vs test A, per route: roaming-crowd share, chase metrics, with Welch 95% intervals.
const fs = require('fs'), path = require('path');
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]])));
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, se = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1) / a.length);
const [base, test] = process.argv.slice(2);
for (const route of ['short', 'long']) {
  const A = read(path.join(base, `${route}_twostage.log`)), B = read(path.join(test, `${route}_twostage.log`));
  console.log(`\n${route}: default n=${A.length}, test A n=${B.length} (timeouts ${A.filter(r => r.Result === 'Timeout').length} / ${B.filter(r => r.Result === 'Timeout').length})`);
  const m = [['roaming-crowd share %', r => 100 * r.RoamCrowd / r.Duration], ['roaming crowd s', r => r.RoamCrowd], ['search crowd s', r => r.SearchCrowd], ['crowd (pre-declared) s', r => r.Crowd], ['clump s', r => r.Clump], ['distAssign', r => r.DistAssign], ['catches', r => r.Catches], ['pressure s', r => r.Pressure], ['engaged', r => r.Engaged], ['surround', r => r.Surround], ['duration s', r => r.Duration]];
  for (const [n, f] of m) { const a = A.map(f), b = B.map(f), d = mean(b) - mean(a), s = Math.sqrt(se(a) ** 2 + se(b) ** 2);
    console.log(`  ${n.padEnd(24)} ${mean(a).toFixed(2).padStart(7)} -> ${mean(b).toFixed(2).padStart(7)}  diff ${(d >= 0 ? '+' : '') + d.toFixed(2)} [${(d - 1.96 * s).toFixed(2)} ~ ${(d + 1.96 * s).toFixed(2)}]`); }
}
