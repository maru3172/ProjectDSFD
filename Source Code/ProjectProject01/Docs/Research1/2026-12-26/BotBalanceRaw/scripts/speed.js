const fs=require('fs'),path=require('path');
for(const dir of process.argv.slice(2)){let wall=0,match=0,n=0,start=null;
 for(const f of fs.readdirSync(dir).filter(x=>x.endsWith('.log'))){const t=fs.readFileSync(path.join(dir,f),'latin1').replace(/\0/g,'');
  let prev=null;for(const line of t.split('\n')){const m=line.match(/^\[(\d{4})\.(\d\d)\.(\d\d)-(\d\d)\.(\d\d)\.(\d\d):(\d+)\].*\[BotSim\] Run=Ladder\S+ .*MatchSeconds=(\d+)/);if(!m||line.includes("[log]"))continue;
   const ts=Date.UTC(+m[1],+m[2]-1,+m[3],+m[4],+m[5],+m[6],+m[7]);if(prev!==null){wall+=(ts-prev)/1000;match+=+m[8];n++;}prev=ts;}}
 console.log(path.basename(path.dirname(dir))+'/'+path.basename(dir),'runs',n,'wall/match',(wall/match).toFixed(3));}
