// Exploratory failure index (user request 12-18): 0-100 = 25 x (lives lost + pressure share + mannequins drawn in + surround).
const fs = require('fs'), path = require('path');
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]])));
const clamp = x => Math.max(0, Math.min(1, x));
const parts = r => ({ L: Math.min(r.Catches, 3) / 3, P: clamp(r.Pressure / Math.max(1, r.Duration)), E: clamp(r.Engaged / 29), S: clamp((r.Surround - 1) / 3) });
const idx = r => { const p = parts(r); return 25 * (p.L + p.P + p.E + p.S); };
const mean = a => a.length ? a.reduce((s, x) => s + x, 0) / a.length : NaN, sd = a => Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / Math.max(1, a.length - 1));
const out = (x, d = 1) => Number.isFinite(x) ? x.toFixed(d) : '-';
const kind = r => r.Result === 'Escaped' ? (r.Catches === 0 ? '무사 탈출' : '잡혔지만 탈출') : r.Result === 'Timeout' ? '시간 초과' : '잡혀서 게임 오버';
const kinds = ['무사 탈출', '잡혔지만 탈출', '잡혀서 게임 오버', '시간 초과'];
for (const [bot, dir] of [['뒤돌아보는 봇', 'chase'], ['뒤를 안 보는 봇', 'chase_nl']]) for (const route of ['long', 'short']) {
  console.log(`\n## ${bot} · ${route === 'long' ? '긴 경로' : '짧은 경로'}`);
  console.log('| AI | 전체 평균 실패 지수 | ' + kinds.map(k => k + ' (판 수: 평균)').join(' | ') + ' |');
  console.log('|---|---|' + kinds.map(() => '---').join('|') + '|');
  const all = {};
  for (const [ai, v] of [['A*', 'astar'], ['TwoStage', 'twostage']]) {
    const R = read(path.join(process.argv[2], dir, `${route}_${v}.log`)); all[ai] = R;
    const cells = kinds.map(k => { const g = R.filter(r => kind(r) === k).map(idx); return g.length ? `${g.length}: ${out(mean(g))}` : '0: -'; });
    console.log(`| ${ai} | ${out(mean(R.map(idx)))} (±${out(sd(R.map(idx)) / Math.sqrt(R.length))}) | ${cells.join(' | ')} |`);
  }
  if (route === 'long') {
    const T = [...all['A*'], ...all.TwoStage].filter(r => r.Result === 'Timeout');
    const comp = k => out(100 * mean(T.map(r => parts(r)[k])), 0);
    const C = [...all['A*'], ...all.TwoStage].filter(r => kind(r) === '잡혀서 게임 오버');
    const compC = k => out(100 * mean(C.map(r => parts(r)[k])), 0);
    console.log(`요소 평균(%, 두 AI 합) — 시간 초과 ${T.length}판: 목숨 ${comp('L')} · 압박 ${comp('P')} · 몰림 ${comp('E')} · 포위 ${comp('S')} | 잡혀서 게임 오버 ${C.length}판: 목숨 ${compC('L')} · 압박 ${compC('P')} · 몰림 ${compC('E')} · 포위 ${compC('S')}`);
  }
}
