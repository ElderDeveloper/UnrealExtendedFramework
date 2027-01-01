// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

public class ExtendedEOSTesting : ModuleRules
{
	public ExtendedEOSTesting(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GameplayTags",
				"EOSSDK",
				"EOSShared",
				"OnlineSubsystem",
				"OnlineSubsystemUtils",
				"ExtendedEOSShared",
				"UnrealExtendedEOS",
				// The platform provider tests use the foundation's platform types and results directly.
				"ExtendedFoundation"
			}
			);
	}
}
