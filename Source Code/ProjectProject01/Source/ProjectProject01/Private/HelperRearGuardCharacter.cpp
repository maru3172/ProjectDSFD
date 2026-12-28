// File: Source/ProjectProject01/Private/HelperRearGuardCharacter.cpp
// Target: ProjectProject01Editor Win64 DebugGame, Unreal Engine 5.9

#include "HelperRearGuardCharacter.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "CollisionShape.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "HelperRearGuardAIController.h"
#include "FootstepSynthComponent.h"
#include "Kismet/GameplayStatics.h"
#include "MannequinAICharacter.h"
#include "MannequinTrackingCoordinator.h"
#include "ProjectMannequinSight.h"
#include "ProjectAIShadow.h"
#include "PlayerCharacter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProjectProject01TuningData.h"
#include "ProjectProject01DiagnosticsSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
	/** 이번 실행에서 F7로 고른 파트너 모드. 레벨을 다시 열어도(다음 판) 이어진다. */
	TOptional<EHelperPartnerMode> GSessionPartnerMode;

	/** 플레이테스트에서 화면 표시 없이 모드를 정할 때 쓰는 실행 인자: -PartnerMode=Simple 또는 Reactive. */
	bool ParsePartnerModeFromCommandLine(EHelperPartnerMode& OutMode)
	{
		FString Value;
		if (!FParse::Value(FCommandLine::Get(), TEXT("PartnerMode="), Value))
		{
			return false;
		}
		if (Value.Equals(TEXT("Simple"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("SimpleFollow"), ESearchCase::IgnoreCase))
		{
			OutMode = EHelperPartnerMode::SimpleFollow;
			return true;
		}
		if (Value.Equals(TEXT("Reactive"), ESearchCase::IgnoreCase))
		{
			OutMode = EHelperPartnerMode::Reactive;
			return true;
		}
		UE_LOG(LogTemp, Warning, TEXT("Unknown -PartnerMode=%s (use Simple or Reactive); keeping the default."), *Value);
		return false;
	}

	bool CapsulesTouch(const UCapsuleComponent* First, const UCapsuleComponent* Second)
	{
		if (!IsValid(First) || !IsValid(Second)) return false;
		const float FirstRadius = First->GetScaledCapsuleRadius();
		const float SecondRadius = Second->GetScaledCapsuleRadius();
		const FVector FirstAxis = First->GetUpVector() * FMath::Max(0.0f, First->GetScaledCapsuleHalfHeight() - FirstRadius);
		const FVector SecondAxis = Second->GetUpVector() * FMath::Max(0.0f, Second->GetScaledCapsuleHalfHeight() - SecondRadius);
		FVector FirstClosest, SecondClosest;
		FMath::SegmentDistToSegmentSafe(First->GetComponentLocation() - FirstAxis, First->GetComponentLocation() + FirstAxis,
			Second->GetComponentLocation() - SecondAxis, Second->GetComponentLocation() + SecondAxis, FirstClosest, SecondClosest);
		return FVector::DistSquared(FirstClosest, SecondClosest) <= FMath::Square(FirstRadius + SecondRadius);
	}

	bool HasUsableGuardSight(const float SightHalfAngleDegrees)
	{
		return SightHalfAngleDegrees > KINDA_SMALL_NUMBER;
	}

	/** 실제 시야 부채꼴 전체가 커버 부채꼴 안에 남도록 중심 방향을 제한한다. */
	FVector ClampViewDirectionToCoverage(
		const FVector& CoverageCenterDirection,
		const FVector& DesiredViewDirection,
		const float CoverageHalfAngleDegrees,
		const float SightHalfAngleDegrees)
	{
		const FVector NormalizedCoverageCenter = CoverageCenterDirection.GetSafeNormal2D();
		const FVector NormalizedDesiredDirection = DesiredViewDirection.GetSafeNormal2D();
		if (NormalizedCoverageCenter.IsNearlyZero() || NormalizedDesiredDirection.IsNearlyZero())
		{
			return NormalizedCoverageCenter;
		}

		const float MaximumCenterOffsetDegrees = FMath::Max(0.0f, CoverageHalfAngleDegrees - SightHalfAngleDegrees);
		const float Dot = FMath::Clamp(FVector::DotProduct(NormalizedCoverageCenter, NormalizedDesiredDirection), -1.0f, 1.0f);
		const float UnsignedAngleDegrees = FMath::RadiansToDegrees(FMath::Acos(Dot));
		const float SignedAngleDegrees = FVector::CrossProduct(NormalizedCoverageCenter, NormalizedDesiredDirection).Z < 0.0f
			? -UnsignedAngleDegrees
			: UnsignedAngleDegrees;

		return NormalizedCoverageCenter.RotateAngleAxis(
			FMath::Clamp(SignedAngleDegrees, -MaximumCenterOffsetDegrees, MaximumCenterOffsetDegrees),
			FVector::UpVector).GetSafeNormal2D();
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01HelperVisionBoundsTest,
	"ProjectProject01.Helper.VisionBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01HelperVisionBoundsTest::RunTest(const FString& Parameters)
{
	const FVector CoverageCenter = FVector::ForwardVector;
	const FVector DesiredAtCoverageEdge = FVector::RightVector;
	const FVector ConstrainedView = ClampViewDirectionToCoverage(CoverageCenter, DesiredAtCoverageEdge, 90.0f, 60.0f);
	const float OffsetDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
		FVector::DotProduct(CoverageCenter, ConstrainedView), -1.0f, 1.0f)));

	TestTrue(TEXT("120-degree actual sight stays inside 180-degree coverage"), FMath::IsNearlyEqual(OffsetDegrees, 30.0f, 0.01f));
	TestFalse(TEXT("A zero-degree helper sight observes nothing"), HasUsableGuardSight(0.0f));
	TestTrue(TEXT("A positive helper sight remains active"), HasUsableGuardSight(0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectProject01HelperRetreatContactTest,
	"ProjectProject01.Helper.RetreatContact", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01HelperRetreatContactTest::RunTest(const FString&)
{
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	AHelperRearGuardCharacter* Helper = World->SpawnActor<AHelperRearGuardCharacter>();
	APlayerCharacter* Player = World->SpawnActor<APlayerCharacter>();
	if (!IsValid(Helper) || !IsValid(Player))
	{
		AddError(TEXT("Contact fixture actors could not spawn"));
		World->DestroyWorld(false);
		return false;
	}
	Helper->SetActorLocation(FVector(0, 0, 100));
	Player->SetActorLocation(FVector(1000, 0, 100));
	// This test world intentionally does not run BeginPlay; initialize the movement receiver explicitly.
	Player->GetCharacterMovement()->SetUpdatedComponent(Player->GetCapsuleComponent());
	Player->GetCharacterMovement()->Activate(true);
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Player->SetRemainingDeathCountForGameMode(3);
	AddExpectedMessage(TEXT("lost one death count after being pushed by helper"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessage(TEXT("after actual retreat capsule contact."), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 2);
	Helper->GuardedPlayer = Player;
	Helper->BeginVisionRetreat(-FVector::ForwardVector);
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Player on future retreat route is not damaged at planning time"), Player->GetRemainingDeathCount(), 3);
	TestFalse(TEXT("Direct damage call without confirmed contact is rejected"), Player->HandlePartnerPushDeath(Helper));
	Helper->SetActorLocation(FVector(400, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Actual movement still short of the player is safe"), Player->GetRemainingDeathCount(), 3);
	Player->SetActorLocation(FVector(1000, 0, 500));
	Helper->SetActorLocation(FVector(930, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Same XY on a different floor does not count as contact"), Player->GetRemainingDeathCount(), 3);
	Player->SetActorLocation(FVector(1000, 0, 100));
	Helper->SetActorLocation(FVector(940, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Actual retreat capsule contact consumes one death count"), Player->GetRemainingDeathCount(), 2);
	TestTrue(TEXT("Physical contact also queues a push"), Player->GetCharacterMovement()->PendingLaunchVelocity.X > 0.0f);
	Player->SetRemainingDeathCountForGameMode(3); // Also clears invulnerability; test the one-push latch, not the cooldown.
	Helper->SetActorLocation(FVector(950, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Same retreat cannot consume again even with cooldown reset"), Player->GetRemainingDeathCount(), 3);
	Helper->bFollowDistanceLocked = false;
	Helper->BeginVisionRetreat(-FVector::ForwardVector);
	Player->SetActorLocation(FVector(1500, 0, 100));
	Helper->SetActorLocation(FVector(1700, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Sweep of already travelled movement catches a crossed player"), Player->GetRemainingDeathCount(), 2);
	Player->SetRemainingDeathCountForGameMode(3);
	Helper->bFollowDistanceLocked = false;
	Helper->BeginVisionRetreat(-FVector::ForwardVector);
	Helper->SetActorLocation(FVector(5000, 0, 100));
	Player->SetActorLocation(FVector(5000, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Teleport/load jump is not a retreat collision"), Player->GetRemainingDeathCount(), 3);
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Standing in contact without retreat movement does not push"), Player->GetRemainingDeathCount(), 3);
	Helper->bFollowDistanceLocked = false;
	Helper->SetActorLocation(FVector(5010, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Normal following is not a retreat attack"), Player->GetRemainingDeathCount(), 3);
	Helper->BeginVisionRetreat(-FVector::ForwardVector);
	Player->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Helper->SetActorLocation(FVector(5020, 0, 100));
	Helper->UpdateRetreatContact();
	TestEqual(TEXT("Disabled player collision does not permit a retreat push"), Player->GetRemainingDeathCount(), 3);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectProject01HelperWallSightTest,
	"ProjectProject01.Helper.StaysOnPlayerSideOfWall", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01HelperWallSightTest::RunTest(const FString&)
{
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	AHelperRearGuardCharacter* Helper = World->SpawnActor<AHelperRearGuardCharacter>();
	APlayerCharacter* Player = World->SpawnActor<APlayerCharacter>();
	AActor* Wall = World->SpawnActor<AActor>();
	if (!IsValid(Helper) || !IsValid(Player) || !IsValid(Wall))
	{
		AddError(TEXT("Wall fixture actors could not spawn"));
		World->DestroyWorld(false);
		return false;
	}
	UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
	Box->SetBoxExtent(FVector(50, 600, 300));
	Box->SetCollisionObjectType(ECC_WorldStatic);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Wall->SetRootComponent(Box);
	Box->RegisterComponent();

	Player->SetActorLocation(FVector(0, 0, 100));
	Helper->SetActorLocation(FVector(-300, 0, 100));
	Helper->GuardedPlayer = Player;
	Helper->LastPlayerMovementDirection = FVector::ForwardVector;
	FVector Target;

	Wall->SetActorLocation(FVector(0, 50000, 100));
	TestTrue(TEXT("Open floor gives a follow target"), Helper->GetFollowTargetLocation(Target));
	TestTrue(TEXT("With no wall the helper keeps the full follow distance"), FMath::IsNearlyEqual(Target.X, -Helper->FollowDistance, 1.0f));

	Wall->SetActorLocation(FVector(-1500, 0, 100));
	Helper->GetFollowTargetLocation(Target);
	TestTrue(TEXT("A wall behind the player stops the target on the player's side"), Target.X > -1450.0f && Target.X < -1300.0f);

	Helper->bFollowDistanceLocked = true;
	Helper->LockedRetreatTarget = FVector(-9000, 0, 100);
	Helper->GetFollowTargetLocation(Target);
	TestTrue(TEXT("A retreat never crosses the wall either"), Target.X > -1450.0f);
	Helper->bFollowDistanceLocked = false;

	Wall->SetActorLocation(FVector(-120, 0, 100));
	Helper->SetActorLocation(FVector(200, 300, 100));
	Helper->GetFollowTargetLocation(Target);
	TestTrue(TEXT("A wall right behind the player keeps the helper where it stands"), Target.Equals(Helper->GetActorLocation(), 1.0f));
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectProject01HelperPartnerModeTest,
	"ProjectProject01.Helper.PartnerMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01HelperPartnerModeTest::RunTest(const FString&)
{
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	AHelperRearGuardCharacter* Helper = World->SpawnActor<AHelperRearGuardCharacter>();
	APlayerCharacter* Player = World->SpawnActor<APlayerCharacter>();
	if (!IsValid(Helper) || !IsValid(Player))
	{
		AddError(TEXT("Partner mode fixture actors could not spawn"));
		World->DestroyWorld(false);
		return false;
	}
	Player->SetActorLocation(FVector(0, 0, 100));
	Helper->SetActorLocation(FVector(0, 300, 100));
	Helper->SetActorRotation(FRotator(0, 90, 0));
	Helper->GuardedPlayer = Player;
	Helper->LastPlayerMovementDirection = FVector::ForwardVector;
	TestTrue(TEXT("Reactive is the default mode"), Helper->GetPartnerMode() == EHelperPartnerMode::Reactive);

	FVector View;
	Helper->UpdateGuardViewDirection();
	TestTrue(TEXT("Reactive sight faces away from the player's movement"),
		Helper->GetGuardViewDirection(View) && View.Equals(-FVector::ForwardVector, 0.01f));
	FVector Target;
	TestTrue(TEXT("Reactive follow target exists"), Helper->GetFollowTargetLocation(Target));
	TestTrue(TEXT("Reactive follows from behind the movement direction"),
		FMath::IsNearlyEqual(Target.X, -Helper->FollowDistance, 1.0f) && FMath::IsNearlyEqual(Target.Y, 0.0f, 1.0f));

	// 반응형이 걸어 둔 후퇴는 모드를 바꾸면 풀린다.
	Helper->BeginVisionRetreat(-FVector::ForwardVector);
	TestTrue(TEXT("Reactive retreat is locked before the switch"), Helper->bFollowDistanceLocked);
	Helper->SetPartnerMode(EHelperPartnerMode::SimpleFollow);
	TestTrue(TEXT("Mode switched"), Helper->GetPartnerMode() == EHelperPartnerMode::SimpleFollow);
	TestFalse(TEXT("Switching clears the reactive retreat"), Helper->bFollowDistanceLocked);

	Helper->UpdateGuardViewDirection();
	TestTrue(TEXT("Simple sight looks straight ahead of the helper"),
		Helper->GetGuardViewDirection(View) && View.Equals(FVector::RightVector, 0.01f));
	TestTrue(TEXT("Simple follow target exists"), Helper->GetFollowTargetLocation(Target));
	TestTrue(TEXT("Simple keeps its own side at the follow distance"),
		FMath::IsNearlyEqual(Target.X, 0.0f, 1.0f) && FMath::IsNearlyEqual(Target.Y, Helper->FollowDistance, 1.0f));

	// 시선이 흔들려도 단순 동행은 물러나지 않는다(같은 조건에서 반응형은 물러난다).
	Helper->VisionDirectionChangeRequiredCount = 1;
	Helper->VisionDirectionChangeThresholdDegrees = 1.0f;
	Helper->VisionDirectionChangeWindowSeconds = 10.0f;
	const auto ShakeView = [Helper]()
	{
		Helper->CurrentGuardViewDirection = FVector::ForwardVector;
		Helper->UpdateVisionRetreatState();
		Helper->CurrentGuardViewDirection = FVector::RightVector;
		Helper->UpdateVisionRetreatState();
	};
	ShakeView();
	TestFalse(TEXT("Simple mode never starts a vision retreat"), Helper->bFollowDistanceLocked);
	Helper->SetPartnerMode(EHelperPartnerMode::Reactive);
	ShakeView();
	TestTrue(TEXT("Reactive mode retreats under the same shaking view"), Helper->bFollowDistanceLocked);

	World->DestroyWorld(false);
	return true;
}
#endif

AHelperRearGuardCharacter::AHelperRearGuardCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	FootstepSFXComponent = CreateDefaultSubobject<UFootstepSynthComponent>(TEXT("Footstep SFX Component"));
	FootstepSFXComponent->SetupAttachment(RootComponent);
	FootstepSFXComponent->Configure(EProjectProject01FootstepStyle::MarbleSneaker, 0.425f, true);

	AIControllerClass = AHelperRearGuardAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	if (UCapsuleComponent* HelperCapsule = GetCapsuleComponent())
	{
		HelperCapsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		HelperCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}

	if (UCharacterMovementComponent* HelperMovementComponent = GetCharacterMovement())
	{
		HelperMovementComponent->bOrientRotationToMovement = true;
		HelperMovementComponent->bUseControllerDesiredRotation = false;
	}
}

void AHelperRearGuardCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld(); IsValid(World) && World->GetNetMode() != NM_Client)
	{
		if (UProjectProject01TuningSubsystem* TuningSubsystem = World->GetSubsystem<UProjectProject01TuningSubsystem>())
		{
			FHelperTuningRow Tuning;
			if (TuningSubsystem->GetHelperTuning(Tuning))
			{
				ApplyHelperTuning(Tuning);
			}
		}
	}
	// 이번 실행에서 고른 모드 > 실행 인자 > 에디터에 설정한 기본값 순서로 시작 모드를 정한다.
	EHelperPartnerMode CommandLineMode;
	if (GSessionPartnerMode.IsSet())
	{
		PartnerMode = GSessionPartnerMode.GetValue();
	}
	else if (ParsePartnerModeFromCommandLine(CommandLineMode))
	{
		PartnerMode = CommandLineMode;
	}
	RefreshGuardedPlayer();
	UpdateGuardViewDirection();
}

void AHelperRearGuardCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 결과(탈출 · 포획) 없이 판이 끝나도(타이틀로 나가기, 체크포인트 다시 불러오기, 에디터 플레이 종료) 기록은 남긴다.
	if (HasAuthority() && (!GIsAutomationTesting || bPartnerMetricsBotRun))
	{
		const APlayerCharacter* Player = Cast<APlayerCharacter>(GuardedPlayer.Get());
		const bool bHasResult = IsValid(Player) && (Player->HasSinglePlayerResult() || Player->IsGameOver());
		// 목숨이 0이 되면 게임 규칙상 파트너가 사라진다(APlayerCharacter::RemoveGuardingHelpers). 판은 계속되지만 파트너 기록은 여기서 끝난다.
		const bool bLivesOut = IsValid(Player) && !bHasResult && Player->GetRemainingDeathCount() == 0;
		FinishPartnerMetrics(bLivesOut ? TEXT("LivesOut")
			: !bHasResult ? TEXT("Quit")
			: Player->HasEscapedSinglePlayer() ? TEXT("Escaped") : TEXT("Caught"));
	}
	Super::EndPlay(EndPlayReason);
}

void AHelperRearGuardCharacter::SetPartnerMode(const EHelperPartnerMode NewMode, const bool bRememberForSession)
{
	if (!HasAuthority())
	{
		return;
	}
	if (bRememberForSession)
	{
		GSessionPartnerMode = NewMode;
	}
	if (NewMode == PartnerMode)
	{
		return;
	}
	PartnerMode = NewMode;
	if (PartnerMetrics.IsStarted())
	{
		PartnerMetrics.NoteModeSwitch();
	}
	// 반응형에서 걸어 둔 후퇴(와 그 밀침)와 시선 흔들림 기록을 다른 모드로 넘기지 않는다.
	bFollowDistanceLocked = false;
	LockedRetreatTarget = FVector::ZeroVector;
	bRetreatPushConsumed = true;
	bRetreatContactConfirmed = false;
	bRetreatLocationInitialized = false;
	ResetVisionDirectionChangeTracking();
	if (AHelperRearGuardAIController* HelperController = Cast<AHelperRearGuardAIController>(GetController()))
	{
		HelperController->StopMovement();
	}
	UpdateGuardViewDirection();
	UE_LOG(LogTemp, Log, TEXT("Helper %s partner mode: %s"), *GetName(), FHelperPartnerMetrics::ModeName(PartnerMode));
}

void AHelperRearGuardCharacter::ApplyHelperTuning(const FHelperTuningRow& Tuning)
{
	MinimumFollowSeparation = FMath::Max(0.0f, Tuning.MinimumFollowSeparation);
	FollowDistance = FMath::Max(0.0f, Tuning.FollowDistance);
	GuardSightRadius = FMath::Max(0.0f, Tuning.GuardSightRadius);
	GuardHalfAngleDegrees = FMath::Max(0.0f, Tuning.GuardHalfAngleDegrees);
	GuardSearchHalfAngleDegrees = FMath::Max(0.0f, Tuning.GuardSearchHalfAngleDegrees);
	StaminaVisionDrainMultiplier = FMath::Max(0.0f, Tuning.StaminaVisionDrainMultiplier);
	StaminaVisionRecoveryMultiplier = FMath::Max(0.0f, Tuning.StaminaVisionRecoveryMultiplier);
	if (!bGuardHalfAngleInitialized)
	{
		CurrentGuardHalfAngleDegrees = GetConfiguredGuardSightHalfAngleDegrees();
		bGuardHalfAngleInitialized = true;
	}
	else
	{
		CurrentGuardHalfAngleDegrees = FMath::Clamp(CurrentGuardHalfAngleDegrees, 0.0f, GetConfiguredGuardSightHalfAngleDegrees());
	}
	VisionDirectionChangeWindowSeconds = FMath::Max(0.0f, Tuning.VisionDirectionChangeWindowSeconds);
	VisionDirectionChangeRequiredCount = FMath::Max(1, Tuning.VisionDirectionChangeRequiredCount);
	VisionDirectionChangeThresholdDegrees = FMath::Max(0.0f, Tuning.VisionDirectionChangeThresholdDegrees);

	if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
	{
		Movement->MaxWalkSpeed = FMath::Max(0.0f, Tuning.HelperWalkSpeed);
	}
	else
	{
		ensureMsgf(false, TEXT("Helper %s has no CharacterMovementComponent."), *GetName());
	}

	if (AHelperRearGuardAIController* HelperController = Cast<AHelperRearGuardAIController>(GetController()))
	{
		HelperController->ApplyHelperNavigationTuning(Tuning);
	}
}

void AHelperRearGuardCharacter::GetDiagnosticAppliedTuning(FHelperTuningRow& OutTuning) const
{
	OutTuning.HelperWalkSpeed = IsValid(GetCharacterMovement()) ? GetCharacterMovement()->MaxWalkSpeed : 0.0f;
	OutTuning.FollowDistance = FollowDistance;
	OutTuning.MinimumFollowSeparation = MinimumFollowSeparation;
	OutTuning.GuardSightRadius = GuardSightRadius;
	OutTuning.GuardHalfAngleDegrees = GuardHalfAngleDegrees;
	OutTuning.GuardSearchHalfAngleDegrees = GuardSearchHalfAngleDegrees;
	OutTuning.StaminaVisionDrainMultiplier = StaminaVisionDrainMultiplier;
	OutTuning.StaminaVisionRecoveryMultiplier = StaminaVisionRecoveryMultiplier;
	OutTuning.VisionDirectionChangeWindowSeconds = VisionDirectionChangeWindowSeconds;
	OutTuning.VisionDirectionChangeRequiredCount = VisionDirectionChangeRequiredCount;
	OutTuning.VisionDirectionChangeThresholdDegrees = VisionDirectionChangeThresholdDegrees;
	if (const AHelperRearGuardAIController* HelperController = Cast<AHelperRearGuardAIController>(GetController()))
	{
		HelperController->GetDiagnosticNavigationTuning(OutTuning.RepathInterval, OutTuning.RepathDistance,
			OutTuning.AcceptanceRadius, OutTuning.StuckTimeout, OutTuning.StuckWaitTime, OutTuning.ProgressDistance);
	}
}

void AHelperRearGuardCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (IsValid(FootstepSFXComponent))
	{
		FootstepSFXComponent->UpdateFootsteps(DeltaTime);
	}

	if (!GuardedPlayer.IsValid())
	{
		RefreshGuardedPlayer();
	}

	UpdateLastPlayerMovementDirection();
	// 커버 중심은 마지막 플레이어 이동 방향을 사용하지만, 실제 시야는 정지 중에도 매 틱 갱신한다.
	UpdateGuardViewDirection();
	if (HasAuthority())
	{
		// Inspect the movement that actually happened, before updating/cancelling the next retreat.
		UpdateRetreatContact();
		UpdateVisionRetreatState();
		UpdatePartnerMetrics(DeltaTime);
	}

	DrawGuardDebug();
}

bool AHelperRearGuardCharacter::CanObserveActor(const AActor* TargetActor) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PartnerObservation);
	FProjectProject01DiagnosticWorkScope DiagnosticWork(GetWorld());
	DiagnosticWork.AddVisionCheck();
	const float SightHalfAngleDegrees = GetEffectiveGuardSightHalfAngleDegrees();
	if (!IsValid(TargetActor) || !GuardedPlayer.IsValid() || GuardSightRadius <= 0.0f ||
		!HasUsableGuardSight(SightHalfAngleDegrees))
	{
		return false;
	}

	const FVector ViewOrigin = GetGuardViewOrigin();
	FVector ToTarget = TargetActor->GetActorLocation() - ViewOrigin;
	ToTarget.Z = 0.0f;

	const float DistanceSquared = ToTarget.SizeSquared();
	if (DistanceSquared <= KINDA_SMALL_NUMBER || DistanceSquared > FMath::Square(GuardSightRadius))
	{
		return false;
	}

	FVector GuardViewDirection;
	if (!GetGuardViewDirection(GuardViewDirection))
	{
		return false;
	}

	const FVector DirectionToTarget = ToTarget.GetSafeNormal();
	const float MinimumDot = FMath::Cos(FMath::DegreesToRadians(SightHalfAngleDegrees));
	if (FVector::DotProduct(GuardViewDirection, DirectionToTarget) < MinimumDot)
	{
		return false;
	}

	return HasClearLineTo(TargetActor);
}

bool AHelperRearGuardCharacter::HasClearLineTo(const AActor* TargetActor) const
{
	FProjectProject01DiagnosticWorkScope DiagnosticWork(GetWorld());
	UWorld* World = GetWorld();
	if (!IsValid(World) || !IsValid(TargetActor))
	{
		return false;
	}
	const FVector ViewOrigin = GetGuardViewOrigin();

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(HelperRearGuardSight), false, this);
	QueryParams.AddIgnoredActor(this);
	QueryParams.AddIgnoredActor(GuardedPlayer.Get());

	// 마네킹마다 매 틱 호출된다. 다른 마네킹은 목록 없이 몸의 표시로 지나친다(표시는 프레임당 한 번 확인).
	if (auto* Coordinator = World->GetSubsystem<UMannequinTrackingCoordinator>()) Coordinator->GetMannequinActorsThisFrame();
	DiagnosticWork.AddLineTrace();
	return ProjectMannequinSight::ReachesMannequin(*World, ViewOrigin, TargetActor->GetActorLocation(), *TargetActor, QueryParams);
}

FVector AHelperRearGuardCharacter::GetGuardViewOrigin() const
{
	return GetActorLocation() + FVector(0.0f, 0.0f, BaseEyeHeight);
}

bool AHelperRearGuardCharacter::GetGuardViewDirection(FVector& OutViewDirection) const
{
	if (CurrentGuardViewDirection.IsNearlyZero())
	{
		return false;
	}

	OutViewDirection = CurrentGuardViewDirection;
	return true;
}

bool AHelperRearGuardCharacter::CalculateGuardViewDirection(FVector& OutViewDirection) const
{
	if (!GuardedPlayer.IsValid() || GuardSightRadius <= 0.0f)
	{
		return false;
	}

	if (PartnerMode == EHelperPartnerMode::SimpleFollow)
	{
		// 단순 동행: 주변 마네킹이나 플레이어 이동 방향을 보고 판단하지 않고 자기 정면(걷는 쪽)만 본다.
		if (!HasUsableGuardSight(GetEffectiveGuardSightHalfAngleDegrees()))
		{
			return false;
		}
		OutViewDirection = GetActorForwardVector().GetSafeNormal2D();
		return !OutViewDirection.IsNearlyZero();
	}

	// 플레이어 사각지대 우선(제안서: 플레이어 이동 방향과 주변 마네킹 위치로 사각지대를 보완). 2026-12-17 봇 비교에서
	// 뒤쪽 180°만 보던 반응형이 트인 맵에서 플레이어 옆 · 바로 뒤의 위협을 놓쳐 단순 동행보다 덜 덮었다(12.9% vs 37.0%).
	if (bPrioritizePlayerBlindSpots && HasUsableGuardSight(GetEffectiveGuardSightHalfAngleDegrees()) &&
		FindPlayerBlindThreatDirection(OutViewDirection))
	{
		return true;
	}

	FVector PlayerMovementDirection;
	if (!GetPlayerMovementDirection(PlayerMovementDirection))
	{
		return false;
	}

	const FVector CoverageCenterDirection = -PlayerMovementDirection;
	const float CoverageHalfAngleDegrees = GetEffectiveGuardSearchHalfAngleDegrees();
	const float SightHalfAngleDegrees = GetEffectiveGuardSightHalfAngleDegrees();
	if (!HasUsableGuardSight(SightHalfAngleDegrees))
	{
		return false;
	}
	const float CoverageMinimumDot = FMath::Cos(FMath::DegreesToRadians(CoverageHalfAngleDegrees));
	const FVector ViewOrigin = GetGuardViewOrigin();
	const float MaximumDistanceSquared = FMath::Square(GuardSightRadius);

	FVector ClosestDirection = FVector::ZeroVector;
	FVector SecondClosestDirection = FVector::ZeroVector;
	float ClosestDistanceSquared = TNumericLimits<float>::Max();
	float SecondClosestDistanceSquared = TNumericLimits<float>::Max();

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	// 시야 거리 안에 있을 수 있는 마네킹만 본다.
	TArray<AMannequinAICharacter*> NearMannequins;
	if (auto* Coordinator = World->GetSubsystem<UMannequinTrackingCoordinator>()) Coordinator->GetMannequinsNear(ViewOrigin, GuardSightRadius, NearMannequins);
	for (const AMannequinAICharacter* CandidateActor : NearMannequins)
	{

		FVector ToCandidate = CandidateActor->GetActorLocation() - ViewOrigin;
		ToCandidate.Z = 0.0f;
		const float DistanceSquared = ToCandidate.SizeSquared();
		if (DistanceSquared <= KINDA_SMALL_NUMBER || DistanceSquared > MaximumDistanceSquared)
		{
			continue;
		}

		const FVector CandidateDirection = ToCandidate.GetSafeNormal();
		if (FVector::DotProduct(CoverageCenterDirection, CandidateDirection) < CoverageMinimumDot)
		{
			continue;
		}

		if (DistanceSquared < ClosestDistanceSquared)
		{
			SecondClosestDistanceSquared = ClosestDistanceSquared;
			SecondClosestDirection = ClosestDirection;
			ClosestDistanceSquared = DistanceSquared;
			ClosestDirection = CandidateDirection;
		}
		else if (DistanceSquared < SecondClosestDistanceSquared)
		{
			SecondClosestDistanceSquared = DistanceSquared;
			SecondClosestDirection = CandidateDirection;
		}
	}

	{
		FVector OldFirst = FVector::ZeroVector, OldSecond = FVector::ZeroVector;
		float OldFirstDistance = TNumericLimits<float>::Max(), OldSecondDistance = TNumericLimits<float>::Max();
		for (TActorIterator<AMannequinAICharacter> It(World); It; ++It)
		{
			FVector To = It->GetActorLocation() - ViewOrigin;
			To.Z = 0.0f;
			const float D = To.SizeSquared();
			if (D <= KINDA_SMALL_NUMBER || D > MaximumDistanceSquared) continue;
			const FVector Direction = To.GetSafeNormal();
			if (FVector::DotProduct(CoverageCenterDirection, Direction) < CoverageMinimumDot) continue;
			if (D < OldFirstDistance) { OldSecondDistance = OldFirstDistance; OldSecond = OldFirst; OldFirstDistance = D; OldFirst = Direction; }
			else if (D < OldSecondDistance) { OldSecondDistance = D; OldSecond = Direction; }
		}
		FProjectAIShadow::Check(TEXT("PartnerClosestTwo"), OldFirst == ClosestDirection && OldSecond == SecondClosestDirection);
	}

	FVector DesiredViewDirection = CoverageCenterDirection;
	if (!ClosestDirection.IsNearlyZero())
	{
		DesiredViewDirection = ClosestDirection;
		if (!SecondClosestDirection.IsNearlyZero())
		{
			const float SeparationDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
				FVector::DotProduct(ClosestDirection, SecondClosestDirection), -1.0f, 1.0f)));
			if (SeparationDegrees <= SightHalfAngleDegrees * 2.0f)
			{
				const FVector MidpointDirection = (ClosestDirection + SecondClosestDirection).GetSafeNormal2D();
				if (!MidpointDirection.IsNearlyZero())
				{
					DesiredViewDirection = MidpointDirection;
				}
			}
		}
	}

	OutViewDirection = ClampViewDirectionToCoverage(
		CoverageCenterDirection, DesiredViewDirection, CoverageHalfAngleDegrees, SightHalfAngleDegrees);
	return !OutViewDirection.IsNearlyZero();
}

bool AHelperRearGuardCharacter::FindPlayerBlindThreatDirection(FVector& OutDirection) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || !GuardedPlayer.IsValid() || GuardSightRadius <= 0.0f)
	{
		return false;
	}
	const FVector PlayerLocation = GuardedPlayer->GetActorLocation();
	const FVector ViewOrigin = GetGuardViewOrigin();
	struct FCandidate
	{
		const AMannequinAICharacter* Mannequin = nullptr;
		double PlayerDistanceSquared = 0.0;
	};
	TArray<FCandidate, TInlineAllocator<8>> Candidates;
	TArray<AMannequinAICharacter*> NearMannequins;
	if (auto* Coordinator = World->GetSubsystem<UMannequinTrackingCoordinator>()) Coordinator->GetMannequinsNear(ViewOrigin, GuardSightRadius, NearMannequins);
	for (const AMannequinAICharacter* Mannequin : NearMannequins)
	{
		// 플레이어가 보고 있는 마네킹은 이미 멈춰 있으니 사각지대가 아니다.
		if (!IsValid(Mannequin) || Mannequin->IsObservedByPlayer())
		{
			continue;
		}
		const FVector FromPlayer = Mannequin->GetActorLocation() - PlayerLocation;
		const FVector FromHelper = Mannequin->GetActorLocation() - ViewOrigin;
		// 같은 층(높이 차 3m 이하), 플레이어 가까이, 파트너 시야 거리 안만 본다.
		if (FMath::Abs(FromPlayer.Z) > 300.0 || FromPlayer.SizeSquared2D() > FMath::Square(BlindThreatRadius) ||
			FromHelper.SizeSquared2D() > FMath::Square(GuardSightRadius) || FromHelper.SizeSquared2D() <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		Candidates.Add({Mannequin, FromPlayer.SizeSquared2D()});
	}
	if (Candidates.IsEmpty())
	{
		return false;
	}
	// 플레이어에게 가까운 순서로 최대 3개만 벽 검사를 해서 매 틱 비용을 묶어 둔다. 전체를 정렬하지 않고 3개만 앞으로 고른다.
	auto OldOrder = Candidates;
	OldOrder.Sort([](const FCandidate& A, const FCandidate& B) { return A.PlayerDistanceSquared < B.PlayerDistanceSquared; });
	for (int32 Index = 0; Index < FMath::Min(3, Candidates.Num()); ++Index)
	{
		int32 Closest = Index;
		for (int32 Other = Index + 1; Other < Candidates.Num(); ++Other)
		{
			if (Candidates[Other].PlayerDistanceSquared < Candidates[Closest].PlayerDistanceSquared) Closest = Other;
		}
		Candidates.Swap(Index, Closest);
		FProjectAIShadow::Check(TEXT("PartnerPick"), OldOrder[Index].Mannequin == Candidates[Index].Mannequin);
		if (HasClearLineTo(Candidates[Index].Mannequin))
		{
			OutDirection = (Candidates[Index].Mannequin->GetActorLocation() - ViewOrigin).GetSafeNormal2D();
			return !OutDirection.IsNearlyZero();
		}
	}
	return false;
}

void AHelperRearGuardCharacter::UpdateGuardViewDirection()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PartnerGuardView);
	FVector UpdatedViewDirection;
	if (CalculateGuardViewDirection(UpdatedViewDirection))
	{
		CurrentGuardViewDirection = UpdatedViewDirection;
	}
	else
	{
		CurrentGuardViewDirection = FVector::ZeroVector;
	}
}

bool AHelperRearGuardCharacter::IsGuardingPlayer(const APawn* PlayerPawn) const
{
	return IsValid(PlayerPawn) && GuardedPlayer.Get() == PlayerPawn;
}

bool AHelperRearGuardCharacter::GetFollowTargetLocation(FVector& OutFollowTarget) const
{
	if (!GuardedPlayer.IsValid())
	{
		return false;
	}

	if (PartnerMode == EHelperPartnerMode::SimpleFollow)
	{
		return GetSimpleFollowTargetLocation(OutFollowTarget);
	}

	if (bFollowDistanceLocked)
	{
		if (LockedRetreatTarget.IsNearlyZero())
		{
			ensureMsgf(false, TEXT("Helper %s has a follow-distance lock without a retreat target."), *GetName());
			return false;
		}

		OutFollowTarget = KeepTargetInPlayerSight(LockedRetreatTarget);
		return true;
	}

	FVector PlayerMovementDirection;
	if (!GetPlayerMovementDirection(PlayerMovementDirection))
	{
		return false;
	}

	const float DesiredFollowDistance = FMath::Max(0.0f, FollowDistance);
	OutFollowTarget = GuardedPlayer->GetActorLocation() - (PlayerMovementDirection * DesiredFollowDistance);
	OutFollowTarget.Z = GuardedPlayer->GetActorLocation().Z;
	OutFollowTarget = KeepTargetInPlayerSight(OutFollowTarget);
	return true;
}

bool AHelperRearGuardCharacter::GetSimpleFollowTargetLocation(FVector& OutFollowTarget) const
{
	if (!GuardedPlayer.IsValid())
	{
		return false;
	}
	// 플레이어의 이동 방향 반대편으로 돌아가지 않고, 지금 서 있는 쪽에서 거리만 맞춘다.
	const FVector PlayerLocation = GuardedPlayer->GetActorLocation();
	FVector AwayFromPlayer = GetActorLocation() - PlayerLocation;
	AwayFromPlayer.Z = 0.0f;
	if (AwayFromPlayer.IsNearlyZero())
	{
		AwayFromPlayer = -GuardedPlayer->GetActorForwardVector();
		AwayFromPlayer.Z = 0.0f;
	}
	AwayFromPlayer = AwayFromPlayer.GetSafeNormal();
	if (AwayFromPlayer.IsNearlyZero())
	{
		return false;
	}
	OutFollowTarget = PlayerLocation + AwayFromPlayer * FMath::Max(0.0f, FollowDistance);
	OutFollowTarget.Z = PlayerLocation.Z;
	OutFollowTarget = KeepTargetInPlayerSight(OutFollowTarget);
	return true;
}

FVector AHelperRearGuardCharacter::KeepTargetInPlayerSight(const FVector& Target) const
{
	// 사용자 요청(2026-11-16): 이격 지점이 벽 너머나 플레이어 시야가 닿지 않는 곳이면 벽을 넘지 않는다.
	// 플레이어에서 목표로 선을 그어 처음 막히는 곳 바로 앞에 멈추고, 그 자리에서 후방 시야만 계속 돌린다.
	UWorld* World = GetWorld();
	if (!GuardedPlayer.IsValid() || !IsValid(World))
	{
		return Target;
	}

	const FVector From = GuardedPlayer->GetActorLocation();
	const FVector To(Target.X, Target.Y, From.Z);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HelperKeepInPlayerSight), false, this);
	Params.AddIgnoredActor(GuardedPlayer.Get());
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, From, To, Objects, Params) || !Hit.bBlockingHit)
	{
		return Target;
	}

	// 캡슐이 벽에 묻히지 않게 반경의 두 배만큼 플레이어 쪽으로 물러선 지점을 쓴다.
	const float Radius = IsValid(GetCapsuleComponent()) ? GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.0f;
	const FVector Back = (From - To).GetSafeNormal2D();
	FVector Clamped = Hit.Location + Back * (Radius * 2.0f);
	// 벽이 플레이어 바로 뒤라 물러설 공간이 없으면 플레이어 쪽으로 다가가지 않고 지금 자리에 선다.
	if (FVector::DotProduct(Clamped - From, To - From) <= 0.0f || FVector::Dist2D(Clamped, From) < Radius * 4.0f)
	{
		return GetActorLocation();
	}
	Clamped.Z = Target.Z;
	return Clamped;
}

float AHelperRearGuardCharacter::GetMaximumFollowAcceptanceRadius() const
{
	return FMath::Max(0.0f, FollowDistance - MinimumFollowSeparation);
}

float AHelperRearGuardCharacter::GetEffectiveGuardSightHalfAngleDegrees() const
{
	return FMath::Clamp(GetCurrentGuardSightHalfAngleDegrees(), 0.0f, GetEffectiveGuardSearchHalfAngleDegrees());
}

float AHelperRearGuardCharacter::GetCurrentGuardSightHalfAngleDegrees() const
{
	return FMath::Clamp(CurrentGuardHalfAngleDegrees, 0.0f, GetConfiguredGuardSightHalfAngleDegrees());
}

void AHelperRearGuardCharacter::ReduceCurrentGuardSightHalfAngle(const float Degrees)
{
	if (!HasAuthority() || Degrees <= 0.0f)
	{
		return;
	}
	CurrentGuardHalfAngleDegrees = FMath::Max(0.0f, GetCurrentGuardSightHalfAngleDegrees() - Degrees);
}

void AHelperRearGuardCharacter::RestoreCurrentGuardSightHalfAngle(const float Degrees)
{
	if (!HasAuthority() || Degrees <= 0.0f)
	{
		return;
	}
	CurrentGuardHalfAngleDegrees = FMath::Min(
		GetConfiguredGuardSightHalfAngleDegrees(),
		GetCurrentGuardSightHalfAngleDegrees() + Degrees);
}

float AHelperRearGuardCharacter::GetEffectiveGuardSearchHalfAngleDegrees() const
{
	return FMath::Clamp(GuardSearchHalfAngleDegrees, 0.0f, 180.0f);
}

bool AHelperRearGuardCharacter::IsGuardedPlayerStationary() const
{
	if (!GuardedPlayer.IsValid() || HasGuardedPlayerMovementInput())
	{
		return false;
	}

	FVector HorizontalVelocity = GuardedPlayer->GetVelocity();
	HorizontalVelocity.Z = 0.0f;
	return HorizontalVelocity.IsNearlyZero();
}

bool AHelperRearGuardCharacter::HasGuardedPlayerMovementInput() const
{
	const ACharacter* GuardedCharacter = Cast<ACharacter>(GuardedPlayer.Get());
	const UCharacterMovementComponent* Movement = IsValid(GuardedCharacter)
		? GuardedCharacter->GetCharacterMovement()
		: nullptr;
	return IsValid(Movement) && !Movement->GetCurrentAcceleration().GetSafeNormal2D().IsNearlyZero();
}

void AHelperRearGuardCharacter::UpdateVisionRetreatState()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PartnerRetreat);
	// 단순 동행은 시선이 흔들려도 물러나지 않는다(반응형만의 판단).
	if (!GuardedPlayer.IsValid() || PartnerMode == EHelperPartnerMode::SimpleFollow)
	{
		ResetVisionDirectionChangeTracking();
		bFollowDistanceLocked = false;
		LockedRetreatTarget = FVector::ZeroVector;
		return;
	}

	if (bFollowDistanceLocked)
	{
		// 밀침으로 생긴 속도가 아니라 플레이어의 실제 이동 입력만 잠금 해제 조건으로 쓴다.
		if (HasGuardedPlayerMovementInput())
		{
			bFollowDistanceLocked = false;
			LockedRetreatTarget = FVector::ZeroVector;
			ResetVisionDirectionChangeTracking();
		}
		return;
	}

	if (!IsGuardedPlayerStationary())
	{
		ResetVisionDirectionChangeTracking();
		return;
	}

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	FVector CurrentViewDirection;
	if (!GetGuardViewDirection(CurrentViewDirection))
	{
		return;
	}

	if (LastRecordedGuardViewDirection.IsNearlyZero())
	{
		LastRecordedGuardViewDirection = CurrentViewDirection;
		return;
	}

	const float DirectionChangeDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
		FVector::DotProduct(LastRecordedGuardViewDirection, CurrentViewDirection), -1.0f, 1.0f)));
	if (DirectionChangeDegrees >= VisionDirectionChangeThresholdDegrees)
	{
		LastRecordedGuardViewDirection = CurrentViewDirection;
		VisionDirectionChangeTimes.Add(World->GetTimeSeconds());
	}

	const double WindowStartTime = World->GetTimeSeconds() - FMath::Max(0.0f, VisionDirectionChangeWindowSeconds);
	VisionDirectionChangeTimes.RemoveAll([WindowStartTime](const double ChangeTime)
	{
		return ChangeTime < WindowStartTime;
	});

	if (VisionDirectionChangeTimes.Num() >= FMath::Max(1, VisionDirectionChangeRequiredCount))
	{
		BeginVisionRetreat(CurrentViewDirection);
	}
}

void AHelperRearGuardCharacter::BeginVisionRetreat(const FVector& CurrentViewDirection)
{
	const FVector SafeViewDirection = CurrentViewDirection.GetSafeNormal2D();
	const float RetreatDistance = FMath::Max(0.0f, MinimumFollowSeparation) * 2.0f;
	if (SafeViewDirection.IsNearlyZero() || RetreatDistance <= KINDA_SMALL_NUMBER || bFollowDistanceLocked)
	{
		return;
	}

	LockedRetreatTarget = GetActorLocation() - SafeViewDirection * RetreatDistance;
	LockedRetreatTarget.Z = GetActorLocation().Z;
	bFollowDistanceLocked = true;
	bRetreatPushConsumed = false;
	bRetreatContactConfirmed = false;
	PreviousRetreatLocation = GetActorLocation();
	bRetreatLocationInitialized = true;
	ResetVisionDirectionChangeTracking();

	if (AHelperRearGuardAIController* HelperController = Cast<AHelperRearGuardAIController>(GetController()))
	{
		HelperController->StopMovement();
	}
}

bool AHelperRearGuardCharacter::CanApplyRetreatPushToPlayer(const APlayerCharacter* Player) const
{
	return HasAuthority() && IsValid(Player) && GuardedPlayer.Get() == Player &&
		bFollowDistanceLocked && !bRetreatPushConsumed && bRetreatContactConfirmed;
}

void AHelperRearGuardCharacter::UpdateRetreatContact()
{
	bRetreatContactConfirmed = false;
	APlayerCharacter* Player = Cast<APlayerCharacter>(GuardedPlayer.Get());
	UCapsuleComponent* HelperCapsule = GetCapsuleComponent();
	UCapsuleComponent* PlayerCapsule = IsValid(Player) ? Player->GetCapsuleComponent() : nullptr;
	if (!HasAuthority() || !bFollowDistanceLocked || bRetreatPushConsumed || !IsValid(PlayerCapsule) ||
		!IsValid(HelperCapsule) || !PlayerCapsule->IsQueryCollisionEnabled() ||
		!HelperCapsule->IsQueryCollisionEnabled() || Player->IsGameOver())
	{
		bRetreatLocationInitialized = false;
		return;
	}
	const FVector CurrentLocation = GetActorLocation();
	if (!bRetreatLocationInitialized)
	{
		PreviousRetreatLocation = CurrentLocation;
		bRetreatLocationInitialized = true;
		return;
	}
	const FVector PreviousLocation = PreviousRetreatLocation;
	PreviousRetreatLocation = CurrentLocation;
	const FVector ActualMovement = CurrentLocation - PreviousLocation;
	// No damage for merely planning a route, standing nearby, another floor, or teleport/load.
	if (ActualMovement.SizeSquared2D() <= FMath::Square(0.1f) || ActualMovement.SizeSquared() > FMath::Square(1000.0f))
	{
		return;
	}
	bRetreatContactConfirmed = CapsulesTouch(HelperCapsule, PlayerCapsule);
	if (!bRetreatContactConfirmed)
	{
		// Sweep ONLY the short distance already travelled this frame. Never the future NavMesh route.
		FHitResult Contact;
		bRetreatContactConfirmed = PlayerCapsule->SweepComponent(Contact, PreviousLocation, CurrentLocation,
			HelperCapsule->GetComponentQuat(), FCollisionShape::MakeCapsule(
				HelperCapsule->GetScaledCapsuleRadius(), HelperCapsule->GetScaledCapsuleHalfHeight()));
	}
	if (!CanApplyRetreatPushToPlayer(Player)) return;
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float PushSpeed = IsValid(Movement) ? FMath::Max(1.0f, Movement->MaxWalkSpeed) : 600.0f;
	const FString HelperName = GetName();
	if (Player->HandlePartnerPushDeath(this))
	{
		bRetreatPushConsumed = true;
		bRetreatContactConfirmed = false;
		Player->LaunchCharacter(ActualMovement.GetSafeNormal2D() * PushSpeed, true, false);
		UE_LOG(LogTemp, Warning, TEXT("Helper %s pushed player %s after actual retreat capsule contact."), *HelperName, *Player->GetName());
	}
}

void AHelperRearGuardCharacter::ResetVisionDirectionChangeTracking()
{
	LastRecordedGuardViewDirection = FVector::ZeroVector;
	VisionDirectionChangeTimes.Reset();
}

bool AHelperRearGuardCharacter::RefreshGuardedPlayer()
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		GuardedPlayer.Reset();
		LastPlayerMovementDirection = FVector::ZeroVector;
		CurrentGuardViewDirection = FVector::ZeroVector;
		return false;
	}

	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	if (!IsValid(PlayerPawn))
	{
		GuardedPlayer.Reset();
		LastPlayerMovementDirection = FVector::ZeroVector;
		CurrentGuardViewDirection = FVector::ZeroVector;
		return false;
	}

	if (GuardedPlayer.Get() != PlayerPawn)
	{
		LastPlayerMovementDirection = FVector::ZeroVector;
		CurrentGuardViewDirection = FVector::ZeroVector;
		bFollowDistanceLocked = false;
		LockedRetreatTarget = FVector::ZeroVector;
		ResetVisionDirectionChangeTracking();
	}

	GuardedPlayer = PlayerPawn;
	return true;
}

bool AHelperRearGuardCharacter::GetPlayerMovementDirection(FVector& OutMovementDirection) const
{
	if (!GuardedPlayer.IsValid())
	{
		return false;
	}

	FVector CurrentMovementDirection = GuardedPlayer->GetVelocity();
	CurrentMovementDirection.Z = 0.0f;
	if (!CurrentMovementDirection.IsNearlyZero())
	{
		OutMovementDirection = CurrentMovementDirection.GetSafeNormal();
		return true;
	}

	if (!LastPlayerMovementDirection.IsNearlyZero())
	{
		OutMovementDirection = LastPlayerMovementDirection.GetSafeNormal();
		return true;
	}

	return false;
}

void AHelperRearGuardCharacter::UpdateLastPlayerMovementDirection()
{
	if (!GuardedPlayer.IsValid())
	{
		return;
	}

	FVector CurrentMovementDirection = GuardedPlayer->GetVelocity();
	CurrentMovementDirection.Z = 0.0f;
	if (!CurrentMovementDirection.IsNearlyZero())
	{
		LastPlayerMovementDirection = CurrentMovementDirection.GetSafeNormal();
	}
}

void AHelperRearGuardCharacter::UpdatePartnerMetrics(const float DeltaTime)
{
	UWorld* World = GetWorld();
	APlayerCharacter* Player = Cast<APlayerCharacter>(GuardedPlayer.Get());
	// 자동 테스트(비교 시뮬레이션 제외)와 에디터 미리보기 월드는 기록하지 않는다.
	if (bPartnerMetricsWritten || (GIsAutomationTesting && !bPartnerMetricsBotRun) || !IsValid(World) ||
		!World->IsGameWorld() || !IsValid(Player))
	{
		return;
	}
	if (!PartnerMetrics.IsStarted())
	{
		PartnerMetrics.Begin(PartnerMode, Player->GetRemainingDeathCount());
		PartnerMetricsPendingSeconds = 0.0f;
	}
	// 매 틱 확인해야 게임 오버로 끝나는 마지막 포획과, 체크포인트에서 다시 채워지기 전의 손실을 놓치지 않는다.
	PartnerMetrics.NoteDeathCount(Player->GetRemainingDeathCount());
	if (Player->HasSinglePlayerResult() || Player->IsGameOver())
	{
		FinishPartnerMetrics(Player->HasEscapedSinglePlayer() ? TEXT("Escaped") : TEXT("Caught"));
		return;
	}

	// 매 틱 시야 검사를 하지 않도록 약 0.1초 모아서 한 번 잰다.
	PartnerMetricsPendingSeconds += FMath::Max(0.0f, DeltaTime);
	if (PartnerMetricsPendingSeconds < 0.1f)
	{
		return;
	}
	FHelperPartnerSample Sample;
	Sample.DeltaSeconds = PartnerMetricsPendingSeconds;
	Sample.Mode = PartnerMode;
	PartnerMetricsPendingSeconds = 0.0f;

	// 사각지대: 플레이어가 보고 있지 않은(그래서 움직일 수 있는) 가까운 마네킹, 그리고 그것을 파트너 시야가 멈춰 두는지.
	const FVector PlayerLocation = Player->GetActorLocation();
	TArray<AMannequinAICharacter*> NearMannequins;
	if (auto* Coordinator = World->GetSubsystem<UMannequinTrackingCoordinator>()) Coordinator->GetMannequinsNear(PlayerLocation, BlindThreatRadius, NearMannequins);
	for (const AMannequinAICharacter* Mannequin : NearMannequins)
	{
		if (Mannequin->IsObservedByPlayer())
		{
			continue;
		}
		const FVector Offset = Mannequin->GetActorLocation() - PlayerLocation;
		// 높이가 3m 넘게 다르면 다른 층이라 지금 위협으로 보지 않는다.
		if (FMath::Abs(Offset.Z) > 300.0f || Offset.SizeSquared2D() > FMath::Square(BlindThreatRadius))
		{
			continue;
		}
		Sample.bBlindThreat = true;
		if (CanObserveActor(Mannequin))
		{
			Sample.bBlindThreatCovered = true;
			break;
		}
	}

	// 이탈: 거리와, 플레이어 눈에서 파트너까지 벽에 막히는지.
	Sample.PartnerDistance = FVector::Dist2D(GetActorLocation(), PlayerLocation);
	FCollisionObjectQueryParams Walls;
	Walls.AddObjectTypesToQuery(ECC_WorldStatic);
	Walls.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(HelperPartnerMetricsSight), false, this);
	TraceParams.AddIgnoredActor(Player);
	FHitResult Hit;
	Sample.bPartnerInLineOfSight = !World->LineTraceSingleByObjectType(
		Hit, Player->GetPawnViewLocation(), GetGuardViewOrigin(), Walls, TraceParams);

	// 뒤돌아봄: 플레이어 시선이 이동 방향(멈춰 있으면 마지막 이동 방향)에서 얼마나 돌아갔는지.
	FVector PlayerMovementDirection;
	const FVector LookDirection = Player->GetControlRotation().Vector().GetSafeNormal2D();
	if (GetPlayerMovementDirection(PlayerMovementDirection) && !LookDirection.IsNearlyZero())
	{
		Sample.LookAngleFromMovementDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
			FVector::DotProduct(LookDirection, PlayerMovementDirection.GetSafeNormal2D()), -1.0f, 1.0f)));
	}
	PartnerMetrics.AddSample(Sample);
}

void AHelperRearGuardCharacter::FinishPartnerMetrics(const TCHAR* Result)
{
	if (bPartnerMetricsWritten || !PartnerMetrics.IsStarted())
	{
		return;
	}
	bPartnerMetricsWritten = true;
	// 시작하자마자 끈 판(1초 미만)은 비교에 쓸 수 없어 남기지 않는다.
	if (PartnerMetrics.GetDurationSeconds() < 1.0)
	{
		return;
	}
	if (const APlayerCharacter* Player = Cast<APlayerCharacter>(GuardedPlayer.Get()); IsValid(Player))
	{
		PartnerMetrics.NoteDeathCount(Player->GetRemainingDeathCount());
	}
	const UWorld* World = GetWorld();
	const FString MapName = IsValid(World) ? UWorld::RemovePIEPrefix(World->GetMapName()) : FString(TEXT("Unknown"));
	const FString Row = PartnerMetrics.ToCsvRow(FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")), MapName,
		PartnerMode, Result);
	// 사람이 한 판과 봇 시뮬레이션 판은 섞이지 않게 다른 파일에 쓴다.
	const FString Path = FPaths::ProjectSavedDir() /
		(bPartnerMetricsBotRun ? TEXT("PartnerMetrics/PartnerMetricsBot.csv") : TEXT("PartnerMetrics/PartnerMetrics.csv"));
	if (FHelperPartnerMetrics::AppendRow(Path, Row))
	{
		UE_LOG(LogTemp, Log, TEXT("Partner metrics saved to %s: %s"), *Path, *Row);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("Partner metrics could not be written to %s."), *Path);
	}
}

void AHelperRearGuardCharacter::DrawGuardDebug() const
{
#if ENABLE_DRAW_DEBUG
	// Shipping에는 디버그 선이 없으므로 부채꼴 계산도 하지 않는다. 데디케이티드 서버도 그리지 않는다.
	if (!bDrawGuardDebug || GuardSightRadius <= 0.0f || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	FVector PlayerMovementDirection;
	if (!GetPlayerMovementDirection(PlayerMovementDirection))
	{
		return;
	}

	const FVector CoverageCenterDirection = -PlayerMovementDirection;
	FVector GuardViewDirection;
	if (!GetGuardViewDirection(GuardViewDirection))
	{
		return;
	}

	const FVector DrawOrigin = GetActorLocation() + FVector(0.0f, 0.0f, 10.0f);
	constexpr int32 ArcSegments = 20;
	const auto DrawSightArc = [World, DrawOrigin, this](const FVector& CenterDirection, const float HalfAngleDegrees, const FColor& Color, const float Thickness)
	{
		FVector PreviousPoint = FVector::ZeroVector;
		for (int32 SegmentIndex = 0; SegmentIndex <= ArcSegments; ++SegmentIndex)
		{
			const float Alpha = static_cast<float>(SegmentIndex) / static_cast<float>(ArcSegments);
			const FVector Direction = CenterDirection.RotateAngleAxis(
				FMath::Lerp(-HalfAngleDegrees, HalfAngleDegrees, Alpha), FVector::UpVector).GetSafeNormal2D();
			const FVector CurrentPoint = DrawOrigin + Direction * GuardSightRadius;

			if (SegmentIndex > 0)
			{
				DrawDebugLine(World, PreviousPoint, CurrentPoint, Color, false, 0.0f, 0, Thickness);
			}

			if (SegmentIndex == 0 || SegmentIndex == ArcSegments || SegmentIndex == ArcSegments / 2)
			{
				DrawDebugLine(World, DrawOrigin, CurrentPoint, Color, false, 0.0f, 0, Thickness);
			}

			PreviousPoint = CurrentPoint;
		}
	};

	// 하늘색 커버 범위(이동 반대쪽에서 시선이 돌 수 있는 범위)는 반응형에만 있다.
	if (PartnerMode == EHelperPartnerMode::Reactive)
	{
		DrawSightArc(CoverageCenterDirection, GetEffectiveGuardSearchHalfAngleDegrees(), FColor::Cyan, 1.5f);
	}
	DrawSightArc(GuardViewDirection, GetEffectiveGuardSightHalfAngleDegrees(), FColor::Yellow, 3.0f);
	DrawDebugLine(World, DrawOrigin, DrawOrigin + GuardViewDirection * GuardSightRadius, FColor::Green, false, 0.0f, 0, 4.0f);
	if (bFollowDistanceLocked)
	{
		DrawDebugLine(World, DrawOrigin, LockedRetreatTarget, FColor::Orange, false, 0.0f, 0, 3.0f);
	}
#endif
}
