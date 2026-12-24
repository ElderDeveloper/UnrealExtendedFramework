// Copyright Moon Punch Games. All Rights Reserved.

using UnrealBuildTool;
public class TrialAuthor : ModuleRules
{
	public TrialAuthor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RenderCore", "RHI", "ExtendedAnimation",
			"ExtendedFoundation", "UnrealEd", "MeshDescription", "StaticMeshDescription", "MeshConversion",
			"SkeletalMeshDescription", "AnimationCore", "AssetRegistry", "ChaosCloth", "Chaos", "ClothingSystemRuntimeInterface" });
	}
}
