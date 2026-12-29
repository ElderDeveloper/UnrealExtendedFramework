// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// Rounds with stakes: money is reserved, locked at the cutoff and settled or given back exactly once.
namespace ESG::Scenarios
{
static constexpr int32 MaxRounds = 256;

static FString DrawKey(const FString& Round, int64 Attempt)
{
	return Attempt == 1 ? Round : Round + TEXT("/") + LexToString(Attempt);
}

/** The round and attempt that a command or a stake names. */
static FHeld DrawOf(const FContext& C, const FString& Run, const FRow& A, FString* Key = nullptr)
{
	const FString Round = Str(A, TEXT("round"));
	const int64 Attempt = Positive(A, TEXT("attempt"), 1, 64);
	if (!Id(Round) || !Attempt) return {};
	const FString Name = DrawKey(Round, Attempt);
	if (Key) *Key = Name;
	return PartOf(*C.Root, Part::Rounds, Run, Name);
}

static int64 Revision(const FRow& R) { return Int(R, TEXT("revision"), 1); }
static bool Current(const FRow& R, const FRow& A) { return !A.HasField(TEXT("revision")) || Revision(R) == Int(A, TEXT("revision")); }

/** What a member may know about a round. Everything else, such as who staked what, is left out. */
TSharedRef<FRow> RoundView(const FRow& R)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("round"), TEXT("attempt"), TEXT("state"), TEXT("cutoff"), TEXT("asset"), TEXT("limit"), TEXT("per_member"), TEXT("sponsor"), TEXT("fee_bps"), TEXT("revision"),
		TEXT("winner"), TEXT("winners"), TEXT("total"), TEXT("claims"), TEXT("fee"), TEXT("retained"), TEXT("sponsor_refund"), TEXT("late_refunds")})
		if (R.HasField(Field)) Row->SetField(Field, R.TryGetField(Field));
	const FRow* Stakes = Obj(R, TEXT("stakes"));
	Row->SetNumberField(TEXT("count"), Stakes ? Stakes->Values.Num() : 0);
	return Row;
}

static bool OpenRound(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FRun Run = RunOf(C, A);
	const FString Round = Str(A, TEXT("round"));
	const int64 Attempt = Positive(A, TEXT("attempt"), 1, 64), Limit = Positive(A, TEXT("limit"), 64, 128), PerMember = Positive(A, TEXT("per_member"), Limit, Limit), Sponsor = Int(A, TEXT("sponsor"));
	if (!Run || !Run.Is(TEXT("active")) || !Id(Round) || !Id(Str(A, TEXT("asset"))) || !Attempt || !Limit || !PerMember || A.HasField(TEXT("cutoff")) == A.HasField(TEXT("closes")) || Int(A, TEXT("cutoff"), C.Now + Int(A, TEXT("closes"))) <= C.Now ||
		!OptionalIntegers(A, {TEXT("fee_bps")}, 0, 10000) || !OptionalIntegers(A, {TEXT("sponsor")}, 0, 1000000) || !IdList(A, TEXT("entrants")) ||
		(Sponsor > 0) != A.HasField(TEXT("funding")) || (Sponsor && Arr(A, TEXT("funding")).IsEmpty())) return C.Fail(TEXT("invalid_round"));
	if (!CheckList(C, A, TEXT("funding"))) return false;
	const FString Key = DrawKey(Round, Attempt);
	const FHeld Previous = Attempt > 1 ? PartOf(*C.Root, Part::Rounds, Run.Key, DrawKey(Round, Attempt - 1)) : FHeld();
	const TArray<FString> All = PartsOf(*C.Root, Part::Rounds, Run.Key);
	if (All.Contains(Key) || All.Num() >= MaxRounds || (Attempt > 1 && (!Previous || Str(*Previous, TEXT("state")) != TEXT("void")))) return C.Fail(TEXT("round_conflict"));
	auto R = MakeShared<FRow>();
	R->SetStringField(TEXT("run"), Run.Key);
	R->SetStringField(TEXT("round"), Round);
	R->SetNumberField(TEXT("attempt"), Attempt);
	R->SetStringField(TEXT("state"), TEXT("open"));
	// During a pause the clock of the run stands. What is left until the cutoff begins to run when it goes on.
	R->SetNumberField(TEXT("cutoff"), Int(A, TEXT("cutoff"), C.Now + Int(A, TEXT("closes"))) - (C.Now - ClockOf(C, *Run)));
	R->SetStringField(TEXT("asset"), Str(A, TEXT("asset")));
	R->SetNumberField(TEXT("limit"), Limit);
	R->SetNumberField(TEXT("per_member"), PerMember);
	R->SetNumberField(TEXT("sponsor"), Sponsor);
	R->SetNumberField(TEXT("fee_bps"), Int(A, TEXT("fee_bps")));
	R->SetNumberField(TEXT("revision"), 1);
	FRow& Entrants = Ensure(*R, TEXT("entrants"));
	for (const FString& Who : PartsOf(*C.Root, Part::Members, Run.Key))
		if (Standing(*PartOf(*C.Root, Part::Members, Run.Key, Who)) && (!A.HasField(TEXT("entrants")) || Arr(A, TEXT("entrants")).ContainsByPredicate([&Who](const FValue& V) { return V->AsString() == Who; }))) Entrants.SetNumberField(Who, 0);
	if (!Entrants.Values.Num() || (A.HasField(TEXT("entrants")) && Entrants.Values.Num() != Arr(A, TEXT("entrants")).Num())) return C.Fail(TEXT("no_entrants"));
	C.Output = RoundView(*R);
	const auto Answer = C.Output;
	PutPart(C, Part::Rounds, Run.Key, Key, R);
	if (Sponsor && !Perform(C, Run.Key, Arr(A, TEXT("funding")))) return false;
	C.Output = Answer;
	return true;
}

// The Rules outbox owns dispatch attempts. Store the operation key beside the
// original stake, including for payouts whose recipient is currently offline.
static bool Queue(FContext& C, const FRow& A, const FRun& Run, FRow& S, bool bCredit)
{
	if (!Run->HasField(TEXT("authority"))) return C.Fail(TEXT("authority_required"));
	const FString Key = bCredit ? Str(A, TEXT("delivery")) : Str(S, TEXT("debit"));
	const TCHAR* Direction = bCredit ? TEXT("credit") : TEXT("charge");
	if (!Id(Key) || !Id(Str(A, TEXT("provider"))) || !Positive(A, TEXT("version")) || S.HasField(Direction)) return C.Fail(TEXT("invalid_delivery"));
	auto Payload = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("stake"), TEXT("run"), TEXT("round"), TEXT("participant"), TEXT("player"), TEXT("asset"), TEXT("debit")}) Payload->SetStringField(Field, Str(S, Field));
	Payload->SetNumberField(TEXT("draw"), Int(S, TEXT("attempt"), 1));
	Payload->SetNumberField(TEXT("amount"), Int(S, bCredit ? TEXT("claim") : TEXT("amount")));
	Payload->SetStringField(TEXT("direction"), Direction);
	FRow Request;
	Request.SetStringField(TEXT("delivery"), Key);
	Request.SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
	Request.SetNumberField(TEXT("version"), Int(A, TEXT("version")));
	Request.SetObjectField(TEXT("payload"), Payload);
	if (!C.Run(TEXT("rule_enqueue"), Request)) return false;
	FRow& Link = Ensure(S, Direction);
	Link.SetStringField(TEXT("delivery"), Key);
	Link.SetStringField(TEXT("authority"), Str(*Run, TEXT("authority")));
	Link.SetNumberField(TEXT("epoch"), Int(*Run, TEXT("epoch")));
	return true;
}

/** What a stake says to its owner and to the host. The links to a delivery name the writer and stay inside. */
TSharedRef<FRow> StakeView(const FRow& S)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("stake"), TEXT("run"), TEXT("round"), TEXT("attempt"), TEXT("participant"), TEXT("player"), TEXT("choice"), TEXT("asset"), TEXT("debit"), TEXT("state"), TEXT("amount"), TEXT("confirmed"), TEXT("claim"), TEXT("disposition"), TEXT("delivered")})
		if (S.HasField(Field)) Row->SetField(Field, S.TryGetField(Field));
	return Row;
}

static void Keep(FContext& C, const TSharedRef<FRow>& S)
{
	// A stake without anything open can leave the world some time later.
	if (Unpaid(*S)) S->RemoveField(TEXT("closed_at"));
	else if (!S->HasField(TEXT("closed_at"))) S->SetNumberField(TEXT("closed_at"), C.Now);
	Table(C, TEXT("stakes")).SetObjectField(Str(*S, TEXT("stake")), S);
}

bool Unpaid(const FRow& S)
{
	const FString State = Str(S, TEXT("state"));
	return State == TEXT("pending") || State == TEXT("cancel_pending") || State == TEXT("held") || (Int(S, TEXT("claim")) > 0 && !Bool(S, TEXT("delivered")));
}

static bool Stake(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	FString Round;
	const FHeld R = Run ? DrawOf(C, Run.Key, A, &Round) : FHeld();
	const FString Key = Str(A, TEXT("stake")), Debit = Str(A, TEXT("debit")), Who = Str(A, TEXT("participant"));
	const int64 Amount = Positive(A, TEXT("amount"), 0, 1000000);
	const bool bRemote = A.HasField(TEXT("provider")) || A.HasField(TEXT("version"));
	if (!R || !Run.Is(TEXT("active")) || !Id(Key) || !Id(Debit) || !Amount || !Id(Str(A, TEXT("choice"))) || (bRemote && A.HasField(TEXT("payment"))) ||
		(A.HasField(TEXT("asset")) && Str(A, TEXT("asset")) != Str(*R, TEXT("asset")))) return C.Fail(TEXT("invalid_stake"));
	if (!Current(*R, A)) return C.Fail(TEXT("stale_round"));
	const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Who);
	const FRow* Entrants = Obj(*R, TEXT("entrants"));
	if (!P || Str(*P, TEXT("player")) != C.Issuer || !Standing(*P) || (Entrants && !Entrants->HasField(Who))) return C.Fail(TEXT("ineligible_member"));
	if (C.bResolvedIntent && (!A.HasField(TEXT("revision")) || Int(A, TEXT("roster")) != Int(*Run, TEXT("roster")) || Int(A, TEXT("connection")) != Int(*P, TEXT("connection"), 1) || Int(A, TEXT("life")) != Int(*P, TEXT("life")))) return C.Fail(TEXT("stale_connection"));
	if (Run->HasField(TEXT("paused_at"))) return C.Fail(TEXT("run_paused"));
	if (Str(*R, TEXT("state")) != TEXT("open") || C.Now >= Int(*R, TEXT("cutoff"))) return C.Fail(TEXT("round_closed"));
	const FRow* Index = Obj(*R, TEXT("stakes"));
	const FRow* Stakes = Family(*C.Root, TEXT("stakes"));
	const FRow* Payments = Family(*C.Root, TEXT("payments"));
	if ((Stakes && Stakes->HasField(Key)) || (Payments && Payments->HasField(Debit)) || (Index && Index->Values.Num() >= Int(*R, TEXT("limit")))) return C.Fail(TEXT("stake_conflict"));
	const int64 Count = Entrants ? Int(*Entrants, Who) : 0;
	if (Entrants && Count >= Int(*R, TEXT("per_member"))) return C.Fail(TEXT("stake_limit"));
	if (A.HasField(TEXT("payment")) && Arr(A, TEXT("payment")).IsEmpty()) return C.Fail(TEXT("missing_payment"));
	if (!CheckList(C, A, TEXT("payment"))) return false;
	{
		FRow& Row = EditPart(C, Part::Rounds, Run.Key, Round);
		if (Entrants) Ensure(Row, TEXT("entrants")).SetNumberField(Who, Count + 1);
		Ensure(Row, TEXT("stakes")).SetBoolField(Key, true);
		Row.SetNumberField(TEXT("revision"), Revision(Row) + 1);
	}
	Table(C, TEXT("payments")).SetStringField(Debit, Key);
	auto S = MakeShared<FRow>();
	S->SetStringField(TEXT("stake"), Key);
	S->SetStringField(TEXT("run"), Run.Key);
	S->SetStringField(TEXT("round"), Str(A, TEXT("round")));
	S->SetNumberField(TEXT("attempt"), Int(A, TEXT("attempt"), 1));
	S->SetStringField(TEXT("participant"), Who);
	S->SetStringField(TEXT("player"), C.Issuer);
	S->SetStringField(TEXT("choice"), Str(A, TEXT("choice")));
	S->SetStringField(TEXT("asset"), Str(*R, TEXT("asset")));
	S->SetStringField(TEXT("debit"), Debit);
	S->SetStringField(TEXT("state"), A.HasField(TEXT("payment")) ? TEXT("held") : TEXT("pending"));
	S->SetNumberField(TEXT("amount"), Amount);
	if (A.HasField(TEXT("payment"))) S->SetBoolField(TEXT("confirmed"), true);
	else if (bRemote && !Queue(C, A, Run, *S, false)) return false;
	const auto Answer = StakeView(*S);
	Keep(C, S);
	if (!Perform(C, Run.Key, Arr(A, TEXT("payment")), {{TEXT("stake"), Text(Key)}, {TEXT("participant"), Text(Who)}})) return false;
	C.Output = Answer;
	return true;
}

/** The stake of a command, compared with everything that the command says about it. */
static TSharedPtr<FRow> StakeOf(FContext& C, const FRow& A, FRun& Run, bool bQuestion = false)
{
	const FHeld S = Hold(Family(*C.Root, TEXT("stakes")), Str(A, TEXT("stake")));
	if (!S) { C.Fail(TEXT("unknown_stake")); return nullptr; }
	for (const TCHAR* Field : {TEXT("debit"), TEXT("run"), TEXT("round"), TEXT("participant"), TEXT("asset"), TEXT("choice")})
		if (A.HasField(Field) && Str(A, Field) != Str(*S, Field)) { C.Fail(TEXT("stake_mismatch")); return nullptr; }
	if (A.HasField(TEXT("attempt")) && Int(A, TEXT("attempt")) != Int(*S, TEXT("attempt"), 1)) { C.Fail(TEXT("stake_mismatch")); return nullptr; }
	auto Named = Clone(A);
	Named->SetStringField(TEXT("run"), Str(*S, TEXT("run")));
	if (!FindRun(*C.Root, Str(*S, TEXT("run"))).Head) { C.Fail(TEXT("unknown_run")); return nullptr; }
	Run = RunOf(C, *Named, bQuestion);
	if (!Run) { C.Fail(TEXT("stale_authority")); return nullptr; }
	return Clone(*S);
}

/** Money that was confirmed counts for its own round while that is open. Later it only comes back. */
static bool Classify(FContext& C, const FRun& Run, const TSharedRef<FRow>& S, bool bPaid)
{
	if (S->HasField(TEXT("confirmed")))
	{
		if (Bool(*S, TEXT("confirmed")) != bPaid) return C.Fail(TEXT("unresolved"));
		C.Output = StakeView(*S);
		return true;
	}
	const FString State = Str(*S, TEXT("state")), Who = Str(*S, TEXT("participant")), Key = Str(*S, TEXT("stake"));
	if (State != TEXT("pending") && State != TEXT("cancel_pending")) return C.Fail(TEXT("already_held"));
	FString Round;
	const FHeld R = DrawOf(C, Run.Key, *S, &Round);
	if (!R) return C.Fail(TEXT("invalid_round"));
	const bool bOpen = Str(*R, TEXT("state")) == TEXT("open"), bHeld = State == TEXT("pending") && bOpen && C.Now < Int(*R, TEXT("cutoff"));
	const int64 Amount = Int(*S, TEXT("amount"));
	S->SetBoolField(TEXT("confirmed"), bPaid);
	S->SetStringField(TEXT("state"), !bPaid ? TEXT("rejected") : bHeld ? TEXT("held") : TEXT("refund_due"));
	FRow& Row = EditPart(C, Part::Rounds, Run.Key, Round);
	if (bPaid && !bHeld)
	{
		S->SetNumberField(TEXT("claim"), Amount);
		S->SetStringField(TEXT("disposition"), TEXT("late_refund"));
		Row.SetNumberField(TEXT("late_refunds"), Int(Row, TEXT("late_refunds")) + Amount);
	}
	if (!bPaid)
	{
		// Nothing was paid, so the place in the round is free again.
		Ensure(Row, TEXT("stakes")).RemoveField(Key);
		if (Obj(Row, TEXT("entrants"))) { FRow& Entrants = Ensure(Row, TEXT("entrants")); Entrants.SetNumberField(Who, FMath::Max<int64>(0, Int(Entrants, Who) - 1)); }
	}
	if (bOpen) Row.SetNumberField(TEXT("revision"), Revision(Row) + 1);
	C.Output = StakeView(*S);
	Keep(C, S);
	return true;
}

static bool ConfirmDebit(FContext& C, const FRow& A)
{
	FRun Run;
	const auto S = StakeOf(C, A, Run);
	if (!S) return false;
	if (C.bResolvedIntent || S->HasField(TEXT("charge"))) return C.Fail(TEXT("reconcile_first"));
	if (!A.HasField(TEXT("debit")) || !A.HasField(TEXT("participant")) || Int(A, TEXT("amount")) != Int(*S, TEXT("amount"))) return C.Fail(TEXT("stake_mismatch"));
	if (!A.HasTypedField<EJson::Boolean>(TEXT("paid"))) return C.Fail(TEXT("unknown_stake"));
	return Classify(C, Run, S.ToSharedRef(), Bool(A, TEXT("paid")));
}

static bool CancelDebit(FContext& C, const FRow& A)
{
	FRun Run;
	const auto S = StakeOf(C, A, Run);
	if (!S) return false;
	FString Round;
	const FHeld R = DrawOf(C, Run.Key, *S, &Round);
	if (!R || !A.HasField(TEXT("debit")) || Str(*S, TEXT("player")) != C.Issuer || Str(*S, TEXT("state")) != TEXT("pending")) return C.Fail(TEXT("stake_conflict"));
	S->SetStringField(TEXT("state"), TEXT("cancel_pending"));
	if (Str(*R, TEXT("state")) == TEXT("open")) { FRow& Row = EditPart(C, Part::Rounds, Run.Key, Round); Row.SetNumberField(TEXT("revision"), Revision(Row) + 1); }
	C.Output = StakeView(*S);
	Keep(C, S.ToSharedRef());
	return true;
}

bool LockAtCutoff(FContext& C, const FString& Run, const FString& Round)
{
	FRow& Row = EditPart(C, Part::Rounds, Run, Round);
	Row.SetStringField(TEXT("state"), TEXT("locked"));
	Row.SetNumberField(TEXT("revision"), Revision(Row) + 1);
	Row.RemoveField(TEXT("retry"));
	return true;
}

static bool LockRound(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FRun Run = RunOf(C, A);
	FString Round;
	const FHeld R = Run ? DrawOf(C, Run.Key, A, &Round) : FHeld();
	if (!R || !Run.Is(TEXT("active"))) return C.Fail(TEXT("invalid_round"));
	if (!Current(*R, A)) return C.Fail(TEXT("stale_round"));
	if (Str(*R, TEXT("state")) != TEXT("open") || C.Now < Int(*R, TEXT("cutoff"))) return C.Fail(TEXT("round_closed"));
	LockAtCutoff(C, Run.Key, Round);
	C.Output = RoundView(*PartOf(*C.Root, Part::Rounds, Run.Key, Round));
	return true;
}

struct FPool
{
	int64 Total = 0, Paid = 0, Fee = 0, Available = 0;
};

/** Give every held stake of a round its result. 128 stakes of 1M, plus a 1M sponsor, keep all products exact in int64. */
static FPool Distribute(FContext& C, const FRow& R, const TSet<FString>& Winners, bool bVoid)
{
	FPool Pool;
	int64 Winning = 0;
	TArray<TSharedRef<FRow>> Paid;
	if (const FRow* Index = Obj(R, TEXT("stakes")))
		for (const FString& Key : SortedKeys(*Index))
			if (const FHeld S = Hold(Family(*C.Root, TEXT("stakes")), Key); S && Str(*S, TEXT("state")) == TEXT("held"))
			{
				Paid.Add(Clone(*S));
				Pool.Total += Int(*S, TEXT("amount"));
				if (Winners.Contains(Str(*S, TEXT("choice")))) Winning += Int(*S, TEXT("amount"));
			}
	Pool.Fee = bVoid ? 0 : Pool.Total * Int(R, TEXT("fee_bps")) / 10000;
	Pool.Available = Pool.Total + (bVoid ? 0 : Int(R, TEXT("sponsor"))) - Pool.Fee;
	for (const auto& S : Paid)
	{
		const int64 Amount = Int(*S, TEXT("amount"));
		const int64 Share = bVoid ? Amount : Winning && Winners.Contains(Str(*S, TEXT("choice"))) ? Pool.Available * Amount / Winning : 0;
		S->SetStringField(TEXT("state"), bVoid ? TEXT("refund_due") : Share ? TEXT("prize_due") : TEXT("lost"));
		S->SetStringField(TEXT("disposition"), bVoid ? TEXT("void_refund") : Share ? TEXT("prize") : TEXT("loss"));
		S->SetNumberField(TEXT("claim"), Share);
		Pool.Paid += Share;
		Keep(C, S);
	}
	return Pool;
}

static void Finish(FRow& R, const FPool& Pool, bool bVoid, int64 Now)
{
	R.SetStringField(TEXT("state"), bVoid ? TEXT("void") : TEXT("settled"));
	R.SetNumberField(TEXT("closed_at"), Now);
	R.SetNumberField(TEXT("total"), Pool.Total);
	R.SetNumberField(TEXT("claims"), Pool.Paid);
	R.SetNumberField(TEXT("fee"), Pool.Fee);
	R.SetNumberField(TEXT("retained"), Pool.Available - Pool.Paid);
	R.SetNumberField(TEXT("sponsor_refund"), bVoid ? Int(R, TEXT("sponsor")) : 0);
	R.SetNumberField(TEXT("revision"), Revision(R) + 1);
	R.RemoveField(TEXT("retry"));
}

/** What everybody learns about the end of a round. */
static TSharedRef<FRow> Settled(const FRow& R)
{
	auto Event = RoundView(R);
	for (const TCHAR* Field : {TEXT("winners"), TEXT("limit"), TEXT("per_member"), TEXT("fee_bps")}) Event->RemoveField(Field);
	return Event;
}

static bool ResolveRound(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FRun Run = RunOf(C, A);
	FString Round;
	const FHeld R = Run ? DrawOf(C, Run.Key, A, &Round) : FHeld();
	if (!R || (!Run.Is(TEXT("active")) && !Run.Is(TEXT("resolving")))) return C.Fail(TEXT("invalid_round"));
	if (!Current(*R, A)) return C.Fail(TEXT("stale_round"));
	const bool bVoid = C.Operation == TEXT("scenario_void_round") || Bool(A, TEXT("void"));
	const FString State = Str(*R, TEXT("state"));
	if ((State != TEXT("open") && State != TEXT("locked")) || (!bVoid && C.Now < Int(*R, TEXT("cutoff")))) return C.Fail(TEXT("round_closed"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("void")}) || !IdList(A, TEXT("winners")) || (A.HasField(TEXT("winner")) && A.HasField(TEXT("winners")))) return C.Fail(TEXT("invalid_winner"));
	TSet<FString> Winners;
	if (A.HasField(TEXT("winner"))) Winners.Add(Str(A, TEXT("winner")));
	for (const auto& V : Arr(A, TEXT("winners"))) Winners.Add(V->AsString());
	if ((!bVoid && (Winners.IsEmpty() || Winners.Num() > 128)) || (bVoid && Winners.Num()) || (A.HasField(TEXT("winner")) && !Id(Str(A, TEXT("winner"))))) return C.Fail(TEXT("invalid_winner"));
	const int64 Sponsor = Int(*R, TEXT("sponsor"));
	if (bVoid && Sponsor && Arr(A, TEXT("refund_funding")).IsEmpty()) return C.Fail(TEXT("missing_refund"));
	if (!CheckList(C, A, TEXT("refund_funding"))) return false;
	const FPool Pool = Distribute(C, *R, Winners, bVoid);
	{
		FRow& Row = EditPart(C, Part::Rounds, Run.Key, Round);
		Row.SetStringField(TEXT("winner"), Str(A, TEXT("winner")));
		if (A.HasField(TEXT("winners"))) Row.SetArrayField(TEXT("winners"), Arr(A, TEXT("winners")));
		Finish(Row, Pool, bVoid, C.Now);
	}
	if (bVoid && Sponsor && !Perform(C, Run.Key, Arr(A, TEXT("refund_funding")))) return false;
	// The end of the run may have waited only for this round.
	if (const FRun Now = FindRun(*C.Root, Run.Key); Now->HasField(TEXT("ending")) && Now->HasField(TEXT("retry"))) Edit(C, Run.Key).RemoveField(TEXT("retry"));
	const FHeld After = PartOf(*C.Root, Part::Rounds, Run.Key, Round);
	C.EmitOwned(TEXT("round_settled"), Settled(*After));
	C.Output = RoundView(*After);
	return C.Error.IsEmpty();
}

void VoidRounds(FContext& C, const FString& Run)
{
	for (const FString& Round : PartsOf(*C.Root, Part::Rounds, Run))
	{
		const FHeld R = PartOf(*C.Root, Part::Rounds, Run, Round);
		if (const FString State = Str(*R, TEXT("state")); State != TEXT("open") && State != TEXT("locked")) continue;
		// Money on its way still arrives. It belongs to nobody's round any more and comes back.
		if (const FRow* Index = Obj(*R, TEXT("stakes")))
			for (const FString& Key : SortedKeys(*Index))
				if (const FHeld S = Hold(Family(*C.Root, TEXT("stakes")), Key); S && Str(*S, TEXT("state")) == TEXT("pending"))
				{
					auto Late = Clone(*S);
					Late->SetStringField(TEXT("state"), TEXT("cancel_pending"));
					Keep(C, Late);
				}
		const FPool Pool = Distribute(C, *R, {}, true);
		FRow& Row = EditPart(C, Part::Rounds, Run, Round);
		Finish(Row, Pool, true, C.Now);
		if (Int(Row, TEXT("sponsor")) > 0) Row.SetBoolField(TEXT("sponsor_due"), true);
		C.EmitOwned(TEXT("round_settled"), Settled(Row));
	}
}

/** Give the sponsor of a round back what a saved copy could only note. */
static bool RefundSponsor(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	FString Round;
	const FHeld R = Run ? DrawOf(C, Run.Key, A, &Round) : FHeld();
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!R || !Bool(*R, TEXT("sponsor_due")) || Arr(A, TEXT("refund_funding")).IsEmpty()) return C.Fail(TEXT("claim_unavailable"));
	if (!CheckList(C, A, TEXT("refund_funding"))) return false;
	EditPart(C, Part::Rounds, Run.Key, Round).RemoveField(TEXT("sponsor_due"));
	if (!Perform(C, Run.Key, Arr(A, TEXT("refund_funding")))) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("amount"), Int(*R, TEXT("sponsor")));
	return true;
}

static void Deliver(FRow& S)
{
	S.SetBoolField(TEXT("delivered"), true);
	S.SetStringField(TEXT("state"), Str(S, TEXT("state")) == TEXT("refund_due") ? TEXT("refunded") : TEXT("paid"));
}

static bool Claim(FContext& C, const FRow& A)
{
	FRun Run;
	const auto S = StakeOf(C, A, Run);
	if (!S) return false;
	const bool bRemote = C.Operation == TEXT("scenario_queue_claim");
	if (Str(*S, TEXT("player")) != C.Issuer || Bool(*S, TEXT("delivered")) || S->HasField(TEXT("credit")) || !Int(*S, TEXT("claim")) || Int(*S, TEXT("claim")) != Int(A, TEXT("amount")) ||
		Str(A, TEXT("asset")) != Str(*S, TEXT("asset")) || (bRemote ? A.HasField(TEXT("payment")) : Arr(A, TEXT("payment")).IsEmpty())) return C.Fail(TEXT("claim_unavailable"));
	if (!CheckList(C, A, TEXT("payment"))) return false;
	if (bRemote) { if (!Queue(C, A, Run, *S, true)) return false; }
	else Deliver(*S);
	const auto Answer = StakeView(*S);
	Keep(C, S.ToSharedRef());
	if (!Perform(C, Run.Key, Arr(A, TEXT("payment")), {{TEXT("stake"), S->TryGetField(TEXT("stake"))}, {TEXT("player"), Text(C.Issuer)}})) return false;
	C.Output = Answer;
	return true;
}

// Never return a send instruction in Output. Only a newly committed event can
// reach the external provider through ScenarioDispatches.
static bool Delivery(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	FRun Run;
	const auto S = StakeOf(C, A, Run);
	if (!S) return false;
	const FString Direction = Str(A, TEXT("direction"));
	const bool bCredit = Direction == TEXT("credit");
	if ((!bCredit && Direction != TEXT("charge")) || !Obj(*S, Direction)) return C.Fail(TEXT("missing_delivery"));
	const auto Link = Clone(*Obj(*S, Direction));
	const FString Key = Str(*Link, TEXT("delivery")), Writer = Str(*Run, TEXT("authority"));
	const int64 Epoch = Int(*Run, TEXT("epoch"));
	FRow Work;
	Work.SetStringField(TEXT("delivery"), Key);
	Work.SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
	Work.SetNumberField(TEXT("version"), Int(A, TEXT("version")));
	if (!Key.Equals(Str(A, TEXT("delivery")))) return C.Fail(TEXT("stake_mismatch"));
	if (!C.Run(TEXT("rule_delivery"), Work)) return false;
	const auto Entry = C.Output;
	const FString Status = Str(*Entry, TEXT("status"));
	int64 Attempt = Int(*Entry, TEXT("attempt"));
	const FRow* Payload = Obj(*Entry, TEXT("payload"));
	if (!Payload || Str(*Payload, TEXT("stake")) != Str(*S, TEXT("stake")) || Str(*Payload, TEXT("direction")) != Direction ||
		Str(*Entry, TEXT("provider")) != Str(A, TEXT("provider")) || Int(*Entry, TEXT("version")) != Int(A, TEXT("version"))) return C.Fail(TEXT("provider_mismatch"));
	const bool bFresh = Str(*Link, TEXT("authority")) == Writer && Int(*Link, TEXT("epoch")) == Epoch;
	if (C.Operation == TEXT("scenario_dispatch"))
	{
		if (!bFresh || Status != TEXT("pending") || (!bCredit && Str(*S, TEXT("state")) != TEXT("pending"))) return C.Fail(TEXT("reconcile_first"));
		if (!C.Run(TEXT("rule_dispatch"), Work)) return false;
		C.Output->SetStringField(TEXT("authority"), Writer);
		C.Output->SetNumberField(TEXT("epoch"), Epoch);
		C.Emit(TEXT("scenario_dispatch_ready"), *C.Output);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("dispatch"), Attempt + 1);
		return C.Error.IsEmpty();
	}
	const FString Result = Str(A, TEXT("result")), Evidence = Str(A, TEXT("evidence"));
	const int64 Requested = Int(A, TEXT("dispatch"), -1);
	if (Result == TEXT("unknown"))
	{
		if (Status != TEXT("sending") || Requested != Attempt) return C.Fail(TEXT("stale_delivery"));
		Work.SetNumberField(TEXT("attempt"), Attempt);
		if (!C.Run(TEXT("rule_ambiguous"), Work)) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("status"), TEXT("unresolved"));
		return true;
	}
	if (!Id(Evidence)) return C.Fail(TEXT("missing_evidence"));
	if (Result != TEXT("paid") && Result != TEXT("missing") && (bCredit || Result != TEXT("rejected"))) return C.Fail(TEXT("invalid_confirmation"));
	if (Status == TEXT("sent"))
	{
		if (Requested != Int(*Link, TEXT("confirmed_dispatch"), -1) || Result != Str(*Link, TEXT("result")) || !Evidence.Equals(Str(*Link, TEXT("evidence")))) return C.Fail(TEXT("unresolved"));
		C.Output = StakeView(*S);
		return true;
	}
	if (Requested != Attempt) return C.Fail(TEXT("stale_delivery"));
	const bool bCancelled = !bCredit && Str(*S, TEXT("state")) == TEXT("cancel_pending");
	if (Status == TEXT("pending"))
	{
		// A restored copy can predate a real-world payment. Advance the local
		// attempt only for reconciliation. There is no outbound event here.
		if (bFresh && !bCancelled) return C.Fail(TEXT("stale_delivery"));
		if (!C.Run(TEXT("rule_dispatch"), Work)) return false;
		++Attempt;
	}
	const bool bComplete = Result != TEXT("missing") || bCancelled;
	Work.SetNumberField(TEXT("attempt"), Attempt);
	Work.SetStringField(TEXT("evidence"), Evidence);
	Work.SetBoolField(TEXT("delivered"), bComplete);
	if (!C.Run(TEXT("rule_reconcile"), Work)) return false;
	Link->SetStringField(TEXT("authority"), Writer);
	Link->SetNumberField(TEXT("epoch"), Epoch);
	Link->SetStringField(TEXT("evidence"), Evidence);
	Link->SetStringField(TEXT("result"), Result);
	Link->SetNumberField(TEXT("confirmed_dispatch"), Requested);
	S->SetObjectField(Direction, Link);
	if (bComplete && !bCredit) return Classify(C, Run, S.ToSharedRef(), Result == TEXT("paid"));
	if (bComplete) Deliver(*S);
	C.Output = StakeView(*S);
	Keep(C, S.ToSharedRef());
	return true;
}

static bool ClaimStatus(FContext& C, const FRow& A)
{
	const FHeld Private = Hold(Family(*C.Root, TEXT("stakes")), Str(A, TEXT("stake")));
	if (!Private || Str(*Private, TEXT("player")) != C.Issuer) return C.Fail(TEXT("claim_unavailable"));
	FRun Run;
	const auto S = StakeOf(C, A, Run, true);
	if (!S) return false;
	for (const TCHAR* Field : {TEXT("run"), TEXT("round"), TEXT("stake"), TEXT("state"), TEXT("asset"), TEXT("disposition")}) C.Output->SetStringField(Field, Str(*S, Field));
	C.Output->SetNumberField(TEXT("amount"), Int(*S, TEXT("amount")));
	C.Output->SetNumberField(TEXT("claim"), Int(*S, TEXT("claim")));
	C.Output->SetNumberField(TEXT("attempt"), Int(*S, TEXT("attempt"), 1));
	C.Output->SetBoolField(TEXT("delivered"), Bool(*S, TEXT("delivered")));
	C.Output->SetBoolField(TEXT("queued"), S->HasField(TEXT("credit")));
	return true;
}

static bool RoundStatus(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A, true);
	const FHeld R = Run ? DrawOf(C, Run.Key, A) : FHeld();
	if (!R) return C.Fail(TEXT("invalid_round"));
	const FHeld P = AdmissionOf(*C.Root, Run.Key, C.Issuer);
	if (!P || !Bool(*P, TEXT("connected")) || (Bool(*P, TEXT("final")) && Run.Is(TEXT("active")))) return C.Fail(TEXT("not_member"));
	C.Output = RoundView(*R);
	const FRow* Entrants = Obj(*R, TEXT("entrants"));
	if (Entrants && Entrants->HasField(Str(*P, TEXT("participant")))) C.Output->SetNumberField(TEXT("own"), Int(*Entrants, Str(*P, TEXT("participant"))));
	return true;
}

void RegisterRounds()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_open_round"), &OpenRound, TEXT("host run:id round:id cutoff:int? closes:count? asset:id epoch:int? authority:text? attempt:count? limit:count? per_member:count? sponsor:int? fee_bps:int? entrants:ids? funding:steps? > run:id round:id attempt:int state:id cutoff:int asset:id revision:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_stake"), &Stake, TEXT("run:id round:id stake:id debit:id participant:id amount:count choice:id epoch:int? authority:text? attempt:count? asset:id? revision:int? roster:int? connection:int? life:int? provider:id? version:count? payment:steps? > stake:id state:id amount:int debit:id"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_confirm_debit"), &ConfirmDebit, TEXT("host stake:id debit:id participant:id amount:int paid:bool run:id? round:id? attempt:count? asset:id? choice:id? epoch:int? authority:text? > stake:id state:id amount:int claim:int? disposition:id?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_cancel_debit"), &CancelDebit, TEXT("stake:id debit:id run:id? round:id? participant:id? attempt:count? asset:id? choice:id? epoch:int? authority:text? > stake:id state:id"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_lock_round"), &LockRound, TEXT("host run:id round:id epoch:int? authority:text? attempt:count? revision:int? > run:id round:id state:id revision:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_settle_round"), &ResolveRound, TEXT("host run:id round:id epoch:int? authority:text? attempt:count? revision:int? winner:id? winners:ids? void:bool? refund_funding:steps? > run:id round:id state:id total:int claims:int fee:int retained:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_void_round"), &ResolveRound, TEXT("host run:id round:id epoch:int? authority:text? attempt:count? revision:int? winner:id? winners:ids? void:bool? refund_funding:steps? > run:id round:id state:id total:int claims:int fee:int retained:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_refund_sponsor"), &RefundSponsor, TEXT("host run:id round:id refund_funding:steps epoch:int? authority:text? attempt:count? > amount:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_claim"), &Claim, TEXT("stake:id asset:id amount:int run:id? round:id? participant:id? debit:id? attempt:count? choice:id? epoch:int? authority:text? delivery:id? provider:id? version:count? payment:steps? > stake:id state:id claim:int delivered:bool?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_queue_claim"), &Claim, TEXT("stake:id asset:id amount:int run:id? round:id? participant:id? debit:id? attempt:count? choice:id? epoch:int? authority:text? delivery:id? provider:id? version:count? payment:steps? > stake:id state:id claim:int delivered:bool?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_dispatch"), &Delivery, TEXT("host stake:id direction:id delivery:id provider:id version:count run:id? round:id? participant:id? debit:id? attempt:count? asset:id? choice:id? epoch:int? authority:text? dispatch:int? result:id? evidence:id? > dispatch:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_reconcile"), &Delivery, TEXT("host stake:id direction:id delivery:id provider:id version:count run:id? round:id? participant:id? debit:id? attempt:count? asset:id? choice:id? epoch:int? authority:text? dispatch:int? result:id? evidence:id? > stake:id? state:id? status:id?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_claim_status"), &ClaimStatus, TEXT("ask stake:id run:id? round:id? participant:id? debit:id? attempt:count? asset:id? choice:id? epoch:int? authority:text? > run:id round:id stake:id state:id asset:id amount:int claim:int attempt:int delivered:bool queued:bool"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_round_status"), &RoundStatus, TEXT("ask run:id round:id attempt:count? epoch:int? authority:text? > run:id round:id attempt:int state:id cutoff:int asset:id revision:int count:int own:int?"));
}
}
