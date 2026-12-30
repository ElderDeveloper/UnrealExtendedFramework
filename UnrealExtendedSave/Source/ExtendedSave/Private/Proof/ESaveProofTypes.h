// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "Math/RandomStream.h"
#include "StructUtils/InstancedStruct.h"
#include "ESaveProofTypes.generated.h"

/**
 * Types for the proof of the new save format, step 1 of Docs/DevelopmentPlan.md. Not for use in games.
 *
 * Together they hold every kind of variable a game may save. The tests of the new writer take them over
 * in step 2.
 */

UENUM()
enum class EESaveProofKind : uint8
{
	None,
	Sword,
	Potion
};

/** No field is marked, like Unreal's own structs: saved whole. */
USTRUCT()
struct FESaveProofStack
{
	GENERATED_BODY()

	UPROPERTY()
	FName Item;

	UPROPERTY()
	int32 Amount = 1;

	UPROPERTY()
	double Weight = 0.0;

	UPROPERTY()
	TArray<FString> Notes;

	UPROPERTY()
	TMap<FName, int32> Stats;

	/** One of Unreal's own structs. A game cannot change which of its fields are marked. */
	UPROPERTY()
	FRandomStream Random;
};

USTRUCT()
struct FESaveProofEntryBase
{
	GENERATED_BODY()

	/** Not marked, while the struct below has marks: left alone. */
	UPROPERTY()
	int32 Inherited = 1;
};

/** One field is marked: only that one is saved. */
USTRUCT()
struct FESaveProofEntry : public FESaveProofEntryBase
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	int32 Marked = 1;

	UPROPERTY()
	int32 Unmarked = 1;
};

/** Only ever inside an instanced struct, where no variable's type leads to it. */
USTRUCT()
struct FESaveProofLetter
{
	GENERATED_BODY()

	UPROPERTY()
	FString Text;

	UPROPERTY()
	int32 Page = 1;
};

/** Its map has an entry by default. Every map is emptied before a load, except where Unreal makes the struct itself. */
USTRUCT()
struct FESaveProofPouch
{
	GENERATED_BODY()

	FESaveProofPouch();

	UPROPERTY()
	TMap<FName, int32> Ammo;
};

/** Points to an actor from inside a struct. */
USTRUCT()
struct FESaveProofBond
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AActor> Partner;

	UPROPERTY()
	FName Reason;
};

/** Every kind of value, all of them marked. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofValues : public UObject
{
	GENERATED_BODY()

public:
	UESaveProofValues();

	/** Other values than the defaults, everywhere. Another Set gives other values, and other entries in lists. */
	void Fill(int32 Set);

	UPROPERTY(SaveGame)
	bool bFlag = true;

	UPROPERTY(SaveGame)
	uint8 Byte = 1;

	UPROPERTY(SaveGame)
	EESaveProofKind Kind = EESaveProofKind::Sword;

	UPROPERTY(SaveGame)
	int32 Number = 100;

	UPROPERTY(SaveGame)
	int64 Big = 1;

	UPROPERTY(SaveGame)
	float Single = 1.f;

	UPROPERTY(SaveGame)
	double Exact = 1.0;

	UPROPERTY(SaveGame)
	FString Title = TEXT("Default");

	UPROPERTY(SaveGame)
	FName Id = TEXT("Default");

	UPROPERTY(SaveGame)
	FText Plain;

	/** Has a key, so that it follows a change of language. */
	UPROPERTY(SaveGame)
	FText Localized;

	UPROPERTY(SaveGame)
	FText Formatted;

	UPROPERTY(SaveGame)
	FVector Place = FVector::OneVector;

	UPROPERTY(SaveGame)
	FRotator Facing = FRotator(1.0, 1.0, 1.0);

	UPROPERTY(SaveGame)
	FQuat Turn = FQuat::Identity;

	UPROPERTY(SaveGame)
	FTransform Frame;

	UPROPERTY(SaveGame)
	FLinearColor Tint = FLinearColor::White;

	UPROPERTY(SaveGame)
	FColor Paint = FColor::White;

	UPROPERTY(SaveGame)
	FGuid Guid;

	UPROPERTY(SaveGame)
	FDateTime Date = FDateTime(1);

	UPROPERTY(SaveGame)
	FTimespan Span = FTimespan(1);

	UPROPERTY(SaveGame)
	FRandomStream Random;

	UPROPERTY(SaveGame)
	FGameplayTagContainer Tags;

	UPROPERTY(SaveGame)
	FSoftObjectPath Path;

	UPROPERTY(SaveGame)
	TSoftObjectPtr<UObject> SoftObject;

	UPROPERTY(SaveGame)
	TSoftClassPtr<UObject> SoftClass;

	UPROPERTY(SaveGame)
	TSubclassOf<UObject> AnyClass;

	UPROPERTY(SaveGame)
	FESaveProofStack Stack;

	/** Holds a letter. */
	UPROPERTY(SaveGame)
	FInstancedStruct Instanced;

	UPROPERTY(SaveGame)
	int32 Fixed[3];

	UPROPERTY(SaveGame)
	TArray<int32> Numbers;

	UPROPERTY(SaveGame)
	TArray<FESaveProofStack> Stacks;

	/** Has an entry by default. */
	UPROPERTY(SaveGame)
	TSet<FName> Found;

	/** Has an entry by default. */
	UPROPERTY(SaveGame)
	TMap<FName, int32> Ammo;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveProofStack> Slots;

	UPROPERTY(SaveGame)
	TMap<EESaveProofKind, float> ByKind;

	/** Unreal leaves a Transient variable out of what it writes to a disk. The mark has to win. */
	UPROPERTY(SaveGame, Transient)
	int32 MarkedTransient = 1;

	UPROPERTY(SaveGame)
	FESaveProofEntry Entry;

	UPROPERTY(SaveGame)
	TArray<FESaveProofEntry> Entries;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveProofEntry> EntriesByName;

	UPROPERTY(SaveGame)
	FESaveProofPouch Pouch;

	/** Not part of a check. The report says what Unreal does with it. */
	UPROPERTY(SaveGame)
	TArray<FESaveProofPouch> Pouches;

	UPROPERTY()
	int32 NotMarked = 1;
};

/** An object that lives inside the saved one, like an item in an inventory. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofItem : public UObject
{
	GENERATED_BODY()

public:
	UESaveProofItem();

	/**
	 * More items in the item. The first variable on purpose, and with an entry by default: when an item is read as
	 * part of this map, its own map is the next thing to empty.
	 */
	UPROPERTY(SaveGame)
	TMap<FName, TObjectPtr<UESaveProofItem>> Parts;

	UPROPERTY(SaveGame)
	FName Item;

	UPROPERTY(SaveGame)
	int32 Charges = 3;

	/** An item in the item. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> Attachment;

	/** Points back to the actor. */
	UPROPERTY(SaveGame)
	TObjectPtr<AActor> Holder;

	UPROPERTY()
	int32 NotMarked = 1;
};

UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofScope : public UESaveProofItem
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	float Zoom = 1.f;
};

/** What UESaveProofScope was called in an older version of the game. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofOldScope : public UESaveProofItem
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	float Zoom = 1.f;
};

/** An item of an older version, and what became of it: a base class that no object can have. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofOldTrap : public UESaveProofItem
{
	GENERATED_BODY()
};

UCLASS(Abstract, NotBlueprintable, HideDropdown)
class UESaveProofTrap : public UESaveProofItem
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	int32 Count = 1;
};

/** An actor with what actors in a game save: a few values, other actors, and objects of its own. */
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class AESaveProofActor : public AActor
{
	GENERATED_BODY()

public:
	AESaveProofActor();

	/** Values only, the same for every number. */
	void FillValues(int32 Number);

	UPROPERTY(SaveGame)
	int32 Health = 100;

	UPROPERTY(SaveGame)
	FString Title;

	UPROPERTY(SaveGame)
	FVector Waypoint = FVector::ZeroVector;

	UPROPERTY(SaveGame)
	FESaveProofStack Held;

	UPROPERTY(SaveGame)
	TMap<FName, int32> Stats;

	UPROPERTY(SaveGame)
	TObjectPtr<AActor> Friend;

	UPROPERTY(SaveGame)
	TWeakObjectPtr<AActor> Watched;

	UPROPERTY(SaveGame)
	TArray<TObjectPtr<AActor>> Party;

	UPROPERTY(SaveGame)
	TMap<FName, TObjectPtr<AActor>> Seats;

	UPROPERTY(SaveGame)
	FESaveProofBond Bond;

	/** A component of another actor. */
	UPROPERTY(SaveGame)
	TObjectPtr<UActorComponent> Socket;

	UPROPERTY(SaveGame)
	TObjectPtr<UObject> Asset;

	UPROPERTY(SaveGame)
	TSubclassOf<AActor> Shape;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> Weapon;

	UPROPERTY(SaveGame)
	TArray<TObjectPtr<UESaveProofItem>> Bag;

	/** Made by the constructor, so a load must fill it and not make another. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> BuiltIn;

	UPROPERTY()
	TObjectPtr<UESaveProofComponent> Pouch;
};

/** A game's own save object: nothing is marked, and everything is saved. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofProgress : public USaveGame
{
	GENERATED_BODY()

public:
	void Fill();

	UPROPERTY()
	int32 Money = 100;

	UPROPERTY()
	TArray<FName> Unlocks;

	UPROPERTY()
	TMap<FName, FESaveProofStack> Chests;

	/** Whole here, although one field is marked. */
	UPROPERTY()
	FESaveProofEntry Entry;

	UPROPERTY()
	TObjectPtr<UESaveProofItem> Keepsake;

	UPROPERTY(Transient)
	int32 Cached = 1;
};

/** The struct of an older version of the game. */
USTRUCT()
struct FESaveProofOldPack
{
	GENERATED_BODY()

	UPROPERTY()
	FName Item;

	/** Called Number today. */
	UPROPERTY()
	int32 Amount = 1;

	/** Last on purpose. Unreal reads a bool in another way than everything else, and the next pack in a list follows. */
	UPROPERTY()
	bool bLocked = false;
};

/** FESaveProofOldPack today: the struct and one field have new names. */
USTRUCT()
struct FESaveProofNewPack
{
	GENERATED_BODY()

	UPROPERTY()
	FName Item;

	UPROPERTY()
	int32 Number = 1;

	UPROPERTY()
	bool bLocked = false;
};

/** Packs inside another struct, in variables without a mark. */
USTRUCT()
struct FESaveProofOldCrate
{
	GENERATED_BODY()

	UPROPERTY()
	FESaveProofOldPack Inside;

	UPROPERTY()
	TArray<FESaveProofOldPack> Row;

	UPROPERTY()
	TMap<FName, FESaveProofOldPack> ByName;
};

/** FESaveProofOldCrate today. */
USTRUCT()
struct FESaveProofNewCrate
{
	GENERATED_BODY()

	UPROPERTY()
	FESaveProofNewPack Inside;

	UPROPERTY()
	TArray<FESaveProofNewPack> Row;

	UPROPERTY()
	TMap<FName, FESaveProofNewPack> ByName;
};

/** A class as it was when the save was made. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofOld : public UObject
{
	GENERATED_BODY()

public:
	void Fill();

	/** Called Vigour today. */
	UPROPERTY(SaveGame)
	int32 Health = 100;

	UPROPERTY(SaveGame)
	int32 IntToFloat = 0;

	UPROPERTY(SaveGame)
	float FloatToDouble = 0.f;

	UPROPERTY(SaveGame)
	int32 IntToBig = 0;

	UPROPERTY(SaveGame)
	FName NameToString;

	/** These two are gone today. */
	UPROPERTY(SaveGame)
	TArray<FString> Removed;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> RemovedItem;

	/** The same item once more, so that the first place it is saved in is one that is gone today. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> KeptItem;

	UPROPERTY(SaveGame)
	FESaveProofOldPack Pack;

	UPROPERTY(SaveGame)
	TArray<FESaveProofOldPack> Packs;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveProofOldPack> PacksByName;

	UPROPERTY(SaveGame)
	FESaveProofOldCrate Crate;

	/** In front of the soft class on purpose. What lets this one through must not change how the next one is read. */
	UPROPERTY(SaveGame, Transient)
	int32 MarkedTransient = 0;

	UPROPERTY(SaveGame)
	TSoftClassPtr<UObject> SoftClass;

	UPROPERTY(SaveGame)
	TSubclassOf<UObject> AnyClass;

	/** An item of a class that is called UESaveProofScope today. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> Scope;

	/** An item of a class that is abstract today. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> Trap;

	/** An item, while today only a component fits. */
	UPROPERTY(SaveGame)
	TObjectPtr<UObject> OtherType;

	UPROPERTY(SaveGame)
	int32 Last = 0;
};

/** UESaveProofOld today. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofNew : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	int32 Vigour = 100;

	UPROPERTY(SaveGame)
	float IntToFloat = 0.f;

	UPROPERTY(SaveGame)
	double FloatToDouble = 0.0;

	UPROPERTY(SaveGame)
	int64 IntToBig = 0;

	UPROPERTY(SaveGame)
	FString NameToString;

	/** Not in the old class. */
	UPROPERTY(SaveGame)
	int32 Added = 7;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> KeptItem;

	UPROPERTY(SaveGame)
	FESaveProofNewPack Pack;

	UPROPERTY(SaveGame)
	TArray<FESaveProofNewPack> Packs;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveProofNewPack> PacksByName;

	UPROPERTY(SaveGame)
	FESaveProofNewCrate Crate;

	UPROPERTY(SaveGame, Transient)
	int32 MarkedTransient = 0;

	UPROPERTY(SaveGame)
	TSoftClassPtr<UObject> SoftClass;

	UPROPERTY(SaveGame)
	TSubclassOf<UObject> AnyClass;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> Scope;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveProofItem> Trap;

	UPROPERTY(SaveGame)
	TObjectPtr<UActorComponent> OtherType;

	UPROPERTY(SaveGame)
	int32 Last = 0;
};

/** The saved values of one object. */
USTRUCT()
struct FESaveProofBlob
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<uint8> Bytes;
};

/** What size and time are measured with. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveProofFile : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TMap<FName, FESaveProofBlob> Records;
};
