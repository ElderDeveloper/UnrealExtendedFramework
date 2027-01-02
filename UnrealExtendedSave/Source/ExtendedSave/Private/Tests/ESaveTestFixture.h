// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "ESaveGameData.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "ESaveTestTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Guid.h"

/** Shared by the save plugin's automation tests. */
namespace ESaveTest
{
	/** The file of a slot or of the list of slots, as a game that a test starts names it. */
	inline FString GetFileName(const FString& Name, int32 Copy)
	{
		return ESavePrivate::TestPrefix + UESaveSubsystem::GetCopyFileName(Name, Copy);
	}

	/** Deletes both files of a slot, or of the list of slots; FirstFile is the name of the first. */
	inline void DeleteFiles(const FString& FirstFile)
	{
		const int32 UserIndex = GetDefault<UESaveSettings>()->UserIndex;
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			const FString FileName = UESaveSubsystem::GetCopyFileName(FirstFile, Copy);
			if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex))
			{
				UGameplayStatics::DeleteGameInSlot(FileName, UserIndex);
			}
		}
	}

	/**
	 * Save settings for a test, restored afterwards. Nothing goes to a cloud. The saves of a test are never the
	 * developer's own: see ESavePrivate::TestPrefix.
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
		}

		~FScopedSettings()
		{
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

	/** Progress of the game that a slot holds. */
	inline FString& Step(UESaveSubsystem* Save)
	{
		return Save->GetSaveObject<UESaveTestProgress>()->Step;
	}

	/** The same as it was saved in the slot; empty when there is no such save. */
	inline FString ReadStep(UESaveSubsystem* Save, const FString& SlotName)
	{
		FString Step;
		const UESaveGameData* Saved = Save->PeekSlot(SlotName);
		return Saved && Saved->GetSavedVariable(UESaveGameData::GetSaveObjectId(UESaveTestProgress::StaticClass()), TEXT("Step"), Step) ? Step : FString();
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
