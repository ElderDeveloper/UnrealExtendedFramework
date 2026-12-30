// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

// The records of a run, the terms it was accepted under and the people who belong to it.
namespace ESG::Quests
{
	const FRow* Rows(const FRow& Root, const TCHAR* Family)
	{
		const FRow* Module = Obj(Root, TEXT("quests"));
		return Module ? Obj(*Module, Family) : nullptr;
	}

	// An old world keeps the fields of a run where a newer one keeps a family of records. One of them may be called "runs".
	static bool IsOldRun(const FRow* Row) { return Row && Row->HasTypedField<EJson::String>(TEXT("run")); }

	const FRow* FindRun(const FRow& Root, const FString& Run)
	{
		if (!Id(Run)) return nullptr;
		const FRow* Family = Rows(Root, TEXT("runs"));
		if (Family && !IsOldRun(Family))
			if (const FRow* S = Obj(*Family, Run)) return S;
		const FRow* Old = Rows(Root, *Run);
		return IsOldRun(Old) ? Old : nullptr;
	}

	void EachRun(const FRow& Root, TFunctionRef<bool(const FString&, const FRow&)> Visit)
	{
		const FRow* Module = Obj(Root, TEXT("quests"));
		if (!Module) return;
		if (const FRow* Family = Obj(*Module, TEXT("runs")); Family && !IsOldRun(Family))
			for (const auto& Pair : Family->Values)
				if (const FRow* S = AsRow(Pair.Value); S && !Visit(FString(*Pair.Key), *S)) return;
		for (const auto& Pair : Module->Values)
			if (const FRow* Old = AsRow(Pair.Value); IsOldRun(Old) && Id(FString(*Pair.Key)) && !Visit(FString(*Pair.Key), *Old)) return;
	}

	TArray<FString> RunNames(const FRow& Root, TFunctionRef<bool(const FRow&)> Wanted)
	{
		TArray<FString> Names;
		EachRun(Root, [&](const FString& Run, const FRow& S)
		{
			if (Wanted(S)) Names.Add(Run);
			return true;
		});
		Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		return Names;
	}

	FRow& EditRun(FESGContext& C, const FString& Run)
	{
		auto& Module = C.State(TEXT("quests"));
		auto Move = [&](const FString& Name)
		{
			const auto Copy = Clone(*Obj(Module, Name));
			Module.RemoveField(Name);
			Ensure(Module, TEXT("runs")).SetObjectField(Name, Copy);
		};
		// The name of the family must be free before the first record can move into it.
		if (IsOldRun(Obj(Module, TEXT("runs")))) Move(TEXT("runs"));
		if (IsOldRun(Obj(Module, Run)) && Run != TEXT("runs")) Move(Run);
		auto& S = Ensure(Ensure(Module, TEXT("runs")), Run);
		if (const int64 Place = Reached(*C.Root, Run, S); Place > Int(S, TEXT("cursor"))) S.SetNumberField(TEXT("cursor"), Place);
		return S;
	}

	const FRow* StepOf(const FRow& S, const FString& Name)
	{
		const FValue* Step = Arr(S, TEXT("steps")).FindByPredicate([&](const FValue& V) { return Str(*AsRow(V), TEXT("quest_step_id")) == Name; });
		return Step ? AsRow(*Step) : nullptr;
	}

	const FRow* ProgressOf(const FRow& S, const FString& Name)
	{
		const FRow* All = Obj(S, TEXT("progress"));
		return All ? Obj(*All, Name) : nullptr;
	}

	// ---- Reading positions. All runs that are up to date share one reader. A run that looks at the past, rebuilds its
	// counts or comes from an older save reads alone until it has caught up.

	static const TCHAR* SharedReader = TEXT("quests");
	static FString OwnReader(const FString& Run) { return TEXT("quests/") + Run; }
	/** The name in saves of earlier versions, where every run had a reader. */
	static FString OldReader(const FString& Run) { return TEXT("quest_") + Run; }

	FString RunOfReader(const FString& Reader)
	{
		for (const TCHAR* Prefix : {TEXT("quests/"), TEXT("quest_")})
			if (Reader.StartsWith(Prefix, ESearchCase::CaseSensitive)) return Reader.Mid(FCString::Strlen(Prefix));
		return {};
	}

	int64 ReaderAt(const FRow& Root, const FString& Name)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* Readers = Rules ? Obj(*Rules, TEXT("readers")) : nullptr;
		return Readers ? Int(*Readers, Name, -1) : -1;
	}

	bool HasOwnReader(const FRow& Root, const FString& Run) { return ReaderAt(Root, OwnReader(Run)) >= 0 || ReaderAt(Root, OldReader(Run)) >= 0; }

	static void MoveReader(FESGContext& C, const FString& Name, int64 Place)
	{
		if (Place == ReaderAt(*C.Root, Name)) return;
		auto& Readers = Ensure(C.State(TEXT("rules")), TEXT("readers"));
		if (Place >= 0) Readers.SetNumberField(Name, Place);
		else Readers.RemoveField(Name);
	}

	int64 SharedPlace(const FRow& Root)
	{
		const FRow* Work = Rows(Root, TEXT("$work"));
		const FRow* Place = Work ? Obj(*Work, TEXT("place")) : nullptr;
		return Place ? Int(*Place, TEXT("through"), -1) : -1;
	}

	void SetSharedPlace(FESGContext& C, int64 Place)
	{
		if (Place != SharedPlace(*C.Root))
		{
			auto& Work = Ensure(C.State(TEXT("quests")), TEXT("$work"));
			if (Place >= 0) Ensure(Work, TEXT("place")).SetNumberField(TEXT("through"), Place);
			else Work.RemoveField(TEXT("place"));
		}
		MoveReader(C, SharedReader, Place);
	}

	bool ReadsAlone(const FRow& Root, const FString& Run, const FRow& S)
	{
		// Saves of earlier versions only have the reader.
		return Bool(S, TEXT("alone")) || HasOwnReader(Root, Run);
	}

	int64 JointPlace(const FRow& Root)
	{
		const int64 Shared = SharedPlace(Root);
		const FRow* Work = Rows(Root, TEXT("$work"));
		const FRow* Page = Work ? Obj(*Work, TEXT("page")) : nullptr;
		return Page && Int(*Page, TEXT("from")) == Shared ? FMath::Max(Shared, Int(*Page, TEXT("through"))) : Shared;
	}

	int64 Reached(const FRow& Root, const FString& Run, const FRow& S)
	{
		const int64 Own = Int(S, TEXT("cursor"));
		return !IsReading(S) || ReadsAlone(Root, Run, S) ? Own : FMath::Max(Own, SharedPlace(Root));
	}

	bool BeginsAlone(const FRow& Root)
	{
		if (const FRow* All = Rows(Root, TEXT("$catalog")))
			for (const auto& Pair : All->Values)
				if (const FRow* Terms = Obj(*AsRow(Pair.Value), TEXT("terms")); Terms && Terms->HasField(TEXT("begins_for")) && !Bool(*AsRow(Pair.Value), TEXT("retired"))) return true;
		return false;
	}

	void KeepPlace(FESGContext& C, const FString& Run)
	{
		KeepWatch(C, Run);
		// Every change of a run ends here, so its record already lies in the family.
		const int64 Shared = SharedPlace(*C.Root);
		auto& S = Ensure(Ensure(C.State(TEXT("quests")), TEXT("runs")), Run);
		const int64 Cursor = Int(S, TEXT("cursor"));
		const bool bReads = IsReading(S);
		const FRow* Draft = Obj(S, TEXT("recount"));
		// A run can only join between two pages of the others. In the middle of one it may already be passed over.
		const int64 Alone = !bReads ? -1 : Draft ? Int(*Draft, TEXT("cursor")) : Shared >= 0 && Cursor < JointPlace(*C.Root) ? Cursor : -1;
		if (Alone >= 0) S.SetBoolField(TEXT("alone"), true);
		else S.RemoveField(TEXT("alone"));
		MoveReader(C, OwnReader(Run), Alone);
		MoveReader(C, OldReader(Run), -1);
		if (Shared < 0)
		{
			if (bReads && Alone < 0) SetSharedPlace(C, Cursor);
			return;
		}
		// Let go of the events that nobody needs any more. A quest that begins by itself may still need them.
		int64 Low = MAX_int64;
		EachRun(*C.Root, [&](const FString& Name, const FRow& Other)
		{
			if (IsReading(Other) && !ReadsAlone(*C.Root, Name, Other)) Low = FMath::Min(Low, Int(Other, TEXT("cursor")));
			return Low > Shared;
		});
		if (Low > Shared && !BeginsAlone(*C.Root)) SetSharedPlace(C, Low == MAX_int64 ? -1 : Low);
	}

	// ---- People

	bool HasGroup(const FRow& S)
	{
		const FString Holder = Str(S, TEXT("holder"));
		return Holder == TEXT("group") || Holder == TEXT("party");
	}

	static const FRow* RosterOf(const FRow& Root, const FString& Group)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* All = Rules ? Obj(*Rules, TEXT("rosters")) : nullptr;
		return All ? Obj(*All, Group) : nullptr;
	}
	/** It rises when a group is closed, so a new one with the same name can be told from it. */
	static int64 GroupGeneration(const FRow& Root, const FString& Group)
	{
		const FRow* Roster = RosterOf(Root, Group);
		return Roster ? Int(*Roster, TEXT("generation"), 1) : 1;
	}

	/** The people of the group today, as long as it is still the same group. */
	static const FRow* LiveGroup(const FRow& Root, const FRow& S)
	{
		const FRow* Rules = HasGroup(S) ? Obj(Root, TEXT("rules")) : nullptr;
		const FRow* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		if (!Groups || (S.HasField(TEXT("generation")) && Int(S, TEXT("generation")) != GroupGeneration(Root, Str(S, TEXT("owner"))))) return nullptr;
		return Obj(*Groups, Str(S, TEXT("owner")));
	}

	bool ClosesGroup(const FRow& S, const FRow& Event)
	{
		if (Str(Event, TEXT("event")) != TEXT("group_closed") || !HasGroup(S) || Str(Event, TEXT("group")) != Str(S, TEXT("owner"))) return false;
		// The event names the generation that comes after.
		return Event.HasField(TEXT("generation")) ? Int(Event, TEXT("generation")) > Int(S, TEXT("generation"), 1) : Int(Event, TEXT("seq")) > Int(S, TEXT("backfill_through"));
	}

	bool HasLostGroup(const FRow& Root, const FRow& S)
	{
		if (!HasGroup(S) || !Bool(S, TEXT("follows_group"))) return false;
		const FString Group = Str(S, TEXT("owner"));
		if (const FRow* Roster = RosterOf(Root, Group)) return Int(S, TEXT("generation"), 1) < Int(*Roster, TEXT("generation"), 1);
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		return !Groups || !Groups->HasField(Group);
	}

	bool KnowsCrew(const FRow& S)
	{
		const FRow* Crew = Obj(S, TEXT("members"));
		return (Crew && Crew->Values.Num()) || Arr(S, TEXT("member_history")).Num();
	}

	bool WasMember(const FRow& S, const FString& Person, int64 Seq)
	{
		const FRow* Crew = Obj(S, TEXT("members"));
		bool bMember = Crew && Crew->HasField(Person);
		const auto& History = Arr(S, TEXT("member_history"));
		for (int32 I = History.Num() - 1; I >= 0; --I)
		{
			const auto& Change = *AsRow(History[I]);
			if (Seq > Int(Change, TEXT("after"))) break;
			// The host replaces a whole list. A group of the world reports one person at a time.
			if (const FRow* Prior = Obj(Change, TEXT("prior"))) bMember = Prior->HasField(Person);
			else if (Str(Change, TEXT("member")) == Person) bMember = Bool(Change, TEXT("was"));
		}
		return bMember;
	}

	bool InCrew(const FRow& Root, const FRow& S, const FString& Person)
	{
		if (Str(S, TEXT("holder")) == TEXT("world")) return true;
		const FRow* Crew = LiveGroup(Root, S);
		if (!Crew) Crew = Obj(S, TEXT("members"));
		return (Crew && Crew->HasField(Person)) || (!HasGroup(S) && Str(S, TEXT("owner")) == Person);
	}

	bool AllowedViewer(const FRow& Root, const FRow& S, const FString& Person)
	{
		if (Str(S, TEXT("owner")) == Person) return true;
		// What belongs to a crew is open to the crew unless the definition says otherwise.
		const bool bCommon = HasGroup(S) || Str(S, TEXT("holder")) == TEXT("world");
		return Bool(S, TEXT("share"), bCommon) && InCrew(Root, S, Person);
	}

	bool MayAct(const FRow& Root, const FRow& S, const FString& Person)
	{
		if (Str(S, TEXT("owner")) == Person) return true;
		if (const FString Role = Str(S, TEXT("act_role")); !Role.IsEmpty())
		{
			const auto Roles = RolesAt(S);
			return Roles && Str(*Roles, Role) == Person;
		}
		return Bool(S, TEXT("members_act"), HasGroup(S) || Str(S, TEXT("holder")) == TEXT("world")) && InCrew(Root, S, Person);
	}

	void FollowGroup(FRow& S, const FRow& Event, int64 Gone)
	{
		if (Str(Event, TEXT("event")) != TEXT("membership_changed") || !Bool(S, TEXT("follows_group")) || Str(Event, TEXT("group")) != Str(S, TEXT("owner"))) return;
		// Those were the people of an earlier group with this name.
		if (Int(Event, TEXT("seq")) <= Int(S, TEXT("group_from"))) return;
		const FString Member = Str(Event, TEXT("member"), Str(Event, TEXT("actor")));
		auto& Crew = Ensure(S, TEXT("members"));
		const bool bJoins = Bool(Event, TEXT("joined")), bWas = Crew.HasField(Member);
		if (bJoins == bWas || !Id(Member)) return;
		if (bJoins) Crew.SetNumberField(Member, 1);
		else Crew.RemoveField(Member);
		auto History = Arr(S, TEXT("member_history"));
		History.RemoveAll([&](const FValue& V) { return Int(*AsRow(V), TEXT("after")) <= Gone; });
		if (History.Num() >= 512) History.RemoveAt(0);
		auto Entry = MakeShared<FRow>();
		Entry->SetNumberField(TEXT("after"), Int(Event, TEXT("seq")));
		Entry->SetStringField(TEXT("member"), Member);
		Entry->SetBoolField(TEXT("was"), bWas);
		History.Add(MakeShared<FJsonValueObject>(Entry));
		S.SetArrayField(TEXT("member_history"), History);
	}

	/** The members of a group behind a place of the log, seen from the present. From receives the place where the group
	 * begins, if an earlier one with its name was closed since then. */
	static TSharedRef<FRow> GroupAt(const FESGContext& C, const FRow& S, int64 Seq, int64& From)
	{
		auto Crew = MakeShared<FRow>();
		if (const FRow* Now = LiveGroup(OtherRows(C), S))
			for (const auto& Pair : Now->Values) Crew->SetNumberField(Pair.Key, 1);
		for (int64 I = Committed(*C.Root); I > Seq; --I)
		{
			const FRow* Event = EventAt(*C.Root, I);
			if (!Event || Str(*Event, TEXT("group")) != Str(S, TEXT("owner"))) continue;
			if (Str(*Event, TEXT("event")) == TEXT("group_closed"))
			{
				From = I;
				Crew->Values.Reset();
				break;
			}
			if (Str(*Event, TEXT("event")) != TEXT("membership_changed")) continue;
			const FString Member = Str(*Event, TEXT("member"), Str(*Event, TEXT("actor")));
			if (!Bool(*Event, TEXT("joined"))) Crew->SetNumberField(Member, 1);
			// A change of the role is recorded as joining too. Only a plain joining proves that somebody was not there before.
			else if (!Event->HasField(TEXT("role"))) Crew->RemoveField(Member);
		}
		return Crew;
	}

	// ---- Terms

	static bool Bind(FESGContext& C, FRow& S, const FRow& Updates, bool bOpening)
	{
		const auto* Roles = Obj(Updates, TEXT("roles"));
		if (!Roles) return !Updates.HasField(TEXT("roles")) || C.Fail(TEXT("invalid_binding"));
		if (Roles->Values.Num() > 64) return C.Fail(TEXT("binding_limit"));
		auto& Stored = Ensure(S, TEXT("roles"));
		for (const auto& Pair : Roles->Values)
		{
			if (!Id(FString(*Pair.Key)) || !Id(Str(*Roles, FString(*Pair.Key)))) return C.Fail(TEXT("invalid_binding"));
			if (!bOpening && (!Stored.HasField(Pair.Key) ||
				!Arr(S, TEXT("replaceable")).ContainsByPredicate([&](const FValue& V){ return V->AsString() == FString(*Pair.Key); })))
				return C.Fail(TEXT("binding_locked"));
			Stored.SetStringField(FString(*Pair.Key), Str(*Roles, FString(*Pair.Key)));
		}
		return true;
	}

	static bool Roster(FESGContext& C, FRow& S, const FRow& A)
	{
		if (!A.HasField(TEXT("members"))) return true;
		if (!IdList(A, TEXT("members")) || Arr(A, TEXT("members")).Num() > 128) return C.Fail(TEXT("invalid_members"));
		auto Next = MakeShared<FRow>();
		for (const auto& Person : Arr(A, TEXT("members"))) Next->SetNumberField(Person->AsString(), 1);
		S.SetObjectField(TEXT("members"), Next);
		return true;
	}

	static bool WordIn(const FRow& A, const TCHAR* Field, const TCHAR* Words)
	{
		if (!A.HasField(Field)) return true;
		TArray<FString> Known;
		FString(Words).ParseIntoArrayWS(Known);
		const FString Word = Str(A, Field);
		return Known.ContainsByPredicate([&](const FString& W) { return W.Equals(Word, ESearchCase::CaseSensitive); });
	}

	/** When the run ends at the latest: a moment, the start of a day of fixed length or a day of a named calendar. */
	static bool PinDeadline(FESGContext& C, FRow& S, const FRow& A)
	{
		const bool bDay = A.HasField(TEXT("first_invalid_day")), bFixed = A.HasField(TEXT("day_ms")), bClock = A.HasField(TEXT("clock"));
		if (!OptionalIntegers(A, {TEXT("day_ms"), TEXT("first_invalid_day")}, 1, MAX_int32) || !OptionalIntegers(A, {TEXT("deadline")}, 0) || !OptionalIntegers(A, {TEXT("time_limit")}, 1, MaxUnits / 2) ||
			(A.HasField(TEXT("time_limit")) && (bDay || Int(A, TEXT("deadline")))) || !OptionalIds(A, {TEXT("clock")}) ||
			bDay != (bFixed || bClock) || (bFixed && bClock) || (bDay && (Bool(A, TEXT("personal")) || A.HasField(TEXT("quorum")) || A.HasField(TEXT("deadline"))))) return C.Fail(TEXT("invalid_admission"));
		if (bFixed)
		{
			const auto Rollover = Int(A, TEXT("day_ms")) * Int(A, TEXT("first_invalid_day"));
			if (Rollover <= 1 || Rollover > MaxUnits) return C.Fail(TEXT("invalid_calendar"));
			S.SetNumberField(TEXT("calendar_deadline"), Rollover - 1);
		}
		if (bClock)
		{
			// A calendar can jump, so nobody knows this moment in advance. The day itself ends the run.
			auto& Day = Ensure(S, TEXT("last_day"));
			Day.SetStringField(TEXT("clock"), Str(A, TEXT("clock")));
			Day.SetNumberField(TEXT("first_invalid_day"), Int(A, TEXT("first_invalid_day")));
		}
		return true;
	}

	bool PinTerms(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Holder = Str(A, TEXT("holder"));
		if (!WordIn(A, TEXT("holder"), TEXT("player character account group party world scenario")) || !WordIn(A, TEXT("repeats"), TEXT("never after_failure always")) ||
			!WordIn(A, TEXT("ends"), TEXT("by_itself claimed")) || !WordIn(A, TEXT("penalty"), TEXT("by_itself by_hand")) || !WordIn(A, TEXT("open_claims"), TEXT("carry clear release")) || !WordIn(A, TEXT("exclusion_for"), TEXT("owner world")) ||
			!OptionalFields(A, EJson::Boolean, {TEXT("personal"), TEXT("share"), TEXT("can_give_up"), TEXT("allow_roster_change"), TEXT("members_act"), TEXT("travels"), TEXT("ends_on_failure"), TEXT("excuses_skipped")}) ||
			!OptionalIntegers(A, {TEXT("rest"), TEXT("failure_rest"), TEXT("most_runs"), TEXT("period")}, 0, MaxUnits) || !OptionalIntegers(A, {TEXT("quorum"), TEXT("generation")}, 1, MAX_int32) ||
			!OptionalIds(A, {TEXT("exclusion"), TEXT("source"), TEXT("act_role"), TEXT("turn_in_poi"), TEXT("turn_in_role")}) ||
			!IdList(A, TEXT("replaceable")) || !Positive(A, TEXT("version"), 1) || (Bool(A, TEXT("personal")) && A.HasField(TEXT("quorum")))) return C.Fail(TEXT("invalid_admission"));
		// Only what belongs to one person can go with this person, and the days of a calendar mean nothing elsewhere.
		if (Bool(A, TEXT("travels")) && (!WordIn(A, TEXT("holder"), TEXT("player character account")) || Arr(A, TEXT("members")).Num() || A.HasField(TEXT("clock")) || A.HasField(TEXT("day_ms")) ||
			A.HasField(TEXT("once_per")) || !WordIn(A, TEXT("begins_for"), TEXT("actor person roster owner event_owner")))) return C.Fail(TEXT("invalid_travel"));
		if (!CheckActions(C, A, TEXT("on_fail"), TEXT("invalid_failure")) || !PinDeadline(C, S, A)) return false;
		if (!Holder.IsEmpty()) S.SetStringField(TEXT("holder"), Holder);
		if (!Bind(C, S, A, true) || !Roster(C, S, A)) return false;
		if (HasGroup(S))
		{
			S.SetStringField(TEXT("owner"), Str(A, TEXT("owner"), Str(S, TEXT("owner"))));
			// A name can serve another group later. Nothing of this one passes on to it.
			S.SetNumberField(TEXT("generation"), Int(A, TEXT("generation"), GroupGeneration(OtherRows(C), Str(S, TEXT("owner")))));
			// The world knows the people of its groups. Nobody has to have formed this one yet: whoever joins later belongs to it.
			if (!A.HasField(TEXT("members"))) S.SetBoolField(TEXT("follows_group"), true);
			else if (LiveGroup(OtherRows(C), S)) return C.Fail(TEXT("invalid_members"));
		}
		else if (A.HasField(TEXT("generation"))) S.SetNumberField(TEXT("generation"), Int(A, TEXT("generation")));
		auto& Roles = Ensure(S, TEXT("roles"));
		if (!IdList(A, TEXT("needs_roles"))) return C.Fail(TEXT("invalid_binding"));
		for (const TCHAR* List : {TEXT("replaceable"), TEXT("needs_roles")})
			for (const auto& V : Arr(A, List))
				if (!Roles.HasField(V->AsString())) return C.Fail(TEXT("unknown_role"));
		for (const TCHAR* Field : {TEXT("act_role"), TEXT("turn_in_role")})
			if (A.HasField(Field) && !Roles.HasField(Str(A, Field))) return C.Fail(TEXT("unknown_role"));
		if (const FRow* Loss = Obj(A, TEXT("on_loss")))
		{
			for (const auto& Pair : Loss->Values)
				if (!Roles.HasField(Pair.Key) || !WordIn(*Loss, *Pair.Key, TEXT("wait replace fail skip"))) return C.Fail(TEXT("invalid_binding"));
		}
		else if (A.HasField(TEXT("on_loss"))) return C.Fail(TEXT("invalid_binding"));
		if (const FRow* Next = Obj(A, TEXT("candidates")))
		{
			for (const auto& Pair : Next->Values)
				if (!Roles.HasField(FString(*Pair.Key)) || !IdList(*Next, FString(*Pair.Key)) || Arr(*Next, FString(*Pair.Key)).Num() > 32) return C.Fail(TEXT("invalid_binding"));
		}
		else if (A.HasField(TEXT("candidates"))) return C.Fail(TEXT("invalid_binding"));
		if (const FRow* Once = Obj(A, TEXT("once_per")))
		{
			if (!Id(Str(*Once, TEXT("clock"))) || !Positive(*Once, TEXT("days"), 1) || !OptionalFields(*Once, EJson::Boolean, {TEXT("rolling")}) || !CheckFields(C, *Once, TEXT("clock days rolling"), TEXT("invalid_admission"))) return C.Fail(TEXT("invalid_admission"));
		}
		else if (A.HasField(TEXT("once_per"))) return C.Fail(TEXT("invalid_admission"));
		if (const FRow* Cycle = Obj(A, TEXT("cycle_since")); Cycle ? !ValidPattern(*Cycle, NamesOf(A)) : A.HasField(TEXT("cycle_since"))) return C.Fail(TEXT("invalid_since"));
		S.SetNumberField(TEXT("version"), Int(A, TEXT("version"), 1));
		S.SetNumberField(TEXT("admitted"), C.Now);
		S.SetStringField(TEXT("scope"), C.Scope);
		S.SetStringField(TEXT("issuer"), C.Issuer);
		S.SetStringField(TEXT("cause"), C.Request);
		for (const TCHAR* Key : {TEXT("source"), TEXT("exclusion"), TEXT("exclusion_for"), TEXT("allow_roster_change"), TEXT("share"), TEXT("members_act"), TEXT("act_role"),
			TEXT("replaceable"), TEXT("rest"), TEXT("failure_rest"), TEXT("most_runs"), TEXT("period"), TEXT("personal"), TEXT("quorum"), TEXT("on_fail"), TEXT("penalty"), TEXT("on_loss"), TEXT("candidates"),
			TEXT("once_per"), TEXT("open_claims"), TEXT("cycle_since"), TEXT("turn_in_poi"), TEXT("turn_in_role"), TEXT("args"), TEXT("travels"), TEXT("time_limit"), TEXT("ends_on_failure"), TEXT("excuses_skipped"), TEXT("data")})
			if (A.HasField(Key)) S.SetField(Key, A.Values[Key]);
		return true;
	}

	// ---- Changes while the run is played

	/** Keep how something was up to a place of the log, as long as the log can still be read that far back. */
	static bool Record(FESGContext& C, FRow& S, const TCHAR* List, const FRow& Prior)
	{
		auto History = Arr(S, List);
		const int64 Gone = Trimmed(*C.Root);
		History.RemoveAll([&](const FValue& V) { return Int(*AsRow(V), TEXT("after")) <= Gone; });
		if (History.Num() >= 128) return C.Fail(TEXT("binding_limit"));
		auto Entry = MakeShared<FRow>();
		Entry->SetNumberField(TEXT("after"), Latest(C));
		Entry->SetObjectField(TEXT("prior"), Clone(Prior));
		if (const FRow* Lost = Obj(S, TEXT("lost"))) Entry->SetObjectField(TEXT("lost"), Clone(*Lost));
		History.Add(MakeShared<FJsonValueObject>(Entry));
		S.SetArrayField(List, History);
		return true;
	}

	bool LoseRole(FESGContext& C, FRow& S, const FString& Role)
	{
		auto& Roles = Ensure(S, TEXT("roles"));
		if (!Roles.HasField(Role)) return C.Fail(TEXT("unknown_role"));
		const FRow* Loss = Obj(S, TEXT("on_loss"));
		const FString Policy = Loss ? Str(*Loss, Role, TEXT("wait")) : FString(TEXT("wait"));
		if (Policy == TEXT("replace"))
		{
			const FRow* All = Obj(S, TEXT("candidates"));
			TArray<FValue> Next = All ? Arr(*All, Role) : TArray<FValue>();
			Next.RemoveAll([&](const FValue& V) { return V->AsString() == Str(Roles, Role); });
			if (Next.IsEmpty()) return Finalize(C, S, TEXT("failed"), {}, TEXT("role_lost"));
			if (!Record(C, S, TEXT("binding_history"), Roles)) return false;
			Roles.SetStringField(Role, Next[0]->AsString());
			if (S.HasField(TEXT("lost"))) Ensure(S, TEXT("lost")).RemoveField(Role);
			Next.RemoveAt(0);
			Ensure(S, TEXT("candidates")).SetArrayField(Role, Next);
			return true;
		}
		if (Policy == TEXT("fail")) return Finalize(C, S, TEXT("failed"), {}, TEXT("role_lost"));
		if (Policy == TEXT("skip"))
		{
			for (const auto& V : Arr(S, TEXT("steps")))
				if (Str(*AsRow(V), TEXT("actor_role")) == Role || Str(*AsRow(V), TEXT("subject_role")) == Role) SkipStep(C, S, Str(*AsRow(V), TEXT("quest_step_id")), TEXT("role_lost"));
			return SettleGraph(C, S, {});
		}
		// Somebody else may be named later. Until then nobody plays this role, and its steps wait.
		if (const FRow* Lost = Obj(S, TEXT("lost")); Lost && Lost->HasField(Role)) return true;
		if (!Record(C, S, TEXT("binding_history"), Roles)) return false;
		Ensure(S, TEXT("lost")).SetStringField(Role, Str(Roles, Role));
		return true;
	}

	bool Change(FESGContext& C, FRow& S, const FRow& A)
	{
		const bool bGuest = C.bResolvedIntent;
		const bool bManages = Str(S, TEXT("owner")) == C.Issuer || (!bGuest && (HasGroup(S) || Str(S, TEXT("holder")) == TEXT("world"))) ||
			(S.HasField(TEXT("act_role")) && MayAct(*C.Root, S, C.Issuer));
		if (!IsActive(S) || !bManages || !IdList(A, TEXT("lost")) || (bGuest && A.HasField(TEXT("lost"))) ||
			(!A.HasField(TEXT("roles")) && !A.HasField(TEXT("members")) && !A.HasField(TEXT("lost")))) return C.Fail(TEXT("change_unavailable"));
		if (Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("stale_quest"));
		if (A.HasField(TEXT("members")) && (!Bool(S, TEXT("allow_roster_change")) || Bool(S, TEXT("follows_group")))) return C.Fail(TEXT("roster_locked"));
		if (A.HasField(TEXT("roles")))
		{
			if (!Record(C, S, TEXT("binding_history"), Ensure(S, TEXT("roles"))) || !Bind(C, S, A, false)) return false;
			if (S.HasField(TEXT("lost")))
				for (const auto& Pair : Obj(A, TEXT("roles"))->Values) Ensure(S, TEXT("lost")).RemoveField(Pair.Key);
		}
		if (A.HasField(TEXT("members")) && !Record(C, S, TEXT("member_history"), Ensure(S, TEXT("members")))) return false;
		if (!Roster(C, S, A)) return false;
		for (const auto& Role : Arr(A, TEXT("lost")))
			if (IsActive(S) && !LoseRole(C, S, Role->AsString())) return false;
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Payload.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
		Payload.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		Payload.SetNumberField(TEXT("after"), Latest(C));
		C.Emit(TEXT("quest_changed"), Payload);
		return true;
	}

	bool HostSteps(FESGContext& C, const FString& As, const TArray<FValue>& Work, TFunctionRef<FValue(const FString&)> Find, const FString& Key, bool bGives)
	{
		// A step can replace the rows that the names come from. So all of them are filled in first.
		TArray<FValue> Steps;
		for (const auto& V : Work) Steps.Add(Filled(V, Find));
		// The host wrote these steps into the definition. Who triggered them only decides whom they are for.
		TGuardValue<bool> Rights(C.bResolvedIntent, false);
		TGuardValue<FString> Person(C.Issuer, As);
		TGuardValue<FString> Occurrence(C.Request, TEXT("quest|") + Key);
		// They act now, also when the work around them looks at the world as it was.
		TGuardValue<const FRow*> Now(Earlier(), nullptr);
		for (int32 I = 0; I < Steps.Num(); ++I)
		{
			TGuardValue<uint32> Place(C.Slot, (2166136261u ^ uint32(I + 1)) * 16777619u);
			TGuardValue<bool> Repeated(C.bRepeated, false);
			if (!ESG::Actions(C, {Steps[I]})) return false;
			if (bGives && C.bRepeated) return C.Fail(TEXT("duplicate_grant"));
		}
		C.Output = MakeShared<FRow>();
		return true;
	}

	bool Recover(FESGContext& C, const FString& Run, const FRow& A)
	{
		auto& S = EditRun(C, Run);
		const FString Key = Str(A, TEXT("quest_step_id"));
		if (!IsActive(S) || !MayAct(*C.Root, S, C.Issuer)) return C.Fail(TEXT("recovery_unavailable"));
		const auto* Progress = ProgressOf(S, Key);
		if (!Progress || Str(*Progress, TEXT("status")) != TEXT("open") || Int(*Progress, TEXT("attempt")) != Int(A, TEXT("attempt")))
			return C.Fail(TEXT("stale_attempt"));
		const auto* Step = StepOf(S, Key);
		const auto* Terms = Step ? Obj(*Step, TEXT("recovery")) : nullptr;
		if (!Terms || Ensure(S, TEXT("recovered")).HasField(Key)) return C.Fail(TEXT("recovery_unavailable"));
		FString Reason;
		const EAnswer Answer = Ask(C, S, Key, Terms->TryGetField(TEXT("when")), {}, Reason, {}, C.Issuer);
		if (Answer == EAnswer::Open) return C.Fail(TEXT("unknown"));
		if (Answer == EAnswer::No) return C.Fail(TEXT("recovery_unavailable"));
		Ensure(S, TEXT("recovered")).SetStringField(Key, C.Request);
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Run);
		Payload.SetStringField(TEXT("subject"), Key);
		Payload.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Payload.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
		Payload.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		const FNames Names{&S, LastRoles(S), Key, C.Issuer};
		if (!HostSteps(C, C.Issuer, TArray<FValue>(Arr(*Terms, TEXT("actions"))), [&](const FString& Token) { return Names.Find(Token); }, FString::Printf(TEXT("%s|%lld|recovery|%s"), *Run, Int(S, TEXT("opening")), *Key), true)) return false;
		C.Emit(TEXT("quest_recovered"), Payload);
		return true;
	}

	// ---- Time that stands still

	bool SetPause(FESGContext& C, FRow& S, bool bPause, const TCHAR* By, int64 At)
	{
		if (S.HasField(TEXT("paused_at")) == bPause) return true;
		if (bPause)
		{
			S.SetNumberField(TEXT("paused_at"), At);
			S.SetStringField(TEXT("paused_by"), By);
			return true;
		}
		const int64 Delta = At - Int(S, TEXT("paused_at"));
		if (Delta < 0) return C.Fail(TEXT("clock_reversed"));
		auto Shift = [&](FRow& Row, const TCHAR* Field) { if (const int64 Old = Int(Row, Field)) Row.SetNumberField(Field, Later(Old, Delta)); };
		Shift(S, TEXT("deadline"));
		auto& Progress = Ensure(S, TEXT("progress"));
		for (const FString& Name : SortedKeys(Progress))
			if (auto& P = Ensure(Progress, Name); Str(P, TEXT("status")) == TEXT("open")) Shift(P, TEXT("due"));
		S.RemoveField(TEXT("paused_at"));
		S.RemoveField(TEXT("paused_by"));
		S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), At));
		S.SetNumberField(TEXT("paused_ms"), Later(Int(S, TEXT("paused_ms")), Delta));
		return true;
	}

	int64 AwaySince(const FRow& Root, const FString& Person)
	{
		const FRow* All = Rows(Root, TEXT("$away"));
		const FRow* Row = All ? Obj(*All, Person) : nullptr;
		return Row ? Int(*Row, TEXT("at")) : -1;
	}

	/** From when on too few people are here, seen from a moment. MAX_int64 as long as enough of them are. */
	static int64 TooFewFrom(const FRow& Root, const FRow& S, int64 At)
	{
		TArray<FString> People;
		int64 Needed = 1;
		if (Bool(S, TEXT("personal"))) People.Add(Str(S, TEXT("owner")));
		else
		{
			Needed = Int(S, TEXT("quorum"));
			if (const FRow* Crew = Obj(S, TEXT("members"))) ESG::JsonKeys(Crew->Values, People);
			if (!HasGroup(S)) People.AddUnique(Str(S, TEXT("owner")));
		}
		TArray<int64> Gone;
		for (const FString& Person : People)
			if (const int64 Since = AwaySince(Root, Person); Since >= 0) Gone.Add(Since);
		Gone.Sort();
		const int64 Spare = People.Num() - Needed;
		return Spare < 0 ? At : Spare < Gone.Num() ? FMath::Max(At, Gone[int32(Spare)]) : MAX_int64;
	}

	bool FollowPresence(FESGContext& C, FRow& S, int64 At)
	{
		const bool bPersonal = Bool(S, TEXT("personal"));
		if (!IsActive(S) || (!bPersonal && !S.HasField(TEXT("quorum")))) return true;
		const TCHAR* By = bPersonal ? TEXT("away") : TEXT("quorum");
		const int64 From = TooFewFrom(*C.Root, S, At);
		if (S.HasField(TEXT("paused_at")))
		{
			const int64 Paused = Int(S, TEXT("paused_at"));
			// The owner has stopped the time by hand, or it goes on standing still for the same reason.
			if (Str(S, TEXT("paused_by")) != By || (Paused < At && From <= At)) return true;
			if (Paused < At)
			{
				if (!SetPause(C, S, false, By, At)) return false;
			}
			else
			{
				// Seen from this moment it was going to stand still later. That is decided anew.
				S.RemoveField(TEXT("paused_at"));
				S.RemoveField(TEXT("paused_by"));
			}
		}
		return From == MAX_int64 || SetPause(C, S, true, By, From);
	}

	bool Presence(FESGContext& C, const FRow& A)
	{
		const FString Person = Str(A, TEXT("player"));
		const bool bHere = Bool(A, TEXT("present"));
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		if (!Id(Person) || !A.HasTypedField<EJson::Boolean>(TEXT("present"))) return C.Fail(TEXT("invalid_presence"));
		auto Theirs = [&]
		{
			return RunNames(*C.Root, [&](const FRow& S)
			{
				return IsReading(S) && ((Bool(S, TEXT("personal")) && Str(S, TEXT("owner")) == Person) || (S.HasField(TEXT("quorum")) && InCrew(*C.Root, S, Person)));
			});
		};
		// Whatever happened before this moment still counts with the time running, also for a quest that has yet to begin.
		TMap<FString, bool> Names;
		for (const FString& Run : Theirs()) Names.Add(Run, true);
		Names.Add(TEXT("$"), false);
		SettleUntilNow(C, Names);
		if (!C.Error.IsEmpty()) return false;
		// A quest that begins later asks who is here.
		const bool bNews = bHere != (AwaySince(*C.Root, Person) < 0);
		if (bNews)
		{
			auto& Away = Ensure(C.State(TEXT("quests")), TEXT("$away"));
			if (bHere) Away.RemoveField(Person);
			else Ensure(Away, Person).SetNumberField(TEXT("at"), C.Now);
		}
		int64 Changed = 0;
		auto Problems = MakeShared<FRow>();
		for (const FString& Run : Theirs())
		{
			FString Refusal;
			const bool bDone = C.Attempt([&]
			{
				auto& S = EditRun(C, Run);
				const FString Before = Json(S);
				if (!FollowPresence(C, S, C.Now)) return false;
				const bool bSame = Json(S).Equals(Before, ESearchCase::CaseSensitive);
				Changed += bNews || !bSame;
				if (bSame) return true;
				S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
				KeepPlace(C, Run);
				return C.Error.IsEmpty();
			}, Refusal);
			if (!bDone) Problems->SetStringField(Run, Refusal);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Changed);
		if (Problems->Values.Num()) C.Output->SetObjectField(TEXT("problems"), Problems);
		return true;
	}

	// ---- What stays of a run that left

	static FString PastKey(const FRow& Of)
	{
		const int64 Generation = Int(Of, TEXT("generation"));
		return Str(Of, TEXT("owner")) + TEXT("/") + Str(Of, TEXT("quest_id")) + (Generation > 1 ? TEXT("/") + LexToString(Generation) : FString());
	}

	const FRow* Remembered(const FRow& Root, const FRow& Of)
	{
		const FRow* All = Rows(Root, TEXT("$ledger"));
		return All ? Obj(*All, PastKey(Of)) : nullptr;
	}

	const FRow* RememberedRun(const FRow& Root, const FString& Run, FString& Status)
	{
		if (const FRow* All = Rows(Root, TEXT("$ledger")))
			for (const auto& Pair : All->Values)
				for (const auto& V : Arr(*AsRow(Pair.Value), TEXT("last")))
					if (Str(*AsRow(V), TEXT("run")) == Run)
					{
						Status = Str(*AsRow(V), TEXT("status"));
						return AsRow(Pair.Value);
					}
		return nullptr;
	}

	void Remember(FESGContext& C, const FString& Run, const FRow& S)
	{
		// Nobody can ask for a group that is no more. A new one with its name starts without its past.
		if (HasLostGroup(*C.Root, S)) return;
		auto& Past = Ensure(Ensure(C.State(TEXT("quests")), TEXT("$ledger")), PastKey(S));
		const FString Status = Str(S, TEXT("status"));
		for (const TCHAR* Field : {TEXT("owner"), TEXT("quest_id"), TEXT("generation"), TEXT("holder"), TEXT("follows_group"), TEXT("share")})
			if (S.HasField(Field)) Past.SetField(Field, S.TryGetField(Field));
		// Whoever could see the quest can still ask how it ended.
		if (const FRow* Crew = Obj(S, TEXT("members")); Crew && Crew->Values.Num() && Bool(S, TEXT("share"), HasGroup(S)))
			for (const auto& Pair : Crew->Values)
				if (auto& Known = Ensure(Past, TEXT("members")); Known.Values.Num() < MaxPeople) Known.SetNumberField(Pair.Key, 1);
		Past.SetNumberField(TEXT("noted_at"), C.Now);
		auto Add = [&](const TCHAR* Field, int64 More) { Past.SetNumberField(Field, Int(Past, Field) + More); };
		auto Raise = [&](const TCHAR* Field, int64 Value) { Past.SetNumberField(Field, FMath::Max(Int(Past, Field), Value)); };
		if (Status != TEXT("retired")) Add(TEXT("runs"), 1);
		Add(*Status, 1);
		Raise(TEXT("cursor"), Int(S, TEXT("cursor")));
		const int64 Ended = Int(S, TEXT("ended_at"));
		if (Ended >= Int(Past, TEXT("ended_at")))
		{
			Past.SetNumberField(TEXT("ended_at"), Ended);
			Past.SetStringField(TEXT("status"), Status);
			Past.SetStringField(TEXT("run"), Run);
		}
		// Only the latest names are kept, so this record cannot grow for ever. A host never goes back that many cycles.
		auto Append = [&](const TCHAR* List, const FValue& Value, int32 Most)
		{
			auto Values = Arr(Past, List);
			Values.Add(Value);
			if (Values.Num() > Most) Values.RemoveAt(0, Values.Num() - Most);
			Past.SetArrayField(List, Values);
		};
		auto Name = MakeShared<FRow>();
		Name->SetStringField(TEXT("run"), Run);
		Name->SetStringField(TEXT("status"), Status);
		Append(TEXT("last"), MakeShared<FJsonValueObject>(Name), 16);
		if (Status == TEXT("retired")) return;
		const FString Repeats = Str(S, TEXT("repeats"));
		if (Repeats != TEXT("always") && !(Status == TEXT("failed") && Repeats == TEXT("after_failure"))) Past.SetBoolField(TEXT("taken"), true);
		if (const int64 Cap = Int(S, TEXT("most_runs"))) Past.SetNumberField(TEXT("most_runs"), Past.HasField(TEXT("most_runs")) ? FMath::Min(Cap, Int(Past, TEXT("most_runs"))) : Cap);
		Raise(TEXT("rest_until"), Later(Ended, Status == TEXT("failed") ? Int(S, TEXT("failure_rest"), Int(S, TEXT("rest"))) : Int(S, TEXT("rest"))));
		if (const int64 Period = Int(S, TEXT("period"))) Raise(TEXT("rest_until"), Later(Int(S, TEXT("admitted")) / Period * Period, Period));
		if (const FRow* Once = Obj(S, TEXT("once_per")); Once && Int(S, TEXT("admitted_day"), -1) >= Int(Past, TEXT("day"), -1))
		{
			Past.SetObjectField(TEXT("once_per"), Clone(*Once));
			Past.SetNumberField(TEXT("day"), Int(S, TEXT("admitted_day")));
		}
		if (S.HasField(TEXT("cycle"))) Append(TEXT("cycles"), S.TryGetField(TEXT("cycle")), 64);
		if (Int(S, TEXT("trigger_seq")) > Trimmed(*C.Root)) Append(TEXT("triggers"), S.TryGetField(TEXT("trigger_seq")), 256);
	}

	bool Forget(FESGContext& C, const FRow& A)
	{
		const FString Owner = Str(A, TEXT("owner")), Quest = Str(A, TEXT("quest_id"));
		const int64 Limit = Positive(A, TEXT("limit"), 64, 256);
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		if (!OptionalIds(A, {TEXT("owner"), TEXT("quest_id")}) || (Owner.IsEmpty() && Quest.IsEmpty()) || !Limit) return C.Fail(TEXT("invalid_quest"));
		auto Is = [&](const FRow& Row) { return (Owner.IsEmpty() || Str(Row, TEXT("owner")) == Owner) && (Quest.IsEmpty() || Str(Row, TEXT("quest_id")) == Quest); };
		int64 Count = 0, Kept = 0;
		bool bMore = false;
		auto Room = [&]
		{
			bMore |= Count >= Limit;
			return !bMore;
		};
		for (const FString& Run : RunNames(*C.Root, Is))
		{
			// What is played or owed is no memory. The host ends it first.
			if (const FRow& S = *FindRun(*C.Root, Run); IsOpen(S) || Owes(S) || S.HasField(TEXT("writing")))
			{
				++Kept;
				continue;
			}
			if (!Room()) break;
			EditRun(C, Run);
			Ensure(C.State(TEXT("quests")), TEXT("runs")).RemoveField(Run);
			++Count;
		}
		if (const FRow* All = Rows(*C.Root, TEXT("$ledger")))
			for (const FString& Key : SortedKeys(*All))
			{
				if (!Is(*Obj(*Rows(*C.Root, TEXT("$ledger")), Key))) continue;
				if (!Room()) break;
				Ensure(C.State(TEXT("quests")), TEXT("$ledger")).RemoveField(Key);
				++Count;
			}
		if (Quest.IsEmpty())
			for (const TCHAR* Family : {TEXT("$views"), TEXT("$away")})
				if (const FRow* All = Rows(*C.Root, Family); All && All->HasField(Owner) && Room())
				{
					Ensure(C.State(TEXT("quests")), Family).RemoveField(Owner);
					++Count;
				}
		if (Count)
		{
			FRow Payload;
			for (const TCHAR* Field : {TEXT("owner"), TEXT("quest_id")})
				if (A.HasField(Field)) Payload.SetField(Field, A.TryGetField(Field));
			if (!Quest.IsEmpty()) Payload.SetStringField(TEXT("subject"), Quest);
			Payload.SetNumberField(TEXT("count"), Count);
			C.Emit(TEXT("quest_forgotten"), Payload);
		}
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetNumberField(TEXT("kept"), Kept);
		C.Output->SetBoolField(TEXT("more"), bMore);
		return C.Error.IsEmpty();
	}

	/** The people of a new run as they were when it opened. */
	void PinCrew(FESGContext& C, FRow& S)
	{
		if (!Bool(S, TEXT("follows_group"))) return;
		int64 From = 0;
		S.SetObjectField(TEXT("members"), GroupAt(C, S, Int(S, TEXT("cursor")), From));
		if (From) S.SetNumberField(TEXT("group_from"), From);
	}
}
