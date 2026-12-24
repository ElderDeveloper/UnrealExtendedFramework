// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using System.Linq;
using UnrealBuildTool;

public class ExtendedFirebaseAdmin : ModuleRules
{
	public ExtendedFirebaseAdmin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"ExtendedFoundation",
			"ExtendedFirebaseShared",
			"ExtendedFirebaseRest"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"HTTP",
			"Json",
			"JsonUtilities"
		});

		// Admin is compiled out of Test and Shipping Game/Client targets unless the target opts in
		// via ProjectDefinitions.Add("EFB_ALLOW_ADMIN_IN_SHIPPING=1") (§9.1).
		bool bShippingOrTestClient =
			(Target.Configuration == UnrealTargetConfiguration.Shipping || Target.Configuration == UnrealTargetConfiguration.Test)
			&& (Target.Type == TargetType.Game || Target.Type == TargetType.Client);

		bool bOptedIn =
			(Target.ProjectDefinitions != null && (Target.ProjectDefinitions.Contains("EFB_ALLOW_ADMIN_IN_SHIPPING=1") || Target.ProjectDefinitions.Contains("EFB_ALLOW_ADMIN_IN_SHIPPING")))
			|| (Target.GlobalDefinitions != null && (Target.GlobalDefinitions.Contains("EFB_ALLOW_ADMIN_IN_SHIPPING=1") || Target.GlobalDefinitions.Contains("EFB_ALLOW_ADMIN_IN_SHIPPING")));

		bool bAllowAdmin = !bShippingOrTestClient || bOptedIn;
		PrivateDefinitions.Add("WITH_EFB_ADMIN=" + (bAllowAdmin ? "1" : "0"));

		if (bAllowAdmin)
		{
			AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
		}

		ExtendedFirebaseLibrary.Apply(this, Target, false);
	}
}
