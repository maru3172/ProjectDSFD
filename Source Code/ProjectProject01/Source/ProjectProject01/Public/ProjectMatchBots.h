#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "PlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ProjectAdaptiveBotPolicy.h"
#include "ProjectMatchBotTypes.h"
#include "MultiplayTestPlayerController.h"
struct FMultiplayTestServerPlayerRecord;
#include "ProjectMatchBots.generated.h"

class AMannequinAICharacter; // TickMannequin 행동 함수 선언용(2026-12-18)

UCLASS()
class PROJECTPROJECT01_API UProjectMatchBotMovement final : public UCharacterMovementComponent
{
    GENERATED_BODY()
public:
    virtual void TickComponent(float Delta,ELevelTick Kind,FActorComponentTickFunction* TickFunction) override;
protected:
    virtual void ServerAutonomousProxyTick(float Delta) override;
private:
    FVector ServerInput=FVector::ZeroVector;
};

UCLASS(NotBlueprintable)
class PROJECTPROJECT01_API AProjectMatchBotCharacter final : public APlayerCharacter
{
    GENERATED_BODY()
public:
    AProjectMatchBotCharacter(const FObjectInitializer& Initializer=FObjectInitializer::Get());
    void SetBotSprint(bool Sprint){SetSprinting(Sprint);}
    /** Wear the match's default survivor look (mesh, animation, materials, capsule). Runs on server AND
     *  clients: component assets are not replicated, so a server-only copy left bots invisible to players. */
    bool ApplyDefaultPawnAppearance();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
private:
    bool bAppearanceApplied=false;
};

/** A bot's own growth: self-made combos and self-tuned play knobs. Kept across floors and, through the
 *  backend, across matches (one pool per role and level, split by play style). Always level-capped. */
struct FProjectBotExperience
{
    ProjectBots::ComboBook Combos;
    ProjectBots::PlayTuning Tuning;
};

/** What the bots learned on one floor and keep for the next: opponent habits (by player identity, since
 *  pawns are recreated) and the in-match relief. Personality/style need no carrying: they derive from the bot id. */
struct FProjectBotLearning
{
    TMap<FString,ProjectBots::Pattern> SurvivorHabits; // Mannequin team's learning, keyed by survivor UserId.
    ProjectBots::Relief MannequinRelief,SurvivorRelief;
    TMap<FString,FProjectBotExperience> Experience; // Keyed by bot id.
    int32 FloorDepth=0; // Floor these were learned on (0 = first floor of the match).
    double SavedWorldSeconds=0,SavedRealSeconds=0;
};

struct FProjectMatchBotBrain
{
    ProjectBots::Policy Policy;
    TWeakObjectPtr<AActor> Target;
    FVector Known=FVector::ZeroVector;
    TArray<FVector> Path;
    int32 PathIndex=0;
    double SeenAt=-100,ReactAt=0,SenseAt=0,PathAt=0,AttackAt=0,CommandAt=0;
    // Mannequin player bot: when it may next raise a working fire shutter in front of the body it views, and since when the
    // chase has been stuck at one (it reacts like a person: a moment later, not on the frame it arrives).
    double ShutterAt=0,ShutterSince=-1;
    // Lowering a shutter (survivor: behind itself; mannequin: in front of a runner). The pass it rolled for, the shutter
    // it chose to lower, and since when it has been turning to it.
    TWeakObjectPtr<AActor> ShutterRolled,ShutterToClose,ShutterLogged;double ShutterCloseSince=-1,ShutterScanAt=0;
    // Flickering reactive lights this bot can see (a crowd of bodies nearby), refreshed twice a second.
    TArray<FVector,TInlineAllocator<4>> FlickerSpots;double LightScanAt=0,TellLogAt=0,BrokenScanAt=0;bool FloorLogged=false;
    // Own tells a survivor minds (B05 dust, B02 trail, B03 red light; see TickSurvivor).
    FVector DustAnchor=FVector::ZeroVector,DustStepTo=FVector::ZeroVector;double DustAnchorSince=-1,DustStepUntil=0,TrailYieldUntil=0,TrailRolledAt=-100;
    double ApartSince=-1,ApartRollAt=0,RegroupUntil=0;bool DustRolled=false,DryRolled=false,DryCare=false;float DryLast=1.f;
    // Rescue mode: the detention it rolled for, whether it goes, the first press and when the second one lands.
    // Basement side trip: the stairs it is heading for, roll timers, how long it stays below, and whether the way back
    // up counts as its exit yet (read by ChooseObjective).
    TWeakObjectPtr<AActor> TripTo;double TripRollAt=0,TripFollowAt=0,StayUntil=-1,BlockedSince=-1,TripLogAt=0;bool TripReady=false,TripFleeing=false;
    TWeakObjectPtr<AActor> RescueFor;bool RescueGoing=false;double RescuePressAt=-1,RescueSecondAt=-1,RescueRetryAt=0,RescueLogAt=0;
    // Cached environment-based tactic point and rest-spot hunt state.
    FVector TacticGoal=FVector::ZeroVector,TacticKnown=FVector::ZeroVector;
    double TacticAt=-100,SpotIgnoreUntil=0;
    uint8 TacticFor=255;
    // Human behaviour layer: gaze spring, corner peeks, glances and "go check where it vanished".
    ProjectBots::Gaze Gaze;
    FVector PeekDirection=FVector::ZeroVector,GlanceDirection=FVector::ZeroVector,LostCheck=FVector::ZeroVector;
    double PauseUntil=0,PeekCooldown=0,GlanceUntil=0,NextGlanceAt=0,LostCheckUntil=0;
    double RetargetAt=0,HearAt=0,FrozenSince=-1,PlayCheckAt=0;
    // Survivor craft: every mannequin actually seen recently (not just the nearest), and whether a
    // teammate is currently freezing it; discipline is re-rolled every few seconds by level.
    struct FSeenThreat{TWeakObjectPtr<AActor> Actor;FVector Position=FVector::ZeroVector;double At=-100;bool Covered=false;};
    TArray<FSeenThreat> Threats;
    double DisciplineUntil=0,SoloCheckAt=0;
    bool Disciplined=false;
    // Emotion edges (near miss -> shaken -> "phew"), fidgeting while waiting, per-match condition refresh.
    bool WasNear=false,Shaken=false;
    bool RelayLogged=false,RearGuardOn=false; // Level-5 rear-guard diagnostics (edges only).
    bool CaughtLogged=false; // "[BotCaught]" written once when this survivor is caught, by any body (2026-12-05 diagnostics).
    double IdleSince=-1,FidgetAt=0,ShuffleUntil=0,ConditionAt=-100,BreatheUntil=0,PressedAt=-100;
    // Gaze budget: a stare is held only so long, then the eyes leave it for a beat (the mannequin's window).
    double WatchSince=-1,LookAwayUntil=0;
    double ShoulderAt=0,ShoulderUntil=0;int32 ShoulderChecks=0; // Shoulder check (2026-12-26): next check, glance end, checks so far.
    double NoPathSince=-1; // Has a goal, is not holding, yet cannot move toward it.
    // Stranded walk-out: every path has failed this long (not reset by goal re-picks); where it walks meanwhile.
    double StrandedSince=-1,StrandedPlanAt=0;FVector StrandedTo=FVector::ZeroVector;
    // Off the walkable area (checked once a second): there no goal can be picked at all, which also counts as stranded.
    double OffNavCheckAt=0;bool OffNav=false;
    // Stuck watchdog: barely moved for a while outside a deliberate hold -> go somewhere else.
    FVector AnchorAt=FVector::ZeroVector;
    double AnchorTime=-1,UnstickUntil=0;
    double LongFreezeAt=-100; // Mannequin body: last moment it had been held frozen for a while (FakeRetreat).
    FVector FidgetLook=FVector::ZeroVector,ShuffleTo=FVector::ZeroVector;
    bool WasPeeking=false;
    // Look back while stopped (see TickSurvivor).
    bool WasHolding=false;double BackCheckAt=0,BackCheckUntil=0;FVector BackDirection=FVector::ZeroVector;
    float PreviousYaw=0;
    bool Initialized=false,Visible=false,Recovering=false,TacticFound=false,HadKnowledge=false;
};

/** Server-only execution adapter. Shares decision code, never the tutorial mode or practice UI. */
UCLASS()
class PROJECTPROJECT01_API UProjectMatchBots final : public UObject
{
    GENERATED_BODY()
    friend class FProjectMatchBotsRuntimeTest;
    friend class FProjectActualBotMatchEditorTest;
    friend class FProjectBotSimulationTest;
    friend class FProjectRescueRulesTest; // Sets a roster to make a bot match.
public:
    // Mannequins this match puts on the map for the frozen bot roster (ProjectBots::MannequinsFor); Standard without a bot makeup.
    // Match decides between two neighbouring numbers where a level asks for something in between: the same on every floor.
    static int32 MannequinCountFor(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,int32 Standard);
    bool AcceptRoster(const FString& Room,const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,FString& Error);
    void Tick(float Delta);
    const TArray<FProjectMatchBotSpec>& GetRoster()const{return Specs;}
    const FString& GetRoomId()const{return SourceRoom;}
    bool HasRoster()const{return !Specs.IsEmpty();}
    /** Level travel: hand learned habits and relief to the next floor's adapter. */
    TSharedPtr<FProjectBotLearning> ExportLearning()const;
    void ImportLearning(const FProjectBotLearning& Learning);
    /** Match end: this match's growth merged into each role/level pool the bots arrived with. */
    TArray<FProjectBotExperienceUpload> ExportExperience()const;
    /** Pool text: "v1" then "|style;from-to-score10,...;play-duration100-reach100,..." per play style. */
    static FString EncodeExperience(const TMap<uint8,FProjectBotExperience>& Styles);
    static bool DecodeExperience(const FString& Text,TMap<uint8,FProjectBotExperience>& Styles);
    static uint8 StyleOf(const FProjectMatchBotSpec& Spec);
    /** Ablation test only (2026-12-19): per-side behaviour counters of the current simulated match (Side: Survivor or Mannequin). */
    static void ResetBehaviourMetrics();
    static FString BehaviourMetricsLine(const TCHAR* Side);
    /** A survivor's team ping (human or bot): bots look, learn the exit, or come to help. */
    void HearPing(class AMultiplayTestPlayerController* Sender,uint8 Type,const FVector& Location); // Type: EProjectProject01PingType
    /** Rescue mode: the alarm every player hears; mannequin bots may send their body to look. */
    void HearRescueAlarm(const FVector& Location);
    /**
     * Item roguelike: what a player sees from an info card or an item light reaches the bot too (the light the server
     * sends a person goes to the bot's judgment instead). Survivor bots: a body near the spot counts as seen, else an
     * exit there becomes known. Mannequin bots: the viewed body goes to look there.
     */
    void GiveRogueInfo(class AMultiplayTestPlayerController* PC,const FVector& At);
    /** Custom game "staying hidden gives you away": the warning a person gets; the bot steps out of the spot. */
    void StepAwayFromHide(class AMultiplayTestPlayerController* PC);
    /** Custom game broken escalators: refused once, this way is given up for the floor (as a person would). */
    void LearnBrokenWay(class AMultiplayTestPlayerController* PC,AActor* Way);
    /** A bot's level by its match user id ("Bot:<id>"), 3 when unknown. */
    int32 LevelOf(const FString& UserId)const;
    /** Simulation only: this survivor bot stands in for a person (ladder M/P cells; not the P helper). Always false in play. */
    bool StandsInForPerson(const class AMultiplayTestPlayerController* PC)const;
    /** A human survivor left mid-match while alive and a human teammate still plays: a helper bot plays on from where
     *  they were, with the lives they had. Not part of the frozen roster (claims never list it, experience skips it). */
    bool AddStandIn(const FMultiplayTestServerPlayerRecord& Leaver);
    /** The leaver came back within the grace: hands back the stand-in's place, lives and state and removes it. */
    bool ReleaseStandIn(const FString& UserId,FTransform& Where,int32& Lives,EMultiplayTestSurvivorState& State);
    /** The grace ran out (desertion): the stand-in plays the rest of the match. */
    void KeepStandIn(const FString& UserId);
    bool HasStandInFor(const FString& UserId)const{return StandInFor.FindKey(UserId)!=nullptr;}
    bool IsStandIn(const class AController* PC)const{if(!PC)return false;for(const auto& Spec:StandIns)if(Controllers.FindRef(Spec.BotId).Get()==PC)return true;return false;}
    /** Level travel: stand-ins (and whose place each one holds) continue on the next floor. */
    const TArray<FProjectMatchBotSpec>& GetStandIns()const{return StandIns;}
    const TMap<FString,FString>& GetStandInOwners()const{return StandInFor;}
    void AcceptStandIns(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,const TMap<FString,FString>& Owners);
private:
    class AMultiplayTestGameMode* Mode()const;
public:
    /** 12-24 complexity tool (measurement only). */
    SIZE_T GetDebugAllocatedSize() const;
private:
    bool SpawnParticipants();
    class AMultiplayTestPlayerController* SpawnOne(const FProjectMatchBotSpec& Spec,bool Arrival);
    void TickSurvivor(class AMultiplayTestPlayerController* PC,const FProjectMatchBotSpec& Spec,float Delta);
    void TickMannequin(class AMultiplayTestPlayerController* PC,const FProjectMatchBotSpec& Spec,float Delta);
    void Sense(APawn* Observer,AActor* Target,uint32 Team,FProjectMatchBotBrain& Brain,bool Visible,bool HumanAlly=false);
    // Viewer: the body asking (used only by the Shared ablation, see ProjectBots::Ablate).
    ProjectBots::Context Context(const FProjectMatchBotBrain& Brain,bool Mannequin,uint32 Viewer=0)const;
    bool Move(APawn* Pawn,FProjectMatchBotBrain& Brain,const FVector& Goal,float Delta,bool FaceTravel=true,bool Calm=false);
    FRotator HumanLook(FProjectMatchBotBrain& Brain,const FRotator& Current,const FRotator& Target,float Delta);
    void InitializeBrain(FProjectMatchBotBrain& Brain,const FProjectMatchBotSpec& Spec,uint32 Salt);
    // Origin/Preferred/WantsSight override the defaults for play-specific points; CacheKey separates them from tactics.
    bool ChooseTacticPoint(APawn* Pawn,FProjectMatchBotBrain& Brain,ProjectBots::Action Tactic,bool Mannequin,float Radius,FVector& Goal,
        const FVector* Origin=nullptr,const FVector* Preferred=nullptr,bool WantsSight=false,uint8 CacheKey=255);
    bool Hear(APawn* Listener,AActor* Source,float Mistake,FVector& Heard)const;
    void ScanObjectives();
    void TrackRelief(double Now);
    int32 TeamPlays(const FString& Role,const FString& Except)const;
    AActor* ChooseObjective(APawn* Pawn,const FProjectMatchBotBrain& Brain,const FProjectMatchBotSpec& Spec,bool Varied,const AActor* Avoid,FVector& Goal,FVector& Look);
    TArray<FProjectMatchBotSpec> Specs;
    TArray<FProjectMatchBotSpec> StandIns;
    TMap<FString,FString> StandInFor; // Stand-in bot id -> the user whose place it holds while they may still return.
    TMap<FString,TWeakObjectPtr<class AMultiplayTestPlayerController>> Controllers;
    TMap<TWeakObjectPtr<AActor>,FProjectMatchBotBrain> Brains;
    TArray<TWeakObjectPtr<AActor>> Objectives;
    ProjectBots::SharedSenses Shared;
    FString SourceRoom,MatchId;
    int32 FloorDepth=0; // How many floors down this match is (ProjectBots::FloorResolve).
    // Progress clock for stalemates (ProjectBots::StallSeconds): survivors closing on exits, catches, escapes.
    double LastProgressAt=-1,StallLogAt=0;
    int32 LastOutcomeCount=-1;
    TMap<FString,float> ClosestToExit; // Per survivor bot: best distance to its current exit so far.
    TMap<FString,TWeakObjectPtr<AActor>> ProgressExit;
    void NoteProgress(double Now);
    // A walkable point inside an exit volume (overlap triggers it), cached per volume.
    FVector InsideGoal(const AActor* Objective);
    TMap<TWeakObjectPtr<const AActor>,FVector> InsideGoals;
    bool IsStalled(const ProjectBots::Difficulty& Level,double Now)const{return LastProgressAt>=0&&Now-LastProgressAt>ProjectBots::StallSeconds(Level);}
    bool Spawned=false,Failed=false,ScannedObjectives=false;
    double SwitchBodyAt=0,PruneBrainsAt=0;
    // Telegraphed plays per bot identity (signal -> execute -> cooldown).
    struct FBotPlayState
    {
        ProjectBots::Director Director;
        TWeakObjectPtr<AActor> Subject,Helper,Objective;
        FVector Point=FVector::ZeroVector,Point2=FVector::ZeroVector;
        ProjectBots::Action Side=ProjectBots::Action::FlankLeft;
        double StepUntil=0; // StepApproach: end of the current advance/statue phase.
        bool Stepping=false;
        ProjectBots::ComboBook Combos; // Self-made play chains, learned from what worked.
        ProjectBots::PlayTuning Tuning; // Self-tuned duration/reach per play.
        uint32 ActiveMask=0;           // Plays running at the last check, to notice which ones started/ended.
        bool ExperienceLoaded=false;   // Stored experience applied (or carried from the previous floor).
        ProjectBots::Mood Mood;        // Fear (survivor) and frustration (mannequin).
        // Map knowledge on this floor: exits are known only once seen, told or pinged.
        TSet<TWeakObjectPtr<AActor>> KnownExits;
        bool ExitsSeeded=false;
        double ExitScanAt=0,ExploreUntil=0;
        FVector ExploreGoal=FVector::ZeroVector;
        TArray<FVector> Visited;
        // Pings: one queued call-out at a time (a person reacts before pressing the key), plus a teammate's call for help.
        double PingReadyAt=0,PingDueAt=-1,HelpUntil=0;
        uint8 PingKind=0;
        FVector PingPoint=FVector::ZeroVector,HelpPoint=FVector::ZeroVector;
        int32 Sweep=0; // SearchSweep/ExitSweep: index of the current point.
        double HelperSentAt=-100; // Mannequin: last time a free body was sent in while the viewed one was held frozen.
        // Mannequin: bodies a lower-level player leaves parked (existing Hold command), and when that was last reviewed.
        TArray<TWeakObjectPtr<class AMannequinAICharacter>> Parked;
        double ParkCheckAt=0,EndgameSince=-1;
        // Last survivor's way out (ProjectBots::LoneApproach) and its working state.
        uint8 Lone=255; // 255 = not chosen yet.
        bool LoneGuarded=false;
        double LoneSince=0,LoneCheckAt=0;
        FVector LonePoint=FVector::ZeroVector;
        TWeakObjectPtr<AActor> LoneAvoid; // The guarded exit a detour stays away from.
        double StallLogAt=0; // Next diagnostic line while the match is stalled.
        // Affix countdowns read this match (0 shift, 1 rush, 2 quake, 3 closing): showing last tick, and heeded.
        bool ForecastWas[4]={},ForecastHeed[4]={};
        double GuardRollAt=0; // Broken escalators: next time the mannequin bot may send a body to a working way.
        // Exits it could not find a way to (no path from here): skipped for a while so another exit is tried.
        TMap<TWeakObjectPtr<AActor>,double> UnreachableUntil;
        // Pair plays run on both partners: the starter holds the Director slot, the partner follows this.
        uint8 PartnerPlay=0;
        double PartnerStart=0,PartnerUntil=0;
        bool PartnerLead=false;
        float PartnerSide=0;
    };
    TMap<FString,FBotPlayState> Plays;
    // Feed started/ended plays to the bot's combo book and tuning; Worked judges the outcome from the bot's own side.
    static void TrackLearning(FBotPlayState& State,const ProjectBots::Difficulty& Level,double Now,bool Worked);
    // First tick of a bot: apply its style's stored experience, capped to its level.
    static void LoadExperience(FBotPlayState& State,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level);
    // Map knowledge: seeded by familiarity on first use, then grown by sight (Eyes) and teammates.
    bool KnowsExit(FBotPlayState& State,const FProjectMatchBotSpec& Spec,const AActor* Exit,const ProjectBots::Difficulty& Level);
    // Returns an exit found by this scan (to call out), or null.
    AActor* DiscoverExits(FBotPlayState& State,const FProjectMatchBotSpec& Spec,TArrayView<APawn* const> Eyes,const ProjectBots::Difficulty& Level,double Now);
    // Nearest known exit to a point, or null.
    AActor* NearestKnownExit(FBotPlayState& State,const FProjectMatchBotSpec& Spec,const FVector& From,const ProjectBots::Difficulty& Level);
    // A reachable spot away from where this bot has already been.
    bool ChooseExploreGoal(APawn* Pawn,FBotPlayState& State,double Now,FVector& Goal);
    // Queue/send a ping through the real team-ping path.
    void QueuePing(FBotPlayState& State,const ProjectBots::Difficulty& Level,const ProjectBots::Persona& Who,uint8 Kind,const FVector& At,double Now,float U);
    void FlushPing(class AMultiplayTestPlayerController* PC,FBotPlayState& State,double Now);
    float ConditionOf(const FProjectMatchBotSpec& Spec)const;
    // This match's team plans (same on every floor: derived from the match id).
    ProjectBots::MatchScript ScriptOf()const{return ProjectBots::MatchScript::For(GetTypeHash(MatchId)^0x5bd1e995u);}
    // Habits from the previous floor, re-attached to a survivor the first time its new pawn is seen.
    TMap<FString,ProjectBots::Pattern> PendingSurvivorHabits;
    // In-match relief for the human side facing each bot team, fed by observed setbacks.
    ProjectBots::Relief MannequinRelief,SurvivorRelief;
    struct FRecordWatch{int32 Deaths=-1,Captures=0;uint8 State=255;double CapturedAt=0;}; // State: EMultiplayTestSurvivorState
    TMap<FString,FRecordWatch> RecordWatch;
    TSet<TWeakObjectPtr<AActor>> CoveringSurvivors;
    FString BaitBotId;
    double ReliefScanAt=0,CoverScanAt=0,BaitUntil=0;
    // TickSurvivor 행동 함수 (2026-12-18 분리, 동작 불변). 각 정의 위 주석에 걸리는 라인 · 팀 조건.
    void LogSurvivorCaught(class AMultiplayTestPlayerController* PC,const FProjectMatchBotSpec& Spec,class AProjectMatchBotCharacter* Pawn);
    void UpdateSurvivorPlan(const ProjectBots::MatchScript& Script,const ProjectBots::Difficulty& Level,FProjectMatchBotBrain& B,bool TeamPlay,float& PlanStrength);
    void UpdateSurvivorEndgameUrgency(class AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,FProjectMatchBotBrain& B,float& Urgency);
    ProjectBots::LoneApproach ChooseSurvivorLoneWay(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now,bool Rush);
    void SenseSurvivorThreats(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,class AMultiplayTestGameMode* GM,class UWorld* World,class AMultiplayTestPlayerController* BuddyPC,bool HumanTeam,double Now);
    void TrackSurvivorComboFeedback(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,class AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,double Now);
    void UpdateSurvivorExitKnowledge(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now,bool HumanAlly,bool BotBuddy,const FString& BuddyBotId);
    void HearSurvivorFootsteps(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,ProjectBots::Director& Dir,class UWorld* World,const ProjectBots::Difficulty& Level,double Now,float ReliefNow,float Mistake,TFunctionRef<bool(ProjectBots::Play)> Want);
    void UpdateSurvivorFear(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,class AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,const ProjectBots::Persona& Quirks,const ProjectBots::Context& C,bool HumanAlly,double Now);
    void RunSurvivorTeamPlays(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,ProjectBots::Director& Dir,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now,float ReliefNow,float Skill,bool Knows,bool TeamPlay,bool BotBuddy,class APlayerCharacter* Buddy,bool Runner,TFunctionRef<bool(ProjectBots::Play)> Want);
    void ScanFlickeringLights(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,class UWorld* World,double Now);
    void ScanPlaygroundEscalators(class AMultiplayTestPlayerController* PC,class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,class AMultiplayTestGameMode* GM,class UWorld* World,const ProjectBots::Difficulty& Level,double Now);
    void AvoidPlaygroundFire(class AProjectMatchBotCharacter* Pawn,FProjectMatchBotBrain& B,const FProjectMatchBotSpec& Spec,class AMultiplayTestGameMode* GM,class UWorld* World,double Now,TArray<ProjectBots::ThreatView,TInlineAllocator<6>>& DangerViews);
    // TickMannequin 행동 함수 (2026-12-18 분리, 동작 불변). 각 정의 위 주석에 걸리는 라인 · 팀 조건.
    void CountMannequinOpponents(class AMultiplayTestGameMode* GM,bool& SoloHuman,int32& SurvivorTotal,int32& ActiveCount);
    float MannequinExitThreat(FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now);
    void GuardWorkingEscalator(class AMultiplayTestPlayerController* PC,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,class AMultiplayTestGameMode* GM,class UWorld* World,const ProjectBots::Difficulty& Level,double Now);
    void SendFreeMannequinIn(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,const FProjectMatchBotBrain* Held,FBotPlayState& Mine,class AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,double Now,bool StuckFrozen,bool Blitz,float PlanStrength,TFunctionRef<bool(const AMannequinAICharacter*)> IsParked);
    AMannequinAICharacter* ChooseStalemateSettleBody(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,class AMultiplayTestGameMode* GM,double Now,bool Stalled,TFunctionRef<bool(const AMannequinAICharacter*)> IsParked);
    void ReviewParkedBodies(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,class AMultiplayTestGameMode* GM,const ProjectBots::Difficulty& Level,double Now,float Urgency,bool SoloHuman);
    void LogMannequinStall(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,ProjectBots::Director& Dir,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,const ProjectBots::MatchScript& Script,double Now,bool Stalled,AMannequinAICharacter* Settle);
    void TrackMannequinExitsAndCombos(AMannequinAICharacter* Body,const TArray<AMannequinAICharacter*>& Bodies,FBotPlayState& Mine,const FProjectMatchBotSpec& Spec,const ProjectBots::Difficulty& Level,double Now);
};
