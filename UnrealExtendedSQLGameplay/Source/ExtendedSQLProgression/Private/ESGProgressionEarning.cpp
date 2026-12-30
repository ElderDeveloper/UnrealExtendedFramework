// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCore.h"

namespace ESG::Progression
{
	// ---- Progress that somebody earns

	bool Once(const FTrack& T, const FRow& A, const FString& Place, FRow& Meter)
	{
		auto& C = T.C;
		if (A.HasField(TEXT("cursor")))
		{
			// A producer with a running number needs one number of memory, for ever.
			const FString Producer = Str(A, TEXT("cursor"));
			const int64 Through = Int(A, TEXT("through"));
			if (!Id(Producer) || Through < 1 || A.HasField(TEXT("occurrence"))) return C.Fail(TEXT("invalid_progress"));
			auto& Cursors = Ensure(Meter, TEXT("cursors"));
			if (Through <= Int(Cursors, Producer)) return C.Fail(TEXT("already_credited"));
			const int64 Turn = Int(Meter, TEXT("credited")) + 1;
			Meter.SetNumberField(TEXT("credited"), Turn);
			auto& Turns = Ensure(Meter, TEXT("turns"));
			Turns.SetNumberField(Producer, Turn);
			Cursors.SetNumberField(Producer, Through);
			if (Cursors.Values.Num() > Remembered)
			{
				// The one that has been silent longest makes room.
				FString Silent = Producer;
				for (const FString& Name : SortedKeys(Cursors)) if (Int(Turns, Name) < Int(Turns, Silent)) Silent = Name;
				Cursors.RemoveField(Silent);
				Turns.RemoveField(Silent);
			}
			return true;
		}
		const FString Occurrence = Str(A, TEXT("occurrence"));
		if (!Id(Occurrence)) return C.Fail(TEXT("invalid_progress"));
		const auto* Known_ = Shelf(C, TEXT("seen"), Place, Occurrence);
		if (Known_ && Known_->HasField(Occurrence)) return C.Fail(TEXT("already_credited"));
		const int64 Number = Int(Meter, TEXT("credited")) + 1;
		Meter.SetNumberField(TEXT("credited"), Number);
		auto& Row = EditShelf(C, TEXT("seen"), Place, Occurrence);
		Row.SetNumberField(Occurrence, Number);
		if (Row.Values.Num() > Remembered)
		{
			// The one that is longest ago makes room.
			FString Oldest = Occurrence;
			for (const auto& Pair : Row.Values) if (Pair.Value->AsNumber() < Num(Row, Oldest)) Oldest = Pair.Key;
			Row.RemoveField(Oldest);
		}
		return true;
	}

	/** Has a window that is over counted this event already? Then a late copy of it is no new one. */
	static bool Counted(const FTrack& T, const FRow& A, const FString& Place)
	{
		const auto* Meter = Find(T.C, TEXT("meters"), Place);
		const auto* Cursors = Meter ? Obj(*Meter, TEXT("cursors")) : nullptr;
		if (A.HasField(TEXT("cursor"))) return Cursors && Int(A, TEXT("through")) <= Int(*Cursors, Str(A, TEXT("cursor")));
		const auto* Known_ = Shelf(T.C, TEXT("seen"), Place, Str(A, TEXT("occurrence")));
		return Known_ && Known_->HasField(Str(A, TEXT("occurrence")));
	}

	/** Who may collect a reward for each member: the group as it is when the milestone is reached. A level that says nothing
	 * follows its tree. */
	TSharedPtr<FJsonObject> Roster(const FTrack& T, const FRow& Level)
	{
		if (Level.HasField(TEXT("to")) ? Str(Level, TEXT("to")) != TEXT("each") : !T.ForEach()) return nullptr;
		auto Names = MakeShared<FRow>();
		for (const FString& Name : T.Members()) Names->SetBoolField(Name, true);
		if (Names->Values.IsEmpty() && !T.ForEach()) Names->SetBoolField(T.Owner(), true);
		return Names;
	}

	/** One number of a meter. A holder that has not earned anything yet has what everybody begins with. */
	static int64 Reading(const FRow& Def, const FRow& Meter, const FString& Name)
	{
		if (!Meter.HasField(TEXT("current"))) return Int(Def, TEXT("start"));
		return Int(Meter, Name, Name == TEXT("total") ? Int(Meter, TEXT("peak")) : 0);
	}
	static int64 ValueOf(const FRow& Def, const FRow& Meter) { return Reading(Def, Meter, Str(Def, TEXT("basis"), TEXT("peak"))); }
	/** Every threshold that the value has passed and that was never awarded, in order. */
	bool Cross(const FTrack& T, const FString& Metric, const FRow& Def, const FString& Place, const FString& Season, bool bSilent)
	{
		auto& C = T.C;
		const auto Before = Clone(*Find(C, TEXT("meters"), Place));
		if (!Before->HasField(TEXT("current"))) return true;
		const int64 Value = ValueOf(Def, *Before);
		const auto* Pending = Obj(*Before, TEXT("pending"));
		const auto* Settled = Obj(*Before, TEXT("settled"));
		auto Reach = [&](int64 At, const FRow& Level, int64 Laps = 0)
		{
			const auto Names = Roster(T, Level);
			if (Names && Names->Values.IsEmpty()) { FollowGroup(T); return; }
			auto& Row = Edit(C, TEXT("meters"), Place);
			// An edition with shorter laps can reach a place where an older one still waits. Both are owed.
			if (const auto* Open = Laps ? Obj(Row, TEXT("pending")) : nullptr) while (Open->HasField(LexToString(At))) ++At;
			const FString Key = LexToString(At);
			if (bSilent) { Ensure(Row, TEXT("settled")).SetStringField(Key, TEXT("start")); return; }
			auto Claim = MakeShared<FRow>();
			Claim->SetNumberField(TEXT("at"), At);
			if (auto Actions = Level.TryGetField(TEXT("actions"))) Claim->SetField(TEXT("actions"), Actions);
			if (Names) Claim->SetObjectField(TEXT("roster"), Names.ToSharedRef());
			// Laps are counted in the meter, so nobody has to remember each of them.
			if (Laps) Claim->SetBoolField(TEXT("lap"), true);
			if (Laps > 1) Claim->SetNumberField(TEXT("count"), Laps);
			Ensure(Row, TEXT("pending")).SetObjectField(Key, Claim);
			FRow E;
			if (Laps > 1) E.SetNumberField(TEXT("count"), Laps);
			E.SetStringField(TEXT("metric"), Metric);
			E.SetNumberField(TEXT("generation"), Int(T.Row(), TEXT("generation")));
			if (!Season.IsEmpty()) E.SetStringField(TEXT("season"), Season);
			Notify(T, TEXT("milestone_reached"), Metric, At, &E);
		};
		int64 Last = 0;
		for (const auto& V : Arr(Def, TEXT("levels")))
		{
			const auto& Level = *V->AsObject();
			Last = Int(Level, TEXT("at"));
			const FString Key = LexToString(Last);
			if (Last <= Value && !(Pending && Pending->HasField(Key)) && !(Settled && Settled->HasField(Key))) Reach(Last, Level);
		}
		if (const auto* Repeat = Obj(Def, TEXT("repeat")); Repeat && Value > Last)
		{
			const int64 Every = Int(*Repeat, TEXT("every"));
			const int64 Laps = FMath::Min((Value - Last) / Every, Int(*Repeat, TEXT("times"), LastExact)), Had = Int(*Before, TEXT("laps"));
			if (const auto Names = Roster(T, *Repeat); Laps > Had && (!Names || Names->Values.Num()))
			{
				Edit(C, TEXT("meters"), Place).SetNumberField(TEXT("laps"), Laps);
				// A long way at once is one claim that counts, under the last lap. A veteran may get an endless ladder late.
				if (bSilent) {}
				else if (Laps - Had > 64) Reach(Last + Laps * Every, *Repeat, Laps - Had);
				else for (int64 Lap = Had + 1; Lap <= Laps; ++Lap) Reach(Last + Lap * Every, *Repeat, 1);
			}
		}
		return C.Error.IsEmpty();
	}

	bool CatchUp(const FTrack& T)
	{
		const FString Season = Str(T.Row(), TEXT("season"));
		const auto* Defs = Obj(T.Terms(), TEXT("metrics"));
		if (Defs) for (const FString& Metric : SortedKeys(*Defs))
		{
			const FString Place = Season.IsEmpty() ? T.Under(Metric) : T.Under(Season) + TEXT("/") + Metric;
			if (Find(T.C, TEXT("meters"), Place) && !Cross(T, Metric, *Obj(*Defs, Metric), Place, Season)) return false;
		}
		Rouse(T);
		return true;
	}
	void Rouse(const FTrack& T)
	{
		auto& C = T.C;
		for (const TCHAR* Family : {TEXT("meters"),TEXT("collections")})
			for (const FString& Place : Keys(C, Family, T.Under({})))
			{
				int32 Slash = INDEX_NONE;
				Place.FindLastChar(TEXT('/'), Slash);
				const auto* Def = T.Part(FCString::Strcmp(Family, TEXT("meters")) ? Family : TEXT("metrics"), Place.Mid(Slash + 1));
				const auto* Open = Def && Bool(*Def, TEXT("auto")) ? Obj(*Find(C, Family, Place), TEXT("pending")) : nullptr;
				if (!Open) continue;
				TArray<FString> Fresh;
				for (const auto& Pair : Open->Values)
					if (const auto& Claim = *Pair.Value->AsObject(); !Claim.HasField(TEXT("due")) && !Claim.HasField(TEXT("tries")) && !Bool(Claim, TEXT("elsewhere"))) Fresh.Add(FString(*Pair.Key));
				for (const FString& Key : Fresh) Ensure(Ensure(Edit(C, Family, Place), TEXT("pending")), Key).SetNumberField(TEXT("due"), C.Now);
				if (Fresh.Num()) WakeBy(T, C.Now);
			}
	}

	/** The first change writes down what a holder begins with. That was not earned, so its thresholds give nothing. */
	static bool OpenMeter(const FTrack& T, const FString& Metric, const FRow& Def, const FString& Place, const FString& Season)
	{
		const auto* Row = Find(T.C, TEXT("meters"), Place);
		if (Row && Row->HasField(TEXT("current"))) return true;
		auto& Fresh = Edit(T.C, TEXT("meters"), Place);
		const int64 Start = Int(Def, TEXT("start"));
		for (const TCHAR* Field : {TEXT("current"),TEXT("peak"),TEXT("total")}) Fresh.SetNumberField(Field, Start);
		return !Start || Cross(T, Metric, Def, Place, Season, true);
	}

	/** Present value and the way to the next threshold. */
	static void Describe(const FRow& Def, const FRow* Meter, FRow& Out)
	{
		static const FRow None;
		const auto& Row = Meter ? *Meter : None;
		const int64 Value = ValueOf(Def, Row);
		for (const TCHAR* Field : {TEXT("current"),TEXT("peak"),TEXT("total")}) Out.SetNumberField(Field, Reading(Def, Row, Field));
		if (Bool(Def, TEXT("spendable"))) Out.SetNumberField(TEXT("available"), Int(Out, TEXT("total")) - Int(Row, TEXT("spent")));
		int64 Level = 0, From = 0, Next = -1;
		for (const auto& V : Arr(Def, TEXT("levels")))
		{
			const int64 At = Int(*V->AsObject(), TEXT("at"));
			if (At <= Value) { ++Level; From = At; }
			else { Next = At; break; }
		}
		if (const auto* Repeat = Obj(Def, TEXT("repeat")); Repeat && Next < 0)
		{
			const int64 Every = Int(*Repeat, TEXT("every")), Laps = (Value - From) / Every;
			if (Laps < Int(*Repeat, TEXT("times"), LastExact)) { Next = From + (Laps + 1) * Every; From += Laps * Every; }
			Level += FMath::Min(Laps, Int(*Repeat, TEXT("times"), LastExact));
		}
		Out.SetNumberField(TEXT("level"), Level);
		if (Next >= 0)
		{
			Out.SetNumberField(TEXT("next_at"), Next);
			Out.SetNumberField(TEXT("into"), Value - From);
			Out.SetNumberField(TEXT("needed"), Next - From);
		}
		Out.SetNumberField(TEXT("pending"), CountClaims(&Row));
	}

	bool Award(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Metric = Str(A, TEXT("metric"));
		const auto* Def = T.Part(TEXT("metrics"), Metric);
		const int64 Gain = Int(A, TEXT("amount"));
		if (!Def || !Gain || (!A.HasField(TEXT("cursor")) && !Id(Str(A, TEXT("occurrence"))))) return C.Fail(TEXT("invalid_progress"));
		FString Season = Str(T.Row(), TEXT("season"));
		if (!Season.IsEmpty())
		{
			if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
			const FString Named = Str(A, TEXT("season"));
			// Input for the window that has just closed is refused, or counts in the present one, as that window declared. What
			// was counted before it closed stays known until this one closes too.
			const auto* Old = Named != Season && Id(Named) && Str(*Find(C, TEXT("seasons"), T.Under(Season)), TEXT("before")) == Named ? Find(C, TEXT("seasons"), T.Under(Named)) : nullptr;
			const bool bLate = Old && Str(*Old, TEXT("late")) == TEXT("next");
			if (Named != Season && !bLate) return C.Fail(TEXT("season_closed"));
			if (bLate && Counted(T, A, T.Under(Named) + TEXT("/") + Metric)) return C.Fail(TEXT("already_credited"));
			auto& Window = Edit(C, TEXT("seasons"), T.Under(Season));
			const int64 At = Int(A, TEXT("occurred_at"), -1);
			if (At > C.Now || (!bLate && (At < Int(Window, TEXT("starts_at")) || At > Int(Window, TEXT("ends_at"))))) return C.Fail(TEXT("outside_season"));
			const int64 Sequence = Int(A, TEXT("sequence"));
			if (Sequence != Int(Window, TEXT("through")) + 1) return C.Fail(TEXT("season_gap"));
			Window.SetNumberField(TEXT("through"), Sequence);
		}
		else if (A.HasField(TEXT("season"))) return C.Fail(TEXT("unknown_season"));
		const FString Place = Season.IsEmpty() ? T.Under(Metric) : T.Under(Season) + TEXT("/") + Metric;
		if (!OpenMeter(T, Metric, *Def, Place, Season)) return false;
		auto& Meter = Edit(C, TEXT("meters"), Place);
		if (!Once(T, A, Place, Meter)) return false;
		const int64 Before = Int(Meter, TEXT("current")), Cap = Int(*Def, TEXT("cap"), LastExact);
		int64 Now = Gain > 0 && Before > LastExact - Gain ? LastExact + 1 : Before + Gain;
		int64 Lost = 0;
		if (Now > Cap && Str(*Def, TEXT("overflow")) == TEXT("clamp")) { Lost = Now - FMath::Max(Cap, Before); Now = FMath::Max(Cap, Before); }
		if (Now < 0 || Now > Cap) return C.Fail(TEXT("meter_range"));
		const int64 Peak = Int(Meter, TEXT("peak"));
		Meter.SetNumberField(TEXT("total"), FMath::Min(LastExact, Int(Meter, TEXT("total"), Peak) + FMath::Max<int64>(0, Now - Before)));
		Meter.SetNumberField(TEXT("current"), Now);
		Meter.SetNumberField(TEXT("peak"), FMath::Max(Peak, Now));
		if (!Cross(T, Metric, *Def, Place, Season)) return false;
		Rouse(T);
		C.Output = MakeShared<FRow>();
		Describe(*Def, Find(C, TEXT("meters"), Place), *C.Output);
		if (Lost) C.Output->SetNumberField(TEXT("lost"), Lost);
		return true;
	}

	/** Pay out of what was earned in all. The peak and the milestones stay. */
	static bool SpendProgress(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Metric = Str(A, TEXT("metric")), Season = Str(T.Row(), TEXT("season"));
		const auto* Def = T.Part(TEXT("metrics"), Metric);
		const int64 Price = Positive(A, TEXT("amount"), 0, LastExact);
		// What was left in a window that has closed is not in the present one.
		if (A.HasField(TEXT("season")) && Str(A, TEXT("season")) != Season) return C.Fail(Season.IsEmpty() ? TEXT("unknown_season") : TEXT("season_closed"));
		const FString Place = Season.IsEmpty() ? T.Under(Metric) : T.Under(Season) + TEXT("/") + Metric;
		if (!Def || !Bool(*Def, TEXT("spendable")) || !Price) return C.Fail(TEXT("invalid_progress"));
		if (!OpenMeter(T, Metric, *Def, Place, Season)) return false;
		const auto& Meter = *Find(C, TEXT("meters"), Place);
		const int64 Spent = Int(Meter, TEXT("spent"));
		if (Reading(*Def, Meter, TEXT("total")) - Spent < Price) return C.Fail(TEXT("insufficient"));
		Edit(C, TEXT("meters"), Place).SetNumberField(TEXT("spent"), Spent + Price);
		Notify(T, TEXT("progress_spent"), Metric, Price);
		C.Output = MakeShared<FRow>();
		Describe(*Def, Find(C, TEXT("meters"), Place), *C.Output);
		return C.Error.IsEmpty();
	}

	/** The threshold or the set of a claim in today's terms, or null. */
	static const FRow* LevelOf(const FRow& Def, const FString& Claim)
	{
		FString Name = Claim, Generation;
		if (Name.RemoveFromStart(TEXT("set/"), ESearchCase::CaseSensitive))
		{
			const auto* Sets = Obj(Def, TEXT("sets"));
			return Sets ? Obj(*Sets, Name) : nullptr;
		}
		Claim.Split(TEXT("g"), &Name, &Generation, ESearchCase::CaseSensitive);
		const int64 At = Name.IsNumeric() ? FCString::Atoi64(*Name) : 0;
		int64 Last = 0;
		for (const TCHAR* Field : {TEXT("levels"),TEXT("thresholds")})
			for (const auto& V : Arr(Def, Field))
			{
				Last = Int(*V->AsObject(), TEXT("at"));
				if (Last == At) return V->AsObject().Get();
			}
		const auto* Repeat = Obj(Def, TEXT("repeat"));
		return Repeat && At > Last && (At - Last) % FMath::Max<int64>(1, Int(*Repeat, TEXT("every"), 1)) == 0 ? Repeat : nullptr;
	}
	TSharedRef<FJsonObject> OpenClaims(const FRow& Pending)
	{
		auto Names = MakeShared<FRow>();
		for (const auto& Pair : Pending.Values)
		{
			auto Claim = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("roster"),TEXT("count")}) if (auto V = Pair.Value->AsObject()->TryGetField(Field)) Claim->SetField(Field, V);
			Names->SetObjectField(Pair.Key, Claim);
		}
		return Names;
	}
	void UniteClaims(const FTrack& T, FRow& Row, const FRow& Other, const FRow* Def, const FRow* Before)
	{
		if (const auto* Settled = Obj(Other, TEXT("settled"))) for (const auto& Pair : Settled->Values) Ensure(Row, TEXT("settled")).SetField(Pair.Key, Pair.Value);
		if (const auto* Open = Obj(Other, TEXT("pending")))
			for (const FString& Key : SortedKeys(*Open))
			{
				const auto* Here = Obj(Row, TEXT("pending"));
				const auto* Mine = Here ? Obj(*Here, Key) : nullptr;
				if (!Mine && Before) Mine = Obj(*Before, Key);
				const auto* Level = Mine || !Def ? nullptr : LevelOf(*Def, Key);
				auto Claim = Mine ? Clone(*Mine) : MakeShared<FRow>();
				if (Level)
				{
					if (!Key.StartsWith(TEXT("set/"))) Claim->SetNumberField(TEXT("at"), FCString::Atoi64(*Key));
					if (Level->HasField(TEXT("every"))) Claim->SetBoolField(TEXT("lap"), true);
					if (auto Actions = Level->TryGetField(TEXT("actions"))) Claim->SetField(TEXT("actions"), Actions);
					if (const auto Members = Roster(T, *Level)) Claim->SetObjectField(TEXT("roster"), Members);
				}
				const auto* Theirs = Obj(*Open, Key) ? Obj(*Obj(*Open, Key), TEXT("roster")) : nullptr;
				const auto* Ours = Obj(*Claim, TEXT("roster"));
				if (Theirs && Ours)
				{
					auto Left = MakeShared<FRow>();
					for (const auto& Member : Ours->Values) if (const auto Right = Theirs->TryGetField(Member.Key)) Left->SetField(Member.Key, Right->Type == EJson::Number ? Right : Member.Value);
					if (Left->Values.Num()) Claim->SetObjectField(TEXT("roster"), Left);
					else Level = nullptr;
				}
				// Laps that were collected in the other copy are gone here too.
				const int64 Laps = Obj(*Open, Key) ? Int(*Obj(*Open, Key), TEXT("count"), 1) : 1;
				if (Bool(*Claim, TEXT("lap"))) Claim->SetNumberField(TEXT("count"), FMath::Clamp<int64>(Laps, 1, Mine ? FMath::Max<int64>(1, Int(*Mine, TEXT("count"), 1)) : LastExact));
				if (!Mine && !Level)
				{
					Claim = MakeShared<FRow>();
					Claim->SetBoolField(TEXT("elsewhere"), true);
					if (Theirs) Claim->SetObjectField(TEXT("roster"), Clone(*Theirs));
				}
				Ensure(Row, TEXT("pending")).SetObjectField(Key, Claim);
			}
		const auto* Done = Obj(Row, TEXT("settled"));
		if (!Done || !Obj(Row, TEXT("pending"))) return;
		auto& Open = Ensure(Row, TEXT("pending"));
		for (const auto& Pair : Done->Values) Open.RemoveField(Pair.Key);
	}
	int32 CountClaims(const FRow* Row)
	{
		int32 Count = 0;
		if (const auto* Pending = Row ? Obj(*Row, TEXT("pending")) : nullptr)
			for (const auto& Pair : Pending->Values) if (!Bool(*Pair.Value->AsObject(), TEXT("elsewhere"))) Count += int32(FMath::Clamp<int64>(Int(*Pair.Value->AsObject(), TEXT("count"), 1), 1, MAX_int32 / 2));
		return Count;
	}

	/** A claim of an earlier generation, such as "5g2". A set has any name, so "set/" comes before it. */
	static bool IsFormer(const FString& Key) { return !Key.StartsWith(TEXT("set/")) && Key.Contains(TEXT("g")); }

	/** Take one pending reward. With a roster every member has an own right that nobody else can use. */
	bool TakeClaim(const FTrack& T, const TCHAR* Family, const FString& Place, const FString& Key, const FRow& A, FClaim& Claim, const FString& Member)
	{
		auto& C = T.C;
		const auto* Row = Find(C, Family, Place);
		const auto* Pending = Row ? Obj(*Row, TEXT("pending")) : nullptr;
		const auto* Found = Pending ? Obj(*Pending, Key) : nullptr;
		if (!Found || Bool(*Found, TEXT("elsewhere"))) return C.Fail(TEXT("no_claim"));
		Claim.Row = Clone(*Found);
		const auto* Names = Obj(*Claim.Row, TEXT("roster"));
		// A reward for all of them belongs to the holder, one for each to the member who collects it.
		Claim.Recipient = !Names ? T.Owner() : Member.IsEmpty() ? C.Issuer : Member;
		if (A.HasField(TEXT("recipient")))
		{
			if (Restricted(C) || !Id(Str(A, TEXT("recipient")))) return C.Fail(TEXT("host_only"));
			Claim.Recipient = Str(A, TEXT("recipient"));
		}
		if (Names && !Names->HasField(Claim.Recipient)) return C.Fail(TEXT("no_claim"));
		const int64 All = FMath::Max<int64>(1, Int(*Claim.Row, TEXT("count"), 1)), Mine = Names ? FMath::Max<int64>(1, Int(*Names, Claim.Recipient, All)) : All;
		// A long row of laps is paid in parts that one plan can carry.
		Claim.Times = FMath::Clamp<int64>(64 / FMath::Max(1, Arr(*Claim.Row, TEXT("actions")).Num()), 1, Mine);
		Claim.Left = Mine - Claim.Times;
		auto& Edited = Edit(C, Family, Place);
		auto& Open = Ensure(Edited, TEXT("pending"));
		bool bDone = !Claim.Left;
		if (Names)
		{
			auto& Rights = Ensure(Ensure(Open, Key), TEXT("roster"));
			if (Claim.Left) Rights.SetNumberField(Claim.Recipient, Claim.Left);
			else Rights.RemoveField(Claim.Recipient);
			bDone = Rights.Values.IsEmpty();
		}
		else if (Claim.Left) Ensure(Open, Key).SetNumberField(TEXT("count"), Claim.Left);
		if (!bDone) return true;
		Open.RemoveField(Key);
		// A level is given once. Laps are counted, and an earlier generation does not come again.
		if (!IsFormer(Key) && !Bool(*Claim.Row, TEXT("lap"))) Ensure(Edited, TEXT("settled")).SetStringField(Key, C.Request);
		return true;
	}
	bool Collect(const FTrack& T, const TCHAR* Family, const FString& Place, const FString& Key, const FRow& A, int64& Left, const FString& Member)
	{
		// The place says of which meter and window, or of which guide. The key is a threshold, "5g2" one of an earlier
		// generation, and "set/night" a set.
		const bool bMeter = !FCString::Strcmp(Family, TEXT("meters"));
		FString Name = Place.Mid(T.Key.Len() + 1), Season, Set, Mark = Key, Life;
		if (int32 Slash = INDEX_NONE; bMeter && Name.FindChar(TEXT('/'), Slash)) { Season = Name.Left(Slash); Name.MidInline(Slash + 1); }
		if (Mark.RemoveFromStart(TEXT("set/"), ESearchCase::CaseSensitive)) Set = Mark;
		else Key.Split(TEXT("g"), &Mark, &Life, ESearchCase::CaseSensitive);
		const int64 At = Set.IsEmpty() ? FCString::Atoi64(*Mark) : 0;
		const FString Subject = Set.IsEmpty() ? Name : Set;
		// The reward names its draws, so a refused one draws the same when it is tried again.
		const FString Draws = bMeter ? FString::Printf(TEXT("%s|%s|%lld"), *Season, *Name, Life.IsEmpty() ? Int(T.Row(), TEXT("generation")) : FCString::Atoi64(*Life)) : Name + TEXT("|") + Set;
		FClaim Claim;
		if (!TakeClaim(T, Family, Place, Key, A, Claim, Member)) return false;
		// Each lap of a long row draws for itself.
		for (int64 Lap = Claim.Left + Claim.Times; Lap > Claim.Left; --Lap)
			if (!Perform(T, *Claim.Row, TEXT("actions"), Subject, At, Claim.Recipient, FString::Printf(TEXT("claim|%s|%lld|%lld"), *Draws, At, Lap))) return false;
		Left = Claim.Left;
		FRow E;
		E.SetStringField(bMeter ? TEXT("metric") : TEXT("collection"), Name);
		E.SetStringField(TEXT("recipient"), Claim.Recipient);
		if (!Season.IsEmpty()) E.SetStringField(TEXT("season"), Season);
		if (!Set.IsEmpty()) E.SetStringField(TEXT("set"), Set);
		if (Claim.Times > 1) E.SetNumberField(TEXT("count"), Claim.Times);
		Notify(T, TEXT("claim_settled"), Subject, At, &E);
		T.C.Output = MakeShared<FRow>();
		return T.C.Error.IsEmpty();
	}
	static FString ClaimKey(const FTrack& T, const FRow& A)
	{
		// Rewards of an earlier generation wait under their own number.
		const int64 Now = Int(T.Row(), TEXT("generation")), Generation = Int(A, TEXT("generation"), Now);
		return LexToString(Int(A, TEXT("at"))) + (Generation == Now ? FString() : TEXT("g") + LexToString(Generation));
	}
	/** The list of a reward for each was taken when it was earned. Whoever is on it collects, also after leaving the group. */
	static bool OnRoster(FESGContext& C, const FRow& A, FTrack& T)
	{
		const FString Name = Str(A, TEXT("track")), Of = Str(A, TEXT("of")), Book = Str(A, TEXT("collection")), Set = Str(A, TEXT("set"));
		if (!Id(Name) || !OptionalIds(A, {TEXT("of"),TEXT("metric"),TEXT("season"),TEXT("collection"),TEXT("set")})) return false;
		for (const FString& Key : {KeyOf(Name, Of.IsEmpty() ? C.Issuer : Of), Name})
		{
			if (!T.Load(Key) || (!Of.IsEmpty() && T.Owner() != Of)) continue;
			const FString Season = Str(A, TEXT("season")), Metric = Str(A, TEXT("metric"));
			const auto* Row = !Book.IsEmpty() ? Find(C, TEXT("collections"), T.Under(Book)) : Find(C, TEXT("meters"), Season.IsEmpty() ? T.Under(Metric) : T.Under(Season) + TEXT("/") + Metric);
			const auto* Pending = Row ? Obj(*Row, TEXT("pending")) : nullptr;
			const auto* Claim = Pending ? Obj(*Pending, Book.IsEmpty() ? ClaimKey(T, A) : Set.IsEmpty() ? LexToString(Int(A, TEXT("at"))) : TEXT("set/") + Set) : nullptr;
			const auto* Names = Claim ? Obj(*Claim, TEXT("roster")) : nullptr;
			if (Names && Names->HasField(C.Issuer)) return true;
		}
		return false;
	}
	bool ClaimMilestone(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Metric = Str(A, TEXT("metric")), Season = Str(A, TEXT("season"));
		if (T.Row().HasField(TEXT("season")) || A.HasField(TEXT("season")))
			if (!Id(Season) || !Find(C, TEXT("seasons"), T.Under(Season))) return C.Fail(TEXT("unknown_season"));
		const FString Place = Season.IsEmpty() ? T.Under(Metric) : T.Under(Season) + TEXT("/") + Metric;
		if (!Find(C, TEXT("meters"), Place)) return C.Fail(T.Part(TEXT("metrics"), Metric) ? TEXT("no_claim") : TEXT("unknown_metric"));
		int64 Left = 0;
		if (!Collect(T, TEXT("meters"), Place, ClaimKey(T, A), A, Left)) return false;
		if (Left) C.Output->SetNumberField(TEXT("left"), Left);
		return true;
	}

	// ---- Seasons

	/** The host supplies a contiguous stream of qualifying occurrences for the track. Closing a window leaves its
	 * frozen payout terms with the original owner. */
	bool StartSeason(const FTrack& T, const FRow* Spec, int64 First)
	{
		auto& C = T.C;
		if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
		const FString Name = Spec ? Str(*Spec, TEXT("id")) : FString(), Late = Spec ? Str(*Spec, TEXT("late"), TEXT("reject")) : FString();
		if (!Spec || !Id(Name) || (Late != TEXT("reject") && Late != TEXT("next")) || Int(*Spec, TEXT("ends_at"), -1) < First || !Known(*Spec, {TEXT("id"),TEXT("ends_at"),TEXT("late")}) || !OptionalIds(*Spec, {TEXT("late")})) return C.Fail(TEXT("invalid_season"));
		if (Find(C, TEXT("seasons"), T.Under(Name))) return C.Fail(TEXT("season_reused"));
		auto& Window = Edit(C, TEXT("seasons"), T.Under(Name));
		Window.SetNumberField(TEXT("starts_at"), First);
		Window.SetNumberField(TEXT("ends_at"), Int(*Spec, TEXT("ends_at")));
		Window.SetStringField(TEXT("late"), Late);
		T.Change().SetStringField(TEXT("season"), Name);
		return true;
	}
	static bool Season(const FTrack& T, const FRow& A, bool bClose)
	{
		auto& C = T.C;
		const FString Now = Str(T.Row(), TEXT("season")), Name = Str(A, TEXT("season"), Now), Metric = Str(A, TEXT("metric"));
		C.Output = MakeShared<FRow>();
		const auto* Window = Id(Name) ? Find(C, TEXT("seasons"), T.Under(Name)) : nullptr;
		if (!Window && (bClose || !Name.IsEmpty() || Metric.IsEmpty())) return C.Fail(TEXT("unknown_season"));
		if (bClose)
		{
			const int64 End_ = Int(*Window, TEXT("ends_at")), Through = Int(*Window, TEXT("through"));
			if (Name != Now) return C.Fail(TEXT("season_closed"));
			if (C.Now <= End_) return C.Fail(TEXT("season_active"));
			if (Int(A, TEXT("through"), -1) != Through) return C.Fail(TEXT("season_gap"));
			if (!StartSeason(T, Obj(A, TEXT("next")), End_ + 1)) return false;
			auto& Closed = Edit(C, TEXT("seasons"), T.Under(Name));
			Closed.SetBoolField(TEXT("closed"), true);
			Closed.SetNumberField(TEXT("closed_at"), C.Now);
			// Nothing more can count here. Only copies of late events could come again, until the next window is over too.
			const FString Former = Str(Closed, TEXT("before"));
			for (const FString& Over : {Former, Str(Closed, TEXT("late")) == TEXT("next") ? FString() : Name})
				if (!Over.IsEmpty()) for (const FString& Key : Keys(C, TEXT("seen"), T.Under(Over) + TEXT("/"))) Drop(C, TEXT("seen"), Key);
			Edit(C, TEXT("seasons"), T.Under(Str(T.Row(), TEXT("season")))).SetStringField(TEXT("before"), Name);
			FRow E;
			E.SetStringField(TEXT("season"), Name);
			Notify(T, TEXT("season_closed"), Name, Through, &E);
			C.Output->SetStringField(TEXT("next"), Str(T.Row(), TEXT("season")));
			Window = Find(C, TEXT("seasons"), T.Under(Name));
		}
		if (Window)
		{
			C.Output->SetStringField(TEXT("season"), Name);
			C.Output->SetBoolField(TEXT("closed"), Bool(*Window, TEXT("closed")));
			for (const TCHAR* Field : {TEXT("starts_at"),TEXT("ends_at"),TEXT("through")}) C.Output->SetNumberField(Field, Int(*Window, Field));
		}
		if (!A.HasField(TEXT("metric"))) return true;
		const auto* Def = T.Part(TEXT("metrics"), Metric);
		if (!Def) return C.Fail(TEXT("unknown_metric"));
		Describe(*Def, Find(C, TEXT("meters"), Window ? T.Under(Name) + TEXT("/") + Metric : T.Under(Metric)), *C.Output);
		return true;
	}
	/** One number of a meter for a condition. */
	static bool ReadMeter(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Read = Str(A, TEXT("basis"), TEXT("current"));
		if (!Season(T, A, false)) return false;
		if (!A.HasField(TEXT("metric")) || !C.Output->HasField(Read)) return C.Fail(TEXT("unknown_metric"));
		C.Output->SetField(TEXT("value"), C.Output->TryGetField(Read));
		return true;
	}

	int32 OpenOrders(const FTrack& T)
	{
		int32 Count = 0;
		for (const FString& Key : Keys(T.C, TEXT("orders"), T.Under({}))) Count += Str(*Find(T.C, TEXT("orders"), Key), TEXT("state")) != TEXT("closed");
		return Count;
	}

	// ---- Prestige

	static bool Prestige(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const int64 Generation = Int(T.Row(), TEXT("generation"));
		if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
		if (Generation >= MAX_int32 || Int(A, TEXT("generation"), -1) != Generation || !A.HasTypedField<EJson::Array>(TEXT("carry"))) return C.Fail(TEXT("invalid_prestige"));
		if (!IdList(A, TEXT("carry")) || !IdList(A, TEXT("carry_metrics"))) return C.Fail(TEXT("invalid_carry"));
		TSet<FString> Carry, Metrics;
		for (const auto& V : Arr(A, TEXT("carry"))) { if (!T.Node(V->AsString())) return C.Fail(TEXT("invalid_carry")); Carry.Add(V->AsString()); }
		for (const auto& V : Arr(A, TEXT("carry_metrics"))) { if (!T.Part(TEXT("metrics"), V->AsString())) return C.Fail(TEXT("invalid_carry")); Metrics.Add(V->AsString()); }
		// A paid job, an open order or an unresolved conversion must receive an explicit outcome first.
		if (Keys(C, TEXT("jobs"), T.Under({})).Num()) return C.Fail(TEXT("pending_research"));
		if (OpenOrders(T)) return C.Fail(TEXT("pending_order"));
		const auto Before = Read(T);
		const auto Lost = Strandings(T, Before);
		TArray<FString> Nodes;
		bool bPending = false;
		EachHeld(T, [&](const FString& Node, const FRow& Row)
		{
			Nodes.Add(Node);
			if (const auto* Grants = Obj(Row, TEXT("granted"))) for (const auto& Pair : Grants->Values) bPending |= Bool(*Pair.Value->AsObject(), TEXT("pending"));
		});
		if (bPending) return C.Fail(TEXT("pending_conversion"));
		Nodes.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		FPurse Paid;
		FList Records;
		for (const FString& Node : Nodes)
		{
			if (Carry.Contains(Node)) continue;
			if (Before.Purchased.FindRef(Node) && Bool(*T.Node(Node), TEXT("protected"))) return C.Fail(TEXT("protected_rank"));
			if (!Retire(T, Node, MAX_int32, Paid, Records, &Paid)) return false;
			const auto* Row = Held(T, Node);
			if (const auto* Grants = Row ? Obj(*Row, TEXT("granted")) : nullptr)
				for (const FString& Source : SortedKeys(*Grants))
				{
					Ensure(Hold(T, Node), TEXT("granted")).RemoveField(Source);
					End(T, Source, TEXT("prestige"));
				}
			Trim(T, Node);
		}
		const int64 Retired = Paid.Shown(T);
		if (Int(A, TEXT("retire_paid"), -1) != Retired) return C.Fail(TEXT("quote_stale"));
		const auto Now = Read(T);
		// Where such ranks rest, a carried one may rest as well.
		if (!Suspends(T))
			for (const FString& Node : Strandings(T, Now))
				if (!Lost.Contains(Node) && Now.Purchased.FindRef(Node)) { C.Where = TEXT("nodes.") + Node; return C.Fail(TEXT("stranded_rank")); }
		// Experience begins again unless it is carried. What was earned and not collected keeps waiting.
		const FString Season_ = Str(T.Row(), TEXT("season"));
		if (const auto* Defs = Obj(T.Terms(), TEXT("metrics")))
			for (const FString& Metric : SortedKeys(*Defs))
			{
				const FString Place = Season_.IsEmpty() ? T.Under(Metric) : T.Under(Season_) + TEXT("/") + Metric;
				const auto* Meter = Find(C, TEXT("meters"), Place);
				if (!Meter || Metrics.Contains(Metric)) continue;
				auto Fresh = MakeShared<FRow>();
				if (const auto* Pending = Obj(*Meter, TEXT("pending")))
					for (const auto& Pair : Pending->Values)
						Ensure(*Fresh, TEXT("pending")).SetField(IsFormer(FString(*Pair.Key)) ? FString(*Pair.Key) : FString(*Pair.Key) + TEXT("g") + LexToString(Generation), Pair.Value);
				// What has been credited once is not credited again in the next life.
				for (const TCHAR* Field : {TEXT("cursors"),TEXT("turns"),TEXT("credited")}) if (auto V = Meter->TryGetField(Field)) Fresh->SetField(Field, V);
				Put(C, TEXT("meters"), Place, Fresh);
			}
		T.Change().SetNumberField(TEXT("generation"), Generation + 1);
		Remember(T, TEXT("prestige"), Records);
		if (!Settle(T, Before, TEXT("prestige"))) return false;
		Notify(T, TEXT("track_prestiged"), T.Name(), Generation + 1);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("retired_paid"), Retired);
		return C.Error.IsEmpty();
	}

	// ---- Research

	static void ResearchEvent(const FTrack& T, const TCHAR* Event, const FString& Source, const FRow& Job, const FString& Reason = {})
	{
		FRow E;
		E.SetStringField(TEXT("node"), Str(Job, TEXT("node")));
		if (Job.HasField(TEXT("due"))) E.SetNumberField(TEXT("due"), Int(Job, TEXT("due")));
		if (!Reason.IsEmpty()) E.SetStringField(TEXT("reason"), Reason);
		Notify(T, Event, Source, Int(Job, TEXT("cost")), &E);
	}
	static bool CompleteJob(const FTrack& T, const FString& Source, const FRow& Terms)
	{
		auto& C = T.C;
		const auto Job = Clone(*Find(C, TEXT("jobs"), T.Under(Source)));
		// The source leaves the job and becomes the grant. Nobody else can take the name in between.
		Drop(C, TEXT("jobs"), T.Under(Source));
		auto Gift = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("at_cap"),TEXT("refund_policy"),TEXT("instead")}) if (auto V = Terms.TryGetField(Field)) Gift->SetField(Field, V);
		Gift->SetStringField(TEXT("source"), Source);
		Gift->SetStringField(TEXT("node"), Str(*Job, TEXT("node")));
		if (!Grant(T, *Gift, false)) return false;
		const auto Told = C.Output;
		ResearchEvent(T, TEXT("research_finished"), Source, *Job);
		C.Output = Told;
		return C.Error.IsEmpty();
	}
	/** Why finishing would be refused now, or nothing. */
	static FString Hindrance(const FTrack& T, const FString& Source)
	{
		FESGContext Trial;
		Trial.Root = Share(*T.C.Root);
		Trial.Issuer = T.C.Issuer;
		Trial.Scope = T.C.Scope;
		Trial.Now = T.C.Now;
		Trial.Module = TEXT("progression");
		FTrack Copy(Trial);
		Copy.Load(T.Key);
		return CompleteJob(Copy, Source, FRow()) ? FString() : Trial.Error;
	}
	enum class EWork : uint8 { Start, Complete, Cancel, Pause, Resume, Rush };
	static bool Research(const FTrack& T, const FRow& A, EWork What)
	{
		auto& C = T.C;
		const FString Source = Str(A, TEXT("source")), Node = Str(A, TEXT("node"));
		if (!Id(Source)) return C.Fail(TEXT("invalid_source"));
		if (What == EWork::Start)
		{
			const auto* Def = T.Node(Node);
			const int64 Cost = Int(A, TEXT("cost"), A.HasField(TEXT("cost")) ? -1 : 0), Duration = Positive(A, TEXT("duration"), 0, LastExact);
			const FString Terms = Str(A, TEXT("cancel"), TEXT("refund"));
			if (Cost < 0 || !Duration || Duration > LastExact - C.Now || !Def || SourceOf(T, Source) || Find(C, TEXT("jobs"), T.Under(Source)) || !OptionalFields(A, EJson::Boolean, {TEXT("auto"),TEXT("free")}) ||
				(Terms != TEXT("refund") && Terms != TEXT("forfeit"))) return C.Fail(TEXT("invalid_research"));
			// Whoever pays now must be able to receive the rank later.
			const auto Build = Read(T);
			int32 Running = 0;
			for (const FString& Key : Keys(C, TEXT("jobs"), T.Under({}))) Running += Str(*Find(C, TEXT("jobs"), Key), TEXT("node")) == Node;
			if (Build.Owned.FindRef(Node) + Running >= Int(*Def, TEXT("cap"), 1)) return C.Fail(TEXT("rank_cap"));
			for (const auto& V : Arr(*Def, TEXT("excludes"))) if (Build.Owned.FindRef(V->AsString())) return C.Fail(TEXT("rank_conflict"));
			FPlan Plan;
			if (!Compile(T, Build, {Node}, Plan)) return false;
			if (!Bool(A, TEXT("free"))) AskConditions(T, Plan);
			if (const TCHAR* Reason = Bool(A, TEXT("free")) ? nullptr : FWalk(Plan.Puzzle).Blocked(Plan.Index[Node])) { C.Where = Reason; return C.Fail(TEXT("rank_blocked")); }
			if (!Wallet(T, T.Currency(), -Cost)) return false;
			auto& Job = Edit(C, TEXT("jobs"), T.Under(Source));
			Job.SetStringField(TEXT("node"), Node);
			Job.SetNumberField(TEXT("cost"), Cost);
			Job.SetStringField(TEXT("currency"), T.Currency());
			Job.SetStringField(TEXT("payer"), T.Payer());
			Job.SetNumberField(TEXT("due"), C.Now + Duration);
			Job.SetStringField(TEXT("sponsor"), C.Issuer);
			if (Terms != TEXT("refund")) Job.SetStringField(TEXT("cancel"), Terms);
			if (Bool(A, TEXT("auto"))) Job.SetBoolField(TEXT("auto"), true);
			WakeBy(T, C.Now + Duration);
			ResearchEvent(T, TEXT("research_started"), Source, Job);
			C.Output = MakeShared<FRow>();
			C.Output->SetNumberField(TEXT("due"), C.Now + Duration);
			return C.Error.IsEmpty();
		}
		const auto* Known_ = Find(C, TEXT("jobs"), T.Under(Source));
		if (!Known_) return C.Fail(TEXT("research_unavailable"));
		const auto Job = Clone(*Known_);
		const int64 Due = Int(*Job, TEXT("due"), -1);
		const bool bPaused = Due < 0, bDue = !bPaused && C.Now >= Due;
		C.Output = MakeShared<FRow>();
		if (What == EWork::Complete) return bDue ? CompleteJob(T, Source, A) : C.Fail(TEXT("research_unavailable"));
		if (What == EWork::Cancel)
		{
			// Finished work belongs to the holder. Only when it cannot be delivered any more is the price still on the table.
			if (bDue && Hindrance(T, Source).IsEmpty()) return C.Fail(TEXT("research_unavailable"));
			const int64 Back = Str(*Job, TEXT("cancel")) == TEXT("forfeit") && !bDue ? 0 : Int(*Job, TEXT("cost"));
			Drop(C, TEXT("jobs"), T.Under(Source));
			if (Back && Bool(*Job, TEXT("foreign"))) return C.Fail(TEXT("foreign_payment"));
			if (!Wallet(T, Str(*Job, TEXT("currency"), T.Currency()), Back, Str(*Job, TEXT("payer")))) return false;
			ResearchEvent(T, TEXT("research_cancelled"), Source, *Job);
			C.Output = MakeShared<FRow>();
			C.Output->SetNumberField(TEXT("refund"), Back);
			return C.Error.IsEmpty();
		}
		if (bDue || bPaused != (What == EWork::Resume)) return C.Fail(TEXT("research_unavailable"));
		const int64 By = What == EWork::Rush ? Positive(A, TEXT("by"), 0, LastExact) : 0, Price = Int(A, TEXT("cost"), A.HasField(TEXT("cost")) ? -1 : 0);
		if (What == EWork::Rush && (!By || Price < 0)) return C.Fail(TEXT("invalid_research"));
		if (What == EWork::Rush && !Wallet(T, T.Currency(), -Price)) return false;
		auto& Row = Edit(C, TEXT("jobs"), T.Under(Source));
		if (What == EWork::Pause) { Row.SetNumberField(TEXT("left"), Due - C.Now); Row.RemoveField(TEXT("due")); }
		else
		{
			const int64 Next = What == EWork::Rush ? FMath::Max(C.Now, Due - By) : C.Now + Int(Row, TEXT("left"));
			Row.SetNumberField(TEXT("due"), Next);
			Row.RemoveField(TEXT("left"));
			WakeBy(T, Next);
			C.Output->SetNumberField(TEXT("due"), Next);
		}
		ResearchEvent(T, TEXT("research_changed"), Source, Row, What == EWork::Pause ? TEXT("paused") : What == EWork::Rush ? TEXT("rushed") : TEXT("resumed"));
		return C.Error.IsEmpty();
	}

	// ---- What happens by itself

	void WakeBy(FESGContext& C, int64 Due)
	{
		const auto* State = Obj(*C.Root, TEXT("progression"));
		if (!State || !State->HasField(TEXT("wake_at")) || Int(*State, TEXT("wake_at")) > Due) C.State(TEXT("progression")).SetNumberField(TEXT("wake_at"), Due);
	}
	void WakeBy(const FTrack& T, int64 Due)
	{
		if (!T.Row().HasField(TEXT("wake")) || Int(T.Row(), TEXT("wake")) > Due) T.Change().SetNumberField(TEXT("wake"), Due);
		WakeBy(T.C, Due);
	}
	int64 NextOf(const FTrack& T)
	{
		int64 Next = -1;
		auto Sooner = [&](int64 Due) { if (Due > 0 && (Next < 0 || Due < Next)) Next = Due; };
		EachHeld(T, [&](const FString&, const FRow& Row)
		{
			if (const auto* Grants = Obj(Row, TEXT("granted"))) for (const auto& Pair : Grants->Values) Sooner(Int(*Pair.Value->AsObject(), TEXT("until")));
		});
		for (const FString& Key : Keys(T.C, TEXT("jobs"), T.Under({})))
			if (const auto& Job = *Find(T.C, TEXT("jobs"), Key); !Job.HasField(TEXT("ready"))) Sooner(Int(Job, TEXT("due")));
		for (const TCHAR* Family : {TEXT("meters"),TEXT("collections")})
			for (const FString& Key : Keys(T.C, Family, T.Under({})))
				if (const auto* Open = Obj(*Find(T.C, Family, Key), TEXT("pending")))
					for (const auto& Pair : Open->Values) if (const auto& Claim = *Pair.Value->AsObject(); Claim.HasField(TEXT("due"))) Sooner(FMath::Max<int64>(1, Int(Claim, TEXT("due"))));
		return Next;
	}
	/** Pay the rewards that nobody has to collect, the lowest threshold first. Each is on its own: one that is refused, for
	 * example by a full bag, is tried again later, less and less often, and after a while it waits for progression_claim. */
	static bool PayDue(const FTrack& T, int32& Settled)
	{
		auto& C = T.C;
		// The steps of a reward can change everything here, so each row is looked up again.
		auto Pending = [&](const TCHAR* Family, const FString& Place)
		{
			const auto* Row = Find(C, Family, Place);
			return Row ? Obj(*Row, TEXT("pending")) : nullptr;
		};
		for (const TCHAR* Family : {TEXT("meters"),TEXT("collections")})
			for (const FString& Place : Keys(C, Family, T.Under({})))
			{
				const auto* Open = Pending(Family, Place);
				if (!Open) continue;
				struct FDue { int64 At; FString Key; TArray<FString> Members; };
				TArray<FDue> Due;
				for (const auto& Pair : Open->Values)
				{
					const auto& Claim = *Pair.Value->AsObject();
					if (!Claim.HasField(TEXT("due")) || Int(Claim, TEXT("due")) > C.Now) continue;
					const auto* Names = Obj(Claim, TEXT("roster"));
					Due.Add({Int(Claim, TEXT("at")),FString(*Pair.Key),Names ? SortedKeys(*Names) : TArray<FString>{FString()}});
				}
				Due.Sort([](const FDue& L, const FDue& R) { return L.At == R.At ? L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0 : L.At < R.At; });
				for (const FDue& Reward : Due)
				{
					FString Trouble;
					for (const FString& Member : Reward.Members)
					{
						FString Refusal;
						int64 Left = 0;
						if (C.Attempt([&] { return Collect(T, Family, Place, Reward.Key, FRow(), Left, Member); }, Refusal)) { ++Settled; continue; }
						// What is done so far counts. The rest follows with the next wake.
						if (IsNotNow(Refusal, false)) return Settled ? true : C.Fail(Refusal);
						Trouble = Refusal;
					}
					if (Trouble.IsEmpty()) continue;
					++Settled;
					if (const auto* Still = Pending(Family, Place); !Still || !Still->HasField(Reward.Key)) continue;
					auto& Claim = Ensure(Ensure(Edit(C, Family, Place), TEXT("pending")), Reward.Key);
					const int64 Tries = Int(Claim, TEXT("tries")) + 1;
					Claim.SetNumberField(TEXT("tries"), Tries);
					if (Tries < 12) Claim.SetNumberField(TEXT("due"), C.Now + 1000 * (1LL << Tries));
					else Claim.RemoveField(TEXT("due"));
					if (Tries > 1) continue;
					FRow E;
					E.SetStringField(TEXT("reason"), Trouble);
					Notify(T, TEXT("claim_waits"), Reward.Key.StartsWith(TEXT("set/")) ? Reward.Key.Mid(4) : Place.Mid(Place.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd) + 1), Reward.At, &E);
				}
			}
		return C.Error.IsEmpty();
	}
	/** End the temporary ranks that are over. */
	static bool EndGrants(const FTrack& T, int32& Settled)
	{
		auto& C = T.C;
		TArray<TPair<FString,FString>> Over;
		int64 First = MAX_int64;
		EachHeld(T, [&](const FString& Node, const FRow& Row)
		{
			if (const auto* Grants = Obj(Row, TEXT("granted")))
				for (const auto& Pair : Grants->Values)
					if (const int64 Until = Int(*Pair.Value->AsObject(), TEXT("until")); Until && Until <= C.Now) { Over.Emplace(Node, Pair.Key); First = FMath::Min(First, Until); }
		});
		if (Over.Num())
		{
			Over.Sort([](const auto& L, const auto& R) { return L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0; });
			// The build as it was a moment before the first of them ended.
			FBuild Before;
			{
				TGuardValue<int64> Clock(C.Now, First - 1);
				Before = Read(T);
			}
			for (const auto& Pair : Over)
			{
				Ensure(Hold(T, Pair.Key), TEXT("granted")).RemoveField(Pair.Value);
				// Its name is free again, a potion can be drunk twice.
				Index(T, Pair.Value, nullptr);
				Trim(T, Pair.Key);
			}
			// After a long pause many can end at once. Then one report names them all.
			auto Ended = MakeShared<FRow>();
			for (const auto& Pair : Over)
			{
				if (Over.Num() > 96) { Ended->SetStringField(Pair.Value, Pair.Key); continue; }
				FRow E;
				E.SetStringField(TEXT("source"), Pair.Value);
				Notify(T, TEXT("rank_source_ended"), Pair.Key, 0, &E);
			}
			if (Ended->Values.Num())
			{
				FRow E;
				E.SetObjectField(TEXT("sources"), Ended);
				Notify(T, TEXT("rank_sources_ended"), T.Name(), Over.Num(), &E);
			}
			Settled += Over.Num();
			if (!Settle(T, Before, TEXT("expired"))) return false;
		}
		return C.Error.IsEmpty();
	}
	bool SettleEnds(const FTrack& T, int32& Settled)
	{
		// Whatever changes this track now must not lose sight of what an ended rank has given.
		const int64 Due = Int(T.Row(), TEXT("wake"), -1);
		if (Due < 0 || Due > T.C.Now || Bool(T.Row(), TEXT("away"))) return true;
		if (!EndGrants(T, Settled)) return false;
		if (const int64 Next = NextOf(T); Next >= 0) T.Change().SetNumberField(TEXT("wake"), Next);
		else T.Change().RemoveField(TEXT("wake"));
		return T.C.Error.IsEmpty();
	}
	static bool AdvanceTrack(const FTrack& T, int32& Settled)
	{
		auto& C = T.C;
		if (!EndGrants(T, Settled)) return false;
		for (const FString& Key : Keys(C, TEXT("jobs"), T.Under({})))
		{
			// The steps of the one before may have touched this one.
			const auto* Waiting = Find(C, TEXT("jobs"), Key);
			if (!Waiting) continue;
			const auto Job = Clone(*Waiting);
			const FString Source = Key.Mid(T.Key.Len() + 1);
			if (Job->HasField(TEXT("ready")) || Int(*Job, TEXT("due"), MAX_int64) > C.Now) continue;
			FString Refusal;
			if (Bool(*Job, TEXT("auto")) && C.Attempt([&] { return CompleteJob(T, Source, FRow()); }, Refusal)) { ++Settled; continue; }
			// What is done so far counts. The rest follows with the next wake.
			if (IsNotNow(Refusal, false)) return Settled ? true : C.Fail(Refusal);
			++Settled;
			// The host hears once that it is done, and why it could not be delivered.
			Edit(C, TEXT("jobs"), Key).SetBoolField(TEXT("ready"), true);
			ResearchEvent(T, TEXT("research_ready"), Source, *Job, Refusal);
		}
		return PayDue(T, Settled);
	}
	static bool AdvanceAll(FESGContext& C, const FRow& A)
	{
		int32 Limit = int32(Int(A, TEXT("limit"), 16));
		if (!HostOnly(C)) return false;
		if (Limit < 1 || Limit > 256) return C.Fail(TEXT("invalid_limit"));
		int64 Next = -1;
		int32 Count = 0;
		// Something else can have used this plan before.
		bool bAlone = C.IsFresh();
		auto Sooner = [&](int64 Due) { if (Due >= 0 && (Next < 0 || Due < Next)) Next = Due; };
		auto WakeOf = [](const FRow& Row) { return Bool(Row, TEXT("writing")) || Bool(Row, TEXT("away")) ? int64(-1) : Int(Row, TEXT("wake"), -1); };
		// The earliest deadline comes first. Nobody waits for ever behind a crowd whose names come before.
		TArray<TPair<int64,FString>> Waiting;
		if (const auto* Tracks = Rows(C, TEXT("tracks")))
			for (const auto& Pair : Tracks->Values) if (const int64 Due = WakeOf(*Pair.Value->AsObject()); Due >= 0 && Due <= C.Now) Waiting.Emplace(Due, Pair.Key);
		Waiting.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0 : L.Key < R.Key; });
		for (int32 I = 0; I < Waiting.Num() && Limit > 0; ++I)
		{
			// Steps that ran for the track before may have closed this one, or are its own steps.
			FTrack T(C);
			if (!T.Load(Waiting[I].Value)) continue;
			if (const int64 Due = WakeOf(T.Row()); Due < 0 || Due > C.Now) continue;
			--Limit;
			FString Refusal;
			int64 Then = -1;
			int32 Settled = 0;
			const bool bDone = C.Attempt([&]
			{
				Settled = 0;
				T.Change().SetBoolField(TEXT("writing"), true);
				if (!AdvanceTrack(T, Settled)) return false;
				T.Change().RemoveField(TEXT("writing"));
				return true;
			}, Refusal);
			if (bDone) { bAlone = false; Count += Settled; Then = NextOf(T); T.Change().RemoveField(TEXT("failures")); }
			// A full page is no failure of the one that did not fit, and effects that are due come first. The next wake begins
			// with it.
			else if (IsNotNow(Refusal, bAlone)) break;
			else
			{
				// One track that cannot settle does not hold up the others. It is tried again, less and less often.
				const int64 Failures = Int(T.Row(), TEXT("failures")) + 1;
				T.Change().SetNumberField(TEXT("failures"), Failures);
				Then = C.Now + 1000 * (1LL << FMath::Min<int64>(Failures, 10));
				FRow E;
				E.SetStringField(TEXT("reason"), Refusal);
				Notify(T, TEXT("track_stuck"), T.Name(), Failures, &E);
			}
			if (Then >= 0) T.Change().SetNumberField(TEXT("wake"), Then);
			else T.Change().RemoveField(TEXT("wake"));
		}
		// Steps of one track may have started something in another, so look at all of them again.
		if (const auto* Tracks = Rows(C, TEXT("tracks"))) for (const auto& Pair : Tracks->Values) Sooner(WakeOf(*Pair.Value->AsObject()));
		int32 Quotes = 0;
		for (const FString& Key : Keys(C, TEXT("quotes"), TEXT("q")))
		{
			const int64 Expires = Int(*Find(C, TEXT("quotes"), Key), TEXT("expires"));
			if (Expires > C.Now || Quotes >= 256) { Sooner(Expires); continue; }
			Drop(C, TEXT("quotes"), Key);
			++Quotes;
		}
		if (Obj(*C.Root, TEXT("progression")))
		{
			auto& State = C.State(TEXT("progression"));
			if (Next >= 0) State.SetNumberField(TEXT("wake_at"), Next);
			else State.RemoveField(TEXT("wake_at"));
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetNumberField(TEXT("next"), Next);
		return C.Error.IsEmpty();
	}

	// ---- Opening a saved world, and forgetting what is over

	static void Reopen(FESGContext& C, int64& Budget, bool& bMore)
	{
		for (const FString& Name : LegacyTracks(C))
		{
			if (Budget <= 0) { bMore = true; return; }
			FString Refusal;
			if (!C.Attempt([&] { return Modernize(C, Name); }, Refusal)) Opening::Report(C, TEXT("progression/") + Name, Refusal);
			Budget -= 8;
		}
		const auto* State = Obj(*C.Root, TEXT("progression"));
		if (!State) return;
		const FString Session = Opening::Session(C), After = Str(*State, TEXT("opening")) == Session ? Str(*State, TEXT("open_after")) : FString();
		int64 Next = -1;
		if (const auto* Tracks = Rows(C, TEXT("tracks")))
			for (const FString& Key : SortedKeys(*Tracks))
			{
				// A holder in another world gets the new edition when it is back.
				FTrack T(C);
				if (!T.Load(Key) || Bool(T.Row(), TEXT("writing")) || Bool(T.Row(), TEXT("away"))) continue;
				const auto* Tree = Find(C, TEXT("trees"), T.Tree);
				if ((After.IsEmpty() || Key.Compare(After, ESearchCase::CaseSensitive) > 0) && Tree && Int(*Tree, TEXT("version")) > T.Version)
				{
					if (Budget <= 0)
					{
						bMore = true;
						return;
					}
					// The world opens with the old edition when the new one does not fit this holder.
					FString Refusal;
					const bool bMoved = C.Attempt([&]
					{
						FRow Empty;
						int32 Settled = 0;
						if (!SettleEnds(T, Settled) || !Migrate(T, Empty)) return false;
						Notify(T, TEXT("track_migrated"), T.Name(), T.Version);
						return C.Error.IsEmpty();
					}, Refusal);
					auto& Row = C.State(TEXT("progression"));
					// The place where an earlier session stopped means nothing in this one.
					if (Str(Row, TEXT("opening")) != Session) Row.RemoveField(TEXT("open_after"));
					Row.SetStringField(TEXT("opening"), Session);
					if (!bMoved && IsNotNow(Refusal, false) && Str(Row, TEXT("open_full")) != Key)
					{
						// Others have filled this page. The next one begins here.
						Row.SetStringField(TEXT("open_full"), Key);
						bMore = true;
						return;
					}
					if (!bMoved) { Opening::Report(C, TEXT("progression/tracks/") + Key, Refusal); T.Load(Key); }
					--Budget;
					Row.SetStringField(TEXT("open_after"), Key);
				}
				if (const int64 Due = NextOf(T); Due >= 0)
				{
					if (Int(T.Row(), TEXT("wake"), -1) != Due) T.Change().SetNumberField(TEXT("wake"), Due);
					if (Next < 0 || Due < Next) Next = Due;
				}
			}
		DropUnused(C);
		auto& Row = C.State(TEXT("progression"));
		for (const TCHAR* Field : {TEXT("opening"),TEXT("open_after"),TEXT("open_full")}) Row.RemoveField(Field);
		if (Next >= 0) WakeBy(C, Next);
	}

	static void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget)
	{
		static const FString Module(TEXT("progression"));
		Retention::Drop(C, Module, TEXT("history"), Budget, [&](const FString&, const FRow& Row) { return Retention::Ended(Row, Before); });
		// Orders whose track was closed while a service still worked on them.
		Retention::Drop(C, Module, TEXT("orders"), Budget, [&](const FString&, const FRow& Row) { return Retention::Ended(Row, Before); });
		TArray<FString> Closed;
		Retention::Drop(C, Module, TEXT("seasons"), Budget, [&](const FString& Key, const FRow& Row)
		{
			// A closed window stays as long as somebody can still collect from it.
			if (!Retention::Ended(Row, Before)) return false;
			for (const FString& Meter : Keys(C, TEXT("meters"), Key + TEXT("/")))
				if (const auto* Pending = Obj(*Find(C, TEXT("meters"), Meter), TEXT("pending")); Pending && Pending->Values.Num()) return false;
			Closed.Add(Key);
			return true;
		});
		for (const FString& Key : Closed)
			if (!Find(C, TEXT("seasons"), Key)) for (const FString& Meter : Keys(C, TEXT("meters"), Key + TEXT("/"))) Drop(C, TEXT("meters"), Meter);
		if (const auto* Sources = Rows(C, TEXT("sources")))
			for (const FString& Key : SortedKeys(*Sources))
			{
				TArray<FString> Old;
				for (const auto& Pair : Find(C, TEXT("sources"), Key)->Values)
					if (Pair.Value->Type == EJson::Object && Retention::Ended(*Pair.Value->AsObject(), Before, TEXT("at"))) Old.Add(FString(*Pair.Key));
				if (Old.IsEmpty()) continue;
				if (Budget.Left <= 0) { Budget.bMore = true; return; }
				Old.Sort();
				if (Old.Num() > Budget.Left) { Old.SetNum(Budget.Left); Budget.bMore = true; }
				auto& Row = Edit(C, TEXT("sources"), Key);
				for (const FString& Name : Old) Row.RemoveField(Name);
				if (Row.Values.IsEmpty()) Drop(C, TEXT("sources"), Key);
				Budget.Left -= Old.Num();
				Budget.Removed.FindOrAdd(TEXT("progression/sources")) += Old.Num();
			}
	}

	// ---- What a player may see

	static bool ViewOf(FTrack& T, const FRow& Asked)
	{
		FESGContext& C = T.C;
		FRow Room;
		const auto& A = WithNewNames(T, Asked, Room);
		if (!IdList(A, TEXT("nodes"))) return C.Fail(TEXT("invalid_view"));
		const bool bInside = Allowed(C, T.Row(), ERight::Act);
		const auto Build = Read(T);
		const auto Lost = Suspends(T) ? Strandings(T, Build) : TSet<FString>();
		TArray<FString> Names;
		if (A.HasField(TEXT("nodes"))) { for (const auto& V : Arr(A, TEXT("nodes"))) if (T.Node(V->AsString())) Names.Add(V->AsString()); }
		// Somebody else sees what this holder can do, and no more.
		else if (!bInside)
		{
			Build.Owned.GenerateKeyArray(Names);
			for (const auto& Pair : Build.Temporary) if (!Build.Owned.Contains(Pair.Key)) Names.Add(Pair.Key);
		}
		else T.EachNode([&](const FString& Name, const FRow&) { Names.Add(Name); });
		FPlan Plan;
		if (!Compile(T, Build, Names, Plan)) return false;
		if (bInside) AskConditions(T, Plan);
		TMap<FString,int64> Ends;
		if (bInside && Build.Temporary.Num())
			EachHeld(T, [&](const FString& Name, const FRow& Row)
			{
				if (const auto* Grants = Obj(Row, TEXT("granted")))
					for (const auto& Pair : Grants->Values)
						if (const int64 Until = Int(*Pair.Value->AsObject(), TEXT("until")); Until > C.Now) { int64& Last = Ends.FindOrAdd(Name); Last = FMath::Max(Last, Until); }
			});
		FWalk Walk(Plan.Puzzle);
		auto Nodes = MakeShared<FRow>();
		for (const FString& Name : Names)
		{
			const int32 I = Plan.Index[Name];
			const auto& N = Plan.Puzzle.Nodes[I];
			const bool bSecret = Bool(*Plan.Defs[I], TEXT("secret"));
			const int32 Rank = FMath::Min(N.Cap, (Lost.Contains(Name) ? 0 : N.Owned) + N.Temporary);
			if (!bInside)
			{
				if (!Rank || bSecret) continue;
				Ensure(*Nodes, Name).SetNumberField(TEXT("rank"), Rank);
				continue;
			}
			const TCHAR* Reason = Walk.Blocked(I);
			const bool bLocked = Reason && FCString::Strcmp(Reason, TEXT("full")) != 0;
			// A secret node shows itself when it can be bought.
			if (bSecret && bLocked && !Rank) continue;
			auto Row = MakeShared<FRow>();
			Row->SetNumberField(TEXT("rank"), Rank);
			Row->SetNumberField(TEXT("cap"), N.Cap);
			if (N.Owned != Rank) Row->SetNumberField(TEXT("owned"), N.Owned);
			Row->SetStringField(TEXT("state"), !Reason ? TEXT("open") : bLocked ? TEXT("locked") : TEXT("full"));
			if (bLocked) Row->SetStringField(TEXT("why"), Reason);
			if (!Reason || bLocked)
			{
				const FCost Cost = Walk.Cost(I);
				Row->SetNumberField(TEXT("price"), Cost.V[0]);
				for (int32 K = 1; K < Plan.Currencies.Num(); ++K) if (Cost.V[K]) Ensure(*Row, TEXT("also")).SetNumberField(Plan.Currencies[K], Cost.V[K]);
			}
			if (Lost.Contains(Name)) Row->SetBoolField(TEXT("suspended"), true);
			if (const int64 Until = Ends.FindRef(Name)) Row->SetNumberField(TEXT("until"), Until);
			Nodes->SetObjectField(Name, Row);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("track"), T.Name());
		C.Output->SetStringField(TEXT("owner"), T.Owner());
		C.Output->SetNumberField(TEXT("catalog_version"), T.Version);
		C.Output->SetNumberField(TEXT("generation"), Int(T.Row(), TEXT("generation")));
		C.Output->SetObjectField(TEXT("nodes"), Nodes);
		if (!bInside) return true;
		C.Output->SetNumberField(TEXT("revision"), Int(T.Row(), TEXT("revision")));
		C.Output->SetStringField(TEXT("currency"), T.Currency());
		const FString Season_ = Str(T.Row(), TEXT("season"));
		auto Meters = MakeShared<FRow>();
		if (const auto* Defs = Obj(T.Terms(), TEXT("metrics")))
			for (const auto& Pair : Defs->Values)
			{
				const auto* Meter = Find(C, TEXT("meters"), Season_.IsEmpty() ? T.Under(FString(*Pair.Key)) : T.Under(Season_) + TEXT("/") + FString(*Pair.Key));
				auto Row = MakeShared<FRow>();
				Describe(*Pair.Value->AsObject(), Meter, *Row);
				Row->RemoveField(TEXT("pending"));
				if (const auto* Pending = Meter ? Obj(*Meter, TEXT("pending")) : nullptr)
					for (const auto& Claim : Pending->Values)
					{
						// Only the own right shows. Who else may still collect is nobody's business.
						const auto* Names_ = Obj(*Claim.Value->AsObject(), TEXT("roster"));
						if ((!Names_ || Names_->HasField(C.Issuer)) && !Bool(*Claim.Value->AsObject(), TEXT("elsewhere")))
							Ensure(*Row, TEXT("claims")).SetNumberField(Claim.Key, Names_ ? FMath::Max<int64>(1, Int(*Names_, C.Issuer, Int(*Claim.Value->AsObject(), TEXT("count"), 1))) : Int(*Claim.Value->AsObject(), TEXT("count"), 1));
					}
				Meters->SetObjectField(Pair.Key, Row);
			}
		C.Output->SetObjectField(TEXT("meters"), Meters);
		if (!Season_.IsEmpty()) { C.Output->SetStringField(TEXT("season"), Season_); C.Output->SetNumberField(TEXT("season_ends_at"), Int(*Find(C, TEXT("seasons"), T.Under(Season_)), TEXT("ends_at"))); }
		auto Work = MakeShared<FRow>();
		for (const FString& Key : Keys(C, TEXT("jobs"), T.Under({})))
		{
			const auto& Job = *Find(C, TEXT("jobs"), Key);
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("node"), Str(Job, TEXT("node")));
			for (const TCHAR* Field : {TEXT("due"),TEXT("left")}) if (auto V = Job.TryGetField(Field)) Row->SetField(Field, V);
			Work->SetObjectField(Key.Mid(T.Key.Len() + 1), Row);
		}
		if (Work->Values.Num()) C.Output->SetObjectField(TEXT("research"), Work);
		if (Allowed(C, T.Row(), ERight::Spend))
		{
			auto Refunds = MakeShared<FRow>();
			for (const FString& Key : Keys(C, TEXT("refunds"), T.Under({}))) Refunds->SetObjectField(Key.Mid(T.Key.Len() + 1), OwedTo(*Find(C, TEXT("refunds"), Key)).Named(T));
			if (Refunds->Values.Num()) C.Output->SetObjectField(TEXT("refunds"), Refunds);
		}
		return true;
	}

	static bool View(FESGContext& C, const FRow& Asked)
	{
		return Ask(C, Asked, ERight::See, [&](FTrack& T) { return ViewOf(T, Asked); });
	}

	// ---- Operations

	enum class EEarn : uint8 { Season, Meter, Knowledge, Add, Spend, Claim, Rollover, Prestige, Discover, Research, Complete, Cancel, Pause, Resume, Rush };
	template<EEarn Op>
	static bool EarnOn(FTrack& T, const FRow& Asked);
	template<EEarn Op>
	static bool Earn(FESGContext& C, const FRow& Asked)
	{
		constexpr bool bRead = Op <= EEarn::Knowledge;
		constexpr ERight Right = bRead ? ERight::Act : Op == EEarn::Claim ? ERight::Act : Op == EEarn::Spend || Op == EEarn::Research || Op == EEarn::Cancel || Op == EEarn::Rush ? ERight::Spend : ERight::Produce;
		if constexpr (bRead) return Ask(C, Asked, Right, [&](FTrack& T) { return EarnOn<Op>(T, Asked); });
		else
		{
			FTrack T(C);
			return ((Op == EEarn::Claim && OnRoster(C, Asked, T)) || LocateOrOpen(C, Asked, T, Right)) && EarnOn<Op>(T, Asked);
		}
	}
	template<EEarn Op>
	static bool EarnOn(FTrack& T, const FRow& Asked)
	{
		constexpr bool bRead = Op <= EEarn::Knowledge;
		FESGContext& C = T.C;
		FRow Room;
		const auto& A = WithNewNames(T, Asked, Room);
		if (!bRead && !Begin(T, A)) return false;
		C.Output = MakeShared<FRow>();
		bool bDone = false;
		if constexpr (Op == EEarn::Season) bDone = Season(T, A, false);
		else if constexpr (Op == EEarn::Meter) bDone = ReadMeter(T, A);
		else if constexpr (Op == EEarn::Knowledge) bDone = Knowledge(T, A);
		else if constexpr (Op == EEarn::Add) bDone = Award(T, A);
		else if constexpr (Op == EEarn::Spend) bDone = SpendProgress(T, A);
		else if constexpr (Op == EEarn::Claim) bDone = A.HasField(TEXT("collection")) ? ClaimDiscovery(T, A) : ClaimMilestone(T, A);
		else if constexpr (Op == EEarn::Rollover) bDone = Season(T, A, true);
		else if constexpr (Op == EEarn::Prestige) bDone = Prestige(T, A);
		else if constexpr (Op == EEarn::Discover) bDone = Discover(T, A);
		else bDone = Research(T, A, Op == EEarn::Research ? EWork::Start : Op == EEarn::Complete ? EWork::Complete : Op == EEarn::Cancel ? EWork::Cancel :
			Op == EEarn::Pause ? EWork::Pause : Op == EEarn::Resume ? EWork::Resume : EWork::Rush);
		return bDone && C.Error.IsEmpty() && Finish(T, !bRead);
	}
	static bool GuideView(FESGContext& C, const FRow& A)
	{
		return Ask(C, A, ERight::Act, [&](FTrack& T) { return ViewKnowledge(T, A); });
	}
}

int64 NextProgressionWake(const FJsonObject& Root, int64)
{
	const auto* State = ESG::Obj(Root, TEXT("progression"));
	return State ? ESG::Int(*State, TEXT("wake_at"), -1) : -1;
}
void RegisterESGProgressionLife()
{
	ESG::Opening::Register(TEXT("progression"), &ESG::Progression::Reopen);
	ESG::Retention::Register(TEXT("progression"), &ESG::Progression::Prune);
}
void RegisterESGProgressionEarning()
{
	using namespace ESG::Progression;
	// The whole answer of progression_season, progression_meter, progression_knowledge or progression_research may come back
	// with the step that was decided on it. The fields that only describe that moment are accepted for this and not read.
	// Tools/test_answers.py holds the pairs.
	FESGContext::Register(TEXT("progression"), TEXT("progression_season"), &Earn<EEarn::Season>, TEXT("ask track:id of:id? season:id? metric:id? > season:id? closed:bool? starts_at:int? ends_at:int? through:int? current:int? peak:int? total:int? level:int? next_at:int? into:int? needed:int? pending:int? available:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_meter"), &Earn<EEarn::Meter>, TEXT("ask track:id of:id? host:bool? metric:id season:id? basis:current|peak|total|level|available? > value:int current:int peak:int total:int level:int next_at:int? into:int? needed:int? pending:int available:int? revision:int catalog_version:int generation:int season:id? closed:bool? starts_at:int? ends_at:int? through:int?"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_knowledge"), &Earn<EEarn::Knowledge>, TEXT("ask track:id of:id? host:bool? collection:id entry:id? variant:id? > known:bool value:bool sightings:int current:int? entries:int? variants:int? awards:object? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_add"), &Earn<EEarn::Add>, TEXT("track:id of:id? revision:int? metric:id amount:int occurrence:id? cursor:id? through:int? season:id? sequence:count? occurred_at:int? closed:bool? starts_at:int? ends_at:int? current:int? peak:int? total:int? level:int? next_at:int? into:int? needed:int? pending:int? available:int? catalog_version:int? generation:int? value:any? > current:int peak:int total:int level:int next_at:int? into:int? needed:int? pending:int available:int? lost:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_spend"), &Earn<EEarn::Spend>, TEXT("track:id of:id? revision:int? metric:id amount:count value:any? season:id? current:int? peak:int? total:int? level:int? next_at:int? into:int? needed:int? pending:int? available:int? catalog_version:int? generation:int? closed:bool? starts_at:int? ends_at:int? through:int? > current:int peak:int total:int level:int next_at:int? into:int? needed:int? pending:int available:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_claim"), &Earn<EEarn::Claim>, TEXT("track:id of:id? revision:int? metric:id? collection:id? at:int? set:id? season:id? generation:int? recipient:id? closed:bool? starts_at:int? ends_at:int? current:int? peak:int? total:int? level:int? next_at:int? into:int? needed:int? pending:int? available:int? through:int? known:bool? value:any? sightings:int? entries:int? variants:int? awards:object? catalog_version:int? left:int? lost:int? > left:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_rollover"), &Earn<EEarn::Rollover>, TEXT("host track:id of:id? revision:int? season:id through:int next:object closed:bool? starts_at:int? ends_at:int? current:int? peak:int? total:int? level:int? next_at:int? into:int? needed:int? pending:int? available:int? catalog_version:int? generation:int? > next:id season:id closed:bool starts_at:int ends_at:int through:int revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_prestige"), &Earn<EEarn::Prestige>, TEXT("host track:id of:id? revision:int? generation:int carry:ids carry_metrics:ids? retire_paid:int > retired_paid:int generation:int revision:int catalog_version:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_discover"), &Earn<EEarn::Discover>, TEXT("track:id of:id? revision:int? collection:id entry:id variant:id? occurrence:id? cursor:id? through:count? known:bool? value:bool? sightings:int? entries:int? variants:int? awards:object? current:int? catalog_version:int? generation:int? > known:bool sightings:int current:int entries:int revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_research"), &Earn<EEarn::Research>, TEXT("track:id of:id? revision:int? source:id node:id cost:int? duration:count auto:bool? free:bool? cancel:refund|forfeit? > due:int revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_complete"), &Earn<EEarn::Complete>, TEXT("track:id of:id? revision:int? source:id at_cap:refuse|convert|convert_all|wait|substitute? refund_policy:pay|reserve|defer|record_zero? instead:steps? due:int? catalog_version:int? generation:int? > outcome:id refund:int purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_cancel"), &Earn<EEarn::Cancel>, TEXT("track:id of:id? revision:int? source:id due:int? catalog_version:int? generation:int? > refund:int revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_pause"), &Earn<EEarn::Pause>, TEXT("track:id of:id? revision:int? source:id due:int? catalog_version:int? generation:int? > revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_resume"), &Earn<EEarn::Resume>, TEXT("track:id of:id? revision:int? source:id due:int? catalog_version:int? generation:int? > due:int revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_rush"), &Earn<EEarn::Rush>, TEXT("track:id of:id? revision:int? source:id by:count cost:int? due:int? catalog_version:int? generation:int? > due:int revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_advance"), &AdvanceAll, TEXT("host limit:count? > count:int next:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_view"), &View, TEXT("view track:id of:id? nodes:ids? > track:id owner:id catalog_version:int generation:int nodes:object revision:int? currency:id? meters:object? season:id? season_ends_at:int? research:object? refunds:object?"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_guide_view"), &GuideView, TEXT("view track:id of:id? collection:id? > track:id revision:int collections:object"));
}
