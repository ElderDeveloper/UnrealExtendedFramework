// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FESaveNames;

/** Works on saved values without the object they belong to. ESaveValueType.h describes how they are written. */
namespace ESaveValueList
{
	/** One variable of the object, and its places in the bytes. */
	struct FEntry
	{
		uint64 Number = 0;
		int32 Start = 0;
		int32 ValueStart = 0;
		/** Where the next variable starts. */
		int32 End = 0;
	};

	/** The variables in their order. Empty when the bytes are not whole. */
	TArray<FEntry> GetEntries(const TArray<uint8>& Values);

	/** Name as the game knows it, without the id of a Blueprint variable. Null when there is no such variable. */
	const FEntry* FindEntry(const FESaveNames& Names, const TArray<FEntry>& Entries, const FString& Name);

	/** Takes the place of a variable that has the new name already. Returns false when there is none with the old one. */
	bool Rename(FESaveNames& Names, TArray<uint8>& Values, const FString& OldName, const FString& NewName);

	bool Remove(const FESaveNames& Names, TArray<uint8>& Values, const FString& Name);

	/** Adds the variables of Written, or replaces the ones with the same names. */
	void Merge(const FESaveNames& Names, TArray<uint8>& Values, const TArray<uint8>& Written);

	/** Sets a variable from text as Unreal copies values to the clipboard; every type of variable can read it. */
	void SetText(FESaveNames& Names, TArray<uint8>& Values, const FString& Name, const FString& Text);

	/** The same for the elements of a fixed array. */
	void SetTexts(FESaveNames& Names, TArray<uint8>& Values, const FString& Name, TConstArrayView<FString> Texts);
}
