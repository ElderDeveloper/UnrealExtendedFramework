// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"
#include "UObject/SoftObjectPath.h"
#include "ESaveTypes.generated.h"

/** What Load Slot does with the world. */
UENUM(BlueprintType)
enum class EESaveLoadMode : uint8
{
	/**
	 * Restores saveable objects that exist now and respawns saved runtime actors. Placed actors that
	 * were destroyed after the save come back only when their level is loaded again.
	 */
	ApplyToCurrentWorld,
	/** Opens the level the save was made in; objects restore themselves as they begin play. */
	OpenSavedLevel,
	/**
	 * Only save objects and registered objects get their state. The game opens a level itself, whichever it wants, and
	 * the actors there are restored as in any level that starts. What the running level holds is left behind.
	 */
	DataOnly
};

/** Where an object is saved. */
UENUM(BlueprintType)
enum class EESaveTarget : uint8
{
	/** In the slot that is being played: money, quests, the state of the world. */
	Slot,
	/**
	 * In the player's profile, beside the slots: unlocks, lifetime stats, settings. It is there before the first
	 * level opens, and neither a new game nor loading an old slot takes anything away from it.
	 */
	Profile
};

/** What happens when the profile changed both on this machine and in the cloud since the two last matched. */
UENUM(BlueprintType)
enum class EESaveProfileConflictPolicy : uint8
{
	/**
	 * Objects that only one side has are kept, and On Merge of an object that changed on both sides puts the two
	 * together. One that does not implement it is taken from the side that was saved last.
	 */
	Merge,
	/** The profile that was saved most recently. */
	NewestWins,
	/** The one on this machine. */
	PreferLocal,
	/** The one in the cloud. */
	PreferCloud
};

/**
 * Which copy wins a conflict: the slot changed both on this machine and in the cloud since the two
 * last matched. When only one side changed there is nothing to decide, and that side is copied.
 */
UENUM(BlueprintType)
enum class EESaveCloudConflictPolicy : uint8
{
	/** The copy saved most recently. */
	NewestWins,
	/** Keep the local copy and upload it. */
	PreferLocal,
	/** Take the cloud copy. */
	PreferCloud,
	/**
	 * Leave both alone and call On Cloud Conflict. The game shows the player both saves (Get Cloud
	 * Conflict) and answers with Resolve Cloud Conflict.
	 */
	AskPlayer
};

/** Where Steam saves stand, for an icon or an options menu. */
UENUM(BlueprintType)
enum class EESaveSteamState : uint8
{
	/** Steam saves are off: slots are kept on this machine only. */
	Off,
	/** On, but Steam cannot be reached: the Steam plugin is missing or the Steam client is not running. */
	NotAvailable,
	/** Slots are being compared, uploaded or downloaded. */
	Syncing,
	/** Every slot on this machine is on Steam too. */
	UpToDate,
	/** Some slots still have to go to Steam. That is tried again on its own. */
	Waiting,
	/** A slot changed on both sides and waits for Resolve Cloud Conflict. */
	Conflict
};

/** What the slot list shows without loading the save itself. */
USTRUCT(BlueprintType)
struct EXTENDEDSAVE_API FESaveSlotInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString SlotName;

	/** Set by the game when saving, e.g. "Chapter 3 - The Docks". */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FDateTime SaveTimeUtc;

	/** Seconds played in this save when it was made. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	double PlayTimeSeconds = 0.0;

	/** The level the save was made in. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString LevelName;

	/** CurrentSchemaVersion of the game that wrote it. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	int32 SchemaVersion = 0;

	/** The file format the plugin wrote it in. Is Save From Newer Version compares it, and the schema version, with this game's. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	int32 FileFormat = 0;

	/** The game's build version (FApp::GetBuildVersion) that wrote it. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString BuildVersion;

	/** Counts up with every save of any slot on this machine; the higher of two local copies is the newer. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	int64 SaveSequence = 0;

	/** Names this one save. A slot holds the same save here and in the cloud when both have the same revision. */
	UPROPERTY()
	FGuid Revision;

	/** The saves that were in this slot before, newest first. So two machines know which of their saves came after the other. */
	UPROPERTY()
	TArray<FGuid> EarlierRevisions;

	/** Whether the game attached a screenshot or another image to this save. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bHasThumbnail = false;

	/**
	 * That image (PNG or JPEG bytes). Slot lists leave it empty, because every save writes the whole list: Load Save Slot
	 * Thumbnail reads it for the slots that a menu shows. The two saves of a cloud conflict come with theirs.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	TArray<uint8> Thumbnail;

	/** Anything else the game wants to show in a slot list: difficulty, character name, ... */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	TMap<FString, FString> Extra;

	/** For the list of slots: keeps only whether there is an image. */
	void LeaveOutThumbnail()
	{
		bHasThumbnail |= Thumbnail.Num() > 0;
		Thumbnail.Empty();
	}
};

/**
 * The names and types of the variables in a save.
 *
 * The values only hold a number for each. It is made from the name and the type, so the same variable has the same
 * number in every save, and values can be moved from one save to another.
 */
struct EXTENDEDSAVE_API FESaveNames
{
	struct FVariable
	{
		FString Name;

		/** The plugin's ESaveValueType.h lists the types. */
		FString Type;
	};

	/** Returns the variable's number, which is never 0. */
	uint64 Add(const FString& Name, const FString& Type);

	const FVariable* Find(uint64 Number) const { return Variables.Find(Number); }

	/** Adds the variables of another save. */
	void Append(const FESaveNames& Other);

	void Serialize(FArchive& Ar);

	static uint64 GetNumber(const FString& Name, const FString& Type);

private:
	TMap<uint64, FVariable> Variables;
};

/** An object that is not an actor or component and lives inside a saved one, such as an item in an inventory. */
USTRUCT()
struct EXTENDEDSAVE_API FESaveInnerObject
{
	GENERATED_BODY()

	UPROPERTY()
	FSoftClassPath Class;

	/** Where it lived: the names on the way to it, such as "Inventory.Sword_3". */
	UPROPERTY()
	FString Path;

	/** The save id of the actor or object the path starts in; none for the one the record is about. */
	UPROPERTY()
	FName Owner;

	UPROPERTY()
	TArray<uint8> Values;

	friend bool operator==(const FESaveInnerObject& A, const FESaveInnerObject& B)
	{
		return A.Class == B.Class && A.Path == B.Path && A.Owner == B.Owner && A.Values == B.Values;
	}
};

/** One component's saved variables. */
USTRUCT()
struct EXTENDEDSAVE_API FESaveComponentRecord
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;

	UPROPERTY()
	TArray<uint8> Values;

	friend bool operator==(const FESaveComponentRecord& A, const FESaveComponentRecord& B)
	{
		return A.Name == B.Name && A.Values == B.Values;
	}
};

/** The saved state of one actor or object. */
USTRUCT()
struct EXTENDEDSAVE_API FESaveRecord
{
	GENERATED_BODY()

	UPROPERTY()
	FName Id;

	/** The world the actor lived in; empty for objects that do not belong to a world. */
	UPROPERTY()
	FString World;

	/** True for actors that a load spawns again. */
	UPROPERTY()
	bool bSpawned = false;

	/** A player's pawn, controller or state: restored when that player is there, never spawned by a load. */
	UPROPERTY()
	bool bPlayer = false;

	/** The class of a spawned actor, which a load spawns again, or of an object. */
	UPROPERTY()
	FSoftClassPath Class;

	/** A placed actor that was destroyed (picked up, killed) and must stay gone. */
	UPROPERTY()
	bool bDestroyed = false;

	UPROPERTY()
	bool bHasTransform = false;

	UPROPERTY()
	FTransform Transform;

	/** The version its own class gave the data, for save objects. */
	UPROPERTY()
	int32 Version = 0;

	/** Which of UESaveGameData::Builds wrote the values. */
	UPROPERTY()
	int32 Build = INDEX_NONE;

	/** The actor's or object's saved variables. The plugin's ESaveValueType.h describes how they are written. */
	UPROPERTY()
	TArray<uint8> Values;

	/** The saved variables of the actor's components. */
	UPROPERTY()
	TArray<FESaveComponentRecord> Components;

	/** Objects that the values above point to and that live in no other record. */
	UPROPERTY()
	TArray<FESaveInnerObject> Inner;

	/** Whether both hold the same values. They have to be from the same save, for they point to its builds. */
	bool HasSameState(const FESaveRecord& Other) const;
};

/**
 * Names a saved actor or object that may not be there at the moment, such as an actor in a level that is not loaded.
 *
 * A variable that points to an actor is empty when its level is gone, and stays empty when the level comes back. This
 * one keeps the actor's save id, and Find Referenced Object finds it whenever it is there.
 */
USTRUCT(BlueprintType)
struct EXTENDEDSAVE_API FESaveReference
{
	GENERATED_BODY()

	/** What it is saved under. None for a reference to nothing. */
	UPROPERTY(SaveGame, EditAnywhere, BlueprintReadWrite, Category = "Save")
	FName Id;

	bool IsSet() const { return !Id.IsNone(); }

	friend bool operator==(const FESaveReference& A, const FESaveReference& B) { return A.Id == B.Id; }
	friend bool operator!=(const FESaveReference& A, const FESaveReference& B) { return A.Id != B.Id; }
	friend uint32 GetTypeHash(const FESaveReference& Reference) { return GetTypeHash(Reference.Id); }
};

/** Payload of Extended.Save.* messages. */
USTRUCT(BlueprintType)
struct EXTENDEDSAVE_API FESaveMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	FString SlotName;

	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bSuccess = false;

	/** For Loaded: the newest copy could not be read and the backup was used. */
	UPROPERTY(BlueprintReadOnly, Category = "Save")
	bool bRestoredFromBackup = false;
};

/** Message bus channels the save subsystem sends on. Listen with Partial Match on Extended.Save for all of them. */
namespace ESaveMessages
{
	/** Before a save captures the world: last chance to write state into saveable objects. */
	EXTENDEDSAVE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Saving);
	EXTENDEDSAVE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Saved);
	EXTENDEDSAVE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Loaded);
	/** The slot list changed: a slot was saved, deleted or came from the cloud. Refresh load menus. */
	EXTENDEDSAVE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(SlotsChanged);
}

/** Codes save results use beyond EFResultCodes. */
namespace ESaveResultCodes
{
	/** The slot does not exist. */
	inline constexpr const TCHAR* NotFound = TEXT("NotFound");
	/** The slot exists but no copy of it could be read. */
	inline constexpr const TCHAR* Corrupt = TEXT("Corrupt");
	/** The save was written by a newer version of the game (higher schema version or file format); this one neither loads nor replaces it. */
	inline constexpr const TCHAR* NewerVersion = TEXT("NewerVersion");
	/** The save is in a file format that this version of the plugin no longer reads. */
	inline constexpr const TCHAR* OldFormat = TEXT("OldFormat");
	/** A migration step failed. */
	inline constexpr const TCHAR* MigrationFailed = TEXT("MigrationFailed");
	/** Writing to disk failed. */
	inline constexpr const TCHAR* WriteFailed = TEXT("WriteFailed");
	/** The game does not allow a save now; see Set Saving Blocked. */
	inline constexpr const TCHAR* Blocked = TEXT("Blocked");
	/** The level the save was made in no longer exists. */
	inline constexpr const TCHAR* LevelNotFound = TEXT("LevelNotFound");
	/** The slot changed both here and in the cloud, and neither copy may replace the other yet. */
	inline constexpr const TCHAR* CloudConflict = TEXT("CloudConflict");
}
