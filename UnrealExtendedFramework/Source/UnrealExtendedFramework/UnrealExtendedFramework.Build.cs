// Copyright Moon Punch Games. All Rights Reserved.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using EpicGames.Core;
using UnrealBuildTool;

/// <summary>
/// Compile-time detection of optional vendor upscaler plugins (DLSS, FSR, XeSS).
/// </summary>
public static class EFUpscalerPluginDetection
{
	// Plugins sit a few folders below a Plugins root (Plugins/<Category>/<Name>/<Name>.uplugin) and
	// never inside another plugin, so the search stays shallow and skips plugin internals. The old
	// search walked the whole project and engine trees on every build.
	private const int MaxSearchDepth = 4;

	private static readonly HashSet<string> SkippedFolders = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
	{
		"Binaries", "Config", "Content", "DerivedDataCache", "Intermediate", "Resources", "Saved", "Shaders", "Source", "ThirdParty"
	};

	// The .uplugin file found under a root, or null when there is none.
	private static readonly Dictionary<string, string> SearchCache = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

	/// <summary>
	/// True when PluginName.uplugin exists under the project's or engine's plugin folders and the
	/// target or .uproject does not disable it.
	/// </summary>
	public static bool DoesPluginExistAndIsEnabled(ReadOnlyTargetRules Target, string EngineDirectory, string PluginName)
	{
		if (Target.DisablePlugins.Contains(PluginName))
		{
			return false;
		}

		JsonObject ProjectDescriptor;
		List<string> Roots = GetPluginRoots(Target, EngineDirectory, out ProjectDescriptor);
		if (!Roots.Any(Root => FindPluginFile(Root, PluginName) != null))
		{
			return false;
		}

		JsonObject[] ProjectPlugins;
		if (ProjectDescriptor != null && ProjectDescriptor.TryGetObjectArrayField("Plugins", out ProjectPlugins))
		{
			bool bExplicitlyDisabled = ProjectPlugins.Any(Plugin =>
			{
				string Name;
				bool bEnabled;
				return Plugin.TryGetStringField("Name", out Name) && Name == PluginName
					&& Plugin.TryGetBoolField("Enabled", out bEnabled) && !bEnabled;
			});
			if (bExplicitlyDisabled)
			{
				return false;
			}

			// A plugin the .uproject keeps off this platform is not in the target either. Installed engines
			// build Android and other non-desktop game targets in the shared environment, where a target
			// cannot DisablePlugins, so the .uproject's lists are the only place to say it. Without this the
			// module depends on DLSS and FSR on Android (WITH_DLSS clashes, the FSR SDK fails to compile).
			string PlatformName = Target.Platform.ToString();
			bool bOffThisPlatform = ProjectPlugins.Any(Plugin =>
			{
				string Name;
				if (!Plugin.TryGetStringField("Name", out Name) || Name != PluginName)
				{
					return false;
				}
				string[] AllowList;
				string[] DenyList;
				return (Plugin.TryGetStringArrayField("PlatformAllowList", out AllowList) && !AllowList.Contains(PlatformName, StringComparer.OrdinalIgnoreCase))
					|| (Plugin.TryGetStringArrayField("PlatformDenyList", out DenyList) && DenyList.Contains(PlatformName, StringComparer.OrdinalIgnoreCase));
			});
			if (bOffThisPlatform)
			{
				return false;
			}
		}

		return true;
	}

	/// <summary>
	/// The descriptor's Version (the plugin's build number, not its VersionName) of the first PluginName.uplugin
	/// under the plugin roots; -1 when there is none or it cannot be read.
	/// </summary>
	public static int GetPluginVersion(ReadOnlyTargetRules Target, string EngineDirectory, string PluginName)
	{
		JsonObject ProjectDescriptor;
		foreach (string Root in GetPluginRoots(Target, EngineDirectory, out ProjectDescriptor))
		{
			string PluginFile = FindPluginFile(Root, PluginName);
			if (PluginFile == null)
			{
				continue;
			}
			try
			{
				int Version;
				return JsonObject.Read(new FileReference(PluginFile)).TryGetIntegerField("Version", out Version) ? Version : -1;
			}
			catch (Exception)
			{
				return -1;
			}
		}
		return -1;
	}

	private static List<string> GetPluginRoots(ReadOnlyTargetRules Target, string EngineDirectory, out JsonObject ProjectDescriptor)
	{
		List<string> Roots = new List<string>();
		ProjectDescriptor = null;
		if (Target.ProjectFile != null)
		{
			string ProjectDirectory = Target.ProjectFile.Directory.FullName;
			Roots.Add(Path.Combine(ProjectDirectory, "Plugins"));

			try
			{
				ProjectDescriptor = JsonObject.Read(Target.ProjectFile);
			}
			catch (Exception)
			{
				ProjectDescriptor = null;
			}

			string[] AdditionalDirectories;
			if (ProjectDescriptor != null && ProjectDescriptor.TryGetStringArrayField("AdditionalPluginDirectories", out AdditionalDirectories))
			{
				foreach (string AdditionalDirectory in AdditionalDirectories)
				{
					Roots.Add(Path.IsPathRooted(AdditionalDirectory) ? AdditionalDirectory : Path.Combine(ProjectDirectory, AdditionalDirectory));
				}
			}
		}
		Roots.Add(Path.Combine(EngineDirectory, "Plugins"));
		return Roots;
	}

	private static string FindPluginFile(string Root, string PluginName)
	{
		string Key = Root + "|" + PluginName;
		lock (SearchCache)
		{
			string Cached;
			if (SearchCache.TryGetValue(Key, out Cached))
			{
				return Cached;
			}
		}

		string Found = Directory.Exists(Root) ? SearchFolder(new DirectoryInfo(Root), PluginName + ".uplugin", 0) : null;

		lock (SearchCache)
		{
			SearchCache[Key] = Found;
		}
		return Found;
	}

	private static string SearchFolder(DirectoryInfo Folder, string PluginFileName, int Depth)
	{
		try
		{
			string Candidate = Path.Combine(Folder.FullName, PluginFileName);
			if (File.Exists(Candidate))
			{
				return Candidate;
			}

			// Another plugin's root: plugins do not nest, so nothing below it can match.
			if (Depth >= MaxSearchDepth || Folder.EnumerateFiles("*.uplugin").Any())
			{
				return null;
			}

			foreach (DirectoryInfo Child in Folder.EnumerateDirectories())
			{
				if (SkippedFolders.Contains(Child.Name) || Child.Name.StartsWith("."))
				{
					continue;
				}
				string Found = SearchFolder(Child, PluginFileName, Depth + 1);
				if (Found != null)
				{
					return Found;
				}
			}
		}
		catch (UnauthorizedAccessException)
		{
		}
		catch (IOException)
		{
		}
		return null;
	}
}

/// <summary>
/// Core runtime module of the Extended Framework.
///
/// Public dependencies are the modules whose types appear in this module's public headers, so a
/// dependent module gets exactly what it needs to include them. Everything used only in .cpp files
/// is private. Do not add modules here "for" a dependent plugin: that plugin declares its own.
/// </summary>
public class UnrealExtendedFramework : ModuleRules
{
	public UnrealExtendedFramework(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The plugin's player-facing text lives in the "ExtendedFramework" string table, a CSV read at
		// module startup. It is not an asset, so a packaged build must stage the file explicitly.
		RuntimeDependencies.Add(Path.Combine(PluginDirectory, "Localization", "ExtendedFramework.csv"), StagedFileType.UFS);

		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings",
				"InputCore",
				"EnhancedInput",
				"Slate",
				"SlateCore",
				"UMG",
				"GameplayTags",
				"GameplayTasks",
				"AIModule",
				"NavigationSystem",
				"PhysicsCore",
				"AudioMixer",
				"Json",
				"JsonUtilities",
				"XmlParser",
				// Shared base: logging, HTTP, JSON, results, async nodes, settings, credentials.
				"ExtendedFoundation"
			});

		if (Target.Version.MajorVersion > 5 || (Target.Version.MajorVersion == 5 && Target.Version.MinorVersion >= 9))
		{
			PublicDependencyModuleNames.Add("CascadeRuntime");
		}

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				// Libraries/Math: UKismetAnimationLibrary.
				"AnimGraphRuntime",
				"ApplicationCore",
				"EngineSettings",
				// Systems/Loading: blocking loading screen during map travel.
				"MoviePlayer",
				"Projects",
				// ModularSettings/Rendering: the view extension behind brightness, contrast and saturation.
				"RenderCore",
				"RHI",
				// Voice routing uses the active provider registered with Foundation.
				"Voice"
			});

		// The optional game-view probe reads the pre-upscale scene color rect through public renderer APIs.
		if (Target.Type != TargetType.Server)
		{
			PrivateDependencyModuleNames.Add("Renderer");
		}

		// ─────────────────────────────────────────────────────────────────────
		//  Compile-time upscaler plugin detection (DLSS, FSR, XeSS)
		//  Every WITH_* macro is defined in every configuration, so code can
		//  test them with #if without tripping undefined-identifier warnings.
		// ─────────────────────────────────────────────────────────────────────

		bool bWithDLSS = EFUpscalerPluginDetection.DoesPluginExistAndIsEnabled(Target, EngineDirectory, "DLSS");
		if (bWithDLSS)
		{
			PublicDependencyModuleNames.Add("DLSSBlueprint");
		}
		PublicDefinitions.Add("WITH_DLSS=" + (bWithDLSS ? "1" : "0"));

		// DLSS frame generation comes from NVIDIA's Streamline plugin, not the DLSS one: it runs
		// beside any upscaler (or none), on RTX 40 (2X) and RTX 50 (up to 6X and Dynamic). The setting
		// uses the 8.9 plugin's API (Dynamic, 5X, 6X, the V-Sync query; descriptor Version 144), so an
		// older plugin builds the setting without its NVIDIA modes.
		const int MinDLSSGPluginVersion = 144;
		bool bWithDLSSG = EFUpscalerPluginDetection.DoesPluginExistAndIsEnabled(Target, EngineDirectory, "StreamlineDLSSG")
			&& EFUpscalerPluginDetection.GetPluginVersion(Target, EngineDirectory, "StreamlineDLSSG") >= MinDLSSGPluginVersion;
		if (bWithDLSSG)
		{
			PublicDependencyModuleNames.Add("StreamlineDLSSGBlueprint");
		}
		PublicDefinitions.Add("WITH_DLSSG=" + (bWithDLSSG ? "1" : "0"));

		// As of UE 5.7 the newest FSR plugin uses the single name "FSR"; FSR4 and FSR3 are the older names.
		bool bWithFSRGeneric = EFUpscalerPluginDetection.DoesPluginExistAndIsEnabled(Target, EngineDirectory, "FSR");
		bool bWithFSR4 = !bWithFSRGeneric && EFUpscalerPluginDetection.DoesPluginExistAndIsEnabled(Target, EngineDirectory, "FSR4");
		bool bWithFSR3 = !bWithFSRGeneric && !bWithFSR4 && EFUpscalerPluginDetection.DoesPluginExistAndIsEnabled(Target, EngineDirectory, "FSR3");
		if (bWithFSRGeneric)
		{
			PublicDependencyModuleNames.Add("FFXFSRSettings");
		}
		else if (bWithFSR4)
		{
			PublicDependencyModuleNames.Add("FFXFSR4Settings");
		}
		else if (bWithFSR3)
		{
			PublicDependencyModuleNames.Add("FFXFSR3Settings");
		}
		PublicDefinitions.Add("WITH_FSR=" + (bWithFSRGeneric || bWithFSR4 || bWithFSR3 ? "1" : "0"));
		PublicDefinitions.Add("WITH_FSR_GENERIC=" + (bWithFSRGeneric ? "1" : "0"));
		PublicDefinitions.Add("WITH_FSR4=" + (bWithFSR4 ? "1" : "0"));
		PublicDefinitions.Add("WITH_FSR3=" + (bWithFSR3 ? "1" : "0"));

		bool bWithXeSS = EFUpscalerPluginDetection.DoesPluginExistAndIsEnabled(Target, EngineDirectory, "XeSS");
		if (bWithXeSS)
		{
			PublicDependencyModuleNames.Add("XeSSBlueprint");
			PublicDependencyModuleNames.Add("XeFGBlueprint");
		}
		PublicDefinitions.Add("WITH_XESS=" + (bWithXeSS ? "1" : "0"));
	}
}
