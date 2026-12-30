// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemUpkeep.h"
#include "ESGItemWork.h"
#include "ESGOpening.h"
#include "ESGPlan.h"

// What happens without a player: deadlines, the opening of a saved world and the end of old records.
namespace ESGItems
{
/** Something of this feature that is due at a time. */
struct FTask
{
	const TCHAR* Kind = nullptr;
	const TCHAR* Family = nullptr;
	FString Key;
	int64 Due = Never;
};

/** Every deadline that is still open, or only what is due now. A record that was set aside waits for its next try. */
static void Tasks(FStore& S, TFunctionRef<void(const FTask&)> Visit)
{
	auto Offer = [&](const TCHAR* Kind, const TCHAR* Family, const FString& Key, int64 Due, const FJsonObject& Row)
	{
		if (Bool(Row,TEXT("stuck"))) return;
		Visit(FTask{Kind,Family,Key,FMath::Max(Due,Int(Row,TEXT("retry_at")))});
	};
	for (const auto& Bag : S.Rows(TEXT("containers")).Values)
		for (const auto& Pair : S.In(FString(*Bag.Key)).Stacks)
		{
			const auto& E = Pair.Value;
			// A reserved copy is settled when its reservation ends, and so is everything in a reserved bag.
			if (E.Expires == Never || E.bHeld || S.Held(FString(*Bag.Key))) continue;
			// A calendar has no world time. What spoils by it is due when it gets there, and then at once.
			const auto* D = S.Definition(E.Item);
			const bool bCalendar = D && D->HasField(TEXT("clock"));
			if (S.Spoiled(E)) Offer(TEXT("expiry"),TEXT("stacks"),FString(*Pair.Key),bCalendar ? 0 : E.Expires,*S.Stack(FString(*Pair.Key)));
			else if (!bCalendar) Visit(FTask{TEXT("expiry"),TEXT("stacks"),Pair.Key,E.Expires});
		}
	for (const auto& Pair : S.Rows(TEXT("holds")).Values)
		if (const auto& H = *Pair.Value->AsObject(); H.HasField(TEXT("until")) && !Bool(H,TEXT("job_hold"))) Offer(TEXT("hold"),TEXT("holds"),FString(*Pair.Key),Int(H,TEXT("until")),H);
	for (const auto& Pair : S.Rows(TEXT("jobs")).Values)
		if (const auto& J = *Pair.Value->AsObject(); Str(J,TEXT("status")) == TEXT("active") && !J.HasField(TEXT("schedule"))) Offer(TEXT("job"),TEXT("jobs"),FString(*Pair.Key),Int(J,TEXT("due")),J);
	for (const auto& Pair : S.Rows(TEXT("attempts")).Values)
		if (const auto& T = *Pair.Value->AsObject(); Str(T,TEXT("status")) == TEXT("pending")) Offer(TEXT("attempt"),TEXT("attempts"),FString(*Pair.Key),Int(T,TEXT("deadline")),T);
	for (const auto& Pair : S.Rows(TEXT("payloads")).Values)
		if (const auto& P = *Pair.Value->AsObject(); P.HasField(TEXT("retire_at"))) Offer(TEXT("payload"),TEXT("payloads"),FString(*Pair.Key),Int(P,TEXT("retire_at")),P);
	// A parcel of an unknown item has no deadline. It is due as soon as somebody defines the item.
	for (const auto& Pair : S.Rows(TEXT("parcels")).Values)
		if (const auto& P = *Pair.Value->AsObject(); !KnownItem(S,Str(P,TEXT("item"))).IsEmpty()) Offer(TEXT("parcel"),TEXT("parcels"),FString(*Pair.Key),Int(P,TEXT("since")),P);
}

static int64 LookForWork(FStore& S)
{
	const auto* Items = Obj(*S.C.Root,TEXT("items"));
	if (Items && Items->HasField(TEXT("regrant_after"))) return Int(*Items,TEXT("regrant_since"));
	int64 First = Never;
	Tasks(S,[&](const FTask& T) { First = FMath::Min(First,T.Due); });
	for (const auto& Pair : S.Rows(TEXT("reports")).Values) First = FMath::Min(First,Int(*Pair.Value->AsObject(),TEXT("since")));
	return First == Never ? -1 : First;
}

// The alarm asks after every commit, because a calendar can make things spoil. Most commits change neither, and
// committed rows never change. So the answer is kept with the rows and the ticks that it was made from.
int64 NextItemWork(const FJsonObject& Root, int64 Now)
{
	struct FAnswer
	{
		TWeakPtr<FJsonObject> Rows;
		TArray<TPair<FString,int64>> Ticks;
		int64 First = -1;
	};
	static FAnswer Known[4];
	static int32 Next = 0;
	const auto* Slot = Root.Values.Find(TEXT("items"));
	const TSharedPtr<FJsonObject> Own = Slot && (*Slot)->Type == EJson::Object ? (*Slot)->AsObject() : nullptr;
	if (!Own) return -1;
	FESGContext C;
	C.Root = MakeShared<FJsonObject>(Root);
	C.Now = Now;
	FStore S(C);
	auto Tick = [&](const FString& Clock)
	{
		FJsonObject Probe;
		Probe.SetStringField(TEXT("clock"),Clock);
		return S.Time(Probe);
	};
	const bool bKeeps = IsInGameThread();
	if (bKeeps)
		for (const auto& Answer : Known)
			if (Answer.Rows.Pin() == Own && !Answer.Ticks.ContainsByPredicate([&](const auto& Pair) { return Tick(Pair.Key) != Pair.Value; })) return Answer.First;
	FAnswer Fresh;
	Fresh.Rows = Own;
	Fresh.First = LookForWork(S);
	if (!bKeeps) return Fresh.First;
	for (const auto& Pair : S.Rows(TEXT("catalog")).Values)
		if (const FString Clock = Str(*Pair.Value->AsObject(),TEXT("clock")); !Clock.IsEmpty() && !Fresh.Ticks.ContainsByPredicate([&](const auto& T) { return T.Key == Clock; }))
			Fresh.Ticks.Emplace(Clock,Tick(Clock));
	Known[Next] = Fresh;
	Next = (Next + 1) % UE_ARRAY_COUNT(Known);
	return Fresh.First;
}

/** One piece of due work, as the operation that a host would send for it. */
static bool Settle(FESGContext& C, const FTask& T)
{
	FJsonObject Step;
	FString Issuer = C.Issuer;
	const TCHAR* Op = TEXT("item_expire");
	{
		FStore S(C);
		const auto* Row = Obj(S.Rows(T.Family),T.Key);
		if (!Row) return true;
		const FString Kind = T.Kind;
		if (Kind == TEXT("expiry")) return ExpireDue(C,T.Key);
		if (Kind == TEXT("parcel")) return OpenParcel(C,T.Key);
		Issuer = Str(*Row,TEXT("issuer"),Issuer);
		if (Kind == TEXT("hold")) { Op = TEXT("item_hold_expire"); Step.SetStringField(TEXT("hold"),T.Key); Step.SetField(TEXT("generation"),Row->TryGetField(TEXT("generation"))); }
		else if (Kind == TEXT("job")) { Op = TEXT("item_job_complete"); Step.SetStringField(TEXT("job"),T.Key); }
		else if (Kind == TEXT("attempt")) { Op = TEXT("item_attempt_end"); Step.SetStringField(TEXT("attempt"),T.Key); }
		else { Op = TEXT("item_attachment_collect"); Step.SetStringField(TEXT("key"),T.Key); Step.SetField(TEXT("base"),Row->TryGetField(TEXT("base"))); }
	}
	// It belongs to the player who began it, also while the host settles it.
	TGuardValue<FString> Owner(C.Issuer,Issuer);
	return C.Run(Op,Step);
}

bool Wake(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const int32 Limit = int32(FMath::Min<int64>(Int(A,TEXT("limit"),16),64));
	// Only the first work of a plan that nobody else has filled can be too large for every plan.
	const bool bFresh = C.IsFresh();
	int32 Done = 0, Deferred = 0;
	bool bMore = false;
	TArray<FTask> Due;
	// One piece of work can make the next one due at once, such as the units of a job after a long pause.
	for (int32 Next=0; !bMore; ++Next)
	{
		if (Next == Due.Num())
		{
			Next = 0;
			Due.Reset();
			FStore S(C);
			Tasks(S,[&](const FTask& T) { if (T.Due <= C.Now) Due.Add(T); });
			if (Due.IsEmpty()) break;
			Due.Sort([](const FTask& L, const FTask& R)
			{
				if (L.Due != R.Due) return L.Due < R.Due;
				if (const int32 Order = FCString::Strcmp(L.Kind,R.Kind)) return Order < 0;
				return L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0;
			});
		}
		const FTask T = Due[Next];
		if (Done + Deferred >= Limit) { bMore = true; break; }
		FString Refusal;
		if (C.Attempt([&] { return Settle(C,T); },Refusal)) { ++Done; continue; }
		// Nothing is wrong with this work. It comes again with the next page.
		if (ESG::IsNotNow(Refusal,bFresh && !(Done + Deferred))) { bMore = true; break; }
		++Deferred;
		if (FCString::Strcmp(T.Kind,TEXT("expiry")) == 0)
		{
			if (!DeferExpiry(C,T.Key,Refusal)) return false;
			continue;
		}
		FStore S(C);
		auto& Row = Ensure(S.Family(T.Family),T.Key);
		Defer(Row,Refusal,C.Now);
		if (Int(Row,TEXT("tries")) >= 12) Row.SetBoolField(TEXT("stuck"),true);
		C.EmitOwned(TEXT("item_deferred"),FNote().Id(TEXT("kind"),T.Kind).Id(TEXT("id"),T.Key).From(Row,{TEXT("reason"),TEXT("tries"),TEXT("retry_at")}).Id(TEXT("owner"),Str(Row,TEXT("issuer"))).Row);
	}
	if (FStore(C).Rows(TEXT("reports")).Values.Num())
	{
		if (!TellRest(C)) return false;
		++Done;
		bMore |= FStore(C).Rows(TEXT("reports")).Values.Num() > 0;
	}
	const auto* Items = Obj(*C.Root,TEXT("items"));
	if (!bMore && Items && Items->HasField(TEXT("regrant_after")))
	{
		FJsonObject Page;
		FString Refusal;
		Page.SetNumberField(TEXT("limit"),Limit);
		if (C.Attempt([&] { return C.Run(TEXT("item_reconcile_grants"),Page); },Refusal))
		{
			const bool bRest = Bool(*C.Output,TEXT("more"));
			bMore |= bRest;
			Done += !bRest || Int(*C.Output,TEXT("count")) > 0;
		}
		else if (ESG::IsNotNow(Refusal,bFresh && !(Done + Deferred))) bMore = true;
		else
		{
			// A pass that cannot go on must not wake the host for ever.
			for (const auto* K : {TEXT("regrant_after"),TEXT("regrant_since")}) C.State(TEXT("items")).RemoveField(K);
			C.EmitOwned(TEXT("item_deferred"),FNote().Id(TEXT("kind"),TEXT("grants")).Id(TEXT("reason"),Id(Refusal) ? Refusal : FString(TEXT("refused"))).Row);
			++Done;
		}
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Done);
	C.Output->SetNumberField(TEXT("deferred"),Deferred);
	C.Output->SetBoolField(TEXT("more"),bMore);
	return C.Error.IsEmpty();
}

// Work that was set aside: try it again now, or write it off.
bool Retry(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const FString Kind = Str(A,TEXT("kind")), Key = Str(A,TEXT("id"));
	const TCHAR* Family = Kind == TEXT("expiry") ? TEXT("stacks") : Kind == TEXT("hold") ? TEXT("holds") : Kind == TEXT("job") ? TEXT("jobs") : Kind == TEXT("attempt") ? TEXT("attempts") : Kind == TEXT("parcel") ? TEXT("parcels") : TEXT("payloads");
	FStore S(C);
	const auto* Row = Obj(S.Rows(Family),Key);
	if (!Row) return C.Fail(TEXT("missing"));
	const FString Issuer = Str(*Row,TEXT("issuer"),C.Issuer);
	if (!Bool(A,TEXT("drop")))
	{
		auto& Mine = Kind == TEXT("expiry") ? S.Edit(Key) : Ensure(S.Family(Family),Key);
		for (const auto* K : {TEXT("retry_at"),TEXT("tries"),TEXT("reason"),TEXT("stuck")}) Mine.RemoveField(K);
		return true;
	}
	if (Kind == TEXT("expiry"))
	{
		// The spoiled units leave without a product.
		const int64 Units = S.Late(*Row);
		if (!Units || !S.Free(*Row,true) || Row->HasField(TEXT("inner"))) return C.Fail(TEXT("blocked"));
		const auto Note = FNote().Id(TEXT("stack"),Key).From(*Row,{TEXT("item"),TEXT("container")}).Number(TEXT("count"),Units).Id(TEXT("owner"),S.Owner(Str(*Row,TEXT("container"))));
		return S.Spend(Key,Units,true) && S.Finish(TEXT("item_expired"),Note.Row,TEXT("expiry"));
	}
	if (Kind == TEXT("parcel"))
	{
		S.Family(Family).RemoveField(Key);
		C.EmitOwned(TEXT("item_claim_dropped"),FNote().Id(TEXT("kind"),Kind).Id(TEXT("id"),Key).Id(TEXT("owner"),Issuer).Row);
		return C.Error.IsEmpty();
	}
	if (Kind != TEXT("job") && Kind != TEXT("attempt")) return C.Fail(TEXT("invalid_drop"));
	const FString Status = Str(*Row,TEXT("status"));
	if (Status == TEXT("claim") || Status == TEXT("refund_due") || Bool(*Row,TEXT("owed")))
	{
		// A claim that travelled to another world, or that the host settled in another way, ends without a delivery.
		auto& Mine = Ensure(S.Family(Family),Key);
		if (Status != TEXT("claim") && Status != TEXT("refund_due")) Mine.RemoveField(TEXT("owed"));
		else Mine.SetStringField(TEXT("status"),TEXT("dropped"));
		const auto Note = FNote().Id(TEXT("kind"),Kind).Id(TEXT("id"),Key).Id(TEXT("owner"),Issuer);
		Close(S,Family,Key,{TEXT("job"),TEXT("issuer"),TEXT("status"),TEXT("recipe"),TEXT("stack"),TEXT("item"),TEXT("reason"),TEXT("draw"),TEXT("score"),TEXT("deadline"),TEXT("due"),TEXT("generation")});
		C.EmitOwned(TEXT("item_claim_dropped"),Note.Row);
		return C.Error.IsEmpty();
	}
	if (Kind != TEXT("job")) return C.Fail(TEXT("invalid_drop"));
	TGuardValue<FString> Owner(C.Issuer,Issuer);
	FJsonObject Step;
	Step.SetStringField(TEXT("job"),Key);
	return C.Run(TEXT("item_job_cancel"),Step);
}

// ---- A saved world opens

// Each piece of work is found in the rows, so an interrupted opening simply goes on.
void OpenItems(FESGContext& C, int64& Budget, bool& bMore)
{
	const FString Session = ESG::Opening::Session(C);
	const auto* Items = Obj(*C.Root,TEXT("items"));
	if (!Items || Str(*Items,TEXT("opened")) == Session) return;
	FStore S(C);
	auto Spend = [&] { if (Budget <= 0) { bMore = true; return false; } --Budget; return true; };
	// After a restart nobody has a chest open any more, and the old numbers can never be used again. Definitions that
	// are installed during play close nothing.
	if (ESG::Opening::IsNewHost(C))
		for (const auto& Name : Ordered(S.Rows(TEXT("containers"))))
			if (S.Bag(Name)->HasField(TEXT("access")))
			{
				if (!Spend()) return;
				S.EditBag(Name).RemoveField(TEXT("access"));
			}
	// The worn effects are looked at again below. Whoever still has no attributes then is noted again.
	if (!S.Rows(TEXT("ungiven")).Values.IsEmpty()) C.State(TEXT("items")).RemoveField(TEXT("ungiven"));
	// Finished work of an earlier release carried its whole request and no end.
	for (const TCHAR* Family : {TEXT("jobs"),TEXT("attempts")})
		for (const auto& Key : Ordered(S.Rows(Family)))
		{
			const auto& Row = *Obj(S.Rows(Family),Key);
			const FString Status = Str(Row,TEXT("status"));
			if (Row.HasField(TEXT("closed_at")) || Works(Row) || Status == TEXT("claim") || Status == TEXT("pending") || Status == TEXT("refund_due") || Bool(Row,TEXT("owed"))) continue;
			if (!Spend()) return;
			Close(S,Family,Key,{TEXT("job"),TEXT("issuer"),TEXT("status"),TEXT("recipe"),TEXT("stack"),TEXT("reason"),TEXT("draw"),TEXT("score"),TEXT("deadline"),TEXT("due"),TEXT("generation")});
		}
	// The first release kept a bare number for every reservation that ever was. The highest one is enough. There can be
	// thousands, and each is little work.
	int32 Dropped = 0;
	for (const auto& Key : Ordered(S.Rows(TEXT("generations"))))
	{
		if (Obj(S.Rows(TEXT("generations")),Key) || Obj(S.Rows(TEXT("holds")),Key)) continue;
		if (Dropped++ % 64 == 0 && !Spend()) return;
		Forget(C,Int(S.Rows(TEXT("generations")),Key));
		S.Family(TEXT("generations")).RemoveField(Key);
	}
	// Two lots with one number would stop every later release. The second one gets a number of its own.
	struct FSlice { int64 Start, End; FString Stack; int32 Lot; };
	TMap<int64,TArray<FSlice>> Slices;
	for (const auto& Pair : S.Rows(TEXT("stacks")).Values)
	{
		const auto* Row = World::AsRow(Pair.Value);
		const auto& Lots = Row ? Arr(*Row,TEXT("lots")) : Arr(FJsonObject(),TEXT("lots"));
		for (int32 I=0; I<Lots.Num(); ++I)
			if (const auto* Lot = World::AsRow(Lots[I])) Slices.FindOrAdd(Int(*Lot,TEXT("birth"))).Add(FSlice{Int(*Lot,TEXT("start")),Int(*Lot,TEXT("end")),FString(*Pair.Key),I});
	}
	for (auto& Pair : Slices)
	{
		if (Pair.Value.Num() < 2) continue;
		Pair.Value.Sort([](const FSlice& L, const FSlice& R) { return L.Start != R.Start ? L.Start < R.Start : L.Stack.Compare(R.Stack,ESearchCase::CaseSensitive) < 0; });
		int64 End = 0;
		for (const auto& Slice : Pair.Value)
		{
			if (Slice.Start >= End) { End = Slice.End; continue; }
			if (!Spend()) return;
			Arr(S.Edit(Slice.Stack),TEXT("lots"))[Slice.Lot]->AsObject()->SetNumberField(TEXT("birth"),S.Advance(TEXT("created")));
		}
	}
	// Count the references of every payload once. A wrong number would keep it for ever or lose it too early.
	TMap<FString,int32> References;
	for (const auto& Pair : S.Rows(TEXT("stacks")).Values)
		if (const auto* Row = World::AsRow(Pair.Value); const auto* Links = Row ? Obj(*Row,TEXT("links")) : nullptr)
			for (const auto& Link : Links->Values) ++References.FindOrAdd(Str(*Links,FString(*Link.Key)));
	for (const auto& Key : Ordered(S.Rows(TEXT("payloads"))))
	{
		const auto& P = *Obj(S.Rows(TEXT("payloads")),Key);
		const int32 Real = References.FindRef(Key);
		if (Int(P,TEXT("references"),-1) == Real && P.HasField(TEXT("retire_at")) == !Real) continue;
		if (!Spend()) return;
		auto& Mine = Ensure(S.Family(TEXT("payloads")),Key);
		Mine.SetNumberField(TEXT("references"),Real);
		if (Real) Mine.RemoveField(TEXT("retire_at"));
		else Mine.SetNumberField(TEXT("retire_at"),C.Now + Int(Mine,TEXT("retention")));
	}
	// What cannot be repaired stays as it is, and the host learns about it.
	for (const auto& Pair : S.Rows(TEXT("containers")).Values)
	{
		TArray<FString> Chain;
		const auto& B = *Pair.Value->AsObject();
		if (!S.Path(FString(*Pair.Key),Chain)) ESG::Opening::Report(C,TEXT("containers/") + FString(*Pair.Key),TEXT("invalid_tree"));
		else if (B.HasField(TEXT("kind")) && !Obj(S.Rows(TEXT("kinds")),Str(B,TEXT("kind")))) ESG::Opening::Report(C,TEXT("containers/") + FString(*Pair.Key),TEXT("unknown_container_kind"));
	}
	for (const auto& Pair : S.Rows(TEXT("stacks")).Values)
	{
		const auto& Row = *Pair.Value->AsObject();
		const auto* Hold = Row.HasField(TEXT("hold")) ? Obj(S.Rows(TEXT("holds")),Str(Row,TEXT("hold"))) : nullptr;
		if (!S.Definition(Str(Row,TEXT("item")))) ESG::Opening::Report(C,TEXT("stacks/") + FString(*Pair.Key),TEXT("missing_definition"));
		else if (!S.Bag(Str(Row,TEXT("container")))) ESG::Opening::Report(C,TEXT("stacks/") + FString(*Pair.Key),TEXT("missing_container"));
		else if (Row.HasField(TEXT("hold")) && (!Hold || !Includes(Arr(*Hold,TEXT("stacks")),FString(*Pair.Key)))) ESG::Opening::Report(C,TEXT("stacks/") + FString(*Pair.Key),TEXT("wrong_hold"));
		if (const auto* Links = Obj(Row,TEXT("links")))
			for (const auto& Link : Links->Values)
				if (!Obj(S.Rows(TEXT("payloads")),Str(*Links,FString(*Link.Key)))) { ESG::Opening::Report(C,TEXT("stacks/") + FString(*Pair.Key),TEXT("missing_attachment")); break; }
	}
	for (const auto& Pair : S.Rows(TEXT("parcels")).Values)
		if (KnownItem(S,Str(*Pair.Value->AsObject(),TEXT("item"))).IsEmpty()) ESG::Opening::Report(C,TEXT("parcels/") + FString(*Pair.Key),TEXT("missing_definition"));
	for (const auto& Pair : S.Rows(TEXT("jobs")).Values)
		if (const auto& J = *Pair.Value->AsObject(); Works(J) && Arr(J,TEXT("stacks")).Num() && !Obj(S.Rows(TEXT("holds")),FString(*Pair.Key))) ESG::Opening::Report(C,TEXT("jobs/") + FString(*Pair.Key),TEXT("wrong_hold"));
	C.State(TEXT("items")).SetStringField(TEXT("opened"),Session);
}

// Runs after all features, because worn effects need their owners and definitions to be ready.
void OpenGrants(FESGContext& C, int64& Budget, bool& bMore)
{
	const FString Session = ESG::Opening::Session(C);
	const auto* Items = Obj(*C.Root,TEXT("items"));
	if (!Items) return;
	const bool bBegun = Str(*Items,TEXT("regranted")) == Session;
	if (bBegun && !Items->HasField(TEXT("regrant_after"))) return;
	const auto* Catalog = Obj(*Items,TEXT("catalog"));
	bool bGives = false;
	if (Catalog) for (const auto& Pair : Catalog->Values) bGives |= Arr(*Pair.Value->AsObject(),TEXT("gives")).Num() > 0;
	if (!bGives && !Obj(*Items,TEXT("grants"))) return;
	TGuardValue<FString> Module(C.Module,TEXT("items"));
	auto& State = C.State(TEXT("items"));
	if (!bBegun)
	{
		State.SetStringField(TEXT("regranted"),Session);
		RegrantAll(C);
	}
	FJsonObject Page;
	Page.SetNumberField(TEXT("limit"),FMath::Clamp<int64>(Budget,1,64));
	const bool bFresh = C.IsFresh();
	FString Refusal;
	if (!C.Attempt([&] { return ReconcileGrants(C,Page); },Refusal))
	{
		// The page is full, or effects that are due come first and nobody settles them before the world is open. The alarm
		// goes on then.
		if (ESG::IsNotNow(Refusal,bFresh)) return;
		for (const auto* K : {TEXT("regrant_after"),TEXT("regrant_since")}) C.State(TEXT("items")).RemoveField(K);
		ESG::Opening::Report(C,TEXT("grants"),Refusal);
		return;
	}
	Budget -= Int(*C.Output,TEXT("count")) + Arr(*C.Output,TEXT("problems")).Num();
	for (const auto& V : Arr(*C.Output,TEXT("problems"))) ESG::Opening::Report(C,TEXT("stacks/") + Str(*V->AsObject(),TEXT("stack")),Str(*V->AsObject(),TEXT("reason")));
	bMore = Bool(*C.Output,TEXT("more")) && Int(*C.Output,TEXT("count")) + Arr(*C.Output,TEXT("problems")).Num() > 0;
}

// ---- Old records

void PruneItems(FESGContext& C, int64 Before, ESG::Retention::FBudget& Budget)
{
	auto Closed = [&](const FString&, const FJsonObject& Row) { return ESG::Retention::Ended(Row,Before); };
	TMap<FString,int64> Numbers;
	{
		FStore S(C);
		for (const auto& Pair : S.Rows(TEXT("generations")).Values)
			if (const auto* Row = World::AsRow(Pair.Value)) Numbers.Add(FString(*Pair.Key),Int(*Row,TEXT("generation")));
	}
	for (const TCHAR* Family : {TEXT("jobs"),TEXT("attempts"),TEXT("generations")}) ESG::Retention::Drop(C,TEXT("items"),Family,Budget,Closed);
	for (const auto& Pair : Numbers) if (!FStore(C).Rows(TEXT("generations")).HasField(Pair.Key)) Forget(C,Pair.Value);
}
}
