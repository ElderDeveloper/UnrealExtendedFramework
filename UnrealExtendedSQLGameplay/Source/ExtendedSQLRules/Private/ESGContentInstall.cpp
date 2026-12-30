// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContentInstall.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGWorkerDispatch.h"
#include "ESQLSession.h"

// The definitions of the editor on their way into one scope. It runs as the first part of rule_open, so nobody plays
// with half of them. The place is kept in the row of the opening. After a crash the next session begins at the front and
// passes everything that has its mark already.
namespace ESG::Content
{
	/** How many definitions stand for one piece of work, and how many go into one attempt. */
	static constexpr int32 PerPiece = 8, PerAttempt = 64;

	TSharedPtr<const FContent> For(const FESGContext& C)
	{
		const auto Session = C.Authority.Pin();
		const auto Content = Session ? Of(*Session) : nullptr;
		return Content && !Content->Name.IsEmpty() ? Content : nullptr;
	}

	bool Defines(const FESGContext& C, const FString& Kind, const FString& Id)
	{
		const auto Content = For(C);
		return Content && Content->Records.ContainsByPredicate([&](const FRecord& Record) { return Record.Id == Id && Record.Kind == Kind; });
	}

	const FRow* Held(const FJsonObject& Root, const TCHAR* Feature, const TCHAR* Family, const FString& Id)
	{
		const auto* Module = Obj(Root,Feature);
		const auto* Rows = Module ? Obj(*Module,Family) : nullptr;
		return Rows ? Obj(*Rows,Id) : nullptr;
	}

	bool Do(FESGContext& C, const TCHAR* Action, FRow& Fields)
	{
		Fields.SetStringField(TEXT("do"),Action);
		// The same check that a plan of the host gets before it starts, with the place of a misspelled word.
		if (const FString Problem = Arguments::Check(C,Fields,C.Where); !Problem.IsEmpty())
		{
			C.Where.RemoveFromStart(TEXT("plan"));
			C.Where.RemoveFromStart(TEXT("."));
			return C.Fail(Problem);
		}
		TGuardValue<FString> Module(C.Module,FString());
		TGuardValue<FString> Calling(C.CallingFeature,FString(TEXT("rules")));
		return C.Run(Action,Fields);
	}

	bool Do(FESGContext& C, const TCHAR* Action, std::initializer_list<TPairInitializer<const TCHAR* const&,const FString&>> Names, const TCHAR* Flag)
	{
		FRow Fields;
		for (const auto& Pair : Names) Fields.SetStringField(Pair.Key,Pair.Value);
		if (Flag) Fields.SetBoolField(Flag,true);
		return Do(C,Action,Fields);
	}

	bool RenameTrigger(FESGContext& C, const FString& From, const FString& To)
	{
		return From == To || !Held(*C.Root,TEXT("rules"),TEXT("triggers"),From) || Do(C,TEXT("rule_trigger_rename"),{{TEXT("trigger"),From},{TEXT("to"),To}});
	}

	// ---- What the scope knows

	/** The row of the opening that this work belongs to. */
	static FRow& Progress(FESGContext& C) { return Ensure(Ensure(Ensure(C.State(TEXT("rules")),TEXT("sessions")),TEXT("current")),TEXT("content")); }
	static void Tally(FESGContext& C, const TCHAR* What, int32 Count = 1)
	{
		if (!Count) return;
		auto& Row = Progress(C);
		Row.SetNumberField(What,Int(Row,What) + Count);
	}
	/** The marks of one kind: which edition of each definition of the editor the scope has. */
	static FRow& Marks(FESGContext& C, const FString& Kind) { return Ensure(Ensure(C.State(TEXT("rules")),TEXT("content")),Kind); }
	static FString MarkOf(const FESGContext& C, const FString& Kind, const FString& Id)
	{
		const auto* Known = Held(*C.Root,TEXT("rules"),TEXT("content"),Kind);
		return Known ? Str(*Known,Id) : FString();
	}

	/** In front of the mark of a definition that is installed again although it has not changed in the file. */
	static const TCHAR* Again = TEXT("~");
	static FString LifeIn(const FString& Mark)
	{
		FString Digits, Life;
		Mark.Split(TEXT("."),&Digits,&Life);
		return Life;
	}
	/** By its names, the latest first, and by what it had been called until then. */
	static FString HeldByMark(const FESGContext& C, const FKind& Kind, const FRecord& Record)
	{
		for (int32 I = Record.Was.Num(); I >= 0; --I)
		{
			const bool bNow = I == Record.Was.Num();
			const FString& Name = bNow ? Record.Id : Record.Was[I].Id;
			if (!Kind.Has(*C.Root,Name)) continue;
			// What a plan of the host has installed has no mark.
			const FString Mark = MarkOf(C,Record.Kind,Name);
			if (Mark.IsEmpty() ? bNow || !Defines(C,Record.Kind,Name) : LifeIn(Mark) == (bNow ? Record.Life : Record.Was[I].Life)) return Name;
		}
		return {};
	}
	/** The name under which the scope has this definition: its ID, an earlier one, or nothing. An ID that has gone from one
	 * definition to another one belongs to the one that had it when the scope got it. */
	static FString HeldAs(const FESGContext& C, const FRecord& Record)
	{
		const FKind* Kind = Find(Record.Kind);
		if (!Kind) return {};
		const FString Name = HeldByMark(C,*Kind,Record);
		if (Name.IsEmpty() ? !Kind->Has(*C.Root,Record.Id) : Name != Record.Id) return Name;
		// The same ID is the same thing, unless the scope has it from another definition that is called something else now and has
		// not followed yet. A definition that is there already has followed.
		const auto Content = For(C);
		const bool bOther = Content && Content->Former.Contains(Record.Kind + TEXT("/") + Record.Id) && Content->Records.ContainsByPredicate([&](const FRecord& Other)
			{ return Other.Kind == Record.Kind && Other.Id != Record.Id && Other.WasCalled(Record.Id) && HeldByMark(C,*Kind,Other) == Record.Id; });
		return bOther ? FString() : Record.Id;
	}

	static void Tell(FESGContext& C, const FPlace& Place, const FString& Reason, const TCHAR* What)
	{
		Tally(C,What);
		Opening::Report(C,Place.Text(),Reason);
		if (!C.bPreview) UE_LOG(LogExtendedSQLGameplay,Warning,TEXT("%s: %s in %s. The scope %s goes on without this change."),*Place.Text(),*Reason,*C.Scope,*C.Scope);
	}

	/** One part of a page. bFull says that the plan has no room left, and nothing of the part was kept. */
	struct FTry
	{
		FString Reason, Where;
		bool bDone = false, bFull = false;
	};
	static FTry Try(FESGContext& C, bool bAlone, TFunctionRef<bool()> Body)
	{
		FTry Out;
		Out.bDone = C.Attempt([&]
		{
			const bool bFine = Body() && C.Error.IsEmpty();
			Out.Where = C.Where;
			return bFine;
		},Out.Reason);
		Out.bFull = !Out.bDone && IsNotNow(Out.Reason,bAlone && C.IsFresh());
		return Out;
	}

	// ---- The three parts

	/** A definition that the scope still has under an earlier name. */
	struct FMove
	{
		const FRecord* Record;
		const FKind* Kind;
		FString From;
		FString Name() const { return Record->Kind + TEXT("/") + Record->Id; }
		bool IsFree(const FESGContext& C) const { return !Kind->Has(*C.Root,Record->Id); }
	};
	static TArray<FMove> MovesOf(const FESGContext& C, const FContent& Content, bool bAll)
	{
		TArray<FMove> Out;
		const auto* Passed = Held(*C.Root,TEXT("rules"),TEXT("sessions"),TEXT("current"));
		Passed = Passed ? Obj(*Passed,TEXT("content")) : nullptr;
		Passed = Passed ? Obj(*Passed,TEXT("passed")) : nullptr;
		for (const FRecord& Record : Content.Records)
		{
			const FKind* Kind = Record.Was.IsEmpty() ? nullptr : Find(Record.Kind);
			// Without a function for it nothing in the scope speaks of the ID. The definition comes as a new one.
			if (!Kind || !Kind->Rename) continue;
			const FString From = HeldAs(C,Record);
			if (From.IsEmpty() || From == Record.Id) continue;
			FMove Move{&Record,Kind,From};
			if (bAll || !(Passed && Passed->HasField(Move.Name()))) Out.Add(MoveTemp(Move));
		}
		return Out;
	}
	static void PassBy(FESGContext& C, const FMove& Move, const FString& Reason)
	{
		Ensure(Progress(C),TEXT("passed")).SetBoolField(Move.Name(),true);
		FPlace Place = Move.Record->Place;
		Place.Field = TEXT("was");
		Tell(C,Place,Reason,TEXT("refused"));
	}
	/** Whatever speaks of these IDs is installed again, also when it has not changed in the file. The save has followed the
	 * thing that they meant until now, and the file means the one that is called so today. */
	static void LookAgain(FESGContext& C, const FContent& Content, const TArray<FString>& Ids)
	{
		for (const FRecord& Record : Content.Records)
		{
			if (MarkOf(C,Record.Kind,Record.Id) != Record.Mark) continue;
			const FString Text = Json(*Record.Body());
			if (Ids.ContainsByPredicate([&](const FString& Id) { return Text.Contains(TEXT("\"") + Id + TEXT("\""),ESearchCase::CaseSensitive); })) Marks(C,Record.Kind).SetStringField(Record.Id,Again + Record.Mark);
		}
	}
	/** Give all of them their new names at once. The ones behind the first make room for each other from the end. */
	static bool MoveAll(FESGContext& C, const TArray<FMove>& Moves)
	{
		static const FString Aside = TEXT("name_on_its_way");
		const bool bRing = Moves.Num() > 1;
		if (bRing && !Moves[0].Kind->Rename(C,Moves[0].From,Aside)) return false;
		for (int32 I = Moves.Num() - 1; I >= 0; --I)
			if (!Moves[I].Kind->Rename(C,bRing && !I ? Aside : Moves[I].From,Moves[I].Record->Id)) return false;
		TArray<FString> Old;
		auto& Known = Marks(C,Moves[0].Record->Kind);
		for (const FMove& Move : Moves) Old.Add(Str(Known,Move.From));
		for (const FMove& Move : Moves) Known.RemoveField(Move.From);
		for (int32 I = 0; I < Moves.Num(); ++I)
		{
			if (Old[I].IsEmpty()) continue;
			// The edition is still the one that the scope has. It is installed once more, because what stands beside it can have
			// its name, such as a trigger, and what it names can have changed hands.
			FString Digits = Old[I];
			Old[I].Split(TEXT("."),&Digits,nullptr);
			Digits.RemoveFromStart(Again);
			const FRecord& Record = *Moves[I].Record;
			Known.SetStringField(Record.Id,Again + Digits + (Record.Life.IsEmpty() ? FString() : TEXT(".") + Record.Life));
		}
		return true;
	}

	/** The editor has deleted something and given its ID to something else. If the save still has it, it lives on under
	 * another name, and leaves as soon as nobody needs it any more. */
	static bool StepAside(FESGContext& C, const FKind& Kind, const FString& Id)
	{
		const FString Mark = MarkOf(C,Kind.Name,Id);
		if (Mark.IsEmpty()) return C.Fail(TEXT("name_taken"));
		FString Name;
		for (int32 I = 1; Name.IsEmpty(); ++I)
			if (const FString Free = Id.Left(56) + (I == 1 ? FString(TEXT("_old")) : FString::Printf(TEXT("_old_%d"),I)); !Kind.Has(*C.Root,Free) && !Defines(C,Kind.Name,Free)) Name = Free;
		if (!Kind.Rename(C,Id,Name)) return false;
		auto& Known = Marks(C,Kind.Name);
		Known.RemoveField(Id);
		Known.SetStringField(Name,Mark);
		return true;
	}

	/** Names first. All that is installed afterwards uses the new ones. */
	static bool RenameSome(FESGContext& C, const FContent& Content, int64& Budget)
	{
		for (bool bAlone = true;; bAlone = false)
		{
			const TArray<FMove> Moves = MovesOf(C,Content,false);
			if (Moves.IsEmpty()) return true;
			if (Budget <= 0) return false;
			// One whose new name is free. Without any, follow the names from one to the one that has it.
			TArray<FMove> Next;
			if (const FMove* Free = Moves.FindByPredicate([&](const FMove& Move) { return Move.IsFree(C); })) Next.Add(*Free);
			for (const FMove* At = Next.IsEmpty() ? &Moves[0] : nullptr; At;)
			{
				if (const int32 Ring = Next.IndexOfByPredicate([&](const FMove& Move) { return Move.Record == At->Record; }); Ring != INDEX_NONE) { Next.RemoveAt(0,Ring); break; }
				Next.Add(*At);
				At = Moves.FindByPredicate([Kind=At->Kind,Id=At->Record->Id](const FMove& Move) { return Move.Kind == Kind && Move.From == Id; });
				// Nobody who moves has the name. It belongs to something that the editor has no more.
				if (!At) Next.RemoveAt(0,Next.Num() - 1);
			}
			const FMove Last = Next.Last();
			const bool bLeftover = Next.Num() == 1 && !Last.IsFree(C);
			const FTry Done = Try(C,bAlone,[&] { return bLeftover ? StepAside(C,*Last.Kind,Last.Record->Id) : MoveAll(C,Next); });
			if (Done.bFull) return false;
			--Budget;
			if (!Done.bDone) for (const FMove& Move : Next) PassBy(C,Move,Done.Reason);
			else
			{
				TArray<FString> Ids;
				if (!bLeftover) for (const FMove& Move : Next) Ids.Add(Move.From);
				Ids.Add(Last.Record->Id);
				LookAgain(C,Content,Ids);
				if (!bLeftover) Tally(C,TEXT("renamed"),Next.Num());
			}
		}
	}

	/** Install these definitions. What is wrong with one never takes another one along. Returns how many of them, from the
	 * front, are settled. The rest waits for the next page. */
	static int32 InstallAll(FESGContext& C, const FKind& Kind, const TArray<const FRecord*>& All, bool& bAlone)
	{
		TArray<const FRecord*> Rest = All;
		int32 Size = Rest.Num();
		while (Rest.Num())
		{
			const TArray<const FRecord*> Part(Rest.GetData(),FMath::Clamp(Size,1,Rest.Num()));
			TArray<const TCHAR*> What;
			for (const FRecord* Record : Part) What.Add(!Find(Record->Kind)->Has(*C.Root,Record->Id) ? TEXT("installed") : MarkOf(C,Record->Kind,Record->Id) == Again + Record->Mark ? nullptr : TEXT("changed"));
			int32 At = INDEX_NONE;
			const FTry Done = Try(C,bAlone && Part.Num() == 1,[&] { return Kind.Install(C,Part,At); });
			if (Done.bDone)
			{
				for (int32 I = 0; I < Part.Num(); ++I)
				{
					Marks(C,Part[I]->Kind).SetStringField(Part[I]->Id,Part[I]->Mark);
					if (What[I]) Tally(C,What[I]);
				}
				Rest.RemoveAt(0,Part.Num());
				Size = Rest.Num();
				bAlone = false;
				continue;
			}
			if (Done.bFull)
			{
				// A plan that is full may still have room for fewer of them. Alone in a page, one that does not fit is refused.
				if (Part.Num() == 1 || !bAlone) return All.Num() - Rest.Num();
				Size = Part.Num() / 2;
				continue;
			}
			bAlone = false;
			const bool bKnown = Part.IsValidIndex(At);
			if (Part.Num() > 1 && !(bKnown && (At == 0 || Kind.bWhole)))
			{
				// First the good ones in front of it, or half of them when nobody knows which one it is.
				Size = bKnown ? At : Part.Num() / 2;
				continue;
			}
			const int32 Wrong = bKnown ? At : 0;
			Tell(C,Part[Wrong]->Find(Done.Where),Done.Reason,TEXT("refused"));
			Rest.RemoveAt(Wrong);
			Size = Rest.Num();
		}
		return All.Num();
	}

	static bool InstallSome(FESGContext& C, const FContent& Content, int64& Budget)
	{
		int32 At = Int(Progress(C),TEXT("at"));
		bool bAlone = true, bFull = false;
		while (At < Content.Records.Num() && !bFull)
		{
			// The next ones that this scope does not have yet, as far as they are installed in the same way.
			const FKind* Kind = nullptr;
			TArray<const FRecord*> Batch;
			TArray<int32> Places;
			TArray<TPair<int32,FNotice>> Wrong;
			int32 End = At;
			for (; End < Content.Records.Num(); ++End)
			{
				const FRecord& Record = Content.Records[End];
				if (MarkOf(C,Record.Kind,Record.Id) == Record.Mark) continue;
				const FKind* Next = Find(Record.Kind);
				if (!Next) continue;
				if (Kind && Next->Install != Kind->Install) break;
				if (const FString Name = Next->Rename ? HeldAs(C,Record) : Record.Id; Name != Record.Id)
				{
					// The scope has the ID from something else, or this definition still has its earlier name.
					const bool bTaken = Next->Has(*C.Root,Record.Id);
					if (bTaken && Name.IsEmpty()) Wrong.Emplace(End,FNotice{Record.Place,TEXT("name_taken")});
					if (bTaken || !Name.IsEmpty()) continue;
				}
				if (Kind && !Kind->bWhole && Batch.Num() >= PerAttempt) break;
				Kind = Next;
				FNotice Fault = Record.Refused;
				// A name that the file does not have can be one of the game.
				for (const auto& Need : Record.Needs)
				{
					if (!Fault.Reason.IsEmpty()) break;
					const FKind* Meant = Find(Need.Kind);
					if (!(Meant && Meant->Has(*C.Root,Need.Id)) && !(Need.Kind == TEXT("event") && !FESGContext::EventOwner(Need.Id).IsEmpty())) Fault = {Need.Place,TEXT("unknown_") + Need.Kind};
				}
				if (!Fault.Reason.IsEmpty()) { Wrong.Emplace(End,Fault); continue; }
				Batch.Add(&Record);
				Places.Add(End);
			}
			if (Wrong.Num() && Budget <= 0) break;
			if (Batch.Num())
			{
				if (Budget <= 0) break;
				const int32 Settled = InstallAll(C,*Kind,Batch,bAlone);
				bFull = Settled < Batch.Num();
				Budget -= FMath::Max(1,Settled / PerPiece);
				At = bFull ? Places[Settled] : End;
			}
			else At = End;
			// Once each. The next page begins at this place.
			for (const auto& Pair : Wrong) if (Pair.Key < At) Tell(C,Pair.Value.Place,Pair.Value.Reason,TEXT("refused"));
		}
		Progress(C).SetNumberField(TEXT("at"),At);
		return At >= Content.Records.Num();
	}

	/** Then what the editor has no more. Something that is still needed stays, and is tried again with the next opening. */
	static bool RemoveSome(FESGContext& C, const FContent& Content, int64& Budget)
	{
		TMap<FString,TSet<FString>> Known;
		for (const FRecord& Record : Content.Records) Known.FindOrAdd(Record.Kind).Add(Record.Id);
		// Something that could not get its new name has not gone.
		for (const FMove& Move : MovesOf(C,Content,true)) Known.FindOrAdd(Move.Record->Kind).Add(Move.From);
		const FString After = Str(Progress(C),TEXT("after"));
		const auto All = Kinds();
		bool bAlone = true, bPassed = After.IsEmpty();
		// Whoever was installed last goes first.
		for (int32 I = All.Num() - 1; I >= 0; --I)
		{
			const FString Name = All[I]->Name;
			const auto* Held_ = Held(*C.Root,TEXT("rules"),TEXT("content"),Name);
			if (!Held_) continue;
			TArray<FString> Gone;
			for (const auto& Pair : Held_->Values) if (!Known.FindRef(Name).Contains(FString(*Pair.Key))) Gone.Add(FString(*Pair.Key));
			Gone.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
			for (const FString& Id : Gone)
			{
				const FString Place = Name + TEXT("/") + Id;
				if (!bPassed) { bPassed = Place == After; continue; }
				if (!All[I]->Remove || !All[I]->Has(*C.Root,Id)) { Marks(C,Name).RemoveField(Id); continue; }
				if (Budget <= 0) return false;
				const FTry Done = Try(C,bAlone,[&] { return All[I]->Remove(C,Id); });
				if (Done.bFull) return false;
				--Budget;
				bAlone = false;
				if (Done.bDone && !All[I]->Has(*C.Root,Id)) { Marks(C,Name).RemoveField(Id); Tally(C,TEXT("removed")); }
				else
				{
					// Some can only be retired as long as somebody is bound to them.
					Tell(C,{Name,Id,Done.Where},Done.bDone ? TEXT("definition_in_use") : Done.Reason,TEXT("kept"));
					Progress(C).SetStringField(TEXT("after"),Place);
				}
			}
		}
		for (const FKind* Kind : All)
		{
			if (!Kind->Tidy) continue;
			const FTry Done = Try(C,bAlone,[&] { Kind->Tidy(C); return true; });
			if (Done.bFull) return false;
			if (!Done.bDone) Opening::Report(C,FString(TEXT("content/")) + Kind->Name,Done.Reason);
		}
		return true;
	}

	void Open(FESGContext& C, int64& Budget, bool& bMore)
	{
		const auto Content = For(C);
		if (!Content) return;
		using FPart = bool (*)(FESGContext&, const FContent&, int64&);
		static const TPair<const TCHAR*,FPart> Parts[] = {{TEXT("names"),&RenameSome},{TEXT("definitions"),&InstallSome},{TEXT("removals"),&RemoveSome}};
		if (Str(Progress(C),TEXT("name")) != Content->Name)
		{
			auto& Row = Progress(C);
			Row.Values.Reset();
			Row.SetStringField(TEXT("name"),Content->Name);
			Row.SetStringField(TEXT("part"),Parts[0].Key);
		}
		for (int32 I = 0; I < UE_ARRAY_COUNT(Parts); ++I)
		{
			if (Str(Progress(C),TEXT("part")) != Parts[I].Key) continue;
			if (!Parts[I].Value(C,*Content,Budget)) { bMore = true; return; }
			auto& Row = Progress(C);
			for (const TCHAR* Field : {TEXT("at"),TEXT("after"),TEXT("part"),TEXT("passed")}) Row.RemoveField(Field);
			if (I + 1 < UE_ARRAY_COUNT(Parts)) Row.SetStringField(TEXT("part"),Parts[I + 1].Key);
		}
	}

	void Describe(const FESGContext& C, FRow& Answer)
	{
		const auto Content = For(C);
		if (!Content || !Obj(Answer,TEXT("content")) || Content->Notices.IsEmpty()) return;
		Ensure(Answer,TEXT("content")).SetArrayField(TEXT("left_out"),Content->Summary());
	}
}
