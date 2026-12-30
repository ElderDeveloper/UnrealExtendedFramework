// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "ESaveLibrary.generated.h"

class USaveGame;
class UWorld;

/** Blueprint shortcuts to UESaveSubsystem that work from any world context. */
UCLASS(meta = (ScriptName = "ESaveLibrary"))
class EXTENDEDSAVE_API UESaveLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Every save slot, newest first, for a load menu. */
	UFUNCTION(BlueprintPure, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static TArray<FESaveSlotInfo> GetSaveSlots(const UObject* WorldContextObject);

	UFUNCTION(BlueprintPure, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static bool DoesSaveSlotExist(const UObject* WorldContextObject, const FString& SlotName);

	/** True for a slot that only a newer version of the game can load: a load menu can ask the player to update the game. */
	UFUNCTION(BlueprintPure, Category = "Extended Save")
	static bool IsSaveFromNewerVersion(const FESaveSlotInfo& Slot);

	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static bool DeleteSaveSlot(const UObject* WorldContextObject, const FString& SlotName);

	/** Forgets the active save before starting a new game. Use Start New Save Game In Level when the game goes to its first level right away. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static void StartNewSaveGame(const UObject* WorldContextObject);

	/** Starts a new game and opens its first level, which may be the one that is running. False when there is no such level. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static bool StartNewSaveGameInLevel(const UObject* WorldContextObject, TSoftObjectPtr<UWorld> Level);

	/**
	 * Saves soon, into the slot that is being played or else the autosave slot. Requests close together become one save,
	 * so call it whenever something has changed. Within Seconds is the longest it may wait; -1 takes the project setting.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static void RequestSave(const UObject* WorldContextObject, float WithinSeconds = -1.f);

	/** Saves while the game waits, and returns whether that worked. For the moment before the game quits; an empty name saves where Request Save does. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static bool SaveGameNow(const UObject* WorldContextObject, const FString& SlotName);

	/** Blocks every save while any reason is set (Cutscene, Final Fight, ...). A requested save waits until none is left. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject"))
	static void SetSavingBlocked(const UObject* WorldContextObject, FName Reason, bool bBlocked);

	// Save objects: the game's own Save Game classes. Everything in them is saved.

	/** The save object of that class in the slot that is being played. There is always one, and it stays the same when a slot is loaded. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Objects", meta = (WorldContext = "WorldContextObject", DeterminesOutputType = "Class"))
	static USaveGame* GetSaveObject(const UObject* WorldContextObject, TSubclassOf<USaveGame> Class);

	/** The save object of that class in the player's profile, which no slot changes: unlocks, lifetime stats, settings. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Objects", meta = (WorldContext = "WorldContextObject", DeterminesOutputType = "Class"))
	static USaveGame* GetProfileObject(const UObject* WorldContextObject, TSubclassOf<USaveGame> Class);

	/** Writes the profile soon. It is also written after each slot, and when the game closes. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Profile", meta = (WorldContext = "WorldContextObject"))
	static void RequestProfileSave(const UObject* WorldContextObject, float WithinSeconds = -1.f);

	// References to actors that may not be there

	/** Keep this instead of a variable that points to the actor when the actor's level may be unloaded. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|References", meta = (WorldContext = "WorldContextObject"))
	static FESaveReference MakeSaveReference(const UObject* WorldContextObject, const UObject* Object);

	/** What the reference names, or None while it is not there. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|References", meta = (WorldContext = "WorldContextObject", DeterminesOutputType = "Class"))
	static UObject* FindReferencedObject(const UObject* WorldContextObject, const FESaveReference& Reference, TSubclassOf<UObject> Class);

	UFUNCTION(BlueprintCallable, Category = "Extended Save|Autosave", meta = (WorldContext = "WorldContextObject"))
	static void RequestAutosave(const UObject* WorldContextObject);

	/** Blocks autosaves while any reason is set (Cutscene, Combat, MainMenu, ...). */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Autosave", meta = (WorldContext = "WorldContextObject"))
	static void SetAutosaveBlocked(const UObject* WorldContextObject, FName Reason, bool bBlocked);

	/** Includes an object that implements the Saveable interface in saves of the slot, or in the player's profile. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (WorldContext = "WorldContextObject", DefaultToSelf = "Object"))
	static void RegisterSaveable(const UObject* WorldContextObject, UObject* Object, EESaveTarget Target = EESaveTarget::Slot);

	// Values: a key/value store inside the active save, for flags and progress that belong to no actor.

	UFUNCTION(BlueprintCallable, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static void SetSaveString(const UObject* WorldContextObject, FName Key, const FString& Value);

	UFUNCTION(BlueprintPure, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static FString GetSaveString(const UObject* WorldContextObject, FName Key, const FString& Default);

	UFUNCTION(BlueprintCallable, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static void SetSaveInt(const UObject* WorldContextObject, FName Key, int32 Value);

	UFUNCTION(BlueprintPure, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static int32 GetSaveInt(const UObject* WorldContextObject, FName Key, int32 Default = 0);

	UFUNCTION(BlueprintCallable, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static void SetSaveFloat(const UObject* WorldContextObject, FName Key, float Value);

	UFUNCTION(BlueprintPure, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static float GetSaveFloat(const UObject* WorldContextObject, FName Key, float Default = 0.f);

	UFUNCTION(BlueprintCallable, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static void SetSaveBool(const UObject* WorldContextObject, FName Key, bool Value);

	UFUNCTION(BlueprintPure, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static bool GetSaveBool(const UObject* WorldContextObject, FName Key, bool Default = false);

	UFUNCTION(BlueprintPure, Category = "Extended Save|Values", meta = (WorldContext = "WorldContextObject"))
	static bool HasSaveValue(const UObject* WorldContextObject, FName Key);

	// Steam

	/** Whether slots are kept on Steam Cloud too, for an options menu. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Steam", meta = (WorldContext = "WorldContextObject"))
	static bool IsSteamSaveEnabled(const UObject* WorldContextObject);

	/** The player's own choice about Steam saves. It is remembered and goes before the project setting. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Steam", meta = (WorldContext = "WorldContextObject"))
	static void SetSteamSaveEnabled(const UObject* WorldContextObject, bool bEnabled);

	/** Off, not available, syncing, up to date, waiting or conflict, for an icon. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Steam", meta = (WorldContext = "WorldContextObject"))
	static EESaveSteamState GetSteamSaveState(const UObject* WorldContextObject);
};
