// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGValidation.h"
#include "ESGAttributeSelectors.h"

namespace ESG::Attributes
{
	static TMap<FString,FSelect>& Selectors()
	{
		static TMap<FString,FSelect> Table;
		return Table;
	}
	static FString SelectorKey(const FString& Name, int32 Version) { return Name + TEXT("/") + LexToString(Version); }
	bool RegisterSelector(const FString& Name, int32 Version, FSelect Function)
	{
		const FString Key = SelectorKey(Name, Version);
		if (!Id(Name) || Name == TEXT("all") || Name == TEXT("strongest") || Name == TEXT("strongest_malus") ||
			Version < 1 || !Function || Selectors().Contains(Key)) return false;
		Selectors().Add(Key, Function);
		return true;
	}
	void UnregisterSelector(const FString& Name, int32 Version, FSelect Function)
	{
		const FString Key = SelectorKey(Name, Version);
		if (Selectors().FindRef(Key) == Function) Selectors().Remove(Key);
	}
	static FSelect Selection(const FJsonObject& D)
	{
		return Selectors().FindRef(SelectorKey(Str(D, TEXT("selector")), Int(D, TEXT("selector_version"))));
	}
}

namespace ESGAttributes
{
using namespace ESG;
bool DefineRelation(FESGContext& C, const FJsonObject& A);
bool Relation(FESGContext& C, const FJsonObject& A);
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;
static bool Safe(double X) { return FMath::IsFinite(X) && FMath::Abs(X) <= 1.e100; }
static double Round(const FJsonObject& D, double X)
{
	if (Bool(D, TEXT("whole"))) return FMath::RoundHalfFromZero(X);
	const double Scale = Num(D, TEXT("scale"));
	return Scale > 0 ? FMath::RoundHalfFromZero(X * Scale) / Scale : X;
}
static bool Pool(const FJsonObject& D) { return Str(D, TEXT("kind")) == TEXT("pool"); }
static double MinValue(const FJsonObject& D) { return Num(D, TEXT("minimum"), Pool(D) ? 0.0 : -1.e100); }
// JSON numbers and SQLite reals round-trip integers through 2^53-1. Test the
// reverse conversion as well: a larger scaled amount may lose one payment unit.
static bool PaymentUnits(double Amount, int64 Scale, int64& Out)
{
	const double Rounded = FMath::RoundHalfFromZero(Amount * Scale);
	if (!FMath::IsFinite(Rounded) || FMath::Abs(Rounded) > 9007199254740991.) return false;
	Out = static_cast<int64>(Rounded);
	return static_cast<double>(Out) / Scale == Amount;
}
static double Share(const FJsonObject& D)
{
	const double Span = Num(D, TEXT("limit")) - MinValue(D);
	return Span > 0 ? (Num(D, TEXT("amount")) - MinValue(D)) / Span : 0;
}

using FTerm = ESG::Attributes::FPart;

static bool BuiltIn(const FString& Name)
{
	return Name == TEXT("all") || Name == TEXT("strongest") || Name == TEXT("strongest_malus");
}
static bool Fold(FJsonObject& D, const FString& Name, const FJsonObject& Sources, double& Result)
{
	TArray<FTerm> Terms;
	for (const auto& Source : Sources.Values)
	{
		const auto& Set = *Source.Value->AsObject();
		FString Kind, ID;
		Source.Key.Split(TEXT("/"), &Kind, &ID);
		for (const auto& Part : Arr(Set, TEXT("parts")))
		{
			const auto& P = *Part->AsObject();
			if (Str(P, TEXT("attribute")) != Name) continue;
			Terms.Add(FTerm{Int(P, TEXT("layer")), Int(Set, TEXT("sequence")), Str(P, TEXT("key")), Str(P, TEXT("op")), Kind, ID, Num(P, TEXT("amount"))});
		}
	}
	Terms.Sort([](const FTerm& A, const FTerm& B)
	{
		if (A.Layer != B.Layer) return A.Layer < B.Layer;
		if (A.Sequence != B.Sequence) return A.Sequence < B.Sequence;
		if (A.Key != B.Key) return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
		if (A.Kind != B.Kind) return A.Kind.Compare(B.Kind, ESearchCase::CaseSensitive) < 0;
		return A.Source.Compare(B.Source, ESearchCase::CaseSensitive) < 0;
	});

	// Retain an affine map for inverse queries. Replay it through Fold before quoting a delta.
	double Factor = 1;
	FList Trace, Layers;
	const FString Policy = Str(D, TEXT("selector"), TEXT("all"));
	const auto Custom = ESG::Attributes::Selection(D);
	if (!BuiltIn(Policy) && !Custom) return false;
	for (int32 I = 0; I < Terms.Num();)
	{
		int32 End = I + 1;
		while (End < Terms.Num() && Terms[End].Layer == Terms[I].Layer) ++End;
		TMap<FString, int32> Best;
		auto Bucket = [&](const FTerm& T)
		{
			if (Custom || T.Op == TEXT("set") || Policy == TEXT("all") || (Policy == TEXT("strongest_malus") && T.Strength() >= 0)) return FString();
			return T.Op + (T.Strength() < 0 ? TEXT("-") : TEXT("+"));
		};
		for (int32 J = I; J < End; ++J)
		{
			const FString Key = Bucket(Terms[J]);
			const int32* Old = Best.Find(Key);
			if (!Key.IsEmpty() && (!Old || FMath::Abs(Terms[*Old].Strength()) < FMath::Abs(Terms[J].Strength()))) Best.Add(Key, J);
		}
		TSet<int32> Kept;
		if (Custom)
		{
			for (const auto* Op : {TEXT("add"),TEXT("percent"),TEXT("percent_less"),TEXT("multiply"),TEXT("divide"),TEXT("add_last")})
			{
				TArray<FTerm> Group;
				TArray<int32> Index, Picks;
				for (int32 J = I; J < End; ++J)
					if (Terms[J].Op == Op) { Group.Add(Terms[J]); Index.Add(J); }
				if (Group.IsEmpty()) continue;
				if (!Custom(Group, Picks)) return false;
				for (int32 Pick : Picks)
				{
					if (!Index.IsValidIndex(Pick) || Kept.Contains(Index[Pick])) return false;
					Kept.Add(Index[Pick]);
				}
			}
		}
		int32 WinningSet = INDEX_NONE;
		for (int32 J = I; J < End; ++J) if (Terms[J].Op == TEXT("set")) WinningSet = J;
		auto Subtotal = MakeShared<FJsonObject>();
		Subtotal->SetNumberField(TEXT("layer"), Terms[I].Layer);
		Subtotal->SetNumberField(TEXT("before"), Result);
		double Add = 0, Percent = 0, Less = 0, Last = 0;
		const FTerm* Override = nullptr;
		TArray<const FTerm*> Products;
		for (int32 J = I; J < End; ++J)
		{
			const auto& Term = Terms[J];
			const int32* Winner = Best.Find(Bucket(Term));
			auto Record = MakeShared<FJsonObject>();
			Record->SetStringField(TEXT("key"), Term.Key);
			Record->SetNumberField(TEXT("sequence"), Term.Sequence);
			const bool Accepted = Term.Op == TEXT("set") ? J == WinningSet : Custom ? Kept.Contains(J) : (!Winner || *Winner == J);
			Record->SetBoolField(TEXT("accepted"), Accepted);
			Record->SetStringField(TEXT("source"), Term.Source);
			Record->SetStringField(TEXT("kind"), Term.Kind);
			Record->SetStringField(TEXT("op"), Term.Op);
			Record->SetNumberField(TEXT("amount"), Term.Value);
			Record->SetNumberField(TEXT("layer"), Term.Layer);
			if (!Accepted) Record->SetStringField(TEXT("reason"), Term.Op == TEXT("set") ? TEXT("overridden") : TEXT("selection"));
			Trace.Add(MakeShared<FJsonValueObject>(Record));
			if (!Accepted) continue;
			if (Term.Op == TEXT("add")) Add += Term.Value;
			else if (Term.Op == TEXT("percent")) Percent += Term.Value;
			else if (Term.Op == TEXT("percent_less")) Less += Term.Value;
			else if (Term.Op == TEXT("add_last")) Last += Term.Value;
			else if (Term.Op == TEXT("set")) Override = &Term;
			else Products.Add(&Term);
			if (!Safe(Add) || !Safe(Percent) || !Safe(Less) || !Safe(Last)) return false;
		}
		if (1 + Less <= 1.e-9 || !Safe(Result + Add) || !Safe((Result + Add) * (1 + Percent))) return false;
		Subtotal->SetNumberField(TEXT("added"), Result + Add);
		Result = (Result + Add) * (1 + Percent) / (1 + Less);
		Subtotal->SetNumberField(TEXT("percent"), Result);
		Factor *= (1 + Percent) / (1 + Less);
		if (!Safe(Result) || !Safe(Factor)) return false;
		for (const FTerm* T : Products)
		{
			Result = T->Op == TEXT("divide") ? Result / T->Value : Result * T->Value;
			Factor = T->Op == TEXT("divide") ? Factor / T->Value : Factor * T->Value;
			if (!Safe(Result) || !Safe(Factor)) return false;
		}
		Subtotal->SetNumberField(TEXT("product"), Result);
		Result += Last;
		Subtotal->SetNumberField(TEXT("last"), Result);
		if (!Safe(Result)) return false;
		if (Override) { Factor = 0; Result = Override->Value; Subtotal->SetStringField(TEXT("override"), Override->Key); }
		Subtotal->SetNumberField(TEXT("after"), Result);
		Layers.Add(MakeShared<FJsonValueObject>(Subtotal));
		I = End;
	}
	D.SetArrayField(TEXT("terms"), Trace);
	D.SetArrayField(TEXT("layers"), Layers);
	D.SetNumberField(TEXT("factor"), Factor);
	D.SetNumberField(TEXT("raw"), Result);
	return Safe(Result) && Safe(Factor);
}

static bool ValidFormula(const FJsonObject& F)
{
	const auto Read = Str(F, TEXT("read"), TEXT("final"));
	const auto Timing = Str(F, TEXT("timing"), TEXT("live"));
	if (!Id(Str(F, TEXT("attribute"))) || !OptionalIds(F, {TEXT("read"),TEXT("timing")}) ||
		!OptionalFields(F, EJson::Number, {TEXT("times"),TEXT("plus")}) || !OptionalFields(F, EJson::Boolean, {TEXT("share")}) ||
		(Read != TEXT("final") && Read != TEXT("base") && Read != TEXT("earned") && Read != TEXT("bonus") && Read != TEXT("share")) ||
		(F.HasField(TEXT("read")) && F.HasField(TEXT("share"))) || (Timing != TEXT("live") && Timing != TEXT("snapshot")) ||
		!Safe(Num(F, TEXT("times"))) || !Safe(Num(F, TEXT("plus")))) return false;
	if (!F.HasField(TEXT("curve"))) return true;
	const auto& Points = Arr(F, TEXT("curve"));
	if (Points.Num() < 2 || Points.Num() > 64) return false;
	double Last = -1.e101;
	for (const auto& V : Points)
	{
		if (V->Type != EJson::Object) return false;
		const auto& P = *V->AsObject();
		const double At = Num(P, TEXT("at"), 1.e101);
		if (!Safe(At) || !Safe(Num(P, TEXT("value"), 1.e101)) || At <= Last) return false;
		Last = At;
	}
	return true;
}

static double Sample(const FJsonObject& F, double Input)
{
	const auto& Points = Arr(F, TEXT("curve"));
	if (Points.IsEmpty()) return Input;
	const FJsonObject* Previous = Points[0]->AsObject().Get();
	if (Input <= Num(*Previous, TEXT("at"))) return Num(*Previous, TEXT("value"));
	for (int32 I = 1; I < Points.Num(); ++I)
	{
		const auto& P = *Points[I]->AsObject();
		const double Left = Num(*Previous, TEXT("at")), Right = Num(P, TEXT("at"));
		if (Input <= Right) return FMath::Lerp(Num(*Previous, TEXT("value")), Num(P, TEXT("value")), (Input - Left) / (Right - Left));
		Previous = &P;
	}
	return Num(*Previous, TEXT("value"));
}

// A changed pool only wakes its live readers and their descendants. Older saves
// acquire this index lazily on their first settlement.
static bool Resolve(FESGContext& C, FJsonObject& Owner, bool Initial, TSet<FString>* Dirty = nullptr)
{
	auto& Fields = Ensure(Owner, TEXT("attributes"));
	auto& Sources = Ensure(Owner, TEXT("sources"));
	if (!Obj(Owner, TEXT("readers")))
	{
		auto& Readers = Ensure(Owner, TEXT("readers"));
		for (const auto& Field : Fields.Values)
		{
			const auto& D = *Field.Value->AsObject();
			const auto* Formula = Obj(D, TEXT("formula"));
			const auto Input = Formula && Str(*Formula, TEXT("timing")) != TEXT("snapshot") ? Str(*Formula, TEXT("attribute")) : Str(D, TEXT("cap_id"));
			if (!Input.IsEmpty()) Ensure(Readers, Input).SetBoolField(Field.Key, true);
		}
	}
	if (Dirty)
	{
		auto Pending = Dirty->Array();
		const auto& Readers = Ensure(Owner, TEXT("readers"));
		for (int32 I = 0; I < Pending.Num(); ++I)
			if (const auto* Dependents = Obj(Readers, Pending[I]))
				for (const auto& V : Dependents->Values)
					if (!Dirty->Contains(V.Key)) { Dirty->Add(V.Key); Pending.Add(V.Key); }
	}
	TSet<FString> Busy, Done;
	TFunction<bool(const FString&)> Visit = [&](const FString& Key)
	{
		if (Done.Contains(Key) || (Dirty && !Dirty->Contains(Key))) return true;
		if (!Obj(Fields, Key) || Busy.Num() >= 32 || Busy.Contains(Key)) return C.Fail(TEXT("bad_dependency"));
		Busy.Add(Key);
		auto& D = Ensure(Fields, Key);
		const double Low = MinValue(D);
		const FString Cap = Str(D, TEXT("cap_id"));
		double Limit = Num(D, TEXT("maximum"), 1.e100);
		if (D.HasField(TEXT("maximum")) && !Safe(Limit)) return C.Fail(TEXT("invalid_cap"));
		if (!Cap.IsEmpty())
		{
			if (!Visit(Cap)) return false;
			const auto& Capacity = Ensure(Fields, Cap);
			if (!Pool(D) || Pool(Capacity) || Str(Capacity, TEXT("writer")) != TEXT("open") ||
				(Bool(D, TEXT("whole")) && !Bool(Capacity, TEXT("whole"))) || Str(Capacity, TEXT("unit")) != Str(D, TEXT("unit"))) return C.Fail(TEXT("invalid_cap"));
			Limit = FMath::Min(Limit, Num(Capacity, TEXT("amount")));
		}
		if (Limit < Low || ((Bool(D, TEXT("whole")) || D.HasField(TEXT("scale"))) && (Low != Round(D, Low) || Limit != Round(D, Limit)))) return C.Fail(TEXT("invalid_bounds"));
		double Result = Num(D, TEXT("base"));
		if (Pool(D))
		{
			Result = Num(D, TEXT("amount"), Limit);
			if (Initial && ((!D.HasField(TEXT("amount")) && Cap.IsEmpty()) || Result > Limit || Result < Low || Result != Round(D, Result))) return C.Fail(TEXT("invalid_initial"));
			if (!Initial && Num(D, TEXT("limit")) != Limit && Str(D, TEXT("when_cap_changes")) == TEXT("keep_share"))
				Result = Low + Share(D) * (Limit - Low);
		}
		else
		{
			if (const auto* Formula = Obj(D, TEXT("formula")))
			{
				const FString Input = Str(*Formula, TEXT("attribute"));
				const bool Snapshot = Str(*Formula, TEXT("timing")) == TEXT("snapshot");
				double X = Num(D, TEXT("captured"));
				if (!Snapshot || !D.HasField(TEXT("captured")))
				{
					if (!Visit(Input)) return false;
					const auto& Source = Ensure(Fields, Input);
					const auto Mode = Str(*Formula, TEXT("read"), Bool(*Formula, TEXT("share")) ? TEXT("share") : TEXT("final"));
					if (Mode == TEXT("share") && !Source.HasField(TEXT("cap_id")) && !Source.HasField(TEXT("maximum"))) return C.Fail(TEXT("missing_bound"));
					if (Pool(Source) && Mode != TEXT("share") && Mode != TEXT("final")) return C.Fail(TEXT("invalid_formula"));
					const bool Available = Bool(Source, TEXT("available"), true);
					D.SetBoolField(TEXT("available"), Available);
					X = Mode == TEXT("share") ? Share(Source) : Mode == TEXT("base") ? Num(Source, TEXT("base")) :
						Mode == TEXT("earned") ? Num(Source, TEXT("base")) - Num(Source, TEXT("initial")) :
						Mode == TEXT("bonus") ? Num(Source, TEXT("amount")) - Num(Source, TEXT("base")) : Num(Source, TEXT("amount"));
					if (Snapshot && Available) D.SetNumberField(TEXT("captured"), X);
					D.SetNumberField(TEXT("dependency_revision"), Int(Source, TEXT("changes")));
				}
				if (!Safe(X)) return C.Fail(TEXT("invalid_magnitude"));
				const double Product = Sample(*Formula, X) * Num(*Formula, TEXT("times"), 1);
				if (!Safe(Product)) return C.Fail(TEXT("invalid_magnitude"));
				Result = Product + Num(*Formula, TEXT("plus"));
				D.SetNumberField(TEXT("base"), Result);
			}
			if (!Safe(Result) || !Fold(D, Key, Sources, Result)) return C.Fail(TEXT("invalid_magnitude"));
		}
		if (!Safe(Result)) return C.Fail(TEXT("invalid_magnitude"));
		D.SetNumberField(TEXT("limit"), Limit);
		D.SetNumberField(TEXT("rounded"), Round(D, Result));
		D.SetNumberField(TEXT("changes"), Int(D, TEXT("changes")) + 1);
		D.SetNumberField(TEXT("amount"), FMath::Clamp(Round(D, Result), Low, Limit));
		if (Pool(D) && (Bool(D,TEXT("whole")) || D.HasField(TEXT("scale"))))
		{
			int64 Units = 0;
			if (!PaymentUnits(Num(D,TEXT("amount")),Int(D,TEXT("scale"),1),Units)) return C.Fail(TEXT("invalid_balance"));
			D.SetNumberField(TEXT("units"),Units);
		}
		else D.RemoveField(TEXT("units"));
		if (D.HasField(TEXT("maximum")) || D.HasField(TEXT("cap_id"))) D.SetNumberField(TEXT("share"), Share(D));
		else D.RemoveField(TEXT("share"));
		Busy.Remove(Key);
		Done.Add(Key);
		return true;
	};
	if (Dirty)
	{
		for (const auto& Key : *Dirty) if (!Visit(Key)) return false;
	}
	else for (const auto& Field : Fields.Values) if (!Visit(Field.Key)) return false;
	Owner.SetNumberField(TEXT("changes"), Int(Owner, TEXT("changes")) + 1);
	return true;
}

bool ResolveUpgrade(FESGContext& C, FJsonObject& Owner)
{
	return Resolve(C,Owner,false);
}

static FJsonObject* FindOwner(FESGContext& C, const FJsonObject& A)
{
	auto& Owners = Ensure(C.State(TEXT("attributes")), TEXT("owners"));
	const FString ID = Str(A, TEXT("owner"));
	if (!Obj(Owners, ID)) { C.Fail(TEXT("owner_missing")); return nullptr; }
	auto& O = Ensure(Owners, ID);
	if (O.HasField(TEXT("quarantine"))) { C.Fail(TEXT("missing_set")); return nullptr; }
	if (A.HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) != Int(O, TEXT("generation")))
	{ C.Fail(TEXT("stale_owner")); return nullptr; }
	if (A.HasField(TEXT("owner_revision")) && Int(A, TEXT("owner_revision"), -1) != Int(O, TEXT("changes")))
	{ C.Fail(TEXT("stale_attribute")); return nullptr; }
	return &O;
}

static bool Add(FESGContext& C, const FJsonObject& A)
{
	const FString ID = Str(A, TEXT("owner"));
	auto& State = C.State(TEXT("attributes"));
	auto& Owners = Ensure(State, TEXT("owners"));
	const auto* Schema = Obj(A, TEXT("attributes"));
	if (!Id(ID) || Owners.HasField(ID) || !Schema || !Schema->Values.Num() || Schema->Values.Num() > 512) return C.Fail(TEXT("invalid_owner"));
	auto O = MakeShared<FJsonObject>();
	auto Fields = Clone(*Schema);
	O->SetObjectField(TEXT("attributes"), Fields);
	O->SetNumberField(TEXT("generation"), Int(State, TEXT("serial")) + 1);
	for (const auto& Pair : Fields->Values)
	{
		if (!Id(Pair.Key) || Pair.Value->Type != EJson::Object) return C.Fail(TEXT("invalid_attribute"));
		auto& D = *Pair.Value->AsObject();
		if (!OptionalIds(D, {TEXT("kind"), TEXT("writer"), TEXT("unit"), TEXT("provider"), TEXT("when_cap_changes"), TEXT("selector"), TEXT("absorbed_by"), TEXT("cap_id")})
			|| !OptionalFields(D, EJson::Number, {TEXT("amount"), TEXT("minimum"), TEXT("maximum")})
			|| !OptionalFields(D, EJson::Boolean, {TEXT("whole")}) || !OptionalFields(D, EJson::Object, {TEXT("formula")})
			|| !OptionalFields(D, EJson::Boolean, {TEXT("modifiers")}) || !OptionalIntegers(D, {TEXT("revision")}, 0)
			|| (!Pool(D) && Str(D, TEXT("kind"), TEXT("value")) != TEXT("value"))
			|| (Pool(D) && D.HasField(TEXT("formula"))) || (Bool(D, TEXT("whole")) && Int(D, TEXT("scale"), 1) > 1)
			|| (D.HasField(TEXT("when_cap_changes")) && Str(D, TEXT("when_cap_changes")) != TEXT("keep_share") && Str(D, TEXT("when_cap_changes")) != TEXT("keep_amount"))
			|| (D.HasField(TEXT("minimum")) && !Safe(Num(D, TEXT("minimum")))) || (D.HasField(TEXT("maximum")) && !Safe(Num(D, TEXT("maximum")))))
			return C.Fail(TEXT("invalid_definition"));
		if (const auto* Formula = Obj(D, TEXT("formula")))
			if (!ValidFormula(*Formula)) return C.Fail(TEXT("invalid_formula"));
		const FString Writer = Str(D, TEXT("writer"), Pool(D) ? TEXT("resource") : TEXT("open"));
		const FString Selector = Str(D, TEXT("selector"), TEXT("all"));
		if ((Pool(D) && Writer != TEXT("resource")) || (!Pool(D) && Writer != TEXT("open") && Writer != TEXT("domain_owned") && Writer != TEXT("external"))
			|| ((Writer == TEXT("domain_owned") || Writer == TEXT("external")) && (!Id(Str(D, TEXT("provider"))) || Str(D, TEXT("provider")) == TEXT("rules") || Str(D, TEXT("provider")) == TEXT("attributes") || D.HasField(TEXT("formula"))))
			|| !OptionalIntegers(D, {TEXT("selector_version")}, 1, MAX_int32) || (!BuiltIn(Selector) && !ESG::Attributes::Selection(D))
			|| Int(D, TEXT("scale"), D.HasField(TEXT("scale")) ? 0 : 1) < 1 || Int(D, TEXT("scale")) > 1000000
			|| (D.HasField(TEXT("amount")) && !D.HasTypedField<EJson::Number>(TEXT("amount")))) return C.Fail(TEXT("invalid_definition"));
		D.RemoveField(TEXT("captured"));
		D.RemoveField(TEXT("binding"));
		D.RemoveField(TEXT("dependency_revision"));
		D.SetNumberField(TEXT("changes"), 0);
		D.SetBoolField(TEXT("available"), Writer != TEXT("external") || D.HasField(TEXT("amount")));
		if (Writer == TEXT("external")) D.SetNumberField(TEXT("binding"), 1);
		D.SetStringField(TEXT("writer"), Writer);
		D.SetNumberField(TEXT("base"), Num(D, TEXT("amount")));
		D.SetNumberField(TEXT("initial"), Num(D, TEXT("amount")));
		FString Link = Pair.Key;
		TSet<FString> Shields;
		while (const auto* Next = Obj(*Fields, Link))
		{
			if (Shields.Contains(Link) || Shields.Num() > 8 || (!Shields.IsEmpty() && (!Pool(*Next) || !Pool(D)
				|| Bool(*Next, TEXT("whole")) != Bool(D, TEXT("whole")) || Str(*Next, TEXT("unit")) != Str(D, TEXT("unit")) || Int(*Next, TEXT("scale")) != Int(D, TEXT("scale")))))
				return C.Fail(TEXT("bad_shield"));
			Shields.Add(Link);
			Link = Str(*Next, TEXT("absorbed_by"));
		}
	}
	if (!Resolve(C, *O, true)) return false;
	Owners.SetObjectField(ID, O);
	State.SetNumberField(TEXT("serial"), Int(*O, TEXT("generation")));
	C.Output->SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	return true;
}
static bool Remove(FESGContext& C, const FJsonObject& A)
{
	if (!FindOwner(C, A)) return false;
	if (const auto* Effects = Obj(*C.Root, TEXT("effects")))
		if (const auto* Live = Obj(*Effects, TEXT("live")))
			for (const auto& E : Live->Values)
				if (Str(*E.Value->AsObject(), TEXT("owner")) == Str(A, TEXT("owner"))) return C.Fail(TEXT("active_effects"));
	Ensure(C.State(TEXT("attributes")), TEXT("owners")).RemoveField(Str(A, TEXT("owner")));
	return true;
}

static bool Read(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	const FString Name = Str(A, TEXT("attribute"));
	auto* View = O;
	TSharedPtr<FJsonObject> Filtered;
	if (A.HasField(TEXT("include_sources")) || A.HasField(TEXT("exclude_sources")) || A.HasField(TEXT("source_kind")))
	{
		if (!IdList(A, TEXT("include_sources")) || !IdList(A, TEXT("exclude_sources")) || !OptionalIds(A, {TEXT("source_kind")}))
			return C.Fail(TEXT("invalid_filter"));
		Filtered = Clone(*O);
		View = Filtered.Get();
		auto& Sources = Ensure(*View, TEXT("sources"));
		for (auto It = Sources.Values.CreateIterator(); It; ++It)
		{
			FString Kind, Source;
			It.Key().Split(TEXT("/"), &Kind, &Source);
			auto Listed = [&](const FString& Field)
			{
				return Arr(A, Field).ContainsByPredicate([&](const auto& V){ return V->AsString() == Source; });
			};
			if ((A.HasField(TEXT("include_sources")) && !Listed(TEXT("include_sources"))) || Listed(TEXT("exclude_sources"))
				|| (A.HasField(TEXT("source_kind")) && Str(A, TEXT("source_kind")) != Kind)) It.RemoveCurrent();
		}
		if (!Resolve(C, *View, false)) return false;
	}
	const auto* D = Obj(Ensure(*View, TEXT("attributes")), Name);
	if (!D) return C.Fail(TEXT("unheld"));
	if (!Bool(*D, TEXT("available"), true)) return C.Fail(TEXT("provider_unavailable"));
	C.Output = Clone(*D);
	auto& Out = *C.Output;
	Out.SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	Out.SetNumberField(TEXT("owner_revision"), Int(*O, TEXT("changes")));
	Out.SetNumberField(TEXT("earned"), Num(*D, TEXT("base")) - Num(*D, TEXT("initial")));
	if (!D->HasField(TEXT("maximum")) && !D->HasField(TEXT("cap_id"))) Out.RemoveField(TEXT("share"));
	if (C.Operation != TEXT("attribute_reach") && C.Operation != TEXT("attribute_reach_why")) return true;

	const bool Why = C.Operation == TEXT("attribute_reach_why");
	auto Refuse = [&](const FString& Reason, bool Fixed = false)
	{
		if (!Why) return C.Fail(Fixed ? TEXT("fixed") : TEXT("unreachable"));
		Out.SetStringField(TEXT("why"), Reason);
		Out.SetBoolField(TEXT("value"), false);
		return true;
	};
	const double Wanted = Num(A, TEXT("amount"), 1.e101), Factor = Num(*D, TEXT("factor"));
	if (!Safe(Wanted) || Wanted < MinValue(*D) || Wanted > Num(*D, TEXT("limit"))) return Refuse(TEXT("bounds"));
	if (Wanted != Round(*D, Wanted)) return Refuse(TEXT("rounding"));
	double Delta = 0;
	if (Wanted != Num(*D, TEXT("amount")))
	{
		if (Pool(*D)) return Refuse(TEXT("pool"), true);
		if (D->HasField(TEXT("formula"))) return Refuse(TEXT("formula"), true);
		if (Str(*D, TEXT("writer")) != TEXT("open")) return Refuse(TEXT("protected"), true);
		if (Factor == 0) return Refuse(TEXT("zero_factor"), true);
		Delta = (Wanted - Num(*D, TEXT("raw"))) / Factor;
		double Candidate = Num(*D, TEXT("base")) + Delta;
		auto Trial = Clone(*D);
		if (!Safe(Delta) || !Safe(Candidate) || Candidate < MinValue(*D) || Candidate > Num(*D, TEXT("limit"))) return Refuse(TEXT("bounds"));
		if (!Fold(*Trial, Name, Ensure(*View, TEXT("sources")), Candidate)
			|| !FMath::IsNearlyEqual(FMath::Clamp(Round(*D, Candidate), MinValue(*D), Num(*D, TEXT("limit"))), Wanted, 1.e-9))
			return Refuse(TEXT("invalid_fold"));
	}
	Out.SetNumberField(TEXT("delta"), Delta);
	if (Why) { Out.SetStringField(TEXT("why"), TEXT("reachable")); Out.SetBoolField(TEXT("value"), true); }
	else Out.SetNumberField(TEXT("value"), Delta);
	return true;
}

// Change already returns a full field read. Payments and modifier replacement
// can touch several fields, or none when withdrawing an absent source.
static void SettlementAmounts(FESGContext& C, const FJsonObject& A, const FJsonObject& Owner, const TArray<FString>& Targets)
{
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("generation"), Int(Owner, TEXT("generation")));
	C.Output->SetNumberField(TEXT("owner_revision"), Int(Owner, TEXT("changes")));
	C.Output->SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
	const auto& Fields = *Obj(Owner, TEXT("attributes"));
	FList Balances;
	for (const auto& Key : Targets)
	{
		const auto* D = Obj(Fields, Key);
		if (!D) continue;
		auto Balance = Targets.Num() == 1 ? C.Output : MakeShared<FJsonObject>();
		Balance->SetStringField(TEXT("attribute"), Key);
		if (Bool(*D, TEXT("available"), true))
		{
			Balance->SetNumberField(TEXT("amount"), Num(*D, TEXT("amount")));
			if (D->HasField(TEXT("units"))) Balance->SetNumberField(TEXT("units"), Int(*D, TEXT("units")));
		}
		else Balance->SetBoolField(TEXT("available"), false);
		if (Targets.Num() > 1) Balances.Add(MakeShared<FJsonValueObject>(Balance));
	}
	if (!Balances.IsEmpty()) C.Output->SetArrayField(TEXT("balances"), MoveTemp(Balances));
}

static bool Modify(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	const FString Source = Str(A, TEXT("source"));
	if (!Id(Source) || !A.HasTypedField<EJson::Array>(TEXT("parts"))) return C.Fail(TEXT("invalid_source"));
	auto& Sources = Ensure(*O, TEXT("sources"));
	const FString Key = C.Caller + TEXT("/") + Source;
	TSet<FString> Keys;
	TArray<FString> Targets;
	const bool Settling = C.Operation == TEXT("attribute_settle");
	if (Settling)
		if (const auto* Old = Obj(Sources, Key))
			for (const auto& Part : Arr(*Old, TEXT("parts")))
				Targets.AddUnique(Str(*Part->AsObject(), TEXT("attribute")));
	for (const auto& Part : Arr(A, TEXT("parts")))
	{
		if (Part->Type != EJson::Object) return C.Fail(TEXT("invalid_part"));
		const auto& P = *Part->AsObject();
		const auto* D = Obj(Ensure(*O, TEXT("attributes")), Str(P, TEXT("attribute")));
		const auto Member = Str(P, TEXT("key"));
		const auto Op = Str(P, TEXT("op"));
		const double Value = Num(P, TEXT("amount"), 1.e101);
		if (!D || Str(*D, TEXT("writer")) != TEXT("open") || !Bool(*D, TEXT("modifiers"), true)) return C.Fail(TEXT("protected"));
		if (!Id(Member) || Keys.Contains(Member) || !Safe(Value) || !OptionalIntegers(P, {TEXT("layer")})
			|| (Op == TEXT("divide") && FMath::Abs(Value) <= 1.e-9)
			|| (Op != TEXT("divide") && Op != TEXT("multiply") && Op != TEXT("add") && Op != TEXT("percent")
				&& Op != TEXT("percent_less") && Op != TEXT("add_last") && Op != TEXT("set"))) return C.Fail(TEXT("invalid_part"));
		Keys.Add(Member);
		if (Settling) Targets.AddUnique(Str(P, TEXT("attribute")));
	}
	if (Keys.IsEmpty()) Sources.RemoveField(Key);
	else
	{
		auto& Set = Ensure(Sources, Key);
		if (!Set.HasField(TEXT("sequence")))
		{
			O->SetNumberField(TEXT("sequence"), Int(*O, TEXT("sequence")) + 1);
			Set.SetNumberField(TEXT("sequence"), Int(*O, TEXT("sequence")));
		}
		Set.SetArrayField(TEXT("parts"), Arr(A, TEXT("parts")));
	}
	if (!Resolve(C, *O, false)) return false;
	if (Settling) SettlementAmounts(C, A, *O, Targets);
	return true;
}

static void Delta(FESGContext& C, const FJsonObject& A, const FString& Name, FJsonObject& D, double Value)
{
	const double Before = Num(D, TEXT("amount"));
	if (Before == Value) return;
	D.SetNumberField(TEXT("amount"), Value);
	FJsonObject E;
	E.SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
	E.SetStringField(TEXT("attribute"), Name);
	E.SetStringField(TEXT("source"), Str(A, TEXT("source")));
	E.SetNumberField(TEXT("before"), Before);
	E.SetNumberField(TEXT("after"), Value);
	C.Emit(TEXT("attribute_changed"), E);
	if (Value == MinValue(D) && !C.Events.ContainsByPredicate([&](const auto& V)
	{
		const auto& Prior = *V->AsObject();
		return Str(Prior, TEXT("event")) == TEXT("attribute_empty") && Str(Prior, TEXT("owner")) == Str(A, TEXT("owner")) && Str(Prior, TEXT("attribute")) == Name;
	})) C.Emit(TEXT("attribute_empty"), E);
	if (Value == Num(D, TEXT("limit"))) C.Emit(TEXT("attribute_full"), E);
}

static bool Rebind(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	auto& Fields = Ensure(*O, TEXT("attributes"));
	const FString Name = Str(A, TEXT("attribute"));
	if (!Obj(Fields, Name)) return C.Fail(TEXT("unheld"));
	auto& D = Ensure(Fields, Name);
	if (Str(D, TEXT("writer")) != TEXT("external") || Str(D, TEXT("provider")) != C.Caller) return C.Fail(TEXT("protected"));
	if (!A.HasField(TEXT("generation")) || Int(A, TEXT("binding")) != Int(D, TEXT("binding"), 1)) return C.Fail(TEXT("stale_external"));
	D.SetNumberField(TEXT("binding"), Int(A, TEXT("binding")) + 1);
	D.SetNumberField(TEXT("revision"), 0);
	D.SetBoolField(TEXT("available"), false);
	C.Output->SetNumberField(TEXT("binding"), Int(D, TEXT("binding")));
	TSet<FString> Dirty{Name};
	return Resolve(C, *O, false, &Dirty);
}

static bool Change(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	auto& Fields = Ensure(*O, TEXT("attributes"));
	const FString Name = Str(A, TEXT("attribute"));
	if (!Obj(Fields, Name)) return C.Fail(TEXT("unheld"));
	auto& D = Ensure(Fields, Name);
	const FString Writer = Str(D, TEXT("writer"));
	const FString Op = Str(A, TEXT("op"), TEXT("add"));
	const double X = Num(A, TEXT("amount"), 1.e101);
	if (D.HasField(TEXT("formula")) || ((Writer == TEXT("domain_owned") || Writer == TEXT("external")) && Str(D, TEXT("provider")) != C.Caller)) return C.Fail(TEXT("protected"));
	if (Writer == TEXT("external"))
	{
		if (!A.HasField(TEXT("generation")) || Int(A, TEXT("binding")) != Int(D, TEXT("binding"), 1) ||
			Op != TEXT("set") || Int(A, TEXT("revision")) <= Int(D, TEXT("revision")) || Bool(A, TEXT("predicted")) || !OptionalFields(A, EJson::Boolean, {TEXT("predicted")})) return C.Fail(TEXT("stale_external"));
		D.SetNumberField(TEXT("revision"), Int(A, TEXT("revision")));
		D.SetBoolField(TEXT("available"), true);
	}
	TSet<FString> Dirty{Name};
	const double Before = Num(D, Pool(D) ? TEXT("amount") : TEXT("base"));
	if (!Safe(X) || !OptionalFields(A, EJson::Number, {TEXT("not_below")}) || !OptionalIds(A, {TEXT("op")})) return C.Fail(TEXT("invalid_amount"));
	double Result;
	if (Op == TEXT("set")) Result = X;
	else if (Op == TEXT("add")) Result = Before + X;
	else if (Op == TEXT("multiply")) Result = Before * X;
	else if (Op == TEXT("divide") && FMath::Abs(X) > 1.e-9) Result = Before / X;
	else return C.Fail(TEXT("invalid_operation"));
	if (!Safe(Result)) return C.Fail(TEXT("invalid_amount"));
	if (Pool(D))
	{
		const double Minimum = Num(A, TEXT("not_below"), MinValue(D));
		if (!Safe(Minimum) || Minimum != Round(D, Minimum)) return C.Fail(TEXT("invalid_floor"));
		double Difference = Result - Before;
		if (Difference < 0 && C.Caller == TEXT("effects"))
		{
			double Loss = -Difference;
			for (const auto& V : Arr(A, TEXT("guards")))
			{
				if (V->Type != EJson::Object) return C.Fail(TEXT("bad_guard"));
				const auto& Guard = *V->AsObject();
				Loss = FMath::Max(0., Loss * Num(Guard, TEXT("times"), 1) + Num(Guard, TEXT("plus")));
				if (!Safe(Loss)) return C.Fail(TEXT("bad_guard"));
			}
			Difference = -Loss;
		}
		Difference = Round(D, Difference);
		if (Difference < 0)
		{
			TArray<FString> Chain;
			FString Next = Str(D, TEXT("absorbed_by"));
			while (const auto* Shield = Obj(Fields, Next))
			{
				if (Chain.Num() >= 8 || Str(*Shield, TEXT("writer")) != TEXT("resource")) return C.Fail(TEXT("bad_shield"));
				Chain.Add(Next);
				Next = Str(*Shield, TEXT("absorbed_by"));
			}
			while (!Chain.IsEmpty() && Difference < 0)
			{
				const FString ShieldName = Chain.Pop();
				Dirty.Add(ShieldName);
				auto& Shield = Ensure(Fields, ShieldName);
				const double Take = FMath::Min(-Difference, Num(Shield, TEXT("amount")) - MinValue(Shield));
				Delta(C, A, ShieldName, Shield, Round(Shield, Num(Shield, TEXT("amount")) - Take));
				Difference += Take;
			}
		}
		const double Floor = FMath::Min(Before, FMath::Max(Minimum, MinValue(D)));
		Delta(C, A, Name, D, FMath::Clamp(Round(D, Before + Difference), Floor, Num(D, TEXT("limit"))));
	}
	else D.SetNumberField(TEXT("base"), FMath::Clamp(Result, MinValue(D), Num(D, TEXT("limit"))));
	if (!Resolve(C, *O, false, &Dirty)) return false;
	FJsonObject Query;
	Query.SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
	Query.SetStringField(TEXT("attribute"), Name);
	return Read(C, Query);
}

static bool Spend(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	auto& Fields = Ensure(*O, TEXT("attributes"));
	TMap<FString, int64> Totals;
	TMap<FString, double> Debits;
	TArray<FString> Order;
	const auto Line = [&](const FJsonObject& L)
	{
		const auto Name = Str(L, TEXT("attribute"));
		const auto* D = Obj(Fields, Name);
		const int64 Cost = Int(L, TEXT("amount"));
		if (!Totals.Contains(Name)) Order.Add(Name);
		auto& Sum = Totals.FindOrAdd(Name);
		if (!D || Str(*D, TEXT("writer")) != TEXT("resource") || Cost <= 0 || Cost > 9007199254740991LL - Sum) return C.Fail(TEXT("invalid_cost"));
		Sum += Cost;
		const int64 Scale = Int(*D,TEXT("scale"),1);
		int64 Units = 0, Floor = 0, Check = 0;
		if (!PaymentUnits(Num(*D,TEXT("amount")),Scale,Units) || !PaymentUnits(MinValue(*D),Scale,Floor) ||
			(D->HasField(TEXT("units")) && Int(*D,TEXT("units"),MAX_int64)!=Units)) return C.Fail(TEXT("invalid_balance"));
		if (Units - Floor < Sum) return C.Fail(TEXT("too_expensive"));
		const double Remaining = static_cast<double>(Units - Sum) / Scale;
		if (!PaymentUnits(Remaining,Scale,Check) || Check != Units - Sum) return C.Fail(TEXT("invalid_balance"));
		Debits.Add(Name,Remaining);
		return true;
	};
	if (A.HasField(TEXT("costs")))
	{
		if (Arr(A, TEXT("costs")).IsEmpty()) return C.Fail(TEXT("invalid_cost"));
		for (const auto& V : Arr(A, TEXT("costs")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_cost"));
			if (!Line(*V->AsObject())) return false;
		}
	}
	else if (!Line(A)) return false;
	TSet<FString> Dirty;
	for (const auto& Key : Order)
	{
		Dirty.Add(Key);
		Delta(C, A, Key, Ensure(Fields,Key), Debits.FindChecked(Key));
	}
	if (!Resolve(C, *O, false, &Dirty)) return false;
	if (C.Operation == TEXT("attribute_settle")) SettlementAmounts(C, A, *O, Order);
	return true;
}
static bool Settle(FESGContext& C, const FJsonObject& A)
{
	const auto& Steps = Arr(A, TEXT("steps"));
	if (Steps.IsEmpty() || !OptionalFields(A, EJson::Boolean, {TEXT("report")})) return C.Fail(TEXT("invalid_step"));
	const bool Report = Bool(A, TEXT("report"));
	FList Outcomes;
	for (int32 Index = 0; Index < Steps.Num(); ++Index)
	{
		const auto& V = Steps[Index];
		if (!V || V->Type != EJson::Object)
		{
			C.FailedStep = Index + 1;
			return C.Fail(TEXT("invalid_step"));
		}
		const auto& Step = *V->AsObject();
		const auto Op = Str(Step, TEXT("do"));
		const int32 Prior = C.Events.Num();
		const bool Applied = Op == TEXT("attribute_change") ? Change(C, Step) :
			Op == TEXT("attribute_modify") ? Modify(C, Step) :
			Op == TEXT("attribute_spend") ? Spend(C, Step) : C.Fail(TEXT("invalid_step"));
		if (!Applied || !C.Error.IsEmpty())
		{
			C.FailedStep = Index + 1;
			return false;
		}
		if (Report)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("step"), Index + 1);
			Row->SetNumberField(TEXT("events"), C.Events.Num() - Prior);
			for (const auto* Key : {TEXT("do"), TEXT("owner"), TEXT("attribute"), TEXT("source")})
				if (Step.HasTypedField<EJson::String>(Key)) Row->SetStringField(Key, Str(Step, Key));
			for (const auto* Key : {TEXT("generation"), TEXT("owner_revision"), TEXT("attribute"), TEXT("amount"),
				TEXT("units"), TEXT("balances"), TEXT("available")})
				if (C.Output->HasField(Key)) Row->SetField(Key, C.Output->TryGetField(Key));
			Outcomes.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	if (Report) C.Output->SetArrayField(TEXT("outcomes"), MoveTemp(Outcomes));
	return true;
}
}
void RegisterESGAttributeUpgrades();
void RegisterESGAttributes()
{
	RegisterESGAttributeUpgrades();
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_define"), &ESGAttributes::DefineRelation);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_change"), &ESGAttributes::Relation);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation_advance"), &ESGAttributes::Relation);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_relation"), &ESGAttributes::Relation);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_add"), &ESGAttributes::Add);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_remove"), &ESGAttributes::Remove);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_amount"), &ESGAttributes::Read);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_explain"), &ESGAttributes::Read);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_reach"), &ESGAttributes::Read);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_reach_why"), &ESGAttributes::Read);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_modify"), &ESGAttributes::Modify);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_rebind"), &ESGAttributes::Rebind);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_change"), &ESGAttributes::Change);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_spend"), &ESGAttributes::Spend);
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_settle"), &ESGAttributes::Settle);
}
