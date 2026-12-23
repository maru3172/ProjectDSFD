// 12-19: core 3-tier report (legacy conditions): win rate vs the 720+OB0 baseline, behaviour and CPU per side vs OB0.
// usage: node core_report.js <Saved/Logs dir> [conditions...]   e.g. 5 6
const fs = require('fs'), path = require('path');
const [logs, ...ks] = process.argv.slice(2);
const runs = dir => { const out = new Map(); if (!fs.existsSync(dir)) return out;
  for (const f of fs.readdirSync(dir).filter(x => x.endsWith('.log') && !x.startsWith('Lore'))) {
    for (const l of fs.readFileSync(path.join(dir, f), 'latin1').replace(/\0/g, '').split(/\r?\n/)) {
      if (l.includes('LogAutomationController')) continue;
      let m = l.match(/\[BotSim\] Run=(Ladder\.\S+) .*Result=(\w+)/); if (m) { (out.get(m[1]) || out.set(m[1], {}).get(m[1])).result = m[2]; continue; }
      m = l.match(/\[BotSim\] Behaviour Run=(Ladder\.\S+) Side=(\w+) (.*)/);
      if (m) { const kv = {}; for (const x of m[3].matchAll(/(\w+)=([-\d.]+)/g)) kv[x[1]] = +x[2]; (out.get(m[1]) || out.set(m[1], {}).get(m[1]))[m[2]] = kv; continue; }
      m = l.match(/\[BotSim\] Cost Run=(Ladder\.\S+) (.*)/);
      if (m) { const kv = {}; for (const x of m[2].matchAll(/(\w+)=([-\d.]+)/g)) kv[x[1]] = +x[2]; (out.get(m[1]) || out.set(m[1], {}).get(m[1])).cost = kv; } } }
  return out; };
const both = id => [...runs(path.join(logs, id)).values(), ...runs(path.join(logs, id + 'b')).values()].filter(r => r.result);
const mean = a => a.reduce((s, x) => s + x, 0) / a.length, se = a => a.length > 1 ? Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1) / a.length) : 0;
const diff = (a, b) => { const d = mean(a) - mean(b), h = 1.96 * Math.sqrt(se(a) ** 2 + se(b) ** 2); return { d, lo: d - h, hi: d + h, clear: h > 0 ? (d - h > 0 || d + h < 0) : d !== 0 }; };
const f = (x, n = 1) => (Math.round(x * 10 ** n) / 10 ** n).toFixed(n);
const old = { M3: [311, 720], S3: [413, 720] }; // 12-19: TK + AB1..AB5 (all-on, legacy conditions)
const metrics = [
  ['붙어 다닌 비율 (%) — Steering', (r, s) => r[s] && r[s].MoveSec > 0 ? 100 * r[s].ClumpSec / r[s].MoveSec : null],
  ['다시 찾기까지 평균 (초) — 감각 공유', (r, s) => r[s] && r[s].Reacquires > 0 ? r[s].ReacquireSec / r[s].Reacquires : null],
  ['놓친 상대 다시 찾은 횟수 (판당) — 감각 공유', (r, s) => r[s] ? r[s].Reacquires : null],
  ['전술 바뀐 횟수 (분당) — 유틸리티', (r, s) => r[s] && r.cost && r.cost.GameSec > 0 ? r[s].TacticChanges / (r.cost.GameSec / 60) : null],
  ['전술 다양성 (엔트로피, 비트) — 유틸리티', (r, s) => r[s] && r[s].TacticChanges > 0 ? r[s].TacticEntropy : null],
  ['습관 플레이 (판당) — 온라인 적응', (r, s) => r[s] ? r[s].HabitFlank + r[s].FleePredict + r[s].RestHunt : null],
  ['봇 판단 1회 CPU (마이크로초) — 비용', (r, s) => r[s] && r[s].CpuCalls > 0 ? r[s].CpuUsPerCall : null],
  ['봇 판단 CPU (게임 1분당 ms) — 비용', (r, s) => r[s] && r.cost && r.cost.GameSec > 0 ? r[s].CpuMs / (r.cost.GameSec / 60) : null],
  ['프레임 시간 (ms, 판 전체) — 비용', (r) => r.cost ? r.cost.FrameMs : null]];
for (const cell of ['M3', 'S3']) {
  const S = cell === 'S3', win = r => S ? r.result === 'MannequinWin' : r.result !== 'MannequinWin';
  const base = both('OB0' + cell); if (!base.length) continue;
  const bw = base.filter(win).length, [ow, on] = old[cell], pw = ow + bw, pn = on + base.length;
  console.log(`\n## ${cell} (${S ? '마네킹 승률' : '생존자 승률'}) — 기준: 전부 켬 ${pw}/${pn} = ${f(100 * pw / pn)}% (720 + OB0 ${base.length})`);
  const conds = ks.map(k => ({ k, rs: both('OB' + k + cell) })).filter(c => c.rs.length);
  for (const c of conds) { const w = c.rs.filter(win).length, p1 = w / c.rs.length, p0 = pw / pn, d = p1 - p0, h = 1.96 * Math.sqrt(p1 * (1 - p1) / c.rs.length + p0 * (1 - p0) / pn);
    console.log(`- OB${c.k}${cell}: ${w}/${c.rs.length} = ${f(100 * p1)}% · 차이 ${d >= 0 ? '+' : ''}${f(100 * d)}%p [${f(100 * (d - h))} ~ ${f(100 * (d + h))}]${d - h > 0 || d + h < 0 ? ' 뚜렷' : ''}`); }
  for (const side of ['Survivor', 'Mannequin']) {
    console.log(`\n| ${cell} ${side === 'Survivor' ? '생존자 쪽' : '마네킹 쪽'} 지표 | OB0 전부 켬 (n) | ${conds.map(c => 'OB' + c.k + ' (차이 [95%])').join(' | ')} |\n|---|---|${conds.map(() => '---|').join('')}`);
    for (const [name, g] of metrics) {
      const b = base.map(r => g(r, side)).filter(x => x != null && isFinite(x)); if (!b.length) continue;
      const cells = conds.map(c => { const a = c.rs.map(r => g(r, side)).filter(x => x != null && isFinite(x)); if (!a.length) return '—'; const D = diff(a, b);
        return `${f(mean(a), 2)} (${D.d >= 0 ? '+' : ''}${f(D.d, 2)} [${f(D.lo, 2)} ~ ${f(D.hi, 2)}]${D.clear ? ' 뚜렷' : ''})`; });
      console.log(`| ${name} | ${f(mean(b), 2)} (${b.length}) | ${cells.join(' | ')} |`); } } }
