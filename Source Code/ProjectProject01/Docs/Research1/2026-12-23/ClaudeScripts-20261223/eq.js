const fs=require('fs'),path=require('path');const root=process.argv[2];
for(const ph of ['before','after']){const d=path.join(root,ph);const out={};
 for(const f of fs.readdirSync(d).filter(x=>/^(basic|chain)-\d+-r\d\.log$/.test(x))){const s=fs.readFileSync(path.join(d,f),'latin1').replace(/\0/g,'');
  const l=s.split(/\r?\n/).find(x=>x.includes('[SingleSim] Run=')&&!x.includes('LogAutomation'));const c=(s.match(/TimingCohort Count=\d+ Original=\d+ Hash=([0-9A-F]+)/)||[])[1];
  const g=n=>{const m=l&&l.match(new RegExp(' '+n+'=([^ ]+)'));return m?m[1]:'?'};const k=f.replace(/-r\d\.log$/,'');(out[k]=out[k]||[]).push(`${f.match(/r\d/)[0]}:${g('Result')}/dur${g('Duration')}/catch${g('Catches')}/eng${g('Engaged')}/roam${g('RoamShare')}/assign${g('DistAssign')}/cohort${c}`);}
 console.log('== '+ph);for(const k of Object.keys(out).sort())console.log(k,out[k].sort().join(' | '));}
