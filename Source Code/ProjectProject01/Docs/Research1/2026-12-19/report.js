// 12-19 research 1 report: per route, A* vs TwoStage means and TwoStage - A* difference with a 95% interval (normal approx.).
// usage: node report.js <dir> <bot: look|rear>
const fs = require('fs'), path = require('path'); const [dir, bot] = process.argv.slice(2);
const read = f => { const p = path.join(dir, f + '.log'); if (!fs.existsSync(p)) return [];
  return fs.readFileSync(p, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
    .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]]))); };
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, v = a => a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1);
const f = (x, n) => x.toFixed(n);
const M = [['무리에 든 비율 (%) — 주 지표', r => 100 * r.RoamShare, 1, -1], ['가장 가까운 배회 마네킹까지 (m)', r => r.RoamGap, 1, 1],
  ['무리가 있던 시간 비율 (%)', r => r.Duration > 0 ? 100 * r.RoamCrowd / r.Duration : 0, 1, -1], ['분산 지시 (판당)', r => r.DistAssign, 1, 0],
  ['참고: 군집 시간 (초, 추격 포함)', r => r.Crowd, 1, 0], ['판 길이 (초)', r => r.Duration, 0, 0], ['포획 (판당)', r => r.Catches, 2, 0], ['추격 참여 (마리)', r => r.Engaged, 1, 0]];
for (const route of ['short', 'long']) {
  const a = read(`${bot}_${route}_astar`), t = read(`${bot}_${route}_twostage`); if (!a.length && !t.length) continue;
  console.log(`\n### ${route === 'short' ? '짧은' : '긴'} 경로 (${bot === 'look' ? '뒤돌아보는 봇' : '뒤를 안 보는 봇'}) — A* n=${a.length}, TwoStage n=${t.length}\n| 지표 | A* | TwoStage | 차이 [95% 구간] | 판정 |\n|---|---|---|---|---|`);
  for (const [name, g, n, dirn] of M) {
    const x = a.map(g).filter(Number.isFinite), y = t.map(g).filter(Number.isFinite); if (!x.length || !y.length) continue;
    const d = mean(y) - mean(x), h = 1.96 * Math.sqrt(v(x) / x.length + v(y) / y.length), lo = d - h, hi = d + h;
    const clear = lo > 0 || hi < 0, verdict = !dirn ? (clear ? '뚜렷한 차이' : '차이를 말할 수 없음') : !clear ? '차이를 말할 수 없음' : (d * dirn > 0 ? 'TwoStage가 더 흩어짐' : 'TwoStage가 더 뭉침');
    console.log(`| ${name} | ${f(mean(x), n)} | ${f(mean(y), n)} | ${d >= 0 ? '+' : ''}${f(d, n)} [${f(lo, n)} ~ ${f(hi, n)}] | ${verdict} |`); } }
