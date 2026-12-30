// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"

namespace ESGLoot
{
FCounter ReadCounter(const FJsonObject* Row)
{
	FCounter N;
	if (!Row) return N;
	// An earlier release left an empty row behind for every entry that it only looked at.
	N.bStored = Row->Values.Num() > 0;
	N.Misses = Int(*Row,TEXT("misses"));
	N.Issued = Int(*Row,TEXT("issued"));
	N.Reserved = Int(*Row,TEXT("reserved"));
	N.Pending = Int(*Row,TEXT("pending"));
	N.Open = Int(*Row,TEXT("open"));
	N.Due = Int(*Row,TEXT("due"));
	N.Maximum = Int(*Row,TEXT("maximum"),-1);
	N.Generation = Int(*Row,TEXT("generation"),1);
	N.Revision = N.Seen = Int(*Row,TEXT("revision"));
	N.Unit = Str(*Row,TEXT("limit_by"));
	N.Visible = Str(*Row,TEXT("visible"));
	N.bPlain = Bool(*Row,TEXT("plain"));
	// Every row of today has the time of its last change.
	N.bEarlier = N.bStored && (!Row->HasField(TEXT("at")) || Bool(*Row,TEXT("earlier")));
	return N;
}

static uint32 NextLedger()
{
	static uint32 Number = 0;
	return ++Number;
}
FLedger::FLedger(const FJsonObject& Root) : Serial(NextLedger()), Stored(Rows(Root,TEXT("counters")))
{
	if (const auto* Queue = Stored ? Obj(*Stored,TEXT("timeline")) : nullptr) Order = Int(*Queue,TEXT("order"));
}

FLedger::FLedger(const FLedger& Other) : Serial(NextLedger()), Stored(Other.Stored), Order(Other.Order), bOrdered(Other.bOrdered)
{
	for (const auto& Pair : Other.Known) Known.Add(Pair.Key,MakeShared<FCounter>(*Pair.Value));
}

FCounter& FLedger::At(const FString& Key, const FString& Old)
{
	if (const auto* Slot = Known.Find(Key)) return **Slot;
	const auto* Row = Stored ? Obj(*Stored,Key) : nullptr;
	auto Counter = MakeShared<FCounter>(ReadCounter(Row));
	const FCounter Before = ReadCounter(!Row && Stored && !Old.IsEmpty() ? Obj(*Stored,Old) : nullptr);
	if (Before.bEarlier)
	{
		// Entries of all tables once shared this name. Continue its misses, each table for itself.
		*Counter = Before;
		Counter->Reserved = Counter->Pending = Counter->Open = 0;
		Counter->Maximum = -1;
		Counter->bEarlier = Counter->bPlain = Counter->bStored = false;
	}
	return *Known.Add(Key,Counter);
}

void FLedger::Miss(FCounter& Counter, int64 After)
{
	if (++Counter.Misses >= After && !Counter.Due)
	{
		Counter.Due = ++Order;
		bOrdered = true;
	}
	Counter.Change();
}

void FLedger::Save(FESGContext& C) const
{
	for (const auto& Pair : Known)
	{
		const FCounter& N = *Pair.Value;
		if (!N.bChanged) continue;
		auto& Row = Edit(C,TEXT("counters"),Pair.Key);
		Row.SetNumberField(TEXT("generation"),N.Generation);
		Row.SetNumberField(TEXT("revision"),N.Revision);
		Row.SetNumberField(TEXT("misses"),N.Misses);
		Row.SetNumberField(TEXT("issued"),N.Issued);
		Row.SetNumberField(TEXT("reserved"),N.Reserved);
		auto Rare = [&](const TCHAR* Field, int64 Value, int64 None = 0) { if (Value == None) Row.RemoveField(Field); else Row.SetNumberField(Field,Value); };
		Rare(TEXT("due"),N.Due);
		Rare(TEXT("pending"),N.Pending);
		Rare(TEXT("open"),N.Open);
		Rare(TEXT("maximum"),N.Maximum,-1);
		if (!N.Unit.IsEmpty()) Row.SetStringField(TEXT("limit_by"),N.Unit);
		if (N.Visible.IsEmpty()) Row.RemoveField(TEXT("visible"));
		else Row.SetStringField(TEXT("visible"),N.Visible);
		auto Mark = [&](const TCHAR* Field, bool bSet) { if (bSet) Row.SetBoolField(Field,true); else Row.RemoveField(Field); };
		Mark(TEXT("plain"),N.bPlain);
		Mark(TEXT("earlier"),N.bEarlier);
		Row.SetNumberField(TEXT("at"),C.Now);
	}
	if (bOrdered) Edit(C,TEXT("counters"),TEXT("timeline")).SetNumberField(TEXT("order"),Order);
}

bool Condition(FESGContext& C, const FJsonObject& Row, bool& bPass, const FJsonObject* World, bool bForPlayer)
{
	bPass = true;
	if (!Row.HasField(TEXT("only_when"))) return true;
	FESGContext Query;
	Query.Issuer = C.Issuer;
	Query.SqlAnswers = C.SqlAnswers;
	Query.VisibleQuestions = bForPlayer ? C.VisibleQuestions : nullptr;
	Query.CallingFeature = TEXT("loot");
	Query.Root = Share(World ? *World : *C.Root);
	Query.Authority = C.Authority;
	Query.bResolvedIntent = bForPlayer;
	Query.Scope = C.Scope;
	Query.Now = C.Now;
	Query.Events = C.Events;
	FJsonObject Test;
	Test.SetField(TEXT("when"),Row.TryGetField(TEXT("only_when")));
	const bool bAnswered = Query.Run(TEXT("rule_evaluate"),Test);
	C.bLiveQuestion |= Query.bLiveQuestion;
	if (!bAnswered || Str(*Query.Output,TEXT("answer")) == TEXT("unknown")) return bForPlayer || C.Fail(TEXT("eligibility_unknown"));
	bPass = Str(*Query.Output,TEXT("answer")) == TEXT("true");
	return true;
}

bool Trial(const FESGContext& Context, const FJsonObject& Root, const FList& Steps, FString& Reason, TSharedPtr<FJsonObject>* After)
{
	FESGContext View;
	View.Issuer = Context.Issuer;
	View.SqlAnswers = Context.SqlAnswers;
	View.CallingFeature = TEXT("loot");
	View.Request = Context.Request;
	View.Scope = Context.Scope;
	View.Authority = Context.Authority;
	View.Slot = Context.Slot;
	View.Entropy = Context.Entropy;
	View.RowLimit = Context.RowLimit;
	// A rehearsal never shows the draw that the payment will make.
	View.bPreview = true;
	View.Root = Share(Root);
	View.Now = Context.Now;
	View.State(TEXT("loot")).SetBoolField(TEXT("checking"),true);
	if (!Actions(View,Steps)) { Reason = View.Error; return false; }
	if (After)
	{
		View.State(TEXT("loot")).RemoveField(TEXT("checking"));
		*After = View.Root;
	}
	return true;
}

FResolver::FResolver(FESGContext& Context, const FJsonObject& Input, FLedger& Tally, const FJsonObject* Catalog)
	: Ledger(&Tally), bChoice(Int(Input,TEXT("choose")) > 0), Choose(int32(Int(Input,TEXT("choose")))), C(Context), Args(Input), Tables(Catalog),
	Holder(Str(Input,TEXT("holder"),Context.Issuer)), Owner(Str(Input,TEXT("owner"),Context.Issuer)),
	bForgets(Str(Input,TEXT("keep")) == TEXT("none")), bWaits(Bool(Input,TEXT("defer")) && !bChoice)
{
	if (Input.HasField(TEXT("offer_size"))) Places = int32(Int(Input,TEXT("offer_size")));
}

void FResolver::Begin(int32 Seed)
{
	Stream.Initialize(Seed);
	Options.Reset();
	Trace.Reset();
	Budgets.Reset();
	Above.Reset();
	Selected.Reset();
	Guards.Reset();
	Path.Reset();
	Here = nullptr;
	Purse = MAX_int64;
	Later = 0;
	Draws = Visits = Actions = Fields = 0;
	bPassed = false;
}

void FResolver::Forget()
{
	for (const auto& Pair : Compiled) for (auto& E : Pair.Value->Entries) E.Allowed = -1;
}

FTable* FResolver::Open(const FString& Name, const FJsonObject* Inline, bool bQuiet)
{
	if (const auto* Known = Compiled.Find(Name)) return Known->Get();
	const auto* Row = Inline ? Inline : Tables ? Obj(*Tables,Name) : nullptr;
	auto Table = MakeShared<FTable>();
	FString Reason = TEXT("invalid_child");
	if (!Row || !Compile(*Row,Name,int32(Int(Args,TEXT("level"))),Bool(Args,TEXT("exact_tier")),*Table,Reason))
	{
		if (!bQuiet) C.Fail(Reason);
		return nullptr;
	}
	// An offer of three draws three unless its table says otherwise.
	if (Inline && bChoice && !Table->bPicks) Table->Picks = Table->MaxPicks = int32(Int(Args,TEXT("offer_size"),Choose));
	return Compiled.Add(Name,Table).Get();
}

void FResolver::Skip(const FString& Entry, const TCHAR* Why)
{
	if (!bTrace || Trace.Num() >= MaxTrace) return;
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("entry"),Entry);
	Row->SetStringField(TEXT("reason"),Why);
	Row->SetStringField(TEXT("path"),Path.Left(96));
	Trace.Add(MakeShared<FJsonValueObject>(Row));
}

double FResolver::Draw(const FString& Entry, const TCHAR* Kind, double High, double Low)
{
	if (++Draws > MaxDraws) { C.Fail(TEXT("loot_budget")); return 0; }
	const double U = Stream.GetFraction();
	if (bTrace && Trace.Num() < MaxTrace)
	{
		auto Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("ordinal"),Draws);
		Row->SetStringField(TEXT("entry"),Entry);
		Row->SetStringField(TEXT("kind"),Kind);
		Row->SetStringField(TEXT("path"),Path.Left(96));
		Row->SetNumberField(TEXT("draw"),U);
		Row->SetNumberField(TEXT("low"),Low);
		Row->SetNumberField(TEXT("high"),High);
		Trace.Add(MakeShared<FJsonValueObject>(Row));
	}
	return U;
}

int32 FResolver::Range(int32 Low, int32 High, const FString& Entry)
{
	return Low == High ? Low : Low + int32(Draw(Entry,TEXT("range"),High,Low) * (High - Low + 1));
}

// A table names a scope, the caller says who that is in this roll. So one catalog serves every party.
FString FResolver::ScopeOf(const FString& Name) const
{
	if (Name.IsEmpty()) return Holder;
	if (const auto* Map = Obj(Args,TEXT("scopes"))) if (Map->HasField(Name)) return Str(*Map,Name);
	return Name == TEXT("holder") ? Holder : Name == TEXT("owner") ? Owner : Name;
}

// A member of a group that names no limit of its own shares the one that a published table gives the group.
void FResolver::Inherit(FEntry& E)
{
	const auto* Catalog = bShared ? nullptr : Rows(*C.Root,TEXT("catalog"));
	bShared = true;
	if (Catalog)
		for (const auto& Pair : Catalog->Values)
		{
			const auto* Table = World::AsRow(Pair.Value);
			FJsonObject Fresh;
			FString Scope, Group, Most, Unit;
			if (Table)
				for (const auto& Limit : LimitsOf(*Table,Fresh).Values)
					if (FString(*Limit.Key).Split(TEXT("/"),&Scope,&Group) && Limit.Value->AsString().Split(TEXT(" "),&Most,&Unit))
						Shared.Add(ScopeOf(Scope) + TEXT("/") + Group,{FCString::Atoi64(*Most),Unit == TEXT("units")});
		}
	const auto* Limit = Shared.Find(KeyOf(E));
	if (!Limit) return;
	E.Most = Limit->Key;
	if (!E.bUnitNamed) E.bUnits = Limit->Value;
}

void FResolver::Bind(FEntry& E)
{
	if (E.Ledger == Ledger->Serial) return;
	if (!E.Ledger && E.bGroup && E.MostTimes < 0) Inherit(E);
	const FString Scope = ScopeOf(E.Scope) + TEXT("/"), Pity = ScopeOf(E.PityScope) + TEXT("/");
	E.Counter = &Ledger->At(Scope + E.Group,E.OldGroup.IsEmpty() ? FString() : Scope + E.OldGroup);
	E.Pity = &Ledger->At(Pity + E.Group,E.OldGroup.IsEmpty() ? FString() : Pity + E.OldGroup);
	E.Ledger = Ledger->Serial;
	for (FCounter* N : {E.Counter,E.Pity})
	{
		if (!E.Visible.IsEmpty()) N->Visible = E.Visible;
		if (E.MostTimes >= 0 || E.bHelp || E.bNamed) N->bPlain = false;
	}
}

bool FResolver::Fences(FEntry& E)
{
	if (!bFenced) return true;
	const auto& R = *E.Row;
	auto Stale = [&](const TCHAR* Generation, const TCHAR* Revision, const FCounter& N)
	{
		return (R.HasField(Generation) && Int(R,Generation) != N.Generation) || (R.HasField(Revision) && Int(R,Revision) != N.Seen);
	};
	return !(Stale(TEXT("generation"),TEXT("expected_revision"),CounterOf(E)) || Stale(TEXT("pity_generation"),TEXT("pity_revision"),PityOf(E))) ||
		C.Fail(TEXT("stale_counter"));
}

int64 FResolver::Room(FEntry& E)
{
	const FCounter& N = CounterOf(E);
	const int64 Most = E.Most >= 0 ? E.Most : E.bGroup && N.Maximum >= 0 ? N.Maximum : Exact;
	return Most - N.Issued - N.Reserved;
}

// What a budget leaves for one more award. An offer pays for its costliest allowed choice, not for all that it shows.
int64 FResolver::Left(const FBudget& Budget) const
{
	if (!bChoice) return Budget.Cap - Budget.Spent - Budget.Kept;
	TArray<int64> Most = Budget.Offered;
	Most.Sort([](int64 L, int64 R){ return L > R; });
	int64 Sum = 0;
	for (int32 I=0; I<Most.Num() && I<Choose-1; ++I) Sum += Most[I];
	return Budget.Cap - Sum;
}

// Told by the links of the published tables, so that an ordinary child need not be read before it is opened.
bool FResolver::MayLack(const FString& Name, int32 Depth)
{
	if (const bool* Known = Lacking.Find(Name)) return *Known;
	const auto* Row = Tables && Depth < MaxTableDepth ? Obj(*Tables,Name) : nullptr;
	const auto* Links = Row ? Obj(*Row,TEXT("links")) : nullptr;
	const auto* Limits = Links ? Obj(*Links,TEXT("limits")) : nullptr;
	bool bLacks = Row && (!Links || (Limits && Limits->Values.Num()) || Bool(*Links,TEXT("groups")) || Bool(*Links,TEXT("gaps")));
	if (Links && !bLacks) for (const auto& Child : Arr(*Links,TEXT("tables"))) if (MayLack(Child->AsString(),Depth+1)) { bLacks = true; break; }
	return Lacking.Add(Name,bLacks);
}

// Nothing in the child can be won: every limit is reached, nothing fits into what is left of a budget, or nothing of it
// comes at this level.
bool FResolver::Dry(const FEntry& Parent, double Scale, int32 Depth)
{
	if (Depth >= MaxTableDepth) return false;
	if (!bChoice && !Bool(Args,TEXT("exact_tier")) && !MayLack(Parent.Child,Depth) && !Budgets.ContainsByPredicate([](const FBudget& B){ return B.Cap < MAX_int64; })) return false;
	// A mistake in it is told when it is opened.
	FTable* Table = Open(Parent.Child,nullptr,true);
	if (!Table) return false;
	Scale *= Table->Multiplier;
	for (auto& E : Table->Entries)
	{
		if (FMath::Max(E.Chance,E.Weight) <= 0 || E.bEmpty || E.Allowed == 0 || !Bool(*E.Row,TEXT("eligible"),true)) continue;
		// A table with something that must come is opened in any case, and refuses the roll when it cannot come.
		if (E.bMandatory || !Unavailable(E,Scale,Depth+1)) return false;
	}
	return Table->Fallback.IsEmpty() || !bChoice;
}

const TCHAR* FResolver::Unavailable(FEntry& E, double Scale, int32 Depth)
{
	const FCounter& N = CounterOf(E);
	if (bChoice && Selected.Contains(KeyOf(E))) return TEXT("chosen");
	const int64 Free = Room(E);
	if (Free <= 0) return TEXT("limit");
	if (N.Reserved > 0 && !N.Unit.IsEmpty() && E.Most >= 0 && (N.Unit == TEXT("units")) != E.bUnits) return TEXT("unit_change");
	if (E.HelpAfter < MAX_int64 && PityOf(E).Pending) return TEXT("held");
	if (!E.Child.IsEmpty()) return Dry(E,Scale,Depth) ? TEXT("exhausted") : nullptr;
	// Its price is only known with its grade.
	if (E.bGradePrices) return nullptr;
	const double Units = FMath::FloorToDouble(Scale * E.Low);
	const double Least = E.bDivisible ? 1. : FMath::Max(1.,Units);
	if (E.bUnits && Least > Free) return TEXT("limit");
	for (const auto& Budget : Budgets) if (double(E.Value) * Least > double(Left(Budget))) return TEXT("budget");
	return nullptr;
}

// Both the smallest trial and the final award must use the same stack key.
// Only cloned steps reach here. An authored variant belongs to the reward.
static bool GrantVariant(FESGContext& C, const FJsonObject& Args, FJsonObject& Step)
{
	const auto Variant = Args.TryGetField(TEXT("grant_variant"));
	if (!Variant) return true;
	if (Step.HasField(TEXT("variant"))) return C.Fail(TEXT("grant_variant_conflict"));
	Step.SetField(TEXT("variant"),Variant);
	return true;
}

// The smallest form of a reward shows whether it can fit at all, before it takes a place in the offer.
bool FResolver::Rehearse(FEntry& E, double Scale, bool& bPass)
{
	bool bDrawn = E.Row->HasField(TEXT("affixes"));
	const int64 Units = FMath::Max<int64>(1,FMath::FloorToInt64(E.Low * Scale));
	TFunction<void(TSharedPtr<FJsonValue>&)> Plain = [&](TSharedPtr<FJsonValue>& V)
	{
		if (V->Type == EJson::Array)
		{
			FList List = V->AsArray();
			for (auto& Child : List) Plain(Child);
			V = MakeShared<FJsonValueArray>(MoveTemp(List));
		}
		if (V->Type != EJson::Object || V->AsObject()->HasField(TEXT("ask"))) return;
		auto& Node = *V->AsObject();
		const bool bAction = Node.HasField(TEXT("do"));
		int32 Low, High;
		if (!bAction && Node.HasField(TEXT("table"))) bDrawn = true;
		else if (!bAction && Node.HasField(TEXT("roll")) && TypedRange(Node,Low,High)) V = MakeShared<FJsonValueNumber>(Low);
		else for (auto& Pair : Node.Values) if (Pair.Key != TEXT("when")) Plain(Pair.Value);
	};
	FList Steps;
	for (const auto& V : Arr(*E.Row,TEXT("actions")))
	{
		TSharedPtr<FJsonValue> Step = MakeShared<FJsonValueObject>(Clone(*V->AsObject()));
		if (E.bItem) Step->AsObject()->RemoveField(TEXT("count"));
		Plain(Step);
		if (!EachStep(*Step->AsObject(),[&](FJsonObject& Single)
		{
			const FString Field = QuantityField(Single);
			Single.RemoveField(TEXT("use_count"));
			if (!Field.IsEmpty()) Single.SetNumberField(Field,(E.bItem ? 1. : Num(Single,Field,1)) * Units);
			if (Str(Single,TEXT("do")) != TEXT("item_give")) return true;
			if (!GrantVariant(C,Args,Single)) return false;
			if (E.GradeLow >= 0) Single.SetNumberField(TEXT("quality"),E.GradeLow);
			return true;
		})) return false;
		Steps.Add(Step);
	}
	FString Reason;
	if (bDrawn || Trial(C,World ? *World : *C.Root,Steps,Reason)) return true;
	if (!HasText(Args,TEXT("exclude_on"),Reason)) return C.Fail(TEXT("build_unknown"));
	bPass = false;
	return true;
}

/** Everything about an entry that no draw can change. */
bool FResolver::Eligible(FEntry& E, double Scale)
{
	auto Exclude = [&](const TCHAR* Why)
	{
		E.Allowed = 0;
		E.Why = Why;
		return E.bMandatory && C.Fail(TEXT("impossible_guarantee"));
	};
	if (E.Allowed == 0) return Exclude(E.Why);
	if (E.Allowed > 0) return true;
	if (FMath::Max(E.Chance,E.Weight) <= 0) return Exclude(TEXT("disabled"));
	// A static exclusion must not query a live provider or rehearse a grant.
	if (!Bool(*E.Row,TEXT("eligible"),true)) return Exclude(TEXT("ineligible"));
	if (E.bNoGrade) return C.Fail(TEXT("invalid_quality"));
	const bool bExternal = Id(Str(Args,TEXT("provider")));
	for (const auto& V : Arr(*E.Row,TEXT("actions")))
	{
		const bool bKnown = EachStep(*V->AsObject(),[&](FJsonObject& Step)
		{
			// An outbox grant is a serialized instruction for the named service.
			// It never enters the local action registry or payment loop.
			if ((Str(Step,TEXT("do")) == TEXT("loot_external")) != bExternal) return C.Fail(TEXT("mixed_delivery"));
			return bExternal || KnownAction(C,Step);
		});
		if (!bKnown) return false;
	}
	bool bPass;
	if (!Condition(C,*E.Row,bPass,World,bForPlayer)) return false;
	if (!bPass) return Exclude(TEXT("ineligible"));
	if (bChoice && Bool(Args,TEXT("preflight")) && !E.bEmpty && E.Child.IsEmpty())
	{
		if (!Rehearse(E,Scale,bPass)) return false;
		if (!bPass) return Exclude(TEXT("build"));
	}
	E.Allowed = 1;
	return true;
}

// What an affix may draw from now, in the binary order of the IDs.
bool FResolver::Names(const FString& Pool, TArray<FEntry*>& Out)
{
	FTable* Table = Open(Pool);
	if (!Table) return false;
	for (auto& E : Table->Entries)
	{
		if (++Visits > 2048) return C.Fail(TEXT("loot_budget"));
		if (E.Weight < 0 || !E.bEmpty) return C.Fail(TEXT("invalid_affix"));
		if (!Bool(*E.Row,TEXT("eligible"),true) || E.Weight <= 0) continue;
		if (E.Allowed < 0)
		{
			bool bPass;
			if (!Condition(C,*E.Row,bPass,World,bForPlayer)) return false;
			E.Allowed = bPass;
		}
		if (E.Allowed) Out.Add(&E);
	}
	Out.Sort([](const FEntry& A, const FEntry& B){ return A.Id.Compare(B.Id,ESearchCase::CaseSensitive) < 0; });
	return true;
}

/** The least that the affixes of a reward will cost. */
int64 FResolver::LeastAffixes(const FEntry& E)
{
	TArray<TPair<FString,int64>> Pools;
	AffixDraws(*E.Row,Pools);
	int64 Sum = 0;
	for (const auto& Pool : Pools)
	{
		TArray<FEntry*> Able;
		if (!Names(Pool.Key,Able)) return 0;
		TArray<int64> Values;
		for (const FEntry* Affix : Able) Values.Add(Affix->Value);
		Sum += LeastSum(Values,Pool.Value);
	}
	return Sum;
}

bool FResolver::Affixes(const FJsonObject& Spec, FList& Out, int64& Extra, FList& Checks)
{
	const FString Pool = Str(Spec,TEXT("table"));
	TArray<FEntry*> Candidates;
	if (!Names(Pool,Candidates)) return false;
	const int32 Count = int32(Int(Spec,TEXT("count"),1));
	if (Candidates.Num() < Count) return C.Fail(TEXT("short_affix_pool"));
	auto Rest = [&](const FEntry* Chosen, int32 More)
	{
		TArray<int64> Values;
		for (const FEntry* E : Candidates) if (E != Chosen) Values.Add(E->Value);
		return LeastSum(Values,More);
	};
	const bool bTight = Purse < MAX_int64;
	if (bTight) Later -= Rest(nullptr,Count);
	for (int32 I=0; I<Count; ++I)
	{
		TArray<FEntry*> Able = Candidates;
		// A required reward passes by the names that would leave too little for the rest of it.
		if (bTight) Able.RemoveAll([&](const FEntry* E){ return Extra + E->Value + Rest(E,Count-I-1) + Later > Purse; });
		if (Able.IsEmpty()) Able = Candidates;
		double Total = 0;
		for (const auto* E : Able) Total += E->Weight;
		if (!FMath::IsFinite(Total) || Total <= 0) return C.Fail(TEXT("invalid_weight"));
		const double Pick = Draw(Pool,TEXT("affix"),Total)*Total;
		double Sum = 0;
		const int32 J = Able.IndexOfByPredicate([&](const FEntry* E){ Sum += E->Weight; return Pick < Sum; });
		if (J == INDEX_NONE) return C.Fail(TEXT("invalid_weight"));
		FEntry* Chosen = Able[J];
		if (Chosen->Row->HasField(TEXT("only_when"))) Checks.Add(Chosen->Row->TryGetField(TEXT("only_when")));
		Out.Add(Text(Chosen->Id));
		Extra += Chosen->Value;
		Candidates.RemoveSingle(Chosen);
	}
	return true;
}

bool FResolver::Expand(TSharedPtr<FJsonValue>& V, const FString& Entry, int64& Extra, FList& Checks, int32 Depth)
{
	if (++Fields > 8192 || Depth > 12) return C.Fail(TEXT("loot_budget"));
	if (V->Type == EJson::Array)
	{
		FList List = V->AsArray();
		for (auto& Child : List) if (!Expand(Child,Entry,Extra,Checks,Depth+1)) return false;
		V = MakeShared<FJsonValueArray>(MoveTemp(List));
	}
	else if (V->Type == EJson::Object)
	{
		auto& Node = *V->AsObject();
		if (Node.HasField(TEXT("ask"))) return true;
		const bool bAction = Node.HasField(TEXT("do"));
		if (Node.HasField(TEXT("roll")) && !bAction)
		{
			int32 Low, High;
			if (!TypedRange(Node,Low,High)) return C.Fail(TEXT("invalid_range"));
			V = MakeShared<FJsonValueNumber>(Range(Low,High,Entry));
		}
		else if (Node.HasField(TEXT("table")) && !bAction)
		{
			FList List;
			if (!AffixSpec(Node)) return C.Fail(TEXT("invalid_affix"));
			if (!Affixes(Node,List,Extra,Checks)) return false;
			V = MakeShared<FJsonValueArray>(MoveTemp(List));
		}
		else for (const auto& Key : World::SortedKeys(Node))
			if (Key != TEXT("when") && !Expand(Node.Values.FindChecked(*Key),Entry,Extra,Checks,Depth+1)) return false;
	}
	return true;
}

// The quantity of a required reward is at least one, however small its multiplier is.
static int64 LeastUnits(const FEntry& E, double Scale) { return FMath::Max<int64>(1,FMath::FloorToInt64(E.Low*Scale)); }

/** The least that the certain part of an entry will cost. */
int64 FResolver::Need(FEntry& E, double Scale, int32 Depth)
{
	if (E.Child.IsEmpty())
	{
		return E.bMandatory ? E.Cheapest * LeastUnits(E,Scale) + LeastAffixes(E) : 0;
	}
	FTable* Table = Depth < MaxTableDepth ? Open(E.Child) : nullptr;
	if (!Table || Table->Gate < 1) return 0;
	int64 Sum = 0;
	for (auto& Inner : Table->Entries)
		if (Inner.Chance >= 1 && (Inner.bMandatory || !Inner.Child.IsEmpty()) && Eligible(Inner,Scale*Table->Multiplier))
			Sum += Need(Inner,Scale*Table->Multiplier,Depth+1);
	return Sum * E.Low;
}

FResolver::EAward FResolver::OpenChild(FEntry& E, int32 Units, double Scale, int32 Depth)
{
	FTable* Table = Open(E.Child);
	if (!Table) return EAward::Refused;
	if (Units > 64) { C.Fail(TEXT("invalid_child")); return EAward::Refused; }
	const bool bGuard = E.Row->HasField(TEXT("only_when"));
	if (bGuard) Guards.Add(E.Row->TryGetField(TEXT("only_when")));
	FCounter& Pity = PityOf(E);
	const bool bHeld = bChoice && E.bHelp;
	if (bHeld) Above.Add({PityKeyOf(E),Pity.Misses >= E.HelpAfter});
	const int32 Before = Options.Num();
	const int64 Least = E.Low > 0 && Budgets.ContainsByPredicate([](const FBudget& B){ return B.Cap < MAX_int64; }) ? Need(E,Scale,Depth) / E.Low : 0;
	if (!C.Error.IsEmpty()) return EAward::Refused;
	for (int32 I=0; I<Units; ++I)
	{
		if (Least && !bChoice && Budgets.ContainsByPredicate([&](const FBudget& B){ return Left(B) < Least; }))
		{
			// More than the promised openings, or an opening that chance has added, may stay closed.
			if (E.Chance >= 1 && I < E.Low) { C.Fail(TEXT("impossible_guarantee")); return EAward::Refused; }
			Skip(E.Id,TEXT("budget"));
			if (!I) { if (bGuard) Guards.Pop(); return EAward::Blocked; }
			break;
		}
		if (!Resolve(*Table,Scale,Depth+1)) return EAward::Refused;
		if (Full()) break;
	}
	if (bHeld) Above.Pop();
	if (bGuard) Guards.Pop();
	if (Options.Num() == Before) return EAward::Empty;
	if (!bChoice && E.bHelp)
	{
		KeepPatience(Before,PityKeyOf(E),Pity);
		Pity.Misses = Pity.Due = 0;
		Pity.Change();
	}
	return EAward::Paid;
}

// A drop that waits can still come to nothing. The patience goes back then.
void FResolver::KeepPatience(int32 Option, const FString& Key, const FCounter& Pity)
{
	if (!bWaits || (!Pity.Misses && !Pity.Due)) return;
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("pity"),Key);
	Row->SetNumberField(TEXT("generation"),Pity.Generation);
	Row->SetNumberField(TEXT("misses"),Pity.Misses);
	if (Pity.Due) Row->SetNumberField(TEXT("due"),Pity.Due);
	auto& Carrier = *Options[Option]->AsObject();
	FList All = Arr(Carrier,TEXT("patience"));
	All.Add(MakeShared<FJsonValueObject>(Row));
	Carrier.SetArrayField(TEXT("patience"),All);
}

FResolver::EAward FResolver::Award(FEntry& E, double Scale, int32 Depth)
{
	TGuardValue<FString> Nested(Path,Path + TEXT("/") + E.Id);
	auto Refuse = [&](const TCHAR* Reason) { C.Fail(Reason); return EAward::Refused; };
	int64 Sum = 0;
	for (int32 I=0; I<E.Samples; ++I) Sum += Range(E.Low,E.High,E.Id);
	const int32 Units = int32((Sum + E.Samples/2) / E.Samples);
	if (!E.Child.IsEmpty()) return OpenChild(E,Units,Scale,Depth);
	const double Product = Units * Scale;
	if (!FMath::IsFinite(Product) || Product < 0 || Product > 1000000) return Refuse(TEXT("invalid_count"));
	int64 Count = int64(Product);
	if (Product > Count && Draw(E.Id,TEXT("fraction"),Product-Count) < Product-Count) ++Count;
	if (E.bMandatory) Count = FMath::Max<int64>(Count,1);
	if (!Count || E.bEmpty) { Skip(E.Id,TEXT("empty")); return EAward::Empty; }
	int32 Grade = E.GradeLow;
	if (!E.Grades.IsEmpty())
	{
		const double Total = E.Grades.Last();
		const double Pick = Draw(E.Id,TEXT("quality"),Total) * Total;
		const int32 I = E.Grades.IndexOfByPredicate([Pick](double X){ return Pick < X; });
		if (I == INDEX_NONE) return Refuse(TEXT("invalid_quality"));
		Grade = E.GradeLow + I;
	}
	int64 Extra = 0;
	FList AffixIDs, Steps, Checks = Guards;
	Purse = MAX_int64;
	Later = 0;
	if (E.bMandatory && Budgets.ContainsByPredicate([](const FBudget& B){ return B.Cap < MAX_int64; }))
	{
		Later = LeastAffixes(E);
		if (!C.Error.IsEmpty()) return EAward::Refused;
		if (Later) for (const auto& Budget : Budgets) Purse = FMath::Min(Purse,Left(Budget) - E.Cheapest*LeastUnits(E,Scale));
	}
	if (E.Row->HasField(TEXT("only_when"))) Checks.Add(E.Row->TryGetField(TEXT("only_when")));
	if (const auto* Spec = Obj(*E.Row,TEXT("affixes")); Spec && !Affixes(*Spec,AffixIDs,Extra,Checks)) return EAward::Refused;
	for (const auto& V : Arr(*E.Row,TEXT("actions")))
	{
		auto Step = Clone(*V->AsObject());
		// The quantity of this entry has already been drawn from it.
		if (E.bItem) Step->RemoveField(TEXT("count"));
		for (const auto& Key : World::SortedKeys(*Step))
		{
			auto& Field = Step->Values.FindChecked(*Key);
			if (Key != TEXT("when") && (Field->Type == EJson::Array || Field->Type == EJson::Object) && !Expand(Field,E.Id,Extra,Checks)) return EAward::Refused;
		}
		Steps.Add(MakeShared<FJsonValueObject>(Step));
	}
	int64 Price = PriceAt(E,Grade);
	auto Fits = [&]
	{
		int64 Most = E.bUnits ? Room(E) : Exact;
		for (const auto& Budget : Budgets)
		{
			const int64 Free = Left(Budget) - Extra;
			if (Free < 0) Most = 0;
			else if (Price > 0) Most = FMath::Min(Most,Free/Price);
		}
		return Most;
	};
	int64 Most = Fits();
	if (Count > Most)
	{
		// A required reward may take any quantity and grade that it could have drawn. Everything else stays whole.
		const int64 Least = E.bMandatory ? LeastUnits(E,Scale) : E.bDivisible ? 1 : Count;
		while (E.bMandatory && Most < Least && Grade > E.GradeLow)
			if (CanGrade(E,--Grade)) { Price = PriceAt(E,Grade); Most = Fits(); }
		if (Most < Least) { Skip(E.Id,TEXT("budget")); return EAward::Blocked; }
		Count = FMath::Min(Count,Most);
	}
	int32 Size = 0;
	for (const auto& V : Steps)
	{
		const bool bGood = EachStep(*V->AsObject(),[&](FJsonObject& Step)
		{
			++Size;
			const FString Field = QuantityField(Step);
			Step.RemoveField(TEXT("use_count"));
			if (!Field.IsEmpty())
			{
				if (!OptionalFields(Step,EJson::Number,{*Field})) return C.Fail(TEXT("invalid_reward"));
				Step.SetNumberField(Field,(E.bItem ? 1. : Num(Step,Field,1)) * Count);
			}
			if (Str(Step,TEXT("do")) != TEXT("item_give")) return true;
			if (!GrantVariant(C,Args,Step)) return false;
			if (Grade >= 0) Step.SetNumberField(TEXT("quality"),Grade);
			if (AffixIDs.IsEmpty()) return true;
			if (!OptionalFields(Step,EJson::Object,{TEXT("state")})) return C.Fail(TEXT("invalid_reward"));
			Ensure(Step,TEXT("state")).SetArrayField(TEXT("affixes"),AffixIDs);
			return true;
		});
		if (!bGood) return EAward::Refused;
	}
	if (Actions + Size > MaxActions || Options.Num() >= 128) return Refuse(TEXT("loot_budget"));
	if (Bool(Args,TEXT("preflight")))
	{
		FString Reason;
		if (!Trial(C,World ? *World : *C.Root,Steps,Reason))
		{
			if (!HasText(Args,TEXT("exclude_on"),Reason)) return Refuse(TEXT("build_unknown"));
			Skip(E.Id,TEXT("build"));
			return EAward::Blocked;
		}
	}
	const int64 Value = Price * Count + Extra;
	for (auto& Budget : Budgets) { Budget.Spent += Value; Budget.Offered.Add(Value); }
	Actions += Size;
	FCounter& Counter = CounterOf(E);
	const int64 Number = E.bUnits ? Count : 1;
	if (Number > Room(E)) return Refuse(TEXT("limit"));
	auto Option = MakeShared<FJsonObject>();
	Option->SetStringField(TEXT("entry"),E.Id);
	// A rename has to know whose entry this was. The roll itself names the outermost table.
	if (Depth && Here) Option->SetStringField(TEXT("table"),Here->Name);
	// Nothing depends on how often an ordinary reward was given. A roll that leaves no row leaves no count of it either.
	const bool bPlain = E.MostTimes < 0 && !E.bHelp && !E.bNamed;
	if (!bPlain || !bForgets)
	{
		Counter.bPlain = bPlain && (Counter.bPlain || (!Counter.bStored && !Counter.bChanged));
		// The limit of a published table is read there. Entries that a roll brings along leave it for their group.
		if (E.MostTimes >= 0) Counter.Maximum = E.bInline ? E.MostTimes : -1;
		Counter.Unit = E.bUnits ? TEXT("units") : TEXT("awards");
		Counter.Reserved += Number;
		Counter.Change();
		Option->SetStringField(TEXT("counter"),KeyOf(E));
		Option->SetNumberField(TEXT("generation"),Counter.Generation);
		Option->SetNumberField(TEXT("hold"),Number);
	}
	Option->SetStringField(TEXT("option"),FString::Printf(TEXT("option_%d"),Options.Num()+1));
	Option->SetNumberField(TEXT("count"),Count);
	Option->SetNumberField(TEXT("value"),Value);
	if (Grade >= 0) Option->SetNumberField(TEXT("quality"),Grade);
	if (!AffixIDs.IsEmpty()) Option->SetArrayField(TEXT("affixes"),AffixIDs);
	if (!Checks.IsEmpty()) Option->SetArrayField(TEXT("guards"),Checks);
	Option->SetArrayField(TEXT("actions"),Steps);
	// An automatic award resets its misses now. An offer does it for the option that is picked,
	// also for every table on the way to it.
	FList Helps;
	auto Help = [&](const FString& Key, FCounter& Pity, bool bGuaranteed)
	{
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("pity"),Key);
		Row->SetNumberField(TEXT("generation"),Pity.Generation);
		if (bGuaranteed) { Row->SetBoolField(TEXT("guarantee"),true); ++Pity.Pending; }
		++Pity.Open;
		Pity.bPlain = false;
		Pity.Change();
		Helps.Add(MakeShared<FJsonValueObject>(Row));
	};
	FCounter& Pity = PityOf(E);
	const bool bUsed = !bChoice && (Pity.Misses || Pity.Due);
	if (bChoice)
	{
		if (E.bHelp || Pity.Misses || Pity.Due) Help(PityKeyOf(E),Pity,Pity.Misses >= E.HelpAfter);
		for (const auto& Parent : Above) Help(Parent.Key,Ledger->At(Parent.Key),Parent.bGuaranteed);
	}
	if (!Helps.IsEmpty()) Option->SetArrayField(TEXT("helps"),Helps);
	Options.Add(MakeShared<FJsonValueObject>(Option));
	if (bUsed)
	{
		KeepPatience(Options.Num()-1,PityKeyOf(E),Pity);
		Pity.Misses = Pity.Due = 0;
		Pity.Change();
	}
	Selected.Add(KeyOf(E));
	return C.Error.IsEmpty() ? EAward::Paid : EAward::Refused;
}

bool FResolver::Resolve(FTable& T, double Scale, int32 Depth, int32 Missing)
{
	if (Depth >= MaxTableDepth || ++Visits > 2048 || Draws > MaxDraws) return C.Fail(TEXT("loot_budget"));
	TGuardValue<const FTable*> Inside(Here,&T);
	const int32 Before = Options.Num();
	Scale *= T.Multiplier;
	if (!FMath::IsFinite(Scale) || Scale < 0) return C.Fail(TEXT("invalid_count"));
	for (auto& E : T.Entries)
	{
		if (++Visits > 2048) return C.Fail(TEXT("loot_budget"));
		if (!Eligible(E,Scale)) Skip(E.Id,E.Why);
		if (!C.Error.IsEmpty()) return false;
	}
	if (!T.Gate || (T.Gate < 1 && Draw(TEXT("gate"),TEXT("gate"),T.Gate) >= T.Gate)) return C.Error.IsEmpty();
	if (!Depth) bPassed = true;
	Budgets.AddDefaulted_GetRef().Cap = T.Cap >= 0 ? T.Cap : MAX_int64;
	// Keep the price of everything that must come out of reach of what may come, in this table and below it.
	TMap<int32,int64> Kept;
	auto Keep = [&](int64 Value) { for (auto& Budget : Budgets) Budget.Kept += Value; };
	if (!bChoice && Budgets.ContainsByPredicate([](const FBudget& B){ return B.Cap < MAX_int64; }))
	{
		for (const int32 I : T.Order)
		{
			auto& E = T.Entries[I];
			const int64 Least = E.Allowed == 1 && E.Chance >= 1 ? Need(E,Scale,Depth) : 0;
			if (!C.Error.IsEmpty()) return false;
			if (Least) { Kept.Add(I,Least); Keep(Least); }
		}
	}
	const double Fortune = Num(Args,TEXT("fortune")), Party = double(Int(Args,TEXT("party"),1));
	TArray<FEntry*> Pool;
	for (const int32 I : T.Order)
	{
		auto& E = T.Entries[I];
		if (E.Allowed != 1) continue;
		if (const int64* Own = Kept.Find(I)) Keep(-*Own);
		if (!Fences(E)) return false;
		if (const TCHAR* Why = Full() ? TEXT("full") : Unavailable(E,Scale,Depth))
		{
			if (E.bMandatory) return C.Fail(TEXT("impossible_guarantee"));
			Skip(E.Id,Why);
			continue;
		}
		if (E.Weight >= 0) { Pool.Add(&E); continue; }
		FCounter& Pity = PityOf(E);
		const double Raw = (E.Chance + Pity.Misses*E.HelpStep) * (1 + E.PartyStep*(Party-1));
		if (!FMath::IsFinite(Raw)) return C.Fail(TEXT("invalid_weight"));
		const double Probability = 1-FMath::Pow(1-FMath::Clamp(Raw,0.,1.),1+Fortune/100);
		const bool bDue = Pity.Misses >= E.HelpAfter;
		if (E.Chance >= 1 || Draw(E.Id,TEXT("chance"),Probability) < Probability || bDue)
		{
			const EAward Result = Award(E,Scale,Depth);
			if (Result == EAward::Refused) return false;
			if (E.bMandatory && Result != EAward::Paid) return C.Fail(TEXT("impossible_guarantee"));
		}
		else if (!bChoice && !E.bEmpty && (E.bHelp || E.bNamed)) Ledger->Miss(Pity,E.HelpAfter);
	}
	const int32 Picks = Missing ? Missing : Pool.Num() ? Range(T.Picks,T.MaxPicks,TEXT("picks")) : T.Picks;
	for (int32 Done=0; Done<Picks && !Full();)
	{
		double Total = 0;
		TArray<double,TInlineAllocator<64>> Sums;
		TMap<FString,int64> Losers;
		int32 Forced = INDEX_NONE;
		int64 First = MAX_int64;
		for (FEntry* E : Pool)
		{
			const FCounter& Pity = PityOf(*E);
			const double Weight = Unavailable(*E,Scale,Depth) ? 0 : E->Weight*(1+E->HelpStep*Pity.Misses);
			if (Weight > 0 && E->bHelp && !E->bEmpty)
			{
				const int64 Place = Pity.Due ? Pity.Due : MAX_int64-1;
				if (Pity.Misses >= E->HelpAfter && Place < First) { Forced = Sums.Num(); First = Place; }
				Losers.Add(PityKeyOf(*E),E->HelpAfter);
			}
			Total += Weight;
			Sums.Add(Total);
		}
		if (!FMath::IsFinite(Total)) return C.Fail(TEXT("invalid_weight"));
		if (Total <= 0) break;
		const double Pick = Draw(TEXT("pool"),Forced == INDEX_NONE ? TEXT("weight") : TEXT("forced"),Total)*Total;
		const int32 Index = Forced != INDEX_NONE ? Forced : Sums.IndexOfByPredicate([Pick](double N){ return N > Pick; });
		if (Index == INDEX_NONE) return C.Fail(TEXT("invalid_weight"));
		FEntry& E = *Pool[Index];
		const EAward Result = Award(E,Scale,Depth);
		if (Result == EAward::Refused) return false;
		// What has come due keeps its turn if it cannot be paid now. The pick goes to the others.
		if (Forced != INDEX_NONE && Result != EAward::Paid) { Pool.RemoveAt(Index); continue; }
		const bool bBlocked = Result == EAward::Blocked;
		// "Nothing" is an outcome too. The others have lost this pick, whatever the winner was worth.
		if (!bChoice && !bBlocked)
		{
			Losers.Remove(PityKeyOf(E));
			TArray<FString> Ordered;
			Losers.GetKeys(Ordered);
			Ordered.Sort();
			for (const auto& Key : Ordered)
			{
				const int64 After = Losers.FindChecked(Key);
				FCounter& Pity = Ledger->At(Key);
				if (Pity.Misses < After) Ledger->Miss(Pity,After);
			}
		}
		if (!E.bAgain || (bChoice && bBlocked)) Pool.RemoveAt(Index);
		// An option that does not fit gives its place in the offer to the next one.
		if (!bChoice || !bBlocked) ++Done;
	}
	// The other table gives exactly what is missing, in the offer or in the picks of a child table.
	const int32 Wanted = Missing ? Missing : Depth ? Picks : int32(Int(Args,TEXT("offer_size"),Choose));
	const int32 Short = Wanted - (Options.Num() - Before);
	if (bChoice && !T.Fallback.IsEmpty() && Short > 0 && !Full())
	{
		FTable* Other = Open(T.Fallback);
		TGuardValue<int32> Most(Places,FMath::Min(Places,Options.Num()+Short));
		if (!Other || !Resolve(*Other,Scale,Depth+1,Short)) return false;
	}
	Budgets.Pop();
	return C.Error.IsEmpty();
}

bool FResolver::Run(const FJsonObject& Root)
{
	FTable* Table = Open(Str(Root,TEXT("table")),&Root);
	if (!Table) return false;
	if (bChecked && !Table->bPicks && Promises(*Table) > Table->Picks) return C.Fail(TEXT("too_many_guarantees"));
	// The caller may limit a published table further.
	if (!Table->Name.IsEmpty() && Args.HasField(TEXT("most_value"))) Budgets.AddDefaulted_GetRef().Cap = Int(Args,TEXT("most_value"));
	return Resolve(*Table,Num(Args,TEXT("amount_multiplier"),1),0) && Complete();
}

bool FResolver::Complete()
{
	if (!bChoice) return C.Error.IsEmpty();
	// Whoever would take two gets the only one that has come, and without any the opening comes to nothing.
	Choose = Bool(Args,TEXT("takes_fewer")) ? FMath::Min(int32(Int(Args,TEXT("choose"))),Options.Num()) : int32(Int(Args,TEXT("choose")));
	if (!Choose) return C.Error.IsEmpty();
	if (Options.Num() < Choose || (Options.Num() < Int(Args,TEXT("offer_size"),Choose) && !Bool(Args,TEXT("allow_fewer")))) return C.Fail(TEXT("short_offer"));
	if (!Bool(Args,TEXT("preflight")) || Choose <= 1) return C.Error.IsEmpty();
	int32 Trials = 0;
	FList Bundle;
	TFunction<bool(int32,int32)> Walk = [&](int32 Start,int32 More)
	{
		if (!More)
		{
			if (++Trials > 512) return C.Fail(TEXT("combination_budget"));
			FString Reason;
			return Trial(C,World ? *World : *C.Root,Bundle,Reason) || C.Fail(TEXT("incompatible_choices"));
		}
		for (int32 I = Start; I <= Options.Num() - More; ++I)
		{
			const int32 Before = Bundle.Num();
			Bundle.Append(Arr(*Options[I]->AsObject(),TEXT("actions")));
			if (!Walk(I+1,More-1)) return false;
			Bundle.SetNum(Before);
		}
		return true;
	};
	return Walk(0,Choose);
}
}
