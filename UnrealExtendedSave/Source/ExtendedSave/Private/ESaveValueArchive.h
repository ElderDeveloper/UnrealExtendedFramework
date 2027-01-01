// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

/** Knows the saved actors and objects by their id. In a game that is the save subsystem. */
class IESaveDirectory
{
public:
	virtual ~IESaveDirectory() = default;

	/** The id a load finds Object by, or None when no load could find it again. */
	virtual FName GetId(const UObject& Object) = 0;

	/** The actor or object with that id, or null when it is not there. */
	virtual UObject* Find(FName Id) = 0;

	/** Something the game's developer should know, said once for each Subject. */
	virtual void Report(const FString& Subject, const FString& Problem) = 0;
};

/**
 * What values are written to and read from.
 *
 * Most values go straight through. It is an archive like Unreal's own for save games, because a struct with a
 * Serialize of its own needs one: names go in as text, and what points to an object becomes a reference of the
 * plugin.
 */
class FESaveValueArchive : public FObjectAndNameAsStringProxyArchive
{
public:
	/** SerializeReference writes the object it is given, or puts in the one it read. */
	FESaveValueArchive(FArchive& InInnerArchive, TFunction<void(UObject*& Object)> InSerializeReference)
		: FObjectAndNameAsStringProxyArchive(InInnerArchive, /*bLoadIfFindFails*/ true)
		, SerializeReference(MoveTemp(InSerializeReference))
	{
		// Without defaults to compare with, Unreal compares with zero and leaves out what equals it.
		ArNoDelta = true;
		// UE 5.8 added editor-only developer notes inside FText histories. Games do
		// not serialize them. Explicitly forward the policy from FESaveBuild::Prepare
		// on reads, since the proxy's constructor can reset this flag.
		SetFilterEditorOnly(IsSaving() || InInnerArchive.IsFilterEditorOnly());
	}

	using FObjectAndNameAsStringProxyArchive::operator<<;

	virtual FArchive& operator<<(FName& Value) override
	{
		if (IsSaving())
		{
			return FNameAsStringProxyArchive::operator<<(Value);
		}
		FString Text;
		static_cast<FArchive&>(*this) << Text;
		if (IsError() || Text.Len() >= NAME_SIZE)
		{
			SetError();
			return *this;
		}
		Value = FName(*Text);
		return *this;
	}

	virtual FArchive& operator<<(UObject*& Object) override
	{
		SerializeReference(Object);
		return *this;
	}

	virtual FArchive& operator<<(FObjectPtr& Object) override
	{
		UObject* Raw = IsLoading() ? nullptr : Object.Get();
		SerializeReference(Raw);
		if (IsLoading())
		{
			Object = FObjectPtr(Raw);
		}
		return *this;
	}

	virtual FArchive& operator<<(FWeakObjectPtr& Object) override
	{
		UObject* Raw = IsLoading() ? nullptr : Object.Get();
		SerializeReference(Raw);
		if (IsLoading())
		{
			Object = Raw;
		}
		return *this;
	}

private:
	TFunction<void(UObject*& Object)> SerializeReference;
};

/** Bound reads to one length-prefixed field, including any nested fields it contains. */
class FESaveValueLimit
{
public:
	FESaveValueLimit(FMemoryReader& InReader, const int64 End)
		: Reader(InReader)
		, Previous(InReader.TotalSize())
	{
		Reader.SetLimitSize(FMath::Min(End, Previous));
	}

	~FESaveValueLimit()
	{
		Reader.SetLimitSize(Previous);
	}

	FESaveValueLimit(const FESaveValueLimit&) = delete;
	FESaveValueLimit& operator=(const FESaveValueLimit&) = delete;

private:
	FMemoryReader& Reader;
	int64 Previous;
};
