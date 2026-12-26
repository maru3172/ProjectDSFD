// 12-26 balance sweep fit (rules in Docs/WorkLogs/2026-12-20_밸런스_새조건_15칸_측정.md, "한 번에 맞추기" section).
// usage: node sweep_fit.js <Logs dir> <folder>[,<folder>...] <M|P|S> <target %>
// Reads each ladder run's result line (last line per folder+run), its "Sweep=<knob>:<value>" and the win (M/P: a survivor escaped,
// S: mannequin win), fits logit(p) = a + b*value by Newton's method and prints the value where the curve meets the target.
const fs=require('fs'),path=require('path');
const [dir,groups,side,targetPct]=process.argv.slice(2);const target=+targetPct/100;
const runs=new Map();
for(const folder of groups.split(',')){const d=path.join(dir,folder);if(!fs.existsSync(d))continue;
  for(const f of fs.readdirSync(d).filter(f=>f.endsWith('.log')))
    for(const line of fs.readFileSync(path.join(d,f),'latin1').replace(/\0/g,'').split(/\r?\n/)){
      const m=line.match(/\[BotSim\] Run=(Ladder\S+) .*Result=(\S+).*Sweep=\d+:(-?[\d.]+)/);if(!m)continue;
      const win=side==='S'?m[2]==='MannequinWin':m[2]!=='MannequinWin';runs.set(folder+'/'+m[1],{x:+m[3],y:win?1:0});}}
const R=[...runs.values()];const n=R.length;if(n<10){console.log(`fit ${groups.split(',')[0]} n=${n}: too few runs`);process.exit(0);}
let a=0,b=0;for(let it=0;it<50;it++){let g0=0,g1=0,h00=0,h01=0,h11=0;
  for(const {x,y} of R){const p=1/(1+Math.exp(-(a+b*x)));const w=p*(1-p);g0+=y-p;g1+=(y-p)*x;h00+=w;h01+=w*x;h11+=w*x*x;}
  const det=h00*h11-h01*h01;if(!(det>0))break;const da=(h11*g0-h01*g1)/det,db=(h00*g1-h01*g0)/det;a+=da;b+=db;if(Math.abs(da)+Math.abs(db)<1e-9)break;}
let h00=0,h01=0,h11=0;for(const {x} of R){const p=1/(1+Math.exp(-(a+b*x)));const w=p*(1-p);h00+=w;h01+=w*x;h11+=w*x*x;}
const det=h00*h11-h01*h01,Vaa=h11/det,Vbb=h00/det,Vab=-h01/det,seB=Math.sqrt(Vbb),z=b/seB;
const L=Math.log(target/(1-target)),u=(L-a)/b;const du_da=-1/b,du_db=-(L-a)/(b*b);const seU=Math.sqrt(du_da*du_da*Vaa+du_db*du_db*Vbb+2*du_da*du_db*Vab);
const xs=R.map(r=>r.x).sort((p,q)=>p-q),lo=xs[0],hi=xs[n-1];const third=k=>{const s=lo+(hi-lo)*k/3,e=lo+(hi-lo)*(k+1)/3;const g=R.filter(r=>r.x>=s&&(k===2?r.x<=e:r.x<e));return `${s.toFixed(2)}~${e.toFixed(2)}: ${g.length?(100*g.reduce((t,r)=>t+r.y,0)/g.length).toFixed(1):'-'}% (${g.length})`;};
const ok=Math.abs(z)>=2&&u>=lo&&u<=hi;
console.log(`fit ${groups.split(',')[0]} n=${n} range ${lo.toFixed(3)}~${hi.toFixed(3)} | slope ${b.toFixed(3)} (SE ${seB.toFixed(3)}, z ${z.toFixed(1)}) | target ${targetPct}% at ${u.toFixed(3)} +- ${(1.645*seU).toFixed(3)} (90%) | ${ok?'USE':'NOT REACHABLE / WEAK'} | thirds: ${[0,1,2].map(third).join(' | ')}`);
