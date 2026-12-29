// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using System;
using System.IO;
using System.Linq;
using EpicGames.Core;
using UnrealBuildTool;

public class UnrealExtendedPerfSentinelEditor : ModuleRules
{
	public UnrealExtendedPerfSentinelEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"UnrealExtendedPerfSentinel",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"InputCore",
			"ApplicationCore",
			"Slate",
			"SlateCore",
			"EditorStyle",
			"ToolMenus",
			"ExtendedFoundation",
			"ExtendedFoundationEditor",
			"DesktopPlatform",
			"Settings",
			"Json",
			"JsonUtilities",
			"Projects",
			"TraceAnalysis",
			"TraceServices",
		});

		// The external Python interpreter needs ordinary files at the plugin's Scripts path.
		// This editor-only module never stages analysis tools in a packaged game.
		foreach (string Script in new[] { "analyze", "brief", "contract", "cook", "query", "studies" })
		{
			RuntimeDependencies.Add(Path.Combine(PluginDirectory, "Scripts", "perf_sentinel_" + Script + ".py"), StagedFileType.NonUFS);
		}

		// The agent toolset builds on Unreal's ToolsetRegistry plugin, which first ships in UE 5.8.
		// Its UCLASSes live outside this folder, so UHT and the compiler only see them where the
		// registry exists; an #if around a UCLASS is not something UHT accepts. The .uplugin lists
		// ToolsetRegistry as optional for the same reason.
		bool bWithToolsetRegistry = Target.Version.MajorVersion > 5 || (Target.Version.MajorVersion == 5 && Target.Version.MinorVersion >= 8);
		if (bWithToolsetRegistry)
		{
			// Source and installed engine distributions can omit this optional plugin.
			bWithToolsetRegistry = CanUseToolsetRegistry(Target, EngineDirectory);
		}
		string ToolsetRegistryDirectory = Path.Combine(PluginDirectory, "Source", "UnrealExtendedPerfSentinelToolsetRegistry");
		bWithToolsetRegistry = bWithToolsetRegistry && ConditionalAddModuleDirectory(new DirectoryReference(ToolsetRegistryDirectory));
		if (bWithToolsetRegistry)
		{
			// The two folders include each other's headers.
			PrivateIncludePaths.Add(ModuleDirectory);
			PrivateIncludePaths.Add(ToolsetRegistryDirectory);
			PublicDependencyModuleNames.Add("ToolsetRegistry");
		}
		PrivateDefinitions.Add("PERFSENTINEL_WITH_TOOLSET_REGISTRY=" + (bWithToolsetRegistry ? "1" : "0"));
	}

	private static bool CanUseToolsetRegistry(ReadOnlyTargetRules Target, string EnginePath)
	{
		const string PluginName = "ToolsetRegistry";
		if (Target.DisablePlugins.Contains(PluginName, StringComparer.OrdinalIgnoreCase))
		{
			return false;
		}
		if (Target.ProjectFile != null)
		{
			JsonObject Project;
			try
			{
				Project = JsonObject.Read(Target.ProjectFile);
			}
			catch (Exception)
			{
				// A missing or unreadable project must not turn on optional UHT sources.
				return false;
			}
			if (Project.TryGetObjectArrayField("Plugins", out JsonObject[] Entries))
			{
				foreach (JsonObject Entry in Entries)
				{
					if (!Entry.TryGetStringField("Name", out string Name) || !String.Equals(Name, PluginName, StringComparison.OrdinalIgnoreCase))
					{
						continue;
					}
					string Platform = Target.Platform.ToString();
					if ((Entry.TryGetBoolField("Enabled", out bool Enabled) && !Enabled)
						|| (Entry.TryGetStringArrayField("PlatformAllowList", out string[] Allow) && !Allow.Contains(Platform, StringComparer.OrdinalIgnoreCase))
						|| (Entry.TryGetStringArrayField("PlatformDenyList", out string[] Deny) && Deny.Contains(Platform, StringComparer.OrdinalIgnoreCase)))
					{
						return false;
					}
				}
			}
			if (HasToolsetRegistry(Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins")))
			{
				return true;
			}
		}
		return HasToolsetRegistry(Path.Combine(EnginePath, "Plugins"));
	}

	private static bool HasToolsetRegistry(string Root, int Depth = 0)
	{
		// Stop at plugin roots, as UBT does. Avoid walking Content/Binaries for every installed plugin.
		if (Depth >= 5 || !Directory.Exists(Root)) { return false; }
		try
		{
			foreach (string DirectoryName in Directory.EnumerateDirectories(Root))
			{
				if (File.Exists(Path.Combine(DirectoryName, "ToolsetRegistry.uplugin")))
				{
					return true;
				}
				if ((File.GetAttributes(DirectoryName) & FileAttributes.ReparsePoint) == 0 &&
					Directory.GetFiles(DirectoryName, "*.uplugin").Length == 0 && HasToolsetRegistry(DirectoryName, Depth + 1))
				{
					return true;
				}
			}
		}
		catch (IOException) { return false; }
		catch (UnauthorizedAccessException) { return false; }
		return false;
	}
}
