// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGPlan.h"
#include "ESGValidation.h"

// Earning and paying are two things. Earning freezes who gets what in the same moment as the decision and always
// succeeds. Paying runs the frozen steps later, by hand or by itself, and may have to wait.
namespace ESG::Quests
{
	static const TCHAR* RewardFields = TEXT("reward_id allocation beneficiary fallback minimum split share_of automatic delay ready_when actions when_earned choices chooser data");

	static bool Mentions(const FValue& Value, const TCHAR* Token)
	{
		bool bFound = false;
		Filled(Value, [&](const FString& Text)
		{
			bFound |= Text == Token;
			return FValue();
		});
		return bFound;
	}

	static bool CheckAward(FESGContext& C, const FRow& Reward)
	{
		if (!CheckFields(C, Reward, RewardFields, TEXT("invalid_reward"))) return false;
		if (!OptionalFields(Reward, EJson::Boolean, {TEXT("automatic")}) || !OptionalIntegers(Reward, {TEXT("delay")}, 0, MaxUnits)) return C.Fail(TEXT("invalid_reward"));
		if (!CheckCondition(C, Reward, TEXT("ready_when")) || !CheckActions(C, Reward, TEXT("when_earned"), TEXT("invalid_reward"))) return false;
		const bool bShared = Str(Reward, TEXT("allocation")) == TEXT("shared");
		const bool bSplit = Reward.HasField(TEXT("split"));
		auto Fits = [&](const FRow& Terms)
		{
			if (!CheckActions(C, Terms, TEXT("actions"), TEXT("invalid_reward"), true)) return false;
			// A share exists only where something is shared out.
			return bSplit || !Mentions(Terms.TryGetField(TEXT("actions")), TEXT("$share")) || C.Fail(TEXT("invalid_reward"));
		};
		if (!Reward.HasField(TEXT("choices"))) return Reward.HasField(TEXT("chooser")) ? C.Fail(TEXT("invalid_reward")) : Fits(Reward);
		const auto* Options = Obj(Reward, TEXT("choices"));
		if (!Options || Options->Values.IsEmpty() || Options->Values.Num() > 16 || Reward.HasField(TEXT("actions")) || bShared != Reward.HasField(TEXT("chooser"))) return C.Fail(TEXT("invalid_reward"));
		for (const auto& Pair : Options->Values)
		{
			if (!Id(FString(*Pair.Key)) || !AsRow(Pair.Value)) return C.Fail(TEXT("invalid_reward"));
			if (!CheckFields(C, *AsRow(Pair.Value), TEXT("actions data"), TEXT("invalid_reward")) || !Fits(*AsRow(Pair.Value))) return false;
		}
		return true;
	}

	/** Time, a condition or a count from before can end a step. Then nobody did it. */
	static bool EndsAlone(const FRow& Step)
	{
		return (Step.HasField(TEXT("duration")) && Str(Step, TEXT("when_over")) == TEXT("done")) || Step.HasField(TEXT("done_when")) ||
			(Step.HasField(TEXT("measure")) && !Step.HasField(TEXT("hand_in"))) || Step.HasField(TEXT("evidence"));
	}
	/** Whether somebody can do a part of this step at all. */
	static bool HasWork(const FRow& Step) { return Step.HasField(TEXT("event")) || Step.HasField(TEXT("hand_in")); }

	bool CheckTerms(FESGContext& C, const FRow& Quest, const FRow& A, TSet<FString>& RewardIds, bool bStep)
	{
		const bool bParticipants = A.HasField(TEXT("participants_key"));
		if (bParticipants || A.HasField(TEXT("eligible_key")))
		{
			// Snapshot rewards require a single decisive event. A state change,
			// relaxed target, timer or hand-in cannot supply its audience.
			if (!bStep || !bParticipants || !OptionalIds(A, {TEXT("participants_key"), TEXT("eligible_key")}) ||
				Str(A, TEXT("participants_key")) == Str(A, TEXT("eligible_key")) ||
				!A.HasField(TEXT("event")) || Str(A, TEXT("counts"), TEXT("events")) != TEXT("events") || CountsEarly(A) ||
				Int(A, TEXT("target"), 1) != 1 || A.HasField(TEXT("done_when")) || A.HasField(TEXT("measure")) ||
				A.HasField(TEXT("hand_in")) || Str(A, TEXT("when_over")) == TEXT("done")) return C.Fail(TEXT("invalid_audience"));
		}
		const TSet<FString> Names = NamesOf(Quest);
		const FString Holder = Str(Quest, TEXT("holder"));
		const bool bCrew = Holder == TEXT("group") || Holder == TEXT("party");
		const bool bOpenList = bCrew || Bool(Quest, TEXT("allow_roster_change"));
		// Do not let an invalid or ambiguous reward strand a reader on the earning event.
		for (const auto& V : Arr(A, TEXT("rewards")))
		{
			const auto* Reward = AsRow(V);
			if (!Reward) return C.Fail(TEXT("invalid_reward"));
			const FString Key = Str(*Reward, TEXT("reward_id"));
			const FString Kind = Str(*Reward, TEXT("allocation"), TEXT("owner"));
			const bool bAudience = Kind == TEXT("participants") || Kind == TEXT("eligible");
			if (bAudience && (!bParticipants || (Kind == TEXT("eligible") && !A.HasField(TEXT("eligible_key"))) ||
				Reward->HasField(TEXT("fallback")) || Reward->HasField(TEXT("beneficiary")) || Reward->HasField(TEXT("minimum"))))
				return C.Fail(TEXT("invalid_audience"));
			if (!CheckAward(C, *Reward)) return false;
			auto Person = [&](const TCHAR* Field) { return !Reward->HasField(Field) || Id(Str(*Reward, Field)) || Names.Contains(Str(*Reward, Field)) || Str(*Reward, Field) == TEXT("$taker"); };
			const FString From = Str(*Reward, TEXT("share_of"));
			if (!Id(Key) || RewardIds.Contains(Key) || !OptionalIds(*Reward, {TEXT("allocation")}) || !Person(TEXT("fallback")) || !Person(TEXT("beneficiary")) || !Person(TEXT("chooser")) ||
				!Positive(*Reward, TEXT("minimum"), 1) ||
				(Kind != TEXT("owner") && Kind != TEXT("members") && Kind != TEXT("shared") &&
				 Kind != TEXT("contributors") && Kind != TEXT("credited") && !bAudience) ||
				(Reward->HasField(TEXT("split")) && (Kind != TEXT("contributors") || !Positive(*Reward, TEXT("split")))) ||
				(Reward->HasField(TEXT("share_of")) && (Kind != TEXT("contributors") || !bStep || (From != TEXT("step") && From != TEXT("quest")))))
				return C.Fail(TEXT("invalid_reward"));
			// Somebody must be able to receive it. Later nobody could tell that it is missing.
			const bool bFallback = Reward->HasField(TEXT("fallback"));
			if ((Kind == TEXT("members") || Kind == TEXT("shared")) && !bFallback && !bOpenList && Arr(Quest, TEXT("members")).IsEmpty()) return C.Fail(TEXT("nobody_to_pay"));
			const FString Chooser = Str(*Reward, TEXT("chooser"));
			if (Id(Chooser) && !bOpenList && !Arr(Quest, TEXT("members")).ContainsByPredicate([&](const FValue& M) { return M->AsString() == Chooser; })) return C.Fail(TEXT("nobody_to_pay"));
			if (Kind == TEXT("credited") && !bFallback && (bStep ? EndsAlone(A) :
				Arr(A, TEXT("steps")).ContainsByPredicate([](const FValue& Step) { return AsRow(Step) && EndsAlone(*AsRow(Step)); }))) return C.Fail(TEXT("missing_beneficiary"));
			if (Kind == TEXT("contributors") && !bFallback && (bStep && From != TEXT("quest") ? !HasWork(A) :
				!Arr(Quest, TEXT("steps")).ContainsByPredicate([](const FValue& Step) { return AsRow(Step) && HasWork(*AsRow(Step)); }))) return C.Fail(TEXT("missing_beneficiary"));
			RewardIds.Add(Key);
			if (RewardIds.Num() > 128) return C.Fail(TEXT("reward_limit"));
		}
		return true;
	}

	// ---- Earning

	static void SplitShares(const TMap<FString, int64>& Pool, FRow& Recipients, FRow& Claim, int64 Total)
	{
		TArray<FString> Keys = SortedKeys(Recipients);
		TMap<FString, int64> Part;
		int64 Sum = 0;
		for (const auto& Key : Keys) Sum += Part.Add(Key, Pool.FindRef(Key));
		// Keep the products below exact. A few units more or less in two thousand millions decide nothing.
		while (Sum > MAX_int32)
		{
			Sum = 0;
			for (auto& Pair : Part) Sum += Pair.Value >>= 1;
		}
		if (!Sum) return;
		// The largest fractional remainder receives the next whole unit. Ties use stable IDs.
		Keys.Sort([&](const FString& L, const FString& R)
		{
			const int64 Left = Total * Part[L] % Sum;
			const int64 Right = Total * Part[R] % Sum;
			return Left != Right ? Left > Right : L.Compare(R, ESearchCase::CaseSensitive) < 0;
		});
		auto& Shares = Ensure(Claim, TEXT("shares"));
		int64 Left = Total;
		for (const auto& Key : Keys)
		{
			const int64 Units = Total * Part[Key] / Sum;
			Left -= Units;
			Shares.SetNumberField(Key, Units);
		}
		for (int32 I = 0; I < Keys.Num(); ++I)
		{
			const FString& Key = Keys[I];
			if (I < Left) Shares.SetNumberField(Key, Int(Shares, Key) + 1);
			else if (!Int(Shares, Key)) Recipients.RemoveField(Key);
		}
	}

	FString NameOf(const TCHAR* Prefix, const FString& Text)
	{
		uint64 Hash = 14695981039346656037ull;
		for (TCHAR Ch : Text) Hash = (Hash ^ uint64(Ch)) * 1099511628211ull;
		Hash ^= Hash >> 33;
		Hash *= 0xff51afd7ed558ccdull;
		Hash ^= Hash >> 33;
		return FString::Printf(TEXT("%s%016llx"), Prefix, Hash);
	}
	/** One name for a claim that no other claim of this world has, also when the name of a run is used again. */
	static FString ClaimName(const FString& Text) { return NameOf(TEXT("claim_"), Text); }

	void Earn(FESGContext& C, FRow& S, const FRow& Step, const FString& Actor, const FRow* Event)
	{
		const bool bQuest = &S == &Step;
		const FString From = bQuest ? FString() : Str(Step, TEXT("quest_step_id"));
		const FNames Names{&S, LastRoles(S), From};
		auto Named = [&](const FRow& Row, const TCHAR* Field)
		{
			if (Str(Row, Field) == TEXT("$taker"))
			{
				// What belongs to whoever took the quest stays theirs, also after leaving the crew.
				const FString Owner = Str(S, TEXT("owner")), Taker = Str(S, TEXT("taker"));
				return !KnowsCrew(S) ? Owner : Id(Taker) && (FCString::Strcmp(Field, TEXT("beneficiary")) == 0 || InCrew(*C.Root, S, Taker)) ? Taker : FString();
			}
			const FValue V = Filled(Row.TryGetField(Field), [&](const FString& Token) { return Names.Find(Token); });
			return V && V->Type == EJson::String && Id(V->AsString()) ? V->AsString() : FString();
		};
		for (const auto& V : Arr(Step, TEXT("rewards")))
		{
			const auto* Reward = AsRow(V);
			const FString Key = Reward ? Str(*Reward, TEXT("reward_id")) : FString();
			// What was earned once keeps its terms.
			if (!Id(Key) || Ensure(S, TEXT("claims")).HasField(Key)) continue;
			auto& Claim = Ensure(Ensure(S, TEXT("claims")), Key);
			auto& Recipients = Ensure(Claim, TEXT("recipients"));
			FString Allocation = Str(*Reward, TEXT("allocation"), TEXT("owner"));
			// Nobody can collect in the name of a crew. So one of its members collects for all. What belongs to the world comes
			// to it by itself, because it has no hands at all.
			const bool bWorld = Allocation == TEXT("owner") && Str(S, TEXT("holder")) == TEXT("world");
			if (Allocation == TEXT("owner") && HasGroup(S)) Allocation = TEXT("shared");
			// True when it is certain that nobody gets it, for example because everybody has missed the minimum.
			bool bNobody = false;
			auto Give = [&](const FString& Person) { if (Id(Person)) Recipients.SetStringField(Person, TEXT("")); };
			if (Allocation == TEXT("participants") || Allocation == TEXT("eligible"))
			{
				const FString Field = Str(Step, Allocation == TEXT("participants") ? TEXT("participants_key") : TEXT("eligible_key"));
				if (Event)
					for (const auto& Person : Arr(*Event, Field)) Give(Person->AsString());
				bNobody = Event != nullptr;
			}
			else if (Allocation == TEXT("members") || Allocation == TEXT("shared"))
			{
				if (const FRow* Crew = Obj(S, TEXT("members")))
					for (const auto& Person : Crew->Values) Give(FString(*Person.Key));
				if (Allocation == TEXT("shared"))
				{
					// When nobody took it, because the world has begun it, it is for the one of the crew who collects.
					const FString Beneficiary = Named(*Reward, TEXT("beneficiary"));
					Claim.SetStringField(TEXT("beneficiary"), Beneficiary.IsEmpty() && Str(*Reward, TEXT("beneficiary")) != TEXT("$taker") ? Str(S, TEXT("owner")) : Beneficiary);
				}
			}
			else if (Allocation == TEXT("contributors"))
			{
				// Snapshot the current attempts only. A restart discards its expired progress. The reward of a step
				// belongs to those who worked on that step.
				const bool bAll = bQuest || Str(*Reward, TEXT("share_of")) == TEXT("quest");
				TMap<FString, int64> Pool;
				if (const FRow* Progress = Obj(S, TEXT("progress")))
					for (const auto& Item : Progress->Values)
					{
						const auto* Contributions = bAll || FString(*Item.Key) == From ? Obj(*AsRow(Item.Value), TEXT("contributions")) : nullptr;
						if (!Contributions) continue;
						for (const auto& Contribution : Contributions->Values)
						{
							auto& Units = Pool.FindOrAdd(FString(*Contribution.Key));
							Units = FMath::Min(MaxUnits, Units + FMath::Max<int64>(0, Int(*Contributions, FString(*Contribution.Key))));
						}
					}
				for (const auto& Person : Pool)
				{
					bNobody |= Person.Value > 0;
					if (Person.Value >= Int(*Reward, TEXT("minimum"), 1)) Give(Person.Key);
				}
				// The host can say who did it.
				if (!bNobody && Id(Actor))
				{
					Pool.Add(Actor, 1);
					Give(Actor);
				}
				if (Reward->HasField(TEXT("split"))) SplitShares(Pool, Recipients, Claim, Int(*Reward, TEXT("split")));
			}
			else Give(Allocation == TEXT("credited") ? Actor : Str(S, TEXT("owner")));
			if (Recipients.Values.IsEmpty())
			{
				const FString Fallback = Named(*Reward, TEXT("fallback"));
				Give(Fallback);
				if (Id(Fallback) && Reward->HasField(TEXT("split"))) Ensure(Claim, TEXT("shares")).SetNumberField(Fallback, Int(*Reward, TEXT("split")));
				// Somebody earned it, but nothing says who. The host can still name the person.
				if (!Id(Fallback) && !bNobody)
				{
					Claim.SetBoolField(TEXT("unassigned"), true);
					if (Reward->HasField(TEXT("split"))) Claim.SetField(TEXT("split"), Reward->TryGetField(TEXT("split")));
				}
			}
			Claim.SetStringField(TEXT("allocation"), Allocation);
			Claim.SetStringField(TEXT("step"), From);
			Claim.SetBoolField(TEXT("quest_reward"), bQuest);
			Claim.SetArrayField(TEXT("actions"), Arr(*Reward, TEXT("actions")));
			Claim.SetNumberField(TEXT("earned"), Int(S, TEXT("cursor")));
			Claim.SetNumberField(TEXT("version"), Int(S, TEXT("version")));
			Claim.SetStringField(TEXT("name"), ClaimName(FString::Printf(TEXT("%s|%lld|%lld|%s"), *Str(S, TEXT("run")), Int(S, TEXT("admitted")), Int(S, TEXT("opening")), *Key)));
			for (const TCHAR* Field : {TEXT("choices"), TEXT("automatic"), TEXT("delay"), TEXT("ready_when"), TEXT("when_earned"), TEXT("data")})
				if (Reward->HasField(Field)) Claim.SetField(Field, Reward->Values[Field]);
			if (bWorld) Claim.SetBoolField(TEXT("automatic"), true);
			// A role can change hands before the payment. The names of this moment count.
			if (Json(*Reward).Contains(TEXT("\"$")))
				for (const TCHAR* Source : {TEXT("args"), TEXT("roles")})
					if (const FRow* Given = Obj(S, Source))
						for (const auto& Pair : Given->Values) Ensure(Claim, TEXT("names")).SetField(Pair.Key, Pair.Value);
			if (Reward->HasField(TEXT("chooser")))
			{
				// If the one who decides has left, the owner decides, or else whoever comes first.
				for (const FString& Person : {Named(*Reward, TEXT("chooser")), Str(S, TEXT("owner"))})
					if (!Claim.HasField(TEXT("chooser")) && Recipients.HasField(Person)) Claim.SetStringField(TEXT("chooser"), Person);
			}
		}
	}

	// ---- What is owed

	bool Paid(const FRow& S, const FString& Player, const FString& Key)
	{
		const auto* Claims = Obj(S, TEXT("claims"));
		const auto* Claim = Claims ? Obj(*Claims, Key) : nullptr;
		if (!Claim) return false;
		const auto* People = Obj(*Claim, TEXT("recipients"));
		if (!People) return Str(*Claim, TEXT("recipient")) == Player && Claim->HasField(TEXT("receipt"));
		return People->HasField(Player) && (Claim->HasField(TEXT("receipt")) || !Str(*People, Player).IsEmpty());
	}

	bool Owes(const FRow& S, const FString& Person)
	{
		if (Bool(S, TEXT("failure_pending")) && Person.IsEmpty()) return true;
		const auto* Claims = Obj(S, TEXT("claims"));
		if (!Claims) return false;
		for (const auto& Pair : Claims->Values)
		{
			const auto& Claim = *AsRow(Pair.Value);
			if (Claim.HasField(TEXT("receipt"))) continue;
			if (Bool(Claim, TEXT("unassigned")) && Person.IsEmpty()) return true;
			const auto* People = Obj(Claim, TEXT("recipients"));
			if (!People && (Person.IsEmpty() || Str(Claim, TEXT("recipient")) == Person)) return true;
			if (People)
				for (const auto& Who : People->Values)
					if ((Person.IsEmpty() || FString(*Who.Key) == Person) && Str(*People, FString(*Who.Key)).IsEmpty()) return true;
		}
		return false;
	}

	void Close(FESGContext& C, FRow& S)
	{
		if (IsOpen(S) || Owes(S)) S.RemoveField(TEXT("closed_at"));
		else if (!S.HasField(TEXT("closed_at"))) S.SetNumberField(TEXT("closed_at"), C.Now);
	}

	static FString DecisionKey(const FRow& Claim, const FString& Player)
	{
		return Str(Claim, TEXT("allocation")) == TEXT("shared") ? FString(TEXT("$shared")) : Player;
	}

	void MarkPaid(FRow& Claim, const FString& Person, const FString& Receipt)
	{
		const FString Decision = DecisionKey(Claim, Person);
		for (const TCHAR* Part : {TEXT("deliver"), TEXT("blocked")})
			if (Claim.HasField(Part)) Ensure(Claim, Part).RemoveField(Decision);
		if (Decision == TEXT("$shared") || !Claim.HasField(TEXT("recipients")))
		{
			Claim.SetStringField(TEXT("receipt"), Receipt);
			Claim.SetStringField(TEXT("paid_by"), Person);
		}
		else Ensure(Claim, TEXT("recipients")).SetStringField(Person, Receipt);
	}

	bool ChooseReward(FESGContext& C, FRow& S, const FRow& A)
	{
		auto& Claims = Ensure(S, TEXT("claims"));
		const FString Key = Str(A, TEXT("reward_id")), Choice = Str(A, TEXT("choice"));
		if (!Obj(Claims, Key) || Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("stale_quest"));
		auto& Claim = Ensure(Claims, Key);
		const auto* Choices = Obj(Claim, TEXT("choices"));
		const auto* People = Obj(Claim, TEXT("recipients"));
		const FString Recipient = DecisionKey(Claim, C.Issuer);
		auto& Selected = Ensure(Claim, TEXT("selected"));
		if (!Choices || !Choices->HasField(Choice) || !People || !People->HasField(C.Issuer) || Selected.HasField(Recipient) ||
			Str(Claim, TEXT("chooser"), C.Issuer) != C.Issuer || Paid(S, C.Issuer, Key) ||
			(Bool(Claim, TEXT("quest_reward")) && Str(S, TEXT("status")) == TEXT("ready"))) return C.Fail(TEXT("choice_unavailable"));
		Selected.SetStringField(Recipient, Choice);
		return true;
	}

	static void TellReward(FESGContext& C, const FRow& S, const FRow& Claim, const FString& Key, const FString& Person, const TCHAR* Event)
	{
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("subject"), Key);
		Payload.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Payload.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
		if (!Str(Claim, TEXT("step")).IsEmpty()) Payload.SetStringField(TEXT("step"), Str(Claim, TEXT("step")));
		Payload.SetStringField(TEXT("beneficiary"), Person);
		Payload.SetNumberField(TEXT("earned"), Int(Claim, TEXT("earned")));
		Payload.SetNumberField(TEXT("version"), Int(Claim, TEXT("version")));
		Payload.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		Payload.SetStringField(TEXT("cause"), C.Request);
		C.Emit(Event, Payload);
	}

	bool AssignReward(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Key = Str(A, TEXT("reward_id")), Person = Str(A, TEXT("recipient"));
		const auto* Claims = Obj(S, TEXT("claims"));
		const auto* Open = Claims ? Obj(*Claims, Key) : nullptr;
		if (!Open || !Id(Person) || !Bool(*Open, TEXT("unassigned"))) return C.Fail(TEXT("claim_unavailable"));
		auto& Claim = Ensure(Ensure(S, TEXT("claims")), Key);
		Claim.RemoveField(TEXT("unassigned"));
		Ensure(Claim, TEXT("recipients")).SetStringField(Person, TEXT(""));
		// Nobody else is left to share it.
		if (Claim.HasField(TEXT("split"))) Ensure(Claim, TEXT("shares")).SetNumberField(Person, Int(Claim, TEXT("split")));
		TellReward(C, S, Claim, Key, Person, TEXT("quest_reward_assigned"));
		return true;
	}

	bool ForfeitReward(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Key = Str(A, TEXT("reward_id")), Person = Str(A, TEXT("recipient"));
		const auto* Claims = Obj(S, TEXT("claims"));
		const auto* Open = Claims ? Obj(*Claims, Key) : nullptr;
		if (!Open || Open->HasField(TEXT("receipt")) || !Obj(*Open, TEXT("recipients"))) return C.Fail(TEXT("claim_unavailable"));
		auto& Claim = Ensure(Ensure(S, TEXT("claims")), Key);
		auto& People = Ensure(Claim, TEXT("recipients"));
		bool bAny = Bool(Claim, TEXT("unassigned")) && Person.IsEmpty();
		if (bAny) Claim.RemoveField(TEXT("unassigned"));
		for (const FString& Who : SortedKeys(People))
		{
			if (!Str(People, Who).IsEmpty() || (!Person.IsEmpty() && Who != Person)) continue;
			People.RemoveField(Who);
			Ensure(Claim, TEXT("forfeited")).SetStringField(Who, C.Request);
			for (const TCHAR* Part : {TEXT("deliver"), TEXT("blocked")})
				if (Claim.HasField(Part)) Ensure(Claim, Part).RemoveField(DecisionKey(Claim, Who));
			TellReward(C, S, Claim, Key, Who, TEXT("quest_reward_forfeited"));
			bAny = true;
		}
		return bAny || C.Fail(TEXT("claim_unavailable"));
	}

	// ---- Paying

	/** The names of one payment. "$claim" is a name of its own for every claim and person, with a suffix for more than one. */
	struct FPayment
	{
		FRow Claim;
		FString Run, Quest, Owner, Step, Player, Beneficiary, Name;

		FPayment(const FRow& S, const FRow& InClaim, const FString& InPlayer)
			: Claim(InClaim), Run(Str(S, TEXT("run"))), Quest(Str(S, TEXT("quest_id"))), Owner(Str(S, TEXT("owner"))), Step(Str(InClaim, TEXT("step"))), Player(InPlayer)
		{
			const bool bShared = Str(Claim, TEXT("allocation")) == TEXT("shared");
			Beneficiary = bShared && !Str(Claim, TEXT("beneficiary")).IsEmpty() ? Str(Claim, TEXT("beneficiary")) : Player;
			// Claims of earlier saves have no name yet. Run and reward were unique for them.
			Name = ClaimName(Str(Claim, TEXT("name"), Run + TEXT("|") + Step) + TEXT("|") + (bShared ? FString(TEXT("$shared")) : Player));
		}
		FValue Find(const FString& Token) const
		{
			auto Text = [](const FString& V) -> FValue { return MakeShared<FJsonValueString>(V); };
			if (Token == TEXT("$recipient")) return Text(Beneficiary);
			if (Token == TEXT("$collector")) return Text(Player);
			if (Token == TEXT("$run")) return Text(Run);
			if (Token == TEXT("$quest")) return Text(Quest);
			if (Token == TEXT("$owner")) return Text(Owner);
			if (Token == TEXT("$step") && !Step.IsEmpty()) return Text(Step);
			if (Token == TEXT("$claim")) return Text(Name);
			if (Token.StartsWith(TEXT("$claim_"), ESearchCase::CaseSensitive) && Token.Len() <= 40) return Text(Name + Token.Mid(6));
			if (const FRow* Shares = Obj(Claim, TEXT("shares")); Shares && Token == TEXT("$share")) return MakeShared<FJsonValueNumber>(double(Int(*Shares, Player)));
			const FRow* Names = Obj(Claim, TEXT("names"));
			return Names ? Names->TryGetField(Token.Mid(1)) : FValue();
		}
		/** The host wrote these terms. The player only collects what they say. */
		bool Do(FESGContext& C, const TArray<FValue>& Work, const TCHAR* Phase = TEXT("")) const
		{
			return HostSteps(C, Player, Work, [this](const FString& Token) { return Find(Token); }, Name + Phase, true);
		}
	};

	static bool Fix(FESGContext& C, const FString& Run, const FString& Key, const FString& Player)
	{
		auto& Claim = Ensure(Ensure(EditRun(C, Run), TEXT("claims")), Key);
		const FString Who = DecisionKey(Claim, Player);
		if (!Claim.HasField(TEXT("when_earned")) || Ensure(Claim, TEXT("fixed")).HasField(Who)) return true;
		Ensure(Claim, TEXT("fixed")).SetBoolField(Who, true);
		const FPayment Payment(*FindRun(*C.Root, Run), Claim, Player);
		return Payment.Do(C, TArray<FValue>(Arr(Payment.Claim, TEXT("when_earned"))), TEXT("|earned"));
	}

	/** Pay one claim to one person. A refusal undoes all of it, because it runs in a plan or an attempt of its own. */
	static bool Grant(FESGContext& C, const FString& Run, const FString& Key, const FString& Player)
	{
		const FRow& Known = *FindRun(*C.Root, Run);
		const auto* Claims = Obj(Known, TEXT("claims"));
		const auto* Pending = Claims ? Obj(*Claims, Key) : nullptr;
		if (!Pending || Pending->HasField(TEXT("receipt")) || ComesLater(Known, *Pending)) return C.Fail(TEXT("claim_unavailable"));
		const auto* Recipients = Obj(*Pending, TEXT("recipients"));
		const bool bAllowed = Recipients ? Recipients->HasField(Player) && Str(*Recipients, Player).IsEmpty() : Str(*Pending, TEXT("recipient")) == Player;
		if (!bAllowed) return C.Fail(TEXT("claim_unavailable"));
		if (IsAbroad(*C.Root, Player) || IsAbroad(*C.Root, Str(*Pending, TEXT("beneficiary")))) return C.Fail(TEXT("recipient_away"));
		if (!Fix(C, Run, Key, Player)) return false;
		if (!FindRun(*C.Root, Run)) return C.Fail(TEXT("missing_quest"));

		auto& S = EditRun(C, Run);
		auto& Claim = Ensure(Ensure(S, TEXT("claims")), Key);
		const FString Decision = DecisionKey(Claim, Player);
		const FRow* Terms = &Claim;
		if (const auto* Choices = Obj(Claim, TEXT("choices")))
		{
			Terms = Obj(*Choices, Str(Ensure(Claim, TEXT("selected")), Decision));
			if (!Terms) return C.Fail(TEXT("choice_required"));
		}
		const TArray<FValue> Work = Arr(*Terms, TEXT("actions"));
		const FPayment Payment(S, Claim, Player);
		if (Claim.HasField(TEXT("ready_when")))
		{
			FString Reason;
			const FValue When = Filled(Claim.TryGetField(TEXT("ready_when")), [&](const FString& Token) { return Payment.Find(Token); });
			if (Ask(C, S, Payment.Step, When, {}, Reason, Player) != EAnswer::Yes) return C.Fail(TEXT("delivery_blocked"));
		}
		// The mark comes first, so an action that leads back to this claim finds it paid.
		MarkPaid(Claim, Player, C.Request);
		// A run that somebody worked for, or that took time, starts a new chain. Runs that only follow from each other must come
		// to an end.
		TGuardValue<int64> Round(C.Chain, WasInstant(S) ? FMath::Max(C.Chain, Int(S, TEXT("chain"))) + 1 : 1);
		if (!Payment.Do(C, Work)) return false;
		// The steps of the reward belong to somebody else. They may even have removed the run.
		const FRow* After = FindRun(*C.Root, Run);
		if (!After) return C.Fail(TEXT("missing_quest"));
		// Two names for the same payment. The first one is there for listeners of earlier versions.
		for (const TCHAR* Event : {TEXT("quest_rewarded"), TEXT("quest_reward_paid")}) TellReward(C, *After, Payment.Claim, Key, Payment.Beneficiary, Event);
		C.Settled(C.Chain);
		return C.Error.IsEmpty();
	}

	static int64 Pause(int64 Tries) { return 1000 * (int64(1) << FMath::Min<int64>(Tries, 9)); }
	static constexpr int64 MostTries = 10;

	/** How often a payment asks for something that can come true with the clock alone. */
	static constexpr int64 AskEvery = 1000;

	static void NotNow(FESGContext& C, const FString& Run, const FString& Key, const FString& Player, const FString& Reason, bool bLive = false)
	{
		auto& Claim = Ensure(Ensure(EditRun(C, Run), TEXT("claims")), Key);
		const FString Who = DecisionKey(Claim, Player);
		auto& Plan = Ensure(Ensure(Claim, TEXT("deliver")), Who);
		Ensure(Claim, TEXT("blocked")).SetStringField(Who, Reason);
		// This is no mistake. The payment is made as soon as the condition comes true or the person is back.
		const bool bAway = Reason == TEXT("recipient_away");
		if (bAway || (Reason == TEXT("delivery_blocked") && Claim.HasField(TEXT("ready_when")))) Plan.SetStringField(TEXT("waits"), Reason);
		else Plan.RemoveField(TEXT("waits"));
		if (Plan.HasField(TEXT("waits")) && !bAway)
		{
			// Nobody reads the log for a quest that is over. So a condition that counts events is asked like one on the clock.
			TArray<FAsked> Asked;
			WhatItAsks(*C.Root, Claim.TryGetField(TEXT("ready_when")), Player, Asked);
			if (bLive || Counts(Asked)) Plan.SetNumberField(TEXT("at"), Later(C.Now, AskEvery));
			else Plan.RemoveField(TEXT("at"));
			return;
		}
		const int64 Tries = Int(Plan, TEXT("tries")) + 1;
		Plan.SetNumberField(TEXT("tries"), Tries);
		Plan.SetNumberField(TEXT("at"), Later(C.Now, Pause(Tries)));
		// The person can still collect by hand and the host can order another round.
		if (Tries >= MostTries && !bAway) Plan.SetBoolField(TEXT("held"), true);
	}

	void EachWait(const FRow& S, TFunctionRef<void(const FString&, const FString&, const FString&, const FValue&)> Visit)
	{
		const FRow* Claims = Obj(S, TEXT("claims"));
		if (!Claims) return;
		for (const FString& Key : SortedKeys(*Claims))
		{
			const FRow& Claim = *Obj(*Claims, Key);
			const FRow* Plans = Obj(Claim, TEXT("deliver"));
			if (!Plans || Claim.HasField(TEXT("receipt"))) continue;
			for (const FString& Who : SortedKeys(*Plans))
			{
				const FString Why = Str(*Obj(*Plans, Who), TEXT("waits"));
				if (Why.IsEmpty()) continue;
				FString Person = Who;
				if (const FRow* People = Who == TEXT("$shared") ? Obj(Claim, TEXT("recipients")) : nullptr; People && People->Values.Num()) Person = SortedKeys(*People)[0];
				const FPayment Payment(S, Claim, Person);
				Visit(Key, Who, Person, Why == TEXT("recipient_away") ? FValue() : Filled(Claim.TryGetField(TEXT("ready_when")), [&](const FString& Token) { return Payment.Find(Token); }));
			}
		}
	}

	bool WakePayments(FESGContext& C, const FString& Run)
	{
		TArray<TPair<FString, FString>> Ready;
		const FRow& S = *FindRun(*C.Root, Run);
		EachWait(S, [&](const FString& Key, const FString& Who, const FString& Person, const FValue& When)
		{
			FString Reason;
			// Somebody of a crew is back, or the one that it is for.
			if (When ? Ask(C, S, {}, When, {}, Reason, Person) == EAnswer::Yes : Who == TEXT("$shared") || !IsAbroad(*C.Root, Person)) Ready.Emplace(Key, Who);
		});
		for (const auto& Pair : Ready)
		{
			auto& Plan = Ensure(Ensure(Ensure(Ensure(EditRun(C, Run), TEXT("claims")), Pair.Key), TEXT("deliver")), Pair.Value);
			Plan.RemoveField(TEXT("waits"));
			Plan.SetNumberField(TEXT("at"), C.Now);
		}
		return Ready.Num() > 0;
	}

	bool Collect(FESGContext& C, const FString& Run, const FRow& A)
	{
		const FString Key = Str(A, TEXT("reward_id"));
		const FRow& S = *FindRun(*C.Root, Run);
		const auto* Claims = Obj(S, TEXT("claims"));
		const auto* Claim = Claims ? Obj(*Claims, Key) : nullptr;
		if (C.Operation == TEXT("quest_step_claim") && (!Claim || Str(*Claim, TEXT("step")) != Str(A, TEXT("quest_step_id")))) return C.Fail(TEXT("claim_unavailable"));
		if (C.Operation != TEXT("quest_auto_claim")) return Grant(C, Run, Key, C.Issuer);
		// A job of an earlier save brings the payment. If it cannot be made now, the quest itself tries again later.
		if (!Claim || !Bool(*Claim, TEXT("automatic"))) return C.Fail(TEXT("claim_unavailable"));
		FString Refusal;
		if (Paid(S, C.Issuer, Key) || C.Attempt([&] { return Grant(C, Run, Key, C.Issuer); }, Refusal)) return true;
		if (!IsNotNow(Refusal, false)) NotNow(C, Run, Key, C.Issuer, Refusal);
		else
		{
			auto& Pending = Ensure(Ensure(EditRun(C, Run), TEXT("claims")), Key);
			RetryPlan(Ensure(Ensure(Pending, TEXT("deliver")), DecisionKey(Pending, C.Issuer)), C.Now);
		}
		return true;
	}

	/** Walk over the open claims of a run. The row is looked up again for each one, because a payment may replace it. */
	static void EachOpen(FESGContext& C, const FString& Run, TFunctionRef<bool(const FString& Key, const FString& Player, const FRow& Claim)> Visit)
	{
		const FRow* S = FindRun(*C.Root, Run);
		const FRow* Claims = S ? Obj(*S, TEXT("claims")) : nullptr;
		if (!Claims) return;
		TArray<TPair<FString, FString>> Open;
		for (const FString& Key : SortedKeys(*Claims))
		{
			const auto& Claim = *Obj(*Claims, Key);
			const auto* People = Obj(Claim, TEXT("recipients"));
			// A single recipient of an old save collects by hand.
			if (!People || Claim.HasField(TEXT("receipt")) || (ComesLater(*S, Claim) && !Claim.HasField(TEXT("when_earned")))) continue;
			for (const FString& Player : SortedKeys(*People))
				if (Str(*People, Player).IsEmpty())
				{
					Open.Emplace(Key, Player);
					if (Str(Claim, TEXT("allocation")) == TEXT("shared")) break;
				}
		}
		for (const auto& Pair : Open)
		{
			const FRow* Now = FindRun(*C.Root, Run);
			const FRow* Left = Now ? Obj(*Now, TEXT("claims")) : nullptr;
			const FRow* Claim = Left ? Obj(*Left, Pair.Key) : nullptr;
			if (!Claim || !Visit(Pair.Key, Pair.Value, *Claim)) return;
		}
	}

	static const FRow* PlanOf(const FRow& Claim, const FString& Who)
	{
		const FRow* Plans = Obj(Claim, TEXT("deliver"));
		return Plans ? Obj(*Plans, Who) : nullptr;
	}

	static bool NeedsContents(const FRow& Claim, const FString& Who)
	{
		const FRow* Fixed = Obj(Claim, TEXT("fixed"));
		return Claim.HasField(TEXT("when_earned")) && !(Fixed && Fixed->HasField(Who));
	}
	/** Whether a claim is paid without anybody asking for it, as things are. */
	static bool PaysItself(const FRow& S, const FRow& Claim, const FString& Who)
	{
		const FRow* Picked = Obj(Claim, TEXT("selected"));
		return Bool(Claim, TEXT("automatic")) && !ComesLater(S, Claim) && (!Claim.HasField(TEXT("choices")) || (Picked && Picked->HasField(Who)));
	}
	/** A job of an earlier save can carry this payment. */
	static bool HasJob(const FRow& Root, const FRow& Claim, const FString& Who)
	{
		const FRow* Jobs = Obj(Claim, TEXT("jobs"));
		const FRow* Rules = Jobs ? Obj(Root, TEXT("rules")) : nullptr;
		const FRow* Running = Rules ? Obj(*Rules, TEXT("jobs")) : nullptr;
		return Running && Running->HasField(Str(*Jobs, Who));
	}

	void RetryPlan(FRow& Plan, int64 Now)
	{
		for (const TCHAR* Field : {TEXT("tries"), TEXT("held"), TEXT("waits")}) Plan.RemoveField(Field);
		Plan.SetNumberField(TEXT("at"), Now);
	}

	bool LacksPlan(const FRow& Root, const FRow& S)
	{
		if (const FRow* Claims = Obj(S, TEXT("claims")))
			for (const auto& Pair : Claims->Values)
			{
				const FRow& Claim = *AsRow(Pair.Value);
				const FRow* People = Claim.HasField(TEXT("receipt")) ? nullptr : Obj(Claim, TEXT("recipients"));
				if (!People) continue;
				for (const auto& Person : People->Values)
				{
					const FString Who = DecisionKey(Claim, FString(*Person.Key));
					if (Str(*People, FString(*Person.Key)).IsEmpty() && PaysItself(S, Claim, Who) && !PlanOf(Claim, Who) && !HasJob(Root, Claim, Who)) return true;
				}
			}
		return false;
	}

	void PlanRewards(FESGContext& C, const FString& Run, bool bNow)
	{
		EachOpen(C, Run, [&](const FString& Key, const FString& Player, const FRow& Claim)
		{
			const FString Who = DecisionKey(Claim, Player);
			if (PlanOf(Claim, Who)) return true;
			FString Refusal;
			// Contents that cannot be fixed in this plan only because of the plan are fixed by the next wake.
			if (bNow && NeedsContents(Claim, Who) && !C.Attempt([&] { return Fix(C, Run, Key, Player); }, Refusal) && !IsNotNow(Refusal, false)) NotNow(C, Run, Key, Player, Refusal);
			// Fixing the contents runs steps of somebody else.
			const FRow* S = FindRun(*C.Root, Run);
			const FRow* Left = S ? Obj(*S, TEXT("claims")) : nullptr;
			const FRow* Now = Left ? Obj(*Left, Key) : nullptr;
			if (!Now) return false;
			const bool bContents = NeedsContents(*Now, Who);
			if ((!bContents && !PaysItself(*S, *Now, Who)) || HasJob(*C.Root, *Now, Who)) return true;
			const int64 Then = Later(C.Now, Int(*Now, TEXT("delay")));
			auto& Plan = Ensure(Ensure(Ensure(Ensure(EditRun(C, Run), TEXT("claims")), Key), TEXT("deliver")), Who);
			if (!Plan.HasField(TEXT("at"))) Plan.SetNumberField(TEXT("at"), bContents ? C.Now : Then);
			if (!bContents) return true;
			Plan.SetBoolField(TEXT("fix"), true);
			Plan.SetNumberField(TEXT("then"), Then);
			return true;
		});
	}

	bool TakePenalty(FESGContext& C, const FString& Run)
	{
		const FRow& S = *FindRun(*C.Root, Run);
		if (Str(S, TEXT("status")) != TEXT("failed") || !Bool(S, TEXT("failure_pending"))) return C.Fail(TEXT("no_obligation"));
		if (IsAbroad(*C.Root, Str(S, TEXT("owner")))) return C.Fail(TEXT("recipient_away"));
		TGuardValue<int64> Round(C.Chain, WasInstant(S) ? FMath::Max(C.Chain, Int(S, TEXT("chain"))) + 1 : C.Chain);
		{
			const FNames Names{&S, LastRoles(S), {}};
			// A fine that is left to chance is drawn once, however often somebody tries to pay it.
			const FString Key = FString::Printf(TEXT("%s|%lld|fail"), *Run, Int(S, TEXT("opening")));
			if (!HostSteps(C, Str(S, TEXT("owner")), TArray<FValue>(Arr(S, TEXT("on_fail"))), [&](const FString& Token) { return Names.Find(Token); }, Key, false)) return false;
		}
		if (!FindRun(*C.Root, Run)) return C.Fail(TEXT("missing_quest"));
		auto& Now = EditRun(C, Run);
		Now.SetBoolField(TEXT("failure_pending"), false);
		Now.SetStringField(TEXT("failure_receipt"), C.Request);
		Now.RemoveField(TEXT("fine"));
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Run);
		Payload.SetStringField(TEXT("subject"), Str(Now, TEXT("quest_id")));
		Payload.SetStringField(TEXT("quest_id"), Str(Now, TEXT("quest_id")));
		Payload.SetStringField(TEXT("owner"), Str(Now, TEXT("owner")));
		Payload.SetNumberField(TEXT("revision"), Int(Now, TEXT("revision")) + 1);
		Payload.SetStringField(TEXT("cause"), C.Request);
		C.Emit(TEXT("quest_penalty_paid"), Payload);
		C.Settled(C.Chain);
		return C.Error.IsEmpty();
	}

	/** What an owner cannot pay now stays a debt. It is tried again for a while, and a new run waits until it is paid. */
	static bool PayFine(FESGContext& C, const FString& Run, int64& Budget, int64& Count)
	{
		const FRow* Fine = Obj(*FindRun(*C.Root, Run), TEXT("fine"));
		if (!Fine || Bool(*Fine, TEXT("held")) || Int(*Fine, TEXT("at")) > C.Now || Budget <= 0) return false;
		--Budget;
		FString Refusal;
		const bool bAlone = C.IsFresh();
		if (!C.Attempt([&] { return TakePenalty(C, Run); }, Refusal))
		{
			if (IsNotNow(Refusal, bAlone))
			{
				Budget = 0;
				return false;
			}
			auto& Again = Ensure(EditRun(C, Run), TEXT("fine"));
			const int64 Tries = Int(Again, TEXT("tries")) + 1;
			Again.SetNumberField(TEXT("tries"), Tries);
			Again.SetNumberField(TEXT("at"), Later(C.Now, Pause(Tries)));
			Again.SetStringField(TEXT("reason"), Refusal);
			if (Tries >= MostTries && Refusal != TEXT("recipient_away")) Again.SetBoolField(TEXT("held"), true);
		}
		++Count;
		return Refusal.IsEmpty();
	}

	int64 NextPayment(const FRow& S)
	{
		const FRow* Fine = Obj(S, TEXT("fine"));
		int64 First = Fine && !Bool(*Fine, TEXT("held")) ? Int(*Fine, TEXT("at")) : -1;
		if (const FRow* Claims = Obj(S, TEXT("claims")))
			for (const auto& Pair : Claims->Values)
			{
				const FRow& Claim = *AsRow(Pair.Value);
				const FRow* Plans = Obj(Claim, TEXT("deliver"));
				if (!Plans || Claim.HasField(TEXT("receipt"))) continue;
				for (const auto& Entry : Plans->Values)
				{
					const FRow& Plan = *AsRow(Entry.Value);
					if (!Plan.HasField(TEXT("at")) || Bool(Plan, TEXT("held")) || (ComesLater(S, Claim) && !Bool(Plan, TEXT("fix")))) continue;
					if (const int64 At = Int(Plan, TEXT("at")); First < 0 || At < First) First = At;
				}
			}
		return First;
	}

	/** Who can collect it. For a crew that is anybody who is here, and somebody else each time when it does not work. */
	static TArray<FString> Collectors(const FRow& Root, const FRow& Claim, const FString& First, int64 Tries)
	{
		TArray<FString> People;
		const FRow* All = Str(Claim, TEXT("allocation")) == TEXT("shared") ? Obj(Claim, TEXT("recipients")) : nullptr;
		if (!All) return {First};
		for (const FString& Person : SortedKeys(*All))
			if (Str(*All, Person).IsEmpty() && !IsAbroad(Root, Person)) People.Add(Person);
		if (People.IsEmpty()) return {First};
		TArray<FString> Turn;
		for (int32 I = 0; I < FMath::Min(People.Num(), 8); ++I) Turn.Add(People[int32((Tries * 8 + I) % People.Num())]);
		return Turn;
	}

	void PayDue(FESGContext& C, const FString& Run, int64& Budget, int64& Count)
	{
		bool bPaid = PayFine(C, Run, Budget, Count);
		EachOpen(C, Run, [&](const FString& Key, const FString& First, const FRow& Claim)
		{
			const FString Who = DecisionKey(Claim, First);
			const FRow* Plan = PlanOf(Claim, Who);
			if (!Plan || !Plan->HasField(TEXT("at")) || Bool(*Plan, TEXT("held")) || Int(*Plan, TEXT("at")) > C.Now) return true;
			// The contents belong to the claim. A payment can be collected by any member.
			const bool bFix = Bool(*Plan, TEXT("fix")) || !Bool(Claim, TEXT("automatic"));
			const int64 Then = Int(*Plan, TEXT("then"));
			const TArray<FString> People = bFix ? TArray<FString>{First} : Collectors(*C.Root, Claim, First, Int(*Plan, TEXT("tries")));
			FString Refusal;
			bool bDone = false, bLive = false;
			for (int32 I = 0; I < People.Num() && !bDone; ++I)
			{
				if (Budget <= 0)
				{
					if (!I) return false;
					break;
				}
				--Budget;
				FString Why;
				TGuardValue<bool> Live(C.bLiveQuestion, false);
				const bool bAlone = C.IsFresh();
				bDone = C.Attempt([&] { return bFix ? Fix(C, Run, Key, People[I]) : Grant(C, Run, Key, People[I]); }, Why);
				bLive |= C.bLiveQuestion;
				if (!bDone && IsNotNow(Why, bAlone))
				{
					Budget = 0;
					return false;
				}
				if (!bDone && Refusal.IsEmpty()) Refusal = Why;
			}
			++Count;
			bPaid |= bDone;
			if (!bDone) NotNow(C, Run, Key, First, Refusal, bLive);
			else if (const FRow* S = bFix ? FindRun(*C.Root, Run) : nullptr)
			{
				const bool bPays = PaysItself(*S, *Obj(*Obj(*S, TEXT("claims")), Key), Who);
				auto& Now = Ensure(Ensure(EditRun(C, Run), TEXT("claims")), Key);
				for (const TCHAR* Part : {TEXT("deliver"), TEXT("blocked")}) Ensure(Now, Part).RemoveField(Who);
				if (bPays) Ensure(Ensure(Now, TEXT("deliver")), Who).SetNumberField(TEXT("at"), FMath::Max(Then, C.Now));
			}
			return FindRun(*C.Root, Run) != nullptr;
		});
		if (!FindRun(*C.Root, Run)) return;
		auto& S = EditRun(C, Run);
		if (bPaid) S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		Close(C, S);
		KeepPlace(C, Run);
	}

	// ---- What a person may see of it

	void VisibleClaims(const FRow& S, const FString& Player, FRow& View)
	{
		const auto* Claims = Obj(S, TEXT("claims"));
		if (!Claims) return;
		for (const auto& Pair : Claims->Values)
		{
			const auto& Claim = *AsRow(Pair.Value);
			if (const auto* People = Obj(Claim, TEXT("recipients")))
			{
				if (!People->HasField(Player)) continue;
				const bool bPaid = Claim.HasField(TEXT("receipt")) || !Str(*People, Player).IsEmpty();
				Ensure(View, TEXT("claims")).SetBoolField(Pair.Key, bPaid);
				const auto Recipient = DecisionKey(Claim, Player);
				if (const auto* Options = Obj(Claim, TEXT("choices")))
				{
					const auto* Selected = Obj(Claim, TEXT("selected"));
					if (Selected && Selected->HasField(Recipient))
						Ensure(View, TEXT("selected")).SetStringField(Pair.Key, Str(*Selected, Recipient));
					else if (Str(Claim, TEXT("chooser"), Player) == Player)
					{
						TArray<FValue> Keys;
						for (const auto& IdKey : SortedKeys(*Options)) Keys.Add(MakeShared<FJsonValueString>(IdKey));
						Ensure(View, TEXT("choices")).SetArrayField(Pair.Key, Keys);
					}
				}
				if (const auto* Blocked = Obj(Claim, TEXT("blocked")); Blocked && Blocked->HasField(Recipient) && !bPaid)
				{
					Ensure(View, TEXT("blocked")).SetBoolField(Pair.Key, true);
					// The same word that a try by hand would answer.
					if (!Str(*Blocked, Recipient).IsEmpty()) Ensure(View, TEXT("blocked_by")).SetStringField(Pair.Key, Str(*Blocked, Recipient));
				}
				const FString Receipt = Str(Claim, TEXT("receipt"), Str(*People, Player));
				if (!Receipt.IsEmpty() && Str(Claim, TEXT("paid_by"), Player) == Player)
					Ensure(View, TEXT("receipts")).SetStringField(Pair.Key, Receipt);
				if (const auto* Shares = Obj(Claim, TEXT("shares")))
					Ensure(View, TEXT("shares")).SetNumberField(Pair.Key, Int(*Shares, Player));
				if (const FRow* Data = Obj(Claim, TEXT("data"))) Ensure(View, TEXT("reward_data")).SetObjectField(Pair.Key, MakeShared<FRow>(*Data));
			}
			else if (Str(Claim, TEXT("recipient")) == Player)
			{
				Ensure(View, TEXT("claims")).SetBoolField(Pair.Key, Claim.HasField(TEXT("receipt")));
				if (Claim.HasField(TEXT("receipt")) && Str(Claim, TEXT("paid_by"), Player) == Player)
					Ensure(View, TEXT("receipts")).SetStringField(Pair.Key, Str(Claim, TEXT("receipt")));
			}
		}
	}
}
