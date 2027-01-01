// 12-26 F10 small edits: shoulder fields, glance while walking, [BotCaught] Shoulder count. usage: node f10_patch.js <Source/ProjectProject01>
const fs=require('fs'),path=require('path');const root=process.argv[2];
const edit=(rel,fn)=>{const f=path.join(root,rel);let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');const t=fn(s);if(t===s)throw new Error('no change '+rel);fs.writeFileSync(f,crlf?t.replace(/\n/g,'\r\n'):t);console.log('ok',rel);};
const once=(s,a,b,tag)=>{const n=s.split(a).length-1;if(n!==1)throw new Error(`${tag}: x${n}`);return s.replace(a,b);};
edit('Public/ProjectMatchBots.h',s=>once(s,'    double WatchSince=-1,LookAwayUntil=0;','    double WatchSince=-1,LookAwayUntil=0;\n    double ShoulderAt=0,ShoulderUntil=0;int32 ShoulderChecks=0; // Shoulder check (2026-12-26): next check, glance end, checks so far.','brain'));
edit('Private/ProjectMatchBots.cpp',s=>{
 s=once(s,'                B.LookAwayUntil=Now+.8f+.2f*B.Policy.Random();B.WatchSince=-1;Watching=false;++B.ShoulderChecks;','                B.LookAwayUntil=Now+.8f+.2f*B.Policy.Random();B.ShoulderUntil=B.LookAwayUntil;B.WatchSince=-1;Watching=false;++B.ShoulderChecks;','until');
 s=once(s,'    if(Watching&&!Danger)Look=U(Views[WatchIndex].Position)-Pawn->GetPawnViewLocation();\n','    if(Watching&&!Danger)Look=U(Views[WatchIndex].Position)-Pawn->GetPawnViewLocation();\n    // Shoulder check (2026-12-26): the glance holds while walking too (an ordinary look-away only turns the head when standing).\n    if(Now<B.ShoulderUntil&&!Danger)Look=B.GlanceDirection;\n','look');
 s=once(s,'TacticFor=%d PartnerDist=%.1f PartnerOut=%d"),','TacticFor=%d PartnerDist=%.1f PartnerOut=%d Shoulder=%d"),','fmt');
 s=once(s,'static_cast<int32>(Dead->TacticFor),PartnerDist,PartnerOut);','static_cast<int32>(Dead->TacticFor),PartnerDist,PartnerOut,Dead->ShoulderChecks);','args');
 return s;});
