// 12-23 three-AI report (research 1 metrics): per bot and route, means of Engine / TwoStage / Basic(project AI) and
// TwoStage - Engine, TwoStage - Basic differences with 95% intervals (normal approximation, 120 vs 120 games).
// usage: node engine_report.js <dir>
const fs = require('fs'), path = require('path'); const dir = process.argv[2];
// <name>_b.log holds reruns of games a hung editor never played (12-24: look_long_basic runs 87-99); one row per Run.
const read = f => { const ps = [f, f + '_b'].map(x => path.join(dir, x + '.log')).filter(p => fs.existsSync(p)); if (!ps.length) return [];
  const seen = new Set();
  return ps.map(p => fs.readFileSync(p, 'latin1')).join('\n').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
    .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]])))
    .filter(r => !seen.has(r.Run) && seen.add(r.Run)); };
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, v = a => a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1);
const f = (x, n) => x.toFixed(n);
// [name, getter, decimals, direction for "TwoStage better": -1 lower is better (more spread), +1 higher is better, 0 none]
const M = [['무리에 든 비율 (%) — 주 지표', r => 100 * r.RoamShare, 1, -1], ['가장 가까운 배회 마네킹까지 (m)', r => r.RoamGap, 1, 1],
  ['무리가 있던 시간 비율 (%)', r => r.Duration > 0 ? 100 * r.RoamCrowd / r.Duration : 0, 1, -1],
  ['포획 (판당)', r => r.Catches, 2, 0], ['생존(탈출) (%)', r => r.Result === 'Escaped' ? 100 : 0, 1, 0], ['압박 시간 비율 (%)', r => r.Pressure, 1, 0],
  ['평균 포위 방향 수', r => r.Surround, 2, 0], ['추격 참여 (마리)', r => r.Engaged, 1, 0], ['판 길이 (초)', r => r.Duration, 0, 0]];
const out = [];
const diff = (x, y, n) => { const d = mean(y) - mean(x), h = 1.96 * Math.sqrt(v(x) / x.length + v(y) / y.length); return { d, lo: d - h, hi: d + h, s: `${d >= 0 ? '+' : ''}${f(d, n)} [${f(d - h, n)} ~ ${f(d + h, n)}]` }; };
const verdict = (r, dirn, who) => { const clear = r.lo > 0 || r.hi < 0; if (!clear) return '차이를 말할 수 없음'; if (!dirn) return '뚜렷한 차이'; return r.d * dirn > 0 ? `연쇄형이 더 흩어짐` : `연쇄형이 더 뭉침`; };
for (const bot of ['look', 'rear']) for (const route of ['short', 'long']) {
  const e = read(`${bot}_${route}_engine`), t = read(`${bot}_${route}_twostage`), b = read(`${bot}_${route}_basic`);
  if (!e.length && !t.length && !b.length) continue;
  out.push(`\n### ${route === 'short' ? '짧은' : '긴'} 경로 · ${bot === 'look' ? '뒤돌아보는 봇' : '뒤를 안 보는 봇'} — 엔진 n=${e.length}, 연쇄형 n=${t.length}, 기존 프로젝트 AI n=${b.length}`);
  out.push('| 지표 | 엔진 기본 | 연쇄형 | 기존 프로젝트 AI | 연쇄형 − 엔진 [95% 구간] | 판정 | 연쇄형 − 기존 [95% 구간] |', '|---|---|---|---|---|---|---|');
  for (const [name, g, n, dirn] of M) {
    const x = e.map(g).filter(Number.isFinite), y = t.map(g).filter(Number.isFinite), z = b.map(g).filter(Number.isFinite);
    const te = x.length > 1 && y.length > 1 ? diff(x, y, n) : null, tb = z.length > 1 && y.length > 1 ? diff(z, y, n) : null;
    out.push(`| ${name} | ${x.length ? f(mean(x), n) : '-'} | ${y.length ? f(mean(y), n) : '-'} | ${z.length ? f(mean(z), n) : '-'} | ${te ? te.s : '-'} | ${te ? verdict(te, dirn) : '-'} | ${tb ? tb.s : '-'} |`);
  }
  const res = a => JSON.stringify(a.reduce((o, r) => (o[r.Result] = (o[r.Result] || 0) + 1, o), {}));
  out.push(`- 결과 수: 엔진 ${res(e)} · 연쇄형 ${res(t)} · 기존 ${res(b)}`);
}
console.log(out.join('\n')); fs.writeFileSync(path.join(dir, 'report.md'), out.join('\n') + '\n');
