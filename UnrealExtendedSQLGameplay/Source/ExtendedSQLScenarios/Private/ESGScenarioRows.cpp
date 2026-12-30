// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"
#include "ESGOpening.h"

// Where the rows of a run are, how older saves are read, and what happens by itself: deadlines, a reopened
// world and finished records.
namespace ESG::Scenarios
{
static constexpr int32 MaxTries = 10;

/** The run whose own authored steps are running. They need no epoch and no writer of their own. */
static FString Acting;

const FRow* Family(const FRow& Root, const TCHAR* Name)
{
	const FRow* State = Obj(Root, TEXT("scenarios"));
	return State ? Obj(*State, Name) : nullptr;
}
FHeld Hold(const FRow* Rows, const FString& Key)
{
	return Rows && Obj(*Rows, Key) ? FHeld(Rows->TryGetField(Key)->AsObject()) : FHeld();
}
FRow& Table(FContext& C, const FString& Name) { return Ensure(C.State(TEXT("scenarios")), Name); }

// --- Rows of a run

static FString KeyOf(const FString& Run, const FString& Key) { return Run + TEXT("/") + Key; }

/** A finished run of the first release. It stays as it is: hundreds of them divided into rows would fill a scope. */
static bool IsOldRecord(const FRow& Head)
{
	const FString State = Str(Head, TEXT("state"));
	return Obj(Head, TEXT("definition")) && (State == TEXT("closed") || State == TEXT("cancelled"));
}

/** The first release kept everything inside the record of the run. */
static const TCHAR* Formerly(const TCHAR* Kind)
{
	return FCString::Strcmp(Kind, Part::Members) == 0 ? TEXT("party") : FCString::Strcmp(Kind, Part::Saved) == 0 ? TEXT("checkpoint") : Kind;
}
static const FRow* Nested(const FRow& Root, const TCHAR* Kind, const FString& Run)
{
	const FRow* Runs = Family(Root, TEXT("runs"));
	const FRow* Head = Runs ? Obj(*Runs, Run) : nullptr;
	return Head && Obj(*Head, TEXT("definition")) ? Obj(*Head, Formerly(Kind)) : nullptr;
}

FHeld PartOf(const FRow& Root, const TCHAR* Kind, const FString& Run, const FString& Key)
{
	if (const FHeld Row = Hold(Family(Root, Kind), KeyOf(Run, Key))) return Row;
	const FRow* Map = Nested(Root, Kind, Run);
	if (!Map) return {};
	FString Who, Life;
	if (FCString::Strcmp(Kind, Part::Falls) == 0) return Key.Split(TEXT("/"), &Who, &Life) ? Hold(Obj(*Map, Who), Life) : FHeld();
	if (FCString::Strcmp(Kind, Part::Lots) == 0)
	{
		// The first release handed goods over in the plan of the extraction and had no word for it. Nobody gets them twice.
		const FHeld L = Hold(Map, Key);
		const FString State = L ? Str(*L, TEXT("state")) : FString();
		if (State != TEXT("claimable") && State != TEXT("return_due")) return L;
		auto Settled = Clone(*L);
		Settled->SetStringField(TEXT("state"), State == TEXT("claimable") ? TEXT("delivered") : TEXT("returned"));
		Settled->SetBoolField(TEXT("assumed"), true);
		return Settled;
	}
	const FRow* Holds = FCString::Strcmp(Kind, Part::Members) == 0 ? Obj(*Obj(*Family(Root, TEXT("runs")), Run), TEXT("holds")) : nullptr;
	const FRow* Seat = Holds ? Obj(*Holds, Key) : nullptr;
	if (!Seat || !Obj(*Map, Key)) return Hold(Map, Key);
	// What the seat reserved was kept beside the members.
	auto Row = Clone(*Obj(*Map, Key));
	Row->SetArrayField(TEXT("release"), Arr(*Seat, TEXT("release")));
	return Row;
}

TArray<FString> PartsOf(const FRow& Root, const TCHAR* Kind, const FString& Run)
{
	TArray<FString> Out;
	const FString Prefix = Run + TEXT("/");
	if (const FRow* Rows = Family(Root, Kind))
		for (const auto& Pair : Rows->Values) if (FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive)) Out.Add(FString(*Pair.Key).RightChop(Prefix.Len()));
	if (const FRow* Map = Nested(Root, Kind, Run))
		for (const auto& Pair : Map->Values)
		{
			if (FCString::Strcmp(Kind, Part::Falls) != 0) { Out.AddUnique(FString(*Pair.Key)); continue; }
			if (const FRow* Lives = AsRow(Pair.Value)) for (const auto& Life : Lives->Values) Out.AddUnique(FString(*Pair.Key) + TEXT("/") + FString(*Life.Key));
		}
	Out.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	return Out;
}

/** Nothing can happen to such a row any more. The first release did not note when that began. */
static bool IsOver(const TCHAR* Kind, const FRow& Row)
{
	const FString State = Str(Row, TEXT("state"));
	if (FCString::Strcmp(Kind, Part::Members) == 0) return Bool(Row, TEXT("final"));
	if (FCString::Strcmp(Kind, Part::Lots) == 0) return State != TEXT("held") && State != TEXT("claimable") && State != TEXT("return_due");
	if (FCString::Strcmp(Kind, Part::Rounds) == 0) return State == TEXT("settled") || State == TEXT("void");
	return FCString::Strcmp(Kind, Part::Returns) == 0 && !Bool(Row, TEXT("pending"));
}

/** Divide the record of the first release into rows. */
static void Divide(FContext& C, const FString& Run)
{
	const FHeld Old = Hold(Family(*C.Root, TEXT("runs")), Run);
	if (!Old || !Obj(*Old, TEXT("definition"))) return;
	for (const TCHAR* Kind : {Part::Members, Part::Forks, Part::Saved, Part::Lots, Part::Falls, Part::Rounds, Part::Returns})
		for (const FString& Key : PartsOf(*C.Root, Kind, Run))
		{
			auto Row = Clone(*PartOf(*C.Root, Kind, Run, Key));
			if (IsOver(Kind, *Row)) Row->SetNumberField(TEXT("closed_at"), C.Now);
			Table(C, Kind).SetObjectField(KeyOf(Run, Key), Row);
		}
	auto Head = Clone(*Old);
	Table(C, TEXT("plans")).SetObjectField(Run, Clone(*Obj(*Old, TEXT("definition"))));
	for (const TCHAR* Field : {TEXT("definition"), TEXT("party"), TEXT("forks"), TEXT("checkpoint"), TEXT("lots"), TEXT("falls"), TEXT("rounds"), TEXT("returns"), TEXT("holds")}) Head->RemoveField(Field);
	if (IsOldRecord(*Old) && !Head->HasField(TEXT("closed_at"))) Head->SetNumberField(TEXT("closed_at"), Int(*Head, TEXT("end"), C.Now));
	Table(C, TEXT("runs")).SetObjectField(Run, Head);
	const FRow* Stakes = Family(*C.Root, TEXT("stakes"));
	for (const FString& Key : Stakes ? SortedKeys(*Stakes) : TArray<FString>())
		if (const FRow* S = Obj(*Family(*C.Root, TEXT("stakes")), Key); S && Str(*S, TEXT("run")) == Run && !Unpaid(*S) && !S->HasField(TEXT("closed_at"))) Ensure(Table(C, TEXT("stakes")), Key).SetNumberField(TEXT("closed_at"), C.Now);
}

FRun FindRun(const FRow& Root, const FString& Key)
{
	FRun R;
	R.Key = Key;
	R.Head = Hold(Family(Root, TEXT("runs")), Key);
	if (!R.Head) return R;
	R.Plan = Hold(Family(Root, TEXT("plans")), Key);
	if (!R.Plan) R.Plan = Hold(R.Head.Get(), TEXT("definition"));
	return R;
}

FRow& Edit(FContext& C, const FString& Run)
{
	Divide(C, Run);
	return Ensure(Table(C, TEXT("runs")), Run);
}
FRow& EditPart(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key)
{
	Divide(C, Run);
	return Ensure(Table(C, Kind), KeyOf(Run, Key));
}
void PutPart(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key, const TSharedRef<FRow>& Row)
{
	Divide(C, Run);
	Table(C, Kind).SetObjectField(KeyOf(Run, Key), Row);
}
void DropPart(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key)
{
	Divide(C, Run);
	if (const FRow* Rows = Family(*C.Root, Kind); Rows && Rows->HasField(KeyOf(Run, Key))) Table(C, Kind).RemoveField(KeyOf(Run, Key));
}

void Bump(FContext& C, const FString& Run, const TCHAR* Field)
{
	FRow& Head = Edit(C, Run);
	Head.SetNumberField(Field, Int(Head, Field, 1) + 1);
}

bool Authorized(FContext& C, const FRow& Head, const FRow& A)
{
	if (!Head.HasField(TEXT("authority"))) return true;
	const auto Session = C.Authority.Pin();
	return Session && Session->IsOpen() && Str(Head, TEXT("authority")) == ScenarioAuthority(Session.ToSharedRef()) &&
		Str(Head, TEXT("authority")) == Str(A, TEXT("authority"));
}

FRun RunOf(FContext& C, const FRow& A, bool bQuestion)
{
	const FRun R = FindRun(*C.Root, Str(A, TEXT("run")));
	if (!R) return {};
	const bool bOwn = !Acting.IsEmpty() && Acting == R.Key;
	// A condition cannot name the writer of this session. It only reads.
	if (!bOwn && !(bQuestion && !A.HasField(TEXT("authority"))) && !Authorized(C, *R, A)) { C.Fail(TEXT("stale_authority")); return {}; }
	const int64 Epoch = Int(*R, TEXT("epoch"));
	if (A.HasField(TEXT("epoch")) ? Int(A, TEXT("epoch"), -1) != Epoch : !bOwn && !bQuestion && Epoch != 1) return {};
	return R;
}

FHeld AdmissionOf(const FRow& Root, const FString& Run, const FString& Player)
{
	FHeld Last;
	for (const FString& Key : PartsOf(Root, Part::Members, Run))
	{
		const FHeld P = PartOf(Root, Part::Members, Run, Key);
		if (Str(*P, TEXT("player")) == Player && (!Last || Int(*P, TEXT("admission")) > Int(*Last, TEXT("admission")))) Last = P;
	}
	return Last;
}

TSharedRef<FRow> Shown(const FRow& P)
{
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("participant"), TEXT("player"), TEXT("role"), TEXT("team"), TEXT("state"), TEXT("life"), TEXT("connection"), TEXT("connected"), TEXT("arriving"), TEXT("admission"),
		TEXT("sequence"), TEXT("phase"), TEXT("until"), TEXT("final"), TEXT("ready"), TEXT("quote"), TEXT("credit")})
		if (P.HasField(Field)) Row->SetField(Field, P.TryGetField(Field));
	return Row;
}

// --- Authored steps

/** Names that an operation gives to the steps inside it, by operation and field. */
static const TSet<FString>& InnerNames(const FString& Op, const FString& Field)
{
	static const TSet<FString> None;
	static const TSet<FString> Reward = {TEXT("player"), TEXT("participant"), TEXT("occurrence"), TEXT("slot"), TEXT("amount"), TEXT("choice")};
	static const TSet<FString> Cup = {TEXT("bracket"), TEXT("winner"), TEXT("second")};
	static const TSet<FString> Phase = {TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence")};
	static const TSet<FString> Person = {TEXT("participant"), TEXT("player")};
	static const TSet<FString> Goods = {TEXT("lot"), TEXT("participant"), TEXT("asset"), TEXT("count"), TEXT("player")};
	static const TSet<FString> Money = {TEXT("stake"), TEXT("player"), TEXT("participant")};
	static const TSet<FString> Everything = {TEXT("id"), TEXT("epoch"), TEXT("leader"), TEXT("leader_player"), TEXT("fork"), TEXT("phase"), TEXT("visit"), TEXT("sequence"), TEXT("participant"), TEXT("player"),
		TEXT("team"), TEXT("lot"), TEXT("asset"), TEXT("count"), TEXT("amount"), TEXT("choice"), TEXT("occurrence"), TEXT("slot"), TEXT("stake"), TEXT("bracket"), TEXT("winner"), TEXT("second"), TEXT("state"), TEXT("success"), TEXT("number"), TEXT("round"), TEXT("draw")};
	if (!Op.StartsWith(TEXT("scenario_"), ESearchCase::CaseSensitive)) return None;
	const FString Name = Op.RightChop(9);
	if (Name == TEXT("entitle")) return Field == TEXT("actions") || Field == TEXT("offers") ? Reward : None;
	if (Name == TEXT("bracket")) return Field == TEXT("actions") ? Cup : None;
	if (Name == TEXT("fork")) return Field == TEXT("on_success") || Field == TEXT("on_failure") ? Phase : None;
	if (Name == TEXT("join")) return Field == TEXT("reserve") || Field == TEXT("release") ? Person : None;
	if (Name == TEXT("member") || Name == TEXT("return")) return Field == TEXT("actions") ? Person : None;
	if (Name == TEXT("lot") || Name == TEXT("move_lot") || Name == TEXT("craft") || Name == TEXT("claim_lot") || Name == TEXT("return_lot")) return Field == TEXT("actions") ? Goods : None;
	if (Name == TEXT("stake") || Name == TEXT("claim")) return Field == TEXT("payment") ? Money : None;
	// Another run has a leader, phases and members of its own.
	return Name == TEXT("create") || Name == TEXT("define") || Name == TEXT("provider") ? Everything : None;
}

static bool HasInner(const FValue& V)
{
	if (!V) return false;
	if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([](const FValue& Entry) { return HasInner(Entry); });
	const FRow* Row = AsRow(V);
	if (!Row) return false;
	const FString Op = Str(*Row, TEXT("do"));
	for (const auto& Pair : Row->Values) if (!InnerNames(Op, FString(*Pair.Key)).IsEmpty() || HasInner(Pair.Value)) return true;
	return false;
}

/** Fill names into a value. Those in Later belong to a step around it that runs these steps by itself. */
static bool Fill(FContext& C, FValue& V, const TSet<FString>& Later, TFunctionRef<bool(const FString&, FValue&)> Find)
{
	if (!HasInner(V))
		return FillNames(C, V, [&](const FString& Name, FValue& Out)
		{
			// Other names belong to whoever runs these steps later.
			if (!Name.StartsWith(TEXT("run."), ESearchCase::CaseSensitive)) return true;
			const FString Term = Name.RightChop(4);
			return Later.Contains(Term) || Find(Term, Out);
		});
	if (V->Type == EJson::Array)
	{
		TArray<FValue> All = V->AsArray();
		for (FValue& Entry : All) if (!Fill(C, Entry, Later, Find)) return false;
		V = MakeShared<FJsonValueArray>(All);
		return true;
	}
	auto Row = MakeShared<FRow>(*AsRow(V));
	const FString Op = Str(*Row, TEXT("do"));
	for (const FString& Field : SortedKeys(*Row))
	{
		FValue Child = Row->TryGetField(Field);
		const TSet<FString>& Inner = InnerNames(Op, Field);
		if (!Fill(C, Child, Inner.IsEmpty() ? Later : Later.Union(Inner), Find)) return false;
		Row->SetField(Field, Child);
	}
	V = MakeShared<FJsonValueObject>(Row);
	return true;
}

static bool UnknownTerm(FContext& C, const FString& Term) { return C.Fail(TEXT("unknown_term_") + (Id(Term) ? Term : FString(TEXT("name")))); }

bool Bind(FContext& C, const FRow& Root, const FString& Run, FValue& V, const TMap<FString, FValue>& Names)
{
	return Fill(C, V, {}, [&](const FString& Term, FValue& Out)
	{
		const FRun R = FindRun(Root, Run);
		if (const FValue* Given = Names.Find(Term); Given && *Given) { Out = *Given; return true; }
		if (Term == TEXT("id")) { Out = Text(Run); return true; }
		if (Term == TEXT("epoch") && R) { Out = Number(Int(*R, TEXT("epoch"))); return true; }
		const FHeld Leader = R && (Term == TEXT("leader") || Term == TEXT("leader_player")) ? LeaderOf(Root, R) : FHeld();
		if (!Leader) return UnknownTerm(C, Term);
		Out = Text(Str(*Leader, Term == TEXT("leader") ? TEXT("participant") : TEXT("player")));
		return true;
	});
}

bool CheckNames(FContext& C, const FValue& V, std::initializer_list<const TCHAR*> More, const FString& Path)
{
	TSet<FString> Known = {TEXT("id"), TEXT("epoch"), TEXT("leader"), TEXT("leader_player")};
	for (const TCHAR* Name : More) Known.Add(Name);
	FValue Copy = V;
	if (!V || Fill(C, Copy, {}, [&](const FString& Term, FValue&) { return Known.Contains(Term) || UnknownTerm(C, Term); })) return true;
	C.Where = Path;
	return false;
}

FHeld LeaderOf(const FRow& Root, const FRun& Run)
{
	for (const TCHAR* Field : {TEXT("leader"), TEXT("led_by")})
		if (const FString Key = Str(*Run, Field); !Key.IsEmpty()) if (const FHeld P = PartOf(Root, Part::Members, Run.Key, Key)) return P;
	FHeld First;
	for (const FString& Key : PartsOf(Root, Part::Members, Run.Key))
	{
		const FHeld P = PartOf(Root, Part::Members, Run.Key, Key);
		if (!Spectates(*P) && !GaveUp(*P) && (!First || Int(*P, TEXT("admission")) < Int(*First, TEXT("admission")))) First = P;
	}
	return First;
}

FString ActorOf(const FContext& C, const FString& Run)
{
	const FRun R = FindRun(*C.Root, Run);
	const FHeld Own = R ? AdmissionOf(*C.Root, Run, C.Issuer) : FHeld();
	if (!R || (Own && !Spectates(*Own) && !GaveUp(*Own))) return C.Issuer;
	// Neither the host nor the alarm has a bag. What nobody else is named for belongs to whoever led last.
	const FHeld Leader = LeaderOf(*C.Root, R);
	return Leader ? Str(*Leader, TEXT("player")) : C.Issuer;
}

FString NotInstalled(const FContext& C, const FValue& Steps)
{
	if (!Steps) return {};
	if (Steps->Type == EJson::Array)
	{
		for (const auto& Step : Steps->AsArray()) if (const FString Name = NotInstalled(C, Step); !Name.IsEmpty()) return Name;
		return {};
	}
	if (Steps->Type != EJson::Object) return {};
	const FRow& Row = *Steps->AsObject();
	const FString Name = Row.HasTypedField<EJson::String>(TEXT("do")) ? Str(Row, TEXT("do")) : FString();
	if (Name.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive) && OwnerOf(Name).IsEmpty() && !HasDefinedAction(C, Row)) return Name;
	for (const FString& Key : SortedKeys(Row)) if (const FString Inner = NotInstalled(C, Row.TryGetField(Key)); !Inner.IsEmpty()) return Inner;
	return {};
}

bool Perform(FContext& C, const FString& Run, const TArray<FValue>& Work, const TMap<FString, FValue>& Names, const FString& As)
{
	if (Work.Num() > 64) return C.Fail(TEXT("step_limit"));
	if (Work.IsEmpty()) return true;
	TArray<FValue> Filled = Work;
	for (auto& Step : Filled) if (!Bind(C, *C.Root, Run, Step, Names)) return false;
	// The author of the scenario wrote these steps, not the player whose action led to them.
	TGuardValue<bool> Author(C.bResolvedIntent, false);
	TGuardValue<FString> Player(C.Issuer, As.IsEmpty() ? FString(C.Issuer) : As);
	TGuardValue<FString> Inside(Acting, Run);
	if (!ESG::Actions(C, Filled)) return false;
	C.Output = MakeShared<FRow>();
	return true;
}

bool CheckList(FContext& C, const FRow& V, const TCHAR* Field, const FString& Path)
{
	if (!V.HasField(Field)) return true;
	const FString Place = Path.IsEmpty() ? FString(Field) : Path + TEXT(".") + Field;
	const auto& Work = Arr(V, Field);
	if (!V.HasTypedField<EJson::Array>(Field) || Work.Num() > 64) { C.Where = Place; return C.Fail(TEXT("invalid_steps")); }
	// They run with the rights of their author, also when the plan of a guest brings them along.
	TGuardValue<bool> Author(C.bResolvedIntent, false);
	const FString Reason = CheckSteps(C, Work, C.Where, Place, true);
	return Reason.IsEmpty() || C.Fail(Reason);
}

// --- Providers

/** The installed provider behind a name of a definition: the one of that name, or the first that offers it as a
 * capability. Key receives the name of the provider. */
static FHeld ServedBy(const FRow& Root, const FString& Name, int64 Version, FString& Key)
{
	const FRow* Rows = Family(Root, TEXT("providers"));
	if (!Rows) return {};
	const auto Here = [Rows](const FString& Provider) { const FRow* Row = Obj(*Rows, Provider); return Row && !Bool(*Row, TEXT("missing")) ? Row : nullptr; };
	Key = Name;
	if (const FRow* Row = Here(Name); Row && Int(*Row, TEXT("version")) == Version) return Hold(Rows, Name);
	for (const FString& Other : SortedKeys(*Rows))
	{
		const FRow* Row = Here(Other);
		const FRow* Offers = Row ? Obj(*Row, TEXT("capabilities")) : nullptr;
		if (Offers && Offers->HasField(Name) && Int(*Offers, Name) == Version) { Key = Other; return Hold(Rows, Other); }
	}
	return {};
}

FString MissingProvider(const FContext& C, const FRow& Plan, const FRow& A)
{
	const FRow* Required = Obj(Plan, TEXT("providers"));
	const FRow* Given = Obj(A, TEXT("providers"));
	FString Key;
	if (Required)
		for (const FString& Name : SortedKeys(*Required))
		{
			const int64 Version = Int(*Required, Name);
			if (Given && Given->HasField(Name) ? Int(*Given, Name) != Version : !ServedBy(*C.Root, Name, Version, Key)) return Name;
		}
	return {};
}

TArray<FString> NamesOf(const FRow& Root, const FRow& Plan, const FString& Provider)
{
	TArray<FString> Names{Provider};
	if (const FRow* Required = Obj(Plan, TEXT("providers")))
		for (const FString& Name : SortedKeys(*Required))
			if (FString Key; Name != Provider && ServedBy(Root, Name, Int(*Required, Name), Key) && Key == Provider) Names.Add(Name);
	return Names;
}

/** Every provider of a run once, although it may stand behind several names. */
static void EachProvider(const FRow& Root, const FRow& Plan, TFunctionRef<bool(const FString&, const FHeld&)> Visit)
{
	const FRow* Required = Obj(Plan, TEXT("providers"));
	TSet<FString> Seen;
	if (!Required) return;
	TArray<TPair<FString, FHeld>> Rows;
	for (const FString& Name : SortedKeys(*Required))
	{
		FString Key;
		const FHeld Row = ServedBy(Root, Name, Int(*Required, Name), Key);
		if (!Row || Seen.Contains(Key)) continue;
		Seen.Add(Key);
		Rows.Emplace(Key, Row);
	}
	// The steps of one provider may change the rows. All of them were looked up before.
	for (const auto& Pair : Rows) if (!Visit(Pair.Key, Pair.Value)) return;
}

bool CheckProviders(FContext& C, const FRow& Plan, const FRow& A)
{
	if (const FString Lost = MissingProvider(C, Plan, A); !Lost.IsEmpty()) { C.Where = TEXT("providers.") + Lost; return C.Fail(TEXT("provider_unavailable")); }
	int64 Work = 0;
	for (const TCHAR* Field : {TEXT("cleanup"), TEXT("income"), TEXT("rollover")}) Work += Arr(Plan, Field).Num();
	EachProvider(*C.Root, Plan, [&](const FString& Key, const FHeld& Row)
	{
		Work += Int(*Row, TEXT("cost"));
		if (Work > EndSteps) { C.Where = TEXT("providers.") + Key; C.Fail(TEXT("settlement_too_large")); }
		return C.Error.IsEmpty();
	});
	return C.Error.IsEmpty();
}

bool TellProviders(FContext& C, const FString& Run, const TCHAR* List, const TMap<FString, FValue>& Names, FRow* Skipped)
{
	const FRun R = FindRun(*C.Root, Run);
	if (!R) return true;
	EachProvider(*C.Root, *R.Plan, [&](const FString& Key, const FHeld& Row)
	{
		// A provider writes its own rows. A step that names no owner means the provider, not a player.
		const TArray<FValue> Work = Arr(*Row, List);
		const FString Owner = Str(*Row, TEXT("owner"), Key);
		if (!Skipped) return Perform(C, Run, Work, Names, Owner);
		FString Refusal;
		if (!C.Attempt([&] { return Perform(C, Run, Work, Names, Owner); }, Refusal)) Skipped->SetStringField(Key, Refusal);
		return C.Error.IsEmpty();
	});
	return C.Error.IsEmpty();
}

static TMap<FString, FValue> EndNames(const FRow& Head)
{
	return {{TEXT("state"), Text(Str(Head, TEXT("state")))}, {TEXT("success"), MakeShared<FJsonValueBoolean>(Bool(Head, TEXT("success")))}};
}

void OweEverything(FContext& C, const FString& Run, bool bSuccess)
{
	const FRun R = FindRun(*C.Root, Run);
	CloseMembers(C, Run, bSuccess);
	TArray<FValue> Owed;
	for (const TCHAR* Name : {TEXT("cleanup"), TEXT("income"), TEXT("rollover")}) if ((bSuccess || FCString::Strcmp(Name, TEXT("cleanup")) == 0) && Arr(*R.Plan, Name).Num()) Owed.Add(Text(Name));
	EachProvider(*C.Root, *R.Plan, [&](const FString& Key, const FHeld& Row) { if (Arr(*Row, TEXT("on_end")).Num()) Owed.Add(Text(TEXT("on_end/") + Key)); return true; });
	if (Owed.Num()) Edit(C, Run).SetArrayField(TEXT("owed"), Owed);
}

bool PayOwed(FContext& C, const FString& Run)
{
	const FRun R = FindRun(*C.Root, Run);
	const TMap<FString, FValue> Names = EndNames(*R);
	TArray<FValue> Left;
	FString First;
	for (const FValue& Entry : Arr(*R, TEXT("owed")))
	{
		FString List = Entry->AsString(), Provider, Refusal;
		const bool bDone = C.Attempt([&]
		{
			if (!Entry->AsString().Split(TEXT("/"), &List, &Provider)) return Perform(C, Run, Arr(*R.Plan, List), Names, ActorOf(C, Run));
			const FHeld Row = Hold(Family(*C.Root, TEXT("providers")), Provider);
			return !Row || Perform(C, Run, Arr(*Row, List), Names, Str(*Row, TEXT("owner"), Provider));
		}, Refusal);
		if (bDone) continue;
		Left.Add(Entry);
		// While one of the lists only has to wait, this is no failed try.
		if (First.IsEmpty() || IsNotNow(Refusal, true)) First = Refusal;
	}
	const bool bNone = Left.Num() == Arr(*R, TEXT("owed")).Num();
	if (bNone) return C.Fail(First);
	// What worked is done for good. The rest gets its next try soon.
	FRow& Head = Edit(C, Run);
	Head.RemoveField(TEXT("retry"));
	if (Left.IsEmpty()) { Head.RemoveField(TEXT("owed")); return C.Error.IsEmpty(); }
	Head.SetArrayField(TEXT("owed"), Left);
	Ensure(Head, TEXT("retry")).SetNumberField(TEXT("at"), C.Now + 1000);
	return C.Error.IsEmpty();
}

int64 CountSteps(const FValue& V)
{
	int64 Count = 0;
	if (!V) return Count;
	if (V->Type == EJson::Array) { for (const FValue& Step : V->AsArray()) Count += CountSteps(Step); return Count; }
	if (const FRow* Row = AsRow(V))
	{
		if (Row->HasTypedField<EJson::String>(TEXT("do"))) ++Count;
		for (const auto& Pair : Row->Values) Count += CountSteps(Pair.Value);
	}
	return Count;
}

/** The host installs its providers once per world. Runs ask for a provider or for something that it offers, in the
 * version that they were made for. */
static bool Provider(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("provider"));
	const bool bMissing = Bool(A, TEXT("missing"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(Key) || !OptionalFields(A, EJson::Boolean, {TEXT("missing")}) || !OptionalFields(A, EJson::Object, {TEXT("capabilities")}) || !OptionalIds(A, {TEXT("owner")}) ||
		!OptionalIntegers(A, {TEXT("cost")}, 1, EndSteps) || (!bMissing && !Positive(A, TEXT("version")))) return C.Fail(TEXT("invalid_provider"));
	const FRow* Offers = Obj(A, TEXT("capabilities"));
	if (Offers)
	{
		if (Offers->Values.Num() > 32) return C.Fail(TEXT("invalid_provider"));
		for (const auto& Pair : Offers->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Offers, FString(*Pair.Key))) return C.Fail(TEXT("invalid_provider"));
	}
	auto Row = MakeShared<FRow>();
	Row->SetNumberField(TEXT("version"), Int(A, TEXT("version")));
	if (bMissing) Row->SetBoolField(TEXT("missing"), true);
	if (Offers && Offers->Values.Num()) Row->SetObjectField(TEXT("capabilities"), Clone(*Offers));
	if (A.HasField(TEXT("owner"))) Row->SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
	int64 Cost = Int(A, TEXT("cost"));
	for (const TCHAR* List : {TEXT("on_checkpoint"), TEXT("on_restore"), TEXT("on_end")})
	{
		const FValue Work = A.TryGetField(List);
		const bool bEnd = FCString::Strcmp(List, TEXT("on_end")) == 0;
		if (!CheckList(C, A, List) || !(bEnd ? CheckNames(C, Work, {TEXT("state"), TEXT("success")}, List) : CheckNames(C, Work, {TEXT("number")}, List))) return false;
		if (!Work || Work->AsArray().IsEmpty()) continue;
		if (const FString Absent = NotInstalled(C, Work); !Absent.IsEmpty()) return C.Fail(TEXT("missing_handler_") + Absent);
		Row->SetField(List, Work);
		Cost = FMath::Max(Cost, CountSteps(Work));
	}
	if (Cost > EndSteps) return C.Fail(TEXT("settlement_too_large"));
	if (Cost) Row->SetNumberField(TEXT("cost"), Cost);
	const FHeld Before = Hold(Family(*C.Root, TEXT("providers")), Key);
	const FRow* Former = Before ? Obj(*Before, TEXT("capabilities")) : nullptr;
	Table(C, TEXT("providers")).SetObjectField(Key, Row);
	// Decisions that waited for this provider may be possible now, or have to wait from now on.
	const auto Concerns = [&](const FRow& Needs)
	{
		if (Needs.HasField(Key)) return true;
		for (const FRow* Some : {Offers, Former}) if (Some) for (const auto& Pair : Some->Values) if (Needs.HasField(Pair.Key)) return true;
		return false;
	};
	const FRow* Runs = Family(*C.Root, TEXT("runs"));
	for (const FString& Run : Runs ? SortedKeys(*Runs) : TArray<FString>())
	{
		const FRun R = FindRun(*C.Root, Run);
		if (!R || R.Is(TEXT("closed")) || R.Is(TEXT("cancelled")) || !Obj(*R.Plan, TEXT("providers")) || !Concerns(*Obj(*R.Plan, TEXT("providers")))) continue;
		const FString Lost = MissingProvider(C, *R.Plan, FRow());
		if (Lost != Str(*R, TEXT("suspended")))
		{
			if (!Lost.IsEmpty()) { Edit(C, Run).SetStringField(TEXT("suspended"), Lost); continue; }
			Edit(C, Run).RemoveField(TEXT("suspended"));
			// What was refused here stays open, and the next report or scenario_advance looks at it again.
			FString Refusal;
			C.Attempt([&] { return DecideAll(C, Run); }, Refusal);
		}
	}
	return true;
}

// --- What becomes due

struct FDue
{
	int64 At = -1;
	const TCHAR* Kind = nullptr;
	FString Run, Key;
};

static bool Held(const FRow& Row) { const FRow* R = Obj(Row, TEXT("retry")); return R && Bool(*R, TEXT("held")); }
static int64 Later(const FRow& Row, int64 At) { const FRow* R = Obj(Row, TEXT("retry")); return R ? FMath::Max(At, Int(*R, TEXT("at"))) : At; }

/** Everything that waits for the alarm, each with the time since when. */
static void Collect(const FRow& Root, TFunctionRef<void(const FDue&)> Take)
{
	const FRow* Runs = Family(Root, TEXT("runs"));
	if (!Runs) return;
	TMap<FString, const FRow*> Heads;
	for (const auto& Pair : Runs->Values)
	{
		const FRow* Head = AsRow(Pair.Value);
		if (!Head) continue;
		if (Obj(*Head, TEXT("definition"))) { if (!IsOldRecord(*Head)) Take({0, TEXT("divide"), FString(*Pair.Key), FString()}); continue; }
		Heads.Add(FString(*Pair.Key), Head);
		if (Held(*Head) || Head->HasField(TEXT("paused_at"))) continue;
		if (Arr(*Head, TEXT("owed")).Num()) Take({Later(*Head, Int(*Head, TEXT("closed_at"))), TEXT("owed"), FString(*Pair.Key), FString()});
		if (const FRow* Ending = Obj(*Head, TEXT("ending"))) Take({Later(*Head, Int(*Ending, TEXT("at"))), TEXT("ending"), FString(*Pair.Key), FString()});
		if (Str(*Head, TEXT("state")) == TEXT("cancelling")) Take({Later(*Head, Int(*Head, TEXT("cancel_at"))), TEXT("cancelling"), FString(*Pair.Key), FString()});
		if (Head->HasField(TEXT("gather_until")) && Str(*Head, TEXT("state")) == TEXT("forming")) Take({Later(*Head, Int(*Head, TEXT("gather_until"))), TEXT("gather"), FString(*Pair.Key), FString()});
		if (Head->HasField(TEXT("empty_at"))) Take({Later(*Head, Int(*Head, TEXT("empty_at"))), TEXT("empty"), FString(*Pair.Key), FString()});
	}
	auto Each = [&](const TCHAR* Kind, TFunctionRef<void(const FString&, const FString&, const FRow&, const FRow&)> Visit)
	{
		if (const FRow* Rows = Family(Root, Kind))
			for (const auto& Pair : Rows->Values)
			{
				FString Run, Key;
				const FRow* Row = AsRow(Pair.Value);
				if (!Row || Held(*Row) || !FString(*Pair.Key).Split(TEXT("/"), &Run, &Key)) continue;
				if (const FRow* const* Head = Heads.Find(Run); Head && !(*Head)->HasField(TEXT("paused_at"))) Visit(Run, Key, **Head, *Row);
			}
	};
	Each(Part::Members, [&](const FString& Run, const FString& Key, const FRow& Head, const FRow& P)
	{
		const FString State = Str(Head, TEXT("state"));
		if (Bool(P, TEXT("release_due"))) Take({Later(P, Int(P, TEXT("closed_at"))), TEXT("release"), Run, Key});
		if (Bool(P, TEXT("final"))) return;
		if (State == TEXT("active") && !Bool(P, TEXT("connected")) && P.HasField(TEXT("until"))) Take({Later(P, Int(P, TEXT("until"))), TEXT("grace"), Run, Key});
		if (State != TEXT("forming")) return;
		// A seat in the lobby ends with its hold, or when a lost player did not come back.
		const int64 Kept = P.HasField(TEXT("hold_until")) ? Int(P, TEXT("hold_until")) : LastTick, Gone = !Bool(P, TEXT("connected")) && P.HasField(TEXT("until")) ? Int(P, TEXT("until")) : LastTick;
		if (const int64 End = FMath::Min(Kept, Gone); End < LastTick) Take({Later(P, End), TEXT("seat"), Run, Key});
	});
	Each(Part::Forks, [&](const FString& Run, const FString& Key, const FRow& Head, const FRow& F)
	{
		const FString State = Str(Head, TEXT("state"));
		if (Bool(F, TEXT("leaving")) && !Head.HasField(TEXT("suspended")) && (State == TEXT("active") || State == TEXT("resolving"))) Take({Later(F, 0), TEXT("leave"), Run, Key});
		// A decision that waits for a provider is made when that provider reports, not again and again.
		if (Str(F, TEXT("state")) == TEXT("open") && Bool(F, TEXT("auto")) && !Bool(F, TEXT("timed_out")) && !Head.HasField(TEXT("suspended")) && F.HasField(TEXT("deadline")) && (State == TEXT("active") || State == TEXT("resolving")))
			Take({Later(F, Int(F, TEXT("deadline")) + Int(F, TEXT("drain")) + 1), TEXT("phase"), Run, Key});
	});
	Each(Part::Awards, [&](const FString& Run, const FString& Key, const FRow&, const FRow& W)
	{
		if (Str(W, TEXT("state")) != TEXT("due")) return;
		if (Bool(W, TEXT("auto"))) Take({Later(W, Int(W, TEXT("at"))), TEXT("deliver"), Run, Key});
		else if (W.HasField(TEXT("until"))) Take({Later(W, Int(W, TEXT("until"))), TEXT("award"), Run, Key});
	});
	Each(Part::Rounds, [&](const FString& Run, const FString& Key, const FRow& Head, const FRow& R)
	{
		if (Str(R, TEXT("state")) == TEXT("open") && Str(Head, TEXT("state")) == TEXT("active")) Take({Later(R, Int(R, TEXT("cutoff"))), TEXT("cutoff"), Run, Key});
	});
}

int64 NextDue(const FRow& Root, int64)
{
	int64 First = -1;
	Collect(Root, [&First](const FDue& Due) { if (First < 0 || Due.At < First) First = Due.At; });
	return First;
}

static const TCHAR* FamilyOf(const FString& Kind)
{
	return Kind == TEXT("grace") || Kind == TEXT("seat") || Kind == TEXT("release") ? Part::Members : Kind == TEXT("phase") || Kind == TEXT("leave") ? Part::Forks : Kind == TEXT("cutoff") ? Part::Rounds : Kind == TEXT("award") || Kind == TEXT("deliver") ? Part::Awards : TEXT("runs");
}

static bool Serve(FContext& C, const FDue& Due, int32 Limit)
{
	const FString Kind(Due.Kind);
	if (Kind == TEXT("divide")) { Divide(C, Due.Run); return true; }
	if (Kind == TEXT("grace"))
	{
		Resolve(C, Due.Run, Due.Key, TEXT("forfeited"));
		CheckCrew(C, Due.Run);
		return C.Error.IsEmpty();
	}
	if (Kind == TEXT("seat")) return ReleaseSeat(C, Due.Run, Due.Key) && LobbyLeft(C, Due.Run);
	if (Kind == TEXT("owed")) return PayOwed(C, Due.Run);
	if (Kind == TEXT("deliver")) return DeliverAward(C, Due.Run, Due.Key);
	if (Kind == TEXT("release"))
	{
		// A saved copy could not run these steps. The seat was given up there.
		const FHeld P = PartOf(*C.Root, Part::Members, Due.Run, Due.Key);
		const TArray<FValue> Work = Arr(*P, TEXT("release"));
		const FString Player = Str(*P, TEXT("player"));
		FRow& Row = EditPart(C, Part::Members, Due.Run, Due.Key);
		for (const TCHAR* Field : {TEXT("release"), TEXT("release_due"), TEXT("retry")}) Row.RemoveField(Field);
		return Perform(C, Due.Run, Work, {{TEXT("participant"), Text(Due.Key)}, {TEXT("player"), Text(Player)}}, Player);
	}
	if (Kind == TEXT("phase")) return Decide(C, Due.Run, Due.Key, true);
	if (Kind == TEXT("leave")) return GoOnNow(C, Due.Run, Due.Key);
	if (Kind == TEXT("cutoff")) return LockAtCutoff(C, Due.Run, Due.Key);
	if (Kind == TEXT("award")) return CloseAward(C, Due.Run, Due.Key);
	if (Kind == TEXT("cancelling")) return CancelPage(C, Due.Run, Limit);
	if (Kind == TEXT("gather")) return Gather(C, Due.Run);
	if (Kind == TEXT("empty"))
	{
		Edit(C, Due.Run).RemoveField(TEXT("empty_at"));
		if (FindRun(*C.Root, Due.Run).Is(TEXT("forming")))
		{
			// A lobby without anybody. What its compensation cannot do now is tried again like that of every other one.
			Close(C, Due.Run);
			FString Refusal;
			C.Attempt([&] { return CancelPage(C, Due.Run, Limit); }, Refusal);
			return C.Error.IsEmpty();
		}
		// Meanwhile somebody may be back.
		CheckCrew(C, Due.Run, true);
		return C.Error.IsEmpty();
	}
	const FRun R = FindRun(*C.Root, Due.Run);
	const FRow* Ending = Obj(*R, TEXT("ending"));
	return SettleRun(C, Due.Run, Ending && Bool(*Ending, TEXT("success")), FRow(), true);
}

void SetAside(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Record, const FString& Reason)
{
	const TCHAR* Name = FamilyOf(Kind);
	const FString Key = Record.IsEmpty() ? Run : KeyOf(Run, Record);
	const FRow* Rows = Family(*C.Root, Name);
	if (!Rows || !Obj(*Rows, Key)) return;
	FRow& Retry = Ensure(Ensure(Table(C, Name), Key), TEXT("retry"));
	const int64 Tries = Int(Retry, TEXT("tries")) + 1;
	Retry.SetNumberField(TEXT("tries"), Tries);
	Retry.SetStringField(TEXT("reason"), Reason);
	Retry.SetNumberField(TEXT("at"), FMath::Min(LastTick, C.Now + 1000 * (int64(1) << FMath::Min<int64>(Tries, 12))));
	if (Tries < MaxTries) return;
	Retry.SetBoolField(TEXT("held"), true);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run);
	Event->SetStringField(TEXT("kind"), Kind);
	Event->SetStringField(TEXT("record"), Key);
	Event->SetStringField(TEXT("reason"), Reason);
	C.EmitOwned(TEXT("scenario_stalled"), Event);
}

static bool Recover(FContext& C, const FRow& A)
{
	const int64 Limit = Positive(A, TEXT("limit"), 16, 64);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Limit) return C.Fail(TEXT("invalid_recovery"));
	TArray<FDue> Work;
	Collect(*C.Root, [&](const FDue& Due) { if (Due.At <= C.Now) Work.Add(Due); });
	Work.Sort([](const FDue& L, const FDue& R)
	{
		if (L.At != R.At) return L.At < R.At;
		const int32 ByRun = L.Run.Compare(R.Run, ESearchCase::CaseSensitive), ByKind = FCString::Strcmp(L.Kind, R.Kind);
		return ByRun ? ByRun < 0 : ByKind ? ByKind < 0 : L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0;
	});
	int64 Done = 0, Failed = 0, Waiting = 0;
	for (const FDue& Due : Work)
	{
		if (Done + Failed >= Limit || Waiting >= 64) break;
		// Earlier work of this page may have settled the run already.
		bool bStill = false;
		Collect(*C.Root, [&](const FDue& Now) { bStill |= Now.At <= C.Now && Now.Run == Due.Run && Now.Key == Due.Key && FCString::Strcmp(Now.Kind, Due.Kind) == 0; });
		if (!bStill) continue;
		FString Refusal;
		if (C.Attempt([&] { return Serve(C, Due, 16); }, Refusal)) { ++Done; continue; }
		// A full page says nothing about this piece of work, unless it had the page for itself.
		if (IsNotNow(Refusal, !(Done + Failed + Waiting)))
		{
			if (PageFull(Refusal)) break;
			// Effects have to be settled first. This piece stays as it is, and the ones behind it do not wait.
			++Waiting;
			continue;
		}
		++Failed;
		SetAside(C, Due.Kind, Due.Run, Due.Key, Refusal);
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("settled"), Done);
	C.Output->SetNumberField(TEXT("blocked"), Failed);
	const int64 Next = NextDue(*C.Root, C.Now);
	C.Output->SetBoolField(TEXT("more"), Next >= 0 && Next <= C.Now);
	return C.Error.IsEmpty();
}

/** Let the next wake try again what was given up, or forfeit what could not be paid: the refund of a seat, steps of the
 * end and a way home that nobody takes. "claims" is for a project that hands goods over later than the first release told
 * it to: it opens the claims of such a run, which otherwise count as handed over. */
static bool Retry(FContext& C, const FRow& A)
{
	const FString Run = Str(A, TEXT("run"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	const FRun R = FindRun(*C.Root, Run);
	if (!R || !OptionalFields(A, EJson::Boolean, {TEXT("forfeit"), TEXT("claims")})) return C.Fail(TEXT("unknown_run"));
	int64 Count = 0;
	if (Bool(A, TEXT("claims")))
		for (const FString& Key : PartsOf(*C.Root, Part::Lots, Run))
			if (Bool(*PartOf(*C.Root, Part::Lots, Run, Key), TEXT("assumed")))
			{
				FRow& Row = EditPart(C, Part::Lots, Run, Key);
				Row.SetStringField(TEXT("state"), Str(Row, TEXT("state")) == TEXT("returned") ? TEXT("return_due") : TEXT("claimable"));
				for (const TCHAR* Field : {TEXT("assumed"), TEXT("closed_at")}) Row.RemoveField(Field);
				++Count;
			}
	if (Bool(A, TEXT("forfeit")))
	{
		for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
			if (Bool(*PartOf(*C.Root, Part::Members, Run, Key), TEXT("release_due")))
			{
				FRow& Row = EditPart(C, Part::Members, Run, Key);
				for (const TCHAR* Field : {TEXT("release"), TEXT("release_due"), TEXT("retry")}) Row.RemoveField(Field);
				++Count;
			}
		for (const FString& Key : PartsOf(*C.Root, Part::Returns, Run))
			if (Bool(*PartOf(*C.Root, Part::Returns, Run, Key), TEXT("pending")))
			{
				FRow& Row = EditPart(C, Part::Returns, Run, Key);
				Row.SetBoolField(TEXT("pending"), false);
				Row.SetNumberField(TEXT("closed_at"), C.Now);
				++Count;
			}
		if (R->HasField(TEXT("owed"))) { Count += Arr(*R, TEXT("owed")).Num(); Edit(C, Run).RemoveField(TEXT("owed")); }
	}
	if (FindRun(*C.Root, Run)->HasField(TEXT("retry"))) { Edit(C, Run).RemoveField(TEXT("retry")); ++Count; }
	for (const TCHAR* Kind : {Part::Members, Part::Forks, Part::Rounds, Part::Awards})
		for (const FString& Key : PartsOf(*C.Root, Kind, Run))
			if (PartOf(*C.Root, Kind, Run, Key)->HasField(TEXT("retry"))) { EditPart(C, Kind, Run, Key).RemoveField(TEXT("retry")); ++Count; }
	C.Output->SetNumberField(TEXT("count"), Count);
	return true;
}

// --- A new writer and a new session

static void TakeOver(FContext& C, const FString& Run, const FString& Writer)
{
	FRow& Head = Edit(C, Run);
	Head.SetStringField(TEXT("authority"), Writer);
	Head.SetNumberField(TEXT("epoch"), Int(Head, TEXT("epoch")) + 1);
}

static bool Rebind(FContext& C, const FRow& A)
{
	const auto Session = C.Authority.Pin();
	const FString Run = Str(A, TEXT("run"));
	const FRun R = FindRun(*C.Root, Run);
	if (C.bResolvedIntent || !Session || !Session->IsOpen() || !R || Str(A, TEXT("authority")) != ScenarioAuthority(Session.ToSharedRef()) ||
		Int(A, TEXT("epoch")) != Int(*R, TEXT("epoch")) || Str(A, TEXT("authority")) == Str(*R, TEXT("authority"))) return C.Fail(TEXT("stale_authority"));
	const int64 Epoch = Int(*R, TEXT("epoch")) + 1;
	TakeOver(C, Run, Str(A, TEXT("authority")));
	C.Output->SetNumberField(TEXT("epoch"), Epoch);
	return true;
}

/** The players of an earlier host are not here yet. Each seat waits for its player, as after a lost connection. */
static void Disconnected(FContext& C, const FRun& R)
{
	// Loading a world takes longer than a lost packet. A seat that was waiting when the host stopped gets the same time.
	const int64 Until = ClockOf(C, *R) + Int(*R.Plan, TEXT("reopen_ms"), FMath::Max<int64>(300000, Int(*R.Plan, TEXT("grace_ms"))));
	const bool bLoading = R.Is(TEXT("preparing"));
	bool bSeats = false, bNews = false;
	for (const FString& Key : PartsOf(*C.Root, Part::Members, R.Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, R.Key, Key);
		if (Bool(*P, TEXT("final"))) continue;
		bSeats |= !Spectates(*P);
		bNews |= Bool(*P, TEXT("connected"));
		FRow& Row = EditPart(C, Part::Members, R.Key, Key);
		Row.SetNumberField(TEXT("until"), Bool(*P, TEXT("connected")) ? Until : FMath::Max(Until, Int(*P, TEXT("until"))));
		Row.SetBoolField(TEXT("connected"), false);
		// The level that somebody had loaded is gone with the process.
		if (bLoading) Row.SetBoolField(TEXT("arriving"), true);
	}
	if (bNews) { Bump(C, R.Key, TEXT("roster")); Elect(C, R.Key); }
	if (!bSeats || Str(*R.Plan, TEXT("offline")) != TEXT("pause") || R->HasField(TEXT("paused_at")) || !R.Is(TEXT("active"))) return;
	FRow& Head = Edit(C, R.Key);
	Head.SetNumberField(TEXT("paused_at"), C.Now);
	Head.SetBoolField(TEXT("paused_offline"), true);
}

/** The loading clock of the old process is gone. */
static void LoadAgain(FContext& C, const FRun& R)
{
	if (!Obj(*R, TEXT("travel"))) return;
	FRow& T = Ensure(Edit(C, R.Key), TEXT("travel"));
	T.SetNumberField(TEXT("elapsed"), 0);
	// Somebody who was still on the way to a run that has begun may arrive at any time.
	if (!R.Is(TEXT("preparing"))) return;
	// The same plan travels again under a new number.
	T.SetNumberField(TEXT("generation"), Int(T, TEXT("generation")) + 1);
	T.SetNumberField(TEXT("due"), Int(*R.Plan, TEXT("load_ms"), 30000));
	T.RemoveField(TEXT("first"));
	auto Event = Clone(T);
	Event->SetStringField(TEXT("run"), R.Key);
	C.EmitOwned(TEXT("scenario_prepared"), Event);
}

void Open(FContext& C, int64& Budget, bool& bMore)
{
	const FString Now = Opening::Session(C);
	const auto Session = C.Authority.Pin();
	const FString Writer = Session && Session->IsOpen() ? ScenarioAuthority(Session.ToSharedRef()) : FString();
	const FRow* Runs = Family(*C.Root, TEXT("runs"));
	const TArray<FString> Names = Runs ? SortedKeys(*Runs) : TArray<FString>();
	for (const FString& Run : Names)
	{
		const FRun R = FindRun(*C.Root, Run);
		if (!R || Str(*R, TEXT("session")) == Now || IsOldRecord(*R)) continue;
		if (Budget-- <= 0) { bMore = true; return; }
		const bool bOver = R.Is(TEXT("closed")) || R.Is(TEXT("cancelled"));
		const FString Lost = bOver || !Family(*C.Root, TEXT("providers")) ? FString() : MissingProvider(C, *R.Plan, FRow());
		FString Refusal;
		if (!C.Attempt([&]
		{
			Edit(C, Run).SetStringField(TEXT("session"), Now);
			// Claims of a closed run need the new writer too.
			if (R->HasField(TEXT("authority")) && !Writer.IsEmpty() && Str(*R, TEXT("authority")) != Writer) TakeOver(C, Run, Writer);
			if (bOver) return C.Error.IsEmpty();
			// New definitions during play open the world again under the same host. Everybody is still here then.
			if (Opening::IsNewHost(C))
			{
				Disconnected(C, FindRun(*C.Root, Run));
				LoadAgain(C, FindRun(*C.Root, Run));
			}
			if (!Lost.IsEmpty()) Edit(C, Run).SetStringField(TEXT("suspended"), Lost);
			else if (R->HasField(TEXT("suspended"))) Edit(C, Run).RemoveField(TEXT("suspended"));
			return C.Error.IsEmpty();
		}, Refusal))
		{
			if (IsNotNow(Refusal, false)) { bMore = true; return; }
			Opening::Report(C, TEXT("runs/") + Run, Refusal);
			continue;
		}
		if (!Lost.IsEmpty()) Opening::Report(C, TEXT("runs/") + Run, TEXT("missing_provider_") + Lost);
	}
	for (const TCHAR* Kind : {TEXT("runs"), Part::Members, Part::Forks, Part::Rounds, Part::Awards})
		if (const FRow* Rows = Family(*C.Root, Kind))
			for (const FString& Key : SortedKeys(*Rows))
				if (const FRow& Row = *Obj(*Rows, Key); Held(Row)) Opening::Report(C, FString(Kind) + TEXT("/") + Key, Str(*Obj(Row, TEXT("retry")), TEXT("reason")));
}

// --- Finished records

/** Nobody takes this way home any more. A player who never comes back does not keep the run in the world. */
bool Forgotten(const FRow& Root, const FString& Run, int64 Now)
{
	const FRun R = FindRun(Root, Run);
	return R && Now - Int(*R, TEXT("closed_at"), Int(*R, TEXT("end"))) > Int(*R.Plan, TEXT("return_ms"), 7 * 86400000LL);
}

bool Closing(const FRow& Root, const FString& Run, int64 Now)
{
	if (const FRun R = FindRun(Root, Run); R && Arr(*R, TEXT("owed")).Num()) return true;
	const bool bForgotten = Forgotten(Root, Run, Now);
	if (const FRow* Stakes = Family(Root, TEXT("stakes")))
		for (const auto& Pair : Stakes->Values) if (const FRow& S = *AsRow(Pair.Value); Str(S, TEXT("run")) == Run && Unpaid(S)) return true;
	const auto Any = [&](const TCHAR* Kind, TFunctionRef<bool(const FRow&)> IsDue)
	{
		return PartsOf(Root, Kind, Run).ContainsByPredicate([&](const FString& Key) { return IsDue(*PartOf(Root, Kind, Run, Key)); });
	};
	return Any(Part::Lots, [](const FRow& L) { return Str(L, TEXT("state")) == TEXT("claimable") || Str(L, TEXT("state")) == TEXT("return_due"); }) ||
		Any(Part::Awards, [](const FRow& W) { return Str(W, TEXT("state")) == TEXT("due"); }) ||
		(!bForgotten && Any(Part::Returns, [](const FRow& E) { return Bool(E, TEXT("pending")); })) ||
		Any(Part::Members, [](const FRow& P) { return Bool(P, TEXT("release_due")); }) ||
		Any(Part::Rounds, [](const FRow& R) { return Bool(R, TEXT("sponsor_due")); });
}

/** Goods, a reservation or a reward still name this admission. */
static bool Needed(const FRow& Root, const FString& Run, const FString& Who, const FRow& P)
{
	if (!Bool(P, TEXT("final")) || Bool(P, TEXT("release_due"))) return true;
	return PartsOf(Root, Part::Lots, Run).ContainsByPredicate([&](const FString& Key)
	{
		const FHeld L = PartOf(Root, Part::Lots, Run, Key);
		const FString State = Str(*L, TEXT("state"));
		const bool bGains = Str(*L, TEXT("beneficiary"), Str(*L, TEXT("owner"))) == Who, bOwns = Str(*L, TEXT("owner")) == Who;
		return (State == TEXT("held") && (bGains || bOwns)) || (State == TEXT("claimable") && bGains) || (State == TEXT("return_due") && bOwns);
	});
}

void Prune(FContext& C, int64 Before, Retention::FBudget& Budget)
{
	const FString Feature = TEXT("scenarios");
	TSet<FString> Gone, Ended, Old;
	if (const FRow* Runs = Family(*C.Root, TEXT("runs")))
		for (const auto& Pair : Runs->Values)
		{
			const FRow& Head = *AsRow(Pair.Value);
			if (IsOldRecord(Head)) { if (Int(Head, TEXT("closed_at"), Int(Head, TEXT("end"))) < Before && !Closing(*C.Root, FString(*Pair.Key), C.Now)) Old.Add(FString(*Pair.Key)); continue; }
			if (Retention::Ended(Head, Before)) { Ended.Add(FString(*Pair.Key)); if (!Closing(*C.Root, FString(*Pair.Key), C.Now)) Gone.Add(FString(*Pair.Key)); }
		}
	const auto Split = [](const FString& Key, FString& Rest) { FString Run; return Key.Split(TEXT("/"), &Run, &Rest) ? Run : Key; };
	const auto Of = [&Split](const FString& Key) { FString Rest; return Split(Key, Rest); };
	// A stake leaves together with its debit, so neither name can come back alone.
	if (const FRow* Stakes = Family(*C.Root, TEXT("stakes")))
	{
		TArray<FString> Paid;
		for (const FString& Key : SortedKeys(*Stakes))
			if (const FRow& S = *Obj(*Stakes, Key); !Unpaid(S) && (Old.Contains(Str(S, TEXT("run"))) || Retention::Ended(S, Before))) Paid.Add(Key);
		for (const FString& Key : Paid)
		{
			if (Budget.Left <= 0) { Budget.bMore = true; break; }
			const FString Debit = Str(*Obj(*Family(*C.Root, TEXT("stakes")), Key), TEXT("debit"));
			Table(C, TEXT("payments")).RemoveField(Debit);
			Table(C, TEXT("stakes")).RemoveField(Key);
			Budget.Left = FMath::Max<int64>(0, Budget.Left - 2);
			++Budget.Removed.FindOrAdd(TEXT("scenarios/stakes"));
			++Budget.Removed.FindOrAdd(TEXT("scenarios/payments"));
		}
	}
	// A finished run of the first release is one record and leaves as a whole. Its stakes have no time of their own, so
	// they go first.
	TSet<FString> Staked;
	if (const FRow* Stakes = Old.Num() ? Family(*C.Root, TEXT("stakes")) : nullptr) for (const auto& Pair : Stakes->Values) Staked.Add(Str(*AsRow(Pair.Value), TEXT("run")));
	Retention::Drop(C, Feature, TEXT("runs"), Budget, [&](const FString& Key, const FRow&) { return Old.Contains(Key) && !Staked.Contains(Key); });
	// Phases and the checkpoint of a closed run decide nothing any more, also while a claim keeps its head.
	for (const TCHAR* Kind : {Part::Saved, Part::Forks}) Retention::Drop(C, Feature, Kind, Budget, [&](const FString& Key, const FRow&) { return Ended.Contains(Of(Key)); });
	// A run may last as long as its world. What is finished in it leaves in the same way.
	Retention::Drop(C, Feature, Part::Matches, Budget, [&](const FString& Key, const FRow&)
	{
		FString Rest, Bracket, Name;
		const FString Run = Split(Key, Rest);
		if (Ended.Contains(Run) || !Rest.Split(TEXT("/"), &Bracket, &Name)) return true;
		const FHeld B = PartOf(*C.Root, Part::Brackets, Run, Bracket);
		return !B || Retention::Ended(*B, Before);
	});
	Retention::Drop(C, Feature, Part::Brackets, Budget, [&](const FString& Key, const FRow& Row)
	{
		FString Rest;
		const FString Run = Split(Key, Rest);
		return (Ended.Contains(Run) || Retention::Ended(Row, Before)) && !PartsOf(*C.Root, Part::Matches, Run).ContainsByPredicate([&Rest](const FString& Match) { return Match.StartsWith(Rest + TEXT("/"), ESearchCase::CaseSensitive); });
	});
	Retention::Drop(C, Feature, Part::Returns, Budget, [&](const FString& Key, const FRow& Row) { return Gone.Contains(Of(Key)) || Retention::Ended(Row, Before) || (Ended.Contains(Of(Key)) && Forgotten(*C.Root, Of(Key), C.Now)); });
	for (const TCHAR* Kind : {Part::Lots, Part::Awards}) Retention::Drop(C, Feature, Kind, Budget, [&](const FString& Key, const FRow& Row) { return Gone.Contains(Of(Key)) || Retention::Ended(Row, Before); });
	Retention::Drop(C, Feature, Part::Falls, Budget, [&](const FString& Key, const FRow& Row) { return Gone.Contains(Of(Key)) || Retention::Ended(Row, Before, TEXT("at")); });
	Retention::Drop(C, Feature, Part::Rounds, Budget, [&](const FString& Key, const FRow& Row)
	{
		if (Gone.Contains(Of(Key))) return true;
		const FRow* Index = Obj(Row, TEXT("stakes"));
		const FRow* Stakes = Family(*C.Root, TEXT("stakes"));
		if (!Retention::Ended(Row, Before) || Bool(Row, TEXT("sponsor_due"))) return false;
		if (Index && Stakes) for (const auto& Pair : Index->Values) if (Stakes->HasField(Pair.Key)) return false;
		return true;
	});
	Retention::Drop(C, Feature, Part::Members, Budget, [&](const FString& Key, const FRow& Row)
	{
		FString Rest;
		const FString Run = Split(Key, Rest);
		return Gone.Contains(Run) || (Retention::Ended(Row, Before) && !Needed(*C.Root, Run, Rest, Row));
	});
	Retention::Drop(C, Feature, TEXT("plans"), Budget, [&](const FString& Key, const FRow&) { return Gone.Contains(Key); });
	// The head goes last. A page that ends in between finds the run again.
	Retention::Drop(C, Feature, TEXT("runs"), Budget, [&](const FString& Key, const FRow&)
	{
		if (!Gone.Contains(Key)) return false;
		for (const TCHAR* Kind : {Part::Saved, Part::Forks, Part::Brackets, Part::Matches, Part::Falls, Part::Lots, Part::Awards, Part::Returns, Part::Rounds, Part::Members}) if (PartsOf(*C.Root, Kind, Key).Num()) return false;
		const FRow* Plans = Family(*C.Root, TEXT("plans"));
		return !Plans || !Plans->HasField(Key);
	});
}

void RegisterCare()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_provider"), &Provider, TEXT("host provider:id version:count? missing:bool? capabilities:object? owner:id? cost:count? on_checkpoint:steps? on_restore:steps? on_end:steps?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_recover"), &Recover, TEXT("host limit:count? > settled:int blocked:int more:bool"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_retry"), &Retry, TEXT("host run:id forfeit:bool? claims:bool? > count:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_rebind"), &Rebind, TEXT("host run:id epoch:int authority:text > epoch:int"));
}
}
