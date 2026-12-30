// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeCore.h"
#include "ESGRetention.h"
#include "ESGWorld.h"

namespace ESGAttributes
{
static constexpr int64 LastExact = 9007199254740991LL;

/** What a designer said about a relation, without the call around it. */
static TSharedRef<FJsonObject> Terms(const FJsonObject& Row)
{
	auto Copy = Clone(Row);
	for (const TCHAR* Field : {TEXT("do"),TEXT("when"),TEXT("version")}) Copy->RemoveField(Field);
	for (auto It = Copy->Values.CreateIterator(); It; ++It) if (FString(*It.Key()).StartsWith(TEXT("_"))) It.RemoveCurrent();
	return Copy;
}

static bool DefineRelation(FESGContext& C, const FJsonObject& A)
{
	const auto ID = Str(A, TEXT("relation"));
	const auto Audience = Str(A, TEXT("audience"), TEXT("participants")), Fate = Str(A, TEXT("when_gone"), TEXT("keep"));
	if (Restricted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(ID) || !OptionalIntegers(A, {TEXT("minimum"),TEXT("maximum"),TEXT("initial")}, -1000000000, 1000000000) ||
		!OptionalIntegers(A, {TEXT("version")}, 1) || !OptionalFields(A, EJson::Boolean, {TEXT("symmetric")}) || !OptionalFields(A, EJson::Object, {TEXT("decay")}) ||
		!OptionalFields(A, EJson::Array, {TEXT("tiers")}) || !OptionalIds(A, {TEXT("audience"),TEXT("when_gone")}) ||
		(Audience != TEXT("participants") && Audience != TEXT("everyone") && Audience != TEXT("first")) || (Fate != TEXT("keep") && Fate != TEXT("forget")) ||
		(Audience == TEXT("first") && Bool(A, TEXT("symmetric")))) return C.Fail(TEXT("invalid_relation"));
	const int64 Low = Int(A, TEXT("minimum")), High = Int(A, TEXT("maximum"), 100);
	if (Low > High || !FMath::IsWithinInclusive(Int(A, TEXT("initial")), Low, High)) return C.Fail(TEXT("invalid_relation"));
	if (const auto* Decay = Obj(A, TEXT("decay")))
	{
		if (Int(*Decay, TEXT("every_ms")) < 1 || Int(*Decay, TEXT("amount")) < 1 || Int(*Decay, TEXT("amount")) > 1000000000 ||
			!OptionalIntegers(*Decay, {TEXT("toward")}, Low, High)) return C.Fail(TEXT("invalid_decay"));
	}
	TSet<FString> Names;
	int64 Previous = Low;
	for (const auto& V : Arr(A, TEXT("tiers")))
	{
		if (!V || V->Type != EJson::Object || Names.Num() >= 64) return C.Fail(TEXT("invalid_tier"));
		const auto& Tier = *V->AsObject();
		const auto Name = Str(Tier, TEXT("id"));
		const int64 Enter = Int(Tier, TEXT("enter"), MIN_int64);
		if (!Id(Name) || Name == TEXT("none") || Names.Contains(Name) || Enter <= Previous || Enter > High ||
			!OptionalIntegers(Tier, {TEXT("exit")}, Previous, Enter)) return C.Fail(TEXT("invalid_tier"));
		Names.Add(Name);
		Previous = Enter;
	}
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Relations = State ? Obj(*State, TEXT("relations")) : nullptr;
	const auto* Old = Relations ? Obj(*Relations, ID) : nullptr;
	const int64 Version = Int(A, TEXT("version"), 1);
	const auto Next = Terms(A);
	if (Old)
	{
		// The start-up plan of a game defines the same relation on every start.
		if (Json(*Terms(*Old)).Equals(Json(*Next), ESearchCase::CaseSensitive)) return true;
		if (Version <= Int(*Old, TEXT("version"), 1)) return C.Fail(TEXT("definition_conflict"));
		if (Bool(*Old, TEXT("symmetric")) != Bool(A, TEXT("symmetric"))) return C.Fail(TEXT("invalid_relation"));
	}
	Next->SetNumberField(TEXT("version"), Version);
	Ensure(C.State(TEXT("attributes")), TEXT("relations")).SetObjectField(ID, Next);
	if (Old) WakeBy(C, C.Now);
	return true;
}

/** Tiers form a ladder. A bond climbs while it reaches the next entry and falls while it is below the exit of its step,
 * so the result does not depend on how often somebody looked. */
static FString TierAt(const FJsonObject& D, int64 Amount, const FString& Prior)
{
	const auto& Tiers = Arr(D, TEXT("tiers"));
	auto Row = [&](int32 I) -> const FJsonObject& { return *Tiers[I]->AsObject(); };
	int32 At = Tiers.IndexOfByPredicate([&](const auto& V) { return Str(*V->AsObject(), TEXT("id")) == Prior; });
	while (At + 1 < Tiers.Num() && Amount >= Int(Row(At + 1), TEXT("enter"))) ++At;
	while (At >= 0 && Amount < Int(Row(At), TEXT("exit"), Int(Row(At), TEXT("enter")))) --At;
	return At >= 0 ? Str(Row(At), TEXT("id")) : FString(TEXT("none"));
}

/** Apply the whole periods between the cursor and now. */
static void Decayed(const FJsonObject& D, int64 Now, int64& Amount, int64& Cursor)
{
	const auto* Decay = Obj(D, TEXT("decay"));
	if (!Decay || Now <= Cursor) return;
	const int64 Period = Int(*Decay, TEXT("every_ms")), Step = Int(*Decay, TEXT("amount"));
	const int64 Intervals = (Now - Cursor) / Period, Toward = Int(*Decay, TEXT("toward"), Int(D, TEXT("initial")));
	Cursor += Intervals * Period;
	const int64 Distance = FMath::Abs(Toward - Amount);
	// Clamp before multiplying so a very late look cannot overflow.
	const int64 Applied = Intervals > Distance / Step ? Distance : Intervals * Step;
	Amount += Toward > Amount ? Applied : -Applied;
}

/** World time at which decay alone moves a bond into another tier, or -1. */
static int64 TierDue(const FJsonObject& D, int64 Amount, const FString& Tier, int64 Cursor)
{
	const auto* Decay = Obj(D, TEXT("decay"));
	const auto& Tiers = Arr(D, TEXT("tiers"));
	if (!Decay || Tiers.IsEmpty()) return -1;
	const int64 Period = Int(*Decay, TEXT("every_ms")), Step = Int(*Decay, TEXT("amount")), Toward = Int(*Decay, TEXT("toward"), Int(D, TEXT("initial")));
	const int32 At = Tiers.IndexOfByPredicate([&](const auto& V) { return Str(*V->AsObject(), TEXT("id")) == Tier; });
	int64 Steps = 0;
	if (Toward < Amount && At >= 0)
	{
		const auto& T = *Tiers[At]->AsObject();
		const int64 Exit = Int(T, TEXT("exit"), Int(T, TEXT("enter")));
		if (Toward < Exit) Steps = FMath::Max<int64>(0, Amount - Exit) / Step + 1;
	}
	else if (Toward > Amount && At + 1 < Tiers.Num())
	{
		const int64 Enter = Int(*Tiers[At + 1]->AsObject(), TEXT("enter"));
		if (Toward >= Enter) Steps = FMath::Max<int64>(1, (Enter - Amount + Step - 1) / Step);
	}
	return Steps && Period <= (LastExact - Cursor) / Steps ? Cursor + Steps * Period : -1;
}

/** One bond while it is read or changed. */
struct FBond
{
	const FJsonObject* D = nullptr;
	FString Relation, First, Second, Key, Tier, Former;
	int64 Amount = 0, Cursor = 0, Revision = 0;
	bool bStored = false;

	bool Find(FESGContext& C, const FString& InRelation, const FString& InFirst, const FString& InSecond)
	{
		const auto* State = Obj(*C.Root, TEXT("attributes"));
		const auto* Relations = State ? Obj(*State, TEXT("relations")) : nullptr;
		D = Relations && Id(InRelation) ? Obj(*Relations, InRelation) : nullptr;
		if (!D || !Id(InFirst) || !Id(InSecond) || InFirst == InSecond) return C.Fail(TEXT("invalid_relation"));
		Relation = InRelation;
		First = InFirst;
		Second = InSecond;
		if (Bool(*D, TEXT("symmetric")) && First.Compare(Second, ESearchCase::CaseSensitive) > 0) Swap(First, Second);
		// The scope is the SQL partition. Slash cannot occur within an ID, so the
		// tuple is a stable, collision-free owner even for long endpoint names.
		Key = Relation + TEXT("/") + First + TEXT("/") + Second;
		const auto* Links = Obj(*State, TEXT("links"));
		Load(Links ? Obj(*Links, Key) : nullptr, C.Now);
		return true;
	}
	void Load(const FJsonObject* Row, int64 Now)
	{
		bStored = Row != nullptr;
		Amount = Row ? Int(*Row, TEXT("amount")) : Int(*D, TEXT("initial"));
		// A new version of the relation may have moved its limits.
		Amount = FMath::Clamp(Amount, Int(*D, TEXT("minimum")), Int(*D, TEXT("maximum"), 100));
		Tier = TierAt(*D, Amount, Row ? Str(*Row, TEXT("tier")) : FString());
		Former = Row ? Str(*Row, TEXT("tier"), Tier) : Tier;
		Cursor = Row ? Int(*Row, TEXT("cursor")) : Now;
		Revision = Row ? Int(*Row, TEXT("revision")) : 0;
	}
	bool Seen(const FString& Viewer) const
	{
		const auto Audience = Str(*D, TEXT("audience"), TEXT("participants"));
		return !Viewer.IsEmpty() && (Audience == TEXT("everyone") || First == Viewer || (Audience == TEXT("participants") && Second == Viewer));
	}
	void Move(FESGContext& C, int64 Target, const FString& Cause)
	{
		if (Amount == Target) return;
		FJsonObject E;
		E.SetStringField(TEXT("relation"), Relation);
		E.SetStringField(TEXT("first"), First);
		E.SetStringField(TEXT("second"), Second);
		E.SetNumberField(TEXT("before"), Amount);
		E.SetNumberField(TEXT("after"), Target);
		if (!Cause.IsEmpty()) E.SetStringField(TEXT("cause"), Cause);
		Amount = Target;
		const auto Next = TierAt(*D, Amount, Tier);
		E.SetStringField(TEXT("tier"), Next);
		if (Next != Tier) E.SetStringField(TEXT("tier_before"), Tier);
		C.Emit(TEXT("attribute_relation_changed"), E);
		if (Next != Tier) C.Emit(TEXT("attribute_tier_changed"), E);
		Tier = Next;
	}
	void Decay(FESGContext& C)
	{
		if (Former != Tier)
		{
			// Another version of the relation has another name for the same amount.
			FJsonObject E;
			E.SetStringField(TEXT("relation"), Relation);
			E.SetStringField(TEXT("first"), First);
			E.SetStringField(TEXT("second"), Second);
			E.SetNumberField(TEXT("before"), Amount);
			E.SetNumberField(TEXT("after"), Amount);
			E.SetStringField(TEXT("cause"), TEXT("definition"));
			E.SetStringField(TEXT("tier"), Tier);
			E.SetStringField(TEXT("tier_before"), Former);
			C.Emit(TEXT("attribute_tier_changed"), E);
			Former = Tier;
		}
		int64 Target = Amount;
		Decayed(*D, C.Now, Target, Cursor);
		Move(C, Target, TEXT("decay"));
	}
	void Save(FESGContext& C, bool bRevise = true)
	{
		auto& Link = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("links")), Key);
		if (bRevise) ++Revision;
		Link.SetNumberField(TEXT("cursor"), Cursor);
		Link.SetNumberField(TEXT("revision"), Revision);
		Link.SetNumberField(TEXT("amount"), Amount);
		Link.SetStringField(TEXT("tier"), Tier);
		if (!Obj(*D, TEXT("decay")) || Arr(*D, TEXT("tiers")).IsEmpty()) return;
		const int64 Due = TierDue(*D, Amount, Tier, Cursor);
		Link.SetNumberField(TEXT("version"), Int(*D, TEXT("version"), 1));
		if (Due >= 0) { Link.SetNumberField(TEXT("wake"), Due); WakeBy(C, Due); }
		else Link.RemoveField(TEXT("wake"));
	}
};

/** Write down when a bond of an earlier version has to be looked at, and nothing else. */
static int64 MarkDue(FESGContext& C, const FBond& Bond)
{
	auto& Link = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("links")), Bond.Key);
	const int64 Due = Bond.Former != Bond.Tier || Bond.Amount != Int(Link, TEXT("amount")) ? Bond.Cursor : TierDue(*Bond.D, Bond.Amount, Bond.Tier, Bond.Cursor);
	Link.SetNumberField(TEXT("version"), Int(*Bond.D, TEXT("version"), 1));
	if (Due >= 0) Link.SetNumberField(TEXT("wake"), Due);
	else Link.RemoveField(TEXT("wake"));
	return Due;
}

static bool Relation(FESGContext& C, const FJsonObject& A)
{
	FBond Bond;
	if (!Bond.Find(C, Str(A, TEXT("relation")), Str(A, TEXT("first")), Str(A, TEXT("second")))) return false;
	const bool bRead = C.Operation == TEXT("attribute_relation"), bVisible = Bond.Seen(C.Issuer);
	if (bRead)
	{
		if (!bVisible) return C.Fail(TEXT("denied"));
		// Time has passed for this bond whether or not somebody wrote it down.
		Decayed(*Bond.D, C.Now, Bond.Amount, Bond.Cursor);
		Bond.Tier = TierAt(*Bond.D, Bond.Amount, Bond.Tier);
	}
	else
	{
		if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Bond.Revision) return C.Fail(TEXT("stale_relation"));
		if (C.Now < Bond.Cursor) return C.Fail(TEXT("stale_clock"));
		if (!OptionalIds(A, {TEXT("cause")})) return C.Fail(TEXT("invalid_relation"));
		const int64 Before = Bond.Cursor;
		Bond.Decay(C);
		const bool bGift = C.Operation == TEXT("attribute_relation_change");
		if (bGift)
		{
			if (!A.HasField(TEXT("amount")) || !OptionalIntegers(A, {TEXT("amount")}, -1000000000, 1000000000)) return C.Fail(TEXT("invalid_amount"));
			Bond.Move(C, FMath::Clamp(Bond.Amount + Int(A, TEXT("amount")), Int(*Bond.D, TEXT("minimum")), Int(*Bond.D, TEXT("maximum"), 100)), Str(A, TEXT("cause")));
		}
		if (bGift || Bond.Cursor != Before) Bond.Save(C);
	}
	if (bVisible)
	{
		C.Output->SetNumberField(TEXT("amount"), Bond.Amount);
		C.Output->SetStringField(TEXT("tier"), Bond.Tier);
		C.Output->SetNumberField(TEXT("revision"), Bond.Revision);
	}
	return C.Error.IsEmpty();
}

/** Split a stored key into relation, first and second. */
static bool Ends(const FString& Key, TArray<FString>& Parts)
{
	Key.ParseIntoArray(Parts, TEXT("/"), false);
	return Parts.Num() == 3;
}

/** End one bond, all bonds of an ID, or a relation with everything in it, page by page. */
static bool RemoveRelation(FESGContext& C, const FJsonObject& A)
{
	const FString Name = Str(A, TEXT("relation"));
	FString First = Str(A, TEXT("first")), Second = Str(A, TEXT("second"));
	const int64 Limit = Int(A, TEXT("limit"), 256);
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Relations = State ? Obj(*State, TEXT("relations")) : nullptr;
	const auto* D = Relations && Id(Name) ? Obj(*Relations, Name) : nullptr;
	if (Restricted(C)) return C.Fail(TEXT("host_only"));
	if (!D || !OptionalIds(A, {TEXT("first"),TEXT("second")}) || Limit < 1 || Limit > 1024) return C.Fail(TEXT("invalid_relation"));
	const bool bEither = Bool(*D, TEXT("symmetric"));
	TArray<FString> Found;
	bool bMore = false;
	if (const auto* Links = Obj(*State, TEXT("links")))
		for (const FString& Key : World::SortedKeys(*Links))
		{
			TArray<FString> Parts;
			if (!Key.StartsWith(Name + TEXT("/")) || !Ends(Key, Parts)) continue;
			auto Fits = [&](const FString& L, const FString& R) { return (First.IsEmpty() || First == L) && (Second.IsEmpty() || Second == R); };
			if (!Fits(Parts[1], Parts[2]) && !(bEither && Fits(Parts[2], Parts[1]))) continue;
			if (Found.Num() >= Limit) { bMore = true; break; }
			Found.Add(Key);
		}
	const bool bWhole = First.IsEmpty() && Second.IsEmpty() && !bMore;
	if (!Found.IsEmpty())
	{
		auto& Links = Ensure(C.State(TEXT("attributes")), TEXT("links"));
		for (const FString& Key : Found) Links.RemoveField(Key);
	}
	if (bWhole) Ensure(C.State(TEXT("attributes")), TEXT("relations")).RemoveField(Name);
	FJsonObject E;
	E.SetStringField(TEXT("relation"), Name);
	if (!First.IsEmpty()) E.SetStringField(TEXT("first"), First);
	if (!Second.IsEmpty()) E.SetStringField(TEXT("second"), Second);
	E.SetNumberField(TEXT("count"), Found.Num());
	if (Found.Num() || bWhole) C.Emit(TEXT("attribute_relation_removed"), E);
	C.Output->SetNumberField(TEXT("count"), Found.Num());
	C.Output->SetBoolField(TEXT("more"), bMore);
	return C.Error.IsEmpty();
}

void ForgetBonds(FESGContext& C, const FString& Gone)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Relations = State ? Obj(*State, TEXT("relations")) : nullptr;
	const auto* Links = Relations ? Obj(*State, TEXT("links")) : nullptr;
	if (!Links) return;
	TSet<FString> Forgetful;
	for (const auto& Pair : Relations->Values)
		if (Str(*Pair.Value->AsObject(), TEXT("when_gone")) == TEXT("forget")) Forgetful.Add(FString(*Pair.Key));
	if (Forgetful.IsEmpty()) return;
	TArray<FString> Over;
	for (const auto& Pair : Links->Values)
	{
		TArray<FString> Parts;
		if (FString(*Pair.Key).Contains(Gone, ESearchCase::CaseSensitive) && Ends(FString(*Pair.Key), Parts) && (Parts[1] == Gone || Parts[2] == Gone) && Forgetful.Contains(Parts[0])) Over.Add(FString(*Pair.Key));
	}
	if (Over.IsEmpty()) return;
	auto& Rows = Ensure(C.State(TEXT("attributes")), TEXT("links"));
	for (const FString& Key : Over) Rows.RemoveField(Key);
}

bool AdvanceBonds(FESGContext& C, int32& Limit, int64& Next)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Relations = State ? Obj(*State, TEXT("relations")) : nullptr;
	if (!Relations || !Obj(*State, TEXT("links"))) return true;
	auto Links = [&]() -> const FJsonObject& { return *Obj(*Obj(*C.Root, TEXT("attributes")), TEXT("links")); };
	TSet<FString> Falling;
	for (const auto& Pair : Relations->Values)
		if (const auto& D = *Pair.Value->AsObject(); Obj(D, TEXT("decay")) && !Arr(D, TEXT("tiers")).IsEmpty()) Falling.Add(FString(*Pair.Key));
	if (Falling.IsEmpty()) return true;
	// A bond says up to three things when it moves, and one plan can only say so much. The rest follows with the next page.
	const int32 Told = C.Events.Num();
	int32 Indexed = 0;
	auto Sooner = [&](int64 Due) { if (Due >= 0 && (Next < 0 || Due < Next)) Next = Due; };
	for (const FString& Key : World::SortedKeys(Links()))
	{
		TArray<FString> Parts;
		if (!Ends(Key, Parts) || !Falling.Contains(Parts[0])) continue;
		const auto& Row = *Obj(Links(), Key);
		const auto& D = *Obj(*Relations, Parts[0]);
		int64 Due = Int(Row, TEXT("wake"), -1);
		FBond Bond;
		// Written before this version of the relation, or by a release that did not know the deadline.
		const bool bStale = Int(Row, TEXT("version")) != Int(D, TEXT("version"), 1);
		if (bStale && Indexed >= 512) { Sooner(0); continue; }
		if (bStale || (Due >= 0 && Due <= C.Now)) { if (!Bond.Find(C, Parts[0], Parts[1], Parts[2])) return false; }
		if (bStale)
		{
			++Indexed;
			Due = MarkDue(C, Bond);
		}
		if (Due < 0 || Due > C.Now || Limit <= 0 || C.Events.Num() - Told >= 96) { Sooner(Due); continue; }
		--Limit;
		const int32 Emitted = C.Events.Num();
		if (C.Now >= Bond.Cursor) Bond.Decay(C);
		Bond.Save(C, C.Events.Num() != Emitted);
		if (!C.Error.IsEmpty()) return false;
		Sooner(Int(*Obj(Links(), Key), TEXT("wake"), -1));
	}
	return true;
}

/** The bonds that this viewer may know, with the amounts of this moment. */
static bool ViewRelations(FESGContext& C, const FJsonObject& A)
{
	const int64 Limit = Int(A, TEXT("limit"), 64);
	const FString Only = Str(A, TEXT("relation")), After = Str(A, TEXT("after"));
	if (!OptionalIds(A, {TEXT("relation")}) || !OptionalFields(A, EJson::String, {TEXT("after")}) || Limit < 1 || Limit > 256) return C.Fail(TEXT("invalid_view"));
	auto Rows = MakeShared<FJsonObject>();
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Links = State ? Obj(*State, TEXT("links")) : nullptr;
	FString Last;
	bool bMore = false;
	if (Links)
		for (const FString& Key : World::SortedKeys(*Links))
		{
			TArray<FString> Parts;
			if ((!After.IsEmpty() && Key.Compare(After, ESearchCase::CaseSensitive) <= 0) || !Ends(Key, Parts) || (!Only.IsEmpty() && Parts[0] != Only)) continue;
			FBond Bond;
			if (!Bond.Find(C, Parts[0], Parts[1], Parts[2])) return false;
			if (!Bond.Seen(C.Issuer)) continue;
			if (Rows->Values.Num() >= Limit) { bMore = true; break; }
			Decayed(*Bond.D, C.Now, Bond.Amount, Bond.Cursor);
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("relation"), Bond.Relation);
			Row->SetStringField(TEXT("first"), Bond.First);
			Row->SetStringField(TEXT("second"), Bond.Second);
			Row->SetNumberField(TEXT("amount"), Bond.Amount);
			Row->SetStringField(TEXT("tier"), TierAt(*Bond.D, Bond.Amount, Bond.Tier));
			Rows->SetObjectField(Key, Row);
			Last = Key;
		}
	C.Output->SetObjectField(TEXT("bonds"), Rows);
	C.Output->SetBoolField(TEXT("more"), bMore);
	if (bMore) C.Output->SetStringField(TEXT("next"), Last);
	return true;
}

/** A bond that is back where every new bond begins says nothing that an absent one would not. */
static void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget)
{
	// The luggage of a visitor who never got an owner.
	Retention::Drop(C, TEXT("attributes"), TEXT("carried"), Budget, [&](const FString&, const FJsonObject& Row) { return Int(Row, TEXT("at")) < Before; });
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Relations = State ? Obj(*State, TEXT("relations")) : nullptr;
	if (!Relations) return;
	Retention::Drop(C, TEXT("attributes"), TEXT("links"), Budget, [&](const FString& Key, const FJsonObject& Row)
	{
		TArray<FString> Parts;
		const auto* D = Ends(Key, Parts) ? Obj(*Relations, Parts[0]) : nullptr;
		if (!D || Int(Row, TEXT("cursor")) >= Before) return !D;
		int64 Amount = Int(Row, TEXT("amount")), Cursor = Int(Row, TEXT("cursor"));
		Decayed(*D, C.Now, Amount, Cursor);
		return Amount == Int(*D, TEXT("initial")) && TierAt(*D, Amount, Str(Row, TEXT("tier"))) == TierAt(*D, Amount, {});
	});
}
}

void RegisterESGAttributeRetention() { ESG::Retention::Register(TEXT("attributes"), &ESGAttributes::Prune); }

void RegisterESGRelations()
{
	// A bond that was read may come back whole with the change that was decided on it. So its tier is accepted and not read.
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_define"), &ESGAttributes::DefineRelation, TEXT("host relation:id version:count? minimum:int? maximum:int? initial:int? symmetric:bool? audience:participants|everyone|first? tiers:array? decay:object? when_gone:keep|forget?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_change"), &ESGAttributes::Relation, TEXT("relation:id first:id second:id amount:int revision:int? cause:id? tier:id? > amount:int? tier:id? revision:int?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_advance"), &ESGAttributes::Relation, TEXT("relation:id first:id second:id revision:int? cause:id? amount:int? tier:id? > amount:int? tier:id? revision:int?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_remove"), &ESGAttributes::RemoveRelation, TEXT("host relation:id first:id? second:id? limit:count? > count:int more:bool"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation"), &ESGAttributes::Relation, TEXT("live relation:id first:id second:id > amount:int tier:id revision:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_view"), &ESGAttributes::ViewRelations, TEXT("view live relation:id? after:text? limit:count? > bonds:object more:bool next:text?"));
}
