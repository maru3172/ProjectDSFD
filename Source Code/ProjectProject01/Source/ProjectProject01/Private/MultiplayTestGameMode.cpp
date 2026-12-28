// File: Source/ProjectProject01/Private/MultiplayTestGameMode.cpp
// Build target: ProjectProject01Server / ProjectProject01

#include "MultiplayTestGameMode.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProjectAffixRuntime.h"

#include "MannequinAICharacter.h"
#include "ProjectAiGrid.h"
#include "ProjectAiShadow.h"
#include "MannequinAIController.h"
#include "AIController.h"
#include "MultiplayTestPlayerController.h"
#include "PlayerCharacter.h"
#include "ProjectProject01TuningData.h"
#include "ProjectProject01DiagnosticsSubsystem.h"
#include "ProjectProject01GameInstance.h"
#include "ProjectProject01RoleSpawnPoint.h"
#include "ProjectProject01Tutorial.h"
#include "ProjectProject01Elevator.h"
#include "ProjectProject01VersionContract.h"
#include "Components/CapsuleComponent.h"
#include "Engine/TriggerBox.h"
#include "ProjectProject01LevelTransitionTrigger.h"
#include "ProjectMatchBots.h"
#include "ProjectOpenObserver.h"
#include "ProjectMatchReplay.h"
#include "EngineUtils.h"
#include "FireShutterActor.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "ProjectPlaygroundFire.h"
#include "Engine/NetDriver.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "ProjectProject01VoiceChatSubsystem.h"
#include "UObject/ConstructorHelpers.h"
#include "ProjectRuleVote.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

DEFINE_LOG_CATEGORY(LogProjectProject01Multiplayer);

namespace
{
	float PatrolHandoffDistance(float Configured, float Acceptance, float CapsuleRadius, float Speed, float Interval, float Braking)
	{
		const float TravelBeforeNextCheck = FMath::Max(0.0f, Speed) * FMath::Max(0.01f, Interval) * 2.0f;
		const float BrakingDistance = FMath::Square(FMath::Max(0.0f, Speed)) / (2.0f * FMath::Max(1.0f, Braking));
		return FMath::Max(Configured, Acceptance + CapsuleRadius + TravelBeforeNextCheck + BrakingDistance + 20.0f);
	}
	bool IsWithinMannequinManualAttackRange(const FVector& Offset, const float Range)
	{
		return FMath::IsFinite(Range) && Range > 0.0f && !Offset.ContainsNaN() &&
			Offset.SizeSquared() <= FMath::Square(static_cast<double>(Range));
	}

	struct FMatchResolutionSummary
	{
		int32 SurvivorCount = 0;
		int32 ResolvedCount = 0;
		int32 EliminatedCount = 0;

		bool IsComplete() const { return SurvivorCount > 0 && ResolvedCount == SurvivorCount; }
		bool DidMannequinWin() const { return IsComplete() && EliminatedCount == SurvivorCount; }
		bool DidAllEscape() const { return IsComplete() && EliminatedCount == 0; }
	};

	FMatchResolutionSummary EvaluateMatchResolution(
		const TArray<EMultiplayTestSurvivorState>& SurvivorStates)
	{
		FMatchResolutionSummary Summary;
		Summary.SurvivorCount = SurvivorStates.Num();
		for (const EMultiplayTestSurvivorState State : SurvivorStates)
		{
			Summary.ResolvedCount += State == EMultiplayTestSurvivorState::Eliminated ||
				State == EMultiplayTestSurvivorState::Escaped ? 1 : 0;
			Summary.EliminatedCount += State == EMultiplayTestSurvivorState::Eliminated ? 1 : 0;
		}
		return Summary;
	}

	struct FLevelTransitionSummary
	{
		int32 ActiveCount = 0;
		int32 AdvancingCount = 0;

		bool CanTravel() const { return ActiveCount == 0 && AdvancingCount > 0; }
	};

	FLevelTransitionSummary EvaluateLevelTransition(
		const TArray<EMultiplayTestSurvivorState>& SurvivorStates)
	{
		FLevelTransitionSummary Summary;
		for (const EMultiplayTestSurvivorState State : SurvivorStates)
		{
			Summary.ActiveCount += State == EMultiplayTestSurvivorState::Active ? 1 : 0;
			Summary.AdvancingCount += State == EMultiplayTestSurvivorState::TransitionWaiting ? 1 : 0;
		}
		return Summary;
	}

	bool IsPointInsideVisionCone(
		const FVector& ViewOrigin,
		const FVector& ViewDirection,
		const FVector& TargetPoint,
		const float HalfAngleDegrees)
	{
		const FVector ToTarget = TargetPoint - ViewOrigin;
		if (ToTarget.IsNearlyZero() || ViewDirection.IsNearlyZero() || ToTarget.ContainsNaN() || ViewDirection.ContainsNaN())
		{
			return false;
		}

		const float MinimumDotProduct = FMath::Cos(FMath::DegreesToRadians(FMath::Max(0.0f, HalfAngleDegrees)));
		return FVector::DotProduct(ViewDirection.GetSafeNormal(), ToTarget.GetSafeNormal()) >= MinimumDotProduct;
	}

	bool IsLocalEditorPlaySession(const UWorld* World)
	{
#if WITH_EDITOR
		return IsValid(World) && World->WorldType == EWorldType::PIE;
#else
		return false;
#endif
	}

	FVector CalculateFollowFormationLocation(
		const FVector& LeaderLocation,
		const FVector& LeaderForward,
		const FVector& LeaderRight,
		const int32 FollowerIndex,
		const int32 FollowerCount,
		const float FollowDistance,
		const float FollowSeparation)
	{
		const float CenteredIndex = static_cast<float>(FollowerIndex) -
			(static_cast<float>(FMath::Max(0, FollowerCount - 1)) * 0.5f);
		return LeaderLocation
			- LeaderForward.GetSafeNormal2D() * FMath::Max(0.0f, FollowDistance)
			+ LeaderRight.GetSafeNormal2D() * CenteredIndex * FMath::Max(0.0f, FollowSeparation);
	}

	EMultiplayMannequinCommand ResolveCommandWithoutDetectedSurvivor(
		const EMultiplayMannequinCommand Command)
	{
		return Command == EMultiplayMannequinCommand::ChaseInDetectionRange
			? EMultiplayMannequinCommand::Patrol
			: Command;
	}

	float CalculatePatrolNoveltyScoreSquared(
		const FVector& Candidate,
		const TArray<FVector>& RecentTargets,
		const FVector& CurrentLocation)
	{
		if (RecentTargets.IsEmpty())
		{
			return FVector::DistSquared2D(Candidate, CurrentLocation);
		}

		float MinimumDistanceSquared = TNumericLimits<float>::Max();
		for (const FVector& RecentTarget : RecentTargets)
		{
			MinimumDistanceSquared = FMath::Min(
				MinimumDistanceSquared,
				static_cast<float>(FVector::DistSquared2D(Candidate, RecentTarget)));
		}
		return MinimumDistanceSquared;
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01ManualAttackRangeTest,
	"ProjectProject01.Multiplayer.ManualAttackRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01ManualAttackRangeTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Inside attack range is accepted"), IsWithinMannequinManualAttackRange(FVector(179.9, 0, 0), 180.0f));
	TestTrue(TEXT("Exact range boundary is accepted"), IsWithinMannequinManualAttackRange(FVector(180, 0, 0), 180.0f));
	TestFalse(TEXT("Outside attack range is rejected"), IsWithinMannequinManualAttackRange(FVector(180.1, 0, 0), 180.0f));
	TestTrue(TEXT("A larger tuning value changes the boundary"), IsWithinMannequinManualAttackRange(FVector(250, 0, 0), 300.0f));
	TestFalse(TEXT("A smaller tuning value changes the boundary"), IsWithinMannequinManualAttackRange(FVector(150, 0, 0), 100.0f));
	TestFalse(TEXT("Vertical distance is included"), IsWithinMannequinManualAttackRange(FVector(0, 0, 181), 180.0f));
	TestFalse(TEXT("Zero range disables manual attacks"), IsWithinMannequinManualAttackRange(FVector::ZeroVector, 0.0f));
	TestFalse(TEXT("Negative range never allows attacks"), IsWithinMannequinManualAttackRange(FVector(1, 0, 0), -180.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01SurvivorVisionConeTest,
	"ProjectProject01.Multiplayer.SurvivorVisionCone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01SurvivorVisionConeTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("A point directly ahead is inside the vision cone"),
		IsPointInsideVisionCone(FVector::ZeroVector, FVector::ForwardVector, FVector(100.0f, 0.0f, 0.0f), 55.0f));
	TestFalse(TEXT("A point directly behind is outside the vision cone"),
		IsPointInsideVisionCone(FVector::ZeroVector, FVector::ForwardVector, FVector(-100.0f, 0.0f, 0.0f), 55.0f));
	TestFalse(TEXT("An invalid zero-distance target is rejected"),
		IsPointInsideVisionCone(FVector::ZeroVector, FVector::ForwardVector, FVector::ZeroVector, 55.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01MatchResolutionTest,
	"ProjectProject01.Multiplayer.MatchResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01MatchResolutionTest::RunTest(const FString& Parameters)
{
	const FMatchResolutionSummary InProgress = EvaluateMatchResolution({
		EMultiplayTestSurvivorState::Eliminated,
		EMultiplayTestSurvivorState::Active });
	TestFalse(TEXT("One active survivor keeps the match in progress"), InProgress.IsComplete());

	const FMatchResolutionSummary MannequinVictory = EvaluateMatchResolution({
		EMultiplayTestSurvivorState::Eliminated,
		EMultiplayTestSurvivorState::Eliminated });
	TestTrue(TEXT("All eliminated survivors complete the match"), MannequinVictory.IsComplete());
	TestTrue(TEXT("All eliminated survivors produce a mannequin victory"), MannequinVictory.DidMannequinWin());

	const FMatchResolutionSummary MixedResolution = EvaluateMatchResolution({
		EMultiplayTestSurvivorState::Eliminated,
		EMultiplayTestSurvivorState::Escaped });
	TestTrue(TEXT("Escaped and eliminated survivors complete the match"), MixedResolution.IsComplete());
	TestFalse(TEXT("Any escaped survivor prevents a mannequin victory"), MixedResolution.DidMannequinWin());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01LevelTransitionResolutionTest,
	"ProjectProject01.Multiplayer.LevelTransitionResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01LevelTransitionResolutionTest::RunTest(const FString& Parameters)
{
	const FLevelTransitionSummary StillWaiting = EvaluateLevelTransition({
		EMultiplayTestSurvivorState::TransitionWaiting,
		EMultiplayTestSurvivorState::Active });
	TestFalse(TEXT("An active survivor keeps the first survivor waiting"), StillWaiting.CanTravel());

	const FLevelTransitionSummary BothAdvance = EvaluateLevelTransition({
		EMultiplayTestSurvivorState::TransitionWaiting,
		EMultiplayTestSurvivorState::TransitionWaiting });
	TestTrue(TEXT("Two waiting survivors may travel"), BothAdvance.CanTravel());
	TestEqual(TEXT("Two waiting survivors respawn in the next level"), BothAdvance.AdvancingCount, 2);

	const FLevelTransitionSummary OneSurvivorAfterPartnerDeath = EvaluateLevelTransition({
		EMultiplayTestSurvivorState::TransitionWaiting,
		EMultiplayTestSurvivorState::Eliminated });
	TestTrue(TEXT("One waiting survivor may travel after the partner is eliminated"),
		OneSurvivorAfterPartnerDeath.CanTravel());
	TestEqual(TEXT("Only the waiting survivor respawns after partner death"),
		OneSurvivorAfterPartnerDeath.AdvancingCount, 1);

	// "게임이 종료되었습니다" is announced only when every survivor got out.
	TestTrue(TEXT("All survivors escaped ends the game as an escape"),
		EvaluateMatchResolution({ EMultiplayTestSurvivorState::Escaped, EMultiplayTestSurvivorState::Escaped }).DidAllEscape());
	TestFalse(TEXT("One caught survivor is not an all-escape ending"),
		EvaluateMatchResolution({ EMultiplayTestSurvivorState::Escaped, EMultiplayTestSurvivorState::Eliminated }).DidAllEscape());
	TestFalse(TEXT("A survivor still playing is no ending yet"),
		EvaluateMatchResolution({ EMultiplayTestSurvivorState::Escaped, EMultiplayTestSurvivorState::Active }).DidAllEscape());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01MultiplayerMannequinAITest,
	"ProjectProject01.Multiplayer.MannequinAIStateAndFormation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01MultiplayerMannequinAITest::RunTest(const FString& Parameters)
{
	const float Handoff = PatrolHandoffDistance(90,60,42,600,0.2f,2048);
	TestTrue(TEXT("Handoff happens before overlap arrival and two AI update steps"), Handoff > 60+42+600*0.4f);
	TestTrue(TEXT("Faster patrols switch destinations earlier"), PatrolHandoffDistance(90,60,42,900,0.2f,2048) > Handoff);
	TestTrue(TEXT("An explicitly larger configured handoff is preserved"), PatrolHandoffDistance(1000,60,42,600,0.2f,2048) >= 1000);
	TestEqual(TEXT("Range chase returns to patrol when no survivor remains detected"),
		ResolveCommandWithoutDetectedSurvivor(EMultiplayMannequinCommand::ChaseInDetectionRange),
		EMultiplayMannequinCommand::Patrol);
	TestEqual(TEXT("Follow command remains follow when its temporary detection override ends"),
		ResolveCommandWithoutDetectedSurvivor(EMultiplayMannequinCommand::FollowMannequinPlayer),
		EMultiplayMannequinCommand::FollowMannequinPlayer);

	const FVector LeaderLocation = FVector::ZeroVector;
	const FVector First = CalculateFollowFormationLocation(
		LeaderLocation, FVector::ForwardVector, FVector::RightVector, 0, 3, 300.0f, 175.0f);
	const FVector Second = CalculateFollowFormationLocation(
		LeaderLocation, FVector::ForwardVector, FVector::RightVector, 1, 3, 300.0f, 175.0f);
	const FVector Third = CalculateFollowFormationLocation(
		LeaderLocation, FVector::ForwardVector, FVector::RightVector, 2, 3, 300.0f, 175.0f);
	TestTrue(TEXT("Every formation slot keeps at least the configured leader distance"),
		First.Size2D() >= 300.0f && Second.Size2D() >= 300.0f && Third.Size2D() >= 300.0f);
	TestTrue(TEXT("Adjacent formation slots keep the configured follower separation"),
		FVector::Dist2D(First, Second) >= 175.0f && FVector::Dist2D(Second, Third) >= 175.0f);

	const TArray<FVector> RecentPatrolTargets = {
		FVector(0.0f, 0.0f, 0.0f),
		FVector(1000.0f, 0.0f, 0.0f),
		FVector(2000.0f, 0.0f, 0.0f) };
	const float RepeatedAreaScore = CalculatePatrolNoveltyScoreSquared(
		FVector(2050.0f, 0.0f, 0.0f), RecentPatrolTargets, FVector::ZeroVector);
	const float UnvisitedAreaScore = CalculatePatrolNoveltyScoreSquared(
		FVector(4000.0f, 0.0f, 0.0f), RecentPatrolTargets, FVector::ZeroVector);
	TestTrue(TEXT("An unvisited patrol area scores higher than a recently visited area"),
		UnvisitedAreaScore > RepeatedAreaScore);
	return true;
}
#endif

AMultiplayTestGameMode::AMultiplayTestGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
    MatchBots=CreateDefaultSubobject<UProjectMatchBots>(TEXT("ServerMatchBots"));
    AffixRuntime=CreateDefaultSubobject<UProjectAffixRuntime>(TEXT("ServerAffixRuntime"));
    ItemRoguelike=CreateDefaultSubobject<UProjectItemRoguelikeRuntime>(TEXT("ServerItemRoguelike"));
	// 맵 구간 이동 때 접속을 끊거나 일회용 티켓을 다시 소비하지 않고 컨트롤러를 넘긴다.
	bUseSeamlessTravel = true;

	// 콘텐츠 Blueprint를 불러오지 못해도 네트워크 이동이 가능한 네이티브 Pawn으로 안전하게 대체한다.
	DefaultPawnClass = APlayerCharacter::StaticClass();

	static ConstructorHelpers::FClassFinder<APawn> PlayerPawnClassFinder(
		TEXT("/Game/MyProject/BP_PlayerCharacter"));
	if (PlayerPawnClassFinder.Succeeded())
	{
		DefaultPawnClass = PlayerPawnClassFinder.Class;
	}
	else
	{
		ensureMsgf(false,
			TEXT("MultiplayTestGameMode could not load /Game/MyProject/BP_PlayerCharacter. Falling back to APlayerCharacter."));
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("MultiplayTestGameMode could not load /Game/MyProject/BP_PlayerCharacter; using APlayerCharacter."));
	}

	PlayerControllerClass = AMultiplayTestPlayerController::StaticClass();
	ReplaySpectatorPlayerControllerClass = AProjectReplayController::StaticClass();
	MannequinPawnClass = AMannequinAICharacter::StaticClass();
	static ConstructorHelpers::FClassFinder<AMannequinAICharacter> MannequinPawnClassFinder(
		TEXT("/Game/MyProject/BP_MannequinAICharacter"));
	if (MannequinPawnClassFinder.Succeeded())
	{
		MannequinPawnClass = MannequinPawnClassFinder.Class;
	}
}

void AMultiplayTestGameMode::BeginPlay()
{
	Super::BeginPlay();
	AuthoritativeMatchPhase = EMultiplayTestMatchPhase::Waiting;
    if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>();Instance&&Instance->ServerMatchCarryover)
    {FString Error;AcceptCustomRules(Instance->ServerMatchCarryover->MatchId,Instance->ServerMatchCarryover->CustomRules,Error);
        // The rule-card vote happens once per match; later floors keep its card.
        EscortSurvivorWins=Instance->ServerMatchCarryover->EscortSurvivorWins;EscortMannequinWins=Instance->ServerMatchCarryover->EscortMannequinWins;
        EscortRoundsPlayed=Instance->ServerMatchCarryover->EscortRoundsPlayed;
        if(Instance->ServerMatchCarryover->bPlaygroundVoteDone){PlaygroundVote.bDone=true;if(!Instance->ServerMatchCarryover->PlaygroundVoteCard.IsEmpty())ApplyPlaygroundVoteCard(Instance->ServerMatchCarryover->PlaygroundVoteCard);}
        AcceptMatchAffixes(Instance->ServerMatchCarryover->MatchId,Instance->ServerMatchCarryover->Affixes,Error);
        // The item roguelike picks so far; this floor opens its own pick round.
        if(AcceptMatchMode(Instance->ServerMatchCarryover->MatchId,Instance->ServerMatchCarryover->Rogue.Mode,Error)&&ItemRoguelike)
            ItemRoguelike->Import(Instance->ServerMatchCarryover->Rogue);}
	InitializeRoleSpawnPoints();
	if (!AProjectProject01TutorialGameMode::IsTutorialWorld(GetWorld())) BindEscapeTriggers();
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UProjectProject01TuningSubsystem* TuningSubsystem = World->GetSubsystem<UProjectProject01TuningSubsystem>())
		{
			FMannequinAITuningRow Tuning;
			if (TuningSubsystem->GetMannequinTuning(Tuning))
			{
				ApplyMannequinTuning(Tuning);
			}
		}
	}
	bServerWorldInitialized = true;
    for(TActorIterator<AMultiplayTestPlayerController> It(GetWorld());It;++It)
        if(IsMannequinController(*It)&&!It->GetViewedMannequin())AssignRandomInitialMannequinView(*It);
    if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>();Instance&&Instance->ServerMatchCarryover&&!Instance->ServerMatchCarryover->Bots.IsEmpty())
    {
        FString Error;MatchBots->AcceptRoster(Instance->ServerMatchCarryover->BotRoomId,Instance->ServerMatchCarryover->MatchId,Instance->ServerMatchCarryover->Bots,Error);
        // Learned opponent habits and relief continue on the new floor (personality/style come from the bot id).
        if(Instance->ServerMatchCarryover->BotLearning)MatchBots->ImportLearning(*Instance->ServerMatchCarryover->BotLearning);
    }
    // Stand-ins for survivors who left alive (also in matches without a frozen bot roster).
    if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>();Instance&&Instance->ServerMatchCarryover)
        MatchBots->AcceptStandIns(Instance->ServerMatchCarryover->MatchId,Instance->ServerMatchCarryover->StandIns,Instance->ServerMatchCarryover->StandInOwners);
	if (GetNetMode() == NM_DedicatedServer)
		GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,[this]()
		{
			if (auto* Instance=GetGameInstance<UProjectProject01GameInstance>()) Instance->SendGameServerHeartbeat();
		}));
}

void AMultiplayTestGameMode::InitializeRoleSpawnPoints()
{
	if (!HasAuthority())
	{
		return;
	}

	const int32 SurvivorPointCount = GetRoleSpawnPoints(EProjectProject01SpawnRole::Survivor).Num();
	if (SurvivorPointCount < SurvivorSpawnCount)
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("MultiplayTest needs at least %d survivor role spawn points, but found %d. Missing players will use default PlayerStarts."),
			SurvivorSpawnCount, SurvivorPointCount);
	}
	InitializeMannequinSpawns();
}

TArray<AProjectProject01RoleSpawnPoint*> AMultiplayTestGameMode::GetRoleSpawnPoints(
	const EProjectProject01SpawnRole SpawnRole) const
{
	TArray<AProjectProject01RoleSpawnPoint*> Result;
	if (!IsValid(GetWorld()))
	{
		return Result;
	}
	for (TActorIterator<AProjectProject01RoleSpawnPoint> It(GetWorld()); It; ++It)
	{
		AProjectProject01RoleSpawnPoint* SpawnPoint = *It;
		if (IsValid(SpawnPoint) && SpawnPoint->GetSpawnRole() == SpawnRole)
		{
			Result.Add(SpawnPoint);
		}
	}
	return Result;
}

void AMultiplayTestGameMode::EnsureSurvivorStartPlan()
{
	UWorld* World = GetWorld();
	if (bSurvivorStartPlanned || !HasAuthority() || !IsValid(World)) return;
	bSurvivorStartPlanned = true;
	TArray<AProjectProject01RoleSpawnPoint*> Spots = GetRoleSpawnPoints(EProjectProject01SpawnRole::Survivor);
	// A spot off the walkable area would start a survivor stranded: such spots are only used when no other is left.
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		TArray<AProjectProject01RoleSpawnPoint*> OnNav;
		for (AProjectProject01RoleSpawnPoint* Spot : Spots)
			if (FNavLocation On; Nav->ProjectPointToNavigation(Spot->GetActorLocation(), On, FVector(60, 60, 200))) OnNav.Add(Spot);
		if (OnNav.Num() < Spots.Num())
			UE_LOG(LogProjectProject01Multiplayer, Warning, TEXT("Survivor start plan: %d of %d survivor spots are off the navmesh."), Spots.Num() - OnNav.Num(), Spots.Num());
		if (!OnNav.IsEmpty()) Spots = MoveTemp(OnNav);
	}
	// Each survivor starts in a different area of the floor (user, 2026-11-22): every further start is a random spot at
	// least 25 m from the starts already chosen, or the farthest one when none is that far.
	constexpr float Apart = 2500.f;
	for (int32 Survivor = 0; Survivor < FMath::Max(SurvivorSpawnCount, 2) + 1 && !Spots.IsEmpty(); ++Survivor)
	{
		TArray<int32> Far;
		int32 Farthest = 0;
		float FarthestGap = -1.f;
		for (int32 I = 0; I < Spots.Num(); ++I)
		{
			float Gap = TNumericLimits<float>::Max();
			for (const TWeakObjectPtr<AActor>& Chosen : PlannedSurvivorStarts)
				if (Chosen.IsValid()) Gap = FMath::Min(Gap, static_cast<float>(FVector::Dist2D(Chosen->GetActorLocation(), Spots[I]->GetActorLocation())));
			if (Gap >= Apart) Far.Add(I);
			if (Gap > FarthestGap) { FarthestGap = Gap; Farthest = I; }
		}
		const int32 Pick = Far.IsEmpty() ? Farthest : Far[FMath::RandHelper(Far.Num())];
		PlannedSurvivorStarts.Add(Spots[Pick]);
		Spots.RemoveAt(Pick);
	}
	FString Plan;
	for (const TWeakObjectPtr<AActor>& Start : PlannedSurvivorStarts) if (Start.IsValid()) Plan += GetNameSafe(Start.Get()) + TEXT("@") + Start->GetActorLocation().ToCompactString() + TEXT(" ");
	UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("Survivor start plan: %s"), *Plan);
}

void AMultiplayTestGameMode::InitializeMannequinSpawns()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World))
	{
		return;
	}

	// 12-24 complexity tool (measurement only): -MultiplayMannequinCount=N plays a standard match with N bodies (1 to the
	// map's mannequin spawn points). Without the switch the count is unchanged.
	if (int32 RequestedBodies = 0; !CustomMatchRules.bEnabled && FParse::Value(FCommandLine::Get(), TEXT("MultiplayMannequinCount="), RequestedBodies) && RequestedBodies > 0)
	{
		MannequinSpawnCount = RequestedBodies;
	}
	TArray<AProjectProject01RoleSpawnPoint*> SpawnPoints =
		GetRoleSpawnPoints(EProjectProject01SpawnRole::Mannequin);
	const bool bHasCompleteSpawnPointSet = SpawnPoints.Num() >= MannequinSpawnCount;
	if (!bHasCompleteSpawnPointSet)
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("MultiplayTest needs at least %d mannequin role spawn points, but found %d. Keeping legacy mannequin transforms while still assigning control slots and multiplayer AI."),
			MannequinSpawnCount, SpawnPoints.Num());
	}
	else
	{
		for (int32 Index = SpawnPoints.Num() - 1; Index > 0; --Index)
		{
			SpawnPoints.Swap(Index, FMath::RandRange(0, Index));
		}
		// 생존자 시작 지점 바로 옆 마네킹은 시작 몇 초 만에 잡는 판을 만든다. 먼 후보를 먼저 쓰고
		// 가까운 후보는 먼 후보가 모자랄 때만 쓴다. 먼 후보끼리의 무작위 순서는 그대로 둔다.
		// This floor's survivor start is chosen first (EnsureSurvivorStartPlan), so only it counts, not every survivor spot.
		// A candidate within the clearance or in plain sight of it (user, 2026-11-22: 15 m and out of sight) is kept last.
		EnsureSurvivorStartPlan();
		TArray<FVector> SurvivorStarts;
		for (const TWeakObjectPtr<AActor>& Start : PlannedSurvivorStarts) if (Start.IsValid()) SurvivorStarts.Add(Start->GetActorLocation());
		if (SurvivorStarts.IsEmpty())
			for (const AProjectProject01RoleSpawnPoint* Start : GetRoleSpawnPoints(EProjectProject01SpawnRole::Survivor)) SurvivorStarts.Add(Start->GetActorLocation());
		if (const AActor* Arrival = AProjectProject01Elevator::FindArrivalStart(World, OptionsString)) SurvivorStarts.Add(Arrival->GetActorLocation());
		FCollisionQueryParams Sight(SCENE_QUERY_STAT(MannequinSpawnSight), false);
		for (TActorIterator<APawn> It(World); It; ++It) Sight.AddIgnoredActor(*It);
		const auto IsNearSurvivorStart = [&](const AProjectProject01RoleSpawnPoint* Point)
		{
			const FVector At = Point->GetActorLocation();
			for (const FVector& Start : SurvivorStarts)
			{
				if (FVector::DistSquared(Start, At) < FMath::Square(MannequinSurvivorSpawnClearance)) return true;
				if (FMath::Abs(Start.Z - At.Z) < 300.f &&
					!World->LineTraceTestByChannel(Start + FVector(0,0,64), At + FVector(0,0,40), ECC_Visibility, Sight)) return true;
			}
			return false;
		};
		TArray<AProjectProject01RoleSpawnPoint*> Near;
		for (int32 Index = SpawnPoints.Num() - 1; Index >= 0; --Index)
			if (IsNearSurvivorStart(SpawnPoints[Index])) { Near.Insert(SpawnPoints[Index], 0); SpawnPoints.RemoveAt(Index); }
		SpawnPoints.Append(Near);
		UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("Mannequin spawn candidates near survivor starts (<%.0fcm): %d of %d."),
			MannequinSurvivorSpawnClearance, Near.Num(), SpawnPoints.Num());
	}

	TArray<AMannequinAICharacter*> Mannequins;
	for (TActorIterator<AMannequinAICharacter> It(World); It; ++It)
	{
		if (AMannequinAICharacter* Mannequin = *It; IsValid(Mannequin))
		{
			Mannequins.Add(Mannequin);
		}
	}
	Mannequins.Sort([](const AMannequinAICharacter& Left, const AMannequinAICharacter& Right)
	{
		return Left.GetName() < Right.GetName();
	});

	// Validate every shuffled candidate before spawning or teleporting. PlayerStart
	// transforms are not proof of a supporting floor or capsule clearance.
	TMap<int32, FVector> SupportedSpawnLocations;
	int32 CandidateIndex = 0;
	for (int32 Slot = 0; bHasCompleteSpawnPointSet && Slot < MannequinSpawnCount; ++Slot)
	{
		AMannequinAICharacter* Existing = Mannequins.IsValidIndex(Slot) ? Mannequins[Slot] : nullptr;
		const AMannequinAICharacter* Template = Existing ? Existing : MannequinPawnClass.GetDefaultObject();
		if (!Template)
		{
			UE_LOG(LogProjectProject01Multiplayer, Error,
				TEXT("Cannot create the required mannequins because MannequinPawnClass is not configured."));
			break;
		}
		FVector Supported = FVector::ZeroVector;
		AProjectProject01RoleSpawnPoint* Point = nullptr;
		while (CandidateIndex < SpawnPoints.Num())
		{
			Point = SpawnPoints[CandidateIndex++];
			if (FindSupportedMannequinLocation(Template, Point->GetActorLocation(), Supported)) break;
			UE_LOG(LogProjectProject01Multiplayer, Warning, TEXT("Skipping unsafe mannequin spawn %s at %s: no same-floor support or capsule clearance."),
				*GetNameSafe(Point), *Point->GetActorLocation().ToCompactString());
			Point = nullptr;
		}
		if (!Point) break;
		if (Existing)
		{
			Existing->SetActorLocationAndRotation(Supported, FRotator(0,Point->GetActorRotation().Yaw,0), false, nullptr, ETeleportType::TeleportPhysics);
		}
		else
		{
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
			AMannequinAICharacter* Spawned = World->SpawnActor<AMannequinAICharacter>(
				MannequinPawnClass, Supported, FRotator(0,Point->GetActorRotation().Yaw,0), SpawnParameters);
			if (!IsValid(Spawned)) { --Slot; continue; }
			Mannequins.Add(Spawned);
		}
		SupportedSpawnLocations.Add(Slot, Supported);
	}

	for (int32 Index = 0; Index < Mannequins.Num(); ++Index)
	{
		AMannequinAICharacter* Mannequin = Mannequins[Index];
		if (!IsValid(Mannequin))
		{
			continue;
		}
        if ((bHasCompleteSpawnPointSet||CustomMatchRules.bEnabled) && Index >= MannequinSpawnCount)
		{
			Mannequin->Destroy();
			continue;
		}
		if (Index >= MannequinSpawnCount)
		{
			// Legacy maps may contain extra decorative mannequins. They are not part of the
			// ten controllable multiplayer slots, so leave their placement untouched.
			continue;
		}

		if (const FVector* Supported = SupportedSpawnLocations.Find(Index))
		{
			MultiplayerLastSupportedLocations.Add(Mannequin, *Supported);
		}
		if (auto* Movement = Mannequin->GetCharacterMovement()) Movement->bForceNextFloorCheck = true;
		Mannequin->SetControlSlotForGameMode(Index);
		Mannequin->SetReplicates(true);
		Mannequin->SetReplicateMovement(true);
		Mannequin->SetManualControlEnabled(false);
		Mannequin->SetCatchDamageEnabled(bGlobalMannequinCatchDamageEnabled);
		// Blueprint instances created before the multiplayer command enum was added can
		// retain a serialized HoldPosition value. Force every match spawn into patrol.
		Mannequin->SetMultiplayCommand(EMultiplayMannequinCommand::Patrol);
		MultiplayerPatrolTargets.Remove(Mannequin);
		MultiplayerPatrolNextTargets.Remove(Mannequin);
		MultiplayerPatrolLastLocations.Remove(Mannequin);
		MultiplayerPatrolLastDistances.Remove(Mannequin);
		MultiplayerPatrolStalledSeconds.Remove(Mannequin);
		MultiplayerObservationRemainingSeconds.Remove(Mannequin);
		MultiplayerObservationElapsedSeconds.Remove(Mannequin);
		MultiplayerObservationBaseYaw.Remove(Mannequin);
		MultiplayerPatrolTargetHistory.Remove(Mannequin);
		if (!IsValid(Mannequin->GetController()))
		{
			Mannequin->SpawnDefaultController();
		}
		Mannequin->ForceNetUpdate();
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Initialized %d multiplayer mannequins (%s spawn placement; %d candidates)."),
		FMath::Min(Mannequins.Num(), MannequinSpawnCount),
		bHasCompleteSpawnPointSet ? TEXT("random") : TEXT("legacy"), SpawnPoints.Num());
}

bool AMultiplayTestGameMode::AcceptCustomRules(const FString& Match,const FProjectCustomMatchRules& Rules,FString& Error)
{
    FGuid Id;
    if(!FGuid::Parse(Match,Id)||!Id.IsValid()||!Rules.IsValid())
    {Error=TEXT("Invalid match rules.");return false;}
    if(CustomRulesMatchId==Match)
    {
        if(CustomRulesTicket==Rules)return true;
        Error=TEXT("Match rules changed after admission.");return false;
    }
    if(AuthoritativeMatchPhase!=EMultiplayTestMatchPhase::Waiting||!CustomRulesMatchId.IsEmpty())
    {Error=TEXT("Another match already owns these rules.");return false;}
    if(!bCustomDefaultsCaptured)
    {StandardMannequinCount=MannequinSpawnCount;StandardTimeLimit=MatchTimeLimitSeconds;bCustomDefaultsCaptured=true;}
    CustomRulesMatchId=Match;CustomMatchRules=Rules;CustomRulesTicket=Rules;
    // Per-floor rules (Docs/CustomGamePlayground.md 18): this floor's draw (carried from the floor before, or drawn now).
    if(Rules.bEnabled&&Rules.FloorRules>0)
    {
        const auto* Instance=GetGameInstance<UProjectProject01GameInstance>();
        const auto Carry=Instance?Instance->ServerMatchCarryover:nullptr;
        const TArray<FString> Pool=ProjectPlaygroundFloorRules::Pool(Rules);
        FRandomStream Rng{int32(FPlatformTime::Cycles())};
        PlaygroundFloorDrawn=Carry&&Carry->MatchId==Match&&Carry->bPlaygroundFloorRulesSet?Carry->PlaygroundFloorRules:ProjectPlaygroundFloorRules::Draw(Pool,Rules.FloorRules,{},Rng);
        ProjectPlaygroundFloorRules::Apply(CustomMatchRules,Pool,PlaygroundFloorDrawn);
    }
    // Waves start with three bodies and add more during the match (Docs/CustomGamePlayground.md 12.2).
    MannequinSpawnCount=Rules.bEnabled?(Rules.bWaves?ProjectPlaygroundRules::WaveStartBodies:Rules.MannequinCount):StandardMannequinCount;
    MatchTimeLimitSeconds=Rules.bEnabled?float(Rules.TimeLimitSeconds):StandardTimeLimit;
    // Tickets arrive after BeginPlay; configure the world before admitting the first pawn.
    if(bServerWorldInitialized&&Rules.bEnabled)InitializeMannequinSpawns();
    return true;
}

bool AMultiplayTestGameMode::IsPlaygroundTicketConsistent(const FProjectCustomMatchRules& Rules,const FProjectMatchAffixes& Affixes,EProjectMatchMode Mode,FString& Error)
{
    // The ticket carries the mix switches twice: in the custom rules and in the affix set / match mode that the runtimes
    // read. Both come from one backend apply (Docs/CustomGamePlayground.md 2.3), so any difference is refused.
    if(!Rules.bEnabled)return true;
    if(Affixes.Mode!=EProjectAffixMode::None&&Affixes.Mode!=EProjectAffixMode::Custom){Error=TEXT("Custom rules cannot run with bot match affixes.");return false;}
    const TArray<FString> Expected=Affixes.Mode==EProjectAffixMode::Custom?Affixes.Ids:TArray<FString>();
    if(Rules.AffixIds!=Expected){Error=TEXT("Custom rule affixes do not match the match affixes.");return false;}
    if(Rules.bItemCards!=(Mode==EProjectMatchMode::ItemRoguelike)){Error=TEXT("Custom rule item cards do not match the match mode.");return false;}
    return true;
}

bool AMultiplayTestGameMode::AcceptMatchAffixes(const FString& Match,const FProjectMatchAffixes& Affixes,FString& Error)
{
    if(!Affixes.IsValid()){Error=TEXT("Invalid match affixes.");return false;}
    if(AffixesMatchId==Match)
    {
        if(MatchAffixes==Affixes)return true;
        Error=TEXT("Match affixes changed after admission.");return false;
    }
    if(AuthoritativeMatchPhase!=EMultiplayTestMatchPhase::Waiting||!AffixesMatchId.IsEmpty())
    {Error=TEXT("Another match already owns these affixes.");return false;}
    AffixesMatchId=Match;MatchAffixes=Affixes;
    if(ItemRoguelike)ItemRoguelike->SetFixedBuffs(MatchAffixes.Ids);
    for(const auto& Pair:MatchPlayerRecords)if(auto* Controller=Pair.Key.Get())Controller->SetMatchAffixes(MatchAffixes);
    return true;
}

bool AMultiplayTestGameMode::AcceptMatchMode(const FString& Match,const EProjectMatchMode Mode,FString& Error)
{
    if(MatchModeMatchId==Match)
    {
        if(ItemRoguelike&&ItemRoguelike->GetMode()==Mode)return true;
        Error=TEXT("Match mode changed after admission.");return false;
    }
    if(AuthoritativeMatchPhase!=EMultiplayTestMatchPhase::Waiting||!MatchModeMatchId.IsEmpty())
    {Error=TEXT("Another match already owns this match mode.");return false;}
    // The item roguelike is a PvP mode; bot match affixes come only with bot rooms, never together with it. The custom
    // game's own affix picks (mode Custom with custom rules on) may run with it; those affixes are kept out of the cards.
    const bool bPlaygroundAffixes=CustomMatchRules.bEnabled&&MatchAffixes.Mode==EProjectAffixMode::Custom;
    if(Mode==EProjectMatchMode::ItemRoguelike&&MatchAffixes.IsActive()&&!bPlaygroundAffixes){Error=TEXT("Item roguelike cannot run with bot match affixes.");return false;}
    if(!ItemRoguelike||!ItemRoguelike->Accept(Match,Mode,Error))return false;
    MatchModeMatchId=Match;
    return true;
}

void AMultiplayTestGameMode::ApplyMannequinTuning(const FMannequinAITuningRow& Tuning)
{
	SurvivorVisionCheckIntervalSeconds = FMath::Max(0.0f, Tuning.SurvivorVisionCheckIntervalSeconds);
	SurvivorVisionHalfAngleDegrees = FMath::Max(0.0f, Tuning.SurvivorVisionHalfAngleDegrees);
	// 멀티 전용 AI는 기존 싱글 추적 로직과 분리되어 있지만, 검증된 수치만 DataTable에서 받는다.
	MultiplayerDetectionRadius = FMath::Max(0.0f, Tuning.DirectChaseRadius);
	MultiplayerPatrolRadius = FMath::Max(0.0f, Tuning.MultiplayerPatrolRadius);
	MultiplayerFollowDistance = FMath::Max(0.0f, Tuning.MultiplayerFollowDistance);
	MultiplayerFollowSeparation = FMath::Max(0.0f, Tuning.MultiplayerFollowSeparation);
	MultiplayerRepathInterval = FMath::Max(0.01f, Tuning.MultiplayerRepathInterval);
	MultiplayerAcceptanceRadius = FMath::Max(0.0f, Tuning.MultiplayerAcceptanceRadius);
	MultiplayerManualAttackRange = FMath::IsFinite(Tuning.MultiplayerManualAttackRange)
		? FMath::Max(0.0f, Tuning.MultiplayerManualAttackRange) : 180.0f;
}

bool AMultiplayTestGameMode::CanMannequinDetectSurvivor(
	const AMannequinAICharacter* Mannequin,
	const APlayerCharacter* Survivor) const
{
	if (!IsValid(Mannequin) || !IsActiveSurvivorTarget(Survivor) ||
		FVector::DistSquared2D(Mannequin->GetActorLocation(), Survivor->GetActorLocation()) >
		FMath::Square(static_cast<double>(MultiplayerDetectionRadius)))
	{
		return false;
	}

	const AAIController* AIController = Cast<AAIController>(Mannequin->GetController());
	if (!IsValid(AIController))
	{
		return false;
	}

	// AAIController의 시야 검사는 장애물을 고려한다. 감지 반경은 빨간 원과 같은 DirectChaseRadius다.
	return const_cast<AAIController*>(AIController)->LineOfSightTo(Survivor);
}

bool AMultiplayTestGameMode::IsActiveSurvivorTarget(const APlayerCharacter* Survivor) const
{
	if (!IsValid(Survivor) || Survivor->IsGameOver() || Survivor->IsAwaitingMultiplayerRescue())
	{
		return false;
	}

	const APlayerController* SurvivorController = Cast<APlayerController>(Survivor->GetController());
	if (!IsSurvivorController(SurvivorController))
	{
		return false;
	}

	const AMultiplayTestPlayerController* MultiplayerController =
		Cast<AMultiplayTestPlayerController>(SurvivorController);
	return !IsValid(MultiplayerController) ||
		MultiplayerController->GetSurvivorState() == EMultiplayTestSurvivorState::Active;
}

APlayerCharacter* AMultiplayTestGameMode::FindDetectedSurvivor(const AMannequinAICharacter* Mannequin) const
{
	APlayerCharacter* Closest = nullptr;
	double ClosestDistanceSquared = TNumericLimits<double>::Max();
	for (TActorIterator<APlayerCharacter> It(GetWorld()); It; ++It)
	{
		APlayerCharacter* Survivor = *It;
		const APlayerController* SurvivorController = IsValid(Survivor)
			? Cast<APlayerController>(Survivor->GetController())
			: nullptr;
		if (!IsSurvivorController(SurvivorController) || !CanMannequinDetectSurvivor(Mannequin, Survivor))
		{
			continue;
		}

		const double DistanceSquared = FVector::DistSquared2D(
			Mannequin->GetActorLocation(), Survivor->GetActorLocation());
		if (DistanceSquared < ClosestDistanceSquared)
		{
			ClosestDistanceSquared = DistanceSquared;
			Closest = Survivor;
		}
	}
	return Closest;
}

AMannequinAICharacter* AMultiplayTestGameMode::GetMannequinPlayerFocusPawn() const
{
	AMultiplayTestPlayerController* Controller = MannequinController.Get();
	if (!IsValid(Controller))
	{
		return nullptr;
	}
	if (AMannequinAICharacter* Controlled = Cast<AMannequinAICharacter>(Controller->GetPawn()); IsValid(Controlled))
	{
		return Controlled;
	}
	return Controller->GetViewedMannequin();
}

void AMultiplayTestGameMode::StopMannequinAI(AMannequinAICharacter* Mannequin) const
{
	if (!IsValid(Mannequin))
	{
		return;
	}
	if (AAIController* AIController = Cast<AAIController>(Mannequin->GetController()); IsValid(AIController))
	{
		AIController->StopMovement();
	}
	if (UCharacterMovementComponent* Movement = Mannequin->GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
	}
}

void AMultiplayTestGameMode::StopAllMannequinsForMatchEnd()
{
	if (!HasAuthority() || !IsValid(GetWorld()))
	{
		return;
	}

	for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
	{
		AMannequinAICharacter* Mannequin = *It;
		if (!IsValid(Mannequin))
		{
			continue;
		}
		StopMannequinAI(Mannequin);
		Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Holding);
		if (UCharacterMovementComponent* Movement = Mannequin->GetCharacterMovement(); IsValid(Movement))
		{
			Movement->DisableMovement();
		}
	}
	MultiplayerPatrolTargets.Reset();
	MultiplayerPatrolNextTargets.Reset();
	MultiplayerPatrolLastLocations.Reset();
	MultiplayerPatrolLastDistances.Reset();
	MultiplayerPatrolStalledSeconds.Reset();
	MultiplayerObservationRemainingSeconds.Reset();
	MultiplayerObservationElapsedSeconds.Reset();
	MultiplayerObservationBaseYaw.Reset();
	MultiplayerPatrolTargetHistory.Reset();
	MultiplayerObservedChaseTargets.Reset();
	MultiplayerSearchStates.Reset();
	MultiplayerNavigationStates.Reset();
	MultiplayerLastSupportedLocations.Reset();
}

bool AMultiplayTestGameMode::SelectNextPatrolTarget(
	AMannequinAICharacter* Mannequin,
	const FVector& SearchOrigin,
	FVector& OutTarget)
{
	UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(GetWorld());
	if (!IsValid(Mannequin) || !IsValid(Navigation))
	{
		return false;
	}

	const TArray<FVector>* RecentTargets = MultiplayerPatrolTargetHistory.Find(Mannequin);
	const int32 SafeHistorySize = FMath::Max(1, MultiplayerPatrolHistorySize);
	const bool bExpandExploration = RecentTargets != nullptr && RecentTargets->Num() >= SafeHistorySize;
	const float SearchRadius = MultiplayerPatrolRadius *
		(bExpandExploration ? FMath::Max(1.0f, MultiplayerPatrolExplorationRadiusMultiplier) : 1.0f);
	const float AvoidanceRadiusSquared = FMath::Square(
		static_cast<double>(FMath::Max(0.0f, MultiplayerPatrolRevisitAvoidanceRadius)));
	const int32 CandidateAttempts = FMath::Max(1, MultiplayerPatrolCandidateAttempts);
	FNavLocation BestLocation;
	float BestNoveltyScoreSquared = -1.0f;
	bool bFoundUsefulLocation = false;
	bool bFoundLocationOutsideRecentAreas = false;
	for (int32 Attempt = 0; Attempt < CandidateAttempts; ++Attempt)
	{
		FNavLocation CandidateLocation;
		if (!Navigation->GetRandomReachablePointInRadius(SearchOrigin, SearchRadius, CandidateLocation) ||
			FVector::DistSquared2D(SearchOrigin, CandidateLocation.Location) <=
			FMath::Square(static_cast<double>(FMath::Max(MultiplayerAcceptanceRadius * 2.0f, 100.0f))))
		{
			continue;
		}

		// 다음 행동을 미리 계산할 때도 현재 목표 지점을 시작점으로 완전한 A* 경로를 검증한다.
		UNavigationPath* CandidatePath = Navigation->FindPathToLocationSynchronously(
			GetWorld(), SearchOrigin, CandidateLocation.Location, Mannequin);
		if (!IsValid(CandidatePath) || !CandidatePath->IsValid() || CandidatePath->IsPartial())
		{
			continue;
		}
		FVector Supported;
		if (!FindSupportedMannequinLocation(Mannequin, CandidateLocation.Location +
			FVector(0,0,Mannequin->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()+2.5f), Supported)) continue;

		const TArray<FVector> EmptyHistory;
		const TArray<FVector>& History = RecentTargets != nullptr ? *RecentTargets : EmptyHistory;
		const float NoveltyScoreSquared = CalculatePatrolNoveltyScoreSquared(
			CandidateLocation.Location, History, SearchOrigin);
		const bool bOutsideRecentAreas = History.IsEmpty() || NoveltyScoreSquared > AvoidanceRadiusSquared;
		if (!bFoundUsefulLocation ||
			(bOutsideRecentAreas && !bFoundLocationOutsideRecentAreas) ||
			(bOutsideRecentAreas == bFoundLocationOutsideRecentAreas &&
			 NoveltyScoreSquared > BestNoveltyScoreSquared))
		{
			BestLocation = CandidateLocation;
			BestNoveltyScoreSquared = NoveltyScoreSquared;
			bFoundUsefulLocation = true;
			bFoundLocationOutsideRecentAreas = bOutsideRecentAreas;
		}
	}
	if (!bFoundUsefulLocation)
	{
		return false;
	}

	OutTarget = BestLocation.Location;
	TArray<FVector>& History = MultiplayerPatrolTargetHistory.FindOrAdd(Mannequin);
	History.Add(OutTarget);
	while (History.Num() > SafeHistorySize)
	{
		History.RemoveAt(0);
	}
	UE_LOG(LogProjectProject01Multiplayer, Verbose,
		TEXT("Mannequin %s precomputed patrol point %s (recent history %d/%d, search radius %.0f)."),
		*GetNameSafe(Mannequin), *OutTarget.ToCompactString(), History.Num(), SafeHistorySize, SearchRadius);
	return true;
}

void AMultiplayTestGameMode::MoveMannequinToPatrolTarget(
	AMannequinAICharacter* Mannequin,
	AAIController* AIController)
{
	if (!IsValid(Mannequin) || !IsValid(AIController) || MultiplayerPatrolRadius <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	auto ClearPatrolProgress = [this, Mannequin]()
	{
		MultiplayerPatrolLastLocations.Remove(Mannequin);
		MultiplayerPatrolLastDistances.Remove(Mannequin);
		MultiplayerPatrolStalledSeconds.Remove(Mannequin);
	};
	auto StartMovingTo = [this, Mannequin, AIController, &ClearPatrolProgress](const FVector& Target)
	{
		MultiplayerPatrolTargets.FindOrAdd(Mannequin) = Target;
		MultiplayerPatrolLastLocations.FindOrAdd(Mannequin) = Mannequin->GetActorLocation();
		MultiplayerPatrolLastDistances.FindOrAdd(Mannequin) =
			FVector::Dist2D(Mannequin->GetActorLocation(), Target);
		MultiplayerPatrolStalledSeconds.FindOrAdd(Mannequin) = 0.0f;
		const EPathFollowingRequestResult::Type MoveResult = AIController->MoveToLocation(
			Target, MultiplayerAcceptanceRadius, false, true, true, true, nullptr, false);
		if (MoveResult == EPathFollowingRequestResult::Failed)
		{
			MultiplayerPatrolTargets.Remove(Mannequin);
			ClearPatrolProgress();
			return false;
		}
		return true;
	};

	// 정찰 중 가끔 멈춰 좌우를 살핀다. 정지하기 전에 다음 목적지를 계산해 두므로
	// 관찰 시간이 끝나는 프레임에 별도 탐색 지연 없이 곧바로 이동한다.
	if (float* RemainingSeconds = MultiplayerObservationRemainingSeconds.Find(Mannequin))
	{
		StopMannequinAI(Mannequin);
		Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Observing);
		float& ElapsedSeconds = MultiplayerObservationElapsedSeconds.FindOrAdd(Mannequin);
		const float BaseYaw = MultiplayerObservationBaseYaw.FindRef(Mannequin);
		ElapsedSeconds += FMath::Max(0.01f, MultiplayerRepathInterval);
		*RemainingSeconds -= FMath::Max(0.01f, MultiplayerRepathInterval);
		const float YawOffset = FMath::Sin(ElapsedSeconds * UE_PI * 1.15f) *
			FMath::Max(0.0f, MultiplayerObservationYawDegrees);
		Mannequin->SetActorRotation(FRotator(0.0f, BaseYaw + YawOffset, 0.0f));
		if (*RemainingSeconds > 0.0f)
		{
			return;
		}

		MultiplayerObservationRemainingSeconds.Remove(Mannequin);
		MultiplayerObservationElapsedSeconds.Remove(Mannequin);
		MultiplayerObservationBaseYaw.Remove(Mannequin);
		Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Patrolling);
		if (FVector* PreparedTarget = MultiplayerPatrolNextTargets.Find(Mannequin))
		{
			const FVector Target = *PreparedTarget;
			MultiplayerPatrolNextTargets.Remove(Mannequin);
			if (StartMovingTo(Target))
			{
				return;
			}
		}
	}

	FVector* ExistingTarget = MultiplayerPatrolTargets.Find(Mannequin);
	const UCharacterMovementComponent* Movement = Mannequin->GetCharacterMovement();
	const float Speed = FMath::Max(Mannequin->GetVelocity().Size2D(), IsValid(Movement) ? Movement->MaxWalkSpeed : 0.0f);
	const float HandoffDistance = PatrolHandoffDistance(MultiplayerPatrolHandoffDistance,
		MultiplayerAcceptanceRadius, Mannequin->GetCapsuleComponent()->GetScaledCapsuleRadius(), Speed,
		MultiplayerRepathInterval, IsValid(Movement) ? Movement->BrakingDecelerationWalking : 2048.0f);
	if (ExistingTarget && FVector::DistSquared2D(Mannequin->GetActorLocation(), *ExistingTarget) >
		FMath::Square(static_cast<double>(HandoffDistance)))
	{
		const FVector CurrentLocation = Mannequin->GetActorLocation();
		const float CurrentDistance = FVector::Dist2D(CurrentLocation, *ExistingTarget);
		if (CurrentDistance <= FMath::Max(HandoffDistance + Speed * FMath::Max(0.01f, MultiplayerRepathInterval) * 2.0f,
			MultiplayerPatrolPrecomputeDistance) && !MultiplayerPatrolNextTargets.Contains(Mannequin))
		{
			FVector PreparedTarget;
			if (SelectNextPatrolTarget(Mannequin, *ExistingTarget, PreparedTarget))
			{
				MultiplayerPatrolNextTargets.Add(Mannequin, PreparedTarget);
			}
		}
		const FVector* PreviousLocation = MultiplayerPatrolLastLocations.Find(Mannequin);
		const float* PreviousDistance = MultiplayerPatrolLastDistances.Find(Mannequin);
		float& StalledSeconds = MultiplayerPatrolStalledSeconds.FindOrAdd(Mannequin);
		if (PreviousLocation && PreviousDistance)
		{
			const float Translation = FVector::Dist2D(CurrentLocation, *PreviousLocation);
			const float DistanceProgress = *PreviousDistance - CurrentDistance;
			const float RequiredProgress = FMath::Max(1.0f, MultiplayerPatrolMinimumProgressDistance);
			if (Translation >= RequiredProgress || DistanceProgress >= RequiredProgress)
			{
				StalledSeconds = 0.0f;
			}
			else
			{
				StalledSeconds += FMath::Max(0.01f, MultiplayerRepathInterval);
			}
		}
		MultiplayerPatrolLastLocations.FindOrAdd(Mannequin) = CurrentLocation;
		MultiplayerPatrolLastDistances.FindOrAdd(Mannequin) = CurrentDistance;

		if (StalledSeconds >= FMath::Max(0.5f, MultiplayerPatrolStuckTimeoutSeconds))
		{
			UE_LOG(LogProjectProject01Multiplayer, Verbose,
				TEXT("Mannequin %s made no patrol progress for %.1f seconds; selecting another A* target."),
				*GetNameSafe(Mannequin), StalledSeconds);
			AIController->StopMovement();
			MultiplayerPatrolTargets.Remove(Mannequin);
			MultiplayerPatrolNextTargets.Remove(Mannequin);
			ClearPatrolProgress();
		}
		else
		{
			// 이미 이동 중인 동일 경로를 0.2초마다 다시 요청하면 경로 추종이 재시작되어
			// 순간 정지할 수 있다. 이동 중에는 기존 A* 요청을 그대로 유지한다.
			if (AIController->GetMoveStatus() == EPathFollowingStatus::Moving)
			{
				return;
			}
			// 생존자 시야 등으로 StopMovement가 호출된 경우에만 같은 목적지로 재개한다.
			const EPathFollowingRequestResult::Type ResumeResult = AIController->MoveToLocation(
				*ExistingTarget, MultiplayerAcceptanceRadius, false, true, true, true, nullptr, false);
			if (ResumeResult == EPathFollowingRequestResult::RequestSuccessful)
			{
				return;
			}
			// MoveToLocation may report AlreadyAtGoal while the actor's center is still
			// outside our smaller acceptance test because the pawn/goal radii overlap.
			// Treat that as completion and choose another point instead of resubmitting
			// the same completed request forever.
			MultiplayerPatrolTargets.Remove(Mannequin);
			ClearPatrolProgress();
		}
	}
	else if (ExistingTarget)
	{
		MultiplayerPatrolTargets.Remove(Mannequin);
		ClearPatrolProgress();

		if (!MultiplayerPatrolNextTargets.Contains(Mannequin))
		{
			FVector PreparedTarget;
			if (SelectNextPatrolTarget(Mannequin, Mannequin->GetActorLocation(), PreparedTarget))
			{
				MultiplayerPatrolNextTargets.Add(Mannequin, PreparedTarget);
			}
		}
		if (MultiplayerPatrolNextTargets.Contains(Mannequin) &&
			FMath::FRand() < FMath::Clamp(MultiplayerObservationChance, 0.0f, 1.0f))
		{
			const float MinSeconds = FMath::Max(0.1f, MultiplayerObservationMinSeconds);
			const float MaxSeconds = FMath::Max(MinSeconds, MultiplayerObservationMaxSeconds);
			MultiplayerObservationRemainingSeconds.Add(Mannequin, FMath::FRandRange(MinSeconds, MaxSeconds));
			MultiplayerObservationElapsedSeconds.Add(Mannequin, 0.0f);
			MultiplayerObservationBaseYaw.Add(Mannequin, Mannequin->GetActorRotation().Yaw);
			StopMannequinAI(Mannequin);
			Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Observing);
			return;
		}
	}

	FVector NextTarget;
	if (FVector* PreparedTarget = MultiplayerPatrolNextTargets.Find(Mannequin))
	{
		NextTarget = *PreparedTarget;
		MultiplayerPatrolNextTargets.Remove(Mannequin);
	}
	else if (!SelectNextPatrolTarget(Mannequin, Mannequin->GetActorLocation(), NextTarget))
	{
		return;
	}
	StartMovingTo(NextTarget);
}

void AMultiplayTestGameMode::MoveMannequinToFollowTarget(
	AMannequinAICharacter* Mannequin,
	AAIController* AIController,
	AMannequinAICharacter* Leader,
	const TArray<AMannequinAICharacter*>& Followers,
	const TMap<const AMannequinAICharacter*, int32>& FollowerIndices,
	const FProjectAiGrid& FollowerGrid)
{
	if (!IsValid(Mannequin) || !IsValid(AIController) || !IsValid(Leader) || Mannequin == Leader)
	{
		return;
	}

	const int32* const FoundIndex = FollowerIndices.Find(Mannequin);
	const int32 FollowerIndex = FoundIndex ? *FoundIndex : INDEX_NONE;
	FVector DesiredLocation = CalculateFollowFormationLocation(
		Leader->GetActorLocation(), Leader->GetActorForwardVector(), Leader->GetActorRightVector(),
		FollowerIndex, Followers.Num(), MultiplayerFollowDistance, MultiplayerFollowSeparation);

	// 대형의 기본 슬롯 외에도 현재 위치가 겹치면 반발 벡터를 더해 밀집을 해소한다.
	FVector SeparationOffset = FVector::ZeroVector;
	// 간격 안의 칸에 있는 마네킹만 보고, 더하는 순서는 대형 순서 그대로 둔다.
	TArray<int32, TInlineAllocator<16>> NearFollowers;
	FollowerGrid.ForEachNear(Mannequin->GetActorLocation(), MultiplayerFollowSeparation,
		[&NearFollowers](const int32 Index) { NearFollowers.Add(Index); return true; });
	NearFollowers.Sort();
	for (const int32 OtherIndex : NearFollowers)
	{
		const AMannequinAICharacter* Other = Followers[OtherIndex];
		if (!IsValid(Other) || Other == Mannequin)
		{
			continue;
		}
		FVector Away = Mannequin->GetActorLocation() - Other->GetActorLocation();
		Away.Z = 0.0f;
		const float Distance = Away.Size();
		if (Distance < MultiplayerFollowSeparation)
		{
			FVector SeparationDirection;
			if (Distance > KINDA_SMALL_NUMBER)
			{
				SeparationDirection = Away / Distance;
			}
			else
			{
				SeparationDirection = OtherIndex < FollowerIndex
					? Leader->GetActorRightVector().GetSafeNormal2D()
					: -Leader->GetActorRightVector().GetSafeNormal2D();
			}
			SeparationOffset += SeparationDirection * (MultiplayerFollowSeparation - Distance);
		}
	}
	{
		FVector Old = FVector::ZeroVector;
		const int32 OldIndex = Followers.IndexOfByKey(Mannequin);
		for (const AMannequinAICharacter* Other : Followers)
		{
			if (!IsValid(Other) || Other == Mannequin) continue;
			FVector Away = Mannequin->GetActorLocation() - Other->GetActorLocation();
			Away.Z = 0.0f;
			const float Distance = Away.Size();
			if (Distance >= MultiplayerFollowSeparation) continue;
			const FVector Direction = Distance > KINDA_SMALL_NUMBER ? Away / Distance
				: Followers.IndexOfByKey(Other) < OldIndex ? Leader->GetActorRightVector().GetSafeNormal2D() : -Leader->GetActorRightVector().GetSafeNormal2D();
			Old += Direction * (MultiplayerFollowSeparation - Distance);
		}
		FProjectAiShadow::Check(TEXT("FollowSeparation"), OldIndex == FollowerIndex && Old == SeparationOffset);
	}
	DesiredLocation += SeparationOffset;

	// 리더와 너무 가까워졌다면 현재 방사 방향으로 먼저 밀어내어 리더 주위를
	// 빙빙 돌면서 달라붙는 경로 재계산을 방지한다.
	FVector LeaderToFollower = Mannequin->GetActorLocation() - Leader->GetActorLocation();
	LeaderToFollower.Z = 0.0f;
	if (LeaderToFollower.SizeSquared() < FMath::Square(static_cast<double>(MultiplayerFollowDistance)))
	{
		FVector AwayFromLeader = LeaderToFollower.GetSafeNormal();
		if (AwayFromLeader.IsNearlyZero())
		{
			AwayFromLeader = -Leader->GetActorForwardVector().GetSafeNormal2D();
		}
		DesiredLocation = Leader->GetActorLocation() + AwayFromLeader * MultiplayerFollowDistance + SeparationOffset;
	}

	DesiredLocation.Z -= Leader->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	MoveMannequinOnCompletePath(Mannequin, AIController, DesiredLocation,
		FMath::Max(MultiplayerFollowDistance, MultiplayerFollowSeparation));
}

bool AMultiplayTestGameMode::ContinueLastSeenSearch(AMannequinAICharacter* Mannequin, AAIController* Controller, double Now)
{
	FMultiplayMannequinSearchState* State = MultiplayerSearchStates.Find(Mannequin);
	if (!State) return false;
	auto Forget = [this, Mannequin, Controller]()
	{
		Controller->StopMovement();
		MultiplayerSearchStates.Remove(Mannequin);
		MultiplayerObservedChaseTargets.Remove(Mannequin);
		MultiplayerPatrolTargets.Remove(Mannequin);
		return false;
	};
	// Only validate life/role here. Never query a hidden target's new transform.
	if (!IsActiveSurvivorTarget(State->Target.Get())) return Forget();
	if (State->StartedSeconds < 0.0)
	{
		State->StartedSeconds = Now;
		UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(GetWorld());
		FNavLocation Destination;
		if (!Navigation || !Navigation->ProjectPointToNavigation(State->LastSeenLocation, Destination, FVector(100,100,200))) return Forget();
		UNavigationPath* Path = Navigation->FindPathToLocationSynchronously(GetWorld(), Mannequin->GetActorLocation(), Destination.Location, Mannequin);
		if (!IsValid(Path) || !Path->IsValid() || Path->IsPartial()) return Forget();
		State->LastSeenLocation = Destination.Location;
		if (Controller->MoveToLocation(State->LastSeenLocation, MultiplayerAcceptanceRadius, false, true, false, true, nullptr, false)
			== EPathFollowingRequestResult::Failed) return Forget();
	}
	if (Now - State->StartedSeconds >= FMath::Max(1.0f, MultiplayerSearchTimeoutSeconds)) return Forget();
	Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Searching);
	const bool bAtLocation = FVector::DistSquared2D(Mannequin->GetActorLocation(), State->LastSeenLocation) <=
		FMath::Square(static_cast<double>(MultiplayerAcceptanceRadius + 10.0f));
	if (State->ArrivedSeconds < 0.0 && !bAtLocation)
	{
		if (Controller->GetMoveStatus() != EPathFollowingStatus::Moving) return Forget();
		return true;
	}
	if (State->ArrivedSeconds < 0.0)
	{
		State->ArrivedSeconds = Now;
		State->ObservationYaw = Mannequin->GetActorRotation().Yaw;
		StopMannequinAI(Mannequin);
	}
	const double Elapsed = Now - State->ArrivedSeconds;
	if (Elapsed >= FMath::Max(0.1f, MultiplayerSearchObserveSeconds)) return Forget();
	Mannequin->SetActorRotation(FRotator(0, State->ObservationYaw + FMath::Sin(Elapsed * UE_PI) * 55.0, 0));
	return true;
}

void AMultiplayTestGameMode::UpdateMultiplayerMannequinAI()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_MultiMannequinUpdate); // 12-24 complexity tool
	if (!HasAuthority() || !IsValid(GetWorld()))
	{
		return;
	}

	TArray<AMannequinAICharacter*> Mannequins;
	TArray<AMannequinAICharacter*> Followers;
	for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
	{
		AMannequinAICharacter* Mannequin = *It;
		if (!IsValid(Mannequin))
		{
			continue;
		}
		Mannequins.Add(Mannequin);
		if (Mannequin->GetMultiplayCommand() == EMultiplayMannequinCommand::FollowMannequinPlayer)
		{
			Followers.Add(Mannequin);
		}
	}
	// 조종 칸 번호 자리에 바로 놓아 순서를 만든다. 번호가 겹치거나 범위를 벗어나면 정렬한다.
	TArray<AMannequinAICharacter*> BySlot;
	BySlot.Init(nullptr, Mannequins.Num());
	bool bPlacedBySlot = true;
	for (AMannequinAICharacter* Follower : Followers)
	{
		const int32 Slot = Follower->GetControlSlot();
		if (!BySlot.IsValidIndex(Slot) || BySlot[Slot])
		{
			bPlacedBySlot = false;
			break;
		}
		BySlot[Slot] = Follower;
	}
	TArray<AMannequinAICharacter*> OldFollowers = Followers;
	OldFollowers.Sort([](const AMannequinAICharacter& Left, const AMannequinAICharacter& Right) { return Left.GetControlSlot() < Right.GetControlSlot(); });
	if (bPlacedBySlot)
	{
		Followers.Reset();
		for (AMannequinAICharacter* Follower : BySlot) if (Follower) Followers.Add(Follower);
	}
	else
	{
		Followers.Sort([](const AMannequinAICharacter& Left, const AMannequinAICharacter& Right)
		{
			return Left.GetControlSlot() < Right.GetControlSlot();
		});
	}
	if (Followers.Num() > 0) FProjectAiShadow::Check(bPlacedBySlot ? TEXT("FollowOrder") : TEXT("FollowOrder.Sorted"), OldFollowers == Followers);
	AMannequinAICharacter* Leader = GetMannequinPlayerFocusPawn();
	Followers.Remove(Leader);

	// 따라가는 순번과 위치 칸표를 한 번만 만들어, 마네킹마다 목록을 다시 훑지 않게 한다.
	TMap<const AMannequinAICharacter*, int32> FollowerIndices;
	FProjectAiGrid FollowerGrid(FMath::Max(100.0f, MultiplayerFollowSeparation));
	for (int32 Index = 0; Index < Followers.Num(); ++Index)
	{
		FollowerIndices.Add(Followers[Index], Index);
		FollowerGrid.Add(Index, Followers[Index]->GetActorLocation());
	}

	for (AMannequinAICharacter* Mannequin : Mannequins)
	{
		if (!IsValid(Mannequin))
		{
			continue;
		}
		if (Mannequin->IsManualControlEnabled())
		{
			if (auto* Movement = Mannequin->GetCharacterMovement())
			{
				const auto* Defaults = Mannequin->GetClass()->GetDefaultObject<AMannequinAICharacter>()->GetCharacterMovement();
				Movement->bCanWalkOffLedges = Defaults->bCanWalkOffLedges;
				Movement->bCanWalkOffLedgesWhenCrouching = Defaults->bCanWalkOffLedgesWhenCrouching;
				Movement->SetAvoidanceEnabled(Defaults->bUseRVOAvoidance);
			}
			MultiplayerNavigationStates.Remove(Mannequin);
			MultiplayerLastSupportedLocations.Remove(Mannequin);
			MultiplayerSearchStates.Remove(Mannequin);
			Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::ManualControl);
			continue;
		}
		const FVector BeforeFloorCheck = Mannequin->GetActorLocation();
		MaintainMannequinFloorSafety(Mannequin);
		if (const int32* Index = FollowerIndices.Find(Mannequin)) FollowerGrid.Move(*Index, BeforeFloorCheck, Mannequin->GetActorLocation());
		AAIController* AIController = Cast<AAIController>(Mannequin->GetController());
		if (!IsValid(AIController))
		{
			// Dynamically spawned and legacy map mannequins can enter this update before
			// AutoPossessAI has installed a controller. Recover here instead of skipping
			// that mannequin forever.
			Mannequin->SpawnDefaultController();
			AIController = Cast<AAIController>(Mannequin->GetController());
			if (!IsValid(AIController))
			{
				Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Holding);
				continue;
			}
		}

		const EMultiplayMannequinCommand Command = Mannequin->GetMultiplayCommand();
		if (Mannequin->IsFrozenBySurvivorVision() || Command == EMultiplayMannequinCommand::HoldPosition)
		{
			MultiplayerNavigationStates.Remove(Mannequin);
			if (Command == EMultiplayMannequinCommand::HoldPosition) MultiplayerSearchStates.Remove(Mannequin);
			Mannequin->SetMultiplayActivity(Mannequin->IsFrozenBySurvivorVision()
				? EMultiplayMannequinActivity::FrozenByVision
				: EMultiplayMannequinActivity::Holding);
			StopMannequinAI(Mannequin);
			continue;
		}

		// 정지 외의 모든 명령보다 각 마네킹 자신의 빨간 원 감지를 우선한다.
		APlayerCharacter* ChaseTarget = FindDetectedSurvivor(Mannequin);
		if (!IsValid(ChaseTarget) && Command == EMultiplayMannequinCommand::Patrol)
		{
			if (TWeakObjectPtr<APlayerCharacter>* ObservedTarget = MultiplayerObservedChaseTargets.Find(Mannequin);
				ObservedTarget && IsActiveSurvivorTarget(ObservedTarget->Get()) && AIController->LineOfSightTo(ObservedTarget->Get()))
			{
				// 생존자가 마네킹을 본 동안에는 정지하고, 시선을 돌린 직후 기억한 생존자를 추격한다.
				ChaseTarget = ObservedTarget->Get();
			}
			else
			{
				MultiplayerObservedChaseTargets.Remove(Mannequin);
			}
		}
		if (IsValid(ChaseTarget))
		{
			FMultiplayMannequinSearchState& Memory = MultiplayerSearchStates.FindOrAdd(Mannequin);
			Memory.Target = ChaseTarget;
			Memory.LastSeenLocation = ChaseTarget->GetActorLocation();
			Memory.StartedSeconds = -1.0;
			Memory.ArrivedSeconds = -1.0;
			MultiplayerObservationRemainingSeconds.Remove(Mannequin);
			MultiplayerObservationElapsedSeconds.Remove(Mannequin);
			MultiplayerObservationBaseYaw.Remove(Mannequin);
			MultiplayerPatrolNextTargets.Remove(Mannequin);
			Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Chasing);
			MultiplayerPatrolTargets.Remove(Mannequin);
			MoveMannequinOnCompletePath(Mannequin, AIController, ChaseTarget->GetNavAgentLocation(), 150.f);
			continue;
		}
		if (ContinueLastSeenSearch(Mannequin, AIController, GetWorld()->GetTimeSeconds())) continue;

		switch (Command)
		{
		case EMultiplayMannequinCommand::Patrol:
			if (MultiplayerNavigationStates.Remove(Mannequin)>0) AIController->StopMovement();
			Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Patrolling);
			MoveMannequinToPatrolTarget(Mannequin, AIController);
			break;
		case EMultiplayMannequinCommand::ChaseInDetectionRange:
			// 추격 대상이 잡히거나 사망한 경우 다른 범위 내 생존자는 위에서 즉시 이어서 추격한다.
			// 유효한 범위 내 생존자가 하나도 없으면 명령을 포기하고 연속 정찰로 복귀한다.
			Mannequin->SetMultiplayCommand(ResolveCommandWithoutDetectedSurvivor(Command));
			Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Patrolling);
			MultiplayerObservedChaseTargets.Remove(Mannequin);
			MultiplayerPatrolTargets.Remove(Mannequin);
			MoveMannequinToPatrolTarget(Mannequin, AIController);
			break;
		case EMultiplayMannequinCommand::FollowMannequinPlayer:
			if (IsValid(Leader) && Leader != Mannequin)
			{
				Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Following);
				MoveMannequinToFollowTarget(Mannequin, AIController, Leader, Followers, FollowerIndices, FollowerGrid);
			}
			else
			{
				Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Holding);
				StopMannequinAI(Mannequin);
			}
			break;
		case EMultiplayMannequinCommand::HoldPosition:
		default:
			Mannequin->SetMultiplayActivity(EMultiplayMannequinActivity::Holding);
			StopMannequinAI(Mannequin);
			break;
		}
	}

	for (auto It = MultiplayerPatrolTargets.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = MultiplayerNavigationStates.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerLastSupportedLocations.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerPatrolTargetHistory.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = MultiplayerPatrolNextTargets.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerPatrolLastLocations.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerPatrolLastDistances.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerPatrolStalledSeconds.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerObservationRemainingSeconds.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerObservationElapsedSeconds.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerObservationBaseYaw.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = MultiplayerObservedChaseTargets.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !IsActiveSurvivorTarget(It.Value().Get()))
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = MultiplayerSearchStates.CreateIterator(); It; ++It)
		if (!It.Key().IsValid()) It.RemoveCurrent();
}

void AMultiplayTestGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!HasAuthority() || DeltaSeconds <= 0.0f)
	{
		return;
	}
	// 12-24 complexity tool (measurement only, -ComplexitySpaceLog): bodies and bytes held by the mannequin AI and the bots.
	static const bool bComplexitySpaceLog = FParse::Param(FCommandLine::Get(), TEXT("ComplexitySpaceLog"));
	if (bComplexitySpaceLog && GetWorld())
	{
		static double NextSpaceLogAt = 0.0;
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now < NextSpaceLogAt - 60.0) NextSpaceLogAt = 0.0; // a new world restarts its clock
		if (Now >= NextSpaceLogAt)
		{
			NextSpaceLogAt = Now + 5.0;
			int32 Bodies = 0;
			for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It) Bodies += IsValid(*It) ? 1 : 0;
			UE_LOG(LogTemp, Display, TEXT("[Complexity] Multi At=%.0f Bodies=%d MannequinAIBytes=%llu BotBytes=%llu"), Now, Bodies,
				static_cast<unsigned long long>(GetMannequinAIDebugAllocatedSize()),
				static_cast<unsigned long long>(MatchBots ? MatchBots->GetDebugAllocatedSize() : 0));
		}
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		GameServerHeartbeatAccumulatorSeconds += DeltaSeconds;
		if (GameServerHeartbeatAccumulatorSeconds >= 3.0f)
		{
			GameServerHeartbeatAccumulatorSeconds = 0.0f;
			if (UProjectProject01GameInstance* GameInstance = Cast<UProjectProject01GameInstance>(GetGameInstance()))
			{
				GameInstance->SendGameServerHeartbeat();
			}
		}
	}

    if(MatchBots)MatchBots->Tick(DeltaSeconds);
	if(TickLoadingGate(DeltaSeconds))return;
    if(AffixRuntime&&AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress)AffixRuntime->Tick(this,DeltaSeconds);
    if(AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress)TickPlaygroundHideReveal(DeltaSeconds);
    if(AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress)TickPlaygroundFire();
    if(AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress){TickPlaygroundHideAndSeekAndWaves();TickPlaygroundGazeRules();TickPlaygroundEscalators();TickPlaygroundEscort();}
	if (AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress &&
		MatchTimeLimitSeconds > 0.0f && GetElapsedMatchSeconds() >= MatchTimeLimitSeconds)
	{
		FinishAuthoritativeMatch(TEXT("TimeLimit"));
	}
	ProcessReconnectTimeouts();
	TickGhostWhispers();
	VoiceAudibilityAccumulator+=DeltaSeconds;
	if(VoiceAudibilityAccumulator>=0.1f){VoiceAudibilityAccumulator=0;UpdateVoiceAudibility();}
	if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return;
	}
	SpectatorRefreshSeconds+=DeltaSeconds;
	if (SpectatorRefreshSeconds>=0.1f)
	{
		SpectatorRefreshSeconds=0;
		FinalizeLevelTransitionArrivals();
		RefreshSurvivorSpectatorTargets();
	}

	MultiplayerAIUpdateAccumulatorSeconds += DeltaSeconds;
	if (MultiplayerAIUpdateAccumulatorSeconds >= FMath::Max(0.01f, MultiplayerRepathInterval))
	{
		MultiplayerAIUpdateAccumulatorSeconds = 0.0f;
		UpdateMultiplayerMannequinAI();
	}

	SurvivorVisionCheckAccumulatorSeconds += DeltaSeconds;
	if (SurvivorVisionCheckAccumulatorSeconds < FMath::Max(SurvivorVisionCheckIntervalSeconds, 0.01f))
	{
		return;
	}

	SurvivorVisionCheckAccumulatorSeconds = 0.0f;
	UpdateSurvivorVisionFrozenStates();
}

void AMultiplayTestGameMode::UpdateVoiceAudibility()
{
	const auto* Voice=GetDefault<UProjectProject01VoiceChatSubsystem>(); // Read Config even on a dedicated server without a voice transport subsystem.
	for(const auto& Listener:MatchPlayerRecords)
	{
		auto* PC=Listener.Key.Get();const auto& Record=Listener.Value;
		if(!PC || Record.bServerBot || Record.Role!=TEXT("Survivor"))continue;
		const auto IsAudible=[this](const FMultiplayTestServerPlayerRecord& Player)
		{
			return AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress && !Player.bDisconnected && !Player.bForfeited &&
				Player.SurvivorState==EMultiplayTestSurvivorState::Active && Player.SurvivorPawn.IsValid();
		};
		APlayerCharacter* ListenerPawn=IsAudible(Record)?Record.SurvivorPawn.Get():nullptr;
		// A dead observer hears from the living target's position, but is never a speaker.
		if(!ListenerPawn && !Record.bDisconnected && !Record.bForfeited &&
			Record.SurvivorState==EMultiplayTestSurvivorState::Eliminated &&
			AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress)
		{
			auto* Observed=PC->SurvivorSpectatorView.Target.Get();
			for(const auto& Candidate:MatchPlayerRecords)
				if(IsAudible(Candidate.Value) && Candidate.Value.SurvivorPawn.Get()==Observed){ListenerPawn=Observed;break;}
		}
		const bool bAllowed=IsValid(ListenerPawn);
		TArray<FProjectVoiceAudibility> Peers;
		for(const auto& Other:MatchPlayerRecords)
		{
			if(Other.Key==Listener.Key || Other.Value.bServerBot || Other.Value.Role!=TEXT("Survivor"))continue;
			FProjectVoiceAudibility Peer;Peer.UserId=Other.Value.UserId;
			if(bAllowed && IsAudible(Other.Value))
			{
				const float Distance=FVector::Distance(ListenerPawn->GetActorLocation(),Other.Value.SurvivorPawn->GetActorLocation());
				Peer.Gain=Voice?Voice->CalculateDistanceGain(Distance):ProjectVoiceAudibility::DistanceGain(Distance,350,1800,1);
			}
			// Custom game ghost: during its whisper window only the living hear it, at full volume wherever they are.
			else if(IsAudible(Record) && IsGhost(Other.Value) && GhostWhisperUntil.Contains(Other.Key))Peer.Gain=1.f;
			Peers.Add(MoveTemp(Peer));
		}
		PC->ClientUpdateVoiceAudibility(Record.MatchId,bAllowed,Peers);
	}
}

void AMultiplayTestGameMode::PreLogin(
	const FString& Options,
	const FString& Address,
	const FUniqueNetIdRepl& UniqueId,
	FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (!ErrorMessage.IsEmpty())
	{
		return;
	}
	if (GetNetMode() == NM_Standalone || !bRequireGameJoinTicket || IsLocalEditorPlaySession(GetWorld()))
	{
		if (GetNumPlayers() >= ExpectedMatchPlayers)
		{
			ErrorMessage = TEXT("The match is full.");
		}
		return;
	}

	const FString Ticket = UGameplayStatics::ParseOption(Options, TEXT("GameTicket"));
	const FString RequestedRoomId = UGameplayStatics::ParseOption(Options, TEXT("LobbyRoomId"));
	FProjectProject01ValidatedJoinClaim Claim;
    auto* SecurityInstance=GetGameInstance<UProjectProject01GameInstance>();
	if (Ticket.IsEmpty() || !SecurityInstance || !SecurityInstance->ConsumeValidatedJoinClaim(Ticket, Claim))
	{
		ErrorMessage = TEXT("A valid one-time game connection ticket is required.");
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Security rejected a connection from %s without a validated game ticket."), *Address);
		return;
	}
	if (Claim.RoomId.IsEmpty() || Claim.MatchId.IsEmpty() ||
		(Claim.Role != TEXT("Mannequin") && Claim.Role != TEXT("Survivor") && Claim.Role != TEXT("Observer")) ||
		(!RequestedRoomId.IsEmpty() && !RequestedRoomId.Equals(Claim.RoomId, ESearchCase::CaseSensitive)))
	{
		ErrorMessage = TEXT("The game connection ticket does not match this room.");
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Security rejected a game ticket with inconsistent room or role data."));
		return;
	}
	FString VersionError;
	if (!FProjectProject01VersionContract::Matches(
		Claim.ClientBuildVersion, Claim.DedicatedServerBuildVersion, Claim.ApiVersion, Claim.GameDataVersion,
		Claim.NetworkProtocolVersion, VersionError))
	{
		ErrorMessage = VersionError;
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Security rejected an incompatible client: %s"), *VersionError);
		return;
	}

	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (!Claim.UserId.IsEmpty() && Pair.Value.UserId == Claim.UserId && Pair.Key.IsValid())
		{
			ErrorMessage = TEXT("This account is already connected to the match.");
			return;
		}
	}
	const FMultiplayTestServerPlayerRecord* DisconnectedRecord =
		Claim.UserId.IsEmpty() ? nullptr : DisconnectedMatchRecords.Find(Claim.UserId);
	const FMultiplayTestMatchResult* CompletedResult =
		Claim.UserId.IsEmpty() ? nullptr : CompletedResultsByUserId.Find(Claim.UserId);
	const bool bKnownReconnect =
		(DisconnectedRecord != nullptr && !DisconnectedRecord->bForfeited &&
		 DisconnectedRecord->MatchId == Claim.MatchId && DisconnectedRecord->Role == Claim.Role) ||
		(CompletedResult != nullptr && CompletedResult->MatchId == Claim.MatchId && CompletedResult->Role == Claim.Role);
    const bool Observer=Claim.Role==TEXT("Observer");int32 ObserverCount=0;
    for(TActorIterator<AProjectOpenObserverController> It(GetWorld());It;++It)
    {++ObserverCount;if(It->GetAuthenticatedUserId()==Claim.UserId){ErrorMessage=TEXT("This observer is already connected.");return;}}
    if(Observer&&(ObserverCount>=2||(!AuthoritativeMatchId.IsEmpty()&&AuthoritativeMatchId!=Claim.MatchId)))
    {ErrorMessage=TEXT("No observer admission is available for this match.");return;}
	if (!Observer && (AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress ||
		 AuthoritativeMatchPhase == EMultiplayTestMatchPhase::Ending ||
		 AuthoritativeMatchPhase == EMultiplayTestMatchPhase::Results) && !bKnownReconnect)
	{
		ErrorMessage = TEXT("The match is already in progress and this account has no reconnect slot.");
		return;
	}
	if (!Observer && !bKnownReconnect && MatchPlayerRecords.Num() >= ExpectedMatchPlayers)
	{
		ErrorMessage = TEXT("The match is full.");
		return;
	}

    if(!IsPlaygroundTicketConsistent(Claim.CustomRules,Claim.Affixes,Claim.MatchMode,ErrorMessage))return;
    if(!AcceptCustomRules(Claim.MatchId,Claim.CustomRules,ErrorMessage))return;
    if(!AcceptMatchAffixes(Claim.MatchId,Claim.Affixes,ErrorMessage))return;
    if(!AcceptMatchMode(Claim.MatchId,Claim.MatchMode,ErrorMessage))return;
    if(MatchBots&&!MatchBots->AcceptRoster(Claim.RoomId,Claim.MatchId,Claim.Bots,ErrorMessage))return;
	PendingValidatedJoinClaims.Add(Ticket, MoveTemp(Claim));
}

FString AMultiplayTestGameMode::InitNewPlayer(
	APlayerController* NewPlayerController,
	const FUniqueNetIdRepl& UniqueId,
	const FString& Options,
	const FString& Portal)
{
	AMultiplayTestPlayerController* MultiplayController = Cast<AMultiplayTestPlayerController>(NewPlayerController);
	FString LobbyRole;
	const FString Ticket = UGameplayStatics::ParseOption(Options, TEXT("GameTicket"));
	if (FProjectProject01ValidatedJoinClaim* Claim = PendingValidatedJoinClaims.Find(Ticket))
	{
		LobbyRole = Claim->Role;
		if (IsValid(MultiplayController))
		{
			MultiplayController->SetAuthenticatedLobbyIdentity(*Claim);
		}
		PendingValidatedJoinClaims.Remove(Ticket);
	}
	else if (!bRequireGameJoinTicket || GetNetMode() == NM_Standalone || IsLocalEditorPlaySession(GetWorld()))
	{
		// 티켓 검증을 명시적으로 끈 로컬 호환 모드에서만 과거 URL 역할 옵션을 허용한다.
		LobbyRole = UGameplayStatics::ParseOption(Options, TEXT("LobbyRole"));
	}
	if (IsValid(MultiplayController) &&
		(LobbyRole.Equals(TEXT("Mannequin"), ESearchCase::IgnoreCase) ||
		 LobbyRole.Equals(TEXT("Survivor"), ESearchCase::IgnoreCase)))
	{
		ExplicitRoleControllers.Add(MultiplayController);
		if (LobbyRole.Equals(TEXT("Mannequin"), ESearchCase::IgnoreCase))
		{
			RequestedMannequinControllers.Add(MultiplayController);
		}
		UE_LOG(LogProjectProject01Multiplayer, Log,
			TEXT("%s received validated lobby role %s."), *GetNameSafe(MultiplayController), *LobbyRole);
	}
	return Super::InitNewPlayer(NewPlayerController, UniqueId, Options, Portal);
}

void AMultiplayTestGameMode::PostLogin(APlayerController* NewPlayer)
{
    if(auto* Observer=Cast<AProjectOpenObserverController>(NewPlayer))
    {Super::PostLogin(NewPlayer);Observer->Admit();return;}
	AMultiplayTestPlayerController* NewMultiplayController = Cast<AMultiplayTestPlayerController>(NewPlayer);
	const bool bHasExplicitRole = IsValid(NewMultiplayController) && ExplicitRoleControllers.Contains(NewMultiplayController);
	const bool bRequestedMannequin = IsValid(NewMultiplayController) && RequestedMannequinControllers.Contains(NewMultiplayController);
	if (IsValid(NewMultiplayController) && !MannequinController.IsValid() &&
		(bRequestedMannequin || !bHasExplicitRole))
	{
		MannequinController = NewMultiplayController;
		UE_LOG(LogProjectProject01Multiplayer, Log,
			TEXT("%s was assigned as the mannequin controller (%s)."), *NewMultiplayController->GetName(),
			bRequestedMannequin ? TEXT("lobby role") : TEXT("legacy first-player fallback"));
	}
	else if (!IsValid(NewMultiplayController))
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("MultiplayTest requires AMultiplayTestPlayerController, but %s connected."), *GetNameSafe(NewPlayer));
	}

	Super::PostLogin(NewPlayer);

	if (IsValid(NewMultiplayController))
	{
		if (const FMultiplayTestMatchResult* CompletedResult = CompletedResultsByUserId.Find(
			NewMultiplayController->GetAuthenticatedUserId()))
		{
			NewMultiplayController->SetServerMatchState(EMultiplayTestMatchPhase::Results,
				CompletedResult->Role == TEXT("Survivor") ? EMultiplayTestSurvivorState::Eliminated : EMultiplayTestSurvivorState::NotApplicable);
			NewMultiplayController->DeliverMatchResultToOwner(*CompletedResult);
			return;
		}
		if (RestoreDisconnectedMatchPlayer(NewMultiplayController))
		{
			InitializeLoadingGate(NewMultiplayController);
			return;
		}
	}

	// 스폰 후보는 이미 무작위로 골랐고, 여기서 다시 0~9 중 하나를 무작위로 골라
	// 마네킹 플레이어가 실제로 빙의한 상태로 시작한다(이중 무작위 배정).
	if (IsMannequinController(NewMultiplayController) &&
		bServerWorldInitialized)
	{
		AssignRandomInitialMannequinView(NewMultiplayController);
	}

	RegisterMatchPlayer(NewMultiplayController);
	InitializeLoadingGate(NewMultiplayController);
	TryStartAuthoritativeMatch();
}

void AMultiplayTestGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
    if(NewPlayer&&NewPlayer->IsA<AProjectOpenObserverController>())return;
	const AMultiplayTestPlayerController* MultiplayController =
		Cast<AMultiplayTestPlayerController>(NewPlayer);
	if (IsMannequinController(MultiplayController))
	{
		// 마네킹 역할은 일반 생존자 Pawn을 생성하지 않지만, OnlySpectator로 만들지도 않는다.
		// OnlySpectator는 APlayerController::OnPossess에서 이후 R 빙의를 거부하므로 시점 전용 대기만 수행한다.
		return;
	}
	if (IsValid(MultiplayController) && MultiplayController->IsLevelTransitionCarryover() &&
		!MultiplayController->ShouldSpawnAfterLevelTransition())
	{
		// 이전 맵에서 탈락했거나 다음 구간에 도착하지 못한 생존자는 새 Pawn을 만들지 않는다.
		return;
	}
	if (const auto* Record=MatchPlayerRecords.Find(MultiplayController); Record &&
		(Record->bForfeited || Record->SurvivorState==EMultiplayTestSurvivorState::Eliminated ||
		 Record->SurvivorState==EMultiplayTestSurvivorState::Escaped))
	{
		// FinalizeLevelTransitionArrivals clears the carryover flags; that must not permit a later restart.
		return;
	}

	Super::HandleStartingNewPlayer_Implementation(NewPlayer);
}

void AMultiplayTestGameMode::HandleSeamlessTravelPlayer(AController*& Controller)
{
    if(Controller&&Controller->IsA<AProjectOpenObserverController>())
    {
        // Engine swaps controller classes before our registration hook. Preserve the
        // separately admitted observer class instead of turning it into a survivor.
        TGuardValue<TSubclassOf<APlayerController>> ObserverClass(PlayerControllerClass,AProjectOpenObserverController::StaticClass());
        Super::HandleSeamlessTravelPlayer(Controller);
        if(auto* Observer=Cast<AProjectOpenObserverController>(Controller))Observer->Admit();
        return;
    }
	Super::HandleSeamlessTravelPlayer(Controller);
    if(auto* Observer=Cast<AProjectOpenObserverController>(Controller)){Observer->Admit();return;}

	AMultiplayTestPlayerController* MultiplayController =
		Cast<AMultiplayTestPlayerController>(Controller);
	if (!IsValid(MultiplayController))
	{
		return;
	}

	ExplicitRoleControllers.Add(MultiplayController);
	if (MultiplayController->GetAuthenticatedRole().Equals(TEXT("Mannequin"), ESearchCase::IgnoreCase))
	{
		RequestedMannequinControllers.Add(MultiplayController);
		MannequinController = MultiplayController;
		// 12-24 (BasementRoundTrip, 250 ms lag): when the server finishes seamless travel after its clients, this runs before
		// BeginPlay has spawned the floor's mannequins, so there was no body to choose and an error was logged. Choose it only
		// once the floor is ready, like PostLogin does; BeginPlay assigns a body to any mannequin player still without one.
		if (bServerWorldInitialized)
		{
			AssignRandomInitialMannequinView(MultiplayController);
		}
	}

	RegisterMatchPlayer(MultiplayController);
	InitializeLoadingGate(MultiplayController);
	TryStartAuthoritativeMatch();
}

AActor* AMultiplayTestGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (!HasAuthority() || !IsValid(Player) || Player->IsA<AProjectOpenObserverController>() || IsMannequinController(Cast<AMultiplayTestPlayerController>(Player)))
	{
		return Super::ChoosePlayerStart_Implementation(Player);
	}
	// Arrival is chosen before a new survivor pawn is created, never teleported after fade-in.
	if (const auto* PC = Cast<AMultiplayTestPlayerController>(Player);
		PC && PC->IsLevelTransitionCarryover() && PC->ShouldSpawnAfterLevelTransition())
	{
		if (AActor* Arrival = AProjectProject01Elevator::FindArrivalStart(GetWorld(), OptionsString)) return Arrival;
	}

	if (const TWeakObjectPtr<AActor>* Existing = AssignedSurvivorSpawnPoints.Find(Player);
		Existing != nullptr && Existing->IsValid())
	{
		return Existing->Get();
	}

	TSet<const AActor*> AlreadyAssigned;
	for (const TPair<TWeakObjectPtr<AController>, TWeakObjectPtr<AActor>>& Pair : AssignedSurvivorSpawnPoints)
	{
		if (Pair.Value.IsValid())
		{
			AlreadyAssigned.Add(Pair.Value.Get());
		}
	}

	// The planned starts in order (each in a different area); any further survivor falls back to a free spot.
	EnsureSurvivorStartPlan();
	for (const TWeakObjectPtr<AActor>& Planned : PlannedSurvivorStarts)
	{
		if (AActor* Start = Planned.Get(); Start && !AlreadyAssigned.Contains(Start))
		{
			AssignedSurvivorSpawnPoints.Add(Player, Start);
			UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("Assigned survivor %s to planned start %s at %s."),
				*GetNameSafe(Player), *GetNameSafe(Start), *Start->GetActorLocation().ToCompactString());
			return Start;
		}
	}

	TArray<AProjectProject01RoleSpawnPoint*> Available;
	for (AProjectProject01RoleSpawnPoint* SpawnPoint : GetRoleSpawnPoints(EProjectProject01SpawnRole::Survivor))
	{
		if (IsValid(SpawnPoint) && !AlreadyAssigned.Contains(SpawnPoint))
		{
			Available.Add(SpawnPoint);
		}
	}
	if (Available.IsEmpty())
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("No unclaimed survivor role spawn point is available. Falling back to the default PlayerStart selection."));
		return Super::ChoosePlayerStart_Implementation(Player);
	}

	AProjectProject01RoleSpawnPoint* Selected = Available[FMath::RandHelper(Available.Num())];
	AssignedSurvivorSpawnPoints.Add(Player, Selected);
	UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("Assigned survivor %s to random spawn point %s."),
		*GetNameSafe(Player), *GetNameSafe(Selected));
	return Selected;
}

void AMultiplayTestGameMode::Logout(AController* Exiting)
{
	AMultiplayTestPlayerController* ExitingMultiplayController = Cast<AMultiplayTestPlayerController>(Exiting);
	FMultiplayTestServerPlayerRecord LeavingRecord;
	bool bHadMatchRecord = false;
	if (FMultiplayTestServerPlayerRecord* Record = MatchPlayerRecords.Find(ExitingMultiplayController))
	{
		SnapshotPlayerRecord(ExitingMultiplayController, *Record);
		LeavingRecord = *Record;
		bHadMatchRecord = true;
	}
	RequestedMannequinControllers.Remove(ExitingMultiplayController);
	ExplicitRoleControllers.Remove(ExitingMultiplayController);
	AssignedSurvivorSpawnPoints.Remove(Exiting);
	if (IsMannequinController(ExitingMultiplayController))
	{
		if (AMannequinAICharacter* ControlledMannequin = Cast<AMannequinAICharacter>(ExitingMultiplayController->GetPawn());
			IsValid(ControlledMannequin))
		{
			ExitingMultiplayController->UnPossess();
			QueueDefaultAIControllerRestore(ControlledMannequin);
		}

		MannequinController.Reset();
		UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("The mannequin controller disconnected."));
	}
	// Custom game infection: the body an infected player leaves behind is played by the usual mannequin AI. A
	// reconnecting player takes it back (SpawnInfectedForCarriedRecords).
	else if (IsInfectedController(ExitingMultiplayController))
	{
		if (AMannequinAICharacter* Body = Cast<AMannequinAICharacter>(ExitingMultiplayController->GetPawn()); IsValid(Body))
		{
			ExitingMultiplayController->UnPossess();
			Body->SetManualControlEnabled(false);
			QueueDefaultAIControllerRestore(Body);
		}
	}

	if (bHadMatchRecord && AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress &&
		!LeavingRecord.bForfeited && !ExitingMultiplayController->bVoluntaryExitDeclared)
	{
		// A survivor still in play who leaves: with a human teammate still playing, a stand-in bot plays on in the
		// leaver's place for the grace (and after it, as a desertion); with none, it is a desertion at once and the
		// match resolves now. A survivor already out (caught or escaped) who leaves keeps that result. Alone with bots
		// (one person in a bot match) there is no desertion: leaving is a loss and the match ends.
		const bool bLeftInPlay = LeavingRecord.Role == TEXT("Survivor") && !LeavingRecord.bServerBot &&
			(LeavingRecord.SurvivorState == EMultiplayTestSurvivorState::Active ||
			 LeavingRecord.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting);
		const bool bTeammatePlaying = HasOtherHumanSurvivorInPlay(ExitingMultiplayController);
		LeavingRecord.bDisconnected = true;
		LeavingRecord.ReconnectDeadlineWorldSeconds = GetWorld()->GetTimeSeconds() + ReconnectGraceSeconds;
		if (!CountsAsDesertion())
		{
			// Alone with bots: leaving at any point is a loss, never a desertion, and the match ends now.
			LeavingRecord.ReconnectDeadlineWorldSeconds = 0.0;
			if (bLeftInPlay) LeavingRecord.SurvivorState = EMultiplayTestSurvivorState::Eliminated;
			DisconnectedMatchRecords.Add(LeavingRecord.UserId, LeavingRecord);
			RecordTimeline(EProjectMatchEvent::Disconnected, LeavingRecord.DisplayName);
			if (UProjectProject01GameInstance* GameInstance = GetGameInstance<UProjectProject01GameInstance>(); IsValid(GameInstance))
			{
				GameInstance->NotifyAuthoritativePlayerForfeit(AuthoritativeMatchId, LeavingRecord.UserId, LeavingRecord.Role, false);
			}
			const bool bMannequin = LeavingRecord.Role == TEXT("Mannequin");
			GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, bMannequin]()
			{
				if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return;
				if (bMannequin) FinishAuthoritativeMatch(TEXT("MannequinLeft"));
				else CheckForMatchCompletion();
			}));
		}
		else
		{
			if (bLeftInPlay && bTeammatePlaying && LeavingRecord.SurvivorState == EMultiplayTestSurvivorState::Active && MatchBots)
			{
				LeavingRecord.bReplacedByBot = MatchBots->AddStandIn(LeavingRecord);
			}
			DisconnectedMatchRecords.Add(LeavingRecord.UserId, LeavingRecord);
			RecordTimeline(EProjectMatchEvent::Disconnected, LeavingRecord.DisplayName);
			if (LeavingRecord.bReplacedByBot)
			{
				RecordTimeline(EProjectMatchEvent::ReplacedByBot, LeavingRecord.DisplayName);
			}
			if (bLeftInPlay && !bTeammatePlaying)
			{
				// Next tick: this controller's own logout finishes before the match may resolve.
				const FString UserId = LeavingRecord.UserId;
				GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, UserId]()
				{
					if (FMultiplayTestServerPlayerRecord* Deserter = DisconnectedMatchRecords.Find(UserId); Deserter && !Deserter->bForfeited)
					{
						ApplyForfeit(*Deserter, TEXT("Deserted"));
					}
				}));
			}
			UE_LOG(LogProjectProject01Multiplayer, Warning,
				TEXT("%s disconnected unexpectedly; reconnect is allowed for %.1f seconds."),
				*LeavingRecord.UserId, ReconnectGraceSeconds);
		}
	}
	else if (bHadMatchRecord && LeavingRecord.bForfeited && !LeavingRecord.UserId.IsEmpty())
	{
		DisconnectedMatchRecords.Add(LeavingRecord.UserId, LeavingRecord);
	}
	else if (bHadMatchRecord && AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress && !LeavingRecord.UserId.IsEmpty())
	{
		// Left through the menu after being caught or escaping: gone for good, and that result is still recorded
		// at the end of the match (a loss for a caught survivor). Only the room seat is released now.
		LeavingRecord.bDisconnected = false;
		LeavingRecord.ReconnectDeadlineWorldSeconds = 0.0;
		DisconnectedMatchRecords.Add(LeavingRecord.UserId, LeavingRecord);
		if (UProjectProject01GameInstance* GameInstance = GetGameInstance<UProjectProject01GameInstance>(); IsValid(GameInstance))
		{
			GameInstance->NotifyAuthoritativePlayerForfeit(AuthoritativeMatchId, LeavingRecord.UserId, LeavingRecord.Role, false);
		}
	}
	if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::Ending &&
		AuthoritativeMatchPhase != EMultiplayTestMatchPhase::Results)
	{
		MatchPlayerRecords.Remove(ExitingMultiplayController);
		ResultVerificationStatus.Remove(ExitingMultiplayController);
	}

	Super::Logout(Exiting);

	// 방에 남은 모든 사용자가 복귀한 뒤 다음 경기를 시작하면 이전 경기의 Actor 상태가
	// 남지 않도록, 마지막 접속자가 빠진 데디케이티드 서버 월드를 초기 맵으로 다시 연다.
	// 짧은 지연은 같은 프레임의 Logout/PlayerArray 정리가 끝난 뒤 인원 수를 확인하기 위함이다.
	if (UWorld* World = GetWorld(); IsValid(World) && World->GetNetMode() == NM_DedicatedServer)
	{
		World->GetTimerManager().ClearTimer(EmptyDedicatedServerResetTimer);
		World->GetTimerManager().SetTimer(
			EmptyDedicatedServerResetTimer,
			this,
			&AMultiplayTestGameMode::ResetDedicatedServerWorldIfEmpty,
			1.0f,
			false);
	}
}

void AMultiplayTestGameMode::DeclareVoluntaryExit(AMultiplayTestPlayerController* RequestingController)
{
	if (!HasAuthority() || !IsValid(RequestingController) ||
		AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return;
	}
	if (FMultiplayTestServerPlayerRecord* Record = MatchPlayerRecords.Find(RequestingController))
	{
		SnapshotPlayerRecord(RequestingController, *Record);
		// Alone with bots only escaping or catching everyone wins: leaving is a plain loss (no forfeit) and ends the match.
		if (!CountsAsDesertion())
		{
			RecordTimeline(EProjectMatchEvent::Eliminated, Record->DisplayName);
			if (Record->Role == TEXT("Mannequin"))
			{
				FinishAuthoritativeMatch(TEXT("MannequinLeft"));
				return;
			}
			if (Record->SurvivorState == EMultiplayTestSurvivorState::Active || Record->SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting)
			{
				Record->SurvivorState = EMultiplayTestSurvivorState::Eliminated;
				if (APlayerCharacter* Survivor = Record->SurvivorPawn.Get(); IsValid(Survivor))
				{
					if (UCharacterMovementComponent* Movement = Survivor->GetCharacterMovement(); IsValid(Movement))
					{
						Movement->StopMovementImmediately();
						Movement->DisableMovement();
					}
					Survivor->SetActorEnableCollision(false);
					Survivor->SetActorHiddenInGame(true);
				}
			}
			RequestingController->SetServerMatchState(AuthoritativeMatchPhase, Record->SurvivorState);
			CheckForMatchCompletion();
			return;
		}
		// Already caught or escaped: that result stands (the record is settled when this player logs out).
		if (Record->Role == TEXT("Survivor") && Record->SurvivorState != EMultiplayTestSurvivorState::Active &&
			Record->SurvivorState != EMultiplayTestSurvivorState::TransitionWaiting)
		{
			return;
		}
		// Leaving while in play is a desertion like quitting the game, only settled at once (it was a choice).
		// Leaving alive beside a human teammate still playing: a stand-in bot plays on with the remaining lives.
		// The stand-in joins MatchPlayerRecords, which may move this record: look it up again afterwards.
		if (Record->Role == TEXT("Survivor") && Record->SurvivorState == EMultiplayTestSurvivorState::Active &&
			MatchBots && HasOtherHumanSurvivorInPlay(RequestingController) &&
			MatchBots->AddStandIn(FMultiplayTestServerPlayerRecord(*Record)))
		{
			Record = &MatchPlayerRecords.FindChecked(RequestingController);
			Record->bReplacedByBot = true;
			RecordTimeline(EProjectMatchEvent::ReplacedByBot, Record->DisplayName);
		}
		ApplyForfeit(*Record, TEXT("VoluntaryExit"));
		RequestingController->SetServerMatchState(AuthoritativeMatchPhase, Record->SurvivorState);
		if (Record->Role == TEXT("Survivor") &&
			AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress)
		{
			EnterSurvivorSpectator(RequestingController);
		}
	}
}

void AMultiplayTestGameMode::BindEscapeTriggers()
{
	if (!HasAuthority() || !IsValid(GetWorld()))
	{
		return;
	}

	int32 BoundTriggerCount = 0;
	for (TActorIterator<ATriggerBox> It(GetWorld()); It; ++It)
	{
		ATriggerBox* Trigger = *It;
		if (!IsValid(Trigger) || !Trigger->ActorHasTag(EscapeTriggerActorTag))
		{
			continue;
		}

		Trigger->OnActorBeginOverlap.AddUniqueDynamic(
			this, &AMultiplayTestGameMode::HandleEscapeTriggerBeginOverlap);
		++BoundTriggerCount;
	}

	if (BoundTriggerCount <= 0)
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("No multiplayer escape TriggerBox is tagged %s. Survivor escape cannot finish the match or open the result UI."),
			*EscapeTriggerActorTag.ToString());
#if WITH_EDITOR
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(
				-1, 12.0f, FColor::Red,
				TEXT("멀티 종료 조건 누락: TriggerBox에 ProjectProject01Escape 태그가 없어 탈출 결과 UI가 열리지 않습니다."));
		}
#endif
	}
	else
	{
		UE_LOG(LogProjectProject01Multiplayer, Log,
			TEXT("Bound %d escape TriggerBox actor(s) tagged %s."),
			BoundTriggerCount, *EscapeTriggerActorTag.ToString());
	}
}

void AMultiplayTestGameMode::HandleEscapeTriggerBeginOverlap(AActor* OverlappedActor, AActor* OtherActor)
{
	APlayerCharacter* Survivor = Cast<APlayerCharacter>(OtherActor);
	// Custom game escort: only the escapee leaves (its arrival is read by TickPlaygroundEscort); survivors stay in.
	if (HasPlaygroundEscort())
	{
		if (IsValid(Survivor) && Survivor == PlaygroundEscapee.Get() && OverlappedActor == EscortGoal.Get()) EndPlaygroundEscortRound(true);
		return;
	}
	// Custom game "together" escape (Docs/CustomGamePlayground.md 12.1): the exit lets survivors out only once every
	// survivor still in play stands in it; then they all leave together.
	if (CustomMatchRules.bEnabled && CustomMatchRules.EscapeMode == int32(ProjectPlaygroundRules::EEscapeMode::Together) && IsValid(OverlappedActor))
	{
		TArray<APlayerCharacter*> Inside, Missing;
		for (const auto& Pair : MatchPlayerRecords)
			if (Pair.Value.Role == TEXT("Survivor") && Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active)
				if (APlayerCharacter* Living = Pair.Value.SurvivorPawn.Get(); IsValid(Living))
					(Living == Survivor || OverlappedActor->IsOverlappingActor(Living) ? Inside : Missing).Add(Living);
		if (!Missing.IsEmpty())
		{
			if (auto* Controller = IsValid(Survivor) ? Cast<AMultiplayTestPlayerController>(Survivor->GetController()) : nullptr; Controller && !Controller->IsServerControlledBot())
				Controller->ClientShowAffixNotice(TEXT("함께 탈출: 살아 있는 동료가 모두 출구에 모여야 나갈 수 있습니다."), 3.f);
			return;
		}
		for (APlayerCharacter* Living : Inside) MarkSurvivorEscaped(Living);
		return;
	}
	MarkSurvivorEscaped(Survivor);
}

void AMultiplayTestGameMode::RegisterMatchPlayer(AMultiplayTestPlayerController* Controller)
{
	if (!HasAuthority() || !IsValid(Controller) || Controller->IsA<AProjectOpenObserverController>() || MatchPlayerRecords.Contains(Controller))
	{
		return;
	}
    Controller->SetMatchAffixes(MatchAffixes);
    Controller->SetPlaygroundDarkness(CustomMatchRules.bEnabled?CustomMatchRules.Darkness:0); // Custom game darkness on this player's screen.
    Controller->SetPlaygroundSoundOnlyMeters(CustomMatchRules.bEnabled?CustomMatchRules.SoundOnlyMeters:0);

	FMultiplayTestServerPlayerRecord Record;
    Record.bServerBot=Controller->IsServerControlledBot();
	Record.UserId = Controller->GetAuthenticatedUserId();
	Record.MatchId = Controller->GetAuthenticatedMatchId();
	// 티켓 검증을 생략하는 Standalone/로컬 PIE에서도 통신 기능을 서로 격리된
	// 하나의 테스트 매치로 묶는다. 실제 티켓 기반 접속에서는 인증된 값을 그대로 쓴다.
	if (Record.UserId.IsEmpty() &&
		(GetNetMode() == NM_Standalone || !bRequireGameJoinTicket || IsLocalEditorPlaySession(GetWorld())))
	{
		Record.UserId = FString::Printf(TEXT("LocalPIE-%d"), Controller->GetUniqueID());
	}
	if (Record.MatchId.IsEmpty() &&
		(GetNetMode() == NM_Standalone || !bRequireGameJoinTicket || IsLocalEditorPlaySession(GetWorld())))
	{
		if (AuthoritativeMatchId.IsEmpty())
		{
			AuthoritativeMatchId = FString::Printf(TEXT("LocalPIE-%s"), *GetWorld()->GetMapName());
		}
		Record.MatchId = AuthoritativeMatchId;
	}
	Record.Role = IsMannequinController(Controller) ? TEXT("Mannequin") : TEXT("Survivor");
	Record.DisplayName = Controller->GetAuthenticatedDisplayName();
	if (Record.DisplayName.IsEmpty()) Record.DisplayName = IsValid(Controller->PlayerState)
		? Controller->PlayerState->GetPlayerName() : FString();
	if (Record.DisplayName.IsEmpty()) Record.DisplayName = Record.Role == TEXT("Mannequin")
		? TEXT("마네킹") : FString::Printf(TEXT("생존자 %d"), MatchPlayerRecords.Num()+1);
	Record.SurvivorState = Record.Role == TEXT("Survivor")
		? (Controller->IsLevelTransitionCarryover() && !Controller->ShouldSpawnAfterLevelTransition()
			? EMultiplayTestSurvivorState::Eliminated
			: EMultiplayTestSurvivorState::Active)
		: EMultiplayTestSurvivorState::NotApplicable;
	Record.SurvivorPawn = Record.Role == TEXT("Survivor")
		? Cast<APlayerCharacter>(Controller->GetPawn())
		: nullptr;
	if (Record.SurvivorPawn.IsValid()) Record.RemainingDeathCount = Record.SurvivorPawn->GetRemainingDeathCount();
    if(Controller->IsLevelTransitionCarryover())
    {
        const auto* Instance=GetGameInstance<UProjectProject01GameInstance>();
        const auto Carry=Instance?Instance->ServerMatchCarryover:nullptr;
        if(Carry&&Carry->MatchId==Record.MatchId)
        {
            if(const auto* Previous=Carry->Players.Find(Record.UserId);Previous&&Previous->Role==Record.Role)
            {
                const auto Pawn=Record.SurvivorPawn;const auto State=Record.SurvivorState;
                Record=*Previous;Record.SurvivorPawn=Pawn;Record.SurvivorState=State;Record.bDisconnected=false;
                MatchCarryover=Carry;ExpectedMatchPlayers=Carry->Players.Num();
            }
        }
    }

	ApplySurvivorHandicap(Controller, Record); // Custom game personal handicap (death count on the first floor only).
	if (AuthoritativeMatchId.IsEmpty() && !Record.MatchId.IsEmpty())
	{
		AuthoritativeMatchId = Record.MatchId;
	}
	MatchPlayerRecords.Add(Controller, MoveTemp(Record));
	Controller->SetServerMatchState(
		EMultiplayTestMatchPhase::RoleAssignment,
		MatchPlayerRecords.FindChecked(Controller).SurvivorState);
	if(!Controller->IsServerControlledBot())Controller->ClientConfigureSurvivorCommunication(
		MatchPlayerRecords.FindChecked(Controller).UserId,
		MatchPlayerRecords.FindChecked(Controller).MatchId,
		MatchPlayerRecords.FindChecked(Controller).Role);
}

bool AMultiplayTestGameMode::RestoreDisconnectedMatchPlayer(AMultiplayTestPlayerController* Controller)
{
	if (!HasAuthority() || !IsValid(Controller) || Controller->GetAuthenticatedUserId().IsEmpty())
	{
		return false;
	}
	FMultiplayTestServerPlayerRecord* Saved = DisconnectedMatchRecords.Find(Controller->GetAuthenticatedUserId());
	if (Saved == nullptr || Saved->MatchId != Controller->GetAuthenticatedMatchId() || Saved->bForfeited)
	{
		return false;
	}

	FMultiplayTestServerPlayerRecord Restored = *Saved;
	DisconnectedMatchRecords.Remove(Controller->GetAuthenticatedUserId());
	Restored.bDisconnected = false;
	Restored.ReconnectDeadlineWorldSeconds = 0.0;
	// Back within the grace: take over from the stand-in where it is, with the lives it kept (or as it ended).
	if (Restored.bReplacedByBot && MatchBots)
	{
		FTransform Where = Restored.LastPawnTransform;
		int32 Lives = Restored.RemainingDeathCount;
		EMultiplayTestSurvivorState State = Restored.SurvivorState;
		if (MatchBots->ReleaseStandIn(Restored.UserId, Where, Lives, State))
		{
			Restored.LastPawnTransform = Where;
			Restored.RemainingDeathCount = Lives;
			// The stand-in's escape is not the player's: a player who comes back after it got out has not escaped.
			Restored.SurvivorState = State == EMultiplayTestSurvivorState::Escaped ? EMultiplayTestSurvivorState::Eliminated : State;
		}
		Restored.bReplacedByBot = false;
	}
	if (Restored.Role == TEXT("Survivor"))
	{
		APlayerCharacter* Survivor = Cast<APlayerCharacter>(Controller->GetPawn());
		Restored.SurvivorPawn = Survivor;
		if (IsValid(Survivor))
		{
			Survivor->SetActorTransform(Restored.LastPawnTransform, false, nullptr, ETeleportType::TeleportPhysics);
			Survivor->SetRemainingDeathCountForGameMode(Restored.RemainingDeathCount);
			if (Restored.SurvivorState != EMultiplayTestSurvivorState::Active)
			{
				if (UCharacterMovementComponent* Movement = Survivor->GetCharacterMovement(); IsValid(Movement))
				{
					Movement->StopMovementImmediately();
					Movement->DisableMovement();
				}
				Survivor->SetActorEnableCollision(false);
				Survivor->SetActorHiddenInGame(true);
			}
		}
	}
	MatchPlayerRecords.Add(Controller, Restored);
	RecordTimeline(EProjectMatchEvent::Reconnected, Restored.DisplayName);
	Controller->SetServerMatchState(AuthoritativeMatchPhase, Restored.SurvivorState);
	Controller->ClientConfigureSurvivorCommunication(
		Restored.UserId, Restored.MatchId, Restored.Role);

	if (Restored.Role == TEXT("Mannequin"))
	{
		MannequinController = Controller;
		if (Restored.ViewedMannequinSlot >= 0)
		{
			TryPossessMannequin(Controller, Restored.ViewedMannequinSlot);
			if (Restored.bWasManualMannequinControl)
			{
				TryEnableMannequinManualControl(Controller);
			}
		}
	}
	else if (Restored.bInfected && HasPlaygroundInfection())
	{
		SpawnInfectedForCarriedRecords(); // Takes the infected body back from the mannequin AI.
	}
	else if (Restored.SurvivorState == EMultiplayTestSurvivorState::Eliminated ||
		Restored.SurvivorState == EMultiplayTestSurvivorState::Escaped)
	{
		APlayerCharacter* Target = FindLivingSurvivorSpectatorTarget(Controller, 1);
		Controller->EnterSurvivorSpectator(
			Target, Restored.SurvivorState == EMultiplayTestSurvivorState::Escaped && IsValid(Target));
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Restored reconnecting %s player %s for match %s."),
		*Restored.Role, *Restored.UserId, *Restored.MatchId);
	return true;
}

void AMultiplayTestGameMode::SnapshotPlayerRecord(
	AMultiplayTestPlayerController* Controller,
	FMultiplayTestServerPlayerRecord& Record)
{
	if (!IsValid(Controller))
	{
		return;
	}
	if (Record.Role == TEXT("Survivor"))
	{
		APlayerCharacter* Survivor = Cast<APlayerCharacter>(Controller->GetPawn());
		if (!IsValid(Survivor))
		{
			Survivor = Record.SurvivorPawn.Get();
		}
		if (IsValid(Survivor))
		{
			Record.LastPawnTransform = Survivor->GetActorTransform();
			Record.RemainingDeathCount = Survivor->GetRemainingDeathCount();
		}
	}
	else
	{
		if (AMannequinAICharacter* Viewed = Controller->GetViewedMannequin(); IsValid(Viewed))
		{
			Record.ViewedMannequinSlot = Viewed->GetControlSlot();
		}
		Record.bWasManualMannequinControl = Cast<AMannequinAICharacter>(Controller->GetPawn()) != nullptr;
	}
}

void AMultiplayTestGameMode::ApplyForfeit(FMultiplayTestServerPlayerRecord& Record, const FString& Reason)
{
	if (Record.bForfeited || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return;
	}
	Record.bForfeited = true;
	Record.bDisconnected = false;
	RecordTimeline(EProjectMatchEvent::Forfeited, Record.DisplayName, Reason);
	UE_LOG(LogProjectProject01Multiplayer, Warning,
		TEXT("Player %s (%s) forfeited: %s."), *Record.UserId, *Record.Role, *Reason);
	if (Reason == TEXT("ReconnectTimeout") || Reason == TEXT("Deserted") || Reason == TEXT("VoluntaryExit"))
	{
		if (UProjectProject01GameInstance* GameInstance = GetGameInstance<UProjectProject01GameInstance>();
			IsValid(GameInstance))
		{
			GameInstance->NotifyAuthoritativePlayerForfeit(
				AuthoritativeMatchId, Record.UserId, Record.Role, true);
		}
	}

	if (Record.Role == TEXT("Mannequin"))
	{
		bMatchEndedByForfeit = true;
		bSurvivorVictoryByMannequinForfeit = true;
		FinishAuthoritativeMatch(TEXT("MannequinForfeit"));
		return;
	}

	Record.SurvivorState = EMultiplayTestSurvivorState::Eliminated;
	if (APlayerCharacter* Survivor = Record.SurvivorPawn.Get(); IsValid(Survivor))
	{
		if (UCharacterMovementComponent* Movement = Survivor->GetCharacterMovement(); IsValid(Movement))
		{
			Movement->StopMovementImmediately();
			Movement->DisableMovement();
		}
		Survivor->SetActorEnableCollision(false);
		Survivor->SetActorHiddenInGame(true);
	}
	CheckForMatchCompletion();
}

void AMultiplayTestGameMode::ProcessReconnectTimeouts()
{
	if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress || !IsValid(GetWorld()))
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	for (TPair<FString, FMultiplayTestServerPlayerRecord>& Pair : DisconnectedMatchRecords)
	{
		if (!Pair.Value.bForfeited && Pair.Value.ReconnectDeadlineWorldSeconds > 0.0 &&
			Now >= Pair.Value.ReconnectDeadlineWorldSeconds)
		{
			// Already caught (or escaped) when they left: not a desertion. The result stays as it was (a loss for a
			// caught survivor) and only their room seat is released.
			if (Pair.Value.Role == TEXT("Survivor") && (Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Eliminated ||
				Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Escaped))
			{
				Pair.Value.ReconnectDeadlineWorldSeconds = 0.0;
				Pair.Value.bDisconnected = false; // Gone for good, like a forfeited record (no longer waited for).
				if (UProjectProject01GameInstance* GameInstance = GetGameInstance<UProjectProject01GameInstance>(); IsValid(GameInstance))
				{
					GameInstance->NotifyAuthoritativePlayerForfeit(AuthoritativeMatchId, Pair.Value.UserId, Pair.Value.Role, false);
				}
				continue;
			}
			ApplyForfeit(Pair.Value, TEXT("ReconnectTimeout"));
			if (MatchBots)
			{
				MatchBots->KeepStandIn(Pair.Key);
			}
			if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
			{
				break;
			}
		}
	}
}

double AMultiplayTestGameMode::GetTimelineElapsedSeconds() const
{
	if (!TimelineLog || !GetWorld()) return 0.0;
	if (bTimelineTravelPrepared) return TimelineLog->PreviousLevelsSeconds;
	const double Now = bFinishCommitted && MatchEndWorldSeconds > 0.0 ? MatchEndWorldSeconds : GetWorld()->GetTimeSeconds();
	return TimelineLog->PreviousLevelsSeconds + FMath::Max(0.0, Now - TimelineLevelStartWorldSeconds);
}

void AMultiplayTestGameMode::RecordTimeline(EProjectMatchEvent Kind, const FString& PlayerName, const FString& Detail)
{
	if (!HasAuthority() || !TimelineLog || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress ||
		(bFinishCommitted && Kind != EProjectMatchEvent::Ended)) return;
	TimelineLog->Add(GetTimelineElapsedSeconds(), Kind, PlayerName, Detail);
}

void AMultiplayTestGameMode::BeginMatchTimeline()
{
	UProjectProject01GameInstance* Instance = GetGameInstance<UProjectProject01GameInstance>();
	const bool bContinue = Instance && Instance->ServerMatchTimeline &&
		Instance->ServerMatchTimeline->MatchId == AuthoritativeMatchId && Instance->ServerMatchTimeline->bAwaitingNextLevel;
	TimelineLog = bContinue ? Instance->ServerMatchTimeline : MakeShared<FProjectMatchTimelineLog>();
	TimelineLog->MatchId = AuthoritativeMatchId;
	TimelineLog->bAwaitingNextLevel = false;
	TimelineLevelStartWorldSeconds = GetWorld()->GetTimeSeconds();
	bTimelineTravelPrepared = false;
	if (Instance) Instance->ServerMatchTimeline = TimelineLog;
	RecordTimeline(bContinue ? EProjectMatchEvent::LevelStarted : EProjectMatchEvent::Started,
		{}, UGameplayStatics::GetCurrentLevelName(GetWorld(), true));
}

void AMultiplayTestGameMode::NotifySurvivorDeathCountLost(APlayerCharacter* Survivor)
{
	if (!HasAuthority() || !IsValid(Survivor) || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return;
	if (AffixRuntime) AffixRuntime->OnSurvivorHit(Survivor, false); // Item roguelike S08 bell, S14 partner.
	UE_LOG(LogTemp, Display, TEXT("[Lives] lost World=%s Left=%d At=%.0f"), *GetNameSafe(GetWorld()), Survivor->GetRemainingDeathCount(), GetElapsedMatchSeconds());
	if (FMultiplayTestServerPlayerRecord* Record = FindSurvivorRecord(Survivor);
		Record && Record->SurvivorState == EMultiplayTestSurvivorState::Active &&
		Record->RemainingDeathCount != Survivor->GetRemainingDeathCount())
	{
		Record->RemainingDeathCount = Survivor->GetRemainingDeathCount();
		RecordTimeline(EProjectMatchEvent::DeathCountLost, Record->DisplayName, FString::FromInt(Record->RemainingDeathCount));
	}
}

void AMultiplayTestGameMode::TryStartAuthoritativeMatch()
{
	if(!LoadingGate.Epoch.IsEmpty() && AuthoritativeMatchPhase==EMultiplayTestMatchPhase::RoleAssignment)return;
	if (!HasAuthority() || AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress ||
		AuthoritativeMatchPhase == EMultiplayTestMatchPhase::Ending ||
		AuthoritativeMatchPhase == EMultiplayTestMatchPhase::Results ||
		MatchPlayerRecords.Num() < ExpectedMatchPlayers)
	{
		return;
	}

	int32 MannequinCount = 0;
	int32 SurvivorCount = 0;
	FString ValidatedMatchId;
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		const FMultiplayTestServerPlayerRecord& Record = Pair.Value;
		MannequinCount += Record.Role == TEXT("Mannequin") ? 1 : 0;
		SurvivorCount += Record.Role == TEXT("Survivor") ? 1 : 0;
		if (!Record.MatchId.IsEmpty())
		{
			if (ValidatedMatchId.IsEmpty())
			{
				ValidatedMatchId = Record.MatchId;
			}
			else if (ValidatedMatchId != Record.MatchId)
			{
				UE_LOG(LogProjectProject01Multiplayer, Error,
					TEXT("Cannot start: authenticated players have different MatchId values."));
				return;
			}
		}
	}

	if (MannequinCount != 1 || SurvivorCount != ExpectedMatchPlayers - 1)
	{
		return;
	}

	AuthoritativeMatchId = ValidatedMatchId.IsEmpty()
		? FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower)
		: ValidatedMatchId;
	MatchStartWorldSeconds = GetWorld()->GetTimeSeconds();
    PreviousMatchSeconds=MatchCarryover?MatchCarryover->ElapsedSeconds+FMath::Max(0.,FPlatformTime::Seconds()-MatchCarryover->PreparedRealSeconds):0;
	MatchEndWorldSeconds = 0.0;
	bFinishCommitted = false;
	bMatchEndedByForfeit = false;
	bSurvivorVictoryByMannequinForfeit = false;
	bGlobalMannequinCatchDamageEnabled = true;
	for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
		if (IsValid(*It)) It->SetCatchDamageEnabled(true);
	DisconnectedMatchRecords.Reset();
    if(MatchCarryover)
    {
        DisconnectedMatchRecords=MatchCarryover->Disconnected;
        for(auto& Pair:DisconnectedMatchRecords)
        {
            Pair.Value.SurvivorPawn.Reset();
            if(Pair.Value.bDisconnected)Pair.Value.ReconnectDeadlineWorldSeconds=MatchStartWorldSeconds+FMath::Max(0.,Pair.Value.ReconnectDeadlineWorldSeconds-MatchCarryover->PreparedWorldSeconds-(FPlatformTime::Seconds()-MatchCarryover->PreparedRealSeconds));
        }
    }
	CompletedResultsByUserId.Reset();
	ResultVerificationStatus.Reset();
	const bool WaitForLoading=!LoadingGate.Epoch.IsEmpty() && !LoadingGate.Released;
	SetAuthoritativeMatchPhase(WaitForLoading?EMultiplayTestMatchPhase::RoleAssignment:EMultiplayTestMatchPhase::InProgress);
	if(!WaitForLoading)BeginMatchTimeline();
	else for(TActorIterator<ACharacter> It(GetWorld());It;++It)if(auto* Move=It->GetCharacterMovement())
	{if(!LoadingMovementModes.Contains(*It))LoadingMovementModes.Add(*It,TPair<uint8,uint8>(uint8(Move->MovementMode),Move->CustomMovementMode));Move->DisableMovement();}
	FinalizeLevelTransitionArrivals();
	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Authoritative match %s started with %d player(s)."),
		*AuthoritativeMatchId, MatchPlayerRecords.Num());
}

void AMultiplayTestGameMode::FinalizeLevelTransitionArrivals()
{
	// The old world also ticks during the fade/ack barrier. Its already-existing
	// mannequin is NOT a destination spawn; consuming carryover here restarts its
	// fade every retry and prevents the owner's acknowledgement from ever winning.
	if (bLevelTransitionDeparting) return;
	for (TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair :
		MatchPlayerRecords)
	{
		AMultiplayTestPlayerController* Controller = Pair.Key.Get();
		if (!IsValid(Controller) || !Controller->IsLevelTransitionCarryover())
		{
			continue;
		}

		const bool bCanPlay = Pair.Value.Role == TEXT("Mannequin") ||
			Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active;
		AActor* InitialViewTarget = nullptr;
		if (Pair.Value.Role == TEXT("Mannequin"))
		{
			InitialViewTarget = Controller->GetViewedMannequin();
		}
		else if (bCanPlay)
		{
			InitialViewTarget = Controller->GetPawn();
		}
		else
		{
			InitialViewTarget = FindLivingSurvivorSpectatorTarget(Controller, 1);
		}
		if (!IsValid(InitialViewTarget) || InitialViewTarget->GetWorld()!=GetWorld() || InitialViewTarget->IsHidden()) continue;
		if (const auto* Survivor=Cast<APlayerCharacter>(InitialViewTarget); Survivor && Survivor->IsGameOver()) continue;
		Controller->CompleteLevelTransitionCarryover(InitialViewTarget, bCanPlay);
	}
}

void AMultiplayTestGameMode::RefreshSurvivorSpectatorTargets()
{
	for (const auto& Pair : MatchPlayerRecords)
	{
		auto* Controller=Pair.Key.Get();
		if (!IsValid(Controller) || IsInfectedController(Controller) || Controller->IsLevelTransitionCarryover() || Pair.Value.Role!=TEXT("Survivor") ||
			!Controller->SurvivorSpectatorView.bEnabled || Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active) continue;
		auto* Current=Controller->SurvivorSpectatorView.Target.Get();
		const auto* Record=IsValid(Current) ? FindSurvivorRecord(Current) : nullptr;
		// A dead spectator shares the observed survivor's fatal camera sequence before retargeting/results.
		if(IsValid(Current) && Current->GetWorld()==GetWorld() && !Current->IsHidden() && Current->IsDeathPresentationPending())continue;
		if (IsValid(Current) && Current->GetWorld()==GetWorld() && !Current->IsGameOver() && !Current->IsHidden() &&
			Record && Record->SurvivorState==EMultiplayTestSurvivorState::Active && !Record->bForfeited && !Record->bDisconnected) continue;
		auto* Target=FindLivingSurvivorSpectatorTarget(Controller,1);
		// Last survivor: keep the fatal presentation/black overlay alive until results own
		// the viewport. A null retarget here tears it down one replication frame too soon.
		if (!IsValid(Target) && IsValid(Current) && Current->IsGameOver()) continue;
		if (Current!=Target) Controller->EnterSurvivorSpectator(Target,false);
	}
}

void AMultiplayTestGameMode::SetAuthoritativeMatchPhase(const EMultiplayTestMatchPhase NewPhase)
{
	AuthoritativeMatchPhase = NewPhase;
	for (TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
		{
			Controller->SetServerMatchState(NewPhase, Pair.Value.SurvivorState);
			if (NewPhase == EMultiplayTestMatchPhase::InProgress && Pair.Value.SurvivorPawn.IsValid())
				PlaygroundFloorStarts.Add(Controller, Pair.Value.SurvivorPawn->GetActorTransform());
		}
	}
	// Infected players carried to this floor get their body once the floor goes live.
	if (NewPhase == EMultiplayTestMatchPhase::InProgress) SpawnInfectedForCarriedRecords();
	if (NewPhase == EMultiplayTestMatchPhase::InProgress) ApplyMannequinHandicap();
}

float AMultiplayTestGameMode::PlaygroundHandicapScale(const AController* Controller,int32 FProjectPlaygroundHandicap::* Field)const
{
    const auto* PC=Cast<AMultiplayTestPlayerController>(Controller);
    const FMultiplayTestServerPlayerRecord* Record=PC?MatchPlayerRecords.Find(PC):nullptr;
    // Personal + team handicap (Docs/CustomGamePlayground.md 18).
    const FProjectPlaygroundHandicap H=CustomMatchRules.EffectiveHandicap(Record?Record->UserId:FString());
    return 1.f+float(H.*Field)/100.f;
}

void AMultiplayTestGameMode::ApplySurvivorHandicap(AMultiplayTestPlayerController* Controller,FMultiplayTestServerPlayerRecord& Record)
{
    // Docs/CustomGamePlayground.md 12.1. Survivor fields only when this player plays a survivor.
    APlayerCharacter* Survivor=Record.SurvivorPawn.Get();
    const FProjectPlaygroundHandicap Combined=CustomMatchRules.EffectiveHandicap(Record.UserId); // Personal + team (18).
    const FProjectPlaygroundHandicap* H=&Combined;
    if(!HasAuthority()||H->IsNeutral()||Record.Role!=TEXT("Survivor")||!IsValid(Survivor))return;
    Survivor->SetPlaygroundHandicap(1.f+H->SpeedPct/100.f,1.f+H->StaminaPct/100.f);
    // The death count is the match's, carried between floors: adjust it once, on the floor the match started.
    if(H->DeathCount!=0&&!(Controller&&Controller->IsLevelTransitionCarryover())&&Record.SurvivorState==EMultiplayTestSurvivorState::Active)
    {
        const int32 Lives=FMath::Clamp(Survivor->GetRemainingDeathCount()+H->DeathCount,1,20);
        Survivor->SetRemainingDeathCountForGameMode(Lives);Record.RemainingDeathCount=Lives;
    }
}

float AMultiplayTestGameMode::PlaygroundHandicapBodyScale()const
{
    for(const auto& Pair:MatchPlayerRecords)
        if(Pair.Value.Role==TEXT("Mannequin"))return 1.f+CustomMatchRules.EffectiveHandicap(Pair.Value.UserId).BodySpeedPct/100.f;
    return 1.f+CustomMatchRules.EffectiveHandicap(FString()).BodySpeedPct/100.f; // A bot mannequin: the team handicap only.
}

void AMultiplayTestGameMode::ApplyMannequinHandicap()
{
    if(!HasAuthority()||!IsValid(GetWorld()))return;
    const float Scale=PlaygroundHandicapBodyScale();
    if(FMath::IsNearlyEqual(Scale,1.f))return;
    for(TActorIterator<AMannequinAICharacter> It(GetWorld());It;++It)
    {
        bool bInfectedBody=false;for(const auto& Pair:InfectedBodies)bInfectedBody|=Pair.Value.Get()==*It;
        if(IsValid(*It)&&!It->IsActorBeingDestroyed()&&!bInfectedBody)It->SetPlaygroundSpeedScale(Scale); // Infected bodies are played by survivors.
    }
}

float AMultiplayTestGameMode::PlaygroundVisionRange()const
{
    // Docs/CustomGamePlayground.md 12.1. 0 = no limit. Darkness 1/2/3 = 30/20/12 m; sound-only bodies = its metres.
    if(!CustomMatchRules.bEnabled)return 0.f;
    static constexpr float DarknessRange[]={0.f,3000.f,2000.f,1200.f};
    float Range=DarknessRange[FMath::Clamp(CustomMatchRules.Darkness,0,3)];
    if(CustomMatchRules.SoundOnlyMeters>0){const float Sound=CustomMatchRules.SoundOnlyMeters*100.f;Range=Range>0.f?FMath::Min(Range,Sound):Sound;}
    return Range;
}

float AMultiplayTestGameMode::PlaygroundDarknessRange()const
{
    // Darkness only (sound-only bodies are a survivor-side rule): what the mannequin side sees of survivors.
    if(!CustomMatchRules.bEnabled)return 0.f;
    static constexpr float DarknessRange[]={0.f,3000.f,2000.f,1200.f};
    return DarknessRange[FMath::Clamp(CustomMatchRules.Darkness,0,3)];
}

bool AMultiplayTestGameMode::ApplyPlaygroundGazeLimit(AMannequinAICharacter* Body,const bool bObserved)
{
    // Docs/CustomGamePlayground.md 12.1: a body watched without a break for longer than the limit stops obeying the
    // gaze and moves until nobody watches it; looking away (or at another body) starts that body's count again.
    const int32 Limit=CustomMatchRules.bEnabled?CustomMatchRules.GazeLimitSeconds:0;
    if(Limit<=0||!IsValid(Body)||!IsValid(GetWorld()))return bObserved;
    if(!bObserved){PlaygroundGazeSince.Remove(Body);return false;}
    const double Now=GetWorld()->GetTimeSeconds();
    const double Since=PlaygroundGazeSince.FindOrAdd(Body,Now);
    return Now-Since<double(Limit);
}

bool AMultiplayTestGameMode::IsInfectedController(const AMultiplayTestPlayerController* Controller)const
{
    if(!HasPlaygroundInfection()||!IsValid(Controller))return false;
    for(const auto& Pair:MatchPlayerRecords)
        if(Pair.Key.Get()==Controller&&Pair.Value.bInfected)
        {
            const TWeakObjectPtr<AMannequinAICharacter>* Body=InfectedBodies.Find(InfectedKey(Pair.Value));
            return Body&&Body->IsValid()&&Controller->GetPawn()==Body->Get();
        }
    return false;
}

AMannequinAICharacter* AMultiplayTestGameMode::SpawnInfectedBody(AMultiplayTestPlayerController* Controller,const FTransform& At)
{
    // Docs/CustomGamePlayground.md 4.2: one body of the store's mannequin kind, outside the number-key slots, played
    // directly by the infected player. It follows every mannequin rule (it freezes while watched) and can catch.
    UWorld* World=GetWorld();FMultiplayTestServerPlayerRecord* Record=Controller?MatchPlayerRecords.Find(Controller):nullptr;
    if(!HasAuthority()||!IsValid(World)||!Record||!Record->bInfected||Record->bForfeited||Record->bDisconnected||
        AuthoritativeMatchPhase!=EMultiplayTestMatchPhase::InProgress||!HasPlaygroundInfection())return nullptr;
    if(const auto* Existing=InfectedBodies.Find(InfectedKey(*Record));Existing&&Existing->IsValid()&&Controller->GetPawn()==Existing->Get())return Existing->Get();
    TSubclassOf<AMannequinAICharacter> Kind=AMannequinAICharacter::StaticClass();
    for(TActorIterator<AMannequinAICharacter> It(World);It;++It)if(IsValid(*It)&&!It->IsActorBeingDestroyed()){Kind=It->GetClass();break;}
    FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
    AMannequinAICharacter* Body=World->SpawnActor<AMannequinAICharacter>(Kind,At.GetLocation(),FRotator(0,At.Rotator().Yaw,0),Spawn);
    if(!IsValid(Body))return nullptr;
    // The default AI that came with the body steps aside; it comes back if the player leaves.
    if(AController* AI=Body->GetController();IsValid(AI)&&!AI->IsA<APlayerController>()){AI->UnPossess();AI->Destroy();}
    Controller->Possess(Body);
    if(Controller->GetPawn()!=Body){QueueDefaultAIControllerRestore(Body);return nullptr;}
    Body->SetManualControlEnabled(true);
    InfectedBodies.Add(InfectedKey(*Record),Body);
    Controller->EnterInfectedBody(Body);
    const FString Name=Record->DisplayName;
    for(const auto& Pair:MatchPlayerRecords)if(auto* Other=Pair.Key.Get();Other&&!Other->IsServerControlledBot())
        Other->ClientShowAffixNotice(Other==Controller?FString(TEXT("감염되었습니다. 이제 마네킹 편입니다. 보이면 멈추고, 왼쪽 클릭으로 잡습니다.")):FString::Printf(TEXT("%s이(가) 감염되어 마네킹 편이 되었습니다."),*Name),Other==Controller?5.f:3.f);
    UE_LOG(LogProjectProject01Multiplayer,Log,TEXT("Custom game infection: %s now plays mannequin body %s."),*Name,*GetNameSafe(Body));
    return Body;
}

bool AMultiplayTestGameMode::FindInfectedSpawn(FTransform& Out)const
{
    float BestDistance=-1.f;
    for(AProjectProject01RoleSpawnPoint* Point:GetRoleSpawnPoints(EProjectProject01SpawnRole::Mannequin))
    {
        if(!IsValid(Point))continue;
        float Nearest=TNumericLimits<float>::Max();
        for(const auto& Pair:MatchPlayerRecords)
            if(Pair.Value.Role==TEXT("Survivor")&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&Pair.Value.SurvivorPawn.IsValid())
                Nearest=FMath::Min(Nearest,float(FVector::Dist(Point->GetActorLocation(),Pair.Value.SurvivorPawn->GetActorLocation())));
        if(Nearest>BestDistance){BestDistance=Nearest;Out=Point->GetActorTransform();}
    }
    return BestDistance>=0.f;
}

void AMultiplayTestGameMode::SpawnInfectedForCarriedRecords()
{
    // A new floor (or the first floor after a reconnect): every infected player gets a body here too.
    if(!HasPlaygroundInfection())return;
    for(auto& Pair:MatchPlayerRecords)
        if(auto* Controller=Pair.Key.Get();Controller&&Pair.Value.bInfected&&!Pair.Value.bForfeited&&!Pair.Value.bDisconnected)
        {
            const auto* Body=InfectedBodies.Find(InfectedKey(Pair.Value));
            if(Body&&Body->IsValid()&&Controller->GetPawn()==Body->Get())continue;
            if(Body&&Body->IsValid()){Controller->Possess(Body->Get());if(Controller->GetPawn()==Body->Get()){Body->Get()->SetManualControlEnabled(true);Controller->EnterInfectedBody(Body->Get());}continue;}
            FTransform At;if(FindInfectedSpawn(At))SpawnInfectedBody(Controller,At);
        }
}

bool AMultiplayTestGameMode::IsGhost(const FMultiplayTestServerPlayerRecord& Record)const
{
    return HasPlaygroundGhosts()&&Record.Role==TEXT("Survivor")&&!Record.bServerBot&&!Record.bForfeited&&!Record.bDisconnected&&
        Record.SurvivorState==EMultiplayTestSurvivorState::Eliminated&&AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress;
}

bool AMultiplayTestGameMode::TryOpenGhostWhisper(AMultiplayTestPlayerController* Ghost)
{
    const FMultiplayTestServerPlayerRecord* Record=Ghost?MatchPlayerRecords.Find(Ghost):nullptr;
    if(!HasAuthority()||!Record||!IsGhost(*Record)||!IsValid(GetWorld()))return false;
    const double Now=GetWorld()->GetTimeSeconds();
    if(const double* Ready=GhostWhisperReadyAt.Find(Ghost);Ready&&Now<*Ready)
    {
        if(!Ghost->IsGhostWhisperOpen())Ghost->ClientShowAffixNotice(FString::Printf(TEXT("속삭임은 %d초 뒤에 다시 할 수 있습니다."),FMath::CeilToInt32(*Ready-Now)),2.f);
        return false;
    }
    GhostWhisperUntil.Add(Ghost,Now+GhostWhisperSeconds);GhostWhisperReadyAt.Add(Ghost,Now+GhostWhisperSeconds+GhostWhisperCooldown);
    Ghost->SetGhostWhisperOpen(true);UpdateVoiceAudibility();
    return true;
}

void AMultiplayTestGameMode::TickGhostWhispers()
{
    if(GhostWhisperUntil.IsEmpty()||!IsValid(GetWorld()))return;
    const double Now=GetWorld()->GetTimeSeconds();bool bChanged=false;
    for(auto It=GhostWhisperUntil.CreateIterator();It;++It)
    {
        auto* Ghost=It.Key().Get();const FMultiplayTestServerPlayerRecord* Record=Ghost?MatchPlayerRecords.Find(Ghost):nullptr;
        if(!Ghost||!Record||!IsGhost(*Record)||Now>=It.Value()){if(Ghost)Ghost->SetGhostWhisperOpen(false);It.RemoveCurrent();bChanged=true;}
    }
    if(bChanged)UpdateVoiceAudibility();
}

void AMultiplayTestGameMode::ShowPlaygroundReveal(const FVector& At)const
{
    // The mannequin side only: a red light where the survivor stayed (client lights last at most 3 s, so a 5 s reveal
    // is two lights). Steady fade, no blinking.
    for(const auto& Pair:MatchPlayerRecords)
        if(auto* Controller=Pair.Key.Get();Controller&&Pair.Value.Role==TEXT("Mannequin"))
        {
            // A mannequin bot sees the same outline and decides whether to go (user, 2026-11-27: bots read what players see).
            if(Controller->IsServerControlledBot()){if(MatchBots&&FMath::FRand()<ProjectBots::RescueAlarmChance(ProjectBots::Difficulty::For(MatchBots->LevelOf(Pair.Value.UserId))))MatchBots->GiveRogueInfo(Controller,At);continue;}
            Controller->ClientAffixPulse(At+FVector(0,0,120),FColor(220,40,40),3.f,320.f);
        }
}

void AMultiplayTestGameMode::TickPlaygroundHideReveal(float DeltaSeconds)
{
    // Docs/CustomGamePlayground.md 4.4. Ticks only while the match runs; the card pick and loading gate return earlier.
    const int32 Limit=CustomMatchRules.bEnabled?CustomMatchRules.HideRevealSeconds:0;
    if(Limit<=0||DeltaSeconds<=0.f)return;
    if(IsPlaygroundHidePhase()){PlaygroundHides.Reset();return;} // Nobody is given away while hiding.
    for(int32 I=PlaygroundRevealEchoes.Num()-1;I>=0;--I)
        if((PlaygroundRevealEchoes[I].In-=DeltaSeconds)<=0.f){ShowPlaygroundReveal(PlaygroundRevealEchoes[I].At);PlaygroundRevealEchoes.RemoveAtSwap(I);}
    for(auto& Pair:MatchPlayerRecords)
    {
        APlayerCharacter* Survivor=Pair.Value.SurvivorPawn.Get();
        if(Pair.Value.Role!=TEXT("Survivor")||!IsValid(Survivor))continue;
        FPlaygroundHideTracker& Hide=PlaygroundHides.FindOrAdd(Survivor);
        // Not counted while waiting at the exit, out of play, or moving back after an infinite-lives catch.
        if(Pair.Value.SurvivorState!=EMultiplayTestSurvivorState::Active||Survivor->IsGameOver()||Survivor->IsPlaygroundRespawnPending()){Hide.Reset();continue;}
        AMultiplayTestPlayerController* Controller=Pair.Key.Get();
        const bool bTell=Controller&&!Controller->IsServerControlledBot();
        switch(Hide.Step(Survivor->GetActorLocation(),DeltaSeconds,Limit))
        {
        case FPlaygroundHideTracker::EStep::Warn:
            if(bTell)Controller->ClientShowAffixNotice(TEXT("10초 뒤 위치가 마네킹에게 드러납니다. 움직이세요."),3.f);
            else if(Controller&&MatchBots)MatchBots->StepAwayFromHide(Controller); // A bot gets the same warning (Docs/CustomGamePlayground.md 4.4).
            break;
        case FPlaygroundHideTracker::EStep::Reveal:
        {
            const FVector At=Survivor->GetActorLocation();
            ShowPlaygroundReveal(At);PlaygroundRevealEchoes.Add({At,2.5f});
            if(bTell)Controller->ClientShowAffixNotice(TEXT("위치가 마네킹에게 드러났습니다."),2.f);
            for(const auto& Other:MatchPlayerRecords)
                if(auto* M=Other.Key.Get();M&&!M->IsServerControlledBot()&&Other.Value.Role==TEXT("Mannequin"))
                    M->ClientShowAffixNotice(FString::Printf(TEXT("오래 숨은 %s의 위치가 드러났습니다"),*Pair.Value.DisplayName),2.f);
            break;
        }
        default:break;
        }
    }
}

bool AMultiplayTestGameMode::IsPlaygroundHidePhase()const
{
    // The first minute of the match (it counts across floors, so only the floor the match starts on).
    return CustomMatchRules.bEnabled&&CustomMatchRules.bHideAndSeek&&AuthoritativeMatchPhase==EMultiplayTestMatchPhase::InProgress
        &&GetElapsedMatchSeconds()<double(ProjectPlaygroundRules::HideAndSeekSeconds);
}

AMannequinAICharacter* AMultiplayTestGameMode::SpawnWaveBody()
{
    // A new body joins the hunt: the store's mannequin kind, at the mannequin spawn point furthest from the living
    // survivors, in the next free number-key slot, patrolling under its usual AI (the same setup as the floor's bodies).
    UWorld* World=GetWorld();if(!HasAuthority()||!IsValid(World))return nullptr;
    TSubclassOf<AMannequinAICharacter> Kind=AMannequinAICharacter::StaticClass();TSet<int32> Used;
    for(TActorIterator<AMannequinAICharacter> It(World);It;++It)if(IsValid(*It)&&!It->IsActorBeingDestroyed()){Kind=It->GetClass();if(It->GetControlSlot()>=0)Used.Add(It->GetControlSlot());}
    int32 Slot=INDEX_NONE;for(int32 I=0;I<10;++I)if(!Used.Contains(I)){Slot=I;break;}
    if(Slot==INDEX_NONE)return nullptr;
    FTransform At;if(!FindInfectedSpawn(At))return nullptr; // Same rule: the spawn point furthest from the living survivors.
    FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
    AMannequinAICharacter* Body=World->SpawnActor<AMannequinAICharacter>(Kind,At,Spawn);
    if(!IsValid(Body))return nullptr;
    Body->SetControlSlotForGameMode(Slot);Body->SetReplicates(true);Body->SetReplicateMovement(true);Body->SetManualControlEnabled(false);
    Body->SetCatchDamageEnabled(bGlobalMannequinCatchDamageEnabled);Body->SetMultiplayCommand(EMultiplayMannequinCommand::Patrol);
    if(!IsValid(Body->GetController()))Body->SpawnDefaultController();
    if(const float Scale=PlaygroundHandicapBodyScale();!FMath::IsNearlyEqual(Scale,1.f))Body->SetPlaygroundSpeedScale(Scale);
    return Body;
}

void AMultiplayTestGameMode::TickPlaygroundHideAndSeekAndWaves()
{
    if(!CustomMatchRules.bEnabled)return;
    const double Elapsed=GetElapsedMatchSeconds();
    // Hide-and-seek: the mannequin side sees nothing for the first minute, then the hunt starts (once per match).
    if(CustomMatchRules.bHideAndSeek&&!bPlaygroundHuntStarted)
    {
        const bool bHiding=IsPlaygroundHidePhase();
        for(const auto& Pair:MatchPlayerRecords)
            if(auto* Controller=Pair.Key.Get();Controller&&Pair.Value.Role==TEXT("Mannequin"))Controller->SetPlaygroundBlind(bHiding);
        if(!bPlaygroundHideAnnounced&&bHiding)
        {
            bPlaygroundHideAnnounced=true;
            BroadcastMatchNotice(FString::Printf(TEXT("숨바꼭질: %d초 동안 숨으세요. 마네킹은 아무것도 보지 못하고 움직이지 않습니다"),ProjectPlaygroundRules::HideAndSeekSeconds),false,5.f);
        }
        if(!bHiding&&Elapsed>=double(ProjectPlaygroundRules::HideAndSeekSeconds))
        {
            bPlaygroundHuntStarted=true;
            BroadcastMatchNotice(TEXT("사냥이 시작되었습니다"),false,3.f);
        }
    }
    // Waves: one more body every two minutes up to eight; surviving twelve minutes wins (the time limit is 12 minutes).
    if(CustomMatchRules.bWaves)
    {
        const int32 Due=FMath::Min(ProjectPlaygroundRules::WaveMaxBodies,ProjectPlaygroundRules::WaveStartBodies+int32(Elapsed/double(ProjectPlaygroundRules::WaveEverySeconds)));
        int32 Bodies=0;for(TActorIterator<AMannequinAICharacter> It(GetWorld());It;++It)if(IsValid(*It)&&!It->IsActorBeingDestroyed()&&It->GetControlSlot()>=0)++Bodies;
        if(Bodies<Due&&SpawnWaveBody())
            BroadcastMatchNotice(FString::Printf(TEXT("웨이브 %d: 마네킹이 %d개가 되었습니다"),Due-ProjectPlaygroundRules::WaveStartBodies+1,Bodies+1),false,3.f);
    }
}

bool AMultiplayTestGameMode::FindPlaygroundFloorStart(const APlayerCharacter* Survivor,FTransform& Out)const
{
    AController* Controller=IsValid(Survivor)?Survivor->GetController():nullptr;
    if(const FTransform* Start=Controller?PlaygroundFloorStarts.Find(Controller):nullptr){Out=*Start;return true;}
    // Joined or reconnected after the floor started: the spawn point this survivor was given.
    if(const TWeakObjectPtr<AActor>* Spawn=Controller?AssignedSurvivorSpawnPoints.Find(Controller):nullptr;Spawn&&Spawn->IsValid()){Out=(*Spawn)->GetActorTransform();return true;}
    return false;
}

bool AMultiplayTestGameMode::IsInPlaygroundFire(const FVector& At)const
{
    for(const auto& Weak:PlaygroundFires)if(const AProjectPlaygroundFire* Fire=Weak.Get())if(Fire->Contains(At))return true;
    return false;
}

AProjectPlaygroundFire* AMultiplayTestGameMode::SpawnPlaygroundFire(const FVector& At)
{
    UWorld* World=GetWorld();if(!HasAuthority()||!IsValid(World)||PlaygroundFires.Num()>=FireMaxCells)return nullptr;
    FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AProjectPlaygroundFire* Fire=World->SpawnActor<AProjectPlaygroundFire>(AProjectPlaygroundFire::StaticClass(),At,FRotator::ZeroRotator,Spawn);
    if(IsValid(Fire))PlaygroundFires.Add(Fire);
    return Fire;
}

void AMultiplayTestGameMode::TickPlaygroundFire()
{
    // Docs/CustomGamePlayground.md 12.1. Two minutes in, fire starts at the two mannequin spawn points furthest from the
    // living survivors (no per-map placement needed); every 30 s each cell spreads 6 m to a walkable spot, 24 cells at
    // most. Survivors in fire burn stamina; empty in fire costs a death count every 5 s. Bodies in fire move at 60 %.
    UWorld* World=GetWorld();
    if(!HasPlaygroundFire()||!IsValid(World))return;
    const double Elapsed=GetElapsedMatchSeconds();
    PlaygroundFires.RemoveAll([](const TWeakObjectPtr<AProjectPlaygroundFire>& F){return !F.IsValid();});
    if(PlaygroundFires.IsEmpty()&&PlaygroundNextFireSpread<0.0&&Elapsed>=FireStartSeconds)
    {
        TArray<TPair<float,FVector>> Candidates;
        for(AProjectProject01RoleSpawnPoint* Point:GetRoleSpawnPoints(EProjectProject01SpawnRole::Mannequin))
        {
            if(!IsValid(Point))continue;
            float Nearest=TNumericLimits<float>::Max();
            for(const auto& Pair:MatchPlayerRecords)
                if(Pair.Value.Role==TEXT("Survivor")&&Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&Pair.Value.SurvivorPawn.IsValid())
                    Nearest=FMath::Min(Nearest,float(FVector::Dist(Point->GetActorLocation(),Pair.Value.SurvivorPawn->GetActorLocation())));
            Candidates.Add({Nearest,Point->GetActorLocation()});
        }
        if(Candidates.IsEmpty())for(TActorIterator<AMannequinAICharacter> It(World);It;++It)if(IsValid(*It))Candidates.Add({0.f,It->GetActorLocation()});
        Candidates.Sort([](const auto& A,const auto& B){return A.Key>B.Key;});
        for(int32 I=0;I<FMath::Min(2,Candidates.Num());++I)SpawnPlaygroundFire(Candidates[I].Value-FVector(0,0,90)); // Spawn points sit at capsule height.
        PlaygroundNextFireSpread=Elapsed+FireSpreadSeconds;
        BroadcastMatchNotice(TEXT("불이 났습니다. 불 속에서는 스태미나가 줄고, 바닥나면 데스카운트를 잃습니다"),false,5.f);
    }
    else if(PlaygroundNextFireSpread>=0.0&&Elapsed>=PlaygroundNextFireSpread&&PlaygroundFires.Num()<FireMaxCells)
    {
        PlaygroundNextFireSpread=Elapsed+FireSpreadSeconds;
        UNavigationSystemV1* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
        const TArray<TWeakObjectPtr<AProjectPlaygroundFire>> Current=PlaygroundFires;
        for(const auto& Weak:Current)
        {
            const AProjectPlaygroundFire* From=Weak.Get();if(!From||PlaygroundFires.Num()>=FireMaxCells)continue;
            const float Angle=FMath::FRandRange(0.f,2.f*PI);
            FVector Target=From->GetActorLocation()+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0)*600.f;
            FNavLocation OnFloor;
            if(Nav){if(!Nav->ProjectPointToNavigation(Target,OnFloor,FVector(200,200,300)))continue;Target=OnFloor.Location;}
            bool bTooClose=false;for(const auto& Other:PlaygroundFires)if(const auto* F=Other.Get())bTooClose|=FVector::DistSquared(F->GetActorLocation(),Target)<FMath::Square(400.f);
            if(!bTooClose)SpawnPlaygroundFire(Target);
        }
    }
    if(PlaygroundFires.IsEmpty())return;
    const double Now=World->GetTimeSeconds();
    for(const auto& Pair:MatchPlayerRecords)
    {
        APlayerCharacter* Survivor=Pair.Value.SurvivorPawn.Get();
        if(Pair.Value.Role!=TEXT("Survivor")||!IsValid(Survivor))continue;
        const bool bInFire=Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active&&!Survivor->IsGameOver()&&IsInPlaygroundFire(Survivor->GetActorLocation());
        if(bInFire&&!Survivor->IsInPlaygroundFire())
            if(auto* Controller=Pair.Key.Get();Controller&&!Controller->IsServerControlledBot())Controller->ClientShowAffixNotice(TEXT("불 속입니다. 스태미나가 줄고 있습니다."),2.f);
        Survivor->SetPlaygroundInFire(bInFire);
        double& Ready=PlaygroundFireDamageAt.FindOrAdd(Survivor,0.0);
        if(bInFire&&Survivor->GetCurrentStamina()<=0.f&&Now>=Ready){Ready=Now+FireDamageSeconds;Survivor->HandlePlaygroundFireDamage();}
    }
    for(TActorIterator<AMannequinAICharacter> It(World);It;++It)if(IsValid(*It))It->SetPlaygroundFireSlow(IsInPlaygroundFire(It->GetActorLocation()));
}

bool AMultiplayTestGameMode::HandlePlaygroundCatch(APlayerCharacter* Survivor,FTransform& OutRespawn)
{
    if(!HasAuthority()||!IsValid(Survivor)||!HasPlaygroundInfiniteLives()||AuthoritativeMatchPhase!=EMultiplayTestMatchPhase::InProgress)return false;
    if(AffixRuntime)AffixRuntime->OnSurvivorHit(Survivor,false); // Same as a lost life for items such as S08 and S14.
    FMultiplayTestServerPlayerRecord* Record=FindSurvivorRecord(Survivor);
    if(Record)++Record->PlaygroundCaught;
    // Custom game escort: every respawn this round wears the survivor down a little (16).
    if(Record&&HasPlaygroundEscort()){++EscortDowns.FindOrAdd(Record->UserId.IsEmpty()?Record->DisplayName:Record->UserId);ApplyPlaygroundEscortWear(Survivor,*Record);}
    for(auto& Pair:MatchPlayerRecords)if(Pair.Value.Role==TEXT("Mannequin"))++Pair.Value.PlaygroundCatches;
    RecordTimeline(EProjectMatchEvent::DeathCountLost,Record?Record->DisplayName:FString(),TEXT("∞"));
    return FindPlaygroundFloorStart(Survivor,OutRespawn);
}

FMultiplayTestServerPlayerRecord* AMultiplayTestGameMode::FindSurvivorRecord(APlayerCharacter* Survivor)
{
	for (TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		AMultiplayTestPlayerController* Controller = Pair.Key.Get();
		if (Pair.Value.Role == TEXT("Survivor") &&
			(Pair.Value.SurvivorPawn.Get() == Survivor ||
			 (IsValid(Controller) && Controller->GetPawn() == Survivor)))
		{
			Pair.Value.SurvivorPawn = Survivor;
			return &Pair.Value;
		}
	}
	return nullptr;
}

const FMultiplayTestServerPlayerRecord* AMultiplayTestGameMode::FindSurvivorRecord(
	const APlayerCharacter* Survivor) const
{
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		const AMultiplayTestPlayerController* Controller = Pair.Key.Get();
		if (Pair.Value.Role == TEXT("Survivor") &&
			(Pair.Value.SurvivorPawn.Get() == Survivor ||
			 (IsValid(Controller) && Controller->GetPawn() == Survivor)))
		{
			return &Pair.Value;
		}
	}
	return nullptr;
}

APlayerCharacter* AMultiplayTestGameMode::FindLivingSurvivorSpectatorTarget(
	const AMultiplayTestPlayerController* RequestingController,
	const int32 Direction) const
{
	TArray<APlayerCharacter*> LivingSurvivors;
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (Pair.Key.Get() == RequestingController || Pair.Value.Role != TEXT("Survivor") ||
			Pair.Value.SurvivorState != EMultiplayTestSurvivorState::Active || Pair.Value.bForfeited || Pair.Value.bDisconnected)
		{
			continue;
		}
		// A saved Pawn can still be valid while its old level is unloading. Observe current possession only.
		APlayerCharacter* Candidate = Pair.Key.IsValid() ? Cast<APlayerCharacter>(Pair.Key->GetPawn()) : nullptr;
		if (IsValid(Candidate) && Candidate->GetWorld()==GetWorld() && !Candidate->IsGameOver() && !Candidate->IsHidden())
		{
			LivingSurvivors.Add(Candidate);
		}
	}
	if (LivingSurvivors.IsEmpty())
	{
		return nullptr;
	}

	const AActor* CurrentTarget = IsValid(RequestingController) ? RequestingController->GetViewTarget() : nullptr;
	int32 CurrentIndex = LivingSurvivors.IndexOfByKey(CurrentTarget);
	if (CurrentIndex == INDEX_NONE)
	{
		return LivingSurvivors[0];
	}
	const int32 Step = Direction < 0 ? -1 : 1;
	return LivingSurvivors[(CurrentIndex + Step + LivingSurvivors.Num()) % LivingSurvivors.Num()];
}

void AMultiplayTestGameMode::EnterSurvivorSpectator(AMultiplayTestPlayerController* Controller)
{
	if (!HasAuthority() || !IsValid(Controller))
	{
		return;
	}
	Controller->EnterSurvivorSpectator(FindLivingSurvivorSpectatorTarget(Controller, 1));
}

void AMultiplayTestGameMode::CycleSurvivorSpectator(
	AMultiplayTestPlayerController* RequestingController,
	const int32 Direction)
{
	if (!HasAuthority() || !IsValid(RequestingController))
	{
		return;
	}
	const FMultiplayTestServerPlayerRecord* Record = MatchPlayerRecords.Find(RequestingController);
	if (Record == nullptr || Record->Role != TEXT("Survivor") ||
		(Record->SurvivorState != EMultiplayTestSurvivorState::Eliminated &&
		 Record->SurvivorState != EMultiplayTestSurvivorState::Escaped &&
		 Record->SurvivorState != EMultiplayTestSurvivorState::TransitionWaiting))
	{
		return;
	}
	RequestingController->EnterSurvivorSpectator(
		FindLivingSurvivorSpectatorTarget(RequestingController, Direction));
}

bool AMultiplayTestGameMode::TryBroadcastSurvivorPing(
	AMultiplayTestPlayerController* RequestingController,
	const EProjectProject01PingType Type,
	const FVector& Location)
{
	if (!HasAuthority() || !IsValid(RequestingController) || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return false;
	}
	const FMultiplayTestServerPlayerRecord* SenderRecord = MatchPlayerRecords.Find(RequestingController);
	// Custom game escort: the escapee listens to living survivors' pings (the ping is still shown as usual).
	if (SenderRecord && SenderRecord->Role == TEXT("Survivor") && SenderRecord->SurvivorState == EMultiplayTestSurvivorState::Active)
		HearPlaygroundEscortPing(Type, Location, RequestingController);
	// Custom game ghost (Docs/CustomGamePlayground.md 4.3): one ping per 20 s, near a living survivor, to the living only.
	// The mannequin side never sees it, even with C07 or M11.
	if (SenderRecord != nullptr && IsGhost(*SenderRecord) && IsValid(GetWorld()))
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (const double* Ready = GhostPingReadyAt.Find(RequestingController); Ready && Now < *Ready)
		{
			RequestingController->ClientShowAffixNotice(FString::Printf(TEXT("핑은 %d초 뒤에 다시 할 수 있습니다."), FMath::CeilToInt32(*Ready - Now)), 2.f);
			return false;
		}
		bool bNearLiving = false;
		for (const auto& Pair : MatchPlayerRecords)
			bNearLiving |= Pair.Value.Role == TEXT("Survivor") && Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active && Pair.Value.SurvivorPawn.IsValid() &&
				FVector::DistSquared(Pair.Value.SurvivorPawn->GetActorLocation(), Location) <= FMath::Square(3100.0f);
		if (!bNearLiving) return false;
		GhostPingReadyAt.Add(RequestingController, Now + GhostPingCooldown);
		const FString GhostName = FString::Printf(TEXT("유령 %s"), IsValid(RequestingController->PlayerState) ? *RequestingController->PlayerState->GetPlayerName() : TEXT("생존자"));
		for (const auto& Pair : MatchPlayerRecords)
			if (AMultiplayTestPlayerController* Target = Pair.Key.Get(); IsValid(Target) && Pair.Value.Role == TEXT("Survivor") && Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active)
				Target->ClientReceiveTeamPing(Type, Location, GhostName);
		if (MatchBots) MatchBots->HearPing(RequestingController, static_cast<uint8>(Type), Location);
		return true;
	}
	if (SenderRecord == nullptr || !SenderRecord->Role.Equals(TEXT("Survivor"), ESearchCase::IgnoreCase) ||
		SenderRecord->SurvivorState != EMultiplayTestSurvivorState::Active || !IsValid(RequestingController->GetPawn()) ||
		FVector::DistSquared(RequestingController->GetPawn()->GetActorLocation(), Location) > FMath::Square(3100.0f))
	{
		return false;
	}
	const FString SenderName = IsValid(RequestingController->PlayerState)
		? RequestingController->PlayerState->GetPlayerName() : TEXT("생존자");
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		AMultiplayTestPlayerController* Target = Pair.Key.Get();
		if (IsValid(Target) && Pair.Value.Role.Equals(TEXT("Survivor"), ESearchCase::IgnoreCase) &&
			Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active)
		{
			Target->ClientReceiveTeamPing(Type, Location, SenderName);
		}
		// C07 (or the item roguelike M11): the mannequin player sees the marker too (the place, never the sender).
		else if (IsValid(Target) && (MatchAffixes.Has(TEXT("C07")) || (AffixRuntime && AffixRuntime->MannequinSeesPings())) &&
			Pair.Value.Role.Equals(TEXT("Mannequin"), ESearchCase::IgnoreCase) && !Target->IsServerControlledBot())
			Target->ClientReceiveTeamPing(Type, Location, FString());
	}
	// Server-owned bot teammates have no client to show the marker; they hear the ping here.
	if (MatchBots) MatchBots->HearPing(RequestingController, static_cast<uint8>(Type), Location);
	if (AffixRuntime) AffixRuntime->OnSurvivorPingFrom(RequestingController, Location); // S12 chalk marks.
	return true;
}

void AMultiplayTestGameMode::NotifyExistingMannequinCatch(APlayerCharacter* Survivor, const bool bCaughtByMannequin)
{
	if (!HasAuthority() || !IsValid(Survivor) || !Survivor->IsGameOver())
	{
		return;
	}
	if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("Ignored survivor elimination because the authoritative match is not in progress. Phase=%d RegisteredPlayers=%d ExpectedPlayers=%d."),
			static_cast<int32>(AuthoritativeMatchPhase), MatchPlayerRecords.Num(), ExpectedMatchPlayers);
#if WITH_EDITOR
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 8.0f, FColor::Red,
				FString::Printf(TEXT("경기 종료 판정 대기: PIE 참가자 %d/%d (클라이언트 3명 필요)"),
					MatchPlayerRecords.Num(), ExpectedMatchPlayers));
		}
#endif
		return;
	}

	FMultiplayTestServerPlayerRecord* SurvivorRecord = FindSurvivorRecord(Survivor);
	if (SurvivorRecord == nullptr || SurvivorRecord->SurvivorState != EMultiplayTestSurvivorState::Active)
	{
		return;
	}

	SurvivorRecord->SurvivorState = EMultiplayTestSurvivorState::Eliminated;
	RecordTimeline(EProjectMatchEvent::Eliminated, SurvivorRecord->DisplayName);
	if (AffixRuntime && bCaughtByMannequin) AffixRuntime->OnSurvivorHit(Survivor, true);
	const double CaptureSeconds = GetElapsedMatchSeconds();
	if (UCharacterMovementComponent* Movement = Survivor->GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	Survivor->SetActorEnableCollision(false);
	for (TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (Pair.Value.Role == TEXT("Mannequin") && bCaughtByMannequin)
		{
			++Pair.Value.CaptureCount;
			if(auto* Controller=Pair.Key.Get())if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())
				Instance->ReportMainQuestEvent(Controller->GetAuthenticatedMatchId(),Pair.Value.UserId,TEXT("Capture"),Pair.Value.CaptureCount,
					TEXT("/Game/MyProject/Level/") + UGameplayStatics::GetCurrentLevelName(this, true));
			if (Pair.Value.FirstCaptureSeconds <= 0.0)
			{
				Pair.Value.FirstCaptureSeconds = CaptureSeconds;
			}
		}
		if (Pair.Value.SurvivorPawn.Get() == Survivor)
		{
			if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
			{
				Controller->SetServerMatchState(AuthoritativeMatchPhase, SurvivorRecord->SurvivorState);
				if (IsGhost(Pair.Value))
					Controller->ClientShowAffixNotice(TEXT("유령이 되었습니다. 핑은 20초마다, 말하기 키는 살아 있는 동료에게 5초 동안 속삭입니다."), 5.f);
			}
		}
	}
	// Custom game infection: the caught survivor joins the mannequin side once the usual fall presentation has played.
	// The record stays Eliminated, so wins (everyone out = mannequin side), voice and results keep their paths.
	if (HasPlaygroundInfection() && bCaughtByMannequin && !SurvivorRecord->bServerBot)
	{
		SurvivorRecord->bInfected = true;
		const FTransform CaughtAt = Survivor->GetActorTransform();
		for (const auto& Pair : MatchPlayerRecords)
			if (Pair.Value.SurvivorPawn.Get() == Survivor)
				if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
				{
					FTimerHandle Handle;const TWeakObjectPtr<AMultiplayTestPlayerController> WeakController(Controller);
					GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, WeakController, CaughtAt]()
					{ if (auto* C = WeakController.Get()) SpawnInfectedBody(C, CaughtAt); }), 3.2f, false);
				}
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Survivor %s was authoritatively eliminated at %.2f seconds."),
		*GetNameSafe(Survivor), CaptureSeconds);
	AMultiplayTestPlayerController* EliminatedController =
		Cast<AMultiplayTestPlayerController>(Survivor->GetController());
	if(EliminatedController&&!EliminatedController->IsServerControlledBot())
		EliminatedController->ClientQueueDeathCamera(Survivor,bCaughtByMannequin?TEXT("마네킹에 붙잡혔습니다."):TEXT("추락으로 사망했습니다."));
	const TWeakObjectPtr<APlayerCharacter> WeakSurvivor(Survivor);
	const TWeakObjectPtr<AMultiplayTestPlayerController> WeakController(EliminatedController);
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		FTimerHandle DeathSequenceTimer;
		World->GetTimerManager().SetTimer(
			DeathSequenceTimer,
			FTimerDelegate::CreateWeakLambda(this, [this, WeakSurvivor, WeakController]()
			{
				APlayerCharacter* EliminatedSurvivor = WeakSurvivor.Get();
				AMultiplayTestPlayerController* Controller = WeakController.Get();
				if (IsValid(EliminatedSurvivor))
				{
					EliminatedSurvivor->SetActorHiddenInGame(true);
				}
				if (IsValid(Controller))
				{
					// 사망 카메라가 쓰러지고 암전된 뒤에만 살아 있는 생존자 관전으로 전환한다.
					Controller->EnterSurvivorSpectator(
						FindLivingSurvivorSpectatorTarget(Controller, 1), true);
				}
				CheckForMatchCompletion();
			}),
			Survivor->GetDeathSequenceHandoffDelaySeconds(), false);
	}
}

void AMultiplayTestGameMode::NotifyMannequinCaptureFeedback(const bool bElimination)
{
	if (!HasAuthority() || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return;
	}
	if (AMultiplayTestPlayerController* Controller = MannequinController.Get(); IsValid(Controller)&&!Controller->IsServerControlledBot())
	{
		Controller->ClientPlayMannequinCaptureFeedback(bElimination);
	}
}

bool AMultiplayTestGameMode::MarkSurvivorEscaped(APlayerCharacter* Survivor)
{
	if (!HasAuthority() || !IsValid(Survivor) || Survivor->IsAwaitingMultiplayerRescue())
	{
		return false;
	}
	if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("Ignored survivor escape because the authoritative match is not in progress. Phase=%d RegisteredPlayers=%d ExpectedPlayers=%d."),
			static_cast<int32>(AuthoritativeMatchPhase), MatchPlayerRecords.Num(), ExpectedMatchPlayers);
#if WITH_EDITOR
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 8.0f, FColor::Red,
				FString::Printf(TEXT("경기 종료 판정 대기: PIE 참가자 %d/%d (클라이언트 3명 필요)"),
					MatchPlayerRecords.Num(), ExpectedMatchPlayers));
		}
#endif
		return false;
	}

	FMultiplayTestServerPlayerRecord* Record = FindSurvivorRecord(Survivor);
	if (Record == nullptr || Record->SurvivorState != EMultiplayTestSurvivorState::Active)
	{
		return false;
	}

	Record->SurvivorState = EMultiplayTestSurvivorState::Escaped;
	Record->EscapeSeconds = GetElapsedMatchSeconds();
	RecordTimeline(EProjectMatchEvent::Escaped, Record->DisplayName);
	if(auto* Controller=Cast<AMultiplayTestPlayerController>(Survivor->GetController()))if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())
		Instance->ReportMainQuestEvent(Controller->GetAuthenticatedMatchId(),Record->UserId,TEXT("Escape"),1,
			TEXT("/Game/MyProject/Level/") + UGameplayStatics::GetCurrentLevelName(this, true));
	if (UCharacterMovementComponent* Movement = Survivor->GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	Survivor->SetActorEnableCollision(false);
	Survivor->SetActorHiddenInGame(true);
	if (AMultiplayTestPlayerController* Controller = Cast<AMultiplayTestPlayerController>(Survivor->GetController());
		IsValid(Controller))
	{
		Controller->SetServerMatchState(AuthoritativeMatchPhase, Record->SurvivorState);
		if (APlayerCharacter* LivingSurvivor = FindLivingSurvivorSpectatorTarget(Controller, 1);
			IsValid(LivingSurvivor))
		{
			Controller->EnterSurvivorSpectator(LivingSurvivor, true);
		}
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Survivor %s escaped at %.2f seconds."), *GetNameSafe(Survivor), Record->EscapeSeconds);
	BroadcastMatchNotice(FString::Printf(TEXT("생존자 %s님이 탈출했습니다"), *Record->DisplayName), true);
	// Custom game escape modes (Docs/CustomGamePlayground.md 12.1).
	if (CustomMatchRules.bEnabled)
	{
		using ProjectPlaygroundRules::EEscapeMode;
		const EEscapeMode Mode = static_cast<EEscapeMode>(CustomMatchRules.EscapeMode);
		if (Mode == EEscapeMode::LastSavesAll && !bPlaygroundLastSavedAll)
		{
			// The one left alone got out: every teammate caught before shares the win.
			bool bOthersInPlay = false, bAnyCaught = false;
			for (const auto& Pair : MatchPlayerRecords)
				if (Pair.Value.Role == TEXT("Survivor") && &Pair.Value != Record)
				{
					bOthersInPlay |= Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active || Pair.Value.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting;
					bAnyCaught |= Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Eliminated && !Pair.Value.bForfeited;
				}
			if (!bOthersInPlay && bAnyCaught)
			{
				bPlaygroundLastSavedAll = true;
				BroadcastMatchNotice(FString::Printf(TEXT("%s님이 남은 동료 모두를 구했습니다"), *Record->DisplayName), false, 4.f);
			}
		}
		else if (Mode == EEscapeMode::FirstOutWins && PlaygroundFirstOut.IsEmpty())
		{
			// Competitive: the first one out wins and the match ends here.
			PlaygroundFirstOut = Record->UserId.IsEmpty() ? Record->DisplayName : Record->UserId;
			BroadcastMatchNotice(FString::Printf(TEXT("%s님이 가장 먼저 탈출해 승리했습니다"), *Record->DisplayName), false, 4.f);
			FinishAuthoritativeMatch(TEXT("FirstOut"));
			return true;
		}
	}
	CheckForMatchCompletion();
	return true;
}

void AMultiplayTestGameMode::BroadcastMatchNotice(const FString& Message, const bool bMannequinsOnly, const float HoldSeconds)
{
	if (!HasAuthority() || Message.IsEmpty() || AProjectProject01TutorialGameMode::IsTutorialWorld(GetWorld())) return;
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		AMultiplayTestPlayerController* Controller = Pair.Key.Get();
		if (!IsValid(Controller) || Controller->IsServerControlledBot()) continue;
		if (bMannequinsOnly && Pair.Value.Role != TEXT("Mannequin")) continue;
		Controller->ClientShowMatchNotice(Message, HoldSeconds);
	}
}

bool AMultiplayTestGameMode::MarkSurvivorWaitingForLevelTransition(APlayerCharacter* Survivor, const bool bFadeToSpectator)
{
	if (!HasAuthority() || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress ||
		!IsValid(Survivor))
	{
		return false;
	}

	FMultiplayTestServerPlayerRecord* Record = FindSurvivorRecord(Survivor);
	if (Record == nullptr || Record->SurvivorState != EMultiplayTestSurvivorState::Active)
	{
		return false;
	}
	// The player's survivor is already out of a bot match: the match ends after the death sequence,
	// so a bot reaching the exit meanwhile must not start a level travel without the player.
	if (AreAllHumanSurvivorsEliminatedInBotMatch())
	{
		return false;
	}

	FTransitionPawnSnapshot Snapshot;
	Snapshot.bHidden = Survivor->IsHidden();
	Snapshot.bCollision = Survivor->GetActorEnableCollision();
	if (const auto* Movement = Survivor->GetCharacterMovement())
	{
		Snapshot.MovementMode = Movement->MovementMode;
		Snapshot.CustomMovementMode = Movement->CustomMovementMode;
	}
	TransitionPawnSnapshots.Add(Survivor, Snapshot);
	if (auto* Controller = Cast<AMultiplayTestPlayerController>(Survivor->GetController())) Controller->CaptureLevelTransitionState();
	Record->SurvivorState = EMultiplayTestSurvivorState::TransitionWaiting;
	RecordTimeline(EProjectMatchEvent::LevelTravel, Record->DisplayName);
	BroadcastMatchNotice(FString::Printf(TEXT("생존자 %s님이 다음 층으로 넘어갔습니다"), *Record->DisplayName), true);
    if(auto* QuestController=Cast<AMultiplayTestPlayerController>(Survivor->GetController()))
        if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())
            Instance->ReportMainQuestFloor(QuestController->GetAuthenticatedMatchId(),QuestController->GetAuthenticatedUserId(),TEXT("/Game/MyProject/Level/")+UGameplayStatics::GetCurrentLevelName(this,true));
	if (UCharacterMovementComponent* Movement = Survivor->GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	Survivor->SetActorEnableCollision(false);
	Survivor->SetActorHiddenInGame(true);

	AMultiplayTestPlayerController* Controller =
		Cast<AMultiplayTestPlayerController>(Survivor->GetController());
	if (IsValid(Controller))
	{
		Controller->SetServerMatchState(AuthoritativeMatchPhase, Record->SurvivorState);
		Controller->EnterSurvivorSpectator(
			FindLivingSurvivorSpectatorTarget(Controller, 1), bFadeToSpectator);
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Survivor %s is waiting for the next level."), *GetNameSafe(Survivor));
	return true;
}

bool AMultiplayTestGameMode::IsRegisteredActiveSurvivor(const APlayerCharacter* Survivor) const
{
	if (!HasAuthority() || !IsValid(Survivor) || Survivor->IsAwaitingMultiplayerRescue()) return false;
	const auto* Controller=Cast<AMultiplayTestPlayerController>(Survivor->GetController());
	if (!IsValid(Controller) || Controller->GetPawn()!=Survivor) return false;
	const auto* Record=MatchPlayerRecords.Find(Controller);
	// Registration may precede the first Pawn snapshot. Current server possession
	// above is the ownership check, just as in FindSurvivorRecord.
	return Record && Record->Role==TEXT("Survivor") &&
		Record->SurvivorState==EMultiplayTestSurvivorState::Active && !Record->bDisconnected && !Record->bForfeited;
}

bool AMultiplayTestGameMode::CountsAsDesertion() const
{
    // PvP always; a bot match only with two or more people in it (alone with bots, leaving is only a loss).
    if(!MatchBots||!MatchBots->HasRoster())return true;
    TSet<FString> Humans;
    for(const auto& Pair:MatchPlayerRecords)if(!Pair.Value.bServerBot)Humans.Add(Pair.Value.UserId);
    for(const auto& Pair:DisconnectedMatchRecords)if(!Pair.Value.bServerBot)Humans.Add(Pair.Value.UserId);
    return Humans.Num()>=2;
}

bool AMultiplayTestGameMode::HasOtherHumanSurvivorInPlay(const AMultiplayTestPlayerController* Except) const
{
    for(const auto& Pair:MatchPlayerRecords)
        if(Pair.Key.Get()!=Except&&Pair.Value.Role==TEXT("Survivor")&&!Pair.Value.bServerBot&&!Pair.Value.bForfeited&&!Pair.Value.bDisconnected&&
            (Pair.Value.SurvivorState==EMultiplayTestSurvivorState::Active||Pair.Value.SurvivorState==EMultiplayTestSurvivorState::TransitionWaiting))return true;
    return false;
}

float AMultiplayTestGameMode::GetFallDeathZ() const
{
	if (!bFallDeathZReady && GetWorld())
	{
		// The map's floor level: its lowest start point (player starts and role spawn points).
		float Lowest = TNumericLimits<float>::Max();
		for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It) Lowest = FMath::Min(Lowest, static_cast<float>(It->GetActorLocation().Z));
		for (TActorIterator<AProjectProject01RoleSpawnPoint> It(GetWorld()); It; ++It) Lowest = FMath::Min(Lowest, static_cast<float>(It->GetActorLocation().Z));
		// No start points: no height rule here, only the world KillZ (FellOutOfWorld).
		CachedFallDeathZ = Lowest < TNumericLimits<float>::Max() ? Lowest - FMath::Max(100.f, FallDeathDepth) : -TNumericLimits<float>::Max();
		bFallDeathZReady = true;
	}
	return CachedFallDeathZ;
}

bool AMultiplayTestGameMode::CanUseEmergencyElevator() const
{
	if (!HasAuthority() || !IsAuthoritativeMatchInProgress()) return false;
	const auto Qualifies = [](const FMultiplayTestServerPlayerRecord& Record)
	{
		return Record.Role == TEXT("Survivor") && Record.SurvivorState == EMultiplayTestSurvivorState::Eliminated &&
			(!Record.bDisconnected || Record.bForfeited);
	};
	for (const auto& Pair : MatchPlayerRecords) if (Qualifies(Pair.Value)) return true;
	for (const auto& Pair : DisconnectedMatchRecords) if (Qualifies(Pair.Value)) return true;
	return false;
}

bool AMultiplayTestGameMode::CanCommitLevelTransition() const
{
	// The player's survivor is out of a bot match: the match ends after the death sequence. A bot that was
	// already waiting at the exit must not carry the level travel on without the player (infinite loading).
	if (AreAllHumanSurvivorsEliminatedInBotMatch())
	{
		return false;
	}
	// Bot match with a single human player who is a survivor: when that player takes the exit, everyone
	// travels; the bot survivors still in play come along (they respawn alive on the next floor).
	if (MatchBots && MatchBots->HasRoster())
	{
		int32 Humans = 0;
		bool bHumanSurvivorWaiting = false;
		for (const auto& Pair : MatchPlayerRecords)
		{
			if (Pair.Value.bServerBot) continue;
			++Humans;
			bHumanSurvivorWaiting |= Pair.Value.Role == TEXT("Survivor") &&
				Pair.Value.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting;
		}
		if (Humans == 1 && bHumanSurvivorWaiting)
		{
			return true;
		}
	}
	TArray<EMultiplayTestSurvivorState> SurvivorStates;
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair :
		MatchPlayerRecords)
	{
		if (Pair.Value.Role == TEXT("Survivor"))
		{
			SurvivorStates.Add(Pair.Value.SurvivorState);
		}
	}
	return EvaluateLevelTransition(SurvivorStates).CanTravel();
}

void AMultiplayTestGameMode::PrepareLevelTransitionTravel(const float FadeSeconds)
{
	if (!HasAuthority())
	{
		return;
	}
	if (!bLevelTransitionDeparting) BroadcastMatchNotice(TEXT("다음 층으로 넘어갑니다"), false);
	bLevelTransitionDeparting = true;
    for(TActorIterator<AProjectOpenObserverController> It(GetWorld());It;++It)It->PrepareLevelTransitionCarryover(false,FadeSeconds);
#if WITH_EDITOR
	if (IsLocalEditorPlaySession(GetWorld()))
	{
		// PIE otherwise silently falls back to a fresh login/new match, losing dead players' flags.
		if (auto* Setting=IConsoleManager::Get().FindConsoleVariable(TEXT("net.AllowPIESeamlessTravel")); Setting && Setting->GetInt()!=1)
			Setting->SetWithCurrentPriority(1,NAME_None,ECVF_SetByConsole,ECVF_SetByCode);
		// Ticket-free PIE identities must also survive the new GameMode and role assignment.
		for (const auto& Pair : MatchPlayerRecords)
			if (auto* Controller=Pair.Key.Get(); IsValid(Controller) && Controller->GetAuthenticatedUserId().IsEmpty())
			{
				FProjectProject01ValidatedJoinClaim LocalClaim;
				LocalClaim.UserId=Pair.Value.UserId; LocalClaim.MatchId=Pair.Value.MatchId;
				LocalClaim.DisplayName=Pair.Value.DisplayName; LocalClaim.Role=Pair.Value.Role;
				Controller->SetAuthenticatedLobbyIdentity(LocalClaim);
			}
	}
#endif
	if (TimelineLog && !bTimelineTravelPrepared)
	{
		TimelineSecondsBeforeTravel = TimelineLog->PreviousLevelsSeconds;
		TimelineLog->PreviousLevelsSeconds = GetTimelineElapsedSeconds();
		TimelineLog->bAwaitingNextLevel = true;
		bTimelineTravelPrepared = true;
	}

    if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())
    {
        auto Carry=MakeShared<FMultiplayTestMatchCarryover>();Carry->MatchId=AuthoritativeMatchId;
        Carry->EscortSurvivorWins=EscortSurvivorWins;Carry->EscortMannequinWins=EscortMannequinWins;Carry->EscortRoundsPlayed=EscortRoundsPlayed;
        Carry->CustomRules=PlaygroundVote.Chosen.IsEmpty()&&CustomMatchRules.FloorRules==0?CustomMatchRules:CustomRulesTicket;
        // Per-floor rules: the next floor's set is drawn now (never the same set as this floor) and told before the travel.
        if(CustomRulesTicket.bEnabled&&CustomRulesTicket.FloorRules>0)
        {
            FRandomStream Rng{int32(FPlatformTime::Cycles())};
            Carry->PlaygroundFloorRules=ProjectPlaygroundFloorRules::Draw(ProjectPlaygroundFloorRules::Pool(CustomRulesTicket),CustomRulesTicket.FloorRules,PlaygroundFloorDrawn,Rng);
            Carry->bPlaygroundFloorRulesSet=true;
            BroadcastMatchNotice(TEXT("다음 층 규칙: ")+ProjectPlaygroundFloorRules::Names(Carry->PlaygroundFloorRules),false,6.f);
        }Carry->Affixes=MatchAffixes;Carry->PlaygroundVoteCard=PlaygroundVote.Chosen;Carry->bPlaygroundVoteDone=PlaygroundVote.bDone;
        if(ItemRoguelike)Carry->Rogue=ItemRoguelike->Export();
        if(MatchBots){Carry->Bots=MatchBots->GetRoster();Carry->BotRoomId=MatchBots->GetRoomId();Carry->BotLearning=MatchBots->ExportLearning();
            Carry->StandIns=MatchBots->GetStandIns();Carry->StandInOwners=MatchBots->GetStandInOwners();}
        Carry->ElapsedSeconds=GetElapsedMatchSeconds();Carry->PreparedRealSeconds=FPlatformTime::Seconds();Carry->PreparedWorldSeconds=GetWorld()->GetTimeSeconds();
        Carry->Disconnected=DisconnectedMatchRecords;
        for(const auto& Pair:MatchPlayerRecords)if(Pair.Key.IsValid())Carry->Players.Add(Pair.Value.UserId,Pair.Value);
        for(auto& Pair:Carry->Players)Pair.Value.SurvivorPawn.Reset();
        for(auto& Pair:Carry->Disconnected)Pair.Value.SurvivorPawn.Reset();
        Instance->ServerMatchCarryover=Carry;
    }

	for (TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair :
		MatchPlayerRecords)
	{
		if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
		{
			const bool bSpawnInNextLevel = Pair.Value.Role == TEXT("Survivor") &&
				Pair.Value.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting;
			Controller->PrepareLevelTransitionCarryover(bSpawnInNextLevel,FadeSeconds);
		}
	}
}

bool AMultiplayTestGameMode::AreLevelTransitionClientsBlack() const
{
    for(TActorIterator<AProjectOpenObserverController> It(GetWorld());It;++It)if(!It->IsLevelTransitionBlackReady())return false;
	for (const auto& Pair:MatchPlayerRecords)
		if (const auto* Controller=Pair.Key.Get(); IsValid(Controller) && !Controller->IsLevelTransitionBlackReady()) return false;
	return true;
}

void AMultiplayTestGameMode::CancelLevelTransitionTravel()
{
	if (!HasAuthority()) return;
	bLevelTransitionDeparting = false;
    for(TActorIterator<AProjectOpenObserverController> It(GetWorld());It;++It)It->CancelLevelTransitionCarryover(true);
	const bool bRestoreGameplay = AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress;
	for (auto& Pair : MatchPlayerRecords)
	{
		auto* Controller = Pair.Key.Get();
		auto& Record = Pair.Value;
		if (bRestoreGameplay && Record.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting)
		{
			Record.SurvivorState = EMultiplayTestSurvivorState::Active;
			if (auto* Pawn = Record.SurvivorPawn.Get())
			{
				if (const auto* Snapshot = TransitionPawnSnapshots.Find(Pawn))
				{
					Pawn->SetActorHiddenInGame(Snapshot->bHidden);
					Pawn->SetActorEnableCollision(Snapshot->bCollision);
					if (auto* Movement = Pawn->GetCharacterMovement()) Movement->SetMovementMode(
						static_cast<EMovementMode>(Snapshot->MovementMode), Snapshot->CustomMovementMode);
				}
			}
			if (IsValid(Controller)) Controller->SetServerMatchState(AuthoritativeMatchPhase, Record.SurvivorState);
		}
		if (IsValid(Controller)) Controller->CancelLevelTransitionCarryover(bRestoreGameplay);
	}
	TransitionPawnSnapshots.Reset();
	if (auto* Instance = GetGameInstance<UProjectProject01GameInstance>(); Instance &&
		Instance->ServerMatchCarryover && Instance->ServerMatchCarryover->MatchId == AuthoritativeMatchId)
		Instance->ServerMatchCarryover.Reset();
	if (TimelineLog && bTimelineTravelPrepared)
	{
		TimelineLog->PreviousLevelsSeconds = TimelineSecondsBeforeTravel;
		TimelineLog->bAwaitingNextLevel = false;
	}
	bTimelineTravelPrepared = false;
	RecordTimeline(EProjectMatchEvent::LevelTravel, {}, TEXT("이동 실패: 현재 맵 복구"));
}

bool AMultiplayTestGameMode::IsBotMatch() const
{
	return MatchBots && MatchBots->HasRoster();
}

bool AMultiplayTestGameMode::AreAllHumanSurvivorsEliminatedInBotMatch() const
{
	// All-bot matches (observers only) and a human mannequin have no human survivor: normal rules apply.
	if (!MatchBots || !MatchBots->HasRoster())
	{
		return false;
	}
	int32 HumanSurvivors = 0, HumansStillPlaying = 0, HumansEliminated = 0;
	auto Count = [&](const FMultiplayTestServerPlayerRecord& Record)
	{
		if (Record.Role != TEXT("Survivor") || Record.bServerBot) return;
		++HumanSurvivors;
		HumansStillPlaying += Record.SurvivorState == EMultiplayTestSurvivorState::Active ||
			Record.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting;
		HumansEliminated += Record.SurvivorState == EMultiplayTestSurvivorState::Eliminated;
	};
	for (const auto& Pair : MatchPlayerRecords) Count(Pair.Value);
	for (const auto& Pair : DisconnectedMatchRecords) Count(Pair.Value);
	return HumanSurvivors > 0 && HumansStillPlaying == 0 && HumansEliminated > 0;
}

bool AMultiplayTestGameMode::AreAllHumanSurvivorsOutInBotMatch() const
{
	// Every human survivor of a bot match is caught or escaped: the survivor bots left decide nothing for anyone.
	if (!MatchBots || !MatchBots->HasRoster())
	{
		return false;
	}
	int32 HumanSurvivors = 0, HumansStillPlaying = 0;
	auto Count = [&](const FMultiplayTestServerPlayerRecord& Record)
	{
		if (Record.Role != TEXT("Survivor") || Record.bServerBot) return;
		++HumanSurvivors;
		HumansStillPlaying += Record.SurvivorState == EMultiplayTestSurvivorState::Active ||
			Record.SurvivorState == EMultiplayTestSurvivorState::TransitionWaiting;
	};
	for (const auto& Pair : MatchPlayerRecords) Count(Pair.Value);
	for (const auto& Pair : DisconnectedMatchRecords) Count(Pair.Value);
	return HumanSurvivors > 0 && HumansStillPlaying == 0;
}

void AMultiplayTestGameMode::CheckForMatchCompletion()
{
	// A stand-in only holds a place beside a human teammate still playing. With none left, whoever it stands in
	// for is a deserter now (they left alive) and the stand-ins no longer count: the match resolves on the humans.
	const bool bHumanSurvivorInPlay = HasOtherHumanSurvivorInPlay(nullptr);
	if (!bHumanSurvivorInPlay && AuthoritativeMatchPhase == EMultiplayTestMatchPhase::InProgress)
	{
		for (TPair<FString, FMultiplayTestServerPlayerRecord>& Pair : DisconnectedMatchRecords)
		{
			if (Pair.Value.Role == TEXT("Survivor") && Pair.Value.bReplacedByBot && !Pair.Value.bForfeited)
			{
				if (MatchBots) MatchBots->KeepStandIn(Pair.Key);
				ApplyForfeit(Pair.Value, TEXT("Deserted")); // Checks completion again, for the next one too.
				return;
			}
		}
	}
	TArray<EMultiplayTestSurvivorState> SurvivorStates;
	bool bAnySurvivorForfeited = false;
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (Pair.Value.Role == TEXT("Survivor") && (bHumanSurvivorInPlay || !MatchBots || !MatchBots->IsStandIn(Pair.Key.Get())))
		{
			SurvivorStates.Add(Pair.Value.SurvivorState);
			bAnySurvivorForfeited |= Pair.Value.bForfeited;
		}
	}
	for (const TPair<FString, FMultiplayTestServerPlayerRecord>& Pair : DisconnectedMatchRecords)
	{
		if (Pair.Value.Role == TEXT("Survivor"))
		{
			SurvivorStates.Add(Pair.Value.SurvivorState);
			bAnySurvivorForfeited |= Pair.Value.bForfeited;
		}
	}

	const FMatchResolutionSummary Summary = EvaluateMatchResolution(SurvivorStates);
	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Match completion check: Survivors=%d Resolved=%d Eliminated=%d Escaped=%d."),
		Summary.SurvivorCount, Summary.ResolvedCount, Summary.EliminatedCount,
		Summary.ResolvedCount - Summary.EliminatedCount);

	// Bot match played as a survivor: once every human survivor is caught or has escaped, end right away instead
	// of leaving the player to watch the bots carry on (and travel) without them.
	if (!Summary.IsComplete() && AreAllHumanSurvivorsOutInBotMatch())
	{
		FinishAuthoritativeMatch(AreAllHumanSurvivorsEliminatedInBotMatch()
			? TEXT("HumanSurvivorsEliminated") : TEXT("HumanSurvivorsOut"));
		return;
	}
	if (Summary.IsComplete())
	{
		if (Summary.DidAllEscape()) BroadcastMatchNotice(TEXT("게임이 종료되었습니다"), false, 4.0f);
		if (Summary.DidMannequinWin())
		{
			bMatchEndedByForfeit = bAnySurvivorForfeited;
			for (TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
			{
				if (Pair.Value.Role == TEXT("Mannequin"))
				{
					Pair.Value.AllCapturedSeconds = GetElapsedMatchSeconds();
				}
			}
			for (TPair<FString, FMultiplayTestServerPlayerRecord>& Pair : DisconnectedMatchRecords)
			{
				if (Pair.Value.Role == TEXT("Mannequin"))
				{
					Pair.Value.AllCapturedSeconds = GetElapsedMatchSeconds();
				}
			}
		}
		FinishAuthoritativeMatch(Summary.DidMannequinWin()
			? TEXT("AllSurvivorsEliminated") : TEXT("AllSurvivorsResolved"));
	}
}

double AMultiplayTestGameMode::GetElapsedMatchSeconds() const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || AuthoritativeMatchPhase==EMultiplayTestMatchPhase::Waiting || AuthoritativeMatchPhase==EMultiplayTestMatchPhase::RoleAssignment)
	{
		return 0.001;
	}
	const double EndSeconds = MatchEndWorldSeconds > 0.0
		? MatchEndWorldSeconds
		: static_cast<double>(World->GetTimeSeconds());
	return FMath::Max(0.001, PreviousMatchSeconds+EndSeconds-MatchStartWorldSeconds);
}

void AMultiplayTestGameMode::FinishAuthoritativeMatch(const FString& Reason)
{
	if (!HasAuthority() || bFinishCommitted || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return;
	}

	bFinishCommitted = true;
    if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())Instance->ServerMatchCarryover.Reset();
	RecordTimeline(EProjectMatchEvent::Ended, {}, Reason);
	MatchEndWorldSeconds = GetWorld()->GetTimeSeconds();
	SetAuthoritativeMatchPhase(EMultiplayTestMatchPhase::Ending);
	StopAllMannequinsForMatchEnd();
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
		{
			if (APawn* Pawn = Controller->GetPawn(); IsValid(Pawn))
			{
				if (UCharacterMovementComponent* Movement = Cast<UCharacterMovementComponent>(Pawn->GetMovementComponent());
					IsValid(Movement))
				{
					Movement->StopMovementImmediately();
					Movement->DisableMovement();
				}
			}
		}
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("Authoritative match %s finished once: %s."), *AuthoritativeMatchId, *Reason);
	SubmitAuthoritativeResults();
}

FMultiplayTestMatchResult AMultiplayTestGameMode::BuildFinalResult(
	const AMultiplayTestPlayerController* Controller,
	const FMultiplayTestServerPlayerRecord& Record) const
{
	FMultiplayTestMatchResult Result;
	// Item roguelike matches are unofficial like custom-rule matches (the backend excludes both from records).
	Result.bCustomMatch=CustomMatchRules.bEnabled||IsItemRoguelikeMatch();
	if(IsItemRoguelikeMatch())if(FProjectRoguePickRecord Picks=ItemRoguelike->RecordFor(UProjectItemRoguelikeRuntime::KeyOf(Record));!Picks.Ids.IsEmpty())Result.RoguePicks.Add(MoveTemp(Picks));
	Result.MatchId = AuthoritativeMatchId;
	Result.Role = Record.Role;
	Result.MatchDurationSeconds = GetElapsedMatchSeconds();
	Result.CaptureCount = Record.CaptureCount;
	Result.bPlaygroundInfiniteLives = HasPlaygroundInfiniteLives();
	if (const FProjectPlaygroundHandicap Handicap = CustomMatchRules.EffectiveHandicap(Record.UserId); !Handicap.IsNeutral()) Result.PlaygroundHandicap = Handicap.Summary();
	Result.PlaygroundVoteCard = PlaygroundVote.Chosen;
	if (Record.bInfected && HasPlaygroundInfection())
	{
		// The infected play on with the mannequin side: they share its win when nobody got out.
		bool bEscaped = false;
		for (const auto& Pair : MatchPlayerRecords) bEscaped |= Pair.Value.Role == TEXT("Survivor") && Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Escaped;
		Result.bPlaygroundInfected = true;
		Result.bInfectedSideWon = !bEscaped && !bSurvivorVictoryByMannequinForfeit;
	}
	if (HasPlaygroundInfiniteLives()) Result.PlaygroundCatchCount =Record.Role == TEXT("Survivor") ? Record.PlaygroundCaught : Record.PlaygroundCatches;
	Result.FirstCaptureSeconds = Record.FirstCaptureSeconds;
	Result.AllCapturedSeconds = Record.AllCapturedSeconds;
	Result.RescueCount = Record.RescueCount;
	Result.EscapeSeconds = Record.EscapeSeconds;
	if (TimelineLog && bFinishCommitted)
	{
		Result.Timeline = TimelineLog->Events;
		Result.OmittedTimelineEvents = TimelineLog->OmittedEvents;
	}
	if (HasPlaygroundEscort())
	{
		// Custom game escort: decided by the floor rounds (a tie, e.g. at the time limit, is not a survivor win).
		const bool bSurvivorsWon = EscortSurvivorWins > EscortMannequinWins;
		Result.PlaygroundEscortScore = PlaygroundEscortScore();
		Result.bSuccess = !Record.bForfeited && (Record.Role == TEXT("Mannequin") ? !bSurvivorsWon && !bSurvivorVictoryByMannequinForfeit : bSurvivorsWon || bSurvivorVictoryByMannequinForfeit);
		Result.Outcome = Record.bForfeited ? TEXT("Forfeited") : bSurvivorVictoryByMannequinForfeit ? TEXT("OpponentForfeit")
			: Record.Role == TEXT("Mannequin") ? (Result.bSuccess ? TEXT("EscortCaught") : TEXT("EscortGotAway")) : (Result.bSuccess ? TEXT("EscortWon") : TEXT("EscortLost"));
		return Result;
	}
	if (Record.Role == TEXT("Mannequin"))
	{
		// Infinite lives: nobody is ever out, so the mannequin side wins when the time ends with no survivor out the exit.
		bool bAnyEscaped = false;
		for (const auto& Pair : MatchPlayerRecords) bAnyEscaped |= Pair.Value.Role == TEXT("Survivor") && Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Escaped;
		Result.bSuccess = !Record.bForfeited && !bSurvivorVictoryByMannequinForfeit &&
			(HasPlaygroundInfiniteLives() ? !bAnyEscaped : Record.AllCapturedSeconds > 0.0);
		Result.Outcome = Record.bForfeited ? TEXT("Forfeited")
			: Result.bSuccess && bMatchEndedByForfeit ? TEXT("SurvivorForfeitVictory")
			: Result.bSuccess ? TEXT("MannequinVictory") : TEXT("SurvivorVictory");
	}
	else
	{
		Result.bSuccess = !Record.bForfeited &&
			(Record.SurvivorState == EMultiplayTestSurvivorState::Escaped || bSurvivorVictoryByMannequinForfeit);
		Result.Outcome = Record.bForfeited ? TEXT("Forfeited")
			: bSurvivorVictoryByMannequinForfeit ? TEXT("OpponentForfeit")
			: Result.bSuccess
			? TEXT("Escaped")
			: Record.SurvivorState == EMultiplayTestSurvivorState::Eliminated
				? TEXT("Eliminated")
				: TEXT("NotEscaped");
		// Custom game waves: still in play when the 12 minutes run out is a win.
		if (CustomMatchRules.bEnabled && CustomMatchRules.bWaves && !Record.bForfeited && Record.SurvivorState == EMultiplayTestSurvivorState::Active &&
			GetElapsedMatchSeconds() >= double(ProjectPlaygroundRules::WaveSurviveSeconds) - 1.0)
		{
			Result.bSuccess = true;
			Result.Outcome = TEXT("SurvivedWaves");
		}
		// Custom game "last one saves everyone": a caught teammate shares the win of the one who got out alone.
		if (bPlaygroundLastSavedAll && !Record.bForfeited && Record.SurvivorState == EMultiplayTestSurvivorState::Eliminated && !Record.bInfected)
		{
			Result.bSuccess = true;
			Result.Outcome = TEXT("SavedByLast");
		}
	}
	if (!bMatchEndedByForfeit && !Record.bForfeited)
	{
		if (const bool* Verification = ResultVerificationStatus.Find(Controller))
		{
			Result.bLeaderboardVerificationReady = *Verification&&!CustomMatchRules.bEnabled;
		}
	}
	return Result;
}

void AMultiplayTestGameMode::SubmitAuthoritativeResults()
{
	// Bot growth rides on the match-complete report (durable outbox, once per match).
	if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())
		Instance->NotifyAuthoritativeMatchEnded(AuthoritativeMatchId,MatchBots&&MatchBots->HasRoster()?MatchBots->ExportExperience():TArray<FProjectBotExperienceUpload>());
	if (bMatchEndedByForfeit)
	{
		PendingResultSubmissions = 0;
		PresentFinalResults();
		return;
	}
	UProjectProject01GameInstance* GameInstance = GetGameInstance<UProjectProject01GameInstance>();
	ResultVerificationStatus.Reset();
	struct FPendingAuthoritativeSubmission
	{
		TWeakObjectPtr<AMultiplayTestPlayerController> Controller;
		FString UserId;
		FMultiplayTestMatchResult Result;
	};
	TArray<FPendingAuthoritativeSubmission> Submissions;

	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		AMultiplayTestPlayerController* Controller = Pair.Key.Get();
        if (!IsValid(Controller) || Pair.Value.bForfeited || Pair.Value.bServerBot)
		{
			continue;
		}
		ResultVerificationStatus.Add(Controller, false);
		if (!IsValid(GameInstance) || Pair.Value.UserId.IsEmpty() || AuthoritativeMatchId.IsEmpty())
		{
			continue;
		}

		FPendingAuthoritativeSubmission& Submission = Submissions.AddDefaulted_GetRef();
		Submission.Controller = Controller;
		Submission.UserId = Pair.Value.UserId;
		Submission.Result = BuildFinalResult(Controller, Pair.Value);
	}
	// Players who left: one already caught or escaped keeps that result (a caught one's loss is recorded like any
	// other); one still in play when the match ended inside their reconnect grace never came back, a desertion.
	for (const TPair<FString, FMultiplayTestServerPlayerRecord>& Pair : DisconnectedMatchRecords)
	{
		const FMultiplayTestServerPlayerRecord& Record = Pair.Value;
		if (Record.bForfeited || Record.bServerBot || Record.UserId.IsEmpty() || !IsValid(GameInstance) || AuthoritativeMatchId.IsEmpty())
		{
			continue;
		}
		const bool bOut = Record.Role == TEXT("Survivor") && (Record.SurvivorState == EMultiplayTestSurvivorState::Eliminated ||
			Record.SurvivorState == EMultiplayTestSurvivorState::Escaped);
		if (!bOut && CountsAsDesertion()) // Alone with bots, a player who left (any role) just has a loss.
		{
			if (Record.bDisconnected) GameInstance->NotifyAuthoritativePlayerForfeit(AuthoritativeMatchId, Record.UserId, Record.Role, true);
			continue;
		}
		FPendingAuthoritativeSubmission& Submission = Submissions.AddDefaulted_GetRef();
		Submission.UserId = Record.UserId;
		Submission.Result = BuildFinalResult(nullptr, Record);
	}

	PendingResultSubmissions = Submissions.Num();
	if (PendingResultSubmissions == 0)
	{
		PresentFinalResults();
		return;
	}

	// 외부 백엔드 응답이 느리거나 실패해도 경기 종료 화면 자체는 즉시 보여준다.
	// 제출이 모두 끝나면 PresentFinalResults가 동일한 위젯에 검증 결과를 갱신한다.
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
		{
			FMultiplayTestMatchResult PendingResult = BuildFinalResult(Controller, Pair.Value);
			PendingResult.bLeaderboardVerificationPending = true;
			Controller->DeliverMatchResultToOwner(PendingResult);
		}
	}

	for (const FPendingAuthoritativeSubmission& Submission : Submissions)
	{
		const TWeakObjectPtr<AMultiplayTestGameMode> WeakThis(this);
		const TWeakObjectPtr<AMultiplayTestPlayerController> WeakController = Submission.Controller;
		GameInstance->SubmitAuthoritativeMatchResultWithCallback(
			Submission.Result.MatchId,
			Submission.UserId,
			Submission.Result.Role,
			Submission.Result.bSuccess,
			Submission.Result.CaptureCount,
			Submission.Result.FirstCaptureSeconds,
			Submission.Result.AllCapturedSeconds,
			Submission.Result.RescueCount,
			Submission.Result.EscapeSeconds,
			[WeakThis, WeakController](const bool bSucceeded)
			{
				if (AMultiplayTestGameMode* GameMode = WeakThis.Get(); IsValid(GameMode))
				{
					GameMode->HandleResultSubmissionComplete(WeakController, bSucceeded);
				}
			});
	}
}

void AMultiplayTestGameMode::HandleResultSubmissionComplete(
	const TWeakObjectPtr<AMultiplayTestPlayerController> Controller,
	const bool bSucceeded)
{
	if (ResultVerificationStatus.Contains(Controller))
	{
		ResultVerificationStatus.FindChecked(Controller) = bSucceeded;
	}
	PendingResultSubmissions = FMath::Max(0, PendingResultSubmissions - 1);
	if (PendingResultSubmissions == 0)
	{
		PresentFinalResults();
	}
}

void AMultiplayTestGameMode::PresentFinalResults()
{
	if (AuthoritativeMatchPhase == EMultiplayTestMatchPhase::Results)
	{
		return;
	}
	SetAuthoritativeMatchPhase(EMultiplayTestMatchPhase::Results);
	for (const TPair<TWeakObjectPtr<AMultiplayTestPlayerController>, FMultiplayTestServerPlayerRecord>& Pair : MatchPlayerRecords)
	{
		const FMultiplayTestMatchResult Result = BuildFinalResult(Pair.Key.Get(), Pair.Value);
		if (!Pair.Value.UserId.IsEmpty())
		{
			CompletedResultsByUserId.Add(Pair.Value.UserId, Result);
		}
		if (AMultiplayTestPlayerController* Controller = Pair.Key.Get(); IsValid(Controller))
		{
			Controller->DeliverMatchResultToOwner(Result);
		}
	}
	for (const TPair<FString, FMultiplayTestServerPlayerRecord>& Pair : DisconnectedMatchRecords)
	{
		CompletedResultsByUserId.Add(Pair.Key, BuildFinalResult(nullptr, Pair.Value));
	}
}

void AMultiplayTestGameMode::ResetDedicatedServerWorldIfEmpty()
{
	UWorld* World = GetWorld();
	if (!ensureMsgf(IsValid(World), TEXT("Dedicated server reset requires a valid world.")) ||
		World->GetNetMode() != NM_DedicatedServer)
	{
		return;
	}
    // Server-owned bots have PlayerStates too. They must not keep an otherwise
    // empty session alive forever; observers, on the other hand, are real users.
    TArray<AMultiplayTestPlayerController*> RemainingBots;
    for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
    {
        auto* PC=It->Get();if(!IsValid(PC)||PC->IsActorBeingDestroyed())continue;
        auto* MatchPC=Cast<AMultiplayTestPlayerController>(PC);
        if(!MatchPC||!MatchPC->IsServerControlledBot())return;
        RemainingBots.Add(MatchPC);
    }
	// 재접속 유예 중에는 서버 슬롯을 새 경기에 넘기거나 월드를 초기화하지 않습니다.
	for (const auto& Pair : DisconnectedMatchRecords)
	{
		const FMultiplayTestServerPlayerRecord& Record = Pair.Value;
		if (Record.bDisconnected && !Record.bForfeited && Record.ReconnectDeadlineWorldSeconds > World->GetTimeSeconds())
		{
			World->GetTimerManager().SetTimer(EmptyDedicatedServerResetTimer, this,
				&AMultiplayTestGameMode::ResetDedicatedServerWorldIfEmpty, 1.0f, false);
			return;
		}
	}

    if(auto* Instance=GetGameInstance<UProjectProject01GameInstance>())Instance->ServerMatchCarryover.Reset();
    for(auto* Bot:RemainingBots)
    {
        MatchPlayerRecords.Remove(Bot);
        if(APawn* Body=Bot->GetPawn()){Bot->UnPossess();Body->Destroy();}
        Bot->Destroy(); // Do not carry synthetic participants into an idle/reused world.
    }
	static const FString MultiplayTestMap = TEXT("/Game/MyProject/Level/MultiplayTest");
	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("No players remain. Resetting the dedicated server world to %s."), *MultiplayTestMap);
	if (!World->ServerTravel(MultiplayTestMap, true))
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("Failed to reset the dedicated server world to %s."), *MultiplayTestMap);
	}
}

bool AMultiplayTestGameMode::IsReadyForServerAllocation()
{
	UWorld* World=GetWorld();
	UNetDriver* Driver=World?World->GetNetDriver():nullptr;
	// Readiness is evidence, not an arbitrary ten-second sleep after map loading.
	const bool Ready=bServerWorldInitialized && HasActorBegunPlay() && World && World->HasBegunPlay() &&
		World->AreActorsInitialized() && Driver && Driver->IsServer() && Driver->IsNetResourceValid() &&
		AuthoritativeMatchPhase==EMultiplayTestMatchPhase::Waiting && AuthoritativeMatchId.IsEmpty() && GetNumPlayers()==0 &&
		!UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(World);
	if (Ready && !bServerReadinessLogged)
	{
		bServerReadinessLogged=true;
		UE_LOG(LogProjectProject01Multiplayer,Log,TEXT("Game server allocation ready: world=%.2fs; actors, navigation and listening socket verified."),World->GetTimeSeconds());
	}
	return Ready;
}

void AMultiplayTestGameMode::SetPlayerDefaults(APawn* PlayerPawn)
{
	Super::SetPlayerDefaults(PlayerPawn);

	if (APlayerCharacter* SurvivorPlayer = Cast<APlayerCharacter>(PlayerPawn))
	{
		// MultiplayTest에는 조력자가 없으므로 생존자는 추가 포획 허용 횟수 없이 시작한다.
		SurvivorPlayer->SetRemainingDeathCountForGameMode(0);
	}
}

bool AMultiplayTestGameMode::TryPossessMannequin(AMultiplayTestPlayerController* RequestingController, int32 Slot)
{
	if (!HasAuthority() || !IsValid(RequestingController) || !IsMannequinController(RequestingController))
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Rejected mannequin slot request %d from %s."), Slot, *GetNameSafe(RequestingController));
		return false;
	}

	AMannequinAICharacter* TargetMannequin = FindMannequinBySlot(Slot);
	if (!IsValid(TargetMannequin))
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("No unique mannequin was found for control slot %d."), Slot);
		return false;
	}

	AMannequinAICharacter* PreviousViewedMannequin = RequestingController->GetViewedMannequin();
	if (PreviousViewedMannequin == TargetMannequin)
	{
		return true;
	}
    // Affixes: a cracked body (C09) is never taken over; during a shift (C04) the current body is kept.
    if(AffixRuntime&&(!AffixRuntime->CanCommand(TargetMannequin)||(IsValid(PreviousViewedMannequin)&&!AffixRuntime->CanPossess(TargetMannequin))))return false;

	if (APlayerController* ExistingPlayerController = Cast<APlayerController>(TargetMannequin->GetController());
		IsValid(ExistingPlayerController) && ExistingPlayerController != RequestingController)
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Rejected mannequin slot %d because %s is already player-controlled."), Slot, *GetNameSafe(TargetMannequin));
		return false;
	}

	AMannequinAICharacter* PreviousManuallyControlledMannequin = Cast<AMannequinAICharacter>(RequestingController->GetPawn());
	if (IsValid(PreviousManuallyControlledMannequin))
	{
		// 직접 조작 중 명령을 지정하지 않았다면: 사람 플레이어가 손을 뗀 마네킹은 직접 조작 전의 명령으로 그대로 돌아간다
		// (멈추는 것은 정지 명령을 받았을 때뿐; 기록이 없으면 정찰). 서버 봇은 기존대로 그 자리에 정지한다(봇 승률 조정의 전제).
		if (!RequestingController->bManualMannequinCommandIssued)
		{
			EMultiplayMannequinCommand Resume = EMultiplayMannequinCommand::HoldPosition;
			if (!RequestingController->IsServerControlledBot())
			{
				const EMultiplayMannequinCommand* Before = PreManualMannequinCommands.Find(PreviousManuallyControlledMannequin);
				Resume = Before ? *Before : EMultiplayMannequinCommand::Patrol;
			}
			PreviousManuallyControlledMannequin->SetMultiplayCommand(Resume);
			MultiplayerPatrolTargets.Remove(PreviousManuallyControlledMannequin);
		}
		PreManualMannequinCommands.Remove(PreviousManuallyControlledMannequin);
		RequestingController->bManualMannequinCommandIssued = false;
		RequestingController->ForceNetUpdate();
		PreviousManuallyControlledMannequin->SetManualControlEnabled(false);
		RequestingController->UnPossess();
		UProjectProject01DiagnosticsSubsystem::RecordWorldEvent(GetWorld(), EProjectProject01DiagnosticSeverity::Normal,
			TEXT("MannequinPlayerUnPossess"), FString::Printf(TEXT("Controller=%s; NextSlot=%d; Command=%s"),
				*GetNameSafe(RequestingController), Slot,
				*UEnum::GetValueAsString(PreviousManuallyControlledMannequin->GetMultiplayCommand())),
			PreviousManuallyControlledMannequin);
		QueueDefaultAIControllerRestore(PreviousManuallyControlledMannequin);
	}

	// 번호키 단계에서는 AIController를 유지하고, 플레이어는 시점만 공유한다.
	RequestingController->SetViewedMannequin(TargetMannequin);
	UProjectProject01DiagnosticsSubsystem::RecordWorldEvent(GetWorld(), EProjectProject01DiagnosticSeverity::Normal,
		TEXT("MannequinViewSelectionChanged"), FString::Printf(TEXT("Controller=%s; Slot=%d"), *GetNameSafe(RequestingController), Slot), TargetMannequin);
	TargetMannequin->ForceNetUpdate();
	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("%s now views mannequin slot %d (%s) while its AI remains active."),
		*RequestingController->GetName(), Slot, *TargetMannequin->GetName());
	return true;
}

bool AMultiplayTestGameMode::TryEnableMannequinManualControl(AMultiplayTestPlayerController* RequestingController)
{
	if (!HasAuthority() || !IsValid(RequestingController) || !IsMannequinController(RequestingController))
	{
		return false;
	}

	AMannequinAICharacter* TargetMannequin = RequestingController->GetViewedMannequin();
	if (!IsValid(TargetMannequin))
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Rejected manual-control request from %s because no viewed mannequin is available."),
			*GetNameSafe(RequestingController));
		return false;
	}

	if (APlayerController* ExistingPlayerController = Cast<APlayerController>(TargetMannequin->GetController());
		IsValid(ExistingPlayerController) && ExistingPlayerController != RequestingController)
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Rejected manual control of %s because it is already player-controlled."), *GetNameSafe(TargetMannequin));
		return false;
	}

	if (RequestingController->GetPawn() == TargetMannequin)
	{
		if (!TargetMannequin->IsManualControlEnabled())
		{
			RequestingController->bManualMannequinCommandIssued = false;
			RequestingController->ForceNetUpdate();
		}
		TargetMannequin->SetManualControlEnabled(true);
		return true;
	}

	if (UCharacterMovementComponent* Movement = TargetMannequin->GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
	}

	PreManualMannequinCommands.Add(TargetMannequin, TargetMannequin->GetMultiplayCommand()); // Resumed when the player lets go.
	RequestingController->Possess(TargetMannequin);
	if (!ensureMsgf(RequestingController->GetPawn() == TargetMannequin,
		TEXT("Failed to enable manual control for mannequin %s."), *GetNameSafe(TargetMannequin)))
	{
		QueueDefaultAIControllerRestore(TargetMannequin);
		RequestingController->SetViewedMannequin(TargetMannequin);
		return false;
	}

	TargetMannequin->SetManualControlEnabled(true);
	RequestingController->bManualMannequinCommandIssued = false;
	RequestingController->ForceNetUpdate();
	UProjectProject01DiagnosticsSubsystem::RecordWorldEvent(GetWorld(), EProjectProject01DiagnosticSeverity::Normal,
		TEXT("MannequinPlayerPossess"), FString::Printf(TEXT("Controller=%s; Slot=%d"), *GetNameSafe(RequestingController), TargetMannequin->GetControlSlot()), TargetMannequin);
	TargetMannequin->ForceNetUpdate();
	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("%s enabled manual control of mannequin %s."),
		*RequestingController->GetName(), *TargetMannequin->GetName());
	return true;
}

bool AMultiplayTestGameMode::TryIssueMannequinCommand(
	AMultiplayTestPlayerController* RequestingController,
	const EMultiplayMannequinCommand Command, AMannequinAICharacter* Target)
{
	if (!HasAuthority() || !IsMannequinController(RequestingController))
	{
		return false;
	}

	// The wheel may name another mannequin of this match; anything else (or nothing) means the viewed one.
	if (!IsValid(Target) || FindMannequinBySlot(Target->GetControlSlot()) != Target) Target = RequestingController->GetViewedMannequin();
	if (!IsValid(Target) || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress ||
		(Command != EMultiplayMannequinCommand::Patrol && Command != EMultiplayMannequinCommand::ChaseInDetectionRange &&
		 Command != EMultiplayMannequinCommand::FollowMannequinPlayer && Command != EMultiplayMannequinCommand::HoldPosition) ||
		(Target->IsManualControlEnabled() && Target->GetController() != RequestingController))
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Rejected mannequin command because %s has no available selected mannequin."),
			*GetNameSafe(RequestingController));
		return false;
	}

	// View-only commands execute now; manual-control commands execute after release.
	AssignMannequinCommand(Target,Command);
	if (Target == RequestingController->GetPawn()) RequestingController->bManualMannequinCommandIssued = Target->IsManualControlEnabled();
	RequestingController->ForceNetUpdate();
	UProjectProject01DiagnosticsSubsystem::RecordWorldEvent(GetWorld(), EProjectProject01DiagnosticSeverity::Normal,
		TEXT("MultiplayerMannequinCommand"),
		FString::Printf(TEXT("Controller=%s; Slot=%d; Command=%s"),
			*GetNameSafe(RequestingController), Target->GetControlSlot(), *UEnum::GetValueAsString(Command)), Target);
	return true;
}

void AMultiplayTestGameMode::AssignMannequinCommand(AMannequinAICharacter* Target,EMultiplayMannequinCommand Command)
{
	if (!HasAuthority() || !IsValid(Target)) return;
    if(AffixRuntime&&!AffixRuntime->CanCommand(Target))return; // C09: cracked bodies follow nobody's orders.
	Target->SetMultiplayCommand(Command);
    if(AffixRuntime)AffixRuntime->OnCommand(Target,Command);
	MultiplayerPatrolTargets.Remove(Target);
	MultiplayerPatrolNextTargets.Remove(Target);
	MultiplayerObservationRemainingSeconds.Remove(Target);
	MultiplayerObservationElapsedSeconds.Remove(Target);
	MultiplayerObservationBaseYaw.Remove(Target);
	MultiplayerObservedChaseTargets.Remove(Target);
	MultiplayerSearchStates.Remove(Target);
}

bool AMultiplayTestGameMode::TryResetFollowingMannequins(AMultiplayTestPlayerController* RequestingController)
{
	if (!HasAuthority() || !IsMannequinController(RequestingController) ||
		!IsValid(RequestingController->GetViewedMannequin()) || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress)
	{
		return false;
	}
	return ResetFollowingMannequinCommands();
}

bool AMultiplayTestGameMode::ResetFollowingMannequinCommands()
{
	if (!HasAuthority()) return false;
	bool bChangedAny = false;
	for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
	{
		AMannequinAICharacter* Mannequin = *It;
		if (IsValid(Mannequin) &&
			Mannequin->GetMultiplayCommand() == EMultiplayMannequinCommand::FollowMannequinPlayer)
		{
			AssignMannequinCommand(Mannequin,EMultiplayMannequinCommand::Patrol);
			bChangedAny = true;
		}
	}
	return bChangedAny;
}

bool AMultiplayTestGameMode::ToggleMannequinCatchDamage(AMultiplayTestPlayerController* RequestingController)
{
	if (!HasAuthority() || !IsMannequinController(RequestingController) ||
		AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return bGlobalMannequinCatchDamageEnabled;
	SetGlobalMannequinCatchDamage(!bGlobalMannequinCatchDamageEnabled);
	return bGlobalMannequinCatchDamageEnabled;
}

void AMultiplayTestGameMode::SetGlobalMannequinCatchDamage(bool bEnabled)
{
	if (!HasAuthority()) return;
	bGlobalMannequinCatchDamageEnabled = bEnabled;
	for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
		if (IsValid(*It)) It->SetCatchDamageEnabled(bGlobalMannequinCatchDamageEnabled);
}

bool AMultiplayTestGameMode::TryMannequinAttack(AMultiplayTestPlayerController* RequestingController)
{
	// The mannequin player, or (custom game infection) an infected survivor using its own body.
	const bool bInfected = IsInfectedController(RequestingController);
	if (!HasAuthority() || !(IsMannequinController(RequestingController) || bInfected) ||
		AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return false;
	if (IsPlaygroundHidePhase()) return false; // Hide-and-seek: no catching while survivors hide.
	AMannequinAICharacter* Controlled = Cast<AMannequinAICharacter>(RequestingController->GetPawn());
	if (!IsValid(Controlled) || !Controlled->IsManualControlEnabled() ||
		(!bInfected && Controlled != RequestingController->GetViewedMannequin())) return false;
    if(AffixRuntime&&!AffixRuntime->CanManualAttack(Controlled))return false; // A04 recovery, C02 slower attacks.
	APlayerCharacter* Target = nullptr;
	const float AttackRange = MultiplayerManualAttackRange * (AffixRuntime ? AffixRuntime->ManualAttackRangeScale() : 1.f) // M04
		* PlaygroundHandicapScale(RequestingController, &FProjectPlaygroundHandicap::AttackRangePct); // Custom game personal handicap.
	double BestDistance = FMath::Square(static_cast<double>(AttackRange));
	for (TActorIterator<APlayerCharacter> It(GetWorld()); It; ++It)
	{
		APlayerCharacter* Survivor = *It;
		const AMultiplayTestPlayerController* SurvivorController = Cast<AMultiplayTestPlayerController>(Survivor->GetController());
		if (!IsValid(SurvivorController) || SurvivorController->GetSurvivorState() != EMultiplayTestSurvivorState::Active ||
			Survivor->IsGameOver()) continue;
		const FVector Offset = Survivor->GetActorLocation() - Controlled->GetActorLocation();
		const double Distance = Offset.SizeSquared();
		if (IsWithinMannequinManualAttackRange(Offset, AttackRange) && Distance <= BestDistance &&
			FVector::DotProduct(Controlled->GetActorForwardVector(), Offset.GetSafeNormal()) >= 0.25f &&
			RequestingController->LineOfSightTo(Survivor)) { Target=Survivor; BestDistance=Distance; }
	}
	// Custom game escort: the escapee is a target too (a hit ends the round).
	if (APlayerCharacter* Escapee = PlaygroundEscapee.Get(); IsValid(Escapee) && !bEscortRoundOver)
	{
		const FVector Offset = Escapee->GetActorLocation() - Controlled->GetActorLocation();
		if (IsWithinMannequinManualAttackRange(Offset, AttackRange) && Offset.SizeSquared() <= BestDistance &&
			FVector::DotProduct(Controlled->GetActorForwardVector(), Offset.GetSafeNormal()) >= 0.25f && RequestingController->LineOfSightTo(Escapee)) Target = Escapee;
	}
	const bool bHit = IsValid(Target) && Target->HandleMannequinCatch(Controlled);
    if(AffixRuntime)AffixRuntime->OnManualAttack(Controlled,bHit);
	return bHit;
}

AFireShutterActor* AMultiplayTestGameMode::FindMannequinShutter(const AMannequinAICharacter* Body) const
{
	if (!IsValid(Body)) return nullptr;
	FVector Eye; FRotator Facing; Body->GetActorEyesViewPoint(Eye, Facing);
	const FVector Forward = Body->GetActorForwardVector();
	AFireShutterActor* Best = nullptr; double BestDistance = FMath::Square(static_cast<double>(MannequinShutterReach));
	for (TActorIterator<AFireShutterActor> It(GetWorld()); It; ++It)
	{
		AFireShutterActor* Shutter = *It;
		if (!Shutter->IsOperableShutter()) continue;
		// Closest point on the shutter's face (a long row panel is wide), at the body's height.
		const FVector Center = Shutter->GetActorLocation();
		const FVector Along = Shutter->GetActorRightVector();
		const float Half = 150.f * FMath::Abs(Shutter->GetActorScale3D().Y);
		const FVector Near = Center + Along * FMath::Clamp(FVector::DotProduct(Body->GetActorLocation() - Center, Along), -Half, Half);
		FVector Offset = Near - Body->GetActorLocation(); Offset.Z = 0;
		const double Distance = Offset.SizeSquared();
		if (Distance > BestDistance || FMath::Abs(Center.Z - Body->GetActorLocation().Z) > 300.f) continue;
		if (Distance > FMath::Square(80.) && FVector::DotProduct(Forward, Offset.GetSafeNormal()) < .3f) continue; // facing it
		FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(MannequinShutter), false, Body);
		const FVector Target(Near.X, Near.Y, Eye.Z);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Target, ECC_Visibility, Query) && Hit.GetActor() != Shutter) continue;
		Best = Shutter; BestDistance = Distance;
	}
	return Best;
}

AFireShutterActor* AMultiplayTestGameMode::TryMannequinShutter(AMultiplayTestPlayerController* RequestingController)
{
	if (!HasAuthority() || !IsMannequinController(RequestingController) || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return nullptr;
	AMannequinAICharacter* Body = RequestingController->GetViewedMannequin();
	if (!IsValid(Body) || Body->IsHidden()) return nullptr;
	AFireShutterActor* Shutter = FindMannequinShutter(Body);
	return Shutter && Shutter->ToggleByServer() ? Shutter : nullptr;
}

void AMultiplayTestGameMode::QueueDefaultAIControllerRestore(AMannequinAICharacter* Mannequin) const
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || !IsValid(Mannequin))
	{
		return;
	}

	const TWeakObjectPtr<AMannequinAICharacter> WeakMannequin(Mannequin);
	World->GetTimerManager().SetTimerForNextTick([WeakMannequin]()
	{
		AMannequinAICharacter* RestoredMannequin = WeakMannequin.Get();
		if (!IsValid(RestoredMannequin) || !RestoredMannequin->HasAuthority())
		{
			return;
		}

		// 슬롯을 빠르게 전환해 이 마네킹을 다시 플레이어가 잡은 경우에는 AI를 덮어쓰지 않는다.
		if (IsValid(RestoredMannequin->GetController()))
		{
			return;
		}

		RestoredMannequin->SpawnDefaultController();
		AMannequinAIController* RestoredAIController = Cast<AMannequinAIController>(RestoredMannequin->GetController());
		if (!ensureMsgf(IsValid(RestoredAIController),
			TEXT("Mannequin %s could not restore its default AIController after player possession."),
			*GetNameSafe(RestoredMannequin)))
		{
			UE_LOG(LogProjectProject01Multiplayer, Error,
				TEXT("Mannequin %s has no valid default AIController after control transfer."),
				*GetNameSafe(RestoredMannequin));
			return;
		}

		RestoredMannequin->ForceNetUpdate();
		UProjectProject01DiagnosticsSubsystem::RecordWorldEvent(RestoredMannequin->GetWorld(), EProjectProject01DiagnosticSeverity::Normal,
			TEXT("MannequinAIControlRestored"), FString::Printf(TEXT("Controller=%s"), *GetNameSafe(RestoredAIController)), RestoredMannequin);
		UE_LOG(LogProjectProject01Multiplayer, Verbose,
			TEXT("Restored AI control for mannequin %s after player control transfer."),
			*GetNameSafe(RestoredMannequin));
	});
}

AMannequinAICharacter* AMultiplayTestGameMode::FindMannequinBySlot(int32 Slot) const
{
	if (Slot < 0 || Slot > 9 || !IsValid(GetWorld()))
	{
		return nullptr;
	}

	TArray<AActor*> MannequinActors;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AMannequinAICharacter::StaticClass(), MannequinActors);

	AMannequinAICharacter* MatchingMannequin = nullptr;
	for (AActor* Actor : MannequinActors)
	{
		AMannequinAICharacter* Mannequin = Cast<AMannequinAICharacter>(Actor);
		if (!IsValid(Mannequin) || Mannequin->GetControlSlot() != Slot)
		{
			continue;
		}

		if (IsValid(MatchingMannequin))
		{
			UE_LOG(LogProjectProject01Multiplayer, Error,
				TEXT("Duplicate mannequin control slot %d found on %s and %s."),
				Slot, *MatchingMannequin->GetName(), *Mannequin->GetName());
			return nullptr;
		}

		MatchingMannequin = Mannequin;
	}

	return MatchingMannequin;
}

void AMultiplayTestGameMode::AssignRandomInitialMannequinView(
	AMultiplayTestPlayerController* Controller)
{
	if (!HasAuthority() || !IsMannequinController(Controller))
	{
		return;
	}

	TArray<int32> AvailableSlots;
	AvailableSlots.Reserve(10);
	for (int32 Slot = 0; Slot <= 9; ++Slot)
	{
		if (IsValid(FindMannequinBySlot(Slot)))
		{
			AvailableSlots.Add(Slot);
		}
	}

	if (AvailableSlots.IsEmpty())
	{
		UE_LOG(LogProjectProject01Multiplayer, Error,
			TEXT("No valid mannequin control slot is available for the initial view of %s."),
			*GetNameSafe(Controller));
		return;
	}

	const int32 SelectedSlot = AvailableSlots[FMath::RandHelper(AvailableSlots.Num())];
	CompleteInitialMannequinViewAssignment(Controller, SelectedSlot, 4);
}

void AMultiplayTestGameMode::CompleteInitialMannequinViewAssignment(
	AMultiplayTestPlayerController* Controller,
	const int32 Slot,
	const int32 RemainingAttempts)
{
	if (!HasAuthority() || !IsMannequinController(Controller))
	{
		return;
	}

	AMannequinAICharacter* TargetMannequin = FindMannequinBySlot(Slot);
	const bool bViewAssigned = IsValid(TargetMannequin) &&
		TryPossessMannequin(Controller, Slot) &&
		Controller->GetViewedMannequin() == TargetMannequin;
	if (!bViewAssigned)
	{
		if (RemainingAttempts <= 0 || !IsValid(GetWorld()))
		{
			UE_LOG(LogProjectProject01Multiplayer, Error,
				TEXT("Failed to start %s viewing runtime-spawned mannequin slot %d."),
				*GetNameSafe(Controller), Slot);
			return;
		}

		// PIE 클라이언트 접속과 런타임 마네킹 스폰이 같은 프레임에 겹쳐도
		// 시점 대상이 준비될 때까지 짧게 재시도한다.
		const TWeakObjectPtr<AMultiplayTestPlayerController> WeakController(Controller);
		FTimerHandle RetryTimer;
		GetWorld()->GetTimerManager().SetTimer(
			RetryTimer,
			FTimerDelegate::CreateWeakLambda(this, [this, WeakController, Slot, RemainingAttempts]()
			{
				if (AMultiplayTestPlayerController* RetryController = WeakController.Get(); IsValid(RetryController))
				{
					CompleteInitialMannequinViewAssignment(RetryController, Slot, RemainingAttempts - 1);
				}
			}),
			0.10f,
			false);
		return;
	}

	// 시작 시에는 마네킹과 시점만 공유한다. 실제 Pawn Possess와 직접 조작은
	// 플레이어가 이후 직접 조작 입력을 실행했을 때만 TryEnableMannequinManualControl에서 수행한다.
	if (AMannequinAICharacter* ControlledMannequin = Cast<AMannequinAICharacter>(Controller->GetPawn());
		IsValid(ControlledMannequin))
	{
		ControlledMannequin->SetManualControlEnabled(false);
		Controller->UnPossess();
		QueueDefaultAIControllerRestore(ControlledMannequin);
	}

	// 런타임 스폰 Actor 복제가 클라이언트에 도착한 뒤 카메라를 한 번 더 확정한다.
	const TWeakObjectPtr<AMultiplayTestPlayerController> WeakController(Controller);
	const TWeakObjectPtr<AMannequinAICharacter> WeakTarget(TargetMannequin);
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		FTimerHandle CameraRefreshTimer;
		World->GetTimerManager().SetTimer(
			CameraRefreshTimer,
			FTimerDelegate::CreateWeakLambda(this, [WeakController, WeakTarget]()
			{
				AMultiplayTestPlayerController* RefreshController = WeakController.Get();
				AMannequinAICharacter* RefreshTarget = WeakTarget.Get();
				if (IsValid(RefreshController) && IsValid(RefreshTarget) && RefreshController->GetViewedMannequin()==RefreshTarget)
				{
					RefreshController->SetViewedMannequin(RefreshTarget);
				}
			}),
			0.20f,
			false);
	}

	UE_LOG(LogProjectProject01Multiplayer, Log,
		TEXT("%s now shares the view of random initial mannequin slot %d without manual control."),
		*GetNameSafe(Controller), Slot);
}

bool AMultiplayTestGameMode::IsMannequinController(const AMultiplayTestPlayerController* Controller) const
{
	return IsValid(Controller) &&
		(MannequinController.Get() == Controller ||
		 RequestedMannequinControllers.Contains(Controller) ||
		 Controller->GetAuthenticatedRole().Equals(TEXT("Mannequin"), ESearchCase::IgnoreCase));
}

bool AMultiplayTestGameMode::IsSurvivorController(const APlayerController* Controller) const
{
	const APawn* ControlledPawn = IsValid(Controller) ? Controller->GetPawn() : nullptr;
	return IsValid(ControlledPawn) && !IsMannequinController(Cast<AMultiplayTestPlayerController>(Controller)) &&
		!ControlledPawn->IsA<AMannequinAICharacter>();
}

bool AMultiplayTestGameMode::CanSurvivorSeeMannequin(
	const APlayerController* SurvivorController,
	const AMannequinAICharacter* Mannequin) const
{
	FProjectProject01DiagnosticWorkScope DiagnosticScope(GetWorld());
	DiagnosticScope.AddVisionCheck();
	if (!IsValid(SurvivorController) || !IsValid(Mannequin) || !IsValid(GetWorld()))
	{
		return false;
	}

	const APawn* SurvivorPawn = SurvivorController->GetPawn();
	if (const auto* Player = Cast<APlayerCharacter>(SurvivorPawn); Player && Player->IsAwaitingMultiplayerRescue()) return false;
	const UCapsuleComponent* MannequinCapsule = Mannequin->GetCapsuleComponent();
	if (!IsValid(SurvivorPawn) || !IsValid(MannequinCapsule))
	{
		return false;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	SurvivorController->GetPlayerViewPoint(ViewLocation, ViewRotation);
	if (ViewLocation.ContainsNaN() || ViewRotation.ContainsNaN())
	{
		UE_LOG(LogProjectProject01Multiplayer, Warning,
			TEXT("Rejected invalid survivor view data from %s."), *GetNameSafe(SurvivorController));
		return false;
	}

	const FVector CapsuleCenter = MannequinCapsule->GetComponentLocation();
	const FVector CapsuleUp = MannequinCapsule->GetUpVector();
	const float CapsuleHalfHeight = MannequinCapsule->GetScaledCapsuleHalfHeight();
	const FVector TargetPoints[] =
	{
		CapsuleCenter,
		CapsuleCenter + CapsuleUp * (CapsuleHalfHeight * 0.55f),
		CapsuleCenter - CapsuleUp * (CapsuleHalfHeight * 0.35f)
	};

	FCollisionQueryParams TraceParameters(SCENE_QUERY_STAT(SurvivorVision), true, SurvivorPawn);
	TraceParameters.AddIgnoredActor(SurvivorController);
	// Item roguelike S13/S15 narrow or widen this survivor's freezing gaze; 1 otherwise.
	const float HalfAngle = SurvivorVisionHalfAngleDegrees * (AffixRuntime ? AffixRuntime->GazeAngleScale(Cast<const APlayerCharacter>(SurvivorPawn)) : 1.f)
		* PlaygroundHandicapScale(SurvivorController, &FProjectPlaygroundHandicap::GazePct); // Custom game personal handicap.
	// Custom game darkness / sound-only bodies: a body further than this cannot be seen, so it does not freeze.
	if (const float Range = PlaygroundVisionRange(); Range > 0.f && FVector::DistSquared(ViewLocation, CapsuleCenter) > FMath::Square(Range))
	{
		return false;
	}
	// Custom game flashlight gaze: only a lit beam freezes, and only inside it (Docs/CustomGamePlayground.md 15).
	float GazeHalfAngle = HalfAngle;
	if (HasPlaygroundFlashlight())
	{
		const APlayerCharacter* Holder = Cast<const APlayerCharacter>(SurvivorPawn);
		if (!Holder || !Holder->IsPlaygroundFlashlightOn() ||
			FVector::DistSquared(ViewLocation, CapsuleCenter) > FMath::Square(ProjectPlaygroundRules::FlashlightRangeCm)) return false;
		GazeHalfAngle = FMath::Min(HalfAngle, ProjectPlaygroundRules::FlashlightHalfAngleDegrees);
	}
	for (const FVector& TargetPoint : TargetPoints)
	{
		if (!IsPointInsideVisionCone(ViewLocation, ViewRotation.Vector(), TargetPoint, GazeHalfAngle))
		{
			continue;
		}

		FHitResult HitResult;
		DiagnosticScope.AddLineTrace();
		const bool bReachedMannequin = GetWorld()->LineTraceSingleByChannel(
			HitResult, ViewLocation, TargetPoint, ECC_GameTraceChannel1, TraceParameters) && HitResult.GetActor() == Mannequin;
		if (bReachedMannequin)
		{
			return true;
		}
	}

	return false;
}

void AMultiplayTestGameMode::UpdateSurvivorVisionFrozenStates()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_MultiSurvivorVision); // 12-24 complexity tool
	if (!HasAuthority() || !IsValid(GetWorld()))
	{
		return;
	}

	TArray<APlayerController*> SurvivorControllers;
	for (FConstPlayerControllerIterator ControllerIterator = GetWorld()->GetPlayerControllerIterator(); ControllerIterator; ++ControllerIterator)
	{
		APlayerController* Controller = ControllerIterator->Get();
		if (IsSurvivorController(Controller))
		{
			SurvivorControllers.Add(Controller);
		}
	}

	TArray<AActor*> MannequinActors;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), AMannequinAICharacter::StaticClass(), MannequinActors);
	for (AActor* Actor : MannequinActors)
	{
		AMannequinAICharacter* Mannequin = Cast<AMannequinAICharacter>(Actor);
		if (!IsValid(Mannequin))
		{
			continue;
		}

		bool bObservedByAnySurvivor = false;
		TArray<APlayerCharacter*> Watchers; // Affixes read who is looking (A09, A10, B07, C01).
		APlayerCharacter* ClosestObservingSurvivor = nullptr;
		double ClosestObservingDistanceSquared = TNumericLimits<double>::Max();
		for (const APlayerController* SurvivorController : SurvivorControllers)
		{
			if (CanSurvivorSeeMannequin(SurvivorController, Mannequin))
			{
				bObservedByAnySurvivor = true;
				APlayerCharacter* ObservingSurvivor = Cast<APlayerCharacter>(SurvivorController->GetPawn());
				if (IsValid(ObservingSurvivor)) Watchers.Add(ObservingSurvivor);
				if (IsActiveSurvivorTarget(ObservingSurvivor))
				{
					const double DistanceSquared = FVector::DistSquared2D(
						Mannequin->GetActorLocation(), ObservingSurvivor->GetActorLocation());
					if (DistanceSquared < ClosestObservingDistanceSquared)
					{
						ClosestObservingDistanceSquared = DistanceSquared;
						ClosestObservingSurvivor = ObservingSurvivor;
					}
				}
			}
		}
		if (Mannequin->GetMultiplayCommand() == EMultiplayMannequinCommand::Patrol &&
			IsValid(ClosestObservingSurvivor))
		{
			MultiplayerObservedChaseTargets.FindOrAdd(Mannequin) = ClosestObservingSurvivor;
			if (AAIController* AI = Cast<AAIController>(Mannequin->GetController()); IsValid(AI) && AI->LineOfSightTo(ClosestObservingSurvivor))
			{
				FMultiplayMannequinSearchState& Memory = MultiplayerSearchStates.FindOrAdd(Mannequin);
				Memory.Target = ClosestObservingSurvivor;
				Memory.LastSeenLocation = ClosestObservingSurvivor->GetActorLocation();
				Memory.StartedSeconds = Memory.ArrivedSeconds = -1.0;
			}
		}

		// Custom game pair gaze: a marked body needs both survivors' eyes (one is enough once only one is left in play).
		if (bObservedByAnySurvivor && Mannequin->IsPlaygroundPairGaze() && Watchers.Num() < PlaygroundPairGazeNeeded(SurvivorControllers))
		{
			bObservedByAnySurvivor = false;
		}
		if (AffixRuntime) bObservedByAnySurvivor = AffixRuntime->OnWatched(Mannequin, Watchers, bObservedByAnySurvivor);
		if (IsPlaygroundHidePhase()) bObservedByAnySurvivor = true; // Hide-and-seek: every body stays frozen while survivors hide.
		bObservedByAnySurvivor = ApplyPlaygroundGazeLimit(Mannequin, bObservedByAnySurvivor);
		Mannequin->SetFrozenBySurvivorVision(bObservedByAnySurvivor);
	}
}

// Custom game rule-card vote (Docs/CustomGamePlayground.md 12.2). The ticket's rules stay as they were (CustomRulesTicket,
// checked on every admission); the voted card is added on top for this match and carried to the next floors.
FString AMultiplayTestGameMode::PlaygroundVoterKey(const FMultiplayTestServerPlayerRecord& Record) const
{
	return Record.UserId.IsEmpty() ? Record.DisplayName : Record.UserId;
}

bool AMultiplayTestGameMode::HoldPlaygroundRuleVote(double RealNow)
{
	if (!CustomMatchRules.bEnabled || !CustomMatchRules.bRuleVote || PlaygroundVote.bDone) return false;
	if (!PlaygroundVote.bOpen)
	{
		TArray<FString> Pool = ProjectPlaygroundVote::Candidates(CustomMatchRules);
		if (Pool.IsEmpty()) { PlaygroundVote.bDone = true; return false; } // Every card is already on.
		for (int32 I = Pool.Num() - 1; I > 0; --I) Pool.Swap(I, FMath::RandRange(0, I));
		Pool.SetNum(FMath::Min(Pool.Num(), ProjectPlaygroundRules::VoteCards));
		PlaygroundVote.Cards = MoveTemp(Pool); PlaygroundVote.Votes.Reset(); PlaygroundVote.bOpen = true; ++PlaygroundVote.Serial;
		PlaygroundVote.EndsAt = RealNow + ProjectPlaygroundRules::VoteSeconds; PlaygroundVote.NextSendAt = 0;
		UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("Rule-card vote opened: %s."), *FString::Join(PlaygroundVote.Cards, TEXT(", ")));
	}
	int32 Voters = 0, Voted = 0;
	for (const auto& Pair : MatchPlayerRecords)
	{
		const FMultiplayTestServerPlayerRecord& R = Pair.Value;
		if (!Pair.Key.IsValid() || R.bServerBot || R.bDisconnected || (R.Role != TEXT("Survivor") && R.Role != TEXT("Mannequin"))) continue;
		++Voters; Voted += PlaygroundVote.Votes.Contains(PlaygroundVoterKey(R)) ? 1 : 0;
	}
	if (RealNow >= PlaygroundVote.EndsAt || (Voters > 0 && Voted >= Voters)) { ClosePlaygroundRuleVote(); return false; }
	if (RealNow >= PlaygroundVote.NextSendAt) SendPlaygroundRuleVote(RealNow); // Keeps late joiners and the clocks in step.
	return true;
}

bool AMultiplayTestGameMode::VotePlaygroundRuleCard(AMultiplayTestPlayerController* Controller, int32 Serial, int32 Index)
{
	if (!PlaygroundVote.bOpen || Serial != PlaygroundVote.Serial || !PlaygroundVote.Cards.IsValidIndex(Index)) return false;
	const FMultiplayTestServerPlayerRecord* Record = MatchPlayerRecords.Find(Controller);
	if (!Record || Record->bDisconnected || Record->bServerBot || (Record->Role != TEXT("Survivor") && Record->Role != TEXT("Mannequin"))) return false;
	PlaygroundVote.Votes.Add(PlaygroundVoterKey(*Record), Index);
	const double Now = FPlatformTime::Seconds();
	// The last vote closes the round at once; the 15 s clock is only checked by the gate tick.
	int32 Voters = 0, Voted = 0;
	for (const auto& Pair : MatchPlayerRecords)
	{
		const FMultiplayTestServerPlayerRecord& R = Pair.Value;
		if (!Pair.Key.IsValid() || R.bServerBot || R.bDisconnected || (R.Role != TEXT("Survivor") && R.Role != TEXT("Mannequin"))) continue;
		++Voters; Voted += PlaygroundVote.Votes.Contains(PlaygroundVoterKey(R)) ? 1 : 0;
	}
	if (Voted >= Voters) { ClosePlaygroundRuleVote(); return true; }
	SendPlaygroundRuleVote(Now);
	return true;
}

void AMultiplayTestGameMode::SendPlaygroundRuleVote(double RealNow)
{
	PlaygroundVote.NextSendAt = RealNow + 1.0;
	FProjectRuleVoteView View; View.Serial = PlaygroundVote.Serial; View.Cards = PlaygroundVote.Cards; View.Counts.Init(0, PlaygroundVote.Cards.Num());
	View.SecondsLeft = float(FMath::Max(0.0, PlaygroundVote.EndsAt - RealNow));
	for (const auto& Vote : PlaygroundVote.Votes) if (View.Counts.IsValidIndex(Vote.Value)) ++View.Counts[Vote.Value];
	for (const auto& Pair : MatchPlayerRecords)
	{
		const FMultiplayTestServerPlayerRecord& R = Pair.Value;
		if (!Pair.Key.IsValid() || R.bServerBot || R.bDisconnected || (R.Role != TEXT("Survivor") && R.Role != TEXT("Mannequin"))) continue;
		++View.Voters; View.Voted += PlaygroundVote.Votes.Contains(PlaygroundVoterKey(R)) ? 1 : 0;
	}
	for (const auto& Pair : MatchPlayerRecords)
	{
		AMultiplayTestPlayerController* PC = Pair.Key.Get();
		if (!PC || Pair.Value.bServerBot || Pair.Value.bDisconnected) continue;
		auto* Component = PC->FindComponentByClass<UProjectRuleVoteComponent>(); if (!Component) continue;
		FProjectRuleVoteView Mine = View; const int32* Vote = PlaygroundVote.Votes.Find(PlaygroundVoterKey(Pair.Value)); Mine.MyVote = Vote ? *Vote : -1;
		Component->ClientShowVote(Mine);
	}
}

void AMultiplayTestGameMode::ClosePlaygroundRuleVote()
{
	PlaygroundVote.bOpen = false; PlaygroundVote.bDone = true;
	TArray<int32> Counts; Counts.Init(0, PlaygroundVote.Cards.Num());
	for (const auto& Vote : PlaygroundVote.Votes) if (Counts.IsValidIndex(Vote.Value)) ++Counts[Vote.Value];
	int32 Best = 0; for (int32 C : Counts) Best = FMath::Max(Best, C);
	TArray<int32> Top; for (int32 I = 0; I < Counts.Num(); ++I) if (Counts[I] == Best) Top.Add(I); // No votes: all three tie.
	const FString Card = Top.IsEmpty() ? FString() : PlaygroundVote.Cards[Top[FMath::RandRange(0, Top.Num() - 1)]];
	for (const auto& Pair : MatchPlayerRecords)
		if (AMultiplayTestPlayerController* PC = Pair.Key.Get(); PC && !Pair.Value.bServerBot)
			if (auto* Component = PC->FindComponentByClass<UProjectRuleVoteComponent>()) Component->ClientCloseVote();
	if (Card.IsEmpty()) return;
	ApplyPlaygroundVoteCard(Card);
	const ProjectPlaygroundVote::FCard* Info = ProjectPlaygroundVote::Find(Card);
	BroadcastMatchNotice(FString::Printf(TEXT("투표 결과: %s%s"), Info ? Info->Name : *Card, Top.Num() > 1 && Best > 0 ? TEXT(" (동점이라 무작위)") : TEXT("")), false, 5.f);
	UE_LOG(LogProjectProject01Multiplayer, Log, TEXT("Rule-card vote chose %s (%d vote(s))."), *Card, Best);
}

void AMultiplayTestGameMode::ApplyPlaygroundVoteCard(const FString& Card)
{
	FProjectCustomMatchRules Next = CustomMatchRules;
	if (!ProjectPlaygroundVote::Apply(Next, Card) || !Next.IsValid()) return;
	CustomMatchRules = Next; PlaygroundVote.Chosen = Card; PlaygroundVote.bDone = true;
	// Rules read once per player at admission are set again for everyone already in.
	for (const auto& Pair : MatchPlayerRecords)
		if (AMultiplayTestPlayerController* PC = Pair.Key.Get())
		{
			PC->SetPlaygroundDarkness(CustomMatchRules.Darkness);
			PC->SetPlaygroundSoundOnlyMeters(CustomMatchRules.SoundOnlyMeters);
		}
}

// Custom game phase 4 (Docs/CustomGamePlayground.md 15): pair-gaze bodies and the flashlight gaze.
int32 AMultiplayTestGameMode::PlaygroundPairGazeNeeded(const TArray<APlayerController*>& SurvivorControllers) const
{
	int32 InPlay = 0;
	for (const APlayerController* Controller : SurvivorControllers)
		if (IsActiveSurvivorTarget(Cast<APlayerCharacter>(Controller ? Controller->GetPawn() : nullptr))) ++InPlay;
	return FMath::Clamp(InPlay, 1, 2);
}

void AMultiplayTestGameMode::TickPlaygroundGazeRules()
{
	const bool bRules = CustomMatchRules.bEnabled;
	// Pair gaze: marked once per floor, at random among the numbered bodies (wave bodies that come later stay unmarked).
	if (bRules && CustomMatchRules.PairGazeBodies > 0 && !bPlaygroundPairGazeChosen)
	{
		TArray<AMannequinAICharacter*> Bodies;
		for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
			if (IsValid(*It) && It->GetControlSlot() >= 0) Bodies.Add(*It); // Infected bodies have no number.
		if (!Bodies.IsEmpty())
		{
			for (int32 I = Bodies.Num() - 1; I > 0; --I) Bodies.Swap(I, FMath::RandRange(0, I));
			for (int32 I = 0; I < FMath::Min(CustomMatchRules.PairGazeBodies, Bodies.Num()); ++I) Bodies[I]->SetPlaygroundPairGaze(true);
			bPlaygroundPairGazeChosen = true;
			BroadcastMatchNotice(FString::Printf(TEXT("머리 위에 x2가 붙은 몸체 %d개는 두 사람이 함께 봐야 멈춥니다"), FMath::Min(CustomMatchRules.PairGazeBodies, Bodies.Num())), false, 5.f);
		}
	}
	// Per-floor rules: tell this floor's set once the floor is in play (the next floor's set is told before the travel).
	if (bRules && CustomMatchRules.FloorRules > 0 && !bPlaygroundFloorNoticeSent)
	{
		bPlaygroundFloorNoticeSent = true;
		BroadcastMatchNotice(TEXT("이번 층 규칙: ") + ProjectPlaygroundFloorRules::Names(PlaygroundFloorDrawn), false, 6.f);
	}
	// Flashlight: every survivor pawn carries the rule; server bots light up when a body is within the beam's reach.
	const bool bFlashlight = HasPlaygroundFlashlight();
	for (const auto& Pair : MatchPlayerRecords)
	{
		APlayerCharacter* Survivor = Pair.Value.SurvivorPawn.Get();
		if (!IsValid(Survivor)) continue;
		Survivor->SetPlaygroundFlashlightRule(bFlashlight);
		if (!bFlashlight || !Pair.Value.bServerBot) continue;
		bool bBodyNear = false;
		for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It && !bBodyNear; ++It)
			bBodyNear = IsValid(*It) && FVector::DistSquared(It->GetActorLocation(), Survivor->GetActorLocation()) <= FMath::Square(ProjectPlaygroundRules::FlashlightRangeCm);
		Survivor->SetPlaygroundFlashlightOn(bBodyNear);
	}
}

// Custom game escort (Docs/CustomGamePlayground.md 16). One round per floor: survivors walk an AI escapee to the floor's
// way out (the next floor's trigger, or the exit on the last floor). Reaching it wins the round for the survivors, a catch
// wins it for the mannequin side; the first to two round wins takes the match. The escapee's own eyes never freeze a body.
void AMultiplayTestGameMode::TickPlaygroundEscort()
{
	if (!HasPlaygroundEscort() || bEscortRoundOver || !IsValid(GetWorld())) return;
	APlayerCharacter* Escapee = PlaygroundEscapee.Get();
	if (!IsValid(Escapee))
	{
		if (PlaygroundFloorStarts.IsEmpty()) return; // Wait until the floor's starts are known.
		Escapee = SpawnPlaygroundEscapee();
		if (!IsValid(Escapee)) return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	AActor* Goal = EscortGoal.Get();
	if (!IsValid(Goal)) { ChoosePlaygroundEscortGoal(); Goal = EscortGoal.Get(); } // Still none: it waits for a ping.
	// Arrived: inside a way out, or close to its centre. A broken one (17) is only learnt about, then it looks for another.
	auto Near = [Escapee](const AActor* Way){return Escapee->IsOverlappingActor(Way) || Way->IsOverlappingActor(Escapee) ||
		FVector::Dist2D(Escapee->GetActorLocation(), Way->GetActorLocation()) <= ProjectPlaygroundRules::EscortArriveCm;};
	for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(GetWorld()); It; ++It)
	{
		if (!It->IsEscortObjective() || !Near(*It)) continue;
		if (!It->IsPlaygroundBroken()) { EscortTravel = *It; EndPlaygroundEscortRound(true); return; }
		if (!EscortKnownBroken.Contains(*It))
		{
			EscortKnownBroken.Add(*It);
			BroadcastMatchNotice(TEXT("탈출자: 이 에스컬레이터는 고장이에요. 움직이는 곳으로 데려가 주세요."), false, 4.f);
			ChoosePlaygroundEscortGoal(); Goal = EscortGoal.Get(); EscortNextMoveAt = 0;
		}
	}
	if (bEscortGoalFinal && IsValid(Goal) && Near(Goal)) { EndPlaygroundEscortRound(true); return; }
	AAIController* AI = Cast<AAIController>(Escapee->GetController());
	const bool bAfraid = IsPlaygroundEscapeeAfraid(Escapee);
	Escapee->SetPlaygroundEscapeeAfraid(bAfraid);
	if (bAfraid && Now >= EscortNextFearNoticeAt)
	{
		EscortNextFearNoticeAt = Now + 8.0;
		for (const auto& Pair : MatchPlayerRecords)
			if (AMultiplayTestPlayerController* PC = Pair.Key.Get(); PC && !Pair.Value.bServerBot && Pair.Value.Role == TEXT("Survivor"))
				PC->ClientShowAffixNotice(TEXT("탈출자가 마네킹을 보고 겁에 질려 멈췄습니다. 곁으로 가 주세요."), 3.f);
	}
	if (!IsValid(AI)) return;
	if (bAfraid || Now < EscortHoldUntil) { AI->StopMovement(); EscortNextMoveAt = 0; return; }
	if (Now < EscortNextMoveAt) return;
	EscortNextMoveAt = Now + 1.0; // Re-aim once a second (pings, a moved goal, a path that was blocked).
	if (Now >= EscortPingUntil && !IsValid(Goal)) { AI->StopMovement(); return; }
	const FVector Target = Now < EscortPingUntil ? EscortPingTarget : Goal->GetActorLocation();
	AI->MoveToLocation(Target, 60.f, true, true, true, false);
}

APlayerCharacter* AMultiplayTestGameMode::SpawnPlaygroundEscapee()
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return nullptr;
	FTransform Start; bool bFound = false;
	for (const auto& Pair : PlaygroundFloorStarts) { Start = Pair.Value; bFound = true; break; }
	if (!bFound) return nullptr;
	UClass* Class = DefaultPawnClass && DefaultPawnClass->IsChildOf(APlayerCharacter::StaticClass()) ? DefaultPawnClass.Get() : APlayerCharacter::StaticClass();
	FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FVector At = Start.GetLocation() + Start.GetRotation().GetRightVector() * 140.f;
	APlayerCharacter* Escapee = World->SpawnActor<APlayerCharacter>(Class, FTransform(Start.Rotator(), At), Spawn);
	if (!IsValid(Escapee)) return nullptr;
	Escapee->AIControllerClass = AAIController::StaticClass();
	Escapee->SpawnDefaultController();
	Escapee->SetPlaygroundEscapee(true);
	PlaygroundEscapee = Escapee;
	EscortDowns.Reset(); EscortKnownBroken.Reset(); EscortPingUntil = EscortHoldUntil = EscortNextMoveAt = EscortNextFearNoticeAt = 0;
	// A new round: everyone's wear-down starts over.
	for (const auto& Pair : MatchPlayerRecords) if (APlayerCharacter* Survivor = Pair.Value.SurvivorPawn.Get()) ApplyPlaygroundEscortWear(Survivor, Pair.Value);
	ChoosePlaygroundEscortGoal();
	BroadcastMatchNotice(FString::Printf(TEXT("호위 %d라운드: 탈출자를 %s까지 데려가세요 (%s)"), EscortRoundsPlayed + 1,
		bEscortGoalFinal ? TEXT("출구") : TEXT("다음 층 입구"), *PlaygroundEscortScore()), false, 6.f);
	return Escapee;
}

void AMultiplayTestGameMode::ChoosePlaygroundEscortGoal()
{
	// The floor's way out: a trigger to another floor (elevators included), else the exit (last floor).
	const APlayerCharacter* Escapee = PlaygroundEscapee.Get();
	const FVector From = IsValid(Escapee) ? Escapee->GetActorLocation() : FVector::ZeroVector;
	AActor* Best = nullptr; double BestDistance = TNumericLimits<double>::Max();
	bool bAnyFloorWay = false;
	for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(GetWorld()); It; ++It)
	{
		if (!It->IsEscortObjective()) continue;
		bAnyFloorWay = true;
		// The escapee does not know which escalators work (17); it skips only the broken ones it has already found.
		if (!EscortKnownBroken.Contains(*It) && FVector::DistSquared(From, It->GetActorLocation()) < BestDistance) { Best = *It; BestDistance = FVector::DistSquared(From, It->GetActorLocation()); }
	}
	if (!Best && bAnyFloorWay) { EscortGoal = nullptr; return; } // Every way it knows is broken: it waits for pings.
	EscortTravel = Cast<AProjectProject01LevelTransitionTrigger>(Best);
	bEscortGoalFinal = Best == nullptr;
	if (!Best)
		for (TActorIterator<ATriggerBox> It(GetWorld()); It; ++It)
			if (It->ActorHasTag(EscapeTriggerActorTag) && FVector::DistSquared(From, It->GetActorLocation()) < BestDistance) { Best = *It; BestDistance = FVector::DistSquared(From, It->GetActorLocation()); }
	EscortGoal = Best;
}

bool AMultiplayTestGameMode::IsPlaygroundEscapeeAfraid(const APlayerCharacter* Escapee) const
{
	using namespace ProjectPlaygroundRules;
	if (!IsValid(Escapee) || !IsValid(GetWorld())) return false;
	for (const auto& Pair : MatchPlayerRecords)
		if (const APlayerCharacter* Survivor = Pair.Value.SurvivorPawn.Get(); IsValid(Survivor) && Pair.Value.SurvivorState == EMultiplayTestSurvivorState::Active &&
			!Survivor->IsHidden() && FVector::DistSquared(Survivor->GetActorLocation(), Escapee->GetActorLocation()) <= FMath::Square(EscortCompanionCm))
			return false; // A survivor at its side: it keeps walking.
	const FVector Eye = Escapee->GetActorLocation() + FVector(0.f, 0.f, 60.f);
	const FVector Facing = Escapee->GetActorForwardVector();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(EscortFearHalfAngleDegrees));
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EscapeeFear), true, Escapee);
	for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
	{
		const FVector Offset = It->GetActorLocation() - Escapee->GetActorLocation();
		if (Offset.SizeSquared() > FMath::Square(EscortFearSightCm) || FVector::DotProduct(Facing, Offset.GetSafeNormal()) < MinDot) continue;
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, It->GetActorLocation(), ECC_Visibility, Params) || Hit.GetActor() == *It) return true;
	}
	return false;
}

void AMultiplayTestGameMode::OnPlaygroundEscapeeCaught(APlayerCharacter* Escapee)
{
	if (!HasPlaygroundEscort() || bEscortRoundOver || Escapee != PlaygroundEscapee.Get() || AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return;
	EndPlaygroundEscortRound(false);
}

void AMultiplayTestGameMode::EndPlaygroundEscortRound(const bool bSurvivorsWon)
{
	if (bEscortRoundOver) return;
	bEscortRoundOver = true;
	++(bSurvivorsWon ? EscortSurvivorWins : EscortMannequinWins);
	++EscortRoundsPlayed;
	UE_LOG(LogTemp, Display, TEXT("[Escort] Round %d over SurvivorsWon=%d Score=%d:%d"), EscortRoundsPlayed, bSurvivorsWon ? 1 : 0, EscortSurvivorWins, EscortMannequinWins);
	RecordTimeline(bSurvivorsWon ? EProjectMatchEvent::Escaped : EProjectMatchEvent::DeathCountLost, TEXT("탈출자"), PlaygroundEscortScore());
	if (APlayerCharacter* Escapee = PlaygroundEscapee.Get())
	{
		if (AController* AI = Escapee->GetController()) AI->Destroy();
		Escapee->Destroy();
	}
	PlaygroundEscapee.Reset();
	BroadcastMatchNotice(FString::Printf(TEXT("%d라운드: %s · %s"), EscortRoundsPlayed,
		bSurvivorsWon ? TEXT("탈출자가 무사히 빠져나갔습니다") : TEXT("탈출자가 잡혔습니다"), *PlaygroundEscortScore()), false, 5.f);
	// Next floor after a short pause, or the end: two round wins, the last floor, or no way on.
	if (IsValid(GetWorld()))
	{
		FTimerHandle Next;
		GetWorldTimerManager().SetTimer(Next, this, &AMultiplayTestGameMode::ContinuePlaygroundEscort, 3.f, false);
	}
}

void AMultiplayTestGameMode::ContinuePlaygroundEscort()
{
	if (AuthoritativeMatchPhase != EMultiplayTestMatchPhase::InProgress) return;
	const bool bDecided = EscortSurvivorWins >= ProjectPlaygroundRules::EscortWinsNeeded || EscortMannequinWins >= ProjectPlaygroundRules::EscortWinsNeeded;
	AProjectProject01LevelTransitionTrigger* Travel = EscortTravel.Get();
	if (!IsValid(Travel) || Travel->IsPlaygroundBroken()) Travel = FindWorkingFloorTrigger(); // Never travel by a broken way.
	if (bDecided || bEscortGoalFinal || !IsValid(Travel)) { FinishAuthoritativeMatch(TEXT("Escort")); return; }
	// Bring back anyone mid-respawn first, so nobody is left behind as out.
	for (const auto& Pair : MatchPlayerRecords)
		if (APlayerCharacter* Survivor = Pair.Value.SurvivorPawn.Get(); IsValid(Survivor) && Survivor->IsPlaygroundRespawnPending())
		{ FTransform Start; if (FindPlaygroundFloorStart(Survivor, Start)) Survivor->FinishPlaygroundRespawn(Start); }
	if (!Travel->RequestEscortTransition()) FinishAuthoritativeMatch(TEXT("Escort"));
}

void AMultiplayTestGameMode::HearPlaygroundEscortPing(const EProjectProject01PingType Type, const FVector& Location, const AMultiplayTestPlayerController* Sender)
{
	// The escapee follows survivors' pings before its own judgement: location = go there, danger = wait, help = come to me.
	if (!HasPlaygroundEscort() || bEscortRoundOver || !PlaygroundEscapee.IsValid() || !IsValid(GetWorld())) return;
	const double Now = GetWorld()->GetTimeSeconds();
	switch (Type)
	{
	case EProjectProject01PingType::Location: EscortPingTarget = Location; EscortPingUntil = Now + ProjectPlaygroundRules::EscortPingFollowSeconds; EscortHoldUntil = 0; break;
	case EProjectProject01PingType::Danger: EscortHoldUntil = Now + ProjectPlaygroundRules::EscortHoldSeconds; break;
	case EProjectProject01PingType::Help:
		if (const APawn* Pawn = Sender ? Sender->GetPawn() : nullptr) { EscortPingTarget = Pawn->GetActorLocation(); EscortPingUntil = Now + ProjectPlaygroundRules::EscortPingFollowSeconds * .5; EscortHoldUntil = 0; }
		break;
	}
	EscortNextMoveAt = 0;
}

void AMultiplayTestGameMode::ApplyPlaygroundEscortWear(APlayerCharacter* Survivor, const FMultiplayTestServerPlayerRecord& Record)
{
	// Each respawn this round: speed -5% (to -20%), stamina -10% (to -40%), on top of a personal handicap. Gaze is never worn.
	using namespace ProjectPlaygroundRules;
	if (!IsValid(Survivor)) return;
	const int32 Downs = EscortDowns.FindRef(Record.UserId.IsEmpty() ? Record.DisplayName : Record.UserId);
	const FProjectPlaygroundHandicap Combined = CustomMatchRules.EffectiveHandicap(Record.UserId); const FProjectPlaygroundHandicap* H = &Combined;
	const float Speed = (1.f + (H ? H->SpeedPct : 0) / 100.f) * (1.f - FMath::Min(EscortDegradeSpeedMax, Downs * EscortDegradeSpeedStep) / 100.f);
	const float Stamina = (1.f + (H ? H->StaminaPct : 0) / 100.f) * (1.f - FMath::Min(EscortDegradeStaminaMax, Downs * EscortDegradeStaminaStep) / 100.f);
	Survivor->SetPlaygroundHandicap(Speed, Stamina);
}

// Custom game broken escalators (Docs/CustomGamePlayground.md 17). Once per floor: of the ways to the next floor, 1..N
// work (N is the host's 1 or 2, rolled per floor); the rest refuse survivors with a notice. With a single way nothing
// breaks. The working ones carry a mark only the mannequin player sees.
void AMultiplayTestGameMode::TickPlaygroundEscalators()
{
	if (!HasPlaygroundEscalators() || bPlaygroundEscalatorsChosen || !IsValid(GetWorld())) return;
	bPlaygroundEscalatorsChosen = true;
	// The basement stairs are a side trip, not a way to the next floor: never broken.
	TArray<AProjectProject01LevelTransitionTrigger*> All;
	for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(GetWorld()); It; ++It) if (It->IsEscortObjective() && !It->IsSideTrip()) All.Add(*It);
	// One escalator works or stands still as a whole (user, 2026-11-28): its ways in (floor strips at its riding end, a
	// few metres apart) are grouped by distance. Ways more than 12 m from every way of a group are another escalator.
	TArray<TArray<AProjectProject01LevelTransitionTrigger*>> Escalators;
	for (AProjectProject01LevelTransitionTrigger* Way : All)
	{
		TArray<AProjectProject01LevelTransitionTrigger*> Merged{Way};
		for (int32 G = Escalators.Num() - 1; G >= 0; --G)
			if (Escalators[G].ContainsByPredicate([Way](const AProjectProject01LevelTransitionTrigger* O) { return FVector::Dist2D(O->GetActorLocation(), Way->GetActorLocation()) < 1200.f; }))
			{ Merged.Append(Escalators[G]); Escalators.RemoveAt(G); }
		Escalators.Add(MoveTemp(Merged));
	}
	if (Escalators.Num() < 2) return;
	for (int32 I = Escalators.Num() - 1; I > 0; --I) Escalators.Swap(I, FMath::RandRange(0, I));
	// At least a third of the escalators work (rounded up), even above the host's maximum (user, 2026-11-28).
	const int32 AtLeast = FMath::DivideAndRoundUp(Escalators.Num(), 3);
	const int32 Working = FMath::Clamp(FMath::Max(AtLeast, FMath::RandRange(1, FMath::Min(CustomMatchRules.EscalatorWorking, Escalators.Num()))), 1, Escalators.Num() - 1);
	FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (int32 I = 0; I < Escalators.Num(); ++I)
	{
		const bool bBroken = I >= Working;
		FVector Center = FVector::ZeroVector;
		for (AProjectProject01LevelTransitionTrigger* Way : Escalators[I]) { Way->SetPlaygroundBroken(bBroken); Center += Way->GetActorLocation(); }
		Center /= float(Escalators[I].Num());
		if (!bBroken)
		{
			for (AProjectProject01LevelTransitionTrigger* Way : Escalators[I])
				if (AActor* Mark = GetWorld()->SpawnActor<AProjectPlaygroundExitMark>(AProjectPlaygroundExitMark::StaticClass(), FTransform(Way->GetActorLocation()), Spawn))
					PlaygroundExitMarks.Add(Mark);
			continue;
		}
		// Everyone sees a broken escalator from about 15 m (no need to walk in).
		if (auto* Mark = GetWorld()->SpawnActor<AProjectPlaygroundBrokenMark>(AProjectPlaygroundBrokenMark::StaticClass(), FTransform(Center), Spawn))
		{ for (AProjectProject01LevelTransitionTrigger* Way : Escalators[I]) Mark->Ways.Add(Way); PlaygroundExitMarks.Add(Mark); }
	}
	UE_LOG(LogTemp, Display, TEXT("[Escalators] %d escalator(s) from %d way(s), %d working"), Escalators.Num(), All.Num(), Working);
	for (const auto& Group : Escalators)
	{
		FString At; for (const auto* Way : Group) At += Way->GetActorLocation().ToCompactString() + TEXT(" ");
		UE_LOG(LogTemp, Display, TEXT("[Escalators] group of %d broken=%d at %s"), Group.Num(), Group[0]->IsPlaygroundBroken() ? 1 : 0, *At);
	}
	BroadcastMatchNotice(FString::Printf(TEXT("다음 층으로 가는 에스컬레이터 %d곳 중 일부만 움직입니다. 움직이는 곳을 찾으세요"), Escalators.Num()), false, 5.f);
}

AProjectProject01LevelTransitionTrigger* AMultiplayTestGameMode::FindWorkingFloorTrigger() const
{
	if (!IsValid(GetWorld())) return nullptr;
	for (TActorIterator<AProjectProject01LevelTransitionTrigger> It(GetWorld()); It; ++It)
		if (It->IsEscortObjective() && !It->IsPlaygroundBroken()) return *It;
	return nullptr;
}

SIZE_T AMultiplayTestGameMode::GetMannequinAIDebugAllocatedSize() const
{
	SIZE_T Bytes = PreManualMannequinCommands.GetAllocatedSize() + MultiplayerSearchStates.GetAllocatedSize()
		+ MultiplayerNavigationStates.GetAllocatedSize() + MultiplayerLastSupportedLocations.GetAllocatedSize()
		+ MultiplayerPatrolTargets.GetAllocatedSize() + MultiplayerPatrolNextTargets.GetAllocatedSize()
		+ MultiplayerPatrolLastLocations.GetAllocatedSize() + MultiplayerPatrolLastDistances.GetAllocatedSize()
		+ MultiplayerPatrolStalledSeconds.GetAllocatedSize() + MultiplayerObservationRemainingSeconds.GetAllocatedSize()
		+ MultiplayerObservationElapsedSeconds.GetAllocatedSize() + MultiplayerObservationBaseYaw.GetAllocatedSize()
		+ MultiplayerPatrolTargetHistory.GetAllocatedSize() + MultiplayerObservedChaseTargets.GetAllocatedSize();
	for (const TPair<TWeakObjectPtr<AMannequinAICharacter>, TArray<FVector>>& History : MultiplayerPatrolTargetHistory)
	{
		Bytes += History.Value.GetAllocatedSize();
	}
	return Bytes;
}
