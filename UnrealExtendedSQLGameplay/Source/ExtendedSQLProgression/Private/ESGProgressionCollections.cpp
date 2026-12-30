// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCore.h"

namespace ESG::Progression
{
	static const FRow* EntryOf(const FTrack& T, const FString& Book, const FString& Entry)
	{
		const auto* Part = Shelf(T.C, TEXT("knowledge"), T.Under(Book), Entry);
		return Part ? Obj(*Part, Entry) : nullptr;
	}
	static FRow& EditEntry(const FTrack& T, const FString& Book, const FString& Entry) { return Ensure(EditShelf(T.C, TEXT("knowledge"), T.Under(Book), Entry), Entry); }
	static void EachEntry(const FTrack& T, const FString& Book, TFunctionRef<void(const FString&, const FRow&)> Visit)
	{
		EachShelf(T.C, TEXT("knowledge"), T.Under(Book), [&](const FRow& Part) { for (const auto& Pair : Part.Values) Visit(FString(*Pair.Key), *Pair.Value->AsObject()); });
	}
	static void Recount(const FTrack& T, const FString& Book)
	{
		int64 Entries = 0, Sightings = 0, Variants = 0;
		EachEntry(T, Book, [&](const FString&, const FRow& Info)
		{
			++Entries;
			Sightings += Int(Info, TEXT("sightings"));
			if (const auto* Kinds = Obj(Info, TEXT("variants"))) Variants += Kinds->Values.Num();
		});
		auto& Row = Edit(T.C, TEXT("collections"), T.Under(Book));
		Row.SetNumberField(TEXT("entries"), Entries);
		Row.SetNumberField(TEXT("sightings"), Sightings);
		Row.SetNumberField(TEXT("variants"), Variants);
	}
	void RenameEntries(const FTrack& T, const FString& Book, const FRow& Names)
	{
		// First all of them leave, then they come back. So names can change places.
		TArray<TPair<FString,TSharedPtr<FJsonObject>>> Moving;
		for (const FString& From : SortedKeys(Names))
			if (const auto* Info = Id(Str(Names, From)) ? EntryOf(T, Book, From) : nullptr) Moving.Emplace(Str(Names, From), Clone(*Info));
		if (Moving.IsEmpty()) return;
		for (const FString& From : SortedKeys(Names)) if (Id(Str(Names, From))) Unshelve(T.C, TEXT("knowledge"), T.Under(Book), From);
		for (const auto& Pair : Moving)
		{
			auto& Info = EditEntry(T, Book, Pair.Key);
			Info.SetNumberField(TEXT("sightings"), Int(Info, TEXT("sightings")) + Int(*Pair.Value, TEXT("sightings")));
			if (Bool(*Pair.Value, TEXT("seeded"))) Info.SetBoolField(TEXT("seeded"), true);
			if (const auto* Kinds = Obj(*Pair.Value, TEXT("variants"))) for (const auto& Kind : Kinds->Values) Ensure(Info, TEXT("variants")).SetBoolField(Kind.Key, true);
		}
		Recount(T, Book);
	}
	static void Report(const FTrack& T, const FRow& A, const TCHAR* Event, const FString& Book, const FString& Subject, int64 Amount, const FString& Set = {})
	{
		FRow E;
		E.SetStringField(TEXT("collection"), Book);
		for (const TCHAR* Field : {TEXT("occurrence"),TEXT("variant")}) if (A.HasField(Field)) E.SetStringField(Field, Str(A, Field));
		if (!Set.IsEmpty()) E.SetStringField(TEXT("set"), Set);
		Notify(T, Event, Subject, Amount, &E);
	}

	/** Thresholds and complete sets that were never awarded. Silent marks them as given from the start. */
	static bool Reward(const FTrack& T, const FString& Book, const FRow& A, bool bSilent)
	{
		auto& C = T.C;
		const auto* Def = T.Part(TEXT("collections"), Book);
		const FString Place = T.Under(Book);
		const auto* Row = Find(C, TEXT("collections"), Place);
		if (!Def || !Row) return true;
		const auto Before = Clone(*Row);
		const auto* Pending = Obj(*Before, TEXT("pending"));
		const auto* Settled = Obj(*Before, TEXT("settled"));
		auto Reach = [&](const FString& Key, const FRow& Level, int64 At, const FString& Set)
		{
			if ((Pending && Pending->HasField(Key)) || (Settled && Settled->HasField(Key))) return;
			const auto Names = Roster(T, Level);
			if (Names && Names->Values.IsEmpty()) { FollowGroup(T); return; }
			auto& Progress = Edit(C, TEXT("collections"), Place);
			if (bSilent) { Ensure(Progress, TEXT("settled")).SetStringField(Key, TEXT("start")); return; }
			auto Claim = MakeShared<FRow>();
			if (At) Claim->SetNumberField(TEXT("at"), At);
			if (auto Actions = Level.TryGetField(TEXT("actions"))) Claim->SetField(TEXT("actions"), Actions);
			if (Names) Claim->SetObjectField(TEXT("roster"), Names.ToSharedRef());
			Ensure(Progress, TEXT("pending")).SetObjectField(Key, Claim);
			Report(T, A, TEXT("milestone_reached"), Book, Set.IsEmpty() ? Book : Set, At, Set);
		};
		const int64 Value = Int(*Before, Str(*Def, TEXT("unit"), TEXT("entries")));
		for (const auto& V : Arr(*Def, TEXT("thresholds")))
			if (const auto& Level = *V->AsObject(); Int(Level, TEXT("at")) <= Value) Reach(LexToString(Int(Level, TEXT("at"))), Level, Int(Level, TEXT("at")), {});
		if (const auto* Sets = Obj(*Def, TEXT("sets")))
			for (const FString& Set : SortedKeys(*Sets))
			{
				const auto& Level = *Obj(*Sets, Set);
				bool bWhole = true;
				for (const auto& V : Arr(Level, TEXT("entries"))) bWhole &= EntryOf(T, Book, V->AsString()) != nullptr;
				if (bWhole) Reach(TEXT("set/") + Set, Level, 0, Set);
			}
		return C.Error.IsEmpty();
	}

	/** Entries that a holder knows from the start. They bring no reward, not even a late one. */
	bool SeedCollections(const FTrack& T)
	{
		const auto* Defs = Obj(T.Terms(), TEXT("collections"));
		if (!Defs) return true;
		for (const FString& Book : SortedKeys(*Defs))
		{
			const FRow None;
			// What was found before a new edition counts for its new thresholds. Its seeds do not.
			if (!Reward(T, Book, None, false)) return false;
			Rouse(T);
			int32 Added = 0;
			for (const auto& V : Arr(*Obj(*Defs, Book), TEXT("seed")))
				if (!EntryOf(T, Book, V->AsString())) { EditEntry(T, Book, V->AsString()).SetBoolField(TEXT("seeded"), true); ++Added; }
			if (Added)
			{
				auto& Row = Edit(T.C, TEXT("collections"), T.Under(Book));
				Row.SetNumberField(TEXT("entries"), Int(Row, TEXT("entries")) + Added);
				if (!Reward(T, Book, None, true)) return false;
			}
		}
		return true;
	}

	bool Discover(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Entry = Str(A, TEXT("entry")), Book = Str(A, TEXT("collection")), Variant = Str(A, TEXT("variant"));
		if (!Id(Entry) || !Id(Book) || !OptionalIds(A, {TEXT("variant"),TEXT("occurrence")})) return C.Fail(TEXT("invalid_entry"));
		const auto* Def = T.Part(TEXT("collections"), Book);
		// A tree that declares its collections means exactly those, and a closed list exactly its entries.
		// A guide that an earlier release began without a declaration goes on.
		if (!Def && Obj(T.Terms(), TEXT("collections")) && !Bool(T.Terms(), TEXT("other_collections")) && !Find(C, TEXT("collections"), T.Under(Book))) return C.Fail(TEXT("unknown_collection"));
		const auto& Members = Def ? Arr(*Def, TEXT("entries")) : FList();
		if (Members.Num() && !Members.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Entry; })) return C.Fail(TEXT("unknown_entry"));
		const bool bNamed = A.HasField(TEXT("occurrence")) || A.HasField(TEXT("cursor"));
		if (Def && !bNamed) return C.Fail(TEXT("missing_occurrence"));
		const FString Place = T.Under(Book);
		// Something that cannot be found yet is no mistake of whoever looks at it. It stays unknown, and the same event can
		// find it later.
		if (const auto* Conditions = Def ? Obj(*Def, TEXT("when")) : nullptr; Conditions && Conditions->HasField(Entry) && !EntryOf(T, Book, Entry) && !Agrees(T, Conditions->TryGetField(Entry), Entry, 1))
		{
			const auto* Stats = Find(C, TEXT("collections"), Place);
			C.Output = MakeShared<FRow>();
			C.Output->SetBoolField(TEXT("known"), false);
			C.Output->SetNumberField(TEXT("sightings"), 0);
			C.Output->SetNumberField(TEXT("current"), Stats ? Int(*Stats, Str(*Def, TEXT("unit"), TEXT("entries"))) : 0);
			C.Output->SetNumberField(TEXT("entries"), Stats ? Int(*Stats, TEXT("entries")) : 0);
			return true;
		}
		auto& Progress = Edit(C, TEXT("collections"), Place);
		if (bNamed && !Once(T, A, Place + Finds, Progress)) return false;
		if (Int(Progress, TEXT("sightings")) >= LastExact) return C.Fail(TEXT("collection_limit"));
		if (!EntryOf(T, Book, Entry))
		{
			Progress.SetNumberField(TEXT("entries"), Int(Progress, TEXT("entries")) + 1);
			Report(T, A, TEXT("discovery_added"), Book, Entry, 1);
		}
		auto& Info = EditEntry(T, Book, Entry);
		Info.SetNumberField(TEXT("sightings"), Int(Info, TEXT("sightings")) + 1);
		Progress.SetNumberField(TEXT("sightings"), Int(Progress, TEXT("sightings")) + 1);
		if (!Variant.IsEmpty())
		{
			auto& Variants = Ensure(Info, TEXT("variants"));
			if (!Variants.HasField(Variant))
			{
				if (Variants.Values.Num() >= 256) return C.Fail(TEXT("collection_limit"));
				Variants.SetBoolField(Variant, true);
				Progress.SetNumberField(TEXT("variants"), Int(Progress, TEXT("variants")) + 1);
				Report(T, A, TEXT("variant_added"), Book, Entry, 1);
			}
		}
		const int64 Sightings = Int(Info, TEXT("sightings"));
		if (!Reward(T, Book, A, false)) return false;
		Rouse(T);
		const auto& Now = *Find(C, TEXT("collections"), Place);
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("known"), true);
		C.Output->SetNumberField(TEXT("sightings"), Sightings);
		C.Output->SetNumberField(TEXT("current"), Int(Now, Def ? Str(*Def, TEXT("unit"), TEXT("entries")) : FString(TEXT("entries"))));
		C.Output->SetNumberField(TEXT("entries"), Int(Now, TEXT("entries")));
		return true;
	}

	bool Knowledge(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Book = Str(A, TEXT("collection")), Entry = Str(A, TEXT("entry")), Variant = Str(A, TEXT("variant"));
		if (!Id(Book) || !OptionalIds(A, {TEXT("entry"),TEXT("variant")}) || (!Variant.IsEmpty() && Entry.IsEmpty())) return C.Fail(TEXT("invalid_entry"));
		const auto* Stats = Find(C, TEXT("collections"), T.Under(Book));
		const auto* Info = Entry.IsEmpty() ? nullptr : EntryOf(T, Book, Entry);
		const auto* Variants = Info ? Obj(*Info, TEXT("variants")) : nullptr;
		const bool bKnown = Entry.IsEmpty() ? Stats && Int(*Stats, TEXT("entries")) > 0 : Info && (Variant.IsEmpty() || (Variants && Variants->HasField(Variant)));
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("known"), bKnown);
		C.Output->SetBoolField(TEXT("value"), bKnown);
		C.Output->SetNumberField(TEXT("sightings"), Info ? Int(*Info, TEXT("sightings")) : 0);
		if (!Stats) return true;
		const auto* Def = T.Part(TEXT("collections"), Book);
		C.Output->SetNumberField(TEXT("current"), Int(*Stats, Def ? Str(*Def, TEXT("unit"), TEXT("entries")) : FString(TEXT("entries"))));
		C.Output->SetNumberField(TEXT("entries"), Int(*Stats, TEXT("entries")));
		C.Output->SetNumberField(TEXT("variants"), Int(*Stats, TEXT("variants")));
		for (const TCHAR* Field : {TEXT("pending"),TEXT("settled")})
			if (const auto* Claims = Obj(*Stats, Field))
				for (const auto& Pair : Claims->Values)
					if (Pair.Value->Type != EJson::Object || !Bool(*Pair.Value->AsObject(), TEXT("elsewhere"))) Ensure(*C.Output, TEXT("awards")).SetBoolField(Pair.Key, FCString::Strcmp(Field, TEXT("settled")) == 0);
		return true;
	}

	bool ClaimDiscovery(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Book = Str(A, TEXT("collection")), Set = Str(A, TEXT("set")), Place = T.Under(Book);
		if (!Id(Book) || !Find(C, TEXT("collections"), Place) || A.HasField(TEXT("metric")) || !OptionalIds(A, {TEXT("set")}) || A.HasField(TEXT("set")) == A.HasField(TEXT("at"))) return C.Fail(TEXT("invalid_collection"));
		int64 Left = 0;
		return Collect(T, TEXT("collections"), Place, Set.IsEmpty() ? LexToString(Int(A, TEXT("at"))) : TEXT("set/") + Set, A, Left);
	}

	bool MergeKnowledge(const FTrack& T, const FString& Book, const FRow& Data, const FRow& Names, const FRow* Claims, bool bSilent)
	{
		auto& C = T.C;
		const auto* Def = T.Part(TEXT("collections"), Book);
		if (!Id(Book) || !OptionalFields(Data, EJson::Object, {TEXT("entries"),TEXT("pending"),TEXT("settled")}) || (!Def && Obj(T.Terms(), TEXT("collections"))))
		{
			C.Where = TEXT("data.knowledge.") + Book;
			return C.Fail(TEXT("unknown_collection"));
		}
		const auto Members = Def ? Arr(*Def, TEXT("entries")) : FList();
		auto Listed = [&](const FString& Entry) { return Members.IsEmpty() || Members.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Entry; }); };
		// Under today's names first. Two that have become one count together.
		auto Brought = MakeShared<FRow>();
		if (const auto* Entries = Obj(Data, TEXT("entries")))
			for (const FString& Entry : SortedKeys(*Entries))
			{
				const auto* Other = Obj(*Entries, Entry);
				const FString Now = Str(Names, Entry, Entry);
				// A page that a later edition has taken out of a closed list is given up.
				if (Other && Id(Now) && !Listed(Now) && !bSilent) continue;
				if (!Other || !Id(Now) || !Listed(Now) || !OptionalIntegers(*Other, {TEXT("sightings")}, 0)) { C.Where = TEXT("data.knowledge.") + Book + TEXT(".") + Entry; return C.Fail(TEXT("unknown_entry")); }
				auto& Info = Ensure(*Brought, Now);
				Info.SetNumberField(TEXT("sightings"), FMath::Min(LastExact, Int(Info, TEXT("sightings")) + Int(*Other, TEXT("sightings"))));
				if (Bool(*Other, TEXT("seeded"))) Info.SetBoolField(TEXT("seeded"), true);
				if (const auto* Variants = Obj(*Other, TEXT("variants"))) for (const auto& Pair : Variants->Values) if (Id(FString(*Pair.Key))) Ensure(Info, TEXT("variants")).SetBoolField(FString(*Pair.Key), true);
			}
		for (const FString& Entry : SortedKeys(*Brought))
		{
			// What somebody has seen in two places counts once. The better record stays.
			const auto& Other = *Obj(*Brought, Entry);
			auto& Info = EditEntry(T, Book, Entry);
			Info.SetNumberField(TEXT("sightings"), FMath::Max(Int(Info, TEXT("sightings")), Int(Other, TEXT("sightings"))));
			if (Bool(Other, TEXT("seeded"))) Info.SetBoolField(TEXT("seeded"), true);
			if (const auto* Variants = Obj(Other, TEXT("variants"))) for (const auto& Pair : Variants->Values) Ensure(Info, TEXT("variants")).SetBoolField(Pair.Key, true);
		}
		Recount(T, Book);
		UniteClaims(T, Edit(C, TEXT("collections"), T.Under(Book)), Data, Def, Claims);
		return Reward(T, Book, FRow(), bSilent);
	}

	/** The own field guide: what is known, how often it was seen and what can be collected. */
	bool ViewKnowledge(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		if (!OptionalIds(A, {TEXT("collection")})) return C.Fail(TEXT("invalid_view"));
		auto Books = MakeShared<FRow>();
		for (const FString& Key : Keys(C, TEXT("collections"), T.Under({})))
		{
			const FString Book = Key.Mid(T.Key.Len() + 1);
			if (A.HasField(TEXT("collection")) && Str(A, TEXT("collection")) != Book) continue;
			const auto& Stats = *Find(C, TEXT("collections"), Key);
			auto Row = MakeShared<FRow>(), Entries = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("sightings"),TEXT("variants")}) Row->SetNumberField(Field, Int(Stats, Field));
			EachEntry(T, Book, [&](const FString& Entry, const FRow& Info)
			{
				auto Seen = MakeShared<FRow>();
				Seen->SetNumberField(TEXT("sightings"), Int(Info, TEXT("sightings")));
				if (const auto* Kinds = Obj(Info, TEXT("variants"))) Seen->SetObjectField(TEXT("variants"), Clone(*Kinds));
				Entries->SetObjectField(Entry, Seen);
			});
			Row->SetObjectField(TEXT("entries"), Entries);
			if (const auto* Pending = Obj(Stats, TEXT("pending")))
				for (const auto& Claim : Pending->Values)
				{
					const auto* Names = Obj(*Claim.Value->AsObject(), TEXT("roster"));
					if ((!Names || Names->HasField(C.Issuer)) && !Bool(*Claim.Value->AsObject(), TEXT("elsewhere"))) Ensure(*Row, TEXT("claims")).SetNumberField(Claim.Key, 1);
				}
			Books->SetObjectField(Book, Row);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("track"), T.Name());
		C.Output->SetNumberField(TEXT("revision"), Int(T.Row(), TEXT("revision")));
		C.Output->SetObjectField(TEXT("collections"), Books);
		return true;
	}
}
