// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

using System;
using System.Collections.Generic;
using System.IO;
using System.Text.RegularExpressions;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using UnrealBuildTool;

/// <summary>
/// Firebase C++ SDK locator and build-switch evaluator for UnrealExtendedFirebase.
///
/// SDK discovery order:
///  1. Drop-in SDK at Source/ThirdParty/ExtendedFirebaseLibrary/SDK (contents of firebase_cpp_sdk).
///  2. Environment variable FIREBASE_CPP_SDK_DIR pointing at an extracted SDK folder.
///  3. Neither: compiles cleanly with WITH_EXTENDEDFIREBASE_SDK=0 (one warning per UBT run when
///     Native is requested). Clients then run the SDK-free REST back end.
///
/// Sibling modules call ExtendedFirebaseLibrary.Apply(this, Target) to wire optional native linking
/// and receive private preprocessor definitions (WITH_EXTENDEDFIREBASE_SDK, EFB_SDK_VERSION,
/// EFB_DEFAULT_BACKEND_NATIVE, EFB_ALLOW_DEV_FEATURES, WITH_EFB_*). None of these macros appear in
/// public headers.
/// </summary>
public class ExtendedFirebaseLibrary : ModuleRules
{
	public const int MinSupportedSdkVersion = 140200; // 14.2.0
	public const int MaxTestedSdkVersion = 140200;    // 14.2.0

	private static bool bWarnedNoSdk = false;
	private static bool bWarnedNewerSdk = false;

	public struct FBuildConfig
	{
		public bool bDefaultBackendNative;
		public bool bLinkSdkInEditor;
		public bool bShouldLinkSdk;
		public bool bAllowDevFeatures;
		public bool bAuth;
		public bool bFirestore;
		public bool bDatabase;
		public bool bStorage;
		public bool bFunctions;
		public bool bRemoteConfig;
		public bool bAppCheck;
		public bool bAnalytics;
		public bool bMessaging;
		public bool bInstallations;
		public bool bCrashlytics;
		public string EnvironmentName;
	}

	public ExtendedFirebaseLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		FBuildConfig Config = ReadBuildConfig(Target, this);
		string SdkDir = FindSdkDirectory(ModuleDirectory);

		if (!Config.bShouldLinkSdk || string.IsNullOrEmpty(SdkDir))
		{
			return;
		}

		int SdkVersion = ReadSdkVersion(SdkDir);
		ValidateSdkVersion(SdkVersion, Target);

		PublicSystemIncludePaths.Add(Path.Combine(SdkDir, "include"));

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			ConfigureWin64(Target, SdkDir, Config);
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			ConfigureMac(Target, SdkDir, Config);
		}
		else if (Target.Platform == UnrealTargetPlatform.Android)
		{
			ConfigureAndroid(Target, SdkDir, Config);
		}
		else if (Target.Platform == UnrealTargetPlatform.IOS)
		{
			ConfigureIOS(Target, SdkDir, Config);
		}
	}

	public static void Apply(ModuleRules Rules, ReadOnlyTargetRules Target, bool bLinkNativeSdk = true)
	{
		string SourceDir = Directory.GetParent(Rules.ModuleDirectory).FullName;
		string LibraryModuleDir = Path.Combine(SourceDir, "ThirdParty", "ExtendedFirebaseLibrary");

		FBuildConfig Config = ReadBuildConfig(Target, Rules);
		if (bLinkNativeSdk)
		{
			CheckEngineFirebasePluginConflict(Target, LibraryModuleDir);
		}

		string SdkDir = FindSdkDirectory(LibraryModuleDir);
		bool bHasSdk = !string.IsNullOrEmpty(SdkDir);
		int SdkVersion = bHasSdk ? ReadSdkVersion(SdkDir) : 0;

		bool bLinkSdk = false;
		if (Config.bShouldLinkSdk)
		{
			if (bHasSdk)
			{
				ValidateSdkVersion(SdkVersion, Target);
				if (bLinkNativeSdk)
				{
					Rules.PrivateDependencyModuleNames.Add("ExtendedFirebaseLibrary");
				}
				bLinkSdk = true;
			}
			else if (bLinkNativeSdk && Config.bDefaultBackendNative && !bWarnedNoSdk)
			{
				bWarnedNoSdk = true;
				Target.Logger.LogWarning(
					"UnrealExtendedFirebase: Native back end requested for {Platform} ({TargetType}) but no Firebase C++ SDK was found. " +
					"Building with WITH_EXTENDEDFIREBASE_SDK=0 (clients will run the REST back end). " +
					"Drop firebase-cpp-sdk 14.2.0 into Source/ThirdParty/ExtendedFirebaseLibrary/SDK or set FIREBASE_CPP_SDK_DIR.",
					Target.Platform, Target.Type);
			}
		}

		Rules.PrivateDefinitions.Add("WITH_EXTENDEDFIREBASE_SDK=" + (bLinkSdk ? "1" : "0"));
		Rules.PrivateDefinitions.Add("EFB_SDK_VERSION=" + (bLinkSdk ? SdkVersion : 0));
		Rules.PrivateDefinitions.Add("EFB_SDK_MIN_VERSION=" + MinSupportedSdkVersion);
		Rules.PrivateDefinitions.Add("EFB_DEFAULT_BACKEND_NATIVE=" + (Config.bDefaultBackendNative ? "1" : "0"));
		Rules.PrivateDefinitions.Add("EFB_ALLOW_DEV_FEATURES=" + (Config.bAllowDevFeatures ? "1" : "0"));

		Rules.PrivateDefinitions.Add("WITH_EFB_AUTH=" + (Config.bAuth ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_FIRESTORE=" + (Config.bFirestore ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_DATABASE=" + (Config.bDatabase ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_STORAGE=" + (Config.bStorage ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_FUNCTIONS=" + (Config.bFunctions ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_REMOTE_CONFIG=" + (Config.bRemoteConfig ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_APP_CHECK=" + (Config.bAppCheck ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_ANALYTICS=" + (Config.bAnalytics ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_MESSAGING=" + (Config.bMessaging ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_INSTALLATIONS=" + (Config.bInstallations ? "1" : "0"));
		Rules.PrivateDefinitions.Add("WITH_EFB_CRASHLYTICS=" + (Config.bCrashlytics ? "1" : "0"));
	}

	public static FBuildConfig ReadBuildConfig(ReadOnlyTargetRules Target, ModuleRules RulesForDeps)
	{
		FBuildConfig Config = new FBuildConfig();
		Config.bLinkSdkInEditor = true;
		Config.bAllowDevFeatures =
			Target.Configuration == UnrealTargetConfiguration.Debug
			|| Target.Configuration == UnrealTargetConfiguration.DebugGame
			|| Target.Configuration == UnrealTargetConfiguration.Development;

		// Default services enabled; Crashlytics defaults to off (§5.3).
		string ServicesCsv = "Auth,Firestore,Database,Storage,Functions,RemoteConfig,AppCheck,Analytics,Messaging,Installations";
		string BackendMode = "Auto";
		bool bCrashlytics = false;
		string EnvName = Config.bAllowDevFeatures ? "Dev" : "Prod";

		DirectoryReference ProjectDir = Target.ProjectFile != null ? Target.ProjectFile.Directory : null;

		// Register existing Engine ini files in ExternalDependencies so editing UEFBBuildSettings
		// invalidates UBT's makefile and triggers a rebuild (§5.3).
		if (ProjectDir != null && RulesForDeps != null)
		{
			string DefaultEngineIni = Path.Combine(ProjectDir.FullName, "Config", "DefaultEngine.ini");
			if (File.Exists(DefaultEngineIni))
			{
				RulesForDeps.ExternalDependencies.Add(DefaultEngineIni);
			}

			string IniPlatformName = ConfigHierarchy.GetIniPlatformName(Target.Platform);
			if (!string.IsNullOrEmpty(IniPlatformName))
			{
				string PlatformEngineIni = Path.Combine(ProjectDir.FullName, "Config", IniPlatformName, IniPlatformName + "Engine.ini");
				if (File.Exists(PlatformEngineIni))
				{
					RulesForDeps.ExternalDependencies.Add(PlatformEngineIni);
				}

				string PlatformExtEngineIni = Path.Combine(ProjectDir.FullName, "Platforms", IniPlatformName, "Config", IniPlatformName + "Engine.ini");
				if (File.Exists(PlatformExtEngineIni))
				{
					RulesForDeps.ExternalDependencies.Add(PlatformExtEngineIni);
				}
			}
		}

		ConfigHierarchy EngineConfig = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, ProjectDir, Target.Platform, Target.CustomConfig);
		const string Section = "/Script/ExtendedFirebaseShared.EFBBuildSettings";

		bool bParsedLinkInEditor;
		if (EngineConfig != null && EngineConfig.GetBool(Section, "bLinkSdkInEditor", out bParsedLinkInEditor))
		{
			Config.bLinkSdkInEditor = bParsedLinkInEditor;
		}

		string TargetPrefix = GetTargetKeyPrefix(Target);
		if (EngineConfig != null && !string.IsNullOrEmpty(TargetPrefix))
		{
			string ConfiguredBackend;
			if (EngineConfig.GetString(Section, TargetPrefix + "Backend", out ConfiguredBackend) && !string.IsNullOrWhiteSpace(ConfiguredBackend))
			{
				BackendMode = ConfiguredBackend.Trim();
			}

			string ConfiguredServices;
			if (EngineConfig.GetString(Section, TargetPrefix + "Services", out ConfiguredServices))
			{
				ServicesCsv = ConfiguredServices;
			}

			bool bConfiguredCrashlytics;
			if (EngineConfig.GetBool(Section, TargetPrefix + "Crashlytics", out bConfiguredCrashlytics))
			{
				bCrashlytics = bConfiguredCrashlytics;
			}
		}

		if (EngineConfig != null)
		{
			string ConfigEnvKey = Target.Configuration.ToString() + "Environment";
			string ConfiguredEnv;
			if (EngineConfig.GetString(Section, ConfigEnvKey, out ConfiguredEnv) && !string.IsNullOrWhiteSpace(ConfiguredEnv))
			{
				EnvName = ConfiguredEnv.Trim();
			}
		}

		Config.EnvironmentName = EnvName;

		// Linux clients and dedicated servers never use the native client SDK (§5.2, §5.5).
		bool bPlatformAllowsNative = Target.Type != TargetType.Server
			&& (Target.Platform == UnrealTargetPlatform.Win64
				|| Target.Platform == UnrealTargetPlatform.Mac
				|| Target.Platform == UnrealTargetPlatform.Android
				|| Target.Platform == UnrealTargetPlatform.IOS);

		if (!bPlatformAllowsNative)
		{
			Config.bDefaultBackendNative = false;
			Config.bShouldLinkSdk = false;
		}
		else
		{
			bool bAutoNative = Target.Type != TargetType.Editor
				&& (Target.Platform == UnrealTargetPlatform.Android || Target.Platform == UnrealTargetPlatform.IOS);

			if (BackendMode.Equals("Native", StringComparison.OrdinalIgnoreCase))
			{
				Config.bDefaultBackendNative = true;
			}
			else if (BackendMode.Equals("Rest", StringComparison.OrdinalIgnoreCase))
			{
				Config.bDefaultBackendNative = false;
			}
			else
			{
				Config.bDefaultBackendNative = bAutoNative;
			}

			Config.bShouldLinkSdk = Config.bDefaultBackendNative
				|| (Target.Type == TargetType.Editor && Config.bLinkSdkInEditor);
		}

		HashSet<string> Enabled = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
		if (!string.IsNullOrWhiteSpace(ServicesCsv))
		{
			foreach (string RawToken in ServicesCsv.Split(new char[] { ',', ';', ' ' }, StringSplitOptions.RemoveEmptyEntries))
			{
				Enabled.Add(RawToken.Trim());
			}
		}

		Config.bAuth = Enabled.Contains("Auth");
		Config.bFirestore = Enabled.Contains("Firestore");
		Config.bDatabase = Enabled.Contains("Database");
		Config.bStorage = Enabled.Contains("Storage");
		Config.bFunctions = Enabled.Contains("Functions");
		Config.bRemoteConfig = Enabled.Contains("RemoteConfig");
		Config.bAppCheck = Enabled.Contains("AppCheck");
		Config.bAnalytics = Enabled.Contains("Analytics");
		Config.bMessaging = Enabled.Contains("Messaging");
		Config.bInstallations = Enabled.Contains("Installations");
		Config.bCrashlytics = bCrashlytics;

		return Config;
	}

	private static string GetTargetKeyPrefix(ReadOnlyTargetRules Target)
	{
		if (Target.Type == TargetType.Editor)
		{
			return "Editor";
		}
		if (Target.Platform == UnrealTargetPlatform.Win64) return "Win64";
		if (Target.Platform == UnrealTargetPlatform.Mac) return "Mac";
		if (Target.Platform == UnrealTargetPlatform.Android) return "Android";
		if (Target.Platform == UnrealTargetPlatform.IOS) return "IOS";
		return string.Empty;
	}

	private static string FindSdkDirectory(string LibraryModuleDir)
	{
		string DropIn = Path.Combine(LibraryModuleDir, "SDK");
		if (IsValidSdkRoot(DropIn))
		{
			return DropIn;
		}
		string DropInNested = Path.Combine(DropIn, "firebase_cpp_sdk");
		if (IsValidSdkRoot(DropInNested))
		{
			return DropInNested;
		}

		string EnvDir = Environment.GetEnvironmentVariable("FIREBASE_CPP_SDK_DIR");
		if (!string.IsNullOrWhiteSpace(EnvDir))
		{
			EnvDir = EnvDir.Trim().Trim('"');
			if (IsValidSdkRoot(EnvDir))
			{
				return EnvDir;
			}
			string EnvNested = Path.Combine(EnvDir, "firebase_cpp_sdk");
			if (IsValidSdkRoot(EnvNested))
			{
				return EnvNested;
			}
		}

		return null;
	}

	private static bool IsValidSdkRoot(string CandidateDir)
	{
		return !string.IsNullOrEmpty(CandidateDir)
			&& File.Exists(Path.Combine(CandidateDir, "include", "firebase", "app.h"));
	}

	private static int ReadSdkVersion(string SdkDir)
	{
		string VersionHeader = Path.Combine(SdkDir, "include", "firebase", "version.h");
		if (!File.Exists(VersionHeader))
		{
			return 0;
		}

		try
		{
			string Text = File.ReadAllText(VersionHeader);
			int Major = ParseDefineInt(Text, "FIREBASE_VERSION_MAJOR");
			int Minor = ParseDefineInt(Text, "FIREBASE_VERSION_MINOR");
			int Patch = ParseDefineInt(Text, "FIREBASE_VERSION_PATCH");
			if (Major > 0)
			{
				return (Major * 10000) + (Minor * 100) + Patch;
			}
		}
		catch (Exception)
		{
		}

		return 0;
	}

	private static int ParseDefineInt(string Text, string DefineName)
	{
		Match Match = Regex.Match(Text, @"#define\s+" + DefineName + @"\s+(\d+)");
		if (Match.Success)
		{
			int Value;
			if (int.TryParse(Match.Groups[1].Value, out Value))
			{
				return Value;
			}
		}
		return 0;
	}

	private static void ValidateSdkVersion(int SdkVersion, ReadOnlyTargetRules Target)
	{
		if (SdkVersion <= 0)
		{
			throw new BuildException(
				"UnrealExtendedFirebase: Firebase C++ SDK was found, but its version could not be read from include/firebase/version.h. " +
				"Verify that Source/ThirdParty/ExtendedFirebaseLibrary/SDK or FIREBASE_CPP_SDK_DIR points to a complete firebase-cpp-sdk 14.2.0+ extraction.");
		}

		if (SdkVersion < MinSupportedSdkVersion)
		{
			throw new BuildException(
				string.Format(
					"UnrealExtendedFirebase: Firebase C++ SDK version {0} is older than the minimum supported version {1} (14.2.0). " +
					"Upgrade the SDK in Source/ThirdParty/ExtendedFirebaseLibrary/SDK or FIREBASE_CPP_SDK_DIR.",
					SdkVersion, MinSupportedSdkVersion));
		}

		if (SdkVersion > MaxTestedSdkVersion && !bWarnedNewerSdk)
		{
			bWarnedNewerSdk = true;
			Target.Logger.LogWarning(
				"UnrealExtendedFirebase: Firebase C++ SDK version {Version} is newer than the latest tested version {MaxTested} (14.2.0).",
				SdkVersion, MaxTestedSdkVersion);
		}
	}

	private static bool ListContainsIgnoreCase(IReadOnlyList<string> Items, string TargetValue)
	{
		if (Items == null)
		{
			return false;
		}
		for (int Index = 0; Index < Items.Count; ++Index)
		{
			if (string.Equals(Items[Index], TargetValue, StringComparison.OrdinalIgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	private static void CheckEngineFirebasePluginConflict(ReadOnlyTargetRules Target, string LibraryModuleDir)
	{
		if (Target.Platform != UnrealTargetPlatform.Android && Target.Platform != UnrealTargetPlatform.IOS)
		{
			return;
		}

		if (ListContainsIgnoreCase(Target.DisablePlugins, "Firebase"))
		{
			return;
		}

		bool bEngineFirebaseEnabled = ListContainsIgnoreCase(Target.EnablePlugins, "Firebase");

		if (!bEngineFirebaseEnabled && Target.ProjectFile != null && File.Exists(Target.ProjectFile.FullName))
		{
			try
			{
				JsonObject ProjectObj = JsonObject.Read(Target.ProjectFile);
				JsonObject[] Plugins;
				if (ProjectObj.TryGetObjectArrayField("Plugins", out Plugins) && Plugins != null)
				{
					foreach (JsonObject PluginObj in Plugins)
					{
						string PluginName;
						bool bEnabled;
						if (PluginObj.TryGetStringField("Name", out PluginName)
							&& string.Equals(PluginName, "Firebase", StringComparison.OrdinalIgnoreCase)
							&& PluginObj.TryGetBoolField("Enabled", out bEnabled)
							&& bEnabled)
						{
							bEngineFirebaseEnabled = true;
							break;
						}
					}
				}
			}
			catch (Exception)
			{
			}
		}

		if (!bEngineFirebaseEnabled)
		{
			return;
		}

		if (Target.Platform == UnrealTargetPlatform.IOS)
		{
			throw new BuildException(
				"UnrealExtendedFirebase: Engine/Plugins/Runtime/Firebase is also enabled for iOS. " +
				"Disable the engine Firebase plugin in your .uproject to avoid linking conflicting Firebase Apple SDK frameworks (§5.9).");
		}

		if (Target.Platform == UnrealTargetPlatform.Android)
		{
			DirectoryReference ProjectDir = Target.ProjectFile != null ? Target.ProjectFile.Directory : null;
			ConfigHierarchy EngineConfig = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, ProjectDir, Target.Platform, Target.CustomConfig);
			bool bFirebaseEnabledIni = false;
			if (EngineConfig != null && EngineConfig.GetBool("Firebase", "FirebaseEnabled", out bFirebaseEnabledIni) && bFirebaseEnabledIni)
			{
				throw new BuildException(
					"UnrealExtendedFirebase: Engine/Plugins/Runtime/Firebase is enabled with [Firebase] FirebaseEnabled=True on Android. " +
					"Disable the engine Firebase plugin or set FirebaseEnabled=False to avoid duplicate Gradle Firebase dependencies and messaging services (§5.9).");
			}
		}
	}

	private void ConfigureWin64(ReadOnlyTargetRules Target, string SdkDir, FBuildConfig Config)
	{
		bool bUseDebugCrt = Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT;
		string CrtSubdir = bUseDebugCrt ? "Debug" : "Release";
		string LibDir = Path.Combine(SdkDir, "libs", "windows", "VS2019", "MD", "x64", CrtSubdir);

		AddLibIfExists(Path.Combine(LibDir, "firebase_app.lib"));
		if (Config.bAuth) AddLibIfExists(Path.Combine(LibDir, "firebase_auth.lib"));
		if (Config.bFirestore) AddLibIfExists(Path.Combine(LibDir, "firebase_firestore.lib"));
		if (Config.bDatabase) AddLibIfExists(Path.Combine(LibDir, "firebase_database.lib"));
		if (Config.bStorage) AddLibIfExists(Path.Combine(LibDir, "firebase_storage.lib"));
		if (Config.bFunctions) AddLibIfExists(Path.Combine(LibDir, "firebase_functions.lib"));
		if (Config.bRemoteConfig) AddLibIfExists(Path.Combine(LibDir, "firebase_remote_config.lib"));
		if (Config.bAppCheck) AddLibIfExists(Path.Combine(LibDir, "firebase_app_check.lib"));
		if (Config.bAnalytics) AddLibIfExists(Path.Combine(LibDir, "firebase_analytics.lib"));
		if (Config.bMessaging) AddLibIfExists(Path.Combine(LibDir, "firebase_messaging.lib"));
		if (Config.bInstallations) AddLibIfExists(Path.Combine(LibDir, "firebase_installations.lib"));

		PublicSystemLibraries.Add("bcrypt.lib");
		PublicSystemLibraries.Add("secur32.lib");

		// Remote Config needs Windows' own icu.lib, named by full path so it never collides with
		// the engine's bundled ICU 64.1 (§5.4).
		if (Config.bRemoteConfig)
		{
			string SystemIcuLib = FindWindowsSdkIcuLib(Target);
			if (!string.IsNullOrEmpty(SystemIcuLib))
			{
				PublicAdditionalLibraries.Add(SystemIcuLib);
			}
			else
			{
				Target.Logger.LogWarning(
					"UnrealExtendedFirebase: Native Remote Config is enabled on Win64, but Windows SDK um\\x64\\icu.lib was not found under Program Files (x86)\\Windows Kits\\10\\Lib. Linking firebase_remote_config.lib may fail.");
			}
		}
	}

	private static string FindWindowsSdkIcuLib(ReadOnlyTargetRules Target)
	{
		string KitsRoot = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Windows Kits", "10", "Lib");
		if (!Directory.Exists(KitsRoot))
		{
			return null;
		}

		// Prefer the target's explicitly configured Windows SDK version when present.
		string TargetSdkVersion = Target.WindowsPlatform != null ? Target.WindowsPlatform.WindowsSdkVersion : null;
		if (!string.IsNullOrWhiteSpace(TargetSdkVersion))
		{
			string TargetCandidate = Path.Combine(KitsRoot, TargetSdkVersion.Trim(), "um", "x64", "icu.lib");
			if (File.Exists(TargetCandidate))
			{
				return TargetCandidate;
			}
		}

		string[] VersionDirs = Directory.GetDirectories(KitsRoot);
		Array.Sort(VersionDirs, (A, B) =>
		{
			Version VerA;
			Version VerB;
			bool bParsedA = Version.TryParse(Path.GetFileName(A), out VerA);
			bool bParsedB = Version.TryParse(Path.GetFileName(B), out VerB);
			if (bParsedA && bParsedB)
			{
				return VerB.CompareTo(VerA);
			}
			if (bParsedA != bParsedB)
			{
				return bParsedA ? -1 : 1;
			}
			return StringComparer.OrdinalIgnoreCase.Compare(B, A);
		});

		for (int Index = 0; Index < VersionDirs.Length; ++Index)
		{
			string Candidate = Path.Combine(VersionDirs[Index], "um", "x64", "icu.lib");
			if (File.Exists(Candidate))
			{
				return Candidate;
			}
		}
		return null;
	}

	private void ConfigureMac(ReadOnlyTargetRules Target, string SdkDir, FBuildConfig Config)
	{
		string LibDir = Path.Combine(SdkDir, "libs", "darwin", "universal");
		if (!Directory.Exists(LibDir))
		{
			bool bWantArm64 = Target.Architectures != null && Target.Architectures.Contains(UnrealArch.Arm64);
			string ArchFallback = Path.Combine(SdkDir, "libs", "darwin", bWantArm64 ? "arm64" : "x86_64");
			if (Directory.Exists(ArchFallback))
			{
				LibDir = ArchFallback;
			}
		}

		AddLibIfExists(Path.Combine(LibDir, "libfirebase_app.a"));
		if (Config.bAuth) AddLibIfExists(Path.Combine(LibDir, "libfirebase_auth.a"));
		if (Config.bFirestore) AddLibIfExists(Path.Combine(LibDir, "libfirebase_firestore.a"));
		if (Config.bDatabase) AddLibIfExists(Path.Combine(LibDir, "libfirebase_database.a"));
		if (Config.bStorage) AddLibIfExists(Path.Combine(LibDir, "libfirebase_storage.a"));
		if (Config.bFunctions) AddLibIfExists(Path.Combine(LibDir, "libfirebase_functions.a"));
		if (Config.bRemoteConfig) AddLibIfExists(Path.Combine(LibDir, "libfirebase_remote_config.a"));
		if (Config.bAppCheck) AddLibIfExists(Path.Combine(LibDir, "libfirebase_app_check.a"));
		if (Config.bAnalytics) AddLibIfExists(Path.Combine(LibDir, "libfirebase_analytics.a"));
		if (Config.bMessaging) AddLibIfExists(Path.Combine(LibDir, "libfirebase_messaging.a"));
		if (Config.bInstallations) AddLibIfExists(Path.Combine(LibDir, "libfirebase_installations.a"));

		// Also inspect frameworks/darwin if the SDK ships Darwin frameworks alongside static libs (§5.6).
		string DarwinFrameworksDir = Path.Combine(SdkDir, "frameworks", "darwin");
		if (Directory.Exists(DarwinFrameworksDir))
		{
			AddFrameworksInDirectory(DarwinFrameworksDir, Config);
		}

		PublicFrameworks.AddRange(new string[]
		{
			"CoreFoundation",
			"Foundation",
			"GSS",
			"Security",
			"SystemConfiguration"
		});
		PublicSystemLibraries.Add("gssapi_krb5");
		PublicSystemLibraries.Add("pthread");
	}

	private void ConfigureAndroid(ReadOnlyTargetRules Target, string SdkDir, FBuildConfig Config)
	{
		string[] Abis = new string[] { "arm64-v8a", "x86_64" };
		foreach (string Abi in Abis)
		{
			string LibDir = Path.Combine(SdkDir, "libs", "android", Abi);
			AddLibIfExists(Path.Combine(LibDir, "libfirebase_app.a"));
			if (Config.bAuth) AddLibIfExists(Path.Combine(LibDir, "libfirebase_auth.a"));
			if (Config.bFirestore) AddLibIfExists(Path.Combine(LibDir, "libfirebase_firestore.a"));
			if (Config.bDatabase) AddLibIfExists(Path.Combine(LibDir, "libfirebase_database.a"));
			if (Config.bStorage) AddLibIfExists(Path.Combine(LibDir, "libfirebase_storage.a"));
			if (Config.bFunctions) AddLibIfExists(Path.Combine(LibDir, "libfirebase_functions.a"));
			if (Config.bRemoteConfig) AddLibIfExists(Path.Combine(LibDir, "libfirebase_remote_config.a"));
			if (Config.bAppCheck) AddLibIfExists(Path.Combine(LibDir, "libfirebase_app_check.a"));
			if (Config.bAnalytics) AddLibIfExists(Path.Combine(LibDir, "libfirebase_analytics.a"));
			if (Config.bMessaging) AddLibIfExists(Path.Combine(LibDir, "libfirebase_messaging.a"));
			if (Config.bInstallations) AddLibIfExists(Path.Combine(LibDir, "libfirebase_installations.a"));
		}

		string UplFile = Path.Combine(ModuleDirectory, "ExtendedFirebase_UPL.xml");
		if (File.Exists(UplFile))
		{
			string RelativePluginDir = Utils.MakePathRelativeTo(ModuleDirectory, Target.RelativeEnginePath);
			AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(RelativePluginDir, "ExtendedFirebase_UPL.xml"));
		}
	}

	private void ConfigureIOS(ReadOnlyTargetRules Target, string SdkDir, FBuildConfig Config)
	{
		// Prefer C++ SDK xcframeworks/ when present; fall back to libs/ios/universal static libs (§5.8).
		string CppXcFrameworksDir = Path.Combine(SdkDir, "xcframeworks");
		bool bAddedCppXcFrameworks = Directory.Exists(CppXcFrameworksDir) && AddFrameworksInDirectory(CppXcFrameworksDir, Config);

		if (!bAddedCppXcFrameworks)
		{
			string LibDir = Path.Combine(SdkDir, "libs", "ios", "universal");
			AddLibIfExists(Path.Combine(LibDir, "libfirebase_app.a"));
			if (Config.bAuth) AddLibIfExists(Path.Combine(LibDir, "libfirebase_auth.a"));
			if (Config.bFirestore) AddLibIfExists(Path.Combine(LibDir, "libfirebase_firestore.a"));
			if (Config.bDatabase) AddLibIfExists(Path.Combine(LibDir, "libfirebase_database.a"));
			if (Config.bStorage) AddLibIfExists(Path.Combine(LibDir, "libfirebase_storage.a"));
			if (Config.bFunctions) AddLibIfExists(Path.Combine(LibDir, "libfirebase_functions.a"));
			if (Config.bRemoteConfig) AddLibIfExists(Path.Combine(LibDir, "libfirebase_remote_config.a"));
			if (Config.bAppCheck) AddLibIfExists(Path.Combine(LibDir, "libfirebase_app_check.a"));
			if (Config.bAnalytics) AddLibIfExists(Path.Combine(LibDir, "libfirebase_analytics.a"));
			if (Config.bMessaging) AddLibIfExists(Path.Combine(LibDir, "libfirebase_messaging.a"));
			if (Config.bInstallations) AddLibIfExists(Path.Combine(LibDir, "libfirebase_installations.a"));
		}

		// Wire extracted Firebase Apple SDK XCFrameworks when supplied via SDK/apple_sdk or FIREBASE_APPLE_SDK_DIR (§5.8).
		string AppleSdkDir = FindAppleSdkDirectory(SdkDir);
		if (!string.IsNullOrEmpty(AppleSdkDir))
		{
			AddAppleSdkFrameworks(AppleSdkDir, Config);
		}

		// Required iOS system frameworks (never AdSupport so IDFA is never read, §5.8).
		PublicFrameworks.AddRange(new string[]
		{
			"CoreFoundation",
			"Foundation",
			"Security",
			"SystemConfiguration",
			"UIKit",
			"UserNotifications"
		});
		if (Config.bAppCheck)
		{
			PublicFrameworks.Add("DeviceCheck");
		}

		// Stage GoogleService-Info.plist at the iOS bundle root ("", NOT a subdirectory named GoogleService-Info.plist, §5.8).
		if (Target.ProjectFile != null)
		{
			string ProjectRoot = Target.ProjectFile.Directory.FullName;
			string BuildIosDir = Path.Combine(ProjectRoot, "Build", "IOS");
			string ConfigPlist = Path.Combine(BuildIosDir, "GoogleService-Info-" + Target.Configuration.ToString() + ".plist");
			string DefaultPlist = Path.Combine(BuildIosDir, "GoogleService-Info.plist");

			string SourcePlist = File.Exists(ConfigPlist) ? ConfigPlist : (File.Exists(DefaultPlist) ? DefaultPlist : null);
			if (!string.IsNullOrEmpty(SourcePlist))
			{
				ExternalDependencies.Add(SourcePlist);
				string StagedPlist = SourcePlist;
				if (!string.Equals(Path.GetFileName(SourcePlist), "GoogleService-Info.plist", StringComparison.OrdinalIgnoreCase))
				{
					string StageDir = Path.Combine(ProjectRoot, "Intermediate", "ExtendedFirebase", "IOS", Target.Configuration.ToString());
					Directory.CreateDirectory(StageDir);
					StagedPlist = Path.Combine(StageDir, "GoogleService-Info.plist");
					File.Copy(SourcePlist, StagedPlist, true);
				}

				AdditionalBundleResources.Add(new BundleResource(StagedPlist, "", false));
			}
		}

		string UplFile = Path.Combine(ModuleDirectory, "ExtendedFirebase_UPL.xml");
		if (File.Exists(UplFile))
		{
			string RelativePluginDir = Utils.MakePathRelativeTo(ModuleDirectory, Target.RelativeEnginePath);
			AdditionalPropertiesForReceipt.Add("IOSPlugin", Path.Combine(RelativePluginDir, "ExtendedFirebase_UPL.xml"));
		}
	}

	private static string FindAppleSdkDirectory(string SdkDir)
	{
		string[] Candidates = new string[]
		{
			Path.Combine(SdkDir, "apple_sdk"),
			Path.Combine(SdkDir, "Firebase"),
			Environment.GetEnvironmentVariable("FIREBASE_APPLE_SDK_DIR")
		};

		foreach (string Raw in Candidates)
		{
			if (string.IsNullOrWhiteSpace(Raw))
			{
				continue;
			}
			string Dir = Raw.Trim().Trim('"');
			if (Directory.Exists(Dir))
			{
				return Dir;
			}
		}
		return null;
	}

	private bool AddFrameworksInDirectory(string Dir, FBuildConfig Config)
	{
		bool bAddedAny = false;
		HashSet<string> Allowed = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "firebase" };
		if (Config.bAuth) Allowed.Add("firebase_auth");
		if (Config.bFirestore) Allowed.Add("firebase_firestore");
		if (Config.bDatabase) Allowed.Add("firebase_database");
		if (Config.bStorage) Allowed.Add("firebase_storage");
		if (Config.bFunctions) Allowed.Add("firebase_functions");
		if (Config.bRemoteConfig) Allowed.Add("firebase_remote_config");
		if (Config.bAppCheck) Allowed.Add("firebase_app_check");
		if (Config.bAnalytics) Allowed.Add("firebase_analytics");
		if (Config.bMessaging) Allowed.Add("firebase_messaging");
		if (Config.bInstallations) Allowed.Add("firebase_installations");

		foreach (string Entry in Directory.GetDirectories(Dir))
		{
			string Ext = Path.GetExtension(Entry);
			if (!string.Equals(Ext, ".xcframework", StringComparison.OrdinalIgnoreCase)
				&& !string.Equals(Ext, ".framework", StringComparison.OrdinalIgnoreCase))
			{
				continue;
			}
			string Name = Path.GetFileNameWithoutExtension(Entry);
			if (Allowed.Contains(Name))
			{
				PublicAdditionalFrameworks.Add(new Framework(Name, Entry));
				bAddedAny = true;
			}
		}
		return bAddedAny;
	}

	private void AddAppleSdkFrameworks(string AppleSdkDir, FBuildConfig Config)
	{
		List<string> SubDirs = new List<string> { "FirebaseAnalytics" };
		if (Config.bAuth) SubDirs.Add("FirebaseAuth");
		if (Config.bFirestore) SubDirs.Add("FirebaseFirestore");
		if (Config.bDatabase) SubDirs.Add("FirebaseDatabase");
		if (Config.bStorage) SubDirs.Add("FirebaseStorage");
		if (Config.bFunctions) SubDirs.Add("FirebaseFunctions");
		if (Config.bRemoteConfig) SubDirs.Add("FirebaseRemoteConfig");
		if (Config.bAppCheck) SubDirs.Add("FirebaseAppCheck");
		if (Config.bMessaging) SubDirs.Add("FirebaseMessaging");
		if (Config.bInstallations) SubDirs.Add("FirebaseInstallations");
		if (Config.bCrashlytics) SubDirs.Add("FirebaseCrashlytics");

		HashSet<string> AddedNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
		foreach (string Sub in SubDirs)
		{
			string Dir = Path.Combine(AppleSdkDir, Sub);
			if (!Directory.Exists(Dir))
			{
				continue;
			}
			foreach (string XcFramework in Directory.GetDirectories(Dir, "*.xcframework"))
			{
				string Name = Path.GetFileNameWithoutExtension(XcFramework);
				// Never link AdSupport or AdIdSupport frameworks (§5.8).
				if (Name.IndexOf("AdSupport", StringComparison.OrdinalIgnoreCase) >= 0)
				{
					continue;
				}
				if (AddedNames.Add(Name))
				{
					PublicAdditionalFrameworks.Add(new Framework(Name, XcFramework));
				}
			}
		}
	}

	private void AddLibIfExists(string LibPath)
	{
		if (File.Exists(LibPath))
		{
			PublicAdditionalLibraries.Add(LibPath);
		}
	}
}
