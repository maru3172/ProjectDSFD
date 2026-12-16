// File: Source/ProjectProject01Editor/Private/ProjectPartnerModeKeyPIETest.cpp
// Target: ProjectProject01Editor Win64, Unreal Engine 5.9
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectProject01LoginWidget.h"
#include "HelperRearGuardCharacter.h"
#include "PlayerCharacter.h"
#include "Blueprint/WidgetTree.h"
#include "Components/InputComponent.h"
#include "Components/TextBlock.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectIterator.h"

// 싱글 맵 실제 플레이(PIE)에서 F7이 묶여 있고, 누르면 파트너가 반응형 ↔ 단순 동행으로 바뀌며 화면 알림이 뜨는지 확인한다(이슈 #69).
// 키 입력은 플레이어 입력 컴포넌트에 실제로 묶인 F7 바인딩을 그대로 실행한다(엔진이 키를 받았을 때 부르는 것과 같은 함수).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectPartnerModeKeyPIETest, "ProjectProject01.Editor.PartnerModeKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace PartnerModeKeyTest
{
	/** 화면에 떠 있는 알림 중 Text가 들어 있는 것이 있는지. */
	bool IsNoticeShown(const UWorld* World, const FString& Text)
	{
		for (TObjectIterator<UProjectProject01TransientNoticeWidget> It; It; ++It)
		{
			if (It->GetWorld() != World || !It->IsInViewport() || !It->WidgetTree) continue;
			bool bFound = false;
			It->WidgetTree->ForEachWidget([&bFound, &Text](UWidget* Widget)
			{
				if (const UTextBlock* Block = Cast<UTextBlock>(Widget); Block && Block->GetText().ToString().Contains(Text)) bFound = true;
			});
			if (bFound) return true;
		}
		return false;
	}

	/** 플레이어 입력에 묶인 F7(누를 때) 바인딩을 실행한다. 바인딩이 없으면 false. */
	bool PressF7(APlayerCharacter* Player)
	{
		UInputComponent* Input = Player ? Player->InputComponent.Get() : nullptr;
		if (!Input) return false;
		for (FInputKeyBinding& Binding : Input->KeyBindings)
		{
			if (Binding.Chord.Key == EKeys::F7 && Binding.KeyEvent == IE_Pressed)
			{
				Binding.KeyDelegate.Execute(EKeys::F7);
				return true;
			}
		}
		return false;
	}
}

bool FProjectPartnerModeKeyPIETest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress())
	{
		AddError(TEXT("Stop PIE before the partner mode key test"));
		return false;
	}
	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.GlobalMapOverride = TEXT("/Game/MyProject/Level/LevelTest01");
	Request.GameModeOverride = nullptr;
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();

	enum class EStep : uint8 { Ready, FirstPress, SecondPress };
	struct FState { EStep Step = EStep::Ready; double At = 0.0; };
	const auto State = MakeShared<FState>();
	const double Deadline = FPlatformTime::Seconds() + 90.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline]()
	{
		auto End = [this]()
		{
			GEditor->RequestEndPlayMap();
			const double Stop = FPlatformTime::Seconds() + 20.0;
			AddCommand(new FFunctionLatentCommand([this, Stop]()
			{
				if (!GEditor->IsPlaySessionInProgress()) return true;
				if (FPlatformTime::Seconds() < Stop) return false;
				AddError(TEXT("Partner mode key PIE failed to stop"));
				return true;
			}));
			return true;
		};
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Partner mode key test stalled at step %d"), static_cast<int32>(State->Step)));
			return End();
		}
		UWorld* World = GEditor->PlayWorld;
		if (!World || !World->HasBegunPlay() || World->GetTimeSeconds() < 1.5) return false;
		APlayerController* Controller = World->GetFirstPlayerController();
		APlayerCharacter* Player = Controller ? Cast<APlayerCharacter>(Controller->GetPawn()) : nullptr;
		AHelperRearGuardCharacter* Helper = nullptr;
		for (TActorIterator<AHelperRearGuardCharacter> It(World); It; ++It) { Helper = *It; break; }
		if (!Player || !Helper) return false;
		const double Now = World->GetTimeSeconds();

		switch (State->Step)
		{
		case EStep::Ready:
			// 이번 에디터 실행에서 전에 고른 모드가 남아 있을 수 있으니 반응형에서 시작한다.
			Helper->SetPartnerMode(EHelperPartnerMode::Reactive, true);
			if (!TestTrue(TEXT("F7 is bound for single play"), PartnerModeKeyTest::PressF7(Player))) return End();
			State->Step = EStep::FirstPress;
			State->At = Now;
			return false;
		case EStep::FirstPress:
			if (Now - State->At < 0.3) return false;
			TestTrue(TEXT("First F7 switches the partner to simple follow"), Helper->GetPartnerMode() == EHelperPartnerMode::SimpleFollow);
			TestTrue(TEXT("Simple follow notice is on screen"), PartnerModeKeyTest::IsNoticeShown(World, TEXT("단순 동행")));
			PartnerModeKeyTest::PressF7(Player);
			State->Step = EStep::SecondPress;
			State->At = Now;
			return false;
		case EStep::SecondPress:
			if (Now - State->At < 0.3) return false;
			TestTrue(TEXT("Second F7 switches back to reactive"), Helper->GetPartnerMode() == EHelperPartnerMode::Reactive);
			TestTrue(TEXT("Reactive notice is on screen"), PartnerModeKeyTest::IsNoticeShown(World, TEXT("반응형")));
			return End();
		}
		return false;
	}));
	return true;
}
#endif
