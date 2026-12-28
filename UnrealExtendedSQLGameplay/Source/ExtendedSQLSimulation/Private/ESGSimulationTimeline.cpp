// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTimeline.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationProviders.h"

namespace ESG::Simulation
{
static constexpr int32 MaxBoundaries = 128, MaxProof = 16;

static FString DigestOf(const TArray<FValue>& List)
{
	FRow Whole;
	Whole.SetArrayField(TEXT("v"), List);
	return Digest(Json(Whole));
}

/** The last tick that may be settled: the world clock, or the trusted cursor of a calendar of Rules. */
static int64 Horizon(const FContext& C, const FString& Clock)
{
	if (Clock.IsEmpty() || Clock == TEXT("world")) return C.Now;
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	const FRow* Calendars = Rules ? Obj(*Rules, TEXT("calendars")) : nullptr;
	const FRow* Calendar = Calendars ? Obj(*Calendars, Clock) : nullptr;
	return Calendar ? Int(*Calendar, TEXT("cursor"), -1) : -1;
}

static bool Fits(int64 Span, int64 Rate) { return Span >= 0 && (Rate <= 0 || Span <= (LastTick - 1000000) / Rate); }

static bool ValidateTimeline(const FRow& A, int64 Start)
{
	const auto& Timeline = Arr(A, TEXT("timeline"));
	if (Timeline.IsEmpty() || Timeline.Num() > MaxBoundaries || !OptionalIntegers(A, {TEXT("overdue")}, 0, LastTick)) return false;
	int64 Previous = Start, PreviousDay = 0;
	for (const FValue& V : Timeline)
	{
		const FRow* B = AsRow(V);
		if (!B || !OptionalFields(*B, EJson::Boolean, {TEXT("convert")}) || !OptionalIntegers(*B, {TEXT("gross"), TEXT("due"), TEXT("day")}, 0, MAX_int32) ||
			!OptionalIntegers(*B, {TEXT("rate")}, 0, 1000000) || !Positive(*B, TEXT("denominator"), 1, 1000000) || !OptionalFields(*B, EJson::Array, {TEXT("actions")}) ||
			!OptionalFields(*B, EJson::Object, {TEXT("sale")}) || !OptionalIds(*B, {TEXT("aggregate")}) || !OptionalIntegers(*B, {TEXT("tolerance")}, 0, MAX_int32) ||
			!OptionalIntegers(*B, {TEXT("step")}, 1, MAX_int32) || (B->HasField(TEXT("aggregate")) && !Providers::VersionOf(Str(*B, TEXT("aggregate")))) ||
			!OnlyFields(*B, {TEXT("to"), TEXT("rate"), TEXT("denominator"), TEXT("day"), TEXT("gross"), TEXT("due"), TEXT("convert"), TEXT("actions"), TEXT("sale"), TEXT("aggregate"), TEXT("tolerance"),
				TEXT("step")})) return false;
		const int64 End = Int(*B, TEXT("to"), -1), Day = Int(*B, TEXT("day"));
		if (End <= Previous || !Fits(End - Previous, Int(*B, TEXT("rate"), 1)) || Day < PreviousDay) return false;
		Previous = End;
		PreviousDay = Day;
		if (const FRow* Sale = Obj(*B, TEXT("sale")))
		{
			const int64 Gross = Positive(*Sale, TEXT("gross"));
			const FString Unknown = Str(*Sale, TEXT("on_unknown"), TEXT("defer"));
			if (!Gross || !Obj(*Sale, TEXT("when")) || Arr(*Sale, TEXT("actions")).IsEmpty() || !OptionalIntegers(*Sale, {TEXT("fee")}, 0, Gross) ||
				(Unknown != TEXT("defer") && Unknown != TEXT("no_sale")) || !OnlyFields(*Sale, {TEXT("when"), TEXT("gross"), TEXT("fee"), TEXT("actions"), TEXT("on_unknown")})) return false;
		}
	}
	return true;
}

/** The rest of a unit that is not finished yet, as a fraction. */
struct FRest
{
	int64 Part = 0, Of = 1;
};

static int64 CommonDivisor(int64 A, int64 B)
{
	while (B)
	{
		const int64 Left = A % B;
		A = B;
		B = Left;
	}
	return A;
}

/** Work at another rate of units goes on with the open rest. The sum stays exact: whole units come out, and what is left
 * is written in parts of the new denominator if that is possible. False when the parts get too small to count. */
static bool AddWork(FRest& Rest, int64 Span, int64 Rate, int64 Denominator, int64& Units)
{
	const int64 Work = Span * Rate;
	if (!Rest.Part || Rest.Of == Denominator)
	{
		const int64 Sum = Rest.Part + Work;
		Units = Sum / Denominator;
		Rest = {Sum % Denominator, Denominator};
		return true;
	}
	const int64 Common = Rest.Of / CommonDivisor(Rest.Of, Denominator);
	if (Common > LastTick / 2 / Denominator) return false;
	const int64 Of = Common * Denominator, Sum = Rest.Part * (Of / Rest.Of) + Work % Denominator * (Of / Denominator);
	Units = Work / Denominator + Sum / Of;
	Rest = {Sum % Of, Of};
	const int64 Shared = CommonDivisor(Of, Rest.Part);
	Rest = {Rest.Part / Shared, Of / Shared};
	if (Denominator % Rest.Of == 0) Rest = {Rest.Part * (Denominator / Rest.Of), Denominator};
	return true;
}

/** Look at every change of the denominator before anything is settled. With "convert" the open rest has to come out even.
 * Otherwise nothing may be open there. So a timeline that was accepted never stops in the middle. */
static bool ConvertsEvenly(const TArray<FValue>& Timeline, int64 From, FRest Rest)
{
	int64 Cursor = From;
	for (const FValue& V : Timeline)
	{
		const FRow& B = *AsRow(V);
		const int64 End = Int(B, TEXT("to")), Denominator = Positive(B, TEXT("denominator"), 1, 1000000);
		if (!B.HasField(TEXT("aggregate")))
		{
			if (Rest.Part && Rest.Of != Denominator)
			{
				const int64 Shared = CommonDivisor(Rest.Of, Rest.Part), Parts = Rest.Of / Shared;
				if (!Bool(B, TEXT("convert")) || Denominator % Parts) return false;
				Rest = {Rest.Part / Shared * (Denominator / Parts), Denominator};
			}
			int64 Units = 0;
			AddWork(Rest, End - Cursor, Int(B, TEXT("rate"), 1), Denominator, Units);
		}
		Cursor = End;
	}
	return true;
}

static bool Add(FContext& C, FRow& Account, const TCHAR* Key, int64 Amount)
{
	const int64 Before = Int(Account, Key);
	if (Amount < 0 || Amount > LastTick - Before) return C.Fail(TEXT("overflow"));
	Account.SetNumberField(Key, Before + Amount);
	return true;
}

/** Settle one boundary: the sale if its question still holds, the steps, then debt before income. */
static bool FinishBoundary(FContext& C, FRow& S, const FRow& B, int64 Index, const FRow* Decided)
{
	// Each boundary has chances of its own, however many of them one call settles.
	const FOccasion Fate(C, FString::Printf(TEXT("sim|interval|%s|%s|%lld"), *Str(S, TEXT("interval")), *RunOf(S, TEXT("start")), Index + 1));
	int64 Gross = Int(B, TEXT("gross")), Fee = 0;
	bool bSold = false;
	if (const FRow* Sale = Obj(B, TEXT("sale")))
	{
		const EPass Pass = Decided ? (Bool(*Decided, TEXT("sold")) ? EPass::Yes : EPass::No) : Test(C, *Sale, TEXT("when"), FRow(), TEXT("sale"));
		if (!C.Error.IsEmpty()) return false;
		if (Pass == EPass::Unknown && Str(*Sale, TEXT("on_unknown")) != TEXT("no_sale")) return C.Fail(TEXT("unknown"));
		bSold = Pass == EPass::Yes;
		if (bSold)
		{
			if (!Authored(C, Arr(*Sale, TEXT("actions")), C.Issuer, FRow(), TEXT("sold"))) return false;
			Gross += Int(*Sale, TEXT("gross"));
			Fee = Int(*Sale, TEXT("fee"));
		}
	}
	if (!Authored(C, Arr(B, TEXT("actions")), C.Issuer, FRow(), TEXT("steps"))) return false;
	const int64 Obligations = Int(S, TEXT("debt")) + Int(B, TEXT("due"));
	if (Obligations > LastTick) return C.Fail(TEXT("overflow"));
	const int64 Paid = FMath::Min(Gross - Fee, Obligations), Net = Gross - Fee - Paid;
	FRow& Day = Ensure(Ensure(S, TEXT("days")), LexToString(Int(B, TEXT("day"))));
	for (FRow* Ledger : {&S, &Day})
		if (!Add(C, *Ledger, TEXT("gross"), Gross) || !Add(C, *Ledger, TEXT("fees"), Fee) || !Add(C, *Ledger, TEXT("paid"), Paid) || !Add(C, *Ledger, TEXT("income"), Net) ||
			!Add(C, *Ledger, TEXT("sales"), bSold ? 1 : 0)) return false;
	S.SetNumberField(TEXT("debt"), Obligations - Paid);
	S.SetNumberField(TEXT("index"), Index + 1);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("interval"), Str(S, TEXT("interval")));
	Event->SetNumberField(TEXT("ordinal"), Index + 1);
	Event->SetNumberField(TEXT("logical_at"), Int(B, TEXT("to")));
	Event->SetNumberField(TEXT("day"), Int(B, TEXT("day")));
	Event->SetNumberField(TEXT("gross"), Gross);
	Event->SetNumberField(TEXT("fee"), Fee);
	Event->SetNumberField(TEXT("paid"), Paid);
	Event->SetNumberField(TEXT("income"), Net);
	Event->SetNumberField(TEXT("debt"), Obligations - Paid);
	Event->SetBoolField(TEXT("sold"), bSold);
	if (Decided) Event->SetBoolField(TEXT("decided"), true);
	Report(C, TEXT("simulation_boundary"), Event, FString::Printf(TEXT("%s|%s|%lld"), *Str(S, TEXT("interval")), *RunOf(S, TEXT("start")), Index + 1));
	return C.Error.IsEmpty();
}

/** What a span yields when a provider estimates it. The estimate has to prove itself on the first steps of
 * the span against the sum of the single steps. If it cannot, only the proven steps count, one after another. */
static bool Estimate(FContext& C, FRow& S, const FRow& B, int64 From, int64& To, int64& Units)
{
	const FString Name = Str(B, TEXT("aggregate"));
	const int64 Step = FMath::Max<int64>(1, Int(B, TEXT("step"), 1000));
	// The result of a day has to say which version of the estimate it rests on.
	Ensure(S, TEXT("providers")).SetNumberField(Name, Providers::VersionOf(Name));
	Providers::FQuestions Questions{C};
	auto Ask = [&](int64 Start, int64 End)
	{
		FRow Question;
		Question.SetStringField(TEXT("interval"), Str(S, TEXT("interval")));
		Question.SetNumberField(TEXT("from"), Start);
		Question.SetNumberField(TEXT("to"), End);
		return Questions.Ask(Name, TEXT("yield"), Question);
	};
	const int64 Probe = To - From > Step * MaxProof ? From + Step * MaxProof : To;
	int64 Exact = 0;
	for (int64 At = From; At < Probe; At += Step)
	{
		const auto Part = Ask(At, FMath::Min(At + Step, Probe));
		if (!Part || *Part < 0) return C.Fail(TEXT("unknown"));
		Exact += *Part;
	}
	const auto Whole = Ask(From, Probe);
	if (!Whole || *Whole < 0) return C.Fail(TEXT("unknown"));
	const int64 Error = FMath::Abs(*Whole - Exact);
	FRow& Worst = Ensure(S, TEXT("worst_error"));
	Worst.SetNumberField(Name, FMath::Max(Int(Worst, Name), Error));
	Units = Exact;
	if (Error <= Int(B, TEXT("tolerance")) && Probe < To)
	{
		const auto Rest = Ask(Probe, To);
		if (!Rest || *Rest < 0) return C.Fail(TEXT("unknown"));
		Units += *Rest;
		return true;
	}
	To = Probe;
	return true;
}

/** One step of the cursor: up to the next boundary, or one tick in exact mode. */
static bool MoveCursor(FContext& C, FRow& S, const TArray<FValue>& Timeline, int64 To, const FString& Mode, const FRow* Resolve)
{
	const int64 Index = Int(S, TEXT("index")), Cursor = Int(S, TEXT("cursor"));
	const FRow* Boundary = Timeline.IsValidIndex(int32(Index)) ? AsRow(Timeline[int32(Index)]) : nullptr;
	if (!Boundary) return C.Fail(TEXT("invalid_timeline"));
	const FRow& B = *Boundary;
	const int64 Tick = Int(B, TEXT("to"));
	int64 Next = Mode == TEXT("exact") ? Cursor + 1 : FMath::Min(To, Tick);
	if (Mode == TEXT("pause"))
	{
		// Time that nobody pays for and in which nothing was made. It is named, not lost.
		if (!Add(C, S, TEXT("waived"), Next - Cursor)) return false;
		S.SetNumberField(TEXT("cursor"), Next);
		if (Next == Tick) S.SetNumberField(TEXT("index"), Index + 1);
		return true;
	}
	const int64 Denominator = Positive(B, TEXT("denominator"), 1, 1000000);
	if (!Denominator) return C.Fail(TEXT("invalid_timeline"));
	if (B.HasField(TEXT("aggregate")))
	{
		int64 Units = 0;
		if (!Estimate(C, S, B, Cursor, Next, Units) || !Add(C, S, TEXT("units"), Units)) return false;
	}
	else
	{
		// The conversion was checked when the timeline came. Only waived time can leave another rest, and that stays exact.
		FRest Rest{Int(S, TEXT("carry")), FMath::Max<int64>(1, Int(S, TEXT("denominator"), 1))};
		int64 Units = 0;
		if (!Fits(Next - Cursor, Int(B, TEXT("rate"), 1)) || !AddWork(Rest, Next - Cursor, Int(B, TEXT("rate"), 1), Denominator, Units)) return C.Fail(TEXT("overflow"));
		if (!Add(C, S, TEXT("units"), Units)) return false;
		S.SetNumberField(TEXT("carry"), Rest.Part);
		S.SetNumberField(TEXT("denominator"), Rest.Of);
	}
	S.SetNumberField(TEXT("cursor"), Next);
	const bool bDecided = Resolve && Int(*Resolve, TEXT("ordinal")) == Index + 1;
	return Next != Tick || FinishBoundary(C, S, B, Index, bDecided ? Resolve : nullptr);
}

/** Take the open rest, its unit and the unpaid debt from the interval before this one. */
static bool Continue(FContext& C, const FRow& A, FRow& S, int64 From)
{
	const FString Before = Str(A, TEXT("continues"));
	const bool bLive = Find(*C.Root, TEXT("intervals"), Before) != nullptr;
	const FRow* Old = Known(*C.Root, TEXT("intervals"), Before);
	if (!Old || !Bool(*Old, TEXT("closed")) || Old->HasField(TEXT("continued_by")) || (Old->HasField(TEXT("owner")) && Str(*Old, TEXT("owner")) != C.Issuer)) return C.Fail(TEXT("cannot_continue"));
	if (Int(*Old, TEXT("cursor")) != From || A.HasField(TEXT("overdue"))) return C.Fail(TEXT("cursor_changed"));
	for (const TCHAR* Field : {TEXT("carry"), TEXT("denominator"), TEXT("debt")}) if (Old->HasField(Field)) S.SetNumberField(Field, Int(*Old, Field));
	S.SetStringField(TEXT("continues"), Before);
	Edit(C, bLive ? TEXT("intervals") : TEXT("ended"), bLive ? Before : TEXT("intervals|") + Before).SetStringField(TEXT("continued_by"), Str(A, TEXT("interval")));
	return true;
}

static void Seal(FRow& S, const TArray<FValue>& Timeline)
{
	S.SetStringField(TEXT("digest"), DigestOf(Timeline));
	S.SetNumberField(TEXT("end"), Timeline.Num() && AsRow(Timeline.Last()) ? Int(*AsRow(Timeline.Last()), TEXT("to")) : Int(S, TEXT("cursor")));
}

void CloseInterval(FContext& C, const FString& Key)
{
	FRow& S = Edit(C, TEXT("intervals"), Key);
	if (S.HasField(TEXT("timeline")) && !S.HasField(TEXT("digest"))) Seal(S, TArray<FValue>(Arr(S, TEXT("timeline"))));
	Close(C, TEXT("intervals"), Key, {TEXT("timeline")});
}

static TSharedRef<FRow> Summary(const FRow& S)
{
	auto Out = Clone(S);
	for (const TCHAR* Field : {TEXT("timeline"), TEXT("digest"), TEXT("busy"), TEXT("born"), TEXT("ended"), TEXT("closed_at")}) Out->RemoveField(Field);
	return Out;
}

static void AnnounceInterval(FContext& C, const FRow& S)
{
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("interval"), TEXT("owner"), TEXT("version"), TEXT("cursor"), TEXT("units"), TEXT("gross"), TEXT("fees"), TEXT("paid"), TEXT("income"), TEXT("debt"), TEXT("sales"),
		TEXT("closed"), TEXT("carry"), TEXT("waived")}) if (const FValue V = S.TryGetField(Field)) Event->SetField(Field, V);
	Event->SetNumberField(TEXT("logical_at"), Int(S, TEXT("cursor")));
	Report(C, TEXT("interval_settled"), Event, FString::Printf(TEXT("%s|%s|%lld"), *Str(S, TEXT("interval")), *RunOf(S, TEXT("start")), Int(S, TEXT("cursor"))));
}

// The timeline is immutable once admitted and lies in a row of its own, so a page writes only the totals.
// Exact mode advances one tick per visit. Aggregate mode stops at every observable boundary.
static bool Replay(FContext& C, const FRow& A, const FString& Key, const FRow* Stored)
{
	const int64 From = Int(A, TEXT("from"), Stored ? Int(*Stored, TEXT("cursor")) : 0), Limit = Positive(A, TEXT("limit"), 32, 128);
	const FString Mode = Str(A, TEXT("mode"), TEXT("aggregate"));
	const FRow* Resolve = Obj(A, TEXT("resolve"));
	for (const TCHAR* Field : {TEXT("rate"), TEXT("denominator"), TEXT("actions"), TEXT("gross"), TEXT("due")}) if (A.HasField(Field)) return C.Fail(TEXT("mixed_interval"));
	auto S = Stored ? Clone(*Stored) : MakeShared<FRow>();
	const FString Clock = Str(*S, TEXT("clock"), Str(A, TEXT("clock")));
	const int64 Latest = Horizon(C, Clock), To = Int(A, TEXT("to"), -1);
	if (From < 0 || To < From || To > Latest || !Limit || (Mode != TEXT("exact") && Mode != TEXT("aggregate") && Mode != TEXT("pause")) ||
		!OptionalFields(A, EJson::String, {TEXT("mode")}) || !OptionalIntegers(A, {TEXT("overdue")}, 0, LastTick) || !OptionalIntegers(A, {TEXT("version")}, 1, MAX_int32) ||
		!OptionalIds(A, {TEXT("clock"), TEXT("continues")}) || (Resolve && (!Positive(*Resolve, TEXT("ordinal")) || !Resolve->HasTypedField<EJson::Boolean>(TEXT("sold"))))) return C.Fail(TEXT("invalid_interval"));
	if (S->HasField(TEXT("owner")) && Str(*S, TEXT("owner")) != C.Issuer) return C.Fail(TEXT("interval_owner"));
	if (Bool(*S, TEXT("busy"))) return C.Fail(TEXT("interval_busy"));
	const FRow* Plans = Find(*C.Root, TEXT("timelines"), Key);
	// Earlier releases kept the timeline beside the totals.
	auto Timeline = Plans ? Arr(*Plans, TEXT("steps")) : Arr(*S, TEXT("timeline"));
	const bool bOpened = S->HasField(TEXT("timeline")) || S->HasField(TEXT("digest"));
	if (!bOpened)
	{
		if (S->HasField(TEXT("cursor")) || !ValidateTimeline(A, From)) return C.Fail(TEXT("invalid_timeline"));
		// Every step has to exist now. The boundary that runs it may lie weeks ahead.
		if (const FString Why = BadAuthored(C, A.TryGetField(TEXT("timeline")), TEXT("timeline")); !Why.IsEmpty()) return C.Fail(Why);
		Timeline = Arr(A, TEXT("timeline"));
		S->SetStringField(TEXT("interval"), Key);
		S->SetStringField(TEXT("owner"), C.Issuer);
		S->SetNumberField(TEXT("version"), Int(A, TEXT("version"), 1));
		S->SetNumberField(TEXT("cursor"), From);
		S->SetNumberField(TEXT("debt"), Int(A, TEXT("overdue")));
		S->SetNumberField(TEXT("overdue"), Int(A, TEXT("overdue")));
		if (From) S->SetNumberField(TEXT("start"), From);
		Header(C);
		BeBorn(C, *S);
		if (!Clock.IsEmpty()) S->SetStringField(TEXT("clock"), Clock);
		if (A.HasField(TEXT("continues")))
		{
			if (!Continue(C, A, *S, From)) return false;
			S->SetNumberField(TEXT("overdue"), Int(*S, TEXT("debt")));
		}
		if (!ConvertsEvenly(Timeline, From, {Int(*S, TEXT("carry")), FMath::Max<int64>(1, Int(*S, TEXT("denominator"), 1))})) return C.Fail(TEXT("carry_conversion_required"));
		S->SetStringField(TEXT("digest"), DigestOf(Timeline));
		S->SetNumberField(TEXT("end"), Int(*AsRow(Timeline.Last()), TEXT("to")));
	}
	else
	{
		if (!S->HasField(TEXT("digest"))) Seal(*S, Timeline);
		if ((A.HasField(TEXT("timeline")) && DigestOf(Arr(A, TEXT("timeline"))) != Str(*S, TEXT("digest"))) || Int(A, TEXT("version"), Int(*S, TEXT("version"))) != Int(*S, TEXT("version")) ||
			(!S->HasField(TEXT("continues")) && Int(A, TEXT("overdue"), Int(*S, TEXT("overdue"))) != Int(*S, TEXT("overdue")))) return C.Fail(TEXT("timeline_changed"));
	}
	S->RemoveField(TEXT("timeline"));
	const int64 End = Int(*S, TEXT("end")), Before = Int(*S, TEXT("cursor"));
	if (To > End || From > Before) return C.Fail(TEXT("cursor_changed"));
	const bool bLive = !Bool(*S, TEXT("closed")) || Find(*C.Root, TEXT("intervals"), Key);
	bool bFull = false;
	if (bLive)
	{
		// The steps of a boundary cannot settle the interval that they belong to.
		auto Marker = Clone(*S);
		Marker->SetBoolField(TEXT("busy"), true);
		Table(C, TEXT("intervals")).SetObjectField(Key, Marker);
	}
	for (int32 I = 0; I < Limit && Int(*S, TEXT("cursor")) < To; ++I)
	{
		auto Next = Clone(*S);
		FString Refusal;
		if (!C.Attempt([&] { return MoveCursor(C, *Next, Timeline, To, Mode, Resolve); }, Refusal))
		{
			// The page is full. What is settled so far counts, the next page goes on from here.
			if (!IsNotNow(Refusal, false) || !I) return C.Fail(Refusal);
			bFull = true;
			break;
		}
		S = Next;
	}
	const int64 Cursor = Int(*S, TEXT("cursor"));
	const bool bClosedNow = Cursor == End && !Bool(*S, TEXT("closed"));
	if (bClosedNow) S->SetBoolField(TEXT("closed"), true);
	if (bLive)
	{
		Table(C, TEXT("intervals")).SetObjectField(Key, Clone(*S));
		if (Bool(*S, TEXT("closed")))
		{
			if (Find(*C.Root, TEXT("timelines"), Key)) Table(C, TEXT("timelines")).RemoveField(Key);
			Close(C, TEXT("intervals"), Key);
		}
		else if (!Find(*C.Root, TEXT("timelines"), Key))
		{
			auto Plan = MakeShared<FRow>();
			Plan->SetArrayField(TEXT("steps"), Timeline);
			Table(C, TEXT("timelines")).SetObjectField(Key, Clone(*Plan));
		}
	}
	if (bClosedNow) AnnounceInterval(C, *S);
	C.Output = Summary(*S);
	C.Output->SetNumberField(TEXT("advanced"), Cursor - Before);
	C.Output->SetNumberField(TEXT("remaining"), FMath::Max<int64>(0, To - Cursor));
	C.Output->SetBoolField(TEXT("more"), Cursor < To || bFull);
	return C.Error.IsEmpty();
}

/** One span with its own rate and money. The caller brings every span itself. */
static bool Span(FContext& C, const FRow& A, const FString& Key, const FRow* Stored)
{
	const int64 From = Int(A, TEXT("from"), -1), To = Int(A, TEXT("to"), -1);
	const int64 Denominator = Positive(A, TEXT("denominator"), 1, 1000000), Rate = Int(A, TEXT("rate"), A.HasField(TEXT("rate")) ? -1 : 1);
	const int64 Gross = Int(A, TEXT("gross")), Due = Int(A, TEXT("due"));
	const FString Clock = Stored ? Str(*Stored, TEXT("clock")) : Str(A, TEXT("clock"));
	if (Bool(Stored ? *Stored : A, TEXT("closed"))) return C.Fail(TEXT("cursor_changed"));
	if (From < 0 || To <= From || To > Horizon(C, Clock) || !Denominator || Rate < 0 || Rate > 1000000 || !Fits(To - From, Rate) ||
		!OptionalIntegers(A, {TEXT("gross"), TEXT("due"), TEXT("overdue")}, 0, MAX_int32) || !OptionalFields(A, EJson::Boolean, {TEXT("close")}) ||
		!OptionalIds(A, {TEXT("clock"), TEXT("continues")})) return C.Fail(TEXT("invalid_interval"));
	auto S = Stored ? Clone(*Stored) : MakeShared<FRow>();
	if (S->HasField(TEXT("cursor")) && Int(*S, TEXT("cursor")) != From) return C.Fail(TEXT("cursor_changed"));
	if (!Stored)
	{
		S->SetNumberField(TEXT("start"), From);
		Header(C);
		BeBorn(C, *S);
		if (!Clock.IsEmpty()) S->SetStringField(TEXT("clock"), Clock);
		if (A.HasField(TEXT("continues")))
		{
			auto Input = Clone(A);
			if (!Continue(C, *Input, *S, From)) return false;
		}
	}
	if (Int(*S, TEXT("carry")) && Int(*S, TEXT("denominator")) != Denominator) return C.Fail(TEXT("carry_conversion_required"));
	const int64 Work = Int(*S, TEXT("carry")) + (To - From) * Rate;
	const int64 Units = Int(*S, TEXT("units")) + Work / Denominator, TotalDue = Int(*S, TEXT("debt"), Int(A, TEXT("overdue"))) + Due;
	const int64 Paid = FMath::Min(Gross, TotalDue), Income = Int(*S, TEXT("income")) + Gross - Paid;
	if (Units > LastTick || TotalDue < 0 || TotalDue > LastTick || Income > LastTick) return C.Fail(TEXT("overflow"));
	S->SetNumberField(TEXT("cursor"), To);
	S->SetNumberField(TEXT("units"), Units);
	S->SetNumberField(TEXT("denominator"), Denominator);
	S->SetNumberField(TEXT("carry"), Work % Denominator);
	S->SetNumberField(TEXT("paid"), Paid);
	S->SetNumberField(TEXT("debt"), TotalDue - Paid);
	S->SetNumberField(TEXT("income"), Income);
	S->SetStringField(TEXT("interval"), Key);
	if (Bool(A, TEXT("close"))) S->SetBoolField(TEXT("closed"), true);
	Table(C, TEXT("intervals")).SetObjectField(Key, Clone(*S));
	{
		const FOccasion Fate(C, FString::Printf(TEXT("sim|interval|%s|%s|span|%lld"), *Key, *RunOf(*S, TEXT("start")), From));
		if (!Authored(C, Arr(A, TEXT("actions")), C.Issuer)) return false;
	}
	AnnounceInterval(C, *S);
	if (Bool(*S, TEXT("closed"))) Close(C, TEXT("intervals"), Key);
	C.Output = Summary(*S);
	return C.Error.IsEmpty();
}

static bool SettleInterval(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("interval"));
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Id(Key)) return C.Fail(TEXT("invalid_interval"));
	const FRow* Known_ = Known(*C.Root, TEXT("intervals"), Key);
	if (Known_ && IsDamaged(TEXT("intervals"), Key, *Known_)) return C.Fail(TEXT("damaged_row"));
	if (Known_ && Bool(*Known_, TEXT("dropped"))) return C.Fail(TEXT("cursor_changed"));
	const auto Stored = Known_ ? Clone(*Known_).ToSharedPtr() : nullptr;
	const bool bTimeline = A.HasField(TEXT("timeline")) || (Stored && (Stored->HasField(TEXT("timeline")) || Stored->HasField(TEXT("digest"))));
	return bTimeline ? Replay(C, A, Key, Stored.Get()) : Span(C, A, Key, Stored.Get());
}

bool RegisterIntervals()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_interval"), &ESG::Simulation::SettleInterval, TEXT("host interval:id to:int from:int? rate:int? denominator:count? gross:int? due:int? overdue:int? actions:steps? timeline:array? mode:aggregate|exact|pause? limit:count? version:count? continues:id? clock:id? close:bool? resolve:object? > interval:id cursor:int debt:int units:int? carry:int? paid:int? income:int? closed:bool? advanced:int? remaining:int? more:bool?"));
	return true;
}
}
