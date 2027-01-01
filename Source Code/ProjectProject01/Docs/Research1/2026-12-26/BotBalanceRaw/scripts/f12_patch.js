// 12-27 F12: a helper bot left alone on a floor may open a shutter in its way. usage: node f12_patch.js <Source/ProjectProject01>
const fs=require('fs'),path=require('path');const root=process.argv[2];
const edit=(rel,fn)=>{const f=path.join(root,rel);let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');const t=fn(s);if(t===s)throw new Error('no change '+rel);fs.writeFileSync(f,crlf?t.replace(/\n/g,'\r\n'):t);console.log('ok',rel);};
const once=(s,a,b,tag)=>{const n=s.split(a).length-1;if(n!==1)throw new Error(`${tag}: x${n}`);return s.replace(a,()=>b);};
edit('Private/ProjectMatchBots.cpp',s=>{
 s=once(s,'        // The helper beside a human never operates shutters (user, 2026-11-27): it waits for the human.\n',
`        // The helper beside a human never operates shutters (user, 2026-11-27): it waits for the human. Exception (2026-12-27):
        // once nobody else is left moving on this floor. A floor change needs every living survivor, and whoever reaches the exit
        // first waits there and cannot come back, so a helper behind a closed working shutter held the match until time ran out
        // (P line: 10-19% of games, both survivors alive; M line 0%).
        const bool LeftAlone=Survivor&&GM&&[&]{for(const auto& Pair:GM->MatchPlayerRecords)
            if(Pair.Value.Role==TEXT("Survivor")&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&Pair.Key.Get()&&Pair.Key.Get()->GetPawn()!=Pawn)return false;return true;}();
`,'alone');
 s=once(s,'            ProjectBots::CanOperateShutters(B.Policy.Profile))\n        {','            (ProjectBots::CanOperateShutters(B.Policy.Profile)||LeftAlone))\n        {','cond');
 s=once(s,'UE_LOG(LogTemp,Display,TEXT("[BotShutter] %s opened %s (%s)"),*GetNameSafe(Pawn),*GetNameSafe(Shutter),','UE_LOG(LogTemp,Display,TEXT("[BotShutter] %s opened %s%s (%s)"),*GetNameSafe(Pawn),*GetNameSafe(Shutter),ProjectBots::CanOperateShutters(B.Policy.Profile)?TEXT(""):TEXT(" as the helper left alone"),','log');
 s=once(s,'        B.Path.Reset();B.PathAt=Now+.3;return false;\n    }\n    B.ShutterSince=-1;',`        // Diagnostics: how often the helper stands at a closed shutter while the human is still about (at most every 10 s).
        if(Shutter&&Shutter->IsOperableShutter()&&Shutter->IsHeadingDown()&&!ProjectBots::CanOperateShutters(B.Policy.Profile)&&Now>=B.TellLogAt)
        {B.TellLogAt=Now+10;UE_LOG(LogTemp,Display,TEXT("[BotHelperBlocked] %s waits for the human at %s"),*GetNameSafe(Pawn),*GetNameSafe(Shutter));}
        B.Path.Reset();B.PathAt=Now+.3;return false;
    }
    B.ShutterSince=-1;`,'diag');
 return s;});
edit('Public/ProjectAdaptiveBotPolicy.h',s=>once(s,'// working shutter. The helper bot beside a human never operates shutters (user). Chance per shutter pass that a bot','// working shutter. The helper bot beside a human never operates shutters (user), except to get out when no other survivor is left\n// moving on its floor (2026-12-27, UProjectMatchBots::Move). Chance per shutter pass that a bot','doc'));
