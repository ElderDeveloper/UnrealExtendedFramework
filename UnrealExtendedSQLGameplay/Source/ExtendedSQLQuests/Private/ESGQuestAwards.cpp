// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	static bool ValidActions(const FRow& Reward)
	{
		const auto& Work = Arr(Reward, TEXT("actions"));
		if (Work.IsEmpty() || Work.Num() > 64) return false;
		for (const auto& V : Work)
			if (!AsRow(V) || !Id(Str(*AsRow(V), TEXT("do")))) return false;
		return true;
	}

	static bool ValidAward(const FRow& Reward)
	{
		if (!OptionalFields(Reward, EJson::Boolean, {TEXT("automatic")}) ||
			!OptionalFields(Reward, EJson::Object, {TEXT("ready_when")}) ||
			!OptionalIds(Reward, {TEXT("chooser")}) || !OptionalIntegers(Reward, {TEXT("delay")}, 0, MAX_int32)) return false;
		if (!Reward.HasField(TEXT("choices"))) return ValidActions(Reward) && !Reward.HasField(TEXT("chooser"));
		const auto* Options = Obj(Reward, TEXT("choices"));
		if (!Options || Options->Values.IsEmpty() || Options->Values.Num() > 16 || Reward.HasField(TEXT("actions"))) return false;
		const bool bShared = Str(Reward, TEXT("allocation")) == TEXT("shared");
		if (bShared != Reward.HasField(TEXT("chooser"))) return false;
		for (const auto& Pair : Options->Values)
			if (!Id(Pair.Key) || !AsRow(Pair.Value) || !ValidActions(*AsRow(Pair.Value))) return false;
		return true;
	}

	bool CheckTerms(FESGContext& C, const FRow& A, TSet<FString>& RewardIds, bool bStep)
	{
		const bool bParticipants = A.HasField(TEXT("participants_key"));
		if (bParticipants || A.HasField(TEXT("eligible_key")))
		{
			// Snapshot rewards require a single decisive event. A state change,
			// relaxed target, timer or hand-in cannot supply its audience.
			if (!bStep || !bParticipants || !OptionalIds(A, {TEXT("participants_key"), TEXT("eligible_key")}) ||
				Str(A, TEXT("participants_key")) == Str(A, TEXT("eligible_key")) ||
				!A.HasField(TEXT("event")) || Str(A, TEXT("counts"), TEXT("events")) != TEXT("events") ||
				Int(A, TEXT("target"), 1) != 1 || A.HasField(TEXT("done_when")) || A.HasField(TEXT("measure")) ||
				A.HasField(TEXT("hand_in")) || Str(A, TEXT("when_over")) == TEXT("done")) return C.Fail(TEXT("invalid_audience"));
		}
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
			if (!Id(Key) || RewardIds.Contains(Key) || !ValidAward(*Reward) ||
				!OptionalIds(*Reward, {TEXT("allocation"), TEXT("fallback"), TEXT("beneficiary")}) ||
				!Positive(*Reward, TEXT("minimum"), 1) ||
				(Kind != TEXT("owner") && Kind != TEXT("members") && Kind != TEXT("shared") &&
				 Kind != TEXT("contributors") && Kind != TEXT("credited") && !bAudience) ||
				(Reward->HasField(TEXT("split")) && (Kind != TEXT("contributors") || !Positive(*Reward, TEXT("split")))))
				return C.Fail(TEXT("invalid_reward"));
			RewardIds.Add(Key);
			if (RewardIds.Num() > 128) return C.Fail(TEXT("reward_limit"));
		}
		return true;
	}

	static bool SplitShares(FESGContext& C, const FRow& Pool, FRow& Recipients, FRow& Claim, int64 Total)
	{
		TArray<FString> Keys = SortedKeys(Recipients);
		int64 Sum = 0;
		for (const auto& Key : Keys)
		{
			Sum += Int(Pool, Key);
			if (Sum > MAX_int32) return C.Fail(TEXT("contribution_overflow"));
		}
		if (!Sum) return true;
		// The largest fractional remainder receives the next whole unit. Ties use stable IDs.
		Keys.Sort([&](const FString& L, const FString& R)
		{
			const int64 Left = Total * Int(Pool, L) % Sum;
			const int64 Right = Total * Int(Pool, R) % Sum;
			return Left != Right ? Left > Right : L.Compare(R, ESearchCase::CaseSensitive) < 0;
		});
		auto& Shares = Ensure(Claim, TEXT("shares"));
		int64 Left = Total;
		for (const auto& Key : Keys)
		{
			const int64 Units = Total * Int(Pool, Key) / Sum;
			Left -= Units;
			Shares.SetNumberField(Key, Units);
		}
		for (int32 I = 0; I < Keys.Num(); ++I)
		{
			const FString& Key = Keys[I];
			if (I < Left) Shares.SetNumberField(Key, Int(Shares, Key) + 1);
			else if (!Int(Shares, Key)) Recipients.RemoveField(Key);
		}
		return true;
	}

	bool Earn(FESGContext& C, FRow& S, const FRow& Step, const FString& Actor, const FRow* Event)
	{
		auto& Claims = Ensure(S, TEXT("claims"));
		for (const auto& V : Arr(Step, TEXT("rewards")))
		{
			const auto* Reward = AsRow(V);
			if (!Reward) return C.Fail(TEXT("invalid_reward"));
			const FString Key = Str(*Reward, TEXT("reward_id"));
			if (!Id(Key) || Claims.HasField(Key) || !ValidAward(*Reward)) return C.Fail(TEXT("invalid_reward"));
			const FString Allocation = Str(*Reward, TEXT("allocation"), TEXT("owner"));
			auto& Claim = Ensure(Claims, Key);
			auto& Recipients = Ensure(Claim, TEXT("recipients"));
			if (Allocation == TEXT("participants") || Allocation == TEXT("eligible"))
			{
				const FString Field = Str(Step, Allocation == TEXT("participants") ? TEXT("participants_key") : TEXT("eligible_key"));
				if (!Event || !Event->HasTypedField<EJson::Array>(Field)) return C.Fail(TEXT("invalid_audience"));
				for (const auto& Person : Arr(*Event, Field))
					Recipients.SetStringField(Person->AsString(), TEXT(""));
			}
			else if (Allocation == TEXT("members") || Allocation == TEXT("shared"))
			{
				for (const auto& Person : Ensure(S, TEXT("members")).Values)
					Recipients.SetStringField(Person.Key, TEXT(""));
				if (Allocation == TEXT("shared"))
					Claim.SetStringField(TEXT("beneficiary"), Str(*Reward, TEXT("beneficiary"), Str(S, TEXT("owner"))));
			}
			else if (Allocation == TEXT("contributors"))
			{
				// Snapshot the current attempts only. A restart discards its expired progress.
				FRow Pool;
				for (const auto& Item : Ensure(S, TEXT("progress")).Values)
				{
					const auto* Contributions = Obj(*AsRow(Item.Value), TEXT("contributions"));
					if (!Contributions) continue;
					for (const auto& Contribution : Contributions->Values)
					{
						const int64 Units = Int(*Contributions, Contribution.Key);
						if (Units > 9007199254740991LL - Int(Pool, Contribution.Key)) return C.Fail(TEXT("contribution_overflow"));
						Pool.SetNumberField(Contribution.Key, Int(Pool, Contribution.Key) + Units);
					}
				}
				for (const auto& Person : Pool.Values)
					if (Int(Pool, Person.Key) >= Int(*Reward, TEXT("minimum"), 1))
						Recipients.SetStringField(Person.Key, TEXT(""));
				if (Reward->HasField(TEXT("split")) && !SplitShares(C, Pool, Recipients, Claim, Int(*Reward, TEXT("split")))) return false;
			}
			else
			{
				if (Allocation != TEXT("owner") && Allocation != TEXT("credited")) return C.Fail(TEXT("invalid_reward"));
				const FString Recipient = Allocation == TEXT("credited") ? Actor : Str(S, TEXT("owner"));
				if (Id(Recipient)) Recipients.SetStringField(Recipient, TEXT(""));
				else if (!Id(Str(*Reward, TEXT("fallback")))) return C.Fail(TEXT("missing_beneficiary"));
			}
			if (Recipients.Values.IsEmpty() && Id(Str(*Reward, TEXT("fallback"))))
			{
				const FString Fallback = Str(*Reward, TEXT("fallback"));
				Recipients.SetStringField(Fallback, TEXT(""));
				if (Reward->HasField(TEXT("split"))) Ensure(Claim, TEXT("shares")).SetNumberField(Fallback, Int(*Reward, TEXT("split")));
			}
			Claim.SetStringField(TEXT("allocation"), Allocation);
			Claim.SetStringField(TEXT("step"), Str(Step, TEXT("quest_step_id")));
			Claim.SetBoolField(TEXT("quest_reward"), &S == &Step);
			Claim.SetArrayField(TEXT("actions"), Arr(*Reward, TEXT("actions")));
			Claim.SetNumberField(TEXT("earned"), Int(S, TEXT("cursor")));
			Claim.SetNumberField(TEXT("version"), Int(S, TEXT("version")));
			for (const TCHAR* Field : {TEXT("choices"), TEXT("chooser"), TEXT("automatic"), TEXT("delay"), TEXT("ready_when")})
				if (Reward->HasField(Field)) Claim.SetField(Field, Reward->Values[Field]);
			if (Claim.HasField(TEXT("chooser")) && !Recipients.HasField(Str(Claim, TEXT("chooser"))))
				return C.Fail(TEXT("chooser_unavailable"));
		}
		return true;
	}

	bool Paid(const FRow& S, const FString& Player, const FString& Key)
	{
		const auto* Claims = Obj(S, TEXT("claims"));
		const auto* Claim = Claims ? Obj(*Claims, Key) : nullptr;
		if (!Claim) return false;
		const auto* People = Obj(*Claim, TEXT("recipients"));
		if (!People) return Str(*Claim, TEXT("recipient")) == Player && Claim->HasField(TEXT("receipt"));
		return People->HasField(Player) && (Claim->HasField(TEXT("receipt")) || !Str(*People, Player).IsEmpty());
	}

	static FString DecisionKey(const FRow& Claim, const FString& Player)
	{
		return Str(Claim, TEXT("allocation")) == TEXT("shared") ? FString(TEXT("$shared")) : Player;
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

	// Scheduling and earning are atomic. Payment happens in its own job so refusal cannot erase the entitlement.
	bool QueueRewards(FESGContext& C, FRow& S)
	{
		if (!Obj(S, TEXT("claims"))) return true;
		// A scheduler callback cannot reserve another job. A later host advance drains the remaining entitlements.
		if (Bool(C.State(TEXT("rules")), TEXT("scheduling"))) return true;
		int32 Budget = 16;
		auto& Claims = Ensure(S, TEXT("claims"));
		for (const FString& Key : SortedKeys(Claims))
		{
			auto& Claim = Ensure(Claims, Key);
			if (!Bool(Claim, TEXT("automatic")) || Claim.HasField(TEXT("receipt")) ||
				(Bool(Claim, TEXT("quest_reward")) && Str(S, TEXT("status")) == TEXT("ready"))) continue;
			// A pre-roster save has only a single recipient. Creating an empty
			// roster here would make that outstanding manual entitlement unreachable.
			const auto* People = Obj(Claim, TEXT("recipients"));
			if (!People) continue;
			auto& Jobs = Ensure(Claim, TEXT("jobs"));
			for (const auto& Player : SortedKeys(*People))
			{
				const auto Recipient = DecisionKey(Claim, Player);
				if (Jobs.HasField(Recipient) || !Str(*People, Player).IsEmpty() ||
					(Claim.HasField(TEXT("choices")) && !Ensure(Claim, TEXT("selected")).HasField(Recipient))) continue;
				if (--Budget < 0) return true;
				const FString Job = TEXT("quest_delivery_") + LexToString(Int(C.State(TEXT("rules")), TEXT("enqueue")) + 1);
				FRow Schedule;
				Schedule.SetStringField(TEXT("job"), Job);
				Schedule.SetNumberField(TEXT("duration"), Int(Claim, TEXT("delay")));
				auto Plan = MakeShared<FRow>();
				Plan->SetStringField(TEXT("do"), TEXT("quest_auto_claim"));
				Plan->SetStringField(TEXT("run"), Str(S, TEXT("run")));
				Plan->SetStringField(TEXT("reward_id"), Key);
				Plan->SetStringField(TEXT("job"), Job);
				Schedule.SetArrayField(TEXT("actions"), {MakeShared<FJsonValueObject>(Plan)});
				TGuardValue<FString> Authority(C.Issuer, Player);
				if (!C.Run(TEXT("rule_later"), Schedule)) return false;
				Jobs.SetStringField(Recipient, Job);
			}
		}
		return true;
	}

	bool Collect(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Key = Str(A, TEXT("reward_id"));
		auto& Claims = Ensure(S, TEXT("claims"));
		const auto* Pending = Obj(Claims, Key);
		if (!Pending || Pending->HasField(TEXT("receipt")) ||
			(Str(S, TEXT("status")) == TEXT("ready") && Bool(*Pending, TEXT("quest_reward"))))
			return C.Fail(TEXT("claim_unavailable"));
		const auto* Recipients = Obj(*Pending, TEXT("recipients"));
		const bool bAllowed = Recipients ? Recipients->HasField(C.Issuer) && Str(*Recipients, C.Issuer).IsEmpty() :
			Str(*Pending, TEXT("recipient")) == C.Issuer;
		if (!bAllowed) return C.Fail(TEXT("claim_unavailable"));
		auto& Claim = Ensure(Claims, Key);
		const bool bShared = Str(Claim, TEXT("allocation")) == TEXT("shared");
		const FString Recipient = DecisionKey(Claim, C.Issuer);
		const FRow* Terms = &Claim;
		if (const auto* Choices = Obj(Claim, TEXT("choices")))
		{
			Terms = Obj(*Choices, Str(Ensure(Claim, TEXT("selected")), Recipient));
			if (!Terms) return C.Fail(TEXT("choice_required"));
		}
		const bool bAutomatic = C.Operation == TEXT("quest_auto_claim");
		if (bAutomatic && (!Bool(Claim, TEXT("automatic")) || !Id(Str(A, TEXT("job"))) ||
			Str(Ensure(Claim, TEXT("jobs")), Recipient) != Str(A, TEXT("job")))) return C.Fail(TEXT("claim_unavailable"));
		if (Claim.HasField(TEXT("ready_when")))
		{
			FRow Query;
			Query.SetField(TEXT("when"), Claim.Values[TEXT("ready_when")]);
			if (!C.Run(TEXT("rule_evaluate"), Query)) return false;
			if (Str(*C.Output, TEXT("answer")) != TEXT("true"))
			{
				if (!bAutomatic) return C.Fail(TEXT("delivery_blocked"));
				Ensure(Claim, TEXT("blocked")).SetBoolField(Recipient, true);
				return true;
			}
		}
		if (Claim.HasField(TEXT("blocked"))) Ensure(Claim, TEXT("blocked")).RemoveField(Recipient);
		if (bShared || !Recipients)
		{
			Claim.SetStringField(TEXT("receipt"), C.Request);
			Claim.SetStringField(TEXT("paid_by"), C.Issuer);
		}
		else Ensure(Claim, TEXT("recipients")).SetStringField(C.Issuer, C.Request);
		const FString Beneficiary = bShared ? Str(Claim, TEXT("beneficiary")) : C.Issuer;
		const auto* Shares = Obj(Claim, TEXT("shares"));
		for (const auto& V : Arr(*Terms, TEXT("actions")))
		{
			if (!AsRow(V)) return C.Fail(TEXT("invalid_reward"));
			auto Action = Clone(*AsRow(V));
			for (auto& Field : Action->Values)
			{
				if (Field.Value->Type != EJson::String) continue;
				const FString Token = Field.Value->AsString();
				if (Token == TEXT("$recipient")) Field.Value = MakeShared<FJsonValueString>(Beneficiary);
				else if (Token == TEXT("$collector")) Field.Value = MakeShared<FJsonValueString>(C.Issuer);
				else if (Token == TEXT("$share") && Shares)
					Field.Value = MakeShared<FJsonValueNumber>(Int(*Shares, C.Issuer));
			}
			if (!C.Run(Str(*Action, TEXT("do")), *Action)) return false;
		}
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("subject"), Key);
		Payload.SetStringField(TEXT("beneficiary"), Beneficiary);
		Payload.SetNumberField(TEXT("earned"), Int(Claim, TEXT("earned")));
		Payload.SetNumberField(TEXT("version"), Int(Claim, TEXT("version")));
		C.Emit(TEXT("quest_rewarded"), Payload);
		C.Emit(TEXT("quest_reward_paid"), Payload);
		return true;
	}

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
				Ensure(View, TEXT("claims")).SetBoolField(Pair.Key, Claim.HasField(TEXT("receipt")) || !Str(*People, Player).IsEmpty());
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
				if (const auto* Blocked = Obj(Claim, TEXT("blocked")); Blocked && Bool(*Blocked, Recipient))
					Ensure(View, TEXT("blocked")).SetBoolField(Pair.Key, true);
				const FString Receipt = Str(Claim, TEXT("receipt"), Str(*People, Player));
				if (!Receipt.IsEmpty() && Str(Claim, TEXT("paid_by"), Player) == Player)
					Ensure(View, TEXT("receipts")).SetStringField(Pair.Key, Receipt);
				if (const auto* Shares = Obj(Claim, TEXT("shares")))
					Ensure(View, TEXT("shares")).SetNumberField(Pair.Key, Int(*Shares, Player));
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
