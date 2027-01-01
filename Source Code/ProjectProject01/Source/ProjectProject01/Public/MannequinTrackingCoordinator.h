#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"

#include "MannequinTrackingTypes.h"

#include "ProjectAIGrid.h"
#include "MannequinTrackingCoordinator.generated.h"

class AMannequinAICharacter;
class AHelperRearGuardCharacter;
class APlayerCharacter;
class ARecastNavMesh;
class UPrimitiveComponent;
class AFireShutterActor;

// 실제 벽의 박스 충돌에서 복사한 가림 판정 정보
struct FMannequinGuardBlocker
{
	// 박스 중심과 회전을 월드 좌표로 변환한다. 크기는 별도로 저장한다.
	FTransform BoxToWorld = FTransform::Identity;
	
	// 박스 중심에서 각 면까지의 월드 거리(cm)
	FVector HalfExtent = FVector::ZeroVector;
	
	// 박스 컴포넌트는 1, 스태틱 메시의 단순 박스 충돌은 2
	int32 SourceType = 0;
};

// 첫 트레이스에 맞은 컴포넌트로 박스 충돌 정보를 찾는다.
// TMap 을 사용하는 이유는 첫 트레이스에서 벽을 맞힌 뒤 등록된 벽 전체를 순회하는 비용을 줄이기 위해서이다.
using FMannequinGuardBlockerMap = TMap<
	TWeakObjectPtr<UPrimitiveComponent>,
	FMannequinGuardBlocker,
	FDefaultSetAllocator,
	TWeakObjectPtrMapKeyFuncs<
		TWeakObjectPtr<UPrimitiveComponent>,
		FMannequinGuardBlocker
		>
	>;

// 1층 프레임 메시를 사용하는 컴포넌트를 충돌 결과와 비교하기 위한 목록
using FMannequinFirstFloorFrameSet = TSet<
	TWeakObjectPtr<UPrimitiveComponent>,
	TWeakObjectPtrSetKeyFuncs<TWeakObjectPtr<UPrimitiveComponent>>
	>;

// 1 층 프레임의 실제 충돌 삼각형을 월드 좌표로 저장한다.
struct FMannequinFirstFloorFace
{
	// 충돌 삼각형을 구성하는 세 꼭짓점
	FVector A = FVector::ZeroVector;
	FVector B = FVector::ZeroVector;
	FVector C = FVector::ZeroVector;
};

// 첫 외곽 트레이스에 맞은 컴포넌트와 면 번호로 충돌 삼각형을 찾는다.
struct FMannequinFirstFloorCollision
{
	// 같은 메시가 다른 위치에 배치된 경우를 구분한다.
	TWeakObjectPtr<UPrimitiveComponent> Component;

	// 충돌 정보를 수집할 당시의 컴포넌트 위치, 회전, 크기
	FTransform ComponentToWorld = FTransform::Identity;

	// FHitResult의 외부 면 번호와 실제 충돌 삼각형을 연결한다.
	TMap<int32, FMannequinFirstFloorFace> Faces;
};

// 이번 프레임에 모든 마네킹이 공유할 플레이어 시야 확보
struct FMannequinObservationFrame
{
	// 이번 프레임에 관측할 플레이어
	TWeakObjectPtr<APlayerCharacter> Player;

	// 플레이어의 후방을 감시하는 조력자
	TWeakObjectPtr<AHelperRearGuardCharacter> HelperRearGuard;

	// 플레이어 카메라의 월드 위치
	FVector CameraLocation = FVector::ZeroVector;

	// 플레이어 카메라가 바라보는 정규화된 방향
	FVector CameraForward = FVector::ForwardVector;

	// 기존 시야각 여유를 적용한 카메라의 반시야각
	double HalfViewAngleRadians = 0.0;

	// 세부 검사 지점이 시야각 안에 있는지 판단하는 최소 내적값
	float ViewConeMinimumDot = 1.0f;

	// 이번 프레임에 카메라 정보를 정상적으로 가져왔는지 여부
	bool bHasValidCamera = false;
	
	// 0 은 기존 검사, 1 은 판정 비교, 2 는 전체 가림이 확인되면 검사 생략
	int32 GuardOcclusionMode = 0;
	
	// 모드 2 에서 셔터가 남은 외곽 지점을 모두 가리면 후속 트레이스를 생략한다.
    // 게임 스레드에서 한 번 설정하고 이번 프레임의 모든 마네킹이 같은 값을 읽는다.
    bool bSkipShutterGuardTraces = false;
	
	// 이번 프레임의 병렬 시선 검사에서 읽을 고정 충돌 정보
	TSharedPtr<const FMannequinGuardBlockerMap, ESPMode::ThreadSafe> GuardBlockers;
	
	// 모드 1 의 검증과 모드 2 의 셔터 생략에 사용하는 메시별 가림 박스.
	// 게임 스레드에서 작성하고 병렬 시선 검사에서는 읽기만 한다.
	// 박스 추출에 실패한 메시는 HalfExtent 가 0 이므로 생략할 수 없다.
	TSharedPtr<const FMannequinGuardBlockerMap, ESPMode::ThreadSafe> ShutterGuardBoxes;
	
	// 병렬 시선 검사에서 첫 외곽 트레이스가 1층 프레임에 맞았는지 확인할 목록
	TSharedPtr<const FMannequinFirstFloorFrameSet, ESPMode::ThreadSafe> FirstFloorFrameComponents;
	
	// 이번 프레임의 병렬 시선 검사에서 읽을 1층 프레임 충돌면
	TSharedPtr<const FMannequinFirstFloorCollision, ESPMode::ThreadSafe> FirstFloorCollision;
	
	// 플레이어와 조력자를 찾고 현재 카메라 정보를 계산한다.
	void Update(UWorld& World);
};

UCLASS()
class PROJECTPROJECT01_API UMannequinTrackingCoordinator : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	
	// 생성, 이동, 메시 교체, 충돌 변경을 이번 프레임의 갱신 목록에 넣는다.
	void MarkShutterSightDirty(AFireShutterActor& Shutter);

	// EndPlay 중에도 기존 박스를 제거할 수 있도록 셔터의 식별자를 사용한다.
	void UnregisterShutterSight(AFireShutterActor& Shutter);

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

	/** 이 자리에서 Radius 안에 있을 수 있는 마네킹(칸 단위로 조금 넓게, 순서는 정해지지 않음). 정확한 거리는 부르는 쪽이 확인한다. */
	void GetMannequinsNear(const FVector& Center, double Radius, TArray<AMannequinAICharacter*>& OutMannequins);

	/** 마네킹이 3 차 수색을 끝냈다고 알린다. 알림이 있을 때만 결과를 훑는다. */
	void NotifyTertiarySearchCompleted() { bTertiaryResultPending = true; }
	
	// 이번 프레임의 플레이어와 조력자 및 카메라 정보를 반환한다.
	const FMannequinObservationFrame& GetObservationFrame();

	/**
	 * 플레이어가 이 마네킹을 보고 있는가. 프레임의 첫 질문 때 모든 마네킹의 답을 한꺼번에 구해 여러 코어에 나누고, 뒤의 질문은 그 답을 쓴다.
	 * 전에는 마네킹마다 코어를 깨워 프레임에 N번 깨웠다. MayBeSeen은 게임 스레드에서, IsSeen은 여러 스레드에서 동시에 불린다(읽기만 해야 한다).
	 */
	bool IsGazedThisFrame(AMannequinAICharacter& Mannequin, TFunctionRef<bool(const AMannequinAICharacter&)> MayBeSeen, TFunctionRef<bool(AMannequinAICharacter&)> IsSeen);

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
	// 등록된 모든 마네킹의 3 차 탐색 배정을 제거한다.
	void ClearTertiaryAssignments();

	const FProjectAIGrid& GetRoamingTargetGridThisFrame(double CurrentTime);
	void ReserveRoamingTarget(AMannequinAICharacter& Mannequin, const FMannequinRoamingDistributionAssignment& Assignment, double CurrentTime);
	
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
		);
	
	// 분산 후보가 다른 마네킹이나 예약 목적지와 충분히 떨어져 있는지 검사한다.
	bool IsRoamingDistributionCandidateValid(
		const AMannequinAICharacter& CurrentMannequin,
		const FVector& CandidateLocation,
		double CurrentTime
		);
	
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

	/** 칸표를 만든 뒤 같은 프레임 안에 마네킹이 움직일 수 있는 거리(cm). 찾는 범위를 이만큼 넓힌다. */
	static constexpr double GridMoveSlack = 300.0;
	/** 이번 프레임 마네킹 위치의 칸표와, 액터가 목록의 몇 번째인지(FrameMannequinActors와 함께 만든다). */
	FProjectAIGrid MannequinGrid;
	TMap<FObjectKey, int32> FrameMannequinIndices;
	/** IsGazedThisFrame의 답(FrameMannequinActors와 같은 순서). 목록을 다시 만들면 답도 다시 구한다. */
	TArray<bool> FrameGazes;
	bool bFrameGazesReady = false;
	/** 분산 배회 예약 목적지의 칸표. 필요한 프레임에만 만든다. */
	FProjectAIGrid RoamingTargetGrid;
	uint64 RoamingTargetGridFrame = TNumericLimits<uint64>::Max();
	/** 2 차 단서 무리 중심의 칸표. */
	FProjectAIGrid ClueGroupGrid;
	bool bTertiaryResultPending = true;
	
	// 현재 월드에서 시선을 차단하는 고정 박스 충돌 정보를 수집한다.
	void CollectGuardBlockers(
		UWorld& World
		);
	
	// 게임 스레드에서 만든 고정 장애물 정보를 여러 마네킹이 공유한다.
	TSharedPtr<const FMannequinGuardBlockerMap, ESPMode::ThreadSafe> CachedGuardBlockers;
	
	// 비교 모드가 활성화될 때 수집한 1층 프레임 컴포넌트 목록
	TSharedPtr<const FMannequinFirstFloorFrameSet, ESPMode::ThreadSafe> CachedFirstFloorFrameComponents;
	
	// 고정된 1층 프레임의 충돌면을 한 번 수집해 여러 프레임에서 재사용한다.
	TSharedPtr<const FMannequinFirstFloorCollision, ESPMode::ThreadSafe> CachedFirstFloorCollision;
	
	// 여러 마네킹의 같은 프레임에 공유하는 시야 정보
	FMannequinObservationFrame ObservationFrame;
	
	// 작성은 게임 스레드에서만 한다.
	// 관측 프레임에 전달할 때는 기존의 const 공유 포인터로 변환한다.
	TSharedPtr<FMannequinGuardBlockerMap, ESPMode::ThreadSafe> CachedShutterBoxes;

	// 메시 교체나 액터 제거 시 이전 컴포넌트의 키를 정확히 지우기 위한 목록.
	TMap<FObjectKey, TWeakObjectPtr<UPrimitiveComponent>> ShutterMeshKeys;

	// 같은 프레임에 위치, 회전, 충돌이 여러 번 바뀌어도 한 번만 처리한다.
	// 빈 약한 포인터는 해당 셔터를 목록에서 제거하라는 의미다.
	TMap<FObjectKey, TWeakObjectPtr<AFireShutterActor>> PendingShutterUpdates;

	// 비교 모드는 지원하지 않는 메시도 기록하고 실제 생략 모드는 제외한다.
	// 두 모드 사이를 전환하면 등록 기준도 다시 적용한다.
	bool bShutterCacheForComparison = false;

	// 관측 프레임을 만들기 직전에 대기 중인 변경만 반영한다.
	void RefreshShutterGuardBoxes(UWorld& World, bool bComparison);

	// 이전 박스를 제거한 뒤 지금의 메시와 충돌 상태로 다시 추출한다.
	void UpdateShutterGuardBox(
		const FObjectKey& ShutterKey,
		AFireShutterActor* Shutter
	);

	// 기능 비활성화와 월드 종료 시 기존 위치와 대기 중인 변경을 버린다.
	void ResetShutterGuardCache();
	
	// 시야 정보를 마지막으로 갱신한 프레임 번호
	uint64 ObservationFrameNumber = TNumericLimits<uint64>::Max();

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

	// 마지막 관측 위치에서 수색 후보까지의 길 길이
	struct FSearchPathLength
	{
		bool bReachable = false;
		double Length = 0.0;
	};

	// 이미 구한 길 길이. 출발점과 길 지도가 그대로인 동안에만 다시 쓴다.
	TMap<FVector, FSearchPathLength> SearchPathLengths;

	// 위 값을 구할 때의 출발점과 길 지도. 길 지도의 조각이 바뀌면(셔터 등) 번호가 올라간다.
	FVector SearchPathStart = FVector::ZeroVector;
	TWeakObjectPtr<const ARecastNavMesh> SearchPathNavMesh;
	uint64 SearchPathMapVersion = 0;

	// 후보까지 길로 갈 수 있고 그 길이가 최대 거리 안인지 확인한다.
	bool IsSearchPlaceWithinReach(const FVector& Place, double MaximumReachableDistance);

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
