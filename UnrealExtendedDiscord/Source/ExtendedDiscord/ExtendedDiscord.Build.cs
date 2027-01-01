// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using UnrealBuildTool;

/// <summary>
/// Unreal Extended Discord runtime module: Rich Presence and game invites through the player's
/// Discord app.
///
/// The module builds for every platform, so game code and Blueprints need no platform checks. Discord's
/// desktop app is only there on Windows, macOS and Linux; elsewhere the plugin stays off.
/// </summary>
public class ExtendedDiscord : ModuleRules
{
	public ExtendedDiscord(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				// EDiscordSettings derives from UEFDeveloperSettings.
				"DeveloperSettings",
				"ExtendedFoundation"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"GameplayTags",
				// The messages to and from the Discord app.
				"Json"
			});
	}
}
