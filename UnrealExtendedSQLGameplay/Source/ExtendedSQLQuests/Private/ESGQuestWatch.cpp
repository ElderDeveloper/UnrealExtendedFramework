// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

// The family "$asks" notes which rows the open conditions of quests ask about. Behind every plan the rows before and
// after it are compared, but only those that somebody asks about. So a condition is asked again whatever has changed its
// answer, with or without an event. And before a change can hide how things were, everything that was due until then is
// settled with the rows from before the plan. That is why it does not matter how late the host looks. Conditions that
// count events are no concern of a plan. The reader of the log asks them at each of these events.
namespace ESG::Quests
{
	/** More runs than this are not asked behind the plan that concerns them, but by the next wake. */
	static constexpr int32 MostLooks = 32;

	const FRow*& Earlier()
	{
		static const FRow* Then = nullptr;
		return Then;
	}

	// ---- What a question reads

	/** The part of the world that answers a question. Only questions are listed that read nothing else. */
	static FString PartOf(const FString& Question)
	{
		static const TMap<FString, FString> Known = []
		{
			TMap<FString, FString> All;
			const TCHAR* Lines[] = {
				TEXT("facts rule_read rule_fact"), TEXT("words rule_word"), TEXT("groups rule_group rule_members"), TEXT("settings rule_setting_read"),
				TEXT("totals rule_total"), TEXT("debts rule_debt"), TEXT("events rule_count"), TEXT("clock rule_now rule_world"),
				TEXT("attributes attribute_amount attribute_reach attribute_reach_why attribute_explain attribute_relation"),
				TEXT("items item_count item_tagged item_weight item_inspect item_pin_read item_job_status item_attempt_status item_compare item_watch item_gives"),
				TEXT("effects effect_stacks effect_labels effect_levels effect_left"), TEXT("progression progression_meter progression_knowledge"),
				TEXT("loot loot_times loot_receipt"), TEXT("dialogue dialogue_memory dialogue_times dialogue_visited"),
				TEXT("interactions interaction_outcome interaction_read"), TEXT("scenarios scenario_active scenario_read scenario_round_status"),
				TEXT("simulation simulation_read"), TEXT("quests quest_status quest_step_count quest_rewards quest_can_start quest_wait")};
			for (const TCHAR* Line : Lines)
			{
				TArray<FString> Words;
				FString(Line).ParseIntoArrayWS(Words);
				for (int32 I = 1; I < Words.Num(); ++I) All.Add(Words[I], Words[0]);
			}
			return All;
		}();
		const FString* Part = Known.Find(Question);
		return Part ? *Part : FString(TEXT("any"));
	}

	FValue MeterOf(const FRow& Step)
	{
		const FRow* Spec = Obj(Step, TEXT("measure"));
		if (!Spec) return {};
		auto Asked = MakeShared<FRow>(*Spec);
		if (!Asked->HasField(TEXT("ask"))) Asked->SetStringField(TEXT("ask"), TEXT("rule_read"));
		return MakeShared<FJsonValueObject>(Asked);
	}

	/** Seen holds the questions that were followed into what they ask themselves. One of them can lead back to another. */
	static void Collect(const FRow& Root, const FValue& Condition, const FString& Who, TArray<FAsked>& Out, TSet<FString>& Seen, int32 Depth)
	{
		if (!Condition || Depth > 64) return;
		if (Condition->Type == EJson::Array)
		{
			for (const auto& Part : Condition->AsArray()) Collect(Root, Part, Who, Out, Seen, Depth + 1);
			return;
		}
		const FRow* O = AsRow(Condition);
		if (!O) return;
		auto Add = [&](const FString& Part, const FString& Owner = {}, const FString& Key = {})
		{
			// A name that is filled in later can be anybody.
			Out.Add({Part, Id(Owner) ? Owner : FString(TEXT("*")), Id(Key) ? Key : FString(TEXT("*"))});
		};
		auto Follow = [&](const FString& Name, const FValue& Inner, const FString& Person)
		{
			bool bKnown = false;
			Seen.Add(Name + TEXT("|") + Person, &bKnown);
			if (!bKnown) Collect(Root, Inner, Person, Out, Seen, Depth + 1);
		};
		if (O->HasField(TEXT("each")) && O->HasField(TEXT("group"))) Add(TEXT("groups"), Str(*O, TEXT("group")));
		if (const FString Question = Str(*O, TEXT("ask")); Question.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive))
		{
			const FRow* Rules = Obj(Root, TEXT("rules"));
			const FRow* All = Rules ? Obj(*Rules, TEXT("extensions")) : nullptr;
			const FRow* Versions = All ? Obj(*All, Question) : nullptr;
			const FRow* Found = Versions ? Obj(*Versions, LexToString(Int(*O, TEXT("version")))) : nullptr;
			if (Found && Found->HasField(TEXT("condition"))) Follow(Question + TEXT("|") + LexToString(Int(*O, TEXT("version"))), Found->TryGetField(TEXT("condition")), Who);
			else Add(TEXT("any"));
		}
		else if (!Question.IsEmpty())
		{
			const FString Part = PartOf(Question), Owner = Str(*O, TEXT("owner"));
			if (Part == TEXT("facts") || Part == TEXT("words")) Add(Part, O->HasField(TEXT("owner")) ? Owner : Who, Str(*O, TEXT("key"), Str(*O, TEXT("fact"))));
			else if (Part == TEXT("groups")) Add(Part, Str(*O, TEXT("group")));
			else if (Part == TEXT("settings")) Add(Part, Str(*O, TEXT("key")));
			else if (Part == TEXT("events")) Add(Part, {}, Str(*O, TEXT("event")));
			// Whether a quest can start also hangs on others, which may take the same place.
			else if (Part == TEXT("quests") && Question != TEXT("quest_can_start")) Add(Part, Str(*O, TEXT("run")), O->HasField(TEXT("run")) ? FString() : Str(*O, TEXT("quest_id")));
			else if (Part == TEXT("attributes")) Add(Part, Owner);
			// Only effects that somebody may use count here, and that hangs on conditions of their own.
			else if (Part == TEXT("effects") && (O->HasField(TEXT("eligible")) || O->HasField(TEXT("query")))) Add(TEXT("any"));
			else if (Part != TEXT("clock")) Add(Part);
			// The answer of a quest can hang on what this quest asks about itself.
			if (Question == TEXT("quest_can_start"))
			{
				const FString Quest = Str(*O, TEXT("quest_id"));
				const FRow* Known = Definition(Root, Quest);
				if (const FRow* Terms = Known ? Obj(*Known, TEXT("terms")) : nullptr) Follow(TEXT("start|") + Quest, Terms->TryGetField(TEXT("start_when")), Owner.IsEmpty() ? Who : Owner);
			}
			else if (Question == TEXT("quest_wait"))
			{
				const FRow* Other = FindRun(Root, Str(*O, TEXT("run")));
				const FRow* Step = Other ? StepOf(*Other, Str(*O, TEXT("quest_step_id"))) : nullptr;
				if (Step) Follow(TEXT("wait|") + Str(*O, TEXT("run")) + TEXT("|") + Str(*O, TEXT("quest_step_id")), MeterOf(*Step), Str(*Other, TEXT("owner")));
			}
		}
		for (const auto& Pair : O->Values)
			if (Pair.Value && (Pair.Value->Type == EJson::Object || Pair.Value->Type == EJson::Array)) Collect(Root, Pair.Value, Who, Out, Seen, Depth + 1);
	}

	void WhatItAsks(const FRow& Root, const FValue& Condition, const FString& Who, TArray<FAsked>& Out)
	{
		TSet<FString> Seen;
		Collect(Root, Condition, Who, Out, Seen, 0);
	}

	bool Tells(const FRow& Event, const TArray<FAsked>& Asked)
	{
		const FString Name = Str(Event, TEXT("event")), Feature = FESGContext::EventOwner(Name);
		auto Is = [](const FString& Wanted, const FString& Has) { return Wanted == TEXT("*") || Has.IsEmpty() || Wanted == Has; };
		return Asked.ContainsByPredicate([&](const FAsked& A)
		{
			if (A.Part == TEXT("any")) return true;
			if (A.Part == TEXT("events")) return false;
			if (A.Part == TEXT("facts") || A.Part == TEXT("words"))
				return Is(A.Owner, Str(Event, TEXT("owner"))) && (Name == TEXT("facts_carried") || (Name == (A.Part == TEXT("facts") ? TEXT("fact_changed") : TEXT("word_changed")) && Is(A.Key, Str(Event, TEXT("key")))));
			if (A.Part == TEXT("groups")) return (Name == TEXT("membership_changed") || Name == TEXT("group_closed")) && Is(A.Owner, Str(Event, TEXT("group")));
			if (A.Part == TEXT("settings")) return Name == TEXT("setting_changed");
			if (A.Part == TEXT("totals")) return Name == TEXT("rule_noted");
			if (A.Part == TEXT("debts")) return Name == TEXT("debt_repaid");
			if (A.Part == TEXT("quests")) return Feature == A.Part && Is(A.Owner, Str(Event, TEXT("run"))) && Is(A.Key, Str(Event, TEXT("quest_id")));
			return Feature == A.Part;
		});
	}

	bool Counts(const TArray<FAsked>& Asked, const FString& Event)
	{
		return Asked.ContainsByPredicate([&](const FAsked& A) { return A.Part == TEXT("events") && (Event.IsEmpty() || A.Key == Event); });
	}

	// ---- What a plan has changed

	/** Compare content. Rows that nobody has touched are still the same objects, so this is quick. A family that is
	 * missing says the same as an empty one. */
	static bool Differs(const FRow& A, const FRow& B);
	static bool Differs(const FValue& L, const FValue& R)
	{
		if (L == R) return false;
		const FRow *A = AsRow(L), *B = AsRow(R);
		if (A && B) return Differs(*A, *B);
		if (!L || !R) return !(A || B) || (A ? A : B)->Values.Num() > 0;
		return !Same(*L, *R);
	}
	static bool Differs(const FRow& A, const FRow& B)
	{
		if (&A == &B) return false;
		if (A.Values.Num() != B.Values.Num()) return true;
		for (const auto& Pair : A.Values)
			if (const FValue* Other = B.Values.Find(Pair.Key); !Other || Differs(Pair.Value, *Other)) return true;
		return false;
	}

	/** Rules keeps several parts of the world in one module. */
	static FValue PartRows(const FRow& Root, const FString& Part)
	{
		static const TSet<FString> OfRules{TEXT("facts"), TEXT("fact_types"), TEXT("words"), TEXT("groups"), TEXT("rosters"), TEXT("settings"), TEXT("totals"), TEXT("debts"), TEXT("transfers")};
		if (!OfRules.Contains(Part)) return Root.TryGetField(Part);
		const FRow* Rules = Obj(Root, TEXT("rules"));
		return Rules ? Rules->TryGetField(Part) : FValue();
	}
	static FValue Inside(const FValue& Of, const FString& Key)
	{
		const FRow* O = AsRow(Of);
		return O ? O->TryGetField(Key) : FValue();
	}

	/** One part of the world before and after a plan. */
	struct FSides
	{
		FValue Before, After;
		bool IsSame() const { return Before == After; }
		bool Differ() const { return Differs(Before, After); }
		FSides In(const FString& Key) const { return {Inside(Before, Key), Inside(After, Key)}; }
		/** The names on both sides. */
		TSet<FString> Keys() const
		{
			TSet<FString> All;
			for (const FValue& Side : {Before, After})
				if (AsRow(Side))
					for (const auto& Pair : AsRow(Side)->Values) All.Add(FString(*Pair.Key));
			return All;
		}
	};

	/** Finds out who asks about something that a plan has changed. Rows that nobody touched are the same objects, so most
	 * plans are through after a few looks. */
	struct FChange
	{
		const FRow& Before;
		const FRow& After;
		bool bEvents = false;

		using FHit = TFunctionRef<void(const FRow& Who)>;
		static const FString& Any() { static const FString Star(TEXT("*")); return Star; }
		FSides Part(const TCHAR* Name) const { return {PartRows(Before, Name), PartRows(After, Name)}; }
		static void Each(const FRow& Keys, FHit Hit) { for (const auto& Key : Keys.Values) Hit(*AsRow(Key.Value)); }

		/** The own books of this feature are no answer to anybody. */
		static bool IsBook(const FString& Family) { return Family != TEXT("runs") && Family != TEXT("$ledger") && Family != TEXT("$catalog"); }
		static bool HasNews(const FSides& Module, bool bQuests)
		{
			if (!bQuests) return Module.Differ();
			for (const FString& Family : Module.Keys())
				if (!IsBook(Family) && Module.In(Family).Differ()) return true;
			return false;
		}

		void Facts(const TCHAR* Name, const FRow& Owners, FHit Hit) const
		{
			const FSides All = Part(Name);
			const bool bTypes = Part(TEXT("fact_types")).Differ();
			for (const auto& Owner : Owners.Values)
			{
				const FRow& Keys = *AsRow(Owner.Value);
				if (bTypes)
				{
					Each(Keys, Hit);
					continue;
				}
				const bool bAnybody = FString(*Owner.Key) == Any();
				const FSides Own = bAnybody ? All : All.In(FString(*Owner.Key));
				if (Own.IsSame()) continue;
				for (const auto& Key : Keys.Values)
				{
					bool bNews = false;
					if (FString(*Key.Key) == Any()) bNews = Own.Differ();
					else if (!bAnybody) bNews = Own.In(FString(*Key.Key)).Differ();
					else
						// Anybody, but only this name.
						for (const FString& Person : Own.Keys())
							if (const FSides Theirs = Own.In(Person); !Theirs.IsSame() && Theirs.In(FString(*Key.Key)).Differ())
							{
								bNews = true;
								break;
							}
					if (bNews) Hit(*AsRow(Key.Value));
				}
			}
		}

		void Attributes(const FRow& Owners, FHit Hit) const
		{
			const FSides All = Part(TEXT("attributes")), People = All.In(TEXT("owners"));
			if (All.IsSame()) return;
			// Curves and sets belong to everybody.
			bool bShared = false;
			for (const FString& Family : All.Keys())
				if (Family != TEXT("owners"))
					if (const FSides Common = All.In(Family); AsRow(Common.After) && Common.Differ()) bShared = true;
			// An amount can also follow from somebody to whom a role of the owner is bound.
			auto IsNew = [&](const FString& First)
			{
				TArray<FString> Open{First};
				TSet<FString> Seen;
				while (Open.Num())
				{
					const FString Name = Open.Pop(EAllowShrinking::No);
					bool bKnown = false;
					Seen.Add(Name, &bKnown);
					if (bKnown) continue;
					const FSides Own = People.In(Name);
					if (Own.Differ()) return true;
					if (const FRow* Links = AsRow(Own.After) ? Obj(*AsRow(Own.After), TEXT("links")) : nullptr)
						for (const auto& Pair : Links->Values)
							if (const FRow* Link = AsRow(Pair.Value)) Open.Add(Str(*Link, TEXT("owner")));
				}
				return false;
			};
			for (const auto& Owner : Owners.Values)
				if (bShared || (FString(*Owner.Key) == Any() ? People.Differ() : IsNew(FString(*Owner.Key)))) Each(*AsRow(Owner.Value), Hit);
		}

		void OtherQuests(const FRow& Owners, FHit Hit) const
		{
			const FSides All = Part(TEXT("quests")), Left = All.In(TEXT("$ledger"));
			TSet<FString> Runs, Quests;
			auto New = [&](const FString& Run, const FRow& Row)
			{
				Runs.Add(Run);
				Quests.Add(Str(Row, TEXT("quest_id")));
			};
			TMap<FString, const FRow*> Old;
			EachRun(Before, [&](const FString& Run, const FRow& Row) { Old.Add(Run, &Row); return true; });
			EachRun(After, [&](const FString& Run, const FRow& Row)
			{
				const FRow* Was = nullptr;
				Old.RemoveAndCopyValue(Run, Was);
				if (!Was || Differs(*Was, Row)) New(Run, Row);
				return true;
			});
			for (const auto& Pair : Old) New(Pair.Key, *Pair.Value);
			// What is remembered of runs that have left.
			if (!Left.IsSame())
				for (const FString& Key : Left.Keys())
					if (const FSides Memory = Left.In(Key); Memory.Differ())
						for (const FValue& Side : {Memory.Before, Memory.After})
							if (const FRow* Row = AsRow(Side))
							{
								New(Str(*Row, TEXT("run")), *Row);
								for (const auto& Last : Arr(*Row, TEXT("last")))
									if (AsRow(Last)) Runs.Add(Str(*AsRow(Last), TEXT("run")));
							}
			const bool bAny = Runs.Num() > 0 || All.In(TEXT("$catalog")).Differ();
			for (const auto& Owner : Owners.Values)
				for (const auto& Key : AsRow(Owner.Value)->Values)
					if (FString(*Owner.Key) != Any() ? Runs.Contains(FString(*Owner.Key)) : FString(*Key.Key) != Any() ? Quests.Contains(FString(*Key.Key)) : bAny) Hit(*AsRow(Key.Value));
		}

		void Visit(const FString& Name, const FRow& Owners, FHit Hit) const
		{
			// The reader of the log asks these.
			if (Name == TEXT("events")) return;
			if (Name == TEXT("facts") || Name == TEXT("words")) return Facts(*Name, Owners, Hit);
			if (Name == TEXT("attributes")) return Attributes(Owners, Hit);
			if (Name == TEXT("quests"))
			{
				if (!Part(TEXT("quests")).IsSame()) OtherQuests(Owners, Hit);
				return;
			}
			if (Name == TEXT("groups") || Name == TEXT("settings"))
			{
				const FSides All = Part(*Name), Rosters = Name == TEXT("groups") ? Part(TEXT("rosters")) : FSides();
				if (All.IsSame() && Rosters.IsSame()) return;
				for (const auto& Owner : Owners.Values)
					if (FString(*Owner.Key) == Any() ? All.Differ() || Rosters.Differ() : All.In(FString(*Owner.Key)).Differ() || Rosters.In(FString(*Owner.Key)).Differ()) Each(*AsRow(Owner.Value), Hit);
				return;
			}
			bool bNews = false;
			if (Name == TEXT("any"))
			{
				bNews = bEvents;
				TSet<FString> Modules;
				for (const FRow* Side : {&Before, &After})
					for (const auto& Pair : Side->Values) Modules.Add(FString(*Pair.Key));
				for (const FString& Module : Modules)
					if (!bNews) bNews = HasNews({Before.TryGetField(Module), After.TryGetField(Module)}, Module == TEXT("quests"));
			}
			else bNews = Part(*Name).Differ();
			if (bNews)
				for (const auto& Owner : Owners.Values) Each(*AsRow(Owner.Value), Hit);
		}
	};

	/** Everybody who asks about something that the plan has changed. True for a name that may be decided by it now. */
	static void Concerned(const FESGContext& C, TMap<FString, bool>& Names)
	{
		const FRow* Asks = Rows(*C.Root, TEXT("$asks"));
		if (!Asks || !C.Found) return;
		const FChange Change{*C.Found, *C.Root, C.Events.Num() > 0};
		for (const auto& Part : Asks->Values)
			Change.Visit(FString(*Part.Key), *AsRow(Part.Value), [&](const FRow& Who)
			{
				for (const auto& Name : Who.Values) Names.FindOrAdd(FString(*Name.Key), false) |= Name.Value->AsBool();
			});
	}

	bool CanMatter(const FRow& Root, const FString& Owner)
	{
		const FRow* Asks = Rows(Root, TEXT("$asks"));
		if (!Asks || Asks->Values.IsEmpty()) return false;
		if (Asks->HasField(TEXT("any"))) return true;
		const FRow* Amounts = Obj(*Asks, TEXT("attributes"));
		if (!Amounts) return false;
		if (Amounts->HasField(TEXT("*")) || Amounts->HasField(Owner)) return true;
		const FRow* Attributes = Obj(Root, TEXT("attributes"));
		const FRow* Owners = Attributes ? Obj(*Attributes, TEXT("owners")) : nullptr;
		if (!Owners) return false;
		// Somebody whose amounts follow from this owner.
		TSet<FString> Seen;
		TArray<FString> Open;
		ESG::JsonKeys(Amounts->Values, Open);
		while (Open.Num())
		{
			const FString Name = Open.Pop(EAllowShrinking::No);
			bool bKnown = false;
			Seen.Add(Name, &bKnown);
			const FRow* Row = bKnown ? nullptr : Obj(*Owners, Name);
			const FRow* Links = Row ? Obj(*Row, TEXT("links")) : nullptr;
			if (!Links) continue;
			for (const auto& Pair : Links->Values)
			{
				const FString Other = AsRow(Pair.Value) ? Str(*AsRow(Pair.Value), TEXT("owner")) : FString();
				if (Other == Owner) return true;
				Open.Add(Other);
			}
		}
		return false;
	}

	// ---- The notes

	static void Enter(FESGContext& C, const FString& Place, const FString& Who, bool bOpen)
	{
		TArray<FString> Path;
		Place.ParseIntoArray(Path, TEXT("|"), false);
		if (Path.Num() == 3) Ensure(Ensure(Ensure(Ensure(C.State(TEXT("quests")), TEXT("$asks")), Path[0]), Path[1]), Path[2]).SetBoolField(Who, bOpen);
	}

	static void Leave(FESGContext& C, const FString& Place, const FString& Who)
	{
		TArray<FString> Path;
		Place.ParseIntoArray(Path, TEXT("|"), false);
		const FRow* All = Rows(*C.Root, TEXT("$asks"));
		const FRow* Part = All && Path.Num() == 3 ? Obj(*All, Path[0]) : nullptr;
		const FRow* Owner = Part ? Obj(*Part, Path[1]) : nullptr;
		const FRow* Key = Owner ? Obj(*Owner, Path[2]) : nullptr;
		if (!Key || !Key->HasField(Who)) return;
		auto& Asks = Ensure(C.State(TEXT("quests")), TEXT("$asks"));
		auto& Of = Ensure(Asks, Path[0]);
		auto& In = Ensure(Of, Path[1]);
		auto& Names = Ensure(In, Path[2]);
		Names.RemoveField(Who);
		if (Names.Values.IsEmpty()) In.RemoveField(Path[2]);
		if (In.Values.IsEmpty()) Of.RemoveField(Path[1]);
		if (Of.Values.IsEmpty()) Asks.RemoveField(Path[0]);
	}

	/** Every place that a run asks about, behind a mark whether the answer can decide something now. A step that is not open
	 * yet does not wait for its answer, but it must be known how things are when it opens. */
	static TArray<FString> PlacesOf(const FRow& Root, const FRow& S)
	{
		TMap<FString, bool> All;
		auto Note = [&](const FValue& Condition, const FString& Who, bool bOpen)
		{
			TArray<FAsked> Asked;
			WhatItAsks(Root, Condition, Who, Asked);
			for (const auto& A : Asked) All.FindOrAdd(A.Part + TEXT("|") + A.Owner + TEXT("|") + A.Key, false) |= bOpen;
		};
		if (IsReading(S))
		{
			const auto Roles = RolesAt(S);
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const FRow& Step = *AsRow(V);
				const bool bHandIn = Step.HasField(TEXT("hand_in"));
				if (!Step.HasField(TEXT("fail_when")) && (bHandIn || (!Step.HasField(TEXT("done_when")) && !Step.HasField(TEXT("measure"))))) continue;
				const FString Name = Str(Step, TEXT("quest_step_id"));
				const FRow* P = ProgressOf(S, Name);
				const FString Status = P ? Str(*P, TEXT("status")) : FString();
				if (!Status.IsEmpty() && Status != TEXT("open") && Status != TEXT("suspended")) continue;
				const FNames Names{&S, Roles, Name};
				auto Asks = [&](const FValue& Condition) { Note(Filled(Condition, [&](const FString& Token) { return Names.Find(Token); }), Str(S, TEXT("owner")), Status == TEXT("open")); };
				Asks(Step.TryGetField(TEXT("fail_when")));
				if (bHandIn) continue;
				Asks(Step.TryGetField(TEXT("done_when")));
				Asks(MeterOf(Step));
			}
		}
		EachWait(S, [&](const FString&, const FString&, const FString& Person, const FValue& When)
		{
			if (When) Note(When, Person, true);
			else All.Add(TEXT("transfers|*|*"), true);
		});
		TArray<FString> Places;
		for (const auto& Pair : All) Places.Add((Pair.Value ? TEXT("1|") : TEXT("0|")) + Pair.Key);
		Places.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		return Places;
	}

	TArray<FAsked> AskedBy(const FRow& Row)
	{
		TArray<FAsked> Asked;
		for (const auto& Place : Arr(Row, TEXT("asks")))
		{
			TArray<FString> Path;
			Place->AsString().ParseIntoArray(Path, TEXT("|"), false);
			if (Path.Num() == 4) Asked.Add({Path[1], Path[2], Path[3]});
		}
		return Asked;
	}

	static bool SamePlaces(const FRow& Row, const TArray<FString>& Places)
	{
		const auto& Known = Arr(Row, TEXT("asks"));
		if (Known.Num() != Places.Num()) return false;
		for (int32 I = 0; I < Places.Num(); ++I)
			if (Known[I]->AsString() != Places[I]) return false;
		return true;
	}

	static void NotePlaces(FESGContext& C, FRow& Row, const FString& Who, const TArray<FString>& Places)
	{
		if (SamePlaces(Row, Places)) return;
		for (const auto& Old : Arr(Row, TEXT("asks")))
			if (!Places.Contains(Old->AsString())) Leave(C, Old->AsString().Mid(2), Who);
		TArray<FValue> Values;
		for (const FString& Place : Places)
		{
			Enter(C, Place.Mid(2), Who, Place[0] == TEXT('1'));
			Values.Add(MakeShared<FJsonValueString>(Place));
		}
		if (Values.IsEmpty())
		{
			Row.RemoveField(TEXT("asks"));
			Row.RemoveField(TEXT("asks_from"));
			return;
		}
		// What lies further back was watched by nobody. Only the events can tell something about it.
		if (!Row.HasField(TEXT("asks"))) Row.SetNumberField(TEXT("asks_from"), Latest(C));
		Row.SetArrayField(TEXT("asks"), Values);
	}

	void KeepWatch(FESGContext& C, const FString& Run)
	{
		const FRow* S = FindRun(*C.Root, Run);
		if (!S) return;
		const TArray<FString> Places = PlacesOf(*C.Root, *S);
		if (!SamePlaces(*S, Places)) NotePlaces(C, Ensure(Ensure(C.State(TEXT("quests")), TEXT("runs")), Run), Run, Places);
	}

	void ForgetWatch(FESGContext& C, const FString& Run)
	{
		const FRow* S = FindRun(*C.Root, Run);
		if (S && S->HasField(TEXT("asks"))) NotePlaces(C, Ensure(Ensure(C.State(TEXT("quests")), TEXT("runs")), Run), Run, {});
	}

	/** Nobody knows yet for whom it begins. So its names stand for anybody. */
	static TArray<FString> PlacesOfOffer(const FRow& Root, const FRow& Known)
	{
		TArray<FString> Places;
		const FRow* Terms = Obj(Known, TEXT("terms"));
		if (!Terms || Bool(Known, TEXT("retired")) || !Terms->HasField(TEXT("begins_for"))) return Places;
		TArray<FAsked> Asked;
		WhatItAsks(Root, Terms->TryGetField(TEXT("start_when")), TEXT("*"), Asked);
		for (const auto& V : Arr(*Terms, TEXT("steps")))
		{
			const FRow& Step = *AsRow(V);
			WhatItAsks(Root, Step.TryGetField(TEXT("fail_when")), TEXT("*"), Asked);
			if (Step.HasField(TEXT("hand_in"))) continue;
			WhatItAsks(Root, Step.TryGetField(TEXT("done_when")), TEXT("*"), Asked);
			WhatItAsks(Root, MeterOf(Step), TEXT("*"), Asked);
		}
		for (const auto& A : Asked) Places.AddUnique(TEXT("0|") + A.Part + TEXT("|") + A.Owner + TEXT("|") + A.Key);
		Places.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		return Places;
	}

	void WatchOffer(FESGContext& C, const FString& Quest)
	{
		const FRow* Known = Definition(*C.Root, Quest);
		if (!Known) return;
		const TArray<FString> Places = PlacesOfOffer(*C.Root, *Known);
		if (!SamePlaces(*Known, Places)) NotePlaces(C, Ensure(Ensure(C.State(TEXT("quests")), TEXT("$catalog")), Quest), TEXT("$") + Quest, Places);
	}

	void ForgetOffer(FESGContext& C, const FString& Quest)
	{
		const FRow* Known = Definition(*C.Root, Quest);
		if (Known && Known->HasField(TEXT("asks"))) NotePlaces(C, Ensure(Ensure(C.State(TEXT("quests")), TEXT("$catalog")), Quest), TEXT("$") + Quest, {});
	}

	void BeginWatch(FESGContext& C)
	{
		// Nobody has played before, so nothing can be missing.
		if (!Obj(*C.Root, TEXT("quests"))) Ensure(Ensure(C.State(TEXT("quests")), TEXT("$work")), TEXT("watch")).SetNumberField(TEXT("since"), C.Now);
	}

	bool MendWatch(FESGContext& C, int64& Budget)
	{
		for (const FString& Run : RunNames(*C.Root, [&](const FRow& S) { return !SamePlaces(S, PlacesOf(*C.Root, S)); }))
		{
			if (Budget <= 0) return false;
			--Budget;
			NameMeasures(EditRun(C, Run));
			KeepWatch(C, Run);
		}
		if (const FRow* All = Rows(*C.Root, TEXT("$catalog")))
			for (const FString& Quest : SortedKeys(*All)) WatchOffer(C, Quest);
		// Notes of runs that are gone, for example after a version of the game that did not keep them.
		TArray<TPair<FString, FString>> Gone;
		if (const FRow* Asks = Rows(*C.Root, TEXT("$asks")))
			for (const auto& Part : Asks->Values)
				for (const auto& Owner : AsRow(Part.Value)->Values)
					for (const auto& Key : AsRow(Owner.Value)->Values)
						for (const auto& Who : AsRow(Key.Value)->Values)
						{
							const FString Place = FString(*Part.Key) + TEXT("|") + FString(*Owner.Key) + TEXT("|") + FString(*Key.Key);
							const FRow* Row = FString(*Who.Key).StartsWith(TEXT("$")) ? Definition(*C.Root, FString(*Who.Key).Mid(1)) : FindRun(*C.Root, FString(*Who.Key));
							if (!Row || !Arr(*Row, TEXT("asks")).ContainsByPredicate([&](const FValue& V) { return V->AsString().Mid(2) == Place; })) Gone.Emplace(Place, Who.Key);
						}
		for (const auto& Pair : Gone) Leave(C, Pair.Key, Pair.Value);
		return true;
	}

	// ---- Behind every plan

	/** True for a plan that opens a world. The features still bring their rows into the present form, and when they are done
	 * every condition is asked anyway. */
	static bool IsOpening(const FESGContext& C)
	{
		auto Current = [](const FRow& Root) -> const FRow*
		{
			const FRow* Rules = Obj(Root, TEXT("rules"));
			const FRow* Sessions = Rules ? Obj(*Rules, TEXT("sessions")) : nullptr;
			return Sessions ? Obj(*Sessions, TEXT("current")) : nullptr;
		};
		const FRow* Now = Current(*C.Root);
		const FRow* Then = C.Found ? Current(*C.Found) : nullptr;
		return Now && (Str(*Now, TEXT("status")) == TEXT("opening") || !Then || Str(*Then, TEXT("status")) == TEXT("opening") || Str(*Now, TEXT("session")) != Str(*Then, TEXT("session")));
	}

	/** True when a look would change something: a step that is done or lost, or another reason why there is no answer. */
	static bool IsDecided(FESGContext& C, const FRow& S)
	{
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const FRow& Step = *AsRow(V);
			const FRow* P = ProgressOf(S, Str(Step, TEXT("quest_step_id")));
			if (!P || Str(*P, TEXT("status")) != TEXT("open")) continue;
			FString Note;
			if (LookAt(C, S, Step, {}, Note) != ELook::Nothing || Note != Str(*P, TEXT("unknown"))) return true;
		}
		return false;
	}

	bool FollowWorld(FESGContext& C)
	{
		TMap<FString, bool> Names;
		const FRow* Asks = Rows(*C.Root, TEXT("$asks"));
		if (!Asks || Asks->Values.IsEmpty() || !C.Found || IsOpening(C)) return true;
		if (!C.Worker && C.Events.ContainsByPredicate([](const FValue& Event) { return Str(*AsRow(Event), TEXT("event")) == TEXT("content_renamed"); }))
		{
			// The conditions bear the new name already, the notes about them not yet.
			int64 All = MAX_int64;
			MendWatch(C, All);
			LookAgain(C);
		}
		Concerned(C, Names);
		if (Names.IsEmpty()) return true;
		// A worker has none of the operations that an answer needs. Asking for one sends the plan the ordinary way.
		if (C.Worker) return C.Run(TEXT("rule_evaluate"), FRow());
		TGuardValue<bool> Live(C.bLiveQuestion, false);
		// A plan can carry out something that was due earlier, such as a job in a night that was slept through.
		const int32 Told = C.Events.Num();
		int64 First = C.Now, Last = Told ? 0 : C.Now;
		for (const auto& Event : C.Events)
		{
			First = FMath::Min(First, Int(*AsRow(Event), TEXT("at"), C.Now));
			Last = FMath::Max(Last, Int(*AsRow(Event), TEXT("at"), C.Now));
		}
		const FValue Quests = C.Root->TryGetField(TEXT("quests"));
		{
			TGuardValue<const FRow*> Then(Earlier(), C.Found);
			TGuardValue<int64> Until(C.Now, First);
			// This was due without the plan. It is no part of a circle that the plan may belong to.
			TGuardValue<int64> Round(C.Chain, 0);
			SettleUntilNow(C, Names);
		}
		if (!C.Error.IsEmpty()) return false;
		if (Quests != C.Root->TryGetField(TEXT("quests")) || C.Events.Num() > Told)
		{
			// What was settled just now can concern others.
			Names.Reset();
			Concerned(C, Names);
		}
		TArray<FString> Order;
		for (const auto& Pair : Names)
			if (Pair.Value) Order.Add(Pair.Key);
		Order.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		if (Order.Num() > MostLooks)
		{
			LookAgain(C);
			return C.Error.IsEmpty();
		}
		for (const FString& Run : Order)
		{
			const FRow* S = FindRun(*C.Root, Run);
			if (!S) continue;
			if (IsReading(*S) && !S->HasField(TEXT("ask")) && IsDecided(C, *S))
			{
				// The next wake completes it at this place of the log, and at the time of the change that has decided it.
				const TArray<FAsked> Asked = AskedBy(*S);
				int64 At = -1;
				for (const auto& Event : C.Events)
					if (Tells(*AsRow(Event), Asked)) At = FMath::Max(At, Int(*AsRow(Event), TEXT("at"), C.Now));
				auto& Mark = Ensure(EditRun(C, Run), TEXT("ask"));
				Mark.SetNumberField(TEXT("seq"), Latest(C));
				Mark.SetNumberField(TEXT("at"), At < 0 ? Last : At);
			}
			WakePayments(C, Run);
		}
		return C.Error.IsEmpty();
	}
}
