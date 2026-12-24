// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedFirebaseBlueprints : ModuleRules
{
	public ExtendedFirebaseBlueprints(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"ExtendedFoundation",
			"ExtendedFirebaseShared",
			"ExtendedFirebase"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json",
			"JsonUtilities"
		});

		ExtendedFirebaseLibrary.Apply(this, Target, false);
	}
}
