// 12-24 crowd-cause diagnosis report. usage: node diag_report.js <dir> [names...] (default main_short main_long)
// Reads "[SingleSim] CrowdDiag" (per-run counts) and "[SingleSim] Run=" (RoamShare check) lines; writes diag_report.md.
const fs = require('fs'), path = require('path'); const dir = process.argv[2]; const names = process.argv.length > 3 ? process.argv.slice(3) : ['main_short', 'main_long'];
const CLS = ['0 판정 제외(수색 배정 · 직접 보임)', '1 분산 지시 중', '2 추격에서 내려온 지 10초 이내', '3 내려온 지 10초 넘음', '4 처음부터 배회만'];
const lines = f => fs.existsSync(f) ? fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => !l.includes('LogAutomationController')) : [];
const kv = (l, tag) => Object.fromEntries([...l.slice(l.indexOf(tag) + tag.length).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], m[2]]));
const pairs = s => s.split(',').map(p => p.split('/').map(Number));
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, sd = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1));
const ci = a => { const m = mean(a), h = 1.96 * sd(a) / Math.sqrt(a.length); return `${m.toFixed(2)} [${(m - h).toFixed(2)} ~ ${(m + h).toFixed(2)}]`; };
const pct = (a, b) => b > 0 ? (100 * a / b).toFixed(1) + '%' : '-';
const out = [];
for (const name of names) {
  const L = lines(path.join(dir, name + '.log')); const seen = new Set();
  const D = L.filter(l => l.includes('[SingleSim] CrowdDiag Run=')).map(l => kv(l, '[SingleSim] CrowdDiag ')).filter(r => !seen.has(r.Run) && seen.add(r.Run));
  const seenR = new Set(); const R = L.filter(l => l.includes('[SingleSim] Run=')).map(l => kv(l, '[SingleSim] ')).filter(r => !seenR.has(r.Run) && seenR.add(r.Run));
  if (!D.length) continue;
  const all = [0, 1, 2, 3, 4].map(() => [0, 0]), grp = [0, 1, 2, 3, 4].map(() => [0, 0]); const dist = [0, 0, 0]; const ec = [0, 0, 0, 0], es = [0, 0, 0, 0];
  const ai = [], blind = [], roam = [];
  for (const r of D) {
    pairs(r.All).forEach((p, i) => { all[i][0] += p[0]; all[i][1] += p[1]; }); pairs(r.Grouped).forEach((p, i) => { grp[i][0] += p[0]; grp[i][1] += p[1]; });
    r.GroupedPlayerDist.split('/').map(Number).forEach((x, i) => dist[i] += x);
    r.EpisodeCount.split('/').map(Number).forEach((x, i) => ec[i] += x); r.EpisodeSec.split('/').map(Number).forEach((x, i) => es[i] += x);
    ai.push(+r.AICrowd); blind.push(+r.AIBlindCrowd); roam.push(+r.RoamCrowd);
  }
  const G = grp.reduce((s, p) => s + p[0] + p[1], 0), A = all.reduce((s, p) => s + p[0] + p[1], 0);
  out.push(`\n### ${name} — ${D.length}판 (RoamShare 확인: 판 평균 ${(100 * mean(R.map(r => +r.RoamShare))).toFixed(2)}%, n=${R.length})`);
  out.push(`- 배회 · 시선 밖 표본 ${A.toLocaleString()}개 중 무리에 든 표본 ${G.toLocaleString()}개(${pct(G, A)})`);
  out.push('', '| 상태 | 무리 표본 중 몫 | 그중 멈춤 | 그 상태에서 무리에 든 비율 | 전체 표본 중 몫 |', '|---|---|---|---|---|');
  CLS.forEach((c, i) => { const g = grp[i][0] + grp[i][1], a = all[i][0] + all[i][1]; out.push(`| ${c} | ${pct(g, G)} (${g.toLocaleString()}) | ${pct(grp[i][0], g)} | ${pct(g, a)} | ${pct(a, A)} |`); });
  out.push('', `- 무리 표본의 플레이어 거리: 15m 미만 ${pct(dist[0], G)} · 15 ~ 30m ${pct(dist[1], G)} · 30m 이상 ${pct(dist[2], G)}`);
  out.push(`- 판당 무리 시간(초, 평균 [95% 구간]): 측정 기준 ${ci(roam)} · AI 판정 대상만 ${ci(ai)} · **측정 기준으로는 무리인데 AI 대상만으로는 무리가 아님 ${ci(blind)}**`);
  out.push(`  - 무리 시간 중 AI가 볼 수 없는 몫: ${pct(blind.reduce((s, x) => s + x, 0), roam.reduce((s, x) => s + x, 0))}`);
  const ES = es.reduce((s, x) => s + x, 0);
  out.push(`- 무리 구간(마네킹 한 마리가 계속 무리에 든 구간): 개수 ${ec.join(' / ')} (2초 미만 / 2 ~ 5초 / 5 ~ 15초 / 15초 이상), 무리 시간 몫 ${es.map(x => pct(x, ES)).join(' / ')}`);
}
console.log(out.join('\n')); fs.writeFileSync(path.join(dir, 'diag_report.md'), out.join('\n') + '\n');
