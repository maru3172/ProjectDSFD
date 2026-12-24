// Summarise [ShutterNav] cycle lines per frame-rate cap and direction: median / p95 / max of each latency, in ms and frames.
const fs=require('fs'),path=require('path');const dir=process.argv[2];const out=[];
const q=(a,p)=>a.length?a[Math.min(a.length-1,Math.floor(p*a.length))]:NaN;
for(const fps of ['fps60','fps30']){
  const rows=[];
  for(const f of fs.readdirSync(path.join(dir,fps)).filter(f=>/^run-\d+\.log$/.test(f))){
    const seen=new Set();
    for(const l of fs.readFileSync(path.join(dir,fps,f),'latin1').split(/\r?\n/)){
      const m=l.match(/\[ShutterNav\] Case=(\d+) Shutter=(\S+) Rep=(\d) Dir=(\w+) AreaMs=([-\d.]+) AreaFrames=(-?\d+) QueryMs=([-\d.]+) QueryFrames=(-?\d+) InvalidMs=([-\d.]+) UpdateMs=([-\d.]+) UpdateEvent=(\w+) LenOpen=(-?\d+) LenBefore=(-?\d+) LenAfter=(-?\d+)/);
      if(!m)continue;const k=f+m[1]+m[3]+m[4];if(seen.has(k))continue;seen.add(k);
      rows.push({run:f,c:+m[1],dir:m[4],area:+m[5],af:+m[6],query:+m[7],qf:+m[8],inv:+m[9],upd:+m[10],ev:m[11],open:+m[12],after:+m[14],shutter:m[2]});
    }
  }
  for(const dir of ['Lower','Raise']){
    const r=rows.filter(x=>x.dir===dir);const s=k=>r.map(x=>x[k]).filter(v=>v>=0).sort((a,b)=>a-b);
    const ev={};r.forEach(x=>ev[x.ev]=(ev[x.ev]||0)+1);
    const line=k=>{const a=s(k);return `${k} n=${a.length} med ${q(a,.5).toFixed(1)} p95 ${q(a,.95).toFixed(1)} max ${a[a.length-1].toFixed(1)}`;};
    const fr=k=>{const a=s(k);const c={};a.forEach(v=>c[v]=(c[v]||0)+1);return `${k} ${JSON.stringify(c)}`;};
    out.push(`${fps} ${dir} cycles=${r.length} | ${line('area')} | ${line('query')} | ${line('inv')} | ${line('upd')} | ${fr('af')} ${fr('qf')} | events ${JSON.stringify(ev)}`);
  }
  const shut={};rows.filter(x=>x.dir==='Lower').forEach(x=>shut[x.shutter]=`${x.open}->${x.after}`);out.push(`${fps} lengths open->lowered (mannequin) ${JSON.stringify(shut)}`);
}
console.log(out.join('\n'));fs.writeFileSync(path.join(dir,'summary.txt'),out.join('\n')+'\n');
