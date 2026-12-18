// usage: node SummarizeCatchTiming.js <measurement dir>... (run in Saved/Logs, e.g. node ../../Tools/BalanceLadder/SummarizeCatchTiming.js R2M3 T7M3)
// Per measurement (and its b half): results, games with two catches, the gap from the first to the second catch, and how
// often an AI-driven body (not the possessed one) made the catch. Used on 2026-12-18 to read why the M3 endgame knob did not move M3.
const fs = require('fs'), path = require('path');
for (const g of process.argv.slice(2)) {
  let runs = [];
  for (const d of [g, g + 'b']) { if (!fs.existsSync(d)) continue; for (const f of fs.readdirSync(d).filter(x => x.endsWith('.log') && !x.startsWith('Lore'))) {
    let cur = [];
    for (const l of fs.readFileSync(path.join(d, f), 'latin1').replace(/\0/g, '').split(/\r?\n/)) {
      if (l.includes('LogAutomationController')) continue;
      const c = l.match(/\[BotCaught\] .*Seconds=(\d+) .*CatcherPlayer=(\d)/); if (c) cur.push({ t: +c[1], p: +c[2] });
      const r = l.match(/\[BotSim\] Run=\S+ .*Result=(\w+) .*MatchSeconds=(\d+)/); if (r) { runs.push({ res: r[1], end: +r[2], c: cur }); cur = []; }
    } } }
  const n = runs.length, two = runs.filter(r => r.c.length >= 2), gaps = two.map(r => r.c[1].t - r.c[0].t).sort((a, b) => a - b);
  const secondByAI = two.filter(r => r.c[1].p === 0).length, firstByAI = runs.filter(r => r.c.length).filter(r => r.c[0].p === 0).length;
  const res = {}; runs.forEach(r => res[r.res] = (res[r.res] || 0) + 1);
  console.log(`${g}: runs ${n} | results ${JSON.stringify(res)} | 2 catches ${two.length} | gap 1st->2nd median ${gaps[gaps.length >> 1]}s, <=12s ${gaps.filter(x => x <= 12).length} | 2nd catch by AI body ${secondByAI}/${two.length} | 1st by AI ${firstByAI}`);
}
