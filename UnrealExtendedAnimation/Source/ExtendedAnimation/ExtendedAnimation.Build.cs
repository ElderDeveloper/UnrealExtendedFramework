// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedAnimation : ModuleRules
{
	public ExtendedAnimation(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "GameplayTags", "ExtendedFoundation" });
		PrivateDependencyModuleNames.AddRange(new[] { "PhysicsCore" });
		if (Target.Type != TargetType.Server)
		{
			PrivateDependencyModuleNames.AddRange(new[] { "RenderCore", "RHI", "Renderer", "ExtendedAnimationShaders" });
		}
	}
}
