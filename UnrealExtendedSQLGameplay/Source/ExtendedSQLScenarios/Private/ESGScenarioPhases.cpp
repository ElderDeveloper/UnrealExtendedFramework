// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

// Phases of a run. A fork is one activation of a phase: branches, a threshold, a deadline and the evidence so
// far. A definition may name the phases and the edges between them. Then the run finds its own way.
//
// A result stands as soon as the evidence is certain. What follows from it (the steps of the result, those of the edge
// and the next phase) happens as a whole. If it is refused now, the fork stays "leaving" and the alarm tries it again.
//
// In a phase for members or teams every one of them has a copy of the branches. The fork itself then has one branch for
// each of them and counts who is done.
namespace ESG::Scenarios
{
static constexpr int32 MaxForks = 256;
/** Finished phases that stay beside those that somebody may still ask for. */
static constexpr int32 KeptForks = 32;

static bool IsJoin(const FRow& F) { return Bool(F, TEXT("each")); }
static bool IsCopy(const FRow& F) { return F.HasField(TEXT("of")); }
static FString CopyOf(const FString& Fork, const FString& Subject) { return Fork + TEXT("/") + Subject; }
static bool IsOpen(const FRow& F) { return Str(F, TEXT("state")) == TEXT("open"); }
static FString VisitName(const FString& Phase, int64 Visit) { return Visit == 1 ? Phase : FString::Printf(TEXT("%s_%lld"), *Phase, Visit); }

// --- The graph of a definition

static bool KnownFields(FContext& C, const FRow& Row, std::initializer_list<const TCHAR*> Fields, const FString& Path)
{
	for (const FString& Name : SortedKeys(Row))
	{
		bool bKnown = false;
		for (const TCHAR* Field : Fields) bKnown |= Name == Field;
		if (!bKnown) { C.Where = Path + TEXT(".") + Name; return false; }
	}
	return true;
}

static bool ValidEdge(const FRow& Phases, const FRow& Phase, const FRow& Edge, bool bShared)
{
	const FString On = Str(Edge, TEXT("on"), TEXT("success")), End = Str(Edge, TEXT("end"));
	const FRow* Branches = Obj(Phase, TEXT("branches"));
	return Id(Str(Edge, TEXT("id"))) && OptionalFields(Edge, EJson::String, {TEXT("on"), TEXT("branch"), TEXT("to"), TEXT("end")}) && OptionalIntegers(Edge, {TEXT("priority")}, 0, MAX_int32) &&
		(On == TEXT("success") || On == TEXT("failure") || On == TEXT("expired") || On == TEXT("any")) && Edge.HasField(TEXT("to")) != Edge.HasField(TEXT("end")) &&
		(!Edge.HasField(TEXT("to")) || Obj(Phases, Str(Edge, TEXT("to")))) && (!Edge.HasField(TEXT("end")) || End == TEXT("success") || End == TEXT("failure")) &&
		// The branches of a member or a team lead nowhere. Only the phase as a whole has a way on.
		(!Edge.HasField(TEXT("branch")) || (bShared && Branches && Branches->HasField(Str(Edge, TEXT("branch"))) && On != TEXT("expired") && On != TEXT("any"))) &&
		(!Edge.HasField(TEXT("when")) || Edge.HasTypedField<EJson::Object>(TEXT("when")) || Edge.HasTypedField<EJson::Array>(TEXT("when")));
}

/** Where a phase can lead: the targets of its edges and its route for the case that no guard passes. */
static TArray<FString> Targets(const FRow& Phase, bool& bEnds)
{
	TArray<FString> Out;
	for (const auto& Entry : Arr(Phase, TEXT("edges")))
	{
		if (AsRow(Entry)->HasField(TEXT("end"))) bEnds = true;
		else Out.AddUnique(Str(*AsRow(Entry), TEXT("to")));
	}
	const FString Otherwise = Str(Phase, TEXT("otherwise"), TEXT("fail"));
	if (Otherwise == TEXT("fail")) bEnds = true;
	else if (Otherwise != TEXT("wait")) Out.AddUnique(Otherwise);
	return Out;
}

bool NamesPhase(const FRow& Phases, const FString& Name)
{
	if (Obj(Phases, Name)) return true;
	int32 At = INDEX_NONE;
	if (!Name.FindLastChar(TEXT('_'), At)) return false;
	const FRow* Phase = Obj(Phases, Name.Left(At));
	const int64 Visit = FCString::Atoi64(*Name.RightChop(At + 1));
	return Phase && Visit > 1 && Visit <= Int(*Phase, TEXT("visits"), 1) && VisitName(Name.Left(At), Visit) == Name;
}

/** The places of a phase, tried once without anybody in them. A phase without a place would stop the run in the middle. */
static bool CheckSites(FContext& C, const FString& Name, const FRow& Phase, const FString& Path)
{
	FRow Trial;
	for (const auto& Pair : Obj(Phase, TEXT("branches"))->Values) Ensure(Ensure(Trial, TEXT("branches")), FString(*Pair.Key));
	if (PlanSites(C, FString(), Name, Trial, Phase)) return true;
	C.Where = Path + (Phase.HasField(TEXT("needs")) ? TEXT(".needs") : TEXT(".sites"));
	return false;
}

static bool CheckPhase(FContext& C, const FRow& Phases, const FString& Name, const FRow* Teams)
{
	const bool bTeams = Teams != nullptr;
	const FRow* Phase = Obj(Phases, Name);
	const FString Path = TEXT("phases.") + Name;
	C.Where = Path;
	const FRow* Branches = Phase ? Obj(*Phase, TEXT("branches")) : nullptr;
	const FString Otherwise = Phase ? Str(*Phase, TEXT("otherwise"), TEXT("fail")) : FString(), Scope = Phase ? Str(*Phase, TEXT("scope"), TEXT("shared")) : FString();
	const bool bShared = Scope == TEXT("shared"), bMember = Scope == TEXT("member");
	if (!Id(Name) || !Phase || !Branches || Branches->Values.IsEmpty() || Branches->Values.Num() > 32 || !Positive(*Phase, TEXT("required"), Branches->Values.Num(), Branches->Values.Num()) ||
		!Positive(*Phase, TEXT("visits"), 1, 128) || !OptionalIntegers(*Phase, {TEXT("duration")}, 1, MAX_int32) || !OptionalIntegers(*Phase, {TEXT("drain")}, 0, MAX_int32) || !IdList(*Phase, TEXT("waits_for")) ||
		!OptionalFields(*Phase, EJson::Object, {TEXT("needs"), TEXT("sites")}) || !OptionalFields(*Phase, EJson::Array, {TEXT("edges")}) || !OptionalFields(*Phase, EJson::String, {TEXT("otherwise"), TEXT("scope")}) ||
		Arr(*Phase, TEXT("edges")).Num() > 32 || (Otherwise != TEXT("fail") && Otherwise != TEXT("wait") && !Obj(Phases, Otherwise)) || (!bShared && !bMember && Scope != TEXT("team")) || (Scope == TEXT("team") && !bTeams) ||
		(Phase->HasField(TEXT("subjects")) && (bShared || !Positive(*Phase, TEXT("subjects"), 0, 64)))) return C.Fail(TEXT("invalid_phase"));
	if (!KnownFields(C, *Phase, {TEXT("branches"), TEXT("required"), TEXT("visits"), TEXT("duration"), TEXT("drain"), TEXT("waits_for"), TEXT("needs"), TEXT("sites"), TEXT("checks"), TEXT("edges"), TEXT("otherwise"), TEXT("scope"),
		TEXT("subjects"), TEXT("on_enter"), TEXT("on_success"), TEXT("on_failure"), TEXT("crew"), TEXT("proofs"), TEXT("finds"), TEXT("rounds"), TEXT("on_round"), TEXT("enough"), TEXT("present"), TEXT("goes_home")}, Path)) return C.Fail(TEXT("invalid_phase"));
	if (!CheckAuthored(C, *Phase, Teams, Path, bShared)) return false;
	C.Where = Path;
	for (const auto& Pair : Branches->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Branches, FString(*Pair.Key), 0, 32)) { C.Where = Path + TEXT(".branches.") + FString(*Pair.Key); return C.Fail(TEXT("invalid_attempt_limit")); }
	// A later visit has its number behind the name. Nobody could tell it from a phase of that name.
	const int64 Visits = Int(*Phase, TEXT("visits"), 1);
	for (int64 Visit = 2; Visit <= Visits; ++Visit)
		if (const FString Later = VisitName(Name, Visit); !Id(Later) || Phases.HasField(Later)) { C.Where = TEXT("phases.") + (Id(Later) ? Later : Name); return C.Fail(TEXT("ambiguous_phase")); }
	if ((Phase->HasField(TEXT("needs")) || Phase->HasField(TEXT("sites"))) && !CheckSites(C, Name, *Phase, Path)) return false;
	for (const TCHAR* Field : {TEXT("on_enter"), TEXT("on_success"), TEXT("on_failure")})
	{
		if (!CheckList(C, *Phase, Field, Path)) return false;
		const FValue Work = Phase->TryGetField(Field);
		const FString Place = Path + TEXT(".") + Field;
		const bool bAll = bShared || FCString::Strcmp(Field, TEXT("on_enter")) == 0;
		if (bAll ? !CheckNames(C, Work, {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence")}, Place) :
			bMember ? !CheckNames(C, Work, {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence"), TEXT("participant"), TEXT("player")}, Place) :
			!CheckNames(C, Work, {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence"), TEXT("team")}, Place)) return false;
	}
	TSet<FString> Names;
	const auto& Edges = Arr(*Phase, TEXT("edges"));
	for (int32 I = 0; I < Edges.Num(); ++I)
	{
		const FRow* Edge = AsRow(Edges[I]);
		const FString Place = Path + FString::Printf(TEXT(".edges[%d]"), I);
		C.Where = Place;
		if (!Edge || !ValidEdge(Phases, *Phase, *Edge, bShared) || Names.Contains(Str(*Edge, TEXT("id"))) ||
			!KnownFields(C, *Edge, {TEXT("id"), TEXT("on"), TEXT("branch"), TEXT("to"), TEXT("end"), TEXT("priority"), TEXT("when"), TEXT("actions")}, Place)) return C.Fail(TEXT("invalid_edge"));
		Names.Add(Str(*Edge, TEXT("id")));
		if (!CheckList(C, *Edge, TEXT("actions"), Place) || !CheckNames(C, Edge->TryGetField(TEXT("actions")), {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence")}, Place + TEXT(".actions")) ||
			!CheckNames(C, Edge->TryGetField(TEXT("when")), {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence")}, Place + TEXT(".when"))) return false;
		if (Edge->HasField(TEXT("when")))
			if (const FString Reason = CheckCondition(C, Edge->TryGetField(TEXT("when")), C.Where, Place + TEXT(".when"), true); !Reason.IsEmpty()) return C.Fail(Reason);
	}
	return true;
}

bool CheckTooFew(FContext& C, const FRow& Definition)
{
	const FRow* Phases = Obj(Definition, TEXT("phases"));
	const FRow* Way = Obj(Definition, TEXT("too_few"));
	if (!Definition.HasField(TEXT("too_few"))) return true;
	C.Where = TEXT("too_few");
	const FString End = Way ? Str(*Way, TEXT("end")) : FString();
	if (!Way || !Phases || !KnownFields(C, *Way, {TEXT("to"), TEXT("end"), TEXT("actions")}, TEXT("too_few")) || Way->HasField(TEXT("to")) == Way->HasField(TEXT("end")) ||
		(Way->HasField(TEXT("to")) ? !Obj(*Phases, Str(*Way, TEXT("to"))) : End != TEXT("success") && End != TEXT("failure"))) return C.Fail(TEXT("invalid_edge"));
	if (!CheckList(C, *Way, TEXT("actions"), TEXT("too_few")) || !CheckNames(C, Way->TryGetField(TEXT("actions")), {}, TEXT("too_few.actions"))) return false;
	C.Where.Reset();
	return true;
}

bool CheckPhases(FContext& C, const FRow& Definition, TArray<FValue>& Unreachable)
{
	const FRow* Phases = Obj(Definition, TEXT("phases"));
	if (!Phases) return !Definition.HasField(TEXT("first")) || C.Fail(TEXT("invalid_phase"));
	const FString First = Str(Definition, TEXT("first"));
	if (Phases->Values.Num() > 64 || !Obj(*Phases, First)) { C.Where = TEXT("first"); return C.Fail(TEXT("invalid_phase")); }
	for (const FString& Name : SortedKeys(*Phases)) if (!CheckPhase(C, *Phases, Name, Obj(Definition, TEXT("teams")))) return false;
	C.Where.Reset();
	// Everything that can be reached must be able to end. A loop needs a way out.
	TSet<FString> Seen = {First}, Ends;
	if (const FRow* Few = Obj(Definition, TEXT("too_few")); Few && Few->HasField(TEXT("to"))) Seen.Add(Str(*Few, TEXT("to")));
	for (bool bMore = true; bMore;)
	{
		const int32 Before = Seen.Num() + Ends.Num();
		for (const FString& Name : SortedKeys(*Phases))
		{
			bool bEnds = false;
			const auto Next = Targets(*Obj(*Phases, Name), bEnds);
			if (Seen.Contains(Name)) Seen.Append(Next);
			if (bEnds || Next.ContainsByPredicate([&Ends](const FString& To) { return Ends.Contains(To); })) Ends.Add(Name);
		}
		bMore = Seen.Num() + Ends.Num() > Before;
	}
	for (const FString& Name : SortedKeys(*Phases))
	{
		if (!Seen.Contains(Name)) Unreachable.Add(Text(Name));
		else if (!Ends.Contains(Name)) { C.Where = TEXT("phases.") + Name; return C.Fail(TEXT("no_way_out")); }
	}
	return true;
}

// --- Activations

static TSharedRef<FRow> ForkView(const FString& Run, const FString& Fork, const FRow& F)
{
	auto Row = Clone(F);
	for (const TCHAR* Field : {TEXT("on_success"), TEXT("on_failure"), TEXT("retry"), TEXT("paid"), TEXT("each"), TEXT("all"), TEXT("of"), TEXT("passed"), TEXT("sequence")}) Row->RemoveField(Field);
	Row->SetStringField(TEXT("run"), Run);
	Row->SetStringField(TEXT("fork"), Fork);
	return Row;
}

/** What events say about an activation. */
static TSharedRef<FRow> Notice(const FString& Run, const FString& Fork, const FRow& F)
{
	auto Row = MakeShared<FRow>();
	Row->SetStringField(TEXT("run"), Run);
	Row->SetStringField(TEXT("fork"), Fork);
	for (const TCHAR* Field : {TEXT("phase"), TEXT("visit"), TEXT("state"), TEXT("revision"), TEXT("start"), TEXT("required"), TEXT("deadline"), TEXT("parent"), TEXT("scope"), TEXT("subject"), TEXT("expired")})
		if (F.HasField(Field)) Row->SetField(Field, F.TryGetField(Field));
	return Row;
}

static FString CounterOf(const FString& Phase, const FString& Subject) { return Subject.IsEmpty() ? Phase : Phase + TEXT("/") + Subject; }

/** How often a phase was entered, for a member or a team if it belongs to one. */
static int64 VisitsOf(const FRow& Root, const FString& Run, const FString& Phase, const FString& Subject = {})
{
	const FRow* Folded = Obj(*FindRun(Root, Run), TEXT("visits"));
	int64 Count = Folded ? Int(*Folded, CounterOf(Phase, Subject)) : 0;
	for (const FString& Key : PartsOf(Root, Part::Forks, Run))
		if (const FHeld F = PartOf(Root, Part::Forks, Run, Key); !IsCopy(*F) && Str(*F, TEXT("phase"), Key) == Phase && Str(*F, TEXT("subject")) == Subject) ++Count;
	return Count;
}

/** A run that goes on for as long as its world keeps only the numbers of its oldest phases. What the way out, the last
 * checkpoint or an open decision still asks for stays. */
static void Fold(FContext& C, const FRun& Run)
{
	TSet<FString> Needed = {Str(*Run, TEXT("waiting")), Str(*Run, TEXT("phase"))};
	if (const FRow* Ending = Obj(*Run, TEXT("ending"))) Needed.Add(Str(*Ending, TEXT("fork")));
	for (const FString& Key : PartsOf(*C.Root, Part::Saved, Run.Key)) if (IsOpen(*PartOf(*C.Root, Part::Saved, Run.Key, Key))) Needed.Add(Key);
	TArray<TPair<int64, FString>> Old;
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
		if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key); !IsOpen(*F) && !IsCopy(*F) && !Bool(*F, TEXT("leaving")) && !Needed.Contains(Key)) Old.Emplace(Int(*F, TEXT("start")), Key);
	Old.Sort([](const TPair<int64, FString>& L, const TPair<int64, FString>& R) { return L.Key != R.Key ? L.Key < R.Key : L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0; });
	// The way out counts a phase once, so its last success is enough.
	const FRow* Exit = Obj(*Run.Plan, TEXT("exit"));
	TSet<FString> Counts;
	for (const auto& Name : Exit ? Arr(*Exit, TEXT("forks")) : TArray<FValue>())
		for (int32 I = Old.Num() - 1; I >= 0; --I)
			if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Old[I].Value); Str(*F, TEXT("state")) == TEXT("success") && (Old[I].Value == Name->AsString() || Str(*F, TEXT("phase")) == Name->AsString())) { Counts.Add(Old[I].Value); break; }
	for (int32 I = 0; I + KeptForks < Old.Num(); ++I)
	{
		const FString Key = Old[I].Value;
		if (Counts.Contains(Key)) continue;
		const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key);
		const FString Counter = CounterOf(Str(*F, TEXT("phase"), Key), Str(*F, TEXT("subject")));
		FRow& Visits = Ensure(Edit(C, Run.Key), TEXT("visits"));
		Visits.SetNumberField(Counter, Int(Visits, Counter) + 1);
		DropPart(C, Part::Forks, Run.Key, Key);
	}
}

static bool SetBranches(FContext& C, FRow& F, const FRow& Branches)
{
	for (const auto& Pair : Branches.Values)
	{
		if (!Id(FString(*Pair.Key)) || !Positive(Branches, FString(*Pair.Key), 0, 32)) return C.Fail(TEXT("invalid_attempt_limit"));
		FRow& Branch = Ensure(Ensure(F, TEXT("branches")), FString(*Pair.Key));
		Branch.SetNumberField(TEXT("limit"), Int(Branches, FString(*Pair.Key)));
		Branch.SetNumberField(TEXT("attempt"), 1);
		Branch.SetStringField(TEXT("state"), TEXT("open"));
	}
	return true;
}

/** The members or teams that have a phase of their own now. */
static TArray<FString> SubjectsOf(const FContext& C, const FString& Run, const FString& Scope)
{
	TArray<FString> Out;
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run, Key);
		if (Bool(*P, TEXT("final")) || Spectates(*P)) continue;
		if (const FString Subject = Scope == TEXT("team") ? Str(*P, TEXT("team")) : Key; !Subject.IsEmpty()) Out.AddUnique(Subject);
	}
	Out.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	return Out;
}

static void DropCopies(FContext& C, const FString& Run, const FString& Fork)
{
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run)) if (Str(*PartOf(*C.Root, Part::Forks, Run, Key), TEXT("of")) == Fork) DropPart(C, Part::Forks, Run, Key);
}

/** Everybody who takes part has a copy of the branches. Whoever comes later gets one too, and whoever is gone decides
 * nothing any more. */
static bool FillCopies(FContext& C, const FString& Key, const FString& ForkId)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const FRow* Phases = Obj(*Run.Plan, TEXT("phases"));
	const FHeld Phase = Hold(Phases, Str(*F, TEXT("phase")));
	if (!Phase || !IsJoin(*F) || !IsOpen(*F)) return true;
	const FString Scope = Str(*F, TEXT("scope"));
	const TArray<FString> Here = SubjectsOf(C, Key, Scope);
	const FRow None;
	const FRow& Known = Obj(*F, TEXT("branches")) ? *Obj(*F, TEXT("branches")) : None;
	TMap<FString, FString> Next;
	for (const auto& Pair : Known.Values) Next.Add(FString(*Pair.Key), Str(*AsRow(Pair.Value), TEXT("state")));
	bool bNews = false;
	for (const FString& Who : Here)
	{
		const FString Copy = CopyOf(ForkId, Who);
		if (const FString* State = Next.Find(Who); State && *State != TEXT("cancelled") && (*State != TEXT("open") || PartOf(*C.Root, Part::Forks, Key, Copy))) continue;
		auto Own = MakeShared<FRow>();
		Own->SetStringField(TEXT("state"), TEXT("open"));
		Own->SetStringField(TEXT("of"), ForkId);
		for (const TCHAR* Field : {TEXT("phase"), TEXT("visit"), TEXT("scope")}) Own->SetField(Field, F->TryGetField(Field));
		Own->SetStringField(TEXT("subject"), Who);
		Own->SetNumberField(TEXT("revision"), 1);
		const FHeld Member = Scope == TEXT("member") ? PartOf(*C.Root, Part::Members, Key, Who) : FHeld();
		// What happened before somebody came does not count for them.
		Own->SetNumberField(TEXT("start"), FMath::Max(Int(*F, TEXT("start")), Member ? Int(*Member, TEXT("sequence")) : 0));
		const FRow& Branches = *Obj(*Phase, TEXT("branches"));
		Own->SetNumberField(TEXT("required"), Int(*Phase, TEXT("required"), Branches.Values.Num()));
		if (!SetBranches(C, *Own, Branches) || !PlanSites(C, Key, Copy, *Own, *Phase)) return false;
		if (PartsOf(*C.Root, Part::Forks, Key).Num() >= MaxForks) return C.Fail(TEXT("fork_limit"));
		PutPart(C, Part::Forks, Key, Copy, Own);
		Next.Add(Who, TEXT("open"));
		bNews = true;
	}
	for (auto& Pair : Next)
	{
		if (Pair.Value != TEXT("open") || Here.Contains(Pair.Key)) continue;
		Pair.Value = TEXT("cancelled");
		DropPart(C, Part::Forks, Key, CopyOf(ForkId, Pair.Key));
		bNews = true;
	}
	if (!bNews) return true;
	int32 Count = 0;
	FRow& Row = EditPart(C, Part::Forks, Key, ForkId);
	FRow& All = Ensure(Row, TEXT("branches"));
	for (const auto& Pair : Next)
	{
		Count += Pair.Value != TEXT("cancelled");
		FRow& Branch = Ensure(All, Pair.Key);
		if (Str(Branch, TEXT("state")) == Pair.Value) continue;
		for (const TCHAR* Field : {TEXT("limit"), TEXT("attempt")}) Branch.SetNumberField(Field, 1);
		Branch.RemoveField(TEXT("cause"));
		Branch.SetStringField(TEXT("state"), Pair.Value);
	}
	if (Bool(Row, TEXT("all"))) Row.SetNumberField(TEXT("required"), FMath::Max(1, Count));
	Bump(C, Key, TEXT("objectives"));
	return C.Error.IsEmpty();
}

bool MatchSubjects(FContext& C, const FString& Run)
{
	const FRun R = FindRun(*C.Root, Run);
	if (!R || !R.Is(TEXT("active")) || !Obj(*R.Plan, TEXT("phases"))) return C.Error.IsEmpty();
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run)) if (const FHeld F = PartOf(*C.Root, Part::Forks, Run, Key); F && IsJoin(*F) && IsOpen(*F) && !FillCopies(C, Run, Key)) return false;
	return C.Error.IsEmpty();
}

static bool OpenFork(FContext& C, const FRun& Run, const FRow& A, bool bAuthored)
{
	const FRow* Branches = Obj(A, TEXT("branches"));
	const FString Fork = Str(A, TEXT("fork")), Scope = Str(A, TEXT("scope"), TEXT("shared"));
	if (!Branches || Branches->Values.Num() > 32 || !Id(Fork) || !Positive(A, TEXT("required"), Branches->Values.Num(), Branches->Values.Num())) return C.Fail(TEXT("invalid_fork"));
	if (PartsOf(*C.Root, Part::Forks, Run.Key).Num() + 64 > MaxForks) Fold(C, Run);
	const TArray<FString> All = PartsOf(*C.Root, Part::Forks, Run.Key);
	if (All.Contains(Fork)) return C.Fail(TEXT("duplicate_fork"));
	const FString Subject = bAuthored ? FString() : Scope == TEXT("team") ? Str(A, TEXT("team")) : Scope == TEXT("member") ? Str(A, TEXT("participant")) : FString();
	// During a pause the clock of the run stands. The time of the phase begins when it goes on.
	const int64 Clock = ClockOf(C, *Run);
	if (All.Num() >= MaxForks) return C.Fail(TEXT("fork_limit"));
	if (!OptionalIds(A, {TEXT("phase"), TEXT("parent"), TEXT("scope"), TEXT("team"), TEXT("participant")}) || !OptionalIntegers(A, {TEXT("sequence")}, Int(*Run, TEXT("sequence"))) ||
		!OptionalIntegers(A, {TEXT("duration")}, 1, MAX_int32) || !OptionalIntegers(A, {TEXT("drain")}, 0, MAX_int32) || !OptionalFields(A, EJson::Boolean, {TEXT("auto")}) || !IdList(A, TEXT("waits_for")) ||
		Clock > LastTick - Int(A, TEXT("duration")) - Int(A, TEXT("drain")) - 1 || (!bAuthored && A.HasField(TEXT("parent")) && !All.Contains(Str(A, TEXT("parent")))) ||
		(Scope != TEXT("shared") && Scope != TEXT("team") && Scope != TEXT("member")) || (Scope != TEXT("shared") && !bAuthored && !Id(Subject))) return C.Fail(TEXT("invalid_fork"));
	// Those of a definition have been checked when it was stored.
	for (const TCHAR* Field : {TEXT("on_success"), TEXT("on_failure")})
		if (!bAuthored && (!CheckList(C, A, Field) || !CheckNames(C, A.TryGetField(Field), {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence")}, Field))) return false;
	const FString Phase = Str(A, TEXT("phase"), Fork);
	const FRow* Loops = Obj(*Run.Plan, TEXT("loops"));
	const int64 Visit = VisitsOf(*C.Root, Run.Key, Phase, Subject) + 1;
	if (!bAuthored)
	{
		for (const FString& Other : All)
			if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Other); IsOpen(*F) && !IsCopy(*F) && Str(*F, TEXT("phase"), Other) == Phase && Str(*F, TEXT("subject")) == Subject) return C.Fail(TEXT("phase_open"));
		if (Visit > (Loops ? Int(*Loops, Phase, 1) : 1)) return C.Fail(TEXT("loop_limit"));
	}
	auto F = MakeShared<FRow>();
	F->SetStringField(TEXT("state"), TEXT("open"));
	F->SetStringField(TEXT("phase"), Phase);
	F->SetNumberField(TEXT("visit"), Visit);
	F->SetNumberField(TEXT("revision"), 1);
	F->SetStringField(TEXT("scope"), Scope);
	if (!Subject.IsEmpty()) F->SetStringField(TEXT("subject"), Subject);
	if (A.HasField(TEXT("parent"))) F->SetStringField(TEXT("parent"), Str(A, TEXT("parent")));
	if (A.HasField(TEXT("duration"))) F->SetNumberField(TEXT("deadline"), Clock + Int(A, TEXT("duration")));
	if (bAuthored) F->SetBoolField(TEXT("authored"), true);
	if (Bool(A, TEXT("auto"), bAuthored)) F->SetBoolField(TEXT("auto"), true);
	if (Int(A, TEXT("drain")) > 0) F->SetNumberField(TEXT("drain"), Int(A, TEXT("drain")));
	if (bAuthored && A.HasField(TEXT("enough"))) F->SetNumberField(TEXT("enough"), Int(A, TEXT("enough")));
	if (bAuthored && A.HasField(TEXT("rounds"))) F->SetNumberField(TEXT("round"), 1);
	for (const TCHAR* Field : {TEXT("on_success"), TEXT("on_failure"), TEXT("waits_for")}) if (!Arr(A, Field).IsEmpty()) F->SetArrayField(Field, Arr(A, Field));
	F->SetNumberField(TEXT("start"), Int(A, TEXT("sequence"), Int(*Run, TEXT("sequence"))));
	if (bAuthored && Scope != TEXT("shared"))
	{
		F->SetBoolField(TEXT("each"), true);
		const int32 Count = SubjectsOf(C, Run.Key, Scope).Num();
		if (!A.HasField(TEXT("subjects"))) F->SetBoolField(TEXT("all"), true);
		F->SetNumberField(TEXT("required"), FMath::Max<int64>(1, FMath::Min<int64>(Int(A, TEXT("subjects"), Count), Count)));
		Ensure(*F, TEXT("branches"));
		PutPart(C, Part::Forks, Run.Key, Fork, F);
		if (!FillCopies(C, Run.Key, Fork)) return false;
	}
	else
	{
		F->SetNumberField(TEXT("required"), Int(A, TEXT("required"), Branches->Values.Num()));
		if (!SetBranches(C, *F, *Branches) || !PlanSites(C, Run.Key, Fork, *F, A)) return false;
		PutPart(C, Part::Forks, Run.Key, Fork, F);
	}
	C.EmitOwned(TEXT("phase_entered"), Notice(Run.Key, Fork, *PartOf(*C.Root, Part::Forks, Run.Key, Fork)));
	Bump(C, Run.Key, TEXT("objectives"));
	return C.Error.IsEmpty();
}

static bool Fork(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run || C.bResolvedIntent || !Run.Is(TEXT("active"))) return C.Fail(TEXT("invalid_fork"));
	if (!OpenFork(C, Run, A, false)) return false;
	C.Output = ForkView(Run.Key, Str(A, TEXT("fork")), *PartOf(*C.Root, Part::Forks, Run.Key, Str(A, TEXT("fork"))));
	return true;
}

bool EnterPhase(FContext& C, const FString& Key, const FString& Phase, int64 Sequence, const FString& Parent)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FRow* Phases = Obj(*Run.Plan, TEXT("phases"));
	const FHeld P = Hold(Phases, Phase);
	const int64 Visit = VisitsOf(*C.Root, Key, Phase) + 1;
	if (!P || Visit > Int(*P, TEXT("visits"), 1)) return false;
	auto A = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("branches"), TEXT("required"), TEXT("duration"), TEXT("drain"), TEXT("needs"), TEXT("sites"), TEXT("checks"), TEXT("waits_for"), TEXT("scope"), TEXT("subjects"), TEXT("on_success"), TEXT("on_failure"), TEXT("enough"), TEXT("rounds")})
		if (P->HasField(Field)) A->SetField(Field, P->TryGetField(Field));
	const FString Fork = VisitName(Phase, Visit);
	A->SetStringField(TEXT("fork"), Fork);
	A->SetStringField(TEXT("phase"), Phase);
	A->SetNumberField(TEXT("sequence"), FMath::Max(Sequence, Int(*Run, TEXT("sequence"))));
	if (!Parent.IsEmpty()) A->SetStringField(TEXT("parent"), Parent);
	if (!OpenFork(C, Run, *A, true)) return false;
	Edit(C, Key).SetStringField(TEXT("phase"), Fork);
	if (!Perform(C, Key, Arr(*P, TEXT("on_enter")), {{TEXT("fork"), Text(Fork)}, {TEXT("phase"), Text(Phase)}, {TEXT("visit"), Number(Visit)}, {TEXT("sequence"), Number(Sequence)}}, ActorOf(C, Key)) || !BeginRound(C, Key, Fork)) return false;
	return !P->HasField(TEXT("present")) || Decide(C, Key, Fork, false);
}

/** End every branch that is still open in the same way, at the next moment that counts. */
static void CloseBranches(FContext& C, const FString& Key, const FString& ForkId, const TCHAR* State)
{
	FRow& Row = EditPart(C, Part::Forks, Key, ForkId);
	const int64 Cause = FMath::Max(Int(Row, TEXT("start")), Int(Row, TEXT("last_cause"))) + 1;
	Row.SetNumberField(TEXT("last_cause"), Cause);
	FRow& All = Ensure(Row, TEXT("branches"));
	for (const FString& Name : SortedKeys(All))
	{
		FRow& B = Ensure(All, Name);
		if (Str(B, TEXT("state")) != TEXT("open")) continue;
		B.SetStringField(TEXT("state"), State);
		B.SetNumberField(TEXT("cause"), Cause);
	}
	Bump(C, Key, TEXT("objectives"));
}

bool FailPhases(FContext& C, const FString& Key)
{
	for (const FString& ForkId : PartsOf(*C.Root, Part::Forks, Key))
	{
		const FRun Run = FindRun(*C.Root, Key);
		const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
		const FRow* Phase = F && IsOpen(*F) && !IsCopy(*F) ? PhaseOf(Run, *F) : nullptr;
		if (!Phase || !Arr(*Phase, TEXT("edges")).ContainsByPredicate([](const FValue& Edge) { const FString On = Str(*AsRow(Edge), TEXT("on")); return On == TEXT("failure") || On == TEXT("any"); })) continue;
		CloseBranches(C, Key, ForkId, TEXT("failed"));
		return Decide(C, Key, ForkId, false);
	}
	return false;
}

// --- Evidence and decisions

/** What the evidence says so far. The outcome belongs to the evidence that made it certain, not to the last report. */
struct FOutcome
{
	bool bWon = false, bLost = false, bExpired = false;
	int64 Source = 0;
	bool Known() const { return bWon || bLost || bExpired; }
};

static FOutcome OutcomeOf(const FRow& F, bool bTimeout)
{
	FOutcome Out;
	TArray<int64> Won, Lost;
	int32 Total = 0;
	for (const auto& Pair : Obj(F, TEXT("branches"))->Values)
	{
		const FRow& B = *AsRow(Pair.Value);
		const FString State = Str(B, TEXT("state"));
		if (State == TEXT("success")) Won.Add(Int(B, TEXT("cause")));
		if (State == TEXT("failed")) Lost.Add(Int(B, TEXT("cause")));
		// A member who is gone neither helps nor holds up the others.
		Total += State != TEXT("cancelled");
	}
	Won.Sort();
	Lost.Sort();
	// When the time is over a phase may be content with fewer of its members.
	const int64 Required = bTimeout && F.HasField(TEXT("enough")) ? FMath::Min(Int(F, TEXT("required")), Int(F, TEXT("enough"))) : Int(F, TEXT("required"));
	Out.bWon = Won.Num() >= Required;
	Out.bLost = !Out.bWon && Total > 0 && Total - Lost.Num() < Required;
	Out.bExpired = !Out.bWon && !Out.bLost && bTimeout;
	// With members who left there may be fewer losses than the count needs. Then the last one decided.
	Out.Source = Out.bWon ? Won[int32(Required) - 1] : Out.bLost ? (Lost.Num() ? Lost[FMath::Clamp(Total - int32(Required), 0, Lost.Num() - 1)] : Int(F, TEXT("last_cause"), Int(F, TEXT("start")))) : Int(F, TEXT("through"), LastTick);
	return Out;
}

/** The result of a finished fork. */
static FOutcome ResultOf(const FRow& F)
{
	FOutcome Out;
	const FString State = Str(F, TEXT("state"));
	Out.bWon = State == TEXT("success");
	Out.bExpired = State == TEXT("failed") && Bool(F, TEXT("expired"));
	Out.bLost = State == TEXT("failed") && !Out.bExpired;
	Out.Source = Int(F, TEXT("last_cause"), Int(F, TEXT("start")));
	return Out;
}

/** Give every chance in a condition its result. It belongs to this activation of the phase, so a second look at the same
 * edge and a second try of the plan give the same answer. */
static FValue Drawn(FContext& C, const FString& Stream, const FString& Name, const FValue& V, int32& Count)
{
	if (!V) return V;
	if (V->Type == EJson::Array)
	{
		TArray<FValue> Out;
		for (const FValue& Entry : V->AsArray()) Out.Add(Drawn(C, Stream, Name, Entry, Count));
		return MakeShared<FJsonValueArray>(Out);
	}
	const FRow* Row = AsRow(V);
	if (!Row) return V;
	auto Out = MakeShared<FRow>();
	if (Row->HasTypedField<EJson::Number>(TEXT("chance")) && !Row->HasField(TEXT("ask")))
	{
		// Two edges with the same slot share one draw.
		const FString Slot = Row->HasField(TEXT("slot")) ? TEXT("slot|") + Str(*Row, TEXT("slot")) : FString::Printf(TEXT("%s|%d"), *Name, ++Count);
		Out->SetNumberField(TEXT("chance"), C.RandomOf(Stream + TEXT("|") + Slot) < Row->GetNumberField(TEXT("chance")) ? 1 : 0);
		return MakeShared<FJsonValueObject>(Out);
	}
	for (const auto& Pair : Row->Values) Out->SetField(Pair.Key, Drawn(C, Stream, Name, Pair.Value, Count));
	return MakeShared<FJsonValueObject>(Out);
}

enum class ETruth : uint8 { No, Yes, Unknown };
static ETruth Guard(FContext& C, const FString& Run, const FString& ForkId, const FRow& Edge, const TMap<FString, FValue>& Names)
{
	if (!Edge.HasField(TEXT("when"))) return ETruth::Yes;
	int32 Count = 0;
	FValue When = Drawn(C, StreamOf(FindRun(*C.Root, Run), TEXT("edge|") + ForkId), Str(Edge, TEXT("id")), Edge.TryGetField(TEXT("when")), Count);
	// The question belongs to the definition. A view of its own keeps it from changing anything.
	FContext View;
	View.Root = Share(*C.Root);
	View.Now = C.Now;
	View.Issuer = ActorOf(C, Run);
	View.Scope = C.Scope;
	View.Events = C.Events;
	View.Authority = C.Authority;
	View.SqlAnswers = C.SqlAnswers;
	if (!Bind(View, *C.Root, Run, When, Names)) return ETruth::Unknown;
	FRow Test;
	Test.SetField(TEXT("when"), When);
	const FString Answer = View.Run(TEXT("rule_evaluate"), Test) ? Str(*View.Output, TEXT("answer")) : FString();
	return Answer == TEXT("true") ? ETruth::Yes : Answer == TEXT("false") ? ETruth::No : ETruth::Unknown;
}

/** Every provider that the fork waits for has reported through this sequence. When the time ran out without a
 * sealed sequence, each of them has to have reported up to the deadline. */
static bool Drained(const FRow& Head, const FRow& F, int64 Source)
{
	const bool bTime = Source == LastTick;
	const FRow* Reported = Obj(Head, bTime ? TEXT("reported_at") : TEXT("cursors"));
	for (const auto& Name : Arr(F, TEXT("waits_for"))) if (!Reported || Int(*Reported, Name->AsString(), -1) < (bTime ? Int(F, TEXT("deadline")) : Source)) return false;
	return true;
}

/** The phase has a route of its own for the deadline. Otherwise running out of time is a failure like any other. */
static bool Expires(const FRow& Phase)
{
	return Arr(Phase, TEXT("edges")).ContainsByPredicate([](const FValue& Edge) { return Str(*AsRow(Edge), TEXT("on")) == TEXT("expired"); });
}

struct FWay
{
	int64 Source = 0, Priority = 0;
	FString Id;
	FHeld Edge;
};

/** The edges that the results allow: the earliest result first, then the priority. */
static TArray<FWay> WaysOf(const FRow& F, const FRow& Phase, const FOutcome& Result)
{
	TArray<FWay> Ways;
	const FRow& Branches = *Obj(F, TEXT("branches"));
	const bool bAlone = !Expires(Phase);
	for (const auto& Entry : Arr(Phase, TEXT("edges")))
	{
		const FRow& Edge = *AsRow(Entry);
		const FString On = Str(Edge, TEXT("on"), TEXT("success"));
		FWay Way;
		Way.Edge = FHeld(Entry->AsObject());
		Way.Id = Str(Edge, TEXT("id"));
		Way.Priority = Int(Edge, TEXT("priority"));
		if (Edge.HasField(TEXT("branch")))
		{
			const FRow* B = Obj(Branches, Str(Edge, TEXT("branch")));
			if (!B || Str(*B, TEXT("state")) != (On == TEXT("failure") ? TEXT("failed") : TEXT("success"))) continue;
			Way.Source = Int(*B, TEXT("cause"));
		}
		else if (Result.Known() && (On == TEXT("any") || (Result.bWon && On == TEXT("success")) || ((Result.bLost || (Result.bExpired && bAlone)) && On == TEXT("failure")) || (Result.bExpired && On == TEXT("expired")))) Way.Source = Result.Source;
		else continue;
		Ways.Add(MoveTemp(Way));
	}
	Ways.Sort([](const FWay& L, const FWay& R)
	{
		if (L.Source != R.Source) return L.Source < R.Source;
		return L.Priority != R.Priority ? L.Priority < R.Priority : L.Id.Compare(R.Id, ESearchCase::CaseSensitive) < 0;
	});
	return Ways;
}

static int64 SequenceOf(const FRow& F, int64 Source) { return Source == LastTick ? Int(F, TEXT("last_cause"), Int(F, TEXT("start"))) : Source; }

static TMap<FString, FValue> NamesFor(const FString& ForkId, const FRow& F, int64 Sequence)
{
	return {{TEXT("fork"), Text(ForkId)}, {TEXT("phase"), F.TryGetField(TEXT("phase"))}, {TEXT("visit"), F.TryGetField(TEXT("visit"))}, {TEXT("sequence"), Number(Sequence)}};
}

/** Take the first edge whose guard lets the run pass. Returns why the choice has to wait, or nothing. */
static const TCHAR* Choose(FContext& C, const FRun& Run, const FString& ForkId, const FRow& F, const TArray<FWay>& Ways, FWay& Taken)
{
	const FRow* Phases = Obj(*Run.Plan, TEXT("phases"));
	for (const FWay& Way : Ways)
	{
		// An earlier result may still be on its way. Nothing after it can be decided yet.
		if (!Drained(*Run, F, Way.Source)) return TEXT("not_drained");
		if (const FString To = Str(*Way.Edge, TEXT("to")); !To.IsEmpty() && VisitsOf(*C.Root, Run.Key, To) >= Int(*Obj(*Phases, To), TEXT("visits"), 1)) continue;
		const ETruth Truth = Guard(C, Run.Key, ForkId, *Way.Edge, NamesFor(ForkId, F, SequenceOf(F, Way.Source)));
		if (Truth == ETruth::Unknown) return TEXT("open_answer");
		if (Truth == ETruth::No) continue;
		Taken = Way;
		break;
	}
	return nullptr;
}

/** Note once for the host why a phase does not go on. */
static bool Wait(FContext& C, const FString& Key, const FString& ForkId, const FString& Why, bool bTimeout = false)
{
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const bool bNews = Str(*F, TEXT("waits")) != Why;
	if (!bNews && (!bTimeout || Bool(*F, TEXT("timed_out")))) return true;
	FRow& Row = EditPart(C, Part::Forks, Key, ForkId);
	if (bTimeout) Row.SetBoolField(TEXT("timed_out"), true);
	Row.SetStringField(TEXT("waits"), Why);
	if (!bNews) return true;
	auto Event = Notice(Key, ForkId, Row);
	Event->SetStringField(TEXT("reason"), Why);
	C.EmitOwned(TEXT("phase_waiting"), Event);
	return C.Error.IsEmpty();
}

/** A list of steps runs once for a phase, also when a checkpoint gives the phase another try. False when it ran before. */
static bool FirstTime(FContext& C, const FString& Key, const FString& ForkId, const FString& List)
{
	const TArray<FValue> Paid = Arr(*PartOf(*C.Root, Part::Forks, Key, ForkId), TEXT("paid"));
	if (Paid.ContainsByPredicate([&List](const FValue& V) { return V->AsString() == List; })) return false;
	TArray<FValue> Next = Paid;
	Next.Add(Text(List));
	EditPart(C, Part::Forks, Key, ForkId).SetArrayField(TEXT("paid"), Next);
	return true;
}

/** The steps of one member or team that is done with its copy. */
static bool PaySubject(FContext& C, const FString& Key, const FString& ForkId, const FString& Who, bool bWon, int64 Sequence)
{
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const TCHAR* List = bWon ? TEXT("on_success") : TEXT("on_failure");
	const TArray<FValue> Work = Arr(*F, List);
	if (Work.IsEmpty() || !FirstTime(C, Key, ForkId, FString(List) + TEXT("/") + Who)) return true;
	auto Names = NamesFor(ForkId, *F, Sequence);
	const bool bTeam = Str(*F, TEXT("scope")) == TEXT("team");
	const FHeld P = bTeam ? FHeld() : PartOf(*C.Root, Part::Members, Key, Who);
	const FString Player = P ? Str(*P, TEXT("player")) : FString();
	Names.Add(bTeam ? TEXT("team") : TEXT("participant"), Text(Who));
	if (P) Names.Add(TEXT("player"), Text(Player));
	return Perform(C, Key, Work, Names, P ? Player : ActorOf(C, Key));
}

/** What follows from a finished phase, as a whole: the steps of its result, those of the edge and the next phase. The
 * steps may end the run or take it back to its checkpoint. Then somebody else has gone on from here. */
static bool GoOn(FContext& C, const FString& Key, const FString& ForkId)
{
	const int64 Epoch = Int(*FindRun(*C.Root, Key), TEXT("epoch"));
	const auto Here = [&]
	{
		const FRun R = FindRun(*C.Root, Key);
		return C.Error.IsEmpty() && R && (R.Is(TEXT("active")) || R.Is(TEXT("resolving"))) && Int(*R, TEXT("epoch")) == Epoch;
	};
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const FString State = Str(*F, TEXT("state")), EdgeId = Str(*F, TEXT("edge")), PhaseName = Str(*F, TEXT("phase"));
	const int64 Sequence = Int(*F, TEXT("sequence"), Int(*F, TEXT("last_cause"), Int(*F, TEXT("start"))));
	const auto Names = NamesFor(ForkId, *F, Sequence);
	const bool bEach = IsJoin(*F), bWon = State == TEXT("success"), bKnown = State != TEXT("left");
	if (bEach)
	{
		TArray<TPair<FString, bool>> Done;
		for (const auto& Pair : Obj(*F, TEXT("branches"))->Values)
			if (const FString Result = Str(*AsRow(Pair.Value), TEXT("state")); Result == TEXT("success") || Result == TEXT("failed")) Done.Emplace(Pair.Key, Result == TEXT("success"));
		Done.Sort([](const TPair<FString, bool>& L, const TPair<FString, bool>& R) { return L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0; });
		for (const auto& Entry : Done)
		{
			if (!PaySubject(C, Key, ForkId, Entry.Key, Entry.Value, Sequence)) return false;
			if (!Here()) return C.Error.IsEmpty();
		}
	}
	else if (bKnown)
	{
		const TCHAR* List = bWon ? TEXT("on_success") : TEXT("on_failure");
		const TArray<FValue> Work = Arr(*F, List);
		if (Work.Num() && FirstTime(C, Key, ForkId, List) && !Perform(C, Key, Work, Names, ActorOf(C, Key))) return false;
		if (!Here()) return C.Error.IsEmpty();
	}
	const FRun Run = FindRun(*C.Root, Key);
	const FRow* Phases = Obj(*Run.Plan, TEXT("phases"));
	const FHeld Phase = Hold(Phases, PhaseName);
	const bool bHome = bWon && Phase && Bool(*Phase, TEXT("goes_home"));
	if (bHome)
	{
		// The way out. Whoever has made it here is safe, with everything that they carry.
		for (const FString& Who : PartsOf(*C.Root, Part::Members, Key))
			if (const FHeld P = PartOf(*C.Root, Part::Members, Key, Who); Standing(*P) && !Spectates(*P)) Resolve(C, Key, Who, TEXT("extracted"));
		HandOver(C, Key);
		if (!Here()) return C.Error.IsEmpty();
	}
	FHeld Edge;
	if (Phase && !EdgeId.IsEmpty()) for (const auto& Entry : Arr(*Phase, TEXT("edges"))) if (Str(*AsRow(Entry), TEXT("id")) == EdgeId) Edge = FHeld(Entry->AsObject());
	if (Edge)
	{
		const TArray<FValue> Work = Arr(*Edge, TEXT("actions"));
		if (Work.Num() && FirstTime(C, Key, ForkId, TEXT("edge/") + EdgeId) && !Perform(C, Key, Work, Names, ActorOf(C, Key))) return false;
		if (!Here()) return C.Error.IsEmpty();
	}
	{
		FRow& Row = EditPart(C, Part::Forks, Key, ForkId);
		for (const TCHAR* Field : {TEXT("leaving"), TEXT("waits"), TEXT("retry"), TEXT("sequence")}) Row.RemoveField(Field);
	}
	// A run that is being closed takes the results that are left. It enters nothing new.
	if (!Phase || !FindRun(*C.Root, Key).Is(TEXT("active"))) return C.Error.IsEmpty();
	const auto End = [&](bool bSuccess, const FString& Reason)
	{
		if (FindRun(*C.Root, Key)->HasField(TEXT("ending"))) return;
		Conclude(C, Key, bSuccess, Reason);
		Ensure(Edit(C, Key), TEXT("ending")).SetStringField(TEXT("fork"), ForkId);
	};
	const FString Otherwise = Str(*Phase, TEXT("otherwise"), TEXT("fail"));
	const FString To = Edge ? Str(*Edge, TEXT("to")) : Otherwise == TEXT("fail") || Otherwise == TEXT("wait") ? FString() : Otherwise;
	if (Edge && Edge->HasField(TEXT("end"))) End(Str(*Edge, TEXT("end")) == TEXT("success"), EdgeId);
	else if (!To.IsEmpty())
	{
		// From now on the run is past this phase. A checkpoint does not open it again.
		EditPart(C, Part::Forks, Key, ForkId).SetBoolField(TEXT("passed"), true);
		if (!EnterPhase(C, Key, To, Sequence, ForkId) && C.Error.IsEmpty())
		{
			EditPart(C, Part::Forks, Key, ForkId).RemoveField(TEXT("passed"));
			End(false, TEXT("no_visits_left"));
		}
	}
	else if (Otherwise == TEXT("wait"))
	{
		Edit(C, Key).SetStringField(TEXT("waiting"), ForkId);
		auto Event = Notice(Key, ForkId, *PartOf(*C.Root, Part::Forks, Key, ForkId));
		Event->SetStringField(TEXT("reason"), TEXT("no_way"));
		C.EmitOwned(TEXT("phase_waiting"), Event);
	}
	else End(false, TEXT("no_way"));
	// Perhaps nobody is out there any more.
	if (bHome) CheckCrew(C, Key);
	return C.Error.IsEmpty();
}

/** Do what follows now, or leave it to the alarm. The result itself stands in any case: a full bag or an empty purse
 * must not make evidence disappear. */
static bool Proceed(FContext& C, const FString& Key, const FString& ForkId)
{
	FString Refusal;
	if (C.Attempt([&] { return GoOn(C, Key, ForkId); }, Refusal)) return true;
	if (!C.Error.IsEmpty()) return false;
	// A full page, or effects that have to be settled first, say nothing about these steps. The next wake does them.
	if (IsNotNow(Refusal, false)) return true;
	SetAside(C, TEXT("leave"), Key, ForkId, Refusal);
	return Wait(C, Key, ForkId, Refusal);
}

bool GoOnNow(FContext& C, const FString& Run, const FString& Fork)
{
	const FHeld F = PartOf(*C.Root, Part::Forks, Run, Fork);
	return !F || !Bool(*F, TEXT("leaving")) || GoOn(C, Run, Fork);
}

/** A member or a team is done with its copy. The phase counts that as one of its branches. */
static bool DecideCopy(FContext& C, const FString& Key, const FString& CopyId)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, CopyId);
	const FString ForkId = Str(*F, TEXT("of")), Who = Str(*F, TEXT("subject"));
	const FHeld Whole = PartOf(*C.Root, Part::Forks, Key, ForkId);
	const FOutcome Result = OutcomeOf(*F, false);
	if (!Whole || !IsOpen(*Whole) || !Result.Known() || !Drained(*Run, *Whole, Result.Source)) return true;
	{
		FRow& Row = EditPart(C, Part::Forks, Key, CopyId);
		Row.SetStringField(TEXT("state"), Result.bWon ? TEXT("success") : TEXT("failed"));
		FRow& All = Ensure(Row, TEXT("branches"));
		for (const FString& Name : SortedKeys(All)) if (FRow& B = Ensure(All, Name); Str(B, TEXT("state")) == TEXT("open")) B.SetStringField(TEXT("state"), TEXT("cancelled"));
		FRow& Join = EditPart(C, Part::Forks, Key, ForkId);
		FRow& Branch = Ensure(Ensure(Join, TEXT("branches")), Who);
		Branch.SetStringField(TEXT("state"), Result.bWon ? TEXT("success") : TEXT("failed"));
		Branch.SetNumberField(TEXT("cause"), Result.Source);
		Join.SetNumberField(TEXT("last_cause"), FMath::Max(Int(Join, TEXT("last_cause")), Result.Source));
		Join.SetNumberField(TEXT("revision"), Int(Join, TEXT("revision"), 1) + 1);
		auto Event = Notice(Key, ForkId, Row);
		Event->SetNumberField(TEXT("cause"), Result.Source);
		C.EmitOwned(TEXT("phase_subject_resolved"), Event);
	}
	const int64 Epoch = Int(*FindRun(*C.Root, Key), TEXT("epoch"));
	// What this one cannot take now is tried again together with the way on.
	FString Refusal;
	C.Attempt([&] { return PaySubject(C, Key, ForkId, Who, Result.bWon, Result.Source); }, Refusal);
	if (!C.Error.IsEmpty() || Int(*FindRun(*C.Root, Key), TEXT("epoch")) != Epoch) return C.Error.IsEmpty();
	return Decide(C, Key, ForkId, false);
}

bool Decide(FContext& C, const FString& Key, const FString& ForkId, bool bTimeout)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FHeld F = PartOf(*C.Root, Part::Forks, Key, ForkId);
	if (!Run || !F || !IsOpen(*F)) return C.Error.IsEmpty();
	if (IsCopy(*F)) return DecideCopy(C, Key, ForkId);
	bTimeout |= Bool(*F, TEXT("timed_out"));
	const FRow* Phases = Bool(*F, TEXT("authored")) ? Obj(*Run.Plan, TEXT("phases")) : nullptr;
	const FHeld Phase = Hold(Phases, Str(*F, TEXT("phase")));
	if (Phase && Phase->HasField(TEXT("present")))
	{
		// Nobody has to report a meeting. It is over as soon as enough of them stand here.
		int64 Here = 0;
		for (const FString& Who : PartsOf(*C.Root, Part::Members, Key)) if (const FHeld P = PartOf(*C.Root, Part::Members, Key, Who); Standing(*P) && !Spectates(*P)) ++Here;
		if (Here >= Int(*Phase, TEXT("present")) && !OutcomeOf(*F, false).Known())
		{
			CloseBranches(C, Key, ForkId, TEXT("success"));
			return Decide(C, Key, ForkId, false);
		}
	}
	const FOutcome Result = OutcomeOf(*F, bTimeout);
	// Only the last round is the result of the phase.
	if (Phase && Result.bWon && Int(*F, TEXT("round"), 1) < Int(*Phase, TEXT("rounds"), 1) && !Run->HasField(TEXT("suspended")) && Drained(*Run, *F, Result.Source)) return NextRound(C, Key, ForkId, SequenceOf(*F, Result.Source));
	const TArray<FWay> Ways = Phase ? WaysOf(*F, *Phase, Result) : TArray<FWay>();
	if (!Result.Known() && Ways.IsEmpty()) return true;
	if (Run->HasField(TEXT("suspended"))) return Wait(C, Key, ForkId, TEXT("missing_provider"), bTimeout);
	FWay Taken;
	if (const TCHAR* Why = Choose(C, Run, ForkId, *F, Ways, Taken)) return Wait(C, Key, ForkId, Why, bTimeout);
	if (!C.Error.IsEmpty()) return false;
	if (!Taken.Edge && !Result.Known()) return true;
	if (!Taken.Edge && !Drained(*Run, *F, Result.Source)) return Wait(C, Key, ForkId, TEXT("not_drained"), bTimeout);
	const int64 At = Taken.Edge ? Taken.Source : Result.Source;
	{
		FRow& Row = EditPart(C, Part::Forks, Key, ForkId);
		Row.SetNumberField(TEXT("sequence"), SequenceOf(Row, At));
		Row.SetStringField(TEXT("state"), Result.bWon ? TEXT("success") : Result.Known() ? TEXT("failed") : TEXT("left"));
		if (Result.bExpired) Row.SetBoolField(TEXT("expired"), true);
		if (Taken.Edge) Row.SetStringField(TEXT("edge"), Taken.Id);
		Row.SetBoolField(TEXT("leaving"), true);
		for (const TCHAR* Field : {TEXT("timed_out"), TEXT("waits"), TEXT("retry")}) Row.RemoveField(Field);
		// Unused siblings end here. Their sites are free with the fork. A member who did not make it in time has lost.
		const TCHAR* Rest = Result.bExpired && IsJoin(Row) ? TEXT("failed") : TEXT("cancelled");
		FRow& All = Ensure(Row, TEXT("branches"));
		for (const FString& Name : SortedKeys(All)) if (FRow& B = Ensure(All, Name); Str(B, TEXT("state")) == TEXT("open")) B.SetStringField(TEXT("state"), Rest);
		auto Event = Notice(Key, ForkId, Row);
		if (At != LastTick) Event->SetNumberField(TEXT("cause"), At);
		if (Taken.Edge) Event->SetStringField(TEXT("edge"), Taken.Id);
		if (Result.Known()) C.EmitOwned(TEXT("phase_resolved"), Event);
		else C.EmitOwned(TEXT("phase_left"), Event);
	}
	DropCopies(C, Key, ForkId);
	return C.Error.IsEmpty() && Proceed(C, Key, ForkId);
}

bool DecideAll(FContext& C, const FString& Run)
{
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run))
		if (const FHeld F = PartOf(*C.Root, Part::Forks, Run, Key); F && IsOpen(*F) && !Decide(C, Run, Key, false)) return false;
	return C.Error.IsEmpty();
}

static bool Evidence(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString ForkId = Str(A, TEXT("fork")), Name = Str(A, TEXT("branch"));
	const FHeld Whole = Run ? PartOf(*C.Root, Part::Forks, Run.Key, ForkId) : FHeld();
	if (!Run || (!Run.Is(TEXT("active")) && !Run.Is(TEXT("resolving"))) || !Whole || C.bResolvedIntent || !IsOpen(*Whole)) return C.Fail(TEXT("stale_phase"));
	const bool bSeal = Bool(A, TEXT("seal")), bTimeout = Bool(A, TEXT("timeout"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("seal"), TEXT("timeout"), TEXT("success")}) || (bSeal && bTimeout) || !OptionalIntegers(A, {TEXT("at")}, 0, C.Now) ||
		(!bSeal && !bTimeout && !A.HasTypedField<EJson::Boolean>(TEXT("success")))) return C.Fail(TEXT("invalid_evidence"));
	const FString Scope = Str(*Whole, TEXT("scope")), Who = Str(A, Scope == TEXT("team") ? TEXT("team") : TEXT("participant"));
	// What a member or a team did counts for its own copy.
	const bool bCopy = IsJoin(*Whole) && !bSeal && !bTimeout;
	const FString RowId = bCopy ? CopyOf(ForkId, Who) : ForkId;
	const FHeld F = bCopy ? PartOf(*C.Root, Part::Forks, Run.Key, RowId) : Whole;
	if (!F) return C.Fail(TEXT("wrong_scope"));
	if (!IsOpen(*F) || (A.HasField(TEXT("revision")) && Int(A, TEXT("revision")) != Int(*F, TEXT("revision"), 1))) return C.Fail(TEXT("stale_phase"));
	if (Run->HasField(TEXT("paused_at"))) return C.Fail(TEXT("run_paused"));
	const int64 Cause = Int(A, TEXT("cause")), Observed = Int(A, TEXT("at"), C.Now);
	const int64 Through = FMath::Min(Int(*Whole, TEXT("through"), LastTick), Run.Is(TEXT("resolving")) ? Int(*Run, TEXT("through")) : LastTick);
	auto Next = Clone(*F);
	Next->SetNumberField(TEXT("revision"), Int(*F, TEXT("revision"), 1) + 1);
	if (bSeal)
	{
		if (F->HasField(TEXT("through")) || !A.HasField(TEXT("cause")) || Cause < Int(*F, TEXT("last_cause"), Int(*F, TEXT("start"))) || C.Now < Int(*F, TEXT("deadline"))) return C.Fail(TEXT("stale_boundary"));
		Next->SetNumberField(TEXT("through"), Cause);
	}
	else if (bTimeout)
	{
		if (!F->HasField(TEXT("through")) || Int(A, TEXT("drained"), -1) < Int(*F, TEXT("through"))) return C.Fail(TEXT("not_drained"));
	}
	else
	{
		const FRow* Old = Obj(*Obj(*F, TEXT("branches")), Name);
		// A report may come late. What counts is when its cause happened.
		if (Cause <= Int(*F, TEXT("start")) || Cause > Through || !Old || (!Whole->HasField(TEXT("through")) && Observed > Int(*Whole, TEXT("deadline"), LastTick))) return C.Fail(TEXT("ineligible_evidence"));
		if (const FString Subject = Str(*F, TEXT("subject")); !Subject.IsEmpty() && Subject != Who) return C.Fail(TEXT("wrong_scope"));
		if (Str(*Old, TEXT("state")) != TEXT("open") || Int(A, TEXT("attempt")) != Int(*Old, TEXT("attempt")) || Cause <= Int(*Old, TEXT("cause"))) return C.Fail(TEXT("stale_attempt"));
		Next->SetNumberField(TEXT("last_cause"), FMath::Max(Int(*F, TEXT("last_cause")), Cause));
		FRow& B = Ensure(Ensure(*Next, TEXT("branches")), Name);
		B.SetNumberField(TEXT("cause"), Cause);
		for (const TCHAR* Field : {TEXT("seen"), TEXT("parts")}) B.RemoveField(Field);
		if (Bool(A, TEXT("success"))) B.SetStringField(TEXT("state"), TEXT("success"));
		else if (Int(B, TEXT("attempt")) < Int(B, TEXT("limit"))) B.SetNumberField(TEXT("attempt"), Int(B, TEXT("attempt")) + 1);
		else B.SetStringField(TEXT("state"), TEXT("failed"));
	}
	PutPart(C, Part::Forks, Run.Key, RowId, Next);
	Bump(C, Run.Key, TEXT("objectives"));
	if (!bSeal && !bTimeout && !bCopy && Bool(A, TEXT("success")) && !FindGoods(C, Run.Key, ForkId, Name, Str(A, TEXT("participant")))) return false;
	if (!bSeal && !Decide(C, Run.Key, RowId, bTimeout)) return false;
	// The phase may be over, or a route has taken the run back to its checkpoint, where this fork is another one or none.
	const FHeld Last = PartOf(*C.Root, Part::Forks, Run.Key, RowId);
	C.Output = ForkView(Run.Key, ForkId, Last ? *Last : *Next);
	if (!Last && bCopy) C.Output->SetStringField(TEXT("state"), OutcomeOf(*Next, false).bWon ? TEXT("success") : TEXT("failed"));
	return C.Error.IsEmpty();
}

/** A provider has reported everything up to a sequence. Decisions that waited for it are made now. */
static bool Cursor(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Name = Str(A, TEXT("provider"));
	const int64 Through = Int(A, TEXT("through"), -1);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || (!Run.Is(TEXT("active")) && !Run.Is(TEXT("resolving")))) return C.Fail(TEXT("inactive_run"));
	if (!Id(Name) || Through < 0 || !OptionalIntegers(A, {TEXT("at")}, 0, C.Now)) return C.Fail(TEXT("invalid_cursor"));
	const FRow* Known = Obj(*Run, TEXT("cursors"));
	if (Known && Through < Int(*Known, Name, -1)) return C.Fail(TEXT("stale_cursor"));
	{
		FRow& Head = Edit(C, Run.Key);
		FRow& Cursors = Ensure(Head, TEXT("cursors"));
		FRow& Times = Ensure(Head, TEXT("reported_at"));
		for (const FString& Alias : NamesOf(*C.Root, *Run.Plan, Name))
		{
			Cursors.SetNumberField(Alias, FMath::Max(Int(Cursors, Alias, -1), Through));
			Times.SetNumberField(Alias, FMath::Max(Int(Times, Alias), Int(A, TEXT("at"), C.Now)));
		}
	}
	if (!DecideAll(C, Run.Key)) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("through"), Through);
	return C.Error.IsEmpty();
}

/** Look again at a run whose guards let nobody pass, that waits for an open answer or whose next steps were refused. */
static bool Advance(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || !Run.Is(TEXT("active"))) return C.Fail(TEXT("inactive_run"));
	if (Run->HasField(TEXT("paused_at"))) return C.Fail(TEXT("run_paused"));
	const FString Stuck = Str(*Run, TEXT("waiting"));
	const int64 Epoch = Int(*Run, TEXT("epoch"));
	if (!DecideAll(C, Run.Key)) return false;
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
		if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key); F && Bool(*F, TEXT("leaving")) && !Run->HasField(TEXT("suspended")) && !Proceed(C, Run.Key, Key)) return false;
	const FRun Now = FindRun(*C.Root, Run.Key);
	if (const FHeld F = Stuck.IsEmpty() || Int(*Now, TEXT("epoch")) != Epoch || Str(*Now, TEXT("waiting")) != Stuck ? FHeld() : PartOf(*C.Root, Part::Forks, Run.Key, Stuck))
	{
		// Its result stands. Only the way on from it is still open.
		const FRow* Phases = Obj(*Now.Plan, TEXT("phases"));
		const FHeld Phase = Hold(Phases, Str(*F, TEXT("phase")));
		FWay Taken;
		if (Phase && !Choose(C, Now, Stuck, *F, WaysOf(*F, *Phase, ResultOf(*F)), Taken) && Taken.Edge)
		{
			Edit(C, Run.Key).RemoveField(TEXT("waiting"));
			FRow& Row = EditPart(C, Part::Forks, Run.Key, Stuck);
			Row.SetStringField(TEXT("edge"), Taken.Id);
			Row.SetNumberField(TEXT("sequence"), Taken.Source);
			Row.SetBoolField(TEXT("leaving"), true);
			if (!Proceed(C, Run.Key, Stuck)) return false;
		}
	}
	const FRun After = FindRun(*C.Root, Run.Key);
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("phase"), Str(*After, TEXT("phase")));
	bool bWaits = After->HasField(TEXT("waiting"));
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
		if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key); F->HasField(TEXT("waits"))) { bWaits = true; C.Output->SetStringField(TEXT("reason"), Str(*F, TEXT("waits"))); }
	C.Output->SetBoolField(TEXT("waiting"), bWaits);
	return C.Error.IsEmpty();
}

void ShiftClock(FContext& C, const FString& Run, int64 By)
{
	if (By <= 0) return;
	const auto Move = [&](const TCHAR* Kind, const TCHAR* Field, TFunctionRef<bool(const FRow&)> Runs)
	{
		for (const FString& Key : PartsOf(*C.Root, Kind, Run))
			if (const FHeld Row = PartOf(*C.Root, Kind, Run, Key); Row->HasField(Field) && Runs(*Row))
				EditPart(C, Kind, Run, Key).SetNumberField(Field, FMath::Min(LastTick - MAX_int32, Int(*Row, Field) + By));
	};
	Move(Part::Forks, TEXT("deadline"), [](const FRow& F) { return IsOpen(F); });
	Move(Part::Rounds, TEXT("cutoff"), [](const FRow& R) { return Str(R, TEXT("state")) == TEXT("open"); });
	Move(Part::Members, TEXT("until"), [](const FRow& P) { return !Bool(P, TEXT("final")); });
	Move(Part::Awards, TEXT("until"), [](const FRow& W) { return Str(W, TEXT("state")) == TEXT("due"); });
	// The time that a trial or a result counts is the time that the run was going.
	FRow& Head = Edit(C, Run);
	for (const TCHAR* Field : {TEXT("start"), TEXT("empty_at")}) if (Head.HasField(Field)) Head.SetNumberField(Field, Int(Head, Field) + By);
}

// --- Checkpoints

using FForks = TSortedMap<FString, TSharedRef<FRow>>;

// An upgrade may rename branch labels only. The fork ID still owns the
// irreversible resolution and its reward key. Never merge two decisions.
static bool RenameBranches(FForks& Forks, const FRow& Names, bool bAll)
{
	for (const auto& Pair : Names.Values)
	{
		const FRow* Map = AsRow(Pair.Value);
		TSharedRef<FRow>* F = Forks.Find(FString(*Pair.Key));
		if (!Map || Map->Values.IsEmpty()) return false;
		// The checkpoint does not hold phases that were already finished.
		if (!F) { if (bAll) return false; continue; }
		TArray<TSharedRef<FRow>> All;
		if (!IsJoin(**F)) All.Add(*F);
		// Members and teams have the branches, each in a copy.
		else for (auto& Other : Forks) if (Str(*Other.Value, TEXT("of")) == FString(*Pair.Key)) All.Add(Other.Value);
		for (const TSharedRef<FRow>& Row : All)
		{
			FRow& Branches = Ensure(*Row, TEXT("branches"));
			for (const FString& From : SortedKeys(*Map))
			{
				const FString To = Str(*Map, From);
				if (!Id(To) || !Obj(Branches, From) || Branches.HasField(To) || Map->HasField(To)) return false;
				Branches.SetObjectField(To, Clone(*Obj(Branches, From)));
				Branches.RemoveField(From);
			}
		}
	}
	return true;
}

static FForks Read(const FRow& Root, const TCHAR* Kind, const FString& Run)
{
	FForks Out;
	for (const FString& Key : PartsOf(Root, Kind, Run)) Out.Add(Key, Clone(*PartOf(Root, Kind, Run, Key)));
	return Out;
}
static void Write(FContext& C, const TCHAR* Kind, const FString& Run, const FForks& Forks)
{
	for (const FString& Key : PartsOf(*C.Root, Kind, Run)) if (!Forks.Contains(Key)) DropPart(C, Kind, Run, Key);
	for (const auto& Pair : Forks) PutPart(C, Kind, Run, Pair.Key, Clone(*Pair.Value));
}

/** A phase that the run entered after the checkpoint begins again with all of its time. bLost opens the failed branches
 * as well. What was won stays won. */
static void BeginAgain(const FContext& C, const FRun& Run, FRow& F, bool bLost)
{
	for (const TCHAR* Field : {TEXT("through"), TEXT("timed_out"), TEXT("waits"), TEXT("retry"), TEXT("expired"), TEXT("edge"), TEXT("leaving"), TEXT("sequence"), TEXT("last_cause")}) F.RemoveField(Field);
	F.SetStringField(TEXT("state"), TEXT("open"));
	int64 Last = 0;
	FRow& All = Ensure(F, TEXT("branches"));
	for (const FString& Name : SortedKeys(All))
	{
		FRow& B = Ensure(All, Name);
		const FString State = Str(B, TEXT("state"));
		if (State != TEXT("open") && (State == TEXT("success") || !bLost)) { Last = FMath::Max(Last, Int(B, TEXT("cause"))); continue; }
		B.SetStringField(TEXT("state"), TEXT("open"));
		B.SetNumberField(TEXT("attempt"), 1);
		B.RemoveField(TEXT("cause"));
	}
	if (Last) F.SetNumberField(TEXT("last_cause"), Last);
	const FRow* Phases = Obj(*Run.Plan, TEXT("phases"));
	const FRow* Phase = Phases ? Obj(*Phases, Str(F, TEXT("phase"))) : nullptr;
	if (Phase && Phase->HasField(TEXT("duration"))) F.SetNumberField(TEXT("deadline"), ClockOf(C, *Run) + Int(*Phase, TEXT("duration")));
}

/** The steps of a lost phase have taken the run back while it was on its way to another phase. It goes on there. */
static bool LeadsOn(const FRun& Run, const FRow& F)
{
	const FRow* Phases = Obj(*Run.Plan, TEXT("phases"));
	const FRow* Phase = Phases && Bool(F, TEXT("leaving")) ? Obj(*Phases, Str(F, TEXT("phase"))) : nullptr;
	if (!Phase) return false;
	const FString Edge = Str(F, TEXT("edge")), Otherwise = Str(*Phase, TEXT("otherwise"), TEXT("fail"));
	if (Edge.IsEmpty()) return Otherwise != TEXT("fail") && Otherwise != TEXT("wait");
	for (const auto& Entry : Arr(*Phase, TEXT("edges"))) if (Str(*AsRow(Entry), TEXT("id")) == Edge) return AsRow(Entry)->HasField(TEXT("to"));
	return false;
}

/** The saved forks with every decision that was made since. A decision may have paid something. Only a phase that was
 * lost since the checkpoint, and that the run has not gone on from, opens again. Again names it. */
static bool Restore(FContext& C, const FRun& Run, FForks& Out, TArray<FString>& Again)
{
	const FForks Live = Read(*C.Root, Part::Forks, Run.Key);
	for (const auto& Pair : Live)
	{
		const FRow& State = *Pair.Value;
		const TSharedRef<FRow>* Then = Out.Find(Pair.Key);
		if (!IsOpen(State))
		{
			const bool bBefore = Then && !IsOpen(**Then);
			if (bBefore || Str(State, TEXT("state")) != TEXT("failed") || !Bool(State, TEXT("authored")) || Bool(State, TEXT("passed")) || LeadsOn(Run, State))
			{
				auto Kept = Clone(State);
				Kept->RemoveField(TEXT("retry"));
				Out.Add(Pair.Key, Kept);
				continue;
			}
			auto Row = Clone(Then ? **Then : State);
			if (!Then) BeginAgain(C, Run, *Row, true);
			else for (const auto& Branch : Obj(State, TEXT("branches"))->Values)
				if (Str(*AsRow(Branch.Value), TEXT("state")) == TEXT("success"))
				{
					Ensure(*Row, TEXT("branches")).SetObjectField(Branch.Key, Clone(*AsRow(Branch.Value)));
					Row->SetNumberField(TEXT("last_cause"), FMath::Max(Int(*Row, TEXT("last_cause"), Int(*Row, TEXT("start"))), Int(*AsRow(Branch.Value), TEXT("cause"))));
				}
			if (State.HasField(TEXT("paid"))) Row->SetField(TEXT("paid"), State.TryGetField(TEXT("paid")));
			Row->SetNumberField(TEXT("revision"), Int(State, TEXT("revision"), 1) + 1);
			Out.Add(Pair.Key, Row);
			Again.Add(Pair.Key);
			continue;
		}
		const FRow* Branches = Obj(State, TEXT("branches"));
		if (!Branches) return C.Fail(TEXT("invalid_checkpoint"));
		// A phase that the run entered by an edge stays entered.
		if ((Bool(State, TEXT("authored")) || IsCopy(State)) && !Then)
		{
			auto Row = Clone(State);
			BeginAgain(C, Run, *Row, false);
			Out.Add(Pair.Key, Row);
		}
		// What a member was paid for the own part stays paid.
		if (TSharedRef<FRow>* Saved = Out.Find(Pair.Key); Saved && State.HasField(TEXT("paid"))) (*Saved)->SetField(TEXT("paid"), State.TryGetField(TEXT("paid")));
		for (const auto& Branch : Branches->Values)
		{
			const FRow& Decision = *AsRow(Branch.Value);
			if (Str(Decision, TEXT("state")) == TEXT("open")) continue;
			TSharedRef<FRow>* Saved = Out.Find(Pair.Key);
			if (!Saved) { Out.Add(Pair.Key, Pair.Value); break; }
			Ensure(**Saved, TEXT("branches")).SetObjectField(Branch.Key, Clone(Decision));
			// A retained outcome cannot lie beyond the next input seal. Keep
			// its cause even when a later, unfinished attempt is rewound.
			(*Saved)->SetNumberField(TEXT("last_cause"), FMath::Max(Int(**Saved, TEXT("last_cause"), Int(**Saved, TEXT("start"))), Int(Decision, TEXT("cause"))));
		}
	}
	// A copy belongs to an open branch of its phase, or it shows what its member has already done there. A finished phase
	// that has left the records since only counts as a visit.
	TArray<FString> Lost;
	for (const auto& Pair : Out)
	{
		if (!IsOpen(*Pair.Value) && !IsCopy(*Pair.Value) && !Live.Contains(Pair.Key)) Lost.Add(Pair.Key);
		if (!IsCopy(*Pair.Value)) continue;
		const TSharedRef<FRow>* Whole = Out.Find(Str(*Pair.Value, TEXT("of")));
		const FRow* Branch = Whole && IsOpen(**Whole) ? Obj(*Obj(**Whole, TEXT("branches")), Str(*Pair.Value, TEXT("subject"))) : nullptr;
		if (!Branch || (IsOpen(*Pair.Value) && Str(*Branch, TEXT("state")) != TEXT("open"))) Lost.Add(Pair.Key);
	}
	for (const FString& Key : Lost) Out.Remove(Key);
	return true;
}

/** Take a run to another version of its definition: names of branches and phases, providers and more time. */
static bool Migrate(FContext& C, const FRun& Run, const FRow& A, FForks& Restored, FForks& Saved, TSharedRef<FRow>& Plan)
{
	const int64 Version = Positive(A, TEXT("to_version"));
	const FRow* Branches = Obj(A, TEXT("rename"));
	const FRow* Phases = Obj(A, TEXT("phases"));
	const auto Refuse = [&C] { return C.Fail(TEXT("invalid_migration")); };
	if (Version <= Int(*Plan, TEXT("version"), 1) || (A.HasField(TEXT("rename")) && (!Branches || Branches->Values.IsEmpty())) || (A.HasField(TEXT("phases")) && !Phases) || !OptionalFields(A, EJson::Boolean, {TEXT("adopt")})) return Refuse();
	if (Branches && (!RenameBranches(Saved, *Branches, false) || !RenameBranches(Restored, *Branches, true))) return Refuse();
	if (Bool(A, TEXT("adopt")))
	{
		const FString Name = Str(*Plan, TEXT("definition"));
		const FHeld Next = Hold(Family(*C.Root, TEXT("definitions")), Name);
		if (!Next || Int(*Next, TEXT("version"), 1) != Version) return Refuse();
		const auto Former = Plan;
		Plan = Clone(*Next);
		Plan->SetStringField(TEXT("definition"), Name);
		// What the run was created with beside its definition stays its own, above all the secret seed.
		if (const FValue Seed = Former->TryGetField(TEXT("seed"))) Plan->SetField(TEXT("seed"), Seed);
		for (const auto& Field : Arr(*Former, TEXT("own")))
			if (const FValue V = Former->TryGetField(Field->AsString())) Plan->SetField(Field->AsString(), V);
		if (Former->HasField(TEXT("own"))) Plan->SetField(TEXT("own"), Former->TryGetField(TEXT("own")));
		Plan->SetNumberField(TEXT("version"), Version);
		if (!CheckPlan(C, *Plan)) return false;
		if (!CheckRoster(C, Run, *Plan)) return Refuse();
	}
	Plan->SetNumberField(TEXT("version"), Version);
	const FRow* Known = Obj(*Plan, TEXT("phases"));
	for (FForks* Forks : {&Restored, &Saved})
		for (auto& Pair : *Forks)
		{
			FRow& F = *Pair.Value;
			const FString Old = Str(F, TEXT("phase"), Pair.Key), New = Phases ? Str(*Phases, Old, Old) : Old;
			F.SetStringField(TEXT("phase"), New);
			if (!Bool(F, TEXT("authored")) && !IsCopy(F)) continue;
			// Every open branch needs a place in the new phase. Finished ones only keep their record.
			const FRow* Phase = Known ? Obj(*Known, New) : nullptr;
			if (!Phase) return Refuse();
			if (!IsOpen(F)) continue;
			if (Str(*Phase, TEXT("scope"), TEXT("shared")) != Str(F, TEXT("scope"), TEXT("shared"))) return Refuse();
			if (!IsJoin(F)) for (const auto& Branch : Obj(F, TEXT("branches"))->Values) if (!Obj(*Phase, TEXT("branches"))->HasField(Branch.Key)) return Refuse();
		}
	return true;
}

static bool Checkpoint(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FRun Run = RunOf(C, A);
	if (!Run || !Run.Is(TEXT("active"))) return C.Fail(TEXT("inactive_run"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("resume"), TEXT("adopt")}) || !OptionalIntegers(A, {TEXT("extend_ms")}, 0, MAX_int32)) return C.Fail(TEXT("invalid_checkpoint"));
	const int64 Clock = ClockOf(C, *Run);
	if (!Bool(A, TEXT("resume")))
	{
		if (A.HasField(TEXT("resume")) || A.HasField(TEXT("number"))) return C.Fail(TEXT("invalid_checkpoint"));
		// Decisions stay made, so a resume needs the open phases and those that are lost already.
		FForks Kept;
		for (const auto& Pair : Read(*C.Root, Part::Forks, Run.Key))
			if (const FRow& F = *Pair.Value; IsOpen(F) || IsCopy(F) || (Str(F, TEXT("state")) == TEXT("failed") && !Bool(F, TEXT("passed")))) Kept.Add(Pair.Key, Pair.Value);
		Write(C, Part::Saved, Run.Key, Kept);
		auto Point = MakeShared<FRow>();
		Point->SetNumberField(TEXT("at"), Clock);
		for (const TCHAR* Field : {TEXT("cursors"), TEXT("reported_at")}) if (Run->HasField(Field)) Point->SetField(Field, Run->TryGetField(Field));
		FRow& Head = Edit(C, Run.Key);
		Head.SetObjectField(TEXT("point"), Clone(*Point));
		const int64 Taken = Int(Head, TEXT("number")) + 1, Epoch = Int(Head, TEXT("epoch"));
		Head.SetNumberField(TEXT("number"), Taken);
		// What a provider cannot store with the forks would be missing after a resume, so all of it is refused.
		if (!TellProviders(C, Run.Key, TEXT("on_checkpoint"), {{TEXT("number"), Number(Taken)}})) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("epoch"), Epoch);
		C.Output->SetNumberField(TEXT("number"), Taken);
		return C.Error.IsEmpty();
	}
	const int64 PointNumber = Int(*Run, TEXT("number"));
	if (!PointNumber || Int(A, TEXT("number")) != PointNumber) return C.Fail(TEXT("stale_checkpoint"));
	FForks Saved = Read(*C.Root, Part::Saved, Run.Key), Restored = Read(*C.Root, Part::Saved, Run.Key);
	const FHeld Point = Hold(&*Run, TEXT("point"));
	// The clock stood still for what the checkpoint gives back.
	const int64 Rested = Point ? FMath::Max<int64>(0, Clock - Int(*Point, TEXT("at"), Clock)) : 0, More = Int(A, TEXT("extend_ms"));
	for (auto& Pair : Restored) if (Pair.Value->HasField(TEXT("deadline"))) Pair.Value->SetNumberField(TEXT("deadline"), Int(*Pair.Value, TEXT("deadline")) + Rested);
	TArray<FString> Again;
	if (!Restore(C, Run, Restored, Again)) return false;
	TSharedRef<FRow> Plan = Clone(*Run.Plan);
	const bool bMigrate = A.HasField(TEXT("to_version"));
	if (!bMigrate && (A.HasField(TEXT("rename")) || A.HasField(TEXT("phases")) || A.HasField(TEXT("adopt")))) return C.Fail(TEXT("invalid_migration"));
	if (bMigrate && !Migrate(C, Run, A, Restored, Saved, Plan)) return false;
	if (const FString Missing = MissingProvider(C, *Plan, A); !Missing.IsEmpty()) { C.Where = TEXT("providers.") + Missing; return C.Fail(TEXT("provider_unavailable")); }
	if (More) for (auto& Pair : Restored) if (IsOpen(*Pair.Value) && Pair.Value->HasField(TEXT("deadline"))) Pair.Value->SetNumberField(TEXT("deadline"), Int(*Pair.Value, TEXT("deadline")) + More);
	auto Answer = MakeShared<FRow>();
	if (A.HasField(TEXT("regenerate")))
	{
		const FRow* Requested = Obj(A, TEXT("regenerate"));
		const FRow* Allowed = Obj(*Plan, TEXT("regenerate"));
		if (!Allowed || !Requested || Requested->Values.IsEmpty()) return C.Fail(TEXT("invalid_regeneration"));
		FRow& Generations = Ensure(Edit(C, Run.Key), TEXT("generations"));
		for (const auto& Pair : Requested->Values)
		{
			if (!Bool(*Allowed, FString(*Pair.Key)) || !Bool(*Requested, FString(*Pair.Key))) return C.Fail(TEXT("invalid_regeneration"));
			Generations.SetNumberField(FString(*Pair.Key), Int(Generations, FString(*Pair.Key), 1) + 1);
		}
		Answer->SetObjectField(TEXT("generations"), Clone(Generations));
	}
	// The end that a kept decision has found stays. One that a lost phase or the crew has caused is taken back.
	const FRow* Ending = Obj(*Run, TEXT("ending"));
	const FString EndedBy = Ending ? Str(*Ending, TEXT("fork")) : FString();
	const bool bEnds = !EndedBy.IsEmpty() && !Again.Contains(EndedBy), bWaits = Run->HasField(TEXT("waiting")) && !Again.Contains(Str(*Run, TEXT("waiting")));
	const int64 Epoch = Int(*Run, TEXT("epoch")) + 1;
	if (bMigrate)
	{
		Table(C, TEXT("plans")).SetObjectField(Run.Key, Clone(*Plan));
		Write(C, Part::Saved, Run.Key, Saved);
	}
	Write(C, Part::Forks, Run.Key, Restored);
	{
		FRow& Head = Edit(C, Run.Key);
		Head.SetNumberField(TEXT("epoch"), Epoch);
		// The next end is a new one, however often the last could not be settled.
		for (const TCHAR* Field : {TEXT("suspended"), TEXT("retry")}) Head.RemoveField(Field);
		if (!bEnds) Head.RemoveField(TEXT("ending"));
		if (!bWaits) Head.RemoveField(TEXT("waiting"));
		if (Again.Num()) Head.SetStringField(TEXT("phase"), Again.Last());
		for (const TCHAR* Field : {TEXT("cursors"), TEXT("reported_at")}) { if (Point && Point->HasField(Field)) Head.SetField(Field, Point->TryGetField(Field)); else Head.RemoveField(Field); }
		if (Bool(A, TEXT("adopt")))
		{
			int64 Open = 0;
			for (const FString& Who : PartsOf(*C.Root, Part::Members, Run.Key)) if (const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Who); !Bool(*P, TEXT("final")) && !Spectates(*P)) ++Open;
			Head.SetNumberField(TEXT("seats"), FMath::Max(Open, Int(*Plan, TEXT("seats"), 1)));
			Head.SetNumberField(TEXT("quorum"), Int(*Plan, TEXT("quorum"), 1));
		}
	}
	// Members came and went since then.
	if (!MatchSubjects(C, Run.Key)) return false;
	auto View = MakeShared<FRow>();
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
	{
		auto Row = ForkView(Run.Key, Key, *PartOf(*C.Root, Part::Forks, Run.Key, Key));
		for (const TCHAR* Field : {TEXT("run"), TEXT("fork")}) Row->RemoveField(Field);
		View->SetObjectField(Key, Row);
	}
	Answer->SetNumberField(TEXT("version"), Int(*Plan, TEXT("version"), 1));
	Answer->SetObjectField(TEXT("forks"), View);
	Answer->SetNumberField(TEXT("epoch"), Epoch);
	Answer->SetNumberField(TEXT("number"), PointNumber);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run.Key);
	for (const TCHAR* Field : {TEXT("version"), TEXT("epoch"), TEXT("number")}) Event->SetField(Field, Answer->TryGetField(Field));
	C.EmitOwned(TEXT("checkpoint_resumed"), Event);
	// The providers go back first. The steps of the definition then find their rows as they were.
	if (!TellProviders(C, Run.Key, TEXT("on_restore"), {{TEXT("number"), Number(PointNumber)}})) return false;
	if (!Perform(C, Run.Key, Arr(*Plan, TEXT("resumed")), {}, ActorOf(C, Run.Key))) return false;
	// A decision may have waited for a provider that is here now. A finished phase goes on where it was interrupted.
	if (!DecideAll(C, Run.Key)) return false;
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
		if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key); F && Bool(*F, TEXT("leaving")) && !Proceed(C, Run.Key, Key)) return false;
	C.Output = Answer;
	return C.Error.IsEmpty();
}

void RegisterPhases()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_fork"), &Fork, TEXT("host run:id fork:id branches:object epoch:int? authority:text? required:count? phase:id? parent:id? scope:shared|team|member? team:id? participant:id? sequence:int? duration:count? drain:int? auto:bool? waits_for:ids? needs:object? sites:object? checks:count? on_success:steps? on_failure:steps? > run:id fork:id state:id phase:id visit:int revision:int required:int start:int branches:object deadline:int?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_evidence"), &Evidence, TEXT("host run:id fork:id epoch:int? authority:text? branch:id? attempt:int? cause:int? success:bool? at:int? team:id? participant:id? seal:bool? timeout:bool? drained:int? revision:int? > run:id fork:id state:id revision:int branches:object subject:id? waits:id?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_cursor"), &Cursor, TEXT("host run:id provider:id through:int at:int? epoch:int? authority:text? > through:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_advance"), &Advance, TEXT("host run:id epoch:int? authority:text? > phase:text waiting:bool reason:id?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_checkpoint"), &Checkpoint, TEXT("host run:id epoch:int? authority:text? resume:bool? number:int? providers:object? to_version:count? rename:object? phases:object? adopt:bool? extend_ms:int? regenerate:object? > epoch:int number:int version:int? forks:object? generations:object?"));
}
}
