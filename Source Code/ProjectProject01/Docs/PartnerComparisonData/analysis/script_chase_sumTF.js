// Chase comparison summary: A* (Basic) vs TwoStage, pre-declared metrics, 95% intervals. Long route paired by run number, short route independent.
const fs = require('fs'), path = require('path');
const dir = process.argv[2];
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => { const r = Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]])); r.N = +r.Run.match(/Run(\d+)$/)[1]; return r; });
const mean = a => a.reduce((s, x) => s + x, 0) / a.length;
const se = a => a.length > 1 ? Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1) / a.length) : 0;
const median = a => { const s = [...a].sort((x, y) => x - y); return s.length ? (s.length % 2 ? s[(s.length - 1) / 2] : (s[s.length / 2 - 1] + s[s.length / 2]) / 2) : NaN; };
const f2 = (x, d = 2) => Number.isFinite(x) ? x.toFixed(d) : '-';
const metrics = [
  ['포획 (판당)', r => r.Catches, '추격 결과'], ['압박 시간 (초, 판당)', r => r.Pressure, '압박'], ['포위 (방향 수 평균)', r => r.Surround, '압박'],
  ['추격 참여 수 (판당)', r => r.Engaged, '연쇄'], ['뭉침 시간 (초, 판당)', r => r.Clump, '분산'], ['군집 시간 (초, 판당)', r => r.Crowd, '분산']];
for (const route of ['long', 'short']) {
  const A = read(path.join(dir, `${route}_astar.log`)), B = read(path.join(dir, `${route}_twostage.log`));
  const fin = a => a.filter(r => r.Result !== 'Timeout');
  console.log(`\n## ${route === 'long' ? '긴 경로' : '짧은 경로'}  A* n=${A.length} (시간 초과 ${A.length - fin(A).length})  TwoStage n=${B.length} (시간 초과 ${B.length - fin(B).length})`);
  console.log('| 구분 | 지표 | 기존 A* | TwoStage | 차이 (TwoStage − A*) [95% 구간] | t |\n|---|---|---|---|---|---|');
  for (const [label, f, group] of metrics) {
    let diff, s;
    if (route === 'long') { const m = new Map(A.map(r => [r.N, r])); const d = B.filter(r => m.has(r.N)).map(r => f(r) - f(m.get(r.N))); diff = mean(d); s = se(d); }
    else { diff = mean(B.map(f)) - mean(A.map(f)); s = Math.sqrt(se(A.map(f)) ** 2 + se(B.map(f)) ** 2); }
    const t = s ? diff / s : 0;
    console.log(`| ${group} | ${label} | ${f2(mean(A.map(f)))} (±${f2(se(A.map(f)))}) | ${f2(mean(B.map(f)))} (±${f2(se(B.map(f)))}) | ${diff >= 0 ? '+' : ''}${f2(diff)} [${f2(diff - 1.98 * s)} ~ ${f2(diff + 1.98 * s)}] | ${f2(t, 1)} |`);
  }
  for (const [label, pred] of [['생존율 (점수: 탈출 1 · 잡힘 0 · 시간 초과 0)', r => r.Result === 'Escaped'], ['무사 탈출률 (시간 초과 = 실패)', r => r.Result === 'Escaped' && r.Catches === 0], ['한 번 이상 잡힌 판', r => r.Catches > 0]]) {
    const a = A, b = B, pa = a.filter(pred).length / a.length, pb = b.filter(pred).length / b.length, s = Math.sqrt(pa * (1 - pa) / a.length + pb * (1 - pb) / b.length), d = pb - pa;
    console.log(`| 추격 결과 | ${label} | ${f2(100 * pa, 1)}% (${a.filter(pred).length}/${a.length}) | ${f2(100 * pb, 1)}% (${b.filter(pred).length}/${b.length}) | ${d >= 0 ? '+' : ''}${f2(100 * d, 1)}%p [${f2(100 * (d - 1.96 * s), 1)} ~ ${f2(100 * (d + 1.96 * s), 1)}] | ${f2(s ? d / s : 0, 1)} |`);
  }
  for (const [cond, X] of [['A*', A], ['TwoStage', B]]) { const caught = X.filter(r => r.Result !== 'Escaped' && r.Result !== 'Timeout').length, to = X.filter(r => r.Result === 'Timeout'); console.log(`| 실패 내역 | ${cond} | 잡혀서 게임 오버 ${caught}판 · 시간 초과 ${to.length}판 (실패 합계 ${caught + to.length}/${X.length}) | | | |`); if (to.length) console.log(`  시간 초과 ${cond}: ` + to.map(r => `${r.Run.replace(/.*Run/, 'Run')}(포획 ${r.Catches}, 첫 포획 ${r.FirstCatch}s, 파트너 사라짐 ${r.PartnerGone}s, 압박 ${r.Pressure}s, 추격 참여 ${r.Engaged})`).join(', ')); }
  const fa = A.filter(r => r.FirstCatch >= 0).map(r => r.FirstCatch), fb = B.filter(r => r.FirstCatch >= 0).map(r => r.FirstCatch);
  console.log(`| 추격 결과 | 첫 포획까지 시간 (중앙값, 잡힌 판만) | ${f2(median(fa), 1)}초 (${fa.length}판) | ${f2(median(fb), 1)}초 (${fb.length}판) | - | - |`);
  console.log(`| 참고 | 시간 초과 판 | ${A.length - fin(A).length} | ${B.length - fin(B).length} | - | - |`);
}
