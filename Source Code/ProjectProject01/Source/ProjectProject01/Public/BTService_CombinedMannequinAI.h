#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTService.h"
#include "BTService_CombinedMannequinAI.generated.h"

class AMannequinAICharacter;
class APlayerCharacter;

// 마네킹의 범위를 바깥에서 안쪽 순서로 나타낸다.
enum class ECombinedMannequinRangeRegion : uint8
{
	Unknown,
	Outside,
	MiddleRoaming,
	MiddleChase,
	Inner
};

UCLASS()
class PROJECTPROJECT01_API UBTService_CombinedMannequinAI : public UBTService
{
	GENERATED_BODY()

public:
	// 서비스 이름과 시야 갱신 주기를 설정한다.
	UBTService_CombinedMannequinAI();

protected:
	// 싱글플레이에서 시야와 범위를 평가해 이동 목표를 갱신한다.
	virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

private:
	// 플레이어 또는 조력자가 마네킹을 보는지 검사하고 플레이어 단독 판정도 반환한다.
	bool IsObservedByPlayerOrHelper(
		const APlayerCharacter& Player,
		AMannequinAICharacter& CurrentMannequin,
		const TArray<AActor*>& AllMannequins,
		bool& bOutObservedByPlayer) const;

	// 마네킹이 플레이어를 직접 볼 수 있는지 검사한다.
	bool CanMannequinSeePlayer(
		const AMannequinAICharacter& CurrentMannequin,
		const APlayerCharacter& Player,
		const TArray<AActor*>& AllMannequins) const;
	
	// 유효한 공유 단서를 NavMesh 위의 조사 위치로 변환한다.
	bool TryGetSharedInvestigationLocation(
		const AMannequinAICharacter& Mannequin,
		FVector& OutLocation) const;
	
	// 현재 범위가 직접 추격을 허용하는 구역인지 판정한다.
	static bool IsDirectChaseRegion(
		ECombinedMannequinRangeRegion Region);
	
	// 관측자와 수신 마네킹 사이에 허용하는 최대 수평 거리다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Investigation", meta = (ClampMin = "0.0", Units = "cm"))
	float SharedReportRadius = 2000.0f;

	// 3번 마네킹이 조사에 사용할 수 있는 관측의 최대 경과 시간이다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Investigation", meta = (ClampMin = "0.0", Units = "s"))
	float SharedReportMaxAge = 4.0f;

	// 새 목표와 기존 목표를 같은 조사 지점으로 볼 최대 거리다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Investigation", meta = (ClampMin = "0.0", Units = "cm"))
	float InvestigationLocationTolerance = 150.0f;

	// 플레이어 직접 관측의 최대 수평 거리다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Sight", meta = (ClampMin = "0.0", Units = "cm"))
	float MannequinSightRadius = 1500.0f;

	// 마네킹 정면을 기준으로 한 시야각의 절반이다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Sight", meta = (ClampMin = "0.0", ClampMax = "180.0", Units = "deg"))
	float MannequinSightHalfAngle = 60.0f;

	// 직접 관측과 배회를 허용하는 최대 높이 차이다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Sight", meta = (ClampMin = "0.0", Units = "cm"))
	float MannequinSightMaximumHeightDifference = 300.0f;

	// 마네킹 주변에서 배회 목적지를 찾는 반경이다.
	UPROPERTY(EditAnywhere, Category = "Combined AI|Roaming", meta = (ClampMin = "0.0", Units = "cm"))
	float RoamingSearchRadius = 800.0f;

	// 다음 배회 목적지 탐색을 허용하는 월드 시각이다.
	double NextRoamingQueryTime = 0.0;
	
	// 현재 마네킹에 적용 중인 범위다.
	ECombinedMannequinRangeRegion ActiveRangeRegion = ECombinedMannequinRangeRegion::Unknown;
	
	// 직접 추격이 마지막으로 허용됐던 플레이어 좌표다.
	FVector LastDirectChaseLocation = FVector::ZeroVector;
};
