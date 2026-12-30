// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"
#include "Misc/Parse.h"

// What a player could do with an object right now: terms, conditions, limits, free places and the offer
// that a client shows. Nothing here changes the world except a counted use and the steps of an author.
namespace ESG::Interactions
{
// --- Terms and authored steps

void FTerms::Keep(const FString& Name, const FRow& Answer)
{
	for (auto It = Values.CreateIterator(); It; ++It) if (It.Key().StartsWith(Name + TEXT("."), ESearchCase::CaseSensitive)) It.RemoveCurrent();
	for (const auto& Pair : Answer.Values)
		if (Pair.Value && (Pair.Value->Type == EJson::String || Pair.Value->Type == EJson::Number || Pair.Value->Type == EJson::Boolean)) Values.Add(Name + TEXT(".") + Pair.Key, Pair.Value);
}

FTerms TermsOf(const FObject& O, const FRow& Use)
{
	FTerms T;
	T.Add(TEXT("object"), O.Key);
	for (const TCHAR* Field : {TEXT("generation"), TEXT("binding"), TEXT("revision"), TEXT("cycle")}) T.Add(Field, Int(*O, Field));
	for (const TCHAR* Field : {TEXT("state"), TEXT("definition"), TEXT("owner"), TEXT("support")}) T.Add(Field, Str(*O, Field));
	if (const FRow* Types = Obj(*O.Shape, TEXT("types")))
		for (const auto& Pair : Types->Values) if (const FValue V = ValueOf(O, FString(*Pair.Key))) T.Values.Add(TEXT("value.") + FString(*Pair.Key), V);
	for (const TCHAR* Field : {TEXT("attempt"), TEXT("verb"), TEXT("holder"), TEXT("performer"), TEXT("party"), TEXT("role"), TEXT("slot"), TEXT("part"), TEXT("payer"), TEXT("recipient")}) T.Add(Field, Str(Use, Field));
	if (!Use.HasField(TEXT("performer"))) T.Add(TEXT("performer"), Str(Use, TEXT("holder")));
	if (Use.HasField(TEXT("fence"))) T.Add(TEXT("fence"), Int(Use, TEXT("fence")));
	if (const FRow* Args = Obj(Use, TEXT("args"))) for (const auto& Pair : Args->Values) T.Values.Add(TEXT("args.") + FString(*Pair.Key), Pair.Value);
	return T;
}

static FString Spelled(const FValue& V)
{
	if (V->Type == EJson::Number) return LexToString(int64(V->AsNumber()));
	return V->Type == EJson::Boolean ? (V->AsBool() ? TEXT("true") : TEXT("false")) : V->AsString();
}

TArray<FString> NamesIn(const FString& Term)
{
	TArray<FString> Out;
	int32 Open = Term.Find(TEXT("{"), ESearchCase::CaseSensitive), Close = -1;
	if (Open < 0) return {Term};
	for (; Open >= 0; Open = Term.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Close))
	{
		Close = Term.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
		if (Close < 0) break;
		Out.Add(Term.Mid(Open + 1, Close - Open - 1));
	}
	return Out;
}

/** Collect the names of values in every text of a verb. */
static void ValuesIn(const FValue& V, TSet<FString>& Out)
{
	if (!V) return;
	if (V->Type == EJson::Array) { for (const FValue& Entry : V->AsArray()) ValuesIn(Entry, Out); return; }
	if (const FRow* Row = AsRow(V)) { for (const auto& Pair : Row->Values) ValuesIn(Pair.Value, Out); return; }
	if (V->Type != EJson::String) return;
	const FString Text = V->AsString();
	const int32 Skip = Text.StartsWith(TEXT("@use."), ESearchCase::CaseSensitive) ? 5 : Text.StartsWith(TEXT("@-use."), ESearchCase::CaseSensitive) ? 6 : 0;
	if (Skip) for (const FString& Name : NamesIn(Text.RightChop(Skip))) if (Name.StartsWith(TEXT("value."), ESearchCase::CaseSensitive)) Out.Add(Name.RightChop(6));
}

TSharedRef<FRow> DealOf(const FObject& O, const FRow& V)
{
	auto Deal = MakeShared<FRow>();
	const auto& Public = Arr(*O.Shape, TEXT("public"));
	if (Public.IsEmpty()) return Deal;
	TSet<FString> Named;
	for (const auto& Pair : V.Values) ValuesIn(Pair.Value, Named);
	for (const FValue& Entry : Public)
		if (const FString Name = Entry->AsString(); Named.Contains(Name)) if (const FValue Value = ValueOf(O, Name)) Deal->SetField(Name, Value);
	return Deal;
}

/** A text made of values, such as "lot_{cycle}". False when one of them is unknown. */
static bool Compose(const FString& Pattern, const FTerms& Terms, FString& Out, FString& Unknown)
{
	Out.Reset();
	for (int32 At = 0; At < Pattern.Len();)
	{
		const int32 Open = Pattern.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At), Close = Open < 0 ? -1 : Pattern.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
		if (Close < 0) { Out += Pattern.Mid(At); break; }
		Unknown = Pattern.Mid(Open + 1, Close - Open - 1);
		const FValue* Found = Terms.Values.Find(Unknown);
		if (!Found) return false;
		Out += Pattern.Mid(At, Open - At) + Spelled(*Found);
		At = Close + 1;
	}
	return true;
}

bool Bind(FContext& C, FValue& V, const FTerms& Terms, bool bLater)
{
	return FillNames(C, V, [&](const FString& Name, FValue& Out)
	{
		const bool bMinus = Name.StartsWith(TEXT("-use."), ESearchCase::CaseSensitive);
		// Every other name belongs to whoever runs these steps later.
		if (!bMinus && !Name.StartsWith(TEXT("use."), ESearchCase::CaseSensitive)) return true;
		FString Term = Name.RightChop(bMinus ? 5 : 4);
		const bool bWords = Term.Contains(TEXT("{"));
		const FValue* Found = bWords ? nullptr : Terms.Values.Find(Term);
		if (bWords && !bMinus)
		{
			FString Words, Unknown;
			if (Compose(Term, Terms, Words, Unknown)) { Out = MakeShared<FJsonValueString>(Words); return true; }
			Term = Unknown;
		}
		FString Head = Term;
		Term.Split(TEXT("."), &Head, nullptr);
		// The answer of an earlier step is known only when the steps run.
		if (!Found && bLater && Term.Contains(TEXT(".")) && Head != TEXT("value") && Head != TEXT("args")) return true;
		if (!Found || (bMinus && (*Found)->Type != EJson::Number)) return C.Fail(TEXT("unknown_term_") + (Id(Head) ? Head : FString(TEXT("name"))));
		Out = bMinus ? FValue(MakeShared<FJsonValueNumber>(-(*Found)->AsNumber())) : *Found;
		return true;
	});
}

bool Act(FContext& C, const TArray<FValue>& Work, FTerms Terms, FTerms* After)
{
	if (Work.Num() > 64) return C.Fail(TEXT("step_limit"));
	// The author of the definition wrote these steps, not the player who pressed the key.
	TGuardValue<bool> Author(C.bResolvedIntent, false);
	const uint32 Place = C.Slot;
	for (int32 I = 0; I < Work.Num(); ++I)
	{
		FValue Step = Work[I];
		FString Name;
		if (!Bind(C, Step, Terms)) { C.FailedStep = I + 1; return false; }
		if (const FRow* Row = AsRow(Step); Row && Row->HasField(TEXT("as")))
		{
			Name = Str(*Row, TEXT("as"));
			auto Bare = MakeShared<FRow>(*Row);
			Bare->RemoveField(TEXT("as"));
			Step = MakeShared<FJsonValueObject>(Bare);
		}
		// Each step draws from its own place, as in a list that the core runs.
		TGuardValue<uint32> Draws(C.Slot, (Place ^ (uint32(I) + 0x9e3779b9u + (Place << 6) + (Place >> 2))) * 16777619u);
		TArray<FValue> Only = {Step};
		if (!ESG::Actions(C, Only)) { C.FailedStep = I + 1; return false; }
		Terms.Keep(TEXT("last"), *C.Output);
		if (!Name.IsEmpty()) Terms.Keep(Name, *C.Output);
	}
	if (After) *After = MoveTemp(Terms);
	C.Output = MakeShared<FRow>();
	return true;
}

ETruth Ask(FContext& C, const FObject& O, const FRow& V, const FRow& Use)
{
	FValue When = V.TryGetField(TEXT("ready_when"));
	if (!When) return ETruth::Yes;
	FTerms Terms = TermsOf(O, Use);
	for (const TCHAR* Who : {TEXT("holder"), TEXT("performer")}) if (!Terms.Values.Contains(Who)) Terms.Add(Who, C.Issuer);
	// The question is part of the definition, so it may look at values that the player cannot read. Only the
	// decision leaves this function. A view of its own keeps it from changing anything.
	FContext View;
	if (!Bind(View, When, Terms)) return ETruth::Unknown;
	View.Root = Share(*C.Root);
	View.Now = C.Now;
	View.Issuer = C.Issuer;
	View.Scope = C.Scope;
	View.Events = C.Events;
	View.Authority = C.Authority;
	View.SqlAnswers = C.SqlAnswers;
	FRow Test;
	Test.SetField(TEXT("when"), When);
	const bool bAsked = View.Run(TEXT("rule_evaluate"), Test);
	C.bLiveQuestion |= View.bLiveQuestion;
	const FString Answer = bAsked ? Str(*View.Output, TEXT("answer")) : FString();
	return Answer == TEXT("true") ? ETruth::Yes : Answer == TEXT("false") ? ETruth::No : ETruth::Unknown;
}

TArray<FValue> StakeOf(const FContext& C, const FRow& T)
{
	if (T.HasField(TEXT("stamp"))) return Arr(T, TEXT("refund"));
	// An attempt of the first release names its refund only through the verb.
	const FObject O = Find(*C.Root, Str(T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(T, TEXT("verb")));
	FValue Back = V ? V->TryGetField(TEXT("refund")) : FValue();
	FContext Quiet;
	return Back && Bind(Quiet, Back, TermsOf(O, T), true) ? Back->AsArray() : TArray<FValue>();
}

ETruth Still(FContext& C, const FObject& O, const FRow& V, const FRow& T)
{
	const ETruth Now = Ask(C, O, V, T);
	const TArray<FValue> Refund = StakeOf(C, T);
	if (Now == ETruth::Yes || Refund.IsEmpty()) return Now;
	// Look at the world as it would be without this use. Where the stake cannot come back at the moment, for example
	// into a full bag, the answer from the begin counts.
	ETruth Before = ETruth::Yes;
	FString Refusal;
	C.Attempt([&]
	{
		TGuardValue<FString> Holder(C.Issuer, Str(T, TEXT("holder"), C.Issuer));
		if (Act(C, Refund, FTerms())) Before = Ask(C, O, V, T);
		return false;
	}, Refusal);
	return Before;
}

// --- Limits

/** The time of a calendar of Rules, or -1. */
static int64 CalendarTime(const FRow& Root, const FString& Name, int64& Period)
{
	const FRow* Rules = Obj(Root, TEXT("rules"));
	const FRow* All = Rules ? Obj(*Rules, TEXT("calendars")) : nullptr;
	const FRow* Row = All ? Obj(*All, Name) : nullptr;
	if (Row && !Period) Period = Int(*Row, TEXT("period"));
	return Row ? Int(*Row, TEXT("cursor"), -1) : -1;
}

/** Entries of one shared row. An object that a crowd has used continues in another one. */
static constexpr int32 PageSize = 128;

/** Find the row with this entry, or the one that has room for it. */
static FString PageFor(const FRow& Root, const FString& Object, const FString& Entry)
{
	const FRow* Rows = Family(Root, TEXT("usage"));
	FString Free;
	for (int32 Number = 1;; ++Number)
	{
		const FString Key = TEXT("forever/") + Object + (Number > 1 ? TEXT("/") + LexToString(Number) : FString());
		const FRow* Page = Rows ? Obj(*Rows, Key) : nullptr;
		if (!Page) return Free.IsEmpty() ? Key : Free;
		if (Page->HasField(Entry)) return Key;
		if (Free.IsEmpty() && Page->Values.Num() < PageSize) Free = Key;
	}
}

/** Compare the saved counter with the window that runs now. A window that began keeps its end. */
static void ReadUsage(const FContext& C, const FObject& O, FLimit& L, const FString& Holder, const FString& OldVerb)
{
	const int64 Clock = L.Calendar.IsEmpty() ? C.Now : CalendarTime(*C.Root, L.Calendar, L.Period);
	L.bKnownClock = Clock >= 0 && (L.Calendar.IsEmpty() || L.Period > 0);
	const FRow* Rows = Family(*C.Root, TEXT("usage"));
	const FRow* U = Rows ? Obj(*Rows, L.Key) : nullptr;
	int64 Until = U ? Int(*U, TEXT("until"), L.Period ? -1 : LastTick) : -1;
	if (!U && !OldVerb.IsEmpty())
	{
		// Saves of the first release count inside the object.
		const FRow* All = Obj(*O, TEXT("usage"));
		const FRow* User = All ? Obj(*All, Holder) : nullptr;
		U = User ? Obj(*User, OldVerb) : nullptr;
		if (U) Until = L.Period ? (Int(*U, TEXT("period")) + 1) * L.Period : LastTick;
	}
	L.Until = L.Period && Clock >= 0 ? (Clock / L.Period + 1) * L.Period : LastTick;
	if (U) L.Next = Int(*U, TEXT("next"));
	if (!L.Entry.IsEmpty())
	{
		L.Page = PageFor(*C.Root, O.Key, L.Entry);
		const FRow* Page = Rows ? Obj(*Rows, L.Page) : nullptr;
		if (Page && Page->HasField(L.Entry)) { L.Used = Int(*Page, L.Entry); return; }
	}
	if (!U) return;
	// A count that began on another clock says nothing about this one.
	if (L.Count == MAX_int64 || Str(*U, TEXT("calendar")) != L.Calendar || Clock >= Until) return;
	L.Used = Int(*U, TEXT("count"));
	if (L.Period) L.Until = Until;
}

TArray<FLimit> LimitsOf(const FContext& C, const FObject& O, const FString& Verb, const FRow& V, const FRow& Use)
{
	TArray<FLimit> Out;
	TSet<FString> Counting;
	const FString Holder = Str(Use, TEXT("holder"), C.Issuer), Name = Str(V, TEXT("counts_as"), Verb);
	const auto Add = [&](FLimit& L, const FString& OldVerb, const FString& Entry)
	{
		if (L.Count != MAX_int64)
		{
			// Two windows for one subject are two counters. A mere cooldown shares the row of the count.
			if (Counting.Contains(L.Key))
			{
				const FString Window = TEXT("#") + (L.Period ? LexToString(L.Period) : FString(TEXT("all"))) + (L.Calendar.IsEmpty() ? FString() : TEXT("_") + L.Calendar);
				L.Key += Window;
				L.Name += Window;
			}
			Counting.Add(L.Key);
			if (!L.Period && L.Calendar.IsEmpty()) L.Entry = Entry;
		}
		ReadUsage(C, O, L, Holder, OldVerb);
		Out.Add(MoveTemp(L));
	};
	if (V.HasField(TEXT("quota")) || Int(V, TEXT("cooldown")) > 0)
	{
		FLimit L;
		L.Name = Name;
		L.Key = FString::Printf(TEXT("player/%s/object/%s/%s"), *Holder, *O.Key, *Name);
		L.Count = Int(V, TEXT("quota"), MAX_int64);
		L.Period = Int(V, TEXT("period"));
		L.Cooldown = Int(V, TEXT("cooldown"));
		Add(L, Name, TEXT("player/") + Holder + TEXT("/") + Name);
	}
	for (const auto& Entry : Arr(V, TEXT("limits")))
	{
		const FRow& R = *AsRow(Entry);
		const FString Per = Str(R, TEXT("per"), TEXT("player")), Pool = Str(R, TEXT("pool")), Of = Str(R, TEXT("of"), Pool.IsEmpty() ? TEXT("object") : TEXT("pool"));
		// A player without a party counts alone.
		const FString Subject = Per == TEXT("world") ? FString(TEXT("all")) : Per == TEXT("performer") ? Str(Use, TEXT("performer"), Holder) : Per == TEXT("party") ? Str(Use, TEXT("party"), Holder) : Holder;
		FLimit L;
		L.Name = Str(R, TEXT("name"), Pool.IsEmpty() ? Name : Pool);
		L.Key = Pool.IsEmpty() ? FString::Printf(TEXT("%s/%s/%s/%s/%s"), *Per, *Subject, *Of, Of == TEXT("definition") ? *Str(*O, TEXT("definition")) : *O.Key, *L.Name) :
			FString::Printf(TEXT("%s/%s/pool/%s"), *Per, *Subject, *Pool);
		L.Count = Int(R, TEXT("count"), MAX_int64);
		L.Period = Int(R, TEXT("period"));
		L.Cooldown = Int(R, TEXT("cooldown"));
		L.Calendar = Str(R, TEXT("calendar"));
		Add(L, FString(), Of == TEXT("object") ? Per + TEXT("/") + Subject + TEXT("/") + L.Name : FString());
	}
	return Out;
}

FString Exhausted(const FContext& C, const TArray<FLimit>& Limits, int64& ReadyAt)
{
	FString Reason;
	ReadyAt = -1;
	bool bOpen = false;
	for (const FLimit& L : Limits)
	{
		if (C.Now < L.Next)
		{
			if (Reason.IsEmpty()) Reason = TEXT("cooldown");
			ReadyAt = FMath::Max(ReadyAt, L.Next);
		}
		if (!L.bKnownClock) { if (Reason.IsEmpty()) Reason = TEXT("unknown"); bOpen = true; }
		else if (L.Used >= L.Count)
		{
			if (Reason.IsEmpty()) Reason = TEXT("quota_exhausted");
			if (L.Until < LastTick && L.Calendar.IsEmpty()) ReadyAt = FMath::Max(ReadyAt, L.Until);
			else bOpen = true;
		}
	}
	// A time is only useful when every limit names one.
	if (bOpen) ReadyAt = -1;
	return Reason;
}

void CountUse(FContext& C, const TArray<FLimit>& Limits)
{
	for (const FLimit& L : Limits)
	{
		if (!L.Entry.IsEmpty())
		{
			// Two limits of one verb may both have found the last free place of a row. One entry more does no harm.
			Ensure(Table(C, TEXT("usage")), L.Page).SetNumberField(L.Entry, L.Used + 1);
			if (!L.Cooldown) continue;
		}
		// Another limit or another verb may keep its own part in the same row.
		FRow& Row = Ensure(Table(C, TEXT("usage")), L.Key);
		if (L.Count != MAX_int64 && L.Entry.IsEmpty())
		{
			Row.SetNumberField(TEXT("count"), L.Used + 1);
			for (const TCHAR* Field : {TEXT("until"), TEXT("calendar")}) Row.RemoveField(Field);
			if (L.Until < LastTick) Row.SetNumberField(TEXT("until"), L.Until);
			if (!L.Calendar.IsEmpty()) Row.SetStringField(TEXT("calendar"), L.Calendar);
		}
		const int64 Next = FMath::Max(Int(Row, TEXT("next")), L.Cooldown > 0 ? FMath::Min(LastTick, C.Now + L.Cooldown) : L.Next);
		if (Next > C.Now) Row.SetNumberField(TEXT("next"), Next);
		else Row.RemoveField(TEXT("next"));
	}
}

void MoveUsage(FContext& C, const FString& Object, const FRow& Row)
{
	const FRow* All = Obj(Row, TEXT("usage"));
	const FRow* Verbs = Obj(Row, TEXT("verbs"));
	if (!All || !Verbs) return;
	for (const auto& User : All->Values)
		if (const FRow* Rows = AsRow(User.Value))
			for (const auto& Pair : Rows->Values)
			{
				const FRow* U = AsRow(Pair.Value);
				const FRow* V = Obj(*Verbs, FString(*Pair.Key));
				const FString Key = FString::Printf(TEXT("player/%s/object/%s/%s"), *User.Key, *Object, *Pair.Key);
				const FRow* Known = Family(*C.Root, TEXT("usage"));
				if (!U || !V || (Known && Known->HasField(Key))) continue;
				const int64 Period = Int(*V, TEXT("period")), Until = Period ? (Int(*U, TEXT("period")) + 1) * Period : LastTick;
				auto Next = MakeShared<FRow>();
				if (V->HasField(TEXT("quota")) && !Period)
				{
					const FString Entry = TEXT("player/") + FString(*User.Key) + TEXT("/") + FString(*Pair.Key), Page = PageFor(*C.Root, Object, Entry);
					if (FRow& Shared = Ensure(Table(C, TEXT("usage")), Page); !Shared.HasField(Entry)) Shared.SetField(Entry, U->TryGetField(TEXT("count")));
				}
				else if (V->HasField(TEXT("quota")) && C.Now < Until)
				{
					Next->SetField(TEXT("count"), U->TryGetField(TEXT("count")));
					Next->SetNumberField(TEXT("until"), Until);
				}
				if (Int(*U, TEXT("next")) > C.Now) Next->SetField(TEXT("next"), U->TryGetField(TEXT("next")));
				if (Next->Values.Num()) Table(C, TEXT("usage")).SetObjectField(Key, Next);
			}
}

// --- Places

bool Claims(const FRow& T)
{
	const FString Status = Str(T, TEXT("status"));
	return Status == TEXT("open") || Status == TEXT("paused") || Status == TEXT("session") || Status == TEXT("handoff");
}

static const FRow* CostsOf(const FRow& Root, const FString& Key, const FRow& T)
{
	if (const FRow* Costs = Obj(T, TEXT("costs"))) return Costs;
	const FRow* Bank = Family(Root, TEXT("bank"));
	const FRow* Leases = Bank ? Obj(*Bank, TEXT("leases")) : nullptr;
	const FRow* Lease = Leases ? Obj(*Leases, Key) : nullptr;
	return Lease ? Obj(*Lease, TEXT("costs")) : nullptr;
}

FOccupancy::FOccupancy(const FContext& C, const FString& Holder)
{
	const FRow* Rows = Family(*C.Root, TEXT("attempts"));
	if (!Rows) return;
	for (const auto& Pair : Rows->Values)
	{
		const FRow* T = AsRow(Pair.Value);
		// A claim that is over does not count, although the next sweep or the next player still has to settle it.
		const bool bRuns = T && C.Now < Deadline(*T) && !T->HasField(TEXT("void"));
		const bool bClaims = bRuns && Claims(*T), bWaits = bRuns && Str(*T, TEXT("status")) == TEXT("waiting");
		const FRow* Costs = bClaims || bWaits ? CostsOf(*C.Root, FString(*Pair.Key), *T) : nullptr;
		if (!Costs) continue;
		const bool bOwn = Str(*T, TEXT("holder")) == Holder;
		if (bOwn && bClaims) Mine.Add(Str(*T, TEXT("object")) + TEXT("/") + Str(*T, TEXT("verb")), FString(*Pair.Key));
		for (const auto& Cost : Costs->Values)
		{
			if (bWaits) { ++Line.FindOrAdd(FString(*Cost.Key)); continue; }
			int64 Units = Int(*Costs, FString(*Cost.Key));
			// Whoever is alone here stays alone when places are added.
			if (Bool(*T, TEXT("exclusive"))) Units = FMath::Max(Units, PlaceOf(*C.Root, FString(*Cost.Key)).Capacity);
			Used.FindOrAdd(FString(*Cost.Key)) += Units;
			if (bOwn) Own.FindOrAdd(FString(*Cost.Key)) += Units;
		}
	}
}

bool FOccupancy::Fits(const FRow& Root, const FRow& Costs) const
{
	for (const auto& Cost : Costs.Values)
		if (Used.FindRef(FString(*Cost.Key)) + Int(Costs, FString(*Cost.Key)) > PlaceOf(Root, FString(*Cost.Key)).Capacity) return false;
	return true;
}

FString PriceOf(const FRow& Root, const FObject& O, const FRow& V, const FOccupancy& Now, FRow& Costs)
{
	if (const FRow* Explicit = Obj(V, TEXT("costs"))) Costs.Values = Explicit->Values;
	else Costs.SetNumberField(O.Key, 1);
	for (const FString& Name : SortedKeys(Costs))
	{
		const FPlace P = PlaceOf(Root, Name);
		if (!P) return TEXT("bad_resource");
		if (P.HolderCap >= 0 && Now.Own.FindRef(Name) + Int(Costs, Name) > P.HolderCap) return TEXT("holder_limit");
		if (!Bool(V, TEXT("exclusive"))) continue;
		// Whoever wants to be alone takes every place, also where one player may usually have only some of them.
		if (P.Capacity <= 0) return TEXT("resource_busy");
		Costs.SetNumberField(Name, P.Capacity);
	}
	return {};
}

// --- Offers

static bool InState(const FRow& V, const FString& State)
{
	return V.HasField(TEXT("states")) ? Listed(V, TEXT("states"), State) : Str(V, TEXT("state")) == State;
}

bool Stocked(const FObject& O, const FRow& V)
{
	const FRow* Stock = Obj(V, TEXT("stock"));
	const FValue Left = Stock ? ValueOf(O, Str(*Stock, TEXT("value"))) : FValue();
	return !Stock || (Left && Left->Type == EJson::Number && Left->AsNumber() >= Int(*Stock, TEXT("take"), 1));
}

bool Allowed(const FContext& C, const FObject& O, const FRow& V, const FRow& A)
{
	const FString Role = RoleOf(*O, A, C.Issuer);
	return !Bool(*O, TEXT("retiring")) && !Bool(*O, TEXT("unbound")) && !Bool(V, TEXT("hidden")) && InState(V, Str(*O, TEXT("state"))) && Stocked(O, V) && Visible(*O, C.Issuer)
		&& (!A.HasField(TEXT("role")) || Str(A, TEXT("role")) == Role) && (Str(V, TEXT("role")).IsEmpty() || Str(V, TEXT("role")) == Role)
		&& (!V.HasField(TEXT("roles")) || Listed(V, TEXT("roles"), Role))
		&& (Str(V, TEXT("part")).IsEmpty() || Str(V, TEXT("part")) == Str(A, TEXT("part")))
		&& (Str(V, TEXT("slot")).IsEmpty() || Str(V, TEXT("slot")) == Str(A, TEXT("slot")));
}

/** A choice that is open to this viewer. The caller filters by state, role, part and slot. */
static FChoice Judge(FContext& C, const FObject& O, const FString& Name, const FHeld& V, const FRow& A, const FOccupancy& Now, bool& bUnknown)
{
	FChoice F;
	F.Verb = Name;
	F.Row = V;
	F.bClosed = Bool(*V, TEXT("disabled"));
	const FString* Own = Now.Mine.Find(O.Key + TEXT("/") + Name);
	if (!F.bClosed)
	{
		ETruth Truth = Ask(C, O, *V, A);
		if (const FHeld T = Truth != ETruth::Yes && Own ? ClaimAt(*C.Root, *Own) : FHeld()) Truth = Still(C, O, *V, *T);
		F.bClosed = Truth != ETruth::Yes;
		bUnknown |= Truth == ETruth::Unknown;
	}
	if (F.bClosed) return F;
	F.Refusal = Exhausted(C, LimitsOf(C, O, Name, *V, A), F.ReadyAt);
	// A use that runs already is not in the way of its own prompt.
	if (!F.Refusal.IsEmpty() || Own) return F;
	FRow Costs;
	F.Refusal = PriceOf(*C.Root, O, *V, Now, Costs);
	if (!F.Refusal.IsEmpty()) return F;
	for (const auto& Cost : Costs.Values) F.Ahead = FMath::Max(F.Ahead, Now.Line.FindRef(FString(*Cost.Key)));
	if (F.Ahead > 0 || !Now.Fits(*C.Root, Costs)) F.Refusal = TEXT("resource_busy");
	return F;
}

bool Choose(FContext& C, const FObject& O, const FRow& A, FChoices& Out, bool bLook)
{
	if (!O || !Visible(*O, C.Issuer)) return C.Fail(TEXT("unknown_object"));
	if (!OptionalIds(A, {TEXT("role"), TEXT("part"), TEXT("slot")})) return C.Fail(TEXT("invalid_input"));
	if ((A.HasField(TEXT("generation")) && Int(A, TEXT("generation")) != Int(*O, TEXT("generation"))) ||
		(A.HasField(TEXT("binding")) && Int(A, TEXT("binding")) != Int(*O, TEXT("binding")))) return C.Fail(TEXT("stale_offer"));
	if (!bLook && !Evidence(O, A, C.Issuer)) return C.Fail(TEXT("invalid_evidence"));
	if (!Supported(*C.Root, *O)) return C.Fail(TEXT("support_unavailable"));
	const FRow* Verbs = Obj(*O.Shape, TEXT("verbs"));
	if (!Verbs) return C.Fail(TEXT("invalid_object"));
	TArray<FString> Names = SortedKeys(*Verbs);
	Names.StableSort([Verbs](const FString& X, const FString& Y)
	{
		const FRow* L = Obj(*Verbs, X);
		const FRow* R = Obj(*Verbs, Y);
		if (Int(*L, TEXT("priority")) != Int(*R, TEXT("priority"))) return Int(*L, TEXT("priority")) > Int(*R, TEXT("priority"));
		return Int(*L, TEXT("order")) < Int(*R, TEXT("order"));
	});
	const FOccupancy Now(C, C.Issuer);
	FChoice Later[2];
	for (const FString& Name : Names)
	{
		const FHeld V = VerbOf(O, Name);
		if (!Allowed(C, O, *V, A))
		{
			// A client that looks by itself cannot know the role that the host would confirm.
			const bool bRole = V->HasField(TEXT("role")) || V->HasField(TEXT("roles"));
			if (bLook && bRole && !O->HasField(TEXT("audience")) && !A.HasField(TEXT("role")) && !Bool(*V, TEXT("hidden"))) Out.bPartial = true;
			continue;
		}
		const int32 Gesture = Int(*V, TEXT("hold")) ? 1 : 0;
		FChoice& Slot = Gesture ? Out.Hold : Out.Tap;
		if (!Slot.Verb.IsEmpty()) continue;
		FChoice F = Judge(C, O, Name, V, A, Now, Out.bPartial);
		if (F.bClosed && !Bool(*V, TEXT("block"))) continue;
		// A verb that is closed or must wait stays in its place, so the key keeps its meaning. The author may prefer the next
		// one. Then it only shows itself when nothing else does.
		if ((F.bClosed || !F.Refusal.IsEmpty()) && Bool(*V, TEXT("fallback")))
		{
			if (Later[Gesture].Verb.IsEmpty()) Later[Gesture] = MoveTemp(F);
			continue;
		}
		Slot = MoveTemp(F);
	}
	if (Out.Tap.Verb.IsEmpty()) Out.Tap = Later[0];
	if (Out.Hold.Verb.IsEmpty()) Out.Hold = Later[1];
	return true;
}

// The token detects a superseded presentation. It grants no authority: a use checks everything again.
static FString TokenOf(const FContext& C, const FObject& O, const FRow& A, const FChoice& F, int64 End)
{
	FString Text = FString::Printf(TEXT("%s|%s|%s|%s|%s|"), *C.Scope, *C.Issuer, *O.Key, *F.Verb, *StampOf(*F.Row));
	const FRow* Costs = Obj(*F.Row, TEXT("costs"));
	for (const FString& Name : Costs ? SortedKeys(*Costs) : TArray<FString>{O.Key})
		if (const FPlace P = PlaceOf(*C.Root, Name)) Text += FString::Printf(TEXT("%s|%lld|%lld|%lld|"), *Name, P.Generation, P.Capacity, P.HolderCap);
	const FRow* Helper = A.HasField(TEXT("assignment")) ? Assignment(*O, C.Issuer) : nullptr;
	Text += RoleOf(*O, A, C.Issuer) + TEXT("|") + Str(A, TEXT("performer")) + TEXT("|") + Str(A, TEXT("assignment")) + TEXT("|") + Str(A, TEXT("provider")) + TEXT("|") + Str(A, TEXT("part")) + TEXT("|") + Str(A, TEXT("slot")) + TEXT("|");
	for (const int64 Number : {Helper ? Int(*Helper, TEXT("mark")) : 0, Int(A, TEXT("part_binding")), Int(*O, TEXT("generation")), Int(*O, TEXT("revision")), Int(*O, TEXT("binding")), Grant(*O, C.Issuer), End})
		Text += LexToString(Number) + TEXT("|");
	Text += SupportStamp(*C.Root, *O);
	return FString::Printf(TEXT("offer_%llx_%08x%08x"), uint64(End), Draw(Text, MAX_uint32), Draw(TEXT("offer|") + Text, MAX_uint32));
}

bool TokenFits(const FContext& C, const FObject& O, const FRow& A, const FChoice& F, const FString& Token)
{
	FString Tail, End;
	if (!Token.StartsWith(TEXT("offer_"), ESearchCase::CaseSensitive) || !Token.RightChop(6).Split(TEXT("_"), &End, &Tail) || End.IsEmpty() || End.Len() > 14) return false;
	for (TCHAR Ch : End) if (!FChar::IsHexDigit(Ch)) return false;
	const int64 Until = int64(FParse::HexNumber64(*End)), Ttl = Int(*O, TEXT("offer_ttl"), Int(*O.Shape, TEXT("offer_ttl"), 15000));
	// A press that was on its way when the offer ended still counts for a moment.
	return C.Now < Until + Ttl / 16 && Until <= C.Now + Ttl && TokenOf(C, O, A, F, Until).Equals(Token, ESearchCase::CaseSensitive);
}

void Present(FContext& C, const FObject& O, const FRow& A, const FChoices& Choices, FRow& Out, bool bLook)
{
	const int64 Ttl = Int(*O, TEXT("offer_ttl"), Int(*O.Shape, TEXT("offer_ttl"), 15000)), End = (C.Now / Ttl + 1) * Ttl;
	for (const TCHAR* Gesture : {TEXT("tap"), TEXT("hold")})
	{
		const FChoice& F = FCString::Strcmp(Gesture, TEXT("tap")) == 0 ? Choices.Tap : Choices.Hold;
		if (F.Verb.IsEmpty()) continue;
		const FRow& V = *F.Row;
		const bool bDisabled = F.bClosed || !F.Refusal.IsEmpty();
		FRow& Offer = Ensure(Out, Gesture);
		Offer.SetStringField(TEXT("verb"), F.Verb);
		Offer.SetStringField(TEXT("prompt"), Str(V, TEXT("prompt"), F.Verb));
		Offer.SetStringField(TEXT("gesture"), Gesture);
		for (const auto& Argument : Arr(V, TEXT("args")))
			if (const FValue Value = ValueOf(O, Argument->AsString())) Ensure(Offer, TEXT("args")).SetField(Argument->AsString(), Value);
		Offer.SetNumberField(TEXT("duration"), Int(V, TEXT("hold")));
		Offer.SetBoolField(TEXT("disabled"), bDisabled);
		if (bDisabled) Offer.SetStringField(TEXT("reason"), F.bClosed ? Str(V, TEXT("reason"), TEXT("unavailable")) : F.Refusal);
		if (F.ReadyAt > C.Now) Offer.SetNumberField(TEXT("ready_at"), F.ReadyAt);
		if (F.Refusal == TEXT("resource_busy") && V.HasField(TEXT("wait"))) Offer.SetNumberField(TEXT("ahead"), F.Ahead);
		if (V.HasField(TEXT("icon"))) Offer.SetStringField(TEXT("icon"), Str(V, TEXT("icon")));
		if (const FRow* Inputs = Obj(V, TEXT("inputs"))) Offer.SetObjectField(TEXT("inputs"), Clone(*Inputs));
		if (bLook) continue;
		Offer.SetStringField(TEXT("offer"), TokenOf(C, O, A, F, End));
		// Ask again at the end of the offer, or earlier when a wait ends before that.
		Offer.SetNumberField(TEXT("expires"), F.ReadyAt > C.Now ? FMath::Min(End, F.ReadyAt) : End);
	}
	for (const TCHAR* Field : {TEXT("generation"), TEXT("binding"), TEXT("revision"), TEXT("cycle")}) Out.SetNumberField(Field, Int(*O, Field));
	if (Choices.bPartial) Out.SetBoolField(TEXT("partial"), true);
	if (!bLook) Out.SetNumberField(TEXT("ask_at"), End);
}
}
