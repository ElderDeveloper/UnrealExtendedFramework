// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// What a definition says by itself, so that no code of the project has to do it: who proves a branch and how often, what
// lies there, rounds of the same phase, the meeting before the start, the lives of a member and how goods get home.
namespace ESG::Scenarios
{
const FRow* PhaseOf(const FRun& Run, const FRow& F)
{
	const FRow* Phases = Bool(F, TEXT("authored")) ? Obj(*Run.Plan, TEXT("phases")) : nullptr;
	return Phases ? Obj(*Phases, Str(F, TEXT("phase"))) : nullptr;
}

bool CheckAuthored(FContext& C, const FRow& Phase, const FRow* Teams, const FString& Path, bool bShared)
{
	const FRow* Branches = Obj(Phase, TEXT("branches"));
	auto Bad = [&](const FString& Place) { C.Where = Path + TEXT(".") + Place; return C.Fail(TEXT("invalid_phase")); };
	if (!OptionalFields(Phase, EJson::Object, {TEXT("crew"), TEXT("proofs"), TEXT("finds")})) return Bad(TEXT("proofs"));
	// A member or a team has branches of its own. Goods, proofs and rounds belong to a phase that all of them share.
	for (const TCHAR* Field : {TEXT("crew"), TEXT("proofs"), TEXT("finds"), TEXT("rounds"), TEXT("on_round"), TEXT("present")}) if (!bShared && Phase.HasField(Field)) return Bad(Field);
	if (!OptionalIntegers(Phase, {TEXT("present")}, 1, 64)) return Bad(TEXT("present"));
	if (!OptionalFields(Phase, EJson::Boolean, {TEXT("goes_home")})) return Bad(TEXT("goes_home"));
	if (!OptionalIntegers(Phase, {TEXT("rounds")}, 1, 128) || (Phase.HasField(TEXT("on_round")) && !Phase.HasField(TEXT("rounds")))) return Bad(TEXT("rounds"));
	if (!OptionalIntegers(Phase, {TEXT("enough")}, 1, 64) || (bShared && Phase.HasField(TEXT("enough")))) return Bad(TEXT("enough"));
	if (!CheckList(C, Phase, TEXT("on_round"), Path)) return false;
	if (!CheckNames(C, Phase.TryGetField(TEXT("on_round")), {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence"), TEXT("round"), TEXT("draw")}, Path + TEXT(".on_round"))) return false;
	if (const FRow* Crew = Obj(Phase, TEXT("crew")))
		for (const FString& Name : SortedKeys(*Crew))
		{
			if (!Branches->HasField(Name) || !Crew->HasTypedField<EJson::Array>(Name) || !IdList(*Crew, *Name)) return Bad(TEXT("crew.") + Name);
			for (const auto& Team : Arr(*Crew, *Name)) if (!Teams || !Teams->HasField(Team->AsString())) return Bad(TEXT("crew.") + Name);
		}
	if (const FRow* Proofs = Obj(Phase, TEXT("proofs")))
		for (const FString& Name : SortedKeys(*Proofs))
		{
			const FRow* Proof = Obj(*Proofs, Name);
			const auto Fits = [&](const FRow* One, const FString& Place)
			{
				if (!One || !OptionalIntegers(*One, {TEXT("count")}, 1, MAX_int32) || !OptionalFields(*One, EJson::Boolean, {TEXT("anyone")})) return Bad(Place);
				for (const auto& Pair : One->Values) if (FString(*Pair.Key) != TEXT("count") && FString(*Pair.Key) != TEXT("anyone") && !FString(*Pair.Key).StartsWith(TEXT("_"))) return Bad(Place + TEXT(".") + FString(*Pair.Key));
				return true;
			};
			if (!Branches->HasField(Name)) return Bad(TEXT("proofs.") + Name);
			// Several things at once, each with a name and a number of its own.
			const FRow* Parts = Proof ? Obj(*Proof, TEXT("parts")) : nullptr;
			if (!Parts) { if (!Fits(Proof, TEXT("proofs.") + Name)) return false; continue; }
			if (Proof->Values.Num() != 1 || Parts->Values.IsEmpty() || Parts->Values.Num() > 16) return Bad(TEXT("proofs.") + Name + TEXT(".parts"));
			for (const FString& Part : SortedKeys(*Parts)) if (!Id(Part) || !Fits(Obj(*Parts, Part), TEXT("proofs.") + Name + TEXT(".parts.") + Part)) return Id(Part) ? false : Bad(TEXT("proofs.") + Name + TEXT(".parts.") + Part);
		}
	if (const FRow* Finds = Obj(Phase, TEXT("finds")))
		for (const FString& Name : SortedKeys(*Finds))
		{
			const FRow* Find = Obj(*Finds, Name);
			if (!Find || !Branches->HasField(Name) || !Id(Str(*Find, TEXT("asset"))) || !Positive(*Find, TEXT("count"), 1) || Find->Values.Num() != 1 + int32(Find->HasField(TEXT("count")))) return Bad(TEXT("finds.") + Name);
		}
	return true;
}

/** Whether a member goes to this branch. Without a crew everybody does. */
static bool Goes(const FRow& Phase, const FString& Branch, const FRow& P)
{
	const FRow* Crew = Obj(Phase, TEXT("crew"));
	const FString Team = Str(P, TEXT("team"));
	return !Crew || !Crew->HasField(Branch) || Arr(*Crew, *Branch).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Team; });
}

bool FindGoods(FContext& C, const FString& Key, const FString& ForkId, const FString& Branch, const FString& Participant)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const FRow* Phase = PhaseOf(Run, *F);
	const FRow* Finds = Phase ? Obj(*Phase, TEXT("finds")) : nullptr;
	const FRow* Find = Finds ? Obj(*Finds, Branch) : nullptr;
	if (!Find) return true;
	// Whoever has proved it carries it, or the first of its crew who stands.
	FString Who;
	int64 First = MAX_int64;
	for (const FString& Other : PartsOf(*C.Root, Part::Members, Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Key, Other);
		if (!Standing(*P) || !Goes(*Phase, Branch, *P)) continue;
		if (Other == Participant) { Who = Other; break; }
		if (const int64 Order = Int(*P, TEXT("admission")); Order < First) { First = Order; Who = Other; }
	}
	if (Who.IsEmpty()) return true;
	const int64 Round = Int(*F, TEXT("round"), 1);
	const FString Lot = Named(ForkId + TEXT("_") + Branch + (Round > 1 ? TEXT("_") + LexToString(Round) : FString()));
	auto Step = MakeShared<FRow>();
	Step->SetStringField(TEXT("do"), TEXT("scenario_lot"));
	Step->SetStringField(TEXT("run"), Key);
	Step->SetStringField(TEXT("lot"), Lot);
	Step->SetStringField(TEXT("participant"), Who);
	Step->SetStringField(TEXT("asset"), Str(*Find, TEXT("asset")));
	Step->SetNumberField(TEXT("count"), Int(*Find, TEXT("count"), 1));
	return Perform(C, Key, {MakeShared<FJsonValueObject>(Step)}, {}, ActorOf(C, Key));
}

/** The steps of a round, with its number and with a name that no other round of the run has. */
bool BeginRound(FContext& C, const FString& Key, const FString& ForkId)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const FRow* Phase = F ? PhaseOf(Run, *F) : nullptr;
	if (!Phase || Arr(*Phase, TEXT("on_round")).IsEmpty()) return C.Error.IsEmpty();
	const int64 Round = Int(*F, TEXT("round"), 1);
	const FString Draw = Named(ForkId + TEXT("_") + LexToString(Round));
	return Perform(C, Key, Arr(*Phase, TEXT("on_round")), {{TEXT("fork"), Text(ForkId)}, {TEXT("phase"), F->TryGetField(TEXT("phase"))}, {TEXT("visit"), F->TryGetField(TEXT("visit"))},
		{TEXT("sequence"), Number(Int(*F, TEXT("start")))}, {TEXT("round"), Number(Round)}, {TEXT("draw"), Text(Draw)}}, ActorOf(C, Key));
}

bool NextRound(FContext& C, const FString& Key, const FString& ForkId, int64 Cause)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FRow* Phase = PhaseOf(Run, *PartOf(*C.Root, Part::Forks, Key, ForkId));
	{
		FRow& F = EditPart(C, Part::Forks, Key, ForkId);
		F.SetNumberField(TEXT("round"), Int(F, TEXT("round"), 1) + 1);
		F.SetNumberField(TEXT("revision"), Int(F, TEXT("revision"), 1) + 1);
		// What belongs to the last round cannot count for this one any more.
		F.SetNumberField(TEXT("start"), FMath::Max(Int(F, TEXT("start")), Cause));
		if (Phase->HasField(TEXT("duration"))) F.SetNumberField(TEXT("deadline"), ClockOf(C, *Run) + Int(*Phase, TEXT("duration")));
		for (const TCHAR* Field : {TEXT("through"), TEXT("timed_out"), TEXT("waits"), TEXT("retry")}) F.RemoveField(Field);
		FRow& All = Ensure(F, TEXT("branches"));
		for (const FString& Name : SortedKeys(All))
		{
			FRow& B = Ensure(All, Name);
			B.SetNumberField(TEXT("attempt"), 1);
			B.SetStringField(TEXT("state"), TEXT("open"));
			for (const TCHAR* Field : {TEXT("seen"), TEXT("parts")}) B.RemoveField(Field);
		}
	}
	Bump(C, Key, TEXT("objectives"));
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Key);
	Event->SetStringField(TEXT("fork"), ForkId);
	for (const TCHAR* Field : {TEXT("phase"), TEXT("visit"), TEXT("round"), TEXT("deadline")}) if (F->HasField(Field)) Event->SetField(Field, F->TryGetField(Field));
	C.EmitOwned(TEXT("phase_round"), Event);
	return BeginRound(C, Key, ForkId);
}

TArray<FString> LotsOf(const FContext& C, const FString& Run, const FString& Participant)
{
	TArray<FString> Out;
	for (const FString& Key : PartsOf(*C.Root, Part::Lots, Run))
		if (const FHeld L = PartOf(*C.Root, Part::Lots, Run, Key); Str(*L, TEXT("state")) == TEXT("held") && Str(*L, TEXT("owner")) == Participant) Out.Add(Key);
	return Out;
}

void Spare(FContext& C, const FString& Run, const TArray<FString>& Lots)
{
	const FString Loses = Str(*FindRun(*C.Root, Run).Plan, TEXT("loses"), TEXT("all"));
	if (Loses == TEXT("all")) return;
	for (const FString& Key : Lots)
	{
		const FHeld L = PartOf(*C.Root, Part::Lots, Run, Key);
		if (!L || Str(*L, TEXT("state")) != TEXT("forfeited")) continue;
		// Half of an odd number is less for the one who has lost.
		const int64 Kept = Loses == TEXT("none") ? Int(*L, TEXT("count")) : Int(*L, TEXT("count")) / 2;
		if (!Kept) continue;
		FRow& Row = EditPart(C, Part::Lots, Run, Key);
		Row.SetStringField(TEXT("state"), TEXT("claimable"));
		Row.SetNumberField(TEXT("count"), Kept);
		Row.RemoveField(TEXT("closed_at"));
	}
}

void HandOver(FContext& C, const FString& Key)
{
	const FRun Run = FindRun(*C.Root, Key);
	if (!Run || !C.Error.IsEmpty() || Arr(*Run.Plan, TEXT("hand_over")).IsEmpty()) return;
	const auto Answer = C.Output;
	for (const FString& Lot : PartsOf(*C.Root, Part::Lots, Key))
	{
		const FHeld L = PartOf(*C.Root, Part::Lots, Key, Lot);
		if (Str(*L, TEXT("state")) != TEXT("claimable")) continue;
		const FHeld P = PartOf(*C.Root, Part::Members, Key, Str(*L, TEXT("beneficiary"), Str(*L, TEXT("owner"))));
		if (!P) continue;
		auto Step = MakeShared<FRow>();
		Step->SetStringField(TEXT("do"), TEXT("scenario_claim_lot"));
		Step->SetStringField(TEXT("run"), Key);
		Step->SetStringField(TEXT("lot"), Lot);
		FString Refusal;
		C.Attempt([&] { return Perform(C, Key, {MakeShared<FJsonValueObject>(Step)}, {}, Str(*P, TEXT("player"))); }, Refusal);
	}
	C.Output = Answer;
}

bool Gather(FContext& C, const FString& Key)
{
	const FRun Run = FindRun(*C.Root, Key);
	if (!Run || !Run.Is(TEXT("forming"))) return true;
	Edit(C, Key).RemoveField(TEXT("gather_until"));
	// Whoever has agreed once is ready, also when somebody else has joined since.
	TArray<FString> Crew, Late;
	for (const FString& Who : PartsOf(*C.Root, Part::Members, Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Key, Who);
		if (!Bool(*P, TEXT("final")) && !Spectates(*P)) (Standing(*P) && P->HasField(TEXT("ready")) ? Crew : Late).Add(Who);
	}
	if (Crew.Num() < Int(*Run, TEXT("quorum")))
	{
		// The definition may have a way for those who have come.
		if (Crew.IsEmpty() || !Obj(*Run.Plan, TEXT("too_few"))) return BeginCancel(C, Key, 128, false);
		Edit(C, Key).SetNumberField(TEXT("quorum"), Crew.Num());
		Edit(C, Key).SetBoolField(TEXT("too_few"), true);
	}
	for (const FString& Who : Late) if (!ReleaseSeat(C, Key, Who)) return false;
	const int64 Roster = Int(*FindRun(*C.Root, Key), TEXT("roster"));
	for (const FString& Who : Crew)
	{
		FRow& P = EditPart(C, Part::Members, Key, Who);
		P.SetNumberField(TEXT("ready"), Roster);
		P.SetNumberField(TEXT("quote"), Int(*Run, TEXT("quote")));
	}
	auto Step = MakeShared<FRow>();
	Step->SetStringField(TEXT("do"), TEXT("scenario_start"));
	Step->SetStringField(TEXT("run"), Key);
	Step->SetNumberField(TEXT("roster"), Roster);
	if (Run->HasField(TEXT("quote"))) Step->SetField(TEXT("quote"), Run->TryGetField(TEXT("quote")));
	return Perform(C, Key, {MakeShared<FJsonValueObject>(Step)}, {}, ActorOf(C, Key));
}

/** Something happened that proves a branch of every run with this definition in which the player takes part. */
static bool Prove(FContext& C, const FRow& A)
{
	const FString Definition = Str(A, TEXT("definition")), Name = Str(A, TEXT("phase")), Branch = Str(A, TEXT("branch")), Part_ = Str(A, TEXT("part"));
	const int64 Amount = Int(A, TEXT("amount"), 1);
	// What the world does by itself, such as a bell at noon, happens to every crew.
	const bool bWon = Bool(A, TEXT("success"), true), bWorld = C.Issuer == TEXT("world");
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (Amount < 0) return C.Fail(TEXT("invalid_evidence"));
	int64 Count = 0;
	TArray<FString> Runs;
	if (const FRow* Rows = Family(*C.Root, TEXT("runs"))) Runs = SortedKeys(*Rows);
	for (const FString& Key : Runs)
	{
		const FRun Run = FindRun(*C.Root, Key);
		if (!Run || !Run.Is(TEXT("active")) || Run->HasField(TEXT("paused_at")) || Run->HasField(TEXT("ending")) || Str(*Run.Plan, TEXT("definition")) != Definition) continue;
		for (const FString& ForkId : PartsOf(*C.Root, Part::Forks, Key))
		{
			const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
			const FRow* Phase = F && Str(*F, TEXT("state")) == TEXT("open") && Str(*F, TEXT("phase")) == Name ? PhaseOf(Run, *PartOf(*C.Root, Part::Forks, Key, Str(*F, TEXT("of"), ForkId))) : nullptr;
			// In a phase of every member each of them has a copy, and nobody proves that of another one.
			const FString Own = Phase && Str(*F, TEXT("scope")) == TEXT("member") ? Str(*F, TEXT("subject")) : FString();
			const FRow* Proofs = Phase ? Obj(*Phase, TEXT("proofs")) : nullptr;
			const FRow* Whole = Proofs ? Obj(*Proofs, Branch) : nullptr;
			const FRow* Parts = Whole ? Obj(*Whole, TEXT("parts")) : nullptr;
			const FRow* Proof = Parts ? Obj(*Parts, Part_) : Part_.IsEmpty() ? Whole : nullptr;
			const FRow* B = F && Obj(*F, TEXT("branches")) ? Obj(*Obj(*F, TEXT("branches")), Branch) : nullptr;
			if ((!Proof && Own.IsEmpty()) || !B || Str(*B, TEXT("state")) != TEXT("open")) continue;
			FString Who;
			for (const FString& Other : PartsOf(*C.Root, Part::Members, Key))
				if (const FHeld P = PartOf(*C.Root, Part::Members, Key, Other); Str(*P, TEXT("player")) == C.Issuer && Standing(*P) && Goes(*Phase, Branch, *P) && (Own.IsEmpty() || Own == Other)) Who = Other;
			if (Who.IsEmpty() && !(Proof && (bWorld || Bool(*Proof, TEXT("anyone"))))) continue;
			++Count;
			if (Proof && bWon)
			{
				const FRow* Known = Parts ? Obj(*B, TEXT("parts")) : B;
				const FString Field = Parts ? Part_ : FString(TEXT("seen"));
				const int64 Seen = (Known ? Int(*Known, Field) : 0) + Amount;
				bool bWhole = Seen >= Int(*Proof, TEXT("count"), 1);
				if (Parts) for (const auto& Pair : Parts->Values) bWhole &= FString(*Pair.Key) == Part_ || (Known && Int(*Known, FString(*Pair.Key)) >= Int(*AsRow(Pair.Value), TEXT("count"), 1));
				if (!bWhole)
				{
					FRow& Row = Ensure(Ensure(EditPart(C, Part::Forks, Key, ForkId), TEXT("branches")), Branch);
					(Parts ? Ensure(Row, TEXT("parts")) : Row).SetNumberField(Field, Seen);
					Bump(C, Key, TEXT("objectives"));
					break;
				}
			}
			auto Step = MakeShared<FRow>();
			Step->SetStringField(TEXT("do"), TEXT("scenario_evidence"));
			Step->SetStringField(TEXT("run"), Key);
			Step->SetStringField(TEXT("fork"), Str(*F, TEXT("of"), ForkId));
			Step->SetStringField(TEXT("branch"), Branch);
			Step->SetNumberField(TEXT("attempt"), Int(*B, TEXT("attempt"), 1));
			Step->SetNumberField(TEXT("cause"), 1 + FMath::Max3(Int(*F, TEXT("start")), Int(*F, TEXT("last_cause")), Int(*B, TEXT("cause"))));
			Step->SetBoolField(TEXT("success"), bWon);
			if (!Who.IsEmpty()) Step->SetStringField(TEXT("participant"), Who);
			if (!Perform(C, Key, {MakeShared<FJsonValueObject>(Step)})) return false;
			break;
		}
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Count);
	return C.Error.IsEmpty();
}

void RegisterAuthored()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_prove"), &Prove, TEXT("host definition:id phase:id branch:id part:id? amount:int? success:bool? > count:int"));
}
}
