// next ParkShare for one cell: own level on 240 games, slope from the cells of the same knob
const L=p=>Math.log(p/(100-p)),I=x=>100/(1+Math.exp(-x));
const slopes={M1:[[-.6,66.7],[-.25,80.0],[0,87.5]],M4:[[0,21.7],[.4,34.6],[.6,42.5]],M5:[[-.3,20.4],[0,30]],P2:[[-.45,62.5],[-.3,67.5],[0,86.7]],P4:[[-1,30.8],[-.75,40.6],[-.6,45]]};
let S=[];for(const [c,v] of Object.entries(slopes)){const mx=v.reduce((s,a)=>s+a[0],0)/v.length,my=v.reduce((s,a)=>s+L(a[1]),0)/v.length;const b=v.reduce((s,a)=>s+(a[0]-mx)*(L(a[1])-my),0)/v.reduce((s,a)=>s+(a[0]-mx)**2,0);S.push(b);console.log(c,'slope',b.toFixed(2))}
S.sort((a,b)=>a-b);const med=S[2];console.log('median slope',med.toFixed(2));
for(const [c,x,p,t] of [['M2',0,71.3,65],['P3',-.5,50.4,55],['P5',0,33.8,25]]){console.log(c,'now',x,p+'% target',t,'-> value by slope',[1.5,med,2.1].map(b=>b.toFixed(2)+': '+(x+(L(t)-L(p))/b).toFixed(2)).join(' | '));for(const d of c==='M2'?[-.15,-.2]:c==='P3'?[-.35,-.4]:[-.2,-.25,-.3])console.log('   ',d,'gives',[1.05,1.5,med,2.1].map(b=>I(L(p)+b*(d-x)).toFixed(1)).join(' / '))}
