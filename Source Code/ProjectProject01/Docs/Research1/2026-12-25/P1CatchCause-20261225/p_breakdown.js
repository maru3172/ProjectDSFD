// Outcome breakdown of bot-match ladder logs: node p_breakdown.js <Logs dir> <folder>[,<folder>...] ...
// One group per argument (comma-joined folders). Counts each run once (last finished line wins).
const fs = require('fs'), path = require('path');
const [dir, ...groups] = process.argv.slice(2);
for (const g of groups) {
  const runs = new Map();
  for (const folder of g.split(',')) {
    const d = path.join(dir, folder); if (!fs.existsSync(d)) continue;
    for (const f of fs.readdirSync(d).filter(f => f.endsWith('.log'))) {
      const text = fs.readFileSync(path.join(d, f), 'latin1').replace(/\0/g, '');
      for (const line of text.split(/\r?\n/)) {
        const m = line.match(/Display: \[BotSim\] Run=(Ladder\.\w+\.Run\d+) (.*)$/); if (!m || /Result=Unfinished/.test(line)) continue;
        const kv = {}; for (const p of m[2].split(' ')) { const i = p.indexOf('='); if (i > 0) kv[p.slice(0, i)] = p.slice(i + 1); }
        runs.set(folder + ":" + m[1], kv);
      }
    }
  }
  const count = {}; let timeouts = 0, secs = [];
  for (const kv of runs.values()) {
    const lead = (kv.Lead || '-').split('@')[0];
    const k = `${kv.Result} lead=${lead}`; count[k] = (count[k] || 0) + 1;
    if (+kv.MatchSeconds >= 1800) timeouts++; secs.push(+kv.MatchSeconds);
  }
  secs.sort((a, b) => a - b);
  console.log(`== ${g} (${runs.size} runs) median ${secs[Math.floor(secs.length / 2)]} s, at 1800 s: ${timeouts}`);
  for (const [k, v] of Object.entries(count).sort((a, b) => b[1] - a[1])) console.log(`  ${k}: ${v}`);
}
