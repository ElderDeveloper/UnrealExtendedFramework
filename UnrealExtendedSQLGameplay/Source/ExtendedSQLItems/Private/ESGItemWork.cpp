// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemWork.h"
#include "ESGPlan.h"
#include "Hash/Blake3.h"

// Recipes, jobs and paid attempts. A job reserves its inputs, keeps what it accepted in its own row and turns
// each finished unit into a claim that waits until it finds a place.
namespace ESGItems
{
static const TSet<FString>& ChargeFields()
{
	static const TSet<FString> Fields = Words(TEXT("do from roots roles owner price selection stacks stack item any tag count bound unbound variant provenance container within state traits quality revision custody birth spawn cost_shape like policy locked purpose verified access observed"));
	return Fields;
}

static bool ValidLines(FESGContext& C, const FJsonObject& A, const TCHAR* Name, bool bRequired)
{
	const auto& Lines = Arr(A,Name);
	if (!OptionalFields(A,EJson::Array,{Name}) || Lines.Num() > 64 || (bRequired && Lines.IsEmpty())) return false;
	for (const auto& V : Lines) if (V->Type != EJson::Object || !CountValid(*V->AsObject())) return false;
	return true;
}

/** What an upgrade does to its target: a new quality, or a typed patch. */
static bool ValidUpgrade(FESGContext& C, const FJsonObject& U, bool bTarget)
{
	static const TSet<FString> Fields = Words(TEXT("do stack revision item any tag traits state variant quality set add clear most"));
	return Known(C,U,Fields) && OptionalFields(U,EJson::Number,{TEXT("quality"),TEXT("most")}) && OptionalFields(U,EJson::Object,{TEXT("set"),TEXT("add")}) && IdList(U,TEXT("clear")) &&
		(U.HasField(TEXT("quality")) || U.HasField(TEXT("set")) || U.HasField(TEXT("add")) || U.HasField(TEXT("clear"))) &&
		(bTarget ? Id(Str(U,TEXT("stack"))) && Int(U,TEXT("revision")) > 0 : U.HasField(TEXT("item")) || U.HasField(TEXT("any")) || U.HasField(TEXT("tag")));
}

bool Recipe(FESGContext& C, const FJsonObject& A)
{
	static const TSet<FString> ToolFields = Words(TEXT("wear breaks"));
	FStore S(C);
	const auto Key = Str(A,TEXT("recipe"));
	const auto* Prior = Obj(S.Rows(TEXT("recipes")),Key);
	if (A.HasField(TEXT("was")))
	{
		// Only the name is another one: of the recipe, of the jobs that came from it and in the plans and filters of all features.
		const FString Was = Str(A,TEXT("was"));
		const auto* Known_ = Id(Was) ? Obj(S.Rows(TEXT("recipes")),Was) : nullptr;
		if (C.bResolvedIntent || C.VisibleQuestions || !Id(Key) || Prior || A.Values.Num() != 3 + int32(A.HasField(TEXT("do")))) return C.Fail(TEXT("invalid_recipe"));
		if (!Known_ || Int(A,TEXT("revision"),-1) != Int(*Known_,TEXT("revision"))) return C.Fail(TEXT("stale_recipe"));
		const auto Moved = Clone(*Known_);
		Moved->SetStringField(TEXT("recipe"),Key);
		S.Family(TEXT("recipes")).RemoveField(Was);
		S.Family(TEXT("recipes")).SetObjectField(Key,Moved);
		for (const TCHAR* Family : {TEXT("jobs"),TEXT("attempts")})
			for (const auto& Name : Ordered(S.Rows(Family)))
				if (Str(*Obj(S.Rows(Family),Name),TEXT("recipe")) == Was) Ensure(S.Family(Family),Name).SetStringField(TEXT("recipe"),Key);
		FJsonObject Follow;
		Follow.SetStringField(TEXT("kind"),TEXT("recipe"));
		Follow.SetStringField(TEXT("from"),Was);
		Follow.SetStringField(TEXT("to"),Key);
		if (!C.Run(TEXT("rule_rename"),Follow)) return false;
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("revision"),Int(*Moved,TEXT("revision")));
		return true;
	}
	const bool bCurrent = Int(A,TEXT("revision"),-1) == (Prior ? Int(*Prior,TEXT("revision")) : 0);
	if (C.bResolvedIntent || C.VisibleQuestions || !Id(Key) || (!bCurrent && (!Prior || Bool(A,TEXT("remove"))))) return C.Fail(TEXT("stale_recipe"));
	if (Bool(A,TEXT("remove")))
	{
		// Accepted jobs keep the recipe that they started with.
		if (!Prior) return C.Fail(TEXT("invalid_recipe"));
		S.Family(TEXT("recipes")).RemoveField(Key);
		C.Output->SetNumberField(TEXT("revision"),0);
		return true;
	}
	const auto* Product = Obj(A,TEXT("output"));
	const auto* Upgrade = Obj(A,TEXT("upgrade"));
	if ((Product != nullptr) == (Upgrade != nullptr) || !ValidLines(C,A,TEXT("price"),true) || !ValidLines(C,A,TEXT("tools"),false) || !ValidLines(C,A,TEXT("catalysts"),false) ||
		Arr(A,TEXT("price")).Num() + Arr(A,TEXT("tools")).Num() + Arr(A,TEXT("catalysts")).Num() > 64 || !OptionalFields(A,EJson::Array,{TEXT("byproducts")}) ||
		Arr(A,TEXT("byproducts")).Num() > 15 || !Id(Str(A,TEXT("lane"))) || !Id(Str(A,TEXT("route"))) || !OptionalIds(A,{TEXT("learned_fact"),TEXT("level_fact"),TEXT("variant")}) ||
		!OptionalIntegers(A,{TEXT("duration"),TEXT("min_level")},0,MAX_int32) || (A.HasField(TEXT("min_level")) && !A.HasField(TEXT("level_fact"))) ||
		(A.HasField(TEXT("fee")) && (!Id(Str(A,TEXT("currency"))) || !OptionalIntegers(A,{TEXT("fee")},1,MAX_int32)))) return C.Fail(TEXT("invalid_recipe"));
	for (const TCHAR* Name : {TEXT("price"),TEXT("catalysts"),TEXT("tools")})
		for (int32 I=0; I<Arr(A,Name).Num(); ++I)
		{
			auto Line = Clone(*Arr(A,Name)[I]->AsObject());
			C.Where = FString::Printf(TEXT("%s[%d]"),Name,I);
			const bool bTool = FCString::Strcmp(Name,TEXT("tools")) == 0;
			if (const auto* Wear = bTool ? Obj(*Line,TEXT("wear")) : nullptr)
				for (const auto& Pair : Wear->Values) if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::Number || Pair.Value->AsNumber() <= 0) return C.Fail(TEXT("invalid_recipe"));
			if (bTool && (!OptionalFields(*Line,EJson::Object,{TEXT("wear")}) || !OptionalFields(*Line,EJson::Boolean,{TEXT("breaks")}) || Int(*Line,TEXT("count"),1) != 1)) return C.Fail(TEXT("invalid_recipe"));
			if (bTool) for (const auto& Field : ToolFields) Line->RemoveField(Field);
			if (!Selector(C,*Line,true)) return C.Fail(TEXT("invalid_recipe"));
		}
	C.Where.Reset();
	if (const auto Gate = A.TryGetField(TEXT("only_when")))
		if (const FString Problem = ESG::CheckCondition(C,Gate,C.Where,TEXT("only_when"),true); !Problem.IsEmpty()) return C.Fail(Problem);
	// A misspelled name would only be missing when a player stands at the forge.
	auto Named = [&](const FJsonObject& Line, const FString& Where, const FJsonObject* Reads)
	{
		TArray<FString> Names;
		if (Line.HasField(TEXT("item"))) Names.Add(Str(Line,TEXT("item")));
		for (const auto& V : Arr(Line,TEXT("any"))) Names.Add(V->AsString());
		for (const auto& Name : Names)
		{
			const auto* D = S.Definition(Name);
			const auto* Fields = D ? FieldsOf(*D) : nullptr;
			C.Where = Where;
			if (!D) return C.Fail(TEXT("not_known"));
			if (Reads) for (const auto& Pair : Reads->Values) if (!Fields || !Obj(*Fields,FString(*Pair.Key))) return C.Fail(TEXT("undeclared_field"));
		}
		C.Where.Reset();
		return true;
	};
	for (const TCHAR* Name : {TEXT("price"),TEXT("catalysts"),TEXT("tools")})
		for (int32 I=0; I<Arr(A,Name).Num(); ++I)
			if (const auto& Line = *Arr(A,Name)[I]->AsObject(); !Named(Line,FString::Printf(TEXT("%s[%d]"),Name,I),Obj(Line,TEXT("wear")))) return false;
	auto Makes = [&](const FJsonObject* Line, const FString& Where)
	{
		if (Line && !Named(*Line,Where,nullptr)) return false;
		if (Line && ValidProduct(S,*Line)) return true;
		C.Where = Where;
		return C.Fail(TEXT("invalid_recipe"));
	};
	if (Upgrade && !ValidUpgrade(C,*Upgrade,false)) { C.Where = TEXT("upgrade"); return C.Fail(TEXT("invalid_recipe")); }
	if (Upgrade && !Named(*Upgrade,TEXT("upgrade"),nullptr)) return false;
	if (Product && !Makes(Product,TEXT("output"))) return false;
	for (int32 I=0; I<Arr(A,TEXT("byproducts")).Num(); ++I)
		if (const auto& V = Arr(A,TEXT("byproducts"))[I]; !Makes(V->Type == EJson::Object ? V->AsObject().Get() : nullptr,FString::Printf(TEXT("byproducts[%d]"),I))) return false;
	if (const auto* Quality = Obj(A,TEXT("quality")))
	{
		static const TSet<FString> Fields = Words(TEXT("from lines plus per_level least most step"));
		static const TSet<FString> Sources = Words(TEXT("mean lowest highest fixed"));
		if (!Known(C,*Quality,Fields)) return false;
		if (!Product || !Sources.Contains(Str(*Quality,TEXT("from"),TEXT("fixed"))) || !OptionalFields(*Quality,EJson::Number,{TEXT("plus"),TEXT("per_level"),TEXT("least"),TEXT("most"),TEXT("step")}) ||
			!OptionalFields(*Quality,EJson::Array,{TEXT("lines")}) || Arr(*Quality,TEXT("lines")).ContainsByPredicate([&](const auto& V) { return V->Type != EJson::Number || !Arr(A,TEXT("price")).IsValidIndex(int32(V->AsNumber())); }))
			return C.Fail(TEXT("invalid_recipe"));
	}
	if (const auto* Failure = Obj(A,TEXT("failure")))
	{
		static const TSet<FString> Fields = Words(TEXT("chance per_level returns gives"));
		if (!Known(C,*Failure,Fields)) return false;
		const double Chance = Num(*Failure,TEXT("chance"),-1), Returns = Num(*Failure,TEXT("returns"));
		if (Chance < 0 || Chance > 1 || Returns < 0 || Returns > 1 || !OptionalFields(*Failure,EJson::Number,{TEXT("per_level"),TEXT("returns")}) || Arr(*Failure,TEXT("gives")).Num() > 15) return C.Fail(TEXT("invalid_recipe"));
		for (const auto& V : Arr(*Failure,TEXT("gives"))) if (V->Type != EJson::Object || !ValidProduct(S,*V->AsObject())) return C.Fail(TEXT("invalid_recipe"));
	}
	auto Next = Clone(A);
	for (const auto* K : {TEXT("do"),TEXT("when"),TEXT("remove")}) Next->RemoveField(K);
	// A game that installs its catalog at every start changes nothing with the same one.
	if (Unchanged(Prior,*Next))
	{
		C.Output->SetNumberField(TEXT("revision"),Int(*Prior,TEXT("revision")));
		return true;
	}
	if (!bCurrent) return C.Fail(TEXT("stale_recipe"));
	Next->SetNumberField(TEXT("revision"),Int(A,TEXT("revision")) + 1);
	if (Json(*Next).Len() > 32768) return C.Fail(TEXT("definition_too_large"));
	S.Family(TEXT("recipes")).SetObjectField(Key,Next);
	C.Output->SetNumberField(TEXT("revision"),Int(*Next,TEXT("revision")));
	return true;
}

/** The roots and the proof of access of a request, for a payment that it contains. */
static void CopyReach(const FJsonObject& A, FJsonObject& To)
{
	for (const auto* Field : {TEXT("from"),TEXT("roots"),TEXT("roles"),TEXT("owner"),TEXT("access"),TEXT("verified"),TEXT("observed"),TEXT("locked")})
		if (A.HasField(Field)) To.SetField(Field,A.TryGetField(Field));
}

/** The field that a tool wears, or nothing when a release took it away or made a text of it. Then the tool no longer
 * wears out. */
static const FJsonObject* WornField(const FJsonObject& Definition, const FString& Name)
{
	const auto* Fields = FieldsOf(Definition);
	const auto* F = Fields ? Obj(*Fields,Name) : nullptr;
	const FString Type = F ? Str(*F,TEXT("type")) : FString();
	return Type == TEXT("int") || Type == TEXT("real") ? F : nullptr;
}

/** A product of several runs at once, with what it costs. */
static FRow Scaled(const FJsonObject& Template, int64 Times)
{
	auto Product = Clone(Template);
	Product->SetNumberField(TEXT("count"),Times * Int(Template,TEXT("count"),1));
	if (Template.HasField(TEXT("cost"))) Product->SetNumberField(TEXT("cost"),Times * Int(Template,TEXT("cost")));
	if (const auto* Parts = Obj(Template,TEXT("cost_parts")))
		for (const auto& Pair : Parts->Values) Ensure(*Product,TEXT("cost_parts")).SetNumberField(FString(*Pair.Key),Times * Int(*Parts,FString(*Pair.Key)));
	return Product;
}

/** Resolve a recipe completely: what is taken, what comes out, the time and the fee. The same calculation
 * serves the screen and the start. */
static bool Prepare(FESGContext& C, const FJsonObject& A, FRow Plan, FList* Shortage)
{
	FStore S(C);
	const auto* D = Obj(S.Rows(TEXT("recipes")),Str(A,TEXT("recipe")));
	const auto* Upgrade = D ? Obj(*D,TEXT("upgrade")) : nullptr;
	const FString To = Str(A,TEXT("to"));
	if (!D || !OptionalIds(A,{TEXT("variant"),TEXT("route"),TEXT("to"),TEXT("target"),TEXT("fuel_from")}) || !OptionalIntegers(A,{TEXT("batch")},1,64) || !OptionalIntegers(A,{TEXT("units")},1,1000) ||
		Str(*D,TEXT("variant")) != Str(A,TEXT("variant")) || Str(*D,TEXT("route")) != Str(A,TEXT("route")) || (Upgrade ? !A.HasField(TEXT("target")) || Int(A,TEXT("batch"),1) * Int(A,TEXT("units"),1) != 1 : !S.Bag(To)))
		return C.Fail(TEXT("invalid_route"));
	const FRow Accepted = Clone(*D);
	if (!Upgrade && !S.Access(To,A)) return false;
	int64 Level = 0;
	for (const auto* Field : {TEXT("learned_fact"),TEXT("level_fact")})
	{
		if (!Accepted->HasField(Field)) continue;
		FJsonObject Query;
		Query.SetStringField(TEXT("key"),Str(*Accepted,Field));
		// The author of the recipe asks, not the player. A skill that only the host may know still counts.
		FAuthorRights Author(C);
		if (!C.Run(TEXT("rule_read"),Query)) return false;
		if (FCString::Strcmp(Field,TEXT("learned_fact")) == 0)
		{
			if (Int(*C.Output,TEXT("value")) < 1) return C.Fail(TEXT("not_learned"));
		}
		else Level = Int(*C.Output,TEXT("value"));
	}
	if (Level < Int(*Accepted,TEXT("min_level"))) return C.Fail(TEXT("low_level"));
	if (const auto Gate = Accepted->TryGetField(TEXT("only_when")))
	{
		FAuthorRights Author(C);
		FJsonObject Query;
		Query.SetField(TEXT("when"),Gate);
		if (!C.Run(TEXT("rule_evaluate"),Query)) return false;
		const FString Holds = Str(*C.Output,TEXT("answer"));
		C.Output = MakeShared<FJsonObject>();
		if (Holds != TEXT("true")) return C.Fail(Holds == TEXT("unknown") ? TEXT("unknown") : TEXT("not_now"));
	}
	const int64 Batch = Int(A,TEXT("batch"),1), Units = Int(A,TEXT("units"),1);
	const int64 Fee = Batch * Units * Int(*Accepted,TEXT("fee")), Duration = Batch * Int(*Accepted,TEXT("duration"));
	if (Fee > MAX_int32 || Duration > MAX_int32) return C.Fail(TEXT("invalid_batch"));
	for (const auto* Field : {TEXT("recipe"),TEXT("revision"),TEXT("route"),TEXT("lane"),TEXT("variant"),TEXT("currency"),TEXT("costs"),TEXT("failure")})
		if (Accepted->HasField(Field)) Plan->SetField(Field,Accepted->TryGetField(Field));
	CopyReach(A,*Plan);
	Plan->SetNumberField(TEXT("batch"),Batch);
	Plan->SetNumberField(TEXT("units"),Units);
	Plan->SetNumberField(TEXT("duration"),Duration);
	Plan->SetNumberField(TEXT("level"),Level);
	Plan->SetStringField(TEXT("payer"),C.Issuer);
	if (Fee) Plan->SetNumberField(TEXT("fee"),Fee);
	// Inputs, tools and catalysts share one assignment, so nothing serves twice.
	const FString Fuel = Str(A,TEXT("fuel_from"));
	const int32 Inputs = Arr(*Accepted,TEXT("price")).Num(), Tools = Arr(*Accepted,TEXT("tools")).Num();
	FList Requirements, Extras, Needs, Wears;
	for (const TCHAR* Name : {TEXT("price"),TEXT("tools"),TEXT("catalysts")})
		for (const auto& V : Arr(*Accepted,Name))
		{
			auto Line = Clone(*V->AsObject());
			const bool bInput = Requirements.Num() < Inputs, bFuel = Bool(*Line,TEXT("fuel"));
			if (bFuel && Fuel.IsEmpty()) return C.Fail(TEXT("missing_fuel_place"));
			if (!Fuel.IsEmpty()) Line->SetStringField(bFuel ? TEXT("within") : TEXT("outside"),Fuel);
			if (bInput)
			{
				Needs.Add(MakeShared<FJsonValueNumber>(Batch * Int(*Line,TEXT("count"),1)));
				Line->SetNumberField(TEXT("count"),Units * Batch * Int(*Line,TEXT("count"),1));
				if (!CountValid(*Line)) return C.Fail(TEXT("invalid_batch"));
			}
			else if (Requirements.Num() < Inputs + Tools)
			{
				auto Wear = MakeShared<FJsonObject>();
				for (const auto* K : {TEXT("wear"),TEXT("breaks")}) if (Line->HasField(K)) { Wear->SetField(K,Line->TryGetField(K)); Line->RemoveField(K); }
				Wears.Add(Value(Wear));
			}
			Requirements.Add(Value(Line));
		}
	auto Price = MakeShared<FJsonObject>();
	CopyReach(A,*Price);
	Price->SetArrayField(TEXT("price"),Requirements);
	if (!Fuel.IsEmpty())
	{
		TArray<FString> Roots;
		if (!S.RootsFor(*Price,Roots)) return false;
		Roots.AddUnique(Fuel);
		FList Names;
		for (const auto& Name : Roots) Names.Add(Value(Name));
		for (const auto* K : {TEXT("from"),TEXT("roles")}) Price->RemoveField(K);
		Price->SetArrayField(TEXT("roots"),Names);
	}
	TArray<FPayment> Payments;
	// What is improved never pays for it. Another copy of the same item may.
	if (Upgrade) S.Spared.Add(Str(A,TEXT("target")));
	if (!S.Allocate(*Price,Payments,Shortage)) return false;
	if (Shortage && Shortage->Num()) return true;
	if (Payments.Num() > MaxReserved) return C.Fail(TEXT("invalid_hold"));
	FList Uses, Worn;
	const auto Chosen = S.Selection(Payments);
	double Sum = 0., Lowest = MAX_dbl, Highest = -MAX_dbl;
	int64 Counted = 0;
	const auto* Quality = Obj(*Accepted,TEXT("quality"));
	const auto& Only = Quality ? Arr(*Quality,TEXT("lines")) : Arr(*Accepted,TEXT("lines"));
	for (const auto& Pay : Payments)
	{
		const auto& Row = *S.Stack(Pay.Stack);
		TArray<int32> Lines;
		Pay.Lines.GetKeys(Lines);
		Lines.Sort();
		for (const int32 I : Lines)
		{
			const int64 N = Pay.Lines[I];
			if (I < Inputs)
			{
				auto Use = MakeShared<FJsonObject>();
				Use->SetStringField(TEXT("stack"),Pay.Stack);
				Use->SetNumberField(TEXT("line"),I);
				Use->SetNumberField(TEXT("count"),N);
				Uses.Add(Value(Use));
				if (Only.Num() && !Only.ContainsByPredicate([&](const auto& V) { return int32(V->AsNumber()) == I; })) continue;
				const double Q = Num(Row,TEXT("quality"));
				Sum += Q * N;
				Counted += N;
				Lowest = FMath::Min(Lowest,Q);
				Highest = FMath::Max(Highest,Q);
			}
			else if (I < Inputs + Tools)
			{
				auto Tool = Clone(*Wears[I - Inputs]->AsObject());
				Tool->SetStringField(TEXT("stack"),Pay.Stack);
				// A tool has to last for the whole job. Better to know before anything is spent.
				if (const auto* Wear = Obj(*Tool,TEXT("wear")))
					for (const auto& Name : Ordered(*Wear))
					{
						const double Each = Num(*Obj(*Tool,TEXT("wear")),Name) * Batch;
						const auto* F = WornField(S.DefinitionOf(Row),Name);
						if (!F) { Ensure(*Tool,TEXT("wear")).RemoveField(Name); continue; }
						if (FieldValue(Row,F,Name) - Each * Units < Num(*F,TEXT("min"),0.) - 1.e-9) return C.Fail(TEXT("worn_out"));
						Ensure(*Tool,TEXT("wear")).SetNumberField(Name,Each);
					}
				Worn.Add(Value(Tool));
			}
		}
	}
	Plan->SetArrayField(TEXT("price"),Requirements);
	Plan->SetArrayField(TEXT("selection"),Chosen);
	Plan->SetArrayField(TEXT("uses"),Uses);
	Plan->SetArrayField(TEXT("needs"),Needs);
	if (Worn.Num()) Plan->SetArrayField(TEXT("tools"),Worn);
	if (S.Rows(TEXT("catalog")).Values.Num() && Obj(*C.Root,TEXT("items"))->HasField(TEXT("catalog_revision"))) Plan->SetNumberField(TEXT("catalog_revision"),S.Header(TEXT("catalog_revision")));
	auto Scale = [&](const FJsonObject& Template)
	{
		auto Product = Scaled(Template,Batch);
		Product->SetStringField(TEXT("to"),To);
		return Product;
	};
	if (Upgrade)
	{
		const auto* Target = S.Stack(Str(A,TEXT("target")));
		auto Match = Clone(*Upgrade);
		for (const auto* K : {TEXT("quality"),TEXT("set"),TEXT("add"),TEXT("clear"),TEXT("most")}) Match->RemoveField(K);
		if (!Target || !Selector(C,*Match,true) || !S.Matches(*Match,Str(A,TEXT("target")),*Target) || Int(*Target,TEXT("count")) != 1) return C.Fail(TEXT("invalid_upgrade"));
		if (!S.Access(Str(*Target,TEXT("container")),A)) return false;
		if (Upgrade->HasField(TEXT("most")) && Num(*Target,TEXT("quality")) >= Num(*Upgrade,TEXT("most"))) return C.Fail(TEXT("best_already"));
		if (Payments.ContainsByPredicate([&](const FPayment& Pay) { return Pay.Stack == Str(A,TEXT("target")); })) return C.Fail(TEXT("missing"));
		auto Work = Clone(*Upgrade);
		for (const auto* K : {TEXT("item"),TEXT("any"),TEXT("tag"),TEXT("traits"),TEXT("state"),TEXT("variant"),TEXT("most")}) Work->RemoveField(K);
		Work->SetStringField(TEXT("stack"),Str(A,TEXT("target")));
		Work->SetNumberField(TEXT("revision"),Int(*Target,TEXT("revision")));
		Plan->SetObjectField(TEXT("upgrade"),Work);
	}
	else
	{
		const auto Output = Scale(*Obj(*Accepted,TEXT("output")));
		if (Quality)
		{
			const FString From = Str(*Quality,TEXT("from"),TEXT("fixed"));
			double Q = From == TEXT("mean") && Counted ? Sum / Counted : From == TEXT("lowest") && Counted ? Lowest : From == TEXT("highest") && Counted ? Highest : Num(*Output,TEXT("quality"));
			Q = FMath::Clamp(Q + Num(*Quality,TEXT("plus")) + Num(*Quality,TEXT("per_level")) * Level,Num(*Quality,TEXT("least"),-1.e100),Num(*Quality,TEXT("most"),1.e100));
			if (const double Step = Num(*Quality,TEXT("step")); Step > 0) Q = FMath::RoundToDouble(Q / Step) * Step;
			Output->SetNumberField(TEXT("quality"),Q);
		}
		if (!ValidProduct(S,*Output,true)) return C.Fail(TEXT("invalid_batch"));
		Plan->SetObjectField(TEXT("output"),Output);
	}
	for (const auto& V : Arr(*Accepted,TEXT("byproducts")))
	{
		const auto Product = Scale(*V->AsObject());
		if (!ValidProduct(S,*Product,true)) return C.Fail(TEXT("invalid_batch"));
		Extras.Add(Value(Product));
	}
	Plan->SetArrayField(TEXT("byproducts"),Extras);
	return true;
}

/** The level in an answer. A player who may not read the fact behind it does not learn it here either. */
static bool MaySeeLevel(FESGContext& C, const FString& Recipe)
{
	if (!ForPlayer(C)) return true;
	const FStore S(C);
	const auto* D = Obj(S.Rows(TEXT("recipes")),Recipe);
	if (!D || !D->HasField(TEXT("level_fact"))) return D != nullptr;
	FJsonObject Query;
	Query.SetStringField(TEXT("key"),Str(*D,TEXT("level_fact")));
	TGuardValue<FRow> Save(C.Output,C.Output);
	FString Refusal;
	return C.Attempt([&] { return C.Run(TEXT("rule_read"),Query); },Refusal);
}

bool PrepareRecipe(FESGContext& C, const FJsonObject& A)
{
	auto Plan = MakeShared<FJsonObject>();
	FList Shortage;
	const bool bExplain = Bool(A,TEXT("explain"));
	FString Refusal;
	auto Blocked = [&](const FString& Reason)
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetBoolField(TEXT("value"),false);
		C.Output->SetStringField(TEXT("reason"),Reason);
		if (Shortage.Num()) C.Output->SetArrayField(TEXT("missing"),Shortage);
		return true;
	};
	if (!bExplain) { if (!Prepare(C,A,Plan,nullptr)) return false; }
	else if (!C.Attempt([&] { return Prepare(C,A,Plan,&Shortage); },Refusal)) return Blocked(Refusal);
	else if (Shortage.Num()) return Blocked(TEXT("missing"));
	// Include the opt-in in the quote. The name comes from the accepted job,
	// never from an override of the product or its authored provenance.
	if (Bool(A,TEXT("trace_output")))
	{
		const auto* Product = Obj(*Plan,TEXT("output"));
		if (!Product || Product->HasField(TEXT("provenance"))) return C.Fail(TEXT("invalid_output"));
		Plan->SetBoolField(TEXT("trace_output"),true);
	}
	const FString Canonical = Json(*Plan);
	const FTCHARToUTF8 Utf8(*Canonical);
	Plan->SetStringField(TEXT("quote"),LexToString(FBlake3::HashBuffer(Utf8.Get(),Utf8.Length())));
	Plan->SetBoolField(TEXT("value"),true);
	if (C.Operation != TEXT("item_job_start") && !MaySeeLevel(C,Str(A,TEXT("recipe")))) Plan->RemoveField(TEXT("level"));
	C.Output = Plan;
	return true;
}

// ---- Jobs

/** A job of an earlier release named its inputs only as stacks and had one unit. */
static FRow CurrentJob(const FStore& S, const FJsonObject& Stored)
{
	auto Job = Clone(Stored);
	if (!Works(Stored) && !Job->HasField(TEXT("claims")) && Str(*Job,TEXT("status")) != TEXT("claim")) return Job;
	if (Str(*Job,TEXT("status")) == TEXT("claim") && !Job->HasField(TEXT("claims")))
	{
		FList Claims;
		if (Job->HasField(TEXT("output"))) Claims.Add(Job->TryGetField(TEXT("output")));
		Claims.Append(Arr(*Job,TEXT("byproducts")));
		Job->SetArrayField(TEXT("claims"),Claims);
		Job->SetNumberField(TEXT("done"),1);
	}
	if (!Job->HasField(TEXT("units"))) Job->SetNumberField(TEXT("units"),1);
	if (Works(Stored) && !Job->HasField(TEXT("needs")))
	{
		const auto* Upgrade = Obj(*Job,TEXT("upgrade"));
		FList Uses;
		int64 Total = 0;
		for (const auto& V : Arr(*Job,TEXT("stacks")))
		{
			const auto* Row = S.Stack(V->AsString());
			if (!Row || (Upgrade && Str(*Upgrade,TEXT("stack")) == V->AsString())) continue;
			auto Use = MakeShared<FJsonObject>();
			Use->SetStringField(TEXT("stack"),V->AsString());
			Use->SetNumberField(TEXT("line"),0);
			Use->SetNumberField(TEXT("count"),Int(*Row,TEXT("count")));
			Total += Int(*Row,TEXT("count"));
			Uses.Add(Value(Use));
		}
		Job->SetArrayField(TEXT("uses"),Uses);
		Job->SetArrayField(TEXT("needs"),FList{MakeShared<FJsonValueNumber>(Total)});
	}
	return Job;
}

static FNote JobNote(const FString& Key, const FJsonObject& Job)
{
	auto Note = FNote().Id(TEXT("job"),Key).Id(TEXT("worker"),Str(Job,TEXT("issuer"))).From(Job,{TEXT("recipe"),TEXT("lane"),TEXT("line"),TEXT("batch"),TEXT("units"),TEXT("done"),TEXT("due")});
	if (const auto* Product = Obj(Job,TEXT("output"))) Note.From(*Product,{TEXT("item"),TEXT("count"),TEXT("to")});
	if (const auto* Upgrade = Obj(Job,TEXT("upgrade"))) Note.From(*Upgrade,{TEXT("stack")});
	return Note;
}

static bool Scheduling(const FESGContext& C)
{
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	return Rules && Rules->HasField(TEXT("scheduling"));
}

bool StartJob(FESGContext& C, const FJsonObject& Input)
{
	const auto Key = Str(Input,TEXT("job"));
	const bool bRecipe = Input.HasField(TEXT("recipe"));
	auto Job = MakeShared<FJsonObject>();
	if (bRecipe)
	{
		if (!PrepareRecipe(C,Input)) return false;
		if (Str(*C.Output,TEXT("quote")) != Str(Input,TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
		Job = C.Output;
		if (Bool(*Job,TEXT("trace_output")))
		{
			Ensure(*Job,TEXT("output")).SetStringField(TEXT("provenance"),Key);
			Job->RemoveField(TEXT("trace_output"));
		}
		C.Output = MakeShared<FJsonObject>();
	}
	else if (Bool(Input,TEXT("trace_output")) || Input.HasField(TEXT("byproducts")) || Input.HasField(TEXT("quote")) || Input.HasField(TEXT("batch"))) return C.Fail(TEXT("invalid_job"));
	FStore S(C);
	const FString Lane = bRecipe ? Str(*Job,TEXT("lane")) : Str(Input,TEXT("lane")), Line = Str(Input,TEXT("line"));
	const int64 Units = Int(Input,TEXT("units"),1), Duration = bRecipe ? Int(*Job,TEXT("duration")) : Int(Input,TEXT("duration"));
	if (!OptionalIntegers(Input,{TEXT("duration")},0,MAX_int32) || !OptionalIds(Input,{TEXT("lane"),TEXT("line")}) || !Id(Key) || Obj(S.Rows(TEXT("jobs")),Key) || Units < 1 || Units > 1000 ||
		(!bRecipe && Input.HasField(TEXT("output")) == Input.HasField(TEXT("upgrade"))) || (Units > 1 && !bRecipe && !Input.HasField(TEXT("price")))) return C.Fail(TEXT("invalid_job"));
	const auto* Product = bRecipe ? Obj(*Job,TEXT("output")) : Obj(Input,TEXT("output"));
	const auto* Upgrade = bRecipe ? Obj(*Job,TEXT("upgrade")) : Obj(Input,TEXT("upgrade"));
	if (!Product && !Upgrade) return C.Fail(TEXT("invalid_job"));
	// Nobody could ever collect what is bound to somebody else.
	auto Foreign = [&](const FJsonObject& Row) { return Row.HasField(TEXT("bound")) && S.Bag(Str(Row,TEXT("to"))) && Str(Row,TEXT("bound")) != S.Owner(Str(Row,TEXT("to"))); };
	if ((Product && Foreign(*Product)) || Arr(*Job,TEXT("byproducts")).ContainsByPredicate([&](const auto& V) { return Foreign(*V->AsObject()); })) return C.Fail(TEXT("bound"));
	FHoldRequest R;
	R.Hold = Key;
	R.bJob = true;
	TArray<FPayment> Payments;
	if (Upgrade)
	{
		const auto* Target = S.Stack(Str(*Upgrade,TEXT("stack")));
		if (!ValidUpgrade(C,*Upgrade,true) || !Target || Units != 1 || Int(*Target,TEXT("count")) != 1 || Int(*Upgrade,TEXT("revision")) != Int(*Target,TEXT("revision")) ||
			(Upgrade->HasField(TEXT("quality")) && Num(*Upgrade,TEXT("quality")) <= Num(*Target,TEXT("quality")))) return C.Fail(TEXT("invalid_upgrade"));
		R.Target = Str(*Upgrade,TEXT("stack"));
		// Find out now whether the change is possible at all.
		FString Refusal;
		C.Attempt([&] { FStore Trial(C); FNote Ignored; return Patch(Trial,R.Target,*Upgrade,Ignored) && C.Fail(TEXT("possible")); },Refusal);
		if (Refusal != TEXT("possible")) return C.Fail(Refusal);
	}
	else if (!bRecipe)
	{
		if (Bool(S.DefinitionOf(*Product),TEXT("retired"))) return C.Fail(TEXT("retired_item"));
		if (!S.Bag(Str(*Product,TEXT("to"))) || !ValidProduct(S,*Product,true)) return C.Fail(TEXT("invalid_output"));
	}
	if (bRecipe)
	{
		// Reserve what the units and the tools need. A catalyst only has to be there.
		TMap<FString,int64> Counts;
		TArray<FString> Order;
		auto Add = [&](const FString& Stack, int64 N) { if (!Counts.Contains(Stack)) Order.Add(Stack); Counts.FindOrAdd(Stack) += N; };
		for (const auto& V : Arr(*Job,TEXT("uses"))) Add(Str(*V->AsObject(),TEXT("stack")),Int(*V->AsObject(),TEXT("count")));
		for (const auto& V : Arr(*Job,TEXT("tools"))) Add(Str(*V->AsObject(),TEXT("stack")),1);
		for (const auto& Stack : Order)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("stack"),Stack);
			Row->SetNumberField(TEXT("count"),Counts[Stack]);
			if (S.Stack(Stack)->HasField(TEXT("spawn"))) Row->SetField(TEXT("spawn"),S.Stack(Stack)->TryGetField(TEXT("spawn")));
			R.Stacks.Add(Value(Row));
		}
	}
	else if (Input.HasField(TEXT("price")))
	{
		if (Input.HasField(TEXT("stacks")) || Input.HasField(TEXT("fuel_from"))) return C.Fail(TEXT("invalid_job"));
		if (Upgrade) S.Spared.Add(R.Target);
		auto Price = Clone(Input);
		FList Lines, Needs;
		for (const auto& V : Arr(Input,TEXT("price")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("bad_price"));
			auto Row = Clone(*V->AsObject());
			if (Row->HasField(TEXT("fuel"))) return C.Fail(TEXT("bad_price")); // Only a recipe knows where the fuel lies.
			Needs.Add(MakeShared<FJsonValueNumber>(Int(*Row,TEXT("count"),1)));
			Row->SetNumberField(TEXT("count"),Units * Int(*Row,TEXT("count"),1));
			Lines.Add(Value(Row));
		}
		Price->SetArrayField(TEXT("price"),Lines);
		if (!S.Allocate(*Price,Payments)) return false;
		R.Stacks = S.Selection(Payments);
		FList Uses;
		for (const auto& Pay : Payments)
		{
			TArray<int32> Rows;
			Pay.Lines.GetKeys(Rows);
			Rows.Sort();
			for (const int32 I : Rows)
			{
				auto Use = MakeShared<FJsonObject>();
				Use->SetStringField(TEXT("stack"),Pay.Stack);
				Use->SetNumberField(TEXT("line"),I);
				Use->SetNumberField(TEXT("count"),Pay.Lines[I]);
				Uses.Add(Value(Use));
			}
		}
		Job->SetArrayField(TEXT("uses"),Uses);
		Job->SetArrayField(TEXT("needs"),Needs);
	}
	else R.Stacks = Arr(Input,TEXT("stacks"));
	if (!R.Target.IsEmpty())
	{
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("stack"),R.Target);
		R.Stacks.Add(Value(Row));
	}
	if (!Lane.IsEmpty() && Line.IsEmpty())
	{
		int64 Busy = 0;
		for (const auto& Pair : S.Rows(TEXT("jobs")).Values)
			if (const auto& Other = *Pair.Value->AsObject(); Works(Other) && Str(Other,TEXT("lane")) == Lane) ++Busy;
		if (Busy >= Int(Input,TEXT("lanes"),1)) return C.Fail(TEXT("busy"));
	}
	// The product must be able to lie there one day, and with needs_room it must fit today.
	const FString To = Product ? Str(*Product,TEXT("to")) : FString();
	if (Product && !FStore::Accepts(S.Rules(*S.Bag(To)).Accepts,S.DefinitionOf(*Product))) return C.Fail(TEXT("not_accepted"));
	if (Product && Bool(Input,TEXT("needs_room")))
	{
		FString Refusal;
		C.Attempt([&] { FStore Trial(C); auto Work = Clone(*Product); CopyReach(Input,*Work); Work->RemoveField(TEXT("from")); return Trial.Give(*Work,C.Now) && Trial.Settle() && C.Fail(TEXT("possible")); },Refusal);
		if (Refusal != TEXT("possible")) return C.Fail(Refusal);
	}
	const int64 Fee = bRecipe ? Int(*Job,TEXT("fee")) : Int(Input,TEXT("fee"));
	const FString Currency = bRecipe ? Str(*Job,TEXT("currency")) : Str(Input,TEXT("currency"));
	if (Fee || Input.HasField(TEXT("fee")))
	{
		if (Fee < 1 || Fee > MAX_int32 || !Id(Currency)) return C.Fail(TEXT("invalid_fee"));
		FJsonObject Debit;
		Debit.SetStringField(TEXT("key"),Currency);
		Debit.SetNumberField(TEXT("amount"),-double(Fee));
		// The author of the recipe chose the currency. Without a recipe it came with the request.
		TGuardValue<bool> Author(C.bResolvedIntent,C.bResolvedIntent && !bRecipe);
		if (!C.Run(TEXT("rule_change"),Debit)) return false;
		C.Output = MakeShared<FJsonObject>();
	}
	FList Reserved;
	int64 Generation_ = 0;
	if (!Reserve(S,R,Input,Reserved,Generation_)) return false;
	// A part of a stack was reserved as a stack of its own. The job knows it by that name.
	TMap<FString,FString> Names;
	for (int32 I=0; I<Reserved.Num(); ++I)
		Names.Add(R.Stacks[I]->Type == EJson::Object ? Str(*R.Stacks[I]->AsObject(),TEXT("stack")) : R.Stacks[I]->AsString(),Reserved[I]->AsString());
	if (!Job->HasField(TEXT("needs")))
	{
		FList Uses;
		int64 Total = 0;
		for (const auto& V : Reserved)
		{
			if (V->AsString() == R.Target) continue;
			auto Use = MakeShared<FJsonObject>();
			Use->SetStringField(TEXT("stack"),V->AsString());
			Use->SetNumberField(TEXT("line"),0);
			Use->SetNumberField(TEXT("count"),Int(*S.Stack(V->AsString()),TEXT("count")));
			Total += Int(*S.Stack(V->AsString()),TEXT("count"));
			Uses.Add(Value(Use));
		}
		Job->SetArrayField(TEXT("uses"),Uses);
		Job->SetArrayField(TEXT("needs"),FList{MakeShared<FJsonValueNumber>(Total)});
	}
	else
		for (const TCHAR* List : {TEXT("uses"),TEXT("tools")})
			for (const auto& V : Arr(*Job,List)) V->AsObject()->SetStringField(TEXT("stack"),Names.FindRef(Str(*V->AsObject(),TEXT("stack"))));
	for (const auto* K : {TEXT("from"),TEXT("roots"),TEXT("roles"),TEXT("owner"),TEXT("access"),TEXT("verified"),TEXT("observed"),TEXT("locked"),TEXT("price"),TEXT("selection"),TEXT("value"),TEXT("payer")}) Job->RemoveField(K);
	if (!bRecipe)
	{
		for (const auto* K : {TEXT("output"),TEXT("upgrade"),TEXT("lane")}) if (Input.HasField(K)) Job->SetField(K,Input.TryGetField(K));
		if (Fee) { Job->SetNumberField(TEXT("fee"),Fee); Job->SetStringField(TEXT("currency"),Currency); }
	}
	Job->SetStringField(TEXT("job"),Key);
	Job->SetStringField(TEXT("issuer"),C.Issuer);
	Job->SetArrayField(TEXT("stacks"),Reserved);
	Job->SetNumberField(TEXT("generation"),Generation_);
	Job->SetNumberField(TEXT("units"),Units);
	Job->SetNumberField(TEXT("done"),0);
	Job->SetNumberField(TEXT("duration"),Duration);
	Job->SetNumberField(TEXT("since"),C.Now);
	Job->SetNumberField(TEXT("due"),C.Now + Duration);
	Job->SetStringField(TEXT("status"),TEXT("active"));
	if (Bool(Input,TEXT("auto"))) Job->SetBoolField(TEXT("auto"),true);
	if (!To.IsEmpty())
	{
		// The name of a container can serve somebody else later. Remember whose place was meant.
		Job->SetStringField(TEXT("owner"),S.Owner(To));
		if (S.Bag(To)->HasField(TEXT("birth"))) Job->SetField(TEXT("to_birth"),S.Bag(To)->TryGetField(TEXT("birth")));
	}
	if (!Line.IsEmpty()) Job->SetStringField(TEXT("line"),Line);
	S.Family(TEXT("jobs")).SetObjectField(Key,Job);
	// The products count for their limits from now on. Better to know before anything is spent.
	const FString Receiver = To.IsEmpty() ? FString() : S.Player(S.Root(To));
	auto Promise = [&](const FJsonObject& Row) { S.Promises.FindOrAdd(Receiver + TEXT("/") + Str(Row,TEXT("item"))) += Units * Int(Row,TEXT("count"),1); };
	if (const auto* Made = Obj(*Job,TEXT("output"))) Promise(*Made);
	for (const auto& V : Arr(*Job,TEXT("byproducts"))) Promise(*V->AsObject());
	if (!S.Finish(TEXT("item_reserved"),FNote().Id(TEXT("hold"),Key).Number(TEXT("generation"),Generation_).Id(TEXT("holder"),C.Issuer).Id(TEXT("purpose"),TEXT("job")).Number(TEXT("stacks"),Reserved.Num()).Row,TEXT("reserve"))) return false;
	C.Output->SetNumberField(TEXT("generation"),Generation_);
	C.Output->SetArrayField(TEXT("stacks"),Reserved);
	C.Output->SetNumberField(TEXT("due"),C.Now + Duration);
	const auto Answer = C.Output;
	if (!Line.IsEmpty())
	{
		// The line of Rules owns the time: its lanes, its queue, a pause, a hurry and the retry after a refusal.
		FJsonObject Plan, Step, Undo;
		Step.SetStringField(TEXT("do"),TEXT("item_job_complete"));
		Step.SetStringField(TEXT("job"),Key);
		Undo.SetStringField(TEXT("do"),TEXT("item_job_cancel"));
		Undo.SetStringField(TEXT("job"),Key);
		Plan.SetStringField(TEXT("job"),Key);
		Plan.SetStringField(TEXT("line"),Line);
		Plan.SetNumberField(TEXT("duration"),Duration);
		Plan.SetNumberField(TEXT("units"),Units);
		if (Units > 1) Plan.SetNumberField(TEXT("interval"),FMath::Max<int64>(Duration,1));
		for (const auto* K : {TEXT("lanes"),TEXT("capacity"),TEXT("priority"),TEXT("clock"),TEXT("retry_after"),TEXT("retries")}) if (Input.HasField(K)) Plan.SetField(K,Input.TryGetField(K));
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Ended = Rules ? Obj(*Rules,TEXT("job_generations")) : nullptr;
		const auto* Row = Ended ? Obj(*Ended,Key) : nullptr;
		Plan.SetNumberField(TEXT("generation"),(Row ? Int(*Row,TEXT("generation")) : Ended ? Int(*Ended,Key) : 0) + 1);
		Plan.SetArrayField(TEXT("actions"),FList{Value(Clone(Step))});
		Plan.SetArrayField(TEXT("if_cancelled"),FList{Value(Clone(Undo))});
		if (!C.Run(TEXT("rule_schedule"),Plan)) return false;
		const auto Placed = C.Output;
		auto& Mine = Ensure(S.Family(TEXT("jobs")),Key);
		Mine.SetNumberField(TEXT("schedule"),Int(Plan,TEXT("generation")));
		if (Placed->HasField(TEXT("due"))) Mine.SetField(TEXT("due"),Placed->TryGetField(TEXT("due")));
		else Mine.RemoveField(TEXT("due"));
		if (Placed->HasField(TEXT("due"))) Answer->SetField(TEXT("due"),Placed->TryGetField(TEXT("due")));
		else Answer->RemoveField(TEXT("due"));
	}
	C.Output = Answer;
	C.EmitOwned(TEXT("item_job_started"),JobNote(Key,*Obj(S.Rows(TEXT("jobs")),Key)).Row);
	return C.Error.IsEmpty();
}

/** End the reservation of a job and give back what is left of its inputs and its tools. */
static bool ReleaseInputs(FStore& S, const FString& Key, FJsonObject& Job)
{
	FList Left;
	for (const auto& V : Arr(Job,TEXT("stacks"))) if (S.Stack(V->AsString())) Left.Add(V);
	Job.SetArrayField(TEXT("stacks"),FList());
	if (!Obj(S.Rows(TEXT("holds")),Key)) return true;
	Ensure(S.Family(TEXT("holds")),Key).SetArrayField(TEXT("stacks"),Left);
	return Unreserve(S,Key);
}

static void CloseJob(FStore& S, const FString& Key, const FJsonObject& Job)
{
	S.Family(TEXT("jobs")).SetObjectField(Key,Clone(Job));
	Close(S,TEXT("jobs"),Key,{TEXT("job"),TEXT("issuer"),TEXT("status"),TEXT("recipe"),TEXT("revision"),TEXT("route"),TEXT("variant"),TEXT("lane"),TEXT("line"),TEXT("batch"),TEXT("units"),TEXT("done"),TEXT("fee"),TEXT("level"),TEXT("duration"),TEXT("due"),TEXT("quote"),TEXT("generation")});
}

/** Some units of a claim with exactly their share of its cost. */
static FRow ClaimPart(const FJsonObject& Claim, int64 From, int64 Until)
{
	const int64 Count = Int(Claim,TEXT("count"),1);
	auto Portion = [&](int64 Amount) { return Share(Amount,Until,Count) - Share(Amount,From,Count); };
	auto Part = Clone(Claim);
	for (const auto* K : {TEXT("unit"),TEXT("units"),TEXT("spoiled")}) Part->RemoveField(K);
	Part->SetNumberField(TEXT("count"),Until - From);
	if (Claim.HasField(TEXT("cost"))) Part->SetNumberField(TEXT("cost"),Portion(Int(Claim,TEXT("cost"))));
	if (const auto* Inputs = Obj(Claim,TEXT("cost_parts")))
		for (const auto& Pair : Inputs->Values) Ensure(*Part,TEXT("cost_parts")).SetNumberField(FString(*Pair.Key),Portion(Int(*Inputs,FString(*Pair.Key))));
	return Part;
}

/** Put finished products of a job into their container. */
static bool HandOver(FESGContext& C, const FString& Key, const FJsonObject& Job, const FJsonObject& A, FRow Output, bool bAnchors)
{
	FStore S(C);
	const FString To = Str(A,TEXT("to"),Str(*Output,TEXT("to")));
	const auto* B = S.Bag(To);
	if (!B) return C.Fail(TEXT("invalid_tree"));
	// Another container may have the name by now. Only the owner who was meant, or the worker, gets the product.
	const FString Meant = Str(Job,TEXT("owner")), Now = S.Owner(To);
	if (!Meant.IsEmpty() && Now != Meant && (!A.HasField(TEXT("to")) || Now != C.Issuer)) return C.Fail(TEXT("not_yours"));
	if (!A.HasField(TEXT("to")) && Job.HasField(TEXT("to_birth")) && Int(Job,TEXT("to_birth")) != Int(*B,TEXT("birth")) && Now != C.Issuer) return C.Fail(TEXT("not_yours"));
	Output->SetStringField(TEXT("to"),To);
	if (!bAnchors) for (const auto* K : {TEXT("slot"),TEXT("slot_name"),TEXT("turn")}) Output->RemoveField(K);
	// A name that was taken in the meantime must not keep the product back.
	if (S.Stack(Str(*Output,TEXT("stack")))) Output->RemoveField(TEXT("stack"));
	Output->RemoveField(TEXT("access"));
	if (const auto* Access = Obj(A,TEXT("access"))) Output->SetObjectField(TEXT("access"),Clone(*Access));
	Output->SetBoolField(TEXT("verified"),Bool(A,TEXT("verified")));
	// A product counts since the job began, for the player who was meant to have it.
	S.bUnlimited = Meant.IsEmpty() || Now == Meant;
	if (!S.Give(*Output,C.Now,false,true)) return false;
	const auto Note = FNote().From(*Output,{TEXT("item")}).Number(TEXT("count"),Int(*Output,TEXT("count"),1)).Id(TEXT("to"),To).Id(TEXT("container"),To).Id(TEXT("owner"),Now)
		.Id(TEXT("stack"),S.TransferCount == 1 ? Str(*C.Output,TEXT("stack")) : FString()).Id(TEXT("cause"),TEXT("craft")).Id(TEXT("job"),Key);
	return S.Finish(TEXT("item_given"),Note.Row,TEXT("craft"));
}

/** Which finished units a claim holds. They are numbered, and the units that failed have numbers of their own. The claim
 * of a former release is one unit. */
struct FUnits
{
	int64 First = 0, Count = 1;
	explicit FUnits(const FJsonObject& Claim) : First(Int(Claim,TEXT("unit"))), Count(Int(Claim,TEXT("units"),1)) {}
	/** Copies of this claim that belong to the units before one. */
	int64 Before(int64 Unit, int64 Copies) const { return Share(Copies,FMath::Clamp<int64>(Unit - First,0,Count),Count); }
};

/** The greatest number below Over that fits, found with trials that leave nothing behind. */
static int64 MostThatFit(FESGContext& C, int64 Over, TFunctionRef<bool(int64)> Body)
{
	int64 Fits = 0;
	while (Over - Fits > 1)
	{
		const int64 Middle = Fits + (Over - Fits) / 2;
		FString Probe;
		C.Attempt([&] { return Body(Middle) && C.Fail(TEXT("possible")); },Probe);
		(Probe == TEXT("possible") ? Fits : Over) = Middle;
	}
	return Fits;
}

/** Deliver what a job has finished. A finished unit comes whole, the product with its by-products, and of several units
 * a bag takes as many as fit. With "partial" it also takes single copies of a unit that it cannot hold. The rest waits
 * as a claim until there is room again. */
static bool Deliver(FESGContext& C, const FString& Key, const FJsonObject& A)
{
	static const TSet<FString> Crowded = Words(TEXT("no_room too_heavy too_many search_limit"));
	FRow Job = MakeShared<FJsonObject>();
	{
		FStore S(C);
		Job = CurrentJob(S,*Obj(S.Rows(TEXT("jobs")),Key));
	}
	const auto Claims = Arr(*Job,TEXT("claims"));
	int64 Given = 0, Rest = 0;
	int32 Products = 0;
	FString Reason, Refusal;
	auto Hand = [&](const FJsonObject& Claim, int64 From, int64 Until)
	{
		if (From >= Until) return true;
		// A slot that is taken by now is no reason to keep the product back.
		FString Taken;
		if (!A.HasField(TEXT("to")) && (Claim.HasField(TEXT("slot")) || Claim.HasField(TEXT("slot_name"))) &&
			C.Attempt([&] { return HandOver(C,Key,*Job,A,ClaimPart(Claim,From,Until),true); },Taken)) return true;
		return HandOver(C,Key,*Job,A,ClaimPart(Claim,From,Until),false);
	};
	FList Waiting;
	for (const bool bSpoiled : {false,true})
	{
		FList Mine;
		int64 First = Never, End = 0;
		for (const auto& V : Claims)
		{
			if (Bool(*V->AsObject(),TEXT("spoiled")) != bSpoiled) continue;
			const FUnits U(*V->AsObject());
			First = FMath::Min(First,U.First);
			End = FMath::Max(End,U.First + U.Count);
			Mine.Add(V);
		}
		if (Mine.IsEmpty()) continue;
		auto Whole_ = [&](int64 Units)
		{
			for (const auto& V : Mine)
			{
				const auto& Claim = *V->AsObject();
				if (!Hand(Claim,0,FUnits(Claim).Before(First + Units,Int(Claim,TEXT("count"),1)))) return false;
			}
			return true;
		};
		int64 Units = End - First;
		if (!C.Attempt([&] { return Whole_(Units); },Refusal))
		{
			if (!Crowded.Contains(Refusal)) return C.Fail(Refusal);
			if (Reason.IsEmpty()) Reason = Refusal;
			Units = MostThatFit(C,Units,Whole_);
			if (Units && !C.Attempt([&] { return Whole_(Units); },Refusal)) return C.Fail(Refusal);
		}
		for (const auto& V : Mine)
		{
			const auto& Claim = *V->AsObject();
			const FUnits U(Claim);
			const int64 Count = Int(Claim,TEXT("count"),1), Fits = U.Before(First + Units,Count);
			Given += Fits;
			Products += Fits > 0;
			if (Fits == Count) continue;
			auto Part = ClaimPart(Claim,Fits,Count);
			const int64 Start = FMath::Max(U.First,First + Units);
			Part->SetNumberField(TEXT("unit"),Start);
			Part->SetNumberField(TEXT("units"),U.First + U.Count - Start);
			if (bSpoiled) Part->SetBoolField(TEXT("spoiled"),true);
			Waiting.Add(Value(Part));
		}
	}
	FList Left;
	TSet<FString> Full;
	for (const auto& V : Waiting)
	{
		const auto& Claim = *V->AsObject();
		const int64 Count = Int(Claim,TEXT("count"),1);
		const FString Kind = Str(Claim,TEXT("item")) + TEXT("/") + Str(Claim,TEXT("to"));
		int64 Fits = 0;
		if (Bool(A,TEXT("partial")) && !Full.Contains(Kind))
		{
			Fits = C.Attempt([&] { return Hand(Claim,0,Count); },Refusal) ? Count : MostThatFit(C,Count,[&](int64 Copies) { return Hand(Claim,0,Copies); });
			if (Fits && Fits < Count && !C.Attempt([&] { return Hand(Claim,0,Fits); },Refusal)) return C.Fail(Refusal);
			if (Fits < Count) Full.Add(Kind);
		}
		Given += Fits;
		Rest += Count - Fits;
		Products += Fits > 0;
		if (!Fits) { Left.Add(V); continue; }
		if (Fits == Count) continue;
		// A unit that was opened is no longer whole. What is left of it counts as one.
		auto Part = ClaimPart(Claim,Fits,Count);
		const FUnits U(Claim);
		Part->SetNumberField(TEXT("unit"),U.First + U.Count - 1);
		Part->SetNumberField(TEXT("units"),1);
		if (Bool(Claim,TEXT("spoiled"))) Part->SetBoolField(TEXT("spoiled"),true);
		Left.Add(Value(Part));
	}
	if (!Given) return C.Fail(Reason);
	FStore After(C);
	Job->SetArrayField(TEXT("claims"),Left);
	const bool bEnded = !Works(*Job) && Left.IsEmpty();
	if (bEnded) Job->SetStringField(TEXT("status"),TEXT("collected"));
	if (bEnded) CloseJob(After,Key,*Job);
	else After.Family(TEXT("jobs")).SetObjectField(Key,Job);
	C.Output->SetNumberField(TEXT("count"),Given);
	if (Rest) C.Output->SetNumberField(TEXT("left"),Rest);
	auto Note = JobNote(Key,*Job).Number(TEXT("products"),Products).Number(TEXT("count"),Given);
	if (Rest) Note.Number(TEXT("left"),Rest);
	C.EmitOwned(TEXT("item_job_collected"),Note.Row);
	return C.Error.IsEmpty();
}

/** One finished unit: spend its share of the inputs, wear the tools and turn the product into a claim. */
static bool FinishUnit(FESGContext& C, const FString& Key, FRow Job)
{
	static constexpr int32 MostParts = 64;
	FStore S(C);
	const int64 Units = Int(*Job,TEXT("units"),1), Done = Int(*Job,TEXT("done")) + 1, Batch = Int(*Job,TEXT("batch"),1);
	const auto* Failure = Obj(*Job,TEXT("failure"));
	// The luck of a unit belongs to the unit. A try that was refused, for example for want of time, changes nothing.
	const bool bFailed = Failure && C.RandomOf(FString::Printf(TEXT("item_job|%s|%lld|%lld"),*Key,Int(*Job,TEXT("since")),Done)) < Num(*Failure,TEXT("chance")) + Num(*Failure,TEXT("per_level")) * Int(*Job,TEXT("level"));
	const double Returns = bFailed ? Num(*Failure,TEXT("returns")) : 0.;
	int64 Cost = 0;
	bool bKnown = true;
	TMap<FString,int64> Parts;
	const auto& Needs = Arr(*Job,TEXT("needs"));
	auto Uses = Arr(*Job,TEXT("uses"));
	for (int32 I=0; I<Needs.Num(); ++I)
	{
		int64 Need = int64(Needs[I]->AsNumber());
		// 0.29 of a hundred are 29, although the computer calculates 28.999999999999996.
		int64 Spared = int64(FMath::FloorToDouble(Returns * Need + 1.e-9));
		for (const auto& V : Uses)
		{
			auto& Use = *V->AsObject();
			const int64 N = FMath::Min(Need,Int(Use,TEXT("count")));
			if (Int(Use,TEXT("line")) != I || N <= 0) continue;
			Use.SetNumberField(TEXT("count"),Int(Use,TEXT("count")) - N);
			Need -= N;
			const int64 Back = FMath::Min(Spared,N);
			Spared -= Back;
			if (N == Back) continue;
			const FString Stack = Str(Use,TEXT("stack"));
			if (!S.Stack(Stack)) return C.Fail(TEXT("missing"));
			// The job took its inputs when it started. A deadline that passed since then no longer matters.
			const FString Item = Str(*S.Stack(Stack),TEXT("item"));
			const auto Spent = S.Lift(Stack,N - Back,true,false);
			if (!Spent) return false;
			if (!Spent->HasField(TEXT("cost"))) bKnown = false;
			else { Cost += Int(*Spent,TEXT("cost")); Parts.FindOrAdd(Item) += Int(*Spent,TEXT("cost")); }
		}
		if (Need) return C.Fail(TEXT("missing"));
	}
	Uses.RemoveAll([](const auto& V) { return Int(*V->AsObject(),TEXT("count")) <= 0; });
	Job->SetArrayField(TEXT("uses"),Uses);
	FList Tools;
	for (const auto& V : Arr(*Job,TEXT("tools")))
	{
		const auto& Tool = *V->AsObject();
		const FString Stack = Str(Tool,TEXT("stack"));
		const auto* Wear = Obj(Tool,TEXT("wear"));
		if (!S.Stack(Stack)) return C.Fail(TEXT("missing"));
		if (Wear)
		{
			auto Change = MakeShared<FJsonObject>();
			bool bSpent = false;
			for (const auto& Pair : Wear->Values)
			{
				const auto* F = WornField(S.DefinitionOf(*S.Stack(Stack)),FString(*Pair.Key));
				if (!F) continue;
				Ensure(*Change,TEXT("add")).SetNumberField(Pair.Key,-Pair.Value->AsNumber());
				bSpent |= FieldValue(*S.Stack(Stack),F,FString(*Pair.Key)) - Pair.Value->AsNumber() <= Num(*F,TEXT("min"),0.) + 1.e-9;
			}
			FNote Ignored;
			if (!Patch(S,Stack,*Change,Ignored,true)) return false;
			Touch(S.Edit(Stack));
			if (bSpent && Bool(Tool,TEXT("breaks"))) { S.Remove(Stack); continue; }
		}
		Tools.Add(V);
	}
	Job->SetArrayField(TEXT("tools"),Tools);
	const auto* Upgrade = Obj(*Job,TEXT("upgrade"));
	FList Claims = Arr(*Job,TEXT("claims")), Products;
	if (bFailed)
	{
		for (const auto& V : Arr(*Failure,TEXT("gives")))
		{
			auto Row = Scaled(*V->AsObject(),Batch);
			if (Obj(*Job,TEXT("output"))) Row->SetStringField(TEXT("to"),Str(*Obj(*Job,TEXT("output")),TEXT("to")));
			Products.Add(Value(Row));
		}
	}
	else if (Upgrade)
	{
		const FString Target = Str(*Upgrade,TEXT("stack"));
		if (!S.Stack(Target)) return C.Fail(TEXT("missing"));
		FNote Ignored;
		// A release may have changed the bounds since the job began. Paid work ends at the nearest value.
		if (!Patch(S,Target,*Upgrade,Ignored,true)) return false;
		Touch(S.Edit(Target));
	}
	else
	{
		auto Main = Clone(*Obj(*Job,TEXT("output")));
		const FString Costs = Str(*Job,TEXT("costs"),TEXT("authored"));
		if (Costs != TEXT("authored"))
		{
			// The product costs exactly what went into it. An unknown input makes it unknown, never free.
			Main->RemoveField(TEXT("cost"));
			if (Costs == TEXT("inputs_and_fee") && Int(*Job,TEXT("fee"))) Parts.FindOrAdd(TEXT("fee")) += Share(Int(*Job,TEXT("fee")),Done,Units) - Share(Int(*Job,TEXT("fee")),Done - 1,Units);
			if (Parts.Num() > MostParts)
			{
				// Seventy kinds of trinkets in one ingot. The dearest keep their names, the others are one sum.
				Parts.ValueSort([](int64 L, int64 R) { return L > R; });
				TMap<FString,int64> Dearest;
				for (const auto& Part : Parts) (Dearest.Num() < MostParts - 1 ? Dearest.Add(Part.Key) : Dearest.FindOrAdd(TEXT("other"))) += Part.Value;
				Parts = MoveTemp(Dearest);
			}
			if (bKnown) for (const auto& Part : Parts) Ensure(*Main,TEXT("cost_parts")).SetNumberField(Part.Key,Part.Value);
		}
		Products.Add(Value(Main));
		for (const auto& V : Arr(*Job,TEXT("byproducts"))) Products.Add(Value(Clone(*V->AsObject())));
	}
	// Equal products of several units wait as one line, so a long job stays a small record. The line knows its units.
	const int64 Number = bFailed ? Int(*Job,TEXT("failed")) : Done - 1 - Int(*Job,TEXT("failed"));
	for (const auto& V : Products)
	{
		auto& New = *V->AsObject();
		New.SetNumberField(TEXT("unit"),Number);
		New.SetNumberField(TEXT("units"),1);
		if (bFailed) New.SetBoolField(TEXT("spoiled"),true);
		bool bJoined = false;
		for (const auto& Old : Claims)
		{
			auto& Row = *Old->AsObject();
			// The next unit, or another product of the same one.
			const FUnits U(Row);
			if (Number != U.First + U.Count && Number != U.First + U.Count - 1) continue;
			auto L = Clone(Row), Q = Clone(New);
			for (const auto& Side : {L,Q}) for (const auto* K : {TEXT("count"),TEXT("cost"),TEXT("cost_parts"),TEXT("unit"),TEXT("units")}) Side->RemoveField(K);
			if (!Same(FJsonValueObject(L),FJsonValueObject(Q)) || Row.HasField(TEXT("cost")) != New.HasField(TEXT("cost")) || Row.HasField(TEXT("cost_parts")) != New.HasField(TEXT("cost_parts")) ||
				Row.HasField(TEXT("stack")) || Row.HasField(TEXT("slot")) || Row.HasField(TEXT("slot_name")) || Int(Row,TEXT("count"),1) + Int(New,TEXT("count"),1) > MaxUnits) continue;
			Row.SetNumberField(TEXT("count"),Int(Row,TEXT("count"),1) + Int(New,TEXT("count"),1));
			Row.SetNumberField(TEXT("unit"),U.First);
			Row.SetNumberField(TEXT("units"),Number + 1 - U.First);
			if (New.HasField(TEXT("cost"))) Row.SetNumberField(TEXT("cost"),Int(Row,TEXT("cost")) + Int(New,TEXT("cost")));
			if (const auto* More = Obj(New,TEXT("cost_parts"))) for (const auto& Part : More->Values) { auto& Sum = Ensure(Row,TEXT("cost_parts")); Sum.SetNumberField(FString(*Part.Key),Int(Sum,FString(*Part.Key)) + Int(*More,FString(*Part.Key))); }
			bJoined = true;
			break;
		}
		if (!bJoined) Claims.Add(V);
	}
	Job->SetArrayField(TEXT("claims"),Claims);
	Job->SetNumberField(TEXT("done"),Done);
	if (bFailed) Job->SetNumberField(TEXT("failed"),Int(*Job,TEXT("failed")) + 1);
	const bool bLast = Done >= Units;
	if (bLast)
	{
		if (!ReleaseInputs(S,Key,*Job)) return false;
		Job->SetStringField(TEXT("status"),Claims.Num() ? TEXT("claim") : bFailed ? TEXT("failed") : TEXT("upgraded"));
	}
	else
	{
		// The reservation names only what is still there.
		FList Left;
		for (const auto& V : Arr(*Job,TEXT("stacks"))) if (S.Stack(V->AsString())) Left.Add(V);
		Job->SetArrayField(TEXT("stacks"),Left);
		if (Left.Num()) Ensure(S.Family(TEXT("holds")),Key).SetArrayField(TEXT("stacks"),Left);
		else if (Obj(S.Rows(TEXT("holds")),Key))
		{
			S.Family(TEXT("holds")).RemoveField(Key);
			EndGeneration(S,Key);
		}
		if (!Job->HasField(TEXT("schedule"))) Job->SetNumberField(TEXT("due"),Int(*Job,TEXT("due")) + Int(*Job,TEXT("duration")));
	}
	for (const auto* K : {TEXT("reason"),TEXT("tries"),TEXT("retry_at")}) Job->RemoveField(K);
	if (bLast && Claims.IsEmpty()) CloseJob(S,Key,*Job);
	else S.Family(TEXT("jobs")).SetObjectField(Key,Job);
	return S.Finish(bFailed ? TEXT("item_job_failed") : Upgrade ? TEXT("item_job_upgraded") : TEXT("item_job_claim"),JobNote(Key,*Job).Number(TEXT("unit"),Done).Row,TEXT("craft"));
}

bool AdvanceJob(FESGContext& C, const FJsonObject& A, const FString& Action)
{
	const bool bFresh = C.IsFresh();
	const auto Key = Str(A,TEXT("job"));
	FRow Job = MakeShared<FJsonObject>();
	{
		FStore S(C);
		const auto* Stored = Obj(S.Rows(TEXT("jobs")),Key);
		if (!Stored) return C.Fail(TEXT("unknown_job"));
		if (Str(*Stored,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("not_yours"));
		Job = CurrentJob(S,*Stored);
	}
	const FString Status = Str(*Job,TEXT("status"));
	auto Show = [&]
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("value"),Str(*Job,TEXT("status")));
	};
	if (Action == TEXT("collected"))
	{
		return Arr(*Job,TEXT("claims")).IsEmpty() ? C.Fail(TEXT("not_ready")) : Deliver(C,Key,A);
	}
	if (Action == TEXT("claim"))
	{
		// Somebody else already finished it, for example the alarm. That is what the caller wanted.
		if (Status == TEXT("claim") || Status == TEXT("upgraded")) { Show(); return true; }
		const bool bOwn = !Job->HasField(TEXT("schedule"));
		if (Status == TEXT("cancelled") && !bOwn) { Show(); return true; }
		if (Status != TEXT("active") || (bOwn ? C.Now < Int(*Job,TEXT("due")) : !C.Request.StartsWith(TEXT("job|") + Key + TEXT("|")))) return C.Fail(TEXT("not_ready"));
		if (!FinishUnit(C,Key,Job)) return false;
		if (Bool(*Job,TEXT("auto")) && Arr(*Job,TEXT("claims")).Num())
		{
			FString Refusal;
			FJsonObject Automatic;
			// A full bag makes it a claim. If only the plan is full, or effects come first, the whole unit comes again.
			if (!C.Attempt([&] { return Deliver(C,Key,Automatic); },Refusal) && ESG::IsNotNow(Refusal,bFresh)) return C.Fail(Refusal);
		}
		FStore After(C);
		if (const auto* Row = Obj(After.Rows(TEXT("jobs")),Key)) Job->SetStringField(TEXT("status"),Str(*Row,TEXT("status")));
		Show();
		return true;
	}
	if (!Works(*Job)) return C.Fail(TEXT("not_ready"));
	if (Job->HasField(TEXT("schedule")) && !Scheduling(C))
	{
		// The line gives its lane free and calls this operation again from inside.
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Planned = Rules ? Obj(*Rules,TEXT("jobs")) : nullptr;
		if (const auto* Row = Planned ? Obj(*Planned,Key) : nullptr)
		{
			const FString State = Str(*Row,TEXT("status"));
			TGuardValue<bool> Inside(C.bResolvedIntent,false);
			FJsonObject Undo;
			Undo.SetStringField(TEXT("job"),Key);
			Undo.SetNumberField(TEXT("generation"),Int(*Job,TEXT("schedule")));
			const bool bHeld = State == TEXT("ready") || State == TEXT("claim");
			if (bHeld) Undo.SetBoolField(TEXT("forfeit"),true);
			if (!C.Run(TEXT("rule_cancel"),Undo)) return false;
			if (!bHeld)
			{
				FStore After(C);
				if (const auto* Mine = Obj(After.Rows(TEXT("jobs")),Key)) Job->SetStringField(TEXT("status"),Str(*Mine,TEXT("status")));
				Show();
				return true;
			}
		}
	}
	FStore S(C);
	const int64 Units = Int(*Job,TEXT("units"),1), Done = Int(*Job,TEXT("done")), Fee = Int(*Job,TEXT("fee"));
	if (!ReleaseInputs(S,Key,*Job)) return false;
	// Finished units stay earned. The fee of the others comes back once.
	Job->SetArrayField(TEXT("uses"),FList());
	const int64 Back = Fee - Share(Fee,Done,Units);
	Job->SetStringField(TEXT("status"),Arr(*Job,TEXT("claims")).Num() ? TEXT("claim") : TEXT("cancelled"));
	if (Arr(*Job,TEXT("claims")).Num()) S.Family(TEXT("jobs")).SetObjectField(Key,Job);
	else CloseJob(S,Key,*Job);
	if (Back)
	{
		FJsonObject Refund;
		Refund.SetStringField(TEXT("key"),Str(*Job,TEXT("currency")));
		Refund.SetNumberField(TEXT("amount"),Back);
		FAuthorRights Author(C);
		if (!C.Run(TEXT("rule_change"),Refund)) return false;
	}
	Show();
	C.Output->SetNumberField(TEXT("refund"),Back);
	return S.Finish(TEXT("item_job_cancelled"),JobNote(Key,*Job).Number(TEXT("refund"),Back).Row,TEXT("release"));
}
bool CompleteJob(FESGContext& C, const FJsonObject& A) { return AdvanceJob(C,A,TEXT("claim")); }
bool CollectJob(FESGContext& C, const FJsonObject& A) { return AdvanceJob(C,A,TEXT("collected")); }
bool CancelJob(FESGContext& C, const FJsonObject& A) { return AdvanceJob(C,A,TEXT("cancelled")); }

/** The own row of a running job, for a change of its time. */
static FJsonObject* RunningJob(FStore& S, const FString& Key)
{
	auto& C = S.C;
	const auto* Row = Obj(S.Rows(TEXT("jobs")),Key);
	if (!Row) { C.Fail(TEXT("unknown_job")); return nullptr; }
	if (Str(*Row,TEXT("issuer")) != C.Issuer) { C.Fail(TEXT("not_yours")); return nullptr; }
	if (!Works(*Row)) { C.Fail(TEXT("not_ready")); return nullptr; }
	return &Ensure(S.Family(TEXT("jobs")),Key);
}

bool HurryJob(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A,TEXT("job"));
	auto* Job = RunningJob(S,Key);
	if (!Job) return false;
	if (Job->HasField(TEXT("schedule"))) return C.Fail(TEXT("scheduled_job")); // rule_hurry also pays and frees the lane.
	if (Str(*Job,TEXT("status")) != TEXT("active")) return C.Fail(TEXT("not_ready"));
	const int64 Left = FMath::Max<int64>(0,Int(*Job,TEXT("due")) - C.Now), Amount = Int(A,TEXT("amount"),Left);
	if (Amount < 0 || Amount > Left) return C.Fail(TEXT("invalid_hurry"));
	Job->SetNumberField(TEXT("due"),Int(*Job,TEXT("due")) - Amount);
	C.Output->SetNumberField(TEXT("due"),Int(*Job,TEXT("due")));
	C.EmitOwned(TEXT("item_job_hurried"),JobNote(Key,*Job).Number(TEXT("amount"),Amount).Row);
	return C.Error.IsEmpty();
}

bool PauseJob(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A,TEXT("job"));
	const bool bPause = Bool(A,TEXT("paused"),true);
	auto* Job = RunningJob(S,Key);
	if (!Job) return false;
	if (Job->HasField(TEXT("schedule"))) return C.Fail(TEXT("scheduled_job")); // rule_pause stops the whole line.
	if ((Str(*Job,TEXT("status")) == TEXT("paused")) == bPause) return C.Fail(TEXT("not_ready"));
	if (bPause)
	{
		Job->SetNumberField(TEXT("remaining"),FMath::Max<int64>(0,Int(*Job,TEXT("due")) - C.Now));
		Job->SetStringField(TEXT("status"),TEXT("paused"));
	}
	else
	{
		Job->SetNumberField(TEXT("due"),C.Now + Int(*Job,TEXT("remaining")));
		Job->RemoveField(TEXT("remaining"));
		Job->SetStringField(TEXT("status"),TEXT("active"));
	}
	C.Output->SetStringField(TEXT("value"),Str(*Job,TEXT("status")));
	C.EmitOwned(bPause ? TEXT("item_job_paused") : TEXT("item_job_resumed"),JobNote(Key,*Job).Row);
	return C.Error.IsEmpty();
}

bool JobStatus(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A,TEXT("job"));
	const auto* Job = Obj(S.Rows(TEXT("jobs")),Key);
	if (!Job || Str(*Job,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("unknown_job"));
	const auto Current = CurrentJob(S,*Job);
	C.Output->SetStringField(TEXT("job"),Key);
	for (const auto* Field : {TEXT("lane"),TEXT("line"),TEXT("recipe"),TEXT("revision"),TEXT("route"),TEXT("variant"),TEXT("batch"),TEXT("units"),TEXT("done"),TEXT("fee"),TEXT("level"),TEXT("duration"),TEXT("due"),TEXT("status"),TEXT("quote"),TEXT("remaining"),TEXT("reason")})
		if (Current->HasField(Field)) C.Output->SetField(Field,Current->TryGetField(Field));
	if (Current->HasField(TEXT("level")) && !MaySeeLevel(C,Str(*Current,TEXT("recipe")))) C.Output->RemoveField(TEXT("level"));
	C.Output->SetNumberField(TEXT("ready"),Arr(*Current,TEXT("claims")).Num());
	C.Output->SetStringField(TEXT("value"),Str(*Job,TEXT("status")));
	return true;
}

// ---- Paid attempts

static void ShowAttempt(FESGContext& C, const FString& Key, const FJsonObject& Record)
{
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("attempt"),Key);
	for (const auto* Name : {TEXT("stack"),TEXT("status"),TEXT("deadline"),TEXT("reason"),TEXT("draw"),TEXT("score"),TEXT("owed")})
		if (Record.HasField(Name)) C.Output->SetField(Name,Record.TryGetField(Name));
	C.Output->SetStringField(TEXT("value"),Str(Record,TEXT("status")));
	C.Output->SetBoolField(TEXT("protected"),Record.HasField(TEXT("protection")));
}
static FNote AttemptNote(FStore& S, const FString& Key, const FJsonObject& Record)
{
	auto Note = FNote().Id(TEXT("attempt"),Key).Id(TEXT("player"),Str(Record,TEXT("issuer"))).From(Record,{TEXT("stack"),TEXT("item"),TEXT("status"),TEXT("deadline"),TEXT("reason"),TEXT("draw"),TEXT("score")});
	return Note.Flag(TEXT("protected"),Record.HasField(TEXT("protection")));
}

bool AttemptStatus(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* Record = Obj(S.Rows(TEXT("attempts")),Str(A,TEXT("attempt")));
	if (!Record || Str(*Record,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("invalid_attempt"));
	ShowAttempt(C,Str(A,TEXT("attempt")),*Record);
	return true;
}

/** The change of the target on success or on damage. Without an authored one the quality moves by one. */
static FRow Outcome(const FJsonObject& Record, const FJsonObject& Item, bool bSuccess)
{
	if (const auto* Own = Obj(Record,bSuccess ? TEXT("on_success") : TEXT("on_damage"))) return Clone(*Own);
	auto Change = MakeShared<FJsonObject>();
	const double Quality = Num(Item,TEXT("quality"));
	Change->SetNumberField(TEXT("quality"),bSuccess ? Quality + 1 : FMath::Max(0.,Quality - 1.));
	return Change;
}

bool StartAttempt(FESGContext& C, const FJsonObject& A)
{
	static const TSet<FString> Outcomes = Words(TEXT("success failed protected damaged destroyed forfeited timeout target_changed"));
	static const TSet<FString> Changes = Words(TEXT("quality set add clear"));
	FStore S(C);
	const auto Key = Str(A,TEXT("attempt")), Target = Str(A,TEXT("stack"));
	const auto* Item = S.Stack(Target);
	const auto Failure = Str(A,TEXT("failure"),TEXT("none"));
	if (!OptionalFields(A,EJson::Number,{TEXT("chance"),TEXT("requires")}) || Num(A,TEXT("chance")) < 0 || Num(A,TEXT("chance")) > 1 ||
		!OptionalIds(A,{TEXT("failure"),TEXT("container")}) || (Failure != TEXT("none") && Failure != TEXT("damage") && Failure != TEXT("destroy")) ||
		!OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32) || !OptionalFields(A,EJson::Object,{TEXT("fee"),TEXT("protection"),TEXT("returns"),TEXT("on_success"),TEXT("on_damage")}) ||
		!Id(Key) || Obj(S.Rows(TEXT("attempts")),Key) || !A.HasField(TEXT("fee")) || !Item || !S.Free(*Item) || Int(*Item,TEXT("count")) != 1 ||
		Item->HasField(TEXT("inner")) || Item->HasField(TEXT("spawn")) || Int(A,TEXT("deadline")) <= C.Now) return C.Fail(TEXT("invalid_attempt"));
	if (const auto* Returns = Obj(A,TEXT("returns")))
		for (const auto& Pair : Returns->Values)
			if (!Outcomes.Contains(FString(*Pair.Key)) || !IdList(*Returns,FString(*Pair.Key)) || Arr(*Returns,FString(*Pair.Key)).ContainsByPredicate([](const auto& V) { return V->AsString() != TEXT("fee") && V->AsString() != TEXT("protection"); }))
				return C.Fail(TEXT("invalid_attempt"));
	const FString Container = Str(*Item,TEXT("container"));
	if (!S.Access(Container,A)) return false;
	if (Bool(*Item,TEXT("locked"))) return C.Fail(TEXT("not_free"));
	if (S.Owner(Container) != C.Issuer) return C.Fail(TEXT("not_yours"));
	if (!S.Allows(*Item,TEXT("upgrade"))) return C.Fail(TEXT("not_allowed"));
	if (!Selector(C,A,true,false) || !S.Matches(A,Target,*Item)) return C.Fail(TEXT("moved_on"));
	for (const bool bSuccess : {true,false})
	{
		// An outcome that could never be written would leave the attempt open after the fee is paid.
		if (!bSuccess && Failure != TEXT("damage")) continue;
		const auto Change = Outcome(A,*Item,bSuccess);
		if (!Known(C,*Change,Changes)) return false;
		FString Refusal;
		// Damage ends at the lowest value. A success beyond the highest one is not for sale.
		C.Attempt([&] { FStore Trial(C); FNote Ignored; return Patch(Trial,Target,*Change,Ignored,!bSuccess) && C.Fail(TEXT("possible")); },Refusal);
		if (Refusal != TEXT("possible")) return C.Fail(Refusal);
	}
	auto Record = MakeShared<FJsonObject>();
	for (const auto* K : {TEXT("stack"),TEXT("deadline"),TEXT("chance"),TEXT("requires"),TEXT("failure"),TEXT("seed"),TEXT("returns"),TEXT("on_success"),TEXT("on_damage"),TEXT("show_chance")})
		if (A.HasField(K)) Record->SetField(K,A.TryGetField(K));
	if (A.HasField(TEXT("protection"))) Record->SetBoolField(TEXT("protection"),true);
	Record->SetStringField(TEXT("issuer"),C.Issuer);
	Record->SetStringField(TEXT("item"),Str(*Item,TEXT("item")));
	for (const auto* K : {TEXT("custody"),TEXT("birth"),TEXT("content_revision")}) Record->SetNumberField(K,Int(*Item,K));
	Record->SetStringField(TEXT("container"),Container);
	Record->SetStringField(TEXT("status"),TEXT("pending"));
	// Escrow the actual lot slices. A later refund cannot fabricate a generic replacement or silently change
	// the fee's quality, provenance or cost.
	FList Escrow;
	S.Spared.Add(Target);
	for (const auto* Name : {TEXT("fee"),TEXT("protection")})
	{
		const auto* Charge = Obj(A,Name);
		if (!Charge) continue;
		const int32 First = Escrow.Num();
		if (!Known(C,*Charge,ChargeFields())) return false;
		if (!S.Take(*Charge,&Escrow)) return false;
		if (Escrow.Num() > 128 || !S.Stack(Target)) return C.Fail(TEXT("invalid_fee"));
		int64 Units = 0;
		FString Paid;
		for (int32 I=First; I<Escrow.Num(); ++I)
		{
			auto& Row = *Escrow[I]->AsObject();
			Row.SetStringField(TEXT("charge"),Name);
			Units += Int(*Obj(Row,TEXT("piece")),TEXT("count"));
			Paid = Str(*Obj(Row,TEXT("piece")),TEXT("item"));
		}
		C.EmitOwned(TEXT("item_taken"),FNote().Id(TEXT("item"),Paid).Number(TEXT("count"),Units).Id(TEXT("owner"),C.Issuer).Id(TEXT("from"),Str(*Charge,TEXT("from"))).Id(TEXT("cause"),Name).Id(TEXT("attempt"),Key).Row);
	}
	Record->SetArrayField(TEXT("escrow"),Escrow);
	S.Family(TEXT("attempts")).SetObjectField(Key,Record);
	ShowAttempt(C,Key,*Record);
	return S.Finish(TEXT("item_attempt_started"),AttemptNote(S,Key,*Record).Row,TEXT("fee"));
}

/** Put paid pieces back, each where it came from or into one container that the player names. */
static bool Restore(FESGContext& C, const FString& Key, const FJsonObject& A, const FList& Pieces, FRow Record)
{
	FStore S(C);
	// What was paid never stopped counting for its owner.
	S.bUnlimited = true;
	if (!OptionalIds(A,{TEXT("to")})) return C.Fail(TEXT("invalid_container"));
	for (const auto& V : Pieces)
	{
		const auto& Row = *V->AsObject();
		const auto* Copy = Obj(Row,TEXT("piece"));
		if (!Copy) return C.Fail(TEXT("invalid_fee"));
		const auto Destination = Str(A,TEXT("to"),Str(*Copy,TEXT("container")));
		if (!S.Access(Destination,A)) return false;
		if (S.Owner(Destination) != C.Issuer || Bool(*S.Bag(Destination),TEXT("world"))) return C.Fail(TEXT("not_yours"));
		auto Piece = Clone(*Copy);
		Piece->SetNumberField(TEXT("custody"),Int(*Piece,TEXT("custody")) + 1);
		FPiece P(Piece);
		P.Key = Str(Row,TEXT("stack"));
		if (S.Stack(P.Key)) P.Key.Reset();
		if (!S.Place(P,Destination)) return false;
	}
	ShowAttempt(C,Key,*Record);
	const auto Shown = C.Output;
	if (!S.Finish(TEXT("item_attempt_refunded"),AttemptNote(S,Key,*Record).Row,TEXT("refund"))) return false;
	C.Output = Shown;
	return true;
}

static void StoreAttempt(FStore& S, const FString& Key, const FJsonObject& Record)
{
	S.Family(TEXT("attempts")).SetObjectField(Key,Clone(Record));
	if (Str(Record,TEXT("status")) != TEXT("pending") && Arr(Record,TEXT("escrow")).IsEmpty() && Str(Record,TEXT("status")) != TEXT("refund_due"))
		Close(S,TEXT("attempts"),Key,{TEXT("issuer"),TEXT("stack"),TEXT("item"),TEXT("status"),TEXT("deadline"),TEXT("reason"),TEXT("draw"),TEXT("score"),TEXT("protection")});
}

bool SettleAttempt(FESGContext& C, const FJsonObject& A)
{
	const bool bFresh = C.IsFresh();
	FStore S(C);
	const auto Key = Str(A,TEXT("attempt"));
	const auto* Stored = Obj(S.Rows(TEXT("attempts")),Key);
	if (!Stored) return C.Fail(TEXT("invalid_attempt"));
	if (Str(*Stored,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("not_yours"));
	if (!OptionalFields(A,EJson::Boolean,{TEXT("disconnect"),TEXT("refund")})) return C.Fail(TEXT("invalid_attempt"));
	auto Record = Clone(*Stored);
	if (Record->HasField(TEXT("protection"))) Record->SetBoolField(TEXT("protection"),true);
	const bool bClaims = A.HasField(TEXT("to")) || Bool(A,TEXT("refund"));
	if (Str(*Record,TEXT("status")) == TEXT("refund_due") || Bool(*Record,TEXT("owed")))
	{
		// A losing settlement request must never double as a refund claim.
		if (A.HasField(TEXT("draw")) || A.HasField(TEXT("score")) || A.HasField(TEXT("disconnect")) || !bClaims) return C.Fail(TEXT("settled"));
		FList Pieces = Arr(*Record,TEXT("escrow"));
		if (!Record->HasField(TEXT("escrow")))
		{
			// Legacy pending rows stored only a fungible fee.
			const auto* Fee = Obj(*Stored,TEXT("fee"));
			if (!Fee || !Id(Str(*Fee,TEXT("item")))) return C.Fail(TEXT("invalid_fee"));
			FJsonObject Grant;
			Grant.SetStringField(TEXT("to"),Str(A,TEXT("to"),Str(*Fee,TEXT("from"))));
			if (S.Owner(Str(Grant,TEXT("to"))) != C.Issuer) return C.Fail(TEXT("not_yours"));
			Grant.SetStringField(TEXT("item"),Str(*Fee,TEXT("item")));
			Grant.SetNumberField(TEXT("count"),Int(*Fee,TEXT("count"),1));
			if (const auto* Access = Obj(A,TEXT("access"))) Grant.SetObjectField(TEXT("access"),Clone(*Access));
			Grant.SetBoolField(TEXT("verified"),Bool(A,TEXT("verified")));
			if (!S.Give(Grant,C.Now,false,true) || !S.Finish(nullptr,MakeShared<FJsonObject>(),TEXT("refund"))) return false;
			Pieces.Reset();
		}
		if (Bool(*Record,TEXT("owed"))) Record->RemoveField(TEXT("owed"));
		else Record->SetStringField(TEXT("status"),TEXT("refunded"));
		Record->RemoveField(TEXT("escrow"));
		if (!Restore(C,Key,A,Pieces,Record)) return false;
		FStore After(C);
		StoreAttempt(After,Key,*Record);
		return true;
	}
	if (Str(*Record,TEXT("status")) != TEXT("pending")) return C.Fail(TEXT("settled"));
	if (bClaims || A.HasField(TEXT("refund"))) return C.Fail(TEXT("not_ready"));
	const auto Target = Str(*Record,TEXT("stack"));
	const auto* Item = S.Stack(Target);
	FString Status, Reason;
	if (C.Now >= Int(*Record,TEXT("deadline"))) { Status = TEXT("forfeited"); Reason = TEXT("timeout"); }
	// Moving inside the bag and a lock change nothing about the target. Leaving the bag does, also for a moment.
	else if (!Item || Int(*Item,TEXT("birth")) != Int(*Record,TEXT("birth")) || Int(*Item,TEXT("custody")) != Int(*Record,TEXT("custody")) ||
		Int(*Item,TEXT("content_revision")) != Int(*Record,TEXT("content_revision")) || !S.Free(*Item) || Int(*Item,TEXT("count")) != 1 ||
		Item->HasField(TEXT("inner")) || Str(*Item,TEXT("container")) != Str(*Record,TEXT("container")) || S.Owner(Str(*Item,TEXT("container"))) != C.Issuer)
	{
		Status = TEXT("forfeited");
		Reason = TEXT("target_changed");
	}
	else if (Bool(A,TEXT("disconnect")))
	{
		if (A.HasField(TEXT("draw")) || A.HasField(TEXT("score"))) return C.Fail(TEXT("invalid_attempt"));
		Status = TEXT("refund_due");
		Reason = TEXT("disconnect");
	}
	else
	{
		if (!S.Access(Str(*Item,TEXT("container")),A)) return false;
		if (!OptionalFields(A,EJson::Number,{TEXT("score")}) || (Record->HasField(TEXT("requires")) && !A.HasField(TEXT("score")))) return C.Fail(TEXT("invalid_score"));
		Record->SetNumberField(TEXT("score"),Num(A,TEXT("score")));
		const bool Qualified = Num(A,TEXT("score")) >= Num(*Record,TEXT("requires"));
		bool Success = false;
		if (Qualified)
		{
			double Draw = -1.;
			if (Record->HasField(TEXT("seed")))
			{
				if (A.HasField(TEXT("draw"))) return C.Fail(TEXT("invalid_attempt"));
				const auto Stream = TEXT("item_attempt_v1|") + C.Issuer + TEXT("|") + Key + TEXT("|") + LexToString(Int(*Record,TEXT("seed")));
				Draw = double(ESG::World::Draw(Stream,MAX_uint32)) / double(MAX_uint32);
			}
			else Draw = A.HasField(TEXT("draw")) ? Num(A,TEXT("draw"),-1) : C.RandomOf(FString::Printf(TEXT("item_attempt|%s|%lld"),*Key,Int(*Record,TEXT("deadline"))));
			if (Draw < 0 || Draw >= 1) return C.Fail(TEXT("missing_draw"));
			Record->SetNumberField(TEXT("draw"),Draw);
			Success = Draw < Num(*Record,TEXT("chance"),1);
		}
		FNote Ignored;
		if (Success)
		{
			if (!Patch(S,Target,*Outcome(*Record,*Item,true),Ignored,true)) return false;
			Touch(S.Edit(Target));
			Status = TEXT("success");
		}
		else
		{
			Reason = Qualified ? TEXT("roll") : TEXT("score");
			if (Record->HasField(TEXT("protection"))) Status = TEXT("protected");
			else if (Str(*Record,TEXT("failure")) == TEXT("destroy"))
			{
				S.Remove(Target);
				Status = TEXT("destroyed");
			}
			else if (Str(*Record,TEXT("failure")) == TEXT("damage"))
			{
				if (!Patch(S,Target,*Outcome(*Record,*Item,false),Ignored,true)) return false;
				Touch(S.Edit(Target));
				Status = TEXT("damaged");
			}
			else Status = TEXT("failed");
		}
	}
	Record->SetStringField(TEXT("status"),Status);
	if (!Reason.IsEmpty()) Record->SetStringField(TEXT("reason"),Reason);
	// Every outcome can say which charges come back. A disconnect before the roll returns all of them on request.
	FList Back;
	if (Status != TEXT("refund_due"))
	{
		if (const auto* Returns = Obj(*Record,TEXT("returns")))
		{
			const auto& Names = Arr(*Returns,Returns->HasField(Reason) ? Reason : Status);
			for (const auto& V : Arr(*Record,TEXT("escrow"))) if (Includes(Names,Str(*V->AsObject(),TEXT("charge")))) Back.Add(V);
		}
		Record->RemoveField(TEXT("escrow"));
		if (Back.Num())
		{
			Record->SetArrayField(TEXT("escrow"),Back);
			Record->SetBoolField(TEXT("owed"),true);
		}
	}
	StoreAttempt(S,Key,*Record);
	ShowAttempt(C,Key,*Record);
	if (!S.Finish(*(TEXT("item_attempt_") + Status),AttemptNote(S,Key,*Record).Row,Status == TEXT("destroyed") ? TEXT("destroyed") : TEXT("attempt"))) return false;
	if (Back.IsEmpty()) return true;
	// Return it at once. If the bag is full it stays owed until the player collects it.
	const auto Shown = C.Output;
	FString Refusal;
	FJsonObject Automatic;
	Record->RemoveField(TEXT("owed"));
	Record->RemoveField(TEXT("escrow"));
	if (C.Attempt([&] { return Restore(C,Key,Automatic,Back,Record); },Refusal))
	{
		FStore After(C);
		StoreAttempt(After,Key,*Record);
		return true;
	}
	if (ESG::IsNotNow(Refusal,bFresh)) return C.Fail(Refusal);
	C.Output = Shown;
	return C.Error.IsEmpty();
}
bool EndAttempt(FESGContext& C, const FJsonObject& A) { return SettleAttempt(C,A); }
}
