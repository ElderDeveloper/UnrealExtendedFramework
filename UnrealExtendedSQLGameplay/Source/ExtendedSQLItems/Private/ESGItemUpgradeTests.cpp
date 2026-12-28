// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "ESGItemUpkeep.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Tests
{
	// The rows of a world that an earlier release saved: whole requests inside jobs, holds and attempts, bare
	// numbers as generations, slices with an explicit start, no birth of containers and no view of their own.
	static const TCHAR* EarlierWorld = TEXT(R"({"rules":{"facts":{},"history":{},"seq":0},"items":{
		"catalog":{"ore":{"do":"item_define","item":"ore","max_stack":20,"weight":0.123456},"bar":{"do":"item_define","item":"bar","max_stack":5},
			"part":{"do":"item_define","item":"part","title":5},"sword":{"do":"item_define","item":"sword","bind":true}},
		"containers":{"bag":{"owner":"alice","slots":8,"weight":1.5},"tray":{"owner":"alice","weight":0},"field":{"owner":"world","world":true,"weight":0},
			"chest":{"owner":"party","shared":true,"weight":0,"access":{"alice":{"generation":4,"read_only":false,"until":900}}}},
		"stacks":{
			"lot":{"birth":1,"container":"bag","count":5,"cost":10,"custody":1,"item":"ore","quality":0,"revision":3,"content_revision":1,"slot":0,"hold":"keep",
				"lots":[{"birth":1,"cost":17,"end":3,"origin":"s1","start":0,"units":8},{"birth":1,"cost":17,"end":5,"origin":"s1","start":3,"units":8}]},
			"coal":{"birth":2,"container":"bag","count":2,"custody":1,"item":"ore","quality":0,"revision":2,"slot":1,"hold":"smelt","lots":[{"birth":2,"end":2,"origin":"s1","units":2}]},
			"blade":{"birth":3,"container":"bag","count":1,"custody":1,"item":"part","quality":1,"revision":1,"slot":2,"lots":[{"birth":3,"end":1,"origin":"s1","units":1}]},
			"drop":{"birth":4,"bound":"world","container":"field","count":1,"custody":1,"item":"sword","quality":0,"revision":1,"slot":0,"spawn":1,"lots":[{"birth":4,"end":1,"origin":"s1","units":1}]}},
		"holds":{"keep":{"do":"item_hold","generation":2,"hold":"keep","issuer":"alice","stacks":["lot"]},
			"smelt":{"do":"item_job_start","duration":20,"generation":1,"hold":"smelt","issuer":"alice","job":"smelt","job_hold":true,"lane":"fire","output":{"item":"bar","to":"tray"},"stacks":["coal"]}},
		"generations":{"keep":2,"smelt":1,"done":1,"ready":1},
		"jobs":{"smelt":{"currency":"coins","do":"item_job_start","due":120,"duration":20,"fee":6,"generation":1,"hold":"smelt","issuer":"alice","job":"smelt","job_hold":true,"lane":"fire","output":{"item":"bar","to":"tray"},"stacks":["coal"],"status":"active"},
			"ready":{"do":"item_job_start","due":0,"generation":1,"hold":"ready","issuer":"alice","job":"ready","job_hold":true,"output":{"item":"bar","to":"tray","count":2},"byproducts":[{"item":"ore","to":"tray"}],"stacks":["gone"],"status":"claim"},
			"done":{"do":"item_job_start","due":0,"generation":1,"hold":"done","issuer":"alice","job":"done","job_hold":true,"output":{"item":"bar","to":"tray"},"stacks":["gone"],"status":"collected"}},
		"attempts":{"open":{"attempt":"open","birth":3,"chance":1,"container":"bag","content_revision":0,"custody":1,"deadline":500,"do":"item_attempt_start","failure":"none","fee":{"from":"bag","item":"ore"},"issuer":"alice","stack":"blade","status":"pending",
				"escrow":[{"piece":{"birth":5,"container":"bag","cost":4,"count":1,"custody":1,"item":"ore","quality":0,"revision":1,"slot":4,"lots":[{"birth":5,"cost":4,"end":1,"origin":"s1","units":1}]},"stack":"paid"}]},
			"guarded":{"attempt":"guarded","birth":3,"chance":0.5,"container":"bag","content_revision":0,"custody":1,"deadline":500,"do":"item_attempt_start","failure":"destroy","fee":{"from":"bag","item":"ore"},"protection":{"from":"bag","item":"part"},"issuer":"alice","stack":"blade","status":"pending","escrow":[]},
			"lost":{"attempt":"lost","birth":3,"container":"bag","custody":1,"deadline":90,"do":"item_attempt_start","fee":{"from":"bag","item":"ore"},"issuer":"alice","reason":"timeout","stack":"blade","status":"forfeited"}},
		"created":5,"sequence":7,"spawn_sequence":1,"access_sequence":4,"view_revision":37,"pins":{},"grants":{}}})");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemEarlierRows, "UnrealExtendedSQLGameplay.Items.EarlierRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemEarlierRows::RunTest(const FString&)
{
	using namespace ESG;
	auto Family = [](const World::FFixture& T, const TCHAR* Name) { const auto* Rows = Obj(*Obj(*T.State,TEXT("items")),Name); return Rows ? *Rows : FJsonObject(); };
	{
		// The work that was under way goes on without an opening.
		World::FFixture T{*this};
		T.State = Parse(Tests::EarlierWorld);
		if (!TestTrue(TEXT("The saved rows are readable"),Obj(*T.State,TEXT("items")) != nullptr)) return false;
		T.Execute(TEXT(R"({"do":"item_inspect","stack":"lot"})"),100);
		TestTrue(TEXT("An earlier stack reads as before"),Int(*T.Result,TEXT("count")) == 5 && Int(*T.Result,TEXT("cost")) == 10);
		T.Execute(TEXT(R"({"do":"item_release","hold":"keep","generation":1})"),100,TEXT("alice"),TEXT("wrong_hold"));
		T.Execute(TEXT(R"({"do":"item_release","hold":"keep","generation":2})"),100);
		T.Execute(TEXT(R"({"do":"item_hold","hold":"keep","stacks":["lot"]})"),100);
		TestEqual(TEXT("A bare number counts on"),Int(*T.Result,TEXT("generation")),int64(3));
		T.Execute(TEXT(R"({"do":"item_release","hold":"keep","generation":3})"),100);
		// The bare numbers of the first release leave when the world opens. No name starts below the highest of them.
		T.Execute(TEXT(R"({"do":"item_hold","hold":"done","stacks":["lot"]})"),100);
		TestTrue(TEXT("Numbers never start again"),Int(*T.Result,TEXT("generation")) > 1);
		T.Execute(FString::Printf(TEXT(R"({"do":"item_release","hold":"done","generation":%lld})"),Int(*T.Result,TEXT("generation"))),100);
		T.Execute(TEXT(R"({"do":"item_take","from":"bag","stack":"lot","count":2})"),100);
		T.Execute(TEXT(R"({"do":"item_inspect","stack":"lot"})"),100);
		TestTrue(TEXT("Neighbouring slices became one and kept the exact share"),Arr(*T.Result,TEXT("lots")).Num() == 1 && Int(*T.Result,TEXT("cost")) == 6 && Int(*T.Result,TEXT("count")) == 3);
		T.Execute(TEXT(R"({"do":"item_job_complete","job":"smelt"})"),119,TEXT("alice"),TEXT("not_ready"));
		T.Execute(TEXT(R"({"do":"item_job_complete","job":"smelt"})"),120);
		T.Execute(TEXT(R"({"do":"item_job_collect","job":"smelt"})"),121);
		T.Execute(TEXT(R"({"do":"item_job_collect","job":"ready"})"),121);
		T.Execute(TEXT(R"({"do":"item_job_collect","job":"ready"})"),121,TEXT("alice"),TEXT("not_ready"));
		T.Execute(TEXT(R"({"do":"item_job_collect","job":"done"})"),121,TEXT("alice"),TEXT("not_ready"));
		T.Execute(TEXT(R"({"do":"item_count","from":"tray","item":"bar"})"),121);
		TestEqual(TEXT("One bar of the job and two of the claim"),Int(*T.Result,TEXT("count")),int64(3));
		T.Execute(TEXT(R"({"do":"item_attempt_end","attempt":"open","disconnect":true})"),122);
		T.Execute(TEXT(R"({"do":"item_attempt_end","attempt":"open","to":"bag"})"),123);
		T.Execute(TEXT(R"({"do":"item_inspect","stack":"lot"})"),123);
		TestTrue(TEXT("The paid piece is back and brought its cost"),Int(*T.Result,TEXT("count")) == 4 && Int(*T.Result,TEXT("cost")) == 10);
		T.Execute(TEXT(R"({"do":"item_attempt_end","attempt":"guarded","draw":0.9})"),123);
		TestTrue(TEXT("The protection that was paid still protects"),Str(*T.Result,TEXT("status")) == TEXT("protected") && Bool(*T.Result,TEXT("protected")));
		// An item that an earlier release bound to the ground can be picked up and binds to its first player.
		T.Execute(TEXT(R"({"do":"item_move","stack":"drop","from":"field","to":"bag","spawn":1,"verified":true})"),124);
		T.Execute(TEXT(R"({"do":"item_inspect","stack":"drop"})"),124);
		TestEqual(TEXT("Bound to the player"),Str(*T.Result,TEXT("bound")),FString(TEXT("alice")));
	}
	{
		// A cancelled job of an earlier release returns its inputs and its whole fee.
		World::FFixture T{*this};
		T.State = Parse(Tests::EarlierWorld);
		T.Execute(TEXT(R"({"do":"item_job_cancel","job":"smelt"})"),110);
		T.Execute(TEXT(R"({"do":"rule_read","key":"coins"})"),110);
		TestEqual(TEXT("Fee returned"),Int(*T.Result,TEXT("value")),int64(6));
		T.Execute(TEXT(R"({"do":"item_take","from":"bag","stack":"coal","count":2})"),110);
	}
	{
		// The opening closes chests, gives finished work an end and reports nothing here.
		World::FFixture T{*this};
		T.State = Parse(Tests::EarlierWorld);
		for (int32 Page=0; Page<8; ++Page)
		{
			T.Execute(TEXT(R"({"do":"rule_open","session":"second","limit":2})"),130,TEXT("alarm"));
			if (!Bool(*T.Result,TEXT("more"))) break;
		}
		TestEqual(TEXT("Open"),Str(*T.Result,TEXT("status")),FString(TEXT("open")));
		TestTrue(TEXT("No problems"),!T.Result->HasField(TEXT("problems")));
		TestTrue(TEXT("The chest is closed"),!Obj(Family(T,TEXT("containers")),TEXT("chest"))->HasField(TEXT("access")));
		const auto Jobs = Family(T,TEXT("jobs")), Attempts = Family(T,TEXT("attempts"));
		TestTrue(TEXT("Finished work ended"),Obj(Jobs,TEXT("done"))->HasField(TEXT("closed_at")) && Obj(Attempts,TEXT("lost"))->HasField(TEXT("closed_at")) && !Obj(Jobs,TEXT("done"))->HasField(TEXT("output")));
		TestTrue(TEXT("Open work stays"),Str(*Obj(Jobs,TEXT("smelt")),TEXT("status")) == TEXT("active") && Str(*Obj(Jobs,TEXT("ready")),TEXT("status")) == TEXT("claim") && Str(*Obj(Attempts,TEXT("open")),TEXT("status")) == TEXT("pending"));
		TestEqual(TEXT("The next deadline is the job"),ESGItems::NextItemWork(*T.State,110),int64(120));
		// A definition with liberties of the earlier release can still get a new cap. A new definition cannot have them.
		T.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","max_stack":30},{"item":"part","retired":true}]})"),131);
		T.Execute(TEXT(R"({"do":"item_migrate","revision":1,"updates":[{"item":"ore","title":"Ore"}]})"),132,TEXT("alice"),TEXT("invalid_item"));
		T.Execute(TEXT(R"({"do":"item_migrate","revision":1,"updates":[{"item":"ore","title":"Ore","weight":0.12}]})"),132);
		T.Execute(TEXT(R"({"do":"rule_prune","before":131})"),140,TEXT("alarm"));
		T.Execute(TEXT(R"({"do":"item_job_status","job":"done"})"),140,TEXT("alice"),TEXT("unknown_job"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemSmallEvents, "UnrealExtendedSQLGameplay.Items.SmallEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemSmallEvents::RunTest(const FString&)
{
	using namespace ESG;
	// Sorting a full bag must not write the whole bag into the event log each time.
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Request = TEXT("seed");
	auto State = MakeShared<FJsonObject>();
	if (!TestTrue(TEXT("Seed"),Evaluate(R,*Parse(TEXT(R"({"do":[{"do":"item_define","item":"gem"},{"do":"item_container_add","container":"bag","owner":"alice","slots":128},{"do":"item_container_add","container":"box","owner":"alice","slots":128},
		{"do":"item_give","item":"gem","to":"bag","count":128}]})")),State).bAccepted)) return false;
	auto Plan = MakeShared<FJsonObject>();
	Plan->SetStringField(TEXT("do"),TEXT("item_move"));
	TArray<TSharedPtr<FJsonValue>> Lines;
	for (int32 I=128; I>0; --I) Lines.Add(MakeShared<FJsonValueObject>(Parse(FString::Printf(TEXT(R"({"stack":"stack_%d","from":"bag","to":"box"})"),I))));
	Plan->SetArrayField(TEXT("moves"),Lines);
	R.Request = TEXT("all");
	const auto Moved = Evaluate(R,*Plan,State);
	TestTrue(TEXT("Moved ") + Moved.Reason,Moved.bAccepted && Moved.Events.Num() == 1);
	for (const auto& E : Moved.Events) TestTrue(TEXT("Small event"),Json(*E->AsObject()).Len() < 300);
	R.Request = TEXT("sort");
	const auto Sorted = Evaluate(R,*Parse(TEXT(R"({"do":"item_tidy","container":"box"})")),State);
	TestTrue(TEXT("Sorted ") + Sorted.Reason,Sorted.bAccepted && Sorted.Events.Num() == 1 && Json(*Sorted.Events[0]->AsObject()).Len() < 300);
	return true;
}

// A small price against every possible way to pay it. The best one uses as many units as it can of the most
// preferred copy, then of the next one. The order of the lines must not matter.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemPriceModel, "UnrealExtendedSQLGameplay.Items.PriceModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemPriceModel::RunTest(const FString&)
{
	using namespace ESG;
	const TCHAR* Names[] = {TEXT("red"),TEXT("blue"),TEXT("green")};
	const int32 Lasts[] = {50,100,0};
	int32 Paid = 0, Refused = 0;
	for (int32 Seed=0; Seed<400; ++Seed)
	{
		FRandomStream Random(Seed);
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("seed");
		auto State = MakeShared<FJsonObject>();
		FString Plan = TEXT(R"({"do":[{"do":"item_define","item":"red","max_stack":3,"lasts":50},{"do":"item_define","item":"blue","max_stack":3,"lasts":100},{"do":"item_define","item":"green","max_stack":3},{"do":"item_container_add","container":"bag","owner":"alice"})");
		struct FCopy { int32 Item = 0, Count = 0, Slot = 0; bool bLocked = false; };
		TArray<FCopy> Copies;
		const int32 Stacks = Random.RandRange(2,5);
		for (int32 I=0; I<Stacks; ++I)
		{
			FCopy C;
			C.Item = Random.RandRange(0,2);
			C.Count = Random.RandRange(1,3);
			C.Slot = I;
			C.bLocked = Random.RandRange(0,4) == 0;
			Plan += FString::Printf(TEXT(R"(,{"do":"item_give","item":"%s","to":"bag","stack":"s%d","count":%d,"slot":%d,"separate":true})"),Names[C.Item],I,C.Count,I);
			if (C.bLocked) Plan += FString::Printf(TEXT(R"(,{"do":"item_change","stack":"s%d","revision":1,"locked":true})"),I);
			Copies.Add(C);
		}
		if (!TestTrue(TEXT("Seed"),Evaluate(R,*Parse(Plan + TEXT("]}")),State).bAccepted)) return false;
		struct FLine { int32 Mask = 0, Count = 0; };
		TArray<FLine> Lines;
		int32 Need = 0;
		for (int32 I=Random.RandRange(1,3); I>0; --I)
		{
			FLine L;
			L.Mask = Random.RandRange(1,7);
			L.Count = Random.RandRange(1,3);
			Lines.Add(L);
			Need += L.Count;
		}
		TArray<FCopy> Order = Copies;
		Order.Sort([&](const FCopy& L, const FCopy& Q)
		{
			const int32 X = Lasts[L.Item] ? Lasts[L.Item] : 1000, Y = Lasts[Q.Item] ? Lasts[Q.Item] : 1000;
			return L.bLocked != Q.bLocked ? Q.bLocked : X != Y ? X < Y : L.Slot < Q.Slot;
		});
		// A choice of units pays if every group of lines finds enough units that only it can use.
		auto Pays = [&](const TArray<int32>& Use)
		{
			for (int32 Group=1; Group<(1 << Lines.Num()); ++Group)
			{
				int32 Wanted = 0, Items = 0, Have = 0;
				for (int32 I=0; I<Lines.Num(); ++I) if (Group & (1 << I)) { Wanted += Lines[I].Count; Items |= Lines[I].Mask; }
				for (int32 I=0; I<Order.Num(); ++I) if (Items & (1 << Order[I].Item)) Have += Use[I];
				if (Have < Wanted) return false;
			}
			return true;
		};
		TArray<int32> Best, Use;
		Use.SetNumZeroed(Order.Num());
		TFunction<bool(int32,int32)> Search = [&](int32 I, int32 Left)
		{
			if (I == Order.Num())
			{
				if (Left || !Pays(Use)) return false;
				Best = Use;
				return true;
			}
			for (int32 N=FMath::Min(Left,Order[I].Count); N>=0; --N)
			{
				Use[I] = N;
				if (Search(I + 1,Left - N)) return true;
			}
			Use[I] = 0;
			return false;
		};
		const bool bPossible = Search(0,Need);
		for (const bool bBackwards : {false,true})
		{
			FString Price;
			for (int32 I=0; I<Lines.Num(); ++I)
			{
				const auto& L = Lines[bBackwards ? Lines.Num() - 1 - I : I];
				FString Any;
				for (int32 K=0; K<3; ++K) if (L.Mask & (1 << K)) Any += FString(Any.IsEmpty() ? TEXT("\"") : TEXT(",\"")) + Names[K] + TEXT("\"");
				Price += FString::Printf(TEXT(R"(%s{"any":[%s],"count":%d})"),I ? TEXT(",") : TEXT(""),*Any,L.Count);
			}
			R.Request = bBackwards ? TEXT("back") : TEXT("quote");
			auto Copy = State;
			const auto Quote = Evaluate(R,*Parse(TEXT(R"({"do":"item_quote","from":"bag","price":[)") + Price + TEXT("]}")),Copy);
			FString Mine, Theirs;
			if (bPossible) for (int32 I=0; I<Order.Num(); ++I) if (Best[I]) Mine += FString::Printf(TEXT("s%d=%d "),Order[I].Slot,Best[I]);
			const auto Answer = Parse(Quote.Output);
			for (const auto& V : Arr(*Answer,TEXT("selection"))) Theirs += FString::Printf(TEXT("%s=%lld "),*Str(*V->AsObject(),TEXT("stack")),Int(*V->AsObject(),TEXT("count")));
			if (Quote.bAccepted != bPossible || Mine != Theirs || (!bPossible && Quote.Reason != TEXT("missing")))
			{
				AddError(FString::Printf(TEXT("Price %d: expected %s, got %s %s for [%s] in %s"),Seed,*Mine,*Quote.Reason,*Theirs,*Price,*Plan));
				return false;
			}
		}
		++(bPossible ? Paid : Refused);
	}
	AddInfo(FString::Printf(TEXT("400 random prices in both orders, %d paid and %d impossible"),Paid,Refused));
	return TestTrue(TEXT("Both kinds were played"),Paid > 50 && Refused > 50);
}
#endif
