// File: Source/ProjectProject01/Private/ProjectShutterNavLatencyTest.cpp
// Target: ProjectDFSDEditor Development Win64 (run in a -game process on the MultiplayTest map, see Tools/ProjectProject01SmokeTest/RunShutterNavLatency.ps1)
// 2026-12-23 performance check: how long after a working fire shutter is lowered or raised does the navmesh under it change,
// does a fresh mannequin path query see the change, and does an existing mannequin path get invalidated and re-planned.
// Only shutters in the layout (role other than None) are used; each is set to a working, open shutter first.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FireShutterActor.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "ProjectShutterNavigation.h"
#include "UObject/UnrealType.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectShutterNavLatencyTest, "ProjectProject01.Navigation.ShutterNavLatency",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

void FProjectShutterNavLatencyTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ProjectShutterNavLatency")))
	{
		Names.Add(TEXT("LowerAndRaise"));
		Parameters.Add(TEXT("LowerAndRaise"));
	}
}

namespace ProjectShutterNavLatency
{
	uint8 LayoutRole(const AFireShutterActor* Shutter)
	{
		const FEnumProperty* Property = FindFProperty<FEnumProperty>(AFireShutterActor::StaticClass(), TEXT("LayoutRole"));
		return Property ? static_cast<uint8>(Property->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Shutter))) : 0;
	}

	/** True if any navmesh polygon in a grid across the shutter's doorway carries the lowered-shutter area. */
	bool DoorAreaAt(const ARecastNavMesh& Nav, const AFireShutterActor& Shutter, const FVector& Center)
	{
		// The actor origin is not always the middle of the panel (probe 12-23: three of eight shutters missed with one point).
		const FVector Forward = Shutter.GetActorForwardVector().GetSafeNormal2D(), Right = Shutter.GetActorRightVector().GetSafeNormal2D();
		const double Half = 150.0 * FMath::Abs(Shutter.GetActorScale3D().Y);
		for (double Along = -40.0; Along <= 40.0; Along += 20.0)
			for (double Across = -Half; Across <= Half; Across += Half / 4.0)
			{
				const NavNodeRef Poly = Nav.FindNearestPoly(Center + Forward * Along + Right * Across, FVector(5.0, 5.0, 150.0));
				if (Poly && Nav.GetAreaClass(static_cast<int32>(Nav.GetPolyAreaID(Poly))) == UNavArea_ProjectShutterDoor::StaticClass()) return true;
			}
		return false;
	}

	/** Full path length, or -1 when there is no full path. */
	float PathLength(UNavigationSystemV1& NavSys, const ARecastNavMesh& Nav, const FVector& From, const FVector& To,
		TSubclassOf<UNavigationQueryFilter> Filter, FNavPathSharedPtr* OutPath = nullptr)
	{
		FPathFindingQuery Query(nullptr, Nav, From, To, UNavigationQueryFilter::GetQueryFilter(Nav, nullptr, Filter));
		Query.SetAllowPartialPaths(false);
		const FPathFindingResult Result = NavSys.FindPathSync(Query);
		const bool bFull = Result.IsSuccessful() && Result.Path.IsValid() && !Result.IsPartial();
		if (OutPath) *OutPath = bFull ? Result.Path : nullptr;
		return bFull ? static_cast<float>(Result.Path->GetLength()) : -1.f;
	}
}

bool FProjectShutterNavLatencyTest::RunTest(const FString&)
{
	using namespace ProjectShutterNavLatency;
	struct FCase { TWeakObjectPtr<AFireShutterActor> Shutter; FVector From, To, Center; float OpenLength = -1.f; };
	struct FCycle
	{
		bool bLowering = true;
		double StartedAt = 0;
		uint64 StartFrame = 0;
		double AreaMs = -1, QueryMs = -1, InvalidMs = -1, UpdateMs = -1;
		int32 AreaFrames = -1, QueryFrames = -1;
		FString UpdateEvent = TEXT("none");
		float LengthBefore = -1.f, LengthAfter = -1.f, ObservedBefore = -1.f, ObservedAfter = -1.f;
		FNavPathSharedPtr Observed;
		FDelegateHandle Handle;
	};
	struct FState
	{
		int32 Step = 0; // 0 world, 1 settle after layout, 2 choose, 3 settle before a cycle, 4 measuring, 5 done
		TArray<FCase> Candidates, Cases;
		int32 CaseIndex = 0, Repetition = 0, QuietFrames = 0;
		double QuietSince = 0, FrameMsSum = 0;
		int64 FrameCount = 0;
		double LastFrameAt = 0;
		FCycle Cycle;
		int32 Failures = 0, Measured = 0;
	};
	int32 Repetitions = 3, MaxCases = 8;
	FParse::Value(FCommandLine::Get(), TEXT("ProjectShutterNavLatencyRepeats="), Repetitions);
	FParse::Value(FCommandLine::Get(), TEXT("ProjectShutterNavLatencyCases="), MaxCases);
	Repetitions = FMath::Clamp(Repetitions, 1, 10);
	MaxCases = FMath::Clamp(MaxCases, 1, 20);
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 120.0 + MaxCases * Repetitions * 2 * 12.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, Repetitions, MaxCases]()
	{
		FState& S = State.Get();
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Shutter nav latency timed out at step %d case %d"), S.Step, S.CaseIndex));
			return true;
		}
		UWorld* World = GEngine ? GEngine->GetCurrentPlayWorld() : nullptr;
		if (!World || !World->HasBegunPlay() || !World->GetMapName().EndsWith(TEXT("MultiplayTest"))) return false;
		UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		ARecastNavMesh* Nav = NavSys ? Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
		if (!Nav || World->GetTimeSeconds() < 2.0) return false;
		const double Now = FPlatformTime::Seconds();
		if (S.LastFrameAt > 0) { S.FrameMsSum += (Now - S.LastFrameAt) * 1000.0; ++S.FrameCount; }
		S.LastFrameAt = Now;
		const bool bBuilding = NavSys->IsNavigationBuildInProgress();
		S.QuietFrames = bBuilding ? 0 : S.QuietFrames + 1;
		const auto Settled = [&S, Now]() { return S.QuietFrames >= 10 && Now - S.QuietSince >= 0.5; };
		const TSubclassOf<UNavigationQueryFilter> MannequinFilter = UProjectMannequinNavFilter::StaticClass();

		switch (S.Step)
		{
		case 0:
		{
			AddInfo(FString::Printf(TEXT("[ShutterNav] RuntimeGeneration=%d NetMode=%d"), static_cast<int32>(Nav->GetRuntimeGenerationMode()), static_cast<int32>(World->GetNetMode())));
			if (Nav->GetRuntimeGenerationMode() == ERuntimeGenerationType::Static)
			{
				AddError(TEXT("The MultiplayTest navmesh is static, so shutters cannot change it at runtime"));
				return true;
			}
			int32 Layout = 0;
			for (TActorIterator<AFireShutterActor> It(World); It; ++It)
			{
				if (LayoutRole(*It) == 0) continue;
				++Layout;
				const FVector Center = It->GetActorLocation(), Forward = It->GetActorForwardVector().GetSafeNormal2D();
				FNavLocation C, A, B;
				const FVector Extent(50.0, 50.0, 300.0);
				if (!NavSys->ProjectPointToNavigation(Center, C, Extent, Nav) ||
					!NavSys->ProjectPointToNavigation(Center + Forward * 250.0, A, Extent, Nav) ||
					!NavSys->ProjectPointToNavigation(Center - Forward * 250.0, B, Extent, Nav)) continue;
				It->ApplyLayout(EProjectShutterLayoutState::Operable, true);
				S.Candidates.Add({ *It, A.Location, B.Location, C.Location, -1.f });
				if (S.Candidates.Num() >= MaxCases * 3) break;
			}
			AddInfo(FString::Printf(TEXT("[ShutterNav] LayoutShutters=%d Candidates=%d"), Layout, S.Candidates.Num()));
			S.QuietSince = Now;
			S.Step = 1;
			return false;
		}
		case 1:
			if (!Settled()) return false;
			S.Step = 2;
			return false;
		case 2:
		{
			for (FCase& Case : S.Candidates)
			{
				if (!Case.Shutter.IsValid() || S.Cases.Num() >= MaxCases) continue;
				const float Direct = PathLength(*NavSys, *Nav, Case.From, Case.To, nullptr);
				const float Mannequin = PathLength(*NavSys, *Nav, Case.From, Case.To, MannequinFilter);
				// Keep shutters that a short, direct path crosses while the shutter is up.
				if (Direct > 0.f && Direct < 700.f && FMath::Abs(Mannequin - Direct) < 1.f && !DoorAreaAt(*Nav, *Case.Shutter, Case.Center))
				{
					Case.OpenLength = Direct;
					S.Cases.Add(Case);
				}
			}
			AddInfo(FString::Printf(TEXT("[ShutterNav] Cases=%d"), S.Cases.Num()));
			if (!TestTrue(TEXT("At least three layout shutters lie on a short direct path"), S.Cases.Num() >= 3)) return true;
			S.QuietSince = Now;
			S.Step = 3;
			return false;
		}
		case 3:
		{
			if (!Settled()) return false;
			if (S.CaseIndex >= S.Cases.Num()) { S.Step = 5; return false; }
			FCase& Case = S.Cases[S.CaseIndex];
			AFireShutterActor* Shutter = Case.Shutter.Get();
			if (!Shutter) { AddError(TEXT("A measured shutter was destroyed")); return true; }
			FCycle& C = S.Cycle;
			C = FCycle();
			C.bLowering = !Shutter->IsHeadingDown();
			C.LengthBefore = PathLength(*NavSys, *Nav, Case.From, Case.To, MannequinFilter, &C.Observed);
			C.ObservedBefore = C.LengthBefore;
			if (C.Observed.IsValid())
			{
				C.Observed->EnableRecalculationOnInvalidation(true);
				const TWeakPtr<FState> Weak = State;
				C.Handle = C.Observed->AddObserver(FNavigationPath::FPathObserverDelegate::FDelegate::CreateLambda(
					[Weak](FNavigationPath* Path, ENavPathEvent::Type Event)
					{
						const TSharedPtr<FState> Pinned = Weak.Pin();
						if (!Pinned.IsValid() || Pinned->Step != 4) return;
						FCycle& Cy = Pinned->Cycle;
						const double Ms = (FPlatformTime::Seconds() - Cy.StartedAt) * 1000.0;
						if (Event == ENavPathEvent::Invalidated && Cy.InvalidMs < 0) Cy.InvalidMs = Ms;
						if ((Event == ENavPathEvent::UpdatedDueToNavigationChanged || Event == ENavPathEvent::RePathFailed) && Cy.UpdateMs < 0)
						{
							Cy.UpdateMs = Ms;
							Cy.UpdateEvent = Event == ENavPathEvent::RePathFailed ? TEXT("RePathFailed") : TEXT("RePathed");
							Cy.ObservedAfter = Event == ENavPathEvent::RePathFailed || !Path ? -1.f : static_cast<float>(Path->GetLength());
						}
					}));
			}
			C.StartedAt = FPlatformTime::Seconds();
			C.StartFrame = GFrameCounter;
			if (!TestTrue(TEXT("The working shutter toggles"), Shutter->ToggleByServer())) return true;
			S.Step = 4;
			return false;
		}
		case 4:
		{
			FCase& Case = S.Cases[S.CaseIndex];
			FCycle& C = S.Cycle;
			const double Ms = (Now - C.StartedAt) * 1000.0;
			const int32 Frames = static_cast<int32>(GFrameCounter - C.StartFrame);
			const bool bDoor = DoorAreaAt(*Nav, *Case.Shutter, Case.Center);
			if (C.AreaMs < 0 && bDoor == C.bLowering) { C.AreaMs = Ms; C.AreaFrames = Frames; }
			if (C.QueryMs < 0)
			{
				const float Length = PathLength(*NavSys, *Nav, Case.From, Case.To, MannequinFilter);
				const bool bChanged = C.bLowering ? (Length < 0.f || Length > Case.OpenLength + 50.f) : (Length > 0.f && FMath::Abs(Length - Case.OpenLength) < 50.f);
				if (bChanged) { C.QueryMs = Ms; C.QueryFrames = Frames; C.LengthAfter = Length; }
			}
			const bool bObservedDone = !C.Observed.IsValid() || C.UpdateMs >= 0;
			if (!(C.AreaMs >= 0 && C.QueryMs >= 0 && bObservedDone) && Ms < 8000.0) return false;
			if (C.Observed.IsValid()) C.Observed->RemoveObserver(C.Handle);
			AddInfo(FString::Printf(TEXT("[ShutterNav] Case=%d Shutter=%s Rep=%d Dir=%s AreaMs=%.1f AreaFrames=%d QueryMs=%.1f QueryFrames=%d InvalidMs=%.1f UpdateMs=%.1f UpdateEvent=%s LenOpen=%.0f LenBefore=%.0f LenAfter=%.0f ObservedAfter=%.0f"),
				S.CaseIndex, *Case.Shutter->GetName(), S.Repetition, C.bLowering ? TEXT("Lower") : TEXT("Raise"), C.AreaMs, C.AreaFrames, C.QueryMs, C.QueryFrames,
				C.InvalidMs, C.UpdateMs, *C.UpdateEvent, Case.OpenLength, C.LengthBefore, C.LengthAfter, C.ObservedAfter));
			++S.Measured;
			if (C.AreaMs < 0 || C.QueryMs < 0) ++S.Failures;
			C.Observed.Reset();
			if (!C.bLowering && ++S.Repetition >= Repetitions) { S.Repetition = 0; ++S.CaseIndex; }
			S.QuietSince = Now;
			S.Step = 3;
			return false;
		}
		default:
			AddInfo(FString::Printf(TEXT("[ShutterNav] Done Measured=%d NotChangedIn8s=%d AvgFrameMs=%.2f"), S.Measured, S.Failures, S.FrameCount ? S.FrameMsSum / S.FrameCount : 0.0));
			TestEqual(TEXT("Every lowered or raised shutter changed the navmesh and the mannequin path within 8 s"), S.Failures, 0);
			return true;
		}
	}));
	return true;
}
#endif
