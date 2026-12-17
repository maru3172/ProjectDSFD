// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputActionValue.h"
#include "MultiplayMannequinTypes.h"
#include "MannequinTrackingTypes.h"
#include "MannequinAICharacter.generated.h"

class UInputAction;
class UInputMappingContext;
class APlayerCharacter;
class UPrimitiveComponent;
class UFootstepSynthComponent;
class UTextRenderComponent;
struct FMannequinAITuningRow;

UCLASS()
class PROJECTPROJECT01_API AMannequinAICharacter : public ACharacter
{
	GENERATED_BODY()
	friend struct FProjectCheckpointAI;
	friend class FProjectReviewSingleAIStateTest;

public:
	// Sets default values for this character's properties
	AMannequinAICharacter();

	// 숫자 키 0~9에 대응하는 서버 권한 슬롯이다. -1은 선택 대상이 아님을 뜻한다.
	UFUNCTION(BlueprintPure, Category = "Multiplayer|Mannequin")
	int32 GetControlSlot() const;

	/** 로컬 플레이어가 마네킹 역할일 때만 머리 위 슬롯 번호를 표시한다. */
	void RefreshControlSlotLabelVisibility();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

public:	
	// Called every frame
	virtual void Tick(float DeltaTime) override;
	virtual void CalcCamera(float DeltaTime, struct FMinimalViewInfo& OutResult) override;
	virtual void FaceRotation(FRotator NewControlRotation, float DeltaTime = 0.0f) override;
	virtual void NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp,
		bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit) override;

	// Called to bind functionality to input
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override;

	// 기존 AI 서비스가 사용하는 애니메이션 정지 상태다. 이동 권한은 변경하지 않는다.
	void SetFrozen(bool bFrozen);

	/** 서버가 DataTable의 검증된 마네킹 수치를 적용한다. */
	void ApplyMannequinTuning(const FMannequinAITuningRow& Tuning);

	// MultiplayTest 서버만 호출한다. 생존자 시야 정지는 이동 권한까지 중지하고 모든 클라이언트에 복제한다.
	void SetFrozenBySurvivorVision(bool bFrozen);

	UFUNCTION(BlueprintPure, Category = "Multiplayer|Mannequin")
	bool IsFrozenBySurvivorVision() const { return bFrozenBySurvivorVision; }

	/** MultiplayTest 서버가 직접 조작 시작과 종료를 관리합니다. */
	void SetManualControlEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Multiplayer|Mannequin")
	bool IsManualControlEnabled() const { return bManualControlEnabled; }

	/** MultiplayTest 전용 영구 명령입니다. 싱글 Behavior Tree에서는 사용하지 않습니다. */
	void SetMultiplayCommand(EMultiplayMannequinCommand NewCommand);

	UFUNCTION(BlueprintPure, Category = "Multiplayer|Mannequin")
	EMultiplayMannequinCommand GetMultiplayCommand() const { return MultiplayCommand; }

	/** Affixes (ProjectAffixRuntime): one combined speed scale, a coloured glow cue, and A02 heat (0..1). Server sets them. */
	void SetAffixSpeedScale(float Scale);
	float GetAffixSpeedScale() const { return AffixSpeedScale; }
	/** Custom game personal handicap of the mannequin player (server): kept apart from the affix scale. */
	void SetPlaygroundSpeedScale(float Scale);
	float GetPlaygroundSpeedScale() const { return PlaygroundSpeedScale; }
	/** Custom game spreading fire (server): a body in the fire moves at 60 %. */
	void SetPlaygroundFireSlow(bool bSlow);
	bool IsPlaygroundFireSlowed() const { return bPlaygroundFireSlow; }
	/** Custom game pair gaze (Docs/CustomGamePlayground.md 15): this body freezes only while both survivors watch it. Marked
	 *  above the head for everyone. Server sets it; the game mode applies the rule. */
	void SetPlaygroundPairGaze(bool bPairGaze);
	bool IsPlaygroundPairGaze() const { return bPlaygroundPairGaze; }
	float GetBaseWalkSpeed() const { return MannequinWalkSpeed; }
	void SetAffixCue(const FLinearColor& Color, float Strength);
	/** The visible affix/item cue (spark, heat, frost, red glow) on this body; alpha is the strength (0 = none). */
	FColor GetAffixCue() const { return AffixCue; }
	void SetAffixHeat(float Heat) { AffixHeat = FMath::Clamp(Heat, 0.0f, 1.0f); }
	float GetAffixHeat() const { return AffixHeat; }
	/** A08: a floor beam the length of this body's detection reach, pointing where it faces. */
	void SetAffixBeam(bool bOn, float Radius);
	/** Item roguelike M01/M08: this body's footstep loudness (0 silent, 1 usual). Server sets it. */
	void SetRogueFootstepScale(float Scale) { RogueFootstepScale = FMath::Clamp(Scale, 0.0f, 2.0f); }
	float GetRogueFootstepScale() const { return RogueFootstepScale; }

	/** 마네킹 플레이어 HUD에 표시할 서버 권한 현재 행동입니다. */
	void SetMultiplayActivity(EMultiplayMannequinActivity NewActivity);

	UFUNCTION(BlueprintPure, Category = "Multiplayer|Mannequin")
	EMultiplayMannequinActivity GetMultiplayActivity() const { return MultiplayActivity; }

	/** 멀티 전체 AI의 접촉 피해 설정입니다. 직접 조작 중인 마네킹은 이 설정과 무관하게 피해를 줍니다. */
	void SetCatchDamageEnabled(bool bEnabled);
	bool ToggleCatchDamageEnabled();

	UFUNCTION(BlueprintPure, Category = "Multiplayer|Mannequin")
	bool IsCatchDamageEnabled() const { return bCatchDamageEnabled; }

	/** 싱글플레이 직접 조작 중 E 입력으로 다음 빙의 해제 시 실행할 추격 명령을 기록합니다. */
	bool QueuePostPossessionChaseCommand();

	/** 빙의 해제 직후 서버가 기록된 추격 또는 정지 명령을 활성화합니다. */
	void ActivatePostPossessionCommand();

	bool ShouldHoldPostPossessionCommand() const;
	bool ShouldChasePostPossessionCommand() const;
	FString GetDiagnosticCommandState() const;
	void GetDiagnosticAppliedTuning(struct FMannequinAITuningRow& OutTuning) const;
	
	// 발소리 함수
	UFUNCTION(BlueprintCallable, Category = "Audio|Footstep")
	void PlayFootstep(FName FootBoneName);
	
	// 플레이어 관측 정보
	// 현재 마네킹이 보관 중인 플레이어 관측 정보를 반환한다.
	const FMannequinPlayerObservation& GetPlayerObservation() const
	{
		return PlayerObservation;
	}
	
	// 플레이어를 직접 확인한 시점의 정보를 저장한다.
	void UpdatePlayerObservation(const FVector& PlayerLocation, const FVector& PlayerVelocity, double ObservationTime);
	
	// 마지막 관측 정보를 이용해 계산한 예상 위치를 저장한다.
	void SetPredictedPlayerLocation(const FVector& PredictedLocation);
	
	// 마네킹이 현재 플레이어를 직접 보고 있는지 기록한다.
	void SetPlayerDirectlyVisible(bool bDirectlyVisible);
	
	// 플레이어가 현재 이 마네킹을 직접 바라보고 있는지 기록한다.
	void SetObservedByPlayer(bool bObserved);
	
	// 플레이어 시선 때문에 현재 멈춰 있는지 반환한다.
	bool IsObservedByPlayer() const
	{
		return bObservedByPlayer;
	}
	
	// 현재 마네킹이 정지한 원인을 반환한다.
	EMannequinStopReason GetStopReason() const
	{
		return CurrentStopReason;
	}
	
	// 현재 플레이어 시야 정지가 시작된 월드 시각을 반환한다.
	double GetPlayerSightStopStartTime() const
	{
		return PlayerSightStopStartTime;
	}
	
	// 플레이어 시야로 마지막 정지 상태를 갱신한 월드 시각을 반환한다.
	double GetLastPlayerSightStopTime() const
	{
		return LastPlayerSightStopTime;
	}
	
	// 현재 플레이어 시야 정지를 간접 단서로 사용할 수 있는지 반환한다.
	bool HasActivePlayerSightStopClue() const
	{
		return
			bObservedByPlayer &&
			CurrentStopReason == EMannequinStopReason::PlayerSight &&
			PlayerSightStopStartTime >= 0.0;
	}
	
	// 마지막 관측 이후 경과 시간에 따라 신뢰도를 갱신한다.
	void UpdatePlayerObservationConfidence(double CurrentTime, float ObservationLifetime);
	
	// 아직 사용할 수 있는 관측 정보가 있는지 반환한다.
	bool HasActivePlayerObservation() const;
	
	// PlayerObservation 초기화 함수
	void ClearPlayerObservation();
	
	// 현재 마네킹의 추적 역할을 저장한다.
	void SetTrackingTier(
		ETwoStageMannequinTier NewTrackingTier
		);
	
	// 현재 마네킹의 추적 역할을 반환한다.
	ETwoStageMannequinTier GetTrackingTier() const
	{
		return CurrentTrackingTier;
	}
	
	// Blueprint 에서 설정한 0 차 분산 배회 설정을 반환한다.
	const FMannequinRoamingDistributionSettings& GetRoamingDistributionSettings() const
	{
		return RoamingDistributionSettings;
	}
	
	// 중앙 시스템이 결정한 분산 배회 목적지를 저장한다.
	void SetRoamingDistributionAssignment(const FMannequinRoamingDistributionAssignment& NewAssignment);
	
	// 시야 정지 중에는 분산 배정의 만료 시간을 멈춘다.
	// ex) 15 초 배정에서 4 초 이동 후, 6 초 동안 정지하면, 시선을 뗀 뒤에도 11 초가 남게되는 것.
	void SetRoamingDistributionPaused(bool bPaused, double CurrentTime);
	
	// 현재 저장된 분산 배회 목적지를 제거한다.
	void ClearRoamingDistributionAssignment();
	
	// 현재 사용할 수 있는 분산 배회 목적지가 있는지 반환한다.
	bool HasActiveRoamingDistributionAssignment(double CurrentTime) const
	{
		return RoamingDistributionAssignment.IsActive(CurrentTime);
	}
	
	// 현재 분산 배회 목적지를 반환한다.
	const FMannequinRoamingDistributionAssignment& GetRoamingDistributionAssignment() const
	{
		return RoamingDistributionAssignment;
	}
	
	// 현재 시각에 새로운 분산 배정을 요청할 수 있는지 반환한다.
	bool CanRequestRoamingDistribution(double CurrentTime) const;
	
	// 마지막 분산 후보 검사 시각을 기록한다.
	void MarkRoamingDistributionEvaluation(double EvaluationTime);
	
	// 중앙 관리자가 결정한 3 차 탐색 배정을 저장한다.
	void SetTertiaryAssignment(
		const FMannequinTertiaryAssignment& NewAssignment
		);
	
	// 현재 저장된 3 차 탐색 배정을 제거한다.
	void ClearTertiaryAssignment();
	
	// 현재 시각을 기준으로 사용할 수 있는 3 차 탐색 배정인지 반환한다.
	bool HasActiveTertiaryAssignment(double CurrentTime) const
	{
		return TertiaryAssignment.IsActive(CurrentTime);
	}
	
	// 현재 중앙 관리자로부터 받은 3 차 탐색 배정을 반환한다.
	const FMannequinTertiaryAssignment& GetTertiaryAssignment() const
	{
		return TertiaryAssignment;
	}
	
	// 현재 3 차 배정 목표에 도착한 뒤 주변 탐색을 시작한다.
	bool BeginTertiarySearch(double SearchStartTime);
	
	// 현재 3 차 배정에 대한 플레이어 발견 또는 탐색 실패 결과를 저장한다.
	bool CompleteTertiarySearch(
		EMannequinTertiarySearchResult SearchResult,
		double CompletionTime
		);
	
	// 목표에서 다시 멀어졌거나 배정이 바뀌기 전에 진행 중인 현장 탐색을 취소한다.
	void CancelTertiarySearch();
	
	// 현재 저장된 3 차 탐색 진행·완료 상태를 반환한다.
	const FMannequinTertiarySearchState& GetTertiarySearchState() const
	{
		return TertiarySearchState;
	}
	
	// 지금까지 연속으로 완료한 3 차 탐색 실패 횟수를 반환한다.
	int32 GetTertiarySearchFailureCount() const
	{
		return TertiarySearchFailureCount;
	}
	
	// 새 직접 관측 정보를 얻었을 때 누적 탐색 실패 횟수를 초기화한다.
	void ResetTertiarySearchFailureCount();

private:
	friend class AMultiplayTestGameMode;
	friend class FProjectCustomRulesHideAndSeekWavesTest;
	friend class FProjectCustomRulesGazeRulesTest;
	friend class FProjectMannequinCameraTest;
	void SetControlSlotForGameMode(int32 InControlSlot);

	UPROPERTY(ReplicatedUsing = OnRep_ControlSlot, EditInstanceOnly, BlueprintReadOnly, Category = "Multiplayer|Mannequin",
		meta = (AllowPrivateAccess = "true", ClampMin = "-1", ClampMax = "9", UIMin = "-1", UIMax = "9"))
	int32 ControlSlot = -1;

	UPROPERTY(VisibleAnywhere, Category = "Multiplayer|Mannequin")
	TObjectPtr<UTextRenderComponent> ControlSlotLabel;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> IMC_MannequinControl;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> IA_MannequinMove;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> IA_MannequinLook;

	/** Gamepad left stick for direct control (Docs/Gamepad.md 2), made at run time. */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> PadMoveContext;

	UPROPERTY(ReplicatedUsing = OnRep_SurvivorVisionFrozen, VisibleInstanceOnly,
		Category = "Multiplayer|Mannequin")
	bool bFrozenBySurvivorVision = false;

	// 서버에서 DataTable로 설정하고, 조종 중인 클라이언트에도 복제하는 이동 속도(cm/s)다.
	UPROPERTY(ReplicatedUsing = OnRep_MannequinWalkSpeed, VisibleInstanceOnly,
		Category = "Multiplayer|Mannequin", meta = (ClampMin = "0.0", Units = "cm/s"))
	float MannequinWalkSpeed = 600.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MannequinWalkSpeed)
	float AffixSpeedScale = 1.0f;
	UPROPERTY(ReplicatedUsing = OnRep_MannequinWalkSpeed)
	float PlaygroundSpeedScale = 1.0f;
	UPROPERTY(ReplicatedUsing = OnRep_MannequinWalkSpeed)
	bool bPlaygroundFireSlow = false;
	UPROPERTY(ReplicatedUsing = OnRep_PlaygroundPairGaze)
	bool bPlaygroundPairGaze = false;
	UPROPERTY(VisibleAnywhere, Category = "Multiplayer|Mannequin")
	TObjectPtr<UTextRenderComponent> PairGazeLabel;
	UFUNCTION()
	void OnRep_PlaygroundPairGaze();
	UPROPERTY(Replicated)
	float RogueFootstepScale = 1.0f;
	// RGB colour, A = strength. Zero alpha: no cue.
	UPROPERTY(ReplicatedUsing = OnRep_AffixCue)
	FColor AffixCue = FColor(0, 0, 0, 0);
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> AffixCueLight;
	float AffixHeat = 0.0f;
	UPROPERTY(ReplicatedUsing = OnRep_AffixBeam)
	float AffixBeamRadius = 0.0f;
	UPROPERTY(Transient)
	TObjectPtr<class USpotLightComponent> AffixBeamLight;

	UPROPERTY(ReplicatedUsing=OnRep_ManualControlEnabled, VisibleInstanceOnly, Category = "Multiplayer|Mannequin")
	bool bManualControlEnabled = false;
	UFUNCTION()
	void OnRep_ManualControlEnabled();
	void ApplyManualRotationSettings();
	bool bHasSavedRotationSettings = false;
	bool bSavedUseControllerYaw = false;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Multiplayer|Mannequin")
	EMultiplayMannequinCommand MultiplayCommand = EMultiplayMannequinCommand::Patrol;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Multiplayer|Mannequin")
	EMultiplayMannequinActivity MultiplayActivity = EMultiplayMannequinActivity::Patrolling;

	UPROPERTY(Replicated, VisibleInstanceOnly, Category = "Multiplayer|Mannequin")
	bool bCatchDamageEnabled = true;

	enum class EPostPossessionCommand : uint8
	{
		None,
		HoldPosition,
		ChaseNearestSurvivor
	};

	/** E 입력이 있었는지 서버에서만 보관하는 다음 빙의 해제용 명령입니다. */
	bool bPostPossessionChaseCommandQueued = false;
	EPostPossessionCommand ActivePostPossessionCommand = EPostPossessionCommand::None;

	UPROPERTY(Transient)
	bool bLegacyAnimationFrozen = false;

	UPROPERTY(Transient)
	TEnumAsByte<EMovementMode> MovementModeBeforeSurvivorVisionFreeze = MOVE_Walking;

	UPROPERTY(Transient)
	uint8 CustomMovementModeBeforeSurvivorVisionFreeze = 0;

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void RegisterLocalInputMapping();
	void RefreshFrozenAnimationState();
	void ApplyMannequinWalkSpeed();
	void TryCatchSurvivor(AActor* OtherActor);
	void RemoveSeparatedCatchContacts();
	bool IsPostPossessionCommandActive() const;

	UFUNCTION()
	void OnRep_SurvivorVisionFrozen();

	UFUNCTION()
	void OnRep_MannequinWalkSpeed();

	UFUNCTION()
	void OnRep_AffixCue();
	UFUNCTION()
	void OnRep_AffixBeam();

	UFUNCTION()
	void OnRep_ControlSlot();

	/** 같은 접촉 동안 포획이 반복 차감되지 않도록 서버에서만 보관합니다. */
	TArray<TWeakObjectPtr<APlayerCharacter>> CaughtSurvivorsInCurrentContact;

	/** 단단한 플라스틱 물체가 대리석을 밟는 합성 공간 효과음입니다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Audio|Footstep", meta=(AllowPrivateAccess = "true"))
	TObjectPtr<UFootstepSynthComponent> FootstepSFXComponent;
	
	// 사운드 트레이스 설정 변수들
	// 기본 발소리 사운드
	UPROPERTY(EditDefaultsOnly, Category = "Audio|Footstep")
	TObjectPtr<class USoundBase> DefaultFootstepSound;
	
	// 지금은 사용할 필요가 없다.
	// 발소리의 거리별 감소 설정
	// 사운드의 개수와 관계없이 소리가 발생한 위치와 청취자 사이의 거리에 따라 볼륨이 감소하는 방식 등을 설정
	UPROPERTY(EditDefaultsOnly, Category = "Audio|Footstep")
	TObjectPtr<class USoundAttenuation> FootstepAttenuation;
	UPROPERTY(Transient) TObjectPtr<class USoundAttenuation> OccludedFootstepAttenuation;
	UPROPERTY(Transient) TObjectPtr<class USoundAttenuation> OcclusionFootstepSource;
	
	// 발 위치에서 위쪽으로 트레이스를 시작할 거리
	UPROPERTY(EditDefaultsOnly, Category = "Audio|Footstep", meta = (ClampMin = "0.0", Units = "cm"))
	float FootstepTraceUpDistance = 20.0f;
	
	// 트레이스 시작 위치에서 아래쪽으로 검사할 거리
	UPROPERTY(EditDefaultsOnly, Category = "Audio|Footstep", meta = (ClampMin = "0.0", Units = "cm"))
	float FootstepTraceDownDistance = 60.0f;
	
	// 발소리가 연속으로 재생되지 않도록 하는 최소 시간 간격 - 애니메이션 등의 영향으로 발소리가 너무 짧은 간격으로 중복 재생되는 현상을 방지하기 위한 값
	UPROPERTY(EditDefaultsOnly, Category = "Audio|Footstep", meta = (ClampMin = "0.0", Units = "s"))
	float MinimumFootstepInterval = 0.05f;
	
	// 마지막으로 발소리를 재생한 시간
	double LastFootstepTimeSeconds = -1.0;
	
	// 플레이어가 현재 이 마네킹을 직접 바라보고 있는지
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	bool bObservedByPlayer = false;
	
	// 현재 마네킹이 정지한 원인
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	EMannequinStopReason CurrentStopReason = EMannequinStopReason::None;
	
	// 현재 플레이어 시야 정지가 시작된 월드 시각
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	double PlayerSightStopStartTime = -1.0;
	
	// 플레이어 시야로 마지막 정지 상태를 갱신한 월드 시각
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	double LastPlayerSightStopTime = -1.0;
	
	// 이 마네킹이 마지막으로 직접 확인한 플레이어 정보
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	FMannequinPlayerObservation PlayerObservation;
	
	// 현재 중앙 추적 시스템에서 사용하는 0·1·2·3 차 역할
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	ETwoStageMannequinTier CurrentTrackingTier = ETwoStageMannequinTier::Roaming;
	
	// Blueprint 에서 조절하는 0 차 분산 배회 설정
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI|Roaming Distribution", meta = (AllowPrivateAccess = "true"))
	FMannequinRoamingDistributionSettings RoamingDistributionSettings;
	
	// 현재 중앙 시스템으로부터 받은 분산 배회 목적지
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Roaming Distribution")
	FMannequinRoamingDistributionAssignment RoamingDistributionAssignment;
	
	// 분산 후보 생성을 마지막으로 시도한 월드 시각
	double LastRoamingDistributionEvaluationTime = -1.0;
	
	// 중앙 관리자로부터 받은 현재 3 차 탐색 위치와 근거 정보
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	FMannequinTertiaryAssignment TertiaryAssignment;
	
	// 현재 3 차 배정에 대한 목표 도착·탐색 진행·완료 정보
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	FMannequinTertiarySearchState TertiarySearchState;
	
	// 플레이어를 발견하지 못하고 끝난 연속 3 차 탐색 횟수
	UPROPERTY(Transient, VisibleInstanceOnly, Category = "AI|Tracking")
	int32 TertiarySearchFailureCount = 0;
};
