// 12-24 item 2 before/after: per run, test result, BodyOnly pairs/mismatches at the start and end, and the usual relevant-pair audit.
const fs=require('fs'),path=require('path');const dir=process.argv[2];
const out=['| 빌드 | 실행 | 결과 | 몸 기준만 가까운 셔터 (시작) | 그중 다름 (시작) | 몸 기준만 (끝) | 그중 다름 (끝) | 관련 쌍 불일치 (시작 / 끝) |','|---|---|---|---|---|---|---|---|'];
const sum={before:[0,0,0,0,0],after:[0,0,0,0,0],after2:[0,0,0,0,0]};const NAME={before:"수정 전",after:"1차 수정(역할 이름 조건)",after2:"2차 수정(보는 몸)"};
for(const f of fs.readdirSync(dir).filter(x=>/^(before|after2|after)-lag\d+-loss\d+-r\d+\.log$/.test(x)).sort()){
  const tag=f.split('-')[0];const L=fs.readFileSync(path.join(dir,f),'latin1').replace(/\0/g,'').split(/\r?\n/);
  const one=re=>{for(const l of L){const m=l.match(re);if(m)return m;}return null;};
  const res=(one(/Test Completed\. Result=\{(\w+)\}/)||[])[1]||'none';
  const bi=one(/BodyOnly When=Initial MannequinClients=(\d+) Pairs=(\d+) Mismatches=(\d+)/),bf=one(/BodyOnly When=Final MannequinClients=(\d+) Pairs=(\d+) Mismatches=(\d+)/);
  const ai=one(/\[ShutterRepl\] Initial RelevantMismatches=(\d+) RelevantPairs=(\d+)/),af=one(/FinalRelevantMismatches=(\d+) RelevantPairs=(\d+)/);
  out.push(`| ${NAME[tag]} | ${f.replace(/^(before|after2|after)-/,'').replace('.log','')} | ${res} | ${bi?bi[2]:'-'} | ${bi?bi[3]:'-'} | ${bf?bf[2]:'-'} | ${bf?bf[3]:'-'} | ${ai?ai[1]+'/'+ai[2]:'-'} · ${af?af[1]+'/'+af[2]:'-'} |`);
  const s=sum[tag];s[0]++;s[1]+=bi?+bi[2]:0;s[2]+=bi?+bi[3]:0;s[3]+=bf?+bf[2]:0;s[4]+=bf?+bf[3]:0;
}
for(const t of ['before','after','after2'])out.push(`- ${NAME[t]} ${sum[t][0]}번: 몸 기준만 가까운 셔터 시작 ${sum[t][1]}쌍 중 다름 ${sum[t][2]}, 끝 ${sum[t][3]}쌍 중 다름 ${sum[t][4]}`);
console.log(out.join('\n'));fs.writeFileSync(path.join(dir,'shutter_ab_report.md'),out.join('\n')+'\n');
