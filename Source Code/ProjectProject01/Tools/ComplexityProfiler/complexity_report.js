// AI time/space complexity report (12-24).
// Reads <kind>-nNN-rR.csv (ProjectAI_* scopes exported by ExportTraces.ps1) and <kind>-nNN-rR.log (space lines), then for each
// timer: per-call median (us), calls per second and ms per second at each N, and the log-log slope k of median-per-call and
// ms-per-second against N with a 95% interval (bootstrap over runs). Same for bytes. Reading rules (fixed before measuring):
// interval contains 1 and not 2 -> O(N); contains 2 and not 1 -> O(N^2); contains 0 -> O(1); otherwise "cannot tell".
// usage: node complexity_report.js <folder>
const fs = require('fs'), path = require('path'); const dir = process.argv[2];
const median = a => { const s = [...a].sort((x, y) => x - y); return s.length ? (s.length % 2 ? s[(s.length - 1) / 2] : (s[s.length / 2 - 1] + s[s.length / 2]) / 2) : NaN; };
const slope = pts => { const n = pts.length, mx = pts.reduce((s, p) => s + p[0], 0) / n, my = pts.reduce((s, p) => s + p[1], 0) / n;
  const sxx = pts.reduce((s, p) => s + (p[0] - mx) ** 2, 0), sxy = pts.reduce((s, p) => s + (p[0] - mx) * (p[1] - my), 0); return sxx > 0 ? sxy / sxx : NaN; };
let seed = 1224; const rnd = () => (seed = (seed * 1103515245 + 12345) % 2147483648) / 2147483648;
const fit = rows => { // rows: [{n, y}] with y > 0, several runs per n
  const pts = rows.filter(r => r.y > 0).map(r => [Math.log(r.n), Math.log(r.y)]); if (pts.length < 3) return null;
  const k = slope(pts), boots = [];
  for (let b = 0; b < 2000; b++) { const s = pts.map(() => pts[Math.floor(rnd() * pts.length)]); const v = slope(s); if (Number.isFinite(v)) boots.push(v); }
  boots.sort((x, y) => x - y); const lo = boots[Math.floor(0.025 * boots.length)], hi = boots[Math.floor(0.975 * boots.length)];
  const has = v => lo <= v && v <= hi; const read = has(0) && !has(1) ? 'O(1)' : has(1) && !has(0) && !has(2) ? 'O(N)' : has(2) && !has(1) ? 'O(N²)' : '가를 수 없음';
  return { k, lo, hi, read };
};
const runs = fs.readdirSync(dir).filter(f => /^(single|multi)-n\d+-r\d+\.log$/.test(f)).map(f => { const m = f.match(/^(\w+)-n(\d+)-r(\d+)\.log$/); return { kind: m[1], n: +m[2], rep: +m[3], base: f.replace(/\.log$/, '') }; });
const out = ['# AI 시간 · 공간 복잡도 측정 결과', ''];
for (const kind of ['single', 'multi']) {
  const rs = runs.filter(r => r.kind === kind); if (!rs.length) continue;
  const timers = {}; const space = {};
  for (const r of rs) {
    const log = fs.readFileSync(path.join(dir, r.base + '.log'), 'latin1').replace(/\0/g, '');
    const bodies = [...log.matchAll(/Bodies=(\d+)/g)].map(m => +m[1]); r.bodies = bodies.length ? Math.max(...bodies) : r.n;
    const bytes = {}; for (const m of log.matchAll(/(CoordinatorBytes|PartnerBytes|MannequinAIBytes|BotBytes)=(\d+)/g)) bytes[m[1]] = Math.max(bytes[m[1]] || 0, +m[2]);
    for (const [k, v] of Object.entries(bytes)) (space[k] = space[k] || []).push({ n: r.bodies, y: v });
    const csv = path.join(dir, r.base + '.csv'); if (!fs.existsSync(csv)) continue;
    // Insights writes tab-separated columns: ThreadName, TimerName, StartTime, EndTime, Duration, Depth.
    const lines = fs.readFileSync(csv, 'utf8').split(/\r?\n/).slice(1).filter(Boolean).map(l => l.split(/\t|,/));
    if (!lines.length) continue;
    const start = Math.min(...lines.map(c => +c[2])), end = Math.max(...lines.map(c => +c[3])), window = Math.max(1e-9, end - start);
    const by = {}; for (const c of lines) (by[c[1]] = by[c[1]] || []).push(+c[4]);
    for (const [t, d] of Object.entries(by)) (timers[t] = timers[t] || []).push({ n: r.bodies, perCallUs: median(d) * 1e6, callsPerSec: d.length / window, msPerSec: d.reduce((s, x) => s + x, 0) * 1000 / window });
  }
  out.push(`## ${kind === 'single' ? '싱글: 연쇄형 + 반응형 파트너' : '멀티: 마네킹 상태 머신 + 봇전 봇'} (${rs.length}판)`, '');
  out.push('| 지표 | N별 중앙값 | 기울기 k [95% 구간] | 읽기 |', '|---|---|---|---|');
  const row = (name, data, key) => { const ns = [...new Set(data.map(d => d.n))].sort((a, b) => a - b);
    const per = ns.map(n => `${n}: ${median(data.filter(d => d.n === n).map(d => d[key])).toFixed(key === 'y' ? 0 : 2)}`).join(' · ');
    const f = fit(data.map(d => ({ n: d.n, y: d[key] }))); out.push(`| ${name} | ${per} | ${f ? `${f.k.toFixed(2)} [${f.lo.toFixed(2)} ~ ${f.hi.toFixed(2)}]` : '-'} | ${f ? f.read : '-'} |`); };
  for (const [t, data] of Object.entries(timers).sort()) { row(`${t} 1회 (µs)`, data, 'perCallUs'); row(`${t} 초당 합계 (ms/s)`, data, 'msPerSec'); row(`${t} 초당 호출 수`, data, 'callsPerSec'); }
  for (const [k, data] of Object.entries(space).sort()) row(`${k} (바이트)`, data, 'y');
  out.push('');
}
fs.writeFileSync(path.join(dir, 'complexity_report.md'), out.join('\n') + '\n'); console.log(out.join('\n'));
