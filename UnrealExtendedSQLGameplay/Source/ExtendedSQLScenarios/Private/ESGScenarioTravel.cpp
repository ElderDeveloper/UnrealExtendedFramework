// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// The lobby, the way to the destination and the way out before a run begins.
namespace ESG::Scenarios
{
static bool Requote(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run || C.bResolvedIntent || !Run.Is(TEXT("forming")) || Int(A, TEXT("quote")) != Int(*Run, TEXT("quote")) || Int(A, TEXT("roster")) != Int(*Run, TEXT("roster")) ||
		!Positive(A, TEXT("quote")) || !OptionalFields(A, EJson::Array, {TEXT("admission")})) return C.Fail(TEXT("stale_quote"));
	if (!CheckList(C, A, TEXT("admission"))) return false;
	const int64 Quote = Int(*Run, TEXT("quote")) + 1;
	Edit(C, Run.Key).SetNumberField(TEXT("quote"), Quote);
	if (A.HasField(TEXT("admission"))) Ensure(Table(C, TEXT("plans")), Run.Key).SetArrayField(TEXT("admission"), Arr(A, TEXT("admission")));
	C.Output->SetNumberField(TEXT("quote"), Quote);
	return true;
}

static bool BeginTravel(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const int64 Elapsed = Int(A, TEXT("elapsed"), -1), Limit = Run ? Positive(*Run.Plan, TEXT("load_ms"), 30000) : 0;
	if (!Run || C.bResolvedIntent || !Id(Str(A, TEXT("destination"))) || Elapsed < 0 || !Limit || Elapsed > LastTick - Limit ||
		(Run.Plan->HasField(TEXT("destination")) && Str(A, TEXT("destination")) != Str(*Run.Plan, TEXT("destination")))) return C.Fail(TEXT("invalid_travel"));
	if (!CheckProviders(C, *Run.Plan, A)) return false;
	if (!Prepare(C, Run, A)) return false;
	FRow& Head = Edit(C, Run.Key);
	FRow& T = Ensure(Head, TEXT("travel"));
	T.SetNumberField(TEXT("generation"), Int(T, TEXT("generation")) + 1);
	T.SetNumberField(TEXT("elapsed"), Elapsed);
	T.SetNumberField(TEXT("due"), Elapsed + Limit);
	T.SetStringField(TEXT("destination"), Str(A, TEXT("destination")));
	Head.SetStringField(TEXT("state"), TEXT("preparing"));
	C.Output = Clone(T);
	C.Output->SetStringField(TEXT("run"), Run.Key);
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run.Key))
		if (!Bool(*PartOf(*C.Root, Part::Members, Run.Key, Key), TEXT("final"))) EditPart(C, Part::Members, Run.Key, Key).SetBoolField(TEXT("arriving"), true);
	C.Emit(TEXT("scenario_prepared"), *C.Output);
	return C.Error.IsEmpty();
}

static bool Arrive(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FRow* T = Run ? Obj(*Run, TEXT("travel")) : nullptr;
	const FString Key = Str(A, TEXT("participant"));
	const FHeld P = T ? PartOf(*C.Root, Part::Members, Run.Key, Key) : FHeld();
	const int64 Elapsed = Int(A, TEXT("elapsed"), -1);
	const bool bWaiting = Run && Run.Is(TEXT("preparing"));
	if (!P || (!bWaiting && !Run.Is(TEXT("active"))) || Str(*P, TEXT("player")) != C.Issuer || !Bool(*P, TEXT("connected")) || Bool(*P, TEXT("final")) || !Bool(*P, TEXT("arriving")) ||
		Int(*P, TEXT("connection"), 1) != Int(A, TEXT("connection")) || Str(*T, TEXT("destination")) != Str(A, TEXT("destination")) || Int(*T, TEXT("generation")) != Int(A, TEXT("generation")) ||
		Elapsed < Int(*T, TEXT("elapsed")) || (bWaiting && Elapsed >= Int(*T, TEXT("due"))) || (!bWaiting && !Bool(A, TEXT("safe")))) return C.Fail(TEXT("stale_arrival"));
	if (!bWaiting && Int(A, TEXT("sequence"), -1) <= Int(*Run, TEXT("sequence"))) return C.Fail(TEXT("unsafe_entry"));
	FRow& Row = EditPart(C, Part::Members, Run.Key, Key);
	Row.SetBoolField(TEXT("arriving"), false);
	if (!bWaiting) Row.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
	FRow& Way = Ensure(Edit(C, Run.Key), TEXT("travel"));
	Way.SetNumberField(TEXT("elapsed"), Elapsed);
	if (!bWaiting)
	{
		Bump(C, Run.Key, TEXT("roster"));
		if (Str(*Run, TEXT("leader")).IsEmpty()) Elect(C, Run.Key);
	}
	else if (!Way.HasField(TEXT("first")) && !Spectates(*P))
	{
		Way.SetNumberField(TEXT("first"), Elapsed);
		const int64 Grace = Int(*Run.Plan, TEXT("first_ms"));
		if (Grace > 0 && Grace < Int(Way, TEXT("due")) - Elapsed) Way.SetNumberField(TEXT("due"), Elapsed + Grace);
	}
	return true;
}

bool ReleaseSeat(FContext& C, const FString& Run, const FString& Key)
{
	const FHeld P = PartOf(*C.Root, Part::Members, Run, Key);
	const TArray<FValue> Work = Arr(*P, TEXT("release"));
	const FString Player = Str(*P, TEXT("player"));
	{
		FRow& Row = EditPart(C, Part::Members, Run, Key);
		Row.SetBoolField(TEXT("final"), true);
		Row.SetNumberField(TEXT("closed_at"), C.Now);
		Row.SetStringField(TEXT("state"), TEXT("cancelled"));
		for (const TCHAR* Field : {TEXT("release"), TEXT("hold_until"), TEXT("until"), TEXT("retry"), TEXT("arriving")}) Row.RemoveField(Field);
	}
	Bump(C, Run, TEXT("roster"));
	if (Str(*FindRun(*C.Root, Run), TEXT("leader")) == Key) Elect(C, Run);
	if (Work.IsEmpty()) return C.Error.IsEmpty();
	FString Refusal;
	if (C.Attempt([&] { return Perform(C, Run, Work, {{TEXT("participant"), Text(Key)}, {TEXT("player"), Text(Player)}}, Player); }, Refusal)) return true;
	if (PageFull(Refusal)) return C.Fail(Refusal);
	// A full bag of one player keeps nobody else waiting. The seat is free, and what it reserved is tried again later.
	// Effects that have to be settled first do not keep the seat either.
	FRow& Row = EditPart(C, Part::Members, Run, Key);
	Row.SetArrayField(TEXT("release"), Work);
	Row.SetBoolField(TEXT("release_due"), true);
	return C.Error.IsEmpty();
}

bool LobbyLeft(FContext& C, const FString& Run)
{
	const FRun R = FindRun(*C.Root, Run);
	if (!C.Error.IsEmpty() || !R || !R.Is(TEXT("forming"))) return C.Error.IsEmpty();
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run)) if (const FHeld P = PartOf(*C.Root, Part::Members, Run, Key); !Bool(*P, TEXT("final")) && !Spectates(*P)) return true;
	// An open lobby of the host says that it waits. Every other one was made by its members.
	if (Str(*R.Plan, TEXT("last_member")) == TEXT("wait")) return true;
	// The next wake gives it up, unless somebody has come back by then.
	Edit(C, Run).SetNumberField(TEXT("empty_at"), C.Now + Int(*R.Plan, TEXT("empty_ms")));
	return C.Error.IsEmpty();
}

static bool Depart(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("participant"));
	const FHeld P = Run ? PartOf(*C.Root, Part::Members, Run.Key, Key) : FHeld();
	// Somebody who is still loading while the others have begun can turn back too.
	const bool bBehind = P && Run.Is(TEXT("active")) && Bool(*P, TEXT("arriving"));
	if (!Run || (!Run.Is(TEXT("forming")) && !Run.Is(TEXT("preparing")) && !bBehind) || Int(A, TEXT("roster")) != Int(*Run, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	if (!P || Bool(*P, TEXT("final")) || (C.bResolvedIntent && Str(*P, TEXT("player")) != C.Issuer)) return C.Fail(TEXT("not_member"));
	if (bBehind) { Resolve(C, Run.Key, Key, TEXT("withdrawn")); CheckCrew(C, Run.Key); }
	else if (!ReleaseSeat(C, Run.Key, Key) || !LobbyLeft(C, Run.Key)) return false;
	if (!C.Error.IsEmpty()) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("roster"), Int(*FindRun(*C.Root, Run.Key), TEXT("roster")));
	return true;
}

void Close(FContext& C, const FString& Run)
{
	const FString Actor = ActorOf(C, Run);
	FRow& Head = Edit(C, Run);
	Head.SetStringField(TEXT("state"), TEXT("cancelling"));
	if (Head.HasField(TEXT("actor"))) return;
	Head.SetStringField(TEXT("actor"), Actor);
	Head.SetNumberField(TEXT("cancel_at"), C.Now);
}

bool CancelPage(FContext& C, const FString& Key, int32 Limit, FRow* Skipped)
{
	const FString Actor = Str(*FindRun(*C.Root, Key), TEXT("actor"), ActorOf(C, Key));
	int32 Left = Limit;
	for (const FString& Who : PartsOf(*C.Root, Part::Members, Key))
	{
		if (Bool(*PartOf(*C.Root, Part::Members, Key, Who), TEXT("final"))) continue;
		if (Left-- <= 0) return true;
		FString Refusal;
		if (C.Attempt([&] { return ReleaseSeat(C, Key, Who); }, Refusal)) continue;
		// A crowd leaves over several pages.
		return IsNotNow(Refusal, Left == Limit - 1) || C.Fail(Refusal);
	}
	const FRun Run = FindRun(*C.Root, Key);
	const TArray<FValue> Work = Arr(*Run.Plan, TEXT("compensation"));
	const TMap<FString, FValue> Names = {{TEXT("state"), Text(TEXT("cancelled"))}, {TEXT("success"), MakeShared<FJsonValueBoolean>(false)}};
	FString Refusal;
	if (!C.Attempt([&] { return Perform(C, Key, Work, Names, Actor) && TellProviders(C, Key, TEXT("on_end"), Names); }, Refusal))
	{
		// The seats of this page are free and paid back. The last steps get a page of their own, so that their refusal
		// takes nothing of it away again.
		if (!Skipped && Left < Limit) return true;
		if (!Skipped) return C.Fail(Refusal);
		for (const FValue& Step : Work)
		{
			if (C.Attempt([&] { return Perform(C, Key, {Step}, Names, Actor); }, Refusal)) continue;
			// Left out is only what can never succeed.
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			if (!Skipped->HasField(TEXT("compensation"))) Skipped->SetStringField(TEXT("compensation"), Refusal);
		}
		FRow Refused;
		if (!TellProviders(C, Key, TEXT("on_end"), Names, &Refused)) return false;
		for (const FString& Provider : SortedKeys(Refused))
		{
			if (const FString Why = Str(Refused, Provider); IsNotNow(Why, false)) return C.Fail(Why);
			Skipped->SetField(TEXT("provider_") + Provider, Refused.TryGetField(Provider));
		}
	}
	{
		FRow& Head = Edit(C, Key);
		Head.SetStringField(TEXT("state"), TEXT("cancelled"));
		Head.SetNumberField(TEXT("closed_at"), C.Now);
		for (const TCHAR* Field : {TEXT("retry"), TEXT("actor"), TEXT("cancel_at")}) Head.RemoveField(Field);
	}
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Key);
	Event->SetStringField(TEXT("state"), TEXT("cancelled"));
	if (Skipped && Skipped->Values.Num()) Event->SetObjectField(TEXT("skipped"), Clone(*Skipped));
	C.EmitOwned(TEXT("scenario_cancelled"), Event);
	return C.Error.IsEmpty();
}

bool BeginCancel(FContext& C, const FString& Run, int32 Limit, bool bSkip)
{
	auto Skipped = MakeShared<FRow>();
	Close(C, Run);
	if (!CancelPage(C, Run, Limit, bSkip ? &*Skipped : nullptr)) return false;
	C.Output = MakeShared<FRow>();
	if (Skipped->Values.Num()) C.Output->SetObjectField(TEXT("skipped"), Skipped);
	C.Output->SetStringField(TEXT("run"), Run);
	C.Output->SetStringField(TEXT("state"), Str(*FindRun(*C.Root, Run), TEXT("state")));
	return C.Error.IsEmpty();
}

static bool Cancel(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const int64 Limit = Positive(A, TEXT("limit"), 64, 128);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || (!Run.Is(TEXT("forming")) && !Run.Is(TEXT("preparing")) && !Run.Is(TEXT("cancelling")))) return C.Fail(TEXT("inactive_run"));
	if (!Limit || !OptionalFields(A, EJson::Boolean, {TEXT("skip")})) return C.Fail(TEXT("invalid_run"));
	return BeginCancel(C, Run.Key, int32(Limit), Bool(A, TEXT("skip")));
}

bool ReleaseTravel(FContext& C, const FRun& Run, const FRow& A, bool& bAborted)
{
	const FRow* T = Obj(*Run, TEXT("travel"));
	const int64 Elapsed = Int(A, TEXT("elapsed"), -1);
	if (!T || Elapsed < Int(*T, TEXT("elapsed")) || Int(A, TEXT("generation")) != Int(*T, TEXT("generation")) || Str(A, TEXT("destination")) != Str(*T, TEXT("destination"))) return C.Fail(TEXT("stale_arrival"));
	int32 Ready = 0, Waiting = 0;
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run.Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
		if (Bool(*P, TEXT("final")) || Spectates(*P)) continue;
		++(Standing(*P) ? Ready : Waiting);
	}
	if (!Bool(A, TEXT("abort")) && Waiting && Elapsed < Int(*T, TEXT("due"))) return C.Fail(TEXT("still_loading"));
	bAborted = Bool(A, TEXT("abort")) || Ready < Int(*Run, TEXT("quorum"));
	Ensure(Edit(C, Run.Key), TEXT("travel")).SetNumberField(TEXT("elapsed"), Elapsed);
	if (bAborted) return BeginCancel(C, Run.Key, 128, false);
	Elect(C, Run.Key);
	return true;
}

void RegisterTravel()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_requote"), &Requote, TEXT("host run:id quote:int roster:int epoch:int? authority:text? admission:steps? > quote:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_prepare"), &BeginTravel, TEXT("host run:id destination:id elapsed:int roster:int epoch:int? authority:text? quote:int? sequence:int? providers:object? > run:id destination:id generation:int elapsed:int due:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_arrive"), &Arrive, TEXT("run:id participant:id destination:id generation:int connection:int elapsed:int epoch:int? authority:text? safe:bool? sequence:int?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_depart"), &Depart, TEXT("run:id participant:id roster:int epoch:int? authority:text? > roster:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_cancel"), &Cancel, TEXT("host run:id epoch:int? authority:text? limit:count? skip:bool? > run:id state:id skipped:object?"));
}
}

bool ESG::ScenarioViewCurrent(const FJsonObject& Captured, const FJsonObject& Current)
{
	const auto* Before = Obj(Captured, TEXT("participant"));
	const auto* After = Obj(Current, TEXT("participant"));
	if (!Before || !After || !Bool(*After, TEXT("connected")) || !Id(Str(Current, TEXT("state"))) ||
		!Id(Str(*After, TEXT("run"))) || !Id(Str(*After, TEXT("participant"))) || !Id(Str(*After, TEXT("player"))) ||
		Int(*After, TEXT("life")) < 1 || Int(*After, TEXT("connection"), 1) < 1 || Current.Values.Num() != Captured.Values.Num()) return false;
	for (const TCHAR* Field : {TEXT("epoch"), TEXT("roster"), TEXT("inventory"), TEXT("objectives")})
		if (Int(Current, Field) < 1) return false;
	// A teammate can fall without advancing the roster. Quote and travel data
	// can also change without changing this participant's revisions.
	for (const auto& Pair : Captured.Values)
	{
		const auto* Value = Current.Values.Find(Pair.Key);
		if (!Value || !*Value || !Pair.Value || !Same(*Pair.Value, **Value)) return false;
	}
	return true;
}
