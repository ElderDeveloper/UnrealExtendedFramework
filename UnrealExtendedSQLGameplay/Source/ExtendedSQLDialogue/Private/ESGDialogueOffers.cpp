// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

// What each member of a talk may answer right now, and how that differs from what the member was shown.
namespace ESG::Dialogue
{
	TArray<FString> Roster(const FJsonObject& S)
	{
		TArray<FString> Out;
		const auto* Members = Obj(S, TEXT("members"));
		if (!Members) return Out;
		ESG::JsonKeys(Members->Values, Out);
		Out.Sort([&](const FString& L, const FString& R)
		{
			const int64 A = Int(*Obj(*Members, L), TEXT("joined")), B = Int(*Obj(*Members, R), TEXT("joined"));
			return A != B ? A < B : L.Compare(R, ESearchCase::CaseSensitive) < 0;
		});
		return Out;
	}

	int64 EndsAt(const FJsonObject& S)
	{
		const FString Phase = Str(S, TEXT("phase")), Prior = Phase == TEXT("suspended") ? Str(S, TEXT("held")) : Phase;
		// The first release left the deadline of the last line behind when it opened a service or asked a payer. No clock
		// ran for either, and it does not begin to run because the world has a new version.
		return S.HasField(TEXT("opened")) || Prior == TEXT("waiting") ? Int(S, TEXT("ends_at")) : 0;
	}

	bool IsExpired(const FESGContext& C, const FJsonObject& S)
	{
		const int64 End = EndsAt(S);
		return End > 0 && C.Now >= End;
	}

	FString PausedBy(const FJsonObject& S)
	{
		const auto* Speakers = Obj(S, TEXT("speakers"));
		if (Speakers)
			for (const FString& Slot : World::SortedKeys(*Speakers))
				if (const auto& Bound = *Obj(*Speakers, Slot); Bool(Bound, TEXT("lost")) && Str(Bound, TEXT("on_loss")) == TEXT("wait")) return Slot;
		return {};
	}

	// Somebody with a voice in the present decision: no listener, and not only just arrived.
	static bool HasVoice(const FJsonObject& S, const FString& Player, const FJsonObject& M)
	{
		return !Bool(M, TEXT("observer")) && !IsRevoked(S, Player) && Int(M, TEXT("joined_at")) < Int(S, TEXT("step"));
	}

	bool MayDecide(const FJsonObject& S, const FJsonObject& N, const FString& Player, const FJsonObject& M)
	{
		return HasVoice(S, Player, M) && (Str(N, TEXT("decides"), TEXT("leader")) != TEXT("leader") || Str(S, TEXT("leader")) == Player);
	}

	bool CanDecide(const FJsonObject& S, const FJsonObject& N, const FString& Player, const FJsonObject& M)
	{
		return !Bool(M, TEXT("away")) && MayDecide(S, N, Player, M);
	}

	FTerms ReadTerms(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N)
	{
		FTerms Out;
		const auto* Members = Obj(S, TEXT("members"));
		for (const auto& Edge : Arr(N, TEXT("options")))
		{
			const FString Key = Edge->AsString();
			const auto* O = Obj(Nodes, Key);
			if (!O || !Members) continue;
			if (const auto* Price = Obj(*O, TEXT("price")))
			{
				// Nobody can agree for a payer who is not here. The option waits for that person.
				const FString Payer = Resolve(S, Str(*Price, TEXT("payer")));
				const auto* M = Obj(*Members, Payer);
				if (!M || Bool(*M, TEXT("away")) || !HasVoice(S, Payer, *M))
				{
					Out.Closed.Add(Key, TEXT("payer"));
					continue;
				}
				auto Term = MakeShared<FJsonObject>();
				Term->SetStringField(TEXT("payer"), Payer);
				if (Price->HasField(TEXT("amount")))
				{
					FString Reason;
					int64 Amount = 0;
					if (!ReadNumber(C, S, Price->TryGetField(TEXT("amount")), Payer, Amount, Reason) || Amount < 0 || Amount > MAX_int32)
					{
						Out.Closed.Add(Key, TEXT("price"));
						continue;
					}
					Term->SetStringField(TEXT("fact"), FactOf(*Price));
					Term->SetNumberField(TEXT("amount"), Amount);
				}
				Out.Prices->SetObjectField(Key, Term);
			}
			if (const auto Everyone = O->TryGetField(TEXT("all_when")))
			{
				// The way has to be open for the whole party. Where the author lets it split, one is enough.
				const auto* Term = Obj(*Out.Prices, Key);
				int32 Fit = 0, All = 0;
				bool bPays = true;
				for (const auto& Pair : Members->Values)
				{
					const auto& M = *Pair.Value->AsObject();
					if (Bool(M, TEXT("observer")) || IsRevoked(S, FString(*Pair.Key))) continue;
					FString Reason;
					const bool bFits = Decide(C, S, Everyone, FString(*Pair.Key), Reason) == EAnswer::Yes;
					++All;
					Fit += bFits;
					// Nobody pays for a way and is then left behind.
					if (Term && Str(*Term, TEXT("payer")) == FString(*Pair.Key)) bPays = bFits;
				}
				if (Bool(*O, TEXT("split")) ? !Fit || !bPays : Fit < All) Out.Closed.Add(Key, TEXT("group"));
			}
		}
		return Out;
	}

	/** Why somebody cannot take an option now. Empty for an open one. */
	static FString WhyClosed(FESGContext& C, const FJsonObject& S, const FTerms& Terms, const FString& Key, const FJsonObject& O, const FString& Player, const FString& Speaker)
	{
		if (const auto Only = O.TryGetField(TEXT("only")))
		{
			// Meant for somebody else. Not even a lock tells of it.
			const FValues Names = Only->Type == EJson::Array ? Only->AsArray() : FValues{Only};
			if (!Names.ContainsByPredicate([&](const FValue& V) { return Resolve(S, V->AsString()) == Player; })) return TEXT("only");
		}
		if (const auto* Closed = Terms.Closed.Find(Key)) return *Closed;
		FString Reason;
		if (const auto Answer = Passes(C, S, O, Player, Reason); Answer != EAnswer::Yes) return !Reason.IsEmpty() ? Reason : Answer == EAnswer::No ? FString(TEXT("condition")) : FString(TEXT("unknown"));
		if (!O.HasField(TEXT("cap"))) return {};
		const FString Per = Str(O, TEXT("per"), O.HasField(TEXT("memory")) ? TEXT("listener") : TEXT("session"));
		if (!KnowsHolder(S, Per, Speaker)) return TEXT("unknown_holder");
		// Behind a payment the answer belongs to the payer, so it is the payer who may have had enough of it.
		const auto* Term = Obj(*Terms.Prices, Key);
		return Counted(C, S, O, Key, Per, Term ? Str(*Term, TEXT("payer")) : Player, Speaker, TEXT("answered")) >= Int(O, TEXT("cap")) ? FString(TEXT("cap")) : FString();
	}

	FOffer ReadOffer(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N, const FTerms& Terms, const FString& Player, const FJsonObject& M, TMap<FString, FString>* Why)
	{
		FOffer Out;
		if (!CanDecide(S, N, Player, M)) return Out;
		const FString Speaker = PartnerOf(S, N);
		for (const auto& Edge : Arr(N, TEXT("options")))
		{
			const FString Key = Edge->AsString();
			const auto* O = Obj(Nodes, Key);
			if (!O) continue;
			const FString Reason = WhyClosed(C, S, Terms, Key, *O, Player, Speaker);
			if (Why) Why->Add(Key, Reason);
			if (Reason.IsEmpty()) Out.Edges.Add(Edge);
			// The reason speaks of the condition. An answer that was used up has another one, so it just goes.
			else if (Reason != TEXT("only") && O->HasField(TEXT("locked")) && (Reason != TEXT("cap") || (!O->HasField(TEXT("when")) && !O->HasField(TEXT("guard"))))) Out.Locked->SetStringField(Key, Str(*O, TEXT("locked")));
			else continue;
			if (!O->HasField(TEXT("words"))) continue;
			// A closed button shows its words as well, and so does the reason below it.
			FJsonObject Frozen;
			FreezeWords(C, S, Player, *O, Frozen);
			Out.Buttons->SetObjectField(Key, Clone(*Obj(Frozen, TEXT("words"))));
		}
		return Out;
	}

	bool ProposalStands(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N, const FTerms& Terms)
	{
		const FString Edge = Str(S, TEXT("proposal"));
		const auto* O = Obj(Nodes, Edge);
		const auto* Price = Obj(*Terms.Prices, Edge);
		const auto* Agreed = Obj(S, TEXT("terms"));
		const auto* Then = Agreed ? Obj(*Agreed, Edge) : nullptr;
		if (!O || !Price || Terms.Closed.Contains(Edge) || (Then && !SameRow(Then, Price))) return false;
		// The shop may have closed since, or somebody else took the last one. One who could still choose it is enough,
		// also one whose seat is only kept free for a while.
		const FString Speaker = PartnerOf(S, N);
		for (const auto& Pair : Obj(S, TEXT("members"))->Values)
			if (MayDecide(S, N, FString(*Pair.Key), *Pair.Value->AsObject()) && WhyClosed(C, S, Terms, Edge, *O, FString(*Pair.Key), Speaker).IsEmpty()) return true;
		return false;
	}

	bool AnyAnswer(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N)
	{
		// As if everybody were back.
		const auto Here = Share(S);
		for (const FString& Player : Roster(S)) if (Bool(*Obj(*Obj(S, TEXT("members")), Player), TEXT("away"))) Ensure(Ensure(*Here, TEXT("members")), Player).RemoveField(TEXT("away"));
		const bool bMenu = !Arr(N, TEXT("options")).IsEmpty();
		const auto Terms = ReadTerms(C, *Here, Nodes, N);
		for (const auto& Pair : Obj(*Here, TEXT("members"))->Values)
		{
			const auto& M = *Pair.Value->AsObject();
			if (bMenu ? ReadOffer(C, *Here, Nodes, N, Terms, FString(*Pair.Key), M).Edges.Num() > 0 : CanDecide(*Here, N, FString(*Pair.Key), M)) return true;
		}
		return false;
	}

	EBallot CountBallots(FESGContext& C, const FJsonObject& S, const FJsonObject& Nodes, const FJsonObject& N, bool bExpired, FString& Winner)
	{
		const bool bMenu = !Arr(N, TEXT("options")).IsEmpty();
		const FString Leader = Str(S, TEXT("leader"));
		TMap<FString, int32> Counts;
		TMap<FString, int64> Earliest;
		bool bCould = false, bWaits = false;
		for (const FString& Player : Roster(S))
		{
			const auto& M = *Obj(*Obj(S, TEXT("members")), Player);
			if (!CanDecide(S, N, Player, M)) continue;
			const auto& Edges = Arr(M, TEXT("edges"));
			const FString Vote = Str(M, TEXT("vote"));
			const bool bCan = !bMenu || Edges.Num() > 0;
			const bool bVoted = !Vote.IsEmpty() && (!bMenu || Edges.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Vote; }));
			bCould |= bCan;
			bWaits |= bCan && !bVoted;
			if (!bVoted) continue;
			++Counts.FindOrAdd(Vote);
			int64& Joined = Earliest.FindOrAdd(Vote, MAX_int64);
			Joined = Leader == Player ? 0 : FMath::Min(Joined, Int(M, TEXT("joined")));
		}
		if (!bExpired && (Counts.IsEmpty() || (bWaits && Str(N, TEXT("decides")) == TEXT("vote")))) return bCould || AnyAnswer(C, S, Nodes, N) ? EBallot::Open : EBallot::Nobody;
		for (const auto& Pair : Counts)
			if (Winner.IsEmpty() || Pair.Value > Counts[Winner] || (Pair.Value == Counts[Winner] && Earliest[Pair.Key] < Earliest[Winner])) Winner = Pair.Key;
		return Winner.IsEmpty() ? EBallot::Nobody : EBallot::Won;
	}

	bool SameRow(const FJsonObject* L, const FJsonObject* R)
	{
		const int32 A = L ? L->Values.Num() : 0, B = R ? R->Values.Num() : 0;
		if (A != B) return false;
		if (A)
			for (const auto& Pair : L->Values)
			{
				const auto Other = R->TryGetField(Pair.Key);
				if (!Other || !Same(*Pair.Value, *Other)) return false;
			}
		return true;
	}

	FChange Compared(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FTerms& Terms, const FOffer& Now, const FString& Player, const FJsonObject& M)
	{
		FChange Out;
		// Talks of the first saves had no snapshot of an offer.
		if (!M.HasField(TEXT("edges"))) return Out;
		const auto& Before = Arr(M, TEXT("edges"));
		Out.bAny = Before.Num() != Now.Edges.Num() || !SameRow(Obj(M, TEXT("locked")), &*Now.Locked);
		for (int32 I = 0; !Out.bAny && I < Before.Num(); ++I) Out.bAny = Before[I]->AsString() != Now.Edges[I]->AsString();
		const auto* Prices = Obj(S, TEXT("terms"));
		const auto* Buttons = Obj(M, TEXT("buttons"));
		for (const auto& Edge : Now.Edges)
		{
			const FString Key = Edge->AsString();
			const bool bPrice = Prices && !SameRow(Obj(*Prices, Key), Obj(*Terms.Prices, Key));
			if (bPrice || !SameRow(Buttons ? Obj(*Buttons, Key) : nullptr, Obj(*Now.Buttons, Key))) Out.Edges.Add(Key);
		}
		Out.bAny |= Out.Edges.Num() > 0;
		for (const auto& Lock : Now.Locked->Values) Out.bAny |= !SameRow(Buttons ? Obj(*Buttons, FString(*Lock.Key)) : nullptr, Obj(*Now.Buttons, FString(*Lock.Key)));
		// The words of a question are part of what is agreed to, unless the author names the ones that matter.
		const bool bListed = N.HasField(TEXT("terms"));
		const auto* Speech = Obj(M, TEXT("speech"));
		if (Speech && Speech->HasField(TEXT("words")) && (bListed || !Arr(N, TEXT("options")).IsEmpty()))
		{
			FJsonObject Fresh;
			// A word may also lose its value or get one that was missing before.
			auto Differs = [&](const FJsonObject* From, const FJsonObject* To)
			{
				if (From)
					for (const auto& Pair : From->Values)
					{
						if (bListed && !Arr(N, TEXT("terms")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == FString(*Pair.Key); })) continue;
						const auto Value = To ? To->TryGetField(Pair.Key) : nullptr;
						if (!Value || !Same(*Pair.Value, *Value)) return true;
					}
				return false;
			};
			SelectText(C, S, N, Str(S, TEXT("text")), Player, Fresh);
			const auto* Shown = Obj(*Speech, TEXT("words"));
			const auto* Present = Obj(Fresh, TEXT("words"));
			Out.bWords = Differs(Shown, Present) || Differs(Present, Shown);
		}
		Out.bAny |= Out.bWords;
		return Out;
	}

	bool Interrupted(FESGContext& C, const FJsonObject& S, const FJsonObject& N, FString& To)
	{
		// The way of an interrupt may be refused, for example by a full bag. It then rests a while and lets the talk go on.
		const auto* Skipped = Obj(S, TEXT("skipped"));
		const auto* Ways = Skipped && Int(S, TEXT("step")) == Int(*Skipped, TEXT("step")) ? Obj(*Skipped, TEXT("ways")) : nullptr;
		auto Rests = [&](const FString& Way) { const auto* Known = Ways ? Obj(*Ways, Way) : nullptr; return Known && C.Now < Int(*Known, TEXT("until")); };
		const FString Subject = Resolve(S, Str(N, TEXT("actor"), TEXT("@leader")));
		FString Reason;
		// A question without an answer never interrupts, and it never blocks anybody either.
		if (N.HasField(TEXT("interrupt")))
		{
			To = Str(N, TEXT("interrupt"));
			if (!Rests(To) && Passes(C, S, N, Subject, Reason) == EAnswer::Yes) return true;
		}
		for (const auto& V : Arr(N, TEXT("interrupts")))
		{
			const auto& Row = *V->AsObject();
			To = Str(Row, TEXT("to"));
			if (!Rests(To) && Passes(C, S, Row, Subject, Reason) == EAnswer::Yes) return true;
		}
		To.Reset();
		return false;
	}

	/** World time at which the first of the refused interrupts is tried again, or -1. */
	static int64 TriesAgain(const FJsonObject& S, int64 Now)
	{
		const auto* Skipped = Obj(S, TEXT("skipped"));
		const auto* Ways = Skipped && Int(*Skipped, TEXT("step")) == Int(S, TEXT("step")) ? Obj(*Skipped, TEXT("ways")) : nullptr;
		int64 First = -1;
		if (Ways)
			for (const auto& Way : Ways->Values)
				if (const int64 Until = Int(*Way.Value->AsObject(), TEXT("until")); Until > Now && (First < 0 || Until < First)) First = Until;
		return First;
	}

	int64 DueOf(FESGContext& C, const FJsonObject& S)
	{
		if (S.HasField(TEXT("begins_at")))
		{
			const auto* Before = Obj(S, TEXT("retry"));
			return FMath::Max(Int(S, TEXT("begins_at")), Before ? Int(*Before, TEXT("until")) : 0);
		}
		const FString Phase = Str(S, TEXT("phase"));
		const bool bLine = Phase == TEXT("waiting") || Phase == TEXT("confirming");
		if ((!bLine && Phase != TEXT("service")) || !ProviderAvailable(S)) return -1;
		int64 Due = EndsAt(S) > 0 ? EndsAt(S) : -1;
		const auto* Nodes = GraphPart(*C.Root, S, S, TEXT("nodes"));
		const auto* N = Nodes ? Obj(*Nodes, Str(S, TEXT("node"))) : nullptr;
		if (bLine && N && (Due < 0 || Due > C.Now))
		{
			FString To;
			const bool bInterrupts = Interrupted(C, S, *N, To);
			bool bNow = bInterrupts;
			if (!bNow)
			{
				const auto Terms = ReadTerms(C, S, *Nodes, *N);
				if (Phase == TEXT("confirming")) bNow = !ProposalStands(C, S, *Nodes, *N, Terms);
				else
				{
					if (N->HasField(TEXT("terms")) || !Arr(*N, TEXT("options")).IsEmpty())
						for (const auto& Pair : Obj(S, TEXT("members"))->Values)
						{
							const auto& M = *Pair.Value->AsObject();
							if (Bool(M, TEXT("away")) || !Compared(C, S, *N, Terms, ReadOffer(C, S, *Nodes, *N, Terms, FString(*Pair.Key), M), FString(*Pair.Key), M).bAny) continue;
							bNow = true;
							break;
						}
					// The last voter may be gone, or the last button closed, without an answer of anybody.
					FString Winner;
					if (!bNow && PausedBy(S).IsEmpty())
						if (const auto Ballot = CountBallots(C, S, *Nodes, *N, false, Winner); Ballot != EBallot::Open) bNow = Ballot == EBallot::Won || !N->HasField(TEXT("waits_for"));
				}
			}
			if (bNow)
			{
				// Due since the offers were made. A time that stands still shows the alarm whether its work changed anything.
				int64 Since = Int(S, TEXT("offered_at"));
				// Offers that go out of date faster than anybody can read them, because an author put a running clock
				// into the words, are renewed eight times in a second and then wait for the next one.
				const auto* Burst = Obj(S, TEXT("revised"));
				if (!bInterrupts && Burst && Int(*Burst, TEXT("count")) >= 8) Since = FMath::Max(Since, Int(*Burst, TEXT("at")) + 1000);
				Due = Due < 0 ? Since : FMath::Min(Due, Since);
			}
			if (const int64 Again = TriesAgain(S, C.Now); Again >= 0) Due = Due < 0 ? Again : FMath::Min(Due, Again);
		}
		// A page that failed waits before it is tried again.
		const auto* Retry = Obj(S, TEXT("retry"));
		return Due >= 0 && Retry ? FMath::Max(Due, Int(*Retry, TEXT("until"))) : Due;
	}

	using FRowPtr = TSharedPtr<FJsonObject>;

	/** The committed object behind a path of names, or null. */
	static FRowPtr RowAt(const FJsonObject& Root, const TArray<FString>& Path)
	{
		const FJsonObject* At = &Root;
		FRowPtr Found;
		for (const FString& Name : Path)
		{
			const auto* Slot = At ? At->Values.Find(*Name) : nullptr;
			Found = Slot && *Slot && (*Slot)->Type == EJson::Object ? (*Slot)->AsObject() : FRowPtr();
			At = Found.Get();
		}
		return Found;
	}

	/** What the offers and interrupts of one talk are read from. A committed row is never changed in place, so while
	 * all of these are the same objects the answer is the same too. */
	struct FSources
	{
		TArray<TArray<FString>> Paths;
		/** Wide: any row may matter. Events: also what has happened, which every commit adds to. */
		bool bWide = false, bEvents = false;

		void Add(TArray<FString> Path) { Paths.AddUnique(MoveTemp(Path)); }
		void Facts(const FString& Owner) { if (!Owner.IsEmpty()) for (const TCHAR* Family : {TEXT("facts"), TEXT("words")}) Add({TEXT("rules"), Family, Owner}); }

		/** Everything that an authored value asks. Subjects are the members who may be meant without a name. */
		void Scan(const FJsonObject& S, const FValue& V, const TArray<FString>& Subjects)
		{
			if (!V) return;
			if (V->Type == EJson::Array) for (const auto& Item : V->AsArray()) Scan(S, Item, Subjects);
			if (V->Type != EJson::Object) return;
			const auto& O = *V->AsObject();
			const FString Question = Str(O, TEXT("ask"));
			// Facts are the most common question. Others may read any row of any feature, and most of them the events too.
			static const TSet<FString> FactQuestions = {FString(), TEXT("rule_read"), TEXT("rule_fact"), TEXT("rule_word")}, Quiet = {TEXT("item_count"), TEXT("item_room"), TEXT("attribute_amount")};
			const FString Talk = Str(O, TEXT("session"));
			if (Question == TEXT("dialogue_times") || Question == TEXT("dialogue_visited"))
			{
				Add({TEXT("dialogue"), TEXT("heard")});
				// Without a session it asks about this talk, whose own row is looked at anyway.
				if (!Talk.IsEmpty()) for (const TCHAR* Family : {TEXT("sessions"), TEXT("finished")}) Add({TEXT("dialogue"), Family, Talk});
			}
			else if (!FactQuestions.Contains(Question))
			{
				bWide = true;
				bEvents |= !Quiet.Contains(Question);
			}
			else if (!Question.IsEmpty() || O.HasField(TEXT("key")) || O.HasField(TEXT("fact")))
			{
				// A value of the talk can stand for the fact, and then it may be any.
				const FString Owner = Str(O, TEXT("owner"));
				if (FactOf(O).IsEmpty() || Owner == TEXT("@member") || (O.HasField(TEXT("owner")) && Owner.IsEmpty())) bWide = true;
				else if (!Owner.IsEmpty() && Owner != TEXT("@issuer")) Facts(Resolve(S, Owner));
				else for (const FString& Subject : Subjects) Facts(Subject);
				Add({TEXT("rules"), TEXT("fact_types")});
			}
			// A question about each member of a group.
			if (O.HasField(TEXT("each"))) bWide = true;
			for (const auto& Pair : O.Values) Scan(S, Pair.Value, Subjects);
		}
	};

	static FSources SourcesOf(const FJsonObject& Root, const FJsonObject& S)
	{
		FSources Out;
		const auto* Nodes = GraphPart(Root, S, S, TEXT("nodes"));
		const auto* N = Nodes ? Obj(*Nodes, Str(S, TEXT("node"))) : nullptr;
		if (S.HasField(TEXT("dialogue"))) Out.Add({TEXT("dialogue"), TEXT("catalog"), Str(S, TEXT("dialogue"))});
		if (!N) return Out;
		auto Subjects = Roster(S);
		if (N->HasField(TEXT("actor"))) Subjects.AddUnique(Resolve(S, Str(*N, TEXT("actor"))));
		Out.Scan(S, MakeShared<FJsonValueObject>(MakeShared<FJsonObject>(*N)), Subjects);
		for (const auto& Edge : Arr(*N, TEXT("options")))
			if (const auto* O = Obj(*Nodes, Edge->AsString()))
			{
				Out.Scan(S, MakeShared<FJsonValueObject>(MakeShared<FJsonObject>(*O)), Subjects);
				if (O->HasField(TEXT("cap"))) Out.Add({TEXT("dialogue"), TEXT("heard")});
			}
		if (Out.bWide)
			for (const auto& Module : Root.Values)
			{
				// Every commit writes the event history of Rules. Nothing else of it is that restless.
				if (FString(*Module.Key) != TEXT("rules")) Out.Add({FString(*Module.Key)});
				else if (Module.Value->Type == EJson::Object)
					for (const auto& Family : Module.Value->AsObject()->Values)
						if (Family.Value->Type == EJson::Object && FString(*Family.Key) != TEXT("history")) Out.Add({FString(*Module.Key), FString(*Family.Key)});
			}
		return Out;
	}

	/** The last look at one talk. */
	struct FGlance
	{
		TWeakPtr<FJsonObject> Talk;
		TArray<TPair<TArray<FString>, TWeakPtr<FJsonObject>>> Read;
		/** How many parts the world had when any of them could matter. A new one, such as the first group, has no row here yet. */
		int32 Parts = 0;
		int64 Due = -1, Until = MAX_int64;

		static int32 PartsOf(const FJsonObject& Root)
		{
			const auto* Rules = Obj(Root, TEXT("rules"));
			return Root.Values.Num() * 1024 + (Rules ? Rules->Values.Num() : 0);
		}

		bool Holds(const FRowPtr& Row, const FJsonObject& Root, int64 Now) const
		{
			if (Talk.Pin() != Row || Now >= Until || (Parts && Parts != PartsOf(Root))) return false;
			for (const auto& Pair : Read) if (RowAt(Root, Pair.Key) != Pair.Value.Pin()) return false;
			return true;
		}
	};

	int64 NextLook(const FJsonObject& Root, int64 Now)
	{
		int64 First = NextLine(Root);
		const auto* State = Obj(Root, TEXT("dialogue"));
		const auto* Sessions = State ? Obj(*State, TEXT("sessions")) : nullptr;
		if (!Sessions || Sessions->Values.IsEmpty()) return First;
		// This runs after every commit of the world, whoever made it. A talk is read again only when its own rows, or
		// rows on which its offers depend, are other ones than the last time.
		static TMap<const FJsonObject*, FGlance> Glances;
		if (Glances.Num() > 64 + 2 * Sessions->Values.Num())
			for (auto It = Glances.CreateIterator(); It; ++It) if (!It->Value.Talk.IsValid()) It.RemoveCurrent();
		TSharedPtr<FJsonObject> Shared;
		for (const auto& Pair : Sessions->Values)
		{
			const FRowPtr Row = Pair.Value->AsObject();
			const auto* Last = IsInGameThread() ? Glances.Find(Row.Get()) : nullptr;
			int64 Due = -1;
			if (Last && Last->Holds(Row, Root, Now)) Due = Last->Due;
			else
			{
				if (!Shared) Shared = Share(Root);
				FESGContext C;
				C.Root = Shared.ToSharedRef();
				C.Now = Now;
				C.Issuer = TEXT("alarm");
				Due = DueOf(C, *Row);
				// An answer that follows the clock or the engine can change without any row, and so can a generator.
				const auto Sources = SourcesOf(Root, *Row);
				if (IsInGameThread() && !Sources.bEvents && !C.bLiveQuestion && !Row->HasField(TEXT("generator_contract")))
				{
					FGlance Glance;
					Glance.Talk = Row;
					Glance.Due = Due;
					Glance.Parts = Sources.bWide ? FGlance::PartsOf(Root) : 0;
					for (const auto& Path : Sources.Paths) Glance.Read.Emplace(Path, RowAt(Root, Path));
					// A rejected interrupt, a pause and a burst end with time alone.
					if (const int64 Again = TriesAgain(*Row, Now); Again >= 0) Glance.Until = Again;
					for (const TCHAR* Field : {TEXT("retry"), TEXT("revised")})
						if (const auto* Rest = Obj(*Row, Field))
							if (const int64 Until = Rest->HasField(TEXT("until")) ? Int(*Rest, TEXT("until")) : Int(*Rest, TEXT("at")) + 1000; Until > Now) Glance.Until = FMath::Min(Glance.Until, Until);
					Glances.Add(Row.Get(), MoveTemp(Glance));
				}
			}
			if (Due >= 0 && (First < 0 || Due < First)) First = Due;
		}
		return First;
	}
}
