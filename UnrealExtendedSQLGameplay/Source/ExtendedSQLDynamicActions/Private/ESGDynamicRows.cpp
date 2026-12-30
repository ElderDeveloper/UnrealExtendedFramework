// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicRows.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static const TCHAR* Feature = TEXT("dynamic_actions");

	const FRow* Family(const FESGContext& C, const TCHAR* Name)
	{
		const auto* Module = Obj(*C.Root, Feature);
		return Module ? Obj(*Module, Name) : nullptr;
	}
	const FRow* FindRow(const FESGContext& C, const TCHAR* Name, const FString& Key)
	{
		const auto* Rows = Family(C, Name);
		return Rows ? Obj(*Rows, Key) : nullptr;
	}
	FRow& ChangeRow(FESGContext& C, const TCHAR* Name, const FString& Key) { return Ensure(Ensure(C.State(Feature), Name), Key); }
	void DropRow(FESGContext& C, const TCHAR* Name, const FString& Key)
	{
		if (FindRow(C, Name, Key)) Ensure(C.State(Feature), Name).RemoveField(Key);
	}

	FString SourceKey(const FString& Player, const FString& Kind, const FString& Source) { return Player + TEXT("|") + Kind + TEXT("|") + Source; }

	void EachSource(const FESGContext& C, const FString& Player, TFunctionRef<void(const FString&, const FRow&)> Visit)
	{
		const FString Prefix = Player + TEXT("|");
		if (const auto* Rows = Family(C, TEXT("sources")))
			for (const auto& Pair : Rows->Values)
				if (FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive) && AsRow(Pair.Value))
				{
					// A source without a kind keeps its plain name.
					const FString Label = FString(*Pair.Key).Mid(Prefix.Len());
					Visit(Label.StartsWith(TEXT("host|")) ? Label.Mid(5) : Label, *AsRow(Pair.Value));
				}
		const auto* Holder = FindRow(C, TEXT("holders"), Player);
		if (const auto* Old = Holder ? Obj(*Holder, TEXT("sources")) : nullptr)
			for (const auto& Pair : Old->Values) if (AsRow(Pair.Value)) Visit(FString(*Pair.Key), *AsRow(Pair.Value));
	}

	int64 InputRevision(const FESGContext& C, const FString& Player)
	{
		const auto* Holder = FindRow(C, TEXT("holders"), Player);
		return Holder ? Int(*Holder, TEXT("input_revision")) : 0;
	}

	static bool HasGrants(const FRow& Source)
	{
		const auto* Grants = Obj(Source, TEXT("grants"));
		return Grants && Grants->Values.Num() > 0;
	}

	void AdoptHolder(FESGContext& C, const FString& Player)
	{
		const auto* Known = FindRow(C, TEXT("holders"), Player);
		if (!Known || !(Known->HasField(TEXT("sources")) || Known->HasField(TEXT("builds")) || Known->HasField(TEXT("memory")))) return;
		const auto Old = Clone(*Known);
		if (const auto* Sources = Obj(*Old, TEXT("sources")))
			for (const auto& Pair : Sources->Values)
			{
				const auto* Row = AsRow(Pair.Value);
				if (!Row) continue;
				auto& Next = ChangeRow(C, TEXT("sources"), SourceKey(Player, TEXT("host"), FString(*Pair.Key)));
				Next.Values = Row->Values;
				if (!HasGrants(*Row)) Next.SetNumberField(TEXT("closed_at"), C.Now);
			}
		if (const auto* Memory = Obj(*Old, TEXT("memory")))
			for (const auto& Pair : Memory->Values)
				if (const auto* Row = AsRow(Pair.Value); Row && Row->Values.Num()) ChangeRow(C, TEXT("memory"), TEXT("owner|") + Player + TEXT("|") + Pair.Key).Values = Row->Values;
		// Old builds are only a cache. The next start compiles again.
		auto& Holder = ChangeRow(C, TEXT("holders"), Player);
		for (const TCHAR* Field : {TEXT("sources"), TEXT("builds"), TEXT("memory")}) Holder.RemoveField(Field);
	}

	bool SharedScope(const FString& Kind) { return Kind == TEXT("object") || Kind == TEXT("run") || Kind == TEXT("world"); }

	void AdoptScope(FESGContext& C, const FString& Key)
	{
		const auto* Known = FindRow(C, TEXT("scopes"), Key);
		if (!Known || !(Known->HasField(TEXT("memory")) || Known->HasField(TEXT("bound")))) return;
		const auto Old = Clone(*Known);
		if (const auto* Memory = Obj(*Old, TEXT("memory")))
			for (const auto& Pair : Memory->Values)
				if (const auto* Row = AsRow(Pair.Value); Row && Row->Values.Num()) ChangeRow(C, TEXT("memory"), Key + TEXT("|") + Pair.Key).Values = Row->Values;
		if (const auto* Bound = Obj(*Old, TEXT("bound")))
			for (const auto& Owner : Bound->Values)
				if (AsRow(Owner.Value))
					for (const auto& Pair : AsRow(Owner.Value)->Values)
						if (const auto* Row = AsRow(Pair.Value); Row && Row->Values.Num())
							ChangeRow(C, TEXT("memory"), Key + TEXT("|") + Owner.Key + TEXT("|") + Pair.Key).Values = Row->Values;
		auto& Scope = ChangeRow(C, TEXT("scopes"), Key);
		Scope.RemoveField(TEXT("memory"));
		Scope.RemoveField(TEXT("bound"));
	}

	// owner|alice|mine lived in the holder row, object|lathe|mine and object|lathe|alice|mine in the scope row.
	static const FRow* OldMemory(const FESGContext& C, const FString& Key)
	{
		TArray<FString> Parts;
		Key.ParseIntoArray(Parts, TEXT("|"), false);
		if (Parts.Num() < 3) return nullptr;
		if (Parts[0] == TEXT("owner"))
		{
			const auto* Holder = FindRow(C, TEXT("holders"), Parts[1]);
			const auto* Memory = Holder ? Obj(*Holder, TEXT("memory")) : nullptr;
			return Memory ? Obj(*Memory, Parts[2]) : nullptr;
		}
		const auto* Scope = FindRow(C, TEXT("scopes"), Parts[0] + TEXT("|") + Parts[1]);
		if (!Scope) return nullptr;
		if (Parts.Num() == 3)
		{
			const auto* Memory = Obj(*Scope, TEXT("memory"));
			return Memory ? Obj(*Memory, Parts[2]) : nullptr;
		}
		const auto* Bound = Obj(*Scope, TEXT("bound"));
		const auto* Owner = Bound ? Obj(*Bound, Parts[2]) : nullptr;
		return Owner ? Obj(*Owner, Parts[3]) : nullptr;
	}
	const FRow* FindMemory(const FESGContext& C, const FString& Key)
	{
		const auto* Row = FindRow(C, TEXT("memory"), Key);
		return Row ? Row : OldMemory(C, Key);
	}
	FRow& ChangeMemory(FESGContext& C, const FString& Key)
	{
		if (!FindRow(C, TEXT("memory"), Key) && OldMemory(C, Key))
		{
			FString Kind, Rest, Holder;
			Key.Split(TEXT("|"), &Kind, &Rest);
			Rest.Split(TEXT("|"), &Holder, nullptr);
			if (Kind == TEXT("owner")) AdoptHolder(C, Holder);
			else AdoptScope(C, Kind + TEXT("|") + Holder);
		}
		return ChangeRow(C, TEXT("memory"), Key);
	}

	void ForgetMemory(FESGContext& C, const FString& Prefix)
	{
		const auto* Rows = Family(C, TEXT("memory"));
		if (!Rows) return;
		TArray<FString> Keys;
		for (const auto& Pair : Rows->Values) if (FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive)) Keys.Add(FString(*Pair.Key));
		for (const FString& Key : Keys) DropRow(C, TEXT("memory"), Key);
	}

	FString DigestText(const FString& Text, TCHAR First)
	{
		uint64 A = 14695981039346656037ull, B = 0x9e3779b97f4a7c15ull;
		for (TCHAR Ch : Text)
		{
			A = (A ^ uint64(Ch)) * 1099511628211ull;
			B = (B ^ (uint64(Ch) + (B << 6) + (B >> 2))) * 0xff51afd7ed558ccdull;
		}
		return FString::Printf(TEXT("%c%016llx%016llx"), First, A, B ^ (B >> 33));
	}
	FString DigestOf(const FRow& Row) { return DigestText(Json(Row), TEXT('b')); }

	FString KeepBuild(FESGContext& C, const FNode& Build)
	{
		const FString Key = DigestOf(*Build);
		// A damaged one becomes what it was, because the same content has the same key.
		if (const auto* Known = FindRow(C, TEXT("builds"), Key); !Known || Bool(*Known, TEXT("damaged")))
		{
			auto& Row = ChangeRow(C, TEXT("builds"), Key);
			Row.RemoveField(TEXT("damaged"));
			Row.SetObjectField(TEXT("build"), Clone(*Build));
			Row.SetNumberField(TEXT("size"), Json(*Build).Len());
		}
		return Key;
	}

	TSharedPtr<FRow> FindBuild(const FESGContext& C, const FString& Key)
	{
		const auto* Row = Key.IsEmpty() ? nullptr : FindRow(C, TEXT("builds"), Key);
		const auto Build = Row && !Bool(*Row, TEXT("damaged")) ? Row->TryGetField(TEXT("build")) : FValue();
		return AsRow(Build) ? Build->AsObject() : nullptr;
	}

	void ReleaseBuild(FESGContext& C, const FString& Key)
	{
		if (Key.IsEmpty() || !FindRow(C, TEXT("builds"), Key)) return;
		// The cache is small and usually still has it. Only then look at everything that runs.
		for (const TCHAR* Name : {TEXT("cached"), TEXT("activations")})
			if (const auto* Rows = Family(C, Name))
				for (const auto& Pair : Rows->Values)
					if (const auto* Row = AsRow(Pair.Value); Row && Str(*Row, TEXT("build")).Equals(Key, ESearchCase::CaseSensitive)) return;
		DropRow(C, TEXT("builds"), Key);
	}

	bool IsOldActivation(const FRow& Row)
	{
		// The older release kept the build inside the row and ended rows for ever.
		return Obj(Row, TEXT("build")) || Obj(Row, TEXT("deferred_build")) || (!Row.HasField(TEXT("build")) && !Row.HasField(TEXT("started_at")));
	}

	// The newest result stays, also when more than the ring holds end at one moment. Its plan is about to read it.
	static void TrimClosed(FESGContext& C, const FString& Newest)
	{
		const auto* Rows = Family(C, TEXT("closed"));
		while (Rows && Rows->Values.Num() > MaxClosed)
		{
			const decltype(FJsonObject::Values)::KeyType* Oldest = nullptr;
			int64 At = MAX_int64;
			for (const auto& Pair : Rows->Values)
			{
				if (FString(*Pair.Key).Equals(Newest, ESearchCase::CaseSensitive)) continue;
				const int64 Time = Int(*AsRow(Pair.Value), TEXT("closed_at"));
				if (!Oldest || Time < At || (Time == At && FStringView(*Pair.Key).Compare(FStringView(**Oldest), ESearchCase::CaseSensitive) < 0)) { At = Time; Oldest = &Pair.Key; }
			}
			DropRow(C, TEXT("closed"), FString(**Oldest));
			Rows = Family(C, TEXT("closed"));
		}
	}

	/** The short result of an action that is over, for late questions about it. */
	static void KeepResult(FESGContext& C, const FString& Key, int64 At)
	{
		const auto* Row = FindRow(C, TEXT("activations"), Key);
		auto Result = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("issuer"), TEXT("activation"), TEXT("action"), TEXT("phase"), TEXT("cause"), TEXT("revision"), TEXT("ordinal"), TEXT("due"), TEXT("held_until"), TEXT("sequence"),
			TEXT("accepted"), TEXT("settled"), TEXT("input_slot"), TEXT("input_generation"), TEXT("input_revision"), TEXT("definition_revision"), TEXT("compiles"), TEXT("scope"), TEXT("scope_generation"),
			TEXT("memory_revision"), TEXT("queued"), TEXT("through"), TEXT("started_at")})
			if (const auto V = Row->TryGetField(Field)) Result->SetField(Field, V);
		Result->SetNumberField(TEXT("closed_at"), At);
		DropRow(C, TEXT("activations"), Key);
		ChangeRow(C, TEXT("closed"), Key).Values = MoveTemp(Result->Values);
		TrimClosed(C, Key);
	}

	void AdoptActivation(FESGContext& C, const FString& Key)
	{
		const auto* Known = FindRow(C, TEXT("activations"), Key);
		if (!Known || !IsOldActivation(*Known)) return;
		const auto Old = Clone(*Known);
		const auto* Build = Obj(*Old, TEXT("build")) ? Obj(*Old, TEXT("build")) : Obj(*Old, TEXT("deferred_build"));
		const auto* Queue = Obj(*Old, TEXT("outbox"));
		if (Str(*Old, TEXT("phase")) != TEXT("active") && (!Queue || Queue->Values.IsEmpty()))
		{
			// It ended in an earlier release. Its result stays like any other one.
			KeepResult(C, Key, Int(*Old, TEXT("due")));
			return;
		}
		if (!Build) return;
		auto Kept = Clone(*Build);
		for (const TCHAR* Field : {TEXT("input_revision"), TEXT("definition_revision"), TEXT("compiles"), TEXT("provenance"), TEXT("stacks")}) Kept->RemoveField(Field);
		const FString Digest = KeepBuild(C, Kept);
		auto& Row = ChangeRow(C, TEXT("activations"), Key);
		Row.RemoveField(TEXT("deferred_build"));
		Row.SetStringField(TEXT("build"), Digest);
		Row.SetNumberField(TEXT("started_at"), Int(*Old, TEXT("due")) - Int(*Kept, TEXT("warmup")));
		// A pending slot now carries its own contract, because a build is shared and never changes.
		const auto* Callbacks = Obj(*Kept, TEXT("callbacks"));
		if (const auto* Pending = Obj(*Old, TEXT("pending")))
		{
			auto Next = MakeShared<FRow>();
			for (const auto& Pair : Pending->Values)
			{
				const auto* Contract = Callbacks ? Obj(*Callbacks, FString(*Pair.Key)) : nullptr;
				Next->SetObjectField(Pair.Key, Contract ? Clone(*Contract) : MakeShared<FRow>());
			}
			Row.SetObjectField(TEXT("pending"), Next);
		}
		if (const auto* Bound = Obj(*Old, TEXT("bound")))
		{
			auto Next = MakeShared<FRow>();
			for (const auto& Pair : Bound->Values)
				if (const auto* Contract = Callbacks ? Obj(*Callbacks, FString(*Pair.Key)) : nullptr)
				{
					auto& Slot = Ensure(*Next, FString(*Pair.Key));
					Slot.SetStringField(TEXT("target"), Str(*Contract, TEXT("target")));
					Slot.SetNumberField(TEXT("generation"), Int(*Bound, FString(*Pair.Key)));
				}
			Row.SetObjectField(TEXT("bound"), Next);
		}
	}

	bool TryClose(FESGContext& C, const FString& Key)
	{
		const auto* Row = FindRow(C, TEXT("activations"), Key);
		if (!Row || Str(*Row, TEXT("phase")) == TEXT("active") || Int(*Row, TEXT("listen_until")) > C.Now) return false;
		for (const TCHAR* Owed : {TEXT("outbox"), TEXT("branches")})
			if (const auto* Rows = Obj(*Row, Owed); Rows && Rows->Values.Num()) return false;
		const FString Build = Str(*Row, TEXT("build"));
		KeepResult(C, Key, C.Now);
		ReleaseBuild(C, Build);
		return true;
	}
}
