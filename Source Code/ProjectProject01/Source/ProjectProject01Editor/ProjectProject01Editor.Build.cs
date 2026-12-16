// File: Source/ProjectProject01Editor/ProjectProject01Editor.Build.cs
// Target: ProjectProject01Editor Win64 Development, Unreal Engine 5.9

using UnrealBuildTool;

public class ProjectProject01Editor : ModuleRules
{
	public ProjectProject01Editor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ProjectProject01" });
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AssetTools", "ContentBrowser", "EditorFramework", "HTTP", "InputCore", "Json", "LevelEditor", "MaterialEditor", "NavigationSystem", "NetworkReplayStreaming", "RenderCore", "Slate", "SlateCore", "ToolMenus", "UMG", "UnrealEd"
		});
	}
}
