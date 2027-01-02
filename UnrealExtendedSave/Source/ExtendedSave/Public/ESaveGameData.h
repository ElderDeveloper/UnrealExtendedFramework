// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveTypes.h"
#include "GameFramework/SaveGame.h"
#include "Templates/SubclassOf.h"
#include "ESaveGameData.generated.h"

/**
 * The versions of Unreal and its plugins that wrote saved values. A struct with a Serialize of its own can only
 * be read with them, and the state of a level that was not visited for long may be older than the rest of a save.
 */
USTRUCT()
struct EXTENDEDSAVE_API FESaveBuild
{
	GENERATED_BODY()

	/** Package version, engine version, custom versions and the editor-only filter flag. */
	UPROPERTY()
	TArray<uint8> Versions;

	/** The one that runs now. */
	static FESaveBuild GetCurrent();

	/** Makes Reader read what Build wrote; null for the one that runs now. Returns Reader. */
	static FArchive& Prepare(FArchive& Reader, const FESaveBuild* Build);

	friend bool operator==(const FESaveBuild& A, const FESaveBuild& B) { return A.Versions == B.Versions; }
};

/**
 * Everything one save slot holds: metadata, and the state of every save object, saveable actor and registered
 * object. The player's profile is one as well.
 *
 * Migrations (UESaveMigration) receive this object and may change any of it. In C++, one that has to do more
 * than give a variable another name reads the old variables into a struct and writes new ones from another:
 *
 *     USTRUCT() struct FOldDoor { GENERATED_BODY() UPROPERTY() int32 State = 0; };
 *     USTRUCT() struct FNewDoor { GENERATED_BODY() UPROPERTY() bool bOpen = false; };
 *
 *     FOldDoor Old;
 *     if (Data->ReadSavedVariables(Id, Old))
 *     {
 *         FNewDoor New;
 *         New.bOpen = Old.State == 2;
 *         Data->WriteSavedVariables(Id, New);
 *     }
 */
UCLASS(BlueprintType)
class EXTENDEDSAVE_API UESaveGameData : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FESaveSlotInfo Info;

	/** Saved actors and objects by save id. */
	UPROPERTY()
	TMap<FName, FESaveRecord> Records;

	/** The names of the variables in the records. */
	FESaveNames Names;

	/** What wrote the values in the records; see FESaveRecord::Build. */
	UPROPERTY()
	TArray<FESaveBuild> Builds;

	/** Whether this is the player's profile and not a slot. Migrations run on both. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Migration")
	bool IsProfile() const;

	/**
	 * The id a save object is saved under, for migrations: "Object:" or "Profile:" and the path of its class. For a
	 * class that is gone write it out, such as Object:/Script/MyGame.OldProgress. Without the U, as in Unreal's paths.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Migration")
	static FName GetSaveObjectId(TSubclassOf<USaveGame> Class, EESaveTarget Target = EESaveTarget::Slot);

	/** Removes the record saved under Id; for migrations. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	void RemoveRecord(FName Id) { Records.Remove(Id); }

	/** Moves a record to another id, e.g. after changing a Save Id; for migrations. It replaces what is there. False when there is none with the old id. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	bool RenameRecord(FName OldId, FName NewId);

	/** Renames a property inside every record, e.g. after renaming a SaveGame variable; for migrations. Returns how many were renamed. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	int32 RenameSavedProperty(FName OldName, FName NewName);

	/** Every record id, for migrations. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Migration")
	TArray<FName> GetRecordIds() const;

	/**
	 * The value of a saved variable as text, for migrations: 42, True, Sword, or (X=1.0,Y=2.0) for a struct.
	 * Component: the component the variable belongs to; None for the actor's or object's own.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Migration")
	bool GetSavedVariable(FName Id, FName Variable, FString& OutValue, FName Component = NAME_None) const;

	/** Sets a saved variable, new or not, from text as Get Saved Variable gives it. Every type can read it but a fixed array of C++, which needs WriteSavedVariables. False when there is no such record. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	bool SetSavedVariable(FName Id, FName Variable, const FString& Value, FName Component = NAME_None);

	/** Removes a saved variable, so that a load leaves it at its default; for migrations. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	bool RemoveSavedVariable(FName Id, FName Variable, FName Component = NAME_None);

	/** Fills the fields of a struct from the saved variables with the same names; for migrations. False when there is no such record. */
	template <typename T>
	bool ReadSavedVariables(FName Id, T& OutVariables, FName Component = NAME_None) const
	{
		return ReadSavedVariables(Id, T::StaticStruct(), &OutVariables, Component);
	}

	/**
	 * Writes each field of a struct as a saved variable and leaves the others as they are.
	 * A migration has no live object directory. Non-null runtime object references fail the update and leave the record unchanged.
	 */
	template <typename T>
	bool WriteSavedVariables(FName Id, const T& Variables, FName Component = NAME_None)
	{
		return WriteSavedVariables(Id, T::StaticStruct(), &Variables, Component);
	}

	bool ReadSavedVariables(FName Id, const UScriptStruct* Struct, void* OutVariables, FName Component) const;
	bool WriteSavedVariables(FName Id, const UScriptStruct* Struct, const void* Variables, FName Component);

	/**
	 * Everything in it as text, in the order of the ids: to look into a save, to put it into a bug report, or to compare
	 * two of them with any tool that compares texts. The console command Extended.Save.Dump writes it to a file.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Debug")
	FString Describe() const;

	/** The parts of a save object's id. Returns false for any other id. */
	static bool ReadSaveObjectId(FName Id, EESaveTarget& OutTarget, FSoftClassPath& OutClass);

	/** Save objects are found by their class. This finds those of classes that have another name today, through the game's core redirects. */
	void FollowRenamedClasses();

	/** The place in Builds of what runs now. */
	int32 FindOrAddCurrentBuild();

	/** Forgets builds that no record comes from any more. */
	void RemoveUnusedBuilds();

private:
	/** The values of the actor, object or component, or null. */
	TArray<uint8>* FindValues(FName Id, FName Component);
};

/** A slot that was deleted here while the cloud still has it. */
USTRUCT()
struct FESaveDeletedSlot
{
	GENERATED_BODY()

	/** The save that was deleted, and those that were in the slot before. */
	UPROPERTY()
	TArray<FGuid> Revisions;
};

/**
 * The list of slots, kept in its own small save so menus can list slots without loading them.
 *
 * It is written twice, and the slots' own files have the last word: which copy of a slot is the
 * newer is read from the files, and a lost list is put together from them again. Every save writes the
 * whole list on the game thread, so what may be large stays out of it: a thumbnail is only in its slot's file.
 */
UCLASS()
class EXTENDEDSAVE_API UESaveIndex : public USaveGame
{
	GENERATED_BODY()

public:
	/** Counts up with every write of the list; the higher of its two files is the newer. */
	UPROPERTY()
	int64 WriteCount = 0;

	UPROPERTY()
	TArray<FESaveSlotInfo> Slots;

	/** Which copy (0 or 1) of each slot is the newer. */
	UPROPERTY()
	TMap<FString, int32> NewestCopy;

	/** A successful local rotation in this instance. Never persisted or used to authorize a write. */
	TSet<FString> RecentRotations;

	/** Local async snapshots awaiting publication. Unlike BeingWritten, never restored from disk. */
	TSet<FString> PendingLocalWrites;

	/**
	 * Slots whose file was not written yet when this list was. When the game crashes then, the list names a save that is
	 * not there, and only the slot's files tell what it has.
	 */
	UPROPERTY()
	TSet<FString> BeingWritten;

	/** Last SaveSequence handed out. */
	UPROPERTY()
	int64 LastSaveSequence = 0;

	/** Slot name -> the save this machine and the cloud last had in common. */
	UPROPERTY()
	TMap<FString, FGuid> SyncedRevisions;

	/** The store and user SyncedRevisions is about; for another one it says nothing. */
	UPROPERTY()
	FString SyncedWith;

	/** Slot name -> what was deleted here while the cloud still has the slot. */
	UPROPERTY()
	TMap<FString, FESaveDeletedSlot> DeletesDue;

	/** Slots saved with bUploadToCloud whose upload is not done -> the store and user it is for; empty before anyone signed in. */
	UPROPERTY()
	TMap<FString, FString> UploadsDue;

	/** In the list that belongs to no Steam user: the user whose saves were used last. */
	UPROPERTY()
	FString LastSteamUser;

	/** In the list that belongs to no Steam user: the user who took over its slots. */
	UPROPERTY()
	FString AdoptedBy;

	/** In the adopting user's list, exact shared revisions still waiting for a verified local copy. */
	UPROPERTY()
	TMap<FString, FGuid> PendingAdoptions;

	/** In the list that belongs to no Steam user: the player's own choice about Steam saves; 0 none, 1 on, 2 off. */
	UPROPERTY()
	uint8 SteamChoice = 0;

	FESaveSlotInfo* FindSlot(const FString& SlotName);
	const FESaveSlotInfo* FindSlot(const FString& SlotName) const;

	/** Lists the slot without its thumbnail, or replaces what is listed for it. Copy is the file (0 or 1) that holds this save. */
	void RecordSlot(const FESaveSlotInfo& Info, int32 Copy);

	void RemoveSlot(const FString& SlotName);

	/** The save in the slot and those that were there before, newest first. After a delete, until the cloud knows of it, those that were deleted. */
	TArray<FGuid> GetRevisions(const FString& SlotName) const;
};
