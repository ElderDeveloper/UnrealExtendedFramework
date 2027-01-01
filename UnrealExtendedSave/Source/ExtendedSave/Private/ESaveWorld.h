// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveReader.h"
#include "ESaveValueArchive.h"
#include "ESaveWriter.h"

class AActor;
class FESaveRestore;
class UESaveableComponent;
class UESaveGameData;
class UESaveSubsystem;
class UWorld;

/** Tells objects about a save or a load, if they have events for it. */
namespace ESaveEvents
{
	void BeforeSave(UObject* Object);

	/** bFromSave: the values come from a save, and are not the defaults of a new game. */
	void AfterLoad(UObject* Object, bool bFromSave);
}

/**
 * The saved actors and objects of the running game, by the id they are saved under.
 *
 * For one capture or load at a time: it looks through the world once, and again when more actors have come.
 */
class FESaveWorldDirectory : public IESaveDirectory
{
public:
	/** Restore: the load that asks, null for a capture. A save object that it is the first to ask for joins it. */
	FESaveWorldDirectory(UESaveSubsystem& InSave, FESaveRestore* InRestore);

	virtual FName GetId(const UObject& Object) override;
	virtual UObject* Find(FName Id) override;
	virtual void Report(const FString& Subject, const FString& Problem) override;

	/** An actor that a load spawns. It can be found from now on, although it has no Saveable component yet when that one comes from its Blueprint. */
	void AddSpawning(FName Id, AActor& Actor);

	/** Looks through the world again when it is asked next. */
	void Refresh() { SeenSerial = INDEX_NONE; }

private:
	void Collect();
	AActor* FindPlaced(const FString& Id) const;

	UESaveSubsystem& Save;
	FESaveRestore* Restore;
	TMap<FName, TWeakObjectPtr<UObject>> Known;
	TMap<FName, TWeakObjectPtr<AActor>> Spawning;
	/** What was live when it looked, as UESaveSubsystem::LiveSerial. */
	int32 SeenSerial = INDEX_NONE;
};

/** Takes the state of actors and objects. One for everything that is captured together. */
class FESaveCapture
{
public:
	/** Data is where the records will go. bTells: objects hear On Before Save. */
	FESaveCapture(UESaveSubsystem& InSave, UESaveGameData& Data, bool bInTells = true);

	/** Tells the actor and its components that they are saved, and writes them. They may destroy themselves meanwhile. */
	bool Capture(UESaveableComponent& Component, FESaveRecord& OutRecord);

	/** bWhole for a save object: everything in it is saved. */
	void Capture(UObject& Object, FName Id, bool bWhole, FESaveRecord& OutRecord);

	FESaveWorldDirectory& GetDirectory() { return Directory; }
	bool IsFor(const UESaveGameData* Data) const { return Destination.Get() == Data; }

private:
	TStrongObjectPtr<UESaveGameData> Destination;
	FESaveWorldDirectory Directory;
	FESaveWriter Writer;
	int32 Build;
	bool bTells;
};

/**
 * Brings actors and objects back to what a save says, any number together: first they are all there, then each
 * gets its values, and then they are told. So a variable can point to any of them, and On After Load can use
 * all of them.
 */
class FESaveRestore
{
public:
	/** Data is where the records come from. */
	FESaveRestore(UESaveSubsystem& InSave, const UESaveGameData& Data);
	~FESaveRestore();
	FESaveRestore(const FESaveRestore&) = delete;
	FESaveRestore& operator=(const FESaveRestore&) = delete;

	/** Puts the component's actor to its saved place, or destroys it if the save says that it is gone, and takes in its record. */
	void Add(UESaveableComponent& Component, const FESaveRecord& Record);

	/** bWhole for a save object: everything in it is saved. */
	void Add(UObject& Object, const FESaveRecord& Record, bool bWhole);

	/** An object that has its defaults because the save knows nothing about it. It is told together with the others. */
	void AddFresh(UObject& Object);

	/** Whether this load is from Data. */
	bool IsFrom(const UESaveGameData& Data) const { return Source == &Data; }

	/**
	 * Creates the actors of World that the save has and the level has not. They begin to exist here, so that others can
	 * point to them, and are finished in FinishSpawning. If the world has begun play they begin play there as well.
	 */
	void SpawnMissing(UWorld& World);
	void FinishSpawning();

	/** Gives an actor that is being spawned the id it was saved under, as soon as it has a Saveable component. */
	void Identify(UESaveableComponent& Component) const;

	/** Between SpawnMissing and FinishSpawning: the actor is not constructed yet, which would undo what it is given now. */
	bool IsSpawning(const AActor* Actor) const;

	void ReadValues();
	/** Reads what pointed to something that was not there the first time. */
	void ReadMissing();
	/** Calls On Upgrade, On After Load and On Loaded. */
	void Notify();
	/** Calls On Upgrade only, for objects that exist just to be compared with others. */
	void Upgrade();

private:
	struct FTold
	{
		TWeakObjectPtr<UObject> Object;
		/** Set for actors. */
		TWeakObjectPtr<UESaveableComponent> Component;
		TArray<FName> SavedComponents;
		/** Its place in the reader; none for an object with its defaults. */
		int32 Subject = INDEX_NONE;
		/** The version of its class that saved it. */
		int32 SavedVersion = 0;
		bool bUpgraded = false;
	};

	struct FSpawned
	{
		TWeakObjectPtr<AActor> Actor;
		FName Id;
		FTransform Transform;
		bool bFinished = false;
	};

	UESaveSubsystem& Save;
	const UESaveGameData* Source;
	FESaveWorldDirectory Directory;
	FESaveReader Reader;
	TArray<FTold> ToTell;
	TArray<FSpawned> Spawned;
};
