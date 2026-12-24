// File: Source/ProjectProject01/Public/ProjectSingleIntroFlowCheck.h
// Target: ProjectDFSDEditor / ProjectDFSD Development Win64 (automation builds only)
// Drives the single-player intro from its first frame to the title and checks it on the way. Shared by the editor PIE test
// (ProjectProject01.Editor.SingleIntroFlow) and the packaged client test (ProjectProject01.SinglePlayer.PackagedIntroFlow),
// so both builds run exactly the same steps (2026-12-23).
#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"

class FAutomationTestBase;
class UWorld;

struct PROJECTPROJECT01_API FProjectSingleIntroFlowCheck
{
	struct FProgress
	{
		int32 Step = 0;
		float ResumeAt = 0;
		bool bCapturedLastLight = false;
		bool bCapturedWideShot = false;
		bool bCapturedLastAfterglow = false;
		bool bCheckedFirePhone = false;
		bool bCheckedInjuryMask = false;
		bool bCheckedHatShot = false;
		bool bCheckedOpeningBlack = false;
		bool bCheckedOpeningReveal = false;
		bool bCheckedHeldHat = false;
		bool bCheckedHatStow = false;
		bool bCheckedAlarmOrder = false;
		bool bSawTitleReveal = false;
		bool bSawPartiallyRevealedTitle = false;
		float PhoneWalkSpeed = 0.f;
		FRotator ApproachView = FRotator::ZeroRotator;
	};

	/** Runs one frame of the drive in the given play world. True once the title was reached and checked. */
	static bool Tick(FAutomationTestBase& Test, UWorld* World, FProgress& State);
};
#endif
