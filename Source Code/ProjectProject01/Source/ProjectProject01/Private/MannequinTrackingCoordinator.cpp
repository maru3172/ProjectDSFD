#include "MannequinTrackingCoordinator.h"

#include "FireShutterActor.h"

#include "Engine/World.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"
#include "Chaos/TriangleMeshImplicitObject.h"

#include "Components/SkeletalMeshComponent.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "Misc/CommandLine.h"
#include "Misc/Optional.h"
#include "Misc/Parse.h"
#include "NavMesh/NavMeshPath.h"
#include "NavMesh/RecastNavMesh.h"

#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

#include "HelperRearGuardCharacter.h"
#include "PlayerCharacter.h"

#include "MannequinAICharacter.h"
#include "ProjectMannequinSight.h"
#include "ProjectSearchOrder.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "ProfilingDebugging/CountersTrace.h"

namespace
{
	// 0: 기존 시선 검사만 실행한다.
	// 1: 사전 판정 후 기존 검사도 실행해 오판과 생략 가능 횟수를 비교한다.
	// 2: 1 층 프레임의 동일 충돌면이 남은 후보를 모두 가리면 후속 검사를 생략한다.
	TAutoConsoleVariable<int32> GuardOcclusionMode(
		TEXT("Project.AIGuardOcclusion"),
		2,
		TEXT("Guard occlusion: 0=off, 1=compare, 2=skip.")
		);
	
	// 모드 2 에서는 셔터가 남은 외곽 지점을 모두 가리면 후속 트레이스를 생략한다.
	// 0 으로 설정하면 1 층 최적화를 유지한 채 셔터 생략만 끌 수 있다.
	// 모드 1 에서는 이 값과 관계없이 후속 트레이스를 실행해 가림 예측을 검증한다.
	TAutoConsoleVariable<int32> ShutterOcclusionMode(
		TEXT("Project.AIShutterOcclusion"),
		1,
		TEXT("Shutter occlusion in guard mode 2: 0=off, 1=skip.")
	);
	
	// 한 번의 가림 충돌체 수집에서 유형별 개수와 최초 탈락 사유를 기록한다.
	struct FGuardBlockerCollectionStats
	{
		// 현재 월드에서 순회한 액터 수
		int32 ActorCount = 0;

		// 유효하지 않거나 플레이어 또는 마네킹이어서 제외한 액터 수
		int32 SkippedActorCount = 0;

		// 제외되지 않은 액터에서 가져온 전체 프리미티브 컴포넌트 수
		int32 ComponentCount = 0;

		// 최종 등록 조건을 통과한 컴포넌트 수
		int32 AcceptedCount = 0;

		// 등록 조건을 통과하지 못한 컴포넌트 수
		int32 RejectedCount = 0;

		// 필터 적용 전 컴포넌트 유형별 개수
		TMap<FName, int32> TypeCounts;

		// 컴포넌트가 처음 탈락한 조건별 개수
		TMap<FName, int32> RejectionCounts;

		// 컴포넌트 유형과 최초 탈락 사유를 조합한 건수
		TMap<FString, int32> RejectionsByType;

		// 유형과 탈락 사유별로 처음 확인한 컴포넌트 경로
		TMap<FString, FString> RejectionExamples;

		// 컴포넌트 한 개의 최초 탈락 사유와 대표 사례를 기록한다.
		void RecordRejection(
			const FName ComponentType,
			const FName Reason,
			const UPrimitiveComponent* Component
			)
		{
			++RejectedCount;
			++RejectionCounts.FindOrAdd(Reason);

			const FString Key =
				ComponentType.ToString() + TEXT("/") + Reason.ToString();

			++RejectionsByType.FindOrAdd(Key);

			// 같은 이유로 여러 개가 제외돼도 대표 사례는 한 건만 보관한다.
			if (!RejectionExamples.Contains(Key))
			{
				RejectionExamples.Add(
					Key,
					IsValid(Component) ? Component->GetPathName() : TEXT("Invalid")
					);
			}
		}
	};

	// 공통 충돌 조건을 적용하기 전에 컴포넌트의 종류를 구분한다.
	[[maybe_unused]] FName GetGuardComponentType(const UPrimitiveComponent& Component)
	{
		if (Component.IsA<UBoxComponent>())
		{
			return TEXT("BoxComponent");
		}

		// 인스턴스 메시는 스태틱 메시의 자식이므로 먼저 확인한다.
		if (Component.IsA<UInstancedStaticMeshComponent>())
		{
			return TEXT("InstancedMesh");
		}

		if (Component.GetClass() == UStaticMeshComponent::StaticClass())
		{
			return TEXT("StaticMesh");
		}

		if (Component.IsA<UStaticMeshComponent>())
		{
			return TEXT("StaticMeshSubclass");
		}

		return TEXT("Other");
	}


	// 고정 충돌 컴포넌트의 공통 조건을 순서대로 검사하고 최초 탈락 사유를 반환한다.
	bool IsGuardBlockerEligible(
		const UPrimitiveComponent& Component,
		FName& OutReason
		)
	{
		OutReason = NAME_None;

		if (!Component.IsRegistered())
		{
			OutReason = TEXT("NotRegistered");
			return false;
		}

		if (Component.Mobility != EComponentMobility::Static)
		{
			OutReason = TEXT("NotStatic");
			return false;
		}

		if (!Component.IsQueryCollisionEnabled())
		{
			OutReason = TEXT("QueryDisabled");
			return false;
		}

		// 다른 물체에 용접된 충돌체는 독립된 가림 박스로 사용하지 않는다.
		if (Component.IsWelded())
		{
			OutReason = TEXT("Welded");
			return false;
		}

		// 실제 시선 트레이스 채널을 차단하는 컴포넌트만 사용한다.
		if (Component.GetCollisionResponseToChannel(ECC_GameTraceChannel1) != ECR_Block)
		{
			OutReason = TEXT("DoesNotBlockAngel");
			return false;
		}

		return true;
	}
	
	// 게임 스레드에서 1 층 프레임의 실제 충돌 삼각형을 한 번 복사한다.
	bool TryCollectFirstFloorCollision(
		UStaticMeshComponent& Mesh,
		FMannequinFirstFloorCollision& OutCollision
		)
	{
		check(IsInGameThread());
		
		// 인스턴스별 변환이 필요한 메시와 별도 충돌을 가진 자식은 제외한다.
		if (Mesh.GetClass() != UStaticMeshComponent::StaticClass())
		{
			return false;
		}
		
		// 고정 상태와 시선 채널 차단 여부는 기존 공통 검사를 재사용한다.
		FName RejectionReason = NAME_None;
		if (!IsGuardBlockerEligible(Mesh, RejectionReason))
		{
			return false;
		}
		
		UStaticMesh* StaticMesh = Mesh.GetStaticMesh();
		UBodySetup* BodySetup = Mesh.GetBodySetup();
		
		// 현재 컴포넌트가 메시 에셋의 충돌 정보를 그대로 사용하는지 확인한다.
		if (!IsValid(StaticMesh) || !IsValid(BodySetup) || BodySetup != StaticMesh->GetBodySetup())
		{
			return false;
		}
		
		// 현재 1층 프레임처럼 단순 질의에도 복합 충돌을 쓰는 경우만 지원한다.
		if (BodySetup->GetCollisionTraceFlag() != CTF_UseComplexAsSimple || BodySetup->TriMeshGeometries.Num() != 1)
		{
			return false;
		}
		
		const FTransform ComponentTransform = Mesh.GetComponentTransform();
		
		// 반전된 메시나 유효하지 않은 변환은 기존 트레이스로 처리한다.
		if (!ComponentTransform.IsValid() || ComponentTransform.GetScale3D().GetMin() <= 0.0)
		{
			return false;
		}
		
		const auto& TriMesh = BodySetup->TriMeshGeometries[0];
		if (!TriMesh)
		{
			return false;
		}

		const int32 TriangleCount = TriMesh->Elements().GetNumTriangles();
		if (TriangleCount <= 0)
		{
			return false;
		}

		// 수집이 끝난 뒤 유효한 결과만 외부에 전달한다.
		FMannequinFirstFloorCollision Collision;
		Collision.Component = &Mesh;
		Collision.ComponentToWorld = ComponentTransform;
		Collision.Faces.Reserve(TriangleCount);

		const Chaos::FRigidTransform3 MeshToWorld(ComponentTransform);

		for (int32 TriangleIndex = 0; TriangleIndex < TriangleCount; ++TriangleIndex)
		{
			// Chaos 내부 삼각형 번호를 트레이스가 반환하는 외부 면 번호로 변환한다.
			const int32 FaceIndex =
				TriMesh->GetExternalFaceIndexFromInternal(TriangleIndex);

			if (FaceIndex < 0)
			{
				continue;
			}

			// 하나의 면 번호가 여러 삼각형을 가리키면 잘못된 면을 사용할 수 있다.
			if (Collision.Faces.Contains(FaceIndex))
			{
				return false;
			}

			Chaos::FTriangle Triangle;
			int32 VertexIndex0 = INDEX_NONE;
			int32 VertexIndex1 = INDEX_NONE;
			int32 VertexIndex2 = INDEX_NONE;

			// 실제 충돌 메시의 꼭짓점에 컴포넌트 변환을 적용한다.
			TriMesh->GetTransformedTriangle(
				TriangleIndex,
				MeshToWorld,
				Triangle,
				VertexIndex0,
				VertexIndex1,
				VertexIndex2
				);

			FMannequinFirstFloorFace Face;
			Face.A = FVector(Triangle[0]);
			Face.B = FVector(Triangle[1]);
			Face.C = FVector(Triangle[2]);

			if (Face.A.ContainsNaN() || Face.B.ContainsNaN() || Face.C.ContainsNaN())
			{
				continue;
			}

			Collision.Faces.Add(FaceIndex, Face);
		}

		if (Collision.Faces.IsEmpty())
		{
			return false;
		}

		OutCollision = MoveTemp(Collision);
		return true;
	}
	
	// 단순 충돌이 박스 하나인 일반 스태틱 메시만 사용한다.
	bool TryReadGuardMeshBox(
		UStaticMeshComponent& Mesh,
		FMannequinGuardBlocker& OutBlocker,
		FName& OutReason
		)
	{
		OutReason = NAME_None;

		// 인스턴스 메시나 별도 충돌 방식을 가진 자식 컴포넌트는 제외한다.
		if (Mesh.GetClass() != UStaticMeshComponent::StaticClass())
		{
			OutReason = TEXT("UnsupportedMeshClass");
			return false;
		}
		
		UStaticMesh* StaticMesh = Mesh.GetStaticMesh();
		if (!IsValid(StaticMesh))
		{
			OutReason = TEXT("MissingMesh");
			return false;
		}
		
		UBodySetup* BodySetup = Mesh.GetBodySetup();
		
		if (!IsValid(BodySetup))
		{
			OutReason = TEXT("MissingBodySetup");
			return false;
		}

		// 메시 에셋과 다른 충돌 정보를 쓰면 기존 검사를 유지한다.
		if (BodySetup != StaticMesh->GetBodySetup())
		{
			OutReason = TEXT("BodySetupMismatch");
			return false;
		}
		
		// 단순 트레이스가 실제 박스 충돌을 사용하는 설정만 허용한다.
		const ECollisionTraceFlag TraceFlag = BodySetup->GetCollisionTraceFlag();
		
		if (TraceFlag == CTF_UseComplexAsSimple)
		{
			OutReason = TEXT("ComplexAsSimple");
			return false;
		}

		if (TraceFlag != CTF_UseSimpleAndComplex && TraceFlag != CTF_UseSimpleAsComplex)
		{
			OutReason = TEXT("UnsupportedTraceFlag");
			return false;
		}

		// 단순 충돌이 없는 경우와 박스 이외의 모양을 사용하는 경우를 구분한다.
		const int32 ElementCount = BodySetup->AggGeom.GetElementCount();
		const int32 BoxCount = BodySetup->AggGeom.BoxElems.Num();

		if (ElementCount == 0)
		{
			OutReason = TEXT("NoSimpleCollision");
			return false;
		}

		if (BoxCount == 0)
		{
			OutReason = BodySetup->AggGeom.ConvexElems.Num() > 0
				? FName(TEXT("ConvexWithoutBox"))
				: FName(TEXT("OtherShapeWithoutBox"));
			return false;
		}

		// 박스가 여러 개인 경우와 다른 형태가 섞인 경우를 구분한다.
		if (ElementCount != 1 || BoxCount != 1)
		{
			OutReason = ElementCount == BoxCount
				? FName(TEXT("MultipleBoxes"))
				: FName(TEXT("MixedCollisionShapes"));
			return false;
		}
		
		const FKBoxElem& Box = BodySetup->AggGeom.BoxElems[0];
		
		if (Box.GetCollisionEnabled() != ECollisionEnabled::QueryOnly && Box.GetCollisionEnabled() != ECollisionEnabled::QueryAndPhysics)
		{
			OutReason = TEXT("BoxQueryDisabled");
			return false;
		}
		
		const FTransform& ComponentTransform = Mesh.GetComponentTransform();
		const FVector Scale = ComponentTransform.GetScale3D();
		
		if (!ComponentTransform.IsValid())
		{
			OutReason = TEXT("InvalidMeshTransform");
			return false;
		}

		// 첫 버전은 균일한 양수 스케일만 허용해 회전된 충돌 박스의 오차를 줄인다.
		if (Scale.X <= 0.0)
		{
			OutReason = TEXT("NonPositiveScaleX");
			return false;
		}

		if (Scale.X != Scale.Y || Scale.X != Scale.Z)
		{
			OutReason = TEXT("NonUniformScale");
			return false;
		}

		// 메시 원점과 충돌 박스 중심이 다른 경우를 반영한다.
		const FTransform BoxTransform = Box.GetTransform() * ComponentTransform;
		
		OutBlocker.BoxToWorld = FTransform(
			BoxTransform.GetRotation(),
			BoxTransform.GetLocation(),
			FVector::OneVector
			);
		
		// FKBoxElem 의 X, Y, Z 는 전체 길이이므로 절반으로 변환한다.
		OutBlocker.HalfExtent = FVector(Box.X, Box.Y, Box.Z) * (0.5 * Scale.X);
		
		OutBlocker.SourceType = 2;
		
		return true;
	}
	
	// 셔터 판의 기존 단순 충돌에서 박스 하나를 읽는다.
	// 움직이는 셔터이므로 호출 시점의 메시 변환을 사용한다.
	bool TryReadShutterGuardBox(
		UStaticMeshComponent& Mesh,
		FMannequinGuardBlocker& OutBox
		)
	{
		check(IsInGameThread());
		
		// 마네킹 시선 검사 채널을 실제로 막을 수 있어야 한다.
		if (!Mesh.IsRegistered() || !Mesh.IsQueryCollisionEnabled() || Mesh.IsWelded() || Mesh.GetCollisionResponseToChannel(ECC_GameTraceChannel1) != ECR_Block)
		{
			return false;
		}

		UStaticMesh* Asset = Mesh.GetStaticMesh();
		UBodySetup* Setup = Mesh.GetBodySetup();
		
		// 현재 셔터가 사용하는 메시와 충돌 데이터가 일치해야 한다.
		if (!IsValid(Asset) || !IsValid(Setup) || Setup != Asset->GetBodySetup())
		{
			return false;
		}

		// 기존 외곽 트레이스가 단순 충돌을 사용하는 경우만 비교한다.
		const ECollisionTraceFlag TraceFlag = Setup->GetCollisionTraceFlag();
		if (TraceFlag != CTF_UseSimpleAndComplex && TraceFlag != CTF_UseSimpleAsComplex)
		{
			return false;
		}
		
		// 볼록 충돌체가 함께 있어도 박스가 하나라면 그 박스를 사용한다.
		// 박스가 여러 개이면 어느 것이 셔터 판인지 확정할 수 없어 제외한다.
		if (Setup->AggGeom.BoxElems.Num() != 1)
		{
			return false;
		}

		const FKBoxElem& Box = Setup->AggGeom.BoxElems[0];

		// 실제 충돌 질의에 참여하는 박스인지 확인한다.
		if (Box.GetCollisionEnabled() != ECollisionEnabled::QueryOnly && Box.GetCollisionEnabled() != ECollisionEnabled::QueryAndPhysics)
		{
			return false;
		}
		
		const FTransform ComponentToWorld = Mesh.GetComponentTransform();
		const FVector Scale = ComponentToWorld.GetScale3D();
		const FTransform BoxToMesh = Box.GetTransform();

		if (!ComponentToWorld.IsValid() || !BoxToMesh.IsValid() || Scale.GetMin() <= 0.0)
		{
			return false;
		}

		// 비균일 스케일과 박스 자체 회전이 겹치면 직육면체로 정확히 표현하기 어려울 수 있다. 이 조합은 기존 검사로 돌린다.
		const bool bUniformScale =
			FMath::IsNearlyEqual(Scale.X, Scale.Y) &&
			FMath::IsNearlyEqual(Scale.X, Scale.Z);

		if (!bUniformScale &&
			!BoxToMesh.GetRotation().Equals(FQuat::Identity, 1.e-6))
		{
			return false;
		}
		
		// 메시 피벗과 충돌 박스 중심이 다를 수 있으므로 메시 위치를 그대로 쓰지 않고 박스 중심까지 변환한다.
		const FVector WorldCenter = ComponentToWorld.TransformPosition(BoxToMesh.GetLocation());

		const FQuat WorldRotation = ComponentToWorld.GetRotation() * BoxToMesh.GetRotation();
		
		// FKBoxElem의 X/Y/Z는 전체 길이이므로 절반으로 바꾼다.
		// 크기는 HalfExtent에 반영하고 변환의 스케일은 1로 둔다.
		const FVector HalfExtent = FVector(Box.X, Box.Y, Box.Z) * Scale * 0.5;

		const FTransform BoxToWorld(
			WorldRotation,
			WorldCenter,
			FVector::OneVector
			);

		if (!BoxToWorld.IsValid() || HalfExtent.ContainsNaN() || HalfExtent.GetMin() <= 0.0)
		{
			return false;
		}

		OutBox.BoxToWorld = BoxToWorld;
		OutBox.HalfExtent = HalfExtent;
		OutBox.SourceType = 2; // 스태틱 메시 에셋의 단순 충돌 박스
		return true;
	}
}

void FMannequinObservationFrame::Update(UWorld& World)
{
	// 이전 프레임의 카메라 정보가 남지 않도록 초기화한다.
	*this = FMannequinObservationFrame();
	
	Player = Cast<APlayerCharacter>(UGameplayStatics::GetActorOfClass(&World, APlayerCharacter::StaticClass()));
	HelperRearGuard = Cast<AHelperRearGuardCharacter>(UGameplayStatics::GetActorOfClass(&World, AHelperRearGuardCharacter::StaticClass()));
	
	APlayerCharacter *CurrentPlayer = Player.Get();
	if (!IsValid(CurrentPlayer))
	{
		return;
	}
	
	APlayerController *PlayerController = Cast<APlayerController>(CurrentPlayer->GetController());
	if (!IsValid(PlayerController))
	{
		return;
	}
	
	FRotator CameraRotation = FRotator::ZeroRotator;
	
	PlayerController->GetPlayerViewPoint(CameraLocation, CameraRotation);
	
	if (CameraLocation.ContainsNaN() || CameraRotation.ContainsNaN())
	{
		return;
	}
	
	APlayerCameraManager* CameraManager = PlayerController->PlayerCameraManager;
	
	const float CameraFOVDegrees = IsValid(CameraManager) ? CameraManager->GetFOVAngle() : 90.0f;
	
	const float ExpandedHalfFOVDegrees = FMath::Max(0.0f, CameraFOVDegrees * 0.5f * 1.15f);
	
	HalfViewAngleRadians = FMath::DegreesToRadians(ExpandedHalfFOVDegrees);
	
	ViewConeMinimumDot = FMath::Cos(HalfViewAngleRadians);
	CameraForward = CameraRotation.Vector().GetSafeNormal();
	
	bHasValidCamera = !CameraForward.IsNearlyZero();
}

void UMannequinTrackingCoordinator::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UWorld* World = GetWorld())
	{
		// 프레임 중간에 마네킹이 생기면 프레임 캐시를 버려, 매번 액터를 검색하던 때와 같은 목록을 돌려준다.
		ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateWeakLambda(this, [this](AActor* SpawnedActor)
		{
			if (IsValid(SpawnedActor) && SpawnedActor->IsA<AMannequinAICharacter>())
			{
				FrameMannequinActorsFrame = TNumericLimits<uint64>::Max();
			}
			
			if (IsValid(SpawnedActor) && (SpawnedActor->IsA<APlayerCharacter>() || SpawnedActor->IsA<AHelperRearGuardCharacter>()))
			{
				ObservationFrameNumber = TNumericLimits<uint64>::Max();
			}
		}));
	}
}

void UMannequinTrackingCoordinator::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
	}
	ActorSpawnedHandle.Reset();
	FrameMannequinActors.Reset();
	
	// 현재 관측 프레임이 보관한 읽기 전용 맵 참조를 먼저 해제한다.
	ObservationFrame = FMannequinObservationFrame();
	
	// 월드 종료 시 셔터 박스, 이전 메시 키, 대기 중인 변경을 함께 정리한다.
	ResetShutterGuardCache();
	
	ObservationFrameNumber = TNumericLimits<uint64>::Max();
	RegisteredMannequinKeys.Reset();
	
	Super::Deinitialize();
}

const TArray<AActor*>& UMannequinTrackingCoordinator::GetMannequinActorsThisFrame()
{
	if (FrameMannequinActorsFrame != GFrameCounter)
	{
		FrameMannequinActorsFrame = GFrameCounter;
		FrameMannequinActors.Reset();
		FrameMannequinIndices.Reset();
		bFrameGazesReady = false;
		MannequinGrid.Reset();
		RoamingTargetGridFrame = TNumericLimits<uint64>::Max();
		// UGameplayStatics::GetAllActorsOfClass와 같은 순회(TActorIterator, 파괴 대기 액터 제외)다.
		for (TActorIterator<AMannequinAICharacter> It(GetWorld()); It; ++It)
		{
			const int32 Index = FrameMannequinActors.Add(*It);
			FrameMannequinIndices.Add(FObjectKey(*It), Index);
			MannequinGrid.Add(Index, It->GetActorLocation());
			ProjectMannequinSight::Mark(**It);
		}
	}
	return ToRawPtrTArrayUnsafe(FrameMannequinActors);
}

bool UMannequinTrackingCoordinator::IsGazedThisFrame(AMannequinAICharacter& Mannequin, const TFunctionRef<bool(const AMannequinAICharacter&)> MayBeSeen,
	const TFunctionRef<bool(AMannequinAICharacter&)> IsSeen)
{
	const TArray<AActor*>& Actors = GetMannequinActorsThisFrame();
	if (!bFrameGazesReady)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeFrame);
		bFrameGazesReady = true;
		FrameGazes.Init(false, Actors.Num());
		// 시야각 밖은 값싼 계산으로 먼저 거른다. 선 검사가 필요한 마네킹만 나눈다.
		TArray<int32, TInlineAllocator<128>> Candidates;
		for (int32 Index = 0; Index < Actors.Num(); ++Index)
			if (const auto* Each = Cast<AMannequinAICharacter>(Actors[Index]); IsValid(Each) && MayBeSeen(*Each)) Candidates.Add(Index);
		ProjectMannequinSight::ForEachShared(Candidates.Num(), [&](const int32 Order)
		{
			const int32 Index = Candidates[Order];
			FrameGazes[Index] = IsSeen(*CastChecked<AMannequinAICharacter>(Actors[Index]));
		});
	}
	const int32* const Index = FrameMannequinIndices.Find(FObjectKey(&Mannequin));
	return Index ? FrameGazes[*Index] : IsSeen(Mannequin);
}

void UMannequinTrackingCoordinator::GetMannequinsNear(const FVector& Center, const double Radius, TArray<AMannequinAICharacter*>& OutMannequins)
{
	OutMannequins.Reset();
	const TArray<AActor*>& Actors = GetMannequinActorsThisFrame();
	MannequinGrid.ForEachNear(Center, Radius + GridMoveSlack, [&](const int32 Index)
	{
		if (auto* Mannequin = Cast<AMannequinAICharacter>(Actors[Index]); IsValid(Mannequin)) OutMannequins.Add(Mannequin);
		return true;
	});
}

const FProjectAIGrid& UMannequinTrackingCoordinator::GetRoamingTargetGridThisFrame(const double CurrentTime)
{
	const TArray<AActor*>& Actors = GetMannequinActorsThisFrame();
	if (RoamingTargetGridFrame != GFrameCounter)
	{
		RoamingTargetGridFrame = GFrameCounter;
		RoamingTargetGrid.Reset();
		for (int32 Index = 0; Index < Actors.Num(); ++Index)
		{
			const auto* Mannequin = Cast<AMannequinAICharacter>(Actors[Index]);
			if (IsValid(Mannequin) && Mannequin->HasActiveRoamingDistributionAssignment(CurrentTime))
			{
				RoamingTargetGrid.Add(Index, Mannequin->GetRoamingDistributionAssignment().TargetLocation);
			}
		}
	}
	return RoamingTargetGrid;
}

void UMannequinTrackingCoordinator::CollectGuardBlockers(UWorld& World)
{
	check(IsInGameThread());

	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_GuardBlockerCollection);

	// 수집이 끝난 목록만 병렬 검사에 전달한다.
	auto NewBlockers = MakeShared<FMannequinGuardBlockerMap, ESPMode::ThreadSafe>();

	// 기존 가림 박스 등록 조건과 별개로 1층 프레임을 수집한다.
	auto NewFirstFloorFrameComponents = MakeShared<FMannequinFirstFloorFrameSet, ESPMode::ThreadSafe>();
	
	// 1층 프레임의 복합 충돌면을 게임 스레드에서 한 번만 수집한다.
	auto NewFirstFloorCollision = MakeShared<FMannequinFirstFloorCollision, ESPMode::ThreadSafe>();

	// 레벨에 배치된 액터 이름이 달라도 같은 메시 에셋이면 측정에 포함한다.
	const FString FirstFloorFramePath = TEXT("/Game/MyProject/Map/v2/1f_frame.1f_frame");
	
	// 이번 월드 수집 한 번에 대한 통계만 저장한다.
	FGuardBlockerCollectionStats Stats;

	int32 BoxComponentCount = 0;
	int32 MeshBoxCount = 0;

	for (TActorIterator<AActor> It(&World); It; ++It)
	{
		AActor* Actor = *It;
		++Stats.ActorCount;

		// 플레이어와 마네킹은 기존 수집 대상에서 제외한다.
		if (!IsValid(Actor) ||
			Actor->IsA<AMannequinAICharacter>() ||
			Actor->IsA<APlayerCharacter>())
		{
			++Stats.SkippedActorCount;
			continue;
		}

		TInlineComponentArray<UPrimitiveComponent*> Components;
		Actor->GetComponents(Components);

		for (UPrimitiveComponent* Component : Components)
		{
			++Stats.ComponentCount;

			// 유효하지 않은 컴포넌트는 유형을 조회하기 전에 따로 기록한다.
			if (!IsValid(Component))
			{
				const FName InvalidType = TEXT("InvalidComponent");

				++Stats.TypeCounts.FindOrAdd(InvalidType);

				Stats.RecordRejection(
					InvalidType,
					TEXT("InvalidComponent"),
					nullptr
					);

				continue;
			}

			// 공통 필터를 적용하기 전에 원래 컴포넌트 유형을 기록한다.
			const FName ComponentType = GetGuardComponentType(*Component);
			++Stats.TypeCounts.FindOrAdd(ComponentType);
			
			// Mobility 또는 복합 충돌 설정으로 탈락하는 메시도 측정 대상에 포함한다.
			if (UStaticMeshComponent* FrameMeshComponent = Cast<UStaticMeshComponent>(Component))
			{
				const UStaticMesh* FrameMesh = FrameMeshComponent->GetStaticMesh();

				// 게임 스레드에서 수집할 때만 메시 경로를 확인한다.
				if (IsValid(FrameMesh) && FrameMesh->GetPathName() == FirstFloorFramePath)
				{
					NewFirstFloorFrameComponents->Add(TWeakObjectPtr<UPrimitiveComponent>(Component));
					
					// 첫 버전은 1층 프레임이 한 개 배치된 레벨만 지원한다.
					if (NewFirstFloorFrameComponents->Num() == 1)
					{
						TryCollectFirstFloorCollision(
							*FrameMeshComponent,
							*NewFirstFloorCollision
							);
					}
				}
			}

			// 현재 컴포넌트가 처음 탈락한 조건
			FName RejectionReason = NAME_None;

			if (!IsGuardBlockerEligible(*Component, RejectionReason))
			{
				Stats.RecordRejection(ComponentType, RejectionReason, Component);
				continue;
			}

			FMannequinGuardBlocker Blocker;

			if (UBoxComponent* Box = Cast<UBoxComponent>(Component))
			{
				const FTransform& Transform = Box->GetComponentTransform();

				// 박스의 위치와 회전 정보가 유효한지 확인한다.
				if (!Transform.IsValid())
				{
					Stats.RecordRejection(
						ComponentType,
						TEXT("InvalidBoxTransform"),
						Component
						);

					continue;
				}

				// 박스에 0 또는 음수 스케일이 적용되었는지 확인한다.
				if (Transform.GetScale3D().GetMin() <= 0.0)
				{
					Stats.RecordRejection(
						ComponentType,
						TEXT("NonPositiveBoxScale"),
						Component
						);

					continue;
				}

				Blocker.BoxToWorld = FTransform(
					Transform.GetRotation(),
					Transform.GetLocation(),
					FVector::OneVector
					);

				Blocker.HalfExtent = Box->GetScaledBoxExtent();
				Blocker.SourceType = 1;
			}
			else if (UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Component))
			{
				// 메시의 충돌 정보를 읽지 못한 이유를 기록한다.
				if (!TryReadGuardMeshBox(*Mesh, Blocker, RejectionReason))
				{
					Stats.RecordRejection(ComponentType, RejectionReason, Component);
					continue;
				}
			}
			else
			{
				// 박스와 스태틱 메시 이외의 충돌 컴포넌트
				Stats.RecordRejection(
					ComponentType,
					TEXT("UnsupportedComponent"),
					Component
					);

				continue;
			}

			// 변환 결과 또는 충돌 박스 크기가 유효하지 않은 경우
			if (!Blocker.BoxToWorld.IsValid() || Blocker.HalfExtent.ContainsNaN())
			{
				Stats.RecordRejection(
					ComponentType,
					TEXT("InvalidBlockerData"),
					Component
					);

				continue;
			}

			// 사전 판정에서 각 면을 2cm 줄이면 남는 두께가 없는 박스
			if (Blocker.HalfExtent.GetMin() <= 2.0)
			{
				Stats.RecordRejection(
					ComponentType,
					TEXT("HalfExtentTooSmall"),
					Component
					);

				continue;
			}

			// 모든 조건을 통과한 컴포넌트만 기존 목록에 등록한다.
			NewBlockers->Add(TWeakObjectPtr<UPrimitiveComponent>(Component), Blocker);
			++Stats.AcceptedCount;

			if (Blocker.SourceType == 1)
			{
				++BoxComponentCount;
			}
			else
			{
				++MeshBoxCount;
			}
		}
	}

	// 비교 모드에서 사용할 수집 결과를 먼저 저장한다.
	CachedGuardBlockers = NewBlockers;
	
	// 수집이 끝난 목록을 다음 프레임에서도 재사용한다.
	CachedFirstFloorFrameComponents = NewFirstFloorFrameComponents;
	
	// 대상이 여러 개이거나 충돌면을 읽지 못했다면 기존 검사로 처리한다.
	CachedFirstFloorCollision.Reset();

	if (NewFirstFloorFrameComponents->Num() == 1 &&
		!NewFirstFloorCollision->Faces.IsEmpty())
	{
		CachedFirstFloorCollision = NewFirstFloorCollision;
	}

	// 기존 박스 등록 수와 별개로 실제 사용할 수 있는 삼각형 수를 확인한다.
	UE_LOG(
		LogTemp,
		Display,
		TEXT("[GuardOcclusion][FirstFloor] CachedFaces=%d"),
		CachedFirstFloorCollision.IsValid()
			? CachedFirstFloorCollision->Faces.Num()
			: 0
		);

	// 측정 대상이 실제 테스트 월드에 배치되어 있는지 확인한다.
	UE_LOG(
		LogTemp,
		Display,
		TEXT("[GuardOcclusion][FirstFloor] Components=%d"),
		NewFirstFloorFrameComponents->Num()
		);

	// 전체 조사 건수와 유형별 등록 결과를 출력한다.
	UE_LOG(
		LogTemp,
		Display,
		TEXT("[GuardOcclusion] Actors=%d SkippedActors=%d Components=%d Accepted=%d Rejected=%d"),
		Stats.ActorCount,
		Stats.SkippedActorCount,
		Stats.ComponentCount,
		Stats.AcceptedCount,
		Stats.RejectedCount
		);

	UE_LOG(
		LogTemp,
		Display,
		TEXT("[GuardOcclusion] BoxComponents=%d MeshBoxes=%d Registered=%d"),
		BoxComponentCount,
		MeshBoxCount,
		NewBlockers->Num()
		);

	// 수집 전의 유형별 컴포넌트 개수를 출력한다.
	for (const TPair<FName, int32>& Entry : Stats.TypeCounts)
	{
		UE_LOG(
			LogTemp,
			Display,
			TEXT("[GuardOcclusion][Type] %s=%d"),
			*Entry.Key.ToString(),
			Entry.Value
			);
	}

	// 최초 탈락 사유별 전체 건수를 출력한다.
	for (const TPair<FName, int32>& Entry : Stats.RejectionCounts)
	{
		UE_LOG(
			LogTemp,
			Display,
			TEXT("[GuardOcclusion][Rejected] %s=%d"),
			*Entry.Key.ToString(),
			Entry.Value
			);
	}

	// 컴포넌트 유형별 탈락 사유와 해당하는 첫 사례를 출력한다.
	for (const TPair<FString, int32>& Entry : Stats.RejectionsByType)
	{
		const FString& Example = Stats.RejectionExamples.FindChecked(Entry.Key);

		UE_LOG(
			LogTemp,
			Display,
			TEXT("[GuardOcclusion][Detail] %s=%d Example=%s"),
			*Entry.Key,
			Entry.Value,
			*Example
			);
	}

	// 누락되거나 중복 집계된 컴포넌트가 있는지 확인한다.
	const bool bCountsMatch =
		Stats.ComponentCount == Stats.AcceptedCount + Stats.RejectedCount &&
		Stats.AcceptedCount == BoxComponentCount + MeshBoxCount &&
		Stats.AcceptedCount == NewBlockers->Num();

	UE_LOG(
		LogTemp,
		Display,
		TEXT("[GuardOcclusion][Check] CountsMatch=%s"),
		bCountsMatch ? TEXT("true") : TEXT("false")
		);
}

void UMannequinTrackingCoordinator::MarkShutterSightDirty(
	AFireShutterActor& Shutter)
{
	check(IsInGameThread());

	// 최초 활성화 때 월드 전체를 한 번 읽으므로 비활성 중에는 쌓지 않는다.
	if (!CachedShutterBoxes.IsValid() || Shutter.GetWorld() != GetWorld())
	{
		return;
	}

	// 같은 셔터의 여러 알림을 마지막 상태 한 건으로 합친다.
	PendingShutterUpdates.Add(
		FObjectKey(&Shutter),
		TWeakObjectPtr<AFireShutterActor>(&Shutter)
	);
}

void UMannequinTrackingCoordinator::UnregisterShutterSight(
	AFireShutterActor& Shutter)
{
	check(IsInGameThread());

	if (!CachedShutterBoxes.IsValid())
	{
		return;
	}

	// 액터가 나중에 무효화돼도 FObjectKey로 기존 메시를 찾을 수 있다.
	// 같은 프레임에 남아 있던 이동 알림도 제거 요청으로 덮어쓴다.
	PendingShutterUpdates.Add(
		FObjectKey(&Shutter),
		TWeakObjectPtr<AFireShutterActor>()
	);
}

void UMannequinTrackingCoordinator::ResetShutterGuardCache()
{
	check(IsInGameThread());

	CachedShutterBoxes.Reset();
	ShutterMeshKeys.Reset();
	PendingShutterUpdates.Reset();
	bShutterCacheForComparison = false;
}

void UMannequinTrackingCoordinator::UpdateShutterGuardBox(
	const FObjectKey& ShutterKey,
	AFireShutterActor* Shutter)
{
	check(IsInGameThread());
	check(CachedShutterBoxes.IsValid());

	// 먼저 이전 박스를 지운다.
	// 새 메시의 박스 추출에 실패해도 이전 위치가 남지 않게 한다.
	TWeakObjectPtr<UPrimitiveComponent> PreviousMesh;
	if (ShutterMeshKeys.RemoveAndCopyValue(ShutterKey, PreviousMesh))
	{
		CachedShutterBoxes->Remove(PreviousMesh);
	}

	// 제거되거나 충돌이 꺼진 셔터는 이전 박스만 삭제하고 끝낸다.
	if (!IsValid(Shutter) || Shutter->GetWorld() != GetWorld() || !Shutter->GetActorEnableCollision())
	{
		return;
	}

	// 상호작용용 충돌체와 구분해 실제 셔터 판만 사용한다.
	UStaticMeshComponent* Mesh = Shutter->GetShutterMeshForSight();
	if (!IsValid(Mesh) || !Mesh->IsRegistered())
	{
		return;
	}

	FMannequinGuardBlocker Box;
	if (!TryReadShutterGuardBox(*Mesh, Box))
	{
		// 실제 생략 모드는 판단할 수 없으면 기존 트레이스를 계속한다.
		if (!bShutterCacheForComparison)
		{
			return;
		}

		// 비교 모드에서는 셔터 적중과 박스 추출 실패를 구분한다.
		// HalfExtent 가 0 인 항목은 실제 생략에 사용할 수 없다.
		Box = FMannequinGuardBlocker{};
	}

	const TWeakObjectPtr<UPrimitiveComponent> MeshKey(Mesh);
	CachedShutterBoxes->Add(MeshKey, Box);
	ShutterMeshKeys.Add(ShutterKey, MeshKey);
}

void UMannequinTrackingCoordinator::RefreshShutterGuardBoxes(
	UWorld& World,
	const bool bComparison)
{
	check(IsInGameThread());

	// 기존 측정과 비교할 수 있도록 최상위 타이머 이름을 유지한다.
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_ShutterBoxCollection);

	const bool bNeedFullBuild =
		!CachedShutterBoxes.IsValid() ||
		bShutterCacheForComparison != bComparison;

	if (bNeedFullBuild)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_ShutterBoxFullBuild);

		// 최초 활성화와 비교/생략 모드 전환 때 현재 월드를 다시 읽는다.
		ResetShutterGuardCache();
		bShutterCacheForComparison = bComparison;
		CachedShutterBoxes =
			MakeShared<FMannequinGuardBlockerMap, ESPMode::ThreadSafe>();

		for (TActorIterator<AFireShutterActor> It(&World); It; ++It)
		{
			AFireShutterActor* Shutter = *It;
			if (IsValid(Shutter))
			{
				UpdateShutterGuardBox(FObjectKey(Shutter), Shutter);
			}
		}
		return;
	}

	// 정지한 프레임에는 액터 순회, 박스 추출, 맵 할당이 모두 필요 없다.
	if (PendingShutterUpdates.IsEmpty())
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_ShutterBoxDirtyUpdate);

	// 이전 관측 자료를 누군가 계속 읽고 있으면 복사본에만 쓴다.
	// ThreadSafe 는 참조 카운트를 보호한다. 맵의 동시 쓰기는 따로 막아야 한다.
	if (!CachedShutterBoxes.IsUnique())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_ShutterBoxSnapshotCopy);

		CachedShutterBoxes = MakeShared<FMannequinGuardBlockerMap, ESPMode::ThreadSafe>(*CachedShutterBoxes);
	}

	// 처리 중 추가로 들어오는 알림은 다음 관측 시점에 처리한다.
	auto Updates = MoveTemp(PendingShutterUpdates);
	PendingShutterUpdates.Reset();

	for (const auto& Entry : Updates)
	{
		// 약한 참조가 만료됐거나 제거 요청이면 이전 박스만 지운다.
		UpdateShutterGuardBox(Entry.Key, Entry.Value.Get());
	}
}

const FMannequinObservationFrame& UMannequinTrackingCoordinator::GetObservationFrame()
{
	if (ObservationFrameNumber != GFrameCounter)
	{
		ObservationFrameNumber = GFrameCounter;
		
		UWorld* World = GetWorld();
		
		if (IsValid(World))
		{
			ObservationFrame.Update(*World);
			
			// 게임 스레드에서 실행 모드를 읽고 한 프레임 동안 같은 값을 사용한다.
			ObservationFrame.GuardOcclusionMode = FMath::Clamp(GuardOcclusionMode.GetValueOnGameThread(), 0, 2);
			
			// 콘솔 변수는 게임 스레드에서만 읽는다.
			// 모드 0 과 1 에서는 셔터 예측으로 실제 검사를 중단할 수 없다.
			ObservationFrame.bSkipShutterGuardTraces =
				ObservationFrame.GuardOcclusionMode == 2 &&
				ShutterOcclusionMode.GetValueOnGameThread() == 1;
			
			// Update() 에서 초기화한 관측 프레임에 이번 프레임이 읽을 목록만 연결한다.
			ObservationFrame.ShutterGuardBoxes.Reset();

			bool bCollectShutterBoxes = ObservationFrame.bSkipShutterGuardTraces;

#if COUNTERSTRACE_ENABLED
			// 모드 1 은 셔터 스위치와 관계없이 예측과 실제 결과를 비교한다.
			bCollectShutterBoxes |= ObservationFrame.GuardOcclusionMode == 1;
#endif

			if (bCollectShutterBoxes)
			{
				RefreshShutterGuardBoxes(
					*World,
					ObservationFrame.GuardOcclusionMode == 1
				);

				// 게임 스레드의 갱신이 끝난 맵을 병렬 검사에 읽기 전용으로 공유한다.
				ObservationFrame.ShutterGuardBoxes = CachedShutterBoxes;
			}
			else if (CachedShutterBoxes.IsValid())
			{
				// 비활성 동안에는 변경 알림을 저장하지 않는다.
				// 다시 켜면 그 시점의 실제 배치와 충돌 상태로 한 번 재구성한다.
				ResetShutterGuardCache();
			}
			
			if (ObservationFrame.GuardOcclusionMode > 0)
			{
				// 처음 활성화된 프레임에서만 맵의 고정 충돌체를 검색한다.
				if (!CachedGuardBlockers.IsValid())
				{
					CollectGuardBlockers(*World);
				}
				
				// 작업 스레드에서는 수집된 정보를 읽기만 한다.
				ObservationFrame.GuardBlockers = CachedGuardBlockers;
				
				// 모든 마네킹이 이번 프레임에 같은 1층 프레임 목록을 참조한다.
				ObservationFrame.FirstFloorFrameComponents = CachedFirstFloorFrameComponents;
				
				// 게임 스레드에서 고정 메시의 현재 변환을 확인한 뒤 병렬 검사에 전달한다.
				if (CachedFirstFloorCollision.IsValid())
				{
					const UPrimitiveComponent* FrameComponent = CachedFirstFloorCollision->Component.Get();

					FName FrameRejectionReason = NAME_None;

					if (IsValid(FrameComponent) &&
						IsGuardBlockerEligible(*FrameComponent, FrameRejectionReason) &&
						FrameComponent->GetComponentTransform().Equals(
							CachedFirstFloorCollision->ComponentToWorld,
							0.0
							))
					{
						ObservationFrame.FirstFloorCollision = CachedFirstFloorCollision;
					}
				}
			}
			else
			{
				// 모드를 껐다가 다시 켜면 현재 맵의 충돌 정보를 새로 수집한다.
				CachedGuardBlockers.Reset();
				
				// 비교 모드를 다시 켜면 현재 월드에서 측정 대상을 새로 찾는다.
				CachedFirstFloorFrameComponents.Reset();
				
				// 다음 활성화 시 현재 월드의 충돌면을 다시 수집한다.
				CachedFirstFloorCollision.Reset();
			}
		}
		else
		{
			ObservationFrame = FMannequinObservationFrame();
			
			// 유효한 월드 없이 관측 정보를 요청한 경우 이전 셔터 위치를 폐기한다.
			ResetShutterGuardCache();
		}
	}
	
	return ObservationFrame;
}

void UMannequinTrackingCoordinator::RegisterMannequin(AMannequinAICharacter& Mannequin)
{
	const TWeakObjectPtr<AMannequinAICharacter> MannequinPointer(&Mannequin);

	if (!RegisteredMannequinKeys.Contains(FObjectKey(&Mannequin)))
	{
		RegisteredMannequinKeys.Add(FObjectKey(&Mannequin));
		RegisteredMannequins.Add(MannequinPointer);
		bTertiaryResultPending = true;

		// 새 마네킹이 추가된 프레임에는 중앙 정보와 2 차 단서 그룹을 다시 계산한다.
		LastRefreshTime = -1.0;
		LastSecondaryClueRefreshTime = -1.0;
		LastIndirectCandidateRefreshTime = -1.0;
		LastIndirectCandidateFilterTime = -1.0;
		LastIndirectCandidateEvaluationTime = -1.0;
		LastTertiaryAssignmentRefreshTime = -1.0;
	}
}

void UMannequinTrackingCoordinator::RemoveInvalidMannequins()
{
	const int32 RemovedCount = RegisteredMannequins.RemoveAll(
		[](const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer)
		{
			return !MannequinPointer.IsValid();
		}
		);
	if (RemovedCount > 0)
	{
		// 조회용 키 집합을 남은 목록과 다시 맞춘다.
		RegisteredMannequinKeys.Reset();
		for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
		{
			RegisteredMannequinKeys.Add(FObjectKey(MannequinPointer.Get()));
		}
	}
}

void UMannequinTrackingCoordinator::GetMannequinsByTier(ETwoStageMannequinTier Tier, TArray<AMannequinAICharacter*>& OutMannequins) const
{
	OutMannequins.Reset();

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();

		if (!IsValid(Mannequin))
		{
			continue;
		}

		if (Mannequin->GetTrackingTier() != Tier)
		{
			continue;
		}

		OutMannequins.Add(Mannequin);
	}
}

bool UMannequinTrackingCoordinator::IsEligibleRoamingMannequin(const AMannequinAICharacter& Mannequin, double CurrentTime) const
{
	return
		Mannequin.GetTrackingTier() == ETwoStageMannequinTier::Roaming &&
		!Mannequin.GetPlayerObservation().bDirectlyVisible &&
		!Mannequin.IsObservedByPlayer() &&
		!Mannequin.HasActiveTertiaryAssignment(CurrentTime);
}

bool UMannequinTrackingCoordinator::IsRoamingCrowded(const AMannequinAICharacter& CurrentMannequin,
	double CurrentTime, bool bCountReservedNeighbours)
{
	const FMannequinRoamingDistributionSettings& Settings = CurrentMannequin.GetRoamingDistributionSettings();

	if (!Settings.bEnabled)
	{
		return false;
	}

	if (!IsEligibleRoamingMannequin(CurrentMannequin, CurrentTime) ||
		CurrentMannequin.HasActiveRoamingDistributionAssignment(CurrentTime))
	{
		return false;
	}

	const int32 SafeCrowdThreshold = FMath::Max(2, Settings.CrowdThreshold);

	const double SafeCrowdDetectionRadiusSquared = FMath::Square(static_cast<double>(FMath::Max(0.0f, Settings.CrowdDetectionRadius)));

	const float SafeMaximumHeightDifference = FMath::Max(0.0f, Settings.MaximumHeightDifference);

	const FVector CurrentLocation = CurrentMannequin.GetActorLocation();

	// 12-24 후보 2(-MannequinCrowdCountAssigned, 측정용으로만 켠다). 군집 원인 진단(2026-12-24_군집_원인_진단.md)에서
	// 무리 시간의 다수가 이 판정에 잡히지 않았다. 분산 지시를 받은 마네킹을 세지 않으므로, 한 마리가 지시를 받으면
	// 남은 둘은 2마리로 세어져 흩어지지 않는다. 후보는 지시 중인 이웃도 무리 수에 넣는다(지시를 새로 주는 대상은 그대로).
	static const bool bCountAssignedNeighbours = FParse::Param(FCommandLine::Get(), TEXT("MannequinCrowdCountAssigned"));

	// 현재 마네킹을 포함하여 군집 수를 계산한다.
	int32 NearbyRoamingMannequinCount = 1;

	// 무리 판정 거리 안의 칸만 본다. 거리 · 높이 · 상태는 아래에서 지금 값으로 다시 확인한다.
	TArray<AMannequinAICharacter*> NearMannequins;
	GetMannequinsNear(CurrentLocation, FMath::Max(0.0f, Settings.CrowdDetectionRadius), NearMannequins);

	for (const AMannequinAICharacter* Mannequin : NearMannequins)
	{
		if (Mannequin == &CurrentMannequin || !RegisteredMannequinKeys.Contains(FObjectKey(Mannequin)))
		{
			continue;
		}

		if (!IsEligibleRoamingMannequin(*Mannequin, CurrentTime))
		{
			continue;
		}

		const FMannequinRoamingDistributionAssignment& Assignment = Mannequin->GetRoamingDistributionAssignment();
		const bool bHasReservation = Assignment.IsActive(CurrentTime);
		// 12-24 stack: #150 (-MannequinCrowdCountAssigned) also counts neighbours under a dispersal order.
		if (!bCountReservedNeighbours && !bCountAssignedNeighbours && bHasReservation)
		{
			continue;
		}

		const FVector OtherLocation = Mannequin->GetActorLocation();

		const double HeightDifference = FMath::Abs(CurrentLocation.Z - OtherLocation.Z);

		if (HeightDifference > SafeMaximumHeightDifference)
		{
			continue;
		}

		const double DistanceSquared = FVector::DistSquared2D(CurrentLocation, OtherLocation);

		if (DistanceSquared > SafeCrowdDetectionRadiusSquared)
		{
			continue;
		}

		// Let an unpaused neighbour leave the crowd before assigning another.
		if (bCountReservedNeighbours && bHasReservation && Assignment.PauseStartTime < 0.0)
		{
			return false;
		}
		++NearbyRoamingMannequinCount;

		if (!bCountReservedNeighbours && NearbyRoamingMannequinCount >= SafeCrowdThreshold)
		{
			return true;
		}
	}

	return NearbyRoamingMannequinCount >= SafeCrowdThreshold;
}

bool UMannequinTrackingCoordinator::IsRoamingDistributionCandidateValid(const AMannequinAICharacter& CurrentMannequin, const FVector& CandidateLocation, double CurrentTime)
{
	const FMannequinRoamingDistributionSettings& Settings = CurrentMannequin.GetRoamingDistributionSettings();

	const double SafeMinimumSeparationDistanceSquared = FMath::Square(static_cast<double>(FMath::Max(0.0f, Settings.MinimumSeparationDistance)));

	const float SafeMaximumHeightDifference = FMath::Max(0.0f, Settings.MaximumHeightDifference);

	const FVector CurrentLocation = CurrentMannequin.GetActorLocation();

	const double CandidateHeightDifference = FMath::Abs(CandidateLocation.Z - CurrentLocation.Z);

	// 다른 층의 후보는 사용하지 않는다.
	if (CandidateHeightDifference > SafeMaximumHeightDifference)
	{
		return false;
	}

	// 현재 위치와 지나치게 가까운 후보는 분산 효과가 없으므로 제외한다.
	const double DistanceFromCurrentSquared = FVector::DistSquared2D(CandidateLocation, CurrentLocation);

	if (DistanceFromCurrentSquared < SafeMinimumSeparationDistanceSquared)
	{
		return false;
	}

	const double SeparationRadius = FMath::Max(0.0f, Settings.MinimumSeparationDistance);

	// 다른 마네킹의 현재 위치와 가까우면 제외한다.
	TArray<AMannequinAICharacter*> NearMannequins;
	GetMannequinsNear(CandidateLocation, SeparationRadius, NearMannequins);
	for (const AMannequinAICharacter* OtherMannequin : NearMannequins)
	{
		if (OtherMannequin == &CurrentMannequin || !RegisteredMannequinKeys.Contains(FObjectKey(OtherMannequin)))
		{
			continue;
		}

		const FVector OtherLocation = OtherMannequin->GetActorLocation();

		if (FMath::Abs(CandidateLocation.Z - OtherLocation.Z) <= SafeMaximumHeightDifference &&
			FVector::DistSquared2D(CandidateLocation, OtherLocation) < SafeMinimumSeparationDistanceSquared)
		{
			return false;
		}
	}

	// 다른 마네킹이 이동 중인 예약 목적지와 가까우면 제외한다.
	bool bNearReservedTarget = false;
	const TArray<AActor*>& Actors = GetMannequinActorsThisFrame();
	GetRoamingTargetGridThisFrame(CurrentTime).ForEachNear(CandidateLocation, SeparationRadius,
		[&](const int32 Index)
		{
			const auto* OtherMannequin = Cast<AMannequinAICharacter>(Actors[Index]);
			if (!IsValid(OtherMannequin) || OtherMannequin == &CurrentMannequin ||
				!RegisteredMannequinKeys.Contains(FObjectKey(OtherMannequin)) ||
				!OtherMannequin->HasActiveRoamingDistributionAssignment(CurrentTime))
			{
				return true;
			}

			const FVector& OtherAssignedLocation = OtherMannequin->GetRoamingDistributionAssignment().TargetLocation;
			bNearReservedTarget = FMath::Abs(CandidateLocation.Z - OtherAssignedLocation.Z) <= SafeMaximumHeightDifference &&
				FVector::DistSquared2D(CandidateLocation, OtherAssignedLocation) < SafeMinimumSeparationDistanceSquared;
			return !bNearReservedTarget;
		});

	return !bNearReservedTarget;
}

void UMannequinTrackingCoordinator::ReserveRoamingTarget(AMannequinAICharacter& Mannequin,
	const FMannequinRoamingDistributionAssignment& Assignment, const double CurrentTime)
{
	Mannequin.SetRoamingDistributionAssignment(Assignment);
	// 같은 프레임에 뒤이어 목적지를 고르는 마네킹도 이 예약을 보게 한다.
	GetRoamingTargetGridThisFrame(CurrentTime);
	if (const int32* Index = FrameMannequinIndices.Find(FObjectKey(&Mannequin))) RoamingTargetGrid.Add(*Index, Assignment.TargetLocation);
}

bool UMannequinTrackingCoordinator::TryGetOrAssignRoamingDistributionLocation(AMannequinAICharacter& CurrentMannequin, const FVector& DistributionCenter, FVector& OutLocation)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	
	const double CurrentTime = World->GetTimeSeconds();
	const FMannequinRoamingDistributionSettings& Settings = CurrentMannequin.GetRoamingDistributionSettings();
	
	// 분산 기능을 사용할 수 없는 상태라면 기존 배정을 정리한다.
	if (!Settings.bEnabled || !IsEligibleRoamingMannequin(CurrentMannequin, CurrentTime))
	{
		CurrentMannequin.ClearRoamingDistributionAssignment();
		return false;
	}
	
	const FVector StartLocation = CurrentMannequin.GetNavAgentLocation();
	const FMannequinRoamingDistributionAssignment& ExistingAssignment = CurrentMannequin.GetRoamingDistributionAssignment();
	
	if (ExistingAssignment.bHasAssignment)
	{
		const double ArrivalRadiusSquared = FMath::Square(static_cast<double>(FMath::Max(0.0f, Settings.ArrivalRadius)));
		
		const bool bArrived = FVector::DistSquared(StartLocation, ExistingAssignment.TargetLocation) <= ArrivalRadiusSquared;
		
		if (!ExistingAssignment.IsActive(CurrentTime) || bArrived)
		{
			CurrentMannequin.ClearRoamingDistributionAssignment();
			return false;
		}
		
		OutLocation = ExistingAssignment.TargetLocation;
		return true;
	}
	
	if (!CurrentMannequin.CanRequestRoamingDistribution(CurrentTime))
	{
		return false;
	}
	
	// 검사에 실패하더라도 다음 서비스 틱에서 바로 반복하지 않도록 기록한다.
	CurrentMannequin.MarkRoamingDistributionEvaluation(CurrentTime);
	
	static const bool bAvoidReservedCorridors = FParse::Param(FCommandLine::Get(), TEXT("MannequinRoamingCorridorAvoidance"));
	if (!IsRoamingCrowded(CurrentMannequin, CurrentTime, bAvoidReservedCorridors))
	{
		return false;
	}
	
	const double HalfExtentX = FMath::Max(0.0, Settings.DistributionAreaHalfExtent.X);
	const double HalfExtentY = FMath::Max(0.0, Settings.DistributionAreaHalfExtent.Y);
	
	if (HalfExtentX <= 0.0 || HalfExtentY <= 0.0 || Settings.AssignmentLifetime <= 0.0f)
	{
		return false;
	}
	
	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);
	
	if (!IsValid(NavigationSystem))
	{
		return false;
	}
	
	const ANavigationData* NavigationData = NavigationSystem->GetNavDataForProps(CurrentMannequin.GetNavAgentPropertiesRef(), StartLocation);
	
	if (!IsValid(NavigationData))
	{
		return false;
	}
	
	TSet<NavNodeRef> ReservedCorridor;
	if (bAvoidReservedCorridors)
	{
		for (const TWeakObjectPtr<AMannequinAICharacter>& OtherPointer : RegisteredMannequins)
		{
			const AMannequinAICharacter* Other = OtherPointer.Get();
			if (!IsValid(Other) || Other == &CurrentMannequin || !Other->HasActiveRoamingDistributionAssignment(CurrentTime))
			{
				continue;
			}

			const FNavPathSharedPtr& ReservedPath = Other->GetRoamingDistributionAssignment().ReservedPath;
			const FNavMeshPath* ReservedMeshPath = ReservedPath.IsValid() && ReservedPath->IsValid()
				&& ReservedPath->GetNavigationDataUsed() == NavigationData ? ReservedPath->CastPath<FNavMeshPath>() : nullptr;
			if (ReservedMeshPath)
			{
				// The starting polygon may be shared when a group has already formed.
				for (int32 Index = 1; Index < ReservedMeshPath->PathCorridor.Num(); ++Index)
				{
					ReservedCorridor.Add(ReservedMeshPath->PathCorridor[Index]);
				}
			}
		}
	}

	const int32 SafeCandidateCount = FMath::Max(1, Settings.CandidateCount);

	// 12-24 후보 3(-MannequinCrowdOutward, 측정용으로만 켠다). 후보 2 측정에서 분산 지시를 받은 마네킹이 낀 무리가 줄지 않았다.
	// 같은 무리에서 지시를 받은 마네킹들이 같은 쪽(플레이어 주변 사각형)으로 출발해 가는 길에 다시 모이는 것으로 본다.
	// 후보는 무리 중심에서 자기 쪽 바깥 방향(±60°)에 있는 목적지를 먼저 찾고, 그런 후보가 없으면 기존처럼 고른다.
	// 인자가 없으면 Passes = 1이고 아래 방향 검사는 건너뛰므로 기존 코드와 같다.
	static const bool bOutwardTargets = FParse::Param(FCommandLine::Get(), TEXT("MannequinCrowdOutward"));
	FVector OutwardDirection = FVector::ZeroVector;
	if (bOutwardTargets)
	{
		FVector NeighbourSum = FVector::ZeroVector;
		int32 NeighbourCount = 0;
		const double CrowdRadiusSquared = FMath::Square(static_cast<double>(FMath::Max(0.0f, Settings.CrowdDetectionRadius)));
		for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
		{
			const AMannequinAICharacter* Other = MannequinPointer.Get();
			if (!IsValid(Other) || Other == &CurrentMannequin || !IsEligibleRoamingMannequin(*Other, CurrentTime))
			{
				continue;
			}
			const FVector OtherLocation = Other->GetNavAgentLocation();
			if (FMath::Abs(OtherLocation.Z - StartLocation.Z) > FMath::Max(0.0f, Settings.MaximumHeightDifference) ||
				FVector::DistSquared2D(OtherLocation, StartLocation) > CrowdRadiusSquared)
			{
				continue;
			}
			NeighbourSum += OtherLocation;
			++NeighbourCount;
		}
		if (NeighbourCount > 0)
		{
			OutwardDirection = (StartLocation - NeighbourSum / NeighbourCount).GetSafeNormal2D();
		}
	}
	const int32 Passes = OutwardDirection.IsNearlyZero() ? 1 : 2;
	// 12-24 후보 4(-MannequinCrowdHeadingSpread, 측정용으로만 켠다). 진단 2(2026-12-24_군집_원인_진단.md)에서 같은 무리에서
	// 3초 안에 나간 분산 지시 쌍의 85.8%가 60° 미만 차이로 같은 쪽으로 출발했다. 후보 3(바깥쪽 ±60°)은 목적지 범위가
	// 플레이어 주변 사각형이라 방향을 거의 바꾸지 못했다. 후보 4는 범위는 그대로 두고, 15개 후보 중 같은 무리(10m 안 ·
	// 같은 층)에 3초 안에 나간 지시들과 출발 방향이 가장 다른 후보부터 경로를 확인해 고른다. 최근 지시가 없거나
	// 인자가 없으면 기존처럼 첫 번째 유효 후보를 쓴다.
	static const bool bSpreadHeadings = FParse::Param(FCommandLine::Get(), TEXT("MannequinCrowdHeadingSpread"));
	TArray<FVector> RecentCrowdHeadings;
	if (bSpreadHeadings)
	{
		const double CrowdRadiusSquared = FMath::Square(static_cast<double>(FMath::Max(0.0f, Settings.CrowdDetectionRadius)));
		for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
		{
			const AMannequinAICharacter* Other = MannequinPointer.Get();
			if (!IsValid(Other) || Other == &CurrentMannequin || !Other->HasActiveRoamingDistributionAssignment(CurrentTime))
			{
				continue;
			}
			const FMannequinRoamingDistributionAssignment& OtherAssignment = Other->GetRoamingDistributionAssignment();
			const double OrderedAt = OtherAssignment.ExpirationTime - static_cast<double>(Other->GetRoamingDistributionSettings().AssignmentLifetime);
			const FVector OtherLocation = Other->GetNavAgentLocation();
			if (CurrentTime - OrderedAt > 3.0 ||
				FMath::Abs(OtherLocation.Z - StartLocation.Z) > FMath::Max(0.0f, Settings.MaximumHeightDifference) ||
				FVector::DistSquared2D(OtherLocation, StartLocation) > CrowdRadiusSquared)
			{
				continue;
			}
			const FVector OtherHeading = (OtherAssignment.TargetLocation - OtherLocation).GetSafeNormal2D();
			if (!OtherHeading.IsNearlyZero())
			{
				RecentCrowdHeadings.Add(OtherHeading);
			}
		}
	}
	const bool bScoreHeadings = RecentCrowdHeadings.Num() > 0;
	// (점수, 후보 위치). 점수 = 최근 지시 방향과의 코사인 중 가장 큰 값. 작을수록 방향이 더 다르다.
	TArray<TPair<double, FVector>> HeadingScoredCandidates;
	const FVector NavigationProjectionExtent(100.0f, 100.0f, 200.0f);
	constexpr int32 MaxReachableAlternatives = 3;
	int32 ReachableAlternatives = 0;
	int32 BestOverlap = MAX_int32;
	TOptional<FVector> ChosenLocation;
	FNavPathSharedPtr ChosenPath;

	// 12-24 후보 5(-MannequinFarCrowdLocalScatter, 측정용으로만 켠다).
	// 진단: 같은 무리에서 나간 분산 지시 쌍의 약 83 ~ 86%가 60° 미만 차이로 같은 쪽으로 출발했다. 무리는 대부분 플레이어에게서
	// 30m 넘게 떨어져 있었다(무리 표본의 87 ~ 99%). 후보 3 · 4는 목적지를 플레이어 주변 ±50m 사각형으로 묶어 둔 채
	// 방향만 바꾸려 해서 실패했다(그 거리에서는 사각형이 좁은 각도 안에 들어온다).
	// 후보 5: 플레이어에게서 30m 이상 떨어진 무리의 마네킹은 자기 자리 주변 15 ~ 30m, 무리 중심에서 바깥쪽 ±90° 안으로 흩는다.
	// 간격(7m) · 경로 확인 규칙은 기존과 같다. 그런 목적지를 못 찾거나 플레이어 가까운 무리면 기존처럼 사각형에서 고른다.
	static const bool bFarCrowdLocalScatter = FParse::Param(FCommandLine::Get(), TEXT("MannequinFarCrowdLocalScatter"));
	if (bFarCrowdLocalScatter && FVector::DistSquared2D(StartLocation, DistributionCenter) >= FMath::Square(3000.0))
	{
		FVector NeighbourSum = FVector::ZeroVector;
		int32 NeighbourCount = 0;
		const double CrowdRadiusSquared = FMath::Square(static_cast<double>(FMath::Max(0.0f, Settings.CrowdDetectionRadius)));
		for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
		{
			const AMannequinAICharacter* Other = MannequinPointer.Get();
			if (!IsValid(Other) || Other == &CurrentMannequin || !IsEligibleRoamingMannequin(*Other, CurrentTime))
			{
				continue;
			}
			const FVector OtherLocation = Other->GetNavAgentLocation();
			if (FMath::Abs(OtherLocation.Z - StartLocation.Z) > FMath::Max(0.0f, Settings.MaximumHeightDifference) ||
				FVector::DistSquared2D(OtherLocation, StartLocation) > CrowdRadiusSquared)
			{
				continue;
			}
			NeighbourSum += OtherLocation;
			++NeighbourCount;
		}
		const FVector ScatterOutwardDirection = NeighbourCount > 0 ? (StartLocation - NeighbourSum / NeighbourCount).GetSafeNormal2D() : FVector::ZeroVector;
		if (!ScatterOutwardDirection.IsNearlyZero())
		{
			const double OutwardYaw = FMath::RadiansToDegrees(FMath::Atan2(ScatterOutwardDirection.Y, ScatterOutwardDirection.X));
			for (int32 CandidateIndex = 0; CandidateIndex < SafeCandidateCount; ++CandidateIndex)
			{
				const double Yaw = FMath::DegreesToRadians(OutwardYaw + FMath::FRandRange(-90.0, 90.0));
				const double Distance = FMath::FRandRange(1500.0, 3000.0);
				const FVector RandomLocation = StartLocation + FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0) * Distance;
				FNavLocation NavigationLocation;
				if (!NavigationSystem->ProjectPointToNavigation(RandomLocation, NavigationLocation, NavigationProjectionExtent, NavigationData))
				{
					continue;
				}
				const FVector& CandidateLocation = NavigationLocation.Location;
				if (!IsRoamingDistributionCandidateValid(CurrentMannequin, CandidateLocation, CurrentTime))
				{
					continue;
				}
				FPathFindingQuery PathQuery(&CurrentMannequin, *NavigationData, StartLocation, CandidateLocation);
				PathQuery.SetAllowPartialPaths(false);
				if (!NavigationSystem->TestPathSync(PathQuery))
				{
					continue;
				}
				FMannequinRoamingDistributionAssignment NewAssignment;
				NewAssignment.TargetLocation = CandidateLocation;
				NewAssignment.ExpirationTime = CurrentTime + static_cast<double>(Settings.AssignmentLifetime);
				ReserveRoamingTarget(CurrentMannequin, NewAssignment, CurrentTime);
				OutLocation = CandidateLocation;
				return true;
			}
		}
	}
	

	// 12-23 후보(-MannequinRoamingSpread, 측정용으로만 켠다). 연구 1에서 분산이 시작되는 처음 25초에 A*보다 무리가 많았다.
	// 이 함수의 두 가지가 원인 후보다: 목적지끼리 7m만 띄우는데 무리 판정은 10m 안 3마리라 도착하면 다시 무리가 될 수 있고,
	// 조건을 넘는 첫 후보를 바로 써서 다른 마네킹 바로 옆도 고른다. 후보는 목적지 간격을 무리 판정 거리 이상으로 두고,
	// 조건을 넘는 후보 가운데 다른 마네킹 · 다른 예약 목적지에서 가장 먼 곳을 고른다. 범위(플레이어 주변)와 무리 판정은 그대로다.
	static const bool bSpreadTargets = FParse::Param(FCommandLine::Get(), TEXT("MannequinRoamingSpread"));
	if (bSpreadTargets)
	{
		const double SpreadSeparation = FMath::Max(Settings.MinimumSeparationDistance, Settings.CrowdDetectionRadius);
		const double SafeMaximumHeightDifference = FMath::Max(0.0f, Settings.MaximumHeightDifference);
		// 같은 층의 다른 마네킹 현재 위치와 예약 목적지 가운데 가장 가까운 것까지의 수평 거리.
		const auto Clearance = [this, &CurrentMannequin, SafeMaximumHeightDifference, CurrentTime](const FVector& Candidate)
		{
			double Nearest = TNumericLimits<double>::Max();
			for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
			{
				const AMannequinAICharacter* Other = MannequinPointer.Get();
				if (!IsValid(Other) || Other == &CurrentMannequin) continue;
				const FVector OtherLocation = Other->GetActorLocation();
				if (FMath::Abs(Candidate.Z - OtherLocation.Z) <= SafeMaximumHeightDifference)
					Nearest = FMath::Min(Nearest, FVector::Dist2D(Candidate, OtherLocation));
				if (Other->HasActiveRoamingDistributionAssignment(CurrentTime))
				{
					const FVector& Target = Other->GetRoamingDistributionAssignment().TargetLocation;
					if (FMath::Abs(Candidate.Z - Target.Z) <= SafeMaximumHeightDifference)
						Nearest = FMath::Min(Nearest, FVector::Dist2D(Candidate, Target));
				}
			}
			return Nearest;
		};
		struct FScoredCandidate { FVector Location; double Clearance; };
		TArray<FScoredCandidate, TInlineAllocator<16>> Scored;
		for (int32 CandidateIndex = 0; CandidateIndex < SafeCandidateCount; ++CandidateIndex)
		{
			const FVector RandomLocation(
				DistributionCenter.X + FMath::FRandRange(-HalfExtentX, HalfExtentX),
				DistributionCenter.Y + FMath::FRandRange(-HalfExtentY, HalfExtentY),
				StartLocation.Z);
			FNavLocation NavigationLocation;
			if (!NavigationSystem->ProjectPointToNavigation(RandomLocation, NavigationLocation, NavigationProjectionExtent, NavigationData)) continue;
			const FVector& CandidateLocation = NavigationLocation.Location;
			if (FMath::Abs(CandidateLocation.X - DistributionCenter.X) > HalfExtentX ||
				FMath::Abs(CandidateLocation.Y - DistributionCenter.Y) > HalfExtentY) continue;
			if (!IsRoamingDistributionCandidateValid(CurrentMannequin, CandidateLocation, CurrentTime)) continue;
			const double CandidateClearance = Clearance(CandidateLocation);
			if (CandidateClearance < SpreadSeparation) continue;
			Scored.Add({ CandidateLocation, CandidateClearance });
		}
		Scored.Sort([](const FScoredCandidate& A, const FScoredCandidate& B) { return A.Clearance > B.Clearance; });
		for (const FScoredCandidate& Candidate : Scored)
		{
			FPathFindingQuery PathQuery(&CurrentMannequin, *NavigationData, StartLocation, Candidate.Location);
			PathQuery.SetAllowPartialPaths(false);
			if (!NavigationSystem->TestPathSync(PathQuery)) continue;
			FMannequinRoamingDistributionAssignment NewAssignment;
			NewAssignment.TargetLocation = Candidate.Location;
			NewAssignment.ExpirationTime = CurrentTime + static_cast<double>(Settings.AssignmentLifetime);
			ReserveRoamingTarget(CurrentMannequin, NewAssignment, CurrentTime);
			OutLocation = Candidate.Location;
			return true;
		}
		return false;
	}

	// 12-24 stack: the loop below (#122) picks with break and assigns after it, so stop once pass 0 chose a target (as #153 alone did).
	for (int32 Pass = 0; Pass < Passes && !ChosenLocation.IsSet(); ++Pass)
	for (int32 CandidateIndex = 0; CandidateIndex < SafeCandidateCount; ++CandidateIndex)
	{
		// X, Y 는 플레이어 주변에서 뽑고, Z 는 마네킹이 걷고 있는 높이를 기준으로 한다.
		const FVector RandomLocation(
			DistributionCenter.X + FMath::FRandRange(-HalfExtentX, HalfExtentX),
			DistributionCenter.Y + FMath::FRandRange(-HalfExtentY, HalfExtentY),
			StartLocation.Z
			);
		
		FNavLocation NavigationLocation;
		
		if (!NavigationSystem->ProjectPointToNavigation(RandomLocation, NavigationLocation, NavigationProjectionExtent, NavigationData))
		{
			continue;
		}
		
		const FVector& CandidateLocation = NavigationLocation.Location;
		
		// NavMesh 에 보정하면서 사각형 밖으로 밀려난 후보는 제외한다.
		if (FMath::Abs(CandidateLocation.X - DistributionCenter.X) > HalfExtentX ||
			FMath::Abs(CandidateLocation.Y - DistributionCenter.Y) > HalfExtentY)
		{
			continue;
		}
		
		// 후보 3: 첫 번째 시도에서는 무리 중심에서 바깥쪽 ±60° 안의 후보만 쓴다.
		if (Pass == 0 && Passes == 2 &&
			FVector::DotProduct((CandidateLocation - StartLocation).GetSafeNormal2D(), OutwardDirection) < 0.5)
		{
			continue;
		}

		if (!IsRoamingDistributionCandidateValid(CurrentMannequin, CandidateLocation, CurrentTime))
		{
			continue;
		}
		
		// 후보 4: 최근 같은 무리 지시가 있으면 여기서는 점수만 매기고, 경로 확인과 배정은 반복이 끝난 뒤 점수 순으로 한다.
		if (bScoreHeadings)
		{
			const FVector CandidateHeading = (CandidateLocation - StartLocation).GetSafeNormal2D();
			double ClosestCosine = -1.0;
			for (const FVector& RecentHeading : RecentCrowdHeadings)
			{
				ClosestCosine = FMath::Max(ClosestCosine, FVector::DotProduct(CandidateHeading, RecentHeading));
			}
			HeadingScoredCandidates.Emplace(ClosestCosine, CandidateLocation);
			continue;
		}
		
		FPathFindingQuery PathQuery(&CurrentMannequin, *NavigationData, StartLocation, CandidateLocation);
		
		PathQuery.SetAllowPartialPaths(false);
		if (!bAvoidReservedCorridors)
		{
			if (!NavigationSystem->TestPathSync(PathQuery))
			{
				continue;
			}

			ChosenLocation = CandidateLocation;
			break;
		}

		const FPathFindingResult PathResult = NavigationSystem->FindPathSync(PathQuery);
		if (!PathResult.IsSuccessful() || !PathResult.Path.IsValid() || !PathResult.Path->IsValid() || PathResult.Path->IsPartial())
		{
			continue;
		}

		int32 Overlap = 0;
		if (const FNavMeshPath* MeshPath = PathResult.Path->CastPath<FNavMeshPath>())
		{
			for (int32 Index = 1; Index < MeshPath->PathCorridor.Num(); ++Index)
			{
				Overlap += ReservedCorridor.Contains(MeshPath->PathCorridor[Index]) ? 1 : 0;
			}
		}

		if (Overlap < BestOverlap)
		{
			BestOverlap = Overlap;
			ChosenLocation = CandidateLocation;
			ChosenPath = PathResult.Path;
		}

		++ReachableAlternatives;
		if (BestOverlap == 0 || ReachableAlternatives >= MaxReachableAlternatives)
		{
			break;
		}
	}

	// 12-24 stack: #154 (-MannequinCrowdHeadingSpread) only scored candidates inside the loop; check their paths best first
	// here and hand the choice to the common assignment below (#122). Without the switch this block does nothing.
	if (!ChosenLocation.IsSet() && bScoreHeadings)
	{
		HeadingScoredCandidates.Sort([](const TPair<double, FVector>& A, const TPair<double, FVector>& B) { return A.Key < B.Key; });
		for (const TPair<double, FVector>& Scored : HeadingScoredCandidates)
		{
			FPathFindingQuery PathQuery(&CurrentMannequin, *NavigationData, StartLocation, Scored.Value);
			PathQuery.SetAllowPartialPaths(false);
			if (NavigationSystem->TestPathSync(PathQuery))
			{
				ChosenLocation = Scored.Value;
				break;
			}
		}
	}

	if (!ChosenLocation.IsSet())
	{
		return false;
	}

	FMannequinRoamingDistributionAssignment NewAssignment;
	NewAssignment.TargetLocation = ChosenLocation.GetValue();
	NewAssignment.ExpirationTime = CurrentTime + static_cast<double>(Settings.AssignmentLifetime);
	NewAssignment.ReservedPath = MoveTemp(ChosenPath);
	ReserveRoamingTarget(CurrentMannequin, NewAssignment, CurrentTime);
	OutLocation = NewAssignment.TargetLocation;
	return true;
}

void UMannequinTrackingCoordinator::RefreshTrackingInformation(float InformationLifetime)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();

	// 같은 프레임에 여러 마네킹 서비스가 호출하더라도 한 번만 계산한다.
	if (FMath::IsNearlyEqual(CurrentTime, LastRefreshTime))
	{
		return;
	}

	LastRefreshTime = CurrentTime;
	RemoveInvalidMannequins();

	AMannequinAICharacter* BestMannequin = nullptr;
	const FMannequinPlayerObservation* BestObservation = nullptr;
	double NewestObservationTime = -1.0;
	double ClosestObserverDistanceSquared = TNumericLimits<double>::Max();

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();

		if (!IsValid(Mannequin))
		{
			continue;
		}

		const FMannequinPlayerObservation& Observation = Mannequin->GetPlayerObservation();

		if (!Observation.bHasObservation || !Observation.bDirectlyVisible || Observation.Confidence <= 0.0f)
		{
			continue;
		}

		const double DistanceToPlayerSquared = FVector::DistSquared(
			Mannequin->GetActorLocation(),
			Observation.LastSeenLocation
			);

		const bool bNewerObservation = Observation.LastSeenTime > NewestObservationTime;
		const bool bSameObservationTime = FMath::IsNearlyEqual(Observation.LastSeenTime, NewestObservationTime);
		const bool bCloserObserver = DistanceToPlayerSquared < ClosestObserverDistanceSquared;

		if (!IsValid(BestMannequin) || bNewerObservation || (bSameObservationTime && bCloserObserver))
		{
			BestMannequin = Mannequin;
			BestObservation = &Observation;
			NewestObservationTime = Observation.LastSeenTime;
			ClosestObserverDistanceSquared = DistanceToPlayerSquared;
		}
	}

	if (IsValid(BestMannequin) && BestObservation != nullptr)
	{
		FMannequinSharedTrackingInformation NewInformation;
		NewInformation.InformationType = EMannequinTrackingInformationType::DirectObservation;
		NewInformation.PlayerLocation = BestObservation->LastSeenLocation;
		NewInformation.PlayerVelocity = BestObservation->LastSeenVelocity;
		NewInformation.ObservationTime = BestObservation->LastSeenTime;
		NewInformation.ExpirationTime =
			BestObservation->LastSeenTime +
			static_cast<double>(FMath::Max(0.0f, InformationLifetime));
		NewInformation.Confidence = BestObservation->Confidence;
		NewInformation.SourceMannequin = BestMannequin;
		NewInformation.InformationId = NextInformationId;

		if (NextInformationId == MAX_int32)
		{
			NextInformationId = 1;
		}
		else
		{
			++NextInformationId;
		}

		LatestDirectInformation = NewInformation;
		LastKnownInformation = NewInformation;

		return;
	}

	LatestDirectInformation = FMannequinSharedTrackingInformation();

	if (LastKnownInformation.InformationType == EMannequinTrackingInformationType::None)
	{
		return;
	}

	LastKnownInformation.InformationType = EMannequinTrackingInformationType::LastObservation;

	const float SafeInformationLifetime = FMath::Max(0.0f, InformationLifetime);
	if (SafeInformationLifetime > 0.0f)
	{
		const double RemainingLifetime = FMath::Max(
			0.0,
			LastKnownInformation.ExpirationTime - CurrentTime
			);

		LastKnownInformation.Confidence = FMath::Clamp(
			static_cast<float>(RemainingLifetime) / SafeInformationLifetime,
			0.0f,
			1.0f
			);
	}
	else
	{
		LastKnownInformation.Confidence = 0.0f;
	}

	if (!LastKnownInformation.IsActive(CurrentTime))
	{
		LastKnownInformation = FMannequinSharedTrackingInformation();
	}
}

bool UMannequinTrackingCoordinator::TryGetLatestDirectInformation(FMannequinSharedTrackingInformation& OutInformation) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	if (!LatestDirectInformation.IsActive(World->GetTimeSeconds()))
	{
		return false;
	}

	OutInformation = LatestDirectInformation;

	return true;
}

bool UMannequinTrackingCoordinator::TryGetLastKnownInformation(FMannequinSharedTrackingInformation& OutInformation) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	if (!LastKnownInformation.IsActive(World->GetTimeSeconds()))
	{
		return false;
	}

	OutInformation = LastKnownInformation;

	return true;
}

void UMannequinTrackingCoordinator::RefreshSecondaryClueGroups(
	float ClueLifetime,
	float MaximumGroupTimeDifference,
	float MaximumGroupDistance,
	float MaximumHeightDifference
	)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		SecondaryClueGroups.Reset();
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();

	// 같은 프레임에 여러 마네킹 서비스가 호출하더라도 한 번만 계산한다.
	if (FMath::IsNearlyEqual(CurrentTime, LastSecondaryClueRefreshTime))
	{
		return;
	}

	LastSecondaryClueRefreshTime = CurrentTime;
	RemoveInvalidMannequins();
	SecondaryClueGroups.Reset();
	ClueGroupGrid.Reset();

	const double SafeClueLifetime = static_cast<double>(FMath::Max(0.0f, ClueLifetime));
	const double SafeMaximumGroupTimeDifference =
		static_cast<double>(FMath::Max(0.0f, MaximumGroupTimeDifference));
	const double SafeMaximumGroupDistanceSquared =
		FMath::Square(static_cast<double>(FMath::Max(0.0f, MaximumGroupDistance)));
	const float SafeMaximumHeightDifference = FMath::Max(0.0f, MaximumHeightDifference);

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();

		if (!IsValid(Mannequin))
		{
			continue;
		}

		// 현재 역할이 2 차인 마네킹만 간접 단서 후보가 될 수 있다.
		if (Mannequin->GetTrackingTier() != ETwoStageMannequinTier::Secondary)
		{
			continue;
		}

		// 플레이어 시야 정지가 아닌 다른 정지 원인은 제외한다.
		if (!Mannequin->HasActivePlayerSightStopClue())
		{
			continue;
		}

		// 자신도 플레이어를 직접 보고 있다면 2 차가 아니라 1 차 정보로 사용해야 한다.
		if (Mannequin->GetPlayerObservation().bDirectlyVisible)
		{
			continue;
		}

		const double StopStartTime = Mannequin->GetPlayerSightStopStartTime();
		const double LastStopUpdateTime = Mannequin->GetLastPlayerSightStopTime();

		if (StopStartTime < 0.0 || LastStopUpdateTime < 0.0)
		{
			continue;
		}

		// 마지막 갱신 이후 너무 오래된 정지 단서는 제외한다.
		if (CurrentTime - LastStopUpdateTime > SafeClueLifetime)
		{
			continue;
		}

		const FVector MannequinLocation = Mannequin->GetActorLocation();
		int32 BestGroupIndex = INDEX_NONE;
		double BestGroupDistanceSquared = TNumericLimits<double>::Max();

		// 묶을 수 있는 거리 안에 중심이 있는 무리만 비교한다.
		ClueGroupGrid.ForEachNear(MannequinLocation, FMath::Max(0.0f, MaximumGroupDistance), [&](const int32 GroupIndex)
		{
			const FMannequinSecondaryClueGroup& Group = SecondaryClueGroups[GroupIndex];
			const double DifferenceFromEarliestStop = FMath::Abs(StopStartTime - Group.EarliestStopTime);
			const double DifferenceFromLatestStop = FMath::Abs(StopStartTime - Group.LatestStopTime);

			if (DifferenceFromEarliestStop > SafeMaximumGroupTimeDifference ||
				DifferenceFromLatestStop > SafeMaximumGroupTimeDifference)
			{
				return true;
			}

			const float HeightDifference = FMath::Abs(MannequinLocation.Z - Group.CenterLocation.Z);
			if (HeightDifference > SafeMaximumHeightDifference)
			{
				return true;
			}

			const double GroupDistanceSquared = FVector::DistSquared2D(
				MannequinLocation,
				Group.CenterLocation
				);

			// 거리가 같으면 먼저 만든 무리를 고른다.
			if (GroupDistanceSquared > SafeMaximumGroupDistanceSquared ||
				GroupDistanceSquared > BestGroupDistanceSquared ||
				(GroupDistanceSquared == BestGroupDistanceSquared && GroupIndex > BestGroupIndex))
			{
				return true;
			}

			BestGroupIndex = GroupIndex;
			BestGroupDistanceSquared = GroupDistanceSquared;
			return true;
		});

		if (BestGroupIndex == INDEX_NONE)
		{
			FMannequinSecondaryClueGroup NewGroup;
			NewGroup.ClueMannequins.Add(Mannequin);
			NewGroup.CenterLocation = MannequinLocation;
			NewGroup.EarliestStopTime = StopStartTime;
			NewGroup.LatestStopTime = StopStartTime;

			ClueGroupGrid.Add(SecondaryClueGroups.Add(MoveTemp(NewGroup)), MannequinLocation);
			continue;
		}

		FMannequinSecondaryClueGroup* const BestGroup = &SecondaryClueGroups[BestGroupIndex];
		const FVector PreviousCenter = BestGroup->CenterLocation;
		const int32 ExistingMannequinCount = BestGroup->ClueMannequins.Num();
		BestGroup->CenterLocation =
			(BestGroup->CenterLocation * static_cast<float>(ExistingMannequinCount) + MannequinLocation) /
			static_cast<float>(ExistingMannequinCount + 1);
		BestGroup->EarliestStopTime = FMath::Min(BestGroup->EarliestStopTime, StopStartTime);
		BestGroup->LatestStopTime = FMath::Max(BestGroup->LatestStopTime, StopStartTime);
		BestGroup->ClueMannequins.Add(Mannequin);
		ClueGroupGrid.Move(BestGroupIndex, PreviousCenter, BestGroup->CenterLocation);
	}
}

void UMannequinTrackingCoordinator::RefreshIndirectSearchCandidates(
	float RefreshInterval,
	float CandidateSpacing,
	int32 CandidateDirectionCount,
	float EstimatedMaximumSpeed,
	float MaximumSearchRadius,
	float MaximumPredictionSeconds,
	const FVector& NavigationExtent
	)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		IndirectSearchCandidates.Reset();
		BestIndirectInformation = FMannequinSharedTrackingInformation();
		LastIndirectCandidateRefreshTime = -1.0;
		LastIndirectCandidateFilterTime = -1.0;
		LastIndirectCandidateEvaluationTime = -1.0;
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();

	// 현재 직접 관측 정보가 있다면 예상 후보보다 직접 위치를 우선한다.
	if (LatestDirectInformation.IsActive(CurrentTime))
	{
		IndirectSearchCandidates.Reset();
		BestIndirectInformation = FMannequinSharedTrackingInformation();
		IndirectSearchExpansionLevel = 0;
		IndirectSearchRadiusBonus = 0.0f;
		LastIndirectCandidateRefreshTime = -1.0;
		LastIndirectCandidateFilterTime = -1.0;
		LastIndirectCandidateEvaluationTime = -1.0;
		return;
	}

	if (!LastKnownInformation.IsActive(CurrentTime))
	{
		IndirectSearchCandidates.Reset();
		BestIndirectInformation = FMannequinSharedTrackingInformation();
		IndirectSearchExpansionLevel = 0;
		IndirectSearchRadiusBonus = 0.0f;
		LastIndirectCandidateRefreshTime = -1.0;
		LastIndirectCandidateFilterTime = -1.0;
		LastIndirectCandidateEvaluationTime = -1.0;
		return;
	}

	const double SafeRefreshInterval = static_cast<double>(FMath::Max(0.0f, RefreshInterval));
	if (LastIndirectCandidateRefreshTime >= 0.0 &&
		CurrentTime - LastIndirectCandidateRefreshTime < SafeRefreshInterval)
	{
		return;
	}

	LastIndirectCandidateRefreshTime = CurrentTime;
	LastIndirectCandidateFilterTime = -1.0;
	LastIndirectCandidateEvaluationTime = -1.0;
	TArray<FMannequinSearchCandidate> PreviousCandidates =
		MoveTemp(IndirectSearchCandidates);
	IndirectSearchCandidates.Reset();

	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);
	if (!IsValid(NavigationSystem))
	{
		return;
	}

	const float SafeCandidateSpacing = FMath::Max(1.0f, CandidateSpacing);
	const int32 SafeCandidateDirectionCount = FMath::Max(4, CandidateDirectionCount);
	const float SafeMaximumSearchRadius = FMath::Max(
		0.0f,
		MaximumSearchRadius + IndirectSearchRadiusBonus
		);
	const float SafeEstimatedMaximumSpeed = FMath::Max(0.0f, EstimatedMaximumSpeed);
	const double ElapsedTime = FMath::Max(
		0.0,
		CurrentTime - LastKnownInformation.ObservationTime
		);
	const double PredictionTime = FMath::Min(
		ElapsedTime,
		static_cast<double>(FMath::Max(0.0f, MaximumPredictionSeconds))
		);
	const float MaximumReachableDistance = FMath::Min(
		SafeEstimatedMaximumSpeed * static_cast<float>(ElapsedTime),
		SafeMaximumSearchRadius
		);

	const FVector PredictedLocation =
		LastKnownInformation.PlayerLocation +
		LastKnownInformation.PlayerVelocity * PredictionTime;
	const FVector SafeNavigationExtent(
		FMath::Abs(NavigationExtent.X),
		FMath::Abs(NavigationExtent.Y),
		FMath::Abs(NavigationExtent.Z)
		);
	const double MinimumCandidateSeparationSquared =
		FMath::Square(static_cast<double>(SafeCandidateSpacing * 0.25f));

	// 새 후보와 지난 후보를 칸표에 넣어, 겹치는지 볼 때 가까운 후보만 비교한다.
	const double CandidateOverlapRadius = SafeCandidateSpacing * 0.25f;
	FProjectAIGrid CandidateGrid(SafeCandidateSpacing);
	FProjectAIGrid PreviousCandidateGrid(SafeCandidateSpacing);
	for (int32 Index = 0; Index < PreviousCandidates.Num(); ++Index)
	{
		PreviousCandidateGrid.Add(Index, PreviousCandidates[Index].Location);
	}

	auto AddProjectedCandidate =
		[this,
		 NavigationSystem,
		 &SafeNavigationExtent,
		 &PreviousCandidates,
		 &CandidateGrid,
		 &PreviousCandidateGrid,
		 CandidateOverlapRadius,
		 MinimumCandidateSeparationSquared]
		(const FVector& CandidateLocation, int32 SecondaryGroupIndex)
		{
			FNavLocation NavigationLocation;

			if (!NavigationSystem->ProjectPointToNavigation(
				CandidateLocation,
				NavigationLocation,
				SafeNavigationExtent
				))
			{
				return;
			}

			bool bOverlaps = false;
			CandidateGrid.ForEachNear(NavigationLocation.Location, CandidateOverlapRadius, [&](const int32 Index)
			{
				bOverlaps = FVector::DistSquared2D(
					IndirectSearchCandidates[Index].Location,
					NavigationLocation.Location
					) <= MinimumCandidateSeparationSquared;
				return !bOverlaps;
			});
			if (bOverlaps)
			{
				return;
			}

			FMannequinSearchCandidate NewCandidate;
			NewCandidate.Location = NavigationLocation.Location;
			NewCandidate.SecondaryGroupIndex = SecondaryGroupIndex;
			NewCandidate.ReferenceInformationId = LastKnownInformation.InformationId;
			NewCandidate.Confidence = LastKnownInformation.Confidence;

			int32 PreviousCandidateIndex = INDEX_NONE;
			double PreviousCandidateDistanceSquared = TNumericLimits<double>::Max();

			PreviousCandidateGrid.ForEachNear(NewCandidate.Location, CandidateOverlapRadius, [&](const int32 Index)
			{
				const FMannequinSearchCandidate& Candidate = PreviousCandidates[Index];
				if (Candidate.ReferenceInformationId != NewCandidate.ReferenceInformationId)
				{
					return true;
				}

				const double CandidateDistanceSquared = FVector::DistSquared2D(
					Candidate.Location,
					NewCandidate.Location
					);

				if (CandidateDistanceSquared > MinimumCandidateSeparationSquared ||
					CandidateDistanceSquared > PreviousCandidateDistanceSquared ||
					(CandidateDistanceSquared == PreviousCandidateDistanceSquared && Index > PreviousCandidateIndex))
				{
					return true;
				}

				PreviousCandidateIndex = Index;
				PreviousCandidateDistanceSquared = CandidateDistanceSquared;
				return true;
			});

			if (PreviousCandidateIndex != INDEX_NONE)
			{
				const FMannequinSearchCandidate* const PreviousCandidate = &PreviousCandidates[PreviousCandidateIndex];
				NewCandidate.SearchConfidenceMultiplier =
					PreviousCandidate->SearchConfidenceMultiplier;
				NewCandidate.SearchFailureCount = PreviousCandidate->SearchFailureCount;
				NewCandidate.LastSearchTime = PreviousCandidate->LastSearchTime;
				NewCandidate.bSearchCompleted = PreviousCandidate->bSearchCompleted;
			}

			CandidateGrid.Add(IndirectSearchCandidates.Add(MoveTemp(NewCandidate)), NavigationLocation.Location);
		};

	// 마지막 직접 관측 위치와 속도 예측 위치는 항상 기본 후보로 사용한다.
	AddProjectedCandidate(LastKnownInformation.PlayerLocation, INDEX_NONE);
	AddProjectedCandidate(PredictedLocation, INDEX_NONE);

	TArray<FVector> SearchCenters;
	TArray<int32> SearchCenterGroupIndices;
	SearchCenters.Add(PredictedLocation);
	SearchCenterGroupIndices.Add(INDEX_NONE);

	for (int32 GroupIndex = 0; GroupIndex < SecondaryClueGroups.Num(); ++GroupIndex)
	{
		const FMannequinSecondaryClueGroup& Group = SecondaryClueGroups[GroupIndex];

		if (Group.ClueMannequins.IsEmpty())
		{
			continue;
		}

		AddProjectedCandidate(Group.CenterLocation, GroupIndex);
		SearchCenters.Add(Group.CenterLocation);
		SearchCenterGroupIndices.Add(GroupIndex);
	}

	const int32 RingCount = MaximumReachableDistance > 0.0f
		? FMath::CeilToInt(MaximumReachableDistance / SafeCandidateSpacing)
		: 0;

	for (int32 CenterIndex = 0; CenterIndex < SearchCenters.Num(); ++CenterIndex)
	{
		for (int32 RingIndex = 1; RingIndex <= RingCount; ++RingIndex)
		{
			const float RingRadius = FMath::Min(
				SafeCandidateSpacing * static_cast<float>(RingIndex),
				MaximumReachableDistance
				);

			for (int32 DirectionIndex = 0; DirectionIndex < SafeCandidateDirectionCount; ++DirectionIndex)
			{
				const float AngleDegrees =
					360.0f * static_cast<float>(DirectionIndex) /
					static_cast<float>(SafeCandidateDirectionCount);
				const FVector Direction = FRotator(0.0f, AngleDegrees, 0.0f).Vector();
				const FVector CandidateLocation =
					SearchCenters[CenterIndex] + Direction * RingRadius;

				AddProjectedCandidate(
					CandidateLocation,
					SearchCenterGroupIndices[CenterIndex]
					);
			}
		}
	}
}

bool UMannequinTrackingCoordinator::IsSearchPlaceWithinReach(const FVector& Place, const double MaximumReachableDistance)
{
	const FSearchPathLength* Known = SearchPathLengths.Find(Place);
	if (Known == nullptr)
	{
		FSearchPathLength NewLength;
		NewLength.bReachable = UNavigationSystemV1::GetPathLength(
			GetWorld(), SearchPathStart, Place, NewLength.Length) == ENavigationQueryResult::Success;
		Known = &SearchPathLengths.Add(Place, NewLength);
	}
	return Known->bReachable && Known->Length <= MaximumReachableDistance;
}

void UMannequinTrackingCoordinator::FilterIndirectSearchCandidates(
	float EstimatedMaximumSpeed,
	float MaximumSearchRadius,
	float SecondaryClueRadius,
	float PlayerClueSightHalfAngle,
	float MannequinSightRadius,
	float MannequinSightHalfAngle,
	float MannequinSightMaximumHeightDifference,
	const FVector& NavigationExtent
	)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || IndirectSearchCandidates.IsEmpty())
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();
	if (FMath::IsNearlyEqual(CurrentTime, LastIndirectCandidateFilterTime))
	{
		return;
	}

	LastIndirectCandidateFilterTime = CurrentTime;

	if (!LastKnownInformation.IsActive(CurrentTime) || LatestDirectInformation.IsActive(CurrentTime))
	{
		IndirectSearchCandidates.Reset();
		return;
	}

	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);
	if (!IsValid(NavigationSystem))
	{
		IndirectSearchCandidates.Reset();
		return;
	}

	const FVector SafeNavigationExtent(
		FMath::Abs(NavigationExtent.X),
		FMath::Abs(NavigationExtent.Y),
		FMath::Abs(NavigationExtent.Z)
		);
	FNavLocation NavigationStartLocation;

	if (!NavigationSystem->ProjectPointToNavigation(
		LastKnownInformation.PlayerLocation,
		NavigationStartLocation,
		SafeNavigationExtent
		))
	{
		IndirectSearchCandidates.Reset();
		return;
	}

	const double ElapsedTime = FMath::Max(
		0.0,
		CurrentTime - LastKnownInformation.ObservationTime
		);
	const double MaximumReachableDistance = FMath::Min(
		static_cast<double>(FMath::Max(0.0f, EstimatedMaximumSpeed)) * ElapsedTime,
		static_cast<double>(FMath::Max(
			0.0f,
			MaximumSearchRadius + IndirectSearchRadiusBonus
			))
		);
	// 길 길이는 출발점과 길 지도가 바뀌었을 때만 버린다. 번호를 알 수 없는 길 지도라면 매번 새로 구한다.
	const ARecastNavMesh* NavMesh = Cast<ARecastNavMesh>(
		NavigationSystem->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
	const uint64 MapVersion = NavMesh != nullptr ? NavMesh->GetTotalUpdatedTilesCount() : 0;
	if (NavMesh == nullptr || SearchPathNavMesh.Get() != NavMesh || SearchPathMapVersion != MapVersion ||
		SearchPathStart != NavigationStartLocation.Location || SearchPathLengths.Num() > 4096)
	{
		SearchPathLengths.Reset();
		SearchPathNavMesh = NavMesh;
		SearchPathMapVersion = MapVersion;
		SearchPathStart = NavigationStartLocation.Location;
	}

	TArray<FMannequinSearchCandidate> FilteredCandidates;

	for (const FMannequinSearchCandidate& Candidate : IndirectSearchCandidates)
	{
		FMannequinSearchCandidate FilteredCandidate = Candidate;

		// 2 차 단서가 없다면 마지막 관측 정보만을 사용하는 후보로 유지한다.
		if (SecondaryClueGroups.IsEmpty())
		{
			if (IsSearchPlaceWithinReach(Candidate.Location, MaximumReachableDistance))
			{
				FilteredCandidate.ExplainedClueCount = 0;
				FilteredCandidates.Add(MoveTemp(FilteredCandidate));
			}
			continue;
		}

		bool bExplainsSecondaryGroup = false;

		if (Candidate.SecondaryGroupIndex != INDEX_NONE &&
			SecondaryClueGroups.IsValidIndex(Candidate.SecondaryGroupIndex))
		{
			bExplainsSecondaryGroup = DoesCandidateExplainSecondaryGroup(
				Candidate.Location,
				SecondaryClueGroups[Candidate.SecondaryGroupIndex],
				SecondaryClueRadius,
				PlayerClueSightHalfAngle,
				MannequinSightRadius,
				MannequinSightHalfAngle,
				MannequinSightMaximumHeightDifference
				);

			if (bExplainsSecondaryGroup)
			{
				FilteredCandidate.ExplainedClueCount =
					SecondaryClueGroups[Candidate.SecondaryGroupIndex].ClueMannequins.Num();
			}
		}
		else
		{
			for (int32 GroupIndex = 0; GroupIndex < SecondaryClueGroups.Num(); ++GroupIndex)
			{
				if (!DoesCandidateExplainSecondaryGroup(
					Candidate.Location,
					SecondaryClueGroups[GroupIndex],
					SecondaryClueRadius,
					PlayerClueSightHalfAngle,
					MannequinSightRadius,
					MannequinSightHalfAngle,
					MannequinSightMaximumHeightDifference
					))
				{
					continue;
				}

				FilteredCandidate.SecondaryGroupIndex = GroupIndex;
				FilteredCandidate.ExplainedClueCount =
					SecondaryClueGroups[GroupIndex].ClueMannequins.Num();
				bExplainsSecondaryGroup = true;
				break;
			}
		}

		// 두 검사를 모두 통과해야 하므로, 비싼 길 검사는 단서 검사를 통과한 후보에게만 한다.
		if (bExplainsSecondaryGroup && IsSearchPlaceWithinReach(Candidate.Location, MaximumReachableDistance))
		{
			FilteredCandidates.Add(MoveTemp(FilteredCandidate));
		}
	}

	IndirectSearchCandidates = MoveTemp(FilteredCandidates);
}

void UMannequinTrackingCoordinator::ProcessTertiarySearchResults(
	float SearchLocationMatchTolerance,
	float FailureConfidenceMultiplier,
	float SearchRadiusExpansionStep,
	int32 MaximumSearchExpansionLevel
	)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	// 끝난 수색이 새로 생겼을 때만 전체를 훑는다(판단마다 불리므로 매번 훑으면 N x N이다).
	if (!bTertiaryResultPending)
	{
		return;
	}
	bTertiaryResultPending = false;

	const double CurrentTime = World->GetTimeSeconds();
	const double SafeMatchToleranceSquared = FMath::Square(
		static_cast<double>(FMath::Max(0.0f, SearchLocationMatchTolerance))
		);
	const float SafeFailureConfidenceMultiplier = FMath::Clamp(
		FailureConfidenceMultiplier,
		0.0f,
		1.0f
		);
	bool bCandidateStateChanged = false;

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();
		if (!IsValid(Mannequin))
		{
			continue;
		}

		const FMannequinTertiaryAssignment Assignment =
			Mannequin->GetTertiaryAssignment();
		const FMannequinTertiarySearchState SearchState =
			Mannequin->GetTertiarySearchState();

		if (!SearchState.HasCompletedAssignment(Assignment.AssignmentId))
		{
			continue;
		}

		if (SearchState.Result == EMannequinTertiarySearchResult::PlayerFound)
		{
			Mannequin->ResetTertiarySearchFailureCount();
			Mannequin->ClearTertiaryAssignment();
			continue;
		}

		// 직접 관측 목표는 새로운 직접 정보가 계속 갱신하므로 간접 후보 실패로 기록하지 않는다.
		if (Assignment.TrackingEvidence == EMannequinTrackingEvidence::DirectObservation)
		{
			Mannequin->ClearTertiaryAssignment();
			continue;
		}

		FMannequinSearchCandidate* MatchedCandidate = nullptr;
		double ClosestCandidateDistanceSquared = TNumericLimits<double>::Max();

		for (FMannequinSearchCandidate& Candidate : IndirectSearchCandidates)
		{
			const double CandidateDistanceSquared = FVector::DistSquared2D(
				Candidate.Location,
				Assignment.TargetLocation
				);

			if (CandidateDistanceSquared > SafeMatchToleranceSquared ||
				CandidateDistanceSquared >= ClosestCandidateDistanceSquared)
			{
				continue;
			}

			MatchedCandidate = &Candidate;
			ClosestCandidateDistanceSquared = CandidateDistanceSquared;
		}

		if (MatchedCandidate != nullptr)
		{
			MatchedCandidate->SearchConfidenceMultiplier = FMath::Clamp(
				MatchedCandidate->SearchConfidenceMultiplier * SafeFailureConfidenceMultiplier,
				0.0f,
				1.0f
				);
			++MatchedCandidate->SearchFailureCount;
			MatchedCandidate->LastSearchTime = CurrentTime;
			MatchedCandidate->bSearchCompleted = true;
			bCandidateStateChanged = true;
		}

		// 결과를 한 번만 처리하고 다음 중앙 배정을 받을 수 있도록 기존 배정을 제거한다.
		Mannequin->ClearTertiaryAssignment();
	}

	if (!bCandidateStateChanged)
	{
		return;
	}

	const bool bAllCandidatesSearched =
		!IndirectSearchCandidates.IsEmpty() &&
		IndirectSearchCandidates.ContainsByPredicate(
			[](const FMannequinSearchCandidate& Candidate)
			{
				return !Candidate.bSearchCompleted;
			}
			) == false;

	if (!bAllCandidatesSearched)
	{
		// 같은 후보 생성 주기 안에서도 실패 결과를 반영해 점수를 다시 계산한다.
		LastIndirectCandidateEvaluationTime = -1.0;
		return;
	}

	const int32 SafeMaximumSearchExpansionLevel = FMath::Max(
		0,
		MaximumSearchExpansionLevel
		);

	if (IndirectSearchExpansionLevel < SafeMaximumSearchExpansionLevel)
	{
		++IndirectSearchExpansionLevel;
		IndirectSearchRadiusBonus =
			FMath::Max(0.0f, SearchRadiusExpansionStep) *
			static_cast<float>(IndirectSearchExpansionLevel);

		// 기존 후보의 완료 기록을 유지한 채 넓어진 반경에서 새 후보를 추가 생성한다.
		BestIndirectInformation = FMannequinSharedTrackingInformation();
		LastIndirectCandidateRefreshTime = -1.0;
		LastIndirectCandidateFilterTime = -1.0;
		LastIndirectCandidateEvaluationTime = -1.0;
		ClearTertiaryAssignments();
		return;
	}

	// 최대 확장 단계의 모든 후보까지 확인했다면 기존 추적 정보를 포기한다.
	LastKnownInformation = FMannequinSharedTrackingInformation();
	BestIndirectInformation = FMannequinSharedTrackingInformation();
	IndirectSearchCandidates.Reset();
	IndirectSearchExpansionLevel = 0;
	IndirectSearchRadiusBonus = 0.0f;
	LastIndirectCandidateRefreshTime = -1.0;
	LastIndirectCandidateFilterTime = -1.0;
	LastIndirectCandidateEvaluationTime = -1.0;
	ClearTertiaryAssignments();
}

void UMannequinTrackingCoordinator::EvaluateIndirectSearchCandidates(
	float MaximumPredictionSeconds,
	float MaximumSearchRadius,
	float DistanceScoreWeight,
	float DirectionScoreWeight,
	float ClueScoreWeight
	)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		BestIndirectInformation = FMannequinSharedTrackingInformation();
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();

	if (LatestDirectInformation.IsActive(CurrentTime) ||
		!LastKnownInformation.IsActive(CurrentTime) ||
		IndirectSearchCandidates.IsEmpty())
	{
		BestIndirectInformation = FMannequinSharedTrackingInformation();
		return;
	}

	// 새 후보 목록이 생성된 뒤에만 점수를 다시 계산한다.
	if (LastIndirectCandidateRefreshTime < 0.0 ||
		LastIndirectCandidateEvaluationTime >= LastIndirectCandidateRefreshTime)
	{
		return;
	}

	LastIndirectCandidateEvaluationTime = CurrentTime;

	const double ElapsedTime = FMath::Max(
		0.0,
		CurrentTime - LastKnownInformation.ObservationTime
		);
	const double PredictionTime = FMath::Min(
		ElapsedTime,
		static_cast<double>(FMath::Max(0.0f, MaximumPredictionSeconds))
		);
	const FVector PredictedLocation =
		LastKnownInformation.PlayerLocation +
		LastKnownInformation.PlayerVelocity * PredictionTime;
	const FVector LastMovementDirection = LastKnownInformation.PlayerVelocity.GetSafeNormal2D();
	const float SafeMaximumSearchRadius = FMath::Max(
		1.0f,
		MaximumSearchRadius + IndirectSearchRadiusBonus
		);
	const float SafeDistanceScoreWeight = FMath::Max(0.0f, DistanceScoreWeight);
	const float SafeDirectionScoreWeight = FMath::Max(0.0f, DirectionScoreWeight);
	const float SafeClueScoreWeight = FMath::Max(0.0f, ClueScoreWeight);
	const float TotalScoreWeight = FMath::Max(
		KINDA_SMALL_NUMBER,
		SafeDistanceScoreWeight + SafeDirectionScoreWeight + SafeClueScoreWeight
		);
	int32 MaximumExplainedClueCount = 0;

	for (const FMannequinSearchCandidate& Candidate : IndirectSearchCandidates)
	{
		MaximumExplainedClueCount = FMath::Max(
			MaximumExplainedClueCount,
			Candidate.ExplainedClueCount
			);
	}

	for (FMannequinSearchCandidate& Candidate : IndirectSearchCandidates)
	{
		const float DistanceFromPrediction = FVector::Dist2D(
			Candidate.Location,
			PredictedLocation
			);
		const float DistanceScore = 1.0f - FMath::Clamp(
			DistanceFromPrediction / SafeMaximumSearchRadius,
			0.0f,
			1.0f
			);
		const FVector DirectionFromLastObservation =
			(Candidate.Location - LastKnownInformation.PlayerLocation).GetSafeNormal2D();
		const float DirectionScore = LastMovementDirection.IsNearlyZero()
			? 0.5f
			: FMath::Clamp(
				(FVector::DotProduct(LastMovementDirection, DirectionFromLastObservation) + 1.0f) * 0.5f,
				0.0f,
				1.0f
				);
		const float ClueScore = MaximumExplainedClueCount > 0
			? static_cast<float>(Candidate.ExplainedClueCount) /
				static_cast<float>(MaximumExplainedClueCount)
			: 0.0f;
		const float WeightedScore =
			DistanceScore * SafeDistanceScoreWeight +
			DirectionScore * SafeDirectionScoreWeight +
			ClueScore * SafeClueScoreWeight;

		Candidate.Score = FMath::Clamp(
			Candidate.Confidence *
			Candidate.SearchConfidenceMultiplier *
			WeightedScore /
			TotalScoreWeight,
			0.0f,
			1.0f
			);
	}

	// 점수가 모두 다르면 비교 없이 순서를 세운다. 같은 점수가 있을 때만 원래 정렬을 써서 수색 순서를 그대로 지킨다.
	if (!ProjectSearchOrder::OrderByUniqueKey(IndirectSearchCandidates,
		[](const FMannequinSearchCandidate& Candidate)
		{
			return ProjectSearchOrder::CandidateKey(Candidate.bSearchCompleted, Candidate.Score);
		}))
	{
		IndirectSearchCandidates.Sort(
			[](const FMannequinSearchCandidate& Left, const FMannequinSearchCandidate& Right)
			{
				if (Left.bSearchCompleted != Right.bSearchCompleted)
				{
					return !Left.bSearchCompleted;
				}

				return Left.Score > Right.Score;
			}
			);
	}

	const FMannequinSearchCandidate& BestCandidate = IndirectSearchCandidates[0];
	FMannequinSharedTrackingInformation NewBestInformation;
	NewBestInformation.InformationType = EMannequinTrackingInformationType::IndirectPrediction;
	NewBestInformation.PlayerLocation = BestCandidate.Location;
	NewBestInformation.PlayerVelocity = LastKnownInformation.PlayerVelocity;
	NewBestInformation.ObservationTime = CurrentTime;
	NewBestInformation.ExpirationTime = LastKnownInformation.ExpirationTime;
	NewBestInformation.Confidence = BestCandidate.Score;
	NewBestInformation.SourceMannequin = LastKnownInformation.SourceMannequin;
	NewBestInformation.InformationId = NextInformationId;

	if (NextInformationId == MAX_int32)
	{
		NextInformationId = 1;
	}
	else
	{
		++NextInformationId;
	}

	BestIndirectInformation = NewBestInformation;
}

bool UMannequinTrackingCoordinator::TryGetBestIndirectInformation(
	FMannequinSharedTrackingInformation& OutInformation
	) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	if (!BestIndirectInformation.IsActive(World->GetTimeSeconds()))
	{
		return false;
	}

	OutInformation = BestIndirectInformation;

	return true;
}

void UMannequinTrackingCoordinator::RefreshTertiaryAssignments(
	float AssignmentRadius,
	float MaximumHeightDifference,
	int32 MaximumAssignedMannequins,
	float AssignmentLifetime,
	float AssignmentTargetChangeTolerance
	)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		ClearTertiaryAssignments();
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();

	// 같은 프레임에 여러 마네킹 서비스가 호출하더라도 한 번만 배정한다.
	if (FMath::IsNearlyEqual(CurrentTime, LastTertiaryAssignmentRefreshTime))
	{
		return;
	}

	LastTertiaryAssignmentRefreshTime = CurrentTime;
	RemoveInvalidMannequins();

	FMannequinSharedTrackingInformation AssignmentInformation;
	const bool bUsesDirectInformation = LatestDirectInformation.IsActive(CurrentTime);

	if (bUsesDirectInformation)
	{
		AssignmentInformation = LatestDirectInformation;
	}
	else if (BestIndirectInformation.IsActive(CurrentTime))
	{
		AssignmentInformation = BestIndirectInformation;
	}
	else
	{
		ClearTertiaryAssignments();
		return;
	}

	const int32 SafeMaximumAssignedMannequins = FMath::Max(0, MaximumAssignedMannequins);
	if (SafeMaximumAssignedMannequins == 0)
	{
		ClearTertiaryAssignments();
		return;
	}

	const double SafeAssignmentRadiusSquared =
		FMath::Square(static_cast<double>(FMath::Max(0.0f, AssignmentRadius)));
	const float SafeMaximumHeightDifference = FMath::Max(0.0f, MaximumHeightDifference);
	TArray<FVector> AssignmentAnchorLocations;

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		const AMannequinAICharacter* Mannequin = MannequinPointer.Get();
		if (!IsValid(Mannequin))
		{
			continue;
		}

		const ETwoStageMannequinTier TrackingTier = Mannequin->GetTrackingTier();
		if (TrackingTier == ETwoStageMannequinTier::Primary ||
			TrackingTier == ETwoStageMannequinTier::Secondary)
		{
			AssignmentAnchorLocations.Add(Mannequin->GetActorLocation());
		}
	}

	for (const FMannequinSecondaryClueGroup& Group : SecondaryClueGroups)
	{
		AssignmentAnchorLocations.Add(Group.CenterLocation);
	}

	if (AssignmentAnchorLocations.IsEmpty())
	{
		const AMannequinAICharacter* SourceMannequin = AssignmentInformation.SourceMannequin.Get();
		if (IsValid(SourceMannequin))
		{
			AssignmentAnchorLocations.Add(SourceMannequin->GetActorLocation());
		}
	}

	if (AssignmentAnchorLocations.IsEmpty())
	{
		AssignmentAnchorLocations.Add(AssignmentInformation.PlayerLocation);
	}

	// 기준점도 칸표에 넣어 배정 반경 안의 것만 비교한다. 반경 밖이면 어차피 배정하지 않는다.
	FProjectAIGrid AnchorGrid;
	for (int32 Index = 0; Index < AssignmentAnchorLocations.Num(); ++Index)
	{
		AnchorGrid.Add(Index, AssignmentAnchorLocations[Index]);
	}

	struct FTertiaryAssignmentCandidate
	{
		AMannequinAICharacter* Mannequin = nullptr;
		double DistanceToAnchorSquared = TNumericLimits<double>::Max();
		double DistanceToTargetSquared = TNumericLimits<double>::Max();
	};

	TArray<FTertiaryAssignmentCandidate> AssignmentCandidates;

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();
		if (!IsValid(Mannequin))
		{
			continue;
		}

		const ETwoStageMannequinTier TrackingTier = Mannequin->GetTrackingTier();

		// 1 차와 2 차는 각각 직접 관측자와 정지 단서이므로 3 차 배정에서 제외한다.
		if (TrackingTier == ETwoStageMannequinTier::Primary ||
			TrackingTier == ETwoStageMannequinTier::Secondary)
		{
			continue;
		}

		// 역할 갱신 순서와 관계없이 직접 관측·플레이어 시야 정지 마네킹은 제외한다.
		if (Mannequin->GetPlayerObservation().bDirectlyVisible ||
			Mannequin->IsObservedByPlayer())
		{
			continue;
		}

		const FVector MannequinLocation = Mannequin->GetActorLocation();
		double ClosestAnchorDistanceSquared = TNumericLimits<double>::Max();

		AnchorGrid.ForEachNear(MannequinLocation, FMath::Max(0.0f, AssignmentRadius), [&](const int32 AnchorIndex)
		{
			const FVector& AnchorLocation = AssignmentAnchorLocations[AnchorIndex];
			const float HeightDifference = FMath::Abs(
				MannequinLocation.Z - AnchorLocation.Z
				);

			if (HeightDifference <= SafeMaximumHeightDifference)
			{
				ClosestAnchorDistanceSquared = FMath::Min(
					ClosestAnchorDistanceSquared,
					FVector::DistSquared2D(MannequinLocation, AnchorLocation)
					);
			}
			return true;
		});

		if (ClosestAnchorDistanceSquared > SafeAssignmentRadiusSquared)
		{
			continue;
		}

		FTertiaryAssignmentCandidate& NewCandidate = AssignmentCandidates.AddDefaulted_GetRef();
		NewCandidate.Mannequin = Mannequin;
		NewCandidate.DistanceToAnchorSquared = ClosestAnchorDistanceSquared;
		NewCandidate.DistanceToTargetSquared = FVector::DistSquared2D(
			MannequinLocation,
			AssignmentInformation.PlayerLocation
			);
	}

	const auto ComesFirst =
		[](const FTertiaryAssignmentCandidate& Left, const FTertiaryAssignmentCandidate& Right)
		{
			if (!FMath::IsNearlyEqual(Left.DistanceToAnchorSquared, Right.DistanceToAnchorSquared))
			{
				return Left.DistanceToAnchorSquared < Right.DistanceToAnchorSquared;
			}

			if (!FMath::IsNearlyEqual(Left.DistanceToTargetSquared, Right.DistanceToTargetSquared))
			{
				return Left.DistanceToTargetSquared < Right.DistanceToTargetSquared;
			}

			return
				IsValid(Left.Mannequin) &&
				IsValid(Right.Mannequin) &&
				Left.Mannequin->GetUniqueID() < Right.Mannequin->GetUniqueID();
		};

	int32 AssignmentCount = FMath::Min(
		SafeMaximumAssignedMannequins,
		AssignmentCandidates.Num()
		);

	// 간접 수색에서는 서로 다른 후보를 배정할 수 있는 수만큼만 3 차를 선정한다.
	if (!bUsesDirectInformation)
	{
		AssignmentCount = FMath::Min(
			AssignmentCount,
			IndirectSearchCandidates.Num()
			);
	}

	// 배정할 수(설정값, 기본 3)만큼만 앞에서부터 고른다. 전체를 정렬하지 않는다.
	for (int32 PickIndex = 0; PickIndex < AssignmentCount; ++PickIndex)
	{
		int32 FirstIndex = PickIndex;
		for (int32 Index = PickIndex + 1; Index < AssignmentCandidates.Num(); ++Index)
		{
			if (ComesFirst(AssignmentCandidates[Index], AssignmentCandidates[FirstIndex])) FirstIndex = Index;
		}
		AssignmentCandidates.Swap(PickIndex, FirstIndex);
	}

	const double SafeAssignmentLifetime =
		static_cast<double>(FMath::Max(0.0f, AssignmentLifetime));
	const double SafeTargetChangeToleranceSquared = FMath::Square(
		static_cast<double>(FMath::Max(0.0f, AssignmentTargetChangeTolerance))
		);
	TSet<AMannequinAICharacter*> AssignedMannequins;

	for (int32 AssignmentIndex = 0; AssignmentIndex < AssignmentCount; ++AssignmentIndex)
	{
		AMannequinAICharacter* AssignedMannequin =
			AssignmentCandidates[AssignmentIndex].Mannequin;

		if (!IsValid(AssignedMannequin))
		{
			continue;
		}

		FMannequinTertiaryAssignment NewAssignment;
		NewAssignment.TargetLocation = AssignmentInformation.PlayerLocation;
		NewAssignment.ReferenceInformationId = AssignmentInformation.InformationId;
		NewAssignment.ExpirationTime = FMath::Min(
			AssignmentInformation.ExpirationTime,
			CurrentTime + SafeAssignmentLifetime
			);
		NewAssignment.Confidence = AssignmentInformation.Confidence;

		if (bUsesDirectInformation)
		{
			NewAssignment.TrackingEvidence = EMannequinTrackingEvidence::DirectObservation;
		}
		else
		{
			// 후보 배열은 점수가 높은 순서이므로 각 3 차에 서로 다른 후보를 순서대로 배정한다.
			const FMannequinSearchCandidate& SearchCandidate =
				IndirectSearchCandidates[AssignmentIndex];

			NewAssignment.TargetLocation = SearchCandidate.Location;
			NewAssignment.SearchCandidateIndex = AssignmentIndex;
			NewAssignment.SecondaryGroupIndex = SearchCandidate.SecondaryGroupIndex;
			NewAssignment.Confidence = SearchCandidate.Score;

			NewAssignment.TrackingEvidence =
				NewAssignment.SecondaryGroupIndex != INDEX_NONE
				? EMannequinTrackingEvidence::StoppedMannequinClue
				: EMannequinTrackingEvidence::VelocityPrediction;
		}

		const FMannequinTertiaryAssignment& ExistingAssignment =
			AssignedMannequin->GetTertiaryAssignment();
		const bool bKeepsExistingAssignment =
			ExistingAssignment.IsActive(CurrentTime) &&
			ExistingAssignment.TrackingEvidence == NewAssignment.TrackingEvidence &&
			ExistingAssignment.SearchCandidateIndex == NewAssignment.SearchCandidateIndex &&
			ExistingAssignment.SecondaryGroupIndex == NewAssignment.SecondaryGroupIndex &&
			FVector::DistSquared2D(
				ExistingAssignment.TargetLocation,
				NewAssignment.TargetLocation
				) <= SafeTargetChangeToleranceSquared;

		if (bKeepsExistingAssignment)
		{
			NewAssignment.AssignmentId = ExistingAssignment.AssignmentId;
			NewAssignment.AssignmentTime = ExistingAssignment.AssignmentTime;
		}
		else
		{
			NewAssignment.AssignmentId = NextAssignmentId;
			NewAssignment.AssignmentTime = CurrentTime;

			if (NextAssignmentId == MAX_int32)
			{
				NextAssignmentId = 1;
			}
			else
			{
				++NextAssignmentId;
			}
		}

		AssignedMannequin->SetTertiaryAssignment(NewAssignment);
		AssignedMannequins.Add(AssignedMannequin);
	}

	// 이번 갱신에서 선택되지 않은 기존 3 차 마네킹의 이전 배정만 제거한다.
	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();
		if (IsValid(Mannequin) && !AssignedMannequins.Contains(Mannequin))
		{
			Mannequin->ClearTertiaryAssignment();
		}
	}
}

void UMannequinTrackingCoordinator::ClearTertiaryAssignments()
{
	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : RegisteredMannequins)
	{
		AMannequinAICharacter* Mannequin = MannequinPointer.Get();
		if (IsValid(Mannequin))
		{
			Mannequin->ClearTertiaryAssignment();
		}
	}
}

bool UMannequinTrackingCoordinator::DoesCandidateExplainSecondaryGroup(
	const FVector& CandidateLocation,
	const FMannequinSecondaryClueGroup& Group,
	float SecondaryClueRadius,
	float PlayerClueSightHalfAngle,
	float MannequinSightRadius,
	float MannequinSightHalfAngle,
	float MannequinSightMaximumHeightDifference
	) const
{
	if (Group.ClueMannequins.IsEmpty())
	{
		return false;
	}

	const double SafeSecondaryClueRadiusSquared =
		FMath::Square(static_cast<double>(FMath::Max(0.0f, SecondaryClueRadius)));
	TArray<float, TInlineAllocator<16>> ClueAngles;

	for (const TWeakObjectPtr<AMannequinAICharacter>& MannequinPointer : Group.ClueMannequins)
	{
		const AMannequinAICharacter* Mannequin = MannequinPointer.Get();

		if (!IsValid(Mannequin) || !Mannequin->HasActivePlayerSightStopClue())
		{
			return false;
		}

		const FVector MannequinLocation = Mannequin->GetActorLocation();

		if (FVector::DistSquared2D(CandidateLocation, MannequinLocation) > SafeSecondaryClueRadiusSquared)
		{
			return false;
		}

		if (!CanCandidateSeeSecondaryClue(CandidateLocation, *Mannequin))
		{
			return false;
		}

		if (CanSecondaryClueSeeCandidate(
			*Mannequin,
			CandidateLocation,
			MannequinSightRadius,
			MannequinSightHalfAngle,
			MannequinSightMaximumHeightDifference
			))
		{
			return false;
		}

		const FVector CandidateToMannequin = MannequinLocation - CandidateLocation;
		ClueAngles.Add(FMath::Fmod(
			FMath::RadiansToDegrees(FMath::Atan2(CandidateToMannequin.Y, CandidateToMannequin.X)) + 360.0f,
			360.0f
			));
	}

	if (ClueAngles.Num() <= 1)
	{
		return true;
	}

	// 가장 큰 틈만 필요하므로 각도를 정렬하지 않는다.
	const float LargestAngularGap = ProjectSearchOrder::LargestAngularGap(ClueAngles);
	const float MinimumRequiredFieldOfView = 360.0f - LargestAngularGap;
	const float AvailableFieldOfView = FMath::Clamp(PlayerClueSightHalfAngle, 0.0f, 180.0f) * 2.0f;

	return MinimumRequiredFieldOfView <= AvailableFieldOfView;
}

bool UMannequinTrackingCoordinator::CanCandidateSeeSecondaryClue(
	const FVector& CandidateLocation,
	const AMannequinAICharacter& SecondaryMannequin
	) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	const FVector TraceStart = CandidateLocation + FVector::UpVector * 80.0f;
	FVector TraceEnd = SecondaryMannequin.GetActorLocation() + FVector::UpVector * 60.0f;
	const USkeletalMeshComponent* MannequinMesh = SecondaryMannequin.GetMesh();

	if (IsValid(MannequinMesh) && MannequinMesh->GetBoneIndex(TEXT("head")) != INDEX_NONE)
	{
		TraceEnd = MannequinMesh->GetBoneLocation(TEXT("head"));
	}

	FHitResult HitResult;
	const bool bBlocked = ProjectMannequinSight::TracePastMannequins(*World, HitResult, TraceStart, TraceEnd, FCollisionQueryParams());

	return !bBlocked;
}

bool UMannequinTrackingCoordinator::CanSecondaryClueSeeCandidate(
	const AMannequinAICharacter& SecondaryMannequin,
	const FVector& CandidateLocation,
	float MannequinSightRadius,
	float MannequinSightHalfAngle,
	float MannequinSightMaximumHeightDifference
	) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	const FVector MannequinLocation = SecondaryMannequin.GetActorLocation();
	const FVector MannequinToCandidate = CandidateLocation - MannequinLocation;

	if (FMath::Abs(MannequinToCandidate.Z) > FMath::Max(0.0f, MannequinSightMaximumHeightDifference) ||
		MannequinToCandidate.SizeSquared2D() > FMath::Square(static_cast<double>(FMath::Max(0.0f, MannequinSightRadius))))
	{
		return false;
	}

	const FVector DirectionToCandidate = MannequinToCandidate.GetSafeNormal2D();
	if (!DirectionToCandidate.IsNearlyZero())
	{
		const FVector MannequinForward = SecondaryMannequin.GetActorForwardVector().GetSafeNormal2D();
		const float SightMinimumDot = FMath::Cos(
			FMath::DegreesToRadians(FMath::Clamp(MannequinSightHalfAngle, 0.0f, 180.0f))
			);

		if (FVector::DotProduct(MannequinForward, DirectionToCandidate) < SightMinimumDot)
		{
			return false;
		}
	}

	FVector TraceStart = MannequinLocation + FVector::UpVector * 60.0f;
	const USkeletalMeshComponent* MannequinMesh = SecondaryMannequin.GetMesh();

	if (IsValid(MannequinMesh) && MannequinMesh->GetBoneIndex(TEXT("head")) != INDEX_NONE)
	{
		TraceStart = MannequinMesh->GetBoneLocation(TEXT("head"));
	}

	const FVector TraceEnd = CandidateLocation + FVector::UpVector * 80.0f;
	FHitResult HitResult;
	const bool bBlocked = ProjectMannequinSight::TracePastMannequins(*World, HitResult, TraceStart, TraceEnd, FCollisionQueryParams());

	return !bBlocked;
}

SIZE_T UMannequinTrackingCoordinator::GetDebugAllocatedSize() const
{
	SIZE_T Bytes = RegisteredMannequins.GetAllocatedSize() + RegisteredMannequinKeys.GetAllocatedSize()
		+ MannequinGrid.GetAllocatedSize() + RoamingTargetGrid.GetAllocatedSize() + ClueGroupGrid.GetAllocatedSize()
		+ FrameMannequinActors.GetAllocatedSize() + SecondaryClueGroups.GetAllocatedSize() + IndirectSearchCandidates.GetAllocatedSize();
	for (const FMannequinSecondaryClueGroup& Group : SecondaryClueGroups)
	{
		Bytes += Group.ClueMannequins.GetAllocatedSize();
	}
	return Bytes;
}
