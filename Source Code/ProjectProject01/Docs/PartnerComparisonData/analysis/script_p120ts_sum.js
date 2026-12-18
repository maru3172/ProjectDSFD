// Summarize the 120-run partner comparison: 6 metrics + clean-escape rate + lives lost, per route, with 95% CIs.
const fs = require('fs'), path = require('path');
const dir = process.argv[2], csvPath = process.argv[3], since = process.argv[4], oldDir = process.argv[5];
const readRuns = f => {
  const out = [];
  if (!fs.existsSync(f)) return out;
  for (const line of fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/)) {
    const i = line.indexOf('[SingleSim] Run=');
    if (i < 0 || line.includes('LogAutomationController')) continue;
    const kv = Object.fromEntries([...line.slice(i + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]]));
    kv.N = +kv.Run.match(/Run(\d+)$/)[1];
    out.push(kv);
  }
  return out;
};
const mean = a => a.reduce((s, x) => s + x, 0) / a.length;
const sd = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1));
const se = a => a.length > 1 ? sd(a) / Math.sqrt(a.length) : 0;
const tcrit = n => n >= 120 ? 1.98 : n >= 60 ? 2.0 : n >= 30 ? 2.04 : 2.26;
// lives lost from the partner CSV: rows after `since`, in time order; first 240 = long stage, rest = short stage.
const csv = fs.readFileSync(csvPath, 'utf8').replace(/^﻿/, '').trim().split(/\r?\n/);
const cols = csv[0].split(',');
const rows = csv.slice(1).map(l => Object.fromEntries(l.split(',').map((v, i) => [cols[i], isNaN(+v) ? v : +v]))).filter(r => r.Timestamp >= since && r.ModeSwitches === 0);
const lives = { long: rows.slice(0, 240), short: rows.slice(240) };
const metrics = [
  ['사각지대 보완율 (%)', r => r.CoverPct, +1], ['파트너 이탈 (판당)', r => r.Separations, -1],
  ['돌아봐야 했던 순간 (판당)', r => r.LookDecisions, -1], ['실제로 뒤돌아본 횟수 (판당)', r => r.LookBacks, -1],
  ['포획 (판당)', r => r.Catches, -1]];
const fmt = (x, d = 2) => (Math.round(x * 10 ** d) / 10 ** d).toFixed(d);
function route(name, paired) {
  const S = readRuns(path.join(dir, name + '_simple.log')), R = readRuns(path.join(dir, name + '_reactive.log'));
  const done = a => a.filter(r => r.Result !== 'Timeout');
  console.log(`\n## ${name === 'long' ? '긴 경로' : '짧은 경로'}  기존(단순 동행) n=${S.length}  반응형 n=${R.length}  (시간 초과: ${S.length - done(S).length} / ${R.length - done(R).length})`);
  console.log('| 지표 | 기존 (단순 동행) | 반응형 | 차이 (반응형 − 기존) [95% 구간] | t | 판정 |\n|---|---|---|---|---|---|');
  for (const [label, f, good] of metrics) {
    const a = S.map(f), b = R.map(f);
    let diff, half, t;
    if (paired) {
      const byN = new Map(S.map(r => [r.N, r]));
      const d = R.filter(r => byN.has(r.N)).map(r => f(r) - f(byN.get(r.N)));
      diff = mean(d); half = tcrit(d.length) * se(d); t = diff / se(d);
    } else {
      const s = Math.sqrt(se(a) ** 2 + se(b) ** 2);
      diff = mean(b) - mean(a); half = tcrit(Math.min(a.length, b.length)) * s; t = diff / s;
    }
    const verdict = Math.abs(t) < 1.98 ? '차이를 말할 수 없음' : (Math.sign(diff) === good ? '반응형이 나음' : '기존이 나음');
    const d1 = label.includes('%') ? 1 : 2;
    console.log(`| ${label} | ${fmt(mean(a), d1)} (±${fmt(se(a), d1)}) | ${fmt(mean(b), d1)} (±${fmt(se(b), d1)}) | ${diff >= 0 ? '+' : ''}${fmt(diff, d1)} [${fmt(diff - half, d1)} ~ ${fmt(diff + half, d1)}] | ${fmt(t, 1)} | ${verdict} |`);
  }
  for (const [label, pred] of [['생존율 (시간 초과 = 탈출 실패)', r => r.Result === 'Escaped'], ['무사 탈출률 (시간 초과 = 실패)', r => r.Result === 'Escaped' && r.Catches === 0]]) {
    const a = S, b = R;
    const pa = a.filter(pred).length / a.length, pb = b.filter(pred).length / b.length;
    const s = Math.sqrt(pa * (1 - pa) / a.length + pb * (1 - pb) / b.length);
    const diff = pb - pa, z = s > 0 ? diff / s : 0;
    const verdict = s === 0 ? '차이 없음 (둘 다 같음)' : Math.abs(z) < 1.96 ? '차이를 말할 수 없음' : diff > 0 ? '반응형이 나음' : '기존이 나음';
    console.log(`| ${label} | ${fmt(100 * pa, 1)}% (${a.filter(pred).length}/${a.length}) | ${fmt(100 * pb, 1)}% (${b.filter(pred).length}/${b.length}) | ${diff >= 0 ? '+' : ''}${fmt(100 * diff, 1)}%p [${fmt(100 * (diff - 1.96 * s), 1)} ~ ${fmt(100 * (diff + 1.96 * s), 1)}] | ${fmt(z, 1)} | ${verdict} |`);
  }
  for (const [cond, A] of [['기존', S], ['반응형', R]]) { const T = A.filter(r => r.Result === 'Timeout'); if (T.length) console.log(`
시간 초과 ${cond} ${T.length}판 (게임 시간 600초 = 실제 약 150초): ` + T.map(r => `${r.Run.replace(/.*Run/, 'Run')}(포획 ${r.Catches}, 첫 포획 ${r.FirstCatch}s, 파트너 사라짐 ${r.PartnerGone}s, 압박 ${r.Pressure}s, 추격 참여 ${r.Engaged})`).join(', ')); }
  const L = lives[name], la = L.filter(r => r.StartMode === 'SimpleFollow').map(r => r.DeathsLost), lb = L.filter(r => r.StartMode === 'Reactive').map(r => r.DeathsLost);
  if (la.length && lb.length) {
    const s = Math.sqrt(se(la) ** 2 + se(lb) ** 2), diff = mean(lb) - mean(la), t = s ? diff / s : 0;
    console.log(`| 잃은 목숨 (판당, CSV ${la.length}/${lb.length}줄) | ${fmt(mean(la))} (±${fmt(se(la))}) | ${fmt(mean(lb))} (±${fmt(se(lb))}) | ${diff >= 0 ? '+' : ''}${fmt(diff)} [${fmt(diff - 1.98 * s)} ~ ${fmt(diff + 1.98 * s)}] | ${fmt(t, 1)} | ${Math.abs(t) < 1.98 ? '차이를 말할 수 없음' : diff < 0 ? '반응형이 나음' : '기존이 나음'} |`);
  }
  return { S, R };
}
const long = route('long', true);
route('short', false);
if (oldDir) { // retest: earlier 30-run long route (same seeds 1-30) vs new runs 1-30 and new 120
  const oldS = readRuns(path.join(oldDir, 'v2_long_b.log')).filter(r => r.Variant === 'SimpleFollow' || r.Run.includes('Simple'));
  const oldR = readRuns(path.join(oldDir, 'v2_long_a.log')).filter(r => r.Run.includes('Partner.Reactive'));
  console.log(`\n## 재측정 편차 (긴 경로, 오전 30판 vs 이번 1~30판 · 이번 120판)\n| 지표 | 조건 | 오전 30판 | 이번 1~30판 | 이번 120판 [95% 구간] | 오전 값이 120판 구간 안? |\n|---|---|---|---|---|---|`);
  for (const [label, f] of metrics) for (const [cond, o, n] of [['기존', oldS, long.S], ['반응형', oldR, long.R]]) {
    const n30 = n.filter(r => r.N <= 30).map(f), all = n.map(f), om = mean(o.map(f)), h = tcrit(all.length) * se(all);
    const d1 = label.includes('%') ? 1 : 2;
    console.log(`| ${label} | ${cond} | ${fmt(om, d1)} | ${fmt(mean(n30), d1)} | ${fmt(mean(all), d1)} [${fmt(mean(all) - h, d1)} ~ ${fmt(mean(all) + h, d1)}] | ${Math.abs(om - mean(all)) <= h ? '예' : '아니요'} |`);
  }
}
