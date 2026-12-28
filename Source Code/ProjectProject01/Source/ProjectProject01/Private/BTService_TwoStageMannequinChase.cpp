// Fill out your copyright notice in the Description page of Project Settings.


#include "BTService_TwoStageMannequinChase.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"

#include "HelperRearGuardCharacter.h"
#include "MannequinAICharacter.h"
#include "ProjectMannequinSight.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MannequinTrackingCoordinator.h"
#include "PlayerCharacter.h"
#include "ProjectAdaptiveBotPolicy.h"

namespace
{
	/** 몸 바깥으로 이만큼(cm) 떨어진 곳이 보여도 보는 것으로 친다. */
	constexpr float GazeDetectionMargin = 30.0f;
}

namespace
{
	/** Same points as IsObservedByPlayer, every line asked, answers kept per group: 0 capsule, 1 bones, 2 ring even, 3 ring odd, 4 ends, 5 bone margins. */
	struct FGazeStudy
	{
		int64 Checks = 0, InCone = 0, Seen = 0, Lines = 0;
		int64 Still = 0, StillChanged = 0;                        // reuse the last answer
		int64 Skipped = 0, LateFrames = 0, LateStarts = 0;        // hidden bodies every second frame
		int64 NoMargins = 0, NoOddRing = 0, NoBones = 0, CapsuleRing = 0; // answers lost with fewer lines
		int64 LinesMargins = 0, LinesOdd = 0, LinesBones = 0;
		double Reported = 0;
		struct FLast { FVector Camera, Forward, Body; FQuat Turn; bool bAnswer = false, bHalf = false, bValid = false; };
		TMap<FObjectKey, FLast> Last;

		void Ask(const UWorld& World, const APlayerCharacter& Player, AMannequinAICharacter& Body, const FMannequinObservationFrame& Frame, const bool bMayBeSeen)
		{
			++Checks;
			bool Group[6] = {};
			const UCapsuleComponent& Capsule = *Body.GetCapsuleComponent();
			const USkeletalMeshComponent& Mesh = *Body.GetMesh();
			const FVector Center = Capsule.GetComponentLocation(), Up = Capsule.GetUpVector(), Right = Capsule.GetRightVector(), Forward = Capsule.GetForwardVector();
			const float Half = Capsule.GetScaledCapsuleHalfHeight(), Radius = Capsule.GetScaledCapsuleRadius(), Wide = Radius + GazeDetectionMargin;
			if (bMayBeSeen)
			{
				++InCone;
				FCollisionQueryParams Params; Params.AddIgnoredActor(&Player);
				const auto InView = [&](const FVector& Point)
				{
					const FVector To = (Point - Frame.CameraLocation).GetSafeNormal();
					return !To.IsNearlyZero() && FVector::DotProduct(Frame.CameraForward, To) >= Frame.ViewConeMinimumDot;
				};
				const auto Reach = [&](const FVector& Point, const int32 At)
				{
					if (!InView(Point)) return;
					++Lines; if (At == 1) ++LinesBones;
					if (ProjectMannequinSight::ReachesMannequin(World, Frame.CameraLocation, Point, Body, Params)) Group[At] = true;
				};
				const auto Free = [&](const FVector& Point, const int32 At)
				{
					if (!InView(Point)) return;
					++Lines; if (At == 5) ++LinesMargins; if (At == 3) ++LinesOdd;
					FHitResult Hit;
					if (!ProjectMannequinSight::TracePastMannequins(World, Hit, Frame.CameraLocation, Point, Params)) Group[At] = true;
				};
				for (const FVector& Point : { Center, Center - Up, Center + Up, Center - Right * Radius, Center + Right * Radius, Center - Forward * Radius, Center + Forward * Radius }) Reach(Point, 0);
				const FVector Around[] = { Right, (Right + Forward).GetSafeNormal(), Forward, (-Right + Forward).GetSafeNormal(), -Right, (-Right - Forward).GetSafeNormal(), -Forward, (Right - Forward).GetSafeNormal() };
				const float Cylinder = FMath::Max(Half - Radius, 0.f);
				for (const float Height : { -Cylinder, 0.f, Cylinder }) for (int32 Index = 0; Index < 8; ++Index) Free(Center + Up * Height + Around[Index] * Wide, Index % 2 ? 3 : 2);
				Free(Center + Up * (Half + GazeDetectionMargin), 4); Free(Center - Up * (Half + GazeDetectionMargin), 4);
				for (const TCHAR* Name : { TEXT("head"), TEXT("pelvis"), TEXT("hand_l"), TEXT("hand_r"), TEXT("foot_l"), TEXT("foot_r") })
					if (Mesh.GetBoneIndex(Name) != INDEX_NONE)
					{
						const FVector Bone = Mesh.GetBoneLocation(Name);
						Reach(Bone, 1);
						for (const FVector& Side : { Right, -Right, Forward, -Forward }) Free(Bone + Side * GazeDetectionMargin, 5);
					}
			}
			const bool bAnswer = Group[0] || Group[1] || Group[2] || Group[3] || Group[4] || Group[5];
			Seen += bAnswer;
			NoMargins += bAnswer && !(Group[0] || Group[1] || Group[2] || Group[3] || Group[4]);
			NoOddRing += bAnswer && !(Group[0] || Group[1] || Group[2] || Group[4] || Group[5]);
			NoBones += bAnswer && !(Group[0] || Group[2] || Group[3] || Group[4]);
			CapsuleRing += bAnswer && !(Group[0] || Group[2] || Group[4]);
			FLast& Before = Last.FindOrAdd(FObjectKey(&Body));
			if (Before.bValid)
			{
				if (Before.Camera.Equals(Frame.CameraLocation, .001) && Before.Forward.Equals(Frame.CameraForward, .000001) && Before.Body.Equals(Center, .001) && Before.Turn.Equals(Capsule.GetComponentQuat(), .000001))
				{
					++Still; StillChanged += bAnswer != Before.bAnswer;
				}
				const bool bSkip = !Before.bHalf && bMayBeSeen && (GFrameCounter + Body.GetUniqueID()) % 2;
				Skipped += bSkip;
				const bool bHalfNow = bSkip ? false : bAnswer;
				if (bAnswer && !bHalfNow) { ++LateFrames; LateStarts += !Before.bAnswer; }
				Before.bHalf = bHalfNow;
			}
			else Before.bHalf = bAnswer;
			Before.Camera = Frame.CameraLocation; Before.Forward = Frame.CameraForward; Before.Body = Center; Before.Turn = Capsule.GetComponentQuat(); Before.bAnswer = bAnswer; Before.bValid = true;
			if (FPlatformTime::Seconds() - Reported > 5)
			{
				Reported = FPlatformTime::Seconds();
				UE_LOG(LogTemp, Display, TEXT("[GazeStudy] checks=%lld incone=%lld seen=%lld lines=%lld still=%lld stillchanged=%lld skipped=%lld lateframes=%lld latestarts=%lld nomargins=%lld nooddring=%lld nobones=%lld capsulering=%lld linesmargins=%lld linesodd=%lld linesbones=%lld"),
					Checks, InCone, Seen, Lines, Still, StillChanged, Skipped, LateFrames, LateStarts, NoMargins, NoOddRing, NoBones, CapsuleRing, LinesMargins, LinesOdd, LinesBones);
			}
		}
	};
}

UBTService_TwoStageMannequinChase::UBTService_TwoStageMannequinChase()
{
	NodeName = TEXT("Four Tier Mannequin Tracking");
	
	// 각 마네킹이 독립된 서비스 상태를 갖도록 한다.
	bCreateNodeInstance = true;
	
	// 플레이어 시야에 들어온 프레임에 바로 정지하도록 매 프레임 검사한다.
	Interval = 0.0f;
	RandomDeviation = 0.0f;
}

void UBTService_TwoStageMannequinChase::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_MannChainDecision);
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* AIController = OwnerComp.GetAIOwner();
	if (!IsValid(AIController))
	{
		return;
	}

	AMannequinAICharacter* CurrentMannequin = Cast<AMannequinAICharacter>(AIController->GetPawn());
	if (!IsValid(CurrentMannequin))
	{
		return;
	}

	UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
	if (!IsValid(Blackboard))
	{
		return;
	}

	UMannequinTrackingCoordinator* TrackingCoordinator = GetWorld()->GetSubsystem<UMannequinTrackingCoordinator>();
	
	// 중앙 관리자를 사용할 수 없을 때는 현재 서비스에서 직접 계산한다.
	FMannequinObservationFrame LocalObservationFrame;
	
	if (!IsValid(TrackingCoordinator))
	{
		LocalObservationFrame.Update(*GetWorld());
	}
	
	const FMannequinObservationFrame& ObservationFrame = IsValid(TrackingCoordinator) ? TrackingCoordinator->GetObservationFrame() : LocalObservationFrame;
	
	APlayerCharacter* Player = ObservationFrame.Player.Get();
	
	// 플레이어가 없으면 모든 추적 상태를 제거한다.
	if (!IsValid(Player))
	{
		AIController->StopMovement();
		CurrentMannequin->SetFrozen(true);
		
		CurrentMannequin->SetObservedByPlayer(false);
		CurrentMannequin->SetPlayerDirectlyVisible(false);
		CurrentMannequin->ClearPlayerObservation();
		CurrentMannequin->ClearRoamingDistributionAssignment();
		CurrentMannequin->SetTrackingTier(ETwoStageMannequinTier::Roaming);
		
		ResetTrackingLocationStabilization();
		
		Blackboard->SetValueAsBool(TEXT("PlayerLookingAtMannequin"), false);
		Blackboard->SetValueAsBool(TEXT("MannequinCanSeePlayer"), false);
		Blackboard->ClearValue(TEXT("TargetActor"));
		Blackboard->ClearValue(TEXT("TrackingLocation"));
		Blackboard->ClearValue(TEXT("RoamingLocation"));
		Blackboard->SetValueAsInt(TEXT("ChaseTier"),static_cast<int32>(ETwoStageMannequinTier::Roaming));
		Blackboard->SetValueAsInt(TEXT("TrackingEvidence"), static_cast<int32>(EMannequinTrackingEvidence::None));
		
		Blackboard->SetValueAsBool(TEXT("HasPlayerObservation"), false);
		Blackboard->SetValueAsFloat(TEXT("ObservationConfidence"), 0.0f);
		Blackboard->ClearValue(TEXT("LastSeenPlayerLocation"));
		Blackboard->ClearValue(TEXT("LastSeenPlayerVelocity"));

		return;
	}
	
	if (IsValid(TrackingCoordinator))
	{
		// 프레임당 한 번: 모든 마네킹의 몸에 시야 검사가 지나칠 표시를 확인한다(ProjectMannequinSight).
		TrackingCoordinator->GetMannequinActorsThisFrame();
	}

	const double CurrentTime = GetWorld()->GetTimeSeconds();
	
	if (FirstServiceTickTime < 0.0)
	{
		FirstServiceTickTime = CurrentTime;
	}
	
	const bool bWithinInitialCameraGracePeriod = CurrentTime - FirstServiceTickTime < static_cast<double>(InitialCameraGracePeriod);
	
	// 플레이어가 직접 보고 있는지 먼저 검사한다.
	const auto IsSeen = [&](AMannequinAICharacter& Mannequin) { return IsObservedByPlayer(*Player, Mannequin, ObservationFrame); };
	const bool bObservedByPlayer = !IsValid(TrackingCoordinator) ? IsSeen(*CurrentMannequin) : TrackingCoordinator->IsGazedThisFrame(*CurrentMannequin,
		[&](const AMannequinAICharacter& Mannequin)
		{
			return ObservationFrame.bHasValidCamera && IsValid(Mannequin.GetCapsuleComponent()) && IsValid(Mannequin.GetMesh()) &&
				MayOverlapPlayerViewCone(ObservationFrame, *Mannequin.GetCapsuleComponent(), *Mannequin.GetMesh(), GazeDetectionMargin);
		}, IsSeen);
	static const bool bCompare = FParse::Param(FCommandLine::Get(), TEXT("GazeCompare"));
	if (bCompare)
	{
		static int64 Checks = 0, Seen = 0, Different = 0; static double Reported = 0; static uint64 Frame = 0; static TMap<FObjectKey, FVector> Where; static int64 Moved = 0;
		if (Frame != GFrameCounter) { Frame = GFrameCounter; Where.Reset(); for (AActor* Each : TrackingCoordinator->GetMannequinActorsThisFrame()) Where.Add(FObjectKey(Each), Each->GetActorLocation()); }
		const bool bDirect = IsSeen(*CurrentMannequin);
		if (ObservationFrame.bHasValidCamera && IsValid(CurrentMannequin->GetCapsuleComponent()) && IsValid(CurrentMannequin->GetMesh()))
		{
			static FGazeStudy Study;
			Study.Ask(*GetWorld(), *Player, *CurrentMannequin, ObservationFrame, MayOverlapPlayerViewCone(ObservationFrame, *CurrentMannequin->GetCapsuleComponent(), *CurrentMannequin->GetMesh(), GazeDetectionMargin));
		}
		++Checks; Seen += bDirect; Different += bDirect != bObservedByPlayer;
		if (const FVector* At = Where.Find(FObjectKey(CurrentMannequin)); At && !At->Equals(CurrentMannequin->GetActorLocation(), .001)) ++Moved;
		if (bDirect != bObservedByPlayer) UE_LOG(LogTemp, Display, TEXT("[GazeCheck] different %s shared=%d direct=%d"), *CurrentMannequin->GetName(), bObservedByPlayer, bDirect);
		if (FPlatformTime::Seconds() - Reported > 5)
		{
			Reported = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Display, TEXT("[GazeCheck] checks=%lld seen=%lld different=%lld moved_before_asking=%lld"), Checks, Seen, Different, Moved);
		}
	}
	
	AHelperRearGuardCharacter* HelperRearGuard = ObservationFrame.HelperRearGuard.Get();
	
	// 플레이어가 이미 보고 있으면 조력자의 추가 시야 검사를 생략한다.
	const bool bActuallyObservedByPlayerOrHelper = bObservedByPlayer || (IsValid(HelperRearGuard) && HelperRearGuard->CanObserveActor(CurrentMannequin));
	
	const bool bObservedByPlayerOrHelper = bWithinInitialCameraGracePeriod || bActuallyObservedByPlayerOrHelper;
	
	// 2 차 단서에는 플레이어의 직접 시선만 사용한다.
	CurrentMannequin->SetObservedByPlayer(bObservedByPlayer);
	
	const bool bMannequinCanSeePlayer = CanMannequinSeePlayer(*CurrentMannequin, *Player);
	
	CurrentMannequin->SetPlayerDirectlyVisible(bMannequinCanSeePlayer);
	
	if (bMannequinCanSeePlayer)
	{
		CurrentMannequin->UpdatePlayerObservation(Player->GetActorLocation(), Player->GetVelocity(), CurrentTime);
	}
	else
	{
		CurrentMannequin->UpdatePlayerObservationConfidence(CurrentTime, ObservationLifetime);
	}

	Blackboard->SetValueAsBool(TEXT("PlayerLookingAtMannequin"), bObservedByPlayerOrHelper);
	Blackboard->SetValueAsBool(TEXT("MannequinCanSeePlayer"), bMannequinCanSeePlayer);
	
	const FMannequinPlayerObservation& Observation = CurrentMannequin->GetPlayerObservation();
	
	Blackboard->SetValueAsBool(TEXT("HasPlayerObservation"), Observation.bHasObservation);
	Blackboard->SetValueAsFloat(TEXT("ObservationConfidence"), Observation.Confidence);
	
	if (Observation.bHasObservation)
	{
		Blackboard->SetValueAsVector(TEXT("LastSeenPlayerLocation"), Observation.LastSeenLocation);
		Blackboard->SetValueAsVector(TEXT("LastSeenPlayerVelocity"), Observation.LastSeenVelocity);
	}
	else
	{
		Blackboard->ClearValue(TEXT("LastSeenPlayerLocation"));
		Blackboard->ClearValue(TEXT("LastSeenPlayerVelocity"));
	}

	ETwoStageMannequinTier Tier = DetermineChaseTier(*CurrentMannequin);
	CurrentMannequin->SetTrackingTier(Tier);
	
	if (IsValid(TrackingCoordinator))
	{
		TrackingCoordinator->RegisterMannequin(*CurrentMannequin);
		TrackingCoordinator->RefreshTrackingInformation(ObservationLifetime);
		TrackingCoordinator->RefreshSecondaryClueGroups(
			SecondaryClueLifetime,
			SecondaryGroupMaximumTimeDifference,
			SecondaryGroupMaximumDistance,
			MaximumHeightDifference
			);
		TrackingCoordinator->RefreshIndirectSearchCandidates(
			IndirectInferenceInterval,
			IndirectCandidateSpacing,
			IndirectCandidateDirectionCount,
			EstimatedPlayerMaximumSpeed,
			MaximumIndirectSearchRadius,
			MaximumPredictionSeconds,
			PredictionNavigationExtent
			);
		TrackingCoordinator->FilterIndirectSearchCandidates(
			EstimatedPlayerMaximumSpeed,
			MaximumIndirectSearchRadius,
			StoppedMannequinClueRadius,
			EstimatedPlayerClueSightHalfAngle,
			MannequinSightRadius,
			MannequinSightHalfAngle,
			MannequinSightMaximumHeightDifference,
			PredictionNavigationExtent
			);
		TrackingCoordinator->ProcessTertiarySearchResults(
			TertiarySearchResultMatchTolerance,
			TertiarySearchFailureConfidenceMultiplier,
			IndirectSearchRadiusExpansionStep,
			MaximumIndirectSearchExpansionLevel
			);
		TrackingCoordinator->EvaluateIndirectSearchCandidates(
			MaximumPredictionSeconds,
			MaximumIndirectSearchRadius,
			IndirectDistanceScoreWeight,
			IndirectDirectionScoreWeight,
			IndirectClueScoreWeight
			);
		TrackingCoordinator->RefreshTertiaryAssignments(
			TertiaryAssignmentRadius,
			MaximumHeightDifference,
			MaximumTertiaryMannequinCount,
			TertiaryAssignmentLifetime,
			TertiaryAssignmentTargetChangeTolerance
			);
	}
	
	Tier = DetermineChaseTier(*CurrentMannequin);
	CurrentMannequin->SetTrackingTier(Tier);
	
	const bool bUsesTrackingMovement = 
		Tier == ETwoStageMannequinTier::Primary ||
		Tier == ETwoStageMannequinTier::Tertiary;
	
	if (bUsesTrackingMovement)
	{
		if (CurrentMannequin->GetRoamingDistributionAssignment().bHasAssignment)
		{
			CurrentMannequin->ClearRoamingDistributionAssignment();
			Blackboard->ClearValue(TEXT("RoamingLocation"));
			Blackboard->SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
		}
	}
	else
	{
		CurrentMannequin->SetRoamingDistributionPaused(bObservedByPlayerOrHelper, CurrentTime);
	}

	switch (Tier)
	{
	case ETwoStageMannequinTier::Primary:
		{
			// 직접 플레이어를 발견했으므로 이전 3 차 탐색 실패 횟수를 초기화한다.
			CurrentMannequin->ResetTertiarySearchFailureCount();

			// 자신의 관측 정보를 사용한다.
			const FMannequinPlayerObservation& PrimaryObservation = CurrentMannequin->GetPlayerObservation();
			
			FVector TrackingLocation;
	
			if (TryProjectTrackingLocation(PrimaryObservation.LastSeenLocation, TrackingLocation))
			{
				CurrentMannequin->SetPredictedPlayerLocation(TrackingLocation);
				
				ApplyChaseState(*Blackboard, TrackingLocation, Tier, EMannequinTrackingEvidence::DirectObservation);
			}
			else if (Blackboard->IsVectorValueSet(TEXT("TrackingLocation")))
			{
				const FVector ExistingTrackingLocation = Blackboard->GetValueAsVector(TEXT("TrackingLocation"));
				
				ApplyChaseState(*Blackboard, ExistingTrackingLocation, Tier, EMannequinTrackingEvidence::DirectObservation);
			}
			else
			{
				ApplyRoamingState(*Blackboard, *CurrentMannequin);
			}
			
			break;
		}
	
	case ETwoStageMannequinTier::Secondary:
		{
			// 2 차는 플레이어 위치를 직접 추적하지 않고
			// 플레이어 시야로 정지한 간접 단서 역할만 수행한다.
			ApplyStoppedClueState(*Blackboard);
			
			break;
		}
	
	case ETwoStageMannequinTier::Tertiary:
		{
			const UWorld* World = CurrentMannequin->GetWorld();
			const FMannequinTertiaryAssignment& Assignment =
				CurrentMannequin->GetTertiaryAssignment();
			FVector TrackingLocation;
			const bool bHasActiveAssignment =
				IsValid(World) &&
				Assignment.IsActive(World->GetTimeSeconds());

			if (!bHasActiveAssignment)
			{
				ApplyRoamingState(
					*Blackboard,
					*CurrentMannequin
					);

				break;
			}

			// 중앙 관리자가 배정한 목표가 아직 유효하면 해당 위치와 근거를 그대로 사용한다.
			if (TryProjectTrackingLocation(
					Assignment.TargetLocation,
					TrackingLocation
					))
			{
				const double TertiarySearchCurrentTime = World->GetTimeSeconds();
				const double ArrivalRadiusSquared = FMath::Square(
					static_cast<double>(FMath::Max(0.0f, TertiarySearchArrivalRadius))
					);
				const double DistanceToTrackingLocationSquared = FVector::DistSquared(
					CurrentMannequin->GetActorLocation(),
					TrackingLocation
					);
				const FMannequinTertiarySearchState& SearchState =
					CurrentMannequin->GetTertiarySearchState();

				if (DistanceToTrackingLocationSquared <= ArrivalRadiusSquared)
				{
					CurrentMannequin->BeginTertiarySearch(TertiarySearchCurrentTime);

					const FMannequinTertiarySearchState& UpdatedSearchState =
						CurrentMannequin->GetTertiarySearchState();
					const double SafeSearchDuration =
						static_cast<double>(FMath::Max(0.0f, TertiarySearchDuration));

					if (UpdatedSearchState.IsSearchingAssignment(Assignment.AssignmentId) &&
						TertiarySearchCurrentTime - UpdatedSearchState.SearchStartTime >= SafeSearchDuration)
					{
						CurrentMannequin->CompleteTertiarySearch(
							EMannequinTertiarySearchResult::Failed,
							TertiarySearchCurrentTime
							);
						if (IsValid(TrackingCoordinator)) TrackingCoordinator->NotifyTertiarySearchCompleted();
					}
				}
				else if (SearchState.IsSearchingAssignment(Assignment.AssignmentId))
				{
					CurrentMannequin->CancelTertiarySearch();
				}

				ApplyChaseState(
					*Blackboard,
					TrackingLocation,
					Tier,
					Assignment.TrackingEvidence
					);
			}
			else if (Blackboard->IsVectorValueSet(
				TEXT("TrackingLocation")
				))
			{
				const FVector ExistingTrackingLocation =
					Blackboard->GetValueAsVector(
						TEXT("TrackingLocation")
						);
				
				ApplyChaseState(
					*Blackboard,
					ExistingTrackingLocation,
					Tier,
					Assignment.TrackingEvidence
					);
			}
			else
			{
				ApplyRoamingState(
					*Blackboard,
					*CurrentMannequin
					);
			}
			
			break;
		}
	
	case ETwoStageMannequinTier::Roaming:
		{
			// 배정 함수가 만료된 예약을 지울 수 있으므로 호출 전에 저장한다.
			const bool bHadDistributionAssignment = CurrentMannequin->GetRoamingDistributionAssignment().bHasAssignment;
			const bool bDistributionCompleted = bHadDistributionAssignment && Blackboard->GetValueAsBool(TEXT("RoamingSequenceCompleted"));
			
			FVector DistributionLocation;
			
			if (!bObservedByPlayerOrHelper &&
				!bDistributionCompleted &&
				IsValid(TrackingCoordinator) &&
				TrackingCoordinator->TryGetOrAssignRoamingDistributionLocation(
					*CurrentMannequin, Player->GetActorLocation(), DistributionLocation))
			{
				Blackboard->SetValueAsVector(TEXT("RoamingLocation"), DistributionLocation);
				Blackboard->SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
			}
			// 조력자 시야로 멈춘 0 차 마네킹도 예약을 유지
			else if (bHadDistributionAssignment && !bObservedByPlayerOrHelper)
			{
				CurrentMannequin->ClearRoamingDistributionAssignment();
				Blackboard->ClearValue(TEXT("RoamingLocation"));
				Blackboard->SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
			}
			
			// 여기서 ApplyRoamingState()를 그대로 호출하는 이유
			// 해당 함수는 추적 키를 정리한 뒤 유효한 RoamingLocation 이 있으면 그 위치를 그대로 유지한다.
			// 따라서 분산 배정에 성공하면 새 위치를 사용하고, 배정에 실패하면 기존 일반 배회를 이어간다.
			// 분산 배정이 끝났다면 옛 RoamingLocation 을 먼저 지웠기 때문에, 새 일반 배회 위치를 뽑게 된다.
			// Complete Roaming Task 가 완료를 알린 경우에도 별도로 처리하기 때문에 BT 의 도착 판정이 먼저 끝나도 예약을 정리할 수 있게 된다.
			ApplyRoamingState(*Blackboard, *CurrentMannequin);
			break;
		}
	default:
		ApplyRoamingState(*Blackboard, *CurrentMannequin);
		break;
	}
	
	// 정지 중 정보 전달 유지를 위해 위치를 옮긴 상태
	if (bObservedByPlayerOrHelper)
	{
		// 플레이어 또는 조력자 시야에 들어온 즉시 현재 이동 요청을 중단한다.
		AIController->StopMovement();
		// 현재 재생 중인 애니메이션을 현재 프레임에서 그대로 정지한다.
		CurrentMannequin->SetFrozen(true);
		return;
	}
	
	// 플레이어가 마네킹을 보고 있지 않으므로 애니메이션 정지를 해제한다.
	CurrentMannequin->SetFrozen(false);
}

bool UBTService_TwoStageMannequinChase::MayOverlapPlayerViewCone(const FMannequinObservationFrame& ObservationFrame, const UCapsuleComponent& MannequinCapsule, const USkeletalMeshComponent& MannequinMesh, float DetectionMargin) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeBounds);
	
	const FVector CapsuleCenter = MannequinCapsule.GetComponentLocation();
	const double CapsuleHalfHeight = MannequinCapsule.GetScaledCapsuleHalfHeight();
	const double CapsuleRadius = MannequinCapsule.GetScaledCapsuleRadius();
	const double Margin = FMath::Max(0.0, static_cast<double>(DetectionMargin));
	
	// 기존 외곽 판정의 가장 높은 지점과 가장 먼 옆 지점을 포함한다.
	const double CylinderHalfHeight = FMath::Max(CapsuleHalfHeight - CapsuleRadius, 0.0);
	const double GuardRadius = FMath::Sqrt(FMath::Square(CylinderHalfHeight) + FMath::Square(CapsuleRadius + Margin));
	const double CapsuleDetectionRadius = FMath::Max(CapsuleHalfHeight + Margin, GuardRadius);
	
	// 캡슐 밖으로 나온 손과 발도 포함하도록 메시 범위를 합친다.
	const FBoxSphereBounds& MeshBounds = MannequinMesh.GetBounds();
	
	if (MeshBounds.Origin.ContainsNaN() || !FMath::IsFinite(MeshBounds.SphereRadius) || MeshBounds.SphereRadius <= 0.0)
	{
		return true;
	}
	
	const double MeshDetectionRadius = FVector::Distance(CapsuleCenter, MeshBounds.Origin) + MeshBounds.SphereRadius + Margin;
	const double DetectionRadius = FMath::Max(CapsuleDetectionRadius, MeshDetectionRadius);
	const FVector CameraToCenter = CapsuleCenter - ObservationFrame.CameraLocation;
	const double DistanceSquared = CameraToCenter.SizeSquared();
	
	// 카메라가 판정 범위 안에 있으면 기존 세부 검사를 진행한다.
	if (DistanceSquared <= FMath::Square(DetectionRadius))
	{
		return true;
	}
	
	const double Distance = FMath::Sqrt(DistanceSquared);
	
	// 마네킹이 화면에서 차지할 수 있는 최대 각도를 계산한다.
	const double AngularRadius = FMath::Asin(FMath::Clamp(DetectionRadius / Distance, 0.0, 1.0));
	
	const double ExpandedHalfAngle = ObservationFrame.HalfViewAngleRadians + AngularRadius;
	
	// UE_DOUBLE_PI: 배정밀도(double) 원주율 상수 π
	if (ExpandedHalfAngle >= UE_DOUBLE_PI)
	{
		return true;
	}
	
	const double CenterDot = FVector::DotProduct(ObservationFrame.CameraForward, CameraToCenter / Distance);
	
	return CenterDot >= FMath::Cos(ExpandedHalfAngle) - 0.00001;
}

bool UBTService_TwoStageMannequinChase::IsObservedByPlayer(const APlayerCharacter& Player, AMannequinAICharacter& CurrentMannequin, const FMannequinObservationFrame& ObservationFrame) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGaze);
	
	if (!ObservationFrame.bHasValidCamera)
	{
		return false;
	}
	
	const FVector& CameraLocation = ObservationFrame.CameraLocation;
	const FVector& CameraForward = ObservationFrame.CameraForward;
	const float ViewConeMinimumDot = ObservationFrame.ViewConeMinimumDot;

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
	
	const float DetectionMargin = GazeDetectionMargin;
	
	// 시야각에 걸칠 가능성이 있을 때만 몸과 외곡 지점을 검사한다.
	if (!MayOverlapPlayerViewCone(ObservationFrame, *MannequinCapsule, *MannequinMesh, DetectionMargin))
	{
		return false;
	}

	const FVector CapsuleCenter = MannequinCapsule->GetComponentLocation();
	const float HalfHeight = MannequinCapsule->GetScaledCapsuleHalfHeight();
	const float Radius = MannequinCapsule->GetScaledCapsuleRadius();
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
	
	// 몸통이나 외곽에서 마네킹이 보이면 true 로 변경한다.
	// bInScreen 을 위로 옮기는 이유는 몸통 검사 중괄호가 끝난 뒤에도 외곽 검사와 마지막 return bInScreen; 에서 값을 읽어야 하기 때문이다.
	bool bInScreen = false;
	
	{
		// 몸통 검사 지점 생성부터 시선 판정까지의 전체 시간을 측정한다.
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeBody);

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
		
		FCollisionQueryParams BodyQueryParams;
		
		// 다른 마네킹은 ReachesMannequin이 지나친다.
		BodyQueryParams.AddIgnoredActor(&Player);

		TArray<FVector, TInlineAllocator<64>> BodyLines;
		for (const FVector& Point : Points)
		{
			const FVector CameraToPoint = (Point - CameraLocation).GetSafeNormal();
			if (CameraToPoint.IsNearlyZero() || FVector::DotProduct(CameraForward, CameraToPoint) < ViewConeMinimumDot)
			{
				continue;
			}

			BodyLines.Add(Point);
		}
		
		// 몸통 트레이스: 한 줄이라도 마네킹에 닿으면 보인다.
		bInScreen = ProjectMannequinSight::AnyLine(BodyLines, [&](const FVector& Point)
		{
			// 실제로 실행한 몸통 트레이스의 시간과 호출 횟수를 측정한다.
			TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeBodyTrace);
			return ProjectMannequinSight::ReachesMannequin(*GetWorld(), CameraLocation, Point, CurrentMannequin, BodyQueryParams);
		});
	}	// 몸통 검사 시간 측정 종료

	if (!bInScreen)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeGuard);
		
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
		
		// 마네킹은 TracePastMannequins가 모두 지나친다.
		GuardQueryParams.AddIgnoredActor(&Player);

		TArray<FVector, TInlineAllocator<64>> GuardLines;
		for (const FVector& GuardPoint : GuardPoints)
		{
			const FVector CameraToGuardPoint = (GuardPoint - CameraLocation).GetSafeNormal();
			if (CameraToGuardPoint.IsNearlyZero() || FVector::DotProduct(CameraForward, CameraToGuardPoint) < ViewConeMinimumDot)
			{
				continue;
			}

			GuardLines.Add(GuardPoint);
		}
		
		// 외곽 트레이스: 한 줄이라도 막히지 않으면 보인다.
		bInScreen = ProjectMannequinSight::AnyLine(GuardLines, [&](const FVector& GuardPoint)
		{
			// 실제로 실행한 외곽 트레이스의 시간과 호출 횟수를 측정한다.
			TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeGuardTrace);
			FHitResult GuardHit;
			return !ProjectMannequinSight::TracePastMannequins(*GetWorld(), GuardHit, CameraLocation, GuardPoint, GuardQueryParams);
		});
	}
	
	return bInScreen;
}

bool UBTService_TwoStageMannequinChase::CanMannequinSeePlayer(const AMannequinAICharacter& CurrentMannequin, const APlayerCharacter& Player) const
{
	UWorld* World = GetWorld();
	// 1. World가 유효한가?
	if (!IsValid(World))
	{
		return false;
	}
	
	const FVector MannequinLocation = CurrentMannequin.GetActorLocation();
	const FVector PlayerLocation = Player.GetActorLocation();
	const float HeightDifference = FMath::Abs(MannequinLocation.Z - PlayerLocation.Z);
	
	// 2. 플레이어와 높이 차이가 너무 큰가?
	if (HeightDifference > MannequinSightMaximumHeightDifference)
	{
		return false;
	}
	
	const FVector MannequinToPlayer = PlayerLocation - MannequinLocation;
	const double SightRadiusSquared = FMath::Square(static_cast<double>(MannequinSightRadius));
	
	// 3. 거리가 너무 먼가?
	if (MannequinToPlayer.SizeSquared2D() > SightRadiusSquared)
	{
		return false;
	}
	
	const FVector MannequinForward = CurrentMannequin.GetActorForwardVector().GetSafeNormal2D();
	const FVector DirectionToPlayer = MannequinToPlayer.GetSafeNormal2D();
	
	// 4. 플레이어가 마네킹 정면 시야각 안에 있는가?
	if (!DirectionToPlayer.IsNearlyZero())
	{
		const float SightMinimumDot = FMath::Cos(FMath::DegreesToRadians(MannequinSightHalfAngle));
		const float SightDirectionDot = FVector::DotProduct(MannequinForward, DirectionToPlayer);
		
		// 플레이어가 마네킹 정면 시야각 안에 있는지 검사한다.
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
	
	// 현재 마네킹은 충돌을 무시하도록 한다.
	QueryParams.AddIgnoredActor(&CurrentMannequin);
	
	// 다른 마네킹은 시야 장애물로 처리하지 않는다.
	const bool bHit = ProjectMannequinSight::TracePastMannequins(*World, HitResult, TraceStart, TraceEnd, QueryParams);
	
	// 5. 머리에서 플레이어까지 Line Trace가 도달하는가?
	return bHit && HitResult.GetActor() == &Player;
}

ETwoStageMannequinTier UBTService_TwoStageMannequinChase::DetermineChaseTier(const AMannequinAICharacter& CurrentMannequin) const
{
	const FMannequinPlayerObservation& CurrentObservation = CurrentMannequin.GetPlayerObservation();
	
	// 현재 플레이어를 직접 볼 수 있으면 1 차다.
	// 플레이어가 동시에 이 마네킹을 보고 있어도 1 차가 우선한다.
	if (CurrentObservation.bDirectlyVisible)
	{
		return ETwoStageMannequinTier::Primary;
	}
	
	// 플레이어를 직접 보지 못하고 플레이어 시야로 정지했다면 2 차다.
	if (CurrentMannequin.IsObservedByPlayer())
	{
		return ETwoStageMannequinTier::Secondary;
	}
	
	const UWorld* World = CurrentMannequin.GetWorld();

	// 직접 관측자나 정지 단서가 아니면서 중앙 관리자의 유효한 배정을 받았다면 3 차다.
	if (IsValid(World) &&
		CurrentMannequin.HasActiveTertiaryAssignment(World->GetTimeSeconds()))
	{
		return ETwoStageMannequinTier::Tertiary;
	}
	
	return ETwoStageMannequinTier::Roaming;
}

void UBTService_TwoStageMannequinChase::ApplyChaseState(UBlackboardComponent& Blackboard, const FVector& TrackingLocation, ETwoStageMannequinTier Tier, EMannequinTrackingEvidence TrackingEvidence)
{
	Blackboard.ClearValue(TEXT("TargetActor"));
	
	const FVector StableTrackingLocation = StabilizeTrackingLocation(TrackingLocation, TrackingEvidence);
	Blackboard.SetValueAsVector(TEXT("TrackingLocation"), StableTrackingLocation);
	
	Blackboard.ClearValue(TEXT("RoamingLocation"));
	
	Blackboard.SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
	Blackboard.SetValueAsInt(TEXT("ChaseTier"), static_cast<int32>(Tier));
	Blackboard.SetValueAsInt(TEXT("TrackingEvidence"), static_cast<int32>(TrackingEvidence));
}

void UBTService_TwoStageMannequinChase::ApplyStoppedClueState(UBlackboardComponent& Blackboard)
{
	ResetTrackingLocationStabilization();
	
	// 2 차는 직접 수색하지 않으므로 추적 목표와 배회 목표를 제거한다.
	Blackboard.ClearValue(TEXT("TargetActor"));
	Blackboard.ClearValue(TEXT("TrackingLocation"));
	Blackboard.ClearValue(TEXT("RoamingLocation"));
	
	Blackboard.SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
	Blackboard.SetValueAsInt(
		TEXT("ChaseTier"),
		static_cast<int32>(ETwoStageMannequinTier::Secondary)
		);
	Blackboard.SetValueAsInt(
		TEXT("TrackingEvidence"),
		static_cast<int32>(EMannequinTrackingEvidence::StoppedMannequinClue)
		);
}

bool UBTService_TwoStageMannequinChase::TryFindRoamingLocation(const AMannequinAICharacter& CurrentMannequin, FVector& OutLocation) const
{
	UWorld* World = GetWorld();

	if (!IsValid(World))
	{
		return false;
	}

	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);

	if (!IsValid(NavigationSystem))
	{
		return false;
	}

	FNavLocation RandomLocation;

	const bool bFoundLocation = NavigationSystem->GetRandomReachablePointInRadius(CurrentMannequin.GetActorLocation(), RoamingSearchRadius, RandomLocation);

	if (!bFoundLocation)
	{
		return false;
	}

	OutLocation = RandomLocation.Location;
	
	return true;
}

void UBTService_TwoStageMannequinChase::ApplyRoamingState(UBlackboardComponent& Blackboard, AMannequinAICharacter& CurrentMannequin)
{
	// 캐시 초기화
	ResetTrackingLocationStabilization();
	
	Blackboard.ClearValue(TEXT("TargetActor"));
	Blackboard.ClearValue(TEXT("TrackingLocation"));

	Blackboard.SetValueAsInt(TEXT("ChaseTier"), static_cast<int32>(ETwoStageMannequinTier::Roaming));

	Blackboard.SetValueAsInt(TEXT("TrackingEvidence"), static_cast<int32>(EMannequinTrackingEvidence::None));

	// 기존 배회 목적지가 있고 아직 배회를 완료하지 않았다면 그 목적지를 계속 사용한다.
	const bool bHasRoamingLocation = Blackboard.IsVectorValueSet(TEXT("RoamingLocation"));

	const bool bRoamingCompleted = Blackboard.GetValueAsBool(TEXT("RoamingSequenceCompleted"));

	if (bHasRoamingLocation && !bRoamingCompleted)
	{
		return;
	}

	FVector NewRoamingLocation;

	if (TryFindRoamingLocation(CurrentMannequin, NewRoamingLocation))
	{
		Blackboard.SetValueAsVector(TEXT("RoamingLocation"), NewRoamingLocation);
		Blackboard.SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
	}
	else
	{
		Blackboard.ClearValue(TEXT("RoamingLocation"));
	}
}

bool UBTService_TwoStageMannequinChase::TryProjectTrackingLocation(const FVector& CandidateLocation, FVector& OutTrackingLocation) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	
	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);
	if (!IsValid(NavigationSystem))
	{
		return false;
	}
	
	FNavLocation NavigationLocation;
	
	const bool bProjectedToNavigation = NavigationSystem->ProjectPointToNavigation(CandidateLocation, NavigationLocation, PredictionNavigationExtent);
	if (!bProjectedToNavigation)
	{
		return false;
	}
	
	OutTrackingLocation = NavigationLocation.Location;
	
	return true;
}

FVector UBTService_TwoStageMannequinChase::StabilizeTrackingLocation(const FVector& NewTrackingLocation, EMannequinTrackingEvidence TrackingEvidence)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return NewTrackingLocation;
	}

	const double CurrentTime = World->GetTimeSeconds();
	
	// 직접 관측 정보는 즉시 반영한다.
	if (TrackingEvidence == EMannequinTrackingEvidence::DirectObservation)
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
		bHasStabilizedTrackingLocation = true;
		StabilizedTrackingEvidence = TrackingEvidence;
		
		return StabilizedTrackingLocation;
	}
	
	// 저장된 목표가 없다면 첫 목표를 바로 사용한다.
	if (!bHasStabilizedTrackingLocation)
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
		bHasStabilizedTrackingLocation = true;
		StabilizedTrackingEvidence = TrackingEvidence;
		
		return StabilizedTrackingLocation;
	}
	
	// 사용하는 정보 종류가 바뀌면 즉시 목표를 갱신한다.
	if (StabilizedTrackingEvidence != TrackingEvidence)
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
		StabilizedTrackingEvidence = TrackingEvidence;
		
		return StabilizedTrackingLocation;
	}
	
	const double TrackingLocationDistanceSquared = FVector::DistSquared2D(StabilizedTrackingLocation, NewTrackingLocation);
	const double MinimumChangeSquared = FMath::Square(static_cast<double>(MinimumTrackingLocationChange));
	const double ImmediateChangeSquared = FMath::Square(static_cast<double>(ImmediateTrackingLocationChange));
	
	// 변화량이 아주 작다면 기존 목표를 유지한다.
	if (TrackingLocationDistanceSquared <= MinimumChangeSquared)
	{
		return StabilizedTrackingLocation;
	}
	
	const double TimeSinceTrackingLocationChange = CurrentTime - LastTrackingLocationChangeTime;
	
	// 큰 변화거나 최소 유지 시간이 지났으면 새 목표를 사용한다.
	if (TrackingLocationDistanceSquared >= ImmediateChangeSquared || TimeSinceTrackingLocationChange >= static_cast<double>(MinimumTrackingLocationHoldTime))
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
	}
	
	return StabilizedTrackingLocation;
}

void UBTService_TwoStageMannequinChase::ResetTrackingLocationStabilization()
{
	StabilizedTrackingLocation = FVector::ZeroVector;
	LastTrackingLocationChangeTime = -1.0;
	bHasStabilizedTrackingLocation = false;
	StabilizedTrackingEvidence = EMannequinTrackingEvidence::None;
}