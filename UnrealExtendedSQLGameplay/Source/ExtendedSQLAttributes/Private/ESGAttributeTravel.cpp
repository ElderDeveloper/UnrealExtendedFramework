// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeCore.h"
#include "ESGTransfer.h"
#include "ESGWorld.h"
#include "Hash/CityHash.h"

// What a character has trained goes with it when the definitions say so: "travels" on an open value or a pool. Bonuses
// stay with what gives them.
namespace ESGAttributes::Journey
{
using EStage = EESGTransferStage;

static const FJsonObject* Family(const FJsonObject& State, const TCHAR* Name)
{
	const auto* Module = Obj(State, TEXT("attributes"));
	return Module ? Obj(*Module, Name) : nullptr;
}
/** What came along and waits for its owner. */
static const FJsonObject* Unclaimed(const FJsonObject& State, const FString& Holder)
{
	const auto* Carried = Family(State, TEXT("carried"));
	const auto* Row = Carried ? Obj(*Carried, Holder) : nullptr;
	return Row ? Obj(*Row, TEXT("values")) : nullptr;
}
/** The rule for one attribute: of the owner, or of the catalog while the owner is not there. */
static FString TravelRule(const FJsonObject& State, const FJsonObject* Fields, const FString& Name)
{
	const auto* Row = Fields ? Obj(*Fields, Name) : nullptr;
	if (!Row)
		if (const auto* Definitions = Family(State, TEXT("definitions"))) Row = Obj(*Definitions, Name);
	return Row ? Str(*Row, TEXT("travels")) : FString();
}

/** World time in which talents, equipment and effects may still arrive that raise a cap. */
static constexpr int64 Arrival = 10000;

/** Put on an owner what it has brought along. Nobody was hit and nothing was earned here, so nothing speaks. The caps come
 * first. A pool takes its content as it is, never as a share, and gets the rest when a bonus of its cap follows. */
static bool PutOn(FESGContext& C, const FString& OwnerId, const FJsonObject& Values)
{
	auto Fields = [&]() -> FJsonObject& { return Ensure(Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId), TEXT("attributes")); };
	bool bAny = false;
	for (const bool bPools : {false, true})
	{
		TSet<FString> Dirty;
		auto& Rows = Fields();
		for (const FString& Name : World::SortedKeys(Values))
		{
			const auto* Known_ = Obj(Rows, Name);
			if (!Known_ || !Known_->HasField(TEXT("travels")) || Pool(*Known_) != bPools) continue;
			auto& D = Ensure(Rows, Name);
			Dirty.Add(Name);
			if (!bPools)
			{
				D.SetNumberField(TEXT("base"), FMath::Clamp(Round(D, Num(Values, Name)), MinValue(D), Num(D, TEXT("maximum"), NoBound)));
				continue;
			}
			// The calculation brings it into its bounds and to its smallest unit.
			D.SetNumberField(TEXT("amount"), Num(Values, Name));
			if (D.HasField(TEXT("waiting")))
			{
				D.SetStringField(TEXT("waiting"), TEXT("hold"));
				D.SetNumberField(TEXT("given"), Num(Values, Name));
			}
			else if (D.HasField(TEXT("cap_id")))
			{
				auto& Late = Ensure(D, TEXT("arrived"));
				Late.SetNumberField(TEXT("amount"), Num(Values, Name));
				Late.SetNumberField(TEXT("until"), C.Now + Arrival);
			}
		}
		FMoves Silent;
		if (!Dirty.IsEmpty() && !Recalculate(C, OwnerId, &Dirty, Silent)) return false;
		bAny |= !Dirty.IsEmpty();
	}
	if (!bAny) return true;
	auto& Owner = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
	Owner.SetNumberField(TEXT("changes"), Int(Owner, TEXT("changes")) + 1);
	// A reservation for more than what came along gives way, and says so.
	GiveWay(C, OwnerId, Owner);
	return C.Error.IsEmpty();
}
static bool TakeOver(FESGContext& C, const FString& OwnerId)
{
	const auto* Carried = Family(*C.Root, TEXT("carried"));
	const auto* Row = Carried ? Obj(*Carried, OwnerId) : nullptr;
	if (!Row) return true;
	const auto Values = Obj(*Row, TEXT("values")) ? Clone(*Obj(*Row, TEXT("values"))) : MakeShared<FJsonObject>();
	Ensure(C.State(TEXT("attributes")), TEXT("carried")).RemoveField(OwnerId);
	return PutOn(C, OwnerId, *Values);
}
static bool Carry(FESGContext& C, const FJsonObject& A)
{
	const FString OwnerId = Str(A, TEXT("owner"));
	const auto* Values = Obj(A, TEXT("values"));
	if (Restricted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(OwnerId) || !Values) return C.Fail(TEXT("invalid_owner"));
	for (const auto& Pair : Values->Values)
		if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::Number || !Safe(Pair.Value->AsNumber())) return C.Fail(TEXT("invalid_amount"));
	const auto* Owners = OwnerRows(C);
	const auto* Owner = Owners ? Obj(*Owners, OwnerId) : nullptr;
	const bool bHere = Owner && !Owner->HasField(TEXT("quarantine"));
	auto& Carried = Ensure(C.State(TEXT("attributes")), TEXT("carried"));
	Carried.RemoveField(OwnerId);
	// Its owner may be made later, or wait for its definitions. Then it takes over the luggage.
	if (!bHere && Values->Values.Num())
	{
		auto& Row = Ensure(Carried, OwnerId);
		Row.SetObjectField(TEXT("values"), Clone(*Values));
		Row.SetNumberField(TEXT("at"), C.Now);
	}
	if (bHere && !PutOn(C, OwnerId, *Values)) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetBoolField(TEXT("applied"), bHere);
	return true;
}

static FString RecordOf(const FString& Holder) { return FString::Printf(TEXT("attributes_%016llx"), CityHash64(reinterpret_cast<const char*>(*Holder), Holder.Len() * sizeof(TCHAR))); }

static bool Pack(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString&)
{
	const FString Key = RecordOf(Holder);
	const auto* Brought = T.Stage == EStage::Export ? Obj(Records, Key) : nullptr;
	const auto* Data = Brought ? Obj(*Brought, TEXT("data")) : nullptr;
	// What the visited world does not know goes home as it came.
	auto Values = Data && Obj(*Data, TEXT("values")) ? Clone(*Obj(*Data, TEXT("values"))) : MakeShared<FJsonObject>();
	const auto* Owners = Family(State, TEXT("owners"));
	const auto* Owner = Owners ? Obj(*Owners, Holder) : nullptr;
	if (const auto* Fields = Owner ? Obj(*Owner, TEXT("attributes")) : nullptr)
	{
		for (const auto& Pair : Fields->Values)
			if (const auto& D = *Pair.Value->AsObject(); D.HasField(TEXT("travels")) && Bool(D, TEXT("available"), true)) Values->SetNumberField(Pair.Key, Num(D, Pool(D) ? TEXT("amount") : TEXT("base")));
	}
	else if (const auto* Waiting = Unclaimed(State, Holder))
		for (const auto& Pair : Waiting->Values) Values->SetField(Pair.Key, Pair.Value);
	if (Values->Values.IsEmpty()) { Records.RemoveField(Key); return true; }
	auto Record = MakeShared<FJsonObject>();
	Record->SetStringField(TEXT("owner"), T.Character);
	Record->SetStringField(TEXT("kind"), TEXT("attributes"));
	Record->SetNumberField(TEXT("version"), 1);
	Ensure(*Record, TEXT("data")).SetObjectField(TEXT("values"), Values);
	Records.SetObjectField(Key, Record);
	return true;
}
static bool Install(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, const FJsonObject& Records, FList& Steps, FString&)
{
	// At home the rows stay where they are. The character is away, and nobody else uses them.
	if (T.Stage == EStage::Depart || T.Stage == EStage::Cancel) return true;
	const auto* Owners = Family(State, TEXT("owners"));
	const auto* Owner = Owners ? Obj(*Owners, Holder) : nullptr;
	const auto* Fields = Owner ? Obj(*Owner, TEXT("attributes")) : nullptr;
	const auto* Waiting = Unclaimed(State, Holder);
	auto Values = MakeShared<FJsonObject>();
	const auto* Record = Obj(Records, RecordOf(Holder));
	const auto* Data = Record && T.Stage != EStage::Export ? Obj(*Record, TEXT("data")) : nullptr;
	if (const auto* Brought = Data ? Obj(*Data, TEXT("values")) : nullptr)
		for (const FString& Name : World::SortedKeys(*Brought))
		{
			const FString Rule = TravelRule(State, Fields, Name);
			const auto* D = Fields ? Obj(*Fields, Name) : nullptr;
			const bool bHere = D || (Waiting && Waiting->HasField(Name));
			const double Here = D ? Num(*D, Pool(*D) ? TEXT("amount") : TEXT("base")) : Waiting ? Num(*Waiting, Name) : 0, Now = Num(*Brought, Name);
			if (Rule.IsEmpty()) continue;
			// The best of both worlds, where the definition wants it.
			const bool bKeep = T.Stage == EStage::Return && bHere && ((Rule == TEXT("max") && Here >= Now) || (Rule == TEXT("min") && Here <= Now));
			if (!bKeep) Values->SetNumberField(Name, Now);
			else if (!D) Values->SetNumberField(Name, Here);
		}
	if (Values->Values.IsEmpty() && !Waiting) return true;
	auto Step = MakeShared<FJsonObject>();
	Step->SetStringField(TEXT("do"), TEXT("attribute_carry"));
	Step->SetStringField(TEXT("owner"), Holder);
	Step->SetObjectField(TEXT("values"), Values);
	Steps.Add(MakeShared<FJsonValueObject>(Step));
	return true;
}
}

bool ESGAttributes::Unpack(FESGContext& C, const FString& OwnerId) { return Journey::TakeOver(C, OwnerId); }

void RegisterESGAttributeTravel()
{
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_carry"), &ESGAttributes::Journey::Carry, TEXT("host owner:id values:object > applied:bool"));
	FESGPortable Trained;
	Trained.Kinds.Add(TEXT("attributes"), 1);
	Trained.Pack = &ESGAttributes::Journey::Pack;
	Trained.Install = &ESGAttributes::Journey::Install;
	ESG::RegisterPortable(TEXT("attributes"), Trained);
}
