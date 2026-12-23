// 12-19 research 1 over time: per route, A* vs TwoStage averages per time step (only games still running at that time; n shown).
// usage: node series.js <dir> <bot: look|rear> [maxSec=120]
const fs = require('fs'), path = require('path'); const [dir, bot, maxArg] = process.argv.slice(2); const MAX = +(maxArg || 120);
const read = f => { const p = path.join(dir, f + '.log'); if (!fs.existsSync(p)) return [];
  return fs.readFileSync(p, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Series') && !l.includes('LogAutomationController'))
    .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Series') + 19).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], m[2]]))); };
const nums = s => (s || '').split(',').filter(x => x !== '').map(Number), quads = s => (s || '').split(',').filter(x => x).map(q => q.split('/').map(Number));
const avg = a => a.length ? a.reduce((s, x) => s + x, 0) / a.length : NaN, f = (x, n) => Number.isFinite(x) ? x.toFixed(n) : '—';
for (const route of ['short', 'long']) {
  const D = { A: read(`${bot}_${route}_astar`), T: read(`${bot}_${route}_twostage`) }; if (!D.A.length && !D.T.length) continue;
  const name = `${route === 'short' ? '짧은' : '긴'} 경로 (${bot === 'look' ? '뒤돌아보는 봇' : '뒤를 안 보는 봇'})`;
  // 5-second series
  console.log(`\n### ${name}: 5초 구간별 평균 (A* / TwoStage, 그 시각까지 이어진 판만)\n| 구간(초) | 판 수 | 무리에 든 비율 (%) | 가장 가까운 거리 (m) | 무리가 있던 시간 (%) | 수색 단계 마리 | 추격 참여 누적 | 포획 누적 |\n|---|---|---|---|---|---|---|---|`);
  for (let i = 0; i * 5 < MAX; i++) {
    const col = (k, g, n) => { const v = D[k].map(r => g(r, i)).filter(x => Number.isFinite(x) && x >= 0); return [v.length, avg(v)]; };
    const cell = (g, n, scale = 1) => ['A', 'T'].map(k => f(col(k, g)[1] * scale, n)).join(' / ');
    const nA = D.A.filter(r => nums(r.RoamShare).length > i).length, nT = D.T.filter(r => nums(r.RoamShare).length > i).length; if (nA + nT === 0) break;
    console.log(`| ${i * 5}–${i * 5 + 5} | ${nA} / ${nT} | ${cell((r, j) => nums(r.RoamShare)[j], 1, 100)} | ${cell((r, j) => nums(r.RoamGap)[j], 1)} | ${cell((r, j) => nums(r.RoamCrowd)[j], 0, 100)} | ${cell((r, j) => nums(r.Tier3)[j], 1)} | ${cell((r, j) => nums(r.Engaged)[j], 1)} | ${cell((r, j) => nums(r.Catches)[j], 2)} |`); }
  // 10-second direction snapshots
  console.log(`\n### ${name}: 플레이어 둘레 네 방향별 마네킹 수, 10초마다 (A* / TwoStage)\n| 시각(초) | 판 수 | 15m 안 방향0 | 방향1 | 방향2 | 방향3 | 15m 안 합계 | 15m 안 마네킹이 있는 방향 수 | 같은 층 방향0 | 방향1 | 방향2 | 방향3 | 같은 층 가장 많은 방향 몫 (%) |\n|---|---|---|---|---|---|---|---|---|---|---|---|---|`);
  for (let i = 0; i * 10 <= MAX; i++) {
    const S = k => D[k].map(r => [quads(r.Quad15)[i], quads(r.QuadFloor)[i]]).filter(x => x[0] && x[1]); const sA = S('A'), sT = S('T'); if (!sA.length && !sT.length) break;
    const c = g => [sA, sT].map(s => f(avg(s.map(g)), 1)).join(' / ');
    const row = [`${i * 10}`, `${sA.length} / ${sT.length}`, ...[0, 1, 2, 3].map(q => c(x => x[0][q])), c(x => x[0].reduce((a, b) => a + b, 0)), c(x => x[0].filter(v => v > 0).length),
      ...[0, 1, 2, 3].map(q => c(x => x[1][q])), [sA, sT].map(s => f(avg(s.map(x => { const t = x[1].reduce((a, b) => a + b, 0); return t ? 100 * Math.max(...x[1]) / t : NaN; }).filter(Number.isFinite)), 0)).join(' / ')];
    console.log(`| ${row.join(' | ')} |`); } }
