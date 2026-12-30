// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGTransfer.h"
#include "ESGValidation.h"

// A quest of one person can go along when this person visits another world. Only the progress travels. What a step asks
// for and what a reward gives always come from the definitions of the world that the person is in, because the other
// side may be anybody's computer. What a world does not know stays in the luggage and comes home as it was.
namespace ESG::Quests
{
	using EStage = EESGTransferStage;

	static FString LuggageOf(const FString& Person) { return NameOf(TEXT("quests_"), Person); }

	static bool HasVisit(const FRow& Root, const FString& Person, const TCHAR* Status)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* Visits = Rules ? Obj(*Rules, TEXT("transfers")) : nullptr;
		if (Visits)
			for (const auto& Pair : Visits->Values)
				if (const FRow& Visit = *AsRow(Pair.Value); Str(Visit, TEXT("status")) == Status && (Str(Visit, TEXT("character")) == Person || Str(Visit, TEXT("player")) == Person)) return true;
		return false;
	}
	bool IsAbroad(const FRow& Root, const FString& Person) { return HasVisit(Root, Person, TEXT("departed")); }
	bool IsVisiting(const FRow& Root, const FString& Person) { return HasVisit(Root, Person, TEXT("active")); }

	/** Exactly this version has to be known here. A count means nothing for other steps. */
	static bool KnowsTerms(const FRow& Root, const FString& Quest, int64 Version)
	{
		const FRow* Known = Definition(Root, Quest);
		const FRow* Terms = Known && !Bool(*Known, TEXT("retired")) ? Obj(*Known, TEXT("terms")) : nullptr;
		return Terms && Bool(*Terms, TEXT("travels")) && Int(*Known, TEXT("version")) == Version;
	}

	/** The runs that leave with this person. */
	static TArray<FString> Leaving(const FRow& Root, const FString& Person)
	{
		return RunNames(Root, [&](const FRow& S)
		{
			return Str(S, TEXT("owner")) == Person && Bool(S, TEXT("travels")) && IsOpen(S) && !S.HasField(TEXT("held")) && !S.HasField(TEXT("travelling")) &&
				KnowsTerms(Root, Str(S, TEXT("quest_id")), Int(S, TEXT("version")));
		});
	}

	/** One name for a run in every world that it comes to. */
	static FString TravelKey(const FRow& S, const FString& Scope)
	{
		if (const FRow* Visitor = Obj(S, TEXT("visitor"))) return Str(*Visitor, TEXT("key"));
		return NameOf(TEXT("run_"), FString::Printf(TEXT("%s|%s|%lld|%lld"), *Scope, *Str(S, TEXT("run")), Int(S, TEXT("admitted")), Int(S, TEXT("opening"))));
	}

	// ---- Packing

	static TSharedRef<FRow> PackRun(const FRow& S, const FString& Person, const FString& Scope, int64 Now)
	{
		auto Out = MakeShared<FRow>();
		const int64 Base = Int(S, TEXT("paused_at"), Now);
		for (const TCHAR* Field : {TEXT("run"), TEXT("quest_id"), TEXT("version"), TEXT("status"), TEXT("reason")})
			if (S.HasField(Field)) Out->SetField(Field, S.TryGetField(Field));
		const FRow* Visitor = Obj(S, TEXT("visitor"));
		Out->SetStringField(TEXT("origin"), Visitor ? Str(*Visitor, TEXT("origin")) : Scope);
		// Every world has a clock of its own. Only the time that is left means the same everywhere.
		if (const int64 End = Int(S, TEXT("deadline"))) Out->SetNumberField(TEXT("left"), FMath::Max<int64>(0, End - Base));
		if (Str(S, TEXT("paused_by")) == TEXT("owner")) Out->SetBoolField(TEXT("paused"), true);
		if (Str(S, TEXT("status")) == TEXT("failed") && S.HasField(TEXT("failure_receipt"))) Out->SetBoolField(TEXT("fined"), true);
		if (const FRow* Used = Obj(S, TEXT("recovered")); Used && Used->Values.Num())
			for (const auto& Pair : Used->Values) Ensure(*Out, TEXT("recovered")).SetBoolField(Pair.Key, true);
		if (const FRow* Shown = Obj(S, TEXT("tracking")); Shown && Shown->HasField(Person)) Out->SetField(TEXT("tracking"), Shown->TryGetField(Person));
		if (const FRow* Progress = Obj(S, TEXT("progress")))
			for (const auto& Pair : Progress->Values)
			{
				const FRow& P = *AsRow(Pair.Value);
				auto& Item = Ensure(Ensure(*Out, TEXT("steps")), FString(*Pair.Key));
				for (const TCHAR* Field : {TEXT("status"), TEXT("reason"), TEXT("count"), TEXT("attempt"), TEXT("remaining"), TEXT("seen"), TEXT("by_subject"), TEXT("seq")})
					if (P.HasField(Field)) Item.SetField(Field, P.TryGetField(Field));
				if (Str(P, TEXT("status")) == TEXT("open") && P.HasField(TEXT("due"))) Item.SetNumberField(TEXT("remaining"), FMath::Max<int64>(0, Int(P, TEXT("due")) - Base));
				// The names of others stay in the world where they are.
				for (const TCHAR* Field : {TEXT("credited"), TEXT("contributions")})
					if (const FRow* All = Obj(P, Field); All && All->HasField(Person)) Item.SetField(Field, All->TryGetField(Person));
			}
		if (const FRow* Claims = Obj(S, TEXT("claims")))
			for (const auto& Pair : Claims->Values)
			{
				if (Paid(S, Person, FString(*Pair.Key))) Ensure(*Out, TEXT("paid")).SetBoolField(FString(*Pair.Key), true);
				else if (const FRow* Picked = Obj(*AsRow(Pair.Value), TEXT("selected")); Picked && Picked->HasField(Person)) Ensure(*Out, TEXT("chosen")).SetField(Pair.Key, Picked->TryGetField(Person));
			}
		return Out;
	}

	/** How often a quest was done, and until when it rests. Otherwise a visit would be a way around its limits. */
	static void PackPast(FESGContext& View, const FString& Person, FRow& Out)
	{
		for (const FString& Run : RunNames(*View.Root, [&](const FRow& S) { return Str(S, TEXT("owner")) == Person && Bool(S, TEXT("travels")) && !IsOpen(S); }))
			Remember(View, Run, FRow(*FindRun(*View.Root, Run)));
		if (const FRow* All = Rows(*View.Root, TEXT("$ledger")))
			for (const auto& Pair : All->Values)
			{
				const FRow& Row = *AsRow(Pair.Value);
				const FString Quest = Str(Row, TEXT("quest_id"));
				const FRow* Known = Definition(*View.Root, Quest);
				const FRow* Terms = Known ? Obj(*Known, TEXT("terms")) : nullptr;
				if (Str(Row, TEXT("owner")) != Person || !Terms || !Bool(*Terms, TEXT("travels"))) continue;
				auto& Item = Ensure(Ensure(Out, TEXT("past")), Quest);
				for (const TCHAR* Field : {TEXT("runs"), TEXT("done"), TEXT("failed"), TEXT("taken"), TEXT("most_runs"), TEXT("status"), TEXT("cycles")})
					if (Row.HasField(Field)) Item.SetField(Field, Row.TryGetField(Field));
				if (const int64 Rest = Int(Row, TEXT("rest_until")) - View.Now; Rest > 0) Item.SetNumberField(TEXT("rest_left"), Rest);
			}
	}

	/** Everything that was committed counts in the world where it happened, before the run leaves it. False for a run that
	 * cannot go on. It must not keep its owner from the journey. */
	static bool ReadAll(FESGContext& C, const FString& Run)
	{
		FString Refusal;
		return C.Attempt([&]
		{
			auto& S = EditRun(C, Run);
			S.RemoveField(TEXT("recount"));
			return !IsActive(S) || S.HasField(TEXT("held")) || ReadEvents(C, S, Committed(*C.Root), 8192);
		}, Refusal);
	}

	bool PackQuests(const FESGTransfer& T, const FString& Person, const FRow& State, FRow& Records, FString&)
	{
		const bool bHome = T.Stage == EStage::Depart;
		FESGContext View;
		View.Root = Share(State);
		View.Scope = bHome ? T.Origin : T.Destination;
		View.Issuer = Person;
		View.Now = T.Now;
		const FString Key = LuggageOf(Person);
		const FRow* Brought = bHome ? nullptr : Obj(Records, Key);
		// What nobody knew here goes home as it came.
		auto Data = Brought && Obj(*Brought, TEXT("data")) ? Clone(*Obj(*Brought, TEXT("data"))) : MakeShared<FRow>();
		const TArray<FString> Names = bHome ? Leaving(*View.Root, Person) : RunNames(*View.Root, [&](const FRow& S)
			{ return Str(S, TEXT("owner")) == Person && Bool(S, TEXT("travels")) && Str(S, TEXT("status")) != TEXT("retired"); });
		for (const FString& Run : Names)
		{
			// A run that cannot go on stays at home. From a visit it goes home as it is.
			if (!ReadAll(View, Run) && bHome) continue;
			const FRow& S = *FindRun(*View.Root, Run);
			// It may have ended with the last events. Then it stays where it was played.
			if (bHome && !IsOpen(S)) continue;
			Ensure(*Data, TEXT("runs")).SetObjectField(TravelKey(S, View.Scope), PackRun(S, Person, View.Scope, View.Now));
		}
		if (bHome) PackPast(View, Person, *Data);
		if (Data->Values.IsEmpty())
		{
			Records.RemoveField(Key);
			return true;
		}
		auto Record = MakeShared<FRow>();
		Record->SetStringField(TEXT("owner"), T.Character);
		Record->SetStringField(TEXT("kind"), TEXT("quests"));
		Record->SetNumberField(TEXT("version"), 1);
		Record->SetObjectField(TEXT("data"), Data);
		Records.SetObjectField(Key, Record);
		return true;
	}

	bool InstallQuests(const FESGTransfer& T, const FString& Person, const FRow& State, const FRow& Records, TArray<FValue>& Steps, FString&)
	{
		const FRow* Record = Obj(Records, LuggageOf(Person));
		const FRow* Data = Record ? Obj(*Record, TEXT("data")) : nullptr;
		const bool bAway = !RunNames(State, [&](const FRow& S) { return S.HasField(TEXT("travelling")) && Str(S, TEXT("owner")) == Person; }).IsEmpty();
		if (!Data && !bAway) return true;
		auto Step = MakeShared<FRow>();
		Step->SetStringField(TEXT("do"), TEXT("quest_carry"));
		Step->SetStringField(TEXT("owner"), Person);
		Step->SetStringField(TEXT("stage"), T.Stage == EStage::Depart ? TEXT("leave") : T.Stage == EStage::Admit ? TEXT("arrive") : T.Stage == EStage::Export ? TEXT("clear") : TEXT("back"));
		if (Data && T.Stage != EStage::Depart && T.Stage != EStage::Export) Step->SetObjectField(TEXT("data"), Clone(*Data));
		Steps.Add(MakeShared<FJsonValueObject>(Step));
		return true;
	}

	// ---- Unpacking

	/** Open a run with the terms that this world knows. */
	static bool Plant(FESGContext& C, const FString& Person, const FString& Key, const FRow& Data, FString& Run)
	{
		const FString Quest = Str(Data, TEXT("quest_id"));
		if (!KnowsTerms(*C.Root, Quest, Int(Data, TEXT("version")))) return C.Fail(TEXT("missing_definition"));
		Run = Str(Data, TEXT("run"));
		// Two visitors can bring runs with the same name.
		if (!Id(Run) || FindRun(*C.Root, Run)) Run = Quest.Left(40) + TEXT("_") + Key.Right(16);
		if (FindRun(*C.Root, Run)) return C.Fail(TEXT("invalid_quest"));
		FRow Args;
		Args.SetStringField(TEXT("run"), Run);
		Args.SetStringField(TEXT("quest_id"), Quest);
		Args.SetStringField(TEXT("owner"), Person);
		TSharedRef<FRow> Whole = MakeShared<FRow>();
		TArray<FValue> Ordered;
		int64 Threshold = 0;
		if (!Offer(C, Args, Whole) || !CompileGraph(C, *Whole, Ordered, Threshold)) return false;
		auto& S = EditRun(C, Run);
		for (const auto& Pair : Args.Values) S.SetField(Pair.Key, Pair.Value);
		S.SetStringField(TEXT("reuse"), TEXT("fresh"));
		S.SetNumberField(TEXT("revision"), 0);
		if (!PinTerms(C, S, *Whole)) return false;
		PinGraph(S, *Whole, Ordered, Threshold);
		for (const TCHAR* Field : {TEXT("opening"), TEXT("cursor"), TEXT("backfill_through")}) S.SetNumberField(Field, Latest(C));
		for (const TCHAR* Field : {TEXT("clock"), TEXT("begun_at")}) S.SetNumberField(Field, C.Now);
		auto& Visitor = Ensure(S, TEXT("visitor"));
		Visitor.SetStringField(TEXT("key"), Key);
		Visitor.SetStringField(TEXT("origin"), Str(Data, TEXT("origin")));
		return C.Error.IsEmpty();
	}

	/** The count of a step that is still open, as the other world left it. */
	static void Resume(FRow& P, const FRow& Def, const FRow& From, const FString& Person, int64 Place, bool bLocked)
	{
		const int64 Target = TargetOf(Def);
		FRow Next;
		if (!bLocked)
		{
			Next.SetStringField(TEXT("status"), TEXT("suspended"));
			Next.SetNumberField(TEXT("attempt"), FMath::Max<int64>(1, Int(From, TEXT("attempt"))));
		}
		int64 Count = FMath::Clamp(Int(From, TEXT("count")), Int(Def, TEXT("floor"), Str(Def, TEXT("counts")) == TEXT("sum") ? -MaxUnits : 0), Target);
		if (Str(Def, TEXT("counts")) == TEXT("different"))
		{
			Count = 0;
			if (const FRow* Seen = Obj(From, TEXT("seen")))
				for (const auto& Pair : Seen->Values)
					if (Count < Target && Pair.Key.Len() <= 64)
					{
						Ensure(Next, TEXT("seen")).SetBoolField(Pair.Key, true);
						++Count;
					}
		}
		if (Count) Next.SetNumberField(TEXT("count"), Count);
		if (const FRow* Used = Obj(From, TEXT("by_subject")); Used && Def.HasField(TEXT("per_subject")))
			for (const auto& Pair : Used->Values)
				if (FString(*Pair.Key).Len() <= 64 && Used->Values.Num() <= MaxDistinct) Ensure(Next, TEXT("by_subject")).SetNumberField(FString(*Pair.Key), Int(*Used, FString(*Pair.Key)));
		// Others may have helped in this world. Their part stays, the own one is replaced.
		for (const TCHAR* Field : {TEXT("contributions"), TEXT("credited")})
			if (const FRow* Shares = Obj(P, Field)) Next.SetObjectField(Field, Clone(*Shares));
		if (Def.HasField(TEXT("per_actor"))) Ensure(Next, TEXT("credited")).SetNumberField(Person, Int(From, TEXT("credited")));
		if (const int64 Own = Int(From, TEXT("contributions"))) Ensure(Next, TEXT("contributions")).SetNumberField(Person, Own);
		if (Count) Next.SetStringField(TEXT("last_actor"), Person);
		if (Str(Def, TEXT("counts")) == TEXT("in_order"))
		{
			TArray<FValue> Hands = Arr(P, TEXT("hands"));
			if (Hands.Num() > Count) Hands.SetNum(int32(Count));
			while (Hands.Num() < Count) Hands.Add(MakeShared<FJsonValueString>(Person));
			Next.SetArrayField(TEXT("hands"), Hands);
		}
		if (!bLocked && Def.HasField(TEXT("duration"))) Next.SetNumberField(TEXT("remaining"), FMath::Clamp<int64>(Int(From, TEXT("remaining"), Int(Def, TEXT("duration"))), 0, Int(Def, TEXT("duration"))));
		if (CountsEarly(Def)) Next.SetNumberField(TEXT("from"), Place);
		P.Values = Next.Values;
		Rebase(P, Def);
	}

	/** Go on with the progress of another world. At home the steps that were completed there earn what they promise here.
	 * In a visited world they are over, and their rewards wait at home. */
	static bool Bring(FESGContext& C, const FString& Run, const FRow& Data, const FString& Person, bool bHome)
	{
		auto& S = EditRun(C, Run);
		const int64 Place = Latest(C);
		for (const TCHAR* Field : {TEXT("travelling"), TEXT("recount"), TEXT("ahead"), TEXT("ask"), TEXT("again"), TEXT("fresh"), TEXT("opened"), TEXT("live"), TEXT("alone"), TEXT("paused_at"), TEXT("paused_by")}) S.RemoveField(Field);
		S.SetNumberField(TEXT("cursor"), Place);
		S.SetNumberField(TEXT("clock"), C.Now);
		if (Int(S, TEXT("deadline")) && Data.HasField(TEXT("left"))) S.SetNumberField(TEXT("deadline"), Later(C.Now, FMath::Max<int64>(0, Int(Data, TEXT("left")))));
		auto& Progress = Ensure(S, TEXT("progress"));
		const FRow* Steps = Obj(Data, TEXT("steps"));
		// A step can close others. So what was finished there is finished here in the same order.
		TArray<FValue> Order = Arr(S, TEXT("steps"));
		auto Finished = [&](const FValue& V)
		{
			const FRow* From = Steps ? Obj(*Steps, Str(*AsRow(V), TEXT("quest_step_id"))) : nullptr;
			return From && Str(*From, TEXT("status")) == TEXT("done") ? Int(*From, TEXT("seq")) : MAX_int64;
		};
		Order.StableSort([&](const FValue& L, const FValue& R) { return Finished(L) < Finished(R); });
		for (const auto& V : Order)
		{
			const auto& Def = *AsRow(V);
			const FString Name = Str(Def, TEXT("quest_step_id"));
			const FRow* From = Steps ? Obj(*Steps, Name) : nullptr;
			auto& P = Ensure(Progress, Name);
			const FString Mine = Str(P, TEXT("status")), Theirs = From ? Str(*From, TEXT("status")) : FString();
			if (!From || !IsActive(S) || Mine == TEXT("done") || Mine == TEXT("skipped") || Mine == TEXT("failed")) continue;
			if (Theirs == TEXT("done"))
			{
				Resume(P, Def, *From, Person, Place, false);
				P.RemoveField(TEXT("remaining"));
				P.SetNumberField(TEXT("count"), TargetOf(Def));
				P.SetStringField(TEXT("status"), bHome ? TEXT("open") : TEXT("done"));
				P.SetStringField(TEXT("last_actor"), Person);
				if (bHome && !FinishStep(C, S, Def, P, Person)) return false;
				if (!bHome)
				{
					P.SetStringField(TEXT("actor"), Person);
					P.SetNumberField(TEXT("seq"), Place);
				}
			}
			else if (Theirs == TEXT("skipped") || Theirs == TEXT("failed"))
			{
				P.Values.Reset();
				P.SetStringField(TEXT("status"), Theirs);
				P.SetNumberField(TEXT("attempt"), Int(*From, TEXT("attempt")));
				if (Id(Str(*From, TEXT("reason")))) P.SetStringField(TEXT("reason"), Str(*From, TEXT("reason")));
			}
			else if (Theirs == TEXT("open") || Theirs == TEXT("suspended")) Resume(P, Def, *From, Person, Place, false);
			else if (CountsEarly(Def)) Resume(P, Def, *From, Person, Place, true);
		}
		if (const FRow* Used = Obj(Data, TEXT("recovered")))
			for (const auto& Pair : Used->Values)
				if (StepOf(S, FString(*Pair.Key)) && !Ensure(S, TEXT("recovered")).HasField(FString(*Pair.Key))) Ensure(S, TEXT("recovered")).SetStringField(FString(*Pair.Key), C.Request);
		if (const FRow* Shown = Obj(Data, TEXT("tracking")))
		{
			auto& Pref = Ensure(Ensure(S, TEXT("tracking")), Person);
			Pref.SetBoolField(TEXT("follow"), Bool(*Shown, TEXT("follow")));
			Pref.SetNumberField(TEXT("order"), Int(*Shown, TEXT("order")));
			Pref.SetStringField(TEXT("focus"), StepOf(S, Str(*Shown, TEXT("focus"))) ? Str(*Shown, TEXT("focus")) : FString());
		}
		const FString Verdict = Str(Data, TEXT("status"));
		if (IsActive(S) && Verdict != TEXT("failed") && !SettleGraph(C, S, Person)) return false;
		if (IsActive(S) && Verdict == TEXT("failed"))
		{
			const FString Reason = Str(Data, TEXT("reason"));
			if (!Finalize(C, S, TEXT("failed"), Person, Id(Reason) ? Reason : FString(TEXT("failed")))) return false;
			if (Bool(Data, TEXT("fined")) && Bool(S, TEXT("failure_pending")))
			{
				S.SetBoolField(TEXT("failure_pending"), false);
				S.SetStringField(TEXT("failure_receipt"), C.Request);
				S.RemoveField(TEXT("fine"));
			}
		}
		if (Str(S, TEXT("status")) == TEXT("ready") && Verdict == TEXT("done")) CloseReady(C, S);
		if (IsActive(S) && Bool(S, TEXT("personal")) && Bool(Data, TEXT("paused")) && !SetPause(C, S, true, TEXT("owner"), C.Now)) return false;
		if (!FollowPresence(C, S, C.Now)) return false;
		if (const FRow* Claims = Obj(S, TEXT("claims")))
			for (const FString& Key : SortedKeys(*Claims))
			{
				const FRow* Given = Obj(Data, TEXT("paid"));
				const FRow* Picked = Obj(Data, TEXT("chosen"));
				auto& Claim = Ensure(Ensure(S, TEXT("claims")), Key);
				auto& People = Ensure(Claim, TEXT("recipients"));
				if (!People.HasField(Person) || Paid(S, Person, Key)) continue;
				if (Given && Given->HasField(Key)) MarkPaid(Claim, Person, C.Request);
				else if (const FRow* Options = Obj(Claim, TEXT("choices")); Options && Picked && Options->HasField(Str(*Picked, Key))) Ensure(Claim, TEXT("selected")).SetStringField(Person, Str(*Picked, Key));
			}
		S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		Close(C, S);
		KeepPlace(C, Run);
		PlanRewards(C, Run);
		return C.Error.IsEmpty();
	}

	/** A run that is not in the luggage of its owner any more goes on here as it was. The time abroad does not count. */
	static bool Release(FESGContext& C, const FString& Run)
	{
		auto& S = EditRun(C, Run);
		const int64 Left = Int(*Obj(S, TEXT("travelling")), TEXT("at"));
		S.RemoveField(TEXT("travelling"));
		S.SetNumberField(TEXT("cursor"), Latest(C));
		if (IsActive(S) && !S.HasField(TEXT("paused_at")))
		{
			S.SetNumberField(TEXT("paused_at"), Left);
			if (!SetPause(C, S, false, TEXT("away"), C.Now) || !FollowPresence(C, S, C.Now)) return false;
		}
		S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		KeepPlace(C, Run);
		return C.Error.IsEmpty();
	}

	static void NotKnown(FESGContext& C, const FString& Person, const FRow& Data, const FString& Reason)
	{
		FRow Payload;
		Payload.SetStringField(TEXT("subject"), Str(Data, TEXT("quest_id")));
		Payload.SetStringField(TEXT("quest_id"), Str(Data, TEXT("quest_id")));
		Payload.SetStringField(TEXT("owner"), Person);
		Payload.SetNumberField(TEXT("version"), Int(Data, TEXT("version")));
		Payload.SetStringField(TEXT("reason"), Reason);
		C.Emit(TEXT("quest_not_carried"), Payload);
	}

	static void ArrivePast(FESGContext& C, const FString& Person, const FRow& Data)
	{
		const FRow* All = Obj(Data, TEXT("past"));
		for (const FString& Quest : All ? SortedKeys(*All) : TArray<FString>())
		{
			const FRow* Known = Definition(*C.Root, Quest);
			const FRow* Terms = Known ? Obj(*Known, TEXT("terms")) : nullptr;
			const FRow* Past = Obj(*All, Quest);
			FRow Of;
			Of.SetStringField(TEXT("owner"), Person);
			Of.SetStringField(TEXT("quest_id"), Quest);
			if (!Past || !Terms || !Bool(*Terms, TEXT("travels")) || Remembered(*C.Root, Of)) continue;
			auto& Row = Ensure(Ensure(C.State(TEXT("quests")), TEXT("$ledger")), Person + TEXT("/") + Quest);
			Row.Values = Of.Values;
			for (const TCHAR* Field : {TEXT("runs"), TEXT("done"), TEXT("failed"), TEXT("most_runs")})
				if (Past->HasField(Field)) Row.SetNumberField(Field, FMath::Max<int64>(0, Int(*Past, Field)));
			if (Bool(*Past, TEXT("taken"))) Row.SetBoolField(TEXT("taken"), true);
			if (IdList(*Past, TEXT("cycles")) && Arr(*Past, TEXT("cycles")).Num() <= 64) Row.SetArrayField(TEXT("cycles"), Arr(*Past, TEXT("cycles")));
			Row.SetStringField(TEXT("status"), Str(*Past, TEXT("status")) == TEXT("failed") ? TEXT("failed") : TEXT("done"));
			Row.SetNumberField(TEXT("ended_at"), C.Now);
			Row.SetNumberField(TEXT("rest_until"), Later(C.Now, FMath::Max<int64>(0, Int(*Past, TEXT("rest_left")))));
			Row.SetBoolField(TEXT("visitor"), true);
		}
	}

	bool Carry(FESGContext& C, const FRow& A)
	{
		const FString Person = Str(A, TEXT("owner")), Stage = Str(A, TEXT("stage"));
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		if (!Id(Person)) return C.Fail(TEXT("invalid_quest"));
		const FRow Nothing;
		const FRow& Data = Obj(A, TEXT("data")) ? *Obj(A, TEXT("data")) : Nothing;
		const FRow* Brought = Obj(Data, TEXT("runs"));
		if (Brought && Brought->Values.Num() > 128) return C.Fail(TEXT("invalid_projection"));
		int64 Count = 0;
		if (Stage == TEXT("leave"))
			for (const FString& Run : Leaving(*C.Root, Person))
			{
				if (!ReadAll(C, Run)) continue;
				auto& S = EditRun(C, Run);
				if (IsOpen(S))
				{
					auto& Away = Ensure(S, TEXT("travelling"));
					Away.SetStringField(TEXT("key"), TravelKey(S, C.Scope));
					Away.SetNumberField(TEXT("at"), C.Now);
					++Count;
				}
				S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
				Close(C, S);
				KeepPlace(C, Run);
				PlanRewards(C, Run);
			}
		else if (Stage == TEXT("clear"))
		{
			for (const FString& Run : RunNames(*C.Root, [&](const FRow& S) { return Str(S, TEXT("owner")) == Person && Bool(S, TEXT("travels")); }))
			{
				// It lets go of the event log first.
				EditRun(C, Run).SetStringField(TEXT("status"), TEXT("retired"));
				KeepPlace(C, Run);
				ForgetWatch(C, Run);
				Ensure(C.State(TEXT("quests")), TEXT("runs")).RemoveField(Run);
				++Count;
			}
			if (const FRow* All = Rows(*C.Root, TEXT("$ledger")))
				for (const FString& Key : SortedKeys(*All))
					if (const FRow* Row = Obj(*Rows(*C.Root, TEXT("$ledger")), Key); Str(*Row, TEXT("owner")) == Person && Bool(*Row, TEXT("visitor"))) Ensure(C.State(TEXT("quests")), TEXT("$ledger")).RemoveField(Key);
		}
		else
		{
			const bool bHome = Stage == TEXT("back");
			if (!bHome) ArrivePast(C, Person, Data);
			for (const FString& Key : Brought ? SortedKeys(*Brought) : TArray<FString>())
			{
				const FRow* Record = Obj(*Brought, Key);
				if (!Record) return C.Fail(TEXT("invalid_projection"));
				const auto Here = RunNames(*C.Root, [&](const FRow& S) { return Str(S, TEXT("owner")) == Person && TravelKey(S, C.Scope) == Key; });
				FString Run = Here.Num() ? Here[0] : FString(), Refusal;
				// The host at home has ended it meanwhile. That decision stands.
				if (Run.IsEmpty() ? bHome && Str(*Record, TEXT("origin")) == C.Scope : !FindRun(*C.Root, Run)->HasField(TEXT("travelling"))) continue;
				if (C.Attempt([&]
				{
					if (Run.IsEmpty() ? !Plant(C, Person, Key, *Record, Run) : Int(*FindRun(*C.Root, Run), TEXT("version"), 1) != Int(*Record, TEXT("version"), 1)) return C.Fail(TEXT("version_conflict"));
					return Bring(C, Run, *Record, Person, bHome);
				}, Refusal)) ++Count;
				else NotKnown(C, Person, *Record, Refusal);
			}
			if (bHome)
				for (const FString& Run : RunNames(*C.Root, [&](const FRow& S) { return S.HasField(TEXT("travelling")) && Str(S, TEXT("owner")) == Person; }))
					if (!Release(C, Run)) return false;
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Count);
		return C.Error.IsEmpty();
	}
}

void RegisterESGQuestTravel()
{
	FESGPortable Portable;
	Portable.Kinds.Add(TEXT("quests"), 1);
	Portable.Pack = &ESG::Quests::PackQuests;
	Portable.Install = &ESG::Quests::InstallQuests;
	ESG::RegisterPortable(TEXT("quests"), Portable);
}
void UnregisterESGQuestTravel() { ESG::UnregisterPortable(TEXT("quests")); }
