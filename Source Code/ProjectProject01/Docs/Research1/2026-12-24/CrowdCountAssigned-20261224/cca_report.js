// 12-24 candidate 2 check (from candidate 1 spread_report.js, plus CrowdDiag crowd seconds): per-game metrics from [SingleSim] Run and Annulus lines; candidate - existing with 95% intervals.
const fs=require('fs'),path=require('path');const dir=process.argv[2];const games={existing:[],candidate:[]};
for(const f of fs.readdirSync(dir).filter(x=>/^(existing|candidate)-\d+\.log$/.test(x))){
  const [v,seed]=f.replace('.log','').split('-');
  const lines=fs.readFileSync(path.join(dir,f),'latin1').replace(/\0/g,'').split(/\r?\n/).filter(l=>!l.includes('LogAutomationController'));
  const runs={};
  for(const l of lines){
    let m=l.match(/\[SingleSim\] Run=(\S+) .*Result=(\w+) Duration=([\d.]+) .*Catches=(\d+) .*Pressure=([\d.]+) .*Surround=([\d.]+).* DistAssign=(\d+) RoamShare=([-\d.]+) RoamGap=([-\d.]+)/);
    if(m){(runs[m[1]]=runs[m[1]]||{}).r={result:m[2],dur:+m[3],catches:+m[4],pressure:+m[5],surround:+m[6],dist:+m[7],share:+m[8],gap:+m[9]};continue;}
    m=l.match(/\[SingleSim\] Annulus Run=(\S+) .*GroupedShare=([-\d.]+) .*TightGroupedShare=([-\d.]+)/);if(m){(runs[m[1]]=runs[m[1]]||{}).a={g10:+m[2],g5:+m[3]};continue;}
    m=l.match(/\[SingleSim\] CrowdDiag Run=(\S+) .*AICrowd=([-\d.]+) AIBlindCrowd=([-\d.]+) RoamCrowd=([-\d.]+)/);if(m)(runs[m[1]]=runs[m[1]]||{}).c={ai:+m[2],blind:+m[3],crowd:+m[4]};
  }
  for(const [k,x] of Object.entries(runs))if(x.r)games[v].push({seed,run:k,...x.r,...(x.a||{g10:-1,g5:-1}),...(x.c||{ai:-1,blind:-1,crowd:-1})});
}
const mean=a=>a.reduce((s,x)=>s+x,0)/a.length,vr=a=>a.reduce((s,x)=>s+(x-mean(a))**2,0)/(a.length-1);
const M=[['무리에 든 비율 (%) — 주 지표',g=>g.share>=0?100*g.share:null,-1],['5m 군집 비율 (%)',g=>g.g5>=0?100*g.g5:null,-1],['10m 군집 비율 (%)',g=>g.g10>=0?100*g.g10:null,-1],
  ['가장 가까운 배회 마네킹 (m)',g=>g.gap>=0?g.gap:null,1],['분산 지시 (판당)',g=>g.dist,0],['무리 시간 (초, 측정 기준)',g=>g.crowd>=0?g.crowd:null,-1],['AI가 못 보는 무리 시간 (초)',g=>g.blind>=0?g.blind:null,-1],['AI 판정 대상 무리 시간 (초)',g=>g.ai>=0?g.ai:null,0],['평균 포위 방향 수 — 유지',g=>g.surround,1],['위협 시간 비율 (%) — 유지',g=>g.pressure,1],['판당 포획 — 유지',g=>g.catches,1],['판 길이 (초)',g=>g.dur,0]];
const out=[`games: existing ${games.existing.length}, candidate ${games.candidate.length}`,'| 지표 | 기존 | 후보 | 차이 [95% 구간] | 판정 |','|---|---|---|---|---|'];
for(const [n,g,dir] of M){const a=games.existing.map(g).filter(x=>x!=null),b=games.candidate.map(g).filter(x=>x!=null);
  const d=mean(b)-mean(a),h=1.96*Math.sqrt(vr(a)/a.length+vr(b)/b.length),lo=d-h,hi=d+h,clear=lo>0||hi<0;
  const v=!dir?(clear?'뚜렷한 차이':'차이 없음'):!clear?'차이를 말할 수 없음':(d*dir>0?'후보가 나음':'후보가 나쁨');
  out.push(`| ${n} | ${mean(a).toFixed(2)} (n=${a.length}) | ${mean(b).toFixed(2)} (n=${b.length}) | ${d>=0?'+':''}${d.toFixed(2)} [${lo.toFixed(2)} ~ ${hi.toFixed(2)}] | ${v} |`);}
for(const v of ['existing','candidate'])out.push(`${v} results ${JSON.stringify(games[v].reduce((o,g)=>(o[g.result]=(o[g.result]||0)+1,o),{}))}`);
console.log(out.join('\n'));fs.writeFileSync(path.join(dir,'report.md'),out.join('\n')+'\n');
