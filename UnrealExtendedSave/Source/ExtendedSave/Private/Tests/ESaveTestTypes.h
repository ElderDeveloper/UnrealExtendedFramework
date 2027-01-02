// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "ESaveableComponent.h"
#include "ESaveableInterface.h"
#include "ESaveGameData.h"
#include "ESaveMigration.h"
#include "ESaveObject.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "ESaveTestTypes.generated.h"

/** Types for the save plugin's automation tests. Not for use in games. */

UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestCounterComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	int32 Count = 0;
};

UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class AESaveTestActor : public AActor
{
	GENERATED_BODY()

public:
	AESaveTestActor()
	{
		RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
		Saveable = CreateDefaultSubobject<UESaveableComponent>(TEXT("Saveable"));
		Counter = CreateDefaultSubobject<UESaveTestCounterComponent>(TEXT("Counter"));
	}

	UPROPERTY(SaveGame)
	int32 Health = 100;

	UPROPERTY(SaveGame)
	FString Title;

	UPROPERTY(SaveGame)
	FVector Waypoint = FVector::ZeroVector;

	/** Not marked SaveGame: must keep its current value on load. */
	UPROPERTY()
	int32 NotSaved = 0;

	UPROPERTY()
	TObjectPtr<UESaveableComponent> Saveable;

	UPROPERTY()
	TObjectPtr<UESaveTestCounterComponent> Counter;
};

UCLASS(NotBlueprintable, NotPlaceable, HideDropdown)
class AESaveTestPawn : public APawn
{
	GENERATED_BODY()

public:
	AESaveTestPawn()
	{
		RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
		Saveable = CreateDefaultSubobject<UESaveableComponent>(TEXT("Saveable"));
	}

	UPROPERTY(SaveGame)
	int32 Health = 100;

	UPROPERTY()
	TObjectPtr<UESaveableComponent> Saveable;
};

UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestObject : public UObject, public IESaveable
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	int32 Score = 0;

	UPROPERTY(SaveGame)
	TArray<FString> Unlocked;

	TFunction<void()> BeforeSave;
	int32 BeforeSaveCalls = 0;
	int32 AfterLoadCalls = 0;

	virtual FName GetSaveId_Implementation() const override { return TEXT("ESaveTestObject"); }
	virtual void OnBeforeSave_Implementation() override
	{
		++BeforeSaveCalls;
		if (BeforeSave) BeforeSave();
	}
	virtual void OnAfterLoad_Implementation() override { ++AfterLoadCalls; }
};

/** Migration fields, including a reference that may need an owning record. */
USTRUCT()
struct FESaveTestMigrationFields
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<int32> Numbers;

	UPROPERTY()
	int32 Score = 0;

	UPROPERTY()
	TObjectPtr<UESaveTestObject> Other = nullptr;

	UPROPERTY()
	double Fraction = 0.0;

	UPROPERTY()
	uint64 Identifier = 0;
};

USTRUCT()
struct FESaveTestCollectionFields
{
	GENERATED_BODY()

	UPROPERTY()
	TMap<int32, FString> Inventory;

	UPROPERTY()
	TArray<FString> Names;

	UPROPERTY()
	TSet<int32> Unlocks;

	UPROPERTY()
	int32 Score = 0;
};

USTRUCT()
struct FESaveTestNumericCollections
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Score = 0;

	UPROPERTY()
	TArray<int32> Unlocks;

	UPROPERTY()
	TMap<int32, int64> Counters;
};

USTRUCT()
struct FESaveTestNarrowFields
{
	GENERATED_BODY()

	UPROPERTY()
	TMap<uint8, FString> Inventory;

	UPROPERTY()
	TSet<uint8> Unlocks;

	UPROPERTY()
	int32 Score = 0;
};

/** Something in a bag, without an actor of its own. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestItem : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FName Item;
};

/** What a slot of a small game holds. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestProgress : public UESaveObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FString Step;

	UPROPERTY()
	int32 Money = 10;

	UPROPERTY()
	TArray<TObjectPtr<UESaveTestItem>> Bag;

	UPROPERTY()
	TObjectPtr<AActor> Partner;

	TFunction<void()> AfterLoad;
	int32 AfterLoadCalls = 0;

	virtual void OnAfterLoad_Implementation() override
	{
		++AfterLoadCalls;
		if (AfterLoad) AfterLoad();
	}
};

/** A large numeric array that goes through normal object capture and restore. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestBulkProgress : public UESaveObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<uint8> Bytes;
};

/** What belongs to the player of that game. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestUnlocks : public UESaveObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TSet<FName> Unlocks;

	virtual bool OnMerge_Implementation(UObject* Other) override
	{
		Unlocks.Append(CastChecked<UESaveTestUnlocks>(Other)->Unlocks);
		return true;
	}
};

/** Upgrades schema 1 to 2: the object's OldScore became Score. */
UCLASS(NotBlueprintable, HideDropdown)
class UESaveTestMigration : public UESaveMigration
{
	GENERATED_BODY()

public:
	UESaveTestMigration()
	{
		FromVersion = 1;
	}

	virtual bool Migrate_Implementation(UESaveGameData* Data) override
	{
		Data->RenameSavedProperty(TEXT("OldScore"), TEXT("Score"));
		Data->Info.Extra.Add(TEXT("Migrated"), TEXT("yes"));
		return true;
	}
};
