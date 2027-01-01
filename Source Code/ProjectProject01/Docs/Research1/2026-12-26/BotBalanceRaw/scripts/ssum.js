// Summarize [SingleSim] Run= lines from one or more logs. Pairs runs by number (same route) between variants.
const fs = require('fs');
const rows = [];
for (const f of process.argv.slice(2)) {
  for (const line of fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/)) {
    const i = line.indexOf('[SingleSim] Run=');
    if (i < 0 || line.includes('LogAutomationController')) continue;
    const kv = Object.fromEntries([...line.slice(i + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]]));
    kv.N = +kv.Run.match(/Run(\d+)$/)[1];
    rows.push(kv);
  }
}
const mean = a => a.reduce((s, x) => s + x, 0) / a.length;
const sd = a => a.length > 1 ? Math.sqrt(a.reduce((s, x) => s + (x - mean(a)) ** 2, 0) / (a.length - 1)) : 0;
const se = a => sd(a) / Math.sqrt(a.length);
const f = (a, d = 1) => `${mean(a).toFixed(d)} (±${se(a).toFixed(d)})`;
for (const kind of ['Partner', 'Chase']) {
  const k = rows.filter(r => r.Kind === kind);
  if (!k.length) continue;
  const variants = [...new Set(k.map(r => r.Variant))];
  console.log(`== ${kind}`);
  for (const v of variants) {
    const r = k.filter(x => x.Variant === v);
    const esc = r.filter(x => x.Result === 'Escaped').length, caught = r.filter(x => x.Result === 'Caught').length;
    const p = esc / r.length;
    const fc = r.filter(x => x.FirstCatch >= 0).map(x => x.FirstCatch).sort((a, b) => a - b);
    console.log(`${v}: n=${r.length} escaped=${esc} caught=${caught} timeout=${r.length - esc - caught} survival=${(100 * p).toFixed(1)}% (±${(100 * Math.sqrt(p * (1 - p) / r.length)).toFixed(1)})`
      + ` catches=${f(r.map(x => x.Catches), 2)} firstCatchMedian=${fc.length ? fc[Math.floor(fc.length / 2)].toFixed(1) : '-'}(${fc.length} runs)`
      + ` duration=${f(r.map(x => x.Duration))} pressure=${f(r.map(x => x.Pressure))} clump=${f(r.map(x => x.Clump), 2)} surround=${f(r.map(x => x.Surround), 2)}`
      + ` lookDecisions=${f(r.map(x => x.LookDecisions))} lookBacks=${f(r.map(x => x.LookBacks))} cover=${f(r.map(x => x.CoverPct))}`
      + ` separations=${f(r.map(x => x.Separations), 2)} partnerGone=${r.filter(x => x.PartnerGone >= 0).length}`);
  }
  for (let ia = 0; ia < variants.length; ia++) for (let ib = ia + 1; ib < variants.length; ib++) {
    const a = variants[ia], b = variants[ib], A = new Map(k.filter(x => x.Variant === a).map(x => [x.N, x])), B = new Map(k.filter(x => x.Variant === b).map(x => [x.N, x]));
    const ns = [...A.keys()].filter(n => B.has(n));
    const paired = key => { const d = ns.map(n => A.get(n)[key] - B.get(n)[key]); return `${mean(d).toFixed(2)} t=${(mean(d) / (se(d) || 1e-9)).toFixed(2)}`; };
    let onlyA = 0, onlyB = 0;
    for (const n of ns) { const ea = A.get(n).Result === 'Escaped', eb = B.get(n).Result === 'Escaped'; if (ea && !eb) onlyA++; if (eb && !ea) onlyB++; }
    console.log(`paired ${a}-${b} over ${ns.length} routes: catches ${paired('Catches')} pressure ${paired('Pressure')} clump ${paired('Clump')} surround ${paired('Surround')} lookDecisions ${paired('LookDecisions')} lookBacks ${paired('LookBacks')} cover ${paired('CoverPct')} separations ${paired('Separations')}; survival discordant: only ${a} escaped=${onlyA}, only ${b} escaped=${onlyB}`);
  }
}
