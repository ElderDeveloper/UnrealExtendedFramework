// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicRows.h"
#include "ESGPlan.h"
#include "ESGValidation.h"

// A published action gets another name while people have worlds with the old one. Everything that is remembered under its
// name moves along in one transaction. The core follows the name through the fields of all features, this one included.
namespace ESG::Dynamic
{
	struct FNewName
	{
		FString From, To;
	};

	/** Counters without a name of their own are called like their action. Then whoever shares them by that name follows too.
	 * True if something in V changed. Then V is a private copy. */
	static bool FollowCounters(FValue& V, const FNewName& Name)
	{
		if (!V) return false;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			bool bFound = false;
			for (auto& Item : Items) bFound |= FollowCounters(Item, Name);
			if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return bFound;
		}
		// A command inside a definition has fields of its own.
		if (V->Type != EJson::Object || V->AsObject()->HasField(TEXT("do")) || V->AsObject()->HasField(TEXT("ask"))) return false;
		const FRow& Row = *V->AsObject();
		TSharedPtr<FRow> Next;
		for (const auto& Pair : Row.Values)
		{
			FValue Child = Pair.Value;
			if (Pair.Key == TEXT("memory_key") && Str(Row, Pair.Key).Equals(Name.From, ESearchCase::CaseSensitive)) Child = MakeShared<FJsonValueString>(Name.To);
			else if (!FollowCounters(Child, Name)) continue;
			if (!Next) Next = MakeShared<FRow>(Row);
			Next->SetField(Pair.Key, Child);
		}
		if (Next) V = MakeShared<FJsonValueObject>(Next);
		return Next.IsValid();
	}

	/** Rows whose key ends with the name of the action. */
	static int64 MoveKeys(FESGContext& C, const TCHAR* Family_, const FNewName& Name, bool bKeep)
	{
		const auto* Rows = Family(C, Family_);
		if (!Rows) return 0;
		int64 Count = 0;
		TArray<FString> Builds;
		for (const FString& Key : SortedKeys(*Rows))
		{
			if (!Key.EndsWith(TEXT("|") + Name.From, ESearchCase::CaseSensitive)) continue;
			const FString Next = Key.LeftChop(Name.From.Len()) + Name.To;
			const auto Row = Clone(*FindRow(C, Family_, Key));
			DropRow(C, Family_, Key);
			// What the new name has collected already is in use. It stays.
			if (bKeep && !FindRow(C, Family_, Next)) ChangeRow(C, Family_, Next).Values = Row->Values;
			else if (Row->HasTypedField<EJson::String>(TEXT("build"))) Builds.Add(Str(*Row, TEXT("build")));
			++Count;
		}
		for (const FString& Build : Builds) ReleaseBuild(C, Build);
		return Count;
	}

	/** A build is stored under its content. One that got a new name inside is another build. */
	static void MoveBuilds(FESGContext& C, const TArray<FString>& Names)
	{
		const auto* Rows = Family(C, TEXT("builds"));
		if (!Rows) return;
		for (const FString& Key : SortedKeys(*Rows))
		{
			const auto Build = FindBuild(C, Key);
			if (!Build) continue;
			const FString Content = Json(*Build);
			// One that was damaged on the disk must not become a good one here.
			if (!Names.ContainsByPredicate([&](const FString& Name) { return Content.Contains(TEXT("\"") + Name + TEXT("\""), ESearchCase::CaseSensitive); }) || DigestOf(*Build) == Key) continue;
			const FString Next = KeepBuild(C, Build.ToSharedRef());
			for (const TCHAR* User : {TEXT("activations"), TEXT("cached")})
				if (const auto* Users = Family(C, User))
					for (const FString& Holder : SortedKeys(*Users))
						if (Str(*FindRow(C, User, Holder), TEXT("build")).Equals(Key, ESearchCase::CaseSensitive)) ChangeRow(C, User, Holder).SetStringField(TEXT("build"), Next);
			DropRow(C, TEXT("builds"), Key);
		}
	}

	// Another feature renamed something, and the core has followed it into the builds.
	bool FollowNewNames(FESGContext& C)
	{
		TArray<FString> Names;
		for (const auto& V : C.Events) if (const auto* Event = AsRow(V); Event && Str(*Event, TEXT("event")) == TEXT("content_renamed")) Names.Add(Str(*Event, TEXT("to")));
		if (Names.Num()) MoveBuilds(C, Names);
		return C.Error.IsEmpty();
	}

	static bool RenameAction(FESGContext& C, const FRow& A)
	{
		const FNewName Name{Str(A, TEXT("action")), Str(A, TEXT("to"))};
		if (C.bResolvedIntent || C.VisibleQuestions || C.IsProviderReentry()) return C.Fail(TEXT("host_only"));
		if (!Id(Name.From) || !Id(Name.To) || Name.From.Equals(Name.To, ESearchCase::CaseSensitive)) return C.Fail(TEXT("invalid_rename"));
		// This runs before the world opens. Rows of an older release name things in other places.
		auto Adopt = [&](const TCHAR* Rows, void (*Do)(FESGContext&, const FString&))
		{
			if (const auto* All = Family(C, Rows)) for (const FString& Key : SortedKeys(*All)) Do(C, Key);
		};
		Adopt(TEXT("holders"), &AdoptHolder);
		Adopt(TEXT("scopes"), &AdoptScope);
		Adopt(TEXT("activations"), &AdoptActivation);
		int64 Count = 0;
		const auto* Known = FindRow(C, TEXT("definitions"), Name.From);
		const auto* Body = Known ? Obj(*Known, TEXT("definition")) : nullptr;
		const bool bCounters = !Body || !Body->HasField(TEXT("memory_key"));
		// The new name may be defined already. Then only the old definition leaves.
		const bool bDefined = FindRow(C, TEXT("definitions"), Name.To) != nullptr;
		if (Known)
		{
			const auto Held = Clone(*Known);
			const int64 Last = Int(*Held, TEXT("revision"));
			DropRow(C, TEXT("definitions"), Name.From);
			// Whoever takes the old name later is another action, and one that had the new name before was another one, too.
			auto& Gone = ChangeRow(C, TEXT("withdrawn"), TEXT("action|") + Name.From);
			Gone.SetNumberField(TEXT("revision"), Last);
			Gone.SetNumberField(TEXT("closed_at"), C.Now);
			if (!bDefined)
			{
				const auto* Former = FindRow(C, TEXT("withdrawn"), TEXT("action|") + Name.To);
				if (Former && Int(*Former, TEXT("revision")) >= Last) Held->SetNumberField(TEXT("revision"), Int(*Former, TEXT("revision")) + 1);
				DropRow(C, TEXT("withdrawn"), TEXT("action|") + Name.To);
				ChangeRow(C, TEXT("definitions"), Name.To).Values = Held->Values;
			}
			++Count;
		}
		if (bCounters)
		{
			Count += MoveKeys(C, TEXT("memory"), Name, true);
			for (const TCHAR* Rows : {TEXT("definitions"), TEXT("library"), TEXT("activations"), TEXT("builds")})
				if (const auto* All = Family(C, Rows))
					for (const FString& Key : SortedKeys(*All))
					{
						FValue Row = Family(C, Rows)->TryGetField(Key);
						if (!FollowCounters(Row, Name)) continue;
						ChangeRow(C, Rows, Key).Values = Clone(*Row->AsObject())->Values;
						++Count;
					}
		}
		Count += MoveKeys(C, TEXT("cached"), Name, !bDefined);
		auto Others = MakeShared<FRow>();
		Others->SetStringField(TEXT("do"), TEXT("rule_rename"));
		Others->SetStringField(TEXT("kind"), TEXT("action"));
		Others->SetStringField(TEXT("from"), Name.From);
		Others->SetStringField(TEXT("to"), Name.To);
		// As a step of the plan and not of this feature. Otherwise the core would leave the rows here to this file.
		if (!ESG::Actions(C, {MakeShared<FJsonValueObject>(Others)})) return false;
		Count += Int(*C.Output, TEXT("count"));
		MoveBuilds(C, {Name.To});
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("action"), Name.To);
		C.Output->SetNumberField(TEXT("count"), Count);
		return true;
	}
}

void RegisterESGActionRename()
{
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_rename"), &ESG::Dynamic::RenameAction, TEXT("host action:id to:id > action:id count:int"));
}
