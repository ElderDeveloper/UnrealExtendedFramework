// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
using namespace ESG::World;

FRow& Table(FContext& C, const FString& Name)
{
	return Ensure(C.State(TEXT("director")), Name);
}

bool Current(FContext& C, const FRow& S, const FRow& A)
{
	if (S.HasField(TEXT("session")) && Str(S,TEXT("session")) != Str(A,TEXT("session")))
		return C.Fail(TEXT("stale_session"));
	if (Bool(S,TEXT("suspended"))) return C.Fail(TEXT("provider_missing"));
	return true;
}

static void Position(FContext& C, FRow& S, const FString& Source, int64 Through)
{
	S.SetNumberField(TEXT("cursor"),Through);
	Ensure(C.State(TEXT("rules")),TEXT("readers")).SetNumberField(TEXT("director/")+Source,Through);
}

static bool Start(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("source"));
	FRow& Sources = Table(C, TEXT("sources"));
	const int64 Chance = Int(A, TEXT("chance"), 1000000);
	const auto Lifetime = Str(A,TEXT("lifetime"),TEXT("durable"));
	if (!Id(Key) || Sources.HasField(Key) || Chance < 0 || Chance > 1000000 || !Positive(A, TEXT("threshold"), 1)
		|| !OptionalIds(A,{TEXT("lifetime"),TEXT("session"),TEXT("event"),TEXT("provider")}) ||
		(Lifetime != TEXT("durable") && Lifetime != TEXT("transient") && Lifetime != TEXT("rebuildable")) ||
		(Lifetime == TEXT("transient") && !A.HasField(TEXT("session"))) ||
		!OptionalIntegers(A,{TEXT("seed"),TEXT("cooldown"),TEXT("warning"),TEXT("intensity")},0) ||
		!OptionalIntegers(A,{TEXT("chance")},0,1000000) || !Positive(A,TEXT("max_fires"),1) || !Positive(A,TEXT("attempts_per_pass"),1,128) ||
		(A.HasField(TEXT("provider")) != A.HasField(TEXT("version"))) || !Positive(A,TEXT("version"),1) ||
		!OptionalFields(A,EJson::Object,{TEXT("pool"),TEXT("filter"),TEXT("rewards")}) ||
		(A.HasField(TEXT("filter")) && !A.HasField(TEXT("event")))
		|| Int(A, TEXT("cooldown")) < 0 || Int(A, TEXT("cooldown")) > MAX_int32 || Int(A, TEXT("warning")) < 0 || Int(A, TEXT("warning")) > MAX_int32)
		return C.Fail(TEXT("invalid_source"));
	FRow& S = Ensure(Sources, Key);
	S.SetObjectField(TEXT("definition"), Clone(A));
	if (const auto* Rewards = Obj(A,TEXT("rewards")))
	{
		for (const auto& Pair : Rewards->Values)
			if (!Id(Pair.Key) || Arr(*Rewards,Pair.Key).IsEmpty() || Arr(*Rewards,Pair.Key).Num()>64)
				return C.Fail(TEXT("invalid_reward"));
	}
	S.SetStringField(TEXT("lifetime"),Lifetime);
	if (A.HasField(TEXT("session"))) S.SetStringField(TEXT("session"),Str(A,TEXT("session")));
	if (A.HasField(TEXT("event"))) Position(C,S,Key,Int(C.State(TEXT("rules")),TEXT("seq"))+C.Events.Num());
	S.SetStringField(TEXT("state"), TEXT("open"));
	S.SetNumberField(TEXT("intensity"), Int(A, TEXT("intensity"), 1000));
	S.SetNumberField(TEXT("started"), C.Now);
	S.SetNumberField(TEXT("revision"), 1);
	if (!InitializeTiming(C,S,A)) return false;
	if (const FRow* Pool = Obj(A, TEXT("pool")))
	{
		TMap<FString, int32> Weights;
		for (const auto& Pair : Pool->Values)
		{
			const int64 Weight = Positive(*Pool, Pair.Key, 0, 1000000);
			if (!Id(Pair.Key) || !Weight || Weights.Num() >= 128) return C.Fail(TEXT("invalid_pool"));
			Weights.Add(Pair.Key, static_cast<int32>(Weight));
		}
		const int64 Count = Positive(A, TEXT("draws"), 1, Weights.Num());
		if (!Count) return C.Fail(TEXT("invalid_draw_count"));
		for (int32 I = 0; I < Count; ++I)
		{
			const FString Picked = Pick(Weights, C.Scope + TEXT("|") + Key + TEXT("|") + LexToString(Int(A, TEXT("seed"))) + TEXT("|pool|") + LexToString(I));
			Ensure(S, TEXT("armed")).SetNumberField(Picked, I + 1);
			Weights.Remove(Picked);
		}
	}
	C.Output = Clone(S);
	return true;
}

bool RecordTrigger(FContext& C, const FRow& A, bool FromReader)
{
	const FString Key = Str(A, TEXT("source"));
	const FString Occurrence = Str(A, TEXT("occurrence"));
	FRow& Sources = Table(C, TEXT("sources"));
	if (!Obj(Sources, Key) || !Id(Occurrence)) return C.Fail(TEXT("invalid_occurrence"));
	FRow& S = Ensure(Sources, Key);
	if (!Current(C,S,A)) return false;
	if (!FromReader && (S.HasField(TEXT("cursor")) || Occurrence.StartsWith(TEXT("ledger_")) ||
		Occurrence.StartsWith(TEXT("timer_")) || Occurrence.StartsWith(TEXT("region_")))) return C.Fail(TEXT("event_required"));
	FRow& Decisions = Ensure(S, TEXT("decisions"));
	if (const FRow* Prior = Obj(Decisions, Occurrence))
	{
		if (!Str(*Prior, TEXT("intent")).Equals(Json(A))) return C.Fail(TEXT("occurrence_conflict"));
		C.Output = Clone(*Prior);
		return true;
	}
	if (!OpenAt(S,C.Now)) return C.Fail(TEXT("source_closed"));
	const FRow& D = Ensure(S, TEXT("definition"));
	const int64 Threshold = Positive(D, TEXT("threshold"), 1);
	const int64 Amount = Int(A, TEXT("amount"), A.HasField(TEXT("amount")) ? -1 : 1);
	if (Amount < 0 || Amount > MAX_int32 || !Threshold) return C.Fail(TEXT("bad_progress"));
	const int64 Cooldown = Int(D, TEXT("cooldown"));
	int64 Progress = Int(S, TEXT("progress"));
	int64 Attempts = Int(S, TEXT("attempts"));
	int64 Fires = Int(S, TEXT("fires"));
	int64 Next = Int(S, TEXT("next"));
	const int64 Limit = Positive(D, TEXT("max_fires"), MAX_int32);
	const int64 Budget = Positive(D, TEXT("attempts_per_pass"), 32, 128);
	const FRow* Armed = Obj(S, TEXT("armed"));
	if (C.Now >= Next && Fires < Limit && (!Armed || Armed->HasField(Str(A, TEXT("child")))))
	{
		if (Progress > MAX_int32 - Amount) return C.Fail(TEXT("progress_overflow"));
		Progress += Amount;
		for (int32 I = 0; I < Budget && Progress >= Threshold && Fires < Limit; ++I)
		{
			Progress -= Threshold;
			const FString Stream = C.Scope + TEXT("|") + Key + TEXT("|") + LexToString(Int(D, TEXT("seed"))) + TEXT("|") + Occurrence + TEXT("|chance|") + LexToString(++Attempts);
			if (Draw(Stream) >= Int(D, TEXT("chance"), 1000000)) continue;
			const FString Warning = FString::Printf(TEXT("fire_%lld"), ++Fires);
			if (C.Now > 9007199254740991LL - FMath::Max(Cooldown,Int(D,TEXT("warning")))) return C.Fail(TEXT("clock_overflow"));
			FRow& W = Ensure(Ensure(S, TEXT("warnings")), Warning);
			W.SetObjectField(TEXT("context"), Clone(A));
			W.SetNumberField(TEXT("due"), C.Now + Int(D, TEXT("warning")));
			W.SetStringField(TEXT("fire"), Warning);
			C.Emit(TEXT("encounter_scheduled"), W);
			Next = C.Now + Cooldown;
			if (Cooldown) break;
		}
	}
	FRow& Result = Ensure(Decisions, Occurrence);
	S.SetNumberField(TEXT("next"), Next);
	S.SetNumberField(TEXT("progress"), Progress);
	S.SetNumberField(TEXT("attempts"), Attempts);
	S.SetNumberField(TEXT("fires"), Fires);
	Result.SetStringField(TEXT("intent"), Json(A));
	Result.SetNumberField(TEXT("attempts"), Attempts);
	Result.SetNumberField(TEXT("fires"), Fires);
	Result.SetNumberField(TEXT("progress"), Progress);
	C.Output = Clone(Result);
	return true;
}

static bool Trigger(FContext& C, const FRow& A) { return RecordTrigger(C,A,false); }

static bool Poll(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("source"));
	auto& Sources = Table(C,TEXT("sources"));
	if (!Obj(Sources,Key)) return C.Fail(TEXT("unknown_source"));
	auto& S = Ensure(Sources,Key);
	if (!Current(C,S,A) || Str(S,TEXT("state")) != TEXT("open") || !S.HasField(TEXT("cursor"))) return C.Fail(TEXT("source_closed"));
	const auto& D = *Obj(S,TEXT("definition"));
	const auto& Rules = C.State(TEXT("rules"));
	const auto* History = Obj(Rules,TEXT("history"));
	const int64 Cursor = Int(S,TEXT("cursor")), Limit = Positive(A,TEXT("limit"),32,128);
	if (!Limit || Cursor < Int(Rules,TEXT("trimmed")) || Cursor > Int(Rules,TEXT("seq"))) return C.Fail(TEXT("history_unavailable"));
	const int64 Through = FMath::Min(Cursor+Limit,Int(Rules,TEXT("seq")));
	int32 Matched = 0;
	for (int64 I=Cursor+1; I<=Through; ++I)
	{
		const auto* Event = History ? Obj(*History,LexToString(I)) : nullptr;
		if (!Event) return C.Fail(TEXT("history_unavailable"));
		if (Str(*Event,TEXT("event")) != Str(D,TEXT("event"))) continue;
		bool Matches = true;
		if (const auto* Filter = Obj(D,TEXT("filter")))
			for (const auto& Pair : Filter->Values)
			{
				const auto Value = Event->TryGetField(Pair.Key);
				if (!Value || !FJsonValue::CompareEqual(*Value,*Pair.Value)) { Matches = false; break; }
			}
		if (!Matches) continue;
		FRow Input;
		Input.SetStringField(TEXT("source"),Key);
		Input.SetStringField(TEXT("occurrence"),TEXT("ledger_")+LexToString(I));
		Input.SetStringField(TEXT("session"),Str(S,TEXT("session")));
		Input.SetStringField(TEXT("child"),Str(*Event,TEXT("child")));
		Input.SetNumberField(TEXT("amount"),Int(*Event,TEXT("amount"),Event->HasField(TEXT("amount")) ? -1 : 1));
		Input.SetObjectField(TEXT("payload"),Clone(*Event));
		if (!RecordTrigger(C,Input,true)) return false;
		++Matched;
	}
	Position(C,S,Key,Through);
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("through"),Through);
	C.Output->SetNumberField(TEXT("matched"),Matched);
	C.Output->SetNumberField(TEXT("attempts"),Int(S,TEXT("attempts")));
	C.Output->SetNumberField(TEXT("fires"),Int(S,TEXT("fires")));
	C.Output->SetNumberField(TEXT("progress"),Int(S,TEXT("progress")));
	C.Output->SetBoolField(TEXT("more"),Through<Int(Rules,TEXT("seq")));
	return true;
}

static bool SetIntensity(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("source"));
	FRow& Sources = Table(C, TEXT("sources"));
	if (!Obj(Sources, Key) || Int(A, TEXT("intensity"), -1) < 0 || Int(A, TEXT("intensity")) > 1000000) return C.Fail(TEXT("bad_source"));
	FRow& S = Ensure(Sources, Key);
	if (!Current(C,S,A)) return false;
	if (Str(S, TEXT("state")) != TEXT("open") || Int(S, TEXT("revision")) != Int(A, TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	S.SetNumberField(TEXT("intensity"), Int(A, TEXT("intensity")));
	S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
	C.Output = Clone(S);
	return true;
}

static bool Capacity(FContext& C, const FRow& A)
{
	const FString Bucket = Str(A, TEXT("bucket"));
	FRow& Bank = Table(C, Bool(A, TEXT("permit")) ? TEXT("permits") : TEXT("population"));
	int64 Limit = Int(A, TEXT("capacity"), -1);
	int64 Bonus = 0;
	if (const FRow* Bonuses = Obj(A, TEXT("bonuses")))
	{
		for (const auto& Pair : Bonuses->Values) Bonus = FMath::Max(Bonus, Positive(*Bonuses, Pair.Key));
	}
	if (Limit < 0 || Limit > MAX_int32 || !Allocation::Configure(Bank, Bucket, Int(A, TEXT("generation"), 1), Limit + Bonus))
		return C.Fail(TEXT("invalid_capacity"));
	C.Output->SetNumberField(TEXT("used"), Allocation::Load(Bank, Bucket));
	C.Output->SetNumberField(TEXT("capacity"), Limit + Bonus);
	return true;
}

static bool Inspect(FContext& C, const FRow& A)
{
	const FString Bucket = Str(A, TEXT("bucket"));
	const FRow* B = Allocation::BucketOf(Table(C, Bool(A, TEXT("permit")) ? TEXT("permits") : TEXT("population")), Bucket);
	if (!B) return C.Fail(TEXT("unknown_bucket"));
	C.Output = Clone(*B);
	C.Output->SetNumberField(TEXT("value"), Int(*B,C.Operation == TEXT("director_capacity") ? TEXT("capacity") : TEXT("used")));
	return true;
}

// All spatial answers are captured by the host. An unloaded ground candidate
// can only hold spacing temporarily. Activation always needs current evidence.
static bool Safe(const FRow& Site, const FString& Kind, bool Hold = false)
{
	if (!Bool(Site,TEXT("safe")) || !OptionalFields(Site,EJson::Boolean,{TEXT("occupied"),TEXT("forbidden"),TEXT("in_range"),
		TEXT("protected"),TEXT("loaded"),TEXT("terrain"),TEXT("reachable"),TEXT("clear")}) ||
		Bool(Site,TEXT("occupied")) || Bool(Site,TEXT("forbidden")) || Bool(Site,TEXT("protected")) ||
		!Bool(Site,TEXT("in_range"),true)) return false;
	if (Kind == TEXT("logical")) return true;
	if (!Bool(Site,TEXT("loaded"))) return Hold && Kind == TEXT("ground") && Site.HasField(TEXT("loaded"));
	return (Kind == TEXT("air") || Bool(Site,TEXT("terrain"))) && Bool(Site,TEXT("reachable")) && Bool(Site,TEXT("clear"));
}

static bool Available(const FRow& Claims, const FString& Site, const FRow& Facts, const FString& Entry)
{
	auto Free = [&](const FString& Slot){ return !Claims.HasField(Slot) || Str(Claims,Slot) == Entry; };
	if (!Free(Site)) return false;
	for (const auto& Cell : Arr(Facts,TEXT("cells"))) if (!Free(Cell->AsString())) return false;
	return true;
}

static void Claim(FRow& Claims, const FRow& E, bool Release)
{
	const auto Key = Str(E,TEXT("entry"));
	auto Write = [&](const FString& Slot)
	{
		if (Release) { if (Str(Claims,Slot)==Key) Claims.RemoveField(Slot); }
		else Claims.SetStringField(Slot,Key);
	};
	Write(Str(E,TEXT("destination")));
	for (const auto& Cell : Arr(E,TEXT("cells"))) Write(Cell->AsString());
}

bool Candidate(FContext& C, const FRow& A, const FString& Entry, FRow& Answer)
{
	const auto Kind = Str(A,TEXT("kind"),TEXT("logical"));
	const auto* Sites = Obj(A,TEXT("sites"));
	const int64 Budget = Positive(A,TEXT("checks"),128,128);
	if (!Sites || !OptionalIds(A,{TEXT("kind")}) || !Budget ||
		(Kind != TEXT("logical") && Kind != TEXT("ground") && Kind != TEXT("air")) ||
		!OptionalFields(A,EJson::Array,{TEXT("fallback")}) || Arr(A,TEXT("fallback")).Num()>7 ||
		!OptionalIntegers(A,{TEXT("hold_ms")},1,60000)) return C.Fail(TEXT("invalid_query"));
	TArray<const FRow*> Stages{Sites};
	for (const auto& V : Arr(A,TEXT("fallback")))
	{
		if (!AsRow(V)) return C.Fail(TEXT("invalid_query"));
		Stages.Add(AsRow(V));
	}
	TSet<FString> Seen;
	for (const auto* Stage : Stages)
	{
		for (const auto& Pair : Stage->Values)
		{
			if (Seen.Contains(Pair.Key)) return C.Fail(TEXT("fallback_cycle"));
			Seen.Add(Pair.Key);
			const auto* Facts = AsRow(Pair.Value);
			if (Seen.Num()>128 || !Id(Pair.Key) || !Facts || !OptionalIntegers(*Facts,{TEXT("score")}) ||
				!IdList(*Facts,TEXT("cells")) || Arr(*Facts,TEXT("cells")).Num()>32 || !OptionalIds(*Facts,{TEXT("kind")}))
				return C.Fail(TEXT("invalid_query"));
		}
	}
	const auto& Claims = Table(C,TEXT("destinations"));
	const auto* Source = Obj(Table(C,TEXT("sources")),Str(A,TEXT("source")));
	const auto* Spent = Source ? Obj(*Source,TEXT("spent")) : nullptr;
	Answer.SetStringField(TEXT("kind"),Kind);
	int32 Checked = 0;
	for (const auto* Stage : Stages)
	{
		auto Keys = SortedKeys(*Stage);
		Keys.Sort([&](const FString& L,const FString& R)
		{
			const int64 Left = Int(*Obj(*Stage,L),TEXT("score")), Right = Int(*Obj(*Stage,R),TEXT("score"));
			return Left == Right ? L < R : Left > Right;
		});
		for (const auto& Site : Keys)
		{
			if (Checked >= Budget) { Answer.SetBoolField(TEXT("exhausted"),true); return true; }
			const auto& Facts = *Obj(*Stage,Site);
			Answer.SetNumberField(TEXT("checked"),++Checked);
			const bool Hold = Kind==TEXT("ground") && A.HasField(TEXT("hold_ms")) && !Bool(Facts,TEXT("loaded"));
			if ((Spent && Spent->HasField(Site)) || Str(Facts,TEXT("kind"),Kind) != Kind || !Available(Claims,Site,Facts,Entry) || !Safe(Facts,Kind,Hold)) continue;
			if (Hold)
			{
				if (C.Now>9007199254740991LL-Int(A,TEXT("hold_ms"))) return C.Fail(TEXT("invalid_deadline"));
				Answer.SetNumberField(TEXT("until"),C.Now+Int(A,TEXT("hold_ms")));
			}
			Answer.SetStringField(TEXT("destination"),Site);
			Answer.SetArrayField(TEXT("cells"),Arr(Facts,TEXT("cells")));
			Answer.SetBoolField(TEXT("value"),true);
			return true;
		}
	}
	return true;
}

static bool Query(FContext& C, const FRow& A)
{
	C.Output->SetBoolField(TEXT("value"),false);
	return Candidate(C,A,FString(),*C.Output);
}

bool ReserveOne(FContext& C, const FRow& A, const FString& Group)
{
	const FString Key = Str(A, TEXT("entry"));
	const FString Owner = Str(A, TEXT("source"));
	const FString Fire = Str(A, TEXT("fire"));
	FRow& Sources = Table(C, TEXT("sources"));
	FRow& Entries = Table(C, TEXT("entries"));
	if (!Id(Key) || Entries.HasField(Key) || !Obj(Sources, Owner)) return C.Fail(TEXT("entry_conflict"));
	FRow& S = Ensure(Sources, Owner);
	if (!Current(C,S,A) || !OpenAt(S,C.Now) || Int(A, TEXT("revision")) != Int(S, TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	if (Bool(S,TEXT("reconciling"))) return C.Fail(TEXT("unresolved"));
	if (!Positive(A,TEXT("quantity"),1)) return C.Fail(TEXT("invalid_quantity"));
	auto E = MakeShared<FRow>();
	if (!Fire.IsEmpty())
	{
		FRow& Warnings = Ensure(S, TEXT("warnings"));
		const FRow* W = Obj(Warnings, Fire);
		if (!W || C.Now < Int(*W, TEXT("due"))) return C.Fail(TEXT("not_due"));
		E->SetObjectField(TEXT("warning"),Clone(*W));
		Warnings.RemoveField(Fire);
	}
	if (!Candidate(C,A,Key,*E) || !E->HasField(TEXT("destination"))) return C.Fail(TEXT("no_safe_destination"));
	const FRow* Costs = Obj(A, TEXT("costs"));
	const FString Subject = Str(A, TEXT("subject"));
	if (!Costs || !Id(Subject) || !OptionalIds(A,{TEXT("participant"),TEXT("fire")})) return C.Fail(TEXT("bad_plan"));
	FRow& Bank = Table(C, TEXT("population"));
	const int64 Fence = Allocation::Reserve(Bank, Key, Owner, 9007199254740991LL, *Costs);
	if (!Fence) return C.Fail(TEXT("capacity_exceeded"));
	E->SetStringField(TEXT("entry"), Key);
	E->SetStringField(TEXT("source"), Owner);
	E->SetStringField(TEXT("subject"), Subject);
	E->SetNumberField(TEXT("quantity"),Int(A,TEXT("quantity"),1));
	E->SetStringField(TEXT("participant"), Str(A, TEXT("participant")));
	E->SetStringField(TEXT("state"), TEXT("pending"));
	E->SetNumberField(TEXT("generation"), 1);
	E->SetNumberField(TEXT("delivery"), 1);
	E->SetNumberField(TEXT("revision"), Int(S,TEXT("revision")));
	E->SetNumberField(TEXT("fence"), Fence);
	E->SetObjectField(TEXT("costs"), Clone(*Costs));
	E->RemoveField(TEXT("value"));
	if (!Group.IsEmpty()) E->SetStringField(TEXT("group"),Group);
	Claim(Table(C,TEXT("destinations")),*E,false);
	Entries.SetObjectField(Key,E);
	C.Emit(TEXT("encounter_planned"), *E);
	C.Output = Clone(*E);
	return true;
}

static bool Reserve(FContext& C,const FRow& A) { return ReserveOne(C,A,{}); }

static bool ReserveGroup(FContext& C, const FRow& A)
{
	const auto Group = Str(A,TEXT("group"));
	const auto& Members = Arr(A,TEXT("members"));
	auto& Groups = Table(C,TEXT("groups"));
	if (!Id(Group) || !Id(Str(A,TEXT("source"))) || !Positive(A,TEXT("revision")) || Groups.HasField(Group) || Members.IsEmpty() || Members.Num()>32) return C.Fail(TEXT("invalid_group"));
	auto& Joined = Ensure(Groups,Group);
	for (int32 I=0; I<Members.Num(); ++I)
	{
		if (!AsRow(Members[I])) return C.Fail(TEXT("invalid_member"));
		auto Member = Clone(*AsRow(Members[I]));
		if (Member->HasField(TEXT("fire"))) return C.Fail(TEXT("invalid_member"));
		for (auto Field : {TEXT("source"),TEXT("revision"),TEXT("session"),TEXT("participant")})
			if (A.HasField(Field)) Member->SetField(Field,A.TryGetField(Field));
		if (!I && A.HasField(TEXT("fire"))) Member->SetField(TEXT("fire"),A.TryGetField(TEXT("fire")));
		if (!ReserveOne(C,*Member,Group)) return false;
		Joined.SetStringField(Str(*Member,TEXT("entry")),Str(*C.Output,TEXT("destination")));
	}
	C.Output = Clone(Joined);
	return true;
}

static void Drain(FContext& C, const FString& Owner)
{
	FRow& S = Ensure(Table(C, TEXT("sources")), Owner);
	if (Str(S, TEXT("state")) != TEXT("draining")) return;
	for (const auto& Pair : Table(C, TEXT("entries")).Values)
	{
		const FRow* Record = AsRow(Pair.Value);
		if (Record && Str(*Record, TEXT("source")) == Owner && Str(*Record, TEXT("state")) != TEXT("retired")) return;
	}
	S.SetStringField(TEXT("state"), TEXT("closed"));
	FRow Result;
	Result.SetStringField(TEXT("source"), Owner);
	C.Emit(TEXT("encounter_settled"), Result);
}

static bool Finish(FContext& C, FRow& E, const FString& Outcome)
{
	const auto Key = Str(E,TEXT("entry")), Owner = Str(E,TEXT("source"));
	if (!Id(Outcome)) return C.Fail(TEXT("invalid_outcome"));
	auto& S = Ensure(Table(C,TEXT("sources")),Owner);
	const bool Live = Str(E,TEXT("state")) == TEXT("live");
	if (Str(E,TEXT("state")) != TEXT("away") && !Allocation::Release(Table(C,TEXT("population")),Key,Owner,Int(E,TEXT("fence"))))
		return C.Fail(TEXT("stale_charge"));
	Claim(Table(C,TEXT("destinations")),E,true);
	E.SetStringField(TEXT("state"),TEXT("retired"));
	E.SetStringField(TEXT("outcome"),Outcome);
	E.SetNumberField(TEXT("ended"),C.Now);
	if (Live && Outcome == TEXT("harvested") && Str(S,TEXT("lifetime")) == TEXT("rebuildable"))
		Ensure(S,TEXT("spent")).SetStringField(Str(E,TEXT("destination")),Key);
	const auto* Rewards = Obj(*Obj(S,TEXT("definition")),TEXT("rewards"));
	if (Live && Rewards && Rewards->HasField(Outcome) && Outcome != TEXT("cancelled") && Outcome != TEXT("expired"))
	{
		E.SetBoolField(TEXT("rewarded"),true);
		if (!Steps(C,*Rewards,Outcome)) return false;
	}
	C.Emit(TEXT("entry_retired"),E);
	Drain(C,Owner);
	return true;
}

bool Shut(FContext& C, FRow& S, const FString& Owner, bool ExpireLive)
{
	S.SetStringField(TEXT("state"),TEXT("draining"));
	if (ExpireLive) S.SetBoolField(TEXT("expired"),true);
	S.RemoveField(TEXT("warnings"));
	S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	if (S.HasField(TEXT("cursor"))) Ensure(C.State(TEXT("rules")),TEXT("readers")).RemoveField(TEXT("director/")+Owner);
	auto& Entries = Table(C,TEXT("entries"));
	for (const auto& Key : SortedKeys(Entries))
	{
		auto& E = Ensure(Entries,Key);
		if (Str(E,TEXT("source")) != Owner) continue;
		const auto Status = Str(E,TEXT("state"));
		if (Status == TEXT("pending") || Status == TEXT("away") || (ExpireLive && Status == TEXT("live")))
			if (!Finish(C,E,ExpireLive ? TEXT("expired") : TEXT("cancelled"))) return false;
	}
	Drain(C,Owner);
	C.Output = Clone(S);
	return true;
}

bool Expire(FContext& C, const FRow& A)
{
	const auto Key = Str(A,TEXT("entry"));
	auto& Entries = Table(C,TEXT("entries"));
	const auto* E = Obj(Entries,Key);
	if (!E || Str(*E,TEXT("state"))!=TEXT("pending") || Str(*E,TEXT("source"))!=Str(A,TEXT("source")) ||
		Int(A,TEXT("generation"))!=Int(*E,TEXT("generation")) || Int(A,TEXT("delivery"))!=Int(*E,TEXT("delivery")) ||
		Int(*E,TEXT("until"),MAX_int64)>C.Now) return C.Fail(TEXT("not_due"));
	if (!Current(C,Ensure(Table(C,TEXT("sources")),Str(*E,TEXT("source"))),A)) return false;
	const auto* Group = Obj(Table(C,TEXT("groups")),Str(*E,TEXT("group")));
	const auto Keys = Group ? SortedKeys(*Group) : TArray<FString>{Key};
	for (const auto& Member : Keys)
	{
		auto& Record = Ensure(Entries,Member);
		if (Str(Record,TEXT("state"))==TEXT("pending") && !Finish(C,Record,TEXT("expired"))) return false;
	}
	C.Output = Clone(*E);
	return true;
}

static bool Stop(FContext& C, const FRow& A)
{
	const FString Owner = Str(A,TEXT("source"));
	if (!Obj(Table(C,TEXT("sources")),Owner)) return C.Fail(TEXT("unknown_source"));
	auto& S = Ensure(Table(C,TEXT("sources")),Owner);
	if (!Current(C,S,A) || Str(S,TEXT("state")) != TEXT("open") || Int(S,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	return Shut(C,S,Owner,false);
}

static bool Restore(FContext& C, const FRow& A)
{
	const FString Owner = Str(A,TEXT("source")), Session = Str(A,TEXT("session"));
	if (C.bResolvedIntent || !Obj(Table(C,TEXT("sources")),Owner)) return C.Fail(TEXT("unknown_source"));
	auto& S = Ensure(Table(C,TEXT("sources")),Owner);
	auto& Retired = Ensure(S,TEXT("past_sessions"));
	if (!Id(Session) || Retired.HasField(Session) || Session == Str(S,TEXT("session")) || Str(A,TEXT("previous")) != Str(S,TEXT("session")) ||
		Int(A,TEXT("revision")) != Int(S,TEXT("revision")) || Str(S,TEXT("state")) == TEXT("closed"))
		return C.Fail(TEXT("stale_session"));
	if (S.HasField(TEXT("session"))) Retired.SetBoolField(Str(S,TEXT("session")),true);
	S.SetStringField(TEXT("session"),Session);
	S.RemoveField(TEXT("audience"));
	S.SetNumberField(TEXT("visibility"),Int(S,TEXT("visibility"))+1);
	if (!Audit(C)) return false;
	auto& Entries = Table(C,TEXT("entries"));
	for (const auto& Key : SortedKeys(Entries))
	{
		auto& E = Ensure(Entries,Key);
		if (Str(E,TEXT("source")) == Owner && Str(E,TEXT("state")) == TEXT("dispatching"))
			E.SetStringField(TEXT("state"),TEXT("unresolved"));
	}
	if (Str(S,TEXT("lifetime")) == TEXT("transient")) return Shut(C,S,Owner,true);
	const auto& D = *Obj(S,TEXT("definition"));
	const bool Missing = (D.HasField(TEXT("provider")) && (Str(D,TEXT("provider"))!=Str(A,TEXT("provider")) ||
		Int(D,TEXT("version"))!=Int(A,TEXT("version")))) || (D.HasField(TEXT("catalog")) && Int(D,TEXT("catalog"))!=Int(A,TEXT("catalog")));
	S.SetBoolField(TEXT("suspended"),Missing);
	S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	if (!Missing && !Recover(C,S,A)) return false;
	C.Output = Clone(S);
	return true;
}

enum class EBind { Realize, Replace, Cleanup };

static bool Bind(FContext& C, FRow& E, const FRow& A, EBind Mode=EBind::Realize)
{
	const bool Rebinding = Mode==EBind::Replace;
	const auto Binding = Str(A,TEXT("binding"));
	const auto Generation = Int(A,TEXT("binding_generation"),A.HasField(TEXT("binding_generation")) ? -1 : 1);
	if (!Id(Binding) || Generation < 1) return C.Fail(TEXT("unsafe_binding"));
	auto& Life = Ensure(Table(C,TEXT("bindings")),Binding);
	const auto* Previous = Obj(Table(C,TEXT("entries")),Str(Life,TEXT("entry")));
	if ((Previous && !(Rebinding && Previous==&E) &&
		(Str(*Previous,TEXT("state"))==TEXT("live") || Bool(*Previous,TEXT("cleanup_required"))) &&
		Str(*Previous,TEXT("binding"))==Binding) ||
		Generation <= Int(Life,TEXT("generation")))
		return C.Fail(TEXT("stale_binding"));
	Life.SetNumberField(TEXT("generation"),Generation);
	Life.SetStringField(TEXT("entry"),Str(E,TEXT("entry")));
	E.SetStringField(TEXT("binding"),Binding);
	E.SetNumberField(TEXT("binding_generation"),Generation);
	E.RemoveField(TEXT("until"));
	if (Mode==EBind::Cleanup)
	{
		// The old session's staging object exists. Keep both fences until
		// the provider verifies its removal, without realizing a new wave.
		E.SetBoolField(TEXT("cleanup_required"),true);
		return true;
	}
	E.SetStringField(TEXT("state"),TEXT("live"));
	C.Emit(Rebinding ? TEXT("entry_rebound") : TEXT("entry_realized"),E);
	return true;
}

enum class EChange { Redirect, Confirm, Transfer, Retire, Dispatch, Reconcile, Park, Wake, Rebind };

static bool Change(FContext& C, const FRow& A, EChange Kind, const FString& Group = {})
{
	const FString Key = Str(A,TEXT("entry")), Owner = Str(A,TEXT("source"));
	auto& Entries = Table(C,TEXT("entries"));
	if (!Obj(Entries,Key)) return C.Fail(TEXT("unknown_entry"));
	auto& E = Ensure(Entries,Key);
	const auto Generation = Int(E,TEXT("generation"));
	const auto State = Str(E,TEXT("state"));
	if (Owner != Str(E,TEXT("source")) || Int(A,TEXT("generation")) != Generation || State == TEXT("retired") ||
		Int(A,TEXT("delivery")) != Int(E,TEXT("delivery"))) return C.Fail(TEXT("stale_entry"));
	auto& S = Ensure(Table(C,TEXT("sources")),Owner);
	if (!Current(C,S,A)) return false;
	auto& Claims = Table(C,TEXT("destinations"));
	auto& Bank = Table(C,TEXT("population"));
	const auto Site = Str(E,TEXT("destination"));
	if (State != TEXT("away"))
	{
		if (Str(Claims,Site) != Key) return C.Fail(TEXT("lost_destination"));
		for (const auto& Cell : Arr(E,TEXT("cells"))) if (Str(Claims,Cell->AsString()) != Key) return C.Fail(TEXT("lost_destination"));
	}
	const bool Open = OpenAt(S,C.Now);
	const bool InFlight = State == TEXT("dispatching") || State == TEXT("unresolved");
	if (State == TEXT("live") && Kind!=EChange::Rebind && ((A.HasField(TEXT("binding")) && Str(A,TEXT("binding")) != Str(E,TEXT("binding"))) ||
		(A.HasField(TEXT("binding_generation")) && Int(A,TEXT("binding_generation")) != Int(E,TEXT("binding_generation")))))
		return C.Fail(TEXT("stale_binding"));
	if (InFlight && Kind != EChange::Reconcile && !(Kind==EChange::Confirm && State==TEXT("dispatching"))) return C.Fail(TEXT("unresolved"));
	if (State == TEXT("pending") && E.HasField(TEXT("group")) && Kind!=EChange::Redirect && Str(E,TEXT("group")) != Group)
		return C.Fail(TEXT("group_required"));
	if (Kind==EChange::Rebind)
	{
		if (C.bResolvedIntent || State!=TEXT("live") || !Id(Str(A,TEXT("evidence"))) || !Positive(A,TEXT("binding_generation")) ||
			Str(A,TEXT("previous"))!=Str(E,TEXT("binding")) || Int(A,TEXT("previous_generation"))!=Int(E,TEXT("binding_generation")) ||
			Str(A,TEXT("destination"))!=Site || !Safe(A,Str(E,TEXT("kind"),TEXT("logical")))) return C.Fail(TEXT("stale_binding"));
		E.SetStringField(TEXT("evidence"),Str(A,TEXT("evidence")));
		if (!Bind(C,E,A,EBind::Replace)) return false;
	}
	else if (Kind == EChange::Retire)
	{
		if (!Finish(C,E,Str(A,TEXT("outcome")))) return false;
	}
	else if (Kind == EChange::Transfer)
	{
		const FString Receiver = Str(A,TEXT("receiver"));
		const FRow* Target = Obj(Table(C,TEXT("sources")),Receiver);
		const FRow* Costs = Obj(A,TEXT("costs"));
		if (State != TEXT("live") || Receiver == Owner || !Target || !OpenAt(*Target,C.Now) || !Costs ||
			!Bool(A,TEXT("accepted")) || Bool(*Target,TEXT("suspended")) ||
			(Target->HasField(TEXT("session")) && Str(*Target,TEXT("session")) != Str(A,TEXT("receiver_session"))) ||
			(A.HasField(TEXT("receiver_revision")) && Int(A,TEXT("receiver_revision")) != Int(*Target,TEXT("revision"))))
			return C.Fail(TEXT("transfer_denied"));
		int64 Fence = 0;
		if (Json(*Costs).Equals(Json(*Obj(E,TEXT("costs")))))
		{
			// No new demand. Preserve a shared allocation even after a limit shrinks.
			if (!Allocation::Matches(Allocation::Lease(Bank,Key),Owner,Int(E,TEXT("fence")))) return C.Fail(TEXT("stale_charge"));
			Fence = Int(Bank,TEXT("sequence")) + 1;
			if (Fence>9007199254740991LL) return C.Fail(TEXT("capacity_exceeded"));
			auto& Lease = Ensure(Ensure(Bank,TEXT("leases")),Key);
			Lease.SetStringField(TEXT("holder"),Receiver);
			Lease.SetNumberField(TEXT("fence"),Fence);
			Bank.SetNumberField(TEXT("sequence"),Fence);
		}
		else
		{
			if (!Allocation::Release(Bank,Key,Owner,Int(E,TEXT("fence")))) return C.Fail(TEXT("stale_charge"));
			Fence = Allocation::Reserve(Bank,Key,Receiver,9007199254740991LL,*Costs);
			if (!Fence) return C.Fail(TEXT("capacity_exceeded"));
		}
		E.SetStringField(TEXT("source"),Receiver);
		E.SetNumberField(TEXT("generation"),Generation+1);
		E.SetNumberField(TEXT("fence"),Fence);
		E.SetObjectField(TEXT("costs"),Clone(*Costs));
		C.Emit(TEXT("entry_transferred"),E);
		Drain(C,Owner);
	}
	else if (Kind == EChange::Park)
	{
		if (!Open || State != TEXT("live") || Str(S,TEXT("lifetime")) != TEXT("rebuildable")) return C.Fail(TEXT("cannot_park"));
		if (!Allocation::Release(Bank,Key,Owner,Int(E,TEXT("fence")))) return C.Fail(TEXT("stale_charge"));
		Claim(Claims,E,true);
		E.SetStringField(TEXT("state"),TEXT("away"));
		E.SetNumberField(TEXT("generation"),Generation+1);
		E.RemoveField(TEXT("binding"));
		E.RemoveField(TEXT("binding_generation"));
		E.RemoveField(TEXT("group"));
		C.Emit(TEXT("entry_parked"),E);
	}
	else if (Kind == EChange::Redirect || Kind == EChange::Wake)
	{
		const bool Wake = Kind == EChange::Wake;
		if (!Open || State != (Wake ? TEXT("away") : TEXT("pending"))) return C.Fail(TEXT("not_pending"));
		auto QueryArgs = Clone(A);
		QueryArgs->SetStringField(TEXT("kind"),Str(E,TEXT("kind"),TEXT("logical")));
		FRow Answer;
		if (!Candidate(C,*QueryArgs,Key,Answer) || !Answer.HasField(TEXT("destination"))) return C.Fail(TEXT("no_safe_destination"));
		if (Wake)
		{
			const int64 Fence = Allocation::Reserve(Bank,Key,Owner,9007199254740991LL,*Obj(E,TEXT("costs")));
			if (!Fence) return C.Fail(TEXT("capacity_exceeded"));
			E.SetNumberField(TEXT("fence"),Fence);
		}
		else Claim(Claims,E,true);
		E.SetStringField(TEXT("state"),TEXT("pending"));
		E.SetStringField(TEXT("destination"),Str(Answer,TEXT("destination")));
		E.SetArrayField(TEXT("cells"),Arr(Answer,TEXT("cells")));
		E.RemoveField(TEXT("until"));
		if (Answer.HasField(TEXT("until"))) E.SetNumberField(TEXT("until"),Int(Answer,TEXT("until")));
		E.SetNumberField(TEXT("delivery"),Int(E,TEXT("delivery"))+1);
		Claim(Claims,E,false);
		C.Emit(TEXT("encounter_planned"),E);
	}
	else
	{
		const bool Lookup = Kind == EChange::Reconcile;
		if (Lookup && (!InFlight || C.bResolvedIntent || !Id(Str(A,TEXT("evidence"))))) return C.Fail(TEXT("invalid_lookup"));
		if (!Lookup && ((!Open && !InFlight) || (State!=TEXT("pending") && State!=TEXT("dispatching")))) return C.Fail(TEXT("not_pending"));
		const FString Found = Lookup ? Str(A,TEXT("result")) : FString(TEXT("found"));
		if (Lookup) E.SetStringField(TEXT("evidence"),Str(A,TEXT("evidence")));
		const bool Cleanup = Lookup && Bool(S,TEXT("expired"));
		const bool Staged = Bool(E,TEXT("cleanup_required"));
		if (Staged && Found!=TEXT("unknown") && (Str(A,TEXT("binding"))!=Str(E,TEXT("binding")) ||
			Int(A,TEXT("binding_generation"))!=Int(E,TEXT("binding_generation")))) return C.Fail(TEXT("stale_binding"));
		if (Found == TEXT("unknown")) E.SetStringField(TEXT("state"),TEXT("unresolved"));
		else if (Found == TEXT("missing"))
		{
			if (Cleanup)
			{
				E.RemoveField(TEXT("cleanup_required"));
				if (!Finish(C,E,TEXT("expired"))) return false;
			}
			else if (Open)
			{
				E.SetStringField(TEXT("state"),TEXT("pending"));
				E.SetNumberField(TEXT("delivery"),Int(E,TEXT("delivery"))+1);
			}
			else if (!Finish(C,E,TEXT("cancelled"))) return false;
		}
		else if (Found == TEXT("found") && Cleanup)
		{
			if (Str(A,TEXT("destination"))!=Site) return C.Fail(TEXT("unsafe_binding"));
			if (!Staged && !Bind(C,E,A,EBind::Cleanup)) return false;
		}
		else if (Found == TEXT("found"))
		{
			if (Str(A,TEXT("destination")) != Site || !Safe(A,Str(E,TEXT("kind"),TEXT("logical"))) ||
				C.Now >= Int(E,TEXT("until"),MAX_int64)) return C.Fail(TEXT("unsafe_binding"));
			if (Kind == EChange::Dispatch)
			{
				if (C.bResolvedIntent || State != TEXT("pending")) return C.Fail(TEXT("not_pending"));
				E.SetStringField(TEXT("state"),TEXT("dispatching"));
				E.RemoveField(TEXT("until"));
				C.Emit(TEXT("entry_dispatch_ready"),E);
			}
			else if (!Bind(C,E,A)) return false;
		}
		else return C.Fail(TEXT("invalid_lookup"));
	}
	if (Kind==EChange::Reconcile && !ReconcileState(C,S,Owner)) return false;
	C.Output = Clone(E);
	return true;
}

static bool ConfirmGroup(FContext& C, const FRow& A)
{
	const auto ID = Str(A,TEXT("group"));
	const auto* Joined = Obj(Table(C,TEXT("groups")),ID);
	const auto* Confirmations = Obj(A,TEXT("members"));
	if (!Joined || !Confirmations || Joined->Values.Num()!=Confirmations->Values.Num()) return C.Fail(TEXT("invalid_group"));
	for (const auto& Key : SortedKeys(*Joined))
	{
		const auto* Step = Obj(*Confirmations,Key);
		if (!Step) return C.Fail(TEXT("invalid_group"));
		auto Input = Clone(*Step);
		Input->SetStringField(TEXT("entry"),Key);
		Input->SetStringField(TEXT("source"),Str(A,TEXT("source")));
		Input->SetStringField(TEXT("session"),Str(A,TEXT("session")));
		if (!Change(C,*Input,EChange::Confirm,ID)) return false;
	}
	C.Output = Clone(*Joined);
	return true;
}

static bool Ready(FContext& C,const FRow& A)
{
	const auto* S = Obj(Table(C,TEXT("sources")),Str(A,TEXT("source")));
	const auto* Warnings = S ? Obj(*S,TEXT("warnings")) : nullptr;
	const auto* Warning = Warnings ? Obj(*Warnings,Str(A,TEXT("fire"))) : nullptr;
	C.Output->SetBoolField(TEXT("value"),S && OpenAt(*S,C.Now) && !Bool(*S,TEXT("suspended")) && !Bool(*S,TEXT("reconciling")) &&
		(A.HasField(TEXT("fire")) ? Warning && Int(*Warning,TEXT("due"))<=C.Now : Int(*S,TEXT("next"))<=C.Now));
	return true;
}

static bool Confirm(FContext& C, const FRow& A) { return Change(C, A, EChange::Confirm); }
static bool Transfer(FContext& C, const FRow& A) { return Change(C, A, EChange::Transfer); }
static bool Retire(FContext& C, const FRow& A)
{
	if (!A.HasField(TEXT("outcome_id"))) return Change(C,A,EChange::Retire);
	const auto ID=Str(A,TEXT("outcome_id"));
	if (!Id(ID)) return C.Fail(TEXT("invalid_outcome"));
	auto& Receipts=Table(C,TEXT("outcomes"));
	if (const auto* Prior=Obj(Receipts,ID))
	{
		if (Str(*Prior,TEXT("issuer"))!=C.Issuer || !Str(*Prior,TEXT("intent")).Equals(Json(A),ESearchCase::CaseSensitive))
			return C.Fail(TEXT("outcome_conflict"));
		const auto* S=Obj(Table(C,TEXT("sources")),Str(A,TEXT("source")));
		if (!S || !Current(C,*S,A)) return C.Fail(TEXT("stale_session"));
		C.Output=Clone(*Obj(*Prior,TEXT("answer")));
		return true;
	}
	if (!Change(C,A,EChange::Retire)) return false;
	auto& Receipt=Ensure(Receipts,ID);
	Receipt.SetStringField(TEXT("issuer"),C.Issuer);
	Receipt.SetStringField(TEXT("intent"),Json(A));
	Receipt.SetObjectField(TEXT("answer"),Clone(*C.Output));
	return true;
}
static bool Redirect(FContext& C, const FRow& A) { return Change(C, A, EChange::Redirect); }
static bool Dispatch(FContext& C, const FRow& A) { return Change(C, A, EChange::Dispatch); }
static bool Reconcile(FContext& C, const FRow& A) { return Change(C, A, EChange::Reconcile); }
static bool Park(FContext& C, const FRow& A) { return Change(C, A, EChange::Park); }
static bool Wake(FContext& C, const FRow& A) { return Change(C, A, EChange::Wake); }
static bool Rebind(FContext& C, const FRow& A) { return Change(C,A,EChange::Rebind); }

static bool AcquirePermit(FContext& C, const FRow& A)
{
	FRow& Bank = Table(C, TEXT("permits"));
	const FRow* Picked = &A;
	FString Holder = Str(A, TEXT("holder"));
	const FString Lane = Str(A, TEXT("lane"));
	if (A.HasField(TEXT("candidates")))
	{
		// The host supplies the ready contenders. Rotate stable holder IDs in the
		// winning priority class only after every simultaneous cost fits.
		const FRow* Candidates = Obj(A, TEXT("candidates"));
		if (!Candidates || !Id(Lane) || Candidates->Values.Num() > 128 || !Allocation::BucketOf(Bank, Lane))
			return C.Fail(TEXT("invalid_lane"));
		const FString Last = Str(Ensure(Bank, TEXT("rotation")), Lane);
		int64 Best = -1;
		bool bWrapped = true;
		for (const FString& Member : SortedKeys(*Candidates))
		{
			const FRow* Candidate = Obj(*Candidates, Member);
			const FRow* Charges = Candidate ? Obj(*Candidate, TEXT("costs")) : nullptr;
			if (!Id(Member) || !Charges || !Positive(*Charges, Lane) || !Id(Str(*Candidate, TEXT("permit"))) ||
				!Positive(*Candidate, TEXT("ttl"))) return C.Fail(TEXT("invalid_permit"));
			const int64 Priority = Int(*Candidate, TEXT("priority"));
			const int64 From = Int(*Candidate, TEXT("from"));
			if (Priority < 0 || Priority > MAX_int32 || From < 0) return C.Fail(TEXT("invalid_permit"));
			const bool bWrap = Member.Compare(Last, ESearchCase::CaseSensitive) <= 0;
			if (!Bool(*Candidate, TEXT("eligible"), true) || From > C.Now || Int(*Candidate, TEXT("until"), MAX_int64) <= C.Now ||
				Priority < Best || (Priority == Best && (!bWrapped || bWrap)) ||
				Allocation::Lease(Bank, Str(*Candidate, TEXT("permit"))) || !Allocation::Fits(Bank, *Charges)) continue;
			Picked = Candidate;
			Holder = Member;
			Best = Priority;
			bWrapped = bWrap;
		}
		if (Best < 0) return C.Fail(TEXT("permit_unavailable"));
		Ensure(Bank, TEXT("rotation")).SetStringField(Lane, Holder);
		C.Output->SetNumberField(TEXT("wait"), C.Now - Int(*Picked, TEXT("from"), C.Now));
	}
	const FString Key = Str(*Picked, TEXT("permit"));
	const int64 Ttl = Positive(*Picked, TEXT("ttl"));
	const FRow* Costs = Obj(*Picked, TEXT("costs"));
	if (!Costs || !Ttl || !Id(Key) || !Id(Holder)) return C.Fail(TEXT("invalid_permit"));
	const int64 Fence = Allocation::Reserve(Bank, Key, Holder, C.Now + Ttl, *Costs);
	if (!Fence) return C.Fail(TEXT("permit_unavailable"));
	C.Output->SetStringField(TEXT("holder"), Holder);
	C.Output->SetStringField(TEXT("permit"), Key);
	C.Output->SetNumberField(TEXT("fence"), Fence);
	C.Output->SetNumberField(TEXT("until"), C.Now + Ttl);
	return true;
}

static bool ReleasePermit(FContext& C, const FRow& A)
{
	FRow& Bank = Table(C, TEXT("permits"));
	const FString Key = Str(A, TEXT("permit")), Holder = Str(A, TEXT("holder"));
	const int64 Fence = Int(A, TEXT("fence"));
	return (Allocation::Live(Bank, Key, Holder, Fence, C.Now) && Allocation::Release(Bank, Key, Holder, Fence)) || C.Fail(TEXT("stale_permit"));
}

static bool TransferPermit(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("permit"));
	const FString Receiver = Str(A, TEXT("receiver"));
	FRow& Bank = Table(C, TEXT("permits"));
	if (!Allocation::Live(Bank, Key, Str(A, TEXT("holder")), Int(A, TEXT("fence")), C.Now) || !Id(Receiver)) return C.Fail(TEXT("stale_permit"));
	FRow& L = Ensure(Ensure(Bank, TEXT("leases")), Key);
	const int64 Fence = Int(Bank, TEXT("sequence")) + 1;
	if (Fence > 9007199254740991LL) return C.Fail(TEXT("permit_overflow"));
	Bank.SetNumberField(TEXT("sequence"), Fence);
	L.SetStringField(TEXT("holder"), Receiver);
	L.SetNumberField(TEXT("fence"), Fence);
	C.Output = Clone(L);
	return true;
}

static bool ExpirePermits(FContext& C, const FRow& A)
{
	FRow& Bank = Table(C, TEXT("permits"));
	FRow& Leases = Ensure(Bank, TEXT("leases"));
	int64 Count = 0;
	const int64 Budget = Positive(A, TEXT("limit"), 32, 128);
	if (!Budget) return C.Fail(TEXT("invalid_limit"));
	for (const FString& Key : SortedKeys(Leases))
	{
		if (Count >= Budget) break;
		const FRow& L = Ensure(Leases, Key);
		if (Int(L, TEXT("until")) <= C.Now)
		{
			if (!Allocation::Release(Bank, Key, Str(L, TEXT("holder")), Int(L, TEXT("fence")))) return C.Fail(TEXT("stale_permit"));
			++Count;
		}
	}
	C.Output->SetNumberField(TEXT("expired"), Count);
	return true;
}

// Plan one provisional group. A host can reserve each pick in the same Rules plan.
static bool Plan(FContext& C, const FRow& A)
{
	const FString Owner = Str(A, TEXT("source"));
	const FRow* S = Obj(Table(C, TEXT("sources")), Owner);
	const FRow* Mix = Obj(A, TEXT("mix"));
	if (!S || Bool(*S,TEXT("suspended")) || Bool(*S,TEXT("reconciling")) || !OpenAt(*S,C.Now) ||
		(!A.HasField(TEXT("composition")) && (!Mix || Mix->Values.Num()>128))) return C.Fail(TEXT("bad_mix"));
	const FString Participant = Str(A, TEXT("participant"));
	TMap<FString, int32> Copies;
	for (const auto& Pair : Table(C, TEXT("entries")).Values)
	{
		const FRow* E = AsRow(Pair.Value);
		if (E && Str(*E, TEXT("state")) != TEXT("retired") && Str(*E,TEXT("state")) != TEXT("away") &&
			Str(*E, TEXT("participant")) == Participant) ++Copies.FindOrAdd(Str(*E, TEXT("subject")));
	}
	const FString Bucket = Str(A, TEXT("bucket"));
	FRow& Bank = Table(C, TEXT("population"));
	const FRow* B = Allocation::BucketOf(Bank, Bucket);
	if (!B) return C.Fail(TEXT("missing_capacity"));
	const int64 Used = Allocation::Load(Bank, Bucket);
	if (A.HasField(TEXT("composition"))) return Compose(C,A,*S,*B,Used,false);
	const int64 Intensity = Pressure(*S,C.Now);
	const double Target = Num(A, TEXT("target")) * Intensity / 1000.0;
	if (!FMath::IsFinite(Target) || Target<0 || Target>MAX_int32) return C.Fail(TEXT("invalid_target"));
	C.Output->SetNumberField(TEXT("intensity"),Intensity);
	C.Output->SetNumberField(TEXT("vacancies"),FMath::Max<int64>(0,FMath::Min<int64>(FMath::CeilToInt(Target),Int(*B,TEXT("capacity")))-Used));
	C.Output->SetNumberField(TEXT("target"), Target);
	C.Output->SetNumberField(TEXT("used"), Used);
	if (Used >= Target) return true;
	TMap<FString, int32> Weights;
	for (const auto& Pair : Mix->Values)
	{
		const FRow* M = AsRow(Pair.Value);
		if (!Id(Pair.Key) || !M || !Id(Str(*M, TEXT("subject"))) || !Positive(*M, TEXT("cost"))) return C.Fail(TEXT("invalid_member"));
		const int64 Cost = Int(*M, TEXT("cost"));
		const int32 Count = Copies.FindRef(Str(*M, TEXT("subject")));
		if (Cost > Int(*B, TEXT("capacity")) - Used || Int(*M, TEXT("minimum")) > Intensity
			|| !Bool(*M, TEXT("eligible"), true) || Count >= Int(*M, TEXT("cap"), MAX_int32)) continue;
		const double Weight = Num(*M, TEXT("weight")) / FMath::Square(1.0 + Count);
		if (Weight > 0 && Weight <= 30000) Weights.Add(Pair.Key, FMath::Max(1, FMath::RoundToInt(Weight * 1000)));
	}
	const FRow* Definition = Obj(*S, TEXT("definition"));
	const FString Stream = C.Scope + TEXT("|") + Owner + TEXT("|") + Participant + TEXT("|") + LexToString(Int(*Definition, TEXT("seed"))) + TEXT("|") + Str(A, TEXT("occurrence"));
	const FString Winner = Pick(Weights, Stream + TEXT("|mix"));
	if (const FRow* M = Obj(*Mix, Winner))
	{
		if (Draw(Stream + TEXT("|chance")) >= Int(*M, TEXT("chance"), 1000000) || Draw(Stream + TEXT("|subject")) >= Int(*M, TEXT("subject_chance"), 1000000)) return true;
		const int64 Low = Positive(*M, TEXT("min"), 1, 10000);
		const int64 High = Positive(*M, TEXT("max"), Low, 10000);
		const double Scale = Num(*M, TEXT("scale"), 1.0);
		if (!Low || High < Low || Scale < 0 || Scale > 1000) return C.Fail(TEXT("invalid_group"));
		const int64 Rolled = Low + Draw(Stream + TEXT("|count"), static_cast<uint32>(High - Low + 1));
		const int64 Count = FMath::Max<int64>(Low,FMath::RoundToInt(Rolled*Scale));
		if (Count * Int(*M,TEXT("cost")) > Int(*B,TEXT("capacity")) - Used ||
			Count + Copies.FindRef(Str(*M,TEXT("subject"))) > Int(*M,TEXT("cap"),MAX_int32)) return true;
		C.Output->SetStringField(TEXT("member"), Winner);
		C.Output->SetStringField(TEXT("subject"), Str(*M, TEXT("subject")));
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetNumberField(TEXT("cost"), Int(*M, TEXT("cost")));
	}
	return true;
}

static bool Read(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return View(C,A);
	const FRow* Row = A.HasField(TEXT("entry")) ? Obj(Table(C, TEXT("entries")), Str(A, TEXT("entry"))) : Obj(Table(C, TEXT("sources")), Str(A, TEXT("source")));
	if (!Row) return C.Fail(TEXT("unknown_handle"));
	C.Output = Clone(*Row);
	C.Output->RemoveField(TEXT("definition"));
	C.Output->RemoveField(TEXT("decisions"));
	C.Output->RemoveField(TEXT("past_sessions"));
	C.Output->RemoveField(TEXT("audience"));
	return true;
}
}
void RegisterESGDirector()
{
	ESG::Director::RegisterDirectorState();
	ESG::Director::RegisterDirectorGroup();
	FESGContext::Register(TEXT("director"), TEXT("director_rebind"), &ESG::Director::Rebind);
	FESGContext::Register(TEXT("director"), TEXT("director_capacity"), &ESG::Director::Inspect);
	FESGContext::Register(TEXT("director"), TEXT("director_ready"), &ESG::Director::Ready);
	FESGContext::Register(TEXT("director"), TEXT("director_query"), &ESG::Director::Query);
	FESGContext::Register(TEXT("director"), TEXT("director_poll"), &ESG::Director::Poll);
	FESGContext::Register(TEXT("director"), TEXT("director_reserve_group"), &ESG::Director::ReserveGroup);
	FESGContext::Register(TEXT("director"), TEXT("director_confirm_group"), &ESG::Director::ConfirmGroup);
	FESGContext::Register(TEXT("director"), TEXT("director_dispatch"), &ESG::Director::Dispatch);
	FESGContext::Register(TEXT("director"), TEXT("director_restore"), &ESG::Director::Restore);
	FESGContext::Register(TEXT("director"), TEXT("director_reconcile"), &ESG::Director::Reconcile);
	FESGContext::Register(TEXT("director"), TEXT("director_expire"), &ESG::Director::Expire);
	FESGContext::Register(TEXT("director"), TEXT("director_park"), &ESG::Director::Park);
	FESGContext::Register(TEXT("director"), TEXT("director_wake"), &ESG::Director::Wake);
	FESGContext::Register(TEXT("director"), TEXT("director_read"), &ESG::Director::Read);
	FESGContext::Register(TEXT("director"), TEXT("director_start"), &ESG::Director::Start);
	FESGContext::Register(TEXT("director"), TEXT("director_trigger"), &ESG::Director::Trigger);
	FESGContext::Register(TEXT("director"), TEXT("director_set_intensity"), &ESG::Director::SetIntensity);
	FESGContext::Register(TEXT("director"), TEXT("director_set_capacity"), &ESG::Director::Capacity);
	FESGContext::Register(TEXT("director"), TEXT("director_load"), &ESG::Director::Inspect);
	FESGContext::Register(TEXT("director"), TEXT("director_plan"), &ESG::Director::Plan);
	FESGContext::Register(TEXT("director"), TEXT("director_reserve"), &ESG::Director::Reserve);
	FESGContext::Register(TEXT("director"), TEXT("director_confirm"), &ESG::Director::Confirm);
	FESGContext::Register(TEXT("director"), TEXT("director_redirect"), &ESG::Director::Redirect);
	FESGContext::Register(TEXT("director"), TEXT("director_transfer"), &ESG::Director::Transfer);
	FESGContext::Register(TEXT("director"), TEXT("director_retire"), &ESG::Director::Retire);
	FESGContext::Register(TEXT("director"), TEXT("director_stop"), &ESG::Director::Stop);
	FESGContext::Register(TEXT("director"), TEXT("director_acquire_permit"), &ESG::Director::AcquirePermit);
	FESGContext::Register(TEXT("director"), TEXT("director_transfer_permit"), &ESG::Director::TransferPermit);
	FESGContext::Register(TEXT("director"), TEXT("director_release_permit"), &ESG::Director::ReleasePermit);
	FESGContext::Register(TEXT("director"), TEXT("director_expire_permits"), &ESG::Director::ExpirePermits);
}
