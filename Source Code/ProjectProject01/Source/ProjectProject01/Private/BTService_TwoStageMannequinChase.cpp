// Fill out your copyright notice in the Description page of Project Settings.


#include "BTService_TwoStageMannequinChase.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"

#include "HelperRearGuardCharacter.h"
#include "MannequinAICharacter.h"
#include "ProjectMannequinSight.h"
#include "MannequinTrackingCoordinator.h"
#include "PlayerCharacter.h"
#include "ProjectAdaptiveBotPolicy.h"

namespace
{
	// 몸 바깥으로 이만큼(cm) 떨어진 곳이 보여도 보는 것으로 친다.
	constexpr float GazeDetectionMargin = 30.0f;
	
	// 카메라와 외곽 후보 사이의 선분이 박스 안쪽을 통과하는지 검사한다.
	bool DoesGuardLineCrossBox(
		const FVector& LocalCamera,
		const FVector& LocalPoint,
		const FVector& InnerExtent
		)
	{
		const FVector Direction = LocalPoint - LocalCamera;
		
		// 카메라는 0, 검사할 외곽 지점은 1 이다.
		double EnterTime = 0.0;
		double ExitTime = 1.0;
		
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double Start = LocalCamera[Axis];
			const double Delta = Direction[Axis];
			const double Extent = InnerExtent[Axis];
			
			// 이 축에서 선분이 박스 면과 평행하면 범위 안에 있는지 확인한다.
			if (FMath::Abs(Delta) <= 0.000001)
			{
				if (FMath::Abs(Start) >= Extent)
				{
					return false;
				}
				
				continue;
			}
			
			double NearTime = (-Extent - Start) / Delta;
			double FarTime = (Extent - Start) / Delta;
			
			if (NearTime > FarTime)
			{
				Swap(NearTime, FarTime);
			}
			
			// 세 축에서 동시에 박스 내부에 들어가는 구간만 유지한다.
			EnterTime = FMath::Max(EnterTime, NearTime);
			ExitTime = FMath::Min(ExitTime, FarTime);
			
			if (EnterTime >= ExitTime)
			{
				return false;
			}
		}
		
		// 카메라가 박스 안에서 시작하거나 모서리를 살짝 스치면 기존 검사를 사용한다.
		// 마지막 1.0 은 박스 안쪽을 최소 1 cm 통과하는 경우만 인정하기 위한 실험값이다.
		return EnterTime > 0.0 &&
			FMath::Square(ExitTime - EnterTime) * Direction.SizeSquared() >= 1.0;
	}
	
	// 첫 외곽 트레이스가 맞은 박스가 남은 후보를 전부 가리는지 검사한다.
	bool AreRemainingGuardLinesBlocked(
		const FMannequinObservationFrame& ObservationFrame,
		const FHitResult& GuardHit,
		const TConstArrayView<FVector> RemainingLines
		)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_GuardOcclusionTest);
		
		if (!GuardHit.IsValidBlockingHit() || !ObservationFrame.GuardBlockers.IsValid() || RemainingLines.IsEmpty())
		{
			return false;
		}
		
		// 작업 스레드에서 벽의 UObject 를 직접 조회하지 않고 저장한 키로 찾는다.
		const FMannequinGuardBlocker* Blocker = ObservationFrame.GuardBlockers->Find(GuardHit.Component);
		
		if (Blocker == nullptr)
		{
			return false;
		}
		
		// 모서리에 걸친 손이나 머리를 놓치지 않도록 박스를 각 면에서 2 cm 줄인다.
		const FVector InnerExtent = Blocker->HalfExtent - FVector(2.0);
		
		const FVector LocalCamera = Blocker->BoxToWorld.InverseTransformPosition(ObservationFrame.CameraLocation);
		
		if (LocalCamera.ContainsNaN() || InnerExtent.GetMin() <= 0.0)
		{
			return false;
		}
		
		for (const FVector& GuardPoint : RemainingLines)
		{
			const FVector LocalPoint = Blocker->BoxToWorld.InverseTransformPosition(GuardPoint);
			
			// 한 줄이라도 같은 박스를 벗어나면 기존 검사를 계속한다.
			if (LocalPoint.ContainsNaN() || !DoesGuardLineCrossBox(LocalCamera, LocalPoint, InnerExtent))
			{
				return false;
			}
		}
		
		return true;
	}
	
	// 첫 외곽 선이 맞은 셔터의 기존 충돌 박스로 남은 지점 전체의 가림을 예측한다.
	// 모드 1 은 실제 결과와 대조하고 모드 2 는 예측 성공 시 후속 검사를 생략한다.
	bool PredictShutterGuardOcclusion(
		const FMannequinGuardBlocker& Box,
		const FVector& Camera,
		const TConstArrayView<FVector> RemainingLines
		)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_ShutterOcclusionTest);

		// 기존 1 층 기준과 동일하게 후속 후보가 8 개 이상일 때만 시도한다.
		if (RemainingLines.Num() < 8 ||
			!Box.BoxToWorld.IsValid() ||
			Box.HalfExtent.ContainsNaN() ||
			Box.HalfExtent.GetMin() <= 0.0)
		{
			return false;
		}

		// 셔터 판의 월드 크기에서 가장 얇은 축을 찾는다.
		// 메시마다 두께 방향이 다를 수 있어 Y 축으로 고정하지 않는다.
		int32 ThinAxis = 0;
		for (int32 Axis = 1; Axis < 3; ++Axis)
		{
			if (Box.HalfExtent[Axis] < Box.HalfExtent[ThinAxis])
			{
				ThinAxis = Axis;
			}
		}

		// 가장자리에는 2 cm, 얇은 축에는 0.5 cm 의 여유를 둔다.
		FVector Margin(2.0);
		Margin[ThinAxis] = 0.5;

		const FVector InnerExtent = Box.HalfExtent - Margin;

		// 두께가 너무 얇으면 기존 교차 함수의 1 cm 통과 조건을
		// 정면에서 충족하기 어려우므로 보수적으로 예측을 포기한다.
		if (InnerExtent.GetMin() <= 0.0 || InnerExtent[ThinAxis] * 2.0 < 1.0)
		{
			return false;
		}

		// 셔터가 기울어져 있어도 셔터의 로컬 좌표계에서 검사한다.
		const FVector LocalCamera = Box.BoxToWorld.InverseTransformPosition(Camera);

		if (LocalCamera.ContainsNaN())
		{
			return false;
		}

		for (const FVector& Point : RemainingLines)
		{
			const FVector LocalPoint = Box.BoxToWorld.InverseTransformPosition(Point);

			// 하나라도 확실히 가려지지 않으면 전체 생략을 예측하지 않는다.
			if (LocalPoint.ContainsNaN() || !DoesGuardLineCrossBox(LocalCamera, LocalPoint, InnerExtent))
			{
				return false;
			}
		}

		// 같은 셔터의 기존 박스 하나가 남은 모든 선을 막는다고 예측한다.
		return true;
	}
	
	// 첫 충돌 삼각형이 남은 외곽 지점을 모두 가리는지 확인한다.
	bool AreFirstFloorGuardLinesBlocked(
		const FMannequinObservationFrame& ObservationFrame,
		const FHitResult& GuardHit,
		const TConstArrayView<FVector> RemainingLines
		)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_FirstFloorOcclusionTest);

		// 면 번호를 얻지 못하거나 충돌을 신뢰하기 어려우면 기존 검사를 계속한다.
		if (!GuardHit.IsValidBlockingHit() || GuardHit.FaceIndex < 0 || RemainingLines.IsEmpty() || !ObservationFrame.FirstFloorCollision.IsValid())
		{
			return false;
		}

		const FMannequinFirstFloorCollision& Collision =
			*ObservationFrame.FirstFloorCollision;

		if (!Collision.Component.HasSameIndexAndSerialNumber(GuardHit.Component))
		{
			return false;
		}

		// 첫 트레이스에 맞은 실제 충돌 삼각형만 조회한다.
		const FMannequinFirstFloorFace* Face = Collision.Faces.Find(GuardHit.FaceIndex);
		if (Face == nullptr)
		{
			return false;
		}

		const FVector& Camera = ObservationFrame.CameraLocation;

		// 세 변은 같은 방향으로 순회해야 삼각형 안쪽을 구분할 수 있다.
		const FVector Vertices[3] = { Face->A, Face->B, Face->C };

		const FVector Normal = FVector::CrossProduct(Face->B - Face->A, Face->C - Face->A).GetSafeNormal();

		if (Normal.IsNearlyZero() || Normal.ContainsNaN())
		{
			return false;
		}

		// 첫 충돌 지점이 캐시한 삼각형의 평면과 일치하는지 확인한다.
		const double ImpactDistance = FVector::DotProduct(Normal, GuardHit.ImpactPoint - Face->A);

		if (!FMath::IsFinite(ImpactDistance) || FMath::Abs(ImpactDistance) > 0.5)
		{
			return false;
		}

		// 모서리와 출입구 근처에서는 실제 트레이스를 유지한다. 단위는 cm이다.
		constexpr double EdgeMargin = 2.0;
		constexpr double DepthMargin = 1.0;

		// 삼각형의 각 변에서 안쪽을 바라보는 방향을 한 번만 계산한다.
		FVector InwardNormals[3];

		for (int32 EdgeIndex = 0; EdgeIndex < 3; ++EdgeIndex)
		{
			const FVector Edge = Vertices[(EdgeIndex + 1) % 3] - Vertices[EdgeIndex];
			InwardNormals[EdgeIndex] = FVector::CrossProduct(Normal, Edge).GetSafeNormal();

			if (InwardNormals[EdgeIndex].IsNearlyZero() || InwardNormals[EdgeIndex].ContainsNaN())
			{
				return false;
			}

			// 첫 충돌점도 삼각형 경계에서 충분히 떨어져 있어야 한다.
			const double ImpactEdgeDistance = FVector::DotProduct(InwardNormals[EdgeIndex], GuardHit.ImpactPoint - Vertices[EdgeIndex]);

			if (!(ImpactEdgeDistance > EdgeMargin))
			{
				return false;
			}
		}

		// 카메라가 충돌면에 너무 가까우면 기존 판정을 사용한다.
		const double CameraDistance = FVector::DotProduct(Normal, Camera - Face->A);

		if (!FMath::IsFinite(CameraDistance) || FMath::Abs(CameraDistance) <= DepthMargin)
		{
			return false;
		}

		const double CameraSide = CameraDistance > 0.0 ? 1.0 : -1.0;

		for (const FVector& GuardPoint : RemainingLines)
		{
			// 후보가 벽 반대편에 충분히 들어가 있는지 확인한다.
			const double PointDistance = FVector::DotProduct(Normal, GuardPoint - Face->A);

			if (!(PointDistance * CameraSide < -DepthMargin))
			{
				return false;
			}

			// 카메라와 외곽 지점을 연결한 선분이 벽의 평면을 통과하는 위치
			const double Alpha = CameraDistance / (CameraDistance - PointDistance);
			if (!(Alpha > 0.0 && Alpha < 1.0))
			{
				return false;
			}

			const FVector Intersection = Camera + (GuardPoint - Camera) * Alpha;

			// 한 지점이라도 삼각형 밖으로 나가면 기존 검사를 계속한다.
			for (int32 EdgeIndex = 0; EdgeIndex < 3; ++EdgeIndex)
			{
				const double EdgeDistance = FVector::DotProduct(InwardNormals[EdgeIndex], Intersection - Vertices[EdgeIndex]);

				if (!(EdgeDistance > EdgeMargin))
				{
					return false;
				}
			}
		}

		return true;
	}
	
#if COUNTERSTRACE_ENABLED
	// 외곽 후보 수, 실제 호출 횟수, 처음 보인 지점 번호를 한 번에 기록한다.
	void RecordGuardObservation(
		const int32 CandidateCount,
		const int32 TraceCount,
		const int32 FirstVisiblePoint
		)
	{
		// Unreal Insights 에서 카운터를 수집할 때만 기록한다.
		if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
		{
			return;
		}

		// 모든 마네킹이 공통으로 사용할 측정 항목을 한 번만 등록한다.
		static const uint16 GuardObservationId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/GuardObservation"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 각 값에 두 자리씩 배정한다. 현재 외곽 후보는 최대 50개이다.
		const int64 ObservationValue =
			static_cast<int64>(CandidateCount) * 10000 +
			static_cast<int64>(TraceCount) * 100 +
			FirstVisiblePoint;

		// 같은 결과가 연속으로 나와도 검사마다 한 건씩 기록한다.
		FCountersTrace::OutputSetValue(GuardObservationId, ObservationValue);
	}
	
	// 사전 가림 판정의 결과와 줄일 수 있는 실제 트레이스 횟수를 함께 기록한다.
	void RecordGuardOcclusion(
		const int32 Result,
		const int32 SavedTraceCount
		)
	{
		if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
		{
			return;
		}
		
		static const uint16 GuardOcclusionId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/GuardOcclusionResult"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
		);
		
		// 앞자리는 결과 번호, 뒤 두 자리는 생략 가능한 트레이스 횟수이다.
		const int64 Value = static_cast<int64>(Result) * 100 + SavedTraceCount;
		
		FCountersTrace::OutputSetValue(GuardOcclusionId, Value);
	}
	
	// 첫 외곽 트레이스 결과를 기록하고 1 층 프레임 적중 여부를 반환한다.
	bool RecordFirstGuardHit(
		const FMannequinObservationFrame& ObservationFrame,
		const FHitResult& GuardHit,
		const bool bGuardBlocked
		)
	{
		// Unreal Insights 에서 카운터를 수집할 때만 기록한다.
		if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
		{
			return false;
		}

		// 측정 대상이 없는 월드의 결과가 적중률에 섞이지 않도록 한다.
		if (!ObservationFrame.FirstFloorFrameComponents.IsValid() ||
			ObservationFrame.FirstFloorFrameComponents->IsEmpty())
		{
			return false;
		}

		// 첫 번째 외곽 트레이스가 차단되면 1, 통과하면 0 을 기록한다.
		static const uint16 FirstGuardBlockedId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuardBlocked"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 첫 번째 외곽 트레이스가 1 층 프레임에 맞으면 1 을 기록한다.
		static const uint16 FirstGuardHitFrameId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuardHit1FFrame"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 작업 스레드에서는 충돌한 컴포넌트의 키만 비교한다.
		const bool bHitFirstFloorFrame =
			bGuardBlocked &&
			ObservationFrame.FirstFloorFrameComponents->Contains(GuardHit.Component);

		// 같은 값이 연속으로 나와도 첫 트레이스마다 한 건씩 기록한다.
		FCountersTrace::OutputSetValue(
			FirstGuardBlockedId,
			static_cast<int64>(bGuardBlocked)
			);

		FCountersTrace::OutputSetValue(
			FirstGuardHitFrameId,
			static_cast<int64>(bHitFirstFloorFrame)
			);
		
		// 외곽 검사가 끝난 뒤에도 첫 번째 충돌 결과를 사용할 수 있도록 한다.
		return bHitFirstFloorFrame;
	}
	
	// 첫 트레이스가 1층 프레임에 맞은 경우 외곽 검사 결과와 후속 호출 수를 기록한다.
	void RecordFirstFloorGuardResult(
		const bool bAllGuardLinesBlocked,
		const int32 FollowUpTraceCount
		)
	{
		// Unreal Insights에서 카운터를 수집할 때만 기록한다.
		if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
		{
			return;
		}

		// 시야각을 통과한 외곽 지점이 모두 가려지면 1을 기록한다.
		static const uint16 AllBlockedId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FAllBlocked"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 첫 번째 트레이스 이후 실제로 실행한 트레이스 횟수를 기록한다.
		static const uint16 FollowUpTracesId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FFollowUpTraces"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 모든 지점이 가려진 경우에만 후속 트레이스 횟수를 합산한다.
		static const uint16 AllBlockedFollowUpTracesId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FAllBlockedFollowUpTraces"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		FCountersTrace::OutputSetValue(
			AllBlockedId,
			static_cast<int64>(bAllGuardLinesBlocked)
			);

		FCountersTrace::OutputSetValue(
			FollowUpTracesId,
			static_cast<int64>(FollowUpTraceCount)
			);

		// 일부가 보인 경우에도 0을 기록해 세 카운터의 표본 수를 맞춘다.
		FCountersTrace::OutputSetValue(
			AllBlockedFollowUpTracesId,
			bAllGuardLinesBlocked ? static_cast<int64>(FollowUpTraceCount) : int64(0)
			);
	}
	
	// 첫 외곽 트레이스가 셔터 판에 맞은 검사 한 건을 기록한다.
	// 비교 모드에서는 기존 검사 결과를 정답으로 사용한다.
	void RecordShutterGuardComparison(
    const bool bHasBox,
    const bool bTested,
    const bool bPredictedBlocked,
    const bool bActuallyBlocked,
    const bool bVisible,
    const bool bAllHitSameMesh,
    const int32 FollowUpCount
    )
{
    if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
    {
        return;
    }

    // 각 카운터에 같은 건수의 표본을 넣는다.
    // 값이 연속으로 같아도 각 검사 결과를 개별 기록한다.
    const auto InitCounter = [](const TCHAR* Name) -> uint16
    {
        return FCountersTrace::OutputInitCounter(
            Name,
            TraceCounterType_Int,
            TraceCounterDisplayHint_None
            );
    };

    static const uint16 HitId = InitCounter(TEXT("ProjectAI/ShutterFirstHit"));
    static const uint16 BoxId = InitCounter(TEXT("ProjectAI/ShutterBoxReady"));
    static const uint16 TestedId = InitCounter(TEXT("ProjectAI/ShutterTested"));
    static const uint16 PredictedId = InitCounter(TEXT("ProjectAI/ShutterPredictedBlocked"));
    static const uint16 ActualId = InitCounter(TEXT("ProjectAI/ShutterAllBlocked"));
    static const uint16 SameMeshId = InitCounter(TEXT("ProjectAI/ShutterSameMeshAllBlocked"));
    static const uint16 FalseId = InitCounter(TEXT("ProjectAI/ShutterFalseBlocked"));
    static const uint16 FollowUpId = InitCounter(TEXT("ProjectAI/ShutterFollowUpTraces"));
    static const uint16 PotentialId = InitCounter(TEXT("ProjectAI/ShutterPotentialSaved"));

    // 가렸다고 예측했는데 실제로 보이는 지점이 있으면 오판이다.
    const bool bFalseBlocked = bPredictedBlocked && bVisible;

    // 실제로 전부 가려졌고 예측도 성공한 경우만 절감량에 포함한다.
    const bool bCorrectlyBlocked = bPredictedBlocked && bActuallyBlocked;

    // 반드시 같은 셔터 판이 모든 선을 막았는지도 별도로 확인한다.
    const bool bSameMeshBlocked = bActuallyBlocked && bAllHitSameMesh;

    const auto Write = [](uint16 Id, int64 Value)
    {
        FCountersTrace::OutputSetValue(Id, Value);
    };

    Write(HitId, 1);
    Write(BoxId, bHasBox ? 1 : 0);
    Write(TestedId, bTested ? 1 : 0);
    Write(PredictedId, bPredictedBlocked ? 1 : 0);
    Write(ActualId, bActuallyBlocked ? 1 : 0);
    Write(SameMeshId, bSameMeshBlocked ? 1 : 0);
    Write(FalseId, bFalseBlocked ? 1 : 0);
    Write(FollowUpId, FollowUpCount);

    // 오판이거나 예측하지 못한 경우에는 생략 가능량을 0 으로 기록한다.
    Write(PotentialId, bCorrectlyBlocked ? FollowUpCount : 0);
}
	
	// 실제로 외곽 반복문을 종료할 때만 한 건 기록한다.
	// 동일한 생략 횟수가 연속으로 나와도 각 검사 결과를 남긴다.
	void RecordShutterGuardSkip(const int32 SkippedTraceCount)
	{
		if (SkippedTraceCount <= 0 || !UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
		{
			return;
		}

		static const uint16 ShutterSkippedId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/ShutterSkipped"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
		);

		FCountersTrace::OutputSetValue(
			ShutterSkippedId,
			static_cast<int64>(SkippedTraceCount)
		);
	}
	
	// 비교 모드에서는 오판과 생략 가능 횟수를, 생략 모드에서는 실제 생략 횟수를 기록한다.
	void RecordFirstFloorOcclusion(
		const bool bSkipMode,
		const bool bHasFace,
		const bool bPredictedBlocked,
		const bool bActuallyBlocked,
		const int32 FollowUpTraceCount
		)
	{
		if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(CountersChannel))
		{
			return;
		}

		// 실제 생략 모드에서는 기존 판정과 비교할 수 없으므로 생략 횟수만 기록한다.
		if (bSkipMode)
		{
			static const uint16 SkippedId = FCountersTrace::OutputInitCounter(
				TEXT("ProjectAI/FirstGuard1FSkipped"),
				TraceCounterType_Int,
				TraceCounterDisplayHint_None
				);

			FCountersTrace::OutputSetValue(
				SkippedId,
				bPredictedBlocked ? static_cast<int64>(FollowUpTraceCount) : int64(0)
				);

			return;
		}

		// 첫 충돌면 번호를 캐시에서 찾았는지 확인한다.
		static const uint16 FaceFoundId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FFaceFound"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 모든 외곽 지점이 가려진다고 예측한 건수
		static const uint16 PredictedId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FPredicted"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 가려졌다고 예측했지만 기존 검사에서는 일부가 보인 건수
		static const uint16 FalseBlockedId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FFalseBlocked"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		// 기존 검사와 일치한 경우에만 생략 가능한 후속 호출 수를 합산한다.
		static const uint16 PotentialSavedId = FCountersTrace::OutputInitCounter(
			TEXT("ProjectAI/FirstGuard1FPotentialSaved"),
			TraceCounterType_Int,
			TraceCounterDisplayHint_None
			);

		const bool bFalseBlocked = bPredictedBlocked && !bActuallyBlocked;
		const bool bCorrectlyBlocked = bPredictedBlocked && bActuallyBlocked;

		FCountersTrace::OutputSetValue(FaceFoundId, static_cast<int64>(bHasFace));
		FCountersTrace::OutputSetValue(PredictedId, static_cast<int64>(bPredictedBlocked));
		FCountersTrace::OutputSetValue(FalseBlockedId, static_cast<int64>(bFalseBlocked));
		FCountersTrace::OutputSetValue(PotentialSavedId, bCorrectlyBlocked ? static_cast<int64>(FollowUpTraceCount) : int64(0));
	}
#endif
}

UBTService_TwoStageMannequinChase::UBTService_TwoStageMannequinChase()
{
	NodeName = TEXT("Four Tier Mannequin Tracking");
	
	// 각 마네킹이 독립된 서비스 상태를 갖도록 한다.
	bCreateNodeInstance = true;
	
	// 플레이어 시야에 들어온 프레임에 바로 정지하도록 매 프레임 검사한다.
	Interval = 0.0f;
	RandomDeviation = 0.0f;
}

void UBTService_TwoStageMannequinChase::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_MannChainDecision);
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* AIController = OwnerComp.GetAIOwner();
	if (!IsValid(AIController))
	{
		return;
	}

	AMannequinAICharacter* CurrentMannequin = Cast<AMannequinAICharacter>(AIController->GetPawn());
	if (!IsValid(CurrentMannequin))
	{
		return;
	}

	UBlackboardComponent* Blackboard = OwnerComp.GetBlackboardComponent();
	if (!IsValid(Blackboard))
	{
		return;
	}

	UMannequinTrackingCoordinator* TrackingCoordinator = GetWorld()->GetSubsystem<UMannequinTrackingCoordinator>();
	
	// 중앙 관리자를 사용할 수 없을 때는 현재 서비스에서 직접 계산한다.
	FMannequinObservationFrame LocalObservationFrame;
	
	if (!IsValid(TrackingCoordinator))
	{
		LocalObservationFrame.Update(*GetWorld());
	}
	
	const FMannequinObservationFrame& ObservationFrame = IsValid(TrackingCoordinator) ? TrackingCoordinator->GetObservationFrame() : LocalObservationFrame;
	
	APlayerCharacter* Player = ObservationFrame.Player.Get();
	
	// 플레이어가 없으면 모든 추적 상태를 제거한다.
	if (!IsValid(Player))
	{
		AIController->StopMovement();
		CurrentMannequin->SetFrozen(true);
		
		CurrentMannequin->SetObservedByPlayer(false);
		CurrentMannequin->SetPlayerDirectlyVisible(false);
		CurrentMannequin->ClearPlayerObservation();
		CurrentMannequin->ClearRoamingDistributionAssignment();
		CurrentMannequin->SetTrackingTier(ETwoStageMannequinTier::Roaming);
		
		ResetTrackingLocationStabilization();
		
		Blackboard->SetValueAsBool(TEXT("PlayerLookingAtMannequin"), false);
		Blackboard->SetValueAsBool(TEXT("MannequinCanSeePlayer"), false);
		Blackboard->ClearValue(TEXT("TargetActor"));
		Blackboard->ClearValue(TEXT("TrackingLocation"));
		Blackboard->ClearValue(TEXT("RoamingLocation"));
		Blackboard->SetValueAsInt(TEXT("ChaseTier"),static_cast<int32>(ETwoStageMannequinTier::Roaming));
		Blackboard->SetValueAsInt(TEXT("TrackingEvidence"), static_cast<int32>(EMannequinTrackingEvidence::None));
		
		Blackboard->SetValueAsBool(TEXT("HasPlayerObservation"), false);
		Blackboard->SetValueAsFloat(TEXT("ObservationConfidence"), 0.0f);
		Blackboard->ClearValue(TEXT("LastSeenPlayerLocation"));
		Blackboard->ClearValue(TEXT("LastSeenPlayerVelocity"));

		return;
	}
	
	if (IsValid(TrackingCoordinator))
	{
		// 프레임당 한 번: 모든 마네킹의 몸에 시야 검사가 지나칠 표시를 확인한다(ProjectMannequinSight).
		TrackingCoordinator->GetMannequinActorsThisFrame();
	}

	const double CurrentTime = GetWorld()->GetTimeSeconds();
	
	if (FirstServiceTickTime < 0.0)
	{
		FirstServiceTickTime = CurrentTime;
	}
	
	const bool bWithinInitialCameraGracePeriod = CurrentTime - FirstServiceTickTime < static_cast<double>(InitialCameraGracePeriod);
	
	// 플레이어가 직접 보고 있는지 먼저 검사한다.
	const auto IsSeen = [&](AMannequinAICharacter& Mannequin) { return IsObservedByPlayer(*Player, Mannequin, ObservationFrame); };
	const bool bObservedByPlayer = !IsValid(TrackingCoordinator) ? IsSeen(*CurrentMannequin) : TrackingCoordinator->IsGazedThisFrame(*CurrentMannequin,
		[&](const AMannequinAICharacter& Mannequin)
		{
			return ObservationFrame.bHasValidCamera && IsValid(Mannequin.GetCapsuleComponent()) && IsValid(Mannequin.GetMesh()) &&
				MayOverlapPlayerViewCone(ObservationFrame, *Mannequin.GetCapsuleComponent(), *Mannequin.GetMesh(), GazeDetectionMargin);
		}, IsSeen);
	
	AHelperRearGuardCharacter* HelperRearGuard = ObservationFrame.HelperRearGuard.Get();
	
	// 플레이어가 이미 보고 있으면 조력자의 추가 시야 검사를 생략한다.
	const bool bActuallyObservedByPlayerOrHelper = bObservedByPlayer || (IsValid(HelperRearGuard) && HelperRearGuard->CanObserveActor(CurrentMannequin));
	
	const bool bObservedByPlayerOrHelper = bWithinInitialCameraGracePeriod || bActuallyObservedByPlayerOrHelper;
	
	// 2 차 단서에는 플레이어의 직접 시선만 사용한다.
	CurrentMannequin->SetObservedByPlayer(bObservedByPlayer);
	
	const bool bMannequinCanSeePlayer = CanMannequinSeePlayer(*CurrentMannequin, *Player);
	
	CurrentMannequin->SetPlayerDirectlyVisible(bMannequinCanSeePlayer);
	
	if (bMannequinCanSeePlayer)
	{
		CurrentMannequin->UpdatePlayerObservation(Player->GetActorLocation(), Player->GetVelocity(), CurrentTime);
	}
	else
	{
		CurrentMannequin->UpdatePlayerObservationConfidence(CurrentTime, ObservationLifetime);
	}

	Blackboard->SetValueAsBool(TEXT("PlayerLookingAtMannequin"), bObservedByPlayerOrHelper);
	Blackboard->SetValueAsBool(TEXT("MannequinCanSeePlayer"), bMannequinCanSeePlayer);
	
	const FMannequinPlayerObservation& Observation = CurrentMannequin->GetPlayerObservation();
	
	Blackboard->SetValueAsBool(TEXT("HasPlayerObservation"), Observation.bHasObservation);
	Blackboard->SetValueAsFloat(TEXT("ObservationConfidence"), Observation.Confidence);
	
	if (Observation.bHasObservation)
	{
		Blackboard->SetValueAsVector(TEXT("LastSeenPlayerLocation"), Observation.LastSeenLocation);
		Blackboard->SetValueAsVector(TEXT("LastSeenPlayerVelocity"), Observation.LastSeenVelocity);
	}
	else
	{
		Blackboard->ClearValue(TEXT("LastSeenPlayerLocation"));
		Blackboard->ClearValue(TEXT("LastSeenPlayerVelocity"));
	}

	ETwoStageMannequinTier Tier = DetermineChaseTier(*CurrentMannequin);
	CurrentMannequin->SetTrackingTier(Tier);
	
	if (IsValid(TrackingCoordinator))
	{
		TrackingCoordinator->RegisterMannequin(*CurrentMannequin);
		TrackingCoordinator->RefreshTrackingInformation(ObservationLifetime);
		TrackingCoordinator->RefreshSecondaryClueGroups(
			SecondaryClueLifetime,
			SecondaryGroupMaximumTimeDifference,
			SecondaryGroupMaximumDistance,
			MaximumHeightDifference
			);
		TrackingCoordinator->RefreshIndirectSearchCandidates(
			IndirectInferenceInterval,
			IndirectCandidateSpacing,
			IndirectCandidateDirectionCount,
			EstimatedPlayerMaximumSpeed,
			MaximumIndirectSearchRadius,
			MaximumPredictionSeconds,
			PredictionNavigationExtent
			);
		TrackingCoordinator->FilterIndirectSearchCandidates(
			EstimatedPlayerMaximumSpeed,
			MaximumIndirectSearchRadius,
			StoppedMannequinClueRadius,
			EstimatedPlayerClueSightHalfAngle,
			MannequinSightRadius,
			MannequinSightHalfAngle,
			MannequinSightMaximumHeightDifference,
			PredictionNavigationExtent
			);
		TrackingCoordinator->ProcessTertiarySearchResults(
			TertiarySearchResultMatchTolerance,
			TertiarySearchFailureConfidenceMultiplier,
			IndirectSearchRadiusExpansionStep,
			MaximumIndirectSearchExpansionLevel
			);
		TrackingCoordinator->EvaluateIndirectSearchCandidates(
			MaximumPredictionSeconds,
			MaximumIndirectSearchRadius,
			IndirectDistanceScoreWeight,
			IndirectDirectionScoreWeight,
			IndirectClueScoreWeight
			);
		TrackingCoordinator->RefreshTertiaryAssignments(
			TertiaryAssignmentRadius,
			MaximumHeightDifference,
			MaximumTertiaryMannequinCount,
			TertiaryAssignmentLifetime,
			TertiaryAssignmentTargetChangeTolerance
			);
	}
	
	Tier = DetermineChaseTier(*CurrentMannequin);
	CurrentMannequin->SetTrackingTier(Tier);
	
	const bool bUsesTrackingMovement = 
		Tier == ETwoStageMannequinTier::Primary ||
		Tier == ETwoStageMannequinTier::Tertiary;
	
	if (bUsesTrackingMovement)
	{
		if (CurrentMannequin->GetRoamingDistributionAssignment().bHasAssignment)
		{
			CurrentMannequin->ClearRoamingDistributionAssignment();
			Blackboard->ClearValue(TEXT("RoamingLocation"));
			Blackboard->SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
		}
	}
	else
	{
		CurrentMannequin->SetRoamingDistributionPaused(bObservedByPlayerOrHelper, CurrentTime);
	}

	switch (Tier)
	{
	case ETwoStageMannequinTier::Primary:
		{
			// 직접 플레이어를 발견했으므로 이전 3 차 탐색 실패 횟수를 초기화한다.
			CurrentMannequin->ResetTertiarySearchFailureCount();

			// 자신의 관측 정보를 사용한다.
			const FMannequinPlayerObservation& PrimaryObservation = CurrentMannequin->GetPlayerObservation();
			
			FVector TrackingLocation;
	
			if (TryProjectTrackingLocation(PrimaryObservation.LastSeenLocation, TrackingLocation))
			{
				CurrentMannequin->SetPredictedPlayerLocation(TrackingLocation);
				
				ApplyChaseState(*Blackboard, TrackingLocation, Tier, EMannequinTrackingEvidence::DirectObservation);
			}
			else if (Blackboard->IsVectorValueSet(TEXT("TrackingLocation")))
			{
				const FVector ExistingTrackingLocation = Blackboard->GetValueAsVector(TEXT("TrackingLocation"));
				
				ApplyChaseState(*Blackboard, ExistingTrackingLocation, Tier, EMannequinTrackingEvidence::DirectObservation);
			}
			else
			{
				ApplyRoamingState(*Blackboard, *CurrentMannequin);
			}
			
			break;
		}
	
	case ETwoStageMannequinTier::Secondary:
		{
			// 2 차는 플레이어 위치를 직접 추적하지 않고
			// 플레이어 시야로 정지한 간접 단서 역할만 수행한다.
			ApplyStoppedClueState(*Blackboard);
			
			break;
		}
	
	case ETwoStageMannequinTier::Tertiary:
		{
			const UWorld* World = CurrentMannequin->GetWorld();
			const FMannequinTertiaryAssignment& Assignment =
				CurrentMannequin->GetTertiaryAssignment();
			FVector TrackingLocation;
			const bool bHasActiveAssignment =
				IsValid(World) &&
				Assignment.IsActive(World->GetTimeSeconds());

			if (!bHasActiveAssignment)
			{
				ApplyRoamingState(
					*Blackboard,
					*CurrentMannequin
					);

				break;
			}

			// 중앙 관리자가 배정한 목표가 아직 유효하면 해당 위치와 근거를 그대로 사용한다.
			if (TryProjectTrackingLocation(
					Assignment.TargetLocation,
					TrackingLocation
					))
			{
				const double TertiarySearchCurrentTime = World->GetTimeSeconds();
				const double ArrivalRadiusSquared = FMath::Square(
					static_cast<double>(FMath::Max(0.0f, TertiarySearchArrivalRadius))
					);
				const double DistanceToTrackingLocationSquared = FVector::DistSquared(
					CurrentMannequin->GetActorLocation(),
					TrackingLocation
					);
				const FMannequinTertiarySearchState& SearchState =
					CurrentMannequin->GetTertiarySearchState();

				if (DistanceToTrackingLocationSquared <= ArrivalRadiusSquared)
				{
					CurrentMannequin->BeginTertiarySearch(TertiarySearchCurrentTime);

					const FMannequinTertiarySearchState& UpdatedSearchState =
						CurrentMannequin->GetTertiarySearchState();
					const double SafeSearchDuration =
						static_cast<double>(FMath::Max(0.0f, TertiarySearchDuration));

					if (UpdatedSearchState.IsSearchingAssignment(Assignment.AssignmentId) &&
						TertiarySearchCurrentTime - UpdatedSearchState.SearchStartTime >= SafeSearchDuration)
					{
						CurrentMannequin->CompleteTertiarySearch(
							EMannequinTertiarySearchResult::Failed,
							TertiarySearchCurrentTime
							);
						if (IsValid(TrackingCoordinator)) TrackingCoordinator->NotifyTertiarySearchCompleted();
					}
				}
				else if (SearchState.IsSearchingAssignment(Assignment.AssignmentId))
				{
					CurrentMannequin->CancelTertiarySearch();
				}

				ApplyChaseState(
					*Blackboard,
					TrackingLocation,
					Tier,
					Assignment.TrackingEvidence
					);
			}
			else if (Blackboard->IsVectorValueSet(
				TEXT("TrackingLocation")
				))
			{
				const FVector ExistingTrackingLocation =
					Blackboard->GetValueAsVector(
						TEXT("TrackingLocation")
						);
				
				ApplyChaseState(
					*Blackboard,
					ExistingTrackingLocation,
					Tier,
					Assignment.TrackingEvidence
					);
			}
			else
			{
				ApplyRoamingState(
					*Blackboard,
					*CurrentMannequin
					);
			}
			
			break;
		}
	
	case ETwoStageMannequinTier::Roaming:
		{
			// 배정 함수가 만료된 예약을 지울 수 있으므로 호출 전에 저장한다.
			const bool bHadDistributionAssignment = CurrentMannequin->GetRoamingDistributionAssignment().bHasAssignment;
			const bool bDistributionCompleted = bHadDistributionAssignment && Blackboard->GetValueAsBool(TEXT("RoamingSequenceCompleted"));
			
			FVector DistributionLocation;
			
			if (!bObservedByPlayerOrHelper &&
				!bDistributionCompleted &&
				IsValid(TrackingCoordinator) &&
				TrackingCoordinator->TryGetOrAssignRoamingDistributionLocation(
					*CurrentMannequin, Player->GetActorLocation(), DistributionLocation))
			{
				Blackboard->SetValueAsVector(TEXT("RoamingLocation"), DistributionLocation);
				Blackboard->SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
			}
			// 조력자 시야로 멈춘 0 차 마네킹도 예약을 유지
			else if (bHadDistributionAssignment && !bObservedByPlayerOrHelper)
			{
				CurrentMannequin->ClearRoamingDistributionAssignment();
				Blackboard->ClearValue(TEXT("RoamingLocation"));
				Blackboard->SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
			}
			
			// 여기서 ApplyRoamingState()를 그대로 호출하는 이유
			// 해당 함수는 추적 키를 정리한 뒤 유효한 RoamingLocation 이 있으면 그 위치를 그대로 유지한다.
			// 따라서 분산 배정에 성공하면 새 위치를 사용하고, 배정에 실패하면 기존 일반 배회를 이어간다.
			// 분산 배정이 끝났다면 옛 RoamingLocation 을 먼저 지웠기 때문에, 새 일반 배회 위치를 뽑게 된다.
			// Complete Roaming Task 가 완료를 알린 경우에도 별도로 처리하기 때문에 BT 의 도착 판정이 먼저 끝나도 예약을 정리할 수 있게 된다.
			ApplyRoamingState(*Blackboard, *CurrentMannequin);
			break;
		}
	default:
		ApplyRoamingState(*Blackboard, *CurrentMannequin);
		break;
	}
	
	// 정지 중 정보 전달 유지를 위해 위치를 옮긴 상태
	if (bObservedByPlayerOrHelper)
	{
		// 플레이어 또는 조력자 시야에 들어온 즉시 현재 이동 요청을 중단한다.
		AIController->StopMovement();
		// 현재 재생 중인 애니메이션을 현재 프레임에서 그대로 정지한다.
		CurrentMannequin->SetFrozen(true);
		return;
	}
	
	// 플레이어가 마네킹을 보고 있지 않으므로 애니메이션 정지를 해제한다.
	CurrentMannequin->SetFrozen(false);
}

bool UBTService_TwoStageMannequinChase::MayOverlapPlayerViewCone(const FMannequinObservationFrame& ObservationFrame, const UCapsuleComponent& MannequinCapsule, const USkeletalMeshComponent& MannequinMesh, float DetectionMargin) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeBounds);
	
	const FVector CapsuleCenter = MannequinCapsule.GetComponentLocation();
	const double CapsuleHalfHeight = MannequinCapsule.GetScaledCapsuleHalfHeight();
	const double CapsuleRadius = MannequinCapsule.GetScaledCapsuleRadius();
	const double Margin = FMath::Max(0.0, static_cast<double>(DetectionMargin));
	
	// 기존 외곽 판정의 가장 높은 지점과 가장 먼 옆 지점을 포함한다.
	const double CylinderHalfHeight = FMath::Max(CapsuleHalfHeight - CapsuleRadius, 0.0);
	const double GuardRadius = FMath::Sqrt(FMath::Square(CylinderHalfHeight) + FMath::Square(CapsuleRadius + Margin));
	const double CapsuleDetectionRadius = FMath::Max(CapsuleHalfHeight + Margin, GuardRadius);
	
	// 캡슐 밖으로 나온 손과 발도 포함하도록 메시 범위를 합친다.
	const FBoxSphereBounds& MeshBounds = MannequinMesh.GetBounds();
	
	if (MeshBounds.Origin.ContainsNaN() || !FMath::IsFinite(MeshBounds.SphereRadius) || MeshBounds.SphereRadius <= 0.0)
	{
		return true;
	}
	
	const double MeshDetectionRadius = FVector::Distance(CapsuleCenter, MeshBounds.Origin) + MeshBounds.SphereRadius + Margin;
	const double DetectionRadius = FMath::Max(CapsuleDetectionRadius, MeshDetectionRadius);
	const FVector CameraToCenter = CapsuleCenter - ObservationFrame.CameraLocation;
	const double DistanceSquared = CameraToCenter.SizeSquared();
	
	// 카메라가 판정 범위 안에 있으면 기존 세부 검사를 진행한다.
	if (DistanceSquared <= FMath::Square(DetectionRadius))
	{
		return true;
	}
	
	const double Distance = FMath::Sqrt(DistanceSquared);
	
	// 마네킹이 화면에서 차지할 수 있는 최대 각도를 계산한다.
	const double AngularRadius = FMath::Asin(FMath::Clamp(DetectionRadius / Distance, 0.0, 1.0));
	
	const double ExpandedHalfAngle = ObservationFrame.HalfViewAngleRadians + AngularRadius;
	
	// UE_DOUBLE_PI: 배정밀도(double) 원주율 상수 π
	if (ExpandedHalfAngle >= UE_DOUBLE_PI)
	{
		return true;
	}
	
	const double CenterDot = FVector::DotProduct(ObservationFrame.CameraForward, CameraToCenter / Distance);
	
	return CenterDot >= FMath::Cos(ExpandedHalfAngle) - 0.00001;
}

bool UBTService_TwoStageMannequinChase::IsObservedByPlayer(const APlayerCharacter& Player, AMannequinAICharacter& CurrentMannequin, const FMannequinObservationFrame& ObservationFrame) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGaze);
	
	if (!ObservationFrame.bHasValidCamera)
	{
		return false;
	}
	
	const FVector& CameraLocation = ObservationFrame.CameraLocation;
	const FVector& CameraForward = ObservationFrame.CameraForward;
	const float ViewConeMinimumDot = ObservationFrame.ViewConeMinimumDot;

	UCapsuleComponent* MannequinCapsule = CurrentMannequin.GetCapsuleComponent();
	if (!IsValid(MannequinCapsule))
	{
		return false;
	}

	USkeletalMeshComponent* MannequinMesh = CurrentMannequin.GetMesh();
	if (!IsValid(MannequinMesh))
	{
		return false;
	}
	
	const float DetectionMargin = GazeDetectionMargin;
	
	// 시야각에 걸칠 가능성이 있을 때만 몸과 외곡 지점을 검사한다.
	if (!MayOverlapPlayerViewCone(ObservationFrame, *MannequinCapsule, *MannequinMesh, DetectionMargin))
	{
		return false;
	}

	const FVector CapsuleCenter = MannequinCapsule->GetComponentLocation();
	const float HalfHeight = MannequinCapsule->GetScaledCapsuleHalfHeight();
	const float Radius = MannequinCapsule->GetScaledCapsuleRadius();
	const float DetectionRadius = Radius + DetectionMargin;
	const float DetectionHalfHeight = HalfHeight + DetectionMargin;
	
	const FVector Up = MannequinCapsule->GetUpVector();
	const FVector Right = MannequinCapsule->GetRightVector();
	const FVector Forward = MannequinCapsule->GetForwardVector();

	const FName BoneNames[] =
	{
		TEXT("head"),
		TEXT("pelvis"),
		TEXT("hand_l"),
		TEXT("hand_r"),
		TEXT("foot_l"),
		TEXT("foot_r"),
	};
	
	// 몸통이나 외곽에서 마네킹이 보이면 true 로 변경한다.
	// bInScreen 을 위로 옮기는 이유는 몸통 검사 중괄호가 끝난 뒤에도 외곽 검사와 마지막 return bInScreen; 에서 값을 읽어야 하기 때문이다.
	bool bInScreen = false;
	
	{
		// 몸통 검사 지점 생성부터 시선 판정까지의 전체 시간을 측정한다.
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeBody);

		TArray<FVector> Points;
		Points.Add(CapsuleCenter);
		Points.Add(CapsuleCenter - Up);
		Points.Add(CapsuleCenter + Up);
		Points.Add(CapsuleCenter - Right * Radius);
		Points.Add(CapsuleCenter + Right * Radius);
		Points.Add(CapsuleCenter - Forward * Radius);
		Points.Add(CapsuleCenter + Forward * Radius);

		for (const FName& BoneName : BoneNames)
		{
			if (MannequinMesh->GetBoneIndex(BoneName) != INDEX_NONE)
			{
				Points.Add(MannequinMesh->GetBoneLocation(BoneName));
			}
		}
		
		FCollisionQueryParams BodyQueryParams;
		
		// 다른 마네킹은 ReachesMannequin이 지나친다.
		BodyQueryParams.AddIgnoredActor(&Player);

		TArray<FVector, TInlineAllocator<64>> BodyLines;
		for (const FVector& Point : Points)
		{
			const FVector CameraToPoint = (Point - CameraLocation).GetSafeNormal();
			if (CameraToPoint.IsNearlyZero() || FVector::DotProduct(CameraForward, CameraToPoint) < ViewConeMinimumDot)
			{
				continue;
			}

			BodyLines.Add(Point);
		}
		
		// 몸통 트레이스: 한 줄이라도 마네킹에 닿으면 보인다.
		bInScreen = ProjectMannequinSight::AnyLine(BodyLines, [&](const FVector& Point)
		{
			// 실제로 실행한 몸통 트레이스의 시간과 호출 횟수를 측정한다.
			TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeBodyTrace);
			return ProjectMannequinSight::ReachesMannequin(*GetWorld(), CameraLocation, Point, CurrentMannequin, BodyQueryParams);
		});
	}	// 몸통 검사 시간 측정 종료

	if (!bInScreen)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeGuard);
		
		TArray<FVector> GuardPoints;
		const FVector GuardDirections[] =
		{
			Right, -Right, Forward, -Forward,
			(Right + Forward).GetSafeNormal(),
			(Right - Forward).GetSafeNormal(),
			(-Right + Forward).GetSafeNormal(),
			(-Right - Forward).GetSafeNormal()
		};
		const float CylinderHalfHeight = FMath::Max(HalfHeight - Radius, 0.0f);
		const float GuardHeights[] = { -CylinderHalfHeight, 0.0f, CylinderHalfHeight };

		for (const float Height : GuardHeights)
		{
			for (const FVector& Direction : GuardDirections)
			{
				GuardPoints.Add(CapsuleCenter + Up * Height + Direction * DetectionRadius);
			}
		}

		GuardPoints.Add(CapsuleCenter + Up * DetectionHalfHeight);
		GuardPoints.Add(CapsuleCenter - Up * DetectionHalfHeight);

		for (const FName& BoneName : BoneNames)
		{
			if (MannequinMesh->GetBoneIndex(BoneName) != INDEX_NONE)
			{
				const FVector BoneLocation = MannequinMesh->GetBoneLocation(BoneName);
				GuardPoints.Add(BoneLocation + Right * DetectionMargin);
				GuardPoints.Add(BoneLocation - Right * DetectionMargin);
				GuardPoints.Add(BoneLocation + Forward * DetectionMargin);
				GuardPoints.Add(BoneLocation - Forward * DetectionMargin);
			}
		}
		
		FCollisionQueryParams GuardQueryParams;
		
		// 마네킹은 TracePastMannequins가 모두 지나친다.
		GuardQueryParams.AddIgnoredActor(&Player);

		TArray<FVector, TInlineAllocator<64>> GuardLines;
		
#if COUNTERSTRACE_ENABLED
		// 시야각 검사 전의 후보 번호를 GuardLines와 같은 순서로 저장한다.
		TArray<int32, TInlineAllocator<64>> GuardPointNumbers;

		// 현재 마네킹의 외곽 검사에서 실제로 실행한 트레이스 횟수
		int32 GuardTraceCount = 0;
		
		// 첫 외곽 트레이스가 1층 프레임에 맞았을 때만 후속 검사 결과를 기록한다.
		bool bFirstGuardHitFirstFloorFrame = false;
		
		// 외곽 검사 한 건마다 초기화한다.
		// 이전 마네킹이나 이전 프레임의 결과를 재사용하지 않는다.
		bool bFirstGuardHitShutter = false;
		bool bShutterBoxReady = false;
		bool bShutterTested = false;
		bool bPredictedShutterBlocked = false;
		bool bAllHitSameShutterMesh = false;

		// 후속 트레이스가 같은 셔터에 맞았는지 식별 정보만 비교한다.
		TWeakObjectPtr<UPrimitiveComponent> FirstShutterMesh;
		
		// 첫 충돌 결과의 면 번호가 캐시에 존재하는지 확인한다.
		bool bFirstFloorFaceFound = false;
#endif

		for (int32 GuardPointIndex = 0; GuardPointIndex < GuardPoints.Num(); ++GuardPointIndex)
		{
			const FVector& GuardPoint = GuardPoints[GuardPointIndex];

			const FVector CameraToGuardPoint =
				(GuardPoint - CameraLocation).GetSafeNormal();

			if (CameraToGuardPoint.IsNearlyZero() ||
				FVector::DotProduct(CameraForward, CameraToGuardPoint) < ViewConeMinimumDot)
			{
				continue;
			}

			GuardLines.Add(GuardPoint);

#if COUNTERSTRACE_ENABLED
			// 후보 번호는 1부터 시작한다. 0은 보이는 지점이 없을 때 사용한다.
			GuardPointNumbers.Add(GuardPointIndex + 1);
#endif
		}

		// 첫 번째 트레이스를 제외하고 남은 실제 후보 수
		const int32 RemainingGuardCount = FMath::Max(GuardLines.Num() - 1, 0);
		
		// 0: 조건 미충족, 1: 미지원, 2: 일부 가림, 3: 일치, 4: 오판, 5: 생략
		int32 GuardOcclusionResult = 0;
		
		// 사전 판정이 성공했을 때 줄일 수 있는 트레이스 수
		int32 SavedGuardTraceCount = 0;
		
		// 후보가 충분하고 1층 충돌면을 사용할 수 있을 때만 면 번호를 요청한다.
		const bool bCanTestFirstFloor =
			ObservationFrame.GuardOcclusionMode > 0 &&
			ObservationFrame.FirstFloorCollision.IsValid() &&
			RemainingGuardCount >= 8;

		// 첫 충돌면으로 모든 외곽 지점이 가려졌다고 예측했는지 저장한다.
		bool bPredictedFirstFloorBlocked = false;
		
		for (int32 LineIndex = 0; LineIndex < GuardLines.Num(); ++LineIndex)
		{
			const FVector& GuardPoint = GuardLines[LineIndex];
		
#if COUNTERSTRACE_ENABLED
			// 실제로 트레이스를 호출할 때만 횟수를 늘린다.
			++GuardTraceCount;
#endif
			
			// 첫 번째 충돌에서만 면 번호를 요청하고 후속 질의는 기존 설정을 사용한다.
			GuardQueryParams.bReturnFaceIndex = LineIndex == 0 && bCanTestFirstFloor;
		
			FHitResult GuardHit;
			bool bGuardBlocked = false;
			
			{
				// 사전 가림 계산을 제외한 실제 충돌 질의 시간만 충돌한다.
				TRACE_CPUPROFILER_EVENT_SCOPE(ProjectAI_PlayerGazeGuardTrace);
				
				bGuardBlocked = ProjectMannequinSight::TracePastMannequins(
						*GetWorld(),
						GuardHit,
						CameraLocation,
						GuardPoint,
						GuardQueryParams
						);
			}
			
#if COUNTERSTRACE_ENABLED
			if (ObservationFrame.GuardOcclusionMode == 1)
			{
				if (LineIndex == 0)
				{
					// 기존 1 층 첫 적중 계측은 셔터 검증과 함께 유지한다.
					bFirstGuardHitFirstFloorFrame = RecordFirstGuardHit(
						ObservationFrame,
						GuardHit,
						bGuardBlocked
					);
				}
				else if (bFirstGuardHitShutter && bAllHitSameShutterMesh)
				{
					// 첫 셔터와 다른 충돌체에 맞거나 빈 공간이 보이면
					// 같은 셔터 한 장이 모든 선을 막은 사례에서 제외한다.
					bAllHitSameShutterMesh =
						bGuardBlocked &&
						FirstShutterMesh.HasSameIndexAndSerialNumber(GuardHit.Component);
				}
			}
			
#endif
			
			// 첫 외곽 선이 막혔을 때만 해당 컴포넌트의 셔터 박스를 찾는다.
			// 셔터를 끈 모드 2 에서는 목록이 비어 있어 조회와 예측을 건너뛴다.
			if (LineIndex == 0 && bGuardBlocked &&
				ObservationFrame.ShutterGuardBoxes.IsValid())
			{
				const FMannequinGuardBlocker* ShutterBox =
					ObservationFrame.ShutterGuardBoxes->Find(GuardHit.Component);

				if (ShutterBox != nullptr)
				{
					// 박스가 지원되지 않거나 초기 관통 상태라면 실제 검사를 계속한다.
					const bool bBoxReady =
						ShutterBox->HalfExtent.GetMin() > 0.0 &&
						!ShutterBox->HalfExtent.ContainsNaN() &&
						ShutterBox->BoxToWorld.IsValid();

					const bool bCanTestShutter =
						bBoxReady &&
						GuardHit.IsValidBlockingHit() &&
						RemainingGuardCount >= 8;

#if COUNTERSTRACE_ENABLED
					if (ObservationFrame.GuardOcclusionMode == 1)
					{
						// 후속 후보가 적어 예측을 시도하지 않은 사례도 기록한다.
						bFirstGuardHitShutter = true;
						FirstShutterMesh = GuardHit.Component;
						bAllHitSameShutterMesh = true;
						bShutterBoxReady = bBoxReady;
						bShutterTested = bCanTestShutter;
					}
#endif

					if (bCanTestShutter)
					{
						// 첫 선은 이미 실행했다. 남은 후보만 같은 셔터 박스로 검사한다.
						const TConstArrayView<FVector> ShutterRemainingLines(
							GuardLines.GetData() + 1,
							RemainingGuardCount
						);

						const bool bShutterBlocksAll = PredictShutterGuardOcclusion(
							*ShutterBox,
							CameraLocation,
							ShutterRemainingLines
						);

#if COUNTERSTRACE_ENABLED
						if (ObservationFrame.GuardOcclusionMode == 1)
						{
							// 비교 모드는 예측을 기록한 뒤 실제로 보이는 지점이 있는지 확인한다.
							bPredictedShutterBlocked = bShutterBlocksAll;
						}
#endif

						// 첫 선은 셔터에 막혔고 남은 모든 선도 같은 박스 내부를 통과한다.
						// 현재 마네킹의 외곽 검사만 종료하고 기존 시선 판정을 유지한다.
						if (ObservationFrame.GuardOcclusionMode == 2 && ObservationFrame.bSkipShutterGuardTraces && bShutterBlocksAll)
						{
#if COUNTERSTRACE_ENABLED
							// 첫 선은 실행했으므로 아직 호출하지 않은 후보만 기록한다.
							RecordShutterGuardSkip(RemainingGuardCount);
#endif

							// 계측을 꺼도 실제 트레이스 생략은 동작한다.
							break;
						}
					}
				}
			}
			
			// 한 곳이라도 보이면 기존과 같이 즉시 정지 판정한다.
			if (!bGuardBlocked)
			{
				bInScreen = true;
				break;
			}
			
			// 첫 번째 충돌만 재사용한다. 후보가 적으면 기존 검사가 더 유리할 수 있다.
			if (LineIndex != 0 || ObservationFrame.GuardOcclusionMode == 0 || RemainingGuardCount < 8)
			{
				continue;
			}

			// 이미 트레이스를 실행한 첫 번째 지점은 제외한다.
			const TConstArrayView<FVector> RemainingLines(
				GuardLines.GetData() + 1,
				RemainingGuardCount
				);

			// 1층 프레임은 기존 단순 박스 목록과 별개로 검사한다.
			if (bCanTestFirstFloor &&
				ObservationFrame.FirstFloorCollision->Component.HasSameIndexAndSerialNumber(
					GuardHit.Component
					))
			{
#if COUNTERSTRACE_ENABLED
				// 면 번호를 얻지 못한 사례와 실제 기하 판정 실패를 구분한다.
				if (ObservationFrame.GuardOcclusionMode == 1)
				{
					bFirstFloorFaceFound =
						GuardHit.FaceIndex >= 0 &&
						ObservationFrame.FirstFloorCollision->Faces.Contains(GuardHit.FaceIndex);
				}
#endif
				bPredictedFirstFloorBlocked = AreFirstFloorGuardLinesBlocked(
					ObservationFrame,
					GuardHit,
					RemainingLines
					);

				// 비교 모드에서는 기존 검사 결과를 끝까지 확인한다.
				GuardOcclusionResult = bPredictedFirstFloorBlocked ? 3 : 2;
				SavedGuardTraceCount = bPredictedFirstFloorBlocked ? RemainingGuardCount : 0;
				
				// 실제 생략 모드에서만 남은 외곽 충돌 질의를 중단한다.
				if (ObservationFrame.GuardOcclusionMode == 2 && bPredictedFirstFloorBlocked)
				{
					// 몸통과 첫 외곽 지점이 이미 가려졌으므로 현재 시선 판정을 유지한다.
					GuardOcclusionResult = 5;
					break;
				}
				
				continue;
			}

			// 기존 박스 가림 판정은 다른 충돌체에 그대로 사용한다.
			if (!GuardHit.IsValidBlockingHit() || !ObservationFrame.GuardBlockers.IsValid() || !ObservationFrame.GuardBlockers->Contains(GuardHit.Component))
			{
				GuardOcclusionResult = 1;
				continue;
			}

			if (!AreRemainingGuardLinesBlocked(ObservationFrame, GuardHit, RemainingLines))
			{
				GuardOcclusionResult = 2;
				continue;
			}

			GuardOcclusionResult = 3;
			SavedGuardTraceCount = RemainingGuardCount;
		}

#if COUNTERSTRACE_ENABLED
		if (ObservationFrame.GuardOcclusionMode == 1)
		{
			// 가려졌다고 예측했지만 기존 판정에서는 보였다면 오판으로 기록한다.
			if (GuardOcclusionResult == 3 && bInScreen)
			{
				GuardOcclusionResult = 4;
				SavedGuardTraceCount = 0;
			}
			
			RecordGuardOcclusion(GuardOcclusionResult, SavedGuardTraceCount);
			
			// 첫 외곽 선이 셔터 판에 맞은 검사만 한 건 기록한다.
			if (bFirstGuardHitShutter)
			{
				// 모든 후보에 실제로 선을 쐈고 보이는 곳이 없어야 전체 가림이다.
				// 마지막 후보에서 보인 경우까지 구분하기 위해 bInScreen 도 확인한다.
				const bool bActuallyShutterBlocked =
					!bInScreen &&
					GuardTraceCount == GuardLines.Num();

				// 첫 선은 어떤 물체가 가렸는지 확인할 때 반드시 실행한다.
				// 보이는 곳을 발견해 일찍 끝난 경우에는 실제 호출한 수만 센다.
				const int32 ShutterFollowUpCount = GuardTraceCount - 1;

				RecordShutterGuardComparison(
					bShutterBoxReady,
					bShutterTested,
					bPredictedShutterBlocked,
					bActuallyShutterBlocked,
					bInScreen,
					bAllHitSameShutterMesh,
					ShutterFollowUpCount
					);
			}
			
			// 첫 외곽 트레이스가 1층 프레임에 맞은 검사만 집계한다.
			if (bFirstGuardHitFirstFloorFrame)
			{
				// 모든 후보를 실제로 검사했고 한 곳도 보이지 않았는지 확인한다.
				const bool bAllGuardLinesBlocked =
					!bInScreen &&
					GuardTraceCount == GuardLines.Num();

				// 첫 번째 트레이스를 제외하고 실제로 실행한 횟수만 계산한다.
				const int32 FollowUpTraceCount = GuardTraceCount - 1;

				RecordFirstFloorGuardResult(
					bAllGuardLinesBlocked,
					FollowUpTraceCount
					);
				
				// 기존 검사를 끝까지 수행한 결과와 사전 판정을 비교한다.
				RecordFirstFloorOcclusion(
					false,
					bFirstFloorFaceFound,
					bPredictedFirstFloorBlocked,
					bAllGuardLinesBlocked,
					FollowUpTraceCount
					);
			}
		}
		else if (ObservationFrame.GuardOcclusionMode == 2 && bPredictedFirstFloorBlocked && GuardOcclusionResult == 5)
		{
			// 실제로 반복문을 종료한 경우에만 남아 있던 트레이스 수를 기록한다.
			RecordFirstFloorOcclusion(
				true,
				true,
				true,
				false,
				SavedGuardTraceCount
				);
		}
		
#endif

#if COUNTERSTRACE_ENABLED
		// 처음 보인 지점에서 검사가 끝나므로 마지막 호출의 후보 번호를 가져온다.
		const int32 FirstVisibleGuardPoint =
			bInScreen && GuardTraceCount > 0
				? GuardPointNumbers[GuardTraceCount - 1]
				: 0;

		// 외곽 검사를 한 번 마칠 때마다 결과를 한 건 기록한다.
		RecordGuardObservation(
			GuardLines.Num(),
			GuardTraceCount,
			FirstVisibleGuardPoint
			);
#endif
	}
	
	return bInScreen;
}

bool UBTService_TwoStageMannequinChase::CanMannequinSeePlayer(const AMannequinAICharacter& CurrentMannequin, const APlayerCharacter& Player) const
{
	UWorld* World = GetWorld();
	// 1. World가 유효한가?
	if (!IsValid(World))
	{
		return false;
	}
	
	const FVector MannequinLocation = CurrentMannequin.GetActorLocation();
	const FVector PlayerLocation = Player.GetActorLocation();
	const float HeightDifference = FMath::Abs(MannequinLocation.Z - PlayerLocation.Z);
	
	// 2. 플레이어와 높이 차이가 너무 큰가?
	if (HeightDifference > MannequinSightMaximumHeightDifference)
	{
		return false;
	}
	
	const FVector MannequinToPlayer = PlayerLocation - MannequinLocation;
	const double SightRadiusSquared = FMath::Square(static_cast<double>(MannequinSightRadius));
	
	// 3. 거리가 너무 먼가?
	if (MannequinToPlayer.SizeSquared2D() > SightRadiusSquared)
	{
		return false;
	}
	
	const FVector MannequinForward = CurrentMannequin.GetActorForwardVector().GetSafeNormal2D();
	const FVector DirectionToPlayer = MannequinToPlayer.GetSafeNormal2D();
	
	// 4. 플레이어가 마네킹 정면 시야각 안에 있는가?
	if (!DirectionToPlayer.IsNearlyZero())
	{
		const float SightMinimumDot = FMath::Cos(FMath::DegreesToRadians(MannequinSightHalfAngle));
		const float SightDirectionDot = FVector::DotProduct(MannequinForward, DirectionToPlayer);
		
		// 플레이어가 마네킹 정면 시야각 안에 있는지 검사한다.
		if (SightDirectionDot < SightMinimumDot)
		{
			return false;
		}
	}
	
	FVector TraceStart = MannequinLocation;
	
	const USkeletalMeshComponent* MannequinMesh = CurrentMannequin.GetMesh();
	if (IsValid(MannequinMesh) && MannequinMesh->GetBoneIndex(TEXT("head")) != INDEX_NONE)
	{
		TraceStart = MannequinMesh->GetBoneLocation(TEXT("head"));
	}

	FVector TraceEnd = PlayerLocation;
	
	const UCapsuleComponent* PlayerCapsule = Player.GetCapsuleComponent();
	if (IsValid(PlayerCapsule))
	{
		TraceEnd = PlayerCapsule->GetComponentLocation();
	}
	
	FHitResult HitResult;
	FCollisionQueryParams QueryParams;
	
	// 현재 마네킹은 충돌을 무시하도록 한다.
	QueryParams.AddIgnoredActor(&CurrentMannequin);
	
	// 다른 마네킹은 시야 장애물로 처리하지 않는다.
	const bool bHit = ProjectMannequinSight::TracePastMannequins(*World, HitResult, TraceStart, TraceEnd, QueryParams);
	
	// 5. 머리에서 플레이어까지 Line Trace가 도달하는가?
	return bHit && HitResult.GetActor() == &Player;
}

ETwoStageMannequinTier UBTService_TwoStageMannequinChase::DetermineChaseTier(const AMannequinAICharacter& CurrentMannequin) const
{
	const FMannequinPlayerObservation& CurrentObservation = CurrentMannequin.GetPlayerObservation();
	
	// 현재 플레이어를 직접 볼 수 있으면 1 차다.
	// 플레이어가 동시에 이 마네킹을 보고 있어도 1 차가 우선한다.
	if (CurrentObservation.bDirectlyVisible)
	{
		return ETwoStageMannequinTier::Primary;
	}
	
	// 플레이어를 직접 보지 못하고 플레이어 시야로 정지했다면 2 차다.
	if (CurrentMannequin.IsObservedByPlayer())
	{
		return ETwoStageMannequinTier::Secondary;
	}
	
	const UWorld* World = CurrentMannequin.GetWorld();

	// 직접 관측자나 정지 단서가 아니면서 중앙 관리자의 유효한 배정을 받았다면 3 차다.
	if (IsValid(World) &&
		CurrentMannequin.HasActiveTertiaryAssignment(World->GetTimeSeconds()))
	{
		return ETwoStageMannequinTier::Tertiary;
	}
	
	return ETwoStageMannequinTier::Roaming;
}

void UBTService_TwoStageMannequinChase::ApplyChaseState(UBlackboardComponent& Blackboard, const FVector& TrackingLocation, ETwoStageMannequinTier Tier, EMannequinTrackingEvidence TrackingEvidence)
{
	Blackboard.ClearValue(TEXT("TargetActor"));
	
	const FVector StableTrackingLocation = StabilizeTrackingLocation(TrackingLocation, TrackingEvidence);
	Blackboard.SetValueAsVector(TEXT("TrackingLocation"), StableTrackingLocation);
	
	Blackboard.ClearValue(TEXT("RoamingLocation"));
	
	Blackboard.SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
	Blackboard.SetValueAsInt(TEXT("ChaseTier"), static_cast<int32>(Tier));
	Blackboard.SetValueAsInt(TEXT("TrackingEvidence"), static_cast<int32>(TrackingEvidence));
}

void UBTService_TwoStageMannequinChase::ApplyStoppedClueState(UBlackboardComponent& Blackboard)
{
	ResetTrackingLocationStabilization();
	
	// 2 차는 직접 수색하지 않으므로 추적 목표와 배회 목표를 제거한다.
	Blackboard.ClearValue(TEXT("TargetActor"));
	Blackboard.ClearValue(TEXT("TrackingLocation"));
	Blackboard.ClearValue(TEXT("RoamingLocation"));
	
	Blackboard.SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
	Blackboard.SetValueAsInt(
		TEXT("ChaseTier"),
		static_cast<int32>(ETwoStageMannequinTier::Secondary)
		);
	Blackboard.SetValueAsInt(
		TEXT("TrackingEvidence"),
		static_cast<int32>(EMannequinTrackingEvidence::StoppedMannequinClue)
		);
}

bool UBTService_TwoStageMannequinChase::TryFindRoamingLocation(const AMannequinAICharacter& CurrentMannequin, FVector& OutLocation) const
{
	UWorld* World = GetWorld();

	if (!IsValid(World))
	{
		return false;
	}

	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);

	if (!IsValid(NavigationSystem))
	{
		return false;
	}

	FNavLocation RandomLocation;

	const bool bFoundLocation = NavigationSystem->GetRandomReachablePointInRadius(CurrentMannequin.GetActorLocation(), RoamingSearchRadius, RandomLocation);

	if (!bFoundLocation)
	{
		return false;
	}

	OutLocation = RandomLocation.Location;
	
	return true;
}

void UBTService_TwoStageMannequinChase::ApplyRoamingState(UBlackboardComponent& Blackboard, AMannequinAICharacter& CurrentMannequin)
{
	// 캐시 초기화
	ResetTrackingLocationStabilization();
	
	Blackboard.ClearValue(TEXT("TargetActor"));
	Blackboard.ClearValue(TEXT("TrackingLocation"));

	Blackboard.SetValueAsInt(TEXT("ChaseTier"), static_cast<int32>(ETwoStageMannequinTier::Roaming));

	Blackboard.SetValueAsInt(TEXT("TrackingEvidence"), static_cast<int32>(EMannequinTrackingEvidence::None));

	// 기존 배회 목적지가 있고 아직 배회를 완료하지 않았다면 그 목적지를 계속 사용한다.
	const bool bHasRoamingLocation = Blackboard.IsVectorValueSet(TEXT("RoamingLocation"));

	const bool bRoamingCompleted = Blackboard.GetValueAsBool(TEXT("RoamingSequenceCompleted"));

	if (bHasRoamingLocation && !bRoamingCompleted)
	{
		return;
	}

	FVector NewRoamingLocation;

	if (TryFindRoamingLocation(CurrentMannequin, NewRoamingLocation))
	{
		Blackboard.SetValueAsVector(TEXT("RoamingLocation"), NewRoamingLocation);
		Blackboard.SetValueAsBool(TEXT("RoamingSequenceCompleted"), false);
	}
	else
	{
		Blackboard.ClearValue(TEXT("RoamingLocation"));
	}
}

bool UBTService_TwoStageMannequinChase::TryProjectTrackingLocation(const FVector& CandidateLocation, FVector& OutTrackingLocation) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	
	UNavigationSystemV1* NavigationSystem = UNavigationSystemV1::GetCurrent(World);
	if (!IsValid(NavigationSystem))
	{
		return false;
	}
	
	FNavLocation NavigationLocation;
	
	const bool bProjectedToNavigation = NavigationSystem->ProjectPointToNavigation(CandidateLocation, NavigationLocation, PredictionNavigationExtent);
	if (!bProjectedToNavigation)
	{
		return false;
	}
	
	OutTrackingLocation = NavigationLocation.Location;
	
	return true;
}

FVector UBTService_TwoStageMannequinChase::StabilizeTrackingLocation(const FVector& NewTrackingLocation, EMannequinTrackingEvidence TrackingEvidence)
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return NewTrackingLocation;
	}

	const double CurrentTime = World->GetTimeSeconds();
	
	// 직접 관측 정보는 즉시 반영한다.
	if (TrackingEvidence == EMannequinTrackingEvidence::DirectObservation)
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
		bHasStabilizedTrackingLocation = true;
		StabilizedTrackingEvidence = TrackingEvidence;
		
		return StabilizedTrackingLocation;
	}
	
	// 저장된 목표가 없다면 첫 목표를 바로 사용한다.
	if (!bHasStabilizedTrackingLocation)
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
		bHasStabilizedTrackingLocation = true;
		StabilizedTrackingEvidence = TrackingEvidence;
		
		return StabilizedTrackingLocation;
	}
	
	// 사용하는 정보 종류가 바뀌면 즉시 목표를 갱신한다.
	if (StabilizedTrackingEvidence != TrackingEvidence)
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
		StabilizedTrackingEvidence = TrackingEvidence;
		
		return StabilizedTrackingLocation;
	}
	
	const double TrackingLocationDistanceSquared = FVector::DistSquared2D(StabilizedTrackingLocation, NewTrackingLocation);
	const double MinimumChangeSquared = FMath::Square(static_cast<double>(MinimumTrackingLocationChange));
	const double ImmediateChangeSquared = FMath::Square(static_cast<double>(ImmediateTrackingLocationChange));
	
	// 변화량이 아주 작다면 기존 목표를 유지한다.
	if (TrackingLocationDistanceSquared <= MinimumChangeSquared)
	{
		return StabilizedTrackingLocation;
	}
	
	const double TimeSinceTrackingLocationChange = CurrentTime - LastTrackingLocationChangeTime;
	
	// 큰 변화거나 최소 유지 시간이 지났으면 새 목표를 사용한다.
	if (TrackingLocationDistanceSquared >= ImmediateChangeSquared || TimeSinceTrackingLocationChange >= static_cast<double>(MinimumTrackingLocationHoldTime))
	{
		StabilizedTrackingLocation = NewTrackingLocation;
		LastTrackingLocationChangeTime = CurrentTime;
	}
	
	return StabilizedTrackingLocation;
}

void UBTService_TwoStageMannequinChase::ResetTrackingLocationStabilization()
{
	StabilizedTrackingLocation = FVector::ZeroVector;
	LastTrackingLocationChangeTime = -1.0;
	bHasStabilizedTrackingLocation = false;
	StabilizedTrackingEvidence = EMannequinTrackingEvidence::None;
}