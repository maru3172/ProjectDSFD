// For each branch: every MANIFEST.tsv row handled as "copied" must exist in the branch tree.
const {execFileSync}=require('child_process');const git=(...a)=>execFileSync('git',a,{encoding:'utf8',maxBuffer:1<<28});
for(const b of process.argv.slice(2)){
  const files=new Set(git('ls-tree','-r','--name-only','-z','origin/'+b).split('\0'));
  let tot=0,miss=[];
  for(const m of [...files].filter(f=>/Docs\/Research1\/.*\/MANIFEST\.tsv$/.test(f))){
    const d=m.slice(0,m.lastIndexOf('/'));
    for(const line of git('show','origin/'+b+':'+m).split(/\r?\n/).slice(1)){
      const [p,,,h]=line.split('\t'); if(!p||!/^copied/.test(h||''))continue; tot++;
      if(!files.has(d+'/'+p))miss.push(d.split('/').slice(-1)[0]+'/'+p);
    }
  }
  const ext={};for(const x of miss){const e=x.slice(x.lastIndexOf('.'));ext[e]=(ext[e]||0)+1;}
  console.log(b,'copied',tot,'missing',miss.length,JSON.stringify(ext));
}
