// Data-weighted failure index (user 12-18): weights from a logistic regression of failure (caught or timeout) on situation factors.
const fs = require('fs'), path = require('path');
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]])));
const R = [];
for (const [bot, dir] of [['LB', 'chase'], ['NL', 'chase_nl']]) for (const [ai, v] of [['A*', 'astar'], ['TwoStage', 'twostage']])
  for (const r of read(path.join(process.argv[2], dir, `long_${v}.log`))) R.push({ ...r, bot, ai, y: r.Result === 'Escaped' ? 0 : 1 });
const clamp = x => Math.max(0, Math.min(1, x));
// components on fixed 0-1 scales (absolute pressure seconds so long timeouts are not diluted)
const comp = r => ({ P: clamp(r.Pressure / 60), E: clamp(r.Engaged / 29), S: clamp((r.Surround - 1) / 3), L: Math.min(r.Catches, 3) / 3 });
const keys = ['P', 'E', 'S'], names = { P: '압박(10m 안, 초)', E: '몰림(15m 안 마네킹 수)', S: '포위(방향 수)', L: '목숨 손실' };
const X = R.map(r => comp(r)), y = R.map(r => r.y);
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, sd = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1));
const mu = {}, sg = {}; for (const k of keys) { const a = X.map(x => x[k]); mu[k] = mean(a); sg[k] = sd(a); }
const Z = X.map(x => [1, ...keys.map(k => (x[k] - mu[k]) / sg[k])]);
// Newton-Raphson logistic regression
let b = new Array(keys.length + 1).fill(0), cov;
const inv = M => { const n = M.length, A = M.map((r, i) => [...r, ...M.map((_, j) => +(i === j))]); for (let i = 0; i < n; i++) { let p = i; for (let k = i + 1; k < n; k++) if (Math.abs(A[k][i]) > Math.abs(A[p][i])) p = k; [A[i], A[p]] = [A[p], A[i]]; const d = A[i][i]; for (let j = 0; j < 2 * n; j++) A[i][j] /= d; for (let k = 0; k < n; k++) if (k !== i) { const f = A[k][i]; for (let j = 0; j < 2 * n; j++) A[k][j] -= f * A[i][j]; } } return A.map(r => r.slice(n)); };
for (let it = 0; it < 50; it++) {
  const p = Z.map(z => 1 / (1 + Math.exp(-z.reduce((s, v, j) => s + v * b[j], 0))));
  const g = b.map((_, j) => Z.reduce((s, z, i) => s + z[j] * (y[i] - p[i]), 0));
  const H = b.map((_, j) => b.map((_, k) => Z.reduce((s, z, i) => s + z[j] * z[k] * p[i] * (1 - p[i]), 0)));
  cov = inv(H); const step = cov.map(r => r.reduce((s, v, k) => s + v * g[k], 0)); b = b.map((v, j) => v + step[j]);
  if (Math.max(...step.map(Math.abs)) < 1e-9) break;
}
const prob = Z.map(z => 1 / (1 + Math.exp(-z.reduce((s, v, j) => s + v * b[j], 0))));
const auc = (s, yy) => { const pos = s.filter((_, i) => yy[i]), neg = s.filter((_, i) => !yy[i]); let c = 0; for (const a of pos) for (const n of neg) c += a > n ? 1 : a === n ? .5 : 0; return c / (pos.length * neg.length); };
console.log(`판 수 ${R.length} (실패 ${y.filter(v => v).length}), 회귀 결과 (표준화 계수 = 1 표준편차 늘 때 실패 로그오즈 변화):`);
const beta = {}; keys.forEach((k, j) => { beta[k] = b[j + 1]; const se = Math.sqrt(cov[j + 1][j + 1]); console.log(`  ${names[k]}: 계수 ${b[j + 1].toFixed(2)} (±${se.toFixed(2)}, z = ${(b[j + 1] / se).toFixed(1)})`); });
const pos = keys.map(k => Math.max(0, beta[k])), tot = pos.reduce((s, x) => s + x, 0);
const w = {}; keys.forEach((k, j) => w[k] = pos[j] / tot);
console.log('  → 가중치: ' + keys.map(k => `${names[k]} ${(100 * w[k]).toFixed(0)}%`).join(', ') + `  (상황 요소만으로 실패 예측 AUC ${auc(prob, y).toFixed(2)})`);
// univariate effect sizes incl. lives lost, for transparency
console.log('  참고(요소 하나씩, 실패 판 − 탈출 판 차이 ÷ 표준편차): ' + [...keys, 'L'].map(k => { const a = X.filter((_, i) => y[i]).map(x => x[k]), e = X.filter((_, i) => !y[i]).map(x => x[k]), s = Math.sqrt((sd(a) ** 2 + sd(e) ** 2) / 2); return `${names[k]} ${((mean(a) - mean(e)) / s).toFixed(2)}`; }).join(', '));
const idx = r => { const c = comp(r); return 100 * keys.reduce((s, k) => s + w[k] * c[k], 0); };
const kind = r => r.Result === 'Escaped' ? (r.Catches === 0 ? '무사 탈출' : '잡혔지만 탈출') : r.Result === 'Timeout' ? '시간 초과' : '잡혀서 게임 오버';
const kinds = ['무사 탈출', '잡혔지만 탈출', '잡혀서 게임 오버', '시간 초과'];
console.log('\n| 봇 · AI | 가중 실패 지수 평균 (±SE) | ' + kinds.join(' | ') + ' |\n|---|---|' + kinds.map(() => '---').join('|') + '|');
for (const bot of ['LB', 'NL']) for (const ai of ['A*', 'TwoStage']) {
  const G = R.filter(r => r.bot === bot && r.ai === ai), v = G.map(idx);
  console.log(`| ${bot === 'LB' ? '뒤돌아보는 봇' : '뒤를 안 보는 봇'} · ${ai} | ${mean(v).toFixed(1)} (±${(sd(v) / Math.sqrt(v.length)).toFixed(1)}) | ` + kinds.map(k => { const g = G.filter(r => kind(r) === k).map(idx); return g.length ? `${g.length}: ${mean(g).toFixed(1)}` : '0: -'; }).join(' | ') + ' |');
}
for (const bot of ['LB', 'NL']) { const a = R.filter(r => r.bot === bot && r.ai === 'A*').map(idx), t = R.filter(r => r.bot === bot && r.ai === 'TwoStage').map(idx), d = mean(t) - mean(a), s = Math.sqrt(sd(a) ** 2 / a.length + sd(t) ** 2 / t.length); console.log(`${bot === 'LB' ? '뒤돌아보는 봇' : '뒤를 안 보는 봇'}: TwoStage − A* = ${d >= 0 ? '+' : ''}${d.toFixed(1)} [${(d - 1.96 * s).toFixed(1)} ~ ${(d + 1.96 * s).toFixed(1)}], t = ${(d / s).toFixed(1)}`); }
