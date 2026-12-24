// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using System;
using UnrealBuildTool;

public class ExtendedFirebase : ModuleRules
{
	public ExtendedFirebase(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Keep SDK macros isolated per translation unit and allow catching Firestore SDK
		// std::invalid_argument / std::logic_error exceptions in the native back end (§5.4, §11.2).
		bUseUnity = false;
		bEnableExceptions = true;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"Json",
			"ExtendedFoundation",
			"ExtendedFirebaseShared",
			"ExtendedFirebaseRest"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"HTTP",
			"JsonUtilities"
		});

		if (Target.Platform == UnrealTargetPlatform.Android || Target.Platform == UnrealTargetPlatform.IOS)
		{
			PrivateDependencyModuleNames.Add("Launch");
		}

		if (Target.Platform == UnrealTargetPlatform.IOS)
		{
			// Firebase Apple SDK 13.x requires Swift runtime libraries (§5.8).
			PrivateDependencyModuleNames.Add("Swift");
		}

		bool bHasAndroidPermission = false;
		if (Target.Platform == UnrealTargetPlatform.Android)
		{
			bool bDisabled = false;
			if (Target.DisablePlugins != null)
			{
				foreach (string DisabledPlugin in Target.DisablePlugins)
				{
					if (string.Equals(DisabledPlugin, "AndroidPermission", StringComparison.OrdinalIgnoreCase))
					{
						bDisabled = true;
						break;
					}
				}
			}
			if (!bDisabled)
			{
				PrivateDependencyModuleNames.Add("AndroidPermission");
				bHasAndroidPermission = true;
			}
		}
		PrivateDefinitions.Add("WITH_EFB_ANDROID_PERMISSION=" + (bHasAndroidPermission ? "1" : "0"));

		ExtendedFirebaseLibrary.Apply(this, Target, true);
	}
}
