// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

namespace ESG::Scenarios
{
static FString DrawKey(const FString& Round, int64 Attempt)
{
	return Attempt == 1 ? Round : Round + TEXT("/") + LexToString(Attempt);
}

static FRow* DrawOf(FRow& Run, const FRow& A)
{
	const FString Round = Str(A, TEXT("round"));
	const int64 Attempt = Positive(A, TEXT("attempt"), 1, 64);
	if (!Id(Round) || !Attempt) return nullptr;
	auto& Rounds = Ensure(Run, TEXT("rounds"));
	const FString Key = DrawKey(Round, Attempt);
	return Obj(Rounds, Key) ? &Ensure(Rounds, Key) : nullptr;
}

static int64 Revision(const FRow& R) { return Int(R, TEXT("revision"), 1); }

static bool Current(const FRow& R, const FRow& A)
{
	return !A.HasField(TEXT("revision")) || Revision(R) == Int(A, TEXT("revision"));
}

static bool OpenRound(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	FRow* Run = RunOf(C, A);
	const FString Round = Str(A, TEXT("round"));
	const int64 Attempt = Positive(A, TEXT("attempt"), 1, 64);
	const int64 Limit = Positive(A, TEXT("limit"), 64, 128);
	const int64 PerMember = Positive(A, TEXT("per_member"), Limit, Limit);
	const int64 Sponsor = Int(A, TEXT("sponsor"));
	if (!Run || Str(*Run, TEXT("state")) != TEXT("active") || !Id(Round) || !Id(Str(A, TEXT("asset"))) ||
		!Attempt || !Limit || !PerMember || Int(A, TEXT("cutoff")) <= C.Now ||
		!OptionalIntegers(A, {TEXT("fee_bps")}, 0, 10000) || !OptionalIntegers(A, {TEXT("sponsor")}, 0, 1000000) ||
		(Sponsor > 0) != A.HasField(TEXT("funding")) || (Sponsor && Arr(A, TEXT("funding")).IsEmpty())) return C.Fail(TEXT("invalid_round"));
	FRow& Rounds = Ensure(*Run, TEXT("rounds"));
	const FString Key = DrawKey(Round, Attempt);
	const FRow* Previous = Attempt > 1 ? Obj(Rounds, DrawKey(Round, Attempt - 1)) : nullptr;
	if (Rounds.HasField(Key) || Rounds.Values.Num() >= 64 ||
		(Attempt > 1 && (!Previous || Str(*Previous, TEXT("state")) != TEXT("void")))) return C.Fail(TEXT("round_conflict"));
	FRow& R = Ensure(Rounds, Key);
	R.SetStringField(TEXT("run"), Str(*Run, TEXT("run")));
	R.SetStringField(TEXT("round"), Round);
	R.SetNumberField(TEXT("attempt"), Attempt);
	R.SetStringField(TEXT("state"), TEXT("open"));
	R.SetNumberField(TEXT("cutoff"), Int(A, TEXT("cutoff")));
	R.SetStringField(TEXT("asset"), Str(A, TEXT("asset")));
	R.SetNumberField(TEXT("limit"), Limit);
	R.SetNumberField(TEXT("per_member"), PerMember);
	R.SetNumberField(TEXT("sponsor"), Sponsor);
	R.SetNumberField(TEXT("fee_bps"), Int(A, TEXT("fee_bps")));
	R.SetNumberField(TEXT("revision"), 1);
	auto& Entrants = Ensure(R, TEXT("entrants"));
	for (const auto& Pair : Ensure(*Run, TEXT("party")).Values)
		if (Standing(*AsRow(Pair.Value))) Entrants.SetNumberField(Pair.Key, 0);
	if (!Entrants.Values.Num()) return C.Fail(TEXT("no_entrants"));
	if (Sponsor && !Steps(C, A, TEXT("funding"))) return false;
	C.Output = Clone(R);
	return true;
}

// The Rules outbox owns dispatch attempts. Store the operation key beside the
// original stake, including for payouts whose recipient is currently offline.
static bool Queue(FContext& C, const FRow& A, const FRow& Run, FRow& S, bool Credit)
{
	if (!Run.HasField(TEXT("authority"))) return C.Fail(TEXT("authority_required"));
	const FString Key = Credit ? Str(A, TEXT("delivery")) : Str(S, TEXT("debit"));
	const FString Direction = Credit ? TEXT("credit") : TEXT("charge");
	if (!Id(Key) || !Id(Str(A, TEXT("provider"))) || !Positive(A, TEXT("version")) || S.HasField(Direction))
		return C.Fail(TEXT("invalid_delivery"));
	auto Payload = MakeShared<FRow>();
	for (auto Field : {TEXT("stake"), TEXT("run"), TEXT("round"), TEXT("participant"), TEXT("player"), TEXT("asset"), TEXT("debit")})
		Payload->SetStringField(Field, Str(S, Field));
	Payload->SetNumberField(TEXT("draw"), Int(S, TEXT("attempt"), 1));
	Payload->SetNumberField(TEXT("amount"), Int(S, Credit ? TEXT("claim") : TEXT("amount")));
	Payload->SetStringField(TEXT("direction"), Direction);
	FRow Request;
	Request.SetStringField(TEXT("delivery"), Key);
	Request.SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
	Request.SetNumberField(TEXT("version"), Int(A, TEXT("version")));
	Request.SetObjectField(TEXT("payload"), Payload);
	if (!C.Run(TEXT("rule_enqueue"), Request)) return false;
	auto& Link = Ensure(S, Direction);
	Link.SetStringField(TEXT("delivery"), Key);
	Link.SetStringField(TEXT("authority"), Str(Run, TEXT("authority")));
	Link.SetNumberField(TEXT("epoch"), Int(Run, TEXT("epoch")));
	return true;
}

static bool Stake(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	FRow* R = Run ? DrawOf(*Run, A) : nullptr;
	const FString Key = Str(A, TEXT("stake"));
	const FString Debit = Str(A, TEXT("debit"));
	const FString MemberId = Str(A, TEXT("participant"));
	const int64 Amount = Positive(A, TEXT("amount"), 0, 1000000);
	const bool Remote = A.HasField(TEXT("provider")) || A.HasField(TEXT("version"));
	if (!R || Str(*Run, TEXT("state")) != TEXT("active") || !Id(Key) || !Id(Debit) || !Amount || !Id(Str(A, TEXT("choice"))) ||
		(Remote && A.HasField(TEXT("payment"))) || (A.HasField(TEXT("asset")) && Str(A, TEXT("asset")) != Str(*R, TEXT("asset"))))
		return C.Fail(TEXT("invalid_stake"));
	if (!Current(*R, A)) return C.Fail(TEXT("stale_round"));
	const FRow* P = Obj(Ensure(*Run, TEXT("party")), MemberId);
	const FRow* Entrants = Obj(*R, TEXT("entrants"));
	if (!P || Str(*P, TEXT("player")) != C.Issuer || !Standing(*P) ||
		(Entrants && !Entrants->HasField(MemberId))) return C.Fail(TEXT("ineligible_member"));
	if (C.bResolvedIntent && (!A.HasField(TEXT("revision")) || Int(A,TEXT("roster"))!=Int(*Run,TEXT("roster")) ||
		Int(A,TEXT("connection"))!=Int(*P,TEXT("connection"),1) || Int(A,TEXT("life"))!=Int(*P,TEXT("life"))))
		return C.Fail(TEXT("stale_connection"));
	if (Str(*R, TEXT("state")) != TEXT("open") || C.Now >= Int(*R, TEXT("cutoff"))) return C.Fail(TEXT("round_closed"));
	FRow& Index = Ensure(*R, TEXT("stakes"));
	FRow& Stakes = Table(C, TEXT("stakes"));
	FRow& Payments = Table(C, TEXT("payments"));
	if (Stakes.HasField(Key) || Payments.HasField(Debit) || Index.Values.Num() >= Int(*R, TEXT("limit"))) return C.Fail(TEXT("stake_conflict"));
	if (Entrants)
	{
		const int64 Count = Int(*Entrants, MemberId);
		if (Count >= Int(*R, TEXT("per_member"))) return C.Fail(TEXT("stake_limit"));
		Ensure(*R, TEXT("entrants")).SetNumberField(MemberId, Count + 1);
	}
	Payments.SetStringField(Debit, Key);
	Index.SetBoolField(Key, true);
	R->SetNumberField(TEXT("revision"), Revision(*R) + 1);
	FRow& S = Ensure(Stakes, Key);
	S.SetStringField(TEXT("stake"), Key);
	S.SetStringField(TEXT("run"), Str(A, TEXT("run")));
	S.SetStringField(TEXT("round"), Str(A, TEXT("round")));
	S.SetNumberField(TEXT("attempt"), Int(A, TEXT("attempt"), 1));
	S.SetStringField(TEXT("participant"), MemberId);
	S.SetStringField(TEXT("player"), C.Issuer);
	S.SetStringField(TEXT("choice"), Str(A, TEXT("choice")));
	S.SetStringField(TEXT("asset"), Str(*R, TEXT("asset")));
	S.SetStringField(TEXT("debit"), Debit);
	S.SetStringField(TEXT("state"), TEXT("pending"));
	S.SetNumberField(TEXT("amount"), Amount);
	if (A.HasField(TEXT("payment")))
	{
		if (Arr(A, TEXT("payment")).IsEmpty()) return C.Fail(TEXT("missing_payment"));
		S.SetStringField(TEXT("state"), TEXT("held"));
		S.SetBoolField(TEXT("confirmed"), true);
		if (!Steps(C, A, TEXT("payment"))) return false;
	}
	else if (Remote && !Queue(C, A, *Run, S, false)) return false;
	C.Output = Clone(S);
	return true;
}

static FRow* StakeOf(FContext& C, const FRow& A, FRow*& Run)
{
	const FString Key = Str(A, TEXT("stake"));
	auto& Stakes = Table(C, TEXT("stakes"));
	if (!Obj(Stakes, Key)) { C.Fail(TEXT("unknown_stake")); return nullptr; }
	auto& S = Ensure(Stakes, Key);
	for (auto Field : {TEXT("debit"), TEXT("run"), TEXT("round"), TEXT("participant"), TEXT("asset"), TEXT("choice")})
		if (A.HasField(Field) && Str(A, Field) != Str(S, Field)) { C.Fail(TEXT("stake_mismatch")); return nullptr; }
	if (A.HasField(TEXT("attempt")) && Int(A, TEXT("attempt")) != Int(S, TEXT("attempt"), 1))
		{ C.Fail(TEXT("stake_mismatch")); return nullptr; }
	auto& Runs = Table(C, TEXT("runs"));
	if (!Obj(Runs, Str(S, TEXT("run")))) { C.Fail(TEXT("unknown_run")); return nullptr; }
	Run = &Ensure(Runs, Str(S, TEXT("run")));
	if (!Authorized(C, *Run, A) || Int(A, TEXT("epoch"), A.HasField(TEXT("epoch")) ? -1 : 1) != Int(*Run, TEXT("epoch")))
		{ C.Fail(TEXT("stale_authority")); return nullptr; }
	return &S;
}

static bool Classify(FContext& C, FRow& Run, FRow& S, bool Paid)
{
	if (S.HasField(TEXT("confirmed")))
	{
		if (Bool(S, TEXT("confirmed")) != Paid) return C.Fail(TEXT("unresolved"));
		C.Output = Clone(S);
		return true;
	}
	const FString State = Str(S, TEXT("state"));
	if (State != TEXT("pending") && State != TEXT("cancel_pending")) return C.Fail(TEXT("already_held"));
	auto* R = DrawOf(Run, S);
	if (!R) return C.Fail(TEXT("invalid_round"));
	const bool Held = State == TEXT("pending") && Str(*R, TEXT("state")) == TEXT("open") && C.Now < Int(*R, TEXT("cutoff"));
	S.SetBoolField(TEXT("confirmed"), Paid);
	S.SetStringField(TEXT("state"), !Paid ? TEXT("rejected") : Held ? TEXT("held") : TEXT("refund_due"));
	if (Paid && !Held)
	{
		S.SetNumberField(TEXT("claim"), Int(S, TEXT("amount")));
		S.SetStringField(TEXT("disposition"), TEXT("late_refund"));
		R->SetNumberField(TEXT("late_refunds"), Int(*R, TEXT("late_refunds")) + Int(S, TEXT("amount")));
	}
	if (Str(*R, TEXT("state")) == TEXT("open")) R->SetNumberField(TEXT("revision"), Revision(*R) + 1);
	C.Output = Clone(S);
	return true;
}

static bool ConfirmDebit(FContext& C, const FRow& A)
{
	FRow* Run = nullptr;
	FRow* S = StakeOf(C, A, Run);
	if (!S) return false;
	if (C.bResolvedIntent || S->HasField(TEXT("charge"))) return C.Fail(TEXT("reconcile_first"));
	if (!A.HasField(TEXT("debit")) || !A.HasField(TEXT("participant")) || Int(A, TEXT("amount")) != Int(*S, TEXT("amount")))
		return C.Fail(TEXT("stake_mismatch"));
	if (!A.HasTypedField<EJson::Boolean>(TEXT("paid"))) return C.Fail(TEXT("unknown_stake"));
	return Classify(C, *Run, *S, Bool(A, TEXT("paid")));
}

static bool CancelDebit(FContext& C, const FRow& A)
{
	FRow* Run = nullptr;
	auto* S = StakeOf(C, A, Run);
	if (!S) return false;
	auto* R = DrawOf(*Run, *S);
	if (!R || !A.HasField(TEXT("debit")) || Str(*S, TEXT("player")) != C.Issuer || Str(*S, TEXT("state")) != TEXT("pending"))
		return C.Fail(TEXT("stake_conflict"));
	S->SetStringField(TEXT("state"), TEXT("cancel_pending"));
	if (Str(*R, TEXT("state")) == TEXT("open")) R->SetNumberField(TEXT("revision"), Revision(*R) + 1);
	C.Output = Clone(*S);
	return true;
}

static bool LockRound(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	auto* Run = RunOf(C, A);
	auto* R = Run ? DrawOf(*Run, A) : nullptr;
	if (!R || Str(*Run, TEXT("state")) != TEXT("active")) return C.Fail(TEXT("invalid_round"));
	if (!Current(*R, A)) return C.Fail(TEXT("stale_round"));
	if (Str(*R, TEXT("state")) != TEXT("open") || C.Now < Int(*R, TEXT("cutoff"))) return C.Fail(TEXT("round_closed"));
	R->SetStringField(TEXT("state"), TEXT("locked"));
	R->SetNumberField(TEXT("revision"), Revision(*R) + 1);
	C.Output = Clone(*R);
	return true;
}

static bool ResolveRound(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	auto* Run = RunOf(C, A);
	auto* R = Run ? DrawOf(*Run, A) : nullptr;
	if (!R || Str(*Run, TEXT("state")) != TEXT("active")) return C.Fail(TEXT("invalid_round"));
	if (!Current(*R, A)) return C.Fail(TEXT("stale_round"));
	const bool Void = C.Operation == TEXT("scenario_void_round") || Bool(A, TEXT("void"));
	const FString State = Str(*R, TEXT("state"));
	if ((State != TEXT("open") && State != TEXT("locked")) || (!Void && C.Now < Int(*R, TEXT("cutoff")))) return C.Fail(TEXT("round_closed"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("void")}) || !IdList(A, TEXT("winners")) ||
		(A.HasField(TEXT("winner")) && A.HasField(TEXT("winners")))) return C.Fail(TEXT("invalid_winner"));
	TSet<FString> Winners;
	if (A.HasField(TEXT("winner"))) Winners.Add(Str(A, TEXT("winner")));
	for (const auto& V : Arr(A, TEXT("winners"))) Winners.Add(V->AsString());
	if ((!Void && (Winners.IsEmpty() || Winners.Num() > 128)) || (Void && Winners.Num()) ||
		(A.HasField(TEXT("winner")) && !Id(Str(A, TEXT("winner"))))) return C.Fail(TEXT("invalid_winner"));
	const auto Keys = SortedKeys(Ensure(*R, TEXT("stakes")));
	auto& Stakes = Table(C, TEXT("stakes"));
	int64 Pool = 0;
	int64 Winning = 0;
	for (const auto& Key : Keys)
	{
		auto& S = Ensure(Stakes, Key);
		if (Str(S, TEXT("state")) != TEXT("held")) continue;
		Pool += Int(S, TEXT("amount"));
		if (Winners.Contains(Str(S, TEXT("choice")))) Winning += Int(S, TEXT("amount"));
	}
	// 128 stakes of 1M, plus a 1M sponsor, keeps all products exact in int64.
	const int64 Sponsor = Int(*R, TEXT("sponsor"));
	const int64 Fee = Void ? 0 : Pool * Int(*R, TEXT("fee_bps")) / 10000;
	const int64 Available = Pool + (Void ? 0 : Sponsor) - Fee;
	int64 Paid = 0;
	for (const auto& Key : Keys)
	{
		auto& S = Ensure(Stakes, Key);
		if (Str(S, TEXT("state")) != TEXT("held")) continue;
		const int64 Share = Void ? Int(S, TEXT("amount")) : (Winning && Winners.Contains(Str(S, TEXT("choice"))) ?
			Available * Int(S, TEXT("amount")) / Winning : 0);
		S.SetStringField(TEXT("state"), Void ? TEXT("refund_due") : Share ? TEXT("prize_due") : TEXT("lost"));
		S.SetStringField(TEXT("disposition"), Void ? TEXT("void_refund") : Share ? TEXT("prize") : TEXT("loss"));
		S.SetNumberField(TEXT("claim"), Share);
		Paid += Share;
	}
	R->SetStringField(TEXT("state"), Void ? TEXT("void") : TEXT("settled"));
	R->SetStringField(TEXT("winner"), Str(A, TEXT("winner")));
	if (A.HasField(TEXT("winners"))) R->SetArrayField(TEXT("winners"), Arr(A, TEXT("winners")));
	R->SetNumberField(TEXT("total"), Pool);
	R->SetNumberField(TEXT("claims"), Paid);
	R->SetNumberField(TEXT("fee"), Fee);
	R->SetNumberField(TEXT("retained"), Available - Paid);
	R->SetNumberField(TEXT("sponsor_refund"), Void ? Sponsor : 0);
	R->SetNumberField(TEXT("revision"), Revision(*R) + 1);
	if (Void && Sponsor && (Arr(A, TEXT("refund_funding")).IsEmpty() || !Steps(C, A, TEXT("refund_funding"))))
		return C.Fail(TEXT("missing_refund"));
	C.Emit(TEXT("round_settled"), A);
	C.Output = Clone(*R);
	return true;
}

static bool Claim(FContext& C, const FRow& A)
{
	FRow* Run = nullptr;
	auto* S = StakeOf(C, A, Run);
	if (!S) return false;
	const bool Remote = C.Operation == TEXT("scenario_queue_claim");
	if (Str(*S, TEXT("player")) != C.Issuer || Bool(*S, TEXT("delivered")) || S->HasField(TEXT("credit")) ||
		!Int(*S, TEXT("claim")) || Int(*S, TEXT("claim")) != Int(A, TEXT("amount")) || Str(A, TEXT("asset")) != Str(*S, TEXT("asset")) ||
		(Remote ? A.HasField(TEXT("payment")) : Arr(A, TEXT("payment")).IsEmpty())) return C.Fail(TEXT("claim_unavailable"));
	if (Remote)
	{
		if (!Queue(C, A, *Run, *S, true)) return false;
	}
	else
	{
		S->SetBoolField(TEXT("delivered"), true);
		S->SetStringField(TEXT("state"), Str(*S, TEXT("state")) == TEXT("refund_due") ? TEXT("refunded") : TEXT("paid"));
		if (!Steps(C, A, TEXT("payment"))) return false;
	}
	C.Output = Clone(*S);
	return true;
}

// Never return a send instruction in Output. Only a newly committed event can
// reach the external provider through ScenarioDispatches.
static bool Delivery(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	FRow* Run = nullptr;
	auto* S = StakeOf(C, A, Run);
	if (!S) return false;
	const FString Direction = Str(A, TEXT("direction"));
	const bool Credit = Direction == TEXT("credit");
	if ((!Credit && Direction != TEXT("charge")) || !Obj(*S, Direction)) return C.Fail(TEXT("missing_delivery"));
	FRow& Link = Ensure(*S, Direction);
	const FString Key = Str(Link, TEXT("delivery"));
	FRow Work;
	Work.SetStringField(TEXT("delivery"), Key);
	Work.SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
	Work.SetNumberField(TEXT("version"), Int(A, TEXT("version")));
	if (!Key.Equals(Str(A, TEXT("delivery")))) return C.Fail(TEXT("stake_mismatch"));
	if (!C.Run(TEXT("rule_delivery"), Work)) return false;
	const auto Entry = C.Output;
	const FString Status = Str(*Entry, TEXT("status"));
	int64 Attempt = Int(*Entry, TEXT("attempt"));
	const auto* Payload = Obj(*Entry, TEXT("payload"));
	if (!Payload || Str(*Payload, TEXT("stake")) != Str(*S, TEXT("stake")) || Str(*Payload, TEXT("direction")) != Direction ||
		Str(*Entry, TEXT("provider")) != Str(A, TEXT("provider")) || Int(*Entry, TEXT("version")) != Int(A, TEXT("version")))
		return C.Fail(TEXT("provider_mismatch"));
	const bool Fresh = Str(Link, TEXT("authority")) == Str(*Run, TEXT("authority")) &&
		Int(Link, TEXT("epoch")) == Int(*Run, TEXT("epoch"));
	if (C.Operation == TEXT("scenario_dispatch"))
	{
		if (!Fresh || Status != TEXT("pending") || (!Credit && Str(*S, TEXT("state")) != TEXT("pending")))
			return C.Fail(TEXT("reconcile_first"));
		if (!C.Run(TEXT("rule_dispatch"), Work)) return false;
		C.Output->SetStringField(TEXT("authority"), Str(*Run, TEXT("authority")));
		C.Output->SetNumberField(TEXT("epoch"), Int(*Run, TEXT("epoch")));
		C.Emit(TEXT("scenario_dispatch_ready"), *C.Output);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("dispatch"), Attempt + 1);
		return true;
	}
	const FString Result = Str(A, TEXT("result"));
	const FString Evidence = Str(A, TEXT("evidence"));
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
	if (Result != TEXT("paid") && Result != TEXT("missing") && (Credit || Result != TEXT("rejected")))
		return C.Fail(TEXT("invalid_confirmation"));
	if (Status == TEXT("sent"))
	{
		if (Requested != Int(Link, TEXT("confirmed_dispatch"), -1) || Result != Str(Link, TEXT("result")) ||
			!Evidence.Equals(Str(Link, TEXT("evidence")))) return C.Fail(TEXT("unresolved"));
		C.Output = Clone(*S);
		return true;
	}
	if (Requested != Attempt) return C.Fail(TEXT("stale_delivery"));
	const bool Cancelled = !Credit && Str(*S, TEXT("state")) == TEXT("cancel_pending");
	if (Status == TEXT("pending"))
	{
		// A restored copy can predate a real-world payment. Advance the local
		// attempt only for reconciliation. There is no outbound event here.
		if (Fresh && !Cancelled) return C.Fail(TEXT("stale_delivery"));
		if (!C.Run(TEXT("rule_dispatch"), Work)) return false;
		++Attempt;
	}
	const bool Complete = Result != TEXT("missing") || Cancelled;
	Work.SetNumberField(TEXT("attempt"), Attempt);
	Work.SetStringField(TEXT("evidence"), Evidence);
	Work.SetBoolField(TEXT("delivered"), Complete);
	if (!C.Run(TEXT("rule_reconcile"), Work)) return false;
	Link.SetStringField(TEXT("authority"), Str(*Run, TEXT("authority")));
	Link.SetNumberField(TEXT("epoch"), Int(*Run, TEXT("epoch")));
	Link.SetStringField(TEXT("evidence"), Evidence);
	Link.SetStringField(TEXT("result"), Result);
	Link.SetNumberField(TEXT("confirmed_dispatch"), Requested);
	if (Complete)
	{
		if (!Credit) return Classify(C, *Run, *S, Result == TEXT("paid"));
		S->SetBoolField(TEXT("delivered"), true);
		S->SetStringField(TEXT("state"), Str(*S, TEXT("state")) == TEXT("refund_due") ? TEXT("refunded") : TEXT("paid"));
	}
	C.Output = Clone(*S);
	return true;
}

static bool ClaimStatus(FContext& C, const FRow& A)
{
	const auto* Private = Obj(Table(C, TEXT("stakes")), Str(A, TEXT("stake")));
	if (!Private || Str(*Private, TEXT("player")) != C.Issuer) return C.Fail(TEXT("claim_unavailable"));
	FRow* Run = nullptr;
	const auto* S = StakeOf(C, A, Run);
	if (!S) return false;
	for (auto Field : {TEXT("run"), TEXT("round"), TEXT("stake"), TEXT("state"), TEXT("asset"), TEXT("disposition")})
		C.Output->SetStringField(Field, Str(*S, Field));
	C.Output->SetNumberField(TEXT("amount"), Int(*S, TEXT("amount")));
	C.Output->SetNumberField(TEXT("claim"), Int(*S, TEXT("claim")));
	C.Output->SetNumberField(TEXT("attempt"), Int(*S, TEXT("attempt"), 1));
	C.Output->SetBoolField(TEXT("delivered"), Bool(*S, TEXT("delivered")));
	C.Output->SetBoolField(TEXT("queued"), S->HasField(TEXT("credit")));
	return true;
}

static bool RoundStatus(FContext& C, const FRow& A)
{
	auto* Run = RunOf(C, A);
	auto* R = Run ? DrawOf(*Run, A) : nullptr;
	if (!R) return C.Fail(TEXT("invalid_round"));
	for (const auto& Pair : Ensure(*Run, TEXT("party")).Values)
	{
		const auto& Member = *AsRow(Pair.Value);
		if (!Bool(Member, TEXT("connected")) || Str(Member, TEXT("player")) != C.Issuer ||
			(Bool(Member, TEXT("final")) && Str(*Run, TEXT("state")) == TEXT("active"))) continue;
		C.Output = Clone(*R);
		C.Output->RemoveField(TEXT("stakes"));
		C.Output->RemoveField(TEXT("entrants"));
		return true;
	}
	return C.Fail(TEXT("not_member"));
}

void RegisterRounds()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_open_round"), &OpenRound);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_stake"), &Stake);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_confirm_debit"), &ConfirmDebit);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_cancel_debit"), &CancelDebit);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_lock_round"), &LockRound);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_settle_round"), &ResolveRound);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_void_round"), &ResolveRound);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_claim"), &Claim);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_queue_claim"), &Claim);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_dispatch"), &Delivery);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_reconcile"), &Delivery);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_claim_status"), &ClaimStatus);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_round_status"), &RoundStatus);
}
}
