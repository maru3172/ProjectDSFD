// Fill out your copyright notice in the Description page of Project Settings.


#include "FireShutterActor.h"
#include "MannequinTrackingCoordinator.h"

#include "ProjectGamepad.h"

#include "Components/StaticMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Components/BoxComponent.h"
#include "MultiplayTestGameMode.h"
#include "PlayerCharacter.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "NavModifierComponent.h"
#include "MannequinAICharacter.h"
#include "NavAreas/NavArea_Null.h"
#include "ProjectShutterNavigation.h"

AFireShutterActor::AFireShutterActor()
{
	// 셔터가 움직이는 동안 Tick 을 사용할 수 있도록 설정
	PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bAllowTickOnDedicatedServer=true;
    bReplicates=true;SetReplicateMovement(false);SetNetUpdateFrequency(5.f); // direct field access is deprecated since UE 5.5
    ItemMesh->SetMobility(EComponentMobility::Movable);
	
	// 실제 이동이 시작되기 전까지는 Tick 을 실행하지 않는다.
	PrimaryActorTick.bStartWithTickEnabled = false;
	
	// 셔터 메시가 플레이어와 다른 물체를 막도록 충돌을 활성화한다.
	ItemMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	ItemMesh->SetCollisionProfileName(TEXT("BlockAll"));
	
	// UI 에 표시할 기본 상호작용 문구
	if (TargetOpenAlpha >= 0.5f)
	{
		// 셔터가 올라가 있으면? -> 내린다는 문구
		InteractionText = NSLOCTEXT("Interaction", "LowerFireShutter", "F 키: 방화 셔터 내리기");
	}
	else
	{
		// 셔터가 내려가 있으면? -> 올린다는 문구
		InteractionText = NSLOCTEXT("Interaction", "RaiseFireShutter", "F 키: 방화 셔터 올리기");
	}
}

void AFireShutterActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    // Layout shutters (Docs/FireShutterLayout.md) are up or down per match, so the baked navmesh must not see them;
    // a broken one cuts paths at runtime with its own modifier instead. Shutters outside the layout keep the old behaviour.
    if(ItemMesh&&LayoutRole!=EProjectShutterLayoutRole::None)ItemMesh->SetCanEverAffectNavigation(false);
}

void AFireShutterActor::NotifyShutterSightChanged()
{
    check(IsInGameThread());

    if (UWorld* World = GetWorld())
    {
        if (auto* Coordinator = World->GetSubsystem<UMannequinTrackingCoordinator>())
        {
            // 콜백 안에서는 박스를 추출하지 않는다.
            // 다음 관측 시점에 셔터의 최종 위치와 충돌 상태를 읽는다.
            Coordinator->MarkShutterSightDirty(*this);
        }
    }
}

void AFireShutterActor::BindShutterSightEvents()
{
    UStaticMeshComponent* Mesh = GetShutterMeshForSight();

    // 같은 컴포넌트에 중복 등록하지 않는다.
    if (IsValid(Mesh) && BoundShutterSightMesh.Get() == Mesh && ShutterSightTransformHandle.IsValid())
    {
        return;
    }

    UnbindShutterSightEvents();

    if (!IsValid(Mesh))
    {
        return;
    }

    BoundShutterSightMesh = Mesh;

    // 월드 변환이 바뀌면 싱글 이동, 복제 이동, 부모 이동을 함께 감지한다.
    ShutterSightTransformHandle = Mesh->TransformUpdated.AddUObject(
        this, &AFireShutterActor::HandleShutterSightTransformChanged
    );

    Mesh->OnComponentCollisionSettingsChangedEvent.AddUniqueDynamic(
        this, &AFireShutterActor::HandleShutterSightCollisionChanged
    );

    Mesh->OnComponentPhysicsStateChanged.AddUniqueDynamic(
        this, &AFireShutterActor::HandleShutterSightPhysicsChanged
    );
}

void AFireShutterActor::UnbindShutterSightEvents()
{
    if (UStaticMeshComponent* Mesh = BoundShutterSightMesh.Get())
    {
        if (ShutterSightTransformHandle.IsValid())
        {
            Mesh->TransformUpdated.Remove(ShutterSightTransformHandle);
        }

        Mesh->OnComponentCollisionSettingsChangedEvent.RemoveDynamic(
            this, &AFireShutterActor::HandleShutterSightCollisionChanged
        );

        Mesh->OnComponentPhysicsStateChanged.RemoveDynamic(
            this, &AFireShutterActor::HandleShutterSightPhysicsChanged
        );
    }

    ShutterSightTransformHandle.Reset();
    BoundShutterSightMesh.Reset();
}

void AFireShutterActor::HandleShutterSightTransformChanged(
    USceneComponent* UpdatedComponent,
    EUpdateTransformFlags UpdateFlags,
    ETeleportType Teleport)
{
    // 부모가 움직여도 셔터 판의 월드 위치가 달라진다.
    NotifyShutterSightChanged();
}

void AFireShutterActor::HandleShutterSightCollisionChanged(
    UPrimitiveComponent* ChangedComponent)
{
    // 판의 위치가 같아도 시선 채널을 막는지 여부가 달라질 수 있다.
    NotifyShutterSightChanged();
}

void AFireShutterActor::HandleShutterSightPhysicsChanged(
    UPrimitiveComponent* ChangedComponent,
    EComponentPhysicsStateChange StateChange)
{
    // 생성과 해제를 모두 받아 다음 관측 시점에 최종 상태로 판단한다.
    NotifyShutterSightChanged();
}

void AFireShutterActor::BeginPlay()
{
	Super::BeginPlay();
    ItemMesh->SetMobility(EComponentMobility::Movable);
    if(HasAuthority()&&GetNetMode()!=NM_Standalone)SetReplicates(true); // Refresh old placed Blueprint defaults too.
	
	// 에디터에서 배치한 셔터 메시의 위치를 닫힌 위치로 사용한다.
	ClosedLocation = ItemMesh->GetRelativeLocation();
	ClosedRotation = ItemMesh->GetRelativeRotation();
	
	// 닫힌 위치에서 OpenHeight 만큼 위쪽을 열린 위치로 사용한다.
	OpenLocation = ClosedLocation + FVector(0, 0, OpenHeight);
	
	CurrentOpenAlpha = 0.0f;
	TargetOpenAlpha = 0.0f;
	
	// 시작할 때는 닫힌 위치를 정확하게 적용한다.
	// ItemMesh 컴포넌트 위치를 ClosedLocation 위치로 변경한다.
	// 위치는 SceneRoot 컴포넌트를 기준으로 계산된다.
	ItemMesh->SetRelativeLocation(ClosedLocation);
	
	// 매 프레임 호출되던 Tick 을 중지
	SetActorTickEnabled(false);
    bMotionReady=true;
    if(GetNetMode()!=NM_Standalone)OnRep_Motion();
    if(LayoutState!=EProjectShutterLayoutState::Default)ShowLayoutState(); // Layout replicated before BeginPlay.
	
	// 초기 위치와 복제된 배치를 적용한 뒤 최종 상태를 등록한다.
	// 이미 캐시가 만들어진 뒤 생성된 셔터도 다음 관측에 포함한다.
	BindShutterSightEvents();
	NotifyShutterSightChanged();
}

void AFireShutterActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 종료 중 발생하는 물리 상태 변경이 셔터를 다시 등록하지 않도록 먼저 해제한다.
	UnbindShutterSightEvents();

	if (UWorld* World = GetWorld())
	{
		if (auto* Coordinator = World->GetSubsystem<UMannequinTrackingCoordinator>())
		{
			// 컴포넌트가 이미 해제됐어도 액터 키로 이전 박스를 지울 수 있다.
			Coordinator->UnregisterShutterSight(*this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AFireShutterActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
    if(GetNetMode()!=NM_Standalone)
    {
        if(!bMotionReady)return;
        const float AlphaSpeed=Motion.Height>UE_SMALL_NUMBER?FMath::Max(0.f,Motion.Speed)/Motion.Height:0.f;
        CurrentOpenAlpha=FMath::Clamp(FMath::FInterpConstantTo(Motion.Start,Motion.Target,float(FMath::Max(0.,ServerNow()-Motion.StartedAt)),AlphaSpeed),0.f,1.f);
        ItemMesh->SetRelativeLocation(ClosedLocation+FVector(0,0,FMath::Max(0.f,Motion.Height)*CurrentOpenAlpha));
        if(FMath::IsNearlyEqual(CurrentOpenAlpha,Motion.Target,ArrivalTolerance)||AlphaSpeed<=UE_SMALL_NUMBER)SetActorTickEnabled(false);
        return;
    }
	
	const float TotalDistance = FVector::Distance(ClosedLocation, OpenLocation);
	
	// 이동 거리가 없거나 속도가 0 이면 움직일 수 없으므로 Tick 을 중지한다.
	if (TotalDistance <= KINDA_SMALL_NUMBER || MoveSpeed <= KINDA_SMALL_NUMBER)
	{
		SetActorTickEnabled(false);
		return;
	}
	
	// cm/s 단위의 MoveSpeed 를 0 ~ 1 범위에서 사용할 Alpha 속도로 변환한다.
	const float AlphaSpeed = MoveSpeed / TotalDistance;
	
	// 현재 Alpha 를 목표 Alpha 방향으로 일정한 속도로 이동시킨다.
	// 목표가 바뀌면 현재 위치에서 즉시 반대 방향으로 진행한다.
	CurrentOpenAlpha = FMath::FInterpConstantTo(
		CurrentOpenAlpha,
		TargetOpenAlpha,
		DeltaTime,
		AlphaSpeed
		);
	
	// Clamp: 값을 범위 안으로 제한한다.
	// 계산 오차가 발생해도 이동 범위를 벗어나지 않게 제한한다.
	CurrentOpenAlpha = FMath::Clamp(CurrentOpenAlpha, 0.0f, 1.0f);
	
	// Lerp: 두 값 사이의 중간값이나 위치를 계산한다.
	// Alpha 가 0 이면 ClosedLocation
	// Alpha 가 1 이면 OpenLocation
	const FVector NewLocation = FMath::Lerp(ClosedLocation, OpenLocation, CurrentOpenAlpha);
	
	ItemMesh->SetRelativeLocation(NewLocation);
	
	// 목표에 도착했다면 위치를 정확하게 보정하고 Tick 을 중지한다.
	if (FMath::IsNearlyEqual(CurrentOpenAlpha, TargetOpenAlpha, ArrivalTolerance))
	{
		CurrentOpenAlpha = TargetOpenAlpha;
		
		const FVector FinalLocation = FMath::Lerp(ClosedLocation, OpenLocation, CurrentOpenAlpha);
		
		ItemMesh->SetRelativeLocation(FinalLocation);
		
		SetActorTickEnabled(false);
	}
}

void AFireShutterActor::HandleInteraction(APawn* Interator)
{
    if(GetNetMode()!=NM_Standalone)
    {
        if(!HasAuthority()||!CanInteract_Implementation(Interator))return;
        if(IsActorTickEnabled())Tick(0);
        Motion.Start=CurrentOpenAlpha;Motion.Target=Motion.Target>=.5f?0.f:1.f;Motion.Speed=FMath::Max(0.f,MoveSpeed);Motion.Height=FMath::Max(0.f,OpenHeight);Motion.StartedAt=ServerNow();
        ForceNetUpdate();OnRep_Motion();RefreshNavCut();return;
    }
	Super::HandleInteraction(Interator);
	
	// 현재 목표가 열린 상태라면 닫힌 상태로 변경하고, 닫힌 상태라면 열린 상태로 변경한다.
	// 이동 중에 다시 상호작용해도 목표값이 반전되므로 현재 위치부터 즉시 반대 방향으로 이동한다.
	TargetOpenAlpha = TargetOpenAlpha >= 0.5f ? 0.0f : 1.0f;
	RefreshNavCut();
	
	if (TargetOpenAlpha >= 0.5f)
	{
		// 현재 올라가는 중이므로 다음 행동은 내리기
		InteractionText = NSLOCTEXT("Interaction", "LowerFireShutter", "F 키: 방화 셔터 내리기");
	}
	else
	{
		// 현재 내려가는 중이므로 다음 행동은 올리기
		InteractionText = NSLOCTEXT("Interaction", "RaiseFireShutter", "F 키: 방화 셔터 올리기");
	}
	
	// 셔터 이동을 위해 Tick 을 활성화한다.
	SetActorTickEnabled(true);
}
double AFireShutterActor::ServerNow()const{const auto* State=GetWorld()->GetGameState();return State?State->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();}
void AFireShutterActor::OnRep_Motion()
{
    // The prompt follows the replicated target on every machine (server and clients alike).
    InteractionText=Motion.Target>=.5f?NSLOCTEXT("Interaction","LowerFireShutter","F 키: 방화 셔터 내리기"):NSLOCTEXT("Interaction","RaiseFireShutter","F 키: 방화 셔터 올리기");
    if(bMotionReady){SetActorTickEnabled(true);Tick(0);}
    // A shutter coming down or going up shakes the pad of a player close by (Docs/Gamepad.md 7). A layout snap does not move.
    if(bMotionReady&&GetNetMode()!=NM_DedicatedServer&&!FMath::IsNearlyEqual(Motion.Start,Motion.Target))
        if(const APlayerController* PC=GetWorld()->GetFirstPlayerController();PC&&PC->GetPawn()&&FVector::Dist(PC->GetPawn()->GetActorLocation(),GetActorLocation())<1500.f)
            if(auto* Pad=UProjectGamepadSubsystem::Get(this))Pad->Pulse(.45f,.5f,true);
}
void AFireShutterActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)const{Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AFireShutterActor,Motion);DOREPLIFETIME(AFireShutterActor,LayoutState);DOREPLIFETIME(AFireShutterActor,BrokenTilt);}

void AFireShutterActor::ApplyLayout(const EProjectShutterLayoutState NewState,const float OpenAlpha,const float TiltDegrees)
{
    if(!HasAuthority())return;
    LayoutState=NewState;BrokenTilt=TiltDegrees;
    const float Alpha=FMath::Clamp(OpenAlpha,0.f,1.f);const bool bOpen=Alpha>=.5f;
    if(GetNetMode()==NM_Standalone)
    {
        CurrentOpenAlpha=TargetOpenAlpha=Alpha;
        ItemMesh->SetRelativeLocation(FMath::Lerp(ClosedLocation,OpenLocation,Alpha));
        InteractionText=bOpen?NSLOCTEXT("Interaction","LowerFireShutter","F 키: 방화 셔터 내리기"):NSLOCTEXT("Interaction","RaiseFireShutter","F 키: 방화 셔터 올리기");
        SetActorTickEnabled(false);
    }
    else
    {
        // Start == Target: every machine places it there at once (no motion, no pad shake).
        Motion.Start=Motion.Target=Alpha;Motion.Speed=FMath::Max(0.f,MoveSpeed);Motion.Height=FMath::Max(0.f,OpenHeight);Motion.StartedAt=ServerNow();
        ForceNetUpdate();OnRep_Motion();
    }
    ShowLayoutState();
    // Not in play this match (a compartment line that does not stand, an unused slot): the server stops checking it.
    // Going dormant still sends the pending state first, and a connection that joins later gets it once.
    if(GetNetMode()!=NM_Standalone)SetNetDormancy(LayoutState==EProjectShutterLayoutState::Raised?DORM_DormantAll:DORM_Awake);
}
bool AFireShutterActor::IsHeadingDown()const{return (GetNetMode()==NM_Standalone?TargetOpenAlpha:Motion.Target)<.5f;}
bool AFireShutterActor::ToggleByServer()
{
    if(!HasAuthority()||!IsOperableShutter())return false;
    if(GetNetMode()==NM_Standalone)
    {
        TargetOpenAlpha=TargetOpenAlpha>=.5f?0.f:1.f;
        InteractionText=TargetOpenAlpha>=.5f?NSLOCTEXT("Interaction","LowerFireShutter","F 키: 방화 셔터 내리기"):NSLOCTEXT("Interaction","RaiseFireShutter","F 키: 방화 셔터 올리기");
        SetActorTickEnabled(true);RefreshNavCut();return true;
    }
    if(!bMotionReady)return false;
    if(IsActorTickEnabled())Tick(0);
    Motion.Start=CurrentOpenAlpha;Motion.Target=Motion.Target>=.5f?0.f:1.f;Motion.Speed=FMath::Max(0.f,MoveSpeed);Motion.Height=FMath::Max(0.f,OpenHeight);Motion.StartedAt=ServerNow();
    ForceNetUpdate();OnRep_Motion();RefreshNavCut();return true;
}

void AFireShutterActor::OpenByServer()
{
    if(!HasAuthority()||!bMotionReady||!IsHeadingDown()||LayoutState==EProjectShutterLayoutState::Sealed||LayoutState==EProjectShutterLayoutState::Raised||LayoutState==EProjectShutterLayoutState::Hanging)return;
    if(GetNetMode()==NM_Standalone)
    {
        TargetOpenAlpha=1.f;InteractionText=NSLOCTEXT("Interaction","LowerFireShutter","F 키: 방화 셔터 내리기");SetActorTickEnabled(true);RefreshNavCut();return;
    }
    if(IsActorTickEnabled())Tick(0);
    Motion.Start=CurrentOpenAlpha;Motion.Target=1.f;Motion.Speed=FMath::Max(0.f,MoveSpeed);Motion.Height=FMath::Max(0.f,OpenHeight);Motion.StartedAt=ServerNow();
    ForceNetUpdate();OnRep_Motion();RefreshNavCut();
}
void AFireShutterActor::OnRep_LayoutState(){ShowLayoutState();}
void AFireShutterActor::ShowLayoutState()
{
    // Tucked away this match: not drawn, no collision (it sits above the ceiling, out of play). Server and clients alike.
    const bool bAway=LayoutState==EProjectShutterLayoutState::Raised;
    SetActorHiddenInGame(bAway);SetActorEnableCollision(!bAway);
    const bool bSealed=LayoutState==EProjectShutterLayoutState::Sealed||LayoutState==EProjectShutterLayoutState::Hanging; // broken look
    if(BrokenMesh)
    {
        if(!NormalMesh){NormalMesh=ItemMesh->GetStaticMesh();NormalScale=ItemMesh->GetRelativeScale3D();}
        ItemMesh->SetStaticMesh(bSealed?BrokenMesh.Get():NormalMesh.Get());
        // The broken model need not share the normal one's size: scale it to fill the same box.
        FVector Scale=NormalScale;
        if(bSealed&&NormalMesh)
        {
            const FVector A=NormalMesh->GetBoundingBox().GetSize(),B=BrokenMesh->GetBoundingBox().GetSize();
            for(int32 I=0;I<3;++I)if(A[I]>1.f&&B[I]>1.f)Scale[I]*=A[I]/B[I];
        }
        ItemMesh->SetRelativeScale3D(Scale);
    }
    if(bMotionReady)
    {
        // Tilt in the panel's own plane, about its thinnest axis (the placeholder cube is thin along X, the imported
        // shutter models along Y) and about its middle (the models' pivot is at the bottom edge).
        const UStaticMesh* Shown=ItemMesh->GetStaticMesh();
        const FBox Local=Shown?Shown->GetBoundingBox():FBox(FVector(-1),FVector(1));
        const FVector Scale=ItemMesh->GetRelativeScale3D(),Size=Local.GetSize()*Scale.GetAbs(),Middle=Local.GetCenter()*Scale;
        const FRotator Tilted=ClosedRotation+(Size.X<=Size.Y?FRotator(0.f,0.f,BrokenTilt):FRotator(BrokenTilt,0.f,0.f));
        const FVector Fix=ClosedRotation.RotateVector(Middle)-Tilted.RotateVector(Middle),Step=Fix-TiltPivotFix;
        TiltPivotFix=Fix;ClosedLocation+=Step;OpenLocation+=Step;
        ItemMesh->SetRelativeLocation(ItemMesh->GetRelativeLocation()+Step);
        ItemMesh->SetRelativeRotation(Tilted);
    }
	RefreshNavCut(); // 기존 호출은 한 번만 유지한다.

	// 같은 위치에서 메시만 바뀌는 경우에도 충돌 박스를 다시 읽는다.
	// BeginPlay 이전에 복제된 배치는 BeginPlay 마지막에서 등록한다.
	if (bMotionReady)
	{
		BindShutterSightEvents();
		NotifyShutterSightChanged();
	}
}
void AFireShutterActor::RefreshNavCut()
{
    // Pathfinding lives on the server (needs a navmesh that takes runtime modifiers: Dynamic Modifiers Only).
    if(GetNetMode()==NM_Client)return;
    TSubclassOf<UNavArea> Area=nullptr;
    if(LayoutState==EProjectShutterLayoutState::Sealed)Area=UNavArea_Null::StaticClass();
    else if(LayoutState==EProjectShutterLayoutState::Operable&&IsHeadingDown())Area=UNavArea_ProjectShutterDoor::StaticClass();
    if(!Area){if(SealNavModifier){SealNavModifier->DestroyComponent();SealNavModifier=nullptr;}return;}
    if(!SealNavModifier)
    {
        SealNavModifier=NewObject<UNavModifierComponent>(this,TEXT("SealNavModifier"));
        // Layout shutters do not affect navigation through their mesh, so the modifier uses this box (shutter-sized, actor-rotated).
        SealNavModifier->FailsafeExtent=FVector(40.f,150.f*FMath::Abs(GetActorScale3D().Y),220.f);
        SealNavModifier->SetAreaClass(Area);
        SealNavModifier->RegisterComponent();
    }
    else if(SealNavModifier->AreaClass!=Area)SealNavModifier->SetAreaClass(Area);
}
bool AFireShutterActor::IsNetRelevantFor(const AActor* RealViewer,const AActor* ViewTarget,const FVector& SrcLocation)const
{
    if(Super::IsNetRelevantFor(RealViewer,ViewTarget,SrcLocation))return true;
    // The mannequin player's camera can sit far from the body it plays through (12-23 ShutterReplication diagnostics: view point
    // 161-173 m from shutters whose viewed body was 137-150 m away), so those shutters kept their map default look on its screen.
    // Also send shutters within the normal cull distance of the viewed body. Survivor and single-player relevancy is unchanged.
    // 12-24: the viewer is anyone the server lets play through a mannequin body (the mannequin player, or an infected survivor).
    // The first version also required the "Mannequin" login role, which PIE matches do not set, so it never applied there.
    const auto* Viewer=Cast<AMultiplayTestPlayerController>(RealViewer);
    if(!Viewer||Viewer->GetWorld()!=GetWorld())return false;
    const AActor* Body=Viewer->GetViewedMannequin();
    return Body&&FVector::DistSquared(Body->GetActorLocation(),GetActorLocation())<=GetNetCullDistanceSquared();
}
bool AFireShutterActor::CanInteract_Implementation(APawn* Interactor)const
{
    // Broken shutters and unused corridor slots are not operable (Docs/FireShutterLayout.md).
    if(LayoutState==EProjectShutterLayoutState::Sealed||LayoutState==EProjectShutterLayoutState::Raised||LayoutState==EProjectShutterLayoutState::Hanging)return false;
    if(GetNetMode()==NM_Standalone)return Super::CanInteract_Implementation(Interactor);
    const auto* Survivor=Cast<APlayerCharacter>(Interactor);const auto* PC=Survivor?Cast<AMultiplayTestPlayerController>(Survivor->GetController()):nullptr;
    if(!Super::CanInteract_Implementation(Interactor)||!Survivor||Survivor->IsGameOver()||!PC||PC->IsServerControlledBot()||PC->GetSurvivorState()!=EMultiplayTestSurvivorState::Active)return false;
    if(!HasAuthority())return true;
    const auto* Mode=GetWorld()->GetAuthGameMode<AMultiplayTestGameMode>();return Mode&&Mode->IsAuthoritativeMatchInProgress()&&Mode->IsRegisteredActiveSurvivor(Survivor);
}
bool AFireShutterActor::TryInteractFromView(APawn* Interactor,const FVector& Origin,const FVector& Direction,float Range,ECollisionChannel Channel)
{
    if(!HasAuthority()||!CanInteract_Implementation(Interactor)||Origin.ContainsNaN()||Direction.ContainsNaN()||!FMath::IsFinite(Range)||!FMath::IsNearlyEqual(Direction.SizeSquared(),1.,.02)||FVector::DistSquared(Origin,Interactor->GetActorLocation())>FMath::Square(400.f))return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(ShutterClick),false,Interactor);FHitResult Hit;
    if(GetWorld()->LineTraceSingleByChannel(Hit,Interactor->GetPawnViewLocation(),Origin,ECC_Visibility,Query))return false;
    if(!GetWorld()->LineTraceSingleByChannel(Hit,Origin,Origin+Direction*FMath::Clamp(Range,0.f,500.f),Channel,Query)||Hit.GetActor()!=this)return false;
    HandleInteraction(Interactor);return true;
}
