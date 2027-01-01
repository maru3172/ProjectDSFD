// 12-26 F11: the number of mannequins is the difficulty lever (user). usage: node f11_patch.js <Source>
const fs=require('fs'),path=require('path');const root=process.argv[2];
const edit=(rel,fn)=>{const f=path.join(root,rel);let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');const t=fn(s);if(t===s)throw new Error('no change '+rel);fs.writeFileSync(f,crlf?t.replace(/\n/g,'\r\n'):t);console.log('ok',rel);};
const once=(s,a,b,tag)=>{const n=s.split(a).length-1;if(n!==1)throw new Error(`${tag}: x${n}`);return s.replace(a,()=>b);};
edit('ProjectProject01/Public/ProjectAdaptiveBotPolicy.h',s=>{
 s=once(s,'enum class SweepKnob:int{None=0,ParkShare=1,AttackScale=2,ShoulderRate=3};','enum class SweepKnob:int{None=0,ParkShare=1,AttackScale=2,ShoulderRate=3,Bodies=4};','knob');
 s=once(s,`return Clamp(SweepOverride().Value,-1.f,1.f);
    static constexpr float S[TeamCount][5]={};
    return TeamCell(S,D);
}`,`return Clamp(SweepOverride().Value,-1.f,1.f);
    // 2026-12-26 F11, straight interpolation between two measured counts (120 games each): M3 9 parked 64.2% / 8 parked 42.5% wins,
    // target 50 -> .35; P4 9 parked 51.7% / 8 parked 31.7%, target 40 -> .4; P5 5 parked 7.5% / 6 parked 19.2%, target 25 -> .5.
    static constexpr float S[TeamCount][5]={{0,0,0,0,0},{0,0,0,0,0},{0,0,.35f,0,0},{0,0,0,.4f,.5f},{0,0,0,0,0},{0,0,0,0,0},{0,0,0,0,0}};
    return TeamCell(S,D);
}
// Mannequins on the map (cell tier, 2026-12-26; user: "마네킹 수를 난이도에 따라 바꾸자"). Only the number of bodies ever moved a cell
// by 10 points or more; skill, attack interval and stand-in fixes stayed within the error. Level = the mannequin bot's against
// people (M two people, P one person with a helper), the survivor bots' when a person plays the mannequin (S).
// Fewer than 3 is never used: the match needs a swarm, and the affixes pick two bodies at once.
enum class BotMakeup:int{None=0,TwoPeople=1,OnePerson=2,BotSurvivors=3};
inline int MannequinsFor(BotMakeup Makeup,int Level,int Standard)
{
    if(Makeup==BotMakeup::None)return Standard;
    static constexpr int N[3][5]={{10,10,10,10,10},{10,10,10,10,10},{10,10,10,10,10}};
    const int Wanted=SweepOverride().Knob==SweepKnob::Bodies?static_cast<int>(std::lround(SweepOverride().Value)):
        N[static_cast<int>(Makeup)-1][std::max(1,std::min(5,Level))-1];
    return std::min(Standard,std::max(3,Wanted));
}`,'share');
 return s;});
edit('ProjectProject01/Public/ProjectMatchBots.h',s=>once(s,'    bool AcceptRoster(const FString& Room,','    // Mannequins this match puts on the map for the frozen bot roster (ProjectBots::MannequinsFor); Standard without a bot makeup.\n    static int32 MannequinCountFor(const TArray<FProjectMatchBotSpec>& Bots,int32 Standard);\n    bool AcceptRoster(const FString& Room,','decl'));
edit('ProjectProject01/Private/ProjectMatchBots.cpp',s=>{
 s=once(s,'bool UProjectMatchBots::AcceptRoster(',`int32 UProjectMatchBots::MannequinCountFor(const TArray<FProjectMatchBotSpec>& Bots,int32 Standard)
{
    using namespace ProjectBots;
    int32 MannequinBots=0,SurvivorBots=0,MannequinLevel=0,SurvivorLevels=0;
    for(const auto& Bot:Bots)
        if(Bot.Role==TEXT("Mannequin")){++MannequinBots;MannequinLevel=Bot.Difficulty;}
        else{++SurvivorBots;SurvivorLevels+=Bot.Difficulty;}
    BotMakeup Makeup=BotMakeup::None;
    // The ladder fills all three seats with bots; its switches say which of them stand in for people.
    if(ReferenceStandIns()&&MannequinBots==1&&SurvivorBots==2)Makeup=ParkOverride()>=0?BotMakeup::BotSurvivors:HumanTeamOverride()?BotMakeup::OnePerson:BotMakeup::TwoPeople;
    else if(MannequinBots==1&&SurvivorBots==0)Makeup=BotMakeup::TwoPeople;
    else if(MannequinBots==1&&SurvivorBots==1)Makeup=BotMakeup::OnePerson;
    else if(MannequinBots==0&&SurvivorBots==2)Makeup=BotMakeup::BotSurvivors;
    const int32 Level=Makeup==BotMakeup::BotSurvivors?(SurvivorLevels+1)/2:MannequinLevel;
    const int32 Count=MannequinsFor(Makeup,Level,Standard);
    UE_LOG(LogTemp,Display,TEXT("[BotRoster] Makeup=%d Level=%d Mannequins=%d Standard=%d"),static_cast<int32>(Makeup),Level,Count,Standard);
    return Count;
}
bool UProjectMatchBots::AcceptRoster(`,'def');
 s=once(s,'    SourceRoom=Room;MatchId=Match;Specs=MoveTemp(Sorted);Error.Reset();return true;','    SourceRoom=Room;MatchId=Match;Specs=MoveTemp(Sorted);Error.Reset();GM->SetBotMannequinCount(Specs);return true;','accept');
 return s;});
edit('ProjectProject01/Public/MultiplayTestGameMode.h',s=>once(s,'	void InitializeMannequinSpawns();\n','	void InitializeMannequinSpawns();\n	/** Sets how many mannequins this match has from its frozen bot roster (difficulty lever, 2026-12-26). Custom games keep their own. */\n	void SetBotMannequinCount(const TArray<struct FProjectMatchBotSpec>& Bots);\n','gm decl'));
edit('ProjectProject01/Private/MultiplayTestGameMode.cpp',s=>{
 s=once(s,'bool AMultiplayTestGameMode::AcceptCustomRules(',`void AMultiplayTestGameMode::SetBotMannequinCount(const TArray<FProjectMatchBotSpec>& Bots)
{
    if(!HasAuthority()||Bots.IsEmpty()||CustomMatchRules.bEnabled||AProjectProject01TutorialGameMode::IsTutorialWorld(GetWorld()))return;
    if(!bCustomDefaultsCaptured)
    {StandardMannequinCount=MannequinSpawnCount;StandardTimeLimit=MatchTimeLimitSeconds;bCustomDefaultsCaptured=true;}
    const int32 Count=UProjectMatchBots::MannequinCountFor(Bots,StandardMannequinCount);
    if(Count==MannequinSpawnCount)return;
    MannequinSpawnCount=Count;
    // First floor: tickets arrive after BeginPlay, before any pawn (same as AcceptCustomRules).
    if(bServerWorldInitialized)InitializeMannequinSpawns();
}

bool AMultiplayTestGameMode::AcceptCustomRules(`,'gm def');
 s=once(s,'            ItemRoguelike->Import(Instance->ServerMatchCarryover->Rogue);}\n	InitializeRoleSpawnPoints();',`            ItemRoguelike->Import(Instance->ServerMatchCarryover->Rogue);
        // Later floors know the roster already: set the count before the bodies exist, so no viewed body is removed afterwards.
        SetBotMannequinCount(Instance->ServerMatchCarryover->Bots);}
	InitializeRoleSpawnPoints();`,'begin');
 return s;});
edit('ProjectProject01Editor/Private/ProjectBotSimulationTests.cpp',s=>{
 s=once(s,'-BotSimSweep=<park|attack|shoulder>:<lo>:<hi>','-BotSimSweep=<park|attack|shoulder|bodies>:<lo>:<hi>','doc');
 s=once(s,'Parts[0]==TEXT("shoulder")?ProjectBots::SweepKnob::ShoulderRate:ProjectBots::SweepKnob::None;','Parts[0]==TEXT("shoulder")?ProjectBots::SweepKnob::ShoulderRate:Parts[0]==TEXT("bodies")?ProjectBots::SweepKnob::Bodies:ProjectBots::SweepKnob::None;','parse');
 return s;});
edit('ProjectProject01/Private/ProjectAdaptiveBotPolicyTests.cpp',s=>{
 s=once(s,'Check(ParkShare(SweepTwo)==0.f&&AttackIntervalScale(SweepTwo)==1.f&&ShoulderCheckRate(SweepSurvivor)==0.f,"Sweep knobs are neutral by default");',
`Check(ParkShare(SweepTwo)>0.f&&ParkShare(SweepTwo)<1.f&&ParkShare(SweepSurvivor)==0.f&&AttackIntervalScale(SweepTwo)==1.f&&ShoulderCheckRate(SweepSurvivor)==0.f,"Without a sweep the knobs read their tables");
        bool BodiesBounded=true;
        for(int BodyLevel=1;BodyLevel<=5;++BodyLevel)for(BotMakeup Side:{BotMakeup::TwoPeople,BotMakeup::OnePerson,BotMakeup::BotSurvivors})
            BodiesBounded&=MannequinsFor(Side,BodyLevel,10)>=3&&MannequinsFor(Side,BodyLevel,10)<=10&&MannequinsFor(Side,BodyLevel,4)<=4;
        Check(BodiesBounded&&MannequinsFor(BotMakeup::None,3,7)==7,"3 to 10 mannequins, never above the map's own count; no bots keeps the map's count");
        SweepOverride()={SweepKnob::Bodies,4.4f};const bool BodyRoute=MannequinsFor(BotMakeup::BotSurvivors,5,10)==4&&MannequinsFor(BotMakeup::None,5,10)==10;`,'neutral');
 s=once(s,'Check(ShoulderRoute&&ParkRoute&&AttackRoute,','Check(ShoulderRoute&&ParkRoute&&AttackRoute&&BodyRoute,','route');
 return s;});
