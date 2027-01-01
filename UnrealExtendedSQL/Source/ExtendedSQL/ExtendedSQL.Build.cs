// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using System.IO;
using System.Linq;
using UnrealBuildTool;

public class ExtendedSQL : ModuleRules
{
	public ExtendedSQL(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "ExtendedFoundation" });
		PrivateDependencyModuleNames.AddRange(new[] { "SQLiteCore", "Json", "GameplayTags" });
		// A console can share platform macros with a desktop. Select native storage by exact target.
		bool bWin32Vfs = Target.Platform == UnrealTargetPlatform.Win64;
		bool bLinuxVfs = Target.Type == TargetType.Server &&
			(Target.Platform == UnrealTargetPlatform.Linux || Target.Platform == UnrealTargetPlatform.LinuxArm64);
		bool bPortable = Target.Platform == UnrealTargetPlatform.Linux || Target.Platform == UnrealTargetPlatform.LinuxArm64 ||
			Target.Platform == UnrealTargetPlatform.Mac || Target.Platform == UnrealTargetPlatform.Android ||
			Target.Platform == UnrealTargetPlatform.IOS;
		// Keep licensed platform names in the project's target rules. A definition for one
		// extension must never opt in a second target or override an existing backend.
		string ConsoleOptIn = "ESQL_CONSOLE_MEMORY_" + Target.Platform.ToString().ToUpperInvariant() + "=1";
		bool bConsoleMemory = !bWin32Vfs && !bPortable &&
			(Target.Type == TargetType.Game || Target.Type == TargetType.Client) &&
			Target.ProjectDefinitions?.Contains(ConsoleOptIn) == true;
		PrivateDefinitions.Add("ESQL_WITH_WIN32_VFS=" + (bWin32Vfs ? "1" : "0"));
		PrivateDefinitions.Add("ESQL_WITH_LINUX_VFS=" + (bLinuxVfs ? "1" : "0"));
		PrivateDefinitions.Add("ESQL_WITH_MEMORY_VFS=" + (bPortable || bConsoleMemory ? "1" : "0"));
		PublicDefinitions.Add("ESQL_WITH_CONSOLE_MEMORY=" + (bConsoleMemory ? "1" : "0"));
		// Keep the existing Win64 backend and its SQLite link requirements unchanged.
		PublicDefinitions.Add("ESQL_WITH_PLATFORM_SAVES=" + (bPortable || bConsoleMemory ? "1" : "0"));
		if (bWin32Vfs)
		{
			PublicSystemLibraries.Add("bcrypt.lib");
		}
		if (bConsoleMemory)
		{
			// Console automation loads a real UFS image without writing to Saved.
			PrivateDependencyModuleNames.Add("Projects");
			if (Target.Configuration != UnrealTargetConfiguration.Shipping && Target.Configuration != UnrealTargetConfiguration.Test)
			{
				RuntimeDependencies.Add(Path.Combine(PluginDirectory, "Tests", "Fixtures", "goods.db"), StagedFileType.UFS);
			}
		}
	}
}
