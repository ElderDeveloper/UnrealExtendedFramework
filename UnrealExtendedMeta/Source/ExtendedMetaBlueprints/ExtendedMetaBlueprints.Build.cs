// Copyright Moon Punch Games. All Rights Reserved.
using UnrealBuildTool;

public class ExtendedMetaBlueprints : ModuleRules
{
    public ExtendedMetaBlueprints(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation", "ExtendedMeta" });
        PrivateDependencyModuleNames.AddRange(new[] { "GameplayTags" });
    }
}
