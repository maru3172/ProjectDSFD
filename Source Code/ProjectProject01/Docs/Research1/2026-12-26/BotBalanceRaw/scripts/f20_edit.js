const fs=require('fs');const d=process.argv[2];const edit=(p,rs)=>{let s=fs.readFileSync(p,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');for(const [a,b] of rs){if(s.split(a).length!==2)throw new Error((s.split(a).length-1)+'x '+a.slice(0,60));s=s.replace(a,()=>b)}fs.writeFileSync(p,crlf?s.replace(/\n/g,'\r\n'):s)};
edit(d+'/Public/ProjectAdaptiveBotPolicy.h',[
['{0,-.3f,-.47f,-.75f,-.25f}','{0,-.3f,-.455f,-.75f,-.25f}'],
['(54 to 56% by either value and by the usual slope).\n','(54 to 56% by either value and by the usual slope).\n    // F20 (2027-01-01): P3 -.47 gave 51.7%. All 720 games (-.5 50.4%, -.47 51.7%, -.4 62.5%) put 55% at -.455 with any slope from 1.7 to 5.2.\n'],
['{5,5,7,6.1f,4.6f}','{5,5,7,5.85f,4.6f}'],
['and with 7 gave 66.7% (48).\n','and with 7 gave 66.7% (48).\n// F20 (2027-01-01): S4 6.1 gave 48.3% -> 5.85. All 1200 games: 5 gave 39.6% (240), 6 gave 44.4% (646), 7 gave 55.4% (314).\n']]);
edit(d+'/Private/ProjectAdaptiveBotPolicyTests.cpp',[
['int Sevens=0,Fives=0;','int Sixes=0,Fives=0;'],['(Four==6||Four==7)','(Four==5||Four==6)'],['Sevens+=Four==7;','Sixes+=Four==6;'],
['std::abs(Sevens-100)<=1','std::abs(Sixes-850)<=1'],
['S4 plays 7 mannequins in a tenth of the matches and 6 otherwise','S4 plays 6 mannequins in 17 of 20 matches and 5 otherwise']]);console.log('edited');
