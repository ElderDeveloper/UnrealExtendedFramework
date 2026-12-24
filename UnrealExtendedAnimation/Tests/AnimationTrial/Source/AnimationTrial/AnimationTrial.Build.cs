// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;
public class AnimationTrial : ModuleRules
{
	public AnimationTrial(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation", "ExtendedAnimation", "ExtendedAnimationShaders", "RenderCore", "Renderer", "RHI" });
	}
}
