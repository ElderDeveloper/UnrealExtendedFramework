// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveMigration.h"
#include "ESaveTypes.h"
#include "Settings/EFDeveloperSettings.h"
#include "ESaveSettings.generated.h"

class UWorld;

/** Project Settings > Extended Framework > Extended Save. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Extended Save"))
class EXTENDEDSAVE_API UESaveSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UESaveSettings* Get() { return GetDefault<UESaveSettings>(); }

	/** The version of the saved data this build writes. Bump it with a migration when the data changes. */
	UPROPERTY(config, EditAnywhere, Category = "Versioning", meta = (ClampMin = "1"))
	int32 CurrentSchemaVersion = 1;

	/** Migrations from older schema versions, applied in FromVersion order. */
	UPROPERTY(config, EditAnywhere, Category = "Versioning")
	TArray<TSoftClassPtr<UESaveMigration>> Migrations;

	/**
	 * Writes each slot to two files in turn and keeps the previous one, so a crash or power loss in
	 * the middle of a save never destroys the last good save. Loading falls back to the older copy
	 * when the newer one cannot be read.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Storage")
	bool bKeepBackup = true;

	/** The platform user index saves are written for. */
	UPROPERTY(config, EditAnywhere, Category = "Storage", meta = (ClampMin = "0"))
	int32 UserIndex = 0;

	/** The slot that holds the list of slots. */
	UPROPERTY(config, EditAnywhere, Category = "Storage")
	FString IndexSlotName = TEXT("ExtendedSave_Index");

	/** The file of the player's profile. It is written like a slot, and never shows up as one. */
	UPROPERTY(config, EditAnywhere, Category = "Storage")
	FString ProfileSlotName = TEXT("ExtendedSave_Profile");

	/**
	 * Playing with several players in one editor gives each of them saves of their own; the first one uses the normal
	 * files. Otherwise they would write over each other.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Storage")
	bool bSeparateSavesInPIE = true;

	/** Keeps the state of actors in a streaming level that unloads, so it is restored when the level returns. */
	UPROPERTY(config, EditAnywhere, Category = "World")
	bool bKeepStateOfUnloadedLevels = true;

	/** The longest that Request Save waits for more requests, which then become one save. Each call can give a time of its own. */
	UPROPERTY(config, EditAnywhere, Category = "Saving", meta = (ClampMin = "0", Units = "Seconds"))
	float RequestSaveDelaySeconds = 0.5f;

	/**
	 * Saves the slot below when the player quits or closes the window, and the game waits until it is written. Also when
	 * the app goes to the background on a phone or console, which may end it there without another word. Only once
	 * a game was started, loaded or saved, and not in a level that the autosave timer leaves alone, such as the main
	 * menu. Saves that were asked for and the profile are always written, whatever this says.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Saving")
	bool bSaveWhenGameCloses = false;

	/** Where Save When Game Closes saves. Empty: the autosave slot. */
	UPROPERTY(config, EditAnywhere, Category = "Saving", meta = (EditCondition = "bSaveWhenGameCloses"))
	FString ClosingSlotName;

	/** Seconds between autosaves; 0 turns timed autosaves off. Request Autosave still works. */
	UPROPERTY(config, EditAnywhere, Category = "Autosave", meta = (ClampMin = "0", Units = "Seconds"))
	float AutosaveIntervalSeconds = 0.f;

	UPROPERTY(config, EditAnywhere, Category = "Autosave")
	FString AutosaveSlotName = TEXT("Autosave");

	/**
	 * Levels the autosave timer leaves alone: the main menu, credits, loading levels. A level without
	 * saveable actors is already left alone while the save holds actors, and until a game was started,
	 * loaded or saved. Request Autosave works everywhere.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Autosave", meta = (AllowedClasses = "/Script/Engine.World"))
	TArray<TSoftObjectPtr<UWorld>> LevelsWithoutAutosave;

	/**
	 * Keeps every slot on Steam Cloud as well as on this machine: uploaded after each save, downloaded
	 * on the player's other machines, deleted everywhere. Slots are kept apart per Steam user.
	 *
	 * Needs the Unreal Extended Steam plugin, and a Steam Cloud quota set for the app in Steamworks.
	 * Without the plugin or a running Steam client the game saves locally as usual, and the slots go to
	 * Steam the next time it is there. Leave Steam Auto-Cloud off for these files.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Steam")
	bool bSaveToSteam = false;

	/** Also in play-in-editor. Off, test saves stay on this machine and never reach your own Steam Cloud. */
	UPROPERTY(config, EditAnywhere, Category = "Steam")
	bool bSaveToSteamInEditor = false;

	/**
	 * Uploads every slot after it is saved to whichever store serves cloud storage in Extended
	 * Platform, e.g. EOS or Firebase. A save made before the player signed in, or that could not be sent,
	 * goes up later. Not needed for Steam: use Save to Steam, which also downloads. With that on, Steam is
	 * the only store the slots go to.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Cloud")
	bool bUploadToCloud = false;

	/** Which copy wins when a slot changed both here and in the cloud since they last matched. */
	UPROPERTY(config, EditAnywhere, Category = "Cloud")
	EESaveCloudConflictPolicy CloudConflictPolicy = EESaveCloudConflictPolicy::NewestWins;

	/** What happens to the profile when it changed both here and in the cloud since they last matched. */
	UPROPERTY(config, EditAnywhere, Category = "Cloud")
	EESaveProfileConflictPolicy ProfileConflictPolicy = EESaveProfileConflictPolicy::Merge;

	/** Cloud file name = prefix + slot name + ".sav". */
	UPROPERTY(config, EditAnywhere, Category = "Cloud")
	FString CloudFilePrefix;

	/**
	 * Tells in the log, once for each class, which actors have variables marked SaveGame but no Saveable component, and
	 * are therefore not saved. Turn it off when those marks are for another system. Not in Shipping builds.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Debug")
	bool bReportUnsavedMarks = true;

	/** Sends Extended.Save.Saving, Saved and Loaded on the message bus. */
	UPROPERTY(config, EditAnywhere, Category = "Messages")
	bool bBroadcastMessages = true;
};
