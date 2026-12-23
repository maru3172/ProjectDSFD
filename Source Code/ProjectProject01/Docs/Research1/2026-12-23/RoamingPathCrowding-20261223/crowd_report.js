// #122 check: per game metrics from [SingleSim] Run and Annulus lines; candidate - existing with 95% intervals.
const fs=require('fs'),path=require('path');const dir=process.argv[2];
const games={existing:[],candidate:[]};
for(const f of fs.readdirSync(dir).filter(x=>/^(existing|candidate)-\d+\.log$/.test(x))){
  const [v,seed]=f.replace('.log','').split('-');const s=fs.readFileSync(path.join(dir,f),'latin1').replace(/\0/g,'').split(/\r?\n/).filter(l=>!l.includes('LogAutomationController'));
  const runs={};for(const l of s){let m=l.match(/\[SingleSim\] Run=(\S+) .*Result=(\w+) Duration=([\d.]+) .*Catches=(\d+) .*Pressure=([\d.]+) .*Surround=([\d.]+)/);
    if(m){(runs[m[1]]=runs[m[1]]||{}).r={result:m[2],dur:+m[3],catches:+m[4],pressure:+m[5],surround:+m[6]};continue}
    m=l.match(/\[SingleSim\] Annulus Run=(\S+) .*GroupedShare=([-\d.]+) .*TightGroupedShare=([-\d.]+)/);if(m){(runs[m[1]]=runs[m[1]]||{}).a={g10:+m[2],g5:+m[3]}}}
  for(const [k,x] of Object.entries(runs))if(x.r)games[v].push({seed,run:k,...x.r,...(x.a||{g10:-1,g5:-1})});}
const mean=a=>a.reduce((s,x)=>s+x,0)/a.length,vr=a=>a.reduce((s,x)=>s+(x-mean(a))**2,0)/(a.length-1);
const M=[['5m 군집 비율 (%) — 주 지표',g=>g.g5>=0?100*g.g5:null,-1],['10m 군집 비율 (%)',g=>g.g10>=0?100*g.g10:null,-1],['평균 포위 방향 수',g=>g.surround,1],['위협 시간 비율 (%)',g=>g.dur>0?100*g.pressure/g.dur:null,1],['판당 포획',g=>g.catches,1],['판 길이 (초)',g=>g.dur,0]];
console.log(`games: existing ${games.existing.length}, candidate ${games.candidate.length}`);
console.log('| 지표 | 기존 | 후보 | 차이 [95% 구간] | 판정 |\n|---|---|---|---|---|');
for(const [n,g,dir] of M){const a=games.existing.map(g).filter(x=>x!=null),b=games.candidate.map(g).filter(x=>x!=null);
  const d=mean(b)-mean(a),h=1.96*Math.sqrt(vr(a)/a.length+vr(b)/b.length),lo=d-h,hi=d+h,clear=lo>0||hi<0;
  const v=!dir?(clear?'뚜렷한 차이':'차이 없음'):!clear?'차이를 말할 수 없음':(d*dir>0?'후보가 나음':'후보가 나쁨');
  console.log(`| ${n} | ${mean(a).toFixed(2)} (n=${a.length}) | ${mean(b).toFixed(2)} (n=${b.length}) | ${d>=0?'+':''}${d.toFixed(2)} [${lo.toFixed(2)} ~ ${hi.toFixed(2)}] | ${v} |`);}
for(const v of ['existing','candidate'])console.log(v,'results',JSON.stringify(games[v].reduce((o,g)=>(o[g.result]=(o[g.result]||0)+1,o),{})));
