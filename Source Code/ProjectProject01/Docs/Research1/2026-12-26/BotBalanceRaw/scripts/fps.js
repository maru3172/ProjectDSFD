// Real frames per second from UE log prefixes [YYYY.MM.DD-HH.MM.SS:mmm][frame%1000]. usage: node fps.js <log>...
const fs=require('fs');
for(const f of process.argv.slice(2)){const r=[];let pt=null,pf=null;
 for(const l of fs.readFileSync(f,'latin1').replace(/\0/g,'').split(/\r?\n/)){const m=l.match(/^\[(\d+)\.(\d+)\.(\d+)-(\d+)\.(\d+)\.(\d+):(\d+)\]\[\s*(\d+)\]/);if(!m)continue;
  const t=((+m[4])*3600+(+m[5])*60+(+m[6]))+(+m[7])/1000,fr=+m[8];
  if(pt!==null&&t-pt>0.5&&t-pt<3&&fr!==pf){let d=fr-pf;if(d<0)d+=1000;if(d>0&&d<900)r.push(d/(t-pt));}pt=t;pf=fr;}
 r.sort((a,b)=>a-b);console.log(f.split(/[\/]/).slice(-2).join('/'),'samples',r.length,'fps median',r.length?r[r.length>>1].toFixed(1):'-','p10',r.length?r[Math.floor(r.length*.1)].toFixed(1):'-');}
