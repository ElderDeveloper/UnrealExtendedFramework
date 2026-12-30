// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTraits.h"
#include "ESGContext.h"

namespace ESG::Traits
{
using FValue = TSharedPtr<FJsonValue>;
static bool Valid(const FJsonObject& Field, const FValue& V)
{
	const auto Kind = Str(Field, TEXT("type"));
	if (!V || V->IsNull()) return false;
	if (Kind == TEXT("bool")) return V->Type == EJson::Boolean;
	if (Kind == TEXT("text") || Kind == TEXT("id"))
	{
		if (V->Type != EJson::String || (Kind == TEXT("id") && !Id(V->AsString()))) return false;
		if (Field.HasField(TEXT("choices")))
			return Arr(Field, TEXT("choices")).ContainsByPredicate([&](const auto& Option)
			{
				return Option->Type == EJson::String && V->AsString().Equals(Option->AsString(), ESearchCase::CaseSensitive);
			});
		return true;
	}
	if (V->Type != EJson::Number || (Kind != TEXT("real") && Kind != TEXT("int"))) return false;
	const double Amount = V->AsNumber();
	if (Kind == TEXT("int") && (FMath::Abs(Amount) > 9007199254740991. || int64(Amount) != Amount)) return false;
	return FMath::IsFinite(Amount) && Amount >= Num(Field, TEXT("min"), -1.e100) && Amount <= Num(Field, TEXT("max"), 1.e100);
}
static bool Schema(FESGContext& C, const FJsonObject& Fields, int32 Depth)
{
	if (Depth > 8 || Fields.Values.IsEmpty() || Fields.Values.Num() > 128) return C.Fail(TEXT("trait_schema_limit"));
	for (const auto& Pair : Fields.Values)
	{
		const auto* Field = Obj(Fields, FString(*Pair.Key));
		if (!Id(FString(*Pair.Key)) || !Field) return C.Fail(TEXT("invalid_trait_field"));
		const auto Type = Str(*Field, TEXT("type"));
		if (Type == TEXT("struct"))
		{
			const auto* Members = Obj(*Field, TEXT("fields"));
			if (!Members || Field->HasField(TEXT("default")) || !Schema(C, *Members, Depth + 1)) return C.Fail(TEXT("invalid_trait_struct"));
		}
		else if ((Type != TEXT("int") && Type != TEXT("real") && Type != TEXT("id") && Type != TEXT("text") && Type != TEXT("bool"))
			|| (Field->HasField(TEXT("default")) && !Valid(*Field, Field->TryGetField(TEXT("default"))))
			|| (Field->HasField(TEXT("min")) && !Field->HasTypedField<EJson::Number>(TEXT("min")))
			|| (Field->HasField(TEXT("max")) && !Field->HasTypedField<EJson::Number>(TEXT("max")))
			|| Num(*Field, TEXT("min"), -1.e100) > Num(*Field, TEXT("max"), 1.e100)
			|| (Field->HasField(TEXT("choices")) && Arr(*Field, TEXT("choices")).IsEmpty())) return C.Fail(TEXT("invalid_trait_type"));
	}
	return true;
}

static bool Overlay(FESGContext& C, const FJsonObject& Fields, FJsonObject& Result, FJsonObject& Sources,
	const FJsonObject* Layer, const FString& Origin, bool Final = false)
{
	if (Layer)
		for (const auto& Pair : Layer->Values)
			if (!Obj(Fields, FString(*Pair.Key))) return C.Fail(TEXT("unknown_trait_field"));
	for (const auto& Pair : Fields.Values)
	{
		const auto& Field = *Pair.Value->AsObject();
		const FString Name(*Pair.Key);
		if (Str(Field, TEXT("type")) == TEXT("struct"))
		{
			const auto* Child = Layer ? Obj(*Layer, Name) : nullptr;
			if (Layer && Layer->HasField(Name) && !Child) return C.Fail(TEXT("invalid_trait_struct"));
			if (!Overlay(C, *Obj(Field, TEXT("fields")), Ensure(Result, Name), Ensure(Sources, Name), Child, Origin, Final)) return false;
			continue;
		}
		const auto V = Layer ? Layer->TryGetField(Name) : Origin == TEXT("default") ? Field.TryGetField(TEXT("default")) : FValue();
		if (V)
		{
			if (!Valid(Field, V)) return C.Fail(TEXT("invalid_trait_value"));
			Result.SetField(Name, V);
			Sources.SetStringField(Name, Origin);
		}
		if (Final && Bool(Field, TEXT("required"), true) && !Result.HasField(Name)) return C.Fail(TEXT("missing_trait_field"));
	}
	return true;
}
static bool Build(FESGContext& C, FJsonObject& Registry, const FJsonObject& A, bool Template)
{
	const auto& Definition = *Obj(Registry, TEXT("schema"));
	const auto& Fields = *Obj(Definition, TEXT("fields"));
	const auto& Templates = Ensure(Registry, TEXT("templates"));
	if (!Template && !Arr(Definition, TEXT("owners")).ContainsByPredicate([&](const auto& V)
		{ return V->Type == EJson::String && V->AsString() == Str(A, TEXT("owner_type")); })) return C.Fail(TEXT("trait_owner"));
	auto Values = MakeShared<FJsonObject>(), Sources = MakeShared<FJsonObject>();
	if (!Overlay(C, Fields, *Values, *Sources, nullptr, TEXT("default"))) return false;
	FString Base = Str(A, Template ? TEXT("parent") : TEXT("template"));
	TArray<FString> Chain;
	while (!Base.IsEmpty())
	{
		const auto* Parent = Obj(Templates, Base);
		if (!Parent || Chain.Contains(Base) || Chain.Num() >= 16) return C.Fail(TEXT("trait_inheritance"));
		Chain.Add(Base);
		Base = Str(*Parent, TEXT("parent"));
	}
	while (!Chain.IsEmpty())
	{
		const auto Key = Chain.Pop();
		if (!Overlay(C, Fields, *Values, *Sources, Obj(*Obj(Templates, Key), TEXT("values")), TEXT("template/") + Key)) return false;
	}
	if (!Overlay(C, Fields, *Values, *Sources, Obj(A, TEXT("values")), Template ? TEXT("template/") + Str(A, TEXT("template")) : FString(TEXT("instance")), !Template)) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("trait"), Str(Definition, TEXT("trait")));
	C.Output->SetNumberField(TEXT("version"), Int(Definition, TEXT("version")));
	C.Output->SetObjectField(TEXT("values"), Values);
	C.Output->SetObjectField(TEXT("sources"), Sources);
	C.Output->SetObjectField(TEXT("fields"), Clone(Fields));
	return true;
}
static bool Migrate(FESGContext& C, FJsonObject& Record, const FJsonObject& Registry)
{
	const auto Target = Int(*Obj(Registry, TEXT("schema")), TEXT("version"));
	const int64 Current = Int(Record, TEXT("version"), Record.HasField(TEXT("version")) ? 0 : Target);
	if (Current < 1 || Current > Target || Target - Current > 64) return C.Fail(TEXT("trait_version"));
	if (Record.HasField(TEXT("values")) && !Obj(Record, TEXT("values"))) return C.Fail(TEXT("invalid_trait_value"));
	auto& Values = Ensure(Record, TEXT("values"));
	for (int64 Version = Current; Version < Target; ++Version)
	{
		const auto* Steps = Obj(Registry, TEXT("upgrades"));
		const auto* Map = Steps ? Obj(*Steps, LexToString(Version)) : nullptr;
		if (!Map) return C.Fail(TEXT("missing_upgrade"));
		for (const auto& Pair : Map->Values)
		{
			if (!Values.HasField(Pair.Key)) continue;
			const auto& Replacement = Pair.Value->AsString();
			if (Values.HasField(Replacement)) return C.Fail(TEXT("trait_conflict"));
			const auto Cell = Values.TryGetField(Pair.Key);
			Values.RemoveField(Pair.Key);
			Values.SetField(Replacement, Cell);
		}
	}
	Record.SetNumberField(TEXT("version"), Target);
	return true;
}

// Every owner's values are a row of their own. Earlier saves kept all of them inside the registry of the
// trait, which one large game could fill to the limit of a single record. The next write moves them out.
static FString RowKey(const FString& Trait, const FString& Type, const FString& Owner) { return Trait + TEXT("/") + Type + TEXT("/") + Owner; }
static const FJsonObject* Stored(const FESGContext& C, const FString& Trait, const FString& Type, const FString& Owner)
{
	const auto* Rules = Obj(*C.Root, TEXT("rules"));
	const auto* Rows = Rules ? Obj(*Rules, TEXT("trait_instances")) : nullptr;
	if (const auto* Row = Rows ? Obj(*Rows, RowKey(Trait, Type, Owner)) : nullptr) return Row;
	const auto* Traits = Rules ? Obj(*Rules, TEXT("traits")) : nullptr;
	const auto* Registry = Traits ? Obj(*Traits, Trait) : nullptr;
	const auto* Old = Registry ? Obj(*Registry, TEXT("instances")) : nullptr;
	return Old ? Obj(*Old, Type + TEXT("/") + Owner) : nullptr;
}
static void MoveOut(FESGContext& C, const FString& Trait, FJsonObject& Registry)
{
	const auto* Old = Obj(Registry, TEXT("instances"));
	if (!Old) return;
	auto& Rows = Ensure(C.State(TEXT("rules")), TEXT("trait_instances"));
	for (const auto& Pair : Old->Values) Rows.SetField(Trait + TEXT("/") + Pair.Key, Pair.Value);
	Registry.RemoveField(TEXT("instances"));
}

TArray<FString> RowsOf(FESGContext& C, const FString& Kind, const FString& From, const FString& To)
{
	TArray<FString> Names, Found;
	const auto* Rules = Obj(*C.Root, TEXT("rules"));
	if (const auto* All = Rules ? Obj(*Rules, TEXT("traits")) : nullptr) ESG::JsonKeys(All->Values, Names);
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	for (const FString& Trait : Names)
	{
		const auto* Held = Stored(C, Trait, Kind, From);
		if (!Held) continue;
		Found.Add(RowKey(Trait, Kind, From));
		if (To.IsEmpty()) continue;
		auto Row = Clone(*Held);
		Row->SetStringField(TEXT("owner"), To);
		MoveOut(C, Trait, Ensure(Ensure(C.State(TEXT("rules")), TEXT("traits")), Trait));
		auto& Rows = Ensure(C.State(TEXT("rules")), TEXT("trait_instances"));
		Rows.RemoveField(RowKey(Trait, Kind, From));
		Rows.SetObjectField(RowKey(Trait, Kind, To), Row);
	}
	return Found;
}

/** Check that the current schema and templates still accept every template and every owner. Owners are
 * upgraded when somebody reads or changes them, so a new version writes no row for each of them. */
static bool ValidateAll(FESGContext& C, const FString& Trait, FJsonObject& Registry)
{
	for (const auto& Pair : Ensure(Registry, TEXT("templates")).Values)
		if (!Build(C, Registry, *Pair.Value->AsObject(), true)) return false;
	const auto* Rules = Obj(*C.Root, TEXT("rules"));
	if (const auto* Rows = Rules ? Obj(*Rules, TEXT("trait_instances")) : nullptr)
		for (const auto& Pair : Rows->Values)
		{
			if (!FString(*Pair.Key).StartsWith(Trait + TEXT("/"), ESearchCase::CaseSensitive)) continue;
			auto Row = Clone(*Pair.Value->AsObject());
			if (!Migrate(C, *Row, Registry) || !Build(C, Registry, *Row, false)) return false;
		}
	return true;
}

static bool Register(FESGContext& C, const FJsonObject& A)
{
	const auto Key = Str(A, TEXT("trait"));
	const auto* Fields = Obj(A, TEXT("fields"));
	if (!Id(Key) || !Fields || !Schema(C, *Fields, 1) || Arr(A, TEXT("owners")).IsEmpty()) return C.Fail(TEXT("invalid_trait"));
	for (const auto& V : Arr(A, TEXT("owners")))
		if (V->Type != EJson::String || !Id(V->AsString())) return C.Fail(TEXT("trait_owner"));
	auto& Registry = Ensure(Ensure(C.State(TEXT("rules")), TEXT("traits")), Key);
	const auto* Old = Obj(Registry, TEXT("schema"));
	const int64 Version = Int(A, TEXT("version"));
	if (Version != (Old ? Int(*Old, TEXT("version")) + 1 : 1) || Version > MAX_int32) return C.Fail(TEXT("trait_version"));
	auto Map = MakeShared<FJsonObject>();
	if (A.HasField(TEXT("renames")))
	{
		if (!Old || !Obj(A, TEXT("renames"))) return C.Fail(TEXT("invalid_upgrade"));
		Map = Clone(*Obj(A, TEXT("renames")));
		TSet<FString> Destinations;
		for (const auto& Pair : Map->Values)
		{
			if (Pair.Value->Type != EJson::String || !Obj(*Obj(*Old, TEXT("fields")), FString(*Pair.Key)) || !Obj(*Fields, Pair.Value->AsString())
				|| Map->HasField(Pair.Value->AsString()) || Destinations.Contains(Pair.Value->AsString())) return C.Fail(TEXT("invalid_upgrade"));
			Destinations.Add(Pair.Value->AsString());
		}
	}
	if (Old) Ensure(Registry, TEXT("upgrades")).SetObjectField(LexToString(Version - 1), Map);
	Registry.SetObjectField(TEXT("schema"), Clone(A));
	MoveOut(C, Key, Registry);
	auto& Templates = Ensure(Registry, TEXT("templates"));
	for (const auto& Pair : Templates.Values)
		if (!Migrate(C, Ensure(Templates, FString(*Pair.Key)), Registry)) return false;
	if (!ValidateAll(C, Key, Registry)) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("version"), Version);
	return true;
}
static bool Run(FESGContext& C, const FJsonObject& A)
{
	const auto Key = Str(A, TEXT("trait")), Op = C.Operation;
	const auto* Rules = Obj(*C.Root, TEXT("rules"));
	const auto* Known = Rules && Obj(*Rules, TEXT("traits")) ? Obj(*Obj(*Rules, TEXT("traits")), Key) : nullptr;
	if (!Known) return C.Fail(TEXT("unknown_trait"));
	// Resolving and reading work on a copy, so a question changes nothing.
	const bool bWrite = Op == TEXT("rule_trait_template") || Op == TEXT("rule_trait_set") || Op == TEXT("rule_trait_remove");
	const auto Copy = bWrite ? MakeShared<FJsonObject>() : MakeShared<FJsonObject>(*Known);
	auto& Registry = bWrite ? Ensure(Ensure(C.State(TEXT("rules")), TEXT("traits")), Key) : *Copy;
	if (bWrite) MoveOut(C, Key, Registry);
	auto Row = Clone(A);
	if (Op == TEXT("rule_trait_template"))
	{
		const auto ID = Str(A, TEXT("template"));
		if (!Id(ID) || !Migrate(C, *Row, Registry)) return C.Fail(TEXT("invalid_template"));
		Ensure(Registry, TEXT("templates")).SetObjectField(ID, Row);
		return ValidateAll(C, Key, Registry) && Build(C, Registry, *Row, true);
	}
	const FString Type = Str(A, TEXT("owner_type")), ID = Str(A, TEXT("owner"));
	if (!Id(Type) || !Id(ID)) return C.Fail(TEXT("trait_owner"));
	if (Op == TEXT("rule_trait_read"))
	{
		if ((C.bResolvedIntent || C.VisibleQuestions) && Str(*Obj(Registry, TEXT("schema")), TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
		const auto* Held = Stored(C, Key, Type, ID);
		if (!Held) return C.Fail(TEXT("missing_trait"));
		auto Current = Clone(*Held);
		return Migrate(C, *Current, Registry) && Build(C, Registry, *Current, false);
	}
	auto& Rows = Ensure(C.State(TEXT("rules")), TEXT("trait_instances"));
	if (Op == TEXT("rule_trait_remove"))
	{
		if (!Obj(Rows, RowKey(Key, Type, ID))) return C.Fail(TEXT("missing_trait"));
		Rows.RemoveField(RowKey(Key, Type, ID));
		return true;
	}
	if (!Migrate(C, *Row, Registry) || !Build(C, Registry, *Row, false)) return false;
	if (Op == TEXT("rule_trait_set")) Rows.SetObjectField(RowKey(Key, Type, ID), Row);
	return true;
}
}

void RegisterESGTraits()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_trait_register"), &ESG::Traits::Register, TEXT("trait:id version:count owners:ids fields:object renames:object? visible:all|host? > version:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trait_template"), &ESG::Traits::Run, TEXT("trait:id template:id parent:id? values:object? owner_type:id? version:count? > trait:id version:int values:object sources:object fields:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trait_resolve"), &ESG::Traits::Run, TEXT("trait:id owner_type:id owner:id template:id? values:object? version:count? > trait:id version:int values:object sources:object fields:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trait_remove"), &ESG::Traits::Run, TEXT("trait:id owner:id owner_type:id"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trait_set"), &ESG::Traits::Run, TEXT("trait:id owner:id owner_type:id template:id? values:object? version:count? > trait:id version:int values:object sources:object fields:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trait_read"), &ESG::Traits::Run, TEXT("ask trait:id owner:id owner_type:id > trait:id version:int values:object sources:object fields:object"));
}

bool UESGTraits::ResolvedTraitRecord(const FString& Output, const FString& ExpectedTrait, int32 ExpectedVersion, FESQLRecord& Record)
{
	using namespace ESG;
	TSharedPtr<FJsonObject> Root;
	if (!Decode(Output, Root) || Str(*Root, TEXT("trait")) != ExpectedTrait || ExpectedVersion < 1 || Int(*Root, TEXT("version")) != ExpectedVersion) return false;
	const auto* Values = Obj(*Root, TEXT("values"));
	const auto* Fields = Obj(*Root, TEXT("fields"));
	if (!Values || !Fields) return false;
	FESQLRecord Staged;
	ESG::JsonKeys(Values->Values, Staged.PinIds);
	Staged.PinIds.Sort();
	Staged.Columns = Staged.PinIds;
	for (const auto& Name : Staged.PinIds)
	{
		const auto* F = Obj(*Fields, Name);
		if (!F) return false;
		const auto Kind = Str(*F, TEXT("type"));
		const auto V = Values->TryGetField(Name);
		if (Kind == TEXT("struct"))
		{
			if (V->Type != EJson::Object) return false;
			Staged.Values.Add(FESQLValue::Text(Json(*V->AsObject())));
		}
		else if (!Traits::Valid(*F, V)) return false;
		else if (Kind == TEXT("bool")) Staged.Values.Add(FESQLValue::Integer(V->AsBool() ? 1 : 0));
		else if (Kind == TEXT("int")) Staged.Values.Add(FESQLValue::Integer(int64(V->AsNumber())));
		else if (Kind == TEXT("real")) Staged.Values.Add(FESQLValue::Real(V->AsNumber()));
		else Staged.Values.Add(FESQLValue::Text(V->AsString()));
	}
	Record = MoveTemp(Staged);
	return true;
}
