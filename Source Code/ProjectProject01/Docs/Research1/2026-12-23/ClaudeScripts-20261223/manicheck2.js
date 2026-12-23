// For each branch: every MANIFEST.tsv row handled as "copied" must exist, and every "lines extracted" row must have its .lines.txt.
const {execFileSync}=require('child_process');const git=(...a)=>execFileSync('git',a,{encoding:'utf8',maxBuffer:1<<28});
for(const b of process.argv.slice(2)){
  const files=new Set(git('ls-tree','-r','--name-only','-z','origin/'+b).split('\0'));
  let copied=0,lines=0,local=0,miss=[];
  for(const m of [...files].filter(f=>/Docs\/Research1\/.*\/MANIFEST\.tsv$/.test(f))){
    const d=m.slice(0,m.lastIndexOf('/'));
    for(const line of git('show','origin/'+b+':'+m).split(/\r?\n/).slice(1)){
      const [p,,,h]=line.split('\t'); if(!p)continue;
      if(/^copied/.test(h)){copied++; if(!files.has(d+'/'+p))miss.push(p);}
      else if(/^lines extracted/.test(h)){lines++; if(!files.has(d+'/'+p+'.lines.txt'))miss.push(p+'.lines.txt');}
      else local++;
    }
  }
  console.log(b.padEnd(28),'copied',copied,'lines',lines,'local',local,'missing',miss.length,miss.slice(0,3).join(' '));
}
