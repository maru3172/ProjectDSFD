#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "ProjectProject01TutorialEditorLibrary.h"
#include "ProjectSingleIntroFlowCheck.h"

// The drive and every check live in ProjectSingleIntroFlowCheck (game module) since 12-23, shared with the packaged client test.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectSingleIntroPIETest, "ProjectProject01.Editor.SingleIntroFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectSingleIntroPIETest::RunTest(const FString&)
{
	if (!GEditor || GEditor->IsPlaySessionInProgress()) return false;
	auto Request = UProjectProject01TutorialEditorLibrary::MakePracticeRequest();
	Request.GlobalMapOverride = TEXT("/Game/MyProject/Level/SinglePlayerIntro");
	Request.GameModeOverride = nullptr;
	GEditor->RequestPlaySession(Request);
	GEditor->StartQueuedPlaySessionRequest();

	const auto State = MakeShared<FProjectSingleIntroFlowCheck::FProgress>();
	const double Deadline = FPlatformTime::Seconds() + 130.;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Deadline]()
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Single intro timed out at step %d"), State->Step));
			GEditor->RequestEndPlayMap();
			return true;
		}
		if (!FProjectSingleIntroFlowCheck::Tick(*this, GEditor->PlayWorld, *State)) return false;
		GEditor->RequestEndPlayMap();
		return true;
	}));
	return true;
}
#endif
