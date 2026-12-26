// Hides personal data in a folder of log files, in place: Windows user name, PC name, home network address, machine login id, MAC address.
// Nothing else changes (same number of lines). usage: node redact.js <dir> <user> <pc> ; prints counts only
const fs=require('fs'),path=require('path');const [dir,user,pc]=process.argv.slice(2);const q=s=>s.replace(/[^A-Za-z0-9]/g,c=>'\u005c'+c);
const RULES=[['pc',new RegExp(q(pc),'gi'),'PC'],['user',new RegExp('(?<![A-Za-z0-9_])'+q(user)+'(?![A-Za-z0-9_])','gi'),'USER'],['lan',/192[.]168[.][0-9]{1,3}[.][0-9]{1,3}/g,'192.168.x.x'],
 ['loginid',/(login_?id[^a-z0-9]{1,8})[0-9a-f]{32}/gi,(m,a)=>a+'ID'],['mac',/(?<![0-9A-Fa-f:-])(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}(?![0-9A-Fa-f:-])/g,'MAC'],['linklocal',/fe80:[0-9a-f:]+/gi,'fe80::xx']];
const n={},fl={};let files=0;const walk=d=>{for(const e of fs.readdirSync(d,{withFileTypes:true})){const p=path.join(d,e.name);if(e.isDirectory()){walk(p);continue;}files++;const b=fs.readFileSync(p);const u16=b.length>1&&b[0]===0xff&&b[1]===0xfe;const enc=u16?'utf16le':'latin1';const s=b.toString(enc);let t=s;
 for(const [k,r,to] of RULES)t=t.replace(r,(...a)=>{n[k]=(n[k]||0)+1;(fl[k]??=new Set()).add(p);return typeof to==='function'?to(...a):to;});if(t!==s){if(t.split('\n').length!==s.split('\n').length)throw new Error('line count changed '+p);fs.writeFileSync(p,Buffer.from(t,enc));}}};walk(dir);
console.log(`files ${files} | `+(Object.keys(n).map(k=>`${k} ${n[k]} in ${fl[k].size}`).join(', ')||'nothing to hide'));
