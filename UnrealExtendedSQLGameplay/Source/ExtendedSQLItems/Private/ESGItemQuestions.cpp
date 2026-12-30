// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemWork.h"

// Questions and views. They only read. A question of a condition answers one value, a view answers all that
// one player may see and nothing about what it left out.
namespace ESGItems
{
/** Somebody other than the host asks. */

/** Remove what the definition shows to nobody, or only to the holder. */
static bool Visible(const FJsonObject& D, const FString& Field, bool bHolder)
{
	const auto* Fields = FieldsOf(D);
	const auto* F = Fields ? Obj(*Fields,Field) : nullptr;
	const FString Audience = F ? Str(*F,TEXT("visible"),TEXT("holder")) : FString(TEXT("holder"));
	return Audience == TEXT("all") || (bHolder && Audience == TEXT("holder"));
}
static void HideState(const FJsonObject& D, FJsonObject& Row, bool bHolder)
{
	auto Hide = [&](FJsonObject& Holder)
	{
		const auto* State = Obj(Holder,TEXT("state"));
		if (!State) return;
		auto Shown = MakeShared<FJsonObject>();
		for (const auto& Pair : State->Values) if (Visible(D,FString(*Pair.Key),bHolder)) Shown->SetField(FString(*Pair.Key),Pair.Value);
		if (Shown->Values.IsEmpty()) Holder.RemoveField(TEXT("state"));
		else Holder.SetObjectField(TEXT("state"),Shown);
	};
	Hide(Row);
	// Single units can have values of their own.
	FList Lots;
	for (const auto& V : Arr(Row,TEXT("lots")))
	{
		auto Lot = MakeShared<FJsonObject>(*V->AsObject());
		Hide(*Lot);
		Lot->RemoveField(TEXT("mark"));
		Lots.Add(Value(Lot));
	}
	if (Lots.Num()) Row.SetArrayField(TEXT("lots"),Lots);
}

static const FJsonObject* Lease(FESGContext& C, const FJsonObject& Root);

/** The question of a player tells nothing that only the host or somebody else knows: no hidden field, and no stack that
 * this player cannot look at. */
static bool Discreet(FStore& S, const FJsonObject& A)
{
	auto& C = S.C;
	if (!ForPlayer(C)) return true;
	auto Fine = [&](const FJsonObject& Line)
	{
		if (Line.HasField(TEXT("like")))
		{
			const auto* Sample = S.Stack(Str(Line,TEXT("like")));
			const FString Root = Sample ? S.Root(Str(*Sample,TEXT("container"))) : FString();
			if (Root.IsEmpty() || (S.Player(Root) != C.Issuer && !Lease(C,*S.Bag(Root)))) return C.Fail(TEXT("access_denied"));
		}
		for (const auto* K : {TEXT("traits"),TEXT("state")})
			if (const auto* Asked = Obj(Line,K))
				for (const auto& D : S.Rows(TEXT("catalog")).Values)
				{
					const auto* Fields = FieldsOf(*D.Value->AsObject());
					if (!Fields || (Line.HasField(TEXT("item")) && Str(Line,TEXT("item")) != FString(*D.Key))) continue;
					for (const auto& Pair : Asked->Values)
						if (const auto* F = Obj(*Fields,FString(*Pair.Key)); F && Str(*F,TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
				}
		return true;
	};
	if (!Fine(A)) return false;
	for (const auto& V : Arr(A,TEXT("price"))) if (V->Type == EJson::Object && !Fine(*V->AsObject())) return false;
	return true;
}

bool Quote(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	if (!Discreet(S,A)) return false;
	TArray<FPayment> Payments;
	FList Shortage;
	if (!S.Allocate(A,Payments,Bool(A,TEXT("explain")) ? &Shortage : nullptr)) return false;
	C.Output->SetArrayField(TEXT("selection"),S.Selection(Payments));
	if (Shortage.Num()) C.Output->SetArrayField(TEXT("missing"),Shortage);
	C.Output->SetBoolField(TEXT("value"),Shortage.IsEmpty());
	return true;
}

bool Compare(FESGContext& C, const FJsonObject& A)
{
	static const TSet<FString> Policies = Words(TEXT("stack restock price recipe pin"));
	FStore S(C);
	const auto Policy = Str(A,TEXT("policy"),TEXT("stack"));
	if (!OptionalIds(A,{TEXT("policy")}) || !Policies.Contains(Policy) || Int(A,TEXT("version"),A.HasField(TEXT("version")) ? 0 : 1) != 1) return C.Fail(TEXT("invalid_policy"));
	const auto* Left = S.Stack(Str(A,TEXT("left")));
	const auto* Right = S.Stack(Str(A,TEXT("right")));
	if (!Left || !Right) return C.Fail(TEXT("missing"));
	for (const auto* Side : {Left,Right}) if (!S.Access(Str(*Side,TEXT("container")),A,true)) return false;
	bool Eligible;
	const auto& D = S.DefinitionOf(*Left);
	auto Field = Difference(D,*Left,*Right,Policy,Eligible);
	if (Policy == TEXT("stack") && Field.IsEmpty())
	{
		if (Left->HasField(TEXT("spawn")) || Right->HasField(TEXT("spawn"))) Field = TEXT("spawn");
		else if (Int(D,TEXT("max_stack"),1) <= 1) Field = TEXT("max_stack");
		else if (Left->HasField(TEXT("inner")) || Right->HasField(TEXT("inner"))) Field = TEXT("inner");
		else if (Bool(*Left,TEXT("locked")) || Bool(*Right,TEXT("locked"))) Field = TEXT("locked");
		else if (!S.Free(*Left) || !S.Free(*Right)) Field = TEXT("not_free");
	}
	C.Output->SetStringField(TEXT("policy"),Policy);
	C.Output->SetNumberField(TEXT("version"),1);
	C.Output->SetBoolField(TEXT("eligible"),Eligible);
	C.Output->SetBoolField(TEXT("value"),Eligible && Field.IsEmpty());
	// A player learns that two things differ, but not that a hidden field makes the difference.
	if (!Field.IsEmpty() && (!ForPlayer(C) || Visible(D,Field,true))) C.Output->SetStringField(TEXT("difference"),Field);
	return true;
}

bool Count(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	if (A.HasField(TEXT("from")) && !S.Bag(Str(A,TEXT("from")))) return C.Fail(TEXT("not_known"));
	TArray<FString> Roots;
	if (!Selector(C,A,false,false)) return C.Fail(TEXT("bad_price"));
	if (!Discreet(S,A)) return false;
	if (!S.RootsFor(A,Roots)) return false;
	int64 Total = 0, Available = 0, Reserved = 0, Locked = 0, Weight = 0;
	// The first to spoil. Deadlines of different clocks cannot be compared, those of the world clock come first.
	struct FFirst { FString Clock, Key; int64 At = Never; } First, Ready;
	TSet<FString> Seen;
	const FString Item = Str(A,TEXT("item"));
	const bool bItem = A.HasField(TEXT("item"));
	for (const auto& Root : Roots)
		S.Each(Root,[&](const FString& Key, const FEntry& E, const FString& Container)
		{
			if (Seen.Contains(Key)) return;
			Seen.Add(Key);
			Weight += E.Weight;
			if (bItem && E.Item != Item) return;
			const auto& Row = *S.Stack(Key);
			if (!S.Matches(A,Key,Row) || (A.HasField(TEXT("purpose")) && !S.Allows(Row,Str(A,TEXT("purpose"))))) return;
			Total += E.Count;
			const bool bFree = S.Free(Row), bHeld = E.bHeld || S.Held(Container);
			// Two deadlines can be equal. The name decides then, so everybody waits for the same stack.
			auto Sooner = [&](FFirst& Known)
			{
				if (E.Expires == Never) return;
				const FString Clock = Str(S.DefinitionOf(Row),TEXT("clock"));
				const bool bFirst = Known.Key.IsEmpty() || (Clock != Known.Clock ? Clock < Known.Clock : E.Expires != Known.At ? E.Expires < Known.At : Key < Known.Key);
				if (bFirst) Known = FFirst{Clock,Key,E.Expires};
			};
			Sooner(First);
			if (E.Inner.IsEmpty() && S.Free(Row,true)) Sooner(Ready);
			if (bHeld) Reserved += E.Count;
			if (!bFree || S.Carries(E)) return;
			(E.bLocked ? Locked : Available) += S.Usable(Row);
		});
	C.Output->SetNumberField(TEXT("count"),Total);
	C.Output->SetNumberField(TEXT("available"),Available);
	C.Output->SetNumberField(TEXT("reserved"),Reserved);
	C.Output->SetNumberField(TEXT("locked"),Locked);
	// Expose the next deadline and a separately actionable alarm so a held perishable does not suppress later
	// wakeups. A host without the gameplay alarm can schedule the latter.
	auto Alarm = [&](const TCHAR* Field, const FFirst& Known)
	{
		if (Known.Key.IsEmpty()) return;
		const auto& Row = *S.Stack(Known.Key);
		auto Next = MakeShared<FJsonObject>();
		Next->SetStringField(TEXT("stack"),Known.Key);
		if (!Known.Clock.IsEmpty()) Next->SetStringField(TEXT("clock"),Known.Clock);
		for (const auto* K : {TEXT("expires"),TEXT("birth"),TEXT("custody"),TEXT("spawn")}) if (Row.HasField(K)) Next->SetField(K,Row.TryGetField(K));
		C.Output->SetObjectField(Field,Next);
	};
	Alarm(TEXT("next_expiry"),First);
	Alarm(TEXT("next_unheld_expiry"),Ready);
	const double Heavy = double(Weight) / Grain;
	C.Output->SetNumberField(TEXT("weight"),Heavy);
	if (C.Operation == TEXT("item_weight")) C.Output->SetNumberField(TEXT("value"),Heavy);
	if (C.Operation == TEXT("item_tagged")) C.Output->SetBoolField(TEXT("value"),Total > 0);
	return true;
}

/** Units of one kind that one container could take. False with needs_plan when only a preview can tell. */
static bool RoomIn(FStore& S, const FJsonObject& A, const FString& Name, int64& Units)
{
	auto& C = S.C;
	const auto Item = Str(A,TEXT("item"));
	const auto* B = S.Bag(Name);
	const auto* D = S.Definition(Item);
	if (!B || !D) return C.Fail(TEXT("not_known"));
	if (!S.Access(Name,A,true)) return false;
	if (Bool(*D,TEXT("retired"))) return C.Fail(TEXT("retired_item"));
	const FRules R = S.Rules(*B);
	if (Int(*D,TEXT("width"),1) != 1 || Int(*D,TEXT("height"),1) != 1 || R.HasNames()) return C.Fail(TEXT("needs_plan"));
	if (!OptionalIds(A,{TEXT("bound"),TEXT("variant"),TEXT("provenance")}) || !OptionalFields(A,EJson::Object,{TEXT("state")}) ||
		!OptionalFields(A,EJson::Number,{TEXT("quality")}) || !ValidShape(A)) return C.Fail(TEXT("bad_grant"));
	// Build the stack that a grant would bring, without placing it.
	auto Example = MakeShared<FJsonObject>();
	for (const auto* K : {TEXT("item"),TEXT("bound"),TEXT("variant"),TEXT("provenance"),TEXT("cost_shape")}) if (A.HasField(K)) Example->SetField(K,A.TryGetField(K));
	if (const auto* State = Obj(A,TEXT("state"))) Example->SetObjectField(TEXT("state"),Clone(*State));
	if (A.HasField(TEXT("quality"))) Example->SetNumberField(TEXT("quality"),Num(A,TEXT("quality")));
	if (D->HasField(TEXT("lasts"))) Example->SetNumberField(TEXT("expires"),Deadline(*D,S.Time(*D)));
	if (!ValidState(C,*D,*Example) || !S.BindOnArrival(*Example,*D,Name)) return false;
	Units = 0;
	if (!FStore::Accepts(R.Accepts,*D) || S.Held(Name)) return true;
	const int64 Limit = FMath::Min(Int(*D,TEXT("max_stack"),1),R.StackLimit);
	int64 Places = R.Places;
	for (const auto& Pair : S.In(Name).Stacks)
	{
		const auto& E = Pair.Value;
		if (!E.bSlotless && E.Slot >= 0) Places -= R.Columns ? E.Width * E.Height : 1;
		if (!R.bJoins || E.Item != Item || E.Count >= Limit || E.bHeld || E.bLocked || !E.Inner.IsEmpty() || S.Spoiled(E)) continue;
		bool bEligible;
		if (Difference(*D,*S.Stack(Pair.Key),*Example,TEXT("stack"),bEligible).IsEmpty()) Units += Limit - E.Count;
	}
	Units = Bool(*D,TEXT("slotless")) ? int64(MaxUnits) : FMath::Min<int64>(MaxUnits,Units + Places * Limit);
	if (const int64 Unit = Scaled(FMath::Clamp(Num(*D,TEXT("weight")),0.,MaxWeight)); Unit > 0)
	{
		// The bags around this one carry it too.
		TArray<FString> Chain;
		TMap<FString,int64> Cache;
		S.Path(Name,Chain);
		for (const auto& Around : Chain)
		{
			const int64 Most = S.Rules(*S.Bag(Around)).Weight;
			int64 Held = 0;
			if (Most == Never || !S.Weigh(Around,Cache,Held)) continue;
			Units = FMath::Min(Units,FMath::Max<int64>(0,(Most - Held) / Unit));
		}
	}
	return true;
}

/** Units that a container takes, found by giving them on trial. Large items and places with a name need that. */
static int64 TriedRoom(FESGContext& C, const FJsonObject& A, const FString& Place)
{
	auto Fits = [&](int64 Units)
	{
		auto One = Clone(A);
		for (const auto* K : {TEXT("or_to"),TEXT("owner"),TEXT("roles")}) One->RemoveField(K);
		One->SetStringField(TEXT("to"),Place);
		One->SetNumberField(TEXT("count"),Units);
		FString Refusal;
		return C.Attempt([&] { return FStore(C).Give(*One,C.Now) && C.Fail(TEXT("tried")); },Refusal) || Refusal == TEXT("tried");
	};
	int64 Low = 0, High = 1;
	while (High <= 64 && Fits(High)) { Low = High; High *= 2; }
	while (High - Low > 1) { const int64 Middle = (Low + High) / 2; (Fits(Middle) ? Low : High) = Middle; }
	return Low;
}

/** What somebody could be given. A grant goes into one container as a whole, so the best one counts. */
static bool RoomOf(FESGContext& C, const FJsonObject& A)
{
	const FString Who = Str(A,TEXT("owner"),C.Issuer);
	if (ForPlayer(C) && Who != C.Issuer) return C.Fail(TEXT("access_denied"));
	int64 Most = 0;
	for (const auto& Place : FStore(C).PlacesOf(Who,A))
	{
		FString Refusal;
		int64 Units = 0;
		if (!C.Attempt([&] { FStore S(C); return RoomIn(S,A,Place,Units); },Refusal))
		{
			if (Refusal != TEXT("needs_plan")) return C.Fail(Refusal);
			Units = TriedRoom(C,A,Place);
		}
		if (Units > Most) { Most = Units; C.Output->SetStringField(TEXT("container"),Place); }
	}
	C.Output->SetNumberField(TEXT("count"),Most);
	C.Output->SetBoolField(TEXT("upper_bound"),true);
	return true;
}

bool Room(FESGContext& C, const FJsonObject& A)
{
	if (!A.HasField(TEXT("to"))) return RoomOf(C,A);
	TArray<FString> Places{Str(A,TEXT("to"))};
	for (const auto& V : Arr(A,TEXT("or_to"))) if (V->Type == EJson::String) Places.AddUnique(V->AsString());
	if (Places.Num() == 1)
	{
		FStore S(C);
		int64 Units = 0;
		if (!RoomIn(S,A,Places[0],Units)) return false;
		C.Output->SetStringField(TEXT("container"),Places[0]);
		C.Output->SetNumberField(TEXT("count"),Units);
		C.Output->SetBoolField(TEXT("upper_bound"),true);
		return true;
	}
	// The best single container. A grant is never spread, so the numbers are not added up.
	FString Best, Unknown;
	int64 Most = -1;
	for (const auto& Place : Places)
	{
		FString Refusal;
		int64 Units = 0;
		if (C.Attempt([&] { FStore S(C); return RoomIn(S,A,Place,Units); },Refusal)) { if (Units > Most) { Most = Units; Best = Place; } }
		else Unknown = Refusal;
	}
	if (Most < 0) return C.Fail(Unknown);
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("container"),Best);
	C.Output->SetNumberField(TEXT("count"),Most);
	C.Output->SetBoolField(TEXT("upper_bound"),true);
	if (!Unknown.IsEmpty()) C.Output->SetBoolField(TEXT("unknown"),true);
	return true;
}

bool Inspect(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A,TEXT("stack"));
	const auto* Target = S.Stack(Key);
	if (!Target) return C.Fail(TEXT("missing"));
	const FString Container = Str(*Target,TEXT("container")), Owner = S.Owner(Container);
	if (!S.Access(Container,A,true)) return false;
	if (ForPlayer(C) && Owner != C.Issuer) return C.Fail(TEXT("access_denied"));
	C.Output = Clone(*Target);
	const auto* D = S.Definition(Str(*Target,TEXT("item")));
	if (!D) return C.Fail(TEXT("missing_definition"));
	if (ForPlayer(C)) HideState(*D,*C.Output,true);
	if (Target->HasField(TEXT("expires")) && D->HasField(TEXT("clock"))) C.Output->SetField(TEXT("clock"),D->TryGetField(TEXT("clock")));
	if (Bool(*D,TEXT("retired"))) C.Output->SetBoolField(TEXT("retired"),true);
	if (Int(*Target,TEXT("count")) > Int(*D,TEXT("max_stack"),1)) C.Output->SetBoolField(TEXT("oversized"),true);
	TArray<int32> Used;
	if (!FStore::Cells(S.Rules(*S.Bag(Container)),*D,int32(Int(*Target,TEXT("slot"))),Bool(*Target,TEXT("turn")),Used)) return C.Fail(TEXT("invalid_tree"));
	FList Covered;
	for (int32 Cell : Used) Covered.Add(MakeShared<FJsonValueNumber>(Cell));
	C.Output->SetArrayField(TEXT("cells"),Covered);
	// A slice from the beginning of its lot keeps no start. The answer names it.
	for (const auto& V : Arr(*C.Output,TEXT("lots"))) if (!V->AsObject()->HasField(TEXT("start"))) V->AsObject()->SetNumberField(TEXT("start"),0);
	TMap<FString,int64> Parts;
	for (const auto& V : Arr(*Target,TEXT("lots"))) LotCost(*V->AsObject(),&Parts);
	for (const auto& Part : Parts) Ensure(*C.Output,TEXT("cost_parts")).SetNumberField(Part.Key,Part.Value);
	C.Output->SetStringField(TEXT("stack"),Key);
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetNumberField(TEXT("usable"),S.Usable(*Target));
	C.Output->SetBoolField(TEXT("available"),S.Free(*Target) && !Bool(*Target,TEXT("locked")));
	return true;
}

/** One stack as a viewer sees it. The holder also learns what it cost and to whom it is bound. */
static FRow Shown(FStore& S, const FString& Key, bool bHolder)
{
	const auto& Row = *S.Stack(Key);
	auto Out = MakeShared<FJsonObject>();
	for (const auto* K : {TEXT("item"),TEXT("count"),TEXT("quality"),TEXT("variant"),TEXT("revision"),TEXT("slot"),TEXT("turn"),TEXT("inner"),TEXT("spawn"),TEXT("state"),TEXT("expires")})
		if (Row.HasField(K)) Out->SetField(K,Row.TryGetField(K));
	const auto& D = S.DefinitionOf(Row);
	if (Row.HasField(TEXT("expires")) && D.HasField(TEXT("clock"))) Out->SetField(TEXT("clock"),D.TryGetField(TEXT("clock")));
	HideState(D,*Out,bHolder);
	if (bHolder) for (const auto* K : {TEXT("cost"),TEXT("bound"),TEXT("locked"),TEXT("birth"),TEXT("custody")}) if (Row.HasField(K)) Out->SetField(K,Row.TryGetField(K));
	Out->SetBoolField(TEXT("available"),S.Free(Row) && !Bool(Row,TEXT("locked")));
	return Out;
}

bool Watch(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container"));
	TArray<FString> Chain;
	if (!S.Path(Name,Chain) || !S.Access(Name,A,true)) return C.Fail(TEXT("access_denied"));
	const auto& Root = *S.Bag(Chain.Last());
	if (!Bool(Root,TEXT("shared")) && Str(Root,TEXT("owner")) != C.Issuer) return C.Fail(TEXT("access_denied"));
	const int64 Revision = S.View(Chain.Last()), Offset = Int(A,TEXT("offset"));
	if (!OptionalIntegers(A,{TEXT("limit")},1,64) || !OptionalIntegers(A,{TEXT("offset")},0,MAX_int32) ||
		((Offset || A.HasField(TEXT("revision"))) && Int(A,TEXT("revision"),-1) != Revision)) return C.Fail(TEXT("stale_page"));
	TArray<FString> Keys;
	S.In(Name).Stacks.GetKeys(Keys);
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	if (Offset > Keys.Num()) return C.Fail(TEXT("stale_page"));
	const int64 End = FMath::Min<int64>(Keys.Num(),Offset + Int(A,TEXT("limit"),32));
	FList Rows;
	for (int64 I=Offset; I<End; ++I)
	{
		// A shared page shows the goods, never private state, costs or reservations.
		auto Row = Shown(S,Keys[I],false);
		for (const auto* K : {TEXT("expires"),TEXT("clock")}) Row->RemoveField(K);
		Row->SetStringField(TEXT("stack"),Keys[I]);
		Rows.Add(Value(Row));
	}
	C.Output->SetNumberField(TEXT("count"),Keys.Num());
	C.Output->SetNumberField(TEXT("revision"),Revision);
	// The page is current up to this change of any inventory, also when the last ones happened elsewhere.
	C.Output->SetNumberField(TEXT("view_revision"),S.Header(TEXT("view_revision")));
	C.Output->SetStringField(TEXT("root"),Chain.Last());
	C.Output->SetStringField(TEXT("container"),Name);
	C.Output->SetNumberField(TEXT("offset"),Offset);
	if (const auto* Proof = Obj(A,TEXT("access"))) C.Output->SetNumberField(TEXT("generation"),Int(*Proof,Chain.Last()));
	if (End < Keys.Num()) C.Output->SetNumberField(TEXT("next"),End);
	C.Output->SetArrayField(TEXT("rows"),Rows);
	return true;
}

bool PinRead(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Owner = Str(A,TEXT("owner"),C.Issuer), Slot = Str(A,TEXT("pin"));
	if (Owner != C.Issuer || !Id(Slot)) return C.Fail(TEXT("access_denied"));
	const auto* Pin = Obj(S.Rows(TEXT("pins")),Owner + TEXT("/") + Slot);
	if (Pin) C.Output = Clone(*Pin);
	C.Output->SetBoolField(TEXT("value"),Pin != nullptr);
	return true;
}

// ---- What is due, for a host that opens a world or looks for stuck work

bool DueWork(FESGContext& C, const FJsonObject& A)
{
	if (ForPlayer(C)) return C.Fail(TEXT("access_denied"));
	FStore S(C);
	const FString Kind = Str(A,TEXT("kind")), After = Str(A,TEXT("after"));
	const int32 Limit = int32(FMath::Min<int64>(Int(A,TEXT("limit"),64),256));
	struct FDue { FString Kind, Key; int64 At = Never; FRow Row = MakeShared<FJsonObject>(); };
	TArray<FDue> All;
	auto Add = [&](const TCHAR* Of, const FString& Key, int64 At, const FJsonObject& Row, std::initializer_list<const TCHAR*> Fields)
	{
		if (!Kind.IsEmpty() && Kind != Of) return;
		auto& D = All.AddDefaulted_GetRef();
		D.Kind = Of;
		D.Key = Key;
		D.At = At;
		D.Row = FNote().Id(TEXT("kind"),Of).Id(TEXT("id"),Key).From(Row,Fields).From(Row,{TEXT("issuer"),TEXT("reason"),TEXT("tries"),TEXT("retry_at"),TEXT("stuck")}).Row;
		if (At != Never) D.Row->SetNumberField(TEXT("due"),At);
	};
	for (const auto& Bag : S.Rows(TEXT("containers")).Values)
		for (const auto& Pair : S.In(FString(*Bag.Key)).Stacks)
		{
			const auto& E = Pair.Value;
			if (E.Expires == Never) continue;
			// A calendar has no world time. What it lets spoil is due at once, the rest when the calendar goes on.
			const FString Clock = Str(S.DefinitionOf(*S.Stack(Pair.Key)),TEXT("clock"));
			Add(TEXT("expiry"),FString(*Pair.Key),Clock.IsEmpty() ? E.Expires : S.Spoiled(E) ? 0 : Never,*S.Stack(FString(*Pair.Key)),{TEXT("item"),TEXT("container"),TEXT("hold")});
			if (Clock.IsEmpty() || (!Kind.IsEmpty() && Kind != TEXT("expiry"))) continue;
			All.Last().Row->SetStringField(TEXT("clock"),Clock);
			All.Last().Row->SetNumberField(TEXT("due"),E.Expires);
		}
	for (const auto& Pair : S.Rows(TEXT("holds")).Values)
		if (const auto& H = *Pair.Value->AsObject(); !Bool(H,TEXT("job_hold"))) Add(TEXT("hold"),FString(*Pair.Key),Int(H,TEXT("until"),Never),H,{TEXT("generation"),TEXT("purpose")});
	for (const auto& Pair : S.Rows(TEXT("jobs")).Values)
		if (const auto& J = *Pair.Value->AsObject(); Works(J) || Str(J,TEXT("status")) == TEXT("claim")) Add(TEXT("job"),FString(*Pair.Key),Str(J,TEXT("status")) == TEXT("active") ? Int(J,TEXT("due"),Never) : Never,J,{TEXT("status"),TEXT("lane"),TEXT("line"),TEXT("recipe")});
	for (const auto& Pair : S.Rows(TEXT("attempts")).Values)
		if (const auto& T = *Pair.Value->AsObject(); !T.HasField(TEXT("closed_at"))) Add(TEXT("attempt"),FString(*Pair.Key),Str(T,TEXT("status")) == TEXT("pending") ? Int(T,TEXT("deadline"),Never) : Never,T,{TEXT("status"),TEXT("stack")});
	for (const auto& Pair : S.Rows(TEXT("payloads")).Values)
		if (const auto& P = *Pair.Value->AsObject(); P.HasField(TEXT("retire_at"))) Add(TEXT("payload"),FString(*Pair.Key),Int(P,TEXT("retire_at")),P,{TEXT("base"),TEXT("size"),TEXT("kind")});
	for (const auto& Pair : S.Rows(TEXT("parcels")).Values)
	{
		const auto& P = *Pair.Value->AsObject();
		Add(TEXT("parcel"),FString(*Pair.Key),KnownItem(S,Str(P,TEXT("item"))).IsEmpty() ? Never : Int(P,TEXT("since")),P,{TEXT("item"),TEXT("count")});
	}
	All.Sort([](const FDue& L, const FDue& R) { return L.Kind != R.Kind ? L.Kind < R.Kind : L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0; });
	int64 First = Never;
	FList Rows;
	bool bMore = false;
	for (const auto& D : All)
	{
		First = FMath::Min(First,D.At);
		const FString Cursor = D.Kind + TEXT("/") + D.Key;
		if (!After.IsEmpty() && Cursor.Compare(After,ESearchCase::CaseSensitive) <= 0) continue;
		if (Rows.Num() == Limit) { bMore = true; continue; }
		Rows.Add(Value(D.Row));
		C.Output->SetStringField(TEXT("after"),Cursor);
	}
	C.Output->SetNumberField(TEXT("count"),All.Num());
	if (First != Never) C.Output->SetNumberField(TEXT("next"),First);
	C.Output->SetBoolField(TEXT("more"),bMore);
	C.Output->SetArrayField(TEXT("rows"),Rows);
	return true;
}

// ---- Where a world stands, for a host that wants to install the next release

bool KnownCatalog(FESGContext& C, const FJsonObject& A)
{
	if (ForPlayer(C)) return C.Fail(TEXT("access_denied"));
	const FStore S(C);
	auto FamilyOf = [](const FString& What) { return What == TEXT("item") ? TEXT("catalog") : What == TEXT("kind") ? TEXT("kinds") : TEXT("recipes"); };
	FString Asked;
	for (const TCHAR* K : {TEXT("item"),TEXT("kind"),TEXT("recipe"),TEXT("list")})
		if (A.HasField(K))
		{
			if (!Asked.IsEmpty()) return C.Fail(TEXT("invalid_question"));
			Asked = K;
		}
	C.Output->SetNumberField(TEXT("revision"),S.Header(TEXT("catalog_revision")));
	if (Asked.IsEmpty())
	{
		C.Output->SetNumberField(TEXT("items"),S.Rows(TEXT("catalog")).Values.Num());
		C.Output->SetNumberField(TEXT("kinds"),S.Rows(TEXT("kinds")).Values.Num());
		C.Output->SetNumberField(TEXT("recipes"),S.Rows(TEXT("recipes")).Values.Num());
		return true;
	}
	if (Asked != TEXT("list"))
	{
		const FString Name = Str(A,Asked);
		const auto* D = Obj(S.Rows(FamilyOf(Asked)),Name);
		C.Output->SetBoolField(TEXT("known"),D != nullptr);
		// Items share the revision of the whole catalog. Kinds and recipes have one of their own.
		if (Asked != TEXT("item")) C.Output->SetNumberField(TEXT("revision"),D ? Int(*D,TEXT("revision")) : 0);
		else if (const FString Now = Str(S.Rows(TEXT("renamed")),Name); !D && !Now.IsEmpty()) C.Output->SetStringField(TEXT("renamed"),Now);
		if (D) C.Output->SetObjectField(TEXT("definition"),Clone(*D));
		return true;
	}
	const FString After = Str(A,TEXT("after"));
	const int32 Limit = int32(FMath::Min<int64>(Int(A,TEXT("limit"),64),256));
	const auto& Family = S.Rows(FamilyOf(Str(A,TEXT("list"))));
	FList Rows;
	bool bMore = false;
	for (const auto& Name : Ordered(Family))
	{
		if (!After.IsEmpty() && Name.Compare(After,ESearchCase::CaseSensitive) <= 0) continue;
		if (Rows.Num() == Limit) { bMore = true; break; }
		auto Row = FNote().Id(TEXT("id"),Name).From(*Obj(Family,Name),{TEXT("revision"),TEXT("retired")}).Row;
		Rows.Add(Value(Row));
		C.Output->SetStringField(TEXT("after"),Name);
	}
	C.Output->SetArrayField(TEXT("rows"),Rows);
	C.Output->SetBoolField(TEXT("more"),bMore);
	return true;
}

// ---- Views of one player

/** The lease with which this player has a shared container open, or null. It runs out by the clock alone, so a view
 * with a lease is looked at again without a change. The deadline of a perishable is settled by a change of its own. */
static const FJsonObject* Lease(FESGContext& C, const FJsonObject& Root)
{
	const auto* Grants = Obj(Root,TEXT("access"));
	const auto* Token = Bool(Root,TEXT("shared")) && Grants ? Obj(*Grants,C.Issuer) : nullptr;
	if (!Token || C.Now >= Int(*Token,TEXT("until"))) return nullptr;
	C.bLiveQuestion = true;
	return Token;
}

/** A container as its viewer sees it. */
static FRow ShownBag(FStore& S, const FString& Name)
{
	const auto& B = *S.Bag(Name);
	const FRules R = S.Rules(B);
	auto Row = MakeShared<FJsonObject>();
	for (const auto* K : {TEXT("parent"),TEXT("kind"),TEXT("shared"),TEXT("weight")}) if (B.HasField(K)) Row->SetField(K,B.TryGetField(K));
	Row->SetStringField(TEXT("role"),R.Role);
	if (R.Places != Unbounded) Row->SetNumberField(TEXT("slots"),R.Places);
	if (R.Columns) Row->SetNumberField(TEXT("columns"),R.Columns);
	if (R.Weight != Never) Row->SetNumberField(TEXT("max_weight"),double(R.Weight) / Grain);
	if (R.HasNames()) Row->SetArrayField(TEXT("slot_names"),*R.Names);
	if (R.Accepts && R.Accepts->Num()) Row->SetArrayField(TEXT("accepts"),*R.Accepts);
	Row->SetNumberField(TEXT("stacks"),S.In(Name).Stacks.Num());
	return Row;
}

bool ViewBags(FESGContext& C, const FJsonObject&)
{
	FStore S(C);
	auto Bags = MakeShared<FJsonObject>(), Pins = MakeShared<FJsonObject>(), Presets = MakeShared<FJsonObject>();
	for (const auto& Pair : S.Rows(TEXT("containers")).Values)
	{
		const auto& B = *Pair.Value->AsObject();
		if (B.HasField(TEXT("parent"))) continue;
		const auto* Open = Lease(C,B);
		if (S.Player(FString(*Pair.Key)) != C.Issuer && !Open) continue;
		TArray<FString> Names{FString(*Pair.Key)};
		for (int32 I=0; I<Names.Num(); ++I)
		{
			for (const auto& Inner : S.In(Names[I]).Inners) Names.AddUnique(Inner);
			auto Row = ShownBag(S,Names[I]);
			Row->SetNumberField(TEXT("revision"),Int(B,TEXT("view")));
			if (Open) { Row->SetNumberField(TEXT("until"),Int(*Open,TEXT("until"))); Row->SetBoolField(TEXT("read_only"),Bool(*Open,TEXT("read_only"))); }
			Bags->SetObjectField(Names[I],Row);
		}
	}
	const FString Prefix = C.Issuer + TEXT("/");
	for (const auto& Pair : S.Rows(TEXT("pins")).Values)
		if (FString(*Pair.Key).StartsWith(Prefix)) Pins->SetObjectField(FString(*Pair.Key).Mid(Prefix.Len()),FNote().From(*Pair.Value->AsObject(),{TEXT("stack"),TEXT("mode")}).Row);
	for (const auto& Pair : S.Rows(TEXT("presets")).Values)
		if (FString(*Pair.Key).StartsWith(Prefix)) Presets->SetObjectField(FString(*Pair.Key).Mid(Prefix.Len()),FNote().From(*Pair.Value->AsObject(),{TEXT("title"),TEXT("container")}).Row);
	C.Output->SetObjectField(TEXT("bags"),Bags);
	C.Output->SetObjectField(TEXT("pins"),Pins);
	C.Output->SetObjectField(TEXT("presets"),Presets);
	return true;
}

bool ViewContents(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container")), After = Str(A,TEXT("after"));
	const FString Root = S.Root(Name);
	const auto* Top = S.Bag(Root);
	const bool bHolder = Top && S.Player(Root) == C.Issuer;
	// The same answer for a container that does not exist, belongs to somebody else or was closed.
	if (!Top || (!bHolder && !Lease(C,*Top))) return C.Fail(TEXT("private"));
	const int32 Limit = int32(FMath::Min<int64>(Int(A,TEXT("limit"),512),1024));
	TArray<FString> Keys;
	S.In(Name).Stacks.GetKeys(Keys);
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	auto Stacks = MakeShared<FJsonObject>();
	bool bMore = false;
	for (const auto& Key : Keys)
	{
		if (!After.IsEmpty() && Key.Compare(After,ESearchCase::CaseSensitive) <= 0) continue;
		if (Stacks->Values.Num() == Limit) { bMore = true; break; }
		Stacks->SetObjectField(Key,Shown(S,Key,bHolder));
	}
	C.Output = ShownBag(S,Name);
	C.Output->SetStringField(TEXT("container"),Name);
	C.Output->SetStringField(TEXT("root"),Root);
	C.Output->SetNumberField(TEXT("revision"),S.View(Root));
	C.Output->SetNumberField(TEXT("count"),Keys.Num());
	C.Output->SetObjectField(TEXT("contents"),Stacks);
	if (bMore) C.Output->SetBoolField(TEXT("more"),true);
	return true;
}

bool ViewWorn(FESGContext& C, const FJsonObject&)
{
	FStore S(C);
	auto Places = MakeShared<FJsonObject>(), Pins = MakeShared<FJsonObject>();
	for (const auto& Name : Ordered(S.Rows(TEXT("containers"))))
	{
		if (S.Player(Name) != C.Issuer) continue;
		const FRules R = S.Rules(*S.Bag(Name));
		if (R.Role != TEXT("equipment")) continue;
		auto& Mine = Ensure(*Places,Name);
		for (const auto& Pair : S.In(Name).Stacks)
		{
			const FString Slot = R.HasNames() && R.Names->IsValidIndex(Pair.Value.Slot) ? Str(*(*R.Names)[Pair.Value.Slot]->AsObject(),TEXT("name")) : FString();
			auto Row = Shown(S,Pair.Key,true);
			Row->SetStringField(TEXT("stack"),Pair.Key);
			Mine.SetObjectField(Slot.IsEmpty() ? Pair.Key : Slot,Row);
		}
	}
	const FString Prefix = C.Issuer + TEXT("/");
	for (const auto& Pair : S.Rows(TEXT("pins")).Values)
	{
		const auto& Pin = *Pair.Value->AsObject();
		const FString Key = Str(Pin,TEXT("stack"));
		if (!FString(*Pair.Key).StartsWith(Prefix) || Str(Pin,TEXT("mode")) != TEXT("equipment") || !S.Stack(Key)) continue;
		auto Row = Shown(S,Key,true);
		Row->SetStringField(TEXT("stack"),Key);
		Pins->SetObjectField(FString(*Pair.Key).Mid(Prefix.Len()),Row);
	}
	C.Output->SetObjectField(TEXT("places"),Places);
	C.Output->SetObjectField(TEXT("pins"),Pins);
	return true;
}

bool ViewWork(FESGContext& C, const FJsonObject&)
{
	FStore S(C);
	auto Jobs = MakeShared<FJsonObject>(), Holds = MakeShared<FJsonObject>(), Attempts = MakeShared<FJsonObject>();
	for (const auto& Pair : S.Rows(TEXT("jobs")).Values)
	{
		const auto& J = *Pair.Value->AsObject();
		if (Str(J,TEXT("issuer")) != C.Issuer || J.HasField(TEXT("closed_at"))) continue;
		auto Row = FNote().From(J,{TEXT("status"),TEXT("recipe"),TEXT("lane"),TEXT("line"),TEXT("batch"),TEXT("units"),TEXT("done"),TEXT("duration"),TEXT("due"),TEXT("remaining"),TEXT("fee")}).Row;
		if (const auto* Product = Obj(J,TEXT("output"))) Row->SetObjectField(TEXT("output"),FNote().From(*Product,{TEXT("item"),TEXT("count"),TEXT("quality"),TEXT("to")}).Row);
		if (const auto* Upgrade = Obj(J,TEXT("upgrade"))) Row->SetStringField(TEXT("target"),Str(*Upgrade,TEXT("stack")));
		int64 Ready = 0;
		for (const auto& V : Arr(J,TEXT("claims"))) Ready += Int(*V->AsObject(),TEXT("count"),1);
		Row->SetNumberField(TEXT("ready"),Ready);
		Jobs->SetObjectField(Pair.Key,Row);
	}
	for (const auto& Pair : S.Rows(TEXT("holds")).Values)
	{
		const auto& H = *Pair.Value->AsObject();
		if (Str(H,TEXT("issuer")) != C.Issuer || Bool(H,TEXT("job_hold"))) continue;
		Holds->SetObjectField(Pair.Key,FNote().From(H,{TEXT("purpose"),TEXT("until")}).Number(TEXT("stacks"),Arr(H,TEXT("stacks")).Num()).Row);
	}
	for (const auto& Pair : S.Rows(TEXT("attempts")).Values)
	{
		const auto& T = *Pair.Value->AsObject();
		if (Str(T,TEXT("issuer")) != C.Issuer || T.HasField(TEXT("closed_at"))) continue;
		auto Note = FNote().From(T,{TEXT("stack"),TEXT("item"),TEXT("status"),TEXT("deadline"),TEXT("requires"),TEXT("owed"),TEXT("reason")}).Id(TEXT("failure"),Str(T,TEXT("failure"),TEXT("none"))).Flag(TEXT("protected"),T.HasField(TEXT("protection")));
		// The odds are the host's own business unless the attempt was offered with them.
		if (Bool(T,TEXT("show_chance"))) Note.Number(TEXT("chance"),Num(T,TEXT("chance"),1.));
		Attempts->SetObjectField(Pair.Key,Note.Row);
	}
	auto Parcels = MakeShared<FJsonObject>();
	for (const auto& Pair : S.Rows(TEXT("parcels")).Values)
		if (const auto& P = *Pair.Value->AsObject(); Str(P,TEXT("issuer")) == C.Issuer) Parcels->SetObjectField(Pair.Key,FNote().From(P,{TEXT("item"),TEXT("count")}).Row);
	C.Output->SetObjectField(TEXT("jobs"),Jobs);
	C.Output->SetObjectField(TEXT("holds"),Holds);
	C.Output->SetObjectField(TEXT("parcels"),Parcels);
	C.Output->SetObjectField(TEXT("attempts"),Attempts);
	return true;
}
}
