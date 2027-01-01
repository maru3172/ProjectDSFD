const fs=require('fs');const lines=fs.readFileSync(process.argv[2],'utf8').split('\n');const out=[];
for(const l of lines){let o;try{o=JSON.parse(l)}catch{continue}
if(o.type!=='user'||o.isMeta||o.isCompactSummary)continue;const c=o.message&&o.message.content;let t='';
if(Array.isArray(c)){if(c.some(x=>x&&x.type==='tool_result'))continue;t=c.filter(x=>x&&x.type==='text').map(x=>x.text).join(' ')}else t=c||'';
t=t.trim();if(!t||t.startsWith('<command')||t.startsWith('<local-command')||t.startsWith('This session is being continued')||t.startsWith('<system-reminder>')&&!t.includes('</system-reminder>\n'))continue;
t=t.replace(/<system-reminder>[\s\S]*?<\/system-reminder>/g,'').trim();if(!t)continue;
out.push((o.timestamp||'').slice(0,16)+' | '+t.replace(/\n/g,' ⏎ ').slice(0,260))}
console.log(out.length);console.log(out.join('\n'));
