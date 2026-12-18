// Adoption check (rule written 11:56 before the re-measurement): per bot and route, reactive (and, for reference, simple)
// at sight 2000 vs sight 1500. (가) catches, survival, lives lost must not be clearly worse (95% interval wholly on the bad side);
// (나) reactive cover must rise. Unpaired comparison (two separate measurements).
const fs = require('fs'), path = require('path');
const [a1500, a2000] = process.argv.slice(2);
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomation'))
  .map(l => { const r = {}; for (const m of l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)) r[m[1]] = isNaN(+m[2]) ? m[2] : +m[2]; return r; });
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, se = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1) / a.length);
const M = [['보완율 %', r => r.CoverPct, +1, 1], ['포획', r => r.Catches, -1, 2], ['생존율 %', r => 100 * (r.Result === 'Escaped'), +1, 1], ['잃은 목숨', r => Math.min(3, r.Catches), -1, 2], ['목숨을 다 쓴 판 %', r => 100 * (r.Catches >= 3), -1, 1], ['시간 초과', r => +(r.Result === 'Timeout'), -1, 3], ['포위 압박 지수', r => 100 * (0.7 * Math.max(0, Math.min(1, (r.Surround - 1) / 3)) + 0.3 * Math.max(0, Math.min(1, r.Pressure / 60))), -1, 1]];
console.log('| 봇 · 경로 · 모드 | 지표 | 시야 1500 | 시야 2000 | 차이 [95% 구간] | 판정 |\n|---|---|---|---|---|---|');
for (const bot of ['lb', 'nl']) for (const route of ['long', 'short']) for (const mode of ['reactive', 'simple']) {
  const A = read(path.join(a1500, bot, `${route}_${mode}.log`)), B = read(path.join(a2000, bot, `${route}_${mode}.log`));
  for (const [k, f, good, d] of M) {
    const a = A.map(f), b = B.map(f), diff = mean(b) - mean(a), h = 1.98 * Math.sqrt(se(a) ** 2 + se(b) ** 2), lo = diff - h, hi = diff + h;
    const clear = h > 0 ? (lo > 0 || hi < 0) : diff !== 0, v = !clear ? '차이를 말할 수 없음' : Math.sign(diff) === good ? '2000이 나음' : '**2000이 나쁨**';
    console.log(`| ${bot === 'lb' ? '뒤돌아보는' : '뒤를 안 보는'} · ${route === 'long' ? '긴' : '짧은'} · ${mode === 'reactive' ? '반응형' : '기존'} | ${k} | ${mean(a).toFixed(d)} | ${mean(b).toFixed(d)} | ${diff >= 0 ? '+' : ''}${diff.toFixed(d)} [${lo.toFixed(d)} ~ ${hi.toFixed(d)}] | ${v} |`);
  }
}
