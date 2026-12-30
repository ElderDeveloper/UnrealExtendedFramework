// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "ESaveableInterface.h"
#include "Math/RandomStream.h"
#include "StructUtils/InstancedStruct.h"
#include "ESaveCheckTypes.generated.h"

/**
 * Examples for FESaveCheck, not for use in games. Together they hold every kind of variable a game may save.
 */

UENUM()
enum class EESaveCheckKind : uint8
{
	None,
	Sword,
	Potion
};

/** No field is marked, like Unreal's own structs: saved whole. */
USTRUCT()
struct FESaveCheckStack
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
struct FESaveCheckEntryBase
{
	GENERATED_BODY()

	/** Not marked, while the struct below has marks: left alone. */
	UPROPERTY()
	int32 Inherited = 1;
};

/** One field is marked: only that one is saved. */
USTRUCT()
struct FESaveCheckEntry : public FESaveCheckEntryBase
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	int32 Marked = 1;

	UPROPERTY()
	int32 Unmarked = 1;
};

/** Only ever inside an instanced struct, where no variable's type leads to it. */
USTRUCT()
struct FESaveCheckLetter
{
	GENERATED_BODY()

	UPROPERTY()
	FString Text;

	UPROPERTY()
	int32 Page = 1;
};

/** Its map has an entry by default. A load has to empty it wherever the struct is, also when it is made anew in a list. */
USTRUCT()
struct FESaveCheckPouch
{
	GENERATED_BODY()

	FESaveCheckPouch();

	UPROPERTY()
	TMap<FName, int32> Ammo;
};

/** Points to an actor from inside a struct. */
USTRUCT()
struct FESaveCheckBond
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AActor> Partner;

	UPROPERTY()
	FName Reason;
};

/** Every kind of value, all of them marked. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckValues : public UObject
{
	GENERATED_BODY()

public:
	UESaveCheckValues();

	/** Other values than the defaults, everywhere. Another Set gives other values, and other entries in lists. */
	void Fill(int32 Set);

	UPROPERTY(SaveGame)
	bool bFlag = true;

	UPROPERTY(SaveGame)
	uint8 Byte = 1;

	UPROPERTY(SaveGame)
	EESaveCheckKind Kind = EESaveCheckKind::Sword;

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
	FESaveCheckStack Stack;

	/** Holds a letter. */
	UPROPERTY(SaveGame)
	FInstancedStruct Instanced;

	UPROPERTY(SaveGame)
	int32 Fixed[3];

	UPROPERTY(SaveGame)
	TArray<int32> Numbers;

	UPROPERTY(SaveGame)
	TArray<FESaveCheckStack> Stacks;

	/** Has an entry by default. */
	UPROPERTY(SaveGame)
	TSet<FName> Found;

	/** Has an entry by default. */
	UPROPERTY(SaveGame)
	TMap<FName, int32> Ammo;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveCheckStack> Slots;

	UPROPERTY(SaveGame)
	TMap<EESaveCheckKind, float> ByKind;

	/** The mark wins. */
	UPROPERTY(SaveGame, Transient)
	int32 MarkedTransient = 1;

	UPROPERTY(SaveGame)
	FESaveCheckEntry Entry;

	UPROPERTY(SaveGame)
	TArray<FESaveCheckEntry> Entries;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveCheckEntry> EntriesByName;

	UPROPERTY(SaveGame)
	FESaveCheckPouch Pouch;

	UPROPERTY(SaveGame)
	TArray<FESaveCheckPouch> Pouches;

	/** Unreal's property writes this one; the plugin knows no more about it than its size. */
	UPROPERTY(SaveGame)
	TOptional<int32> Maybe;

	/** Several flags at once have no name. */
	UPROPERTY(SaveGame)
	EESaveCheckKind Flags = EESaveCheckKind::None;

	UPROPERTY()
	int32 NotMarked = 1;
};

/** An object that lives inside the saved one, like an item in an inventory. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckItem : public UObject, public IESaveable
{
	GENERATED_BODY()

public:
	UESaveCheckItem();

	virtual void OnBeforeSave_Implementation() override { ++BeforeSaveCalls; }

	/** Not a variable of Unreal, and not saved. */
	int32 BeforeSaveCalls = 0;

	/** More items in the item, with an entry by default. */
	UPROPERTY(SaveGame)
	TMap<FName, TObjectPtr<UESaveCheckItem>> Parts;

	UPROPERTY(SaveGame)
	FName Item;

	UPROPERTY(SaveGame)
	int32 Charges = 3;

	/** An item in the item. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> Attachment;

	/** Points back to the actor. */
	UPROPERTY(SaveGame)
	TObjectPtr<AActor> Holder;

	UPROPERTY()
	int32 NotMarked = 1;
};

UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckScope : public UESaveCheckItem
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	float Zoom = 1.f;
};

/** What UESaveCheckScope was called in an older version of the game. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckOldScope : public UESaveCheckItem
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	float Zoom = 1.f;
};

/** An item of an older version, and what became of it: a base class that no object can have. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckOldTrap : public UESaveCheckItem
{
	GENERATED_BODY()
};

UCLASS(Abstract, NotBlueprintable, HideDropdown)
class UESaveCheckTrap : public UESaveCheckItem
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	int32 Count = 1;
};

/** An actor with what actors in a game save: a few values, other actors, and objects of its own. */
UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class AESaveCheckActor : public AActor
{
	GENERATED_BODY()

public:
	AESaveCheckActor();

	/** Values only, the same for every number. */
	void FillValues(int32 Number);

	UPROPERTY(SaveGame)
	int32 Health = 100;

	UPROPERTY(SaveGame)
	FString Title;

	UPROPERTY(SaveGame)
	FVector Waypoint = FVector::ZeroVector;

	UPROPERTY(SaveGame)
	FESaveCheckStack Held;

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
	FESaveCheckBond Bond;

	/** A component of another actor. */
	UPROPERTY(SaveGame)
	TObjectPtr<UActorComponent> Socket;

	/** One of its own. */
	UPROPERTY(SaveGame)
	TWeakObjectPtr<UActorComponent> OwnSocket;

	UPROPERTY(SaveGame)
	TScriptInterface<IESaveable> Speaker;

	UPROPERTY(SaveGame)
	TSet<TObjectPtr<AActor>> Known;

	UPROPERTY(SaveGame)
	TObjectPtr<UObject> Asset;

	UPROPERTY(SaveGame)
	TSubclassOf<AActor> Shape;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> Weapon;

	UPROPERTY(SaveGame)
	TArray<TObjectPtr<UESaveCheckItem>> Bag;

	/** Something the game makes itself when it needs it. A load leaves the variable alone. */
	UPROPERTY(SaveGame)
	TObjectPtr<UObject> Glow;

	/** Made by the constructor, so a load must fill it and not make another. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> BuiltIn;

	UPROPERTY()
	TObjectPtr<UESaveCheckComponent> Pouch;
};

/** A game's own save object: nothing is marked, and everything is saved. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckProgress : public USaveGame
{
	GENERATED_BODY()

public:
	void Fill();

	UPROPERTY()
	int32 Money = 100;

	UPROPERTY()
	TArray<FName> Unlocks;

	UPROPERTY()
	TMap<FName, FESaveCheckStack> Chests;

	/** Whole here, although one field is marked. */
	UPROPERTY()
	FESaveCheckEntry Entry;

	UPROPERTY()
	TObjectPtr<UESaveCheckItem> Keepsake;

	UPROPERTY(Transient)
	int32 Cached = 1;
};

/** The struct of an older version of the game. */
USTRUCT()
struct FESaveCheckOldPack
{
	GENERATED_BODY()

	UPROPERTY()
	FName Item;

	/** Called Number today. */
	UPROPERTY()
	int32 Amount = 1;

	UPROPERTY()
	bool bLocked = false;
};

/** FESaveCheckOldPack today: the struct and one field have new names. */
USTRUCT()
struct FESaveCheckNewPack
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
struct FESaveCheckOldCrate
{
	GENERATED_BODY()

	UPROPERTY()
	FESaveCheckOldPack Inside;

	UPROPERTY()
	TArray<FESaveCheckOldPack> Row;

	UPROPERTY()
	TMap<FName, FESaveCheckOldPack> ByName;
};

/** FESaveCheckOldCrate today. */
USTRUCT()
struct FESaveCheckNewCrate
{
	GENERATED_BODY()

	UPROPERTY()
	FESaveCheckNewPack Inside;

	UPROPERTY()
	TArray<FESaveCheckNewPack> Row;

	UPROPERTY()
	TMap<FName, FESaveCheckNewPack> ByName;
};

/** A class as it was when the save was made. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckOld : public UObject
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

	UPROPERTY(SaveGame)
	FString StringToInt;

	UPROPERTY(SaveGame)
	int32 IntToByte = 0;

	UPROPERTY(SaveGame)
	FName NameToKind;

	UPROPERTY(SaveGame)
	bool bBoolToInt = false;

	UPROPERTY(SaveGame)
	TArray<int32> IntsToFloats;

	UPROPERTY(SaveGame)
	TArray<FName> NamesToSet;

	UPROPERTY(SaveGame)
	TArray<int32> ListToInt;

	/** These two are gone today. */
	UPROPERTY(SaveGame)
	TArray<FString> Removed;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> RemovedItem;

	/** The same item once more, so that the first place it is saved in is one that is gone today. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> KeptItem;

	UPROPERTY(SaveGame)
	FESaveCheckOldPack Pack;

	UPROPERTY(SaveGame)
	TArray<FESaveCheckOldPack> Packs;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveCheckOldPack> PacksByName;

	UPROPERTY(SaveGame)
	FESaveCheckOldCrate Crate;

	UPROPERTY(SaveGame, Transient)
	int32 MarkedTransient = 0;

	UPROPERTY(SaveGame)
	TSoftClassPtr<UObject> SoftClass;

	UPROPERTY(SaveGame)
	TSubclassOf<UObject> AnyClass;

	/** An item of a class that is called UESaveCheckScope today. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> Scope;

	/** An item of a class that is abstract today. */
	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> Trap;

	/** An item, while today only a component fits. */
	UPROPERTY(SaveGame)
	TObjectPtr<UObject> OtherType;

	UPROPERTY(SaveGame)
	int32 Last = 0;
};

/** UESaveCheckOld today. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveCheckNew : public UObject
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

	UPROPERTY(SaveGame)
	int32 StringToInt = 0;

	UPROPERTY(SaveGame)
	uint8 IntToByte = 0;

	UPROPERTY(SaveGame)
	EESaveCheckKind NameToKind = EESaveCheckKind::None;

	UPROPERTY(SaveGame)
	int32 bBoolToInt = 0;

	UPROPERTY(SaveGame)
	TArray<float> IntsToFloats;

	UPROPERTY(SaveGame)
	TSet<FName> NamesToSet;

	/** Nothing sensible can become of this one. */
	UPROPERTY(SaveGame)
	int32 ListToInt = 5;

	/** Not in the old class. */
	UPROPERTY(SaveGame)
	int32 Added = 7;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> KeptItem;

	UPROPERTY(SaveGame)
	FESaveCheckNewPack Pack;

	UPROPERTY(SaveGame)
	TArray<FESaveCheckNewPack> Packs;

	UPROPERTY(SaveGame)
	TMap<FName, FESaveCheckNewPack> PacksByName;

	UPROPERTY(SaveGame)
	FESaveCheckNewCrate Crate;

	UPROPERTY(SaveGame, Transient)
	int32 MarkedTransient = 0;

	UPROPERTY(SaveGame)
	TSoftClassPtr<UObject> SoftClass;

	UPROPERTY(SaveGame)
	TSubclassOf<UObject> AnyClass;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> Scope;

	UPROPERTY(SaveGame)
	TObjectPtr<UESaveCheckItem> Trap;

	UPROPERTY(SaveGame)
	TObjectPtr<UActorComponent> OtherType;

	UPROPERTY(SaveGame)
	int32 Last = 0;
};

/** Reads two variables of UESaveCheckOld in a migration. */
USTRUCT()
struct FESaveCheckReadVariables
{
	GENERATED_BODY()

	UPROPERTY()
	int32 IntToFloat = 0;

	UPROPERTY()
	FESaveCheckOldPack Pack;
};

/** Writes variables of UESaveCheckNew in a migration. */
USTRUCT()
struct FESaveCheckWrittenVariables
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Added = 0;

	UPROPERTY()
	FESaveCheckNewPack Pack;
};
