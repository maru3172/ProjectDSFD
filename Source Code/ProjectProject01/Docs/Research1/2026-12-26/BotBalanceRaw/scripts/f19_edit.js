const fs=require('fs');const d=process.argv[2];const edit=(p,rs)=>{let s=fs.readFileSync(p,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');for(const [a,b] of rs){if(s.split(a).length!==2)throw new Error((s.split(a).length-1)+'x '+a.slice(0,60));s=s.replace(a,()=>b)}fs.writeFileSync(p,crlf?s.replace(/\n/g,'\r\n'):s)};
edit(d+'/Public/ProjectAdaptiveBotPolicy.h',[
['{0,-.3f,-.4f,-.75f,-.25f}','{0,-.3f,-.47f,-.75f,-.25f}'],
['    // middle of the five cells measured at two or more shares (1.7 logits a whole body).\n','    // middle of the five cells measured at two or more shares (1.7 logits a whole body).\n    // F19 (2027-01-01): P3 -.4 gave 62.5% (55) and -.5 had given 50.4%, 240 games each -> -.47 (54 to 56% by either value and by the usual slope).\n'],
['{5,5,7,6.2f,4.6f}','{5,5,7,6.1f,4.6f}'],
['target 30 -> 4.6.\n','target 30 -> 4.6.\n// F19 (2027-01-01): S4 6.2 gave 49.2% -> 6.1. Its matches with 6 gave 44.8% (192) and with 7 gave 66.7% (48).\n']]);
edit(d+'/Private/ProjectAdaptiveBotPolicyTests.cpp',[
['std::abs(Sevens-200)<=1','std::abs(Sevens-100)<=1'],
['S4 plays 7 mannequins in a fifth of the matches','S4 plays 7 mannequins in a tenth of the matches']]);console.log('edited');
