const fs=require('fs');const src=process.argv[2];const edit=(p,pairs)=>{const f=src+p;let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');for(const [a,b] of pairs){const n=s.split(a).length-1;if(n!==1)throw new Error(p+' '+n+'x '+a.slice(0,90));s=s.replace(a,()=>b);}fs.writeFileSync(f,crlf?s.replace(/\n/g,'\r\n'):s);};
edit('/ProjectProject01/Private/MultiplayTestGameMode.cpp',[
['        SetBotMannequinCount(Instance->ServerMatchCarryover->Bots);}','        SetBotMannequinCount(Instance->ServerMatchCarryover->MatchId,Instance->ServerMatchCarryover->Bots);}'],
['void AMultiplayTestGameMode::SetBotMannequinCount(const TArray<FProjectMatchBotSpec>& Bots)\n','void AMultiplayTestGameMode::SetBotMannequinCount(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots)\n'],
['UProjectMatchBots::MannequinCountFor(Bots,StandardMannequinCount)','UProjectMatchBots::MannequinCountFor(Match,Bots,StandardMannequinCount)']]);
edit('/ProjectProject01/Public/MultiplayTestGameMode.h',[['	void SetBotMannequinCount(const TArray<struct FProjectMatchBotSpec>& Bots);','	void SetBotMannequinCount(const FString& Match, const TArray<struct FProjectMatchBotSpec>& Bots);']]);
edit('/ProjectProject01/Private/ProjectMatchBots.cpp',[['GM->SetBotMannequinCount(Specs);return true;','GM->SetBotMannequinCount(MatchId,Specs);return true;']]);
edit('/ProjectProject01/Private/ProjectAdaptiveBotPolicyTests.cpp',[['        SweepOverride()={SweepKnob::Bodies,4.4f};const bool BodyRoute=',`        // A mean between two whole numbers (F18): only the two neighbours appear, in the asked share, and a whole mean ignores the roll.
        {
            int Sevens=0,Fives=0;bool Neighbours=true;
            for(int Step=0;Step<1000;++Step)
            {
                const float Roll=static_cast<float>(Step)/1000.f;
                const int Four=MannequinsFor(BotMakeup::BotSurvivors,4,10,Roll),Five=MannequinsFor(BotMakeup::BotSurvivors,5,10,Roll);
                Neighbours&=(Four==6||Four==7)&&(Five==4||Five==5)&&MannequinsFor(BotMakeup::BotSurvivors,3,10,Roll)==7;
                Sevens+=Four==7;Fives+=Five==5;
            }
            Check(Neighbours&&std::abs(Sevens-200)<=1&&std::abs(Fives-600)<=1,"S4 plays 7 mannequins in a fifth of the matches and 6 otherwise, S5 plays 5 in three of five and 4 otherwise");
        }
        SweepOverride()={SweepKnob::Bodies,4.4f};const bool BodyRoute=`]]);
console.log('ok');
