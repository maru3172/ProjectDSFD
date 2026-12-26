// Unpacks every archive from <dir> into <tmp> and compares each file with MANIFEST.tsv. usage: node verify_raw.js <dir> <tmp>
const fs=require('fs'),path=require('path'),c=require('crypto'),{execFileSync}=require('child_process');const [dir,tmp]=process.argv.slice(2);
const rows=fs.readFileSync(path.join(dir,'MANIFEST.tsv'),'utf8').trim().split('\n').slice(1).map(l=>l.split('\t'));let ok=0,bad=[],runs=0;
for(const a of new Set(rows.map(r=>r[0]))){const t=path.join(tmp,a);fs.rmSync(t,{recursive:true,force:true});fs.mkdirSync(t,{recursive:true});execFileSync('tar',['--force-local','-xJf',path.join(dir,a+'.tar.xz').split(path.sep).join('/'),'-C',t.split(path.sep).join('/')]);
 for(const [,f,b,h] of rows.filter(r=>r[0]===a)){const p=path.join(t,f);const d=fs.existsSync(p)?fs.readFileSync(p):null;if(d&&d.length===+b&&c.createHash('sha256').update(d).digest('hex')===h)ok++;else bad.push(a+'/'+f);
  if(d&&f.endsWith('.log')){}}
 const byFolder={};for(const [,f] of rows.filter(r=>r[0]===a)){if(!f.endsWith('.log'))continue;const s=fs.readFileSync(path.join(t,f),'latin1').replace(/\0/g,'');const k=f.split('/')[0];byFolder[k]??=new Set();for(const m of s.matchAll(/Display: \[BotSim\] Run=(Ladder\S+)/g))byFolder[k].add(m[1]);}
 runs+=Object.values(byFolder).reduce((n,s)=>n+s.size,0);fs.rmSync(t,{recursive:true,force:true});}
console.log(`files identical ${ok}/${rows.length}, different ${bad.length} ${bad.slice(0,5).join(' ')} | games inside ${runs}`);process.exit(bad.length?1:0);
