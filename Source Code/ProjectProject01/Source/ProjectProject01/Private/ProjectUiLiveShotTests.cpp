#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_SERVER
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

/**
 * Real screens from a running game, not widgets drawn on their own. Start the map to look at with -game and give a UTF-8 script:
 *   -UiShotScript=C:/…/steps.txt    one step per line: wait 3 | shot name | click caption | key Escape | exec console command
 * Pictures go to Saved/UILiveShots. Without a script there is nothing to look at and the check says so.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectUiLiveShotTest, "ProjectProject01.UILiveShot",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FProjectUiLiveShotTest::RunTest(const FString&)
{
	FString File;
	TArray<FString> Lines;
	if (!FParse::Value(FCommandLine::Get(), TEXT("-UiShotScript="), File)) { AddInfo(TEXT("No -UiShotScript given: nothing to photograph.")); return true; }
	if (!TestTrue(TEXT("The script of steps can be read"), FFileHelper::LoadFileToStringArray(Lines, *File))) return false;
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UILiveShots"));
	IFileManager::Get().MakeDirectory(*Directory, true);

	struct FRun { TArray<FString> Steps; int32 Next = 0; double Until = 0; FString Awaited; double AwaitedSince = 0; };
	const auto Run = MakeShared<FRun>();
	for (const FString& Line : Lines) if (const FString Step = Line.TrimStartAndEnd(); !Step.IsEmpty() && !Step.StartsWith(TEXT("#"))) Run->Steps.Add(Step);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run, Directory]()
	{
		const double Now = FPlatformTime::Seconds();
		if (!Run->Awaited.IsEmpty())
		{
			// The picture is written at the end of a later frame; the next step must not change the screen before that.
			if (IFileManager::Get().FileSize(*Run->Awaited) > 0) Run->Awaited.Reset();
			else if (Now - Run->AwaitedSince > 15) { AddError(FString::Printf(TEXT("No picture was written: %s"), *Run->Awaited)); Run->Awaited.Reset(); }
			return false;
		}
		if (Now < Run->Until) return false;
		if (!Run->Steps.IsValidIndex(Run->Next)) return true;
		FString Verb, Rest;
		if (!Run->Steps[Run->Next].Split(TEXT(" "), &Verb, &Rest)) Verb = Run->Steps[Run->Next];
		++Run->Next;
		if (Verb == TEXT("wait")) { Run->Until = Now + FMath::Clamp(FCString::Atod(*Rest), 0., 120.); return false; }
		if (Verb == TEXT("shot"))
		{
			Run->Awaited = Directory / Rest + TEXT(".png"); Run->AwaitedSince = Now;
			IFileManager::Get().Delete(*Run->Awaited, false, true, true);
			FScreenshotRequest::RequestScreenshot(Run->Awaited, true, false);
			return false;
		}
		UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (!World) { AddError(TEXT("There is no game world to act in")); return true; }
		if (Verb == TEXT("exec")) { GEngine->Exec(World, *Rest); Run->Until = Now + .3; return false; }
		if (Verb == TEXT("key"))
		{
			const FKey Key(*Rest);
			if (!TestTrue(FString::Printf(TEXT("%s is a key"), *Rest), Key.IsValid())) return false;
			// Through the viewport client, as a key pressed by the player would arrive.
			if (auto* Viewport = GEngine->GameViewport->Viewport)
				for (const EInputEvent Event : {IE_Pressed, IE_Released}) GEngine->GameViewport->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Pressed ? 1.f : 0.f, 1, FInputDeviceId::CreateFromInternalId(0), false, Viewport));
			Run->Until = Now + .3; return false;
		}
		if (Verb == TEXT("click"))
		{
			// The button the player would read: shown, usable, and carrying exactly these words.
			for (TObjectIterator<UButton> It; It; ++It)
			{
				if (It->GetWorld() != World || !It->GetCachedWidget() || !It->IsVisible() || !It->GetIsEnabled()) continue;
				const auto* Caption = Cast<UTextBlock>(It->GetContent());
				if (!Caption || Caption->GetText().ToString() != Rest) continue;
				It->OnClicked.Broadcast(); Run->Until = Now + .5; return false;
			}
			AddError(FString::Printf(TEXT("No usable button says \"%s\""), *Rest)); return false;
		}
		AddError(FString::Printf(TEXT("Unknown step: %s"), *Run->Steps[Run->Next - 1]));
		return false;
	}));
	return true;
}
#endif
