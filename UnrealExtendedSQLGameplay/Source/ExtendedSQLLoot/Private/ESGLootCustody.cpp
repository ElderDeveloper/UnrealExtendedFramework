// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"

namespace ESGLoot
{
	constexpr int32 MaxDelivery = 32768;

	bool Receipt(FESGContext& C, const FJsonObject& A)
	{
		const auto* R = Find(*C.Root,TEXT("rolls"),Str(A,TEXT("roll")));
		if (!R || !Readable(C,*R,A)) return C.Fail(TEXT("denied"));
		Summary(*R,*C.Output);
		const bool bPaid = Is(*R,TEXT("paid"));
		C.Output->SetBoolField(TEXT("value"),bPaid);
		if (const auto* Detail = Obj(*R,TEXT("receipt")); bPaid && Detail && Str(*Detail,TEXT("owner")) == C.Issuer)
		{
			for (const TCHAR* K : {TEXT("at"),TEXT("picked"),TEXT("outcomes"),TEXT("to")})
				if (Detail->HasField(K)) C.Output->SetField(K,Detail->TryGetField(K));
		}
		return true;
	}

	bool Pending(FESGContext& C, const FJsonObject& A)
	{
		if (!OptionalIntegers(A,{TEXT("limit")},1,64) || !OptionalIds(A,{TEXT("after"),TEXT("source")}))
			return C.Fail(TEXT("bad_page"));
		const int32 Limit = int32(Int(A,TEXT("limit"),32));
		const FString From = Str(A,TEXT("after")), Chest = Str(A,TEXT("source"));
		TArray<FString> Mine;
		if (const auto* All = Rows(*C.Root,TEXT("rolls")))
			for (const auto& Pair : All->Values)
			{
				const auto* R = World::AsRow(Pair.Value);
				if (!R || !(Is(*R,TEXT("open")) || Is(*R,TEXT("delivering"))) || Overdue(*R,C.Now) || FString(*Pair.Key).Compare(From,ESearchCase::CaseSensitive) <= 0 ||
					(!Chest.IsEmpty() && Str(*R,TEXT("source")) != Chest)) continue;
				FJsonObject Access;
				Access.SetNumberField(TEXT("generation"),Int(*R,TEXT("generation")));
				if (Authorized(C,*R,Access)) Mine.Add(FString(*Pair.Key));
			}
		Mine.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		FList Page;
		for (int32 I=0; I<Mine.Num() && I<Limit; ++I)
		{
			auto Row = MakeShared<FJsonObject>();
			Summary(*Find(*C.Root,TEXT("rolls"),Mine[I]),*Row);
			Page.Add(MakeShared<FJsonValueObject>(Row));
		}
		if (Mine.Num() > Limit) C.Output->SetStringField(TEXT("next"),Mine[Limit-1]);
		C.Output->SetNumberField(TEXT("count"),Page.Num());
		C.Output->SetArrayField(TEXT("rolls"),Page);
		return true;
	}

	bool Compact(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("roll"));
		const auto* Known = Find(*C.Root,TEXT("rolls"),Key);
		if (!HostOnly(C)) return false;
		if (!Known) return C.Fail(TEXT("denied"));
		if (!Matches(*Known,A) || !Final(*Known) || !Obj(*Known,TEXT("receipt"))) return C.Fail(TEXT("not_settled"));
		auto& R = Edit(C,TEXT("rolls"),Key);
		Slim(R);
		for (const TCHAR* K : {TEXT("stream"),TEXT("seed"),TEXT("start_stream"),TEXT("draws"),TEXT("order"),TEXT("keep")}) R.RemoveField(K);
		R.SetBoolField(TEXT("compacted"),true);
		Summary(R,*C.Output);
		return true;
	}

	bool DeliveryShape(FESGContext& C, const FJsonObject& R)
	{
		const bool bExternal = R.HasField(TEXT("provider"));
		for (const auto& Option : Arr(R,TEXT("options")))
			for (const auto& V : Arr(*Option->AsObject(),TEXT("actions")))
				if (!EachStep(*V->AsObject(),[&](FJsonObject& Step){ return (Str(Step,TEXT("do")) == TEXT("loot_external")) == bExternal; }))
					return C.Fail(TEXT("mixed_delivery"));
		return true;
	}

	/** An option as the service receives it. */
	static TSharedRef<FJsonObject> Parcel(const FJsonObject& Option)
	{
		auto Row = Clone(Option);
		for (const TCHAR* K : {TEXT("counter"),TEXT("pity"),TEXT("hold"),TEXT("guards"),TEXT("guarantee"),TEXT("helps"),TEXT("patience"),TEXT("table"),
			TEXT("generation"),TEXT("pity_generation")}) Row->RemoveField(K);
		return Row;
	}

	// A content that can never be sent would leave its player waiting for the host. So the roll is refused.
	bool Deliverable(FESGContext& C, const FJsonObject& R)
	{
		if (!R.HasField(TEXT("provider"))) return true;
		TArray<int32> Sizes;
		for (const auto& V : Arr(R,TEXT("options"))) Sizes.Add(Json(*Parcel(*V->AsObject())).Len() + 1);
		Sizes.Sort([](int32 L, int32 Other){ return L > Other; });
		const int64 Choose = Int(R,TEXT("choose"));
		// The names and numbers around the content need far less than this.
		int64 Sum = 2048;
		for (int32 I=0; I<Sizes.Num() && (!Choose || I<Choose); ++I) Sum += Sizes[I];
		return Sum <= MaxDelivery || C.Fail(TEXT("delivery_too_large"));
	}

	// Rehearse all holds together. An individual option may have sufficient capacity
	// while the sum of two stored reservations is inconsistent.
	static bool Held(FESGContext& C, const FJsonObject& R)
	{
		FLedger Preview(*C.Root);
		for (const auto& V : Arr(R,TEXT("options")))
			if (!SettleHold(C,Preview,*V->AsObject(),true,Int(R,TEXT("choose")) > 0)) return false;
		return true;
	}

	bool Available(const FESGContext& C, const FJsonObject& R)
	{
		for (const auto& V : Arr(R,TEXT("options")))
			for (const auto& Step : Arr(*V->AsObject(),TEXT("actions")))
				if (!EachStep(*Step->AsObject(),[&](FJsonObject& Single)
				{
					return Str(Single,TEXT("do")) == TEXT("loot_external") || !OwnerOf(Str(Single,TEXT("do"))).IsEmpty() || HasDefinedAction(C,Single);
				})) return false;
		return true;
	}

	// A roll that was paid before receipts existed needs its original committed event. An old
	// ordinal without that evidence is never sufficient proof of who was paid.
	static bool RecoverReceipt(FESGContext& C, FJsonObject& R, int64 Sequence)
	{
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* History = Rules ? Obj(*Rules,TEXT("history")) : nullptr;
		const auto* Prior = History ? Obj(*History,LexToString(Sequence)) : nullptr;
		const bool bPaid = Is(R,TEXT("paid"));
		if (!Prior || Str(*Prior,TEXT("roll")) != Str(R,TEXT("roll")) || !Id(Str(*Prior,TEXT("owner"))) ||
			Str(*Prior,TEXT("event")) != (bPaid ? TEXT("loot_paid") : TEXT("loot_expired")) ||
			!Prior->HasTypedField<EJson::Array>(TEXT("outcomes")) || !IdList(*Prior,TEXT("picked")) ||
			(bPaid && Arr(*Prior,TEXT("picked")).Num() != Int(R,TEXT("choose")))) return C.Fail(TEXT("legacy_receipt_required"));
		auto Recovered = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("owner"),TEXT("at"),TEXT("picked"),TEXT("outcomes"),TEXT("seq")})
			if (Prior->HasField(Field)) Recovered->SetField(Field,Prior->TryGetField(Field));
		for (const auto& Outcome : Arr(*Recovered,TEXT("outcomes")))
		{
			const auto* Item = World::AsRow(Outcome);
			if (!Item || !Arr(R,TEXT("options")).ContainsByPredicate([&](const auto& V)
			{
				const auto& Original = *V->AsObject();
				return Str(*Item,TEXT("option")) == Str(Original,TEXT("option")) &&
					Str(*Item,TEXT("entry")) == Str(Original,TEXT("entry")) && Int(*Item,TEXT("count")) == Int(Original,TEXT("count"));
			})) return C.Fail(TEXT("legacy_receipt_required"));
		}
		R.SetObjectField(TEXT("receipt"),Clone(*Recovered));
		return true;
	}

	/** Give every option a new name by its place in the original offer, also in the receipt. */
	static bool Rename(FESGContext& C, FJsonObject& R, const FJsonObject& A)
	{
		const auto& IDs = Arr(A,TEXT("option_ids"));
		TArray<FString> Old;
		const auto* Paid = Obj(R,TEXT("receipt"));
		for (const auto& V : Arr(R,TEXT("options"))) Old.Add(Str(*V->AsObject(),TEXT("option")));
		if (Old.IsEmpty()) for (const auto& V : Arr(R,TEXT("order"))) Old.Add(V->AsString());
		if (Old.IsEmpty() && Paid && !Int(R,TEXT("choose"))) for (const auto& V : Arr(*Paid,TEXT("outcomes"))) Old.Add(Str(*V->AsObject(),TEXT("option")));
		if (Old.IsEmpty() || Old.Num() != IDs.Num() || !IdList(A,TEXT("option_ids"))) return C.Fail(TEXT("invalid_upgrade"));
		TMap<FString,FString> Names;
		TSet<FString> Targets;
		for (int32 I=0; I<IDs.Num(); ++I)
		{
			const FString Next = IDs[I]->AsString();
			if (Names.Contains(Old[I]) || Targets.Contains(Next)) return C.Fail(TEXT("invalid_upgrade"));
			Names.Add(Old[I],Next);
			Targets.Add(Next);
		}
		for (const auto& V : Arr(R,TEXT("options"))) V->AsObject()->SetStringField(TEXT("option"),Names.FindChecked(Str(*V->AsObject(),TEXT("option"))));
		if (R.HasField(TEXT("order"))) R.SetArrayField(TEXT("order"),IDs);
		if (!Paid) return true;
		auto Chosen = Arr(*Paid,TEXT("picked"));
		for (auto& V : Chosen)
		{
			const auto* NewID = Names.Find(V->AsString());
			if (!NewID) return C.Fail(TEXT("invalid_upgrade"));
			V = Text(*NewID);
		}
		Ensure(R,TEXT("receipt")).SetArrayField(TEXT("picked"),Chosen);
		for (const auto& V : Arr(*Obj(R,TEXT("receipt")),TEXT("outcomes")))
		{
			const auto* NewID = Names.Find(Str(*V->AsObject(),TEXT("option")));
			if (!NewID) return C.Fail(TEXT("invalid_upgrade"));
			V->AsObject()->SetStringField(TEXT("option"),*NewID);
		}
		return true;
	}

	// Upgrade identifiers, never re-resolve contents or reinterpret the original winner.
	// An explicit position list is bound to the original frozen array at this revision.
	bool Upgrade(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("roll"));
		if (!HostOnly(C)) return false;
		if (!Find(*C.Root,TEXT("rolls"),Key)) return C.Fail(TEXT("denied"));
		auto& R = Edit(C,TEXT("rolls"),Key);
		const int64 New = Int(A,TEXT("catalog_version"));
		if (!Matches(R,A) || Str(A,TEXT("owner")) != Str(R,TEXT("owner")) ||
			Int(A,TEXT("from_catalog")) != Int(R,TEXT("catalog_version"),1) ||
			New <= Int(A,TEXT("from_catalog")) || New > MAX_int32 || !OptionalFields(A,EJson::Boolean,{TEXT("quarantine")}))
			return C.Fail(TEXT("stale_offer"));
		if (Is(R,TEXT("delivering"))) return C.Fail(TEXT("delivery_pending"));
		const bool bActive = Waiting(R);
		if (!bActive && !Final(R)) return C.Fail(TEXT("invalid_upgrade"));
		if (!bActive && !Obj(R,TEXT("receipt")) && !RecoverReceipt(C,R,Int(A,TEXT("event_seq")))) return false;
		if (bActive && (Bool(A,TEXT("quarantine")) || !Available(C,R)))
		{
			R.SetStringField(TEXT("status"),TEXT("quarantined"));
			R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
			Summary(R,*C.Output);
			return true;
		}
		if (bActive && (!Held(C,R) || !DeliveryShape(C,R))) return false;
		if (A.HasField(TEXT("option_ids")) && !Rename(C,R,A)) return false;
		if (bActive) R.SetStringField(TEXT("status"),TEXT("open"));
		R.RemoveField(TEXT("missing_reward"));
		R.SetNumberField(TEXT("catalog_version"),New);
		R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
		Summary(R,*C.Output);
		Announce(C,TEXT("loot_upgraded"),R);
		return true;
	}

	bool Outbox(FESGContext& C, const FJsonObject& A)
	{
		const FString Provider = Str(A,TEXT("provider"));
		if (!HostOnly(C)) return false;
		if (A.HasField(TEXT("dispatch")))
		{
			const auto* Work = Find(*C.Root,TEXT("dispatches"),Str(A,TEXT("dispatch")));
			if (!Work || Str(*Work,TEXT("provider")) != Provider) return C.Fail(TEXT("denied"));
			C.Output = Clone(*Work);
			return true;
		}
		// After a restart the service asks for everything that it has not confirmed.
		if (!Id(Provider) || !OptionalIntegers(A,{TEXT("limit")},1,256) || !OptionalIds(A,{TEXT("after")})) return C.Fail(TEXT("bad_page"));
		TArray<FString> Waiting;
		if (const auto* All = Rows(*C.Root,TEXT("dispatches")))
			for (const auto& Pair : All->Values)
				if (const auto* Work = World::AsRow(Pair.Value); Work && Is(*Work,TEXT("delivering")) && Str(*Work,TEXT("provider")) == Provider &&
					FString(*Pair.Key).Compare(Str(A,TEXT("after")),ESearchCase::CaseSensitive) > 0) Waiting.Add(FString(*Pair.Key));
		Waiting.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		const int32 Limit = int32(Int(A,TEXT("limit"),64));
		FList Page;
		for (int32 I=0; I<Waiting.Num() && I<Limit; ++I) Page.Add(Text(Waiting[I]));
		if (Waiting.Num() > Limit) C.Output->SetStringField(TEXT("next"),Waiting[Limit-1]);
		C.Output->SetNumberField(TEXT("count"),Page.Num());
		C.Output->SetArrayField(TEXT("dispatches"),Page);
		return true;
	}

	bool Dispatch(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("roll")), Ticket = Str(A,TEXT("dispatch")), Provider = Str(A,TEXT("provider"));
		const auto R = Hold(*C.Root,TEXT("rolls"),Key);
		if (!HostOnly(C)) return false;
		if (!R || !Id(Ticket) || !Id(Provider) || !Authorized(C,*R,A) || Str(*R,TEXT("provider")) != Provider) return C.Fail(TEXT("denied"));
		if (Find(*C.Root,TEXT("dispatches"),Ticket)) return C.Fail(TEXT("dispatch_used"));
		if (!Matches(*R,A) || !Is(*R,TEXT("open"))) return C.Fail(TEXT("stale_offer"));
		if (Overdue(*R,C.Now)) return C.Fail(TEXT("expired"));
		if (!DeliveryShape(C,*R) || !Held(C,*R)) return false;
		if (!IdList(A,TEXT("picked"))) return C.Fail(TEXT("bad_choice"));
		TSet<FString> Chosen;
		for (const auto& V : Arr(A,TEXT("picked"))) Chosen.Add(V->AsString());
		const int64 Choose = Int(*R,TEXT("choose"));
		if (Chosen.Num() != Choose) return C.Fail(TEXT("bad_choice"));
		FList Payload;
		for (const auto& V : Arr(*R,TEXT("options")))
		{
			const auto& Option = *V->AsObject();
			if (Choose && !Chosen.Remove(Str(Option,TEXT("option")))) continue;
			if (!CheckGuards(C,Option)) return false;
			Payload.Add(MakeShared<FJsonValueObject>(Parcel(Option)));
		}
		if (!Chosen.IsEmpty() || Payload.IsEmpty()) return C.Fail(TEXT("bad_choice"));
		auto& Row = Edit(C,TEXT("rolls"),Key);
		Row.SetStringField(TEXT("status"),TEXT("delivering"));
		Row.SetStringField(TEXT("dispatch"),Ticket);
		Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
		auto& Work = Edit(C,TEXT("dispatches"),Ticket);
		Summary(Row,Work);
		Work.SetStringField(TEXT("dispatch"),Ticket);
		Work.SetStringField(TEXT("provider"),Provider);
		Work.SetStringField(TEXT("owner"),C.Issuer);
		Work.SetArrayField(TEXT("picked"),Arr(A,TEXT("picked")));
		Work.SetArrayField(TEXT("payload"),Payload);
		if (Json(Work).Len() > MaxDelivery) return C.Fail(TEXT("delivery_too_large"));
		Summary(Row,*C.Output);
		C.Output->SetStringField(TEXT("dispatch"),Ticket);
		FJsonObject Event(*C.Output);
		Event.SetStringField(TEXT("provider"),Provider);
		Event.SetStringField(TEXT("owner"),C.Issuer);
		Event.SetNumberField(TEXT("count"),Payload.Num());
		C.Emit(TEXT("loot_dispatched"),Event);
		return true;
	}

	bool Reconcile(FESGContext& C, const FJsonObject& A)
	{
		const FString Ticket = Str(A,TEXT("dispatch")), Provider = Str(A,TEXT("provider")), Key = Str(A,TEXT("roll"));
		const FString Confirmation = Str(A,TEXT("confirmation")), Proof = Provider + TEXT("/") + Confirmation;
		const auto Work = Hold(*C.Root,TEXT("dispatches"),Ticket);
		const auto* R = Find(*C.Root,TEXT("rolls"),Key);
		if (!HostOnly(C)) return false;
		if (!Work || !R) return C.Fail(TEXT("denied"));
		if (!Matches(*R,A) || !Is(*R,TEXT("delivering")) || Str(*R,TEXT("dispatch")) != Ticket || Str(*Work,TEXT("provider")) != Provider ||
			Str(*Work,TEXT("roll")) != Key || !Is(*Work,TEXT("delivering"))) return C.Fail(TEXT("stale_dispatch"));
		if (!OptionalFields(A,EJson::Boolean,{TEXT("not_applied")}) || Bool(A,TEXT("not_applied")) == A.HasField(TEXT("confirmation")))
			return C.Fail(TEXT("invalid_confirmation"));
		const bool bBack = Bool(A,TEXT("not_applied"));
		if (bBack)
		{
			auto& Row = Edit(C,TEXT("rolls"),Key);
			Row.SetStringField(TEXT("status"),TEXT("open"));
			Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
			Row.RemoveField(TEXT("dispatch"));
			Summary(Row,*C.Output);
			Announce(C,TEXT("loot_dispatch_cancelled"),Row);
		}
		else
		{
			const auto* Used = Rows(*C.Root,TEXT("confirmations"));
			if (!Id(Confirmation) || (Used && Used->HasField(Proof))) return C.Fail(TEXT("invalid_confirmation"));
			auto Settled = Clone(*Work);
			Settled->SetStringField(TEXT("confirmation"),Confirmation);
			TGuardValue<FString> Recipient(C.Issuer,Str(*Work,TEXT("owner")));
			if (!Finish(C,Key,*Settled,EEnd::Deliver)) return false;
			auto& Row = Edit(C,TEXT("confirmations"),Proof);
			Row.SetStringField(TEXT("dispatch"),Ticket);
			Row.SetNumberField(TEXT("closed_at"),C.Now);
		}
		auto& Row = Edit(C,TEXT("dispatches"),Ticket);
		Row.SetStringField(TEXT("status"),bBack ? TEXT("cancelled") : TEXT("paid"));
		if (!bBack) Row.SetStringField(TEXT("confirmation"),Confirmation);
		Row.SetNumberField(TEXT("closed_at"),C.Now);
		Row.RemoveField(TEXT("payload"));
		return true;
	}
}
