// Copyright Moon Punch Games. All Rights Reserved.

#include "UnrealExtendedFramework.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformFilemanager.h"
#include "Misc/Paths.h"
#include "Misc/DelayedAutoRegister.h"
#include "Engine/Engine.h"
#include "Internationalization/StringTableRegistry.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "EFFrameworkMessages.h"

namespace EFFrameworkMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ActiveAudioDeviceChanged, "Extended.Audio.ActiveDeviceChanged", "The active audio input or output changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(VoiceRouteChanged, "Extended.Audio.VoiceRouteChanged", "The provider's voice routing state changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputDeviceChanged, "Extended.Input.DeviceChanged", "The local player's input device family or active profile changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InputProfileResult, "Extended.Input.ProfileResult", "Automatic device profile selection finished.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(PlayerSettingCommitted, "Extended.Settings.PlayerCommitted", "An authority applied a player setting change.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(WorldSettingCommitted, "Extended.Settings.WorldCommitted", "An authority applied a world setting change.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SubtitleSequenceFinished, "Extended.Subtitle.SequenceFinished", "The subtitle scheduler retired a completed sequence.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LoadingPhaseChanged, "Extended.Loading.PhaseChanged", "Loading transition phase or visibility changed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LoadingFinished, "Extended.Loading.Finished", "A loading transition reached its terminal state.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SettingCommitted, "Extended.Settings.Committed", "An applied local setting changed its committed value.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(NoticeDelivered, "Extended.Presentation.NoticeDelivered", "A player notice reached its local UI.");
}
#endif
#include "Json/EFJsonTypes.h"
#include "Libraries/File/EFFileLibraryPrivate.h"

// 1.1: EFAssets, which the loading screen, subtitles and object pool preload with.
EF_REQUIRE_FOUNDATION_VERSION(1, 10, "UnrealExtendedFramework");

DEFINE_LOG_CATEGORY(LogExtendedFramework);

#define LOCTEXT_NAMESPACE "FUnrealExtendedFrameworkModule"

namespace
{
	/**
	 * Registers the string table before any class default object is built, so a LOCTABLE text made in a
	 * constructor (the modular settings' names, the chess UI config) finds its entry instead of logging a
	 * missing one. A monolithic build (every packaged game) builds all CDOs in one pass in
	 * FEngineLoop::PreInitPostStartupScreen, after the plugins are mounted but long before any plugin's
	 * StartupModule, and outside the engine's FScopedDeferFindOrLoad; PreObjectSystemReady runs just before
	 * that pass. A modular build loads this DLL after that phase, so the helper runs at once, while the DLL
	 * loads: before its dependents' DLLs build their namespace-scope LOCTABLE constants (EGInteractionComponent's
	 * refusal reasons). StartupModule registers too; the second call does nothing.
	 */
	FDelayedAutoRegisterHelper GEFStringTableEarlyRegistration(EDelayedRegisterRunPhase::PreObjectSystemReady,
		[] { FUnrealExtendedFrameworkModule::RegisterStringTable(); });
}

void FUnrealExtendedFrameworkModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::Register<FEFActiveAudioDeviceChangedMessage>(TEXT("Extended.Audio.ActiveDeviceChanged"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFVoiceRouteChangedMessage>(TEXT("Extended.Audio.VoiceRouteChanged"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFInputDeviceChangedMessage>(TEXT("Extended.Input.DeviceChanged"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFInputProfileResultMessage>(TEXT("Extended.Input.ProfileResult"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFSettingCommittedMessage>(TEXT("Extended.Settings.PlayerCommitted"), TEXT("UnrealExtendedFramework"), true);
	EFMessages::Register<FEFSettingCommittedMessage>(TEXT("Extended.Settings.WorldCommitted"), TEXT("UnrealExtendedFramework"), true);
	EFMessages::Register<FEFLoadingMessage>(TEXT("Extended.Loading.PhaseChanged"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFSubtitleSequenceMessage>(TEXT("Extended.Subtitle.SequenceFinished"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFLoadingMessage>(TEXT("Extended.Loading.Finished"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFSettingCommittedMessage>(TEXT("Extended.Settings.Committed"), TEXT("UnrealExtendedFramework"));
	EFMessages::Register<FEFNoticeDeliveredMessage>(TEXT("Extended.Presentation.NoticeDelivered"), TEXT("UnrealExtendedFramework"));
#endif
	// The foundation's JSON file nodes follow the same Extended File Access rules as the file library.
	EFJson::SetFileAccessPolicy([](const FString& FullPath, bool bForWrite, const TCHAR* FunctionName)
	{
		return bForWrite ? EFFileLibraryAccess::CheckWrite(FunctionName, FullPath) : EFFileLibraryAccess::CheckRead(FunctionName, FullPath);
	});

#if WITH_EDITOR
	InitializeGameplayTags();
#endif
	RegisterStringTable();
}

void FUnrealExtendedFrameworkModule::ShutdownModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedFramework"));
#endif
	EFJson::SetFileAccessPolicy(nullptr);
	FStringTableRegistry::Get().UnregisterStringTable(StringTableId);
}

void FUnrealExtendedFrameworkModule::RegisterStringTable()
{
	if (FStringTableRegistry::Get().FindStringTable(StringTableId).IsValid())
	{
		return;
	}

	// The plugin's player-facing text (settings names, chess and interaction messages) is
	// LOCTABLE("ExtendedFramework", ...) in code. The table is resolved from the plugin's own folder rather
	// than the project's Content, so the plugin keeps working wherever it is installed.
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFramework"));
	if (!Plugin.IsValid())
	{
		UE_LOG(LogExtendedFramework, Warning, TEXT("UnrealExtendedFramework plugin not found; its string table is not registered."));
		return;
	}
	FStringTableRegistry::Get().Internal_LocTableFromFile(StringTableId, TEXT("ExtendedFramework"),
		TEXT("Localization/ExtendedFramework.csv"), Plugin->GetBaseDir());
}

#if WITH_EDITOR
void FUnrealExtendedFrameworkModule::InitializeGameplayTags()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFramework"));
	if (!Plugin.IsValid())
	{
		return;
	}
	const FString PluginDir = Plugin->GetBaseDir();
	FString CSVPath = FPaths::Combine(PluginDir, TEXT("Source/UnrealExtendedFramework/ModularSettings/Tags/ExtendedSettingTags.csv"));

	// Read the CSV file
	FString CSVContent;
	if (!FFileHelper::LoadFileToString(CSVContent, *CSVPath))
	{
		UE_LOG(LogExtendedFramework, Warning, TEXT("Failed to read ExtendedSettingTags.csv"));
		return;
	}

	// Parse tags from CSV (skip header row)
	TArray<FString> CSVLines;
	CSVContent.ParseIntoArrayLines(CSVLines);

	TArray<FString> GameplayTags;
	for (int32 i = 1; i < CSVLines.Num(); i++) // Skip header row
	{
		TArray<FString> CSVColumns;
		CSVLines[i].ParseIntoArray(CSVColumns, TEXT(","), true);

		if (CSVColumns.Num() >= 2)
		{
			FString Tag = CSVColumns[1].TrimStartAndEnd();
			if (!Tag.IsEmpty())
			{
				GameplayTags.Add(Tag);
			}
		}
	}

	// Ensure Config/Tags directory exists
	FString TagsConfigDir = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("Tags"));
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*TagsConfigDir))
	{
		PlatformFile.CreateDirectory(*TagsConfigDir);
	}

	// Path to ExtendedSettingsTags.ini
	FString ConfigPath = FPaths::Combine(TagsConfigDir, TEXT("ExtendedSettingsTags.ini"));

	// Check if file exists
	FString IniContent;
	bool bFileExists = PlatformFile.FileExists(*ConfigPath);

	if (bFileExists)
	{
		// Read existing content
		FFileHelper::LoadFileToString(IniContent, *ConfigPath);
	}
	else
	{
		// Create new content with metadata and section header
		IniContent = TEXT(";METADATA=(Diff=true, UseCommands=true)\n\n[/Script/GameplayTags.GameplayTagsList]\n");
	}

	// Check if our tags are already present to avoid duplicates
	TArray<FString> NewTagsToAdd;
	for (const FString& Tag : GameplayTags)
	{
		FString TagEntry = FString::Printf(TEXT("GameplayTagList=(Tag=\"%s\",DevComment=\"\")"), *Tag);
		// In quotes: one tag's name can be the beginning of another's (MouseSensitivity, MouseSensitivityX).
		if (!IniContent.Contains(FString::Printf(TEXT("\"%s\""), *Tag)))
		{
			NewTagsToAdd.Add(TagEntry);
		}
	}

	// Add new tags to the content
	if (NewTagsToAdd.Num() > 0)
	{
		// Ensure we have the correct section
		if (!IniContent.Contains(TEXT("[/Script/GameplayTags.GameplayTagsList]")))
		{
			IniContent += TEXT("\n[/Script/GameplayTags.GameplayTagsList]\n");
		}

		// Add the new tags
		for (const FString& TagEntry : NewTagsToAdd)
		{
			IniContent += TagEntry + TEXT("\n");
		}

		// Write the updated content back to file
		if (FFileHelper::SaveStringToFile(IniContent, *ConfigPath))
		{
			UE_LOG(LogExtendedFramework, Log, TEXT("Successfully created/updated ExtendedSettingsTags.ini with %d new tags"), NewTagsToAdd.Num());
		}
		else
		{
			UE_LOG(LogExtendedFramework, Error, TEXT("Failed to write ExtendedSettingsTags.ini"));
		}
	}
	else
	{
		UE_LOG(LogExtendedFramework, Log, TEXT("All Extended Settings tags are already present in ExtendedSettingsTags.ini"));
	}
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FUnrealExtendedFrameworkModule, UnrealExtendedFramework)