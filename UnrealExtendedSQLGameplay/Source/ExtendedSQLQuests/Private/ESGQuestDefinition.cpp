// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"
#include <bit>

// A definition is checked as a whole before anybody plays it. A name that is not known, a value that means nothing and a
// quest that nobody could ever finish are refused here, because later they would only look like a quest that hangs.
namespace ESG::Quests
{
	static const TCHAR* StepFields = TEXT("quest_step_id event subject filter also counts count_key default_amount target scale unit per_event floor per_actor per_subject ")
		TEXT("subject_key sequence if_wrong contributors exclusive since since_admission evidence actor_role subject_role attempt_key run_key participants_key ")
		TEXT("eligible_key needs needs_count closes replaces optional priority hidden quiet duration when_over if_missed if_failed done_when fail_when measure hand_in ")
		TEXT("partial recovery rewards poi fallback_poi show_role data");

	/** Where a refused definition has its mistake, for the host who wrote it. */
	static FString Place(const FRow& Row, const FString& Field)
	{
		const FString Name = Str(Row, TEXT("quest_step_id"), Str(Row, TEXT("reward_id")));
		return Name.IsEmpty() ? Field : Name + TEXT(".") + Field;
	}

	bool CheckFields(FESGContext& C, const FRow& Row, const TCHAR* Known, const TCHAR* Refusal)
	{
		// The lists are constants, so their address names them.
		static TMap<const void*, TSet<FString>> Lists;
		auto* Names = Lists.Find(Known);
		if (!Names)
		{
			TArray<FString> Words;
			FString(Known).ParseIntoArrayWS(Words);
			Names = &Lists.Add(Known, TSet<FString>(Words));
		}
		for (const auto& Pair : Row.Values)
		{
			// A name that starts with an underline is a note of the author.
			if (FString(*Pair.Key).StartsWith(TEXT("_"))) continue;
			if (Names->Contains(FString(*Pair.Key))) continue;
			C.Where = Place(Row, FString(*Pair.Key));
			return C.Fail(Id(FString(*Pair.Key)) ? TEXT("unknown_argument_") + FString(*Pair.Key) : FString(Refusal));
		}
		if (const FRow* Data = Obj(Row, TEXT("data")); Data ? Json(*Data).Len() > 4096 : Row.HasField(TEXT("data"))) return C.Fail(Refusal);
		return true;
	}

	bool CheckActions(FESGContext& C, const FRow& Row, const TCHAR* Field, const TCHAR* Refusal, bool bNeeded)
	{
		if (!Row.HasField(Field)) return !bNeeded || C.Fail(Refusal);
		const auto& Work = Arr(Row, Field);
		if (!Row.HasTypedField<EJson::Array>(Field) || (Work.IsEmpty() && bNeeded) || Work.Num() > 64) return C.Fail(Refusal);
		for (const auto& Step : Work)
			if (!AsRow(Step) || (!Id(Str(*AsRow(Step), TEXT("do"))) && !AsRow(Step)->HasTypedField<EJson::Array>(TEXT("then")))) return C.Fail(Refusal);
		// Nothing is added to them later. So an argument that is missing now would be missing then.
		const FString Problem = ESG::CheckSteps(C, Work, C.Where, Place(Row, Field), true);
		return Problem.IsEmpty() || C.Fail(Problem);
	}

	static bool Shaped(const FValue& V, int32 Depth, int32& Left)
	{
		if (!V || Depth > 16 || --Left < 0) return false;
		if (V->Type == EJson::Array) return !V->AsArray().ContainsByPredicate([&](const FValue& Part) { return !Shaped(Part, Depth + 1, Left); });
		const FRow* O = AsRow(V);
		if (!O) return false;
		const FValue Inner = O->HasField(TEXT("not")) ? O->TryGetField(TEXT("not")) : O->TryGetField(TEXT("each"));
		for (const TCHAR* List : {TEXT("all"), TEXT("any")})
			if (O->HasField(List)) return O->HasTypedField<EJson::Array>(List) && O->Values.Num() == 1 && Shaped(O->TryGetField(List), Depth, Left);
		return Inner ? Shaped(Inner, Depth + 1, Left) : !Str(*O, TEXT("ask")).IsEmpty();
	}

	/** A condition of a quest is asked again and again, so a chance has no place in it. It would come true some day. */
	bool CheckCondition(FESGContext& C, const FRow& Row, const TCHAR* Field)
	{
		const FValue Condition = Row.TryGetField(Field);
		if (!Condition && !Row.HasField(Field)) return true;
		int32 Left = 128;
		if (!Shaped(Condition, 0, Left))
		{
			C.Where = Place(Row, Field);
			return C.Fail(TEXT("invalid_condition"));
		}
		const FString Problem = ESG::CheckCondition(C, Condition, C.Where, Place(Row, Field), true);
		return Problem.IsEmpty() || C.Fail(Problem);
	}

	TSet<FString> NamesOf(const FRow& A)
	{
		TSet<FString> Names{TEXT("$owner"), TEXT("$run"), TEXT("$quest"), TEXT("$step")};
		for (const TCHAR* Field : {TEXT("roles"), TEXT("args")})
			if (const FRow* Given = Obj(A, Field))
				for (const auto& Pair : Given->Values) Names.Add(TEXT("$") + FString(*Pair.Key));
		return Names;
	}

	// ---- Arguments of a run and recorded evidence

	static bool ExpandEvidence(FESGContext& C, FRow& Step)
	{
		const FRow* Evidence = Obj(Step, TEXT("evidence"));
		if (!Evidence) return !Step.HasField(TEXT("evidence")) || C.Fail(TEXT("invalid_evidence"));
		const FString Measure = Str(*Evidence, TEXT("measure")), Select = Str(*Evidence, TEXT("select"));
		const bool bOne = Select == TEXT("one");
		if (!CheckFields(C, *Evidence, TEXT("type version unit measure select subject partial"), TEXT("invalid_evidence"))) return false;
		if (!OptionalFields(*Evidence, EJson::Boolean, {TEXT("partial")}) || !Id(Str(*Evidence, TEXT("type"))) || !Id(Str(*Evidence, TEXT("unit"))) || !Positive(*Evidence, TEXT("version")) ||
			(Measure != TEXT("events") && Measure != TEXT("quantity") && Measure != TEXT("signed")) ||
			(Select != TEXT("all") && Select != TEXT("none") && !bOne) || bOne != Id(Str(*Evidence, TEXT("subject")))) return C.Fail(TEXT("invalid_evidence"));
		auto Filter = Obj(Step, TEXT("filter")) ? MakeShared<FRow>(*Obj(Step, TEXT("filter"))) : MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("type"), TEXT("version"), TEXT("unit")}) Filter->SetField(Field, Evidence->TryGetField(Field));
		if (bOne) Filter->SetField(TEXT("subject"), Evidence->TryGetField(TEXT("subject")));
		else if (Select == TEXT("none")) Filter->SetObjectField(TEXT("subject"), Parse(TEXT(R"({"absent":true})")));
		Step.SetStringField(TEXT("event"), TEXT("rule_noted"));
		Step.SetObjectField(TEXT("filter"), Filter);
		Step.SetStringField(TEXT("counts"), Measure == TEXT("events") ? TEXT("events") : Measure == TEXT("signed") ? TEXT("sum") : TEXT("amounts"));
		if (Measure != TEXT("events")) Step.SetStringField(TEXT("count_key"), Measure == TEXT("signed") ? TEXT("delta") : TEXT("quantity"));
		return true;
	}

	void NameMeasures(FRow& Terms)
	{
		TArray<FValue> Steps = Arr(Terms, TEXT("steps"));
		bool bChanged = false;
		for (auto& V : Steps)
		{
			const FRow* Measure = AsRow(V) ? Obj(*AsRow(V), TEXT("measure")) : nullptr;
			if (!Measure || Measure->HasField(TEXT("ask"))) continue;
			auto Step = MakeShared<FRow>(*AsRow(V));
			Step->SetField(TEXT("measure"), MeterOf(*Step));
			V = MakeShared<FJsonValueObject>(Step);
			bChanged = true;
		}
		if (bChanged) Terms.SetArrayField(TEXT("steps"), Steps);
	}

	bool Prepared(FESGContext& C, const FRow& A, TSharedRef<FRow>& Out)
	{
		Out = MakeShared<FRow>(A);
		const FRow* Args = Obj(A, TEXT("args"));
		if (Args)
		{
			if (Args->Values.Num() > 32) return C.Fail(TEXT("invalid_args"));
			for (const auto& Pair : Args->Values)
			{
				const auto Type = Pair.Value ? Pair.Value->Type : EJson::Null;
				static const TSet<FString> Taken{TEXT("owner"), TEXT("run"), TEXT("quest"), TEXT("step"), TEXT("recipient"), TEXT("collector"), TEXT("share"), TEXT("claim"), TEXT("count"), TEXT("taken")};
				if (!Id(FString(*Pair.Key)) || Taken.Contains(FString(*Pair.Key)) || (Type != EJson::String && Type != EJson::Number && Type != EJson::Boolean) ||
					(Type == EJson::String && Pair.Value->AsString().Len() > 128)) return C.Fail(TEXT("invalid_args"));
			}
			auto Find = [&](const FString& Token) { return Args->TryGetField(Token.Mid(1)); };
			for (auto& Pair : Out->Values)
				if (Pair.Key != TEXT("args")) Pair.Value = Filled(Pair.Value, Find);
		}
		else if (A.HasField(TEXT("args"))) return C.Fail(TEXT("invalid_args"));
		TArray<FValue> Steps = Arr(*Out, TEXT("steps"));
		for (auto& V : Steps)
		{
			if (!AsRow(V) || !AsRow(V)->HasField(TEXT("evidence"))) continue;
			auto Step = MakeShared<FRow>(*AsRow(V));
			if (!ExpandEvidence(C, *Step)) return false;
			V = MakeShared<FJsonValueObject>(Step);
		}
		if (Out->HasTypedField<EJson::Array>(TEXT("steps"))) Out->SetArrayField(TEXT("steps"), Steps);
		NameMeasures(*Out);
		return true;
	}

	// ---- One step

	static bool OneOf(const FRow& Row, const TCHAR* Field, std::initializer_list<const TCHAR*> Words)
	{
		if (!Row.HasField(Field)) return true;
		const FString Word = Str(Row, Field);
		for (const TCHAR* Known : Words)
			if (Word.Equals(Known, ESearchCase::CaseSensitive)) return true;
		return false;
	}

	static bool CheckSince(FESGContext& C, const FRow& Quest, const FRow& D, const TSet<FString>& Names)
	{
		const FValue Since = D.TryGetField(TEXT("since"));
		if (!Since && !D.HasField(TEXT("since"))) return true;
		if (!D.HasField(TEXT("event")) || D.HasField(TEXT("since_admission"))) return C.Fail(TEXT("invalid_since"));
		if (const FRow* Marker = AsRow(Since))
		{
			const bool bWord = OneOf(*Marker, TEXT("occurrence"), {TEXT("first"), TEXT("last")}) || Positive(*Marker, TEXT("occurrence")) > 0;
			return (CheckFields(C, *Marker, TEXT("event subject filter occurrence"), TEXT("invalid_since")) && bWord && ValidPattern(*Marker, Names)) || C.Fail(TEXT("invalid_since"));
		}
		if (!OneOf(D, TEXT("since"), {TEXT("start"), TEXT("run_start"), TEXT("admission"), TEXT("cycle"), TEXT("always")}) ||
			(Str(D, TEXT("since")) == TEXT("cycle") && !Quest.HasField(TEXT("cycle_since")))) return C.Fail(TEXT("invalid_since"));
		return true;
	}

	static bool CheckCounts(FESGContext& C, const FRow& D, int64& Distinct)
	{
		const FString Mode = Str(D, TEXT("counts"), TEXT("events"));
		if (!OneOf(D, TEXT("counts"), {TEXT("events"), TEXT("amounts"), TEXT("sum"), TEXT("different"), TEXT("in_order")}) ||
			!OptionalIds(D, {TEXT("unit"), TEXT("exclusive")}) || !Positive(D, TEXT("target"), 1, MaxUnits) || !Positive(D, TEXT("scale"), 1, 1000000) || !Positive(D, TEXT("default_amount"), 1, MaxUnits)) return C.Fail(TEXT("invalid_step"));
		for (const TCHAR* Field : {TEXT("count_key"), TEXT("subject_key")})
			if (D.HasField(Field) && !IsPath(Str(D, Field))) return C.Fail(TEXT("invalid_step"));
		const auto& Pattern = Arr(D, TEXT("sequence"));
		const bool bOrder = Mode == TEXT("in_order"), bUnits = Mode == TEXT("amounts") || Mode == TEXT("sum");
		if (!OneOf(D, TEXT("if_wrong"), {TEXT("ignore"), TEXT("restart"), TEXT("fail"), TEXT("overlap")}) || bOrder != D.HasField(TEXT("sequence")) ||
			(bOrder && (Pattern.IsEmpty() || Pattern.Num() > 64)) ||
			Pattern.ContainsByPredicate([](const FValue& Token) { return Label(Token).IsEmpty() || Token->Type == EJson::Boolean; })) return C.Fail(TEXT("invalid_sequence"));
		const bool bCapped = Mode == TEXT("events") || Mode == TEXT("amounts");
		for (const TCHAR* Cap : {TEXT("per_actor"), TEXT("per_subject")})
			if (D.HasField(Cap) && (!Positive(D, Cap) || !bCapped)) return C.Fail(TEXT("invalid_cap"));
		if ((D.HasField(TEXT("per_event")) && (!Positive(D, TEXT("per_event")) || !bUnits)) || (D.HasField(TEXT("scale")) && !bUnits) || (D.HasField(TEXT("default_amount")) && !bUnits) ||
			(D.HasField(TEXT("floor")) && (Mode != TEXT("sum") || !OptionalIntegers(D, {TEXT("floor")}))) || (Mode == TEXT("sum") && !D.HasField(TEXT("count_key"))) ||
			(D.HasField(TEXT("exclusive")) && (Mode == TEXT("sum") || !D.HasField(TEXT("event"))))) return C.Fail(TEXT("invalid_step"));
		if (Mode == TEXT("different")) Distinct += Int(D, TEXT("target"), 1);
		return (Mode != TEXT("different") || Int(D, TEXT("target"), 1) <= MaxDistinct) || C.Fail(TEXT("invalid_step"));
	}

	static bool CheckMeter(FESGContext& C, const FRow& D)
	{
		if (D.HasField(TEXT("measure")))
		{
			const auto* Spec = Obj(D, TEXT("measure"));
			if (!Spec || D.HasField(TEXT("event")) || !OptionalIds(*Spec, {TEXT("ask"), TEXT("field")}) ||
				(D.HasField(TEXT("duration")) && Str(D, TEXT("when_over")) == TEXT("done"))) return C.Fail(TEXT("invalid_meter"));
			auto Question = MakeShared<FRow>(*Spec);
			Question->SetStringField(TEXT("ask"), Str(*Spec, TEXT("ask"), TEXT("rule_read")));
			// The step wants a number and compares it with its own target.
			if (!Question->HasField(TEXT("is")) && !Question->HasField(TEXT("at_least")) && !Question->HasField(TEXT("at_most"))) Question->SetNumberField(TEXT("at_least"), 0);
			const FString Problem = ESG::CheckCondition(C, MakeShared<FJsonValueObject>(Question), C.Where, Place(D, TEXT("measure")), true);
			if (!Problem.IsEmpty()) return C.Fail(Problem == TEXT("unknown_question") ? FString(TEXT("invalid_meter")) : Problem);
		}
		if (D.HasField(TEXT("hand_in")) && !D.HasField(TEXT("measure"))) return C.Fail(TEXT("invalid_exchange"));
		if (Bool(D, TEXT("partial")) && !D.HasField(TEXT("hand_in"))) return C.Fail(TEXT("invalid_exchange"));
		if (!CheckActions(C, D, TEXT("hand_in"), TEXT("invalid_exchange"), D.HasField(TEXT("hand_in")))) return false;
		if (!D.HasField(TEXT("recovery"))) return true;
		const auto* Recovery = Obj(D, TEXT("recovery"));
		if (!Recovery || !Recovery->HasField(TEXT("when")) || !OptionalIds(*Recovery, {TEXT("alternate")})) return C.Fail(TEXT("invalid_recovery"));
		return CheckFields(C, *Recovery, TEXT("when actions alternate"), TEXT("invalid_recovery")) && CheckCondition(C, *Recovery, TEXT("when")) &&
			CheckActions(C, *Recovery, TEXT("actions"), TEXT("invalid_recovery"), true);
	}

	static bool CheckStep(FESGContext& C, const FRow& Quest, const FRow& D, const TSet<FString>& Names, int64& Distinct)
	{
		if (!CheckFields(C, D, StepFields, TEXT("invalid_step"))) return false;
		if (!Id(Str(D, TEXT("quest_step_id")))) return C.Fail(TEXT("invalid_step"));
		if ((D.HasField(TEXT("event")) && !ValidPattern(D, Names)) || Arr(D, TEXT("also")).Num() > 32 || (D.HasField(TEXT("also")) && !D.HasField(TEXT("event"))) ||
			!OptionalFields(D, EJson::Array, {TEXT("also")}) || !OptionalIds(D, {TEXT("run_key"), TEXT("attempt_key")})) return C.Fail(TEXT("invalid_filter"));
		for (const auto& Other : Arr(D, TEXT("also")))
			if (!AsRow(Other) || !ValidPattern(*AsRow(Other), Names) || !CheckFields(C, *AsRow(Other), TEXT("event subject filter"), TEXT("invalid_filter"))) return C.Fail(TEXT("invalid_filter"));
		if (!IdList(D, TEXT("needs")) || !IdList(D, TEXT("closes")) || !OptionalFields(D, EJson::Array, {TEXT("rewards")}) ||
			!OptionalFields(D, EJson::Boolean, {TEXT("optional"), TEXT("hidden"), TEXT("quiet"), TEXT("since_admission"), TEXT("partial")}) ||
			(D.HasField(TEXT("since_admission")) && !D.HasField(TEXT("event"))) ||
			!OptionalIntegers(D, {TEXT("needs_count")}, 0, MaxSteps) || !OptionalIntegers(D, {TEXT("priority")}, MIN_int32, MAX_int32) ||
			!OptionalIds(D, {TEXT("replaces"), TEXT("poi"), TEXT("fallback_poi")}) ||
			!OneOf(D, TEXT("contributors"), {TEXT("anyone"), TEXT("members_at_event"), TEXT("owner"), TEXT("person")}) ||
			!OneOf(D, TEXT("when_over"), {TEXT("done"), TEXT("missed")}) || !OneOf(D, TEXT("if_missed"), {TEXT("fail"), TEXT("skip"), TEXT("restart")}) || !OneOf(D, TEXT("if_failed"), {TEXT("fail"), TEXT("skip"), TEXT("restart")}) ||
			(D.HasField(TEXT("if_failed")) && !D.HasField(TEXT("fail_when"))) ||
			(D.HasField(TEXT("duration")) && !Positive(D, TEXT("duration"), 0, MaxUnits)))
			return C.Fail(TEXT("invalid_step"));
		const FRow* Roles = Obj(Quest, TEXT("roles"));
		for (const TCHAR* Field : {TEXT("actor_role"), TEXT("subject_role"), TEXT("show_role")})
			if (D.HasField(Field) && (!Roles || !Roles->HasField(Str(D, Field)))) return C.Fail(TEXT("unknown_role"));
		const bool bHold = D.HasField(TEXT("duration")) && Str(D, TEXT("when_over")) == TEXT("done");
		if (!D.HasField(TEXT("event")) && !D.HasField(TEXT("done_when")) && !D.HasField(TEXT("measure")) && !bHold) return C.Fail(TEXT("invalid_step"));
		return CheckCounts(C, D, Distinct) && CheckSince(C, Quest, D, Names) && CheckMeter(C, D) &&
			CheckCondition(C, D, TEXT("done_when")) && CheckCondition(C, D, TEXT("fail_when"));
	}

	// ---- The graph

	/** Look for one order of steps that reaches the goal. Steps that close nothing are always taken first. A step that
	 * stands in for another one counts as both. It can be taken as long as the player has not decided against the other,
	 * because every step can be lost. */
	struct FPathSearch
	{
		struct FStep { uint64 Needs = 0, Closes = 0, Counts = 0; int32 Count = 0, For = INDEX_NONE; bool bReplaced = false; };
		TArray<FStep> Steps;
		uint64 Required = 0;
		int32 Goal = 0, Left = 4096;
		TSet<TPair<uint64, uint64>> Seen;

		bool Find(uint64 Done, uint64 Gone)
		{
			for (bool bMoved = true; bMoved;)
			{
				bMoved = false;
				for (int32 I = 0; I < Steps.Num(); ++I)
					if (!Steps[I].bReplaced && Opens(I, Done, Gone) && !(Steps[I].Closes & ~(Done | Gone))) { Done |= Steps[I].Counts; bMoved = true; }
			}
			if (std::popcount(Done & Required) >= Goal) return true;
			// Too many choices to try them all. The designer gets the benefit of the doubt.
			if (--Left < 0) return true;
			bool bKnown = false;
			Seen.Add({Done, Gone}, &bKnown);
			if (bKnown) return false;
			for (int32 I = 0; I < Steps.Num(); ++I)
				if (Opens(I, Done, Gone) && Find(Done | Steps[I].Counts, Gone | (Steps[I].Closes & ~Done))) return true;
			return false;
		}
		bool Opens(int32 I, uint64 Done, uint64 Gone) const
		{
			const FStep& Step = Steps[I];
			if ((Done | Gone) >> I & 1) return false;
			return Step.For == INDEX_NONE ? std::popcount(Step.Needs & Done) >= Step.Count : !((Done | Gone) >> Step.For & 1);
		}
	};

	static bool HasPath(const TArray<FValue>& Defs, int64 Threshold)
	{
		FPathSearch Search;
		TMap<FString, int32> Index;
		for (const auto& V : Defs) Index.Add(Str(*AsRow(V), TEXT("quest_step_id")), Index.Num());
		for (const auto& V : Defs)
		{
			const auto& D = *AsRow(V);
			const int32 I = Search.Steps.Num();
			auto& Step = Search.Steps.AddDefaulted_GetRef();
			for (const auto& Name : Arr(D, TEXT("needs"))) Step.Needs |= 1ull << Index.FindChecked(Name->AsString());
			for (const auto& Name : Arr(D, TEXT("closes"))) Step.Closes |= 1ull << Index.FindChecked(Name->AsString());
			Step.Count = int32(Int(D, TEXT("needs_count"), Arr(D, TEXT("needs")).Num()));
			Step.Counts = 1ull << I;
			if (D.HasField(TEXT("replaces"))) Step.For = Index.FindChecked(Str(D, TEXT("replaces")));
			else if (!Bool(D, TEXT("optional"))) Search.Required |= 1ull << I;
		}
		// A replacement can have a replacement too. The graph has no circles, so this ends.
		for (auto& Step : Search.Steps)
			for (int32 For = Step.For; For != INDEX_NONE; For = Search.Steps[For].For)
			{
				Step.Counts |= 1ull << For;
				Search.Steps[For].bReplaced = true;
			}
		Search.Goal = int32(Threshold);
		return Search.Find(0, 0);
	}

	bool CompileGraph(FESGContext& C, const FRow& A, TArray<FValue>& Ordered, int64& Threshold)
	{
		const auto& Defs = Arr(A, TEXT("steps"));
		if (Defs.IsEmpty() || Defs.Num() > MaxSteps || !OptionalIntegers(A, {TEXT("needs_steps")}, 1, MaxSteps) ||
			!OptionalFields(A, EJson::Array, {TEXT("rewards")})) return C.Fail(TEXT("invalid_quest"));
		TSet<FString> RewardIds;
		if (!CheckTerms(C, A, A, RewardIds)) return false;
		const TSet<FString> Names = NamesOf(A);
		int32 Required = 0;
		int64 Distinct = 0;
		TMap<FString, int64> Priority;
		TMap<FString, TSet<FString>> Incoming;
		TMap<FString, FString> StandsFor;
		for (const auto& V : Defs)
		{
			const auto* D = AsRow(V);
			if (!D) return C.Fail(TEXT("invalid_step"));
			if (!CheckTerms(C, A, *D, RewardIds, true) || !CheckStep(C, A, *D, Names, Distinct)) return false;
			const FString Name = Str(*D, TEXT("quest_step_id"));
			if (Incoming.Contains(Name)) return C.Fail(TEXT("invalid_step"));
			Priority.Add(Name, Int(*D, TEXT("priority"), Priority.Num() + 1));
			auto& Parents = Incoming.Add(Name);
			for (const auto& Key : Arr(*D, TEXT("needs"))) Parents.Add(Key->AsString());
			const int64 Needed = Int(*D, TEXT("needs_count"), Parents.Num());
			if (Needed > Parents.Num() || Needed < (Parents.IsEmpty() ? 0 : 1)) return C.Fail(TEXT("invalid_threshold"));
			if (const FString Other = Str(*D, TEXT("replaces")); !Other.IsEmpty())
			{
				// It opens when the other step is lost and counts in its place, so it has no other condition of its own.
				if (Parents.Num() || D->HasField(TEXT("optional"))) return C.Fail(TEXT("invalid_replacement"));
				StandsFor.Add(Name, Other);
				Parents.Add(Other);
			}
			else Required += !Bool(*D, TEXT("optional"));
		}
		// The keys lie inside the record of the run. This keeps the largest record well below the limit of a row.
		if (Distinct > 2 * MaxDistinct) return C.Fail(TEXT("too_many_keys"));
		for (const auto& V : Defs)
			for (const auto& Key : Arr(*AsRow(V), TEXT("closes")))
				if (!Incoming.Contains(Key->AsString()) || Key->AsString() == Str(*AsRow(V), TEXT("quest_step_id"))) return C.Fail(TEXT("invalid_branch"));
		for (const auto& Pair : StandsFor)
			if (!Incoming.Contains(Pair.Value)) return C.Fail(TEXT("invalid_replacement"));
		while (!Incoming.IsEmpty())
		{
			FString Ready;
			for (const auto& Pair : Incoming)
				if (Pair.Value.IsEmpty()) { Ready = Pair.Key; break; }
			if (Ready.IsEmpty()) return C.Fail(TEXT("invalid_dependency"));
			Incoming.Remove(Ready);
			for (auto& Pair : Incoming) Pair.Value.Remove(Ready);
		}
		Threshold = Int(A, TEXT("needs_steps"), Required);
		if (Threshold < 1 || Threshold > Required) return C.Fail(TEXT("invalid_boundary"));
		// Whatever closes a step also excuses it, so there is always a way.
		const bool bExcuses = Bool(A, TEXT("excuses_skipped")) && !A.HasField(TEXT("needs_steps"));
		if (!bExcuses && !HasPath(Defs, Threshold)) return C.Fail(TEXT("impossible_quest"));
		Ordered = Defs;
		Ordered.Sort([&](const FValue& L, const FValue& R)
		{
			const FString Left = Str(*AsRow(L), TEXT("quest_step_id")), Right = Str(*AsRow(R), TEXT("quest_step_id"));
			if (Priority[Left] != Priority[Right]) return Priority[Left] < Priority[Right];
			return Left.Compare(Right, ESearchCase::CaseSensitive) < 0;
		});
		return true;
	}

	// ---- Definitions that the world knows by name

	const FRow* Definition(const FRow& Root, const FString& Quest)
	{
		const FRow* All = Rows(Root, TEXT("$catalog"));
		return All ? Obj(*All, Quest) : nullptr;
	}

	/** The quests that these steps start, at any depth. One that is written out here and comes only once ends every circle. */
	static void StartedBy(const FValue& Value, TArray<FString>& Out, int32 Depth = 0)
	{
		if (!Value || Depth > 64) return;
		if (Value->Type == EJson::Array)
		{
			for (const auto& Item : Value->AsArray()) StartedBy(Item, Out, Depth + 1);
			return;
		}
		const FRow* Row = AsRow(Value);
		if (!Row) return;
		if (Str(*Row, TEXT("do")) == TEXT("quest_start"))
		{
			if (Row->HasField(TEXT("steps")) && Str(*Row, TEXT("repeats")) != TEXT("always")) return;
			if (const FString Quest = Str(*Row, TEXT("quest_id")); Id(Quest)) Out.AddUnique(Quest);
		}
		for (const auto& Pair : Row->Values) StartedBy(Pair.Value, Out, Depth + 1);
	}

	/** True for a quest that begins with an event of another one. */
	static bool ListensTo(const FRow& Terms, const FString& Quest)
	{
		static const TSet<FString> Told{TEXT("quest_started"), TEXT("quest_ready"), TEXT("quest_done"), TEXT("quest_failed")};
		return Terms.HasField(TEXT("begins_for")) && Arr(Terms, TEXT("begins")).ContainsByPredicate([&](const FValue& V)
		{
			const FRow& Pattern = *AsRow(V);
			if (!Told.Contains(Str(Pattern, TEXT("event")))) return false;
			const FRow* Tests = Obj(Pattern, TEXT("filter"));
			const FString Subject = Str(Pattern, TEXT("subject"));
			return (Subject.IsEmpty() || Subject == Quest) && (!Tests || !Tests->HasField(TEXT("quest_id")) || Str(*Tests, TEXT("quest_id")) == Quest);
		});
	}

	/** The quests over which this one begins itself again and again, or nothing. */
	static TArray<FValue> CircleOf(const FRow& Root, const FString& Quest)
	{
		auto Returns = [&](const FString& Name) -> const FRow*
		{
			const FRow* Known = Definition(Root, Name);
			const FRow* Terms = Known && !Bool(*Known, TEXT("retired")) ? Obj(*Known, TEXT("terms")) : nullptr;
			return Terms && Str(*Terms, TEXT("repeats")) == TEXT("always") && !Terms->HasField(TEXT("most_runs")) ? Terms : nullptr;
		};
		if (!Returns(Quest)) return {};
		const FRow* All = Rows(Root, TEXT("$catalog"));
		TMap<FString, FString> From;
		TArray<FString> Open{Quest};
		for (int32 I = 0; I < Open.Num() && I < 256; ++I)
		{
			const FString Name = Open[I];
			TArray<FString> Next;
			for (const auto& Pair : Returns(Name)->Values) StartedBy(Pair.Value, Next);
			for (const auto& Pair : All->Values)
				if (const FRow* Terms = Obj(*AsRow(Pair.Value), TEXT("terms")); Terms && ListensTo(*Terms, Name)) Next.AddUnique(FString(*Pair.Key));
			Next.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
			for (const FString& Other : Next)
			{
				if (Other == Quest)
				{
					TArray<FValue> Way;
					for (FString Step = Name; ; Step = From[Step])
					{
						Way.Insert(MakeShared<FJsonValueString>(Step), 0);
						if (Step == Quest) return Way;
					}
				}
				if (From.Contains(Other) || !Returns(Other)) continue;
				From.Add(Other, Name);
				Open.Add(Other);
			}
		}
		return {};
	}

	bool Define(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		const FString Quest = Str(A, TEXT("quest_id"));
		const int64 Version = Positive(A, TEXT("version"), 1);
		if (!Id(Quest) || !Version) return C.Fail(TEXT("invalid_quest"));
		auto Terms = MakeShared<FRow>();
		for (const auto& Pair : A.Values)
			if (Pair.Key != TEXT("do") && Pair.Key != TEXT("when") && Pair.Key != TEXT("retired") && Pair.Key != TEXT("upgrades")) Terms->SetField(Pair.Key, Pair.Value);
		NameMeasures(*Terms);
		const bool bRetired = Bool(A, TEXT("retired"));
		auto Next = MakeShared<FRow>();
		Next->SetNumberField(TEXT("version"), Version);
		Next->SetObjectField(TEXT("terms"), Terms);
		if (bRetired) Next->SetBoolField(TEXT("retired"), true);
		if (A.HasField(TEXT("upgrades"))) Next->SetField(TEXT("upgrades"), A.TryGetField(TEXT("upgrades")));
		if (const FRow* Known = Definition(*C.Root, Quest))
		{
			const int64 Before = Int(*Known, TEXT("version"));
			auto Given = MakeShared<FRow>(*Known);
			for (const TCHAR* Field : {TEXT("asks"), TEXT("asks_from")}) Given->RemoveField(Field);
			const bool bSame = Same(FJsonValueObject(Next), FJsonValueObject(Given));
			C.Output->SetNumberField(TEXT("version"), Version);
			C.Output->SetBoolField(TEXT("changed"), !bSame);
			if (bSame) return true;
			// A run that already plays a version must be able to rely on its content.
			if (Version <= Before) return C.Fail(Version < Before ? TEXT("stale_definition") : TEXT("version_conflict"));
		}
		if (!bRetired)
		{
			// The roles get their people at the start. Until then the definition only has to name them.
			auto Trial = MakeShared<FRow>(*Terms);
			auto Roles = Obj(*Terms, TEXT("roles")) ? MakeShared<FRow>(*Obj(*Terms, TEXT("roles"))) : MakeShared<FRow>();
			if (!IdList(*Terms, TEXT("needs_roles"))) return C.Fail(TEXT("invalid_binding"));
			for (const auto& Role : Arr(*Terms, TEXT("needs_roles"))) Roles->SetStringField(Role->AsString(), TEXT("nobody"));
			Trial->SetObjectField(TEXT("roles"), Roles);
			if (!Trial->HasField(TEXT("owner"))) Trial->SetStringField(TEXT("owner"), TEXT("nobody"));
			TSharedRef<FRow> Whole = MakeShared<FRow>();
			TArray<FValue> Ordered;
			int64 Threshold = 0;
			FRow Pinned;
			if (!Prepared(C, *Trial, Whole) || !PinTerms(C, Pinned, *Whole) || !CompileGraph(C, *Whole, Ordered, Threshold)) return false;
			for (const auto& Pattern : Arr(*Whole, TEXT("begins")))
				if (!AsRow(Pattern) || !ValidPattern(*AsRow(Pattern), NamesOf(*Whole)) || !CheckFields(C, *AsRow(Pattern), TEXT("event subject filter"), TEXT("invalid_trigger"))) return C.Fail(TEXT("invalid_trigger"));
			// "owner" is the one whom the definition names. Without a name it could never begin.
			if (!OneOf(*Whole, TEXT("begins_for"), {TEXT("actor"), TEXT("person"), TEXT("roster"), TEXT("group"), TEXT("owner"), TEXT("event_owner"), TEXT("world")}) ||
				(Whole->HasField(TEXT("begins_for")) && Arr(*Whole, TEXT("begins")).IsEmpty()) ||
				(Str(*Whole, TEXT("begins_for")) == TEXT("owner") && !Id(Str(*Terms, TEXT("owner"))))) return C.Fail(TEXT("invalid_trigger"));
		}
		if (const FRow* Changes = Obj(A, TEXT("upgrades")))
		{
			for (const auto& Pair : Changes->Values)
				if (!FString(*Pair.Key).IsNumeric() || !AsRow(Pair.Value) ||
					!CheckFields(C, *AsRow(Pair.Value), TEXT("step_map reward_map remove restart merge"), TEXT("invalid_upgrade"))) return C.Fail(TEXT("invalid_upgrade"));
		}
		else if (A.HasField(TEXT("upgrades"))) return C.Fail(TEXT("invalid_upgrade"));
		BeginWatch(C);
		ForgetOffer(C, Quest);
		Ensure(C.State(TEXT("quests")), TEXT("$catalog")).SetObjectField(Quest, Clone(*Next));
		WatchOffer(C, Quest);
		// A quest that begins by itself has to see every event from now on, also while nobody plays one.
		if (!bRetired && Terms->HasField(TEXT("begins_for")) && SharedPlace(*C.Root) < 0) SetSharedPlace(C, Latest(C));
		FRow Payload;
		Payload.SetStringField(TEXT("subject"), Quest);
		Payload.SetStringField(TEXT("quest_id"), Quest);
		Payload.SetNumberField(TEXT("version"), Version);
		Payload.SetBoolField(TEXT("retired"), bRetired);
		C.Emit(TEXT("quest_defined"), Payload);
		C.Output->SetNumberField(TEXT("version"), Version);
		C.Output->SetBoolField(TEXT("changed"), true);
		if (const auto Circle = CircleOf(*C.Root, Quest); Circle.Num()) C.Output->SetArrayField(TEXT("circle"), Circle);
		return C.Error.IsEmpty();
	}
}
