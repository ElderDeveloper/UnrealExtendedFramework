// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveTypes.h"
#include "GameFramework/SaveGame.h"
#include "ESaveGameData.generated.h"

/**
 * Everything one save slot holds: metadata, the state of every saveable actor and object, and a
 * free key/value store for small games and global flags.
 *
 * Migrations (UESaveMigration) receive this object and may change any of it.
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

	/** Free key/value store (Set Save Value / Get Save Value). */
	UPROPERTY(BlueprintReadWrite, Category = "Save")
	TMap<FName, FString> Values;

	/** Removes the record saved under Id (Values are left alone); for migrations. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	void RemoveRecord(FName Id) { Records.Remove(Id); }

	/** Renames a property inside every record, e.g. after renaming a SaveGame variable; for migrations. Returns how many were renamed. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Migration")
	int32 RenameSavedProperty(FName OldName, FName NewName);

	/** Every record id, for migrations. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Migration")
	TArray<FName> GetRecordIds() const;
};

/**
 * The list of slots, kept in its own small save so menus can list slots without loading them.
 *
 * It is written twice, and the slots' own files have the last word: which copy of a slot is the
 * newer is read from the files, and a lost list is put together from them again.
 */
UCLASS()
class EXTENDEDSAVE_API UESaveIndex : public USaveGame
{
	GENERATED_BODY()

public:
	/** Written with a seal at the end; see FESaveSlotInfo::bSealed. */
	UPROPERTY()
	bool bSealed = false;

	/** Counts up with every write of the list; the higher of its two files is the newer. */
	UPROPERTY()
	int64 WriteCount = 0;

	UPROPERTY()
	TArray<FESaveSlotInfo> Slots;

	/** Which copy (0 or 1) of each slot is the newer. */
	UPROPERTY()
	TMap<FString, int32> NewestCopy;

	/** Last SaveSequence handed out. */
	UPROPERTY()
	int64 LastSaveSequence = 0;

	/** Slot name -> the save this machine and the cloud last had in common. */
	UPROPERTY()
	TMap<FString, FGuid> SyncedRevisions;

	/** The store and user SyncedRevisions is about; for another one it says nothing. */
	UPROPERTY()
	FString SyncedWith;

	/** Slots deleted here while the cloud still has them -> the save both sides had in common. */
	UPROPERTY()
	TMap<FString, FGuid> CloudDeletes;

	/** Slots saved with bUploadToCloud whose upload is not done -> the store and user it is for; empty before anyone signed in. */
	UPROPERTY()
	TMap<FString, FString> UploadsDue;

	/** In the list that belongs to no Steam user: the user whose saves were used last. */
	UPROPERTY()
	FString LastSteamUser;

	/** In the list that belongs to no Steam user: the user who took over its slots. */
	UPROPERTY()
	FString AdoptedBy;

	/** In the list that belongs to no Steam user: the player's own choice about Steam saves; 0 none, 1 on, 2 off. */
	UPROPERTY()
	uint8 SteamChoice = 0;

	FESaveSlotInfo* FindSlot(const FString& SlotName);
	const FESaveSlotInfo* FindSlot(const FString& SlotName) const;

	/** Lists the slot, or replaces what is listed for it. Copy is the file (0 or 1) that holds this save. */
	void RecordSlot(const FESaveSlotInfo& Info, int32 Copy);

	void RemoveSlot(const FString& SlotName);
};
