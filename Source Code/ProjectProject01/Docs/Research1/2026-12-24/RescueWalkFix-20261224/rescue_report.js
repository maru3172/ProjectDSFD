// 12-24 item 3: per run, result, wall time, step-8 walk time, the waypoint where a failed walk stopped, its speeds and the nearest pawn.
const fs=require('fs'),path=require('path');const dir=process.argv[2];const out=['| 실행 | 결과 | 걸린 시간 | 8단계 걷기 (초) | 멈춘 경유지 | 멈춘 시간 (초) | 서버 · 클라이언트 속도 | 가장 가까운 폰 |','|---|---|---|---|---|---|---|---|'];
const runs=fs.readFileSync(path.join(dir,'runs.log'),'utf8').split(/\r?\n/).filter(l=>l.includes('MultiplayerRescue'));
for(const r of runs){const name=r.match(/(MultiplayerRescue-\S+)/)[1],res=r.match(/result=(\w+)/)[1],wall=r.match(/wall=(\d+)s/)[1];
  const L=fs.readFileSync(path.join(dir,name+'.log'),'latin1').replace(/\0/g,'').split(/\r?\n/).filter(l=>l.includes('[RescueWalk]')).map(l=>l.slice(l.indexOf('[RescueWalk]'))).filter((l,i,a)=>a.indexOf(l)===i); // AddInfo lines are printed by LogAutomationController at the end of the test
  const last=L[L.length-1]||'',reached=L.filter(l=>l.includes('Reached'));const g=(l,k)=>(l.match(new RegExp(' '+k+'=(\\S+)'))||[])[1];
  const done=reached.length===6;const walk=done?g(reached[5],'WalkS'):'-';
  const near=(last.match(/Near=(.*)$/)||[])[1]||'-';const nearest=near==='-'?'-':near.trim().split(' ').map(x=>{const [n,d]=x.split('@');return [n,+d]}).sort((a,b)=>a[1]-b[1])[0];
  out.push(`| ${name.replace('MultiplayerRescue-','')} | ${res} | ${wall}초 | ${walk} | ${done?'-':g(last,'Waypoint')} | ${done?'-':g(last,'WaypointS')} | ${done?'-':g(last,'ServerSpeed')+' · '+g(last,'ClientSpeed')} | ${done||nearest==='-'?'-':nearest[0]+' '+nearest[1]+'cm'} |`);}
console.log(out.join('\n'));fs.writeFileSync(path.join(dir,'rescue_report.md'),out.join('\n')+'\n');
