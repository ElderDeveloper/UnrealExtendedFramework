// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"
#include "ESGTransfer.h"
#include "Hash/CityHash.h"

// What a character takes home from the runs of another world: goods that were brought out there and money that is
// still due. At home they wait in a finished run of their own and are claimed like everything else.
namespace ESG::Scenarios
{
using EStage = EESGTransferStage;
static constexpr int32 MaxGoods = 512;
static const TCHAR* const GoodsKind = TEXT("scenario_goods");

static FString Named(const TCHAR* Prefix, const FString& Of)
{
	return FString::Printf(TEXT("%s_%016llx"), Prefix, CityHash64(reinterpret_cast<const char*>(*Of), Of.Len() * sizeof(TCHAR)));
}

static bool IsDue(const FRow& S) { return Int(S, TEXT("claim")) > 0 && !Bool(S, TEXT("delivered")) && !S.HasField(TEXT("credit")); }

/** The player who may claim this lot now, or nobody. */
static FString ClaimantOf(const FRow& Root, const FString& Run, const FRow& L)
{
	const FHeld P = Str(L, TEXT("state")) == TEXT("claimable") ? PartOf(Root, Part::Members, Run, Str(L, TEXT("beneficiary"), Str(L, TEXT("owner")))) : FHeld();
	return P ? Str(*P, TEXT("player")) : FString();
}

static bool PackGoods(const FESGTransfer& T, const FString& Holder, const FRow& State, FRow& Records, FString&)
{
	// What waits at home stays there until the character is back.
	if (T.Stage != EStage::Export) return true;
	TArray<FValue> Goods;
	const auto Add = [&Goods](const TCHAR* Field, const FString& Name, const FRow& From, const FString& Origin, int64 Count)
	{
		if (Goods.Num() >= MaxGoods) return;
		auto Row = MakeShared<FRow>();
		Row->SetStringField(Field, Name);
		Row->SetStringField(TEXT("asset"), Str(From, TEXT("asset")));
		Row->SetStringField(TEXT("origin"), Origin);
		Row->SetNumberField(TEXT("count"), Count);
		Goods.Add(MakeShared<FJsonValueObject>(Row));
	};
	if (const FRow* Stakes = Family(State, TEXT("stakes")))
		for (const FString& Key : SortedKeys(*Stakes)) if (const FRow& S = *Obj(*Stakes, Key); Str(S, TEXT("player")) == Holder && IsDue(S)) Add(TEXT("stake"), Key, S, Key, Int(S, TEXT("claim")));
	if (const FRow* Runs = Family(State, TEXT("runs")))
		for (const FString& Run : SortedKeys(*Runs))
			for (const FString& Key : PartsOf(State, Part::Lots, Run))
				if (const FHeld L = PartOf(State, Part::Lots, Run, Key); ClaimantOf(State, Run, *L) == Holder) Add(TEXT("lot"), Run + TEXT("/") + Key, *L, Str(*L, TEXT("origin"), Key), Int(*L, TEXT("count")));
	if (Goods.IsEmpty()) return true;
	auto Record = MakeShared<FRow>();
	Record->SetStringField(TEXT("owner"), T.Character);
	Record->SetStringField(TEXT("kind"), GoodsKind);
	Record->SetNumberField(TEXT("version"), 1);
	Ensure(*Record, TEXT("data")).SetArrayField(TEXT("goods"), Goods);
	Records.SetObjectField(Named(TEXT("goods"), Holder), Record);
	return true;
}

static bool InstallGoods(const FESGTransfer& T, const FString& Holder, const FRow&, const FRow& Records, TArray<FValue>& Steps, FString&)
{
	const FRow* Record = T.Stage == EStage::Export || T.Stage == EStage::Return ? Obj(Records, Named(TEXT("goods"), Holder)) : nullptr;
	const FRow* Data = Record ? Obj(*Record, TEXT("data")) : nullptr;
	if (!Data) return true;
	auto Step = MakeShared<FRow>();
	Step->SetStringField(TEXT("do"), T.Stage == EStage::Export ? TEXT("scenario_hand_over") : TEXT("scenario_receive"));
	Step->SetStringField(TEXT("player"), Holder);
	Step->SetArrayField(TEXT("goods"), Arr(*Data, TEXT("goods")));
	if (T.Stage == EStage::Return)
	{
		Step->SetStringField(TEXT("run"), Named(TEXT("visit"), T.Destination + TEXT("|") + T.TransferId + TEXT("|") + T.Character));
		Step->SetStringField(TEXT("from"), T.Destination);
	}
	Steps.Add(MakeShared<FJsonValueObject>(Step));
	return true;
}

static bool ValidGoods(const FRow& A)
{
	const auto& Goods = Arr(A, TEXT("goods"));
	return A.HasTypedField<EJson::Array>(TEXT("goods")) && Goods.Num() > 0 && Goods.Num() <= MaxGoods && !Goods.ContainsByPredicate([](const FValue& V)
	{
		const FRow* Row = AsRow(V);
		return !Row || !Id(Str(*Row, TEXT("asset"))) || !Id(Str(*Row, TEXT("origin"))) || !Positive(*Row, TEXT("count"), 0, LastTick) || Row->HasField(TEXT("stake")) == Row->HasField(TEXT("lot"));
	});
}

/** The character has left with these goods. Nobody can claim them here any more. */
static bool HandOverGoods(FContext& C, const FRow& A)
{
	const FString Player = Str(A, TEXT("player"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(Player) || !ValidGoods(A)) return C.Fail(TEXT("invalid_goods"));
	for (const auto& Entry : Arr(A, TEXT("goods")))
	{
		const FRow& Row = *AsRow(Entry);
		if (const FString Stake = Str(Row, TEXT("stake")); !Stake.IsEmpty())
		{
			const FHeld S = Hold(Family(*C.Root, TEXT("stakes")), Stake);
			if (!S || Str(*S, TEXT("player")) != Player || !IsDue(*S) || Int(*S, TEXT("claim")) != Int(Row, TEXT("count"))) return C.Fail(TEXT("claim_unavailable"));
			FRow& Next = Ensure(Table(C, TEXT("stakes")), Stake);
			Next.SetBoolField(TEXT("delivered"), true);
			Next.SetStringField(TEXT("state"), TEXT("taken_along"));
			Next.SetNumberField(TEXT("closed_at"), C.Now);
			continue;
		}
		FString Run, Key;
		const FHeld L = Str(Row, TEXT("lot")).Split(TEXT("/"), &Run, &Key) ? PartOf(*C.Root, Part::Lots, Run, Key) : FHeld();
		if (!L || ClaimantOf(*C.Root, Run, *L) != Player || Int(*L, TEXT("count")) != Int(Row, TEXT("count"))) return C.Fail(TEXT("claim_unavailable"));
		FRow& Next = EditPart(C, Part::Lots, Run, Key);
		Next.SetStringField(TEXT("state"), TEXT("taken_along"));
		Next.SetNumberField(TEXT("closed_at"), C.Now);
	}
	C.Output->SetNumberField(TEXT("count"), Arr(A, TEXT("goods")).Num());
	return true;
}

/** Goods from another world wait at home as the result of a finished run. */
static bool Receive(FContext& C, const FRow& A)
{
	const FString Run = Str(A, TEXT("run")), Player = Str(A, TEXT("player")), Traveller = TEXT("traveller");
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(Run) || !Id(Player) || !OptionalIds(A, {TEXT("from")}) || !ValidGoods(A) || FindRun(*C.Root, Run).Head) return C.Fail(TEXT("invalid_goods"));
	auto Head = MakeShared<FRow>();
	Head->SetStringField(TEXT("run"), Run);
	Head->SetStringField(TEXT("state"), TEXT("closed"));
	Head->SetBoolField(TEXT("success"), true);
	for (const TCHAR* Field : {TEXT("seats"), TEXT("quorum"), TEXT("epoch"), TEXT("roster"), TEXT("inventory"), TEXT("objectives")}) Head->SetNumberField(Field, 1);
	for (const TCHAR* Field : {TEXT("start"), TEXT("end"), TEXT("closed_at")}) Head->SetNumberField(Field, C.Now);
	auto Plan = MakeShared<FRow>();
	if (A.HasField(TEXT("from"))) Plan->SetStringField(TEXT("from"), Str(A, TEXT("from")));
	auto P = MakeShared<FRow>();
	for (const auto& Pair : {MakeTuple(TEXT("run"), Run), MakeTuple(TEXT("participant"), Traveller), MakeTuple(TEXT("player"), Player), MakeTuple(TEXT("role"), FString(TEXT("member"))), MakeTuple(TEXT("state"), FString(TEXT("extracted")))})
		P->SetStringField(Pair.Key, Pair.Value);
	for (const TCHAR* Field : {TEXT("admission"), TEXT("life"), TEXT("connection")}) P->SetNumberField(Field, 1);
	P->SetBoolField(TEXT("connected"), true);
	P->SetBoolField(TEXT("final"), true);
	P->SetNumberField(TEXT("closed_at"), C.Now);
	Table(C, TEXT("runs")).SetObjectField(Run, Head);
	Table(C, TEXT("plans")).SetObjectField(Run, Plan);
	PutPart(C, Part::Members, Run, Traveller, P);
	int32 Position = 0;
	for (const auto& Entry : Arr(A, TEXT("goods")))
	{
		const FRow& Row = *AsRow(Entry);
		const FString Key = FString::Printf(TEXT("goods_%d"), ++Position);
		auto L = MakeShared<FRow>();
		for (const auto& Pair : {MakeTuple(TEXT("run"), Run), MakeTuple(TEXT("lot"), Key), MakeTuple(TEXT("origin"), Str(Row, TEXT("origin"))), MakeTuple(TEXT("asset"), Str(Row, TEXT("asset"))), MakeTuple(TEXT("original"), Player),
			MakeTuple(TEXT("owner"), Traveller), MakeTuple(TEXT("beneficiary"), Traveller), MakeTuple(TEXT("kind"), FString(TEXT("cargo"))), MakeTuple(TEXT("state"), FString(TEXT("claimable"))), MakeTuple(TEXT("receipt"), Key)})
			L->SetStringField(Pair.Key, Pair.Value);
		L->SetNumberField(TEXT("count"), Int(Row, TEXT("count")));
		PutPart(C, Part::Lots, Run, Key, L);
	}
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run);
	Event->SetStringField(TEXT("player"), Player);
	if (A.HasField(TEXT("from"))) Event->SetStringField(TEXT("from"), Str(A, TEXT("from")));
	Event->SetNumberField(TEXT("count"), Position);
	C.EmitOwned(TEXT("scenario_goods_arrived"), Event);
	C.Output->SetStringField(TEXT("run"), Run);
	C.Output->SetNumberField(TEXT("count"), Position);
	return C.Error.IsEmpty();
}

void RegisterVisits()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_hand_over"), &HandOverGoods, TEXT("host player:id goods:array > count:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_receive"), &Receive, TEXT("host run:id player:id goods:array from:id? > run:id count:int"));
	FESGPortable Goods;
	Goods.Kinds.Add(GoodsKind, 1);
	Goods.Pack = &PackGoods;
	Goods.Install = &InstallGoods;
	RegisterPortable(TEXT("scenarios"), Goods);
}
}
