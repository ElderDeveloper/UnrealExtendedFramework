// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "ESaveGameData.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Guid.h"

/** Shared by the save plugin's automation tests. */
namespace ESaveTest
{
	/** Deletes both copies of a slot, or of the list of slots. */
	inline void DeleteFiles(const FString& Name)
	{
		const int32 UserIndex = GetDefault<UESaveSettings>()->UserIndex;
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			const FString FileName = UESaveSubsystem::GetCopyFileName(Name, Copy);
			if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex))
			{
				UGameplayStatics::DeleteGameInSlot(FileName, UserIndex);
			}
		}
	}

	/**
	 * Save settings for a test, restored afterwards. The test gets its own list of slots, so real saves
	 * are never touched, and nothing goes to a cloud.
	 */
	struct FScopedSettings
	{
		FScopedSettings()
		{
			UESaveSettings* Settings = GetMutableDefault<UESaveSettings>();
			SavedSchema = Settings->CurrentSchemaVersion;
			SavedMigrations = Settings->Migrations;
			bSavedKeepBackup = Settings->bKeepBackup;
			SavedIndexSlot = Settings->IndexSlotName;
			SavedAutosaveInterval = Settings->AutosaveIntervalSeconds;
			SavedAutosaveSlot = Settings->AutosaveSlotName;
			bSavedSteam = Settings->bSaveToSteam;
			bSavedSteamInEditor = Settings->bSaveToSteamInEditor;
			bSavedUpload = Settings->bUploadToCloud;
			SavedConflictPolicy = Settings->CloudConflictPolicy;
			SavedCloudPrefix = Settings->CloudFilePrefix;

			IndexSlot = TEXT("ESaveTest_Index_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
			Settings->CurrentSchemaVersion = 1;
			Settings->Migrations.Reset();
			Settings->bKeepBackup = true;
			Settings->IndexSlotName = IndexSlot;
			Settings->AutosaveIntervalSeconds = 0.f;
			Settings->AutosaveSlotName = TEXT("ESaveTest_Autosave_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
			Settings->bSaveToSteam = false;
			Settings->bSaveToSteamInEditor = false;
			Settings->bUploadToCloud = false;
			Settings->CloudConflictPolicy = EESaveCloudConflictPolicy::NewestWins;
			Settings->CloudFilePrefix.Reset();

			// An empty list, so that the subsystem does not look for the project's own slots.
			UGameplayStatics::SaveGameToSlot(NewObject<UESaveIndex>(), IndexSlot, Settings->UserIndex);
		}

		~FScopedSettings()
		{
			DeleteFiles(IndexSlot);

			UESaveSettings* Settings = GetMutableDefault<UESaveSettings>();
			Settings->CurrentSchemaVersion = SavedSchema;
			Settings->Migrations = SavedMigrations;
			Settings->bKeepBackup = bSavedKeepBackup;
			Settings->IndexSlotName = SavedIndexSlot;
			Settings->AutosaveIntervalSeconds = SavedAutosaveInterval;
			Settings->AutosaveSlotName = SavedAutosaveSlot;
			Settings->bSaveToSteam = bSavedSteam;
			Settings->bSaveToSteamInEditor = bSavedSteamInEditor;
			Settings->bUploadToCloud = bSavedUpload;
			Settings->CloudConflictPolicy = SavedConflictPolicy;
			Settings->CloudFilePrefix = SavedCloudPrefix;
		}

		FScopedSettings(const FScopedSettings&) = delete;
		FScopedSettings& operator=(const FScopedSettings&) = delete;

		FString IndexSlot;

	private:
		int32 SavedSchema = 1;
		TArray<TSoftClassPtr<UESaveMigration>> SavedMigrations;
		bool bSavedKeepBackup = true;
		FString SavedIndexSlot;
		float SavedAutosaveInterval = 0.f;
		FString SavedAutosaveSlot;
		bool bSavedSteam = false;
		bool bSavedSteamInEditor = false;
		bool bSavedUpload = false;
		EESaveCloudConflictPolicy SavedConflictPolicy = EESaveCloudConflictPolicy::NewestWins;
		FString SavedCloudPrefix;
	};

	inline FString MakeSlotName()
	{
		return TEXT("ESaveTest ") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}

	inline bool IsListed(const UESaveSubsystem* Save, const FString& SlotName)
	{
		return Save->GetSlots().ContainsByPredicate([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
	}

	inline FString GetValue(const UESaveSubsystem* Save, FName Key)
	{
		FString Value;
		Save->GetValue(Key, Value);
		return Value;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
