// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerCharacter.h"
#include "Components/SpotLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "ProjectCustomMatchRules.h"
#include "ProjectReplicationBudgetComponent.h"
#include "ProjectProject01TuningData.h"
#include "ProjectProject01LoginWidget.h"
#include "ProjectProject01GameInstance.h"
#include "ProjectProject01AuthSubsystem.h"
#include "ProjectProject01SaveSubsystem.h"
#include "PlayerFeedbackWidgets.h"
#include "HelperRearGuardCharacter.h"
#include "MannequinAICharacter.h"
#include "MultiplayTestGameMode.h"
#include "MultiplayTestPlayerController.h"
#include "ProjectProject01Tutorial.h"
#include "ProjectPracticeGameModeBase.h"

#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputModifiers.h"
#include "InputMappingContext.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/LevelStreaming.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

// 카메라 B 키 디버깅 관련
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "Net/UnrealNetwork.h"
#include "Components/PointLightComponent.h"
#include "ProjectAffixRuntime.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectGlobals.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "PlayerHeartbeatComponent.h"
#include "FootstepSynthComponent.h"
#include "PlayerInteractionComponent.h"
#include "ProjectMultiplayerRescue.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
	bool IsSinglePlayerGameModeClass(const UClass* GameModeClass)
	{
		return IsValid(GameModeClass) && GameModeClass->IsChildOf(AProjectPracticeGameModeBase::StaticClass());
	}

	bool UsesSinglePlayerRules(const UWorld* World)
	{
		if (!IsValid(World))
		{
			return false;
		}

		if (const AGameModeBase* GameMode = World->GetAuthGameMode(); IsValid(GameMode))
		{
			return IsSinglePlayerGameModeClass(GameMode->GetClass());
		}

		if (const AGameStateBase* GameState = World->GetGameState();
			IsValid(GameState) && IsSinglePlayerGameModeClass(GameState->GameModeClass))
		{
			return true;
		}

		// GameState가 아직 복제되기 전인 실제 로컬 싱글 시작 구간의 안전한 기본값이다.
		return World->GetNetMode() == NM_Standalone;
	}

	float CalculateNormalizedVisionRate(
		const float MaximumSightHalfAngleDegrees,
		const float MaximumStamina,
		const float CurrentStaminaRate,
		const float VisionRateMultiplier)
	{
		if (MaximumStamina <= KINDA_SMALL_NUMBER)
		{
			return 0.0f;
		}

		return FMath::Max(0.0f, MaximumSightHalfAngleDegrees) *
			(FMath::Max(0.0f, CurrentStaminaRate) / MaximumStamina) *
			FMath::Max(0.0f, VisionRateMultiplier);
	}

	bool TryConsumeFullStaminaUpdate(float& InOutStamina, const float DrainPerSecond, const float DeltaTime)
	{
		const float RequiredStamina = FMath::Max(0.0f, DrainPerSecond) * FMath::Max(0.0f, DeltaTime);
		if (InOutStamina + KINDA_SMALL_NUMBER < RequiredStamina)
		{
			return false;
		}
		InOutStamina = FMath::Max(0.0f, InOutStamina - RequiredStamina);
		return true;
	}

	float ConsumeStaminaAndGetDepletedTime(
		float& InOutStamina,
		const float DrainPerSecond,
		const float DeltaTime)
	{
		const float SafeDeltaTime = FMath::Max(0.0f, DeltaTime);
		if (DrainPerSecond <= 0.0f)
		{
			return InOutStamina <= KINDA_SMALL_NUMBER ? SafeDeltaTime : 0.0f;
		}

		const float TimeCoveredByStamina = FMath::Min(SafeDeltaTime, InOutStamina / DrainPerSecond);
		InOutStamina = FMath::Max(0.0f, InOutStamina - (DrainPerSecond * TimeCoveredByStamina));
		return SafeDeltaTime - TimeCoveredByStamina;
	}

	float GetRemainingTimeAfterVisionRecovery(
		const float VisionDeficit,
		const float VisionRecoveryPerSecond,
		const float DeltaTime)
	{
		const float SafeDeltaTime = FMath::Max(0.0f, DeltaTime);
		if (VisionDeficit <= KINDA_SMALL_NUMBER)
		{
			return SafeDeltaTime;
		}
		if (VisionRecoveryPerSecond <= 0.0f)
		{
			return 0.0f;
		}
		return FMath::Max(0.0f, SafeDeltaTime - (VisionDeficit / VisionRecoveryPerSecond));
	}

	FVector2D ResolveOppositeFallDirection(
		const FVector& ViewForward, const FVector& ViewRight, const FVector& ToHitSource)
	{
		const FVector SafeSource = ToHitSource.GetSafeNormal2D();
		if (SafeSource.IsNearlyZero())
		{
			return FVector2D(1.0f, 0.0f);
		}
		const float ForwardDot = FVector::DotProduct(ViewForward.GetSafeNormal2D(), SafeSource);
		const float RightDot = FVector::DotProduct(ViewRight.GetSafeNormal2D(), SafeSource);
		if (FMath::Abs(ForwardDot) >= FMath::Abs(RightDot))
		{
			// 앞에서 맞으면 뒤로(+Pitch), 뒤에서 맞으면 앞으로(-Pitch) 쓰러진다.
			return FVector2D(ForwardDot >= 0.0f ? 1.0f : -1.0f, 0.0f);
		}
		// 오른쪽에서 맞으면 왼쪽(-Roll), 왼쪽에서 맞으면 오른쪽(+Roll)으로 쓰러진다.
		return FVector2D(0.0f, RightDot >= 0.0f ? -1.0f : 1.0f);
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01StaminaRulesTest,
	"ProjectProject01.Player.StaminaRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01StaminaRulesTest::RunTest(const FString& Parameters)
{
	float MultiplayerRemainder = 0.04f;
	TestFalse(TEXT("Multiplayer rejects an update it cannot fully afford"),
		TryConsumeFullStaminaUpdate(MultiplayerRemainder, 5.0f, 0.01f));
	TestTrue(TEXT("Rejected multiplayer update preserves the remainder"),
		FMath::IsNearlyEqual(MultiplayerRemainder, 0.04f));

	float SingleStamina = 1.0f;
	const float DepletedTime = ConsumeStaminaAndGetDepletedTime(SingleStamina, 5.0f, 1.0f);
	TestTrue(TEXT("Single-player reaches zero stamina"), FMath::IsNearlyZero(SingleStamina));
	TestTrue(TEXT("Only time after depletion affects helper vision"), FMath::IsNearlyEqual(DepletedTime, 0.8f));

	const float RemainingRecoveryTime = GetRemainingTimeAfterVisionRecovery(0.75f, 1.5f, 1.0f);
	TestTrue(TEXT("Stamina receives only the time left after helper vision recovery"),
		FMath::IsNearlyEqual(RemainingRecoveryTime, 0.5f));
	TestTrue(TEXT("A full stamina drain per second drains a full helper half-angle per second"),
		FMath::IsNearlyEqual(CalculateNormalizedVisionRate(60.0f, 100.0f, 100.0f, 1.0f), 60.0f));
	TestTrue(TEXT("Default stamina drain maps proportionally to the helper half-angle"),
		FMath::IsNearlyEqual(CalculateNormalizedVisionRate(60.0f, 100.0f, 5.0f, 1.0f), 3.0f));
	TestTrue(TEXT("Default stamina recovery maps proportionally to the helper half-angle"),
		FMath::IsNearlyEqual(CalculateNormalizedVisionRate(60.0f, 100.0f, 3.0f, 1.0f), 1.8f));
	TestTrue(TEXT("Vision rate multiplier scales the normalized result"),
		FMath::IsNearlyEqual(CalculateNormalizedVisionRate(60.0f, 100.0f, 5.0f, 2.0f), 6.0f));
	TestTrue(TEXT("Zero maximum stamina is handled without division"),
		FMath::IsNearlyZero(CalculateNormalizedVisionRate(60.0f, 0.0f, 5.0f, 1.0f)));
	TestTrue(TEXT("Single-player game mode selects the single stamina rules"),
		IsSinglePlayerGameModeClass(AProjectPracticeGameModeBase::StaticClass()));
	TestFalse(TEXT("Multiplayer game mode does not select the single stamina rules"),
		IsSinglePlayerGameModeClass(AMultiplayTestGameMode::StaticClass()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectProject01DeathFallDirectionTest,
	"ProjectProject01.Player.DeathFallDirection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectProject01DeathFallDirectionTest::RunTest(const FString& Parameters)
{
	const FVector Forward = FVector::ForwardVector;
	const FVector Right = FVector::RightVector;
	TestEqual(TEXT("Front hit falls backward"), ResolveOppositeFallDirection(Forward, Right, Forward), FVector2D(1.0f, 0.0f));
	TestEqual(TEXT("Back hit falls forward"), ResolveOppositeFallDirection(Forward, Right, -Forward), FVector2D(-1.0f, 0.0f));
	TestEqual(TEXT("Right hit falls left"), ResolveOppositeFallDirection(Forward, Right, Right), FVector2D(0.0f, -1.0f));
	TestEqual(TEXT("Left hit falls right"), ResolveOppositeFallDirection(Forward, Right, -Right), FVector2D(0.0f, 1.0f));
	TestEqual(TEXT("A diagonal uses its dominant side"),
		ResolveOppositeFallDirection(Forward, Right, FVector(0.2f, -1.0f, 0.0f)), FVector2D(0.0f, 1.0f));
	return true;
}
#endif

// =========================================================================================================================
// 카메라 B 키 디버깅 관련
// =========================================================================================================================

// SetupView는 GameThread에서 렌더링용 View에만 적용된다.
// SetupViewPoint/SetupViewProjectionMatrix를 변경하지 않아 AI의 투영은 유지된다.
class FProjectProject01TopViewExtension final : public FWorldSceneViewExtension
{
public:
    FProjectProject01TopViewExtension(const FAutoRegister& AutoRegister, APlayerCharacter* InPlayer)
        : FWorldSceneViewExtension(AutoRegister, InPlayer->GetWorld()), Player(InPlayer)
    {
    }

    virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override
    {
        APlayerCharacter* Owner = Player.Get();
        if (!IsValid(Owner) || !Owner->IsLocallyControlled() ||
            InView.bIsSceneCapture || InView.ViewActor.ActorUniqueId != Owner->GetUniqueID())
        {
            return;
        }

        UWorld* PlayerWorld = Owner->GetWorld();
        UCameraComponent* DebugCamera = Owner->DebugTopViewCamera.Get();
        const bool bUseTopView = IsValid(PlayerWorld) && PlayerWorld->WorldType == EWorldType::PIE &&
            Owner->bUseTopViewInPIE && IsValid(DebugCamera);
        if (bUseTopView != bWasTopView)
        {
            InView.bCameraCut = true;
            bWasTopView = bUseTopView;
        }
        if (!bUseTopView)
        {
            return;
        }

        // 렌즈/FOV는 기존 화면 설정을 유지하고 관찰 위치와 방향만 교체한다.
        InView.ViewLocation = DebugCamera->GetComponentLocation();
        InView.ViewRotation = DebugCamera->GetComponentRotation();
        InView.UpdateViewMatrix();
        InView.CullingOrigin = InView.ViewLocation;
        InView.bHasNearClippingPlane = InView.ViewMatrices.GetWorldToClip().GetFrustumNearPlane(InView.NearClippingPlane);

        // GameThread에서 실제 표시할 화면의 역행렬을 다음 입력 처리에 제공한다.
        Owner->DebugClipToWorld = InView.ViewMatrices.GetClipToWorld();
        Owner->DebugViewRect = InView.UnscaledViewRect;
        Owner->bHasDebugView = true;
    }

private:
    // 프레임 끝까지 렌더러가 확장을 보관해도 Pawn 수명을 연장하지 않는다.
    TWeakObjectPtr<APlayerCharacter> Player;
    bool bWasTopView = false;
};

// =========================================================================================================================
// 기본 설정
// =========================================================================================================================

// Sets default values
APlayerCharacter::APlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
 	// Set this character to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;
	CreateDefaultSubobject<UProjectReplicationBudgetComponent>(TEXT("Replication Budget"));

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Spring Arm"));
	SpringArm->SetupAttachment(RootComponent);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm);
	// Custom game flashlight (off unless the rule is on): a soft, steady beam along the view; no shadows, no flicker.
	PlaygroundFlashlightBeam = CreateDefaultSubobject<USpotLightComponent>(TEXT("Playground Flashlight"));
	PlaygroundFlashlightBeam->SetupAttachment(Camera);
	PlaygroundFlashlightBeam->SetIntensityUnits(ELightUnits::Candelas);
	PlaygroundFlashlightBeam->SetIntensity(60.f);
	PlaygroundFlashlightBeam->SetLightColor(FLinearColor(1.f, .92f, .78f));
	PlaygroundFlashlightBeam->SetInnerConeAngle(12.f);
	PlaygroundFlashlightBeam->SetOuterConeAngle(ProjectPlaygroundRules::FlashlightHalfAngleDegrees);
	PlaygroundFlashlightBeam->SetAttenuationRadius(ProjectPlaygroundRules::FlashlightRangeCm);
	PlaygroundFlashlightBeam->SetCastShadows(false);
	PlaygroundFlashlightBeam->SetVisibility(false);
	// Custom game escort: a soft, steady green light over the escapee's head, and "!" while it is frozen in fear.
	PlaygroundEscapeeMarker = CreateDefaultSubobject<UPointLightComponent>(TEXT("Playground Escapee Marker"));
	PlaygroundEscapeeMarker->SetupAttachment(RootComponent);
	PlaygroundEscapeeMarker->SetRelativeLocation(FVector(0.f, 0.f, 120.f));
	PlaygroundEscapeeMarker->SetIntensityUnits(ELightUnits::Candelas);
	PlaygroundEscapeeMarker->SetIntensity(8.f);
	PlaygroundEscapeeMarker->SetLightColor(FLinearColor(.45f, 1.f, .6f));
	PlaygroundEscapeeMarker->SetAttenuationRadius(260.f);
	PlaygroundEscapeeMarker->SetCastShadows(false);
	PlaygroundEscapeeMarker->SetVisibility(false);
	PlaygroundEscapeeFearLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Playground Escapee Fear"));
	PlaygroundEscapeeFearLabel->SetupAttachment(RootComponent);
	PlaygroundEscapeeFearLabel->SetRelativeLocation(FVector(0.f, 0.f, 135.f));
	PlaygroundEscapeeFearLabel->SetHorizontalAlignment(EHTA_Center);
	PlaygroundEscapeeFearLabel->SetVerticalAlignment(EVRTA_TextCenter);
	PlaygroundEscapeeFearLabel->SetWorldSize(48.f);
	PlaygroundEscapeeFearLabel->SetTextRenderColor(FColor(255, 190, 60));
	PlaygroundEscapeeFearLabel->SetText(FText::FromString(TEXT("!")));
	PlaygroundEscapeeFearLabel->SetCastShadow(false);
	PlaygroundEscapeeFearLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaygroundEscapeeFearLabel->SetVisibility(false);
	
	// 플레이어 심박수 관련 컴포넌트 연결
	HeartbeatComponent = CreateDefaultSubobject<UPlayerHeartbeatComponent>(TEXT("Heartbeat Component"));
	HeartbeatSFXComponent = CreateDefaultSubobject<UHeartbeatSynthComponent>(TEXT("Heartbeat SFX Component"));
	HeartbeatSFXComponent->SetupAttachment(RootComponent);
	PainGroanSFXComponent = CreateDefaultSubobject<UPainGroanSynthComponent>(TEXT("Pain Groan SFX Component"));
	PainGroanSFXComponent->SetupAttachment(RootComponent);
	BodyFallSFXComponent = CreateDefaultSubobject<UBodyFallSynthComponent>(TEXT("Body Fall SFX Component"));
	BodyFallSFXComponent->SetupAttachment(RootComponent);
	FootstepSFXComponent = CreateDefaultSubobject<UFootstepSynthComponent>(TEXT("Footstep SFX Component"));
	FootstepSFXComponent->SetupAttachment(RootComponent);
	FootstepSFXComponent->Configure(EProjectProject01FootstepStyle::MarbleSneaker, 0.85f, true);

	// 카메라 B 키 디버깅 관련
	static ConstructorHelpers::FObjectFinder<UInputAction> DebugCameraAction(
        TEXT("/Game/MyProject/Input/IA_Player_DebugCamera.IA_Player_DebugCamera"));
    if (DebugCameraAction.Succeeded())
    {
        IA_Player_DebugCamera = DebugCameraAction.Object;
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("Missing input action: /Game/MyProject/Input/IA_Player_DebugCamera"));
    }

    DebugTopViewCamera = CreateEditorOnlyDefaultSubobject<UCameraComponent>(TEXT("Debug Top View Camera"));
    if (DebugTopViewCamera)
    {
        DebugTopViewCamera->SetupAttachment(RootComponent);
        DebugTopViewCamera->SetAutoActivate(false);
        DebugTopViewCamera->bUsePawnControlRotation = false;
        DebugTopViewCamera->SetAbsolute(false, true, false);
        DebugTopViewCamera->SetRelativeLocation(FVector(0.0f, 0.0f, 5000.0f));
        DebugTopViewCamera->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
    }
	
	InteractionComponent = CreateDefaultSubobject<UPlayerInteractionComponent>(TEXT("Interaction Component"));
}

// Called when the game starts or when spawned
void APlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (IsValid(FootstepSFXComponent))
		FootstepSFXComponent->OnFootContact.AddUObject(this, &APlayerCharacter::HandleFootContact);

	if (UWorld* World = GetWorld(); IsValid(World) && World->GetNetMode() != NM_Client)
	{
		if (UProjectProject01TuningSubsystem* TuningSubsystem = World->GetSubsystem<UProjectProject01TuningSubsystem>())
		{
			FPlayerTuningRow PlayerTuning;
			if (TuningSubsystem->GetPlayerTuning(PlayerTuning))
			{
				ApplyPlayerTuning(PlayerTuning);
			}

			FMannequinAITuningRow MannequinTuning;
			if (TuningSubsystem->GetMannequinTuning(MannequinTuning))
			{
				ApplyMannequinTuning(MannequinTuning);
			}
		}
	}
	else if (IsValid(World) && World->GetNetMode() == NM_Client)
	{
		// Other players' replicated pawns never receive the owner-only ClientApplyPlayerTuning RPC, yet a
		// spectator renders their heartbeat, damage and death feedback. Use the same cooked tuning table here;
		// for the owning client the server RPC still arrives afterwards and remains authoritative.
		if (UProjectProject01TuningSubsystem* TuningSubsystem = World->GetSubsystem<UProjectProject01TuningSubsystem>())
		{
			FPlayerTuningRow PlayerTuning;
			if (TuningSubsystem->GetPlayerTuning(PlayerTuning))
			{
				ApplyPlayerTuningValues(PlayerTuning);
			}
		}
	}

    if(HasAuthority())
        if(auto* Mode=GetWorld()->GetAuthGameMode<AMultiplayTestGameMode>();Mode&&Mode->GetCustomMatchRules().bEnabled)
            SetRemainingDeathCountForGameMode(Mode->GetCustomMatchRules().DeathCount);

	InitializeLocalPlayerInput();

    // 카메라 B 키 디버깅 관련
    // PIE를 시작할 때마다 반드시 기본 플레이어 화면에서 시작한다.
    bUseTopViewInPIE = false;
    if (IsValid(GetWorld()) && GetWorld()->WorldType == EWorldType::PIE)
    {
        if (IsValid(DebugTopViewCamera))
        {
            // Blueprint 설정으로 Auto Activate가 바뀌어도 원래 카메라를 유지한다.
            DebugTopViewCamera->Deactivate();
            TopViewExtension = FSceneViewExtensions::NewExtension<FProjectProject01TopViewExtension>(this);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("PIE top view unavailable: missing debug camera on %s."), *GetName());
        }
    }
}

void APlayerCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();

	// 네트워크 클라이언트는 BeginPlay보다 소유 Controller 복제가 늦을 수 있다.
	// APawn::PawnClientRestart가 로컬 입력 컴포넌트를 구성한 직후 매핑을 다시 보장한다.
	InitializeLocalPlayerInput();
}

void APlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World))
	{
		return;
	}

	UProjectProject01TuningSubsystem* TuningSubsystem = World->GetSubsystem<UProjectProject01TuningSubsystem>();
	FPlayerTuningRow PlayerTuning;
	if (IsValid(TuningSubsystem) && TuningSubsystem->GetPlayerTuning(PlayerTuning))
	{
		// PossessedBy 이후에는 소유 클라이언트 RPC가 올바른 연결로 전달된다.
		ApplyPlayerTuning(PlayerTuning);
	}

	FMannequinAITuningRow MannequinTuning;
	if (IsValid(TuningSubsystem) && TuningSubsystem->GetMannequinTuning(MannequinTuning))
	{
		ApplyMannequinTuning(MannequinTuning);
	}
}

void APlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if(DamageFeedbackWidget)DamageFeedbackWidget->RemoveFromParent();
	if(DeathFeedbackWidget)DeathFeedbackWidget->RemoveFromParent();
	if (IsValid(FootstepSFXComponent)) FootstepSFXComponent->OnFootContact.RemoveAll(this);
	LocomotionCameraFeedback.Reset();
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UProjectProject01SaveSubsystem* Saves =
			GameInstance->GetSubsystem<UProjectProject01SaveSubsystem>())
		{
			Saves->OnSaveOperationCompleted.RemoveDynamic(
				this, &APlayerCharacter::HandleCheckpointSaveCompleted);
		}
	}
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		World->GetTimerManager().ClearTimer(SinglePlayerDeathResultTimer);
		World->GetTimerManager().ClearTimer(BodyFallWorldSFXTimer);
		World->GetTimerManager().ClearTimer(InitialStandaloneRevealTimer);
	}
	RestoreFeedbackCamera();
	Super::EndPlay(EndPlayReason);
	
    bUseTopViewInPIE = false;
    RestoreDebugControls();
    TopViewExtension.Reset();
}

// Called every frame
void APlayerCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (HasAuthority() && bPlaygroundFlashlightRule) TickPlaygroundFlashlight(DeltaTime);
	UpdateObserverPresentation(DeltaTime);
	if (CanUseLocomotionCamera()) LocomotionCameraFeedback.Advance(DeltaTime);
	else LocomotionCameraFeedback.Reset();
	if (IsValid(FootstepSFXComponent))
	{
		FootstepSFXComponent->UpdateFootsteps(DeltaTime);
	}
	UpdateCameraFeedback(DeltaTime);
	
	const UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	if (!IsValid(MovementComponent))
	{
		return;
	}
	// 낙사: 맵의 낙사 높이 아래로 내려가면 서버가 사망 처리한다. 그 위에서는 떨어져도 죽지 않는다.
	if (HasAuthority() && !bGameOver && !IsHidden())
	{
		if (MovementComponent->IsMovingOnGround()) { LastFootingLocation = GetActorLocation(); bHasFooting = true; }
		if (AMultiplayTestGameMode* MultiplayGameMode = GetWorld()->GetAuthGameMode<AMultiplayTestGameMode>();
			IsValid(MultiplayGameMode) && GetActorLocation().Z < MultiplayGameMode->GetFallDeathZ())
		{
			HandleFallDeath();
		}
	}

	// 플레이어의 방향키 입력을 기준으로 디버그 원 방향 조절 가능하도록 설정하기
	const FVector InputMovementDirection = MovementComponent->GetCurrentAcceleration().GetSafeNormal2D();
	if (!InputMovementDirection.IsNearlyZero())
	{
		LastAIMovementDirection = InputMovementDirection;
	}

	UpdateStamina(DeltaTime);
	DrawStaminaDebug();

	// 디버그 원 그리기
	DrawAIRangeDebug();

	// 카메라 디버그 관련
	UpdateDebugCursorAim();
}

bool APlayerCharacter::CanUseLocomotionCamera() const
{
	// Same local active-survivor lifecycle as breathing, plus camera/movement-specific guards.
	const auto* Movement = GetCharacterMovement();
	const auto* PC = GetLocalPresentationController();
	return CanPlayTensionBreathing() && !bUseTopViewInPIE && !bCameraHitFeedbackActive &&
		IsValid(Camera) && Camera->IsActive() && IsValid(PC) && PC->GetViewTarget() == this &&
		IsValid(Movement) && Movement->IsMovingOnGround();
}

void APlayerCharacter::HandleFootContact(const bool bRunning, const bool bRightFoot)
{
	if (CanUseLocomotionCamera() && GetVelocity().SizeSquared2D() > 400.0f)
		LocomotionCameraFeedback.Contact(bRunning, bRightFoot);
}

void APlayerCharacter::CalcCamera(const float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	if (!CanUseLocomotionCamera()) return;
	const auto* Settings = UProjectProject01GameUserSettings::Get();
	const float ShakeScale = IsValid(Settings) ? Settings->GetScreenShakeScale() : 1.0f;
	// Final view only: no controller/actor/component rotation, input drift, yaw/roll or AI sight change.
	OutResult.Location.Z += IsLocallyObserved()?ObserverPresentation.StepOffset*ShakeScale:LocomotionCameraFeedback.GetOffset(ShakeScale);
	OutResult.Rotation.Pitch += IsLocallyObserved()?ObserverPresentation.StepPitch*ShakeScale:LocomotionCameraFeedback.GetPitchOffset(ShakeScale);
}

APlayerController* APlayerCharacter::GetLocalPresentationController() const
{
	if(IsLocallyControlled())return Cast<APlayerController>(GetController());
	if(!GetWorld() || GetNetMode()==NM_DedicatedServer)return nullptr;
	for(auto It=GetWorld()->GetPlayerControllerIterator();It;++It)
		if(auto* PC=Cast<AMultiplayTestPlayerController>(It->Get());PC && PC->IsLocalController() && PC->IsFreeSpectatingTarget(this))return PC;
	return nullptr;
}
bool APlayerCharacter::IsLocallyObserved() const
{return !IsLocallyControlled() && GetLocalPresentationController()!=nullptr;}

bool APlayerCharacter::IsDeathPresentationPending() const
{
	if(!GetWorld() || !ObserverFeedback.Fatal || ObserverFeedback.Serial==0)return false;
	const auto* GS=GetWorld()->GetGameState();
	const double Now=GS?GS->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
	return Now-ObserverFeedback.Started<GetDeathSequenceHandoffDelaySeconds();
}

bool APlayerCharacter::HasLocalDeathBlackout(const APlayerController* PresentationOwner) const
{
	return IsValid(DeathFeedbackWidget) && DeathFeedbackWidget->GetOwningPlayer()==PresentationOwner;
}

float APlayerCharacter::GetLocalDeathPresentationRemaining(const APlayerController* PresentationOwner) const
{
	return bCameraDeathFeedbackActive && HasLocalDeathBlackout(PresentationOwner)
		? FMath::Max(0.f, GetDeathSequenceHandoffDelaySeconds()-CameraFeedbackElapsedSeconds) : 0.f;
}

void APlayerCharacter::ReleaseLocalDeathBlackout(const APlayerController* PresentationOwner)
{
	if (!HasLocalDeathBlackout(PresentationOwner)) return;
	DeathFeedbackWidget->RemoveFromParent();
	DeathFeedbackWidget=nullptr;
	if (bCameraRescueFall)
	{
		if (DamageFeedbackWidget) DamageFeedbackWidget->RemoveFromParent();
		DamageFeedbackWidget = nullptr;
		RestoreFeedbackCamera();
	}
}

FRotator APlayerCharacter::GetPresentationRotationOffset() const
{
	const auto* Settings=UProjectProject01GameUserSettings::Get();
	const float Scale=Settings?Settings->GetScreenShakeScale():1.f;
	FRotator Offset=(bCameraHitFeedbackActive || bCameraDeathFeedbackActive) && Camera
		?(Camera->GetRelativeRotation()-FeedbackCameraStartRotation).GetNormalized():FRotator::ZeroRotator;
	if(CanUseLocomotionCamera())Offset.Pitch+=IsLocallyObserved()?ObserverPresentation.StepPitch*Scale:LocomotionCameraFeedback.GetPitchOffset(Scale);
	return Offset;
}

void APlayerCharacter::RecordObserverFeedback(float Pitch,float Roll,float Severity,bool Fatal)
{
	if(!HasAuthority() || !GetWorld())return;
	++ObserverFeedback.Serial;ObserverFeedback.Started=GetWorld()->GetTimeSeconds();
	ObserverFeedback.Pitch=Pitch;ObserverFeedback.Roll=Roll;ObserverFeedback.Severity=Severity;ObserverFeedback.Fatal=Fatal;ForceNetUpdate();
}

void APlayerCharacter::ServerUpdateObserverPresentation_Implementation(const FProjectSurvivorPresentation& Presentation)
{
	if(!GetWorld() || !Presentation.IsValid())return;
	const double Now=GetWorld()->GetTimeSeconds();
	if(Now-LastPresentationReceived<.075)return;
	LastPresentationReceived=Now;ObserverPresentation=Presentation;
}

void APlayerCharacter::UpdateObserverPresentation(float DeltaTime)
{
	if(IsLocallyControlled() && GetWorld() && !UsesSinglePlayerRules(GetWorld()))
	{
		const double Now=GetWorld()->GetTimeSeconds();
		if(Now-LastPresentationSent>=.1)
		{
			LastPresentationSent=Now;FProjectSurvivorPresentation P;
			P.StepOffset=CanUseLocomotionCamera()?LocomotionCameraFeedback.GetOffset():0;
			P.StepPitch=CanUseLocomotionCamera()?LocomotionCameraFeedback.GetPitchOffset():0;
			if(HeartbeatComponent)HeartbeatComponent->ExportObserverPresentation(P);
			if(HasAuthority())ObserverPresentation=P;else ServerUpdateObserverPresentation(P);
		}
	}
	const bool Observed=IsLocallyObserved();
	if(Observed && ObserverFeedback.Serial!=LastObservedFeedbackSerial)
	{
		LastObservedFeedbackSerial=ObserverFeedback.Serial;
		const auto* GS=GetWorld()->GetGameState();
		const double Now=GS?GS->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
		const float Age=FMath::Max(0.f,float(Now-ObserverFeedback.Started));
		const float Duration=ObserverFeedback.Fatal?GetDeathSequenceHandoffDelaySeconds():DamageFeedbackIntroSeconds+DamageFeedbackFadeSeconds;
		if(ObserverFeedback.Serial>0 && Age<Duration)
		{
			if(ObserverFeedback.Fatal)PlayLocalDeathSequence(ObserverFeedback.Pitch,ObserverFeedback.Roll);
			else PlayLocalDamageFeedback(ObserverFeedback.Pitch,ObserverFeedback.Roll,ObserverFeedback.Severity);
			CameraFeedbackElapsedSeconds=Age;
			if(DamageFeedbackWidget)DamageFeedbackWidget->Seek(Age);
			if(DeathFeedbackWidget)DeathFeedbackWidget->Seek(Age);
		}
	}
	if(bWasLocallyObserved && !Observed)
	{
		LastObservedFeedbackSerial=0;
		RestoreFeedbackCamera();LocomotionCameraFeedback.Reset();
		if(DamageFeedbackWidget)DamageFeedbackWidget->RemoveFromParent();
		if(DeathFeedbackWidget)DeathFeedbackWidget->RemoveFromParent();
		DamageFeedbackWidget=nullptr;DeathFeedbackWidget=nullptr;
	}
	bWasLocallyObserved=Observed;
}

// =========================================================================================================================
// 플레이어 입력 함수 관련
// =========================================================================================================================

// Called to bind functionality to input
void APlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	if (!ensureMsgf(IsValid(PlayerInputComponent), TEXT("Player %s has no InputComponent for sprint binding."), *GetName()))
	{
		return;
	}

	UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent);

	if (EnhancedInputComponent != nullptr)
	{
		EnhancedInputComponent->BindAction(IA_Move, ETriggerEvent::Triggered, this, &APlayerCharacter::Move);
		//EnhancedInputComponent->BindAction(IA_Move, ETriggerEvent::Completed, this, &APlayerCharacter::Move);
		EnhancedInputComponent->BindAction(IA_Look, ETriggerEvent::Triggered, this, &APlayerCharacter::Look);
		//EnhancedInputComponent->BindAction(IA_Look, ETriggerEvent::Completed, this, &APlayerCharacter::Look);
		EnhancedInputComponent->BindAction(IA_Sprint, ETriggerEvent::Started, this, &APlayerCharacter::StartSprint);
		EnhancedInputComponent->BindAction(IA_Sprint, ETriggerEvent::Completed, this, &APlayerCharacter::StopSprint);
		EnhancedInputComponent->BindAction(IA_Sprint, ETriggerEvent::Canceled, this, &APlayerCharacter::StopSprint);
		if (UsesSinglePlayerRules(GetWorld()))
		{
			PlayerInputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &APlayerCharacter::ToggleSessionMenu);
			// 제안서 비교 시연용: 파트너 반응형 ↔ 단순 동행. F1(와이어프레임) · F2(음성) · F8(에디터 빙의 해제)과 겹치지 않는다.
			PlayerInputComponent->BindKey(EKeys::F7, IE_Pressed, this, &APlayerCharacter::TogglePartnerMode);
		}

		if (IsValid(GetWorld()) && GetWorld()->WorldType == EWorldType::PIE)
        {
            if (IsValid(IA_Player_DebugCamera))
            {
                // Started는 누르기 시작할 때 한 번만 발생한다.
                EnhancedInputComponent->BindAction(
                    IA_Player_DebugCamera.Get(), ETriggerEvent::Started, this, &APlayerCharacter::ToggleDebugCamera);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("Debug camera input not bound: IA_Player_DebugCamera is missing on %s."), *GetName());
            }
        }
		
		// 상호작용 키를 누르기 시작했을 때 한 번 실행한다.
		if (IsValid(IA_Interact) && IsValid(InteractionComponent))
		{
			EnhancedInputComponent->BindAction(IA_Interact, ETriggerEvent::Started, InteractionComponent.Get(), &UPlayerInteractionComponent::TryInteract);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Interaction input is not bound on %s"), *GetName());
		}
	}
}

void APlayerCharacter::ToggleSessionMenu()
{
	if (!UsesSinglePlayerRules(GetWorld()))
	{
		return;
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!IsValid(PlayerController) || !PlayerController->IsLocalController())
	{
		return;
	}
	if (IsValid(SessionMenuWidget) && SessionMenuWidget->IsInViewport())
	{
		SessionMenuWidget->CloseMenu();
		return;
	}

	SessionMenuWidget = CreateWidget<UProjectProject01SessionMenuWidget>(
		PlayerController, UProjectProject01SessionMenuWidget::StaticClass());
	if (!ensureMsgf(IsValid(SessionMenuWidget), TEXT("Player %s could not create the session menu."), *GetName()))
	{
		return;
	}
	SessionMenuWidget->ConfigureForSession(false);
	SessionMenuWidget->AddToViewport(500);
	UGameplayStatics::SetGamePaused(this, true);

	PlayerController->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(SessionMenuWidget->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	PlayerController->SetInputMode(InputMode);
}

void APlayerCharacter::InitializeLocalPlayerInput()
{
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!IsValid(PlayerController) || !PlayerController->IsLocalController())
	{
		return;
	}
	BindSinglePlayerSaveNotifications();

	// Front-end maps use UI-only input. Explicitly restore gameplay focus whenever this
	// locally controlled gameplay pawn starts or is restarted after level travel.
	PlayerController->bShowMouseCursor = false;
	PlayerController->SetInputMode(FInputModeGameOnly());
	if (UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get(); IsValid(Settings))
	{
		Settings->RestoreGameplaySFX();
	}

	// 싱글플레이도 첫 스폰 화면이 검은색에서 자연스럽게 밝아지도록 한다.
	// 멀티플레이의 맵 전환 암전/복구는 PlayerController가 별도로 관리한다.
	const auto* PracticeMode = GetWorld() ? GetWorld()->GetAuthGameMode<AProjectPracticeGameModeBase>() : nullptr;
	const bool bCustomOpening = PracticeMode && PracticeMode->HasCustomOpeningPresentation();
	if (bCustomOpening)
	{
		bShowAIRangeDebug = false;
		bShowStaminaDebug = false;
	}
	if (!bCustomOpening && UsesSinglePlayerRules(GetWorld()) && !bInitialStandaloneSpawnFadePlayed &&
		IsValid(PlayerController->PlayerCameraManager))
	{
		bInitialStandaloneSpawnFadePlayed = true;
		const bool bFromLevelTransition = IsValid(GetGameInstance()) &&
			Cast<UProjectProject01GameInstance>(GetGameInstance()) &&
			Cast<UProjectProject01GameInstance>(GetGameInstance())->ConsumePendingSinglePlayerLevelTransitionFade();
		InitialStandaloneRevealFadeSeconds = bFromLevelTransition ? 0.6f : 1.5f;
		InitialStandaloneReadyStableSeconds = 0.0f;
		UProjectProject01GameInstance* ProjectGameInstance =
			Cast<UProjectProject01GameInstance>(GetGameInstance());
		if (IsValid(ProjectGameInstance))
		{
			ProjectGameInstance->HoldEntireScreenBlack();
		}
		// 첫 렌더 프레임부터 검은 화면을 확실히 고정하고 짧게 유지한 다음 플레이 화면을 드러낸다.
		PlayerController->PlayerCameraManager->StartCameraFade(
			1.0f, 1.0f, 0.0f, FLinearColor::Black, false, true);
		GetWorldTimerManager().SetTimer(
			InitialStandaloneRevealTimer, this,
			&APlayerCharacter::TryRevealInitialStandaloneFade,
			0.1f, true, 0.1f);
	}

	ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = IsValid(LocalPlayer)
		? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer)
		: nullptr;
	if (!ensureMsgf(IsValid(InputSubsystem),
		TEXT("Player %s cannot initialize local input because its Enhanced Input subsystem is unavailable."),
		*GetName()))
	{
		return;
	}

	RegisterRuntimeSprintMapping(InputSubsystem);

	// 역할별 조작 가이드는 멀티플레이에서만 이 PC에 최초 한 번 자동 표시한다.
	// 싱글플레이 진입이 멀티 생존자 가이드의 확인 기록을 소비해서도 안 된다.
	const bool bIsMultiplayer = !UsesSinglePlayerRules(GetWorld());
	bool bShouldShowSurvivorGuide = false;
#if WITH_EDITOR
	UProjectProject01GameUserSettings* EditorSettings = UProjectProject01GameUserSettings::Get();
	// PIE만 로컬 테스트 상태를 사용한다. 세 클라이언트가 공용 설정을 공유해도 각 Pawn에서
	// 한 번씩 보이며, 이 분기는 패키징된 클라이언트에 포함되지 않는다.
	bShouldShowSurvivorGuide = IsValid(EditorSettings) &&
		!EditorSettings->HasSeenSurvivorGuide();
#else
	UProjectProject01AuthSubsystem* Auth = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UProjectProject01AuthSubsystem>()
		: nullptr;
	bShouldShowSurvivorGuide = IsValid(Auth) && Auth->IsSignedIn() &&
		!Auth->HasSeenSurvivorGuideForAccount();
#endif
	if (bIsMultiplayer && bShouldShowSurvivorGuide && !bRoleGuideShownForThisPawn && !AProjectProject01TutorialGameMode::IsTutorialWorld(GetWorld()))
	{
		UProjectProject01GameGuideWidget* Guide = CreateWidget<UProjectProject01GameGuideWidget>(
			PlayerController, UProjectProject01GameGuideWidget::StaticClass());
		if (ensureMsgf(IsValid(Guide), TEXT("Could not create the first survivor guide.")))
		{
			bRoleGuideShownForThisPawn = true;
#if WITH_EDITOR
			EditorSettings->MarkSurvivorGuideSeen();
#else
			Auth->MarkRoleGuideSeenForAccount(false);
#endif
			Guide->Configure(false, true, false);
			Guide->AddToViewport(700);
			PlayerController->bShowMouseCursor = true;
			FInputModeGameAndUI GuideInput;
			GuideInput.SetWidgetToFocus(Guide->TakeWidget());
			GuideInput.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			GuideInput.SetHideCursorDuringCapture(false);
			PlayerController->SetInputMode(GuideInput);
		}
	}
}

void APlayerCharacter::TryRevealInitialStandaloneFade()
{
	UWorld* World = GetWorld();
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!IsValid(World) || !IsValid(PlayerController) || !PlayerController->IsLocalController() ||
		!IsValid(PlayerController->PlayerCameraManager))
	{
		InitialStandaloneReadyStableSeconds = 0.0f;
		return;
	}

	bool bStreamingReady = World->HasBegunPlay() && !IsAsyncLoading();
	if (bStreamingReady)
	{
		for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (!IsValid(StreamingLevel))
			{
				continue;
			}
			if ((StreamingLevel->ShouldBeLoaded() && !StreamingLevel->IsLevelLoaded()) ||
				(StreamingLevel->ShouldBeVisible() && !StreamingLevel->IsLevelVisible()))
			{
				bStreamingReady = false;
				break;
			}
		}
	}
	if (!bStreamingReady)
	{
		InitialStandaloneReadyStableSeconds = 0.0f;
		return;
	}

	InitialStandaloneReadyStableSeconds += 0.1f;
	if (InitialStandaloneReadyStableSeconds < 0.5f)
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(InitialStandaloneRevealTimer);
	InitialStandaloneReadyStableSeconds = 0.0f;
	PlayerController->PlayerCameraManager->StopCameraFade();
	if (UProjectProject01GameInstance* ProjectGameInstance =
		Cast<UProjectProject01GameInstance>(GetGameInstance()))
	{
		ProjectGameInstance->FadeEntireScreenFromBlack(InitialStandaloneRevealFadeSeconds);
	}
}

void APlayerCharacter::BindSinglePlayerSaveNotifications()
{
	if (!UsesSinglePlayerRules(GetWorld()))
	{
		return;
	}
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UProjectProject01SaveSubsystem* Saves =
			GameInstance->GetSubsystem<UProjectProject01SaveSubsystem>())
		{
			Saves->OnSaveOperationCompleted.AddUniqueDynamic(
				this, &APlayerCharacter::HandleCheckpointSaveCompleted);
		}
	}
}

void APlayerCharacter::HandleCheckpointSaveCompleted(
	const bool bSucceeded,
	const FString& Message)
{
	const bool bIsCheckpointSaveNotice =
		Message == TEXT("체크포인트가 자동 저장되었습니다.") ||
		Message == TEXT("체크포인트가 수동 저장되었습니다.");
	if (!bSucceeded || !bIsCheckpointSaveNotice || !UsesSinglePlayerRules(GetWorld()))
	{
		return;
	}
	ShowSinglePlayerNotice(Message);
}

void APlayerCharacter::TogglePartnerMode()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || !UsesSinglePlayerRules(World) || !IsLocallyControlled())
	{
		return;
	}
	for (TActorIterator<AHelperRearGuardCharacter> It(World); It; ++It)
	{
		AHelperRearGuardCharacter* Helper = *It;
		if (!IsValid(Helper) || !Helper->IsGuardingPlayer(this))
		{
			continue;
		}
		if (!Helper->HasAuthority())
		{
			UE_LOG(LogTemp, Warning, TEXT("Partner mode can only be switched where the helper runs (standalone single play)."));
			return;
		}
		const EHelperPartnerMode NextMode = Helper->GetPartnerMode() == EHelperPartnerMode::Reactive
			? EHelperPartnerMode::SimpleFollow
			: EHelperPartnerMode::Reactive;
		Helper->SetPartnerMode(NextMode, true);
		ShowSinglePlayerNotice(NextMode == EHelperPartnerMode::Reactive
			? TEXT("파트너: 반응형")
			: TEXT("파트너: 단순 동행 (비교용)"));
		return;
	}
}

void APlayerCharacter::ShowSinglePlayerNotice(const FString& Message)
{
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!IsValid(PlayerController) || !PlayerController->IsLocalController())
	{
		return;
	}
	if (!IsValid(CheckpointNoticeWidget))
	{
		CheckpointNoticeWidget = CreateWidget<UProjectProject01TransientNoticeWidget>(
			PlayerController, UProjectProject01TransientNoticeWidget::StaticClass());
	}
	if (IsValid(CheckpointNoticeWidget))
	{
		CheckpointNoticeWidget->ShowNotice(Message);
		if (!CheckpointNoticeWidget->IsInViewport())
		{
			CheckpointNoticeWidget->AddToViewport(910);
		}
	}
}

void APlayerCharacter::ApplyUserInputSettings()
{
	InitializeLocalPlayerInput();
}

void APlayerCharacter::Move(const FInputActionValue& Value)
{
	if (bGameOver)
	{
		return;
	}

	const FVector2D MovementVector = Value.Get<FVector2D>();

    // 카메라 B 키 디버깅 관련
    if (bUseTopViewInPIE)
    {
        if (IsValid(DebugTopViewCamera))
        {
            // 수직 탑뷰에서는 카메라 Forward가 아래를 향하므로 화면 위쪽인 Up을 사용한다.
            const FVector ScreenForward = DebugTopViewCamera->GetUpVector().GetSafeNormal2D();
            const FVector ScreenRight = DebugTopViewCamera->GetRightVector().GetSafeNormal2D();
            AddMovementInput(ScreenForward, MovementVector.X);
            AddMovementInput(ScreenRight, MovementVector.Y);
        }
        return;
    }

	AddMovementInput(GetActorForwardVector(), MovementVector.X);
	AddMovementInput(GetActorRightVector(), MovementVector.Y);
}

void APlayerCharacter::Look(const FInputActionValue& Value)
{
	if (bGameOver)
	{
		return;
	}

    const FVector2D LookVector = Value.Get<FVector2D>();

    // 카메라 B 키 디버깅 관련
    if (bUseTopViewInPIE)
    {
        return;
    }
    // 상대 마우스 입력으로 복귀할 때 남아 있는 첫 델타로 화면이 튀는 것을 방지한다.
    if (bSkipNextLookInput)
    {
        bSkipNextLookInput = false;
        return;
    }

	const UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get();
	const float Sensitivity = IsValid(Settings) ? Settings->GetMouseSensitivity() : 1.0f;
	AddControllerYawInput(LookVector.X * Sensitivity);
	AddControllerPitchInput(LookVector.Y * Sensitivity);
}

void APlayerCharacter::StartSprint()
{
	SetSprinting(true);
}

void APlayerCharacter::StopSprint()
{
	SetSprinting(false);
}

void APlayerCharacter::SetSprinting(const bool bNewSprinting)
{
	UWorld* World = GetWorld();
	const bool bUsesSinglePlayerStamina = UsesSinglePlayerRules(World);
	const bool bHasMultiplayerStamina = !bUsesSinglePlayerStamina &&
		(StaminaDrainPerSecond <= KINDA_SMALL_NUMBER || CurrentStamina > KINDA_SMALL_NUMBER);
	const bool bAllowedSprinting = bNewSprinting && !bGameOver &&
		(bUsesSinglePlayerStamina || bHasMultiplayerStamina);
	ApplySprintingState(bAllowedSprinting);

	if (!HasAuthority())
	{
		ServerSetSprinting(bNewSprinting);
	}
}

void APlayerCharacter::ServerSetSprinting_Implementation(const bool bNewSprinting)
{
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	const float Now = World->GetTimeSeconds();
	if (Now - SprintRpcWindowStartSeconds >= 1.0f)
	{
		SprintRpcWindowStartSeconds = Now;
		SprintRpcWindowCallCount = 0;
	}
	if (++SprintRpcWindowCallCount > 20)
	{
		UE_LOG(LogProjectProject01Tuning, Warning,
			TEXT("Security rejected excessive sprint RPCs from %s."), *GetNameSafe(this));
		ClientCorrectSprinting(bIsSprinting);
		return;
	}
	const bool bUsesSinglePlayerStamina = UsesSinglePlayerRules(World);
	const bool bAllowedSprinting = bNewSprinting && !bGameOver &&
		(bUsesSinglePlayerStamina || StaminaDrainPerSecond <= KINDA_SMALL_NUMBER || CurrentStamina > KINDA_SMALL_NUMBER);
	ApplySprintingState(bAllowedSprinting);
	ClientCorrectSprinting(bAllowedSprinting);
}

bool APlayerCharacter::ServerSetSprinting_Validate(const bool bNewSprinting)
{
	return bNewSprinting == true || bNewSprinting == false;
}

void APlayerCharacter::ClientCorrectSprinting_Implementation(const bool bAuthoritativeSprinting)
{
	ApplySprintingState(bAuthoritativeSprinting);
}

void APlayerCharacter::ApplySprintingState(const bool bRequestedSprinting)
{
	const bool bNewSprinting = bRequestedSprinting && !bAffixSprintBlocked;
	if (bIsSprinting == bNewSprinting)
	{
		return;
	}

	bIsSprinting = bNewSprinting;
	ApplyPlayerWalkSpeed();
	UE_LOG(LogProjectProject01Tuning, Log, TEXT("Player %s sprint=%s; speed=%.1f cm/s."),
		*GetName(), bIsSprinting ? TEXT("true") : TEXT("false"), bIsSprinting ? PlayerSprintSpeed : PlayerWalkSpeed);

	if (HasAuthority())
	{
		ForceNetUpdate();
	}
}

void APlayerCharacter::RegisterRuntimeSprintMapping(UEnhancedInputLocalPlayerSubsystem* InputSubsystem)
{
	if (!ensureMsgf(IsValid(InputSubsystem) && IsValid(IMC_PlayerInput) && IsValid(IA_Move) && IsValid(IA_Sprint),
		TEXT("Player %s cannot register user input mappings because an input asset is missing."), *GetName()))
	{
		return;
	}

	if (InputSubsystem->HasMappingContext(IMC_PlayerInput))
	{
		InputSubsystem->RemoveMappingContext(IMC_PlayerInput);
	}
	if (IsValid(RuntimeSprintInputContext) && InputSubsystem->HasMappingContext(RuntimeSprintInputContext))
	{
		InputSubsystem->RemoveMappingContext(RuntimeSprintInputContext);
	}

	RuntimeSprintInputContext = NewObject<UInputMappingContext>(this);
	if (!ensureMsgf(IsValid(RuntimeSprintInputContext),
		TEXT("Player %s could not create its runtime input mapping context."), *GetName()))
	{
		return;
	}

	const UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get();
	const FKey ForwardKey = IsValid(Settings) ? Settings->GetMoveForwardKey() : EKeys::W;
	const FKey BackwardKey = IsValid(Settings) ? Settings->GetMoveBackwardKey() : EKeys::S;
	const FKey LeftKey = IsValid(Settings) ? Settings->GetMoveLeftKey() : EKeys::A;
	const FKey RightKey = IsValid(Settings) ? Settings->GetMoveRightKey() : EKeys::D;
	const FKey SprintKey = IsValid(Settings) ? Settings->GetSprintKey() : EKeys::LeftShift;

	for (const FEnhancedActionKeyMapping& SourceMapping : IMC_PlayerInput->GetMappings())
	{
		if (!IsValid(SourceMapping.Action) || SourceMapping.Action == IA_Sprint)
		{
			continue;
		}

		FKey MappedKey = SourceMapping.Key;
		if (SourceMapping.Action == IA_Move)
		{
			if (SourceMapping.Key == EKeys::W) MappedKey = ForwardKey;
			else if (SourceMapping.Key == EKeys::S) MappedKey = BackwardKey;
			else if (SourceMapping.Key == EKeys::A) MappedKey = LeftKey;
			else if (SourceMapping.Key == EKeys::D) MappedKey = RightKey;
		}

		FEnhancedActionKeyMapping& RuntimeMapping = RuntimeSprintInputContext->MapKey(SourceMapping.Action, MappedKey);
		RuntimeMapping.Modifiers = SourceMapping.Modifiers;
		RuntimeMapping.Triggers = SourceMapping.Triggers;
	}
	RuntimeSprintInputContext->MapKey(IA_Sprint, SprintKey);
	// Gamepad (Docs/Gamepad.md 1): the left stick walks with real analog input (other buttons come in as keys).
	if (IsValid(IA_Move))
	{
		FEnhancedActionKeyMapping& PadMove = RuntimeSprintInputContext->MapKey(IA_Move, EKeys::Gamepad_Left2D);
		UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(RuntimeSprintInputContext);
		DeadZone->LowerThreshold = IsValid(Settings) ? Settings->GetPadDeadZone() : 0.2f;
		PadMove.Modifiers.Add(DeadZone);
		// Move() reads X as forward and Y as right; the stick gives X right and Y up, so swap them.
		UInputModifierSwizzleAxis* Swap = NewObject<UInputModifierSwizzleAxis>(RuntimeSprintInputContext);
		Swap->Order = EInputAxisSwizzle::YXZ;
		PadMove.Modifiers.Add(Swap);
	}
	InputSubsystem->AddMappingContext(RuntimeSprintInputContext, 0);
}

void APlayerCharacter::OpenPauseMenuForDisconnect()
{
	if (!(IsValid(SessionMenuWidget) && SessionMenuWidget->IsInViewport())) ToggleSessionMenu();
}

// =========================================================================================================================
// 디버그 원 그리기
// =========================================================================================================================

float APlayerCharacter::GetDirectChaseRadius() const
{
	return FMath::Max(0.0f, DirectChaseRadius);
}

float APlayerCharacter::GetRoamingOuterRadius() const
{
	return FMath::Max(0.0f, RoamingOuterRadius);
}

float APlayerCharacter::GetDirectChaseHalfAngleDegrees() const
{
	return FMath::Clamp(DirectChaseHalfAngleDegrees, 0.0f, 180.0f);
}

float APlayerCharacter::GetDirectChaseSectorRadius() const
{
	const float InnerRadius = GetDirectChaseRadius();
	const float OuterRadius = FMath::Max(InnerRadius, GetRoamingOuterRadius());

	return FMath::Clamp(
		DirectChaseSectorRadius,
		InnerRadius,
		OuterRadius);
}

FVector APlayerCharacter::GetAIMovementDirection() const
{
	if (!LastAIMovementDirection.IsNearlyZero())
	{
		return LastAIMovementDirection;
	}
	
	return GetActorForwardVector().GetSafeNormal2D();
}

void APlayerCharacter::ApplyMannequinTuning(const FMannequinAITuningRow& Tuning)
{
	DirectChaseRadius = FMath::Max(0.0f, Tuning.DirectChaseRadius);
	RoamingOuterRadius = FMath::Max(0.0f, Tuning.RoamingOuterRadius);
	DirectChaseHalfAngleDegrees = FMath::Max(0.0f, Tuning.DirectChaseHalfAngleDegrees);
	DirectChaseSectorRadius = FMath::Max(0.0f, Tuning.DirectChaseSectorRadius);

	if (HasAuthority())
	{
		ForceNetUpdate();
	}
}

AHelperRearGuardCharacter* APlayerCharacter::ResolveStaminaHelper()
{
	if (StaminaHelper.IsValid() && StaminaHelper->IsGuardingPlayer(this))
	{
		return StaminaHelper.Get();
	}

	StaminaHelper.Reset();
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return nullptr;
	}

	for (TActorIterator<AHelperRearGuardCharacter> It(World); It; ++It)
	{
		AHelperRearGuardCharacter* Helper = *It;
		if (IsValid(Helper) && Helper->IsGuardingPlayer(this))
		{
			StaminaHelper = Helper;
			return Helper;
		}
	}
	return nullptr;
}

void APlayerCharacter::UpdateStamina(const float DeltaTime)
{
	UWorld* World = GetWorld();
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!HasAuthority() || !IsValid(World) || !IsValid(Movement) || DeltaTime <= 0.0f)
	{
		return;
	}

	CurrentStamina = FMath::Clamp(CurrentStamina, 0.0f, MaxStamina);
	const bool bHasMovementIntent = !Movement->GetCurrentAcceleration().GetSafeNormal2D().IsNearlyZero();
	const bool bActivelySprinting = bIsSprinting && bHasMovementIntent;
	const bool bUsesSinglePlayerStamina = UsesSinglePlayerRules(World);

	if (!bUsesSinglePlayerStamina)
	{
		// Custom game spreading fire: the fire burns stamina and nothing recovers inside; running burns it faster still.
		if (bInPlaygroundFire)
		{
			const float Drain = PlaygroundFireStaminaDrain + (bActivelySprinting ? StaminaDrainPerSecond * AffixStaminaDrainScale / PlaygroundStaminaScale : 0.f);
			CurrentStamina = FMath::Max(0.f, CurrentStamina - Drain * DeltaTime);
			if (bActivelySprinting && CurrentStamina <= 0.f) { ApplySprintingState(false); ClientCorrectSprinting(false); }
			return;
		}
		if (bActivelySprinting)
		{
			if (!TryConsumeFullStaminaUpdate(CurrentStamina, StaminaDrainPerSecond * AffixStaminaDrainScale / PlaygroundStaminaScale, DeltaTime))
			{
				// 현재 업데이트 전체 소모량을 낼 수 없으면 잔량을 부분 소모하지 않고 즉시 걷기로 돌아간다.
				ApplySprintingState(false);
				ClientCorrectSprinting(false);
			}
		}
		else
		{
			// RogueMaxStaminaScale (item roguelike S03) keeps the refill short of full; 1 otherwise.
			const float Cap = MaxStamina * RogueMaxStaminaScale;
			CurrentStamina = FMath::Min(Cap, CurrentStamina + (StaminaRecoveryPerSecond * AffixStaminaRecoveryScale * PlaygroundStaminaScale * DeltaTime));
		}
		return;
	}

	AHelperRearGuardCharacter* Helper = ResolveStaminaHelper();
	if (bActivelySprinting)
	{
		const float TimeAtZeroStamina = ConsumeStaminaAndGetDepletedTime(
			CurrentStamina, StaminaDrainPerSecond, DeltaTime);

		if (IsValid(Helper) && TimeAtZeroStamina > 0.0f)
		{
			const float ProportionalVisionDrainRate = CalculateNormalizedVisionRate(
				Helper->GetConfiguredGuardSightHalfAngleDegrees(),
				MaxStamina,
				StaminaDrainPerSecond,
				Helper->GetStaminaVisionDrainMultiplier());
			Helper->ReduceCurrentGuardSightHalfAngle(ProportionalVisionDrainRate * TimeAtZeroStamina);
		}
		return;
	}

	float RemainingRecoveryTime = DeltaTime;
	if (IsValid(Helper))
	{
		const float VisionDeficit = FMath::Max(
			0.0f,
			Helper->GetConfiguredGuardSightHalfAngleDegrees() - Helper->GetCurrentGuardSightHalfAngleDegrees());
		if (VisionDeficit > KINDA_SMALL_NUMBER)
		{
			const float VisionRecoveryRate = CalculateNormalizedVisionRate(
				Helper->GetConfiguredGuardSightHalfAngleDegrees(),
				MaxStamina,
				StaminaRecoveryPerSecond,
				Helper->GetStaminaVisionRecoveryMultiplier());
			if (VisionRecoveryRate <= 0.0f)
			{
				return;
			}

			const float TimeAfterVisionRecovery = GetRemainingTimeAfterVisionRecovery(
				VisionDeficit, VisionRecoveryRate, RemainingRecoveryTime);
			const float VisionRecoveryTime = RemainingRecoveryTime - TimeAfterVisionRecovery;
			Helper->RestoreCurrentGuardSightHalfAngle(VisionRecoveryRate * VisionRecoveryTime);
			RemainingRecoveryTime = TimeAfterVisionRecovery;
		}
	}

	if (RemainingRecoveryTime > 0.0f)
	{
		CurrentStamina = FMath::Min(MaxStamina, CurrentStamina + (StaminaRecoveryPerSecond * RemainingRecoveryTime));
	}
}

void APlayerCharacter::DrawStaminaDebug() const
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (!bShowStaminaDebug || !IsLocallyControlled() || !IsValid(World) || World->WorldType != EWorldType::PIE)
	{
		return;
	}

	FString HelperVisionText(TEXT("N/A"));
	if (const AHelperRearGuardCharacter* Helper = StaminaHelper.Get(); IsValid(Helper))
	{
		HelperVisionText = FString::Printf(TEXT("%.1f/%.1f deg"),
			Helper->GetCurrentGuardSightHalfAngleDegrees(), Helper->GetConfiguredGuardSightHalfAngleDegrees());
	}
	const FString DebugText = FString::Printf(TEXT("Stamina %.1f/%.1f | Sprint %s | Helper half-angle %s"),
		CurrentStamina, MaxStamina, bIsSprinting ? TEXT("ON") : TEXT("OFF"), *HelperVisionText);
	DrawDebugString(World, GetActorLocation() + FVector(0.0f, 0.0f, 120.0f), DebugText, nullptr, FColor::Cyan, 0.0f, false);
#endif
}

void APlayerCharacter::ApplyPlayerTuningValues(const FPlayerTuningRow& Tuning)
{
	PlayerWalkSpeed = FMath::Max(0.0f, Tuning.PlayerWalkSpeed);
	PlayerSprintSpeed = FMath::Max(0.0f, Tuning.PlayerSprintSpeed);
	MaxStamina = FMath::Max(0.0f, Tuning.MaxStamina);
	StaminaDrainPerSecond = FMath::Max(0.0f, Tuning.StaminaDrainPerSecond);
	StaminaRecoveryPerSecond = FMath::Max(0.0f, Tuning.StaminaRecoveryPerSecond);
	DamageFeedbackIntroSeconds = FMath::Max(Tuning.DamageFeedbackIntroSeconds, 0.01f);
	DamageFeedbackFadeSeconds = FMath::Max(Tuning.DamageFeedbackFadeSeconds, 0.01f);
	DamageFeedbackMaxOpacity = FMath::Clamp(Tuning.DamageFeedbackMaxOpacity, 0.0f, 1.0f);
	DamageFeedbackMaxThicknessPixels = FMath::Max(Tuning.DamageFeedbackMaxThicknessPixels, 1.0f);
	PainGroanSFXVolume = FMath::Max(Tuning.PainGroanSFXVolume, 0.0f);
	DamageCameraStumbleSeconds = FMath::Max(Tuning.DamageCameraStumbleSeconds, 0.01f);
	DamageCameraRecoverySeconds = FMath::Max(Tuning.DamageCameraRecoverySeconds, 0.01f);
	DamageCameraTiltDegrees = FMath::Clamp(Tuning.DamageCameraTiltDegrees, 0.0f, 20.0f);
	DeathCameraStumbleSeconds = FMath::Max(Tuning.DeathCameraStumbleSeconds, 0.0f);
	DeathCameraFallSeconds = FMath::Max(Tuning.DeathCameraFallSeconds, 0.01f);
	DeathBlackFadeSeconds = FMath::Max(Tuning.DeathBlackFadeSeconds, 0.01f);
	DeathMessageHoldSeconds = FMath::Max(Tuning.DeathMessageHoldSeconds, 0.0f);
	DeathCameraDropCentimeters = FMath::Max(Tuning.DeathCameraDropCentimeters, 0.0f);
	DeathCameraTiltDegrees = FMath::Clamp(Tuning.DeathCameraTiltDegrees, 0.0f, 90.0f);
	BodyFallSFXVolume = FMath::Max(Tuning.BodyFallSFXVolume, 0.0f);
	if (UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get(); IsValid(Settings))
	{
		if (IsValid(PainGroanSFXComponent)) PainGroanSFXComponent->SoundClass = Settings->GetSFXSoundClass();
		if (IsValid(BodyFallSFXComponent)) BodyFallSFXComponent->SoundClass = Settings->GetSFXSoundClass();
	}
	if (IsValid(PainGroanSFXComponent)) PainGroanSFXComponent->SetVolumeMultiplier(PainGroanSFXVolume);
	if (IsValid(BodyFallSFXComponent)) BodyFallSFXComponent->SetVolumeMultiplier(BodyFallSFXVolume);
	CurrentStamina = bStaminaInitialized ? FMath::Clamp(CurrentStamina, 0.0f, MaxStamina) : MaxStamina;
	bStaminaInitialized = true;
	ApplyPlayerWalkSpeed();

	if (ensureMsgf(IsValid(HeartbeatComponent), TEXT("Player %s has no HeartbeatComponent."), *GetName()))
	{
		HeartbeatComponent->ApplyHeartbeatTuning(Tuning);
	}
}

void APlayerCharacter::ApplyPlayerTuning(const FPlayerTuningRow& Tuning)
{
	// 서버와 소유 클라이언트가 같은 수치 적용 경로를 공유한다.
	ApplyPlayerTuningValues(Tuning);

	if (HasAuthority())
	{
		ForceNetUpdate();
		if (!IsLocallyControlled())
		{
			ClientApplyPlayerTuning(Tuning);
		}
	}
}

void APlayerCharacter::GetDiagnosticAppliedPlayerTuning(FPlayerTuningRow& OutTuning) const
{
	// 달리는 중 MaxWalkSpeed는 PlayerSprintSpeed이므로, 현재 이동 컴포넌트 값 대신 실제 적용 설정을 비교한다.
	OutTuning.PlayerWalkSpeed = PlayerWalkSpeed;
	OutTuning.PlayerSprintSpeed = PlayerSprintSpeed;
	OutTuning.MaxStamina = MaxStamina;
	OutTuning.StaminaDrainPerSecond = StaminaDrainPerSecond;
	OutTuning.StaminaRecoveryPerSecond = StaminaRecoveryPerSecond;
	OutTuning.DamageFeedbackIntroSeconds = DamageFeedbackIntroSeconds;
	OutTuning.DamageFeedbackFadeSeconds = DamageFeedbackFadeSeconds;
	OutTuning.DamageFeedbackMaxOpacity = DamageFeedbackMaxOpacity;
	OutTuning.DamageFeedbackMaxThicknessPixels = DamageFeedbackMaxThicknessPixels;
	OutTuning.PainGroanSFXVolume = PainGroanSFXVolume;
	OutTuning.DamageCameraStumbleSeconds = DamageCameraStumbleSeconds;
	OutTuning.DamageCameraRecoverySeconds = DamageCameraRecoverySeconds;
	OutTuning.DamageCameraTiltDegrees = DamageCameraTiltDegrees;
	OutTuning.DeathCameraStumbleSeconds = DeathCameraStumbleSeconds;
	OutTuning.DeathCameraFallSeconds = DeathCameraFallSeconds;
	OutTuning.DeathBlackFadeSeconds = DeathBlackFadeSeconds;
	OutTuning.DeathMessageHoldSeconds = DeathMessageHoldSeconds;
	OutTuning.DeathCameraDropCentimeters = DeathCameraDropCentimeters;
	OutTuning.DeathCameraTiltDegrees = DeathCameraTiltDegrees;
	OutTuning.BodyFallSFXVolume = BodyFallSFXVolume;
	if (IsValid(HeartbeatComponent)) HeartbeatComponent->GetDiagnosticAppliedTuning(OutTuning);
}

void APlayerCharacter::ClientApplyPlayerTuning_Implementation(const FPlayerTuningRow& Tuning)
{
	ApplyPlayerTuningValues(Tuning);
}

void APlayerCharacter::ApplyPlayerWalkSpeed()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!ensureMsgf(IsValid(Movement), TEXT("Player %s has no CharacterMovementComponent."), *GetName()))
	{
		return;
	}

	Movement->MaxWalkSpeed = (bIsSprinting ? PlayerSprintSpeed : PlayerWalkSpeed) * AffixSpeedScale * PlaygroundSpeedScale * BotSpeedScale
		* (bPlaygroundEscapee ? ProjectPlaygroundRules::EscortSpeedScale : 1.0f); // Custom game escort: the escapee walks slowly.
}

void APlayerCharacter::OnRep_PlayerWalkSpeed()
{
	ApplyPlayerWalkSpeed();
}

void APlayerCharacter::OnRep_PlayerSprintSpeed()
{
	ApplyPlayerWalkSpeed();
}

void APlayerCharacter::OnRep_IsSprinting()
{
	ApplyPlayerWalkSpeed();
}

bool APlayerCharacter::HandleMannequinCatch(AMannequinAICharacter* CatchingMannequin)
{
	if (!HasAuthority() || !IsValid(CatchingMannequin) || bGameOver || bAwaitingMultiplayerRescue)
	{
		return false;
	}
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	// Custom game escort: catching the escapee ends the round (it has no lives of its own).
	if (bPlaygroundEscapee)
	{
		if (auto* EscortMode = World->GetAuthGameMode<AMultiplayTestGameMode>()) EscortMode->OnPlaygroundEscapeeCaught(this);
		return true;
	}
	// 화면 피격 연출이 끝날 때까지 같은 접촉이나 다른 마네킹이 데스카운트를 연속으로 깎지 못한다.
	if (World->GetTimeSeconds() < NextDeathCountDamageAllowedWorldSeconds)
	{
		return true;
	}
	float FallPitchDirection = 0.0f;
	float FallRollDirection = 0.0f;
	ResolveFallDirection(CatchingMannequin->GetActorLocation(), FallPitchDirection, FallRollDirection);

	const auto* Practice=World->GetAuthGameMode<AProjectProject01TutorialGameMode>();
	const bool bInfinitePracticeLives=Practice && Practice->HasPracticeInfiniteLives();
	const auto* MatchController=Cast<AMultiplayTestPlayerController>(GetController());
	const bool bServerBot=MatchController&&MatchController->IsServerControlledBot();
	// Item roguelike S03: the fire suit scrap takes the first catch of the match (same grace window as a hit).
	if (auto* MatchMode = World->GetAuthGameMode<AMultiplayTestGameMode>(); !bInfinitePracticeLives && MatchMode &&
		MatchMode->GetAffixRuntime() && MatchMode->GetAffixRuntime()->TryShieldCatch(this, CatchingMannequin))
	{
		NextDeathCountDamageAllowedWorldSeconds = World->GetTimeSeconds() + DamageFeedbackIntroSeconds + DamageFeedbackFadeSeconds;
		ForceNetUpdate();
		return true;
	}
	// Custom game infinite lives (Docs/CustomGamePlayground.md 4.1): no life is lost and nobody is out. The usual hit
	// feedback plays, then the survivor goes back to this floor's start and cannot be caught for a short while.
	// Custom game infection + infinite lives ("nobody leaves the match"): the first catch infects, through the usual
	// elimination below. Infection alone keeps the death count and infects on the last one.
	if (auto* InfectionMode = World->GetAuthGameMode<AMultiplayTestGameMode>(); !bInfinitePracticeLives && InfectionMode &&
		InfectionMode->HasPlaygroundInfection() && InfectionMode->HasPlaygroundInfiniteLives())
	{
		RemainingDeathCount = 0;
	}
	else if (auto* PlaygroundMode = World->GetAuthGameMode<AMultiplayTestGameMode>(); !bInfinitePracticeLives && PlaygroundMode && PlaygroundMode->HasPlaygroundInfiniteLives())
	{
		const float FeedbackSeconds = DamageFeedbackIntroSeconds + DamageFeedbackFadeSeconds;
		NextDeathCountDamageAllowedWorldSeconds = World->GetTimeSeconds() + FeedbackSeconds + PlaygroundRespawnProtectionSeconds;
		MulticastPlayPainAndDeathWorldSFX(false, .55f);
		RecordObserverFeedback(FallPitchDirection, FallRollDirection, .45f, false);
		if (IsLocallyControlled()) PlayLocalDamageFeedback(FallPitchDirection, FallRollDirection, .45f);
		else if (!bServerBot) ClientPlayDamageFeedback(FallPitchDirection, FallRollDirection, .45f);
		PlaygroundMode->NotifyMannequinCaptureFeedback(false);
		FTransform Respawn;
		if (PlaygroundMode->HandlePlaygroundCatch(this, Respawn))
		{
			World->GetTimerManager().SetTimer(PlaygroundRespawnTimer,
				FTimerDelegate::CreateWeakLambda(this, [this, Respawn]() { FinishPlaygroundRespawn(Respawn); }),
				FMath::Max(FeedbackSeconds, .01f), false);
		}
		if (UProjectAffixRuntime* Affixes = PlaygroundMode->GetAffixRuntime()) Affixes->OnCatch(CatchingMannequin);
		ForceNetUpdate();
		return true;
	}
	if (RemainingDeathCount > 0 || bInfinitePracticeLives)
	{
		if (!bInfinitePracticeLives) --RemainingDeathCount;
		NextDeathCountDamageAllowedWorldSeconds = World->GetTimeSeconds() +
			DamageFeedbackIntroSeconds + DamageFeedbackFadeSeconds;
		UE_LOG(LogTemp, Log, TEXT("Player %s was caught by mannequin %s. Remaining death count: %d."),
			*GetName(), *CatchingMannequin->GetName(), RemainingDeathCount);

		if (RemainingDeathCount == 0 && !bInfinitePracticeLives)
		{
			RemoveGuardingHelpers();
		}

		const float PainIntensity = bInfinitePracticeLives ? .55f : StartingDeathCount > 0
			? FMath::Clamp(0.55f + 0.45f *
				(static_cast<float>(StartingDeathCount - RemainingDeathCount) / static_cast<float>(StartingDeathCount)),
				0.55f, 1.0f)
			: 1.0f;
		MulticastPlayPainAndDeathWorldSFX(false, PainIntensity);
		const float DamageSeverity = bInfinitePracticeLives ? .45f : UProjectProject01DamageFeedbackWidget::CalculateDamageSeverity(
			RemainingDeathCount, StartingDeathCount);
		RecordObserverFeedback(FallPitchDirection,FallRollDirection,DamageSeverity,false);
		if (IsLocallyControlled())
		{
			PlayLocalDamageFeedback(FallPitchDirection, FallRollDirection, DamageSeverity);
		}
		else if(!bServerBot)
		{
			ClientPlayDamageFeedback(FallPitchDirection, FallRollDirection, DamageSeverity);
		}
		if (AMultiplayTestGameMode* MultiplayGameMode = World->GetAuthGameMode<AMultiplayTestGameMode>();
			IsValid(MultiplayGameMode))
		{
			MultiplayGameMode->NotifyMannequinCaptureFeedback(false);
			if (!bInfinitePracticeLives) MultiplayGameMode->NotifySurvivorDeathCountLost(this);
		}
		ForceNetUpdate();
		return true;
	}

	if (auto* RescueMode = World->GetAuthGameMode<AProjectMultiplayerRescueGameMode>();
		RescueMode && RescueMode->TryDetain(*this, *CatchingMannequin)) return true;
	return FinishMannequinCatch(CatchingMannequin, FallPitchDirection, FallRollDirection);
}

bool APlayerCharacter::FinishMannequinCatch(AMannequinAICharacter* CatchingMannequin,
	float FallPitchDirection, float FallRollDirection)
{
	if (!HasAuthority() || bGameOver || !GetWorld()) return false;
	UWorld* World = GetWorld();
	const auto* MatchController = Cast<AMultiplayTestPlayerController>(GetController());
	const bool bServerBot = MatchController && MatchController->IsServerControlledBot();
	bGameOver = true;
	RecordObserverFeedback(FallPitchDirection,FallRollDirection,1.f,true);
	MulticastPlayPainAndDeathWorldSFX(true, 1.0f);
	if (IsLocallyControlled())
	{
		PlayLocalDeathSequence(FallPitchDirection, FallRollDirection);
	}
	else if(!bServerBot)
	{
		ClientPlayDeathSequence(FallPitchDirection, FallRollDirection);
	}
	ApplyGameOverState();
	ForceNetUpdate();
	if (IsValid(World))
	{
		if (AMultiplayTestGameMode* MultiplayGameMode = World->GetAuthGameMode<AMultiplayTestGameMode>();
			IsValid(MultiplayGameMode))
		{
			MultiplayGameMode->NotifyMannequinCaptureFeedback(true);
			MultiplayGameMode->NotifyExistingMannequinCatch(this);
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("Player %s reached game over after being caught by mannequin %s."),
		*GetName(), *GetNameSafe(CatchingMannequin));
	// Balance diagnostics: what the catching body was doing (grep "[CatchBy]").
	if (const AMannequinAICharacter* Catcher = Cast<AMannequinAICharacter>(CatchingMannequin))
	{
		// Who was caught, when, and how far from the other survivor still in play (-1: none).
		const FString Victim = GetPlayerState() ? GetPlayerState()->GetPlayerName() : FString();
		const double Second = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0; float PartnerDistance = -1.f;
		for (TActorIterator<APlayerCharacter> It(GetWorld()); It; ++It)
		{
			if (*It != this && !It->IsGameOver()) { PartnerDistance = FVector::Dist2D(GetActorLocation(), It->GetActorLocation()); }
		}
		// Viewed: the body a mannequin player (or bot) is looking through, even while its AI drives it.
		bool bViewed = false;
		for (TActorIterator<AMultiplayTestPlayerController> It(GetWorld()); It; ++It) bViewed |= It->GetViewedMannequin() == Catcher;
		UE_LOG(LogTemp, Display, TEXT("[CatchBy] Activity=%s Command=%s Frozen=%d Viewed=%d CatcherSpeed=%.0f VictimSpeed=%.0f Victim=%s Second=%.0f PartnerDistance=%.0f"),
			*UEnum::GetValueAsString(Catcher->GetMultiplayActivity()), *UEnum::GetValueAsString(Catcher->GetMultiplayCommand()),
			Catcher->IsFrozenBySurvivorVision(), bViewed, Catcher->GetVelocity().Size2D(), GetVelocity().Size2D(), *Victim, Second, PartnerDistance);
	}
	if (const auto* AffixMode = CatchingMannequin ? World->GetAuthGameMode<AMultiplayTestGameMode>() : nullptr)
		if (UProjectAffixRuntime* Affixes = AffixMode->GetAffixRuntime()) Affixes->OnCatch(CatchingMannequin);
	return true;
}

void APlayerCharacter::SetAwaitingMultiplayerRescue(bool bAwaiting, bool bProtectOnRelease)
{
	if (!HasAuthority() || bAwaitingMultiplayerRescue == bAwaiting) return;
	bAwaitingMultiplayerRescue = bAwaiting;
	if (bProtectOnRelease && !bAwaiting)
		NextDeathCountDamageAllowedWorldSeconds = GetWorld()->GetTimeSeconds() + 2.5;
	OnRep_RescueDetention();
	ForceNetUpdate();
}

void APlayerCharacter::OnRep_RescueDetention()
{
	if (bGameOver) return;
	if (auto* Movement = GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
		if (bAwaitingMultiplayerRescue) Movement->DisableMovement();
		else Movement->SetMovementMode(MOVE_Walking);
	}
}

bool APlayerCharacter::IsPlaygroundRespawnPending() const
{
	const UWorld* World = GetWorld();
	return IsValid(World) && World->GetTimerManager().TimerExists(PlaygroundRespawnTimer);
}

void APlayerCharacter::FinishPlaygroundRespawn(const FTransform& Respawn)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || bGameOver) return;
	World->GetTimerManager().ClearTimer(PlaygroundRespawnTimer);
	if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement)) Movement->StopMovementImmediately();
	TeleportTo(Respawn.GetLocation(), Respawn.Rotator(), false, true);
	if (APlayerController* PC = Cast<APlayerController>(GetController())) PC->ClientSetRotation(Respawn.Rotator(), true);
	else if (AController* C = GetController()) C->SetControlRotation(Respawn.Rotator());
	NextDeathCountDamageAllowedWorldSeconds = World->GetTimeSeconds() + PlaygroundRespawnProtectionSeconds;
	ForceNetUpdate();
}

bool APlayerCharacter::HandleFallDeath()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || bGameOver || !IsValid(World))
	{
		return false;
	}
	const auto* Practice = World->GetAuthGameMode<AProjectProject01TutorialGameMode>();
	const auto* PlaygroundMode = World->GetAuthGameMode<AMultiplayTestGameMode>();
	if ((Practice && Practice->HasPracticeInfiniteLives()) || (PlaygroundMode && PlaygroundMode->HasPlaygroundInfiniteLives()))
	{
		// 무한 목숨(연습, 사용자 지정 게임): 죽지 않고 마지막 발판으로 돌아간다.
		if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement)) Movement->StopMovementImmediately();
		if (bHasFooting) TeleportTo(LastFootingLocation, GetActorRotation(), false, true);
		return true;
	}
	RemainingDeathCount = 0;
	bGameOver = true;
	const auto* MatchController = Cast<AMultiplayTestPlayerController>(GetController());
	const bool bServerBot = MatchController && MatchController->IsServerControlledBot();
	RecordObserverFeedback(1.f, 0.f, 1.f, true);
	MulticastPlayPainAndDeathWorldSFX(true, 1.0f);
	if (IsLocallyControlled())
	{
		PlayLocalDeathSequence(1.f, 0.f);
	}
	else if (!bServerBot)
	{
		ClientPlayDeathSequence(1.f, 0.f);
	}
	ApplyGameOverState();
	ForceNetUpdate();
	if (AMultiplayTestGameMode* MultiplayGameMode = World->GetAuthGameMode<AMultiplayTestGameMode>(); IsValid(MultiplayGameMode))
	{
		MultiplayGameMode->NotifyExistingMannequinCatch(this, false);
	}
	UE_LOG(LogTemp, Warning, TEXT("Player %s died from a fall."), *GetName());
	return true;
}

void APlayerCharacter::FellOutOfWorld(const UDamageType& DamageType)
{
	// 월드 KillZ 아래: 액터를 없애지 않고 낙사로 처리한다(경기 기록과 관전이 끊기지 않게).
	if (HasAuthority() && !bGameOver && HandleFallDeath())
	{
		return;
	}
	if (bGameOver)
	{
		return;
	}
	Super::FellOutOfWorld(DamageType);
}

bool APlayerCharacter::CanPlayTensionBreathing() const
{
	if ((!IsLocallyControlled() && !IsLocallyObserved()) || bGameOver || bSinglePlayerResultPresented || bCameraDeathFeedbackActive || IsHidden()) return false;
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return false;
	if(IsLocallyObserved())
		return CastChecked<AMultiplayTestPlayerController>(GetLocalPresentationController())->GetMatchPhase()==EMultiplayTestMatchPhase::InProgress;
	if (const auto* Multiplayer = Cast<AMultiplayTestPlayerController>(GetController()))
		return !Multiplayer->IsLocalMannequinPlayer() && Multiplayer->GetMatchPhase() == EMultiplayTestMatchPhase::InProgress &&
			Multiplayer->GetSurvivorState() == EMultiplayTestSurvivorState::Active;
	return UsesSinglePlayerRules(World);
}

void APlayerCharacter::SetRemainingDeathCountForGameMode(int32 NewDeathCount)
{
	if (!HasAuthority())
	{
		return;
	}

	StartingDeathCount = FMath::Max(0, NewDeathCount);
	RemainingDeathCount = StartingDeathCount;
	NextDeathCountDamageAllowedWorldSeconds = -1.0;
	ForceNetUpdate();
}

void APlayerCharacter::ResetDeathCountAtCheckpoint()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || World->GetNetMode() != NM_Standalone || bGameOver)
	{
		return;
	}
	RemainingDeathCount = FMath::Max(0, StartingDeathCount);
	NextDeathCountDamageAllowedWorldSeconds = -1.0;
	ForceNetUpdate();
}

void APlayerCharacter::RestoreSinglePlayerState(
	const FTransform& SavedTransform,
	const int32 SavedDeathCount,
	const float SavedStamina,
	const FVector& SavedVelocity,
	const FRotator& RestoredControlRotation)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() != NM_Standalone || !HasAuthority())
	{
		return;
	}

	bGameOver = false;
	bSinglePlayerResultPresented = false;
	NextDeathCountDamageAllowedWorldSeconds = -1.0;
	World->GetTimerManager().ClearTimer(SinglePlayerDeathResultTimer);
	RestoreFeedbackCamera();
	if (IsValid(HeartbeatComponent)) HeartbeatComponent->ResetTensionBreathing();
	LocomotionCameraFeedback.Reset();
	if (IsValid(DamageFeedbackWidget)) DamageFeedbackWidget->RemoveFromParent();
	if (IsValid(DeathFeedbackWidget)) DeathFeedbackWidget->RemoveFromParent();
	DamageFeedbackWidget = nullptr;
	DeathFeedbackWidget = nullptr;
	RemainingDeathCount = FMath::Max(0, SavedDeathCount);
	CurrentStamina = FMath::Clamp(SavedStamina, 0.0f, MaxStamina);
	ApplySprintingState(false);
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	SetActorTransform(SavedTransform, false, nullptr, ETeleportType::TeleportPhysics);
	if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
	{
		Movement->SetMovementMode(MOVE_Walking);
		Movement->Velocity = SavedVelocity;
	}
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()); IsValid(PlayerController))
	{
		PlayerController->SetControlRotation(RestoredControlRotation);
		PlayerController->SetIgnoreMoveInput(false);
		PlayerController->SetIgnoreLookInput(false);
	}
	ForceNetUpdate();
}

void APlayerCharacter::PresentSinglePlayerResult(const bool bEscaped)
{
	UWorld* World = GetWorld();
	if (bSinglePlayerResultPresented || !UsesSinglePlayerRules(World))
	{
		return;
	}
	bSinglePlayerEscaped = bEscaped;
	if (HasAuthority() && !IsLocallyControlled())
	{
		bSinglePlayerResultPresented = true;
		ApplySprintingState(false);
		if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
		{
			Movement->StopMovementImmediately();
			Movement->DisableMovement();
		}
		ClientPresentSinglePlayerResult(bEscaped);
		return;
	}
	if (!IsLocallyControlled())
	{
		return;
	}

	bSinglePlayerResultPresented = true;
	if (UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get(); IsValid(Settings))
	{
		Settings->FadeGameplaySFX(0.12f, 1.5f);
	}
	ApplySprintingState(false);
	if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!ensureMsgf(IsValid(PlayerController), TEXT("Single-player result requires a local player controller.")))
	{
		return;
	}
	PlayerController->SetIgnoreMoveInput(true);
	PlayerController->SetIgnoreLookInput(true);
	if (IsValid(SessionMenuWidget))
	{
		SessionMenuWidget->RemoveFromParent();
		SessionMenuWidget = nullptr;
	}
	if (IsValid(SinglePlayerResultWidget))
	{
		SinglePlayerResultWidget->RemoveFromParent();
	}

	SinglePlayerResultWidget = CreateWidget<UProjectProject01MatchResultWidget>(
		PlayerController, UProjectProject01MatchResultWidget::StaticClass());
	if (!ensureMsgf(IsValid(SinglePlayerResultWidget), TEXT("Unable to create the single-player result widget.")))
	{
		return;
	}
	SinglePlayerResultWidget->ConfigureSinglePlayerResult(bEscaped);
	// 사망 암전 위젯(900)이 같은 프레임에 남아 있어도 종료 메뉴가 뒤에 가려지지 않게 한다.
	SinglePlayerResultWidget->AddToViewport(1200);
	UE_LOG(LogTemp, Log, TEXT("Presented single-player result UI. Outcome=%s."),
		bEscaped ? TEXT("Escaped") : TEXT("Eliminated"));
	PlayerController->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(SinglePlayerResultWidget->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	PlayerController->SetInputMode(InputMode);
}

void APlayerCharacter::ClientPresentSinglePlayerResult_Implementation(const bool bEscaped)
{
	PresentSinglePlayerResult(bEscaped);
}

bool APlayerCharacter::HandlePartnerPushDeath(AHelperRearGuardCharacter* PushingHelper)
{
	if (!HasAuthority() || !IsValid(PushingHelper) || bGameOver || RemainingDeathCount <= 0)
	{
		return false;
	}
	if (!PushingHelper->CanApplyRetreatPushToPlayer(this))
	{
		return false;
	}
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	if (World->GetTimeSeconds() < NextDeathCountDamageAllowedWorldSeconds)
	{
		return true;
	}

	--RemainingDeathCount;
	NextDeathCountDamageAllowedWorldSeconds = World->GetTimeSeconds() +
		DamageFeedbackIntroSeconds + DamageFeedbackFadeSeconds;
	float FallPitchDirection = 0.0f;
	float FallRollDirection = 0.0f;
	ResolveFallDirection(PushingHelper->GetActorLocation(), FallPitchDirection, FallRollDirection);
	const float PainIntensity = StartingDeathCount > 0
		? FMath::Clamp(0.55f + 0.45f *
			(static_cast<float>(StartingDeathCount - RemainingDeathCount) / static_cast<float>(StartingDeathCount)),
			0.55f, 1.0f)
		: 1.0f;
	MulticastPlayPainAndDeathWorldSFX(false, PainIntensity);
	const float DamageSeverity = UProjectProject01DamageFeedbackWidget::CalculateDamageSeverity(
		RemainingDeathCount, StartingDeathCount);
	if (IsLocallyControlled())
	{
		PlayLocalDamageFeedback(FallPitchDirection, FallRollDirection, DamageSeverity);
	}
	else
	{
		ClientPlayDamageFeedback(FallPitchDirection, FallRollDirection, DamageSeverity);
	}
	UE_LOG(LogTemp, Warning, TEXT("Player %s lost one death count after being pushed by helper %s. Remaining death count: %d."),
		*GetName(), *PushingHelper->GetName(), RemainingDeathCount);
	if (RemainingDeathCount == 0)
	{
		RemoveGuardingHelpers();
	}

	ForceNetUpdate();
	return true;
}

void APlayerCharacter::ResolveFallDirection(
	const FVector& HitSourceLocation, float& OutPitchDirection, float& OutRollDirection) const
{
	FVector ViewForward = GetActorForwardVector();
	FVector ViewRight = GetActorRightVector();
	if (const AController* PlayerController = GetController(); IsValid(PlayerController))
	{
		const FRotator HorizontalView(0.0f, PlayerController->GetControlRotation().Yaw, 0.0f);
		ViewForward = HorizontalView.Vector();
		ViewRight = FRotationMatrix(HorizontalView).GetUnitAxis(EAxis::Y);
	}
	const FVector2D Direction = ResolveOppositeFallDirection(
		ViewForward, ViewRight, HitSourceLocation - GetActorLocation());
	OutPitchDirection = Direction.X;
	OutRollDirection = Direction.Y;
}

void APlayerCharacter::ClientPlayDamageFeedback_Implementation(
	const float FallPitchDirection, const float FallRollDirection, const float DamageSeverity)
{
	PlayLocalDamageFeedback(FallPitchDirection, FallRollDirection, DamageSeverity);
}

void APlayerCharacter::ClientPlayDeathSequence_Implementation(
	const float FallPitchDirection, const float FallRollDirection)
{
	PlayLocalDeathSequence(FallPitchDirection, FallRollDirection);
}

void APlayerCharacter::ClientPlayRescueFall_Implementation(
	const float FallPitchDirection, const float FallRollDirection)
{
	auto* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController()) return;
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);
	PlayLocalDeathSequence(FallPitchDirection, FallRollDirection, true);
}

void APlayerCharacter::PlayPainSFX(const bool bFatal, const float Intensity)
{
	if (GetNetMode() == NM_DedicatedServer || !IsValid(PainGroanSFXComponent))
	{
		return;
	}
	if (UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get(); IsValid(Settings))
	{
		PainGroanSFXComponent->SoundClass = Settings->GetSFXSoundClass();
	}
	PainGroanSFXComponent->SetVolumeMultiplier(PainGroanSFXVolume);
	if (IsValid(HeartbeatComponent))
		HeartbeatComponent->SuspendTensionBreathingForPain(bFatal, UPainGroanSynthComponent::GetReactionDuration(bFatal, Intensity));
	PainGroanSFXComponent->TriggerPain(bFatal, Intensity);
	if (IsLocallyControlled())
		if (auto* Pad = UProjectGamepadSubsystem::Get(this)) Pad->Pulse(bFatal ? 1.0f : FMath::Lerp(0.5f, 0.85f, FMath::Clamp(Intensity, 0.0f, 1.0f)), bFatal ? 0.6f : 0.3f, true);
}

void APlayerCharacter::PlayBodyFallSFX()
{
	if (GetNetMode() == NM_DedicatedServer || !IsValid(BodyFallSFXComponent))
	{
		return;
	}
	if (UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get(); IsValid(Settings))
	{
		BodyFallSFXComponent->SoundClass = Settings->GetSFXSoundClass();
	}
	BodyFallSFXComponent->SetVolumeMultiplier(BodyFallSFXVolume);
	BodyFallSFXComponent->TriggerBodyFall();
}

void APlayerCharacter::MulticastPlayPainAndDeathWorldSFX_Implementation(
	const bool bFatal, const float Intensity)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	PlayPainSFX(bFatal, FMath::Clamp(Intensity, 0.35f, 1.0f));
	if (!bFatal)
	{
		return;
	}
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		World->GetTimerManager().ClearTimer(BodyFallWorldSFXTimer);
		World->GetTimerManager().SetTimer(
			BodyFallWorldSFXTimer, this, &APlayerCharacter::PlayBodyFallSFX,
			FMath::Max(0.01f, DeathCameraStumbleSeconds + DeathCameraFallSeconds), false);
	}
}

void APlayerCharacter::PlayLocalDamageFeedback(
	const float FallPitchDirection, const float FallRollDirection, const float DamageSeverity, const bool bAlsoShowVFX)
{
	APlayerController* PlayerController = GetLocalPresentationController();
	if (!IsValid(PlayerController) || bCameraDeathFeedbackActive)
	{
		return;
	}
	if (bAlsoShowVFX)
	{
		if (IsValid(DamageFeedbackWidget)) DamageFeedbackWidget->RemoveFromParent();
		DamageFeedbackWidget = CreateWidget<UProjectProject01DamageFeedbackWidget>(
			PlayerController, UProjectProject01DamageFeedbackWidget::StaticClass());
		if (ensureMsgf(IsValid(DamageFeedbackWidget), TEXT("Unable to create player damage feedback widget.")))
		{
			DamageFeedbackWidget->Configure(
				DamageFeedbackIntroSeconds, DamageFeedbackFadeSeconds,
				DamageFeedbackMaxOpacity, DamageFeedbackMaxThicknessPixels, DamageSeverity);
			DamageFeedbackWidget->AddToViewport(850);
		}
	}
	RestoreFeedbackCamera();
	FeedbackCameraStartLocation = IsValid(Camera) ? Camera->GetRelativeLocation() : FVector::ZeroVector;
	FeedbackCameraStartRotation = IsValid(Camera) ? Camera->GetRelativeRotation() : FRotator::ZeroRotator;
	CameraFallPitchDirection = FMath::Clamp(FallPitchDirection, -1.0f, 1.0f);
	CameraFallRollDirection = FMath::Clamp(FallRollDirection, -1.0f, 1.0f);
	CameraFeedbackElapsedSeconds = 0.0f;
	bCameraHitFeedbackActive = true;
}

void APlayerCharacter::PlayLocalDeathSequence(
	const float FallPitchDirection, const float FallRollDirection, const bool bRescueFall)
{
	APlayerController* PlayerController = GetLocalPresentationController();
	if (!IsValid(PlayerController) || bCameraDeathFeedbackActive)
	{
		return;
	}
	RestoreFeedbackCamera();
	FeedbackCameraStartLocation = IsValid(Camera) ? Camera->GetRelativeLocation() : FVector::ZeroVector;
	FeedbackCameraStartRotation = IsValid(Camera) ? Camera->GetRelativeRotation() : FRotator::ZeroRotator;
	CameraFallPitchDirection = FMath::Clamp(FallPitchDirection, -1.0f, 1.0f);
	CameraFallRollDirection = FMath::Clamp(FallRollDirection, -1.0f, 1.0f);
	CameraFeedbackElapsedSeconds = 0.0f;
	bCameraDeathFeedbackActive = true;
	bCameraRescueFall = bRescueFall;
	bBodyFallSFXPlayed = false;
	if (UProjectProject01GameUserSettings* Settings = UProjectProject01GameUserSettings::Get(); !bRescueFall && IsValid(Settings))
	{
		Settings->FadeGameplaySFX(0.12f, GetDeathSequenceHandoffDelaySeconds());
	}

	// 최종 사망도 피격이므로 최대 강도의 붉은 테두리와 짧은 사망 신음을 동시에 시작한다.
	if (IsValid(DamageFeedbackWidget)) DamageFeedbackWidget->RemoveFromParent();
	DamageFeedbackWidget = CreateWidget<UProjectProject01DamageFeedbackWidget>(
		PlayerController, UProjectProject01DamageFeedbackWidget::StaticClass());
	if (ensureMsgf(IsValid(DamageFeedbackWidget), TEXT("Unable to create fatal damage feedback widget.")))
	{
		DamageFeedbackWidget->Configure(
			DamageFeedbackIntroSeconds, DamageFeedbackFadeSeconds,
			DamageFeedbackMaxOpacity, DamageFeedbackMaxThicknessPixels, 1.0f);
		DamageFeedbackWidget->AddToViewport(850);
	}
	if (IsValid(DeathFeedbackWidget)) DeathFeedbackWidget->RemoveFromParent();
	DeathFeedbackWidget = CreateWidget<UProjectProject01DeathFeedbackWidget>(
		PlayerController, UProjectProject01DeathFeedbackWidget::StaticClass());
	if (ensureMsgf(IsValid(DeathFeedbackWidget), TEXT("Unable to create player death feedback widget.")))
	{
		DeathFeedbackWidget->Configure(
			DeathCameraStumbleSeconds + DeathCameraFallSeconds,
			DeathBlackFadeSeconds, IsLocallyObserved() || !UsesSinglePlayerRules(GetWorld()));
		DeathFeedbackWidget->AddToViewport(900);
	}

	if (UWorld* World = GetWorld(); UsesSinglePlayerRules(World))
	{
		World->GetTimerManager().ClearTimer(SinglePlayerDeathResultTimer);
		World->GetTimerManager().SetTimer(
			SinglePlayerDeathResultTimer,
			FTimerDelegate::CreateWeakLambda(this, [this]() { PresentSinglePlayerResult(false); }),
			GetDeathSequenceHandoffDelaySeconds(), false);
	}
}

void APlayerCharacter::UpdateCameraFeedback(const float DeltaTime)
{
	if ((!bCameraHitFeedbackActive && !bCameraDeathFeedbackActive) || !IsValid(Camera))
	{
		return;
	}
	CameraFeedbackElapsedSeconds += FMath::Max(DeltaTime, 0.0f);
	const auto* Accessibility = UProjectProject01GameUserSettings::Get();
	const float MotionScale = IsValid(Accessibility) ? FMath::Clamp(Accessibility->GetScreenShakeScale(), 0.0f, 1.0f) : 1.0f;
	if (bCameraHitFeedbackActive)
	{
		const float TotalSeconds = DamageCameraStumbleSeconds + DamageCameraRecoverySeconds;
		if (CameraFeedbackElapsedSeconds >= TotalSeconds)
		{
			RestoreFeedbackCamera();
			return;
		}
		float Strength = 0.0f;
		if (CameraFeedbackElapsedSeconds <= DamageCameraStumbleSeconds)
		{
			const float Alpha = CameraFeedbackElapsedSeconds / DamageCameraStumbleSeconds;
			Strength = FMath::InterpEaseOut(0.0f, 1.0f, Alpha, 2.5f);
		}
		else
		{
			const float Alpha = (CameraFeedbackElapsedSeconds - DamageCameraStumbleSeconds) /
				DamageCameraRecoverySeconds;
			Strength = 1.0f - FMath::InterpEaseInOut(0.0f, 1.0f, Alpha, 2.0f);
		}
		Strength *= MotionScale;
		Camera->SetRelativeLocation(FeedbackCameraStartLocation + FVector(
			-CameraFallPitchDirection * 2.5f * Strength,
			CameraFallRollDirection * 3.5f * Strength,
			-2.0f * Strength));
		Camera->SetRelativeRotation(FeedbackCameraStartRotation + FRotator(
			CameraFallPitchDirection * DamageCameraTiltDegrees * Strength,
			0.0f,
			CameraFallRollDirection * DamageCameraTiltDegrees * Strength));
		return;
	}

	const float CameraSequenceSeconds = DeathCameraStumbleSeconds + DeathCameraFallSeconds;
	if (!bBodyFallSFXPlayed && CameraFeedbackElapsedSeconds >= CameraSequenceSeconds)
	{
		bBodyFallSFXPlayed = true;
	}
	const float StumbleAngle = FMath::Min(DeathCameraTiltDegrees * 0.16f, 12.0f);
	float TiltDegrees = StumbleAngle;
	float DropCentimeters = 5.0f;
	float SideShift = 5.0f;
	float NeckYawDegrees = 0.0f;
	const float NeckTurnDirection = !FMath::IsNearlyZero(CameraFallRollDirection)
		? FMath::Sign(CameraFallRollDirection)
		: (CameraFallPitchDirection >= 0.0f ? 1.0f : -1.0f);
	if (CameraFeedbackElapsedSeconds <= DeathCameraStumbleSeconds && DeathCameraStumbleSeconds > UE_SMALL_NUMBER)
	{
		const float Alpha = CameraFeedbackElapsedSeconds / DeathCameraStumbleSeconds;
		const float Eased = FMath::InterpEaseOut(0.0f, 1.0f, Alpha, 2.2f);
		TiltDegrees *= Eased;
		DropCentimeters *= Eased;
		SideShift *= Eased;
		// 사망 직후 목이 돌아가듯 시야가 먼저 180도 꺾인 뒤, 힘이 풀리며 쓰러진다.
		NeckYawDegrees = 180.0f * NeckTurnDirection * Eased;
	}
	else
	{
		const float FallAlpha = FMath::Clamp(
			(CameraFeedbackElapsedSeconds - DeathCameraStumbleSeconds) / DeathCameraFallSeconds, 0.0f, 1.0f);
		// 초반에는 버티다 힘이 풀린 듯 가속하고, 바닥 직전에는 과도한 튕김 없이 멈춘다.
		const float LimpAlpha = FMath::SmoothStep(0.0f, 1.0f, FMath::Pow(FallAlpha, 1.35f));
		const float DampedWobble = FMath::Sin(FallAlpha * UE_PI * 2.5f) * (1.0f - FallAlpha) * 1.4f;
		TiltDegrees = FMath::Lerp(StumbleAngle, DeathCameraTiltDegrees, LimpAlpha) + DampedWobble;
		DropCentimeters = FMath::Lerp(5.0f, DeathCameraDropCentimeters, LimpAlpha);
		SideShift = FMath::Lerp(5.0f, 13.0f, LimpAlpha);
		NeckYawDegrees = 180.0f * NeckTurnDirection;
	}
	DropCentimeters *= MotionScale;
	TiltDegrees *= MotionScale;
	SideShift *= MotionScale;
	NeckYawDegrees *= MotionScale;
	if (bCameraRescueFall)
	{
		NeckYawDegrees = 0.f;
		TiltDegrees *= .72f;
	}
	Camera->SetRelativeLocation(FeedbackCameraStartLocation + FVector(
		-CameraFallPitchDirection * SideShift,
		CameraFallRollDirection * SideShift,
		-DropCentimeters));
	Camera->SetRelativeRotation(FeedbackCameraStartRotation + FRotator(
		CameraFallPitchDirection * TiltDegrees,
		NeckYawDegrees,
		CameraFallRollDirection * TiltDegrees));
}

void APlayerCharacter::RestoreFeedbackCamera()
{
	if ((bCameraHitFeedbackActive || bCameraDeathFeedbackActive) && IsValid(Camera))
	{
		Camera->SetRelativeLocation(FeedbackCameraStartLocation);
		Camera->SetRelativeRotation(FeedbackCameraStartRotation);
	}
	bCameraHitFeedbackActive = false;
	bCameraDeathFeedbackActive = false;
	bCameraRescueFall = false;
	bBodyFallSFXPlayed = false;
	CameraFeedbackElapsedSeconds = 0.0f;
}

float APlayerCharacter::GetDeathSequenceHandoffDelaySeconds() const
{
	// 별도의 '사망했습니다' 문구를 기다리지 않고, 쓰러짐과 암전이 끝나면 즉시 결과/관전 화면으로 넘긴다.
	return FMath::Max(0.01f, DeathCameraStumbleSeconds + DeathCameraFallSeconds + DeathBlackFadeSeconds);
}

void APlayerCharacter::RemoveGuardingHelpers()
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		ensureMsgf(false, TEXT("Player %s could not remove its partner because its world is unavailable."), *GetName());
		return;
	}

	TArray<AActor*> HelperActors;
	UGameplayStatics::GetAllActorsOfClass(World, AHelperRearGuardCharacter::StaticClass(), HelperActors);
	for (AActor* HelperActor : HelperActors)
	{
		if (AHelperRearGuardCharacter* Helper = Cast<AHelperRearGuardCharacter>(HelperActor);
			IsValid(Helper) && Helper->IsGuardingPlayer(this))
		{
			Helper->Destroy();
		}
	}
}

void APlayerCharacter::ApplyGameOverState()
{
	ApplySprintingState(false);
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()); IsValid(PlayerController))
	{
		PlayerController->SetIgnoreMoveInput(true);
		PlayerController->SetIgnoreLookInput(true);
	}
	if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}
	else
	{
		ensureMsgf(false, TEXT("Player %s has no CharacterMovementComponent for game over."), *GetName());
	}

}

void APlayerCharacter::OnRep_GameOver()
{
	if (bGameOver)
	{
		ApplyGameOverState();
	}
}

void APlayerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(APlayerCharacter, DirectChaseRadius);
	DOREPLIFETIME(APlayerCharacter, RoamingOuterRadius);
	DOREPLIFETIME(APlayerCharacter, PlayerWalkSpeed);
	DOREPLIFETIME(APlayerCharacter, AffixSpeedScale);
	DOREPLIFETIME(APlayerCharacter, PlaygroundSpeedScale);
	DOREPLIFETIME(APlayerCharacter, PlaygroundStaminaScale);
	DOREPLIFETIME(APlayerCharacter, bInPlaygroundFire);
	DOREPLIFETIME(APlayerCharacter, bPlaygroundFlashlightRule);
	DOREPLIFETIME(APlayerCharacter, bPlaygroundFlashlightOn);
	DOREPLIFETIME_CONDITION(APlayerCharacter, PlaygroundFlashlightBattery, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(APlayerCharacter, bPlaygroundFlashlightLocked, COND_OwnerOnly);
	DOREPLIFETIME(APlayerCharacter, bPlaygroundEscapee);
	DOREPLIFETIME(APlayerCharacter, bPlaygroundEscapeeAfraid);
	DOREPLIFETIME(APlayerCharacter, AffixCue);
	DOREPLIFETIME(APlayerCharacter, RogueFootstepScale);
	DOREPLIFETIME(APlayerCharacter, RogueMannequinHearingScale);
	DOREPLIFETIME(APlayerCharacter, PlayerSprintSpeed);
	DOREPLIFETIME(APlayerCharacter, bIsSprinting);
	DOREPLIFETIME_CONDITION(APlayerCharacter, CurrentStamina, COND_OwnerOnly);
	DOREPLIFETIME(APlayerCharacter, DirectChaseHalfAngleDegrees);
	DOREPLIFETIME(APlayerCharacter, DirectChaseSectorRadius);
	DOREPLIFETIME(APlayerCharacter, RemainingDeathCount);
	DOREPLIFETIME(APlayerCharacter, bGameOver);
	DOREPLIFETIME(APlayerCharacter, bAwaitingMultiplayerRescue);
	DOREPLIFETIME_CONDITION(APlayerCharacter, ObserverPresentation, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(APlayerCharacter, ObserverFeedback, COND_SkipOwner);
}

void APlayerCharacter::DrawAIRangeDebug()
{
#if ENABLE_DRAW_DEBUG
	// Shipping과 데디케이티드 서버에서는 선이 그려지지 않으므로 부채꼴 계산도 생략한다.
	if (!bShowAIRangeDebug || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (!IsValid(GetWorld()) || !IsValid(Capsule))
	{
		return;
	}

	// 바닥과의 Z-fighting을 줄이기 위해 캡슐 바닥보다 약간 위에 수평 원을 그린다.
	FVector CircleCenter = GetActorLocation();
	CircleCenter.Z -= Capsule->GetScaledCapsuleHalfHeight();
	CircleCenter.Z += 5.0f;

	constexpr int32 CircleSegments = 64;
	constexpr float LineThickness = 7.5f;
	const FVector CircleAxisX = FVector::ForwardVector;
	const FVector CircleAxisY = FVector::RightVector;
	const FColor OuterRangeColor = FColor::Blue;
	const FColor SectorArcColor = FColor::Green;

	DrawDebugCircle(
		GetWorld(), CircleCenter, GetDirectChaseRadius(), CircleSegments, FColor::Red,
		false, 0.0f, 0, LineThickness, CircleAxisX, CircleAxisY, false);
	DrawDebugCircle(
		GetWorld(), CircleCenter, GetRoamingOuterRadius(), CircleSegments, OuterRangeColor,
		false, 0.0f, 0, LineThickness, CircleAxisX, CircleAxisY, false);
	
	const FVector MovementDirection = GetAIMovementDirection();
	const float HalfAngleDegrees = GetDirectChaseHalfAngleDegrees();
	const float InnerRadius = GetDirectChaseRadius();
	const float SectorRadius = GetDirectChaseSectorRadius();
	
	const FVector LeftBoundaryDirection = MovementDirection.RotateAngleAxis(-HalfAngleDegrees, FVector::UpVector).GetSafeNormal2D();
	const FVector RightBoundaryDirection = MovementDirection.RotateAngleAxis(HalfAngleDegrees, FVector::UpVector).GetSafeNormal2D();

	// 내부원 경계부터 설정한 부채꼴 반경까지만 좌우 경계선을 그린다.
	DrawDebugLine(
		GetWorld(), CircleCenter + LeftBoundaryDirection * InnerRadius,
		CircleCenter + LeftBoundaryDirection * SectorRadius,
		SectorArcColor, false, 0.0f, 0, LineThickness);
	DrawDebugLine(
		GetWorld(), CircleCenter + RightBoundaryDirection * InnerRadius,
		CircleCenter + RightBoundaryDirection * SectorRadius,
		SectorArcColor, false, 0.0f, 0, LineThickness);

	// 부채꼴의 끝 반경을 확인할 수 있도록 바깥쪽 원호를 그린다.
	constexpr int32 SectorArcSegments = 24;
	FVector PreviousArcPoint = CircleCenter + LeftBoundaryDirection * SectorRadius;
	for (int32 SegmentIndex = 1; SegmentIndex <= SectorArcSegments; ++SegmentIndex)
	{
		const float Alpha = static_cast<float>(SegmentIndex) / static_cast<float>(SectorArcSegments);
		const float AngleDegrees = FMath::Lerp(-HalfAngleDegrees, HalfAngleDegrees, Alpha);
		const FVector ArcDirection = MovementDirection.RotateAngleAxis(
			AngleDegrees, FVector::UpVector).GetSafeNormal2D();
		const FVector CurrentArcPoint = CircleCenter + ArcDirection * SectorRadius;

		DrawDebugLine(
			GetWorld(), PreviousArcPoint, CurrentArcPoint,
			SectorArcColor, false, 0.0f, 0, LineThickness);

		PreviousArcPoint = CurrentArcPoint;
	}

	// 심박 컴포넌트의 실제 발견 거리와 각도를 노란색 부채꼴로 표시한다.
	if (IsValid(HeartbeatComponent))
	{
		AController* PlayerController = GetController();
		if (!IsValid(PlayerController))
		{
			return;
		}

		FVector ViewLocation;
		FRotator ViewRotation;
		PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
		FVector HeartbeatDirection = ViewRotation.Vector();
		HeartbeatDirection.Z = 0.0f;
		HeartbeatDirection.Normalize();
		if (HeartbeatDirection.IsNearlyZero())
		{
			return;
		}

		const FColor HeartbeatColor = FColor::Yellow;

		const auto DrawHeartbeatViewSector = [this, &CircleCenter, &HeartbeatDirection, HeartbeatColor](
			const float Radius, const float HalfAngleDegrees, const float Thickness)
		{
			if (Radius <= 0.0f)
			{
				return;
			}
			const FVector LeftDirection = HeartbeatDirection.RotateAngleAxis(-HalfAngleDegrees, FVector::UpVector);
			const FVector RightDirection = HeartbeatDirection.RotateAngleAxis(HalfAngleDegrees, FVector::UpVector);

			DrawDebugLine(GetWorld(), CircleCenter, CircleCenter + LeftDirection * Radius,
				HeartbeatColor, false, 0.0f, 0, Thickness);
			DrawDebugLine(GetWorld(), CircleCenter, CircleCenter + RightDirection * Radius,
				HeartbeatColor, false, 0.0f, 0, Thickness);

			FVector PreviousHeartbeatPoint = CircleCenter + LeftDirection * Radius;
			for (int32 SegmentIndex = 1; SegmentIndex <= SectorArcSegments; ++SegmentIndex)
			{
				const float Alpha = static_cast<float>(SegmentIndex) / static_cast<float>(SectorArcSegments);
				const float Angle = FMath::Lerp(-HalfAngleDegrees, HalfAngleDegrees, Alpha);
				const FVector Direction = HeartbeatDirection.RotateAngleAxis(Angle, FVector::UpVector);
				const FVector CurrentPoint = CircleCenter + Direction * Radius;
				DrawDebugLine(GetWorld(), PreviousHeartbeatPoint, CurrentPoint,
					HeartbeatColor, false, 0.0f, 0, Thickness);
				PreviousHeartbeatPoint = CurrentPoint;
			}
		};

		DrawHeartbeatViewSector(
			HeartbeatComponent->GetEncounterVisionRange(),
			HeartbeatComponent->GetEncounterVisionHalfAngleDegrees(),
			LineThickness);
		DrawHeartbeatViewSector(
			HeartbeatComponent->GetBaseVisionRange(),
			HeartbeatComponent->GetBaseVisionHalfAngleDegrees(),
			LineThickness * 0.65f);
	}
#endif
}

// =========================================================================================================================
// 카메라 B 키 디버깅 관련
// =========================================================================================================================

void APlayerCharacter::ToggleDebugCamera()
{
    if (!IsValid(GetWorld()) || GetWorld()->WorldType != EWorldType::PIE || !IsLocallyControlled())
    {
        return;
    }
    if (bUseTopViewInPIE)
    {
        bUseTopViewInPIE = false;
        RestoreDebugControls();
        return;
    }

    APlayerController* PlayerController = Cast<APlayerController>(GetController());
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (!IsValid(PlayerController) || !IsValid(Movement) || !IsValid(Camera) ||
        !IsValid(DebugTopViewCamera) || !TopViewExtension.IsValid())
    {
        UE_LOG(LogTemp, Warning, TEXT("Debug camera controls unavailable on %s."), *GetName());
        return;
    }

    DebugInputController = PlayerController;
    SavedControlRotation = PlayerController->GetControlRotation();
    SavedCameraRelativeRotation = Camera->GetRelativeRotation();
    bSavedUseControllerRotationYaw = bUseControllerRotationYaw;
    bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
    bSavedUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
    bSavedCameraUsePawnControlRotation = Camera->bUsePawnControlRotation;
    bDebugControlsActive = true;

    bUseControllerRotationYaw = true;
    Movement->bOrientRotationToMovement = false;
    Movement->bUseControllerDesiredRotation = false;
    Camera->bUsePawnControlRotation = true;
    PlayerController->SetControlRotation(FRotator(0.0f, SavedControlRotation.Yaw, 0.0f));

    FInputModeGameAndUI DebugInputMode;
    DebugInputMode.SetHideCursorDuringCapture(false);
    DebugInputMode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
    PlayerController->SetInputMode(DebugInputMode);
    PlayerController->bShowMouseCursor = true;

    int32 SizeX = 0;
    int32 SizeY = 0;
    PlayerController->GetViewportSize(SizeX, SizeY);
    if (SizeX > 0 && SizeY > 0)
    {
        PlayerController->SetMouseLocation(SizeX / 2, SizeY / 2);
    }
    bHasDebugView = false;
    bUseTopViewInPIE = true;
}

void APlayerCharacter::RestoreDebugControls()
{
    bHasDebugView = false;
    if (!bDebugControlsActive)
    {
        return;
    }

    bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
    if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
    {
        Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
        Movement->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
    }
    if (IsValid(Camera))
    {
        Camera->bUsePawnControlRotation = bSavedCameraUsePawnControlRotation;
        Camera->SetRelativeRotation(SavedCameraRelativeRotation);
    }
    if (APlayerController* PlayerController = DebugInputController.Get(); IsValid(PlayerController))
    {
        // 조준한 수평 방향은 유지하고 기존 카메라의 상하 각도와 입력 방식을 복원한다.
        PlayerController->SetControlRotation(FRotator(
            SavedControlRotation.Pitch, PlayerController->GetControlRotation().Yaw, SavedControlRotation.Roll));
        PlayerController->bShowMouseCursor = false;
        PlayerController->SetInputMode(FInputModeGameOnly());
    }
    DebugInputController.Reset();
    bDebugControlsActive = false;
    bSkipNextLookInput = true;
}

void APlayerCharacter::UpdateDebugCursorAim()
{
    if (!bUseTopViewInPIE || !bHasDebugView || !IsLocallyControlled())
    {
        return;
    }

    APlayerController* PlayerController = DebugInputController.Get();
    UCapsuleComponent* Capsule = GetCapsuleComponent();
    if (!IsValid(PlayerController) || PlayerController->GetPawn() != this || !IsValid(Capsule))
    {
        return;
    }

    float MouseX = 0.0f;
    float MouseY = 0.0f;
    if (!PlayerController->GetMousePosition(MouseX, MouseY) ||
        DebugViewRect.Width() <= 0 || DebugViewRect.Height() <= 0 ||
        MouseX < DebugViewRect.Min.X || MouseX >= DebugViewRect.Max.X ||
        MouseY < DebugViewRect.Min.Y || MouseY >= DebugViewRect.Max.Y)
    {
        return;
    }

    FVector RayOrigin;
    FVector RayDirection;
    // 실제 표시한 탑뷰 행렬을 사용한다. 기본 카메라의 Deproject 함수는 사용하지 않는다.
    FSceneView::DeprojectScreenToWorld(
        FVector2D(MouseX, MouseY), DebugViewRect, DebugClipToWorld, RayOrigin, RayDirection);
    if (RayOrigin.ContainsNaN() || RayDirection.ContainsNaN() || FMath::Abs(RayDirection.Z) < 0.0001)
    {
        return;
    }

    const double GroundHeight = GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
    const double RayDistance = (GroundHeight - RayOrigin.Z) / RayDirection.Z;
    if (!FMath::IsFinite(RayDistance) || RayDistance < 0.0)
    {
        return;
    }
    FVector AimDirection = RayOrigin + RayDirection * RayDistance - GetActorLocation();
    AimDirection.Z = 0.0;
    // 커서가 캐릭터 중심에 가까우면 작은 위치 오차로 방향이 뒤집히지 않도록 유지한다.
    if (AimDirection.ContainsNaN() || AimDirection.SizeSquared() < 25.0 * 25.0)
    {
        return;
    }

    const FRotator AimRotation(0.0f, AimDirection.Rotation().Yaw, 0.0f);
    PlayerController->SetControlRotation(AimRotation);
    SetActorRotation(AimRotation);
}

void APlayerCharacter::SetPlaygroundFlashlightRule(const bool bRuleOn)
{
	if (!HasAuthority() || bPlaygroundFlashlightRule == bRuleOn) return;
	bPlaygroundFlashlightRule = bRuleOn;
	if (!bRuleOn) { bPlaygroundFlashlightOn = false; bPlaygroundFlashlightLocked = false; }
	PlaygroundFlashlightBattery = ProjectPlaygroundRules::FlashlightBatterySeconds;
	RefreshPlaygroundFlashlightBeam();
	ForceNetUpdate();
}

void APlayerCharacter::SetPlaygroundFlashlightOn(const bool bOn)
{
	if (!HasAuthority() || !bPlaygroundFlashlightRule || bPlaygroundFlashlightOn == bOn) return;
	if (bOn && (bPlaygroundFlashlightLocked || PlaygroundFlashlightBattery <= 0.f || bGameOver)) return;
	bPlaygroundFlashlightOn = bOn;
	RefreshPlaygroundFlashlightBeam();
	ForceNetUpdate();
}

void APlayerCharacter::RequestTogglePlaygroundFlashlight()
{
	if (!IsLocallyControlled() || !bPlaygroundFlashlightRule) return;
	if (HasAuthority()) SetPlaygroundFlashlightOn(!bPlaygroundFlashlightOn);
	else ServerSetPlaygroundFlashlight(!bPlaygroundFlashlightOn);
}

void APlayerCharacter::ServerSetPlaygroundFlashlight_Implementation(const bool bOn)
{
	SetPlaygroundFlashlightOn(bOn);
}

void APlayerCharacter::TickPlaygroundFlashlight(const float DeltaTime)
{
	using namespace ProjectPlaygroundRules;
	if (bPlaygroundFlashlightOn)
	{
		PlaygroundFlashlightBattery = FMath::Max(0.f, PlaygroundFlashlightBattery - DeltaTime);
		if (PlaygroundFlashlightBattery <= 0.f)
		{
			// Empty: the light goes out and stays out a moment, so it cannot be flicked on at once.
			bPlaygroundFlashlightOn = false; bPlaygroundFlashlightLocked = true; PlaygroundFlashlightUnlockIn = FlashlightEmptyLockSeconds;
			RefreshPlaygroundFlashlightBeam(); ForceNetUpdate();
		}
		return;
	}
	PlaygroundFlashlightBattery = FMath::Min(FlashlightBatterySeconds, PlaygroundFlashlightBattery + DeltaTime * FlashlightRechargePerSecond);
	if (bPlaygroundFlashlightLocked && (PlaygroundFlashlightUnlockIn -= DeltaTime) <= 0.f) { bPlaygroundFlashlightLocked = false; ForceNetUpdate(); }
}

void APlayerCharacter::SetPlaygroundEscapee(const bool bEscapee)
{
	if (!HasAuthority() || bPlaygroundEscapee == bEscapee) return;
	bPlaygroundEscapee = bEscapee;
	ApplyPlayerWalkSpeed();
	OnRep_PlaygroundEscapee();
	ForceNetUpdate();
}

void APlayerCharacter::SetPlaygroundEscapeeAfraid(const bool bAfraid)
{
	if (!HasAuthority() || bPlaygroundEscapeeAfraid == bAfraid) return;
	bPlaygroundEscapeeAfraid = bAfraid;
	OnRep_PlaygroundEscapee();
	ForceNetUpdate();
}

void APlayerCharacter::OnRep_PlaygroundEscapee()
{
	if (IsValid(PlaygroundEscapeeMarker)) PlaygroundEscapeeMarker->SetVisibility(bPlaygroundEscapee);
	if (IsValid(PlaygroundEscapeeFearLabel)) PlaygroundEscapeeFearLabel->SetVisibility(bPlaygroundEscapee && bPlaygroundEscapeeAfraid);
}

void APlayerCharacter::OnRep_PlaygroundFlashlight()
{
	RefreshPlaygroundFlashlightBeam();
}

void APlayerCharacter::RefreshPlaygroundFlashlightBeam()
{
	if (IsValid(PlaygroundFlashlightBeam)) PlaygroundFlashlightBeam->SetVisibility(IsPlaygroundFlashlightOn());
}

void APlayerCharacter::SetPlaygroundInFire(const bool bInFire)
{
	if (!HasAuthority() || bInPlaygroundFire == bInFire) return;
	bInPlaygroundFire = bInFire;
	ForceNetUpdate();
}

bool APlayerCharacter::HandlePlaygroundFireDamage()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || bGameOver || !IsValid(World)) return false;
	auto* Mode = World->GetAuthGameMode<AMultiplayTestGameMode>();
	const auto* MatchController = Cast<AMultiplayTestPlayerController>(GetController());
	const bool bServerBot = MatchController && MatchController->IsServerControlledBot();
	auto Feedback = [this, bServerBot](float Severity)
	{
		MulticastPlayPainAndDeathWorldSFX(false, .6f);
		RecordObserverFeedback(0.f, 0.f, Severity, false);
		if (IsLocallyControlled()) PlayLocalDamageFeedback(0.f, 0.f, Severity);
		else if (!bServerBot) ClientPlayDamageFeedback(0.f, 0.f, Severity);
	};
	if (Mode && Mode->HasPlaygroundInfiniteLives())
	{
		// Infinite lives: nobody is out; the fire sends the survivor back to the floor start like a catch would.
		FTransform Start;
		Feedback(.45f);
		if (Mode->FindPlaygroundFloorStart(this, Start)) FinishPlaygroundRespawn(Start);
		return true;
	}
	if (RemainingDeathCount > 1)
	{
		--RemainingDeathCount;
		Feedback(UProjectProject01DamageFeedbackWidget::CalculateDamageSeverity(RemainingDeathCount, StartingDeathCount));
		if (Mode) Mode->NotifySurvivorDeathCountLost(this);
		ForceNetUpdate();
		return true;
	}
	return HandleFallDeath(); // The last death count: out, the same way as a fatal fall.
}

void APlayerCharacter::SetPlaygroundHandicap(const float SpeedScale, const float StaminaScale)
{
	// Docs/CustomGamePlayground.md 12.1: stamina is applied as efficiency (drain / scale, recovery * scale), so the
	// stamina bar keeps its usual maximum.
	if (!HasAuthority()) return;
	PlaygroundSpeedScale = FMath::Clamp(SpeedScale, 0.8f, 1.2f);
	PlaygroundStaminaScale = FMath::Clamp(StaminaScale, 0.6f, 1.4f);
	ApplyPlayerWalkSpeed();
	ForceNetUpdate();
}

void APlayerCharacter::SetAffixSpeedScale(const float Scale)
{
	if (!HasAuthority()) return;
	const float Clamped = FMath::Clamp(Scale, 0.5f, 1.5f);
	if (FMath::IsNearlyEqual(Clamped, AffixSpeedScale, 0.005f)) return;
	AffixSpeedScale = Clamped;
	ApplyPlayerWalkSpeed();
}

void APlayerCharacter::SetBotSpeedScale(const float Scale)
{
	if (!HasAuthority()) return;
	const float Clamped = FMath::Clamp(Scale, 0.5f, 1.2f);
	if (FMath::IsNearlyEqual(Clamped, BotSpeedScale, 0.005f)) return;
	BotSpeedScale = Clamped;
	ApplyPlayerWalkSpeed();
	// Balance diagnostics (grep "[BotSpeed]"): once per change, so the speed knob can be confirmed in ladder logs.
	UE_LOG(LogTemp, Display, TEXT("[BotSpeed] %s Scale=%.2f MaxWalkSpeed=%.0f"), *GetName(), BotSpeedScale, IsValid(GetCharacterMovement()) ? GetCharacterMovement()->MaxWalkSpeed : -1.0f);
}

void APlayerCharacter::SetAffixSprintBlocked(const bool bBlocked)
{
	if (!HasAuthority() || bAffixSprintBlocked == bBlocked) return;
	bAffixSprintBlocked = bBlocked;
	// The owner predicts sprinting; tell it right away so it does not run ahead of the server.
	if (bBlocked && bIsSprinting) { ApplySprintingState(false); ClientCorrectSprinting(false); }
}

void APlayerCharacter::SetRogueFootstepScale(const float Everyone, const float ForMannequin)
{
	const float A = FMath::Clamp(Everyone, 0.0f, 2.0f), B = FMath::Clamp(ForMannequin, 1.0f, 2.0f);
	if (FMath::IsNearlyEqual(A, RogueFootstepScale) && FMath::IsNearlyEqual(B, RogueMannequinHearingScale)) return;
	RogueFootstepScale = A; RogueMannequinHearingScale = B;
}

void APlayerCharacter::AddRogueStamina(const float Amount)
{
	if (!HasAuthority() || Amount <= 0.0f) return;
	CurrentStamina = FMath::Min(MaxStamina * RogueMaxStaminaScale, CurrentStamina + Amount);
}

void APlayerCharacter::SetAffixCue(const FLinearColor& Color, const float Strength)
{
	if (!HasAuthority()) return;
	const uint8 Alpha = uint8(FMath::RoundToInt(FMath::Clamp(Strength, 0.0f, 1.0f) * 10.0f) * 25);
	const FColor Rgb = Color.ToFColor(false);
	const FColor Next = Alpha == 0 ? FColor(0, 0, 0, 0) : FColor(Rgb.R, Rgb.G, Rgb.B, Alpha);
	if (Next == AffixCue) return;
	AffixCue = Next;
	if (GetNetMode() != NM_DedicatedServer) OnRep_AffixCue();
}

void APlayerCharacter::OnRep_AffixCue()
{
	// A small glow at head height: seen where this survivor is seen.
	if (AffixCue.A == 0)
	{
		if (AffixCueLight) AffixCueLight->SetVisibility(false);
		return;
	}
	if (!AffixCueLight)
	{
		AffixCueLight = NewObject<UPointLightComponent>(this, TEXT("AffixCueLight"));
		AffixCueLight->SetupAttachment(GetRootComponent());
		AffixCueLight->SetRelativeLocation(FVector(0, 0, 70));
		AffixCueLight->SetAttenuationRadius(120.0f);
		AffixCueLight->SetCastShadows(false);
		AffixCueLight->RegisterComponent();
	}
	AffixCueLight->SetLightColor(FLinearColor(AffixCue.R / 255.0f, AffixCue.G / 255.0f, AffixCue.B / 255.0f));
	AffixCueLight->SetIntensity(1200.0f * (AffixCue.A / 250.0f));
	AffixCueLight->SetVisibility(true);
}
