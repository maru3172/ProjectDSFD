// Frame time distribution from GameThread FEngineLoop::Tick events, plus audio timer totals per second.
const fs=require('fs'),path=require('path');const dir=process.argv[2];
const q=(a,p)=>a[Math.min(a.length-1,Math.floor(p*a.length))];
for(const n of ['Baseline','Combined']){
  const rows=fs.readFileSync(path.join(dir,n+'-gameframes.csv'),'utf8').trim().split(/\r?\n/).slice(1).map(l=>l.split(','));
  const all=rows.map(r=>+r[4]*1000);const span=all.reduce((s,x)=>s+x,0)/1000;
  const steady=all.filter(x=>x<250).sort((a,b)=>a-b);const loads=all.filter(x=>x>=250);
  const mean=steady.reduce((s,x)=>s+x,0)/steady.length;
  const stats=fs.readFileSync(path.join(dir,n+'-timerstats.csv'),'utf8').split(/\r?\n/);
  const t=name=>{const l=stats.find(x=>x.startsWith(name+','));return l?l.split(','):null};
  const au=t('FAudioDevic_Update'),rb=t('FAudioRenderScheduler::RenderBlock'),us=t('FAudioDevice_UpdateSources');
  console.log(`${n}: frames ${all.length} (span ${span.toFixed(0)} s), steady ${steady.length}, loads>=250ms ${loads.length} (max ${Math.max(...loads,0).toFixed(0)} ms) | steady mean ${mean.toFixed(2)} p50 ${q(steady,.5).toFixed(2)} p95 ${q(steady,.95).toFixed(2)} p99 ${q(steady,.99).toFixed(2)} max ${steady[steady.length-1].toFixed(1)} ms | >33.3ms ${(100*steady.filter(x=>x>33.3).length/steady.length).toFixed(2)}% >50ms ${(100*steady.filter(x=>x>50).length/steady.length).toFixed(2)}% | audio update ${(1000*+au[3]/span).toFixed(2)} ms/s (avg ${(1000*+au[6]).toFixed(3)} ms x${au[1]}), mixer render ${(1000*+rb[3]/span).toFixed(2)} ms/s (avg ${(1000*+rb[6]).toFixed(3)} ms), update sources avg ${(1000*+us[6]).toFixed(3)} ms`);
}
