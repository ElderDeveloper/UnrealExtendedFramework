// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// What a player may know about runs, and what the host can look up.
namespace ESG::Scenarios
{
static bool ReadRun(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A, true);
	if (!Run) return C.Fail(TEXT("unknown_run"));
	const FHeld P = AdmissionOf(*C.Root, Run.Key, C.Issuer);
	if (!P || GaveUp(*P) || !Bool(*P, TEXT("connected")) || (!Run.Is(TEXT("closed")) && Bool(*P, TEXT("final")))) return C.Fail(TEXT("not_member"));
	const bool bActive = Run.Is(TEXT("active"));
	for (const TCHAR* Field : {TEXT("state"), TEXT("leader")}) C.Output->SetStringField(Field, Str(*Run, Field));
	for (const TCHAR* Field : {TEXT("roster"), TEXT("epoch"), TEXT("inventory"), TEXT("objectives")}) C.Output->SetNumberField(Field, Int(*Run, Field, 1));
	C.Output->SetBoolField(TEXT("success"), Bool(*Run, TEXT("success")));
	if (Run->HasField(TEXT("quote"))) C.Output->SetNumberField(TEXT("quote"), Int(*Run, TEXT("quote")));
	if (const FRow* T = Obj(*Run, TEXT("travel")); T && Bool(*P, TEXT("arriving"))) C.Output->SetObjectField(TEXT("travel"), Clone(*T));
	if (C.Operation == TEXT("scenario_active"))
	{
		C.Output->SetBoolField(TEXT("value"), bActive && !Bool(*P, TEXT("arriving")) && !Spectates(*P));
		return true;
	}
	if (C.Operation == TEXT("scenario_can_extract"))
	{
		C.Output->SetBoolField(TEXT("value"), bActive && Standing(*P) && Fresh(*Run, A) && ExitOpen(C, Run, A, &*C.Output) &&
			Int(*P, TEXT("life")) == Int(A, TEXT("life")) && Str(*P, TEXT("participant")) == Str(A, TEXT("participant")));
		return true;
	}
	C.Output->SetObjectField(TEXT("participant"), Shown(*P));
	if (Run->HasField(TEXT("authority")))
	{
		const FString Open = Projection(C);
		if (Open.IsEmpty()) return C.Fail(TEXT("stale_authority"));
		C.Output->SetStringField(TEXT("projection"), Open);
	}
	const FString Team = Str(*P, TEXT("team")), Own = Str(*P, TEXT("participant"));
	if (!bActive || Team.IsEmpty()) return true;
	FRow& Members = Ensure(*C.Output, TEXT("teammates"));
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run.Key))
		if (const FHeld Q = PartOf(*C.Root, Part::Members, Run.Key, Key); Key != Own && Str(*Q, TEXT("team")) == Team && !Bool(*Q, TEXT("final")) && Bool(*Q, TEXT("connected"))) Members.SetStringField(Key, Str(*Q, TEXT("state")));
	return true;
}

/** A phase as the players may see it. Sites, seeds and what follows stay with the host. */
static TSharedRef<FRow> ProgressOf(const FRow& F)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("phase"), TEXT("visit"), TEXT("state"), TEXT("scope"), TEXT("subject"), TEXT("required"), TEXT("deadline"), TEXT("expired")}) if (F.HasField(Field)) Row->SetField(Field, F.TryGetField(Field));
	FRow& Branches = Ensure(*Row, TEXT("branches"));
	if (const FRow* All = Obj(F, TEXT("branches")))
		for (const auto& Pair : All->Values)
		{
			auto Branch = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("state"), TEXT("attempt"), TEXT("limit")}) if (AsRow(Pair.Value)->HasField(Field)) Branch->SetField(Field, AsRow(Pair.Value)->TryGetField(Field));
			Branches.SetObjectField(Pair.Key, Branch);
		}
	return Row;
}

static TSharedRef<FRow> LotView(const FRow& L)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("asset"), TEXT("kind"), TEXT("count"), TEXT("state"), TEXT("owner"), TEXT("beneficiary"), TEXT("container"), TEXT("parent"), TEXT("slot")}) if (L.HasField(Field)) Row->SetField(Field, L.TryGetField(Field));
	return Row;
}
static bool LotIsOpen(const FRow& L)
{
	const FString State = Str(L, TEXT("state"));
	return State == TEXT("held") || State == TEXT("claimable") || State == TEXT("return_due");
}

/** The own run: roster, progress, what the player carries and what the way out gives. */
static bool RunView(FContext& C, const FRow& A)
{
	const FRun Run = FindRun(*C.Root, Str(A, TEXT("run")));
	const FHeld Me = Run ? AdmissionOf(*C.Root, Run.Key, C.Issuer) : FHeld();
	if (!Me) return C.Fail(TEXT("not_member"));
	const FString Own = Str(*Me, TEXT("participant")), Team = Str(*Me, TEXT("team"));
	for (const TCHAR* Field : {TEXT("state"), TEXT("epoch"), TEXT("start"), TEXT("end"), TEXT("success"), TEXT("destination")}) if (Run->HasField(Field)) C.Output->SetField(Field, Run->TryGetField(Field));
	for (const TCHAR* Field : {TEXT("definition"), TEXT("ruleset"), TEXT("difficulty")}) if (Run.Plan->HasTypedField<EJson::String>(Field)) C.Output->SetField(Field, Run.Plan->TryGetField(Field));
	C.Output->SetObjectField(TEXT("me"), Shown(*Me));
	FRow& Lots = Ensure(*C.Output, TEXT("lots"));
	for (const FString& Key : PartsOf(*C.Root, Part::Lots, Run.Key))
		if (const FHeld L = PartOf(*C.Root, Part::Lots, Run.Key, Key); LotIsOpen(*L) && (Str(*L, TEXT("owner")) == Own || Str(*L, TEXT("beneficiary"), Str(*L, TEXT("owner"))) == Own)) Lots.SetObjectField(Key, LotView(*L));
	FRow& Awards = Ensure(*C.Output, TEXT("awards"));
	for (const FString& Key : PartsOf(*C.Root, Part::Awards, Run.Key))
		if (const FHeld W = PartOf(*C.Root, Part::Awards, Run.Key, Key); Str(*W, TEXT("player")) == C.Issuer && Str(*W, TEXT("state")) == TEXT("due")) Awards.SetObjectField(Str(*W, TEXT("occurrence")) + TEXT("/") + Str(*W, TEXT("slot")), AwardView(*W));
	// Whoever is outside sees the own seat, claims and rewards. The rest belongs to those who are in the run.
	if (GaveUp(*Me) || !Bool(*Me, TEXT("connected")) || (Bool(*Me, TEXT("final")) && !Run.Is(TEXT("closed")))) return true;
	for (const TCHAR* Field : {TEXT("roster"), TEXT("inventory"), TEXT("objectives"), TEXT("leader"), TEXT("seats"), TEXT("quorum"), TEXT("quote"), TEXT("phase"), TEXT("paused_at"), TEXT("empty_at"), TEXT("through")}) if (Run->HasField(Field)) C.Output->SetField(Field, Run->TryGetField(Field));
	if (Run.Plan->HasField(TEXT("trial_ms")) && Run->HasField(TEXT("start"))) C.Output->SetNumberField(TEXT("trial_until"), Int(*Run, TEXT("start")) + Int(*Run.Plan, TEXT("trial_ms")));
	if (const FRow* T = Obj(*Run, TEXT("travel")); T && Bool(*Me, TEXT("arriving"))) C.Output->SetObjectField(TEXT("travel"), Clone(*T));
	if (const FRow* Ending = Obj(*Run, TEXT("ending"))) C.Output->SetStringField(TEXT("ending"), Str(*Ending, TEXT("reason")));
	const FString Roster = Str(*Run.Plan, TEXT("roster_visible"), TEXT("team")), Progress = Str(*Run.Plan, TEXT("progress_visible"), TEXT("team"));
	FRow& Members = Ensure(*C.Output, TEXT("members"));
	FRow& Teams = Ensure(*C.Output, TEXT("teams"));
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run.Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
		if (Bool(*P, TEXT("final")) && !Run.Is(TEXT("closed"))) continue;
		const FString Side = Str(*P, TEXT("team"));
		// How full a team is belongs to the roster as well.
		if (!Side.IsEmpty() && !Spectates(*P) && Roster != TEXT("self")) Teams.SetNumberField(Side, Int(Teams, Side) + 1);
		if (Key != Own && (Roster == TEXT("self") || (Roster == TEXT("team") && Side != Team))) continue;
		auto Row = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("player"), TEXT("role"), TEXT("team"), TEXT("state"), TEXT("connected"), TEXT("arriving"), TEXT("until")}) if (P->HasField(Field)) Row->SetField(Field, P->TryGetField(Field));
		if (Run.Is(TEXT("forming"))) Row->SetBoolField(TEXT("ready"), Int(*P, TEXT("ready")) == Int(*Run, TEXT("roster")) && Int(*P, TEXT("quote")) == Int(*Run, TEXT("quote")));
		Members.SetObjectField(Key, Row);
	}
	FRow& Forks = Ensure(*C.Output, TEXT("progress"));
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
	{
		const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key);
		if (F->HasField(TEXT("of"))) continue;
		if (Bool(*F, TEXT("each")))
		{
			// A phase in which every member or team does its own part. Everybody sees the own one.
			const FString Who = Str(*F, TEXT("scope")) == TEXT("team") ? Team : Own;
			const FHeld Copy = PartOf(*C.Root, Part::Forks, Run.Key, Key + TEXT("/") + Who);
			const FRow* Mine = Obj(*Obj(*F, TEXT("branches")), Who);
			if (!Mine && Progress != TEXT("all")) continue;
			auto Row = ProgressOf(Copy ? *Copy : *F);
			for (const TCHAR* Field : {TEXT("deadline"), TEXT("expired")}) if (F->HasField(Field)) Row->SetField(Field, F->TryGetField(Field));
			if (!Copy)
			{
				Row->RemoveField(TEXT("branches"));
				if (Mine) { Row->SetStringField(TEXT("subject"), Who); Row->SetField(TEXT("state"), Mine->TryGetField(TEXT("state"))); }
			}
			if (Progress == TEXT("all"))
				for (const auto& Pair : Obj(*F, TEXT("branches"))->Values) Ensure(*Row, TEXT("subjects")).SetField(Pair.Key, AsRow(Pair.Value)->TryGetField(TEXT("state")));
			Forks.SetObjectField(Key, Row);
			continue;
		}
		const FString Scope = Str(*F, TEXT("scope"), TEXT("shared")), Subject = Str(*F, TEXT("subject"));
		const bool bMine = Scope == TEXT("member") ? Subject == Own : Scope == TEXT("team") ? Subject == Team : Progress != TEXT("self");
		if (Progress == TEXT("all") || bMine) Forks.SetObjectField(Key, ProgressOf(*F));
	}
	if (Obj(*Run.Plan, TEXT("exit")))
	{
		auto Gate = MakeShared<FRow>(), Exit = MakeShared<FRow>();
		Gate->SetBoolField(TEXT("gate"), true);
		Exit->SetBoolField(TEXT("open"), ExitOpen(C, Run, *Gate, &*Exit));
		C.Output->SetObjectField(TEXT("exit"), Exit);
	}
	return true;
}

/** Every row of one kind in all runs. A view is asked after each commit, so it looks through a family only once. */
static void ForAll(const FRow& Root, const TCHAR* Kind, TFunctionRef<void(const FString& Run, const FString& Key, const FRow& Row)> Take)
{
	if (const FRow* Rows = Family(Root, Kind))
		for (const auto& Pair : Rows->Values)
		{
			FString Run, Key;
			if (const FRow* Row = AsRow(Pair.Value); Row && FString(*Pair.Key).Split(TEXT("/"), &Run, &Key)) Take(Run, Key, *Row);
		}
	if (const FRow* Runs = Family(Root, TEXT("runs")))
		for (const auto& Pair : Runs->Values)
			if (const FRow* Head = AsRow(Pair.Value); Head && Obj(*Head, TEXT("definition")))
				for (const FString& Key : PartsOf(Root, Kind, FString(*Pair.Key))) Take(FString(*Pair.Key), Key, *PartOf(Root, Kind, FString(*Pair.Key), Key));
}

/** Every run that the player has a seat in, and everything that still belongs to the player. */
static bool OwnRuns(FContext& C, const FRow&)
{
	for (const TCHAR* Name : {TEXT("runs"), TEXT("lots"), TEXT("awards"), TEXT("stakes"), TEXT("returns")}) Ensure(*C.Output, Name);
	TSet<FString> Own;
	ForAll(*C.Root, Part::Members, [&](const FString& Run, const FString& Key, const FRow& P)
	{
		if (Str(P, TEXT("player")) != C.Issuer) return;
		Own.Add(Run + TEXT("/") + Key);
		const FRun R = FindRun(*C.Root, Run);
		if (Bool(P, TEXT("final")) || !R || R.Is(TEXT("closed")) || R.Is(TEXT("cancelled"))) return;
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("state"), Str(*R, TEXT("state")));
		if (R.Plan->HasTypedField<EJson::String>(TEXT("definition"))) Row->SetField(TEXT("definition"), R.Plan->TryGetField(TEXT("definition")));
		for (const TCHAR* Field : {TEXT("participant"), TEXT("role"), TEXT("team"), TEXT("connected"), TEXT("until")}) if (P.HasField(Field)) Row->SetField(Field, P.TryGetField(Field));
		Ensure(*C.Output, TEXT("runs")).SetObjectField(Run, Row);
	});
	ForAll(*C.Root, Part::Lots, [&](const FString& Run, const FString& Key, const FRow& L)
	{
		const FString State = Str(L, TEXT("state")), Owner = Str(L, TEXT("owner"));
		const FString For = State == TEXT("claimable") ? Str(L, TEXT("beneficiary"), Owner) : State == TEXT("return_due") ? Owner : FString();
		if (!For.IsEmpty() && Own.Contains(Run + TEXT("/") + For)) Ensure(*C.Output, TEXT("lots")).SetObjectField(Run + TEXT("/") + Key, LotView(L));
	});
	ForAll(*C.Root, Part::Awards, [&](const FString& Run, const FString&, const FRow& W)
	{
		if (Str(W, TEXT("player")) == C.Issuer && Str(W, TEXT("state")) == TEXT("due"))
			Ensure(*C.Output, TEXT("awards")).SetObjectField(Run + TEXT("/") + Str(W, TEXT("occurrence")) + TEXT("/") + Str(W, TEXT("slot")), AwardView(W));
	});
	ForAll(*C.Root, Part::Returns, [&](const FString& Run, const FString& Key, const FRow& Home)
	{
		if (Key == C.Issuer && Bool(Home, TEXT("pending")) && !Forgotten(*C.Root, Run, C.Now)) Ensure(*C.Output, TEXT("returns")).SetObjectField(Run, Clone(Home));
	});
	if (const FRow* Stakes = Family(*C.Root, TEXT("stakes")))
		for (const auto& Pair : Stakes->Values)
			if (const FRow& S = *AsRow(Pair.Value); Str(S, TEXT("player")) == C.Issuer && Unpaid(S)) Ensure(*C.Output, TEXT("stakes")).SetObjectField(Pair.Key, StakeView(S));
	return true;
}

/** A member of the run who may look at its rounds and tables now, or the host. */
static bool MayLook(const FContext& C, const FRun& Run)
{
	const FHeld P = Run ? AdmissionOf(*C.Root, Run.Key, C.Issuer) : FHeld();
	return Run && (P ? !GaveUp(*P) && Bool(*P, TEXT("connected")) && (!Bool(*P, TEXT("final")) || Run.Is(TEXT("closed"))) : Trusted(C));
}

static bool RoundsView(FContext& C, const FRow& A)
{
	const FRun Run = FindRun(*C.Root, Str(A, TEXT("run")));
	if (!MayLook(C, Run)) return C.Fail(TEXT("not_member"));
	FRow& All = Ensure(*C.Output, TEXT("rounds"));
	for (const FString& Key : PartsOf(*C.Root, Part::Rounds, Run.Key))
	{
		const FHeld R = PartOf(*C.Root, Part::Rounds, Run.Key, Key);
		const FRow* Index = Obj(*R, TEXT("stakes"));
		auto Row = RoundView(*R);
		Row->RemoveField(TEXT("run"));
		if (const FRow* Stakes = Index ? Family(*C.Root, TEXT("stakes")) : nullptr)
			for (const auto& Pair : Index->Values)
				if (const FRow* S = Obj(*Stakes, FString(*Pair.Key)); S && Str(*S, TEXT("player")) == C.Issuer) Ensure(*Row, TEXT("own")).SetObjectField(FString(*Pair.Key), StakeView(*S));
		All.SetObjectField(Key, Row);
	}
	return true;
}

static bool BracketView(FContext& C, const FRow& A)
{
	const FRun Run = FindRun(*C.Root, Str(A, TEXT("run")));
	const FString Key = Str(A, TEXT("bracket"));
	if (!MayLook(C, Run)) return C.Fail(TEXT("not_member"));
	const FHeld B = PartOf(*C.Root, Part::Brackets, Run.Key, Key);
	if (!B) return C.Fail(TEXT("unknown_bracket"));
	for (const TCHAR* Field : {TEXT("state"), TEXT("kind"), TEXT("best_of"), TEXT("entrants"), TEXT("withdrawn"), TEXT("places")}) if (B->HasField(Field)) C.Output->SetField(Field, B->TryGetField(Field));
	C.Output->SetObjectField(TEXT("standings"), StandingsOf(*C.Root, Run.Key, Key));
	FRow& Matches = Ensure(*C.Output, TEXT("matches"));
	const FString Prefix = Key + TEXT("/");
	for (const FString& Name : PartsOf(*C.Root, Part::Matches, Run.Key)) if (Name.StartsWith(Prefix, ESearchCase::CaseSensitive)) Matches.SetObjectField(Name.RightChop(Prefix.Len()), MatchView(*PartOf(*C.Root, Part::Matches, Run.Key, Name)));
	return true;
}

/** Everything about one run for the host and its tools, or a short list of all runs. */
static bool InspectRun(FContext& C, const FRow& A)
{
	if (!Trusted(C)) return C.Fail(TEXT("private"));
	const auto Head = [](const FRow& R)
	{
		auto Row = Clone(R);
		for (const TCHAR* Field : {TEXT("authority"), TEXT("session"), TEXT("definition"), TEXT("party"), TEXT("forks"), TEXT("checkpoint"), TEXT("lots"), TEXT("falls"), TEXT("rounds"), TEXT("returns"), TEXT("holds")}) Row->RemoveField(Field);
		return Row;
	};
	if (!A.HasField(TEXT("run")))
	{
		FRow& All = Ensure(*C.Output, TEXT("runs"));
		if (const FRow* Runs = Family(*C.Root, TEXT("runs"))) for (const auto& Pair : Runs->Values) All.SetObjectField(Pair.Key, Head(*AsRow(Pair.Value)));
		// A tool that publishes a new version needs the present revision.
		FRow& Known = Ensure(*C.Output, TEXT("definitions"));
		if (const FRow* Definitions = Family(*C.Root, TEXT("definitions")))
			for (const auto& Pair : Definitions->Values)
			{
				FRow& Row = Ensure(Known, FString(*Pair.Key));
				Row.SetNumberField(TEXT("revision"), Int(*AsRow(Pair.Value), TEXT("revision")));
				Row.SetNumberField(TEXT("version"), Int(*AsRow(Pair.Value), TEXT("version"), 1));
			}
		return true;
	}
	const FRun Run = FindRun(*C.Root, Str(A, TEXT("run")));
	if (!Run) return C.Fail(TEXT("unknown_run"));
	C.Output = Head(*Run);
	C.Output->SetObjectField(TEXT("plan"), Clone(*Run.Plan));
	C.Output->SetBoolField(TEXT("claims"), Closing(*C.Root, Run.Key, C.Now));
	for (const TCHAR* Kind : {Part::Members, Part::Forks, Part::Lots, Part::Rounds, Part::Awards, Part::Brackets, Part::Matches, Part::Returns})
	{
		FRow& Rows = Ensure(*C.Output, Kind);
		for (const FString& Key : PartsOf(*C.Root, Kind, Run.Key)) Rows.SetObjectField(Key, Clone(*PartOf(*C.Root, Kind, Run.Key, Key)));
	}
	return true;
}

void RegisterViews()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_active"), &ReadRun, TEXT("ask run:id epoch:int? authority:text? > value:bool state:id roster:int epoch:int inventory:int objectives:int leader:text success:bool quote:int? travel:object?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_can_extract"), &ReadRun, TEXT("ask run:id participant:id life:int epoch:int? authority:text? gate:bool? roster:int? inventory:int? objectives:int? > value:bool completed:int? required:int? state:id roster:int epoch:int inventory:int objectives:int leader:text success:bool quote:int? travel:object?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_read"), &ReadRun, TEXT("ask run:id epoch:int? authority:text? > state:id roster:int epoch:int inventory:int objectives:int leader:text success:bool participant:object projection:id? teammates:object? quote:int? travel:object?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_run_view"), &RunView, TEXT("view run:id > state:id epoch:int me:object lots:object awards:object start:int? end:int? success:bool? destination:id? definition:id? ruleset:id? difficulty:id? roster:int? inventory:int? objectives:int? leader:text? seats:int? quorum:int? quote:int? phase:id? paused_at:int? empty_at:int? through:int? trial_until:int? travel:object? ending:id? members:object? teams:object? progress:object? exit:object?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_runs_view"), &OwnRuns, TEXT("view > runs:object lots:object awards:object stakes:object returns:object"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_rounds_view"), &RoundsView, TEXT("view run:id > rounds:object"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_bracket_view"), &BracketView, TEXT("view run:id bracket:id > state:id kind:id best_of:int entrants:ids withdrawn:ids? places:ids? standings:object matches:object"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_inspect"), &InspectRun, TEXT("host ask run:id? > run:id? state:id? epoch:int? runs:object? definitions:object? plan:object? claims:bool? members:object? forks:object? lots:object? rounds:object? awards:object? brackets:object? matches:object? returns:object?"));
}
}
