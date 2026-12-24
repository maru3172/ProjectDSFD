// Per lag/loss condition: toggle-to-client times (relevant clients) and catch-up times, from [ShutterRepl] lines.
const fs=require('fs'),path=require('path');const dir=process.argv[2];const q=(a,p)=>a[Math.min(a.length-1,Math.floor(p*a.length))];const out=[];
const conds={};
for(const f of fs.readdirSync(dir).filter(f=>/^ShutterReplication-lag\d+-loss\d+-r\d+\.log$/.test(f))){
  const c=f.match(/lag(\d+)-loss(\d+)/);const k=`${c[1]}ms/${c[2]}%`;const C=conds[k]=conds[k]||{t:[],u:[],catch:[],toggles:0,clients:0,runs:0,init:0,rel:0};C.runs++;
  const seen=new Set();
  for(const l of fs.readFileSync(path.join(dir,f),'latin1').split(/\r?\n/)){
    const i=l.indexOf('[ShutterRepl] ');if(i<0||!l.includes('LogAutomationController'))continue;const s=l.slice(i+14);if(seen.has(s))continue;seen.add(s);
    let m=s.match(/^Toggle=\d+ .* Ms:(.*)$/);if(m){C.toggles++;for(const v of m[1].trim().split(/\s+/)){const x=+v.split('=')[1];C.clients++;if(x>=0)C.t.push(x);else C.u.push(v);}continue;}
    m=s.match(/^CatchUp=\d+ .*RelevantAfterMove=1 Ms=([-\d.]+)/);if(m){C.catch.push(+m[1]);continue;}
    m=s.match(/^Initial RelevantMismatches=(\d+) RelevantPairs=(\d+)/);if(m){C.init+=+m[1];C.rel+=+m[2];}
  }
}
for(const [k,C] of Object.entries(conds)){const t=C.t.sort((a,b)=>a-b),c=C.catch.sort((a,b)=>a-b);
  out.push(`${k} runs=${C.runs} toggles=${C.toggles} clientChecks=${C.clients} seen=${t.length} notSeen=${C.u.length} | toggle ms med ${q(t,.5).toFixed(1)} p95 ${q(t,.95).toFixed(1)} max ${t[t.length-1].toFixed(1)} | catch-up n=${c.length} ms ${c.map(x=>x.toFixed(0)).join(',')} | initial relevant mismatches ${C.init}/${C.rel}`);}
console.log(out.join('\n'));fs.writeFileSync(path.join(dir,'summary.txt'),out.join('\n')+'\n');
