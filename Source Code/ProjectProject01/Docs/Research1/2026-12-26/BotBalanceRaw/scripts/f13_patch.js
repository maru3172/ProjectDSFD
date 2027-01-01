const fs=require('fs');const f=process.argv[2];let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');const once=(a,b)=>{const n=s.split(a).length-1;if(n!==1)throw new Error(n+'x '+a.slice(0,60));s=s.replace(a,()=>b);};
const i=s.indexOf('    // 2026-12-26 F11, straight interpolation'),j=s.indexOf('    return TeamCell(S,D);',i);if(i<0||j<0)throw new Error('block');
s=s.slice(0,i)+`    // M3 (2026-12-26 F11): straight line between 9 parked 64.2% and 8 parked 42.5% wins, target 50 -> .35 (50.8% on 120 games).
    // P (2026-12-27 F13): random share per game on the build where a helper left alone opens its shutter, 60-180 games a cell.
    // P2 86.7% at 0 -> -.45 for 70; P3 58% at any share -> -.5 for 55; P4 -> -1 (always one fewer) for 40; P5 24.2% at any
    // share, target 25 -> 0. P1 parks 9 of 9 already.
    static constexpr float S[TeamCount][5]={{0,0,0,0,0},{0,0,0,0,0},{0,0,.35f,0,0},{0,-.45f,-.5f,-1.f,0},{0,0,0,0,0},{0,0,0,0,0},{0,0,0,0,0}};
`+s.slice(j);
once('// Fewer than 3 is never used: the match needs a swarm, and the affixes pick two bodies at once.\n',`// Fewer than 3 is never used: the match needs a swarm, and the affixes pick two bodies at once.
// S row (2026-12-27 F13): random 3-10 bodies per game, 420 games, one body = about 4 points. S3 above S2 is deliberate (user):
// hitting the win rate comes before a count that only falls with the level. M and P did not follow the count, so they keep 10.
`);
once('static constexpr int N[3][5]={{10,10,10,10,10},{10,10,10,10,10},{10,10,10,10,10}};','static constexpr int N[3][5]={{10,10,10,10,10},{10,10,10,10,10},{7,5,8,5,3}};');
fs.writeFileSync(f,crlf?s.replace(/\n/g,'\r\n'):s);
