// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveGameData.h"
#include "ESaveTypes.h"
#include "ESaveValueType.h"
#include "UObject/StrongObjectPtr.h"

class IESaveDirectory;

/**
 * Reads records back into actors and objects, any number at once, so that what a variable points to is there
 * before the variable is read.
 *
 *     FESaveReader Reader(Directory, *Data);
 *     Reader.Add(Door, DoorRecord, false);
 *     Reader.Add(Key, KeyRecord, false);
 *     Reader.ReadValues();
 *
 * It calls nothing on the objects it fills; whoever uses it tells them once everything is read.
 */
class FESaveReader
{
public:
	/** Data: the save that the records are from. */
	FESaveReader(IESaveDirectory& InDirectory, const UESaveGameData& InData);
	~FESaveReader();
	FESaveReader(const FESaveReader&) = delete;
	FESaveReader& operator=(const FESaveReader&) = delete;

	/** Object gets the state in Record with the next ReadValues. bWhole as in FESaveWriter::Write. Returns its place, for GetInnerObjects. */
	int32 Add(UObject& Object, const FESaveRecord& Record, bool bWhole);

	/** Makes the objects that lived in the added ones, unless they are there, and then reads all values. The directory may add more meanwhile. */
	void ReadValues();

	/**
	 * Reads the variables once more that pointed to something which was not there. An object that lived in an actor
	 * which is still not there lives in the object that points to it from now on.
	 */
	void ReadMissing();

	/** The objects that got their values from that record, for telling them about the load. */
	TArray<UObject*> GetInnerObjects(int32 Subject) const;

	/** Fills a struct from the variables with the same names, for migrations. */
	bool ReadStruct(const TArray<uint8>& Values, int32 Build, const UScriptStruct* Struct, void* Value);

private:
	class FValues;

	struct FInner
	{
		TWeakObjectPtr<UObject> Object;
		/** Its values come from this record. Those of an object that lives in another saved one come from there. */
		bool bReads = false;
		/** What it lives in is not there yet. */
		bool bWaits = false;
	};

	struct FSubject
	{
		TWeakObjectPtr<UObject> Object;
		FESaveRecord Record;
		bool bWhole = false;
		bool bRead = false;
		TArray<FInner> Inner;
	};

	/** A variable or a type in the save. */
	struct FSavedVariable
	{
		FString Name;
		FString TypeText;
		FESaveValueType Type;
	};

	/** The variables that a class or struct has today. */
	struct FLayout
	{
		const TArray<FESaveVariable>* Variables = nullptr;
		/** By the number of a saved variable: its place in Variables, or INDEX_NONE when it is gone. */
		TMap<uint64, int32> Places;
	};

	/** A variable that pointed to something which was not there. */
	struct FMissing
	{
		const FSubject* Subject = nullptr;
		const TArray<uint8>* Values = nullptr;
		TWeakObjectPtr<UObject> Holder;
		int64 Start = 0;
	};

	/** Finds or makes the inner objects of a record: its own, or those that lived in other saved ones. With bLast none of these waits any more. */
	void MakeInnerObjects(FSubject& Subject, bool bOthers, bool bLast);
	FInner FindOrMake(UObject& Subject, UObject* Home, FName HomeId, const FESaveInnerObject& Saved);
	/** The object at Path in Home, or Home itself for an empty one. */
	UObject* FindInside(UObject& Home, FName HomeId, const FString& Path) const;
	void ReadSubject(FSubject& Subject);
	/** Reads the values of the inner objects that had to wait. */
	void ReadWaiting(FSubject& Subject);
	void ReadObject(const FSubject& Subject, const TArray<uint8>& Values, UObject& Holder);
	/** Null when the save does not know the number. */
	const FSavedVariable* FindSaved(uint64 Number);
	FLayout& GetLayout(const UStruct* Struct, bool bWhole);
	UScriptStruct* FindStruct(const FString& Path);
	/** What wrote the values of a record; null when it is what runs now, for which nothing has to be set. */
	const FESaveBuild* FindBuild(int32 Build) const;

	IESaveDirectory& Directory;
	/** Only read. */
	TStrongObjectPtr<UESaveGameData> Data;
	/** The place of what runs now in the save's builds. */
	int32 CurrentBuild = INDEX_NONE;
	FESaveLayouts Layouts;
	TMap<const UStruct*, TUniquePtr<FLayout>> MarkedLayouts;
	TMap<const UStruct*, TUniquePtr<FLayout>> WholeLayouts;
	TMap<uint64, TUniquePtr<FSavedVariable>> SavedVariables;
	TArray<TUniquePtr<FSubject>> Subjects;
	TArray<FMissing> Missing;
	/** Inner objects by the id of what they live in and their path. */
	TMap<FString, TWeakObjectPtr<UObject>> KnownInner;
	/** Inner objects that belong to a saved one already. */
	TSet<const UObject*> Taken;
	TMap<FString, UScriptStruct*> Structs;
};
