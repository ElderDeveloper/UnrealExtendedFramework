// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// Tournaments inside a run. A match has slots, and a slot takes a seed or a place of an earlier match. That covers
// single and double elimination, round robin, heats with several entrants and rounds that the host pairs itself.
namespace ESG::Scenarios
{
static constexpr int32 MaxEntrants = 64;
static constexpr int32 MaxMatches = 512;
/** Matches of one change that have an event each. */
static constexpr int32 MaxAnnounced = 64;

static TArray<FString> TextsOf(const TArray<FValue>& Values)
{
	TArray<FString> Out;
	for (const auto& V : Values) Out.Add(V->AsString());
	return Out;
}
static TArray<FValue> ValuesOf(const TArray<FString>& Texts)
{
	TArray<FValue> Out;
	for (const FString& T : Texts) Out.Add(Text(T));
	return Out;
}

static FString MatchKey(const FString& Bracket, const FString& Match) { return Bracket + TEXT("/") + Match; }

/** Matches of a bracket without the prefix, in the order of their numbers. */
static TArray<FString> MatchesOf(const FRow& Root, const FString& Run, const FString& Bracket)
{
	TArray<FString> Out;
	const FString Prefix = Bracket + TEXT("/");
	for (const FString& Key : PartsOf(Root, Part::Matches, Run)) if (Key.StartsWith(Prefix, ESearchCase::CaseSensitive)) Out.Add(Key.RightChop(Prefix.Len()));
	Out.Sort([&](const FString& L, const FString& R)
	{
		const int64 A = Int(*PartOf(Root, Part::Matches, Run, MatchKey(Bracket, L)), TEXT("order")), B = Int(*PartOf(Root, Part::Matches, Run, MatchKey(Bracket, R)), TEXT("order"));
		return A != B ? A < B : L.Compare(R, ESearchCase::CaseSensitive) < 0;
	});
	return Out;
}

/** "seed:3" or "semi_1:2", the second place of that match. */
static bool SourceOf(const FString& Source, FString& From, int64& Place)
{
	FString Digits;
	if (!Source.Split(TEXT(":"), &From, &Digits) || !Id(From) || !Digits.IsNumeric()) return false;
	Place = FCString::Atoi64(*Digits);
	return Place > 0 && Place <= MaxEntrants && LexToString(Place) == Digits;
}

static TSharedRef<FRow> NewMatch(const TArray<FString>& Slots, int64 Round, int64 Order)
{
	auto M = MakeShared<FRow>();
	M->SetArrayField(TEXT("slots"), ValuesOf(Slots));
	M->SetNumberField(TEXT("round"), Round);
	M->SetNumberField(TEXT("order"), Order);
	return M;
}

/** The usual order of seeds, so that the best two can only meet in the last match. */
static TArray<int32> SeedOrder(int32 Size)
{
	TArray<int32> Order = {1};
	while (Order.Num() < Size)
	{
		TArray<int32> Next;
		for (const int32 Seed : Order) { Next.Add(Seed); Next.Add(Order.Num() * 2 + 1 - Seed); }
		Order = MoveTemp(Next);
	}
	return Order;
}

static void PlanSingle(int32 Entrants, bool bThird, TMap<FString, TSharedRef<FRow>>& Out)
{
	const int32 Size = int32(FMath::RoundUpToPowerOfTwo(uint32(FMath::Max(2, Entrants))));
	const TArray<int32> Order = SeedOrder(Size);
	int64 Position = 0;
	TArray<FString> Sources;
	for (const int32 Seed : Order) Sources.Add(FString::Printf(TEXT("seed:%d"), Seed));
	for (int32 Round = 1; Sources.Num() > 1; ++Round)
	{
		TArray<FString> Next;
		const bool bLast = Sources.Num() == 2;
		for (int32 I = 0; I < Sources.Num(); I += 2)
		{
			const FString Name = bLast ? FString(TEXT("final")) : FString::Printf(TEXT("r%d_%d"), Round, I / 2 + 1);
			Out.Add(Name, NewMatch({Sources[I], Sources[I + 1]}, Round, ++Position));
			Next.Add(Name + TEXT(":1"));
		}
		if (bLast && bThird && Round > 1)
			Out.Add(TEXT("third"), NewMatch({FString::Printf(TEXT("r%d_1:2"), Round - 1), FString::Printf(TEXT("r%d_2:2"), Round - 1)}, Round, ++Position));
		Sources = MoveTemp(Next);
	}
}

/** Everybody meets everybody once. With an odd number one entrant rests in each round. */
static void PlanRobin(int32 Entrants, TMap<FString, TSharedRef<FRow>>& Out)
{
	TArray<int32> Ring;
	for (int32 I = 1; I <= Entrants + Entrants % 2; ++I) Ring.Add(I);
	int64 Position = 0;
	for (int32 Round = 1; Round < Ring.Num(); ++Round)
	{
		int32 Table = 0;
		for (int32 I = 0; I < Ring.Num() / 2; ++I)
		{
			const int32 L = Ring[I], R = Ring[Ring.Num() - 1 - I];
			if (L > Entrants || R > Entrants) continue;
			Out.Add(FString::Printf(TEXT("r%d_%d"), Round, ++Table), NewMatch({FString::Printf(TEXT("seed:%d"), L), FString::Printf(TEXT("seed:%d"), R)}, Round, ++Position));
		}
		const int32 Last = Ring.Pop();
		Ring.Insert(Last, 1);
	}
}

TSharedRef<FRow> MatchView(const FRow& M)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("round"), TEXT("order"), TEXT("state"), TEXT("attempt"), TEXT("slots"), TEXT("entrants"), TEXT("wins"), TEXT("scores"), TEXT("places"), TEXT("draw"), TEXT("walkover")})
		if (M.HasField(Field)) Row->SetField(Field, M.TryGetField(Field));
	return Row;
}

// --- Standings

struct FStanding
{
	FString Entrant;
	int64 Points = 0, Wins = 0, Played = 0, Drawn = 0, Lost = 0, Scored = 0, Against = 0, Seed = 0, Head = 0;
};

static int64 PointsFor(const FRow& B, int32 Place, bool bDraw)
{
	if (bDraw) return Int(B, TEXT("draw_points"), 1);
	const auto& Points = Arr(B, TEXT("points"));
	return Points.IsValidIndex(Place - 1) ? int64(Points[Place - 1]->AsNumber()) : Points.IsEmpty() && Place == 1 ? 3 : 0;
}

/** A larger number is better. Where the lowest score wins, as in a race, scores count the other way round. */
static int64 Criterion(const FStanding& S, const FString& Name, bool bLow)
{
	const int64 Sign = bLow ? -1 : 1;
	return Name == TEXT("points") ? S.Points : Name == TEXT("wins") ? S.Wins : Name == TEXT("difference") ? Sign * (S.Scored - S.Against) : Name == TEXT("scored") ? Sign * S.Scored :
		Name == TEXT("against") ? -Sign * S.Against : Name == TEXT("head") ? S.Head : -S.Seed;
}

/** Points, wins and scores of every entrant in the tie order of the bracket. The seed decides what is left. */
static TArray<FStanding> RankOf(const FRow& Root, const FString& Run, const FString& Bracket)
{
	const FHeld B = PartOf(Root, Part::Brackets, Run, Bracket);
	const TArray<FString> Entrants = TextsOf(Arr(*B, TEXT("entrants")));
	TArray<FStanding> All;
	for (int32 I = 0; I < Entrants.Num(); ++I) { FStanding S; S.Entrant = Entrants[I]; S.Seed = I + 1; All.Add(S); }
	const auto Find = [&All](const FString& Name) { return All.FindByPredicate([&Name](const FStanding& S) { return S.Entrant == Name; }); };
	// A bye has only one entrant and counts for nobody. Whoever left the tournament has lost without playing.
	TArray<FHeld> Played;
	for (const FString& Name : MatchesOf(Root, Run, Bracket)) if (const FHeld M = PartOf(Root, Part::Matches, Run, MatchKey(Bracket, Name)); Str(*M, TEXT("state")) == TEXT("finished") && Arr(*M, TEXT("entrants")).Num() > 1) Played.Add(M);
	const auto Count = [&](const FRow& M, TFunctionRef<void(FStanding&, int32, bool, int64, int64)> Take)
	{
		const TArray<FString> Places = TextsOf(Arr(M, TEXT("places")));
		const FRow* Scores = Obj(M, TEXT("scores"));
		const bool bDraw = Bool(M, TEXT("draw"));
		int64 Sum = 0;
		if (Scores) for (const FString& Who : Places) Sum += Int(*Scores, Who);
		for (int32 I = 0; I < Places.Num(); ++I) if (FStanding* S = Find(Places[I])) { const int64 Own = Scores ? Int(*Scores, Places[I]) : 0; Take(*S, I + 1, bDraw, Own, Sum - Own); }
	};
	for (const FHeld& M : Played)
	{
		Count(*M, [&](FStanding& S, int32 Place, bool bDraw, int64 Own, int64 Others)
		{
			++S.Played;
			++(bDraw ? S.Drawn : Place == 1 ? S.Wins : S.Lost);
			S.Points += PointsFor(*B, Place, bDraw);
			S.Scored += Own;
			S.Against += Others;
		});
		const TArray<FString> Finished = TextsOf(Arr(*M, TEXT("places")));
		for (const FString& Who : TextsOf(Arr(*M, TEXT("entrants")))) if (FStanding* S = Finished.Contains(Who) ? nullptr : Find(Who)) { ++S->Played; ++S->Lost; }
	}
	TArray<FString> Order = TextsOf(Arr(*B, TEXT("tie_order")));
	if (Order.IsEmpty()) Order = {TEXT("points"), TEXT("wins"), TEXT("head"), TEXT("difference"), TEXT("scored")};
	Order.Add(TEXT("seed"));
	const bool bLow = Bool(*B, TEXT("low_wins"));
	// "head" looks only at the matches between those who are still level when it is asked.
	TFunction<void(TArrayView<FStanding>, int32)> Split = [&](TArrayView<FStanding> Level, int32 Step)
	{
		if (Level.Num() < 2 || Step >= Order.Num()) return;
		if (Order[Step] == TEXT("head"))
		{
			for (FStanding& S : Level) S.Head = 0;
			for (const FHeld& M : Played)
			{
				const TArray<FString> Places = TextsOf(Arr(*M, TEXT("places")));
				if (Places.ContainsByPredicate([&](const FString& Who) { return !Level.ContainsByPredicate([&Who](const FStanding& S) { return S.Entrant == Who; }); })) continue;
				for (int32 I = 0; I < Places.Num(); ++I)
					for (FStanding& S : Level) if (S.Entrant == Places[I]) S.Head += PointsFor(*B, I + 1, Bool(*M, TEXT("draw")));
			}
		}
		Level.StableSort([&](const FStanding& L, const FStanding& R) { return Criterion(L, Order[Step], bLow) > Criterion(R, Order[Step], bLow); });
		for (int32 I = 0; I < Level.Num();)
		{
			int32 End = I + 1;
			while (End < Level.Num() && Criterion(Level[End], Order[Step], bLow) == Criterion(Level[I], Order[Step], bLow)) ++End;
			Split(Level.Slice(I, End - I), Step + 1);
			I = End;
		}
	};
	Split(All, 0);
	return All;
}

TSharedRef<FRow> StandingsOf(const FRow& Root, const FString& Run, const FString& Bracket)
{
	auto Rows = MakeShared<FRow>();
	int32 Place = 0;
	for (const FStanding& S : RankOf(Root, Run, Bracket))
	{
		auto Row = MakeShared<FRow>();
		Row->SetNumberField(TEXT("rank"), ++Place);
		Row->SetNumberField(TEXT("seed"), S.Seed);
		Row->SetNumberField(TEXT("points"), S.Points);
		Row->SetNumberField(TEXT("played"), S.Played);
		Row->SetNumberField(TEXT("won"), S.Wins);
		Row->SetNumberField(TEXT("drawn"), S.Drawn);
		Row->SetNumberField(TEXT("lost"), S.Lost);
		Row->SetNumberField(TEXT("scored"), S.Scored);
		Row->SetNumberField(TEXT("against"), S.Against);
		Rows->SetObjectField(S.Entrant, Row);
	}
	return Rows;
}

// --- Progress

static bool Knockout(const FRow& B) { return Str(B, TEXT("kind")) == TEXT("single") || Str(B, TEXT("kind")) == TEXT("graph"); }

/** Fill the slots whose source is known, give byes and close the bracket after its last match. */
static bool MoveOn(FContext& C, const FString& Run, const FString& Bracket)
{
	const FHeld B = PartOf(*C.Root, Part::Brackets, Run, Bracket);
	const TArray<FString> Entrants = TextsOf(Arr(*B, TEXT("entrants"))), Gone = TextsOf(Arr(*B, TEXT("withdrawn"))), Names = MatchesOf(*C.Root, Run, Bracket);
	TArray<FString> Ready;
	for (bool bMore = true; bMore;)
	{
		bMore = false;
		for (const FString& Name : Names)
		{
			const FString Key = MatchKey(Bracket, Name);
			const FHeld M = PartOf(*C.Root, Part::Matches, Run, Key);
			if (Str(*M, TEXT("state")) == TEXT("finished")) continue;
			TArray<FString> Here;
			bool bKnown = true;
			for (const FString& Slot : TextsOf(Arr(*M, TEXT("slots"))))
			{
				FString From;
				int64 Place = 0;
				SourceOf(Slot, From, Place);
				if (From == TEXT("seed")) { if (Entrants.IsValidIndex(int32(Place) - 1)) Here.Add(Entrants[int32(Place) - 1]); continue; }
				const FHeld Before = PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, From));
				if (Str(*Before, TEXT("state")) != TEXT("finished")) { bKnown = false; continue; }
				const auto& Places = Arr(*Before, TEXT("places"));
				if (Places.IsValidIndex(int32(Place) - 1)) Here.Add(Places[int32(Place) - 1]->AsString());
			}
			if (!bKnown) continue;
			const TArray<FString> Present = Here.FilterByPredicate([&Gone](const FString& Who) { return !Gone.Contains(Who); });
			const bool bReady = Str(*M, TEXT("state")) == TEXT("ready");
			if (bReady && TextsOf(Arr(*M, TEXT("entrants"))) == Present) continue;
			FRow& Row = EditPart(C, Part::Matches, Run, Key);
			bMore = true;
			if (Present.Num() < 2)
			{
				// A bye, or everybody else has left.
				Row.SetStringField(TEXT("state"), TEXT("finished"));
				Row.SetBoolField(TEXT("walkover"), true);
				Row.SetArrayField(TEXT("entrants"), ValuesOf(Here));
				Row.SetArrayField(TEXT("places"), ValuesOf(Present));
				continue;
			}
			// A heat goes on with those who are left.
			Row.SetArrayField(TEXT("entrants"), ValuesOf(Present));
			if (bReady) continue;
			Row.SetStringField(TEXT("state"), TEXT("ready"));
			Row.SetNumberField(TEXT("attempt"), 1);
			Ready.Add(Name);
		}
	}
	// A large league begins with hundreds of matches. They are in the answer and in the view, so one event is enough.
	const bool bMany = Ready.Num() > MaxAnnounced;
	if (bMany)
	{
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("run"), Run);
		Event->SetStringField(TEXT("bracket"), Bracket);
		Event->SetNumberField(TEXT("count"), Ready.Num());
		C.EmitOwned(TEXT("matches_ready"), Event);
	}
	for (const FString& Name : bMany ? TArray<FString>() : Ready)
	{
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("run"), Run);
		Event->SetStringField(TEXT("bracket"), Bracket);
		Event->SetStringField(TEXT("match"), Name);
		Event->SetField(TEXT("entrants"), PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, Name))->TryGetField(TEXT("entrants")));
		C.EmitOwned(TEXT("match_ready"), Event);
	}
	for (const FString& Name : Names) if (Str(*PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, Name)), TEXT("state")) != TEXT("finished")) return true;
	if (Str(*B, TEXT("kind")) == TEXT("open") && !Bool(*B, TEXT("complete"))) return true;
	if (Str(*B, TEXT("state")) == TEXT("finished")) return true;
	TArray<FString> Order;
	if (Knockout(*B) && Names.Num())
	{
		const FString Last = Str(*B, TEXT("deciding"), Names.Contains(TEXT("final")) ? TEXT("final") : *Names.Last());
		Order = TextsOf(Arr(*PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, Last)), TEXT("places")));
		if (Names.Contains(TEXT("third"))) for (const FString& Who : TextsOf(Arr(*PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, TEXT("third"))), TEXT("places")))) Order.AddUnique(Who);
	}
	for (const FStanding& S : RankOf(*C.Root, Run, Bracket)) Order.AddUnique(S.Entrant);
	FRow& Row = EditPart(C, Part::Brackets, Run, Bracket);
	Row.SetStringField(TEXT("state"), TEXT("finished"));
	Row.SetNumberField(TEXT("closed_at"), C.Now);
	Row.SetArrayField(TEXT("places"), ValuesOf(Order));
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run);
	Event->SetStringField(TEXT("bracket"), Bracket);
	Event->SetArrayField(TEXT("places"), ValuesOf(Order));
	if (Order.Num()) Event->SetStringField(TEXT("winner"), Order[0]);
	C.EmitOwned(TEXT("bracket_resolved"), Event);
	return Perform(C, Run, Arr(*B, TEXT("actions")), {{TEXT("bracket"), Text(Bracket)}, {TEXT("winner"), Text(Order.Num() ? Order[0] : FString())}, {TEXT("second"), Text(Order.Num() > 1 ? Order[1] : FString())}}, ActorOf(C, Run));
}

static void ShowBracket(FContext& C, const FString& Run, const FString& Bracket)
{
	const FHeld B = PartOf(*C.Root, Part::Brackets, Run, Bracket);
	TArray<FValue> Playable;
	for (const FString& Name : MatchesOf(*C.Root, Run, Bracket)) if (Str(*PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, Name)), TEXT("state")) == TEXT("ready")) Playable.Add(Text(Name));
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("state"), Str(*B, TEXT("state")));
	C.Output->SetArrayField(TEXT("ready"), Playable);
	if (B->HasField(TEXT("places"))) C.Output->SetField(TEXT("places"), B->TryGetField(TEXT("places")));
}

/** Matches as the author wrote them. Every source must exist, and nothing may wait for itself. */
static bool TakeMatches(FContext& C, const FRow& Given, TMap<FString, TSharedRef<FRow>>& All, int32 Entrants)
{
	int64 Position = All.Num();
	TArray<FString> New;
	for (const FString& Name : SortedKeys(Given))
	{
		const FRow* M = Obj(Given, Name);
		C.Where = TEXT("matches.") + Name;
		const auto& Slots = M ? Arr(*M, TEXT("slots")) : TArray<FValue>();
		if (!Id(Name) || Name == TEXT("seed") || All.Contains(Name) || All.Num() >= MaxMatches || !M || Slots.Num() < 2 || Slots.Num() > 32 || !OptionalIntegers(*M, {TEXT("round"), TEXT("order")}, 1, 4096)) return C.Fail(TEXT("invalid_match"));
		for (const auto& Slot : Slots)
		{
			FString From;
			int64 Place = 0;
			if (Slot->Type != EJson::String || !SourceOf(Slot->AsString(), From, Place) || (From == TEXT("seed") ? Place > Entrants : !Given.HasField(From) && !All.Contains(From))) return C.Fail(TEXT("invalid_match"));
		}
		All.Add(Name, NewMatch(TextsOf(Slots), Int(*M, TEXT("round"), 1), Int(*M, TEXT("order"), ++Position)));
		New.Add(Name);
	}
	TSet<FString> Clear;
	for (bool bMore = true; bMore;)
	{
		bMore = false;
		for (const auto& Pair : All)
		{
			if (Clear.Contains(Pair.Key)) continue;
			const bool bWaits = Arr(*Pair.Value, TEXT("slots")).ContainsByPredicate([&](const FValue& Slot) { FString From; int64 Place; SourceOf(Slot->AsString(), From, Place); return From != TEXT("seed") && !Clear.Contains(From); });
			if (!bWaits) { Clear.Add(Pair.Key); bMore = true; }
		}
	}
	for (const FString& Name : New) if (!Clear.Contains(Name)) { C.Where = TEXT("matches.") + Name; return C.Fail(TEXT("match_cycle")); }
	C.Where.Reset();
	return true;
}

static void StoreMatches(FContext& C, const FString& Run, const FString& Bracket, const TMap<FString, TSharedRef<FRow>>& All)
{
	for (const auto& Pair : All)
	{
		if (PartOf(*C.Root, Part::Matches, Run, MatchKey(Bracket, Pair.Key))) continue;
		Pair.Value->SetStringField(TEXT("state"), TEXT("waiting"));
		PutPart(C, Part::Matches, Run, MatchKey(Bracket, Pair.Key), Pair.Value);
	}
}

static bool CreateBracket(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("bracket")), Kind = Str(A, TEXT("kind"), A.HasField(TEXT("matches")) ? TEXT("graph") : TEXT("single"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || !Run.Is(TEXT("active"))) return C.Fail(TEXT("inactive_run"));
	const int64 BestOf = Positive(A, TEXT("best_of"), 1, 99);
	const auto& Points = Arr(A, TEXT("points"));
	if (!Id(Key) || PartOf(*C.Root, Part::Brackets, Run.Key, Key) || PartsOf(*C.Root, Part::Brackets, Run.Key).Num() >= 64 || (Kind != TEXT("single") && Kind != TEXT("round_robin") && Kind != TEXT("graph") && Kind != TEXT("open")) ||
		!BestOf || BestOf % 2 == 0 || !IdList(A, TEXT("entrants")) || !OptionalFields(A, EJson::Boolean, {TEXT("third_place"), TEXT("shuffle"), TEXT("low_wins")}) || !OptionalFields(A, EJson::Array, {TEXT("points"), TEXT("tie_order")}) ||
		!OptionalIntegers(A, {TEXT("draw_points")}, 0, MAX_int32) || !OptionalIds(A, {TEXT("deciding")}) || Points.Num() > 32 || Points.ContainsByPredicate([](const FValue& V) { return !V || V->Type != EJson::Number || V->AsNumber() < 0 || V->AsNumber() > MAX_int32 || FMath::Frac(V->AsNumber()) != 0; }) ||
		A.HasField(TEXT("matches")) != (Kind == TEXT("graph")) || (Kind == TEXT("graph") && !Obj(A, TEXT("matches")))) return C.Fail(TEXT("invalid_bracket"));
	for (const auto& V : Arr(A, TEXT("tie_order")))
		if (!V || V->Type != EJson::String || !TArray<FString>({TEXT("points"), TEXT("wins"), TEXT("head"), TEXT("difference"), TEXT("scored"), TEXT("against")}).Contains(V->AsString())) return C.Fail(TEXT("invalid_bracket"));
	if (!CheckList(C, A, TEXT("actions")) || !CheckNames(C, A.TryGetField(TEXT("actions")), {TEXT("bracket"), TEXT("winner"), TEXT("second")}, TEXT("actions"))) return false;
	TArray<FString> Entrants = TextsOf(Arr(A, TEXT("entrants")));
	if (!A.HasField(TEXT("entrants")))
	{
		TArray<TPair<int64, FString>> Members;
		for (const FString& Who : PartsOf(*C.Root, Part::Members, Run.Key)) if (const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Who); Standing(*P)) Members.Emplace(Int(*P, TEXT("admission")), Who);
		Members.Sort([](const TPair<int64, FString>& L, const TPair<int64, FString>& R) { return L.Key < R.Key; });
		for (const auto& Entry : Members) Entrants.Add(Entry.Value);
	}
	if (Entrants.Num() < 2 || Entrants.Num() > MaxEntrants || (Kind == TEXT("round_robin") && Entrants.Num() > 32)) return C.Fail(TEXT("no_entrants"));
	if (Bool(A, TEXT("shuffle")))
		for (int32 I = Entrants.Num() - 1; I > 0; --I) Entrants.Swap(I, FMath::Min(I, int32(C.RandomOf(FString::Printf(TEXT("%s|%d"), *StreamOf(Run, TEXT("seeds|") + Key), I)) * (I + 1))));
	TMap<FString, TSharedRef<FRow>> All;
	if (Kind == TEXT("single")) PlanSingle(Entrants.Num(), Bool(A, TEXT("third_place")), All);
	else if (Kind == TEXT("round_robin")) PlanRobin(Entrants.Num(), All);
	else if (Kind == TEXT("graph") && !TakeMatches(C, *Obj(A, TEXT("matches")), All, Entrants.Num())) return false;
	if (A.HasField(TEXT("deciding")) && !All.Contains(Str(A, TEXT("deciding")))) return C.Fail(TEXT("invalid_bracket"));
	auto B = MakeShared<FRow>();
	B->SetStringField(TEXT("state"), TEXT("open"));
	B->SetStringField(TEXT("kind"), Kind);
	B->SetArrayField(TEXT("entrants"), ValuesOf(Entrants));
	B->SetNumberField(TEXT("best_of"), BestOf);
	for (const TCHAR* Field : {TEXT("points"), TEXT("draw_points"), TEXT("tie_order"), TEXT("low_wins"), TEXT("deciding"), TEXT("actions")}) if (A.HasField(Field)) B->SetField(Field, A.TryGetField(Field));
	PutPart(C, Part::Brackets, Run.Key, Key, B);
	StoreMatches(C, Run.Key, Key, All);
	if (!MoveOn(C, Run.Key, Key)) return false;
	ShowBracket(C, Run.Key, Key);
	C.Output->SetArrayField(TEXT("entrants"), ValuesOf(Entrants));
	C.Output->SetNumberField(TEXT("matches"), All.Num());
	return C.Error.IsEmpty();
}

/** Add matches to a bracket that the host pairs itself, or say that no more will come. */
static bool AddMatches(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("bracket"));
	const FHeld B = Run ? PartOf(*C.Root, Part::Brackets, Run.Key, Key) : FHeld();
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!B || !Run.Is(TEXT("active"))) return C.Fail(TEXT("unknown_bracket"));
	const FRow* Given = Obj(A, TEXT("matches"));
	if (Str(*B, TEXT("kind")) != TEXT("open") || Bool(*B, TEXT("complete")) || (A.HasField(TEXT("matches")) && !Given) || !OptionalFields(A, EJson::Boolean, {TEXT("complete")}) || (!Given && !Bool(A, TEXT("complete")))) return C.Fail(TEXT("bracket_closed"));
	TMap<FString, TSharedRef<FRow>> All;
	for (const FString& Name : MatchesOf(*C.Root, Run.Key, Key)) All.Add(Name, Clone(*PartOf(*C.Root, Part::Matches, Run.Key, MatchKey(Key, Name))));
	if (Given && !TakeMatches(C, *Given, All, Arr(*B, TEXT("entrants")).Num())) return false;
	StoreMatches(C, Run.Key, Key, All);
	if (Bool(A, TEXT("complete"))) EditPart(C, Part::Brackets, Run.Key, Key).SetBoolField(TEXT("complete"), true);
	if (!MoveOn(C, Run.Key, Key)) return false;
	ShowBracket(C, Run.Key, Key);
	return C.Error.IsEmpty();
}

/** The last place of a match that means something: another match takes it, it earns points, or the match decides the
 * bracket and everybody wants to know the places. */
static int32 LastPlaceThatCounts(const FRow& Root, const FString& Run, const FString& Bracket, const FString& Match, int32 Entrants)
{
	const FHeld B = PartOf(Root, Part::Brackets, Run, Bracket);
	const TArray<FString> Names = MatchesOf(Root, Run, Bracket);
	if (Knockout(*B) && (Match == Str(*B, TEXT("deciding"), Names.Contains(TEXT("final")) ? TEXT("final") : *Names.Last()) || Match == TEXT("third"))) return Entrants;
	int32 Last = 1;
	const auto& Points = Arr(*B, TEXT("points"));
	for (int32 I = 0; I < Points.Num(); ++I) if (Points[I]->AsNumber() > 0) Last = FMath::Max(Last, I + 1);
	for (const FString& Name : Names)
		for (const FString& Slot : TextsOf(Arr(*PartOf(Root, Part::Matches, Run, MatchKey(Bracket, Name)), TEXT("slots"))))
		{
			FString From;
			int64 Place = 0;
			if (SourceOf(Slot, From, Place) && From == Match) Last = FMath::Max(Last, int32(Place));
		}
	return Last;
}

/** The entrants of a match by result: as the host names them, or by score. False when a tie stays open. */
static bool PlacesOf(const FRow& Root, const FString& Run, const FString& Bracket, const FString& Match, const TArray<FString>& Entrants, const FRow& A, TArray<FString>& Out, bool& bDraw)
{
	const FRow& B = *PartOf(Root, Part::Brackets, Run, Bracket);
	const bool bLow = Bool(B, TEXT("low_wins"));
	const FRow* Scores = Obj(A, TEXT("scores"));
	if (A.HasField(TEXT("places")))
	{
		Out = TextsOf(Arr(A, TEXT("places")));
		if (Out.Num() != Entrants.Num()) return false;
		for (const FString& Who : Out) if (!Entrants.Contains(Who)) return false;
		return true;
	}
	if (A.HasField(TEXT("winner")))
	{
		if (!Entrants.Contains(Str(A, TEXT("winner")))) return false;
		if (Entrants.Num() > 2 && !Scores) return false;
	}
	else if (!Scores) return false;
	Out = Entrants;
	// The host may name the winner, for example after a photo finish. The scores place everybody else.
	const FString Winner = Str(A, TEXT("winner"));
	Out.StableSort([&](const FString& L, const FString& R)
	{
		if ((L == Winner) != (R == Winner)) return L == Winner;
		return Scores && (bLow ? Int(*Scores, L) < Int(*Scores, R) : Int(*Scores, L) > Int(*Scores, R));
	});
	if (Out.Num() == 2)
	{
		bDraw = Winner.IsEmpty() && Int(*Scores, Out[0]) == Int(*Scores, Out[1]);
		return !bDraw || !Knockout(B);
	}
	// A tie is open only where one of the two places leads somewhere.
	const int32 Last = LastPlaceThatCounts(Root, Run, Bracket, Match, Out.Num());
	for (int32 I = 1; I < Out.Num() && I <= Last; ++I) if (Out[I - 1] != Winner && Int(*Scores, Out[I]) == Int(*Scores, Out[I - 1])) return false;
	return true;
}

static bool ReportMatch(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("bracket")), Name = Str(A, TEXT("match")), Game = MatchKey(Key, Name);
	const FHeld B = Run ? PartOf(*C.Root, Part::Brackets, Run.Key, Key) : FHeld(), M = B ? PartOf(*C.Root, Part::Matches, Run.Key, Game) : FHeld();
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!M || (!Run.Is(TEXT("active")) && !Run.Is(TEXT("resolving")))) return C.Fail(TEXT("unknown_match"));
	if (Str(*M, TEXT("state")) != TEXT("ready")) return C.Fail(Str(*M, TEXT("state")) == TEXT("finished") ? TEXT("match_closed") : TEXT("match_waiting"));
	const int64 Attempt = Int(*M, TEXT("attempt"), 1);
	// Every reported or voided game has its own number, so a repeated report cannot count twice.
	if (Int(A, TEXT("attempt")) != Attempt) return C.Fail(TEXT("stale_attempt"));
	const TArray<FString> Entrants = TextsOf(Arr(*M, TEXT("entrants")));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("void")}) || !OptionalFields(A, EJson::Object, {TEXT("scores")}) || !IdList(A, TEXT("places")) || !OptionalIds(A, {TEXT("winner")}) || (Bool(A, TEXT("void")) && (A.HasField(TEXT("scores")) || A.HasField(TEXT("places")) || A.HasField(TEXT("winner"))))) return C.Fail(TEXT("invalid_result"));
	if (const FRow* Scores = Obj(A, TEXT("scores")))
	{
		if (Scores->Values.Num() != Entrants.Num()) return C.Fail(TEXT("invalid_result"));
		for (const FString& Who : Entrants) if (!Scores->HasField(Who) || !OptionalIntegers(*Scores, {*Who}, -MAX_int32, MAX_int32)) return C.Fail(TEXT("invalid_result"));
	}
	if (Bool(A, TEXT("void")))
	{
		EditPart(C, Part::Matches, Run.Key, Game).SetNumberField(TEXT("attempt"), Attempt + 1);
		ShowBracket(C, Run.Key, Key);
		C.Output->SetNumberField(TEXT("attempt"), Attempt + 1);
		return true;
	}
	TArray<FString> Order;
	bool bDraw = false;
	if (!PlacesOf(*C.Root, Run.Key, Key, Name, Entrants, A, Order, bDraw)) return C.Fail(A.HasField(TEXT("places")) || !A.HasField(TEXT("scores")) || (A.HasField(TEXT("winner")) && !Entrants.Contains(Str(A, TEXT("winner")))) ? TEXT("invalid_result") : TEXT("tie_unresolved"));
	const int64 Needed = Entrants.Num() == 2 ? Int(*B, TEXT("best_of"), 1) / 2 + 1 : 1;
	bool bOver = true;
	{
		FRow& Row = EditPart(C, Part::Matches, Run.Key, Game);
		if (const FRow* Scores = Obj(A, TEXT("scores")))
		{
			FRow& Total = Ensure(Row, TEXT("scores"));
			for (const FString& Who : Entrants) Total.SetNumberField(Who, Int(Total, Who) + Int(*Scores, Who));
		}
		if (Needed > 1)
		{
			FRow& Wins = Ensure(Row, TEXT("wins"));
			if (!bDraw) Wins.SetNumberField(Order[0], Int(Wins, Order[0]) + 1);
			bOver = !bDraw && Int(Wins, Order[0]) >= Needed;
		}
		Row.SetNumberField(TEXT("attempt"), Attempt + 1);
		if (bOver)
		{
			Row.SetStringField(TEXT("state"), TEXT("finished"));
			Row.SetArrayField(TEXT("places"), ValuesOf(Order));
			if (bDraw) Row.SetBoolField(TEXT("draw"), true);
			auto Event = MatchView(Row);
			for (const TCHAR* Field : {TEXT("slots"), TEXT("order"), TEXT("state"), TEXT("entrants")}) Event->RemoveField(Field);
			Event->SetStringField(TEXT("run"), Run.Key);
			Event->SetStringField(TEXT("bracket"), Key);
			Event->SetStringField(TEXT("match"), Name);
			if (!bDraw) Event->SetStringField(TEXT("winner"), Order[0]);
			C.EmitOwned(TEXT("match_resolved"), Event);
		}
	}
	if (bOver && !MoveOn(C, Run.Key, Key)) return false;
	ShowBracket(C, Run.Key, Key);
	if (!bOver) C.Output->SetNumberField(TEXT("attempt"), Attempt + 1);
	return C.Error.IsEmpty();
}

/** An entrant leaves the tournament. Open and later matches go to the others. */
static bool WithdrawEntrant(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("bracket")), Who = Str(A, TEXT("entrant"));
	const FHeld B = Run ? PartOf(*C.Root, Part::Brackets, Run.Key, Key) : FHeld();
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!B || Str(*B, TEXT("state")) != TEXT("open")) return C.Fail(TEXT("unknown_bracket"));
	TArray<FString> Gone = TextsOf(Arr(*B, TEXT("withdrawn")));
	if (!TextsOf(Arr(*B, TEXT("entrants"))).Contains(Who) || Gone.Contains(Who)) return C.Fail(TEXT("no_entrants"));
	Gone.Add(Who);
	EditPart(C, Part::Brackets, Run.Key, Key).SetArrayField(TEXT("withdrawn"), ValuesOf(Gone));
	if (!MoveOn(C, Run.Key, Key)) return false;
	ShowBracket(C, Run.Key, Key);
	return C.Error.IsEmpty();
}

void RegisterBrackets()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_bracket"), &CreateBracket, TEXT("host run:id bracket:id kind:single|round_robin|graph|open? epoch:int? authority:text? entrants:ids? shuffle:bool? best_of:count? third_place:bool? points:array? draw_points:int? tie_order:array? low_wins:bool? matches:object? deciding:id? actions:steps? > state:id ready:ids entrants:ids matches:int places:ids?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_pair"), &AddMatches, TEXT("host run:id bracket:id epoch:int? authority:text? matches:object? complete:bool? > state:id ready:ids places:ids?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_match"), &ReportMatch, TEXT("host run:id bracket:id match:id attempt:count epoch:int? authority:text? scores:object? winner:id? places:ids? void:bool? > state:id ready:ids attempt:int? places:ids?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_withdraw_entrant"), &WithdrawEntrant, TEXT("host run:id bracket:id entrant:id epoch:int? authority:text? > state:id ready:ids places:ids?"));
}
}
