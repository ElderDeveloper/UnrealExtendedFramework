// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCore.h"
#include "ESGPlan.h"
#include "Hash/CityHash.h"

namespace ESG::Progression
{
	// ---- Payment, reports and what a rank does

	/** The money of a tree is a fact, or an item when the tree says so. An earlier payment only knows the name of its money:
	 * something that is an item here and no declared fact. */
	static bool IsItem(const FTrack& T, const FString& Currency)
	{
		if (Currency == T.Currency()) return Str(T.Terms(), TEXT("paid_with")) == TEXT("item");
		const auto* Items = Obj(*T.C.Root, TEXT("items"));
		const auto* Catalog = Items ? Obj(*Items, TEXT("catalog")) : nullptr;
		const auto* Rules = Obj(*T.C.Root, TEXT("rules"));
		const auto* Facts = Rules ? Obj(*Rules, TEXT("fact_types")) : nullptr;
		return Catalog && Catalog->HasField(Currency) && !(Facts && Facts->HasField(Currency));
	}
	bool Balance(const FTrack& T, const FString& Currency, int64& Out, const FString& Payer)
	{
		FRow Read;
		if (IsItem(T, Currency))
		{
			Read.SetStringField(TEXT("owner"), Payer.IsEmpty() ? T.Payer() : Payer);
			Read.SetStringField(TEXT("item"), Currency);
			TGuardValue<TSharedRef<FJsonObject>> Kept(T.C.Output, T.C.Output);
			FAuthor Counter(T.C, T.C.Issuer);
			if (!T.C.Run(TEXT("item_count"), Read)) return false;
			Out = Int(*T.C.Output, TEXT("available")) + Int(*T.C.Output, TEXT("locked"));
			return true;
		}
		Read.SetStringField(TEXT("owner"), Payer.IsEmpty() ? T.Payer() : Payer);
		Read.SetStringField(TEXT("key"), Currency);
		TGuardValue<TSharedRef<FJsonObject>> Saved(T.C.Output, T.C.Output);
		// The host has said who pays. That the money of a guild is nobody's business does not keep its members from paying.
		FAuthor Till(T.C, T.C.Issuer);
		if (!T.C.Run(TEXT("rule_read"), Read)) return false;
		Out = Int(*T.C.Output, TEXT("value"));
		return true;
	}
	/** A guest's look at the scope as it is now. */
	static bool Glance(const FESGContext& C, const TCHAR* Question, const FRow& A)
	{
		FESGContext Eye;
		Eye.Root = Share(*C.Root);
		Eye.Issuer = C.Issuer;
		Eye.Scope = C.Scope;
		Eye.Now = C.Now;
		Eye.Authority = C.Authority;
		Eye.bResolvedIntent = true;
		Eye.Module = TEXT("progression");
		return Eye.Run(Question, A);
	}
	bool MaySee(const FTrack& T, const FString& Currency)
	{
		if (!Restricted(T.C)) return true;
		FRow Read;
		const bool bItem = IsItem(T, Currency);
		Read.SetStringField(TEXT("owner"), T.Payer());
		Read.SetStringField(bItem ? TEXT("item") : TEXT("key"), Currency);
		return Glance(T.C, bItem ? TEXT("item_count") : TEXT("rule_read"), Read);
	}
	/** Messages to a payment service. Their numbers go on when a track is closed and opened again, so that a late answer
	 * cannot mean another order. */
	static int64 NextMessage(FESGContext& C)
	{
		auto& Row = C.State(TEXT("progression"));
		const int64 Number = Int(Row, TEXT("order_number")) + 1;
		Row.SetNumberField(TEXT("order_number"), Number);
		return Number;
	}
	/** The service takes each key once. The number alone would come again after a restored save, so the request that asks is
	 * in it too. A retry finds the same key. */
	static FString MessageKey(const FTrack& T, const TCHAR* Prefix, int64 Number)
	{
		const auto& C = T.C;
		const FString Origin = FString::Printf(TEXT("%s|%s|%s|%lld|%s"), *C.Scope, *C.Issuer, *C.Request, C.Now, *T.Key);
		return FString::Printf(TEXT("%s_%lld_%016llx"), Prefix, Number, CityHash64(reinterpret_cast<const char*>(*Origin), Origin.Len() * sizeof(TCHAR)));
	}
	static bool TellService(const FTrack& T, const FString& Key, const FString& Currency, const FString& Payer, const TSharedRef<FJsonObject>& Payload)
	{
		Payload->SetStringField(TEXT("track"), T.Name());
		if (T.Key != T.Name()) Payload->SetStringField(TEXT("of"), T.Owner());
		Payload->SetStringField(TEXT("payer"), Payer);
		Payload->SetStringField(TEXT("currency"), Currency);
		FRow Send;
		Send.SetStringField(TEXT("delivery"), Key);
		Send.SetObjectField(TEXT("payload"), Payload);
		Send.SetBoolField(TEXT("idempotent"), true);
		FAuthor Till(T.C, T.C.Issuer);
		return T.C.Run(TEXT("rule_enqueue"), Send);
	}
	bool Wallet(const FTrack& T, const FString& Currency, int64 Delta, const FString& Payer)
	{
		if (!Delta) return true;
		const FString Who = Payer.IsEmpty() ? T.Payer() : Payer;
		if (PaidOutside(T))
		{
			// Money comes in by an order alone. What goes back is a message that waits until the service has it.
			if (Delta < 0) return T.C.Fail(TEXT("external_payment"));
			auto Payload = MakeShared<FRow>();
			Payload->SetNumberField(TEXT("refund"), Delta);
			return TellService(T, MessageKey(T, TEXT("refund"), NextMessage(T.C)), Currency, Who, Payload);
		}
		FRow Change;
		Change.SetStringField(TEXT("owner"), Who);
		if (IsItem(T, Currency))
		{
			Change.SetStringField(TEXT("item"), Currency);
			Change.SetNumberField(TEXT("count"), FMath::Abs(Delta));
			FAuthor Counter(T.C, T.C.Issuer);
			return T.C.Run(Delta < 0 ? TEXT("item_take") : TEXT("item_give"), Change);
		}
		Change.SetStringField(TEXT("key"), Currency);
		Change.SetNumberField(TEXT("amount"), Delta);
		// The definition says what is paid and by whom, not the guest who agrees to it.
		FAuthor Till(T.C, T.C.Issuer);
		// How much a purse of this money holds does not depend on whose it is.
		if (Delta > 0 && Currency == T.Currency() && T.Number(TEXT("wallet_cap"), -1) >= 0) Change.SetNumberField(TEXT("max"), T.Number(TEXT("wallet_cap"), 0));
		return T.C.Run(TEXT("rule_change"), Change);
	}
	void Notify(const FTrack& T, const TCHAR* Event, const FString& Subject, int64 Amount, const FRow* More)
	{
		auto E = More ? Clone(*More) : MakeShared<FRow>();
		E->SetStringField(TEXT("track"), T.Name());
		E->SetStringField(TEXT("owner"), T.Owner());
		E->SetStringField(TEXT("subject"), Subject);
		E->SetNumberField(TEXT("amount"), Amount);
		T.C.EmitOwned(Event, E);
	}

	void FPurse::Add(const FString& Currency, const FString& Payer, int64 Amount)
	{
		auto* Sum = Sums.FindByPredicate([&](const FSum& Known_) { return Known_.Currency == Currency && Known_.Payer == Payer; });
		if (!Sum) { Sum = &Sums.AddDefaulted_GetRef(); Sum->Currency = Currency; Sum->Payer = Payer; }
		Sum->Amount += Amount;
	}
	void FPurse::AddPayment(const FTrack& T, const FRow& Record)
	{
		const FString Payer = Str(Record, TEXT("payer"), T.Usual());
		Add(Str(Record, TEXT("currency"), T.Currency()), Payer, Int(Record, TEXT("paid")));
		if (const auto* Also = Obj(Record, TEXT("also"))) for (const auto& Pair : Also->Values) Add(FString(*Pair.Key), Payer, Int(*Also, FString(*Pair.Key)));
	}
	int64 FPurse::Of(const FString& Currency, const FString& Payer) const
	{
		const auto* Sum = Sums.FindByPredicate([&](const FSum& Known_) { return Known_.Currency == Currency && Known_.Payer == Payer; });
		return Sum ? Sum->Amount : 0;
	}
	int64 FPurse::Shown(const FTrack& T) const { return Sums.Num() == 1 ? Sums[0].Amount : Of(T.Currency(), T.Payer()); }
	TSharedRef<FJsonObject> FPurse::Named(const FTrack& T) const
	{
		auto All = MakeShared<FRow>();
		for (const auto& Sum : Sums) All->SetNumberField(Sum.Payer == T.Payer() ? Sum.Currency : Sum.Currency + TEXT("@") + Sum.Payer, Sum.Amount);
		return All;
	}
	void Owe(const FTrack& T, const FString& Name, const FPurse::FSum& Sum, bool bForeign)
	{
		if (!Sum.Amount) return;
		auto& Row = Edit(T.C, TEXT("refunds"), T.Under(Name));
		auto List = Arr(Row, TEXT("owed"));
		auto Debt = MakeShared<FRow>();
		Debt->SetStringField(TEXT("currency"), Sum.Currency);
		Debt->SetStringField(TEXT("payer"), Sum.Payer);
		Debt->SetNumberField(TEXT("amount"), Sum.Amount);
		if (bForeign) Debt->SetBoolField(TEXT("foreign"), true);
		List.Add(MakeShared<FJsonValueObject>(Debt));
		Row.SetArrayField(TEXT("owed"), List);
	}
	FPurse OwedTo(const FRow& Refund)
	{
		FPurse Purse;
		for (const auto& V : Arr(Refund, TEXT("owed")))
			if (const auto* Debt = AsRow(V); Debt && !Bool(*Debt, TEXT("foreign"))) Purse.Add(Str(*Debt, TEXT("currency")), Str(*Debt, TEXT("payer")), Int(*Debt, TEXT("amount")));
		return Purse;
	}
	/** Have the purses room for what comes back? */
	static bool TakesAll(const FTrack& T, const FPurse& Purse, bool& bFits)
	{
		const int64 Cap = PaidOutside(T) ? -1 : T.Number(TEXT("wallet_cap"), -1);
		bFits = true;
		for (const auto& Sum : Purse.Sums)
		{
			int64 Have = 0;
			if (Cap < 0 || Sum.Amount <= 0 || Sum.Currency != T.Currency()) continue;
			if (!Balance(T, Sum.Currency, Have, Sum.Payer)) return false;
			bFits &= Have + Sum.Amount <= Cap;
		}
		return true;
	}
	bool PayBack(const FTrack& T, const FPurse& Purse, const FString& Name)
	{
		auto& C = T.C;
		for (const auto& Sum : Purse.Sums)
		{
			FString Refusal;
			if (!Sum.Amount || C.Attempt([&] { return Wallet(T, Sum.Currency, Sum.Amount, Sum.Payer); }, Refusal)) continue;
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			C.Where.Reset();
			Owe(T, Name, Sum);
			FRow E;
			E.SetStringField(TEXT("currency"), Sum.Currency);
			Notify(T, TEXT("refund_deferred"), Name, Sum.Amount, &E);
		}
		return C.Error.IsEmpty();
	}
	void StampPayments(const FTrack& T, bool bCurrency, bool bPayer)
	{
		const FString Currency = T.Currency(), Payer = T.Usual();
		TArray<FString> Nodes;
		EachHeld(T, [&](const FString& Node, const FRow& Row) { if (Arr(Row, TEXT("bought")).Num()) Nodes.Add(Node); });
		for (const FString& Node : Nodes)
		{
			FList Records;
			for (const auto& V : Arr(*Held(T, Node), TEXT("bought")))
			{
				auto Record = Clone(*V->AsObject());
				if (bCurrency && !Record->HasField(TEXT("currency"))) Record->SetStringField(TEXT("currency"), Currency);
				if (bPayer && !Record->HasField(TEXT("payer"))) Record->SetStringField(TEXT("payer"), Payer);
				Records.Add(MakeShared<FJsonValueObject>(Record));
			}
			Hold(T, Node).SetArrayField(TEXT("bought"), Records);
		}
		// Nobody has agreed to pay in the new money, or out of another purse.
		for (const FString& Key : Keys(T.C, TEXT("quotes"), TEXT("q"))) if (Str(*Find(T.C, TEXT("quotes"), Key), TEXT("track")) == T.Key) Drop(T.C, TEXT("quotes"), Key);
	}

	FValue CountRanks(const FValue& V, int64 Rank)
	{
		if (!V) return V;
		if (V->Type == EJson::Array)
		{
			FList Items;
			for (const auto& Item : V->AsArray()) Items.Add(CountRanks(Item, Rank));
			return MakeShared<FJsonValueArray>(Items);
		}
		if (V->Type != EJson::Object) return V;
		const auto& O = *V->AsObject();
		if (O.HasTypedField<EJson::Number>(TEXT("per_rank")) && O.Values.Num() == 1 + int32(O.HasTypedField<EJson::Number>(TEXT("plus")))) return MakeShared<FJsonValueNumber>(Num(O, TEXT("per_rank")) * Rank + Num(O, TEXT("plus")));
		auto Row = MakeShared<FRow>();
		for (const auto& Pair : O.Values) Row->SetField(Pair.Key, CountRanks(Pair.Value, Rank));
		return MakeShared<FJsonValueObject>(Row);
	}
	/** Fill the names of this case, such as "@track.rank", into steps or a condition. */
	static bool FillCase(FESGContext& C, const FTrack& T, FValue& V, const FString& Node, int64 Rank, const FString& Member)
	{
		V = CountRanks(V, Rank);
		const FString Owner = T.Owner(), Name = T.Name(), Actor = T.Actor();
		return FillNames(C, V, [&](const FString& Key, FValue& Out)
		{
			// Names of other features pass. They may stand in a plan that these steps keep for later.
			FString What;
			if (!Key.StartsWith(TEXT("track."), ESearchCase::CaseSensitive)) return true;
			What = Key.Mid(6);
			if (What == TEXT("rank") || What == TEXT("at")) { Out = MakeShared<FJsonValueNumber>(Rank); return true; }
			const FString Text = What == TEXT("node") ? Node : What == TEXT("owner") ? Owner : What == TEXT("name") ? Name : What == TEXT("actor") ? Actor :
				What == TEXT("recipient") ? Member.IsEmpty() ? Owner : Member : FString();
			if (Text.IsEmpty()) { C.Where = TEXT("@") + Key; return C.Fail(TEXT("unknown_name")); }
			Out = MakeShared<FJsonValueString>(Text);
			return true;
		});
	}
	bool PerformAsked(const FTrack& T, const FRow& Def, const TCHAR* List, const FString& Node, int64 Rank)
	{
		// A copy, because the steps may touch the row that holds them.
		FValue Filled = Def.TryGetField(List);
		if (!FillCase(T.C, T, Filled, Node, Rank, {})) return false;
		FAuthor As(T.C, T.Owner(), false);
		FRow Row;
		Row.SetField(List, Filled);
		return Steps(T.C, Row, List);
	}
	bool Perform(const FTrack& T, const FRow& Def, const TCHAR* List, const FString& Node, int64 Rank, const FString& Member, const FString& Occasion)
	{
		if (Arr(Def, List).IsEmpty()) return Steps(T.C, Def, List);
		FValue Filled = Def.TryGetField(List);
		if (!FillCase(T.C, T, Filled, Node, Rank, Member)) return false;
		// A rank of Alice is hers, also when a host, an officer or the alarm runs the plan. A step without "owner" means her.
		FAuthor As(T.C, Member.IsEmpty() ? T.Owner() : Member);
		TGuardValue<FString> Luck(T.C.Request, TEXT("progression|") + T.Name() + TEXT("|") + T.Owner() + TEXT("|") +
			(Occasion.IsEmpty() ? FString::Printf(TEXT("%lld|%s|%s|%lld"), Int(T.Row(), TEXT("generation")), List, *Node, Rank) : Occasion));
		TGuardValue<uint32> First(T.C.Slot, 2166136261u);
		FRow Row;
		Row.SetField(List, Filled);
		return Steps(T.C, Row, List);
	}
	bool Agrees(const FTrack& T, FValue When, const FString& Node, int32 Rank)
	{
		auto& C = T.C;
		// A view of its own, so nothing that the question reads or refuses reaches the plan or its answer.
		FESGContext Eye;
		Eye.Root = Share(*C.Root);
		Eye.Issuer = T.Owner();
		Eye.Scope = C.Scope;
		Eye.Now = C.Now;
		Eye.Events = C.Events;
		Eye.Authority = C.Authority;
		Eye.SqlAnswers = C.SqlAnswers;
		FRow Test;
		if (!FillCase(Eye, T, When, Node, Rank, {})) return false;
		Test.SetField(TEXT("when"), When);
		const bool bAsked = Eye.Run(TEXT("rule_evaluate"), Test);
		C.bLiveQuestion |= Eye.bLiveQuestion;
		return bAsked && Str(*Eye.Output, TEXT("answer")) == TEXT("true");
	}
	static bool CountsRanks(const FValue& V)
	{
		if (!V) return false;
		if (V->Type == EJson::String) return V->AsString() == TEXT("@track.rank");
		if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([](const FValue& Part) { return CountsRanks(Part); });
		if (V->Type != EJson::Object) return false;
		for (const auto& Pair : V->AsObject()->Values) if (Pair.Key == TEXT("per_rank") || CountsRanks(Pair.Value)) return true;
		return false;
	}
	void AskConditions(const FTrack& T, FPlan& Plan)
	{
		for (int32 I = 0; I < Plan.Names.Num(); ++I)
		{
			auto& N = Plan.Puzzle.Nodes[I];
			const FValue When = Plan.Defs[I]->TryGetField(TEXT("when"));
			if (!When || N.Owned >= N.Cap) continue;
			// A condition that does not speak of the rank has one answer for all of them.
			const int32 Last = CountsRanks(When) ? N.Cap : N.Owned + 1;
			N.Allowed = N.Owned;
			while (N.Allowed < Last && Agrees(T, When, Plan.Names[I], N.Allowed + 1)) ++N.Allowed;
			if (N.Allowed == Last) N.Allowed = MAX_int32;
		}
	}

	/** The generation of somebody among the attributes, or 0 while there is none. A character that comes back is a new one.
	 * One that waits for its definitions is there, but has nothing that could be raised. */
	static int64 BodyOf(const FTrack& T, const FString& Who, bool* bWaits = nullptr)
	{
		const auto* State = Obj(*T.C.Root, TEXT("attributes"));
		const auto* Owners = State ? Obj(*State, TEXT("owners")) : nullptr;
		const auto* Owner = Owners ? Obj(*Owners, Who) : nullptr;
		const bool bEmpty = Owner && Owner->HasField(TEXT("quarantine"));
		if (bWaits) *bWaits |= bEmpty;
		return Owner && !bEmpty ? Int(*Owner, TEXT("generation")) : 0;
	}
	/** Who has what the ranks give: the holder, or everybody who is in the group now. */
	static TArray<FString> Receivers(const FTrack& T) { return T.ForEach() ? T.Members() : TArray<FString>{T.Owner()}; }
	/** Who has got it, with the body that got it. */
	static TMap<FString,int64> Given(const FTrack& T)
	{
		TMap<FString,int64> All;
		if (const auto* Bodies = Obj(T.Row(), TEXT("given"))) for (const auto& Pair : Bodies->Values) All.Add(FString(*Pair.Key), Int(*Bodies, FString(*Pair.Key)));
		else if (T.Row().HasField(TEXT("given"))) All.Add(T.Owner(), Int(T.Row(), TEXT("given")));
		return All;
	}
	/** Has somebody come, gone or got a new body since the ranks were given? */
	static bool IsBehind(const FTrack& T, bool* bWaits = nullptr)
	{
		if (!T.Row().HasField(TEXT("given"))) return false;
		const auto Names = Receivers(T);
		const auto Had = Given(T);
		for (const auto& Pair : Had) if (!Names.Contains(Pair.Key)) return true;
		bool bBehind = false;
		for (const FString& Name : Names) if (const int64 Body = BodyOf(T, Name, bWaits)) bBehind |= Body != Had.FindRef(Name);
		return bBehind;
	}
	/** The number that changes whenever somebody joins or leaves. */
	static int64 RosterOf(const FESGContext& C, const FString& Group)
	{
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		const auto* Rosters = Rules ? Obj(*Rules, TEXT("rosters")) : nullptr;
		const auto* Roster = Rosters ? Obj(*Rosters, Group) : nullptr;
		return Roster ? Int(*Roster, TEXT("version")) : 0;
	}
	TSet<FString> GivingPlaces(const FTrack& T, const FBuild& Build)
	{
		TSet<FString> Places;
		for (const FRanks* Ranks : {&Build.Owned, &Build.Temporary})
			for (const auto& Pair : *Ranks) if (const auto* Def = Pair.Value > 0 ? T.Node(Pair.Key) : nullptr; Def && Arr(*Def, TEXT("gives")).Num()) Places.Add(Bucket(Pair.Key));
		return Places;
	}
	/** One source holds 256 parts. In a crowded place those with the same effect become one, with the same result. */
	static FList Summed(const FList& Parts, TMap<FString,FString>& Givers)
	{
		FList Sums;
		TMap<FString,int32> Known_;
		for (const auto& V : Parts)
		{
			const auto& P = *V->AsObject();
			const FString Op = Str(P, TEXT("op")), Kind = Str(P, TEXT("attribute")) + TEXT("/") + Op + TEXT("/") + LexToString(Int(P, TEXT("layer")));
			if (const int32* At = Known_.Find(Kind))
			{
				auto& Sum = *Sums[*At]->AsObject();
				const double One = Num(Sum, TEXT("amount")), Other = Num(P, TEXT("amount"));
				Sum.SetNumberField(TEXT("amount"), Op == TEXT("multiply") || Op == TEXT("divide") ? One * Other : Op == TEXT("set") ? Other : One + Other);
				continue;
			}
			auto Sum = Clone(P);
			const FString Key = FString::Printf(TEXT("sum_%d"), Sums.Num());
			Givers.Add(Key, Givers.FindRef(Str(P, TEXT("key"))));
			Sum->SetStringField(TEXT("key"), Key);
			Known_.Add(Kind, Sums.Num());
			Sums.Add(MakeShared<FJsonValueObject>(Sum));
		}
		return Sums;
	}
	/** Contributions of the ranks to the attributes of somebody. One source carries all nodes of a bucket. */
	static bool Give(const FTrack& T, const FString& Who, const FString& Place, const FBuild& Build, const TSet<FString>& Lost)
	{
		FList Parts;
		TMap<FString,FString> Givers;
		TArray<FString> Names;
		for (const FRanks* Ranks : {&Build.Owned, &Build.Temporary})
			for (const auto& Pair : *Ranks) if (Pair.Value > 0 && Bucket(Pair.Key) == Place && (Ranks == &Build.Owned || !Build.Owned.FindRef(Pair.Key))) Names.Add(Pair.Key);
		Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		for (const FString& Name : Names)
		{
			const auto* Def = T.Node(Name);
			const int32 Rank = Effective(T, Build, Lost, Name);
			if (!Def || !Rank) continue;
			const auto& Gives = Arr(*Def, TEXT("gives"));
			for (int32 I = 0; I < Gives.Num(); ++I)
			{
				const auto& Gift = *Gives[I]->AsObject();
				const FString Op = Str(Gift, TEXT("op"), TEXT("add"));
				const double Amount = Num(Gift, TEXT("amount"));
				auto Part = MakeShared<FRow>();
				Part->SetStringField(TEXT("attribute"), Str(Gift, TEXT("attribute")));
				Part->SetStringField(TEXT("op"), Op);
				// Factors build on each other, every other amount grows with the rank.
				Part->SetNumberField(TEXT("amount"), Op == TEXT("multiply") || Op == TEXT("divide") ? FMath::Pow(Amount, double(Rank)) : Op == TEXT("set") ? Amount : Amount * Rank);
				Part->SetNumberField(TEXT("layer"), Int(Gift, TEXT("layer")));
				const FString Key = I == 0 ? Name : FString::Printf(TEXT("%s_%d_%x"), *Name.Left(48), I, Draw(Name, MAX_uint32));
				Part->SetStringField(TEXT("key"), Key);
				Givers.Add(Key, Name);
				Parts.Add(MakeShared<FJsonValueObject>(Part));
			}
		}
		FRow A;
		A.SetStringField(TEXT("owner"), Who);
		// The source is this place of this track, whatever the names are.
		A.SetStringField(TEXT("source"), Str(T.Row(), TEXT("mark")) + TEXT("_") + Place);
		A.SetArrayField(TEXT("parts"), Parts.Num() > 256 ? Summed(Parts, Givers) : Parts);
		// A rank must stay removable when one of its attributes is gone meanwhile. The host hears which ones give nothing.
		A.SetBoolField(TEXT("partial"), true);
		if (!T.C.Run(TEXT("attribute_modify"), A)) return false;
		const auto Refused = Arr(*T.C.Output, TEXT("refused"));
		for (const auto& V : Refused)
		{
			FRow E;
			for (const TCHAR* Field : {TEXT("attribute"),TEXT("reason")}) E.SetStringField(Field, Str(*V->AsObject(), Field));
			Notify(T, TEXT("rank_gives_nothing"), Givers.FindRef(Str(*V->AsObject(), TEXT("key"))), 0, &E);
		}
		return T.C.Error.IsEmpty();
	}
	void FollowGroup(const FTrack& T)
	{
		const FString Group = T.Group();
		auto& State = T.C.State(TEXT("progression"));
		if (!State.HasField(TEXT("bodies"))) State.SetNumberField(TEXT("bodies"), 0);
		// The groups that matter here, as they were when all was given.
		if (const auto* Known_ = Obj(State, TEXT("rosters")); !Group.IsEmpty() && !(Known_ && Known_->HasField(Group))) Ensure(State, TEXT("rosters")).SetNumberField(Group, RosterOf(T.C, Group));
	}
	/** Take back what these places gave to somebody. That always works, as long as there is a body. */
	static bool TakeBack(const FTrack& T, const FString& Who, const TSet<FString>& Places)
	{
		if (!T.Row().HasField(TEXT("mark"))) return true;
		TArray<FString> Sorted = Places.Array();
		Sorted.Sort();
		for (const FString& Place : Sorted)
		{
			FRow A;
			A.SetStringField(TEXT("owner"), Who);
			A.SetStringField(TEXT("source"), Str(T.Row(), TEXT("mark")) + TEXT("_") + Place);
			A.SetArrayField(TEXT("parts"), {});
			if (!T.C.Run(TEXT("attribute_modify"), A)) return false;
		}
		return true;
	}
	static bool GiveAll(const FTrack& T, const FBuild& Build, const TSet<FString>& Lost, const TSet<FString>& Places)
	{
		const auto Names = Receivers(T);
		const auto Had = Given(T);
		const auto All = Places.Union(GivingPlaces(T, Build));
		TMap<FString,int64> Bodies;
		for (const FString& Name : Names)
		{
			bool bWaits = false;
			Bodies.Add(Name, BodyOf(T, Name, &bWaits));
			if (!bWaits) continue;
			// Only what is not given any more is taken back now. The rest comes when the body has its numbers again, and that
			// brings no new body to notice.
			T.C.State(TEXT("progression")).SetNumberField(TEXT("bodies"), 0);
			if (!TakeBack(T, Name, Places)) return false;
		}
		// Whoever has left the group has nothing from it any more.
		for (const auto& Pair : Had) if (!Names.Contains(Pair.Key) && BodyOf(T, Pair.Key) == Pair.Value && Pair.Value && !TakeBack(T, Pair.Key, All)) return false;
		const bool bShared = T.ForEach();
		if (!T.Row().HasField(TEXT("given")) || !Bodies.OrderIndependentCompareEqual(Had) || bShared != T.Row().HasTypedField<EJson::Object>(TEXT("given")))
		{
			auto& Row = T.Change();
			auto Now = MakeShared<FRow>();
			for (const auto& Pair : Bodies) Now->SetNumberField(Pair.Key, Pair.Value);
			if (bShared) Row.SetObjectField(TEXT("given"), Now);
			else Row.SetNumberField(TEXT("given"), Bodies.FindRef(T.Owner()));
			if (bShared) FollowGroup(T);
			auto& State = T.C.State(TEXT("progression"));
			if (!State.HasField(TEXT("bodies"))) State.SetNumberField(TEXT("bodies"), 0);
			if (!T.Row().HasField(TEXT("mark")))
			{
				// The contributions keep their name when the track gets another one.
				const int64 Mark = Int(State, TEXT("marks")) + 1;
				State.SetNumberField(TEXT("marks"), Mark);
				T.Change().SetStringField(TEXT("mark"), T.Name().Left(40) + TEXT("_") + LexToString(Mark));
			}
		}
		for (const auto& Pair : Bodies)
		{
			// Without a body the ranks keep what they would give. FollowBodies brings it when there is one.
			if (!Pair.Value) continue;
			TArray<FString> Sorted = (Had.FindRef(Pair.Key) == Pair.Value ? Places : All).Array();
			Sorted.Sort();
			for (const FString& Place : Sorted) if (!Give(T, Pair.Key, Place, Build, Lost)) return false;
		}
		return true;
	}
	/** After a plan that changed attributes or a group: whoever has a new body or has joined gets what the ranks give, and
	 * whoever has left gives it back. */
	bool FollowBodies(FESGContext& C)
	{
		const auto* State = Obj(*C.Root, TEXT("progression"));
		const auto* Attributes = Obj(*C.Root, TEXT("attributes"));
		const int64 Serial = Attributes ? Int(*Attributes, TEXT("serial")) : 0;
		if (!State || !State->HasField(TEXT("bodies"))) return true;
		TMap<FString,int64> Moved;
		if (const auto* Rosters = Obj(*State, TEXT("rosters")))
			for (const auto& Pair : Rosters->Values) if (const int64 Now = RosterOf(C, FString(*Pair.Key)); Now != Int(*Rosters, FString(*Pair.Key))) Moved.Add(FString(*Pair.Key), Now);
		// Most plans hit somebody and add nobody.
		if (Moved.IsEmpty() && Int(*State, TEXT("bodies")) == Serial) return true;
		bool bAll = true;
		if (const auto* Tracks = Rows(C, TEXT("tracks")))
			for (const FString& Key : SortedKeys(*Tracks))
			{
				FTrack T(C);
				bool bWaits = false;
				if (!T.Load(Key)) continue;
				const bool bBehind = IsBehind(T, &bWaits), bMoved = T.ForEach() && Moved.Contains(T.Group());
				bAll &= !bWaits;
				if (!bBehind && !bMoved) continue;
				FString Refusal;
				bAll &= C.Attempt([&]
				{
					const auto Build = Read(T);
					if (bBehind && !GiveAll(T, Build, Suspends(T) ? Strandings(T, Build) : TSet<FString>(), {})) return false;
					// What was reached while nobody was there belongs to whoever has come.
					return !bMoved || (CatchUp(T) && SeedCollections(T));
				}, Refusal);
			}
		if (!bAll) return C.Error.IsEmpty();
		auto& Row = C.State(TEXT("progression"));
		Row.SetNumberField(TEXT("bodies"), Serial);
		for (const auto& Pair : Moved) Ensure(Row, TEXT("rosters")).SetNumberField(Pair.Key, Pair.Value);
		return C.Error.IsEmpty();
	}

	/** Grants that wait. A refund needs room in the wallet, a full node needs a free rank. */
	static bool Queues(const FTrack& T)
	{
		TArray<TPair<FString,FString>> Waiting;
		EachHeld(T, [&](const FString& Node, const FRow& Row)
		{
			if (const auto* Grants = Obj(Row, TEXT("granted")))
				for (const auto& Pair : Grants->Values) if (Bool(*Pair.Value->AsObject(), TEXT("pending"))) Waiting.Emplace(Node, Pair.Key);
		});
		Waiting.Sort([](const auto& L, const auto& R) { return L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0; });
		for (const auto& Pair : Waiting)
		{
			const auto* Row = Held(T, Pair.Key);
			const auto* Grants = Row ? Obj(*Row, TEXT("granted")) : nullptr;
			const auto* G = Grants ? Obj(*Grants, Pair.Value) : nullptr;
			if (!G) continue;
			if (Str(*G, TEXT("waits")) == TEXT("room"))
			{
				const int64 Count = Int(*G, TEXT("proposed"), 1);
				if (Read(T).Owned.FindRef(Pair.Key) + Count > Int(*T.Node(Pair.Key), TEXT("cap"), 1)) continue;
				auto& Grant = Ensure(Ensure(Hold(T, Pair.Key), TEXT("granted")), Pair.Value);
				Grant.SetNumberField(TEXT("count"), Count);
				Grant.SetStringField(TEXT("outcome"), TEXT("granted"));
				for (const TCHAR* Field : {TEXT("pending"),TEXT("proposed"),TEXT("waits")}) Grant.RemoveField(Field);
				continue;
			}
			// A conversion belongs to exactly the payments it named. When one of them is settled otherwise, it is over.
			bool bGone = false;
			for (const auto& V : Arr(*G, TEXT("purchases")))
				bGone |= !Arr(*Row, TEXT("bought")).ContainsByPredicate([&](const FValue& B) { return LexToString(Int(*B->AsObject(), TEXT("id"))) == V->AsString(); });
			if (!bGone) continue;
			Ensure(Hold(T, Pair.Key), TEXT("granted")).RemoveField(Pair.Value);
			End(T, Pair.Value, TEXT("superseded"));
			Trim(T, Pair.Key);
		}
		return T.C.Error.IsEmpty();
	}

	bool Settle(const FTrack& T, const FBuild& Before, const TCHAR* Kind, const FString& Source, const FString& Funded, const TSet<FString>& Refresh)
	{
		auto& C = T.C;
		if (!Queues(T)) return false;
		const auto Now = Read(T);
		const bool bSuspends = Suspends(T);
		const TSet<FString> LostBefore = bSuspends ? Strandings(T, Before) : TSet<FString>(), Lost = bSuspends ? Strandings(T, Now) : TSet<FString>();
		TSet<FString> Names;
		for (const FBuild* Build : {&Before, &Now}) for (const FRanks* Ranks : {&Build->Owned, &Build->Temporary}) for (const auto& Pair : *Ranks) Names.Add(Pair.Key);
		if (!Funded.IsEmpty()) Names.Add(Funded);
		TArray<FString> Order = Names.Array();
		Order.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		struct FChange { FString Node; int32 Owned, Effective, OwnedNow, EffectiveNow; };
		TArray<FChange> Changes;
		TSet<FString> Places = Refresh;
		for (const FString& Node : Order)
		{
			const FChange Change{Node, Before.Owned.FindRef(Node), Effective(T, Before, LostBefore, Node), Now.Owned.FindRef(Node), Effective(T, Now, Lost, Node)};
			const auto* Def = T.Node(Node);
			if (Change.Effective != Change.EffectiveNow && Def && Arr(*Def, TEXT("gives")).Num()) Places.Add(Bucket(Node));
			if (Change.Owned != Change.OwnedNow || Change.Effective != Change.EffectiveNow || Node == Funded) Changes.Add(Change);
		}
		// Purchases report each step themselves.
		const bool bBought = FCString::Strcmp(Kind, TEXT("bought")) == 0, bMany = Changes.Num() > 96;
		auto All = MakeShared<FRow>();
		for (const auto& Change : Changes)
		{
			const int32 Owned = Change.OwnedNow - Change.Owned, Play = Change.EffectiveNow - Change.Effective;
			if (bBought && Owned > 0) continue;
			if (bMany) { All->SetNumberField(Change.Node, Owned ? Owned : Play); continue; }
			FRow E;
			E.SetNumberField(TEXT("before"), Change.Effective);
			E.SetNumberField(TEXT("after"), Change.EffectiveNow);
			E.SetNumberField(TEXT("owned_before"), Change.Owned);
			E.SetNumberField(TEXT("owned_after"), Change.OwnedNow);
			E.SetStringField(TEXT("basis"), Owned ? TEXT("owned") : TEXT("effective"));
			E.SetStringField(TEXT("cause"), Kind);
			if (!Source.IsEmpty()) E.SetStringField(TEXT("source"), Source);
			// The same rank on other feet is worth a word too: the next price and the refund have changed.
			Notify(T, Owned || Play ? TEXT("rank_changed") : TEXT("rank_source_changed"), Change.Node, Owned ? Owned : Play, &E);
		}
		if (All->Values.Num())
		{
			FRow E;
			E.SetObjectField(TEXT("ranks"), All);
			E.SetStringField(TEXT("cause"), Kind);
			Notify(T, TEXT("ranks_changed"), T.Name(), All->Values.Num(), &E);
		}
		for (const auto& Change : Changes)
		{
			if (T.bQuiet) break;
			auto Run = [&](const TCHAR* List, int32 Rank)
			{
				// The steps before this one may have changed a price of the tree. Look the node up again.
				const auto* Def = T.Node(Change.Node);
				return !Def || !Def->HasField(List) || Perform(T, *Def, List, Change.Node, Rank);
			};
			for (int32 Rank = Change.Owned; Rank > Change.OwnedNow; --Rank) if (!Run(TEXT("on_lose"), Rank)) return false;
			for (int32 Rank = Change.Owned + 1; Rank <= Change.OwnedNow; ++Rank) if (!Run(TEXT("on_gain"), Rank)) return false;
		}
		return ((Places.IsEmpty() && !IsBehind(T)) || GiveAll(T, Now, Lost, Places)) && C.Error.IsEmpty();
	}

	bool Farewell(const FTrack& T, const TArray<FGone>& Gone)
	{
		if (Gone.Num() > 64)
		{
			auto All = MakeShared<FRow>();
			for (const auto& One : Gone) All->SetNumberField(One.Node, -FMath::Max(One.Owned, One.Effective));
			FRow E;
			E.SetObjectField(TEXT("ranks"), All);
			E.SetStringField(TEXT("cause"), TEXT("migrated"));
			Notify(T, TEXT("ranks_changed"), T.Name(), Gone.Num(), &E);
		}
		else
			for (const auto& One : Gone)
			{
				FRow E;
				E.SetNumberField(TEXT("before"), One.Effective);
				E.SetNumberField(TEXT("after"), 0);
				E.SetNumberField(TEXT("owned_before"), One.Owned);
				E.SetNumberField(TEXT("owned_after"), 0);
				E.SetStringField(TEXT("basis"), One.Owned ? TEXT("owned") : TEXT("effective"));
				E.SetStringField(TEXT("cause"), TEXT("migrated"));
				Notify(T, TEXT("rank_changed"), One.Node, -(One.Owned ? One.Owned : One.Effective), &E);
			}
		// The present tree does not know them any more. What they undo stands in the edition that gave them.
		for (const auto& One : Gone)
			for (int32 Rank = One.Owned; One.Def && One.Def->HasField(TEXT("on_lose")) && Rank > 0; --Rank)
				if (!Perform(T, *One.Def, TEXT("on_lose"), One.Node, Rank)) return false;
		return T.C.Error.IsEmpty();
	}

	void Remember(const FTrack& T, const TCHAR* Kind, const FList& Records)
	{
		if (Records.IsEmpty()) return;
		// The last operations stay readable. Whoever needs more follows the events.
		constexpr int64 Kept = 8;
		auto& Row = T.Change();
		const int64 Number = Int(Row, TEXT("operations")) + 1;
		Row.SetNumberField(TEXT("operations"), Number);
		auto Entry = MakeShared<FRow>();
		Entry->SetStringField(TEXT("kind"), Kind);
		Entry->SetNumberField(TEXT("number"), Number);
		Entry->SetNumberField(TEXT("closed_at"), T.C.Now);
		Entry->SetStringField(TEXT("receipt"), T.C.Request);
		Entry->SetArrayField(TEXT("purchases"), Records);
		Put(T.C, TEXT("history"), T.Under(LexToString(Number % Kept)), Entry);
	}
	static int32 Bought(const FTrack& T, const FString& Node)
	{
		int32 Ranks = 0;
		if (const auto* Row = Held(T, Node)) for (const auto& V : Arr(*Row, TEXT("bought"))) Ranks += int32(Int(*V->AsObject(), TEXT("n"), 1));
		return Ranks;
	}
	bool Retire(const FTrack& T, const FString& Node, int32 Ranks, FPurse& Paid, FList& Records, FPurse* Foreign)
	{
		const auto* Row = Held(T, Node);
		if (!Row || Arr(*Row, TEXT("bought")).IsEmpty() || Ranks <= 0) return true;
		auto List = Arr(*Row, TEXT("bought"));
		while (Ranks > 0 && List.Num())
		{
			const auto Record = Clone(*List.Last()->AsObject());
			const int32 Group = int32(Int(*Record, TEXT("n"), 1));
			// An imported sum covers several ranks. Nobody knows what each of them cost.
			if (Group > Ranks) return T.C.Fail(TEXT("grouped_purchase"));
			const bool bForeign = Bool(*Record, TEXT("foreign"));
			if (bForeign && !Foreign) return T.C.Fail(TEXT("foreign_payment"));
			Ranks -= Group;
			(bForeign ? *Foreign : Paid).AddPayment(T, *Record);
			Record->SetStringField(TEXT("node"), Node);
			Record->RemoveField(TEXT("receipt"));
			Records.Add(MakeShared<FJsonValueObject>(Record));
			List.Pop();
		}
		Hold(T, Node).SetArrayField(TEXT("bought"), List);
		Trim(T, Node);
		return true;
	}

	// ---- Quotes and purchases

	static TSharedRef<FJsonObject> Sums(const FPlan& Plan, const FCost& Cost)
	{
		auto Out = MakeShared<FRow>();
		for (int32 I = 0; I < Plan.Currencies.Num(); ++I) Out->SetNumberField(Plan.Currencies[I], Cost.V[I]);
		return Out;
	}
	static bool SolveFor(const FTrack& T, const FRow& A, const FBuild& Build, FPlan& Plan, FAnswer& Answer)
	{
		auto& C = T.C;
		if (A.HasField(TEXT("path")))
		{
			const auto& Path = Arr(A, TEXT("path"));
			if (Path.IsEmpty() || Path.Num() > MaxSteps) return C.Fail(TEXT("invalid_path"));
			TArray<FString> Wanted;
			for (const auto& V : Path)
			{
				if (!V || V->Type != EJson::String || !T.Node(V->AsString())) return C.Fail(TEXT("unknown_rank"));
				Wanted.AddUnique(V->AsString());
			}
			if (!Compile(T, Build, Wanted, Plan)) return false;
			AskConditions(T, Plan);
			auto& Route = Answer.Routes.AddDefaulted_GetRef();
			FWalk Walk(Plan.Puzzle);
			for (int32 I = 0; I < Path.Num(); ++I)
			{
				const int32 Node = Plan.Index[Path[I]->AsString()];
				if (const TCHAR* Reason = Walk.Blocked(Node))
				{
					// The first step that does not work, and why, for a screen that shows the route.
					C.FailedStep = I + 1;
					C.Where = FString::Printf(TEXT("path[%d].%s"), I, Reason);
					return C.Fail(TEXT("rank_blocked"));
				}
				const FCost Cost = Walk.Cost(Node);
				Walk.Buy(Node, Cost);
				Route.Path.Add(Node);
				Route.Costs.Add(Cost);
				Route.Total.Add(Cost);
			}
			Answer.Result = ESolved::Found;
			return true;
		}
		const FString Target = Str(A, TEXT("node"));
		const auto* Goal = T.Node(Target);
		if (!Goal) return C.Fail(TEXT("unknown_rank"));
		const int64 Have = Build.Owned.FindRef(Target), Rank = Int(A, TEXT("rank"), A.HasField(TEXT("rank")) ? 0 : Have + 1);
		if (Rank <= Have || Rank > Int(*Goal, TEXT("cap"), 1)) return C.Fail(TEXT("rank_blocked"));
		const int64 Budget = Positive(A, TEXT("budget"), 4096, 16384);
		if (!Budget) return C.Fail(TEXT("invalid_budget"));
		if (!Compile(T, Build, {Target}, Plan)) return false;
		AskConditions(T, Plan);
		Plan.Puzzle.Target = Plan.Index[Target];
		Plan.Puzzle.Rank = int32(Rank);
		Plan.Puzzle.Budget = int32(Budget);
		Answer = Solve(Plan.Puzzle);
		if (Answer.Result == ESolved::Found) return true;
		if (Answer.Result == ESolved::Unreachable)
		{
			if (const auto& N = Plan.Puzzle.Nodes[Plan.Puzzle.Target]; N.Allowed < Rank) C.Where = TEXT("nodes.") + Target + TEXT(".condition");
			return C.Fail(TEXT("unreachable"));
		}
		C.Where = Answer.Result == ESolved::Steps ? TEXT("steps") : TEXT("budget");
		return C.Fail(TEXT("search_budget"));
	}

	/** What a purchase gives beside the rank: once for the holder, or once for each member. */
	static bool Reward(const FTrack& T, const FString& Node, int32 Rank)
	{
		static const FRow Plain;
		const auto Names = Roster(T, Plain);
		// Somebody who plays alone has bought it alone.
		if (Names && Names->Values.IsEmpty()) Names->SetBoolField(T.Actor(), true);
		for (const FString& Name : Names ? SortedKeys(*Names) : TArray<FString>{FString()})
		{
			// The steps before this one may have changed a price of the tree. Look the node up again.
			const auto* Def = T.Node(Node);
			if (!Def) return T.C.Fail(TEXT("unknown_rank"));
			if (!Perform(T, *Def, TEXT("on_buy"), Node, Rank, Name)) return false;
		}
		return true;
	}

	/** Take the money, write the purchases, and let every step have its effect before the next one. */
	static bool Apply(const FTrack& T, const FPlan& Plan, const FAnswer::FRoute& Route, bool bPay, const FRow* Order = nullptr)
	{
		auto& C = T.C;
		if (C.Events.Num() + Route.Path.Num() > 256) return C.Fail(TEXT("plan_too_large"));
		if (bPay)
			for (int32 I = 0; I < Plan.Currencies.Num(); ++I) if (!Wallet(T, Plan.Currencies[I], -Route.Total.V[I])) return false;
		const auto Before = Read(T);
		FRanks Owned = Before.Owned;
		for (int32 I = 0; I < Route.Path.Num(); ++I)
		{
			const FString& Node = Plan.Names[Route.Path[I]];
			const int64 Cap = Plan.Puzzle.Nodes[Route.Path[I]].Cap;
			auto& Row = T.Change();
			const int64 Number = Int(Row, TEXT("next"), 1);
			Row.SetNumberField(TEXT("next"), Number + 1);
			auto Record = MakeShared<FRow>();
			Record->SetNumberField(TEXT("id"), Number);
			Record->SetNumberField(TEXT("paid"), Route.Costs[I].V[0]);
			for (int32 K = 1; K < Plan.Currencies.Num(); ++K) if (Route.Costs[I].V[K]) Ensure(*Record, TEXT("also")).SetNumberField(Plan.Currencies[K], Route.Costs[I].V[K]);
			Record->SetStringField(TEXT("receipt"), C.Request);
			// What is not the usual payment says so itself. An order was paid as the track was then.
			if (const FString Money = Order ? Str(*Order, TEXT("currency")) : FString(); !Money.IsEmpty() && Money != T.Currency()) Record->SetStringField(TEXT("currency"), Money);
			if (const FString Payer = Order ? Str(*Order, TEXT("payer")) : T.Payer(); !Payer.IsEmpty() && Payer != T.Usual()) Record->SetStringField(TEXT("payer"), Payer);
			auto& Place = Hold(T, Node);
			auto List = Arr(Place, TEXT("bought"));
			List.Add(MakeShared<FJsonValueObject>(Record));
			Place.SetArrayField(TEXT("bought"), List);
			const int32 Rank = ++Owned.FindOrAdd(Node);
			FRow E;
			E.SetNumberField(TEXT("before"), FMath::Min<int64>(Cap, Rank - 1 + Before.Temporary.FindRef(Node)));
			E.SetNumberField(TEXT("after"), FMath::Min<int64>(Cap, Rank + Before.Temporary.FindRef(Node)));
			E.SetNumberField(TEXT("owned_before"), Rank - 1);
			E.SetNumberField(TEXT("owned_after"), Rank);
			E.SetStringField(TEXT("basis"), TEXT("owned"));
			E.SetStringField(TEXT("cause"), TEXT("bought"));
			E.SetNumberField(TEXT("step"), I + 1);
			E.SetNumberField(TEXT("purchase"), Number);
			Notify(T, TEXT("rank_changed"), Node, 1, &E);
			if (!Reward(T, Node, Rank)) { C.FailedStep = I + 1; return false; }
		}
		return Settle(T, Before, TEXT("bought"));
	}

	static void Describe(const FPlan& Plan, const FAnswer::FRoute& Route, const TArray<int64>& Have, bool bShow, FRow& Out)
	{
		FList Path, Costs;
		const bool bSeveral = Plan.Currencies.Num() > 1;
		for (int32 I = 0; I < Route.Path.Num(); ++I)
		{
			Path.Add(MakeShared<FJsonValueString>(Plan.Names[Route.Path[I]]));
			if (bSeveral) Costs.Add(MakeShared<FJsonValueObject>(Sums(Plan, Route.Costs[I])));
			else Costs.Add(MakeShared<FJsonValueNumber>(Route.Costs[I].V[0]));
		}
		Out.SetArrayField(TEXT("path"), Path);
		Out.SetArrayField(TEXT("costs"), Costs);
		Out.SetNumberField(TEXT("total"), Route.Total.V[0]);
		if (Have.Num())
		{
			bool bAffordable = true;
			for (int32 I = 0; I < Plan.Currencies.Num(); ++I) bAffordable &= Have[I] >= Route.Total.V[I];
			if (bShow) Out.SetNumberField(TEXT("balance_after"), Have[0] - Route.Total.V[0]);
			Out.SetBoolField(TEXT("affordable"), bAffordable);
		}
		if (bSeveral) Out.SetObjectField(TEXT("totals"), Sums(Plan, Route.Total));
	}
	/** What the payer has of each currency. Nothing when another service holds the money. */
	static bool Balances(const FTrack& T, const FPlan& Plan, TArray<int64>& Have)
	{
		if (PaidOutside(T)) return true;
		for (const FString& Currency : Plan.Currencies) if (!Balance(T, Currency, Have.AddZeroed_GetRef())) return false;
		return true;
	}

	static constexpr int64 QuoteLife = 30000;

	static bool MayHear(const FESGContext& C, const FRow& Event)
	{
		const FString Type = Str(Event, TEXT("event"));
		const bool bWord = Type == TEXT("word_changed"), bAttribute = FESGContext::EventOwner(Type) == TEXT("attributes") && Event.HasField(TEXT("attribute"));
		if (!bWord && !bAttribute && Type != TEXT("fact_changed")) return FESGContext::EventOwner(Type) == TEXT("progression");
		FRow A;
		A.SetStringField(TEXT("owner"), Str(Event, TEXT("owner")));
		A.SetStringField(bAttribute ? TEXT("attribute") : TEXT("key"), Str(Event, bAttribute ? TEXT("attribute") : TEXT("key")));
		return Glance(C, bAttribute ? TEXT("attribute_amount") : bWord ? TEXT("rule_word") : TEXT("rule_read"), A);
	}
	/** Buy on a private copy and tell what would follow. */
	static bool Simulate(const FTrack& T, const FPlan& Plan, const FAnswer::FRoute& Route, FRow& Out)
	{
		FESGContext Trial;
		Trial.Root = Share(*T.C.Root);
		Trial.Issuer = T.C.Issuer;
		Trial.Scope = T.C.Scope;
		Trial.Request = TEXT("simulation");
		Trial.Now = T.C.Now;
		Trial.bPreview = true;
		Trial.Module = TEXT("progression");
		FTrack Copy(Trial);
		Copy.Load(T.Key);
		int64 After = 0;
		const bool bHere = !PaidOutside(T);
		if (Apply(Copy, Plan, Route, bHere) && (!bHere || Balance(Copy, Plan.Currencies[0], After)))
		{
			if (bHere && MaySee(T, Plan.Currencies[0])) Out.SetNumberField(TEXT("balance_after"), After);
			// The steps of an author may touch what a player must not know. A guest hears of its own track, and of numbers
			// that it can read anyway.
			FList Told;
			for (const auto& Event : Trial.Events) if (!Restricted(T.C) || MayHear(T.C, *Event->AsObject())) Told.Add(Event);
			Out.SetArrayField(TEXT("benefits"), Told);
		}
		else
		{
			Out.SetStringField(TEXT("blocked"), Trial.Error);
			Out.SetNumberField(TEXT("blocked_step"), Trial.FailedStep);
		}
		return true;
	}
	/** The buyer sends back this name alone. Price and route stay on the host. */
	static void RecordQuote(const FTrack& T, FRow& Out, int64 Expires)
	{
		auto& C = T.C;
		const auto* State = Obj(*C.Root, TEXT("progression"));
		const int64 Number = Int(*State, TEXT("quote_number")) + 1;
		C.State(TEXT("progression")).SetNumberField(TEXT("quote_number"), Number);
		auto Ends = [&](const FString& Key) { return Int(*Find(C, TEXT("quotes"), Key), TEXT("expires")); };
		TArray<FString> Mine;
		for (const FString& Key : Keys(C, TEXT("quotes"), TEXT("q"))) if (Str(*Find(C, TEXT("quotes"), Key), TEXT("issuer")) == C.Issuer) Mine.Add(Key);
		Mine.StableSort([&](const FString& L, const FString& R) { return Ends(L) < Ends(R); });
		if (Mine.Num() >= 8) Drop(C, TEXT("quotes"), Mine[0]);
		const FString Name = TEXT("q") + LexToString(Number);
		auto& Row = Edit(C, TEXT("quotes"), Name);
		Row.SetStringField(TEXT("track"), T.Key);
		Row.SetStringField(TEXT("issuer"), C.Issuer);
		Row.SetNumberField(TEXT("expires"), Expires);
		for (const TCHAR* Field : {TEXT("path"),TEXT("costs"),TEXT("total"),TEXT("totals")}) if (auto V = Out.TryGetField(Field)) Row.SetField(Field, V);
		Out.SetStringField(TEXT("quote"), Name);
		WakeBy(C, Expires);
	}
	static bool Quote(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		if (!OptionalFields(A, EJson::Boolean, {TEXT("affordable_only"),TEXT("record"),TEXT("simulate")}) || (A.HasField(TEXT("path")) && !A.HasTypedField<EJson::Array>(TEXT("path"))) ||
			!OptionalIntegers(A, {TEXT("rank"),TEXT("budget")})) return C.Fail(TEXT("invalid_path"));
		const auto Build = Read(T);
		FPlan Plan;
		FAnswer Answer;
		TArray<int64> Have;
		if (!SolveFor(T, A, Build, Plan, Answer) || !Balances(T, Plan, Have)) return false;
		auto Affordable = [&](const FAnswer::FRoute& Route) { for (int32 I = 0; I < Have.Num(); ++I) if (Route.Total.V[I] > Have[I]) return false; return true; };
		int32 Pick = 0;
		if (Bool(A, TEXT("affordable_only")))
		{
			if (PaidOutside(T)) return C.Fail(TEXT("external_payment"));
			Pick = Answer.Routes.IndexOfByPredicate(Affordable);
			if (Pick == INDEX_NONE) return C.Fail(TEXT("no_affordable_route"));
		}
		const auto& Route = Answer.Routes[Pick];
		const bool bShow = MaySee(T, Plan.Currencies[0]);
		auto Out = MakeShared<FRow>();
		Describe(Plan, Route, Have, bShow, *Out);
		const int64 Expires = FMath::Min(Build.Expiry, C.Now + QuoteLife);
		Out->SetNumberField(TEXT("expires"), Expires);
		// Where the way begins: at an entry, or at a neighbour that is already owned.
		const auto& First = Plan.Puzzle.Nodes[Route.Path[0]];
		FString Start = First.bEntry ? TEXT("entry") : TEXT("");
		for (int32 From : First.From) if (Start.IsEmpty() && Plan.Puzzle.Nodes[From].Owned) Start = Plan.Names[From];
		if (!Start.IsEmpty()) Out->SetStringField(TEXT("start"), Start);
		if (Answer.Routes.Num() > 1)
		{
			FList Others;
			for (int32 I = 0; I < Answer.Routes.Num(); ++I)
				if (I != Pick) { auto Row = MakeShared<FRow>(); Describe(Plan, Answer.Routes[I], Have, bShow, *Row); Others.Add(MakeShared<FJsonValueObject>(Row)); }
			Out->SetArrayField(TEXT("alternatives"), Others);
		}
		if (Bool(A, TEXT("simulate")) && Affordable(Route) && !Simulate(T, Plan, Route, *Out)) return false;
		if (Bool(A, TEXT("record"))) RecordQuote(T, *Out, Expires);
		C.Output = Out;
		return true;
	}

	/** Money that another service holds. The ranks wait until it has really been taken. */
	static bool PlaceOrder(const FTrack& T, const FRow& Terms)
	{
		auto& C = T.C;
		const int64 Number = NextMessage(C);
		const FString Order = LexToString(Number), Delivery = MessageKey(T, TEXT("order"), Number);
		auto& Entry = Edit(C, TEXT("orders"), T.Under(Order));
		auto Payload = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("path"),TEXT("costs"),TEXT("total"),TEXT("totals")})
			if (auto V = Terms.TryGetField(Field)) { Entry.SetField(Field, V); if (Field[0] == 't') Payload->SetField(Field, V); }
		Entry.SetStringField(TEXT("state"), TEXT("pending"));
		Entry.SetStringField(TEXT("issuer"), C.Issuer);
		Entry.SetStringField(TEXT("delivery"), Delivery);
		Entry.SetStringField(TEXT("currency"), T.Currency());
		Entry.SetStringField(TEXT("payer"), T.Payer());
		Payload->SetNumberField(TEXT("order"), Number);
		if (!TellService(T, Delivery, T.Currency(), T.Payer(), Payload)) return false;
		FRow E;
		E.SetStringField(TEXT("delivery"), Delivery);
		Notify(T, TEXT("order_placed"), Order, Int(Terms, TEXT("total")), &E);
		C.Output = Clone(Terms);
		C.Output->SetNumberField(TEXT("order"), Number);
		C.Output->SetStringField(TEXT("delivery"), Delivery);
		return true;
	}
	/** What the payment service answered: reserved, captured or refused. */
	static bool SettleOrder(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Order = LexToString(Int(A, TEXT("order"))), State = Str(A, TEXT("state"));
		const auto* Row = Find(C, TEXT("orders"), T.Under(Order));
		if (Restricted(C)) return C.Fail(TEXT("host_only"));
		if (!Row || (A.HasField(TEXT("delivery")) && Str(A, TEXT("delivery")) != Str(*Row, TEXT("delivery")))) return C.Fail(TEXT("unknown_order"));
		const FString Now = Str(*Row, TEXT("state"));
		const auto Terms = Clone(*Row);
		auto Close = [&](const TCHAR* Outcome)
		{
			Drop(C, TEXT("orders"), T.Under(Order));
			FRow E;
			E.SetStringField(TEXT("outcome"), Outcome);
			Notify(T, TEXT("order_settled"), Order, Int(*Terms, TEXT("total")), &E);
			C.Output = MakeShared<FRow>();
			C.Output->SetStringField(TEXT("outcome"), Outcome);
			return C.Error.IsEmpty();
		};
		// Only a refusal is certain without a charge. After a capture was allowed, the service has to say what happened.
		if (State == TEXT("refused")) return Close(TEXT("refused"));
		if ((State != TEXT("reserved") || Now != TEXT("pending")) && State != TEXT("captured")) return C.Fail(TEXT("invalid_order"));
		FPlan Plan;
		FAnswer Answer;
		FRow Path;
		Path.SetField(TEXT("path"), Terms->TryGetField(TEXT("path")));
		FString Refusal;
		// Nobody can take the ranks while the holder is in another world.
		bool bValid = !Bool(T.Row(), TEXT("away")) && C.Attempt([&] { return SolveFor(T, Path, Read(T), Plan, Answer); }, Refusal);
		C.Where.Reset();
		if (State == TEXT("reserved"))
		{
			// Look at the build again before the money is taken.
			if (!bValid) return Close(TEXT("release"));
			Edit(C, TEXT("orders"), T.Under(Order)).SetStringField(TEXT("state"), TEXT("capturing"));
			C.Output = MakeShared<FRow>();
			C.Output->SetStringField(TEXT("outcome"), TEXT("capture"));
			return true;
		}
		if (bValid)
		{
			// The price is the accepted one, whatever a rank costs now.
			auto& Route = Answer.Routes[0];
			for (int32 I = 0; I < Route.Costs.Num(); ++I)
			{
				const auto& Paid = Arr(*Terms, TEXT("costs"))[I];
				for (int32 K = 0; K < Plan.Currencies.Num(); ++K) Route.Costs[I].V[K] = Paid->Type == EJson::Object ? Int(*Paid->AsObject(), Plan.Currencies[K]) : K ? 0 : int64(Paid->AsNumber());
			}
			bValid = C.Attempt([&] { return Apply(T, Plan, Route, false, &*Terms); }, Refusal);
			// Nothing is wrong with the order. The service says it once more, and nobody loses the ranks.
			if (!bValid && IsNotNow(Refusal, true)) return C.Fail(Refusal);
			C.Where.Reset();
		}
		return Close(bValid ? TEXT("bought") : TEXT("compensate"));
	}

	/** The accepted terms against the present ones. Any difference refuses, nothing is replaced in silence. */
	static bool Agreed(const FRow& Terms, const FRow& Now)
	{
		if (Int(Terms, TEXT("total"), -1) != Int(Now, TEXT("total"), -2) || Terms.HasField(TEXT("totals")) != Now.HasField(TEXT("totals"))) return false;
		for (const TCHAR* Field : {TEXT("costs"),TEXT("totals")})
			if (const auto Old = Terms.TryGetField(Field)) if (const auto New = Now.TryGetField(Field); !New || !Same(*Old, *New)) return false;
		return true;
	}
	static bool Purchase(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		auto Terms = Clone(A);
		if (A.HasField(TEXT("quote")))
		{
			const FString Name = Str(A, TEXT("quote"));
			const auto* Row = Id(Name) ? Find(C, TEXT("quotes"), Name) : nullptr;
			if (!Row || Str(*Row, TEXT("issuer")) != C.Issuer || Str(*Row, TEXT("track")) != T.Key) return C.Fail(TEXT("quote_stale"));
			// The whole answer of the quote may come back. Then it has to be the one that was given.
			for (const TCHAR* Field : {TEXT("path"),TEXT("costs"),TEXT("total"),TEXT("totals")})
				if (const auto Said = A.TryGetField(Field)) if (const auto Known_ = Row->TryGetField(Field); !Known_ || !Same(*Said, *Known_)) return C.Fail(TEXT("quote_stale"));
			Terms = Clone(*Row);
			Drop(C, TEXT("quotes"), Name);
		}
		if (!Terms->HasTypedField<EJson::Array>(TEXT("path")) || C.Now >= Int(*Terms, TEXT("expires"))) return C.Fail(TEXT("quote_stale"));
		const auto Build = Read(T);
		FPlan Plan;
		FAnswer Answer;
		FRow Path;
		TArray<int64> Have;
		Path.SetField(TEXT("path"), Terms->TryGetField(TEXT("path")));
		if (!SolveFor(T, Path, Build, Plan, Answer) || !Balances(T, Plan, Have)) return false;
		auto Out = MakeShared<FRow>();
		Describe(Plan, Answer.Routes[0], Have, MaySee(T, Plan.Currencies[0]), *Out);
		Out->SetNumberField(TEXT("expires"), FMath::Min(Build.Expiry, C.Now + QuoteLife));
		if (!Agreed(*Terms, *Out)) return C.Fail(TEXT("quote_stale"));
		if (PaidOutside(T)) return PlaceOrder(T, *Out);
		if (!Apply(T, Plan, Answer.Routes[0], true))
		{
			// The buyer can take the route in two halves.
			if (IsNotNow(C.Error, false) && !IsNotNow(C.Error, true)) C.Error = TEXT("plan_too_large");
			return false;
		}
		C.Output = Out;
		return true;
	}

	// ---- Grants

	bool Grant(const FTrack& T, const FRow& A, bool bPreview, const FString& Retry)
	{
		auto& C = T.C;
		const bool bRetry = !Retry.IsEmpty();
		const FString Source = bRetry ? Retry : Str(A, TEXT("source"));
		FString Node = Str(A, TEXT("node"));
		auto Queued = MakeShared<FRow>();
		if (bRetry)
		{
			const auto* Waiting = GrantOf(T, Source, &Node);
			if (!Waiting || !Bool(*Waiting, TEXT("pending"))) return C.Fail(TEXT("conversion_changed"));
			Queued = Clone(*Waiting);
		}
		const auto* D = T.Node(Node);
		const int64 Until = bRetry ? 0 : Int(A, TEXT("until"));
		int64 Count = bRetry ? Int(*Queued, TEXT("proposed"), 1) : Positive(A, TEXT("count"), 1, 256);
		const FString Policy = bRetry ? FString(TEXT("defer")) : Str(A, TEXT("refund_policy"), Bool(A, TEXT("reserve")) ? TEXT("reserve") : TEXT("pay"));
		const FString AtCap = bRetry ? FString(TEXT("convert")) : Str(A, TEXT("at_cap"), TEXT("refuse"));
		if (!D || !Id(Source) || (!bRetry && (SourceOf(T, Source) || Find(C, TEXT("jobs"), T.Under(Source)))) || !Count || (Until && Until <= C.Now) ||
			!OptionalIntegers(A, {TEXT("until")}, 0) || !OptionalFields(A, EJson::Boolean, {TEXT("reserve")}) || !OptionalFields(A, EJson::Array, {TEXT("instead")}) ||
			!OptionalIds(A, {TEXT("refund_policy"),TEXT("at_cap")}) ||
			(Policy != TEXT("reserve") && Policy != TEXT("pay") && Policy != TEXT("defer") && Policy != TEXT("record_zero")) ||
			(AtCap != TEXT("convert") && AtCap != TEXT("convert_all") && AtCap != TEXT("refuse") && AtCap != TEXT("wait") && AtCap != TEXT("substitute"))) return C.Fail(TEXT("invalid_source"));
		const auto Before = Read(T);
		const int64 Owned = Before.Owned.FindRef(Node), Paid = Before.Purchased.FindRef(Node), Cap = Int(*D, TEXT("cap"), 1);
		// A choice that excludes this one stays. Both together would lock the build against every later change.
		if (!Owned && !Until)
			for (const auto& V : Arr(*D, TEXT("excludes")))
				if (Before.Owned.FindRef(V->AsString()))
				{
					if (Policy != TEXT("record_zero")) { C.Where = TEXT("nodes.") + V->AsString(); return C.Fail(TEXT("rank_conflict")); }
					if (!bPreview) { End(T, Source, TEXT("zero")); if (!Settle(T, Before, TEXT("granted"), Source, Node)) return false; }
					C.Output = MakeShared<FRow>();
					C.Output->SetStringField(TEXT("outcome"), TEXT("zero"));
					C.Output->SetNumberField(TEXT("refund"), 0);
					return true;
				}
		if (!Until && AtCap == TEXT("convert_all") && Owned == Cap && Paid) Count = Paid;
		int64 Convert = Until ? 0 : FMath::Max<int64>(0, Owned + Count - Cap);
		const bool bRoom = AtCap == TEXT("wait") && Convert > 0, bInstead = AtCap == TEXT("substitute") && Convert > 0;
		bool bZero = !bRoom && !bInstead && (Convert > Paid || (Convert && AtCap != TEXT("convert") && AtCap != TEXT("convert_all")));
		// More than ever fits would wait for ever.
		if ((bZero && Policy != TEXT("record_zero")) || (bRoom && Count > Cap)) return C.Fail(TEXT("rank_cap"));
		if (bInstead && Arr(A, TEXT("instead")).IsEmpty()) return C.Fail(TEXT("invalid_source"));
		if (bRoom || bInstead || bZero) Convert = 0;
		FPurse Refund;
		FList Candidates;
		if (Convert)
		{
			const auto& List = Arr(*Held(T, Node), TEXT("bought"));
			int64 Left = Convert;
			for (int32 I = List.Num() - 1; I >= 0 && Left > 0; --I)
			{
				const auto& Record = *List[I]->AsObject();
				Left -= Int(Record, TEXT("n"), 1);
				Candidates.Add(MakeShared<FJsonValueString>(LexToString(Int(Record, TEXT("id")))));
				Refund.AddPayment(T, Record);
			}
			if (Left) return C.Fail(TEXT("grouped_purchase"));
			// A deferred source keeps its exact original payments even after somebody bought the rank again.
			if (bRetry && !Same(*MakeShared<FJsonValueArray>(Candidates), *MakeShared<FJsonValueArray>(Arr(*Queued, TEXT("purchases"))))) return C.Fail(TEXT("conversion_changed"));
		}
		const int64 Main = Refund.Shown(T);
		bool bFits = true;
		if (!TakesAll(T, Refund, bFits)) return false;
		const bool bDeferred = !bFits && Policy == TEXT("defer"), bReserve = Refund.Any() && Policy == TEXT("reserve");
		if (!bFits && Policy == TEXT("pay")) return C.Fail(TEXT("refund_blocked"));
		bZero |= !bFits && Policy == TEXT("record_zero");
		const bool bApply = !bDeferred && !bZero && !bRoom && !bInstead;
		const FString Outcome = bZero ? TEXT("zero") : bRoom ? TEXT("waiting") : bInstead ? TEXT("substituted") : bDeferred ? TEXT("deferred") : bReserve ? TEXT("reserved") : TEXT("granted");
		if (!bPreview)
		{
			if (bApply && Convert)
			{
				FPurse Taken;
				FList Records;
				if (!Retire(T, Node, int32(Convert), Taken, Records)) return false;
				Remember(T, TEXT("converted"), Records);
				for (const auto& Sum : Refund.Sums)
				{
					if (bReserve) Owe(T, Source, Sum);
					else if (!Wallet(T, Sum.Currency, Sum.Amount, Sum.Payer)) return false;
				}
			}
			if (bZero || bInstead) End(T, Source, Outcome);
			else
			{
				auto G = MakeShared<FRow>();
				G->SetNumberField(TEXT("count"), bApply ? Count : 0);
				G->SetStringField(TEXT("outcome"), Outcome);
				if (Main) G->SetNumberField(TEXT("refund"), Main);
				if (Until) { G->SetNumberField(TEXT("until"), Until); WakeBy(T, Until); }
				if (!bApply)
				{
					G->SetBoolField(TEXT("pending"), true);
					G->SetNumberField(TEXT("proposed"), Count);
					G->SetStringField(TEXT("waits"), bRoom ? TEXT("room") : TEXT("refund"));
					if (!bRoom) G->SetArrayField(TEXT("purchases"), Candidates);
				}
				Ensure(Hold(T, Node), TEXT("granted")).SetObjectField(Source, G);
				Index(T, Source, MakeShared<FJsonValueString>(Node));
			}
			if (bInstead && !PerformAsked(T, A, TEXT("instead"), Node, Owned)) return false;
			if (!Settle(T, Before, TEXT("granted"), Source, Node)) return false;
		}
		const int64 Temporary = Before.Temporary.FindRef(Node), Won = bApply ? Count - Convert : 0;
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("outcome"), Outcome);
		C.Output->SetNumberField(TEXT("refund"), bZero ? 0 : Main);
		C.Output->SetArrayField(TEXT("purchases"), Candidates);
		C.Output->SetNumberField(TEXT("owned_before"), Owned);
		C.Output->SetNumberField(TEXT("owned_after"), Owned + (Until ? 0 : Won));
		C.Output->SetNumberField(TEXT("effective_before"), FMath::Min(Cap, Owned + Temporary));
		C.Output->SetNumberField(TEXT("effective_after"), FMath::Min(Cap, Owned + Temporary + Won));
		if (Until) C.Output->SetNumberField(TEXT("after_expiry"), FMath::Min(Cap, Owned + Temporary));
		if (!bPreview) return C.Error.IsEmpty();
		// What the next rank costs before and after. A conversion makes it cheaper at the same rank.
		for (const bool bAfter : {false, true})
		{
			FBuild Build = Before;
			if (bAfter && bApply)
			{
				if (!Until) Build.Owned.FindOrAdd(Node) += int32(Won);
				int32& Counted = Build.Paid.FindOrAdd(Str(*D, TEXT("category")));
				Counted = FMath::Max(0, Counted - int32(Convert));
			}
			FPlan Plan;
			if (Build.Owned.FindRef(Node) >= Cap) continue;
			if (!Compile(T, Build, {Node}, Plan)) return false;
			C.Output->SetNumberField(bAfter ? TEXT("price_after") : TEXT("price_before"), FWalk(Plan.Puzzle).Cost(Plan.Index[Node]).V[0]);
		}
		return C.Error.IsEmpty();
	}

	static bool Revoke(const FTrack& T, const FString& Source)
	{
		FString Node;
		if (!Id(Source) || !GrantOf(T, Source, &Node)) return T.C.Fail(TEXT("unknown_source"));
		const auto Before = Read(T);
		Ensure(Hold(T, Node), TEXT("granted")).RemoveField(Source);
		End(T, Source, TEXT("revoked"));
		Trim(T, Node);
		return Settle(T, Before, TEXT("revoked"), Source, Node);
	}

	static bool ClaimRefund(const FTrack& T, const FString& Source)
	{
		auto& C = T.C;
		const auto* Row = Id(Source) ? Find(C, TEXT("refunds"), T.Under(Source)) : nullptr;
		const FPurse Owed = Row ? OwedTo(*Row) : FPurse();
		if (!Owed.Any()) return C.Fail(TEXT("no_refund"));
		FList Foreign;
		for (const auto& V : Arr(*Row, TEXT("owed"))) if (Bool(*V->AsObject(), TEXT("foreign"))) Foreign.Add(V);
		for (const auto& Sum : Owed.Sums) if (!Wallet(T, Sum.Currency, Sum.Amount, Sum.Payer)) return false;
		if (Foreign.Num()) Edit(C, TEXT("refunds"), T.Under(Source)).SetArrayField(TEXT("owed"), Foreign);
		else Drop(C, TEXT("refunds"), T.Under(Source));
		FString Node;
		if (GrantOf(T, Source, &Node)) Ensure(Ensure(Hold(T, Node), TEXT("granted")), Source).SetStringField(TEXT("outcome"), TEXT("granted"));
		Notify(T, TEXT("claim_settled"), Source, Owed.Shown(T));
		return C.Error.IsEmpty();
	}

	// ---- Reset

	static bool Reset(const FTrack& T, const FRow& A, bool bApply)
	{
		auto& C = T.C;
		if (!OptionalFields(A, EJson::Boolean, {TEXT("cascade")}) || !OptionalIds(A, {TEXT("stranded")}) || !A.HasTypedField<EJson::Array>(TEXT("remove"))) return C.Fail(TEXT("reset_blocked"));
		const FString Rule = Str(A, TEXT("stranded"), Bool(A, TEXT("cascade")) ? TEXT("cascade") : Suspends(T) ? TEXT("keep") : TEXT("refuse"));
		if (Rule != TEXT("cascade") && Rule != TEXT("keep") && Rule != TEXT("refuse")) return C.Fail(TEXT("reset_blocked"));
		const auto Before = Read(T);
		const auto Lost = Strandings(T, Before);
		FPurse Paid;
		FList Records, Removed;
		TSet<FString> Named;
		int64 Ranks = 0;
		auto Take = [&](const FString& Node, int32 Count)
		{
			const int32 Have = FMath::Min(Count, Bought(T, Node));
			for (int32 I = 0; I < Have; ++I) Removed.Add(MakeShared<FJsonValueString>(Node));
			Ranks += Have;
			return Retire(T, Node, Count, Paid, Records);
		};
		for (const auto& V : Arr(A, TEXT("remove")))
		{
			// A whole node, or some of its ranks: the ones that were bought last.
			const auto* Part = AsRow(V);
			const FString Node = Part ? Str(*Part, TEXT("node")) : V && V->Type == EJson::String ? V->AsString() : FString();
			const auto* Def = T.Node(Node);
			const int64 Have = Before.Purchased.FindRef(Node), Count = Part && Part->HasField(TEXT("count")) ? Positive(*Part, TEXT("count")) : Have;
			if (!Def || Bool(*Def, TEXT("protected")) || Named.Contains(Node) || !Have || !Count || Count > Have) return C.Fail(TEXT("reset_blocked"));
			Named.Add(Node);
			if (!Take(Node, int32(Count))) return false;
		}
		if (Named.IsEmpty()) return C.Fail(TEXT("empty_reset"));
		// Only ranks that lose their support through this reset count. What hung in the air before is another matter.
		TArray<FString> Stranded;
		for (int32 Round = 0; Round < 256; ++Round)
		{
			const auto Now = Read(T);
			Stranded.Reset();
			for (const FString& Node : Strandings(T, Now)) if (!Lost.Contains(Node) && Now.Purchased.FindRef(Node)) Stranded.Add(Node);
			Stranded.Sort();
			if (Stranded.IsEmpty() || Rule == TEXT("keep")) break;
			if (Rule == TEXT("refuse")) { C.Where = TEXT("nodes.") + FString::Join(Stranded, TEXT(",")); return C.Fail(TEXT("stranded_rank")); }
			for (const FString& Node : Stranded)
			{
				if (Bool(*T.Node(Node), TEXT("protected"))) { C.Where = TEXT("nodes.") + Node; return C.Fail(TEXT("stranded_rank")); }
				if (!Take(Node, MAX_int32)) return false;
			}
		}
		const int64 Fee = T.Number(TEXT("reset_fee"), 0) * Ranks;
		FPurse Nets = Paid;
		if (Fee) Nets.Add(T.Currency(), T.Payer(), -Fee);
		const int64 Net = Nets.Shown(T), Usual = Nets.Of(T.Currency(), T.Payer());
		const auto ByName = Nets.Named(T);
		const bool bHere = !PaidOutside(T), bSeveral = Nets.Sums.Num() > 1;
		int64 Have = 0;
		if (!bApply && bHere && !Balance(T, T.Currency(), Have)) return false;
		if (bApply && (Int(A, TEXT("net"), MAX_int64) != Net || (bSeveral && (!A.HasField(TEXT("nets")) || !Same(*A.TryGetField(TEXT("nets")), *MakeShared<FJsonValueObject>(ByName)))))) return C.Fail(TEXT("quote_stale"));
		const bool bAffordable = Have + Usual >= 0;
		bool bFits = true;
		if (!bApply && !TakesAll(T, Nets, bFits)) return false;
		// A preview goes the same way on its private copy, so a step that refuses to be undone is known before.
		FString Blocked;
		auto Finish_ = [&]
		{
			for (const auto& Sum : Nets.Sums) if (!Wallet(T, Sum.Currency, Sum.Amount, Sum.Payer)) return false;
			Remember(T, TEXT("reset"), Records);
			return Settle(T, Before, TEXT("reset"));
		};
		if (bApply) { if (!Finish_()) return false; }
		else if (bAffordable && bFits) { C.Attempt(Finish_, Blocked); C.Where.Reset(); }
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("net"), Net);
		C.Output->SetArrayField(TEXT("removed"), Removed);
		C.Output->SetNumberField(TEXT("fee"), Fee);
		C.Output->SetNumberField(TEXT("refund"), Paid.Shown(T));
		if (bSeveral || !ByName->HasField(T.Currency())) C.Output->SetObjectField(TEXT("nets"), ByName);
		if (Stranded.Num()) C.Output->SetArrayField(TEXT("stranded_ranks"), NameList(Stranded));
		if (!bApply)
		{
			if (bHere) C.Output->SetNumberField(TEXT("balance_after"), Have + Usual);
			C.Output->SetBoolField(TEXT("affordable"), bAffordable);
			C.Output->SetBoolField(TEXT("fits"), bFits);
			if (!Blocked.IsEmpty()) C.Output->SetStringField(TEXT("blocked"), Blocked);
		}
		return C.Error.IsEmpty();
	}
	/** The same work on a private copy. A refusal names the ranks that stand in the way. */
	static bool PreviewReset(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		FESGContext Trial;
		Trial.Root = Share(*C.Root);
		Trial.Issuer = C.Issuer;
		Trial.Scope = C.Scope;
		Trial.Now = C.Now;
		Trial.Module = TEXT("progression");
		FTrack Copy(Trial);
		Copy.Load(T.Key);
		Copy.Change().SetBoolField(TEXT("writing"), true);
		if (Reset(Copy, A, false))
		{
			C.Output = Trial.Output;
			if (!MaySee(T, T.Currency())) C.Output->RemoveField(TEXT("balance_after"));
			return true;
		}
		C.Where = Trial.Where;
		return C.Fail(Trial.Error);
	}

	// ---- Operations

	static bool ReadRank(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Node = Str(A, TEXT("node")), Source = Str(A, TEXT("source")), Basis = Str(A, TEXT("basis"), TEXT("owned"));
		if (!T.Node(Node)) return C.Fail(TEXT("unknown_rank"));
		if (!OptionalIds(A, {TEXT("basis"),TEXT("source")}) || (Basis != TEXT("owned") && Basis != TEXT("purchased") && Basis != TEXT("effective"))) return C.Fail(TEXT("unknown_basis"));
		const auto Build = Read(T);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("purchased"), Build.Purchased.FindRef(Node));
		C.Output->SetNumberField(TEXT("owned"), Build.Owned.FindRef(Node));
		C.Output->SetNumberField(TEXT("effective"), Effective(T, Build, Suspends(T) ? Strandings(T, Build) : TSet<FString>(), Node));
		C.Output->SetNumberField(TEXT("rank"), Int(*C.Output, Basis));
		C.Output->SetNumberField(TEXT("temporary"), Build.Temporary.FindRef(Node));
		if (Build.Expiry != MAX_int64) C.Output->SetNumberField(TEXT("refresh_at"), Build.Expiry);
		if (Source.IsEmpty()) return true;
		FString Place;
		const auto* G = GrantOf(T, Source, &Place);
		const auto Over = G ? nullptr : SourceOf(T, Source);
		if ((G && Place != Node) || (!G && (!Over || Over->Type != EJson::Object))) return C.Fail(TEXT("unknown_source"));
		const bool bExpired = G && Int(*G, TEXT("until")) && C.Now >= Int(*G, TEXT("until"));
		C.Output->SetStringField(TEXT("source_status"), !G ? Str(*Over->AsObject(), TEXT("o")) : bExpired ? FString(TEXT("expired")) : Str(*G, TEXT("outcome"), TEXT("granted")));
		const auto* Owed = Find(C, TEXT("refunds"), T.Under(Source));
		C.Output->SetNumberField(TEXT("pending_refund"), Owed ? OwedTo(*Owed).Shown(T) : 0);
		return true;
	}

	static bool Reprice(const FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const FString Node = Str(A, TEXT("node"));
		if (Restricted(C)) return C.Fail(TEXT("host_only"));
		const auto* Def = T.Node(Node);
		if (!Def) return C.Fail(TEXT("unknown_rank"));
		auto Next = Clone(*Def);
		bool bChanged = false;
		for (const TCHAR* Field : {TEXT("price"),TEXT("increase"),TEXT("rank_step")})
		{
			if (!A.HasField(Field)) continue;
			const int64 Value = Int(A, Field, -1);
			if (Value < 0 || Value > 1000000) return C.Fail(TEXT("invalid_price"));
			if (Value == Int(*Next, Field)) continue;
			bChanged = true;
			// What the author wrote stays beside it, or the game could not install its tree at the next start.
			auto& Authored = Ensure(*Next, TEXT("authored"));
			if (!Authored.HasField(Field)) Authored.SetNumberField(Field, Int(*Next, Field, -1));
			Next->SetNumberField(Field, Value);
		}
		if (!bChanged) return C.Fail(TEXT("unchanged_price"));
		for (const FString& Key : Keys(C, TEXT("nodes"), T.Tree + TEXT("/") + LexToString(T.Version) + TEXT("/")))
			if (Find(C, TEXT("nodes"), Key)->HasField(Node)) Edit(C, TEXT("nodes"), Key).SetObjectField(Node, Next);
		Notify(T, TEXT("rank_repriced"), Node, Int(*Next, TEXT("price")));
		return C.Error.IsEmpty();
	}

	bool Begin(const FTrack& T, const FRow& A, bool bRevision, bool bAway)
	{
		auto& C = T.C;
		const auto& Row = T.Row();
		if (!bAway && Bool(Row, TEXT("away"))) return C.Fail(TEXT("track_away"));
		// Steps of an author act on the track as it is. A guest always says what the decision was made on.
		if (bRevision && (A.HasField(TEXT("revision")) || Restricted(C)) && Int(A, TEXT("revision"), -1) != Int(Row, TEXT("revision"))) return C.Fail(TEXT("quote_stale"));
		// An authored step of a purchase cannot buy on the same track again.
		if (Bool(Row, TEXT("writing"))) return C.Fail(TEXT("track_busy"));
		T.Change().SetBoolField(TEXT("writing"), true);
		int32 Settled = 0;
		return SettleEnds(T, Settled);
	}
	bool Finish(const FTrack& T, bool bWrite)
	{
		auto& C = T.C;
		if (bWrite)
		{
			auto& Row = T.Change();
			Row.RemoveField(TEXT("writing"));
			Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
		}
		C.Output->SetNumberField(TEXT("revision"), Int(T.Row(), TEXT("revision")));
		C.Output->SetNumberField(TEXT("catalog_version"), T.Version);
		C.Output->SetNumberField(TEXT("generation"), Int(T.Row(), TEXT("generation")));
		return C.Error.IsEmpty();
	}

	enum class ERank : uint8 { Rank, Quote, PreviewReset, PreviewGrant, Buy, Reset, Refund, Grant, Revoke, RetryGrant, Reprice, Migrate, Order };
	/** The track of an order was closed while the service still worked on it. Whatever it has taken goes back. */
	static bool SettleOrphan(FESGContext& C, const FRow& A, bool& bFound)
	{
		const FString Name = Str(A, TEXT("track")), Of = Str(A, TEXT("of")), State = Str(A, TEXT("state")), Order = LexToString(Int(A, TEXT("order")));
		bFound = false;
		if (Restricted(C) || !Id(Name) || !OptionalIds(A, {TEXT("of")})) return true;
		for (const FString& Key : {KeyOf(Name, Of.IsEmpty() ? C.Issuer : Of), Name})
		{
			const FString Place = Key + TEXT("/") + Order;
			const auto* Row = Find(C, TEXT("orders"), Place);
			if (!Row || Str(*Row, TEXT("state")) != TEXT("closed") || (A.HasField(TEXT("delivery")) && Str(A, TEXT("delivery")) != Str(*Row, TEXT("delivery")))) continue;
			bFound = true;
			if (State != TEXT("reserved")) Drop(C, TEXT("orders"), Place);
			C.Output = MakeShared<FRow>();
			C.Output->SetStringField(TEXT("outcome"), State == TEXT("captured") ? TEXT("compensate") : State == TEXT("reserved") ? TEXT("release") : TEXT("refused"));
			for (const TCHAR* Field : {TEXT("revision"),TEXT("catalog_version"),TEXT("generation")}) C.Output->SetNumberField(Field, 0);
			return true;
		}
		return true;
	}
	template<ERank Op>
	static bool ActOn(FTrack& T, const FRow& Asked);
	template<ERank Op>
	static bool Act(FESGContext& C, const FRow& Asked)
	{
		constexpr bool bRead = Op <= ERank::PreviewGrant;
		constexpr ERight Right = Op == ERank::Rank ? ERight::See : bRead ? ERight::Act : Op <= ERank::Refund ? ERight::Spend : ERight::Produce;
		if constexpr (Op == ERank::Order)
		{
			bool bFound = false;
			if (!SettleOrphan(C, Asked, bFound) || bFound) return C.Error.IsEmpty();
		}
		if constexpr (bRead) return Ask(C, Asked, Right, [&](FTrack& T) { return ActOn<Op>(T, Asked); });
		else
		{
			FTrack T(C);
			return LocateOrOpen(C, Asked, T, Right) && ActOn<Op>(T, Asked);
		}
	}
	template<ERank Op>
	static bool ActOn(FTrack& T, const FRow& Asked)
	{
		constexpr bool bRead = Op <= ERank::PreviewGrant;
		FESGContext& C = T.C;
		FRow Room;
		const auto& A = WithNewNames(T, Asked, Room);
		const bool bGiven = Op == ERank::Revoke && Id(Str(A, TEXT("source"))) && GrantOf(T, Str(A, TEXT("source")));
		// A recorded quote names its own terms. Every other change names the revision it was decided on.
		if (!bRead && !Begin(T, A, Op != ERank::Order && !(Op == ERank::Buy && A.HasField(TEXT("quote"))), Op == ERank::Order)) return false;
		C.Output = MakeShared<FRow>();
		const FString Source = Str(A, TEXT("source"));
		bool bDone = false;
		if constexpr (Op == ERank::Rank) bDone = ReadRank(T, A);
		else if constexpr (Op == ERank::Quote) bDone = Quote(T, A);
		else if constexpr (Op == ERank::PreviewReset) bDone = PreviewReset(T, A);
		else if constexpr (Op == ERank::PreviewGrant) bDone = Grant(T, A, true);
		else if constexpr (Op == ERank::Buy) bDone = Purchase(T, A);
		else if constexpr (Op == ERank::Reset) bDone = Reset(T, A, true);
		else if constexpr (Op == ERank::Refund) bDone = ClaimRefund(T, Source);
		else if constexpr (Op == ERank::Grant) bDone = Grant(T, A, false);
		else if constexpr (Op == ERank::Revoke) bDone = (bGiven && !GrantOf(T, Source)) || Revoke(T, Source); // It may just have ended by itself.
		else if constexpr (Op == ERank::RetryGrant) bDone = Id(Source) ? Grant(T, A, false, Source) : C.Fail(TEXT("conversion_changed"));
		else if constexpr (Op == ERank::Reprice) bDone = Reprice(T, A);
		else if constexpr (Op == ERank::Order) bDone = SettleOrder(T, A);
		else if constexpr (Op == ERank::Migrate)
		{
			bDone = Migrate(T, A);
			C.Output = MakeShared<FRow>();
			if (bDone) Notify(T, TEXT("track_migrated"), T.Name(), T.Version);
		}
		return bDone && C.Error.IsEmpty() && Finish(T, !bRead);
	}
}

void RegisterESGProgressionRanks()
{
	using namespace ESG::Progression;
	// A host may send a whole answer back as its next step: a quote as the purchase, a preview as the grant or reset, a
	// rank as the refund. So these operations accept every field of that answer, such as "affordable", and do not read
	// those that only describe the moment of the question. Tools/test_answers.py holds the pairs.
	FESGContext::Register(TEXT("progression"), TEXT("progression_rank"), &Act<ERank::Rank>, TEXT("live track:id node:id of:id? host:bool? basis:owned|purchased|effective? source:id? > rank:int purchased:int owned:int effective:int temporary:int refresh_at:int? source_status:id? pending_refund:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_quote"), &Act<ERank::Quote>, TEXT("ask track:id of:id? node:id? rank:count? path:array? budget:count? affordable_only:bool? record:bool? simulate:bool? > path:array costs:array total:int balance_after:int? affordable:bool? expires:int start:id? totals:object? alternatives:array? benefits:array? blocked:text? blocked_step:int? quote:id? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_buy"), &Act<ERank::Buy>, TEXT("track:id of:id? revision:int? path:array? total:int? totals:object? costs:array? expires:int? quote:id? affordable:bool? balance_after:int? start:id? alternatives:array? benefits:array? blocked:text? blocked_step:int? catalog_version:int? generation:int? > path:array costs:array total:int totals:object? balance_after:int? affordable:bool? expires:int order:int? delivery:id? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_order"), &Act<ERank::Order>, TEXT("host track:id of:id? order:count delivery:id? state:reserved|captured|refused payer:id? currency:id? path:array? costs:array? total:int? totals:object? balance_after:int? affordable:bool? expires:int? revision:int? catalog_version:int? generation:int? > outcome:id revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_migrate"), &Act<ERank::Migrate>, TEXT("track:id of:id? revision:int? tree:id? catalog_version:count? renames:object? nodes:object? removed:object? entries:object? over_cap:refuse|refund? stranded:refuse|refund|keep? currency:id? wallet_cap:int? reset_fee:int? metrics:object? collections:object? prices:track|holder? weights:object? price_policy:id? price_policy_version:count? when_stranded:refuse|suspend? > catalog_version:int revision:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_reprice"), &Act<ERank::Reprice>, TEXT("host track:id of:id? revision:int? node:id price:int? increase:int? rank_step:int? > revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_grant"), &Act<ERank::Grant>, TEXT("track:id of:id? revision:int? node:id source:id count:count? until:int? at_cap:refuse|convert|convert_all|wait|substitute? refund_policy:pay|reserve|defer|record_zero? reserve:bool? instead:steps? outcome:id? refund:int? purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? price_before:int? price_after:int? catalog_version:int? generation:int? > outcome:id refund:int purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_preview_grant"), &Act<ERank::PreviewGrant>, TEXT("ask track:id of:id? node:id source:id count:count? until:int? at_cap:refuse|convert|convert_all|wait|substitute? refund_policy:pay|reserve|defer|record_zero? reserve:bool? instead:steps? > outcome:id refund:int purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? price_before:int? price_after:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_retry_grant"), &Act<ERank::RetryGrant>, TEXT("track:id of:id? revision:int? source:id rank:int? purchased:int? owned:int? effective:int? temporary:int? refresh_at:int? source_status:id? pending_refund:int? catalog_version:int? generation:int? outcome:id? refund:int? purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? > outcome:id refund:int purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_revoke"), &Act<ERank::Revoke>, TEXT("track:id of:id? revision:int? source:id rank:int? purchased:int? owned:int? effective:int? temporary:int? refresh_at:int? source_status:id? pending_refund:int? catalog_version:int? generation:int? outcome:id? refund:int? purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? > revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_refund"), &Act<ERank::Refund>, TEXT("track:id of:id? revision:int? source:id rank:int? purchased:int? owned:int? effective:int? temporary:int? refresh_at:int? source_status:id? pending_refund:int? catalog_version:int? generation:int? outcome:id? refund:int? purchases:array? owned_before:int? owned_after:int? effective_before:int? effective_after:int? after_expiry:int? > revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_preview_reset"), &Act<ERank::PreviewReset>, TEXT("ask track:id of:id? remove:array cascade:bool? stranded:refuse|cascade|keep? > net:int removed:array fee:int refund:int nets:object? stranded_ranks:array? balance_after:int? affordable:bool fits:bool blocked:text? revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_reset"), &Act<ERank::Reset>, TEXT("track:id of:id? revision:int? remove:array cascade:bool? stranded:refuse|cascade|keep? net:int nets:object? removed:array? fee:int? refund:int? stranded_ranks:array? balance_after:int? affordable:bool? fits:bool? blocked:text? catalog_version:int? generation:int? > net:int removed:array fee:int refund:int nets:object? stranded_ranks:array? revision:int catalog_version:int generation:int"));
}
