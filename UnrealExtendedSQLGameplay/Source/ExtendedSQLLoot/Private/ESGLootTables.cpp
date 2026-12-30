// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"
#include "ESGPlan.h"

namespace ESGLoot
{
// Every name that a table or an entry may use. A publisher refuses all others, because a misspelled
// limit would otherwise give a unique reward to everybody. A name with an underline is a note.
static bool KnownField(const FString& Key, bool bEntry)
{
	static const TSet<FString> Entry = {TEXT("id"),TEXT("chance"),TEXT("weight"),TEXT("actions"),TEXT("table"),TEXT("count"),TEXT("min"),TEXT("max"),
		TEXT("count_rolls"),TEXT("value"),TEXT("quality"),TEXT("quality_min"),TEXT("quality_max"),TEXT("quality_values"),TEXT("affixes"),TEXT("sort"),
		TEXT("again"),TEXT("eligible"),TEXT("divisible"),TEXT("mandatory"),TEXT("only_when"),TEXT("by_level"),TEXT("help_step"),TEXT("help_after"),
		TEXT("party_step"),TEXT("most_times"),TEXT("limit_by"),TEXT("scope"),TEXT("pity_scope"),TEXT("group"),TEXT("visible"),TEXT("generation"),
		TEXT("pity_generation"),TEXT("expected_revision"),TEXT("pity_revision"),TEXT("title")};
	static const TSet<FString> Table = {TEXT("table"),TEXT("entries"),TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("most_value"),
		TEXT("quality_bias"),TEXT("qualities"),TEXT("by_level"),TEXT("fallback"),TEXT("exact_tier"),TEXT("title"),TEXT("choose"),TEXT("fortune_by"),TEXT("party_by")};
	return Key.StartsWith(TEXT("_")) || (bEntry ? Entry : Table).Contains(Key);
}

static bool LevelField(const FString& Key, bool bEntry, bool bChance)
{
	static const TSet<FString> Entry = {TEXT("count"),TEXT("min"),TEXT("max"),TEXT("count_rolls"),TEXT("value"),TEXT("quality"),TEXT("quality_min"),
		TEXT("quality_max"),TEXT("help_step"),TEXT("party_step")};
	static const TSet<FString> Table = {TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("most_value"),TEXT("quality_bias")};
	return bEntry ? Entry.Contains(Key) || Key == (bChance ? TEXT("chance") : TEXT("weight")) : Table.Contains(Key);
}

// Overrides are field-wise and never switch an independent roll into a pool entry.
static bool AtLevel(const FJsonObject& Row, bool bEntry, int32 Level, bool bExact, FJsonObject& Result)
{
	const auto* ByLevel = Obj(Row,TEXT("by_level"));
	if (!ByLevel) return !Row.HasField(TEXT("by_level"));
	if (ByLevel->Values.Num() > 128) return false;
	TMap<FString,int32> Best;
	for (const auto& Pair : ByLevel->Values)
	{
		int32 At = 0;
		if (!LexTryParseString(At,*Pair.Key) || At < 0 || LexToString(At) != FString(*Pair.Key) || Pair.Value->Type != EJson::Object) return false;
		for (const auto& Override : Pair.Value->AsObject()->Values)
		{
			if (!LevelField(FString(*Override.Key),bEntry,Row.HasField(TEXT("chance"))) || Override.Value->Type != EJson::Number ||
				!FMath::IsFinite(Override.Value->AsNumber()) || Override.Value->AsNumber() < 0) return false;
			if (At > Level || (bExact && Level != At) || (Best.Contains(FString(*Override.Key)) && Best[FString(*Override.Key)] > At)) continue;
			Result.SetField(Override.Key,Override.Value);
			Best.Add(FString(*Override.Key),At);
		}
	}
	return true;
}

bool TypedRange(const FJsonObject& Row, int32& Low, int32& High)
{
	const auto& Values = Arr(Row,TEXT("roll"));
	if (Values.Num() != 2 || Row.Values.Num() != 1) return false;
	for (const auto& V : Values)
		if (V->Type != EJson::Number || !FMath::IsFinite(V->AsNumber()) || FMath::Abs(V->AsNumber()) > 1000000 ||
			double(int32(V->AsNumber())) != V->AsNumber()) return false;
	Low = int32(Values[0]->AsNumber());
	High = int32(Values[1]->AsNumber());
	return Low <= High;
}
bool AffixSpec(const FJsonObject& D)
{
	return Id(Str(D,TEXT("table"))) && OptionalIntegers(D,{TEXT("count")},1,32) && D.Values.Num() == 1 + int32(D.HasField(TEXT("count")));
}

static void AffixDraws(const TSharedPtr<FJsonValue>& V, TArray<TPair<FString,int64>>& Out)
{
	if (!V) return;
	if (V->Type == EJson::Array) for (const auto& Child : V->AsArray()) AffixDraws(Child,Out);
	if (V->Type != EJson::Object) return;
	const auto& Node = *V->AsObject();
	if (Node.HasField(TEXT("ask"))) return;
	if (Node.HasField(TEXT("table")) && !Node.HasField(TEXT("do"))) { Out.Add({Str(Node,TEXT("table")),Int(Node,TEXT("count"),1)}); return; }
	for (const auto& Pair : Node.Values) if (Pair.Key != TEXT("when")) AffixDraws(Pair.Value,Out);
}
void AffixDraws(const FJsonObject& Entry, TArray<TPair<FString,int64>>& Out)
{
	AffixDraws(Entry.TryGetField(TEXT("affixes")),Out);
	AffixDraws(Entry.TryGetField(TEXT("actions")),Out);
}

int64 LeastSum(TArray<int64>& Values, int64 Count)
{
	Values.Sort();
	int64 Sum = 0;
	for (int32 I=0; I<Values.Num() && I<Count; ++I) Sum += Values[I];
	return Sum;
}

// Find the tables that values inside a reward draw from. A condition keeps its own arguments.
static bool Embedded(const TSharedPtr<FJsonValue>& V, TArray<FString>& Keys, int32 Depth = 0)
{
	if (!V || Depth > 12) return false;
	if (V->Type == EJson::Array)
	{
		for (const auto& Element : V->AsArray()) if (!Embedded(Element,Keys,Depth+1)) return false;
	}
	if (V->Type != EJson::Object) return true;
	const auto& Node = *V->AsObject();
	if (Node.HasField(TEXT("ask"))) return true;
	const bool bAction = Node.HasField(TEXT("do"));
	if (Node.HasField(TEXT("table")) && !bAction)
	{
		if (!AffixSpec(Node)) return false;
		Keys.AddUnique(Str(Node,TEXT("table")));
		return true;
	}
	if (Node.HasField(TEXT("roll")) && !bAction)
	{
		int32 Low, High;
		return TypedRange(Node,Low,High);
	}
	for (const auto& Field : Node.Values)
		if (Field.Key != TEXT("when") && !Embedded(Field.Value,Keys,Depth+1)) return false;
	return true;
}

bool References(const FJsonObject& Table, TArray<FString>& Keys)
{
	if (Table.HasField(TEXT("fallback"))) Keys.AddUnique(Str(Table,TEXT("fallback")));
	for (const auto& V : Arr(Table,TEXT("entries")))
	{
		const auto& E = *V->AsObject();
		if (E.HasField(TEXT("table"))) Keys.AddUnique(Str(E,TEXT("table")));
		if (E.HasField(TEXT("affixes")) && !Embedded(E.TryGetField(TEXT("affixes")),Keys)) return false;
		if (E.HasField(TEXT("actions")) && !Embedded(E.TryGetField(TEXT("actions")),Keys)) return false;
	}
	return true;
}

static bool GradeMap(const FJsonObject& D, const FString& Field, bool bPrice)
{
	if (!D.HasField(Field)) return true;
	const auto* Map = Obj(D,Field);
	if (!Map || Map->Values.Num() > 256) return false;
	for (const auto& Pair : Map->Values)
	{
		int32 Grade;
		if (!LexTryParseString(Grade,*Pair.Key) || Grade < 0 || Grade > 255 || LexToString(Grade) != FString(*Pair.Key) ||
			Num(*Map,FString(*Pair.Key),-1) < 0 || (bPrice && (Int(*Map,FString(*Pair.Key),-1) < 0 || Int(*Map,FString(*Pair.Key)) > 1000000000))) return false;
	}
	return true;
}

FString QuantityField(const FJsonObject& Action)
{
	const auto Named = Action.TryGetField(TEXT("use_count"));
	if (Named && Named->Type == EJson::String) return Named->AsString();
	if (Named && Named->Type == EJson::Boolean && !Named->AsBool()) return {};
	const FString Op = Str(Action,TEXT("do"));
	if (Op == TEXT("rule_change") || Op == TEXT("attribute_change")) return TEXT("amount");
	if (Op == TEXT("rule_fact") && Action.HasField(TEXT("add"))) return TEXT("add");
	return Named || Op == TEXT("item_give") ? TEXT("count") : TEXT("");
}

bool EachStep(const FJsonObject& Step, TFunctionRef<bool(FJsonObject&)> Visit, bool bMembers)
{
	auto All = [&](const TCHAR* Field)
	{
		for (const auto& Child : Arr(Step,Field)) if (Child->Type == EJson::Object && !EachStep(*Child->AsObject(),Visit,bMembers)) return false;
		return true;
	};
	if (Step.HasField(TEXT("when"))) return All(TEXT("then")) && All(TEXT("else"));
	if (Str(Step,TEXT("do")) == TEXT("rule_each")) return !bMembers || All(TEXT("steps"));
	return Visit(const_cast<FJsonObject&>(Step));
}

static bool IsRoll(const FString& Op) { return Op == TEXT("loot_roll") || Op == TEXT("loot_open"); }

static bool OpensRoll(const TSharedPtr<FJsonValue>& V, int32 Depth = 0)
{
	if (!V || Depth > 32) return false;
	if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([&](const auto& Child){ return OpensRoll(Child,Depth+1); });
	if (V->Type != EJson::Object) return false;
	if (IsRoll(Str(*V->AsObject(),TEXT("do")))) return true;
	for (const auto& Pair : V->AsObject()->Values) if (OpensRoll(Pair.Value,Depth+1)) return true;
	return false;
}

bool KnownAction(FESGContext& C, const FJsonObject& Step)
{
	const FString Op = Str(Step,TEXT("do"));
	if (!OwnerOf(Op).IsEmpty()) return true;
	if (!HasDefinedAction(C,Step)) return C.Fail(TEXT("missing_provider"));
	// The budget of a table sees its child tables. It cannot see a roll inside an action of the project.
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const auto* Names = Rules ? Obj(*Rules,TEXT("extensions")) : nullptr;
	const auto* Versions = Names ? Obj(*Names,Op) : nullptr;
	const auto* Body = Versions ? Obj(*Versions,LexToString(Int(Step,TEXT("version")))) : nullptr;
	return !Body || !OpensRoll(Body->TryGetField(TEXT("actions"))) || C.Fail(TEXT("nested_roll"));
}

// The odds of an entry are its own chance or weight. Luck inside the condition would have no draw of the roll.
static bool HasChance(const TSharedPtr<FJsonValue>& V)
{
	if (V && V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([](const auto& Part){ return HasChance(Part); });
	if (!V || V->Type != EJson::Object) return false;
	const auto& Row = *V->AsObject();
	if (Row.HasField(TEXT("chance"))) return true;
	for (const TCHAR* Part : {TEXT("all"),TEXT("any"),TEXT("not"),TEXT("each")}) if (HasChance(Row.TryGetField(Part))) return true;
	return false;
}

// A misspelled or forgotten argument would otherwise be noticed by the first player who wins the reward.
bool CheckRewards(FESGContext& C, const FJsonObject& Table, FString& Place)
{
	for (const auto& V : Arr(Table,TEXT("entries")))
	{
		const auto& E = *V->AsObject();
		const FString Path = TEXT("entries.") + Str(E,TEXT("id"));
		FList Steps;
		Place = Path;
		for (const auto& Row : Arr(E,TEXT("actions")))
		{
			// The roll fills in the quantity, and one where the author gives none. A grant for an outside service is only data.
			auto Step = Clone(*Row->AsObject());
			bool bLocal = true;
			if (!EachStep(*Step,[&](FJsonObject& Single)
			{
				if (const FString Field = QuantityField(Single); !Field.IsEmpty() && !Single.HasField(Field)) Single.SetNumberField(Field,1);
				Single.RemoveField(TEXT("use_count"));
				const FString Op = Str(Single,TEXT("do"));
				if (IsRoll(Op)) return C.Fail(TEXT("nested_roll"));
				if (Op != TEXT("loot_external")) return KnownAction(C,Single);
				bLocal = false;
				return true;
			})) return false;
			if (bLocal) Steps.Add(MakeShared<FJsonValueObject>(Step));
		}
		FString Reason = CheckSteps(C,Steps,Place,Path + TEXT(".actions"),true);
		if (Reason.IsEmpty() && HasChance(E.TryGetField(TEXT("only_when"))))
		{
			Place = Path + TEXT(".only_when");
			Reason = TEXT("chance_needs_roll");
		}
		if (Reason.IsEmpty() && E.HasField(TEXT("only_when"))) Reason = CheckCondition(C,E.TryGetField(TEXT("only_when")),Place,Path + TEXT(".only_when"),true);
		if (!Reason.IsEmpty()) return C.Fail(Reason);
	}
	return true;
}

// A reward step, a condition with the steps of both answers, or the steps for each member of a group. A reward never
// opens another roll by itself.
static bool LegalStep(const TSharedPtr<FJsonValue>& V, int32& Budget, int32 Depth = 0, bool bMember = false)
{
	if (!V || V->Type != EJson::Object || --Budget < 0 || Depth > 6) return false;
	const auto& Step = *V->AsObject();
	if (Step.HasField(TEXT("when")))
	{
		if (Step.HasField(TEXT("do")) || !Step.HasTypedField<EJson::Array>(TEXT("then")) ||
			(Step.HasField(TEXT("else")) && !Step.HasTypedField<EJson::Array>(TEXT("else")))) return false;
		for (const TCHAR* Arm : {TEXT("then"),TEXT("else")})
			for (const auto& Child : Arr(Step,Arm)) if (!LegalStep(Child,Budget,Depth+1,bMember)) return false;
		return true;
	}
	const FString Op = Str(Step,TEXT("do"));
	if (Op == TEXT("rule_each"))
	{
		for (const auto& Child : Arr(Step,TEXT("steps"))) if (!LegalStep(Child,Budget,Depth+1,true)) return false;
		return true;
	}
	// The check of the rewards names a roll for each member of a group.
	if (bMember && IsRoll(Op)) return true;
	if (!Id(Op) || (Op.StartsWith(TEXT("loot_")) && (Op != TEXT("loot_external") || Depth || !Id(Str(Step,TEXT("grant")))))) return false;
	const auto Named = Step.TryGetField(TEXT("use_count"));
	return !Named || Named->Type == EJson::Boolean || Id(Str(Step,TEXT("use_count")));
}

/** The quantity of an entry. An item that stands alone may carry it in its own count. If both say something, such a drop
 * is worth so many of the item. */
static bool QuantityOf(const FJsonObject& E, int64& Low, int64& High, bool& bItem)
{
	const auto& Steps = Arr(E,TEXT("actions"));
	const auto* Only = Steps.Num() == 1 && Steps[0]->Type == EJson::Object ? Steps[0]->AsObject().Get() : nullptr;
	bItem = Only && Str(*Only,TEXT("do")) == TEXT("item_give") && QuantityField(*Only) == TEXT("count");
	const bool bGiven = E.HasField(TEXT("min")) || E.HasField(TEXT("count"));
	if (bItem && bGiven && Only->HasTypedField<EJson::Number>(TEXT("count"))) bItem = false;
	int64 Own = 1, Most = 1;
	if (bItem && Only->HasField(TEXT("count")))
	{
		int32 From, To;
		if (const auto* Rolled = Obj(*Only,TEXT("count")))
		{
			if (!TypedRange(*Rolled,From,To) || From < 0 || To < 1) return false;
			Own = From;
			Most = To;
		}
		else if (Own = Most = Int(*Only,TEXT("count")); Own < 1) return false;
	}
	Low = Int(E,TEXT("min"),Int(E,TEXT("count"),Own));
	High = Int(E,TEXT("max"),bGiven ? Low : Most);
	return Low >= 0 && High >= Low && High > 0 && High <= 1000000;
}

static bool LegalEntry(const FJsonObject& E, bool bEffective)
{
	const FString Unit = Str(E,TEXT("limit_by")), Audience = Str(E,TEXT("visible"));
	if (!OptionalIds(E,{TEXT("scope"),TEXT("group"),TEXT("table"),TEXT("pity_scope"),TEXT("limit_by"),TEXT("visible")}) ||
		!OptionalIntegers(E,{TEXT("generation"),TEXT("pity_generation")},1) || !OptionalIntegers(E,{TEXT("expected_revision"),TEXT("pity_revision")},0) ||
		!OptionalIntegers(E,{TEXT("quality"),TEXT("quality_min"),TEXT("quality_max")},0,255) || !OptionalIntegers(E,{TEXT("sort")}) ||
		!OptionalIntegers(E,{TEXT("min"),TEXT("max"),TEXT("count"),TEXT("most_times"),TEXT("help_after")},1,1000000) ||
		!OptionalIntegers(E,{TEXT("count_rolls")},1,64) || !OptionalIntegers(E,{TEXT("value")},0,1000000000) ||
		!OptionalFields(E,EJson::Object,{TEXT("affixes"),TEXT("by_level"),TEXT("only_when")}) || !OptionalFields(E,EJson::String,{TEXT("title")}) ||
		!OptionalFields(E,EJson::Number,{TEXT("chance"),TEXT("weight"),TEXT("help_step"),TEXT("party_step")}) ||
		!OptionalFields(E,EJson::Boolean,{TEXT("mandatory"),TEXT("again"),TEXT("eligible"),TEXT("divisible")}) ||
		(!Unit.IsEmpty() && Unit != TEXT("units") && Unit != TEXT("awards")) ||
		(!Audience.IsEmpty() && Audience != TEXT("all") && Audience != TEXT("holder") && Audience != TEXT("host")) ||
		(E.HasField(TEXT("quality")) && (E.HasField(TEXT("quality_min")) || E.HasField(TEXT("quality_max")))) ||
		(E.HasField(TEXT("quality_max")) && (!E.HasField(TEXT("quality_min")) || Int(E,TEXT("quality_max")) < Int(E,TEXT("quality_min")))) ||
		(E.HasField(TEXT("affixes")) && !AffixSpec(*Obj(E,TEXT("affixes")))) || !GradeMap(E,TEXT("quality_values"),true)) return false;
	const bool bChance = E.HasField(TEXT("chance")), bTable = E.HasField(TEXT("table"));
	const double Odds = Num(E,bChance ? TEXT("chance") : TEXT("weight"));
	if (!Id(Str(E,TEXT("id"))) || bChance == E.HasField(TEXT("weight")) || (bEffective ? Odds < 0 : Odds <= 0) || (bChance && Odds > 1) ||
		Num(E,TEXT("help_step")) < 0 || Num(E,TEXT("party_step")) < 0 || bTable == E.HasTypedField<EJson::Array>(TEXT("actions")) ||
		(bTable && E.HasField(TEXT("actions"))) || Arr(E,TEXT("actions")).Num() > MaxActions) return false;
	if (Bool(E,TEXT("mandatory")) && ((Odds != 1. && !(bEffective && !Odds)) || !bChance || Arr(E,TEXT("actions")).IsEmpty())) return false;
	int32 Budget = 512;
	for (const auto& V : Arr(E,TEXT("actions"))) if (!LegalStep(V,Budget)) return false;
	int64 Low, High;
	bool bItem;
	if (!QuantityOf(E,Low,High,bItem)) return false;
	return !bTable || (High <= 64 && !E.HasField(TEXT("most_times")) && !E.HasField(TEXT("affixes")) && !E.HasField(TEXT("quality")) && !E.HasField(TEXT("quality_min")));
}

static bool LegalTable(const FJsonObject& T)
{
	const int64 Picks = Int(T,TEXT("picks"),1), Most = Int(T,TEXT("max_picks"),Picks);
	return OptionalIds(T,{TEXT("fallback"),TEXT("fortune_by"),TEXT("party_by")}) && OptionalFields(T,EJson::Object,{TEXT("by_level")}) && GradeMap(T,TEXT("qualities"),false) &&
		OptionalFields(T,EJson::Boolean,{TEXT("exact_tier")}) && OptionalFields(T,EJson::String,{TEXT("title")}) &&
		OptionalFields(T,EJson::Number,{TEXT("gate"),TEXT("multiplier"),TEXT("quality_bias")}) && OptionalIntegers(T,{TEXT("picks"),TEXT("max_picks"),TEXT("most_value")},0) &&
		Num(T,TEXT("quality_bias"),1) >= 0 && Num(T,TEXT("gate"),1) >= 0 && Num(T,TEXT("gate"),1) <= 1 && Num(T,TEXT("multiplier"),1) >= 0 &&
		Most >= Picks && Most <= 128;
}

bool ValidTable(const FJsonObject& Table, bool bStrict, FString& Reason, FString* Path)
{
	auto Bad = [&](const TCHAR* Why, const FString& Place = FString())
	{
		Reason = Why;
		if (Path) *Path = Place;
		return false;
	};
	const auto& Entries = Arr(Table,TEXT("entries"));
	if (!LegalTable(Table) || Entries.IsEmpty() || Entries.Num() > 256) return Bad(TEXT("invalid_table"));
	TSet<FString> IDs;
	for (int32 I=0; I<Entries.Num(); ++I)
	{
		const auto* Row = Entries[I]->Type == EJson::Object ? Entries[I]->AsObject().Get() : nullptr;
		const FString Place = FString(TEXT("entries.")) + (Row && Id(Str(*Row,TEXT("id"))) ? Str(*Row,TEXT("id")) : LexToString(I));
		if (bStrict && Row)
			for (const auto& Pair : Row->Values) if (!KnownField(FString(*Pair.Key),true)) return Bad(TEXT("unknown_field"),Place + TEXT(".") + FString(*Pair.Key));
		if (!Row || !LegalEntry(*Row,false)) return Bad(TEXT("invalid_entry"),Place);
		if (Row->HasField(TEXT("by_level")))
			for (const auto& Pair : Obj(*Row,TEXT("by_level"))->Values)
			{
				int32 Level;
				FJsonObject Test(*Row);
				if (!LexTryParseString(Level,*Pair.Key) || !AtLevel(*Row,true,Level,Bool(Table,TEXT("exact_tier")),Test) || !LegalEntry(Test,true))
					return Bad(TEXT("invalid_level"),Place + TEXT(".by_level.") + Pair.Key);
			}
		const FString Key = Str(*Row,TEXT("id"));
		if (IDs.Contains(Key)) return Bad(TEXT("duplicate_entry"),Place);
		IDs.Add(Key);
	}
	if (const auto* Levels = Obj(Table,TEXT("by_level")))
		for (const auto& Pair : Levels->Values)
		{
			int32 Level;
			FJsonObject Test(Table);
			if (!LexTryParseString(Level,*Pair.Key) || !AtLevel(Table,false,Level,Bool(Table,TEXT("exact_tier")),Test) || !LegalTable(Test))
				return Bad(TEXT("invalid_level"),TEXT("by_level.") + FString(*Pair.Key));
		}
	TArray<FString> Keys;
	return References(Table,Keys) || Bad(TEXT("invalid_reward"));
}

// A limit belongs to the name of the reward, whichever table gives it. Everything else counts per table.
FString GroupOf(const FString& Table, const FJsonObject& Entry)
{
	const FString Group = Str(Entry,TEXT("group")), Name = Str(Entry,TEXT("id"));
	return !Group.IsEmpty() ? Group : Entry.HasField(TEXT("most_times")) || Table.IsEmpty() ? Name : Table + TEXT("/") + Name;
}

static bool HasGroup(const FJsonObject& Table)
{
	return Arr(Table,TEXT("entries")).ContainsByPredicate([](const auto& V){ return V->AsObject()->HasField(TEXT("group")); });
}

/** The limit of one entry by scope and group. False when it names none. */
static bool LimitOf(const FJsonObject& E, FString& Key, FString& Limit)
{
	if (!E.HasField(TEXT("most_times"))) return false;
	Key = Str(E,TEXT("scope"),TEXT("holder")) + TEXT("/") + Str(E,TEXT("group"),Str(E,TEXT("id")));
	Limit = LexToString(Int(E,TEXT("most_times"))) + TEXT(" ") + Str(E,TEXT("limit_by"),TEXT("awards"));
	return true;
}

const FJsonObject& LimitsOf(const FJsonObject& Table, FJsonObject& Fresh)
{
	const auto* Links = Obj(Table,TEXT("links"));
	if (const auto* Saved = Links ? Obj(*Links,TEXT("limits")) : nullptr) return *Saved;
	FString Key, Limit;
	for (const auto& V : Arr(Table,TEXT("entries"))) if (LimitOf(*V->AsObject(),Key,Limit)) Fresh.SetStringField(Key,Limit);
	return Fresh;
}

int64 PriceAt(const FEntry& E, int32 Grade)
{
	const auto* Prices = Obj(*E.Row,TEXT("quality_values"));
	return Prices ? Int(*Prices,LexToString(Grade),E.Value) : E.Value;
}
bool CanGrade(const FEntry& E, int32 Grade)
{
	const int32 I = Grade - E.GradeLow;
	return E.Grades.IsEmpty() || E.Grades[I] > (I ? E.Grades[I-1] : 0);
}

int32 Promises(const FTable& T)
{
	TSet<FString> Due;
	for (const auto& E : T.Entries)
		if (E.Weight > 0 && E.HelpAfter < MAX_int64 && !E.bEmpty && Bool(*E.Row,TEXT("eligible"),true)) Due.Add(E.PityScope + TEXT("/") + E.Group);
	return Due.Num();
}

bool Compile(const FJsonObject& Table, const FString& Name, int32 Level, bool bExact, FTable& Out, FString& Reason)
{
	bExact |= Bool(Table,TEXT("exact_tier"));
	const FJsonObject* T = &Table;
	auto Flat = [&](const FJsonObject*& Row, bool bEntry)
	{
		if (!Row->HasField(TEXT("by_level"))) return true;
		auto Copy = MakeShared<FJsonObject>(*Row);
		if (!AtLevel(*Row,bEntry,Level,bExact,*Copy) || (bEntry && !LegalEntry(*Copy,true))) return false;
		Out.Held.Add(Copy);
		Row = &*Copy;
		return true;
	};
	Reason = TEXT("invalid_level");
	if (!Flat(T,false)) return false;
	Out.Name = Name;
	Out.Fallback = Str(*T,TEXT("fallback"));
	Out.Gate = Num(*T,TEXT("gate"),1);
	Out.Multiplier = Num(*T,TEXT("multiplier"),1);
	Out.bPicks = T->HasField(TEXT("picks")) || T->HasField(TEXT("max_picks"));
	Out.Picks = int32(Int(*T,TEXT("picks"),1));
	Out.MaxPicks = int32(Int(*T,TEXT("max_picks"),Out.Picks));
	Out.Cap = Int(*T,TEXT("most_value"),-1);
	if (Out.Picks < 0 || Out.MaxPicks < Out.Picks || Out.MaxPicks > 128) { Reason = TEXT("invalid_picks"); return false; }
	const auto* Weights = Obj(*T,TEXT("qualities"));
	const double Bias = Num(*T,TEXT("quality_bias"),1);
	for (const auto& V : Arr(*T,TEXT("entries")))
	{
		const FJsonObject* Row = V->AsObject().Get();
		if (!Flat(Row,true)) return false;
		auto& E = Out.Entries.AddDefaulted_GetRef();
		E.Row = Row;
		E.Id = Str(*Row,TEXT("id"));
		E.Child = Str(*Row,TEXT("table"));
		E.Chance = Num(*Row,TEXT("chance"),-1);
		E.Weight = Num(*Row,TEXT("weight"),-1);
		E.HelpStep = Num(*Row,TEXT("help_step"));
		E.PartyStep = Num(*Row,TEXT("party_step"));
		E.HelpAfter = Int(*Row,TEXT("help_after"),MAX_int64);
		E.MostTimes = E.Most = Int(*Row,TEXT("most_times"),-1);
		E.Value = Int(*Row,TEXT("value"));
		E.Sort = Int(*Row,TEXT("sort"));
		E.Samples = int32(Int(*Row,TEXT("count_rolls"),1));
		E.bAgain = Bool(*Row,TEXT("again"));
		E.bDivisible = Bool(*Row,TEXT("divisible"));
		E.bMandatory = Bool(*Row,TEXT("mandatory")) && E.Chance > 0;
		E.bHelp = Row->HasField(TEXT("help_step")) || Row->HasField(TEXT("help_after"));
		E.bUnitNamed = Row->HasField(TEXT("limit_by"));
		E.bUnits = Str(*Row,TEXT("limit_by")) == TEXT("units");
		E.bInline = Name.IsEmpty();
		E.bGradePrices = Row->HasField(TEXT("quality_values"));
		E.bEmpty = E.Child.IsEmpty() && Arr(*Row,TEXT("actions")).IsEmpty();
		E.Visible = Str(*Row,TEXT("visible"));
		E.Scope = Str(*Row,TEXT("scope"));
		E.PityScope = Str(*Row,TEXT("pity_scope"),E.Scope);
		E.Group = Str(*Row,TEXT("group"));
		E.bGroup = !E.Group.IsEmpty();
		E.bNamed = E.bGroup || Row->HasField(TEXT("pity_scope"));
		if (E.Group.IsEmpty())
		{
			E.Group = GroupOf(Name,*Row);
			if (E.Group != E.Id) E.OldGroup = E.Id;
		}
		int64 Low, High;
		Reason = TEXT("invalid_entry");
		if (!QuantityOf(*Row,Low,High,E.bItem)) return false;
		E.Low = int32(Low);
		E.High = int32(High);
		E.GradeLow = int32(Int(*Row,TEXT("quality_min"),Int(*Row,TEXT("quality"),-1)));
		E.GradeHigh = int32(Int(*Row,TEXT("quality_max"),E.GradeLow));
		if (E.GradeHigh > E.GradeLow)
		{
			double Total = 0;
			for (int32 Grade=E.GradeLow; Grade<=E.GradeHigh; ++Grade)
			{
				const double Base = Weights ? Num(*Weights,LexToString(Grade)) : 1.;
				Total += Base * (Grade == E.GradeLow ? 1. : FMath::Pow(Bias,double(Grade-E.GradeLow)));
				E.Grades.Add(Total);
			}
			E.bNoGrade = Total <= 0 || !FMath::IsFinite(Total);
		}
		E.Cheapest = MAX_int64;
		for (int32 Grade=E.GradeLow; Grade<=E.GradeHigh; ++Grade) if (CanGrade(E,Grade)) E.Cheapest = FMath::Min(E.Cheapest,PriceAt(E,Grade));
		if (E.Cheapest == MAX_int64) E.Cheapest = E.Value;
		Out.Order.Add(Out.Order.Num());
		Reason = TEXT("invalid_level");
	}
	Out.Order.StableSort([&](int32 L, int32 R)
	{
		const auto& A = Out.Entries[L];
		const auto& B = Out.Entries[R];
		if (A.bMandatory != B.bMandatory) return A.bMandatory;
		return A.Sort != B.Sort ? A.Sort < B.Sort : A.Id.Compare(B.Id,ESearchCase::CaseSensitive) < 0;
	});
	Reason.Reset();
	return true;
}

// The published tables together with the ones that are about to replace them.
struct FDraft
{
	const FJsonObject* Stored = nullptr;
	TMap<FString,TSharedPtr<FJsonObject>> New;
	TSet<FString> Gone;
	const FJsonObject* Row(const FString& Name) const
	{
		if (const auto* Next = New.Find(Name)) return Next->Get();
		return Stored && !Gone.Contains(Name) ? Obj(*Stored,Name) : nullptr;
	}
	TArray<FString> Names() const
	{
		TArray<FString> All;
		New.GenerateKeyArray(All);
		if (Stored) for (const auto& Pair : Stored->Values) if (!Gone.Contains(FString(*Pair.Key))) All.AddUnique(FString(*Pair.Key));
		All.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		return All;
	}
};

struct FProblem { FString Path, Reason; };

/** The levels from which on a table or one of its entries has other values. */
static void Breakpoints(const FJsonObject& Table, TSet<int32>& Out)
{
	auto Collect = [&](const FJsonObject& R)
	{
		if (const auto* Map = Obj(R,TEXT("by_level"))) for (const auto& Pair : Map->Values) Out.Add(FCString::Atoi(*Pair.Key));
	};
	Collect(Table);
	for (const auto& V : Arr(Table,TEXT("entries"))) Collect(*V->AsObject());
}

/** At some level nothing in this table can come. */
static bool HasGaps(const FJsonObject& Table)
{
	TSet<int32> Steps = {0};
	Breakpoints(Table,Steps);
	for (const int32 Level : Steps)
	{
		FTable T;
		FString Reason;
		if (!Compile(Table,Str(Table,TEXT("table")),Level,false,T,Reason) || !T.Entries.ContainsByPredicate([](const FEntry& E)
			{ return FMath::Max(E.Chance,E.Weight) > 0 && !E.bEmpty && Bool(*E.Row,TEXT("eligible"),true); })) return true;
	}
	return false;
}

/** Everything that can be known before the first chest opens. */
class FPublisher
{
public:
	FPublisher(FESGContext& Context, const FDraft& Tables, bool bAllExact) : C(Context), Draft(Tables), bExact(bAllExact) {}
	TArray<FProblem> Problems;

	void Check(const TSet<FString>& Changed)
	{
		// The deeper checks follow the tables into each other. They need every new one in order first.
		for (const FString& Name : Draft.Names())
		{
			FString Reason, Place;
			if (Changed.Contains(Name) && !ValidTable(*Draft.Row(Name),true,Reason,&Place)) Bad(Place.IsEmpty() ? Name : Name + TEXT(".") + Place,Reason);
		}
		if (Problems.Num()) return;
		TSet<FString> Next = Changed;
		// A changed table can make its parents too deep, too expensive or circular.
		for (bool bGrown = true; bGrown;)
		{
			bGrown = false;
			for (const FString& Name : Draft.Names())
				if (!Next.Contains(Name) && Links(Name).ContainsByPredicate([&](const FString& Child){ return Next.Contains(Child); })) { Next.Add(Name); bGrown = true; }
		}
		TArray<FString> Names = Next.Array();
		Names.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		for (const FString& Name : Names)
		{
			const auto* Row = Draft.Row(Name);
			if (!Row) continue;
			TArray<FString> Way;
			int32 Budget = 512;
			if (Walk(Name,Way,Budget)) Levels(Name,*Row);
			if (!Changed.Contains(Name)) continue;
			Rewards(Name,*Row);
			Own(Name,*Row);
		}
		Policies(Changed);
	}

	/** Saved beside the definition, so that a later change need not read every reward again. */
	static void Remember(FJsonObject& Row)
	{
		TArray<FString> Keys;
		References(Row,Keys);
		FList Tables;
		for (const FString& Key : Keys) Tables.Add(Text(Key));
		auto Known = MakeShared<FJsonObject>(), Limits = MakeShared<FJsonObject>();
		Known->SetArrayField(TEXT("tables"),Tables);
		LimitsOf(Row,*Limits);
		Known->SetObjectField(TEXT("limits"),Limits);
		if (HasGroup(Row)) Known->SetBoolField(TEXT("groups"),true);
		if (HasGaps(Row)) Known->SetBoolField(TEXT("gaps"),true);
		Row.SetObjectField(TEXT("links"),Known);
	}

private:
	FESGContext& C;
	const FDraft& Draft;
	const bool bExact;
	TMap<FString,TArray<FString>> Children;
	/** Tables at one level, compiled once for all that open them. */
	TMap<FString,TSharedPtr<FTable>> Ready;

	void Bad(const FString& Path, const FString& Reason) { if (Problems.Num() < 64) Problems.Add({Path,Reason}); }

	const TArray<FString>& Links(const FString& Name)
	{
		if (const auto* Known = Children.Find(Name)) return *Known;
		TArray<FString> Keys;
		if (const auto* Row = Draft.Row(Name))
		{
			if (const auto* Saved = Obj(*Row,TEXT("links"))) { for (const auto& V : Arr(*Saved,TEXT("tables"))) Keys.Add(V->AsString()); }
			else References(*Row,Keys);
		}
		return Children.Add(Name,Keys);
	}

	bool Walk(const FString& Name, TArray<FString>& Way, int32& Budget)
	{
		const bool bCircle = Way.Contains(Name);
		Way.Add(Name);
		if (bCircle || Way.Num() > MaxTableDepth || !Draft.Row(Name) || --Budget < 0)
		{
			Bad(FString::Join(Way,TEXT(" > ")),TEXT("invalid_child"));
			return false;
		}
		for (const FString& Child : TArray<FString>(Links(Name))) if (!Walk(Child,Way,Budget)) return false;
		Way.Pop();
		return true;
	}

	const FTable* At(const FString& Name, int32 Level)
	{
		const FString Key = Name + TEXT("|") + LexToString(Level);
		if (const auto* Known = Ready.Find(Key)) return Known->Get();
		auto Table = MakeShared<FTable>();
		FString Reason;
		const auto* Row = Draft.Row(Name);
		if (!Row || !Compile(*Row,Name,Level,bExact,*Table,Reason)) return nullptr;
		return Ready.Add(Key,Table).Get();
	}

	// The cheapest outcome that still contains every reward that must come. Conditions may hold.
	int64 Least(const FTable& T, double Scale, int32 Level, int32 Depth, FString& Tight)
	{
		Scale *= T.Multiplier;
		int64 Sum = 0;
		for (const auto& E : T.Entries)
		{
			if (E.Chance < 1 || !Bool(*E.Row,TEXT("eligible"),true)) continue;
			if (!E.Child.IsEmpty())
			{
				const auto* Next = Depth < MaxTableDepth ? At(E.Child,Level) : nullptr;
				if (Next && Next->Gate >= 1) Sum += E.Low * Least(*Next,Scale,Level,Depth+1,Tight);
				continue;
			}
			if (!E.bMandatory) continue;
			Sum += E.Cheapest * FMath::Max<int64>(1,FMath::FloorToInt64(E.Low*Scale));
			TArray<TPair<FString,int64>> Pools;
			AffixDraws(*E.Row,Pools);
			for (const auto& Pool : Pools)
			{
				TArray<int64> Values;
				if (const auto* Names = At(Pool.Key,Level))
					for (const auto& Affix : Names->Entries) if (Affix.Weight > 0 && Bool(*Affix.Row,TEXT("eligible"),true)) Values.Add(Affix.Value);
				Sum += LeastSum(Values,Pool.Value);
			}
		}
		if (T.Cap >= 0 && Sum > T.Cap && Tight.IsEmpty()) Tight = T.Name;
		return Sum;
	}

	/** The first entry that can become more than a roll may pay. Seen holds the largest multiplier that a table was looked at with. */
	FString Largest(const FTable& T, double Scale, int32 Level, int32 Depth, TMap<FString,double>& Seen)
	{
		Scale *= T.Multiplier;
		auto& Known = Seen.FindOrAdd(T.Name,-1);
		if (Scale <= Known) return {};
		Known = Scale;
		for (const auto& E : T.Entries)
		{
			if (FMath::Max(E.Chance,E.Weight) <= 0 || !Bool(*E.Row,TEXT("eligible"),true)) continue;
			if (E.Child.IsEmpty())
			{
				if (!E.bEmpty && E.High*Scale > 1000000) return T.Name + TEXT(".entries.") + E.Id;
				continue;
			}
			const auto* Next = Depth < MaxTableDepth ? At(E.Child,Level) : nullptr;
			if (const FString Place = Next ? Largest(*Next,Scale,Level,Depth+1,Seen) : FString(); !Place.IsEmpty()) return Place;
		}
		return {};
	}

	void LevelsOf(const FString& Name, TSet<FString>& Seen, TSet<int32>& Out)
	{
		bool bKnown = false;
		Seen.Add(Name,&bKnown);
		const auto* Row = bKnown ? nullptr : Draft.Row(Name);
		if (!Row) return;
		Breakpoints(*Row,Out);
		for (const FString& Child : TArray<FString>(Links(Name))) LevelsOf(Child,Seen,Out);
	}

	void Levels(const FString& Name, const FJsonObject& Row)
	{
		// A child can become too dear at a level that this table does not name.
		TSet<int32> Steps = {0};
		TSet<FString> Seen;
		LevelsOf(Name,Seen,Steps);
		Steps.Sort([](int32 L, int32 R){ return L < R; });
		for (const int32 Level : Steps)
		{
			FTable T;
			FString Reason, Tight;
			const FString Place = Level ? FString::Printf(TEXT("%s at level %d"),*Name,Level) : Name;
			if (!Compile(Row,Name,Level,bExact,T,Reason)) { Bad(Place,Reason); return; }
			// Without picks of its own the size of an offer decides. The roll looks at it then.
			if (T.bPicks && Promises(T) > T.Picks) { Bad(Place + TEXT(".picks"),TEXT("too_many_guarantees")); return; }
			for (const auto& E : T.Entries)
			{
				if (FMath::Max(E.Chance,E.Weight) <= 0 || !Bool(*E.Row,TEXT("eligible"),true)) continue;
				if (E.bNoGrade) { Bad(Place + TEXT(".entries.") + E.Id,TEXT("invalid_quality")); return; }
				// A table that an entry opens has only its own picks.
				const auto* Next = E.Child.IsEmpty() ? nullptr : At(E.Child,Level);
				if (Next && Promises(*Next) > Next->Picks) { Bad(Place + TEXT(".entries.") + E.Id + TEXT(" > ") + E.Child,TEXT("too_many_guarantees")); return; }
			}
			Least(T,1,Level,0,Tight);
			if (!Tight.IsEmpty()) { Bad(Tight == Name ? Place : Place + TEXT(" > ") + Tight,TEXT("impossible_guarantee")); return; }
			TMap<FString,double> Sizes;
			if (const FString Large = Largest(T,1,Level,0,Sizes); !Large.IsEmpty()) { Bad(Level ? FString::Printf(TEXT("%s at level %d"),*Large,Level) : Large,TEXT("invalid_count")); return; }
			for (const auto& E : T.Entries)
			{
				TArray<TPair<FString,int64>> Pools;
				AffixDraws(*E.Row,Pools);
				for (const auto& Pool : Pools)
				{
					const FString Wrong = AffixPool(Pool.Key,Pool.Value,Level);
					if (!Wrong.IsEmpty()) { Bad(Place + TEXT(".entries.") + E.Id + TEXT(" > ") + Pool.Key,Wrong); return; }
				}
			}
		}
	}

	FString AffixPool(const FString& Name, int64 Count, int32 Level)
	{
		FTable T;
		FString Reason;
		const auto* Row = Draft.Row(Name);
		if (!Row || !Compile(*Row,Name,Level,bExact,T,Reason)) return TEXT("invalid_affix");
		int64 Able = 0;
		for (const auto& E : T.Entries)
		{
			if (E.Weight < 0 || !E.bEmpty) return TEXT("invalid_affix");
			// Nobody counts how often a name was drawn.
			if (E.MostTimes >= 0 || E.bHelp) return TEXT("limited_affix");
			Able += E.Weight > 0 && Bool(*E.Row,TEXT("eligible"),true);
		}
		return Able < Count ? FString(TEXT("short_affix_pool")) : FString();
	}

	void Rewards(const FString& Name, const FJsonObject& Row)
	{
		FString Place;
		if (CheckRewards(C,Row,Place)) return;
		Bad(Name + TEXT(".") + Place,C.Error);
		C.Error.Reset();
	}

	// The entries of one table that share a count agree on its limit too.
	void Own(const FString& Name, const FJsonObject& Row)
	{
		TMap<FString,FString> Known;
		FString Key, Limit;
		for (const auto& V : Arr(Row,TEXT("entries")))
			if (LimitOf(*V->AsObject(),Key,Limit) && Known.FindOrAdd(Key,Limit) != Limit) Bad(Name + TEXT(": ") + Key,TEXT("conflicting_policy"));
	}

	// One name in one scope is one stock. Two tables cannot promise a different size of it.
	void Policies(const TSet<FString>& Changed)
	{
		TMap<FString,TPair<FString,FString>> Known;
		for (const FString& Name : Draft.Names())
		{
			FJsonObject Mine;
			for (const auto& Pair : LimitsOf(*Draft.Row(Name),Mine).Values)
			{
				const auto* Other = Known.Find(FString(*Pair.Key));
				if (!Other) Known.Add(FString(*Pair.Key),{Name,Pair.Value->AsString()});
				else if (Other->Value != Pair.Value->AsString() && (Changed.Contains(Name) || Changed.Contains(Other->Key)))
					Bad(Other->Key + TEXT(" and ") + Name + TEXT(": ") + Pair.Key,TEXT("conflicting_policy"));
			}
		}
	}
};

/** Entries whose counter gets another name with this update, because a limit or a group came or went. */
static void Follow(const FDraft& Draft, TArray<FMove>& Moves)
{
	for (const auto& Pair : Draft.New)
	{
		const auto* Before = Draft.Stored ? Obj(*Draft.Stored,Pair.Key) : nullptr;
		if (!Before) continue;
		TMap<FString,FString> Names;
		for (const auto& V : Arr(*Before,TEXT("entries"))) Names.Add(Str(*V->AsObject(),TEXT("id")),GroupOf(Pair.Key,*V->AsObject()));
		for (const auto& V : Arr(*Pair.Value,TEXT("entries")))
		{
			const FString Entry = Str(*V->AsObject(),TEXT("id")), Next = GroupOf(Pair.Key,*V->AsObject());
			if (const FString* Last = Names.Find(Entry); Last && *Last != Next) Moves.Add({*Last,Next,Pair.Key,Entry,false,V->AsObject().Get()});
		}
	}
	if (Moves.IsEmpty()) return;
	TSet<FString> Used;
	for (const FString& Name : Draft.Names()) for (const auto& V : Arr(*Draft.Row(Name),TEXT("entries"))) Used.Add(GroupOf(Name,*V->AsObject()));
	for (auto& Move : Moves) Move.bCopy = Used.Contains(Move.From);
}

/** Groups that had a limit and have none any more. An earlier release wrote it into their counters. */
static void Unlimit(FESGContext& C, const FDraft& Draft)
{
	TSet<FString> Before, After;
	auto Collect = [](const FJsonObject* Table, TSet<FString>& Out)
	{
		FJsonObject Fresh;
		FString Scope, Group;
		if (Table) for (const auto& Pair : LimitsOf(*Table,Fresh).Values) if (FString(*Pair.Key).Split(TEXT("/"),&Scope,&Group)) Out.Add(Group);
	};
	for (const auto& Pair : Draft.New) Collect(Draft.Stored ? Obj(*Draft.Stored,Pair.Key) : nullptr,Before);
	for (const FString& Name : Draft.Gone) Collect(Draft.Stored ? Obj(*Draft.Stored,Name) : nullptr,Before);
	if (Before.IsEmpty()) return;
	for (const FString& Name : Draft.Names()) Collect(Draft.Row(Name),After);
	Before = Before.Difference(After);
	const auto* Counters = Before.Num() ? Rows(*C.Root,TEXT("counters")) : nullptr;
	if (!Counters) return;
	FString Scope, Group;
	for (const FString& Key : World::SortedKeys(*Counters))
		if (Key.Split(TEXT("/"),&Scope,&Group) && Before.Contains(Group) && Find(*C.Root,TEXT("counters"),Key)->HasField(TEXT("maximum")))
			Edit(C,TEXT("counters"),Key).RemoveField(TEXT("maximum"));
}

static bool Install(FESGContext& C, FDraft& Draft, bool bFollow = true)
{
	TSet<FString> Changed;
	for (const auto& Pair : Draft.New) Changed.Add(Pair.Key);
	Changed.Append(Draft.Gone);
	FPublisher Publisher(C,Draft,false);
	Publisher.Check(Changed);
	if (Publisher.Problems.Num())
	{
		C.Where = Publisher.Problems[0].Path;
		return C.Fail(Publisher.Problems[0].Reason);
	}
	Unlimit(C,Draft);
	TArray<FMove> Moves;
	if (bFollow) Follow(Draft,Moves);
	int64 Moved = 0;
	if (!MoveCounters(C,Moves,true,Moved)) return false;
	auto& Catalog = Edit(C,TEXT("catalog"));
	for (const FString& Name : Draft.Gone) Catalog.RemoveField(Name);
	for (const auto& Pair : Draft.New)
	{
		FPublisher::Remember(*Pair.Value);
		Catalog.SetObjectField(Pair.Key,Pair.Value);
	}
	return true;
}

static TSharedRef<FJsonObject> Authored(const FString& Name, const FJsonObject& Row)
{
	auto Copy = Clone(Row);
	for (const TCHAR* Field : {TEXT("do"),TEXT("when"),TEXT("links")}) Copy->RemoveField(Field);
	Copy->SetStringField(TEXT("table"),Name);
	return Copy;
}

bool Define(FESGContext& C, const FJsonObject& A)
{
	const auto Name = Str(A,TEXT("table"));
	if (!HostOnly(C)) return false;
	if (!Id(Name)) return C.Fail(TEXT("invalid_table"));
	FDraft Draft;
	Draft.Stored = Rows(*C.Root,TEXT("catalog"));
	Draft.New.Add(Name,Authored(Name,A));
	if (!Install(C,Draft)) return false;
	C.Output->SetStringField(TEXT("table"),Name);
	return true;
}

static bool ReadDraft(FESGContext& C, const FJsonObject& A, FDraft& Draft)
{
	Draft.Stored = Rows(*C.Root,TEXT("catalog"));
	const auto* Tables = Obj(A,TEXT("tables"));
	if (!IdList(A,TEXT("remove")) || !OptionalFields(A,EJson::Boolean,{TEXT("replace")}) || (Tables && Tables->Values.Num() > 512)) return C.Fail(TEXT("invalid_table"));
	if (Tables)
		for (const auto& Pair : Tables->Values)
		{
			const auto* Row = World::AsRow(Pair.Value);
			if (!Id(FString(*Pair.Key)) || !Row || (Row->HasField(TEXT("table")) && Str(*Row,TEXT("table")) != FString(*Pair.Key))) return C.Fail(TEXT("invalid_table"));
			// The step of loot_define is a definition too. An earlier release stored it with its "do".
			const auto Table = Authored(FString(*Pair.Key),*Row);
			for (const auto& Field : Table->Values) if (!KnownField(FString(*Field.Key),false)) return C.Fail(TEXT("unknown_field"));
			Draft.New.Add(FString(*Pair.Key),Table);
		}
	if (Bool(A,TEXT("replace")) && Draft.Stored) for (const auto& Pair : Draft.Stored->Values) if (!Draft.New.Contains(FString(*Pair.Key))) Draft.Gone.Add(FString(*Pair.Key));
	for (const auto& V : Arr(A,TEXT("remove"))) if (!Draft.New.Contains(V->AsString()) && Draft.Row(V->AsString())) Draft.Gone.Add(V->AsString());
	return true;
}

// Install many tables at once. They may name each other in any order and a limit can change in all of them together.
bool Publish(FESGContext& C, const FJsonObject& A)
{
	FDraft Draft;
	if (!HostOnly(C) || !ReadDraft(C,A,Draft) || !Install(C,Draft)) return false;
	C.Output->SetNumberField(TEXT("count"),Draft.New.Num());
	C.Output->SetNumberField(TEXT("removed"),Draft.Gone.Num());
	return true;
}

bool Republish(FESGContext& C, const FJsonObject& Tables)
{
	FDraft Draft;
	return ReadDraft(C,Tables,Draft) && Install(C,Draft,false);
}

bool RetireTable(FESGContext& C, const FJsonObject& A)
{
	const auto Name = Str(A,TEXT("table"));
	if (!HostOnly(C)) return false;
	if (!Find(*C.Root,TEXT("catalog"),Name)) return C.Fail(TEXT("missing_table"));
	// A quest or an encounter may still give it.
	FJsonObject Ask;
	Ask.SetStringField(TEXT("kind"),TEXT("table"));
	Ask.SetStringField(TEXT("id"),Name);
	if (!C.Run(TEXT("rule_uses"),Ask)) return false;
	if (const auto& Places = Arr(*C.Output,TEXT("places")); Places.Num()) { C.Where = Places[0]->AsString(); return C.Fail(TEXT("table_in_use")); }
	C.Output = MakeShared<FJsonObject>();
	FDraft Draft;
	Draft.Stored = Rows(*C.Root,TEXT("catalog"));
	Draft.Gone.Add(Name);
	FString Refusal;
	if (!C.Attempt([&]{ return Install(C,Draft); },Refusal)) return C.Fail(Refusal == TEXT("invalid_child") ? FString(TEXT("table_in_use")) : Refusal);
	C.Output->SetStringField(TEXT("table"),Name);
	return true;
}

// The same checks without a change. Every problem names its place, so a build can stop on it.
bool CheckTables(FESGContext& C, const FJsonObject& A)
{
	FDraft Draft;
	if (!HostOnly(C) || !ReadDraft(C,A,Draft)) return false;
	TSet<FString> Changed;
	for (const auto& Pair : Draft.New) Changed.Add(Pair.Key);
	Changed.Append(Draft.Gone);
	if (Changed.IsEmpty()) for (const FString& Name : Draft.Names()) Changed.Add(Name);
	if (A.HasField(TEXT("table")))
	{
		if (!Draft.Row(Str(A,TEXT("table")))) return C.Fail(TEXT("missing_table"));
		Changed = {Str(A,TEXT("table"))};
	}
	FPublisher Publisher(C,Draft,Bool(A,TEXT("exact_tier")));
	Publisher.Check(Changed);
	FList Problems;
	for (const auto& Problem : Publisher.Problems)
	{
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("path"),Problem.Path);
		Row->SetStringField(TEXT("reason"),Problem.Reason);
		Problems.Add(MakeShared<FJsonValueObject>(Row));
	}
	C.Output->SetBoolField(TEXT("value"),Problems.IsEmpty());
	C.Output->SetNumberField(TEXT("count"),Problems.Num());
	C.Output->SetArrayField(TEXT("problems"),Problems);
	return true;
}
}
