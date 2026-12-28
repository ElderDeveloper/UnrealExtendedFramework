// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if WITH_DEV_AUTOMATION_TESTS

// The cost of an operation follows the containers that it touches. The same purchase, move and sort run in a small
// and in a large world. The bound is wide, because the machine may be busy, but work that grows with the world
// or with the square of a bag does not fit into it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemLargeWorld, "UnrealExtendedSQLGameplay.Items.LargeWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemLargeWorld::RunTest(const FString&)
{
	using namespace ESG;
	struct FSize { int32 Bags, Stacks; };
	TMap<FString,double> First;
	// A run that compares all rows after every step measures the comparison. It plays small worlds only.
	const bool bCompare = FParse::Param(FCommandLine::Get(),TEXT("ESGVerifyImages"));
	for (const FSize Size : {FSize{3,100},FSize{100,1000},FSize{400,3000},FSize{400,6000}})
	{
		if (bCompare && Size.Stacks > 100) continue;
		TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
		int32 Request = 0;
		FString Problem;
		// The fastest of several runs, so another program on the machine disturbs little.
		auto Time = [&](const TCHAR* Name, const FString& Plan, int32 Runs, const FString& Back = FString())
		{
			FESGRequest R;
			R.Scope = TEXT("test_world");
			R.Issuer = TEXT("alice");
			double Best = MAX_dbl;
			for (int32 I=0; I<Runs * (Back.IsEmpty() ? 1 : 2) && Problem.IsEmpty(); ++I)
			{
				const bool bBack = I % 2 && !Back.IsEmpty();
				const auto Parsed = Parse(bBack ? Back : Plan);
				R.Request = FString::Printf(TEXT("r%d"),++Request);
				const double Start = FPlatformTime::Seconds();
				const auto Reply = Evaluate(R,*Parsed,State);
				Best = FMath::Min(Best,(FPlatformTime::Seconds() - Start) * 1000.);
				if (!Reply.bAccepted) Problem = FString(Name) + TEXT(": ") + Reply.Reason;
			}
			return Best;
		};
		FString Setup = TEXT(R"({"do":[{"do":"item_define","item":"pearl"},{"do":"item_define","item":"ore","max_stack":100000},{"do":"item_container_add","container":"a","owner":"alice","slots":40},{"do":"item_container_add","container":"b","owner":"alice","slots":40},)")
			TEXT(R"({"do":"item_give","item":"pearl","to":"a","stack":"m"},{"do":"item_give","item":"ore","to":"a","stack":"ore","count":1000}]})");
		Time(TEXT("setup"),Setup,1);
		const int32 Each = Size.Stacks / Size.Bags;
		for (int32 Bag=0; Bag<Size.Bags && Problem.IsEmpty(); Bag+=50)
		{
			FString Plan = TEXT(R"({"do":[)");
			for (int32 I=Bag; I<FMath::Min(Bag + 50,Size.Bags); ++I)
				Plan += FString::Printf(TEXT(R"(%s{"do":"item_container_add","container":"p%d","owner":"player_%d"},{"do":"item_give","item":"pearl","to":"p%d","count":%d})"),I == Bag ? TEXT("") : TEXT(","),I,I,I,Each);
			Time(TEXT("fill"),Plan + TEXT("]}"),1);
		}
		FString Many = TEXT(R"({"do":[)");
		for (int32 I=0; I<200; ++I) Many += FString::Printf(TEXT(R"(%s{"do":"item_give","item":"ore","to":"b","cost":%d})"),I ? TEXT(",") : TEXT(""),I % 7);
		TMap<FString,double> Took;
		Took.Add(TEXT("nothing"),Time(TEXT("nothing"),TEXT(R"({"do":"rule_change","key":"tick","amount":1})"),12));
		Took.Add(TEXT("move"),Time(TEXT("move"),TEXT(R"({"do":"item_move","stack":"m","from":"a","to":"b"})"),12,TEXT(R"({"do":"item_move","stack":"m","from":"b","to":"a"})")));
		Took.Add(TEXT("count"),Time(TEXT("count"),TEXT(R"({"do":"item_count","from":"a","item":"ore"})"),12));
		Took.Add(TEXT("pay"),Time(TEXT("pay"),TEXT(R"({"do":"item_take","from":"a","item":"ore","count":3})"),12));
		Took.Add(TEXT("add 200"),Time(TEXT("add 200"),Many + TEXT("]}"),4));
		FString Line;
		for (const auto& Pair : Took)
		{
			Line += FString::Printf(TEXT("%s %.3f ms, "),*Pair.Key,Pair.Value);
			if (!First.Contains(Pair.Key)) First.Add(Pair.Key,Pair.Value);
			else if (Pair.Key != TEXT("nothing") && !bCompare) TestTrue(FString::Printf(TEXT("%s took %.3f ms with %d stacks and %.3f ms with 100"),*Pair.Key,Pair.Value,Size.Stacks,First[Pair.Key]),Pair.Value < 20. * First[Pair.Key] + 10.);
		}
		AddInfo(FString::Printf(TEXT("%d containers, %d stacks: %s"),Size.Bags,Size.Stacks,*Line));
		if (!TestTrue(Problem.IsEmpty() ? FString(TEXT("Played")) : Problem,Problem.IsEmpty())) return false;
	}
	for (const int32 Stacks : {500,1000,2000,4000})
	{
		if (bCompare && Stacks > 500) continue;
		// One storage room. The first sort combines half of the stacks, the second finds nothing to do.
		TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		FString Reason;
		auto Run = [&](const FString& Plan)
		{
			R.Request += TEXT("x");
			const auto Parsed = Parse(Plan);
			const double Start = FPlatformTime::Seconds();
			const auto Reply = Evaluate(R,*Parsed,State);
			if (!Reply.bAccepted) Reason = Reply.Reason;
			return (FPlatformTime::Seconds() - Start) * 1000.;
		};
		FString Plan = TEXT(R"({"do":[{"do":"item_container_add","container":"store","owner":"alice"})");
		for (int32 I=0; I<50; ++I)
			Plan += FString::Printf(TEXT(R"(,{"do":"item_define","item":"kind_%d","title":"Kind %d","max_stack":2},{"do":"item_give","item":"kind_%d","to":"store","count":%d},{"do":"item_give","item":"kind_%d","to":"store","separate":true},{"do":"item_give","item":"kind_%d","to":"store","separate":true})"),
				I,49 - I,I,2 * (Stacks / 50 - 2),I,I);
		Run(Plan + TEXT("]}"));
		const double Sort = Run(TEXT(R"({"do":"item_tidy","container":"store","sort":"title"})")), Again = Run(TEXT(R"({"do":"item_tidy","container":"store","sort":"title"})"));
		const double Give = Run(TEXT(R"({"do":"item_give","item":"kind_7","to":"store"})")), Move = Run(TEXT(R"({"do":"item_move","stack":"stack_1","from":"store","to":"store","slot":60000})"));
		AddInfo(FString::Printf(TEXT("One container with %d stacks: sort %.2f ms, again %.2f ms, one more %.2f ms, a move inside %.2f ms"),Stacks,Sort,Again,Give,Move));
		if (!TestTrue(TEXT("Sorted ") + Reason,Reason.IsEmpty()) || !TestTrue(TEXT("A sort stays short"),bCompare || Sort < 1500.)) return false;
	}
	return true;
}
#endif
