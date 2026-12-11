#include "BTService_CombinedMannequinAI.h"

#include "AIController.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HelperRearGuardCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "MannequinAICharacter.h"
#include "MannequinTrackingCoordinator.h"
#include "NavigationSystem.h"
#include "PlayerCharacter.h"
#include "ProjectProject01TuningData.h"

namespace
{
	// 플레이어 또는 조력자의 시야로 마네킹이 정지했는지 표시한다.
	const FName ObservedKey(TEXT("PlayerLookingAtMannequin"));

	// 마네킹이 플레이어를 직접 볼 수 있는지 표시한다.
	const FName DirectSightKey(TEXT("MannequinCanSeePlayer"));

	// 직접 추격 중에만 설정하는 플레이어 액터 키다.
	const FName TargetActorKey(TEXT("TargetActor"));

	// 배회 중 유지하는 목적지 키다.
	const FName RoamingLocationKey(TEXT("RoamingLocation"));
	
	// 조사 브랜치의 현재 이동 목적지이다.
	const FName InvestigateLocationKey(TEXT("InvestigateLocation"));
	
	// 이 마네킹이 마지막으로 처리한 조사 목적지다.
	const FName HandledInvestigationLocationKey(TEXT("HandledInvestigationLocation"));
	
	// 바깥 범위로 전환할 때 한 번만 이동할 고정 목적지다.
	const FName PendingMoveLocationKey(TEXT("PendingMoveLocation"));
}

UBTService_CombinedMannequinAI::UBTService_CombinedMannequinAI()
{
	NodeName = TEXT("Combined Mannequin AI");
	bCreateNodeInstance = true;
	Interval = 0.0f;
	RandomDeviation = 0.0f;
}

void UBTService_CombinedMannequinAI::TickNode(
	UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	// 현재 트리를 실행하는 AI 컨트롤러다.
	AAIController* Controller = OwnerComp.GetAIOwner();
	if (!IsValid(Controller))
	{
		return;
	}

	// 서비스가 제어하는 마네킹이다.
	AMannequinAICharacter* Mannequin = Cast<AMannequinAICharacter>(Controller->GetPawn());

	// 현재 마네킹의 시야와 이동 목표를 저장한다.
	UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();

	// 마네킹과 로컬 플레이어가 속한 월드다.
	UWorld* World = Controller->GetWorld();

	if (!IsValid(Mannequin) || !IsValid(Blackboard) || !IsValid(World) ||
		World->GetNetMode() != NM_Standalone)
	{
		return;
	}

	// 로컬 플레이어가 조종하는 생존자다.
	APlayerCharacter* Player = Cast<APlayerCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
	if (!IsValid(Player))
	{
		Controller->StopMovement();
		Mannequin->SetObservedByPlayer(false);
		Mannequin->SetPlayerDirectlyVisible(false);
		Mannequin->SetFrozen(true);
		Blackboard->SetValueAsBool(ObservedKey, false);
		Blackboard->SetValueAsBool(DirectSightKey, false);
		Blackboard->ClearValue(TargetActorKey);
		Blackboard->ClearValue(RoamingLocationKey);
		Blackboard->ClearValue(InvestigateLocationKey);
		Blackboard->ClearValue(HandledInvestigationLocationKey);
		Blackboard->ClearValue(PendingMoveLocationKey);
		
		ActiveRangeRegion = ECombinedMannequinRangeRegion::Unknown;
		
		return;
	}

	// 양방향 시야 트레이스에서 제외할 마네킹 목록이다.
	TArray<AActor*> AllMannequins;
	UGameplayStatics::GetAllActorsOfClass(World, AMannequinAICharacter::StaticClass(), AllMannequins);

	// 조력자를 제외하고 플레이어가 직접 이 마네킹을 보는지 나타낸다.
	bool bObservedByPlayer = false;

	// 플레이어 또는 조력자가 이 마네킹을 보는지 나타낸다.
	const bool bObserved = IsObservedByPlayerOrHelper(*Player, *Mannequin, AllMannequins, bObservedByPlayer);

	// 이 마네킹이 플레이어를 직접 보는지 나타낸다.
	const bool bDirectSight = CanMannequinSeePlayer(*Mannequin, *Player, AllMannequins);

	Mannequin->SetObservedByPlayer(bObservedByPlayer);
	Mannequin->SetPlayerDirectlyVisible(bDirectSight);
	Mannequin->SetFrozen(bObserved);
	Blackboard->SetValueAsBool(ObservedKey, bObserved);
	Blackboard->SetValueAsBool(DirectSightKey, bDirectSight);

	if (bObserved)
	{
		Controller->StopMovement();
		Blackboard->ClearValue(TargetActorKey);
		Blackboard->ClearValue(RoamingLocationKey);
		Blackboard->ClearValue(InvestigateLocationKey);
		Blackboard->ClearValue(PendingMoveLocationKey);
		ActiveRangeRegion = ECombinedMannequinRangeRegion::Unknown;
		
		return;
	}

	// 기존 범위형의 반경 튜닝을 제공하는 월드 서브시스템이다.
	const UProjectProject01TuningSubsystem* Tuning = World->GetSubsystem<UProjectProject01TuningSubsystem>();

	// 현재 적용 중인 마네킹 튜닝 행이다.
	FMannequinAITuningRow ActiveTuning;

	// 현재 튜닝 행을 사용할 수 있는지 나타낸다.
	const bool bHasActiveTuning = IsValid(Tuning) && Tuning->GetMannequinTuning(ActiveTuning);

	// 플레이어 중심 내부원의 반경이다.
	const float InnerRadius = FMath::Max(
		0.0f, bHasActiveTuning ? ActiveTuning.DirectChaseRadius : Player->GetDirectChaseRadius());

	// 플레이어 중심 외부원의 반경이다.
	const float OuterRadius = FMath::Max(
		InnerRadius, bHasActiveTuning ? ActiveTuning.RoamingOuterRadius : Player->GetRoamingOuterRadius());

	// 플레이어에서 마네킹까지의 위치 차이다.
	const FVector Offset = Mannequin->GetActorLocation() - Player->GetActorLocation();

	// 반경 판정에 사용하는 수평 거리의 제곱이다.
	const double DistanceSquared = Offset.SizeSquared2D();

	// 마네킹이 내부원 안에 있는지 나타낸다.
	const bool bInInnerRange = DistanceSquared <= FMath::Square(static_cast<double>(InnerRadius));

	// 마네킹이 내·외부원 사이에 있는지 나타낸다.
	const bool bInMiddleRange =
		!bInInnerRange && DistanceSquared <= FMath::Square(static_cast<double>(OuterRadius));

	// 플레이어의 이동 방향을 기준으로 하는 추격 부채꼴의 반경이다.
	const float SectorRadius = FMath::Max(0.0f, Player->GetDirectChaseSectorRadius());

	// 추격 부채꼴 안에 들어오는 데 필요한 최소 내적이다.
	const double SectorMinimumDot = FMath::Cos(
		FMath::DegreesToRadians(Player->GetDirectChaseHalfAngleDegrees()));

	// 마네킹이 중간 범위의 직접 추격 부채꼴에 있는지 나타낸다.
	const bool bInChaseSector =
		bInMiddleRange &&
		DistanceSquared <= FMath::Square(static_cast<double>(SectorRadius)) &&
		FVector::DotProduct(Player->GetAIMovementDirection(), Offset.GetSafeNormal2D()) >= SectorMinimumDot;
	
	// 이번 틱에 실제로 감지한 범위다.
	ECombinedMannequinRangeRegion DetectedRangeRegion = ECombinedMannequinRangeRegion::Outside;
	
	if (bInInnerRange)
	{
		DetectedRangeRegion = ECombinedMannequinRangeRegion::Inner;
	}
	else if (bInChaseSector)
	{
		DetectedRangeRegion = ECombinedMannequinRangeRegion::MiddleChase;
	}
	else if (bInMiddleRange)
	{
		DetectedRangeRegion = ECombinedMannequinRangeRegion::MiddleRoaming;
	}
	
	// 이전에 적용한 범위보다 안쪽으로 들어왔는지 나타낸다.
	const bool bMovedInward = 
		ActiveRangeRegion != ECombinedMannequinRangeRegion::Unknown && 
			DetectedRangeRegion > ActiveRangeRegion;
	
	if (DetectedRangeRegion == ActiveRangeRegion && Blackboard->IsVectorValueSet(PendingMoveLocationKey))
	{
		Blackboard->ClearValue(PendingMoveLocationKey);
	}
	
	if (bMovedInward)
	{
		Blackboard->ClearValue(RoamingLocationKey);
		Blackboard->ClearValue(PendingMoveLocationKey);
		ActiveRangeRegion = DetectedRangeRegion;
	}
	else if (ActiveRangeRegion == ECombinedMannequinRangeRegion::Unknown)
	{
		ActiveRangeRegion = DetectedRangeRegion;
	}
	
	// 직접 추격 구역에서 비추격 구역으로 바깥쪽 전환이 발생했는지 나타낸다.
	const bool bLeftDirectChaseRegion =
		DetectedRangeRegion < ActiveRangeRegion &&
		IsDirectChaseRegion(ActiveRangeRegion) &&
		!IsDirectChaseRegion(DetectedRangeRegion);
	
	// 직전 틱까지 현재 플레이어를 액터 대상으로 추격 중이었는지 나타낸다.
	const bool bWasChasingPlayer = 
		Blackboard->GetValueAsObject(TargetActorKey) == Player;

	if (bDirectSight && (bInInnerRange || bInChaseSector))
	{
		ActiveRangeRegion = DetectedRangeRegion;
		LastDirectChaseLocation = Player->GetActorLocation();
		
		Blackboard->SetValueAsObject(TargetActorKey, Player);
		Blackboard->ClearValue(RoamingLocationKey);
		Blackboard->ClearValue(InvestigateLocationKey);
		Blackboard->ClearValue(PendingMoveLocationKey);
		
		return;
	}

	Blackboard->ClearValue(TargetActorKey);
	
	// 이번 틱에 사용할 수 있는 공유 조사 위치다.
	FVector SharedLocation = FVector::ZeroVector;
	
	if (TryGetSharedInvestigationLocation(*Mannequin, SharedLocation))
	{
		// 두 조사 위치를 같은 지점으로 볼 거리의 제곱이다.
		const double ToleranceSquared = FMath::Square(static_cast<double>(InvestigationLocationTolerance));
		
		// 현재 단서가 마지막으로 처리한 조사 위치와 같은지 나타낸다.
		const bool bAlreadyHandled =
		Blackboard->IsVectorValueSet(HandledInvestigationLocationKey) &&
		FVector::DistSquared(
			SharedLocation,
			Blackboard->GetValueAsVector(HandledInvestigationLocationKey)) <= ToleranceSquared;
		
		if (!bAlreadyHandled)
		{
			// 기존 조사 목표를 바꿀 만큼 새 위치가 달라졌는지 나타낸다.
			const bool bShouldUpdateGoal = 
				!Blackboard->IsVectorValueSet(InvestigateLocationKey) ||
				FVector::DistSquared(
					SharedLocation,
					Blackboard->GetValueAsVector(InvestigateLocationKey)) > ToleranceSquared;

			if (bShouldUpdateGoal)
			{
				Blackboard->SetValueAsVector(InvestigateLocationKey, SharedLocation);
			}
			
			Blackboard->ClearValue(RoamingLocationKey);
			Blackboard->ClearValue(PendingMoveLocationKey);
			ActiveRangeRegion = DetectedRangeRegion;
			
			return;
		}
	}
	else
	{
		Blackboard->ClearValue(HandledInvestigationLocationKey);
	}
	
	Blackboard->ClearValue(InvestigateLocationKey);
	
	// 범위 전환 이동을 유지할 수 있는 높이 차인지 나타낸다.
	const bool bWithinRangeMovementHeight = 
		FMath::Abs(Offset.Z) <= MannequinSightMaximumHeightDifference;
	
	if (!bWithinRangeMovementHeight)
	{
		Blackboard->ClearValue(PendingMoveLocationKey);
		Blackboard->ClearValue(RoamingLocationKey);
		ActiveRangeRegion = DetectedRangeRegion;
		
		return;
	}
	
	if (Blackboard->IsVectorValueSet(PendingMoveLocationKey))
	{
		return;
	}
	
	if (bLeftDirectChaseRegion && bWasChasingPlayer)
	{
		Blackboard->ClearValue(RoamingLocationKey);
		Blackboard->SetValueAsVector(PendingMoveLocationKey, LastDirectChaseLocation);
		return;
	}
	
	if (DetectedRangeRegion < ActiveRangeRegion && Blackboard->IsVectorValueSet(RoamingLocationKey))
	{
		return;
	}
	
	ActiveRangeRegion = DetectedRangeRegion;
	
	if (!bInMiddleRange || FMath::Abs(Offset.Z) > MannequinSightMaximumHeightDifference)
	{
		Blackboard->ClearValue(RoamingLocationKey);
		return;
	}

	if (Blackboard->IsVectorValueSet(RoamingLocationKey) || World->GetTimeSeconds() < NextRoamingQueryTime)
	{
		return;
	}

	NextRoamingQueryTime = World->GetTimeSeconds() + 0.5;

	// 마네킹 주변에서 도달 가능한 지점을 조회하는 내비게이션 시스템이다.
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

	// 탐색에 성공하면 배회 목적지를 담는 내비게이션 위치다.
	FNavLocation Destination;
	if (IsValid(Navigation) &&
		Navigation->GetRandomReachablePointInRadius(Mannequin->GetActorLocation(), RoamingSearchRadius, Destination))
	{
		Blackboard->SetValueAsVector(RoamingLocationKey, Destination.Location);
	}
}

bool UBTService_CombinedMannequinAI::TryGetSharedInvestigationLocation(const AMannequinAICharacter& Mannequin, FVector& OutLocation) const
{
	// 수신 마네킹이 속한 게임 월드다.
    UWorld* World = Mannequin.GetWorld();
    if (!IsValid(World))
    {
        return false;
    }

    // 기존 정보 공유형 마네킹의 관측을 저장하는 월드 서브시스템이다.
    const UMannequinTrackingCoordinator* Coordinator =
        World->GetSubsystem<UMannequinTrackingCoordinator>();

    // 원본 관측 위치, 관측 시각과 출처를 담는다.
    FMannequinSharedTrackingInformation SharedInformation;
    if (!IsValid(Coordinator) ||
        !Coordinator->TryGetLastKnownInformation(SharedInformation))
    {
        return false;
    }

    // 이 관측을 제공한 마네킹이다.
    const AMannequinAICharacter* Source = SharedInformation.SourceMannequin.Get();
    if (!IsValid(Source) || Source == &Mannequin)
    {
        return false;
    }

    // 플레이어가 실제로 관측된 시점부터 흐른 시간이다.
    const double ObservationAge =
        World->GetTimeSeconds() - SharedInformation.ObservationTime;

    if (ObservationAge < 0.0 || ObservationAge >= SharedReportMaxAge)
    {
        return false;
    }

    // 단서를 받는 마네킹의 현재 위치다.
    const FVector ReceiverLocation = Mannequin.GetActorLocation();

    // 수신 마네킹에서 관측 마네킹까지의 위치 차이다.
    const FVector SourceOffset = Source->GetActorLocation() - ReceiverLocation;

    if (SourceOffset.SizeSquared2D() >
            FMath::Square(static_cast<double>(SharedReportRadius)) ||
        FMath::Abs(SourceOffset.Z) > MannequinSightMaximumHeightDifference ||
        FMath::Abs(SharedInformation.PlayerLocation.Z - ReceiverLocation.Z) >
            MannequinSightMaximumHeightDifference)
    {
        return false;
    }

    // 관측 위치를 NavMesh에 보정하는 내비게이션 시스템이다.
    UNavigationSystemV1* Navigation =
        FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

    // 관측 좌표 주변에서 NavMesh를 찾을 탐색 범위다.
    const FVector ProjectionExtent(100.0, 100.0, 100.0);

    // NavMesh 위로 보정된 조사 목적지다.
    FNavLocation ProjectedLocation;

    if (!IsValid(Navigation) ||
        !Navigation->ProjectPointToNavigation(
            SharedInformation.PlayerLocation, ProjectedLocation, ProjectionExtent) ||
        FMath::Abs(ProjectedLocation.Location.Z - ReceiverLocation.Z) >
            MannequinSightMaximumHeightDifference)
    {
        return false;
    }

    OutLocation = ProjectedLocation.Location;
    return true;
}

bool UBTService_CombinedMannequinAI::IsObservedByPlayerOrHelper(const APlayerCharacter& Player, AMannequinAICharacter& CurrentMannequin, const TArray<AActor*>& AllMannequins, bool& bOutObservedByPlayer) const
{
	bOutObservedByPlayer = false;

	APlayerController* PlayerController = Cast<APlayerController>(Player.GetController());
	if (!IsValid(PlayerController))
	{
		return false;
	}

	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	PlayerController->GetPlayerViewPoint(CameraLocation, CameraRotation);

	if (CameraLocation.ContainsNaN() || CameraRotation.ContainsNaN())
	{
		return false;
	}

	APlayerCameraManager* CameraManager = PlayerController->PlayerCameraManager;
	const float CameraFOVDegrees = IsValid(CameraManager) ? CameraManager->GetFOVAngle() : 90.0f;
	const float ExpandedHalfFOVDegrees = FMath::Max(0.0f, CameraFOVDegrees * 0.5f * 1.15f);
	const float ViewConeMinimumDot = FMath::Cos(FMath::DegreesToRadians(ExpandedHalfFOVDegrees));
	const FVector CameraForward = CameraRotation.Vector().GetSafeNormal();

	UCapsuleComponent* MannequinCapsule = CurrentMannequin.GetCapsuleComponent();
	if (!IsValid(MannequinCapsule))
	{
		return false;
	}

	USkeletalMeshComponent* MannequinMesh = CurrentMannequin.GetMesh();
	if (!IsValid(MannequinMesh))
	{
		return false;
	}

	const FVector CapsuleCenter = MannequinCapsule->GetComponentLocation();
	const float HalfHeight = MannequinCapsule->GetScaledCapsuleHalfHeight();
	const float Radius = MannequinCapsule->GetScaledCapsuleRadius();
	const float DetectionMargin = 30.0f;
	const float DetectionRadius = Radius + DetectionMargin;
	const float DetectionHalfHeight = HalfHeight + DetectionMargin;
	const FVector Up = MannequinCapsule->GetUpVector();
	const FVector Right = MannequinCapsule->GetRightVector();
	const FVector Forward = MannequinCapsule->GetForwardVector();

	const FName BoneNames[] =
	{
		TEXT("head"),
		TEXT("pelvis"),
		TEXT("hand_l"),
		TEXT("hand_r"),
		TEXT("foot_l"),
		TEXT("foot_r"),
	};

	TArray<FVector> Points;
	Points.Add(CapsuleCenter);
	Points.Add(CapsuleCenter - Up);
	Points.Add(CapsuleCenter + Up);
	Points.Add(CapsuleCenter - Right * Radius);
	Points.Add(CapsuleCenter + Right * Radius);
	Points.Add(CapsuleCenter - Forward * Radius);
	Points.Add(CapsuleCenter + Forward * Radius);

	for (const FName& BoneName : BoneNames)
	{
		if (MannequinMesh->GetBoneIndex(BoneName) != INDEX_NONE)
		{
			Points.Add(MannequinMesh->GetBoneLocation(BoneName));
		}
	}

	bool bInScreen = false;

	FCollisionQueryParams BodyQueryParams;
	BodyQueryParams.AddIgnoredActor(&Player);
	for (AActor* OtherMannequin : AllMannequins)
	{
		if (OtherMannequin != &CurrentMannequin)
		{
			BodyQueryParams.AddIgnoredActor(OtherMannequin);
		}
	}

	for (const FVector& Point : Points)
	{
		const FVector CameraToPoint = (Point - CameraLocation).GetSafeNormal();
		if (CameraToPoint.IsNearlyZero() || FVector::DotProduct(CameraForward, CameraToPoint) < ViewConeMinimumDot)
		{
			continue;
		}

		FHitResult HitResult;
		const bool bHit = GetWorld()->LineTraceSingleByChannel(HitResult, CameraLocation, Point, ECC_GameTraceChannel1, BodyQueryParams);
		if (bHit && HitResult.GetActor() == &CurrentMannequin)
		{
			bInScreen = true;
			break;
		}
	}

	if (!bInScreen)
	{
		TArray<FVector> GuardPoints;
		const FVector GuardDirections[] =
		{
			Right, -Right, Forward, -Forward,
			(Right + Forward).GetSafeNormal(),
			(Right - Forward).GetSafeNormal(),
			(-Right + Forward).GetSafeNormal(),
			(-Right - Forward).GetSafeNormal()
		};
		const float CylinderHalfHeight = FMath::Max(HalfHeight - Radius, 0.0f);
		const float GuardHeights[] = { -CylinderHalfHeight, 0.0f, CylinderHalfHeight };

		for (const float Height : GuardHeights)
		{
			for (const FVector& Direction : GuardDirections)
			{
				GuardPoints.Add(CapsuleCenter + Up * Height + Direction * DetectionRadius);
			}
		}

		GuardPoints.Add(CapsuleCenter + Up * DetectionHalfHeight);
		GuardPoints.Add(CapsuleCenter - Up * DetectionHalfHeight);

		for (const FName& BoneName : BoneNames)
		{
			if (MannequinMesh->GetBoneIndex(BoneName) != INDEX_NONE)
			{
				const FVector BoneLocation = MannequinMesh->GetBoneLocation(BoneName);
				GuardPoints.Add(BoneLocation + Right * DetectionMargin);
				GuardPoints.Add(BoneLocation - Right * DetectionMargin);
				GuardPoints.Add(BoneLocation + Forward * DetectionMargin);
				GuardPoints.Add(BoneLocation - Forward * DetectionMargin);
			}
		}

		FCollisionQueryParams GuardQueryParams;
		GuardQueryParams.AddIgnoredActor(&Player);
		GuardQueryParams.AddIgnoredActor(&CurrentMannequin);
		for (AActor* OtherMannequin : AllMannequins)
		{
			if (OtherMannequin != &CurrentMannequin)
			{
				GuardQueryParams.AddIgnoredActor(OtherMannequin);
			}
		}

		for (const FVector& GuardPoint : GuardPoints)
		{
			const FVector CameraToGuardPoint = (GuardPoint - CameraLocation).GetSafeNormal();
			if (CameraToGuardPoint.IsNearlyZero() || FVector::DotProduct(CameraForward, CameraToGuardPoint) < ViewConeMinimumDot)
			{
				continue;
			}

			FHitResult GuardHit;
			const bool bGuardBlocked = GetWorld()->LineTraceSingleByChannel(GuardHit, CameraLocation, GuardPoint, ECC_GameTraceChannel1, GuardQueryParams);
			if (!bGuardBlocked)
			{
				bInScreen = true;
				break;
			}
		}
	}

	AHelperRearGuardCharacter* HelperRearGuard = Cast<AHelperRearGuardCharacter>(UGameplayStatics::GetActorOfClass(GetWorld(), AHelperRearGuardCharacter::StaticClass()));
	const bool bInHelperRearGuardSight = IsValid(HelperRearGuard) && HelperRearGuard->CanObserveActor(&CurrentMannequin);

	bOutObservedByPlayer = bInScreen;

	return bInScreen || bInHelperRearGuardSight;
}

bool UBTService_CombinedMannequinAI::CanMannequinSeePlayer(const AMannequinAICharacter& CurrentMannequin, const APlayerCharacter& Player, const TArray<AActor*>& AllMannequins) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	const FVector MannequinLocation = CurrentMannequin.GetActorLocation();
	const FVector PlayerLocation = Player.GetActorLocation();
	const float HeightDifference = FMath::Abs(MannequinLocation.Z - PlayerLocation.Z);

	if (HeightDifference > MannequinSightMaximumHeightDifference)
	{
		return false;
	}

	const FVector MannequinToPlayer = PlayerLocation - MannequinLocation;
	const double SightRadiusSquared = FMath::Square(static_cast<double>(MannequinSightRadius));

	if (MannequinToPlayer.SizeSquared2D() > SightRadiusSquared)
	{
		return false;
	}

	const FVector MannequinForward = CurrentMannequin.GetActorForwardVector().GetSafeNormal2D();
	const FVector DirectionToPlayer = MannequinToPlayer.GetSafeNormal2D();

	if (!DirectionToPlayer.IsNearlyZero())
	{
		const float SightMinimumDot = FMath::Cos(FMath::DegreesToRadians(MannequinSightHalfAngle));
		const float SightDirectionDot = FVector::DotProduct(MannequinForward, DirectionToPlayer);

		if (SightDirectionDot < SightMinimumDot)
		{
			return false;
		}
	}

	FVector TraceStart = MannequinLocation;

	const USkeletalMeshComponent* MannequinMesh = CurrentMannequin.GetMesh();
	if (IsValid(MannequinMesh) && MannequinMesh->GetBoneIndex(TEXT("head")) != INDEX_NONE)
	{
		TraceStart = MannequinMesh->GetBoneLocation(TEXT("head"));
	}

	FVector TraceEnd = PlayerLocation;

	const UCapsuleComponent* PlayerCapsule = Player.GetCapsuleComponent();
	if (IsValid(PlayerCapsule))
	{
		TraceEnd = PlayerCapsule->GetComponentLocation();
	}

	FHitResult HitResult;
	FCollisionQueryParams QueryParams;

	QueryParams.AddIgnoredActor(&CurrentMannequin);

	for (AActor* OtherMannequin : AllMannequins)
	{
		if (OtherMannequin != &CurrentMannequin)
		{
			QueryParams.AddIgnoredActor(OtherMannequin);
		}
	}

	const bool bHit = World->LineTraceSingleByChannel(
		HitResult,
		TraceStart,
		TraceEnd,
		ECC_GameTraceChannel1,
		QueryParams
		);

	return bHit && HitResult.GetActor() == &Player;
}

bool UBTService_CombinedMannequinAI::IsDirectChaseRegion(ECombinedMannequinRangeRegion Region)
{
	return Region == ECombinedMannequinRangeRegion::Inner || Region == ECombinedMannequinRangeRegion::MiddleChase;
}