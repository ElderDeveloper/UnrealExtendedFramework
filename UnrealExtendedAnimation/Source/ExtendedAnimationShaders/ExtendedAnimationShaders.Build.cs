// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedAnimationShaders : ModuleRules
{
	public ExtendedAnimationShaders(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new[] {
			"CoreUObject", "Engine", "Projects", "ExtendedFoundation", "RHI", "RenderCore", "Renderer"
		});
	}
}
