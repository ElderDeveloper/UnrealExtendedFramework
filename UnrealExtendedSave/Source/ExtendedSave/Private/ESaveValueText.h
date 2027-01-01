// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveFile.h"
#include "ESaveValueArchive.h"
#include "ESaveValueType.h"
#include "Serialization/MemoryReader.h"

struct FESaveBuild;
struct FESaveNames;

/**
 * Saved values as text, for tools and migrations. It goes by what the save says about itself, so it also reads
 * variables of classes that are gone.
 *
 * The text is what Unreal gives when a value is copied: (Item="Rope",Amount=2). Only references to objects have
 * a text of their own.
 */
class FESaveValueText
{
public:
	/** Names and Build are those of the save. Build is null for the one that runs now. */
	FESaveValueText(const TArray<uint8>& Values, const FESaveNames& InNames, const FESaveBuild* Build);

	/** The value that starts at that place in the bytes. bQuote puts text in quotes, as inside of a struct or list. */
	FString GetText(int32 ValueStart, const FString& Type, bool bQuote);

	/**
	 * The parts of a list, map or struct, each as text, or nothing for any other value. A long value is easier to
	 * read with a line for each.
	 */
	TArray<FString> GetParts(int32 ValueStart, const FString& Type);

	bool IsError() const { return Ar.IsError(); }

private:
	int64 BeginField(int32 ValueStart);
	FString ReadValue(const FESaveValueType& Type, bool bQuote);
	TArray<FString> ReadParts(const FESaveValueType& Type);
	FString ReadNative(const FESaveValueType& Type);
	FString ReadReference();
	/** The size in front of a value, as the place where the value ends. */
	int64 ReadEnd();

	const FESaveNames& Names;
	int32 Depth = 0;
	FESaveBoundedReader Memory;
	FESaveValueArchive Archive;
	FArchive& Ar;
};
