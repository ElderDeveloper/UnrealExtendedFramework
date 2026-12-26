// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGContext.h"

#include "ESGWorld.h"
#include "ESGValidation.h"
#include "ESGProgressionCollections.h"
#include "Misc/ScopeExit.h"

namespace ESG::Progression
{
	using namespace ESG::World;
	using FRanks = TMap<FString, int32>;

	struct FBuild
	{
		FRanks Purchased, Owned, Temporary, PriceCounts;
		int64 Expiry = MAX_int64;
		void Add(const FString& Key, const FRow& Def, int64 Paid)
		{
			++Owned.FindOrAdd(Key);
			++Purchased.FindOrAdd(Key);
			if (Paid > 0) ++PriceCounts.FindOrAdd(Str(Def, TEXT("category")));
		}
	};

	static FBuild Read(FRow& S, int64 Now)
	{
		FBuild Build;
		if (const auto* Prior = Obj(S, TEXT("paid_before")))
			for (const auto& Pair : Prior->Values)
				Build.PriceCounts.Add(Pair.Key, static_cast<int32>(Int(*Prior, Pair.Key)));
		const auto& Nodes = Ensure(S, TEXT("nodes"));
		for (const auto& Pair : Ensure(S, TEXT("purchases")).Values)
		{
			const auto& Record = *AsRow(Pair.Value);
			const FString Name = Str(Record, TEXT("node"));
			if (!Record.HasField(TEXT("retired"))) Build.Add(Name, *Obj(Nodes, Name), Int(Record, TEXT("paid")));
		}
		for (const auto& Pair : Ensure(S, TEXT("grants")).Values)
		{
			const auto& Grant = *AsRow(Pair.Value);
			const int64 Until = Int(Grant, TEXT("until"));
			if (Bool(Grant, TEXT("revoked")) || Bool(Grant, TEXT("pending")) || (Until && Now >= Until)) continue;
			if (Until) Build.Expiry = FMath::Min(Build.Expiry, Until);
			auto& Map = Until ? Build.Temporary : Build.Owned;
			int32& Count = Map.FindOrAdd(Str(Grant, TEXT("node")));
			Count = FMath::Min(256, Count + static_cast<int32>(Int(Grant, TEXT("count"))));
		}
		return Build;
	}

	static bool Access(const FRow& Def, const FRanks& Owned)
	{
		if (const auto* Gates = Obj(Def, TEXT("requires")))
			for (const auto& Pair : Gates->Values)
				if (Owned.FindRef(Pair.Key) < Int(*Gates, Pair.Key)) return false;
		if (Bool(Def, TEXT("entry"))) return true;
		int32 Links = 0;
		for (const auto& V : Arr(Def, TEXT("from")))
			Links += Owned.FindRef(V->AsString()) > 0;
		return Links >= Int(Def, TEXT("neighbors"), 1);
	}

	static int64 Price(const FRow& Def, const FString& Name, const FBuild& Build)
	{
		if (Build.Owned.FindRef(Name) >= Int(Def, TEXT("cap"), 1) || !Access(Def, Build.Owned)) return -1;
		if (const auto* Gates = Obj(Def, TEXT("effective_requires")))
			for (const auto& Gate : Gates->Values)
				if (Build.Owned.FindRef(Gate.Key) + Build.Temporary.FindRef(Gate.Key) < Int(*Gates, Gate.Key)) return -1;
		for (const auto& V : Arr(Def, TEXT("excludes"))) if (Build.Owned.FindRef(V->AsString())) return -1;
		return Int(Def, TEXT("price")) + Int(Def, TEXT("increase")) * Build.PriceCounts.FindRef(Str(Def, TEXT("category")))
			+ Int(Def, TEXT("rank_step")) * Build.Owned.FindRef(Name);
	}

	struct FRoute
	{
		int64 Total = 0;
		FBuild Build;
		TArray<FString> Path;
		TArray<int64> Costs;
		FString Tie;
		bool operator<(const FRoute& Other) const
		{
			if (Total != Other.Total) return Total < Other.Total;
			if (Path.Num() != Other.Path.Num()) return Path.Num() < Other.Path.Num();
			return Tie.Compare(Other.Tie, ESearchCase::CaseSensitive) < 0;
		}
		void Buy(const FString& Name, const FRow& Def, int64 Cost)
		{
			Build.Add(Name, Def, Cost);
			Total += Cost;
			Path.Add(Name);
			Costs.Add(Cost);
			Tie += Name + TEXT("!");
		}
		int64 Units() const
		{
			return 1 + Path.Num() + Build.Owned.Num() + Build.Temporary.Num() + Build.Purchased.Num() + Build.PriceCounts.Num();
		}
	};

	static bool Route(FESGContext& C, const FRow& A, FRow& S, FRoute& Result)
	{
		const auto& Nodes = Ensure(S, TEXT("nodes"));
		Result.Build = Read(S, C.Now);
		if (A.HasField(TEXT("path")))
		{
			const auto& Path = Arr(A, TEXT("path"));
			if (Path.IsEmpty() || Path.Num() > 64) return C.Fail(TEXT("invalid_path"));
			for (const auto& V : Path)
			{
				const auto* Def = V->Type == EJson::String ? Obj(Nodes, V->AsString()) : nullptr;
				if (!Def) return C.Fail(TEXT("unknown_rank"));
				const int64 Cost = Price(*Def, V->AsString(), Result.Build);
				if (Cost < 0) return C.Fail(TEXT("rank_blocked"));
				Result.Buy(V->AsString(), *Def, Cost);
			}
			return true;
		}

		// Dijkstra over acquired rank vectors. Category prices make a node-only distance unsound.
		const FString Target = Str(A, TEXT("node"));
		const auto* Goal = Obj(Nodes, Target);
		if (!Goal) return C.Fail(TEXT("unknown_rank"));
		const int64 Required = Int(A, TEXT("rank"), Result.Build.Owned.FindRef(Target) + 1);
		if (Required <= Result.Build.Owned.FindRef(Target) || Required > Int(*Goal, TEXT("cap"), 1)) return C.Fail(TEXT("rank_blocked"));
		// With nonnegative increases, unrelated purchases can never improve a route.
		// Restrict the frontier to the destination's reverse dependency closure.
		TSet<FString> Relevant;
		TArray<FString> Names{Target};
		const FString Category = Str(*Goal, TEXT("category"));
		bool bSimple = Required == 1;
		TMap<FString, TArray<FString>> NextByNode;
		Relevant.Add(Target);
		auto Include = [&](const FString& Name)
		{
			if (Relevant.Contains(Name)) return;
			Relevant.Add(Name);
			Names.Add(Name);
		};
		for (int32 I = 0; I < Names.Num(); ++I)
		{
			const auto& D = *Obj(Nodes, Names[I]);
			bSimple &= Str(D, TEXT("category")) == Category && Int(D, TEXT("neighbors"), 1) == 1 &&
				!D.HasField(TEXT("requires")) && !D.HasField(TEXT("effective_requires")) && Arr(D, TEXT("excludes")).IsEmpty();
			if (!Bool(D, TEXT("entry")))
				for (const auto& V : Arr(D, TEXT("from")))
				{
					NextByNode.FindOrAdd(V->AsString()).Add(Names[I]);
					Include(V->AsString());
				}
			for (const TCHAR* Field : {TEXT("requires"), TEXT("effective_requires")})
				if (const auto* Gates = Obj(D, Field))
					for (const auto& Gate : Gates->Values) Include(Gate.Key);
		}
		Names.Sort();
		int64 Remaining = Positive(A, TEXT("budget"), 4096, 16384);
		TArray<FRoute> Queue;
		TSet<FString> Visited;
		int64 QueueUnits = Result.Units();
		Queue.HeapPush(Result);
		while (!Queue.IsEmpty())
		{
			FRoute Current;
			Queue.HeapPop(Current);
			QueueUnits -= Current.Units();
			if (Current.Build.Owned.FindRef(Target) >= Required)
			{
				Result = MoveTemp(Current);
				return true;
			}
			// For one category and alternative single links all necessary purchases
			// form a path. Repeating a node adds a nonnegative cycle and cannot help.
			// Future prices depend only on the number of paid steps. Free links stay
			// in the same layer. Compound gates retain the full acquisition vector.
			FString StateKey;
			const TArray<FString>* Options = &Names;
			if (bSimple && !Current.Path.IsEmpty())
			{
				StateKey = Current.Path.Last() + TEXT("|") + LexToString(Current.Build.PriceCounts.FindRef(Category));
				Options = NextByNode.Find(Current.Path.Last());
				if (!Options) continue;
			}
			else
			{
				TArray<FString> Sorted = Current.Path;
				Sorted.Sort();
				StateKey = FString::Join(Sorted, TEXT("|"));
				TArray<FString> Categories;
				Current.Build.PriceCounts.GenerateKeyArray(Categories);
				Categories.Sort();
				for (const auto& Key : Categories)
					StateKey += TEXT("!") + Key + TEXT("=") + LexToString(Current.Build.PriceCounts[Key]);
			}
			if (Visited.Contains(StateKey)) continue;
			Visited.Add(StateKey);
			if (Current.Path.Num() >= 64) return C.Fail(TEXT("search_budget"));
			for (const auto& Name : *Options)
			{
				if (bSimple && Current.Build.Owned.FindRef(Name)) continue;
				const auto& D = *Obj(Nodes, Name);
				const int64 Cost = Price(D, Name, Current.Build);
				if (Cost < 0) continue;
				if (--Remaining < 0) return C.Fail(TEXT("search_budget"));
				FRoute Next = Current;
				Next.Buy(Name, D, Cost);
				QueueUnits += Next.Units();
				if (QueueUnits > 262144) return C.Fail(TEXT("search_budget"));
				Queue.HeapPush(MoveTemp(Next));
			}
		}
		return C.Fail(TEXT("unreachable"));
	}

	static bool Wallet(FESGContext& C, FRow& S, int64 Delta)
	{
		if (!Delta) return true;
		FRow Change;
		Change.SetStringField(TEXT("do"), TEXT("rule_change"));
		Change.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Change.SetStringField(TEXT("key"), Str(S, TEXT("currency")));
		Change.SetNumberField(TEXT("amount"), Delta);
		if (Delta > 0 && S.HasField(TEXT("wallet_cap"))) Change.SetNumberField(TEXT("max"), Int(S, TEXT("wallet_cap")));
		return C.Run(TEXT("rule_change"), Change);
	}

	static void Notify(FESGContext& C, const FRow& S, const FString& Event, const FString& Name, int64 Amount,
		const FString& Season = {})
	{
		FRow Payload;
		Payload.SetStringField(TEXT("track"), Str(S, TEXT("track")));
		Payload.SetStringField(TEXT("subject"), Name);
		Payload.SetNumberField(TEXT("amount"), Amount);
		if (!Season.IsEmpty()) Payload.SetStringField(TEXT("season"), Season);
		C.Emit(Event, Payload);
	}

	// The host supplies a contiguous stream of qualifying occurrences for the track.
	// Closing an earning window leaves its frozen payout terms with the original owner.
	static bool StartSeason(FESGContext& C, FRow& S, const FRow* Spec, int64 First)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
		if (!Spec || !Id(Str(*Spec, TEXT("id"))) || Str(*Spec, TEXT("late")) != TEXT("reject") ||
			Int(*Spec, TEXT("ends_at"), -1) < First) return C.Fail(TEXT("invalid_season"));
		const FString IdKey = Str(*Spec, TEXT("id"));
		auto& All = Ensure(S, TEXT("seasons"));
		if (All.HasField(IdKey)) return C.Fail(TEXT("season_reused"));
		auto& Window = Ensure(All, IdKey);
		Window.SetNumberField(TEXT("starts_at"), First);
		Window.SetNumberField(TEXT("ends_at"), Int(*Spec, TEXT("ends_at")));
		Window.SetStringField(TEXT("late"), TEXT("reject"));
		S.SetStringField(TEXT("season"), IdKey);
		return true;
	}

	static bool Season(FESGContext& C, FRow& S, const FRow& A, bool bClose)
	{
		const FString Key = Str(A, TEXT("season"));
		auto& Seasons = Ensure(S, TEXT("seasons"));
		if (!Obj(Seasons, Key)) return C.Fail(TEXT("unknown_season"));
		auto& W = Ensure(Seasons, Key);
		const int64 End = Int(W, TEXT("ends_at")), Through = Int(W, TEXT("through"));
		if (bClose)
		{
			if (Key != Str(S, TEXT("season"))) return C.Fail(TEXT("season_closed"));
			if (C.Now <= End) return C.Fail(TEXT("season_active"));
			if (Int(A, TEXT("through"), -1) != Through) return C.Fail(TEXT("season_gap"));
			if (!StartSeason(C, S, Obj(A, TEXT("next")), End + 1)) return false;
			W.SetBoolField(TEXT("closed"), true);
			Notify(C, S, TEXT("season_closed"), Key, Through, Key);
			C.Output->SetStringField(TEXT("next"), Str(S, TEXT("season")));
		}
		C.Output->SetStringField(TEXT("season"), Key);
		C.Output->SetBoolField(TEXT("closed"), Bool(W, TEXT("closed")));
		C.Output->SetNumberField(TEXT("starts_at"), Int(W, TEXT("starts_at")));
		C.Output->SetNumberField(TEXT("ends_at"), End);
		C.Output->SetNumberField(TEXT("through"), Through);
		if (A.HasField(TEXT("metric")))
		{
			const FString Metric = Str(A, TEXT("metric"));
			const auto* Metrics = Obj(S, TEXT("metrics"));
			if (!Metrics || !Metrics->HasField(Metric)) return C.Fail(TEXT("unknown_metric"));
			const auto* Meters = Obj(W, TEXT("meters"));
			const auto* Meter = Meters ? Obj(*Meters, Metric) : nullptr;
			const auto* Pending = Meter ? Obj(*Meter, TEXT("pending")) : nullptr;
			C.Output->SetNumberField(TEXT("current"), Meter ? Int(*Meter, TEXT("current")) : 0);
			C.Output->SetNumberField(TEXT("peak"), Meter ? Int(*Meter, TEXT("peak")) : 0);
			C.Output->SetNumberField(TEXT("pending"), Pending ? Pending->Values.Num() : 0);
		}
		return true;
	}

	static bool Open(FESGContext& C, const FRow& A)
	{
		auto& State = C.State(TEXT("progression"));
		const FString Key = Str(A, TEXT("track"));
		const auto* Nodes = Obj(A, TEXT("nodes"));
		if (!Id(Key) || State.HasField(Key) || !Id(Str(A, TEXT("currency"), TEXT("gold"))) || !Nodes || Nodes->Values.Num() > 1024)
			return C.Fail(TEXT("invalid_track"));
		for (const auto& Pair : Nodes->Values)
		{
			const auto* D = AsRow(Pair.Value);
			if (!D || !Id(Pair.Key) || !Positive(*D, TEXT("cap"), 1, 256) || !Positive(*D, TEXT("neighbors"), 1, 1024))
				return C.Fail(TEXT("invalid_rank"));
			if (!OptionalFields(*D, EJson::Boolean, {TEXT("entry"), TEXT("protected"), TEXT("sustain")}) ||
				!OptionalFields(*D, EJson::Array, {TEXT("on_buy"), TEXT("excludes"), TEXT("from")}) ||
				!OptionalFields(*D, EJson::Object, {TEXT("requires"), TEXT("effective_requires")}) || !OptionalIds(*D, {TEXT("category")}))
				return C.Fail(TEXT("invalid_rank"));
			for (const TCHAR* Field : { TEXT("price"), TEXT("increase"), TEXT("rank_step") })
				if (D->HasField(Field) && (Int(*D, Field, -1) < 0 || Int(*D, Field) > 1000000)) return C.Fail(TEXT("invalid_price"));
			for (const TCHAR* Field : { TEXT("from"), TEXT("excludes") })
			{
				TSet<FString> Seen;
				for (const auto& V : Arr(*D, Field))
				{
					if (V->Type != EJson::String || !Nodes->HasField(V->AsString()) || Seen.Contains(V->AsString()))
						return C.Fail(TEXT("invalid_link"));
					Seen.Add(V->AsString());
				}
			}
			for (const TCHAR* Field : {TEXT("requires"), TEXT("effective_requires")})
				if (const auto* Gates = Obj(*D, Field))
					for (const auto& Gate : Gates->Values)
					{
						const auto* Required = Obj(*Nodes, Gate.Key);
						if (!Required || !Positive(*Gates, Gate.Key, 0, Int(*Required, TEXT("cap"), 1))) return C.Fail(TEXT("invalid_gate"));
					}
		}
		if (!OptionalIntegers(A, {TEXT("reset_fee")}, 0, 1000000) || !OptionalIntegers(A, {TEXT("wallet_cap")}, 0))
			return C.Fail(TEXT("invalid_fee"));
		auto& S = Ensure(State, Key);
		S.SetStringField(TEXT("track"), Key);
		S.SetStringField(TEXT("owner"), C.Issuer);
		S.SetStringField(TEXT("currency"), Str(A, TEXT("currency"), TEXT("gold")));
		if (A.HasField(TEXT("wallet_cap"))) S.SetNumberField(TEXT("wallet_cap"), Int(A, TEXT("wallet_cap")));
		if (!DefineCollections(C, S, A)) return false;
		if (A.HasField(TEXT("season")) && !StartSeason(C, S, Obj(A, TEXT("season")), C.Now)) return false;
		if (A.HasField(TEXT("paid_before")))
		{
			const auto* Paid = Obj(A, TEXT("paid_before"));
			if (!Paid) return C.Fail(TEXT("invalid_price"));
			for (const auto& Pair : Paid->Values)
				if (!Id(Pair.Key) || !OptionalIntegers(*Paid, {*Pair.Key}, 0, 1000000)) return C.Fail(TEXT("invalid_price"));
			S.SetObjectField(TEXT("paid_before"), Clone(*Paid));
		}
		S.SetObjectField(TEXT("nodes"), Clone(*Nodes));
		// A one-sided exclusion must be independent of purchase order.
		auto& Stored = Ensure(S, TEXT("nodes"));
		for (const auto& Pair : Nodes->Values)
			for (const auto& V : Arr(*AsRow(Pair.Value), TEXT("excludes")))
			{
				auto& Other = Ensure(Stored, V->AsString());
				auto Opposite = Arr(Other, TEXT("excludes"));
				if (Opposite.ContainsByPredicate([&](const FValue& Link){ return Link->AsString() == Pair.Key; })) continue;
				Opposite.Add(MakeShared<FJsonValueString>(Pair.Key));
				Other.SetArrayField(TEXT("excludes"), Opposite);
			}
		S.SetNumberField(TEXT("reset_fee"), Int(A, TEXT("reset_fee")));
		if (auto* Metrics = Obj(A, TEXT("metrics")))
		{
			for (const auto& Pair : Metrics->Values)
			{
				if (!Id(Pair.Key) || Pair.Value->Type != EJson::Array) return C.Fail(TEXT("invalid_metric"));
				int64 Prev = 0;
				for (const auto& V : Pair.Value->AsArray())
				{
					const auto* Level = AsRow(V);
					if (!Level || Positive(*Level, TEXT("at")) <= Prev) return C.Fail(TEXT("invalid_curve"));
					Prev = Int(*Level, TEXT("at"));
				}
			}
			S.SetObjectField(TEXT("metrics"), Clone(*Metrics));
		}
		return true;
	}

	static bool Purchase(FESGContext& C, const FRow& A, FRow& S, bool bBuy)
	{
		FRoute Result;
		if (!Route(C, A, S, Result)) return false;
		FRow ReadWallet;
		ReadWallet.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		ReadWallet.SetStringField(TEXT("key"), Str(S, TEXT("currency")));
		if (!C.Run(TEXT("rule_read"), ReadWallet)) return false;
		const int64 Balance = Int(*C.Output, TEXT("value"));
		if (!bBuy && Bool(A, TEXT("affordable_only")) && Result.Total > Balance) return C.Fail(TEXT("no_affordable_route"));
		if (bBuy)
		{
			if (!A.HasField(TEXT("path")) || C.Now >= Int(A, TEXT("expires")) || Result.Total != Int(A, TEXT("total"), -1))
				return C.Fail(TEXT("quote_stale"));
			if (A.HasField(TEXT("costs")))
			{
				const auto& Legs = Arr(A, TEXT("costs"));
				if (Legs.Num() != Result.Costs.Num()) return C.Fail(TEXT("quote_stale"));
				for (int32 I = 0; I < Legs.Num(); ++I)
					if (Legs[I]->Type != EJson::Number || Legs[I]->AsNumber() != Result.Costs[I]) return C.Fail(TEXT("quote_stale"));
			}
			if (!Wallet(C, S, -Result.Total)) return false;
		}
		TArray<FValue> Path, Costs;
		for (int32 I = 0; I < Result.Path.Num(); ++I)
		{
			Path.Add(MakeShared<FJsonValueString>(Result.Path[I]));
			Costs.Add(MakeShared<FJsonValueNumber>(Result.Costs[I]));
			if (!bBuy) continue;
			auto& Purchases = Ensure(S, TEXT("purchases"));
			auto& Record = Ensure(Purchases, LexToString(Purchases.Values.Num() + 1));
			Record.SetStringField(TEXT("node"), Result.Path[I]);
			Record.SetNumberField(TEXT("paid"), Result.Costs[I]);
			Record.SetStringField(TEXT("receipt"), C.Request);
			Notify(C, S, TEXT("rank_changed"), Result.Path[I], 1);
			if (!Steps(C, *Obj(Ensure(S, TEXT("nodes")), Result.Path[I]), TEXT("on_buy"))) return false;
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetArrayField(TEXT("path"), Path);
		C.Output->SetArrayField(TEXT("costs"), Costs);
		C.Output->SetNumberField(TEXT("total"), Result.Total);
		C.Output->SetNumberField(TEXT("balance_after"), Balance - Result.Total);
		C.Output->SetBoolField(TEXT("affordable"), Balance >= Result.Total);
		C.Output->SetNumberField(TEXT("expires"), FMath::Min(Result.Build.Expiry, C.Now + 30000));
		return true;
	}

	static void ExpireQueues(FRow& S)
	{
		const auto& Purchases = Ensure(S, TEXT("purchases"));
		for (const auto& Pair : Ensure(S, TEXT("grants")).Values)
		{
			auto& G = *Pair.Value->AsObject();
			if (!Bool(G, TEXT("pending"))) continue;
			for (const auto& Key : Arr(G, TEXT("purchases")))
			{
				const auto* Record = Obj(Purchases, Key->AsString());
				if (Record && !Record->HasField(TEXT("retired"))) continue;
				G.SetBoolField(TEXT("pending"), false);
				G.SetStringField(TEXT("outcome"), TEXT("superseded"));
				break;
			}
		}
	}

	static bool Grant(FESGContext& C, FRow& S, const FRow& A, bool bPreview = false, bool bRetry = false)
	{
		auto& Grants = Ensure(S, TEXT("grants"));
		const FString Source = Str(A, TEXT("source")), Name = Str(A, TEXT("node"));
		const auto* D = Obj(Ensure(S, TEXT("nodes")), Name);
		const int64 Until = Int(A, TEXT("until"));
		int64 Count = Positive(A, TEXT("count"), 1, 256);
		const FString Policy = Str(A, TEXT("refund_policy"), Bool(A, TEXT("reserve")) ? TEXT("reserve") : TEXT("pay"));
		const FString AtCap = Str(A, TEXT("at_cap"), TEXT("refuse"));
		if (!D || !Id(Source) || (Grants.HasField(Source) && !bRetry) || !Count || (Until && Until <= C.Now) ||
			!OptionalIntegers(A, {TEXT("until")}, 0) || !OptionalFields(A, EJson::Boolean, {TEXT("reserve")}) ||
			!OptionalIds(A, {TEXT("refund_policy"), TEXT("at_cap")}) ||
			(Policy != TEXT("reserve") && Policy != TEXT("pay") && Policy != TEXT("defer") && Policy != TEXT("record_zero")) ||
			(AtCap != TEXT("convert") && AtCap != TEXT("convert_all") && AtCap != TEXT("refuse")))
			return C.Fail(TEXT("invalid_source"));
		const auto Before = Read(S, C.Now);
		const int64 Owned = Before.Owned.FindRef(Name), Paid = Before.Purchased.FindRef(Name);
		const int64 Cap = Int(*D, TEXT("cap"), 1);
		if (!Until && AtCap == TEXT("convert_all") && Owned == Cap && Paid) Count = Paid;
		int64 Convert = Until ? 0 : FMath::Max<int64>(0, Owned + Count - Cap);
		bool bZero = Convert > Paid || (Convert && AtCap == TEXT("refuse"));
		if (bZero && Policy != TEXT("record_zero")) return C.Fail(TEXT("rank_cap"));
		int64 Refund = 0;
		TArray<FValue> Candidates;
		auto& Purchases = Ensure(S, TEXT("purchases"));
		// A deferred source keeps its exact original payment IDs even after rebuy.
		if (bRetry)
		{
			Candidates = Arr(A, TEXT("purchases"));
			if (Candidates.Num() != Convert) return C.Fail(TEXT("conversion_changed"));
			for (const auto& Key : Candidates)
			{
				const auto* Record = Obj(Purchases, Key->AsString());
				if (!Record || Record->HasField(TEXT("retired")) || Str(*Record, TEXT("node")) != Name)
					return C.Fail(TEXT("conversion_changed"));
				Refund += Int(*Record, TEXT("paid"));
			}
		}
		else if (!bZero)
		{
			for (int32 I = Purchases.Values.Num(); Candidates.Num() < Convert && I > 0; --I)
			{
				const FString Key = LexToString(I);
				const auto& Record = Ensure(Purchases, Key);
				if (Record.HasField(TEXT("retired")) || Str(Record, TEXT("node")) != Name) continue;
				Candidates.Add(MakeShared<FJsonValueString>(Key));
				Refund += Int(Record, TEXT("paid"));
			}
			if (Candidates.Num() != Convert) return C.Fail(TEXT("missing_purchase"));
		}
		bool bFits = true;
		if (Refund && S.HasField(TEXT("wallet_cap")))
		{
			FRow ReadWallet;
			ReadWallet.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
			ReadWallet.SetStringField(TEXT("key"), Str(S, TEXT("currency")));
			if (!C.Run(TEXT("rule_read"), ReadWallet)) return false;
			bFits = Int(*C.Output, TEXT("value")) + Refund <= Int(S, TEXT("wallet_cap"));
		}
		const bool bPending = !bFits && Policy == TEXT("defer");
		const bool bReserve = Refund && Policy == TEXT("reserve");
		bZero |= !bFits && Policy == TEXT("record_zero");
		const bool bApply = !bPending && !bZero;
		if (!bFits && Policy == TEXT("pay")) return C.Fail(TEXT("refund_blocked"));
		const int64 Temporary = Before.Temporary.FindRef(Name);
		const FString Outcome = bZero ? TEXT("zero") : bPending ? TEXT("deferred") : bReserve ? TEXT("reserved") : TEXT("granted");
		if (bApply && !bPreview)
		{
			for (const auto& Key : Candidates) Ensure(Purchases, Key->AsString()).SetStringField(TEXT("retired"), Source);
			if (bReserve) Ensure(S, TEXT("refunds")).SetNumberField(Source, Refund);
			else if (!Wallet(C, S, Refund)) return false;
		}
		if (!bPreview)
		{
			auto& G = Ensure(Grants, Source);
			G.SetStringField(TEXT("node"), Name);
			G.SetStringField(TEXT("source"), Source);
			G.SetNumberField(TEXT("count"), bApply ? Count : 0);
			G.SetNumberField(TEXT("until"), Until);
			G.SetStringField(TEXT("outcome"), Outcome);
			G.SetBoolField(TEXT("pending"), bPending);
			G.SetNumberField(TEXT("proposed"), Count);
			G.SetNumberField(TEXT("refund"), bZero ? 0 : Refund);
			G.SetArrayField(TEXT("purchases"), Candidates);
			if (bApply) ExpireQueues(S);
			Notify(C, S, !bApply || Convert == Count ? TEXT("rank_source_changed") : TEXT("rank_changed"), Name,
				bApply ? Count - Convert : 0);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("outcome"), Outcome);
		C.Output->SetNumberField(TEXT("refund"), bZero ? 0 : Refund);
		C.Output->SetArrayField(TEXT("purchases"), Candidates);
		C.Output->SetNumberField(TEXT("owned_before"), Owned);
		C.Output->SetNumberField(TEXT("owned_after"), Owned + (bApply && !Until ? Count - Convert : 0));
		C.Output->SetNumberField(TEXT("effective_before"), FMath::Min(Cap, Owned + Temporary));
		C.Output->SetNumberField(TEXT("effective_after"), FMath::Min(Cap, Owned + Temporary + (bApply ? Count - Convert : 0)));
		return true;
	}

	static FRanks SupportedRanks(const FRow& Nodes, const FRanks& Owned)
	{
		FRanks Supported;
		const auto Keys = SortedKeys(Nodes);
		for (int32 Pass = 0; Pass < Keys.Num(); ++Pass)
		{
			const int32 Before = Supported.Num();
			for (const auto& Name : Keys)
			{
				if (!Owned.FindRef(Name) || Supported.Contains(Name)) continue;
				const auto& Def = *Obj(Nodes, Name);
				if (!Bool(Def, TEXT("sustain"), true) || Access(Def, Supported)) Supported.Add(Name, Owned.FindRef(Name));
			}
			if (Before == Supported.Num()) break;
		}
		return Supported;
	}

	static bool ValidateBuild(FESGContext& C, FRow& S)
	{
		const auto Build = Read(S,C.Now);
		const auto& Nodes = Ensure(S,TEXT("nodes"));
		const auto Supported = SupportedRanks(Nodes,Build.Owned);
		for (const auto& Name : SortedKeys(Nodes))
		{
			if (!Build.Owned.FindRef(Name)) continue;
			const auto& Def = *Obj(Nodes,Name);
			if (Build.Owned.FindRef(Name) > Int(Def,TEXT("cap"),1)) return C.Fail(TEXT("rank_over_cap"));
			if (Build.Purchased.FindRef(Name) && !Supported.Contains(Name)) return C.Fail(TEXT("stranded_rank"));
			for (const auto& Excluded : Arr(Def,TEXT("excludes")))
				if (Build.Owned.FindRef(Excluded->AsString())) return C.Fail(TEXT("rank_conflict"));
		}
		return true;
	}

	static bool Migrate(FESGContext& C, const FRow& A, FRow& S)
	{
		const int64 Version = Int(S,TEXT("catalog_version"),1);
		const auto* Rename = Obj(A,TEXT("renames"));
		if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
		if (!Rename || Version >= MAX_int32 || Int(A,TEXT("catalog_version")) != Version+1)
			return C.Fail(TEXT("invalid_catalog_version"));
		// Reuse the original compiler, including reciprocal exclusions. Only replace
		// the nodes. Payment and award terms are part of the existing instance.
		FESGContext Candidate;
		Candidate.Issuer = C.Issuer;
		FRow Input;
		Input.SetStringField(TEXT("track"),Str(S,TEXT("track")));
		if (const auto* Nodes = Obj(A,TEXT("nodes"))) Input.SetObjectField(TEXT("nodes"),Clone(*Nodes));
		if (!Open(Candidate,Input)) return C.Fail(Candidate.Error);
		auto& Compiled = Ensure(Candidate.State(TEXT("progression")),Str(S,TEXT("track")));
		const auto& NewNodes = Ensure(Compiled,TEXT("nodes"));
		const auto& OldNodes = Ensure(S,TEXT("nodes"));
		for (const auto& Pair : Rename->Values)
			if (!OldNodes.HasField(Pair.Key) || !Id(Str(*Rename,Pair.Key))) return C.Fail(TEXT("invalid_rename"));
		TMap<FString,FString> Mapped;
		TSet<FString> Seen;
		for (const auto& Pair : OldNodes.Values)
		{
			const FString Next = Str(*Rename,Pair.Key,Pair.Key);
			if (!NewNodes.HasField(Next)) return C.Fail(TEXT("removed_node"));
			if (Seen.Contains(Next)) return C.Fail(TEXT("rename_collision"));
			Mapped.Add(Pair.Key,Next);
			Seen.Add(Next);
		}
		for (const auto* Family : {TEXT("purchases"),TEXT("grants"),TEXT("jobs")})
		{
			for (auto& Pair : Ensure(S,Family).Values)
			{
				auto& Record = *Pair.Value->AsObject();
				const FString* To = Mapped.Find(Str(Record,TEXT("node")));
				if (!To) return C.Fail(TEXT("unmapped_rank"));
				Record.SetStringField(TEXT("node"),*To);
			}
		}
		S.SetObjectField(TEXT("nodes"),Clone(NewNodes));
		if (!ValidateBuild(C,S)) return false;
		S.SetNumberField(TEXT("catalog_version"),Version+1);
		Notify(C,S,TEXT("track_migrated"),Str(S,TEXT("track")),Version+1);
		return true;
	}

	static bool Prestige(FESGContext& C, const FRow& A, FRow& S)
	{
		const int64 Generation = Int(S,TEXT("generation"));
		if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
		if (Generation >= MAX_int32 || Int(A,TEXT("generation"),-1) != Generation ||
			!A.HasTypedField<EJson::Array>(TEXT("carry"))) return C.Fail(TEXT("invalid_prestige"));
		const auto& Nodes = Ensure(S,TEXT("nodes"));
		TSet<FString> Carry;
		for (const auto& Value : Arr(A,TEXT("carry")))
		{
			if (Value->Type != EJson::String || !Nodes.HasField(Value->AsString()) || Carry.Contains(Value->AsString()))
				return C.Fail(TEXT("invalid_carry"));
			Carry.Add(Value->AsString());
		}
		// A paid job or an unresolved conversion must receive an explicit outcome first.
		for (const auto& Pair : Ensure(S,TEXT("jobs")).Values)
			if (!Bool(*AsRow(Pair.Value),TEXT("closed"))) return C.Fail(TEXT("pending_research"));
		for (auto& Pair : Ensure(S,TEXT("grants")).Values)
		{
			auto& G = *Pair.Value->AsObject();
			if (Bool(G,TEXT("pending"))) return C.Fail(TEXT("pending_conversion"));
			if (!Carry.Contains(Str(G,TEXT("node")))) G.SetBoolField(TEXT("revoked"),true);
		}
		int64 Retired = 0;
		for (auto& Pair : Ensure(S,TEXT("purchases")).Values)
		{
			auto& Record = *Pair.Value->AsObject();
			const FString Name = Str(Record,TEXT("node"));
			if (Record.HasField(TEXT("retired")) || Carry.Contains(Name)) continue;
			if (Bool(*Obj(Nodes,Name),TEXT("protected"))) return C.Fail(TEXT("protected_rank"));
			const int64 Paid = Int(Record,TEXT("paid"));
			if (Paid < 0 || Paid > 9007199254740991LL - Retired) return C.Fail(TEXT("invalid_price"));
			Retired += Paid;
			Record.SetStringField(TEXT("retired"),TEXT("prestige"));
			Record.SetNumberField(TEXT("retired_generation"),Generation);
			Notify(C,S,TEXT("rank_changed"),Name,-1);
		}
		if (Int(A,TEXT("retire_paid"),-1) != Retired) return C.Fail(TEXT("quote_stale"));
		if (!ValidateBuild(C,S)) return false;
		S.SetNumberField(TEXT("generation"),Generation+1);
		C.Output->SetNumberField(TEXT("retired_paid"),Retired);
		Notify(C,S,TEXT("track_prestiged"),Str(S,TEXT("track")),Generation+1);
		return true;
	}

	static bool Reset(FESGContext& C, const FRow& A, FRow& S, bool bApply)
	{
		const auto& Nodes = Ensure(S, TEXT("nodes"));
		auto& Purchases = Ensure(S, TEXT("purchases"));
		auto Build = Read(S, C.Now);
		TSet<FString> Retire;
		for (const auto& V : Arr(A, TEXT("remove")))
		{
			const auto* Def = V->Type == EJson::String ? Obj(Nodes, V->AsString()) : nullptr;
			if (!Def || Bool(*Def, TEXT("protected")) || Retire.Contains(V->AsString()) || !Build.Purchased.FindRef(V->AsString()))
				return C.Fail(TEXT("reset_blocked"));
			Retire.Add(V->AsString());
			Build.Owned[V->AsString()] -= Build.Purchased[V->AsString()];
		}
		if (Retire.IsEmpty()) return C.Fail(TEXT("empty_reset"));
		const auto Supported = SupportedRanks(Nodes,Build.Owned);
		const auto Keys = SortedKeys(Nodes);
		for (const auto& Name : Keys)
		{
			if (!Build.Purchased.FindRef(Name) || Retire.Contains(Name) || Supported.Contains(Name)) continue;
			if (!Bool(A, TEXT("cascade")) || Bool(*Obj(Nodes, Name), TEXT("protected"))) return C.Fail(TEXT("stranded_rank"));
			Retire.Add(Name);
		}
		int64 Net = 0;
		TArray<FValue> Removed;
		for (int32 I = 1; I <= Purchases.Values.Num(); ++I)
		{
			auto& Record = Ensure(Purchases, LexToString(I));
			const FString Name = Str(Record, TEXT("node"));
			if (Record.HasField(TEXT("retired")) || !Retire.Contains(Name)) continue;
			Net += Int(Record, TEXT("paid")) - Int(S, TEXT("reset_fee"));
			Removed.Add(MakeShared<FJsonValueString>(Name));
			if (!bApply) continue;
			Record.SetStringField(TEXT("retired"), TEXT("reset"));
			Notify(C, S, TEXT("rank_changed"), Name, -1);
		}
		if (bApply)
		{
			if (Int(A, TEXT("net"), MAX_int64) != Net) return C.Fail(TEXT("quote_stale"));
			if (!Wallet(C, S, Net)) return false;
			ExpireQueues(S);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("net"), Net);
		C.Output->SetArrayField(TEXT("removed"), Removed);
		return true;
	}

	static bool Award(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Name = Str(A, TEXT("metric")), Occurrence = Str(A, TEXT("occurrence"));
		const auto& Milestones = Ensure(S, TEXT("metrics"));
		const int64 Amount = Int(A, TEXT("amount"));
		if (!Milestones.HasField(Name) || !Amount || Amount < MIN_int32 || Amount > MAX_int32 || !Id(Occurrence))
			return C.Fail(TEXT("invalid_progress"));
		FRow* Bucket = &S;
		const FString Key = Str(S, TEXT("season"));
		int64 Sequence = 0;
		if (!Key.IsEmpty())
		{
			if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
			if (Str(A, TEXT("season")) != Key) return C.Fail(TEXT("season_closed"));
			Bucket = &Ensure(Ensure(S, TEXT("seasons")), Key);
			const int64 At = Int(A, TEXT("occurred_at"), -1);
			if (At < Int(*Bucket, TEXT("starts_at")) || At > Int(*Bucket, TEXT("ends_at")) || At > C.Now)
				return C.Fail(TEXT("outside_season"));
			Sequence = Int(A, TEXT("sequence"));
			if (Sequence != Int(*Bucket, TEXT("through")) + 1) return C.Fail(TEXT("season_gap"));
		}
		else if (A.HasField(TEXT("season"))) return C.Fail(TEXT("unknown_season"));
		auto& Meter = Ensure(Ensure(*Bucket, TEXT("meters")), Name);
		auto& Seen = Ensure(Meter, TEXT("seen"));
		if (Seen.HasField(Occurrence)) return C.Fail(TEXT("already_credited"));
		const int64 OldPeak = Int(Meter, TEXT("peak")), Total = Int(Meter, TEXT("current")) + Amount;
		if (Total < 0 || Total > MAX_int32) return C.Fail(TEXT("meter_range"));
		Seen.SetBoolField(Occurrence, true);
		if (Sequence) Bucket->SetNumberField(TEXT("through"), Sequence);
		Meter.SetNumberField(TEXT("current"), Total);
		Meter.SetNumberField(TEXT("peak"), FMath::Max(OldPeak, Total));
		for (const auto& V : Arr(Milestones, Name))
		{
			const auto& Level = *AsRow(V);
			const int64 At = Int(Level, TEXT("at"));
			if (At <= OldPeak || At > Total) continue;
			Ensure(Meter, TEXT("pending")).SetObjectField(LexToString(At), Clone(Level));
			Notify(C, S, TEXT("milestone_reached"), Name, At, Key);
		}
		C.Output->SetNumberField(TEXT("current"), Total);
		return true;
	}

	enum class EOp { Rank, Quote, Buy, Grant, Revoke, Refund, PreviewReset, Reset, Discover, Add, Claim, Research, Complete, Cancel,
		Reprice, PreviewGrant, RetryGrant, Knowledge, Migrate, Prestige, SeasonView, Rollover };
	template<EOp Op>
	static bool Act(FESGContext& C, const FRow& A)
	{
		auto& State = C.State(TEXT("progression"));
		const FString Key = Str(A, TEXT("track")), Name = Str(A, TEXT("node")), Source = Str(A, TEXT("source"));
		const auto* Track = Obj(State, Key);
		if (!Track || Str(*Track, TEXT("owner")) != C.Issuer) return C.Fail(TEXT("track_unavailable"));
		auto& S = Ensure(State, Key);
		const int64 Revision = Int(S, TEXT("revision"));
		constexpr bool bRead = Op == EOp::Rank || Op == EOp::Quote || Op == EOp::PreviewReset ||
			Op == EOp::PreviewGrant || Op == EOp::Knowledge || Op == EOp::SeasonView;
		if (!bRead && Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("quote_stale"));
		if (!bRead && Bool(S, TEXT("writing"))) return C.Fail(TEXT("track_busy"));
		if (!bRead) S.SetBoolField(TEXT("writing"), true);
		ON_SCOPE_EXIT { if (!bRead) S.RemoveField(TEXT("writing")); };
		if (Op == EOp::Rank)
		{
			const auto* Def = Obj(Ensure(S, TEXT("nodes")), Name);
			if (!Def) return C.Fail(TEXT("unknown_rank"));
			const auto Build = Read(S, C.Now);
			C.Output->SetNumberField(TEXT("purchased"), Build.Purchased.FindRef(Name));
			C.Output->SetNumberField(TEXT("owned"), Build.Owned.FindRef(Name));
			C.Output->SetNumberField(TEXT("effective"), FMath::Min<int64>(Int(*Def, TEXT("cap"), 1),
				Build.Owned.FindRef(Name) + Build.Temporary.FindRef(Name)));
			const FString Basis = Str(A, TEXT("basis"), TEXT("owned"));
			if (Basis != TEXT("owned") && Basis != TEXT("purchased") && Basis != TEXT("effective")) return C.Fail(TEXT("unknown_basis"));
			C.Output->SetNumberField(TEXT("rank"), Int(*C.Output, Basis));
			C.Output->SetNumberField(TEXT("temporary"), Build.Temporary.FindRef(Name));
			if (Build.Expiry != MAX_int64) C.Output->SetNumberField(TEXT("refresh_at"), Build.Expiry);
			if (!Source.IsEmpty())
			{
				const auto* G = Obj(Ensure(S, TEXT("grants")), Source);
				if (!G || Str(*G, TEXT("node")) != Name) return C.Fail(TEXT("unknown_source"));
				const bool Expired = Int(*G, TEXT("until")) && C.Now >= Int(*G, TEXT("until"));
				C.Output->SetStringField(TEXT("source_status"), Bool(*G, TEXT("revoked")) ? TEXT("revoked") :
					Expired ? TEXT("expired") : Str(*G, TEXT("outcome"), TEXT("granted")));
				C.Output->SetNumberField(TEXT("pending_refund"), Int(Ensure(S, TEXT("refunds")), Source));
			}
		}
		else if (Op == EOp::Quote || Op == EOp::Buy)
		{
			if (!Purchase(C, A, S, Op == EOp::Buy)) return false;
		}
		else if (Op == EOp::Migrate)
		{
			if (!Migrate(C,A,S)) return false;
		}
		else if (Op == EOp::Prestige)
		{
			if (!Prestige(C,A,S)) return false;
		}
		else if (Op == EOp::Reprice)
		{
			auto& Nodes = Ensure(S, TEXT("nodes"));
			if (!Obj(Nodes, Name)) return C.Fail(TEXT("unknown_rank"));
			auto& D = Ensure(Nodes, Name);
			bool bChanged = false;
			for (const TCHAR* Field : {TEXT("price"), TEXT("increase"), TEXT("rank_step")})
			{
				if (!A.HasField(Field)) continue;
				const int64 Value = Int(A, Field, -1);
				if (Value < 0 || Value > 1000000) return C.Fail(TEXT("invalid_price"));
				bChanged |= Value != Int(D, Field);
				D.SetNumberField(Field, Value);
			}
			if (!bChanged) return C.Fail(TEXT("unchanged_price"));
			Notify(C, S, TEXT("rank_repriced"), Name, Int(D, TEXT("price")));
		}
		else if (Op == EOp::Grant || Op == EOp::PreviewGrant)
		{
			if (!Grant(C, S, A, Op == EOp::PreviewGrant)) return false;
		}
		else if (Op == EOp::RetryGrant)
		{
			const auto* G = Obj(Ensure(S, TEXT("grants")), Source);
			if (!G || !Bool(*G, TEXT("pending")) || Bool(*G, TEXT("revoked"))) return C.Fail(TEXT("conversion_changed"));
			auto Retry = Clone(*G);
			Retry->SetNumberField(TEXT("count"), Int(*G, TEXT("proposed")));
			Retry->SetStringField(TEXT("at_cap"), TEXT("convert"));
			Retry->SetStringField(TEXT("refund_policy"), TEXT("defer"));
			if (!Grant(C, S, *Retry, false, true)) return false;
		}
		else if (Op == EOp::Revoke)
		{
			auto& Grants = Ensure(S, TEXT("grants"));
			if (!Obj(Grants, Source) || Bool(*Obj(Grants, Source), TEXT("revoked"))) return C.Fail(TEXT("unknown_source"));
			auto& G = Ensure(Grants, Source);
			G.SetBoolField(TEXT("revoked"), true);
			G.SetBoolField(TEXT("pending"), false);
			Notify(C, S, TEXT("rank_source_changed"), Str(G, TEXT("node")), -Int(G, TEXT("count")));
		}
		else if (Op == EOp::Refund)
		{
			auto& Refunds = Ensure(S, TEXT("refunds"));
			const int64 Amount = Int(Refunds, Source);
			if (!Amount) return C.Fail(TEXT("no_refund"));
			if (!Wallet(C, S, Amount)) return false;
			Refunds.RemoveField(Source);
			auto& G = Ensure(Ensure(S, TEXT("grants")), Source);
			G.SetStringField(TEXT("outcome"), TEXT("granted"));
			G.SetStringField(TEXT("refund_receipt"), C.Request);
			Notify(C, S, TEXT("claim_settled"), Source, Amount);
		}
		else if (Op == EOp::PreviewReset || Op == EOp::Reset)
		{
			if (!Reset(C, A, S, Op == EOp::Reset)) return false;
		}
		else if (Op == EOp::Knowledge)
		{
			if (!Knowledge(C, S, A)) return false;
		}
		else if (Op == EOp::Discover)
		{
			if (!Discover(C, S, A)) return false;
		}
		else if (Op == EOp::SeasonView || Op == EOp::Rollover)
		{
			if (!Season(C, S, A, Op == EOp::Rollover)) return false;
		}
		else if (Op == EOp::Add)
		{
			if (!Award(C, S, A)) return false;
		}
		else if (Op == EOp::Claim && A.HasField(TEXT("collection")))
		{
			if (!ClaimDiscovery(C, S, A)) return false;
		}
		else if (Op == EOp::Claim)
		{
			const FString Metric = Str(A, TEXT("metric")), Threshold = LexToString(Int(A, TEXT("at")));
			const FString SeasonKey = Str(A, TEXT("season"));
			FRow* Bucket = &S;
			if (S.HasField(TEXT("season")) || A.HasField(TEXT("season")))
			{
				auto& Windows = Ensure(S, TEXT("seasons"));
				if (!Obj(Windows, SeasonKey)) return C.Fail(TEXT("unknown_season"));
				Bucket = &Ensure(Windows, SeasonKey);
			}
			auto& Meters = Ensure(*Bucket, TEXT("meters"));
			if (!Obj(Meters, Metric)) return C.Fail(TEXT("unknown_metric"));
			auto& Pending = Ensure(Ensure(Meters, Metric), TEXT("pending"));
			if (!Obj(Pending, Threshold)) return C.Fail(TEXT("no_claim"));
			auto Level = Clone(*Obj(Pending, Threshold));
			Pending.RemoveField(Threshold);
			if (!Steps(C, *Level, TEXT("actions"))) return false;
			Notify(C, S, TEXT("claim_settled"), Metric, Int(A, TEXT("at")), SeasonKey);
		}
		else
		{
			auto& Jobs = Ensure(S, TEXT("jobs"));
			if (!Id(Source)) return C.Fail(TEXT("invalid_source"));
			if (Op == EOp::Research)
			{
				const int64 Cost = Positive(A, TEXT("cost")), Duration = Positive(A, TEXT("duration"));
				if (!Cost || !Duration || Jobs.HasField(Source) || !Obj(Ensure(S, TEXT("nodes")), Name)) return C.Fail(TEXT("invalid_research"));
				if (!Wallet(C, S, -Cost)) return false;
				auto& Job = Ensure(Jobs, Source);
				Job.SetStringField(TEXT("node"), Name);
				Job.SetStringField(TEXT("source"), Source);
				Job.SetNumberField(TEXT("due"), C.Now + Duration);
				Job.SetNumberField(TEXT("cost"), Cost);
			}
			else
			{
				const auto* Job = Obj(Jobs, Source);
				if (!Job || Bool(*Job, TEXT("closed")) || (C.Now >= Int(*Job, TEXT("due"))) != (Op == EOp::Complete))
					return C.Fail(TEXT("research_unavailable"));
				if (Op == EOp::Complete ? !Grant(C, S, *Job) : !Wallet(C, S, Int(*Job, TEXT("cost")))) return false;
				Ensure(Jobs, Source).SetBoolField(TEXT("closed"), true);
			}
		}
		if (!bRead) S.SetNumberField(TEXT("revision"), Revision + 1);
		C.Output->SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
		C.Output->SetNumberField(TEXT("catalog_version"), Int(S,TEXT("catalog_version"),1));
		C.Output->SetNumberField(TEXT("generation"), Int(S,TEXT("generation")));
		return true;
	}
}

void RegisterESGProgression()
{
	using namespace ESG::Progression;
	FESGContext::Register(TEXT("progression"), TEXT("progression_open"), &Open);
	FESGContext::Register(TEXT("progression"), TEXT("progression_rank"), &Act<EOp::Rank>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_quote"), &Act<EOp::Quote>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_buy"), &Act<EOp::Buy>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_migrate"), &Act<EOp::Migrate>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_prestige"), &Act<EOp::Prestige>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_reprice"), &Act<EOp::Reprice>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_grant"), &Act<EOp::Grant>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_preview_grant"), &Act<EOp::PreviewGrant>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_retry_grant"), &Act<EOp::RetryGrant>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_knowledge"), &Act<EOp::Knowledge>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_revoke"), &Act<EOp::Revoke>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_refund"), &Act<EOp::Refund>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_preview_reset"), &Act<EOp::PreviewReset>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_reset"), &Act<EOp::Reset>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_discover"), &Act<EOp::Discover>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_add"), &Act<EOp::Add>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_season"), &Act<EOp::SeasonView>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_rollover"), &Act<EOp::Rollover>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_claim"), &Act<EOp::Claim>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_research"), &Act<EOp::Research>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_complete"), &Act<EOp::Complete>);
	FESGContext::Register(TEXT("progression"), TEXT("progression_cancel"), &Act<EOp::Cancel>);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionTest, "UnrealExtendedSQLGameplay.Progression.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	TestTrue(TEXT("Fund"), Run(TEXT("rule_fact"), TEXT(R"({"do":"rule_fact","owner":"ada","key":"gold","value":400})")));
	if (!TestTrue(TEXT("Open"), Run(TEXT("progression_open"), TEXT(R"({"track":"atlas","nodes":{
		"expensive":{"entry":true,"price":220},"cheap":{"entry":true,"price":80},
		"target":{"from":["cheap","expensive"],"cap":2,"price":100,"rank_step":4}}})")))) return false;
	TestTrue(TEXT("Find cheapest connected route"), Run(TEXT("progression_quote"), TEXT(R"({"track":"atlas","node":"target","rank":2})")));
	TestEqual(TEXT("Categories reprice each step"), Int(*C.Output, TEXT("total")), int64(284));
	const TCHAR* Buy = TEXT(R"({"track":"atlas","revision":0,"path":["cheap","target","target"],"total":284,"expires":30})");
	TestTrue(TEXT("Buy"), Run(TEXT("progression_buy"), Buy));
	TestFalse(TEXT("Guard old revision"), Run(TEXT("progression_buy"), Buy));
	TestTrue(TEXT("Convert"), Run(TEXT("progression_grant"), TEXT(R"({"track":"atlas","node":"target","revision":1,"count":2,"source":"book","at_cap":"convert","reserve":true})")));
	TestEqual(TEXT("Historical refund"), Int(*C.Output, TEXT("refund")), int64(204));
	TestTrue(TEXT("Collect"), Run(TEXT("progression_refund"), TEXT(R"({"track":"atlas","revision":2,"source":"book"})")));
	TestFalse(TEXT("Never collect twice"), Run(TEXT("progression_refund"), TEXT(R"({"track":"atlas","revision":3,"source":"book"})")));
	TestTrue(TEXT("Read wallet"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"gold"})")));
	TestEqual(TEXT("Only the entry remains paid"), Int(*C.Output, TEXT("value")), int64(320));
	TestTrue(TEXT("Read rank"), Run(TEXT("progression_rank"), TEXT(R"({"track":"atlas","node":"target"})")));
	TestEqual(TEXT("No purchased ranks"), Int(*C.Output, TEXT("purchased")), int64(0));
	TestEqual(TEXT("Still permanent"), Int(*C.Output, TEXT("owned")), int64(2));
	return true;
}
#endif
