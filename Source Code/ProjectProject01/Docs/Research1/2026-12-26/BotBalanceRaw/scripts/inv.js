const fs=require('fs'),path=require('path');const [tr,...roots]=process.argv.slice(2);const tracked=fs.readFileSync(tr,'utf8').split('\n');const since=Date.parse('2026-12-23T00:00:00+09:00');
const names=new Set();for(const t of tracked){for(const s of t.split('/'))names.add(s);}
let miss=[],tot=0;for(const r of roots){const [tag,dir]=r.split('=');for(const e of fs.readdirSync(dir,{withFileTypes:true})){if(!e.isDirectory())continue;const d=path.join(dir,e.name);let bytes=0,late=0,runs=new Set(),logs=0;
 for(const f of fs.readdirSync(d)){const st=fs.statSync(path.join(d,f));if(!st.isFile())continue;bytes+=st.size;late=Math.max(late,st.mtimeMs);if(!f.endsWith('.log'))continue;logs++;if(st.mtimeMs<since)continue;const s=fs.readFileSync(path.join(d,f),'latin1').replace(/\0/g,'');for(const m of s.matchAll(/Display: \[BotSim\] Run=(Ladder\S+)/g))runs.add(m[1]);}
 if(late<since||!logs)continue;tot++;if(!names.has(e.name))miss.push({tag,n:e.name,g:runs.size,mb:bytes/1e6,at:new Date(late+9*36e5).toISOString().slice(5,16)});}}
console.log('folders since 12-23:',tot,'| missing on GitHub:',miss.length,'| games',miss.reduce((a,m)=>a+m.g,0),'| MB',miss.reduce((a,m)=>a+m.mb,0).toFixed(0));
for(const t of new Set(miss.map(m=>m.tag)))console.log(t+':',miss.filter(m=>m.tag===t).map(m=>`${m.n}(${m.g}, ${m.at})`).join(' '));
fs.writeFileSync(path.join(path.dirname(tr),'missing.json'),JSON.stringify(miss));
