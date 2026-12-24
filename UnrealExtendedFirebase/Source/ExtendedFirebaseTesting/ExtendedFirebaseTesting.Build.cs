// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedFirebaseTesting : ModuleRules
{
	public ExtendedFirebaseTesting(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ExtendedFoundation",
			"ExtendedFirebaseShared",
			"ExtendedFirebaseRest",
			"ExtendedFirebase",
			"ExtendedFirebaseAdmin",
			"ExtendedFirebaseBlueprints",
			"ExtendedFirebaseAdminBlueprints",
			"HTTP",
			"Json",
			"JsonUtilities",
			"GameplayTags",
			"Projects"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"UnrealEd",
				"ExtendedFirebaseEditor"
			});
		}

		ExtendedFirebaseLibrary.Apply(this, Target, false);
	}
}
