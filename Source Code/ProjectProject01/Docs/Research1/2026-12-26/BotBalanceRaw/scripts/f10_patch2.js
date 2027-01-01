// 12-26 F10: sweep switch in the simulation test and its unit test. usage: node f10_patch2.js <Source>
const fs=require('fs'),path=require('path');const root=process.argv[2];
const edit=(rel,fn)=>{const f=path.join(root,rel);let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');const t=fn(s);if(t===s)throw new Error('no change '+rel);fs.writeFileSync(f,crlf?t.replace(/\n/g,'\r\n'):t);console.log('ok',rel);};
const once=(s,a,b,tag)=>{const n=s.split(a).length-1;if(n!==1)throw new Error(`${tag}: x${n}`);return s.replace(a,b);};
edit('ProjectProject01Editor/Private/ProjectBotSimulationTests.cpp',s=>{
 s=once(s,'    {int32 Diag=0;FParse::Value(FCommandLine::Get(),TEXT("BotSimSoloDiag="),Diag);ProjectBots::SoloDiagnostic()=Diag;}\n',
`    {int32 Diag=0;FParse::Value(FCommandLine::Get(),TEXT("BotSimSoloDiag="),Diag);ProjectBots::SoloDiagnostic()=Diag;}
    // -BotSimSweep=<park|attack|shoulder>:<lo>:<hi> (2026-12-26 balance sweep): one uniform draw per run for the measured side's knob
    // (ProjectBots::SweepOverride); the result line records it as "Sweep=<knob>:<value>".
    ProjectBots::SweepOverride()={};
    {
        FString Sweep;TArray<FString> Parts;
        if(FParse::Value(FCommandLine::Get(),TEXT("BotSimSweep="),Sweep)&&Sweep.ParseIntoArray(Parts,TEXT(":"))==3)
        {
            const ProjectBots::SweepKnob Knob=Parts[0]==TEXT("park")?ProjectBots::SweepKnob::ParkShare:Parts[0]==TEXT("attack")?ProjectBots::SweepKnob::AttackScale:
                Parts[0]==TEXT("shoulder")?ProjectBots::SweepKnob::ShoulderRate:ProjectBots::SweepKnob::None;
            if(Knob!=ProjectBots::SweepKnob::None)ProjectBots::SweepOverride()={Knob,FMath::FRandRange(FCString::Atof(*Parts[1]),FCString::Atof(*Parts[2]))};
        }
    }
`,'switch');
 s=once(s,'Result=%s Escaped=%d Caught=%d MatchSeconds=%.0f Floor=%d%s"),*Parameter,Level,SurvivorLevel,','Result=%s Escaped=%d Caught=%d MatchSeconds=%.0f Floor=%d%s%s"),*Parameter,Level,SurvivorLevel,','fmt');
 s=once(s,'            Mode->GetElapsedMatchSeconds(),Mode->MatchBots->FloorDepth,*Each);','            Mode->GetElapsedMatchSeconds(),Mode->MatchBots->FloorDepth,*SweepText,*Each);','args');
 s=once(s,'        const TCHAR* Result=Escaped==2?TEXT("BothEscaped"):Escaped==1?TEXT("OneEscaped"):TEXT("MannequinWin");\n',
`        const TCHAR* Result=Escaped==2?TEXT("BothEscaped"):Escaped==1?TEXT("OneEscaped"):TEXT("MannequinWin");
        const auto& SweepNow=ProjectBots::SweepOverride();
        const FString SweepText=SweepNow.Knob==ProjectBots::SweepKnob::None?FString():FString::Printf(TEXT(" Sweep=%d:%.4f"),static_cast<int32>(SweepNow.Knob),SweepNow.Value);
`,'text');
 return s;});
edit('ProjectProject01/Private/ProjectAdaptiveBotPolicyTests.cpp',s=>once(s,'    // Walking past a known mannequin (2026-12-26 F9): just enough turn to pass it at PassClearance, away from its side.\n',
`    // Balance sweep knobs (2026-12-26): neutral by default, and a sweep value reaches only the measured side's knob.
    {
        Difficulty SweepSurvivor;SweepSurvivor.Team=BotTeam::Survivor;SweepSurvivor.Level=3;
        Difficulty SweepTwo;SweepTwo.Team=BotTeam::MannequinVsTwo;SweepTwo.Level=3;
        Difficulty SweepRef;SweepRef.Team=BotTeam::ReferenceMannequin;SweepRef.Level=3;
        const SweepSetting SweepSaved=SweepOverride();SweepOverride()={};
        Check(ParkShare(SweepTwo)==0.f&&AttackIntervalScale(SweepTwo)==1.f&&ShoulderCheckRate(SweepSurvivor)==0.f,"Sweep knobs are neutral by default");
        SweepOverride()={SweepKnob::ShoulderRate,.3f};const bool ShoulderRoute=ShoulderCheckRate(SweepSurvivor)==.3f&&ShoulderCheckRate(SweepTwo)==0.f;
        SweepOverride()={SweepKnob::ParkShare,2.f};const bool ParkRoute=ParkShare(SweepTwo)==1.f&&ParkShare(SweepRef)==0.f&&ParkShare(SweepSurvivor)==0.f;
        SweepOverride()={SweepKnob::AttackScale,1.5f};const bool AttackRoute=AttackIntervalScale(SweepTwo)==1.5f&&AttackIntervalScale(SweepRef)==1.f;
        SweepOverride()=SweepSaved;
        Check(ShoulderRoute&&ParkRoute&&AttackRoute,"A sweep value reaches only the measured side's knob");
    }
    // Walking past a known mannequin (2026-12-26 F9): just enough turn to pass it at PassClearance, away from its side.
`,'unit'));
