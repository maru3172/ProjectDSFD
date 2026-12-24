// File: Source/ProjectProject01Editor/Private/ProjectSingleCompareSimulationTests.cpp
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "HelperRearGuardCharacter.h"
#include "MannequinAICharacter.h"
#include "MannequinTrackingCoordinator.h"
#include "PlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/TriggerBox.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Math/RandomStream.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "UObject/UObjectIterator.h"

// 제안서 비교 실험의 봇 판(이슈 #69). 싱글 맵에서 봇이 플레이어를 몰고 탈출구까지 걷는다. 정규 테스트가 아니며 필요할 때만 실행한다.
//   Automation RunTests ProjectProject01.Simulation.SingleCompare.Partner   파트너: 반응형 vs 단순 동행
//   Automation RunTests ProjectProject01.Simulation.SingleCompare.Chase     마네킹 추격: 맵의 AI(연쇄형) vs 기본형
//   Automation RunTests ProjectProject01.Simulation.SingleCompare.Chase.Basic+ProjectProject01.Simulation.SingleCompare.Chase.TwoStage
//                                                                           마네킹 추격: 기존 프로젝트 AI(BP_MannequinAIController) vs TwoStage(12-18)
// 실행 인자
//   -SingleSimMap=ShutterGeneratorTestLevel   맵(기본 LevelTest01)
//   -SingleSimExitFrom=LevelTest01            그 맵의 탈출구를 같은 좌표로 이번 PIE 복사본에만 넣는다(저장된 맵은 그대로)
//   -SingleSimWaypoints=4                     탈출구 전에 경유지 N곳을 거친다. 판 번호로 경로를 정해 두 조건이 같은 길을 걷는다
//   -SingleSimLookBack                        봇이 "발소리"(안 보이는 곳에서 움직이는 15m 안 마네킹)를 들으면 1초 돌아본다
//   -SingleSimDilation=4  -SingleSimLimit=600 시간 배속, 판당 게임 시간 상한(초)
//   -SingleSimRuns=120                        조건마다 판 수(기본 30). 판 번호가 경로 시드라 1~30판은 이전 기록과 같은 경로다
//   -SingleSimMannequinAI=TwoStage            파트너 판에서도 맵 마네킹의 AI를 TwoStage(또는 Basic = 기존 프로젝트 AI, 12-24 정정: 엔진 기본 AI가 아님)로 바꿔 끼운다(12-18)
// 기록: 파트너 판은 Saved/PartnerMetrics/PartnerMetricsBot.csv(파트너가 씀), 추격 판은 ChaseMetricsBot.csv. 로그에 "[SingleSim]".
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectSingleCompareSimulationTest, "ProjectProject01.Simulation.SingleCompare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace SingleSim
{
	constexpr double InnerRadiusCm = 1500.0;
	constexpr double OuterRadiusCm = 5000.0;
	constexpr double FloorToleranceCm = 300.0;
	constexpr double GroupRadiusCm = 1000.0;
	constexpr double TightGroupRadiusCm = 500.0;

	bool IsInDispersionAnnulus(const FVector& Offset)
	{
		const double DistanceSquared = Offset.SizeSquared2D();
		return FMath::Abs(Offset.Z) <= FloorToleranceCm &&
			DistanceSquared > FMath::Square(InnerRadiusCm) &&
			DistanceSquared <= FMath::Square(OuterRadiusCm);
	}

	struct FRoamingDispersionSample
	{
		double GroupedShare = -1.0;
		double TightGroupedShare = -1.0;
		double NearestMeanMeters = -1.0;
	};

	FRoamingDispersionSample MeasureRoamingDispersion(const TArray<FVector>& Positions)
	{
		FRoamingDispersionSample Sample;
		if (Positions.Num() < 2) return Sample;

		int32 Grouped = 0;
		int32 TightGrouped = 0;
		int32 WithNeighbour = 0;
		double GapSum = 0.0;
		for (int32 A = 0; A < Positions.Num(); ++A)
		{
			int32 Near = 0;
			int32 TightNear = 0;
			double Nearest = TNumericLimits<double>::Max();
			for (int32 B = 0; B < Positions.Num(); ++B)
			{
				if (A == B || FMath::Abs(Positions[A].Z - Positions[B].Z) > FloorToleranceCm) continue;
				const double Distance = FVector::Dist2D(Positions[A], Positions[B]);
				Near += Distance < GroupRadiusCm ? 1 : 0;
				TightNear += Distance < TightGroupRadiusCm ? 1 : 0;
				Nearest = FMath::Min(Nearest, Distance);
			}
			Grouped += Near >= 2 ? 1 : 0;
			TightGrouped += TightNear >= 2 ? 1 : 0;
			if (Nearest < TNumericLimits<double>::Max())
			{
				GapSum += Nearest;
				++WithNeighbour;
			}
		}
		Sample.GroupedShare = static_cast<double>(Grouped) / Positions.Num();
		Sample.TightGroupedShare = static_cast<double>(TightGrouped) / Positions.Num();
		if (WithNeighbour > 0) Sample.NearestMeanMeters = GapSum / WithNeighbour / 100.0;
		return Sample;
	}

	struct FAnnulusDispersion
	{
		int32 Samples = 0;
		int32 ShareSamples = 0;
		int32 GapSamples = 0;
		double ShareSum = 0.0;
		double TightShareSum = 0.0;
		double GapSum = 0.0;
		int32 LocalCount[4] = {0, 0, 0, 0};

		void Add(const int32 (&Directions)[4], const TArray<FVector>& RoamingUnseen, const FRoamingDispersionSample& Sample)
		{
			++Samples;
			for (int32 Index = 0; Index < 4; ++Index) LocalCount[Index] += Directions[Index];
			// At least three eligible mannequins are required for a valid group-membership sample.
			if (RoamingUnseen.Num() >= 3)
			{
				ShareSum += Sample.GroupedShare;
				TightShareSum += Sample.TightGroupedShare;
				++ShareSamples;
			}
			if (Sample.NearestMeanMeters >= 0.0)
			{
				GapSum += Sample.NearestMeanMeters;
				++GapSamples;
			}
		}

		double MeanShare() const { return ShareSamples > 0 ? ShareSum / ShareSamples : -1.0; }
		double MeanTightShare() const { return ShareSamples > 0 ? TightShareSum / ShareSamples : -1.0; }
		double MeanGap() const { return GapSamples > 0 ? GapSum / GapSamples : -1.0; }
		double MeanLocalCount(int32 Direction) const { return Samples > 0 ? static_cast<double>(LocalCount[Direction]) / Samples : -1.0; }
	};

	/** "Partner.Reactive.Run05" → 5. 경로 씨앗이라 같은 번호의 두 조건은 같은 길을 걷는다. */
	int32 RunNumber(const FString& Parameter)
	{
		const int32 At = Parameter.Find(TEXT("Run"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		return At == INDEX_NONE ? 1 : FMath::Max(1, FCString::Atoi(*Parameter.Mid(At + 3)));
	}

	/** 출발점에서 20–50m씩 떨어진 경유지를 NavMesh 위에 정한다. 끊기거나 크게 돌아가는 길은 고르지 않는다. */
	bool MakeRoute(UWorld* World, AActor* Context, const FVector& Start, const int32 Count, const int32 Seed,
		TArray<FVector>& OutPoints, double& OutLength)
	{
		UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		if (!Nav) return false;
		FRandomStream Stream(Seed * 7919 + 17);
		FVector From = Start;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			bool bFound = false;
			for (int32 Try = 0; Try < 40 && !bFound; ++Try)
			{
				const double Angle = Stream.FRandRange(0.0, 360.0);
				const double Distance = Stream.FRandRange(2000.0, 5000.0);
				FNavLocation OnNav;
				const FVector Candidate = From + FVector(Distance, 0.0, 0.0).RotateAngleAxis(Angle, FVector::UpVector);
				if (!Nav->ProjectPointToNavigation(Candidate, OnNav, FVector(300.0, 300.0, 500.0))) continue;
				const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, From, OnNav.Location, Context);
				if (!Path || !Path->IsValid() || Path->IsPartial() || Path->GetPathLength() > 3.0 * Distance) continue;
				OutPoints.Add(OnNav.Location);
				OutLength += Path->GetPathLength();
				From = OnNav.Location;
				bFound = true;
			}
			if (!bFound) return false;
		}
		return true;
	}

	void AppendCsv(const FString& Path, const FString& Header, const FString& Row)
	{
		IFileManager& Files = IFileManager::Get();
		const bool bNewFile = !Files.FileExists(*Path);
		if (bNewFile) Files.MakeDirectory(*FPaths::GetPath(Path), true);
		FFileHelper::SaveStringToFile((bNewFile ? Header + LINE_TERMINATOR : FString()) + Row + LINE_TERMINATOR, *Path,
			bNewFile ? FFileHelper::EEncodingOptions::ForceUTF8 : FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&Files, bNewFile ? FILEWRITE_None : FILEWRITE_Append);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectChaseDispersionBoundsTest, "ProjectProject01.Editor.ChaseDispersionBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectChaseDispersionBoundsTest::RunTest(const FString&)
{
	TestFalse(TEXT("15m is excluded"), SingleSim::IsInDispersionAnnulus(FVector(1500.0, 0.0, 0.0)));
	TestTrue(TEXT("A point just outside 15m is included"), SingleSim::IsInDispersionAnnulus(FVector(1500.01, 0.0, 0.0)));
	TestTrue(TEXT("50m on the floor tolerance is included"), SingleSim::IsInDispersionAnnulus(FVector(0.0, 5000.0, 300.0)));
	TestFalse(TEXT("A point beyond 50m is excluded"), SingleSim::IsInDispersionAnnulus(FVector(0.0, 5000.01, 0.0)));
	TestFalse(TEXT("A point on another floor is excluded"), SingleSim::IsInDispersionAnnulus(FVector(1600.0, 0.0, 300.01)));

	const int32 Directions[4] = {4, 0, 0, 0};
	const TArray<FVector> GroupAndIsolate = {
		FVector(1600.0, 0.0, 0.0), FVector(2000.0, 0.0, 0.0),
		FVector(2400.0, 0.0, 0.0), FVector(5000.0, 0.0, 0.0)
	};
	SingleSim::FAnnulusDispersion Annulus;
	Annulus.Add(Directions, GroupAndIsolate, SingleSim::MeasureRoamingDispersion(GroupAndIsolate));
	TestEqual(TEXT("Three out of four eligible points belong to a group"), Annulus.MeanShare(), 0.75);
	TestEqual(TEXT("Only the middle mannequin has two neighbours within 5m"), Annulus.MeanTightShare(), 0.25);

	const TArray<FVector> TightBoundary = {FVector(1600.0, 0.0, 0.0), FVector(1900.0, 0.0, 0.0), FVector(1900.0, 400.0, 0.0)};
	const SingleSim::FRoamingDispersionSample BoundarySample = SingleSim::MeasureRoamingDispersion(TightBoundary);
	TestEqual(TEXT("An exact 5m pair is excluded from the tight group"), BoundarySample.TightGroupedShare, 1.0 / 3.0);
	TestEqual(TEXT("Nearest distance uses meters"), Annulus.MeanGap(), 9.5);
	TestEqual(TEXT("Direction count covers all points in the annulus"), Annulus.MeanLocalCount(0), 4.0);

	const TArray<FVector> Pair = {GroupAndIsolate[0], GroupAndIsolate[1]};
	const int32 PairDirections[4] = {2, 0, 0, 0};
	SingleSim::FAnnulusDispersion Sparse;
	Sparse.Add(PairDirections, Pair, SingleSim::MeasureRoamingDispersion(Pair));
	TestEqual(TEXT("A pair has no valid group sample"), Sparse.MeanShare(), -1.0);
	TestEqual(TEXT("A pair has no valid tight group sample"), Sparse.MeanTightShare(), -1.0);
	TestEqual(TEXT("A pair still supplies neighbour distance"), Sparse.MeanGap(), 4.0);
	return true;
}

void FProjectSingleCompareSimulationTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	int32 Runs = 30;
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimRuns="), Runs);
	Runs = FMath::Clamp(Runs, 1, 999);
	for (const TCHAR* Group : {TEXT("Partner.Reactive"), TEXT("Partner.RearOnly"), TEXT("Partner.Simple"), TEXT("Chase.Chain"), TEXT("Chase.Basic"), TEXT("Chase.TwoStage"), TEXT("Chase.Engine")})
	{
		for (int32 Run = 1; Run <= Runs; ++Run)
		{
			const FString Name = FString::Printf(TEXT("%s.Run%02d"), Group, Run);
			Names.Add(Name);
			Commands.Add(Name);
		}
	}
}

bool FProjectSingleCompareSimulationTest::RunTest(const FString& Parameter)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress())
	{
		AddError(TEXT("Stop PIE before the single-play comparison simulation"));
		return false;
	}
	const bool bChase = Parameter.StartsWith(TEXT("Chase."));
	// -SingleSimMannequinAI=TwoStage|Basic (12-18): 파트너 판(Partner.*)에서도 맵 마네킹의 AI를 바꿔 끼운다. 싱글 모드의 마네킹 AI가
	// TwoStage로 바뀌어, 파트너 비교를 그 마네킹 상대로 다시 재기 위해서다. 추격 판은 조건 이름(Chase.*)을 따르고 이 인자를 보지 않는다.
	FString MannequinAI;
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimMannequinAI="), MannequinAI);
	const bool bBasicChase = Parameter.StartsWith(TEXT("Chase.Basic")) || (!bChase && MannequinAI == TEXT("Basic"));
	// Chase.TwoStage: 백경철 님의 연쇄형 추격(BP_MannequinAIController_TwoStage)을 기존 프로젝트 AI(Chase.Basic)와 같은 몸 · 배치에서 비교한다.
	const bool bTwoStage = Parameter.StartsWith(TEXT("Chase.TwoStage")) || (!bChase && MannequinAI == TEXT("TwoStage"));
	// Chase.Engine (12-23): 엔진 부품만 쓴 기준 AI(AProjectEngineDefaultMannequinController). "Basic"은 엔진 기본 A*가 아니라 기존 프로젝트 AI다
	// (시야 정지, 15m 밖 정지, 5 · 10 · 15m 규칙). 그동안 "A*"라고 부른 것을 바로잡으려고 이 조건을 더했다.
	const bool bEngineChase = Parameter.StartsWith(TEXT("Chase.Engine")) || (!bChase && MannequinAI == TEXT("Engine"));
	const FString ChaseVariant = bBasicChase ? TEXT("Basic") : bTwoStage ? TEXT("TwoStage") : bEngineChase ? TEXT("Engine") : TEXT("Chain");
	// Partner.RearOnly: 12-17 개선 전 반응형(자기 뒤쪽 180도만 봄)과 비교한다.
	const bool bRearOnly = Parameter.StartsWith(TEXT("Partner.RearOnly"));
	const EHelperPartnerMode Mode = Parameter.StartsWith(TEXT("Partner.Simple"))
		? EHelperPartnerMode::SimpleFollow
		: EHelperPartnerMode::Reactive; // 추격 비교에서는 파트너를 기본(반응형)으로 고정한다.
	const int32 Seed = SingleSim::RunNumber(Parameter);
	float Dilation = 4.0f;
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimDilation="), Dilation);
	Dilation = FMath::Clamp(Dilation, 1.0f, 8.0f);
	float LimitSeconds = 600.0f;
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimLimit="), LimitSeconds);
	int32 WaypointCount = 0;
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimWaypoints="), WaypointCount);
	WaypointCount = FMath::Clamp(WaypointCount, 0, 12);
	const bool bLookBack = FParse::Param(FCommandLine::Get(), TEXT("SingleSimLookBack"));
	FString MapName = TEXT("LevelTest01");
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimMap="), MapName);
	FString ExitFrom;
	FParse::Value(FCommandLine::Get(), TEXT("SingleSimExitFrom="), ExitFrom);

	TArray<FTransform> ExitTransforms;
	TArray<FVector> ExitExtents;
	if (!ExitFrom.IsEmpty())
	{
		const FString SourcePath = FString::Printf(TEXT("/Game/MyProject/Level/%s.%s"), *ExitFrom, *ExitFrom);
		if (const UWorld* Source = LoadObject<UWorld>(nullptr, *SourcePath); Source && Source->PersistentLevel)
		{
			for (const AActor* Actor : Source->PersistentLevel->Actors)
			{
				const ATriggerBox* Box = Cast<ATriggerBox>(Actor);
				const USceneComponent* Root = Box ? Box->GetRootComponent() : nullptr;
				if (!Root || !Box->ActorHasTag(TEXT("ProjectProject01Escape"))) continue;
				// 열기만 한(초기화하지 않은) 맵이라 월드 변환 대신 루트의 저장된 값(= 월드 값)을 쓴다.
				ExitTransforms.Add(FTransform(Root->GetRelativeRotation(), Root->GetRelativeLocation(), Root->GetRelativeScale3D()));
				const UBoxComponent* Shape = Cast<UBoxComponent>(Box->GetCollisionComponent());
				ExitExtents.Add(Shape ? Shape->GetUnscaledBoxExtent() : FVector(100.0));
			}
		}
		if (ExitTransforms.IsEmpty())
		{
			AddError(FString::Printf(TEXT("No escape trigger to copy from %s"), *SourcePath));
			return false;
		}
	}

	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.GlobalMapOverride = FString(TEXT("/Game/MyProject/Level/")) + MapName;
	Request.GameModeOverride = nullptr; // 맵에 정해진 싱글(연습) 게임 모드 그대로.
	const FDelegateHandle ExitFixture = FWorldDelegates::OnPostWorldInitialization.AddLambda(
		[ExitTransforms, ExitExtents, MapName](UWorld* World, const UWorld::InitializationValues&)
		{
			if (!World || World->WorldType != EWorldType::PIE || !World->GetMapName().Contains(MapName)) return;
			for (int32 Index = 0; Index < ExitTransforms.Num(); ++Index)
			{
				if (ATriggerBox* Exit = World->SpawnActor<ATriggerBox>())
				{
					Exit->Tags.Add(TEXT("ProjectProject01Escape"));
					Exit->SetActorTransform(ExitTransforms[Index]);
					CastChecked<UBoxComponent>(Exit->GetCollisionComponent())->SetBoxExtent(ExitExtents[Index]);
				}
			}
		});
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();
	FWorldDelegates::OnPostWorldInitialization.Remove(ExitFixture);

	struct FState
	{
		bool bInitialized = false;
		double WallStart = 0.0;
		double StartTime = 0.0;
		FString ChaseAI;
		TWeakObjectPtr<APlayerCharacter> Player;
		TWeakObjectPtr<AHelperRearGuardCharacter> Helper;
		// 경로
		TArray<FVector> Route; // 경유지들, 마지막은 탈출구
		int32 RouteIndex = 0;
		double RouteLength = 0.0;
		TArray<FVector> Path;
		int32 NextPoint = 0;
		double NextPathAt = 0.0;
		FVector ProgressSpot = FVector::ZeroVector;
		double ProgressAt = 0.0;
		double SidestepUntil = -1.0;
		FVector Sidestep = FVector::ZeroVector;
		// 뒤돌아보기
		double LookUntil = -1.0;
		double LookCooldownUntil = -1.0;
		double LookYaw = 0.0;
		int32 LookDecisions = 0;
		// 파트너 지표 사본: 목숨이 0이 되면 파트너가 사라지므로 마지막 값을 들고 있다.
		FHelperPartnerMetrics LastMetrics;
		double PartnerGoneSec = -1.0;
		// 추격 지표
		int32 LastLives = 0;
		int32 Catches = 0;
		double FirstCatchSec = -1.0;
		double LastSampleAt = 0.0;
		double PressureSec = 0.0;
		double ClumpSec = 0.0;
		double SurroundSum = 0.0;
		int32 SurroundSamples = 0;
		// 추격 참여: 판 동안 플레이어 15m 안(같은 층)에 들어온 서로 다른 마네킹. 군집: 움직이는 마네킹 3마리 이상이 10m 안에 모인 시간(맵 전체).
		TSet<uint32> Engaged;
		double CrowdSec = 0.0;
		// 진단(12-18, 본 측정 뒤 추가): TwoStage 단계별 군집. 분산 배회가 다루는 "배회(0차) · 시선 밖" 마네킹끼리의 군집과
		// 수색(3차) 마네킹끼리의 군집을 나눈다. 단계별 평균 마리 수와 분산 배정이 새로 생긴 횟수도 센다. 기존 프로젝트 AI(Basic)는 단계를 쓰지 않아 모두 0차로 읽힌다.
		double RoamCrowdSec = 0.0;
		double SearchCrowdSec = 0.0;
		double TierSum[4] = {0.0, 0.0, 0.0, 0.0};
		int32 TierSamples = 0;
		int32 DistributionAssignments = 0;
		TMap<uint32, bool> LastDistributionAssigned;
		// 12-19 연구 1(얼마나 흩어졌는가): 배회 · 시선 밖 마네킹 중 무리(자신 포함 3마리, 10m, 같은 층)에 든 비율과
		// 같은 층 가장 가까운 배회 마네킹까지의 평균 거리(m). 표본마다 재서 판 평균을 낸다.
		double RoamShareSum = 0.0;
		int32 RoamShareSamples = 0;
		double RoamGapSum = 0.0;
		int32 RoamGapSamples = 0;
		SingleSim::FAnnulusDispersion Annulus;
		struct FRouteSection
		{
			SingleSim::FAnnulusDispersion Annulus;
			FBox PlayerBounds = FBox(ForceInit);
			double PressureSeconds = 0.0;
			int32 TierChanges = 0;
		};
		TArray<FRouteSection> RouteSections;
		// 12-19 팀원 요청(어느 시점에 얼마나 늘고 줄어드는가): 5초 구간별 값. 판 끝에 `[SingleSim] Series` 줄로 남긴다.
		struct FSeriesBucket
		{
			int32 Samples = 0;
			double RoamShare = 0.0;
			int32 RoamShareSamples = 0;
			double RoamGap = 0.0;
			int32 RoamGapSamples = 0;
			double RoamCrowd = 0.0;
			double Crowd = 0.0;
			double Pressure = 0.0;
			double Tier[4] = {0.0, 0.0, 0.0, 0.0};
			int32 Engaged = 0;
			int32 Catches = 0;
			int32 DistAssign = 0;
			int32 TierChanges = 0;
			SingleSim::FAnnulusDispersion Annulus;
		};
		TArray<FSeriesBucket> Series;
		// 12-19 사용자 요청: 플레이어 둘레 네 방향별 마네킹 수를 10초마다(0 · 10 · 20초 …) 그 순간 값으로 남긴다.
		double NextQuadAt = 0.0;
		FString Quad15Text;
		FString QuadFloorText;
		FString Local15Text;
		FString LocalFloorText;
		FString PrimaryLocalText;
		double PrimaryDirSec[4] = {0.0, 0.0, 0.0, 0.0};
		// 12-19 사용자 요청: 단계 전환 12가지(From → To)마다 플레이어 로컬 방향(앞 · 오른쪽 · 뒤 · 왼쪽)별 횟수와, 그중 다른 층이던 횟수.
		TMap<uint32, uint8> LastTier;
		// 12-24 complexity tool: largest bytes held by the chain chase coordinator and the partner during the game, and bodies.
		SIZE_T MaxCoordinatorBytes = 0, MaxPartnerBytes = 0;
		int32 SpaceBodies = 0;
		int32 TierChangeDir[4][4][4] = {};
		int32 TierChangeOtherFloor[4][4] = {};
		// 12-24 군집 원인 진단(측정 전용, 게임 코드는 그대로): 배회 · 시선 밖 마네킹 표본(RoamShare와 같은 대상)을 AI 상태로 나누고,
		// 그중 무리(10m 안 자신 포함 3마리, 같은 층)에 든 표본 수를 센다. 상태(겹치면 앞 번호):
		// 0 분산 판정에서 빠짐(수색 배정 중이거나 직접 보임) · 1 분산 지시 중 · 2 추격 단계에서 내려온 지 10초 이내 · 3 10초 넘음 · 4 판 시작부터 배회만 함.
		// [상태][0 멈춤 · 1 움직임(초당 0.5m 초과)]
		TMap<uint32, double> LastChaseTierAt;
		int64 DiagAll[5][2] = {};
		int64 DiagGrouped[5][2] = {};
		// 무리에 든 표본의 플레이어까지 거리(2D): 15m 미만 · 15~30m · 30m 이상
		int64 DiagGroupedDist[3] = {};
		// AI 군집 판정(IsRoamingCrowded)은 분산 지시 중인 마네킹과 판정 제외 마네킹을 세지 않는다. 같은 3마리 · 10m 규칙으로
		// AI 대상만 센 무리 시간과, 측정 기준으로는 무리인데 AI 대상만으로는 무리가 아닌 시간을 나눈다.
		double AICrowdSec = 0.0;
		double AIBlindCrowdSec = 0.0;
		// 한 마네킹이 무리에 계속 든 구간의 길이: 2초 미만 · 2~5초 · 5~15초 · 15초 이상(개수와 합한 초)
		TMap<uint32, double> GroupedSince;
		int32 EpisodeCount[4] = {};
		double EpisodeSec[4] = {};
		// 12-24 진단 2: 새 분산 지시마다 출발점 -> 목적지 방향을, 3초 안에 10m 안에서 출발한(같은 무리) 다른 지시와 비교한다.
		// 방향 차이: 30° 미만 · 30 ~ 60° · 60 ~ 90° · 90° 이상(쌍 수). 같은 쪽으로 출발하는지 본다.
		struct FRecentOrder { double At; FVector Start; FVector Heading; };
		TArray<FRecentOrder> RecentOrders;
		int32 OrderPairAngle[4] = {};
		int32 OrdersWithTarget = 0;
		void CloseEpisode(const double Seconds)
		{
			const int32 Bin = Seconds < 2.0 ? 0 : Seconds < 5.0 ? 1 : Seconds < 15.0 ? 2 : 3;
			++EpisodeCount[Bin];
			EpisodeSec[Bin] += Seconds;
		}
	};
	const auto State = MakeShared<FState>();
	State->WallStart = FPlatformTime::Seconds();
	const double Deadline = State->WallStart + 120.0 + LimitSeconds / Dilation;

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, Mode, Dilation, LimitSeconds, Parameter,
		MapName, bChase, bBasicChase, bTwoStage, ChaseVariant, Seed, WaypointCount, bLookBack, bRearOnly]()
	{
		auto End = [this]()
		{
			GEditor->RequestEndPlayMap();
			const double Stop = FPlatformTime::Seconds() + 20.0;
			AddCommand(new FFunctionLatentCommand([this, Stop]()
			{
				if (!GEditor->IsPlaySessionInProgress()) return true;
				if (FPlatformTime::Seconds() < Stop) return false;
				AddError(TEXT("Single-play simulation PIE failed to stop"));
				return true;
			}));
		};
		auto ResultName = [State]()
		{
			const APlayerCharacter* Player = State->Player.Get();
			if (!Player) return TEXT("Quit");
			if (Player->HasEscapedSinglePlayer()) return TEXT("Escaped");
			return (Player->HasSinglePlayerResult() || Player->IsGameOver()) ? TEXT("Caught") : TEXT("Timeout");
		};
		// 판 하나를 로그와 CSV로 남긴다. 파트너 판의 지표 CSV는 파트너가 쓰고, 여기서는 경로 · 돌아보기 · 추격 지표를 남긴다.
		auto Finish = [State, Parameter, MapName, bChase, ChaseVariant, Mode, WaypointCount, bRearOnly](const TCHAR* Result, const double Now)
		{
			const double Duration = Now - State->StartTime;
			const double Surround = State->SurroundSamples > 0 ? State->SurroundSum / State->SurroundSamples : 0.0;
			auto TierMean = [&State](const int32 Index) { return State->TierSamples > 0 ? State->TierSum[Index] / State->TierSamples : 0.0; };
			const FHelperPartnerMetrics& Metrics = State->LastMetrics;
			const double CoverPct = Metrics.GetBlindThreatSeconds() > 0.0
				? 100.0 * Metrics.GetCoveredSeconds() / Metrics.GetBlindThreatSeconds() : 0.0;
			UE_LOG(LogTemp, Display,
				TEXT("[SingleSim] Run=%s Kind=%s Variant=%s AI=%s Result=%s Duration=%.0f Route=%.0f Catches=%d FirstCatch=%.1f ")
				TEXT("Pressure=%.1f Clump=%.1f Surround=%.2f LookDecisions=%d LookBacks=%d CoverPct=%.1f Separations=%d PartnerGone=%.1f ")
				TEXT("Engaged=%d Crowd=%.1f RoamCrowd=%.1f SearchCrowd=%.1f Tiers=%.1f/%.1f/%.1f/%.1f DistAssign=%d RoamShare=%.3f RoamGap=%.1f"),
				*Parameter, bChase ? TEXT("Chase") : TEXT("Partner"),
				bChase ? *ChaseVariant : bRearOnly ? TEXT("RearOnly") : FHelperPartnerMetrics::ModeName(Mode),
				*State->ChaseAI, Result, Duration, State->RouteLength, State->Catches, State->FirstCatchSec, State->PressureSec,
				State->ClumpSec, Surround, State->LookDecisions, Metrics.GetLookBackCount(), CoverPct, Metrics.GetSeparationCount(),
				State->PartnerGoneSec, State->Engaged.Num(), State->CrowdSec, State->RoamCrowdSec, State->SearchCrowdSec,
				TierMean(0), TierMean(1), TierMean(2), TierMean(3), State->DistributionAssignments,
				State->RoamShareSamples > 0 ? State->RoamShareSum / State->RoamShareSamples : 0.0,
				State->RoamGapSamples > 0 ? State->RoamGapSum / State->RoamGapSamples : 0.0);
			if (bChase)
			{
				for (const TPair<uint32, double>& Open : State->GroupedSince) State->CloseEpisode(Now - Open.Value);
				State->GroupedSince.Reset();
				auto Pairs = [](const int64 (&Counts)[5][2])
				{
					FString Text;
					for (int32 Class = 0; Class < 5; ++Class)
					{
						Text += FString::Printf(TEXT("%s%lld/%lld"), Class ? TEXT(",") : TEXT(""), Counts[Class][0], Counts[Class][1]);
					}
					return Text;
				};
				UE_LOG(LogTemp, Display,
					TEXT("[SingleSim] CrowdDiag Run=%s Variant=%s Classes=Excluded,Assigned,Demoted10,DemotedOld,NeverChased Split=Stopped/Moving ")
					TEXT("All=%s Grouped=%s GroupedPlayerDist=%lld/%lld/%lld AICrowd=%.1f AIBlindCrowd=%.1f RoamCrowd=%.1f ")
					TEXT("EpisodeCount=%d/%d/%d/%d EpisodeSec=%.1f/%.1f/%.1f/%.1f Orders=%d OrderPairAngle=%d/%d/%d/%d"),
					*Parameter, *ChaseVariant, *Pairs(State->DiagAll), *Pairs(State->DiagGrouped),
					State->DiagGroupedDist[0], State->DiagGroupedDist[1], State->DiagGroupedDist[2],
					State->AICrowdSec, State->AIBlindCrowdSec, State->RoamCrowdSec,
					State->EpisodeCount[0], State->EpisodeCount[1], State->EpisodeCount[2], State->EpisodeCount[3],
					State->EpisodeSec[0], State->EpisodeSec[1], State->EpisodeSec[2], State->EpisodeSec[3],
					State->OrdersWithTarget, State->OrderPairAngle[0], State->OrderPairAngle[1], State->OrderPairAngle[2], State->OrderPairAngle[3]);
			}
			UE_LOG(LogTemp, Display, TEXT("[SingleSim] Space Run=%s Variant=%s Bodies=%d CoordinatorBytes=%llu PartnerBytes=%llu"),
				*Parameter, bChase ? *ChaseVariant : TEXT("Partner"), State->SpaceBodies,
				static_cast<unsigned long long>(State->MaxCoordinatorBytes), static_cast<unsigned long long>(State->MaxPartnerBytes));
			{
				// 5초 구간별 값을 쉼표로 잇는다. 표본이 없는 구간의 평균은 -1.
				auto JoinSeries = [&State](auto GetValue)
				{
					FString SeriesText;
					for (const FState::FSeriesBucket& SeriesItem : State->Series)
					{
						if (!SeriesText.IsEmpty()) SeriesText += TEXT(",");
						SeriesText += FString::Printf(TEXT("%.2f"), static_cast<double>(GetValue(SeriesItem)));
					}
					return SeriesText;
				};
				auto Avg = [](const double Sum, const int32 Count) { return Count > 0 ? Sum / Count : -1.0; };
				// 단계 전환 12가지: T<From><To>=앞/오른쪽/뒤/왼쪽/다른 층(앞 네 값에 포함된 것 중).
				FString TierChangeText;
				const int32 ChangePairs[12][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}, {1, 0}, {2, 0}, {3, 0}, {2, 1}, {3, 1}, {3, 2}};
				for (const auto& ChangePair : ChangePairs)
				{
					const int32* ChangeDir = State->TierChangeDir[ChangePair[0]][ChangePair[1]];
					TierChangeText += FString::Printf(TEXT("%sT%d%d=%d/%d/%d/%d/%d"), TierChangeText.IsEmpty() ? TEXT("") : TEXT(" "),
						ChangePair[0], ChangePair[1], ChangeDir[0], ChangeDir[1], ChangeDir[2], ChangeDir[3], State->TierChangeOtherFloor[ChangePair[0]][ChangePair[1]]);
				}
				UE_LOG(LogTemp, Display,
					TEXT("[SingleSim] Series Run=%s Variant=%s Step=5 RoamShare=%s RoamGap=%s RoamCrowd=%s Crowd=%s Pressure=%s Tier0=%s Tier1=%s Tier2=%s Tier3=%s Engaged=%s Catches=%s DistAssign=%s QuadStep=10 Quad15=%s QuadFloor=%s Local15=%s LocalFloor=%s PrimaryLocal=%s PrimaryDirSec=%.1f/%.1f/%.1f/%.1f TierChanges=%s %s"),
					*Parameter, bChase ? *ChaseVariant : TEXT("Partner"),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.RoamShare, B.RoamShareSamples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.RoamGap, B.RoamGapSamples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.RoamCrowd, B.Samples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.Crowd, B.Samples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.Pressure, B.Samples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.Tier[0], B.Samples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.Tier[1], B.Samples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.Tier[2], B.Samples); }),
					*JoinSeries([&Avg](const FState::FSeriesBucket& B) { return Avg(B.Tier[3], B.Samples); }),
					*JoinSeries([](const FState::FSeriesBucket& B) { return B.Engaged; }),
					*JoinSeries([](const FState::FSeriesBucket& B) { return B.Catches; }),
					*JoinSeries([](const FState::FSeriesBucket& B) { return B.DistAssign; }),
					*State->Quad15Text, *State->QuadFloorText, *State->Local15Text, *State->LocalFloorText, *State->PrimaryLocalText,
					State->PrimaryDirSec[0], State->PrimaryDirSec[1], State->PrimaryDirSec[2], State->PrimaryDirSec[3],
					*JoinSeries([](const FState::FSeriesBucket& B) { return B.TierChanges; }), *TierChangeText);
			}
			if (bChase)
			{
				for (int32 Index = 0; Index < State->RouteSections.Num(); ++Index)
				{
					const FState::FRouteSection& Section = State->RouteSections[Index];
					const SingleSim::FAnnulusDispersion& Leg = Section.Annulus;
					const FString Height = Section.PlayerBounds.IsValid
						? FString::Printf(TEXT("%.0f/%.0f"), Section.PlayerBounds.Min.Z, Section.PlayerBounds.Max.Z)
						: TEXT("none");
					UE_LOG(LogTemp, Display,
						TEXT("[SingleSim] RouteLeg Run=%s Map=%s Leg=%d TotalLegs=%d GoalZ=%.0f PlayerMinMaxZ=%s ")
						TEXT("Samples=%d ShareSamples=%d GroupedShare=%.3f NearestM=%.3f Directions=%.2f/%.2f/%.2f/%.2f ")
						TEXT("GapSamples=%d TierChanges=%d PressureSec=%.2f"),
						*Parameter, *MapName, Index + 1, State->RouteSections.Num(), State->Route[Index].Z, *Height,
						Leg.Samples, Leg.ShareSamples, Leg.MeanShare(), Leg.MeanGap(), Leg.MeanLocalCount(0),
						Leg.MeanLocalCount(1), Leg.MeanLocalCount(2), Leg.MeanLocalCount(3),
						Leg.GapSamples, Section.TierChanges, Section.PressureSeconds);
				}
				auto JoinAnnulus = [&State](auto GetValue)
				{
					FString Values;
					for (const FState::FSeriesBucket& Bucket : State->Series)
					{
						if (!Values.IsEmpty()) Values += TEXT(",");
						Values += FString::Printf(TEXT("%.3f"), static_cast<double>(GetValue(Bucket.Annulus)));
					}
					return Values;
				};
				const SingleSim::FAnnulusDispersion& Annulus = State->Annulus;
				UE_LOG(LogTemp, Display,
					TEXT("[SingleSim] Annulus Run=%s Map=%s RouteSeed=%d InnerCm=1500 OuterCm=5000 FloorToleranceCm=300 ")
					TEXT("Samples=%d ShareSamples=%d GapSamples=%d GroupedShare=%.3f NearestM=%.3f LocalMean=%.2f/%.2f/%.2f/%.2f ")
					TEXT("Step=5 ShareByStep=%s ShareSamplesByStep=%s GapByStep=%s GapSamplesByStep=%s ")
					TEXT("GroupRadiusCm=1000 TightGroupRadiusCm=500 TightGroupedShare=%.3f TightShareByStep=%s"),
					*Parameter, *MapName, SingleSim::RunNumber(Parameter),
					Annulus.Samples, Annulus.ShareSamples, Annulus.GapSamples, Annulus.MeanShare(), Annulus.MeanGap(),
					Annulus.MeanLocalCount(0), Annulus.MeanLocalCount(1), Annulus.MeanLocalCount(2), Annulus.MeanLocalCount(3),
					*JoinAnnulus([](const SingleSim::FAnnulusDispersion& Bucket) { return Bucket.MeanShare(); }),
					*JoinAnnulus([](const SingleSim::FAnnulusDispersion& Bucket) { return Bucket.ShareSamples; }),
					*JoinAnnulus([](const SingleSim::FAnnulusDispersion& Bucket) { return Bucket.MeanGap(); }),
					*JoinAnnulus([](const SingleSim::FAnnulusDispersion& Bucket) { return Bucket.GapSamples; }),
					Annulus.MeanTightShare(),
					*JoinAnnulus([](const SingleSim::FAnnulusDispersion& Bucket) { return Bucket.MeanTightShare(); }));
				// 12-18 열 두 개(추격 참여 · 군집)를 더해 파일 이름을 바꿨다. 옛 파일(ChaseMetricsBot.csv)과 열이 섞이지 않게 한다.
				SingleSim::AppendCsv(FPaths::ProjectSavedDir() / TEXT("PartnerMetrics/ChaseMetricsBotV2.csv"),
					TEXT("Timestamp,Map,Variant,ControllerClass,Run,Waypoints,RouteLength,DurationSec,Result,Catches,FirstCatchSec,")
					TEXT("PressureSec,ClumpSec,SurroundSectorsMean,LookDecisions,EngagedMannequins,CrowdSec"),
					FString::Printf(TEXT("%s,%s,%s,%s,%s,%d,%.0f,%.1f,%s,%d,%.1f,%.1f,%.1f,%.2f,%d,%d,%.1f"),
						*FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")), *MapName,
						*ChaseVariant, *State->ChaseAI.Replace(TEXT(","), TEXT(" ")),
						*Parameter, WaypointCount, State->RouteLength, Duration, Result, State->Catches, State->FirstCatchSec,
						State->PressureSec, State->ClumpSec, Surround, State->LookDecisions, State->Engaged.Num(), State->CrowdSec));
			}
		};

		UWorld* World = GEditor->PlayWorld;
		if (FPlatformTime::Seconds() > Deadline)
		{
			if (AHelperRearGuardCharacter* Helper = State->Helper.Get(); Helper && !Helper->HasWrittenPartnerMetrics() && !bChase)
			{
				State->LastMetrics = Helper->GetPartnerMetrics();
				Helper->EndPartnerMetricsRun(TEXT("Timeout"));
			}
			Finish(TEXT("Timeout"), World ? World->GetTimeSeconds() : State->StartTime);
			End();
			return true;
		}
		if (!World || !World->HasBegunPlay() || UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(World) ||
			!World->GetMapName().Contains(MapName))
		{
			return false;
		}

		APlayerController* Controller = World->GetFirstPlayerController();
		if (!State->bInitialized)
		{
			if (World->GetTimeSeconds() < 1.0) return false;
			APlayerCharacter* Player = Controller ? Cast<APlayerCharacter>(Controller->GetPawn()) : nullptr;
			AHelperRearGuardCharacter* Helper = nullptr;
			for (TActorIterator<AHelperRearGuardCharacter> It(World); It; ++It) { Helper = *It; break; }
			ATriggerBox* Exit = nullptr;
			for (TActorIterator<ATriggerBox> It(World); It; ++It)
			{
				if (It->ActorHasTag(TEXT("ProjectProject01Escape"))) { Exit = *It; break; }
			}
			if (!Player || !Helper || !Exit)
			{
				if (World->GetTimeSeconds() < 15.0) return false;
				AddError(FString::Printf(TEXT("Simulation needs player=%d helper=%d exit=%d"), Player != nullptr, Helper != nullptr,
					Exit != nullptr));
				End();
				return true;
			}

			// 경로: 판 번호로 정한 경유지들 → 탈출구.
			const FVector Start = Player->GetActorLocation();
			if (!SingleSim::MakeRoute(World, Player, Start, WaypointCount, Seed, State->Route, State->RouteLength))
			{
				AddError(TEXT("Could not place the route waypoints on the NavMesh"));
				End();
				return true;
			}
			FNavLocation OnNav;
			UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			const FVector Goal = Nav && Nav->ProjectPointToNavigation(Exit->GetActorLocation(), OnNav, FVector(500.0, 500.0, 500.0))
				? OnNav.Location : Exit->GetActorLocation();
			const UNavigationPath* LastLeg = UNavigationSystemV1::FindPathToLocationSynchronously(
				World, State->Route.Num() > 0 ? State->Route.Last() : Start, Goal, Player);
			State->RouteLength += LastLeg && LastLeg->IsValid() ? LastLeg->GetPathLength() : 0.0;
			State->Route.Add(Goal);
			State->RouteSections.SetNum(State->Route.Num());

			// A repeated timing trial keeps a deterministic prefix of one authored cohort.
			int32 RequestedMannequins = 0;
			if (FParse::Value(FCommandLine::Get(), TEXT("SingleSimMannequinCount="), RequestedMannequins))
			{
				TArray<AMannequinAICharacter*> Cohort;
				for (TActorIterator<AMannequinAICharacter> It(World); It; ++It) Cohort.Add(*It);
				if (RequestedMannequins < 1 || RequestedMannequins > Cohort.Num())
				{
					AddError(FString::Printf(TEXT("Requested %d timing mannequins, but the map contains %d"),
						RequestedMannequins, Cohort.Num()));
					End();
					return true;
				}

				Cohort.Sort([](const AMannequinAICharacter& A, const AMannequinAICharacter& B)
				{
					return A.GetFName().LexicalLess(B.GetFName());
				});
				FRandomStream CohortOrder(731);
				for (int32 Index = Cohort.Num() - 1; Index > 0; --Index)
					Cohort.Swap(Index, CohortOrder.RandRange(0, Index));

				TArray<FString> KeptNames;
				for (int32 Index = 0; Index < RequestedMannequins; ++Index) KeptNames.Add(Cohort[Index]->GetName());
				for (int32 Index = RequestedMannequins; Index < Cohort.Num(); ++Index)
				{
					AMannequinAICharacter* Body = Cohort[Index];
					if (AController* AI = Body->GetController()) AI->Destroy();
					if (!Body->Destroy())
					{
						AddError(TEXT("Failed to remove a mannequin from the temporary PIE cohort"));
						End();
						return true;
					}
				}
				UE_LOG(LogTemp, Display, TEXT("[SingleSim] TimingCohort Count=%d Original=%d Hash=%08x"),
					RequestedMannequins, Cohort.Num(), FCrc::StrCrc32(*FString::Join(KeptNames, TEXT("|"))));
			}

			// 추격 비교: 맵에 놓인 마네킹의 AI 컨트롤러를 그대로 두거나(Chain) 기존 프로젝트 AI(Basic) · TwoStage로 바꿔 끼운다.
			// 마네킹 몸 · 배치 · 마네킹 코드는 그대로이고, 이번 PIE 월드에서만 바꾼다.
			TMap<FString, int32> ControllerCounts;
			const TCHAR* SwapPath = bBasicChase ? TEXT("/Game/MyProject/BP_MannequinAIController.BP_MannequinAIController_C")
				: bTwoStage ? TEXT("/Game/MyProject/ChaseLogicTest/BP_MannequinAIController_TwoStage.BP_MannequinAIController_TwoStage_C")
				: ChaseVariant == TEXT("Engine") ? TEXT("/Script/ProjectProject01.ProjectEngineDefaultMannequinController")
				: nullptr;
			UClass* BasicController = SwapPath ? LoadClass<AController>(nullptr, SwapPath) : nullptr;
			if (SwapPath && !BasicController)
			{
				AddError(FString::Printf(TEXT("Mannequin AI controller class is missing: %s"), SwapPath));
				End();
				return true;
			}
			// 몸 설정 차이(12-18): 셔터 맵 마네킹 몸과 팀원이 확정한 TwoStage 몸(BP_MannequinAICharacter_TwoStage)에서 값이 다른 설정을 판마다 로그로 남긴다.
			// TwoStage 조건에는 TwoStage 몸의 분산 배회 설정(RoamingDistributionSettings, PR #86)을 그대로 넣는다. 속성이 없으면 건너뛴다.
			UClass* TwoStageBody = bChase || bTwoStage
				? LoadClass<AMannequinAICharacter>(nullptr, TEXT("/Game/MyProject/ChaseLogicTest/BP_MannequinAICharacter_TwoStage.BP_MannequinAICharacter_TwoStage_C"))
				: nullptr;
			const AMannequinAICharacter* TwoStageDefaults = TwoStageBody ? GetDefault<AMannequinAICharacter>(TwoStageBody) : nullptr;
			FProperty* RoamingSettings = AMannequinAICharacter::StaticClass()->FindPropertyByName(TEXT("RoamingDistributionSettings"));
			bool bBodyDiffLogged = false;
			// Service.* 수치 시험: TwoStage 행동 트리를 먼저 불러온 뒤, 메모리에 올라온 서비스 노드의 값만 이번 실행 동안 바꾼다(저장하지 않음).
			FString ServiceOverrides;
			if (bTwoStage && FParse::Value(FCommandLine::Get(), TEXT("TwoStageSet="), ServiceOverrides, false))
			{
				LoadObject<UObject>(nullptr, TEXT("/Game/MyProject/AI/BT_MannequinAIBehavior_TwoStage.BT_MannequinAIBehavior_TwoStage"));
				UClass* ServiceClass = LoadClass<UObject>(nullptr, TEXT("/Script/ProjectProject01.BTService_TwoStageMannequinChase"));
				TArray<FString> Pairs, Applied;
				ServiceOverrides.ParseIntoArray(Pairs, TEXT(";"));
				for (TObjectIterator<UObject> Node; Node && ServiceClass; ++Node)
				{
					if (!Node->IsA(ServiceClass)) continue;
					for (const FString& Pair : Pairs)
					{
						FString Key, Value;
						if (!Pair.Split(TEXT("="), &Key, &Value) || !Key.StartsWith(TEXT("Service."))) continue;
						if (FProperty* Field = ServiceClass->FindPropertyByName(FName(*Key.RightChop(8))))
						{
							Field->ImportText_InContainer(*Value, *Node, *Node, PPF_None);
							Applied.AddUnique(Key + TEXT("=") + Value);
						}
					}
				}
				UE_LOG(LogTemp, Display, TEXT("[SingleSim] TwoStageSet requested=%s appliedService=%s"), *ServiceOverrides, *FString::Join(Applied, TEXT(";")));
			}
			for (TActorIterator<AMannequinAICharacter> It(World); It; ++It)
			{
				AMannequinAICharacter* Mannequin = *It;
				if (TwoStageDefaults && !bBodyDiffLogged)
				{
					bBodyDiffLogged = true;
					TArray<FString> Diffs;
					auto Compare = [&Diffs](const FString& Name, const FString& Map, const FString& Two)
					{
						if (Map != Two) Diffs.Add(FString::Printf(TEXT("%s: map=%s twostage=%s"), *Name, *Map, *Two));
					};
					for (TFieldIterator<FProperty> Property(AMannequinAICharacter::StaticClass()); Property; ++Property)
					{
						if (!Property->HasAnyPropertyFlags(CPF_Edit) || !Property->GetOwnerClass()->IsChildOf(AMannequinAICharacter::StaticClass())) continue;
						FString MapValue, TwoValue;
						Property->ExportText_InContainer(0, MapValue, Mannequin, nullptr, nullptr, PPF_None);
						Property->ExportText_InContainer(0, TwoValue, TwoStageDefaults, nullptr, nullptr, PPF_None);
						Compare(Property->GetName(), MapValue, TwoValue);
					}
					Compare(TEXT("AIControllerClass"), GetNameSafe(Mannequin->AIControllerClass.Get()), GetNameSafe(TwoStageDefaults->AIControllerClass.Get()));
					if (const UCharacterMovementComponent* MapMove = Mannequin->GetCharacterMovement())
					{
						if (const UCharacterMovementComponent* TwoMove = TwoStageDefaults->GetCharacterMovement())
						{
							Compare(TEXT("MaxWalkSpeed"), FString::SanitizeFloat(MapMove->MaxWalkSpeed), FString::SanitizeFloat(TwoMove->MaxWalkSpeed));
							Compare(TEXT("MaxAcceleration"), FString::SanitizeFloat(MapMove->MaxAcceleration), FString::SanitizeFloat(TwoMove->MaxAcceleration));
						}
					}
					UE_LOG(LogTemp, Display, TEXT("[SingleSim] BodyDiff map=%s twostage=%s roamingSettings=%s differences=%d %s"),
						*Mannequin->GetClass()->GetName(), *TwoStageBody->GetName(), RoamingSettings ? TEXT("found") : TEXT("missing"),
						Diffs.Num(), *FString::Join(Diffs, TEXT(" | ")));
				}
				if (bTwoStage && TwoStageDefaults && RoamingSettings)
				{
					RoamingSettings->CopyCompleteValue_InContainer(Mannequin, TwoStageDefaults);
					// 수치 시험(12-18): -TwoStageSet="Roam.CrowdThreshold=4;Service.MaximumTertiaryMannequinCount=2" 처럼 이번 PIE 월드에서만 덮어쓴다.
					// Roam.* 는 마네킹의 RoamingDistributionSettings 항목, Service.* 는 TwoStage 행동 트리 서비스의 편집 가능한 수치다. 에셋 · 코드는 그대로다.
					FString Overrides;
					if (FParse::Value(FCommandLine::Get(), TEXT("TwoStageSet="), Overrides, false))
					{
						const FStructProperty* RoamStruct = CastField<FStructProperty>(RoamingSettings);
						TArray<FString> Pairs;
						Overrides.ParseIntoArray(Pairs, TEXT(";"));
						for (const FString& Pair : Pairs)
						{
							FString Key, Value;
							if (!Pair.Split(TEXT("="), &Key, &Value) || !Key.StartsWith(TEXT("Roam.")) || !RoamStruct) continue;
							if (FProperty* Field = RoamStruct->Struct->FindPropertyByName(FName(*Key.RightChop(5))))
							{
								Field->ImportText_InContainer(*Value, RoamStruct->ContainerPtrToValuePtr<void>(Mannequin), nullptr, PPF_None);
							}
						}
					}
				}
				AController* Old = Mannequin->GetController();
				ControllerCounts.FindOrAdd(Old ? Old->GetClass()->GetName() : FString(TEXT("None")))++;
				if (!BasicController || (Old && Old->IsA(BasicController))) continue;
				if (Old)
				{
					Old->UnPossess();
					Old->Destroy();
				}
				FActorSpawnParameters SpawnParameters;
				SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				if (AController* New = World->SpawnActor<AController>(BasicController, Mannequin->GetActorTransform(), SpawnParameters))
				{
					New->Possess(Mannequin);
				}
			}
			TArray<FString> Parts;
			for (const TPair<FString, int32>& Pair : ControllerCounts) Parts.Add(FString::Printf(TEXT("%s x%d"), *Pair.Key, Pair.Value));
			State->ChaseAI = BasicController ? BasicController->GetName() + TEXT(" (from ") + FString::Join(Parts, TEXT(" ")) + TEXT(")")
				: FString::Join(Parts, TEXT(" "));

			// 모드를 먼저 정한 뒤 기록을 켠다(기록 시작 뒤 바꾸면 "판 중 전환"으로 남는다). 추격 판은 파트너 CSV를 쓰지 않는다.
			Helper->SetPartnerMode(Mode);
			Helper->SetPrioritizePlayerBlindSpots(!bRearOnly);
			// 파트너 수치 시험(12-18): -PartnerSet="GuardSightRadius=2000;GuardHalfAngleDegrees=75" 처럼 이번 PIE 월드의 파트너 값만 덮어쓴다.
			// 파트너 코드 · 에셋은 그대로다. 적용된 항목을 로그에 남긴다.
			FString PartnerOverrides;
			if (FParse::Value(FCommandLine::Get(), TEXT("PartnerSet="), PartnerOverrides, false))
			{
				TArray<FString> Pairs, Applied;
				PartnerOverrides.ParseIntoArray(Pairs, TEXT(";"));
				for (const FString& Pair : Pairs)
				{
					FString Key, Value;
					if (!Pair.Split(TEXT("="), &Key, &Value)) continue;
					if (FProperty* Field = Helper->GetClass()->FindPropertyByName(FName(*Key)))
					{
						if (Field->ImportText_InContainer(*Value, Helper, Helper, PPF_None)) Applied.Add(Pair);
					}
				}
				UE_LOG(LogTemp, Display, TEXT("[SingleSim] PartnerSet requested=%s applied=%s"), *PartnerOverrides, *FString::Join(Applied, TEXT(";")));
			}
			if (!bChase) Helper->EnablePartnerMetricsForBotRun();
			if (AWorldSettings* Settings = World->GetWorldSettings()) Settings->SetTimeDilation(Dilation);
			State->Player = Player;
			State->Helper = Helper;
			State->StartTime = World->GetTimeSeconds();
			State->LastSampleAt = State->StartTime;
			State->LastLives = Player->GetRemainingDeathCount();
			State->ProgressSpot = Start;
			State->ProgressAt = State->StartTime;
			State->bInitialized = true;
			UE_LOG(LogTemp, Display, TEXT("[SingleSim] Start Run=%s Map=%s Waypoints=%d Route=%.0f AI=%s"), *Parameter, *MapName,
				WaypointCount, State->RouteLength, *State->ChaseAI);
			return false;
		}

		APlayerCharacter* Player = State->Player.Get();
		AHelperRearGuardCharacter* Helper = State->Helper.Get();
		if (!Player)
		{
			AddError(TEXT("Simulation lost the player"));
			End();
			return true;
		}
		const double Now = World->GetTimeSeconds();
		// 목숨이 0이 되면 게임 규칙상 파트너가 사라진다. 오류가 아니므로 시각만 남기고 판을 계속한다.
		if (Helper)
		{
			State->LastMetrics = Helper->GetPartnerMetrics();
		}
		else if (State->PartnerGoneSec < 0.0)
		{
			State->PartnerGoneSec = Now - State->StartTime;
		}

		// 포획: 남은 목숨이 줄어든 만큼 센다(체크포인트에서 다시 채워지는 것은 빼지 않는다).
		if (const int32 Lives = Player->GetRemainingDeathCount(); Lives < State->LastLives)
		{
			State->Catches += State->LastLives - Lives;
			if (State->FirstCatchSec < 0.0) State->FirstCatchSec = Now - State->StartTime;
			State->LastLives = Lives;
		}
		else
		{
			State->LastLives = Lives;
		}

		// 판은 플레이어 결과(탈출 · 게임 오버)로 끝난다. 파트너 판은 파트너가 결과 줄을 쓸 때까지(다음 틱) 기다린다.
		if (Player->HasSinglePlayerResult() || Player->IsGameOver())
		{
			if (!bChase && Helper && !Helper->HasWrittenPartnerMetrics()) return false;
			Finish(ResultName(), Now);
			End();
			return true;
		}
		if (Now - State->StartTime > LimitSeconds)
		{
			if (!bChase && Helper && !Helper->HasWrittenPartnerMetrics()) Helper->EndPartnerMetricsRun(TEXT("Timeout"));
			Finish(TEXT("Timeout"), Now);
			End();
			return true;
		}

		const FVector Here = Player->GetActorLocation();

		// 추격 지표(약 0.1초마다): 압박(움직이는 마네킹이 10m 안), 뭉침(움직이는 마네킹 둘이 2.5m 안), 포위(15m 안 마네킹이 차지한 90° 방향 수).
		if (const double Dt = Now - State->LastSampleAt; Dt >= 0.1)
		{
			State->LastSampleAt = Now;
			bool bPressure = false;
			uint8 Sectors = 0;
			TArray<FVector> Moving;
			TArray<FVector> MovingAnywhere;
			TArray<FVector> RoamingUnseen;
			TArray<FVector> AnnulusRoamingUnseen;
			TArray<uint8> RoamClass;
			TArray<uint8> RoamMoving;
			TArray<uint32> RoamIds;
			TArray<FVector> AICrowdCandidates;
			int32 AnnulusDirections[4] = {0, 0, 0, 0};
			TArray<FVector> Searching;
			int32 TierCount[4] = {0, 0, 0, 0};
			// 12-19 방향별 마리 수: 포위 지표와 같은 네 방향(월드 축 기준 90° 사분면, 같은 층). 15m 안과 같은 층 전체.
			int32 Quad15[4] = {0, 0, 0, 0};
			int32 QuadFloor[4] = {0, 0, 0, 0};
			int32 Local15[4] = {0, 0, 0, 0};
			int32 LocalFloor[4] = {0, 0, 0, 0};
			int32 TierChangesThisSample = 0;
			int32 PrimaryLocal[4] = {0, 0, 0, 0};
			// 플레이어 로컬 방향: 보는 방향(GetViewRotation의 Yaw) 기준 0 앞(-45°~45°) · 1 오른쪽 · 2 뒤 · 3 왼쪽.
			const double ViewYaw = Player->GetViewRotation().Yaw;
			auto LocalDirection = [ViewYaw](const FVector& Offset)
			{
				const double Angle = FMath::UnwindDegrees(FMath::RadiansToDegrees(FMath::Atan2(Offset.Y, Offset.X)) - ViewYaw);
				if (Angle >= -45.0 && Angle < 45.0) return 0;
				if (Angle >= 45.0 && Angle < 135.0) return 1;
				if (Angle >= -135.0 && Angle < -45.0) return 3;
				return 2;
			};
			if (const UMannequinTrackingCoordinator* SpaceCoordinator = World->GetSubsystem<UMannequinTrackingCoordinator>())
				State->MaxCoordinatorBytes = FMath::Max(State->MaxCoordinatorBytes, SpaceCoordinator->GetDebugAllocatedSize());
			for (TActorIterator<AHelperRearGuardCharacter> SpacePartner(World); SpacePartner; ++SpacePartner)
				State->MaxPartnerBytes = FMath::Max(State->MaxPartnerBytes, SpacePartner->GetDebugAllocatedSize());
			{
				int32 SpaceBodyCount = 0;
				for (TActorIterator<AMannequinAICharacter> SpaceBody(World); SpaceBody; ++SpaceBody) ++SpaceBodyCount;
				State->SpaceBodies = FMath::Max(State->SpaceBodies, SpaceBodyCount);
			}
			for (TActorIterator<AMannequinAICharacter> It(World); It; ++It)
			{
				const bool bMoving = It->GetVelocity().SizeSquared2D() > FMath::Square(50.0);
				if (bMoving) MovingAnywhere.Add(It->GetActorLocation());
				const ETwoStageMannequinTier Tier = It->GetTrackingTier();
				// 12-19 사용자 요청: 1단계(직접 관측) 마네킹의 플레이어 로컬 방향. 10초마다 그 순간 값과, 판 전체 누적(마리 × 초).
				if (Tier == ETwoStageMannequinTier::Primary)
				{
					const int32 PrimaryDirection = LocalDirection(It->GetActorLocation() - Here);
					++PrimaryLocal[PrimaryDirection];
					State->PrimaryDirSec[PrimaryDirection] += Dt;
				}
				// 12-19 사용자 요청: 단계가 바뀐 순간(0~3 사이 12가지 전환) 마네킹이 플레이어 로컬 좌표(보는 방향) 기준 어느 방향에 있었는지.
				{
					const uint32 TierKey = It->GetUniqueID();
					const uint8* PreviousTier = State->LastTier.Find(TierKey);
					const int32 FromTier = PreviousTier ? FMath::Clamp(static_cast<int32>(*PreviousTier), 0, 3) : FMath::Clamp(static_cast<int32>(Tier), 0, 3);
					const int32 ToTier = FMath::Clamp(static_cast<int32>(Tier), 0, 3);
					if (FromTier != ToTier)
					{
						const FVector ChangeOffset = It->GetActorLocation() - Here;
						++State->TierChangeDir[FromTier][ToTier][LocalDirection(ChangeOffset)];
						if (FMath::Abs(ChangeOffset.Z) > 300.0) ++State->TierChangeOtherFloor[FromTier][ToTier];
						++TierChangesThisSample;
					}
					State->LastTier.Add(TierKey, static_cast<uint8>(ToTier));
				}
				++TierCount[FMath::Clamp(static_cast<int32>(Tier), 0, 3)];
				const bool bRoamingUnseen = Tier == ETwoStageMannequinTier::Roaming && !It->IsObservedByPlayer();
				if (bRoamingUnseen) RoamingUnseen.Add(It->GetActorLocation());
				{
					const double WorldNow = World->GetTimeSeconds();
					if (Tier != ETwoStageMannequinTier::Roaming) State->LastChaseTierAt.Add(It->GetUniqueID(), WorldNow);
					if (bRoamingUnseen)
					{
						uint8 Class = 4;
						if (It->HasActiveTertiaryAssignment(WorldNow) || It->GetPlayerObservation().bDirectlyVisible) Class = 0;
						else if (It->HasActiveRoamingDistributionAssignment(WorldNow)) Class = 1;
						else if (const double* ChaseAt = State->LastChaseTierAt.Find(It->GetUniqueID())) Class = WorldNow - *ChaseAt <= 10.0 ? 2 : 3;
						RoamClass.Add(Class);
						RoamMoving.Add(bMoving ? 1 : 0);
						RoamIds.Add(It->GetUniqueID());
						if (Class >= 2) AICrowdCandidates.Add(It->GetActorLocation());
					}
				}
				if (Tier == ETwoStageMannequinTier::Tertiary) Searching.Add(It->GetActorLocation());
				const bool bAssigned = It->HasActiveRoamingDistributionAssignment(World->GetTimeSeconds());
				bool& bWasAssigned = State->LastDistributionAssigned.FindOrAdd(It->GetUniqueID());
				if (bAssigned && !bWasAssigned) ++State->DistributionAssignments;
				if (bAssigned && !bWasAssigned)
				{
					const double OrderAt = World->GetTimeSeconds();
					const FVector OrderStart = It->GetActorLocation();
					const FVector OrderHeading = (It->GetRoamingDistributionAssignment().TargetLocation - OrderStart).GetSafeNormal2D();
					if (!OrderHeading.IsNearlyZero())
					{
						++State->OrdersWithTarget;
						State->RecentOrders.RemoveAll([OrderAt](const FState::FRecentOrder& Old) { return OrderAt - Old.At > 3.0; });
						for (const FState::FRecentOrder& Old : State->RecentOrders)
						{
							if (FVector::Dist2D(Old.Start, OrderStart) >= SingleSim::GroupRadiusCm || FMath::Abs(Old.Start.Z - OrderStart.Z) > SingleSim::FloorToleranceCm) continue;
							const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Old.Heading, OrderHeading), -1.0, 1.0)));
							++State->OrderPairAngle[Angle < 30.0 ? 0 : Angle < 60.0 ? 1 : Angle < 90.0 ? 2 : 3];
						}
						State->RecentOrders.Add({OrderAt, OrderStart, OrderHeading});
					}
				}
				bWasAssigned = bAssigned;
				const FVector Offset = It->GetActorLocation() - Here;
				if (FMath::Abs(Offset.Z) > 300.0) continue;
				const double Distance = Offset.Size2D();
				const int32 Quadrant = FMath::Clamp(static_cast<int32>((FMath::RadiansToDegrees(FMath::Atan2(Offset.Y, Offset.X)) + 180.0) / 90.0), 0, 3);
				++QuadFloor[Quadrant];
				if (Distance < 1500.0) ++Quad15[Quadrant];
				const int32 LocalQuadrant = LocalDirection(Offset);
				++LocalFloor[LocalQuadrant];
				if (bChase && SingleSim::IsInDispersionAnnulus(Offset))
				{
					++AnnulusDirections[LocalQuadrant];
					if (bRoamingUnseen) AnnulusRoamingUnseen.Add(It->GetActorLocation());
				}
				if (Distance < 1500.0) ++Local15[LocalQuadrant];
				if (bMoving && Distance < 1000.0) bPressure = true;
				if (Distance < 1500.0)
				{
					State->Engaged.Add(It->GetUniqueID());
					const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Offset.Y, Offset.X)) + 180.0;
					Sectors |= static_cast<uint8>(1u << FMath::Clamp(static_cast<int32>(Yaw / 90.0), 0, 3));
				}
				if (bMoving && Distance < 2500.0) Moving.Add(It->GetActorLocation());
			}
			bool bClump = false;
			for (int32 A = 0; A < Moving.Num() && !bClump; ++A)
			{
				for (int32 B = A + 1; B < Moving.Num() && !bClump; ++B)
				{
					bClump = FVector::Dist2D(Moving[A], Moving[B]) < 250.0;
				}
			}
			// 군집: TwoStage가 분산을 시작하는 기준(10m 안에 자신 포함 3마리, 같은 층)과 같은 기준으로 맵 전체의 움직이는 마네킹을 본다.
			bool bCrowd = false;
			for (int32 A = 0; A < MovingAnywhere.Num() && !bCrowd; ++A)
			{
				int32 Near = 0;
				for (const FVector& Other : MovingAnywhere)
				{
					if (FVector::Dist2D(MovingAnywhere[A], Other) < 1000.0 && FMath::Abs(MovingAnywhere[A].Z - Other.Z) <= 300.0) ++Near;
				}
				bCrowd = Near >= 3;
			}
			if (bPressure) State->PressureSec += Dt;
			if (bClump) State->ClumpSec += Dt;
			if (bCrowd) State->CrowdSec += Dt;
			auto HasGroupOfThree = [](const TArray<FVector>& Points)
			{
				for (const FVector& A : Points)
				{
					int32 Near = 0;
					for (const FVector& B : Points)
					{
						if (FVector::Dist2D(A, B) < 1000.0 && FMath::Abs(A.Z - B.Z) <= 300.0) ++Near;
					}
					if (Near >= 3) return true;
				}
				return false;
			};
			const bool bRoamCrowd = HasGroupOfThree(RoamingUnseen);
			if (bRoamCrowd) State->RoamCrowdSec += Dt;
			{
				const bool bAICrowd = HasGroupOfThree(AICrowdCandidates);
				if (bAICrowd) State->AICrowdSec += Dt;
				if (bRoamCrowd && !bAICrowd) State->AIBlindCrowdSec += Dt;
				TSet<uint32> GroupedNow;
				for (int32 A = 0; A < RoamingUnseen.Num(); ++A)
				{
					int32 Near = 0;
					for (int32 B = 0; B < RoamingUnseen.Num(); ++B)
					{
						if (A == B || FMath::Abs(RoamingUnseen[A].Z - RoamingUnseen[B].Z) > SingleSim::FloorToleranceCm) continue;
						Near += FVector::Dist2D(RoamingUnseen[A], RoamingUnseen[B]) < SingleSim::GroupRadiusCm ? 1 : 0;
					}
					++State->DiagAll[RoamClass[A]][RoamMoving[A]];
					if (Near < 2) continue;
					++State->DiagGrouped[RoamClass[A]][RoamMoving[A]];
					const double PlayerMeters = FVector::Dist2D(RoamingUnseen[A], Here) / 100.0;
					++State->DiagGroupedDist[PlayerMeters < 15.0 ? 0 : PlayerMeters < 30.0 ? 1 : 2];
					GroupedNow.Add(RoamIds[A]);
					if (!State->GroupedSince.Contains(RoamIds[A])) State->GroupedSince.Add(RoamIds[A], Now);
				}
				for (auto Episode = State->GroupedSince.CreateIterator(); Episode; ++Episode)
				{
					if (GroupedNow.Contains(Episode.Key())) continue;
					State->CloseEpisode(Now - Episode.Value());
					Episode.RemoveCurrent();
				}
			}
			const SingleSim::FRoamingDispersionSample RoamSample = SingleSim::MeasureRoamingDispersion(RoamingUnseen);
			const double SampleShare = RoamSample.GroupedShare;
			const double SampleGap = RoamSample.NearestMeanMeters;
			if (SampleShare >= 0.0)
			{
				State->RoamShareSum += SampleShare;
				++State->RoamShareSamples;
			}
			if (SampleGap >= 0.0)
			{
				State->RoamGapSum += SampleGap;
				++State->RoamGapSamples;
			}
			if (HasGroupOfThree(Searching)) State->SearchCrowdSec += Dt;
			for (int32 Index = 0; Index < 4; ++Index) State->TierSum[Index] += TierCount[Index];
			++State->TierSamples;
			// 12-19 시간 흐름: 5초 구간마다 평균(비율 · 거리 · 단계별 마리 수)과 구간 끝의 누적 값(추격 참여 · 포획 · 분산 지시).
			const int32 SeriesIndex = FMath::Max(0, FMath::FloorToInt32((Now - State->StartTime) / 5.0));
			if (State->Series.Num() <= SeriesIndex) State->Series.SetNum(SeriesIndex + 1);
			FState::FSeriesBucket& SeriesBucket = State->Series[SeriesIndex];
			++SeriesBucket.Samples;
			if (bChase)
			{
				const SingleSim::FRoamingDispersionSample AnnulusSample = SingleSim::MeasureRoamingDispersion(AnnulusRoamingUnseen);
				State->Annulus.Add(AnnulusDirections, AnnulusRoamingUnseen, AnnulusSample);
				SeriesBucket.Annulus.Add(AnnulusDirections, AnnulusRoamingUnseen, AnnulusSample);
				FState::FRouteSection& Section = State->RouteSections[State->RouteIndex];
				Section.Annulus.Add(AnnulusDirections, AnnulusRoamingUnseen, AnnulusSample);
				Section.PlayerBounds += Here;
				Section.PressureSeconds += bPressure ? Dt : 0.0;
				Section.TierChanges += TierChangesThisSample;
			}
			if (SampleShare >= 0.0) { SeriesBucket.RoamShare += SampleShare; ++SeriesBucket.RoamShareSamples; }
			if (SampleGap >= 0.0) { SeriesBucket.RoamGap += SampleGap; ++SeriesBucket.RoamGapSamples; }
			SeriesBucket.RoamCrowd += bRoamCrowd ? 1.0 : 0.0;
			SeriesBucket.Crowd += bCrowd ? 1.0 : 0.0;
			SeriesBucket.Pressure += bPressure ? 1.0 : 0.0;
			for (int32 Index = 0; Index < 4; ++Index) SeriesBucket.Tier[Index] += TierCount[Index];
			SeriesBucket.Engaged = State->Engaged.Num();
			SeriesBucket.Catches = State->Catches;
			SeriesBucket.DistAssign = State->DistributionAssignments;
			SeriesBucket.TierChanges += TierChangesThisSample;
			if (Now - State->StartTime >= State->NextQuadAt)
			{
				const TCHAR* QuadSeparator = State->Quad15Text.IsEmpty() ? TEXT("") : TEXT(",");
				State->Quad15Text += FString::Printf(TEXT("%s%d/%d/%d/%d"), QuadSeparator, Quad15[0], Quad15[1], Quad15[2], Quad15[3]);
				State->QuadFloorText += FString::Printf(TEXT("%s%d/%d/%d/%d"), QuadSeparator, QuadFloor[0], QuadFloor[1], QuadFloor[2], QuadFloor[3]);
				State->Local15Text += FString::Printf(TEXT("%s%d/%d/%d/%d"), QuadSeparator, Local15[0], Local15[1], Local15[2], Local15[3]);
				State->LocalFloorText += FString::Printf(TEXT("%s%d/%d/%d/%d"), QuadSeparator, LocalFloor[0], LocalFloor[1], LocalFloor[2], LocalFloor[3]);
				State->PrimaryLocalText += FString::Printf(TEXT("%s%d/%d/%d/%d"), QuadSeparator, PrimaryLocal[0], PrimaryLocal[1], PrimaryLocal[2], PrimaryLocal[3]);
				State->NextQuadAt += 10.0;
			}
			if (Sectors != 0)
			{
				State->SurroundSum += FMath::CountBits(Sectors);
				++State->SurroundSamples;
			}
		}

		// 봇 플레이어 이동: 경유지 → 탈출구 순서로 NavMesh 길을 따라 걷는다.
		if (State->RouteIndex < State->Route.Num() - 1 && FVector::Dist2D(Here, State->Route[State->RouteIndex]) < 150.0)
		{
			++State->RouteIndex;
			State->Path.Reset();
		}
		const FVector Target = State->Route[State->RouteIndex];
		if (State->Path.Num() == 0 || Now >= State->NextPathAt)
		{
			const UNavigationPath* NavPath = UNavigationSystemV1::FindPathToLocationSynchronously(World, Here, Target, Player);
			State->Path = NavPath && NavPath->IsValid() ? NavPath->PathPoints : TArray<FVector>();
			State->NextPoint = 1;
			State->NextPathAt = Now + 1.0;
		}
		while (State->NextPoint < State->Path.Num() && FVector::Dist2D(State->Path[State->NextPoint], Here) < 80.0)
		{
			++State->NextPoint;
		}
		// 3초 동안 1m도 못 가면 옆으로 1초 비켜 걷고 길을 다시 찾는다.
		if (FVector::Dist2D(Here, State->ProgressSpot) > 100.0)
		{
			State->ProgressSpot = Here;
			State->ProgressAt = Now;
		}
		else if (Now - State->ProgressAt > 3.0 && Now > State->SidestepUntil)
		{
			const FVector Forward = State->NextPoint < State->Path.Num()
				? (State->Path[State->NextPoint] - Here).GetSafeNormal2D() : Player->GetActorForwardVector();
			State->Sidestep = Forward.RotateAngleAxis(FMath::RandBool() ? 90.0 : -90.0, FVector::UpVector);
			State->SidestepUntil = Now + 1.0;
			State->NextPathAt = Now + 1.0;
			State->ProgressAt = Now;
		}
		const FVector Direction = Now < State->SidestepUntil
			? State->Sidestep
			: ((State->NextPoint < State->Path.Num() ? State->Path[State->NextPoint] : Target) - Here).GetSafeNormal2D();

		// 뒤돌아보기(-SingleSimLookBack): 안 보이는 곳에서 움직이는(= 발소리가 나는) 마네킹이 15m 안에 있으면 그쪽을 1초 본다.
		// 파트너 시야가 그 마네킹을 멈춰 두면 발소리가 없으므로 돌아볼 일이 줄어든다. 걷는 방향은 그대로다.
		// 발소리가 난 순간(LookDecisions)은 뒤를 보지 않는 봇도 같은 규칙(3초에 한 번)으로 센다. 실제로 돌아보는 것만 -SingleSimLookBack일 때다.
		if (Now >= State->LookUntil && Now >= State->LookCooldownUntil)
		{
			for (TActorIterator<AMannequinAICharacter> It(World); It; ++It)
			{
				const FVector Offset = It->GetActorLocation() - Here;
				if (It->IsObservedByPlayer() || FMath::Abs(Offset.Z) > 300.0 || Offset.SizeSquared2D() > FMath::Square(1500.0) ||
					It->GetVelocity().SizeSquared2D() <= FMath::Square(50.0))
				{
					continue;
				}
				if (bLookBack)
				{
					State->LookYaw = Offset.Rotation().Yaw;
					State->LookUntil = Now + 1.0;
				}
				State->LookCooldownUntil = Now + 3.0;
				++State->LookDecisions;
				break;
			}
		}
		if (!Direction.IsNearlyZero())
		{
			Player->AddMovementInput(Direction, 1.0f);
		}
		if (Controller)
		{
			const double Yaw = Now < State->LookUntil ? State->LookYaw : Direction.Rotation().Yaw;
			if (Now < State->LookUntil || !Direction.IsNearlyZero()) Controller->SetControlRotation(FRotator(0.0, Yaw, 0.0));
		}
		return false;
	}));
	return true;
}
#endif
