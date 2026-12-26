#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectMatchBots.h"
#include "MultiplayTestGameMode.h"
#include "ProjectMultiplayerRescue.h"
#include "ProjectItemRoguelike.h"
#include "ProjectCustomMatchRules.h"
#include "Dom/JsonObject.h"
#include "ProjectItemRoguelikeRuntime.h"
#include "ProjectOpenObserver.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerStart.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "PlayInEditorDataTypes.h"
#include "UObject/UnrealType.h"

// On-demand balance runs: whole bot-only matches on the real map (three bots, one headless observer so the
// match may start), time sped up. Not part of the regular suite; run e.g.
//   Automation RunTests ProjectProject01.Simulation.BotMatch.Level5
// and read the "[BotSim]" / "[BotScript]" lines from the log.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectBotSimulationTest,"ProjectProject01.Simulation.BotMatch",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
void FProjectBotSimulationTest::GetTests(TArray<FString>& Names,TArray<FString>& Commands)const
{
    for(int32 Level=1;Level<=5;++Level)for(int32 Run=1;Run<=20;++Run)
    {const FString Name=FString::Printf(TEXT("Level%d.Run%02d"),Level,Run);Names.Add(Name);Commands.Add(Name);}
    // Difficulty ladder: a level-3 side stands in for an average player against each level of the other side.
    // "M%dS3": average survivors vs each mannequin level. "H3S%d": a level-3 mannequin that parks no bodies, like a
    // human mannequin player, vs each survivor level. "P%dS3": one human survivor with a bot partner (one level-3 bot
    // plays the human, its partner stays in helper mode as beside a human) vs each mannequin level.
    for(int32 Level=1;Level<=5;++Level)for(int32 Run=1;Run<=30;++Run)
    {
        const FString AsSurvivor=FString::Printf(TEXT("Ladder.M%dS3.Run%02d"),Level,Run),AsMannequin=FString::Printf(TEXT("Ladder.H3S%d.Run%02d"),Level,Run);
        const FString AsSoloSurvivor=FString::Printf(TEXT("Ladder.P%dS3.Run%02d"),Level,Run);
        Names.Add(AsSurvivor);Commands.Add(AsSurvivor);Names.Add(AsMannequin);Commands.Add(AsMannequin);Names.Add(AsSoloSurvivor);Commands.Add(AsSoloSurvivor);
    }
}
bool FProjectBotSimulationTest::RunTest(const FString& Parameter)
{
    if(!GEditor||GEditor->IsPlaySessionInProgress()){AddError(TEXT("Stop PIE before bot simulation"));return false;}
    // Floors before the last have level-transition exits only; the game mode reports that as an error by design.
    AddExpectedMessage(TEXT("No multiplayer escape TriggerBox"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0);
    // On arrival the mannequin player's first view can come before the bodies exist (also seen on real servers).
    AddExpectedMessage(TEXT("No valid mannequin control slot"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0);
    // "LevelN.RunXX" puts every bot on N; "Ladder.MaSb.RunXX" sets the mannequin to a and both survivors to b.
    const bool Ladder=Parameter.StartsWith(TEXT("Ladder."));
    const int32 Level=Ladder?FMath::Clamp(FCString::Atoi(*Parameter.Mid(8,1)),1,5):FMath::Clamp(FCString::Atoi(*Parameter.Mid(5,1)),1,5);
    const int32 SurvivorLevel=Ladder?FMath::Clamp(FCString::Atoi(*Parameter.Mid(10,1)),1,5):Level;
    ProjectBots::ParkOverride()=Parameter.StartsWith(TEXT("Ladder.H"))?0:-1;
    ProjectBots::HumanTeamOverride()=Parameter.StartsWith(TEXT("Ladder.P"));
    ProjectBots::ReferenceStandIns()=Ladder; // human stand-ins keep fixed values; only the measured side's table moves
    // -BotSimLegacy (12-19, ablation test only): the conditions the ladder really ran under before the switch fix, when none of
    // the three switches above reached the bots - so the ablation test can reuse the 720 all-on games measured that way.
    if(FParse::Param(FCommandLine::Get(),TEXT("BotSimLegacy"))){ProjectBots::ParkOverride()=-1;ProjectBots::HumanTeamOverride()=false;ProjectBots::ReferenceStandIns()=false;}
    {int32 Diag=0;FParse::Value(FCommandLine::Get(),TEXT("BotSimSoloDiag="),Diag);ProjectBots::SoloDiagnostic()=Diag;}
    // -BotSimSweep=<park|attack|shoulder|bodies>:<lo>:<hi> (2026-12-26 balance sweep): one uniform draw per run for the measured side's knob
    // (ProjectBots::SweepOverride); the result line records it as "Sweep=<knob>:<value>".
    ProjectBots::SweepOverride()={};
    {
        FString Sweep;TArray<FString> Parts;
        if(FParse::Value(FCommandLine::Get(),TEXT("BotSimSweep="),Sweep)&&Sweep.ParseIntoArray(Parts,TEXT(":"))==3)
        {
            const ProjectBots::SweepKnob Knob=Parts[0]==TEXT("park")?ProjectBots::SweepKnob::ParkShare:Parts[0]==TEXT("attack")?ProjectBots::SweepKnob::AttackScale:
                Parts[0]==TEXT("shoulder")?ProjectBots::SweepKnob::ShoulderRate:Parts[0]==TEXT("bodies")?ProjectBots::SweepKnob::Bodies:ProjectBots::SweepKnob::None;
            if(Knob==ProjectBots::SweepKnob::Bodies)ProjectBots::SweepOverride()={Knob,static_cast<float>(FMath::RandRange(FCString::Atoi(*Parts[1]),FCString::Atoi(*Parts[2])))};
            else if(Knob!=ProjectBots::SweepKnob::None)ProjectBots::SweepOverride()={Knob,FMath::FRandRange(FCString::Atof(*Parts[1]),FCString::Atof(*Parts[2]))};
        }
    }
    // -BotSimAblate=Shared,Adapt,Utility,Steer (ablation test, 2026-12-18): switches those algorithms off for every bot in
    // this run (see ProjectBots::Ablate). Without it all stay on. Logged per run so the result line can be checked.
    {
        FString Off;int32 Mask=0;FParse::Value(FCommandLine::Get(),TEXT("BotSimAblate="),Off,false);
        TArray<FString> Parts;Off.ParseIntoArray(Parts,TEXT(","));
        for(const FString& P:Parts)
        {
            if(P==TEXT("Shared"))Mask|=static_cast<int32>(ProjectBots::Ablate::Shared);
            else if(P==TEXT("Adapt"))Mask|=static_cast<int32>(ProjectBots::Ablate::Adapt);
            else if(P==TEXT("Utility"))Mask|=static_cast<int32>(ProjectBots::Ablate::Utility);
            else if(P==TEXT("Steer"))Mask|=static_cast<int32>(ProjectBots::Ablate::Steer);
            else if(P==TEXT("Player"))Mask|=static_cast<int32>(ProjectBots::Ablate::Player);
            else if(P==TEXT("Walker"))Mask|=static_cast<int32>(ProjectBots::Ablate::Walker);
            else AddError(FString::Printf(TEXT("Unknown -BotSimAblate part '%s' (Shared, Adapt, Utility, Steer, Player, Walker)"),*P));
        }
        ProjectBots::AblationMask()=Mask;
        UE_LOG(LogTemp,Display,TEXT("[BotSim] Ablate=%s Mask=%d Test=%s"),Off.IsEmpty()?TEXT("none"):*Off,Mask,*Parameter);
        UProjectMatchBots::ResetBehaviourMetrics(); // Behaviour counters start fresh for every run (ablation test).
    }
    // -BotSimProbe=N: masters take one expert value (1 reaction, 2 sharing, 3 coordination, 4 skill) or one expert
    // table group (5 watch discipline, 6 combo book, 7 play tuning, 8 map/mood/ping tables).
    int32 Probe=0;FParse::Value(FCommandLine::Get(),TEXT("BotSimProbe="),Probe);ProjectBots::Difficulty::Probe()=Probe;
    float Dilation=4.f;FParse::Value(FCommandLine::Get(),TEXT("BotSimDilation="),Dilation);Dilation=FMath::Clamp(Dilation,1.f,8.f);
    // 10 min cap: the rare long stalemates otherwise hold a whole batch; results barely change.
    float LimitSeconds=600.f;FParse::Value(FCommandLine::Get(),TEXT("BotSimLimit="),LimitSeconds);
    // Comparison runs: -BotSimEvolution=2 restores the earlier, slower habit growth (read by the bot adapter).
    const FString Previous=GEditor->UserEditedPlayWorldURL;
    // -BotSimRescue: the rescue map and its game mode (bots-only survivors free each other there).
    const bool Rescue=FParse::Param(FCommandLine::Get(),TEXT("BotSimRescue"));
    // -BotSimMap=MultiplayTest2: start on another floor of the store (e.g. the first floor with the basement stairs).
    FString MapName;FParse::Value(FCommandLine::Get(),TEXT("BotSimMap="),MapName);
    const FString MapPath=Rescue?FString(TEXT("/Game/MyProject/Level/MultiplayerRescueTest")):FString(TEXT("/Game/MyProject/Level/"))+(MapName.IsEmpty()?FString(TEXT("MultiplayTest")):MapName);
    const TCHAR* Map=*MapPath;
    GEditor->UserEditedPlayWorldURL=FString(Map)+TEXT("?LobbyRole=Survivor");
    auto Request=UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
    Request.GameModeOverride=Rescue?AProjectMultiplayerRescueGameMode::StaticClass():AMultiplayTestGameMode::StaticClass();
    Request.GlobalMapOverride=Map; // The real first floor by default, not the practice map.
    GEditor->RequestPlaySession(Request);GEditor->StartQueuedPlaySessionRequest();GEditor->UserEditedPlayWorldURL=Previous;
    struct FState{bool Initialized=false,Placed=false;TWeakObjectPtr<UWorld> RogueWorld;FString Match;double WallStart=0;TWeakObjectPtr<AProjectOpenObserverController> Observer;int32 Frames=0;};
    const auto State=MakeShared<FState>();State->WallStart=FPlatformTime::Seconds();
    const double Deadline=FPlatformTime::Seconds()+90+LimitSeconds/Dilation;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,State,Deadline,Level,SurvivorLevel,Dilation,Parameter]()
    {
        ++State->Frames; // Run cost: editor frames for this run (see the [BotSim] Cost line).
        auto End=[this]()
        {
            GEditor->RequestEndPlayMap();const double Stop=FPlatformTime::Seconds()+20;
            AddCommand(new FFunctionLatentCommand([this,Stop](){if(!GEditor->IsPlaySessionInProgress())return true;if(FPlatformTime::Seconds()<Stop)return false;AddError(TEXT("Simulation PIE failed to stop"));return true;}));
        };
        UWorld* World=GEditor->PlayWorld;auto* Mode=World?World->GetAuthGameMode<AMultiplayTestGameMode>():nullptr;
        if(FPlatformTime::Seconds()>Deadline)
        {
            // Out of time: record it as unfinished rather than failing the run.
            UE_LOG(LogTemp,Display,TEXT("[BotSim] Run=%s Level=%d Result=Unfinished WallSeconds=%.0f"),*Parameter,Level,FPlatformTime::Seconds()-State->WallStart);
            End();return true;
        }
        if(!Mode||!World->HasBegunPlay()||UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(World))return false;
        // Each floor is a fresh world after travel: keep the time sped up.
        if(auto* Settings=World->GetWorldSettings();Settings&&!FMath::IsNearlyEqual(Settings->TimeDilation,Dilation))Settings->SetTimeDilation(Dilation);
        if(!State->Initialized)
        {
            auto* Human=Cast<AMultiplayTestPlayerController>(UGameplayStatics::GetPlayerController(World,0));
            auto* Instance=World->GetGameInstance<UProjectProject01GameInstance>();
            auto* Address=FindFProperty<FStrProperty>(UProjectProject01GameInstance::StaticClass(),TEXT("SecurityApiBaseUrl"));
            auto* Local=Human?Cast<ULocalPlayer>(Human->Player):nullptr;
            if(!Human||!Instance||!Address||!Local){AddError(TEXT("Simulation needs the PIE local player"));End();return true;}
            Address->SetPropertyValue_InContainer(Instance,FString()); // Never report simulated results to a backend.
            auto* Observer=World->SpawnActor<AProjectOpenObserverController>();if(!Observer){AddError(TEXT("Observer spawn failed"));End();return true;}
            Mode->MatchPlayerRecords.Reset();Mode->AuthoritativeMatchId.Reset();
            Observer->SetPlayer(Local);Human->Destroy();
            const FString Room=FGuid::NewGuid().ToString();State->Match=FGuid::NewGuid().ToString();
            FProjectProject01ValidatedJoinClaim Claim;Claim.UserId=TEXT("Simulation.Observer");Claim.DisplayName=TEXT("관전자");Claim.Role=TEXT("Observer");Claim.MatchId=State->Match;Claim.RoomId=Room;
            Observer->SetAuthenticatedLobbyIdentity(Claim);Observer->Admit();State->Observer=Observer;
            TArray<FProjectMatchBotSpec> Specs;
            // Solo stand-in: bot 3 is the helper partner (named so the bot code can tell), bot 2 plays the human.
            for(int32 I=0;I<3;++I)Specs.Add({FGuid::NewGuid().ToString(),I==2&&ProjectBots::HumanTeamOverride()?FString(TEXT("SimHelper")):FString::Printf(TEXT("봇 %d"),I+1),I==0?TEXT("Mannequin"):TEXT("Survivor"),I==0?Level:SurvivorLevel});
            FString Error;if(!Mode->MatchBots->AcceptRoster(Room,State->Match,Specs,Error)){AddError(Error);End();return true;}
            // -BotSimCustom=darkness:2;escapeMode:1;spreadingFire:true: a custom game with these rules (keys as in the room JSON).
            if(FString Custom;FParse::Value(FCommandLine::Get(),TEXT("BotSimCustom="),Custom,false)&&!Custom.IsEmpty())
            {
                const TSharedRef<FJsonObject> Json=FProjectCustomMatchRules().ToJson();Json->SetBoolField(TEXT("enabled"),true); // Defaults for every field.
                TArray<FString> Pairs;Custom.ParseIntoArray(Pairs,TEXT(";"));
                for(const FString& Pair:Pairs){FString Key,Value;if(!Pair.Split(TEXT(":"),&Key,&Value))continue;
                    if(Value==TEXT("true")||Value==TEXT("false"))Json->SetBoolField(Key,Value==TEXT("true"));else Json->SetNumberField(Key,FCString::Atod(*Value));}
                FProjectCustomMatchRules Rules;
                if(!FProjectCustomMatchRules::Parse(Json,Rules)||!Mode->AcceptCustomRules(State->Match,Rules,Error)){AddError(TEXT("Custom rules refused: ")+Error);End();return true;}
            }
            // -BotSimRoguelike: the item roguelike mode (card picks on every floor; bots choose by their own judgment).
            if(FParse::Param(FCommandLine::Get(),TEXT("BotSimRoguelike"))&&!Mode->AcceptMatchMode(State->Match,EProjectMatchMode::ItemRoguelike,Error)){AddError(Error);End();return true;}
            // -BotSimAffixes=A02,B09,C05: run the match with these affixes (custom affix mode).
            if(FString List;FParse::Value(FCommandLine::Get(),TEXT("BotSimAffixes="),List,false)&&!List.IsEmpty())
            {
                FProjectMatchAffixes Affixes;Affixes.Mode=EProjectAffixMode::Custom;List.ParseIntoArray(Affixes.Ids,TEXT(","));
                if(!Mode->AcceptMatchAffixes(State->Match,Affixes,Error)){AddError(Error);End();return true;}
            }
            State->Initialized=true;return false;
        }
        // Rescue: once the match runs, put the survivor bots where the 1F stairs land them (B1_From1F), as survivors
        // coming down would arrive. Test setup only; everything after this (a rescue included) is walked.
        if(FParse::Param(FCommandLine::Get(),TEXT("BotSimRescue"))&&!State->Placed&&Mode->AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress)
        {
            TArray<AActor*> Spots;for(TActorIterator<APlayerStart> It(World);It;++It)if(It->PlayerStartTag.ToString().StartsWith(TEXT("B1_From1F")))Spots.Add(*It);
            int32 Placed=0;
            for(const auto& Pair:Mode->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor"))
                if(auto* Pawn=Pair.Value.SurvivorPawn.Get();Pawn&&Spots.Num()&&Pawn->TeleportTo(Spots[Placed%Spots.Num()]->GetActorLocation(),Spots[Placed%Spots.Num()]->GetActorRotation()))++Placed;
            State->Placed=Placed>=2||Spots.IsEmpty();
            if(State->Placed)UE_LOG(LogTemp,Display,TEXT("[BotSim] Rescue start spots=%d placed=%d"),Spots.Num(),Placed);
        }
        // Item roguelike: a bot room skips the people's loading gate where the card round opens, so open it here once a
        // floor (in play, bots stand in inside a person's match and pick in that gate; picking itself is the same code).
        if(Mode->IsItemRoguelikeMatch()&&State->RogueWorld.Get()!=World&&Mode->AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress)
        {State->RogueWorld=World;Mode->GetItemRoguelike()->HoldGate(Mode,FPlatformTime::Seconds());}
        const auto Phase=Mode->AuthoritativeMatchPhase;
        if(Phase!=EMultiplayTestMatchPhase::Ending&&Phase!=EMultiplayTestMatchPhase::Results)return false;
        int32 Escaped=0,Caught=0;
        for(const auto& Pair:Mode->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor"))
        {Escaped+=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Escaped;Caught+=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Eliminated;}
        // Each survivor's own outcome: in the solo stand-in, which of the two (the helper or the one playing the human) got out.
        FString Each;
        for(const auto& Pair:Mode->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor"))
            Each+=FString::Printf(TEXT(" %s=%s@%.0f"),Pair.Value.DisplayName==TEXT("SimHelper")?TEXT("Helper"):TEXT("Lead"),
                Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Escaped?TEXT("Escaped"):Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Eliminated?TEXT("Caught"):TEXT("Other"),
                Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Escaped?Pair.Value.EscapeSeconds:Pair.Value.FirstCaptureSeconds);
        const auto Script=Mode->MatchBots->ScriptOf();
        const TCHAR* Result=Escaped==2?TEXT("BothEscaped"):Escaped==1?TEXT("OneEscaped"):TEXT("MannequinWin");
        const auto& SweepNow=ProjectBots::SweepOverride();
        const FString SweepText=SweepNow.Knob==ProjectBots::SweepKnob::None?FString():FString::Printf(TEXT(" Sweep=%d:%.4f"),static_cast<int32>(SweepNow.Knob),SweepNow.Value);
        UE_LOG(LogTemp,Display,TEXT("[BotSim] Run=%s Level=%d SurvivorLevel=%d Mannequin=%s Survivors=%s Result=%s Escaped=%d Caught=%d MatchSeconds=%.0f Floor=%d%s%s"),*Parameter,Level,SurvivorLevel,
            ANSI_TO_TCHAR(ProjectBots::MatchScript::Name(Script.Mannequin)),ANSI_TO_TCHAR(ProjectBots::MatchScript::Name(Script.Survivors)),Result,Escaped,Caught,
            Mode->GetElapsedMatchSeconds(),Mode->MatchBots->FloorDepth,*SweepText,*Each);
        // Behaviour counters per side (ablation test, 2026-12-19). Not a "[BotSim] Run=" line, so win counting is unchanged.
        UE_LOG(LogTemp,Display,TEXT("[BotSim] Behaviour Run=%s %s"),*Parameter,*UProjectMatchBots::BehaviourMetricsLine(TEXT("Survivor")));
        UE_LOG(LogTemp,Display,TEXT("[BotSim] Behaviour Run=%s %s"),*Parameter,*UProjectMatchBots::BehaviourMetricsLine(TEXT("Mannequin")));
        {
            // Run cost (12-19): wall time per frame over the whole run (start-up included) - the engine behaviour tree of the
            // existing-AI condition runs outside the bot code, so only this whole-frame figure covers both kinds of AI.
            const double Wall=FPlatformTime::Seconds()-State->WallStart;
            UE_LOG(LogTemp,Display,TEXT("[BotSim] Cost Run=%s WallSec=%.1f GameSec=%.0f Frames=%d FrameMs=%.2f"),*Parameter,Wall,Mode->GetElapsedMatchSeconds(),State->Frames,
                State->Frames>0?1000.*Wall/State->Frames:0.);
        }
        End();return true;
    }));
    return true;
}
#endif
