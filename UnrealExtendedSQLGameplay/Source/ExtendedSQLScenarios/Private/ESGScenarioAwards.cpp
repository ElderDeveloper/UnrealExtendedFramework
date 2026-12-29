// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// Rewards of a run. Who gets one is decided when it is earned. Handing it over may happen later, once.
namespace ESG::Scenarios
{
static constexpr int32 MaxAwards = 2048;
/** Steps that one reward runs at once. A large crew gets the rest with the next wake, so it always fits into the plan. */
static constexpr int64 PaidNow = 48;

static FString AwardKey(const FString& Occurrence, const FString& Slot, const FString& Player) { return Occurrence + TEXT("/") + Slot + TEXT("/") + Player; }

/** Awards that a character can get only once in this world, whatever run or admission it comes with. */
static bool HasOnce(const FRow& Root, const FString& Player, const FString& Name)
{
	const FRow* Rows = Family(Root, TEXT("once"));
	const FRow* Own = Rows ? Obj(*Rows, Player) : nullptr;
	return Own && Own->HasField(Name);
}

/** Nothing was handed over, so the character can still get the award another time. */
static void ForgetOnce(FContext& C, const FRow& W)
{
	const FString Name = Str(W, TEXT("once")), Player = Str(W, TEXT("player"));
	if (Name.IsEmpty() || !HasOnce(*C.Root, Player, Name)) return;
	FRow& Own = Ensure(Table(C, TEXT("once")), Player);
	Own.RemoveField(Name);
	if (Own.Values.IsEmpty()) Table(C, TEXT("once")).RemoveField(Player);
}

/** The member was already there, or the host recorded a right to what happened before. */
static bool Earned(const FRow& P, const FString& Occurrence, const FString& Phase, int64 Cause)
{
	if (Cause < 0 || Int(P, TEXT("sequence")) <= Cause) return true;
	return Arr(P, TEXT("credit")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Occurrence || (!Phase.IsEmpty() && V->AsString() == Phase); });
}

/** Hand an award over. The steps of the author see the character, the choice and the share. */
static bool HandOver(FContext& C, const FString& Run, const FString& Key, const FString& Choice)
{
	const FHeld W = PartOf(*C.Root, Part::Awards, Run, Key);
	const FRow* Offers = Obj(*W, TEXT("offers"));
	const TArray<FValue> Work = Choice.IsEmpty() ? Arr(*W, TEXT("actions")) : Arr(*Offers, Choice);
	{
		FRow& Row = EditPart(C, Part::Awards, Run, Key);
		Row.SetStringField(TEXT("state"), TEXT("delivered"));
		Row.SetNumberField(TEXT("closed_at"), C.Now);
		if (!Choice.IsEmpty()) Row.SetStringField(TEXT("choice"), Choice);
		for (const TCHAR* Field : {TEXT("actions"), TEXT("offers"), TEXT("until"), TEXT("fallback"), TEXT("reason"), TEXT("retry"), TEXT("auto"), TEXT("once")}) Row.RemoveField(Field);
	}
	TMap<FString, FValue> Names;
	for (const TCHAR* Field : {TEXT("player"), TEXT("participant"), TEXT("occurrence"), TEXT("slot"), TEXT("amount")}) if (W->HasField(Field)) Names.Add(Field, W->TryGetField(Field));
	if (!Choice.IsEmpty()) Names.Add(TEXT("choice"), Text(Choice));
	if (!Perform(C, Run, Work, Names, Str(*W, TEXT("player")))) return false;
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run);
	for (const auto& Pair : Names) Event->SetField(Pair.Key, Pair.Value);
	C.EmitOwned(TEXT("scenario_collected"), Event);
	return C.Error.IsEmpty();
}

/** Close an award without handing anything over. */
static void Lapse(FContext& C, const FString& Run, const FString& Key, const TCHAR* State)
{
	ForgetOnce(C, *PartOf(*C.Root, Part::Awards, Run, Key));
	FRow& Row = EditPart(C, Part::Awards, Run, Key);
	Row.SetStringField(TEXT("state"), State);
	Row.SetNumberField(TEXT("closed_at"), C.Now);
	for (const TCHAR* Field : {TEXT("actions"), TEXT("offers"), TEXT("until"), TEXT("fallback"), TEXT("retry"), TEXT("auto"), TEXT("once")}) Row.RemoveField(Field);
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("occurrence"), TEXT("slot"), TEXT("player"), TEXT("participant"), TEXT("state")}) Event->SetField(Field, Row.TryGetField(Field));
	C.EmitOwned(TEXT("scenario_award_lapsed"), Event);
}

bool CloseAward(FContext& C, const FString& Run, const FString& Key)
{
	const FString Fallback = Str(*PartOf(*C.Root, Part::Awards, Run, Key), TEXT("fallback"));
	if (!Fallback.IsEmpty()) return HandOver(C, Run, Key, Fallback);
	Lapse(C, Run, Key, TEXT("expired"));
	return C.Error.IsEmpty();
}

bool DeliverAward(FContext& C, const FString& Run, const FString& Key)
{
	FString Refusal;
	if (C.Attempt([&] { return HandOver(C, Run, Key, FString()); }, Refusal)) return true;
	if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
	// A full bag. From now on the player takes it.
	FRow& Row = EditPart(C, Part::Awards, Run, Key);
	Row.RemoveField(TEXT("auto"));
	Row.SetStringField(TEXT("reason"), Refusal);
	return true;
}

/** Who gets the award and how much of it: the same for everybody, a fair split or a draw. */
static bool Shares(FContext& C, const FRow& A, const FString& Stream, TArray<FString>& Who, TMap<FString, int64>& Amounts)
{
	const FString Share = Str(A, TEXT("share"), TEXT("each"));
	const int64 Amount = Positive(A, TEXT("amount"), 0, LastTick), Winners = Positive(A, TEXT("winners"), 1, 1024);
	if ((Share != TEXT("each") && Share != TEXT("split") && Share != TEXT("draw")) || (A.HasField(TEXT("amount")) && !Amount) || !Winners || (Share == TEXT("split") && !Amount) ||
		(A.HasField(TEXT("winners")) && Share != TEXT("draw"))) return C.Fail(TEXT("invalid_award"));
	if (Share == TEXT("draw"))
		for (int32 I = 0; I < Who.Num() && I < Winners; ++I)
		{
			const int32 Pick = I + int32(C.RandomOf(FString::Printf(TEXT("%s|%d"), *Stream, I)) * (Who.Num() - I));
			Who.Swap(I, FMath::Min(Pick, Who.Num() - 1));
		}
	if (Share == TEXT("draw") && Who.Num() > Winners) Who.SetNum(int32(Winners));
	// With fewer units than members the first ones get one each.
	if (Share == TEXT("split") && Who.Num() > Amount) Who.SetNum(int32(Amount));
	for (int32 I = 0; I < Who.Num(); ++I)
		// Whole units only. The rest goes to those who were admitted first, so nothing is lost or invented.
		if (Amount) Amounts.Add(Who[I], Share == TEXT("split") ? Amount / Who.Num() + (I < Amount % Who.Num() ? 1 : 0) : Amount);
	return true;
}

static bool Entitle(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Occurrence = Str(A, TEXT("occurrence")), Slot = Str(A, TEXT("slot"), TEXT("main")), Once = Str(A, TEXT("once"));
	// At the end nobody stands any more. The reward is then for those who made it out.
	const FString Among = Str(A, TEXT("among"), Run && Run.Is(TEXT("closed")) ? TEXT("extracted") : TEXT("standing"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || (!Run.Is(TEXT("active")) && !Run.Is(TEXT("resolving")) && !Run.Is(TEXT("closed")))) return C.Fail(TEXT("inactive_run"));
	const FRow* Offers = Obj(A, TEXT("offers"));
	const FString Deliver = Str(A, TEXT("deliver"), Offers ? TEXT("claim") : TEXT("now"));
	const int64 Clock = ClockOf(C, *Run);
	if (!Id(Occurrence) || !Id(Slot) || !OptionalIds(A, {TEXT("once"), TEXT("phase"), TEXT("team"), TEXT("fallback")}) || !IdList(A, TEXT("recipients")) || !IdList(A, TEXT("contributors")) || !OptionalIntegers(A, {TEXT("cause")}, 0) ||
		(A.HasField(TEXT("ttl")) && !Positive(A, TEXT("ttl"))) || (Among != TEXT("standing") && Among != TEXT("present") && Among != TEXT("all") && Among != TEXT("extracted") && Among != TEXT("home")) || (Deliver != TEXT("now") && Deliver != TEXT("claim")) ||
		(A.HasField(TEXT("offers")) && (!Offers || Offers->Values.IsEmpty() || Offers->Values.Num() > 32 || A.HasField(TEXT("actions")) || Deliver == TEXT("now"))) ||
		(A.HasField(TEXT("fallback")) && (!Offers || !Offers->HasField(Str(A, TEXT("fallback"))))) || Clock > LastTick - Int(A, TEXT("ttl"))) return C.Fail(TEXT("invalid_award"));
	const auto Fits = [&](const FRow& From, const FString& Field, const FString& Path)
	{
		return CheckList(C, From, *Field, Path) && CheckNames(C, From.TryGetField(Field), {TEXT("player"), TEXT("participant"), TEXT("occurrence"), TEXT("slot"), TEXT("amount"), TEXT("choice")}, Path.IsEmpty() ? Field : Path + TEXT(".") + Field);
	};
	if (!Fits(A, TEXT("actions"), FString())) return false;
	if (Offers) for (const FString& Name : SortedKeys(*Offers)) if (!Id(Name) || !Fits(*Offers, Name, TEXT("offers"))) return Id(Name) ? false : C.Fail(TEXT("invalid_award"));
	const TArray<FString> Known = PartsOf(*C.Root, Part::Awards, Run.Key);
	if (Known.ContainsByPredicate([&](const FString& Key) { return Key.StartsWith(Occurrence + TEXT("/") + Slot + TEXT("/"), ESearchCase::CaseSensitive); })) return C.Fail(TEXT("already_awarded"));
	const int64 Cause = Int(A, TEXT("cause"), -1);
	const FString Phase = Str(A, TEXT("phase")), Team = Str(A, TEXT("team"));
	TArray<TPair<int64, FString>> Members;
	const bool bCarried = Str(*Run.Plan, TEXT("fallen")) == TEXT("home");
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run.Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
		// Home is whoever has gone there already, and whoever would be there if the run succeeded now.
		if (Among == TEXT("home") && !A.HasField(TEXT("recipients")) && Str(*P, TEXT("state")) != TEXT("extracted") && !(!Bool(*P, TEXT("final")) && (bCarried || Str(*P, TEXT("state")) == TEXT("standing")))) continue;
		const bool bNamed = Arr(A, TEXT("recipients")).ContainsByPredicate([&Key](const FValue& V) { return V->AsString() == Key; });
		// Whoever left the lobby was never part of the run.
		if (Spectates(*P) || GaveUp(*P) || (!Team.IsEmpty() && Str(*P, TEXT("team")) != Team)) { if (bNamed) return C.Fail(TEXT("ineligible_member")); continue; }
		if (A.HasField(TEXT("recipients")) ? !bNamed : (Among == TEXT("standing") && !Standing(*P)) || (Among == TEXT("present") && Bool(*P, TEXT("final"))) || (Among == TEXT("extracted") && Str(*P, TEXT("state")) != TEXT("extracted"))) continue;
		if (!Earned(*P, Occurrence, Phase, Cause)) { if (bNamed) return C.Fail(TEXT("ineligible_member")); continue; }
		// One character, one award, also with two admissions.
		const FString Player = Str(*P, TEXT("player"));
		if ((!Once.IsEmpty() && HasOnce(*C.Root, Player, Once)) || Members.ContainsByPredicate([&](const TPair<int64, FString>& Other) { return Str(*PartOf(*C.Root, Part::Members, Run.Key, Other.Value), TEXT("player")) == Player; })) continue;
		Members.Emplace(Int(*P, TEXT("admission")), Key);
	}
	if (A.HasField(TEXT("recipients")) && Once.IsEmpty() && Members.Num() != Arr(A, TEXT("recipients")).Num()) return C.Fail(TEXT("ineligible_member"));
	Members.Sort([](const TPair<int64, FString>& L, const TPair<int64, FString>& R) { return L.Key < R.Key; });
	TArray<FString> Who;
	for (const auto& Entry : Members) Who.Add(Entry.Value);
	TMap<FString, int64> Amounts;
	if (!Shares(C, A, StreamOf(Run, TEXT("award|") + Occurrence + TEXT("|") + Slot), Who, Amounts)) return false;
	if (Known.Num() + Who.Num() > MaxAwards) return C.Fail(TEXT("award_limit"));
	// Remember the occurrence even when nobody was eligible, so a repeated report cannot find somebody later.
	if (Who.IsEmpty())
	{
		auto Nobody = MakeShared<FRow>();
		Nobody->SetStringField(TEXT("run"), Run.Key);
		Nobody->SetStringField(TEXT("occurrence"), Occurrence);
		Nobody->SetStringField(TEXT("slot"), Slot);
		Nobody->SetStringField(TEXT("state"), TEXT("nobody"));
		Nobody->SetNumberField(TEXT("closed_at"), C.Now);
		PutPart(C, Part::Awards, Run.Key, AwardKey(Occurrence, Slot, FString()), Nobody);
	}
	TArray<FValue> Names;
	int64 Due = 0, Room = PaidNow;
	const int64 Cost = FMath::Max<int64>(1, CountSteps(A.TryGetField(TEXT("actions"))));
	for (const FString& Participant : Who)
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Participant);
		const FString Player = Str(*P, TEXT("player")), Key = AwardKey(Occurrence, Slot, Player);
		auto W = MakeShared<FRow>();
		W->SetStringField(TEXT("run"), Run.Key);
		W->SetStringField(TEXT("occurrence"), Occurrence);
		W->SetStringField(TEXT("slot"), Slot);
		W->SetStringField(TEXT("player"), Player);
		W->SetStringField(TEXT("participant"), Participant);
		W->SetStringField(TEXT("state"), TEXT("due"));
		W->SetNumberField(TEXT("at"), C.Now);
		if (Amounts.Contains(Participant)) W->SetNumberField(TEXT("amount"), Amounts.FindChecked(Participant));
		if (Arr(A, TEXT("contributors")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Participant; })) W->SetBoolField(TEXT("contributed"), true);
		if (Offers) W->SetObjectField(TEXT("offers"), Clone(*Offers));
		else W->SetArrayField(TEXT("actions"), Arr(A, TEXT("actions")));
		if (A.HasField(TEXT("fallback"))) W->SetStringField(TEXT("fallback"), Str(A, TEXT("fallback")));
		if (A.HasField(TEXT("ttl"))) W->SetNumberField(TEXT("until"), Clock + Int(A, TEXT("ttl")));
		if (!Once.IsEmpty()) W->SetStringField(TEXT("once"), Once);
		const bool bLater = Deliver == TEXT("now") && Names.Num() && Cost > Room;
		if (bLater) W->SetBoolField(TEXT("auto"), true);
		PutPart(C, Part::Awards, Run.Key, Key, W);
		if (!Once.IsEmpty()) Ensure(Table(C, TEXT("once")), Player).SetNumberField(Once, C.Now);
		Names.Add(Text(Participant));
		if (Deliver != TEXT("now") || bLater) { ++Due; continue; }
		Room -= Cost;
		// A full bag of one member must not cost the others their reward, or the phase its result.
		FString Refusal;
		if (C.Attempt([&] { return HandOver(C, Run.Key, Key, FString()); }, Refusal)) continue;
		if (PageFull(Refusal)) return C.Fail(Refusal);
		++Due;
		// Effects have to be settled first. The next wake hands this one over, nothing is wrong with it.
		if (IsNotNow(Refusal, true)) EditPart(C, Part::Awards, Run.Key, Key).SetBoolField(TEXT("auto"), true);
		else EditPart(C, Part::Awards, Run.Key, Key).SetStringField(TEXT("reason"), Refusal);
	}
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run.Key);
	Event->SetStringField(TEXT("occurrence"), Occurrence);
	Event->SetStringField(TEXT("slot"), Slot);
	Event->SetArrayField(TEXT("recipients"), Names);
	if (A.HasField(TEXT("contributors"))) Event->SetArrayField(TEXT("contributors"), Arr(A, TEXT("contributors")));
	Event->SetNumberField(TEXT("due"), Due);
	C.EmitOwned(TEXT("scenario_awarded"), Event);
	C.Output = MakeShared<FRow>();
	C.Output->SetArrayField(TEXT("recipients"), Names);
	C.Output->SetNumberField(TEXT("due"), Due);
	return C.Error.IsEmpty();
}

/** The one award that a command means. */
static FHeld AwardOf(FContext& C, const FRow& A, const FRun& Run, FString& Key)
{
	const FString Player = C.bResolvedIntent ? C.Issuer : Str(A, TEXT("player"), C.Issuer);
	Key = AwardKey(Str(A, TEXT("occurrence")), Str(A, TEXT("slot"), TEXT("main")), Player);
	const FHeld W = Run ? PartOf(*C.Root, Part::Awards, Run.Key, Key) : FHeld();
	return W && Str(*W, TEXT("state")) == TEXT("due") ? W : FHeld();
}

/** Hand over what is due, or refuse and leave it due. Players collect their own, the host also for others. */
static bool CollectAward(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	FString Key;
	const FHeld W = AwardOf(C, A, Run, Key);
	if (!W || !OptionalFields(A, EJson::Boolean, {TEXT("discard")}) || (C.bResolvedIntent && A.HasField(TEXT("player")) && Str(A, TEXT("player")) != C.Issuer)) return C.Fail(TEXT("claim_unavailable"));
	const FRow* Offers = Obj(*W, TEXT("offers"));
	const FString Choice = Str(A, TEXT("choice"));
	// The time to choose is over. What the author named for this case still belongs to the player.
	if (W->HasField(TEXT("until")) && ClockOf(C, *Run) >= Int(*W, TEXT("until")) && (Str(*W, TEXT("fallback")).IsEmpty() || Choice != Str(*W, TEXT("fallback")))) return C.Fail(TEXT("offer_expired"));
	if (Bool(A, TEXT("discard"))) Lapse(C, Run.Key, Key, TEXT("discarded"));
	else
	{
		if (Offers ? !Offers->HasField(Choice) : A.HasField(TEXT("choice"))) return C.Fail(TEXT("invalid_choice"));
		if (!HandOver(C, Run.Key, Key, Choice)) return false;
	}
	C.Output = MakeShared<FRow>();
	const FHeld Now = PartOf(*C.Root, Part::Awards, Run.Key, Key);
	for (const TCHAR* Field : {TEXT("run"), TEXT("occurrence"), TEXT("slot"), TEXT("state"), TEXT("choice"), TEXT("amount")}) if (Now->HasField(Field)) C.Output->SetField(Field, Now->TryGetField(Field));
	return C.Error.IsEmpty();
}

TSharedRef<FRow> AwardView(const FRow& W)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("occurrence"), TEXT("slot"), TEXT("state"), TEXT("amount"), TEXT("until"), TEXT("contributed"), TEXT("reason"), TEXT("choice")}) if (W.HasField(Field)) Row->SetField(Field, W.TryGetField(Field));
	if (const FRow* Offers = Obj(W, TEXT("offers")))
	{
		TArray<FValue> Names;
		for (const FString& Name : SortedKeys(*Offers)) Names.Add(Text(Name));
		Row->SetArrayField(TEXT("offers"), Names);
	}
	return Row;
}

void RegisterAwards()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_entitle"), &Entitle, TEXT("host run:id occurrence:id slot:id? epoch:int? authority:text? recipients:ids? among:standing|present|all|extracted|home? team:id? contributors:ids? cause:int? phase:id? once:id? share:each|split|draw? amount:count? winners:count? actions:steps? offers:object? fallback:id? ttl:count? deliver:now|claim? > recipients:ids due:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_collect"), &CollectAward, TEXT("run:id occurrence:id slot:id? choice:id? player:id? discard:bool? epoch:int? authority:text? > run:id occurrence:id slot:id state:id choice:id? amount:int?"));
}
}
