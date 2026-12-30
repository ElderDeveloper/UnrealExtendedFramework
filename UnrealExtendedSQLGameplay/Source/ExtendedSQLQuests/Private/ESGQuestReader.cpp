// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGRetention.h"
#include "ESGValidation.h"

// Quests go on by themselves. One plan reads the new events once for all runs, touches only the runs that wait for one
// of them, settles deadlines, conditions and payments, and moves on. Every run works in an attempt of its own. One that
// cannot go on is put aside with the reason, so it never holds back the others or the event log of the world.
namespace ESG::Quests
{
	static constexpr int64 PageEvents = 128;
	/** How often a condition is asked that can change with the clock alone. */
	static constexpr int64 LookEvery = 1000;
	/** A record may hold one million bytes. Stop growing before the database refuses it. */
	static constexpr int32 MostText = 900000;

	/** What one run waits for. It follows from the record alone and is never saved. */
	struct FOutlook
	{
		TWeakPtr<FRow> Row;
		TSet<FString> Names;
		/** Events that an open condition counts, whatever they are about. */
		TSet<FString> Counted;
		/** World time of the next end of a limit, and of the next payment, or -1. */
		int64 Due = -1, Pays = -1;
		/** The place of the log where a condition has to be asked, and since when it waits for that. */
		int64 Ask = MAX_int64, Since = MAX_int64;
		bool bReads = false, bLive = false;

		/** A moment that never comes is no work. */
		static void Sooner(int64& First, int64 At) { if (At >= 0 && At < MaxUnits && (First < 0 || At < First)) First = At; }
	};

	static bool IsUnfinished(const FRow* P)
	{
		const FString Status = P ? Str(*P, TEXT("status")) : FString();
		return Status.IsEmpty() || Status == TEXT("open") || Status == TEXT("suspended");
	}

	static void LookAhead(const FRow& S, FOutlook& Out)
	{
		Out.bReads = IsReading(S);
		Out.Pays = NextPayment(S);
		if (!Out.bReads) return;
		Out.bLive = Bool(S, TEXT("live"));
		for (const TCHAR* Field : {TEXT("ask"), TEXT("again")})
			if (const FRow* Mark = Obj(S, Field))
			{
				Out.Ask = FMath::Min(Out.Ask, Int(*Mark, TEXT("seq")));
				Out.Since = FMath::Min(Out.Since, Int(*Mark, TEXT("at")));
			}
		if (S.HasField(TEXT("fresh")))
		{
			Out.Ask = FMath::Min(Out.Ask, Int(S, TEXT("cursor")));
			Out.Since = FMath::Min(Out.Since, Int(S, TEXT("clock")));
		}
		if (Bool(S, TEXT("follows_group"))) Out.Names.Append({TEXT("membership_changed"), TEXT("group_closed")});
		if (S.HasField(TEXT("last_day"))) Out.Names.Add(TEXT("day_started"));
		for (const FAsked& Asked : AskedBy(S))
			if (Asked.Part == TEXT("events")) Out.Counted.Add(Asked.Key);
		Out.Names.Append(Out.Counted);
		const bool bRuns = !S.HasField(TEXT("paused_at"));
		// The final instant still belongs to the player.
		if (bRuns && Int(S, TEXT("deadline")) > 0) FOutlook::Sooner(Out.Due, Int(S, TEXT("deadline")) + 1);
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const auto& Step = *AsRow(V);
			const FRow* P = ProgressOf(S, Str(Step, TEXT("quest_step_id")));
			if (!IsUnfinished(P)) continue;
			if (Step.HasField(TEXT("event"))) Out.Names.Add(Str(Step, TEXT("event")));
			for (const auto& Other : Arr(Step, TEXT("also"))) Out.Names.Add(Str(*AsRow(Other), TEXT("event")));
			if (bRuns && P && Str(*P, TEXT("status")) == TEXT("open") && P->HasField(TEXT("due"))) FOutlook::Sooner(Out.Due, Int(*P, TEXT("due")) + 1);
		}
	}

	/** Outlooks of committed records. A record that did not change is still the same object, so its outlook holds. */
	static TMap<FString, FOutlook>& Outlooks()
	{
		static TMap<FString, FOutlook> All;
		return All;
	}

	static TSharedPtr<FRow> HeldRow(const FRow& Root, const FString& Run)
	{
		const FRow* Family = Rows(Root, TEXT("runs"));
		const FValue* Slot = Family ? Family->Values.Find(*Run) : nullptr;
		return Slot && *Slot && (*Slot)->Type == EJson::Object ? (*Slot)->AsObject() : nullptr;
	}

	static FOutlook OutlookOf(const FString& Run, const FRow& S)
	{
		const auto* Known = Outlooks().Find(Run);
		if (const TSharedPtr<FRow> Row = Known ? Known->Row.Pin() : nullptr; Row && Row.Get() == &S) return *Known;
		FOutlook Out;
		LookAhead(S, Out);
		return Out;
	}

	/** What all runs together wait for. */
	struct FOverview
	{
		TWeakPtr<FRow> Module;
		TSet<FString> Names;
		int64 Due = -1, Waiting = MAX_int64;
		bool bReads = false, bLive = false;
	};

	static FOverview Survey(const FRow& Root, TMap<FString, FOutlook>* Kept = nullptr)
	{
		FOverview All;
		EachRun(Root, [&](const FString& Run, const FRow& S)
		{
			FOutlook Out = OutlookOf(Run, S);
			All.Names.Append(Out.Names);
			FOutlook::Sooner(All.Due, Out.Due);
			FOutlook::Sooner(All.Due, Out.Pays);
			All.bLive |= Out.bLive;
			All.bReads |= Out.bReads;
			// A run that has something left to do has been waiting since the moment up to which it is settled.
			All.Waiting = FMath::Min(All.Waiting, Out.Since);
			if (Bool(S, TEXT("alone"))) All.Waiting = FMath::Min(All.Waiting, Int(S, TEXT("clock")));
			if (Kept && (Out.bReads || Out.Pays >= 0))
			{
				Out.Row = HeldRow(Root, Run);
				Kept->Add(Run, MoveTemp(Out));
			}
			return true;
		});
		if (const FRow* Offers = Rows(Root, TEXT("$catalog")))
			for (const auto& Pair : Offers->Values)
				if (const FRow* Terms = Obj(*AsRow(Pair.Value), TEXT("terms")); Terms && Terms->HasField(TEXT("begins_for")))
					for (const auto& Pattern : Arr(*Terms, TEXT("begins"))) All.Names.Add(Str(*AsRow(Pattern), TEXT("event")));
		return All;
	}

	static int64 WorkOf(const FOverview& All, const FRow& Root, int64 Now)
	{
		// The answer names the moment since when something waits. An alarm that sees the same moment again and again knows
		// that a wake does not get on.
		const int64 Place = SharedPlace(Root), End = Committed(Root);
		auto Since = [&](int64 Seq)
		{
			for (; Seq <= End; ++Seq)
				if (const FRow* Event = EventAt(Root, Seq)) return FMath::Min(Now, Int(*Event, TEXT("at")));
			return Now;
		};
		// Somebody still reads alone, for example a run of an older save, or has a condition to ask.
		if (All.Waiting != MAX_int64) return FMath::Min(Now, All.Waiting);
		const FRow* Work = Rows(Root, TEXT("$work"));
		if (const FRow* Look = Work ? Obj(*Work, TEXT("look")) : nullptr) return FMath::Min(Now, Int(*Look, TEXT("at")));
		if (const FRow* Rules = Obj(Root, TEXT("rules")))
			if (const FRow* Readers = Obj(*Rules, TEXT("readers")))
				for (const auto& Pair : Readers->Values)
					if (!RunOfReader(FString(*Pair.Key)).IsEmpty()) return Since(Int(*Readers, FString(*Pair.Key)) + 1);
		// The reader was taken away, or the log is shorter than it should be.
		if (Place >= 0 ? ReaderAt(Root, TEXT("quests")) != Place || Trimmed(Root) > Place : All.bReads) return Since(FMath::Max(Place, Trimmed(Root)) + 1);
		if (Place >= 0 && Work && Work->HasField(TEXT("page"))) return Since(Place + 1);
		if (Place >= 0)
		{
			// Events of other kinds may wait. Move on before the reader holds back the cleanup of the log.
			if (End - Place > 256) return Since(Place + 1);
			for (int64 Seq = Place + 1; Seq <= End; ++Seq)
				if (const FRow* Event = EventAt(Root, Seq); Event && All.Names.Contains(Str(*Event, TEXT("event")))) return FMath::Min(Now, Int(*Event, TEXT("at")));
		}
		int64 First = All.Due;
		if (All.bLive)
		{
			const FRow* Clock = Work ? Obj(*Work, TEXT("clock")) : nullptr;
			FOutlook::Sooner(First, Clock ? Int(*Clock, TEXT("look_at")) : Now);
		}
		return First;
	}

	int64 NextWork(const FRow& Root, int64 Now)
	{
		// Only the alarm comes here, with committed rows. They never change, so the same object means the same quests. The
		// rows of a running plan can still change in place, so nothing about them may be kept.
		static FOverview Known;
		const FValue* Slot = Root.Values.Find(TEXT("quests"));
		const TSharedPtr<FRow> Module = Slot && *Slot && (*Slot)->Type == EJson::Object ? (*Slot)->AsObject() : nullptr;
		if (!Module) return -1;
		if (Known.Module.Pin() != Module)
		{
			TMap<FString, FOutlook> Kept;
			Known = Survey(Root, &Kept);
			Known.Module = Module;
			Outlooks() = MoveTemp(Kept);
		}
		return WorkOf(Known, Root, Now);
	}

	// ---- One run

	static void HoldRun(FESGContext& C, const FString& Run, const FString& Reason)
	{
		auto& S = EditRun(C, Run);
		auto& Held = Ensure(S, TEXT("held"));
		Held.SetStringField(TEXT("reason"), Reason);
		Held.SetNumberField(TEXT("seq"), Int(S, TEXT("cursor")) + 1);
		Held.SetNumberField(TEXT("at"), C.Now);
		Held.SetStringField(TEXT("session"), ESG::Opening::Session(C));
		S.RemoveField(TEXT("recount"));
		S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		KeepPlace(C, Run);
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Run);
		Payload.SetStringField(TEXT("subject"), Run);
		Payload.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Payload.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
		Payload.SetStringField(TEXT("reason"), Reason);
		Payload.SetNumberField(TEXT("decisive_seq"), Int(S, TEXT("cursor")) + 1);
		C.Emit(TEXT("quest_held"), Payload);
	}

	/** Everything of a run that somebody could see. Where it stands in the log is not part of it. */
	static FString Visible(const FRow& S)
	{
		FRow Copy(S);
		for (const TCHAR* Field : {TEXT("cursor"), TEXT("clock"), TEXT("ahead"), TEXT("live"), TEXT("ask"), TEXT("again"), TEXT("fresh"), TEXT("opened"), TEXT("asks"), TEXT("asks_from"), TEXT("member_history"), TEXT("alone"), TEXT("missed")}) Copy.RemoveField(Field);
		return Json(Copy);
	}

	/** With Until everything that ran out before this moment ends too, although the next event is not read yet. */
	static bool ReadOn(FESGContext& C, const FString& Run, int64 Through, bool bAlone, int64 Until)
	{
		auto& S = EditRun(C, Run);
		const FString Before = Visible(S);
		auto Marks = [](const FRow& Row) { return int32(Bool(Row, TEXT("live"))) + 2 * int32(Row.HasField(TEXT("ask"))) + 4 * int32(Row.HasField(TEXT("fresh"))) + 8 * int32(Row.HasField(TEXT("again"))); };
		const int32 Marked = Marks(S);
		if (S.HasField(TEXT("recount")))
		{
			// A recount that nobody continues would keep the log open for ever. If it cannot be finished, the counts stay as they are.
			FRow Page;
			Page.SetNumberField(TEXT("limit"), PageEvents);
			FString Refusal;
			if (!C.Attempt([&] { return Recount(C, EditRun(C, Run), Page); }, Refusal)) EditRun(C, Run).RemoveField(TEXT("recount"));
		}
		else if (!ReadEvents(C, S, Through, PageEvents) || (Until >= 0 && IsActive(S) && !EndUntil(C, S, Until))) return false;
		auto& Now = EditRun(C, Run);
		const FString After = Visible(Now);
		if (After.Len() > MostText) return C.Fail(TEXT("record_too_large"));
		const bool bChanged = !After.Equals(Before, ESearchCase::CaseSensitive);
		// Nothing happened to it. The shared position says that it has seen these events.
		if (!bChanged && !bAlone && Marked == Marks(Now)) return C.Fail(TEXT("unchanged"));
		if (bChanged) Now.SetNumberField(TEXT("revision"), Int(Now, TEXT("revision")) + 1);
		Close(C, Now);
		KeepPlace(C, Run);
		PlanRewards(C, Run, false);
		return C.Error.IsEmpty();
	}

	/** False when the plan has done enough for one page. */
	static bool Touch(FESGContext& C, const FString& Run, int64 Through, bool bAlone, int64& Count, int64 Until = -1)
	{
		FString Refusal;
		if (const FRow* S = FindRun(*C.Root, Run); !S || !IsReading(*S)) return true;
		// A run that finds no room in a fresh plan would never find any.
		const bool bFresh = C.IsFresh();
		if (C.Attempt([&] { return ReadOn(C, Run, Through, bAlone, Until); }, Refusal))
		{
			const FRow* S = FindRun(*C.Root, Run);
			C.Settled(S && WasInstant(*S) ? FMath::Max<int64>(1, Int(*S, TEXT("chain"))) : 0);
		}
		else if (Refusal != TEXT("unchanged"))
		{
			if (IsNotNow(Refusal, bFresh)) return false;
			HoldRun(C, Run, Refusal);
		}
		++Count;
		return C.Error.IsEmpty();
	}

	// ---- A log that is not whole

	/** Tell the host once which events nobody could read. Nothing is missing when "count" is zero. */
	static void TellGap(FESGContext& C, int64 From, int64 To, int64 Count, const FString& Run, bool bOpening = false)
	{
		if (bOpening && Count) ESG::Opening::Report(C, Run.IsEmpty() ? FString(TEXT("events")) : TEXT("runs/") + Run, TEXT("events_missed"));
		FRow Payload;
		Payload.SetStringField(TEXT("subject"), Run.IsEmpty() ? FString(TEXT("quests")) : Run);
		if (!Run.IsEmpty()) Payload.SetStringField(TEXT("run"), Run);
		Payload.SetNumberField(TEXT("from"), From);
		Payload.SetNumberField(TEXT("to"), To);
		Payload.SetNumberField(TEXT("count"), Count);
		C.Emit(TEXT("quest_reader_restored"), Payload);
	}

	/** An operator can take away a reader that holds the world back. Then the events behind it go, and the quests go on
	 * with the oldest one that is left. What they have counted so far stays. */
	static void Mend(FESGContext& C, bool bOpening = false)
	{
		const int64 Gone = Trimmed(*C.Root), Place = SharedPlace(*C.Root);
		int64 Low = MAX_int64;
		TArray<FString> Late;
		EachRun(*C.Root, [&](const FString& Run, const FRow& S)
		{
			if (!IsReading(S)) return true;
			if (!ReadsAlone(*C.Root, Run, S)) Low = FMath::Min(Low, Int(S, TEXT("cursor")));
			else if (const FRow* Draft = Obj(S, TEXT("recount")); Int(S, TEXT("cursor")) < Gone || (Draft && Int(*Draft, TEXT("cursor")) < Gone) || !HasOwnReader(*C.Root, Run)) Late.Add(Run);
			return true;
		});
		Late.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		for (const FString& Run : Late)
		{
			auto& S = EditRun(C, Run);
			const int64 From = Int(S, TEXT("cursor"));
			if (const FRow* Draft = Obj(S, TEXT("recount")); Draft && Int(*Draft, TEXT("cursor")) < Gone) S.RemoveField(TEXT("recount"));
			if (From < Gone)
			{
				S.SetNumberField(TEXT("cursor"), Gone);
				S.SetNumberField(TEXT("missed"), Int(S, TEXT("missed")) + Gone - From);
			}
			KeepPlace(C, Run);
			TellGap(C, From + 1, FMath::Max(From, Gone), FMath::Max<int64>(0, Gone - From), Run, bOpening);
		}
		// Runs of an earlier version have no common position yet. Their own ones are exact.
		const int64 From = Place >= 0 ? Place : Low == MAX_int64 ? -1 : Low;
		if (From < 0) return;
		const int64 Reader = ReaderAt(*C.Root, TEXT("quests"));
		const bool bTaken = Place >= 0 && Reader < 0;
		if (From >= Gone && Reader == Place && Place == From) return;
		SetSharedPlace(C, FMath::Max(From, Gone));
		if (From < Gone || bTaken) TellGap(C, From + 1, FMath::Max(From, Gone), FMath::Max<int64>(0, Gone - From), {}, bOpening);
	}

	// ---- Runs that read for themselves

	static bool CatchUp(FESGContext& C, int64& Budget, int64& Count)
	{
		// A reader without a run has nothing left to wait for.
		if (const FRow* Rules = Obj(*C.Root, TEXT("rules")))
			if (const FRow* Readers = Obj(*Rules, TEXT("readers")))
				for (const FString& Key : SortedKeys(*Readers))
				{
					const FString Run = RunOfReader(Key);
					const FRow* S = Run.IsEmpty() ? nullptr : FindRun(*C.Root, Run);
					if (!Run.IsEmpty() && (!S || !IsReading(*S))) Ensure(C.State(TEXT("rules")), TEXT("readers")).RemoveField(Key);
				}
		TArray<FString> Names;
		EachRun(*C.Root, [&](const FString& Run, const FRow& S)
		{
			if (IsReading(S) && ReadsAlone(*C.Root, Run, S)) Names.Add(Run);
			return true;
		});
		Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		bool bMore = false;
		for (const FString& Run : Names)
		{
			if (Budget <= 0) return true;
			--Budget;
			if (!Touch(C, Run, Committed(*C.Root), true, Count)) return true;
			const FRow* S = FindRun(*C.Root, Run);
			bMore |= S && IsReading(*S) && ReadsAlone(*C.Root, Run, *S);
		}
		return bMore;
	}

	// ---- Quests that begin by themselves

	/** The name of a run that begins by itself. */
	static FString BegunName(const FRow& Root, const FString& Quest, const FString& Owner, int64 Seq, int32 Number)
	{
		const FString Name = Quest + TEXT("_") + LexToString(Seq) + (Number ? TEXT("_") + LexToString(Number) : FString());
		// Two long names can begin alike, and the host may have given this one to a run of its own.
		auto Unique = [&] { return NameOf(*(Quest.Left(47) + TEXT("_")), Quest + TEXT("|") + Owner + TEXT("|") + LexToString(Seq)); };
		if (Name.Len() > 64) return Unique();
		const FRow* Other = FindRun(Root, Name);
		return Other && (Str(*Other, TEXT("quest_id")) != Quest || Str(*Other, TEXT("owner")) != Owner || Int(*Other, TEXT("trigger_seq")) != Seq) ? Unique() : Name;
	}

	static bool BeginsWith(const FRow& Terms, const FRow& Event)
	{
		const FString Name = Str(Event, TEXT("event"));
		if (!Terms.HasField(TEXT("begins_for")) || !Arr(Terms, TEXT("begins")).ContainsByPredicate([&](const FValue& V) { return Str(*AsRow(V), TEXT("event")) == Name; })) return false;
		FRow Nobody;
		for (const TCHAR* Field : {TEXT("args"), TEXT("roles"), TEXT("owner"), TEXT("quest_id")})
			if (Terms.HasField(Field)) Nobody.SetField(Field, Terms.TryGetField(Field));
		const FNames Names{&Nobody, RolesAt(Nobody), {}};
		return Arr(Terms, TEXT("begins")).ContainsByPredicate([&](const FValue& V) { return Matches(*AsRow(V), Event, Names); });
	}

	/** The names of all events that can begin a quest by itself. Most events are none of them. */
	static TSet<FString> Openers(const FRow& Root)
	{
		TSet<FString> Names;
		if (const FRow* All = Rows(Root, TEXT("$catalog")))
			for (const auto& Pair : All->Values)
				if (const FRow* Terms = Obj(*AsRow(Pair.Value), TEXT("terms")); Terms && Terms->HasField(TEXT("begins_for")) && !Bool(*AsRow(Pair.Value), TEXT("retired")))
					for (const auto& Pattern : Arr(*Terms, TEXT("begins"))) Names.Add(Str(*AsRow(Pattern), TEXT("event")));
		return Names;
	}

	static bool AnyBegins(const FRow& Root, int64 Seq, const TSet<FString>& Names)
	{
		const FRow* All = Rows(Root, TEXT("$catalog"));
		const FRow* Event = All && Names.Num() ? EventAt(Root, Seq) : nullptr;
		if (Event && Names.Contains(Str(*Event, TEXT("event"))))
			for (const auto& Pair : All->Values)
				if (const FRow* Terms = Obj(*AsRow(Pair.Value), TEXT("terms")); Terms && !Bool(*AsRow(Pair.Value), TEXT("retired")) && BeginsWith(*Terms, *Event)) return true;
		return false;
	}

	/** Keep the last mistake that stopped a quest from beginning. Not being allowed to have it now is none. */
	static void NoteStart(FESGContext& C, const FString& Quest, const FString& Owner, int64 Seq, const FString& Refusal)
	{
		static const TSet<FString> Usual{TEXT("quest_locked"), TEXT("quest_already_taken"), TEXT("quest_cooldown"), TEXT("run_limit"), TEXT("slot_occupied"),
			TEXT("unclaimed_reward"), TEXT("unpaid_failure"), TEXT("cycle_used"), TEXT("deadline_passed"), TEXT("trigger_missing"), TEXT("reused_evidence")};
		if (Usual.Contains(Refusal)) return;
		const FRow* Work = Rows(*C.Root, TEXT("$work"));
		const FRow* All = Work ? Obj(*Work, TEXT("refused")) : nullptr;
		const FRow* Last = All ? Obj(*All, Quest) : nullptr;
		if (Refusal.IsEmpty() && !Last) return;
		// Many events can lack somebody to begin for. One note about that is enough.
		if (Last && Owner.IsEmpty() && Str(*Last, TEXT("reason")) == Refusal) return;
		auto& Refused = Ensure(Ensure(C.State(TEXT("quests")), TEXT("$work")), TEXT("refused"));
		Refused.RemoveField(Quest);
		if (Refusal.IsEmpty()) return;
		auto& Note = Ensure(Refused, Quest);
		Note.SetStringField(TEXT("reason"), Refusal);
		if (!Owner.IsEmpty()) Note.SetStringField(TEXT("owner"), Owner);
		Note.SetNumberField(TEXT("seq"), Seq);
	}

	/** Start what this event begins. A quest that may not start for somebody is passed over. */
	static bool Begin(FESGContext& C, int64 Seq, FString& After, int64& Budget, int64& Count)
	{
		const FRow Event = *EventAt(*C.Root, Seq);
		const FRow* All = Rows(*C.Root, TEXT("$catalog"));
		for (const FString& Quest : All ? SortedKeys(*All) : TArray<FString>())
		{
			const FRow* Known = Definition(*C.Root, Quest);
			const FRow* Terms = Known && !Bool(*Known, TEXT("retired")) ? Obj(*Known, TEXT("terms")) : nullptr;
			if (!Terms || !BeginsWith(*Terms, Event)) continue;
			const FString For = Str(*Terms, TEXT("begins_for"));
			const TArray<FValue> Patterns = Arr(*Terms, TEXT("begins"));
			TArray<FString> Owners;
			if (For == TEXT("roster"))
				for (const auto& V : Arr(Event, TEXT("roster"))) { if (V->Type == EJson::String) Owners.AddUnique(V->AsString()); }
			else if (For == TEXT("person")) Owners = FESGContext::EventPeople(*C.Root, Event);
			else Owners.Add(For == TEXT("group") ? Str(Event, TEXT("group")) : For == TEXT("world") ? FString(TEXT("world")) : For == TEXT("owner") ? Str(*Terms, TEXT("owner")) :
				For == TEXT("event_owner") ? Str(Event, TEXT("owner")) : ActorOf(Event));
			if (For != TEXT("roster") && (Owners.IsEmpty() || !Id(Owners[0])))
			{
				// An event that nobody caused, or one without a group or an owner.
				NoteStart(C, Quest, {}, Seq, TEXT("nobody_to_begin_for"));
				continue;
			}
			// The place in a page is a name. So the order of the names decides, not that of the event.
			Owners.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
			// What follows from another quest or from a trigger continues its chain, and what somebody has caused begins a new one.
			const int64 Links = ChainOf(Event) > 0 ? ChainOf(Event) + 1 : FESGContext::EventOwner(Str(Event, TEXT("event"))) == TEXT("quests") ? 1 : 0;
			int32 Number = 0;
			for (const FString& Owner : Owners)
			{
				const FString Mark = Quest + TEXT("/") + Owner, Run = BegunName(*C.Root, Quest, Owner, Seq, Number++);
				if (!Id(Owner) || (!After.IsEmpty() && Mark.Compare(After, ESearchCase::CaseSensitive) <= 0) || FindRun(*C.Root, Run)) continue;
				if (Budget <= 0) return false;
				--Budget;
				FRow Args;
				Args.SetStringField(TEXT("run"), Run);
				Args.SetStringField(TEXT("quest_id"), Quest);
				Args.SetStringField(TEXT("owner"), Owner);
				Args.SetNumberField(TEXT("after"), Seq - 1);
				Args.SetArrayField(TEXT("begins"), Patterns);
				TGuardValue<int64> Round(C.Chain, Links);
				TGuardValue<FString> Person(C.Issuer, For == TEXT("group") || For == TEXT("world") ? C.Issuer : Owner);
				FString Refusal;
				const bool bFresh = C.IsFresh();
				if (C.Attempt([&] { return Accept(C, Args, &Event); }, Refusal)) C.Settled(Links);
				else if (IsNotNow(Refusal, bFresh)) return false;
				NoteStart(C, Quest, Owner, Seq, Refusal);
				++Count;
				After = Mark;
			}
		}
		return C.Error.IsEmpty();
	}

	/** A quest can only begin for somebody who is done with the last one. So everything that ran out or was decided before
	 * this event ends first. False when that needs another plan. */
	static bool EndBefore(FESGContext& C, int64 Place, int64 At, int64& Budget, int64& Count)
	{
		bool bBehind = false;
		TArray<FString> Late;
		EachRun(*C.Root, [&](const FString& Run, const FRow& S)
		{
			if (!IsReading(S)) return true;
			// Whoever reads alone has not come this far yet. The next plan goes on with that before anything else.
			if (Reached(*C.Root, Run, S) < Place) bBehind = true;
			else if (const FOutlook Out = OutlookOf(Run, S); (Out.Due >= 0 && Out.Due <= At) || Out.Ask <= Place) Late.Add(Run);
			return true;
		});
		Late.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		for (const FString& Run : Late)
		{
			if (Budget <= 0) return false;
			--Budget;
			if (!Touch(C, Run, Place, false, Count, At)) return false;
		}
		return !bBehind;
	}

	void LookAgain(FESGContext& C)
	{
		if (auto& Look = Ensure(Ensure(C.State(TEXT("quests")), TEXT("$work")), TEXT("look")); !Look.HasField(TEXT("at"))) Look.SetNumberField(TEXT("at"), C.Now);
	}

	// ---- The shared page

	static bool Fits(const FRow& Root, const FRow& S, const FOutlook& Out, const FRow& Event)
	{
		const FString Name = Str(Event, TEXT("event"));
		if (!Out.Names.Contains(Name) || Int(Event, TEXT("seq")) <= Int(S, TEXT("cursor"))) return false;
		if (Bool(S, TEXT("follows_group")) && (Name == TEXT("membership_changed") || Name == TEXT("group_closed")) && Str(Event, TEXT("group")) == Str(S, TEXT("owner"))) return true;
		if ((S.HasField(TEXT("last_day")) && Name == TEXT("day_started")) || Out.Counted.Contains(Name)) return true;
		return Arr(S, TEXT("steps")).ContainsByPredicate([&](const FValue& V)
		{
			const FRow* P = ProgressOf(S, Str(*AsRow(V), TEXT("quest_step_id")));
			return P && Qualifies(Root, S, *AsRow(V), *P, Event);
		});
	}

	static FRow& EditWork(FESGContext& C, const TCHAR* Name) { return Ensure(Ensure(C.State(TEXT("quests")), TEXT("$work")), Name); }
	static void ForgetWork(FESGContext& C, const TCHAR* Name)
	{
		const FRow* Work = Rows(*C.Root, TEXT("$work"));
		if (Work && Work->HasField(Name)) Ensure(C.State(TEXT("quests")), TEXT("$work")).RemoveField(Name);
	}

	/** Read the log once for everybody. True when something is left for another plan. */
	static bool ReadPages(FESGContext& C, int64& Budget, int64& Count)
	{
		const int64 End = Committed(*C.Root);
		while (C.Error.IsEmpty())
		{
			const int64 From = SharedPlace(*C.Root);
			if (From < 0)
			{
				// The last run has ended in the middle of a page.
				for (const TCHAR* Part : {TEXT("page"), TEXT("look"), TEXT("clock")}) ForgetWork(C, Part);
				return false;
			}
			// Where an unfinished page went on, or a new page.
			const FRow* Work = Rows(*C.Root, TEXT("$work"));
			const FRow* Open = Work ? Obj(*Work, TEXT("page")) : nullptr;
			if (Open && Int(*Open, TEXT("from")) != From) Open = nullptr;
			FString After = Open ? Str(*Open, TEXT("after")) : FString(), Begun = Open ? Str(*Open, TEXT("begun")) : FString();
			int64 Through = Open ? Int(*Open, TEXT("through")) : 0;
			// Every condition is asked once at the end of the log, for example after the world was opened. A native caller
			// without a plan has nobody who watches the world.
			const bool bLook = !C.Found || (Work && Work->HasField(TEXT("look")));
			auto Stop = [&](bool bBeginning)
			{
				auto& Page = EditWork(C, TEXT("page"));
				Page.SetNumberField(TEXT("from"), From);
				if (bBeginning) Page.SetStringField(TEXT("begun"), Begun);
				else Page.RemoveField(TEXT("begun"));
				if (!bBeginning) Page.SetNumberField(TEXT("through"), Through);
				Page.SetStringField(TEXT("after"), After);
				return true;
			};
			if (!Through)
			{
				// A quest begins at its event. So a page never reaches over an event that begins one: everybody has read up to it first.
				const TSet<FString> Opening = Openers(*C.Root);
				if (AnyBegins(*C.Root, From + 1, Opening) && (!EndBefore(C, From, Int(*EventAt(*C.Root, From + 1), TEXT("at")), Budget, Count) ||
					!Begin(C, From + 1, Begun, Budget, Count))) return C.Error.IsEmpty() ? Stop(true) : true;
				Through = FMath::Min(End, From + PageEvents);
				for (int64 Seq = From + 2; Seq <= Through; ++Seq)
					if (AnyBegins(*C.Root, Seq, Opening)) Through = Seq - 1;
			}
			TArray<const FRow*> Events;
			int64 Last = -1;
			int64 Hole = 0, HoleEnd = 0, Lost = 0;
			for (int64 Seq = From + 1; Seq <= Through; ++Seq)
			{
				const FRow* Event = EventAt(*C.Root, Seq);
				if (!Event)
				{
					Hole = Hole ? Hole : Seq;
					HoleEnd = Seq;
					++Lost;
					continue;
				}
				Events.Add(Event);
				Last = FMath::Max(Last, Int(*Event, TEXT("at")));
			}
			const bool bEnd = Through >= End;
			// A quest that began just now has replaced the rows.
			Work = Rows(*C.Root, TEXT("$work"));
			const FRow* Clock = Work ? Obj(*Work, TEXT("clock")) : nullptr;
			const bool bTick = bEnd && (!Clock || Int(*Clock, TEXT("look_at")) <= C.Now);
			TArray<FString> Names;
			EachRun(*C.Root, [&](const FString& Run, const FRow& S)
			{
				const FOutlook Out = OutlookOf(Run, S);
				if (!Out.bReads || ReadsAlone(*C.Root, Run, S)) return true;
				const bool bDue = Out.Due >= 0 && Out.Due <= (bEnd ? FMath::Max(Last, C.Now) : Last);
				if (bDue || Out.Ask <= Through || (bEnd && bLook && S.HasField(TEXT("asks"))) || (bTick && Out.bLive) ||
					Events.ContainsByPredicate([&](const FRow* Event) { return Fits(*C.Root, S, Out, *Event); })) Names.Add(Run);
				return true;
			});
			Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
			for (const FString& Run : Names)
			{
				if (!After.IsEmpty() && Run.Compare(After, ESearchCase::CaseSensitive) <= 0) continue;
				if (Budget <= 0) return Stop(false);
				--Budget;
				if (!Touch(C, Run, Through, false, Count)) return C.Error.IsEmpty() ? Stop(false) : true;
				After = Run;
			}
			ForgetWork(C, TEXT("page"));
			if (Lost) TellGap(C, Hole, HoleEnd, Lost, {});
			// The last run may have ended and taken the reader with it.
			if (const int64 Place = SharedPlace(*C.Root); Place >= 0 && Place < Through) SetSharedPlace(C, Through);
			if (!bEnd) continue;
			ForgetWork(C, TEXT("look"));
			// Nobody reads any more, for example after the definition of the last quest that began by itself was retired.
			bool bNeeded = BeginsAlone(*C.Root), bLive = false;
			EachRun(*C.Root, [&](const FString&, const FRow& S)
			{
				bNeeded |= IsReading(S);
				bLive |= IsReading(S) && Bool(S, TEXT("live"));
				return !bNeeded || !bLive;
			});
			if (!bNeeded) SetSharedPlace(C, -1);
			if (!bLive) ForgetWork(C, TEXT("clock"));
			else if (bTick) EditWork(C, TEXT("clock")).SetNumberField(TEXT("look_at"), C.Now + LookEvery);
			return false;
		}
		return false;
	}

	/** True when a run has something to do that belongs to a moment before now. */
	static bool IsBehind(const FESGContext& C, const FString& Run, const FRow& S)
	{
		const FOutlook Out = OutlookOf(Run, S);
		if (Out.Ask != MAX_int64 || (Out.Due >= 0 && Out.Due <= C.Now)) return true;
		for (int64 Seq = Reached(*C.Root, Run, S) + 1, End = Committed(*C.Root); Seq <= End; ++Seq)
			if (const FRow* Event = EventAt(*C.Root, Seq); Event && Fits(*C.Root, S, Out, *Event)) return true;
		return false;
	}

	void SettleUntilNow(FESGContext& C, const TMap<FString, bool>& Names)
	{
		int64 Budget = 64, Count = 0;
		bool bOffers = false;
		TArray<FString> Order;
		Names.GetKeys(Order);
		Order.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		for (const FString& Run : Order)
		{
			if (Run.StartsWith(TEXT("$")))
			{
				bOffers = true;
				continue;
			}
			// A run reads a page of events in one go. Behind a long sleep there can be more of them.
			for (int32 Round = 0; Round < 32 && Budget > 0 && C.Error.IsEmpty(); ++Round)
			{
				const FRow* S = FindRun(*C.Root, Run);
				const FRow* Work = Rows(*C.Root, TEXT("$work"));
				// All conditions can wait to be asked. Then nobody knows which run has come to something.
				const bool bLook = !Round && Work && Work->HasField(TEXT("look"));
				if (!S || !IsReading(*S) || (!bLook && !IsBehind(C, Run, *S))) break;
				--Budget;
				if (!Touch(C, Run, Committed(*C.Root), ReadsAlone(*C.Root, Run, *S), Count)) return;
			}
		}
		if (!bOffers) return;
		// A quest that begins by itself begins at its event. The shared reader knows where that is.
		const TSet<FString> Opening = Openers(*C.Root);
		for (int64 Seq = SharedPlace(*C.Root) + 1, End = Committed(*C.Root); Seq > 0 && Seq <= End; ++Seq)
			if (AnyBegins(*C.Root, Seq, Opening))
			{
				ReadPages(C, Budget, Count);
				return;
			}
	}

	bool SettleAll(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		const int64 Limit = Positive(A, TEXT("limit"), 16, 128);
		if (!Limit) return C.Fail(TEXT("invalid_page"));
		int64 Budget = Limit, Count = 0;
		ForgetUse(C);
		Mend(C);
		const FRow* Work = Rows(*C.Root, TEXT("$work"));
		if (Obj(*C.Root, TEXT("quests")) && (!Work || !Work->HasField(TEXT("watch"))))
		{
			// A world that nobody has opened with this version. From now on every change of a run keeps the notes in order.
			if (MendWatch(C, Budget)) EditWork(C, TEXT("watch")).SetNumberField(TEXT("since"), C.Now);
			if (Rows(*C.Root, TEXT("$asks"))) LookAgain(C);
		}
		bool bMore = CatchUp(C, Budget, Count);
		const bool bLook = Rows(*C.Root, TEXT("$work")) && Rows(*C.Root, TEXT("$work"))->HasField(TEXT("look"));
		bMore |= C.Error.IsEmpty() && ReadPages(C, Budget, Count);
		if (!C.Error.IsEmpty()) return false;
		if (bLook || !C.Found)
			for (const FString& Run : RunNames(*C.Root, [](const FRow& S)
				{
					bool bWaits = false;
					EachWait(S, [&](const FString&, const FString&, const FString&, const FValue&) { bWaits = true; });
					return bWaits;
				})) WakePayments(C, Run);
		// First everybody reads and only then somebody is paid, so no quest sees what another one has just caused.
		const TArray<FString> Due = bMore ? TArray<FString>() : RunNames(*C.Root, [&](const FRow& S)
		{
			const int64 At = NextPayment(S);
			return At >= 0 && At <= C.Now;
		});
		for (const FString& Run : Due)
		{
			// Without a budget the page has ended. What this run still owes is left for the next one.
			if (Budget > 0) PayDue(C, Run, Budget, Count);
			if (Budget > 0) continue;
			const FRow* S = FindRun(*C.Root, Run);
			const int64 At = S ? NextPayment(*S) : -1;
			bMore |= Run != Due.Last() || (At >= 0 && At <= C.Now);
			break;
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetBoolField(TEXT("more"), bMore);
		C.Output->SetNumberField(TEXT("through"), FMath::Max<int64>(0, SharedPlace(*C.Root)));
		return C.Error.IsEmpty();
	}

	// ---- What the host can do about a run that was put aside

	bool Repair(FESGContext& C, const FRow& A)
	{
		const FString Run = Str(A, TEXT("run")), Reward = Str(A, TEXT("reward_id"));
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		if (!FindRun(*C.Root, Run)) return C.Fail(TEXT("missing_quest"));
		if (!OptionalIntegers(A, {TEXT("skip")}, 1) || !OptionalIds(A, {TEXT("reward_id"), TEXT("recipient")}) || !OptionalFields(A, EJson::Boolean, {TEXT("to_now"), TEXT("forgive")})) return C.Fail(TEXT("invalid_repair"));
		if (!Reward.IsEmpty())
		{
			// Try a payment again that was given up, without waiting for the player.
			auto& S = EditRun(C, Run);
			const FRow* Claims = Obj(S, TEXT("claims"));
			const FRow* Claim = Claims ? Obj(*Claims, Reward) : nullptr;
			if (!Claim || !Obj(*Claim, TEXT("deliver"))) return C.Fail(TEXT("claim_unavailable"));
			auto& Plans = Ensure(Ensure(Ensure(S, TEXT("claims")), Reward), TEXT("deliver"));
			for (const FString& Who : SortedKeys(Plans))
			{
				if (A.HasField(TEXT("recipient")) && Who != Str(A, TEXT("recipient"))) continue;
				RetryPlan(Ensure(Plans, Who), C.Now);
			}
			int64 Budget = 128, Count = 0;
			PayDue(C, Run, Budget, Count);
			Describe(C, Run, true, *C.Output);
			return true;
		}
		if (Bool(A, TEXT("forgive")))
		{
			// A debt that nobody can pay any more must not stay in the way of the next run.
			auto& S = EditRun(C, Run);
			if (!Bool(S, TEXT("failure_pending"))) return C.Fail(TEXT("no_obligation"));
			S.SetBoolField(TEXT("failure_pending"), false);
			S.RemoveField(TEXT("fine"));
			S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
			Close(C, S);
			Describe(C, Run, true, *C.Output);
			return true;
		}
		auto& S = EditRun(C, Run);
		if (!S.HasField(TEXT("held"))) return C.Fail(TEXT("not_held"));
		const int64 End = Committed(*C.Root);
		int64 Place = Bool(A, TEXT("to_now")) ? End : FMath::Min(End, Int(S, TEXT("cursor")) + Int(A, TEXT("skip")));
		if (Place < Trimmed(*C.Root)) return C.Fail(TEXT("history_unavailable"));
		S.RemoveField(TEXT("held"));
		S.SetNumberField(TEXT("cursor"), Place);
		// The world must be sure that it goes on now. Otherwise it stays aside and the host learns why.
		KeepPlace(C, Run);
		if (!ReadEvents(C, S, End, PageEvents)) return false;
		S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Run);
		Payload.SetStringField(TEXT("subject"), Run);
		Payload.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Payload.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
		C.Emit(TEXT("quest_repaired"), Payload);
		Close(C, S);
		KeepPlace(C, Run);
		PlanRewards(C, Run);
		C.Output = MakeShared<FRow>();
		Describe(C, Run, true, *C.Output);
		return C.Error.IsEmpty();
	}

	/** Everything that waits for the host, and how far the reading has come. */
	bool Backlog(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		int32 Left = int32(Positive(A, TEXT("limit"), 64, 512));
		if (!Left) return C.Fail(TEXT("invalid_page"));
		const int64 End = Committed(*C.Root), Place = SharedPlace(*C.Root);
		auto& Out = *C.Output;
		Out.SetNumberField(TEXT("latest"), End);
		Out.SetNumberField(TEXT("oldest"), Trimmed(*C.Root) + 1);
		Out.SetNumberField(TEXT("through"), Place < 0 ? End : Place);
		Out.SetNumberField(TEXT("next_at"), WorkOf(Survey(*C.Root), *C.Root, C.Now));
		int64 Active = 0, Owed = 0;
		auto Note = [&](const TCHAR* List, const FString& Key) -> FRow*
		{
			if (--Left >= 0) return &Ensure(Ensure(Out, List), Key);
			Out.SetBoolField(TEXT("more"), true);
			return nullptr;
		};
		for (const FString& Run : RunNames(*C.Root, [](const FRow&) { return true; }))
		{
			const FRow& S = *FindRun(*C.Root, Run);
			Active += IsActive(S);
			Owed += !IsOpen(S) && Owes(S);
			if (const FRow* Held = Obj(S, TEXT("held")))
				if (FRow* Row = Note(TEXT("held"), Run)) Row->Values.Append(Held->Values);
			if (IsReading(S) && ReadsAlone(*C.Root, Run, S))
				if (FRow* Row = Note(TEXT("behind"), Run))
				{
					Row->SetNumberField(TEXT("through"), Int(S, TEXT("cursor")));
					Row->SetBoolField(TEXT("recount"), S.HasField(TEXT("recount")));
				}
			if (Bool(S, TEXT("failure_pending")))
				if (FRow* Row = Note(TEXT("penalties"), Run))
				{
					Row->SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
					if (const FRow* Fine = Obj(S, TEXT("fine"))) Row->Values.Append(Fine->Values);
				}
			if (const FRow* Progress = Obj(S, TEXT("progress")); Progress && IsActive(S))
				for (const FString& Name : SortedKeys(*Progress))
					if (const FRow* P = Obj(*Progress, Name); P->HasField(TEXT("unknown")) && Str(*P, TEXT("status")) == TEXT("open"))
						if (FRow* Row = Note(TEXT("unanswered"), Run + TEXT("/") + Name)) Row->SetField(TEXT("reason"), P->TryGetField(TEXT("unknown")));
			if (const FRow* Lost = Obj(S, TEXT("lost")))
				for (const FString& Role : SortedKeys(*Lost))
					if (FRow* Row = Note(TEXT("lost"), Run + TEXT("/") + Role)) Row->SetField(TEXT("person"), Lost->TryGetField(Role));
			const FRow* Claims = Obj(S, TEXT("claims"));
			if (!Claims) continue;
			for (const FString& Key : SortedKeys(*Claims))
			{
				const FRow& Claim = *Obj(*Claims, Key);
				if (Bool(Claim, TEXT("unassigned")))
					if (FRow* Row = Note(TEXT("unassigned"), Run + TEXT("/") + Key)) Row->SetNumberField(TEXT("earned"), Int(Claim, TEXT("earned")));
				const FRow* Blocked = Obj(Claim, TEXT("blocked"));
				const FRow* Plans = Obj(Claim, TEXT("deliver"));
				if (!Blocked) continue;
				for (const FString& Who : SortedKeys(*Blocked))
					if (FRow* Row = Note(TEXT("blocked"), Run + TEXT("/") + Key + TEXT("/") + Who))
					{
						Row->SetStringField(TEXT("reason"), Str(*Blocked, Who, TEXT("delivery_blocked")));
						if (const FRow* Plan = Plans ? Obj(*Plans, Who) : nullptr) Row->Values.Append(Plan->Values);
					}
			}
		}
		const FRow* Work = Rows(*C.Root, TEXT("$work"));
		if (const FRow* Refused = Work ? Obj(*Work, TEXT("refused")) : nullptr)
			for (const FString& Quest : SortedKeys(*Refused))
				if (FRow* Row = Note(TEXT("not_started"), Quest)) Row->Values.Append(Obj(*Refused, Quest)->Values);
		Out.SetNumberField(TEXT("active"), Active);
		Out.SetNumberField(TEXT("owed"), Owed);
		return true;
	}

	// ---- An old world in a new version of the game

	/** A payment that was given up gets another chance. The bag may be empty by now. */
	static bool HasGivenUp(const FRow& S)
	{
		if (const FRow* Fine = Obj(S, TEXT("fine")); Fine && Bool(*Fine, TEXT("held"))) return true;
		if (const FRow* Claims = Obj(S, TEXT("claims")))
			for (const auto& Pair : Claims->Values)
				if (const FRow* Plans = Obj(*AsRow(Pair.Value), TEXT("deliver")))
					for (const auto& Plan : Plans->Values)
						if (Bool(*AsRow(Plan.Value), TEXT("held"))) return true;
		return false;
	}

	static bool Reopen(FESGContext& C, const FString& Run, const FString& Session)
	{
		// What a visitor has brought keeps the version of their home, or it could not go back.
		const FRow& Old = *FindRun(*C.Root, Run);
		const bool bVisitor = Old.HasField(TEXT("visitor")) && IsVisiting(*C.Root, Str(Old, TEXT("owner")));
		const FRow* Known = bVisitor ? nullptr : Definition(*C.Root, Str(Old, TEXT("quest_id")));
		const bool bRetired = Known && Bool(*Known, TEXT("retired"));
		const int64 Version = Known ? Int(*Known, TEXT("version")) : 0;
		auto& S = EditRun(C, Run);
		const FString Before = Visible(S);
		S.RemoveField(TEXT("writing"));
		if (HasGivenUp(S))
		{
			if (S.HasField(TEXT("fine"))) RetryPlan(Ensure(S, TEXT("fine")), C.Now);
			auto& Claims = Ensure(S, TEXT("claims"));
			for (const FString& Key : SortedKeys(Claims))
				if (Obj(*Obj(Claims, Key), TEXT("deliver")))
				{
					auto& Plans = Ensure(Ensure(Claims, Key), TEXT("deliver"));
					for (const FString& Who : SortedKeys(Plans)) RetryPlan(Ensure(Plans, Who), C.Now);
				}
		}
		if (S.HasField(TEXT("held")) && Trimmed(*C.Root) <= Int(S, TEXT("cursor")))
		{
			// What stopped it may be repaired in this version.
			FString Refusal;
			if (C.Attempt([&]
			{
				auto& Trial = EditRun(C, Run);
				Trial.RemoveField(TEXT("held"));
				KeepPlace(C, Run);
				return ReadEvents(C, Trial, Committed(*C.Root), PageEvents);
			}, Refusal)) KeepPlace(C, Run);
			else ESG::Opening::Report(C, TEXT("runs/") + Run, Refusal);
		}
		else if (S.HasField(TEXT("held"))) ESG::Opening::Report(C, TEXT("runs/") + Run, Str(*Obj(S, TEXT("held")), TEXT("reason")));
		if (const FRow& Now = *FindRun(*C.Root, Run); IsActive(Now) && bRetired)
		{
			auto& Gone = EditRun(C, Run);
			Gone.SetNumberField(TEXT("clock"), FMath::Max(Int(Gone, TEXT("clock")), C.Now));
			if (!Finalize(C, Gone, TEXT("retired"), {}, TEXT("retired"))) return false;
		}
		else if (IsActive(Now) && Version > Int(Now, TEXT("version")) && !Now.HasField(TEXT("held")))
		{
			FString Refusal;
			if (!C.Attempt([&]
			{
				// Finish what was still to be read under the old terms first.
				const int64 End = Committed(*C.Root);
				if (!ReadEvents(C, EditRun(C, Run), End, 512)) return false;
				if (!IsActive(EditRun(C, Run))) return true;
				return Int(EditRun(C, Run), TEXT("cursor")) >= End ? Upgrade(C, Run, FRow()) : C.Fail(TEXT("advance_required"));
			}, Refusal)) ESG::Opening::Report(C, TEXT("runs/") + Run, Refusal);
		}
		auto& Last = EditRun(C, Run);
		// Each session tries once, whatever came of it.
		Last.SetStringField(TEXT("opened_in"), Session);
		if (!Visible(Last).Equals(Before, ESearchCase::CaseSensitive)) Last.SetNumberField(TEXT("revision"), Int(Last, TEXT("revision")) + 1);
		Close(C, Last);
		KeepPlace(C, Run);
		PlanRewards(C, Run);
		return C.Error.IsEmpty();
	}

	void OpenWorld(FESGContext& C, int64& Budget, bool& bMore)
	{
		const FString Session = ESG::Opening::Session(C);
		// Another version of the game may have opened this world without quests. Then nobody has kept their events.
		Mend(C, true);
		const FRow* Family = Rows(*C.Root, TEXT("runs"));
		const bool bFamily = Family && !Family->HasTypedField<EJson::String>(TEXT("run"));
		const TArray<FString> Names = RunNames(*C.Root, [&](const FRow& S)
		{
			if (Str(S, TEXT("opened_in")) == Session || S.HasField(TEXT("travelling"))) return false;
			const FRow* Known = IsActive(S) ? Definition(*C.Root, Str(S, TEXT("quest_id"))) : nullptr;
			const bool bOld = !bFamily || Obj(*Family, Str(S, TEXT("run"))) != &S;
			return bOld || S.HasField(TEXT("writing")) || S.HasField(TEXT("held")) || HasGivenUp(S) || LacksPlan(*C.Root, S) || (Known && (Bool(*Known, TEXT("retired")) || Int(*Known, TEXT("version")) > Int(S, TEXT("version"))));
		});
		for (const FString& Run : Names)
		{
			if (Budget <= 0)
			{
				bMore = true;
				return;
			}
			--Budget;
			FString Refusal;
			const bool bFresh = C.IsFresh();
			if (C.Attempt([&] { return Reopen(C, Run, Session); }, Refusal)) continue;
			if (IsNotNow(Refusal, bFresh))
			{
				bMore = true;
				return;
			}
			ESG::Opening::Report(C, TEXT("runs/") + Run, Refusal);
			EditRun(C, Run).SetStringField(TEXT("opened_in"), Session);
		}
		if (!Obj(*C.Root, TEXT("quests"))) return;
		if (!MendWatch(C, Budget))
		{
			bMore = true;
			return;
		}
		if (const FRow* Work = Rows(*C.Root, TEXT("$work")); !Work || !Work->HasField(TEXT("watch"))) EditWork(C, TEXT("watch")).SetNumberField(TEXT("since"), C.Now);
		// Another version of the game can answer a condition in another way, and nobody has watched while it was opened.
		if (Rows(*C.Root, TEXT("$asks"))) LookAgain(C);
	}

	// ---- Finished runs leave

	static void PruneQuests(FESGContext& C, int64 Before, ESG::Retention::FBudget& Budget)
	{
		// The books of a closed group leave too. Then a new group can bear its name, and only this mark tells them apart.
		for (const FString& Run : RunNames(*C.Root, [&](const FRow& S) { return !IsOpen(S) && Int(S, TEXT("generation"), 1) >= 0 && HasLostGroup(*C.Root, S); }))
			EditRun(C, Run).SetNumberField(TEXT("generation"), -1);
		const auto Names = RunNames(*C.Root, [&](const FRow& S)
		{
			// Saves of earlier versions only know when a run was decided.
			// What a visitor has played goes home with them.
			return !IsOpen(S) && !Owes(S) && !S.HasField(TEXT("writing")) && Int(S, TEXT("closed_at"), Int(S, TEXT("ended_at"))) < Before &&
				!(Bool(S, TEXT("travels")) && IsVisiting(*C.Root, Str(S, TEXT("owner"))));
		});
		for (const FString& Run : Names)
		{
			if (Budget.Left <= 0)
			{
				Budget.bMore = true;
				return;
			}
			const FRow Gone = EditRun(C, Run);
			Remember(C, Run, Gone);
			Ensure(C.State(TEXT("quests")), TEXT("runs")).RemoveField(Run);
			--Budget.Left;
			++Budget.Removed.FindOrAdd(TEXT("quests/runs"));
		}
		// The places of a viewer are needed as long as one of their quests is open, however long ago somebody named them.
		ESG::Retention::Drop(C, TEXT("quests"), TEXT("$views"), Budget, [&](const FString& Viewer, const FRow& Row)
		{
			return ESG::Retention::Ended(Row, Before, TEXT("published_at")) && RunNames(*C.Root, [&](const FRow& S) { return IsOpen(S) && AllowedViewer(*C.Root, S, Viewer); }).IsEmpty();
		});
		TSet<FString> Playing;
		EachRun(*C.Root, [&](const FString&, const FRow& S)
		{
			Playing.Add(Str(S, TEXT("owner")));
			return true;
		});
		ESG::Retention::Drop(C, TEXT("quests"), TEXT("$ledger"), Budget, [&](const FString&, const FRow& Row)
		{
			// A group with the same name is another group now. And a scenario is an instance that ends: its memory stays as
			// long again as its runs did, and at least until all of them have left.
			return HasLostGroup(*C.Root, Row) || (Str(Row, TEXT("holder")) == TEXT("scenario") && ESG::Retention::Ended(Row, Before, TEXT("noted_at")) && !Playing.Contains(Str(Row, TEXT("owner"))));
		});
	}
}

void RegisterESGQuestWork()
{
	ESG::Opening::Register(TEXT("quests"), &ESG::Quests::OpenWorld);
	ESG::Retention::Register(TEXT("quests"), &ESG::Quests::PruneQuests);
}

void UnregisterESGQuestWork()
{
	ESG::Opening::Unregister(TEXT("quests"));
	ESG::Retention::Unregister(TEXT("quests"));
	ESG::Quests::Outlooks().Reset();
}
