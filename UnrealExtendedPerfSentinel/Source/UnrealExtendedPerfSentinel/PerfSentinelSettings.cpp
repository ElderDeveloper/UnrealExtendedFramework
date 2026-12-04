// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelSettings.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "PerfSentinelSettings"

UPerfSentinelSettings::UPerfSentinelSettings()
{
	TraceOutputDirectory = TEXT("PerfSentinel");
	TraceFilePrefix = TEXT("PerfSentinel");
	ReportOutputDirectory = TEXT("PerfSentinel");
	BaselineDirectory = TEXT("PerfSentinel/Baselines");

	TraceChannels = {
		TEXT("cpu"),
		TEXT("frame"),
		TEXT("gpu"),
		TEXT("bookmark"),
		TEXT("loadtime"),
		TEXT("file")
	};
	ApplyCaptureProfile();
}


FName UPerfSentinelSettings::GetSectionName() const
{
	return FName(TEXT("PerfSentinel"));
}

#if WITH_EDITOR
FText UPerfSentinelSettings::GetSectionText() const
{
	return LOCTEXT("SectionText", "Extended Perf Sentinel");
}

FText UPerfSentinelSettings::GetSectionDescription() const
{
	return LOCTEXT("SectionDescription", "Configure PerfSentinel trace capture, analysis, spike screenshots, and performance budgets.");
}

void UPerfSentinelSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UPerfSentinelSettings, BudgetProfile))
	{
		ApplyBudgetProfile();
	}
	else if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UPerfSentinelSettings, CaptureProfile))
	{
		ApplyCaptureProfile();
	}
}
#endif

const UPerfSentinelSettings* UPerfSentinelSettings::Get()
{
	return GetDefault<UPerfSentinelSettings>();
}

void UPerfSentinelSettings::ApplyCommandLineOverrides()
{
	UPerfSentinelSettings* Settings = GetMutableDefault<UPerfSentinelSettings>();
	const TCHAR* CommandLine = FCommandLine::Get();
	FString Value;
	if (FParse::Value(CommandLine, TEXT("PerfSentinelRunId="), Value)) { Settings->SharedRunId = Value.TrimStartAndEnd().Left(128); }
	if (FParse::Value(CommandLine, TEXT("PerfSentinelRole="), Value)) { Settings->ProcessRole = Value.TrimStartAndEnd().Left(64).ToLower(); }
	if (FParse::Value(CommandLine, TEXT("PerfSentinelBuildId="), Value)) { Settings->BuildId = Value.TrimStartAndEnd().Left(256); }
	double Number = 0.0;
	if (FParse::Value(CommandLine, TEXT("PerfSentinelClockOffsetMs="), Number) && FMath::IsFinite(Number)) { Settings->ClockOffsetMilliseconds = Number; }
	if (FParse::Value(CommandLine, TEXT("PerfSentinelClockUncertaintyMs="), Number) && FMath::IsFinite(Number) && Number >= -1.0)
	{
		Settings->ClockUncertaintyMilliseconds = Number < 0.0 ? -1.0 : Number;
	}
}

void UPerfSentinelSettings::ApplyBudgetProfile()
{
	switch (BudgetProfile)
	{
	case EPerfSentinelBudgetProfile::Custom:
		break;

	case EPerfSentinelBudgetProfile::Editor60:
		FrameBudgetMs = 16.67f;
		HitchThresholdMs = 33.33f;
		SevereFrameBudgetMs = 50.0f;
		break;

	case EPerfSentinelBudgetProfile::Packaged30:
		FrameBudgetMs = 33.33f;
		HitchThresholdMs = 50.0f;
		SevereFrameBudgetMs = 66.66f;
		break;

	case EPerfSentinelBudgetProfile::Packaged60:
		FrameBudgetMs = 16.67f;
		HitchThresholdMs = 25.0f;
		SevereFrameBudgetMs = 33.33f;
		break;

	case EPerfSentinelBudgetProfile::LowEnd:
		FrameBudgetMs = 50.0f;
		HitchThresholdMs = 100.0f;
		SevereFrameBudgetMs = 150.0f;
		break;

	default:
		break;
	}
}

void UPerfSentinelSettings::ApplyCaptureProfile()
{
	if (CaptureProfile != EPerfSentinelCaptureProfile::Custom)
	{
		TraceChannels = GetChannelsForCaptureProfile();
	}
}

TArray<FString> UPerfSentinelSettings::GetChannelsForCaptureProfile() const
{
	if (CaptureProfile == EPerfSentinelCaptureProfile::Custom)
	{
		TArray<FString> Channels = TraceChannels;
		if (bEnableNetworkTrace) { Channels.AddUnique(TEXT("net")); }
		return Channels;
	}

	TArray<FString> Channels = { TEXT("cpu"), TEXT("frame"), TEXT("gpu"), TEXT("bookmark"), TEXT("region"), TEXT("counters"), TEXT("stats") };
	switch (CaptureProfile)
	{
	case EPerfSentinelCaptureProfile::Standard:
		// The profile for frame-time work: every channel that can be switched on while the process runs, except the two that
		// dominate trace volume and inflate CPU cost while capturing. Animation Insights ("animation") writes every skeletal
		// mesh's full pose every frame and TaskTrace ("task") every task launch and wait: 45% and 35% of a 25 MB/s capture.
		// Hitch Diagnosis (task), UI / Animation (animation) and Comprehensive Gameplay (both) keep them.
		// Memory allocation tracing has to start with the process (-trace=memory); the MemoryLeak profile covers it.
		// Context switches and stack sampling come from the OS (ETW on Windows) and need an elevated process; a capture
		// started without elevation leaves them out and says so when it starts.
		Channels.Append({ TEXT("log"), TEXT("net"), TEXT("loadtime"), TEXT("file"), TEXT("metadata"), TEXT("assetmetadata"),
			TEXT("slate"), TEXT("contextswitch"), TEXT("stacksampling") });
		break;
	case EPerfSentinelCaptureProfile::HitchDiagnosis:
		Channels.Append({ TEXT("task"), TEXT("contextswitch"), TEXT("stacksampling") });
		break;
	case EPerfSentinelCaptureProfile::LoadingStreaming:
		Channels.Append({ TEXT("loadtime"), TEXT("file"), TEXT("metadata"), TEXT("assetmetadata") });
		break;
	case EPerfSentinelCaptureProfile::UIAnimation:
		Channels.Append({ TEXT("slate"), TEXT("animation") });
		break;
	case EPerfSentinelCaptureProfile::MemoryLeak:
		Channels.Append({ TEXT("memory"), TEXT("metadata"), TEXT("assetmetadata"), TEXT("callstack"), TEXT("module") });
		break;
	case EPerfSentinelCaptureProfile::Multiplayer:
		Channels.Add(TEXT("net"));
		break;
	case EPerfSentinelCaptureProfile::ComprehensiveGameplay:
		Channels.Append({ TEXT("net"), TEXT("task"), TEXT("loadtime"), TEXT("file"), TEXT("metadata"), TEXT("assetmetadata"), TEXT("slate"), TEXT("animation") });
		break;
	default:
		break;
	}

	if (bEnableNetworkTrace) { Channels.AddUnique(TEXT("net")); }
	return Channels;
}

TArray<FString> UPerfSentinelSettings::GetRequiredLaunchArguments() const
{
	switch (CaptureProfile)
	{
	case EPerfSentinelCaptureProfile::MemoryLeak:
		return { TEXT("-trace=default,memory,metadata,assetmetadata,callstack,module"), TEXT("-traceautostart=0") };
	case EPerfSentinelCaptureProfile::Multiplayer:
		// Native NetTrace can be enabled at runtime; capture explicitly records the applied verbosity.
		return {};
	case EPerfSentinelCaptureProfile::HitchDiagnosis:
		return { TEXT("-trace=default,task,contextswitch,stacksampling"), TEXT("-traceautostart=0") };
	default:
		return {};
	}
}

bool UPerfSentinelSettings::CaptureProfileRequiresRelaunch() const
{
	return GetRequiredLaunchArguments().Num() > 0;
}

bool UPerfSentinelSettings::AreRequiredLaunchArgumentsPresent() const
{
	const TArray<FString> RequiredArguments = GetRequiredLaunchArguments();
	if (RequiredArguments.Num() == 0)
	{
		return true;
	}

	const FString CommandLine = FCommandLine::Get();
	for (const FString& Required : RequiredArguments)
	{
		if (Required.StartsWith(TEXT("-trace="), ESearchCase::IgnoreCase))
		{
			FString ActiveTraceChannels;
			if (!FParse::Value(*CommandLine, TEXT("-trace="), ActiveTraceChannels, /*bShouldStopOnSeparator=*/false))
			{
				return false;
			}
			ActiveTraceChannels.TrimQuotesInline();
			TArray<FString> Active;
			TArray<FString> Needed;
			ActiveTraceChannels.ParseIntoArray(Active, TEXT(","), true);
			for (FString& Value : Active) { Value.TrimStartAndEndInline(); }
			Required.RightChop(Required.Find(TEXT("=")) + 1).ParseIntoArray(Needed, TEXT(","), true);
			for (const FString& NeededChannel : Needed)
			{
				if (!Active.ContainsByPredicate([&](const FString& Value) { return Value.Equals(NeededChannel, ESearchCase::IgnoreCase); }))
				{
					return false;
				}
			}
		}
		else
		{
			// Compare complete parsed switches: substring matches accept "-Flag=10" as "-Flag=1".
			const TCHAR* Cursor = *CommandLine;
			bool bFound = false;
			while (*Cursor)
			{
				const FString Token = FParse::Token(Cursor, false);
				if (Token.Equals(Required, ESearchCase::IgnoreCase)) { bFound = true; break; }
			}
			if (!bFound) { return false; }
		}
	}
	return true;
}

FString UPerfSentinelSettings::GetResolvedTraceOutputDirectory() const
{
	FString Dir = TraceOutputDirectory;
	if (FPaths::IsRelative(Dir))
	{
		Dir = FPaths::Combine(FPaths::ProjectSavedDir(), Dir);
	}

	Dir = FPaths::ConvertRelativePathToFull(Dir);
	FPaths::NormalizeDirectoryName(Dir);
	return Dir;
}

FString UPerfSentinelSettings::GetResolvedReportOutputDirectory() const
{
	FString Dir = ReportOutputDirectory;
	if (FPaths::IsRelative(Dir))
	{
		Dir = FPaths::Combine(FPaths::ProjectSavedDir(), Dir);
	}

	Dir = FPaths::ConvertRelativePathToFull(Dir);
	FPaths::NormalizeDirectoryName(Dir);
	return Dir;
}

FString UPerfSentinelSettings::GetResolvedBaselineDirectory() const
{
	FString Dir = BaselineDirectory;
	if (FPaths::IsRelative(Dir))
	{
		Dir = FPaths::Combine(FPaths::ProjectSavedDir(), Dir);
	}

	Dir = FPaths::ConvertRelativePathToFull(Dir);
	FPaths::NormalizeDirectoryName(Dir);
	return Dir;
}

FString UPerfSentinelSettings::GetResolvedAnalyzerScriptPath() const
{
	FString ScriptPath = AnalyzerScript.FilePath;
	if (ScriptPath.IsEmpty())
	{
		if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedPerfSentinel")))
		{
			ScriptPath = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Scripts"), TEXT("perf_sentinel_analyze.py"));
		}
		else
		{
			ScriptPath = FPaths::Combine(FPaths::ProjectPluginsDir(), TEXT("ExtendedFramework"), TEXT("UnrealExtendedPerfSentinel"), TEXT("Scripts"), TEXT("perf_sentinel_analyze.py"));
		}
	}
	else if (FPaths::IsRelative(ScriptPath))
	{
		ScriptPath = FPaths::Combine(FPaths::ProjectDir(), ScriptPath);
	}

	ScriptPath = FPaths::ConvertRelativePathToFull(ScriptPath);
	FPaths::NormalizeFilename(ScriptPath);
	return ScriptPath;
}

FString UPerfSentinelSettings::GetResolvedPythonExecutable() const
{
	FString PythonPath = PythonExecutable.FilePath;
	if (PythonPath.IsEmpty())
	{
		return TEXT("python");
	}

	const bool bLooksLikePath = PythonPath.Contains(TEXT("/")) || PythonPath.Contains(TEXT("\\")) || PythonPath.Contains(TEXT(":"));
	if (bLooksLikePath)
	{
		if (FPaths::IsRelative(PythonPath))
		{
			PythonPath = FPaths::Combine(FPaths::ProjectDir(), PythonPath);
		}

		PythonPath = FPaths::ConvertRelativePathToFull(PythonPath);
		FPaths::NormalizeFilename(PythonPath);
	}

	return PythonPath;
}

#undef LOCTEXT_NAMESPACE
