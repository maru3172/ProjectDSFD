// 12-26 (가): shape of catches by a body the survivor bot never knew (CatcherKnown=0). usage: node unseen_diag.js <Logs dir> <folder>[,...]
const fs=require('fs'),path=require('path');const [dir,g]=process.argv.slice(2);
const kv=s=>{const o={};for(const p of s.trim().split(/\s+/)){const i=p.indexOf('=');if(i>0)o[p.slice(0,i)]=p.slice(i+1);}return o;};
const rows=[];for(const folder of g.split(',')){const d=path.join(dir,folder);if(!fs.existsSync(d))continue;
 for(const f of fs.readdirSync(d).filter(f=>f.endsWith('.log'))){let pend=null;
  for(const line of fs.readFileSync(path.join(d,f),'latin1').replace(/\0/g,'').split(/\r?\n/)){let m;
   if((m=line.match(/\[CatchBy\] (.*)$/))){pend=kv(m[1].replace(/EMultiplayMannequin(Activity|Command)::/g,''));continue;}
   if((m=line.match(/\[BotCaught\] (.*)$/))){rows.push({c:kv(m[1]),by:pend});pend=null;}}}}
const U=rows.filter(r=>r.c.CatcherKnown==='0');const n=U.length;const pct=k=>`${k} (${(100*k/n).toFixed(0)}%)`;
const cnt=(f)=>{const o={};for(const r of U){const k=f(r);o[k]=(o[k]||0)+1;}return Object.entries(o).sort((a,b)=>b[1]-a[1]).map(([k,v])=>`${k} ${pct(v)}`).join(', ');};
console.log(`${g}: all catches ${rows.length}, never-known catcher ${n}`);
console.log(' catcher in front (dot):',cnt(r=>{const v=+r.c.CatcherInFront;return !isFinite(v)?'?':v>.5?'front(>.5)':v>-.2?'side':'behind(<-.2)';}));
console.log(' victim disciplined:',cnt(r=>r.c.Disciplined),' | looking away:',cnt(r=>r.c.LookingAway));
console.log(' victim watching another body:',cnt(r=>r.c.TrackedFrozen==='1'?'frozen one':r.c.WatchFor&&+r.c.WatchFor>0?'some':'none'));
console.log(' bodies within 5 m:',cnt(r=>{const v=+r.c.BodiesWithin5m;return v>=3?'3+':String(v);}),' | known threats:',cnt(r=>{const v=+r.c.Threats;return v>=3?'3+':String(v);}));
console.log(' catcher activity:',cnt(r=>r.by?r.by.Activity:'?'),' | catcher command:',cnt(r=>r.by?r.by.Command:'?'));
console.log(' keys seen:',Object.keys(U[0]?U[0].c:{}).join(' '));
