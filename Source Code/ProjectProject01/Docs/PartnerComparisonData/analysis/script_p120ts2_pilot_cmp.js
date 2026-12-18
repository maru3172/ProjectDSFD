// Pilot verdict (12-18): sight 2000 (pilot, runs 1-60) vs sight 1500 (p120ts/lb, runs 1-60), look-back bot, short route.
const fs = require('fs'), path = require('path');
const [pilot, base] = process.argv.slice(2);
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomation'))
  .map(l => { const r = {}; for (const m of l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)) r[m[1]] = isNaN(+m[2]) ? m[2] : +m[2]; r.N = +r.Run.match(/Run(\d+)$/)[1]; return r; });
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, se = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1) / a.length);
const f = (x, d = 2) => x.toFixed(d);
for (const [mode, file] of [['Simple', 'simple'], ['Reactive', 'reactive']]) {
  const A = read(path.join(base, `short_${file}.log`)).filter(r => r.N <= 60), B = read(path.join(pilot, `short_${mode}.log`));
  console.log(`## ${mode}: 1500 n=${A.length}, 2000 n=${B.length}`);
  for (const [k, g, d] of [['CoverPct', r => r.CoverPct, 1], ['Catches', r => r.Catches, 2], ['LookDecisions', r => r.LookDecisions, 2], ['LookBacks', r => r.LookBacks, 2], ['Escaped%', r => 100 * (r.Result === 'Escaped'), 1], ['Clean%', r => 100 * (r.Result === 'Escaped' && r.Catches === 0), 1], ['Timeouts', r => +(r.Result === 'Timeout'), 0]]) {
    const a = A.map(g), b = B.map(g), diff = mean(b) - mean(a), h = 1.98 * Math.sqrt(se(a) ** 2 + se(b) ** 2);
    console.log(`| ${k} | ${f(mean(a), d)} | ${f(mean(b), d)} | ${diff >= 0 ? '+' : ''}${f(diff, d)} [${f(diff - h, d)} ~ ${f(diff + h, d)}] |`);
  }
}
