// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemWork.h"
#include "ESGPlan.h"

// What a worn item gives. Every grant belongs to one stack, one name and one beneficiary, so removing one
// ring leaves the other alone and a change of level keeps the clock of its effect.
namespace ESGItems
{
bool CheckProviders(FESGContext& C, const FList& Requests)
{
	if (Requests.IsEmpty()) return true;
	TGuardValue<FRow> Save(C.Output,C.Output);
	FJsonObject Check;
	Check.SetArrayField(TEXT("item_grants"),Requests);
	return C.Run(TEXT("effect_check"),Check);
}

static const FJsonObject* LiveEffects(const FESGContext& C)
{
	const auto* Effects = Obj(*C.Root,TEXT("effects"));
	return Effects ? Obj(*Effects,TEXT("live")) : nullptr;
}
static FString GrantId(const FJsonObject& Member)
{
	return Str(Member,TEXT("source")) + TEXT("/") + Str(Member,TEXT("grant")) + TEXT("/") + Str(Member,TEXT("owner"));
}

/** The effect call of one grant, with the numbers that it takes from the stack. */
static bool GrantCall(FStore& S, const FJsonObject& D, const FJsonObject& Stack, const FJsonObject& Grant, FJsonObject& Call)
{
	auto& C = S.C;
	for (const auto* K : {TEXT("effect"),TEXT("strength")}) if (Grant.HasField(K)) Call.SetField(K,Grant.TryGetField(K));
	for (const auto* K : {TEXT("level"),TEXT("copies")})
	{
		double N = 1.;
		if (!Grant.HasField(K)) continue;
		if (!Resolve(C,D,Stack,Grant.TryGetField(K),N)) return false;
		Call.SetNumberField(K,N);
	}
	if (Grant.HasField(TEXT("level_from"))) Call.SetNumberField(TEXT("level"),Num(Stack,TEXT("quality")));
	if (Grant.HasField(TEXT("copies_from"))) Call.SetNumberField(TEXT("copies"),Int(Stack,TEXT("count")));
	if (const auto* Inputs = Obj(Grant,TEXT("inputs")))
		for (const auto& Pair : Inputs->Values)
		{
			double N = 0.;
			if (Pair.Value->Type != EJson::Object) { Ensure(Call,TEXT("inputs")).SetField(Pair.Key,Pair.Value); continue; }
			if (!Resolve(C,D,Stack,Pair.Value,N)) return false;
			Ensure(Call,TEXT("inputs")).SetNumberField(Pair.Key,N);
		}
	if (const auto* Bindings = Obj(Grant,TEXT("inputs_from")))
	{
		const auto* Data = Obj(Stack,TEXT("state"));
		for (const auto& Pair : Bindings->Values)
		{
			const auto Property = Str(*Bindings,FString(*Pair.Key));
			if (!Data || !Data->HasTypedField<EJson::Number>(Property)) return C.Fail(TEXT("missing_grant_input"));
			Ensure(Call,TEXT("inputs")).SetNumberField(Pair.Key,Num(*Data,Property));
		}
	}
	return true;
}

bool Regrant(FStore& S, const TSet<FString>& Stacks, const FRunning* Running)
{
	auto& C = S.C;
	auto Gives = [&](const FString& Item) { const auto* D = S.Definition(Item); return D && Arr(*D,TEXT("gives")).Num() > 0; };
	TArray<FString> Sources;
	for (const auto& Key : Stacks)
	{
		const auto* Row = S.Stack(Key);
		const auto* Before = S.Touched.Find(Key);
		if (Running || (Row && Gives(Str(*Row,TEXT("item")))) || (Before && Before->bExisted && Gives(Before->Item))) Sources.Add(Key);
	}
	if (Sources.IsEmpty()) return true;
	Sources.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	const TSet<FString> Own(Sources);
	TGuardValue<FRow> Save(C.Output,C.Output);
	// The player moved a ring. What it gives, and what it took from somebody else, follows from its definition.
	FAuthorRights Author(C);
	const auto* Attributes = Obj(*C.Root,TEXT("attributes"));
	const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
	TMap<FString,FRow> Wanted;
	TArray<FString> Order;
	for (const auto& Key : Sources)
	{
		const auto* Row = S.Stack(Key);
		if (!Row || S.Usable(*Row) <= 0) continue; // What has spoiled gives nothing, also before it is settled.
		const auto& D = S.DefinitionOf(*Row);
		// The ground and open chests receive nothing, whoever put them there.
		const FString Who = S.Player(S.Root(Str(*Row,TEXT("container"))));
		if (Who.IsEmpty()) continue;
		const bool bBeneficiary = Owners && Obj(*Owners,Who);
		for (const auto& V : Arr(D,TEXT("gives")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_grant"));
			const auto& Grant = *V->AsObject();
			if (!S.InRole(Key,Grant)) continue;
			if (!bBeneficiary)
			{
				// Somebody without attributes may still get them.
				Ensure(S.Family(TEXT("ungiven")),Who);
				break;
			}
			const FString Name = Str(Grant,TEXT("as"),Str(Grant,TEXT("effect"))), Entry = Key + TEXT("/") + Name + TEXT("/") + Who;
			if (!Id(Name)) return C.Fail(TEXT("invalid_grant"));
			if (Wanted.Contains(Entry)) return C.Fail(TEXT("duplicate_grant"));
			auto Call = MakeShared<FJsonObject>();
			if (!GrantCall(S,D,*Row,Grant,*Call)) return false;
			Call->SetStringField(TEXT("owner"),Who);
			Call->SetStringField(TEXT("source"),Key);
			Call->SetStringField(TEXT("grant"),Name);
			Wanted.Add(Entry,Call);
			Order.Add(Entry);
		}
	}
	// What these stacks give now. A repair trusts the live effects, everything else trusts the index.
	TMap<FString,FString> Have;
	const auto* Live = LiveEffects(C);
	if (Running && Live)
		for (const auto& Key : Sources)
			if (const auto* Handles = Running->Find(Key))
				for (const auto& Handle : *Handles)
				{
					const auto* Member = Obj(*Live,Handle);
					if (!Member) continue; // It has ended since.
					if (Have.Contains(GrantId(*Member))) return C.Fail(TEXT("duplicate_grant"));
					Have.Add(GrantId(*Member),Handle);
				}
	TArray<FString> Indexed;
	for (const auto& Pair : S.Rows(TEXT("grants")).Values)
	{
		FString Source, Rest;
		if (!FString(*Pair.Key).Split(TEXT("/"),&Source,&Rest) || !Own.Contains(Source)) continue;
		Indexed.Add(FString(*Pair.Key));
		if (!Running) Have.Add(FString(*Pair.Key),Str(*Pair.Value->AsObject(),TEXT("handle")));
	}
	if (Have.IsEmpty() && Order.IsEmpty() && Indexed.IsEmpty()) return true;
	TArray<FString> Entries, Leaving;
	Have.GetKeys(Entries);
	Entries.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	FList Members;
	for (const auto& Entry : Entries)
	{
		const auto* M = Live ? Obj(*Live,Have[Entry]) : nullptr;
		if (!M) continue;
		if (!Bool(*M,TEXT("equipment_grant")) || Str(*M,TEXT("handle")) != Have[Entry] || GrantId(*M) != Entry) return C.Fail(TEXT("grant_conflict"));
		const auto* Call = Wanted.Find(Entry);
		if (Call && Str(*M,TEXT("effect")) != Str(**Call,TEXT("effect"))) return C.Fail(TEXT("grant_conflict"));
		if (!Call) Leaving.Add(Entry);
		Members.Add(Live->TryGetField(Have[Entry]));
	}
	// Taking one application out of a shared one would change its neighbour. Refuse before anything changes.
	if (!CheckProviders(C,Members)) return false;
	// Every step below may replace the rows of the effects, so they are looked up again each time. Release what leaves before anything new comes, so an exchange can use a full group.
	for (const auto& Entry : Leaving)
	{
		// The end of one effect can take others with it.
		Live = LiveEffects(C);
		const auto* M = Live ? Obj(*Live,Have[Entry]) : nullptr;
		if (!M) continue;
		FJsonObject Old;
		Old.SetStringField(TEXT("handle"),Have[Entry]);
		Old.SetStringField(TEXT("owner"),Str(*M,TEXT("owner")));
		if (!C.Run(TEXT("effect_remove"),Old)) return false;
	}
	for (const auto& Entry : Indexed) if (!Wanted.Contains(Entry)) S.Family(TEXT("grants")).RemoveField(Entry);
	for (const auto& Entry : Order)
	{
		auto& Call = *Wanted.FindChecked(Entry);
		Live = LiveEffects(C);
		const auto* M = Have.Contains(Entry) && Live ? Obj(*Live,Have[Entry]) : nullptr;
		FString Operation = TEXT("effect_apply");
		if (M)
		{
			const bool bChanged = Num(*M,TEXT("level"),1) != Num(Call,TEXT("level"),1) || Num(*M,TEXT("copies"),1) != Num(Call,TEXT("copies"),1) ||
				(Call.HasField(TEXT("inputs")) && !SameField(*M,Call,TEXT("inputs")));
			if (!bChanged && !Running) continue;
			Operation = bChanged ? TEXT("effect_amend") : TEXT("effect_repair_grant");
			Call.SetStringField(TEXT("handle"),Have[Entry]);
		}
		if (!C.Run(Operation,Call) || !C.Output->HasField(TEXT("handle"))) return C.Fail(TEXT("invalid_grant"));
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("owner"),Str(Call,TEXT("owner")));
		for (const auto* K : {TEXT("handle"),TEXT("generation"),TEXT("revision")}) if (C.Output->HasField(K)) Row->SetField(K,C.Output->TryGetField(K));
		S.Family(TEXT("grants")).SetObjectField(Entry,Row);
	}
	return true;
}

/** Somebody who already wears something got attributes only now. Runs at the end of a plan that changed attributes. */
bool GiveLate(FESGContext& C)
{
	const auto* Items = Obj(*C.Root,TEXT("items"));
	const auto* Waiting = Items ? Obj(*Items,TEXT("ungiven")) : nullptr;
	const auto* Attributes = Obj(*C.Root,TEXT("attributes"));
	const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
	if (!Waiting || !Owners) return true;
	TSet<FString> Ready, Stacks;
	for (const auto& Pair : Waiting->Values) if (Obj(*Owners,FString(*Pair.Key))) Ready.Add(FString(*Pair.Key));
	if (Ready.IsEmpty()) return true;
	FStore S(C);
	for (const auto& Pair : S.Rows(TEXT("containers")).Values)
		if (!Pair.Value->AsObject()->HasField(TEXT("parent")) && Ready.Contains(S.Player(FString(*Pair.Key))))
			S.Each(FString(*Pair.Key),[&](const FString& Key, const FEntry& E, const FString&) { if (const auto* D = S.Definition(E.Item); D && Arr(*D,TEXT("gives")).Num()) Stacks.Add(Key); });
	for (const auto& Who : Ready) S.Family(TEXT("ungiven")).RemoveField(Who);
	TArray<FString> Keys = Stacks.Array();
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const auto& Key : Keys)
	{
		// One thing that cannot give its effect now never keeps back the others.
		FString Refusal;
		if (C.Attempt([&] { FStore One(C); return Regrant(One,{Key}); },Refusal)) continue;
		// The pages of the repair go on where this plan cannot.
		if (ESG::IsNotNow(Refusal,false)) { RegrantAll(C); break; }
		C.EmitOwned(TEXT("item_deferred"),FNote().Id(TEXT("kind"),TEXT("grants")).Id(TEXT("stack"),Key).Id(TEXT("reason"),Id(Refusal) ? Refusal : FString(TEXT("refused"))).Row);
	}
	return C.Error.IsEmpty();
}

/** Running effects keep the definition with which they started. Bring these to the present one. */
static bool Follow(FESGContext& C, const TArray<FString>& Handles)
{
	for (const auto& Handle : Handles)
	{
		const auto* Live = LiveEffects(C);
		if (!Live || !Live->HasField(Handle)) continue;
		FJsonObject Step;
		Step.SetStringField(TEXT("handle"),Handle);
		if (!C.Run(TEXT("effect_migrate"),Step)) return false;
		if (const auto* Refused = Obj(*C.Output,TEXT("refused")))
			for (const auto& Pair : Refused->Values) return C.Fail(Str(*Refused,FString(*Pair.Key)));
	}
	return true;
}

/** Renew the grants of one page of stacks. A pass that did not finish keeps its place in the rows and goes on
 * with the next call. One stack that cannot be repaired is reported and does not stop the others. */
static bool ReconcilePage(FESGContext& C, int32 Limit, int32& Done, bool& bMore, FList& Problems)
{
	const bool bFresh = C.IsFresh();
	auto& State = C.State(TEXT("items"));
	const FString After = Str(State,TEXT("regrant_after"));
	if (After.IsEmpty() && Obj(*C.Root,TEXT("effects")) && Obj(*C.Root,TEXT("attributes")))
	{
		TGuardValue<FRow> Save(C.Output,C.Output);
		FJsonObject Prune;
		Prune.SetBoolField(TEXT("prune_missing"),true);
		if (!C.Run(TEXT("effect_repair_grant"),Prune)) return false;
	}
	// Looked up once for the whole page, however many effects run in the world.
	FRunning Running;
	if (const auto* Live = LiveEffects(C))
		for (const auto& Pair : Live->Values)
			if (const auto* M = World::AsRow(Pair.Value); M && Bool(*M,TEXT("equipment_grant"))) Running.FindOrAdd(Str(*M,TEXT("source"))).Add(FString(*Pair.Key));
	TSet<FString> Found;
	{
		FStore S(C);
		TMap<FString,bool> Gives;
		for (const auto& Pair : S.Rows(TEXT("stacks")).Values)
		{
			const FString Item = Str(*Pair.Value->AsObject(),TEXT("item"));
			bool* Known = Gives.Find(Item);
			if (!Known) Known = &Gives.Add(Item,S.Definition(Item) && Arr(*S.Definition(Item),TEXT("gives")).Num() > 0);
			if (*Known) Found.Add(FString(*Pair.Key));
		}
		for (const auto& Pair : Running) Found.Add(Pair.Key);
		for (const auto& Pair : S.Rows(TEXT("grants")).Values)
		{
			FString Source, Rest;
			if (FString(*Pair.Key).Split(TEXT("/"),&Source,&Rest)) Found.Add(Source);
		}
	}
	TArray<FString> Sources;
	for (const auto& Source : Found) if (After.IsEmpty() || Source.Compare(After,ESearchCase::CaseSensitive) > 0) Sources.Add(Source);
	Sources.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	FString Last = After;
	bMore = false;
	for (const auto& Source : Sources)
	{
		if (Done + Problems.Num() >= Limit) { bMore = true; break; }
		FString Refusal;
		auto Repair = [&] { FStore S(C); return Regrant(S,{Source},&Running); };
		bool bRepaired = C.Attempt(Repair,Refusal);
		// The effect may still run as an older definition had it, which let two items share it.
		if (!bRepaired && Refusal == TEXT("incompatible_grant") && Running.Contains(Source)) bRepaired = C.Attempt([&] { return Follow(C,Running[Source]) && Repair(); },Refusal);
		if (bRepaired) ++Done;
		else if (ESG::IsNotNow(Refusal,bFresh && !(Done + Problems.Num()))) { bMore = true; break; }
		else
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("stack"),Source);
			Row->SetStringField(TEXT("reason"),Refusal);
			Problems.Add(Value(Row));
		}
		Last = Source;
	}
	auto& After_ = C.State(TEXT("items"));
	if (bMore)
	{
		After_.SetStringField(TEXT("regrant_after"),Last);
		if (!After_.HasField(TEXT("regrant_since"))) After_.SetNumberField(TEXT("regrant_since"),C.Now);
	}
	else for (const auto* K : {TEXT("regrant_after"),TEXT("regrant_since")}) After_.RemoveField(K);
	return true;
}

void RegrantAll(FESGContext& C)
{
	auto& State = C.State(TEXT("items"));
	State.SetStringField(TEXT("regrant_after"),FString());
	State.SetNumberField(TEXT("regrant_since"),C.Now);
}

bool ReconcileGrants(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	int32 Done = 0;
	bool bMore = false;
	FList Problems;
	if (!ReconcilePage(C,int32(FMath::Clamp<int64>(Int(A,TEXT("limit"),64),1,128)),Done,bMore,Problems)) return false;
	// Nothing could be repaired. Say why instead of reporting success.
	if (!Done && Problems.Num() && !bMore) return C.Fail(Str(*Problems[0]->AsObject(),TEXT("reason")));
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Done);
	C.Output->SetBoolField(TEXT("more"),bMore);
	C.Output->SetArrayField(TEXT("problems"),Problems);
	// A page that has to wait for something else tells nothing. Otherwise every new try would be a change.
	if (!Done && Problems.IsEmpty() && bMore) return true;
	C.EmitOwned(TEXT("item_grants_reconciled"),FNote().Number(TEXT("count"),Done).Number(TEXT("problems"),Problems.Num()).Flag(TEXT("more"),bMore).Row);
	return C.Error.IsEmpty();
}

bool Grants(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const bool Private = C.bResolvedIntent || C.VisibleQuestions;
	if (!OptionalIds(A,{TEXT("owner"),TEXT("stack"),TEXT("grant"),TEXT("effect")})) return C.Fail(TEXT("invalid_grant"));
	if (Private && Str(A,TEXT("owner"),C.Issuer) != C.Issuer) return C.Fail(TEXT("access_denied"));
	const auto& Records = S.Rows(TEXT("grants"));
	const auto* Live = LiveEffects(C);
	int32 Total = 0;
	FList Listed;
	for (const auto& Key : Ordered(Records))
	{
		const auto& Grant = *Obj(Records,Key);
		if (Private && Str(Grant,TEXT("owner")) != C.Issuer) continue;
		if (A.HasField(TEXT("owner")) && Str(A,TEXT("owner")) != Str(Grant,TEXT("owner"))) continue;
		if (A.HasField(TEXT("stack")) && !Key.StartsWith(Str(A,TEXT("stack")) + TEXT("/"))) continue;
		if (A.HasField(TEXT("grant")) && !Key.Contains(TEXT("/") + Str(A,TEXT("grant")) + TEXT("/"))) continue;
		const auto* Member = Live ? Obj(*Live,Str(Grant,TEXT("handle"))) : nullptr;
		if (!Member || !Bool(*Member,TEXT("equipment_grant")) || Key != GrantId(*Member)) return C.Fail(TEXT("grant_conflict"));
		if (A.HasField(TEXT("effect")) && Str(A,TEXT("effect")) != Str(*Member,TEXT("effect"))) continue;
		++Total;
		if (Private) continue;
		auto Row = MakeShared<FJsonObject>();
		for (const auto* Field : {TEXT("owner"),TEXT("source"),TEXT("grant"),TEXT("effect")}) Row->SetStringField(Field,Str(*Member,Field));
		for (const auto* Field : {TEXT("level"),TEXT("copies")}) Row->SetNumberField(Field,Num(*Member,Field,1));
		if (const auto* Inputs = Obj(*Member,TEXT("inputs"))) Row->SetObjectField(TEXT("inputs"),Clone(*Inputs));
		Listed.Add(Value(Row));
	}
	C.Output->SetNumberField(TEXT("count"),Total);
	if (!Private) C.Output->SetArrayField(TEXT("grants"),MoveTemp(Listed));
	return true;
}
}
