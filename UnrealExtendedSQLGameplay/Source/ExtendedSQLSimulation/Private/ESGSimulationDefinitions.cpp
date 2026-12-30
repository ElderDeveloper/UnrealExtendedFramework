// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationDefinitions.h"
#include "ESGPlan.h"
#include "ESGSimulationDays.h"
#include "ESGSimulationProviders.h"

namespace ESG::Simulation
{
static constexpr int32 MaxConditions = 96, MaxRoom = 256;

static FString DefinitionKey(const FString& Kind, const FString& Name) { return Kind + TEXT("|") + Name; }
static FString VersionKey(const FString& Kind, const FString& Name, int64 Version) { return DefinitionKey(Kind, Name) + TEXT("|") + LexToString(Version); }

const FRow* Defined(const FRow& Root, const TCHAR* Kind, const FString& Name, int64& Version)
{
	if (Name.IsEmpty()) return nullptr;
	if (Version <= 0)
	{
		const FRow* Index = Find(Root, TEXT("definitions"), DefinitionKey(Kind, Name));
		if (!Index) return nullptr;
		Version = Int(*Index, TEXT("latest"));
	}
	const FRow* Row = Find(Root, TEXT("definitions"), VersionKey(Kind, Name, Version));
	return Row ? Obj(*Row, TEXT("spec")) : nullptr;
}

bool IsRetired(const FRow& Root, const TCHAR* Kind, const FString& Name)
{
	const FRow* Index = Find(Root, TEXT("definitions"), DefinitionKey(Kind, Name));
	return Index && Bool(*Index, TEXT("retired"));
}

const FRow& RenamesOf(const FRow& Root, const FString& Profile, int64 Version)
{
	static const FRow None;
	const FRow* Row = Find(Root, TEXT("definitions"), VersionKey(TEXT("profile"), Profile, Version));
	const FRow* Names = Row ? Obj(*Row, TEXT("renames")) : nullptr;
	if (Row && !Names) Names = Obj(*Row, TEXT("rename"));
	return Names ? *Names : None;
}

TSharedPtr<const FRow> Completed(FContext& C, const TCHAR* Kind, const FRow& A)
{
	const FString Name = Str(A, TEXT("use"));
	if (!A.HasField(TEXT("use"))) return MakeShared<FRow>(A);
	int64 Version = Int(A, TEXT("use_version"));
	const FRow* Index = Find(*C.Root, TEXT("definitions"), DefinitionKey(Kind, Name));
	if (!Version && Index && Bool(*Index, TEXT("retired"))) { C.Fail(TEXT("retired_definition")); return nullptr; }
	const FRow* Spec = Defined(*C.Root, Kind, Name, Version);
	if (!Spec) { C.Fail(TEXT("unknown_definition")); return nullptr; }
	auto Out = MakeShared<FRow>(*Spec);
	for (const auto& Pair : A.Values) Out->SetField(Pair.Key, Pair.Value);
	Out->SetNumberField(TEXT("use_version"), Version);
	return Out;
}

bool OnlyFields(const FRow& Row, std::initializer_list<const TCHAR*> Names)
{
	for (const auto& Pair : Row.Values)
	{
		if (FString(*Pair.Key).StartsWith(TEXT("_"))) continue;
		bool bKnown = false;
		for (const TCHAR* Name : Names) bKnown |= FString(*Pair.Key).Equals(Name, ESearchCase::CaseSensitive);
		if (!bKnown) return false;
	}
	return true;
}

static bool IsCondition(const FRow& Row, const TCHAR* Field)
{
	const FValue V = Row.TryGetField(Field);
	return !V || V->Type == EJson::Object || V->Type == EJson::Array;
}

int32 CountConditions(const FValue& Value)
{
	if (!Value) return 0;
	int32 Count = 0;
	if (Value->Type == EJson::Array) for (const FValue& Item : Value->AsArray()) Count += CountConditions(Item);
	else if (const FRow* Row = AsRow(Value))
	{
		if (Row->HasField(TEXT("when"))) return 1;
		for (const auto& Pair : Row->Values) Count += CountConditions(Pair.Value);
	}
	return Count;
}

FString BadShift(const FRow& Shift)
{
	const int64 From = Int(Shift, TEXT("from")), Until = Int(Shift, TEXT("until"), MAX_int64), Every = Int(Shift, TEXT("every"));
	const bool bValid = Id(Str(Shift, TEXT("duty"))) && OptionalIds(Shift, {TEXT("post")}) && OptionalIntegers(Shift, {TEXT("priority")}, MIN_int32, MAX_int32) &&
		OptionalIntegers(Shift, {TEXT("from"), TEXT("until")}, 0) && OptionalIntegers(Shift, {TEXT("every"), TEXT("duration")}, 1) && From < Until &&
		(!Every || (Until != MAX_int64 && Until - From <= Every)) && IsCondition(Shift, TEXT("when")) &&
		AreHours(Shift, {TEXT("from"), TEXT("until"), TEXT("every")}) && AreMinutes(Shift) &&
		OnlyFields(Shift, {TEXT("duty"), TEXT("post"), TEXT("from"), TEXT("until"), TEXT("every"), TEXT("hours"), TEXT("priority"), TEXT("when"), TEXT("duration"), TEXT("minutes")});
	return bValid ? TEXT("") : TEXT("bad_shift");
}

FString BadRoutine(const TArray<FValue>& Steps, const TArray<FValue>& Ids)
{
	if (Steps.Num() > 32 || (!Ids.IsEmpty() && Ids.Num() != Steps.Num())) return TEXT("bad_routine");
	for (const FValue& Step : Steps)
	{
		const FRow* Group = AsRow(Step);
		if (!Group || Group->Values.Num() > 32) return TEXT("bad_step");
		for (const auto& Pair : Group->Values)
		{
			const FRow* Candidate = AsRow(Pair.Value);
			if (!Id(FString(*Pair.Key)) || !Candidate || !OptionalFields(*Candidate, EJson::Boolean, {TEXT("eligible"), TEXT("again")}) ||
				!AreHours(*Candidate, {TEXT("from"), TEXT("until")}) || !AreMinutes(*Candidate) ||
				!OptionalIntegers(*Candidate, {TEXT("weight"), TEXT("chance")}, 0, 1000000) || !OptionalIntegers(*Candidate, {TEXT("from"), TEXT("until")}, 0) ||
				!OptionalIntegers(*Candidate, {TEXT("duration")}, 1) || !OptionalIds(*Candidate, {TEXT("post"), TEXT("utility")}) || !IsCondition(*Candidate, TEXT("when")) ||
				!OnlyFields(*Candidate, {TEXT("weight"), TEXT("chance"), TEXT("eligible"), TEXT("from"), TEXT("until"), TEXT("post"), TEXT("when"), TEXT("duration"), TEXT("utility"),
					TEXT("hours"), TEXT("minutes"), TEXT("again")}))
				return TEXT("bad_duty");
		}
	}
	return {};
}

FString BadOrder(const FRow& Row)
{
	if (!Row.HasField(TEXT("order"))) return {};
	if (!IdList(Row, TEXT("order")) || Arr(Row, TEXT("order")).IsEmpty()) return TEXT("bad_order");
	for (const FValue& V : Arr(Row, TEXT("order")))
	{
		const FString Name = TextOf(V);
		if (Name != TEXT("shift") && Name != TEXT("duty") && Name != TEXT("jobs") && Name != TEXT("routine")) return TEXT("bad_order");
	}
	return {};
}

bool RoutineOf(const FRow& Root, const FRow& Plan, FRoutine& Out)
{
	static const TArray<FValue> None;
	Out.Steps = Out.Ids = &None;
	const FValue Routine = Plan.TryGetField(TEXT("routine"));
	if (!Routine) return true;
	if (Routine->Type == EJson::Array)
	{
		Out.Steps = &Routine->AsArray();
		Out.Ids = &Arr(Plan, TEXT("step_ids"));
		return true;
	}
	int64 Version = Int(Plan, TEXT("routine_version"));
	const FRow* Spec = Routine->Type == EJson::String ? Defined(Root, TEXT("routine"), TextOf(Routine), Version) : nullptr;
	if (!Spec) return false;
	Out.Steps = &Arr(*Spec, TEXT("steps"));
	Out.Ids = &Arr(*Spec, TEXT("step_ids"));
	return true;
}

const FRow* ShiftOf(const FRow& Root, const FValue& Entry)
{
	const FRow* Row = AsRow(Entry);
	if (!Row || !Row->HasField(TEXT("use"))) return Row;
	int64 Version = Int(*Row, TEXT("version"));
	return Defined(Root, TEXT("shift"), Str(*Row, TEXT("use")), Version);
}

/** A field that the operation behind a description does not know would be ignored without a word. */
static FString UnknownField(FContext& C, const TCHAR* Operation, const FRow& Fields, const TCHAR* Path)
{
	auto Step = MakeShared<FRow>(Fields);
	Step->SetStringField(TEXT("do"), Operation);
	const FString Why = ESG::CheckSteps(C, TArray<FValue>{MakeShared<FJsonValueObject>(Step)}, C.Where, Path);
	// The list is only there for the check.
	C.Where.ReplaceInline(*(FString(Path) + TEXT("[0]")), Path, ESearchCase::CaseSensitive);
	return Why;
}

static FString BadReferences(FContext& C, const FString& Kind, const FRow& Spec)
{
	if (Kind == TEXT("job") || Kind == TEXT("scene"))
		if (const FString Why = UnknownField(C, Kind == TEXT("job") ? TEXT("simulation_offer") : TEXT("simulation_scene"), Spec, TEXT("spec")); !Why.IsEmpty()) return Why;
	const FRow& Root = *C.Root;
	auto Exists = [&](const TCHAR* Other, const FString& Name) { int64 Version = 0; return Defined(Root, Other, Name, Version) != nullptr; };
	if (const FRow* Plan = Obj(Spec, TEXT("schedule")))
	{
		if (Plan->HasTypedField<EJson::String>(TEXT("routine")) && !Exists(TEXT("routine"), Str(*Plan, TEXT("routine")))) return TEXT("unknown_definition");
		for (const FValue& Shift : Arr(*Plan, TEXT("shifts")))
			if (Shift->Type == EJson::String && !Exists(TEXT("shift"), TextOf(Shift))) return TEXT("unknown_definition");
		if (const FString Why = UnknownField(C, TEXT("simulation_schedule"), *Plan, TEXT("spec.schedule")); !Why.IsEmpty()) return Why;
	}
	if (const FRow* Scenes = Obj(Spec, TEXT("scenes")))
		for (const auto& Pair : Scenes->Values)
			if (const FRow* Entry = AsRow(Pair.Value); Entry && !Exists(TEXT("scene"), Str(*Entry, TEXT("use"), FString(*Pair.Key)))) return TEXT("unknown_definition");
	for (const FValue& Link : Arr(Spec, TEXT("chain")))
		if (Link->Type != EJson::String || !Exists(TEXT("scene"), TextOf(Link))) return TEXT("unknown_definition");
	return BadAuthored(C, Spec, TEXT("spec"));
}

/** Looks through authored data from the outside to the inside. */
struct FReview
{
	FContext& C;
	bool bStrict = false;

	FString Bad(const TCHAR* Reason, const FString& Place) const { C.Where = Place; return Reason; }
	bool IsUnknown(const FString& Duty) const
	{
		int64 Version = 0;
		return bStrict && !Duty.IsEmpty() && !Defined(*C.Root, TEXT("activity"), Duty, Version);
	}

	FString Look(const FValue& Value, const FString& Path) const
	{
		static const TSet<FString> Steps = {TEXT("actions"), TEXT("compensate"), TEXT("claim"), TEXT("unclaim"), TEXT("reserve"), TEXT("fallback"), TEXT("on_done"), TEXT("on_timeout"), TEXT("on_cancel")};
		static const TSet<FString> Conditions = {TEXT("when"), TEXT("ready_when"), TEXT("grant_when"), TEXT("arrive_when"), TEXT("start_when")};
		if (Value && Value->Type == EJson::Array)
		{
			const auto& Items = Value->AsArray();
			for (int32 I = 0; I < Items.Num(); ++I)
				if (const FString Why = Look(Items[I], FString::Printf(TEXT("%s[%d]"), *Path, I)); !Why.IsEmpty()) return Why;
			return {};
		}
		const FRow* Row = AsRow(Value);
		if (!Row) return {};
		for (const FString& Key : SortedKeys(*Row))
		{
			const FValue Child = Row->TryGetField(Key);
			const FString Place = Path + TEXT(".") + Key;
			FString Why;
			if (Steps.Contains(Key) && Child->Type == EJson::Array) Why = ESG::CheckSteps(C, Child->AsArray(), C.Where, Place, true);
			else if (Conditions.Contains(Key)) Why = ESG::CheckCondition(C, Child, C.Where, Place, true);
			else if (Key == TEXT("duty") && IsUnknown(TextOf(Child))) Why = Bad(TEXT("unknown_activity"), Place);
			// The alternatives of a routine are named by their duty.
			else if ((Key == TEXT("routine") || Key == TEXT("steps")) && Child->Type == EJson::Array) Why = Routine(Child->AsArray(), Place);
			else if (Key != TEXT("filter")) Why = Look(Child, Place);
			if (!Why.IsEmpty()) return Why;
		}
		return {};
	}

	FString Routine(const TArray<FValue>& Groups, const FString& Path) const
	{
		for (int32 I = 0; I < Groups.Num(); ++I)
			if (const FRow* Group = AsRow(Groups[I]))
				for (const FString& Duty : SortedKeys(*Group))
				{
					const FString Place = FString::Printf(TEXT("%s[%d].%s"), *Path, I, *Duty);
					if (IsUnknown(Duty)) return Bad(TEXT("unknown_activity"), Place);
					if (const FString Why = Look(Group->TryGetField(Duty), Place); !Why.IsEmpty()) return Why;
				}
		return {};
	}
};

FString BadAuthored(FContext& C, const FValue& Value, const FString& Path)
{
	FReview Review{C};
	// As soon as one activity is described, a duty that nobody described is a typing error.
	if (const FRow* All = Rows(*C.Root, TEXT("definitions"))) for (const auto& Pair : All->Values) Review.bStrict |= FString(*Pair.Key).StartsWith(TEXT("activity|"));
	return Review.Look(Value, Path);
}
FString BadAuthored(FContext& C, const FRow& Row, const FString& Path)
{
	auto Own = MakeShared<FRow>(Row);
	Own->RemoveField(TEXT("do"));
	return Providers::Unavailable(*Own) ? FString(TEXT("missing_provider")) : BadAuthored(C, MakeShared<FJsonValueObject>(Own), Path);
}

bool IsPace(const FRow& Plan)
{
	return !Plan.HasField(TEXT("pace")) || (Plan.HasTypedField<EJson::Number>(TEXT("pace")) && Num(Plan, TEXT("pace")) >= 0 && Num(Plan, TEXT("pace")) <= 1.e6);
}

/** Where a place lies, in whatever unit "pace" counts its steps. */
static bool IsSpot(const FRow& Spec)
{
	if (!Spec.HasField(TEXT("at"))) return true;
	const FRow* At = Obj(Spec, TEXT("at"));
	if (!At || !OnlyFields(*At, {TEXT("x"), TEXT("y"), TEXT("z")}) || !OptionalFields(*At, EJson::Number, {TEXT("x"), TEXT("y"), TEXT("z")})) return false;
	for (const auto& Pair : At->Values) if (Pair.Value->Type != EJson::Number || !(FMath::Abs(Pair.Value->AsNumber()) <= 1.e9)) return false;
	return true;
}

/** The schedule of a profile. Without this look a mistake would only show when the first agent registers. */
static FString BadPlan(const FRow& Plan)
{
	if (!AreMinutes(Plan) || (!Plan.HasField(TEXT("minutes")) && !Positive(Plan, TEXT("duration"), 0, LastTick)) || !IsPace(Plan)) return TEXT("bad_schedule");
	for (const FValue& Entry : Arr(Plan, TEXT("shifts")))
	{
		const FRow* Shift = AsRow(Entry);
		if (const FString Why = Shift ? BadShift(*Shift) : FString(); !Why.IsEmpty()) return Why;
	}
	return Plan.HasTypedField<EJson::Array>(TEXT("routine")) ? BadRoutine(Arr(Plan, TEXT("routine")), Arr(Plan, TEXT("step_ids"))) : FString();
}

static FString BadSpec(FContext& C, const FString& Kind, const FRow& Spec)
{
	if (Kind == TEXT("activity"))
		return OnlyFields(Spec, {TEXT("duration"), TEXT("minutes"), TEXT("post"), TEXT("room"), TEXT("hours"), TEXT("at"), TEXT("needs")}) && OptionalIntegers(Spec, {TEXT("duration")}, 1) &&
			OptionalIds(Spec, {TEXT("post")}) && OptionalIntegers(Spec, {TEXT("room")}, 1, MaxRoom) && AreHours(Spec) && AreMinutes(Spec) && IsSpot(Spec) ?
			BadNeeds(Spec, true) : FString(TEXT("invalid_definition"));
	if (Kind == TEXT("line"))
		return OnlyFields(Spec, {TEXT("unit"), TEXT("every"), TEXT("room"), TEXT("post"), TEXT("keep"), TEXT("fold")}) && Id(Str(Spec, TEXT("unit"))) && Positive(Spec, TEXT("every"), 0, LastTick / 1024) &&
			OptionalIntegers(Spec, {TEXT("room"), TEXT("keep")}, 1, MAX_int32) && OptionalIds(Spec, {TEXT("post")}) && OptionalFields(Spec, EJson::Boolean, {TEXT("fold")}) ?
			FString() : FString(TEXT("invalid_definition"));
	if (Kind == TEXT("routine"))
		return OnlyFields(Spec, {TEXT("steps"), TEXT("step_ids")}) && IdList(Spec, TEXT("step_ids")) && Arr(Spec, TEXT("steps")).Num() ?
			BadRoutine(Arr(Spec, TEXT("steps")), Arr(Spec, TEXT("step_ids"))) : FString(TEXT("invalid_definition"));
	if (Kind == TEXT("shift")) return BadShift(Spec);
	// "when" decides whether a step runs. An offer waits with "ready_when", a scene has conditions in its steps.
	if (Kind == TEXT("job")) return Spec.HasField(TEXT("job")) || Spec.HasField(TEXT("deadline")) || Spec.HasField(TEXT("when")) ? FString(TEXT("invalid_definition")) : BadOffer(Spec, C.Now);
	if (Kind == TEXT("slot"))
		return OnlyFields(Spec, {TEXT("capacity"), TEXT("admission"), TEXT("holders"), TEXT("roles"), TEXT("wait"), TEXT("ttl"), TEXT("priority"), TEXT("claim"), TEXT("unclaim"),
				TEXT("confirm"), TEXT("capacity_by"), TEXT("geometry"), TEXT("visible")}) &&
			OptionalIntegers(Spec, {TEXT("capacity")}, 0, MAX_int32) && OptionalIntegers(Spec, {TEXT("wait"), TEXT("ttl")}, 1, MAX_int32) && IdList(Spec, TEXT("roles")) ?
			FString() : FString(TEXT("invalid_definition"));
	if (Kind == TEXT("scene"))
	{
		if (Spec.HasField(TEXT("scene")) || Spec.HasField(TEXT("deadline")) || Spec.HasField(TEXT("when"))) return TEXT("invalid_definition");
		const FString Why = BadCast(Spec);
		return Why.IsEmpty() ? BadProgram(Spec) : Why;
	}
	if (Kind == TEXT("happening")) return BadHappening(Spec);
	if (!OnlyFields(Spec, {TEXT("role"), TEXT("skill"), TEXT("wage"), TEXT("home"), TEXT("hired"), TEXT("order"), TEXT("needs"), TEXT("schedule")}) ||
		!OptionalIds(Spec, {TEXT("role"), TEXT("home")}) || !OptionalIntegers(Spec, {TEXT("skill")}, 0, 1000) || !OptionalIntegers(Spec, {TEXT("wage")}, 0, MAX_int32) || !OptionalFields(Spec, EJson::Boolean, {TEXT("hired")}) ||
		!OptionalFields(Spec, EJson::Object, {TEXT("schedule"), TEXT("needs")})) return TEXT("invalid_definition");
	FString Why = BadOrder(Spec);
	if (const FRow* Plan = Obj(Spec, TEXT("schedule")); Plan && Why.IsEmpty()) Why = BadPlan(*Plan);
	return Why.IsEmpty() ? BadNeeds(Spec, false) : Why;
}

/** Every version that a live record is still bound to. */
static TSet<FString> BoundVersions(const FRow& Root)
{
	TSet<FString> Out;
	Each(Rows(Root, TEXT("agents")), [&](const FString&, const FRow& W) { Out.Add(VersionKey(TEXT("profile"), Str(W, TEXT("profile")), Int(W, TEXT("version"), 1))); });
	Each(Rows(Root, TEXT("wakes")), [&](const FString&, const FRow& W)
	{
		Out.Add(VersionKey(TEXT("routine"), Str(W, TEXT("routine")), Int(W, TEXT("routine_version"))));
		for (const FValue& V : Arr(W, TEXT("shifts")))
			if (const FRow* Shift = AsRow(V)) Out.Add(VersionKey(TEXT("shift"), Str(*Shift, TEXT("use")), Int(*Shift, TEXT("version"))));
	});
	for (const auto& Used : {MakeTuple(TEXT("scenes"), TEXT("scene")), MakeTuple(TEXT("happenings"), TEXT("happening")), MakeTuple(TEXT("production"), TEXT("line"))})
		Each(Rows(Root, Used.Get<0>()), [&](const FString&, const FRow& R) { Out.Add(VersionKey(Used.Get<1>(), Str(R, TEXT("use")), Int(R, TEXT("use_version")))); });
	return Out;
}

/** Somebody does this duty, or a definition that is still there names this one. */
static bool IsNamed(const FRow& Root, const FString& Kind, const FString& Name)
{
	bool bFound = false;
	const bool bActivity = Kind == TEXT("activity");
	if (bActivity) Each(Rows(Root, TEXT("agents")), [&](const FString&, const FRow& W) { bFound |= Str(W, TEXT("duty")) == Name; });
	if (bActivity) Each(Rows(Root, TEXT("jobs")), [&](const FString&, const FRow& J) { bFound |= Str(J, TEXT("duty")) == Name; });
	const FString Quoted = TEXT("\"") + Name + TEXT("\"");
	// The heads have no spec. A duty, a routine, a shift and a scene are named by their ID as a text or as a key.
	const auto Look = [&](const FString& Key, const FRow& Row)
	{
		const FRow* Spec = Obj(Row, TEXT("spec"));
		bFound |= Spec && !Key.StartsWith(DefinitionKey(Kind, Name) + TEXT("|"), ESearchCase::CaseSensitive) && Json(*Spec).Contains(Quoted, ESearchCase::CaseSensitive);
	};
	if (!bFound) Each(Rows(Root, TEXT("definitions")), Look);
	if (!bFound && (bActivity || Kind == TEXT("shift") || Kind == TEXT("routine")))
		Each(Rows(Root, TEXT("wakes")), [&](const FString&, const FRow& Plan) { bFound |= Json(Plan).Contains(Quoted, ESearchCase::CaseSensitive); });
	return bFound;
}

static bool Define(FContext& C, const FRow& A)
{
	const FString Kind = Str(A, TEXT("kind")), Name = Str(A, TEXT("id")), Key = DefinitionKey(Kind, Name);
	const int64 Version = Positive(A, TEXT("version"), 1);
	const FRow* Index = Find(*C.Root, TEXT("definitions"), Key);
	const FRow* Spec = Obj(A, TEXT("spec"));
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!Id(Name) || !Version || !OptionalFields(A, EJson::Object, {TEXT("spec"), TEXT("rename")}) || !OptionalFields(A, EJson::Boolean, {TEXT("retired")})) return C.Fail(TEXT("invalid_definition"));
	if (Bool(A, TEXT("remove")))
	{
		// What nobody needs any more leaves the save. What somebody is bound to is only retired.
		if (Spec || A.HasField(TEXT("retired"))) return C.Fail(TEXT("invalid_definition"));
		if (!Index) return C.Fail(TEXT("unknown_definition"));
		const FString Prefix = Key + TEXT("|");
		bool bBound = false;
		for (const FString& Used : BoundVersions(*C.Root)) bBound |= Used.StartsWith(Prefix, ESearchCase::CaseSensitive);
		bBound = bBound || IsNamed(*C.Root, Kind, Name);
		C.Output->SetNumberField(TEXT("version"), Int(*Index, TEXT("latest")));
		C.Output->SetBoolField(TEXT("changed"), true);
		if (bBound) { Edit(C, TEXT("definitions"), Key).SetBoolField(TEXT("retired"), true); return true; }
		FRow& All = Table(C, TEXT("definitions"));
		for (const FString& Old : SortedKeys(All)) if (Old == Key || Old.StartsWith(Prefix, ESearchCase::CaseSensitive)) All.RemoveField(Old);
		return true;
	}
	if (!Spec)
	{
		// Nobody can begin with a retired definition. What is bound to it goes on.
		if (!Index || !A.HasField(TEXT("retired"))) return C.Fail(TEXT("unknown_definition"));
		Edit(C, TEXT("definitions"), Key).SetBoolField(TEXT("retired"), Bool(A, TEXT("retired")));
		C.Output->SetNumberField(TEXT("version"), Int(*Index, TEXT("latest")));
		C.Output->SetBoolField(TEXT("changed"), true);
		return true;
	}
	const int64 Latest = Index ? Int(*Index, TEXT("latest")) : 0;
	auto Row = MakeShared<FRow>();
	Row->SetObjectField(TEXT("spec"), Clone(*Spec));
	if (const FRow* Rename = Obj(A, TEXT("rename"))) Row->SetObjectField(TEXT("rename"), Clone(*Rename));
	// A host installs its definitions at every start. The same content under the same number is no change.
	if (const FRow* Same = Find(*C.Root, TEXT("definitions"), VersionKey(Kind, Name, Version)))
	{
		auto Given = Clone(*Same);
		Given->RemoveField(TEXT("renames"));
		if (!Json(*Given).Equals(Json(*Row), ESearchCase::CaseSensitive)) return C.Fail(TEXT("definition_changed"));
		C.Output->SetNumberField(TEXT("version"), Latest);
		C.Output->SetBoolField(TEXT("changed"), false);
		return true;
	}
	if (Version <= Latest) return C.Fail(TEXT("old_definition"));
	if (CountConditions(MakeShared<FJsonValueObject>(Row)) > MaxConditions) return C.Fail(TEXT("too_many_conditions"));
	if (const FString Why = BadSpec(C, Kind, *Spec); !Why.IsEmpty()) return C.Fail(Why);
	if (const FString Why = BadReferences(C, Kind, *Spec); !Why.IsEmpty()) return C.Fail(Why);
	// Somebody who slept through several versions needs all of their renames, and the versions between are gone by then.
	if (const FRow& Before = RenamesOf(*C.Root, Name, Latest); Kind == TEXT("profile") && Before.Values.Num())
	{
		const FRow None;
		const FRow& Now = Obj(A, TEXT("rename")) ? *Obj(A, TEXT("rename")) : None;
		auto Every = Clone(Now);
		for (const auto& Pair : Before.Values)
			if (const FString To = Str(Before, FString(*Pair.Key)); !Every->HasField(FString(*Pair.Key))) Every->SetStringField(FString(*Pair.Key), Str(Now, To, To));
		Row->SetObjectField(TEXT("renames"), Every);
	}
	const auto Bound = BoundVersions(*C.Root);
	FRow& All = Table(C, TEXT("definitions"));
	for (const FString& Old : SortedKeys(All))
		if (Old.StartsWith(Key + TEXT("|"), ESearchCase::CaseSensitive) && !Bound.Contains(Old)) All.RemoveField(Old);
	All.SetObjectField(VersionKey(Kind, Name, Version), Row);
	auto Head = MakeShared<FRow>();
	Head->SetStringField(TEXT("kind"), Kind);
	Head->SetStringField(TEXT("id"), Name);
	Head->SetNumberField(TEXT("latest"), Version);
	All.SetObjectField(Key, Head);
	C.Output->SetNumberField(TEXT("version"), Version);
	C.Output->SetBoolField(TEXT("changed"), true);
	return true;
}

static bool ReadDefinition(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	const FString Kind = Str(A, TEXT("kind")), Name = Str(A, TEXT("id"));
	int64 Version = Int(A, TEXT("version"));
	const FRow* Spec = Defined(*C.Root, *Kind, Name, Version);
	if (!Spec) return C.Fail(TEXT("unknown_definition"));
	const FRow* Index = Find(*C.Root, TEXT("definitions"), DefinitionKey(Kind, Name));
	C.Output->SetNumberField(TEXT("value"), Version);
	C.Output->SetNumberField(TEXT("latest"), Index ? Int(*Index, TEXT("latest")) : Version);
	C.Output->SetBoolField(TEXT("retired"), Index && Bool(*Index, TEXT("retired")));
	C.Output->SetObjectField(TEXT("spec"), Clone(*Spec));
	return true;
}

bool RegisterDefinitions()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_define"), &ESG::Simulation::Define, TEXT("host kind:profile|activity|routine|shift|job|slot|scene|happening|line id:id version:count? spec:object? rename:object? retired:bool? remove:bool? > version:int changed:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_definition"), &ESG::Simulation::ReadDefinition, TEXT("host ask kind:profile|activity|routine|shift|job|slot|scene|happening|line id:id version:count? > value:int latest:int retired:bool spec:object"));
	return true;
}
}
