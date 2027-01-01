// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveValueList.h"

#include "ESaveTypes.h"
#include "ESaveValueType.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace ESaveValueListPrivate
{
	/** The 0 behind the last variable. */
	constexpr int32 EndSize = sizeof(uint64);

	void AppendEnd(TArray<uint8>& Values)
	{
		FMemoryWriter Writer(Values, /*bIsPersistent*/ true, /*bSetOffset*/ true);
		uint64 End = 0;
		Writer << End;
	}

	FString GetName(const FESaveNames& Names, const uint64 Number)
	{
		const FESaveNames::FVariable* Variable = Names.Find(Number);
		return Variable ? FESaveLayouts::GetPlainName(Variable->Name) : FString();
	}
}

TArray<ESaveValueList::FEntry> ESaveValueList::GetEntries(const TArray<uint8>& Values, bool* bOutValid)
{
	if (bOutValid)
	{
		*bOutValid = Values.IsEmpty();
	}
	TArray<FEntry> Entries;
	FMemoryReader Reader(Values, /*bIsPersistent*/ true);
	while (Reader.Tell() + ESaveValueListPrivate::EndSize <= Reader.TotalSize())
	{
		FEntry Entry;
		int32 Size = 0;
		Entry.Start = static_cast<int32>(Reader.Tell());
		Reader << Entry.Number;
		if (Entry.Number == 0)
		{
			if (Reader.Tell() != Reader.TotalSize())
			{
				break;
			}
			if (bOutValid)
			{
				*bOutValid = true;
			}
			return Entries;
		}
		Reader << Size;
		Entry.ValueStart = static_cast<int32>(Reader.Tell());
		if (Reader.IsError() || Size < 0 || Size > Reader.TotalSize() - Reader.Tell())
		{
			break;
		}
		Entry.End = Entry.ValueStart + Size;
		Reader.Seek(Entry.End);
		Entries.Add(Entry);
	}
	return TArray<FEntry>();
}

const ESaveValueList::FEntry* ESaveValueList::FindEntry(const FESaveNames& Names, const TArray<FEntry>& Entries, const FString& Name)
{
	return Entries.FindByPredicate([&Names, &Name](const FEntry& Entry) { return ESaveValueListPrivate::GetName(Names, Entry.Number) == Name; });
}

bool ESaveValueList::Remove(const FESaveNames& Names, TArray<uint8>& Values, const FString& Name)
{
	const TArray<FEntry> Entries = GetEntries(Values);
	const FEntry* Entry = FindEntry(Names, Entries, Name);
	if (!Entry)
	{
		return false;
	}
	Values.RemoveAt(Entry->Start, Entry->End - Entry->Start);
	return true;
}

bool ESaveValueList::Rename(FESaveNames& Names, TArray<uint8>& Values, const FString& OldName, const FString& NewName)
{
	if (OldName == NewName || !FindEntry(Names, GetEntries(Values), OldName))
	{
		return false;
	}
	Remove(Names, Values, NewName);

	const TArray<FEntry> Entries = GetEntries(Values);
	const FEntry* Entry = FindEntry(Names, Entries, OldName);
	const FString Type = Names.Find(Entry->Number)->Type;
	uint64 Number = Names.Add(NewName, Type);
	FMemoryWriter Writer(Values, /*bIsPersistent*/ true);
	Writer.Seek(Entry->Start);
	Writer << Number;
	return true;
}

bool ESaveValueList::Merge(const FESaveNames& Names, TArray<uint8>& Values, const TArray<uint8>& Written)
{
	bool bValid = false;
	const TArray<FEntry> Previous = GetEntries(Values, &bValid);
	if (!bValid)
	{
		return false;
	}
	const TArray<FEntry> Entries = GetEntries(Written, &bValid);
	if (!bValid)
	{
		return false;
	}
	TSet<FString> Replaced;
	for (const FEntry& Entry : Entries)
	{
		Replaced.Add(ESaveValueListPrivate::GetName(Names, Entry.Number));
	}

	// Validate both rows before changing the original. Remove from the back to preserve offsets.
	Values.SetNum(Previous.IsEmpty() ? 0 : Previous.Last().End);
	for (int32 Index = Previous.Num() - 1; Index >= 0; --Index)
	{
		const FEntry& Entry = Previous[Index];
		if (Replaced.Contains(ESaveValueListPrivate::GetName(Names, Entry.Number)))
		{
			Values.RemoveAt(Entry.Start, Entry.End - Entry.Start);
		}
	}
	if (Entries.Num() > 0)
	{
		Values.Append(Written.GetData(), Entries.Last().End);
	}
	ESaveValueListPrivate::AppendEnd(Values);
	return true;
}

bool ESaveValueList::SetText(FESaveNames& Names, TArray<uint8>& Values, const FString& Name, const FString& Text)
{
	TArray<uint8> Value;
	FMemoryWriter ValueWriter(Value, /*bIsPersistent*/ true);
	FString Written = Text;
	ValueWriter << Written;

	TArray<uint8> Entry;
	FMemoryWriter Writer(Entry, /*bIsPersistent*/ true);
	uint64 Number = Names.Add(Name, TEXT("exported"));
	int32 Size = Value.Num();
	Writer << Number << Size;
	Entry.Append(Value);
	ESaveValueListPrivate::AppendEnd(Entry);
	return Merge(Names, Values, Entry);
}
