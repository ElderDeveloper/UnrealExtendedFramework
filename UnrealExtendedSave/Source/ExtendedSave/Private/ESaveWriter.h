// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveTypes.h"
#include "ESaveValueType.h"

class IESaveDirectory;
class UActorComponent;

/**
 * Writes the saved variables of actors and objects into their records. Save objects and marked variables go
 * through it alike; they differ only in which variables are taken.
 *
 * Use one writer for everything that is saved together: it remembers what it found out about classes.
 */
class FESaveWriter
{
public:
	/** Names: the ones of the save that the records go into. bTells: the objects that live in others hear On Before Save. */
	FESaveWriter(IESaveDirectory& InDirectory, FESaveNames& InNames, bool bInTells = true);

	/**
	 * Writes Object, its Components, and the objects that live in them and that a saved variable points to.
	 * bWhole is for save objects: everything is saved, marked or not, except what is Transient.
	 */
	void Write(UObject& Object, TConstArrayView<UActorComponent*> Components, bool bWhole, FESaveRecord& OutRecord);

	/** Writes a struct's variables over those of the same name in Values, for migrations. */
	bool WriteOver(const UScriptStruct* Struct, const void* Value, TArray<uint8>& Values);

private:
	class FValues;

	/** What a variable that points to an object says about it. */
	struct FTarget
	{
		EESaveReferenceKind Kind = EESaveReferenceKind::None;
		FName Id;
		FName Component;
		int32 Inner = INDEX_NONE;
		FString Path;
	};

	TArray<uint8> WriteObject(UObject& Object);
	FTarget FindTarget(UObject& Object);
	/** The place in the record of an object that is saved with this one, or INDEX_NONE when it is not. */
	int32 FindOrAddInner(UObject& Object);
	/** Tells the developer about the variable that is being written. */
	void Report(const FString& Problem) const;

	IESaveDirectory& Directory;
	FESaveNames& Names;
	FESaveLayouts Layouts;
	bool bTells;

	// The record being written
	UObject* Subject = nullptr;
	FESaveRecord* Record = nullptr;
	bool bTakesAll = false;
	bool bUnsupportedReference = false;
	/** The objects of FESaveRecord::Inner, in that order. */
	TArray<UObject*> InnerObjects;
	TMap<const UObject*, int32> InnerIndexes;
	/** Where it is, for messages. */
	const UObject* CurrentObject = nullptr;
	const FESaveVariable* CurrentVariable = nullptr;
};
