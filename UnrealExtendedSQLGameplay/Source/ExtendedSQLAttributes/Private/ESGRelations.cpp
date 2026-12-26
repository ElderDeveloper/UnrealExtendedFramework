// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGValidation.h"

namespace ESGAttributes
{
using namespace ESG;

bool DefineRelation(FESGContext& C, const FJsonObject& A)
{
	const auto ID = Str(A, TEXT("relation"));
	auto& Definitions = Ensure(C.State(TEXT("attributes")), TEXT("relations"));
	const auto Audience = Str(A, TEXT("audience"), TEXT("participants"));
	if (!Id(ID) || Definitions.HasField(ID) || !OptionalIntegers(A, {TEXT("minimum"),TEXT("maximum"),TEXT("initial")}, -1000000000, 1000000000) ||
		!OptionalFields(A, EJson::Boolean, {TEXT("symmetric")}) || !OptionalFields(A, EJson::Object, {TEXT("decay")}) ||
		!OptionalFields(A, EJson::Array, {TEXT("tiers")}) || !OptionalIds(A, {TEXT("audience")}) ||
		(Audience != TEXT("participants") && Audience != TEXT("everyone") && Audience != TEXT("first")) ||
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
		if (V->Type != EJson::Object || Names.Num() >= 64) return C.Fail(TEXT("invalid_tier"));
		const auto& Tier = *V->AsObject();
		const auto Name = Str(Tier, TEXT("id"));
		const int64 Enter = Int(Tier, TEXT("enter"), MIN_int64);
		if (!Id(Name) || Name == TEXT("none") || Names.Contains(Name) || Enter <= Previous || Enter > High ||
			!OptionalIntegers(Tier, {TEXT("exit")}, Previous, Enter)) return C.Fail(TEXT("invalid_tier"));
		Names.Add(Name);
		Previous = Enter;
	}
	Definitions.SetObjectField(ID, Clone(A));
	return true;
}

static FString TierAt(const FJsonObject& D, int64 Amount, const FString& Prior)
{
	FString Tier = TEXT("none");
	for (const auto& V : Arr(D, TEXT("tiers")))
	{
		const auto& T = *V->AsObject();
		const auto ID = Str(T, TEXT("id"));
		const int64 Enter = Int(T, TEXT("enter"));
		if (Amount >= Enter || (ID == Prior && Amount >= Int(T, TEXT("exit"), Enter))) Tier = ID;
	}
	return Tier;
}

bool Relation(FESGContext& C, const FJsonObject& A)
{
	auto& State = C.State(TEXT("attributes"));
	const auto ID = Str(A, TEXT("relation"));
	const auto* D = Obj(Ensure(State, TEXT("relations")), ID);
	FString First = Str(A, TEXT("first")), Second = Str(A, TEXT("second"));
	if (!D || !Id(First) || !Id(Second) || First == Second) return C.Fail(TEXT("invalid_relation"));
	if (Bool(*D, TEXT("symmetric")) && First.Compare(Second, ESearchCase::CaseSensitive) > 0) Swap(First, Second);
	const auto Audience = Str(*D, TEXT("audience"), TEXT("participants"));
	const bool Visible = Audience == TEXT("everyone") || First == C.Issuer || (Audience == TEXT("participants") && Second == C.Issuer);
	const bool Read = C.Operation == TEXT("attribute_relation");
	if (!Visible && Read) return C.Fail(TEXT("denied"));

	// The scope is the SQL partition. Slash cannot occur within an ID, so the
	// tuple is a stable, collision-free owner even for long endpoint names.
	const FString Key = ID + TEXT("/") + First + TEXT("/") + Second;
	const auto* Links = Obj(State, TEXT("links"));
	const auto* Existing = Links ? Obj(*Links, Key) : nullptr;
	const int64 Revision = Existing ? Int(*Existing, TEXT("revision")) : 0;
	const int64 Initial = Int(*D, TEXT("initial")), Low = Int(*D, TEXT("minimum")), High = Int(*D, TEXT("maximum"), 100);
	int64 Amount = Existing ? Int(*Existing, TEXT("amount")) : Initial;
	FString Tier = Existing ? Str(*Existing, TEXT("tier")) : TierAt(*D, Initial, {});
	int64 Cursor = Existing ? Int(*Existing, TEXT("cursor")) : C.Now;
	int64 Next = Revision;
	if (!Read)
	{
		if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("stale_relation"));
		if (C.Now < Cursor) return C.Fail(TEXT("stale_clock"));
		FJsonObject Change;
		Change.SetStringField(TEXT("relation"), ID);
		Change.SetStringField(TEXT("first"), First);
		Change.SetStringField(TEXT("second"), Second);
		auto Apply = [&](int64 Target)
		{
			if (Amount == Target) return;
			Change.SetNumberField(TEXT("before"), Amount);
			Change.SetNumberField(TEXT("after"), Target);
			Amount = Target;
			const auto NewTier = TierAt(*D, Amount, Tier);
			Change.SetStringField(TEXT("tier"), NewTier);
			C.Emit(TEXT("attribute_relation_changed"), Change);
			if (Tier != NewTier) C.Emit(TEXT("attribute_tier_changed"), Change);
			Tier = NewTier;
		};
		const auto* Decay = Obj(*D, TEXT("decay"));
		const int64 Before = Cursor;
		if (Decay)
		{
			const int64 Period = Int(*Decay, TEXT("every_ms"));
			const int64 Intervals = (C.Now - Cursor) / Period;
			Cursor += Intervals * Period;
			const int64 Toward = Int(*Decay, TEXT("toward"), Initial);
			const int64 Distance = FMath::Abs(Toward - Amount);
			const int64 Step = Int(*Decay, TEXT("amount"));
			// Clamp before multiplying so a very late wake cannot overflow.
			const int64 Applied = Intervals > Distance / Step ? Distance : Intervals * Step;
			Apply(Amount + (Toward > Amount ? Applied : -Applied));
		}
		const bool Gift = C.Operation == TEXT("attribute_relation_change");
		if (Gift)
		{
			if (!A.HasField(TEXT("amount")) || !OptionalIntegers(A, {TEXT("amount")}, -1000000000, 1000000000)) return C.Fail(TEXT("invalid_amount"));
			Apply(FMath::Clamp(Amount + Int(A, TEXT("amount")), Low, High));
		}
		if (Gift || Cursor != Before)
		{
			auto& Link = Ensure(Ensure(State, TEXT("links")), Key);
			Link.SetNumberField(TEXT("cursor"), Cursor);
			Link.SetNumberField(TEXT("revision"), ++Next);
			Link.SetNumberField(TEXT("amount"), Amount);
			Link.SetStringField(TEXT("tier"), Tier);
		}
	}
	if (Visible)
	{
		C.Output->SetNumberField(TEXT("amount"), Amount);
		C.Output->SetStringField(TEXT("tier"), Tier);
		C.Output->SetNumberField(TEXT("revision"), Next);
	}
	return true;
}
}
