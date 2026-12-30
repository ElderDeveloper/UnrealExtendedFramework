// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationScenes.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationUpkeep.h"

// A happening starts scenes by itself: at an event with a key, or in a fixed rhythm. It knows how often it may
// run at once, how long it rests afterwards and which scenes it can choose from.
namespace ESG::Simulation
{
static constexpr int32 MaxKeys = 256;

static const FRow* SpecOf(const FRow& Root, const FRow& Happening)
{
	int64 Version = Int(Happening, TEXT("use_version"));
	return Defined(Root, TEXT("happening"), Str(Happening, TEXT("use")), Version);
}

FString BadHappening(const FRow& Spec)
{
	const FRow* Scenes = Obj(Spec, TEXT("scenes"));
	bool bValid = OnlyFields(Spec, {TEXT("event"), TEXT("filter"), TEXT("per"), TEXT("every"), TEXT("from"), TEXT("until"), TEXT("missed"), TEXT("cooldown"), TEXT("concurrency"), TEXT("chance"),
			TEXT("scenes"), TEXT("chain"), TEXT("cast"), TEXT("within"), TEXT("start_when")}) &&
		OptionalIds(Spec, {TEXT("event"), TEXT("missed")}) && OptionalFields(Spec, EJson::Object, {TEXT("filter"), TEXT("scenes"), TEXT("cast")}) && OptionalFields(Spec, EJson::String, {TEXT("per")}) &&
		OptionalIntegers(Spec, {TEXT("every"), TEXT("within")}, 1, LastTick) && OptionalIntegers(Spec, {TEXT("from"), TEXT("until"), TEXT("cooldown")}, 0, LastTick) &&
		OptionalIntegers(Spec, {TEXT("concurrency")}, 1, 64) && OptionalIntegers(Spec, {TEXT("chance")}, 0, 1000000) && Spec.HasField(TEXT("scenes")) != Spec.HasField(TEXT("chain")) &&
		Spec.HasField(TEXT("event")) != Spec.HasField(TEXT("every")) && IdList(Spec, TEXT("chain")) && Arr(Spec, TEXT("chain")).Num() <= 16 &&
		(!Spec.HasField(TEXT("missed")) || Str(Spec, TEXT("missed")) == TEXT("latest") || Str(Spec, TEXT("missed")) == TEXT("replay"));
	bValid = bValid && (Scenes ? Scenes->Values.Num() > 0 && Scenes->Values.Num() <= 32 : Arr(Spec, TEXT("chain")).Num() > 0);
	if (bValid && Scenes)
		for (const auto& Pair : Scenes->Values)
		{
			const FRow* One = AsRow(Pair.Value);
			bValid = bValid && Id(FString(*Pair.Key)) && One && OptionalIds(*One, {TEXT("use")}) && OptionalIntegers(*One, {TEXT("weight")}, 0, 1000000) && OnlyFields(*One, {TEXT("use"), TEXT("weight"), TEXT("when")});
		}
	return bValid ? BadCast(Spec) : TEXT("bad_happening");
}

static FString TriggerOf(const FString& Key) { return TEXT("sim_happen_") + Digest(Key); }

bool StopTrigger(FContext& C, const FString& Key)
{
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	const FRow* Triggers = Rules ? Obj(*Rules, TEXT("triggers")) : nullptr;
	if (!Triggers || !Triggers->HasField(TriggerOf(Key))) return true;
	FRow Stop;
	Stop.SetStringField(TEXT("trigger"), TriggerOf(Key));
	Stop.SetBoolField(TEXT("forfeit"), true);
	return C.Run(TEXT("rule_trigger_stop"), Stop);
}

bool StopHappening(FContext& C, const FString& Key)
{
	if (!StopTrigger(C, Key)) return false;
	DropRow(C, TEXT("happenings"), Key);
	return true;
}

static bool Happening(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("happening")), Op = Str(A, TEXT("action"), TEXT("start"));
	const FRow* Old = Find(*C.Root, TEXT("happenings"), Key);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Id(Key) || (Op != TEXT("start") && Op != TEXT("stop"))) return C.Fail(TEXT("invalid_happening"));
	if (Op == TEXT("stop"))
	{
		if (!Old) return C.Fail(TEXT("unknown_happening"));
		if (!StopHappening(C, Key)) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("next"), -1);
		return true;
	}
	int64 Version = Int(A, TEXT("use_version"));
	const FString Use = Str(A, TEXT("use"), Key);
	const FRow* Spec = Defined(*C.Root, TEXT("happening"), Use, Version);
	if (!Spec) return C.Fail(TEXT("unknown_definition"));
	if (!Old && IsRetired(*C.Root, TEXT("happening"), Use)) return C.Fail(TEXT("retired_definition"));
	const auto Pinned = Clone(*Spec);
	const FRow* Past = Old ? SpecOf(*C.Root, *Old) : nullptr;
	// The days that nobody has watched yet still count while the rhythm is the same.
	const bool bSameRhythm = Past && Int(*Past, TEXT("every")) == Int(*Pinned, TEXT("every")) && Int(*Past, TEXT("from")) == Int(*Pinned, TEXT("from"));
	const int64 Owed = bSameRhythm ? Int(*Old, TEXT("next"), -1) : -1;
	// Starting again with a newer version keeps what is running, its count and its rests.
	auto Row = Old ? Clone(*Old) : MakeShared<FRow>();
	Row->SetStringField(TEXT("use"), Use);
	Row->SetNumberField(TEXT("use_version"), Version);
	Row->SetStringField(TEXT("issuer"), C.Issuer);
	if (!Row->HasField(TEXT("seed"))) Row->SetNumberField(TEXT("seed"), int64(C.Random(TEXT("happening|") + Key + TEXT("|") + LexToString(C.Now)) * 2147483647.));
	Row->RemoveField(TEXT("next"));
	if (const int64 Every = Int(*Pinned, TEXT("every")); Every > 0)
	{
		const int64 From = Int(*Pinned, TEXT("from")), Passed = C.Now > From ? (C.Now - From + Every - 1) / Every : 0;
		const int64 First = Owed >= 0 ? Owed : From + Passed * Every;
		if (First < Int(*Pinned, TEXT("until"), LastTick)) Row->SetNumberField(TEXT("next"), First);
	}
	Recover(*Row);
	PutRow(C, TEXT("happenings"), Key, Row);
	if (Pinned->HasField(TEXT("event")))
	{
		const FRow* Rules = Obj(*C.Root, TEXT("rules"));
		const FRow* Triggers = Rules ? Obj(*Rules, TEXT("triggers")) : nullptr;
		const FRow* Before = Triggers ? Obj(*Triggers, TriggerOf(Key)) : nullptr;
		auto Start = MakeShared<FRow>();
		Start->SetStringField(TEXT("do"), TEXT("simulation_happen"));
		Start->SetStringField(TEXT("happening"), Key);
		if (Pinned->HasField(TEXT("per"))) Start->SetStringField(TEXT("key"), TEXT("@event.") + Str(*Pinned, TEXT("per")));
		// A described role may name somebody from the event, such as "@event.actor".
		if (Obj(*Pinned, TEXT("cast"))) Start->SetField(TEXT("cast"), Pinned->TryGetField(TEXT("cast")));
		FRow Trigger;
		Trigger.SetStringField(TEXT("trigger"), TriggerOf(Key));
		Trigger.SetStringField(TEXT("event"), Str(*Pinned, TEXT("event")));
		Trigger.SetNumberField(TEXT("revision"), Before ? Int(*Before, TEXT("revision")) : 0);
		if (Obj(*Pinned, TEXT("filter"))) Trigger.SetField(TEXT("filter"), Pinned->TryGetField(TEXT("filter")));
		Trigger.SetStringField(TEXT("holder"), TEXT("scope"));
		Trigger.SetStringField(TEXT("repeat"), TEXT("always"));
		Trigger.SetArrayField(TEXT("actions"), {MakeShared<FJsonValueObject>(Start)});
		if (!C.Run(TEXT("rule_trigger"), Trigger)) return false;
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("next"), Int(*Row, TEXT("next"), -1));
	C.Output->SetNumberField(TEXT("use_version"), Version);
	return C.Error.IsEmpty();
}

bool AdoptHappening(FContext& C, const FString& Key)
{
	const auto Row = Hold(*C.Root, TEXT("happenings"), Key);
	if (!Row) return true;
	FRow Again;
	Again.SetStringField(TEXT("happening"), Key);
	Again.SetStringField(TEXT("use"), Str(*Row, TEXT("use")));
	TGuardValue<FString> Origin(C.Issuer, Str(*Row, TEXT("issuer"), C.Issuer));
	return Happening(C, Again);
}

bool RestartTrigger(FContext& C, const FString& Key)
{
	const auto Row = Hold(*C.Root, TEXT("happenings"), Key);
	const FRow* Spec = Row ? SpecOf(*C.Root, *Row) : nullptr;
	return !Spec || !Spec->HasField(TEXT("event")) || AdoptHappening(C, Key);
}

static bool Skip(FContext& C, const FString& Key, const FString& Occasion, const FString& Reason)
{
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("happening"), Key);
	if (!Occasion.IsEmpty()) Event->SetStringField(TEXT("key"), Occasion);
	Event->SetStringField(TEXT("reason"), Reason);
	Report(C, TEXT("simulation_happening_skipped"), Event, C.Request);
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("started"), false);
	C.Output->SetStringField(TEXT("reason"), Reason);
	return C.Error.IsEmpty();
}

/** Start one scene of a happening. Link is its place in the chain. */
static bool BeginScene(FContext& C, const FString& Key, const FString& Occasion, const FString& Use, const FRow* Cast, int64 Link, FString& Refusal)
{
	const auto Row = Hold(*C.Root, TEXT("happenings"), Key);
	const FRow* Spec = SpecOf(*C.Root, *Row);
	const int64 Number = Int(*Row, TEXT("scenes")) + 1;
	// A happening that was stopped and begins again counts from the start, but its earlier scenes may still be known.
	const FString Scene = NextName(*C.Root, TEXT("scenes"), Key.Left(40) + TEXT("_") + Digest(Key).Left(6), Number);
	FRow Input;
	Input.SetStringField(TEXT("scene"), Scene);
	Input.SetStringField(TEXT("use"), Use);
	// The happening may give its scenes less or more time than they ask for. Without a word from either it is ten minutes.
	int64 Newest = 0;
	const FRow* Described = Defined(*C.Root, TEXT("scene"), Use, Newest);
	if (Spec && Spec->HasField(TEXT("within"))) Input.SetField(TEXT("within"), Spec->TryGetField(TEXT("within")));
	else if (!Described || !Described->HasField(TEXT("within"))) Input.SetNumberField(TEXT("within"), 600000);
	Input.SetStringField(TEXT("happening"), Key);
	if (!Occasion.IsEmpty()) Input.SetStringField(TEXT("key"), Occasion);
	Input.SetNumberField(TEXT("link"), Link);
	if (Cast) Input.SetObjectField(TEXT("cast"), Clone(*Cast));
	Edit(C, TEXT("happenings"), Key).SetNumberField(TEXT("scenes"), Number);
	Ensure(Edit(C, TEXT("happenings"), Key), TEXT("running")).SetStringField(Scene, Occasion);
	TGuardValue<FString> Origin(C.Issuer, Str(*Row, TEXT("issuer"), C.Issuer));
	if (!C.Attempt([&] { FString Why; return StartScene(C, Input, Why) || C.Fail(Why); }, Refusal))
	{
		FRow& Left = Edit(C, TEXT("happenings"), Key);
		Ensure(Left, TEXT("running")).RemoveField(Scene);
		Left.SetNumberField(TEXT("scenes"), Number - 1);
		return false;
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("started"), true);
	C.Output->SetStringField(TEXT("scene"), Scene);
	return true;
}

static bool Occur(FContext& C, const FString& Key, const FString& Occasion, const FRow* Cast)
{
	const auto Row = Hold(*C.Root, TEXT("happenings"), Key);
	const FRow* Known_ = SpecOf(*C.Root, *Row);
	if (!Known_) return C.Fail(TEXT("unknown_definition"));
	const auto Spec = Clone(*Known_);
	const FString Mark = Occasion.IsEmpty() ? FString(TEXT("all")) : Occasion;
	const int64 Rest = Int(*Spec, TEXT("cooldown")), Count = Int(*Row, TEXT("count")) + 1;
	const FString Stream = C.Scope + TEXT("|happening|") + Key + TEXT("|") + LexToString(Int(*Row, TEXT("seed"))) + TEXT("|") + LexToString(Count);
	const FOccasion Fate(C, FString::Printf(TEXT("sim|happening|%s|%lld|%lld"), *Key, Int(*Row, TEXT("seed")), Count));
	const FRow *Last = Obj(*Row, TEXT("last")), *Running = Obj(*Row, TEXT("running"));
	Edit(C, TEXT("happenings"), Key).SetNumberField(TEXT("count"), Count);
	if (Last && Last->HasField(Mark) && C.Now < Int(*Last, Mark) + Rest) return Skip(C, Key, Occasion, TEXT("cooldown"));
	if (Running && Running->Values.Num() >= Int(*Spec, TEXT("concurrency"), 1)) return Skip(C, Key, Occasion, TEXT("already_running"));
	if (Overloaded(C)) return Skip(C, Key, Occasion, TEXT("overloaded"));
	FRow Names;
	Names.SetStringField(TEXT("happening"), Key);
	if (!Occasion.IsEmpty()) Names.SetStringField(TEXT("key"), Occasion);
	const EPass Pass = Test(C, *Spec, TEXT("start_when"), Names, TEXT("start"));
	if (!C.Error.IsEmpty()) return false;
	if (Pass != EPass::Yes) return Skip(C, Key, Occasion, Pass == EPass::No ? TEXT("blocked") : TEXT("unknown"));
	if (Draw(Stream + TEXT("|chance")) >= Int(*Spec, TEXT("chance"), 1000000)) return Skip(C, Key, Occasion, TEXT("no_chance"));
	const FRow* Wanted = Cast ? Cast : Obj(*Spec, TEXT("cast"));
	FString Refusal = TEXT("no_scene");
	bool bStarted = false;
	if (const auto& Chain = Arr(*Spec, TEXT("chain")); Chain.Num()) bStarted = BeginScene(C, Key, Occasion, TextOf(Chain[0]), Wanted, 0, Refusal);
	else if (const FRow* Choices = Obj(*Spec, TEXT("scenes")))
	{
		const FRow& Scenes = *Choices;
		TMap<FString,int32> Weights;
		for (const FString& Name : SortedKeys(Scenes))
		{
			if (!Obj(Scenes, Name)) continue;
			const EPass Open = Test(C, *Obj(Scenes, Name), TEXT("when"), Names, TEXT("scene|") + Name);
			if (!C.Error.IsEmpty()) return false;
			if (Open == EPass::Yes) Weights.Add(Name, int32(Int(*Obj(Scenes, Name), TEXT("weight"), 1)));
		}
		// A scene that finds no cast makes room for the others.
		for (int32 Try = 0; !bStarted && Weights.Num() && Try < 4; ++Try)
		{
			const FString Name = Pick(Weights, Stream + TEXT("|scene|") + LexToString(Try));
			if (Name.IsEmpty()) break;
			bStarted = BeginScene(C, Key, Occasion, Str(*Obj(Scenes, Name), TEXT("use"), Name), Wanted, 0, Refusal);
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			Weights.Remove(Name);
		}
	}
	if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
	if (!bStarted) return Skip(C, Key, Occasion, Refusal);
	// The first steps of the scene may have ended the happening itself.
	if (!Find(*C.Root, TEXT("happenings"), Key)) return true;
	const auto Output = C.Output;
	FRow& Marks = Ensure(Edit(C, TEXT("happenings"), Key), TEXT("last"));
	if (Rest)
	{
		// Keep only the rests that still count.
		FString First;
		for (const FString& Old : SortedKeys(Marks))
			if (Int(Marks, Old) + Rest <= C.Now) Marks.RemoveField(Old);
			else if (First.IsEmpty() || Int(Marks, Old) < Int(Marks, First)) First = Old;
		if (Marks.Values.Num() >= MaxKeys) Marks.RemoveField(First);
		Marks.SetNumberField(Mark, C.Now);
	}
	C.Output = Output;
	return true;
}

static bool Happen(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("happening")), Occasion = Str(A, TEXT("key"));
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Find(*C.Root, TEXT("happenings"), Key)) return C.Fail(TEXT("unknown_happening"));
	if (!OptionalIds(A, {TEXT("key")}) || !OptionalFields(A, EJson::Object, {TEXT("cast")})) return C.Fail(TEXT("invalid_happening"));
	return Occur(C, Key, Occasion, Obj(A, TEXT("cast")));
}

int64 HappeningDue(const FRow& Happening) { return Happening.HasField(TEXT("next")) && !IsHeld(Happening) ? NotBefore(Happening, Int(Happening, TEXT("next"))) : -1; }

bool SettleHappening(FContext& C, const FString& Key)
{
	const int64 Through = Present(C);
	const auto Row = Hold(*C.Root, TEXT("happenings"), Key);
	const FRow* Spec = SpecOf(*C.Root, *Row);
	const int64 Every = Spec ? Int(*Spec, TEXT("every")) : 0, Until = Spec ? Int(*Spec, TEXT("until"), LastTick) : 0;
	if (Every <= 0) return C.Fail(TEXT("unknown_definition"));
	const int64 Tick = Int(*Row, TEXT("next"));
	FRow& Next = Edit(C, TEXT("happenings"), Key);
	if (const int64 Skipped = FMath::Min(Through, Until - 1) - Tick; Str(*Spec, TEXT("missed"), TEXT("latest")) == TEXT("latest") && Skipped >= Every)
	{
		// Nobody misses the market days of a world that was asleep. Only the latest one takes place, and it waits for its
		// turn. Until then its people live through the days before.
		Next.SetNumberField(TEXT("next"), Tick + Skipped / Every * Every);
		return C.Error.IsEmpty();
	}
	if (Tick + Every < Until) Next.SetNumberField(TEXT("next"), Tick + Every);
	else Next.RemoveField(TEXT("next"));
	Recover(Next);
	TGuardValue<int64> Stamp(C.Now, Tick);
	return Occur(C, Key, FString(), nullptr);
}

void HappeningEnded(FContext& C, const FString& Scene, const FRow& Record)
{
	const FString Key = Str(Record, TEXT("happening"));
	const auto Row = Key.IsEmpty() ? nullptr : Hold(*C.Root, TEXT("happenings"), Key);
	if (!Row) return;
	FRow& Left = Edit(C, TEXT("happenings"), Key);
	Ensure(Left, TEXT("running")).RemoveField(Scene);
	const FRow* Spec = SpecOf(*C.Root, *Row);
	const int64 Link = Int(Record, TEXT("link")) + 1;
	const auto& Chain = Spec ? Arr(*Spec, TEXT("chain")) : Arr(FRow(), TEXT("chain"));
	if (Str(Record, TEXT("state")) != TEXT("answered") || !Chain.IsValidIndex(int32(Link))) return;
	// The next scene keeps the people of this one, role by role.
	auto Cast = Obj(*Spec, TEXT("cast")) ? Clone(*Obj(*Spec, TEXT("cast"))) : MakeShared<FRow>();
	if (const FRow* Before = Obj(Record, TEXT("cast")))
		for (const auto& Pair : Before->Values)
		{
			auto Same = MakeShared<FRow>();
			Same->SetField(TEXT("person"), Pair.Value);
			Cast->SetObjectField(Pair.Key, Same);
		}
	const FString Use = TextOf(Chain[int32(Link)]);
	FString Refusal;
	const auto Output = C.Output;
	if (!BeginScene(C, Key, Str(Record, TEXT("key")), Use, &*Cast, Link, Refusal)) Skip(C, Key, Str(Record, TEXT("key")), Refusal);
	C.Output = Output;
}

bool RegisterHappenings()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_happening"), &ESG::Simulation::Happening, TEXT("host happening:id action:start|stop? use:id? use_version:count? > next:int use_version:int?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_happen"), &ESG::Simulation::Happen, TEXT("host happening:id key:id? cast:object? > started:bool scene:id? reason:id?"));
	return true;
}
}
