// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGContext.h"
#include "ESGValidation.h"
#include "ESGDialogueFlow.h"

namespace ESG::Dialogue
{
	using FValues = TArray<TSharedPtr<FJsonValue>>;

	static bool Graph(const FJsonObject& Nodes, const FString& Start)
	{
		const FJsonObject* Entry = Obj(Nodes, Start);
		if (!Entry || Str(*Entry, TEXT("type")) != TEXT("start") || Nodes.Values.Num() > 512) return false;
		// An empty menu can auto-advance. Its fallback belongs to the silent path.
		TSet<FString> Visiting, Done;
		TFunction<bool(const FString&)> Check = [&](const FString& Key)
		{
			if (Done.Contains(Key)) return true;
			const FJsonObject* N = Obj(Nodes, Key);
			if (!Id(Key) || !N || Visiting.Contains(Key) || Visiting.Num() >= 64) return false;
			Visiting.Add(Key);
			const FString Type = Str(*N, TEXT("type"));
			if (!OptionalFields(*N, EJson::Object, {TEXT("guard"), TEXT("late_guard")}) ||
				!OptionalIds(*N, {TEXT("only")}) ||
				!OptionalFields(*N, EJson::Boolean, {TEXT("complete")})) return false;
			for (const TCHAR* Field : {TEXT("guard"), TEXT("late_guard")})
				if (const auto* Guard = Obj(*N, Field))
					if (!Id(Str(*Guard, TEXT("key"))) || !OptionalIds(*Guard, {TEXT("owner")}) ||
						!OptionalIntegers(*Guard, {TEXT("min"), TEXT("max")})) return false;
			if (Type != TEXT("line") && N->HasField(TEXT("options"))) return false;
			if (Type == TEXT("line"))
			{
				if (!IdList(*N, TEXT("variants")) || !IdList(*N, TEXT("options")) ||
					!OptionalIntegers(*N, {TEXT("timeout")}, 0, MAX_int32) || !OptionalIds(*N, {TEXT("decides")})) return false;
				const auto& Options = Arr(*N, TEXT("options"));
				if (Options.Num() > 32 || (N->HasField(TEXT("options")) && !N->HasTypedField<EJson::Array>(TEXT("options")))) return false;
				const FString Next = Str(*N, TEXT("next"));
				if ((Options.IsEmpty() && !Obj(Nodes, Next)) || (!Options.IsEmpty() && !Next.IsEmpty())) return false;
				TSet<FString> Seen;
				for (const auto& V : Options)
				{
					FString Edge;
					if (!V->TryGetString(Edge) || Seen.Contains(Edge)) return false;
					const FJsonObject* Choice = Obj(Nodes, Edge);
					if (!Choice || Str(*Choice, TEXT("type")) != TEXT("option") || !Id(Str(*Choice, TEXT("button")))) return false;
					Seen.Add(Edge);
				}
				const FString Decides = Str(*N, TEXT("decides"), TEXT("leader"));
				if (Decides != TEXT("vote") && Decides != TEXT("anyone") && Decides != TEXT("leader")) return false;
				for (const TCHAR* Route : { TEXT("late"), TEXT("interrupt"), TEXT("empty") })
					if (N->HasField(Route) && !Obj(Nodes, Str(*N, Route))) return false;
				if (Int(*N, TEXT("timeout")) < 0 || Int(*N, TEXT("timeout")) > MAX_int32) return false;
				if (N->HasField(TEXT("interrupt")) && !Obj(*N, TEXT("guard"))) return false;
				if (N->HasField(TEXT("empty")) && !Check(Str(*N, TEXT("empty")))) return false;
			}
			else if (Type == TEXT("check") || Type == TEXT("roll"))
			{
				if (!Check(Str(*N, TEXT("no")))) return false;
				if (N->HasField(TEXT("tests")))
				{
					for (const auto& V : Arr(*N, TEXT("tests")))
						if (!Check(Str(*V->AsObject(), TEXT("to")))) return false;
				}
				else if (!Check(Str(*N, TEXT("yes"))) || (Type == TEXT("check") && !Obj(*N, TEXT("guard")))) return false;
			}
			else if (Type == TEXT("option") || Type == TEXT("step") || Type == TEXT("start") || Type == TEXT("call"))
			{
				if (Type == TEXT("option") && N->HasField(TEXT("price")))
				{
					const auto* Price = Obj(*N, TEXT("price"));
					if (!Price || !Id(Str(*Price, TEXT("payer"))) || !Id(Str(*Price, TEXT("key"))) ||
						Int(*Price, TEXT("amount")) <= 0 || Int(*Price, TEXT("amount")) > MAX_int32) return false;
				}
				if (!Check(Str(*N, TEXT("next")))) return false;
				if (Type == TEXT("step") && N->HasField(TEXT("when")) &&
					(!Obj(*N, TEXT("when")) || N->HasField(TEXT("guard")))) return false;
				if (Type == TEXT("step") && N->HasField(TEXT("refused")) &&
					((!Obj(*N, TEXT("guard")) && !Obj(*N, TEXT("when"))) || !Check(Str(*N, TEXT("refused"))))) return false;
				if (Type == TEXT("step") && N->HasField(TEXT("actions")) && !N->HasTypedField<EJson::Array>(TEXT("actions"))) return false;
				if (Type == TEXT("call") && !Check(Str(*N, TEXT("entry")))) return false;
			}
			else if (Type != TEXT("end")) return false;
			Done.Add(Key);
			Visiting.Remove(Key);
			return true;
		};
		TArray<FString> Pending{Start};
		TSet<FString> Reachable;
		while (!Pending.IsEmpty())
		{
			const FString Key = Pending.Pop();
			if (Reachable.Contains(Key)) continue;
			if (!Check(Key)) return false;
			Reachable.Add(Key);
			const auto& N = *Obj(Nodes, Key);
			for (const auto& Edge : Arr(N, TEXT("options"))) Pending.Add(Edge->AsString());
			for (const TCHAR* Name : { TEXT("tests"), TEXT("interrupts") })
				for (const auto& V : Arr(N, Name))
				{
					const FString To = Str(*V->AsObject(), TEXT("to"));
					const auto* Target = Obj(Nodes, To);
					if (!Target || Str(*Target, TEXT("type")) == TEXT("option")) return false;
					Pending.Add(To);
				}
			for (const TCHAR* Route : {TEXT("next"), TEXT("yes"), TEXT("no"), TEXT("entry"), TEXT("refused"),
				TEXT("late"), TEXT("interrupt"), TEXT("empty")})
			{
				if (!N.HasField(Route)) continue;
				const FString To = Str(N, Route);
				const auto* Destination = Obj(Nodes, To);
				// Option nodes are reachable only by resolving their owning menu.
				if (!Destination || Str(*Destination, TEXT("type")) == TEXT("option")) return false;
				Pending.Add(To);
			}
		}
		return Reachable.Num() == Nodes.Values.Num();
	}

	static bool Eligible(FESGContext& C, const FJsonObject& Node, const FString& Player)
	{
		if (Node.HasField(TEXT("only")) && Str(Node, TEXT("only")) != Player) return false;
		const FJsonObject* Guard = Obj(Node, TEXT("guard"));
		if (!Guard) return !Node.HasField(TEXT("guard"));
		FJsonObject Args;
		Args.SetStringField(TEXT("do"), TEXT("rule_read"));
		Args.SetStringField(TEXT("owner"), Str(*Guard, TEXT("owner"), Player));
		Args.SetStringField(TEXT("key"), Str(*Guard, TEXT("key")));
		if (!C.Run(TEXT("rule_read"), Args)) return false;
		const int64 Value = Int(*C.Output, TEXT("value"));
		return Value >= Int(*Guard, TEXT("min"), 1) && Value <= Int(*Guard, TEXT("max"), MAX_int64);
	}

	static FJsonObject& Sessions(FESGContext& C)
	{
		return Ensure(C.State(TEXT("dialogue")), TEXT("sessions"));
	}

	static bool CanDecide(const FJsonObject& S, const FJsonObject& N, const FString& Player, const FJsonObject& M)
	{
		return !Bool(M, TEXT("observer")) && Int(M, TEXT("joined_at")) < Int(S, TEXT("step")) &&
			(Str(N, TEXT("decides"), TEXT("leader")) != TEXT("leader") || Str(S, TEXT("leader")) == Player);
	}

	static bool HasAnswer(FESGContext& C, FJsonObject& S, const FJsonObject& N)
	{
		const auto& Nodes = Ensure(S, TEXT("nodes"));
		for (const auto& Pair : Ensure(S, TEXT("members")).Values)
		{
			if (!CanDecide(S, N, Pair.Key, *Pair.Value->AsObject())) continue;
			for (const auto& Edge : Arr(N, TEXT("options")))
				if (Eligible(C, *Obj(Nodes, Edge->AsString()), Pair.Key)) return true;
		}
		return false;
	}

	static void Event(FESGContext& C, const FJsonObject& S, const FString& Name, const FString& Player, const FString& Subject)
	{
		FJsonObject Payload;
		Payload.SetStringField(TEXT("session"), Str(S, TEXT("session")));
		Payload.SetStringField(TEXT("actor"), Player);
		Payload.SetStringField(TEXT("subject"), Subject);
		Payload.SetNumberField(TEXT("step"), Int(S, TEXT("step")));
		C.Emit(Name, Payload);
	}

	static bool Close(FESGContext& C, FJsonObject& S, const FString& Outcome, bool bComplete = false)
	{
		S.SetStringField(TEXT("phase"), TEXT("closed"));
		S.SetStringField(TEXT("outcome"), Outcome);
		for (const auto& M : Ensure(S, TEXT("members")).Values)
			Event(C, S, TEXT("dialogue_ended"), M.Key, Outcome);
		if (bComplete) Event(C, S, TEXT("dialogue_completed"), Str(S, TEXT("leader")), Outcome);
		return true;
	}

	static void Refresh(FJsonObject& S)
	{
		S.SetNumberField(TEXT("offer"), Int(S, TEXT("offer")) + 1);
		for (auto& M : Ensure(S, TEXT("members")).Values)
			M.Value->AsObject()->RemoveField(TEXT("vote"));
	}

	static int32 Draw(FJsonObject& S, int32 Bound)
	{
		FRandomStream Stream(static_cast<int32>(Int(S, TEXT("seed"))));
		const int32 Value = Stream.RandHelper(Bound);
		S.SetNumberField(TEXT("seed"), Stream.GetCurrentSeed());
		return Value;
	}

	// On a refill choose uniformly from every key except the previous draw. The
	// skipped key remains in the deck, so a complete pass still uses every key.
	static bool DrawLine(FJsonObject& State, FValues& Deck, FJsonObject& Previous, const FString& Name, FString& Words)
	{
		const FString Last = Str(Previous, Name);
		const int32 Skip = Deck.Num() > 1 && !Last.IsEmpty()
			? Deck.IndexOfByPredicate([&](const auto& V){ return V->AsString() == Last; }) : INDEX_NONE;
		int32 Index = Draw(State, Deck.Num() - int32(Skip != INDEX_NONE));
		if (Skip != INDEX_NONE && Index >= Skip) ++Index;
		if (!Deck[Index]->TryGetString(Words) || !Id(Words)) return false;
		Previous.SetStringField(Name, Words);
		Deck.RemoveAt(Index);
		return true;
	}

	// A planned line consumes no hearing quota. Only a trusted delivery changes memory.
	enum class ESpeech { Say, Deliver, Times, Visited, Replay };
	template<ESpeech Op>
	static bool Speech(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent && (Op == ESpeech::Say || Op == ESpeech::Deliver)) return C.Fail(TEXT("dialogue_authority"));
		if (A.HasField(TEXT("scope")) && Str(A,TEXT("scope")) != C.Scope) return C.Fail(TEXT("not_member"));
		auto& State = C.State(TEXT("dialogue"));
		const FString Player = Op == ESpeech::Say || Op == ESpeech::Deliver ? Str(A, TEXT("listener"), C.Issuer) : C.Issuer;
		if (!Id(Player)) return C.Fail(TEXT("invalid_listener"));
		if (Op == ESpeech::Visited)
		{
			const auto* S = Obj(Sessions(C), Str(A, TEXT("session")));
			const FString Node = Str(A, TEXT("node"));
			if (!S || !Id(Node) || !Obj(*S, TEXT("members"))->HasField(Player) ||
				(Obj(*S, TEXT("revoked")) && Obj(*S, TEXT("revoked"))->HasField(Player))) return C.Fail(TEXT("not_member"));
			const int64 Count = Int(*Obj(*S, TEXT("visits")), Node);
			C.Output->SetBoolField(TEXT("value"), Count > 0);
			C.Output->SetNumberField(TEXT("count"), Count);
			return true;
		}
		auto& Heard = Ensure(Ensure(State, TEXT("heard")), Player);
		if (Op == ESpeech::Times)
		{
			const auto* Entry = Obj(Heard, MemoryKey(State, Str(A, TEXT("key"))));
			C.Output->SetNumberField(TEXT("count"), Entry ? Int(*Entry, TEXT("count")) : 0);
			return true;
		}
		auto& Announcements = Ensure(Ensure(State, TEXT("announcements")), Player);
		FString Occurrence = Str(A, TEXT("occurrence"));
		if (A.HasField(TEXT("session")) && (Op == ESpeech::Deliver || Op == ESpeech::Replay))
		{
			const FString Session = Str(A, TEXT("session"));
			const auto* S = Obj(Sessions(C), Session);
			const auto* Member = S ? Obj(*Obj(*S, TEXT("members")), Player) : nullptr;
			const FString Membership = Str(A, TEXT("membership"));
			const int64 Step = Int(A, TEXT("step"), -1);
			if (!Member || Membership != Str(*Member, TEXT("membership")) || Step < 1 ||
				(Obj(*S, TEXT("revoked")) && Obj(*S, TEXT("revoked"))->HasField(Player))) return C.Fail(TEXT("not_member"));
			Occurrence = Session + TEXT("|") + Membership + TEXT("|") + LexToString(Step);
			if (Op == ESpeech::Deliver)
			{
				if (!ProviderAvailable(*S)) return C.Fail(TEXT("dialogue_suspended"));
				if (Step != Int(*S, TEXT("step")) || Str(*S, TEXT("phase")) != TEXT("waiting")) return C.Fail(TEXT("unknown_line"));
				const auto* Frozen = Obj(*Member, TEXT("speech"));
				const auto& N = *Obj(*Obj(*S, TEXT("nodes")), Str(*S, TEXT("node")));
				if (!Frozen || !Id(Str(*Frozen, TEXT("text")))) return C.Fail(TEXT("invalid_line"));
				if (!Announcements.HasField(Occurrence))
				{
					auto Record = Clone(*Frozen);
					Record->SetStringField(TEXT("key"), Str(N, TEXT("memory"), Str(*Frozen, TEXT("text"))));
					Record->SetNumberField(TEXT("cap"), Int(N, TEXT("cap"), MAX_int32));
					Record->SetNumberField(TEXT("cooldown"), Int(N, TEXT("cooldown")));
					Announcements.SetObjectField(Occurrence, Record);
				}
			}
		}
		else if (!Id(Occurrence)) return C.Fail(TEXT("invalid_occurrence"));
		if (Op == ESpeech::Replay)
		{
			const auto* Past = Obj(Announcements, Occurrence);
			if (!Past || !Bool(*Past, TEXT("delivered"))) return C.Fail(TEXT("unknown_line"));
			return Caption(C, *Past, Str(A, TEXT("culture"), TEXT("en")), *C.Output);
		}
		if (Op == ESpeech::Say)
		{
			FString Words = Str(A, TEXT("text"));
			const FString Key = Str(A, TEXT("key"), Words);
			if (!IdList(A, TEXT("variants")) || !OptionalIntegers(A, {TEXT("cap")}, 1, MAX_int32) ||
				!OptionalIntegers(A, {TEXT("cooldown")}, 0, MAX_int32) || !OptionalFields(A, EJson::Object, {TEXT("texts"), TEXT("by_role")}))
				return C.Fail(TEXT("invalid_line"));
			const auto& Variants = Arr(A, TEXT("variants"));
			if (!Variants.IsEmpty())
			{
				if (!Id(Key) || Variants.Num() > 64) return C.Fail(TEXT("invalid_line"));
				auto& Shuffle = Ensure(Ensure(Ensure(State, TEXT("shuffle")), Player), Key);
				FValues Deck = Arr(Shuffle, TEXT("deck"));
				if (!Shuffle.HasField(TEXT("original")) ||
					!FJsonValue::CompareEqual(*A.Values[TEXT("variants")], *Shuffle.Values[TEXT("original")])) Deck.Reset();
				if (Deck.IsEmpty()) Deck = Variants;
				Shuffle.SetArrayField(TEXT("original"), Variants);
				if (!Shuffle.HasField(TEXT("seed"))) Shuffle.SetNumberField(TEXT("seed"), Int(A, TEXT("seed")));
				if (!DrawLine(Shuffle, Deck, Shuffle, TEXT("previous"), Words)) return C.Fail(TEXT("invalid_line"));
				Shuffle.SetArrayField(TEXT("deck"), Deck);
			}
			const int64 Duration = Int(A, TEXT("cooldown"));
			if (!Id(Key) || !Id(Words) || Announcements.HasField(Occurrence) || Duration < 0 || Duration > MAX_int32)
				return C.Fail(TEXT("invalid_line"));
			auto& Record = Ensure(Announcements, Occurrence);
			Record.SetStringField(TEXT("key"), Key);
			auto Context = Clone(A);
			Context->SetStringField(TEXT("text"), Words);
			if (!SelectText(C, *Context, A, Player, Record)) return false;
			Record.SetNumberField(TEXT("cooldown"), Duration);
			Record.SetNumberField(TEXT("cap"), Int(A, TEXT("cap"), MAX_int32));
		}
		if (!Obj(Announcements, Occurrence)) return C.Fail(TEXT("unknown_line"));
		auto& Line = Ensure(Announcements, Occurrence);
		auto& Memory = Ensure(Heard, MemoryKey(State, Str(Line, TEXT("key"))));
		if (Bool(Line, TEXT("delivered")) || C.Now < Int(Memory, TEXT("next")) || Int(Memory, TEXT("count")) >= Int(Line, TEXT("cap")))
			return C.Fail(TEXT("line_unavailable"));
		if (Op == ESpeech::Deliver)
		{
			Line.SetBoolField(TEXT("delivered"), true);
			Memory.SetNumberField(TEXT("next"), C.Now + Int(Line, TEXT("cooldown")));
			Memory.SetNumberField(TEXT("count"), Int(Memory, TEXT("count")) + 1);
			FJsonObject Payload;
			Payload.SetStringField(TEXT("actor"), Player);
			Payload.SetStringField(TEXT("subject"), Str(Line, TEXT("key")));
			Payload.SetStringField(TEXT("occurrence"), Occurrence);
			C.Emit(TEXT("dialogue_heard"), Payload);
		}
		C.Output = MakeShared<FJsonObject>();
		return Caption(C, Line, Str(A, TEXT("culture"), TEXT("en")), *C.Output);
	}

	static FValues Available(FESGContext& C, FJsonObject& S, const FJsonObject& N, const FString& Player, const FJsonObject& M)
	{
		FValues Result;
		if (!CanDecide(S, N, Player, M)) return Result;
		const auto& Nodes = Ensure(S, TEXT("nodes"));
		for (const auto& Edge : Arr(N, TEXT("options")))
			if (Eligible(C, *Obj(Nodes, Edge->AsString()), Player)) Result.Add(Edge);
		return Result;
	}

	static bool SameMenu(const FJsonObject& Member, const FValues& Current)
	{
		if (!Member.HasField(TEXT("edges"))) return true; // Legacy waiting sessions had no offer snapshot.
		const auto& Prior = Arr(Member, TEXT("edges"));
		if (Prior.Num() != Current.Num()) return false;
		for (int32 I = 0; I < Prior.Num(); ++I)
			if (Prior[I]->AsString() != Current[I]->AsString()) return false;
		return true;
	}

	static bool Snapshot(FESGContext& C, FJsonObject& S, const FJsonObject& N, bool bFresh, bool bValidate, bool& Changed)
	{
		for (const auto& Pair : Ensure(S, TEXT("members")).Values)
		{
			auto& Member = *Pair.Value->AsObject();
			const auto Edges = Available(C, S, N, Pair.Key, Member);
			if (!SameMenu(Member, Edges))
			{
				if (bValidate) return C.Fail(TEXT("stale_offer"));
				Member.RemoveField(TEXT("vote"));
				Changed = true;
			}
			if (bValidate) continue;
			Member.SetArrayField(TEXT("edges"), Edges);
			if (bFresh || !Member.HasField(TEXT("speech")))
			{
				auto Frozen = MakeShared<FJsonObject>();
				if (!SelectText(C, S, N, Pair.Key, *Frozen)) return false;
				Member.SetObjectField(TEXT("speech"), Frozen);
			}
		}
		return C.Error.IsEmpty();
	}

	static bool Walk(FESGContext& C, FJsonObject& S, FString Key)
	{
		S.SetStringField(TEXT("phase"), TEXT("moving"));
		auto& Nodes = Ensure(S, TEXT("nodes"));
		auto& Memory = Ensure(S, TEXT("visits"));
		for (int32 Hop = 0; Hop < 64; ++Hop)
		{
			const FJsonObject* N = Obj(Nodes, Key);
			if (!N) return C.Fail(TEXT("missing_node"));
			S.SetStringField(TEXT("node"), Key);
			S.SetNumberField(TEXT("step"), Int(S, TEXT("step")) + 1);
			Memory.SetNumberField(Key, Int(Memory, Key) + 1);
			const FString Type = Str(*N, TEXT("type"));
			const FString Next = Str(*N, TEXT("next"));
			const FString Leader = Str(S, TEXT("leader"));
			if (Type == TEXT("line"))
			{
				if (!Arr(*N, TEXT("options")).IsEmpty() && !HasAnswer(C, S, *N))
				{
					if (!N->HasField(TEXT("empty"))) return Close(C, S, TEXT("no_choices"));
					Key = Str(*N, TEXT("empty"));
					continue;
				}
				Refresh(S);
				S.SetStringField(TEXT("phase"), TEXT("waiting"));
				const int64 Timeout = Int(*N, TEXT("timeout"));
				S.SetNumberField(TEXT("ends_at"), Timeout > 0 ? C.Now + Timeout : 0);
				const auto& Variants = Arr(*N, TEXT("variants"));
				FString Words = Str(*N, TEXT("text"));
				if (!Variants.IsEmpty())
				{
					auto& Decks = Ensure(S, TEXT("decks"));
					FValues Deck = Arr(Decks, Key);
					if (Deck.IsEmpty()) Deck = Variants;
					if (!DrawLine(S, Deck, Ensure(S, TEXT("previous")), Key, Words)) return C.Fail(TEXT("invalid_text"));
					Decks.SetArrayField(Key, Deck);
				}
				S.SetStringField(TEXT("text"), Words);
				bool Changed = false;
				return Snapshot(C, S, *N, true, false, Changed);
			}
			if (Type == TEXT("end"))
			{
				if (Arr(S, TEXT("frames")).IsEmpty()) return Close(C, S, Str(*N, TEXT("outcome"), Key), Bool(*N, TEXT("complete")));
				if (!Return(C, S, *N, Key)) return false;
				continue;
			}
			if (Type == TEXT("roll") || Type == TEXT("check"))
			{
				bool bPassed = false;
				if (Type == TEXT("roll"))
				{
					const int32 Die = Draw(S, 20) + 1;
					const int64 Bonus = Int(*N, TEXT("bonus")), Threshold = Int(*N, TEXT("threshold"), 10);
					bPassed = Die + Bonus >= Threshold;
					auto& Roll = Ensure(Ensure(S, TEXT("rolls")), LexToString(Int(S, TEXT("step"))));
					Roll.SetStringField(TEXT("session"), Str(S, TEXT("session")));
					Roll.SetStringField(TEXT("actor"), Leader);
					Roll.SetStringField(TEXT("subject"), Key);
					Roll.SetNumberField(TEXT("step"), Int(S, TEXT("step")));
					Roll.SetNumberField(TEXT("die"), Die);
					Roll.SetNumberField(TEXT("bonus"), Bonus);
					Roll.SetNumberField(TEXT("threshold"), Threshold);
					Roll.SetBoolField(TEXT("passed"), bPassed);
					if (N->HasField(TEXT("save_as"))) Ensure(S, TEXT("locals")).SetNumberField(Str(*N, TEXT("save_as")), Die);
					C.Emit(TEXT("dialogue_rolled"), Roll);
				}
				else if (N->HasField(TEXT("tests")))
				{
					Key = Str(*N, TEXT("no"));
					if (!Route(C, S, *N, TEXT("tests"), Key)) return false;
					continue;
				}
				else bPassed = Eligible(C, *N, Leader);
				Key = Str(*N, bPassed ? TEXT("yes") : TEXT("no"));
				continue;
			}
			if (Type == TEXT("call"))
			{
				if (!Enter(C, S, *N)) return false;
				Key = Str(*N, TEXT("entry"));
				continue;
			}
			if (Type == TEXT("step"))
			{
				// A business route requires evidence now. A plan failure always aborts the move.
				bool bAllowed = true;
				if (N->HasField(TEXT("when")))
				{
					if (!C.Run(TEXT("rule_evaluate"), *N)) return false;
					const FString Answer = Str(*C.Output, TEXT("answer"));
					if (Answer == TEXT("unknown")) return C.Fail(TEXT("unknown"));
					bAllowed = Answer == TEXT("true");
				}
				else if (N->HasField(TEXT("guard"))) bAllowed = Eligible(C, *N, Leader);
				if (!bAllowed)
				{
					if (!N->HasField(TEXT("refused"))) return C.Fail(TEXT("step_refused"));
					Key = Str(*N, TEXT("refused"));
					continue;
				}
				if (N->HasField(TEXT("service")))
				{
					if (!Id(Str(*N, TEXT("service"))) || !Id(Str(*N, TEXT("operation")))) return C.Fail(TEXT("invalid_service"));
					S.SetStringField(TEXT("phase"), TEXT("service"));
					S.RemoveField(TEXT("dispatch"));
					S.RemoveField(TEXT("receipt"));
					S.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")) + 1);
					S.SetStringField(TEXT("operation"), Str(*N, TEXT("operation")));
					return true;
				}
				for (const auto& V : Arr(*N, TEXT("actions")))
				{
					if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_plan"));
					const auto Plan = Clone(*V->AsObject());
					if (!BindLocals(C, S, *Plan) || !C.Run(Str(*Plan, TEXT("do")), *Plan)) return false;
					if (!ProviderAvailable(S)) return C.Fail(TEXT("dialogue_suspended"));
				}
			}
			Key = Next;
		}
		return C.Fail(TEXT("dialogue_hop_limit"));
	}

	static bool Resolve(FESGContext& C, FJsonObject& S, const FJsonObject& Node, const FString& Answer, bool bExpired)
	{
		const FString Leader = Str(S, TEXT("leader"));
		const FString Mode = Str(Node, TEXT("decides"), TEXT("leader"));
		auto& Members = Ensure(S, TEXT("members"));
		auto& Nodes = Ensure(S, TEXT("nodes"));
		TMap<FString, int32> Counts;
		TMap<FString, int64> Earliest;
		bool bWaiting = false;
		const auto& Options = Arr(Node, TEXT("options"));
		for (auto& Pair : Members.Values)
		{
			auto& M = *Pair.Value->AsObject();
			if (!CanDecide(S, Node, Pair.Key, M)) continue;
			bool bCanVote = false, bValid = false;
			const FString Vote = !Answer.IsEmpty() && Pair.Key == C.Issuer ? Answer : Str(M, TEXT("vote"));
			for (const auto& V : Options)
			{
				const FString Edge = V->AsString();
				if (Eligible(C, *Obj(Nodes, Edge), Pair.Key))
				{
					bCanVote = true;
					bValid |= Vote == Edge;
				}
			}
			if (Pair.Key == C.Issuer && !Answer.IsEmpty() && !bValid) return C.Fail(TEXT("choice_unavailable"));
			if (bValid)
			{
				M.SetStringField(TEXT("vote"), Vote);
				++Counts.FindOrAdd(Vote);
				int64& Joined = Earliest.FindOrAdd(Vote, MAX_int64);
				Joined = Leader == Pair.Key ? 0 : FMath::Min(Joined, Int(M, TEXT("joined")));
			}
			else
			{
				M.RemoveField(TEXT("vote"));
				bWaiting |= bCanVote;
			}
		}
		if (!bExpired && bWaiting && (Mode == TEXT("vote") || Counts.IsEmpty())) return true;
		FString Winner;
		for (const auto& Pair : Counts)
			if (Winner.IsEmpty() || Pair.Value > Counts[Winner] ||
				(Pair.Value == Counts[Winner] && Earliest[Pair.Key] < Earliest[Winner])) Winner = Pair.Key;
		if (!Winner.IsEmpty())
		{
			const auto* Price = Obj(*Obj(Nodes, Winner), TEXT("price"));
			if (Price)
			{
				const auto* Payer = Obj(Members, Str(*Price, TEXT("payer")));
				if (!Payer || Bool(*Payer, TEXT("observer")) || Int(*Payer, TEXT("joined_at")) >= Int(S, TEXT("step")))
					return Close(C, S, TEXT("payer_unavailable"));
				// A ballot authorizes a proposal only. The payer gets a new, private prompt.
				S.SetStringField(TEXT("phase"), TEXT("confirming"));
				S.SetStringField(TEXT("proposal"), Winner);
				Refresh(S);
				return true;
			}
			Event(C, S, TEXT("dialogue_option_selected"), Leader, Winner);
			return Walk(C, S, Winner);
		}
		const FString Fallback = Str(Node, bExpired ? TEXT("late") : TEXT("empty"));
		if (bExpired && Node.HasField(TEXT("late_guard")))
		{
			FJsonObject Test;
			Test.SetField(TEXT("guard"), Node.Values[TEXT("late_guard")]);
			if (!Eligible(C, Test, Leader)) return Close(C, S, TEXT("timeout"));
		}
		return Fallback.IsEmpty() ? Close(C, S, bExpired ? TEXT("timeout") : TEXT("no_choices")) : Walk(C, S, Fallback);
	}

	static bool View(FESGContext& C, FJsonObject& S, const FString& Culture = TEXT("en"))
	{
		const auto* M = Obj(Ensure(S, TEXT("members")), C.Issuer);
		if (!M || (Obj(S, TEXT("revoked")) && Obj(S, TEXT("revoked"))->HasField(C.Issuer))) return C.Fail(TEXT("not_member"));
		auto Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("membership"), Str(*M, TEXT("membership")));
		const FString Saved = Str(S, TEXT("phase"));
		const FString Phase = Saved != TEXT("closed") && !ProviderAvailable(S) ? TEXT("suspended") : Saved;
		Result->SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")));
		for (const TCHAR* Field : { TEXT("session"), TEXT("phase"), TEXT("step"), TEXT("offer"), TEXT("graph_version"), TEXT("outcome") })
			if (S.HasField(Field)) Result->SetField(Field, S.Values[Field]);
		Result->SetStringField(TEXT("phase"), Phase);
		if (Phase == TEXT("waiting"))
		{
			Result->SetStringField(TEXT("text"), Str(S, TEXT("text")));
			if (const auto* SpeechView = Obj(*M, TEXT("speech")))
				if (!Caption(C, *SpeechView, Culture, *Result)) return false;
			Result->SetNumberField(TEXT("ends_at"), Int(S, TEXT("ends_at")));
			const auto& Nodes = Ensure(S, TEXT("nodes"));
			const auto& Node = *Obj(Nodes, Str(S, TEXT("node")));
			FValues Options;
			if (CanDecide(S, Node, C.Issuer, *M))
			{
				const auto Current = Available(C, S, Node, C.Issuer, *M);
				const bool bFresh = SameMenu(*M, Current);
				Result->SetBoolField(TEXT("needs_refresh"), !bFresh);
				if (bFresh && M->HasField(TEXT("vote"))) Result->SetStringField(TEXT("vote"), Str(*M, TEXT("vote")));
				for (const auto& Edge : Current)
				{
					if (!bFresh) break;
					const auto& O = *Obj(Nodes, Edge->AsString());
					auto Option = MakeShared<FJsonObject>();
					Option->SetStringField(TEXT("edge"), Edge->AsString());
					Option->SetStringField(TEXT("button"), Str(O, TEXT("button")));
					Options.Add(MakeShared<FJsonValueObject>(Option));
				}
			}
			Result->SetArrayField(TEXT("options"), Options);
		}
		if (Phase == TEXT("confirming"))
		{
			const auto& Proposal = *Obj(Ensure(S, TEXT("nodes")), Str(S, TEXT("proposal")));
			const auto& Price = *Obj(Proposal, TEXT("price"));
			if (Str(Price, TEXT("payer")) == C.Issuer)
			{
				Result->SetStringField(TEXT("button"), Str(Proposal, TEXT("button")));
				Result->SetStringField(TEXT("key"), Str(Price, TEXT("key")));
				Result->SetNumberField(TEXT("amount"), Int(Price, TEXT("amount")));
			}
		}
		if ((Saved == TEXT("settled") || Saved == TEXT("closed") ||
			(Saved == TEXT("suspended") && Str(S, TEXT("held")) == TEXT("settled"))) && S.HasField(TEXT("receipt")) &&
			Str(S, TEXT("leader")) == C.Issuer && Str(S, TEXT("receipt_for"), Str(*M, TEXT("membership"))) == Str(*M, TEXT("membership")))
			Result->SetStringField(TEXT("receipt"), Str(S, TEXT("receipt")));
		C.Output = Result;
		return C.Error.IsEmpty();
	}

	static bool Admit(FESGContext& C, FJsonObject& S, const FString& Player, const FJsonObject& Data)
	{
		auto& Members = Ensure(S, TEXT("members"));
		auto& Used = Ensure(S, TEXT("admissions"));
		const FString Key = Str(Data, TEXT("membership"));
		if (!Id(Player) || !Id(Key) || Members.HasField(Player) || Used.HasField(Key) || Used.Values.Num() >= 128 ||
			!OptionalIds(Data, {TEXT("role")}) || !OptionalFields(Data, EJson::Boolean, {TEXT("observer")}))
			return C.Fail(TEXT("invalid_membership"));
		if (!Bool(Data, TEXT("observer")))
		{
			for (const auto& Pair : Sessions(C).Values)
			{
				const auto& Other = *Pair.Value->AsObject();
				if (&Other == &S || Str(Other, TEXT("phase")) == TEXT("closed")) continue;
				const auto* Roster = Obj(Other, TEXT("members"));
				const auto* Existing = Roster ? Obj(*Roster, Player) : nullptr;
				if (Existing && !Bool(*Existing, TEXT("observer"))) return C.Fail(TEXT("already_speaking"));
			}
		}
		Used.SetStringField(Key, Player);
		auto& M = Ensure(Members, Player);
		M.SetStringField(TEXT("membership"), Key);
		M.SetNumberField(TEXT("joined"), Used.Values.Num());
		M.SetNumberField(TEXT("joined_at"), Int(S, TEXT("step")));
		M.SetBoolField(TEXT("observer"), Bool(Data, TEXT("observer")));
		if (Data.HasField(TEXT("role"))) M.SetStringField(TEXT("role"), Str(Data, TEXT("role")));
		Event(C, S, TEXT("dialogue_started"), Player, Key);
		return true;
	}

	static bool Start(FESGContext& C, const FJsonObject& A)
	{
		const FString Session = Str(A, TEXT("session"));
		const FString Policy = Str(A, TEXT("after_load"), TEXT("continue"));
		if (C.bResolvedIntent || (Policy != TEXT("continue") && Policy != TEXT("end")) ||
			!OptionalIds(A, {TEXT("after_load"), TEXT("provider")}) ||
			!OptionalFields(A, EJson::Boolean, {TEXT("generated")}) ||
			(A.HasField(TEXT("generator_inputs")) && !Bool(A, TEXT("generated"))) ||
			A.HasField(TEXT("provider")) != A.HasField(TEXT("provider_version")) ||
			!OptionalIntegers(A, {TEXT("provider_version"), TEXT("graph_version")}, 1, MAX_int32)) return C.Fail(TEXT("invalid_dialogue"));
		auto& State = Sessions(C);
		if (!Id(Session) || State.HasField(Session) || Bool(A, TEXT("observer")) ||
			!OptionalFields(A, EJson::Object, {TEXT("texts"), TEXT("args")}) || !OptionalFields(A, EJson::Array, {TEXT("members")}))
			return C.Fail(TEXT("invalid_dialogue"));
		TSharedPtr<FJsonObject> Generated;
		FString Contract;
		if (Bool(A, TEXT("generated")) && !Generate(C, A, Generated, Contract)) return false;
		const FJsonObject& Definition = Generated ? *Generated : A;
		const FString Entry = Str(Definition, TEXT("entry"), TEXT("start"));
		const auto* Nodes = Obj(Definition, TEXT("nodes"));
		if (!Nodes || Nodes->Values.Num() > 512) return C.Fail(TEXT("invalid_dialogue"));
		auto Compiled = Clone(*Nodes);
		if (!PrepareGraph(*Compiled) || !Graph(*Compiled, Entry)) return C.Fail(TEXT("invalid_dialogue"));
		auto& S = Ensure(State, Session);
		S.SetStringField(TEXT("session"), Session);
		S.SetStringField(TEXT("entry"), Entry);
		S.SetStringField(TEXT("after_load"), Policy);
		S.SetNumberField(TEXT("graph_version"), Int(Definition, TEXT("graph_version"), 1));
		if (Generated)
		{
			S.SetStringField(TEXT("generator_contract"), Contract);
			if (!BindProviders(S, *Compiled)) return C.Fail(TEXT("missing_provider"));
		}
		if (A.HasField(TEXT("provider")))
		{
			S.SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
			S.SetNumberField(TEXT("provider_version"), Int(A, TEXT("provider_version")));
		}
		S.SetNumberField(TEXT("offer"), 0);
		S.SetStringField(TEXT("leader"), C.Issuer);
		S.SetNumberField(TEXT("seed"), Int(A, TEXT("seed")));
		S.SetObjectField(TEXT("nodes"), Compiled);
		if (const auto* Texts = Obj(Definition, TEXT("texts"))) S.SetObjectField(TEXT("texts"), Clone(*Texts));
		if (!BindArguments(C, S, *Obj(*Compiled, Entry), A)) return false;
		if (!Admit(C, S, C.Issuer, A)) return false;
		for (const auto& V : Arr(A, TEXT("members")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_member"));
			if (!Admit(C, S, Str(*V->AsObject(), TEXT("player")), *V->AsObject())) return false;
		}
		return Walk(C, S, Entry) && View(C, S, Str(A, TEXT("culture"), TEXT("en")));
	}

	// Reopening never walks back through a paid step. Only a host may attest to a generator,
	// remap a saved definition or revoke a participant after their access changes.
	static bool Recover(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		auto& State = Sessions(C);
		const FString Key = Str(A, TEXT("session"));
		if (!Obj(State, Key)) return C.Fail(TEXT("missing_session"));
		auto& S = Ensure(State, Key);
		const FString Phase = Str(S, TEXT("phase"));
		const bool Revoke = C.Operation == TEXT("dialogue_revoke");
		if (Phase == TEXT("moving") || (!Revoke && Phase == TEXT("closed"))) return C.Fail(TEXT("session_closed"));
		if (Int(A, TEXT("step"), -1) != Int(S, TEXT("step")) || Int(A, TEXT("offer"), -1) != Int(S, TEXT("offer")) ||
			Int(A, TEXT("service_revision"), -1) != Int(S, TEXT("service_revision"))) return C.Fail(TEXT("stale_offer"));
		const FString Prior = Phase == TEXT("suspended") ? Str(S, TEXT("held")) : Phase;
		if (Revoke)
		{
			const FString Player = Str(A, TEXT("player"));
			const auto* Member = Obj(Ensure(S, TEXT("members")), Player);
			auto& Revoked = Ensure(S, TEXT("revoked"));
			if (!Member || Revoked.HasField(Player) || Str(A, TEXT("membership")) != Str(*Member, TEXT("membership")))
				return C.Fail(TEXT("not_member"));
			Revoked.SetBoolField(Player, true);
			if (Phase == TEXT("closed")) return true;
		}
		if (Revoke || Str(S, TEXT("after_load")) == TEXT("end") || S.HasField(TEXT("close_after")))
		{
			const FString Outcome = Revoke ? TEXT("revoked") : Str(S, TEXT("close_after"), TEXT("after_load"));
			if (Prior == TEXT("reconciling"))
			{
				S.SetStringField(TEXT("phase"), Prior);
				S.SetStringField(TEXT("close_after"), Outcome);
				C.Output->SetBoolField(TEXT("reconcile"), true);
				return true;
			}
			return Close(C, S, Outcome);
		}
		if (!OptionalFields(A, EJson::Boolean, {TEXT("compatible")})) return C.Fail(TEXT("invalid_migration"));
		const bool bAttest = !S.HasField(TEXT("generator_contract")) || A.HasField(TEXT("provider")) || A.HasField(TEXT("provider_version"));
		const bool bMissing = !ProviderAvailable(S) || (bAttest && S.HasField(TEXT("provider")) &&
			(Str(A, TEXT("provider")) != Str(S, TEXT("provider")) || Int(A, TEXT("provider_version")) != Int(S, TEXT("provider_version"))));
		const auto* Pinned = Obj(S, TEXT("nodes"));
		const auto Copy = Pinned ? Clone(*Pinned) : MakeShared<FJsonObject>();
		const bool bInvalid = !PrepareGraph(*Copy) || !Graph(*Copy, Str(S, TEXT("entry"), TEXT("start"))) || !CompatibleFrames(S, *Copy);
		if (bMissing || bInvalid || !Bool(A, TEXT("compatible"), true))
		{
			S.SetStringField(TEXT("held"), Prior);
			S.SetStringField(TEXT("phase"), TEXT("suspended"));
			C.Output->SetStringField(TEXT("phase"), TEXT("suspended"));
			C.Output->SetStringField(TEXT("reason"), bMissing ? TEXT("missing_provider") :
				(bInvalid ? TEXT("invalid_frame") : TEXT("incompatible_graph")));
			return true;
		}
		const int64 Version = Int(S, TEXT("graph_version"), 1);
		const bool Migrate = A.HasField(TEXT("node_map")) || A.HasField(TEXT("text_map")) ||
			A.HasField(TEXT("speaker_map")) || A.HasField(TEXT("memory_map"));
		if (Migrate)
		{
			const int64 New = Int(A, TEXT("graph_version"));
			if (New <= Version || New > MAX_int32 || Prior == TEXT("reconciling") ||
				!RenamePinned(S, A, C.State(TEXT("dialogue"))) ||
				!CompatibleFrames(S, Ensure(S, TEXT("nodes"))) ||
				!Graph(Ensure(S, TEXT("nodes")), Str(S, TEXT("entry"), TEXT("start")))) return C.Fail(TEXT("invalid_migration"));
			S.SetNumberField(TEXT("graph_version"), New);
		}
		else if (A.HasField(TEXT("graph_version")) && Int(A, TEXT("graph_version")) != Version)
			return C.Fail(TEXT("invalid_migration"));
		S.SetStringField(TEXT("phase"), Prior);
		S.RemoveField(TEXT("held"));
		bool Changed = false;
		if (Prior == TEXT("waiting") || Prior == TEXT("confirming"))
		{
			const auto* N = Obj(Ensure(S, TEXT("nodes")), Str(S, TEXT("node")));
			if (!N || !Snapshot(C, S, *N, false, false, Changed)) return C.Fail(TEXT("invalid_migration"));
			if (Changed && Prior == TEXT("confirming"))
			{
				S.SetStringField(TEXT("phase"), TEXT("waiting"));
				S.RemoveField(TEXT("proposal"));
			}
		}
		if (Changed || Migrate) S.SetNumberField(TEXT("offer"), Int(S, TEXT("offer")) + 1);
		C.Output = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("phase"), TEXT("offer"), TEXT("graph_version")})
			if (S.HasField(Field)) C.Output->SetField(Field, S.Values[Field]);
		return true;
	}

	enum class EMove { View, Join, Choose, Continue, Leave, Timeout, Refresh, Transfer, Resume, Confirm, Sync, Dispatch, Reconcile };
	template<EMove Move>
	static bool Act(FESGContext& C, const FJsonObject& A)
	{
		auto& State = Sessions(C);
		const FString Key = Str(A, TEXT("session"));
		if (!Obj(State, Key)) return C.Fail(TEXT("missing_session"));
		auto& S = Ensure(State, Key);
		const bool bSettlement = (Move == EMove::Resume || Move == EMove::Reconcile) &&
			Str(S, TEXT("phase")) == TEXT("suspended") && Str(S, TEXT("held")) == TEXT("reconciling");
		const FString Phase = bSettlement ? TEXT("reconciling") : Str(S, TEXT("phase"));
		const FString Culture = Str(A, TEXT("culture"), TEXT("en"));
		if (Phase == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));
		if (C.bResolvedIntent && Move != EMove::View && Move != EMove::Choose && Move != EMove::Confirm &&
			Move != EMove::Continue && Move != EMove::Leave) return C.Fail(TEXT("dialogue_authority"));
		if (C.bResolvedIntent && Move != EMove::View && !A.HasTypedField<EJson::Number>(TEXT("service_revision")))
			return C.Fail(TEXT("stale_offer"));
		if (Move != EMove::Resume && Move != EMove::Reconcile && Obj(S, TEXT("revoked")) &&
			Obj(S, TEXT("revoked"))->HasField(C.Issuer)) return C.Fail(TEXT("not_member"));
		if (Move == EMove::View)
		{
			const auto* Viewer = Obj(Ensure(S, TEXT("members")), C.Issuer);
			if (A.HasField(TEXT("membership")) && (!Viewer || Str(*Viewer, TEXT("membership")) != Str(A, TEXT("membership"))))
				return C.Fail(TEXT("not_member"));
			return View(C, S, Culture);
		}
		if (Phase == TEXT("closed")) return C.Fail(TEXT("session_closed"));
		if (Phase == TEXT("suspended") || ((S.HasField(TEXT("close_after")) || !ProviderAvailable(S)) &&
			!((Move == EMove::Resume || Move == EMove::Reconcile) && Phase == TEXT("reconciling"))))
			return C.Fail(TEXT("dialogue_suspended"));
		if (Move == EMove::Join)
		{
			const auto* Present = Obj(Ensure(S, TEXT("members")), C.Issuer);
			if (Present && Str(*Present, TEXT("membership")) == Str(A, TEXT("membership"))) return View(C, S, Culture);
			if (!Admit(C, S, C.Issuer, A)) return false;
			if (Phase == TEXT("waiting"))
			{
				const auto& Line = *Obj(Ensure(S, TEXT("nodes")), Str(S, TEXT("node")));
				auto& Joined = Ensure(Ensure(S, TEXT("members")), C.Issuer);
				Joined.SetArrayField(TEXT("edges"), FValues{});
				if (!SelectText(C, S, Line, C.Issuer, Ensure(Joined, TEXT("speech")))) return false;
			}
			return View(C, S, Culture);
		}
		auto& Members = Ensure(S, TEXT("members"));
		const auto* M = Obj(Members, C.Issuer);
		const bool bHost = Move == EMove::Timeout || Move == EMove::Refresh || Move == EMove::Resume ||
			Move == EMove::Sync || Move == EMove::Dispatch || Move == EMove::Reconcile;
		if ((!bHost && (!M || Str(*M, TEXT("membership")) != Str(A, TEXT("membership")))) ||
			Int(A, TEXT("step"), -1) != Int(S, TEXT("step")) || Int(A, TEXT("offer"), -1) != Int(S, TEXT("offer")) ||
			Int(A, TEXT("service_revision")) != Int(S, TEXT("service_revision"))) return C.Fail(TEXT("stale_offer"));
		const bool bLeader = Str(S, TEXT("leader")) == C.Issuer;
		const auto* At = Obj(Ensure(S, TEXT("nodes")), Str(S, TEXT("node")));
		if (!At) return C.Fail(TEXT("invalid_dialogue"));
		const auto& Node = *At;
		const bool bExpired = Int(S, TEXT("ends_at")) > 0 && C.Now >= Int(S, TEXT("ends_at"));
		bool Changed = false;
		if (Phase == TEXT("waiting") || Phase == TEXT("confirming"))
		{
			FString Redirect;
			if (Node.HasField(TEXT("interrupt")) && Eligible(C, Node, Str(S, TEXT("leader")))) Redirect = Str(Node, TEXT("interrupt"));
			if (!Route(C, S, Node, TEXT("interrupts"), Redirect)) return false;
			if (!Redirect.IsEmpty())
			{
				if (!Walk(C, S, Redirect)) return false;
				C.Output = MakeShared<FJsonObject>();
				return !M || View(C, S, Culture);
			}
		}
		if (Phase == TEXT("confirming"))
		{
			const FString Edge = Str(S, TEXT("proposal"));
			const auto& Option = *Obj(Ensure(S, TEXT("nodes")), Edge);
			const auto& Price = *Obj(Option, TEXT("price"));
			if (Move == EMove::Refresh || Move == EMove::Sync)
			{
				if (!Snapshot(C, S, Node, Move == EMove::Refresh, false, Changed)) return false;
				if (Move == EMove::Sync && !Changed) return true;
				S.SetStringField(TEXT("phase"), TEXT("waiting"));
				Refresh(S);
				return Resolve(C, S, Node, {}, bExpired);
			}
			if (Move == EMove::Leave) return Close(C, S, TEXT("left"));
			if (Move != EMove::Confirm || C.Issuer != Str(Price, TEXT("payer")) ||
				!A.HasTypedField<EJson::Boolean>(TEXT("accept"))) return C.Fail(TEXT("confirmation_unavailable"));
			if (!Bool(A, TEXT("accept"))) return Close(C, S, TEXT("declined")) && View(C, S, Culture);
			if (!Snapshot(C, S, Node, false, true, Changed) || !Eligible(C, Option, C.Issuer)) return C.Fail(TEXT("choice_unavailable"));
			FJsonObject Debit;
			Debit.SetStringField(TEXT("key"), Str(Price, TEXT("key")));
			Debit.SetNumberField(TEXT("amount"), -Int(Price, TEXT("amount")));
			if (!C.Run(TEXT("rule_change"), Debit)) return false;
			Event(C, S, TEXT("dialogue_option_selected"), C.Issuer, Edge);
			return Walk(C, S, Edge) && View(C, S, Culture);
		}
		if (Move == EMove::Confirm) return C.Fail(TEXT("confirmation_unavailable"));
		if (Phase == TEXT("waiting") && bExpired && (Move == EMove::Transfer || Move == EMove::Leave))
			return C.Fail(TEXT("choice_unavailable"));
		if (Move == EMove::Transfer)
		{
			const FString Target = Str(A, TEXT("to"));
			const auto* Successor = Obj(Members, Target);
			if (!bLeader || !Successor || Bool(*Successor, TEXT("observer")) || Target == C.Issuer ||
				(Phase != TEXT("waiting") && Phase != TEXT("service")))
				return C.Fail(TEXT("transfer_denied"));
			S.SetStringField(TEXT("leader"), Target);
			Ensure(Members, Target).SetNumberField(TEXT("joined_at"), 0);
			if (Phase == TEXT("service")) S.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")) + 1);
			Refresh(S);
			if (Phase == TEXT("waiting") && (!Snapshot(C, S, Node, false, false, Changed) ||
				(!Arr(Node, TEXT("options")).IsEmpty() && !Resolve(C, S, Node, {}, false)))) return false;
			return View(C, S, Culture);
		}
		if (Move == EMove::Resume || Move == EMove::Dispatch || Move == EMove::Reconcile)
		{
			if (Str(A, TEXT("operation")) != Str(S, TEXT("operation")) || Str(A, TEXT("service")) != Str(Node, TEXT("service")))
				return C.Fail(TEXT("invalid_service"));
			const bool bExternal = Bool(Node, TEXT("external"));
			const FString Dispatch = Str(A, TEXT("dispatch"));
			if (Move == EMove::Dispatch)
			{
				auto& Used = Ensure(S, TEXT("dispatches"));
				if (!bExternal || Phase != TEXT("service") || !Id(Dispatch) || Used.HasField(Dispatch) || Used.Values.Num() >= 128)
					return C.Fail(TEXT("invalid_service"));
				Used.SetNumberField(Dispatch, Int(S, TEXT("service_revision")));
				S.SetStringField(TEXT("dispatch"), Dispatch);
				S.SetStringField(TEXT("phase"), TEXT("reconciling"));
				return true;
			}
			if (bExternal && (Phase != TEXT("reconciling") || Dispatch != Str(S, TEXT("dispatch"))))
				return C.Fail(TEXT("invalid_service"));
			if (Move == EMove::Reconcile)
			{
				if (!bExternal || !Bool(A, TEXT("not_applied")) || A.HasField(TEXT("receipt"))) return C.Fail(TEXT("invalid_service"));
				if (S.HasField(TEXT("close_after"))) return Close(C, S, Str(S, TEXT("close_after")));
				S.SetStringField(bSettlement ? TEXT("held") : TEXT("phase"), TEXT("service"));
				S.SetNumberField(TEXT("service_revision"), Int(S, TEXT("service_revision")) + 1);
				S.RemoveField(TEXT("dispatch"));
				Refresh(S);
				return true;
			}
			if ((!bExternal && Phase != TEXT("service")) || !Id(Str(A, TEXT("receipt")))) return C.Fail(TEXT("invalid_service"));
			S.SetStringField(TEXT("receipt"), Str(A, TEXT("receipt")));
			S.SetStringField(TEXT("receipt_for"), Str(*Obj(Members, Str(S, TEXT("leader"))), TEXT("membership")));
			S.SetStringField(bSettlement ? TEXT("held") : TEXT("phase"), TEXT("settled"));
			if (S.HasField(TEXT("close_after"))) return Close(C, S, Str(S, TEXT("close_after")));
			return true;
		}
		if (Move == EMove::Leave)
		{
			if (bLeader && Phase != TEXT("waiting")) return C.Fail(TEXT("service_busy"));
			Members.RemoveField(C.Issuer);
			Event(C, S, TEXT("dialogue_ended"), C.Issuer, TEXT("left"));
			if (bLeader)
			{
				FString Successor;
				int64 First = MAX_int64;
				for (const auto& Pair : Members.Values)
				{
					const auto& Member = *Pair.Value->AsObject();
					if (!Bool(Member, TEXT("observer")) && Int(Member, TEXT("joined")) < First)
					{
						Successor = Pair.Key;
						First = Int(Member, TEXT("joined"));
					}
				}
				if (Successor.IsEmpty()) return Close(C, S, TEXT("left"));
				S.SetStringField(TEXT("leader"), Successor);
				Ensure(Members, Successor).SetNumberField(TEXT("joined_at"), 0);
			}
			if (Phase == TEXT("waiting")) S.SetNumberField(TEXT("offer"), Int(S, TEXT("offer")) + 1);
			if (Phase == TEXT("waiting") && !Snapshot(C, S, Node, false, false, Changed)) return false;
			return Phase != TEXT("waiting") || Arr(Node, TEXT("options")).IsEmpty() || Resolve(C, S, Node, {}, false);
		}
		if (Phase == TEXT("settled") && Move == EMove::Continue && bLeader)
			return Walk(C, S, Str(Node, TEXT("next"))) && View(C, S, Culture);
		if (Phase != TEXT("waiting")) return C.Fail(TEXT("dialogue_busy"));
		if (Move == EMove::Timeout || Move == EMove::Refresh || Move == EMove::Sync)
		{
			if (bExpired) return Resolve(C, S, Node, {}, true);
			if (Move == EMove::Timeout) return C.Fail(TEXT("too_early"));
			if (!Snapshot(C, S, Node, Move == EMove::Refresh, false, Changed)) return false;
			if (Move == EMove::Sync)
			{
				if (!Changed) return true;
				S.SetNumberField(TEXT("offer"), Int(S, TEXT("offer")) + 1);
			}
			else Refresh(S);
			return Arr(Node, TEXT("options")).IsEmpty() || Resolve(C, S, Node, {}, false);
		}
		if (bExpired || Bool(*M, TEXT("observer")) || Int(*M, TEXT("joined_at")) >= Int(S, TEXT("step")))
			return C.Fail(TEXT("choice_unavailable"));
		if (Move == EMove::Continue)
		{
			if (!bLeader || !Arr(Node, TEXT("options")).IsEmpty()) return C.Fail(TEXT("cannot_continue"));
			return Walk(C, S, Str(Node, TEXT("next"))) && View(C, S, Culture);
		}
		if ((!bLeader && Str(Node, TEXT("decides"), TEXT("leader")) == TEXT("leader")) || !Id(Str(A, TEXT("edge"))))
			return C.Fail(TEXT("choice_unavailable"));
		if (Move != EMove::Choose || !Snapshot(C, S, Node, false, true, Changed)) return C.Fail(TEXT("stale_offer"));
		return Resolve(C, S, Node, Str(A, TEXT("edge")), false) && View(C, S, Culture);
	}

	// Internal transitions can run a final guard or nested command. They must never return its private output.
	template<EMove Move>
	static bool Transition(FESGContext& C, const FJsonObject& A)
	{
		if (!Act<Move>(C, A)) return false;
		C.Output = MakeShared<FJsonObject>();
		return true;
	}
}

void RegisterESGDialogue()
{
	using namespace ESG::Dialogue;
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_start"), &Start);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_restore"), &Recover);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_revoke"), &Recover);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_view"), &Act<EMove::View>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_choose"), &Act<EMove::Choose>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_confirm"), &Act<EMove::Confirm>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_continue"), &Act<EMove::Continue>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_leave"), &Transition<EMove::Leave>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_join"), &Act<EMove::Join>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_timeout"), &Transition<EMove::Timeout>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_refresh"), &Transition<EMove::Refresh>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_transfer"), &Act<EMove::Transfer>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_resume"), &Act<EMove::Resume>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_dispatch"), &Act<EMove::Dispatch>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_reconcile"), &Act<EMove::Reconcile>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_sync"), &Transition<EMove::Sync>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_replay"), &Speech<ESpeech::Replay>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_say_line"), &Speech<ESpeech::Say>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_deliver"), &Speech<ESpeech::Deliver>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_times"), &Speech<ESpeech::Times>);
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_visited"), &Speech<ESpeech::Visited>);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueTest, "UnrealExtendedSQLGameplay.Dialogue.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	if (!TestTrue(TEXT("Start a vote"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"crossing","membership":"a","members":[{"player":"bo","membership":"b"}],
		"nodes":{"start":{"type":"start","next":"fare"},
			"fare":{"type":"line","text":"price","decides":"vote","options":["pay","walk"],"timeout":100},
			"pay":{"type":"option","button":"buy","next":"trade"},
			"walk":{"type":"option","button":"leave","next":"end"},
			"trade":{"type":"step","service":"shop","operation":"ticket","next":"end"},
			"end":{"type":"end","outcome":"journey","complete":true}}
	})")))) return false;
	TestTrue(TEXT("Leader approval"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"crossing","membership":"a","step":2,"offer":1,"edge":"pay"})")));
	C.Issuer = TEXT("bo");
	TestFalse(TEXT("Reject borrowed membership"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"crossing","membership":"a","step":2,"offer":1,"edge":"pay"})")));
	TestTrue(TEXT("Tie goes to leader"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"crossing","membership":"b","step":2,"offer":1,"edge":"walk"})")));
	TestEqual(TEXT("Service started"), Str(*C.Output, TEXT("phase")), FString(TEXT("service")));
	C.Issuer = TEXT("ada");
	TestTrue(TEXT("Transfer"), Run(TEXT("dialogue_transfer"), TEXT(R"({"session":"crossing","membership":"a","step":4,"offer":1,"service_revision":1,"to":"bo"})")));
	TestFalse(TEXT("Reject stale owner"), Run(TEXT("dialogue_resume"), TEXT(R"({"session":"crossing","step":4,"offer":1,"service_revision":1,"service":"shop","operation":"ticket","receipt":"paid"})")));
	TestTrue(TEXT("Resume"), Run(TEXT("dialogue_resume"), TEXT(R"({"session":"crossing","step":4,"offer":2,"service_revision":2,"service":"shop","operation":"ticket","receipt":"paid"})")));
	C.Issuer = TEXT("bo");
	TestTrue(TEXT("Read receipt"), Run(TEXT("dialogue_view"), TEXT(R"({"session":"crossing"})")));
	TestEqual(TEXT("Frozen receipt"), Str(*C.Output, TEXT("receipt")), FString(TEXT("paid")));
	TestTrue(TEXT("Acknowledge"), Run(TEXT("dialogue_continue"), TEXT(R"({"session":"crossing","membership":"b","step":4,"offer":2,"service_revision":2})")));
	TestFalse(TEXT("Already closed"), Run(TEXT("dialogue_continue"), TEXT(R"({"session":"crossing","membership":"b","step":4,"offer":2,"service_revision":2})")));
	TestFalse(TEXT("Reject silent loops"), Run(TEXT("dialogue_start"), TEXT(R"({"session":"cycle","membership":"x","nodes":{"start":{"type":"start","next":"start"}}})")));
	TestTrue(TEXT("Ambient line"), Run(TEXT("dialogue_say_line"), TEXT(R"({"occurrence":"welcome_1","text":"welcome","cooldown":5})")));
	TestTrue(TEXT("Read listener history"), Run(TEXT("dialogue_times"), TEXT(R"({"key":"welcome"})")));
	TestEqual(TEXT("Preview does not count"), Int(*C.Output, TEXT("count")), int64(0));
	TestTrue(TEXT("Mark once"), Run(TEXT("dialogue_deliver"), TEXT(R"({"occurrence":"welcome_1"})")));
	TestFalse(TEXT("Drop repeated callback"), Run(TEXT("dialogue_deliver"), TEXT(R"({"occurrence":"welcome_1"})")));
	TestTrue(TEXT("Read committed history"), Run(TEXT("dialogue_times"), TEXT(R"({"key":"welcome"})")));
	TestEqual(TEXT("One line delivered"), Int(*C.Output, TEXT("count")), int64(1));
	TestTrue(TEXT("Wait after a call, check and roll"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"road","membership":"b2","nodes":{
			"start":{"type":"start","next":"call"},
			"call":{"type":"call","entry":"test","next":"now"},
			"test":{"type":"check","guard":{"key":"trust","min":1},"yes":"return","no":"roll"},
			"roll":{"type":"roll","yes":"return","no":"return"},
			"return":{"type":"end"},
			"now":{"type":"line","variants":["hi","hello"],"next":"success","timeout":100,"late":"gone"},
			"success":{"type":"end"},"gone":{"type":"end"}
		}})")));
	C.Now = 100;
	const TCHAR* Late = TEXT(R"({"session":"road","membership":"b2","step":6,"offer":1})");
	TestFalse(TEXT("Reject at deadline"), Run(TEXT("dialogue_continue"), Late));
	TestTrue(TEXT("Timer wins"), Run(TEXT("dialogue_timeout"), Late));
	TestTrue(TEXT("Read outcome"), Run(TEXT("dialogue_view"), TEXT(R"({"session":"road"})")));
	TestEqual(TEXT("Follow late edge"), Str(*C.Output, TEXT("outcome")), FString(TEXT("gone")));
	TestTrue(TEXT("Begin leader handoff"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"relay","membership":"b3","members":[{"player":"ada","membership":"a3"},{"player":"cam","membership":"c3"}],
		"nodes":{"start":{"type":"start","next":"line"},
			"line":{"type":"line","options":["go"]},"go":{"type":"option","button":"go","next":"open"},
			"open":{"type":"line","decides":"anyone","options":["take"]},
			"take":{"type":"option","button":"take","next":"closed"},
			"closed":{"type":"line","options":["hidden"],"empty":"finish"},
			"hidden":{"type":"option","button":"hidden","only":"dee","next":"finish"},"finish":{"type":"end"}}
	})")));
	C.Issuer = TEXT("cam");
	TestFalse(TEXT("Leader only"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"relay","membership":"c3","offer":1,"step":2,"edge":"go"})")));
	C.Issuer = TEXT("bo");
	TestTrue(TEXT("Departed leader"), Run(TEXT("dialogue_leave"), TEXT(R"({"session":"relay","membership":"b3","offer":1,"step":2})")));
	C.Issuer = TEXT("ada");
	TestTrue(TEXT("First remaining member takes control"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"relay","membership":"a3","offer":2,"step":2,"edge":"go"})")));
	C.Issuer = TEXT("cam");
	TestTrue(TEXT("Anyone can answer"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"relay","membership":"c3","offer":3,"step":4,"edge":"take"})")));
	TestEqual(TEXT("No visible options uses empty exit"), Str(*C.Output, TEXT("outcome")), FString(TEXT("finish")));
	TestTrue(TEXT("Schedule interrupt"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"alarm","membership":"c4","nodes":{"start":{"type":"start","next":"line"},
			"line":{"type":"line","next":"end","timeout":1,"guard":{"key":"alarm"},"interrupt":"exit"},
			"end":{"type":"end"},"exit":{"type":"end"}}})")));
	C.Now = 101;
	TestTrue(TEXT("Set alarm"), Run(TEXT("rule_fact"), TEXT(R"({"key":"alarm","value":1})")));
	TestTrue(TEXT("Interrupt at exact deadline"), Run(TEXT("dialogue_timeout"), TEXT(R"({"session":"alarm","offer":1,"step":2})")));
	TestTrue(TEXT("Read alarm"), Run(TEXT("dialogue_view"), TEXT(R"({"session":"alarm"})")));
	TestEqual(TEXT("Interrupt wins"), Str(*C.Output, TEXT("outcome")), FString(TEXT("exit")));
	TestFalse(TEXT("Stale alarm"), Run(TEXT("dialogue_timeout"), TEXT(R"({"session":"alarm","offer":1,"step":2})")));
	return true;
}
#endif
