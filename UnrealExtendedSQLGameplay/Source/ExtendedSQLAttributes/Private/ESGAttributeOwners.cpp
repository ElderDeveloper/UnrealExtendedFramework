// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeCore.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGRetention.h"
#include "ESGWorld.h"
#include "Hash/Blake3.h"

namespace ESGAttributes
{
static constexpr int32 MaxSources = 1024, MaxParts = 256, MaxHolds = 64, MaxLinks = 16, MaxFanOut = 512;

static const TArray<FString>& AuthoredFeatures()
{
	static const TArray<FString> Names = {TEXT("dialogue"),TEXT("director"),TEXT("dynamic_actions"),TEXT("interactions"),TEXT("items"),TEXT("loot"),
		TEXT("progression"),TEXT("quests"),TEXT("scenarios"),TEXT("simulation")};
	return Names;
}
bool AuthoredFeature(const FString& Name) { return AuthoredFeatures().Contains(Name); }
/** These modules run whatever a designer writes. None of them can be the one guard of a value. */
static bool BuiltInFeature(const FString& Name)
{
	return AuthoredFeature(Name) || Name == TEXT("rules") || Name == TEXT("attributes") || Name == TEXT("effects");
}
static bool HostOnly(FESGContext& C)
{
	return (!Restricted(C) && (C.Caller.IsEmpty() || C.Caller == TEXT("rules"))) || C.Fail(TEXT("host_only"));
}
static bool OneOf(const FJsonObject& D, const TCHAR* Field, std::initializer_list<const TCHAR*> Words)
{
	if (!D.HasField(Field)) return true;
	const FString Value = Str(D, Field);
	for (const TCHAR* Word : Words) if (Value.Equals(Word, ESearchCase::CaseSensitive)) return true;
	return false;
}
static FString Digest(const FString& Text)
{
	const FTCHARToUTF8 Bytes(*Text);
	return LexToString(FBlake3::HashBuffer(Bytes.Get(), Bytes.Length()));
}

// ---- Definitions

/** The first word of a definition that is unknown or has a value that it cannot have. */
static FString Misfit(const FJsonObject& D)
{
	struct FWord { const TCHAR* Name; bool bFits; };
	const bool bPool = Pool(D);
	const FWord Words[] = {
		{TEXT("title"), true},
		{TEXT("kind"), OneOf(D, TEXT("kind"), {TEXT("pool"),TEXT("value")})},
		{TEXT("writer"), OptionalIds(D, {TEXT("writer")})},
		{TEXT("provider"), OptionalIds(D, {TEXT("provider")})},
		{TEXT("provider_version"), OptionalIntegers(D, {TEXT("provider_version")}, 1, MAX_int32)},
		{TEXT("amount"), OptionalFields(D, EJson::Number, {TEXT("amount")}) && Safe(Num(D, TEXT("amount")))},
		{TEXT("minimum"), OptionalFields(D, EJson::Number, {TEXT("minimum")}) && Safe(Num(D, TEXT("minimum")))},
		{TEXT("maximum"), OptionalFields(D, EJson::Number, {TEXT("maximum")}) && Safe(Num(D, TEXT("maximum")))},
		{TEXT("cap_id"), OptionalIds(D, {TEXT("cap_id")})},
		{TEXT("when_cap_changes"), OneOf(D, TEXT("when_cap_changes"), {TEXT("keep_share"),TEXT("keep_amount")})},
		{TEXT("absorbed_by"), OptionalIds(D, {TEXT("absorbed_by")})},
		{TEXT("unit"), OptionalIds(D, {TEXT("unit")})},
		{TEXT("whole"), OptionalFields(D, EJson::Boolean, {TEXT("whole")})},
		{TEXT("scale"), OptionalIntegers(D, {TEXT("scale")}, 1, 1000000) && !(Bool(D, TEXT("whole")) && Int(D, TEXT("scale"), 1) > 1)},
		{TEXT("formula"), OptionalFields(D, EJson::Object, {TEXT("formula")}) && !(bPool && D.HasField(TEXT("formula")))},
		{TEXT("modifiers"), OptionalFields(D, EJson::Boolean, {TEXT("modifiers")})},
		{TEXT("selector"), OptionalIds(D, {TEXT("selector")})},
		{TEXT("selector_version"), true},
		{TEXT("tells"), OptionalFields(D, EJson::Boolean, {TEXT("tells")})},
		{TEXT("grown"), OptionalFields(D, EJson::Boolean, {TEXT("grown")})},
		{TEXT("visible"), OneOf(D, TEXT("visible"), {TEXT("all"),TEXT("holder"),TEXT("host")})},
		{TEXT("commands"), IdList(D, TEXT("commands")) && (!D.HasField(TEXT("commands")) || (bPool && !Arr(D, TEXT("commands")).IsEmpty()))},
		{TEXT("fresh_ms"), OptionalIntegers(D, {TEXT("fresh_ms")}, 1)},
		{TEXT("travels"), OneOf(D, TEXT("travels"), {TEXT("replace"),TEXT("max"),TEXT("min")})},
		{TEXT("revision"), OptionalIntegers(D, {TEXT("revision")}, 0)}};
	for (const FString& Name : World::SortedKeys(D))
	{
		if (Name.StartsWith(TEXT("_"))) continue;
		const FWord* Word = nullptr;
		for (const auto& Known_ : Words) if (Name.Equals(Known_.Name, ESearchCase::CaseSensitive)) Word = &Known_;
		if (!Word || !Word->bFits) return Name;
	}
	for (const auto& Command : Arr(D, TEXT("commands")))
		if (Command->AsString() != TEXT("gain") && Command->AsString() != TEXT("lose") && Command->AsString() != TEXT("set") && Command->AsString() != TEXT("spend")) return TEXT("commands");
	return {};
}

bool Admit(FESGContext& C, FJsonObject& Fields, FProblem* Problem)
{
	if (Fields.Values.Num() > 512) return C.Fail(TEXT("invalid_owner"));
	for (const FString& Name : World::SortedKeys(Fields))
	{
		if (Problem) Problem->Field = Name;
		if (!Id(Name) || !Obj(Fields, Name)) return C.Fail(TEXT("invalid_attribute"));
		auto& D = Ensure(Fields, Name);
		auto Refuse = [&](const FString& Detail, const TCHAR* Reason = TEXT("invalid_definition"))
		{
			if (Problem) Problem->Detail = Detail;
			return C.Fail(Reason);
		};
		if (const FString Wrong = Misfit(D); !Wrong.IsEmpty()) return Refuse(Wrong);
		if (const auto* Formula = Obj(D, TEXT("formula")); Formula && !ValidFormula(*Formula)) return Refuse(TEXT("formula"), TEXT("invalid_formula"));
		const FString Writer = Str(D, TEXT("writer"), Pool(D) ? TEXT("resource") : TEXT("open"));
		const bool bOwned = Writer == TEXT("domain_owned") || Writer == TEXT("external");
		if (Pool(D) ? Writer != TEXT("resource") : Writer != TEXT("open") && !bOwned) return Refuse(TEXT("writer"));
		if (!ValidSelector(D)) return Refuse(TEXT("selector"));
		if (bOwned ? !Id(Str(D, TEXT("provider"))) || BuiltInFeature(Str(D, TEXT("provider"))) : D.HasField(TEXT("provider"))) return Refuse(TEXT("provider"));
		if (bOwned && D.HasField(TEXT("formula"))) return Refuse(TEXT("formula"));
		if (D.HasField(TEXT("travels")) && (bOwned || D.HasField(TEXT("formula")))) return Refuse(TEXT("travels"));
		if (D.HasField(TEXT("fresh_ms")) && Writer != TEXT("external")) return Refuse(TEXT("fresh_ms"));
		// Titles and notes belong to the catalog.
		D.RemoveField(TEXT("title"));
		for (auto It = D.Values.CreateIterator(); It; ++It) if (FString(*It.Key()).StartsWith(TEXT("_"))) It.RemoveCurrent();
		D.SetNumberField(TEXT("changes"), 0);
		D.SetBoolField(TEXT("available"), Writer != TEXT("external") || D.HasField(TEXT("amount")));
		if (Writer == TEXT("external")) D.SetNumberField(TEXT("binding"), 1);
		if (D.HasField(TEXT("fresh_ms")) && D.HasField(TEXT("amount"))) D.SetNumberField(TEXT("confirmed_at"), C.Now);
		D.SetStringField(TEXT("writer"), Writer);
		D.SetNumberField(TEXT("base"), Num(D, TEXT("amount")));
		D.SetNumberField(TEXT("initial"), Num(D, TEXT("amount")));
		TArray<FString> Shields;
		FString Link = Name;
		while (const auto* Next = Link.IsEmpty() ? nullptr : Obj(Fields, Link))
		{
			const bool bLoop = Shields.Contains(Link);
			Shields.Add(Link);
			if (bLoop || Shields.Num() > 9 || (Shields.Num() > 1 && (!Pool(*Next) || !Pool(D) || Bool(*Next, TEXT("whole")) != Bool(D, TEXT("whole"))
				|| Str(*Next, TEXT("unit")) != Str(D, TEXT("unit")) || Int(*Next, TEXT("scale")) != Int(D, TEXT("scale")))))
			{
				if (Problem) Problem->Path = Shields;
				return Refuse(TEXT("absorbed_by"), TEXT("bad_shield"));
			}
			Link = Str(*Next, TEXT("absorbed_by"));
		}
	}
	if (Problem) Problem->Field.Reset();
	return true;
}

static const FJsonObject* CatalogRow(const FESGContext& C, const TCHAR* Family, const FString& Key)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Rows = State && Id(Key) ? Obj(*State, Family) : nullptr;
	return Rows ? Obj(*Rows, Key) : nullptr;
}

/** Points of a curve, [[1, 100], [50, 300]]. Between two of them the amount grows evenly, beyond the last one it stays. */
static bool ValidCurve(const TSharedPtr<FJsonValue>& V)
{
	if (!V || V->Type != EJson::Array || V->AsArray().IsEmpty() || V->AsArray().Num() > 256) return false;
	double Before = -MAX_dbl;
	for (const auto& Point : V->AsArray())
	{
		if (!Point || Point->Type != EJson::Array || Point->AsArray().Num() != 2) return false;
		for (const auto& Part : Point->AsArray()) if (!Part || Part->Type != EJson::Number || !FMath::IsFinite(Part->AsNumber())) return false;
		if (Point->AsArray()[0]->AsNumber() <= Before) return false;
		Before = Point->AsArray()[0]->AsNumber();
	}
	return true;
}
static double AtLevel(const FList& Points, double Level)
{
	auto X = [&](int32 I) { return Points[I]->AsArray()[0]->AsNumber(); };
	auto Y = [&](int32 I) { return Points[I]->AsArray()[1]->AsNumber(); };
	if (Level <= X(0)) return Y(0);
	for (int32 I = 1; I < Points.Num(); ++I) if (Level <= X(I)) return FMath::Lerp(Y(I - 1), Y(I), (Level - X(I - 1)) / (X(I) - X(I - 1)));
	return Y(Points.Num() - 1);
}

/** The attributes that an owner of this set holds, and what an owner of an earlier version needs to follow. */
static bool Compile(FESGContext& C, const FString& SetId, const FJsonObject* Own, int64 Level, TSharedRef<FJsonObject>& Fields, TSharedRef<FJsonObject>& Policy, FJsonObject& Stamp, FProblem* Problem)
{
	const auto* Set = CatalogRow(C, TEXT("sets"), SetId);
	if (!Set) return C.Fail(TEXT("unknown_set"));
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* Definitions = Obj(*State, TEXT("definitions"));
	auto Amounts = Obj(*Set, TEXT("amounts")) ? Clone(*Obj(*Set, TEXT("amounts"))) : MakeShared<FJsonObject>();
	// The first level has the plain amounts. Above it a curve says what they have become.
	TSet<FString> Grown;
	if (const auto* Curves = Level > 1 ? Obj(*Set, TEXT("by_level")) : nullptr)
		for (const auto& Pair : Curves->Values)
			if (Amounts->HasField(Pair.Key) && !(Own && Own->HasField(Pair.Key)))
			{
				Amounts->SetNumberField(Pair.Key, AtLevel(Pair.Value->AsArray(), double(Level)));
				Grown.Add(FString(*Pair.Key));
			}
	if (Own) for (const auto& Pair : Own->Values) Amounts->SetField(Pair.Key, Pair.Value);
	int64 Version = Int(*Set, TEXT("version"));
	Fields = MakeShared<FJsonObject>();
	Policy = MakeShared<FJsonObject>();
	auto Take = [&](const FString& Name)
	{
		const auto* Row = CatalogRow(C, TEXT("definitions"), Name);
		const auto Amount = Amounts->TryGetField(Name);
		if (!Row || Bool(*Row, TEXT("retired")) || (Amount && Amount->Type != EJson::Number))
		{
			if (Problem) Problem->Field = Name;
			return C.Fail(Row && !Bool(*Row, TEXT("retired")) ? TEXT("invalid_amount") : TEXT("unknown_attribute"));
		}
		auto D = Clone(*Row);
		for (const TCHAR* Field : {TEXT("version"),TEXT("was"),TEXT("retired"),TEXT("transfer_from")}) D->RemoveField(Field);
		if (Amount) D->SetField(TEXT("amount"), Amount);
		// Between two points of a curve lies no whole number. It is rounded where it is read, and it keeps to the bounds.
		if (Grown.Contains(Name)) D->SetBoolField(TEXT("grown"), true);
		Fields->SetObjectField(Name, D);
		Version = FMath::Max(Version, Int(*Row, TEXT("version")));
		for (const auto& Former : Arr(*Row, TEXT("was"))) Ensure(*Policy, TEXT("rename")).SetStringField(Former->AsString(), Name);
		if (Row->HasField(TEXT("transfer_from"))) Ensure(*Policy, TEXT("transfer_from")).SetStringField(Name, Str(*Row, TEXT("transfer_from")));
		return true;
	};
	for (const FString& Name : World::SortedKeys(*Amounts)) if (!Take(Name)) return false;
	for (const auto& V : Arr(*Set, TEXT("holds"))) if (!Fields->HasField(V->AsString()) && !Take(V->AsString())) return false;
	const auto& Without = Arr(*Set, TEXT("without"));
	// A pool comes with its cap and a derived value with its input, unless the set says no.
	for (bool bMore = Definitions != nullptr; bMore;)
	{
		bMore = false;
		for (const FString& Name : World::SortedKeys(*Definitions))
		{
			const auto& Row = *Obj(*Definitions, Name);
			const auto* Formula = Obj(Row, TEXT("formula"));
			const FString Input = Formula && !Formula->HasField(TEXT("of")) ? Str(*Formula, TEXT("attribute")) : Str(Row, TEXT("cap_id"));
			if (Input.IsEmpty() || !Fields->HasField(Input) || Fields->HasField(Name) || Bool(Row, TEXT("retired")) ||
				Without.ContainsByPredicate([&](const auto& V) { return V->AsString() == Name; })) continue;
			if (!Take(Name)) return false;
			bMore = true;
		}
	}
	FList Retired = Arr(*Set, TEXT("retire"));
	const auto* Renamed = Obj(*Policy, TEXT("rename"));
	if (Definitions)
		for (const auto& Pair : Definitions->Values)
			if (Bool(*Pair.Value->AsObject(), TEXT("retired")) && !(Renamed && Renamed->HasField(Pair.Key))) Retired.Add(MakeShared<FJsonValueString>(*Pair.Key));
	Policy->SetArrayField(TEXT("retire"), Retired);
	if (Bool(*Set, TEXT("only"))) Policy->SetBoolField(TEXT("only"), true);
	Stamp.SetStringField(TEXT("set_id"), SetId);
	Stamp.SetNumberField(TEXT("set_version"), Version);
	Stamp.SetStringField(TEXT("set_hash"), Digest(Json(*Fields) + Json(*Policy)));
	if (Own && Own->Values.Num()) Stamp.SetObjectField(TEXT("set_amounts"), Clone(*Own));
	return true;
}

/** Calculate a new owner. Bonuses of its first moment count before a linked pool fills. */
static bool Seat(FESGContext& C, FJsonObject& Owner, const FJsonObject& A, FProblem* Problem)
{
	if (!Admit(C, Ensure(Owner, TEXT("attributes")), Problem)) return false;
	const auto& Sources = Arr(A, TEXT("sources"));
	if (Sources.Num() > MaxLinks || !OptionalFields(A, EJson::Array, {TEXT("sources")})) return C.Fail(TEXT("invalid_source"));
	if (Sources.IsEmpty()) return Resolve(C, Owner, EPass::Check, nullptr, nullptr, Problem);
	const auto Plain = Clone(Owner);
	if (!Resolve(C, *Plain, EPass::Check, nullptr, nullptr, Problem)) return false;
	TSet<FString> Targets;
	bool bChanged = false;
	for (const auto& V : Sources)
		if (!V || V->Type != EJson::Object || !Contribute(C, Owner, *V->AsObject(), C.Caller.IsEmpty() ? FString(TEXT("rules")) : C.Caller, Targets, bChanged)) return C.Fail(TEXT("invalid_source"));
	return Resolve(C, Owner, EPass::Fill, nullptr, nullptr, Problem);
}

// ---- Links between owners

static bool BindLinks(FESGContext& C, const FString& OwnerId, FJsonObject& Owner, const FJsonObject& Links)
{
	auto Bound = MakeShared<FJsonObject>();
	const auto* Owners = OwnerRows(C);
	if (Links.Values.Num() > MaxLinks) return C.Fail(TEXT("invalid_link"));
	for (const FString& Role : World::SortedKeys(Links))
	{
		const FString Partner = Str(Links, Role);
		const auto* Row = Owners && Id(Partner) ? Obj(*Owners, Partner) : nullptr;
		if (!Id(Role) || !Row || Partner == OwnerId) return C.Fail(TEXT("invalid_link"));
		auto& Link = Ensure(*Bound, Role);
		Link.SetStringField(TEXT("owner"), Partner);
		Link.SetNumberField(TEXT("generation"), Int(*Row, TEXT("generation")));
	}
	if (Bound->Values.IsEmpty()) Owner.RemoveField(TEXT("links"));
	else Owner.SetObjectField(TEXT("links"), Bound);
	return true;
}

/** Follow the inputs of one value through its owners. False for a loop or a path that is too long. */
static bool Traceable(const FESGContext& C, FString OwnerId, FString Name, TArray<FString>& Path)
{
	while (Path.Num() <= MaxPath)
	{
		const FString Node = OwnerId + TEXT("/") + Name;
		const bool bLoop = Path.Contains(Node);
		Path.Add(Node);
		if (bLoop) return false;
		const auto* Owner = Obj(*OwnerRows(C), OwnerId);
		const auto* D = Owner ? FieldOf(*Owner, Name) : nullptr;
		const auto* Formula = D ? Obj(*D, TEXT("formula")) : nullptr;
		if (Formula && Formula->HasField(TEXT("of")))
		{
			const auto* Links = Obj(*Owner, TEXT("links"));
			const auto* Link = Links ? Obj(*Links, Str(*Formula, TEXT("of"))) : nullptr;
			if (!Link) return true;
			OwnerId = Str(*Link, TEXT("owner"));
		}
		if (!Formula && (!D || !D->HasField(TEXT("cap_id")))) return true;
		Name = Str(Formula ? *Formula : *D, Formula ? TEXT("attribute") : TEXT("cap_id"));
	}
	return false;
}

bool Wire(FESGContext& C, const FString& OwnerId, bool bAdd, TSet<FString>& Readers, bool* bLater)
{
	auto& Owners = Ensure(C.State(TEXT("attributes")), TEXT("owners"));
	const auto* Owner = Obj(Owners, OwnerId);
	const auto* Links = Owner ? Obj(*Owner, TEXT("links")) : nullptr;
	const auto* Fields = Links ? Obj(*Owner, TEXT("attributes")) : nullptr;
	if (!Fields) return true;
	for (const FString& Name : World::SortedKeys(*Fields))
	{
		const auto* Formula = Obj(*Obj(*Fields, Name), TEXT("formula"));
		const auto* Link = Formula && Formula->HasField(TEXT("of")) ? Obj(*Links, Str(*Formula, TEXT("of"))) : nullptr;
		if (!Link) continue;
		const FString Partner = Str(*Link, TEXT("owner")), Input = Str(*Formula, TEXT("attribute")), Edge = OwnerId + TEXT("/") + Name;
		Readers.Add(Name);
		if (!Obj(Owners, Partner)) continue;
		auto& Row = Ensure(Owners, Partner);
		if (!Obj(Row, TEXT("readers"))) IndexReaders(Row);
		auto& Index = Ensure(Row, TEXT("readers"));
		if (bAdd)
		{
			if (!FieldOf(Row, Input))
			{
				if (!bLater) return C.Fail(TEXT("bad_dependency"));
				*bLater = true;
				continue;
			}
			TArray<FString> Path;
			if (!Traceable(C, OwnerId, Name, Path))
			{
				UE_LOG(LogExtendedSQLGameplay, Log, TEXT("Attribute link refused: %s"), *FString::Join(Path, TEXT(" -> ")));
				return C.Fail(TEXT("bad_dependency"));
			}
			auto& Edges = Ensure(Index, Input);
			Edges.SetBoolField(Edge, true);
			if (Edges.Values.Num() > MaxFanOut) return C.Fail(TEXT("fan_out_limit"));
		}
		else if (Obj(Index, Input))
		{
			auto& Edges = Ensure(Index, Input);
			Edges.RemoveField(Edge);
			if (Edges.Values.IsEmpty()) Index.RemoveField(Input);
		}
	}
	return true;
}

// ---- Owners

/** Tell the caller which attribute and which word of it is wrong, or the way around a loop. */
static bool Explain(FESGContext& C, const FString& Place, const FProblem& Problem)
{
	C.Where = Place;
	for (const FString& Part : {Problem.Field, Problem.Detail}) if (!Part.IsEmpty()) C.Where += TEXT(".") + Part;
	if (Problem.Path.Num() > 1) C.Where += TEXT(" ") + FString::Join(Problem.Path, TEXT(" -> "));
	return false;
}

static bool Add(FESGContext& C, const FJsonObject& A)
{
	const FString OwnerId = Str(A, TEXT("owner"));
	auto& State = C.State(TEXT("attributes"));
	auto& Owners = Ensure(State, TEXT("owners"));
	const auto* Schema = Obj(A, TEXT("attributes"));
	if (!Id(OwnerId) || Owners.HasField(OwnerId) || (Schema != nullptr) == A.HasField(TEXT("set")) || !OptionalIds(A, {TEXT("player"),TEXT("area")}) ||
		!OptionalFields(A, EJson::Object, {TEXT("links"),TEXT("amounts")}) || (Schema && (A.HasField(TEXT("amounts")) || A.HasField(TEXT("level")))) ||
		!OptionalIntegers(A, {TEXT("level")}, 1, MAX_int32)) return C.Fail(TEXT("invalid_owner"));
	auto O = MakeShared<FJsonObject>();
	auto Fields = MakeShared<FJsonObject>(), Policy = MakeShared<FJsonObject>();
	FProblem Problem;
	if (Schema) Fields = Clone(*Schema);
	else if (!Compile(C, Str(A, TEXT("set")), Obj(A, TEXT("amounts")), Int(A, TEXT("level"), 1), Fields, Policy, *O, &Problem)) return Explain(C, OwnerId, Problem);
	if (Int(A, TEXT("level"), 1) > 1) O->SetNumberField(TEXT("level"), Int(A, TEXT("level")));
	O->SetObjectField(TEXT("attributes"), Fields);
	O->SetObjectField(TEXT("sources"), MakeShared<FJsonObject>());
	O->SetNumberField(TEXT("generation"), Int(State, TEXT("serial")) + 1);
	for (const TCHAR* Key : {TEXT("player"),TEXT("area")}) if (A.HasField(Key)) O->SetStringField(Key, Str(A, Key));
	if (const auto* Links = Obj(A, TEXT("links")); Links && !BindLinks(C, OwnerId, *O, *Links)) return false;
	if (!Seat(C, *O, A, &Problem)) return Explain(C, OwnerId, Problem);
	Owners.SetObjectField(OwnerId, O);
	State.SetNumberField(TEXT("serial"), Int(*O, TEXT("generation")));
	TSet<FString> Readers;
	WatchFresh(C, *O);
	if (!Wire(C, OwnerId, true, Readers) || !Unpack(C, OwnerId)) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	return true;
}

static bool Repair(FESGContext& C, const FString& OwnerId, bool bSession, bool& bWorked);
/** Who plays this owner, where it stands and whom its formulas follow. Its identity and its numbers stay. With another
 * level its set gives other amounts. What it has earned stays, and a pool keeps its share. */
static bool SetOwner(FESGContext& C, const FJsonObject& A)
{
	if (Restricted(C)) return C.Fail(TEXT("host_only"));
	auto* O = FindOwner(C, A);
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner"));
	if (!OptionalIds(A, {TEXT("player"),TEXT("area")}) || !IdList(A, TEXT("clear")) || !OptionalFields(A, EJson::Object, {TEXT("links")}) ||
		!OptionalIntegers(A, {TEXT("level")}, 1, MAX_int32) || (A.HasField(TEXT("level")) && !O->HasField(TEXT("set_id")))) return C.Fail(TEXT("invalid_owner"));
	bool bChanged = false;
	if (const int64 Level = Int(A, TEXT("level"), Int(*O, TEXT("level"), 1)); Level != Int(*O, TEXT("level"), 1))
	{
		if (Level > 1) O->SetNumberField(TEXT("level"), Level);
		else O->RemoveField(TEXT("level"));
		if (!Repair(C, OwnerId, false, bChanged)) return false;
		O = &Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
		bChanged = true;
	}
	for (const TCHAR* Key : {TEXT("player"),TEXT("area")})
	{
		const bool bClear = Arr(A, TEXT("clear")).ContainsByPredicate([&](const auto& V) { return V->AsString() == Key; });
		if (bClear && A.HasField(Key)) return C.Fail(TEXT("invalid_owner"));
		const FString Next = bClear ? FString() : Str(A, Key, Str(*O, Key));
		if (Next == Str(*O, Key)) continue;
		if (Next.IsEmpty()) O->RemoveField(Key);
		else O->SetStringField(Key, Next);
		bChanged = true;
	}
	if (const auto* Links = Obj(A, TEXT("links")))
	{
		TSet<FString> Readers;
		if (!Wire(C, OwnerId, false, Readers) || !BindLinks(C, OwnerId, *O, *Links) || !Wire(C, OwnerId, true, Readers)) return false;
		FMoves Moves;
		if (!Readers.IsEmpty() && !Recalculate(C, OwnerId, &Readers, Moves)) return false;
		O = &Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
		Publish(C, OwnerId, *O, Moves);
		GiveWay(C, OwnerId, *O);
		bChanged = true;
	}
	if (bChanged)
	{
		O->SetNumberField(TEXT("changes"), Int(*O, TEXT("changes")) + 1);
		FJsonObject E;
		E.SetStringField(TEXT("owner"), OwnerId);
		E.SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
		for (const TCHAR* Key : {TEXT("player"),TEXT("area")}) if (O->HasField(Key)) E.SetStringField(Key, Str(*O, Key));
		C.Emit(TEXT("attribute_owner_changed"), E);
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	C.Output->SetNumberField(TEXT("owner_revision"), Int(*O, TEXT("changes")));
	C.Output->SetBoolField(TEXT("changed"), bChanged);
	return C.Error.IsEmpty();
}

static bool Remove(FESGContext& C, const FJsonObject& A)
{
	const FString OwnerId = Str(A, TEXT("owner")), Gone = Departed(C, A);
	// An owner without its set is kept for the day when the set is back. Only a host that gives it up in so many words
	// removes it, never an ordinary farewell.
	if (!OptionalFields(A, EJson::Boolean, {TEXT("discard")})) return C.Fail(TEXT("invalid_owner"));
	if (!Gone.IsEmpty() && (Gone != TEXT("missing_set") || !Bool(A, TEXT("discard")) || Restricted(C))) return C.Fail(Gone);
	const auto& Row = *Obj(*OwnerRows(C), OwnerId);
	if (A.HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) != Int(Row, TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
	if (A.HasField(TEXT("owner_revision")) && Int(A, TEXT("owner_revision"), -1) != Int(Row, TEXT("changes"))) return C.Fail(TEXT("stale_attribute"));
	if (const auto* Effects = Obj(*C.Root, TEXT("effects")))
		if (const auto* Live = Obj(*Effects, TEXT("live")))
			for (const auto& E : Live->Values)
				if (Str(*E.Value->AsObject(), TEXT("owner")) == OwnerId) return C.Fail(TEXT("active_effects"));
	TSet<FString> Own;
	if (!Wire(C, OwnerId, false, Own)) return false;
	// What its followers read is gone, so their values are unknown until the host links them to somebody else.
	Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId).SetObjectField(TEXT("attributes"), MakeShared<FJsonObject>());
	if (!WakeReaders(C, OwnerId)) return false;
	Ensure(C.State(TEXT("attributes")), TEXT("owners")).RemoveField(OwnerId);
	ForgetBonds(C, OwnerId);
	C.Output = MakeShared<FJsonObject>();
	return C.Error.IsEmpty();
}

// ---- Contributions of a source

bool Contribute(FESGContext& C, FJsonObject& Owner, const FJsonObject& A, const FString& Provider, TSet<FString>& Targets, bool& bChanged)
{
	const FString Source = Str(A, TEXT("source")), Key = Provider + TEXT("/") + Source;
	const bool bPartial = Bool(A, TEXT("partial"));
	const int64 Until = Int(A, TEXT("until"), -1);
	if (!Id(Source) || !Id(Provider) || !A.HasTypedField<EJson::Array>(TEXT("parts")) || Arr(A, TEXT("parts")).Num() > MaxParts ||
		!OptionalFields(A, EJson::Boolean, {TEXT("partial")}) || (A.HasField(TEXT("until")) && Until <= C.Now)) return C.Fail(TEXT("invalid_source"));
	const auto* Rows = Obj(Owner, TEXT("sources"));
	TArray<FString> Old;
	if (Rows && Rows->HasField(Key)) Old.Add(Key);
	if (Rows && Provider == TEXT("rules"))
		for (const FString& Feature : AuthoredFeatures())
			if (const auto* Row = Obj(*Rows, Feature + TEXT("/") + Source); Row && !Bool(*Row, TEXT("native"))) Old.Add(Feature + TEXT("/") + Source);

	FList Parts, Refused;
	TSet<FString> Keys, Mine;
	auto Drop = [&](const FJsonObject& P, const FString& Reason)
	{
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("key"), Str(P, TEXT("key")));
		Row->SetStringField(TEXT("attribute"), Str(P, TEXT("attribute")));
		Row->SetStringField(TEXT("reason"), Reason);
		Refused.Add(MakeShared<FJsonValueObject>(Row));
	};
	for (const auto& Part : Arr(A, TEXT("parts")))
	{
		if (!Part || Part->Type != EJson::Object) return C.Fail(TEXT("invalid_part"));
		const auto& P = *Part->AsObject();
		const auto Name = Str(P, TEXT("attribute")), Member = Str(P, TEXT("key")), Op = Str(P, TEXT("op"));
		const auto* D = FieldOf(Owner, Name);
		const double Value = Num(P, TEXT("amount"), 1.e101);
		const bool bAllowed = D && Str(*D, TEXT("writer")) == TEXT("open") && Bool(*D, TEXT("modifiers"), true);
		if (!bAllowed && !bPartial) return C.Fail(TEXT("protected"));
		if (!Id(Member) || Keys.Contains(Member) || !Safe(Value) || !OptionalIntegers(P, {TEXT("layer")})
			|| (Op == TEXT("divide") && FMath::Abs(Value) <= 1.e-9)
			|| (Op != TEXT("divide") && Op != TEXT("multiply") && Op != TEXT("add") && Op != TEXT("percent")
				&& Op != TEXT("percent_less") && Op != TEXT("add_last") && Op != TEXT("set"))) return C.Fail(TEXT("invalid_part"));
		Keys.Add(Member);
		if (!bAllowed) { Drop(P, TEXT("protected")); continue; }
		Parts.Add(Part);
		Mine.Add(Name);
	}

	C.Output = MakeShared<FJsonObject>();
	const auto* Held = Old.IsEmpty() ? nullptr : Obj(*Rows, Old[0]);
	bool bSame = Held && Old.Num() == 1 && Old[0] == Key && Int(*Held, TEXT("until"), -1) == Until && Arr(*Held, TEXT("parts")).Num() == Parts.Num();
	for (int32 I = 0; bSame && I < Parts.Num(); ++I) bSame = Same(*Parts[I], *Arr(*Held, TEXT("parts"))[I]);
	if (Parts.IsEmpty()) C.Output->SetBoolField(TEXT("removed"), Held != nullptr);
	if ((bSame && !Parts.IsEmpty()) || (Parts.IsEmpty() && !Held))
	{
		if (!Refused.IsEmpty()) C.Output->SetArrayField(TEXT("refused"), Refused);
		return true;
	}
	int64 Sequence = Held ? Int(*Held, TEXT("sequence")) : 0;
	TSet<FString> Former;
	for (const FString& Row : Old)
		for (const auto& Part : Arr(*Obj(*Rows, Row), TEXT("parts"))) Former.Add(Str(*Part->AsObject(), TEXT("attribute")));
	auto& Sources = Ensure(Owner, TEXT("sources"));
	for (const FString& Row : Old) Sources.RemoveField(Row);
	auto Store = [&]()
	{
		Sources.RemoveField(Key);
		if (Parts.IsEmpty()) return;
		auto& Set = Ensure(Sources, Key);
		Set.SetNumberField(TEXT("sequence"), Sequence);
		Set.SetArrayField(TEXT("parts"), Parts);
		if (Until >= 0) Set.SetNumberField(TEXT("until"), Until);
		// Authored steps of such a feature write as rules, so this one is its own work.
		if (AuthoredFeature(Provider)) Set.SetBoolField(TEXT("native"), true);
	};
	if (!Parts.IsEmpty())
	{
		if (Sources.Values.Num() >= MaxSources) return C.Fail(TEXT("source_limit"));
		if (!Sequence)
		{
			// A refresh keeps its place. A fresh grant goes last.
			Sequence = Int(Owner, TEXT("sequence")) + 1;
			Owner.SetNumberField(TEXT("sequence"), Sequence);
		}
		Store();
		if (bPartial)
			for (const FString& Name : Mine.Array())
			{
				if (Folds(Owner, Name)) continue;
				for (int32 I = Parts.Num() - 1; I >= 0; --I)
					if (const auto& P = *Parts[I]->AsObject(); Str(P, TEXT("attribute")) == Name) { Drop(P, TEXT("invalid_magnitude")); Parts.RemoveAt(I); }
				Store();
			}
		if (Until >= 0 && !Parts.IsEmpty())
		{
			Owner.SetNumberField(TEXT("ends_at"), FMath::Min(Until, Int(Owner, TEXT("ends_at"), Until)));
			WakeBy(C, Until);
		}
	}
	if (!Refused.IsEmpty()) C.Output->SetArrayField(TEXT("refused"), Refused);
	Mine.Append(Former);
	for (const FString& Name : Mine) if (FieldOf(Owner, Name)) Targets.Add(Name);
	bChanged = true;
	return true;
}

// ---- Reservations

void Release(FESGContext& C, const FString& OwnerId, FJsonObject& Owner, const FString& Hold, const FString& Why)
{
	auto& Holds = Ensure(Owner, TEXT("holds"));
	const auto Row = Clone(*Obj(Holds, Hold));
	for (const auto& V : Arr(*Row, TEXT("costs")))
	{
		const auto& Cost = *V->AsObject();
		const FString Name = Str(Cost, TEXT("attribute"));
		if (!FieldOf(Owner, Name)) continue;
		auto& D = Ensure(Ensure(Owner, TEXT("attributes")), Name);
		for (const TCHAR* Field : {TEXT("held"),TEXT("protected")})
		{
			if (!D.HasField(Field) || (Field[0] == 'p' && !Bool(*Row, TEXT("protected")))) continue;
			const int64 Left = Int(D, Field) - Int(Cost, TEXT("amount"));
			if (Left > 0) D.SetNumberField(Field, Left);
			else D.RemoveField(Field);
		}
		D.SetNumberField(TEXT("changes"), Int(D, TEXT("changes")) + 1);
	}
	Holds.RemoveField(Hold);
	if (Holds.Values.IsEmpty()) Owner.RemoveField(TEXT("holds"));
	Owner.SetNumberField(TEXT("changes"), Int(Owner, TEXT("changes")) + 1);
	if (Why.IsEmpty()) return;
	FJsonObject E;
	E.SetStringField(TEXT("owner"), OwnerId);
	E.SetStringField(TEXT("hold"), Hold);
	E.SetStringField(TEXT("reason"), Why);
	C.Emit(TEXT("attribute_released"), E);
}

void GiveWay(FESGContext& C, const FString& OwnerId, FJsonObject& Owner)
{
	while (const auto* Holds = Obj(Owner, TEXT("holds")))
	{
		FString Pick;
		int64 Rank = -1;
		for (const auto& Hold : Holds->Values)
		{
			const auto& Row = *Hold.Value->AsObject();
			bool bShort = false;
			for (const auto& V : Arr(Row, TEXT("costs")))
			{
				const auto* D = FieldOf(Owner, Str(*V->AsObject(), TEXT("attribute")));
				int64 Free = 0;
				if (D && !Spendable(C, *D, Free)) return;
				bShort |= !D || Free < 0;
			}
			// The youngest goes first, a protected one only when nothing else is left to give.
			const int64 Order = Int(Row, TEXT("sequence")) + (Bool(Row, TEXT("protected")) ? 0 : 1LL << 52);
			if (bShort && Order > Rank) { Rank = Order; Pick = Hold.Key; }
		}
		if (Pick.IsEmpty()) return;
		Release(C, OwnerId, Owner, Pick, TEXT("uncovered"));
		if (!C.Error.IsEmpty()) return;
	}
}

static bool Hold(FESGContext& C, const FJsonObject& A)
{
	auto* O = FindOwner(C, A);
	if (!O) return false;
	const FString OwnerId = Str(A, TEXT("owner")), Key = Str(A, TEXT("hold"));
	const auto* Holds = Obj(*O, TEXT("holds"));
	const int64 Until = Int(A, TEXT("until"), -1);
	if (!Id(Key) || !OptionalFields(A, EJson::Boolean, {TEXT("protected")}) || (A.HasField(TEXT("until")) && Until <= C.Now)) return C.Fail(TEXT("invalid_hold"));
	if (Holds && Holds->HasField(Key)) return C.Fail(TEXT("hold_exists"));
	if (Holds && Holds->Values.Num() >= MaxHolds) return C.Fail(TEXT("hold_limit"));
	TArray<FString> Order;
	TMap<FString,int64> Totals;
	if (!Price(C, *O, A, Order, Totals)) return false;
	const bool bProtected = Bool(A, TEXT("protected"));
	FList Costs;
	auto Units = MakeShared<FJsonObject>();
	auto& Fields = Ensure(*O, TEXT("attributes"));
	for (const FString& Name : Order)
	{
		const int64 Cost = Totals.FindChecked(Name);
		auto& D = Ensure(Fields, Name);
		D.SetNumberField(TEXT("held"), Int(D, TEXT("held")) + Cost);
		if (bProtected) D.SetNumberField(TEXT("protected"), Int(D, TEXT("protected")) + Cost);
		D.SetNumberField(TEXT("changes"), Int(D, TEXT("changes")) + 1);
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("attribute"), Name);
		Row->SetNumberField(TEXT("amount"), Cost);
		Costs.Add(MakeShared<FJsonValueObject>(Row));
		Units->SetNumberField(Name, Cost);
	}
	O->SetNumberField(TEXT("sequence"), Int(*O, TEXT("sequence")) + 1);
	auto& Row = Ensure(Ensure(*O, TEXT("holds")), Key);
	Row.SetNumberField(TEXT("sequence"), Int(*O, TEXT("sequence")));
	Row.SetArrayField(TEXT("costs"), Costs);
	if (bProtected) Row.SetBoolField(TEXT("protected"), true);
	if (Until >= 0)
	{
		Row.SetNumberField(TEXT("until"), Until);
		O->SetNumberField(TEXT("ends_at"), FMath::Min(Until, Int(*O, TEXT("ends_at"), Until)));
		WakeBy(C, Until);
	}
	O->SetNumberField(TEXT("changes"), Int(*O, TEXT("changes")) + 1);
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("owner"), OwnerId);
	C.Output->SetStringField(TEXT("hold"), Key);
	C.Output->SetObjectField(TEXT("units"), Units);
	C.Emit(TEXT("attribute_held"), *C.Output);
	C.Output->SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	C.Output->SetNumberField(TEXT("owner_revision"), Int(*O, TEXT("changes")));
	return C.Error.IsEmpty();
}

static bool Unhold(FESGContext& C, const FJsonObject& A)
{
	// Whoever withdraws an offer can do so while an owner waits for its set. The units come back with the set.
	auto* O = FindOwner(C, A, true);
	if (!O) return false;
	const FString Key = Str(A, TEXT("hold"));
	if (!Id(Key)) return C.Fail(TEXT("invalid_hold"));
	const auto* Holds = Obj(*O, TEXT("holds"));
	// It may have ended meanwhile. The release of an offer must succeed all the same.
	const bool bHeld = Holds && Holds->HasField(Key);
	if (bHeld) Release(C, Str(A, TEXT("owner")), *O, Key, TEXT("released"));
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetBoolField(TEXT("released"), bHeld);
	return C.Error.IsEmpty();
}

// ---- What ends by itself

void WakeBy(FESGContext& C, int64 Due)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	if (!State || !State->HasField(TEXT("wake_at")) || Int(*State, TEXT("wake_at")) > Due) C.State(TEXT("attributes")).SetNumberField(TEXT("wake_at"), Due);
}

/** The moment from which a value counts as unconfirmed again, or -1. */
static int64 StaleAt(const FJsonObject& D)
{
	return D.HasField(TEXT("fresh_ms")) && D.HasField(TEXT("confirmed_at")) && Bool(D, TEXT("available")) ? Int(D, TEXT("confirmed_at")) + Int(D, TEXT("fresh_ms")) + 1 : -1;
}
void WatchFresh(FESGContext& C, FJsonObject& Owner)
{
	int64 Due = -1;
	if (const auto* Fields = Obj(Owner, TEXT("attributes")))
		for (const auto& Field : Fields->Values)
			if (const int64 At = StaleAt(*Field.Value->AsObject()); At >= 0 && (Due < 0 || At < Due)) Due = At;
	if (Due < 0) return;
	Owner.SetNumberField(TEXT("ends_at"), FMath::Min(Due, Int(Owner, TEXT("ends_at"), Due)));
	WakeBy(C, Due);
}

bool Expire(FESGContext& C, const FString& OwnerId)
{
	auto& Owner = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
	int64 Next = -1;
	auto Over = [&](const TCHAR* Family)
	{
		TArray<FString> Keys;
		if (const auto* Rows = Obj(Owner, Family))
			for (const FString& Key : World::SortedKeys(*Rows))
			{
				const int64 Until = Int(*Obj(*Rows, Key), TEXT("until"), -1);
				// Every end speaks, and one plan may only say so much. The rest follows with the next wake.
				if (Until >= 0 && Until <= C.Now && Keys.Num() < 64) Keys.Add(Key);
				else if (Until >= 0 && (Next < 0 || Until < Next)) Next = Until;
			}
		return Keys;
	};
	FMoves Moves;
	TSet<FString> Dirty;
	for (const FString& Key : Over(TEXT("sources")))
	{
		auto& Sources = Ensure(Owner, TEXT("sources"));
		for (const auto& Part : Arr(*Obj(Sources, Key), TEXT("parts")))
			if (const FString Name = Str(*Part->AsObject(), TEXT("attribute")); FieldOf(Owner, Name)) Dirty.Add(Name);
		Sources.RemoveField(Key);
		FJsonObject E;
		FString Provider, Source;
		Key.Split(TEXT("/"), &Provider, &Source);
		E.SetStringField(TEXT("owner"), OwnerId);
		E.SetStringField(TEXT("provider"), Provider);
		E.SetStringField(TEXT("source"), Source);
		C.Emit(TEXT("attribute_source_ended"), E);
		Moves.Source = Source;
	}
	for (const FString& Key : Over(TEXT("holds"))) Release(C, OwnerId, Owner, Key, TEXT("expired"));
	TArray<FString> Stale;
	if (const auto* Fields = Obj(Owner, TEXT("attributes")))
		for (const FString& Name : World::SortedKeys(*Fields))
			if (const int64 At = StaleAt(*Obj(*Fields, Name)); At > C.Now) Next = Next < 0 ? At : FMath::Min(Next, At);
			else if (At >= 0) Stale.Add(Name);
	for (const FString& Name : Stale)
	{
		auto& D = Ensure(Ensure(Owner, TEXT("attributes")), Name);
		D.SetBoolField(TEXT("available"), false);
		Dirty.Add(Name);
		FJsonObject E;
		E.SetStringField(TEXT("owner"), OwnerId);
		E.SetStringField(TEXT("attribute"), Name);
		E.SetStringField(TEXT("provider"), Str(D, TEXT("provider")));
		C.Emit(TEXT("attribute_stale"), E);
	}
	if (Next >= 0) Owner.SetNumberField(TEXT("ends_at"), Next);
	else Owner.RemoveField(TEXT("ends_at"));
	Owner.RemoveField(TEXT("ending_failures"));
	if (Dirty.IsEmpty()) return C.Error.IsEmpty();
	Moves.Cause = TEXT("modifier");
	Moves.Direct = Dirty;
	if (!Recalculate(C, OwnerId, &Dirty, Moves)) return false;
	auto& After = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
	Publish(C, OwnerId, After, Moves);
	GiveWay(C, OwnerId, After);
	return C.Error.IsEmpty();
}

static bool Advance(FESGContext& C, const FJsonObject& A)
{
	int32 Limit = int32(Int(A, TEXT("limit"), 32));
	if (!HostOnly(C)) return false;
	if (Limit < 1 || Limit > 256) return C.Fail(TEXT("invalid_limit"));
	int64 Next = -1;
	int32 Settled = 0;
	// Something else can have used this plan before.
	const bool bFresh = C.IsFresh();
	// The earliest end comes first. Nobody waits for ever behind a crowd whose names come before.
	TArray<TPair<int64,FString>> Waiting;
	if (const auto* Owners = OwnerRows(C))
		for (const auto& Pair : Owners->Values)
			if (const int64 Ends = Int(*Pair.Value->AsObject(), TEXT("ends_at"), -1); Ends >= 0 && Ends <= C.Now) Waiting.Emplace(Ends, Pair.Key);
	Waiting.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0 : L.Key < R.Key; });
	for (int32 I = 0; I < Waiting.Num() && Limit > 0; ++I)
	{
		const FString& OwnerId = Waiting[I].Value;
		FString Refusal;
		--Limit;
		if (C.Attempt([&] { return Expire(C, OwnerId); }, Refusal)) ++Settled;
		else if (IsNotNow(Refusal, bFresh && !Settled)) Limit = 0; // The next page goes on.
		else
		{
			// One owner that cannot settle does not hold up the others. It is tried again, less and less often.
			auto& Owner = Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
			const int64 Failures = Int(Owner, TEXT("ending_failures")) + 1;
			Owner.SetNumberField(TEXT("ending_failures"), Failures);
			Owner.SetNumberField(TEXT("ends_at"), C.Now + 1000 * (1LL << FMath::Min<int64>(Failures, 10)));
			FJsonObject E;
			E.SetStringField(TEXT("owner"), OwnerId);
			E.SetStringField(TEXT("reason"), Refusal);
			E.SetNumberField(TEXT("failures"), Failures);
			C.Emit(TEXT("attribute_ending_failed"), E);
		}
	}
	if (const auto* Owners = OwnerRows(C))
		for (const auto& Pair : Owners->Values)
			if (const int64 Ends = Int(*Pair.Value->AsObject(), TEXT("ends_at"), -1); Ends >= 0 && (Next < 0 || Ends < Next)) Next = Ends;
	const int32 Before = Limit;
	int64 Later = Next;
	FString Refusal;
	if (C.Attempt([&] { Limit = Before; Later = Next; return AdvanceBonds(C, Limit, Later); }, Refusal)) Settled += Before - Limit;
	else if (IsNotNow(Refusal, bFresh && !Settled)) Later = 0; // Owners have filled this page, the bonds follow with the next one.
	else return C.Fail(Refusal);
	Next = Later;
	if (Obj(*C.Root, TEXT("attributes")))
	{
		auto& State = C.State(TEXT("attributes"));
		if (Next >= 0) State.SetNumberField(TEXT("wake_at"), Next);
		else State.RemoveField(TEXT("wake_at"));
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"), Settled);
	C.Output->SetNumberField(TEXT("next"), Next);
	return C.Error.IsEmpty();
}

// ---- The catalog of a project

/** Give an entry of a list by name another name. */
static bool MoveKey(FJsonObject& List, const FString& From, const FString& To)
{
	const auto Entry = List.TryGetField(From);
	if (!Entry) return false;
	List.RemoveField(From);
	List.SetField(To, Entry);
	return true;
}
/** True if V names the attribute in one of the ways in which the rows of this feature do. Then V is a copy with the new name. */
static bool Follow(TSharedPtr<FJsonValue>& V, const FString& Field, const FString& From, const FString& To)
{
	static const TSet<FString> One = {TEXT("attribute"),TEXT("cap_id"),TEXT("absorbed_by")}, Many = {TEXT("holds"),TEXT("without"),TEXT("retire")},
		ByName = {TEXT("attributes"),TEXT("quarantine"),TEXT("amounts"),TEXT("by_level"),TEXT("set_amounts"),TEXT("values"),TEXT("readers")};
	auto Is = [&](const TSharedPtr<FJsonValue>& Entry) { return Entry && Entry->Type == EJson::String && Entry->AsString().Equals(From, ESearchCase::CaseSensitive); };
	if (!V) return false;
	if (V->Type == EJson::String)
	{
		if (!One.Contains(Field) || !Is(V)) return false;
		V = MakeShared<FJsonValueString>(To);
		return true;
	}
	bool bFound = false;
	if (V->Type == EJson::Array)
	{
		FList Entries = V->AsArray();
		for (auto& Entry : Entries)
			if (Many.Contains(Field) && Is(Entry)) { Entry = MakeShared<FJsonValueString>(To); bFound = true; }
			else bFound |= Entry && Entry->Type == EJson::Object && Follow(Entry, FString(), From, To);
		if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Entries));
		return bFound;
	}
	if (V->Type != EJson::Object) return false;
	const FJsonObject& Row = *V->AsObject();
	TSharedPtr<FJsonObject> Next;
	auto Mine = [&]() -> FJsonObject& { if (!Next) Next = MakeShared<FJsonObject>(Row); return *Next; };
	const bool bReaders = Field == TEXT("readers");
	for (const auto& Pair : Row.Values)
	{
		auto Child = Pair.Value;
		if (bReaders && Child && Child->Type == EJson::Object)
		{
			// Who reads a value stands in it by name, with the owner in front when it is another one.
			auto Edges = MakeShared<FJsonObject>(*Child->AsObject());
			bool bMoved = MoveKey(*Edges, From, To);
			for (const auto& Edge : Child->AsObject()->Values)
				if (FString(*Edge.Key).EndsWith(TEXT("/") + From, ESearchCase::CaseSensitive)) bMoved |= MoveKey(*Edges, FString(*Edge.Key), FString(*Edge.Key).LeftChop(From.Len()) + To);
			if (bMoved) Mine().SetObjectField(Pair.Key, Edges);
		}
		else if (Follow(Child, FString(*Pair.Key), From, To)) Mine().SetField(FString(*Pair.Key), Child);
	}
	if (ByName.Contains(Field) && Row.HasField(From)) MoveKey(Mine(), From, To);
	if (Next) V = MakeShared<FJsonValueObject>(Next);
	return Next.IsValid();
}
/** Plans, filters and lists of the other features follow the new name. Returns how many of them. */
static bool TellOthers(FESGContext& C, const TCHAR* Kind, const FString& From, const FString& To, int64& Followed)
{
	FJsonObject Rename;
	Rename.SetStringField(TEXT("kind"), Kind);
	Rename.SetStringField(TEXT("from"), From);
	Rename.SetStringField(TEXT("to"), To);
	if (!C.Run(TEXT("rule_rename"), Rename)) return false;
	Followed += Int(*C.Output, TEXT("count"));
	return true;
}
/** The set and its owners go on under another name. */
static bool RenameSet(FESGContext& C, const FString& From, const FString& To, int64& Count, int64& Followed)
{
	MoveKey(Ensure(C.State(TEXT("attributes")), TEXT("sets")), From, To);
	if (const auto* Living = OwnerRows(C))
		for (const FString& Name : World::SortedKeys(*Living))
		{
			if (Str(*Obj(*OwnerRows(C), Name), TEXT("set_id")) != From) continue;
			Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), Name).SetStringField(TEXT("set_id"), To);
			++Count;
		}
	return TellOthers(C, TEXT("attribute_set"), From, To, Followed);
}

/** An attribute or a set gets another ID, at once and for everybody who has it. No number changes. */
static bool Rename(FESGContext& C, const FJsonObject& A)
{
	const bool bSet = A.HasField(TEXT("set"));
	const FString From = Str(A, bSet ? TEXT("set") : TEXT("attribute")), To = Str(A, TEXT("to"));
	int64 Count = 0, Followed = 0;
	if (!HostOnly(C)) return false;
	if (A.HasField(TEXT("attribute")) == bSet || !Id(From) || !Id(To) || From == To) return C.Fail(TEXT("invalid_rename"));
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	auto Finish = [&]
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetNumberField(TEXT("followed"), Followed);
		return C.Error.IsEmpty();
	};
	if (bSet)
	{
		if (!CatalogRow(C, TEXT("sets"), From)) return C.Fail(TEXT("unknown_set"));
		if (CatalogRow(C, TEXT("sets"), To)) return C.Fail(TEXT("name_taken"));
		return RenameSet(C, From, To, Count, Followed) && Finish();
	}
	const auto* Row = CatalogRow(C, TEXT("definitions"), From);
	const auto* There = CatalogRow(C, TEXT("definitions"), To);
	if (There && !Bool(*There, TEXT("retired"))) return C.Fail(TEXT("name_taken"));
	auto Holds = [](const FJsonObject& Owner, const FString& Name)
	{
		for (const TCHAR* Family : {TEXT("attributes"),TEXT("quarantine")}) if (const auto* Fields = Obj(Owner, Family); Fields && Fields->HasField(Name)) return true;
		return false;
	};
	bool bHeld = false;
	if (const auto* Owners = OwnerRows(C))
		for (const FString& Name : World::SortedKeys(*Owners))
		{
			const auto& Owner = *Obj(*Owners, Name);
			bHeld |= Holds(Owner, From);
			// Somebody who could not give up a retired attribute yet still has it.
			if (Holds(Owner, To)) { C.Where = TEXT("attributes/owners/") + Name; return C.Fail(TEXT("name_taken")); }
		}
	if (!Row && !bHeld) return C.Fail(TEXT("unknown_attribute"));
	if (Row)
	{
		auto& Definitions = Ensure(C.State(TEXT("attributes")), TEXT("definitions"));
		Definitions.RemoveField(To);
		MoveKey(Definitions, From, To);
	}
	for (const TCHAR* Family : {TEXT("definitions"),TEXT("sets"),TEXT("owners"),TEXT("carried")})
	{
		State = Obj(*C.Root, TEXT("attributes"));
		const auto* Rows = State ? Obj(*State, Family) : nullptr;
		if (!Rows) continue;
		for (const FString& Key : World::SortedKeys(*Rows))
		{
			auto Value = Obj(*Obj(*C.Root, TEXT("attributes")), Family)->TryGetField(Key);
			if (!Follow(Value, FString(), From, To)) continue;
			Ensure(C.State(TEXT("attributes")), Family).SetObjectField(Key, Clone(*Value->AsObject()));
			Count += Family[0] == 'o';
		}
	}
	return TellOthers(C, TEXT("attribute"), From, To, Followed) && Finish();
}

static bool Define(FESGContext& C, const FJsonObject& A)
{
	const int64 Version = Int(A, TEXT("version"));
	if (!HostOnly(C)) return false;
	if (Version < 1 || !OptionalFields(A, EJson::Object, {TEXT("definitions"),TEXT("sets")})) return C.Fail(TEXT("invalid_definition"));
	auto Refuse = [&](const FString& Place, const TCHAR* Reason) { C.Where = Place; return C.Fail(Reason); };
	TSet<FString> Changed, Sets;
	TArray<TPair<FString,FString>> Renamed;
	for (const TCHAR* Family : {TEXT("definitions"),TEXT("sets")})
	{
		const auto* Entries = Obj(A, Family);
		if (!Entries) continue;
		const bool bSet = Family[0] == 's';
		for (const FString& Key : World::SortedKeys(*Entries))
		{
			const auto* Entry = Obj(*Entries, Key);
			const auto* Old = CatalogRow(C, Family, Key);
			const FString Place = FString(Family) + TEXT(".") + Key;
			if (!Id(Key) || !Entry) return Refuse(Place, TEXT("invalid_definition"));
			for (const FString& Word : World::SortedKeys(*Entry))
			{
				const bool bNote = Word.StartsWith(TEXT("_")) || Word == TEXT("title");
				const bool bNames = Word == TEXT("was") || (bSet && (Word == TEXT("holds") || Word == TEXT("without") || Word == TEXT("retire")));
				auto Curves = [&] { const auto* All = Obj(*Entry, Word); if (!All) return false; for (const auto& Curve : All->Values) if (!Id(FString(*Curve.Key)) || !ValidCurve(Curve.Value)) return false; return true; };
				const bool bFits = bNote || (bNames ? IdList(*Entry, *Word) : bSet ? (Word == TEXT("amounts") && Obj(*Entry, Word)) || (Word == TEXT("by_level") && Curves()) || ((Word == TEXT("remove") || Word == TEXT("only")) && Entry->HasTypedField<EJson::Boolean>(Word)) :
					Word == TEXT("retired") ? Entry->HasTypedField<EJson::Boolean>(Word) : Word == TEXT("transfer_from") ? Id(Str(*Entry, Word)) : Word != TEXT("version"));
				if (!bFits) return Refuse(Place + TEXT(".") + Word, TEXT("invalid_definition"));
			}
			if (bSet && Bool(*Entry, TEXT("remove")))
			{
				if (!Old) continue;
				// Somebody who lives by a set would have no numbers without it.
				const auto* Living = OwnerRows(C);
				if (Living) for (const auto& Pair : Living->Values) if (Str(*Pair.Value->AsObject(), TEXT("set_id")) == Key) return Refuse(TEXT("attributes/owners/") + FString(*Pair.Key), TEXT("set_in_use"));
				Ensure(C.State(TEXT("attributes")), Family).RemoveField(Key);
				continue;
			}
			auto Row = Clone(*Entry);
			Row->RemoveField(TEXT("title"));
			if (bSet)
			{
				// The owners of the former name go on with this one, and so does every plan that names it.
				for (const auto& V : Arr(*Entry, TEXT("was")))
				{
					const FString Former = V->AsString();
					if (Former == Key || !CatalogRow(C, Family, Former)) continue;
					int64 Living = 0, Others = 0;
					// The set of this name takes them in, if there is one already.
					const auto Mine = CatalogRow(C, Family, Key) ? Clone(*CatalogRow(C, Family, Key)) : TSharedPtr<FJsonObject>();
					if (!RenameSet(C, Former, Key, Living, Others)) return false;
					if (Mine) Ensure(C.State(TEXT("attributes")), Family).SetObjectField(Key, Mine);
					else Ensure(C.State(TEXT("attributes")), Family).RemoveField(Key);
				}
				Row->RemoveField(TEXT("was"));
				Old = CatalogRow(C, Family, Key);
			}
			for (auto It = Row->Values.CreateIterator(); It; ++It) if (FString(*It.Key()).StartsWith(TEXT("_"))) It.RemoveCurrent();
			if (!bSet && !Bool(*Row, TEXT("retired")))
			{
				// Check the fields alone. What they refer to is checked with the sets that hold them.
				auto Alone = MakeShared<FJsonObject>();
				auto D = Clone(*Row);
				for (const TCHAR* Field : {TEXT("was"),TEXT("retired"),TEXT("transfer_from")}) D->RemoveField(Field);
				Alone->SetObjectField(Key, D);
				if (FProblem Wrong; !Admit(C, *Alone, &Wrong)) return Explain(C, TEXT("definitions"), Wrong);
			}
			if (Old)
			{
				auto Prior = Clone(*Old);
				Prior->RemoveField(TEXT("version"));
				if (Json(*Prior).Equals(Json(*Row), ESearchCase::CaseSensitive)) continue; // Installed already, also by an earlier start.
				if (Int(*Old, TEXT("version")) > Version) return Refuse(Place, TEXT("stale_definition"));
				if (Int(*Old, TEXT("version")) == Version) return Refuse(Place, TEXT("definition_conflict"));
			}
			for (const auto& V : Arr(*Row, TEXT("was")))
				if (!Old || !Arr(*Old, TEXT("was")).ContainsByPredicate([&](const auto& Known_) { return Known_->AsString() == V->AsString(); })) Renamed.Emplace(V->AsString(), Key);
			Row->SetNumberField(TEXT("version"), Version);
			Ensure(C.State(TEXT("attributes")), Family).SetObjectField(Key, Row);
			(bSet ? Sets : Changed).Add(Key);
		}
	}
	// Every set that holds a changed definition must still give a valid owner.
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	const auto* All = State ? Obj(*State, TEXT("sets")) : nullptr;
	if (All && (Changed.Num() || Sets.Num()))
		for (const FString& Key : Changed.Num() ? World::SortedKeys(*All) : Sets.Array())
		{
			auto Fields = MakeShared<FJsonObject>(), Policy = MakeShared<FJsonObject>(), Trial = MakeShared<FJsonObject>();
			FProblem Problem;
			const bool bCompiled = Compile(C, Key, nullptr, 1, Fields, Policy, *Trial, &Problem);
			bool bTouched = !bCompiled || Sets.Contains(Key);
			for (const auto& Pair : Fields->Values) bTouched |= Changed.Contains(FString(*Pair.Key));
			Trial->SetObjectField(TEXT("attributes"), Fields);
			if (!bCompiled || (bTouched && !Seat(C, *Trial, FJsonObject(), &Problem))) return Explain(C, TEXT("sets.") + Key, Problem);
		}
	// Plans, filters and lists of other features follow the new name. One that is still in use keeps its own meaning.
	int64 Followed = 0;
	for (const auto& Pair : Renamed)
	{
		const auto* Former = CatalogRow(C, TEXT("definitions"), Pair.Key);
		if (Pair.Key == Pair.Value || (Former && !Bool(*Former, TEXT("retired")))) continue;
		if (!TellOthers(C, TEXT("attribute"), Pair.Key, Pair.Value, Followed)) return false;
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("changed"), Changed.Num() + Sets.Num());
	if (Renamed.Num()) C.Output->SetNumberField(TEXT("followed"), Followed);
	return true;
}

/** Would this set work? Names the attribute and the path that are wrong. Never refuses because of the set. */
static bool Check(FESGContext& C, const FJsonObject& A)
{
	const auto* Schema = Obj(A, TEXT("attributes"));
	if (Restricted(C)) return C.Fail(TEXT("host_only"));
	if ((Schema != nullptr) == A.HasField(TEXT("set")) || !OptionalFields(A, EJson::Object, {TEXT("amounts"),TEXT("links")})) return C.Fail(TEXT("invalid_owner"));
	FESGContext Trial;
	Trial.Root = Share(*C.Root);
	Trial.Issuer = C.Issuer;
	Trial.Now = C.Now;
	auto Fields = Schema ? Clone(*Schema) : MakeShared<FJsonObject>(), Policy = MakeShared<FJsonObject>(), O = MakeShared<FJsonObject>();
	FProblem Problem;
	const bool bCompiled = Schema || Compile(Trial, Str(A, TEXT("set")), Obj(A, TEXT("amounts")), Int(A, TEXT("level"), 1), Fields, Policy, *O, &Problem);
	O->SetObjectField(TEXT("attributes"), Fields);
	const auto* Links = Obj(A, TEXT("links"));
	const bool bValid = bCompiled && (!Links || BindLinks(Trial, {}, *O, *Links)) && Seat(Trial, *O, A, &Problem);
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetBoolField(TEXT("value"), bValid);
	if (!bValid)
	{
		C.Output->SetStringField(TEXT("reason"), Trial.Error);
		if (!Problem.Field.IsEmpty()) C.Output->SetStringField(TEXT("field"), Problem.Field);
		if (!Problem.Detail.IsEmpty()) C.Output->SetStringField(TEXT("detail"), Problem.Detail);
		FList Path;
		for (const FString& Name : Problem.Path) Path.Add(MakeShared<FJsonValueString>(Name));
		if (Path.Num() > 1) C.Output->SetArrayField(TEXT("path"), Path);
		return true;
	}
	auto Amounts = MakeShared<FJsonObject>();
	for (const auto& Pair : Obj(*O, TEXT("attributes"))->Values)
		if (const auto& D = *Pair.Value->AsObject(); Bool(D, TEXT("available"))) Amounts->SetNumberField(Pair.Key, Num(D, TEXT("amount")));
	C.Output->SetObjectField(TEXT("amounts"), Amounts);
	return true;
}

// ---- What a player may see

static bool View(FESGContext& C, const FJsonObject& A)
{
	const int64 Limit = Int(A, TEXT("limit"), 64);
	const FString After = Str(A, TEXT("after"));
	if (!IdList(A, TEXT("owners")) || !IdList(A, TEXT("attributes")) || !OptionalIds(A, {TEXT("after")}) || Limit < 1 || Limit > 256 || Arr(A, TEXT("owners")).Num() > 256) return C.Fail(TEXT("invalid_view"));
	auto Rows = MakeShared<FJsonObject>();
	const auto* Owners = OwnerRows(C);
	const bool bListed = A.HasField(TEXT("owners"));
	const auto& Asked = Arr(A, TEXT("attributes"));
	TArray<FString> Names;
	if (bListed) for (const auto& V : Arr(A, TEXT("owners"))) Names.Add(V->AsString());
	else if (Owners) Names = World::SortedKeys(*Owners);
	const auto Settled = Present(C, Names);
	TGuardValue<TSharedRef<FJsonObject>> Scope(C.Root, Settled ? Settled.ToSharedRef() : C.Root);
	Owners = OwnerRows(C);
	bool bOmitted = false, bMore = false;
	FString Last;
	for (const FString& Name : Names)
	{
		if (!bListed && !After.IsEmpty() && Name.Compare(After, ESearchCase::CaseSensitive) <= 0) continue;
		if (Rows->Values.Num() >= Limit) { bMore = true; break; }
		const auto* Owner = Owners ? Obj(*Owners, Name) : nullptr;
		const auto* Fields = Owner && !Owner->HasField(TEXT("quarantine")) ? Obj(*Owner, TEXT("attributes")) : nullptr;
		const bool bMine = Fields && !C.Issuer.IsEmpty() && Str(*Owner, TEXT("player"), Name) == C.Issuer;
		auto Seen = MakeShared<FJsonObject>();
		auto Show = [&](const FString& Key)
		{
			const auto* D = Fields ? Obj(*Fields, Key) : nullptr;
			if (!D || !MaySee(C, Name, *Owner, *D, bMine)) { bOmitted |= Asked.Num() > 0; return; }
			auto Row = MakeShared<FJsonObject>();
			Row->SetBoolField(TEXT("available"), Confirmed(C, *Owner, Key));
			if (Bool(*Row, TEXT("available")))
			{
				Row->SetNumberField(TEXT("amount"), Num(*D, TEXT("amount")));
				// A share next to the amount would give away a cap that this viewer may not know.
				const FString Cap = Str(*D, TEXT("cap_id"));
				const auto* Capacity = Cap.IsEmpty() ? nullptr : Obj(*Fields, Cap);
				if (Bounded(*D) && (!Capacity || MaySee(C, Name, *Owner, *Capacity, bMine)))
				{
					Row->SetNumberField(TEXT("limit"), Num(*D, TEXT("limit")));
					Row->SetNumberField(TEXT("share"), Num(*D, TEXT("share")));
				}
				if (bMine && D->HasField(TEXT("held"))) Row->SetNumberField(TEXT("held"), Int(*D, TEXT("held")));
			}
			if (Pool(*D)) Row->SetStringField(TEXT("kind"), TEXT("pool"));
			if (D->HasField(TEXT("unit"))) Row->SetStringField(TEXT("unit"), Str(*D, TEXT("unit")));
			Seen->SetObjectField(Key, Row);
		};
		if (A.HasField(TEXT("attributes"))) { for (const auto& V : Asked) Show(V->AsString()); }
		else if (Fields) for (const auto& Pair : Fields->Values) Show(FString(*Pair.Key));
		if (Seen->Values.IsEmpty()) { bOmitted |= bListed; continue; }
		auto Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("generation"), Int(*Owner, TEXT("generation")));
		Row->SetObjectField(TEXT("attributes"), Seen);
		if (bMine) Row->SetBoolField(TEXT("mine"), true);
		Rows->SetObjectField(Name, Row);
		Last = Name;
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetObjectField(TEXT("owners"), Rows);
	C.Output->SetBoolField(TEXT("more"), bMore);
	if (bMore) C.Output->SetStringField(TEXT("next"), Last);
	// The same word for what is not there and what this viewer may not know.
	if (bOmitted) C.Output->SetBoolField(TEXT("omitted"), true);
	return true;
}

// ---- Opening a saved world and forgetting what is over

/** The amounts that an owner was given at its birth, for the definitions of now. A name that has moved on takes its amount
 * along, one that is retired forgets it. These numbers were right once, so a tighter bound cuts them and refuses nothing. */
static TSharedPtr<FJsonObject> OwnAmounts(FESGContext& C, const FString& SetId, const FJsonObject& Own)
{
	auto Fields = MakeShared<FJsonObject>(), Policy = MakeShared<FJsonObject>(), Stamp = MakeShared<FJsonObject>();
	if (!Compile(C, SetId, nullptr, 1, Fields, Policy, *Stamp, nullptr)) return nullptr;
	const auto* Renames = Obj(*Policy, TEXT("rename"));
	const auto* Definitions = Obj(*Obj(*C.Root, TEXT("attributes")), TEXT("definitions"));
	auto Active = [&](const FString& Name) { const auto* Row = CatalogRow(C, TEXT("definitions"), Name); return Row && !Bool(*Row, TEXT("retired")); };
	auto Amounts = MakeShared<FJsonObject>();
	for (const FString& Name : World::SortedKeys(Own))
	{
		FString Now = Name;
		if (!Fields->HasField(Name))
		{
			if (Renames && Renames->HasField(Name)) Now = Str(*Renames, Name);
			else if (Definitions && !Active(Name))
				for (const auto& Pair : Definitions->Values)
					if (Active(FString(*Pair.Key)) && Arr(*Pair.Value->AsObject(), TEXT("was")).ContainsByPredicate([&](const auto& V) { return V->AsString() == Name; })) Now = FString(*Pair.Key);
		}
		if (Active(Now) && !Amounts->HasField(Now)) Amounts->SetField(Now, Own.TryGetField(Name));
	}
	return Amounts;
}
/** An owner that lives already keeps what it has. What it would begin with only has to fit. */
static void Fit(FJsonObject& Fields, const FJsonObject& Own)
{
	for (const auto& Pair : Own.Values)
	{
		if (!Obj(Fields, FString(*Pair.Key))) continue;
		auto& D = Ensure(Fields, FString(*Pair.Key));
		if (Pool(D) && Bounded(D)) { D.RemoveField(TEXT("amount")); continue; }
		D.SetNumberField(TEXT("amount"), FMath::Clamp(Round(D, Num(D, TEXT("amount"))), MinValue(D), Num(D, TEXT("maximum"), NoBound)));
	}
}

/** Bring one owner of an earlier version or session up to date. */
static bool Repair(FESGContext& C, const FString& OwnerId, bool bSession, bool& bWorked)
{
	const auto& Seen = *Obj(*OwnerRows(C), OwnerId);
	const auto* Fields = Obj(Seen, TEXT("attributes"));
	if (Seen.HasField(TEXT("quarantine")) || !Fields) return true;
	auto Mutable = [&]() -> FJsonObject&
	{
		bWorked = true;
		return Ensure(Ensure(C.State(TEXT("attributes")), TEXT("owners")), OwnerId);
	};
	TSet<FString> Dirty;
	// Contributions that a feature wrote for its author belong to the author.
	if (const auto* Sources = Obj(Seen, TEXT("sources")))
		for (const FString& Key : World::SortedKeys(*Sources))
		{
			FString Feature, Source;
			const auto Row = Sources->TryGetField(Key);
			if (!Key.Split(TEXT("/"), &Feature, &Source) || !AuthoredFeature(Feature) || Bool(*Row->AsObject(), TEXT("native")) || Sources->HasField(TEXT("rules/") + Source)) continue;
			auto& Rows = Ensure(Mutable(), TEXT("sources"));
			if (Rows.HasField(TEXT("rules/") + Source)) continue;
			for (const auto& Part : Arr(*Row->AsObject(), TEXT("parts")))
				if (const FString Name = Str(*Part->AsObject(), TEXT("attribute")); Fields->HasField(Name)) Dirty.Add(Name);
			Rows.SetObjectField(TEXT("rules/") + Source, Clone(*Row->AsObject()));
			Rows.RemoveField(Key);
		}
	for (const FString& Name : World::SortedKeys(*Fields))
	{
		const auto& D = *Obj(*Fields, Name);
		const FString Writer = Str(D, TEXT("writer")), Provider = Str(D, TEXT("provider"));
		if (Writer == TEXT("domain_owned") && BuiltInFeature(Provider))
		{
			// Authored steps of that feature could always write it. Now they carry no rights of the feature.
			auto& Row = Ensure(Ensure(Mutable(), TEXT("attributes")), Name);
			Row.SetStringField(TEXT("writer"), TEXT("open"));
			Row.RemoveField(TEXT("provider"));
			Dirty.Add(Name);
		}
		else if (Writer == TEXT("external") && bSession && Bool(D, TEXT("available")))
		{
			// A provider of the last session is gone. Its late answers no longer count.
			auto& Row = Ensure(Ensure(Mutable(), TEXT("attributes")), Name);
			Row.SetNumberField(TEXT("binding"), Int(D, TEXT("binding"), 1) + 1);
			Row.SetNumberField(TEXT("revision"), 0);
			Row.SetBoolField(TEXT("available"), false);
			Dirty.Add(Name);
			FJsonObject E;
			E.SetStringField(TEXT("owner"), OwnerId);
			E.SetStringField(TEXT("attribute"), Name);
			E.SetStringField(TEXT("provider"), Provider);
			E.SetNumberField(TEXT("binding"), Int(Row, TEXT("binding")));
			C.Emit(TEXT("attribute_rebound"), E);
		}
		else if (Pool(D) && D.HasField(TEXT("cap_id")) && Bool(D, TEXT("available"), true) && Num(D, TEXT("limit")) <= MinValue(D))
		{
			// A pool that counted as empty because nobody had confirmed its cap waits for that now.
			const auto* Cap = Obj(*Fields, Str(D, TEXT("cap_id")));
			if (Cap && !Bool(*Cap, TEXT("available"), true)) { Mutable(); Dirty.Add(Name); }
		}
	}
	if (!Dirty.IsEmpty())
	{
		FMoves Silent;
		if (!Recalculate(C, OwnerId, &Dirty, Silent)) return false;
	}
	const auto& Now = *Obj(*OwnerRows(C), OwnerId);
	if (Now.HasField(TEXT("set_hash")))
	{
		const FString SetId = Str(Now, TEXT("set_id"));
		const auto* Own = Obj(Now, TEXT("set_amounts"));
		const TSharedPtr<FJsonObject> Given = Own ? OwnAmounts(C, SetId, *Own) : nullptr;
		if (Own && !Given) return false;
		auto Next = MakeShared<FJsonObject>(), Policy = MakeShared<FJsonObject>(), Stamp = MakeShared<FJsonObject>();
		FProblem Problem;
		if (!Compile(C, SetId, Given.Get(), Int(Now, TEXT("level"), 1), Next, Policy, *Stamp, &Problem)) return Explain(C, TEXT("sets.") + SetId, Problem);
		if (!Str(*Stamp, TEXT("set_hash")).Equals(Str(Now, TEXT("set_hash")), ESearchCase::CaseSensitive))
		{
			bWorked = true;
			if (Given) Fit(*Next, *Given);
			return Adopt(C, OwnerId, Next, *Policy, *Stamp);
		}
	}
	return C.Error.IsEmpty();
}

static void Open(FESGContext& C, int64& Budget, bool& bMore)
{
	const auto* State = Obj(*C.Root, TEXT("attributes"));
	if (!State) return;
	const FString Session = Opening::Session(C);
	const FString After = Str(*State, TEXT("opening")) == Session ? Str(*State, TEXT("open_after")) : FString();
	// A provider belongs to the host that has gone. New definitions during play bring no new host.
	const bool bNewHost = State->HasField(TEXT("session")) && Opening::IsNewHost(C);
	FString Last;
	TSet<FString> Done;
	int32 Depth = 0;
	// True when the owner is settled, one way or the other. Whoever it reads from goes first, because a renamed value has
	// to be there before somebody can read it. In a very long row of owners the last links are found at the end.
	TFunction<bool(const FString&)> Visit = [&](const FString& OwnerId)
	{
		bool bKnown = false;
		Done.Add(OwnerId, &bKnown);
		const auto* Owner = bKnown ? nullptr : Obj(*OwnerRows(C), OwnerId);
		if (!Owner) return true;
		TArray<FString> Partners;
		if (const auto* Links = Depth < 64 ? Obj(*Owner, TEXT("links")) : nullptr) for (const auto& Link : Links->Values) Partners.Add(Str(*Link.Value->AsObject(), TEXT("owner")));
		++Depth;
		const bool bReady = !Partners.ContainsByPredicate([&](const FString& Partner) { return !Visit(Partner); });
		--Depth;
		if (!bReady) { Done.Remove(OwnerId); return false; }
		bool bWorked = false;
		FString Refusal;
		if (!C.Attempt([&] { return Repair(C, OwnerId, bNewHost, bWorked); }, Refusal))
		{
			if (IsNotNow(Refusal, false) && Str(C.State(TEXT("attributes")), TEXT("open_full")) != OwnerId)
			{
				// Others have filled this page. The next one begins here.
				C.State(TEXT("attributes")).SetStringField(TEXT("open_full"), OwnerId);
				Done.Remove(OwnerId);
				return false;
			}
			Opening::Report(C, TEXT("attributes/owners/") + OwnerId, Refusal);
			C.Where.Reset();
		}
		if (bWorked) --Budget;
		return true;
	};
	if (const auto* Owners = OwnerRows(C))
		for (const FString& OwnerId : World::SortedKeys(*Owners))
		{
			if (!After.IsEmpty() && OwnerId.Compare(After, ESearchCase::CaseSensitive) <= 0) continue;
			if (Budget <= 0 || !Visit(OwnerId)) { bMore = true; break; }
			Last = OwnerId;
		}
	auto& Row = C.State(TEXT("attributes"));
	if (bMore)
	{
		Row.SetStringField(TEXT("opening"), Session);
		if (Last.IsEmpty()) Last = After;
		if (Last.IsEmpty()) Row.RemoveField(TEXT("open_after"));
		else Row.SetStringField(TEXT("open_after"), Last);
		return;
	}
	for (const TCHAR* Field : {TEXT("opening"),TEXT("open_after"),TEXT("open_full")}) Row.RemoveField(Field);
	Row.SetStringField(TEXT("session"), Session);
	// Two owners that read each other cannot both go first. Now that all have their new names, the last links find them.
	if (const auto* Waiting = Obj(Row, TEXT("unwired")))
	{
		const auto Names = World::SortedKeys(*Waiting);
		Row.RemoveField(TEXT("unwired"));
		for (const FString& OwnerId : Names)
		{
			FString Refusal;
			if (!C.Attempt([&]
			{
				TSet<FString> Linked;
				FMoves Silent;
				return Wire(C, OwnerId, true, Linked) && (Linked.IsEmpty() || Recalculate(C, OwnerId, &Linked, Silent));
			}, Refusal)) Opening::Report(C, TEXT("attributes/owners/") + OwnerId, Refusal);
		}
	}
	// Everything that ends by itself is found again, also in a world that never had an alarm for it. The bonds get their
	// deadlines here and nothing else. What is due already waits for the alarm, which goes on page by page.
	int64 Next = -1;
	int32 None = 0;
	if (const auto* Owners = OwnerRows(C))
		for (const auto& Pair : Owners->Values)
			if (const int64 Due = Int(*Pair.Value->AsObject(), TEXT("ends_at"), -1); Due >= 0 && (Next < 0 || Due < Next)) Next = Due;
	if (!AdvanceBonds(C, None, Next)) return;
	auto& Head = C.State(TEXT("attributes"));
	if (Next >= 0) Head.SetNumberField(TEXT("wake_at"), Next);
	else Head.RemoveField(TEXT("wake_at"));
}
}

int64 NextAttributeWake(const FJsonObject& Root, int64)
{
	const auto* State = ESG::Obj(Root, TEXT("attributes"));
	return State ? ESG::Int(*State, TEXT("wake_at"), -1) : -1;
}

void RegisterESGAttributeOpening() { ESG::Opening::Register(TEXT("attributes"), &ESGAttributes::Open); }

void RegisterESGAttributeOwners()
{
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_define"), &ESGAttributes::Define, TEXT("host version:count definitions:object? sets:object? > changed:int followed:int?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_rename"), &ESGAttributes::Rename, TEXT("host attribute:id? set:id? to:id > count:int followed:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_check"), &ESGAttributes::Check, TEXT("host ask attributes:object? set:id? level:count? amounts:object? sources:array? links:object? > value:bool reason:text? field:text? detail:text? path:array? amounts:object?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_add"), &ESGAttributes::Add, TEXT("owner:id attributes:object? set:id? level:count? amounts:object? sources:array? links:object? player:id? area:id? > generation:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_owner_set"), &ESGAttributes::SetOwner, TEXT("host owner:id player:id? area:id? level:count? links:object? clear:ids? generation:int? owner_revision:int? > generation:int owner_revision:int changed:bool"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_remove"), &ESGAttributes::Remove, TEXT("owner:id generation:int? owner_revision:int? discard:bool?"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_hold"), &ESGAttributes::Hold, TEXT("owner:id hold:id attribute:id? amount:int? costs:array? until:int? protected:bool? generation:int? owner_revision:int? > owner:id hold:id units:object generation:int owner_revision:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_release"), &ESGAttributes::Unhold, TEXT("owner:id hold:id generation:int? owner_revision:int? units:object? > released:bool"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_advance"), &ESGAttributes::Advance, TEXT("host limit:count? > count:int next:int"));
	FESGContext::Register(TEXT("attributes"), TEXT("attribute_view"), &ESGAttributes::View, TEXT("view owners:ids? attributes:ids? after:id? limit:count? > owners:object more:bool next:id? omitted:bool?"));
}
