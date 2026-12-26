// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTimeline.h"
#include "ESGValidation.h"

namespace ESG::Simulation
{
using namespace ESG::World;
static constexpr int64 MaxExact = 9007199254740991LL;

bool Condition(FContext& C, const FRow& Spec, bool& Pass)
{
	Pass = true;
	if (!Spec.HasField(TEXT("when"))) return true;
	if (!C.Run(TEXT("rule_evaluate"), Spec)) return false;
	const FString Answer = Str(*C.Output, TEXT("answer"));
	if (Answer == TEXT("unknown")) return C.Fail(TEXT("unknown"));
	Pass = Answer == TEXT("true");
	return true;
}

static bool ValidateTimeline(const FRow& A)
{
	const auto& Timeline = Arr(A, TEXT("timeline"));
	if (Timeline.IsEmpty() || Timeline.Num() > 128 || !OptionalIntegers(A, {TEXT("overdue")}, 0, MAX_int32)) return false;
	int64 Previous = 0, PreviousDay = 0;
	for (const auto& V : Timeline)
	{
		const auto* B = AsRow(V);
		if (!B || !OptionalFields(*B, EJson::Boolean, {TEXT("convert")}) ||
			!OptionalIntegers(*B, {TEXT("gross"), TEXT("due"), TEXT("day")}, 0, MAX_int32) ||
			!OptionalIntegers(*B, {TEXT("rate")}, 0, 1000000) || !Positive(*B, TEXT("denominator"), 1, 1000000) ||
			!OptionalFields(*B, EJson::Array, {TEXT("actions")}) || !OptionalFields(*B, EJson::Object, {TEXT("sale")})) return false;
		const int64 End = Int(*B, TEXT("to"), -1);
		const int64 Day = Int(*B, TEXT("day"));
		if (End <= Previous || End - Previous > MAX_int32 || Day < PreviousDay) return false;
		Previous = End;
		PreviousDay = Day;
		if (const auto* Sale = Obj(*B, TEXT("sale")))
		{
			const int64 Gross = Positive(*Sale, TEXT("gross"));
			if (!Gross || !Obj(*Sale, TEXT("when")) || Arr(*Sale, TEXT("actions")).IsEmpty() ||
				!OptionalIntegers(*Sale, {TEXT("fee")}, 0, Gross)) return false;
		}
	}
	return true;
}

static bool Credit(FContext& C, FRow& Account, const FString& Key, int64 Amount)
{
	const int64 Before = Int(Account, Key);
	if (Amount < 0 || Amount > MaxExact - Before) return C.Fail(TEXT("overflow"));
	Account.SetNumberField(Key, Before + Amount);
	return true;
}

static bool FinishBoundary(FContext& C, FRow& S, const FRow& B, int64 Index)
{
	int64 Gross = Int(B, TEXT("gross"));
	int64 Fee = 0;
	bool Sold = false;
	if (const auto* Sale = Obj(B, TEXT("sale")))
	{
		if (!Condition(C, *Sale, Sold)) return false;
		if (Sold)
		{
			if (!Steps(C, *Sale, TEXT("actions"))) return false;
			Gross += Int(*Sale, TEXT("gross"));
			Fee = Int(*Sale, TEXT("fee"));
		}
	}
	if (!Steps(C, B, TEXT("actions"))) return false;
	const int64 Obligations = Int(S, TEXT("debt")) + Int(B, TEXT("due"));
	if (Obligations > MaxExact) return C.Fail(TEXT("overflow"));
	const int64 Paid = FMath::Min(Gross - Fee, Obligations);
	const int64 Net = Gross - Fee - Paid;
	auto& Day = Ensure(Ensure(S, TEXT("days")), LexToString(Int(B, TEXT("day"))));
	for (FRow* Ledger : {&S, &Day})
	{
		if (!Credit(C, *Ledger, TEXT("gross"), Gross) || !Credit(C, *Ledger, TEXT("fees"), Fee) ||
			!Credit(C, *Ledger, TEXT("paid"), Paid) || !Credit(C, *Ledger, TEXT("income"), Net) ||
			!Credit(C, *Ledger, TEXT("sales"), Sold ? 1 : 0)) return false;
	}
	S.SetNumberField(TEXT("debt"), Obligations - Paid);
	S.SetNumberField(TEXT("index"), Index + 1);
	FRow Event;
	Event.SetStringField(TEXT("interval"), Str(S, TEXT("interval")));
	Event.SetNumberField(TEXT("ordinal"), Index + 1);
	Event.SetNumberField(TEXT("logical_at"), Int(B, TEXT("to")));
	Event.SetNumberField(TEXT("day"), Int(B, TEXT("day")));
	Event.SetNumberField(TEXT("gross"), Gross);
	Event.SetNumberField(TEXT("fee"), Fee);
	Event.SetNumberField(TEXT("paid"), Paid);
	Event.SetNumberField(TEXT("income"), Net);
	Event.SetNumberField(TEXT("debt"), Obligations - Paid);
	Event.SetBoolField(TEXT("sold"), Sold);
	C.Emit(TEXT("simulation_boundary"), Event);
	return C.Error.IsEmpty();
}

// The timeline is immutable once admitted. Only a complete boundary can invoke providers.
// Exact mode advances one tick per visit. Aggregate mode stops at every observable boundary.
bool Replay(FContext& C, const FRow& A, FRow& S)
{
	const int64 From = Int(A, TEXT("from"), -1), To = Int(A, TEXT("to"), -1);
	const int64 Limit = Positive(A, TEXT("limit"), 32, 128);
	const FString Mode = Str(A, TEXT("mode"), TEXT("aggregate"));
	for (const TCHAR* Field : {TEXT("rate"), TEXT("denominator"), TEXT("actions"), TEXT("gross"), TEXT("due"), TEXT("sale")})
		if (A.HasField(Field)) return C.Fail(TEXT("mixed_interval"));
	if (From < 0 || To < From || To > C.Now || !Limit || (Mode != TEXT("exact") && Mode != TEXT("aggregate")) ||
		!OptionalFields(A, EJson::String, {TEXT("mode")}) || !OptionalIntegers(A, {TEXT("overdue")}, 0, MAX_int32) ||
		!OptionalIntegers(A, {TEXT("version")}, 1, MAX_int32)) return C.Fail(TEXT("invalid_interval"));
	if (S.HasField(TEXT("owner")) && Str(S, TEXT("owner")) != C.Issuer) return C.Fail(TEXT("interval_owner"));
	if (Bool(S, TEXT("busy"))) return C.Fail(TEXT("interval_busy"));
	if (!S.HasField(TEXT("timeline")))
	{
		if (S.HasField(TEXT("cursor")) || !ValidateTimeline(A)) return C.Fail(TEXT("invalid_timeline"));
		S.SetStringField(TEXT("interval"), Str(A, TEXT("interval")));
		S.SetStringField(TEXT("owner"), C.Issuer);
		S.SetArrayField(TEXT("timeline"), Arr(A, TEXT("timeline")));
		S.SetNumberField(TEXT("version"), Int(A, TEXT("version"), 1));
		S.SetNumberField(TEXT("cursor"), 0);
		S.SetNumberField(TEXT("debt"), Int(A, TEXT("overdue")));
		S.SetNumberField(TEXT("overdue"), Int(A, TEXT("overdue")));
	}
	else if ((A.HasField(TEXT("timeline")) && !FJsonValue::CompareEqual(*A.Values[TEXT("timeline")], *S.Values[TEXT("timeline")])) ||
		Int(A, TEXT("version"), Int(S, TEXT("version"))) != Int(S, TEXT("version")) ||
		Int(A, TEXT("overdue"), Int(S, TEXT("overdue"))) != Int(S, TEXT("overdue"))) return C.Fail(TEXT("timeline_changed"));
	const auto& Timeline = Arr(S, TEXT("timeline"));
	const int64 End = Int(*AsRow(Timeline.Last()), TEXT("to"));
	int64 Cursor = Int(S, TEXT("cursor"));
	if (To > End || From > Cursor) return C.Fail(TEXT("cursor_changed"));
	const int64 Before = Cursor;
	bool ClosedNow = false;
	S.SetBoolField(TEXT("busy"), true);
	for (int32 I = 0; I < Limit && Cursor < To; ++I)
	{
		const int64 Index = Int(S, TEXT("index"));
		if (Index < 0 || Index >= Timeline.Num()) return C.Fail(TEXT("invalid_timeline"));
		const auto& B = *AsRow(Timeline[static_cast<int32>(Index)]);
		const int64 Tick = Int(B, TEXT("to"));
		const int64 Next = Mode == TEXT("exact") ? Cursor + 1 : FMath::Min(To, Tick);
		const int64 Denominator = Int(B, TEXT("denominator"), 1);
		int64 Carry = Int(S, TEXT("carry"));
		if (Carry && Int(S, TEXT("denominator")) != Denominator)
		{
			const int64 Old = Int(S, TEXT("denominator"));
			if (!Bool(B, TEXT("convert")) || Old <= 0 || Carry * Denominator % Old) return C.Fail(TEXT("carry_conversion_required"));
			Carry = Carry * Denominator / Old;
		}
		const int64 Work = Carry + (Next - Cursor) * Int(B, TEXT("rate"), 1);
		if (!Credit(C, S, TEXT("units"), Work / Denominator)) return false;
		S.SetNumberField(TEXT("carry"), Work % Denominator);
		S.SetNumberField(TEXT("denominator"), Denominator);
		S.SetNumberField(TEXT("cursor"), Next);
		Cursor = Next;
		if (Next == Tick && !FinishBoundary(C, S, B, Index)) return false;
		if (Next == End)
		{
			S.SetBoolField(TEXT("closed"), true);
			ClosedNow = true;
		}
	}
	S.RemoveField(TEXT("busy"));
	C.Output = Clone(S);
	C.Output->RemoveField(TEXT("timeline"));
	if (ClosedNow) C.Emit(TEXT("interval_settled"), *C.Output);
	C.Output->SetNumberField(TEXT("advanced"), Cursor - Before);
	C.Output->SetNumberField(TEXT("remaining"), FMath::Max<int64>(0, To - Cursor));
	C.Output->SetBoolField(TEXT("more"), Cursor < To);
	return true;
}
}
