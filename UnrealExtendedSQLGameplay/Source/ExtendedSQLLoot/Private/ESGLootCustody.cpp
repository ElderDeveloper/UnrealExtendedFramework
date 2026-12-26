// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootCustody.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

namespace ESGLoot
{
	using namespace ESG;
	using FEntries = TArray<TSharedPtr<FJsonValue>>;

	static bool Matches(const FJsonObject& R, const FJsonObject& A)
	{
		return Int(R,TEXT("revision")) == Int(A,TEXT("revision"),-1) &&
			(!R.HasField(TEXT("source")) || Int(R,TEXT("generation")) == Int(A,TEXT("generation"),-1));
	}

	static bool Final(const FJsonObject& R)
	{
		return Str(R,TEXT("status")) == TEXT("paid") || Str(R,TEXT("status")) == TEXT("expired");
	}

	static void Summary(const FJsonObject& R, FJsonObject& Out)
	{
		for (const auto* K : {TEXT("roll"),TEXT("status"),TEXT("revision"),TEXT("source"),TEXT("generation"),
			TEXT("shared"),TEXT("ends_at"),TEXT("choose"),TEXT("compacted")})
			if (R.HasField(K)) Out.SetField(K,R.TryGetField(K));
		if (R.HasField(TEXT("provider"))) Out.SetBoolField(TEXT("external"),true);
	}

	bool Receipt(FESGContext& C, const FJsonObject& A)
	{
		const auto* R = Obj(Ensure(C.State(TEXT("loot")),TEXT("rolls")),Str(A,TEXT("roll")));
		if (!R || !Authorized(C,*R,A)) return C.Fail(TEXT("denied"));
		Summary(*R,*C.Output);
		const bool Paid = Str(*R,TEXT("status")) == TEXT("paid");
		C.Output->SetBoolField(TEXT("value"),Paid);
		if (const auto* Detail = Obj(*R,TEXT("receipt")); Paid && Detail && Str(*Detail,TEXT("owner")) == C.Issuer)
		{
			for (const auto* K : {TEXT("at"),TEXT("picked"),TEXT("outcomes")})
				if (Detail->HasField(K)) C.Output->SetField(K,Detail->TryGetField(K));
		}
		return true;
	}

	bool Pending(FESGContext& C, const FJsonObject& A)
	{
		if (!OptionalIntegers(A,{TEXT("limit")},1,64) || !OptionalIds(A,{TEXT("after"),TEXT("source")}))
			return C.Fail(TEXT("bad_page"));
		const int32 Limit = Int(A,TEXT("limit"),32);
		auto& Rolls = Ensure(C.State(TEXT("loot")),TEXT("rolls"));
		FEntries Rows;
		FString After = Str(A,TEXT("after"));
		for (const auto& Key : World::SortedKeys(Rolls))
		{
			if (Key.Compare(After,ESearchCase::CaseSensitive) <= 0) continue;
			const auto& R = *Obj(Rolls,Key);
			const FString Status = Str(R,TEXT("status"));
			FJsonObject Access;
			Access.SetNumberField(TEXT("generation"),Int(R,TEXT("generation")));
			if ((Status != TEXT("open") && Status != TEXT("delivering")) ||
				(Status == TEXT("open") && C.Now >= Int(R,TEXT("ends_at"),MAX_int64)) ||
				(A.HasField(TEXT("source")) && Str(R,TEXT("source")) != Str(A,TEXT("source"))) || !Authorized(C,R,Access)) continue;
			if (Rows.Num() == Limit)
			{
				C.Output->SetStringField(TEXT("next"),After);
				break;
			}
			auto Row = MakeShared<FJsonObject>();
			Summary(R,*Row);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			After = Key;
		}
		C.Output->SetNumberField(TEXT("count"),Rows.Num());
		C.Output->SetArrayField(TEXT("rolls"),Rows);
		return true;
	}

	bool Compact(FESGContext& C, const FJsonObject& A)
	{
		auto& Rolls = Ensure(C.State(TEXT("loot")),TEXT("rolls"));
		const FString Key = Str(A,TEXT("roll"));
		if (C.bResolvedIntent || !Obj(Rolls,Key)) return C.Fail(TEXT("denied"));
		auto& R = Ensure(Rolls,Key);
		if (!Matches(R,A) || !Final(R) || !Obj(R,TEXT("receipt"))) return C.Fail(TEXT("not_settled"));
		for (const auto* K : {TEXT("trace"),TEXT("options"),TEXT("table"),TEXT("catalog"),TEXT("inputs"),
			TEXT("reroll"),TEXT("remaining"),TEXT("history"),TEXT("stream"),TEXT("seed"),TEXT("start_stream"),TEXT("draws")})
			R.RemoveField(K);
		R.SetBoolField(TEXT("compacted"),true);
		Summary(R,*C.Output);
		return true;
	}

	bool DeliveryShape(FESGContext& C, const FJsonObject& R)
	{
		for (const auto& Option : Arr(R,TEXT("options")))
			for (const auto& V : Arr(*Option->AsObject(),TEXT("actions")))
				if ((Str(*V->AsObject(),TEXT("do")) == TEXT("loot_external")) != R.HasField(TEXT("provider")))
					return C.Fail(TEXT("mixed_delivery"));
		return true;
	}

	// Rehearse all holds together. An individual option may have sufficient capacity
	// while the sum of two stored reservations is inconsistent.
	static bool Held(FESGContext& C, const FJsonObject& R)
	{
		auto Preview = Clone(Ensure(C.State(TEXT("loot")),TEXT("counters")));
		for (const auto& V : Arr(R,TEXT("options")))
			if (!SettleHold(C,*Preview,*V->AsObject(),false,Int(R,TEXT("choose"))>0)) return false;
		return true;
	}

	static bool Available(const FESGContext& C, const FJsonObject& R)
	{
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Extensions = Rules ? Obj(*Rules,TEXT("extensions")) : nullptr;
		for (const auto& V : Arr(R,TEXT("options")))
			for (const auto& Step : Arr(*V->AsObject(),TEXT("actions")))
			{
				const auto& Action = *Step->AsObject();
				const FString Op = Str(Action,TEXT("do"));
				if (Op == TEXT("loot_external") || !OwnerOf(Op).IsEmpty()) continue;
				const auto* Definitions = Extensions ? Obj(*Extensions,Op) : nullptr;
				const auto* Def = Definitions ? Obj(*Definitions,LexToString(Int(Action,TEXT("version")))) : nullptr;
				if (!Def || !Def->HasField(TEXT("actions"))) return false;
			}
		return true;
	}

	// Upgrade identifiers, never re-resolve contents or reinterpret the original winner.
	// An explicit position list is bound to the original frozen array at this revision.
	bool Upgrade(FESGContext& C, const FJsonObject& A)
	{
		auto& Rolls = Ensure(C.State(TEXT("loot")),TEXT("rolls"));
		const FString Key = Str(A,TEXT("roll"));
		if (C.bResolvedIntent || !Obj(Rolls,Key)) return C.Fail(TEXT("denied"));
		auto& R = Ensure(Rolls,Key);
		const int64 New = Int(A,TEXT("catalog_version"));
		if (!Matches(R,A) || Str(A,TEXT("owner")) != Str(R,TEXT("owner")) ||
			Int(A,TEXT("from_catalog")) != Int(R,TEXT("catalog_version"),1) ||
			New <= Int(A,TEXT("from_catalog")) || New > MAX_int32 || !OptionalFields(A,EJson::Boolean,{TEXT("quarantine")}))
			return C.Fail(TEXT("stale_offer"));
		const FString Status = Str(R,TEXT("status"));
		if (Status == TEXT("delivering")) return C.Fail(TEXT("delivery_pending"));
		const bool Active = Status == TEXT("open") || Status == TEXT("quarantined");
		if (!Active && !Final(R)) return C.Fail(TEXT("invalid_upgrade"));
		const auto& Options = Arr(R,TEXT("options"));
		if (!Active && !Obj(R,TEXT("receipt")))
		{
			// A pre-receipt roll needs its original committed event. An old ordinal
			// without that evidence is never sufficient proof of who was paid.
			const auto* History = Obj(C.State(TEXT("rules")),TEXT("history"));
			const auto* Prior = History ? Obj(*History,LexToString(Int(A,TEXT("event_seq")))) : nullptr;
			if (!Prior || Str(*Prior,TEXT("roll")) != Key || !Id(Str(*Prior,TEXT("owner"))) ||
				Str(*Prior,TEXT("event")) != (Status == TEXT("paid") ? TEXT("loot_paid") : TEXT("loot_expired")) ||
				!Prior->HasTypedField<EJson::Array>(TEXT("outcomes")) || !IdList(*Prior,TEXT("picked")) ||
				(Status == TEXT("paid") && Arr(*Prior,TEXT("picked")).Num() != Int(R,TEXT("choose"))))
				return C.Fail(TEXT("legacy_receipt_required"));
			auto Recovered = MakeShared<FJsonObject>();
			for (const auto* Field : {TEXT("owner"),TEXT("at"),TEXT("picked"),TEXT("outcomes"),TEXT("seq")})
				if (Prior->HasField(Field)) Recovered->SetField(Field,Prior->TryGetField(Field));
			for (const auto& Outcome : Arr(*Recovered,TEXT("outcomes")))
			{
				if (Outcome->Type != EJson::Object) return C.Fail(TEXT("legacy_receipt_required"));
				const auto& Item = *Outcome->AsObject();
				if (!Options.ContainsByPredicate([&](const auto& V)
				{
					const auto& Original = *V->AsObject();
					return Str(Item,TEXT("option")) == Str(Original,TEXT("option")) &&
						Str(Item,TEXT("entry")) == Str(Original,TEXT("entry")) && Int(Item,TEXT("count")) == Int(Original,TEXT("count"));
				})) return C.Fail(TEXT("legacy_receipt_required"));
			}
			R.SetObjectField(TEXT("receipt"),Clone(*Recovered));
		}
		if (Active && (Bool(A,TEXT("quarantine")) || !Available(C,R)))
		{
			R.SetStringField(TEXT("status"),TEXT("quarantined"));
			R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
			Summary(R,*C.Output);
			return true;
		}
		if (Active && (!Held(C,R) || !DeliveryShape(C,R))) return false;
		if (A.HasField(TEXT("option_ids")))
		{
			const auto& IDs = Arr(A,TEXT("option_ids"));
			if (Options.IsEmpty() || Options.Num()!=IDs.Num() || !IdList(A,TEXT("option_ids")))
				return C.Fail(TEXT("invalid_upgrade"));
			TMap<FString,FString> Names;
			TSet<FString> Targets;
			for (int32 I=0; I<IDs.Num(); ++I)
			{
				const FString Old = Str(*Options[I]->AsObject(),TEXT("option")), Next = IDs[I]->AsString();
				if (Names.Contains(Old) || Targets.Contains(Next)) return C.Fail(TEXT("invalid_upgrade"));
				Names.Add(Old,Next);
				Targets.Add(Next);
				Options[I]->AsObject()->SetStringField(TEXT("option"),Next);
			}
			if (const auto* Paid = Obj(R,TEXT("receipt")))
			{
				auto Chosen = Arr(*Paid,TEXT("picked"));
				for (auto& V : Chosen)
				{
					const auto* NewID = Names.Find(V->AsString());
					if (!NewID) return C.Fail(TEXT("invalid_upgrade"));
					V = MakeShared<FJsonValueString>(*NewID);
				}
				Ensure(R,TEXT("receipt")).SetArrayField(TEXT("picked"),Chosen);
				for (const auto& V : Arr(*Paid,TEXT("outcomes")))
				{
					const auto* NewID = Names.Find(Str(*V->AsObject(),TEXT("option")));
					if (!NewID) return C.Fail(TEXT("invalid_upgrade"));
					V->AsObject()->SetStringField(TEXT("option"),*NewID);
				}
			}
		}
		if (Active) R.SetStringField(TEXT("status"),TEXT("open"));
		R.SetNumberField(TEXT("catalog_version"),New);
		R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
		Summary(R,*C.Output);
		C.Emit(TEXT("loot_upgraded"),*C.Output);
		return true;
	}

	bool Outbox(FESGContext& C, const FJsonObject& A)
	{
		const auto* Work = Obj(Ensure(C.State(TEXT("loot")),TEXT("dispatches")),Str(A,TEXT("dispatch")));
		if (C.bResolvedIntent || !Work || Str(*Work,TEXT("provider")) != Str(A,TEXT("provider"))) return C.Fail(TEXT("denied"));
		C.Output = Clone(*Work);
		return true;
	}

	bool Dispatch(FESGContext& C, const FJsonObject& A)
	{
		auto& State = C.State(TEXT("loot"));
		auto& Rolls = Ensure(State,TEXT("rolls"));
		const FString Key = Str(A,TEXT("roll")), Ticket = Str(A,TEXT("dispatch")), Provider = Str(A,TEXT("provider"));
		if (C.bResolvedIntent || !Obj(Rolls,Key) || !Id(Ticket) || !Id(Provider)) return C.Fail(TEXT("denied"));
		auto& R = Ensure(Rolls,Key);
		if (!Authorized(C,R,A) || Str(R,TEXT("provider")) != Provider) return C.Fail(TEXT("denied"));
		auto& All = Ensure(State,TEXT("dispatches"));
		if (All.HasField(Ticket)) return C.Fail(TEXT("dispatch_used"));
		if (!Matches(R,A) || Str(R,TEXT("status"))!=TEXT("open")) return C.Fail(TEXT("stale_offer"));
		if (C.Now >= Int(R,TEXT("ends_at"),MAX_int64)) return C.Fail(TEXT("expired"));
		if (!DeliveryShape(C,R) || !Held(C,R)) return false;
		if (!IdList(A,TEXT("picked"))) return C.Fail(TEXT("bad_choice"));
		TSet<FString> Chosen;
		for (const auto& V : Arr(A,TEXT("picked"))) Chosen.Add(V->AsString());
		const int64 Choose = Int(R,TEXT("choose"));
		if (Chosen.Num()!=Choose || Chosen.Num()!=Arr(A,TEXT("picked")).Num()) return C.Fail(TEXT("bad_choice"));
		FEntries Payload;
		for (const auto& V : Arr(R,TEXT("options")))
		{
			const auto& Option = *V->AsObject();
			if (Choose && !Chosen.Remove(Str(Option,TEXT("option")))) continue;
			if (!CheckGuards(C,Option)) return false;
			auto Frozen = Clone(Option);
			for (const auto* K : {TEXT("counter"),TEXT("pity"),TEXT("hold"),TEXT("guards"),TEXT("guarantee"),
				TEXT("generation"),TEXT("pity_generation")}) Frozen->RemoveField(K);
			Payload.Add(MakeShared<FJsonValueObject>(Frozen));
		}
		if (!Chosen.IsEmpty() || Payload.IsEmpty()) return C.Fail(TEXT("bad_choice"));
		R.SetStringField(TEXT("status"),TEXT("delivering"));
		R.SetStringField(TEXT("dispatch"),Ticket);
		R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
		auto& Work = Ensure(All,Ticket);
		Summary(R,Work);
		Work.SetStringField(TEXT("dispatch"),Ticket);
		Work.SetStringField(TEXT("provider"),Provider);
		Work.SetStringField(TEXT("owner"),C.Issuer);
		Work.SetArrayField(TEXT("picked"),Arr(A,TEXT("picked")));
		Work.SetArrayField(TEXT("payload"),Payload);
		if (Json(Work).Len()>32768) return C.Fail(TEXT("delivery_too_large"));
		C.Output = MakeShared<FJsonObject>();
		Summary(R,*C.Output);
		C.Output->SetStringField(TEXT("dispatch"),Ticket);
		C.Emit(TEXT("loot_dispatched"),*C.Output);
		return true;
	}

	bool Reconcile(FESGContext& C, const FJsonObject& A)
	{
		auto& State = C.State(TEXT("loot"));
		auto& All = Ensure(State,TEXT("dispatches"));
		auto& Rolls = Ensure(State,TEXT("rolls"));
		const FString Ticket = Str(A,TEXT("dispatch")), Provider = Str(A,TEXT("provider")), Key = Str(A,TEXT("roll"));
		const FString Confirmation = Str(A,TEXT("confirmation"));
		if (C.bResolvedIntent || !Obj(All,Ticket) || !Obj(Rolls,Key)) return C.Fail(TEXT("denied"));
		auto& Work = Ensure(All,Ticket);
		auto& R = Ensure(Rolls,Key);
		if (!Matches(R,A) || Str(R,TEXT("status")) != TEXT("delivering") || Str(R,TEXT("dispatch")) != Ticket ||
			Str(Work,TEXT("provider")) != Provider || Str(Work,TEXT("roll")) != Key ||
			Str(Work,TEXT("status")) != TEXT("delivering")) return C.Fail(TEXT("stale_dispatch"));
		if (!OptionalFields(A,EJson::Boolean,{TEXT("not_applied")}) || Bool(A,TEXT("not_applied")) == A.HasField(TEXT("confirmation")))
			return C.Fail(TEXT("invalid_confirmation"));
		if (Bool(A,TEXT("not_applied")))
		{
			R.SetStringField(TEXT("status"),TEXT("open"));
			R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
			Work.SetStringField(TEXT("status"),TEXT("cancelled"));
			Summary(R,*C.Output);
			C.Emit(TEXT("loot_dispatch_cancelled"),*C.Output);
		}
		else
		{
			auto& Used = Ensure(State,TEXT("confirmations"));
			const FString Proof = Provider + TEXT("/") + Confirmation;
			if (!Id(Confirmation) || Used.HasField(Proof)) return C.Fail(TEXT("invalid_confirmation"));
			TGuardValue<FString> Recipient(C.Issuer,Str(Work,TEXT("owner")));
			Work.SetStringField(TEXT("confirmation"),Confirmation);
			if (!Pay(C,R,Work,false,true)) return false;
			Used.SetStringField(Proof,Ticket);
			Work.SetStringField(TEXT("status"),TEXT("paid"));
		}
		Work.RemoveField(TEXT("payload"));
		R.RemoveField(TEXT("dispatch"));
		return true;
	}
}
