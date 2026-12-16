// File: Source/ProjectProject01Editor/Private/ProjectPartnerCompareSimulationTests.cpp
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "HelperRearGuardCharacter.h"
#include "PlayerCharacter.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Components/BoxComponent.h"
#include "Engine/Level.h"
#include "Engine/TriggerBox.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"

// 제안서 비교 실험(이슈 #69)의 봇 판: 싱글 맵(LevelTest01)에서 봇이 플레이어를 몰고 탈출구로 걸어가고, 파트너는
// 반응형 또는 단순 동행으로 따라간다. 봇 플레이어는 걷는 방향만 보고 뒤를 돌아보지 않으므로 등 뒤는 파트너에게 맡겨진다.
// 정규 테스트가 아니다. 필요할 때만 실행한다. 예:
//   Automation RunTests ProjectProject01.Simulation.PartnerCompare
// 판마다 Saved/PartnerMetrics/PartnerMetricsBot.csv에 한 줄, 로그에 "[PartnerSim]" 한 줄이 남는다.
// -PartnerSimDilation=4(시간 배속), -PartnerSimLimit=600(판당 게임 시간 상한, 초).
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectPartnerCompareSimulationTest, "ProjectProject01.Simulation.PartnerCompare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FProjectPartnerCompareSimulationTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	// 두 조건을 판마다 번갈아 둬서 중간에 멈춰도 판 수가 비슷하게 남는다.
	for (int32 Run = 1; Run <= 30; ++Run)
	{
		for (const TCHAR* Mode : {TEXT("Reactive"), TEXT("Simple")})
		{
			const FString Name = FString::Printf(TEXT("%s.Run%02d"), Mode, Run);
			Names.Add(Name);
			Commands.Add(Name);
		}
	}
}

bool FProjectPartnerCompareSimulationTest::RunTest(const FString& Parameter)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress())
	{
		AddError(TEXT("Stop PIE before the partner comparison simulation"));
		return false;
	}
	const EHelperPartnerMode Mode = Parameter.StartsWith(TEXT("Simple"))
		? EHelperPartnerMode::SimpleFollow
		: EHelperPartnerMode::Reactive;
	float Dilation = 4.0f;
	FParse::Value(FCommandLine::Get(), TEXT("PartnerSimDilation="), Dilation);
	Dilation = FMath::Clamp(Dilation, 1.0f, 8.0f);
	float LimitSeconds = 600.0f;
	FParse::Value(FCommandLine::Get(), TEXT("PartnerSimLimit="), LimitSeconds);
	// -PartnerSimMap=ShutterGeneratorTestLevel: 다른 싱글 맵(방화셔터 맵)에서 잰다.
	// -PartnerSimExitFrom=LevelTest01: 그 맵의 탈출구(TriggerBox, 위치 · 회전 · 크기)를 같은 좌표로 복사해 넣는다.
	// 복사는 이번 PIE 월드에만 하고 저장된 맵은 바꾸지 않는다.
	FString MapName = TEXT("LevelTest01");
	FParse::Value(FCommandLine::Get(), TEXT("PartnerSimMap="), MapName);
	FString ExitFrom;
	FParse::Value(FCommandLine::Get(), TEXT("PartnerSimExitFrom="), ExitFrom);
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
					UE_LOG(LogTemp, Display, TEXT("[PartnerSim] Copied escape trigger at %s extent %s"),
						*ExitTransforms[Index].GetLocation().ToString(), *ExitExtents[Index].ToString());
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
		TWeakObjectPtr<APlayerCharacter> Player;
		TWeakObjectPtr<AHelperRearGuardCharacter> Helper;
		FVector Goal = FVector::ZeroVector;
		TArray<FVector> Path;
		int32 NextPoint = 0;
		double NextPathAt = 0.0;
		FVector ProgressSpot = FVector::ZeroVector;
		double ProgressAt = 0.0;
		double SidestepUntil = -1.0;
		FVector Sidestep = FVector::ZeroVector;
	};
	const auto State = MakeShared<FState>();
	State->WallStart = FPlatformTime::Seconds();
	const double Deadline = State->WallStart + 90.0 + LimitSeconds / Dilation;

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, Mode, Dilation, LimitSeconds, Parameter,
		MapName]()
	{
		auto End = [this]()
		{
			GEditor->RequestEndPlayMap();
			const double Stop = FPlatformTime::Seconds() + 20.0;
			AddCommand(new FFunctionLatentCommand([this, Stop]()
			{
				if (!GEditor->IsPlaySessionInProgress()) return true;
				if (FPlatformTime::Seconds() < Stop) return false;
				AddError(TEXT("Partner simulation PIE failed to stop"));
				return true;
			}));
		};
		auto Report = [State, Parameter, Mode](const TCHAR* Result)
		{
			const AHelperRearGuardCharacter* Helper = State->Helper.Get();
			if (!Helper) return;
			const FHelperPartnerMetrics& Metrics = Helper->GetPartnerMetrics();
			const double Cover = Metrics.GetBlindThreatSeconds() > 0.0
				? 100.0 * Metrics.GetCoveredSeconds() / Metrics.GetBlindThreatSeconds() : 0.0;
			UE_LOG(LogTemp, Display,
				TEXT("[PartnerSim] Run=%s Mode=%s Result=%s Duration=%.0f BlindSec=%.1f CoverPct=%.1f Separations=%d SeparatedSec=%.1f DeathsLost=%d"),
				*Parameter, FHelperPartnerMetrics::ModeName(Mode), Result, Metrics.GetDurationSeconds(),
				Metrics.GetBlindThreatSeconds(), Cover, Metrics.GetSeparationCount(), Metrics.GetSeparatedSeconds(),
				Metrics.GetDeathsLost());
		};
		auto ResultName = [State]()
		{
			const APlayerCharacter* Player = State->Player.Get();
			if (!Player) return TEXT("Quit");
			if (Player->HasEscapedSinglePlayer()) return TEXT("Escaped");
			return (Player->HasSinglePlayerResult() || Player->IsGameOver()) ? TEXT("Caught") : TEXT("Timeout");
		};

		UWorld* World = GEditor->PlayWorld;
		if (FPlatformTime::Seconds() > Deadline)
		{
			if (AHelperRearGuardCharacter* Helper = State->Helper.Get(); Helper && !Helper->HasWrittenPartnerMetrics())
			{
				Helper->EndPartnerMetricsRun(TEXT("Timeout"));
			}
			Report(TEXT("Timeout"));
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
				AddError(FString::Printf(TEXT("Partner simulation needs player=%d helper=%d exit=%d"), Player != nullptr,
					Helper != nullptr, Exit != nullptr));
				End();
				return true;
			}
			FNavLocation OnNav;
			UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			const bool bExitOnNav = Nav && Nav->ProjectPointToNavigation(Exit->GetActorLocation(), OnNav, FVector(500.0, 500.0, 500.0));
			State->Goal = bExitOnNav ? OnNav.Location : Exit->GetActorLocation();
			// 다른 맵에서 복사한 탈출구는 길이 끊겨 있을 수 있어 처음에 한 번 남긴다(끊겨 있으면 그 판은 Timeout이 된다).
			const UNavigationPath* FirstPath = UNavigationSystemV1::FindPathToLocationSynchronously(
				World, Player->GetActorLocation(), State->Goal, Player);
			UE_LOG(LogTemp, Display, TEXT("[PartnerSim] Start=%s Exit=%s ExitOnNavMesh=%d PathFound=%d Partial=%d PathLength=%.0f"),
				*Player->GetActorLocation().ToString(), *Exit->GetActorLocation().ToString(), bExitOnNav,
				FirstPath && FirstPath->IsValid(), FirstPath && FirstPath->IsPartial(),
				FirstPath && FirstPath->IsValid() ? FirstPath->GetPathLength() : -1.0);
			// 모드를 먼저 정한 뒤 기록을 켠다(기록 시작 뒤 바꾸면 "판 중 전환"으로 남는다).
			Helper->SetPartnerMode(Mode);
			Helper->EnablePartnerMetricsForBotRun();
			if (AWorldSettings* Settings = World->GetWorldSettings()) Settings->SetTimeDilation(Dilation);
			State->Player = Player;
			State->Helper = Helper;
			State->ProgressSpot = Player->GetActorLocation();
			State->ProgressAt = World->GetTimeSeconds();
			State->bInitialized = true;
			return false;
		}

		APlayerCharacter* Player = State->Player.Get();
		AHelperRearGuardCharacter* Helper = State->Helper.Get();
		if (!Player || !Helper)
		{
			AddError(TEXT("Partner simulation lost the player or helper"));
			End();
			return true;
		}
		if (Helper->HasWrittenPartnerMetrics())
		{
			Report(ResultName());
			End();
			return true;
		}
		// 결과가 나면 파트너가 다음 틱에 기록하므로 기다린다.
		if (Player->HasSinglePlayerResult() || Player->IsGameOver()) return false;
		const double Now = World->GetTimeSeconds();
		if (Now > LimitSeconds)
		{
			Helper->EndPartnerMetricsRun(TEXT("Timeout"));
			Report(TEXT("Timeout"));
			End();
			return true;
		}

		// 봇 플레이어: 탈출구까지 NavMesh 길을 따라 걷고, 걷는 방향만 본다(뒤돌아보지 않는다).
		const FVector Here = Player->GetActorLocation();
		if (State->Path.Num() == 0 || Now >= State->NextPathAt)
		{
			const UNavigationPath* NavPath = UNavigationSystemV1::FindPathToLocationSynchronously(World, Here, State->Goal, Player);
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
		FVector Direction = Now < State->SidestepUntil
			? State->Sidestep
			: ((State->NextPoint < State->Path.Num() ? State->Path[State->NextPoint] : State->Goal) - Here).GetSafeNormal2D();
		if (!Direction.IsNearlyZero())
		{
			Player->AddMovementInput(Direction, 1.0f);
			if (Controller) Controller->SetControlRotation(FRotator(0.0, Direction.Rotation().Yaw, 0.0));
		}
		return false;
	}));
	return true;
}
#endif
