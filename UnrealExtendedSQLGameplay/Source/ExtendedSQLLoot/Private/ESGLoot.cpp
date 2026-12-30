// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"

namespace ESGLoot
{
bool Matches(const FJsonObject& R, const FJsonObject& A)
{
	return Int(R,TEXT("revision")) == Int(A,TEXT("revision"),-1) &&
		(!R.HasField(TEXT("source")) || Int(R,TEXT("generation")) == Int(A,TEXT("generation"),-1));
}

bool Authorized(const FESGContext& C, const FJsonObject& R, const FJsonObject& A)
{
	if (!Bool(R,TEXT("shared")) && Str(R,TEXT("owner")) != C.Issuer) return false;
	if (!R.HasField(TEXT("source"))) return true;
	const auto* S = Find(*C.Root,TEXT("sources"),Str(R,TEXT("source")));
	return S && (!R.HasField(TEXT("roster")) || HasText(R,TEXT("roster"),C.Issuer)) && HasText(*S,TEXT("players"),C.Issuer) && Int(*S,TEXT("generation")) == Int(R,TEXT("generation")) &&
		Int(A,TEXT("generation")) == Int(R,TEXT("generation")) && (!A.HasField(TEXT("access_revision")) || Int(A,TEXT("access_revision")) == Int(*S,TEXT("revision")));
}

bool Readable(const FESGContext& C, const FJsonObject& R, const FJsonObject& A)
{
	const auto* Paid = Obj(R,TEXT("receipt"));
	if (Final(R) && Str(Paid ? *Paid : R,TEXT("owner")) == C.Issuer) return true;
	FJsonObject Access(A);
	if (!A.HasField(TEXT("generation")) && R.HasField(TEXT("generation"))) Access.SetNumberField(TEXT("generation"),Int(R,TEXT("generation")));
	return Authorized(C,R,Access);
}

bool RollSettings(const FJsonObject& A)
{
	if (!OptionalIds(A,{TEXT("grant_variant")}) || (A.HasField(TEXT("grant_variant")) && A.HasField(TEXT("provider")))) return false;
	if (!OptionalIntegers(A,{TEXT("level")},0,MAX_int32) || !OptionalIntegers(A,{TEXT("stream_version")},1,2) ||
		!OptionalIntegers(A,{TEXT("resolver_version")},1,1) || !OptionalIntegers(A,{TEXT("catalog_version"),TEXT("policy_version")},1) ||
		!OptionalIntegers(A,{TEXT("choose"),TEXT("offer_size")},0,128) || !OptionalIntegers(A,{TEXT("party")},1,10000) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("exact_tier"),TEXT("preflight"),TEXT("allow_fewer"),TEXT("takes_fewer")}) || !IdList(A,TEXT("exclude_on")) ||
		!OptionalFields(A,EJson::Number,{TEXT("fortune"),TEXT("amount_multiplier")}) || Num(A,TEXT("amount_multiplier"),1) < 0 || Num(A,TEXT("fortune")) < 0 ||
		(Bool(A,TEXT("exact_tier")) && Int(A,TEXT("level")) > 4) || (A.HasField(TEXT("offer_size")) && Int(A,TEXT("offer_size")) < Int(A,TEXT("choose"))) ||
		!OptionalFields(A,EJson::Object,{TEXT("scopes")})) return false;
	if (const auto* Scopes = Obj(A,TEXT("scopes")))
	{
		if (Scopes->Values.Num() > 32) return false;
		for (const auto& Pair : Scopes->Values) if (!Id(FString(*Pair.Key)) || !Id(Str(*Scopes,FString(*Pair.Key)))) return false;
	}
	if (!A.HasField(TEXT("table"))) return true;
	// A published table is taken as it is. The caller can only limit its value further.
	for (const TCHAR* Field : {TEXT("entries"),TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("quality_bias"),TEXT("qualities"),TEXT("by_level"),TEXT("fallback")})
		if (A.HasField(Field)) return false;
	return OptionalIntegers(A,{TEXT("most_value")},0);
}

// How often names have become free is kept for many of them together, in a fixed number of places, so it never grows.
// Rolls that leave no row have places of their own. They come by the hundred and would change those of the others.
static FString PlaceOf(const FString& Name, bool bNoRow) { return (bNoRow ? TEXT("n") : TEXT("")) + LexToString(World::Draw(TEXT("loot_name|") + Name,128)); }

void NextUse(FESGContext& C, const FString& Name, bool bNoRow)
{
	auto& Uses = Edit(C,TEXT("names"),TEXT("uses"));
	const FString Place = PlaceOf(Name,bNoRow);
	Uses.SetNumberField(Place,Int(Uses,Place)+1);
}

/** Where a roll without a seed begins. It belongs to the thing that is opened and not to the request, so a try that was
 * refused finds the same content again. A name that has left the world and comes back finds something new. */
static int32 FreshSeed(FESGContext& C, const FString& Name, bool bNoRow, const FString& Use)
{
	const auto* Uses = Find(*C.Root,TEXT("names"),TEXT("uses"));
	return int32(uint32(C.RandomOf(TEXT("loot|") + Name + TEXT("|") + LexToString(Uses ? Int(*Uses,PlaceOf(Name,bNoRow)) : 0) + TEXT("|") + Use) * 4294967296.));
}

static int32 InitialSeed(const FJsonObject& A, const FString& Audience)
{
	if (Int(A,TEXT("stream_version"),1) == 1) return int32(Int(A,TEXT("seed")));
	const FString Key = TEXT("loot_v2|") + Str(A,TEXT("roll")) + TEXT("|") + Audience + TEXT("|") + LexToString(Int(A,TEXT("seed")));
	return int32(World::Draw(Key,MAX_uint32));
}

// Save only the reachable tables. Catalog edits may affect new rolls but cannot
// replace the alternatives or prices of an existing offer.
static bool Freeze(const FJsonObject& Table, const FJsonObject* Catalog, FJsonObject& Frozen, int32 Depth = 0)
{
	if (Depth >= MaxTableDepth) return false;
	TArray<FString> Keys;
	if (!References(Table,Keys)) return false;
	for (const auto& Key : Keys)
	{
		if (Frozen.HasField(Key)) continue;
		const auto* Child = Catalog ? Obj(*Catalog,Key) : nullptr;
		if (!Child || Frozen.Values.Num() >= 512) return false;
		Frozen.SetObjectField(Key,Clone(*Child));
		if (!Freeze(*Child,Catalog,Frozen,Depth+1)) return false;
	}
	return true;
}

FList PublicOptions(const FJsonObject& R)
{
	// A settled row only keeps what was paid. Both lists carry the same public fields.
	const auto* Paid = Obj(R,TEXT("receipt"));
	FList Rows;
	for (const auto& V : R.HasField(TEXT("options")) || !Paid ? Arr(R,TEXT("options")) : Arr(*Paid,TEXT("outcomes")))
	{
		const auto& Option = *V->AsObject();
		auto Row = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("option"),TEXT("entry"),TEXT("count"),TEXT("value"),TEXT("quality"),TEXT("affixes")})
			if (Option.HasField(K)) Row->SetField(K,Option.TryGetField(K));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	return Rows;
}

void Summary(const FJsonObject& R, FJsonObject& Out)
{
	for (const TCHAR* K : {TEXT("roll"),TEXT("status"),TEXT("revision"),TEXT("source"),TEXT("generation"),
		TEXT("shared"),TEXT("ends_at"),TEXT("choose"),TEXT("compacted")})
		if (R.HasField(K)) Out.SetField(K,R.TryGetField(K));
	if (R.HasField(TEXT("table_id"))) Out.SetStringField(TEXT("table"),Str(R,TEXT("table_id")));
	if (R.HasField(TEXT("provider"))) Out.SetBoolField(TEXT("external"),true);
}

void Announce(FESGContext& C, const TCHAR* Event, const FJsonObject& R)
{
	FJsonObject Payload;
	Summary(R,Payload);
	Payload.SetStringField(TEXT("owner"),Str(R,TEXT("owner")));
	Payload.SetNumberField(TEXT("count"),Arr(R,TEXT("options")).Num());
	Payload.SetStringField(TEXT("request"),C.Request);
	C.Emit(Event,Payload);
}

void Show(FESGContext& C, const FJsonObject& R)
{
	auto Output = MakeShared<FJsonObject>();
	Summary(R,*Output);
	for (const TCHAR* K : {TEXT("stream"),TEXT("draws"),TEXT("trace"),TEXT("reroll"),TEXT("remaining"),TEXT("seed"),TEXT("start_stream"),
		TEXT("resolver_version"),TEXT("stream_version"),TEXT("policy_version"),TEXT("catalog_version")})
		if (R.HasField(K)) Output->SetField(K,R.TryGetField(K));
	const bool bOver = Overdue(R,C.Now);
	if (bOver) Output->SetStringField(TEXT("status"),TEXT("expired"));
	if (!bOver && !Is(R,TEXT("quarantined")) && !Is(R,TEXT("delivering"))) Output->SetArrayField(TEXT("options"),PublicOptions(R));
	C.Output = Output;
}

/** The name has been used. The answer is what it gave then, and nothing is given now. */
static bool Repeated(FESGContext& C, const FJsonObject& R, const FJsonObject& A)
{
	// A retry can observe an existing offer, never relabel its payment.
	if (A.HasField(TEXT("grant_variant")) && Str(A,TEXT("grant_variant")) != Str(R,TEXT("grant_variant")))
		return C.Fail(TEXT("grant_variant_conflict"));
	Show(C,R);
	C.Output->SetBoolField(TEXT("duplicate"),true);
	return true;
}

// The slot of a chest outlives the receipt behind it. Nobody opens the same generation again.
static bool Consumed(FESGContext& C, const FString& Key, const FString& Chest, int64 Generation)
{
	C.Output->SetStringField(TEXT("roll"),Key);
	C.Output->SetStringField(TEXT("status"),TEXT("closed"));
	C.Output->SetStringField(TEXT("source"),Chest);
	C.Output->SetNumberField(TEXT("generation"),Generation);
	C.Output->SetArrayField(TEXT("options"),{});
	C.Output->SetBoolField(TEXT("duplicate"),true);
	return true;
}

/** What a player knows about a new offer. The steps behind the price are the host's. */
static TSharedPtr<FJsonObject> PublicPrice(const FJsonObject& R)
{
	const auto* Price = Obj(R,TEXT("reroll"));
	if (!Price || Int(R,TEXT("remaining")) <= 0) return nullptr;
	auto Again = Clone(*Price);
	for (const TCHAR* K : {TEXT("limit"),TEXT("grow"),TEXT("price")}) Again->RemoveField(K);
	Again->SetNumberField(TEXT("left"),Int(R,TEXT("remaining")));
	return Again;
}

static bool View(FESGContext& C, const FJsonObject& A)
{
	const FString Chest = Str(A,TEXT("source"));
	FString Key = Str(A,TEXT("roll"));
	FJsonObject Access(A);
	if (Key.IsEmpty())
	{
		// By chest: whether this player may open it, and what the player has got from it.
		const auto* S = Find(*C.Root,TEXT("sources"),Chest);
		if (!S || S->HasField(TEXT("closed_at")) || !HasText(*S,TEXT("players"),C.Issuer) ||
			(A.HasField(TEXT("generation")) && Int(A,TEXT("generation")) != Int(*S,TEXT("generation")))) return C.Fail(TEXT("denied"));
		const auto* Slots = Obj(*S,TEXT("rolls"));
		Key = Slots ? Str(*Slots,Bool(*S,TEXT("shared")) ? FString(TEXT("*")) : C.Issuer) : FString();
		if (Key.IsEmpty() || !Find(*C.Root,TEXT("rolls"),Key))
		{
			C.Output->SetStringField(TEXT("source"),Chest);
			C.Output->SetNumberField(TEXT("generation"),Int(*S,TEXT("generation")));
			C.Output->SetBoolField(TEXT("shared"),Bool(*S,TEXT("shared")));
			C.Output->SetStringField(TEXT("status"),Key.IsEmpty() ? TEXT("ready") : TEXT("closed"));
			return true;
		}
		Access.SetNumberField(TEXT("generation"),Int(*S,TEXT("generation")));
	}
	const auto* R = Find(*C.Root,TEXT("rolls"),Key);
	if (!R || !Readable(C,*R,Access)) return C.Fail(TEXT("denied"));
	Show(C,*R);
	if (const auto Price = PublicPrice(*R)) C.Output->SetObjectField(TEXT("reroll"),Price);
	else C.Output->RemoveField(TEXT("reroll"));
	for (const TCHAR* K : {TEXT("seed"),TEXT("start_stream"),TEXT("stream"),TEXT("trace"),TEXT("draws"),TEXT("level"),TEXT("catalog_version"),TEXT("policy_version"),TEXT("resolver_version"),TEXT("stream_version")})
		C.Output->RemoveField(K);
	// Everybody at a shared chest sees that it is empty. What was taken concerns the one who took it.
	const auto* Paid = Obj(*R,TEXT("receipt"));
	if (Final(*R) && (!Paid || Str(*Paid,TEXT("owner")) != C.Issuer)) C.Output->RemoveField(TEXT("options"));
	return true;
}

// Everything that waits for this player. The key is the roll, so a client only receives the ones that change.
bool Offers(FESGContext& C, const FJsonObject& A)
{
	TArray<TPair<FString,const FJsonObject*>> Mine;
	if (const auto* All = Rows(*C.Root,TEXT("rolls")))
		for (const auto& Pair : All->Values)
		{
			const auto* R = World::AsRow(Pair.Value);
			if (!R || Final(*R) || Overdue(*R,C.Now)) continue;
			FJsonObject Access;
			Access.SetNumberField(TEXT("generation"),Int(*R,TEXT("generation")));
			if (Authorized(C,*R,Access)) Mine.Add({FString(*Pair.Key),R});
		}
	Mine.Sort([](const auto& L, const auto& R){ return L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0; });
	constexpr int32 Most = 64;
	auto Map = MakeShared<FJsonObject>();
	for (int32 I=0; I<Mine.Num() && I<Most; ++I)
	{
		const auto& R = *Mine[I].Value;
		auto Row = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("status"),TEXT("revision"),TEXT("source"),TEXT("generation"),TEXT("shared"),TEXT("ends_at"),TEXT("choose")})
			if (R.HasField(K)) Row->SetField(K,R.TryGetField(K));
		if (Is(R,TEXT("open")))
		{
			auto Choices = MakeShared<FJsonObject>();
			for (const auto& V : Arr(R,TEXT("options")))
			{
				const auto& Option = *V->AsObject();
				auto Choice = MakeShared<FJsonObject>();
				for (const TCHAR* K : {TEXT("entry"),TEXT("count"),TEXT("quality"),TEXT("affixes")})
					if (Option.HasField(K)) Choice->SetField(K,Option.TryGetField(K));
				Choices->SetObjectField(Str(Option,TEXT("option")),Choice);
			}
			Row->SetObjectField(TEXT("options"),Choices);
			if (const auto Price = PublicPrice(R)) Row->SetObjectField(TEXT("reroll"),Price);
		}
		Map->SetObjectField(Mine[I].Key,Row);
	}
	C.Output->SetObjectField(TEXT("offers"),Map);
	C.Output->SetBoolField(TEXT("more"),Mine.Num() > Most);
	return true;
}

bool SettleHold(FESGContext& C, FLedger& Ledger, const FJsonObject& Option, bool bIssue, bool bChoice)
{
	if (const FString Own = Str(Option,TEXT("counter")); !Own.IsEmpty())
	{
		FCounter& Counter = Ledger.At(Own);
		const int64 Number = Int(Option,TEXT("hold"),1);
		const bool bHeld = Number > 0 && Counter.Reserved >= Number && Counter.Generation == Int(Option,TEXT("generation"),1);
		if (!bHeld && bIssue) return C.Fail(TEXT("lost_hold"));
		if (bHeld)
		{
			// The limit was checked when the option was reserved. A smaller one since then concerns new offers only.
			Counter.Reserved -= Number;
			if (bIssue) Counter.Issued += Number;
			Counter.Change();
		}
	}
	auto Release = [&](const FString& Key, int64 Generation, bool bGuarantee, bool bOpen)
	{
		FCounter& Pity = Ledger.At(Key);
		if (Pity.Generation != Generation) return;
		const bool bReset = bIssue && bChoice && (Pity.Misses || Pity.Due);
		if (!bOpen && !bGuarantee && !bReset) return;
		if (bOpen && Pity.Open > 0) --Pity.Open;
		if (bGuarantee && Pity.Pending > 0) --Pity.Pending;
		if (bReset) Pity.Misses = Pity.Due = 0;
		Pity.Change();
	};
	for (const auto& V : Arr(Option,TEXT("helps")))
	{
		const auto& Help = *V->AsObject();
		Release(Str(Help,TEXT("pity")),Int(Help,TEXT("generation"),1),Bool(Help,TEXT("guarantee")),true);
	}
	// What an award has used up when it was drawn. It was not paid, so all misses since the last real one count again.
	if (!bIssue)
		for (const auto& V : Arr(Option,TEXT("patience")))
		{
			const auto& Kept = *V->AsObject();
			FCounter& Pity = Ledger.At(Str(Kept,TEXT("pity")));
			if (Pity.Generation != Int(Kept,TEXT("generation"),1)) continue;
			Pity.Misses += Int(Kept,TEXT("misses"));
			if (Kept.HasField(TEXT("due"))) Pity.Due = Int(Kept,TEXT("due"));
			Pity.Change();
		}
	// An offer of an earlier release names one shared counter beside the option.
	if (const FString Old = Str(Option,TEXT("pity")); !Old.IsEmpty())
		Release(Old,Int(Option,TEXT("pity_generation"),1),Bool(Option,TEXT("guarantee")),Old != Str(Option,TEXT("counter")));
	return true;
}

bool CheckGuards(FESGContext& C, const FJsonObject& Option)
{
	for (const auto& Check : Arr(Option,TEXT("guards")))
	{
		FJsonObject Rule;
		Rule.SetField(TEXT("only_when"),Check);
		bool bPass;
		if (!Condition(C,Rule,bPass)) return false;
		if (!bPass) return C.Fail(TEXT("stale_build"));
	}
	return true;
}

void Slim(FJsonObject& R)
{
	if (Int(R,TEXT("choose")))
	{
		// A later release may rename the options by the order in which they were offered.
		FList Order;
		for (const auto& V : Arr(R,TEXT("options"))) Order.Add(Text(Str(*V->AsObject(),TEXT("option"))));
		if (Order.Num()) R.SetArrayField(TEXT("order"),Order);
	}
	for (const TCHAR* K : {TEXT("trace"),TEXT("options"),TEXT("table"),TEXT("catalog"),TEXT("inputs"),TEXT("reroll"),TEXT("remaining"),TEXT("history")}) R.RemoveField(K);
}

bool Finish(FESGContext& C, const FString& Key, const FJsonObject& A, EEnd End)
{
	const auto R = Hold(*C.Root,TEXT("rolls"),Key);
	if (!R) return C.Fail(TEXT("denied"));
	const bool bIssue = End == EEnd::Take || End == EEnd::Deliver, bChoice = Int(*R,TEXT("choose")) > 0;
	if (bIssue && R->HasField(TEXT("provider")) != (End == EEnd::Deliver)) return C.Fail(TEXT("dispatch_required"));
	const FString To = Str(A,TEXT("to"));
	if (A.HasField(TEXT("to")) && !Id(To)) return C.Fail(TEXT("bad_choice"));
	TSet<FString> Picked;
	if (bIssue)
	{
		if (!IdList(A,TEXT("picked"))) return C.Fail(TEXT("bad_choice"));
		for (const auto& V : Arr(A,TEXT("picked"))) Picked.Add(V->AsString());
		if (Picked.Num() != Int(*R,TEXT("choose"))) return C.Fail(TEXT("bad_choice"));
	}
	FList Work, Outcomes, Selected;
	FLedger Ledger(*C.Root);
	for (const auto& V : Arr(*R,TEXT("options")))
	{
		const auto& Option = *V->AsObject();
		const bool bTaken = bIssue && (!bChoice || Picked.Remove(Str(Option,TEXT("option"))) > 0);
		if (!SettleHold(C,Ledger,Option,bTaken,bChoice)) return false;
		if (!bTaken) continue;
		if (End == EEnd::Take)
		{
			if (!CheckGuards(C,Option)) return false;
			for (const auto& Step : Arr(Option,TEXT("actions")))
			{
				if (To.IsEmpty()) { Work.Add(Step); continue; }
				// The award stays the same. Only the container is a new one.
				auto Moved = Clone(*Step->AsObject());
				if (!EachStep(*Moved,[&](FJsonObject& Single)
				{
					if (Str(Single,TEXT("do")) != TEXT("item_give")) return true;
					Single.SetStringField(TEXT("to"),To);
					if (!C.bResolvedIntent) return true;
					// A player can only name a container that is open to them.
					FJsonObject Room;
					Room.SetStringField(TEXT("to"),To);
					Room.SetStringField(TEXT("item"),Str(Single,TEXT("item")));
					if (Single.HasField(TEXT("variant"))) Room.SetField(TEXT("variant"),Single.TryGetField(TEXT("variant")));
					return C.Run(TEXT("item_room"),Room);
				},false)) return false;
				Work.Add(MakeShared<FJsonValueObject>(Moved));
			}
		}
		if (bChoice) Selected.Add(Option.TryGetField(TEXT("option")));
		auto Outcome = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("option"),TEXT("entry"),TEXT("count"),TEXT("value"),TEXT("quality"),TEXT("affixes")})
			if (Option.HasField(K)) Outcome->SetField(K,Option.TryGetField(K));
		Outcomes.Add(MakeShared<FJsonValueObject>(Outcome));
	}
	if (!Picked.IsEmpty()) return C.Fail(TEXT("bad_choice"));
	Ledger.Save(C);
	{
		// Settled before the rewards run, so nothing that they cause can collect it again.
		auto& Row = Edit(C,TEXT("rolls"),Key);
		Row.SetStringField(TEXT("status"),End == EEnd::Expire ? TEXT("expired") : End == EEnd::Cancel ? TEXT("cancelled") : TEXT("paid"));
		Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
		Row.SetNumberField(TEXT("closed_at"),C.Now);
		Row.RemoveField(TEXT("dispatch"));
	}
	{
		const FAuthor Author(C);
		if (!Actions(C,Work)) return false;
	}
	if (!Find(*C.Root,TEXT("rolls"),Key)) return C.Fail(TEXT("stale_offer"));
	auto& Row = Edit(C,TEXT("rolls"),Key);
	Show(C,Row);
	const auto Shown = C.Output;
	FJsonObject Event;
	Event.SetStringField(TEXT("roll"),Key);
	Event.SetStringField(TEXT("owner"),bIssue && Bool(Row,TEXT("shared")) ? C.Issuer : Str(Row,TEXT("owner")));
	for (const TCHAR* K : {TEXT("source"),TEXT("generation")}) if (Row.HasField(K)) Event.SetField(K,Row.TryGetField(K));
	if (Row.HasField(TEXT("table_id"))) Event.SetStringField(TEXT("table"),Str(Row,TEXT("table_id")));
	Event.SetArrayField(TEXT("picked"),Selected);
	Event.SetArrayField(TEXT("outcomes"),Outcomes);
	Event.SetNumberField(TEXT("count"),Outcomes.Num());
	Event.SetStringField(TEXT("request"),C.Request);
	if (End == EEnd::Cancel) Event.SetStringField(TEXT("reason"),Str(A,TEXT("reason"),TEXT("cancelled")));
	auto Saved = Clone(Event);
	for (const TCHAR* K : {TEXT("source"),TEXT("generation"),TEXT("table"),TEXT("count")}) Saved->RemoveField(K);
	Saved->SetNumberField(TEXT("revision"),Int(Row,TEXT("revision")));
	Saved->SetNumberField(TEXT("at"),C.Now);
	Saved->SetNumberField(TEXT("catalog_version"),Int(Row,TEXT("catalog_version"),1));
	Saved->SetNumberField(TEXT("policy_version"),Int(Row,TEXT("policy_version"),1));
	if (!To.IsEmpty()) Saved->SetStringField(TEXT("to"),To);
	if (End == EEnd::Deliver)
	{
		Saved->SetStringField(TEXT("dispatch"),Str(A,TEXT("dispatch")));
		Saved->SetStringField(TEXT("confirmation"),Str(A,TEXT("confirmation")));
	}
	Row.SetObjectField(TEXT("receipt"),Saved);
	const FString Keep = Str(Row,TEXT("keep"));
	const bool bNamed = !Row.HasField(TEXT("source")) && !Row.HasField(TEXT("seed"));
	if (Keep == TEXT("none")) Edit(C,TEXT("rolls")).RemoveField(Key);
	else if (Keep != TEXT("all")) Slim(Row);
	if (Keep == TEXT("none") && bNamed) NextUse(C,Key,true);
	// How often somebody has opened a table outlasts the receipts. A roll that keeps nothing is not counted either.
	if (const FString Table = Str(Event,TEXT("table")); bIssue && !Table.IsEmpty() && Keep != TEXT("none"))
	{
		auto& Opened = Ensure(Edit(C,TEXT("opened")),Str(Event,TEXT("owner")));
		Opened.SetNumberField(Table,Int(Opened,Table) + 1);
	}
	C.Emit(End == EEnd::Expire ? TEXT("loot_expired") : End == EEnd::Cancel ? TEXT("loot_cancelled") : TEXT("loot_paid"),Event);
	C.Output = Shown;
	return true;
}

static bool RerollPrice(const FJsonObject& Price)
{
	return OptionalIntegers(Price,{TEXT("fee"),TEXT("grow")},0,MAX_int32) && OptionalIntegers(Price,{TEXT("limit")},1,16) &&
		OptionalIds(Price,{TEXT("currency")}) && OptionalFields(Price,EJson::Array,{TEXT("price")}) && Arr(Price,TEXT("price")).Num() <= 16 &&
		(Price.HasField(TEXT("fee")) || Price.HasField(TEXT("price"))) &&
		(Price.HasField(TEXT("currency")) || (!Int(Price,TEXT("fee")) && !Int(Price,TEXT("grow"))));
}

/** A mistake in the price would otherwise be found by the first player who pays it. */
static bool CheckPrice(FESGContext& C, const FList& Steps)
{
	const FString Reason = CheckSteps(C,Steps,C.Where,TEXT("reroll.price"),true);
	if (!Reason.IsEmpty()) return C.Fail(Reason);
	for (const auto& V : Steps) if (!EachStep(*V->AsObject(),[&](FJsonObject& Step){ return KnownAction(C,Step); })) return false;
	return true;
}

/** The host has ended this result and opened the chest again, so its name is free too. */
static bool Reopened(const FESGContext& C, const FJsonObject& R)
{
	const auto* S = Is(R,TEXT("cancelled")) && R.HasField(TEXT("source")) ? Find(*C.Root,TEXT("sources"),Str(R,TEXT("source"))) : nullptr;
	const auto* Slots = S ? Obj(*S,TEXT("rolls")) : nullptr;
	return S && Int(*S,TEXT("generation")) == Int(R,TEXT("generation")) && !(Slots && Slots->HasField(Bool(*S,TEXT("shared")) ? FString(TEXT("*")) : Str(R,TEXT("owner"))));
}

static bool RollOne(FESGContext& C, const FJsonObject& A)
{
	const FString Key = Str(A,TEXT("roll")), Owner = Str(A,TEXT("owner"),C.Issuer), Chest = Str(A,TEXT("source")), Keep = Str(A,TEXT("keep"),TEXT("receipt"));
	const bool bNamed = A.HasField(TEXT("table")), bSeeded = A.HasField(TEXT("seed"));
	const bool bWaits = Int(A,TEXT("choose")) > 0 || Bool(A,TEXT("defer"));
	if (Rehearsing(*C.Root)) return C.Fail(TEXT("recursive_reward"));
	if (A.HasField(TEXT("grant_variant")) && !HostOnly(C)) return false;
	if (!Id(Key) || !Id(Owner) || !OptionalIds(A,{TEXT("table"),TEXT("holder"),TEXT("owner"),TEXT("source"),TEXT("provider"),TEXT("keep")}) ||
		!OptionalIntegers(A,{TEXT("generation"),TEXT("access_revision")},1) || !OptionalIntegers(A,{TEXT("ends_at")},0) || !OptionalFields(A,EJson::Boolean,{TEXT("defer")}) || !RollSettings(A) ||
		(Keep != TEXT("all") && Keep != TEXT("receipt") && Keep != TEXT("none")) ||
		(A.HasField(TEXT("provider")) && (C.bResolvedIntent || Bool(A,TEXT("preflight")) || !bWaits))) return C.Fail(TEXT("bad_roll"));
	int64 Revision = 1;
	if (const auto* Prior = Find(*C.Root,TEXT("rolls"),Key))
	{
		if (!Authorized(C,*Prior,A) || (A.HasField(TEXT("source")) && Str(*Prior,TEXT("source")) != Chest)) return C.Fail(TEXT("denied"));
		if (Chest.IsEmpty() || !Reopened(C,*Prior)) return Repeated(C,*Prior,A);
		// A decision about the old offer cannot meet the new one.
		Revision = Int(*Prior,TEXT("revision")) + 1;
	}
	bool bShared = false;
	if (!Chest.IsEmpty())
	{
		const auto* S = Find(*C.Root,TEXT("sources"),Chest);
		if (!S || S->HasField(TEXT("closed_at")) || !HasText(*S,TEXT("players"),C.Issuer) || Int(A,TEXT("generation")) != Int(*S,TEXT("generation")) || Owner != C.Issuer ||
			(A.HasField(TEXT("access_revision")) && Int(A,TEXT("access_revision")) != Int(*S,TEXT("revision")))) return C.Fail(TEXT("denied"));
		bShared = Bool(*S,TEXT("shared"));
		const auto* Slots = Obj(*S,TEXT("rolls"));
		const FString Slot = bShared ? FString(TEXT("*")) : C.Issuer;
		if (Slots && Slots->HasField(Slot))
		{
			const FString Opened = Str(*Slots,Slot);
			const auto* Prior = Find(*C.Root,TEXT("rolls"),Opened);
			if (!Prior) return Consumed(C,Opened,Chest,Int(*S,TEXT("generation")));
			return Authorized(C,*Prior,A) ? Repeated(C,*Prior,A) : C.Fail(TEXT("denied"));
		}
	}
	// Immediate grants run as the issuer. A later claimant can instead be named
	// when opening a deferred drop or choice, subject to the source ACL above.
	if (Owner != C.Issuer && !bWaits) return C.Fail(TEXT("denied"));
	const auto* Catalog = Rows(*C.Root,TEXT("catalog"));
	const auto* Table = !bNamed ? &A : Catalog ? Obj(*Catalog,Str(A,TEXT("table"))) : nullptr;
	FString Reason;
	// A published table was checked when it was installed, one of an earlier release was not.
	if (Table && !(bNamed && Table->HasField(TEXT("links"))) && !ValidTable(*Table,!bNamed,Reason,&C.Where)) return C.Fail(Reason);
	if (Table && !bNamed && !CheckRewards(C,*Table,C.Where)) return false;
	if (!Table || Int(A,TEXT("ends_at"),MAX_int64) <= C.Now || !OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32) ||
		(!bSeeded && A.HasField(TEXT("stream_version")))) return C.Fail(TEXT("bad_roll"));
	const auto* Price = Obj(A,TEXT("reroll"));
	auto Frozen = MakeShared<FJsonObject>();
	if (A.HasField(TEXT("reroll")))
	{
		if (!Int(A,TEXT("choose")) || !Price || !RerollPrice(*Price)) return C.Fail(TEXT("invalid_reroll"));
		if (!CheckPrice(C,Arr(*Price,TEXT("price")))) return false;
		if (!Freeze(*Table,Catalog,*Frozen)) return C.Fail(TEXT("invalid_child"));
	}
	const FString Audience = bShared ? FString(TEXT("shared")) : Owner;
	// The host names a seed to repeat a roll. Otherwise nobody can know the result before. The content of a chest belongs
	// to its filling, so another name for the roll changes nothing.
	const int32 Start = bSeeded ? InitialSeed(A,Audience) : Chest.IsEmpty() ? FreshSeed(C,Key,Keep == TEXT("none"),Audience) :
		FreshSeed(C,Chest,false,TEXT("chest|") + LexToString(Int(A,TEXT("generation"))) + TEXT("|") + Audience);
	FLedger Ledger(*C.Root);
	FResolver Resolver(C,A,Ledger,Catalog);
	Resolver.bChecked = bNamed && Table->HasField(TEXT("links"));
	Resolver.Begin(Start);
	if (!Resolver.Run(*Table)) return false;

	auto R = MakeShared<FJsonObject>();
	R->SetStringField(TEXT("roll"),Key);
	R->SetStringField(TEXT("owner"),Owner);
	if (A.HasField(TEXT("grant_variant"))) R->SetField(TEXT("grant_variant"),A.TryGetField(TEXT("grant_variant")));
	R->SetStringField(TEXT("status"),TEXT("open"));
	R->SetNumberField(TEXT("revision"),Revision);
	R->SetNumberField(TEXT("choose"),Resolver.Choose);
	if (bNamed) R->SetStringField(TEXT("table_id"),Str(A,TEXT("table")));
	if (bSeeded) R->SetNumberField(TEXT("seed"),Int(A,TEXT("seed")));
	R->SetNumberField(TEXT("start_stream"),Start);
	R->SetNumberField(TEXT("stream"),Resolver.Stream.GetCurrentSeed());
	R->SetNumberField(TEXT("draws"),Resolver.Draws);
	for (const TCHAR* K : {TEXT("resolver_version"),TEXT("catalog_version"),TEXT("policy_version")}) R->SetNumberField(K,Int(A,K,1));
	R->SetNumberField(TEXT("stream_version"),bSeeded ? Int(A,TEXT("stream_version"),1) : 3);
	R->SetArrayField(TEXT("options"),Resolver.Options);
	R->SetArrayField(TEXT("trace"),Resolver.Trace);
	if (Keep != TEXT("receipt")) R->SetStringField(TEXT("keep"),Keep);
	if (A.HasField(TEXT("provider")) && !Resolver.Options.IsEmpty()) R->SetStringField(TEXT("provider"),Str(A,TEXT("provider")));
	if (!DeliveryShape(C,*R) || !Deliverable(C,*R)) return false;
	if (A.HasField(TEXT("ends_at"))) R->SetNumberField(TEXT("ends_at"),Int(A,TEXT("ends_at")));
	if (!Chest.IsEmpty())
	{
		auto& S = Edit(C,TEXT("sources"),Chest);
		R->SetStringField(TEXT("source"),Chest);
		R->SetNumberField(TEXT("generation"),Int(A,TEXT("generation")));
		R->SetBoolField(TEXT("shared"),bShared);
		R->SetArrayField(TEXT("roster"),Arr(S,TEXT("players")));
		R->SetNumberField(TEXT("access_revision"),Int(S,TEXT("revision")));
		Ensure(S,TEXT("rolls")).SetStringField(bShared ? FString(TEXT("*")) : C.Issuer,Key);
	}
	if (Price)
	{
		auto Inputs = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("choose"),TEXT("party"),TEXT("seed"),TEXT("fortune"),TEXT("amount_multiplier"),TEXT("level"),TEXT("exact_tier"),TEXT("resolver_version"),TEXT("stream_version"),
			TEXT("catalog_version"),TEXT("policy_version"),TEXT("offer_size"),TEXT("allow_fewer"),TEXT("takes_fewer"),TEXT("preflight"),TEXT("exclude_on"),TEXT("provider"),TEXT("scopes"),TEXT("keep"),TEXT("grant_variant")})
			if (A.HasField(K)) Inputs->SetField(K,A.TryGetField(K));
		if (bNamed && A.HasField(TEXT("most_value"))) Inputs->SetNumberField(TEXT("most_value"),Int(A,TEXT("most_value")));
		// Another player may ask for the next offer of a shared chest. It still counts for the one who opened it.
		Inputs->SetStringField(TEXT("holder"),Str(A,TEXT("holder"),C.Issuer));
		Inputs->SetStringField(TEXT("owner"),Owner);
		R->SetObjectField(TEXT("inputs"),Inputs);
		auto Pinned = MakeShared<FJsonObject>();
		for (const TCHAR* K : {TEXT("entries"),TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("most_value"),TEXT("quality_bias"),TEXT("qualities"),TEXT("by_level"),TEXT("fallback"),TEXT("exact_tier")})
			if (Table->HasField(K)) Pinned->SetField(K,Table->TryGetField(K));
		if (bNamed) Pinned->SetStringField(TEXT("table"),Str(A,TEXT("table")));
		R->SetObjectField(TEXT("table"),Clone(*Pinned));
		R->SetObjectField(TEXT("catalog"),Frozen);
		R->SetObjectField(TEXT("reroll"),Clone(*Price));
		R->SetNumberField(TEXT("remaining"),Int(*Price,TEXT("limit"),1));
	}
	Ledger.Save(C);
	Edit(C,TEXT("rolls")).SetObjectField(Key,R);
	if (Resolver.Choose || (Bool(A,TEXT("defer")) && !Resolver.Options.IsEmpty()))
	{
		Announce(C,TEXT("loot_opened"),*R);
		Show(C,*R);
		return true;
	}
	return Finish(C,Key,*MakeShared<FJsonObject>(),EEnd::Take);
}

static bool Reroll(FESGContext& C, const FString& Key)
{
	const auto R = Hold(*C.Root,TEXT("rolls"),Key);
	const auto* Price = Obj(*R,TEXT("reroll"));
	const auto* Inputs = Obj(*R,TEXT("inputs"));
	const auto* Table = Obj(*R,TEXT("table"));
	if (!Price || !Inputs || !Table || Int(*R,TEXT("remaining")) <= 0) return C.Fail(TEXT("no_rerolls"));
	const int64 Fee = Int(*Price,TEXT("fee")), Next = Int(*R,TEXT("revision")) + 1;
	if (Fee)
	{
		FJsonObject Debit;
		Debit.SetStringField(TEXT("key"),Str(*Price,TEXT("currency")));
		Debit.SetNumberField(TEXT("amount"),-Fee);
		if (!C.Run(TEXT("rule_change"),Debit)) return false;
	}
	{
		const FAuthor Author(C);
		if (!Actions(C,Arr(*Price,TEXT("price")))) return false;
	}
	// The price may have run anything, also what ends this offer.
	if (const auto* Still = Find(*C.Root,TEXT("rolls"),Key); !Still || Int(*Still,TEXT("revision")) != Next-1) return C.Fail(TEXT("stale_offer"));
	FLedger Ledger(*C.Root);
	for (const auto& V : Arr(*R,TEXT("options"))) if (!SettleHold(C,Ledger,*V->AsObject(),false,true)) return false;
	int32 Start;
	if (Inputs->HasField(TEXT("seed")))
	{
		const FString Prefix = Int(*Inputs,TEXT("stream_version"),1) == 1 ? FString(TEXT("loot_reroll_v1|")) : FString(TEXT("loot_reroll_v2|"));
		Start = int32(World::Draw(Prefix + Key + TEXT("|") + LexToString(Int(*Inputs,TEXT("seed"))) + TEXT("|") + LexToString(Next),MAX_uint32));
	}
	else Start = FreshSeed(C,Key,Str(*R,TEXT("keep")) == TEXT("none"),TEXT("reroll|") + LexToString(Next));
	FResolver Resolver(C,*Inputs,Ledger,Obj(*R,TEXT("catalog")));
	Resolver.bFenced = false;
	Resolver.Begin(Start);
	if (!Resolver.Run(*Table)) return false;
	// Nobody pays for an offer without anything in it.
	if (!Resolver.Choose) return C.Fail(TEXT("short_offer"));
	Ledger.Save(C);
	auto Earlier = MakeShared<FJsonObject>();
	for (const TCHAR* K : {TEXT("start_stream"),TEXT("stream"),TEXT("draws")}) Earlier->SetField(K,R->TryGetField(K));
	Earlier->SetArrayField(TEXT("options"),PublicOptions(*R));
	auto& Row = Edit(C,TEXT("rolls"),Key);
	Ensure(Row,TEXT("history")).SetObjectField(LexToString(Next-1),Earlier);
	Row.SetNumberField(TEXT("remaining"),Int(Row,TEXT("remaining"))-1);
	Row.SetNumberField(TEXT("revision"),Next);
	Row.SetNumberField(TEXT("start_stream"),Start);
	Row.SetNumberField(TEXT("stream"),Resolver.Stream.GetCurrentSeed());
	Row.SetNumberField(TEXT("draws"),Resolver.Draws);
	Row.SetNumberField(TEXT("choose"),Resolver.Choose);
	Row.SetArrayField(TEXT("options"),Resolver.Options);
	Row.SetArrayField(TEXT("trace"),Resolver.Trace);
	if (const int64 Grow = Int(*Price,TEXT("grow"))) Ensure(Row,TEXT("reroll")).SetNumberField(TEXT("fee"),FMath::Min<int64>(Fee+Grow,MAX_int32));
	if (!DeliveryShape(C,Row) || !Deliverable(C,Row)) return false;
	Announce(C,TEXT("loot_rerolled"),Row);
	Show(C,Row);
	return true;
}

static bool Close(FESGContext& C, const FJsonObject& A)
{
	const FString Key = Str(A,TEXT("roll"));
	const auto* R = Find(*C.Root,TEXT("rolls"),Key);
	const bool bExpire = C.Operation == TEXT("loot_expire");
	// The recipient of an expired offer can clear it away after losing the access to its chest.
	const bool bOwn = R && bExpire && Str(*R,TEXT("owner")) == C.Issuer && (!A.HasField(TEXT("generation")) || Int(A,TEXT("generation")) == Int(*R,TEXT("generation")));
	if (!R || (!bOwn && !Authorized(C,*R,A))) return C.Fail(TEXT("denied"));
	if (Int(*R,TEXT("revision")) != Int(A,TEXT("revision")) || !(Is(*R,TEXT("open")) || (bExpire && Is(*R,TEXT("quarantined"))))) return C.Fail(TEXT("stale_offer"));
	if (bExpire != Overdue(*R,C.Now)) return C.Fail(bExpire ? TEXT("still_open") : TEXT("expired"));
	if (C.Operation == TEXT("loot_reroll")) return Reroll(C,Key);
	if (!bExpire && (C.Operation == TEXT("loot_choose")) != (Int(*R,TEXT("choose")) > 0)) return C.Fail(TEXT("bad_choice"));
	return Finish(C,Key,A,bExpire ? EEnd::Expire : EEnd::Take);
}

// The host ends an offer that nobody will settle: the player is gone, the reward cannot be delivered any more.
bool Cancel(FESGContext& C, const FJsonObject& A)
{
	const FString Key = Str(A,TEXT("roll"));
	const auto R = Hold(*C.Root,TEXT("rolls"),Key);
	if (!HostOnly(C)) return false;
	if (!R) return C.Fail(TEXT("denied"));
	if (!OptionalIds(A,{TEXT("reason")}) || !OptionalFields(A,EJson::Boolean,{TEXT("reopen")})) return C.Fail(TEXT("bad_choice"));
	if ((A.HasField(TEXT("revision")) && Int(A,TEXT("revision")) != Int(*R,TEXT("revision"))) ||
		(A.HasField(TEXT("generation")) && Int(A,TEXT("generation")) != Int(*R,TEXT("generation")))) return C.Fail(TEXT("stale_offer"));
	if (Is(*R,TEXT("delivering"))) return C.Fail(TEXT("delivery_pending"));
	if (Final(*R)) return C.Fail(TEXT("stale_offer"));
	if (!Finish(C,Key,A,EEnd::Cancel)) return false;
	const FString Chest = Str(*R,TEXT("source"));
	const auto* S = Bool(A,TEXT("reopen")) ? Find(*C.Root,TEXT("sources"),Chest) : nullptr;
	if (!S || Int(*S,TEXT("generation")) != Int(*R,TEXT("generation"))) return true;
	const FString Slot = Bool(*S,TEXT("shared")) ? FString(TEXT("*")) : Str(*R,TEXT("owner"));
	const auto* Slots = Obj(*S,TEXT("rolls"));
	if (Slots && Str(*Slots,Slot) == Key) Ensure(Edit(C,TEXT("sources"),Chest),TEXT("rolls")).RemoveField(Slot);
	return true;
}

/** What another feature answers to the author of a table, or null. */
static TSharedPtr<FJsonObject> Told(FESGContext& C, const TCHAR* Question, const FJsonObject& Args)
{
	const FAuthor Author(C);
	const auto Kept = C.Output;
	TSharedPtr<FJsonObject> Answer;
	FString Refusal;
	C.Attempt([&]
	{
		if (!C.Run(Question,Args)) return false;
		Answer = C.Output;
		return true;
	},Refusal);
	C.Output = Kept;
	return Answer;
}

TSharedPtr<FJsonObject> WithLuck(FESGContext& C, const FJsonObject& A)
{
	const auto* Table = Id(Str(A,TEXT("table"))) ? Find(*C.Root,TEXT("catalog"),Str(A,TEXT("table"))) : nullptr;
	const FString Owner = Str(A,TEXT("owner"),C.Issuer), Luck = Table && !A.HasField(TEXT("fortune")) ? Str(*Table,TEXT("fortune_by")) : FString(),
		Group = Table && !A.HasField(TEXT("party")) ? Str(*Table,TEXT("party_by")) : FString();
	TSharedPtr<FJsonObject> Own;
	if (!Luck.IsEmpty())
	{
		FJsonObject Asked;
		Asked.SetStringField(TEXT("owner"),Owner);
		Asked.SetStringField(TEXT("attribute"),Luck);
		Asked.SetNumberField(TEXT("unheld"),0);
		const auto Answer = Told(C,TEXT("attribute_amount"),Asked);
		const double Fortune = Answer ? Num(*Answer,TEXT("amount")) : 0;
		if (Fortune > 0 && FMath::IsFinite(Fortune)) { Own = Clone(A); Own->SetNumberField(TEXT("fortune"),Fortune); }
	}
	if (!Group.IsEmpty())
	{
		// Somebody who plays alone is a party of one.
		FJsonObject Asked;
		Asked.SetStringField(TEXT("group"),Group);
		Asked.SetStringField(TEXT("member"),Owner);
		const auto Answer = Told(C,TEXT("rule_group"),Asked);
		const int64 Many = Answer && Bool(*Answer,TEXT("value")) ? Int(*Answer,TEXT("count")) : 0;
		if (Many > 1) { if (!Own) Own = Clone(A); Own->SetNumberField(TEXT("party"),FMath::Min<int64>(Many,10000)); }
	}
	return Own;
}

static bool Roll(FESGContext& C, const FJsonObject& Given)
{
	auto Own = WithLuck(C,Given);
	// A table can say itself how many of its results a player takes.
	if (Given.HasField(TEXT("table")) && !Given.HasField(TEXT("choose")))
		if (const auto* Table = Find(*C.Root,TEXT("catalog"),Str(Given,TEXT("table"))); Table && Int(*Table,TEXT("choose")) > 0)
		{
			if (!Own) Own = Clone(Given);
			Own->SetField(TEXT("choose"),Table->TryGetField(TEXT("choose")));
			for (const TCHAR* K : {TEXT("allow_fewer"),TEXT("takes_fewer")}) if (!Given.HasField(K)) Own->SetBoolField(K,true);
			return RollOne(C,*Own);
		}
	const FJsonObject& A = Own ? *Own : Given;
	// The host opens a table for somebody else as if that player had opened it.
	const FString Owner = Str(A,TEXT("owner"),C.Issuer);
	if (Owner == C.Issuer || C.bResolvedIntent || A.HasField(TEXT("source")) || Bool(A,TEXT("defer")) || Int(A,TEXT("choose")) > 0) return RollOne(C,A);
	TGuardValue<FString> Who(C.Issuer,Owner);
	return RollOne(C,A);
}

/** How often somebody has opened a table and got its results. */
static bool Opened(FESGContext& C, const FJsonObject& A)
{
	const FString Owner = Str(A,TEXT("owner"),C.Issuer);
	if ((C.bResolvedIntent || C.VisibleQuestions) && Owner != C.Issuer) return C.Fail(TEXT("denied"));
	const auto* Row = Find(*C.Root,TEXT("opened"),Owner);
	C.Output->SetNumberField(TEXT("value"),Row ? Int(*Row,Str(A,TEXT("table"))) : 0);
	return true;
}
}

void RegisterESGLoot()
{
	using namespace ESGLoot;
	FESGContext::Register(TEXT("loot"), TEXT("loot_source"), &ESGLoot::Source, TEXT("host source:id players:ids shared:bool? restock_every:int? > source:id generation:int revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_access"), &ESGLoot::Source, TEXT("host source:id players:ids generation:int revision:int > source:id generation:int revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_restock"), &ESGLoot::Source, TEXT("host source:id generation:int revision:int players:ids? shared:bool? restock_every:int? cancel:bool? > source:id generation:int revision:int more:bool?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_close_source"), &ESGLoot::CloseSource, TEXT("host source:id generation:int? revision:int? > source:id generation:int revision:int more:bool?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_rename"), &ESGLoot::Rename, TEXT("host kind:table|entry|group from:id to:id table:id? > kind:id from:id to:id table:id? count:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_reset"), &ESGLoot::Reset, TEXT("host group:id scope:id? table:id? generation:int revision:int > scope:id group:id table:id? generation:int revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_forget"), &ESGLoot::Forget, TEXT("host scope:id table:id? limit:count? > scope:id count:int kept:int more:bool"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_view"), &ESGLoot::View, TEXT("live view roll:id? source:id? generation:int? access_revision:int? > status:id roll:id? options:array? revision:int? choose:int? table:id? source:id? generation:int? shared:bool? ends_at:int? external:bool? compacted:bool? reroll:object? remaining:int?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_offers"), &ESGLoot::Offers, TEXT("live view > offers:object more:bool"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_receipt"), &ESGLoot::Receipt, TEXT("ask view roll:id generation:int? access_revision:int? > value:bool roll:id status:id revision:int at:int? picked:array? outcomes:array? to:id? table:id? source:id? generation:int? shared:bool? ends_at:int? choose:int? external:bool? compacted:bool?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_pending"), &ESGLoot::Pending, TEXT("live view source:id? after:id? limit:count? > count:int rolls:array next:id?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_upgrade"), &ESGLoot::Upgrade, TEXT("host roll:id owner:id revision:int from_catalog:int catalog_version:int generation:int? option_ids:array? quarantine:bool? event_seq:int? > roll:id status:id revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_compact"), &ESGLoot::Compact, TEXT("host roll:id revision:int generation:int? > roll:id status:id revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_dispatch"), &ESGLoot::Dispatch, TEXT("host roll:id revision:int provider:id dispatch:id generation:int? access_revision:int? picked:ids? > roll:id status:id revision:int dispatch:id"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_reconcile"), &ESGLoot::Reconcile, TEXT("host roll:id revision:int provider:id dispatch:id generation:int? confirmation:id? not_applied:bool? > roll:id status:id revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_outbox"), &ESGLoot::Outbox, TEXT("host provider:id dispatch:id? after:id? limit:count? > dispatch:id? provider:id? owner:id? roll:id? status:id? payload:array? picked:array? count:int? dispatches:array? next:id?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_define"), &ESGLoot::Define, TEXT("host table:id entries:array gate:number? multiplier:number? picks:int? max_picks:int? most_value:int? quality_bias:number? qualities:object? by_level:object? fallback:id? exact_tier:bool? title:text? choose:int? fortune_by:id? party_by:id? > table:id"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_publish"), &ESGLoot::Publish, TEXT("host tables:object? remove:ids? replace:bool? > count:int removed:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_check"), &ESGLoot::CheckTables, TEXT("host tables:object? remove:ids? replace:bool? table:id? exact_tier:bool? > value:bool count:int problems:array"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_retire_table"), &ESGLoot::RetireTable, TEXT("host table:id > table:id"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_roll"), &ESGLoot::Roll, TEXT("roll:id table:id? entries:array? seed:int? choose:int? offer_size:int? allow_fewer:bool? takes_fewer:bool? preflight:bool? exclude_on:ids? grant_variant:id? defer:bool? ends_at:int? owner:id? holder:id? scopes:object? source:id? generation:int? access_revision:int? provider:id? reroll:object? keep:receipt|all|none? level:int? exact_tier:bool? party:int? fortune:number? amount_multiplier:number? gate:number? multiplier:number? picks:int? max_picks:int? most_value:int? quality_bias:number? qualities:object? by_level:object? fallback:id? resolver_version:int? stream_version:int? catalog_version:int? policy_version:int? > roll:id status:id duplicate:bool? options:array? revision:int? choose:int? table:id? source:id? generation:int? shared:bool? ends_at:int? external:bool? compacted:bool? reroll:object? remaining:int? draws:int? stream:int? start_stream:int? seed:int? trace:array? resolver_version:int? stream_version:int? catalog_version:int? policy_version:int?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_open"), &ESGLoot::Roll, TEXT("roll:id table:id? entries:array? seed:int? choose:int? offer_size:int? allow_fewer:bool? takes_fewer:bool? preflight:bool? exclude_on:ids? grant_variant:id? defer:bool? ends_at:int? owner:id? holder:id? scopes:object? source:id? generation:int? access_revision:int? provider:id? reroll:object? keep:receipt|all|none? level:int? exact_tier:bool? party:int? fortune:number? amount_multiplier:number? gate:number? multiplier:number? picks:int? max_picks:int? most_value:int? quality_bias:number? qualities:object? by_level:object? fallback:id? resolver_version:int? stream_version:int? catalog_version:int? policy_version:int? > roll:id status:id duplicate:bool? options:array? revision:int? choose:int? table:id? source:id? generation:int? shared:bool? ends_at:int? external:bool? compacted:bool? reroll:object? remaining:int? draws:int? stream:int? start_stream:int? seed:int? trace:array? resolver_version:int? stream_version:int? catalog_version:int? policy_version:int?"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_take"), &ESGLoot::Close, TEXT("roll:id revision:int generation:int? access_revision:int? picked:ids? to:id? > roll:id status:id options:array? revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_reroll"), &ESGLoot::Close, TEXT("roll:id revision:int generation:int? access_revision:int? > roll:id status:id options:array? revision:int remaining:int reroll:object"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_choose"), &ESGLoot::Close, TEXT("roll:id revision:int picked:ids generation:int? access_revision:int? to:id? > roll:id status:id options:array? revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_expire"), &ESGLoot::Close, TEXT("roll:id revision:int generation:int? access_revision:int? > roll:id status:id options:array? revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_cancel"), &ESGLoot::Cancel, TEXT("host roll:id revision:int? generation:int? reason:id? reopen:bool? > roll:id status:id options:array? revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_wake"), &ESGLoot::Wake, TEXT("host limit:count? > count:int stuck:int more:bool next:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_openings"), &ESGLoot::Opened, TEXT("ask table:id owner:id? > value:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_times"), &ESGLoot::Times, TEXT("ask group:id scope:id? table:id? > value:int misses:int issued:int reserved:int pending:int generation:int revision:int"));
	FESGContext::Register(TEXT("loot"), TEXT("loot_forecast"), &ESGLoot::Forecast, TEXT("entry:id? table:id? entries:array? trials:count? seed:int? offset:int? carry:bool? replay:int? runs:count? sequence:array? pay:bool? fresh:bool? rerolls:int? prefer:ids? pick:first|random|value? roll:id? holder:id? owner:id? scopes:object? choose:int? offer_size:int? allow_fewer:bool? takes_fewer:bool? preflight:bool? exclude_on:ids? grant_variant:id? provider:id? level:int? exact_tier:bool? party:int? fortune:number? amount_multiplier:number? gate:number? multiplier:number? picks:int? max_picks:int? most_value:int? quality_bias:number? qualities:object? by_level:object? fallback:id? resolver_version:int? stream_version:int? catalog_version:int? policy_version:int? > chance:number? low:number? high:number? rare:bool? mean:number? mean_low:number? mean_high:number? mean_value:number? hits:int? trials:int? empty_rate:number? gate_rate:number? chance_open:number? grades:object? odds:object? refused:int? reasons:object? seed:int? offset:int? stream_version:int? runs:int? without:int? first:number? first_half:int? first_most:int? blocked:int? rerolls:int? options:array? trace:array? draws:int? start_stream:int? stream:int? reason:id?"));
}
