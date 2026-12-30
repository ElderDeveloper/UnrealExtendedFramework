// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGRenames.h"
#include "ESGPlan.h"
#include "ESGTravel.h"
#include "ESGValidation.h"
#include "ESGWorkerDispatch.h"
#include "ESGWorld.h"

// Content that gets another ID after people have saved. The feature that owns it moves its own rows. Everybody else
// may have written the old ID down too: in a plan for later, the filter of a trigger, an unpaid prize or an offer.
namespace ESG
{
	const FProvider* FindProvider(const FString& Action);
	/** The fields among these that a feature declares as a choice of its own words, such as freeze|resume. */
	TSet<FString> OwnWords(const FString& Owner, const TSet<FString>& Fields);
}
namespace ESG::Traits
{
	/** The values that this piece of content owns, by row. With To they follow it to its new name. */
	TArray<FString> RowsOf(FESGContext& C, const FString& Kind, const FString& From, const FString& To);
}
namespace ESG::Renames
{
using namespace ESG::World;

struct FNames
{
	FString Kind, From, To;
	/** Fields that name this kind of content: item, items and item_id for an item. */
	TSet<FString> Fields;
	/** Registered event types that count this kind of content. */
	TSet<FString> Counted;
	/** Facts have no field of their own. Their operations, questions and events name them. */
	bool bFact = false;
	/** A fact of the old name is declared. Then it is meant where either a fact or this kind can stand. */
	bool bAlsoFact = false;
	/** Does a field that a feature has declared with this kind name such content? */
	bool IsKind(const FString& Declared) const
	{
		return Declared == Kind || (Declared.StartsWith(TEXT("fact|"), ESearchCase::CaseSensitive) && (bFact || (!bAlsoFact && Declared.Mid(5) == Kind)));
	}
	/** "action" is a word of its own in some features. By feature, filled when it is needed. */
	mutable TMap<FString, TSet<FString>> Words;

	const TSet<FString>& WordsOf(const FString& Feature) const
	{
		if (!Words.Contains(Feature)) Words.Add(Feature, OwnWords(Feature, Fields));
		return Words[Feature];
	}
	bool Is(const FString& Text) const { return Text.Equals(From, ESearchCase::CaseSensitive); }
	bool Is(const FValue& V) const { return V && V->Type == EJson::String && Is(V->AsString()); }
	/** True if this event is about such content. "subject" beside its name is the ID then, or "key" for a fact. */
	bool IsAbout(const FString& Event) const
	{
		if (Event.IsEmpty()) return false;
		return bFact ? Event == TEXT("fact_changed") || Event == TEXT("word_changed") : Counted.Contains(Event) || FContext::EventSubject(Event) == Kind;
	}
	/** The same for the name or the list of names in a field of an event or of its filter. */
	bool IsAbout(const FRow& Row, const TCHAR* Field) const
	{
		return IsAbout(Str(Row, Field)) || Arr(Row, Field).ContainsByPredicate([&](const FValue& V) { return V && V->Type == EJson::String && IsAbout(V->AsString()); });
	}
};

/** Whose words the fields of a row are: those of an operation, of an event or of the feature that keeps the row. */
struct FTeller
{
	FString Feature;
	const FProvider* Step = nullptr;
	/** An operation or question of a fact, and an event about the content. */
	bool bFactStep = false, bEvent = false;

	/** True if a field holds the ID of the content. A filter reads nested ones by a path such as "payload.item". */
	bool Names(const FNames& N, const FString& Path) const
	{
		int32 Cut = INDEX_NONE;
		const FString Field = Path.FindLastChar(TEXT('.'), Cut) ? Path.Mid(Cut + 1) : Path;
		const auto* Known = Step ? Step->Arguments.FindByPredicate([&](const FArgument& A) { return A.Name == Field; }) : nullptr;
		if (Known && Known->Kind == EArgument::Choice) return false;
		if (const FString Kind = FContext::FieldKind(Feature, Field); !Kind.IsEmpty()) return N.IsKind(Kind);
		const bool bWord = Known ? Known->Kind == EArgument::Steps : N.WordsOf(Feature).Contains(Field);
		return (N.Fields.Contains(Field) && !bWord) || (bEvent && (Path == TEXT("subject") || (N.bFact && Path == TEXT("key")))) ||
			(bFactStep && (Field == TEXT("key") || Field == TEXT("fact") || Field == TEXT("asset")));
	}
};
/** The events that a trigger or a question waits for. */
static FTeller EventsOf(const FNames& N, const FRow& Row)
{
	const FRow* Filter = Obj(Row, TEXT("filter"));
	FTeller Out;
	Out.Feature = FContext::EventOwner(Str(Row, TEXT("event")));
	Out.bEvent = N.IsAbout(Row, TEXT("event")) || (Filter && N.IsAbout(*Filter, TEXT("type")));
	return Out;
}

/** A fact as talks and quests write it: its name, perhaps with an owner and a comparison, and nothing else. */
static bool IsShortFact(const FRow& Row)
{
	static const TSet<FString> Fields = {TEXT("key"), TEXT("fact"), TEXT("owner"), TEXT("min"), TEXT("max"), TEXT("is"), TEXT("at_least"), TEXT("at_most"), TEXT("times"), TEXT("plus")};
	if (!Row.HasField(TEXT("key")) && !Row.HasField(TEXT("fact"))) return false;
	for (const auto& Pair : Row.Values) if (!Fields.Contains(FString(*Pair.Key)) && !FString(*Pair.Key).StartsWith(TEXT("_"))) return false;
	return true;
}

/** True if V names the content. Then V is a private copy with the new name. Feature has written the row that holds V.
 * bNamed says that its field names such content, and bEvent that V is the filter of an event about it. bData says that V
 * lies in a filter or in the payload of an event, where "key" can be any word of the project. */
static bool Follow(FValue& V, const FNames& N, const FString& Feature, bool bNamed, bool bEvent = false, bool bData = false)
{
	if (!V) return false;
	if (V->Type == EJson::String)
	{
		if (!bNamed || !N.Is(V->AsString())) return false;
		V = MakeShared<FJsonValueString>(N.To);
		return true;
	}
	if (V->Type == EJson::Array)
	{
		auto Items = V->AsArray();
		bool bFound = false;
		for (auto& Item : Items) bFound |= Follow(Item, N, Feature, bNamed, false, bData);
		if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		return bFound;
	}
	if (V->Type != EJson::Object) return false;
	const FRow& Row = *V->AsObject();
	static const TSet<FString> FactVerbs = {TEXT("rule_fact"), TEXT("rule_read"), TEXT("rule_change"), TEXT("rule_check"), TEXT("rule_word"), TEXT("rule_fact_define"),
		TEXT("rule_obligation"), TEXT("rule_settle"), TEXT("rule_quote_settlement")};
	const FString Event = Str(Row, TEXT("event"));
	// A step belongs to the feature of its operation, an event and its filter to the one that reports it.
	FTeller Teller;
	Teller.Step = FindProvider(Str(Row, Row.HasField(TEXT("do")) ? TEXT("do") : TEXT("ask")));
	Teller.Feature = Teller.Step ? Teller.Step->Owner : Event.IsEmpty() ? Feature : FContext::EventOwner(Event);
	Teller.bFactStep = N.bFact && (FactVerbs.Contains(Str(Row, TEXT("do"))) || FactVerbs.Contains(Str(Row, TEXT("ask"))) || (!bData && IsShortFact(Row)));
	Teller.bEvent = Row.HasField(TEXT("type")) || !Event.IsEmpty() ? N.IsAbout(Row, TEXT("type")) || N.IsAbout(Event) : bEvent;
	// A word that is called like the content holds its ID, in its row and beside its name in a step or question.
	const bool bWord = (Str(Row, TEXT("do")) == TEXT("rule_word") || Str(Row, TEXT("ask")) == TEXT("rule_word")) &&
		N.Fields.Contains(Str(Row, TEXT("key"), Str(Row, TEXT("fact"))));
	TSharedPtr<FRow> Next;
	auto Mine = [&]() -> FRow& { if (!Next) Next = MakeShared<FRow>(Row); return *Next; };
	for (const auto& Pair : Row.Values)
	{
		FValue Child = Pair.Value;
		const bool bFilter = Pair.Key == TEXT("filter"), bOrder = Pair.Key == TEXT("order") && !Event.IsEmpty();
		// The values in "order" belong to the field of the event that "by" reads.
		const bool bHeld = bOrder ? EventsOf(N, Row).Names(N, Str(Row, TEXT("by"))) : Teller.Names(N, FString(*Pair.Key)) || (bWord && (FString(*Pair.Key) == TEXT("value") || FString(*Pair.Key) == TEXT("is")));
		if (Follow(Child, N, bFilter && !Event.IsEmpty() ? FContext::EventOwner(Event) : Teller.Feature, bHeld, Teller.bEvent && bFilter, bData || bFilter || Pair.Key == TEXT("payload")))
			Mine().SetField(Pair.Key, Child);
	}
	// A list by name, such as "items":{"ore":3}. The steps in "actions" are none, whatever an action is called.
	const bool bStep = Row.HasField(TEXT("do")) || Row.HasField(TEXT("ask")) || Row.HasField(TEXT("when"));
	if (bNamed && !bStep && Row.HasField(N.From) && !Row.HasField(N.To))
	{
		const FValue Held = Mine().TryGetField(N.From);
		Mine().RemoveField(N.From);
		Mine().SetField(N.To, Held);
	}
	if (Next) V = MakeShared<FJsonValueObject>(Next);
	return Next.IsValid();
}

/** The same for one record of a luggage, in the words of the feature that has packed it. */
static bool FollowRecord(FRow& Record, const FNames& N)
{
	const FString Kind = Str(Record, TEXT("kind")), Feature = Travel::FeatureOf(Kind);
	FValue Data = Record.TryGetField(TEXT("data"));
	bool bFound = false;
	if (!N.bFact || Kind != TEXT("facts")) bFound = Follow(Data, N, Feature.IsEmpty() ? FString(TEXT("rules")) : Feature, false);
	else if (Data && Data->Type == EJson::Object)
	{
		// All facts and words of a person, by their names.
		auto Next = Clone(*Data->AsObject());
		for (const TCHAR* Field : {TEXT("facts"), TEXT("words"), TEXT("rest")})
		{
			const FRow* Held = Obj(*Next, Field);
			if (!Held || !Held->HasField(N.From) || Held->HasField(N.To)) continue;
			const FValue Value = Held->TryGetField(N.From);
			FRow& Row = Ensure(*Next, Field);
			Row.RemoveField(N.From);
			Row.SetField(N.To, Value);
			bFound = true;
		}
		Data = MakeShared<FJsonValueObject>(Next);
	}
	if (bFound) Record.SetField(TEXT("data"), Data);
	return bFound;
}

/** The report about a new name keeps both of them. */
static bool TellsNames(const FRow& Event) { return Str(Event, TEXT("event")).EndsWith(TEXT("_renamed"), ESearchCase::CaseSensitive); }

/** Every row that names the content, except its own definition and what has happened. Uses only looks at them and Rename
 * changes them. So who asks first knows what a new name will reach. */
struct FWalk
{
	FContext& C;
	const FNames& N;
	const bool bWrite;
	/** The rows by the place that they had before. */
	TSet<FString> Found;
	TMap<FString, FString> Moved;

	const FRow* Rows(const TCHAR* Family) const
	{
		const FRow* Rules = Obj(*C.Root, TEXT("rules"));
		return Rules ? Obj(*Rules, Family) : nullptr;
	}
	FRow& Mutable(const TCHAR* Family) { return Ensure(C.State(TEXT("rules")), Family); }
	void Find(const FString& Place) { const FString* Before = Moved.Find(Place); Found.Add(Before ? *Before : Place); }
	/** A row whose own name holds the ID. */
	void Move(const TCHAR* Family, const FString& From, const FString& To)
	{
		const FString Place = FString(TEXT("rules/")) + Family + TEXT("/");
		Find(Place + From);
		Moved.Add(Place + To, Place + From);
	}

	bool All()
	{
		if (N.bFact && !Purses()) return false;
		Totals();
		Progress();
		Luggage();
		for (const FString& Row : Traits::RowsOf(C, N.Kind, N.From, bWrite ? N.To : FString()))
		{
			FString Trait;
			Row.Split(TEXT("/"), &Trait, nullptr);
			Move(TEXT("trait_instances"), Row, Trait + TEXT("/") + N.Kind + TEXT("/") + N.To);
		}
		for (const FString& Module : SortedKeys(*C.Root))
		{
			// The owner of the content knows its own rows better.
			if (Module == C.CallingFeature && Module != TEXT("rules")) continue;
			for (const FString& Family : SortedKeys(*Obj(*C.Root, Module)))
			{
				const bool bRules = Module == TEXT("rules");
				// The history is no use.
				if (bRules && (Family == TEXT("history") || Family == TEXT("renamed") || Family == TEXT("transfers"))) continue;
				Follows(Module, Family);
			}
		}
		return true;
	}
	/** The rows of one family that name the content in a field. */
	void Follows(const FString& Module, const FString& Family)
	{
		// A new world has no rows at all yet.
		const FRow* Held = Obj(*C.Root, Module);
		const FRow* Known = Held ? Obj(*Held, Family) : nullptr;
		if (!Known) return;
		// The rows of a family that is declared like a field are lists by name, such as the accounts of Simulation.
		const bool bNamed = N.IsKind(FContext::FieldKind(Module, Family));
		for (const FString& Key : SortedKeys(*Known))
		{
			FValue Row = Obj(*Obj(*C.Root, Module), Family)->TryGetField(Key);
			if (!Row || Row->Type != EJson::Object || (Family == TEXT("history") && TellsNames(*Row->AsObject())) || !Follow(Row, N, Module, bNamed)) continue;
			Find(Module + TEXT("/") + Family + TEXT("/") + Key);
			if (bWrite) Ensure(C.State(Module), Family).SetObjectField(Key, Clone(*Row->AsObject()));
		}
	}

	/** What the travellers have with them. What a visitor has taken along again is in the hands of another world, and what has
	 * come home was unpacked. Only the records of a project may still be needed then. */
	void Luggage()
	{
		const FRow* Visits = Rows(TEXT("transfers"));
		if (!Visits) return;
		for (const FString& Character : SortedKeys(*Visits))
		{
			const FString Status = Str(*Obj(*Rows(TEXT("transfers")), Character), TEXT("status"));
			if (Status == TEXT("fenced")) continue;
			for (const TCHAR* Field : {TEXT("records"), TEXT("sealed")})
			{
				const FRow* Things = Obj(*Obj(*Rows(TEXT("transfers")), Character), Field);
				if (!Things) continue;
				for (const FString& Key : SortedKeys(*Things))
				{
					const FRow& Known = *Obj(*Obj(*Obj(*Rows(TEXT("transfers")), Character), Field), Key);
					if (Status == TEXT("home") && !Travel::FeatureOf(Str(Known, TEXT("kind"))).IsEmpty()) continue;
					FRow Record = Known;
					if (!FollowRecord(Record, N)) continue;
					Find(TEXT("rules/transfers/") + Character);
					if (bWrite) Ensure(Ensure(Ensure(Mutable(TEXT("transfers")), Character), Field), Key) = MoveTemp(Record);
				}
			}
		}
	}

	/** Whoever holds the fact, and settled incomes. They answer the same request again, with the money by its new name. */
	bool Purses()
	{
		for (const TCHAR* Family : {TEXT("facts"), TEXT("words"), TEXT("fact_versions")})
		{
			const FRow* Holders = Rows(Family);
			if (!Holders) continue;
			for (const FString& Holder : SortedKeys(*Holders))
			{
				const FRow& Known = *Obj(*Rows(Family), Holder);
				const FValue Held = Known.TryGetField(N.From);
				if (!Held) continue;
				Find(FString(TEXT("rules/")) + Family + TEXT("/") + Holder);
				if (!bWrite) continue;
				if (Known.HasField(N.To)) return C.Fail(TEXT("name_taken"));
				FRow& Row = Ensure(Mutable(Family), Holder);
				Row.RemoveField(N.From);
				Row.SetField(N.To, Held);
			}
		}
		if (const FRow* Settled = Rows(TEXT("allocations")))
			for (const FString& Income : SortedKeys(*Settled))
			{
				if (!N.Is(Str(*Obj(*Rows(TEXT("allocations")), Income), TEXT("asset")))) continue;
				Find(TEXT("rules/allocations/") + Income);
				if (bWrite) Ensure(Mutable(TEXT("allocations")), Income).SetStringField(TEXT("asset"), N.To);
			}
		return true;
	}

	/** Totals of an event type that counts this kind of thing are kept by its ID. */
	void Totals()
	{
		const FRow* Types = Rows(TEXT("event_types"));
		const FRow* Sums = Rows(TEXT("totals"));
		if (!Types || !Sums) return;
		const FString Tail = TEXT("/one/") + N.From;
		auto Merge = [](FRow& Sum, const FRow& More) { for (const auto& Measure : More.Values) Sum.SetNumberField(FString(*Measure.Key), Int(Sum, FString(*Measure.Key)) + Int(More, FString(*Measure.Key))); };
		for (const FString& Key : SortedKeys(*Sums))
		{
			FString Type;
			if (!Key.Split(TEXT("/"), &Type, nullptr)) continue;
			const FRow* Known = Obj(*Types, Type);
			if (!Known || Str(*Known, TEXT("subject_kind"), FESGContext::EventSubject(Type)) != N.Kind) continue;
			if (Key.EndsWith(TEXT("/~")))
			{
				// One row for a person, with the subjects inside.
				const FRow* By = Obj(*Obj(*Rows(TEXT("totals")), Key), TEXT("by"));
				const FRow* Old = By ? Obj(*By, N.From) : nullptr;
				if (!Old) continue;
				Find(TEXT("rules/totals/") + Key);
				if (!bWrite) continue;
				const auto Copy = Clone(*Old);
				FRow& Now = Ensure(Ensure(Mutable(TEXT("totals")), Key), TEXT("by"));
				Now.RemoveField(N.From);
				Merge(Ensure(Now, N.To), *Copy);
				continue;
			}
			if (!Key.EndsWith(Tail, ESearchCase::CaseSensitive)) continue;
			const FString Next = Key.LeftChop(N.From.Len()) + N.To;
			Move(TEXT("totals"), Key, Next);
			if (!bWrite) continue;
			const auto Old = Clone(*Obj(*Rows(TEXT("totals")), Key));
			FRow& Kept = Mutable(TEXT("totals"));
			Kept.RemoveField(Key);
			Merge(Ensure(Kept, Next), *Old);
		}
	}

	/** A trigger keeps its progress under the values of "per", and the values of "distinct" or "by" in its hits. */
	void Progress()
	{
		const FRow* Triggers = Rows(TEXT("triggers"));
		const FRow* Known = Rows(TEXT("trigger_progress"));
		if (!Triggers || !Known) return;
		for (const FString& Key : SortedKeys(*Known))
		{
			TArray<FString> Parts;
			Key.ParseIntoArray(Parts, TEXT("/"), false);
			const FRow* Trigger = Obj(*Triggers, Parts[0]);
			if (!Trigger) continue;
			const FTeller Events = EventsOf(N, *Trigger);
			const auto& Per = Arr(*Trigger, TEXT("per"));
			bool bKey = false, bHits = false;
			for (int32 I = 0; Parts.Num() == 2 + Per.Num() && I < Per.Num(); ++I)
				if (N.Is(Parts[2 + I]) && Events.Names(N, Per[I]->AsString())) { Parts[2 + I] = N.To; bKey = true; }
			const FRow& Row = *Obj(*Rows(TEXT("trigger_progress")), Key);
			auto Hits = Arr(Row, TEXT("hits"));
			if (Events.Names(N, Str(*Trigger, Trigger->HasField(TEXT("order")) ? TEXT("by") : TEXT("distinct"))))
				for (auto& Hit : Hits)
					if (N.Is(Hit->AsObject()->TryGetField(TEXT("value"))))
					{
						auto Mark = MakeShared<FRow>(*Hit->AsObject());
						Mark->SetStringField(TEXT("value"), N.To);
						Hit = MakeShared<FJsonValueObject>(Mark);
						bHits = true;
					}
			if (!bKey && !bHits) continue;
			const FString Next = FString::Join(Parts, TEXT("/"));
			Move(TEXT("trigger_progress"), Key, Next);
			if (!bWrite) continue;
			auto Copy = Clone(Row);
			FRow& Kept = Mutable(TEXT("trigger_progress"));
			if (bKey) Kept.RemoveField(Key);
			if (const FRow* There = bKey ? Obj(Kept, Next) : nullptr)
			{
				// Somebody was faster and has begun under the new name. It is one progress again.
				Copy->SetNumberField(TEXT("fired"), Int(*Copy, TEXT("fired")) + Int(*There, TEXT("fired")));
				Hits.Append(Arr(*There, TEXT("hits")));
				Hits.Sort([](const FValue& L, const FValue& R) { return Int(*L->AsObject(), TEXT("seq")) < Int(*R->AsObject(), TEXT("seq")); });
				if (Hits.Num() > 64) Hits.RemoveAt(0, Hits.Num() - 64);
			}
			// The same thing under two names is one hit, and the latest counts.
			if (Trigger->HasField(TEXT("distinct")))
				for (int32 I = Hits.Num() - 1; I > 0; --I)
					for (int32 J = I - 1; J >= 0; --J)
						if (Same(*Hits[I]->AsObject()->TryGetField(TEXT("value")), *Hits[J]->AsObject()->TryGetField(TEXT("value")))) { Hits.RemoveAt(J); --I; }
			Copy->SetArrayField(TEXT("hits"), Hits);
			Kept.SetObjectField(Next, Copy);
		}
	}
};

static bool IsFact(const FContext& C, const FString& Name)
{
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	const FRow* Types = Rules ? Obj(*Rules, TEXT("fact_types")) : nullptr;
	return Types && Types->HasField(Name);
}
/** Fill in what names this kind of content, for everybody who writes such names down. */
static void Describe(const FContext& C, const FString& Kind, FNames& N)
{
	N.Kind = Kind;
	N.bFact = Kind == TEXT("fact");
	N.Fields = {Kind, Kind + TEXT("s"), Kind + TEXT("_id")};
	if (const FRow* Rules = Obj(*C.Root, TEXT("rules")); Rules && Obj(*Rules, TEXT("event_types")))
		for (const auto& Pair : Obj(*Rules, TEXT("event_types"))->Values)
			if (Str(*AsRow(Pair.Value), TEXT("subject_kind")) == Kind) N.Counted.Add(FString(*Pair.Key));
}

const FJsonObject* Earlier(const FJsonObject& Root, const FString& Kind)
{
	const FRow* Rules = Obj(Root, TEXT("rules"));
	const FRow* All = Rules ? Obj(*Rules, TEXT("renamed")) : nullptr;
	return All ? Obj(*All, Kind) : nullptr;
}
void Forget(FESGContext& C, const FString& Kind, const FString& Name)
{
	if (const FRow* Known = Earlier(*C.Root, Kind); Known && Known->HasField(Name)) Ensure(Ensure(C.State(TEXT("rules")), TEXT("renamed")), Kind).RemoveField(Name);
}
/** Somebody who is away and evidence of another place may still come with an old name. */
static void Remember(FContext& C, const FNames& N)
{
	FRow& Names = Ensure(Ensure(C.State(TEXT("rules")), TEXT("renamed")), N.Kind);
	for (const FString& Old : SortedKeys(Names))
		if (N.Is(Str(Names, Old))) Names.SetStringField(Old, N.To);
	Names.SetStringField(N.From, N.To);
	Names.RemoveField(N.To);
}
TSharedRef<FJsonObject> Today(const FESGContext& C, const FJsonObject& Row, const FString& Feature)
{
	FValue V = MakeShared<FJsonValueObject>(Clone(Row));
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	if (const FRow* All = Rules ? Obj(*Rules, TEXT("renamed")) : nullptr)
		for (const FString& Kind : SortedKeys(*All))
		{
			FNames N;
			Describe(C, Kind, N);
			for (const FString& Old : SortedKeys(*Obj(*All, Kind)))
			{
				N.From = Old;
				N.To = Str(*Obj(*All, Kind), Old);
				N.bAlsoFact = IsFact(C, Old);
				Follow(V, N, Feature, false);
			}
		}
	return Clone(*V->AsObject());
}

/** Every text of a value and every name in it. */
static void Collect(const FValue& V, TSet<FString>& Out)
{
	if (V && V->Type == EJson::String) Out.Add(V->AsString());
	else if (V && V->Type == EJson::Array) for (const auto& Item : V->AsArray()) Collect(Item, Out);
	else if (V && V->Type == EJson::Object) for (const auto& Pair : V->AsObject()->Values) { Out.Add(FString(*Pair.Key)); Collect(Pair.Value, Out); }
}
void Translate(const FESGContext& C, TArrayView<const FValue> Steps, bool bBack, FJsonObject& Records)
{
	TSet<FString> Said;
	if (Steps.Num()) for (const auto& Pair : Records.Values) Collect(Pair.Value, Said);
	for (int32 I = 0; I < Steps.Num(); ++I)
	{
		const FRow& Step = *AsRow(Steps[bBack ? Steps.Num() - 1 - I : I]);
		const FString From = Str(Step, TEXT("from")), To = Str(Step, TEXT("to")), Aside = TEXT("~");
		if (!Said.Contains(From) && !Said.Contains(To)) continue;
		Said.Append({From, To});
		FNames N;
		Describe(C, Str(Step, TEXT("kind")), N);
		N.bAlsoFact = Bool(Step, TEXT("also_fact"));
		for (const TPair<FString, FString>& Turn : {TPair<FString, FString>(To, Aside), TPair<FString, FString>(From, To), TPair<FString, FString>(Aside, From)})
		{
			N.From = Turn.Key;
			N.To = Turn.Value;
			for (const FString& Key : SortedKeys(Records)) FollowRecord(Ensure(Records, Key), N);
		}
	}
}

/** Who still uses a piece of content. The feature that asks knows its own rows, and what has happened needs nothing any more. */
static bool Uses(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	const FString Kind = Str(A, TEXT("kind")), Name = Str(A, TEXT("id"));
	if (!Id(Kind) || !Id(Name)) return C.Fail(TEXT("invalid_content"));
	FNames N;
	Describe(C, Kind, N);
	N.From = Name;
	N.To = TEXT("~");
	N.bAlsoFact = IsFact(C, N.From);
	FWalk Walk{C, N, false};
	if (!Walk.All()) return false;
	TArray<FString> Names = Walk.Found.Array();
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	TArray<FValue> Places;
	for (int32 I = 0; I < FMath::Min(32, Names.Num()); ++I) Places.Add(MakeShared<FJsonValueString>(Names[I]));
	C.Output->SetNumberField(TEXT("value"), Names.Num());
	C.Output->SetArrayField(TEXT("places"), Places);
	return true;
}

static bool Rename(FContext& C, const FRow& A)
{
	const FString Kind = Str(A, TEXT("kind"));
	FNames N;
	Describe(C, Kind, N);
	N.From = Str(A, TEXT("from"));
	N.To = Str(A, TEXT("to"));
	N.bAlsoFact = IsFact(C, N.From);
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!Id(Kind) || !Id(N.From) || !Id(N.To) || N.Is(N.To)) return C.Fail(TEXT("invalid_rename"));
	// A word is a fact with a text. Nobody owns such a kind, so its name here can only be a mistake.
	if (Kind == TEXT("word")) return C.Fail(TEXT("invalid_rename"));
	FWalk Walk{C, N, true};
	int64 Count = 0;
	// What Rules itself declares under this name moves here. The totals of an event type stand under its name too.
	static const TMap<FString, const TCHAR*> Own = {{TEXT("fact"), TEXT("fact_types")}, {TEXT("event"), TEXT("event_types")}, {TEXT("setting"), TEXT("settings")}};
	const TCHAR* const* Family = Own.Find(Kind);
	if (const FRow* Types = Family ? Walk.Rows(*Family) : nullptr)
	{
		if (Types->HasField(N.To)) return C.Fail(TEXT("name_taken"));
		if (const FRow* Type = Obj(*Types, N.From))
		{
			const auto Copy = Clone(*Type);
			Walk.Mutable(*Family).RemoveField(N.From);
			Walk.Mutable(*Family).SetObjectField(N.To, Copy);
			++Count;
		}
	}
	if (const FRow* Sums = Kind == TEXT("event") ? Walk.Rows(TEXT("totals")) : nullptr)
		for (const FString& Key : SortedKeys(*Sums))
			if (Key.StartsWith(N.From + TEXT("/"), ESearchCase::CaseSensitive))
			{
				const auto Copy = Clone(*Obj(*Walk.Rows(TEXT("totals")), Key));
				Walk.Mutable(TEXT("totals")).RemoveField(Key);
				Walk.Mutable(TEXT("totals")).SetObjectField(N.To + Key.Mid(N.From.Len()), Copy);
				++Count;
			}
	if (!Walk.All()) return false;
	Count += Walk.Found.Num();
	// The history goes along, and so does what this plan has reported already. A trigger or a count may not have read the
	// last events yet.
	Walk.Found.Reset();
	Walk.Moved.Reset();
	Walk.Follows(TEXT("rules"), TEXT("history"));
	Count += Walk.Found.Num();
	for (auto& Event : C.Events)
	{
		FValue Told = Event;
		if (!TellsNames(*Event->AsObject()) && Follow(Told, N, TEXT("rules"), false)) { Event = Told; ++Count; }
	}
	Remember(C, N);
	if (const FRow* Visits = Walk.Rows(TEXT("transfers")))
		for (const FString& Character : SortedKeys(*Visits))
		{
			const FString Status = Str(*Obj(*Walk.Rows(TEXT("transfers")), Character), TEXT("status"));
			if (Status != TEXT("departed") && Status != TEXT("active")) continue;
			auto Step = MakeShared<FRow>();
			Step->SetStringField(TEXT("kind"), Kind);
			Step->SetStringField(TEXT("from"), N.From);
			Step->SetStringField(TEXT("to"), N.To);
			if (N.bAlsoFact) Step->SetBoolField(TEXT("also_fact"), true);
			FRow& Visit = Ensure(Walk.Mutable(TEXT("transfers")), Character);
			auto Steps = Arr(Visit, TEXT("renamed"));
			Steps.Add(MakeShared<FJsonValueObject>(Step));
			// After years away only the latest ones count.
			if (Steps.Num() > 1024) Steps.RemoveAt(0);
			Visit.SetArrayField(TEXT("renamed"), Steps);
			if (Status == TEXT("departed")) Visit.SetNumberField(TEXT("names"), Int(Visit, TEXT("names")) + 1);
		}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Count);
	FRow Note;
	Note.SetStringField(TEXT("kind"), Kind);
	Note.SetStringField(TEXT("from"), N.From);
	Note.SetStringField(TEXT("to"), N.To);
	Note.SetNumberField(TEXT("count"), Count);
	C.Emit(TEXT("content_renamed"), Note);
	return C.Error.IsEmpty();
}
}

void RegisterESGRenames()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_rename"), &ESG::Renames::Rename, TEXT("host kind:id from:id to:id > count:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_uses"), &ESG::Renames::Uses, TEXT("host ask kind:id id:id > value:int places:array"));
}
