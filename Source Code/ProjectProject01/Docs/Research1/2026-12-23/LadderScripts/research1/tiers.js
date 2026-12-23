// 12-19 research 1: tier changes (12 kinds) by player-local direction, tier-1 directions every 10 s and over the whole game.
// usage: node tiers.js <dir> <bot: look|rear> [maxSec=120]
const fs = require('fs'), path = require('path'); const [dir, bot, maxArg] = process.argv.slice(2); const MAX = +(maxArg || 120);
const DIRS = ['앞', '오른쪽', '뒤', '왼쪽'];
const read = f => { const p = path.join(dir, f + '.log'); if (!fs.existsSync(p)) return [];
  return fs.readFileSync(p, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Series') && !l.includes('LogAutomationController'))
    .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Series') + 19).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], m[2]]))); };
const quads = s => (s || '').split(',').filter(x => x).map(q => q.split('/').map(Number)), avg = a => a.length ? a.reduce((s, x) => s + x, 0) / a.length : NaN;
const f = (x, n) => Number.isFinite(x) ? x.toFixed(n) : '—', sum = a => a.reduce((s, x) => s + x, 0);
const PAIRS = ['01', '02', '03', '12', '13', '23', '10', '20', '30', '21', '31', '32'];
for (const route of ['short', 'long']) for (const ai of ['astar', 'twostage']) {
  const G = read(`${bot}_${route}_${ai}`); if (!G.length) continue;
  const title = `${route === 'short' ? '짧은' : '긴'} 경로 · ${ai === 'astar' ? 'A*' : 'TwoStage'} (${bot === 'look' ? '뒤돌아보는 봇' : '뒤를 안 보는 봇'}, ${G.length}판)`;
  console.log(`\n### ${title}: 단계 전환 12가지 — 전환 순간 플레이어 로컬 방향 (판 전체 합)\n| 전환 | 합계 | 판당 | 앞 | 오른쪽 | 뒤 | 왼쪽 | 가장 많은 방향 몫 (%) | 다른 층 |\n|---|---|---|---|---|---|---|---|---|`);
  for (const p of PAIRS) { const v = G.map(r => (r['T' + p] || '0/0/0/0/0').split('/').map(Number)); const d = [0, 1, 2, 3].map(i => sum(v.map(x => x[i]))), t = sum(d);
    console.log(`| ${p[0]}→${p[1]} | ${t} | ${f(t / G.length, 2)} | ${d.join(' | ')} | ${t ? f(100 * Math.max(...d) / t, 0) : '—'} | ${sum(v.map(x => x[4]))} |`); }
  const sec = G.map(r => (r.PrimaryDirSec || '0/0/0/0').split('/').map(Number)), tot = [0, 1, 2, 3].map(i => sum(sec.map(x => x[i]))), T = sum(tot);
  const withP = sec.filter(x => sum(x) > 0), conc = withP.map(x => 100 * Math.max(...x) / sum(x)), dirsUsed = withP.map(x => x.filter(v => v > 0).length);
  console.log(`\n**1단계 마네킹 방향 — 판 전체(마리 × 초):** ${DIRS.map((d, i) => `${d} ${f(tot[i], 1)} (${T ? f(100 * tot[i] / T, 0) : '—'}%)`).join(' · ')} · 1단계가 나온 판 ${withP.length}/${G.length} · 그 판들의 가장 많은 방향 몫 평균 ${f(avg(conc), 0)}% · 1단계가 있었던 방향 수 평균 ${f(avg(dirsUsed), 1)}`);
  console.log(`\n| 시각(초) | 판 수 | 1단계 앞 | 오른쪽 | 뒤 | 왼쪽 | 1단계 합 | 15m 안(로컬) 앞 | 오른쪽 | 뒤 | 왼쪽 |\n|---|---|---|---|---|---|---|---|---|---|---|`);
  for (let i = 0; i * 10 <= MAX; i++) { const S = G.map(r => [quads(r.PrimaryLocal)[i], quads(r.Local15)[i]]).filter(x => x[0] && x[1]); if (!S.length) break;
    console.log(`| ${i * 10} | ${S.length} | ${[0, 1, 2, 3].map(q => f(avg(S.map(x => x[0][q])), 2)).join(' | ')} | ${f(avg(S.map(x => sum(x[0]))), 2)} | ${[0, 1, 2, 3].map(q => f(avg(S.map(x => x[1][q])), 2)).join(' | ')} |`); } }
