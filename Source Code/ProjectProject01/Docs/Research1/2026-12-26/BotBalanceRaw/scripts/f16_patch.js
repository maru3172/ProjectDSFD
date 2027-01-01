// usage: node f16_patch.js <ProjectAdaptiveBotPolicy.h> <M4 share>
const fs=require('fs');const [f,m4]=process.argv.slice(2);let s=fs.readFileSync(f,'utf8');const once=(a,b)=>{if(s.split(a).length!==2)throw new Error('x'+(s.split(a).length-1)+' '+a);s=s.replace(a,()=>b);};
once('{-.6f,0,.35f,.6f,0},{0,-.45f,-.5f,-.6f,0}',`{-.25f,0,.35f,${m4},-.3f},{0,-.3f,-.5f,-.75f,0}`);once('{7,5,7,5,5}}','{5,5,7,6,5}}');
once('    // P (2026-12-27 F13): random share','    // F16 (2026-12-29), sized with the games of the same cell where they exist: M1 -.6 gave 66.7% (target 80), M5 0 gave 30% (20), P2 -.45 gave 64.6% (70),\n    // P4 -.6 gave 45% (40).\n    // P (2026-12-27 F13): random share');
once('S3 gave 70.8% at 8.','S3 gave 70.8% at 8, S1 gave 95.4% at 7, S4 gave 39.6% at 5.');fs.writeFileSync(f,s);console.log('ok');
