// Fill out your copyright notice in the Description page of Project Settings.


#include "MannequinAICharacter.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "ProjectProject01GameInstance.h"
#include "Net/UnrealNetwork.h"
#include "ProjectProject01TuningData.h"
#include "MultiplayTestGameMode.h"
#include "MultiplayTestPlayerController.h"
#include "PlayerCharacter.h"
#include "UObject/ConstructorHelpers.h"

// 바닥 검사 및 재생 헤더
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "ProjectProject01SpatialAudio.h"
#include "FootstepSynthComponent.h"
#include "ProjectReplicationBudgetComponent.h"


// Sets default values
AMannequinAICharacter::AMannequinAICharacter()
{
 	// Set this character to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;
	CreateDefaultSubobject<UProjectReplicationBudgetComponent>(TEXT("Replication Budget"));
	FootstepSFXComponent = CreateDefaultSubobject<UFootstepSynthComponent>(TEXT("Footstep SFX Component"));
	FootstepSFXComponent->SetupAttachment(RootComponent);
	FootstepSFXComponent->Configure(EProjectProject01FootstepStyle::MarblePlastic, 0.9f, false);
	ControlSlotLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Control Slot Label"));
	ControlSlotLabel->SetupAttachment(RootComponent);
	ControlSlotLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 125.0f));
	ControlSlotLabel->SetHorizontalAlignment(EHTA_Center);
	ControlSlotLabel->SetVerticalAlignment(EVRTA_TextCenter);
	ControlSlotLabel->SetWorldSize(42.0f);
	ControlSlotLabel->SetTextRenderColor(FColor(255, 64, 64));
	ControlSlotLabel->SetCastShadow(false);
	ControlSlotLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ControlSlotLabel->SetVisibility(false);
	// Custom game pair gaze: "x2" over the head (amber, everyone sees it), above the mannequin player's number.
	PairGazeLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Pair Gaze Label"));
	PairGazeLabel->SetupAttachment(RootComponent);
	PairGazeLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 160.0f));
	PairGazeLabel->SetHorizontalAlignment(EHTA_Center);
	PairGazeLabel->SetVerticalAlignment(EVRTA_TextCenter);
	PairGazeLabel->SetWorldSize(34.0f);
	PairGazeLabel->SetTextRenderColor(FColor(255, 190, 60));
	PairGazeLabel->SetText(FText::FromString(TEXT("x2")));
	PairGazeLabel->SetCastShadow(false);
	PairGazeLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PairGazeLabel->SetVisibility(false);

	static ConstructorHelpers::FObjectFinder<UInputMappingContext> MannequinInputContext(
		TEXT("/Game/MyProject/Input/IMC_PlayerControl.IMC_PlayerControl"));
	if (MannequinInputContext.Succeeded())
	{
		IMC_MannequinControl = MannequinInputContext.Object;
	}

	static ConstructorHelpers::FObjectFinder<UInputAction> MannequinMoveAction(
		TEXT("/Game/MyProject/Input/IA_Player_Move.IA_Player_Move"));
	if (MannequinMoveAction.Succeeded())
	{
		IA_MannequinMove = MannequinMoveAction.Object;
	}

	static ConstructorHelpers::FObjectFinder<UInputAction> MannequinLookAction(
		TEXT("/Game/MyProject/Input/IA_Player_Look.IA_Player_Look"));
	if (MannequinLookAction.Succeeded())
	{
		IA_MannequinLook = MannequinLookAction.Object;
	}

}

void AMannequinAICharacter::SetControlSlotForGameMode(const int32 InControlSlot)
{
	if (!HasAuthority())
	{
		return;
	}
	ControlSlot = FMath::Clamp(InControlSlot, -1, 9);
	RefreshControlSlotLabelVisibility();
	ForceNetUpdate();
}

void AMannequinAICharacter::RefreshControlSlotLabelVisibility()
{
	if (!IsValid(ControlSlotLabel) || !IsValid(GetWorld()))
	{
		return;
	}

	bool bVisibleToLocalMannequinPlayer = false;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const AMultiplayTestPlayerController* LocalController = Cast<AMultiplayTestPlayerController>(It->Get());
		if (IsValid(LocalController) && LocalController->IsLocalController() &&
			IsValid(LocalController->GetViewedMannequin()))
		{
			bVisibleToLocalMannequinPlayer = true;
			break;
		}
	}

	ControlSlotLabel->SetText(ControlSlot >= 0 ? FText::AsNumber(ControlSlot) : FText::GetEmpty());
	ControlSlotLabel->SetVisibility(bVisibleToLocalMannequinPlayer && ControlSlot >= 0);
}

void AMannequinAICharacter::OnRep_ControlSlot()
{
	RefreshControlSlotLabelVisibility();
}

// Called when the game starts or when spawned
void AMannequinAICharacter::BeginPlay()
{
	// The capsule alone tells triggers what this mannequin touches. The blueprints also turn overlaps on for the mesh, which asked
	// again for every physics bone on every move (99 mannequins: about 3,400 queries a frame) and nothing listens to the answers.
	// Only overlap events go: sight lines and blocking hits still meet the bones. This wins over the blueprint's checkbox.
	GetMesh()->SetGenerateOverlapEvents(false);
	// The physics bones follow the pose once a frame, every mannequin together and on several threads, instead of about 1.6 times each
	// on the game thread. A sight line can then meet bones that are one frame old; those checks gave the same answers (2026-12-29).
	GetMesh()->bDeferKinematicBoneUpdate = true;
	Super::BeginPlay();

	if (UWorld* World = GetWorld(); IsValid(World) && World->GetNetMode() != NM_Client)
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
}

// Called every frame
static void CountIdle(AMannequinAICharacter& Body)
{
	static int64 All = 0, Paused = 0, Still = 0, StillMoved = 0, NoMode = 0, Hidden = 0, HiddenStill = 0, Far = 0, FarSeen = 0;
	static double Reported = 0;
	struct FBefore { FVector At = FVector::ZeroVector; FQuat Turn = FQuat::Identity; bool bStill = false; };
	static TMap<FObjectKey, FBefore> Last;
	const UCharacterMovementComponent* Move = Body.GetCharacterMovement();
	const USkeletalMeshComponent* Mesh = Body.GetMesh();
	if (!Move || !Mesh) return;
	FBefore& Before = Last.FindOrAdd(FObjectKey(&Body));
	const FVector At = Body.GetActorLocation(); const FQuat Turn = Body.GetActorQuat();
	const bool bStill = Move->Velocity.IsNearlyZero(.01) && Move->GetCurrentAcceleration().IsNearlyZero(.01);
	++All; Paused += Mesh->bPauseAnims; NoMode += Move->MovementMode == MOVE_None; Still += bStill;
	// Resting is only safe when a still body really stays where it is.
	StillMoved += bStill && Before.bStill && (!Before.At.Equals(At, .01) || !Before.Turn.Equals(Turn, .0001));
	const bool bHidden = !Mesh->bRecentlyRendered; Hidden += bHidden; HiddenStill += bHidden && bStill;
	if (const APlayerController* PC = Body.GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
	{
		const bool bFar = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), At) > 3000; Far += bFar; FarSeen += bFar && !bHidden;
	}
	Before.At = At; Before.Turn = Turn; Before.bStill = bStill;
	if (FPlatformTime::Seconds() - Reported > 5)
	{
		Reported = FPlatformTime::Seconds();
		UE_LOG(LogTemp, Display, TEXT("[IdleStudy] all=%lld paused=%lld still=%lld stillmoved=%lld nomode=%lld hidden=%lld hiddenstill=%lld far30m=%lld farseen=%lld animoption=%d uro=%d lods=%d"),
			All, Paused, Still, StillMoved, NoMode, Hidden, HiddenStill, Far, FarSeen, int32(Mesh->VisibilityBasedAnimTickOption), int32(Mesh->bEnableUpdateRateOptimizations), Mesh->GetNumLODs());
	}
}

void AMannequinAICharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	CountIdle(*this);
	if (IsValid(FootstepSFXComponent))
	{
		FootstepSFXComponent->UpdateFootsteps(DeltaTime);
	}
	if (HasAuthority())
	{
		RemoveSeparatedCatchContacts();
	}
	if (IsValid(PairGazeLabel) && PairGazeLabel->IsVisible())
		if (const APlayerController* LocalController = GetWorld()->GetFirstPlayerController(); IsValid(LocalController) && IsValid(LocalController->PlayerCameraManager))
		{
			const FVector ToCamera = LocalController->PlayerCameraManager->GetCameraLocation() - PairGazeLabel->GetComponentLocation();
			if (!ToCamera.IsNearlyZero()) PairGazeLabel->SetWorldRotation(ToCamera.Rotation());
		}
	if (IsValid(ControlSlotLabel) && ControlSlotLabel->IsVisible())
	{
		if (const APlayerController* LocalController = GetWorld()->GetFirstPlayerController();
			IsValid(LocalController) && IsValid(LocalController->PlayerCameraManager))
		{
			const FVector ToCamera = LocalController->PlayerCameraManager->GetCameraLocation()
				- ControlSlotLabel->GetComponentLocation();
			if (!ToCamera.IsNearlyZero())
			{
				ControlSlotLabel->SetWorldRotation(ToCamera.Rotation());
			}
		}
	}
}

void AMannequinAICharacter::NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp,
	const bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit)
{
	Super::NotifyHit(MyComp, Other, OtherComp, bSelfMoved, HitLocation, HitNormal, NormalImpulse, Hit);
	TryCatchSurvivor(Other);
}

// Called to bind functionality to input
void AMannequinAICharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!IsValid(EnhancedInputComponent))
	{
		UE_LOG(LogTemp, Error, TEXT("Mannequin input component is missing on %s."), *GetName());
		return;
	}

	if (!IsValid(IA_MannequinMove) || !IsValid(IA_MannequinLook))
	{
		ensureMsgf(false, TEXT("Mannequin input actions are missing on %s."), *GetName());
		UE_LOG(LogTemp, Error, TEXT("Mannequin input actions are missing on %s."), *GetName());
		return;
	}

	EnhancedInputComponent->BindAction(IA_MannequinMove, ETriggerEvent::Triggered, this, &AMannequinAICharacter::Move);
	EnhancedInputComponent->BindAction(IA_MannequinLook, ETriggerEvent::Triggered, this, &AMannequinAICharacter::Look);
}

void AMannequinAICharacter::SetFrozen(bool bFrozen)
{
	bLegacyAnimationFrozen = bFrozen;
	RefreshFrozenAnimationState();
}

void AMannequinAICharacter::ApplyMannequinTuning(const FMannequinAITuningRow& Tuning)
{
	MannequinWalkSpeed = FMath::Max(0.0f, Tuning.MannequinWalkSpeed);
	ApplyMannequinWalkSpeed();

	if (HasAuthority())
	{
		ForceNetUpdate();
	}
}

void AMannequinAICharacter::SetFrozenBySurvivorVision(bool bFrozen)
{
	if (!HasAuthority() || bFrozenBySurvivorVision == bFrozen)
	{
		return;
	}

	bFrozenBySurvivorVision = bFrozen;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!ensureMsgf(IsValid(Movement), TEXT("Mannequin %s has no CharacterMovementComponent."), *GetName()))
	{
		return;
	}

	Movement->StopMovementImmediately();
	if (bFrozenBySurvivorVision)
	{
		MovementModeBeforeSurvivorVisionFreeze = Movement->MovementMode;
		CustomMovementModeBeforeSurvivorVisionFreeze = Movement->CustomMovementMode;
		Movement->DisableMovement();
	}
	else
	{
		const EMovementMode RestoredMovementMode = MovementModeBeforeSurvivorVisionFreeze == MOVE_None
			? MOVE_Walking
			: MovementModeBeforeSurvivorVisionFreeze.GetValue();
		Movement->SetMovementMode(RestoredMovementMode, CustomMovementModeBeforeSurvivorVisionFreeze);
	}

	RefreshFrozenAnimationState();
	ForceNetUpdate();
}

void AMannequinAICharacter::OnRep_SurvivorVisionFrozen()
{
	if (UCharacterMovementComponent* Movement = GetCharacterMovement(); IsValid(Movement))
	{
		Movement->StopMovementImmediately();
	}
	RefreshFrozenAnimationState();
}

void AMannequinAICharacter::OnRep_MannequinWalkSpeed()
{
	ApplyMannequinWalkSpeed();
}

void AMannequinAICharacter::ApplyMannequinWalkSpeed()
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!ensureMsgf(IsValid(Movement), TEXT("Mannequin %s has no CharacterMovementComponent."), *GetName()))
	{
		return;
	}

	Movement->MaxWalkSpeed = FMath::Max(0.0f, MannequinWalkSpeed * AffixSpeedScale * PlaygroundSpeedScale * (bPlaygroundFireSlow ? 0.6f : 1.0f));
}

void AMannequinAICharacter::SetManualControlEnabled(bool bEnabled)
{
	if (!HasAuthority())
	{
		return;
	}

	bManualControlEnabled = bEnabled;
	ApplyManualRotationSettings();
	if (bManualControlEnabled)
	{
		SetMultiplayActivity(EMultiplayMannequinActivity::ManualControl);
		bPostPossessionChaseCommandQueued = false;
		ActivePostPossessionCommand = EPostPossessionCommand::None;
	}
	ForceNetUpdate();
}

void AMannequinAICharacter::SetMultiplayCommand(const EMultiplayMannequinCommand NewCommand)
{
	if (!HasAuthority())
	{
		return;
	}

	MultiplayCommand = NewCommand;
	ForceNetUpdate();
}

void AMannequinAICharacter::SetMultiplayActivity(const EMultiplayMannequinActivity NewActivity)
{
	if (!HasAuthority() || MultiplayActivity == NewActivity)
	{
		return;
	}
	MultiplayActivity = NewActivity;
	ForceNetUpdate();
}

bool AMannequinAICharacter::QueuePostPossessionChaseCommand()
{
	if (!HasAuthority() || !bManualControlEnabled)
	{
		return false;
	}

	bPostPossessionChaseCommandQueued = true;
	return true;
}

void AMannequinAICharacter::ActivatePostPossessionCommand()
{
	if (!HasAuthority())
	{
		return;
	}

	ActivePostPossessionCommand = bPostPossessionChaseCommandQueued
		? EPostPossessionCommand::ChaseNearestSurvivor
		: EPostPossessionCommand::HoldPosition;
	bPostPossessionChaseCommandQueued = false;
}

bool AMannequinAICharacter::IsPostPossessionCommandActive() const
{
	return ActivePostPossessionCommand != EPostPossessionCommand::None;
}

bool AMannequinAICharacter::ShouldHoldPostPossessionCommand() const
{
	return IsPostPossessionCommandActive() &&
		ActivePostPossessionCommand == EPostPossessionCommand::HoldPosition;
}

bool AMannequinAICharacter::ShouldChasePostPossessionCommand() const
{
	return IsPostPossessionCommandActive() &&
		ActivePostPossessionCommand == EPostPossessionCommand::ChaseNearestSurvivor;
}

FString AMannequinAICharacter::GetDiagnosticCommandState() const
{
	if (bPostPossessionChaseCommandQueued) return TEXT("QueuedChase");
	if (ShouldHoldPostPossessionCommand()) return TEXT("HoldPosition");
	if (ShouldChasePostPossessionCommand()) return TEXT("ChaseNearestSurvivor");
	return TEXT("None");
}

void AMannequinAICharacter::GetDiagnosticAppliedTuning(FMannequinAITuningRow& OutTuning) const
{
	OutTuning.MannequinWalkSpeed = IsValid(GetCharacterMovement()) ? GetCharacterMovement()->MaxWalkSpeed : 0.0f;
}

void AMannequinAICharacter::TryCatchSurvivor(AActor* OtherActor)
{
	if (!HasAuthority())
	{
		return;
	}

	APlayerCharacter* PlayerCharacter = Cast<APlayerCharacter>(OtherActor);
	if (!IsValid(PlayerCharacter) || PlayerCharacter->IsGameOver())
	{
		return;
	}
	const bool bDirectMultiplayerControl = bManualControlEnabled &&
		IsValid(Cast<AMultiplayTestPlayerController>(GetController()));
	if (!bCatchDamageEnabled && !bDirectMultiplayerControl)
	{
		return;
	}

	const bool bAlreadyCaughtInCurrentContact = CaughtSurvivorsInCurrentContact.ContainsByPredicate(
		[PlayerCharacter](const TWeakObjectPtr<APlayerCharacter>& ExistingPlayer)
		{
			return ExistingPlayer.Get() == PlayerCharacter;
		});
	if (bAlreadyCaughtInCurrentContact)
	{
		return;
	}

	CaughtSurvivorsInCurrentContact.Add(PlayerCharacter);
	if (!PlayerCharacter->HandleMannequinCatch(this))
	{
		CaughtSurvivorsInCurrentContact.RemoveSingleSwap(PlayerCharacter);
	}
}

void AMannequinAICharacter::SetCatchDamageEnabled(const bool bEnabled)
{
	if (!HasAuthority())
	{
		return;
	}
	bCatchDamageEnabled = bEnabled;
	ForceNetUpdate();
}

bool AMannequinAICharacter::ToggleCatchDamageEnabled()
{
	if (HasAuthority())
	{
		SetCatchDamageEnabled(!bCatchDamageEnabled);
	}
	return bCatchDamageEnabled;
}

void AMannequinAICharacter::RemoveSeparatedCatchContacts()
{
	const UCapsuleComponent* MannequinCapsule = GetCapsuleComponent();
	if (!IsValid(MannequinCapsule))
	{
		ensureMsgf(false, TEXT("Mannequin %s has no capsule for catch-contact cleanup."), *GetName());
		CaughtSurvivorsInCurrentContact.Reset();
		return;
	}

	const float MannequinRadius = MannequinCapsule->GetScaledCapsuleRadius();
	CaughtSurvivorsInCurrentContact.RemoveAll([this, MannequinRadius](const TWeakObjectPtr<APlayerCharacter>& CaughtPlayer)
	{
		const APlayerCharacter* PlayerCharacter = CaughtPlayer.Get();
		const UCapsuleComponent* PlayerCapsule = IsValid(PlayerCharacter) ? PlayerCharacter->GetCapsuleComponent() : nullptr;
		if (!IsValid(PlayerCapsule))
		{
			return true;
		}

		FVector HorizontalSeparation = PlayerCharacter->GetActorLocation() - GetActorLocation();
		HorizontalSeparation.Z = 0.0f;
		const float RecatchDistance = MannequinRadius + PlayerCapsule->GetScaledCapsuleRadius() + 10.0f;
		return HorizontalSeparation.SizeSquared() > FMath::Square(RecatchDistance);
	});
}

void AMannequinAICharacter::RefreshFrozenAnimationState()
{
	if (USkeletalMeshComponent* MannequinMesh = GetMesh())
	{
		MannequinMesh->bPauseAnims = bLegacyAnimationFrozen || bFrozenBySurvivorVision;
	}
}

int32 AMannequinAICharacter::GetControlSlot() const
{
	return FMath::Clamp(ControlSlot, -1, 9);
}

void AMannequinAICharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	RegisterLocalInputMapping();
}

void AMannequinAICharacter::OnRep_ManualControlEnabled()
{
	ApplyManualRotationSettings();
}

void AMannequinAICharacter::ApplyManualRotationSettings()
{
	UCharacterMovementComponent* Movement=GetCharacterMovement();
	if (!Movement) return;
	if (bManualControlEnabled && !bHasSavedRotationSettings)
	{
		bHasSavedRotationSettings=true;
		bSavedUseControllerYaw=bUseControllerRotationYaw;
		bSavedOrientRotationToMovement=Movement->bOrientRotationToMovement;
		bSavedUseControllerDesiredRotation=Movement->bUseControllerDesiredRotation;
		bUseControllerRotationYaw=true;
		Movement->bOrientRotationToMovement=false;
		if (auto* PC=Cast<AMultiplayTestPlayerController>(GetController());PC && PC->IsLocalController())
		{
			PC->ResolveMannequinCameraRotation(this,0);
			Movement->bUseControllerDesiredRotation=PC->IsManualMannequinCameraReady();
		}
		else Movement->bUseControllerDesiredRotation=true;
	}
	else if (!bManualControlEnabled && bHasSavedRotationSettings)
	{
		bUseControllerRotationYaw=bSavedUseControllerYaw;
		Movement->bOrientRotationToMovement=bSavedOrientRotationToMovement;
		Movement->bUseControllerDesiredRotation=bSavedUseControllerDesiredRotation;
		bHasSavedRotationSettings=false;
	}
}

void AMannequinAICharacter::CalcCamera(float DeltaTime,FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime,OutResult);
	if (!GetWorld()) return;
	for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
		if(auto* PC=Cast<AMultiplayTestPlayerController>(It->Get());PC && PC->IsLocalController() && PC->GetViewedMannequin()==this)
		{
			OutResult.Rotation=PC->ResolveMannequinCameraRotation(this,DeltaTime);
			return; // Visual view only: never write the AI's controller/actor rotation here.
		}
}

void AMannequinAICharacter::FaceRotation(FRotator NewControlRotation,float DeltaTime)
{
	if (auto* PC=Cast<AMultiplayTestPlayerController>(GetController());PC && bManualControlEnabled)
	{
		if (bFrozenBySurvivorVision || (PC->IsLocalController() && !PC->IsManualMannequinCameraReady())) return;
		SetActorRotation(FRotator(0,NewControlRotation.Yaw,0));return;
	}
	Super::FaceRotation(NewControlRotation,DeltaTime);
}

void AMannequinAICharacter::Move(const FInputActionValue& Value)
{
	if (!IsLocallyControlled() || !bManualControlEnabled || bFrozenBySurvivorVision)
	{
		return;
	}
	if (const auto* PC=Cast<AMultiplayTestPlayerController>(GetController());PC && PC->IsMannequinCameraAligning()) return;

	const FVector2D MovementVector = Value.Get<FVector2D>();
	AddMovementInput(GetActorForwardVector(), MovementVector.X);
	AddMovementInput(GetActorRightVector(), MovementVector.Y);
}

void AMannequinAICharacter::Look(const FInputActionValue& Value)
{
	// Multiplayer owns its look binding even when this pawn remains AI-controlled.
	if (Cast<AMultiplayTestPlayerController>(GetController())) return;
	if (!IsLocallyControlled())
	{
		return;
	}

	const FVector2D LookVector = Value.Get<FVector2D>();
	AddControllerYawInput(LookVector.X);
	AddControllerPitchInput(LookVector.Y);
}

void AMannequinAICharacter::RegisterLocalInputMapping()
{
	if (!IsLocallyControlled())
	{
		return;
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!ensureMsgf(IsValid(PlayerController), TEXT("Mannequin %s has no local PlayerController."), *GetName()) ||
		!ensureMsgf(IsValid(IMC_MannequinControl), TEXT("Mannequin %s is missing its input mapping context."), *GetName()))
	{
		return;
	}

	UEnhancedInputLocalPlayerSubsystem* InputSubsystem =
		ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer());
	if (!ensureMsgf(IsValid(InputSubsystem), TEXT("Mannequin %s could not access the Enhanced Input subsystem."), *GetName()))
	{
		return;
	}

	InputSubsystem->AddMappingContext(IMC_MannequinControl, 0);
	// Gamepad (Docs/Gamepad.md 2): direct control walks with the left stick as analog input.
	if (IsValid(IA_MannequinMove))
	{
		if (!IsValid(PadMoveContext))
		{
			PadMoveContext = NewObject<UInputMappingContext>(this);
			FEnhancedActionKeyMapping& PadMove = PadMoveContext->MapKey(IA_MannequinMove, EKeys::Gamepad_Left2D);
			UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(PadMoveContext);
			const auto* Settings = UProjectProject01GameUserSettings::Get();
			DeadZone->LowerThreshold = Settings ? Settings->GetPadDeadZone() : 0.2f;
			PadMove.Modifiers.Add(DeadZone);
			// Move() reads X as forward and Y as right; the stick gives X right and Y up, so swap them.
			UInputModifierSwizzleAxis* Swap = NewObject<UInputModifierSwizzleAxis>(PadMoveContext);
			Swap->Order = EInputAxisSwizzle::YXZ;
			PadMove.Modifiers.Add(Swap);
		}
		InputSubsystem->AddMappingContext(PadMoveContext, 0);
	}
}

void AMannequinAICharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMannequinAICharacter, bFrozenBySurvivorVision);
	DOREPLIFETIME(AMannequinAICharacter, MannequinWalkSpeed);
	DOREPLIFETIME(AMannequinAICharacter, AffixSpeedScale);
	DOREPLIFETIME(AMannequinAICharacter, PlaygroundSpeedScale);
	DOREPLIFETIME(AMannequinAICharacter, bPlaygroundFireSlow);
	DOREPLIFETIME(AMannequinAICharacter, bPlaygroundPairGaze);
	DOREPLIFETIME(AMannequinAICharacter, RogueFootstepScale);
	DOREPLIFETIME(AMannequinAICharacter, AffixCue);
	DOREPLIFETIME(AMannequinAICharacter, AffixBeamRadius);
	DOREPLIFETIME(AMannequinAICharacter, bManualControlEnabled);
	DOREPLIFETIME(AMannequinAICharacter, MultiplayCommand);
	DOREPLIFETIME(AMannequinAICharacter, MultiplayActivity);
	DOREPLIFETIME(AMannequinAICharacter, bCatchDamageEnabled);
	DOREPLIFETIME(AMannequinAICharacter, ControlSlot);
}

bool AMannequinAICharacter::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
	// The mannequin player needs all numbered bodies, even outside the current
	// camera's cull distance. Do not change survivor or single-player relevancy.
	const auto* Viewer = Cast<AMultiplayTestPlayerController>(RealViewer);
	if (ControlSlot >= 0 && Viewer && Viewer->GetWorld() == GetWorld() &&
		Viewer->GetAuthenticatedRole().Equals(TEXT("Mannequin"), ESearchCase::IgnoreCase)) return true;
	return Super::IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation);
}

// 발소리 함수
void AMannequinAICharacter::PlayFootstep(FName FootBoneName)
{
	UWorld* World = GetWorld();
	USkeletalMeshComponent* MannequinMesh = GetMesh();
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	
	if (!IsValid(World) || !IsValid(MannequinMesh) || !IsValid(Movement))
	{
		return;
	}
	
	// 정지하거나 공중에 있을 때 잘못 재생되는 Notify 를 방지한다.
	const float HorizontalSpeed = GetVelocity().Size2D();
	if (HorizontalSpeed < 10.0f || !Movement->IsMovingOnGround())
	{
		return;
	}
	
	// Blend Space 등에서 거의 동시에 들어오는 중복 Notify 를 방지한다.
	const double CurrentTime = World->GetTimeSeconds();
	if (CurrentTime - LastFootstepTimeSeconds < MinimumFootstepInterval)
	{
		return;
	}
	
	if (!MannequinMesh->DoesSocketExist(FootBoneName))
	{
		UE_LOG(LogTemp, Warning, TEXT("Foot bone or socket '%s' was not found on %s."), *FootBoneName.ToString(), *GetName());
		return;
	}
	
	const FVector FootLocation = MannequinMesh->GetSocketLocation(FootBoneName);
	const FVector TraceStart = FootLocation + FVector::UpVector * FootstepTraceUpDistance;
	const FVector TraceEnd = FootLocation - FVector::UpVector * FootstepTraceDownDistance;
	
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MannequinFootstep), true, this);
	QueryParams.bReturnPhysicalMaterial = true;
	
	FHitResult Hit;
	const bool bHit = World->LineTraceSingleByChannel(
		Hit,
		TraceStart,
		TraceEnd,
		ECC_Visibility,
		QueryParams);
	
	if (!bHit)
	{
		return;
	}
	
	LastFootstepTimeSeconds = CurrentTime;
	
	if (IsValid(FootstepSFXComponent))
	{
		// Keep the source just above the floor so the floor itself does not occlude every step.
		FootstepSFXComponent->SetWorldLocation(Hit.ImpactPoint+Hit.ImpactNormal*8.0f);
		FootstepSFXComponent->TriggerFootstep(HorizontalSpeed >= 700.0f);
	}
	else if (IsValid(DefaultFootstepSound))
	{
		if(!IsValid(OccludedFootstepAttenuation)||OcclusionFootstepSource!=FootstepAttenuation)
		{
			FSoundAttenuationSettings Fallback;
			OcclusionFootstepSource=FootstepAttenuation;
			OccludedFootstepAttenuation=ProjectProject01SpatialAudio::MakeOccludedCopy(this,FootstepAttenuation,Fallback);
		}
		// 기존 Blueprint가 별도 음원을 지정한 경우를 위한 안전한 하위 호환 경로입니다.
		UGameplayStatics::PlaySoundAtLocation(
			this,
			DefaultFootstepSound,
			Hit.ImpactPoint+Hit.ImpactNormal*8.0f,
			UFootstepSynthComponent::AffixMuffle()*RogueFootstepScale,
			FMath::FRandRange(0.95f, 1.05f),
			0.0f,
			OccludedFootstepAttenuation);
	}
}

void AMannequinAICharacter::SetTrackingTier(ETwoStageMannequinTier NewTrackingTier)
{
	CurrentTrackingTier = NewTrackingTier;
}

void AMannequinAICharacter::SetRoamingDistributionAssignment(const FMannequinRoamingDistributionAssignment& NewAssignment)
{
	RoamingDistributionAssignment = NewAssignment;
	RoamingDistributionAssignment.bHasAssignment = true;
}

void AMannequinAICharacter::SetRoamingDistributionPaused(bool bPaused, double CurrentTime)
{
	if (!RoamingDistributionAssignment.bHasAssignment)
	{
		return;
	}
	
	if (bPaused)
	{
		if (RoamingDistributionAssignment.PauseStartTime < 0.0 && RoamingDistributionAssignment.IsActive(CurrentTime))
		{
			RoamingDistributionAssignment.PauseStartTime = CurrentTime;
		}
		
		return;
	}
	
	if (RoamingDistributionAssignment.PauseStartTime >= 0.0)
	{
		const double PauseDuration = FMath::Max(0.0, CurrentTime - RoamingDistributionAssignment.PauseStartTime);
		
		RoamingDistributionAssignment.ExpirationTime += PauseDuration;
		RoamingDistributionAssignment.PauseStartTime = -1.0;
	}
}

void AMannequinAICharacter::ClearRoamingDistributionAssignment()
{
	RoamingDistributionAssignment = FMannequinRoamingDistributionAssignment();
}

bool AMannequinAICharacter::CanRequestRoamingDistribution(double CurrentTime) const
{
	const float SafeEvaluationInterval = FMath::Max(0.0f, RoamingDistributionSettings.EvaluationInterval);

	return
		LastRoamingDistributionEvaluationTime < 0.0 ||
		CurrentTime - LastRoamingDistributionEvaluationTime >=
			static_cast<double>(SafeEvaluationInterval);
}

void AMannequinAICharacter::MarkRoamingDistributionEvaluation(double EvaluationTime)
{
	LastRoamingDistributionEvaluationTime = EvaluationTime;
}

void AMannequinAICharacter::SetTertiaryAssignment(const FMannequinTertiaryAssignment& NewAssignment)
{
	if (TertiaryAssignment.AssignmentId != NewAssignment.AssignmentId)
	{
		TertiarySearchState = FMannequinTertiarySearchState();
	}

	TertiaryAssignment = NewAssignment;
	TertiaryAssignment.bHasAssignment = true;
}

void AMannequinAICharacter::ClearTertiaryAssignment()
{
	TertiaryAssignment = FMannequinTertiaryAssignment();
	TertiarySearchState = FMannequinTertiarySearchState();
}

bool AMannequinAICharacter::BeginTertiarySearch(double SearchStartTime)
{
	if (!TertiaryAssignment.bHasAssignment ||
		TertiaryAssignment.AssignmentId == INDEX_NONE ||
		SearchStartTime < 0.0)
	{
		return false;
	}

	if (TertiarySearchState.IsSearchingAssignment(TertiaryAssignment.AssignmentId))
	{
		return true;
	}

	if (TertiarySearchState.HasCompletedAssignment(TertiaryAssignment.AssignmentId))
	{
		return false;
	}

	TertiarySearchState = FMannequinTertiarySearchState();
	TertiarySearchState.AssignmentId = TertiaryAssignment.AssignmentId;
	TertiarySearchState.Result = EMannequinTertiarySearchResult::Searching;
	TertiarySearchState.SearchStartTime = SearchStartTime;

	return true;
}

bool AMannequinAICharacter::CompleteTertiarySearch(
	EMannequinTertiarySearchResult SearchResult,
	double CompletionTime
	)
{
	if (!TertiarySearchState.IsSearchingAssignment(TertiaryAssignment.AssignmentId) ||
		CompletionTime < TertiarySearchState.SearchStartTime ||
		(SearchResult != EMannequinTertiarySearchResult::PlayerFound &&
		 SearchResult != EMannequinTertiarySearchResult::Failed))
	{
		return false;
	}

	TertiarySearchState.Result = SearchResult;
	TertiarySearchState.CompletionTime = CompletionTime;

	if (SearchResult == EMannequinTertiarySearchResult::Failed)
	{
		++TertiarySearchFailureCount;
	}
	else
	{
		TertiarySearchFailureCount = 0;
	}

	return true;
}

void AMannequinAICharacter::CancelTertiarySearch()
{
	TertiarySearchState = FMannequinTertiarySearchState();
}

void AMannequinAICharacter::ResetTertiarySearchFailureCount()
{
	TertiarySearchFailureCount = 0;
}

void AMannequinAICharacter::UpdatePlayerObservation(const FVector& PlayerLocation, const FVector& PlayerVelocity, double ObservationTime)
{
	PlayerObservation.LastSeenLocation = PlayerLocation;
	PlayerObservation.LastSeenVelocity = PlayerVelocity;
	PlayerObservation.PredictedLocation = PlayerLocation;
	PlayerObservation.LastSeenTime = ObservationTime;
	PlayerObservation.Confidence = 1.0f;
	PlayerObservation.bHasObservation = true;
	PlayerObservation.bDirectlyVisible = true;
}

void AMannequinAICharacter::SetPredictedPlayerLocation(const FVector& PredictedLocation)
{
	PlayerObservation.PredictedLocation = PredictedLocation;
}

void AMannequinAICharacter::SetPlayerDirectlyVisible(bool bDirectlyVisible)
{
	PlayerObservation.bDirectlyVisible = bDirectlyVisible;
}

void AMannequinAICharacter::SetObservedByPlayer(bool bObserved)
{
	const UWorld* World = GetWorld();
	const double CurrentTime = IsValid(World) ? World->GetTimeSeconds() : -1.0;
	
	if (bObserved)
	{
		if (!bObservedByPlayer)
		{
			PlayerSightStopStartTime = CurrentTime;
		}
		
		LastPlayerSightStopTime = CurrentTime;
		CurrentStopReason = EMannequinStopReason::PlayerSight;
	}
	else if (CurrentStopReason == EMannequinStopReason::PlayerSight)
	{
		CurrentStopReason = EMannequinStopReason::None;
		PlayerSightStopStartTime = -1.0;
	}
	
	bObservedByPlayer = bObserved;
}

void AMannequinAICharacter::UpdatePlayerObservationConfidence(double CurrentTime, float ObservationLifetime)
{
	if (!PlayerObservation.bHasObservation)
	{
		PlayerObservation.Confidence = 0.0f;
		return;
	}
	
	if (PlayerObservation.bDirectlyVisible)
	{
		PlayerObservation.Confidence = 1.0f;
		return;
	}
	
	if (ObservationLifetime <= 0.0f)
	{
		PlayerObservation.Confidence = 0.0f;
		PlayerObservation.bHasObservation = false;
		return;
	}
	
	const double ElapsedTime = FMath::Max(0.0, CurrentTime - PlayerObservation.LastSeenTime);
	
	PlayerObservation.Confidence = FMath::Clamp(1.0f - static_cast<float>(ElapsedTime) / ObservationLifetime, 0.0f, 1.0f);
	
	if (PlayerObservation.Confidence <= 0.0f)
	{
		PlayerObservation.bHasObservation = false;
	}
}

bool AMannequinAICharacter::HasActivePlayerObservation() const
{
	return PlayerObservation.bHasObservation && PlayerObservation.Confidence > 0.0f;
}

void AMannequinAICharacter::ClearPlayerObservation()
{
	PlayerObservation = FMannequinPlayerObservation();
}

void AMannequinAICharacter::SetPlaygroundPairGaze(const bool bPairGaze)
{
	if (!HasAuthority() || bPlaygroundPairGaze == bPairGaze) return;
	bPlaygroundPairGaze = bPairGaze;
	OnRep_PlaygroundPairGaze();
	ForceNetUpdate();
}

void AMannequinAICharacter::OnRep_PlaygroundPairGaze()
{
	if (IsValid(PairGazeLabel)) PairGazeLabel->SetVisibility(bPlaygroundPairGaze);
}

void AMannequinAICharacter::SetPlaygroundFireSlow(const bool bSlow)
{
	if (!HasAuthority() || bPlaygroundFireSlow == bSlow) return;
	bPlaygroundFireSlow = bSlow;
	ApplyMannequinWalkSpeed();
	ForceNetUpdate();
}

void AMannequinAICharacter::SetPlaygroundSpeedScale(const float Scale)
{
	if (!HasAuthority()) return;
	PlaygroundSpeedScale = FMath::Clamp(Scale, 0.8f, 1.2f);
	ApplyMannequinWalkSpeed();
	ForceNetUpdate();
}

void AMannequinAICharacter::SetAffixSpeedScale(const float Scale)
{
	if (!HasAuthority()) return;
	const float Clamped = FMath::Clamp(Scale, 0.5f, 1.5f);
	if (FMath::IsNearlyEqual(Clamped, AffixSpeedScale, 0.005f)) return;
	AffixSpeedScale = Clamped;
	ApplyMannequinWalkSpeed();
}

void AMannequinAICharacter::SetAffixCue(const FLinearColor& Color, const float Strength)
{
	if (!HasAuthority()) return;
	// Quantised so a slowly growing glow does not replicate every frame.
	const uint8 Alpha = uint8(FMath::RoundToInt(FMath::Clamp(Strength, 0.0f, 1.0f) * 10.0f) * 25);
	const FColor Next = Alpha == 0 ? FColor(0, 0, 0, 0) : FColor(Color.ToFColor(false).R, Color.ToFColor(false).G, Color.ToFColor(false).B, Alpha);
	if (Next == AffixCue) return;
	AffixCue = Next;
	if (GetNetMode() != NM_DedicatedServer) OnRep_AffixCue();
}

void AMannequinAICharacter::OnRep_AffixCue()
{
	// A small glow at the chest: visible only where the body itself is visible.
	if (AffixCue.A == 0)
	{
		if (AffixCueLight) AffixCueLight->SetVisibility(false);
		return;
	}
	if (!AffixCueLight)
	{
		AffixCueLight = NewObject<UPointLightComponent>(this, TEXT("AffixCueLight"));
		AffixCueLight->SetupAttachment(GetRootComponent());
		AffixCueLight->SetRelativeLocation(FVector(0, 0, 40));
		AffixCueLight->SetAttenuationRadius(140.0f);
		AffixCueLight->SetCastShadows(false);
		AffixCueLight->RegisterComponent();
	}
	AffixCueLight->SetLightColor(FLinearColor(AffixCue.R / 255.0f, AffixCue.G / 255.0f, AffixCue.B / 255.0f));
	AffixCueLight->SetIntensity(1500.0f * (AffixCue.A / 250.0f));
	AffixCueLight->SetVisibility(true);
}

void AMannequinAICharacter::SetAffixBeam(const bool bOn, const float Radius)
{
	if (!HasAuthority()) return;
	const float Next = bOn ? FMath::Max(0.0f, Radius) : 0.0f;
	if (FMath::IsNearlyEqual(Next, AffixBeamRadius, 1.0f)) return;
	AffixBeamRadius = Next;
	if (GetNetMode() != NM_DedicatedServer) OnRep_AffixBeam();
}

void AMannequinAICharacter::OnRep_AffixBeam()
{
	if (AffixBeamRadius <= 0.0f)
	{
		if (AffixBeamLight) AffixBeamLight->SetVisibility(false);
		return;
	}
	if (!AffixBeamLight)
	{
		// Shadowed, so the beam stops at walls and shelves the way the body's sight does.
		AffixBeamLight = NewObject<USpotLightComponent>(this, TEXT("AffixBeamLight"));
		AffixBeamLight->SetupAttachment(GetRootComponent());
		AffixBeamLight->SetRelativeLocation(FVector(0, 0, 60));
		AffixBeamLight->SetRelativeRotation(FRotator(-20, 0, 0));
		AffixBeamLight->SetInnerConeAngle(30.0f);
		AffixBeamLight->SetOuterConeAngle(42.0f);
		AffixBeamLight->SetLightColor(FLinearColor(.7f, .85f, 1.0f));
		AffixBeamLight->SetIntensity(2500.0f);
		AffixBeamLight->SetCastShadows(true);
		AffixBeamLight->RegisterComponent();
	}
	AffixBeamLight->SetAttenuationRadius(AffixBeamRadius);
	AffixBeamLight->SetVisibility(true);
}
