// File: Source/ProjectProject01/Public/HelperRearGuardCharacter.h
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "HelperPartnerMetrics.h"
#include "HelperRearGuardCharacter.generated.h"

class APawn;
class APlayerCharacter;
class UFootstepSynthComponent;
struct FHelperTuningRow;

/**
 * 모델이 연결되기 전에도 독립적으로 동작하는 후방 경계 조력자 프로토타입입니다.
 * 플레이어 뒤를 따라가며 자신의 시야에서 천사를 감지합니다.
 */
UCLASS(BlueprintType, Blueprintable)
class PROJECTPROJECT01_API AHelperRearGuardCharacter : public ACharacter
{
	GENERATED_BODY()
	friend struct FProjectCheckpointAI;
	friend class FProjectReviewSingleAIStateTest;
	friend class FProjectReviewAsyncStateTest;

public:
	AHelperRearGuardCharacter();

	/** 서버가 DataTable의 검증된 조력자 수치를 적용한다. */
	void ApplyHelperTuning(const FHelperTuningRow& Tuning);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;

	/**
	 * 반응형(기본)과 비교용 단순 동행 사이를 바꾼다. 서버(싱글은 자기 자신)만 바꾼다.
	 * bRememberForSession이면 이번 실행의 다음 판(레벨을 다시 열어도)에도 같은 모드로 시작한다.
	 */
	void SetPartnerMode(EHelperPartnerMode NewMode, bool bRememberForSession = false);
	EHelperPartnerMode GetPartnerMode() const { return PartnerMode; }

	/** 자동 비교 시뮬레이션(봇이 플레이어를 몬다): 자동 테스트 중에도 지표를 모으고 PartnerMetricsBot.csv에 따로 쓴다. */
	void EnablePartnerMetricsForBotRun() { bPartnerMetricsBotRun = true; }
	/** 시뮬레이션이 시간 제한으로 끝낼 때 결과 이름(예: Timeout)을 붙여 기록한다. */
	void EndPartnerMetricsRun(const TCHAR* Result) { FinishPartnerMetrics(Result); }
	bool HasWrittenPartnerMetrics() const { return bPartnerMetricsWritten; }
	const FHelperPartnerMetrics& GetPartnerMetrics() const { return PartnerMetrics; }
	/** 비교 시뮬레이션용: 끄면 12-17 이전 반응형(자기 뒤쪽 180°만 봄)으로 돈다. */
	void SetPrioritizePlayerBlindSpots(bool bEnabled) { bPrioritizePlayerBlindSpots = bEnabled; }

	/** 조력자의 이동 반대 방향 커버 범위 안 실제 시야와 장애물 가림을 모두 통과했는지 확인합니다. */
	UFUNCTION(BlueprintPure, Category = "Helper Rear Guard")
	bool CanObserveActor(const AActor* TargetActor) const;

	/** 디버그 표시와 시야 판정에 사용하는 조력자의 월드 위치입니다. */
	UFUNCTION(BlueprintPure, Category = "Helper Rear Guard")
	FVector GetGuardViewOrigin() const;

	/** AIController가 NavMesh 이동에 사용할 플레이어 이동 방향 반대편 목표 위치를 반환합니다. */
	UFUNCTION(BlueprintPure, Category = "Helper Rear Guard")
	bool GetFollowTargetLocation(FVector& OutFollowTarget) const;

	/** 최소 이격 거리를 지키기 위해 AIController가 사용할 수 있는 최대 도착 허용 반경입니다. */
	UFUNCTION(BlueprintPure, Category = "Helper Rear Guard")
	float GetMaximumFollowAcceptanceRadius() const;

	/** 현재 실제 감시 시야의 중심 방향을 반환합니다. 시야는 이동 반대 방향의 커버 범위를 넘지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "Helper Rear Guard")
	bool GetGuardViewDirection(FVector& OutViewDirection) const;

	/** 지정한 플레이어를 실제로 따르는 조력자인지 반환합니다. */
	bool IsGuardingPlayer(const APawn* PlayerPawn) const;
	void GetDiagnosticAppliedTuning(struct FHelperTuningRow& OutTuning) const;
	bool IsDiagnosticRetreatLocked() const { return bFollowDistanceLocked; }
	/** Only a contact confirmed during actual retreat movement may consume a death count. */
	bool CanApplyRetreatPushToPlayer(const APlayerCharacter* Player) const;

	/** 싱글플레이 스태미나 규칙이 사용하는 현재 실제 시야 반각입니다. */
	float GetCurrentGuardSightHalfAngleDegrees() const;
	float GetConfiguredGuardSightHalfAngleDegrees() const
	{
		return FMath::Clamp(GuardHalfAngleDegrees, 0.0f, FMath::Clamp(GuardSearchHalfAngleDegrees, 0.0f, 180.0f));
	}
	float GetStaminaVisionDrainMultiplier() const { return FMath::Max(0.0f, StaminaVisionDrainMultiplier); }
	float GetStaminaVisionRecoveryMultiplier() const { return FMath::Max(0.0f, StaminaVisionRecoveryMultiplier); }
	void ReduceCurrentGuardSightHalfAngle(float Degrees);
	void RestoreCurrentGuardSightHalfAngle(float Degrees);

protected:
	/** 최소 50m 이격을 위한 목표 수평 거리(cm)입니다. 50cm 도착 허용 여유를 포함합니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float FollowDistance = 5050.0f;

	/** 조력자가 플레이어에게 접근할 수 있는 최소 수평 거리(cm)입니다. 5000cm는 50m입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float MinimumFollowSeparation = 5000.0f;

	/** 조력자 시야의 최대 거리(cm)입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard", meta = (ClampMin = "1.0", UIMin = "1.0"))
	float GuardSightRadius = 1500.0f;

	/** 실제 감시 부채꼴 한쪽의 시야각입니다. 기본값 60도는 총 120도이며 커버 범위를 넘지 않게 제한됩니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard", meta = (ClampMin = "0.0", ClampMax = "180.0", UIMin = "0.0", UIMax = "180.0"))
	float GuardHalfAngleDegrees = 60.0f;

	/** 실제 시야 중심이 이동 반대 방향으로부터 회전할 수 있는 커버 범위의 한쪽 각도입니다. 기본값 90도는 총 180도입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard", meta = (ClampMin = "1.0", ClampMax = "180.0", UIMin = "1.0", UIMax = "180.0"))
	float GuardSearchHalfAngleDegrees = 90.0f;

	UPROPERTY(VisibleInstanceOnly, SaveGame, Category = "Helper Rear Guard|Stamina", meta = (ClampMin = "0.0", Units = "deg"))
	float CurrentGuardHalfAngleDegrees = 60.0f;

	UPROPERTY(VisibleInstanceOnly, Category = "Helper Rear Guard|Stamina", meta = (ClampMin = "0.0"))
	float StaminaVisionDrainMultiplier = 1.0f;

	UPROPERTY(VisibleInstanceOnly, Category = "Helper Rear Guard|Stamina", meta = (ClampMin = "0.0"))
	float StaminaVisionRecoveryMultiplier = 1.0f;

	/** 실제 시야 중심 변경을 누적하는 시간창입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Vision Retreat", meta = (ClampMin = "0.0", Units = "s"))
	float VisionDirectionChangeWindowSeconds = 3.0f;

	/** 시간창 안에서 후방 이격을 시작할 유효 시야 중심 변경 최소 횟수입니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Vision Retreat", meta = (ClampMin = "1"))
	int32 VisionDirectionChangeRequiredCount = 5;

	/** 이 각도 이상 실제 시야 중심이 바뀔 때만 유효 변경 한 번으로 기록합니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Vision Retreat", meta = (ClampMin = "0.0", Units = "deg"))
	float VisionDirectionChangeThresholdDegrees = 5.0f;

	/** 게임 중 조력자 시야 부채꼴을 노란색으로 표시합니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard")
	bool bDrawGuardDebug = true;

	/** 시작 모드. 실행 인자 -PartnerMode=Simple|Reactive 또는 이번 실행에서 F7로 고른 모드가 우선한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Partner Mode")
	EHelperPartnerMode PartnerMode = EHelperPartnerMode::Reactive;

	/** 이 거리(cm) 안, 같은 층에서 플레이어가 보고 있지 않은 마네킹을 사각지대 위협으로 본다(반응형 시선 선택과 지표가 같은 기준). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Partner Metrics", meta = (ClampMin = "0.0", Units = "cm"))
	float BlindThreatRadius = 2000.0f;

	/**
	 * 반응형: 플레이어가 보고 있지 않은 가까운 마네킹이 파트너 시야 거리 안에 있으면, 뒤쪽 경계보다 먼저 그쪽을 본다
	 * (플레이어에게 가장 가까운 것부터, 벽에 가리지 않은 것). 없으면 이동 반대쪽 경계로 돌아간다.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Partner Mode")
	bool bPrioritizePlayerBlindSpots = true;

private:
	/** 플레이어 운동화 계열 음색을 공유하되 음량은 정확히 50%로 재생합니다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Helper Rear Guard|Footstep|SFX", meta=(AllowPrivateAccess = "true"))
	TObjectPtr<UFootstepSynthComponent> FootstepSFXComponent;

	bool RefreshGuardedPlayer();
	bool GetPlayerMovementDirection(FVector& OutMovementDirection) const;
	bool CalculateGuardViewDirection(FVector& OutViewDirection) const;
	void UpdateGuardViewDirection();
	float GetEffectiveGuardSightHalfAngleDegrees() const;
	float GetEffectiveGuardSearchHalfAngleDegrees() const;
	bool IsGuardedPlayerStationary() const;
	bool HasGuardedPlayerMovementInput() const;
	void UpdateVisionRetreatState();
	void BeginVisionRetreat(const FVector& CurrentViewDirection);
	void UpdateRetreatContact();
	void ResetVisionDirectionChangeTracking();
	/** 플레이어 위치에서 목표까지 벽이 있으면 벽 앞(플레이어가 보이는 쪽)으로 목표를 당깁니다. */
	FVector KeepTargetInPlayerSight(const FVector& Target) const;
	void UpdateLastPlayerMovementDirection();
	void DrawGuardDebug() const;
	/** 단순 동행: 플레이어 이동 방향과 상관없이 지금 있는 쪽에서 정해진 거리만 유지한다. */
	bool GetSimpleFollowTargetLocation(FVector& OutFollowTarget) const;
	/** 플레이어 사각지대의 가장 급한 마네킹 쪽 방향(파트너 눈 기준). 없으면 false. */
	bool FindPlayerBlindThreatDirection(FVector& OutDirection) const;
	/** 파트너 눈에서 대상까지 벽에 막히지 않는지(다른 마네킹 · 플레이어 · 파트너는 무시). 시야각은 보지 않는다. */
	bool HasClearLineTo(const AActor* TargetActor) const;
	/** 비교 지표를 약 0.1초마다 모으고, 판 결과가 나오면 CSV에 한 줄 쓴다(서버만). */
	void UpdatePartnerMetrics(float DeltaTime);
	void FinishPartnerMetrics(const TCHAR* Result);

	FHelperPartnerMetrics PartnerMetrics;
	float PartnerMetricsPendingSeconds = 0.0f;
	bool bPartnerMetricsWritten = false;
	bool bPartnerMetricsBotRun = false;
	friend class FProjectProject01HelperPartnerModeTest;

	UPROPERTY(Transient)
	TWeakObjectPtr<APawn> GuardedPlayer;

	/** 플레이어가 정지했을 때 사용할 마지막 유효 수평 이동 방향입니다. */
	UPROPERTY(SaveGame)
	FVector LastPlayerMovementDirection = FVector::ZeroVector;

	/** 플레이어가 정지해도 매 틱 마네킹 위치로 갱신하는 실제 노란색 시야 중심입니다. */
	UPROPERTY(SaveGame)
	FVector CurrentGuardViewDirection = FVector::ZeroVector;

	/** 다음 플레이어 이동 전까지 일반 추적 거리 갱신 대신 유지할 후방 이격 목표입니다. */
	UPROPERTY(SaveGame)
	FVector LockedRetreatTarget = FVector::ZeroVector;

	UPROPERTY(SaveGame)
	FVector LastRecordedGuardViewDirection = FVector::ZeroVector;
	TArray<double> VisionDirectionChangeTimes;
public:
	/** 12-24 complexity tool (measurement only): bytes held by the partner's containers. */
	SIZE_T GetDebugAllocatedSize() const { return VisionDirectionChangeTimes.GetAllocatedSize(); }
private:

	UPROPERTY(SaveGame)
	bool bFollowDistanceLocked = false;
	/** One push per retreat. Persist consumption, but never persist a pending contact. */
	UPROPERTY(SaveGame)
	bool bRetreatPushConsumed = true;
	FVector PreviousRetreatLocation = FVector::ZeroVector;
	bool bRetreatLocationInitialized = false;
	bool bRetreatContactConfirmed = false;
	friend class FProjectProject01HelperRetreatContactTest;
	friend class FProjectProject01HelperWallSightTest;

	UPROPERTY(SaveGame)
	bool bGuardHalfAngleInitialized = false;
};
