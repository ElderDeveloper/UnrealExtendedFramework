// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCore.h"
#include "ESGProgressionPolicies.h"
#include "ESGPlan.h"
#include "ESGView.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

/** One scope in memory. Every plan runs through the ordinary evaluator. */
struct FESGProgressionPlay
{
	FAutomationTestBase& Test;
	TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	FESGResult Last;
	int32 Step = 0;

	const FJsonObject& Do(const FString& Plan, int64 At = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Actor = TEXT("alice"), bool bGuest = false)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = Actor;
		R.Now = At;
		R.Request = TEXT("step_") + LexToString(++Step);
		if (bGuest) R.Resolve = [](const FJsonObject& Input, const FJsonObject&) { return ESG::Clone(Input); };
		Last = ESG::Evaluate(R, *ESG::Parse(Plan), State);
		if (Last.Reason != Failure) Test.AddError(Plan.Left(200) + TEXT(" => ") + Last.Reason + TEXT(", expected ") + Failure);
		Out = ESG::Parse(Last.Output);
		return *Out;
	}
	int64 Fact(const TCHAR* Key, int64 At = 0) { return ESG::Int(Do(FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"), Key), At), TEXT("value")); }
	int64 Rank(const TCHAR* Track, const TCHAR* Node, const TCHAR* Basis = TEXT("owned"), int64 At = 0)
	{
		return ESG::Int(Do(FString::Printf(TEXT(R"({"do":"progression_rank","track":"%s","node":"%s","basis":"%s"})"), Track, Node, Basis), At), TEXT("rank"), -1);
	}
	/** Rows of a family, or of the whole module, and what they weigh. */
	int32 Rows(const TCHAR* Family, int32* Bytes = nullptr) const
	{
		const auto* Module = ESG::Obj(*State, TEXT("progression"));
		const auto* All = Module ? ESG::Obj(*Module, Family) : nullptr;
		if (Bytes) *Bytes = All ? ESG::Json(*All).Len() : 0;
		return All ? All->Values.Num() : 0;
	}
	void Reopen() { State = ESG::Parse(ESG::Json(*State)); }
};

#define ESG_PROGRESSION_TEST(Class, Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "UnrealExtendedSQLGameplay.Progression." Name, \
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter) \
	bool Class::RunTest(const FString&)

namespace ESG::Progression
{
	/** Every order of purchases, without any idea of what a good one is. Written apart from the search it checks. */
	struct FEveryOrder
	{
		struct FBest { int64 Cost = 0; TArray<int32> Path; };
		struct FBuildUp { TArray<int32> Ranks; TArray<int64> Paid; FBest Way; };
		const FPuzzle& P;
		FBest Goal;
		bool bFound = false;

		explicit FEveryOrder(const FPuzzle& In) : P(In)
		{
			// Builds with the same ranks and prices have the same future, and all of them are equally many steps away.
			TMap<FString,FBuildUp> Level;
			auto& First = Level.Add(FString());
			for (const auto& N : P.Nodes) First.Ranks.Add(N.Owned);
			First.Paid = P.Paid;
			while (Level.Num())
			{
				TMap<FString,FBuildUp> Next;
				for (const auto& Pair : Level) Go(Pair.Value, Next);
				Level = MoveTemp(Next);
			}
		}
		static bool Better(const FBest& L, const FBest& R)
		{
			if (L.Cost != R.Cost) return L.Cost < R.Cost;
			if (L.Path.Num() != R.Path.Num()) return L.Path.Num() < R.Path.Num();
			for (int32 I = 0; I < L.Path.Num(); ++I) if (L.Path[I] != R.Path[I]) return L.Path[I] < R.Path[I];
			return false;
		}
		bool Legal(const TArray<int32>& Ranks, int32 I) const
		{
			const auto& N = P.Nodes[I];
			if (Ranks[I] == N.Cap || Ranks[I] >= N.Allowed) return false;
			for (int32 Other : N.Excludes) if (Ranks[Other]) return false;
			for (const auto& Gate : N.Gates)
			{
				int32 Met = 0;
				for (const auto& Need : Gate.Needs)
				{
					int32 Have = Ranks[Need.Node];
					if (Gate.bPurchased) Have += P.Nodes[Need.Node].Purchased - P.Nodes[Need.Node].Owned;
					if (Gate.bEffective) Have += P.Nodes[Need.Node].Temporary;
					if (Have >= Need.Rank) ++Met;
				}
				if (Met < Gate.Count) return false;
			}
			int32 Links = 0;
			for (int32 From : N.From) if (Ranks[From]) ++Links;
			return N.bEntry || Links >= N.Neighbors;
		}
		void Go(const FBuildUp& Now, TMap<FString,FBuildUp>& Into)
		{
			if (Now.Ranks[P.Target] >= P.Rank && (!bFound || Better(Now.Way, Goal))) { bFound = true; Goal = Now.Way; }
			for (int32 I = 0; I < P.Nodes.Num(); ++I)
			{
				if (!Legal(Now.Ranks, I)) continue;
				const auto& N = P.Nodes[I];
				const auto& Terms = N.Price[0];
				const int64 First = Terms.ByRank.Num() ? Terms.ByRank[FMath::Min(Now.Ranks[I], Terms.ByRank.Num() - 1)] : Terms.Base;
				const int64 Price = First + Terms.Increase * Now.Paid[N.Category] + Terms.Step * Now.Ranks[I];
				FBuildUp Next = Now;
				++Next.Ranks[I];
				if (Price) ++Next.Paid[N.Category];
				Next.Way.Cost += Price;
				Next.Way.Path.Add(I);
				FString Key;
				for (int32 Rank : Next.Ranks) Key.AppendChar(TCHAR('a' + Rank));
				for (int64 Count : Next.Paid) Key.AppendChar(TCHAR('A' + Count));
				auto* Old = Into.Find(Key);
				if (!Old) Into.Add(Key, MoveTemp(Next));
				else if (Better(Next.Way, Old->Way)) *Old = MoveTemp(Next);
			}
		}
	};

	static FPuzzle RandomPuzzle(FRandomStream& R)
	{
		FPuzzle P;
		const int32 Count = R.RandRange(2, 6), Kinds = R.RandRange(1, 2);
		for (int32 I = 0; I < Kinds; ++I) P.Paid.Add(R.RandRange(0, 3));
		for (int32 I = 0; I < Count; ++I)
		{
			auto& N = P.Nodes.AddDefaulted_GetRef();
			N.Cap = R.RandRange(1, 2);
			N.Category = R.RandRange(0, Kinds - 1);
			N.bEntry = R.RandRange(0, 2) == 0;
			if (R.RandRange(0, 5) == 0) N.Owned = N.Purchased = 1;
			if (R.RandRange(0, 7) == 0) N.Temporary = 1;
			if (R.RandRange(0, 9) == 0) N.Allowed = N.Owned + R.RandRange(0, 1);
			N.Price[0].Base = R.RandRange(0, 4) * R.RandRange(0, 9);
			N.Price[0].Increase = R.RandRange(0, 2) * R.RandRange(0, 3);
			N.Price[0].Step = R.RandRange(0, 3);
			if (R.RandRange(0, 5) == 0) N.Price[0].ByRank = {R.RandRange(0, 20), R.RandRange(0, 20)};
			for (int32 J = 0; J < Count; ++J) if (J != I && R.RandRange(0, 2) == 0) N.From.Add(J);
			if (N.From.Num() > 1 && R.RandRange(0, 3) == 0) N.Neighbors = 2;
			if (R.RandRange(0, 3) == 0)
			{
				auto& G = N.Gates.AddDefaulted_GetRef();
				for (int32 J = 0; J < Count; ++J) if (J != I && R.RandRange(0, 2) == 0) G.Needs.Add({J, 1});
				if (G.Needs.IsEmpty()) N.Gates.Pop();
				else
				{
					G.Count = R.RandRange(1, G.Needs.Num());
					G.bEffective = R.RandRange(0, 3) == 0;
					G.bPurchased = !G.bEffective && R.RandRange(0, 3) == 0;
				}
			}
		}
		// Exclusions always hold in both directions.
		for (int32 I = 0; I < Count; ++I)
			for (int32 J = I + 1; J < Count; ++J)
				if (R.RandRange(0, 9) == 0 && !(P.Nodes[I].Owned && P.Nodes[J].Owned)) { P.Nodes[I].Excludes.Add(J); P.Nodes[J].Excludes.Add(I); }
		P.Target = R.RandRange(0, Count - 1);
		P.Rank = P.Nodes[P.Target].Owned + 1;
		if (P.Rank > P.Nodes[P.Target].Cap) P.Nodes[P.Target].Cap = P.Rank;
		P.Budget = 16384;
		return P;
	}
}

ESG_PROGRESSION_TEST(FESGRoutesAgainstEveryOrder, "RoutesEqualEveryOrderTried")
{
	using namespace ESG::Progression;
	FRandomStream R(20261227);
	int32 Found = 0;
	for (int32 Case = 0; Case < 3000; ++Case)
	{
		const auto P = RandomPuzzle(R);
		const FEveryOrder All(P);
		const auto Answer = Solve(P);
		const FString Name = FString::Printf(TEXT("Case %d"), Case);
		if (Answer.Result != (All.bFound ? ESolved::Found : ESolved::Unreachable)) { AddError(Name + TEXT(": one of them finds a way")); return false; }
		if (!All.bFound) continue;
		++Found;
		if (Answer.Routes[0].Total.V[0] != All.Goal.Cost || Answer.Routes[0].Path != All.Goal.Path)
		{
			AddError(FString::Printf(TEXT("%s: cost %lld in %d steps, the best is %lld in %d"), *Name, Answer.Routes[0].Total.V[0], Answer.Routes[0].Path.Num(), All.Goal.Cost, All.Goal.Path.Num()));
			return false;
		}
	}
	return TestTrue(FString::Printf(TEXT("%d puzzles have a way"), Found), Found > 1000);
}

ESG_PROGRESSION_TEST(FESGRoutesInTwoCurrencies, "RoutesNobodyBeats")
{
	using namespace ESG::Progression;
	// Every answer without a comparison must be reachable with some weights, and none may cover another.
	FRandomStream R(7);
	for (int32 Case = 0; Case < 400; ++Case)
	{
		auto P = RandomPuzzle(R);
		P.Currencies = 2;
		P.bComparable = false;
		for (auto& N : P.Nodes) N.Price[1].Base = R.RandRange(0, 5);
		const auto Answer = Solve(P);
		for (int32 I = 0; I < Answer.Routes.Num(); ++I)
			for (int32 J = 0; J < Answer.Routes.Num(); ++J)
				if (I != J && Answer.Routes[I].Total.Covers(Answer.Routes[J].Total)) { AddError(FString::Printf(TEXT("Case %d: route %d is never worth it"), Case, J)); return false; }
		auto Weighted = P;
		Weighted.bComparable = true;
		for (int64 Weight : {1, 3, 20})
		{
			Weighted.Weight[1] = Weight;
			const auto Best = Solve(Weighted);
			if (Best.Result != Answer.Result) { AddError(FString::Printf(TEXT("Case %d: only one of them finds a way"), Case)); return false; }
			if (Best.Routes.IsEmpty()) continue;
			const auto& Total = Best.Routes[0].Total;
			if (!Answer.Routes.ContainsByPredicate([&](const FAnswer::FRoute& Route) { return Route.Total.V[0] + Route.Total.V[1] * Weight == Total.V[0] + Total.V[1] * Weight; }))
			{
				AddError(FString::Printf(TEXT("Case %d: the best route at weight %lld is not among the answers"), Case, Weight));
				return false;
			}
		}
	}
	return true;
}

ESG_PROGRESSION_TEST(FESGRouteSearchStaysShort, "TheLargestSearchStaysShort")
{
	using namespace ESG::Progression;
	// A square field where every way costs the same: the worst case for a search, there is nothing to aim at.
	auto Field = [](int32 Side, int32 Budget, bool bGated)
	{
		FPuzzle P;
		P.Paid = {0};
		P.Budget = Budget;
		for (int32 I = 0; I < Side * Side; ++I)
		{
			auto& N = P.Nodes.AddDefaulted_GetRef();
			const int32 X = I % Side, Y = I / Side;
			N.bEntry = I == 0;
			N.Price[0].Base = 100;
			N.Price[0].Increase = 4;
			if (X) N.From.Add(I - 1);
			if (Y) N.From.Add(I - Side);
			if (X + 1 < Side) N.From.Add(I + 1);
			if (Y + 1 < Side) N.From.Add(I + Side);
		}
		P.Target = Side * Side - 1;
		// With a gate the search has to remember every set of purchases. In a large field it must give up in time.
		if (bGated)
		{
			auto& Gate = P.Nodes.Last().Gates.AddDefaulted_GetRef();
			Gate.Needs.Add({Side - 1, 1});
			Gate.Needs.Add({Side * (Side - 1), 1});
			Gate.Count = 2;
		}
		return P;
	};
	for (const int32 Side : {8, 20, 40, 60, -4, -8, -40})
		for (const int32 Budget : {4096, 16384})
		{
			const auto P = Field(FMath::Abs(Side), Budget, Side < 0);
			double Best = 1.e9;
			FAnswer Answer;
			for (int32 Try = 0; Try < 3; ++Try)
			{
				const double Start = FPlatformTime::Seconds();
				Answer = Solve(P);
				Best = FMath::Min(Best, FPlatformTime::Seconds() - Start);
			}
			AddInfo(FString::Printf(TEXT("%d%s nodes, budget %d: %s after %d candidates in %.2f ms"), P.Nodes.Num(), Side < 0 ? TEXT(" gated") : TEXT(""), Budget, Answer.Result == ESolved::Found ? TEXT("found") : TEXT("stopped"), Answer.Work, Best * 1000));
			TestTrue(TEXT("Never more work than allowed"), Answer.Work <= Budget + 1);
			TestTrue(TEXT("Without a gate the way is found at once"), Side < 0 || (Answer.Result == ESolved::Found && Answer.Work < 512));
		}
	return true;
}

ESG_PROGRESSION_TEST(FESGProjectPricePolicy, "AProjectBringsItsOwnPriceCurve")
{
	using namespace ESG::Progression;
	const auto Tenths = [](int64 Base, int64 Increase, int64, int64 Paid, int32) -> int64
	{
		for (int64 I = 0; I < FMath::Min<int64>(Paid, 100); ++I) Base += (Base * Increase + 5) / 10;
		return Base;
	};
	if (!TestTrue(TEXT("Register"), RegisterPricePolicy(TEXT("test_tenths"), 2, Tenths))) return false;
	ON_SCOPE_EXIT { UnregisterPricePolicy(TEXT("test_tenths"), 2); };
	TestFalse(TEXT("One version, one meaning"), RegisterPricePolicy(TEXT("test_tenths"), 2, Tenths));
	FESGProgressionPlay T{*this};
	const TCHAR* Nodes = TEXT(R"("nodes":{"a":{"entry":true,"price":100,"increase":1},"b":{"entry":true,"price":100,"increase":1},"c":{"entry":true,"price":100,"increase":1,"requires":{"a":1,"b":1}}})");
	T.Do(FString(TEXT(R"({"do":"progression_open","track":"t","price_policy":"test_tenths","price_policy_version":2,)")) + Nodes + TEXT("}"));
	const auto& Price = T.Do(TEXT(R"({"do":"progression_quote","track":"t","node":"c"})"));
	TestEqual(TEXT("100, 110 and 121"), ESG::Int(Price, TEXT("total")), int64(331));
	T.Do(FString(TEXT(R"({"do":"progression_open","track":"u","price_policy":"test_tenths","price_policy_version":3,)")) + Nodes + TEXT("}"), 0, TEXT("invalid_track"));
	UnregisterPricePolicy(TEXT("test_tenths"), 2);
	T.Do(TEXT(R"({"do":"progression_quote","track":"t","node":"c"})"), 0, TEXT("missing_policy"));
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionWholeAnswer, "AWholeAnswerMayComeBack")
{
	using namespace ESG;
	FESGProgressionPlay T{*this};
	int64 Now = 0;
	// A host reads, sets what the next step needs on the very object it got, and sends all of it.
	auto Then = [&](const TCHAR* Question, const TCHAR* Next)
	{
		const auto Plan = Clone(T.Do(Question, Now)), Own = Parse(Next);
		for (const auto& Pair : Own->Values) Plan->SetField(Pair.Key, Pair.Value);
		T.Do(Json(*Plan), Now);
	};
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":100},{"do":"progression_open","track":"t","nodes":{"a":{"entry":true,"price":10,"cap":3},"b":{"from":["a"],"price":10}},
		"season":{"id":"spring","ends_at":1000,"late":"next"},"metrics":{"xp":{"spendable":true,"levels":[{"at":5}]}},"collections":{"fish":{"thresholds":[{"at":1,"actions":[{"do":"rule_change","key":"tip","amount":1}]}]}}}]})"));
	Then(TEXT(R"({"do":"progression_quote","track":"t","node":"b"})"), TEXT(R"({"do":"progression_buy","track":"t"})"));
	Then(TEXT(R"({"do":"progression_quote","track":"t","node":"a","rank":2,"record":true,"simulate":true})"), TEXT(R"({"do":"progression_buy","track":"t"})"));
	TestEqual(TEXT("Three ranks for thirty"), T.Fact(TEXT("gold")), int64(70));
	Then(TEXT(R"({"do":"progression_preview_grant","track":"t","node":"a","source":"book"})"), TEXT(R"({"do":"progression_grant","track":"t","node":"a","source":"book"})"));
	Then(TEXT(R"({"do":"progression_preview_grant","track":"t","node":"a","source":"prize","at_cap":"convert","refund_policy":"reserve"})"), TEXT(R"({"do":"progression_grant","track":"t","node":"a","source":"prize","at_cap":"convert","refund_policy":"reserve"})"));
	Then(TEXT(R"({"do":"progression_rank","track":"t","node":"a","source":"prize"})"), TEXT(R"({"do":"progression_refund","track":"t","source":"prize"})"));
	TestEqual(TEXT("The reserved refund"), T.Fact(TEXT("gold")), int64(80));
	Then(TEXT(R"({"do":"progression_rank","track":"t","node":"a","source":"book"})"), TEXT(R"({"do":"progression_revoke","track":"t","source":"book"})"));
	Then(TEXT(R"({"do":"progression_preview_reset","track":"t","remove":["a"],"stranded":"keep"})"), TEXT(R"({"do":"progression_reset","track":"t","remove":["a"],"stranded":"keep"})"));
	Then(TEXT(R"({"do":"progression_research","track":"t","revision":7,"source":"study","node":"a","duration":5})"), TEXT(R"({"do":"progression_cancel","track":"t","source":"study"})"));
	Then(TEXT(R"({"do":"progression_knowledge","track":"t","collection":"fish","entry":"eel"})"), TEXT(R"({"do":"progression_discover","track":"t","collection":"fish","entry":"eel","occurrence":"cast_1"})"));
	Then(TEXT(R"({"do":"progression_knowledge","track":"t","collection":"fish"})"), TEXT(R"({"do":"progression_claim","track":"t","collection":"fish","at":1})"));
	Then(TEXT(R"({"do":"progression_season","track":"t","metric":"xp"})"), TEXT(R"({"do":"progression_add","track":"t","metric":"xp","amount":7,"occurrence":"fight_1","sequence":1,"occurred_at":0})"));
	Then(TEXT(R"({"do":"progression_season","track":"t","metric":"xp"})"), TEXT(R"({"do":"progression_claim","track":"t","metric":"xp","at":5})"));
	Then(TEXT(R"({"do":"progression_meter","track":"t","metric":"xp","basis":"available"})"), TEXT(R"({"do":"progression_spend","track":"t","metric":"xp","amount":2})"));
	Now = 1001;
	Then(TEXT(R"({"do":"progression_season","track":"t"})"), TEXT(R"({"do":"progression_rollover","track":"t","next":{"id":"summer","ends_at":2000,"late":"next"}})"));
	const auto& Left = T.Do(TEXT(R"({"do":"progression_meter","track":"t","metric":"xp","season":"spring","basis":"available"})"), Now);
	TestEqual(TEXT("Five are left of the spring"), Int(Left, TEXT("value")), int64(5));
	// They cannot be paid out of the summer.
	const auto Plan = Clone(Left);
	Plan->SetStringField(TEXT("do"), TEXT("progression_spend"));
	Plan->SetStringField(TEXT("track"), TEXT("t"));
	Plan->SetStringField(TEXT("metric"), TEXT("xp"));
	Plan->SetNumberField(TEXT("amount"), 1);
	T.Do(Json(*Plan), Now, TEXT("season_closed"));
	T.Do(TEXT(R"({"do":[{"do":"progression_open","track":"near","nodes":{"a":{"entry":true,"price":10},"b":{"entry":true}}},{"do":"progression_open","track":"far","nodes":{"a":{"entry":true,"price":10},"b":{"entry":true}}},
		{"do":"progression_buy","track":"near","revision":0,"path":["a"],"total":10,"expires":9000},{"do":"progression_open","track":"shop","payment":"external","nodes":{"c":{"entry":true,"price":5}}}]})"), Now);
	Then(TEXT(R"({"do":"progression_export","track":"near"})"), TEXT(R"({"do":"progression_import","track":"far","revision":0,"transfer":"move"})"));
	TestEqual(TEXT("A track moves as it was packed"), T.Rank(TEXT("far"), TEXT("a"), TEXT("owned"), Now), int64(1));
	Then(TEXT(R"({"do":"progression_grant","track":"near","revision":1,"node":"a","source":"gift","at_cap":"convert","refund_policy":"reserve"})"), TEXT(R"({"do":"progression_refund","track":"near","source":"gift"})"));
	Then(TEXT(R"({"do":"progression_grant","track":"near","revision":3,"node":"b","source":"loan"})"), TEXT(R"({"do":"progression_revoke","track":"near","source":"loan"})"));
	// A payment service says both times what it was told.
	const auto Order = Clone(T.Do(TEXT(R"({"do":"progression_buy","track":"shop","revision":0,"path":["c"],"total":5,"expires":9000})"), Now));
	for (const TCHAR* State : {TEXT("reserved"), TEXT("captured")})
	{
		const auto Answer = Clone(*Order);
		Answer->SetStringField(TEXT("do"), TEXT("progression_order"));
		Answer->SetStringField(TEXT("track"), TEXT("shop"));
		Answer->SetStringField(TEXT("payer"), TEXT("alice"));
		Answer->SetStringField(TEXT("currency"), TEXT("gold"));
		Answer->SetStringField(TEXT("state"), State);
		T.Do(Json(*Answer), Now);
	}
	TestEqual(TEXT("The order is delivered"), T.Rank(TEXT("shop"), TEXT("c"), TEXT("owned"), Now), int64(1));
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionOutsideMoney, "MoneyOfAnotherServiceGoesBackThere")
{
	using namespace ESG;
	FESGProgressionPlay T{*this};
	const TCHAR* Open = TEXT(R"({"do":"progression_open","track":"gems","of":"hero","player":"alice","payment":"external","currency":"gem","nodes":{"a":{"entry":true,"price":10,"cap":3},"b":{"entry":true,"price":5}}})");
	// The outbox holds what the service has to do.
	auto Message = [&](const FString& Key)
	{
		const auto* Rules = Obj(*T.State, TEXT("rules"));
		const auto* Box = Rules ? Obj(*Rules, TEXT("outbox")) : nullptr;
		const auto* Entry = Box ? Obj(*Box, Key) : nullptr;
		return Entry ? Clone(*Obj(*Entry, TEXT("payload"))) : MakeShared<FJsonObject>();
	};
	auto Refunds = [&]
	{
		int64 Sum = 0;
		for (const auto& Pair : Obj(*Obj(*T.State, TEXT("rules")), TEXT("outbox"))->Values)
			if (FString(*Pair.Key).StartsWith(TEXT("refund_"))) Sum += Int(*Message(FString(*Pair.Key)), TEXT("refund"));
		return Sum;
	};
	auto Buy = [&](int64 Revision, const TCHAR* Path, int64 Total)
	{
		const auto& Out = T.Do(FString::Printf(TEXT(R"({"do":"progression_buy","track":"gems","of":"hero","revision":%lld,"path":[%s],"total":%lld,"expires":1000})"), Revision, Path, Total));
		return TPair<int64,FString>(Int(Out, TEXT("order")), Str(Out, TEXT("delivery")));
	};
	T.Do(Open);
	const auto& Quote = T.Do(TEXT(R"({"do":"progression_quote","track":"gems","of":"hero","node":"a","rank":2,"simulate":true})"));
	TestTrue(TEXT("A price, and no word about a balance"), Int(Quote, TEXT("total")) == 20 && Quote.HasField(TEXT("benefits")) && !Quote.HasField(TEXT("affordable")) && !Quote.HasField(TEXT("balance_after")));
	T.Do(TEXT(R"({"do":"progression_quote","track":"gems","of":"hero","node":"a","affordable_only":true})"), 0, TEXT("external_payment"));
	const auto First = Buy(0, TEXT("\"a\",\"a\""), 20);
	const auto Asked = Message(First.Value);
	TestTrue(TEXT("The service hears who pays what for whom"), Int(*Asked, TEXT("order")) == First.Key && Int(*Asked, TEXT("total")) == 20 && Str(*Asked, TEXT("currency")) == TEXT("gem") &&
		Str(*Asked, TEXT("track")) == TEXT("gems") && Str(*Asked, TEXT("of")) == TEXT("hero") && Str(*Asked, TEXT("payer")) == TEXT("hero"));
	auto Answer = [&](const TPair<int64,FString>& Order, const TCHAR* State, const TCHAR* Failure = TEXT(""))
	{
		T.Do(FString::Printf(TEXT(R"({"do":"progression_order","track":"gems","of":"hero","order":%lld,"delivery":"%s","state":"%s"})"), Order.Key, *Order.Value, State), 0, Failure);
	};
	Answer(TPair<int64,FString>(First.Key, TEXT("order_of_another_time")), TEXT("captured"), TEXT("unknown_order"));
	Answer(First, TEXT("reserved"));
	Answer(First, TEXT("captured"));
	T.Do(TEXT(R"({"do":"progression_research","track":"gems","of":"hero","revision":3,"source":"study","node":"b","duration":5,"cost":3})"), 0, TEXT("external_payment"));
	const auto& Reset = T.Do(TEXT(R"({"do":"progression_preview_reset","track":"gems","of":"hero","remove":[{"node":"a","count":1}]})"));
	TestTrue(TEXT("Ten gems go back, and it is said"), Int(Reset, TEXT("net")) == 10 && Bool(Reset, TEXT("affordable")) && Bool(Reset, TEXT("fits")) && !Reset.HasField(TEXT("balance_after")));
	T.Do(TEXT(R"({"do":"progression_reset","track":"gems","of":"hero","revision":3,"remove":[{"node":"a","count":1}],"net":10})"));
	TestEqual(TEXT("To the service"), Refunds(), int64(10));
	T.Do(TEXT(R"({"do":"progression_migrate","track":"gems","of":"hero","revision":4,"catalog_version":2,"removed":{"a":"refund"},"nodes":{"b":{"entry":true,"price":5}}})"));
	TestEqual(TEXT("The rest with the next edition"), Refunds(), int64(20));
	TestEqual(TEXT("Nothing comes into a wallet of this world"), Int(T.Do(TEXT(R"({"do":"rule_read","owner":"hero","key":"gem"})")), TEXT("value")), int64(0));
	// A track that begins again must not use a number or a key a second time.
	const auto Old = Buy(5, TEXT("\"b\""), 5);
	T.Do(TEXT(R"({"do":"progression_close","track":"gems","of":"hero","forfeit":true})"));
	T.Do(Open);
	const auto New = Buy(0, TEXT("\"b\""), 5);
	TestTrue(TEXT("Another number and another key"), New.Key != Old.Key && New.Value != Old.Value);
	TestEqual(TEXT("What the service took for the closed track goes back"), Str(T.Do(FString::Printf(TEXT(R"({"do":"progression_order","track":"gems","of":"hero","order":%lld,"delivery":"%s","state":"captured"})"),
		Old.Key, *Old.Value)), TEXT("outcome")), FString(TEXT("compensate")));
	Answer(Old, TEXT("captured"), TEXT("unknown_order"));
	Answer(New, TEXT("reserved"));
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionNeverGrows, "NothingGrowsWithTheAgeOfAWorld")
{
	using namespace ESG;
	FESGProgressionPlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":100000},{"do":"progression_open","track":"t","nodes":{"a":{"entry":true,"price":1,"cap":100},"b":{"entry":true,"cap":4}},"metrics":{"xp":[{"at":5}]},"collections":{"fish":{"unit":"sightings"}}}]})"));
	int64 Revision = 0, Now = 0;
	FString Path;
	for (int32 I = 0; I < 100; ++I) Path += I ? TEXT(",\"a\"") : TEXT("\"a\"");
	int32 Early = 0, Late = 0;
	auto Weight = [&] { int32 All = 0; for (const TCHAR* Family : {TEXT("owned"),TEXT("sources"),TEXT("history"),TEXT("seen"),TEXT("meters"),TEXT("tracks"),TEXT("jobs"),TEXT("quotes"),TEXT("knowledge")}) { int32 Bytes; T.Rows(Family, &Bytes); All += Bytes; } return All; };
	for (int32 Round = 0; Round < 60; ++Round)
	{
		// Buy a hundred ranks and take them back, drink a potion, find something, finish a study.
		const auto& Quote = T.Do(FString::Printf(TEXT(R"({"do":"progression_quote","track":"t","path":[%s],"record":true})"), *Path), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_buy","track":"t","quote":"%s"})"), *Str(Quote, TEXT("quote"))), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_reset","track":"t","revision":%lld,"remove":["a"],"net":100})"), ++Revision), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_grant","track":"t","revision":%lld,"node":"b","source":"potion_%d","until":%lld})"), ++Revision, Round, Now + 10), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_grant","track":"t","revision":%lld,"node":"b","source":"book_%d"})"), ++Revision, Round), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_revoke","track":"t","revision":%lld,"source":"book_%d"})"), ++Revision, Round), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_research","track":"t","revision":%lld,"node":"b","source":"study_%d","duration":10})"), ++Revision, Round), Now);
		T.Do(FString::Printf(TEXT(R"({"do":"progression_cancel","track":"t","revision":%lld,"source":"study_%d"})"), ++Revision, Round), Now);
		++Revision;
		FString Events;
		for (int32 I = 0; I < 40; ++I)
		{
			Events += FString::Printf(TEXT(R"(%s{"do":"progression_add","track":"t","revision":%lld,"metric":"xp","amount":1,"occurrence":"fight_%d_%d"},{"do":"progression_discover","track":"t","revision":%lld,"collection":"fish","entry":"trout","occurrence":"cast_%d_%d"})"),
				I ? TEXT(",") : TEXT(""), Revision, Round, I, Revision + 1, Round, I);
			Revision += 2;
		}
		T.Do(TEXT("{\"do\":[") + Events + TEXT("]}"), Now);
		Now += 100;
		T.Do(TEXT(R"({"do":"progression_advance"})"), Now);
		if (Now > 200) T.Do(FString::Printf(TEXT(R"({"do":"rule_prune","before":%lld})"), Now - 200), Now);
		if (Round == 39) Early = Weight();
		if (HasAnyErrors()) return false;
	}
	Late = Weight();
	AddInfo(FString::Printf(TEXT("Rows weigh %d characters after 40 rounds, %d after 60"), Early, Late));
	TestTrue(TEXT("An old world is as light as a young one"), Late < Early + 1200);
	// A prestige begins the experience again, but not the memory of what has been credited.
	T.Do(FString::Printf(TEXT(R"({"do":"progression_prestige","track":"t","revision":%lld,"generation":0,"carry":[],"retire_paid":0})"), Revision), Now);
	for (const TCHAR* Failure : {TEXT(""),TEXT("already_credited")})
		T.Do(FString::Printf(TEXT(R"({"do":"progression_add","track":"t","revision":%lld,"metric":"xp","amount":1,"occurrence":"once"})"), ++Revision), Now, Failure);
	TestEqual(TEXT("All money came back"), T.Fact(TEXT("gold"), Now), int64(100000));
	TestTrue(TEXT("Operations that can be read back"), T.Rows(TEXT("history")) > 0 && T.Rows(TEXT("history")) <= 8);
	// A thousand small tracks must fit into one scope beside everything else.
	FESGProgressionPlay Small{*this};
	Small.Do(TEXT(R"({"do":"progression_tree","tree":"trade","version":1,"nodes":{"a":{"entry":true,"cap":9}},"metrics":{"xp":[{"at":5}]}})"));
	for (int32 I = 0; I < 20; ++I)
		Small.Do(FString::Printf(TEXT(R"({"do":[{"do":"progression_open","track":"trade","tree":"trade","of":"npc_%d","player":"alice"},{"do":"progression_buy","track":"trade","of":"npc_%d","revision":0,"path":["a","a","a"],"total":0,"expires":9000},{"do":"progression_grant","track":"trade","of":"npc_%d","revision":1,"node":"a","source":"x"},{"do":"progression_add","track":"trade","of":"npc_%d","revision":2,"metric":"xp","amount":7,"occurrence":"y"}]})"), I, I, I, I));
	int32 Rows_ = 0;
	for (const auto& Family : Obj(*Small.State, TEXT("progression"))->Values) if (Family.Value->Type == EJson::Object) Rows_ += Family.Value->AsObject()->Values.Num();
	TestEqual(TEXT("Five rows a track and three for the tree"), Rows_, 20 * 5 + 3);
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionOldWorld, "AWorldOfTheFirstLayoutGoesOn")
{
	using namespace ESG;
	// Written by the release that kept a whole track with all its history in one family.
	static const TCHAR* const Saved = TEXT(R"({"progression":{"atlas":{"collections":{"fish":{"entries":2,"pending":{"2":{"actions":[{"amount":1,"do":"rule_change","key":"tip"}],"at":2}},"seen":{"cast_1":true,"cast_2":true},
		"sightings":2,"thresholds":[{"actions":[{"amount":1,"do":"rule_change","key":"tip"}],"at":2},{"actions":[{"amount":1,"do":"rule_change","key":"tip"}],"at":4}],"unit":"entries","variants":1},
		"stones":{"entries":1,"sightings":1}},
		"currency":"gold","grants":{"gone":{"count":1,"node":"a","outcome":"granted","pending":false,"proposed":1,"purchases":[],"refund":0,"revoked":true,"source":"gone","until":50},
		"map":{"count":1,"node":"c","outcome":"granted","pending":false,"proposed":1,"purchases":[],"refund":0,"source":"map","until":0},
		"tea":{"count":1,"node":"a","outcome":"granted","pending":false,"proposed":1,"purchases":[],"refund":0,"source":"tea","until":5000}},
		"jobs":{"study":{"cost":30,"due":100,"node":"a","source":"study"}},"knowledge":{"fish":{"carp":{"seeded":true},"trout":{"sightings":2,"variants":{"gold":true}}},
		"stones":{"flint":{"sightings":1}}},"meters":{"xp":{"current":57,"peak":57,"pending":{"50":{"actions":[{"amount":1,"do":"rule_change","key":"tip"}],"at":50}},
		"seen":{"fight_1":true,"fight_2":true}}},
		"metrics":{"xp":[{"actions":[{"amount":1,"do":"rule_change","key":"tip"}],"at":10},{"actions":[{"amount":1,"do":"rule_change","key":"tip"}],"at":50}]},
		"nodes":{"a":{"cap":3,"category":"roads","entry":true,"price":10,"rank_step":1},"b":{"category":"roads","from":["a"],"increase":5,"price":20},"c":{"entry":true,"excludes":["d"],"price":4},
		"d":{"entry":true,"excludes":["c"],"price":4}},"owner":"alice","paid_before":{"roads":2},"purchases":{"1":{"node":"a","paid":10,"receipt":"s1"},"2":{"node":"a","paid":11,"receipt":"s1"},
		"3":{"node":"b","paid":40,"receipt":"s1"}},"reset_fee":1,"revision":12,"track":"atlas","wallet_cap":1000}}})");
	FESGProgressionPlay T{*this};
	T.State = Parse(Saved);
	// The first look converts it, a preview does not have to.
	TestEqual(TEXT("Owned"), T.Rank(TEXT("atlas"), TEXT("a"), TEXT("owned"), 20), int64(2));
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":900},{"do":"rule_open","session":"today"}]})"), 20);
	const auto& Module = *Obj(*T.State, TEXT("progression"));
	TestFalse(TEXT("The old family is gone"), Module.HasField(TEXT("atlas")));
	TestTrue(TEXT("The new rows are there"), T.Rows(TEXT("tracks")) == 1 && T.Rows(TEXT("owned")) == 1);
	T.Reopen();
	TestEqual(TEXT("Owned after opening"), T.Rank(TEXT("atlas"), TEXT("a"), TEXT("owned"), 20), int64(2));
	TestEqual(TEXT("With the tea"), T.Rank(TEXT("atlas"), TEXT("a"), TEXT("effective"), 20), int64(3));
	TestEqual(TEXT("Granted"), T.Rank(TEXT("atlas"), TEXT("c"), TEXT("owned"), 20), int64(1));
	TestEqual(TEXT("Next price counts the earlier payments"), Int(T.Do(TEXT(R"({"do":"progression_quote","track":"atlas","node":"a"})"), 20), TEXT("total")), int64(12));
	T.Do(TEXT(R"({"do":"progression_grant","track":"atlas","revision":12,"node":"a","source":"gone"})"), 20, TEXT("invalid_source"));
	T.Do(TEXT(R"({"do":"progression_grant","track":"atlas","revision":12,"node":"a","source":"map"})"), 20, TEXT("invalid_source"));
	T.Do(TEXT(R"({"do":"progression_add","track":"atlas","revision":12,"metric":"xp","amount":1,"occurrence":"fight_1"})"), 20, TEXT("already_credited"));
	T.Do(TEXT(R"({"do":"progression_claim","track":"atlas","revision":12,"metric":"xp","at":10})"), 20, TEXT("no_claim"));
	T.Do(TEXT(R"({"do":"progression_claim","track":"atlas","revision":12,"metric":"xp","at":50})"), 20);
	T.Do(TEXT(R"({"do":"progression_claim","track":"atlas","revision":13,"collection":"fish","at":2})"), 20);
	TestEqual(TEXT("Two rewards, none twice"), T.Fact(TEXT("tip"), 20), int64(2));
	T.Do(TEXT(R"({"do":"progression_discover","track":"atlas","revision":14,"collection":"fish","entry":"trout","occurrence":"cast_2"})"), 20, TEXT("already_credited"));
	TestEqual(TEXT("A third fish"), Int(T.Do(TEXT(R"({"do":"progression_discover","track":"atlas","revision":14,"collection":"fish","entry":"eel","occurrence":"cast_3"})"), 20), TEXT("entries")), int64(3));
	T.Do(TEXT(R"({"do":"progression_discover","track":"atlas","revision":15,"collection":"stones","entry":"slate"})"), 20);
	// The first step is right, as it was in that release. The second one takes it back.
	T.Do(TEXT(R"({"do":[{"do":"progression_discover","track":"atlas","revision":16,"collection":"shells","entry":"cowrie"},{"do":"rule_change","key":"gold","amount":-1000000}]})"), 20, TEXT("insufficient"));
	T.Do(TEXT(R"({"do":"progression_complete","track":"atlas","revision":16,"source":"study"})"), 99, TEXT("research_unavailable"));
	T.Do(TEXT(R"({"do":"progression_complete","track":"atlas","revision":16,"source":"study"})"), 100);
	TestEqual(TEXT("The study pays off"), T.Rank(TEXT("atlas"), TEXT("a"), TEXT("owned"), 100), int64(3));
	const auto& Net = T.Do(TEXT(R"({"do":"progression_preview_reset","track":"atlas","remove":["a","b"]})"), 100);
	TestEqual(TEXT("Every payment of the old world comes back"), Int(Net, TEXT("net")), int64(58));
	T.Do(TEXT(R"({"do":"progression_reset","track":"atlas","revision":17,"remove":["a","b"],"net":58})"), 100);
	TestEqual(TEXT("Paid"), T.Fact(TEXT("gold"), 100), int64(958));
	TestEqual(TEXT("The tea is still warm"), T.Rank(TEXT("atlas"), TEXT("a"), TEXT("effective"), 4999), int64(2));
	T.Do(TEXT(R"({"do":"progression_advance"})"), 5000);
	TestEqual(TEXT("Only the study is left"), T.Rank(TEXT("atlas"), TEXT("a"), TEXT("effective"), 5000), int64(1));
	// Each saved track has a tree of its own. It can join one that everybody shares.
	T.Do(TEXT(R"({"do":"progression_tree","tree":"roads","version":7,"nodes":{"path":{"entry":true,"price":10,"cap":3,"was":["a"]},"c":{"entry":true},"far":{"from":["path"],"price":9}},"metrics":{"xp":[{"at":10},{"at":50},{"at":55}]},"collections":{"fish":{},"stones":{}}})"), 5000);
	T.Do(TEXT(R"({"do":"progression_buy","track":"atlas","revision":18,"path":["b"],"total":30,"expires":9000})"), 5000);
	T.Do(TEXT(R"({"do":"progression_migrate","track":"atlas","revision":19,"tree":"roads"})"), 5000, TEXT("removed_node"));
	T.Do(TEXT(R"({"do":"progression_tree","tree":"roads","version":8,"removed":{"d":"refund","b":"refund"},"nodes":{"path":{"entry":true,"price":10,"cap":3,"was":["a"]},"c":{"entry":true},"far":{"from":["path"],"price":9}},"metrics":{"xp":[{"at":10},{"at":50},{"at":55}]},"collections":{"fish":{},"stones":{}}})"), 5000);
	T.Do(TEXT(R"({"do":"progression_migrate","track":"atlas","revision":19,"tree":"roads"})"), 5000);
	TestEqual(TEXT("The study under its new name"), T.Rank(TEXT("atlas"), TEXT("path"), TEXT("owned"), 5000), int64(1));
	TestEqual(TEXT("What the tree has given up was paid back"), T.Fact(TEXT("gold"), 5000), int64(958));
	TestTrue(TEXT("One tree is left"), T.Rows(TEXT("trees")) == 1 && T.Rows(TEXT("versions")) == 1 && T.Rows(TEXT("nodes")) == 1);
	T.Do(TEXT(R"({"do":"progression_claim","track":"atlas","revision":20,"metric":"xp","at":55})"), 5000);
	T.Do(TEXT(R"({"do":"progression_claim","track":"atlas","revision":21,"metric":"xp","at":50})"), 5000, TEXT("no_claim"));
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionCrowdedGifts, "ManyTalentsGiveTheirFullSum")
{
	using namespace ESG;
	// 300 talents with 16 gifts each are more than one source of a place can hold.
	FESGProgressionPlay T{*this};
	FString Attributes, Path;
	for (int32 I = 0; I < 16; ++I) Attributes += FString::Printf(TEXT(R"(%s"stat_%d":{"amount":1})"), I ? TEXT(",") : TEXT(""), I);
	T.Do(TEXT(R"({"do":"attribute_add","owner":"alice","attributes":{)") + Attributes + TEXT("}}"));
	for (int32 Part = 0; Part < 6; ++Part)
	{
		FString Nodes;
		for (int32 I = Part * 50; I < (Part + 1) * 50; ++I)
		{
			FString Gives;
			for (int32 K = 0; K < 16; ++K) Gives += FString::Printf(TEXT(R"(%s{"attribute":"stat_%d","op":"%s","amount":%s})"), K ? TEXT(",") : TEXT(""), K, K == 1 ? TEXT("multiply") : TEXT("add"), K == 1 ? TEXT("1.01") : TEXT("1"));
			Nodes += FString::Printf(TEXT(R"(%s"n%d":{"entry":true,"gives":[%s]})"), I % 50 ? TEXT(",") : TEXT(""), I, *Gives);
			if (I < 200) Path += FString::Printf(TEXT(R"(%s"n%d")"), I ? TEXT(",") : TEXT(""), I);
		}
		T.Do(FString::Printf(TEXT(R"({"do":"progression_tree","tree":"many","version":1,"part":%d,"parts":6,"nodes":{%s}})"), Part + 1, *Nodes));
	}
	T.Do(TEXT(R"({"do":"progression_open","track":"many","tree":"many"})"));
	T.Do(FString::Printf(TEXT(R"({"do":"progression_buy","track":"many","revision":0,"path":[%s],"total":0,"expires":9})"), *Path));
	Path.Reset();
	for (int32 I = 200; I < 300; ++I) Path += FString::Printf(TEXT(R"(%s"n%d")"), I > 200 ? TEXT(",") : TEXT(""), I);
	T.Do(FString::Printf(TEXT(R"({"do":"progression_buy","track":"many","revision":1,"path":[%s],"total":0,"expires":9})"), *Path));
	auto Amount = [&](const TCHAR* Name) { return Num(T.Do(FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"%s"})"), Name)), TEXT("amount")); };
	TestEqual(TEXT("Three hundred gifts"), Amount(TEXT("stat_0")), 301.0);
	TestTrue(TEXT("Three hundred factors"), FMath::IsNearlyEqual(Amount(TEXT("stat_1")), FMath::Pow(1.01, 300.0), 1.e-6));
	T.Do(TEXT(R"({"do":"progression_close","track":"many"})"));
	TestEqual(TEXT("Nothing stays"), Amount(TEXT("stat_15")), 1.0);
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionNotNow, "WorkThatHasToWaitIsNotPutAside")
{
	using namespace ESG;
	// A step that answers what an effect step does while effects that are due come first, or finds a plan that is full.
	enum { Free, EffectsFirst, Full };
	static int32 State;
	State = EffectsFirst;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_busy")); };
	if (!FESGContext::Register(TEXT("fixture_busy"), TEXT("fixture_apply"), [](FESGContext& C, const FJsonObject&)
	{
		if (State == EffectsFirst) return C.Fail(TEXT("alarm_first"));
		return State == Free || C.IsFresh() || C.Fail(TEXT("event_budget"));
	}, TEXT(""))) return false;
	FESGProgressionPlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"gem","value":0},
		{"do":"progression_open","track":"study","nodes":{"a":{"entry":true,"on_gain":[{"do":"fixture_apply"},{"do":"rule_change","key":"done","amount":1}]}}},
		{"do":"progression_research","track":"study","revision":0,"source":"book","node":"a","duration":10,"auto":true},
		{"do":"progression_open","track":"shop","payment":"external","nodes":{"b":{"entry":true,"price":5,"on_gain":[{"do":"fixture_apply"}]}}},
		{"do":"progression_buy","track":"shop","revision":0,"path":["b"],"total":5,"expires":1000},{"do":"progression_order","track":"shop","order":1,"state":"reserved"}]})"));
	auto Heard = [&] { int32 Count = 0; for (const auto& E : T.Last.Events) Count += E->AsObject()->GetStringField(TEXT("event")) != TEXT("fact_changed"); return Count; };
	const auto& Waits = T.Do(TEXT(R"({"do":"progression_advance"})"), 10);
	TestTrue(TEXT("It stays due, and nobody hears of a failure"), Int(Waits, TEXT("count")) == 0 && Int(Waits, TEXT("next")) == 10 && !Heard());
	T.Do(TEXT(R"({"do":"progression_order","track":"shop","order":1,"state":"captured"})"), 10, TEXT("alarm_first"));
	State = Full;
	FString Others;
	for (int32 I = 0; I < 20; ++I) Others += TEXT(R"({"do":"rule_change","key":"busy","amount":1},)");
	const auto& Filled = T.Do(TEXT(R"({"do":[)") + Others + TEXT(R"({"do":"progression_advance"}]})"), 10);
	TestTrue(TEXT("Others have filled this plan. That says nothing against the work"), Int(Filled, TEXT("count")) == 0 && Int(Filled, TEXT("next")) == 10 && !Heard());
	TestEqual(TEXT("The next wake settles it"), Int(T.Do(TEXT(R"({"do":"progression_advance"})"), 10), TEXT("count")), int64(1));
	TestEqual(TEXT("With its steps"), T.Fact(TEXT("done"), 10), int64(1));
	TestEqual(TEXT("The money is not sent back for that"), Str(T.Do(TEXT(R"({"do":"progression_order","track":"shop","order":1,"state":"captured"})"), 10), TEXT("outcome")), FString(TEXT("bought")));
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionAlarm, "OneTrackThatCannotSettleHoldsUpNobody")
{
	using namespace ESG;
	FESGProgressionPlay T{*this};
	// The first track loses its rank with a step that is refused. The second one must not wait for it.
	T.Do(TEXT(R"({"do":[{"do":"progression_open","track":"bad","nodes":{"a":{"entry":true,"gives":[{"attribute":"atk","amount":1}]}}},{"do":"progression_open","track":"good","nodes":{"a":{"entry":true}}}]})"));
	T.Do(TEXT(R"({"do":[{"do":"progression_grant","track":"good","revision":0,"node":"a","source":"s","until":10},{"do":"attribute_add","owner":"alice","attributes":{"atk":{"amount":1}}},{"do":"progression_grant","track":"bad","revision":0,"node":"a","source":"s","until":5}]})"));
	T.Do(TEXT(R"({"do":"attribute_remove","owner":"alice"})"), 1);
	T.Do(TEXT(R"({"do":"progression_advance"})"), 10);
	TestEqual(TEXT("The good one is settled"), T.Rank(TEXT("good"), TEXT("a"), TEXT("effective"), 10), int64(0));
	const auto& Next = T.Do(TEXT(R"({"do":"progression_advance"})"), 10);
	TestTrue(TEXT("The other one is tried again later, or is settled"), Int(Next, TEXT("next")) == -1 || Int(Next, TEXT("next")) > 10);
	return true;
}

ESG_PROGRESSION_TEST(FESGProgressionBigTree, "AThousandNodesInParts")
{
	using namespace ESG;
	FESGProgressionPlay T{*this};
	constexpr int32 Count = 1000, PerPart = 125;
	for (int32 Part = 0; Part < Count / PerPart; ++Part)
	{
		FString Nodes;
		for (int32 I = Part * PerPart; I < (Part + 1) * PerPart; ++I)
			Nodes += FString::Printf(TEXT(R"(%s"n%d":{"price":%d,"increase":1%s})"), I % PerPart ? TEXT(",") : TEXT(""), I, 10 + I % 7,
				I == 0 ? TEXT(R"(,"entry":true)") : *FString::Printf(TEXT(R"(,"from":["n%d"%s])"), I - 1, I >= 25 ? *FString::Printf(TEXT(R"(,"n%d")"), I - 25) : TEXT("")));
		T.Do(FString::Printf(TEXT(R"({"do":"progression_tree","tree":"atlas","version":1,"part":%d,"parts":%d,"nodes":{%s}})"), Part + 1, Count / PerPart, *Nodes));
	}
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":1000000},{"do":"progression_open","track":"atlas","tree":"atlas"},{"do":"progression_open","track":"atlas","tree":"atlas","of":"bob"}]})"));
	auto Timed = [&](const TCHAR* What, const FString& Plan)
	{
		double Best = 1.e9;
		TSharedPtr<FJsonObject> Answer;
		for (int32 Try = 0; Try < 3; ++Try)
		{
			const double Start = FPlatformTime::Seconds();
			Answer = Clone(T.Do(Plan));
			Best = FMath::Min(Best, (FPlatformTime::Seconds() - Start) * 1000);
		}
		AddInfo(FString::Printf(TEXT("%s: %.2f ms"), What, Best));
		return Answer.ToSharedRef();
	};
	Timed(TEXT("A plan that has nothing to do with the tree"), TEXT(R"({"do":"rule_read","key":"gold"})"));
	Timed(TEXT("Quote of a node near the entry"), TEXT(R"({"do":"progression_quote","track":"atlas","node":"n3"})"));
	Timed(TEXT("View of ten nodes"), TEXT(R"({"do":"progression_view","track":"atlas","nodes":["n0","n1","n2","n3","n4","n5","n6","n7","n8","n9"]})"));
	Timed(TEXT("View of the whole tree"), TEXT(R"({"do":"progression_view","track":"atlas"})"));
	{
		// What a player's screen costs the host: the content and its text.
		const auto Question = Parse(TEXT(R"({"ask":"progression_view","track":"atlas"})"));
		double Content = 1.e9, Text = 1.e9, Numbers = 1.e9;
		for (int32 Try = 0; Try < 3; ++Try)
		{
			double Start = FPlatformTime::Seconds();
			const auto Seen = Look(*T.State, TEXT("test_world"), TEXT("alice"), *Question, 0, nullptr);
			Content = FMath::Min(Content, (FPlatformTime::Seconds() - Start) * 1000);
			if (!TestTrue(TEXT("The own tree is visible"), Seen.IsValid())) return false;
			Start = FPlatformTime::Seconds();
			const int32 Length = Json(*Seen).Len();
			Text = FMath::Min(Text, (FPlatformTime::Seconds() - Start) * 1000);
			FESGContext C;
			C.Root = Share(*T.State);
			Progression::FTrack Track(C);
			Track.Load(TEXT("atlas"));
			Progression::FPlan Plan;
			Start = FPlatformTime::Seconds();
			Progression::Compile(Track, Progression::Read(Track), {TEXT("n999")}, Plan);
			Numbers = FMath::Min(Numbers, (FPlatformTime::Seconds() - Start) * 1000);
			TestTrue(TEXT("A thousand nodes"), Length > 40000 && Plan.Names.Num() == Count);
		}
		AddInfo(FString::Printf(TEXT("Content of the whole tree: %.2f ms"), Content));
		AddInfo(FString::Printf(TEXT("Text of the whole tree: %.2f ms"), Text));
		AddInfo(FString::Printf(TEXT("Numbers for the search: %.2f ms"), Numbers));
	}
	const auto Quote = Timed(TEXT("Quote of the last node"), TEXT(R"({"do":"progression_quote","track":"atlas","node":"n999","record":true})"));
	T.Do(FString::Printf(TEXT(R"({"do":"progression_buy","track":"atlas","quote":"%s"})"), *Str(*Quote, TEXT("quote"))));
	TestEqual(TEXT("The last node is owned"), T.Rank(TEXT("atlas"), TEXT("n999")), int64(1));
	int32 Largest = 0;
	const auto& Module = *Obj(*T.State, TEXT("progression"));
	for (const auto& Family : Module.Values)
		if (Family.Value->Type == EJson::Object) for (const auto& Row : Family.Value->AsObject()->Values) if (Row.Value->Type == EJson::Object) Largest = FMath::Max(Largest, Json(*Row.Value->AsObject()).Len());
	TestTrue(FString::Printf(TEXT("The largest row has %d characters"), Largest), Largest < 65536);
	return true;
}
#endif
