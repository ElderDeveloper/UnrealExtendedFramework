// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

// The way of a talk through its graph, and the decision of a group in front of a line.
namespace ESG::Dialogue
{
	static constexpr int32 KeptRolls = 64;

	void Announce(const FTalk& T, const FString& Name, const FString& Player, const FString& Subject, const TPair<FString, FString>& More)
	{
		const auto& S = *FindTalk(*T.C.Root, T.Key);
		FJsonObject Payload;
		Payload.SetStringField(TEXT("session"), T.Key);
		Payload.SetStringField(TEXT("actor"), Player);
		Payload.SetStringField(TEXT("subject"), Subject);
		Payload.SetNumberField(TEXT("step"), Int(S, TEXT("step")));
		if (S.HasField(TEXT("dialogue"))) Payload.SetStringField(TEXT("dialogue"), Str(S, TEXT("dialogue")));
		// Whom the players talk to. With several speakers the author marks the main one.
		if (const FString Slot = MainSpeaker(S); !Slot.IsEmpty()) Payload.SetStringField(TEXT("speaker"), SpeakerId(S, Slot));
		if (!More.Key.IsEmpty()) Payload.SetStringField(More.Key, More.Value);
		T.C.Emit(Name, Payload);
	}

	bool Publish(FTalk& T, bool bAll)
	{
		auto& C = T.C;
		auto& S = T.Row();
		const auto& Nodes = T.Nodes();
		const auto* N = T.Node();
		if (!N) return T.Break(TEXT("missing_node"));
		const auto Terms = ReadTerms(C, S, Nodes, *N);
		const int64 Number = Int(S, TEXT("offer")) + 1;
		bool bChanged = bAll;
		auto& Members = Ensure(S, TEXT("members"));
		for (const FString& Player : Roster(S))
		{
			auto& M = Ensure(Members, Player);
			if (Bool(M, TEXT("away")))
			{
				// A seat that is only kept free keeps its offer and its ballot too. Behind a new line there is nothing to keep.
				if (!bAll) continue;
				for (const TCHAR* Field : {TEXT("vote"), TEXT("edges"), TEXT("locked"), TEXT("buttons"), TEXT("speech")}) M.RemoveField(Field);
				M.SetNumberField(TEXT("offer"), Number);
				continue;
			}
			const auto Now = ReadOffer(C, S, Nodes, *N, Terms, Player, M);
			const auto Change = bAll ? FChange() : Compared(C, S, *N, Terms, Now, Player, M);
			if (!bAll && !Change.bAny && M.HasField(TEXT("edges")) && M.HasField(TEXT("speech"))) continue;
			const FString Vote = Str(M, TEXT("vote"));
			const bool bHolds = !bAll && !Change.bWords && !Change.Edges.Contains(Vote) &&
				(Now.Edges.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Vote; }) || Arr(*N, TEXT("options")).IsEmpty());
			if (!bHolds) M.RemoveField(TEXT("vote"));
			M.SetArrayField(TEXT("edges"), Now.Edges);
			for (const auto& Part : {TPair<const TCHAR*, TSharedRef<FJsonObject>>(TEXT("locked"), Now.Locked), TPair<const TCHAR*, TSharedRef<FJsonObject>>(TEXT("buttons"), Now.Buttons)})
				if (Part.Value->Values.Num()) M.SetObjectField(Part.Key, Part.Value);
				else M.RemoveField(Part.Key);
			if (bAll || Change.bWords || !M.HasField(TEXT("speech")))
			{
				auto Frozen = MakeShared<FJsonObject>();
				SelectText(C, S, *N, Str(S, TEXT("text")), Player, *Frozen);
				M.SetObjectField(TEXT("speech"), Frozen);
			}
			if (!bAll && !Change.bAny) continue;
			M.SetNumberField(TEXT("offer"), Number);
			bChanged = true;
		}
		// An option that waits for its payer keeps the price at which it was offered. Whoever comes back compares with that.
		if (const auto* Before = bAll ? nullptr : Obj(S, TEXT("terms")))
			for (const auto& Pair : Before->Values) if (!Terms.Prices->HasField(Pair.Key)) Terms.Prices->SetField(Pair.Key, Pair.Value);
		if (Terms.Prices->Values.Num()) S.SetObjectField(TEXT("terms"), Terms.Prices);
		else S.RemoveField(TEXT("terms"));
		if (!bChanged) return C.Error.IsEmpty();
		S.SetNumberField(TEXT("offer"), Number);
		S.SetNumberField(TEXT("offered_at"), C.Now);
		if (bAll) return C.Error.IsEmpty();
		auto& Burst = Ensure(S, TEXT("revised"));
		const bool bSoon = Burst.HasField(TEXT("at")) && C.Now - Int(Burst, TEXT("at")) < 1000;
		if (!bSoon) Burst.SetNumberField(TEXT("at"), C.Now);
		Burst.SetNumberField(TEXT("count"), bSoon ? Int(Burst, TEXT("count")) + 1 : 1);
		Announce(T, TEXT("dialogue_revised"), Str(S, TEXT("leader")), Str(S, TEXT("node")));
		return C.Error.IsEmpty();
	}

	bool OfferStands(const FTalk& T, const FString& Player)
	{
		auto& C = T.C;
		const auto& S = *FindTalk(*C.Root, T.Key);
		const auto* N = T.Node();
		const auto* M = Obj(*Obj(S, TEXT("members")), Player);
		if (!N || !M || !M->HasField(TEXT("edges")) || !M->HasField(TEXT("speech"))) return false;
		const auto Terms = ReadTerms(C, S, T.Nodes(), *N);
		return !Compared(C, S, *N, Terms, ReadOffer(C, S, T.Nodes(), *N, Terms, Player, *M), Player, *M).bAny;
	}

	bool SomebodyThinks(const FTalk& T)
	{
		const auto& S = *FindTalk(*T.C.Root, T.Key);
		const auto* N = T.Node();
		if (N)
			for (const auto& Pair : Obj(S, TEXT("members"))->Values)
				if (const auto& M = *Pair.Value->AsObject(); !M.HasField(TEXT("vote")) && !Arr(M, TEXT("edges")).IsEmpty() && CanDecide(S, *N, FString(*Pair.Key), M)) return true;
		return false;
	}

	bool Renew(FTalk& T)
	{
		auto& S = T.Row();
		if (Str(S, TEXT("phase")) == TEXT("waiting")) return Publish(T, true);
		const int64 Number = Int(S, TEXT("offer")) + 1;
		S.SetNumberField(TEXT("offer"), Number);
		S.SetNumberField(TEXT("offered_at"), T.C.Now);
		for (const FString& Player : Roster(S))
		{
			auto& Member = Ensure(Ensure(S, TEXT("members")), Player);
			Member.SetNumberField(TEXT("offer"), Number);
			Member.RemoveField(TEXT("vote"));
		}
		return true;
	}

	/** Choose the text that a line says now. */
	static bool ChooseText(FTalk& T, const FString& Key, const FJsonObject& N)
	{
		auto& C = T.C;
		auto& S = T.Row();
		FString Text = Str(N, TEXT("text")), Reason;
		if (!Arr(N, TEXT("variants")).IsEmpty())
		{
			const FString Subject = Resolve(S, Str(N, TEXT("actor"), TEXT("@leader"))), Per = Str(N, TEXT("per"));
			const FString Holder = Per.IsEmpty() ? Per : HolderRow(S, Per, Subject, PartnerOf(S, N)), Memory = MemoryOf(S, N, Key);
			bool bPicked = false;
			if (!Holder.IsEmpty() && !Memory.IsEmpty())
			{
				// The round goes on in the next talk of the same holder.
				auto& State = C.State(TEXT("dialogue"));
				auto& Deck = Ensure(Ensure(Ensure(State, TEXT("shuffle")), Holder), MemoryKey(State, Memory));
				if (!Deck.HasField(TEXT("seed"))) Deck.SetNumberField(TEXT("seed"), FreshSeed(C, FJsonObject(), Holder + TEXT("|") + Memory));
				bPicked = PickText(C, S, N, Subject, {Deck, TEXT("deck"), Deck, TEXT("previous"), [&](int32 Bound) { return DrawFrom(Deck, Bound); }}, Text, Reason);
			}
			else
			{
				const FString Deck = NodeKey(S, Key);
				auto& Left = Ensure(S, TEXT("decks"));
				auto& Last = Ensure(S, TEXT("previous"));
				bPicked = PickText(C, S, N, Subject, {Left, Deck, Last, Deck, [&](int32 Bound) { return Draw(C, S, TEXT("text"), Bound); }}, Text, Reason);
			}
			if (!bPicked) return T.Break(Reason);
		}
		S.SetStringField(TEXT("text"), Text);
		return true;
	}

	/** A line that has nothing to say now is passed over, if the author allows it. A menu opens without a text. */
	static bool IsPassedOver(FTalk& T, const FJsonObject& N)
	{
		return Bool(N, TEXT("optional")) && N.HasField(TEXT("next")) && Str(T.Row(), TEXT("text")).IsEmpty();
	}
	static bool ShowLine(FTalk& T, const FJsonObject& N)
	{
		auto& S = T.Row();
		S.SetStringField(TEXT("phase"), TEXT("waiting"));
		const int64 Timeout = Int(N, TEXT("timeout"));
		S.SetNumberField(TEXT("ends_at"), Timeout > 0 ? T.C.Now + Timeout : 0);
		return Publish(T, true) && MindSpeakers(T);
	}

	void RefreshText(FTalk& T)
	{
		auto& S = T.Row();
		const auto* N = T.Node();
		if (!N) return;
		const FString Text = Str(S, TEXT("text"));
		const auto& Variants = Arr(*N, TEXT("variants"));
		bool bSays = Variants.IsEmpty() ? Text == Str(*N, TEXT("text")) : Text == Str(*N, TEXT("fallback"));
		for (const auto& V : Variants) bSays |= Text == (World::AsRow(V) ? Str(*World::AsRow(V), TEXT("text")) : V->AsString());
		for (const FString& Player : Roster(S))
		{
			auto& M = Ensure(Ensure(S, TEXT("members")), Player);
			M.RemoveField(TEXT("speech"));
			// Nobody has answered the question that is asked now.
			if (!bSays) M.RemoveField(TEXT("vote"));
		}
		if (!bSays) ChooseText(T, Str(S, TEXT("node")), *N);
	}

	static bool RollDice(FTalk& T, const FString& Key, const FJsonObject& N, FString& To)
	{
		auto& C = T.C;
		auto& S = T.Row();
		const FString Actor = Resolve(S, Str(N, TEXT("actor"), TEXT("@leader")));
		int64 Bonus = 0, Threshold = 10;
		for (auto& Part : {TPair<const TCHAR*, int64*>(TEXT("bonus"), &Bonus), TPair<const TCHAR*, int64*>(TEXT("threshold"), &Threshold)})
		{
			FString Reason;
			if (!N.HasField(Part.Key) || ReadNumber(C, S, N.TryGetField(Part.Key), Actor, *Part.Value, Reason)) continue;
			return Reason == TEXT("unknown") ? C.Fail(Reason) : T.Break(Reason);
		}
		const int32 Sides = Int(N, TEXT("die"), 20), Die = Draw(C, S, TEXT("die"), Sides) + 1;
		const bool bPassed = Die + Bonus >= Threshold;
		const int64 Step = Int(S, TEXT("step"));
		auto& Rolls = Ensure(S, TEXT("rolls"));
		auto& Roll = Ensure(Rolls, LexToString(Step));
		Roll.SetStringField(TEXT("session"), T.Key);
		if (S.HasField(TEXT("dialogue"))) Roll.SetStringField(TEXT("dialogue"), Str(S, TEXT("dialogue")));
		Roll.SetStringField(TEXT("actor"), Actor);
		Roll.SetStringField(TEXT("subject"), Key);
		Roll.SetNumberField(TEXT("step"), Step);
		Roll.SetNumberField(TEXT("die"), Die);
		if (Sides != 20) Roll.SetNumberField(TEXT("sides"), Sides);
		Roll.SetNumberField(TEXT("bonus"), Bonus);
		Roll.SetNumberField(TEXT("threshold"), Threshold);
		Roll.SetBoolField(TEXT("passed"), bPassed);
		if (N.HasField(TEXT("save_as"))) Ensure(S, TEXT("locals")).SetNumberField(Str(N, TEXT("save_as")), Die);
		C.Emit(TEXT("dialogue_rolled"), Roll);
		if (!Arr(N, TEXT("reveal")).IsEmpty())
		{
			// What the players may see of it, and nothing else.
			auto Shown = MakeShared<FJsonObject>();
			Shown->SetNumberField(TEXT("step"), Step);
			for (const auto& Part : Arr(N, TEXT("reveal")))
				if (Part->AsString() == TEXT("total")) Shown->SetNumberField(TEXT("total"), Die + Bonus);
				else Shown->SetField(Part->AsString(), Roll.TryGetField(Part->AsString()));
			S.SetObjectField(TEXT("roll"), Shown);
		}
		// The event log holds every draw. A talk that rolls in a loop keeps only the last ones itself.
		while (Rolls.Values.Num() > KeptRolls)
		{
			int64 First = MAX_int64;
			for (const auto& Pair : Rolls.Values) First = FMath::Min(First, FCString::Atoi64(*Pair.Key));
			Rolls.RemoveField(LexToString(First));
		}
		To = Str(N, bPassed ? TEXT("yes") : TEXT("no"));
		return true;
	}

	/** A mistake of the graph that every answer would meet again, unlike a full bag or an empty purse. */
	static bool IsMistake(const FString& Reason)
	{
		for (const TCHAR* Sign : {TEXT("missing_handler_"), TEXT("unknown_argument_"), TEXT("invalid_argument_"), TEXT("missing_argument_"), TEXT("unbound_role_")})
			if (Reason.StartsWith(Sign, ESearchCase::CaseSensitive)) return true;
		return Reason == TEXT("missing_local") || Reason == TEXT("invalid_step") || Reason == TEXT("invalid_test") || Reason == TEXT("unknown_question") ||
			Reason == TEXT("mixed_operator") || Reason == TEXT("invalid_condition") || Reason == TEXT("missing_comparison") || Reason == TEXT("comparison_type");
	}

	static void BeginService(FTalk& T, const FJsonObject& N)
	{
		auto& S = T.Row();
		S.SetStringField(TEXT("phase"), TEXT("service"));
		for (const TCHAR* Field : {TEXT("dispatch"), TEXT("receipt"), TEXT("receipt_for"), TEXT("result"), TEXT("reason"), TEXT("buyer"), TEXT("kept_ends_at")}) S.RemoveField(Field);
		S.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")) + 1);
		S.SetStringField(TEXT("operation"), Str(N, TEXT("operation")));
		const int64 Timeout = Int(N, TEXT("timeout"));
		S.SetNumberField(TEXT("ends_at"), Timeout > 0 ? T.C.Now + Timeout : 0);
		for (const FString& Player : Roster(S)) Ensure(Ensure(S, TEXT("members")), Player).SetNumberField(TEXT("offer"), Int(S, TEXT("offer")));
	}

	/** The host wrote the steps of a graph, so they run with its rights, whoever pressed the button. They belong to the
	 * player who made the decision. rights:player keeps them inside the limits of a player's own request. */
	static bool RunStep(FTalk& T, const FJsonObject& N, FString& To, bool& bWaits)
	{
		auto& C = T.C;
		const auto& S = T.Row();
		const FString Actor = Resolve(S, Str(N, TEXT("actor"), TEXT("@chooser")));
		// A business route requires evidence now. A plan failure always aborts the move.
		FString Reason;
		const auto Allowed = Passes(C, S, N, Actor, Reason);
		if (!Reason.IsEmpty()) return T.Break(Reason);
		if (Allowed == EAnswer::Unknown) return C.Fail(TEXT("unknown"));
		if (Allowed == EAnswer::No)
		{
			To = Str(N, TEXT("refused"));
			return !To.IsEmpty() || C.Fail(TEXT("step_refused"));
		}
		To = Str(N, TEXT("next"));
		if (N.HasField(TEXT("service")))
		{
			bWaits = true;
			BeginService(T, N);
			return MindSpeakers(T);
		}
		FValue Work = N.TryGetField(TEXT("actions"));
		if (!Work || Work->Type != EJson::Array || Work->AsArray().IsEmpty()) return true;
		if (!Bind(C, S, Work)) return T.Break(C.Error);
		{
			TGuardValue<FString> Issuer(C.Issuer, Actor);
			TGuardValue<bool> Rights(C.bResolvedIntent, Str(N, TEXT("rights")) == TEXT("player"));
			// A chance inside the step belongs to this place of the talk. Another request cannot draw it again.
			TGuardValue<FString> Occurrence(C.Request, PlaceOf(S));
			TGuardValue<uint32> Draws(C.Slot, 2166136261u);
			if (Bool(N, TEXT("try")))
			{
				// The talk goes another way when a step is refused, and nothing of the steps was done. A mistake of the author
				// or a plan without room is no answer.
				FString Refusal;
				if (C.Attempt([&] { return Actions(C, Work->AsArray()); }, Refusal)) return ProviderAvailable(T.Row()) || C.Fail(TEXT("dialogue_suspended"));
				T.bBroken |= IsMistake(Refusal);
				if (T.bBroken || IsNotNow(Refusal, false)) return C.Fail(Refusal);
				To = Str(N, TEXT("refused"));
				return true;
			}
			if (!Actions(C, Work->AsArray()))
			{
				T.bBroken |= IsMistake(C.Error);
				return false;
			}
		}
		return ProviderAvailable(T.Row()) || C.Fail(TEXT("dialogue_suspended"));
	}

	static void Complete(FTalk& T, const FString& Outcome, const FJsonObject& End, const FString& Node);

	static bool Walk(FTalk& T, FString Key)
	{
		auto& C = T.C;
		{
			auto& S = T.Row();
			S.SetStringField(TEXT("phase"), TEXT("moving"));
			for (const TCHAR* Field : {TEXT("said"), TEXT("roll"), TEXT("proposal"), TEXT("skipped"), TEXT("terms"), TEXT("retry"), TEXT("revised"), TEXT("kept_ends_at")}) S.RemoveField(Field);
		}
		for (int32 Hop = 0; Hop < MaxHops; ++Hop)
		{
			auto& S = T.Row();
			const auto Found = T.Nodes().TryGetField(Key);
			if (!World::AsRow(Found)) return T.Break(TEXT("missing_node"));
			// Hold the node. The steps of a graph may replace the rows around it.
			const TSharedPtr<FJsonObject> Held = Found->AsObject();
			const auto& N = *Held;
			const FString Name = NodeKey(S, Key), Type = Str(N, TEXT("type")), Leader = Str(S, TEXT("leader"));
			T.Path.Add(Name);
			S.SetStringField(TEXT("node"), Key);
			S.SetNumberField(TEXT("step"), Int(S, TEXT("step")) + 1);
			auto& Visits = Ensure(S, TEXT("visits"));
			Visits.SetNumberField(Name, Int(Visits, Name) + 1);
			const bool bPlain = Type != TEXT("line") && Type != TEXT("option") && Type != TEXT("end");
			// Nobody may stand in for a missing person, or a check would look at the wrong one.
			if (bPlain && N.HasField(TEXT("actor")) && Resolve(S, Str(N, TEXT("actor"))).IsEmpty()) return T.Break(TEXT("unbound_role_") + Str(N, TEXT("actor")).Mid(1));
			if (bPlain && N.HasField(TEXT("memory")))
			{
				const FString Per = Str(N, TEXT("per"), TEXT("listener"));
				for (const FString& Player : Roster(S))
				{
					if (Bool(*Obj(*Obj(S, TEXT("members")), Player), TEXT("observer"))) continue;
					CountUp(T, N, Key, Per, Player, FString(), TEXT("visit"));
					if (Per != TEXT("listener")) break;
				}
			}
			if (Type == TEXT("line"))
			{
				if (!Arr(N, TEXT("options")).IsEmpty() && !N.HasField(TEXT("waits_for")) && !AnyAnswer(C, S, T.Nodes(), N))
				{
					if (!N.HasField(TEXT("empty"))) return Close(T, TEXT("no_choices"));
					Key = Str(N, TEXT("empty"));
					continue;
				}
				if (!ChooseText(T, Key, N)) return false;
				if (!IsPassedOver(T, N)) return ShowLine(T, N);
				Key = Str(N, TEXT("next"));
				continue;
			}
			if (Type == TEXT("end"))
			{
				if (N.HasField(TEXT("next")) || N.HasField(TEXT("dialogue")))
				{
					if (!TurnPage(T, N, Key)) return false;
				}
				else if (Arr(S, TEXT("frames")).IsEmpty() || Bool(N, TEXT("leaves"))) return Close(T, Str(N, TEXT("outcome"), Key), &N, Key);
				else
				{
					// Another dialogue that was called has come to its end, although the talk goes on.
					const auto* Caller = World::AsRow(Arr(S, TEXT("frames")).Last());
					if (Bool(N, TEXT("complete")) && Caller && Str(*Caller, TEXT("dialogue")) != Str(S, TEXT("dialogue"))) Complete(T, Str(N, TEXT("outcome"), Key), N, Key);
					if (!Return(T, N, Key)) return false;
				}
				continue;
			}
			if (Type == TEXT("option") && N.HasField(TEXT("says")))
			{
				// The chosen reply is spoken once, on the way to the next line.
				const FString Chooser = Str(S, TEXT("chooser"), Leader), Text = Str(N, TEXT("says"));
				auto Said = MakeShared<FJsonObject>();
				Said->SetNumberField(TEXT("step"), Int(S, TEXT("step")));
				Said->SetStringField(TEXT("player"), Chooser);
				Said->SetStringField(TEXT("text"), Text);
				FreezeWords(C, S, Chooser, N, *Said);
				if (const auto* Texts = GraphPart(*C.Root, S, S, TEXT("texts")); Texts && Said->HasField(TEXT("words")))
				{
					// Everybody hears the reply. The button may have shown its owner more than that.
					TSet<FString> Names, Numbers;
					const auto* Languages = Obj(*Texts, Text);
					if (Languages) PatternNames(Str(*Languages, TEXT("en")), Names, Numbers);
					auto& Words = Ensure(*Said, TEXT("words"));
					for (const FString& Word : World::SortedKeys(Words)) if (Languages && !Names.Contains(Word)) Words.RemoveField(Word);
					if (Words.Values.IsEmpty()) Said->RemoveField(TEXT("words"));
				}
				if (const auto* Shows = Obj(N, TEXT("shows"))) Said->SetObjectField(TEXT("shows"), Cues(C, S, *Shows));
				// The way may lead straight into another dialogue, which knows nothing of this text.
				for (const TCHAR* Field : {TEXT("dialogue"), TEXT("version")}) if (const auto V = S.TryGetField(Field)) Said->SetField(Field, V);
				S.SetObjectField(TEXT("said"), Said);
			}
			if (Type == TEXT("roll"))
			{
				if (!RollDice(T, Key, N, Key)) return false;
				continue;
			}
			if (Type == TEXT("check"))
			{
				if (N.HasField(TEXT("tests")))
				{
					FString To = Str(N, TEXT("no"));
					if (!Route(T, N, TEXT("tests"), To)) return false;
					// The author named every answer that the question could give. This was another one.
					if (To.IsEmpty()) return T.Break(TEXT("unexpected_answer"));
					Key = To;
					continue;
				}
				FString Reason;
				const auto Answer = Passes(C, S, N, Resolve(S, Str(N, TEXT("actor"), TEXT("@leader"))), Reason);
				if (!Reason.IsEmpty()) return T.Break(Reason);
				if (Answer == EAnswer::Unknown) return C.Fail(TEXT("unknown"));
				Key = Str(N, Answer == EAnswer::Yes ? TEXT("yes") : TEXT("no"));
				continue;
			}
			if (Type == TEXT("call"))
			{
				if (!Enter(T, N, Key)) return false;
				continue;
			}
			if (Type == TEXT("step"))
			{
				bool bWaits = false;
				FString To;
				if (!RunStep(T, N, To, bWaits)) return false;
				// The steps of others may have done anything, but this talk still has to be the one that moves.
				if (const auto* Own = FindTalk(*C.Root, T.Key); !Own || (Str(*Own, TEXT("phase")) != TEXT("moving") && !bWaits)) return C.Fail(TEXT("dialogue_busy"));
				if (bWaits) return true;
				Key = To;
				continue;
			}
			Key = Str(N, TEXT("next"));
		}
		return T.Break(TEXT("dialogue_hop_limit"));
	}

	bool Turn(FTalk& T, const FString& To, const FString& Chooser)
	{
		T.Row().SetStringField(TEXT("chooser"), Chooser.IsEmpty() ? Str(T.Row(), TEXT("leader")) : Chooser);
		return Walk(T, To);
	}

	bool Close(FTalk& T, const FString& Outcome, const FJsonObject* End, const FString& Node)
	{
		auto& S = T.Row();
		S.SetStringField(TEXT("phase"), TEXT("closed"));
		S.SetStringField(TEXT("outcome"), Outcome);
		S.SetNumberField(TEXT("closed_at"), T.C.Now);
		for (const FString& Player : Roster(S))
			Announce(T, TEXT("dialogue_ended"), Player, IsRevoked(S, Player) ? FString(TEXT("revoked")) : Outcome, {TEXT("membership"), Str(*Obj(*Obj(S, TEXT("members")), Player), TEXT("membership"))});
		if (End && Bool(*End, TEXT("complete"))) Complete(T, Outcome, *End, Node);
		return true;
	}

	/** Somebody has finished the dialogue that ends here. */
	static void Complete(FTalk& T, const FString& Outcome, const FJsonObject& End, const FString& Node)
	{
		const auto& S = T.Row();
		const auto Members = Roster(S);
		// The credit belongs to whoever brought the talk to this end, unless the author shares it.
		TArray<FString> Earners;
		const FString Credit = Str(End, TEXT("credit"), TEXT("@chooser"));
		if (Credit == TEXT("everyone"))
		{
			for (const FString& Player : Members)
				if (const auto& M = *Obj(*Obj(S, TEXT("members")), Player); !Bool(M, TEXT("observer")) && !Bool(M, TEXT("away"))) Earners.Add(Player);
		}
		else if (const FString Player = Resolve(S, Credit); !Player.IsEmpty()) Earners.Add(Player);
		// Without a key of its own an outcome is remembered by its name.
		const auto Named = Clone(End);
		if (MemoryOf(S, End, Node).IsEmpty()) Named->SetStringField(TEXT("memory"), Outcome);
		const FString Per = Str(End, TEXT("per"), TEXT("listener")), Speaker = PartnerOf(S, End);
		for (const FString& Player : Earners)
		{
			// A limit that cannot be counted gives no credit, rather than a credit in every talk.
			if (End.HasField(TEXT("cap")) && (!KnowsHolder(S, Per, Speaker) || Counted(T.C, S, *Named, Node, Per, Player, Speaker, TEXT("completed")) >= Int(End, TEXT("cap")))) continue;
			CountUp(T, *Named, Node, Per, Player, Speaker, TEXT("completed"));
			Announce(T, TEXT("dialogue_completed"), Player, Outcome);
		}
	}

	void SetLeader(FTalk& T, const FString& Player)
	{
		auto& S = T.Row();
		S.SetStringField(TEXT("leader"), Player);
		// The new controller answers for the present line too, however late the player came.
		Ensure(Ensure(S, TEXT("members")), Player).SetNumberField(TEXT("joined_at"), 0);
		const FString Phase = Str(S, TEXT("phase")) == TEXT("suspended") ? Str(S, TEXT("held")) : Str(S, TEXT("phase"));
		if (Phase == TEXT("service") || Phase == TEXT("settled")) S.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")) + 1);
	}

	FString Heir(const FJsonObject& S)
	{
		FString Away;
		for (const FString& Player : Roster(S))
		{
			const auto& M = *Obj(*Obj(S, TEXT("members")), Player);
			if (Bool(M, TEXT("observer")) || IsRevoked(S, Player) || Player == Str(S, TEXT("leader"))) continue;
			if (!Bool(M, TEXT("away"))) return Player;
			if (Away.IsEmpty()) Away = Player;
		}
		return Away;
	}

	bool Remove(FTalk& T, const FString& Player, const FString& Cause)
	{
		auto& S = T.Row();
		const FString Membership = Str(*Obj(*Obj(S, TEXT("members")), Player), TEXT("membership"));
		const bool bLed = Str(S, TEXT("leader")) == Player;
		Announce(T, TEXT("dialogue_ended"), Player, Cause, {TEXT("membership"), Membership});
		Ensure(S, TEXT("members")).RemoveField(Player);
		if (!bLed) return true;
		const FString Next = Heir(S);
		if (Next.IsEmpty()) return Close(T, Cause);
		SetLeader(T, Next);
		return true;
	}

	bool Take(FTalk& T, const FString& Edge, const FString& Chooser)
	{
		const auto* Known = Obj(T.Nodes(), Edge);
		const auto* Line = T.Node();
		if (!Known || !Line) return T.Break(TEXT("missing_node"));
		const auto O = Clone(*Known);
		const FString Player = Chooser.IsEmpty() ? Str(T.Row(), TEXT("leader")) : Chooser;
		if (O->HasField(TEXT("cap")) || O->HasField(TEXT("memory")) || T.Row().HasField(TEXT("dialogue")))
		{
			// A plain cap counts inside this talk. Everything else belongs to the memory of the player.
			const bool bHere = O->HasField(TEXT("cap")) && !O->HasField(TEXT("memory"));
			CountUp(T, *O, Edge, Str(*O, TEXT("per"), bHere ? TEXT("session") : TEXT("listener")), Player, PartnerOf(T.Row(), *Line), TEXT("answered"));
		}
		Announce(T, TEXT("dialogue_option_selected"), Player, Edge, {TEXT("button"), Str(*O, TEXT("button"))});
		if (Bool(*O, TEXT("split")))
		{
			// Those for whom this way is closed part from the group here.
			for (const FString& Member : Roster(T.Row()))
			{
				const auto& S = T.Row();
				FString Reason;
				if (Bool(*Obj(*Obj(S, TEXT("members")), Member), TEXT("observer")) || Decide(T.C, S, O->TryGetField(TEXT("all_when")), Member, Reason) == EAnswer::Yes) continue;
				if (!Remove(T, Member, TEXT("split"))) return false;
				if (Str(T.Row(), TEXT("phase")) == TEXT("closed")) return true;
			}
		}
		const auto* Members = Obj(T.Row(), TEXT("members"));
		return Turn(T, Edge, Members->HasField(Player) ? Player : FString());
	}

	/** Time or a change in the world chooses a way. An answer among them is taken for the leader, like one that was pressed. */
	static bool Go(FTalk& T, const FString& To)
	{
		const auto* N = Obj(T.Nodes(), To);
		return N && Str(*N, TEXT("type")) == TEXT("option") ? Take(T, To, FString()) : Turn(T, To, FString());
	}

	/** Ask the payer. The menu is withdrawn meanwhile. Its deadline holds for the consent too, unless the price brings a
	 * time of its own or the line has just run out. It stays written down for the case that the menu comes back. */
	static bool AskPayer(FTalk& T, const FString& Edge)
	{
		auto& S = T.Row();
		const auto& Price = *Obj(*Obj(T.Nodes(), Edge), TEXT("price"));
		const int64 Own = Int(Price, TEXT("timeout")), Line = Int(*T.Node(), TEXT("timeout"));
		S.SetNumberField(TEXT("kept_ends_at"), EndsAt(S));
		if (Own > 0) S.SetNumberField(TEXT("ends_at"), T.C.Now + Own);
		else if (IsExpired(T.C, S)) S.SetNumberField(TEXT("ends_at"), T.C.Now + Line);
		S.SetStringField(TEXT("phase"), TEXT("confirming"));
		S.SetStringField(TEXT("proposal"), Edge);
		return Renew(T);
	}

	void RestoreClock(FJsonObject& S)
	{
		if (!S.HasField(TEXT("kept_ends_at"))) return;
		S.SetField(TEXT("ends_at"), S.TryGetField(TEXT("kept_ends_at")));
		S.RemoveField(TEXT("kept_ends_at"));
	}

	bool Reopen(FTalk& T)
	{
		auto& S = T.Row();
		RestoreClock(S);
		S.SetStringField(TEXT("phase"), TEXT("waiting"));
		S.RemoveField(TEXT("proposal"));
		return Publish(T, true);
	}

	static bool Enact(FTalk& T, const FString& Winner, const FString& Chooser)
	{
		const auto& N = *T.Node();
		if (Arr(N, TEXT("options")).IsEmpty()) return Turn(T, Str(N, TEXT("next")), Chooser);
		// A ballot authorizes a proposal only. The payer gets a new, private prompt.
		const auto* O = Obj(T.Nodes(), Winner);
		if (O && O->HasField(TEXT("price"))) return AskPayer(T, Winner);
		return Take(T, Winner, Chooser);
	}

	bool Settle(FTalk& T, const FString& Answerer)
	{
		FString Winner;
		const auto& N = *T.Node();
		const auto Ballot = CountBallots(T.C, T.Row(), T.Nodes(), N, false, Winner);
		if (Ballot == EBallot::Won) return Enact(T, Winner, Str(N, TEXT("decides")) == TEXT("vote") ? FString() : Answerer);
		// A menu that emptied is no permission to continue.
		if (Ballot == EBallot::Open || N.HasField(TEXT("waits_for"))) return true;
		return N.HasField(TEXT("empty")) ? Turn(T, Str(N, TEXT("empty")), FString()) : Close(T, TEXT("no_choices"));
	}

	bool TakeInterrupt(FTalk& T, bool& bTaken)
	{
		auto& C = T.C;
		const auto* N = T.Node();
		if (!N) return T.Break(TEXT("missing_node"));
		FString To, Refusal;
		if (!Interrupted(C, T.Row(), *N, To)) return true;
		// Two lines whose interrupts lead to each other would never stand still.
		const auto* Before = Obj(T.Row(), TEXT("rush"));
		const int64 Rush = Before && C.Now - Int(*Before, TEXT("at")) < 1000 ? Int(*Before, TEXT("count")) + 1 : 1;
		if (Rush > MaxHops) return T.Break(TEXT("silent_loop"));
		if (C.Attempt([&]
		{
			auto& Mark = Ensure(T.Row(), TEXT("rush"));
			Mark.SetNumberField(TEXT("at"), C.Now);
			Mark.SetNumberField(TEXT("count"), Rush);
			return Go(T, To);
		}, Refusal))
		{
			bTaken = true;
			return true;
		}
		if (T.bBroken || IsNotNow(Refusal, T.bAlone)) return C.Fail(Refusal);
		// Each refused way rests on its own. Otherwise two of them would wake each other for ever.
		auto& Skipped = Ensure(T.Row(), TEXT("skipped"));
		Skipped.SetNumberField(TEXT("step"), Int(T.Row(), TEXT("step")));
		auto& Way = Ensure(Ensure(Skipped, TEXT("ways")), To);
		const int64 Tries = FMath::Min<int64>(Int(Way, TEXT("tries")) + 1, 8);
		Way.SetStringField(TEXT("reason"), Refusal);
		Way.SetNumberField(TEXT("tries"), Tries);
		Way.SetNumberField(TEXT("until"), C.Now + 1000 * (int64(1) << Tries));
		return true;
	}

	/** Back to the menu by itself. The project hears of it. */
	static bool Revise(FTalk& T)
	{
		if (!BackToMenu(T)) return false;
		if (Str(T.Row(), TEXT("phase")) == TEXT("waiting")) Announce(T, TEXT("dialogue_revised"), Str(T.Row(), TEXT("leader")), Str(T.Row(), TEXT("node")));
		return true;
	}

	/** The time is over. Surviving votes count, but never as a consent to a price. Without any the late way is taken
	 * if it is open now, else the talk ends. */
	static bool Expire(FTalk& T)
	{
		auto& C = T.C;
		FString Refusal;
		if (Str(T.Row(), TEXT("phase")) == TEXT("waiting"))
		{
			if (!Publish(T, false)) return false;
			FString Winner;
			if (CountBallots(C, T.Row(), T.Nodes(), *T.Node(), true, Winner) == EBallot::Won && C.Attempt([&] { return Enact(T, Winner, FString()); }, Refusal)) return true;
			if (T.bBroken || IsNotNow(Refusal, T.bAlone)) return C.Fail(Refusal);
		}
		else if (T.Row().HasField(TEXT("kept_ends_at")) && Int(T.Row(), TEXT("kept_ends_at")) != EndsAt(T.Row()))
		{
			// Only the time of the payer is over. That is a no, and the menu has a time of its own.
			const auto* O = Obj(T.Nodes(), Str(T.Row(), TEXT("proposal")));
			const FString Declined = O ? Str(*O, TEXT("declined")) : FString();
			if (!Declined.IsEmpty() && C.Attempt([&] { return Turn(T, Declined, FString()); }, Refusal)) return true;
			if (T.bBroken || IsNotNow(Refusal, T.bAlone)) return C.Fail(Refusal);
			return Revise(T);
		}
		const auto& S = T.Row();
		const auto& N = *T.Node();
		const bool bService = Str(S, TEXT("phase")) == TEXT("service");
		const FString Late = Str(N, bService && !N.HasField(TEXT("late")) ? TEXT("refused") : TEXT("late"));
		FJsonObject Test;
		if (N.HasField(TEXT("late_guard"))) Test.SetField(TEXT("guard"), N.TryGetField(TEXT("late_guard")));
		if (N.HasField(TEXT("late_when"))) Test.SetField(TEXT("when"), N.TryGetField(TEXT("late_when")));
		FString Reason;
		if (!Late.IsEmpty() && Passes(C, S, Test, Str(S, TEXT("leader")), Reason) == EAnswer::Yes)
		{
			if (C.Attempt([&] { return Go(T, Late); }, Refusal)) return true;
			if (T.bBroken || IsNotNow(Refusal, T.bAlone)) return C.Fail(Refusal);
		}
		return Close(T, TEXT("timeout"));
	}

	bool BackToMenu(FTalk& T)
	{
		if (!Reopen(T)) return false;
		return IsExpired(T.C, T.Row()) ? Expire(T) : Settle(T, FString());
	}

	bool Look(FTalk& T)
	{
		auto& C = T.C;
		if (T.Row().HasField(TEXT("begins_at")))
		{
			T.Row().RemoveField(TEXT("begins_at"));
			return OpenTalk(T);
		}
		const FString Phase = Str(T.Row(), TEXT("phase"));
		if (Phase == TEXT("service")) return !IsExpired(C, T.Row()) || Expire(T);
		if (Phase != TEXT("waiting") && Phase != TEXT("confirming")) return true;
		bool bTaken = false;
		if (!TakeInterrupt(T, bTaken)) return false;
		if (bTaken) return true;
		if (IsExpired(C, T.Row())) return Expire(T);
		if (Phase == TEXT("confirming"))
		{
			// The payer is gone, the price is another one or the option has closed. What the group agreed to does not exist
			// any more.
			return ProposalStands(C, T.Row(), T.Nodes(), *T.Node(), ReadTerms(C, T.Row(), T.Nodes(), *T.Node())) || Revise(T);
		}
		if (!Publish(T, false)) return false;
		// A talk that waits for the next body of a speaker does not go on by itself.
		if (!PausedBy(T.Row()).IsEmpty()) return true;
		FString Refusal, Winner;
		if (C.Attempt([&] { return Settle(T, FString()); }, Refusal)) return true;
		if (T.bBroken || IsNotNow(Refusal, false) || CountBallots(C, T.Row(), T.Nodes(), *T.Node(), false, Winner) != EBallot::Won) return C.Fail(Refusal);
		// The way that the ballots chose is refused now, and nobody has pressed a button who would learn why. The group
		// chooses again, and then somebody does.
		if (!Reopen(T)) return false;
		Announce(T, TEXT("dialogue_revised"), Str(T.Row(), TEXT("leader")), Str(T.Row(), TEXT("node")));
		return true;
	}

	bool MindSpeakers(FTalk& T)
	{
		const FString Phase = Str(T.Row(), TEXT("phase"));
		const auto* Speakers = Obj(T.Row(), TEXT("speakers"));
		if (!Speakers || (Phase != TEXT("waiting") && Phase != TEXT("confirming") && Phase != TEXT("service"))) return true;
		bool bRests = false;
		for (const auto& Pair : Speakers->Values)
		{
			const auto& Bound = *Pair.Value->AsObject();
			const FString Policy = Bool(Bound, TEXT("lost")) ? Str(Bound, TEXT("on_loss"), TEXT("end")) : FString();
			if (Policy == TEXT("end")) return Close(T, TEXT("speaker_lost"));
			bRests |= Policy == TEXT("suspend");
		}
		if (bRests) Suspend(T, TEXT("speaker_lost"));
		return true;
	}

	FString BuyerOf(const FJsonObject& S)
	{
		const auto* Buyer = Obj(S, TEXT("buyer"));
		return Buyer ? Str(*Buyer, TEXT("player")) : Str(S, TEXT("leader"));
	}

	bool ReadResult(FTalk& T)
	{
		const auto* N = T.Node();
		if (!N) return T.Break(TEXT("missing_node"));
		const bool bSold = Str(T.Row(), TEXT("result")) != TEXT("refused");
		if (!bSold && !N->HasField(TEXT("refused"))) return Close(T, TEXT("refused"));
		return Turn(T, Str(*N, bSold ? TEXT("next") : TEXT("refused")), BuyerOf(T.Row()));
	}

	void Suspend(FTalk& T, const FString& Reason, bool bFault)
	{
		auto& S = T.Row();
		if (Str(S, TEXT("phase")) != TEXT("suspended")) S.SetStringField(TEXT("held"), Str(S, TEXT("phase")));
		S.SetStringField(TEXT("phase"), TEXT("suspended"));
		S.SetStringField(TEXT("held_reason"), Reason);
		S.RemoveField(TEXT("retry"));
		if (bFault)
		{
			// The way that could not be finished, for the author. The talk itself stands where it was.
			FValues Way;
			for (int32 I = FMath::Max(0, T.Path.Num() - 16); I < T.Path.Num(); ++I) Way.Add(MakeShared<FJsonValueString>(T.Path[I]));
			auto& Fault = Ensure(S, TEXT("fault"));
			Fault.SetStringField(TEXT("reason"), Reason);
			Fault.SetArrayField(TEXT("path"), Way);
		}
		Announce(T, TEXT("dialogue_suspended"), Str(S, TEXT("leader")), Reason);
	}

	void Adopt(FTalk& T)
	{
		const auto* S = FindTalk(*T.C.Root, T.Key);
		if (!S || S->HasField(TEXT("opened")) || Str(*S, TEXT("phase")) == TEXT("closed")) return;
		const int64 End = EndsAt(*S), Line = Int(*S, TEXT("ends_at"));
		const bool bAsks = Str(*S, TEXT("phase")) == TEXT("confirming") || (Str(*S, TEXT("phase")) == TEXT("suspended") && Str(*S, TEXT("held")) == TEXT("confirming"));
		auto& Row = T.Row();
		Row.SetNumberField(TEXT("ends_at"), End);
		// The payer was asked without a clock then. The menu behind the question has kept its own.
		if (bAsks && Line > 0) Row.SetNumberField(TEXT("kept_ends_at"), Line);
		Row.SetStringField(TEXT("opened"), FString());
		if (Obj(Row, TEXT("nodes"))) PrepareGraph(Ensure(Row, TEXT("nodes")));
	}

	bool Play(FTalk& T, TFunctionRef<bool()> Move)
	{
		FString Refusal;
		if (!T.C.Attempt([&] { Adopt(T); return Move(); }, Refusal))
		{
			if (!T.bBroken) return T.C.Fail(Refusal);
			Suspend(T, Refusal, true);
		}
		Finish(T);
		return T.C.Error.IsEmpty();
	}
}
