const fs = require('fs'), path = require('path');
const read = f => fs.readFileSync(f, 'latin1').replace(/\0/g, '').split(/\r?\n/).filter(l => l.includes('[SingleSim] Run=') && !l.includes('LogAutomationController'))
  .map(l => Object.fromEntries([...l.slice(l.indexOf('[SingleSim] Run=') + 12).matchAll(/(\w+)=([^ ]+)/g)].map(m => [m[1], isNaN(+m[2]) ? m[2] : +m[2]])));
const mean = a => a.reduce((s, x) => s + x, 0) / a.length;
for (const f of ['short_astar', 'short_twostage', 'long_astar', 'long_twostage']) {
  const R = read(path.join(process.argv[2], f + '.log'));
  const tiers = R.map(r => String(r.Tiers).split('/').map(Number));
  const tm = [0, 1, 2, 3].map(i => mean(tiers.map(t => t[i])).toFixed(1)).join(' / ');
  console.log(`${f.padEnd(15)} n=${R.length} dur=${mean(R.map(r => r.Duration)).toFixed(0)}s catches=${mean(R.map(r => r.Catches)).toFixed(2)} crowd=${mean(R.map(r => r.Crowd)).toFixed(1)} roamCrowd=${mean(R.map(r => r.RoamCrowd)).toFixed(1)} searchCrowd=${mean(R.map(r => r.SearchCrowd)).toFixed(1)} tiers(0/1/2/3)=${tm} distAssign=${mean(R.map(r => r.DistAssign)).toFixed(1)} engaged=${mean(R.map(r => r.Engaged)).toFixed(1)}`);
}
