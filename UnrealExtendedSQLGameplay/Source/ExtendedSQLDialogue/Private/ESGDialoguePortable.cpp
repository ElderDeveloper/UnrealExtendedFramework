// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGTransfer.h"
#include "ESGWorld.h"
#include "Hash/CityHash.h"

// What a character remembers of talks goes along to another world, where the author marked it with "travels".
namespace ESG::Dialogue
{
	/** Memory keys by their holder: the character alone, or the character together with a speaker. */
	struct FTravelling
	{
		TArray<FString> Own, Shared;
	};

	static FTravelling Travelling(const FJsonObject& Root)
	{
		FTravelling Out;
		const auto* State = Obj(Root, TEXT("dialogue"));
		const auto* Catalog = State ? Obj(*State, TEXT("catalog")) : nullptr;
		if (!Catalog) return Out;
		for (const auto& Pair : Catalog->Values)
		{
			// An older version stands beside the present one only until its last talk is over.
			const auto* D = World::AsRow(Pair.Value);
			const auto* Nodes = D && !FString(*Pair.Key).Contains(TEXT("/")) ? Obj(*D, TEXT("nodes")) : nullptr;
			if (!Nodes) continue;
			for (const auto& Node : Nodes->Values)
			{
				const auto& N = *Node.Value->AsObject();
				if (Bool(N, TEXT("travels"))) (Str(N, TEXT("per")) == TEXT("relationship") ? Out.Shared : Out.Own).AddUnique(Str(N, TEXT("memory"), FString(*Pair.Key) + TEXT("/") + FString(*Node.Key)));
			}
		}
		Out.Own.Sort();
		Out.Shared.Sort();
		return Out;
	}

	/** The speakers with whom somebody shares a memory in this world. */
	static TArray<FString> Acquaintances(const FJsonObject& Root, const FString& Holder)
	{
		TArray<FString> Out;
		const FString Own = TEXT("relationship/") + Holder + TEXT("/");
		const auto* State = Obj(Root, TEXT("dialogue"));
		if (const auto* Heard = State ? Obj(*State, TEXT("heard")) : nullptr)
			for (const auto& Pair : Heard->Values) if (FString(*Pair.Key).StartsWith(Own, ESearchCase::CaseSensitive)) Out.Add(FString(*Pair.Key).Mid(Own.Len()));
		Out.Sort();
		return Out;
	}

	// One record for each character. Two visitors may not share an ID.
	static FString MemoryRecord(const FString& Holder)
	{
		return FString::Printf(TEXT("talks_%016llx"), CityHash64(reinterpret_cast<const char*>(*Holder), Holder.Len() * sizeof(TCHAR)));
	}

	static void PackKeys(const FJsonObject& Root, const FString& Row, const TArray<FString>& Keys, FJsonObject& Out)
	{
		for (const FString& Key : Keys) if (const auto Known = Knowledge(Root, Row, Key)) Out.SetObjectField(Key, Known);
	}

	static bool PackMemory(const FESGTransfer& T, const FString& Holder, const FJsonObject& Root, FJsonObject& Records, FString&)
	{
		const FString Key = MemoryRecord(Holder);
		const auto* Brought = T.Stage == EESGTransferStage::Export ? Obj(Records, Key) : nullptr;
		const auto* Before = Brought ? Obj(*Brought, TEXT("data")) : nullptr;
		// The visited world may not know every dialogue. What it does not know goes home as it came.
		const auto Data = Before ? Clone(*Before) : MakeShared<FJsonObject>();
		const auto Keys = Travelling(Root);
		FJsonObject Own;
		PackKeys(Root, Holder, Keys.Own, Own);
		for (const auto& Pair : Own.Values) Ensure(*Data, TEXT("own")).SetField(Pair.Key, Pair.Value);
		if (Keys.Shared.Num())
			for (const FString& Speaker : Acquaintances(Root, Holder))
			{
				FJsonObject Shared;
				PackKeys(Root, TEXT("relationship/") + Holder + TEXT("/") + Speaker, Keys.Shared, Shared);
				for (const auto& Pair : Shared.Values) Ensure(Ensure(*Data, TEXT("with")), Speaker).SetField(Pair.Key, Pair.Value);
			}
		Records.RemoveField(Key);
		if (Data->Values.IsEmpty()) return true;
		auto Record = MakeShared<FJsonObject>();
		Record->SetStringField(TEXT("owner"), T.Character);
		Record->SetStringField(TEXT("kind"), TEXT("talks"));
		Record->SetNumberField(TEXT("version"), 1);
		Record->SetObjectField(TEXT("data"), Data);
		Records.SetObjectField(Key, Record);
		return true;
	}

	/** What a record says about a memory, also if one of the two worlds knows it by an earlier name. */
	static const FJsonObject* Brought(const FJsonObject& Root, const FJsonObject& Memory, const FString& Key)
	{
		if (const auto* Counts = Obj(Memory, Key)) return Counts;
		const auto& State = *Obj(Root, TEXT("dialogue"));
		for (const FString& Name : World::SortedKeys(Memory)) if (MemoryKey(State, Name) == MemoryKey(State, Key)) return Obj(Memory, Name);
		return nullptr;
	}

	/** Steps that give the memory of one holder, or take it away. A step holds up to 256 keys. */
	static void InstallKeys(const FJsonObject& Root, const FString& Holder, const FString& Speaker, const TArray<FString>& Keys, const FJsonObject* Memory, FValues& Steps)
	{
		const FString Row = Speaker.IsEmpty() ? Holder : TEXT("relationship/") + Holder + TEXT("/") + Speaker;
		auto Step = MakeShared<FJsonObject>();
		int32 Held = 0;
		FValues Gone;
		auto Finish = [&]
		{
			if (Gone.Num()) Step->SetArrayField(TEXT("clear"), Gone);
			if (Held)
			{
				Step->SetStringField(TEXT("do"), TEXT("dialogue_remember"));
				Step->SetStringField(TEXT("player"), Holder);
				if (!Speaker.IsEmpty()) Step->SetStringField(TEXT("speaker"), Speaker);
				Steps.Add(MakeShared<FJsonValueObject>(Step));
			}
			Step = MakeShared<FJsonObject>();
			Gone.Reset();
			Held = 0;
		};
		for (const FString& Key : Keys)
		{
			const auto Here = Knowledge(Root, Row, Key);
			if (!Memory)
			{
				if (!Here) continue;
				Gone.Add(MakeShared<FJsonValueString>(Key));
			}
			else
			{
				const auto* Counts = Brought(Root, *Memory, Key);
				bool bMore = false;
				if (Counts) for (const auto& Pair : Counts->Values) bMore |= Int(*Counts, FString(*Pair.Key)) > (Here ? Int(*Here, FString(*Pair.Key)) : 0);
				if (!bMore) continue;
				Ensure(*Step, TEXT("memory")).SetObjectField(Key, Clone(*Counts));
			}
			if (++Held >= 256) Finish();
		}
		Finish();
	}

	static bool InstallMemory(const FESGTransfer& T, const FString& Holder, const FJsonObject& Root, const FJsonObject& Records, TArray<TSharedPtr<FJsonValue>>& Steps, FString&)
	{
		// At home the memory stays where it is. The character is away, and nobody else uses it.
		if (T.Stage == EESGTransferStage::Depart || T.Stage == EESGTransferStage::Cancel) return true;
		const bool bLeaves = T.Stage == EESGTransferStage::Export;
		const auto Keys = Travelling(Root);
		const auto* Record = Obj(Records, MemoryRecord(Holder));
		const auto* Data = Record && !bLeaves ? Obj(*Record, TEXT("data")) : nullptr;
		static const FJsonObject Empty;
		const auto* Own = Data ? Obj(*Data, TEXT("own")) : nullptr;
		InstallKeys(Root, Holder, FString(), Keys.Own, bLeaves ? nullptr : Own ? Own : &Empty, Steps);
		if (Keys.Shared.IsEmpty()) return true;
		if (bLeaves)
		{
			for (const FString& Speaker : Acquaintances(Root, Holder)) InstallKeys(Root, Holder, Speaker, Keys.Shared, nullptr, Steps);
			return true;
		}
		if (const auto* With = Data ? Obj(*Data, TEXT("with")) : nullptr)
			for (const FString& Speaker : World::SortedKeys(*With))
				if (const auto* Shared = Obj(*With, Speaker); Shared && Id(Speaker)) InstallKeys(Root, Holder, Speaker, Keys.Shared, Shared, Steps);
		return true;
	}
}

void RegisterESGDialoguePortable()
{
	FESGPortable Memory;
	Memory.Kinds.Add(TEXT("talks"), 1);
	Memory.Pack = &ESG::Dialogue::PackMemory;
	Memory.Install = &ESG::Dialogue::InstallMemory;
	ESG::RegisterPortable(TEXT("dialogue"), Memory);
}
