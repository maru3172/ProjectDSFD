// File: Source/ProjectProject01/Private/ProjectPackagedIntroTest.cpp
// Target: ProjectDFSD Development Win64 (packaged client), see Tools/ProjectProject01SmokeTest/RunPackagedIntro.ps1
// 2026-12-23: the single-player intro in the cooked, packaged client at a given window size. Runs the same drive and checks as
// the editor test ProjectProject01.Editor.SingleIntroFlow (FProjectSingleIntroFlowCheck), then logs the viewport size, how long
// the intro took and its frame times, and saves real viewport screenshots (with UI) at the main moments.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProjectSingleIntroFlowCheck.h"
#include "UnrealClient.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FProjectPackagedIntroTest, "ProjectProject01.SinglePlayer.PackagedIntroFlow",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FProjectPackagedIntroTest::GetTests(TArray<FString>& Names, TArray<FString>& Parameters) const
{
	if (FParse::Param(FCommandLine::Get(), TEXT("ProjectPackagedIntro")))
	{
		Names.Add(TEXT("IntroToTitle"));
		Parameters.Add(TEXT("IntroToTitle"));
	}
}

bool FProjectPackagedIntroTest::RunTest(const FString&)
{
	struct FState
	{
		FProjectSingleIntroFlowCheck::FProgress Progress;
		bool bOpened = false;
		double StartedAt = 0;
		int32 LastShotStep = -1;
		bool bAlarmShot = false;
		TArray<float> FrameMs;
	};
	FString ShotDir = FPaths::ProjectSavedDir() / TEXT("PackagedIntroQA");
	FParse::Value(FCommandLine::Get(), TEXT("ProjectPackagedIntroShots="), ShotDir);
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 180.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline, ShotDir]()
	{
		FState& S = State.Get();
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Packaged intro timed out at step %d"), S.Progress.Step));
			return true;
		}
		UWorld* World = GEngine ? GEngine->GetCurrentPlayWorld() : nullptr;
		if (!World || !World->HasBegunPlay()) return false;
		if (!S.bOpened)
		{
			if (!World->GetMapName().EndsWith(TEXT("SinglePlayerIntro")))
			{
				// Started on the game's first map: stay there a few seconds, as a player on the title would, then open the intro.
				if (World->GetTimeSeconds() < 5.0) return false;
				S.bOpened = true;
				AddInfo(FString::Printf(TEXT("[PackagedIntro] OpenedFrom=%s"), *World->GetMapName()));
				UGameplayStatics::OpenLevel(World, TEXT("/Game/MyProject/Level/SinglePlayerIntro"));
				return false;
			}
			S.bOpened = true;
		}
		if (S.StartedAt == 0)
		{
			if (!World->GetMapName().EndsWith(TEXT("SinglePlayerIntro"))) return false;
			S.StartedAt = FPlatformTime::Seconds();
			FIntPoint Size(0, 0);
			if (GEngine->GameViewport && GEngine->GameViewport->Viewport) Size = GEngine->GameViewport->Viewport->GetSizeXY();
			AddInfo(FString::Printf(TEXT("[PackagedIntro] Viewport=%dx%d"), Size.X, Size.Y));
		}
		else
		{
			S.FrameMs.Add(FApp::GetDeltaTime() * 1000.0);
		}
		const auto Shot = [&ShotDir, &S](const FString& Name)
		{
			FScreenshotRequest::RequestScreenshot(ShotDir / FString::Printf(TEXT("%02d_%s.png"), S.Progress.Step, *Name), true, false);
		};
		// Real viewport screenshots with the UI at the main moments (opening, alarm with cinematic bars, finale, title).
		const int32 Step = S.Progress.Step;
		if (Step != S.LastShotStep && (Step == 1 || Step == 15 || Step == 17 || Step == 19))
		{
			S.LastShotStep = Step;
			Shot(Step == 1 ? TEXT("Opening") : Step == 15 ? TEXT("BeforeFinale") : Step == 17 ? TEXT("Finale") : TEXT("Title"));
		}
		if (!S.bAlarmShot && S.Progress.bCheckedAlarmOrder)
		{
			S.bAlarmShot = true;
			Shot(TEXT("Alarm"));
		}
		if (S.FrameMs.Num() == 90)
		{
			// The opening fade runs in the first 2.25 s; record how smooth those frames were (12-23: long frames there in a cold start).
			FString First;
			for (const float Ms : S.FrameMs) First += FString::Printf(TEXT("%.0f "), Ms);
			AddInfo(FString::Printf(TEXT("[PackagedIntro] First90FramesMs=%s"), *First.TrimEnd()));
		}
		if (!FProjectSingleIntroFlowCheck::Tick(*this, World, S.Progress)) return false;
		TArray<float> Sorted = S.FrameMs;
		Sorted.Sort();
		const auto At = [&Sorted](double P) { return Sorted.IsEmpty() ? 0.f : Sorted[FMath::Min(Sorted.Num() - 1, static_cast<int32>(P * Sorted.Num()))]; };
		double Sum = 0; int32 Over33 = 0, Over50 = 0;
		for (const float Ms : Sorted) { Sum += Ms; Over33 += Ms > 33.4f; Over50 += Ms > 50.f; }
		AddInfo(FString::Printf(TEXT("[PackagedIntro] Done Seconds=%.1f Frames=%d AvgMs=%.2f P50Ms=%.2f P95Ms=%.2f P99Ms=%.2f MaxMs=%.1f Over33=%d Over50=%d"),
			FPlatformTime::Seconds() - S.StartedAt, Sorted.Num(), Sorted.IsEmpty() ? 0.0 : Sum / Sorted.Num(), At(.5), At(.95), At(.99),
			Sorted.IsEmpty() ? 0.f : Sorted.Last(), Over33, Over50));
		return true;
	}));
	return true;
}
#endif
