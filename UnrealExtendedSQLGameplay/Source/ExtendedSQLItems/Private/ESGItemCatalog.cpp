// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemStore.h"
#include "ESGItemWork.h"
#include "ESGPlan.h"

// Definitions of items and kinds of containers, and their change in a world that already uses them.
namespace ESGItems
{
const TSet<FString>& DefinitionFields()
{
	static const TSet<FString> Fields = Words(TEXT("do item title description icon value weight tags max_stack width height rotate slotless also_fills pins portable ")
		TEXT("stays bind binds_on allows most_owned owned_by lasts lasts_step clock freshness turns_into inner fields traits identity gives use charges data retired"));
	return Fields;
}

static bool OneOf(const FJsonObject& A, const TCHAR* Name, const TCHAR* Choices)
{
	return !A.HasField(Name) || (A.HasTypedField<EJson::String>(Name) && Words(Choices).Contains(Str(A,Name)));
}

static bool ValidRange(const TSharedPtr<FJsonValue>& V)
{
	if (!V || V->Type != EJson::Object) return V.IsValid();
	const auto& Range = *V->AsObject();
	if (Range.Values.IsEmpty() || Range.Values.Num() > 2 || !OptionalFields(Range,EJson::Number,{TEXT("at_least"),TEXT("at_most")})) return false;
	for (const auto& Pair : Range.Values) if (Pair.Key != TEXT("at_least") && Pair.Key != TEXT("at_most")) return false;
	return true;
}

bool Selector(FESGContext& C, const FJsonObject& P, bool bRequired, bool bNested)
{
	static const TSet<FString> Fields = Words(TEXT("do stack item any tag count bound unbound variant provenance owner container within outside state traits quality revision custody birth spawn cost_shape like policy fuel"));
	if (bNested && !Known(C,P,Fields)) return false;
	const auto Quality = P.TryGetField(TEXT("quality"));
	if (const auto* Traits = Obj(P,TEXT("traits")))
		for (const auto& Pair : Traits->Values) if (!ValidRange(Pair.Value)) return false;
	return (!bRequired || P.HasField(TEXT("stack")) || P.HasField(TEXT("item")) || P.HasField(TEXT("any")) || P.HasField(TEXT("tag")) || P.HasField(TEXT("like"))) &&
		OptionalIds(P,{TEXT("stack"),TEXT("item"),TEXT("bound"),TEXT("variant"),TEXT("provenance"),TEXT("tag"),TEXT("owner"),TEXT("container"),TEXT("within"),TEXT("outside"),TEXT("like")}) &&
		OneOf(P,TEXT("policy"),TEXT("restock price recipe pin stack")) && (!P.HasField(TEXT("policy")) || P.HasField(TEXT("like"))) &&
		OptionalFields(P,EJson::Object,{TEXT("state"),TEXT("traits")}) && (!Quality || (ValidRange(Quality) && (Quality->Type == EJson::Number || Quality->Type == EJson::Object))) &&
		OptionalFields(P,EJson::Boolean,{TEXT("unbound"),TEXT("fuel")}) && !(Bool(P,TEXT("unbound")) && P.HasField(TEXT("bound"))) &&
		OptionalIntegers(P,{TEXT("birth"),TEXT("revision"),TEXT("custody"),TEXT("spawn")},1) && ValidShape(P) && IdList(P,TEXT("any")) &&
		(!P.HasField(TEXT("any")) || !Arr(P,TEXT("any")).IsEmpty());
}

bool ValidProduct(FStore& S, const FJsonObject& Line, bool bPlaced)
{
	static const TSet<FString> Plain = Words(TEXT("do item count quality state cost cost_parts variant provenance bound cost_shape"));
	static const TSet<FString> Placed = Words(TEXT("do item count quality state cost cost_parts variant provenance bound cost_shape to stack slot slot_name turn separate join_locked"));
	auto& C = S.C;
	if (!Known(C,Line,bPlaced ? Placed : Plain)) return false;
	const auto* D = S.Definition(Str(Line,TEXT("item")));
	if (!D || Bool(*D,TEXT("retired")) || !CountValid(Line) || !OptionalIntegers(Line,{TEXT("cost")},0,bPlaced ? MaxLotCost : MaxCost) || !OptionalFields(Line,EJson::Number,{TEXT("quality")}) ||
		!OptionalFields(Line,EJson::Object,{TEXT("state"),TEXT("cost_parts")}) || !OptionalIds(Line,{TEXT("variant"),TEXT("provenance"),TEXT("bound"),TEXT("stack"),TEXT("to"),TEXT("slot_name")}) ||
		!OptionalFields(Line,EJson::Boolean,{TEXT("turn"),TEXT("separate"),TEXT("join_locked")}) || !OptionalIntegers(Line,{TEXT("slot")},0,Unbounded - 1) || !ValidShape(Line)) return false;
	if (const auto* Parts = Obj(Line,TEXT("cost_parts")))
		for (const auto& Pair : Parts->Values)
			if (!Id(FString(*Pair.Key)) || Int(*Parts,FString(*Pair.Key),-1) < 0 || Int(*Parts,FString(*Pair.Key)) > (bPlaced ? MaxLotCost : MaxCost) || Line.HasField(TEXT("cost"))) return false;
	auto Sample = MakeShared<FJsonObject>();
	if (Line.HasField(TEXT("quality"))) Sample->SetNumberField(TEXT("quality"),Num(Line,TEXT("quality")));
	if (const auto* State = Obj(Line,TEXT("state"))) Sample->SetObjectField(TEXT("state"),Clone(*State));
	return ValidState(C,*D,*Sample);
}

/** A number, or the place in the item where the number stands. */
static bool ValidNumber(const TSharedPtr<FJsonValue>& V)
{
	static const TSet<FString> Fields = Words(TEXT("state trait field of times plus"));
	if (!V) return true;
	if (V->Type == EJson::Number) return FMath::IsFinite(V->AsNumber());
	if (V->Type != EJson::Object) return false;
	const auto& From = *V->AsObject();
	for (const auto& Pair : From.Values) if (!Fields.Contains(FString(*Pair.Key))) return false;
	return int32(From.HasField(TEXT("state"))) + From.HasField(TEXT("trait")) + From.HasField(TEXT("of")) == 1 && From.HasField(TEXT("trait")) == From.HasField(TEXT("field")) &&
		OptionalIds(From,{TEXT("state"),TEXT("trait"),TEXT("field")}) && OneOf(From,TEXT("of"),TEXT("quality count")) && OptionalFields(From,EJson::Number,{TEXT("times"),TEXT("plus")});
}

/** Whoever reads a number from the item names one of its fields. A misspelled one would only be found when a player
 * uses or wears the item. */
static bool ReadsKnownFields(FESGContext& C, const FJsonObject& Fields, const TSharedPtr<FJsonValue>& V, int32 Depth = 0)
{
	if (!V || Depth > 16) return true;
	if (V->Type == EJson::Array)
	{
		for (const auto& Item : V->AsArray()) if (!ReadsKnownFields(C,Fields,Item,Depth + 1)) return false;
		return true;
	}
	if (V->Type != EJson::Object) return true;
	const auto& Row = *V->AsObject();
	if (Row.HasField(TEXT("state")) && ValidNumber(V)) return Obj(Fields,Str(Row,TEXT("state"))) || C.Fail(TEXT("undeclared_field"));
	for (const auto& Pair : Row.Values) if (!ReadsKnownFields(C,Fields,Pair.Value,Depth + 1)) return false;
	return true;
}

bool ValidDefinition(FStore& S, const FJsonObject& A, bool bStored)
{
	static const TSet<FString> GrantFields = Words(TEXT("as effect in inherit level level_from copies copies_from inputs inputs_from strength"));
	auto& C = S.C;
	if (!bStored && (!Weighable(Num(A,TEXT("weight"))) || !OptionalFields(A,EJson::Number,{TEXT("value")}) || !OptionalFields(A,EJson::String,{TEXT("title"),TEXT("description"),TEXT("icon")})))
		return C.Fail(TEXT("invalid_item"));
	if (!Id(Str(A,TEXT("item"))) || Num(A,TEXT("weight")) < 0 || !OptionalFields(A,EJson::Number,{TEXT("weight")}) || !OptionalFields(A,EJson::Boolean,{TEXT("retired"),TEXT("portable"),TEXT("slotless"),TEXT("rotate"),TEXT("bind")}) ||
		!ValidIdentity(A) || !IdList(A,TEXT("pins")) || !IdList(A,TEXT("tags")) || !IdList(A,TEXT("also_fills")) || !IdList(A,TEXT("allows")) ||
		!OneOf(A,TEXT("stays"),TEXT("free owner container")) || !OneOf(A,TEXT("binds_on"),TEXT("arrival equip use")) || !OneOf(A,TEXT("owned_by"),TEXT("owner world")) ||
		!OneOf(A,TEXT("freshness"),TEXT("lots separate earliest average")) || !OptionalFields(A,EJson::Object,{TEXT("fields"),TEXT("traits"),TEXT("charges"),TEXT("data")}) ||
		(Bool(A,TEXT("slotless")) && (A.HasField(TEXT("width")) || A.HasField(TEXT("height")) || Bool(A,TEXT("rotate")) || A.HasField(TEXT("also_fills")))) ||
		!OptionalFields(A,EJson::Array,{TEXT("gives"),TEXT("use")}) || !OptionalIds(A,{TEXT("turns_into"),TEXT("clock"),TEXT("inner")}) ||
		(A.HasField(TEXT("clock")) && (!A.HasField(TEXT("lasts")) || Str(A,TEXT("clock")) == TEXT("world")))) return C.Fail(TEXT("invalid_item"));
	// Something may last a hundred years of world time.
	if (!OptionalIntegers(A,{TEXT("max_stack"),TEXT("width"),TEXT("height"),TEXT("most_owned")},1,MAX_int32) || !OptionalIntegers(A,{TEXT("lasts"),TEXT("lasts_step")},1,3155760000000LL)) return C.Fail(TEXT("invalid_item"));
	if (Int(A,TEXT("width")) > 64 || Int(A,TEXT("height")) > 64 || Int(A,TEXT("max_stack")) > MaxUnits || (A.HasField(TEXT("lasts_step")) && !A.HasField(TEXT("lasts")))) return C.Fail(TEXT("invalid_item"));
	if (!bStored && Json(A).Len() > 32768) return C.Fail(TEXT("definition_too_large"));
	if (A.HasField(TEXT("turns_into")) && (!A.HasField(TEXT("lasts")) || !S.Definition(Str(A,TEXT("turns_into"))))) return C.Fail(TEXT("invalid_conversion"));
	// Every copy brings a container of its own along, so copies never share a stack.
	if (A.HasField(TEXT("inner")) && (Int(A,TEXT("max_stack"),1) != 1 || (!bStored && !Obj(S.Rows(TEXT("kinds")),Str(A,TEXT("inner")))))) { C.Where = TEXT("inner"); return C.Fail(TEXT("unknown_container_kind")); }
	if (const auto* Fields = FieldsOf(A); Fields && !ValidFields(C,*Fields)) return false;
	if (const auto* Traits = Obj(A,TEXT("traits")))
		for (const auto& Pair : Traits->Values)
			if (!Id(FString(*Pair.Key)) || (Pair.Value->Type != EJson::Object && (Pair.Value->Type != EJson::String || !Id(Pair.Value->AsString())))) return C.Fail(TEXT("invalid_item"));
	if (const auto* Charges = Obj(A,TEXT("charges")))
	{
		static const TSet<FString> ChargeFields = Words(TEXT("field cost empty"));
		if (!Known(C,*Charges,ChargeFields)) return false;
		const auto* Field = FieldsOf(A) ? Obj(*FieldsOf(A),Str(*Charges,TEXT("field"))) : nullptr;
		if (!Field || Str(*Field,TEXT("type")) != TEXT("int") || !OptionalIntegers(*Charges,{TEXT("cost")},1,MaxUnits) || !OneOf(*Charges,TEXT("empty"),TEXT("keep consume"))) return C.Fail(TEXT("invalid_charges"));
	}
	TSet<FString> Names;
	for (int32 I=0; I<Arr(A,TEXT("gives")).Num(); ++I)
	{
		const auto& V = Arr(A,TEXT("gives"))[I];
		C.Where = FString::Printf(TEXT("gives[%d]"),I);
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_grant"));
		const auto& Grant = *V->AsObject();
		const FString Key = Str(Grant,TEXT("as"),Str(Grant,TEXT("effect")));
		if (!bStored && !Known(C,Grant,GrantFields)) return false;
		if (ESG::OwnerOf(TEXT("effect_apply")).IsEmpty()) return C.Fail(TEXT("missing_provider"));
		if (!OptionalIds(Grant,{TEXT("as")}) || !OptionalFields(Grant,EJson::Boolean,{TEXT("inherit")}) || !OptionalFields(Grant,EJson::Object,{TEXT("inputs"),TEXT("inputs_from")}) ||
			!OptionalFields(Grant,EJson::Number,{TEXT("strength")}) || !ValidNumber(Grant.TryGetField(TEXT("level"))) || !ValidNumber(Grant.TryGetField(TEXT("copies"))) ||
			(Grant.HasField(TEXT("level_from")) && (Grant.HasField(TEXT("level")) || Str(Grant,TEXT("level_from")) != TEXT("quality"))) ||
			(Grant.HasField(TEXT("copies_from")) && (Grant.HasField(TEXT("copies")) || Str(Grant,TEXT("copies_from")) != TEXT("count"))) || !Id(Key) || Names.Contains(Key) ||
			!Id(Str(Grant,TEXT("effect"))) || !IdList(Grant,TEXT("in"))) return C.Fail(TEXT("invalid_grant"));
		if (const auto* Inputs = Obj(Grant,TEXT("inputs")))
			for (const auto& Pair : Inputs->Values) if (!Id(FString(*Pair.Key)) || (Pair.Value->Type == EJson::Object && !ValidNumber(Pair.Value))) return C.Fail(TEXT("invalid_grant"));
		if (const auto* Map = Obj(Grant,TEXT("inputs_from")))
			for (const auto& Pair : Map->Values) if (!Id(FString(*Pair.Key)) || !Id(Str(*Map,FString(*Pair.Key)))) return C.Fail(TEXT("invalid_grant"));
		Names.Add(Key);
	}
	for (int32 I=0; I<Arr(A,TEXT("use")).Num(); ++I)
	{
		const auto& V = Arr(A,TEXT("use"))[I];
		C.Where = FString::Printf(TEXT("use[%d]"),I);
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_action"));
		const auto& Step = *V->AsObject();
		if (Step.HasField(TEXT("when")) && !Step.HasField(TEXT("do"))) continue; // A branch. Its arms follow below.
		if (ESG::OwnerOf(Str(Step,TEXT("do"))).IsEmpty() && !ESG::HasDefinedAction(C,Step)) return C.Fail(TEXT("invalid_action"));
	}
	C.Where.Reset();
	if (const auto* Fields = bStored ? nullptr : FieldsOf(A))
		for (const auto* K : {TEXT("gives"),TEXT("use")}) if (!ReadsKnownFields(C,*Fields,A.TryGetField(K))) { C.Where = K; return false; }
	// The steps wait for the first use. A misspelled one should not wait until then.
	FString Place;
	FList Steps;
	for (const auto& V : Arr(A,TEXT("use")))
	{
		auto Step = Clone(*V->AsObject());
		AimAtUser(*Step,TEXT("@use.owner"),TEXT("@use.stack"));
		Steps.Add(Value(Step));
	}
	if (const FString Problem = bStored ? FString() : ESG::CheckSteps(C,Steps,Place,TEXT("use"),true); !Problem.IsEmpty())
	{
		C.Where = Place;
		return C.Fail(Problem);
	}
	return true;
}

/** Hand the values that a definition carries to the shared traits of Rules. */
static bool InstallTraits(FESGContext& C, const FJsonObject& D)
{
	const auto* Traits = Obj(D,TEXT("traits"));
	if (!Traits) return true;
	for (const auto& Name : Ordered(*Traits))
	{
		FJsonObject Set;
		Set.SetStringField(TEXT("trait"),Name);
		Set.SetStringField(TEXT("owner"),Str(D,TEXT("item")));
		Set.SetStringField(TEXT("owner_type"),TEXT("item"));
		if (const auto V = Traits->TryGetField(Name); V->Type == EJson::String) Set.SetField(TEXT("template"),V);
		else Set.SetField(TEXT("values"),V);
		if (!C.Run(TEXT("rule_trait_set"),Set)) return false;
	}
	C.Output = MakeShared<FJsonObject>();
	return true;
}

/** Take back the shared traits that a definition no longer carries. */
static void RemoveTraits(FESGContext& C, const FJsonObject& Old, const FJsonObject* Next)
{
	const auto* Traits = Obj(Old,TEXT("traits"));
	const auto* Kept = Next ? Obj(*Next,TEXT("traits")) : nullptr;
	if (!Traits) return;
	for (const auto& Name : Ordered(*Traits))
	{
		if (Kept && Kept->HasField(Name)) continue;
		FJsonObject Gone;
		Gone.SetStringField(TEXT("trait"),Name);
		Gone.SetStringField(TEXT("owner"),Str(Old,TEXT("item")));
		Gone.SetStringField(TEXT("owner_type"),TEXT("item"));
		// The project may have removed it itself.
		FString Ignored;
		C.Attempt([&] { return C.Run(TEXT("rule_trait_remove"),Gone); },Ignored);
	}
	C.Output = MakeShared<FJsonObject>();
}

static FRow Stored(const FJsonObject& A)
{
	auto D = Clone(A);
	for (const auto* K : {TEXT("do"),TEXT("when")}) D->RemoveField(K);
	return D;
}

bool Define(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Item = Str(A,TEXT("item"));
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (const auto* Old = S.Definition(Item))
	{
		// Installing the same catalog again is no change. Another definition needs item_migrate.
		auto Mine = Stored(A), Theirs = Stored(*Old);
		for (const auto& Row : {Mine,Theirs}) Row->RemoveField(TEXT("retired"));
		return Same(FJsonValueObject(Mine),FJsonValueObject(Theirs)) || C.Fail(TEXT("invalid_item"));
	}
	if (A.HasField(TEXT("retired"))) return C.Fail(TEXT("invalid_item"));
	if (!ValidDefinition(S,A) || !CheckProviders(C,Arr(A,TEXT("gives"))) || !InstallTraits(C,A)) return false;
	S.Family(TEXT("catalog")).SetObjectField(Item,Stored(A));
	// An old name that is given to something new no longer leads to the renamed item.
	if (S.Rows(TEXT("renamed")).HasField(Item)) S.Family(TEXT("renamed")).RemoveField(Item);
	return true;
}

// ---- Containers

bool ValidLimits(FESGContext& C, const FJsonObject& A, bool bStored)
{
	static const TSet<FString> SlotFields = Words(TEXT("name accepts title"));
	for (const auto* K : {TEXT("slots"),TEXT("columns")})
		if (A.HasField(K) && (Int(A,K) < 1 || Int(A,K) > 4096)) return C.Fail(TEXT("invalid_limit"));
	if (A.HasField(TEXT("stack_limit")) && (Int(A,TEXT("stack_limit")) < 1 || Int(A,TEXT("stack_limit")) > MaxUnits)) return C.Fail(TEXT("invalid_limit"));
	if (!OptionalFields(A,EJson::Number,{TEXT("max_weight")}) || !OptionalFields(A,EJson::Boolean,{TEXT("joins"),TEXT("binds"),TEXT("travels")}) || !OptionalFields(A,EJson::Array,{TEXT("slot_names")}) ||
		!IdList(A,TEXT("accepts")) || !OptionalIds(A,{TEXT("role")}) || !OneOf(A,TEXT("deposits"),TEXT("all owner none")) || Num(A,TEXT("max_weight")) < 0 || (!bStored && !Weighable(Num(A,TEXT("max_weight")),1.e11)) ||
		Arr(A,TEXT("slot_names")).Num() > 4096) return C.Fail(TEXT("invalid_limit"));
	TSet<FString> Names;
	for (const auto& V : Arr(A,TEXT("slot_names")))
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_slot"));
		const auto Name = Str(*V->AsObject(),TEXT("name"));
		if (!bStored && !Known(C,*V->AsObject(),SlotFields)) return false;
		if (!Id(Name) || Names.Contains(Name) || !IdList(*V->AsObject(),TEXT("accepts"))) return C.Fail(TEXT("invalid_slot"));
		Names.Add(Name);
	}
	return true;
}

void CopyLimits(const FJsonObject& A, FJsonObject& Row)
{
	for (const auto* K : {TEXT("slots"),TEXT("columns"),TEXT("stack_limit"),TEXT("max_weight"),TEXT("joins"),TEXT("binds"),TEXT("role"),TEXT("slot_names"),TEXT("accepts"),TEXT("deposits"),TEXT("travels")})
		if (A.HasField(K)) Row.SetField(K,A.TryGetField(K));
}

FSpots NotePlaces(FStore& S, const FString& Bag)
{
	FSpots Out;
	const FRules R = S.Rules(*S.Bag(Bag));
	for (const auto& Pair : S.In(Bag).Stacks)
	{
		const int32 Slot = Pair.Value.Slot;
		if (Slot < 0) continue;
		if (!R.HasNames()) { if (R.Columns) Out.Cells.Add(Pair.Key,FIntPoint(Slot % R.Columns,Slot / R.Columns)); }
		else if (R.Names->IsValidIndex(Slot)) Out.Names.Add(Pair.Key,Str(*(*R.Names)[Slot]->AsObject(),TEXT("name")));
	}
	return Out;
}

// A sword stays in the hand when another place is put before it, and a grid can get wider. Whatever lost its place
// gets a free one.
void KeepPlaces(FStore& S, const FString& Bag, const FSpots& Was)
{
	const FRules R = S.Rules(*S.Bag(Bag));
	TArray<TPair<FString,int32>> Moved;
	for (const auto& Pair : S.In(Bag).Stacks)
	{
		const auto& E = Pair.Value;
		int32 Slot = E.Slot;
		if (const auto* Name = R.HasNames() ? Was.Names.Find(Pair.Key) : nullptr) Slot = FStore::NamedSlot(R,*Name);
		else if (const auto* Cell = R.Columns ? Was.Cells.Find(Pair.Key) : nullptr) Slot = Cell->X + E.Width <= R.Columns ? Cell->Y * R.Columns + Cell->X : INDEX_NONE;
		if (Slot != E.Slot) Moved.Emplace(Pair.Key,Slot);
	}
	Moved.Sort([](const auto& L, const auto& Q) { return L.Key.Compare(Q.Key,ESearchCase::CaseSensitive) < 0; });
	for (const auto& Pair : Moved)
	{
		auto& Row = S.Edit(Pair.Key);
		if (Pair.Value >= 0) Row.SetNumberField(TEXT("slot"),Pair.Value);
		else for (const auto* K : {TEXT("slot"),TEXT("turn")}) Row.RemoveField(K);
		Touch(Row);
	}
}

/** Try the new limits on one container at a time and name the ones that no longer hold their contents. */
static FList Unfit(FESGContext& C, const TArray<FString>& Names, const TMap<FString,FSpots>* Spots = nullptr)
{
	FList Problems;
	for (const auto& Name : Names)
	{
		FString Refusal;
		if (C.Attempt([&]
		{
			FStore One(C);
			if (Spots) KeepPlaces(One,Name,Spots->FindChecked(Name));
			One.Reopen(Name,false);
			return One.Settle();
		},Refusal)) continue;
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("container"),Name);
		Row->SetStringField(TEXT("reason"),Refusal);
		if (Problems.Num() < 64) Problems.Add(Value(Row));
	}
	return Problems;
}

bool Unchanged(const FJsonObject* Old, const FJsonObject& New)
{
	if (!Old) return false;
	auto L = MakeShared<FJsonObject>(*Old), R = MakeShared<FJsonObject>(New);
	for (const auto& Row : {L,R}) Row->RemoveField(TEXT("revision"));
	return Same(FJsonValueObject(L),FJsonValueObject(R));
}

bool DefineKind(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Kind = Str(A,TEXT("kind"));
	const auto* Old = Obj(S.Rows(TEXT("kinds")),Kind);
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!Id(Kind) || !OptionalIds(A,{TEXT("was")})) return C.Fail(TEXT("invalid_container"));
	const FString Was = Str(A,TEXT("was"));
	if (!Was.IsEmpty() || Bool(A,TEXT("remove")))
	{
		const FString From = Was.IsEmpty() ? Kind : Was;
		const auto* Known_ = Obj(S.Rows(TEXT("kinds")),From);
		if (!Known_ || (!Was.IsEmpty() && Old)) return C.Fail(TEXT("unknown_container_kind"));
		const auto Moved = Clone(*Known_);
		TArray<FString> Bags;
		for (const auto& Name : Ordered(S.Rows(TEXT("containers")))) if (Str(*S.Bag(Name),TEXT("kind")) == From) Bags.Add(Name);
		TArray<FString> Items;
		for (const auto& Name : Ordered(S.Rows(TEXT("catalog")))) if (Str(*S.Definition(Name),TEXT("inner")) == From) Items.Add(Name);
		if (Was.IsEmpty() && (Bags.Num() || Items.Num()))
		{
			C.Where = Bags.Num() ? TEXT("items/containers/") + Bags[0] : TEXT("items/catalog/") + Items[0];
			return C.Fail(TEXT("container_kind_in_use"));
		}
		S.Family(TEXT("kinds")).RemoveField(From);
		C.Output->SetNumberField(TEXT("containers"),Bags.Num());
		C.Output->SetNumberField(TEXT("revision"),Was.IsEmpty() ? 0 : Int(*Moved,TEXT("revision")));
		if (Was.IsEmpty()) return true;
		// Only the name is another one. Nothing in the containers moves.
		S.Family(TEXT("kinds")).SetObjectField(Kind,Moved);
		for (const auto& Name : Bags) S.EditBag(Name).SetStringField(TEXT("kind"),Kind);
		for (const auto& Name : Items) Ensure(S.Family(TEXT("catalog")),Name).SetStringField(TEXT("inner"),Kind);
		// The plans of all features that make such a container follow, and the luggage of the travellers.
		FJsonObject Follow;
		Follow.SetStringField(TEXT("kind"),TEXT("container_kind"));
		Follow.SetStringField(TEXT("from"),From);
		Follow.SetStringField(TEXT("to"),Kind);
		const auto Answer = C.Output;
		if (!C.Run(TEXT("rule_rename"),Follow)) return false;
		C.Output = Answer;
		return true;
	}
	if (!ValidLimits(C,A)) return false;
	auto Row = MakeShared<FJsonObject>();
	CopyLimits(A,*Row);
	if (const auto Title = A.TryGetField(TEXT("title"))) Row->SetField(TEXT("title"),Title);
	// A game that installs its catalog at every start changes nothing with the same one.
	if (Unchanged(Old,*Row))
	{
		int32 Same_ = 0;
		for (const auto& Pair : S.Rows(TEXT("containers")).Values) Same_ += Str(*Pair.Value->AsObject(),TEXT("kind")) == Kind;
		C.Output->SetNumberField(TEXT("revision"),Int(*Old,TEXT("revision")));
		C.Output->SetNumberField(TEXT("containers"),Same_);
		return true;
	}
	if (Int(A,TEXT("revision"),-1) != (Old ? Int(*Old,TEXT("revision")) : 0)) return C.Fail(TEXT("stale_container"));
	Row->SetNumberField(TEXT("revision"),Int(A,TEXT("revision")) + 1);
	const bool bExplain = Bool(A,TEXT("explain"));
	TArray<FString> Users;
	for (const auto& Name : Ordered(S.Rows(TEXT("containers")))) if (Str(*S.Bag(Name),TEXT("kind")) == Kind) Users.Add(Name);
	TMap<FString,FSpots> Spots;
	for (const auto& Name : Users) Spots.Add(Name,NotePlaces(S,Name));
	const bool bBinds = Bool(*Row,TEXT("binds")) && !(Old && Bool(*Old,TEXT("binds")));
	FList Problems;
	FString Ignored;
	auto Apply = [&] { Ensure(C.State(TEXT("items")),TEXT("kinds")).SetObjectField(Kind,Row); };
	if (bExplain) C.Attempt([&] { Apply(); Problems = Unfit(C,Users,&Spots); return C.Fail(TEXT("explained")); },Ignored);
	else
	{
		Apply();
		// The change reaches every container of the kind at once, or none.
		FStore All(C);
		for (const auto& Name : Users)
		{
			KeepPlaces(All,Name,Spots[Name]);
			All.Reopen(Name,true);
			// A vault binds what lies in it already.
			TArray<FString> Inside;
			if (bBinds) All.Each(Name,[&](const FString& Key, const FEntry&, const FString&) { Inside.Add(Key); });
			for (const auto& Key : Inside) All.Edit(Key);
		}
		if (!All.Finish(nullptr,MakeShared<FJsonObject>(),TEXT("resize"))) return false;
		C.EmitOwned(TEXT("item_container_defined"),FNote().Id(TEXT("kind"),Kind).Number(TEXT("revision"),Int(*Row,TEXT("revision"))).Number(TEXT("containers"),Users.Num()).Row);
	}
	C.Output->SetNumberField(TEXT("revision"),Int(*Row,TEXT("revision")) - int32(bExplain));
	C.Output->SetNumberField(TEXT("containers"),Users.Num());
	if (bExplain) C.Output->SetArrayField(TEXT("problems"),Problems);
	return C.Error.IsEmpty();
}

// ---- A saved world

/** Check every stored row before a release changes anything. */
static bool ValidateStoredItems(FStore& S)
{
	auto& C = S.C;
	for (const TCHAR* Key : {TEXT("holds"),TEXT("pins"),TEXT("jobs"),TEXT("payloads"),TEXT("attempts"),TEXT("recipes"),TEXT("grants")})
		for (const auto& Row : S.Rows(Key).Values)
			if (!World::AsRow(Row.Value)) return C.Fail(TEXT("invalid_inventory"));
	const auto& Catalog = S.Rows(TEXT("catalog"));
	FList Gives;
	TSet<FString> Verified;
	for (const auto& Row : Catalog.Values)
	{
		const auto* D = World::AsRow(Row.Value);
		if (!D || Str(*D,TEXT("item")) != FString(*Row.Key)) return C.Fail(TEXT("missing_definition"));
		if (!ValidDefinition(S,*D,true)) return false;
		Gives.Append(Arr(*D,TEXT("gives")));
		// Even a retired definition can have a pending expiry.
		FString Next = FString(*Row.Key);
		TSet<FString> Path;
		while (!Next.IsEmpty() && !Verified.Contains(Next))
		{
			const auto* Definition = Obj(Catalog,Next);
			if (!Definition || Path.Contains(Next)) return C.Fail(TEXT("invalid_conversion"));
			Path.Add(Next);
			Next = Str(*Definition,TEXT("turns_into"));
		}
		Verified.Append(Path);
	}
	if (!CheckProviders(C,Gives)) return false;
	const auto& Bags = S.Rows(TEXT("containers"));
	for (const auto& Row : Bags.Values)
	{
		const auto* Bag = World::AsRow(Row.Value);
		if (!Bag || !Id(FString(*Row.Key)) || !ValidLimits(C,*Bag,true) || (Bag->HasField(TEXT("kind")) && !Obj(S.Rows(TEXT("kinds")),Str(*Bag,TEXT("kind"))))) return C.Fail(TEXT("invalid_container"));
		if (!Bag->HasField(TEXT("parent")))
		{
			if (!Id(Str(*Bag,TEXT("owner")))) return C.Fail(TEXT("invalid_tree"));
			continue;
		}
		const auto* Parent = S.Stack(Str(*Bag,TEXT("parent")));
		if (!Parent || Str(*Parent,TEXT("inner")) != FString(*Row.Key) || Int(*Parent,TEXT("count")) != 1) return C.Fail(TEXT("invalid_tree"));
	}

	// No unit of an original lot can appear twice, including units held outside the inventory while an attempt
	// awaits a result or refund.
	struct FInterval { int64 First, End; };
	struct FLot
	{
		FString Item, Origin;
		int64 Cost = 0, Units = 0;
		TArray<FInterval> Pieces;
	};
	TMap<int64,FLot> Supplies;
	auto ValidLots = [&](const FJsonObject& Stack)
	{
		const auto Item = Str(Stack,TEXT("item"));
		if (!S.Definition(Item) || !Stack.HasField(TEXT("count")) || !CountValid(Stack)) return false;
		int64 Sum = 0;
		for (const auto& Entry : Arr(Stack,TEXT("lots")))
		{
			const auto* Part = World::AsRow(Entry);
			if (!Part || !OptionalIntegers(*Part,{TEXT("cost")},0)) return false;
			const int64 Birth = Int(*Part,TEXT("birth")), Units = Int(*Part,TEXT("units")), Amount = Int(*Part,TEXT("cost"),-1);
			const int64 Start = Int(*Part,TEXT("start"),Part->HasField(TEXT("start")) ? -1 : 0), End = Int(*Part,TEXT("end"));
			const FString Origin = Str(*Part,TEXT("origin"));
			if (Birth < 1 || Birth > S.Header(TEXT("created")) || Units < 1 || Units > MaxUnits || Start < 0 || Start >= End || End > Units || Origin.IsEmpty()) return false;
			auto& Lot = Supplies.FindOrAdd(Birth);
			if (Lot.Pieces.IsEmpty())
			{
				Lot.Item = Item;
				Lot.Origin = Origin;
				Lot.Units = Units;
				Lot.Cost = Amount;
			}
			else if (Lot.Item != Item || Lot.Origin != Origin || Lot.Units != Units || Lot.Cost != Amount) return false;
			Lot.Pieces.Add(FInterval{Start,End});
			Sum += End - Start;
			if (Sum > Int(Stack,TEXT("count"))) return false;
		}
		if (Sum != Int(Stack,TEXT("count"))) return false;
		auto Copy = Clone(Stack);
		Refresh(S.DefinitionOf(Stack),*Copy);
		return SameField(*Copy,Stack,TEXT("cost"));
	};
	const auto& Holds = S.Rows(TEXT("holds"));
	const auto& Jobs = S.Rows(TEXT("jobs"));
	const auto& Payloads = S.Rows(TEXT("payloads"));
	for (const auto& Row : S.Rows(TEXT("stacks")).Values)
	{
		const auto* Stack = World::AsRow(Row.Value);
		if (!Stack || !Id(FString(*Row.Key)) || !S.Definition(Str(*Stack,TEXT("item")))) return C.Fail(TEXT("missing_definition"));
		if (!ValidLots(*Stack)) return C.Fail(TEXT("invalid_lots"));
		if (Int(*Stack,TEXT("revision")) < 1 || Int(*Stack,TEXT("revision")) >= Whole || Int(*Stack,TEXT("birth")) < 1 ||
			!OptionalFields(*Stack,EJson::Object,{TEXT("links"),TEXT("state")})) return C.Fail(TEXT("invalid_inventory"));
		if (S.Owner(Str(*Stack,TEXT("container"))).IsEmpty()) return C.Fail(TEXT("invalid_tree"));
		if (Stack->HasField(TEXT("inner")))
		{
			const auto* Child = S.Bag(Str(*Stack,TEXT("inner")));
			if (!Child || Str(*Child,TEXT("parent")) != FString(*Row.Key)) return C.Fail(TEXT("invalid_tree"));
		}
		if (Stack->HasField(TEXT("hold")))
		{
			const auto* Hold = Obj(Holds,Str(*Stack,TEXT("hold")));
			if (!Hold || !Includes(Arr(*Hold,TEXT("stacks")),FString(*Row.Key))) return C.Fail(TEXT("wrong_hold"));
		}
		if (const auto* Links = Obj(*Stack,TEXT("links")))
			for (const auto& Pair : Links->Values)
			{
				const auto* Ref = Obj(Payloads,Str(*Links,FString(*Pair.Key)));
				if (!Ref || !Id(FString(*Pair.Key)) || Int(*Ref,TEXT("base")) < 1) return C.Fail(TEXT("missing_attachment"));
			}
	}
	for (const auto& Row : Holds.Values)
	{
		const auto& Hold = *Row.Value->AsObject();
		if (!Id(FString(*Row.Key)) || !Id(Str(Hold,TEXT("issuer"))) || Arr(Hold,TEXT("stacks")).IsEmpty() || !IdList(Hold,TEXT("stacks")) ||
			Int(Hold,TEXT("generation")) < 1 || Int(Hold,TEXT("generation")) != Generation(S,FString(*Row.Key))) return C.Fail(TEXT("wrong_hold"));
		for (const auto& Key : Arr(Hold,TEXT("stacks")))
		{
			const auto* Stack = S.Stack(Key->AsString());
			if (!Stack || Str(*Stack,TEXT("hold")) != FString(*Row.Key)) return C.Fail(TEXT("wrong_hold"));
		}
		if (!Bool(Hold,TEXT("job_hold"))) continue;
		const auto* Job = Obj(Jobs,FString(*Row.Key));
		if (!Job || !Works(*Job) || Int(*Job,TEXT("generation")) != Int(Hold,TEXT("generation")) || Str(*Job,TEXT("issuer")) != Str(Hold,TEXT("issuer")) ||
			!SameField(*Job,Hold,TEXT("stacks"))) return C.Fail(TEXT("wrong_hold"));
	}
	for (const auto& Row : S.Rows(TEXT("pins")).Values)
	{
		const auto& Pin = *Row.Value->AsObject();
		const auto* Target = S.Stack(Str(Pin,TEXT("stack")));
		if (!Target || Target->HasField(TEXT("spawn")) || Str(Pin,TEXT("owner")) != S.Owner(Str(*Target,TEXT("container"))) ||
			FString(*Row.Key) != Str(Pin,TEXT("owner")) + TEXT("/") + Str(Pin,TEXT("pin"))) return C.Fail(TEXT("invalid_pin"));
	}
	for (const auto& Row : S.Rows(TEXT("attempts")).Values)
		for (const auto& Entry : Arr(*Row.Value->AsObject(),TEXT("escrow")))
		{
			const auto* Lot = World::AsRow(Entry);
			const auto* Part = Lot ? Obj(*Lot,TEXT("piece")) : nullptr;
			if (!Part || !ValidLots(*Part)) return C.Fail(TEXT("invalid_lots"));
		}
	for (auto& Row : Supplies)
	{
		auto& Pieces = Row.Value.Pieces;
		Pieces.Sort([](const FInterval& A, const FInterval& B) { return A.First < B.First; });
		for (int32 I=1; I<Pieces.Num(); ++I)
			if (Pieces[I].First < Pieces[I-1].End) return C.Fail(TEXT("invalid_lots"));
	}
	for (const auto* Group : {&Jobs,&S.Rows(TEXT("recipes"))})
		for (const auto& Row : Group->Values)
		{
			const auto& Record = *Row.Value->AsObject();
			if (Group == &Jobs && (!Works(Record) && Str(Record,TEXT("status")) != TEXT("claim"))) continue;
			if (Group == &Jobs && Works(Record) && Arr(Record,TEXT("stacks")).Num() && !Obj(Holds,FString(*Row.Key))) return C.Fail(TEXT("wrong_hold"));
			if (Record.HasField(TEXT("upgrade"))) continue;
			auto Valid = [&](const FJsonObject* Product) { return Product && CountValid(*Product) && S.Definition(Str(*Product,TEXT("item"))); };
			if (!Valid(Obj(Record,TEXT("output")))) return C.Fail(TEXT("missing_definition"));
			for (const auto& Product : Arr(Record,TEXT("byproducts")))
				if (!Valid(World::AsRow(Product))) return C.Fail(TEXT("missing_definition"));
		}
	return true;
}

/** Replace the name of an item wherever a stored record of this feature uses it. */
static bool RenameIn(TSharedPtr<FJsonValue>& V, const FString& From, const FString& To)
{
	bool bFound = false;
	if (V->Type == EJson::Array)
	{
		auto Items = V->AsArray();
		for (auto& Item : Items) bFound |= RenameIn(Item,From,To);
		if (bFound) V = MakeShared<FJsonValueArray>(Items);
	}
	else if (V->Type == EJson::Object)
		for (auto& Pair : V->AsObject()->Values)
		{
			const bool bName = Pair.Key == TEXT("item") || Pair.Key == TEXT("turns_into");
			if (bName && Pair.Value->Type == EJson::String && Pair.Value->AsString() == From) { Pair.Value = Value(To); bFound = true; }
			else if (Pair.Key == TEXT("any") && Pair.Value->Type == EJson::Array)
			{
				auto Names = Pair.Value->AsArray();
				bool bHere = false;
				for (auto& Name : Names) if (Name->Type == EJson::String && Name->AsString() == From) { Name = Value(To); bHere = true; }
				if (bHere) Pair.Value = MakeShared<FJsonValueArray>(Names);
				bFound |= bHere;
			}
			else if (Pair.Key != TEXT("state") && Pair.Key != TEXT("data")) bFound |= RenameIn(Pair.Value,From,To);
		}
	return bFound;
}

static bool RenameItem(FStore& S, const FString& From, const FString& To)
{
	auto& C = S.C;
	if (!Id(To) || S.Definition(To)) return C.Fail(TEXT("invalid_migration"));
	auto Definition = Clone(*S.Definition(From));
	RemoveTraits(C,*Definition,nullptr);
	Definition->SetStringField(TEXT("item"),To);
	if (!InstallTraits(C,*Definition)) return false;
	S.Family(TEXT("catalog")).RemoveField(From);
	S.Family(TEXT("catalog")).SetObjectField(To,Definition);
	for (const TCHAR* Family : {TEXT("catalog"),TEXT("recipes"),TEXT("jobs"),TEXT("attempts"),TEXT("presets"),TEXT("parcels")})
		for (const auto& Key : Ordered(S.Rows(Family)))
		{
			TSharedPtr<FJsonValue> Copy = Value(Clone(*Obj(S.Rows(Family),Key)));
			if (RenameIn(Copy,From,To)) S.Family(Family).SetField(Key,Copy);
		}
	for (const auto& Key : Ordered(S.Rows(TEXT("stacks"))))
		if (Str(*S.Stack(Key),TEXT("item")) == From) S.Edit(Key).SetStringField(TEXT("item"),To);
	// Somebody who is away may come back with the old name.
	auto& Names = S.Family(TEXT("renamed"));
	Names.RemoveField(To);
	for (const auto& Old : Ordered(Names)) if (Str(Names,Old) == From) Names.SetStringField(Old,To);
	Names.SetStringField(From,To);
	// The plans, filters, offers and prizes of all other features follow in the same transaction.
	FJsonObject Follow;
	Follow.SetStringField(TEXT("kind"),TEXT("item"));
	Follow.SetStringField(TEXT("from"),From);
	Follow.SetStringField(TEXT("to"),To);
	return C.Run(TEXT("rule_rename"),Follow);
}

/** A definition can leave when nothing uses it any more. */
static bool RemoveItem(FStore& S, const FString& Item)
{
	auto& C = S.C;
	const FRow Old = Clone(*S.Definition(Item));
	S.Family(TEXT("catalog")).RemoveField(Item);
	for (const TCHAR* Family : {TEXT("catalog"),TEXT("recipes"),TEXT("jobs"),TEXT("attempts"),TEXT("presets"),TEXT("parcels")})
		for (const auto& Key : Ordered(S.Rows(Family)))
		{
			const auto& Row = *Obj(S.Rows(Family),Key);
			TSharedPtr<FJsonValue> Copy = Value(Clone(Row));
			if (Row.HasField(TEXT("closed_at")) || !RenameIn(Copy,Item,Item)) continue;
			C.Where = FString::Printf(TEXT("items/%s/%s"),Family,*Key);
			return C.Fail(TEXT("item_in_use"));
		}
	for (const auto& Key : Ordered(S.Rows(TEXT("stacks"))))
		if (Str(*S.Stack(Key),TEXT("item")) == Item)
		{
			C.Where = TEXT("items/stacks/") + Key;
			return C.Fail(TEXT("item_in_use"));
		}
	// Its own values as a shared trait are no use of it.
	RemoveTraits(C,*Old,nullptr);
	// Other features may still hand it out, as a prize, a reward or in a plan for later.
	FJsonObject Question;
	Question.SetStringField(TEXT("kind"),TEXT("item"));
	Question.SetStringField(TEXT("id"),Item);
	if (!C.Run(TEXT("rule_uses"),Question)) return false;
	if (Int(*C.Output,TEXT("value")))
	{
		TArray<FString> Users;
		for (const auto& V : Arr(*C.Output,TEXT("places"))) Users.Add(V->AsString());
		C.Where = FString::Join(Users,TEXT(", "));
		return C.Fail(TEXT("item_in_use"));
	}
	C.Output = MakeShared<FJsonObject>();
	for (const auto& Name : Ordered(S.Rows(TEXT("renamed"))))
		if (Str(S.Rows(TEXT("renamed")),Name) == Item) S.Family(TEXT("renamed")).RemoveField(Name);
	return true;
}

/** Bring a copy that exists under the changed definition of its item. */
static void Adapt(FESGContext& C, const FJsonObject& Was, const FJsonObject& D, FJsonObject& Row)
{
	// A field that has gone leaves the copies too, or old and new ones would never share a stack.
	const auto* Now = FieldsOf(D);
	auto Forget = [&](FJsonObject& Holder)
	{
		if (!Obj(Holder,TEXT("state"))) return;
		auto& State = Ensure(Holder,TEXT("state"));
		for (const auto& Field : FieldsOf(Was)->Values) if (!Now || !Now->HasField(Field.Key)) State.RemoveField(Field.Key);
		if (State.Values.IsEmpty()) Holder.RemoveField(TEXT("state"));
	};
	if (FieldsOf(Was))
	{
		Forget(Row);
		for (const auto& V : Arr(Row,TEXT("lots"))) Forget(*V->AsObject());
	}
	FitState(C,D,Row);
	// Without "lasts" nothing spoils any more. With a new one, or on another clock, the time of what exists begins now.
	const bool bLasts = D.HasField(TEXT("lasts"));
	if (!bLasts || Str(Was,TEXT("clock")) != Str(D,TEXT("clock")))
	{
		for (const auto* K : {TEXT("expires"),TEXT("retry_at"),TEXT("tries"),TEXT("reason"),TEXT("stuck")}) Row.RemoveField(K);
		for (const auto& V : Arr(Row,TEXT("lots"))) V->AsObject()->RemoveField(TEXT("expires"));
	}
	if (bLasts && !Row.HasField(TEXT("expires"))) Row.SetNumberField(TEXT("expires"),Deadline(D,FStore(C).Time(D)));
}

/** The whole release. With Problems it only finds the containers that would no longer hold their contents. */
static bool ApplyRelease(FESGContext& C, const FJsonObject& A, FList* Problems)
{
	static const TSet<FString> Fields = DefinitionFields().Union(Words(TEXT("define renamed remove clear")));
	static const TSet<FString> Slight = Words(TEXT("item max_stack retired"));
	if (C.bResolvedIntent || C.VisibleQuestions || (!C.Caller.IsEmpty() && C.Caller != TEXT("rules"))) return C.Fail(TEXT("access_denied"));
	const int64 Expected = Int(A,TEXT("revision"),-1);
	const auto& State = C.State(TEXT("items"));
	if (Expected < 0 || Expected >= Whole || Expected != Int(State,TEXT("catalog_revision"),State.HasField(TEXT("catalog_revision")) ? -1 : 0)) return C.Fail(TEXT("stale_catalog"));
	if (!A.HasTypedField<EJson::Array>(TEXT("updates")) || Arr(A,TEXT("updates")).Num() > 256 || !OptionalFields(State,EJson::Object,{TEXT("containers"),TEXT("catalog"),TEXT("stacks")}))
		return C.Fail(TEXT("invalid_migration"));
	FStore S(C);
	if (!ValidateStoredItems(S)) return false;
	TSet<FString> ChangedItems, Reshaped;
	TMap<FString,FRow> Former;
	FList Gives;
	bool bGrants = false;
	for (const auto& V : Arr(A,TEXT("updates")))
	{
		const auto* Update = World::AsRow(V);
		if (!Update) return C.Fail(TEXT("invalid_migration"));
		if (!Known(C,*Update,Fields)) return false;
		// Single fields change the known definition. "define" replaces it, "renamed" gives the item another name
		// and "remove" ends it.
		const auto Item = Str(*Update,TEXT("item"));
		const auto* Complete = Obj(*Update,TEXT("define"));
		const bool bRename = Update->HasField(TEXT("renamed")), bRemove = Update->HasField(TEXT("remove"));
		if (!Id(Item) || Update->Values.Num() < 2 || ((bRename || bRemove || Update->HasField(TEXT("define"))) && Update->Values.Num() != 2) || (bRemove && !Bool(*Update,TEXT("remove"))) || Update->HasField(TEXT("define")) != (Complete != nullptr) ||
			ChangedItems.Contains(Item) || !OptionalIntegers(*Update,{TEXT("max_stack")},1,MaxUnits) || !OptionalFields(*Update,EJson::Boolean,{TEXT("retired")}) || !IdList(*Update,TEXT("clear"))) return C.Fail(TEXT("invalid_migration"));
		const auto* Old = S.Definition(Item);
		if (!Old) return C.Fail(TEXT("missing_definition"));
		bGrants |= Arr(*Old,TEXT("gives")).Num() > 0;
		if (bRename)
		{
			if (!RenameItem(S,Item,Str(*Update,TEXT("renamed")))) return false;
			ChangedItems.Add(Str(*Update,TEXT("renamed")));
			continue;
		}
		if (bRemove)
		{
			if (!RemoveItem(S,Item)) return false;
			ChangedItems.Add(Item);
			continue;
		}
		Former.Add(Item,Clone(*Old));
		auto D = Complete ? Stored(*Complete) : Stored(*Old);
		D->SetStringField(TEXT("item"),Item);
		if (Complete && Bool(*Old,TEXT("retired")) && !D->HasField(TEXT("retired"))) D->SetBoolField(TEXT("retired"),true);
		bool bSlight = !Complete;
		if (!Complete)
			for (const auto& Pair : Update->Values)
			{
				bSlight &= Slight.Contains(FString(*Pair.Key));
				if (DefinitionFields().Contains(FString(*Pair.Key))) D->SetField(FString(*Pair.Key),Pair.Value);
			}
		for (const auto& Name : Arr(*Update,TEXT("clear")))
		{
			if (Name->AsString() == TEXT("item") || !D->HasField(Name->AsString()) || Update->HasField(Name->AsString())) return C.Fail(TEXT("invalid_migration"));
			D->RemoveField(Name->AsString());
		}
		// A new cap or a retirement leaves the liberties of an old definition alone.
		if ((!bSlight && !Known(C,*D,DefinitionFields())) || !ValidDefinition(S,*D,bSlight) || (!bSlight && !InstallTraits(C,*D))) return false;
		RemoveTraits(C,*Old,&*D);
		Old = S.Definition(Item);
		for (const auto* K : {TEXT("weight"),TEXT("width"),TEXT("height"),TEXT("rotate"),TEXT("slotless"),TEXT("tags"),TEXT("also_fills"),TEXT("most_owned"),TEXT("owned_by")})
			if (!SameField(*Old,*D,K)) Reshaped.Add(Item);
		Gives.Append(Arr(*D,TEXT("gives")));
		bGrants |= Arr(*D,TEXT("gives")).Num() > 0;
		S.Family(TEXT("catalog")).SetObjectField(Item,D);
		ChangedItems.Add(Item);
	}
	if (!CheckProviders(C,Gives)) return false;
	// Definitions can refer to each other. Check them together after the last one arrived.
	for (const auto& Row : S.Rows(TEXT("catalog")).Values)
	{
		TSet<FString> Path;
		for (FString Next = FString(*Row.Key); !Next.IsEmpty(); Next = Str(*S.Definition(Next),TEXT("turns_into")))
		{
			if (!S.Definition(Next) || Path.Contains(Next)) return C.Fail(TEXT("invalid_conversion"));
			Path.Add(Next);
		}
	}
	int32 Oversized = 0;
	TArray<FString> Again;
	TSet<FString> Places;
	for (const auto& Key : Ordered(S.Rows(TEXT("stacks"))))
	{
		const auto& Row = *S.Stack(Key);
		const auto Item = Str(Row,TEXT("item"));
		if (Int(Row,TEXT("count")) > Int(*S.Definition(Item),TEXT("max_stack"),1)) ++Oversized;
		if (ChangedItems.Contains(Item)) Again.Add(Key);
		if (Reshaped.Contains(Item)) Places.Add(Str(Row,TEXT("container")));
	}
	// Something that takes no cells now gives its place back, and the other way round it needs one.
	for (const auto& Key : Again)
	{
		auto& Row = S.Edit(Key);
		const auto& D = S.DefinitionOf(Row);
		if (Bool(D,TEXT("slotless"))) for (const auto* K : {TEXT("slot"),TEXT("turn")}) Row.RemoveField(K);
		if (const auto* Was = Former.Find(Str(Row,TEXT("item")))) Adapt(C,**Was,D,Row);
		FillState(D,Row);
		Refresh(D,Row);
		Touch(Row);
		if (!S.Furnish(Key)) return false;
	}
	if (Problems)
	{
		TArray<FString> Names = Places.Array();
		Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		*Problems = Unfit(C,Names);
		return true;
	}
	for (const auto& Name : Places) S.Reopen(Name,false);
	C.State(TEXT("items")).SetNumberField(TEXT("catalog_revision"),Expected + 1);
	// Worn copies follow in pages, because each of them needs a step of its own.
	if (bGrants) RegrantAll(C);
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("revision"),Expected + 1);
	C.Output->SetNumberField(TEXT("oversized"),Oversized);
	C.Output->SetNumberField(TEXT("definitions"),S.Rows(TEXT("catalog")).Values.Num());
	const auto Note = Clone(*C.Output);
	S.bGrantsLater = bGrants;
	if (!S.Finish(TEXT("item_migrated"),Note,FString())) return false;
	if (!bGrants) return true;
	const auto Answer = C.Output;
	FString Refusal;
	// What does not fit into this plan any more is done by the pages of the repair.
	const bool bDone = C.Attempt([&] { return ReconcileGrants(C,FJsonObject()); },Refusal);
	const bool bMore = !bDone || Bool(*C.Output,TEXT("more"));
	C.Output = Answer;
	C.Output->SetBoolField(TEXT("more"),bMore);
	return bDone || ESG::IsNotNow(Refusal,false) || C.Fail(Refusal);
}

bool Migrate(FESGContext& C, const FJsonObject& A)
{
	if (!Bool(A,TEXT("explain"))) return ApplyRelease(C,A,nullptr);
	static const TSet<FString> Wrong = Words(TEXT("access_denied stale_catalog invalid_migration"));
	FList Problems;
	FString Refusal, Place;
	auto Try = [&](FList* Found)
	{
		C.Attempt([&]
		{
			const bool bFine = ApplyRelease(C,A,Found);
			Place = C.Where;
			return bFine && C.Fail(TEXT("explained"));
		},Refusal);
		return Refusal == TEXT("explained");
	};
	// The containers that would no longer hold their contents, all of them. Whatever else would stop the release is
	// found by trying all of it.
	if (!Try(&Problems) || (Problems.IsEmpty() && !Try(nullptr)))
	{
		if (Wrong.Contains(Refusal)) return C.Fail(Refusal);
		Problems.Add(Value(FNote().Id(TEXT("reason"),Id(Refusal) ? Refusal : FString(TEXT("refused"))).Id(TEXT("where"),Place).Row));
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("revision"),Int(A,TEXT("revision")));
	C.Output->SetArrayField(TEXT("problems"),Problems);
	return true;
}
}
