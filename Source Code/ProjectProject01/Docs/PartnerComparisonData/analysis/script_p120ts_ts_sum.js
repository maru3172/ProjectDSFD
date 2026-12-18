// Partner re-measurement vs TwoStage (12-18): per bot and route, reactive vs simple follow on the 6 metrics + references,
// timeouts = failures with details, the encirclement index and lives lost as reference, the same comparison on the old-AI
// data (12-17 CSVs), and the pre-declared "lacking" check. usage: node ts_sum.js <p120ts dir> <Docs/PartnerComparisonData> [lb|nl ...]
const fs = require('fs'), path = require('path');
const [dir, docs, ...bots] = process.argv.slice(2);
const readLog = f => !fs.existsSync(f) ? [] : fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/)
  .filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => { const r = {}; for (const m of l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)) r[m[1]] = isNaN(+m[2]) ? m[2] : +m[2]; r.N = +String(r.Run).match(/Run(\d+)$/)[1]; return r; });
const readCsv = f => { const L = fs.readFileSync(f, 'utf8').replace(/^﻿/, '').trim().split(/\r?\n/), c = L[0].split(',');
  return L.slice(1).map(l => { const r = Object.fromEntries(l.split(',').map((v, i) => [c[i], isNaN(+v) || v === '' ? v : +v])); r.N = +String(r.Run).match(/Run(\d+)$/)[1]; return r; }); };
const clamp = x => Math.max(0, Math.min(1, x));
const idx = r => 100 * (0.7 * clamp((r.Surround - 1) / 3) + 0.3 * clamp(r.Pressure / 60));
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, sd = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1)), se = a => sd(a) / Math.sqrt(a.length);
const fmt = (x, d = 2) => (Math.round(x * 10 ** d) / 10 ** d).toFixed(d), sg = (x, d) => (x >= 0 ? '+' : '') + fmt(x, d);
// [label, value, good direction, decimals, kind]
const M = [['사각지대 보완율 (%)', r => r.CoverPct, +1, 1, 'main'], ['파트너 이탈 (판당)', r => r.Separations, -1, 2, 'main'],
  ['돌아봐야 했던 순간 (판당)', r => r.LookDecisions, -1, 2, 'main'], ['실제로 뒤돌아본 횟수 (판당)', r => r.LookBacks, -1, 2, 'main'],
  ['포획 (판당)', r => r.Catches, -1, 2, 'safety'], ['생존율 (%, 시간 초과 = 실패)', r => 100 * (r.Result === 'Escaped'), +1, 1, 'safety'],
  ['참고: 무사 탈출률 (%)', r => 100 * (r.Result === 'Escaped' && r.Catches === 0), +1, 1, 'ref'],
  ['참고: 잃은 목숨 (판당, 최대 3)', r => Math.min(r.Catches, 3), -1, 2, 'safety'], ['참고: 목숨을 다 쓴 판 (%)', r => 100 * (r.Catches >= 3), -1, 1, 'ref'],
  ['참고: 포위 압박 지수', r => idx(r), -1, 1, 'ref']];
function compare(S, R, paired) { // returns per metric {a,b,diff,lo,hi,clear,better}
  return M.map(([label, f, good, d, kind]) => {
    let diff, s;
    if (paired) { const byN = new Map(S.map(r => [r.N, r])); const x = R.filter(r => byN.has(r.N)).map(r => f(r) - f(byN.get(r.N))); diff = mean(x); s = se(x); }
    else { diff = mean(R.map(f)) - mean(S.map(f)); s = Math.sqrt(se(S.map(f)) ** 2 + se(R.map(f)) ** 2); }
    const h = 1.98 * (s || 0), lo = diff - h, hi = diff + h, clear = s > 0 ? (lo > 0 || hi < 0) : diff !== 0;
    return { label, kind, d, a: mean(S.map(f)), b: mean(R.map(f)), diff, lo, hi, clear, better: !clear ? '차이를 말할 수 없음' : Math.sign(diff) === good ? '반응형이 나음' : '기존이 나음' };
  });
}
const names = { lb: ['뒤돌아보는 봇', ''], nl: ['뒤를 안 보는 봇', '_NoLookBack'] };
for (const bot of bots) for (const route of ['long', 'short']) {
  const S = readLog(path.join(dir, bot, route + '_simple.log')), R = readLog(path.join(dir, bot, route + '_reactive.log'));
  const old = readCsv(path.join(docs, `Bot_Partner120_Shutter${route === 'long' ? 'Long' : 'Short'}${names[bot][1]}_2026-12-17.csv`));
  const oS = old.filter(r => r.Variant === 'SimpleFollow'), oR = old.filter(r => r.Variant === 'Reactive');
  const paired = route === 'long', now = compare(S, R, paired), before = compare(oS, oR, paired);
  console.log(`\n## ${names[bot][0]} · ${route === 'long' ? '긴 경로' : '짧은 경로'} — TwoStage 상대: 기존(단순 동행) n=${S.length}, 반응형 n=${R.length}${paired ? ' (같은 판 번호끼리 짝지어 비교)' : ''}`);
  console.log('| 지표 | 기존 (단순 동행) | 반응형 | 차이 (반응형 − 기존) [95% 구간] | 판정 | 예전 AI 상대 차이 [95% 구간] · 판정 |\n|---|---|---|---|---|---|');
  now.forEach((m, i) => { const o = before[i]; console.log(`| ${m.label} | ${fmt(m.a, m.d)} | ${fmt(m.b, m.d)} | ${sg(m.diff, m.d)} [${fmt(m.lo, m.d)} ~ ${fmt(m.hi, m.d)}] | ${m.better} | ${sg(o.diff, o.d)} [${fmt(o.lo, o.d)} ~ ${fmt(o.hi, o.d)}] · ${o.better} |`); });
  for (const [cond, A] of [['기존', S], ['반응형', R]]) {
    const n = o => A.filter(o).length;
    console.log(`- ${cond} 결과: 무사 탈출 ${n(r => r.Result === 'Escaped' && r.Catches === 0)} · 잡혔지만 탈출 ${n(r => r.Result === 'Escaped' && r.Catches > 0)} · 게임 오버 ${n(r => r.Result === 'Caught')} · 시간 초과 ${n(r => r.Result === 'Timeout')} (모두 ${A.length})`);
    const T = A.filter(r => r.Result === 'Timeout');
    if (T.length) console.log(`  - 시간 초과 ${T.length}판(게임 600초): ` + T.map(r => `Run${String(r.N).padStart(2, '0')}(포획 ${r.Catches}, 첫 포획 ${r.FirstCatch}s, 파트너 사라짐 ${r.PartnerGone}s, 압박 ${r.Pressure}s, 포위 ${r.Surround}, 추격 참여 ${r.Engaged})`).join(', '));
  }
  // pre-declared "lacking" check
  const lack = [];
  now.forEach((m, i) => { const o = before[i];
    if (m.kind === 'main' && m.label !== '사각지대 보완율 (%)' && o.better === '반응형이 나음' && !m.clear) lack.push(`기준 1: ${m.label} — 예전엔 반응형이 뚜렷이 나았는데 지금은 차이를 말할 수 없음`);
    if (m.kind === 'safety' && m.better === '기존이 나음') lack.push(`기준 2: ${m.label} — 반응형이 뚜렷이 나쁨`); });
  console.log(`- **부족함 점검:** ${lack.length ? lack.join(' / ') : '해당 없음 (기준 1 · 2 모두 통과)'}`);
}
