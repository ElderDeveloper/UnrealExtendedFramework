// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeCore.h"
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
double Round(const FJsonObject& D, double X)
{
	const double Scale = UnitScale(D);
	return Scale > 0 ? FMath::RoundHalfFromZero(X * Scale) / Scale : X;
}
/** The largest amount in units of this pool that does not exceed X. */
static double LastUnit(const FJsonObject& D, double X)
{
	const double Scale = UnitScale(D);
	if (Scale <= 0 || FMath::Abs(X) >= NoBound) return X;
	// 103.3 times 10 is not exactly 1033. Only a real fraction of a unit is cut off.
	const double Units = X * Scale, Near = FMath::RoundHalfFromZero(Units);
	const bool bWhole = FMath::Abs(Units - Near) <= 1.e-9 + FMath::Abs(Units) * 1.e-15;
	return (bWhole ? Near : FMath::FloorToDouble(Units)) / Scale;
}
// JSON numbers and SQLite reals round-trip integers through 2^53-1. Test the
// reverse conversion as well: a larger scaled amount may lose one payment unit.
static bool PaymentUnits(double Amount, int64 Scale, int64& Out)
{
	const double Rounded = FMath::RoundHalfFromZero(Amount * Scale);
	if (!FMath::IsFinite(Rounded) || FMath::Abs(Rounded) > 9007199254740991.) return false;
	Out = static_cast<int64>(Rounded);
	return static_cast<double>(Out) / Scale == Amount;
}
double ShareOf(const FJsonObject& D)
{
	const double Span = Num(D, TEXT("limit")) - MinValue(D);
	return Span > 0 ? FMath::Clamp((Num(D, TEXT("amount")) - MinValue(D)) / Span, 0., 1.) : 0;
}

using FTerm = ESG::Attributes::FPart;

static bool BuiltIn(const FString& Name)
{
	return Name == TEXT("all") || Name == TEXT("strongest") || Name == TEXT("strongest_malus");
}
bool ValidSelector(const FJsonObject& D)
{
	return OptionalIntegers(D, {TEXT("selector_version")}, 1, MAX_int32) && (BuiltIn(Str(D, TEXT("selector"), TEXT("all"))) || ESG::Attributes::Selection(D));
}
static bool Fold(FJsonObject& D, const FString& Name, const FJsonObject* Sources, double& Result)
{
	TArray<FTerm> Terms;
	static const FJsonObject NoSources;
	for (const auto& Source : (Sources ? Sources : &NoSources)->Values)
	{
		const auto& Set = *Source.Value->AsObject();
		FString Kind, ID;
		FString(*Source.Key).Split(TEXT("/"), &Kind, &ID);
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

bool ValidFormula(const FJsonObject& F)
{
	const auto Read = Str(F, TEXT("read"), TEXT("final"));
	const auto Timing = Str(F, TEXT("timing"), TEXT("live"));
	if (!Known(F, {TEXT("attribute"),TEXT("of"),TEXT("read"),TEXT("share"),TEXT("times"),TEXT("plus"),TEXT("timing"),TEXT("curve")}) ||
		!Id(Str(F, TEXT("attribute"))) || !OptionalIds(F, {TEXT("read"),TEXT("timing"),TEXT("of")}) ||
		!OptionalFields(F, EJson::Number, {TEXT("times"),TEXT("plus")}) || !OptionalFields(F, EJson::Boolean, {TEXT("share")}) ||
		(Read != TEXT("final") && Read != TEXT("base") && Read != TEXT("earned") && Read != TEXT("bonus") && Read != TEXT("share")) ||
		(F.HasField(TEXT("read")) && F.HasField(TEXT("share"))) || (Timing != TEXT("live") && Timing != TEXT("snapshot")) ||
		!Safe(Num(F, TEXT("times"))) || !Safe(Num(F, TEXT("plus"))) || !OptionalFields(F, EJson::Array, {TEXT("curve")})) return false;
	if (!F.HasField(TEXT("curve"))) return true;
	const auto& Points = Arr(F, TEXT("curve"));
	if (Points.Num() < 2 || Points.Num() > 64) return false;
	double Last = -1.e101;
	for (const auto& V : Points)
	{
		if (!V || V->Type != EJson::Object) return false;
		const auto& P = *V->AsObject();
		const double At = Num(P, TEXT("at"), 1.e101);
		if (!Safe(At) || !Safe(Num(P, TEXT("value"), 1.e101)) || At <= Last) return false;
		Last = At;
	}
	return true;
}

bool Folds(const FJsonObject& Owner, const FString& Name)
{
	const auto* D = FieldOf(Owner, Name);
	auto Trial = D ? Clone(*D) : MakeShared<FJsonObject>();
	double Result = Num(*Trial, TEXT("base"));
	return D && Fold(*Trial, Name, Obj(Owner, TEXT("sources")), Result);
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

void FMoves::Note(const FString& Attribute, double Before, const TCHAR* Why)
{
	auto* Move = List.FindByPredicate([&](const FMove& M) { return M.Attribute == Attribute; });
	if (!Move)
	{
		Move = &List.AddDefaulted_GetRef();
		Move->Attribute = Attribute;
		Move->Before = Before;
	}
	Move->Cause = Direct.Contains(Attribute) ? Cause : FString(Why);
	if (!Source.IsEmpty()) Move->Sources.AddUnique(Source);
}

static FList NameList(const TArray<FString>& List)
{
	FList Values;
	for (const FString& Name : List) Values.Add(MakeShared<FJsonValueString>(Name));
	return Values;
}

/** One report per pool, life and plan. It names every source whose losses led there, also after a refill. */
static void Emptied(FESGContext& C, const FJsonObject& Change, int64 Generation)
{
	const FString OwnerId = Str(Change, TEXT("owner")), Attribute = Str(Change, TEXT("attribute")), Source = Str(Change, TEXT("source"));
	TArray<FString> Causes;
	for (const auto& V : C.Events)
	{
		const auto& Prior = *V->AsObject();
		if (Str(Prior, TEXT("owner")) != OwnerId || Str(Prior, TEXT("attribute")) != Attribute) continue;
		if (Str(Prior, TEXT("event")) == TEXT("attribute_empty"))
		{
			if (Int(Prior, TEXT("generation")) == Generation) return;
			Causes.Reset(); // Somebody else had this name before.
			continue;
		}
		if (Str(Prior, TEXT("event")) == TEXT("attribute_changed") && Num(Prior, TEXT("after")) < Num(Prior, TEXT("before")) && Prior.HasField(TEXT("source")) && !Str(Prior, TEXT("source")).IsEmpty())
			Causes.AddUnique(Str(Prior, TEXT("source")));
	}
	if (!Source.IsEmpty()) Causes.AddUnique(Source);
	auto E = Clone(Change);
	E->SetArrayField(TEXT("causes"), NameList(Causes));
	E->SetNumberField(TEXT("generation"), Generation);
	C.EmitOwned(TEXT("attribute_empty"), E);
}

void Publish(FESGContext& C, const FString& OwnerId, const FJsonObject& Owner, FMoves& Moves, bool bPoolsOnly, bool bOnlyEmpty)
{
	for (int32 I = 0; I < Moves.List.Num();)
	{
		const auto& Move = Moves.List[I];
		const auto* D = FieldOf(Owner, Move.Attribute);
		const bool bPool = D && Pool(*D);
		if (D && bPoolsOnly && !bPool) { ++I; continue; }
		const double After = D ? Num(*D, TEXT("amount")) : Move.Before;
		const bool bEmpty = bPool && Move.Before > After && After == MinValue(*D), bTells = D && Bool(*D, TEXT("tells")) && !bOnlyEmpty;
		if (After != Move.Before && (bEmpty || bTells))
		{
			FJsonObject E;
			E.SetStringField(TEXT("owner"), OwnerId);
			E.SetStringField(TEXT("attribute"), Move.Attribute);
			E.SetStringField(TEXT("source"), Move.Sources.IsEmpty() ? FString() : Move.Sources.Last());
			E.SetNumberField(TEXT("before"), Move.Before);
			E.SetNumberField(TEXT("after"), After);
			E.SetStringField(TEXT("cause"), Move.Cause);
			if (Move.Sources.Num() > 1) E.SetArrayField(TEXT("causes"), NameList(Move.Sources));
			if (bTells) C.Emit(TEXT("attribute_changed"), E);
			if (bEmpty) Emptied(C, E, Int(Owner, TEXT("generation")));
		}
		Moves.List.RemoveAt(I);
	}
}

const FJsonObject* OwnerRows(const FESGContext& C)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	return State ? Obj(*State, TEXT("owners")) : nullptr;
}
const FJsonObject* FieldOf(const FJsonObject& Owner, const FString& Name)
{
	const auto* Fields = Id(Name) ? Obj(Owner, TEXT("attributes")) : nullptr;
	return Fields ? Obj(*Fields, Name) : nullptr;
}

/** The value of another owner that a role of this one is bound to. Null without a living partner. */
static const FJsonObject* Linked(const FESGContext& C, const FJsonObject& Owner, const FString& Role, const FString& Name)
{
	const auto* Links = Obj(Owner, TEXT("links"));
	const auto* Link = Links ? Obj(*Links, Role) : nullptr;
	const auto* Owners = Link ? OwnerRows(C) : nullptr;
	const auto* Partner = Owners ? Obj(*Owners, Str(*Link, TEXT("owner"))) : nullptr;
	return Partner && Int(*Partner, TEXT("generation")) == Int(*Link, TEXT("generation"), -1) ? FieldOf(*Partner, Name) : nullptr;
}

// Who reads what inside one owner. A changed pool only wakes its live readers and their descendants. An edge to
// another owner stands in the index of that owner under "<reader>/<attribute>". Older saves acquire the index lazily.
void IndexReaders(FJsonObject& Owner)
{
	auto& Readers = Ensure(Owner, TEXT("readers"));
	for (const auto& Field : Obj(Owner, TEXT("attributes"))->Values)
	{
		const auto& D = *Field.Value->AsObject();
		const auto* Formula = Obj(D, TEXT("formula"));
		if (Formula && (Formula->HasField(TEXT("of")) || (D.HasField(TEXT("captured")) && Str(*Formula, TEXT("timing")) == TEXT("snapshot")))) continue;
		const auto Input = Formula ? Str(*Formula, TEXT("attribute")) : Str(D, TEXT("cap_id"));
		if (!Input.IsEmpty()) Ensure(Readers, Input).SetBoolField(Field.Key, true);
	}
}

bool Resolve(FESGContext& C, FJsonObject& Owner, EPass Pass, TSet<FString>* Dirty, FMoves* Moves, FProblem* Problem)
{
	const bool bPlay = Pass == EPass::Play;
	if (bPlay && !Obj(Owner, TEXT("readers"))) IndexReaders(Owner);
	if (Dirty)
	{
		auto Pending = Dirty->Array();
		const auto* Readers = Obj(Owner, TEXT("readers"));
		for (int32 I = 0; Readers && I < Pending.Num(); ++I)
			if (const auto* Dependents = Obj(*Readers, Pending[I]))
				for (const auto& V : Dependents->Values)
					if (!FString(*V.Key).Contains(TEXT("/")) && !Dirty->Contains(FString(*V.Key))) { Dirty->Add(FString(*V.Key)); Pending.Add(FString(*V.Key)); }
	}
	auto& Fields = Ensure(Owner, TEXT("attributes"));
	const auto* Sources = Obj(Owner, TEXT("sources"));
	TArray<FString> Path;
	TMap<FString,int32> Depth;
	auto Refuse = [&](const TCHAR* Reason)
	{
		if (Problem && Problem->Path.IsEmpty())
		{
			Problem->Path = Path;
			Problem->Field = Path.IsEmpty() ? FString() : Path.Last();
		}
		return C.Fail(Reason);
	};
	TFunction<bool(const FString&)> Visit = [&](const FString& Key)
	{
		if (Depth.Contains(Key) || (Dirty && !Dirty->Contains(Key))) return true;
		const bool bLoop = Path.Contains(Key);
		Path.Add(Key);
		if (bLoop || Path.Num() > MaxPath || !Obj(Fields, Key)) return Refuse(TEXT("bad_dependency"));
		auto& D = Ensure(Fields, Key);
		const double Low = MinValue(D), Was = Num(D, TEXT("amount"));
		const bool bKnown = Bool(D, TEXT("available"), true);
		const FString Cap = Str(D, TEXT("cap_id"));
		double Limit = Num(D, TEXT("maximum"), NoBound);
		int32 Below = 0;
		bool bCap = true;
		if (!bPlay && ((D.HasField(TEXT("minimum")) && Low != Round(D, Low)) || (D.HasField(TEXT("maximum")) && Limit != Round(D, Limit)))) return Refuse(TEXT("invalid_bounds"));
		if (!Cap.IsEmpty())
		{
			if (!Visit(Cap)) return false;
			const auto* Capacity = Obj(Fields, Cap);
			if (!Capacity || !Pool(D) || Pool(*Capacity) || Str(*Capacity, TEXT("writer")) == TEXT("domain_owned") ||
				(Bool(D, TEXT("whole")) && !Bool(*Capacity, TEXT("whole"))) || Str(*Capacity, TEXT("unit")) != Str(D, TEXT("unit"))) return Refuse(TEXT("invalid_cap"));
			Below = Depth.FindRef(Cap);
			bCap = Bool(*Capacity, TEXT("available"), true);
			Limit = FMath::Min(Limit, Num(*Capacity, TEXT("amount")));
		}
		Limit = LastUnit(D, Limit);
		if (Limit < Low)
		{
			if (Pass == EPass::Check && bCap) return Refuse(TEXT("invalid_bounds"));
			Limit = Low;
		}
		double Result = Num(D, TEXT("base"));
		bool bAvailable = bKnown;
		if (Pool(D))
		{
			const FString Waiting = Str(D, TEXT("waiting"));
			bAvailable = true;
			if (!bCap && (!bPlay || !Waiting.IsEmpty() || Num(D, TEXT("limit")) <= Low))
			{
				// The provider of the cap has never confirmed it. The pool fills with the first confirmation.
				if (Waiting.IsEmpty())
				{
					const bool bGiven = !bPlay && D.HasField(TEXT("amount"));
					D.SetStringField(TEXT("waiting"), bGiven ? TEXT("hold") : TEXT("fill"));
					if (bGiven) D.SetNumberField(TEXT("given"), Was);
				}
				Limit = Low;
				Result = Num(D, TEXT("amount"), Low);
				bAvailable = false;
			}
			else if (!bPlay)
			{
				if (!D.HasField(TEXT("amount")) && Cap.IsEmpty()) return Refuse(TEXT("invalid_initial"));
				Result = Num(D, TEXT("amount"), Limit);
				if (Bool(D, TEXT("grown"))) Result = FMath::Clamp(Round(D, Result), Low, Limit);
				if (Pass == EPass::Check && (Result > Limit || Result < Low || Result != Round(D, Result))) return Refuse(TEXT("invalid_initial"));
			}
			else
			{
				// While a provider is away the last confirmed limit stays.
				if (!bCap) Limit = Num(D, TEXT("limit"));
				Result = Was;
				if (const auto* Late = Obj(D, TEXT("arrived")); Late && C.Now > Int(*Late, TEXT("until"))) D.RemoveField(TEXT("arrived"));
				if (!Waiting.IsEmpty())
				{
					Result = Waiting == TEXT("fill") ? Limit : Num(D, TEXT("given"), Was);
					for (const TCHAR* Field : {TEXT("waiting"),TEXT("given")}) D.RemoveField(Field);
				}
				else if (const auto* Arrived = Obj(D, TEXT("arrived")))
				{
					// What it brought along finds room as soon as the bonuses of its cap are there too.
					Result = Num(*Arrived, TEXT("amount"));
				}
				else if (Num(D, TEXT("limit")) != Limit && Str(D, TEXT("when_cap_changes")) == TEXT("keep_share"))
					Result = Low + ShareOf(D) * (Limit - Low);
			}
		}
		else
		{
			if (Pass == EPass::Check && D.HasField(TEXT("amount")) && !D.HasField(TEXT("formula")) && !Bool(D, TEXT("grown")) && (Result < Low || Result > Limit || Result != Round(D, Result))) return Refuse(TEXT("invalid_initial"));
			if (const auto* Formula = Obj(D, TEXT("formula")))
			{
				const FString Input = Str(*Formula, TEXT("attribute")), Role = Str(*Formula, TEXT("of"));
				const bool bSnapshot = Str(*Formula, TEXT("timing")) == TEXT("snapshot");
				double X = Num(D, TEXT("captured"));
				bool bRead = true;
				if (!bSnapshot || !D.HasField(TEXT("captured")))
				{
					if (Role.IsEmpty() && !Visit(Input)) return false;
					Below = Depth.FindRef(Input);
					const auto* Source = Role.IsEmpty() ? Obj(Fields, Input) : Linked(C, Owner, Role, Input);
					if (!Source && Role.IsEmpty()) return Refuse(TEXT("bad_dependency"));
					bAvailable = Source && Bool(*Source, TEXT("available"), true);
					bRead = Source != nullptr;
					if (Source)
					{
						const auto Mode = Str(*Formula, TEXT("read"), Bool(*Formula, TEXT("share")) ? TEXT("share") : TEXT("final"));
						if (Mode == TEXT("share") && !Bounded(*Source)) return Refuse(TEXT("missing_bound"));
						if (Pool(*Source) && Mode != TEXT("share") && Mode != TEXT("final")) return Refuse(TEXT("invalid_formula"));
						X = Mode == TEXT("share") ? ShareOf(*Source) : Mode == TEXT("base") ? Num(*Source, TEXT("base")) :
							Mode == TEXT("earned") ? Num(*Source, TEXT("base")) - Num(*Source, TEXT("initial")) :
							Mode == TEXT("bonus") ? Num(*Source, TEXT("amount")) - Num(*Source, TEXT("base")) : Num(*Source, TEXT("amount"));
						D.SetNumberField(TEXT("dependency_revision"), Int(*Source, TEXT("changes")));
						if (bSnapshot && bAvailable)
						{
							// Once captured, the input no longer has to wake this value.
							D.SetNumberField(TEXT("captured"), X);
							const auto* Readers = bPlay && Role.IsEmpty() ? Obj(Owner, TEXT("readers")) : nullptr;
							if (const auto* Edges = Readers ? Obj(*Readers, Input) : nullptr; Edges && Edges->HasField(Key))
							{
								auto& Index = Ensure(Owner, TEXT("readers"));
								auto& Left = Ensure(Index, Input);
								Left.RemoveField(Key);
								if (Left.Values.IsEmpty()) Index.RemoveField(Input);
							}
						}
					}
				}
				else bAvailable = true;
				if (bRead)
				{
					if (!Safe(X)) return Refuse(TEXT("invalid_magnitude"));
					const double Product = Sample(*Formula, X) * Num(*Formula, TEXT("times"), 1);
					if (!Safe(Product)) return Refuse(TEXT("invalid_magnitude"));
					Result = Product + Num(*Formula, TEXT("plus"));
					D.SetNumberField(TEXT("base"), Result);
				}
			}
			if (!Safe(Result) || !Fold(D, Key, Sources, Result)) return Refuse(TEXT("invalid_magnitude"));
		}
		if (!Safe(Result)) return Refuse(TEXT("invalid_magnitude"));
		if (Below >= MaxPath) return Refuse(TEXT("bad_dependency"));
		const double Amount = FMath::Clamp(Round(D, Result), Low, Limit);
		D.SetNumberField(TEXT("limit"), Limit);
		D.SetNumberField(TEXT("rounded"), Round(D, Result));
		D.SetNumberField(TEXT("changes"), Int(D, TEXT("changes")) + 1);
		D.SetNumberField(TEXT("amount"), Amount);
		if (bAvailable != bKnown || !D.HasField(TEXT("available"))) D.SetBoolField(TEXT("available"), bAvailable);
		if (Pool(D) && UnitScale(D) > 0)
		{
			int64 Units = 0;
			if (!PaymentUnits(Amount, Int(D, TEXT("scale"), 1), Units)) return Refuse(TEXT("invalid_balance"));
			D.SetNumberField(TEXT("units"), Units);
		}
		else D.RemoveField(TEXT("units"));
		if (Bounded(D)) D.SetNumberField(TEXT("share"), ShareOf(D));
		else D.RemoveField(TEXT("share"));
		if (Moves && bPlay && bKnown && bAvailable && Amount != Was) Moves->Note(Key, Was, Pool(D) ? TEXT("cap") : TEXT("input"));
		Path.Pop(EAllowShrinking::No);
		Depth.Add(Key, Below + 1);
		return true;
	};
	if (Dirty)
	{
		for (const auto& Key : *Dirty) if (!Visit(Key)) return false;
	}
	else for (const auto& Field : Fields.Values) if (!Visit(FString(*Field.Key))) return false;
	if (!bPlay) IndexReaders(Owner);
	Owner.SetNumberField(TEXT("changes"), Int(Owner, TEXT("changes")) + 1);
	return true;
}

/** Followers speak for themselves while they are few. A banner over a whole army is one report, or it could never move. */
static void PublishOthers(FESGContext& C, const FString& OwnerId, const FString& Source, TArray<TPair<FString,FMoves>>& Others)
{
	auto Row = [&](const FString& Name) -> const FJsonObject& { return *Obj(*OwnerRows(C), Name); };
	int32 Loud = 0;
	auto All = MakeShared<FJsonObject>();
	for (const auto& Pair : Others)
		for (const auto& Move : Pair.Value.List)
			if (const auto* D = FieldOf(Row(Pair.Key), Move.Attribute); D && Bool(*D, TEXT("tells")) && Num(*D, TEXT("amount")) != Move.Before)
			{
				++Loud;
				Ensure(*All, Pair.Key).SetNumberField(Move.Attribute, Num(*D, TEXT("amount")));
			}
	const bool bOne = Loud > 64 || (Loud && C.Events.Num() + Loud > 224);
	if (bOne)
	{
		auto E = MakeShared<FJsonObject>();
		E->SetStringField(TEXT("owner"), OwnerId);
		E->SetStringField(TEXT("source"), Source);
		E->SetNumberField(TEXT("count"), Loud);
		E->SetObjectField(TEXT("owners"), All);
		C.EmitOwned(TEXT("attributes_changed"), E);
	}
	for (auto& Pair : Others)
	{
		Publish(C, Pair.Key, Row(Pair.Key), Pair.Value, false, bOne);
		GiveWay(C, Pair.Key, Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), Pair.Key));
	}
}

bool Recalculate(FESGContext& C, const FString& OwnerId, TSet<FString>* Dirty, FMoves& Moves, int32 Depth, TArray<TPair<FString,FMoves>>* Others)
{
	auto& Owners = Ensure(C.State(TEXT("attributes")), TEXT("owners"));
	auto& Owner = Ensure(Owners, OwnerId);
	if (!Resolve(C, Owner, EPass::Play, Dirty, &Moves)) return false;
	TMap<FString,TSet<FString>> Partners;
	if (const auto* Readers = Obj(Owner, TEXT("readers")))
		for (const auto& Field : Readers->Values)
			if (!Dirty || Dirty->Contains(FString(*Field.Key)))
				for (const auto& Reader : Field.Value->AsObject()->Values)
				{
					FString Who, What;
					if (FString(*Reader.Key).Split(TEXT("/"), &Who, &What)) Partners.FindOrAdd(Who).Add(What);
				}
	if (Partners.IsEmpty()) return true;
	if (Depth >= MaxPath) return C.Fail(TEXT("bad_dependency"));
	Partners.KeySort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	TArray<TPair<FString,FMoves>> Followers;
	auto& Told = Others ? *Others : Followers;
	for (auto& Partner : Partners)
	{
		const auto* Row = Obj(Owners, Partner.Key);
		if (!Row || Row->HasField(TEXT("quarantine"))) continue;
		FMoves Theirs;
		Theirs.Source = Moves.Source;
		if (!Recalculate(C, Partner.Key, &Partner.Value, Theirs, Depth + 1, &Told)) return false;
		Told.Emplace(Partner.Key, MoveTemp(Theirs));
	}
	if (!Others) PublishOthers(C, OwnerId, Moves.Source, Followers);
	return C.Error.IsEmpty();
}

bool WakeReaders(FESGContext& C, const FString& OwnerId)
{
	const auto* Owner = OwnerRows(C) ? Obj(*OwnerRows(C), OwnerId) : nullptr;
	const auto* Readers = Owner ? Obj(*Owner, TEXT("readers")) : nullptr;
	TMap<FString,TSet<FString>> Partners;
	if (Readers)
		for (const auto& Field : Readers->Values)
			for (const auto& Edge : Field.Value->AsObject()->Values)
			{
				FString Who, What;
				if (FString(*Edge.Key).Split(TEXT("/"), &Who, &What)) Partners.FindOrAdd(Who).Add(What);
			}
	Partners.KeySort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	TArray<TPair<FString,FMoves>> Followers;
	for (auto& Partner : Partners)
	{
		const auto* Row = Obj(*OwnerRows(C), Partner.Key);
		if (!Row || Row->HasField(TEXT("quarantine"))) continue;
		FMoves Theirs;
		if (!Recalculate(C, Partner.Key, &Partner.Value, Theirs, 1, &Followers)) return false;
		Followers.Emplace(Partner.Key, MoveTemp(Theirs));
	}
	PublishOthers(C, OwnerId, {}, Followers);
	return C.Error.IsEmpty();
}

TSharedPtr<FJsonObject> Present(const FESGContext& C, const TArray<FString>& Asked)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Owners = OwnerRows(C);
	auto Due = [&](const FJsonObject& Row, const TCHAR* Field) { const int64 At = Int(Row, Field, -1); return At >= 0 && At <= C.Now; };
	if (!Owners || !Due(*State, TEXT("wake_at"))) return nullptr;
	TArray<FString> Near = Asked, Over;
	TSet<FString> Seen(Asked);
	for (int32 I = 0; I < Near.Num(); ++I)
	{
		const auto* Owner = Obj(*Owners, Near[I]);
		if (!Owner || Owner->HasField(TEXT("quarantine"))) continue;
		if (Due(*Owner, TEXT("ends_at"))) Over.Add(Near[I]);
		// What it reads from others changes with them.
		if (const auto* Links = Obj(*Owner, TEXT("links")))
			for (const auto& Link : Links->Values)
			{
				bool bKnown = false;
				const FString Partner = Str(*Link.Value->AsObject(), TEXT("owner"));
				Seen.Add(Partner, &bKnown);
				if (!bKnown) Near.Add(Partner);
			}
	}
	if (Over.IsEmpty()) return nullptr;
	FESGContext Trial;
	Trial.Root = Share(*C.Root);
	Trial.Issuer = C.Issuer;
	Trial.Scope = C.Scope;
	Trial.Now = C.Now;
	Trial.Module = TEXT("attributes");
	for (const FString& OwnerId : Over)
		for (int32 Page = 0; Page < 32 && Due(*Obj(*OwnerRows(Trial), OwnerId), TEXT("ends_at")); ++Page)
		{
			Trial.Error.Reset();
			Trial.Events.Reset();
			if (!Expire(Trial, OwnerId)) break;
		}
	return Trial.Root;
}

FString Departed(const FESGContext& C, const FJsonObject& A)
{
	const FString OwnerId = Str(A, TEXT("owner"));
	const auto* Owners = OwnerRows(C);
	const auto* O = Owners && Id(OwnerId) ? Obj(*Owners, OwnerId) : nullptr;
	if (!O) return TEXT("owner_missing");
	if (O->HasField(TEXT("quarantine"))) return TEXT("missing_set");
	return A.HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) != Int(*O, TEXT("generation")) ? TEXT("stale_owner") : TEXT("");
}

const FJsonObject* SeeOwner(FESGContext& C, const FJsonObject& A, bool bWaiting)
{
	const FString Gone = Departed(C, A);
	const bool bKept = bWaiting && Gone == TEXT("missing_set");
	if (!Gone.IsEmpty() && !bKept) { C.Fail(Gone); return nullptr; }
	const auto* O = Obj(*OwnerRows(C), Str(A, TEXT("owner")));
	if (bKept && A.HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) != Int(*O, TEXT("generation"))) { C.Fail(TEXT("stale_owner")); return nullptr; }
	if (A.HasField(TEXT("owner_revision")) && Int(A, TEXT("owner_revision"), -1) != Int(*O, TEXT("changes")))
	{ C.Fail(TEXT("stale_attribute")); return nullptr; }
	return O;
}

FJsonObject* FindOwner(FESGContext& C, const FJsonObject& A, bool bWaiting)
{
	const auto* O = SeeOwner(C, A, bWaiting);
	if (!O) return nullptr;
	const FString OwnerId = Str(A, TEXT("owner"));
	if (const int64 Ends = Int(*O, TEXT("ends_at"), -1); Ends >= 0 && Ends <= C.Now && !Expire(C, OwnerId)) return nullptr;
	return &Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
}

bool MaySee(const FESGContext& C, const FString& OwnerId, const FJsonObject& Owner, const FJsonObject& D, bool Default)
{
	const FString Audience = Str(D, TEXT("visible"));
	if (Audience.IsEmpty()) return Default;
	if (Audience == TEXT("host") || C.Issuer.IsEmpty()) return false;
	if (Str(Owner, TEXT("player"), OwnerId) == C.Issuer) return true;
	if (Audience != TEXT("all")) return false;
	// An owner in an area is seen by the members of the group with that name. A closed group shows it to nobody.
	const FString Area = Str(Owner, TEXT("area"));
	if (Area.IsEmpty()) return true;
	const auto* Rules = Obj(*C.Root, TEXT("rules"));
	const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
	const auto* Members = Groups ? Obj(*Groups, Area) : nullptr;
	return Members && Members->HasField(C.Issuer);
}

bool Confirmed(const FESGContext& C, const FJsonObject& Owner, const FString& Name, int32 Depth)
{
	const auto* D = FieldOf(Owner, Name);
	if (!D || Depth > MaxPath || !Bool(*D, TEXT("available"), true)) return false;
	if (D->HasField(TEXT("fresh_ms")) && C.Now - Int(*D, TEXT("confirmed_at"), C.Now) > Int(*D, TEXT("fresh_ms"))) return false;
	const auto* Formula = Obj(*D, TEXT("formula"));
	if (!Formula || Str(*Formula, TEXT("timing")) == TEXT("snapshot")) return true;
	const FString Role = Str(*Formula, TEXT("of")), Input = Str(*Formula, TEXT("attribute"));
	if (Role.IsEmpty()) return Confirmed(C, Owner, Input, Depth + 1);
	const auto* Links = Obj(Owner, TEXT("links"));
	const auto* Link = Links ? Obj(*Links, Role) : nullptr;
	const auto* Partner = Link && OwnerRows(C) ? Obj(*OwnerRows(C), Str(*Link, TEXT("owner"))) : nullptr;
	return Partner && Confirmed(C, *Partner, Input, Depth + 1);
}

/** The complete answer about one attribute. The worker writes the same text for a plain hit. */
static void Answer(FESGContext& C, const FJsonObject& Owner, const FJsonObject& D)
{
	C.Output = Clone(D);
	C.Output->SetNumberField(TEXT("generation"), Int(Owner, TEXT("generation")));
	C.Output->SetNumberField(TEXT("owner_revision"), Int(Owner, TEXT("changes")));
	C.Output->SetNumberField(TEXT("earned"), Num(D, TEXT("base")) - Num(D, TEXT("initial")));
	if (!Bounded(D)) C.Output->RemoveField(TEXT("share"));
}

/** An attribute with everything that it is calculated from. */
static void Upstream(const FJsonObject& Owner, const FString& Name, TSet<FString>& Out)
{
	const auto* D = Out.Contains(Name) ? nullptr : FieldOf(Owner, Name);
	if (!D) return;
	Out.Add(Name);
	const auto* Formula = Obj(*D, TEXT("formula"));
	if (Formula && !Formula->HasField(TEXT("of"))) Upstream(Owner, Str(*Formula, TEXT("attribute")), Out);
	if (D->HasField(TEXT("cap_id"))) Upstream(Owner, Str(*D, TEXT("cap_id")), Out);
}

/** Nobody has this attribute under this name, and whoever asks may know it. */
static bool IsUnheld(const FESGContext& C, const FString& OwnerId, const FString& Name)
{
	const auto* Rows = OwnerRows(C);
	const auto* O = Rows ? Obj(*Rows, OwnerId) : nullptr;
	if (O && (O->HasField(TEXT("quarantine")) || FieldOf(*O, Name))) return false;
	return !Restricted(C) || (O ? Str(*O, TEXT("player"), OwnerId) : OwnerId) == C.Issuer;
}

static bool Read(FESGContext& C, const FJsonObject& A)
{
	if (A.HasField(TEXT("unheld")) && IsUnheld(C, Str(A, TEXT("owner")), Str(A, TEXT("attribute"))))
	{
		// The author has said what counts then.
		C.Output->SetNumberField(TEXT("amount"), Num(A, TEXT("unheld")));
		for (const TCHAR* Field : {TEXT("earned"),TEXT("generation"),TEXT("owner_revision")}) C.Output->SetNumberField(Field, 0);
		return true;
	}
	const auto* O = SeeOwner(C, A);
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner")), Name = Str(A, TEXT("attribute"));
	const auto Settled = Present(C, {OwnerId});
	TGuardValue<TSharedRef<FJsonObject>> Scope(C.Root, Settled ? Settled.ToSharedRef() : C.Root);
	const auto* View = Obj(*OwnerRows(C), OwnerId);
	TSharedPtr<FJsonObject> Trial;
	if (A.HasField(TEXT("include_sources")) || A.HasField(TEXT("exclude_sources")) || A.HasField(TEXT("source_kind")))
	{
		if (!IdList(A, TEXT("include_sources")) || !IdList(A, TEXT("exclude_sources")) || !OptionalIds(A, {TEXT("source_kind")}))
			return C.Fail(TEXT("invalid_filter"));
		Trial = Share(*C.Root);
		auto& Filtered = Ensure(Ensure(Ensure(*Trial, TEXT("attributes")), TEXT("owners")), OwnerId);
		auto Listed = [&](const TCHAR* Field, const FString& Source)
		{
			return Arr(A, Field).ContainsByPredicate([&](const auto& V){ return V->AsString() == Source; });
		};
		auto& Sources = Ensure(Filtered, TEXT("sources"));
		for (auto It = Sources.Values.CreateIterator(); It; ++It)
		{
			FString Kind, Source;
			FString(*It.Key()).Split(TEXT("/"), &Kind, &Source);
			if ((A.HasField(TEXT("include_sources")) && !Listed(TEXT("include_sources"), Source)) || Listed(TEXT("exclude_sources"), Source)
				|| (A.HasField(TEXT("source_kind")) && Str(A, TEXT("source_kind")) != Kind)) It.RemoveCurrent();
		}
		// Only this number and its inputs. Another one that refuses this selection is no concern of the question.
		TSet<FString> Needed;
		Upstream(Filtered, Name, Needed);
		TGuardValue<TSharedRef<FJsonObject>> Rows(C.Root, Trial.ToSharedRef());
		Filtered.SetObjectField(TEXT("readers"), MakeShared<FJsonObject>());
		if (!Resolve(C, Filtered, EPass::Play, &Needed)) return false;
		View = &Filtered;
	}
	const auto* D = FieldOf(*View, Name);
	if (!D) return C.Fail(TEXT("unheld"));
	if (Restricted(C) && !MaySee(C, OwnerId, *O, *D, true)) return C.Fail(TEXT("private"));
	const bool bConfirmed = Confirmed(C, *View, Name);
	if (!bConfirmed && C.Operation != TEXT("attribute_explain")) return C.Fail(TEXT("provider_unavailable"));
	Answer(C, *O, *D);
	auto& Out = *C.Output;
	// The provider has to confirm it again until then.
	if (D->HasField(TEXT("fresh_ms")) && D->HasField(TEXT("confirmed_at"))) Out.SetNumberField(TEXT("stale_at"), Int(*D, TEXT("confirmed_at")) + Int(*D, TEXT("fresh_ms")) + 1);
	if (C.Operation == TEXT("attribute_explain"))
	{
		if (!bConfirmed) Out.SetBoolField(TEXT("available"), false);
		if (O->HasField(TEXT("set_id"))) Out.SetStringField(TEXT("set"), Str(*O, TEXT("set_id")));
	}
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
		auto Check = Clone(*D);
		if (!Safe(Delta) || !Safe(Candidate) || Candidate < MinValue(*D) || Candidate > Num(*D, TEXT("limit"))) return Refuse(TEXT("bounds"));
		if (!Fold(*Check, Name, Obj(*View, TEXT("sources")), Candidate)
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
	FList Balances;
	for (const auto& Key : Targets)
	{
		const auto* D = FieldOf(Owner, Key);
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

/** One step alone, or inside a settlement. There a value is reported once at the end with its net change, and only
 * the last answer or a report needs the numbers. */
struct FStep
{
	FMoves& Moves;
	bool bSettling = false, bAnswer = true;
};

static bool Finish(FESGContext& C, const FString& OwnerId, TSet<FString>& Dirty, const FStep& Step)
{
	if (!Recalculate(C, OwnerId, &Dirty, Step.Moves)) return false;
	auto& Owner = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
	Publish(C, OwnerId, Owner, Step.Moves, Step.bSettling);
	GiveWay(C, OwnerId, Owner);
	return C.Error.IsEmpty();
}

/** A step that may miss a target which is gone. Answers why it was skipped. */
static bool Skipped(FESGContext& C, const FJsonObject& A)
{
	const FString Gone = Bool(A, TEXT("independent")) ? Departed(C, A) : FString();
	if (Gone.IsEmpty()) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("skipped"), Gone);
	return true;
}

/** Who and what stands behind a step. A settlement hands its steps over without the check of their types. */
static bool Traced(FESGContext& C, const FJsonObject& A)
{
	return (OptionalIds(A, {TEXT("source"),TEXT("instigator"),TEXT("application"),TEXT("phase")}) && IdList(A, TEXT("tags")) &&
		OptionalFields(A, EJson::Boolean, {TEXT("independent")})) || C.Fail(TEXT("invalid_cause"));
}

static bool ModifyStep(FESGContext& C, const FJsonObject& A, const FStep& Step)
{
	auto& Moves = Step.Moves;
	auto* O = FindOwner(C, A, A.HasTypedField<EJson::Array>(TEXT("parts")) && Arr(A, TEXT("parts")).IsEmpty());
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner")), Source = Str(A, TEXT("source")), Provider = C.Caller.IsEmpty() ? FString(TEXT("rules")) : C.Caller;
	const bool bSettling = Step.bSettling && Step.bAnswer;
	TArray<FString> Targets;
	if (const auto* Sources = bSettling ? Obj(*O, TEXT("sources")) : nullptr)
		if (const auto* Old = Obj(*Sources, Provider + TEXT("/") + Source))
			for (const auto& Part : Arr(*Old, TEXT("parts"))) Targets.AddUnique(Str(*Part->AsObject(), TEXT("attribute")));
	if (bSettling)
		for (const auto& Part : Arr(A, TEXT("parts")))
			if (Part && Part->Type == EJson::Object) Targets.AddUnique(Str(*Part->AsObject(), TEXT("attribute")));
	TSet<FString> Dirty;
	bool bChanged = false;
	if (!Contribute(C, *O, A, Provider, Dirty, bChanged)) return false;
	const auto Told = C.Output;
	if (bChanged)
	{
		Moves.Cause = TEXT("modifier");
		Moves.Source = Source;
		Moves.Direct = Dirty;
		if (Dirty.IsEmpty()) O->SetNumberField(TEXT("changes"), Int(*O, TEXT("changes")) + 1);
		else if (!Finish(C, OwnerId, Dirty, Step)) return false;
	}
	const auto& Owner = *Obj(*OwnerRows(C), OwnerId);
	if (bSettling) SettlementAmounts(C, A, Owner, Targets);
	else if (Step.bAnswer)
	{
		C.Output = Told;
		C.Output->SetNumberField(TEXT("generation"), Int(Owner, TEXT("generation")));
		C.Output->SetNumberField(TEXT("owner_revision"), Int(Owner, TEXT("changes")));
		C.Output->SetBoolField(TEXT("changed"), bChanged);
	}
	return true;
}

/** The report of one step that moved a pool. What the caller knows about the cause travels with it. */
static TSharedRef<FJsonObject> Report(const FJsonObject& A, const FString& Name, double Before, double After)
{
	auto E = MakeShared<FJsonObject>();
	E->SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
	E->SetStringField(TEXT("attribute"), Name);
	E->SetStringField(TEXT("source"), Str(A, TEXT("source")));
	E->SetNumberField(TEXT("before"), Before);
	E->SetNumberField(TEXT("after"), After);
	for (const TCHAR* Key : {TEXT("instigator"), TEXT("application"), TEXT("phase")})
		if (A.HasTypedField<EJson::String>(Key)) E->SetStringField(Key, Str(A, Key));
	if (A.HasTypedField<EJson::Array>(TEXT("tags"))) E->SetArrayField(TEXT("tags"), Arr(A, TEXT("tags")));
	return E;
}

static void Delta(FESGContext& C, const FJsonObject& Owner, FJsonObject& D, const TSharedRef<FJsonObject>& E)
{
	const double Before = Num(D, TEXT("amount")), Value = Num(*E, TEXT("after"));
	if (Before == Value) return;
	D.SetNumberField(TEXT("amount"), Value);
	D.RemoveField(TEXT("arrived"));
	C.Emit(TEXT("attribute_changed"), *E);
	if (Value == MinValue(D)) Emptied(C, *E, Int(Owner, TEXT("generation")));
	if (Value == Num(D, TEXT("limit"))) C.Emit(TEXT("attribute_full"), *E);
}

/** Points that open reservations keep back. Only protected ones stop a loss, the others give way. */
static double Kept(const FJsonObject& D, const TCHAR* Field)
{
	const double Units = double(Int(D, Field)), Scale = UnitScale(D);
	return Scale > 0 ? Units / Scale : Units;
}

static bool Permits(const FJsonObject& D, const TCHAR* Command)
{
	const auto& List = Arr(D, TEXT("commands"));
	return List.IsEmpty() || List.ContainsByPredicate([&](const auto& V) { return V->AsString() == Command; });
}

static bool Rebind(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner")), Name = Str(A, TEXT("attribute"));
	const auto* Known = FieldOf(*O, Name);
	if (!Known) return C.Fail(TEXT("unheld"));
	if (Str(*Known, TEXT("writer")) != TEXT("external") || Str(*Known, TEXT("provider")) != C.Caller) return C.Fail(TEXT("protected"));
	if (!A.HasField(TEXT("generation")) || Int(A, TEXT("binding")) != Int(*Known, TEXT("binding"), 1)) return C.Fail(TEXT("stale_external"));
	auto& D = Ensure(Ensure(*O, TEXT("attributes")), Name);
	D.SetNumberField(TEXT("binding"), Int(A, TEXT("binding")) + 1);
	D.SetNumberField(TEXT("revision"), 0);
	D.SetBoolField(TEXT("available"), false);
	auto E = MakeShared<FJsonObject>();
	E->SetStringField(TEXT("owner"), OwnerId);
	E->SetStringField(TEXT("attribute"), Name);
	E->SetStringField(TEXT("provider"), C.Caller);
	E->SetNumberField(TEXT("binding"), Int(D, TEXT("binding")));
	C.Emit(TEXT("attribute_rebound"), *E);
	TSet<FString> Dirty{Name};
	FMoves Moves;
	if (!Finish(C, OwnerId, Dirty, {Moves})) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("binding"), Int(*E, TEXT("binding")));
	return true;
}

static bool ChangeStep(FESGContext& C, const FJsonObject& A, const FStep& Step)
{
	auto& Moves = Step.Moves;
	auto* O = Traced(C, A) ? FindOwner(C, A) : nullptr;
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner")), Name = Str(A, TEXT("attribute"));
	if (!FieldOf(*O, Name)) return C.Fail(TEXT("unheld"));
	auto& Fields = Ensure(*O, TEXT("attributes"));
	auto& D = Ensure(Fields, Name);
	const FString Writer = Str(D, TEXT("writer"));
	const FString Op = Str(A, TEXT("op"), TEXT("add"));
	const double X = Num(A, TEXT("amount"), 1.e101);
	if (D.HasField(TEXT("formula")) || ((Writer == TEXT("domain_owned") || Writer == TEXT("external")) && Str(D, TEXT("provider")) != C.Caller)) return C.Fail(TEXT("protected"));
	Moves.Cause = TEXT("base");
	Moves.Source = Str(A, TEXT("source"));
	Moves.Direct = {Name};
	if (Writer == TEXT("external"))
	{
		if (!A.HasField(TEXT("generation")) || Int(A, TEXT("binding")) != Int(D, TEXT("binding"), 1) ||
			Op != TEXT("set") || Int(A, TEXT("revision")) <= Int(D, TEXT("revision")) || Bool(A, TEXT("predicted")) || !OptionalFields(A, EJson::Boolean, {TEXT("predicted")})) return C.Fail(TEXT("stale_external"));
		D.SetNumberField(TEXT("revision"), Int(A, TEXT("revision")));
		D.SetBoolField(TEXT("available"), true);
		if (D.HasField(TEXT("fresh_ms"))) { D.SetNumberField(TEXT("confirmed_at"), C.Now); WatchFresh(C, *O); }
		Moves.Cause = TEXT("provider");
	}
	TSet<FString> Dirty{Name};
	const double Low = MinValue(D), High = Num(D, TEXT("limit"));
	const double Before = Num(D, Pool(D) ? TEXT("amount") : TEXT("base"));
	if (!Safe(X) || !OptionalFields(A, EJson::Number, {TEXT("not_below"),TEXT("rescue")}) || !OptionalIds(A, {TEXT("op")})) return C.Fail(TEXT("invalid_amount"));
	double Result;
	if (Op == TEXT("set")) Result = X;
	else if (Op == TEXT("add")) Result = Before + X;
	else if (Op == TEXT("multiply")) Result = Before * X;
	else if (Op == TEXT("divide") && FMath::Abs(X) > 1.e-9) Result = Before / X;
	else return C.Fail(TEXT("invalid_operation"));
	if (!Safe(Result)) return C.Fail(TEXT("invalid_amount"));
	const double Minimum = Num(A, TEXT("not_below"), Low);
	if (!Safe(Minimum) || Minimum != Round(D, Minimum)) return C.Fail(TEXT("invalid_floor"));
	double Absorbed = 0, Excess = 0;
	bool bRescued = false;
	if (Pool(D))
	{
		const double Rescue = Num(A, TEXT("rescue"));
		if (A.HasField(TEXT("rescue")) && (Rescue <= 0 || Rescue > 1 || !Bounded(D))) return C.Fail(TEXT("invalid_rescue"));
		if (!Bool(D, TEXT("available"), true)) return C.Fail(TEXT("provider_unavailable"));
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
		if ((Op == TEXT("set") && !Permits(D, TEXT("set"))) || (Op != TEXT("set") && Difference && !Permits(D, Difference < 0 ? TEXT("lose") : TEXT("gain")))) return C.Fail(TEXT("protected"));
		const bool bLoss = Difference < 0;
		if (bLoss)
		{
			// From the outermost shield inwards. Each takes what it can, the rest goes on.
			TArray<FString> Chain;
			FString Next = Str(D, TEXT("absorbed_by"));
			while (const auto* Shield = Next.IsEmpty() ? nullptr : Obj(Fields, Next))
			{
				if (Chain.Num() >= 8 || Str(*Shield, TEXT("writer")) != TEXT("resource")) return C.Fail(TEXT("bad_shield"));
				Chain.Add(Next);
				Next = Str(*Shield, TEXT("absorbed_by"));
			}
			while (!Chain.IsEmpty() && Difference < 0)
			{
				const FString ShieldName = Chain.Pop();
				const auto* Seen = Obj(Fields, ShieldName);
				const double Take = Bool(*Seen, TEXT("available"), true) ? FMath::Min(-Difference, Num(*Seen, TEXT("amount")) - MinValue(*Seen) - Kept(*Seen, TEXT("protected"))) : 0;
				if (Take <= 0) continue;
				Dirty.Add(ShieldName);
				auto& Shield = Ensure(Fields, ShieldName);
				Delta(C, *O, Shield, Report(A, ShieldName, Num(Shield, TEXT("amount")), Round(Shield, Num(Shield, TEXT("amount")) - Take)));
				Difference += Take;
				Absorbed += Take;
			}
		}
		const double Floor = FMath::Min(Before, FMath::Max(FMath::Max(Minimum, Low), bLoss ? Low + Kept(D, TEXT("protected")) : Low));
		const double Wanted = Round(D, Before + Difference);
		double After = FMath::Clamp(Wanted, Floor, High);
		Excess = Wanted - After;
		if (Rescue > 0 && bLoss && Before > Low && After <= Low)
		{
			After = FMath::Clamp(Round(D, Low + Rescue * (High - Low)), Low, High);
			bRescued = After > Low;
		}
		auto E = Report(A, Name, Before, After);
		if (Excess) E->SetNumberField(TEXT("excess"), Excess);
		if (bRescued) E->SetBoolField(TEXT("rescued"), true);
		Delta(C, *O, D, E);
	}
	else
	{
		if (A.HasField(TEXT("rescue"))) return C.Fail(TEXT("invalid_rescue"));
		const double Floor = Result < Before ? FMath::Min(Before, FMath::Max(Minimum, Low)) : Low;
		D.SetNumberField(TEXT("base"), FMath::Clamp(Result, Floor, High));
	}
	if (!Finish(C, OwnerId, Dirty, Step)) return false;
	if (!Step.bAnswer) return true;
	const auto& Owner = *Obj(*OwnerRows(C), OwnerId);
	Answer(C, Owner, *FieldOf(Owner, Name));
	if (Absorbed) C.Output->SetNumberField(TEXT("absorbed"), Absorbed);
	if (Excess) C.Output->SetNumberField(TEXT("excess"), Excess);
	if (bRescued) C.Output->SetBoolField(TEXT("rescued"), true);
	return true;
}

bool Spendable(FESGContext& C, const FJsonObject& D, int64& Out)
{
	const double Low = MinValue(D), Amount = Num(D, TEXT("amount"));
	if (UnitScale(D) <= 0)
	{
		// A pool without a smallest unit pays whole points and keeps its fraction.
		Out = static_cast<int64>(FMath::FloorToDouble(FMath::Min(Amount - Low, 9007199254740991.))) - Int(D, TEXT("held"));
		return true;
	}
	const int64 Scale = Int(D, TEXT("scale"), 1);
	int64 Units = 0, Floor = 0;
	if (!PaymentUnits(Amount, Scale, Units) || !PaymentUnits(Low, Scale, Floor) ||
		(D.HasField(TEXT("units")) && Int(D, TEXT("units"), MAX_int64) != Units)) return C.Fail(TEXT("invalid_balance"));
	Out = Units - Floor - Int(D, TEXT("held"));
	return true;
}

bool Price(FESGContext& C, const FJsonObject& Owner, const FJsonObject& A, TArray<FString>& Order, TMap<FString,int64>& Totals)
{
	const auto Line = [&](const FJsonObject& L)
	{
		const auto Name = Str(L, TEXT("attribute"));
		const auto* D = FieldOf(Owner, Name);
		const int64 Cost = Int(L, TEXT("amount"));
		auto& Sum = Totals.FindOrAdd(Name);
		if (!Sum) Order.AddUnique(Name);
		if (!D || Str(*D, TEXT("writer")) != TEXT("resource") || Cost <= 0 || Cost > 9007199254740991LL - Sum) return C.Fail(TEXT("invalid_cost"));
		if (!Permits(*D, TEXT("spend"))) return C.Fail(TEXT("protected"));
		if (!Bool(*D, TEXT("available"), true)) return C.Fail(TEXT("provider_unavailable"));
		Sum += Cost;
		int64 Free = 0;
		if (!Spendable(C, *D, Free)) return false;
		if (Free < Sum) return C.Fail(TEXT("too_expensive"));
		return true;
	};
	if (!A.HasField(TEXT("costs"))) return Line(A);
	if (Arr(A, TEXT("costs")).IsEmpty()) return C.Fail(TEXT("invalid_cost"));
	for (const auto& V : Arr(A, TEXT("costs")))
	{
		if (!V || V->Type != EJson::Object) return C.Fail(TEXT("invalid_cost"));
		if (!Line(*V->AsObject())) return false;
	}
	return true;
}

static bool SpendStep(FESGContext& C, const FJsonObject& A, const FStep& Step)
{
	auto* O = Traced(C, A) ? FindOwner(C, A) : nullptr;
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner"));
	TArray<FString> Order;
	TMap<FString,int64> Totals;
	if (A.HasField(TEXT("hold")))
	{
		// The reservation already names the price. Giving it back first leaves exactly these units to pay.
		const FString Hold = Str(A, TEXT("hold"));
		const auto* Holds = Obj(*O, TEXT("holds"));
		const auto* Row = Holds && Id(Hold) ? Obj(*Holds, Hold) : nullptr;
		if (!Row) return C.Fail(TEXT("missing_hold"));
		if (A.HasField(TEXT("costs")) || A.HasField(TEXT("attribute")) || A.HasField(TEXT("amount"))) return C.Fail(TEXT("invalid_cost"));
		FJsonObject Bill;
		FList Costs;
		for (const auto& V : Arr(*Row, TEXT("costs"))) Costs.Add(MakeShared<FJsonValueObject>(Clone(*V->AsObject())));
		Bill.SetArrayField(TEXT("costs"), Costs);
		Release(C, OwnerId, *O, Hold, {});
		if (!Price(C, *O, Bill, Order, Totals)) return false;
	}
	else if (!Price(C, *O, A, Order, Totals)) return false;
	auto& Fields = Ensure(*O, TEXT("attributes"));
	TSet<FString> Dirty;
	for (const auto& Key : Order)
	{
		Dirty.Add(Key);
		auto& D = Ensure(Fields, Key);
		const double Before = Num(D, TEXT("amount"));
		double After = Before - double(Totals.FindChecked(Key));
		if (UnitScale(D) > 0)
		{
			const int64 Scale = Int(D, TEXT("scale"), 1);
			int64 Units = 0, Check = 0;
			PaymentUnits(Before, Scale, Units);
			Units -= Totals.FindChecked(Key);
			After = static_cast<double>(Units) / Scale;
			if (!PaymentUnits(After, Scale, Check) || Check != Units) return C.Fail(TEXT("invalid_balance"));
		}
		auto E = Report(A, Key, Before, After);
		E->SetStringField(TEXT("cause"), TEXT("spend"));
		Delta(C, *O, D, E);
	}
	Step.Moves.Source = Str(A, TEXT("source"));
	if (!Finish(C, OwnerId, Dirty, Step)) return false;
	if (Step.bAnswer) SettlementAmounts(C, A, *Obj(*OwnerRows(C), OwnerId), Order);
	return true;
}

static bool Change(FESGContext& C, const FJsonObject& A) { FMoves Moves; return Skipped(C, A) || ChangeStep(C, A, {Moves}); }
static bool Modify(FESGContext& C, const FJsonObject& A) { FMoves Moves; return Skipped(C, A) || ModifyStep(C, A, {Moves}); }
static bool Spend(FESGContext& C, const FJsonObject& A) { FMoves Moves; return Skipped(C, A) || SpendStep(C, A, {Moves}); }

static bool Settle(FESGContext& C, const FJsonObject& A)
{
	const auto& Steps = Arr(A, TEXT("steps"));
	if (Steps.IsEmpty() || !OptionalFields(A, EJson::Boolean, {TEXT("report")})) return C.Fail(TEXT("invalid_step"));
	const bool bReport = Bool(A, TEXT("report"));
	FList Outcomes, Misses;
	TArray<FString> Owners;
	TMap<FString,FMoves> Moves;
	auto Last = C.Output;
	// Only such a step may miss a target that is gone. Every other one belongs to the whole.
	auto Missed = [&](int32 Index)
	{
		const auto& V = Steps[Index];
		return V && V->Type == EJson::Object && Bool(*V->AsObject(), TEXT("independent")) ? Departed(C, *V->AsObject()) : FString();
	};
	int32 Final = Steps.Num() - 1;
	while (Final > 0 && !Missed(Final).IsEmpty()) --Final;
	for (int32 Index = 0; Index < Steps.Num(); ++Index)
	{
		const auto& V = Steps[Index];
		if (!V || V->Type != EJson::Object)
		{
			C.FailedStep = Index + 1;
			return C.Fail(TEXT("invalid_step"));
		}
		const auto& Step = *V->AsObject();
		const auto Op = Str(Step, TEXT("do")), OwnerId = Str(Step, TEXT("owner"));
		const int32 Prior = C.Events.Num();
		auto Row = MakeShared<FJsonObject>();
		if (bReport)
		{
			Row->SetNumberField(TEXT("step"), Index + 1);
			for (const auto* Key : {TEXT("do"), TEXT("owner"), TEXT("attribute"), TEXT("source")})
				if (Step.HasTypedField<EJson::String>(Key)) Row->SetStringField(Key, Str(Step, Key));
		}
		if (const FString Gone = Missed(Index); !Gone.IsEmpty())
		{
			auto Skip = MakeShared<FJsonObject>();
			Skip->SetNumberField(TEXT("step"), Index + 1);
			Skip->SetStringField(TEXT("owner"), OwnerId);
			Skip->SetStringField(TEXT("reason"), Gone);
			Misses.Add(MakeShared<FJsonValueObject>(Skip));
			if (bReport)
			{
				Row->SetNumberField(TEXT("events"), 0);
				Row->SetStringField(TEXT("skipped"), Gone);
				Outcomes.Add(MakeShared<FJsonValueObject>(Row));
			}
			continue;
		}
		if (!Moves.Contains(OwnerId)) Owners.Add(OwnerId);
		const FStep Now{Moves.FindOrAdd(OwnerId), true, bReport || Index == Final};
		const bool bApplied = Step.HasField(TEXT("when")) ? C.Fail(TEXT("invalid_branch")) :
			Op == TEXT("attribute_change") ? ChangeStep(C, Step, Now) :
			Op == TEXT("attribute_modify") ? ModifyStep(C, Step, Now) :
			Op == TEXT("attribute_spend") ? SpendStep(C, Step, Now) : C.Fail(TEXT("invalid_step"));
		if (!bApplied || !C.Error.IsEmpty())
		{
			C.FailedStep = Index + 1;
			return false;
		}
		Last = C.Output;
		if (bReport)
		{
			Row->SetNumberField(TEXT("events"), C.Events.Num() - Prior);
			for (const auto* Key : {TEXT("generation"), TEXT("owner_revision"), TEXT("attribute"), TEXT("amount"),
				TEXT("units"), TEXT("balances"), TEXT("available"), TEXT("absorbed"), TEXT("excess"), TEXT("rescued")})
				if (C.Output->HasField(Key)) Row->SetField(Key, C.Output->TryGetField(Key));
			Outcomes.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	// A value that several steps moved speaks once.
	for (const FString& OwnerId : Owners)
		if (const auto* Owner = OwnerRows(C) ? Obj(*OwnerRows(C), OwnerId) : nullptr) Publish(C, OwnerId, *Owner, Moves.FindChecked(OwnerId));
	C.Output = Last;
	if (bReport) C.Output->SetArrayField(TEXT("outcomes"), MoveTemp(Outcomes));
	if (!Misses.IsEmpty()) C.Output->SetArrayField(TEXT("skipped"), MoveTemp(Misses));
	return C.Error.IsEmpty();
}
}

void RegisterESGAttributeUpgrades();
void RegisterESGAttributeOwners();
void RegisterESGAttributeTravel();
void RegisterESGRelations();
void RegisterESGAttributes()
{
	RegisterESGAttributeUpgrades();
	RegisterESGAttributeOwners();
	RegisterESGAttributeTravel();
	RegisterESGRelations();
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_amount"), &ESGAttributes::Read, TEXT("ask owner:id attribute:id unheld:number? include_sources:ids? exclude_sources:ids? source_kind:id? generation:int? owner_revision:int? > amount:number limit:number? base:number? earned:number share:number? units:int? available:bool? stale_at:int? generation:int owner_revision:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_explain"), &ESGAttributes::Read, TEXT("ask owner:id attribute:id include_sources:ids? exclude_sources:ids? source_kind:id? generation:int? owner_revision:int? > amount:number limit:number? base:number? earned:number share:number? units:int? available:bool? stale_at:int? terms:array? layers:array? set:id? binding:int? generation:int owner_revision:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_reach"), &ESGAttributes::Read, TEXT("ask owner:id attribute:id amount:number include_sources:ids? exclude_sources:ids? source_kind:id? generation:int? owner_revision:int? > value:number delta:number generation:int owner_revision:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_reach_why"), &ESGAttributes::Read, TEXT("ask owner:id attribute:id amount:number include_sources:ids? exclude_sources:ids? source_kind:id? generation:int? owner_revision:int? > value:bool why:id delta:number? generation:int owner_revision:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_modify"), &ESGAttributes::Modify, TEXT("owner:id source:id parts:array until:int? partial:bool? generation:int? owner_revision:int? independent:bool? > changed:bool? removed:bool? refused:array? skipped:id? generation:int? owner_revision:int?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_rebind"), &ESGAttributes::Rebind, TEXT("owner:id attribute:id generation:int binding:int > binding:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_change"), &ESGAttributes::Change, TEXT("owner:id attribute:id amount:number op:add|multiply|divide|set? source:id? not_below:number? rescue:number? instigator:id? application:id? phase:id? tags:ids? generation:int? owner_revision:int? binding:int? revision:int? predicted:bool? independent:bool? > amount:number? absorbed:number? excess:number? rescued:bool? skipped:id? generation:int? owner_revision:int?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_spend"), &ESGAttributes::Spend, TEXT("owner:id attribute:id? amount:int? costs:array? hold:id? source:id? instigator:id? application:id? phase:id? tags:ids? generation:int? owner_revision:int? independent:bool? units:object? > amount:number? units:int? balances:array? skipped:id? generation:int? owner_revision:int?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_settle"), &ESGAttributes::Settle, TEXT("steps:steps report:bool? > amount:number? outcomes:array? skipped:array?"));
}
