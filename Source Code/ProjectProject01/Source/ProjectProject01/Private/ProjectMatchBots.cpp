#include "ProjectMatchBots.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FireShutterActor.h"
#include "MannequinReactiveLight.h"
#include "MultiplayTestGameMode.h"
#include "MannequinAICharacter.h"
#include "PlayerCharacter.h"
#include "AIController.h"
#include "Engine/World.h"
#include "Engine/TriggerBox.h"
#include "ProjectPlaygroundFire.h"
#include "GameFramework/GameStateBase.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Kismet/GameplayStatics.h"
#include "ProjectProject01LevelTransitionTrigger.h"
#include "ProjectProject01Elevator.h"
#include "MultiplayTestPlayerController.h"
#include "ProjectAffixRuntime.h"
#include "ProjectMultiplayerRescue.h"
#include "VisualLogger/VisualLogger.h"

DEFINE_LOG_CATEGORY_STATIC(LogProjectBotDecision, Log, All);

namespace
{
    ProjectBots::Vec V(const FVector& P){return {float(P.X),float(P.Y),float(P.Z)};}
    FVector U(ProjectBots::Vec P){return FVector(P.X,P.Y,P.Z);}
    // Ablation test (2026-12-19): behaviour counters per side for one simulated match, read by the bot simulation.
    // Steering: moving time within the 160 cm separation radius of a body of the same side. Shared senses: how long a lost
    // opponent takes to be known again. Utility: how often and among how many tactics the choice changes. Adaptation:
    // habit-driven plays (habit flank, predicted flee side, rest-spot search).
    struct FSideBehaviour { double MoveSec=0,ClumpSec=0,ReacquireSec=0,CpuSec=0;int32 Reacquires=0,HabitFlank=0,FleePredict=0,RestHunt=0,CpuCalls=0;TMap<uint8,int32> Tactics; };
    FSideBehaviour GSurvivorBehaviour,GMannequinBehaviour;TMap<uint32,double> GLostAt;TMap<uint32,uint8> GLastTactic;
    FSideBehaviour& SideOf(bool Mannequin){return Mannequin?GMannequinBehaviour:GSurvivorBehaviour;}
    void NoteKnowledge(bool Mannequin,uint32 Id,bool Had,bool Knows,double Now)
    {
        if(Had&&!Knows)GLostAt.Add(Id,Now);
        else if(!Had&&Knows)if(const double* Lost=GLostAt.Find(Id)){auto& Side=SideOf(Mannequin);++Side.Reacquires;Side.ReacquireSec+=Now-*Lost;GLostAt.Remove(Id);}
    }
    void NoteTactic(bool Mannequin,uint32 Id,uint8 Tactic){uint8& Last=GLastTactic.FindOrAdd(Id,255);if(Last!=Tactic){Last=Tactic;++SideOf(Mannequin).Tactics.FindOrAdd(Tactic);}}
    // Bots see what a player would on the dark floors: far into a lit pool, only a few metres into the dark
    // (Docs/FireShutterLayout.md, lighting). Maps without the reactive fixtures count as lit (old behaviour).
    constexpr float BotSightRange=2400.f,BotDarkSightRange=1000.f;
    bool LitFor(const UWorld* World,const AActor* Target)
    {
        static TWeakObjectPtr<const UWorld> CheckedWorld;static bool bHasFixtures=false;
        if(CheckedWorld.Get()!=World){CheckedWorld=World;bHasFixtures=false;for(TActorIterator<AMannequinReactiveLight> It(const_cast<UWorld*>(World));It;++It){bHasFixtures=true;break;}}
        if(!bHasFixtures)return true;
        if(const auto* Survivor=Cast<APlayerCharacter>(Target);Survivor&&Survivor->IsPlaygroundFlashlightOn())return true;
        return AMannequinReactiveLight::IsPointLit(World,Target->GetActorLocation());
    }
    // Custom game darkness (both sides) and sound-only bodies (survivors looking): nobody sees further than the rule.
    float RuleSight(const UWorld* World,const AActor* Target)
    {
        const auto* GM=World?World->GetAuthGameMode<AMultiplayTestGameMode>():nullptr;
        const float Rule=GM?GM->GetPlaygroundSightRange(Cast<AMannequinAICharacter>(Target)!=nullptr):0.f;
        return Rule>0.f?Rule:BotSightRange;
    }
    float SightRangeTo(const UWorld* World,const AActor* Target){return FMath::Min(LitFor(World,Target)?BotSightRange:BotDarkSightRange,RuleSight(World,Target));}
    bool Sees(APawn* Observer,AActor* Target)
    {
        if(!Observer||!Target||Target->IsHidden()||!Observer->GetController())return false;
        FVector Eye;FRotator Facing;Observer->GetActorEyesViewPoint(Eye,Facing);
        const FVector Offset=Target->GetActorLocation()-Eye;
        if(Offset.SizeSquared()>=FMath::Square(BotSightRange))return false;
        return Offset.SizeSquared()<FMath::Square(SightRangeTo(Observer->GetWorld(),Target))&&FVector::DotProduct(Facing.Vector(),Offset.GetSafeNormal())>.573576f&&Observer->GetController()->LineOfSightTo(Target);
    }
    // A glowing affix/item cue (spark, red glow, lit face, breath) catches the eye: a player notices it out of the
    // corner of the eye (about 100 degrees each side) and in the dark, as far as a lit target (user, 2026-11-27:
    // bots read every tell a player can). Alpha is the cue strength; faint cues (under 0.4) are not noticed.
    bool NoticesGlow(APawn* Observer,AActor* Target,const FColor& Cue)
    {
        if(Cue.A<100||!Observer||!Target||Target->IsHidden()||!Observer->GetController())return false;
        FVector Eye;FRotator Facing;Observer->GetActorEyesViewPoint(Eye,Facing);
        const FVector Offset=Target->GetActorLocation()-Eye;
        return Offset.SizeSquared()<FMath::Square(FMath::Min(BotSightRange,RuleSight(Observer->GetWorld(),Target)))&&FVector::DotProduct(Facing.Vector(),Offset.GetSafeNormal())>-.17f&&Observer->GetController()->LineOfSightTo(Target);
    }
    // A world pulse (falling dust, kicked-up dust, flashing exit sign) in the last second within 6 m of the survivor,
    // in this observer's line of sight and lit range: the player watching sees where it came from.
    bool PulseGivesAway(const AMultiplayTestGameMode* GM,APawn* Observer,const AActor* Survivor)
    {
        const auto* Affix=GM?GM->GetAffixRuntime():nullptr;if(!Affix||!Observer||!Survivor||!Observer->GetController())return false;
        FVector Eye;FRotator Facing;Observer->GetActorEyesViewPoint(Eye,Facing);
        for(const auto& Pulse:Affix->GetRecentPulses())
        {
            if(Affix->GetNow()-Pulse.At>1.0||FVector::Dist2D(Pulse.Location,Survivor->GetActorLocation())>600.f||FVector::DistSquared(Pulse.Location,Eye)>FMath::Square(BotSightRange))continue;
            FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(BotPulseSight),false,Observer);
            if(!Observer->GetWorld()->LineTraceSingleByChannel(Hit,Eye,Pulse.Location,ECC_Visibility,Query))return true;
        }
        return false;
    }
    // The C-group countdowns as players read them on screen (0 shift, 1 rush, 2 quake, 3 closing). As each warning
    // shows, rolls once whether this bot heeds it; Soon says what is showing now.
    template<typename RollFn>
    void ReadForecasts(const UProjectAffixRuntime* Rules,bool (&Was)[4],bool (&Heed)[4],float Care,RollFn&& Roll,const TCHAR* Role,const FString& Id,bool (&Soon)[4])
    {
        static const TCHAR* Names[]={TEXT("shift"),TEXT("rush"),TEXT("quake"),TEXT("closing")};
        Soon[0]=Rules&&Rules->ShiftSoonOrOn();Soon[1]=Rules&&Rules->RushSoonOrOn();Soon[2]=Rules&&Rules->QuakeSoonOrOn();Soon[3]=Rules&&Rules->ClosingWarned();
        for(int32 K=0;K<4;++K)
        {
            if(Soon[K]&&!Was[K]){Heed[K]=Roll()<Care;UE_LOG(LogTemp,Display,TEXT("[BotForecast] %s=%s %s heed=%d"),Role,*Id.Left(8),Names[K],Heed[K]?1:0);}
            Was[K]=Soon[K];
        }
    }
}
void UProjectMatchBotMovement::TickComponent(float Delta,ELevelTick Kind,FActorComponentTickFunction* TickFunction)
{ServerInput=GetPendingInputVector();Super::TickComponent(Delta,Kind,TickFunction);}
void UProjectMatchBotMovement::ServerAutonomousProxyTick(float Delta)
{
    const auto* PC=HasValidData()?Cast<AMultiplayTestPlayerController>(CharacterOwner->GetController()):nullptr;
    if(PC&&PC->IsServerControlledBot()&&CharacterOwner->HasAuthority())ControlledCharacterMove(ServerInput,Delta);
}
AProjectMatchBotCharacter::AProjectMatchBotCharacter(const FObjectInitializer& Initializer)
    :Super(Initializer.SetDefaultSubobjectClass<UProjectMatchBotMovement>(ACharacter::CharacterMovementComponentName)){}
bool AProjectMatchBotCharacter::ApplyDefaultPawnAppearance()
{
    if(bAppearanceApplied)return true;
    // Clients learn the game mode class from the replicated GameState; it may arrive after this pawn.
    const UWorld* World=GetWorld();const AGameStateBase* State=World?World->GetGameState():nullptr;
    const AGameModeBase* ModeDefaults=State&&State->GameModeClass?State->GameModeClass->GetDefaultObject<AGameModeBase>():nullptr;
    const ACharacter* Template=ModeDefaults&&ModeDefaults->DefaultPawnClass?Cast<ACharacter>(ModeDefaults->DefaultPawnClass->GetDefaultObject()):nullptr;
    if(!Template||Template->GetClass()==GetClass()||!GetMesh()||!Template->GetMesh()||!GetCapsuleComponent()||!Template->GetCapsuleComponent())return false;
    auto* Body=GetMesh();auto* Source=Template->GetMesh(); // CDO component: read only.
    Body->SetSkeletalMeshAsset(Source->GetSkeletalMeshAsset());Body->SetAnimInstanceClass(Source->GetAnimClass());Body->SetRelativeTransform(Source->GetRelativeTransform());
    // Network smoothing on other clients snaps the mesh back to the offset cached at spawn; without
    // re-caching, the old (C++ default) offset makes the bot float above the floor on players' screens.
    CacheInitialMeshOffset(Source->GetRelativeLocation(),Source->GetRelativeRotation());
    for(int32 I=0;I<Source->GetNumMaterials();++I)Body->SetMaterial(I,Source->GetMaterial(I));
    GetCapsuleComponent()->SetCapsuleSize(Template->GetCapsuleComponent()->GetUnscaledCapsuleRadius(),Template->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight());
    bAppearanceApplied=true;return true;
}
void AProjectMatchBotCharacter::BeginPlay()
{
    Super::BeginPlay();
    ApplyDefaultPawnAppearance();
}
void AProjectMatchBotCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(!bAppearanceApplied)ApplyDefaultPawnAppearance(); // Late GameState on a client.
}
AMultiplayTestGameMode* UProjectMatchBots::Mode()const{return Cast<AMultiplayTestGameMode>(GetOuter());}

TSharedPtr<FProjectBotLearning> UProjectMatchBots::ExportLearning()const
{
    auto* GM=Mode();if(!GM||!GM->GetWorld()||Specs.IsEmpty())return nullptr;
    auto Learning=MakeShared<FProjectBotLearning>();
    Learning->MannequinRelief=MannequinRelief;Learning->SurvivorRelief=SurvivorRelief;
    Learning->SavedWorldSeconds=GM->GetWorld()->GetTimeSeconds();Learning->SavedRealSeconds=FPlatformTime::Seconds();
    // Pawn ids change on the next floor; the player's identity does not.
    for(const auto& Entry:Shared.Entries)if(Entry.Seen.Team==1&&Entry.Seen.Target)
        for(const auto& Pair:GM->MatchPlayerRecords)
            if(const auto* Survivor=Pair.Value.SurvivorPawn.Get();Survivor&&Survivor->GetUniqueID()==Entry.Seen.Target)
            {Learning->SurvivorHabits.Add(Pair.Value.UserId,Entry.Statistics);break;}
    // Habits not yet re-seen on this floor are still worth keeping.
    for(const auto& Pair:PendingSurvivorHabits)if(!Learning->SurvivorHabits.Contains(Pair.Key))Learning->SurvivorHabits.Add(Pair.Key,Pair.Value);
    for(const auto& Pair:Plays)Learning->Experience.Add(Pair.Key,{Pair.Value.Combos,Pair.Value.Tuning});
    Learning->FloorDepth=FloorDepth;
    return Learning;
}
void UProjectMatchBots::TrackLearning(FBotPlayState& State,const ProjectBots::Difficulty& Level,double Now,bool Worked)
{
    using namespace ProjectBots;
    uint32 Mask=0;
    for(const auto& Slot:State.Director.Slots)if(Slot.Kind!=Play::None)Mask|=1u<<static_cast<uint32>(Slot.Kind);
    const uint32 Ended=State.ActiveMask&~Mask,Started=Mask&~State.ActiveMask;State.ActiveMask=Mask;
    for(uint32 I=1;I<PlayCount;++I)
    {
        const Play Kind=static_cast<Play>(I);
        if(Ended&(1u<<I)){State.Combos.Ended(Kind,Worked,Now,Level);State.Tuning.End(Kind,Worked,Level);}
        if(Started&(1u<<I))
        {
            // Trial variant for this run (already begun if the play's start used its reach); the tell stays as is.
            State.Tuning.Begin(Kind,Level,FMath::FRand(),FMath::FRand());
            for(auto& Slot:State.Director.Slots)if(Slot.Kind==Kind)Slot.Ends=Slot.SignalEnds+(Slot.Ends-Slot.SignalEnds)*State.Tuning.DurationScale(Kind);
        }
    }
}
uint8 UProjectMatchBots::StyleOf(const FProjectMatchBotSpec& Spec)
{
    using namespace ProjectBots;
    return static_cast<uint8>(StyleFor(Persona::From(GetTypeHash(Spec.BotId)*2654435761u+1u),Spec.Role==TEXT("Mannequin")));
}
void UProjectMatchBots::LoadExperience(FBotPlayState& State,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level)
{
    if(State.ExperienceLoaded)return;
    State.ExperienceLoaded=true;
    TMap<uint8,FProjectBotExperience> Pool;
    if(Spec.Experience.IsEmpty()||!DecodeExperience(Spec.Experience,Pool))return;
    if(const auto* Mine=Pool.Find(StyleOf(Spec)))
    {
        // Level caps always apply, whatever was stored.
        State.Combos=Mine->Combos;State.Combos.CarryOver(Level);
        State.Tuning=Mine->Tuning;State.Tuning.CarryOver(Level);
    }
}
FString UProjectMatchBots::EncodeExperience(const TMap<uint8,FProjectBotExperience>& Styles)
{
    using namespace ProjectBots;
    FString Text=TEXT("v1");
    TArray<uint8> Keys;Styles.GetKeys(Keys);Keys.Sort();
    for(uint8 Key:Keys)
    {
        const auto& Entry=Styles[Key];FString Combos,Knobs;
        for(const auto& Link:Entry.Combos.Links)if(Link.From!=Play::None&&Link.To!=Play::None&&Link.Score>0)
            Combos+=FString::Printf(TEXT("%s%d-%d-%d"),Combos.IsEmpty()?TEXT(""):TEXT(","),int32(Link.From),int32(Link.To),FMath::Clamp(FMath::RoundToInt(Link.Score*10),1,60));
        for(size_t I=1;I<PlayCount;++I)
        {
            const auto& K=Entry.Tuning.Knobs[I];
            const int32 Dur=FMath::Clamp(FMath::RoundToInt(K.Duration*100),50,150),Reach=FMath::Clamp(FMath::RoundToInt(K.Reach*100),50,150);
            if(Dur!=100||Reach!=100)Knobs+=FString::Printf(TEXT("%s%d-%d-%d"),Knobs.IsEmpty()?TEXT(""):TEXT(","),int32(I),Dur,Reach);
        }
        Text+=FString::Printf(TEXT("|%d;%s;%s"),int32(Key),*Combos,*Knobs);
    }
    return Text.Len()<=2048?Text:FString(TEXT("v1"));
}
bool UProjectMatchBots::DecodeExperience(const FString& Text,TMap<uint8,FProjectBotExperience>& Styles)
{
    using namespace ProjectBots;
    Styles.Reset();
    if(!FProjectMatchBotSpec::IsExperienceText(Text))return false;
    TArray<FString> Entries;Text.RightChop(2).ParseIntoArray(Entries,TEXT("|"),true);
    auto Numbers=[](const FString& Item,int32 (&Out)[3]){TArray<FString> Parts;Item.ParseIntoArray(Parts,TEXT("-"),false);
        if(Parts.Num()!=3)return false;for(int32 I=0;I<3;++I){if(Parts[I].IsEmpty()||Parts[I].Len()>3)return false;Out[I]=FCString::Atoi(*Parts[I]);}return true;};
    for(const FString& Entry:Entries)
    {
        TArray<FString> Fields;Entry.ParseIntoArray(Fields,TEXT(";"),false);
        if(Fields.Num()!=3||Fields[0].IsEmpty()||Fields[0].Len()>2)return false;
        const int32 Key=FCString::Atoi(*Fields[0]);if(Key<0||Key>7)return false;
        FProjectBotExperience Experience;int32 N[3];
        TArray<FString> Items;Fields[1].ParseIntoArray(Items,TEXT(","),true);
        int32 Slot=0;
        for(const FString& Item:Items)
        {
            if(!Numbers(Item,N)||N[0]<1||N[0]>=int32(PlayCount)||N[1]<1||N[1]>=int32(PlayCount)||N[0]==N[1]||N[2]<1||N[2]>60)return false;
            if(Slot<int32(Experience.Combos.Links.size()))Experience.Combos.Links[Slot++]={static_cast<Play>(N[0]),static_cast<Play>(N[1]),N[2]/10.f};
        }
        Items.Reset();Fields[2].ParseIntoArray(Items,TEXT(","),true);
        for(const FString& Item:Items)
        {
            if(!Numbers(Item,N)||N[0]<1||N[0]>=int32(PlayCount)||N[1]<50||N[1]>150||N[2]<50||N[2]>150)return false;
            auto& K=Experience.Tuning.Knobs[N[0]];K.Duration=K.TrialDuration=N[1]/100.f;K.Reach=K.TrialReach=N[2]/100.f;
        }
        Styles.Add(static_cast<uint8>(Key),Experience);
    }
    return true;
}
TArray<FProjectBotExperienceUpload> UProjectMatchBots::ExportExperience()const
{
    // One pool per role and level: start from what the bots arrived with, then write this match's styles over it.
    TMap<FString,TMap<uint8,FProjectBotExperience>> Pools;TMap<FString,FProjectMatchBotSpec> Keys;
    for(const auto& Spec:Specs)
    {
        const FString Key=FString::Printf(TEXT("%s:%d"),*Spec.Role,Spec.Difficulty);
        if(!Pools.Contains(Key)){auto& Pool=Pools.Add(Key);DecodeExperience(Spec.Experience,Pool);Keys.Add(Key,Spec);}
        const auto* State=Plays.Find(Spec.BotId);if(!State)continue;
        const auto Level=ProjectBots::Difficulty::For(Spec.Difficulty);
        FProjectBotExperience Grown{State->Combos,State->Tuning};
        // Level caps again on the way out, so a stored pool can never exceed its level.
        Grown.Combos.Cap(Level);
        for(auto& K:Grown.Tuning.Knobs){K.Trial=false;const float R=ProjectBots::PlayTuning::Range(Level);K.Duration=FMath::Clamp(K.Duration,1-R,1+R);K.Reach=FMath::Clamp(K.Reach,1-R,1+R);}
        Pools[Key].Add(StyleOf(Spec),Grown);
    }
    TArray<FProjectBotExperienceUpload> Out;
    for(const auto& Pair:Pools){const auto& Spec=Keys[Pair.Key];Out.Add({Spec.Role,EncodeExperience(Pair.Value),Spec.Difficulty});}
    // One line per match for tallying outcomes by plan (e.g. grep "[BotScript]" in the server log).
    if(const auto* GM=Mode())
    {
        int32 Escaped=0,Caught=0;FString Levels;
        for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor"))
        {Escaped+=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Escaped;Caught+=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Eliminated;}
        for(const auto& Spec:Specs)Levels+=FString::Printf(TEXT("%s%s%d"),Levels.IsEmpty()?TEXT(""):TEXT(","),Spec.Role==TEXT("Mannequin")?TEXT("M"):TEXT("S"),Spec.Difficulty);
        const auto Script=ScriptOf();
        UE_LOG(LogTemp,Display,TEXT("[BotScript] Match=%s Mannequin=%s Survivors=%s Bots=%s Floor=%d Escaped=%d Caught=%d Seconds=%.0f"),*MatchId,
            ANSI_TO_TCHAR(ProjectBots::MatchScript::Name(Script.Mannequin)),ANSI_TO_TCHAR(ProjectBots::MatchScript::Name(Script.Survivors)),*Levels,FloorDepth,Escaped,Caught,GM->GetElapsedMatchSeconds());
    }
    return Out;
}
void UProjectMatchBots::ImportLearning(const FProjectBotLearning& Learning)
{
    auto* GM=Mode();if(!GM||!GM->GetWorld())return;
    // The new map's clock started over; shift saved times so habits and relief age by the real travel time.
    const double Offset=GM->GetWorld()->GetTimeSeconds()-(Learning.SavedWorldSeconds+FMath::Max(0.,FPlatformTime::Seconds()-Learning.SavedRealSeconds));
    MannequinRelief=Learning.MannequinRelief;MannequinRelief.Rebase(Offset);
    SurvivorRelief=Learning.SurvivorRelief;SurvivorRelief.Rebase(Offset);
    PendingSurvivorHabits=Learning.SurvivorHabits;
    FloorDepth=FMath::Clamp(Learning.FloorDepth+1,0,32); // One floor further down.
    for(auto& Pair:PendingSurvivorHabits)Pair.Value.Rebase(Offset); // Also drops the old map's rest spots.
    for(const auto& Pair:Learning.Experience)
    {
        // Next floor: same bot, same growth; only the timing and the unfinished trials are dropped.
        auto& State=Plays.FindOrAdd(Pair.Key);State.Combos=Pair.Value.Combos;State.Combos.Rebase();
        State.Tuning=Pair.Value.Tuning;for(auto& K:State.Tuning.Knobs)K.Trial=false;State.ExperienceLoaded=true;
    }
}

int32 UProjectMatchBots::MannequinCountFor(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,int32 Standard)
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
    const float Roll=static_cast<float>(HashCombine(GetTypeHash(Match),31u)%1000u)/1000.f;
    const int32 Count=MannequinsFor(Makeup,Level,Standard,Roll);
    UE_LOG(LogTemp,Display,TEXT("[BotRoster] Makeup=%d Level=%d Mannequins=%d Standard=%d"),static_cast<int32>(Makeup),Level,Count,Standard);
    return Count;
}
bool UProjectMatchBots::AcceptRoster(const FString& Room,const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,FString& Error)
{
    auto* GM=Mode();
    // Test switches as the bots (this module) see them (12-19): the simulation sets them from the editor module.
    UE_LOG(LogTemp,Display,TEXT("[BotSim] GameSwitches Ablate=%d Park=%d HumanTeam=%d RefStandIns=%d SoloDiag=%d Probe=%d"),ProjectBots::AblationMask(),
        ProjectBots::ParkOverride(),ProjectBots::HumanTeamOverride()?1:0,ProjectBots::ReferenceStandIns()?1:0,ProjectBots::SoloDiagnostic(),ProjectBots::Difficulty::Probe());
    if(!GM||!GM->HasAuthority()){Error=TEXT("Bot roster requires server authority.");return false;}
#if !UE_BUILD_SHIPPING
    // Balance comparison runs only (-BotSimEvolution=2 = the earlier, slower habit growth). Never in shipping.
    {float Evolution=1.f;FParse::Value(FCommandLine::Get(),TEXT("BotSimEvolution="),Evolution);ProjectBots::Difficulty::EvolutionScale()=Evolution;}
#endif
    if(Bots.IsEmpty()){if(Specs.IsEmpty())return true;Error=TEXT("Missing frozen bot roster.");return false;}
    FGuid R,M;TSet<FString> Ids;int32 Mannequins=0,Survivors=0;
    if(Bots.Num()>3||!FGuid::Parse(Room,R)||!R.IsValid()||!FGuid::Parse(Match,M)||!M.IsValid()){Error=TEXT("Invalid bot match identity.");return false;}
    for(const auto& Bot:Bots)
    {
        FGuid Id;
        if(!FGuid::Parse(Bot.BotId,Id)||!Id.IsValid()||Ids.Contains(Id.ToString())||Bot.Difficulty<1||Bot.Difficulty>5||
            Bot.DisplayName.IsEmpty()||Bot.DisplayName.Len()>48||(Bot.Role!=TEXT("Mannequin")&&Bot.Role!=TEXT("Survivor")))
        {Error=TEXT("Invalid frozen bot roster.");return false;}
        Ids.Add(Id.ToString());Mannequins+=Bot.Role==TEXT("Mannequin");Survivors+=Bot.Role==TEXT("Survivor");
    }
    if(Mannequins>1||Survivors>2){Error=TEXT("Invalid bot role allocation.");return false;}
    auto Sorted=Bots;Sorted.Sort([](const auto& A,const auto& B){return A.BotId<B.BotId;});
    if(!Specs.IsEmpty())
    {if(SourceRoom!=Room||MatchId!=Match||Specs!=Sorted){Error=TEXT("Bot roster changed after admission.");return false;}return true;}
    SourceRoom=Room;MatchId=Match;Specs=MoveTemp(Sorted);Error.Reset();GM->SetBotMannequinCount(MatchId,Specs);return true;
}

bool UProjectMatchBots::SpawnParticipants()
{
    auto* GM=Mode();auto* World=GM?GM->GetWorld():nullptr;
    if(!World||!GM->bServerWorldInitialized||!World->HasBegunPlay())return false;
    bool HasHuman=false;for(const auto& Pair:GM->MatchPlayerRecords)HasHuman|=Pair.Key.IsValid()&&!Pair.Value.bServerBot;
    if(!HasHuman&&!GM->HasOpenObservers())return false; // A pre-login reservation cannot start an unattended match.
    for(const auto* List:{&Specs,&StandIns})for(const auto& Spec:*List)if(!SpawnOne(Spec,true)){Failed=true;return false;}
    Spawned=true;GM->TryStartAuthoritativeMatch();return true;
}

AMultiplayTestPlayerController* UProjectMatchBots::SpawnOne(const FProjectMatchBotSpec& Spec,bool Arrival)
{
    auto* GM=Mode();auto* World=GM->GetWorld();
    {
        const FString Id=TEXT("Bot:")+Spec.BotId;
        AMultiplayTestPlayerController* PC=nullptr;
        for(TActorIterator<AMultiplayTestPlayerController> It(World);It;++It)
            if(It->IsServerControlledBot()&&It->GetAuthenticatedUserId()==Id&&It->GetAuthenticatedMatchId()==MatchId){PC=*It;break;}
        if(!PC)
        {
            PC=World->SpawnActorDeferred<AMultiplayTestPlayerController>(AMultiplayTestPlayerController::StaticClass(),FTransform::Identity,GM,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
            if(!PC)return nullptr;PC->bServerControlledBot=true;
            FProjectProject01ValidatedJoinClaim Claim;Claim.UserId=Id;Claim.DisplayName=Spec.DisplayName;Claim.Role=Spec.Role;Claim.MatchId=MatchId;Claim.RoomId=SourceRoom;
            PC->SetAuthenticatedLobbyIdentity(Claim);UGameplayStatics::FinishSpawningActor(PC,FTransform::Identity);
        }
        GM->ExplicitRoleControllers.Add(PC);
        if(Spec.Role==TEXT("Mannequin")){GM->RequestedMannequinControllers.Add(PC);GM->MannequinController=PC;}
        const FMultiplayTestServerPlayerRecord* Previous=GM->MatchPlayerRecords.Find(PC);
        if(!Previous&&GM->MatchCarryover)Previous=GM->MatchCarryover->Players.Find(Id);
        if(!Previous)if(auto* GI=GM->GetGameInstance<UProjectProject01GameInstance>();GI&&GI->ServerMatchCarryover&&GI->ServerMatchCarryover->MatchId==MatchId)
        {GM->MatchCarryover=GI->ServerMatchCarryover;Previous=GM->MatchCarryover->Players.Find(Id);}
        const bool Alive=!Previous||(!Previous->bForfeited&&
            (Previous->SurvivorState==EMultiplayTestSurvivorState::Active||Previous->SurvivorState==EMultiplayTestSurvivorState::TransitionWaiting));
        if(Previous)PC->PrepareLevelTransitionCarryover(Spec.Role==TEXT("Mannequin")||Alive);
        if(Spec.Role==TEXT("Survivor")&&!Alive)
            if(APawn* UnexpectedPawn=PC->GetPawn()){PC->UnPossess();UnexpectedPawn->Destroy();}
        if(Spec.Role==TEXT("Survivor")&&Alive&&!Cast<AProjectMatchBotCharacter>(PC->GetPawn()))
        {
            // Seamless travel may restart the controller with DefaultPawnClass. Replace only
            // that bot body, otherwise it has no server-driven movement and stands still.
            APawn* OldPawn=PC->GetPawn();if(OldPawn){PC->UnPossess();OldPawn->Destroy();}
            AActor* Start=GM->ChoosePlayerStart(PC);if(!Start)return nullptr;
            FVector Location=Start->GetActorLocation();const auto* Template=GM->DefaultPawnClass?Cast<ACharacter>(GM->DefaultPawnClass->GetDefaultObject()):GetDefault<AProjectMatchBotCharacter>();
            const float Half=Template?Template->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight():88.f;
            if(auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
            {FNavLocation Floor;if(Nav->ProjectPointToNavigation(Location,Floor,FVector(180,180,300)))Location=Floor.Location+FVector(0,0,Half+2);}
            FActorSpawnParameters Params;Params.Owner=PC;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
            auto* Pawn=World->SpawnActor<AProjectMatchBotCharacter>(AProjectMatchBotCharacter::StaticClass(),Location,Start->GetActorRotation(),Params);
            if(!Pawn)return nullptr;
            Pawn->ApplyDefaultPawnAppearance(); // Same call runs on every client in the pawn's BeginPlay/Tick.
            PC->Possess(Pawn);Pawn->SetAutonomousProxy(true);GM->SetPlayerDefaults(Pawn);PC->SetControlRotation(Start->GetActorRotation());
            if(Previous)Pawn->SetRemainingDeathCountForGameMode(Previous->RemainingDeathCount);
            Pawn->GetCharacterMovement()->bCanWalkOffLedges=false;
        }
        if(Spec.Role==TEXT("Mannequin"))GM->AssignRandomInitialMannequinView(PC);
        // A stand-in joins a running match: the loading gate is long released.
        GM->RegisterMatchPlayer(PC);if(Arrival)GM->InitializeLoadingGate(PC);Controllers.Add(Spec.BotId,PC);
        if(Spec.Role==TEXT("Survivor"))if(auto* Record=GM->MatchPlayerRecords.Find(PC))
            Record->SurvivorPawn=Cast<APlayerCharacter>(PC->GetPawn());
        return PC;
    }
}

bool UProjectMatchBots::AddStandIn(const FMultiplayTestServerPlayerRecord& Leaver)
{
    auto* GM=Mode();
    if(!GM||!GM->HasAuthority()||Leaver.Role!=TEXT("Survivor")||Leaver.UserId.IsEmpty()||StandInFor.FindKey(Leaver.UserId))return false;
    if(MatchId.IsEmpty())MatchId=GM->AuthoritativeMatchId;
    if(SourceRoom.IsEmpty())SourceRoom=FGuid::NewGuid().ToString();
    // Beside a human the stand-in is a helper (TickSurvivor sees the human ally). Level: the bot mannequin's, else average.
    int32 Level=3;for(const auto& Spec:Specs)if(Spec.Role==TEXT("Mannequin"))Level=Spec.Difficulty;
    const FProjectMatchBotSpec Spec{FGuid::NewGuid().ToString(),FString::Printf(TEXT("%s (봇)"),*Leaver.DisplayName.Left(40)),TEXT("Survivor"),Level};
    auto* PC=SpawnOne(Spec,false);auto* Pawn=PC?Cast<APlayerCharacter>(PC->GetPawn()):nullptr;
    if(!Pawn)
    {
        if(PC){if(APawn* Body=PC->GetPawn()){PC->UnPossess();Body->Destroy();}GM->MatchPlayerRecords.Remove(PC);PC->Destroy();}
        Controllers.Remove(Spec.BotId);return false;
    }
    // Plays on from where the leaver was, with the lives the leaver had.
    Pawn->SetActorTransform(Leaver.LastPawnTransform,false,nullptr,ETeleportType::TeleportPhysics);PC->SetControlRotation(Leaver.LastPawnTransform.Rotator());
    Pawn->SetRemainingDeathCountForGameMode(Leaver.RemainingDeathCount);
    if(auto* Record=GM->MatchPlayerRecords.Find(PC)){Record->RemainingDeathCount=Leaver.RemainingDeathCount;Record->SurvivorState=EMultiplayTestSurvivorState::Active;}
    PC->SetServerMatchState(GM->AuthoritativeMatchPhase,EMultiplayTestSurvivorState::Active);
    StandIns.Add(Spec);StandInFor.Add(Spec.BotId,Leaver.UserId);Spawned=true;
    return true;
}

bool UProjectMatchBots::ReleaseStandIn(const FString& UserId,FTransform& Where,int32& Lives,EMultiplayTestSurvivorState& State)
{
    auto* GM=Mode();const FString* BotId=GM?StandInFor.FindKey(UserId):nullptr;if(!BotId)return false;
    const FString Id=*BotId;StandInFor.Remove(Id);StandIns.RemoveAll([&](const FProjectMatchBotSpec& Spec){return Spec.BotId==Id;});
    auto* PC=Controllers.FindRef(Id).Get();Controllers.Remove(Id);if(!PC)return false;
    const auto* Record=GM->MatchPlayerRecords.Find(PC);
    if(Record){State=Record->SurvivorState;Lives=Record->RemainingDeathCount;}
    if(auto* Pawn=Cast<APlayerCharacter>(PC->GetPawn())){Where=Pawn->GetActorTransform();Lives=Pawn->GetRemainingDeathCount();PC->UnPossess();Pawn->Destroy();}
    else if(Record&&Record->SurvivorPawn.IsValid()){Where=Record->SurvivorPawn->GetActorTransform();Record->SurvivorPawn->Destroy();}
    GM->MatchPlayerRecords.Remove(PC);GM->ExplicitRoleControllers.Remove(PC);PC->Destroy();
    return Record!=nullptr;
}

void UProjectMatchBots::KeepStandIn(const FString& UserId)
{
    if(const FString* BotId=StandInFor.FindKey(UserId))StandInFor.Remove(FString(*BotId));
}

void UProjectMatchBots::AcceptStandIns(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,const TMap<FString,FString>& Owners)
{
    if(Bots.IsEmpty())return;
    if(MatchId.IsEmpty())MatchId=Match;if(SourceRoom.IsEmpty())SourceRoom=FGuid::NewGuid().ToString();
    for(const auto& Spec:Bots)if(!StandIns.ContainsByPredicate([&](const FProjectMatchBotSpec& S){return S.BotId==Spec.BotId;}))StandIns.Add(Spec);
    for(const auto& Pair:Owners)StandInFor.Add(Pair.Key,Pair.Value);
}

void UProjectMatchBots::NoteProgress(double Now)
{
    auto* GM=Mode();if(!GM)return;
    // A catch, an escape or someone through the exit counts as progress for both sides.
    int32 Outcomes=0;
    for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor"))Outcomes+=Pair.Value.SurvivorState!=EMultiplayTestSurvivorState::Active;
    if(LastProgressAt<0||Outcomes!=LastOutcomeCount){LastProgressAt=Now;LastOutcomeCount=Outcomes;}
    // So does any survivor (bot or human) getting 4 m closer to its nearest exit than it has been so far.
    ScanObjectives();
    for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor")&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active)
        if(const APawn* Pawn=Pair.Value.SurvivorPawn.Get())
        {
            AActor* Exit=nullptr;float D=MAX_flt;
            for(const auto& Entry:Objectives)if(AActor* Objective=Entry.Get()){const float To=FVector::Dist2D(Pawn->GetActorLocation(),Objective->GetActorLocation());if(To<D){D=To;Exit=Objective;}}
            if(!Exit)continue;
            auto& Best=ClosestToExit.FindOrAdd(Pair.Value.UserId,D);auto& For=ProgressExit.FindOrAdd(Pair.Value.UserId);
            if(For.Get()!=Exit){For=Exit;Best=D;continue;}
            if(D<Best-400.f){Best=D;LastProgressAt=Now;}
        }
}
void UProjectMatchBots::Tick(float Delta)
{
    auto* GM=Mode();if(!GM||!GM->HasAuthority()||(Specs.IsEmpty()&&StandIns.IsEmpty()))return;
    if(Failed)
    {
        if(GM->AuthoritativeMatchPhase==EMultiplayTestMatchPhase::Ending||GM->AuthoritativeMatchPhase==EMultiplayTestMatchPhase::Results)return;
        // An infrastructure failure is not a victory, defeat or ranked result.
        GM->SetAuthoritativeMatchPhase(EMultiplayTestMatchPhase::Ending);
        for(const auto& Pair:GM->MatchPlayerRecords)if(auto* PC=Pair.Key.Get();PC&&!PC->IsServerControlledBot())
            PC->ClientFailLoadingGate(TEXT("봇 참가자를 준비하지 못했습니다. 다시 로그인해 주세요."));
        if(IsRunningDedicatedServer())GM->GetWorldTimerManager().SetTimerForNextTick([](){FPlatformMisc::RequestExit(false);});
        return;
    }
    if(!Spawned&&!SpawnParticipants())return;
    if(!GM->IsAuthoritativeMatchInProgress())return;
    NoteProgress(GM->GetWorld()->GetTimeSeconds());
    if(const double Now=GM->GetWorld()->GetTimeSeconds();Now>=PruneBrainsAt)
    {
        // Destroyed bodies (capture, level travel) leave stale weak keys behind.
        PruneBrainsAt=Now+5.;
        for(auto It=Brains.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
    }
    if(const double Now=GM->GetWorld()->GetTimeSeconds();Now>=ReliefScanAt){ReliefScanAt=Now+.5;TrackRelief(Now);}
    for(const auto& Spec:Specs)
    {
        auto* PC=Controllers.FindRef(Spec.BotId).Get();if(!PC){Failed=true;return;}
        // CPU cost of the bot decisions per side (12-19, ablation test): wall time spent in this bot's tick.
        const bool CostBody=Spec.Role==TEXT("Mannequin");const double CostStart=FPlatformTime::Seconds();
        if(CostBody)TickMannequin(PC,Spec,Delta);else TickSurvivor(PC,Spec,Delta);
        {auto& CostSide=SideOf(CostBody);CostSide.CpuSec+=FPlatformTime::Seconds()-CostStart;++CostSide.CpuCalls;}
    }
    // A stand-in that cannot be found is simply gone (handed back); never an infrastructure failure.
    for(const auto& Spec:TArray<FProjectMatchBotSpec>(StandIns))if(auto* PC=Controllers.FindRef(Spec.BotId).Get())
    {const double CostStart=FPlatformTime::Seconds();TickSurvivor(PC,Spec,Delta);auto& CostSide=SideOf(false);CostSide.CpuSec+=FPlatformTime::Seconds()-CostStart;++CostSide.CpuCalls;}
}
void UProjectMatchBots::Sense(APawn* Observer,AActor* Target,uint32 Team,FProjectMatchBotBrain& B,bool Visible,bool HumanAlly)
{
    const double Now=Mode()->GetWorld()->GetTimeSeconds();
    B.Visible=Visible&&IsValid(Target);if(!B.Visible)return;
    const bool Fresh=B.Target.Get()!=Target||Now-B.SeenAt>B.Policy.Profile.Memory;
    auto* Pawn=Cast<APawn>(Target);const FRotator Facing=Pawn?Pawn->GetViewRotation():Target->GetActorRotation();
    const float Turn=Fresh?0:FMath::FindDeltaAngleDegrees(B.PreviousYaw,Facing.Yaw)/90.f;B.PreviousYaw=Facing.Yaw;
    if(Fresh)
    {
        B.ReactAt=Now+B.Policy.Profile.Reaction*(HumanAlly?1.1:1.)*(.85+.4*B.Policy.Random());
        // A sudden close encounter costs a human an extra beat ("whoa"), less for skilled and bold players.
        B.ReactAt+=ProjectBots::StartleSeconds(B.Policy.Profile,B.Policy.Character,FVector::Dist(Observer->GetActorLocation(),Target->GetActorLocation()));
    }
    B.Target=Target;B.Known=Target->GetActorLocation();B.SeenAt=Now;
    const FVector Velocity=Target->GetVelocity();const bool Watching=FVector::DotProduct(Facing.Vector(),(Observer->GetActorLocation()-B.Known).GetSafeNormal())>.6f;
    // First sighting on a new floor: re-attach the habits learned about this survivor on earlier floors.
    if(Team==1&&!PendingSurvivorHabits.IsEmpty())
        for(const auto& Pair:Mode()->MatchPlayerRecords)if(Pair.Value.SurvivorPawn.Get()==Target)
        {
            if(const auto* Habits=PendingSurvivorHabits.Find(Pair.Value.UserId))
            {Shared.SeedHabits(Team,Target->GetUniqueID(),*Habits);PendingSurvivorHabits.Remove(Pair.Value.UserId);}
            break;
        }
    const auto ObserverAt=V(Observer->GetActorLocation());
    Shared.Publish({Team,Observer->GetUniqueID(),Target->GetUniqueID(),V(B.Known),V(Velocity),Now},true,.2f,Velocity.SizeSquared2D()<1225,Velocity.SizeSquared2D()>122500,Watching,Turn,&ObserverAt);
}
ProjectBots::Context UProjectMatchBots::Context(const FProjectMatchBotBrain& B,bool Mannequin,uint32 Viewer)const
{
    ProjectBots::Context C;C.Playing=Mode()->IsAuthoritativeMatchInProgress();C.Mannequin=Mannequin;
    C.MatchSeconds=Mode()->GetElapsedMatchSeconds(); // Carried across floors: evolution spans the whole match.
    const double Now=Mode()->GetWorld()->GetTimeSeconds();const bool Known=B.Target.IsValid()&&Now>=B.ReactAt&&Now-B.SeenAt<=B.Policy.Profile.Memory;
    C.Visible=Known&&B.Visible;C.Remembered=Known;
    if(Known)if(const auto* Entry=Shared.Find(Mannequin?1:2,B.Target->GetUniqueID(),Now,B.Policy.Profile.Memory,Viewer))C.Opponent=Entry->Statistics.Read(Now);
    return C;
}
void UProjectMatchBots::InitializeBrain(FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,uint32 Salt)
{
    if(B.Initialized)return;
    B.Initialized=true;B.Policy.Reset(Spec.Difficulty,GetTypeHash(Spec.BotId)^Salt);
    // One personality per bot identity, shared by every mannequin body that bot controls.
    B.Policy.Character=ProjectBots::Persona::From(GetTypeHash(Spec.BotId)*2654435761u+1u);
    B.Policy.Character.PlayStyle=static_cast<uint8>(ProjectBots::StyleFor(B.Policy.Character,Spec.Role==TEXT("Mannequin")));
}
FRotator UProjectMatchBots::HumanLook(FProjectMatchBotBrain& B,const FRotator& Current,const FRotator& Target,float Delta)
{
    // Re-sync when something else (AI controller, possession, teleport) turned the body meanwhile.
    if(!B.Gaze.Initialized||FMath::Abs(FRotator::NormalizeAxis(Current.Yaw-B.Gaze.Yaw))>25.f)B.Gaze.Snap(Current.Yaw,FRotator::NormalizeAxis(Current.Pitch));
    B.Gaze.Step(Target.Yaw,FRotator::NormalizeAxis(Target.Pitch),Delta,B.Policy.Profile,B.Policy.Character,B.Policy.Random()*2-1,B.Policy.Random()*2-1);
    return FRotator(B.Gaze.Pitch,B.Gaze.Yaw,0);
}
bool UProjectMatchBots::Move(APawn* Pawn,FProjectMatchBotBrain& B,const FVector& Goal,float Delta,bool FaceTravel,bool Calm)
{
    auto* World=Mode()->GetWorld();const double Now=World->GetTimeSeconds();
    // Corner peek: stand still briefly and look where the path turns. Moving=true keeps the plan alive.
    if(Now<B.PauseUntil){if(FaceTravel){const FRotator Look=HumanLook(B,Pawn->GetActorRotation(),B.PeekDirection.Rotation(),Delta);Pawn->SetActorRotation(FRotator(0,Look.Yaw,0));}return true;}
    if(Now>=B.PathAt)
    {
        B.PathAt=Now+FMath::Max(.4f,B.Policy.Profile.Reaction);
        auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);FNavLocation Projected;B.Path.Reset();B.PathIndex=1;
        if(!Nav||!Nav->ProjectPointToNavigation(Goal,Projected,FVector(180,180,250)))
        {
            UE_VLOG_LOCATION(Pawn, LogProjectBotDecision, Log, Goal, 25.f, FColor::Red, TEXT("Goal could not be projected onto navigation"));
            return false;
        }
        auto* Path=UNavigationSystemV1::FindPathToLocationSynchronously(World,Pawn->GetActorLocation(),Projected.Location,Pawn);
        if(!Path||!Path->IsValid()||Path->IsPartial())
        {
            UE_VLOG_LOCATION(Pawn, LogProjectBotDecision, Log, Projected.Location, 25.f, FColor::Red, TEXT("No complete path to projected goal"));
            return false;
        }
        B.Path=Path->PathPoints;
#if ENABLE_VISUAL_LOG
        if (FVisualLogger::IsRecording())
            for (int32 Index=1; Index<B.Path.Num(); ++Index)
                UE_VLOG_SEGMENT(Pawn, LogProjectBotDecision, Log, B.Path[Index-1], B.Path[Index], FColor::Green, TEXT("Selected navigation path"));
#endif
    }
    const auto& Quirks=B.Policy.Character;const float Mistake=ProjectBots::MistakeScale(B.Policy.Profile);
    // Corner style: some people cut corners wide, others hug them (50-110 cm switch radius).
    const float Switch=50.f+60.f*Quirks.Wobble;
    if(B.Path.IsValidIndex(B.PathIndex)&&FVector::DistSquared2D(Pawn->GetActorLocation(),B.Path[B.PathIndex])<FMath::Square(Switch))
    {
        ++B.PathIndex;
        // Hesitation: when calm, a curious bot sometimes stops at a sharp turn to look around it first.
        if(Calm&&Now>=B.PeekCooldown&&B.Path.IsValidIndex(B.PathIndex)&&B.PathIndex>=1)
        {
            const FVector In=(B.Path[B.PathIndex-1]-Pawn->GetActorLocation()).GetSafeNormal2D(),Out=(B.Path[B.PathIndex]-B.Path[B.PathIndex-1]).GetSafeNormal2D();
            if(FVector::DotProduct(In,Out)<.55f&&B.Policy.Random()<Quirks.Curiosity*(.25f+.35f*Mistake))
            {
                B.PeekDirection=Out;B.PeekCooldown=Now+6;
                B.PauseUntil=Now+(.25f+.45f*B.Policy.Random())*(1.2f-.4f*Quirks.Patience);
                if(auto* Movement=Pawn->GetMovementComponent())Movement->StopMovementImmediately();return true;
            }
        }
    }
    if(!B.Path.IsValidIndex(B.PathIndex)){B.PathAt=Now;return false;}
    // Small lateral sway: nobody walks a navmesh polyline exactly. Larger and lazier at low levels.
    const float Sway=FMath::Sin(static_cast<float>(Now)*(1.9f+1.6f*Quirks.Wobble)+Quirks.Phase)*(2.f+6.f*Mistake)*(.5f+Quirks.Wobble);
    FVector Direction=(B.Path[B.PathIndex]-Pawn->GetActorLocation()).GetSafeNormal2D().RotateAngleAxis(Sway,FVector::UpVector);
    // 2026-12-26 F9: pass known bodies with room to spare. The path knows nothing of mannequins and the step check below looks only
    // 85 cm ahead, so a bot brushed past a body it knew about and touching always catches (M1 32.5%, P1 35.3%, S3 18.2% of catches
    // were the body it was watching). Known = last seen spot in its threat memory. If the turned heading is blocked, the fallbacks
    // below still take the plain path heading, so a tight spot never stops the bot.
    if(const float Look=ProjectBots::PassLook(B.Policy.Profile);Look>0.f&&!B.Threats.IsEmpty())
    {
        TArray<ProjectBots::ThreatView,TInlineAllocator<6>> Known;
        for(const auto& Threat:B.Threats)Known.Add({V(Threat.Position),0.f,Threat.Covered});
        Direction=U(ProjectBots::PassHeading(V(Pawn->GetActorLocation()),V(Direction),Known.GetData(),Known.Num(),Look,ProjectBots::PassClearance));
    }
    ProjectBots::Vec Neighbours[12];size_t Count=0;
    // Steer only reacts inside the separation radius: skip far bodies so near ones are never crowded out by the cap.
    for(TActorIterator<ACharacter> It(World);It&&Count<12;++It)
        if(*It!=Pawn&&!It->IsHidden()&&FVector::DistSquared2D(It->GetActorLocation(),Pawn->GetActorLocation())<FMath::Square(160.f))Neighbours[Count++]=V(It->GetActorLocation());
    {
        // Behaviour counter (ablation test): moving time spent inside the separation radius of a body of the same side.
        const bool BehaviourBody=Pawn->IsA<AMannequinAICharacter>();bool BehaviourNear=false;
        for(TActorIterator<ACharacter> Near(World);Near&&!BehaviourNear;++Near)
            BehaviourNear=*Near!=Pawn&&!Near->IsHidden()&&Near->IsA<AMannequinAICharacter>()==BehaviourBody&&FVector::DistSquared2D(Near->GetActorLocation(),Pawn->GetActorLocation())<FMath::Square(160.f);
        auto& BehaviourSide=SideOf(BehaviourBody);BehaviourSide.MoveSec+=Delta;if(BehaviourNear)BehaviourSide.ClumpSec+=Delta;
    }
    const float Remaining=B.PathIndex==B.Path.Num()-1?FVector::Dist2D(Pawn->GetActorLocation(),B.Path.Last()):200.f;
    const auto Velocity=ProjectBots::Steer(V(Pawn->GetActorLocation()),V(Direction),Neighbours,Count,160,1,Remaining);
    FVector Travel=U(Velocity).GetSafeNormal2D();auto* Character=Cast<ACharacter>(Pawn);if(!Character)return false;
    const auto* Capsule=Character->GetCapsuleComponent();FCollisionQueryParams Query(SCENE_QUERY_STAT(MatchBotStep),false,Pawn);FHitResult Hit;
    auto Clear=[&](FVector D){return !World->SweepSingleByChannel(Hit,Pawn->GetActorLocation(),Pawn->GetActorLocation()+D*85,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(),FMath::Max(Capsule->GetScaledCapsuleRadius(),Capsule->GetScaledCapsuleHalfHeight()-8)),Query);};
    if(!Clear(Travel))Travel=Direction;
    if(!Clear(Travel)){Travel=(B.Path[B.PathIndex]-Pawn->GetActorLocation()).GetSafeNormal2D();} // Sway never blocks a clear path.
    if(!Clear(Travel))
    {
        // A closed working fire shutter in the way (the 1F exit row is always shut): a survivor bot opens it like a player
        // does - working panel, right in front, after a human beat - and waits while it rises (Docs/FireShutterLayout.md).
        // Broken panels never open; mannequin bodies never get here (only survivors are APlayerCharacter).
        auto* Shutter=Cast<AFireShutterActor>(Hit.GetActor());const auto* Survivor=Cast<APlayerCharacter>(Pawn);auto* GM=Mode();
        // The helper beside a human never operates shutters (user, 2026-11-27): it waits for the human. Exception (2026-12-27):
        // once nobody else is left moving on this floor. A floor change needs every living survivor, and whoever reaches the exit
        // first waits there and cannot come back, so a helper behind a closed working shutter held the match until time ran out
        // (P line: 10-19% of games, both survivors alive; M line 0%).
        const bool LeftAlone=Survivor&&GM&&[&]{for(const auto& Pair:GM->MatchPlayerRecords)
            if(Pair.Value.Role==TEXT("Survivor")&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&Pair.Key.Get()&&Pair.Key.Get()->GetPawn()!=Pawn)return false;return true;}();
        if(Shutter&&Shutter->IsOperableShutter()&&Survivor&&!Survivor->IsGameOver()&&GM&&GM->IsAuthoritativeMatchInProgress()&&GM->IsRegisteredActiveSurvivor(Survivor)&&
            (ProjectBots::CanOperateShutters(B.Policy.Profile)||LeftAlone))
        {
            if(Shutter->IsHeadingDown())
            {
                if(B.ShutterSince<0)B.ShutterSince=Now;
                if(Now>=B.ShutterAt&&Now-B.ShutterSince>=ProjectBots::ShutterOpenDelay(B.Policy.Profile)&&Shutter->ToggleByServer())
                {B.ShutterAt=Now+1.5;B.ShutterSince=-1;UE_LOG(LogTemp,Display,TEXT("[BotShutter] %s opened %s%s (%s)"),*GetNameSafe(Pawn),*GetNameSafe(Shutter),ProjectBots::CanOperateShutters(B.Policy.Profile)?TEXT(""):TEXT(" as the helper left alone"),Shutter->GetLayoutRole()==EProjectShutterLayoutRole::Exit?TEXT("exit row"):TEXT("corridor"));}
            }
            if(FaceTravel){const FRotator Look=HumanLook(B,Pawn->GetActorRotation(),Travel.Rotation(),Delta);Pawn->SetActorRotation(FRotator(0,Look.Yaw,0));}
            return true;
        }
        // Diagnostics: how often the helper stands at a closed shutter while the human is still about (at most every 10 s).
        if(Shutter&&Shutter->IsOperableShutter()&&Shutter->IsHeadingDown()&&!ProjectBots::CanOperateShutters(B.Policy.Profile)&&Now>=B.TellLogAt)
        {B.TellLogAt=Now+10;UE_LOG(LogTemp,Display,TEXT("[BotHelperBlocked] %s waits for the human at %s"),*GetNameSafe(Pawn),*GetNameSafe(Shutter));}
        B.Path.Reset();B.PathAt=Now+.3;return false;
    }
    B.ShutterSince=-1;
    Pawn->AddMovementInput(Travel,Velocity.Length());
    if(FaceTravel){const FRotator Look=HumanLook(B,Pawn->GetActorRotation(),Travel.Rotation(),Delta);Pawn->SetActorRotation(FRotator(0,Look.Yaw,0));}
    return true;
}
bool UProjectMatchBots::ChooseTacticPoint(APawn* Pawn,FProjectMatchBotBrain& B,ProjectBots::Action Tactic,bool Mannequin,float Radius,FVector& Goal,
    const FVector* Origin,const FVector* Preferred,bool WantsSight,uint8 CacheKey)
{
    using namespace ProjectBots;
    auto* World=Mode()->GetWorld();const double Now=World->GetTimeSeconds();
    const uint8 Key=CacheKey!=255?CacheKey:static_cast<uint8>(Tactic);
    // Re-plan at most about once per second, or when the opponent clearly moved.
    if(B.TacticFor==Key&&Now<B.TacticAt&&FVector::DistSquared2D(B.TacticKnown,B.Known)<FMath::Square(200.f))
    {if(B.TacticFound)Goal=B.TacticGoal;return B.TacticFound;}
    B.TacticFor=Key;B.TacticKnown=B.Known;B.TacticFound=false;B.TacticAt=Now+.5;
    auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);if(!Nav)return false;
    const auto& Profile=B.Policy.Profile;
    TacticQuery Q;Q.Tactic=Tactic;Q.Self=V(Pawn->GetActorLocation());Q.Target=V(B.Known);Q.Origin=Mannequin?Q.Target:Q.Self;
    if(Origin){Q.Origin=V(*Origin);if(!B.Target.IsValid())Q.Target=Q.Origin;}
    Q.Radius=Radius;Q.FlankDegrees=Mannequin?85.f:65.f;Q.WantsSight=WantsSight||(!Mannequin&&(Tactic==Action::Cover||Tactic==Action::Observe));
    if(Preferred)Q.Preferred=V(Preferred->GetSafeNormal2D());
    else if(Mannequin&&Profile.AllowsDeception())
        if(const auto* Habits=Shared.FindHabits(1,B.Target.IsValid()?B.Target->GetUniqueID():0,Pawn->GetUniqueID()))
            {Q.Preferred=PredictFlee(Q.Self,Q.Target,B.Policy.Perceived(Habits->Read(Now),Mode()->GetElapsedMatchSeconds()));++SideOf(Mannequin).FleePredict;}
    struct FScored{FVector Point;float Score;};TArray<FScored,TInlineAllocator<12>> Scored;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MatchBotTacticPoint),false,Pawn);if(AActor* Target=B.Target.Get())Query.AddIgnoredActor(Target);
    const FVector Eye=B.Known+FVector(0,0,60);const int32 Samples=Profile.TacticSamples();const float Start=B.Policy.Random()*360.f;
    for(int32 I=0;I<Samples;++I)
    {
        const FVector Raw=U(Q.Origin)+U(RotateYaw({1,0,0},Start+360.f*I/Samples))*Radius*(I%2?.7f:1.f);
        FNavLocation Projected;if(!Nav->ProjectPointToNavigation(Raw,Projected,FVector(150,150,250)))continue;
        if(FMath::Abs(Projected.Location.Z-Pawn->GetActorLocation().Z)>200)continue; // Same storey only.
        TacticCandidate Candidate;Candidate.Point=V(Projected.Location);Candidate.Reachable=true;
        FHitResult Hit;Candidate.Hidden=World->LineTraceSingleByChannel(Hit,Eye,Projected.Location+FVector(0,0,60),ECC_Visibility,Query);
        if(const float Score=ScoreTacticPoint(Q,Candidate,Profile);Score>-.9f)Scored.Add({Projected.Location,Score});
    }
    Scored.Sort([](const FScored& A,const FScored& C){return A.Score>C.Score;});
    // Only the best few pay for a real path: unreachable corners are discarded, not walked into.
    for(int32 I=0;I<FMath::Min(3,Scored.Num());++I)
    {
        auto* Path=UNavigationSystemV1::FindPathToLocationSynchronously(World,Pawn->GetActorLocation(),Scored[I].Point,Pawn);
        if(!Path||!Path->IsValid()||Path->IsPartial())continue;
        B.Path=Path->PathPoints;B.PathIndex=1;B.PathAt=Now+FMath::Max(.4f,Profile.Reaction);
        B.TacticGoal=Goal=Scored[I].Point;B.TacticFound=true;B.TacticAt=Now+FMath::Max(1.f,Profile.Reaction*1.5f);
        return true;
    }
    return false;
}

bool UProjectMatchBots::Hear(APawn* Listener,AActor* Source,float Mistake,FVector& Heard)const
{
    if(!Listener||!IsValid(Source)||Source->IsHidden())return false;
    // C10: the broadcast drowns footsteps for bots as it does for players.
    const float Muffle=Mode()->GetAffixRuntime()?Mode()->GetAffixRuntime()->HearingScale()*Mode()->GetAffixRuntime()->BotHearingScale(Listener,Source):1.f;
    const float Speed=Source->GetVelocity().Size2D(),Open=ProjectBots::HearingRadius(Speed,false)*Muffle;
    if(Open<=0)return false;
    const FVector From=Listener->GetActorLocation(),At=Source->GetActorLocation();const float Distance=FVector::Dist(From,At);
    if(Distance>Open)return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MatchBotHearing),false,Listener);Query.AddIgnoredActor(Source);FHitResult Hit;
    // Walls muffle footsteps: only trace when the occluded radius would make a difference.
    if(Distance>ProjectBots::HearingRadius(Speed,true)*Muffle&&Mode()->GetWorld()->LineTraceSingleByChannel(Hit,From,At,ECC_Visibility,Query))return false;
    // Sound gives a direction, not a position: rougher far away and for flustered players.
    const float Error=(60.f+240.f*Mistake)*(.5f+Distance/Open);
    Heard=At+FVector(FMath::FRandRange(-Error,Error),FMath::FRandRange(-Error,Error),0);
    return true;
}
void UProjectMatchBots::ScanObjectives()
{
    if(ScannedObjectives)return;
    ScannedObjectives=true;auto* GM=Mode();
    // Map-authored exits/transition volumes are objectives, not secret opponent knowledge.
    for(TActorIterator<AActor> It(GM->GetWorld());It;++It)
        if(It->IsA<AProjectProject01LevelTransitionTrigger>()||(It->IsA<ATriggerBox>()&&It->ActorHasTag(GM->EscapeTriggerActorTag)))Objectives.Add(*It);
    FString Names;
    for(const auto& Entry:Objectives)if(const AActor* Objective=Entry.Get())
    {
        const auto* Transition=Cast<AProjectProject01LevelTransitionTrigger>(Objective);
        Names+=FString::Printf(TEXT(" %s(%s)"),*Objective->GetName(),Transition?(Transition->IsAutomaticBotObjective()?TEXT("auto"):TEXT("not-auto")):TEXT("escape"));
    }
    UE_LOG(LogTemp,Display,TEXT("[BotExits] %s: %d exit(s):%s"),*GetNameSafe(GM->GetWorld()),Objectives.Num(),*Names);
}
bool UProjectMatchBots::KnowsExit(FBotPlayState& State,const FProjectMatchBotSpec& Spec,const AActor* Exit,const ProjectBots::Difficulty& Level)
{
    if(!Exit)return false;
    if(!State.ExitsSeeded)
    {
        // A new floor: how much of this building the bot already knows depends on its level.
        ScanObjectives();State.ExitsSeeded=true;
        for(const auto& Entry:Objectives)if(const AActor* Objective=Entry.Get())
            if(ProjectBots::KnowsExitAtStart(Level,HashCombineFast(GetTypeHash(Spec.BotId),GetTypeHash(Objective->GetFName()))))State.KnownExits.Add(Entry);
    }
    return State.KnownExits.Contains(Exit);
}
AActor* UProjectMatchBots::DiscoverExits(FBotPlayState& State,const FProjectMatchBotSpec& Spec,TArrayView<APawn* const> Eyes,const ProjectBots::Difficulty& Level,double Now)
{
    if(Now<State.ExitScanAt)return nullptr;
    State.ExitScanAt=Now+.5;ScanObjectives();AActor* Found=nullptr;
    for(const auto& Entry:Objectives)if(AActor* Objective=Entry.Get())
    {
        if(KnowsExit(State,Spec,Objective,Level))continue;
        // Exits are noticed with peripheral vision too: distance and a clear line, no view cone.
        bool Seen=false;
        for(APawn* Eye:Eyes)if(Eye&&Eye->GetController()&&FVector::DistSquared(Eye->GetActorLocation(),Objective->GetActorLocation())<FMath::Square(1800.f)&&
            Eye->GetController()->LineOfSightTo(Objective)){Seen=true;break;}
        // The 1F exit sits behind its always-shut shutter row: seeing that row (red exit lights over it) is seeing the way
        // out, as it is for a player.
        if(!Seen)for(TActorIterator<AFireShutterActor> It(Mode()->GetWorld());It&&!Seen;++It)
            if(It->GetLayoutRole()==EProjectShutterLayoutRole::Exit&&!It->IsHidden()&&FVector::DistSquared2D(It->GetActorLocation(),Objective->GetActorLocation())<FMath::Square(1500.f))
                for(APawn* Eye:Eyes)if(Eye&&FVector::DistSquared(Eye->GetActorLocation(),It->GetActorLocation())<FMath::Square(1800.f))
                {
                    FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(BotExitRow),false,Eye);
                    if(!Eye->GetWorld()->LineTraceSingleByChannel(Hit,Eye->GetPawnViewLocation(),It->GetActorLocation()+FVector(0,0,150),ECC_Visibility,Query)||Hit.GetActor()==*It){Seen=true;break;}
                }
        if(Seen&&FMath::FRand()<ProjectBots::ExitNoticeChance(Level)){State.KnownExits.Add(Entry);if(!Found)Found=Objective;}
    }
    return Found;
}
AActor* UProjectMatchBots::NearestKnownExit(FBotPlayState& State,const FProjectMatchBotSpec& Spec,const FVector& From,const ProjectBots::Difficulty& Level)
{
    ScanObjectives();AActor* Exit=nullptr;float Best=MAX_flt;
    for(const auto& Entry:Objectives)if(AActor* Objective=Entry.Get())if(KnowsExit(State,Spec,Objective,Level))
    {const float D=FVector::Dist2D(Objective->GetActorLocation(),From);if(D<Best){Best=D;Exit=Objective;}}
    return Exit;
}
bool UProjectMatchBots::ChooseExploreGoal(APawn* Pawn,FBotPlayState& State,double Now,FVector& Goal)
{
    const FVector Here=Pawn->GetActorLocation();
    if(State.Visited.IsEmpty()||FVector::DistSquared2D(State.Visited.Last(),Here)>FMath::Square(600.f))
    {State.Visited.Add(Here);if(State.Visited.Num()>8)State.Visited.RemoveAt(0);}
    if(Now<State.ExploreUntil&&FVector::DistSquared2D(Here,State.ExploreGoal)>FMath::Square(200.f)){Goal=State.ExploreGoal;return true;}
    auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn->GetWorld());if(!Nav)return false;
    // Wander like someone looking for the way out: somewhere a fair distance off, not where they have been.
    FVector Best=FVector::ZeroVector;float BestScore=-1;
    // Never wander across the stairs to another floor (1F <-> rescue basement): people take those on purpose, not on
    // the way somewhere (2026-11-28: bots below kept stepping onto the stairs up and pulling their partner along).
    ScanObjectives();TArray<FBox,TInlineAllocator<2>> Trips;
    for(const auto& Entry:Objectives)if(const auto* T=Cast<AProjectProject01LevelTransitionTrigger>(Entry.Get());T&&T->IsSideTrip())Trips.Add(T->GetComponentsBoundingBox(true).ExpandBy(120.f));
    auto CrossesTrip=[&](const FVector& To)
    {
        if(Trips.IsEmpty())return false;
        for(const FBox& Box:Trips)if(Box.IsInside(To))return true;
        const auto* Path=UNavigationSystemV1::FindPathToLocationSynchronously(Pawn->GetWorld(),Here,To,Pawn);
        if(!Path||!Path->IsValid())return false;
        for(int32 I=1;I<Path->PathPoints.Num();++I)for(const FBox& Box:Trips)
            if(FMath::LineBoxIntersection(Box,Path->PathPoints[I-1],Path->PathPoints[I],Path->PathPoints[I]-Path->PathPoints[I-1]))return true;
        return false;
    };
    for(int32 Try=0;Try<6;++Try)
    {
        FNavLocation Point;if(!Nav->GetRandomReachablePointInRadius(Here,3200.f,Point))continue;
        const float Far=FVector::Dist2D(Point.Location,Here);if(Far<1200.f)continue;
        if(CrossesTrip(Point.Location))continue;
        if(Mode()->HasPlaygroundFire()){bool Burning=false;for(TActorIterator<AProjectPlaygroundFire> It(Pawn->GetWorld());It&&!Burning;++It)Burning=It->Contains(Point.Location);if(Burning)continue;} // Not into the fire.
        float Nearest=MAX_flt;for(const FVector& Seen:State.Visited)Nearest=FMath::Min(Nearest,FVector::Dist2D(Seen,Point.Location));
        const float Score=FMath::Min(Nearest,2000.f)+.2f*Far;
        if(Score>BestScore){BestScore=Score;Best=Point.Location;}
    }
    if(BestScore<0)return false;
    State.ExploreGoal=Best;State.ExploreUntil=Now+20;Goal=Best;return true;
}
void UProjectMatchBots::QueuePing(FBotPlayState& State,const ProjectBots::Difficulty& Level,const ProjectBots::Persona& Who,uint8 Kind,const FVector& At,double Now,float U)
{
    // One call-out at a time, a few seconds apart; sometimes the bot simply does not think of it.
    if(Now<State.PingReadyAt||State.PingDueAt>=0||FMath::FRand()>ProjectBots::PingHabit(Level,Who))return;
    // M11 glass eye (survivors are told at the floor start): a careful player pings less, the mannequin sees them.
    if(const auto* GM=Mode();GM&&GM->GetAffixRuntime()&&GM->GetAffixRuntime()->MannequinSeesPings()&&FMath::FRand()<ProjectBots::AffixCareChance(Level))return;
    const float Error=ProjectBots::PingError(Level);
    State.PingKind=Kind;State.PingPoint=At+FVector(FMath::FRandRange(-Error,Error),FMath::FRandRange(-Error,Error),0);
    State.PingDueAt=Now+ProjectBots::PingDelay(Level,U);
}
void UProjectMatchBots::FlushPing(AMultiplayTestPlayerController* PC,FBotPlayState& State,double Now)
{
    if(State.PingDueAt<0||Now<State.PingDueAt)return;
    State.PingDueAt=-1;State.PingReadyAt=Now+8+4*FMath::FRand();
    if(auto* GM=Mode())GM->TryBroadcastSurvivorPing(PC,static_cast<EProjectProject01PingType>(State.PingKind),State.PingPoint);
}
float UProjectMatchBots::ConditionOf(const FProjectMatchBotSpec& Spec)const
{
    const auto* GM=Mode();
    return ProjectBots::MatchCondition(HashCombineFast(GetTypeHash(Spec.BotId),GetTypeHash(MatchId)),GM?GM->GetElapsedMatchSeconds():0.);
}
void UProjectMatchBots::HearRescueAlarm(const FVector& Location)
{
    auto* GM=Mode();if(!GM)return;const double Now=GM->GetWorld()->GetTimeSeconds();
    for(const auto& Spec:Specs)if(Spec.Role==TEXT("Mannequin"))
        if(auto* PC=Controllers.FindRef(Spec.BotId).Get())if(auto* Body=PC->GetViewedMannequin())if(auto* B=Brains.Find(Body);B&&B->Initialized)
        {
            // Tell: the body turns and heads for the cell; weak spot: the rest of the floor goes unwatched meanwhile.
            const bool Goes=FMath::FRand()<ProjectBots::RescueAlarmChance(B->Policy.Profile);
            if(Goes){B->LostCheck=Location;B->LostCheckUntil=Now+10.0;}
            UE_LOG(LogTemp,Display,TEXT("[BotRescue] Mannequin=%s alarm goes=%d"),*Spec.BotId.Left(8),Goes?1:0);
        }
}
void UProjectMatchBots::GiveRogueInfo(AMultiplayTestPlayerController* PC,const FVector& At)
{
    auto* GM=Mode();if(!GM||!PC||!PC->IsServerControlledBot())return;
    const double Now=GM->GetWorld()->GetTimeSeconds();
    if(auto* Body=PC->GetViewedMannequin())
    {
        // Mannequin side (M02, M15, S06's lit exit): the body goes to look there, as a person would after the light.
        if(auto* B=Brains.Find(Body);B&&B->Initialized){B->LostCheck=At;B->LostCheckUntil=Now+6.0;UE_LOG(LogTemp,Display,TEXT("[BotRogue] Mannequin info at %s"),*At.ToCompactString());}
        return;
    }
    APawn* Pawn=PC->GetPawn();auto* B=Pawn?Brains.Find(Pawn):nullptr;if(!B||!B->Initialized)return;
    // Survivor side (S04 shared target, S05 mirror): the body at that spot counts as just seen.
    AMannequinAICharacter* Near=nullptr;float NearDist=250.f;
    for(TActorIterator<AMannequinAICharacter> It(GM->GetWorld());It;++It)if(!It->IsHidden())
        if(const float D=FVector::Dist2D(It->GetActorLocation(),At);D<NearDist){NearDist=D;Near=*It;}
    if(Near)
    {
        auto* Slot=B->Threats.FindByPredicate([&](const FProjectMatchBotBrain::FSeenThreat& T){return T.Actor.Get()==Near;});
        if(!Slot){Slot=&B->Threats.AddDefaulted_GetRef();Slot->Actor=Near;}
        Slot->Position=Near->GetActorLocation();Slot->At=Now;
        UE_LOG(LogTemp,Display,TEXT("[BotRogue] Survivor info body"));
        return;
    }
    // S06 store map: the exit it points at becomes known.
    ScanObjectives();
    for(auto& Pair:Specs)if(Controllers.FindRef(Pair.BotId).Get()==PC)
        for(const auto& Entry:Objectives)if(Entry.IsValid()&&FVector::Dist2D(Entry->GetActorLocation(),At)<500.f)
        {Plays.FindOrAdd(Pair.BotId).KnownExits.Add(Entry);UE_LOG(LogTemp,Display,TEXT("[BotRogue] Survivor info exit"));return;}
}
void UProjectMatchBots::StepAwayFromHide(AMultiplayTestPlayerController* PC)
{
    auto* GM=Mode();APawn* Pawn=PC?PC->GetPawn():nullptr;auto* B=Pawn?Brains.Find(Pawn):nullptr;if(!GM||!B||!B->Initialized)return;
    // Out of the 4 m circle (Docs/CustomGamePlayground.md 4.4). Tell: it leaves its spot; weak spot: the move is heard.
    FNavLocation Step;auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(GM->GetWorld());const FVector Here=Pawn->GetActorLocation();
    for(int32 Try=0;Nav&&Try<6;++Try)if(Nav->GetRandomReachablePointInRadius(Here,800.f,Step)&&FVector::Dist2D(Step.Location,Here)>500.f)
    {
        B->DustStepTo=Step.Location;B->DustStepUntil=GM->GetWorld()->GetTimeSeconds()+4.;
        UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor hide warning: steps out"));return;
    }
}
void UProjectMatchBots::LearnBrokenWay(AMultiplayTestPlayerController* PC,AActor* Way)
{
    auto* GM=Mode();if(!GM||!PC||!Way)return;
    for(const auto& Spec:Specs)if(Controllers.FindRef(Spec.BotId).Get()==PC)
    {
        auto& Mine=Plays.FindOrAdd(Spec.BotId);
        if(const double* Until=Mine.UnreachableUntil.Find(Way);Until&&*Until>GM->GetWorld()->GetTimeSeconds()+500.)return;
        Mine.UnreachableUntil.Add(Way,GM->GetWorld()->GetTimeSeconds()+600.);Mine.Objective.Reset();
        UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor=%s broken way %s given up"),*Spec.BotId.Left(8),*GetNameSafe(Way));
        // Tells its bot partner, as players say "this one is broken" (voice or a ping): the partner skips it too.
        for(const auto& Other:Specs)if(Other.Role==TEXT("Survivor")&&Other.BotId!=Spec.BotId&&Controllers.FindRef(Other.BotId).IsValid())
        {Plays.FindOrAdd(Other.BotId).UnreachableUntil.Add(Way,GM->GetWorld()->GetTimeSeconds()+600.);UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor=%s told broken way"),*Other.BotId.Left(8));}
        return;
    }
}
int32 UProjectMatchBots::LevelOf(const FString& UserId)const
{
    for(const auto& Spec:Specs)if(UserId==Spec.BotId||UserId==TEXT("Bot:")+Spec.BotId)return Spec.Difficulty;
    return 3;
}
bool UProjectMatchBots::StandsInForPerson(const AMultiplayTestPlayerController* PC)const
{
    using namespace ProjectBots;
    if(!PC||!ReferenceStandIns()||ParkOverride()>=0)return false; // Ladder M/P cells: the survivors stand in for people.
    for(const auto& Spec:Specs)if(Spec.Role==TEXT("Survivor")&&Controllers.FindRef(Spec.BotId).Get()==PC)
        return !(HumanTeamOverride()&&Spec.DisplayName==TEXT("SimHelper"));
    return false;
}
void UProjectMatchBots::HearPing(AMultiplayTestPlayerController* Sender,uint8 Type,const FVector& Location)
{
    auto* GM=Mode();if(!GM||!Sender)return;
    // C07: a mannequin bot sees the marker as a human mannequin would, and goes to check it (some markers are bait).
    if(GM->GetMatchAffixes().Has(TEXT("C07"))||(GM->GetAffixRuntime()&&GM->GetAffixRuntime()->MannequinSeesPings()))for(const auto& Spec:Specs)if(Spec.Role==TEXT("Mannequin"))
        if(auto* PC=Controllers.FindRef(Spec.BotId).Get())if(auto* Body=PC->GetViewedMannequin())if(auto* B=Brains.Find(Body);B&&B->Initialized&&FMath::FRand()<.6f)
        {B->LostCheck=Location;B->LostCheckUntil=GM->GetWorld()->GetTimeSeconds()+6.0;}
    ScanObjectives();
    const double Now=GM->GetWorld()->GetTimeSeconds();const APawn* From=Sender->GetPawn();
    for(const auto& Spec:Specs)if(Spec.Role==TEXT("Survivor"))
    {
        auto* PC=Controllers.FindRef(Spec.BotId).Get();if(!PC||PC==Sender)continue;
        APawn* Pawn=PC->GetPawn();auto* B=Pawn?Brains.Find(Pawn):nullptr;if(!B||!B->Initialized)continue;
        auto& State=Plays.FindOrAdd(Spec.BotId);const auto& Level=B->Policy.Profile;
        if(FMath::FRand()>ProjectBots::PingResponse(Level))continue; // Missed it.
        // Turn to look at the marker after a human beat.
        B->GlanceDirection=(Location-Pawn->GetActorLocation()).GetSafeNormal2D();
        B->GlanceUntil=Now+Level.Reaction+.8+.6*FMath::FRand();
        // A marker on an exit teaches it; a danger marker near a mannequin is a teammate's sighting.
        for(const auto& Entry:Objectives)if(const AActor* Objective=Entry.Get())
            if(FVector::DistSquared2D(Objective->GetActorLocation(),Location)<FMath::Square(600.f)){KnowsExit(State,Spec,Objective,Level);State.KnownExits.Add(Entry);}
        if(Type==static_cast<uint8>(EProjectProject01PingType::Danger))
            for(TActorIterator<AMannequinAICharacter> It(GM->GetWorld());It;++It)if(FVector::DistSquared2D(It->GetActorLocation(),Location)<FMath::Square(500.f))
            {
                auto* Slot=B->Threats.FindByPredicate([&](const FProjectMatchBotBrain::FSeenThreat& T){return T.Actor.Get()==*It;});
                if(!Slot&&B->Threats.Num()<6)Slot=&B->Threats.AddDefaulted_GetRef();
                if(Slot){Slot->Actor=*It;Slot->Position=Location;Slot->At=Now;}
                break;
            }
        if(Type==static_cast<uint8>(EProjectProject01PingType::Help)&&From){State.HelpPoint=From->GetActorLocation();State.HelpUntil=Now+8;}
    }
}
FVector UProjectMatchBots::InsideGoal(const AActor* Objective)
{
    if(!Objective)return FVector::ZeroVector;
    if(const FVector* Cached=InsideGoals.Find(Objective))return *Cached;
    const FBox Box=Objective->GetComponentsBoundingBox(true);FVector Result=Objective->GetActorLocation();
    if(Box.IsValid)if(auto* Nav=Mode()?FNavigationSystem::GetCurrent<UNavigationSystemV1>(Mode()->GetWorld()):nullptr)
    {
        // Centre first, then a 3x3 grid; keep the first walkable point that really is inside the box.
        const FVector Center=Box.GetCenter(),Extent=Box.GetExtent();bool Found=false;
        for(int32 I=0;I<10&&!Found;++I)
        {
            const FVector Try=I==0?Center:Center+FVector(Extent.X*.6f*((I-1)%3-1),Extent.Y*.6f*((I-1)/3-1),0);
            FNavLocation Point;
            if(Nav->ProjectPointToNavigation(FVector(Try.X,Try.Y,Box.Min.Z+60.f),Point,FVector(60,60,Extent.Z+300.f))&&
                FMath::Abs(Point.Location.X-Center.X)<Extent.X-20.f&&FMath::Abs(Point.Location.Y-Center.Y)<Extent.Y-20.f)
            {Result=Point.Location;Found=true;}
        }
        if(!Found)Result=FVector(Center.X,Center.Y,Box.Min.Z+60.f);
    }
    InsideGoals.Add(Objective,Result);
    return Result;
}
AActor* UProjectMatchBots::ChooseObjective(APawn* Pawn,const FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,bool Varied,const AActor* Avoid,FVector& Goal,FVector& Look)
{
    ScanObjectives();
    const double Now=Mode()->GetWorld()->GetTimeSeconds();
    // Danger is the last real sighting of the mannequin, kept a little longer for route planning.
    const bool Danger=B.Target.IsValid()&&Now-B.SeenAt<15.;
    AActor* Best=nullptr;float BestScore=MAX_flt;auto& Knowledge=Plays.FindOrAdd(Spec.BotId);
    // The rescue basement: the only way on is the stairs it came down (known: it just walked them), and only once its
    // stay is over (TickSurvivor). The test arena's exit lies past those stairs, so it cannot be reached from below.
    const bool Basement=Cast<AProjectMultiplayerRescueGameMode>(Mode())!=nullptr;
    for(const auto& Entry:Objectives)if(auto* Objective=Entry.Get())
    {
        const auto* Transition=Cast<AProjectProject01LevelTransitionTrigger>(Objective);
        const bool WayUp=Basement&&Transition&&Transition->IsSideTrip();
        if(!WayUp&&!KnowsExit(Knowledge,Spec,Objective,B.Policy.Profile))continue; // Only exits it has found.
        if(const double* Until=Knowledge.UnreachableUntil.Find(Objective);Until&&Now<*Until)continue; // No way there just now.
        auto* Elevator=Cast<AProjectProject01Elevator>(Objective);FVector Candidate=Objective->GetActorLocation(),Facing=Candidate;
        if(Basement&&!Transition&&!Elevator)continue;
        if(Elevator){if(!Elevator->GetBotObjective(Pawn,Candidate,Facing))continue;}
        else if(Transition&&!Transition->IsAutomaticBotObjective()&&!(WayUp&&B.TripReady))continue;
        // Volumes trigger on overlap: aim at a walkable point inside the box, not the centre snapped to the floor.
        if(!Elevator)Candidate=Facing=InsideGoal(Objective);
        float Score=FVector::Dist(Pawn->GetActorLocation(),Candidate);
        if(Varied)
        {
            // Experienced players weigh danger and spread out instead of all running to the nearest exit.
            if(Danger&&FVector::Dist2D(Candidate,B.Known)<900.f)Score+=1500.f;
            if(Objective==Avoid)Score+=600.f;
            Score+=static_cast<float>((GetTypeHash(Spec.BotId)^Objective->GetUniqueID())%1000u)*.3f; // Personal route taste.
        }
        if(Score<BestScore){BestScore=Score;Best=Objective;Goal=Candidate;Look=Facing;}
    }
    return Best;
}
int32 UProjectMatchBots::TeamPlays(const FString& Role,const FString& Except)const
{
    int32 Count=0;
    for(const auto& Spec:Specs)if(Spec.Role==Role&&Spec.BotId!=Except)if(const auto* State=Plays.Find(Spec.BotId))Count+=State->Director.ActiveCount();
    return Count;
}
void UProjectMatchBots::TrackRelief(double Now)
{
    auto* GM=Mode();
    for(const auto& Pair:GM->MatchPlayerRecords)
    {
        const auto& Record=Pair.Value;auto& Watch=RecordWatch.FindOrAdd(Record.UserId);
        const auto State=static_cast<uint8>(Record.SurvivorState);
        const int32 Deaths=Record.SurvivorPawn.IsValid()?Record.SurvivorPawn->GetRemainingDeathCount():Watch.Deaths;
        constexpr auto Active=static_cast<uint8>(EMultiplayTestSurvivorState::Active);
        if(!Record.bServerBot&&Record.Role==TEXT("Survivor"))
        {
            // A human survivor losing lives or getting eliminated is a setback against the mannequin bot.
            if(Watch.Deaths>=0&&Deaths<Watch.Deaths)MannequinRelief.Add(Now,1.f);
            if(Watch.State==Active&&Record.SurvivorState==EMultiplayTestSurvivorState::Eliminated)MannequinRelief.Add(Now,1.5f);
        }
        if(Record.bServerBot&&Record.Role==TEXT("Survivor")&&Watch.State==Active&&
            (Record.SurvivorState==EMultiplayTestSurvivorState::Escaped||Record.SurvivorState==EMultiplayTestSurvivorState::TransitionWaiting))
            SurvivorRelief.Add(Now,1.2f); // A bot survivor got away from the human mannequin.
        if(!Record.bServerBot&&Record.Role==TEXT("Mannequin"))
        {
            // A human mannequin with no catch for four minutes is also struggling.
            if(Record.CaptureCount!=Watch.Captures||Watch.CapturedAt<=0){Watch.Captures=Record.CaptureCount;Watch.CapturedAt=Now;}
            else if(Now-Watch.CapturedAt>240.){SurvivorRelief.Add(Now,.8f);Watch.CapturedAt=Now;}
        }
        Watch.Deaths=Deaths;Watch.State=State;
    }
}

void UProjectMatchBots::TickSurvivor(AMultiplayTestPlayerController* PC,const FProjectMatchBotSpec& Spec,float Delta)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_BotSurvivorTick); // 12-24 complexity tool
    using namespace ProjectBots;
    auto* Pawn=Cast<AProjectMatchBotCharacter>(PC->GetPawn());if(!Pawn)return;
    LogSurvivorCaught(PC,Spec,Pawn);
    if(Pawn->IsGameOver()||PC->GetSurvivorState()!=EMultiplayTestSurvivorState::Active)return;
    if(Pawn->IsAwaitingMultiplayerRescue()){Pawn->SetBotSprint(false);return;} // Held in the rescue cell: wait for the partner.
    auto* GM=Mode();auto* World=GM->GetWorld();const double Now=World->GetTimeSeconds();auto& B=Brains.FindOrAdd(Pawn);
    InitializeBrain(B,Spec,0);
    // Ablation 6, survivor side (-BotSimAblate=Walker, 2026-12-19): a stand-in survivor, once called "existing A*" (12-24: not an engine AI). The engine has no survivor AI,
    // so this stands in: it knows every exit, walks the NavMesh (A*) path to the one ChooseObjective picks and opens a closed
    // shutter in the way (Move does that). Nothing else - no watching, freezing, dodging, hiding or team play.
    if(Ablated(Ablate::Walker))
    {
        ScanObjectives();auto& WalkKnown=Plays.FindOrAdd(Spec.BotId);for(const auto& WalkEntry:Objectives)WalkKnown.KnownExits.Add(WalkEntry);
        FVector WalkGoal,WalkLook;Pawn->SetBotSprint(false);
        if(ChooseObjective(Pawn,B,Spec,false,nullptr,WalkGoal,WalkLook))Move(Pawn,B,WalkGoal,Delta,true);
        return;
    }
    // Diagnostics (grep "[BotFloor]"): lives and match time as this survivor starts a floor.
    if(!B.FloorLogged){B.FloorLogged=true;UE_LOG(LogTemp,Display,TEXT("[BotFloor] Survivor=%s World=%s Lives=%d At=%.0f"),*Spec.BotId.Left(8),*GetNameSafe(World),Pawn->GetRemainingDeathCount(),GM->GetElapsedMatchSeconds());}
    // Today's form: a small swing inside the level's band (never reaching a neighbouring level).
    // Own value table beside a human (helper) and in a bot-only team; same test as HumanTeam below.
    bool HelperTeam=HumanTeamOverride()&&SoloDiagnostic()!=1&&Spec.DisplayName==TEXT("SimHelper");
    for(const auto& Pair:GM->MatchPlayerRecords)HelperTeam|=Pair.Key.Get()!=PC&&Pair.Value.Role==TEXT("Survivor")&&!Pair.Value.bServerBot;
    if(Now>=B.ConditionAt){B.ConditionAt=Now+5;B.Policy.Profile=Difficulty::For(Spec.Difficulty,ConditionOf(Spec),HelperTeam?BotTeam::SurvivorHelper:ReferenceStandIns()&&ParkOverride()<0?(HumanTeamOverride()?BotTeam::ReferenceSurvivorSolo:BotTeam::ReferenceSurvivor):BotTeam::Survivor);}
    const auto Level=B.Policy.Profile;const float ReliefNow=SurvivorRelief.Value(Now,Level);B.Policy.Relief=ReliefNow;
    Pawn->SetBotSpeedScale(SurvivorSpeedScale(Level)); // S-cell speed knob (no-op when unchanged; 1 for every other team).
    auto& Mine=Plays.FindOrAdd(Spec.BotId);LoadExperience(Mine,Spec,Level);auto& Dir=Mine.Director;Dir.Update(Level,Now,ReliefNow);
    // Play style decides how readily this bot reaches for each play; the Director still enforces level, tells and cooldowns.
    const uint8 StyleId=static_cast<uint8>(StyleFor(Persona::From(GetTypeHash(Spec.BotId)*2654435761u+1u),Spec.Role==TEXT("Mannequin")));
    // Self-made combos add eagerness for the learned follow-up right after its opener.
    // In the endgame the last survivor reaches for the running plays and hides less.
    float Urgency=0;
    // The endgame push and the team's match plan scale the style's own preference (multiplied, not added),
    // so a disliked play stays disliked. The plan strength is set once the team is known.
    const MatchScript Script=ScriptOf();float PlanStrength=0;
    auto Want=[&](Play Kind){return FMath::FRand()<PlayAffinity(StyleId,Kind)*(1.f+(Kind==Play::RunForIt||Kind==Play::ZigZag?.5f*Urgency:Kind==Play::HideStill?-.5f*Urgency:0.f))*
        PlanAffinity(Script,false,Kind,PlanStrength)+Mine.Combos.FollowUp(Kind,Now,Level);};
    APlayerCharacter* Buddy=nullptr;AMultiplayTestPlayerController* BuddyPC=nullptr;bool HumanAlly=false,BotBuddy=false;FString BuddyBotId;
    for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Key.Get()!=PC&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&Pair.Value.SurvivorPawn.IsValid()&&
        !Pair.Value.SurvivorPawn->IsAwaitingMultiplayerRescue()) // A partner held in the rescue cell plays no part until freed.
    {
        Buddy=Pair.Value.SurvivorPawn.Get();BuddyPC=Pair.Key.Get();HumanAlly=!Pair.Value.bServerBot;BotBuddy=Pair.Value.bServerBot;
        if(BotBuddy&&Pair.Value.UserId.StartsWith(TEXT("Bot:")))BuddyBotId=Pair.Value.UserId.RightChop(4);
        break;
    }
    // A human on this team at any point of the match (still playing, caught, escaped or gone) keeps the bot a helper
    // for the whole match: it does not switch to bot-team tactics once the human is out.
    // Sim stand-in for one human + bot partner: only the partner (tagged by the simulation) is a helper; the other bot
    // plays the human. The helper treats that bot as its human partner in full (follows it, pings exits to it, reads
    // nothing from its memory), as it would beside a real player.
    if(HumanTeamOverride()&&SoloDiagnostic()!=1&&Spec.DisplayName==TEXT("SimHelper")&&Buddy){HumanAlly=true;BotBuddy=false;BuddyBotId.Reset();}
    bool HumanTeam=HumanAlly||(HumanTeamOverride()&&SoloDiagnostic()!=1&&Spec.DisplayName==TEXT("SimHelper"));
    for(const auto& Pair:GM->MatchPlayerRecords)HumanTeam|=Pair.Key.Get()!=PC&&Pair.Value.Role==TEXT("Survivor")&&!Pair.Value.bServerBot;
    // Level-scaled team tactics and psychological plays only when no human is on this team.
    // Beside a human, bots stay helpers (see Policy: no deception, short cover).
    const bool TeamPlay=!HumanTeam&&GM->GetPlaygroundEscapeMode()!=int32(ProjectPlaygroundRules::EEscapeMode::FirstOutWins); // A race: no team plays.
    UpdateSurvivorPlan(Script,Level,B,TeamPlay,PlanStrength);
    UpdateSurvivorEndgameUrgency(GM,Level,B,Urgency);
    // Countdowns (user, 2026-11-28): heeded from the warning on. Shift (no running for 10 s): keep 3 m more from bodies;
    // rush (bodies 12% faster): 1.5 m more, and running is cheap, so it does not stop early to save stamina; quake
    // (everyone slowed 1.5 s): 2 m more; closing stages (bodies faster each stage): hurry to an exit.
    // Tell: it backs off or heads out right as the notice shows; weak spot: the exit waits, or the route is predictable.
    bool Forecast[4];
    ReadForecasts(GM->GetAffixRuntime(),Mine.ForecastWas,Mine.ForecastHeed,ProjectBots::AffixCareChance(Level),[&]{return B.Policy.Random();},TEXT("Survivor"),Spec.BotId,Forecast);
    const float ForecastPad=(Forecast[0]&&Mine.ForecastHeed[0]?300.f:0.f)+(Forecast[1]&&Mine.ForecastHeed[1]?150.f:0.f)+(Forecast[2]&&Mine.ForecastHeed[2]?200.f:0.f);
    const bool CheapRun=Mine.ForecastHeed[1]&&GM->GetAffixRuntime()&&GM->GetAffixRuntime()->IsRushActive();
    if(Forecast[3]&&Mine.ForecastHeed[3]&&GM->GetAffixRuntime()->GetClosingStage()>0)
    {Urgency=FMath::Max(Urgency,.15f*GM->GetAffixRuntime()->GetClosingStage());B.Policy.Urgency=Urgency;}
    const bool Rush=Urgency>0;
    // Deeper floors: firmer judgement and a little boldness all the time (the endgame rush stays separate).
    const float Resolve=FloorResolve(Level,FloorDepth);B.Policy.Resolve=Resolve;
    // Near a known exit: the last stretch is run with commitment, and with tunnel vision (fewer looks back,
    // less care with the route) that a mannequin waiting by the exit can punish.
    float ExitPull=0;
    if(const AActor* Exit=Mine.Objective.Get();Exit&&KnowsExit(Mine,Spec,Exit,Level))
        ExitPull=FMath::Min(1.f,ExitProximityBoldness(Level,FVector::Dist2D(Exit->GetActorLocation(),Pawn->GetActorLocation()))*BoldnessScale(B.Policy.Character));
    LoneApproach Way=ChooseSurvivorLoneWay(Pawn,B,Mine,Spec,Level,Now,Rush);
    // Careful characters (sneaks) still hurry at the end, but at a walk unless something is after them.
    // A decoy run is loud on purpose; lurking and detouring are done quietly.
    const bool RushRun=Rush&&(Way==LoneApproach::Decoy||(Way==LoneApproach::Dash&&(BoldnessScale(B.Policy.Character)>=.85f||B.Visible)));
    const bool Lurking=Rush&&Way==LoneApproach::Lurk&&FVector::DistSquared2D(Pawn->GetActorLocation(),Mine.LonePoint)<FMath::Square(150.f);
    B.Policy.Urgency=FMath::Max3(Urgency,.3f*Resolve,.6f*ExitPull);
    // The emergency elevator only comes up when called, so a bot uses it only if it has found it like any exit.
    SenseSurvivorThreats(Pawn,B,Spec,GM,World,BuddyPC,HumanTeam,Now);
    TrackSurvivorComboFeedback(Pawn,B,Mine,GM,Level,Now);
    UpdateSurvivorExitKnowledge(Pawn,B,Mine,Spec,Level,Now,HumanAlly,BotBuddy,BuddyBotId);
    FlushPing(PC,Mine,Now);
    const float Mistake=MistakeScale(Level);
    HearSurvivorFootsteps(Pawn,B,Mine,Dir,World,Level,Now,ReliefNow,Mistake,Want);
    auto C=Context(B,false,Pawn->GetUniqueID());C.HasAlly=Buddy!=nullptr;C.HumanAlly=HumanTeam;C.Stamina=Pawn->GetCurrentStamina()/FMath::Max(1.f,Pawn->GetMaxStamina());
    // Multiplayer has zero EXTRA death counts: zero means alive until caught, not critically hurt.
    C.Health=Pawn->IsGameOver()?0.f:1.f;
    if(C.Visible||C.Remembered)C.Range=FMath::Clamp(FVector::Dist2D(Pawn->GetActorLocation(),B.Known)/2400.f,0.f,1.f);
    if(Buddy){C.AllyDistance=FMath::Clamp(FVector::Dist2D(Pawn->GetActorLocation(),Buddy->GetActorLocation())/1200.f,0.f,1.f);C.AllyThreat=Buddy->GetRemainingDeathCount()<Pawn->GetRemainingDeathCount()?.8f:.3f;}
    // Bait runner partner: while the other bot draws the mannequin off, this one just runs the exit.
    const bool Runner=TeamPlay&&Now<BaitUntil&&!BaitBotId.IsEmpty()&&BaitBotId==BuddyBotId;
    uint16 Allowed=static_cast<uint16>(0x3ff&~(1<<static_cast<int>(Action::Pressure)));
    if(Runner)Allowed=static_cast<uint16>((1<<static_cast<int>(Action::Search))|(1<<static_cast<int>(Action::Recover)));
    const auto Tactic=B.Policy.Tick(C,Now,Allowed).Tactic;NoteTactic(false,Pawn->GetUniqueID(),static_cast<uint8>(Tactic));
    UE_VLOG(Pawn, LogProjectBotDecision, Log, TEXT("Survivor tactic=%d visible=%d remembered=%d level=%d"),
        static_cast<int32>(Tactic), C.Visible, C.Remembered, B.Policy.Profile.Level);
    UE_CVLOG_LOCATION(C.Visible||C.Remembered, Pawn, LogProjectBotDecision, Log, B.Known, 20.f, FColor::Yellow, TEXT("Observed or remembered opponent"));
    const bool Knows=C.Visible||C.Remembered;
    const auto& Quirks=B.Policy.Character;const float Skill=Level.Skill;
    UpdateSurvivorFear(Pawn,B,Mine,GM,Level,Quirks,C,HumanAlly,Now);
    const float Panic=Mine.Mood.Panic(Level,Quirks);
    if(Panic>.35f)B.Shaken=true;
    // "Phew": once the scare fades with nothing in sight, a short stop to catch breath and a look back.
    if(B.Shaken&&Mine.Mood.Fear<.15f&&!Knows)
    {
        B.Shaken=false;B.BreatheUntil=Now+.4f+.5f*B.Policy.Random();
        B.GlanceDirection=(B.Known-Pawn->GetActorLocation()).GetSafeNormal2D();B.GlanceUntil=B.BreatheUntil+.3f;
    }
    // Lost sight: look back once at where the threat vanished, like a person double-checking.
    if(B.HadKnowledge&&!Knows){B.GlanceDirection=(B.Known-Pawn->GetActorLocation()).GetSafeNormal2D();B.GlanceUntil=Now+.6f+.6f*Quirks.Curiosity;}
    NoteKnowledge(false,Pawn->GetUniqueID(),B.HadKnowledge,Knows,Now);B.HadKnowledge=Knows;
    // Nervous shoulder checks while nothing is known. Beginners check more often than experts, but experts still
    // check every few seconds: with ten bodies on the map a long gap lets one walk up from behind.
    // A scared person checks over the shoulder far more often.
    // Near the exit the eyes stay ahead: fewer shoulder checks (tunnel vision).
    auto ScheduleGlance=[&](){B.NextGlanceAt=Now+(1.8f+1.f*Skill)*(1.4f-.8f*Quirks.Curiosity)*(.7f+.6f*B.Policy.Random())*(1.f-.6f*Panic)*(1.f+ExitPull);};
    if(B.NextGlanceAt<=0)ScheduleGlance();
    else if(!Knows&&Now>=B.NextGlanceAt&&Now>=B.GlanceUntil)
    {
        const float Turn=(100.f+70.f*B.Policy.Random())*(B.Policy.Random()<.5f+.25f*Quirks.Handedness?1.f:-1.f);
        B.GlanceDirection=Pawn->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(Turn,FVector::UpVector);
        B.GlanceUntil=Now+.35f+.4f*B.Policy.Random();ScheduleGlance();
    }
    RunSurvivorTeamPlays(Pawn,B,Mine,Dir,Spec,Level,Now,ReliefNow,Skill,Knows,TeamPlay,BotBuddy,Buddy,Runner,Want);

    // Survivor craft (see WatchDiscipline): keep a mannequin in view while moving, back away from danger,
    // leave threats a teammate is already freezing to them. Discipline is re-rolled per short window by
    // level; lapses are the deliberate openings the mannequin can punish.
    // Panic breaks discipline (forgets to keep it in view, forgets to check the route).
    if(Now>=B.DisciplineUntil){B.DisciplineUntil=Now+2.5+1.5*B.Policy.Random();B.Disciplined=B.Policy.Random()<WatchDiscipline(Level)*(1.f-.6f*Panic)*(1.f-.3f*ExitPull);}
    TArray<ThreatView,TInlineAllocator<6>> Views;
    for(const auto& Threat:B.Threats)Views.Add({V(Threat.Position),static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(),Threat.Position)),Threat.Covered});
    const int32 WatchIndex=PickWatchTarget(Views.GetData(),Views.Num(),2000.f);
    // Bot-only survivor team, several bodies close (2026-12-04, S5 analysis: 66% of level-5 catches came while staring at
    // a frozen body, the catcher already in view 69% of the time): a skilled survivor cuts the stare short and turns
    // to the next body instead of the way ahead. Scales with skill, so beginners keep the old habit.
    int32 NextIndex=-1;float NextDist=2000.f;
    for(int32 I=0;I<Views.Num();++I)if(I!=WatchIndex&&Views[I].Distance<NextDist){NextDist=Views[I].Distance;NextIndex=I;}
    const bool Crowd=Level.Team==BotTeam::Survivor&&WatchIndex>=0&&NextIndex>=0;
    // Same gaze budget as the policy's cover limit: hold the stare, then look away for a beat. Without it a
    // disciplined pair keeps the mannequin frozen for good and the match stalls at every level.
    bool Watching=WatchIndex>=0&&B.Disciplined&&!InWatchLapse(Now,Quirks.Phase,Level)&&Now>=B.LookAwayUntil;
    if(!Watching){if(Now>=B.LookAwayUntil)B.WatchSince=-1;}
    else if(B.WatchSince<0)B.WatchSince=Now;
    else if(Now-B.WatchSince>GazeHoldLimit(Level,HumanTeam)*(Crowd?1.f-.5f*Level.Skill:1.f))
    {
        B.WatchSince=-1;Watching=false;
        if(Crowd&&B.Policy.Random()<Level.Skill)
        {
            B.LookAwayUntil=Now+.4f+.3f*B.Policy.Random();
            B.GlanceDirection=(U(Views[NextIndex].Position)-Pawn->GetActorLocation()).GetSafeNormal2D();
        }
        else
        {
            B.LookAwayUntil=Now+LookAwaySeconds(Level)*(.8f+.4f*B.Policy.Random());
            // Eyes go to the way ahead (or a quick look around), not back to the mannequin; skilled survivors also check behind.
            B.GlanceDirection=Pawn->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis((B.Policy.Random()-.5f)*(120.f+180.f*Level.Skill),FVector::UpVector);
        }
    }
    // 2026-12-26 shoulder check (survivor bot team, ShoulderCheckRate): S3 catches by a body the bot never saw came from behind 72%
    // of the time, 73% while it held a frozen body in front. A player holding a far body glances over the shoulder now and then:
    // about 140-170 degrees off the held body for 0.8-1 s (the head turn takes most of it). Only with the held body 6 m or more away,
    // so it cannot close the gap during the glance. A body found behind enters threat memory and the usual retreat takes over.
    if(Watching&&Level.Team==BotTeam::Survivor)if(const float Rate=ShoulderCheckRate(Level);Rate>0.f)
    {
        if(B.ShoulderAt<=0.)B.ShoulderAt=Now+(.5+B.Policy.Random())/Rate;
        else if(Now>=B.ShoulderAt)
        {
            B.ShoulderAt=Now+(.5+B.Policy.Random())/Rate;
            if(Views[WatchIndex].Distance>=ShoulderMinHold)
            {
                const FVector Held=(U(Views[WatchIndex].Position)-Pawn->GetActorLocation()).GetSafeNormal2D();
                B.GlanceDirection=Held.RotateAngleAxis((B.Policy.Random()<.5f?-1.f:1.f)*(140.f+30.f*B.Policy.Random()),FVector::UpVector);
                B.LookAwayUntil=Now+.8f+.2f*B.Policy.Random();B.ShoulderUntil=B.LookAwayUntil;B.WatchSince=-1;Watching=false;++B.ShoulderChecks;
            }
        }
    }
    const bool LookingAway=Now<B.LookAwayUntil;
    const FVector ObjectiveAt=Mine.Objective.IsValid()?Mine.Objective->GetActorLocation():Pawn->GetActorLocation();
    // B10 hunt (players get "사냥의 열기" on screen): every body is faster for 10 s, so keep more room.
    const float DangerRadius=GM->MultiplayerDetectionRadius+250.f+50.f*Level.Skill+(GM->GetAffixRuntime()&&GM->GetAffixRuntime()->IsHuntActive()?200.f:0.f)+ForecastPad;
    // Experts (4+) know a frozen mannequin cannot chase: it only counts as danger within touching distance, so they
    // walk past one they keep in view (an exit guard included) instead of backing off until cornered. Weak spot: the
    // moment the stare breaks, that mannequin is already close.
    TArray<ThreatView,TInlineAllocator<6>> DangerViews(Views);
    if(Level.Level>=4)
        for(int32 I=0;I<DangerViews.Num()&&I<B.Threats.Num();++I)
            if(const auto* Body=Cast<AMannequinAICharacter>(B.Threats[I].Actor.Get());Body&&Body->IsFrozenBySurvivorVision())
                DangerViews[I].Distance+=FMath::Max(0.f,DangerRadius-350.f);
    // Affix/item speed tells (hot, sparking, red, frosted bodies; user, 2026-11-27): a body seen this second that is
    // visibly sped up counts as nearer, a slowed one as farther. Players read the same glow and gait.
    for(int32 I=0;I<DangerViews.Num()&&I<B.Threats.Num();++I)
        if(const auto* Body=Cast<AMannequinAICharacter>(B.Threats[I].Actor.Get());Body&&Now-B.Threats[I].At<1.)
            DangerViews[I].Distance=FMath::Max(0.f,DangerViews[I].Distance-600.f*(Body->GetAffixSpeedScale()-1.f));
    ScanFlickeringLights(Pawn,B,Spec,World,Now);
    for(const FVector& Spot:B.FlickerSpots)DangerViews.Add({V(Spot),static_cast<float>(FVector::Dist2D(Pawn->GetActorLocation(),Spot)),false});
    ScanPlaygroundEscalators(PC,Pawn,B,Mine,Spec,GM,World,Level,Now);
    AvoidPlaygroundFire(Pawn,B,Spec,GM,World,Now,DangerViews);
    // 2026-12-25 F6 bump guard, 2026-12-26 F9 for both human stand-ins (M and P lines; the user: the same "person" in both). The P1
    // contact diagnosis found the stand-in walking straight into a known parked body in undisciplined moments (71% of contacts, 94%
    // with room to pass). A careless person still steps around a mannequin they know is there, so a stand-in backs off a known body
    // within 2.5 m even when undisciplined. The survivor bot team had it in F8 only (S3 71.7% vs 73.3% unchanged, so dropped in F9).
    const bool BumpGuard=Level.Team==BotTeam::ReferenceSurvivorSolo||Level.Team==BotTeam::ReferenceSurvivor;
    const Vec Retreat=B.Disciplined?RetreatDirection(V(Pawn->GetActorLocation()),DangerViews.GetData(),DangerViews.Num(),DangerRadius,V(ObjectiveAt))
        :BumpGuard?RetreatDirection(V(Pawn->GetActorLocation()),DangerViews.GetData(),DangerViews.Num(),250.f,V(ObjectiveAt)):Vec{};
    const bool Danger=Retreat.Length()>.5f;
    // Partner relay: every nearby threat is being frozen by the teammate, so this one makes ground.
    const bool Relay=!Danger&&!Views.IsEmpty()&&WatchIndex<0&&Buddy;
    // Out of its reach and only watching it, or nothing in sight at all: keep making for the exit instead of
    // standing in a staring contest or looking around on the spot. A helper beside a human still gives its
    // short cover while a mannequin is in view; catching breath with nothing around is done at a walk.
    const bool Progress=!Danger&&(Tactic==Action::Observe||Tactic==Action::Hold||(Tactic==Action::Cover&&(!HumanAlly||!Knows))||(!Knows&&Tactic==Action::Recover));
    const FVector Here=Pawn->GetActorLocation();
    // Run headings never lead into another known mannequin; only a disciplined moment checks (level-scaled).
    // A panicked run drifts off the chosen line.
    const float PanicDrift=50.f*Panic*FMath::Sin(static_cast<float>(Now)*.7f+Quirks.Phase);
    auto SafeHeading=[&](const FVector& Wanted){return (B.Disciplined?U(ClearHeading(V(Here),V(Wanted),Views.GetData(),Views.Num(),1500.f+300.f*Level.Skill)):Wanted.GetSafeNormal2D()).RotateAngleAxis(PanicDrift,FVector::UpVector);};
    auto ThreatOf=[&](const AActor* Actor)->const FProjectMatchBotBrain::FSeenThreat*{return Actor?B.Threats.FindByPredicate([&](const FProjectMatchBotBrain::FSeenThreat& T){return T.Actor.Get()==Actor;}):nullptr;};

    // Self-tuned main distance of a play; starts this run's trial variant if it has not begun yet.
    auto Reach=[&](Play Kind){Mine.Tuning.Begin(Kind,Level,FMath::FRand(),FMath::FRand());return Mine.Tuning.ReachScale(Kind);};
    // Pair plays run on both partners: the starter's own slot, or the partner's call recorded on this bot.
    FBotPlayState* PartnerState=BotBuddy&&!BuddyBotId.IsEmpty()?Plays.Find(BuddyBotId):nullptr;
    auto Called=[&](Play Kind){return Mine.PartnerPlay==static_cast<uint8>(Kind)&&Now<Mine.PartnerUntil;};
    auto PairActive=[&](Play Kind){return Dir.Active(Kind)||Called(Kind);};
    auto PairSignalling=[&](Play Kind){return Dir.Signalling(Kind,Now)||(Called(Kind)&&Now<Mine.PartnerStart);};
    auto PairStart=[&](Play Kind)->double{const auto* Slot=Dir.Find(Kind);return Slot?Slot->SignalEnds:Mine.PartnerStart;};
    auto CallPartner=[&](Play Kind,float Side,const FVector& PartnerPoint)
    {
        const auto* Slot=Dir.Find(Kind);if(!PartnerState||!Slot)return;
        PartnerState->PartnerPlay=static_cast<uint8>(Kind);PartnerState->PartnerStart=Slot->SignalEnds;PartnerState->PartnerUntil=Slot->Ends;
        PartnerState->PartnerLead=false;PartnerState->PartnerSide=Side;PartnerState->Point=PartnerPoint;
    };
    auto EndPair=[&](Play Kind)
    {
        if(Dir.Active(Kind)){Dir.Finish(Kind,Level,Now,ReliefNow);if(PartnerState&&PartnerState->PartnerPlay==static_cast<uint8>(Kind))PartnerState->PartnerUntil=0;}
        if(Called(Kind))Mine.PartnerUntil=0;
    };
    const float ToBuddy=Buddy?FVector::Dist2D(Here,Buddy->GetActorLocation()):MAX_flt;
    // Survivor plays (solo always, pair only with a bot partner). Same rhythm as the team check.
    if(Now>=B.SoloCheckAt)
    {
        B.SoloCheckAt=Now+.5;
        const int32 Team=TeamPlays(Spec.Role,Spec.BotId);
        const auto* Seen=WatchIndex>=0?&B.Threats[WatchIndex]:nullptr;const float SeenDistance=WatchIndex>=0?Views[WatchIndex].Distance:MAX_flt;
        const bool PartnerFree=PartnerState&&!PartnerState->Director.BodyBusy()&&Now>=PartnerState->PartnerUntil;
        if(B.Policy.Random()<.3f+.4f*Skill)
        {
            // Run for it (2+): nothing unfrozen within reach of the way -> stop, turn to the exit, then sprint all the way (loud).
            bool Clear=!Danger&&C.Stamina>.5f&&!B.Recovering;for(const auto& View:Views)Clear&=View.CoveredByPartner||View.Distance>1500.f;
            FVector ExitGoal,ExitLook;
            if(Clear)if(AActor* Exit=ChooseObjective(Pawn,B,Spec,false,nullptr,ExitGoal,ExitLook))
            {
                const float D=FVector::Dist2D(Here,ExitGoal);
                if(D>800.f&&D<4000.f*Reach(Play::RunForIt)&&Want(Play::RunForIt)&&Dir.Start(Play::RunForIt,Level,Now,ReliefNow,Team)){Mine.Point=ExitGoal;Mine.Objective=Exit;}
            }
            if(TeamPlay&&BotBuddy&&PartnerFree&&Seen&&!Danger)
            {
                const FVector ToThreat=(Seen->Position-Here).GetSafeNormal2D();
                // Split run (4+, psych): it closes on both together -> stop facing each other, then run apart and meet at the exit.
                if(SeenDistance<DangerRadius+700.f&&FVector::Dist2D(Buddy->GetActorLocation(),Seen->Position)<DangerRadius+700.f&&ToBuddy<700.f&&
                    Want(Play::SplitRun)&&Dir.Start(Play::SplitRun,Level,Now,ReliefNow,Team))
                {
                    const FVector Side=ToThreat.RotateAngleAxis(90.f,FVector::UpVector)*700.f*Reach(Play::SplitRun);
                    Mine.Point=Here+Side;Mine.Subject=Seen->Actor;CallPartner(Play::SplitRun,-1.f,Buddy->GetActorLocation()-Side);
                }
                // Leap frog (3+): a mannequin in view, partner close -> one stands facing back while the other moves, then swap.
                else if(SeenDistance>800.f&&SeenDistance<2500.f&&ToBuddy<900.f&&Mine.Objective.IsValid()&&Want(Play::LeapFrog)&&Dir.Start(Play::LeapFrog,Level,Now,ReliefNow,Team))
                {Mine.Subject=Seen->Actor;Mine.PartnerLead=true;CallPartner(Play::LeapFrog,0,FVector::ZeroVector);}
            }
        }
        if(Seen&&B.Policy.Random()<.3f+.4f*Skill)
        {
            const FVector ToThreat=(Seen->Position-Here).GetSafeNormal2D(),ToObjective=(ObjectiveAt-Here).GetSafeNormal2D();
            // Watch retreat (3+): a close mannequin -> stop, face it, back away keeping it frozen.
            if(Danger&&SeenDistance<DangerRadius&&Want(Play::WatchRetreat)&&Dir.Start(Play::WatchRetreat,Level,Now,ReliefNow,Team))Mine.Subject=Seen->Actor;
            // Zigzag (3+): chased by one it is not freezing -> a sharp side-step, then a zigzag run.
            else if(Danger&&SeenDistance<DangerRadius&&!Watching&&Want(Play::ZigZag)&&Dir.Start(Play::ZigZag,Level,Now,ReliefNow,Team)){Mine.Subject=Seen->Actor;Mine.Sweep=B.Policy.Random()<.5f?1:-1;}
            // False retreat (4+): the mannequin blocks the exit -> run off in plain view, then double back.
            else if(!Danger&&Mine.Objective.IsValid()&&SeenDistance>900.f&&SeenDistance<2500.f&&SeenDistance<FVector::Dist2D(Here,ObjectiveAt)&&
                FVector::DotProduct(ToThreat,ToObjective)>.6f&&Want(Play::FalseRetreat)&&Dir.Start(Play::FalseRetreat,Level,Now,ReliefNow,Team))
            {Mine.Point=Here+SafeHeading(-ToThreat)*900.f*Reach(Play::FalseRetreat);Mine.Point2=ObjectiveAt;Mine.Subject=Seen->Actor;}
            else if(TeamPlay&&BotBuddy&&!Danger)
            {
                const float BuddyToThreat=FVector::Dist2D(Buddy->GetActorLocation(),Seen->Position);
                // Noise lure (4+): it is closing on the partner -> run loudly the other way, then go silent.
                if(BuddyToThreat<1200.f&&SeenDistance>800.f&&SeenDistance<2200.f&&ToBuddy>600.f&&Want(Play::NoiseLure)&&Dir.Start(Play::NoiseLure,Level,Now,ReliefNow,Team))
                {Mine.Point=Here+SafeHeading(Here-Buddy->GetActorLocation())*700.f*Reach(Play::NoiseLure);Mine.Subject=Seen->Actor;}
                // Cover run (3+): freeze it with a stare so the partner can run.
                else if(SeenDistance>600.f&&SeenDistance<1800.f*Mine.Tuning.ReachScale(Play::CoverRun)&&ToBuddy<1500.f&&Want(Play::CoverRun)&&Dir.Start(Play::CoverRun,Level,Now,ReliefNow,Team))Mine.Subject=Seen->Actor;
            }
        }
    }
    // Ending rules: lost the mannequin, or a new danger takes over (only the watch retreat handles danger).
    const auto* Subject=ThreatOf(Mine.Subject.Get());
    const bool SubjectSeen=Subject&&Now-Subject->At<.6;
    if(Dir.Executing(Play::WatchRetreat,Now)&&(!Subject||FVector::Dist2D(Subject->Position,Here)>DangerRadius+400.f))Dir.Finish(Play::WatchRetreat,Level,Now,ReliefNow);
    if(Dir.Active(Play::CoverRun)&&(!SubjectSeen||Danger))Dir.Finish(Play::CoverRun,Level,Now,ReliefNow);
    if(Dir.Active(Play::NoiseLure)&&Danger)Dir.Finish(Play::NoiseLure,Level,Now,ReliefNow);
    if(Dir.Active(Play::FalseRetreat)&&(Danger||(Dir.Executing(Play::FalseRetreat,Now)&&FVector::DistSquared2D(Here,Mine.Point2)<FMath::Square(200.f))))Dir.Finish(Play::FalseRetreat,Level,Now,ReliefNow);
    if(Dir.Active(Play::RunForIt)&&(Danger||FVector::DistSquared2D(Here,Mine.Point)<FMath::Square(220.f)))Dir.Finish(Play::RunForIt,Level,Now,ReliefNow);
    if(Dir.Active(Play::ZigZag)&&!Danger&&Dir.Executing(Play::ZigZag,Now))Dir.Finish(Play::ZigZag,Level,Now,ReliefNow); // Got clear.
    if(PairActive(Play::LeapFrog)&&(Danger||!Buddy||ToBuddy>1600.f))EndPair(Play::LeapFrog);
    if(PairActive(Play::SplitRun)&&!Buddy)EndPair(Play::SplitRun);
    // Stalemate: drop the deliberate stand-still pair holds and get moving (hiding and listening stay).
    const bool Stalled=IsStalled(Level,Now);
    if(Stalled)
    {
        for(Play Kind:{Play::CoverRun,Play::BackToBack})if(Dir.Active(Kind))Dir.Finish(Kind,Level,Now,ReliefNow);
        EndPair(Play::LeapFrog);
    }
    const bool WatchRetreating=Dir.Active(Play::WatchRetreat)&&Subject;
    // Leap frog: alternating 2.2 s legs; the starter moves first. The other half stands facing back.
    const bool Leaping=PairActive(Play::LeapFrog)&&!PairSignalling(Play::LeapFrog);
    const bool LeapMove=Leaping&&((static_cast<int32>((Now-PairStart(Play::LeapFrog))/2.2)%2==0)==(Dir.Active(Play::LeapFrog)?true:Mine.PartnerLead));
    const bool LeapCover=Leaping&&!LeapMove;
    // Split run: the first 3 s run apart, then both make for the exit.
    const bool Splitting=PairActive(Play::SplitRun)&&!PairSignalling(Play::SplitRun)&&Now-PairStart(Play::SplitRun)<3.;

    FVector Goal=Pawn->GetActorLocation(),ObjectiveLook=FVector::ZeroVector;bool HasGoal=false,PlayMove=false;
    AProjectProject01Elevator* SelectedElevator=nullptr;
    const bool Baiting=Dir.Active(Play::BaitRunner);
    if(WatchRetreating)
    {
        // Tell: stops and turns to it. Then walks backwards, eyes on it, away from its reach.
        const FVector Away=SafeHeading(Here-Subject->Position);FVector Point;const float Back=500.f*Reach(Play::WatchRetreat);
        Goal=ChooseTacticPoint(Pawn,B,Action::Hold,false,Back,Point,nullptr,&Away,false,222)?Point:Here+Away*Back;
        HasGoal=PlayMove=true;
    }
    else if(Danger)
    {
        // Without the watch retreat: turn and run (beginners) - the heading still avoids other known mannequins.
        FVector Away=SafeHeading(U(Retreat));FVector Point;
        if(Dir.Active(Play::ZigZag))
        {
            // Tell: one sharp side-step. Then legs of ~0.8 s alternating either side of the escape line.
            const bool Left=Dir.Signalling(Play::ZigZag,Now)?Mine.Sweep>0:(static_cast<int32>(Now/.8)%2==0)==(Mine.Sweep>0);
            Away=Away.RotateAngleAxis((Dir.Signalling(Play::ZigZag,Now)?80.f:50.f)*(Left?-1.f:1.f),FVector::UpVector);
            Goal=Here+Away*350.f*Reach(Play::ZigZag);
        }
        else Goal=ChooseTacticPoint(Pawn,B,Action::Hold,false,500.f,Point,nullptr,&Away,false,220)?Point:Here+Away*500.f;
        HasGoal=PlayMove=true;
    }
    // Watchdog: was stuck in one spot -> head for a fresh place for a few seconds.
    else if(Now<B.UnstickUntil){Goal=Mine.ExploreGoal;HasGoal=PlayMove=true;}
    else if(Dir.Active(Play::RunForIt))
    {
        // Tell: stops and turns to the exit. Then the full sprint.
        Goal=Dir.Signalling(Play::RunForIt,Now)?Here:Mine.Point;HasGoal=true;PlayMove=Dir.Signalling(Play::RunForIt,Now);
        if(!PlayMove)if(auto* Elevator=Cast<AProjectProject01Elevator>(Mine.Objective.Get());Elevator&&Elevator->GetBotObjective(Pawn,Goal,ObjectiveLook))SelectedElevator=Elevator;
    }
    else if(PairActive(Play::SplitRun)&&(PairSignalling(Play::SplitRun)||Splitting))
    {Goal=PairSignalling(Play::SplitRun)?Here:Mine.Point;HasGoal=PlayMove=true;}
    else if(LeapCover||PairSignalling(Play::LeapFrog)){Goal=Here;HasGoal=PlayMove=true;}
    else if(Dir.Active(Play::CoverRun)){Goal=Here;HasGoal=PlayMove=true;} // Holds the stare (see Holding).
    else if(Dir.Active(Play::NoiseLure))
    {
        // Tell: the loud run away from the partner. Then stands silent where the steps stop.
        Goal=Dir.Signalling(Play::NoiseLure,Now)?Mine.Point:Here;HasGoal=PlayMove=true;
    }
    else if(Dir.Active(Play::FalseRetreat))
    {
        // Tell: the visible run away. Then back to the exit by another way (the route check below).
        const bool Back=Dir.Executing(Play::FalseRetreat,Now);Goal=Back?Mine.Point2:Mine.Point;HasGoal=true;PlayMove=!Back;
        if(Back)if(auto* Elevator=Cast<AProjectProject01Elevator>(Mine.Objective.Get());Elevator&&Elevator->GetBotObjective(Pawn,Goal,ObjectiveLook))SelectedElevator=Elevator;
    }
    else if(Baiting&&Dir.Executing(Play::BaitRunner,Now)&&Buddy)
    {
        // After standing in plain view (the tell), drift away from the partner's route while staying visible.
        const FVector Away=Pawn->GetActorLocation()-Buddy->GetActorLocation();FVector Point;
        if(ChooseTacticPoint(Pawn,B,Action::Hold,false,600.f,Point,nullptr,&Away,true,210)){Goal=Point;HasGoal=PlayMove=true;}
    }
    else if(Dir.Active(Play::ExitFeint))
    {
        // Tell: a visible run toward the first exit. Then the switch to the other one.
        const bool Switched=Dir.Executing(Play::ExitFeint,Now);Goal=Switched?Mine.Point2:Mine.Point;HasGoal=PlayMove=true;
        if(Switched)if(auto* Elevator=Cast<AProjectProject01Elevator>(Mine.Objective.Get());Elevator&&Elevator->GetBotObjective(Pawn,Goal,ObjectiveLook))SelectedElevator=Elevator;
        if(Switched&&FVector::DistSquared2D(Pawn->GetActorLocation(),Goal)<FMath::Square(200.f))Dir.Finish(Play::ExitFeint,Level,Now,ReliefNow);
    }
    // A teammate called for help: head over unless it is too dangerous right here.
    else if(Now<Mine.HelpUntil&&FVector::DistSquared2D(Here,Mine.HelpPoint)>FMath::Square(400.f)){Goal=Mine.HelpPoint;HasGoal=true;}
    else if(Buddy&&(Tactic==Action::Regroup||Dir.Signalling(Play::BackToBack,Now))){Goal=Buddy->GetActorLocation()+FVector(0,220,0);HasGoal=true;}
    else if(!Rush&&Knows&&(Tactic==Action::FlankLeft||Tactic==Action::FlankRight||Tactic==Action::Lure))
    {
        FVector Point;
        if(ChooseTacticPoint(Pawn,B,Tactic,false,600.f,Point))Goal=Point;
        else Goal+=(Goal-B.Known).GetSafeNormal2D().RotateAngleAxis(Tactic==Action::FlankLeft?-65.f:Tactic==Action::FlankRight?65.f:0,FVector::UpVector)*600;
        HasGoal=true;
    }
    // Last survivor lurking or drawing the guard off: go to that spot first.
    else if(Rush&&(Way==LoneApproach::Lurk||Way==LoneApproach::Decoy)){Goal=Mine.LonePoint;HasGoal=PlayMove=true;}
    else if(Tactic==Action::Search||Progress||Rush||Stalled||ExitPull>.4f||LeapMove||(PairActive(Play::SplitRun)&&!Splitting))
    {
        // Levels 3+ in a bot-only team pick exits by danger and spread out; lower levels run to the nearest (readable).
        const auto* BuddyPlay=BuddyBotId.IsEmpty()?nullptr:Plays.Find(BuddyBotId);
        FVector Look;
        // A together plan heads for the partner's exit; otherwise partners spread out. A detour avoids the guarded exit.
        const bool Detour=Rush&&Way==LoneApproach::Detour;
        const AActor* AvoidExit=Detour?Mine.LoneAvoid.Get():BuddyPlay&&Script.Survivors!=SurvivorPlan::Together?BuddyPlay->Objective.Get():nullptr;
        if(AActor* Objective=ChooseObjective(Pawn,B,Spec,(TeamPlay&&Level.Level>=3)||Detour,AvoidExit,Goal,Look))
        {ObjectiveLook=Look;SelectedElevator=Cast<AProjectProject01Elevator>(Objective);Mine.Objective=Objective;HasGoal=true;}
        // No exit found yet: stick with a human partner (who may know the way), otherwise go looking.
        if(!HasGoal&&Buddy&&HumanAlly){Goal=Buddy->GetActorLocation()+FVector(220,0,0);HasGoal=true;}
        if(!HasGoal){FVector Explore;if(ChooseExploreGoal(Pawn,Mine,Now,Explore)){Goal=Explore;HasGoal=true;}}
        if(!HasGoal&&Buddy){Goal=Buddy->GetActorLocation()+FVector(220,0,0);HasGoal=true;}
        if(!HasGoal)if(auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
        {FNavLocation Point;if(Now>=B.PathAt&&Nav->GetRandomReachablePointInRadius(Goal,1000,Point)){Goal=Point.Location;HasGoal=true;}else if(B.Path.Num()){Goal=B.Path.Last();HasGoal=true;}}
    }
    // Route check (2+): the way to the goal runs straight into a mannequin nobody is freezing -> step around it.
    if(!Danger&&!PlayMove&&HasGoal&&B.Disciplined&&Level.Level>=2)
    {
        const FVector ToGoal=(Goal-Here).GetSafeNormal2D();const float GoalDistance=FVector::Dist2D(Goal,Here);
        for(const auto& Threat:B.Threats)
        {
            const FVector ToThreat=Threat.Position-Here;const float D=ToThreat.Size2D();
            if(Threat.Covered||D>1300.f||D>GoalDistance||FVector::DotProduct(ToGoal,ToThreat.GetSafeNormal2D())<.75f)continue;
            // Pass on the side the goal already leans to, keeping clear of the mannequin's reach.
            const float Lean=ToThreat.X*ToGoal.Y-ToThreat.Y*ToGoal.X;
            const FVector Around=(ToThreat.GetSafeNormal2D().RotateAngleAxis(Lean>=0?90.f:-90.f,FVector::UpVector)*.7f+ToGoal*.3f).GetSafeNormal2D();
            FVector Point;Goal=ChooseTacticPoint(Pawn,B,Action::Hold,false,600.f,Point,nullptr,&Around,false,221)?Point:Here+Around*600.f;
            PlayMove=true;break;
        }
    }
    // Own tells (user, 2026-11-28): a player who knows the floor's rules avoids giving itself away. Rolled with
    // AffixCareChance (beginners never), once per episode.
    const float Care=AffixCareChance(Level);
    // B05: 10 s in one spot drops dust over it. 7.5 s in, step out of the spot (a hide or a listen ends).
    // Tell: it leaves a hiding place with nothing in sight; weak spot: the step is heard and the hide is given up.
    bool DustStep=false;
    // The same step also answers the custom game's hide warning (StepAwayFromHide sets DustStepUntil).
    if((GM->HasAffixRule(TEXT("B05"))||Now<B.DustStepUntil)&&!Danger)
    {
        if(!GM->HasAffixRule(TEXT("B05"))){}
        else if(B.DustAnchorSince<0||FVector::DistSquared2D(B.DustAnchor,Here)>FMath::Square(200.f)){B.DustAnchor=Here;B.DustAnchorSince=Now;B.DustRolled=false;}
        else if(!B.DustRolled&&Now-B.DustAnchorSince>7.5)
        {
            B.DustRolled=true;FNavLocation Step;auto* StepNav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
            if(B.Policy.Random()<Care&&StepNav&&StepNav->GetRandomReachablePointInRadius(Here,450.f,Step)&&FVector::DistSquared2D(Step.Location,Here)>FMath::Square(250.f))
            {
                B.DustStepTo=Step.Location;B.DustStepUntil=Now+2.;
                for(Play Kind:{Play::HideStill,Play::Listen})if(Dir.Active(Kind))Dir.Finish(Kind,Level,Now,ReliefNow);
                UE_LOG(LogTemp,Display,TEXT("[BotTell] Survivor=%s own dust step"),*Spec.BotId.Left(8));
            }
        }
        DustStep=Now<B.DustStepUntil;
        if(DustStep)for(Play Kind:{Play::HideStill,Play::Listen})if(Dir.Active(Kind))Dir.Finish(Kind,Level,Now,ReliefNow);
        if(DustStep&&!PlayMove){Goal=B.DustStepTo;HasGoal=true;}
    }
    // B02: two survivors running side by side raise dust over the shelves. One of them (a bot beside a human, else the
    // later id) walks for a second to open a gap. Tell: one runner drops back; weak spot: a slower second.
    if(GM->HasAffixRule(TEXT("B02"))&&!Danger&&Buddy&&Now-B.TrailRolledAt>4.&&Pawn->IsSprintingForBreathing()&&Buddy->IsSprintingForBreathing()&&
        (HumanAlly||Spec.BotId>BuddyBotId)&&FVector::DistSquared2D(Buddy->GetActorLocation(),Here)<FMath::Square(260.f))
    {
        B.TrailRolledAt=Now;
        if(B.Policy.Random()<Care){B.TrailYieldUntil=Now+1.;UE_LOG(LogTemp,Display,TEXT("[BotTell] Survivor=%s own trail yield"),*Spec.BotId.Left(8));}
    }
    // B03: over 12 m from the partner for 20 s lights a blinking red light. From 14 s apart, roll every 6 s to head back
    // toward the partner for up to 10 s. Tell: it turns back toward the partner; weak spot: the exit waits.
    if(GM->HasAffixRule(TEXT("B03"))&&Buddy&&!Buddy->IsGameOver())
    {
        if(ToBuddy>1200.f){if(B.ApartSince<0){B.ApartSince=Now;B.ApartRollAt=Now+14.;}}else{B.ApartSince=-1;B.RegroupUntil=0;}
        if(B.ApartSince>=0&&Now>=B.ApartRollAt&&Now>=B.RegroupUntil)
        {
            B.ApartRollAt=Now+6.;
            if(B.Policy.Random()<Care){B.RegroupUntil=Now+10.;UE_LOG(LogTemp,Display,TEXT("[BotTell] Survivor=%s own apart regroup ToBuddy=%.0f"),*Spec.BotId.Left(8),ToBuddy);}
        }
        if(!Knows&&!Danger&&!PlayMove&&!DustStep&&Now<B.RegroupUntil&&ToBuddy>1000.f){Goal=Buddy->GetActorLocation();HasGoal=true;}
    }
    // Basement side trip (user, 2026-11-28). The whole server moves, so every living survivor has to step onto the
    // stairs (a lone person takes the bots along). Follow: a partner already waiting on the stairs is joined
    // (TripFollowChance, re-rolled every 8 s). Own choice, only when it is the best option now: someone on the last life
    // who would be held for rescue down there instead of being out, or the way out blocked or guarded for 15 s. Never
    // for a helper beside a person (the person decides), never with a body near the stairs or in danger, never when
    // the exit is the closer escape. Below, it stays 30-60 s (longer while anyone is held), then heads back up.
    // Tell: it walks to the stairs and waits on them; weak spot: a fixed spot, and a lone waiter stands still.
    bool Tripping=false;
    {
        auto* RescueRules=Cast<AProjectMultiplayerRescueGameMode>(GM);const bool Basement=RescueRules!=nullptr;
        ScanObjectives();
        AProjectProject01LevelTransitionTrigger* Stairs=nullptr;float StairsDist=MAX_flt;
        for(const auto& Entry:Objectives)if(auto* T=Cast<AProjectProject01LevelTransitionTrigger>(Entry.Get());T&&T->IsSideTrip()&&(Basement||KnowsExit(Mine,Spec,T,Level)))
            if(const float D=FVector::Dist2D(Here,T->GetActorLocation());D<StairsDist){StairsDist=D;Stairs=T;}
        // -BotSimForceBlocked (simulation only): 20 s into a floor with stairs down, every known way out counts as cut off,
        // to check the blocked-route reason actually fires.
        static const bool ForceBlocked=FParse::Param(FCommandLine::Get(),TEXT("BotSimForceBlocked"));
        if(ForceBlocked&&!Basement&&Stairs&&GM->GetElapsedMatchSeconds()>20.)
            for(const auto& Entry:Objectives)if(AActor* O=Entry.Get())
                if(const auto* T=Cast<AProjectProject01LevelTransitionTrigger>(O);(!T||T->IsAutomaticBotObjective()))
                {KnowsExit(Mine,Spec,O,Level);Mine.KnownExits.Add(Entry);Mine.UnreachableUntil.Add(O,Now+60.);} // Known and cut off.
        bool PartnerWaiting=false;
        if(Stairs)for(const auto& Pair:GM->MatchPlayerRecords)
            if(Pair.Key.Get()!=PC&&Pair.Value.Role==TEXT("Survivor")&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::TransitionWaiting)
                if(const auto* Other=Pair.Value.SurvivorPawn.Get();Other&&Stairs->GetComponentsBoundingBox(true).ExpandBy(150.f).IsInsideXY(Other->GetActorLocation()))PartnerWaiting=true;
        const AProjectMultiplayerRescueStation* Cell=Basement?RescueRules->GetStation():nullptr;
        const bool AnyoneHeld=Cell&&Cell->GetDetainedSurvivor();
        if(Basement&&B.StayUntil<0)B.StayUntil=Now+30.+30.*B.Policy.Random();
        if(Basement&&AnyoneHeld)B.StayUntil=FMath::Max(B.StayUntil,Now+10.);
        B.TripReady=Basement&&Now>=B.StayUntil&&!AnyoneHeld;
        const bool NearBody=Stairs&&B.Threats.ContainsByPredicate([&](const auto& T){return FVector::Dist2D(T.Position,Stairs->GetActorLocation())<900.f;});
        if(B.TripTo.IsValid()&&(!Stairs||B.TripTo.Get()!=Stairs||(!Buddy&&!PartnerWaiting)||(Basement&&!B.TripReady&&!PartnerWaiting)))B.TripTo.Reset();
        if(ForceBlocked&&!Basement&&Now>=B.TripLogAt)
        {
            B.TripLogAt=Now+10.;
            UE_LOG(LogTemp,Display,TEXT("[BotTripDiag] Survivor=%s Stairs=%d StairsDist=%.0f Buddy=%d BuddyToStairs=%.0f Danger=%d Helper=%d Human=%d Since=%.0f"),*Spec.BotId.Left(8),Stairs?1:0,StairsDist<MAX_flt?StairsDist:-1.f,
                Buddy?1:0,Buddy&&Stairs?FVector::Dist2D(Buddy->GetActorLocation(),Stairs->GetActorLocation()):-1.f,Danger?1:0,HelperTeam?1:0,HumanAlly?1:0,B.BlockedSince>=0?Now-B.BlockedSince:-1.);
        }
        if(!B.TripTo.IsValid())B.TripFleeing=false;
        // Chased: a body seen within 12 m in the last 8 s (user, 2026-11-28: "쫓길 때만"; every survivor here is on its
        // last life, so a life count says nothing). Being chased may lead straight down; the other reasons wait for calm.
        const bool Chased=B.Threats.ContainsByPredicate([&](const auto& T){return Now-T.At<8.&&FVector::Dist2D(T.Position,Here)<1200.f;});
        if(Stairs&&!B.TripTo.IsValid()&&(!Danger||Chased))
        {
            if(Danger){}
            else if(PartnerWaiting&&Now>=B.TripFollowAt)
            {
                B.TripFollowAt=Now+8.;
                if(B.Policy.Random()<TripFollowChance(Level)){B.TripTo=Stairs;UE_LOG(LogTemp,Display,TEXT("[BotTrip] Survivor=%s L%d follow %s"),*Spec.BotId.Left(8),Level.Level,Basement?TEXT("up"):TEXT("down"));}
            }
            if(Danger){}
            else if(Basement&&B.TripReady&&Buddy)
            {B.TripTo=Stairs;UE_LOG(LogTemp,Display,TEXT("[BotTrip] Survivor=%s L%d back up"),*Spec.BotId.Left(8),Level.Level);}
            // Just came back up from the basement (this floor was entered by its stairs): that trip is spent, head out.
            if(!B.TripTo.IsValid()&&!Basement&&!GM->OptionsString.Contains(TEXT("ElevatorArrival=F1_FromB1"))&&Buddy&&!HelperTeam&&!HumanAlly&&!NearBody&&StairsDist<3000.f&&FVector::Dist2D(Buddy->GetActorLocation(),Stairs->GetActorLocation())<3500.f&&Now>=B.TripRollAt)
            {
                // Who would be held below instead of being out: a bot by anyone, a person only by another person.
                const bool SelfPerson=StandsInForPerson(PC),PartnerPerson=HumanAlly||StandsInForPerson(BuddyPC);
                (void)PartnerPerson;
                const bool Safety=!ForceBlocked&&Chased&&(!SelfPerson||PartnerPerson); // The forced test checks the blocked reason alone.
                const AActor* Exit=Mine.Objective.Get();
                const bool Guarded=Exit&&B.SeenAt>=0&&Now-B.SeenAt<8.&&FVector::Dist2D(B.Known,InsideGoal(Exit))<1000.f;
                int32 Known=0,Open=0;
                for(const auto& Entry:Objectives)if(const AActor* O=Entry.Get())
                    if(const auto* T=Cast<AProjectProject01LevelTransitionTrigger>(O);(!T||T->IsAutomaticBotObjective())&&KnowsExit(Mine,Spec,O,Level))
                    {++Known;const double* Until=Mine.UnreachableUntil.Find(O);Open+=!(Until&&Now<*Until);}
                if(Guarded||(Known>0&&Open==0)){if(B.BlockedSince<0)B.BlockedSince=Now;}else B.BlockedSince=-1;
                const bool Blocked=B.BlockedSince>=0&&Now-B.BlockedSince>15.;
                const bool ExitCloser=Exit&&FVector::Dist2D(Here,InsideGoal(Exit))<.7f*StairsDist;
                if((Safety&&!ExitCloser)||Blocked)
                {
                    B.TripRollAt=Now+20.;
                    if(B.Policy.Random()<DescendChance(Level))
                    {B.TripTo=Stairs;B.TripFleeing=Safety&&!Blocked;UE_LOG(LogTemp,Display,TEXT("[BotTrip] Survivor=%s L%d down reason=%s"),*Spec.BotId.Left(8),Level.Level,Blocked?TEXT("blocked"):TEXT("chased"));}
                }
            }
        }
        if(B.TripTo.IsValid()&&(!Danger||B.TripFleeing)&&!PlayMove){Goal=InsideGoal(B.TripTo.Get());HasGoal=true;Tripping=true;} // Fleeing down goes on under danger.
    }
    // Rescue mode, bots-only survivors (user, 2026-11-28): the partner is held at the station. Rolled once per detention
    // (RescueChance); going means walking there for real, pressing once, then pressing again inside the timing window
    // with a level-dependent spread; a miss sounds the alarm, as for players. Danger first: it backs off and comes back.
    // Tell: it heads straight for the cell and stands at the station; weak spot: a known spot, and a miss alarms everyone.
    bool Rescuing=false;FVector RescueAt=FVector::ZeroVector;
    if(auto* RescueMode=Cast<AProjectMultiplayerRescueGameMode>(GM))if(auto* Station=RescueMode->GetStation())
    {
        APlayerCharacter* Held=Station->GetDetainedSurvivor();
        if(!Held)B.RescueFor.Reset();
        else if(Held!=Pawn&&RescueMode->MayRescue(*Pawn))
        {
            if(B.RescueFor.Get()!=Held)
            {
                B.RescueFor=Held;B.RescueGoing=B.Policy.Random()<RescueChance(Level);B.RescuePressAt=-1;B.RescueRetryAt=0;
                UE_LOG(LogTemp,Display,TEXT("[BotRescue] Survivor=%s L%d goes=%d"),*Spec.BotId.Left(8),Level.Level,B.RescueGoing?1:0);
            }
            if(B.RescueGoing&&!Danger)
            {
                Rescuing=true;RescueAt=Station->GetActorLocation();Goal=RescueAt;HasGoal=true;
                // Pressed the way a player presses F: from the eyes, the view ray must hit the panel within 3 m.
                const FVector Eye=Pawn->GetPawnViewLocation(),Aim=Station->GetComponentsBoundingBox().GetCenter();
                const bool AtStation=FVector::DistSquared(Eye,Aim)<FMath::Square(290.f);
                auto Press=[&]{return Station->TryInteractFromView(Pawn,Eye,(Aim-Eye).GetSafeNormal());};
                if(Now>=B.RescueLogAt){B.RescueLogAt=Now+5.;UE_LOG(LogTemp,Display,TEXT("[BotRescue] Survivor=%s going Dist=%.0f At=%d"),*Spec.BotId.Left(8),FVector::Dist(Eye,Aim),AtStation?1:0);}
                if(AtStation&&!Station->IsAttemptInProgress()&&Now>=B.RescueRetryAt)
                {
                    if(Press()&&Station->IsAttemptInProgress())
                    {
                        // Second press: the middle of the window plus a normally spread error (Box-Muller).
                        const float U1=FMath::Max(1e-4f,B.Policy.Random()),U2=B.Policy.Random();
                        const float Error=FMath::Sqrt(-2.f*FMath::Loge(U1))*FMath::Cos(2.f*PI*U2)*RescueTimingSpread(Level);
                        B.RescuePressAt=Now;B.RescueSecondAt=Now+FMath::Clamp(1.09f+Error,.15f,2.15f);
                    }
                }
                else if(!AtStation&&Station->IsAttemptInProgress()&&B.RescuePressAt>=0&&Now>=B.RescueSecondAt&&Now>=B.RescueLogAt-4.)
                {B.RescueLogAt=Now+5.;UE_LOG(LogTemp,Display,TEXT("[BotRescue] Survivor=%s out of reach at the second press Dist=%.0f"),*Spec.BotId.Left(8),FVector::Dist(Eye,Aim));}
                else if(AtStation&&Station->IsAttemptInProgress()&&B.RescuePressAt>=0&&Now>=B.RescueSecondAt)
                {
                    const double Age=Station->GetAttemptAge();const bool Hit=Press();
                    UE_LOG(LogTemp,Display,TEXT("[BotRescue] Survivor=%s L%d press Age=%.2f Hit=%d Freed=%d"),*Spec.BotId.Left(8),Level.Level,Age,Hit?1:0,Station->GetDetainedSurvivor()?0:1);
                    B.RescuePressAt=-1;B.RescueRetryAt=Now+3.+3.*B.Policy.Random(); // After a miss: a breath before trying again.
                }
            }
        }
    }
    // Custom game "together" escape: the exit lets anyone out only when every survivor in play stands in it, so head for
    // the exit the partner is already standing in. Tell: both end up at one exit; weak spot: one exit is easy to guard.
    if(GM->GetPlaygroundEscapeMode()==int32(ProjectPlaygroundRules::EEscapeMode::Together)&&Buddy&&!Danger&&!Tripping&&!Rescuing)
        for(const auto& Entry:Objectives)if(AActor* O=Entry.Get();O&&O->IsA<ATriggerBox>()&&O->GetComponentsBoundingBox(true).ExpandBy(50.f).IsInsideXY(Buddy->GetActorLocation()))
        {
            if(Mine.Objective.Get()!=O)UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor=%s joins partner at exit"),*Spec.BotId.Left(8));
            Mine.Objective=O;Goal=InsideGoal(O);HasGoal=true;break;
        }
    // Custom game escort (Docs/CustomGamePlayground.md 16): the escapee walks itself; survivors stay within reach of it
    // (skilled ones closer) and keep their eyes on the body nearest to it. Exits do nothing for survivors here.
    // Tell: everyone gathers round the escapee; weak spot: one predictable group.
    FVector EscortWatch=FVector::ZeroVector;
    if(GM->HasPlaygroundEscort())if(APlayerCharacter* Escapee=GM->GetPlaygroundEscapee();Escapee&&Escapee!=Pawn&&!Danger&&!Rescuing)
    {
        const FVector At=Escapee->GetActorLocation();const float Keep=450.f+400.f*(1.f-Level.Skill);
        float Nearest=1500.f;for(const auto& T:B.Threats)if(const float D=FVector::Dist2D(T.Position,At);D<Nearest){Nearest=D;EscortWatch=T.Position;}
        if(FVector::Dist2D(Here,At)>Keep){Goal=At+(Here-At).GetSafeNormal2D()*250.f;HasGoal=true;}else HasGoal=false;
        if(Now>=B.TripLogAt){B.TripLogAt=Now+10.;UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor=%s escort dist=%.0f watch=%d"),*Spec.BotId.Left(8),FVector::Dist2D(Here,At),EscortWatch.IsZero()?0:1);}
    }
    // Tells: freezes to listen; hiding keeps it frozen and silent (no footsteps) until the steps pass.
    const bool Listening=Dir.Signalling(Play::Listen,Now)||Dir.Active(Play::HideStill);
    const bool BaitTell=Baiting&&Dir.Signalling(Play::BaitRunner,Now);
    // Play holds: the watch-retreat turn, the cover stare and the silent stop after a noise lure.
    const bool PlayHold=Dir.Signalling(Play::WatchRetreat,Now)||Dir.Active(Play::CoverRun)||Dir.Executing(Play::NoiseLure,Now)||
        (!Danger&&(Dir.Signalling(Play::RunForIt,Now)||PairSignalling(Play::SplitRun)||PairSignalling(Play::LeapFrog)||LeapCover||Lurking));
    // Danger overrides standing still: never hold position inside a mannequin's reach.
    // Catching breath after a scare is a short stop too.
    const bool Breathing=!Danger&&Now<B.BreatheUntil;
    const bool Holding=!DustStep&&!Rescuing&&!Tripping&&(PlayHold||Breathing||(!Danger&&(Listening||BaitTell||(!PlayMove&&!Progress&&!Rush&&!Stalled&&(Tactic==Action::Cover||Tactic==Action::Observe||Tactic==Action::Recover||Tactic==Action::Hold)))));
    if(Holding)Pawn->GetCharacterMovement()->StopMovementImmediately();
    // Look back while stopped (2+): a skilled survivor checks behind as it pulls up and again every few seconds while it
    // stays put, since a body can walk up from behind while it listens or hides. Tell: the head turning away; weak spot:
    // for that moment the sound and the way ahead go unwatched.
    if(Holding&&!Knows&&Level.Level>=2&&(!B.WasHolding||Now>=B.BackCheckAt))
    {
        B.BackCheckAt=Now+2.5+2.*B.Policy.Random();
        if(B.Policy.Random()<.2f+.6f*Skill)
        {
            B.BackDirection=-Pawn->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis((B.Policy.Random()-.5f)*80.f,FVector::UpVector);
            B.BackCheckUntil=Now+.4f+.3f*B.Policy.Random();
        }
    }
    B.WasHolding=Holding;
    const bool Moving=!Holding&&HasGoal&&Move(Pawn,B,Goal,Delta,false,!Knows)&&Now>=B.PauseUntil;
    // A goal it cannot path to (an elevator button off the walkable area, a blocked route): after 2.5 s give that
    // exit up for 25 s and let the next pick go elsewhere, instead of standing there.
    if(HasGoal&&!Moving&&!Holding&&Now>=B.PauseUntil&&FVector::DistSquared2D(Here,Goal)>FMath::Square(300.f))
    {
        if(B.NoPathSince<0)B.NoPathSince=Now;
        else if(Now-B.NoPathSince>2.5)
        {
            // Only blame the exit when the goal really was that exit; other goals just get re-picked.
            AActor* Exit=Mine.Objective.Get();
            const bool ForExit=Exit&&(SelectedElevator||FVector::DistSquared2D(Goal,InsideGoal(Exit))<FMath::Square(400.f));
            if(ForExit){Mine.UnreachableUntil.Add(Exit,Now+25.);Mine.Objective.Reset();}
            Mine.ExploreUntil=0;B.Path.Reset();B.NoPathSince=-1;
        }
    }
    else B.NoPathSince=-1;
    // Stranded: off the walkable area or on a cut-off patch, every path fails (a spot just off the navmesh, a drop into
    // a pit) and re-picking goals never helps. A player would just walk out: head for the nearest walkable spot, else
    // follow the partial path toward the goal and press on in a straight line from its end.
    // Any hold, pause, missing goal or working path clears it: deliberate stops never turn into a walk-out.
    // Arriving also ends a path (Move returns false at the goal), so only a goal still more than 3 m off counts.
    // Off the walkable area no goal can be picked at all, so standing there without one counts too (2026-11-22: three
    // level-1 survivors sat a whole match off the navmesh with no goal and were never walked out).
    if(Now>=B.OffNavCheckAt)
    {
        B.OffNavCheckAt=Now+1.;FNavLocation On;
        auto* OnNav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);B.OffNav=OnNav&&!OnNav->ProjectPointToNavigation(Here,On,FVector(50,50,150));
    }
    const bool Idle=!Moving&&!Holding&&Now>=B.PauseUntil;
    // An exit goal is reached only by passing through its volume, so standing idle near one is never an arrival
    // (2026-11-22: two survivors stood 2-3 m from an escalator exit for minutes, one off the navmesh, one on it).
    const AActor* ExitObjective=Mine.Objective.Get();
    const bool ExitGoal=HasGoal&&!SelectedElevator&&ExitObjective&&FVector::DistSquared2D(Goal,InsideGoal(ExitObjective))<FMath::Square(50.f);
    if(Idle&&(HasGoal?(ExitGoal||B.OffNav||FVector::DistSquared2D(Here,Goal)>FMath::Square(300.f)):B.OffNav)){if(B.StrandedSince<0)B.StrandedSince=Now;}
    else B.StrandedSince=-1;
    if(B.StrandedSince>=0&&Now-B.StrandedSince>6.)
    {
        if(Now>=B.StrandedPlanAt)
        {
            B.StrandedPlanAt=Now+1.;B.StrandedTo=HasGoal?Goal:Here;
            if(auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
            {
                FNavLocation On;
                if(!Nav->ProjectPointToNavigation(Here,On,FVector(50,50,150))){if(Nav->ProjectPointToNavigation(Here,On,FVector(800,800,400)))B.StrandedTo=On.Location;}
                // Follow the partial path a corner at a time, not straight at its end (2026-12-04: a basement survivor pushed
                // into a wall toward the path end 19 m away for whole matches).
                else if(auto* Path=HasGoal?UNavigationSystemV1::FindPathToLocationSynchronously(World,Here,Goal,Pawn):nullptr;Path&&Path->IsValid())
                    for(const FVector& Point:Path->PathPoints)if(FVector::DistSquared2D(Point,Here)>FMath::Square(150.f)){B.StrandedTo=Point;break;}
            }
            UE_LOG(LogTemp,Display,TEXT("[BotStranded] Survivor=%s At=%s To=%s"),*Spec.BotId.Left(8),*Here.ToCompactString(),*B.StrandedTo.ToCompactString());
        }
        const FVector Out=(B.StrandedTo-Here).GetSafeNormal2D();
        if(!Out.IsNearlyZero())Pawn->AddMovementInput(Out,1.f);
    }
    // At an exit volume's goal but not through yet: step straight into the box (it triggers on overlap).
    // Covers the whole 3 m arrival radius (a 2-3 m gap used to get neither this push nor a walk-out); an off-navmesh
    // walk-out goes first, since pushing at the box is what left it stuck there.
    // A walk-out target under its own feet is no walk-out (2026-12-04: a survivor 2 m from an exit, just off the navmesh,
    // had its nearest walkable spot at its feet and its exit push switched off for the rest of the match).
    const bool WalkingOut=B.StrandedSince>=0&&Now-B.StrandedSince>6.&&B.OffNav&&FVector::DistSquared2D(B.StrandedTo,Here)>FMath::Square(60.f);
    if(ExitGoal&&!Holding&&!WalkingOut&&FVector::DistSquared2D(Here,Goal)<FMath::Square(320.f))
        Pawn->AddMovementInput((ExitObjective->GetComponentsBoundingBox(true).GetCenter()-Here).GetSafeNormal2D(),1.f);
    // Fidgets while waiting with nothing in sight (never during a silent hide, a stare or a play hold).
    const bool AtElevator=SelectedElevator&&FVector::DistSquared2D(Here,Goal)<FMath::Square(160.f);
    // Only a real wait (the elevator after pressing) gets fidgets; anything else keeps moving.
    const bool Waiting=!Knows&&!Danger&&!PlayHold&&!Listening&&!BaitTell&&!Breathing&&AtElevator&&Now-B.PressedAt<15.;
    // Stuck watchdog: hardly left a small area for 6 s outside a deliberate hold or an elevator wait -> go elsewhere.
    {
        // In a stalemate a long play no longer excuses standing in one spot.
        const bool Deliberate=(!Stalled&&(Dir.BodyBusy()||Now<Mine.PartnerUntil))||Listening||Lurking||(AtElevator&&Now-B.PressedAt<20.);
        if(B.AnchorTime<0||Deliberate||FVector::DistSquared2D(Here,B.AnchorAt)>FMath::Square(450.f)){B.AnchorAt=Here;B.AnchorTime=Now;}
        else if(Now-B.AnchorTime>6.)
        {
            B.AnchorAt=Here;B.AnchorTime=Now;Mine.ExploreUntil=0;B.Path.Reset();
            FVector Fresh;if(ChooseExploreGoal(Pawn,Mine,Now,Fresh))B.UnstickUntil=Now+4;
        }
    }
    if(!Waiting)B.IdleSince=-1;else if(B.IdleSince<0)B.IdleSince=Now;
    const bool Fidgeting=B.IdleSince>=0&&Now-B.IdleSince>1.2;
    if(Fidgeting&&Now>=B.FidgetAt)
    {
        B.FidgetAt=Now+FidgetInterval(Quirks,B.Policy.Random());const float Roll=B.Policy.Random();
        if(Buddy&&Roll<.25f)B.FidgetLook=Buddy->GetActorLocation()-Pawn->GetPawnViewLocation();
        else B.FidgetLook=Pawn->GetActorForwardVector().RotateAngleAxis((60.f+90.f*B.Policy.Random())*(B.Policy.Random()<.5f?-1.f:1.f),FVector::UpVector)*500.f;
        // A small shuffle on the spot now and then (more often for less careful players).
        if(Roll>1.f-.25f*Mistake){B.ShuffleTo=Here+FVector(B.Policy.Random()-.5f,B.Policy.Random()-.5f,0).GetSafeNormal2D()*70.f;B.ShuffleUntil=Now+.5;}
    }
    if(Fidgeting&&Now<B.ShuffleUntil)Pawn->AddMovementInput((B.ShuffleTo-Here).GetSafeNormal2D(),.35f);
    // Stamina habit: greedy players run themselves dry, careful ones stop early. Cornered or panicking, everyone keeps running.
    const float StopAt=.01f+.12f*(1-Quirks.StaminaGreed),ResumeAt=.25f+.3f*(1-Quirks.StaminaGreed);
    const bool Cornered=(Knows&&C.Range<.2f)||Panic>.4f||RushRun||CheapRun;
    // B01: running dry stalls recovery for 2 s (a grey breath). Each time stamina runs low (under 10%) a careful bot
    // rolls once to stop short of empty, unless a body is right on it. This also overrides the endgame and rush runs.
    // Tell: it drops to a walk with a little stamina left; weak spot: slower just then, and no run stretched to the end.
    if(GM->HasAffixRule(TEXT("B01")))
    {
        if(C.Stamina>.3f)B.DryRolled=false;
        else if(!B.DryRolled&&C.Stamina<.1f)
        {
            B.DryRolled=true;B.DryCare=B.Policy.Random()<Care;
            UE_LOG(LogTemp,Display,TEXT("[BotDry] Survivor=%s L%d low Minded=%d"),*Spec.BotId.Left(8),Level.Level,B.DryCare?1:0);
        }
        // Diagnostics: each time it actually runs dry (the cue players see), with whether this episode was minded.
        if(C.Stamina<.01f&&B.DryLast>=.01f)UE_LOG(LogTemp,Display,TEXT("[BotDry] Survivor=%s L%d dry Minded=%d"),*Spec.BotId.Left(8),Level.Level,B.DryCare?1:0);
        B.DryLast=C.Stamina;
    }
    const bool StopShortOfDry=GM->HasAffixRule(TEXT("B01"))&&B.DryCare&&B.DryRolled&&!(Knows&&C.Range<.2f)&&Panic<=.4f&&C.Stamina<.06f;
    if(StopShortOfDry&&!B.Recovering)UE_LOG(LogTemp,Display,TEXT("[BotTell] Survivor=%s own dry stop Stamina=%.2f"),*Spec.BotId.Left(8),C.Stamina);
    if(C.Stamina<.01f||(C.Stamina<StopAt&&!Cornered)||StopShortOfDry)B.Recovering=true;else if(C.Stamina>ResumeAt)B.Recovering=false;
    const bool Dash=Dir.Executing(Play::PeekDash,Now)||Runner||Dir.Active(Play::ExitFeint)||Danger||Relay||
        Dir.Signalling(Play::FalseRetreat,Now)||Dir.Signalling(Play::NoiseLure,Now);
    // Backing away while watching is a walk: the stare keeps it frozen, the stamina is saved.
    // Walking toward the exit with eyes on a frozen mannequin needs no sprint either.
    // Running plays: the exit sprint, a leap-frog leg, the split.
    const bool PlayRun=Dir.Executing(Play::RunForIt,Now)||LeapMove||(PairActive(Play::SplitRun)&&!PairSignalling(Play::SplitRun))||((RushRun||ExitPull>.4f||(Stalled&&!Watching))&&!WatchRetreating);
    // Stalemate diagnostics: why this survivor is where it is (grep "[BotStall]").
    if(Stalled&&Now>=Mine.StallLogAt)
    {
        Mine.StallLogAt=Now+10.;
        // Where it stands and whether that spot is on the walkable area (a stuck bot off the navmesh fails every path).
        auto* StallNav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);FNavLocation StallOn;
        const bool OnNav=StallNav&&StallNav->ProjectPointToNavigation(Here,StallOn,FVector(50,50,150));
        UE_LOG(LogTemp,Display,TEXT("[BotStall] Survivor=%s L%d Helper=%d Tactic=%d Knows=%d Watching=%d Danger=%d Holding=%d PlayHold=%d Listening=%d Lurking=%d Moving=%d HasGoal=%d Goal=%.0fm Exit=%s Plays=%d Stamina=%.2f At=%s GoalAt=%s OnNav=%d"),
            *Spec.BotId.Left(8),Level.Level,HumanTeam,static_cast<int32>(Tactic),Knows,Watching,Danger,Holding,PlayHold,Listening,Lurking,Moving,HasGoal,FVector::Dist2D(Here,Goal)/100.f,
            *GetNameSafe(Mine.Objective.Get()),Dir.ActiveCount(),C.Stamina,*Here.ToCompactString(),*Goal.ToCompactString(),OnNav);
    }
    // B09: a held mannequin wakes when someone sprints past it, so walk by unless fleeing.
    const bool PassingDisplay=!Danger&&GM->HasAffixRule(TEXT("B09"))&&[&]{for(TActorIterator<AMannequinAICharacter> It(World);It;++It)
        if(It->GetMultiplayCommand()==EMultiplayMannequinCommand::HoldPosition&&!It->IsManualControlEnabled()&&FVector::DistSquared2D(It->GetActorLocation(),Here)<FMath::Square(750.f))return true;return false;}();
    Pawn->SetBotSprint(!PassingDisplay&&Now>=B.TrailYieldUntil&&Moving&&!B.Recovering&&(PlayRun||(!WatchRetreating&&!(Progress&&Watching)&&((Knows&&Tactic!=Action::Search&&!Progress)||Dash))));
    FVector Look=Pawn->GetVelocity();
    if(Now<B.PauseUntil)Look=B.PeekDirection;
    else if(!Knows&&Now<B.GlanceUntil)Look=B.GlanceDirection;
    // Back to back: alternate between the route and the partner's blind side.
    if(!Knows&&Buddy&&Dir.Executing(Play::BackToBack,Now)&&FMath::Sin(static_cast<float>(Now)*1.1f+Quirks.Phase)>0.f)Look=-Buddy->GetActorForwardVector();
    if(!Knows&&(Dir.Active(Play::Listen)||Dir.Active(Play::HideStill)))Look=Mine.Point-Pawn->GetActorLocation();
    if(Rescuing&&FVector::DistSquared2D(Here,RescueAt)<FMath::Square(400.f))Look=RescueAt-Pawn->GetActorLocation(); // Faces the station to press it.
    if(!EscortWatch.IsZero())Look=EscortWatch-Pawn->GetActorLocation(); // Escort: eyes on the body nearest the escapee.
    if(!Knows&&Holding&&Now<B.BackCheckUntil)Look=B.BackDirection;
    if(!LookingAway&&Knows&&(Tactic==Action::Cover||Tactic==Action::Observe||Tactic==Action::Lure||Baiting))Look=B.Known-Pawn->GetActorLocation();
    if(LookingAway&&Holding)Look=B.GlanceDirection;
    // Keep the chosen mannequin in view while moving (it freezes while watched); movement is independent of facing.
    // Fleeing without the watch retreat faces the run (the opening lower levels give away).
    if(Watching&&!Danger)Look=U(Views[WatchIndex].Position)-Pawn->GetPawnViewLocation();
    // Shoulder check (2026-12-26): the glance holds while walking too (an ordinary look-away only turns the head when standing).
    if(Now<B.ShoulderUntil&&!Danger)Look=B.GlanceDirection;
    if(Subject&&(WatchRetreating||Dir.Active(Play::CoverRun)||Dir.Executing(Play::NoiseLure,Now)))Look=Subject->Position-Pawn->GetPawnViewLocation();
    // Play tells and holds: turn to the exit before the run, face the partner before the split, face back while covering a leap.
    if(Dir.Signalling(Play::RunForIt,Now))Look=Mine.Point-Pawn->GetPawnViewLocation();
    // Lurking: watch the exit (and its guard) from cover.
    if(Lurking&&!Watching)if(const AActor* Watched=Mine.LoneAvoid.IsValid()?Mine.LoneAvoid.Get():Mine.Objective.Get())Look=Watched->GetActorLocation()-Pawn->GetPawnViewLocation();
    if(Buddy&&PairSignalling(Play::SplitRun))Look=Buddy->GetActorLocation()-Pawn->GetActorLocation();
    if(LeapCover||PairSignalling(Play::LeapFrog))
    {
        if(WatchIndex>=0)Look=U(Views[WatchIndex].Position)-Pawn->GetPawnViewLocation();
        else if(Knows)Look=B.Known-Pawn->GetActorLocation();
        else if(Buddy)Look=Pawn->GetActorLocation()-Buddy->GetActorLocation(); // The partner's back.
    }
    if(!Watching&&SelectedElevator&&FVector::DistSquared2D(Pawn->GetActorLocation(),Goal)<FMath::Square(160.f))Look=ObjectiveLook-Pawn->GetPawnViewLocation();
    // Looking around while waiting: the first part of each fidget beat, then back to the default.
    if(Fidgeting&&!Watching&&B.FidgetAt-Now>.45*FidgetInterval(Quirks,.5f))Look=B.FidgetLook;
    // Rear guard (bot-only survivor team, level 5; user, 2026-11-27 "동료 협업 강화"): the partner is freezing every
    // mannequin in view, so this one walks along facing the other way and covers the partner's back. Tell: the pair
    // moves back to back with a mannequin in view. Weak spot: nobody here watches the frozen one; if the partner
    // looks away it is free.
    bool RearOn=false;
    if(RearGuardRule(Level)&&Relay&&BotBuddy&&ToBuddy<900.f)
    {
        int32 Near=-1;for(int32 I=0;I<Views.Num();++I)if(Views[I].CoveredByPartner&&(Near<0||Views[I].Distance<Views[Near].Distance))Near=I;
        if(Near>=0){Look=Here-U(Views[Near].Position);RearOn=true;}
    }
    // Diagnostics (grep "[BotRelay]" / "[BotRearGuard]"): when the relay starts and why the rear guard does or does not.
    if(RearGuardRule(Level))
    {
        if(Relay!=B.RelayLogged)
        {
            B.RelayLogged=Relay;int32 CoveredViews=0;for(const auto& View:Views)CoveredViews+=View.CoveredByPartner;
            if(Relay)UE_LOG(LogTemp,Display,TEXT("[BotRelay] Survivor=%s Second=%.0f BotBuddy=%d ToBuddy=%.0f Views=%d Covered=%d"),*Spec.BotId.Left(8),Now,BotBuddy,ToBuddy,Views.Num(),CoveredViews);
        }
        if(RearOn!=B.RearGuardOn){B.RearGuardOn=RearOn;UE_LOG(LogTemp,Display,TEXT("[BotRearGuard] Survivor=%s %s Second=%.1f"),*Spec.BotId.Left(8),RearOn?TEXT("on"):TEXT("off"),Now);}
    }
    // Lower a working shutter behind it (user, 2026-11-27: bots use every player action). Just through an open one
    // with a mannequin it knows on the far side and no partner over there: once per pass, by level, it turns to the
    // shutter and after its reaction time lowers it like a player's F. Tell: the shutter noise. Weak spot: the beat
    // spent facing back. The helper beside a human never does (CanOperateShutters).
    if(ProjectBots::CanOperateShutters(Level)&&Now>=B.ShutterScanAt)
    {
        B.ShutterScanAt=Now+.3;
        AFireShutterActor* Near=nullptr;float NearD=300.f;
        for(TActorIterator<AFireShutterActor> It(World);It;++It)
        {
            if(!It->IsOperableShutter()||It->IsHeadingDown()||FMath::Abs(It->GetActorLocation().Z-Here.Z)>250.f)continue;
            const float D=FVector::Dist2D(It->GetActorLocation(),Here);if(D<NearD){Near=*It;NearD=D;}
        }
        if(!Near)B.ShutterRolled=nullptr; // A chosen shutter is kept below while it is still within reach.
        else
        {
            const FVector At=Near->GetActorLocation(),Normal=Near->GetActorForwardVector();const float Side=FVector::DotProduct(Here-At,Normal);
            bool Chaser=false;
            for(const auto& Threat:B.Threats)
                // A person remembers being chased for a while, even past the short threat memory (at least 8 s).
                if(Now-Threat.At<=FMath::Max(8.f,Level.Memory)&&FVector::DotProduct(Threat.Position-At,Normal)*Side<0&&FVector::Dist2D(Threat.Position,At)<2000.f){Chaser=true;break;}
            bool Stranded=false; // Never shut a partner (bot or human) out.
            for(const auto& Pair:GM->MatchPlayerRecords)
                if(const auto* Other=Pair.Value.SurvivorPawn.Get();Other&&Other!=Pawn&&!Other->IsGameOver()&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&
                    FVector::DotProduct(Other->GetActorLocation()-At,Normal)*Side<0&&FVector::Dist2D(Other->GetActorLocation(),At)<2500.f){Stranded=true;break;}
            // Diagnostics (grep "[BotShutterPass]"): once per shutter passed, what decided it.
            if(FMath::Abs(Side)>60.f&&B.ShutterLogged.Get()!=Near)
            {B.ShutterLogged=Near;UE_LOG(LogTemp,Display,TEXT("[BotShutterPass] Survivor=%s Chaser=%d Stranded=%d Threats=%d"),*Spec.BotId.Left(8),Chaser,Stranded,B.Threats.Num());}
            if(!Chaser||Stranded)B.ShutterToClose=nullptr;
            else if(FMath::Abs(Side)>60.f&&B.ShutterRolled.Get()!=Near)
            {
                B.ShutterRolled=Near;B.ShutterCloseSince=Now;
                B.ShutterToClose=B.Policy.Random()<ProjectBots::SurvivorShutterCloseChance(Level)?Near:nullptr;
            }
        }
    }
    if(auto* Closing=Cast<AFireShutterActor>(B.ShutterToClose.Get()))
    {
        // Out of arm's reach (a player has to be close to press F) or already coming down: let it go.
        if(Closing->IsHeadingDown()||!Closing->IsOperableShutter()||FVector::Dist2D(Closing->GetActorLocation(),Here)>400.f)B.ShutterToClose=nullptr;
        else
        {
            Look=Closing->GetActorLocation()-Pawn->GetPawnViewLocation();
            if(Now-B.ShutterCloseSince>=FMath::Max(.25f,Level.Reaction)&&Closing->ToggleByServer())
            {
                UE_LOG(LogTemp,Display,TEXT("[BotShutter] %s closed %s"),*GetNameSafe(Pawn),*GetNameSafe(Closing));B.ShutterToClose=nullptr;
            }
        }
    }
    if(!Look.IsNearlyZero()){const FRotator Facing=HumanLook(B,PC->GetControlRotation(),Look.Rotation(),Delta);PC->SetControlRotation(Facing);Pawn->SetActorRotation(FRotator(0,Facing.Yaw,0));}
    if(SelectedElevator&&Now>=B.CommandAt){B.CommandAt=Now+FMath::Max(.5f,B.Policy.Profile.Reaction);if(SelectedElevator->TryBotInteraction(Pawn))B.PressedAt=Now;}
}

void UProjectMatchBots::TickMannequin(AMultiplayTestPlayerController* PC,const FProjectMatchBotSpec& Spec,float Delta)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_BotMannequinTick); // 12-24 complexity tool
    using namespace ProjectBots;
    auto* GM=Mode();auto* World=GM->GetWorld();const double Now=World->GetTimeSeconds();TArray<AMannequinAICharacter*> Bodies;
    // Ablation 6 (measurement only, -BotSimAblate=Player): the bot plays no part. A body it may hold goes back to its default
    // AI controller and nothing is parked. In this game mode that controller runs no behaviour tree (AMannequinAIController::OnPossess);
    // the mode's own server state machine moves every body (the existing multiplayer AI, not an engine default AI; corrected 12-24).
    if(Ablated(Ablate::Player))
    {
        if(auto* Held=PC->GetViewedMannequin();Held&&Held->IsManualControlEnabled()){Held->SetManualControlEnabled(false);GM->QueueDefaultAIControllerRestore(Held);}
        if(auto* Old=Plays.Find(Spec.BotId)){for(const auto& Was:Old->Parked)if(AMannequinAICharacter* X=Was.Get())GM->AssignMannequinCommand(X,EMultiplayMannequinCommand::Patrol);Old->Parked.Reset();}
        static double NextLog=0;if(Now<NextLog-120.)NextLog=0; // A new match starts a new world clock.
        if(Now>=NextLog)
        {
            NextLog=Now+60.;int32 Count=0,Manual=0;FString Controller=TEXT("None");
            for(TActorIterator<AMannequinAICharacter> It(World);It;++It){++Count;Manual+=It->IsManualControlEnabled();if(const AController* C=It->GetController())Controller=C->GetClass()->GetName();}
            UE_LOG(LogTemp,Display,TEXT("[BotSim] AblatePlayer bodies=%d manual=%d controller=%s at=%.0f"),Count,Manual,*Controller,Now);
        }
        return;
    }
    for(TActorIterator<AMannequinAICharacter> It(World);It&&Bodies.Num()<10;++It)if(!It->IsHidden()&&(!GM->GetAffixRuntime()||GM->GetAffixRuntime()->CanCommand(*It)))Bodies.Add(*It); // C09: cracked bodies cannot be steered.
    // Today's form: a small swing inside the level's band (never reaching a neighbouring level).
    // One human with a bot partner, for the whole match (the records keep caught and escaped players; one who left
    // alive is out of the records or marked replaced, and its stand-in bot counts instead).
    bool SoloHuman=HumanTeamOverride();int32 SurvivorTotal=0,ActiveCount=0;
    CountMannequinOpponents(GM,SoloHuman,SurvivorTotal,ActiveCount);
    // Own value table against two humans and against one human with a bot partner.
    const Difficulty Level=Difficulty::For(Spec.Difficulty,ConditionOf(Spec),ReferenceStandIns()&&ParkOverride()>=0?BotTeam::ReferenceMannequin:SoloHuman?BotTeam::MannequinVsSolo:BotTeam::MannequinVsTwo);
    const float ReliefNow=MannequinRelief.Value(Now,Level);
    auto& Mine=Plays.FindOrAdd(Spec.BotId);LoadExperience(Mine,Spec,Level);auto& Dir=Mine.Director;Dir.Update(Level,Now,ReliefNow);
    // Play style decides how readily this bot reaches for each play; the Director still enforces level, tells and cooldowns.
    const uint8 StyleId=static_cast<uint8>(StyleFor(Persona::From(GetTypeHash(Spec.BotId)*2654435761u+1u),Spec.Role==TEXT("Mannequin")));
    // Endgame: only one survivor left in play -> commit to catching it.
    const float Urgency=EndgameUrgency(Level,SurvivorTotal,ActiveCount)*SoloEndgameScale(Level,SoloHuman);
    // Deeper floors: firmer judgement; part of it shows as steady pressure even before the endgame.
    const float Resolve=FloorResolve(Level,FloorDepth);
    float ExitThreat=MannequinExitThreat(Mine,Spec,Level,Now);
    // This match's plan: Blitz (converge, go straight in) or Shadow (posts, statues, creeping), committed by level
    // and by how well it suits this character.
    const MatchScript Script=ScriptOf();const bool Blitz=Script.Mannequin==MannequinPlan::Blitz;
    Persona Who=Persona::From(GetTypeHash(Spec.BotId)*2654435761u+1u);Who.PlayStyle=StyleId;
    const float PlanStrength=MatchScript::Commit(Level)*MatchScript::Fit(Who,Blitz);
    // Stalemate: stop waiting it out (see the body settling and waiting-play endings below).
    const bool Stalled=IsStalled(Level,Now);
    // Countdowns from the mannequin side (user, 2026-11-28), heeded from the warning on: a shift stops survivors
    // running, a rush and each closing stage speed the bodies up -> press harder. Tell: the bodies push in right as
    // the notice shows; weak spot: they come in straighter, easier to stare down or bait.
    bool Forecast[4];
    ReadForecasts(GM->GetAffixRuntime(),Mine.ForecastWas,Mine.ForecastHeed,AffixCareChance(Level),[]{return FMath::FRand();},TEXT("Mannequin"),Spec.BotId,Forecast);
    const float ForecastDrive=FMath::Max3(Forecast[0]&&Mine.ForecastHeed[0]?.4f:0.f,Forecast[1]&&Mine.ForecastHeed[1]?.2f:0.f,
        Forecast[3]&&Mine.ForecastHeed[3]&&GM->GetAffixRuntime()?.1f*GM->GetAffixRuntime()->GetClosingStage():0.f);
    GuardWorkingEscalator(PC,Mine,Spec,GM,World,Level,Now);
    const float Drive=FMath::Max3(FMath::Max3(Urgency,.3f*Resolve,.6f*ExitThreat),FMath::Max(Blitz?.1f*PlanStrength:0.f,Stalled?.6f:0.f),ForecastDrive);
    // Self-made combos add eagerness for the learned follow-up right after its opener.
    // In the endgame the direct plays come first; waiting plays less.
    // The pushes scale the style's own preference (multiplied, not added), so a disliked play stays disliked.
    auto Want=[&](Play Kind){return FMath::FRand()<PlayAffinity(StyleId,Kind)*(1.f+
        (Kind==Play::Herding||Kind==Play::ExitAmbush?.4f*FMath::Max(Urgency,ExitThreat):
         Kind==Play::Pincer||Kind==Play::CoverBreak||Kind==Play::StepApproach?.4f*Urgency:
         Kind==Play::StillAmbush||Kind==Play::FakeRetreat||Kind==Play::ExitSweep?-.3f*Urgency:0.f))*
        PlanAffinity(Script,true,Kind,PlanStrength)+Mine.Combos.FollowUp(Kind,Now,Level);};
    auto IsParked=[&](const AMannequinAICharacter* X){return Mine.Parked.ContainsByPredicate([X](const TWeakObjectPtr<AMannequinAICharacter>& W){return W.Get()==X;});};
    struct FSurvivorView{APlayerCharacter* Pawn;AMultiplayTestPlayerController* Controller;};
    TArray<FSurvivorView,TInlineAllocator<4>> Survivors;
    for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active)
        if(auto* Survivor=Pair.Value.SurvivorPawn.Get();Survivor&&!Survivor->IsAwaitingMultiplayerRescue())Survivors.Add({Survivor,Pair.Key.Get()}); // Not one held in the cell.
    // Who is freezing a mannequin close to another survivor, i.e. covering an ally (the game's closest thing to a rescue).
    if(Level.Level>=3&&Now>=CoverScanAt)
    {
        CoverScanAt=Now+.3;CoveringSurvivors.Reset();
        for(const auto& S:Survivors)if(S.Controller)for(auto* X:Bodies)if(GM->CanSurvivorSeeMannequin(S.Controller,X))
        {
            bool Ally=false;for(const auto& Other:Survivors)Ally|=Other.Pawn!=S.Pawn&&FVector::Dist2D(Other.Pawn->GetActorLocation(),X->GetActorLocation())<900.f;
            if(Ally){CoveringSurvivors.Add(S.Pawn);break;}
        }
    }
    for(auto* Body:Bodies)
    {
        auto& B=Brains.FindOrAdd(Body);InitializeBrain(B,Spec,Body->GetUniqueID());
        if(Now>=B.ConditionAt){B.ConditionAt=Now+5;B.Policy.Profile=Level;}
        if(Now<B.SenseAt)continue;B.SenseAt=Now+.2;
        // Several survivors detected: who to go for depends on level (ChooseTarget). Retargeting is
        // re-judged about once a second, so even an indecisive beginner does not jitter every frame.
        TargetCandidate Candidates[4];APlayerCharacter* Pawns[4]={};int32 Count=0,Kept=-1;
        for(const auto& S:Survivors)if(Count<4&&((GM->CanMannequinDetectSurvivor(Body,S.Pawn)&&
            FVector::DistSquared(Body->GetActorLocation(),S.Pawn->GetActorLocation())<FMath::Square(SightRangeTo(World,S.Pawn))) // dark: closer
            // Affix/item tells a mannequin player sees (user, 2026-11-27): a survivor's glow (lit face, red light,
            // grey breath) or a world pulse at its feet (dust, exit alarm) seen by this body gives it away.
            ||[&]{const bool Glow=NoticesGlow(Body,S.Pawn,S.Pawn->GetAffixCue()),Puff=!Glow&&PulseGivesAway(GM,Body,S.Pawn);
                // Diagnostics (grep "[BotTell]"): a survivor given away only by a tell, at most every 5 s per body.
                if((Glow||Puff)&&Now>=B.TellLogAt&&!GM->CanMannequinDetectSurvivor(Body,S.Pawn))
                {B.TellLogAt=Now+5;UE_LOG(LogTemp,Display,TEXT("[BotTell] Mannequin %s body=%s"),Glow?TEXT("glow"):TEXT("pulse"),*GetNameSafe(Body));}
                return Glow||Puff;}()))
        {
            auto& Candidate=Candidates[Count];
            Candidate.Distance=FVector::Dist(Body->GetActorLocation(),S.Pawn->GetActorLocation());
            Candidate.Stamina=S.Pawn->GetCurrentStamina()/FMath::Max(1.f,S.Pawn->GetMaxStamina());
            float Nearest=MAX_flt;
            for(const auto& Other:Survivors)if(Other.Pawn!=S.Pawn)Nearest=FMath::Min(Nearest,FVector::Dist2D(Other.Pawn->GetActorLocation(),S.Pawn->GetActorLocation()));
            Candidate.Isolated=Nearest>900.f;Candidate.Covering=CoveringSurvivors.Contains(S.Pawn);Candidate.Current=B.Target.Get()==S.Pawn;
            if(Candidate.Current)Kept=Count;
            Pawns[Count++]=S.Pawn;
        }
        APlayerCharacter* Target=nullptr;
        if(Count>0)
        {
            if(Kept>=0&&Now<B.RetargetAt)Target=Pawns[Kept];
            else{const int32 Pick=ChooseTarget(B.Policy.Profile,Candidates,Count,B.Policy.Random());Target=Pick>=0?Pawns[Pick]:nullptr;B.RetargetAt=Now+.8+.8*B.Policy.Random();}
        }
        Sense(Body,Target,1,B,Target!=nullptr);
        // The mannequin player's own shutter rule (same as a human's F): only the body it views, a working shutter right in
        // front, and the survivor it is after on the far side. The bodies' AI never does this by itself.
        if(Body==PC->GetViewedMannequin()&&B.Target.IsValid()&&Now-B.SeenAt<=B.Policy.Profile.Memory&&Now>=B.ShutterAt)
        {
            const AFireShutterActor* Shutter=GM->FindMannequinShutter(Body);
            bool Across=false;
            if(Shutter&&Shutter->IsHeadingDown())
            {
                const FVector At=Shutter->GetActorLocation(),Normal=Shutter->GetActorForwardVector();
                Across=FVector::DotProduct(Body->GetActorLocation()-At,Normal)*FVector::DotProduct(B.Known-At,Normal)<0;
            }
            if(!Across)B.ShutterSince=-1;
            else if(B.ShutterSince<0)B.ShutterSince=Now;
            else if(Now-B.ShutterSince>=B.Policy.Profile.Reaction&&GM->TryMannequinShutter(PC)){B.ShutterAt=Now+2.;B.ShutterSince=-1;}
        }
        // Lowering one (user, 2026-11-27: bots use every player action; the same F rule as the open above): the viewed
        // body faces an open working shutter and the survivor it is after runs for it on this side -> once per pass,
        // by level, it shuts the way after its reaction time. Tell: the shutter noise. Weak spot: its own bodies
        // cannot path through a lowered shutter either.
        if(Body==PC->GetViewedMannequin()&&B.Target.IsValid()&&Now-B.SeenAt<=B.Policy.Profile.Memory&&Now>=B.ShutterAt)
        {
            const AFireShutterActor* Shutter=GM->FindMannequinShutter(Body);
            const auto* Runner=Cast<APlayerCharacter>(B.Target.Get());
            bool Cut=false;
            // Diagnostics (grep "[BotShutterReach]"): once per shutter in reach of the viewed body while it hunts.
            if(Shutter&&B.ShutterLogged.Get()!=Shutter)
            {
                B.ShutterLogged=const_cast<AFireShutterActor*>(Shutter);
                UE_LOG(LogTemp,Display,TEXT("[BotShutterReach] Body=%s Down=%d RunnerDist=%.0f Toward=%.2f"),*GetNameSafe(Body),Shutter->IsHeadingDown(),
                    FVector::Dist2D(B.Known,Shutter->GetActorLocation()),Runner?FVector::DotProduct(Runner->GetVelocity().GetSafeNormal2D(),(Shutter->GetActorLocation()-B.Known).GetSafeNormal2D()):-9.f);
            }
            if(Shutter&&!Shutter->IsHeadingDown()&&Shutter->IsOperableShutter()&&Runner)
            {
                // The runner heads for this shutter from either side: lowered, it has to stop and raise it (or go round).
                const FVector At=Shutter->GetActorLocation();
                const FVector ToShutter=(At-B.Known).GetSafeNormal2D();
                Cut=FVector::Dist2D(B.Known,At)<800.f&&FVector::DotProduct(Runner->GetVelocity().GetSafeNormal2D(),ToShutter)>.5f;
            }
            // Roll once per shutter the first time the runner heads for it; a yes is kept while that shutter stays in
            // reach (a one-tick wobble in the runner's heading must not cancel it), and fires after the reaction time.
            if(!Shutter||Shutter->IsHeadingDown()){B.ShutterToClose=nullptr;}
            else if(Cut&&B.ShutterRolled.Get()!=Shutter)
            {
                B.ShutterRolled=const_cast<AFireShutterActor*>(Shutter);
                if(B.Policy.Random()<ProjectBots::MannequinShutterCloseChance(Level)){B.ShutterToClose=B.ShutterRolled;B.ShutterCloseSince=Now;}
            }
            if(B.ShutterToClose.Get()==Shutter&&Shutter&&Now-B.ShutterCloseSince>=B.Policy.Profile.Reaction&&GM->TryMannequinShutter(PC))
            {UE_LOG(LogTemp,Display,TEXT("[BotShutter] %s lowered %s"),*GetNameSafe(Body),*GetNameSafe(Shutter));B.ShutterAt=Now+2.;B.ShutterToClose=nullptr;}
        }
        if(!B.Visible&&B.Policy.Random()<B.Policy.Profile.Sharing)
            for(const auto& Entry:Shared.Entries)if(Entry.Seen.Team==1&&Entry.Seen.Target&&Entry.Seen.At>=0&&Now-Entry.Seen.At<=B.Policy.Profile.Memory)
                for(const auto& Pair:GM->MatchPlayerRecords)if(auto* Known=Pair.Value.SurvivorPawn.Get();Known&&Known->GetUniqueID()==Entry.Seen.Target)
                {if(B.Target.Get()!=Known||Now-B.SeenAt>B.Policy.Profile.Memory)B.ReactAt=Now+B.Policy.Profile.Reaction;B.Target=Known;B.Known=U(Entry.Seen.Position);B.SeenAt=Entry.Seen.At;break;}
    }
    auto* Body=PC->GetViewedMannequin();
    // Gaze relay (3+): the watched body is frozen; after a readable beat an unwatched body nearer the watcher takes over.
    if(Body&&Body->IsFrozenBySurvivorVision())
    {
        auto& Watched=Brains.FindOrAdd(Body);if(Watched.FrozenSince<0)Watched.FrozenSince=Now;
        if(Now-Watched.FrozenSince>.5&&Dir.Ready(Play::GazeRelay,Level,Now))
        {
            AMannequinAICharacter* Relay=nullptr;float Best=1600.f;
            for(const auto& S:Survivors)if(S.Controller&&GM->CanSurvivorSeeMannequin(S.Controller,Body))
                for(auto* X:Bodies)if(X!=Body&&!X->IsFrozenBySurvivorVision())
                {const float D=FVector::Dist2D(X->GetActorLocation(),S.Pawn->GetActorLocation());if(D<Best){Best=D;Relay=X;}}
            if(Relay&&Want(Play::GazeRelay)&&Dir.Start(Play::GazeRelay,Level,Now,ReliefNow))Mine.Helper=Relay;
        }
    }
    else if(Body)if(auto* Free=Brains.Find(Body))Free->FrozenSince=-1;
    if(Dir.Executing(Play::GazeRelay,Now))
        if(auto* Relay=Cast<AMannequinAICharacter>(Mine.Helper.Get());Relay&&Relay!=Body&&!Relay->IsFrozenBySurvivorVision())
        {
            // Team knowledge: the frozen body saw its watcher; the relay body acts on that shared sighting.
            TWeakObjectPtr<AActor> Seen;FVector SeenAt=FVector::ZeroVector;double SeenTime=-100;
            if(const auto* Watched=Body?Brains.Find(Body):nullptr){Seen=Watched->Target;SeenAt=Watched->Known;SeenTime=Watched->SeenAt;}
            if(Body){Body->SetManualControlEnabled(false);GM->QueueDefaultAIControllerRestore(Body);}
            GM->TryPossessMannequin(PC,Relay->GetControlSlot());Body=PC->GetViewedMannequin();Mine.Helper.Reset();
            SwitchBodyAt=Now+Info(Play::GazeRelay).Duration;
            if(Body&&Seen.IsValid()){auto& Next=Brains.FindOrAdd(Body);InitializeBrain(Next,Spec,Body->GetUniqueID());Next.Target=Seen;Next.Known=SeenAt;Next.SeenAt=SeenTime;Next.ReactAt=Now;}
        }
    // Held frozen for a while: a person switches to a body that can move (sooner at higher level).
    const auto* Held=Body?Brains.Find(Body):nullptr;
    const bool StuckFrozen=Body&&Body->IsFrozenBySurvivorVision()&&Held&&Held->FrozenSince>=0&&Now-Held->FrozenSince>4.0-3.0*Level.Skill;
    SendFreeMannequinIn(Body,Bodies,Held,Mine,GM,Level,Now,StuckFrozen,Blitz,PlanStrength,IsParked);
    AMannequinAICharacter* Settle=ChooseStalemateSettleBody(Body,Bodies,Mine,GM,Now,Stalled,IsParked);
    // A02: a body glowing hot is handed off before it overheats (higher levels read their own heat earlier).
    if(Body&&GM->HasAffixRule(TEXT("A02"))&&Body->GetAffixHeat()>.85f-.25f*Level.Skill&&!Dir.BodyBusy())SwitchBodyAt=FMath::Min(SwitchBodyAt,Now);
    // Move off the current body only when it is held or its turn is up, so settling does not flicker either.
    const bool SettleSwitch=Settle&&Settle!=Body&&!Dir.BodyBusy()&&(!Body||Body->IsFrozenBySurvivorVision()||Now>=SwitchBodyAt);
    if(!Body||(Now>=SwitchBodyAt&&!Dir.BodyBusy()&&!Stalled)||(StuckFrozen&&!Dir.BodyBusy()&&!Stalled)||SettleSwitch)
    {
        AMannequinAICharacter* Pick=SettleSwitch?Settle:nullptr;float Total=0;
        if(!Pick)for(auto* Candidate:Bodies)
        {
            if(StuckFrozen&&Candidate==Body)continue; // Leave the held body.
            const auto& Other=Brains.FindChecked(Candidate);float Weight=(Candidate->IsFrozenBySurvivorVision()?.1f:.5f)+(Other.Target.IsValid()&&Now-Other.SeenAt<=Other.Policy.Profile.Memory?1.5f:0);
            if(Weight<=0)continue;Total+=Weight;if(FMath::FRandRange(0,Total)<Weight)Pick=Candidate;
        }
        if(Pick&&Pick!=Body)
        {if(Body){Body->SetManualControlEnabled(false);GM->QueueDefaultAIControllerRestore(Body);}GM->TryPossessMannequin(PC,Pick->GetControlSlot());Body=PC->GetViewedMannequin();}
        // A person stays absorbed in a body that is on someone's trail; patient characters stay longer.
        const auto* Focus=Body?Brains.Find(Body):nullptr;
        const bool Hunting=Focus&&Focus->Target.IsValid()&&Now-Focus->SeenAt<=Focus->Policy.Profile.Memory;
        SwitchBodyAt=Now+Level.Reaction*FMath::FRandRange(2.f,4.f)*(Hunting?1.f+Focus->Policy.Character.Patience:1.f);
    }
    if(!Body)return;
    ReviewParkedBodies(Body,Bodies,Mine,GM,Level,Now,Urgency,SoloHuman);
    LogMannequinStall(Body,Bodies,Mine,Dir,Spec,Level,Script,Now,Stalled,Settle);
    TrackMannequinExitsAndCombos(Body,Bodies,Mine,Spec,Level,Now);
    // The viewed body can be outside Bodies (hidden or past the 10-body cap): never assert on it.
    auto& B=Brains.FindOrAdd(Body);InitializeBrain(B,Spec,Body->GetUniqueID());B.Policy.Relief=ReliefNow;
    auto C=Context(B,true,Body->GetUniqueID());C.Frozen=Body->IsFrozenBySurvivorVision();C.HasAlly=Bodies.Num()>1;
    if(C.Visible||C.Remembered)C.Range=FMath::Clamp(FVector::Dist2D(Body->GetActorLocation(),B.Known)/2400.f,0.f,1.f);
    {
        // Habit reading (turn bias, escape side) is only exploited inside a telegraphed HabitFlank window.
        const auto Seen=B.Policy.Perceived(C.Opponent,C.MatchSeconds);
        if((C.Visible||C.Remembered)&&(FMath::Abs(Seen.LeftBias)>.3f||Seen.EscapeConfidence>.4f)){if(Want(Play::HabitFlank)&&Dir.Start(Play::HabitFlank,Level,Now,ReliefNow))++SideOf(true).HabitFlank;}
        if(!Dir.Executing(Play::HabitFlank,Now)){C.Opponent.LeftBias=0;C.Opponent.EscapeSide=0;C.Opponent.EscapeConfidence=0;}
    }
    // Frustration shows as rushing in; it builds while the body is held frozen and when the prey slips away.
    Mine.Mood.Decay(Now);
    // Blitz's weak spot: it boils over sooner when held (frustration builds faster), which makes it easier to bait.
    if(C.Frozen&&B.FrozenSince>=0&&Now-B.FrozenSince>2.){Mine.Mood.Frustrate(Now,.08f*Delta*(Blitz?1.f+.8f*PlanStrength:1.f));B.LongFreezeAt=Now;}
    B.Policy.Tilt=Mine.Mood.Tilt(Level,B.Policy.Character);B.Policy.Urgency=Drive;B.Policy.Resolve=Resolve;
    B.Policy.Stealth=Blitz||Stalled?0.f:PlanStrength;
    const auto Tactic=B.Policy.Tick(C,Now).Tactic;NoteTactic(true,Body->GetUniqueID(),static_cast<uint8>(Tactic));
    UE_VLOG(Body, LogProjectBotDecision, Log, TEXT("Mannequin tactic=%d visible=%d remembered=%d frozen=%d level=%d"),
        static_cast<int32>(Tactic), C.Visible, C.Remembered, C.Frozen, B.Policy.Profile.Level);
    UE_CVLOG_LOCATION(C.Visible||C.Remembered, Body, LogProjectBotDecision, Log, B.Known, 20.f, FColor::Yellow, TEXT("Observed or remembered opponent"));
    auto* AI=Cast<AAIController>(Body->GetController());if(!AI)return;
    if(C.Frozen){AI->StopMovement();Body->GetCharacterMovement()->StopMovementImmediately();Body->ConsumeMovementInputVector();return;}
    const bool Knows=C.Visible||C.Remembered;
    const auto& Quirks=B.Policy.Character;const float Mistake=MistakeScale(B.Policy.Profile);
    // Lost the survivor: go check where it was heading, as a person would. Flustered players
    // (more often at low levels) guess the wrong side of the corner.
    if(B.HadKnowledge&&!Knows&&B.Target.IsValid())
    {
        FVector Heading=FVector::ZeroVector;
        if(const auto* Entry=Shared.Find(1,B.Target->GetUniqueID(),Now,8.f,Body->GetUniqueID()))Heading=U(Entry->Seen.Velocity);
        FVector Guess=Heading.GetSafeNormal2D()*FMath::Min(Heading.Size2D()*1.2f,600.f);
        if(B.Policy.Random()<.45f*Mistake)Guess=Guess.RotateAngleAxis(B.Policy.Random()<.5f?-70.f:70.f,FVector::UpVector);
        B.LostCheck=B.Known+Guess;B.LostCheckUntil=Now+3.f+2.f*Quirks.Curiosity;
        Mine.Mood.Frustrate(Now,.3f); // "Where did it go?"
    }
    NoteKnowledge(true,Body->GetUniqueID(),B.HadKnowledge,Knows,Now);B.HadKnowledge=Knows;
    // Hearing: footsteps reveal roughly where a survivor is (running carries far, walking barely).
    if(!Knows&&Now>=B.HearAt)
    {
        B.HearAt=Now+.25;
        for(const auto& S:Survivors){FVector Heard;if(Hear(Body,S.Pawn,Mistake,Heard)){if(Want(Play::Listen)&&Dir.Start(Play::Listen,Level,Now,ReliefNow)){Mine.Point=Heard;B.CommandAt=Now;}break;}}
    }
    APlayerCharacter* Prey=Cast<APlayerCharacter>(B.Target.Get());
    if(Now>=B.PlayCheckAt&&!Dir.BodyBusy())
    {
        B.PlayCheckAt=Now+.5;
        if(B.Policy.Random()<.3f+.4f*Level.Skill)
        {
            auto NearestHelper=[&](const FVector& At,float Range)->AMannequinAICharacter*
            {
                AMannequinAICharacter* Found=nullptr;float Best=Range;
                // Parked bodies stay out of plays (a pincer used to wake one, and parking never re-held it).
                for(auto* X:Bodies)if(X!=Body&&!X->IsFrozenBySurvivorVision()&&!IsParked(X)){const float D=FVector::Dist2D(X->GetActorLocation(),At);if(D<Best){Best=D;Found=X;}}
                return Found;
            };
            bool Started=false;
            // Cover break (3+): go for the survivor who is freezing a mannequin to protect an ally.
            for(const auto& S:Survivors)if(!Started&&CoveringSurvivors.Contains(S.Pawn))
                if(const auto* Entry=Shared.Find(1,S.Pawn->GetUniqueID(),Now,B.Policy.Profile.Memory,Body->GetUniqueID()))
                    if(Want(Play::CoverBreak)&&Dir.Start(Play::CoverBreak,Level,Now,ReliefNow)){Mine.Subject=S.Pawn;Mine.Point=U(Entry->Seen.Position);Started=true;}
            if(!Started&&Knows&&Prey&&B.Visible)
            {
                const FVector ToBody=Body->GetActorLocation()-B.Known;const float Distance=ToBody.Size2D();const FVector Velocity=Prey->GetVelocity();
                // Still ambush (4+): a survivor walking toward this unwatched body -> stand like a display piece.
                if(Velocity.Size2D()>100.f&&FVector::DotProduct(Velocity.GetSafeNormal2D(),ToBody.GetSafeNormal2D())>.5f&&Distance>500.f&&Distance<1600.f)
                    Started=Want(Play::StillAmbush)&&Dir.Start(Play::StillAmbush,Level,Now,ReliefNow);
                // Pincer (3+): another body is near the survivor; the controlled one closes from the far side.
                if(!Started)if(auto* Helper=NearestHelper(B.Known,1600.f);Helper&&Distance<2000.f&&Want(Play::Pincer)&&Dir.Start(Play::Pincer,Level,Now,ReliefNow))
                {Mine.Helper=Helper;GM->AssignMannequinCommand(Helper,EMultiplayMannequinCommand::Patrol);Started=true;}
                // Decoy body (4+): the lure now pays off - the exposed body holds the gaze while another moves in.
                if(!Started&&Tactic==Action::Lure)if(auto* Helper=NearestHelper(B.Known,2200.f);Helper&&Want(Play::DecoyBody)&&Dir.Start(Play::DecoyBody,Level,Now,ReliefNow))
                {Mine.Helper=Helper;Started=true;}
                // Feint flank (5): first steps go to the other side.
                if(!Started&&(Tactic==Action::FlankLeft||Tactic==Action::FlankRight)&&Want(Play::FeintFlank)&&Dir.Start(Play::FeintFlank,Level,Now,ReliefNow)){Mine.Side=Tactic;Started=true;}
                // Step approach (2+): at mid range, creep in short bursts while unwatched.
                if(!Started&&Distance>600.f&&Distance<2000.f&&Want(Play::StepApproach)&&Dir.Start(Play::StepApproach,Level,Now,ReliefNow))
                {Mine.Stepping=false;Mine.StepUntil=0;Started=true;}
                // Fake retreat (4+): just released from a long stare -> back off in plain view, then turn and charge.
                if(!Started&&Now-B.LongFreezeAt<1.5&&Distance<1600.f&&Want(Play::FakeRetreat)&&Dir.Start(Play::FakeRetreat,Level,Now,ReliefNow))
                {Mine.Point=Body->GetActorLocation()+ToBody.GetSafeNormal2D()*450.f*Mine.Tuning.ReachScale(Play::FakeRetreat);Started=true;}
                // Herding (3+): the survivor is making for a known exit -> cut across between it and the exit.
                if(!Started&&Distance>700.f&&Distance<2200.f&&Velocity.Size2D()>100.f)
                    if(AActor* Exit=NearestKnownExit(Mine,Spec,B.Known,Level))
                    {
                        const FVector ToExit=Exit->GetActorLocation()-B.Known;
                        if(ToExit.Size2D()<2500.f&&FVector::DotProduct(Velocity.GetSafeNormal2D(),ToExit.GetSafeNormal2D())>.4f&&Want(Play::Herding)&&Dir.Start(Play::Herding,Level,Now,ReliefNow))
                        {Mine.Objective=Exit;Started=true;}
                    }
            }
            // Search sweep (2+): lost the survivor a moment ago -> search the area around the last sighting, point by point.
            if(!Started&&!Knows&&B.SeenAt>0&&Now-B.SeenAt>3.&&Now-B.SeenAt<20.&&Want(Play::SearchSweep)&&Dir.Start(Play::SearchSweep,Level,Now,ReliefNow))
            {Mine.Point=B.Known;Mine.Sweep=0;Mine.StepUntil=0;Started=true;}
            // Exit ambush (2+): lost everyone -> wait by the exit nearest the last sighting.
            // Master also cuts off a survivor seen running toward an exit.
            if(!Started&&!Survivors.IsEmpty()&&B.SeenAt>0)
            {
                // Only an exit this mannequin player has found can be guarded.
                AActor* Exit=NearestKnownExit(Mine,Spec,B.Known,Level);
                const bool Lost=!Knows&&Now-B.SeenAt>8.;bool Cut=false;
                if(Exit&&Prey&&B.Visible&&Level.Level>=5)
                {
                    const FVector ToExit=Exit->GetActorLocation()-B.Known,Velocity=Prey->GetVelocity();
                    Cut=Velocity.Size2D()>150.f&&FVector::DotProduct(Velocity.GetSafeNormal2D(),ToExit.GetSafeNormal2D())>.6f&&ToExit.Size2D()<2500.f;
                }
                if(Exit&&(Lost||Cut)&&Want(Play::ExitAmbush)&&Dir.Start(Play::ExitAmbush,Level,Now,ReliefNow)){Mine.Objective=Exit;Mine.Point=FVector::ZeroVector;Started=true;}
            }
            // Quiet plan: with nobody in sight (yet), post at a known exit early rather than wait to lose someone.
            if(!Started&&!Blitz&&!Knows&&(B.SeenAt<=0||Now-B.SeenAt>4.))
                if(AActor* Exit=NearestKnownExit(Mine,Spec,Body->GetActorLocation(),Level);Exit&&Want(Play::ExitAmbush)&&Dir.Start(Play::ExitAmbush,Level,Now,ReliefNow))
                {Mine.Objective=Exit;Mine.Point=FVector::ZeroVector;Started=true;}
            // Exit sweep (3+): lost for a while and knows two or more exits -> walk a round between them.
            if(!Started&&!Knows&&B.SeenAt>0&&Now-B.SeenAt>12.)
            {
                int32 KnownCount=0;for(const auto& Entry:Objectives)KnownCount+=Entry.IsValid()&&KnowsExit(Mine,Spec,Entry.Get(),Level);
                if(KnownCount>=2&&Want(Play::ExitSweep)&&Dir.Start(Play::ExitSweep,Level,Now,ReliefNow)){Mine.Sweep=0;Mine.StepUntil=0;Started=true;}
            }
            if(Started)B.CommandAt=Now;
        }
    }
    // Plays end when their premise is gone.
    if(Knows&&Dir.Active(Play::Listen))Dir.Finish(Play::Listen,Level,Now,ReliefNow);
    if(Dir.Active(Play::CoverBreak))if(auto* Subject=Cast<APlayerCharacter>(Mine.Subject.Get());!Subject||Subject->IsGameOver())Dir.Finish(Play::CoverBreak,Level,Now,ReliefNow);
    if(!Knows)for(Play Kind:{Play::Pincer,Play::StillAmbush,Play::DecoyBody,Play::FeintFlank,Play::StepApproach,Play::Herding,Play::FakeRetreat})if(Dir.Active(Kind))Dir.Finish(Kind,Level,Now,ReliefNow);
    if(Knows)for(Play Kind:{Play::SearchSweep,Play::ExitSweep})if(Dir.Active(Kind))Dir.Finish(Kind,Level,Now,ReliefNow); // Found someone: chase instead.
    // Stalemate: waiting plays end; the hunt goes on.
    if(Stalled)for(Play Kind:{Play::ExitAmbush,Play::StillAmbush,Play::ExitSweep})if(Dir.Active(Kind))Dir.Finish(Kind,Level,Now,ReliefNow);
    if(Dir.Active(Play::FeintFlank)&&Tactic!=Action::FlankLeft&&Tactic!=Action::FlankRight)Dir.Finish(Play::FeintFlank,Level,Now,ReliefNow);
    if(Dir.Active(Play::ExitAmbush)&&B.Visible&&FVector::Dist2D(Body->GetActorLocation(),B.Known)<1200.f)Dir.Finish(Play::ExitAmbush,Level,Now,ReliefNow);
    const bool PlayControl=Dir.BodyBusy()&&!Dir.Active(Play::GazeRelay);
    FVector Spot=FVector::ZeroVector;bool HuntSpot=false;
    const bool LostCheck=!PlayControl&&!Knows&&Tactic==Action::Search&&Now<B.LostCheckUntil;
    if(LostCheck){Spot=B.LostCheck;HuntSpot=true;}
    // Expert/master, once unlocked by match progress: search where this survivor was actually seen resting.
    else if(!PlayControl&&!Knows&&Tactic==Action::Search&&Now>=B.SpotIgnoreUntil&&B.Policy.Profile.AllowsDeception())
        if(const auto* Habits=Shared.FindHabits(1,B.Target.IsValid()?B.Target->GetUniqueID():0,Body->GetUniqueID()))
            if(const auto Seen=B.Policy.Perceived(Habits->Read(Now),C.MatchSeconds);Seen.RestConfidence>.4f){Spot=U(Seen.RestSpot);HuntSpot=true;++SideOf(true).RestHunt;}
    if(Now>=B.CommandAt)
    {
        B.CommandAt=Now+B.Policy.Profile.Reaction*FMath::FRandRange(1.5f,3.f);
        if(Tactic==Action::Search&&!HuntSpot&&!PlayControl){Body->SetManualControlEnabled(false);GM->TryIssueMannequinCommand(PC,EMultiplayMannequinCommand::Patrol);B.Path.Reset();}
        else
        {
            AI->StopMovement();
            // Commands are committed while AI-owned, then the server adapter supplies movement.
            Body->SetManualControlEnabled(false);
            GM->TryIssueMannequinCommand(PC,Tactic==Action::Observe&&!PlayControl?EMultiplayMannequinCommand::ChaseInDetectionRange:EMultiplayMannequinCommand::Patrol);
            Body->SetManualControlEnabled(true);
        }
        // In the endgame the other bodies are pulled in on the hunt more often.
        if((Tactic==Action::Cover||Tactic==Action::Regroup||Urgency>0)&&B.Policy.Random()<B.Policy.Profile.Coordination*(1+Urgency))
        {
            for(auto* Other:Bodies)if(Other!=Body&&!IsParked(Other)){GM->AssignMannequinCommand(Other,EMultiplayMannequinCommand::FollowMannequinPlayer);break;}
        }
        else if(Tactic==Action::Search&&B.Policy.Random()<.2f)GM->TryResetFollowingMannequins(PC);
        if(B.Policy.Random()<.025f)GM->ToggleMannequinCatchDamage(PC);
    }
    if(!Body->IsManualControlEnabled()||!(Knows||HuntSpot||PlayControl))return;
    GM->MaintainMannequinFloorSafety(Body);
    // Tells: listening, pincer, cover break, still ambush and habit reading all start with a visible stop and a turn of the head.
    auto FaceAndHold=[&](const FVector& At)
    {
        AI->StopMovement();Body->GetCharacterMovement()->StopMovementImmediately();
        const FRotator Look=HumanLook(B,Body->GetActorRotation(),(At-Body->GetActorLocation()).Rotation(),Delta);Body->SetActorRotation(FRotator(0,Look.Yaw,0));
    };
    if(Dir.Active(Play::Listen))
    {
        if(Dir.Signalling(Play::Listen,Now)){FaceAndHold(Mine.Point);return;}
        if(!Move(Body,B,Mine.Point,Delta,true,true)||FVector::DistSquared2D(Body->GetActorLocation(),Mine.Point)<FMath::Square(200.f))Dir.Finish(Play::Listen,Level,Now,ReliefNow);
        return;
    }
    if(Dir.Active(Play::ExitAmbush))
    {
        AActor* Exit=Mine.Objective.Get();if(!Exit){Dir.Finish(Play::ExitAmbush,Level,Now,ReliefNow);return;}
        const FVector ExitAt=Exit->GetActorLocation();
        if(Mine.Point.IsZero())
        {FVector Point;if(ChooseTacticPoint(Body,B,Action::Hold,true,450.f*Mine.Tuning.ReachScale(Play::ExitAmbush),Point,&ExitAt,nullptr,false,200))Mine.Point=Point;else{Dir.Finish(Play::ExitAmbush,Level,Now,ReliefNow);return;}}
        // Walks there (footsteps are the tell), then waits by the exit facing it.
        if(FVector::DistSquared2D(Body->GetActorLocation(),Mine.Point)>FMath::Square(150.f)){if(!Move(Body,B,Mine.Point,Delta))Dir.Finish(Play::ExitAmbush,Level,Now,ReliefNow);}
        else FaceAndHold(ExitAt);
        return;
    }
    if(Dir.Active(Play::SearchSweep))
    {
        // Tell: stands listening where the survivor vanished. Then visits points around it, pausing at each.
        if(Dir.Signalling(Play::SearchSweep,Now)){FaceAndHold(Mine.Point);return;}
        const FVector Around=Mine.Point+FVector(550.f*Mine.Tuning.ReachScale(Play::SearchSweep),0,0).RotateAngleAxis(120.f*Mine.Sweep+static_cast<float>(GetTypeHash(Spec.BotId)%120u),FVector::UpVector);
        if(Now<Mine.StepUntil){FaceAndHold(Around+(Around-Mine.Point));return;}
        if(!Move(Body,B,Around,Delta,true,true)||FVector::DistSquared2D(Body->GetActorLocation(),Around)<FMath::Square(180.f))
        {++Mine.Sweep;Mine.StepUntil=Now+.6+.6*FMath::FRand();}
        return;
    }
    if(Dir.Active(Play::ExitSweep))
    {
        // A round between the exits it knows: walks to one (footsteps), looks it over, moves on.
        TArray<AActor*,TInlineAllocator<8>> Known;
        for(const auto& Entry:Objectives)if(AActor* Objective=Entry.Get())if(KnowsExit(Mine,Spec,Objective,Level))Known.Add(Objective);
        if(Known.Num()<2){Dir.Finish(Play::ExitSweep,Level,Now,ReliefNow);return;}
        const FVector ExitAt=Known[Mine.Sweep%Known.Num()]->GetActorLocation();
        if(Dir.Signalling(Play::ExitSweep,Now)||Now<Mine.StepUntil){FaceAndHold(ExitAt);return;}
        if(!Move(Body,B,ExitAt,Delta)||FVector::DistSquared2D(Body->GetActorLocation(),ExitAt)<FMath::Square(300.f))
        {++Mine.Sweep;Mine.StepUntil=Now+.8+.8*FMath::FRand();}
        return;
    }
    if(HuntSpot)
    {
        constexpr uint8 HuntingSpot=254; // Drop a stale chase path once, when the hunt starts.
        if(B.TacticFor!=HuntingSpot){B.TacticFor=HuntingSpot;B.Path.Reset();B.PathAt=Now;}
        // A visited spot is checked once, then the body returns to ordinary patrol.
        if(!Move(Body,B,Spot,Delta,true,true)||FVector::DistSquared2D(Body->GetActorLocation(),Spot)<FMath::Square(200.f))
        {if(LostCheck)B.LostCheckUntil=0;else B.SpotIgnoreUntil=Now+25;B.CommandAt=Now;B.TacticFor=255;}
        return;
    }
    if(Dir.Signalling(Play::HabitFlank,Now)&&Knows){FaceAndHold(B.Known);return;} // "Reading you" pause.
    FVector Goal=B.Known;bool Planned=false;const bool Decoy=Dir.Active(Play::DecoyBody);
    if(Dir.Active(Play::CoverBreak))
    {
        auto* Subject=Cast<APlayerCharacter>(Mine.Subject.Get());
        if(const auto* Entry=Subject?Shared.Find(1,Subject->GetUniqueID(),Now,B.Policy.Profile.Memory,Body->GetUniqueID()):nullptr)Mine.Point=U(Entry->Seen.Position);
        if(Dir.Signalling(Play::CoverBreak,Now)){FaceAndHold(Mine.Point);return;}
        // Close in on the coverer from a point it cannot see.
        FVector Point;Goal=ChooseTacticPoint(Body,B,Action::Hold,true,250.f,Point,&Mine.Point,nullptr,false,203)?Point:Mine.Point;Planned=true;
    }
    else if(Dir.Active(Play::StillAmbush))
    {
        const float Distance=FVector::Dist2D(Body->GetActorLocation(),B.Known);
        const bool Close=B.Visible&&Distance<=320.f;
        const bool Past=B.Visible&&Prey&&Distance<450.f&&FVector::DotProduct(Prey->GetVelocity(),Body->GetActorLocation()-B.Known)<0.f;
        // Holds like a display piece until the survivor is right there or has walked past, then strikes.
        if(Dir.Signalling(Play::StillAmbush,Now)||!(Close||Past)){FaceAndHold(B.Known);return;}
        Dir.Finish(Play::StillAmbush,Level,Now,ReliefNow);B.AttackAt=FMath::Min(B.AttackAt,Now);
    }
    else if(Dir.Active(Play::Pincer))
    {
        if(Dir.Signalling(Play::Pincer,Now)){FaceAndHold(B.Known);return;} // The helper shows up on one side first.
        if(auto* Helper=Mine.Helper.Get())
        {const FVector Far=B.Known-Helper->GetActorLocation();FVector Point;if(ChooseTacticPoint(Body,B,Action::Hold,true,380.f,Point,nullptr,&Far,false,202)){Goal=Point;Planned=true;}}
    }
    else if(Dir.Active(Play::StepApproach))
    {
        if(Dir.Signalling(Play::StepApproach,Now)){FaceAndHold(B.Known);return;}
        // A short advance, then a statue pause: every time they look back it is a little closer.
        if(Now>=Mine.StepUntil)
        {
            Mine.Stepping=!Mine.Stepping;
            Mine.StepUntil=Now+(Mine.Stepping?(.5f+.4f*FMath::FRand())*Mine.Tuning.ReachScale(Play::StepApproach):(.7f+.8f*FMath::FRand())*(1.2f-.4f*Level.Skill));
        }
        if(!Mine.Stepping){FaceAndHold(B.Known);return;}
        if(FVector::Dist2D(Body->GetActorLocation(),B.Known)<GM->MultiplayerManualAttackRange+60.f)Dir.Finish(Play::StepApproach,Level,Now,ReliefNow);
        Goal=B.Known;Planned=true;
    }
    else if(Dir.Active(Play::Herding))
    {
        // Tell: a pause facing the survivor. Then it heads for a point between the survivor and the exit, not at the survivor.
        if(Dir.Signalling(Play::Herding,Now)){FaceAndHold(B.Known);return;}
        if(const AActor* Exit=Mine.Objective.Get())
        {
            const FVector Cut=B.Known+(Exit->GetActorLocation()-B.Known)*.45f*Mine.Tuning.ReachScale(Play::Herding);
            Goal=FVector::DistSquared2D(Body->GetActorLocation(),Cut)>FMath::Square(250.f)?Cut:B.Known;Planned=true;
        }
    }
    else if(Dir.Active(Play::FakeRetreat))
    {
        // Tell: visibly backs off. Then turns and charges straight in.
        Goal=Dir.Signalling(Play::FakeRetreat,Now)?Mine.Point:B.Known;Planned=true;
    }
    else if(Decoy)
    {
        // Tell: steps into plain view in front of the survivor. Then holds that gaze while the helper patrols in.
        if(Dir.Executing(Play::DecoyBody,Now))if(auto* Helper=Cast<AMannequinAICharacter>(Mine.Helper.Get()))
        {GM->AssignMannequinCommand(Helper,EMultiplayMannequinCommand::Patrol);Mine.Helper.Reset();}
        const FVector Front=FRotator(0,B.PreviousYaw,0).Vector();FVector Point;
        if(ChooseTacticPoint(Body,B,Action::Hold,true,900.f*Mine.Tuning.ReachScale(Play::DecoyBody),Point,nullptr,&Front,true,201)){Goal=Point;Planned=true;}
    }
    if(!Planned)
    {
        if(Tactic==Action::Hold||Tactic==Action::Recover){Body->GetCharacterMovement()->StopMovementImmediately();return;}
        // Feint (5): the first steps head for the opposite flank, then it commits to the real one.
        Action Side=Tactic;
        if(Dir.Signalling(Play::FeintFlank,Now))Side=Mine.Side==Action::FlankLeft?Action::FlankRight:Action::FlankLeft;
        else if(Dir.Executing(Play::FeintFlank,Now))Side=Mine.Side;
        const FVector Away=(Body->GetActorLocation()-Goal).GetSafeNormal2D();
        const bool Positioning=Side==Action::FlankLeft||Side==Action::FlankRight||Side==Action::Lure||Side==Action::Observe;
        const float Radius=Side==Action::Lure?GM->MultiplayerManualAttackRange+300:Side==Action::Observe?GM->MultiplayerManualAttackRange+160:380.f;
        FVector Point;
        if(Positioning&&ChooseTacticPoint(Body,B,Side,true,Radius,Point))Goal=Point;
        else if(Side==Action::FlankLeft||Side==Action::FlankRight)Goal+=Away.RotateAngleAxis(Side==Action::FlankLeft?-85.f:85.f,FVector::UpVector)*380;
        else if(Side==Action::Lure||Side==Action::Observe)Goal+=Away*Radius;
    }
    Move(Body,B,Goal,Delta);
    auto* Target=Cast<APlayerCharacter>(B.Target.Get());
    if(Target&&B.Visible&&!Target->IsGameOver()&&Tactic!=Action::Lure&&!Decoy&&Now>=B.AttackAt)
    {
        B.AttackAt=Now+FMath::Lerp(AttackIntervalBase(Level),TuningOf(Level.Team).AttackSkilled,B.Policy.Profile.Skill)*SoloAttackScale(Level,SoloHuman)*AttackIntervalScale(Level)*(GM->GetAffixRuntime()?GM->GetAffixRuntime()->BotAttackIntervalScale():1.f)*FMath::FRandRange(.85f,1.3f)*(1+.3f*ReliefNow)*(1-.25f*Urgency);const FVector Offset=Target->GetActorLocation()-Body->GetActorLocation();
        bool Watched=false;for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Key.IsValid()&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active)Watched|=GM->CanSurvivorSeeMannequin(Pair.Key.Get(),Body);
        if(!Watched&&!Body->IsFrozenBySurvivorVision()&&Offset.SizeSquared()<=FMath::Square(GM->MultiplayerManualAttackRange)&&FVector::DotProduct(Body->GetActorForwardVector(),Offset.GetSafeNormal())>=.25f&&AI->LineOfSightTo(Target)&&Target->HandleMannequinCatch(Body))
        {
            B.Policy.Relax(Now,(1.5f+3.f*Mistake)*(.6f+.8f*Quirks.Boldness)); // Brief "got one" complacency.
            // Balance diagnostics: what the caught survivor was doing (grep "[BotCatch]").
            if(const auto* Victim=Brains.Find(Target))
            {
                const FVector Facing=Target->GetActorForwardVector().GetSafeNormal2D(),FromVictim=(Body->GetActorLocation()-Target->GetActorLocation()).GetSafeNormal2D();
                // CatcherIsTarget: the catcher is the body the victim was tracking. TargetFrozen: the tracked body is a
                // different, frozen one (held by a stare while another body came in). Diagnostics only.
                const AActor* Tracked=Victim->Target.Get();const auto* TrackedBody=Cast<AMannequinAICharacter>(Tracked);
                // CatcherSeenAgo: seconds since the victim last saw the catcher (-1 = never in its threat memory).
                const auto* KnownCatcher=Victim->Threats.FindByPredicate([&](const FProjectMatchBotBrain::FSeenThreat& T){return T.Actor.Get()==Body;});
                // 2026-12-04 S5 analysis: how long the victim had been staring, how far the tracked body and the catcher (when last
                // seen) were, whether it stood still, and where its partner was. Diagnostics only (metres, seconds; -1 = none).
                const FVector VictimAt=Target->GetActorLocation();float PartnerDist=-1.f;bool PartnerWatching=false;
                for(const auto& Pair:Brains)if(const AActor* Other=Pair.Key.Get();Other&&Other!=Target&&Other->GetClass()==Target->GetClass())
                {PartnerDist=FVector::Dist2D(Other->GetActorLocation(),VictimAt)/100.f;PartnerWatching=Pair.Value.Visible;break;}
                UE_LOG(LogTemp,Display,TEXT("[BotCatch] Plan=%s Play=%s Floor=%d Seconds=%.0f VictimKnows=%d Visible=%d Disciplined=%d LookingAway=%d Threats=%d CatcherInFront=%.2f Speed=%.0f CatcherIsTarget=%d TargetFrozen=%d CatcherSeenAgo=%.1f WatchFor=%.1f TrackedDist=%.1f CatcherSeenDist=%.1f Holding=%d IdleFor=%.1f TacticFor=%d PartnerDist=%.1f PartnerWatching=%d"),
                    ANSI_TO_TCHAR(MatchScript::Name(Script.Mannequin)),Dir.ActiveCount()>0?TEXT("yes"):TEXT("no"),FloorDepth,Now,
                    Victim->Target.IsValid()&&Now-Victim->SeenAt<=Victim->Policy.Profile.Memory,Victim->Visible,Victim->Disciplined,Now<Victim->LookAwayUntil,
                    Victim->Threats.Num(),FVector::DotProduct(Facing,FromVictim),Target->GetVelocity().Size2D(),
                    Tracked==Body,TrackedBody&&TrackedBody!=Body&&TrackedBody->IsFrozenBySurvivorVision(),KnownCatcher?Now-KnownCatcher->At:-1.,
                    Victim->WatchSince>=0?Now-Victim->WatchSince:-1.,TrackedBody?FVector::Dist2D(TrackedBody->GetActorLocation(),VictimAt)/100.f:-1.f,
                    KnownCatcher?FVector::Dist2D(KnownCatcher->Position,VictimAt)/100.f:-1.f,Victim->WasHolding,Victim->IdleSince>=0?Now-Victim->IdleSince:-1.,
                    static_cast<int32>(Victim->TacticFor),PartnerDist,PartnerWatching);
            }
        }
    }
}

// ===== TickSurvivor 행동 함수 (2026-12-18 분리, 동작 불변: Docs/WorkLogs/2026-12-18_봇_행동함수_분리.md) =====

// [진단 전용, 결과에 영향 없음] 잡힌 생존자마다 한 번 "[BotCaught]" 로그. 걸리는 라인: M · P · S의 모든 생존자 봇.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 995~1017행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::LogSurvivorCaught(AMultiplayTestPlayerController* PC,const FProjectMatchBotSpec& Spec,AProjectMatchBotCharacter* Pawn)
{
    using namespace ProjectBots;
    // Balance diagnostics (grep "[BotCaught]"), 2026-12-05: "[BotCatch]" only sees catches by the body the mannequin bot
    // drives; AI-driven bodies catch through MannequinAICharacter and were missed (122 of 252 S5 catches logged). This
    // fires once for every caught survivor, whoever caught it, from the survivor's last known state. Diagnostics only.
    if(const auto State=PC->GetSurvivorState();State==EMultiplayTestSurvivorState::Eliminated||(Pawn->IsGameOver()&&State==EMultiplayTestSurvivorState::Active))
        if(auto* Dead=Brains.Find(Pawn);Dead&&!Dead->CaughtLogged)
        {
            Dead->CaughtLogged=true;
            auto* CaughtWorld=Mode()->GetWorld();const FVector At=Pawn->GetActorLocation();
            const AMannequinAICharacter* Catcher=nullptr;float CatcherDist=MAX_flt;int32 Near5=0;
            for(TActorIterator<AMannequinAICharacter> It(CaughtWorld);It;++It)
            {const float D=FVector::Dist2D(It->GetActorLocation(),At);if(D<500.f)++Near5;if(D<CatcherDist){CatcherDist=D;Catcher=*It;}}
            const auto* Known=Catcher?Dead->Threats.FindByPredicate([&](const FProjectMatchBotBrain::FSeenThreat& T){return T.Actor.Get()==Catcher;}):nullptr;
            const auto* Tracked=Cast<AMannequinAICharacter>(Dead->Target.Get());
            const double CaughtNow=CaughtWorld->GetTimeSeconds();
            float PartnerDist=-1.f;int32 PartnerOut=-1;
            for(const auto& Pair:Brains)if(const AActor* Other=Pair.Key.Get();Other&&Other!=Pawn&&Other->GetClass()==Pawn->GetClass())
            {PartnerDist=FVector::Dist2D(Other->GetActorLocation(),At)/100.f;if(const auto* Partner=Cast<APlayerCharacter>(Other))PartnerOut=Partner->IsGameOver()?1:0;break;}
            UE_LOG(LogTemp,Display,TEXT("[BotCaught] Survivor=%s Seconds=%.0f CatcherDist=%.1f CatcherPlayer=%d CatcherKnown=%d CatcherSeenAgo=%.1f CatcherInFront=%.2f BodiesWithin5m=%d Threats=%d Disciplined=%d LookingAway=%d WatchFor=%.1f TrackedIsCatcher=%d TrackedFrozen=%d TrackedDist=%.1f TacticFor=%d PartnerDist=%.1f PartnerOut=%d Shoulder=%d"),
                *Spec.BotId.Left(8),Mode()->GetElapsedMatchSeconds(),Catcher?CatcherDist/100.f:-1.f,Catcher&&Catcher->IsManualControlEnabled(),Known!=nullptr,Known?CaughtNow-Known->At:-1.,
                Catcher?FVector::DotProduct(Pawn->GetActorForwardVector().GetSafeNormal2D(),(Catcher->GetActorLocation()-At).GetSafeNormal2D()):0.f,Near5,Dead->Threats.Num(),Dead->Disciplined,CaughtNow<Dead->LookAwayUntil,
                Dead->WatchSince>=0?CaughtNow-Dead->WatchSince:-1.,Tracked&&Tracked==Catcher,Tracked&&Tracked!=Catcher&&Tracked->IsFrozenBySurvivorVision(),
                Tracked?FVector::Dist2D(Tracked->GetActorLocation(),At)/100.f:-1.f,static_cast<int32>(Dead->TacticFor),PartnerDist,PartnerOut,Dead->ShoulderChecks);
        }
}

// 생존자 팀 계획(함께/흩어짐) 강도와 결속. 모든 생존자 봇. 팀 조건: 봇 팀(Survivor) 1단계만 결속 -1.2 고정(S1 칸).
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1061~1070행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::UpdateSurvivorPlan(const ProjectBots::MatchScript& Script,const ProjectBots::Difficulty& Level,FProjectMatchBotBrain& B,bool TeamPlay,float& PlanStrength)
{
    using namespace ProjectBots;
    // Survivor plan: together suits careful/supportive characters, split suits bold runners. Beside a human the
    // bot stays a helper, so the plan shows only lightly.
    {
        const bool Together=Script.Survivors==SurvivorPlan::Together;
        PlanStrength=MatchScript::Commit(Level)*MatchScript::Fit(B.Policy.Character,!Together)*(TeamPlay?1.f:.4f);
        B.Policy.Cohesion=(Together?1.f:-1.f)*PlanStrength;
        // Survivor bot team, level 1 (user, 2026-12-05, S1 target 90-95): beginners always drift apart, at the strongest split
        // the policy takes (-1.2), whatever plan the match drew; alone they are caught more.
        if(Level.Team==BotTeam::Survivor&&Level.Level<=1)B.Policy.Cohesion=-1.2f;
    }
}

// 막판 긴급도(다른 생존자가 잡힘 · 탈출). 모든 생존자 봇. SurvivorEndgameScale은 봇 팀(S 라인) 표.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1071~1076행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::UpdateSurvivorEndgameUrgency(AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,FProjectMatchBotBrain& B,float& Urgency)
{
    using namespace ProjectBots;
    // Endgame: the other survivor is caught, escaped or through the exit -> hurry out.
    {
        int32 Survivors=0,ActiveSurvivors=0;
        for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor")&&!Pair.Value.bReplacedByBot){++Survivors;ActiveSurvivors+=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active;}
        Urgency=EndgameUrgency(Level,Survivors,ActiveSurvivors)*SurvivorEndgameScale(Level);B.Policy.Urgency=Urgency;
    }
}

// 마지막 생존자의 출구 접근 방식(돌진 · 잠복 · 우회 · 미끼). 막판(Rush)에만, 모든 생존자 봇. 결과 Way를 돌려준다.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1095~1135행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
ProjectBots::LoneApproach UProjectMatchBots::ChooseSurvivorLoneWay(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now,bool Rush)
{
    using namespace ProjectBots;
    // Last survivor: choose a way out (ChooseLoneApproach) and rethink it when its exit becomes guarded or clears.
    LoneApproach Way=LoneApproach::Dash;
    if(Rush)
    {
        if(Now>=Mine.LoneCheckAt)
        {
            Mine.LoneCheckAt=Now+1.;
            AActor* Target=Mine.Objective.Get();if(!Target||!KnowsExit(Mine,Spec,Target,Level))Target=NearestKnownExit(Mine,Spec,Pawn->GetActorLocation(),Level);
            // Guarded: a mannequin it still remembers stands within 15 m of that exit.
            bool Guarded=false;if(Target)for(const auto& Threat:B.Threats)Guarded|=FVector::Dist2D(Threat.Position,Target->GetActorLocation())<1500.f;
            int32 KnownExits=0;for(const auto& Entry:Objectives)KnownExits+=Entry.IsValid()&&KnowsExit(Mine,Spec,Entry.Get(),Level);
            const bool Rethink=Mine.Lone==255||(Guarded&&!Mine.LoneGuarded);
            if(Rethink)
            {
                Mine.Lone=static_cast<uint8>(ChooseLoneApproach(Level,B.Policy.Character,Guarded,KnownExits>=2,B.Policy.Random()));
                Mine.LoneSince=Now;Mine.LoneAvoid=Guarded?Target:nullptr;
                const FVector Here0=Pawn->GetActorLocation(),ExitAt=Target?Target->GetActorLocation():Here0;FVector Point;
                if(Mine.Lone==static_cast<uint8>(LoneApproach::Lurk))
                {
                    // A covered spot short of the exit, out of the guard's sight.
                    const FVector Short=Here0+(ExitAt-Here0)*.55f;
                    Mine.LonePoint=ChooseTacticPoint(Pawn,B,Action::Cover,false,700.f,Point,&Short,nullptr,false,223)?Point:Short;
                }
                else if(Mine.Lone==static_cast<uint8>(LoneApproach::Decoy))
                {
                    // Somewhere loud and away from the exit to pull the guard after it.
                    const FVector Away=(Here0-ExitAt).GetSafeNormal2D();
                    Mine.LonePoint=ChooseTacticPoint(Pawn,B,Action::Hold,false,900.f,Point,nullptr,&Away,false,224)?Point:Here0+Away*900.f;
                }
            }
            else if(!Guarded&&Mine.LoneGuarded&&(Mine.Lone==static_cast<uint8>(LoneApproach::Lurk)||Mine.Lone==static_cast<uint8>(LoneApproach::Decoy)))
                Mine.Lone=static_cast<uint8>(LoneApproach::Dash); // The guard left (or is forgotten): go now.
            Mine.LoneGuarded=Guarded;
            // A lurker only waits so long; a decoy run ends at its point or after 8 s.
            if(Mine.Lone==static_cast<uint8>(LoneApproach::Lurk)&&Now-Mine.LoneSince>LurkPatience(Level,B.Policy.Character))Mine.Lone=static_cast<uint8>(LoneApproach::Dash);
            if(Mine.Lone==static_cast<uint8>(LoneApproach::Decoy)&&(Now-Mine.LoneSince>8.||FVector::DistSquared2D(Pawn->GetActorLocation(),Mine.LonePoint)<FMath::Square(250.f)))
                Mine.Lone=static_cast<uint8>(LoneApproach::Dash);
        }
        Way=Mine.Lone<4?static_cast<LoneApproach>(Mine.Lone):LoneApproach::Dash;
    }
    else Mine.Lone=255;
    return Way;
}

// 마네킹 감지 · 위협 기억 · 동료가 얼리는 위협 표시 · 아군 공유 정보 받기. 모든 생존자 봇(감각 공유 알고리즘).
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1142~1167행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::SenseSurvivorThreats(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,AMultiplayTestGameMode* GM,UWorld* World,AMultiplayTestPlayerController* BuddyPC,bool HumanTeam,double Now)
{
    using namespace ProjectBots;
    if(Now>=B.SenseAt)
    {
        B.SenseAt=Now+.2;AMannequinAICharacter* Target=nullptr;float Best=MAX_flt;
        for(TActorIterator<AMannequinAICharacter> It(World);It;++It)if(Sees(Pawn,*It)||NoticesGlow(Pawn,*It,It->GetAffixCue())||PulseGivesAway(GM,Pawn,*It)) // Lights under a body (M05 dust, M13 frost) give it away too.
        {
            // Diagnostics (grep "[BotTell]"): a body noticed only by its glow, at most every 5 s per bot.
            if(Now>=B.TellLogAt&&!Sees(Pawn,*It)){B.TellLogAt=Now+5;UE_LOG(LogTemp,Display,TEXT("[BotTell] Survivor=%s %s body=%s"),*Spec.BotId.Left(8),NoticesGlow(Pawn,*It,It->GetAffixCue())?TEXT("glow"):TEXT("pulse"),*GetNameSafe(*It));}
            float D=FVector::DistSquared(Pawn->GetActorLocation(),It->GetActorLocation());if(D<Best){Best=D;Target=*It;}
            // Remember every mannequin in sight, not only the nearest.
            auto* Slot=B.Threats.FindByPredicate([&](const FProjectMatchBotBrain::FSeenThreat& T){return T.Actor.Get()==*It;});
            if(!Slot&&B.Threats.Num()<6)Slot=&B.Threats.AddDefaulted_GetRef();
            if(Slot){Slot->Actor=*It;Slot->Position=It->GetActorLocation();Slot->At=Now;}
        }
        // Forget threats past this level's memory; note which ones a teammate is freezing right now.
        B.Threats.RemoveAll([&](const FProjectMatchBotBrain::FSeenThreat& T){return !T.Actor.IsValid()||Now-T.At>B.Policy.Profile.Memory;});
        for(auto& Threat:B.Threats)
        {
            const auto* Body=Cast<AMannequinAICharacter>(Threat.Actor.Get());
            Threat.Covered=Body&&BuddyPC&&GM->CanSurvivorSeeMannequin(BuddyPC,Body);
        }
        Sense(Pawn,Target,2,B,Target!=nullptr,HumanTeam);
        if(!B.Visible&&B.Policy.Random()<B.Policy.Profile.Sharing)
            for(const auto& Entry:Shared.Entries)if(Entry.Seen.Team==2&&Entry.Seen.Target&&Entry.Seen.At>=0&&Now-Entry.Seen.At<=B.Policy.Profile.Memory)
                for(TActorIterator<AMannequinAICharacter> It(World);It;++It)if(It->GetUniqueID()==Entry.Seen.Target)
                {if(B.Target.Get()!=*It||Now-B.SeenAt>B.Policy.Profile.Memory)B.ReactAt=Now+B.Policy.Profile.Reaction*(HumanTeam?1.1:1.);B.Target=*It;B.Known=U(Entry.Seen.Position);B.SeenAt=Entry.Seen.At;break;}
    }
}

// 콤보 학습 결과 기록(플레이 끝에 닿을 거리에 안 얼린 마네킹이 없으면 성공). 모든 생존자 봇.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1168~1173행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::TrackSurvivorComboFeedback(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,double Now)
{
    using namespace ProjectBots;
    // Combo feedback: a play worked for the survivor if it ended with no unfrozen mannequin in reach.
    {
        bool Safe=true;
        for(const auto& Threat:B.Threats)if(!Threat.Covered&&FVector::Dist2D(Threat.Position,Pawn->GetActorLocation())<GM->MultiplayerDetectionRadius+250.f){Safe=false;break;}
        TrackLearning(Mine,Level,Now,Safe);
    }
}

// 출구 지식: 본 출구 기억, 사람 동료에게 핑(도우미 = P 라인), 봇 동료끼리 레벨만큼 공유(봇 팀 = S 라인).
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1174~1181행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::UpdateSurvivorExitKnowledge(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now,bool HumanAlly,bool BotBuddy,const FString& BuddyBotId)
{
    using namespace ProjectBots;
    // Map knowledge: exits it sees; a bot partner's finds pass on by level. A human partner hears about it by ping.
    {
        const bool Scan=Now>=Mine.ExitScanAt;APawn* Eye=Pawn;
        if(AActor* Found=DiscoverExits(Mine,Spec,TArrayView<APawn* const>(&Eye,1),Level,Now);Found&&HumanAlly)
            QueuePing(Mine,Level,B.Policy.Character,static_cast<uint8>(EProjectProject01PingType::Location),Found->GetActorLocation(),Now,FMath::FRand());
        if(Scan&&BotBuddy)if(const auto* Partner=Plays.Find(BuddyBotId))
            for(const auto& Exit:Partner->KnownExits)if(Exit.IsValid()&&!KnowsExit(Mine,Spec,Exit.Get(),Level)&&B.Policy.Random()<.2f*Level.Sharing)Mine.KnownExits.Add(Exit);
    }
}

// 발소리 듣기 → 숨기 · 귀 기울이기 플레이 시작. 모든 생존자 봇(플레이 허용은 Director가 레벨로 판단).
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1184~1198행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::HearSurvivorFootsteps(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,ProjectBots::Director& Dir,UWorld* World,const ProjectBots::Difficulty& Level,double Now,float ReliefNow,float Mistake,TFunctionRef<bool(ProjectBots::Play)> Want)
{
    using namespace ProjectBots;
    // Hearing: a moving mannequin's footsteps make a survivor stop and look that way.
    if(!B.Visible&&Now>=B.HearAt)
    {
        B.HearAt=Now+.25;
        for(TActorIterator<AMannequinAICharacter> It(World);It;++It)
        {
            FVector Heard;
            if(Hear(Pawn,*It,Mistake,Heard))
            {
                // Hide still (2+, mostly sneaks): freeze and go silent instead of turning to look.
                if((Want(Play::HideStill)&&Dir.Start(Play::HideStill,Level,Now,ReliefNow,0))||(Want(Play::Listen)&&Dir.Start(Play::Listen,Level,Now,ReliefNow,0)))Mine.Point=Heard;
                break;
            }
        }
    }
}

// 두려움 · 놀람 갱신, 사람 동료에게 위험 · 도움 핑(도우미 = P 라인). 모든 생존자 봇.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1214~1228행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::UpdateSurvivorFear(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,const ProjectBots::Persona& Quirks,const ProjectBots::Context& C,bool HumanAlly,double Now)
{
    using namespace ProjectBots;
    // Fear: a near miss or a sudden close sighting startles; composure decides how much of it shows.
    Mine.Mood.Decay(Now);
    {
        float Nearest=MAX_flt;FVector NearestAt=FVector::ZeroVector;
        for(const auto& Threat:B.Threats)if(!Threat.Covered){const float D=FVector::Dist2D(Threat.Position,Pawn->GetActorLocation());if(D<Nearest){Nearest=D;NearestAt=Threat.Position;}}
        const bool Near=Nearest<GM->MultiplayerManualAttackRange+250.f;
        if(Near&&!B.WasNear)Mine.Mood.Startle(Now,.7f);
        else if(C.Visible&&!B.HadKnowledge&&Nearest<1200.f)Mine.Mood.Startle(Now,.35f);
        // Calling it out to a human partner: a fresh sighting, or a call for help when cornered.
        if(HumanAlly&&C.Visible&&!B.HadKnowledge&&Nearest<MAX_flt)
            QueuePing(Mine,Level,Quirks,static_cast<uint8>(EProjectProject01PingType::Danger),NearestAt,Now,FMath::FRand());
        if(HumanAlly&&Near&&Mine.Mood.Panic(Level,Quirks)>.5f)
            QueuePing(Mine,Level,Quirks,static_cast<uint8>(EProjectProject01PingType::Help),Pawn->GetActorLocation(),Now,FMath::FRand());
        B.WasNear=Near;
    }
}

// 팀 플레이 시작(등 맞대기 · 미끼 달리기 · 출구 속이기, 사람 없는 봇 팀 = S 라인만)과 엿보기 → 달리기, 플레이 끝내기(모든 생존자 봇).
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1252~1281행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::RunSurvivorTeamPlays(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,ProjectBots::Director& Dir,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now,float ReliefNow,float Skill,bool Knows,bool TeamPlay,bool BotBuddy,APlayerCharacter* Buddy,bool Runner,TFunctionRef<bool(ProjectBots::Play)> Want)
{
    using namespace ProjectBots;
    // Start team plays (each with its own tell and cooldown). Checked twice a second; experts commit more readily.
    if(TeamPlay&&Now>=B.PlayCheckAt)
    {
        B.PlayCheckAt=Now+.5;
        const int32 Team=TeamPlays(Spec.Role,Spec.BotId);
        if(B.Policy.Random()<.3f+.4f*Skill)
        {
            if(!Knows&&BotBuddy&&FVector::Dist2D(Pawn->GetActorLocation(),Buddy->GetActorLocation())<700.f)Want(Play::BackToBack)&&Dir.Start(Play::BackToBack,Level,Now,ReliefNow,Team);
            else if(Knows&&BotBuddy&&Now>=BaitUntil&&FVector::Dist2D(Pawn->GetActorLocation(),B.Known)<=FVector::Dist2D(Buddy->GetActorLocation(),B.Known))
            {
                // The partner nearer the mannequin draws it off.
                if(Want(Play::BaitRunner)&&Dir.Start(Play::BaitRunner,Level,Now,ReliefNow,Team)){BaitBotId=Spec.BotId;BaitUntil=Dir.Find(Play::BaitRunner)->Ends;}
            }
            else if(!Runner&&B.Target.IsValid()&&Now-B.SeenAt<10.)
            {
                FVector GoalA,LookA,GoalB,LookB;
                if(AActor* First=ChooseObjective(Pawn,B,Spec,false,nullptr,GoalA,LookA))
                    if(AActor* Second=ChooseObjective(Pawn,B,Spec,true,First,GoalB,LookB);Second&&Second!=First&&Want(Play::ExitFeint)&&Dir.Start(Play::ExitFeint,Level,Now,ReliefNow,Team))
                    {Mine.Point=GoalA;Mine.Point2=GoalB;Mine.Objective=Second;}
            }
        }
    }
    // Peek -> dash: the corner peek is the tell; the sprint across follows it.
    const bool Peeking=Now<B.PauseUntil;
    if(B.WasPeeking&&!Peeking&&!Knows)Want(Play::PeekDash)&&Dir.Start(Play::PeekDash,Level,Now,ReliefNow,TeamPlays(Spec.Role,Spec.BotId));
    B.WasPeeking=Peeking;
    if(Knows&&Dir.Active(Play::BackToBack))Dir.Finish(Play::BackToBack,Level,Now,ReliefNow);
    if(Knows&&Dir.Active(Play::HideStill))Dir.Finish(Play::HideStill,Level,Now,ReliefNow); // Spotted: hiding is over.
    if(Dir.Active(Play::BaitRunner)&&(!Knows||!Buddy)){Dir.Finish(Play::BaitRunner,Level,Now,ReliefNow);if(BaitBotId==Spec.BotId)BaitUntil=0;}
    if(Dir.Executing(Play::Listen,Now)&&(Knows||Now>=Dir.Find(Play::Listen)->SignalEnds+1.5))Dir.Finish(Play::Listen,Level,Now,ReliefNow);
}

// 깜빡이는 조명(마네킹 무리 신호)을 위험 지점으로 기억. 모든 생존자 봇.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1334~1349행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::ScanFlickeringLights(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,UWorld* World,double Now)
{
    using namespace ProjectBots;
    // Flickering lights (Docs/MannequinReactiveLight.md: three or more bodies within 15 m of a fixture): a player who
    // sees one flicker knows a crowd is near it. Lights in sight and lit range count as danger at the floor below them
    // (route and retreat only; there is nothing there to watch). Re-read twice a second.
    if(Now>=B.LightScanAt)
    {
        B.LightScanAt=Now+.5;B.FlickerSpots.Reset();
        FVector Eye;FRotator Facing;Pawn->GetActorEyesViewPoint(Eye,Facing);
        for(TActorIterator<AMannequinReactiveLight> It(World);It&&B.FlickerSpots.Num()<4;++It)
        {
            if(It->GetThreatTier()<=0||FVector::DistSquared(It->GetActorLocation(),Eye)>FMath::Square(BotSightRange))continue;
            FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(BotFlickerSight),false,Pawn);Query.AddIgnoredActor(*It);
            if(!World->LineTraceSingleByChannel(Hit,Eye,It->GetActorLocation(),ECC_Visibility,Query))
                B.FlickerSpots.Add(FVector(It->GetActorLocation().X,It->GetActorLocation().Y,Pawn->GetActorLocation().Z));
        }
        if(!B.FlickerSpots.IsEmpty()&&Now>=B.TellLogAt){B.TellLogAt=Now+5;UE_LOG(LogTemp,Display,TEXT("[BotTell] Survivor=%s flicker spots=%d"),*Spec.BotId.Left(8),B.FlickerSpots.Num());}
    }
}

// 커스텀 게임 고장 · 정상 에스컬레이터 표시 읽기(커스텀 게임에서만). 모든 생존자 봇.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1351~1370행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::ScanPlaygroundEscalators(AMultiplayTestPlayerController* PC,AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,AMultiplayTestGameMode* GM,UWorld* World,const ProjectBots::Difficulty& Level,double Now)
{
    using namespace ProjectBots;
    // Custom game broken escalators: the red STOP light over a broken escalator is seen from about 15 m; a bot that sees
    // it gives that escalator up without walking in, and tells its partner (LearnBrokenWay), as a player would.
    if(GM->HasPlaygroundEscalators()&&Now>=B.BrokenScanAt)
    {
        B.BrokenScanAt=Now+.5;
        // Simulation only (-BotSimKnowWorking, cause check): the working escalators are known from the start.
        static const bool KnowWorkingForTest=FParse::Param(FCommandLine::Get(),TEXT("BotSimKnowWorking"));
        if(KnowWorkingForTest){ScanObjectives();for(const auto& Entry:Objectives)if(const auto* T=Cast<AProjectProject01LevelTransitionTrigger>(Entry.Get());T&&T->IsEscortObjective()&&!T->IsSideTrip()&&!T->IsPlaygroundBroken()){KnowsExit(Mine,Spec,T,Level);Mine.KnownExits.Add(Entry);}}
        // The soft green light over a working escalator (everyone sees it): within sight it becomes a known way out.
        for(TActorIterator<AProjectPlaygroundExitMark> It(World);It;++It)
            if(FVector::DistSquared(It->GetActorLocation(),Pawn->GetActorLocation())<FMath::Square(AProjectPlaygroundExitMark::SeenFromCm)&&PC->LineOfSightTo(*It))
            {
                ScanObjectives();
                for(const auto& Entry:Objectives)if(Entry.IsValid()&&FVector::DistSquared2D(Entry->GetActorLocation(),It->GetActorLocation())<FMath::Square(300.f)&&!Mine.KnownExits.Contains(Entry))
                {KnowsExit(Mine,Spec,Entry.Get(),Level);Mine.KnownExits.Add(Entry);UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor=%s sees working way"),*Spec.BotId.Left(8));}
            }
        for(TActorIterator<AProjectPlaygroundBrokenMark> It(World);It;++It)
            if(FVector::DistSquared(It->GetActorLocation(),Pawn->GetActorLocation())<FMath::Square(AProjectPlaygroundBrokenMark::SeenFromCm)&&PC->LineOfSightTo(*It))
                for(const auto& Marked:It->Ways)if(Marked.IsValid())LearnBrokenWay(PC,Marked.Get());
    }
}

// 커스텀 게임 번지는 불을 위험 지점으로 보고, 불 안이면 바로 나감(커스텀 게임에서만). 모든 생존자 봇.
// 12-18 TickSurvivor에서 줄 그대로 옮김(원래 1371~1383행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::AvoidPlaygroundFire(AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,AMultiplayTestGameMode* GM,UWorld* World,double Now,TArray<ProjectBots::ThreatView,TInlineAllocator<6>>& DangerViews)
{
    using namespace ProjectBots;
    // Custom game spreading fire (Docs/CustomGamePlayground.md 12.1): stamina drains inside and then a death count goes,
    // so nearby cells are danger spots; standing in one, step out at once. Tell: it skirts the flames; weak spot: the
    // long way round, which a body can cut off.
    if(GM->HasPlaygroundFire())for(TActorIterator<AProjectPlaygroundFire> It(World);It;++It)
    {
        const float D=FVector::Dist2D(Pawn->GetActorLocation(),It->GetActorLocation());
        if(D<2000.f)DangerViews.Add({V(It->GetActorLocation()),FMath::Max(0.f,D-AProjectPlaygroundFire::Radius),false});
        if(It->Contains(Pawn->GetActorLocation())&&Now>=B.DustStepUntil)
        {
            B.DustStepTo=Pawn->GetActorLocation()+(Pawn->GetActorLocation()-It->GetActorLocation()).GetSafeNormal2D()*(AProjectPlaygroundFire::Radius+250.f);B.DustStepUntil=Now+2.;
            UE_LOG(LogTemp,Display,TEXT("[BotPlay] Survivor=%s steps out of fire"),*Spec.BotId.Left(8));
        }
    }
}

// ===== TickMannequin 행동 함수 (2026-12-18 분리, 동작 불변: Docs/WorkLogs/2026-12-18_봇_행동함수_분리.md) =====

// 상대 수 세기: 생존자 · 남은 생존자 수, 사람 한 명 + 봇 동료 판(SoloHuman → P 라인 표)인지. 모든 마네킹 봇.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 1840~1844행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::CountMannequinOpponents(AMultiplayTestGameMode* GM,bool& SoloHuman,int32& SurvivorTotal,int32& ActiveCount)
{
    using namespace ProjectBots;
    {
        int32 Humans=0;
        for(const auto& Pair:GM->MatchPlayerRecords)if(Pair.Value.Role==TEXT("Survivor")&&!Pair.Value.bReplacedByBot){++SurvivorTotal;ActiveCount+=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active;Humans+=!Pair.Value.bServerBot;}
        SoloHuman|=Humans==1&&SurvivorTotal==2;
    }
}

// 출구 근처 위협: 아는 출구 가까이에서 마지막으로 본 생존자가 있으면 서두름. 모든 마네킹 봇. 값 ExitThreat를 돌려준다.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 1855~1860행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
float UProjectMatchBots::MannequinExitThreat(FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now)
{
    using namespace ProjectBots;
    // A survivor last seen close to an exit this mannequin knows: hurry to stop it. It charges in straighter
    // as a result, which is easier to stare down or bait.
    float ExitThreat=0;
    for(const auto& Entry:Shared.Entries)if(Entry.Seen.Team==1&&Entry.Seen.Target&&Entry.Seen.At>=0&&Now-Entry.Seen.At<=Level.Memory)
        if(const AActor* Exit=NearestKnownExit(Mine,Spec,U(Entry.Seen.Position),Level))
            ExitThreat=FMath::Max(ExitThreat,ExitProximityBoldness(Level,FVector::Dist2D(Exit->GetActorLocation(),U(Entry.Seen.Position))));
    return ExitThreat;
}

// 커스텀 게임 고장 에스컬레이터: 30초마다 정상 출구 옆을 지키러 감(커스텀 게임에서만). 모든 마네킹 봇.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 1875~1889행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::GuardWorkingEscalator(AMultiplayTestPlayerController* PC,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,AMultiplayTestGameMode* GM,UWorld* World,const ProjectBots::Difficulty& Level,double Now)
{
    using namespace ProjectBots;
    // Broken escalators: the mannequin player sees which ways still work (green EXIT on its screen only), so now and
    // then (AffixCareChance, every 30 s) the viewed body goes to stand by the nearest working way. Tell: a body
    // lingers at a working way; weak spot: it hunts nowhere else meanwhile.
    static const bool NoGuardForTest=FParse::Param(FCommandLine::Get(),TEXT("BotSimNoGuard")); // Simulation only: cause check.
    if(GM->HasPlaygroundEscalators()&&!NoGuardForTest&&Now>=Mine.GuardRollAt)
    {
        Mine.GuardRollAt=Now+30.;
        if(auto* Guard=PC->GetViewedMannequin();Guard&&FMath::FRand()<AffixCareChance(Level))if(auto* GB=Brains.Find(Guard);GB&&GB->Initialized)
        {
            const AActor* Best=nullptr;float BestD=MAX_flt;
            for(TActorIterator<AProjectProject01LevelTransitionTrigger> It(World);It;++It)if(It->IsEscortObjective()&&!It->IsPlaygroundBroken())
                if(const float D=FVector::Dist2D(It->GetActorLocation(),Guard->GetActorLocation());D<BestD){BestD=D;Best=*It;}
            if(Best){GB->LostCheck=InsideGoal(Best);GB->LostCheckUntil=Now+12.;UE_LOG(LogTemp,Display,TEXT("[BotPlay] Mannequin=%s guards working way"),*Spec.BotId.Left(8));}
        }
    }
}

// 붙잡힌 몸이 있을 때 자유로운 몸을 보냄(Coordination · Blitz 계획). 모든 마네킹 봇.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 2031~2037행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::SendFreeMannequinIn(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,const FProjectMatchBotBrain* Held,FBotPlayState& Mine,AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,double Now,bool StuckFrozen,bool Blitz,float PlanStrength,TFunctionRef<bool(const AMannequinAICharacter*)> IsParked)
{
    using namespace ProjectBots;
    // While one body is held, send a free one in on the watcher (more often with coordination, i.e. level).
    if(StuckFrozen&&Now-Mine.HelperSentAt>4.&&FMath::FRand()<Level.Coordination+(Blitz?.1f*PlanStrength:0.f))
    {
        AMannequinAICharacter* Free=nullptr;float Best=MAX_flt;
        for(auto* X:Bodies)if(X!=Body&&!X->IsFrozenBySurvivorVision()&&!IsParked(X)){const float D=FVector::DistSquared2D(X->GetActorLocation(),Held->Known);if(D<Best){Best=D;Free=X;}}
        if(Free){GM->AssignMannequinCommand(Free,EMultiplayMannequinCommand::ChaseInDetectionRange);Mine.HelperSentAt=Now;}
    }
}

// 교착: 생존자를 마지막으로 본 곳에 가장 가까운 자유로운 몸에 정착하고, 가까운 두 몸만 보냄. 모든 마네킹 봇. 값 Settle을 돌려준다.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 2038~2059행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
AMannequinAICharacter* UProjectMatchBots::ChooseStalemateSettleBody(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,AMultiplayTestGameMode* GM,double Now,bool Stalled,TFunctionRef<bool(const AMannequinAICharacter*)> IsParked)
{
    using namespace ProjectBots;
    // Stalemate: settle on the free body closest to where a survivor was last seen and send the rest in
    // (near ones chase, far ones follow), instead of flicking between bodies.
    AMannequinAICharacter* Settle=nullptr;
    if(Stalled)
    {
        FVector LastSeen=FVector::ZeroVector;double SeenAt=-1;
        for(const auto& Entry:Shared.Entries)if(Entry.Seen.Team==1&&Entry.Seen.Target&&Entry.Seen.At>SeenAt){SeenAt=Entry.Seen.At;LastSeen=U(Entry.Seen.Position);}
        if(SeenAt>=0)
        {
            float Best=MAX_flt;
            for(auto* X:Bodies)if(!X->IsFrozenBySurvivorVision()){const float D=FVector::DistSquared2D(X->GetActorLocation(),LastSeen);if(D<Best){Best=D;Settle=X;}}
            if(Now-Mine.HelperSentAt>4.)
            {
                // Only the two nearest free bodies: sending them all bunches them up where one stare freezes the lot.
                Mine.HelperSentAt=Now;TArray<AMannequinAICharacter*,TInlineAllocator<10>> Free;
                for(auto* X:Bodies)if(X!=Settle&&X!=Body&&!X->IsFrozenBySurvivorVision()&&!IsParked(X))Free.Add(X);
                Free.Sort([&](const AMannequinAICharacter& A,const AMannequinAICharacter& C){return FVector::DistSquared2D(A.GetActorLocation(),LastSeen)<FVector::DistSquared2D(C.GetActorLocation(),LastSeen);});
                for(int32 I=0;I<FMath::Min(2,Free.Num());++I)
                    GM->AssignMannequinCommand(Free[I],FVector::DistSquared2D(Free[I]->GetActorLocation(),LastSeen)<FMath::Square(2000.f)?EMultiplayMannequinCommand::ChaseInDetectionRange:EMultiplayMannequinCommand::FollowMannequinPlayer);
            }
        }
    }
    return Settle;
}

// 세워 둘 몸 점검(ParkedBodies · EndgameParkDelay: M · P 라인의 주 손잡이). 사람 둘(M) · 사람 하나 + 봇 동료(P)는 SoloHuman으로 표를 고른다.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 2081~2106행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::ReviewParkedBodies(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,double Now,float Urgency,bool SoloHuman)
{
    using namespace ProjectBots;
    // Lower levels leave some bodies parked (the existing Hold command): the ones farthest from where survivors
    // were last seen, as a beginner does not manage them all. Reviewed every 1.5 s (a body just left behind is parked
    // again promptly instead of hunting on its own); the rest keep their AI.
    if(Now>=Mine.ParkCheckAt)
    {
        Mine.ParkCheckAt=Now+1.5;
        // A beginner notices the last survivor late: parked bodies wake only after the endgame has lasted a while.
        if(Urgency>0){if(Mine.EndgameSince<0)Mine.EndgameSince=Now;}else Mine.EndgameSince=-1;
        int32 ParkCount=ParkedBodies(Level,Urgency>0&&Now-Mine.EndgameSince>=EndgameParkDelay(Level,SoloHuman),SoloHuman);
        // 2026-12-26 time-shared parking (ParkShare): in |share| of the 20 s windows one more (or one fewer) body holds. The window
        // roll comes from the match id, so both reviews in a window agree and no shared random stream is drawn.
        if(ParkOverride()<0)if(const float Share=ParkShare(Level);Share!=0.f)
        {
            const uint32 Window=static_cast<uint32>(FMath::Max(0.,Now)/20.);
            if(static_cast<float>(HashCombine(GetTypeHash(MatchId),::GetTypeHash(Window))%1000u)/1000.f<FMath::Abs(Share))
                ParkCount=FMath::Clamp(ParkCount+(Share>0.f?1:-1),0,9);
        }
        FVector Ref=Body->GetActorLocation();double RefAt=-1;
        for(const auto& Entry:Shared.Entries)if(Entry.Seen.Team==1&&Entry.Seen.Target&&Entry.Seen.At>RefAt){RefAt=Entry.Seen.At;Ref=U(Entry.Seen.Position);}
        TArray<AMannequinAICharacter*,TInlineAllocator<10>> Order;for(auto* X:Bodies)if(X!=Body)Order.Add(X);
        Order.Sort([&](const AMannequinAICharacter& A,const AMannequinAICharacter& C){return FVector::DistSquared2D(A.GetActorLocation(),Ref)>FVector::DistSquared2D(C.GetActorLocation(),Ref);});
        TArray<TWeakObjectPtr<AMannequinAICharacter>> Next;
        for(int32 I=0;I<FMath::Min(ParkCount,Order.Num());++I)
        {
            Next.Add(Order[I]);
            // Re-hold a parked body whose order something else changed since the last review.
            if(!Mine.Parked.ContainsByPredicate([&](const TWeakObjectPtr<AMannequinAICharacter>& W){return W.Get()==Order[I];})||
               Order[I]->GetMultiplayCommand()!=EMultiplayMannequinCommand::HoldPosition)
                GM->AssignMannequinCommand(Order[I],EMultiplayMannequinCommand::HoldPosition);
        }
        for(const auto& Old:Mine.Parked)if(AMannequinAICharacter* X=Old.Get();X&&X!=Body&&!Next.Contains(Old))
            GM->AssignMannequinCommand(X,EMultiplayMannequinCommand::Patrol);
        Mine.Parked=MoveTemp(Next);
    }
}

// [진단 전용, 결과에 영향 없음] 교착 중 10초마다 "[BotStall]" 로그.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 2107~2114행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::LogMannequinStall(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,ProjectBots::Director& Dir,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,const ProjectBots::MatchScript& Script,double Now,bool Stalled,AMannequinAICharacter* Settle)
{
    using namespace ProjectBots;
    if(Stalled&&Now>=Mine.StallLogAt)
    {
        Mine.StallLogAt=Now+10.;int32 Frozen=0;for(auto* X:Bodies)Frozen+=X->IsFrozenBySurvivorVision();
        const auto* Focus=Brains.Find(Body);
        UE_LOG(LogTemp,Display,TEXT("[BotStall] Mannequin=%s L%d Plan=%s Bodies=%d Frozen=%d ViewedFrozen=%d Knows=%d Manual=%d Plays=%d Settle=%d"),
            *Spec.BotId.Left(8),Level.Level,ANSI_TO_TCHAR(MatchScript::Name(Script.Mannequin)),Bodies.Num(),Frozen,Body->IsFrozenBySurvivorVision(),
            Focus&&Focus->Target.IsValid()&&Now-Focus->SeenAt<=Level.Memory,Body->IsManualControlEnabled(),Dir.ActiveCount(),Settle!=nullptr);
    }
}

// 모든 몸으로 출구 찾기, 콤보 학습 결과 기록. 모든 마네킹 봇.
// 12-18 TickMannequin에서 줄 그대로 옮김(원래 2115~2119행, 동작 불변). 계산 순서 · 무작위 수 순서는 부르는 자리에서 그대로다.
void UProjectMatchBots::TrackMannequinExitsAndCombos(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now)
{
    using namespace ProjectBots;
    // Every body is this player's eyes for finding exits.
    {TArray<APawn*,TInlineAllocator<10>> Eyes;for(auto* X:Bodies)Eyes.Add(X);DiscoverExits(Mine,Spec,Eyes,Level,Now);}
    // Combo feedback: a play worked for the mannequin if it ended close on a known survivor.
    if(const auto* Focus=Brains.Find(Body))
        TrackLearning(Mine,Level,Now,Focus->Target.IsValid()&&Now-Focus->SeenAt<=Focus->Policy.Profile.Memory&&FVector::Dist2D(Body->GetActorLocation(),Focus->Known)<900.f);
}

void UProjectMatchBots::ResetBehaviourMetrics(){GSurvivorBehaviour={};GMannequinBehaviour={};GLostAt.Reset();GLastTactic.Reset();}
FString UProjectMatchBots::BehaviourMetricsLine(const TCHAR* Side)
{
    const FSideBehaviour& Data=FCString::Strcmp(Side,TEXT("Mannequin"))==0?GMannequinBehaviour:GSurvivorBehaviour;
    int32 Changes=0;for(const auto& Pair:Data.Tactics)Changes+=Pair.Value;
    double Entropy=0;FString Kinds;
    for(const auto& Pair:Data.Tactics){const double P=Changes>0?double(Pair.Value)/Changes:0.;if(P>0)Entropy-=P*FMath::Log2(P);Kinds+=FString::Printf(TEXT("%s%d:%d"),Kinds.IsEmpty()?TEXT(""):TEXT(","),Pair.Key,Pair.Value);}
    return FString::Printf(TEXT("Side=%s MoveSec=%.1f ClumpSec=%.1f Reacquires=%d ReacquireSec=%.1f TacticChanges=%d TacticKinds=%d TacticEntropy=%.3f HabitFlank=%d FleePredict=%d RestHunt=%d CpuMs=%.1f CpuCalls=%d CpuUsPerCall=%.1f Tactics=%s"),
        Side,Data.MoveSec,Data.ClumpSec,Data.Reacquires,Data.ReacquireSec,Changes,Data.Tactics.Num(),Entropy,Data.HabitFlank,Data.FleePredict,Data.RestHunt,
        1000.*Data.CpuSec,Data.CpuCalls,Data.CpuCalls>0?1.e6*Data.CpuSec/Data.CpuCalls:0.,Kinds.IsEmpty()?TEXT("none"):*Kinds);
}

int& ProjectBots::AblationMask(){static int Value=0;return Value;} // One copy for the game and editor modules (see the header).
// Balance-test switches (12-19 fix): defined here so the simulation (editor DLL) and the bots (this DLL) share one copy.
int& ProjectBots::Difficulty::Probe(){static int Value=0;return Value;}
int& ProjectBots::ParkOverride(){static int Value=-1;return Value;}
bool& ProjectBots::HumanTeamOverride(){static bool Value=false;return Value;}
bool& ProjectBots::ReferenceStandIns(){static bool Value=false;return Value;}
int& ProjectBots::SoloDiagnostic(){static int Value=0;return Value;}
ProjectBots::SweepSetting& ProjectBots::SweepOverride(){static SweepSetting Value;return Value;}

SIZE_T UProjectMatchBots::GetDebugAllocatedSize() const
{
    // 12-24 complexity tool (measurement only): the bots' per-body memory and objectives, nested arrays included. Learned habits
    // live outside this object (exported per floor), so they are not counted here.
    SIZE_T Bytes=Brains.GetAllocatedSize()+Objectives.GetAllocatedSize();
    for(const auto& Entry:Brains)Bytes+=Entry.Value.Path.GetAllocatedSize()+Entry.Value.FlickerSpots.GetAllocatedSize()+Entry.Value.Threats.GetAllocatedSize();
    return Bytes;
}
