// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGContent.h"
#include "ESGValidation.h"
#include "Algo/AnyOf.h"

// What a run may count: patterns over the recorded events, conditions over the present or an earlier state, and the
// arithmetic of every way to count. Nothing here can refuse a page of events. Evidence that fits but cannot be used is
// noted on its step.
namespace ESG::Quests
{
	int64 Committed(const FRow& Root)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		return Rules ? Int(*Rules, TEXT("seq")) : 0;
	}

	int64 Latest(const FESGContext& C) { return Committed(*C.Root) + C.Events.Num(); }

	int64 Trimmed(const FRow& Root)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		return Rules ? Int(*Rules, TEXT("trimmed")) : 0;
	}

	const FRow* EventAt(const FRow& Root, int64 Seq)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* History = Rules ? Obj(*Rules, TEXT("history")) : nullptr;
		const FRow* Event = History ? Obj(*History, LexToString(Seq)) : nullptr;
		return Event && Int(*Event, TEXT("seq")) == Seq ? Event : nullptr;
	}

	FValue FNames::Find(const FString& Token) const
	{
		if (!Run || Token.Len() < 2 || Token[0] != TEXT('$')) return {};
		const FString Name = Token.Mid(1);
		FString Own;
		if (Name == TEXT("owner")) Own = Str(*Run, TEXT("owner"));
		else if (Name == TEXT("run")) Own = Str(*Run, TEXT("run"));
		else if (Name == TEXT("quest")) Own = Str(*Run, TEXT("quest_id"));
		else if (Name == TEXT("step")) Own = Step;
		if (!Own.IsEmpty()) return MakeShared<FJsonValueString>(Own);
		if (Roles)
			if (const FValue Role = Roles->TryGetField(Name)) return Role;
		const FRow* Args = Obj(*Run, TEXT("args"));
		if (const FValue Arg = Args ? Args->TryGetField(Name) : nullptr) return Arg;
		return Name == TEXT("actor") && !Actor.IsEmpty() ? FValue(MakeShared<FJsonValueString>(Actor)) : FValue();
	}

	FValue Filled(const FValue& Value, TFunctionRef<FValue(const FString&)> Find, int32 Depth)
	{
		if (!Value || Depth > 64) return Value;
		if (Value->Type == EJson::String)
		{
			const FString Text = Value->AsString();
			if (!Text.StartsWith(TEXT("$"), ESearchCase::CaseSensitive)) return Value;
			const FValue Found = Find(Text);
			return Found ? Found : Value;
		}
		if (Value->Type == EJson::Array)
		{
			TArray<FValue> Items;
			bool bChanged = false;
			for (const auto& Item : Value->AsArray())
			{
				Items.Add(Filled(Item, Find, Depth + 1));
				bChanged |= Items.Last() != Item;
			}
			return bChanged ? FValue(MakeShared<FJsonValueArray>(MoveTemp(Items))) : Value;
		}
		if (Value->Type != EJson::Object) return Value;
		const FRow& Row = *Value->AsObject();
		const FString Action = Str(Row, TEXT("do"));
		const bool bQuest = Action == TEXT("quest_start") || Action == TEXT("quest_define") || Action == TEXT("quest_upgrade");
		TSharedPtr<FRow> Copy;
		for (const auto& Pair : Row.Values)
		{
			// The names in here belong to the quest that this action starts.
			static const TCHAR* Inner[] = {TEXT("steps"), TEXT("rewards"), TEXT("on_fail"), TEXT("on_start"), TEXT("start_when"), TEXT("begins")};
			if (bQuest && Algo::AnyOf(Inner, [&](const TCHAR* Name) { return Pair.Key == Name; })) continue;
			const FValue Next = Filled(Pair.Value, Find, Depth + 1);
			if (Next == Pair.Value) continue;
			if (!Copy) Copy = MakeShared<FRow>(Row);
			Copy->SetField(Pair.Key, Next);
		}
		return Copy ? FValue(MakeShared<FJsonValueObject>(Copy)) : Value;
	}

	FValue Reach(const FRow& Event, const FString& Path)
	{
		FString Head, Tail;
		if (!Path.Split(TEXT("."), &Head, &Tail)) return FESGContext::EventValue(Event, Path);
		const FRow* Inner = Obj(Event, Head);
		return Inner ? Reach(*Inner, Tail) : FValue();
	}

	bool IsPath(const FString& Path)
	{
		TArray<FString> Parts;
		Path.ParseIntoArray(Parts, TEXT("."), false);
		return Parts.Num() > 0 && Parts.Num() <= 4 && !Parts.ContainsByPredicate([](const FString& Part) { return !Id(Part); });
	}

	FString Label(const FValue& Value)
	{
		if (!Value) return {};
		if (Value->Type == EJson::String) return Id(Value->AsString()) ? Value->AsString() : FString();
		if (Value->Type == EJson::Boolean) return Value->AsBool() ? TEXT("true") : TEXT("false");
		if (Value->Type != EJson::Number || FMath::Abs(Value->AsNumber()) > double(MaxUnits) || FMath::Frac(Value->AsNumber()) != 0) return {};
		return LexToString(int64(Value->AsNumber()));
	}

	static bool ValidWant(const FValue& Want, const TSet<FString>& Names)
	{
		if (!Want || Want->Type == EJson::Null) return false;
		return Want->Type != EJson::String || !Want->AsString().StartsWith(TEXT("$"), ESearchCase::CaseSensitive) || Names.Contains(Want->AsString());
	}

	bool ValidPattern(const FRow& Pattern, const TSet<FString>& Names)
	{
		const FString Subject = Str(Pattern, TEXT("subject"));
		if (!Id(Str(Pattern, TEXT("event"))) || (Pattern.HasField(TEXT("subject")) && !Id(Subject) && !Names.Contains(Subject))) return false;
		const auto* Tests = Obj(Pattern, TEXT("filter"));
		if (!Tests) return !Pattern.HasField(TEXT("filter"));
		if (Tests->Values.Num() > 32) return false;
		for (const auto& Pair : Tests->Values)
		{
			if (!IsPath(FString(*Pair.Key))) return false;
			const auto* Range = AsRow(Pair.Value);
			if (!Range)
			{
				if (!ValidWant(Pair.Value, Names)) return false;
				continue;
			}
			if (Range->Values.IsEmpty() || Num(*Range, TEXT("min"), -MAX_dbl) > Num(*Range, TEXT("max"), MAX_dbl)) return false;
			for (const auto& Op : Range->Values)
			{
				const auto& Want = Op.Value;
				if (Op.Key == TEXT("min") || Op.Key == TEXT("max"))
				{
					if (Want->Type == EJson::String ? !Names.Contains(Want->AsString()) : Want->Type != EJson::Number || !FMath::IsFinite(Want->AsNumber())) return false;
				}
				else if (Op.Key == TEXT("prefix"))
				{
					if (Want->Type != EJson::String) return false;
				}
				else if (Op.Key == TEXT("in") || Op.Key == TEXT("exclude"))
				{
					if (Want->Type != EJson::Array || Want->AsArray().Num() > 128 || (Want->AsArray().IsEmpty() && Op.Key == TEXT("in")) ||
						Want->AsArray().ContainsByPredicate([&](const FValue& V) { return !ValidWant(V, Names); })) return false;
				}
				else if (Op.Key == TEXT("has"))
				{
					if (!ValidWant(Want, Names)) return false;
				}
				else if (Op.Key != TEXT("absent") || Want->Type != EJson::Boolean) return false;
			}
		}
		return true;
	}

	static FValue Meant(const FValue& Want, const FNames& Names)
	{
		if (Want->Type != EJson::String) return Want;
		const FString Text = Want->AsString();
		return Text.StartsWith(TEXT("$"), ESearchCase::CaseSensitive) ? Names.Find(Text) : Want;
	}

	static bool SameAs(const FValue& Want, const FValue& Has, const FNames& Names)
	{
		const FValue Right = Meant(Want, Names);
		return Right && Same(*Right, *Has);
	}

	static bool Passes(const FRow& Range, const FValue& Has, const FNames& Names)
	{
		// Alone it asks for a missing field. Beside other tests it only allows one.
		if (Range.Values.Num() == 1 && Range.HasField(TEXT("absent"))) return !Bool(Range, TEXT("absent"));
		for (const auto& Op : Range.Values)
		{
			if (Op.Key == TEXT("absent")) continue;
			if (Op.Key == TEXT("min") || Op.Key == TEXT("max"))
			{
				const FValue Bound = Meant(Op.Value, Names);
				if (!Bound || Bound->Type != EJson::Number || Has->Type != EJson::Number) return false;
				if (Op.Key == TEXT("min") ? Has->AsNumber() < Bound->AsNumber() : Has->AsNumber() > Bound->AsNumber()) return false;
			}
			else if (Op.Key == TEXT("prefix"))
			{
				if (Op.Value->Type != EJson::String || Has->Type != EJson::String ||
					!Has->AsString().StartsWith(Op.Value->AsString(), ESearchCase::CaseSensitive)) return false;
			}
			else if (Op.Key == TEXT("in") || Op.Key == TEXT("exclude"))
			{
				if (Op.Value->Type != EJson::Array) return false;
				const bool bFound = Op.Value->AsArray().ContainsByPredicate([&](const FValue& V) { return SameAs(V, Has, Names); });
				if (bFound != (Op.Key == TEXT("in"))) return false;
			}
			else if (Op.Key == TEXT("has"))
			{
				if (Has->Type != EJson::Array || !Has->AsArray().ContainsByPredicate([&](const FValue& V) { return V && SameAs(Op.Value, V, Names); })) return false;
			}
			else return false;
		}
		return !Range.Values.IsEmpty();
	}

	bool Matches(const FRow& Pattern, const FRow& Event, const FNames& Names, FString* Why)
	{
		auto No = [&](const FString& Reason)
		{
			if (Why) *Why = Reason;
			return false;
		};
		if (Str(Pattern, TEXT("event")) != Str(Event, TEXT("event"))) return No(TEXT("event"));
		if (const FValue Subject = Pattern.TryGetField(TEXT("subject")))
		{
			const FValue Has = Reach(Event, TEXT("subject"));
			if (!Has || !SameAs(Subject, Has, Names)) return No(TEXT("subject"));
		}
		const auto* Tests = Obj(Pattern, TEXT("filter"));
		if (!Tests) return !Pattern.HasField(TEXT("filter")) || No(TEXT("filter"));
		for (const auto& Pair : Tests->Values)
		{
			const FValue Has = Reach(Event, FString(*Pair.Key));
			const auto* Range = AsRow(Pair.Value);
			if (!Has || Has->Type == EJson::Null)
			{
				if (Range && Bool(*Range, TEXT("absent"))) continue;
				return No(TEXT("filter.") + FString(*Pair.Key));
			}
			if (Range ? !Passes(*Range, Has, Names) : !SameAs(Pair.Value, Has, Names)) return No(TEXT("filter.") + FString(*Pair.Key));
		}
		return true;
	}

	static TSharedPtr<const FRow> SharedRow(const FRow& Row, const TCHAR* Field)
	{
		const FValue V = Row.TryGetField(Field);
		return V && V->Type == EJson::Object ? V->AsObject() : nullptr;
	}

	TSharedPtr<const FRow> LastRoles(const FRow& S) { return SharedRow(S, TEXT("roles")); }

	TSharedPtr<const FRow> RolesAt(const FRow& S, int64 Seq)
	{
		TSharedPtr<const FRow> Roles = LastRoles(S);
		const FRow* Lost = Obj(S, TEXT("lost"));
		// A replacement applies only to events strictly after its recorded sequence.
		const auto& History = Arr(S, TEXT("binding_history"));
		for (int32 I = History.Num() - 1; I >= 0; --I)
		{
			const auto& Change = *AsRow(History[I]);
			if (Seq > Int(Change, TEXT("after"))) break;
			Roles = SharedRow(Change, TEXT("prior"));
			Lost = Obj(Change, TEXT("lost"));
		}
		if (!Roles || !Lost || Lost->Values.IsEmpty()) return Roles;
		auto Left = MakeShared<FRow>(*Roles);
		for (const auto& Pair : Lost->Values) Left->RemoveField(Pair.Key);
		return Left;
	}

	// ---- Conditions

	/** Bring a view back to a moment, as far as the log can tell. Facts are taken back one by one, and events that a condition
	 * counts have not happened yet. False: something else that the question asks about has changed since. */
	static bool AsItWas(const FESGContext& C, const FRow& S, const FValue& Condition, const FMoment& When, FESGContext& View)
	{
		bool bExact = true;
		TArray<FAsked> Asked;
		const int64 End = Committed(*C.Root);
		// The changes of this very plan come first. They are not in the log yet.
		for (int64 Seq = End + View.Events.Num(); Seq > Int(S, TEXT("cursor")); --Seq)
		{
			const FRow* Event = Seq > End ? AsRow(C.Events[int32(Seq - End - 1)]) : EventAt(*C.Root, Seq);
			if (!Event || (Seq <= When.Seq && Int(*Event, TEXT("at")) <= When.At)) continue;
			if (Asked.IsEmpty()) WhatItAsks(*C.Root, Condition, View.Issuer, Asked);
			if (Asked.IsEmpty()) break;
			const FString Name = Str(*Event, TEXT("event"));
			if (Counts(Asked, Name))
			{
				if (Seq > End) View.Events.RemoveAt(int32(Seq - End - 1));
				else Ensure(Ensure(*View.Root, TEXT("rules")), TEXT("history")).RemoveField(LexToString(Seq));
			}
			if (!Tells(*Event, Asked)) continue;
			if (Name == TEXT("fact_changed"))
				Ensure(Ensure(Ensure(*View.Root, TEXT("rules")), TEXT("facts")), Str(*Event, TEXT("owner"))).SetNumberField(Str(*Event, TEXT("key")), Int(*Event, TEXT("before")));
			else bExact = false;
		}
		return bExact;
	}

	static bool Question(FESGContext& C, const FRow& S, const FString& Step, const FValue& Condition, const FMoment& When, const TCHAR* Verb,
		TSharedRef<FRow>& Out, FString& Reason, const FString& As = {}, const FString& Actor = {})
	{
		// A quest whose condition leads back to itself, alone or over others, asks for ever. Such a question has no answer.
		static int32 Nested = 0;
		TGuardValue<int32> Deeper(Nested, Nested + 1);
		if (Nested > 6)
		{
			Reason = TEXT("question_loop");
			return false;
		}
		FESGContext View;
		View.SqlAnswers = C.SqlAnswers;
		View.CallingFeature = TEXT("quests");
		View.Authority = C.Authority;
		View.Scope = C.Scope;
		View.Issuer = As.IsEmpty() ? Str(S, TEXT("owner")) : As;
		View.Now = FMath::Min(C.Now, When.Clock);
		if (const FRow* Then = Earlier())
		{
			// The world as it was before the running plan, with the quests as far as they are settled now.
			View.Root = Share(*Then);
			if (const FValue Own = C.Root->TryGetField(TEXT("quests"))) View.Root->SetField(TEXT("quests"), Own);
		}
		else
		{
			View.Events = C.Events;
			View.Root = Share(*C.Root);
		}
		const FNames Names{&S, RolesAt(S, When.Seq), Step, Actor};
		const FValue Asked = Filled(Condition, [&](const FString& Token) { return Names.Find(Token); });
		if (const FRow* Lost = Obj(S, TEXT("lost")); Lost && Lost->Values.Num())
		{
			// Whoever has left the role answers for nobody.
			bool bWaits = false;
			Filled(Asked, [&](const FString& Token)
			{
				bWaits |= Lost->HasField(Token.Mid(1));
				return FValue();
			});
			if (bWaits)
			{
				Reason = TEXT("role_lost");
				return false;
			}
		}
		// As long as somebody watched, only changes of one and the same plan can lie behind the moment, such as those of two
		// jobs that were late. Then the rows of now are the best answer that there is.
		const bool bPast = When.Seq != MAX_int64 || When.At != MAX_int64;
		if (bPast && !AsItWas(C, S, Asked, When, View) && !When.bWatched)
		{
			Reason = TEXT("changed_since");
			return false;
		}
		FRow Query;
		Query.SetField(TEXT("when"), Asked);
		const bool bAnswered = View.Run(Verb, Query);
		C.bLiveQuestion |= View.bLiveQuestion;
		Out = View.Output;
		Reason = bAnswered ? FString() : View.Error;
		return bAnswered;
	}

	EAnswer Ask(FESGContext& C, const FRow& S, const FString& Step, const FValue& Condition, const FMoment& When, FString& Reason, const FString& As, const FString& Actor)
	{
		TSharedRef<FRow> Out = MakeShared<FRow>();
		if (!Question(C, S, Step, Condition, When, TEXT("rule_evaluate"), Out, Reason, As, Actor)) return EAnswer::Open;
		const FString Answer = Str(*Out, TEXT("answer"));
		if (Answer == TEXT("true")) return EAnswer::Yes;
		if (Answer == TEXT("false")) return EAnswer::No;
		Reason = TEXT("unknown");
		return EAnswer::Open;
	}

	bool Meter(FESGContext& C, const FRow& S, const FRow& Step, double& Value, const FMoment& When, FString* Reason, const FString& Actor)
	{
		const auto* Spec = Obj(Step, TEXT("measure"));
		if (!Spec) return false;
		const FString Name = Str(*Spec, TEXT("ask"), TEXT("rule_read"));
		auto Asked = MakeShared<FRow>(*Spec);
		Asked->SetStringField(TEXT("ask"), Name);
		// The question wants a comparison. Only the number in front of it matters here.
		for (const TCHAR* Bound : {TEXT("is"), TEXT("at_most")}) Asked->RemoveField(Bound);
		Asked->SetNumberField(TEXT("at_least"), 0);
		if (!Asked->HasField(TEXT("field")))
		{
			const TCHAR* Field = Name == TEXT("item_count") ? TEXT("count") : Name == TEXT("attribute_amount") ? TEXT("amount") :
				Name == TEXT("rule_read") || Name == TEXT("rule_scalar") || Name == TEXT("rule_total") ? TEXT("value") : nullptr;
			if (Field) Asked->SetStringField(TEXT("field"), Field);
		}
		FString Problem;
		TSharedRef<FRow> Out = MakeShared<FRow>();
		// Whoever hands something in brings the own things, unless the step names somebody.
		const FString As = Step.HasField(TEXT("hand_in")) ? Actor : FString();
		if (Question(C, S, Str(Step, TEXT("quest_step_id")), MakeShared<FJsonValueObject>(Asked), When, TEXT("rule_explain"), Out, Problem, As, Actor))
		{
			const auto& Parts = Arr(*Out, TEXT("parts"));
			const FRow* Part = Parts.Num() ? AsRow(Parts[0]) : nullptr;
			if (Part && Part->HasTypedField<EJson::Number>(TEXT("have")))
			{
				Value = Num(*Part, TEXT("have"));
				return true;
			}
			Problem = TEXT("unknown");
		}
		if (Reason) *Reason = Problem;
		return false;
	}

	ELook LookAt(FESGContext& C, const FRow& S, const FRow& Step, const FMoment& When, FString& Note)
	{
		const FString Name = Str(Step, TEXT("quest_step_id"));
		const bool bMeter = Step.HasField(TEXT("measure")), bCondition = Step.HasField(TEXT("done_when"));
		FString Reason;
		if (Step.HasField(TEXT("fail_when")))
		{
			const EAnswer Lost = Ask(C, S, Name, Step.TryGetField(TEXT("fail_when")), When, Reason);
			if (Lost == EAnswer::Yes) return ELook::Failed;
			// As long as nobody can tell whether it has failed, it is not done either.
			if (Lost == EAnswer::Open)
			{
				Note = Reason;
				return ELook::Nothing;
			}
		}
		bool bDone = false;
		if ((bMeter || bCondition) && !Step.HasField(TEXT("hand_in")))
		{
			double Value = 0;
			bDone = !bMeter || (Meter(C, S, Step, Value, When, &Reason) && Value >= double(TargetOf(Step)));
			if (bDone && bCondition) bDone = Ask(C, S, Name, Step.TryGetField(TEXT("done_when")), When, Reason) == EAnswer::Yes;
		}
		// A question that cannot be answered must not look like a player who has not finished yet.
		Note = Reason;
		return bDone ? ELook::Done : ELook::Nothing;
	}

	// ---- Counting

	bool CountsEarly(const FRow& Step)
	{
		const FValue Since = Step.TryGetField(TEXT("since"));
		return Since && !(Since->Type == EJson::String && Since->AsString() == TEXT("start"));
	}

	static bool HasAudience(const FRow& Step, const FRow& Event)
	{
		const FString Group = Str(Step, TEXT("participants_key"));
		const auto& People = Arr(Event, Group);
		if (People.IsEmpty() || People.Num() > 64 || !IdList(Event, Group)) return false;
		if (!Step.HasField(TEXT("eligible_key"))) return true;
		const FString Offers = Str(Step, TEXT("eligible_key"));
		if (!Event.HasTypedField<EJson::Array>(Offers) || Arr(Event, Offers).Num() > People.Num() ||
			!IdList(Event, Offers)) return false;
		TSet<FString> Members;
		for (const auto& Person : People) Members.Add(Person->AsString());
		for (const auto& Candidate : Arr(Event, Offers))
			if (!Members.Contains(Candidate->AsString())) return false;
		return true;
	}

	/** The owner, or a member at this place of the log. */
	static bool Belongs(const FRow& S, const FString& Person, int64 Seq)
	{
		return HasGroup(S) ? WasMember(S, Person, Seq) : Person == Str(S, TEXT("owner")) || WasMember(S, Person, Seq);
	}

	/** Whether the event comes from the crew of this run as it was when the event happened. */
	static bool FromCrew(const FRow& S, const FRow& Event)
	{
		const int64 Seq = Int(Event, TEXT("seq"));
		const FString Group = Str(Event, TEXT("group"));
		if (HasGroup(S) && !Group.IsEmpty() && Group != Str(S, TEXT("owner"))) return false;
		if (Event.HasTypedField<EJson::Array>(TEXT("roster")))
			return Arr(Event, TEXT("roster")).ContainsByPredicate([&](const FValue& V) { return V && V->Type == EJson::String && Belongs(S, V->AsString(), Seq); });
		// The word of the producer stands for a run without a list. A list decides between two crews of one world.
		if (Event.HasTypedField<EJson::Boolean>(TEXT("member")))
			return Bool(Event, TEXT("member")) && (!KnowsCrew(S) || Belongs(S, ActorOf(Event), Seq));
		return KnowsCrew(S) && Belongs(S, ActorOf(Event), Seq);
	}

	FString DoerOf(const FRow& Root, const FRow& S, const FRow& Step, const FRow& Event)
	{
		if (Str(Step, TEXT("contributors")) != TEXT("person")) return ActorOf(Event);
		const auto People = FESGContext::EventPeople(Root, Event);
		// Everybody works for the world. A crew has no hands of its own, its members work for it.
		const bool bAll = Str(S, TEXT("holder")) == TEXT("world");
		const auto* Found = People.FindByPredicate([&](const FString& Person) { return bAll || (HasGroup(S) ? WasMember(S, Person, Int(Event, TEXT("seq"))) : Person == Str(S, TEXT("owner"))); });
		return Found ? *Found : FString();
	}

	bool Qualifies(const FRow& Root, const FRow& S, const FRow& Step, const FRow& P, const FRow& E, FString* Why)
	{
		auto No = [&](const TCHAR* Reason)
		{
			if (Why) *Why = Reason;
			return false;
		};
		const FString Kind = Str(E, TEXT("event"));
		if (!Step.HasField(TEXT("event"))) return No(TEXT("counts_no_events"));
		if (Str(Step, TEXT("event")) != Kind && !Arr(Step, TEXT("also")).ContainsByPredicate(
			[&](const FValue& Other) { return AsRow(Other) && Str(*AsRow(Other), TEXT("event")) == Kind; })) return No(TEXT("event"));
		const FString Status = Str(P, TEXT("status"));
		const bool bEarly = CountsEarly(Step);
		if (Status != TEXT("open") && !(bEarly && (Status.IsEmpty() || Status == TEXT("suspended")))) return No(TEXT("not_open"));
		const int64 Seq = Int(E, TEXT("seq"));
		// A run may combine past goals with ones that earn credit only after the original acceptance, even on a later recount.
		if (Seq <= Int(P, bEarly ? TEXT("from") : TEXT("opened_after")) ||
			(Bool(Step, TEXT("since_admission")) && Seq <= Int(S, TEXT("backfill_through")))) return No(TEXT("too_early"));
		if (S.HasField(TEXT("counts_from")) && Int(E, TEXT("at")) < Int(S, TEXT("counts_from")))
		{
			const FString Since = Str(Step, TEXT("since"));
			if (!bEarly || Since == TEXT("run_start") || Since == TEXT("admission")) return No(TEXT("too_early"));
		}
		const FNames Names{&S, RolesAt(S, Seq), Str(Step, TEXT("quest_step_id"))};
		for (const TCHAR* Field : {TEXT("actor"), TEXT("subject")})
		{
			const FString Role = Str(Step, FString(Field) + TEXT("_role"));
			if (Role.IsEmpty()) continue;
			if (!Names.Roles || !Names.Roles->HasField(Role)) return No(TEXT("role_lost"));
			if (Str(*Names.Roles, Role) != (FCString::Strcmp(Field, TEXT("actor")) == 0 ? ActorOf(E) : Str(E, Field))) return No(TEXT("other_role"));
		}
		if (Step.HasField(TEXT("attempt_key")) && Int(E, Str(Step, TEXT("attempt_key")), -1) != Int(P, TEXT("attempt"))) return No(TEXT("other_attempt"));
		if (Step.HasField(TEXT("run_key")) && Str(E, Str(Step, TEXT("run_key"))) != Str(S, TEXT("run"))) return No(TEXT("other_run"));
		if (!Matches(Step, E, Names, Why) && !Arr(Step, TEXT("also")).ContainsByPredicate(
			[&](const FValue& Other) { return AsRow(Other) && Matches(*AsRow(Other), E, Names, nullptr); })) return false;
		const FString From = Str(Step, TEXT("contributors"));
		if (From == TEXT("members_at_event") && !FromCrew(S, E)) return No(TEXT("not_a_member"));
		// A crew has no hands of its own. Its members work for it, and everybody works for the world.
		if (From == TEXT("owner") && Str(S, TEXT("holder")) != TEXT("world") && (HasGroup(S) ? !WasMember(S, ActorOf(E), Seq) : ActorOf(E) != Str(S, TEXT("owner")))) return No(TEXT("not_the_owner"));
		if (From == TEXT("person") && Str(S, TEXT("holder")) != TEXT("world") && DoerOf(Root, S, Step, E).IsEmpty()) return No(TEXT("not_the_owner"));
		// Recorded evidence names everybody who earned it. It counts for this run when one of its people did.
		if (Step.HasField(TEXT("evidence")) && !Arr(E, TEXT("roster")).ContainsByPredicate([&](const FValue& V)
			{ return V->AsString() == Str(S, TEXT("owner")) || (HasGroup(S) && WasMember(S, V->AsString(), Seq)); })) return No(TEXT("not_the_owner"));
		if (Step.HasField(TEXT("participants_key")) && !HasAudience(Step, E)) return No(TEXT("invalid_audience"));
		return true;
	}

	/** Evidence that fits a step and cannot be used. The step keeps the last case and how often it happened. */
	static bool Unusable(FRow& P, const FRow& Event, const TCHAR* Reason)
	{
		P.SetNumberField(TEXT("ignored"), Int(P, TEXT("ignored")) + 1);
		P.SetNumberField(TEXT("ignored_seq"), Int(Event, TEXT("seq")));
		P.SetStringField(TEXT("ignored_reason"), Reason);
		return false;
	}

	static bool AmountOf(const FRow& Step, const FRow& Event, const FString& Field, int64& Out)
	{
		FValue V = Reach(Event, Field);
		// The author says what an event without an amount is worth.
		if (!V && Step.HasField(TEXT("default_amount"))) V = Step.TryGetField(TEXT("default_amount"));
		if (!V || V->Type != EJson::Number || !FMath::IsFinite(V->AsNumber())) return false;
		const double Scaled = FMath::Clamp(V->AsNumber() * Int(Step, TEXT("scale"), 1), -double(MaxUnits), double(MaxUnits));
		// From here on a double holds nothing but whole numbers, and rounding one would change it.
		const bool bHuge = FMath::Abs(Scaled) >= 4503599627370496.;
		const double Whole = bHuge ? Scaled : FMath::RoundToDouble(Scaled);
		const bool bWhole = bHuge || FMath::Abs(Scaled - Whole) <= FMath::Min(.01, 1.e-9 * FMath::Max(1., FMath::Abs(Scaled)));
		// A declared scale says how fine the step counts and drops what is finer. Without one a fraction is a mistake.
		if (!bWhole && !Step.HasField(TEXT("scale"))) return false;
		Out = int64(bWhole ? Whole : Scaled);
		return true;
	}

	static FString UseKey(const FString& Policy, int64 Seq) { return Policy + TEXT("/") + LexToString(Seq / 64); }

	/** Evidence that counts only once among all steps that name the same policy. An amount can be shared out, an event cannot. */
	static int64 Take(FESGContext& C, const FRow& S, const FRow& Step, int64 Seq, int64 Units, int64 Whole, bool bRecount)
	{
		const FString Policy = Str(Step, TEXT("exclusive"));
		if (Policy.IsEmpty()) return Units;
		const FString Who = Str(S, TEXT("run")) + TEXT("/") + Str(Step, TEXT("quest_step_id")), Key = LexToString(Seq);
		const FRow* All = Rows(*C.Root, TEXT("$used"));
		const FRow* Page = All ? Obj(*All, UseKey(Policy, Seq)) : nullptr;
		const FRow* Used = Page ? Obj(*Page, Key) : nullptr;
		const int64 Mine = Used ? Int(*Used, Who) : 0;
		if (bRecount) return FMath::Min(Units, Mine);
		int64 Others = 0;
		if (Used)
			for (const auto& Pair : Used->Values)
				if (FString(*Pair.Key) != Who) Others += Int(*Used, FString(*Pair.Key));
		Units = FMath::Min(Units, Whole - Others);
		if (Units > 0) Ensure(Ensure(Ensure(C.State(TEXT("quests")), TEXT("$used")), UseKey(Policy, Seq)), Key).SetNumberField(Who, Mine + Units);
		return Units;
	}

	void ForgetUse(FESGContext& C)
	{
		const FRow* All = Rows(*C.Root, TEXT("$used"));
		if (!All) return;
		const int64 Gone = Trimmed(*C.Root);
		for (const FString& Key : SortedKeys(*All))
		{
			FString Policy, Page;
			Key.Split(TEXT("/"), &Policy, &Page);
			// An event that left the log can never be read again.
			if (FCString::Atoi64(*Page) * 64 + 63 <= Gone) Ensure(C.State(TEXT("quests")), TEXT("$used")).RemoveField(Key);
		}
	}

	void AddShare(FRow& P, const FString& Person, int64 Units)
	{
		if (!Id(Person) || !Units) return;
		auto& Shares = Ensure(P, TEXT("contributions"));
		if (!Shares.HasField(Person) && Shares.Values.Num() >= MaxPeople) return;
		// A balance below zero stays on record. Whoever takes out first and puts it back has added nothing.
		const int64 Next = FMath::Clamp(Int(Shares, Person) + Units, -MaxUnits, MaxUnits);
		if (Next) Shares.SetNumberField(Person, Next);
		else Shares.RemoveField(Person);
	}

	/** One more use of a limited map. False when it cannot hold another name. */
	static bool AddUse(FRow& P, const TCHAR* Map, const FString& Key, int64 Units, int32 Most)
	{
		auto& Used = Ensure(P, Map);
		if (!Used.HasField(Key) && Used.Values.Num() >= Most) return false;
		Used.SetNumberField(Key, Int(Used, Key) + Units);
		return true;
	}

	static bool CreditOrder(FESGContext& C, const FRow& S, const FRow& Step, FRow& P, const FRow& E, const FString& Actor, int64& Count, bool bRecount)
	{
		const auto& Pattern = Arr(Step, TEXT("sequence"));
		const FString Token = Label(Reach(E, Str(Step, TEXT("count_key"), TEXT("subject"))));
		if (Token.IsEmpty()) return Unusable(P, E, TEXT("no_key"));
		auto Fits = [&](int32 Left, const FString& Right) { return Label(Pattern[Left]).Equals(Right, ESearchCase::CaseSensitive); };
		const int32 Had = int32(Count);
		TArray<FValue> Hands = Arr(P, TEXT("hands"));
		if (Hands.Num() != Had)
		{
			// A record of an earlier version knows the shares, but not who added which key.
			Hands.Reset();
			if (const FRow* Shares = Obj(P, TEXT("contributions")))
				for (const FString& Person : SortedKeys(*Shares))
					for (int64 I = 0; I < Int(*Shares, Person) && Hands.Num() < Had; ++I) Hands.Add(MakeShared<FJsonValueString>(Person));
			while (Hands.Num() < Had) Hands.Add(MakeShared<FJsonValueString>(FString()));
		}
		if (Fits(Had, Token))
		{
			if (Take(C, S, Step, Int(E, TEXT("seq")), 1, 1, bRecount) < 1) return false;
			++Count;
		}
		else
		{
			const FString Policy = Str(Step, TEXT("if_wrong"), TEXT("restart"));
			if (Policy == TEXT("ignore")) return false;
			if (Policy == TEXT("fail"))
			{
				if (bRecount) return C.Fail(TEXT("evidence_conflict"));
				P.SetStringField(TEXT("status"), TEXT("failed"));
				P.SetStringField(TEXT("reason"), TEXT("wrong_key"));
				return false;
			}
			// Compare the prefix to the longest suffix of matched-prefix + new token.
			Count = 0;
			for (int32 Len = Policy == TEXT("overlap") ? Had : 1; Len >= 1 && !Count; --Len)
			{
				bool bMatch = Fits(Len - 1, Token);
				for (int32 I = 0; bMatch && I < Len - 1; ++I) bMatch = Fits(I, Label(Pattern[Had + 1 - Len + I]));
				if (bMatch) Count = Len;
			}
			Hands.RemoveAt(0, Had - FMath::Max(0, int32(Count) - 1));
		}
		if (Count) Hands.Add(MakeShared<FJsonValueString>(Actor));
		P.SetArrayField(TEXT("hands"), Hands);
		// Only the keys of the present order earn a share.
		P.RemoveField(TEXT("contributions"));
		for (const auto& Hand : Hands) AddShare(P, Hand->AsString(), 1);
		return true;
	}

	/** What a step may have written down for this value of an event: the value, and if it is the subject, the IDs that the same
	 * thing had before. */
	static TArray<FString> NamesOf(const FRow& Root, const FRow& E, const FString& Key, const FString& Name)
	{
		TArray<FString> Out = {Name};
		const FRow* Rules = Key == TEXT("subject") ? Obj(Root, TEXT("rules")) : nullptr;
		const FRow* Renamed = Rules ? Obj(*Rules, TEXT("renamed")) : nullptr;
		if (!Renamed) return Out;
		const FString Type = Str(E, TEXT("event"));
		const FRow* Types = Obj(*Rules, TEXT("event_types"));
		const FRow* Own = Types ? Obj(*Types, Type) : nullptr;
		if (const FRow* Names = Obj(*Renamed, Own ? Str(*Own, TEXT("subject_kind")) : FESGContext::EventSubject(Type)))
			for (const auto& Pair : Names->Values) if (Pair.Value->AsString().Equals(Name, ESearchCase::CaseSensitive)) Out.Add(FString(*Pair.Key));
		return Out;
	}

	bool Credit(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FRow& E, bool bRecount)
	{
		const FString Mode = Str(Step, TEXT("counts"), TEXT("events"));
		const FString Actor = DoerOf(*C.Root, S, Step, E);
		const int64 Target = TargetOf(Step), Before = Int(P, TEXT("count")), Seq = Int(E, TEXT("seq"));
		// A step that counts before it opens keeps what it has reached.
		if (Before >= Target) return false;
		int64 Count = Before;
		if (Mode == TEXT("in_order"))
		{
			if (!CreditOrder(C, S, Step, P, E, Actor, Count, bRecount)) return false;
		}
		else if (Mode == TEXT("different"))
		{
			const FString Key = Str(Step, TEXT("count_key"), TEXT("subject")), Token = Label(Reach(E, Key));
			if (Token.IsEmpty()) return Unusable(P, E, TEXT("no_key"));
			if (const FRow* Seen = Obj(P, TEXT("seen")))
				for (const FString& Name : NamesOf(*C.Root, E, Key, Token)) if (Seen->HasField(Name)) return false;
			if (Take(C, S, Step, Seq, 1, 1, bRecount) < 1) return false;
			Ensure(P, TEXT("seen")).SetBoolField(Token, true);
			++Count;
			AddShare(P, Actor, 1);
		}
		else
		{
			int64 Delta = 1;
			if (Mode != TEXT("events"))
			{
				if (!AmountOf(Step, E, Str(Step, TEXT("count_key"), TEXT("amount")), Delta)) return Unusable(P, E, TEXT("no_amount"));
				if (Delta == 0 || (Mode == TEXT("amounts") && Delta < 0)) return false;
			}
			const int64 Whole = Delta;
			if (const int64 Most = Int(Step, TEXT("per_event"))) Delta = FMath::Clamp(Delta, -Most, Most);
			if (Delta > 0)
			{
				// The first crossing completes the step, so nothing beyond the target counts for anybody.
				Delta = FMath::Min(Delta, Target - Count);
				const int64 PerActor = Int(Step, TEXT("per_actor")), PerSubject = Int(Step, TEXT("per_subject"));
				const FString SubjectKey = Str(Step, TEXT("subject_key"), TEXT("subject")), Subject = PerSubject ? Label(Reach(E, SubjectKey)) : FString();
				if (PerActor && !Id(Actor)) return Unusable(P, E, TEXT("no_actor"));
				if (PerSubject && Subject.IsEmpty()) return Unusable(P, E, TEXT("no_key"));
				auto Left = [&](const TCHAR* Map, const TArray<FString>& Keys, int64 Limit)
				{
					const FRow* Used = Obj(P, Map);
					for (const FString& Key : Keys) Limit -= Used ? Int(*Used, Key) : 0;
					Delta = FMath::Min(Delta, Limit);
				};
				if (PerActor) Left(TEXT("credited"), {Actor}, PerActor);
				if (PerSubject) Left(TEXT("by_subject"), NamesOf(*C.Root, E, SubjectKey, Subject), PerSubject);
				if (Delta > 0) Delta = Take(C, S, Step, Seq, Delta, Whole, bRecount);
				if (Delta <= 0) return false;
				if ((PerActor && !AddUse(P, TEXT("credited"), Actor, Delta, MaxPeople)) ||
					(PerSubject && !AddUse(P, TEXT("by_subject"), Subject, Delta, MaxDistinct))) return Unusable(P, E, TEXT("too_many_names"));
				Count += Delta;
			}
			else Count = FMath::Max(Int(Step, TEXT("floor"), -MaxUnits), Count + Delta);
			AddShare(P, Actor, Count - Before);
		}
		P.SetNumberField(TEXT("count"), Count);
		if (Count > Before) P.SetStringField(TEXT("last_actor"), Actor);
		return Count >= Target;
	}

	// ---- Where a step begins to count

	static int64 FindMarker(const FRow& Root, const FRow& S, const FRow& Marker, FString& Problem)
	{
		const int64 Gone = Trimmed(Root), End = Committed(Root);
		const FString Word = Str(Marker, TEXT("occurrence"), TEXT("last"));
		const int64 Number = Int(Marker, TEXT("occurrence"), Word == TEXT("first") ? 1 : 0);
		const FNames Names{&S, RolesAt(S), {}};
		// A log without its beginning cannot say which occurrence was the first one.
		if (Number && Gone) { Problem = TEXT("history_unavailable"); return -1; }
		int64 Found = 0;
		for (int64 Seq = Number ? 1 : End; Number ? Seq <= End : Seq > Gone; Seq += Number ? 1 : -1)
		{
			const FRow* Event = EventAt(Root, Seq);
			if (Event && Matches(Marker, *Event, Names) && (!Number || ++Found == Number)) return Seq;
		}
		// Never happened and no longer known are different answers.
		Problem = Gone ? TEXT("history_unavailable") : TEXT("marker_missing");
		return -1;
	}

	/** The log has lost its beginning. The totals of a declared event have not: what the owner has done so far, or the
	 * people of the crew. They only know the event and its subject, so a step that asks for more still needs the log. */
	static bool CountedBefore(FESGContext& C, const FRow& S, const FRow& Step, FRow& P)
	{
		const FString Type = Str(Step, TEXT("event")), About = Content::SubjectOf(Type), Mode = Str(Step, TEXT("counts"), TEXT("events"));
		FString Subject = Str(Step, TEXT("subject"));
		// Some events of a feature are counted by a field of their own, the ends of conversations by the conversation.
		const bool bOwn = About != TEXT("subject");
		const FRow* Filter = bOwn ? Obj(Step, TEXT("filter")) : nullptr;
		if (bOwn && (!Subject.IsEmpty() || (Filter && (Filter->Values.Num() != 1 || !Filter->HasTypedField<EJson::String>(About))))) return false;
		if (Filter) Subject = Str(*Filter, About);
		const FRow* Rules = Obj(*C.Root, TEXT("rules"));
		const FRow* Types = Rules ? Obj(*Rules, TEXT("event_types")) : nullptr;
		const FRow* Totals = Rules ? Obj(*Rules, TEXT("totals")) : nullptr;
		if (!Types || !Types->HasField(Type) || (Mode != TEXT("events") && Mode != TEXT("amounts")) || Str(Step, TEXT("count_key"), TEXT("amount")) != TEXT("amount") || Subject.StartsWith(TEXT("$"))) return false;
		if (Step.HasField(TEXT("filter")) && !Filter) return false;
		for (const TCHAR* More : {TEXT("also"), TEXT("actor_role"), TEXT("subject_role"), TEXT("exclusive"), TEXT("per_event"), TEXT("per_actor"), TEXT("per_subject"), TEXT("scale"), TEXT("run_key"), TEXT("attempt_key")})
			if (Step.HasField(More)) return false;
		int64 Sum = 0;
		const FString Prefix = Type + TEXT("/"), Measure = Mode;
		const bool bAnyone = Str(Step, TEXT("contributors"), TEXT("anyone")) == TEXT("anyone") || Str(S, TEXT("holder")) == TEXT("world");
		if (Totals)
			for (const auto& Pair : Totals->Values)
			{
				if (!FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive) || !FString(*Pair.Key).EndsWith(TEXT("/~"))) continue;
				const FString Person = FString(*Pair.Key).Mid(Prefix.Len(), FString(*Pair.Key).Len() - Prefix.Len() - 2);
				if (!bAnyone && !(HasGroup(S) ? InCrew(*C.Root, S, Person) : Person == Str(S, TEXT("owner")))) continue;
				const FRow& Row = *AsRow(Pair.Value);
				const FRow* By = Subject.IsEmpty() ? &Row : Obj(Row, TEXT("by")) ? Obj(*Obj(Row, TEXT("by")), Subject) : nullptr;
				if (By) Sum = FMath::Min(MaxUnits, Sum + Int(*By, Measure == TEXT("events") ? TEXT("events") : TEXT("quantity")));
			}
		P.SetNumberField(TEXT("count"), FMath::Min(Sum, TargetOf(Step)));
		Ensure(P, TEXT("baseline")).SetNumberField(TEXT("count"), Int(P, TEXT("count")));
		return true;
	}

	bool Boundary(FESGContext& C, const FRow& S, const FRow& Step, FRow& P, int64 High)
	{
		if (!CountsEarly(Step)) return true;
		const FValue Since = Step.TryGetField(TEXT("since"));
		const FString Word = Since->Type == EJson::String ? Since->AsString() : FString();
		FString Problem;
		int64 From = 0;
		if (Word == TEXT("run_start")) From = Int(S, TEXT("opening"));
		else if (Word == TEXT("admission")) From = Int(S, TEXT("backfill_through"));
		else if (Word == TEXT("cycle"))
		{
			const FRow* Cycle = Obj(S, TEXT("cycle_since"));
			From = Cycle ? FindMarker(*C.Root, S, *Cycle, Problem) : -1;
			if (!Cycle) Problem = TEXT("marker_missing");
		}
		else if (const FRow* Marker = AsRow(Since)) From = FindMarker(*C.Root, S, *Marker, Problem);
		else if (const FRow* Evidence = Obj(Step, TEXT("evidence")))
		{
			// A running total covers everything up to this moment, also what has left the log. It cannot say who did it or
			// when, so it only sets the count from which the step goes on.
			FESGContext View;
			View.Scope = C.Scope;
			View.Issuer = Str(S, TEXT("owner"));
			View.Now = C.Now;
			View.Events = C.Events;
			View.Root = Share(*C.Root);
			FRow Asked(*Evidence);
			Asked.RemoveField(TEXT("partial"));
			if (Bool(*Evidence, TEXT("partial")))
			{
				// The type came with a later version of the game. Its totals begin there, and the author accepts that.
				const FRow* Rules = Obj(*C.Root, TEXT("rules"));
				const FRow* Types = Rules ? Obj(*Rules, TEXT("event_types")) : nullptr;
				const FRow* Type = Types ? Obj(*Types, Str(*Evidence, TEXT("type"))) : nullptr;
				if (Type && Int(*Type, TEXT("from_seq"))) Asked.SetNumberField(TEXT("from_seq"), Int(*Type, TEXT("from_seq")));
			}
			if (!View.Run(TEXT("rule_total"), Asked)) return C.Fail(View.Error);
			P.SetNumberField(TEXT("count"), FMath::Min(Int(*View.Output, TEXT("value")), TargetOf(Step)));
			Ensure(P, TEXT("baseline")).SetNumberField(TEXT("count"), Int(P, TEXT("count")));
			From = High;
		}
		else if (Trimmed(*C.Root) && CountedBefore(C, S, Step, P)) From = High;
		if (Problem.IsEmpty() && From < Trimmed(*C.Root)) Problem = TEXT("history_unavailable");
		if (!Problem.IsEmpty()) return C.Fail(Problem);
		P.SetNumberField(TEXT("from"), From);
		return true;
	}
}
