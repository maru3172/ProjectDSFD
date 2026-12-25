#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"

#include "MannequinTrackingTypes.h"

#include "MannequinTrackingCoordinator.generated.h"

class AMannequinAICharacter;

UCLASS()
class PROJECTPROJECT01_API UMannequinTrackingCoordinator : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// 중앙 관리 대상에 마네킹을 등록한다.
	void RegisterMannequin(
		AMannequinAICharacter& Mannequin
		);

	// 제거되었거나 유효하지 않은 마네킹을 목록에서 정리한다.
	void RemoveInvalidMannequins();

	// 이번 프레임의 마네킹 액터 목록(UGameplayStatics::GetAllActorsOfClass와 같은 대상 · 같은 순서).
	// 추격 서비스가 마네킹마다 매 프레임 액터 검색을 되풀이하던 O(N²)를 프레임당 한 번(O(N))으로 줄인다.
	// 프레임 중간에 마네킹이 새로 생기면 다음 호출에서 다시 만든다.
	const TArray<AActor*>& GetMannequinActorsThisFrame();

	// 지정한 역할에 해당하는 마네킹들을 반환한다.
	void GetMannequinsByTier(
		ETwoStageMannequinTier Tier,
		TArray<AMannequinAICharacter*>& OutMannequins
		) const;
	
	// 혼잡한 0 차 마네킹에게 분산 배회 목적지를 반환하거나 새로 배정한다.
	bool TryGetOrAssignRoamingDistributionLocation(
		AMannequinAICharacter& CurrentMannequin,
		const FVector& DistributionCenter,
		FVector& OutLocation
		);
	
	// 등록된 마네킹들의 현재 관측 정보를 중앙 상태에 반영한다.
	void RefreshTrackingInformation(
		float InformationLifetime
		);

	// 현재 직접 관측 중인 가장 최신 정보를 반환한다.
	bool TryGetLatestDirectInformation(
		FMannequinSharedTrackingInformation& OutInformation
		) const;

	// 직접 시야를 잃은 뒤에도 유효한 마지막 관측 정보를 반환한다.
	bool TryGetLastKnownInformation(
		FMannequinSharedTrackingInformation& OutInformation
		) const;

	// 현재 유효한 2 차 마네킹을 수집하여 시간·거리·높이 조건으로 그룹화한다.
	void RefreshSecondaryClueGroups(
		float ClueLifetime,
		float MaximumGroupTimeDifference,
		float MaximumGroupDistance,
		float MaximumHeightDifference
		);

	// 현재 계산된 2 차 단서 그룹들을 반환한다.
	const TArray<FMannequinSecondaryClueGroup>& GetSecondaryClueGroups() const
	{
		return SecondaryClueGroups;
	}

	// 마지막 관측 정보와 2 차 단서 그룹을 이용해 NavMesh 위의 수색 후보들을 생성한다.
	void RefreshIndirectSearchCandidates(
		float RefreshInterval,
		float CandidateSpacing,
		int32 CandidateDirectionCount,
		float EstimatedMaximumSpeed,
		float MaximumSearchRadius,
		float MaximumPredictionSeconds,
		const FVector& NavigationExtent
		);

	// 현재 생성된 예상 위치 후보들을 반환한다.
	const TArray<FMannequinSearchCandidate>& GetIndirectSearchCandidates() const
	{
		return IndirectSearchCandidates;
	}

	// 생성된 후보들 중 이동 가능 범위와 2 차 단서 시야 조건을 통과한 후보만 유지한다.
	void FilterIndirectSearchCandidates(
		float EstimatedMaximumSpeed,
		float MaximumSearchRadius,
		float SecondaryClueRadius,
		float PlayerClueSightHalfAngle,
		float MannequinSightRadius,
		float MannequinSightHalfAngle,
		float MannequinSightMaximumHeightDifference,
		const FVector& NavigationExtent
		);

	// 마네킹이 3차 탐색 결과를 저장한 뒤 호출한다.
	// 다음 결과 처리 호출에서 조정자가 완료된 배정을 확인하도록 표시한다.
	void NotifyTertiarySearchCompleted()
	{
		bHasPendingTertiarySearchResults = true;
	}

	// 완료된 3 차 탐색 결과를 후보 신뢰도와 재배정 상태에 반영한다.
	void ProcessTertiarySearchResults(
		float SearchLocationMatchTolerance,
		float FailureConfidenceMultiplier,
		float SearchRadiusExpansionStep,
		int32 MaximumSearchExpansionLevel
		);

	// 필터를 통과한 후보들의 점수를 계산하고 가장 좋은 간접 예상 정보를 갱신한다.
	void EvaluateIndirectSearchCandidates(
		float MaximumPredictionSeconds,
		float MaximumSearchRadius,
		float DistanceScoreWeight,
		float DirectionScoreWeight,
		float ClueScoreWeight
		);

	// 현재 가장 높은 점수를 가진 간접 예상 정보를 반환한다.
	bool TryGetBestIndirectInformation(
		FMannequinSharedTrackingInformation& OutInformation
		) const;

	// 중앙 추적 정보 주변의 배회 마네킹을 선정하여 3 차 탐색 위치를 배정한다.
	void RefreshTertiaryAssignments(
		float AssignmentRadius,
		float MaximumHeightDifference,
		int32 MaximumAssignedMannequins,
		float AssignmentLifetime,
		float AssignmentTargetChangeTolerance
		);

	/** 12-24 complexity tool (measurement only): bytes held by this coordinator's containers, nested arrays included. */
	SIZE_T GetDebugAllocatedSize() const;

private:
	// 마지막 결과 순회 이후 3 차 탐색 완료 알림이 들어왔는지 기록한다.
	// true 이면 다음 결과 처리 호출에서 등록된 마네킹을 순회한다.
	bool bHasPendingTertiarySearchResults = false;

	// 등록된 모든 마네킹의 3 차 탐색 배정을 제거한다.
	void ClearTertiaryAssignments();
	
	// 현재 마네킹이 분산 배회 대상이 될 수 있는 0 차인지 검사한다.
	bool IsEligibleRoamingMannequin(
		const AMannequinAICharacter& Mannequin,
		double CurrentTime
		) const;
	
	// 현재 마네킹 주변에 기준 수 이상의 0 차 마네킹이 있는지 검사한다.
	bool IsRoamingCrowded(
		const AMannequinAICharacter& CurrentMannequin,
		double CurrentTime,
		bool bCountReservedNeighbours
		) const;
	
	// 분산 후보가 다른 마네킹이나 예약 목적지와 충분히 떨어져 있는지 검사한다.
	bool IsRoamingDistributionCandidateValid(
		const AMannequinAICharacter& CurrentMannequin,
		const FVector& CandidateLocation,
		double CurrentTime,
		const FVector& CurrentLocation,
		double SafeMinimumSeparationDistanceSquared,
		float SafeMaximumHeightDifference
		) const;
	
	// 후보 위치에서 지정한 2 차 단서 그룹을 설명할 수 있는지 검사한다.
	bool DoesCandidateExplainSecondaryGroup(
		const FVector& CandidateLocation,
		const FMannequinSecondaryClueGroup& Group,
		float SecondaryClueRadius,
		float PlayerClueSightHalfAngle,
		float MannequinSightRadius,
		float MannequinSightHalfAngle,
		float MannequinSightMaximumHeightDifference
		) const;

	// 후보 위치에서 2 차 마네킹까지 벽에 막히지 않았는지 검사한다.
	bool CanCandidateSeeSecondaryClue(
		const FVector& CandidateLocation,
		const AMannequinAICharacter& SecondaryMannequin
		) const;

	// 2 차 마네킹이 후보 위치를 직접 볼 수 있는지 검사한다.
	bool CanSecondaryClueSeeCandidate(
		const AMannequinAICharacter& SecondaryMannequin,
		const FVector& CandidateLocation,
		float MannequinSightRadius,
		float MannequinSightHalfAngle,
		float MannequinSightMaximumHeightDifference
		) const;

	// 중앙 추적 관리에 등록된 마네킹 목록
	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AMannequinAICharacter>> RegisteredMannequins;

	// RegisteredMannequins와 같은 내용을 담은 조회용 키 집합(등록 확인 O(N) → O(1)).
	TSet<FObjectKey> RegisteredMannequinKeys;

	// GetMannequinActorsThisFrame의 프레임 캐시.
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> FrameMannequinActors;
	uint64 FrameMannequinActorsFrame = TNumericLimits<uint64>::Max();
	FDelegateHandle ActorSpawnedHandle;

	// 현재 직접 관측 중인 마네킹 중 가장 최신 정보
	UPROPERTY(Transient)
	FMannequinSharedTrackingInformation LatestDirectInformation;

	// 직접 시야를 잃은 뒤 유지하는 마지막 관측 정보
	UPROPERTY(Transient)
	FMannequinSharedTrackingInformation LastKnownInformation;

	// 현재 유효한 2 차 단서들을 시간·거리·높이 조건으로 묶은 그룹들
	UPROPERTY(Transient)
	TArray<FMannequinSecondaryClueGroup> SecondaryClueGroups;

	// 마지막 관측 정보와 2 차 단서를 이용해 생성한 NavMesh 수색 후보들
	UPROPERTY(Transient)
	TArray<FMannequinSearchCandidate> IndirectSearchCandidates;

	// 현재 후보 중 가장 높은 점수를 가진 간접 예상 정보
	UPROPERTY(Transient)
	FMannequinSharedTrackingInformation BestIndirectInformation;

	// 다음 관측 정보에 부여할 번호
	int32 NextInformationId = 1;

	// 다음 3 차 탐색 배정에 부여할 번호
	int32 NextAssignmentId = 1;

	// 같은 프레임에 여러 서비스가 중복 계산하는 것을 막기 위한 시각
	double LastRefreshTime = -1.0;

	// 같은 프레임에 2 차 단서 그룹을 중복 계산하는 것을 막기 위한 시각
	double LastSecondaryClueRefreshTime = -1.0;

	// 간접 수색 후보를 마지막으로 계산한 월드 시각
	double LastIndirectCandidateRefreshTime = -1.0;

	// 간접 수색 후보를 마지막으로 필터링한 월드 시각
	double LastIndirectCandidateFilterTime = -1.0;

	// 간접 수색 후보 점수를 마지막으로 계산한 월드 시각
	double LastIndirectCandidateEvaluationTime = -1.0;

	// 모든 후보 수색 실패 후 현재까지 확장한 간접 탐색 단계
	int32 IndirectSearchExpansionLevel = 0;

	// 현재 확장 단계에 따라 기본 간접 탐색 반경에 더할 거리
	float IndirectSearchRadiusBonus = 0.0f;

	// 3 차 탐색 마네킹을 마지막으로 선정하고 배정한 월드 시각
	double LastTertiaryAssignmentRefreshTime = -1.0;
};
