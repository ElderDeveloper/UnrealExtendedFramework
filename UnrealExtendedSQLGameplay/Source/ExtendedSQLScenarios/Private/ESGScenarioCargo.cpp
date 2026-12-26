// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"
#include "ESQLSlot.h"

namespace ESG::Scenarios
{
static const FRow* Holder(const FRow& Party, const FString& ID)
{
	const auto* Member = Obj(Party,ID);
	return Member && Standing(*Member) ? Member : nullptr;
}

static void Bump(FRow& Run)
{
	Run.SetNumberField(TEXT("inventory"),Int(Run,TEXT("inventory"),1)+1);
}

static bool Lot(FContext& C, const FRow& A)
{
	auto* R = RunOf(C,A);
	const auto Key = Str(A,TEXT("lot")), Who = Str(A,TEXT("participant")), Kind = Str(A,TEXT("kind"),TEXT("cargo"));
	if (!R || Str(*R,TEXT("state"))!=TEXT("active") || !Id(Key) || !Positive(A,TEXT("count")) ||
		!Id(Str(A,TEXT("asset"))) || !OptionalIds(A,{TEXT("kind"),TEXT("beneficiary"),TEXT("original"),TEXT("provider")}) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("container")}) || (Bool(A,TEXT("container")) && Int(A,TEXT("count"))!=1) ||
		(Kind!=TEXT("cargo") && Kind!=TEXT("personal") && Kind!=TEXT("permanent") && Kind!=TEXT("borrowed") && Kind!=TEXT("temporary")))
		return C.Fail(TEXT("invalid_lot"));
	auto& Party = Ensure(*R,TEXT("party"));
	auto& Lots = Ensure(*R,TEXT("lots"));
	const auto* P = Holder(Party,Who);
	const auto To = Str(A,TEXT("beneficiary"),Who);
	const auto* Beneficiary = Obj(Party,To);
	if (!P || !Beneficiary || Str(*Beneficiary,TEXT("role"))==TEXT("spectator") || Bool(*Beneficiary,TEXT("final")) ||
		Lots.HasField(Key) || Lots.Values.Num()>=256 || (C.bResolvedIntent && C.Issuer!=Str(*P,TEXT("player"))))
		return C.Fail(TEXT("lot_conflict"));
	if (Kind==TEXT("borrowed") && !A.HasField(TEXT("original"))) return C.Fail(TEXT("invalid_lot"));
	auto& L = Ensure(Lots,Key);
	L.SetStringField(TEXT("run"),Str(A,TEXT("run")));
	L.SetStringField(TEXT("lot"),Key);
	L.SetStringField(TEXT("origin"),Key);
	L.SetStringField(TEXT("original"),Str(A,TEXT("original"),Str(*P,TEXT("player"))));
	L.SetStringField(TEXT("owner"),Who);
	L.SetStringField(TEXT("beneficiary"),To);
	L.SetStringField(TEXT("asset"),Str(A,TEXT("asset")));
	L.SetStringField(TEXT("kind"),Kind);
	L.SetStringField(TEXT("state"),TEXT("held"));
	L.SetNumberField(TEXT("count"),Int(A,TEXT("count")));
	L.SetBoolField(TEXT("container"),Bool(A,TEXT("container")));
	if (A.HasField(TEXT("provider"))) L.SetStringField(TEXT("provider"),Str(A,TEXT("provider")));
	Bump(*R);
	return Steps(C,A,TEXT("actions"));
}

// Container links stay within one custody tree. Validate all descendants after
// a move so that a deep subtree cannot smuggle a cycle or exceed the depth cap.
static bool Ancestors(const FRow& Lots, const FRow& L, const FString& Root, bool& Contains)
{
	const auto Who = Str(L,TEXT("owner"));
	auto Parent = Str(L,TEXT("parent"));
	Contains = Str(L,TEXT("lot")) == Root;
	for (int32 Depth=0; !Parent.IsEmpty(); ++Depth)
	{
		const auto* P = Obj(Lots,Parent);
		if (Depth>=16 || !P || !Bool(*P,TEXT("container")) || Str(*P,TEXT("owner"))!=Who ||
			Str(*P,TEXT("state"))!=TEXT("held")) return false;
		Contains |= Parent==Root;
		Parent = Str(*P,TEXT("parent"));
	}
	return true;
}

static bool MoveLot(FContext& C, const FRow& A)
{
	auto* R = RunOf(C,A);
	const auto Key = Str(A,TEXT("lot")), Op = Str(A,TEXT("action")), Who = Str(A,TEXT("participant"));
	if (!R || Str(*R,TEXT("state"))!=TEXT("active") || Int(A,TEXT("inventory"))!=Int(*R,TEXT("inventory")))
		return C.Fail(TEXT("stale_inventory"));
	auto& Lots = Ensure(*R,TEXT("lots"));
	auto& Party = Ensure(*R,TEXT("party"));
	const auto* From = Obj(Party,Who);
	const auto* Current = Obj(Lots,Key);
	if (!From || !Current || Str(*Current,TEXT("state"))!=TEXT("held") || Str(*Current,TEXT("owner"))!=Who ||
		Bool(*From,TEXT("final")) || (Op==TEXT("recover") ? C.bResolvedIntent || Str(*From,TEXT("state"))!=TEXT("fallen") :
			!Standing(*From) || (C.bResolvedIntent && C.Issuer!=Str(*From,TEXT("player"))))) return C.Fail(TEXT("lot_conflict"));
	auto& L = Ensure(Lots,Key);
	if (Op==TEXT("split"))
	{
		const auto New = Str(A,TEXT("new_lot"));
		const int64 N = Positive(A,TEXT("count"));
		if (!Id(New) || Lots.HasField(New) || Lots.Values.Num()>=256 || !N || N>=Int(L,TEXT("count")) || Bool(L,TEXT("container")))
			return C.Fail(TEXT("invalid_split"));
		auto Portion = Clone(L);
		Portion->SetNumberField(TEXT("count"),N);
		Portion->SetStringField(TEXT("lot"),New);
		L.SetNumberField(TEXT("count"),Int(L,TEXT("count"))-N);
		Lots.SetObjectField(New,Portion);
	}
	else if (Op==TEXT("pack") || Op==TEXT("unpack"))
	{
		if (Op==TEXT("unpack")) L.RemoveField(TEXT("parent"));
		else
		{
			const auto Parent = Str(A,TEXT("parent"));
			if (!Id(Parent)) return C.Fail(TEXT("invalid_container"));
			L.SetStringField(TEXT("parent"),Parent);
		}
		for (const auto& Pair : Lots.Values)
		{
			bool Contains = false;
			const auto& Child = *AsRow(Pair.Value);
			if (Str(Child,TEXT("state"))==TEXT("held") && !Ancestors(Lots,Child,Key,Contains))
				return C.Fail(TEXT("invalid_container"));
		}
	}
	else if (Op==TEXT("recover") || Op==TEXT("transfer"))
	{
		const auto To = Str(A,TEXT("to"));
		if (To==Who || !Holder(Party,To)) return C.Fail(TEXT("invalid_holder"));
		TArray<FString> Members;
		for (const auto& Pair : Lots.Values)
		{
			const auto& Child = *AsRow(Pair.Value);
			if (Str(Child,TEXT("state"))!=TEXT("held")) continue;
			bool Contains = Pair.Key==Key;
			if (Child.HasField(TEXT("lot")) && !Ancestors(Lots,Child,Key,Contains)) return C.Fail(TEXT("invalid_container"));
			if (Contains) Members.Add(Pair.Key);
		}
		L.RemoveField(TEXT("parent"));
		for (const auto& Member : Members)
		{
			auto& Item = Ensure(Lots,Member);
			// Older stored lots only recorded owner. Freeze beneficiary before changing custody.
			if (!Item.HasField(TEXT("beneficiary"))) Item.SetStringField(TEXT("beneficiary"),Who);
			Item.SetStringField(TEXT("owner"),To);
			if (Op==TEXT("recover")) Item.SetNumberField(TEXT("recovered_life"),Int(*From,TEXT("life")));
		}
	}
	else if (Op==TEXT("consume") && Str(L,TEXT("kind"))==TEXT("cargo") && !Bool(L,TEXT("container")))
	{
		L.SetStringField(TEXT("state"),TEXT("consumed"));
		L.RemoveField(TEXT("parent"));
	}
	else return C.Fail(TEXT("invalid_cargo_action"));
	Bump(*R);
	if (!Steps(C,A,TEXT("actions"))) return false;
	C.Output->SetNumberField(TEXT("inventory"),Int(*R,TEXT("inventory")));
	return true;
}

bool RecordLoss(FContext& C, FRow& Run, const FRow& P, const FRow& A)
{
	const auto Key = Str(P,TEXT("participant"));
	const auto Life = LexToString(Int(P,TEXT("life")));
	auto& Falls = Ensure(Ensure(Run,TEXT("falls")),Key);
	if (Falls.HasField(Life) || Falls.Values.Num()>=64 || !IdList(A,TEXT("losses")) || !OptionalIds(A,{TEXT("award")}))
		return C.Fail(TEXT("invalid_fall"));
	auto& Record = Ensure(Falls,Life);
	Record.SetNumberField(TEXT("life"),Int(P,TEXT("life")));
	Record.SetNumberField(TEXT("at"),C.Now);
	Record.SetNumberField(TEXT("draw"),Draw(Str(Run,TEXT("run"))+TEXT("|")+LexToString(Int(Ensure(Run,TEXT("definition")),TEXT("seed")))+
		TEXT("|fall|")+Key+TEXT("|")+Life));
	if (A.HasField(TEXT("award"))) Record.SetStringField(TEXT("award"),Str(A,TEXT("award")));
	auto& Eligible = Ensure(Record,TEXT("eligible"));
	auto& Lots = Ensure(Run,TEXT("lots"));
	for (const auto& Pair : Lots.Values)
	{
		const auto& L = *AsRow(Pair.Value);
		if (Str(L,TEXT("owner"))==Key && Str(L,TEXT("kind"),TEXT("cargo"))==TEXT("cargo") &&
			Str(L,TEXT("state"))==TEXT("held") && !Bool(L,TEXT("container"))) Eligible.SetNumberField(Pair.Key,Int(L,TEXT("count")));
	}
	for (const auto& Item : Arr(A,TEXT("losses")))
	{
		if (!Eligible.HasField(Item->AsString())) return C.Fail(TEXT("invalid_loss"));
		auto& L = Ensure(Lots,Item->AsString());
		L.SetStringField(TEXT("state"),TEXT("lost"));
		L.RemoveField(TEXT("parent"));
		L.SetNumberField(TEXT("life"),Int(P,TEXT("life")));
	}
	Record.SetArrayField(TEXT("losses"),Arr(A,TEXT("losses")));
	if (!Arr(A,TEXT("losses")).IsEmpty()) Bump(Run);
	return true;
}

static bool Reveal(FContext& C, const FRow& A)
{
	auto* Run = RunOf(C,A);
	const auto Key = Str(A,TEXT("participant")), Life = LexToString(Int(A,TEXT("life")));
	if (!Run) return C.Fail(TEXT("unknown_run"));
	const auto* P = Obj(Ensure(*Run,TEXT("party")),Key);
	if (!P || Str(*P,TEXT("player"))!=C.Issuer || !Bool(*P,TEXT("connected"))) return C.Fail(TEXT("not_member"));
	auto& Falls = Ensure(Ensure(*Run,TEXT("falls")),Key);
	if (!Obj(Falls,Life)) return C.Fail(TEXT("unknown_fall"));
	auto& Record = Ensure(Falls,Life);
	C.Output = Clone(Record);
	Record.SetBoolField(TEXT("seen"),true);
	return true;
}

static bool InspectLot(FContext& C, const FRow& A)
{
	auto* Run = RunOf(C,A);
	const auto Key = Str(A,TEXT("lot"));
	const auto* Lots = Run ? Obj(*Run,TEXT("lots")) : nullptr;
	const auto* L = Lots ? Obj(*Lots,Key) : nullptr;
	if (!L) return C.Fail(TEXT("lot_unavailable"));
	const auto& Party = *Obj(*Run,TEXT("party"));
	const auto* Owner = Obj(Party,Str(*L,TEXT("owner")));
	const auto* Beneficiary = Obj(Party,Str(*L,TEXT("beneficiary"),Str(*L,TEXT("owner"))));
	const bool Held = Str(*L,TEXT("state"))==TEXT("held");
	if (!Owner || !Beneficiary || !((Str(*Owner,TEXT("player"))==C.Issuer && Bool(*Owner,TEXT("connected")) && Held) ||
		(Str(*Beneficiary,TEXT("player"))==C.Issuer && (!Held || (Bool(*Beneficiary,TEXT("connected")) && !Bool(*Beneficiary,TEXT("final")))))))
		return C.Fail(TEXT("lot_unavailable"));
	for (auto Field : {TEXT("lot"),TEXT("origin"),TEXT("asset"),TEXT("kind"),TEXT("count"),TEXT("state"),TEXT("life"),
		TEXT("recovered_life"),TEXT("receipt")})
		if (L->HasField(Field)) C.Output->SetField(Field,L->TryGetField(Field));
	return true;
}

void Resolve(FContext& C, FRow& Run, FRow& P, const FString& Outcome)
{
	const auto Who = Str(P,TEXT("participant"));
	P.SetStringField(TEXT("state"),Outcome);
	P.SetBoolField(TEXT("final"),true);
	Run.SetNumberField(TEXT("roster"),Int(Run,TEXT("roster"))+1);
	Bump(Run);
	if (Str(Run,TEXT("leader"))==Who) Elect(Run);
	auto& Lots = Ensure(Run,TEXT("lots"));
	for (const auto& Key : SortedKeys(Lots))
	{
		auto& L = Ensure(Lots,Key);
		if (Str(L,TEXT("owner"))!=Who || Str(L,TEXT("state"))!=TEXT("held")) continue;
		const auto Kind = Str(L,TEXT("kind"),TEXT("cargo"));
		const auto State = Kind==TEXT("borrowed") ? TEXT("return_due") : Kind==TEXT("temporary") ? TEXT("revoked") :
			Kind==TEXT("personal") || Kind==TEXT("permanent") ? TEXT("retained") :
			Outcome==TEXT("extracted") ? TEXT("claimable") : TEXT("forfeited");
		L.SetStringField(TEXT("state"),State);
		L.SetStringField(TEXT("receipt"),Key);
		L.RemoveField(TEXT("parent"));
	}
	C.Emit(TEXT("participant_resolved"),P);
}

void CloseMembers(FContext& C, FRow& Run, bool Success)
{
	Run.SetStringField(TEXT("state"),TEXT("closed"));
	Run.SetBoolField(TEXT("success"),Success);
	Run.SetNumberField(TEXT("end"),C.Now);
	auto& Party = Ensure(Run,TEXT("party"));
	for (const auto& Key : SortedKeys(Party))
	{
		auto& P = Ensure(Party,Key);
		if (!Bool(P,TEXT("final"))) Resolve(C,Run,P,Str(P,TEXT("role"))==TEXT("spectator") ?
			TEXT("spectated") : Success && Str(P,TEXT("state"))==TEXT("standing") ? TEXT("extracted") : TEXT("forfeited"));
	}
	for (const auto& Pair : Ensure(Run,TEXT("forks")).Values)
	{
		auto& F = *Pair.Value->AsObject();
		if (Str(F,TEXT("state"))==TEXT("open")) F.SetStringField(TEXT("state"),TEXT("cancelled"));
	}
}

void QueueReturns(FRow& Run, const FString& Destination)
{
	if (Destination.IsEmpty()) return;
	Run.SetStringField(TEXT("destination"),Destination);
	auto& Pending = Ensure(Run,TEXT("returns"));
	for (const auto& Pair : Ensure(Run,TEXT("party")).Values)
	{
		const auto& P = *AsRow(Pair.Value);
		if (Str(P,TEXT("role"))==TEXT("spectator")) continue;
		const auto Player = Str(P,TEXT("player"));
		auto& Entry = Ensure(Pending,Player);
		if (Entry.HasField(TEXT("admission")) && Int(Entry,TEXT("admission"))>=Int(P,TEXT("admission"))) continue;
		Entry.SetStringField(TEXT("participant"),Pair.Key);
		Entry.SetNumberField(TEXT("admission"),Int(P,TEXT("admission")));
		Entry.SetStringField(TEXT("destination"),Destination);
		Entry.SetBoolField(TEXT("recovery"),!Bool(P,TEXT("connected")));
		Entry.SetBoolField(TEXT("pending"),true);
	}
}

static bool Summary(FContext& C,const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (!Run || Str(*Run,TEXT("state"))!=TEXT("closed")) return C.Fail(TEXT("not_closed"));
	const auto Key = Str(A,TEXT("participant"));
	const auto* P = Obj(*Obj(*Run,TEXT("party")),Key);
	if (!P || Str(*P,TEXT("player"))!=C.Issuer) return C.Fail(TEXT("not_member"));
	C.Output->SetBoolField(TEXT("success"),Bool(*Run,TEXT("success")));
	C.Output->SetStringField(TEXT("state"),Str(*P,TEXT("state")));
	C.Output->SetNumberField(TEXT("elapsed"),Int(*Run,TEXT("end"))-Int(*Run,TEXT("start")));
	const auto* Returns = Obj(*Run,TEXT("returns"));
	const auto* Pending = Returns ? Obj(*Returns,C.Issuer) : nullptr;
	if (Pending && Str(*Pending,TEXT("participant"))==Key) C.Output->SetObjectField(TEXT("travel"),Clone(*Pending));
	return true;
}

static bool ReturnHome(FContext& C,const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (!Run || Str(*Run,TEXT("state"))!=TEXT("closed")) return C.Fail(TEXT("not_closed"));
	auto& Returns = Ensure(*Run,TEXT("returns"));
	const auto* Entry = Obj(Returns,C.Issuer);
	if (!Entry || !Bool(*Entry,TEXT("pending")) || Str(*Entry,TEXT("participant"))!=Str(A,TEXT("participant")) ||
		Str(*Entry,TEXT("destination"))!=Str(A,TEXT("destination"))) return C.Fail(TEXT("stale_arrival"));
	auto& Delivered = Ensure(Returns,C.Issuer);
	Delivered.SetBoolField(TEXT("pending"),false);
	if (!Steps(C,A,TEXT("actions"))) return false;
	C.Output = Clone(Delivered);
	C.Output->SetStringField(TEXT("run"),Str(A,TEXT("run")));
	C.Emit(TEXT("scenario_returned"),*C.Output);
	return true;
}

// Prepare the exact preimage and replacement under the same revision as the
// save request. This copy never executes provider actions or publishes events.
static bool PrepareSave(FContext& C,const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (C.bResolvedIntent || !Run || Str(*Run,TEXT("state"))!=TEXT("active") || !OptionalIds(A,{TEXT("destination")}))
		return C.Fail(TEXT("inactive_run"));
	if (const auto* Rounds = Obj(*Run,TEXT("rounds")))
		for (const auto& Pair : Rounds->Values)
		{
			const auto Status = Str(*AsRow(Pair.Value),TEXT("state"));
			if (Status!=TEXT("settled") && Status!=TEXT("void")) return C.Fail(TEXT("round_unresolved"));
		}
	FContext Private;
	Private.Now = C.Now;
	auto Copy = Clone(*Run);
	CloseMembers(Private,*Copy,false);
	if (!Private.Error.IsEmpty()) return C.Fail(Private.Error);
	Copy->SetBoolField(TEXT("abandoned"),true);
	QueueReturns(*Copy,Str(A,TEXT("destination")));
	C.Output->SetStringField(TEXT("scope"),C.Scope);
	C.Output->SetObjectField(TEXT("before"),Clone(*Run));
	C.Output->SetObjectField(TEXT("after"),Copy);
	return true;
}

void RegisterCargo()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_lot"), &ESG::Scenarios::Lot);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_move_lot"), &ESG::Scenarios::MoveLot);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_lot_status"), &ESG::Scenarios::InspectLot);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_reveal"), &ESG::Scenarios::Reveal);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_summary"), &ESG::Scenarios::Summary);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_return"), &ESG::Scenarios::ReturnHome);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_prepare_save"), &ESG::Scenarios::PrepareSave);
}
}

bool ESG::ScenarioSaveCopy(FESQLSlot& Slot,const FESGResult& Prepared)
{
	if (!Prepared.bTerminal || !Prepared.bAccepted || Prepared.Revision<1 || Slot.Transform.Ledger || Slot.Transform.bPreview) return false;
	const auto Data = Parse(Prepared.Output);
	const auto Scope = Str(*Data,TEXT("scope"));
	const auto* Before = Obj(*Data,TEXT("before"));
	const auto* After = Obj(*Data,TEXT("after"));
	if (!Id(Scope) || !Before || !After || !Id(Str(*Before,TEXT("run"))) || Str(*Before,TEXT("run"))!=Str(*After,TEXT("run")) ||
		Str(*Before,TEXT("state"))!=TEXT("active") || Str(*After,TEXT("state"))!=TEXT("closed") || !Bool(*After,TEXT("abandoned"))) return false;
	Slot.bSQLOnly = true;
	auto& Change = Slot.Transform.Statements.AddDefaulted_GetRef();
	Change.Sql = TEXT("UPDATE rule_record SET body=:replacement WHERE scope=:scope AND module='scenarios' AND family='runs' ")
		TEXT("AND entity=:run AND body=:expected AND EXISTS(SELECT 1 FROM rule_scope WHERE scope=:scope AND revision=:revision)");
	Change.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
	Change.Parameters.Add(TEXT("run"),FESQLValue::Text(Str(*Before,TEXT("run"))));
	Change.Parameters.Add(TEXT("revision"),FESQLValue::Integer(Prepared.Revision));
	auto Encoded = [](const FJsonObject& Run)
	{
		FJsonObject Row;
		Row.SetObjectField(TEXT("v"),Clone(Run));
		return FESQLValue::Text(Json(Row));
	};
	Change.Parameters.Add(TEXT("expected"),Encoded(*Before));
	Change.Parameters.Add(TEXT("replacement"),Encoded(*After));
	Change.ExpectedChanges = 1;
	Change.RefusalReason = TEXT("stale_abandonment");
	return true;
}
