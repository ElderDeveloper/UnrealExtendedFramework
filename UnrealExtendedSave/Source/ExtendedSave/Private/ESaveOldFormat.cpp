// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveOldFormat.h"

#include "ESaveFile.h"
#include "ESaveGameData.h"
#include "ESaveValueList.h"
#include "Kismet/GameplayStatics.h"

namespace ESaveOldFormatPrivate
{
	/** "Slots[2]" -> ("Slots", 2); "Health" -> ("Health", INDEX_NONE). */
	void SplitKey(const FName Key, FString& OutName, int32& OutIndex)
	{
		OutName = Key.ToString();
		OutIndex = INDEX_NONE;
		int32 Open = INDEX_NONE;
		if (OutName.EndsWith(TEXT("]")) && OutName.FindLastChar(TEXT('['), Open))
		{
			LexFromString(OutIndex, *OutName.Mid(Open + 1, OutName.Len() - Open - 2));
			OutName.LeftInline(Open);
		}
	}

	/** Moves values that are text to where the reader looks for them. */
	void Convert(TMap<FName, FString>& Properties, FESaveNames& Names, TArray<uint8>& OutValues)
	{
		TMap<FString, TArray<FString>> FixedArrays;
		for (const TPair<FName, FString>& Pair : Properties)
		{
			FString Name;
			int32 Index = INDEX_NONE;
			SplitKey(Pair.Key, Name, Index);
			if (Index < 0)
			{
				ESaveValueList::SetText(Names, OutValues, Name, Pair.Value);
				continue;
			}
			TArray<FString>& Texts = FixedArrays.FindOrAdd(Name);
			Texts.SetNum(FMath::Max(Texts.Num(), Index + 1));
			Texts[Index] = Pair.Value;
		}
		for (const TPair<FString, TArray<FString>>& Pair : FixedArrays)
		{
			ESaveValueList::SetTexts(Names, OutValues, Pair.Key, Pair.Value);
		}
		Properties.Reset();
	}
}

UESaveGameData* ESaveOldFormat::Read(const TArray<uint8>& Bytes)
{
	UESaveGameData* Data = ESaveFile::Holds(Bytes, UESaveGameData::StaticClass()) ? Cast<UESaveGameData>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
	if (Data)
	{
		for (TPair<FName, FESaveRecord>& Pair : Data->Records)
		{
			ESaveOldFormatPrivate::Convert(Pair.Value.Properties, Data->Names, Pair.Value.Values);
			for (FESaveComponentRecord& Component : Pair.Value.Components)
			{
				ESaveOldFormatPrivate::Convert(Component.Properties, Data->Names, Component.Values);
			}
		}
	}
	return Data;
}
