// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerInteractionComponent.h"

#include "DrawDebugHelpers.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "InteractionInterface.h"
#include "InteractionPromptWidget.h"
#include "ProjectCaseHud.h"
#include "ProjectProject01Elevator.h"
#include "FireShutterActor.h"
#include "ProjectMultiplayerRescue.h"

#include "GameFramework/PlayerController.h"
#include "Blueprint/UserWidget.h"

namespace
{
	bool CanUseInteractionTarget(AActor* Target, APawn* Interactor)
	{
		if (!IsValid(Target)) return false;
		// Elevator permissions are always its concrete native contract, on both peers.
		// Do not let a Blueprint interface event replace server role/state checks.
		if (auto* Elevator=Cast<AProjectProject01Elevator>(Target)) return Elevator->CanInteract_Implementation(Interactor);
        if(auto* Shutter=Cast<AFireShutterActor>(Target))return Shutter->CanInteract_Implementation(Interactor);
		return IsValid(Target) && Target->Implements<UInteractionInterface>() &&
			IInteractionInterface::Execute_CanInteract(Target,Interactor);
	}
}

// Sets default values for this component's properties
UPlayerInteractionComponent::UPlayerInteractionComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
	
	// 매 프레임이 아니라 0.1 초마다 검사
	PrimaryComponentTick.TickInterval = 0.1f;
}

void UPlayerInteractionComponent::BeginPlay()
{
	Super::BeginPlay();
	SetIsReplicated(true); // Also refresh old Blueprint component defaults saved before elevator RPC support.

	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!IsValid(OwnerPawn) ||
		!OwnerPawn->IsLocallyControlled())
	{
		return;
	}

	APlayerController* PlayerController =
		Cast<APlayerController>(
			OwnerPawn->GetController());

	if (!IsValid(PlayerController) ||
		!InteractionWidgetClass || bUseExternalPrompt)
	{
		return;
	}

	InteractionWidget =
		CreateWidget<UInteractionPromptWidget>(
			PlayerController,
			InteractionWidgetClass);

	if (IsValid(InteractionWidget))
	{
		InteractionWidget->AddToViewport();
		InteractionWidget->HideInteractionPrompt();
	}
	Viewfinder = CreateWidget<UProjectCaseViewfinder>(PlayerController, UProjectCaseViewfinder::StaticClass());
	if (IsValid(Viewfinder)) Viewfinder->AddToViewport(-5); // Under every panel, hint and menu.
}

void UPlayerInteractionComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsValid(Viewfinder)) Viewfinder->RemoveFromParent();
	Viewfinder = nullptr;
	Super::EndPlay(Reason);
}

void UPlayerInteractionComponent::UseExternalPrompt()
{
	bUseExternalPrompt = true;
	bDrawDebugTrace = false;
	if (InteractionWidget)
	{
		InteractionWidget->RemoveFromParent();
		InteractionWidget = nullptr;
	}
}

void UPlayerInteractionComponent::TryInteract()
{
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!IsValid(OwnerPawn))
	{
		return;
	}
	
	AController* Controller = OwnerPawn->GetController();
	if (!IsValid(Controller))
	{
		return;
	}
	
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation,ViewRotation);
	
	const FVector TraceEnd = ViewLocation + (ViewRotation.Vector() * InteractionDistance);
	
	FCollisionQueryParams QueryParams(
		SCENE_QUERY_STAT(PlayerInteractionTrace),
		false,
		OwnerPawn
		);
	
	QueryParams.AddIgnoredActor(OwnerPawn);
	
	FHitResult HitResult;
	
	const bool bHit = GetWorld()->LineTraceSingleByChannel(
		HitResult,
		ViewLocation,
		TraceEnd,
		TraceChannel,
		QueryParams
		);
	
	// 트레이스에 맞은 액터를 가져온다.
	AActor* HitActor = bHit ? HitResult.GetActor() : nullptr;

	// 유효한 액터이고 인터페이스를 구현했는지 확인합니다.
	const bool bImplementsInteraction = IsValid(HitActor) && HitActor->Implements<UInteractionInterface>();

	// 인터페이스를 구현했고 현재 실제로 상호작용 가능한지 확인합니다.
	const bool bCanInteract = bImplementsInteraction && CanUseInteractionTarget(HitActor, OwnerPawn);
	
#if ENABLE_DRAW_DEBUG
	if (bDrawDebugTrace)
	{
		FColor TraceColor = FColor::Red;

		if (bCanInteract)
		{
			// 상호작용 가능한 대상
			TraceColor = FColor::Green;
		}
		else if (bHit)
		{
			// 충돌은 했지만 상호작용할 수 없는 대상
			TraceColor = FColor::Red;
		}

		DrawDebugLine(
			GetWorld(),
			ViewLocation,
			TraceEnd,
			TraceColor,
			false,
			1.0f,
			0,
			1.5f);

		if (bHit)
		{
			DrawDebugSphere(
				GetWorld(),
				HitResult.ImpactPoint,
				8.0f,
				12,
				TraceColor,
				false,
				1.0f);
		}
	}
#endif
	if (!bCanInteract)
	{
		return;
	}

	// 인터페이스를 통해 대상 액터의 상호작용을 실행한다.
	if (auto* Elevator = Cast<AProjectProject01Elevator>(HitActor))
	{
		if (OwnerPawn->HasAuthority()) Elevator->Interact_Implementation(OwnerPawn);
		else
		{
			UE_LOG(LogTemp, Log, TEXT("[ElevatorInteraction] Sending click: target=%s owner=%s replicated=%d"),
				*GetNameSafe(Elevator), *GetNameSafe(OwnerPawn), GetIsReplicated());
			ServerInteractElevator(Elevator, ViewLocation, ViewRotation.Vector());
		}
		return;
	}
    if(auto* Shutter=Cast<AFireShutterActor>(HitActor);Shutter&&GetWorld()->GetNetMode()!=NM_Standalone)
    {
        if(OwnerPawn->HasAuthority())Shutter->TryInteractFromView(OwnerPawn,ViewLocation,ViewRotation.Vector(),InteractionDistance,TraceChannel);
        else ServerInteractShutter(Shutter,ViewLocation,ViewRotation.Vector());
        return;
    }
	if (auto* Station = Cast<AProjectMultiplayerRescueStation>(HitActor))
	{
		if (OwnerPawn->HasAuthority()) Station->TryInteractFromView(OwnerPawn, ViewLocation, ViewRotation.Vector());
		else ServerInteractRescueStation(Station, ViewLocation, ViewRotation.Vector());
		return;
	}
	IInteractionInterface::Execute_Interact(HitActor, OwnerPawn);
    // Generic/single-player interaction remains unchanged below the native network paths.
}

void UPlayerInteractionComponent::ServerInteractRescueStation_Implementation(AProjectMultiplayerRescueStation* Station,
	FVector_NetQuantize Origin, FVector_NetQuantizeNormal Direction)
{
	auto* Pawn = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	if (!IsValid(Pawn) || !Pawn->HasAuthority() || !World || !IsValid(Station) || Station->GetWorld() != World) return;
	const double Now = World->GetTimeSeconds();
	if (Now - LastRescueRequestSeconds < .15) return;
	LastRescueRequestSeconds = Now;
	Station->TryInteractFromView(Pawn, Origin, Direction);
}
void UPlayerInteractionComponent::ServerInteractShutter_Implementation(AFireShutterActor* Shutter,FVector_NetQuantize Origin,FVector_NetQuantizeNormal Direction)
{
    auto* Pawn=Cast<APawn>(GetOwner());if(!Pawn||!Pawn->HasAuthority()||!IsValid(Shutter)||!GetWorld()||Shutter->GetWorld()!=GetWorld())return;
    const double Now=GetWorld()->GetTimeSeconds();if(Now-LastShutterRequestSeconds<.15)return;LastShutterRequestSeconds=Now;
    Shutter->TryInteractFromView(Pawn,Origin,Direction,InteractionDistance,TraceChannel);
}

void UPlayerInteractionComponent::ServerInteractElevator_Implementation(AProjectProject01Elevator* Elevator, FVector_NetQuantize ViewOrigin, FVector_NetQuantizeNormal ViewDirection)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	UE_LOG(LogTemp, Log, TEXT("[ElevatorInteraction] Server received click: target=%s owner=%s"),
		*GetNameSafe(Elevator), *GetNameSafe(Pawn));
	if (!IsValid(Pawn) || !Pawn->HasAuthority() || !IsValid(World) || !IsValid(Elevator) ||
		!IsValid(Pawn->GetController()) || !Pawn->GetController()->IsPlayerController())
	{
		UE_LOG(LogTemp, Log, TEXT("[ElevatorInteraction] Rejected: InvalidOwnerOrTarget"));
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (Now - LastElevatorRequestSeconds < 0.15) return;
	LastElevatorRequestSeconds = Now;
	Elevator->TryInteractFromView(Pawn, ViewOrigin, ViewDirection, InteractionDistance, TraceChannel);
}

AActor* UPlayerInteractionComponent::FindInteractableActor(const bool bDrawDebug) const
{
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!IsValid(OwnerPawn) || !OwnerPawn->IsLocallyControlled())
	{
		return nullptr;
	}

	AController* Controller = OwnerPawn->GetController();
	UWorld* World = GetWorld();
	if (!IsValid(Controller) || !IsValid(World))
	{
		return nullptr;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	const FVector TraceEnd = ViewLocation + ViewRotation.Vector() * InteractionDistance;

	FCollisionQueryParams QueryParams(
		SCENE_QUERY_STAT(PlayerInteractionFocusTrace),
		false,
		OwnerPawn);
	QueryParams.AddIgnoredActor(OwnerPawn);

	FHitResult HitResult;
	const bool bHit = World->LineTraceSingleByChannel(
		HitResult,
		ViewLocation,
		TraceEnd,
		TraceChannel,
		QueryParams);

	AActor* HitActor = bHit ? HitResult.GetActor() : nullptr;
	const bool bCanInteract = CanUseInteractionTarget(HitActor,OwnerPawn);

#if ENABLE_DRAW_DEBUG
	if (bDrawDebug && bDrawDebugTrace)
	{
		const FColor TraceColor = bCanInteract ? FColor::Green : FColor::Red;
		DrawDebugLine(
			World,
			ViewLocation,
			TraceEnd,
			TraceColor,
			false,
			0.15f,
			0,
			1.5f);

		if (bHit)
		{
			DrawDebugSphere(
				World,
				HitResult.ImpactPoint,
				8.0f,
				12,
				TraceColor,
				false,
				0.15f);
		}
	}
#endif

	return bCanInteract ? HitActor : nullptr;
}

void UPlayerInteractionComponent::UpdateInteractionTarget()
{
	AActor* NewTarget = FindInteractableActor(false);
	//// 같은 오브젝트를 바라볼 때 다른 상호작용 텍스트를 띄우기 위해 주석 처리
	// if (CurrentInteractable == NewTarget)
	// {
	// 	return;
	// }

	CurrentInteractable = NewTarget;
	if (!IsValid(InteractionWidget))
	{
		return;
	}

	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!IsValid(CurrentInteractable) || !IsValid(OwnerPawn))
	{
		InteractionWidget->HideInteractionPrompt();
		return;
	}

	const auto* Elevator=Cast<AProjectProject01Elevator>(CurrentInteractable);
	const FText ItemName = Elevator ? Elevator->GetInteractionText_Implementation(OwnerPawn) :
		IInteractionInterface::Execute_GetInteractionText(CurrentInteractable,OwnerPawn);
	InteractionWidget->ShowInteractionPrompt(ItemName);
}

void UPlayerInteractionComponent::TickComponent(
	const float DeltaTime,
	const ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateInteractionTarget();
}
