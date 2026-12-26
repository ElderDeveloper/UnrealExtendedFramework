// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	static bool SameEvidence(const FRow& Previous, const FRow& Next)
	{
		for (const TCHAR* Field : {TEXT("event"), TEXT("subject"), TEXT("counts"), TEXT("count_key"), TEXT("sequence"),
			TEXT("per_actor"), TEXT("if_wrong"), TEXT("actor_role"), TEXT("subject_role"), TEXT("filter"), TEXT("also"),
			TEXT("contributors"), TEXT("attempt_key"), TEXT("run_key"), TEXT("participants_key"), TEXT("eligible_key"),
			TEXT("measure"), TEXT("hand_in"), TEXT("duration"), TEXT("since_admission")})
		{
			const auto L = Previous.TryGetField(Field), R = Next.TryGetField(Field);
			if ((L.IsValid() != R.IsValid()) || (L && !FJsonValue::CompareEqual(*L, *R))) return false;
		}
		return true;
	}

	static bool Named(const FRow& A, const FString& List, const FString& IdKey)
	{
		return Arr(A, List).ContainsByPredicate([&](const FValue& V){ return V->AsString() == IdKey; });
	}

	static bool Remap(FESGContext& C, const FRow& A, const FString& Field, const FRow& Prior, const FRow& Next)
	{
		if (!A.HasField(Field)) return true;
		const auto* Names = Obj(A, Field);
		if (!Names) return C.Fail(TEXT("invalid_remap"));
		for (const auto& Pair : Names->Values)
			if (!Prior.HasField(Pair.Key) || !Next.HasField(Str(*Names, Pair.Key)) || !Id(Str(*Names, Pair.Key)))
				return C.Fail(TEXT("invalid_remap"));
		return true;
	}

	bool RebindGraph(FESGContext& C, FRow& S, const FRow& A, const TArray<FValue>& Ordered, int64 Threshold)
	{
		if (!IdList(A, TEXT("remove")) || !IdList(A, TEXT("restart")) || !Positive(A, TEXT("version")) ||
			Int(A, TEXT("version")) <= Int(S, TEXT("version"))) return C.Fail(TEXT("invalid_upgrade"));
		FRow Bindings;
		Bindings.SetArrayField(TEXT("steps"), Ordered);
		if (S.HasField(TEXT("roles"))) Bindings.SetField(TEXT("roles"), S.Values[TEXT("roles")]);
		FRow Validation;
		if (!PinTerms(C, Validation, Bindings)) return false;
		const auto& OldProgress = Ensure(S, TEXT("progress"));
		const auto& OldClaims = Ensure(S, TEXT("claims"));
		const auto& OldReplacements = Ensure(S, TEXT("recovered"));
		FRow Definitions, FutureRewards;
		auto IndexAwards = [&](const FRow& Step)
		{
			for (const auto& V : Arr(Step, TEXT("rewards")))
				FutureRewards.SetStringField(Str(*AsRow(V), TEXT("reward_id")), Str(Step, TEXT("quest_step_id")));
		};
		IndexAwards(A);
		for (const auto& V : Ordered)
		{
			Definitions.SetField(Str(*AsRow(V), TEXT("quest_step_id")), V);
			IndexAwards(*AsRow(V));
		}
		if (!Remap(C, A, TEXT("step_map"), OldProgress, Definitions)) return false;
		const auto* Names = Obj(A, TEXT("step_map"));
		const auto* Rewards = Obj(A, TEXT("reward_map"));
		if (A.HasField(TEXT("reward_map")) && !Rewards) return C.Fail(TEXT("invalid_remap"));
		for (const TCHAR* List : {TEXT("remove"), TEXT("restart")})
			for (const auto& V : Arr(A, List))
				if (!OldProgress.HasField(V->AsString())) return C.Fail(TEXT("invalid_remap"));
		auto Rename = [&](const FString& Old){ return Names ? Str(*Names, Old, Old) : Old; };
		auto Progress = MakeShared<FRow>(), Claims = MakeShared<FRow>(), Replacements = MakeShared<FRow>();
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const auto& Old = *AsRow(V);
			const FString From = Str(Old, TEXT("quest_step_id")), To = Rename(From);
			if (Named(A, TEXT("remove"), From))
			{
				if (Definitions.HasField(From) || (Names && Names->HasField(From))) return C.Fail(TEXT("invalid_remap"));
				continue;
			}
			const auto* Def = Obj(Definitions, To);
			const auto* Previous = Obj(OldProgress, From);
			if (!Def || !Previous || Progress->HasField(To)) return C.Fail(TEXT("invalid_remap"));
			auto Entry = Clone(*Previous);
			if (OldReplacements.HasField(From)) Replacements->SetField(To, OldReplacements.Values[From]);
			const FString Status = Str(*Entry, TEXT("status"));
			if (Status == TEXT("open") || Status == TEXT("suspended"))
			{
				if (Named(A, TEXT("restart"), From))
				{
					const int64 Attempt = Int(*Entry, TEXT("attempt"));
					Entry->Values.Reset();
					Entry->SetNumberField(TEXT("attempt"), Attempt + 1);
				}
				else
				{
					if (!SameEvidence(Old, *Def)) return C.Fail(TEXT("restart_required"));
					if (Status == TEXT("open") && Entry->HasField(TEXT("due")))
						Entry->SetNumberField(TEXT("remaining"), FMath::Max<int64>(0, Int(*Entry, TEXT("due")) - Int(S, TEXT("clock"))));
					if (Def->HasField(TEXT("event")) && Str(*Def, TEXT("counts")) != TEXT("in_order") &&
						Int(*Entry, TEXT("count")) >= Int(*Def, TEXT("target"), 1))
					{
						Entry->SetBoolField(TEXT("relaxed"), true);
						Entry->SetNumberField(TEXT("count"), Int(*Def, TEXT("target"), 1));
					}
					// Preserve the recorded prefix. A later recount starts with this baseline.
					auto Base = MakeShared<FRow>();
					for (const TCHAR* Field : {TEXT("count"), TEXT("seen"), TEXT("credited"), TEXT("contributions"), TEXT("last_actor")})
						if (Entry->HasField(Field)) Base->SetField(Field, Entry->Values[Field]);
					Entry->SetObjectField(TEXT("baseline"), Clone(*Base));
				}
				Entry->RemoveField(TEXT("due"));
				Entry->SetStringField(TEXT("status"), TEXT("suspended"));
			}
			else if (Named(A, TEXT("restart"), From)) return C.Fail(TEXT("terminal_attempt"));
			Progress->SetObjectField(To, Entry);
		}
		if (Rewards)
			for (const auto& Pair : Rewards->Values)
				if (!OldClaims.HasField(Pair.Key) || !Id(Str(*Rewards, Pair.Key))) return C.Fail(TEXT("invalid_remap"));
		for (const auto& Pair : OldClaims.Values)
		{
			const FString Target = Rewards ? Str(*Rewards, Pair.Key, Pair.Key) : Pair.Key;
			auto Claim = Clone(*AsRow(Pair.Value));
			const FString Original = Str(*Claim, TEXT("step"));
			const FString Updated = Rename(Original);
			if (Target != Pair.Key && Claim->HasField(TEXT("jobs"))) return C.Fail(TEXT("delivery_bound"));
			const auto* P = Obj(*Progress, Updated);
			if (Claims->HasField(Target) || (FutureRewards.HasField(Target) &&
				(!P || Str(*P, TEXT("status")) != TEXT("done") || Str(FutureRewards, Target) != Updated)))
				return C.Fail(TEXT("claim_collision"));
			Claim->SetStringField(TEXT("step"), Updated);
			Claims->SetObjectField(Target, Claim);
		}
		if (S.HasField(TEXT("tracking")))
			for (auto& Pair : Ensure(S, TEXT("tracking")).Values)
			{
				auto& Pref = *Pair.Value->AsObject();
				const FString Focus = Rename(Str(Pref, TEXT("focus")));
				Pref.SetStringField(TEXT("focus"), Definitions.HasField(Focus) ? Focus : FString());
			}
		S.SetObjectField(TEXT("progress"), Progress);
		S.SetObjectField(TEXT("claims"), Claims);
		S.SetObjectField(TEXT("recovered"), Replacements);
		S.SetArrayField(TEXT("steps"), Ordered);
		S.SetArrayField(TEXT("rewards"), Arr(A, TEXT("rewards")));
		S.SetNumberField(TEXT("needs_steps"), Threshold);
		S.SetNumberField(TEXT("version"), Int(A, TEXT("version")));
		return true;
	}
}
