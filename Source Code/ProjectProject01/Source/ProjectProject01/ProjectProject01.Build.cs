// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class ProjectProject01 : ModuleRules
{
	public ProjectProject01(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "NavigationSystem", "AIModule", "UMG", "AudioMixer", "VoiceChat", "PhysicsCore" });

		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "HTTP", "Json", "JsonUtilities", "RenderCore", "RHI", "Slate", "SlateCore", "EOSVoiceChat", "EOSShared", "EOSSDK", "AudioCaptureCore", "AudioCapture" });

        PrivateDependencyModuleNames.Add("ImageWrapper");
        PrivateDependencyModuleNames.Add("PhysicsCore");
        PrivateDependencyModuleNames.Add("Chaos");	// 1층 프레임의 실제 충돌 삼각형과 외부 면 번호를 읽는다.
        PrivateDependencyModuleNames.Add("AudioExtensions");
		PrivateDependencyModuleNames.Add("NetworkReplayStreaming");
		DynamicallyLoadedModuleNames.Add("LocalFileNetworkReplayStreaming");
		if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.Add("iphlpapi.lib");
		if (Target.Type != TargetType.Server) PrivateDependencyModuleNames.Add("MoviePlayer");
		// Community panels use the existing HTTP/Json/Slate dependencies above (also in packaged clients).

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
