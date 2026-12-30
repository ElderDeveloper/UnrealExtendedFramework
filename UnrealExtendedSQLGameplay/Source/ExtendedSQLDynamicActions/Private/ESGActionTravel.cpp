// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionLife.h"
#include "ESGTransfer.h"
#include "ESGValidation.h"
#include "Hash/CityHash.h"

// A character goes to another world. The upgrades that its author marked with "travels" go along. What it was doing ends,
// because nobody holds its buttons and nobody pays for it while it is away.
namespace ESG::Dynamic
{
	/** One record for each character. Two visitors may not share an ID. */
	static FString LuggageOf(const FString& Holder)
	{
		return FString::Printf(TEXT("upgrades_%016llx"), CityHash64(reinterpret_cast<const char*>(*Holder), Holder.Len() * sizeof(TCHAR)));
	}

	static const FRow* RowsOf(const FRow& Root, const TCHAR* Name)
	{
		const auto* Module = Obj(Root, TEXT("dynamic_actions"));
		return Module ? Obj(*Module, Name) : nullptr;
	}

	/** {"draft|level_two":{"grants":{"echo":1},"layer":2}}. Two worlds have two clocks, so a limited one says how long it lasts. */
	static FNode Upgrades(const FRow& Root, const FString& Holder, int64 Now)
	{
		auto Out = MakeShared<FRow>();
		const FString Prefix = Holder + TEXT("|");
		if (const auto* Sources = RowsOf(Root, TEXT("sources")))
			for (const auto& Pair : Sources->Values)
			{
				const auto* Source = AsRow(Pair.Value);
				if (!Source || !FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive) || !Bool(*Source, TEXT("travels")) || !Obj(*Source, TEXT("grants"))) continue;
				const int64 Until = Int(*Source, TEXT("until"));
				if (Until && Now >= Until) continue;
				auto& Row = Ensure(*Out, FString(*Pair.Key).Mid(Prefix.Len()));
				Row.SetObjectField(TEXT("grants"), Clone(*Obj(*Source, TEXT("grants"))));
				Row.SetNumberField(TEXT("layer"), Int(*Source, TEXT("layer")));
				if (Until) Row.SetNumberField(TEXT("left_ms"), Until - Now);
			}
		return Out;
	}

	static bool PackUpgrades(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString&)
	{
		const auto Sources = Upgrades(State, Holder, T.Now);
		Records.RemoveField(LuggageOf(Holder));
		if (Sources->Values.IsEmpty()) return true;
		auto& Record = Ensure(Records, LuggageOf(Holder));
		Record.SetStringField(TEXT("owner"), T.Character);
		Record.SetStringField(TEXT("kind"), TEXT("upgrades"));
		Record.SetNumberField(TEXT("version"), 1);
		Ensure(Record, TEXT("data")).SetObjectField(TEXT("sources"), Sources);
		return true;
	}

	static bool InstallUpgrades(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, const FJsonObject& Records, TArray<TSharedPtr<FJsonValue>>& Steps, FString&)
	{
		// The upgrades stay at home while the character is away. So there is nothing to give back when it never left.
		if (T.Stage == EESGTransferStage::Cancel) return true;
		const auto Here = Upgrades(State, Holder, T.Now);
		auto Step = MakeShared<FRow>();
		Step->SetStringField(TEXT("owner"), Holder);
		if (T.Stage == EESGTransferStage::Depart || T.Stage == EESGTransferStage::Export)
		{
			const bool bClear = T.Stage == EESGTransferStage::Export && Here->Values.Num();
			bool bOpen = false;
			if (const auto* Acting = RowsOf(State, TEXT("activations"))) for (const auto& Pair : Acting->Values) bOpen |= Str(*AsRow(Pair.Value), TEXT("issuer")) == Holder && Str(*AsRow(Pair.Value), TEXT("phase")) == TEXT("active");
			const auto* Holders = RowsOf(State, TEXT("holders"));
			const auto* Input = Holders ? Obj(*Holders, Holder) : nullptr;
			bOpen |= Input && Input->HasField(TEXT("windows"));
			if (const auto* Slots = Input ? Obj(*Input, TEXT("inputs")) : nullptr) for (const auto& Pair : Slots->Values) bOpen |= AsRow(Pair.Value) && AsRow(Pair.Value)->HasField(TEXT("buffer"));
			if (!bOpen && !bClear) return true;
			Step->SetStringField(TEXT("do"), TEXT("dynamic_leave"));
			if (bClear) Step->SetBoolField(TEXT("clear"), true);
		}
		else
		{
			const auto* Record = Obj(Records, LuggageOf(Holder));
			const auto* Data = Record ? Obj(*Record, TEXT("data")) : nullptr;
			const auto* Brought = Data ? Obj(*Data, TEXT("sources")) : nullptr;
			const auto Sources = Brought ? Clone(*Brought) : MakeShared<FRow>();
			if (Json(*Sources) == Json(*Here)) return true;
			Step->SetStringField(TEXT("do"), TEXT("dynamic_arrive"));
			Step->SetObjectField(TEXT("sources"), Sources);
		}
		Steps.Add(MakeShared<FJsonValueObject>(Step));
		return true;
	}

	/** Set the complete grants of one source, whatever its revision is. */
	static bool PutSource(FESGContext& C, const FString& Label, const FRow& Source)
	{
		FString Kind, Name;
		if (!Label.Split(TEXT("|"), &Kind, &Name) || !OptionalIntegers(Source, {TEXT("left_ms")}, 1)) return C.Fail(TEXT("invalid_source"));
		const auto* Known = FindRow(C, TEXT("sources"), C.Issuer + TEXT("|") + Label);
		FRow Args;
		Args.SetStringField(TEXT("kind"), Kind);
		Args.SetStringField(TEXT("source"), Name);
		Args.SetNumberField(TEXT("revision"), Known ? Int(*Known, TEXT("revision")) : 0);
		Args.SetObjectField(TEXT("grants"), Obj(Source, TEXT("grants")) ? Clone(*Obj(Source, TEXT("grants"))) : MakeShared<FRow>());
		Args.SetNumberField(TEXT("layer"), Int(Source, TEXT("layer")));
		Args.SetBoolField(TEXT("travels"), true);
		if (Source.HasField(TEXT("left_ms"))) Args.SetNumberField(TEXT("until"), C.Now + Int(Source, TEXT("left_ms")));
		return ReplaceSource(C, Args);
	}

	/** Take the marked upgrades of a character away, except for those in Kept. */
	static bool ClearUpgrades(FESGContext& C, const FRow& Kept)
	{
		const auto Here = Upgrades(*C.Root, C.Issuer, C.Now);
		for (const FString& Label : SortedKeys(*Here)) if (!Kept.HasField(Label) && !PutSource(C, Label, FRow())) return false;
		return true;
	}

	static bool LeaveWorld(FESGContext& C, const FRow& A)
	{
		if (IsGuest(C) || C.IsProviderReentry()) return C.Fail(TEXT("host_only"));
		const FString Owner = Str(A, TEXT("owner"));
		if (!Id(Owner)) return C.Fail(TEXT("invalid_owner"));
		TGuardValue<FString> As(C.Issuer, Owner);
		DropPresses(C, TEXT("owner_lost"));
		int32 Count = 0;
		if (const auto* Rows = Family(C, TEXT("activations")))
			for (const FString& Key : SortedKeys(*Rows))
			{
				const auto* S = FindRow(C, TEXT("activations"), Key);
				if (!S || Str(*S, TEXT("issuer")) != Owner || Str(*S, TEXT("phase")) != TEXT("active")) continue;
				// A full bag must not hold the traveller back. What cannot be given back now is tried again at home.
				FString Refusal;
				if (!EndOrOwe(C, Key, TEXT("owner_lost"), Refusal)) return false;
				++Count;
			}
		if (Bool(A, TEXT("clear")) && !ClearUpgrades(C, FRow())) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Count);
		return C.Error.IsEmpty();
	}

	static bool ArriveInWorld(FESGContext& C, const FRow& A)
	{
		if (IsGuest(C) || C.IsProviderReentry()) return C.Fail(TEXT("host_only"));
		const FString Owner = Str(A, TEXT("owner"));
		const auto* Sources = Obj(A, TEXT("sources"));
		if (!Id(Owner)) return C.Fail(TEXT("invalid_owner"));
		if (!Sources || Sources->Values.Num() > 128) return C.Fail(TEXT("invalid_source"));
		TGuardValue<FString> As(C.Issuer, Owner);
		if (!ClearUpgrades(C, *Sources)) return false;
		for (const FString& Label : SortedKeys(*Sources)) if (!Obj(*Sources, Label) || !PutSource(C, Label, *Obj(*Sources, Label))) return C.Fail(TEXT("invalid_source"));
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Sources->Values.Num());
		C.Output->SetNumberField(TEXT("input_revision"), InputRevision(C, Owner));
		return true;
	}

	void RegisterActionTravel()
	{
		FESGPortable Luggage;
		Luggage.Kinds.Add(TEXT("upgrades"), 1);
		Luggage.Pack = &PackUpgrades;
		Luggage.Install = &InstallUpgrades;
		RegisterPortable(TEXT("dynamic_actions"), Luggage);
	}
}

void RegisterESGActionTravel()
{
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_leave"), &LeaveWorld, TEXT("host owner:id clear:bool? > count:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_arrive"), &ArriveInWorld, TEXT("host owner:id sources:object > count:int input_revision:int"));
}
