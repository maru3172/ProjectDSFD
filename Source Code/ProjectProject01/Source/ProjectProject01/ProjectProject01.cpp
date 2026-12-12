// Copyright Epic Games, Inc. All Rights Reserved.

#include "ProjectProject01.h"

#include "Internationalization/StringTableRegistry.h"
#include "Modules/ModuleManager.h"
#include "ProjectDFSDBranding.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "Misc/Paths.h"
#include "HAL/IConsoleManager.h"
#include "Engine/UserInterfaceSettings.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

class FProjectProject01Module final : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FDefaultGameModuleImpl::StartupModule();
		// TSR reads this engine reference CVar on the render thread (5.9: TemporalSuperResolution.cpp). UE 5.8 registered
		// it without ECVF_RenderThreadSafe, so enabling the shadow-value path here orders future writes on that thread.
		// UE 5.9 already registers it with the flag (MotionVectorSimulation.cpp), so this adds nothing there; kept so the
		// guarantee does not depend on the engine version. Preserve the current value and all priority/config flags.
		if (IConsoleVariable* MotionVectors = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionVectorSimulation")))
		{
			MotionVectors->SetFlags(static_cast<EConsoleVariableFlags>(MotionVectors->GetFlags() | ECVF_RenderThreadSafe));
		}
		if (FPlatformProperties::RequiresCookedData() && !IsRunningDedicatedServer())
		{
			const FString Legacy = FString(FPlatformProcess::UserSettingsDir()) / TEXT("ProjectProject01/Saved");
			if (!ProjectDFSDBranding::ImportLegacyUserData(Legacy, FPaths::ProjectSavedDir()))
				UE_LOG(LogTemp, Warning, TEXT("ProjectDFSD: previous user data import was incomplete; original data is unchanged."));
		}
		// Offscreen automation has no OS cursor to build image cursors from, so the engine would log an error
		// for each one (Content/Slate/Cursors) and fail every PIE test. Real windows keep the game's cursors.
		if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")))
			GetMutableDefault<UUserInterfaceSettings>()->HardwareCursors.Reset();
		LOCTABLE_FROMFILE_GAME(
			"ProjectProject01UI", "ProjectProject01.UI", "Localization/ProjectProject01UI.csv");
	}

	virtual void ShutdownModule() override
	{
		FStringTableRegistry::Get().UnregisterStringTable(TEXT("ProjectProject01UI"));
		FDefaultGameModuleImpl::ShutdownModule();
	}
};

// The script module name stays stable for existing Blueprint and save references.
IMPLEMENT_PRIMARY_GAME_MODULE(FProjectProject01Module, ProjectProject01, "ProjectDFSD");
