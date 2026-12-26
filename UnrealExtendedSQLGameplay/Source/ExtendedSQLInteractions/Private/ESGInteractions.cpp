// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorld.h"
#include "ESGValidation.h"

namespace ESG::Interactions
{
using namespace ESG::World;

static FRow& Table(FContext& C, const FString& Name)
{
	return Ensure(C.State(TEXT("interactions")), Name);
}

static bool Commands(const FRow& V, const FString& Field)
{
	if (!V.HasField(Field)) return true;
	if (!V.HasTypedField<EJson::Array>(Field) || Arr(V,Field).Num() > 64) return false;
	for (const auto& Step : Arr(V,Field))
	{
		const auto* Row = AsRow(Step);
		if (!Row || (!Row->HasField(TEXT("when")) && !Id(Str(*Row,TEXT("do"))))) return false;
	}
	return true;
}
static bool ValidVerb(const FRow& V)
{
	if (!OptionalIds(V,{TEXT("next"),TEXT("slot"),TEXT("part"),TEXT("role"),TEXT("reason"),TEXT("cue")}) ||
		!OptionalFields(V,EJson::Boolean,{TEXT("parallel"),TEXT("exclusive"),TEXT("hidden"),TEXT("disabled"),TEXT("block"),TEXT("skill"),TEXT("restock")}) ||
		!OptionalFields(V,EJson::String,{TEXT("prompt"),TEXT("quote"),TEXT("icon")}) ||
		!OptionalFields(V,EJson::Number,{TEXT("chance")}) || Num(V,TEXT("chance"),1)<0 || Num(V,TEXT("chance"),1)>1 ||
		!OptionalIntegers(V,{TEXT("seed")},MIN_int32,MAX_int32) || V.HasField(TEXT("seed")) != V.HasField(TEXT("chance")) ||
		!OptionalFields(V,EJson::Object,{TEXT("costs"),TEXT("handoff"),TEXT("session_actions")}) ||
		!OptionalIntegers(V,{TEXT("hold"),TEXT("cooldown"),TEXT("grace")},0,MAX_int32) || !OptionalIntegers(V,{TEXT("priority"),TEXT("order")},MIN_int32,MAX_int32) ||
		!OptionalIntegers(V,{TEXT("period"),TEXT("quota"),TEXT("session_ttl"),TEXT("ttl"),TEXT("max_ttl")},1,MAX_int32) ||
		Int(V,TEXT("max_ttl"),Int(V,TEXT("ttl"),30000)) < Int(V,TEXT("ttl"),30000) ||
		(Bool(V,TEXT("parallel")) && (Bool(V,TEXT("restock")) || Str(V,TEXT("next"),Str(V,TEXT("state"))) != Str(V,TEXT("state")))) ||
		V.HasField(TEXT("session_actions")) != V.HasField(TEXT("session_ttl"))) return false;
	for (const auto* Field : {TEXT("reserve"),TEXT("actions"),TEXT("failure"),TEXT("refund")}) if (!Commands(V,Field)) return false;
	if (const auto* Costs = Obj(V,TEXT("costs")))
	{
		if (Costs->Values.IsEmpty() || Costs->Values.Num() > 64) return false;
		for (const auto& P : Costs->Values) if (!Id(P.Key) || !Positive(*Costs,P.Key)) return false;
	}
	if (const auto* List = Obj(V,TEXT("session_actions")))
	{
		if (List->Values.Num() > 64) return false;
		for (const auto& P : List->Values) if (!Id(P.Key) || !Commands(*List,P.Key)) return false;
	}
	if (const auto* Dest = Obj(V,TEXT("handoff")))
	{
		if (!Id(Str(*Dest,TEXT("destination"))) || !Positive(*Dest,TEXT("ttl")) || !Commands(*Dest,TEXT("actions")) || Arr(*Dest,TEXT("actions")).IsEmpty() ||
			V.HasField(TEXT("session_ttl")) || V.HasField(TEXT("chance")) || Bool(V,TEXT("restock")) || Bool(V,TEXT("skill")) || V.HasField(TEXT("reserve")) || V.HasField(TEXT("refund")) ||
			V.HasField(TEXT("actions")) || Str(V,TEXT("next"),Str(V,TEXT("state"))) != Str(V,TEXT("state"))) return false;
	}
	return true;
}

static bool Listed(const FRow& A, const FString& List, const FString& Value)
{
	for (const auto& Entry : Arr(A,List))
		if (Entry && Entry->Type == EJson::String && Entry->AsString() == Value) return true;
	return false;
}

static bool Typed(const FRow& Schema, const FRow& Values)
{
	for (const auto& Field : Values.Values)
	{
		const auto Type = Str(Schema,Field.Key);
		if (!Id(Field.Key) || !Field.Value) return false;
		if (Type == TEXT("integer"))
		{
			if (Int(Values,Field.Key,MIN_int64) == MIN_int64) return false;
		}
		else if (Type == TEXT("boolean"))
		{
			if (Field.Value->Type != EJson::Boolean) return false;
		}
		else if (Type != TEXT("id") || !Id(Str(Values,Field.Key))) return false;
	}
	return true;
}

// A presentation override is deliberately incapable of changing custody or authorization.
static bool Normalize(FRow& Object, FRow& Verbs)
{
	const auto Kind = Str(Object,TEXT("kind"),TEXT("logical"));
	if (!OptionalIds(Object,{TEXT("kind")}) || !OptionalFields(Object,EJson::Object,{TEXT("types"),TEXT("values"),TEXT("overrides")}) ||
		(Kind != TEXT("placed") && Kind != TEXT("spawned") && Kind != TEXT("logical"))) return false;
	for (const auto* Key : {TEXT("states"),TEXT("parts"),TEXT("public")})
		if (!IdList(Object,Key) || Arr(Object,Key).Num()>64) return false;
	if ((Kind != TEXT("logical") && Arr(Object,TEXT("parts")).IsEmpty()) ||
		(Object.HasField(TEXT("states")) && !Listed(Object,TEXT("states"),Str(Object,TEXT("state"))))) return false;
	const auto& Types = Ensure(Object,TEXT("types"));
	const auto& Values = Ensure(Object,TEXT("values"));
	if (Types.Values.Num()>64 || Types.Values.Num()!=Values.Values.Num() || !Typed(Types,Values)) return false;
	for (const auto& Entry : Arr(Object,TEXT("public")))
		if (!Types.HasField(Entry->AsString())) return false;
	if (const auto* Overrides = Obj(Object,TEXT("overrides")))
	{
		for (const auto& Pair : Overrides->Values)
		{
			const auto* Presentation = AsRow(Pair.Value);
			if (!Presentation || !Obj(Verbs,Pair.Key)) return false;
			auto& Verb = Ensure(Verbs,Pair.Key);
			for (const auto& Field : Presentation->Values)
			{
				if (Field.Key != TEXT("prompt") && Field.Key != TEXT("icon") && Field.Key != TEXT("args")) return false;
				Verb.SetField(Field.Key,Field.Value);
			}
		}
	}
	for (const auto& Pair : Verbs.Values)
	{
		const auto* V = AsRow(Pair.Value);
		if (!V || !IdList(*V,TEXT("args")) || !OptionalFields(*V,EJson::Object,{TEXT("set")}) ||
			(Object.HasField(TEXT("parts")) && !Listed(Object,TEXT("parts"),Str(*V,TEXT("part"))))) return false;
		if (Object.HasField(TEXT("states")) && (!Listed(Object,TEXT("states"),Str(*V,TEXT("state"))) ||
			!Listed(Object,TEXT("states"),Str(*V,TEXT("next"),Str(*V,TEXT("state")))))) return false;
		if (const auto* Changes = Obj(*V,TEXT("set")))
			if (Bool(*V,TEXT("parallel")) || V->HasField(TEXT("handoff")) || !Typed(Types,*Changes)) return false;
		for (const auto& Argument : Arr(*V,TEXT("args")))
			if (!Listed(Object,TEXT("public"),Argument->AsString())) return false;
	}
	return true;
}

static bool RegisterObject(FContext& C, const FRow& A)
{
	const FString Object = Str(A, TEXT("object"));
	const int64 Gen = Positive(A, TEXT("generation"), 1);
	const auto Definition = Clone(A);
	const FRow* Verbs = Obj(*Definition, TEXT("verbs"));
	FRow& Instances = Table(C, TEXT("instances"));
	const FRow* Old = Obj(Instances, Object);
	if (C.bResolvedIntent || !OptionalFields(A,EJson::Object,{TEXT("audience")}) || !OptionalIntegers(A,{TEXT("offer_ttl")},1,MAX_int32) ||
		!Id(Object) || !Gen || !Verbs || Verbs->Values.Num() > 64 || !Id(Str(A, TEXT("state")))) return C.Fail(TEXT("invalid_object"));
	if (Old && (!Bool(*Old, TEXT("removed")) || Int(*Old, TEXT("generation")) >= Gen)) return C.Fail(TEXT("object_in_use"));
	if (!Normalize(*Definition,Ensure(*Definition,TEXT("verbs")))) return C.Fail(TEXT("invalid_definition"));
	for (const auto& Pair : Verbs->Values)
	{
		const FRow* V = AsRow(Pair.Value);
		if (!Id(Pair.Key) || !V || !ValidVerb(*V) || !Id(Str(*V, TEXT("state"))) || !Id(Str(*V, TEXT("next"), Str(*V, TEXT("state"))))
			|| Int(*V, TEXT("hold")) < 0 || Int(*V, TEXT("hold")) > MAX_int32 || !Positive(*V, TEXT("ttl"), 30000)
			|| Int(*V, TEXT("hold")) >= Int(*V, TEXT("ttl"), 30000) || Int(*V, TEXT("cooldown")) < 0 || Int(*V, TEXT("cooldown")) > MAX_int32)
			return C.Fail(TEXT("invalid_verb"));
	}
	Instances.SetObjectField(Object, MakeShared<FRow>());
	FRow& O = Ensure(Instances, Object);
	O.SetStringField(TEXT("kind"),Str(A,TEXT("kind"),TEXT("logical")));
	for (const auto* Field : {TEXT("types"),TEXT("values"),TEXT("parts"),TEXT("states"),TEXT("public")})
		if (Definition->HasField(Field)) O.SetField(Field,Definition->TryGetField(Field));
	if (const auto* Roles = Obj(A,TEXT("audience")))
	{
		if (Roles->Values.Num() > 256) return C.Fail(TEXT("audience_limit"));
		for (const auto& P : Roles->Values) if (!Id(P.Key) || !Id(Str(*Roles,P.Key))) return C.Fail(TEXT("invalid_audience"));
		O.SetObjectField(TEXT("audience"),Clone(*Roles));
		O.SetNumberField(TEXT("access_revision"),1);
		C.Output->SetNumberField(TEXT("access_revision"),1);
	}
	O.SetNumberField(TEXT("offer_ttl"),Int(A,TEXT("offer_ttl"),15000));
	O.SetObjectField(TEXT("verbs"), Clone(*Verbs));
	O.SetStringField(TEXT("state"), Str(A, TEXT("state")));
	O.SetStringField(TEXT("object"), Object);
	O.SetNumberField(TEXT("generation"), Gen);
	O.SetNumberField(TEXT("binding"), 1);
	O.SetNumberField(TEXT("revision"), 1);
	O.SetNumberField(TEXT("cycle"), 1);
	if (Allocation::Load(Table(C,TEXT("bank")),Object) || !Allocation::Configure(Table(C, TEXT("bank")), Object, Gen, Positive(A, TEXT("capacity"), 1))) return C.Fail(TEXT("busy_object"));
	C.Output->SetNumberField(TEXT("generation"), Gen);
	return true;
}

static bool Resource(FContext& C, const FRow& A)
{
	auto& Bank = Table(C,TEXT("bank"));
	const auto Name = Str(A,TEXT("resource"));
	if (C.bResolvedIntent || Allocation::Load(Bank,Name) != 0 || !OptionalIntegers(A,{TEXT("holder_cap")},1,MAX_int32) ||
		!Allocation::Configure(Bank,Name,Positive(A,TEXT("generation"),1),Int(A,TEXT("capacity"),-1))) return C.Fail(TEXT("bad_resource"));
	auto& Row = Ensure(Ensure(Bank,TEXT("buckets")),Name);
	if (A.HasField(TEXT("holder_cap"))) Row.SetNumberField(TEXT("holder_cap"),Int(A,TEXT("holder_cap")));
	else Row.RemoveField(TEXT("holder_cap"));
	return true;
}

static bool Current(const FRow* O, const FRow& A)
{
	return O && !Bool(*O, TEXT("removed")) && Int(*O, TEXT("generation")) == Int(A, TEXT("generation")) && Int(*O, TEXT("revision")) == Int(A, TEXT("revision"));
}

static const FRow* Binding(const FRow& O, const FString& Part)
{
	const auto* Bindings = Obj(O,TEXT("bindings"));
	return Bindings ? Obj(*Bindings,Part) : nullptr;
}

// A provider ID denotes one live endpoint. A reused actor receives a fresh endpoint.
static bool Bind(FContext& C, const FRow& A)
{
	const auto Object = Str(A,TEXT("object")), Part = Str(A,TEXT("part")), Provider = Str(A,TEXT("provider"));
	auto& Rows = Table(C,TEXT("instances"));
	const auto* Existing = Obj(Rows,Object);
	if (C.bResolvedIntent || !Id(Object) || !Id(Part) || !OptionalIds(A,{TEXT("provider")})) return C.Fail(TEXT("invalid_binding"));
	if (!Existing) return C.Fail(TEXT("awaiting_object"));
	if (!Current(Existing,A) || Bool(*Existing,TEXT("retiring")) || !Listed(*Existing,TEXT("parts"),Part) ||
		Int(*Existing,TEXT("binding")) != Int(A,TEXT("binding"))) return C.Fail(TEXT("stale_binding"));
	auto& Row = Ensure(Ensure(Ensure(Rows,Object),TEXT("bindings")),Part);
	const int64 Version = Int(Row,TEXT("part_binding"));
	const auto Old = Str(Row,TEXT("provider"));
	if (Version != Int(A,TEXT("part_binding"),-1)) return C.Fail(TEXT("stale_binding"));
	auto& Owners = Table(C,TEXT("providers"));
	if (!Provider.IsEmpty())
	{
		if (!Old.IsEmpty() || Owners.HasField(Provider) || Bool(*Existing,TEXT("unbound"))) return C.Fail(TEXT("provider_busy"));
		Owners.SetStringField(Provider,Object);
		Row.SetStringField(TEXT("provider"),Provider);
	}
	else
	{
		if (Old.IsEmpty()) return C.Fail(TEXT("stale_binding"));
		Owners.RemoveField(Old);
		Row.RemoveField(TEXT("provider"));
	}
	Row.SetNumberField(TEXT("part_binding"),Version+1);
	C.Output->SetNumberField(TEXT("part_binding"),Version+1);
	return true;
}

static void DetachParts(FContext& C, FRow& O)
{
	if (const auto* Parts = Obj(O,TEXT("bindings")))
		for (const auto& Pair : Parts->Values)
		{
			auto& Row = *Pair.Value->AsObject();
			Table(C,TEXT("providers")).RemoveField(Str(Row,TEXT("provider")));
			Row.RemoveField(TEXT("provider"));
			Row.SetNumberField(TEXT("part_binding"),Int(Row,TEXT("part_binding"))+1);
		}
}

static bool Delegate(FContext& C, const FRow& A)
{
	const auto Object = Str(A,TEXT("object")), Principal = Str(A,TEXT("principal"));
	auto& Rows = Table(C,TEXT("instances"));
	if (C.bResolvedIntent || !Id(Principal) || !Current(Obj(Rows,Object),A) || !OptionalIds(A,{TEXT("performer"),TEXT("assignment")}) ||
		A.HasField(TEXT("performer")) != A.HasField(TEXT("assignment")) || Str(A,TEXT("performer")) == Principal)
		return C.Fail(TEXT("invalid_assignment"));
	auto& Assignments = Ensure(Ensure(Rows,Object),TEXT("assignments"));
	if (Assignments.Values.Num()>=256 && !Assignments.HasField(Principal)) return C.Fail(TEXT("assignment_limit"));
	auto& Row = Ensure(Assignments,Principal);
	const int64 Version = Int(Row,TEXT("version"));
	if (Version != Int(A,TEXT("version"),-1)) return C.Fail(TEXT("stale_assignment"));
	Row.SetNumberField(TEXT("version"),Version+1);
	Row.SetStringField(TEXT("performer"),Str(A,TEXT("performer")));
	Row.SetStringField(TEXT("assignment"),Str(A,TEXT("assignment")));
	C.Output->SetNumberField(TEXT("version"),Version+1);
	return true;
}

static const FRow* Assignment(const FRow& O, const FString& Principal)
{
	const auto* Assignments = Obj(O,TEXT("assignments"));
	return Assignments ? Obj(*Assignments,Principal) : nullptr;
}

static bool Evidence(const FRow& O, const FRow& A, const FString& Principal)
{
	if (A.HasField(TEXT("performer")) || A.HasField(TEXT("assignment")))
	{
		const auto* GrantRow = Assignment(O,Principal);
		if (!GrantRow || !Id(Str(A,TEXT("assignment"))) || Str(A,TEXT("performer")) != Str(*GrantRow,TEXT("performer")) ||
			Str(A,TEXT("assignment")) != Str(*GrantRow,TEXT("assignment"))) return false;
	}
	if (!O.HasField(TEXT("parts"))) return true;
	const auto* Part = Binding(O,Str(A,TEXT("part")));
	return Part && !Bool(O,TEXT("unbound")) && Id(Str(*Part,TEXT("provider"))) && Str(*Part,TEXT("provider")) == Str(A,TEXT("provider")) &&
		Int(*Part,TEXT("part_binding")) == Int(A,TEXT("part_binding")) && Bool(A,TEXT("verified")) &&
		Bool(A,TEXT("reachable")) && Bool(A,TEXT("sight")) && Bool(A,TEXT("route"));
}

// Unloading a support temporarily closes every descendant's offers. Preserve
// links and custody so a matching generation can rebind without a relocation.
static bool Supported(FContext& C, const FRow& O)
{
	const FRow* Child = &O;
	for (int32 Depth = 0; Depth <= 16; ++Depth)
	{
		const FString Parent = Str(*Child, TEXT("support"));
		if (Parent.IsEmpty()) return true;
		const FRow* P = Obj(Table(C, TEXT("instances")), Parent);
		if (!P || Bool(*P, TEXT("removed")) || Bool(*P, TEXT("unbound")) || Bool(*P, TEXT("retiring")) ||
			Int(*Child, TEXT("support_generation")) != Int(*P, TEXT("generation"))) return false;
		Child = P;
	}
	return false;
}

// Public prompts are projections. The host still verifies the trace and issuer.
static bool Visible(const FRow& O, const FString& Issuer)
{
	const auto* Roles = Obj(O,TEXT("audience"));
	return !Roles || Roles->HasField(Issuer);
}

static FString RoleOf(const FRow& O, const FRow& A, const FString& Issuer)
{
	const auto* Roles = Obj(O,TEXT("audience"));
	return Roles ? Str(*Roles,Issuer) : Str(A,TEXT("role"));
}

static int64 Grant(const FRow& O, const FString& Issuer)
{
	const auto* Grants = Obj(O,TEXT("grants"));
	return Grants ? Int(*Grants,Issuer) : 0;
}

static bool Access(FContext& C, const FRow& A)
{
	const auto Key = Str(A,TEXT("object")), Viewer = Str(A,TEXT("viewer"));
	auto& Instances = Table(C,TEXT("instances"));
	if (C.bResolvedIntent || !Id(Viewer) || !OptionalIds(A,{TEXT("role")}) || !Current(Obj(Instances,Key),A)) return C.Fail(TEXT("access_denied"));
	auto& O = Ensure(Instances,Key);
	if (!O.HasField(TEXT("audience")) || Int(A,TEXT("access_revision")) != Int(O,TEXT("access_revision"))) return C.Fail(TEXT("stale_access"));
	auto& Roles = Ensure(O,TEXT("audience"));
	if (A.HasField(TEXT("role")))
	{
		if (!Roles.HasField(Viewer) && Roles.Values.Num() >= 256) return C.Fail(TEXT("audience_limit"));
		Roles.SetStringField(Viewer,Str(A,TEXT("role")));
	}
	else Roles.RemoveField(Viewer);
	const int64 Revision = Int(O,TEXT("access_revision"))+1;
	O.SetNumberField(TEXT("access_revision"),Revision);
	Ensure(O,TEXT("grants")).SetNumberField(Viewer,Revision);
	C.Output->SetNumberField(TEXT("access_revision"),Revision);
	C.Output->SetStringField(TEXT("object"),Key);
	C.Emit(TEXT("interaction_access_changed"),*C.Output);
	return true;
}

static FString SupportStamp(FContext& C, const FRow& O)
{
	FString Stamp;
	const auto* CurrentObject = &O;
	for (int32 Depth=0; Depth<16; ++Depth)
	{
		const auto Parent = Str(*CurrentObject,TEXT("support"));
		if (Parent.IsEmpty()) break;
		CurrentObject = Obj(Table(C,TEXT("instances")),Parent);
		if (!CurrentObject) return TEXT("missing");
		Stamp += Parent + TEXT("|") + LexToString(Int(*CurrentObject,TEXT("generation"))) + TEXT("|") +
			LexToString(Int(*CurrentObject,TEXT("binding"))) + TEXT("|") + LexToString(Int(*CurrentObject,TEXT("revision"))) + TEXT("|");
	}
	return Stamp;
}

static bool RemainsAuthorized(FContext& C, const FRow& O, const FRow& T)
{
	const auto Holder = Str(T,TEXT("holder"));
	if (T.HasField(TEXT("assignment_version")))
	{
		const auto* Row = Assignment(O,Holder);
		if (!Row || Int(*Row,TEXT("version")) != Int(T,TEXT("assignment_version"))) return false;
	}
	if (T.HasField(TEXT("part_binding")))
	{
		const auto* Part = Binding(O,Str(T,TEXT("part")));
		if (!Part || Int(*Part,TEXT("part_binding")) != Int(T,TEXT("part_binding"))) return false;
	}
	return Visible(O,Holder) && Grant(O,Holder) == Int(T,TEXT("grant")) &&
		(!T.HasField(TEXT("ancestors")) || Str(T,TEXT("ancestors")) == SupportStamp(C,O));
}

static bool SameInput(FContext& C, const FRow& O, const FRow& T, const FRow& A)
{
	if (!RemainsAuthorized(C,O,T) || C.Issuer != Str(T,TEXT("holder")) || !Bool(A,TEXT("verified")) || !Evidence(O,A,C.Issuer) ||
		Str(T,TEXT("performer")) != Str(A,TEXT("performer")) || Str(T,TEXT("assignment")) != Str(A,TEXT("assignment"))) return false;
	if (T.HasField(TEXT("role")) && Str(T,TEXT("role")) != RoleOf(O,A,C.Issuer)) return false;
	if (A.HasField(TEXT("role")) && Str(A,TEXT("role")) != RoleOf(O,A,C.Issuer)) return false;
	for (const auto* Name : {TEXT("part"),TEXT("slot"),TEXT("quote")})
		if (T.HasField(Name) && Str(T,Name) != Str(A,Name)) return false;
	for (const auto* Name : {TEXT("object"),TEXT("verb")})
		if (A.HasField(Name) && Str(T,Name) != Str(A,Name)) return false;
	for (const auto* Name : {TEXT("generation"),TEXT("binding"),TEXT("revision")})
		if (A.HasField(Name) && Int(T,Name) != Int(A,Name)) return false;
	return true;
}

static bool Allowed(FContext& C, const FRow& O, const FRow& V, const FRow& A)
{
	return !Bool(O, TEXT("retiring")) && !Bool(O, TEXT("unbound")) && !Bool(V, TEXT("hidden")) && Str(V, TEXT("state")) == Str(O, TEXT("state"))
		&& Visible(O,C.Issuer) && (!A.HasField(TEXT("role")) || Str(A,TEXT("role")) == RoleOf(O,A,C.Issuer))
		&& (Str(V,TEXT("role")).IsEmpty() || Str(V,TEXT("role")) == RoleOf(O,A,C.Issuer))
		&& (Str(V, TEXT("part")).IsEmpty() || Str(V, TEXT("part")) == Str(A, TEXT("part")))
		&& (Str(V, TEXT("slot")).IsEmpty() || Str(V, TEXT("slot")) == Str(A, TEXT("slot")));
}

static void ViewAttempt(FContext& C, const FRow& T)
{
	C.Output = MakeShared<FRow>();
	for (const auto* K : {TEXT("attempt"),TEXT("object"),TEXT("verb"),TEXT("generation"),TEXT("revision"),TEXT("binding"),TEXT("cycle"),TEXT("status"),TEXT("result"),
		TEXT("start"),TEXT("ready"),TEXT("expiry"),TEXT("fence"),TEXT("sequence"),TEXT("finished"),TEXT("resume_by"),TEXT("destination"),TEXT("admission"),TEXT("won")})
		if (T.HasField(K)) C.Output->SetField(K,T.TryGetField(K));
}

static void OfferToken(FContext& C, const FRow& O, const FRow& A, const FString& Verb, FRow& Offer)
{
	const int64 Ttl = Int(O,TEXT("offer_ttl"),15000);
	const int64 End = (C.Now/Ttl+1)*Ttl;
	FString Resources;
	const auto* Definition = Obj(*Obj(O,TEXT("verbs")),Verb);
	const auto* Costs = Obj(*Definition,TEXT("costs"));
	const auto Keys = Costs ? SortedKeys(*Costs) : TArray<FString>{Str(O,TEXT("object"))};
	for (const auto& Key : Keys)
	{
		const auto* ResourceRow = Allocation::BucketOf(Table(C,TEXT("bank")),Key);
		if (ResourceRow)
			Resources += Key+TEXT("|")+LexToString(Int(*ResourceRow,TEXT("generation")))+TEXT("|")+LexToString(Int(*ResourceRow,TEXT("capacity")))+TEXT("|")+
				LexToString(Int(*ResourceRow,TEXT("holder_cap")))+TEXT("|");
	}
	const auto* Delegation = Assignment(O,C.Issuer);
	const FString Stamp = Resources+C.Scope+TEXT("|")+C.Issuer+TEXT("|")+Str(O,TEXT("object"))+TEXT("|")+Verb+TEXT("|")+RoleOf(O,A,C.Issuer)+TEXT("|")+
		Str(A,TEXT("performer"))+TEXT("|")+Str(A,TEXT("assignment"))+TEXT("|")+LexToString(Delegation && A.HasField(TEXT("assignment")) ? Int(*Delegation,TEXT("version")) : 0)+TEXT("|")+
		Str(A,TEXT("provider"))+TEXT("|")+LexToString(Int(A,TEXT("part_binding")))+TEXT("|")+Str(*Definition,TEXT("quote"))+TEXT("|")+
		Str(A,TEXT("part"))+TEXT("|")+Str(A,TEXT("slot"))+TEXT("|")+LexToString(Int(O,TEXT("generation")))+TEXT("|")+LexToString(Int(O,TEXT("revision")))+TEXT("|")+
		LexToString(Int(O,TEXT("binding")))+TEXT("|")+LexToString(Grant(O,C.Issuer))+TEXT("|")+LexToString(End)+TEXT("|")+SupportStamp(C,O);
	// The token detects a superseded presentation. It grants no authority.
	Offer.SetStringField(TEXT("offer"), FString::Printf(TEXT("offer_%08x%08x"),Draw(Stamp,MAX_uint32),Draw(TEXT("offer|")+Stamp,MAX_uint32)));
	Offer.SetNumberField(TEXT("expires"),End);
}

static bool AcquireCosts(FContext& C, const FRow& V, const FString& Object, FRow& Costs)
{
	auto& Bank = Table(C,TEXT("bank"));
	if (const auto* Explicit = Obj(V,TEXT("costs"))) Costs.Values = Explicit->Values;
	else Costs.SetNumberField(Object,1);
	for (const auto& Name : SortedKeys(Costs))
	{
		const auto* ResourceRow = Allocation::BucketOf(Bank,Name);
		if (!ResourceRow) return C.Fail(TEXT("bad_resource"));
		if (Bool(V,TEXT("exclusive"))) Costs.SetNumberField(Name,Int(*ResourceRow,TEXT("capacity")));
		if (ResourceRow->HasField(TEXT("holder_cap")))
		{
			int64 Held = 0;
			if (const auto* Leases = Obj(Bank,TEXT("leases")))
				for (const auto& Pair : Leases->Values)
				{
					const auto& Lease = *Pair.Value->AsObject();
					if (Str(Lease,TEXT("holder")) == C.Issuer)
						if (const auto* HeldCosts = Obj(Lease,TEXT("costs"))) Held += Int(*HeldCosts,Name);
				}
			if (Held + Int(Costs,Name) > Int(*ResourceRow,TEXT("holder_cap"))) return C.Fail(TEXT("holder_limit"));
		}
	}
	return true;
}

static bool WithinLimits(FContext& C, const FRow& O, const FString& Verb, const FRow& V)
{
	const auto* All = Obj(O,TEXT("usage"));
	const auto* User = All ? Obj(*All,C.Issuer) : nullptr;
	const auto* Usage = User ? Obj(*User,Verb) : nullptr;
	if (!Usage) return true;
	if (C.Now < Int(*Usage,TEXT("next"))) return C.Fail(TEXT("cooldown"));
	const int64 Period = Positive(V,TEXT("period"));
	if (Int(*Usage,TEXT("period")) == (Period ? C.Now/Period : 0) && Int(*Usage,TEXT("count")) >= Int(V,TEXT("quota"),MAX_int32))
		return C.Fail(TEXT("quota_exhausted"));
	return true;
}

// Project adapters capture the authorized role, reach and part again at each transition.
static bool Offers(FContext& C, const FRow& A)
{
	const FRow* O = Obj(Table(C, TEXT("instances")), Str(A, TEXT("object")));
	if (!O || Bool(*O,TEXT("removed")) || !Visible(*O,C.Issuer)) return C.Fail(TEXT("unknown_object"));
	if (!OptionalIds(A,{TEXT("role"),TEXT("part"),TEXT("slot")})) return C.Fail(TEXT("invalid_input"));
	if ((A.HasField(TEXT("generation")) && Int(A,TEXT("generation"))!=Int(*O,TEXT("generation"))) ||
		(A.HasField(TEXT("binding")) && Int(A,TEXT("binding"))!=Int(*O,TEXT("binding")))) return C.Fail(TEXT("stale_offer"));
	if (!Evidence(*O,A,C.Issuer)) return C.Fail(TEXT("invalid_evidence"));
	if (!Supported(C, *O)) return C.Fail(TEXT("support_unavailable"));
	const FRow* Verbs = Obj(*O, TEXT("verbs"));
	if (!Verbs) return C.Fail(TEXT("invalid_object"));
	TArray<FString> Names = SortedKeys(*Verbs);
	Names.StableSort([Verbs](const FString& X, const FString& Y)
	{
		const FRow* L = Obj(*Verbs, X);
		const FRow* R = Obj(*Verbs, Y);
		if (Int(*L, TEXT("priority")) != Int(*R, TEXT("priority"))) return Int(*L, TEXT("priority")) > Int(*R, TEXT("priority"));
		return Int(*L, TEXT("order")) < Int(*R, TEXT("order"));
	});
	for (const FString& Key : Names)
	{
		const FRow& V = *Obj(*Verbs, Key);
		if (!Allowed(C,*O,V,A)) continue;
		const FString Gesture = Int(V, TEXT("hold")) ? TEXT("hold") : TEXT("tap");
		if (C.Output->HasField(Gesture) || (Bool(V, TEXT("disabled")) && !Bool(V, TEXT("block")))) continue;
		FRow& Offer = Ensure(*C.Output, Gesture);
		Offer.SetStringField(TEXT("verb"), Key);
		Offer.SetStringField(TEXT("prompt"), Str(V, TEXT("prompt"), Key));
		Offer.SetStringField(TEXT("gesture"),Gesture);
		if (const auto* Values = Obj(*O,TEXT("values")))
			for (const auto& Argument : Arr(V,TEXT("args")))
				Ensure(Offer,TEXT("args")).SetField(Argument->AsString(),Values->TryGetField(Argument->AsString()));
		Offer.SetNumberField(TEXT("duration"), Int(V, TEXT("hold")));
		Offer.SetBoolField(TEXT("disabled"), Bool(V, TEXT("disabled")));
		if (Bool(V,TEXT("disabled")) && V.HasField(TEXT("reason"))) Offer.SetStringField(TEXT("reason"),Str(V,TEXT("reason")));
		if (V.HasField(TEXT("icon"))) Offer.SetStringField(TEXT("icon"),Str(V,TEXT("icon")));
		OfferToken(C,*O,A,Key,Offer);
	}
	C.Output->SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	C.Output->SetNumberField(TEXT("binding"), Int(*O, TEXT("binding")));
	C.Output->SetNumberField(TEXT("revision"), Int(*O, TEXT("revision")));
	C.Output->SetNumberField(TEXT("cycle"), Int(*O, TEXT("cycle")));
	return true;
}

static bool FenceAgain(FContext& C, FRow& T, int64 Until)
{
	auto& Bank = Table(C,TEXT("bank"));
	const auto Key = Str(T,TEXT("attempt"));
	if (!Allocation::Live(Bank,Key,C.Issuer,Int(T,TEXT("fence")),C.Now) || Until <= C.Now || Until > 9007199254740991LL)
		return C.Fail(TEXT("stale_claim"));
	auto& L = Ensure(Ensure(Bank,TEXT("leases")),Key);
	const int64 Fence = Int(Bank,TEXT("sequence"))+1;
	if (Fence > 9007199254740991LL) return C.Fail(TEXT("fence_limit"));
	Bank.SetNumberField(TEXT("sequence"),Fence);
	L.SetNumberField(TEXT("fence"),Fence);
	L.SetNumberField(TEXT("until"),Until);
	T.SetNumberField(TEXT("fence"),Fence);
	T.SetNumberField(TEXT("expiry"),Until);
	T.SetNumberField(TEXT("sequence"),0);
	return true;
}

// Keep only live leases in a durable FIFO. Each inspected lease moves to the
// tail, so continuous arrivals cannot starve older entries after a restart.
static void Enqueue(FContext& C, FRow& Queue, const FString& Key, FRow& T)
{
	const auto Tail = Str(Queue,TEXT("tail"));
	if (Tail.IsEmpty()) Queue.SetStringField(TEXT("head"),Key);
	else Ensure(Table(C,TEXT("attempts")),Tail).SetStringField(TEXT("later"),Key);
	T.SetStringField(TEXT("earlier"),Tail);
	Queue.SetStringField(TEXT("tail"),Key);
	Queue.SetNumberField(TEXT("size"),Int(Queue,TEXT("size"))+1);
}

static FRow& Pending(FContext& C)
{
	auto& Queue = Table(C,TEXT("pending"));
	if (!Queue.HasField(TEXT("size")))
	{
		// One lazy migration for saves from before the expiry queue.
		Queue.SetNumberField(TEXT("size"),0);
		auto& Attempts = Table(C,TEXT("attempts"));
		for (const auto& Key : SortedKeys(Attempts))
			if (Allocation::Lease(Table(C,TEXT("bank")),Key)) Enqueue(C,Queue,Key,Ensure(Attempts,Key));
	}
	return Queue;
}

static void Unlink(FContext& C, FRow& Queue, FRow& T)
{
	const auto Prev = Str(T,TEXT("earlier")), Next = Str(T,TEXT("later"));
	if (Prev.IsEmpty()) Queue.SetStringField(TEXT("head"),Next);
	else Ensure(Table(C,TEXT("attempts")),Prev).SetStringField(TEXT("later"),Next);
	if (Next.IsEmpty()) Queue.SetStringField(TEXT("tail"),Prev);
	else Ensure(Table(C,TEXT("attempts")),Next).SetStringField(TEXT("earlier"),Prev);
	T.RemoveField(TEXT("earlier"));
	T.RemoveField(TEXT("later"));
	Queue.SetNumberField(TEXT("size"),Int(Queue,TEXT("size"))-1);
}

static bool Release(FContext& C, const FString& Key, FRow& Attempt, const FString& Outcome)
{
	auto& Queue = Pending(C);
	if (!Allocation::Release(Table(C, TEXT("bank")), Key, Str(Attempt, TEXT("holder")), Int(Attempt, TEXT("fence")))) return C.Fail(TEXT("lost_claim"));
	Unlink(C,Queue,Attempt);
	auto& Inputs = Table(C,TEXT("activations"));
	if (Inputs.HasField(Key)) Ensure(Inputs,Key).SetBoolField(TEXT("closed"),true);
	Attempt.SetStringField(TEXT("status"), Outcome);
	ViewAttempt(C,Attempt);
	C.Emit(TEXT("claim_released"),*C.Output);
	return true;
}

static bool Begin(FContext& C, const FRow& A)
{
	const FString Object = Str(A, TEXT("object"));
	const FString Key = Str(A, TEXT("attempt"));
	const FString Verb = Str(A, TEXT("verb"));
	const FRow* O = Obj(Table(C, TEXT("instances")), Object);
	FRow& Attempts = Table(C, TEXT("attempts"));
	if (!Id(Key) || Attempts.HasField(Key)) return C.Fail(TEXT("duplicate_attempt"));
	if (!O || !Visible(*O,C.Issuer)) return C.Fail(TEXT("unknown_object"));
	if (!OptionalIds(A,{TEXT("role"),TEXT("part"),TEXT("slot"),TEXT("offer")}) || !OptionalFields(A,EJson::String,{TEXT("quote")})) return C.Fail(TEXT("stale_offer"));
	if (!Current(O, A) || Int(*O, TEXT("binding")) != Int(A, TEXT("binding")) || !Bool(A, TEXT("verified"))) return C.Fail(TEXT("stale_offer"));
	if (!Offers(C, A)) return false;
	const FRow* V = Obj(*Obj(*O, TEXT("verbs")), Verb);
	const FRow* Offer = V ? Obj(*C.Output, Int(*V, TEXT("hold")) ? TEXT("hold") : TEXT("tap")) : nullptr;
	if (!Offer || Str(*Offer, TEXT("verb")) != Verb || Bool(*Offer, TEXT("disabled"))) return C.Fail(TEXT("verb_unavailable"));
	if ((O->HasField(TEXT("audience")) || O->HasField(TEXT("parts")) || A.HasField(TEXT("assignment")) || A.HasField(TEXT("offer"))) &&
		Str(*Offer,TEXT("offer")) != Str(A,TEXT("offer"))) return C.Fail(TEXT("stale_offer"));
	if (!WithinLimits(C,*O,Verb,*V)) return false;
	const int64 Ttl = Positive(*V, TEXT("ttl"), 30000);
	const int64 Max = Positive(*V, TEXT("max_ttl"), Ttl);
	if (Max < Ttl || Str(*V, TEXT("quote")) != Str(A, TEXT("quote"))) return C.Fail(TEXT("quote_changed"));
	FRow Costs;
	if (!AcquireCosts(C,*V,Object,Costs)) return false;
	auto& Queue = Pending(C);
	const int64 Fence = Allocation::Reserve(Table(C, TEXT("bank")), Key, C.Issuer, C.Now + Ttl, Costs);
	if (!Fence) return C.Fail(TEXT("resource_busy"));
	FRow& T = Ensure(Attempts, Key);
	Enqueue(C,Queue,Key,T);
	T.SetStringField(TEXT("attempt"), Key);
	T.SetStringField(TEXT("holder"), C.Issuer);
	T.SetStringField(TEXT("object"), Object);
	T.SetStringField(TEXT("verb"), Verb);
	T.SetStringField(TEXT("status"), TEXT("open"));
	T.SetStringField(TEXT("quote"), Str(A, TEXT("quote")));
	T.SetStringField(TEXT("role"),RoleOf(*O,A,C.Issuer));
	T.SetStringField(TEXT("slot"),Str(A,TEXT("slot")));
	T.SetStringField(TEXT("part"),Str(A,TEXT("part")));
	if (O->HasField(TEXT("parts"))) T.SetNumberField(TEXT("part_binding"),Int(A,TEXT("part_binding")));
	if (A.HasField(TEXT("assignment")))
	{
		T.SetStringField(TEXT("assignment"),Str(A,TEXT("assignment")));
		T.SetStringField(TEXT("performer"),Str(A,TEXT("performer")));
		T.SetNumberField(TEXT("assignment_version"),Int(*Assignment(*O,C.Issuer),TEXT("version")));
	}
	T.SetNumberField(TEXT("grant"),Grant(*O,C.Issuer));
	T.SetStringField(TEXT("ancestors"),SupportStamp(C,*O));
	T.SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	T.SetNumberField(TEXT("revision"), Int(*O, TEXT("revision")));
	T.SetNumberField(TEXT("binding"), Int(*O, TEXT("binding")));
	T.SetNumberField(TEXT("fence"), Fence);
	T.SetNumberField(TEXT("start"), C.Now);
	T.SetNumberField(TEXT("ready"), C.Now + Int(*V, TEXT("hold")));
	T.SetNumberField(TEXT("expiry"), C.Now + Ttl);
	T.SetNumberField(TEXT("limit"), C.Now + Max);
	if (!Steps(C, *V, TEXT("reserve"))) return false;
	ViewAttempt(C,T);
	return true;
}

enum class EUse { Finish, Renew, Cancel, Expire };

static bool Use(FContext& C, const FRow& A, EUse Action)
{
	const FString Key = Str(A, TEXT("attempt"));
	FRow& Attempts = Table(C, TEXT("attempts"));
	if (!Obj(Attempts, Key)) return C.Fail(TEXT("unknown_attempt"));
	FRow& T = Ensure(Attempts, Key);
	const auto Status = Str(T,TEXT("status"));
	const bool Closing = Action == EUse::Cancel || Action == EUse::Expire;
	const bool Expired = C.Now >= Int(T,TEXT("resume_by"),Int(T,TEXT("expiry")));
	if ((Status != TEXT("open") && !(Closing && (Status == TEXT("paused") || Status == TEXT("handoff")))) || Int(A, TEXT("fence")) != Int(T, TEXT("fence")) || (Action == EUse::Expire ? !Expired : Expired || C.Issuer != Str(T, TEXT("holder"))))
		return C.Fail(TEXT("stale_claim"));
	const FString Object = Str(T, TEXT("object"));
	FRow& O = Ensure(Table(C, TEXT("instances")), Object);
	const FString Verb = Str(T, TEXT("verb"));
	const FRow* V = Obj(Ensure(O, TEXT("verbs")), Verb);
	if (!V || Int(T, TEXT("generation")) != Int(O, TEXT("generation"))) return C.Fail(TEXT("object_replaced"));
	if (Closing)
	{
		if (C.bResolvedIntent && C.Issuer != Str(T,TEXT("holder"))) return C.Fail(TEXT("stale_claim"));
		TGuardValue<FString> Payer(C.Issuer,Str(T,TEXT("holder")));
		if (!Release(C, Key, T, Action == EUse::Expire ? TEXT("expired") : TEXT("cancelled")) || !Steps(C, *V, TEXT("refund"))) return false;
		ViewAttempt(C,T);
		return true;
	}
	if (!Current(&O, T) || !Supported(C, O) || Int(O, TEXT("binding")) != Int(T, TEXT("binding")) || !Allowed(C,O,*V,A) || !SameInput(C,O,T,A)
		|| Str(A, TEXT("quote")) != Str(T, TEXT("quote")) || !Allocation::Live(Table(C, TEXT("bank")), Key, C.Issuer, Int(T, TEXT("fence")), C.Now))
		return C.Fail(TEXT("stale_offer"));
	if (Action == EUse::Renew)
	{
		const int64 Until = C.Now + Positive(A, TEXT("ttl"));
		if (Until <= Int(T, TEXT("expiry")) || Until > Int(T, TEXT("limit")) || Int(A, TEXT("sequence")) != Int(T, TEXT("sequence")) + 1) return C.Fail(TEXT("stale_renewal"));
		T.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		T.SetNumberField(TEXT("expiry"), Until);
		Ensure(Ensure(Table(C, TEXT("bank")), TEXT("leases")), Key).SetNumberField(TEXT("until"), Until);
		ViewAttempt(C,T);
		return true;
	}
	if (C.Now < Int(T, TEXT("ready"))) return C.Fail(TEXT("hold_incomplete"));
	FRow& Usage = Ensure(Ensure(O, TEXT("usage")), C.Issuer);
	FRow& U = Ensure(Usage, Verb);
	if (C.Now < Int(U, TEXT("next"))) return C.Fail(TEXT("cooldown"));
	const int64 Period = Positive(*V, TEXT("period"));
	const int64 Window = Period ? C.Now / Period : 0;
	const int64 Count = Int(U, TEXT("period")) == Window ? Int(U, TEXT("count")) : 0;
	if (Count >= Int(*V, TEXT("quota"), MAX_int32)) return C.Fail(TEXT("quota_exhausted"));
	const bool Skill = Bool(*V, TEXT("skill"));
	if (Skill && !A.HasTypedField<EJson::Boolean>(TEXT("success"))) return C.Fail(TEXT("missing_skill_result"));
	bool Won = !Skill || Bool(A,TEXT("success"));
	if (Won && V->HasField(TEXT("chance")))
	{
		const auto Stream = TEXT("interaction_v1|") + C.Scope + TEXT("|") + C.Issuer + TEXT("|") + Key + TEXT("|") +
			LexToString(Int(T,TEXT("generation"))) + TEXT("|") + LexToString(Int(*V,TEXT("seed")));
		const double Roll = double(Draw(Stream,MAX_uint32))/double(MAX_uint32);
		T.SetNumberField(TEXT("draw"),Roll);
		Won = Roll < Num(*V,TEXT("chance"));
	}
	T.SetBoolField(TEXT("won"),Won);
	const FString Next = Won ? Str(*V, TEXT("next"), Str(O, TEXT("state"))) : Str(O, TEXT("state"));
	U.SetNumberField(TEXT("next"), C.Now + Int(*V, TEXT("cooldown")));
	U.SetNumberField(TEXT("period"), Window);
	U.SetNumberField(TEXT("count"), Count + 1);
	if (Won && Bool(*V, TEXT("restock"))) O.SetNumberField(TEXT("cycle"), Int(O, TEXT("cycle")) + 1);
	bool Changed = Next != Str(O, TEXT("state"));
	if (const auto* Changes = Obj(*V,TEXT("set")); Won && Changes)
	{
		auto& Values = Ensure(O,TEXT("values"));
		for (const auto& Pair : Changes->Values)
		{
			const auto Before = Values.TryGetField(Pair.Key);
			if (!Before || !FJsonValue::CompareEqual(*Before,*Pair.Value)) Changed = true;
			Values.SetField(Pair.Key,Pair.Value);
		}
	}
	O.SetStringField(TEXT("state"), Next);
	if (!Bool(*V,TEXT("parallel"))) O.SetNumberField(TEXT("revision"), Int(O, TEXT("revision")) + 1);
	T.SetStringField(TEXT("result"), Next);
	T.SetNumberField(TEXT("cycle"), Int(O, TEXT("cycle")));
	T.SetNumberField(TEXT("finished"), C.Now);
	if (Won && V->HasField(TEXT("session_ttl")))
	{
		if (!FenceAgain(C,T,C.Now+Int(*V,TEXT("session_ttl")))) return false;
		T.SetStringField(TEXT("status"),TEXT("session"));
		T.SetNumberField(TEXT("revision"),Int(O,TEXT("revision")));
	}
	else if (const auto* Dest = Obj(*V,TEXT("handoff")); Won && Dest)
	{
		if (!FenceAgain(C,T,C.Now+Int(*Dest,TEXT("ttl")))) return false;
		T.SetStringField(TEXT("status"),TEXT("handoff"));
		T.SetStringField(TEXT("destination"),Str(*Dest,TEXT("destination")));
		T.SetNumberField(TEXT("revision"),Int(O,TEXT("revision")));
	}
	else if (!Release(C, Key, T, Won ? TEXT("committed") : TEXT("failed"))) return false;
	if (!Steps(C, *V, Won ? TEXT("actions") : TEXT("failure"))) return false;
	ViewAttempt(C,T);
	auto Event = Clone(*C.Output);
	Event->SetStringField(TEXT("holder"),C.Issuer);
	Event->SetStringField(TEXT("performer"),Str(T,TEXT("performer"),C.Issuer));
	C.Emit(TEXT("object_used"), *Event);
	if (Changed) C.Emit(TEXT("state_changed"), *Event);
	if (V->HasField(TEXT("cue")))
	{
		O.SetStringField(TEXT("cue"),Str(*V,TEXT("cue")));
		O.SetNumberField(TEXT("cue_sequence"),Int(O,TEXT("cue_sequence"))+1);
		O.SetNumberField(TEXT("cue_binding"),Int(O,TEXT("binding")));
		O.SetStringField(TEXT("cue_part"),Str(T,TEXT("part")));
		O.SetNumberField(TEXT("cue_part_binding"),Int(T,TEXT("part_binding")));
		O.SetStringField(TEXT("cue_support"),SupportStamp(C,O));
	}
	return true;
}

static bool Commit(FContext& C, const FRow& A) { return Use(C, A, EUse::Finish); }
static bool Cancel(FContext& C, const FRow& A) { return Use(C, A, EUse::Cancel); }
static bool Renew(FContext& C, const FRow& A) { return Use(C, A, EUse::Renew); }
static bool Expire(FContext& C, const FRow& A) { return Use(C, A, EUse::Expire); }

static bool Outcome(FContext& C, const FRow& A)
{
	const FRow* T = Obj(Table(C, TEXT("attempts")), Str(A, TEXT("attempt")));
	if (!T || Str(*T, TEXT("holder")) != C.Issuer) return C.Fail(TEXT("unknown_attempt"));
	const auto* O = Obj(Table(C,TEXT("instances")),Str(*T,TEXT("object")));
	if (!O || Bool(*O,TEXT("removed")) || Int(*O,TEXT("generation")) != Int(*T,TEXT("generation")) || !RemainsAuthorized(C,*O,*T))
		return C.Fail(TEXT("unknown_attempt"));
	ViewAttempt(C,*T);
	return true;
}


static bool Disconnect(FContext& C, const FRow& A)
{
	const auto Key = Str(A,TEXT("attempt"));
	auto& Attempts = Table(C,TEXT("attempts"));
	const auto* Existing = Obj(Attempts,Key);
	if (!Existing || Str(*Existing,TEXT("holder")) != C.Issuer || Int(*Existing,TEXT("fence")) != Int(A,TEXT("fence")) ||
		C.Now >= Int(*Existing,TEXT("expiry"))) return C.Fail(TEXT("stale_claim"));
	auto& T = Ensure(Attempts,Key);
	const auto Status = Str(T,TEXT("status"));
	if (Status == TEXT("session")) return Release(C,Key,T,TEXT("closed"));
	if (Status == TEXT("handoff")) return Cancel(C,A);
	if (Status != TEXT("open")) return C.Fail(TEXT("stale_claim"));
	const auto* Object = Obj(Table(C,TEXT("instances")),Str(T,TEXT("object")));
	const auto* Verbs = Object ? Obj(*Object,TEXT("verbs")) : nullptr;
	const auto* V = Verbs ? Obj(*Verbs,Str(T,TEXT("verb"))) : nullptr;
	const int64 Grace = V ? Int(*V,TEXT("grace")) : 0;
	// Physical keys cannot remain held through a lost connection.
	if (Table(C,TEXT("activations")).HasField(Key))
	{
		Ensure(Table(C,TEXT("activations")),Key).SetBoolField(TEXT("closed"),true);
		return Cancel(C,A);
	}
	if (!Grace || !Current(Object,T) || !RemainsAuthorized(C,*Object,T)) return Cancel(C,A);
	T.SetStringField(TEXT("status"),TEXT("paused"));
	T.SetNumberField(TEXT("remaining"),FMath::Max<int64>(0,Int(T,TEXT("ready"))-C.Now));
	T.SetNumberField(TEXT("resume_by"),FMath::Min(Int(T,TEXT("expiry")),C.Now+Grace));
	ViewAttempt(C,T);
	return true;
}

static bool Resume(FContext& C, const FRow& A)
{
	const auto Key = Str(A,TEXT("attempt"));
	auto& Attempts = Table(C,TEXT("attempts"));
	const auto* Existing = Obj(Attempts,Key);
	if (!Existing || Str(*Existing,TEXT("holder")) != C.Issuer || Int(*Existing,TEXT("fence")) != Int(A,TEXT("fence")) ||
		Str(*Existing,TEXT("status")) != TEXT("paused") || C.Now >= Int(*Existing,TEXT("resume_by"))) return C.Fail(TEXT("stale_claim"));
	auto& T = Ensure(Attempts,Key);
	const auto* O = Obj(Table(C,TEXT("instances")),Str(T,TEXT("object")));
	const auto* Verbs = O ? Obj(*O,TEXT("verbs")) : nullptr;
	const auto* V = Verbs ? Obj(*Verbs,Str(T,TEXT("verb"))) : nullptr;
	const int64 Ready = C.Now + Int(T,TEXT("remaining"));
	if (!V || !Current(O,T) || !SameInput(C,*O,T,A) || !Allowed(C,*O,*V,A) || !Supported(C,*O) ||
		Int(*O,TEXT("binding")) != Int(T,TEXT("binding")) || Ready >= Int(T,TEXT("expiry"))) return C.Fail(TEXT("stale_offer"));
	if (!FenceAgain(C,T,Int(T,TEXT("expiry")))) return false;
	T.SetStringField(TEXT("status"),TEXT("open"));
	T.SetNumberField(TEXT("ready"),Ready);
	T.RemoveField(TEXT("remaining"));
	T.RemoveField(TEXT("resume_by"));
	ViewAttempt(C,T);
	return true;
}

// The same attempt key owns admission across transport retries. The destination
// runs in this transaction and can fail without losing its pending reservation.
static bool Admit(FContext& C, const FRow& A)
{
	const auto Key = Str(A,TEXT("attempt"));
	auto& Attempts = Table(C,TEXT("attempts"));
	const auto* Existing = Obj(Attempts,Key);
	if (!Existing || Str(*Existing,TEXT("holder")) != C.Issuer || Int(*Existing,TEXT("fence")) != Int(A,TEXT("fence")) ||
		!Existing->HasField(TEXT("destination")) || Str(*Existing,TEXT("destination")) != Str(A,TEXT("destination"))) return C.Fail(TEXT("stale_claim"));
	auto& T = Ensure(Attempts,Key);
	const auto* O = Obj(Table(C,TEXT("instances")),Str(T,TEXT("object")));
	if (!O || !Visible(*O,C.Issuer) || Int(*O,TEXT("generation")) != Int(T,TEXT("generation")) || Bool(*O,TEXT("removed"))) return C.Fail(TEXT("unknown_attempt"));
	if (Str(T,TEXT("status")) == TEXT("admitted"))
	{
		if (!RemainsAuthorized(C,*O,T)) return C.Fail(TEXT("unknown_attempt"));
		ViewAttempt(C,T);
		return true;
	}
	const auto* Verbs = Obj(*O,TEXT("verbs"));
	const auto* V = Verbs ? Obj(*Verbs,Str(T,TEXT("verb"))) : nullptr;
	const auto* Transfer = V ? Obj(*V,TEXT("handoff")) : nullptr;
	if (!Transfer || Str(T,TEXT("status")) != TEXT("handoff") || !Current(O,T) || !SameInput(C,*O,T,A) || !Supported(C,*O) ||
		!Allowed(C,*O,*V,A) || Int(*O,TEXT("binding")) != Int(T,TEXT("binding")) ||
		!Allocation::Live(Table(C,TEXT("bank")),Key,C.Issuer,Int(T,TEXT("fence")),C.Now)) return C.Fail(TEXT("stale_claim"));
	if (!Release(C,Key,T,TEXT("admitted")) || !Steps(C,*Transfer,TEXT("actions"))) return false;
	T.SetStringField(TEXT("admission"),Key);
	T.SetNumberField(TEXT("finished"),C.Now);
	ViewAttempt(C,T);
	C.Emit(TEXT("interaction_admitted"),*C.Output);
	return true;
}

static bool Rebind(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	FRow& Instances = Table(C, TEXT("instances"));
	if (C.bResolvedIntent || !OptionalFields(A,EJson::Boolean,{TEXT("unbound")}) || !Current(Obj(Instances, Key), A)) return C.Fail(TEXT("stale_object"));
	FRow& O = Ensure(Instances, Key);
	if (Int(A, TEXT("binding")) != Int(O, TEXT("binding"))) return C.Fail(TEXT("stale_binding"));
	DetachParts(C,O);
	O.SetBoolField(TEXT("unbound"), Bool(A, TEXT("unbound")));
	O.SetNumberField(TEXT("binding"), Int(O, TEXT("binding")) + 1);
	C.Output->SetNumberField(TEXT("binding"), Int(O, TEXT("binding")));
	return true;
}

static bool Attach(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FString Support = Str(A, TEXT("support"));
	FRow& Instances = Table(C, TEXT("instances"));
	if (!Current(Obj(Instances, Key), A) || !OptionalIds(A,{TEXT("support")}) || !OptionalFields(A,EJson::Object,{TEXT("pose")}) || !Bool(A, TEXT("verified"))) return C.Fail(TEXT("unverified_placement"));
	FRow& O = Ensure(Instances, Key);
	if (Bool(O, TEXT("retiring"))) return C.Fail(TEXT("retiring"));
	FString Parent = Support;
	for (int32 Depth = 0; !Parent.IsEmpty(); ++Depth)
	{
		const FRow* P = Obj(Instances, Parent);
		if (!P || Bool(*P, TEXT("retiring")) || Bool(*P, TEXT("removed")) || Bool(*P, TEXT("unbound"))) return C.Fail(TEXT("invalid_support"));
		if (Depth == 0 && (Int(A, TEXT("support_generation")) != Int(*P, TEXT("generation")) || Int(A, TEXT("support_revision")) != Int(*P, TEXT("revision"))))
			return C.Fail(TEXT("stale_support"));
		if (Depth >= 16 || Parent == Key) return C.Fail(TEXT("support_cycle_or_depth"));
		Parent = Str(*P, TEXT("support"));
	}
	const FString Previous = Str(O, TEXT("support"));
	if (!Previous.IsEmpty()) Ensure(Ensure(Instances, Previous), TEXT("children")).RemoveField(Key);
	if (!Support.IsEmpty()) Ensure(Ensure(Instances, Support), TEXT("children")).SetNumberField(Key, Int(O, TEXT("generation")));
	O.SetStringField(TEXT("support"), Support);
	O.SetNumberField(TEXT("support_generation"), Int(A, TEXT("support_generation")));
	O.SetNumberField(TEXT("support_revision"), Int(A, TEXT("support_revision")));
	O.SetNumberField(TEXT("revision"), Int(O, TEXT("revision")) + 1);
	if (const FRow* Pose = Obj(A, TEXT("pose"))) O.SetObjectField(TEXT("pose"), Clone(*Pose));
	C.Output->SetNumberField(TEXT("revision"), Int(O, TEXT("revision")));
	return true;
}

// Removal is split at the durable retirement fence. A failed evacuation leaves
// the parent closed with the original child links available for another try.
static bool Retire(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	FRow& Instances = Table(C, TEXT("instances"));
	if (!Current(Obj(Instances, Key), A)) return C.Fail(TEXT("stale_object"));
	FRow& O = Ensure(Instances, Key);
	if (!Bool(O, TEXT("retiring")))
	{
		DetachParts(C,O);
		O.SetBoolField(TEXT("retiring"), true);
		O.SetNumberField(TEXT("revision"), Int(O, TEXT("revision")) + 1);
	}
	else
	{
		if (!Ensure(O, TEXT("children")).Values.IsEmpty()) return C.Fail(TEXT("dependents_remain"));
		for (const auto& Pair : Table(C, TEXT("attempts")).Values)
		{
			const FRow* T = AsRow(Pair.Value);
			if (T && Str(*T,TEXT("object")) == Key && Allocation::Lease(Table(C,TEXT("bank")),Pair.Key))
				return C.Fail(TEXT("attempts_remain"));
		}
		if (!Bool(A, TEXT("custody_resolved"))) return C.Fail(TEXT("recovery_pending"));
		const FString Parent = Str(O, TEXT("support"));
		if (!Parent.IsEmpty()) Ensure(Ensure(Instances, Parent), TEXT("children")).RemoveField(Key);
		O.SetBoolField(TEXT("removed"), true);
		O.SetNumberField(TEXT("revision"), Int(O, TEXT("revision")) + 1);
	}
	C.Output->SetNumberField(TEXT("revision"), Int(O, TEXT("revision")));
	C.Output->SetObjectField(TEXT("children"), Clone(Ensure(O, TEXT("children"))));
	if (Bool(O, TEXT("removed")))
	{
		// A checked recovery may register a successor under this same label.
		// Capture the retiring generation's answer before the nested actions.
		const auto Answer = C.Output;
		if (!Steps(C, A, TEXT("recovery"))) return false;
		C.Output = Answer;
	}
	return true;
}

static bool Occupied(FContext& C, const FRow* T)
{
	if (!T || Str(*T, TEXT("status")) != TEXT("session")) return false;
	const FRow* O = Obj(Table(C, TEXT("instances")), Str(*T, TEXT("object")));
	return Current(O,*T) && RemainsAuthorized(C,*O,*T) && Supported(C,*O) && !Bool(*O, TEXT("retiring")) && !Bool(*O, TEXT("unbound")) &&
		Int(*T, TEXT("binding")) == Int(*O, TEXT("binding")) &&
		Allocation::Live(Table(C, TEXT("bank")), Str(*T, TEXT("attempt")), Str(*T, TEXT("holder")), Int(*T, TEXT("fence")), C.Now);
}

static bool Contribute(FContext& C, const FRow& A)
{
	const FString Group = Str(A, TEXT("group"));
	const FString Endpoint = Str(A, TEXT("endpoint"));
	const FString Attempt = Str(A, TEXT("attempt"));
	const FRow* Roles = Obj(A, TEXT("roles"));
	const auto& Order = Arr(A, TEXT("order"));
	if ((A.HasField(TEXT("roles")) && (!Roles || Roles->Values.IsEmpty())) || (A.HasField(TEXT("order")) && Order.IsEmpty()) ||
		(Roles && !Order.IsEmpty()) || ((Roles || !Order.IsEmpty()) && Bool(A, TEXT("performers")))) return C.Fail(TEXT("invalid_group"));
	const int32 Slots = Roles ? Roles->Values.Num() : Order.Num();
	const int64 Required = Positive(A, TEXT("required"), Slots ? Slots : 2, 64);
	const int64 Window = Positive(A, TEXT("window"));
	const FRow* T = Obj(Table(C, TEXT("attempts")), Attempt);
	if (!Id(Group) || !Required || (Slots && Required != Slots) || !Window || !T ||
		(Roles ? !Occupied(C, T) : Str(*T, TEXT("status")) != TEXT("committed")) || Str(*T, TEXT("holder")) != C.Issuer
		|| Int(*T, TEXT("finished"), -1) != C.Now
		|| Str(*T, TEXT("object")) != Endpoint || Table(C, TEXT("contributions")).HasField(Attempt)) return C.Fail(TEXT("invalid_contribution"));
	FRow& G = Ensure(Table(C, TEXT("groups")), Group);
	FRow Shape;
	if (Roles) Shape.SetObjectField(TEXT("roles"), Clone(*Roles));
	if (!Order.IsEmpty()) Shape.SetArrayField(TEXT("order"), Order);
	const FString Pattern = Json(Shape);
	if (G.HasField(TEXT("window")) && Str(G, TEXT("pattern"), TEXT("{}")) != Pattern) return C.Fail(TEXT("stale_cycle"));
	G.SetStringField(TEXT("pattern"), Pattern);
	const int64 Cycle = Int(G, TEXT("cycle"), 1);
	if (Cycle != Int(A, TEXT("cycle")) || Int(G, TEXT("required"), Required) != Required || Int(G, TEXT("window"), Window) != Window
		|| Bool(G, TEXT("performers"), Bool(A, TEXT("performers"))) != Bool(A, TEXT("performers"))) return C.Fail(TEXT("stale_cycle"));
	G.SetNumberField(TEXT("required"), Required);
	G.SetNumberField(TEXT("window"), Window);
	G.SetBoolField(TEXT("performers"), Bool(A, TEXT("performers")));
	Table(C, TEXT("contributions")).SetStringField(Attempt, Group);
	bool Complete = false;
	if (Roles)
	{
		const FString Role = Str(A, TEXT("role"));
		if (!Id(Role) || Str(*Roles, Role) != Endpoint) return C.Fail(TEXT("wrong_endpoint"));
		FRow& Held = Ensure(G, TEXT("members"));
		for (const auto& Pair : Roles->Values)
		{
			if (!Id(Pair.Key) || !Id(Str(*Roles, Pair.Key))) return C.Fail(TEXT("invalid_group"));
			const FRow* Previous = Obj(Table(C, TEXT("attempts")), Str(Held, Pair.Key));
			if (!Occupied(C, Previous) || C.Now - Int(*Previous, TEXT("finished")) > Window) Held.RemoveField(Pair.Key);
			else if (Pair.Key != Role && Str(*Previous, TEXT("holder")) == C.Issuer) return C.Fail(TEXT("duplicate_holder"));
		}
		Held.SetStringField(Role, Attempt);
		Complete = Held.Values.Num() == Slots;
	}
	else if (!Order.IsEmpty())
	{
		TArray<FValue> Tail;
		for (const auto& Entry : Arr(G, TEXT("tail")))
			if (C.Now - Int(*AsRow(Entry), TEXT("at")) <= Window) Tail.Add(Entry);
		if (Tail.Num() >= Slots) Tail.RemoveAt(0);
		auto Latest = MakeShared<FRow>();
		Latest->SetStringField(TEXT("id"), Endpoint);
		Latest->SetNumberField(TEXT("at"), C.Now);
		Tail.Add(MakeShared<FJsonValueObject>(Latest));
		G.SetArrayField(TEXT("tail"), Tail);
		Complete = Tail.Num() == Slots;
		for (int32 I = 0; I < Slots; ++I)
		{
			if (!Order[I] || Order[I]->Type != EJson::String || !Id(Order[I]->AsString())) return C.Fail(TEXT("invalid_group"));
			if (Complete && Str(*AsRow(Tail[I]), TEXT("id")) != Order[I]->AsString()) Complete = false;
		}
	}
	else
	{
		FRow& Members = Ensure(G, TEXT("members"));
		for (const FString& Name : SortedKeys(Members))
		{
			if (C.Now - Int(Members, Name) > Window) Members.RemoveField(Name);
		}
		Members.SetNumberField(Bool(G, TEXT("performers")) ? C.Issuer : Endpoint, C.Now);
		Complete = Members.Values.Num() >= Required;
	}
	if (Complete)
	{
		G.SetNumberField(TEXT("cycle"), Cycle + 1);
		G.RemoveField(TEXT("members"));
		G.RemoveField(TEXT("tail"));
		if (!Steps(C, A, TEXT("actions"))) return false;
		C.Emit(TEXT("interaction_group_completed"), A);
	}
	C.Output->SetBoolField(TEXT("complete"), Complete);
	C.Output->SetNumberField(TEXT("cycle"), Int(G, TEXT("cycle"), 1));
	return true;
}

static bool Read(FContext& C, const FRow& A)
{
	const FRow* O = Obj(Table(C, TEXT("instances")), Str(A, TEXT("object")));
	if (!O || Bool(*O,TEXT("removed")) || !Visible(*O,C.Issuer)) return C.Fail(TEXT("unknown_object"));
	for (const auto* Field : {TEXT("object"),TEXT("kind"),TEXT("state"),TEXT("cycle"),TEXT("revision"),TEXT("binding"),TEXT("generation"),TEXT("unbound"),TEXT("retiring")})
		if (O->HasField(Field)) C.Output->SetField(Field,O->TryGetField(Field));
	if (const auto* Values = Obj(*O,TEXT("values")))
		for (const auto& Field : Arr(*O,TEXT("public")))
			Ensure(*C.Output,TEXT("values")).SetField(Field->AsString(),Values->TryGetField(Field->AsString()));
	const auto* CuePart = Binding(*O,Str(*O,TEXT("cue_part")));
	if (!Bool(*O,TEXT("unbound")) && !Bool(*O,TEXT("retiring")) && Supported(C,*O) && Int(*O,TEXT("cue_binding")) == Int(*O,TEXT("binding")) &&
		(!O->HasField(TEXT("parts")) || (CuePart && Int(*CuePart,TEXT("part_binding")) == Int(*O,TEXT("cue_part_binding")))) &&
		Str(*O,TEXT("cue_support")) == SupportStamp(C,*O))
		for (const auto* Field : {TEXT("cue"),TEXT("cue_sequence")}) if (O->HasField(Field)) C.Output->SetField(Field,O->TryGetField(Field));
	return true;
}
// The same activation covers tap and hold. Begin owns the hold lease immediately.
// A short release explicitly unwinds it before trying the pinned tap.
static bool Input(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("activation"));
	const FString Edge = Str(A, TEXT("edge"));
	FRow& Activations = Table(C, TEXT("activations"));
	if (!Id(Key)) return C.Fail(TEXT("invalid_input"));
	if (Edge == TEXT("press"))
	{
		if (Activations.HasField(Key)) return C.Fail(TEXT("closed_input"));
		if (!Offers(C, A)) return false;
		const FRow* Tap = Obj(*C.Output, TEXT("tap"));
		const FRow* Hold = Obj(*C.Output, TEXT("hold"));
		if (Tap && Bool(*Tap, TEXT("disabled"))) Tap = nullptr;
		if (Hold && Bool(*Hold, TEXT("disabled"))) Hold = nullptr;
		const FString TapId = Tap ? Str(*Tap, TEXT("verb")) : FString();
		const FString HoldId = Hold ? Str(*Hold, TEXT("verb")) : FString();
		if ((!Tap && !Hold) || Str(A, TEXT("tap")) != TapId || Str(A, TEXT("hold")) != HoldId) return C.Fail(TEXT("stale_offer"));
		FRow& Press = Ensure(Activations, Key);
		Press.SetStringField(TEXT("holder"), C.Issuer);
		Press.SetStringField(TEXT("tap"), TapId);
		Press.SetObjectField(TEXT("input"), Clone(A));
		const bool HasHold = Hold != nullptr;
		Press.SetBoolField(TEXT("closed"), !HasHold);
		auto Args = Clone(A);
		Args->SetStringField(TEXT("attempt"), Key);
		Args->SetStringField(TEXT("verb"), Hold ? HoldId : TapId);
		const auto Token = Hold ? TEXT("hold_offer") : TEXT("tap_offer");
		if (A.HasField(Token)) Args->SetStringField(TEXT("offer"),Str(A,Token));
		if (!Begin(C, *Args)) return false;
		const int64 Fence = Int(*C.Output, TEXT("fence"));
		Press.SetNumberField(TEXT("fence"), Fence);
		Press.SetNumberField(TEXT("ready"), Int(*C.Output, TEXT("ready")));
		if (HasHold) return true;
		Args->SetNumberField(TEXT("fence"), Fence);
		return Commit(C, *Args);
	}
	if (!Obj(Activations, Key)) return C.Fail(TEXT("closed_input"));
	FRow& Press = Ensure(Activations, Key);
	if (Bool(Press, TEXT("closed")) || Str(Press, TEXT("holder")) != C.Issuer || (Edge != TEXT("release") && Edge != TEXT("timer") && Edge != TEXT("cancel")))
		return C.Fail(TEXT("closed_input"));
	auto Args = Clone(A);
	Args->SetStringField(TEXT("attempt"), Key);
	Args->SetNumberField(TEXT("fence"), Int(Press, TEXT("fence")));
	Press.SetBoolField(TEXT("closed"), true);
	if (Edge == TEXT("cancel")) return Cancel(C, *Args);
	if (C.Now >= Int(Press, TEXT("ready"))) return Commit(C, *Args);
	if (Edge == TEXT("timer")) return C.Fail(TEXT("hold_incomplete"));
	if (!Cancel(C, *Args)) return false;
	if (Str(Press, TEXT("tap")).IsEmpty()) return true;
	const FRow& Original = Ensure(Press, TEXT("input"));
	for (const auto* Field : {TEXT("part"),TEXT("slot"),TEXT("performer"),TEXT("assignment"),TEXT("provider")})
		if (Str(Original,Field) != Str(A,Field)) return C.Fail(TEXT("stale_offer"));
	for (const TCHAR* Field : {TEXT("object"),TEXT("generation"),TEXT("binding"),TEXT("revision")})
	{
		if (A.HasField(Field) && (!Original.HasField(Field) || !FJsonValue::CompareEqual(*A.TryGetField(Field),*Original.TryGetField(Field))))
			return C.Fail(TEXT("stale_offer"));
		if (Original.HasField(Field)) Args->SetField(Field,Original.TryGetField(Field));
	}
	Args->RemoveField(TEXT("offer"));
	if (Original.HasField(TEXT("tap_offer"))) Args->SetStringField(TEXT("offer"),Str(Original,TEXT("tap_offer")));
	Args->SetStringField(TEXT("attempt"), Key + TEXT("_tap"));
	Args->SetStringField(TEXT("verb"), Str(Press, TEXT("tap")));
	if (!Begin(C, *Args)) return false;
	Args->SetNumberField(TEXT("fence"), Int(*C.Output, TEXT("fence")));
	return Commit(C, *Args);
}
static bool Session(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("attempt"));
	FRow& Attempts = Table(C, TEXT("attempts"));
	if (!Obj(Attempts, Key)) return C.Fail(TEXT("unknown_attempt"));
	FRow& T = Ensure(Attempts, Key);
	if (Str(T, TEXT("status")) != TEXT("session") || Int(A, TEXT("fence")) != Int(T, TEXT("fence")) || !OptionalFields(A,EJson::Boolean,{TEXT("close"),TEXT("expire")})) return C.Fail(TEXT("stale_session"));
	if (C.Now >= Int(T, TEXT("expiry")))
	{
		if (!Bool(A,TEXT("expire")) || (C.bResolvedIntent && Str(T,TEXT("holder")) != C.Issuer)) return C.Fail(TEXT("expired_session"));
		return Release(C, Key, T, TEXT("expired"));
	}
	if (Bool(A,TEXT("expire"))) return C.Fail(TEXT("stale_session"));
	if (Str(T, TEXT("holder")) != C.Issuer) return C.Fail(TEXT("wrong_holder"));
	if (Bool(A, TEXT("close"))) return Release(C, Key, T, TEXT("closed"));
	const FRow* O = Obj(Table(C, TEXT("instances")), Str(T, TEXT("object")));
	if (!Occupied(C,&T) || !SameInput(C,*O,T,A)) return C.Fail(TEXT("stale_session"));
	const FRow* Verbs = Obj(*O, TEXT("verbs"));
	const FRow* V = Verbs ? Obj(*Verbs, Str(T, TEXT("verb"))) : nullptr;
	const FRow* Commands = V ? Obj(*V, TEXT("session_actions")) : nullptr;
	const FString Action = Str(A, TEXT("action"));
	if (!Commands || !Id(Action) || !Commands->HasField(Action) || Int(A, TEXT("sequence")) != Int(T, TEXT("sequence")) + 1)
		return C.Fail(TEXT("invalid_followup"));
	T.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
	if (!Steps(C, *Commands, Action)) return false;
	ViewAttempt(C,T);
	return true;
}

static bool Recover(FContext& C, const FRow& A)
{
	const int64 Limit = Positive(A,TEXT("limit"),8,32);
	if (C.bResolvedIntent || !Limit) return C.Fail(TEXT("invalid_recovery"));
	auto& Queue = Pending(C);
	const int64 Count = FMath::Min(Limit,Int(Queue,TEXT("size")));
	int64 Expired = 0;
	for (int64 Index=0; Index<Count; ++Index)
	{
		const auto Key = Str(Queue,TEXT("head"));
		auto& All = Table(C,TEXT("attempts"));
		if (Key.IsEmpty()) break;
		if (!Obj(All,Key)) return C.Fail(TEXT("lost_claim"));
		auto& T = Ensure(All,Key);
		if (C.Now<Int(T,TEXT("resume_by"),Int(T,TEXT("expiry"))))
		{
			Unlink(C,Queue,T);
			Enqueue(C,Queue,Key,T);
			continue;
		}
		FRow Close;
		Close.SetStringField(TEXT("attempt"),Key);
		Close.SetNumberField(TEXT("fence"),Int(T,TEXT("fence")));
		Close.SetBoolField(TEXT("expire"),true);
		if (!(Str(T,TEXT("status"))==TEXT("session") ? Session(C,Close) : Expire(C,Close))) return false;
		++Expired;
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("visited"),Count);
	C.Output->SetNumberField(TEXT("expired"),Expired);
	C.Output->SetNumberField(TEXT("pending"),Int(Queue,TEXT("size")));
	return true;
}
}
void RegisterESGInteractions()
{
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_recover"), &ESG::Interactions::Recover);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_bind"), &ESG::Interactions::Bind);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_delegate"), &ESG::Interactions::Delegate);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_access"), &ESG::Interactions::Access);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_disconnect"), &ESG::Interactions::Disconnect);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_resume"), &ESG::Interactions::Resume);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_admit"), &ESG::Interactions::Admit);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_session"), &ESG::Interactions::Session);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_input"), &ESG::Interactions::Input);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_read"), &ESG::Interactions::Read);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_register"), &ESG::Interactions::RegisterObject);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_resource"), &ESG::Interactions::Resource);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_offers"), &ESG::Interactions::Offers);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_begin"), &ESG::Interactions::Begin);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_commit"), &ESG::Interactions::Commit);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_cancel"), &ESG::Interactions::Cancel);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_expire"), &ESG::Interactions::Expire);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_renew"), &ESG::Interactions::Renew);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_outcome"), &ESG::Interactions::Outcome);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_rebind"), &ESG::Interactions::Rebind);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_attach"), &ESG::Interactions::Attach);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_retire"), &ESG::Interactions::Retire);
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_contribute"), &ESG::Interactions::Contribute);
}
