// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedFirebaseAdminBlueprints : ModuleRules
{
	public ExtendedFirebaseAdminBlueprints(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"ExtendedFoundation",
			"ExtendedFirebaseShared",
			"ExtendedFirebaseAdmin"
		});

		ExtendedFirebaseLibrary.Apply(this, Target, false);
	}
}
