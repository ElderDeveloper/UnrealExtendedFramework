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

TArray<ESaveValueList::FEntry> ESaveValueList::GetEntries(const TArray<uint8>& Values)
{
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

void ESaveValueList::Merge(const FESaveNames& Names, TArray<uint8>& Values, const TArray<uint8>& Written)
{
	const TArray<FEntry> Entries = GetEntries(Written);
	for (const FEntry& Entry : Entries)
	{
		Remove(Names, Values, ESaveValueListPrivate::GetName(Names, Entry.Number));
	}

	// In front of the end, which values that hold nothing yet do not have.
	Values.SetNum(FMath::Max(Values.Num() - ESaveValueListPrivate::EndSize, 0));
	if (Entries.Num() > 0)
	{
		Values.Append(Written.GetData(), Entries.Last().End);
	}
	ESaveValueListPrivate::AppendEnd(Values);
}

void ESaveValueList::SetText(FESaveNames& Names, TArray<uint8>& Values, const FString& Name, const FString& Text)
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
	Merge(Names, Values, Entry);
}
