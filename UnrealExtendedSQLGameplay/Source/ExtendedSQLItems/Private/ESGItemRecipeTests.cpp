// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemJobTrace, "UnrealExtendedSQLGameplay.Items.OutputProvenance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemJobTrace::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":[
		{"do":"item_define","item":"raw","max_stack":20},{"do":"item_define","item":"bar","max_stack":20},
		{"do":"item_container_add","container":"bag","owner":"alice"},
		{"do":"item_give","item":"raw","to":"bag","count":3},
		{"do":"item_give","item":"bar","to":"bag"},
		{"do":"item_recipe","recipe":"roll","revision":0,"route":"press","lane":"mill","price":[{"item":"raw"}],"output":{"item":"bar"}},
		{"do":"item_recipe","recipe":"marked","revision":0,"route":"press","lane":"mill","price":[{"item":"raw"}],"output":{"item":"bar","provenance":"fixed"}}
	]})"));
	T.Execute(TEXT(R"({"do":"item_job_quote","recipe":"marked","route":"press","from":"bag","to":"bag","trace_output":true})"),0,TEXT("alice"),TEXT("invalid_output"));
	for (const TCHAR* Name : {TEXT("first"),TEXT("second")})
	{
		auto Order=Parse(TEXT(R"({"do":"item_job_quote","recipe":"roll","route":"press","from":"bag","to":"bag","trace_output":true})"));
		T.Execute(Json(*Order));
		const FString Offer=Str(*T.Result,TEXT("quote"));
		if (!TestFalse(TEXT("Quoted with trace"),Offer.IsEmpty())) return false;
		Order->SetStringField(TEXT("quote"),Offer);
		Order->SetStringField(TEXT("job"),Name);
		Order->SetStringField(TEXT("do"),TEXT("item_job_start"));
		Order->SetBoolField(TEXT("auto"),true);
		Order->RemoveField(TEXT("trace_output"));
		T.Execute(Json(*Order),0,TEXT("alice"),TEXT("stale_quote"));
		Order->SetBoolField(TEXT("trace_output"),true);
		T.Execute(Json(*Order));
		T.Execute(FString::Printf(TEXT(R"({"do":"item_job_complete","job":"%s"})"),Name));
	}
	for (const TCHAR* Name : {TEXT("first"),TEXT("second")})
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"item_count","from":"bag","item":"bar","provenance":"%s"})"),Name));
		TestEqual(TEXT("Exactly one product per job"),Int(*T.Result,TEXT("count")),int64(1));
	}
	T.Execute(TEXT(R"({"do":"item_count","from":"bag","item":"bar"})"));
	TestEqual(TEXT("Existing stock was preserved"),Int(*T.Result,TEXT("count")),int64(3));
	return !HasAnyErrors();
}

// A recipe from the quote on the screen to the product in the bag. The quote is a check sum, so a file cannot name it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemRecipes, "UnrealExtendedSQLGameplay.Items.Recipes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemRecipes::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	auto Quote = [&](const TCHAR* Order, int64 Now, const TCHAR* Failure = TEXT(""))
	{
		const auto Ask = Parse(Order);
		Ask->SetStringField(TEXT("do"),TEXT("item_job_quote"));
		T.Execute(Json(*Ask),Now,TEXT("alice"),Failure);
		return Str(*T.Result,TEXT("quote"));
	};
	auto Start = [&](const TCHAR* Job, const TCHAR* Order, const FString& Known, int64 Now, const TCHAR* Failure = TEXT(""))
	{
		const auto Go = Parse(Order);
		Go->SetStringField(TEXT("do"),TEXT("item_job_start"));
		Go->SetStringField(TEXT("job"),Job);
		Go->SetStringField(TEXT("quote"),Known);
		T.Execute(Json(*Go),Now,TEXT("alice"),Failure);
	};
	auto Units = [&](const TCHAR* Bag, const TCHAR* Item, int64 Now)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"item_count","from":"%s","item":"%s"})"),Bag,Item),Now);
		return Int(*T.Result,TEXT("count"),-1);
	};
	auto Fact = [&](const TCHAR* Key, int64 Now)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"),Key),Now);
		return Int(*T.Result,TEXT("value"),-1);
	};
	T.Execute(TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":20},{"do":"item_define","item":"coal","max_stack":20},{"do":"item_define","item":"bar","max_stack":20},{"do":"item_define","item":"slag","max_stack":20},{"do":"item_define","item":"flask"},
		{"do":"item_define","item":"hammer","fields":{"edge":{"type":"int","min":0,"max":50}}},{"do":"item_define","item":"blade","tags":["weapon"]},
		{"do":"item_container_add","container":"bag","owner":"alice"},{"do":"item_container_add","container":"furnace","owner":"alice","role":"machine"},{"do":"item_container_add","container":"tray","owner":"alice"},
		{"do":"item_give","item":"ore","to":"bag","stack":"plain","count":6,"cost":60,"quality":1},{"do":"item_give","item":"ore","to":"bag","stack":"fine","count":4,"cost":80,"quality":3},
		{"do":"item_give","item":"coal","to":"bag","count":5,"cost":50},{"do":"item_give","item":"coal","to":"furnace","count":5,"cost":5},
		{"do":"item_give","item":"hammer","to":"bag","stack":"hammer","state":{"edge":4}},{"do":"item_give","item":"blade","to":"bag","stack":"blade","quality":1},
		{"do":"rule_change","key":"coins","amount":100},{"do":"rule_change","key":"skill","amount":1},
		{"do":"item_recipe","recipe":"smelt","revision":0,"route":"forge","lane":"fire","duration":100,"fee":5,"currency":"coins","learned_fact":"learned","level_fact":"skill","min_level":2,
			"price":[{"item":"ore","count":2},{"item":"coal","fuel":true}],"tools":[{"item":"hammer","wear":{"edge":2},"breaks":true}],"catalysts":[{"item":"flask"}],
			"output":{"item":"bar"},"byproducts":[{"item":"slag"}],"quality":{"from":"mean","lines":[0],"plus":1,"per_level":0.5,"most":9,"step":0.5},"costs":"inputs_and_fee"},
		{"do":"item_recipe","recipe":"guess","revision":0,"route":"forge","lane":"bench","price":[{"item":"ore","count":4}],"output":{"item":"bar"},"failure":{"chance":1,"returns":0.5,"gives":[{"item":"slag","count":2}]}},
		{"do":"item_recipe","recipe":"sharpen","revision":0,"route":"grind","lane":"bench","duration":5,"price":[{"item":"coal"}],"upgrade":{"tag":"weapon","add":{"quality":1},"most":2}}
	]})"));
	const TCHAR* Smelt = TEXT(R"({"recipe":"smelt","route":"forge","units":2,"from":"bag","to":"tray","fuel_from":"furnace"})");
	const TCHAR* WhyNot = TEXT(R"({"recipe":"smelt","route":"forge","units":2,"from":"bag","to":"tray","fuel_from":"furnace","explain":true})");
	Quote(Smelt,0,TEXT("not_learned"));
	T.Execute(TEXT(R"({"do":"rule_change","key":"learned","amount":1})"));
	Quote(Smelt,0,TEXT("low_level"));
	T.Execute(TEXT(R"({"do":"rule_change","key":"skill","amount":2})"));
	Quote(WhyNot,0);
	TestTrue(TEXT("The missing flask is named"),!Bool(*T.Result,TEXT("value"),true) && Str(*T.Result,TEXT("reason")) == TEXT("missing") && Arr(*T.Result,TEXT("missing")).Num() == 1 &&
		Int(*Arr(*T.Result,TEXT("missing"))[0]->AsObject(),TEXT("line")) == 3 && Str(*Arr(*T.Result,TEXT("missing"))[0]->AsObject(),TEXT("item")) == TEXT("flask"));
	T.Execute(TEXT(R"({"do":"item_give","item":"flask","to":"bag"})"));
	const FString Old = Quote(Smelt,0);
	TestTrue(TEXT("Quality, fee and time of the quote"),Num(*Obj(*T.Result,TEXT("output")),TEXT("quality")) == 3.5 && Int(*T.Result,TEXT("fee")) == 10 && Int(*T.Result,TEXT("duration")) == 100 && Int(*T.Result,TEXT("level")) == 3);
	T.Execute(TEXT(R"({"do":"item_take","from":"bag","stack":"plain","count":1})"));
	Start(TEXT("bars"),Smelt,Old,0,TEXT("stale_quote"));
	Start(TEXT("bars"),Smelt,Quote(Smelt,0),0);
	TestEqual(TEXT("The fee is paid once"),Fact(TEXT("coins"),0),int64(90));
	T.Execute(TEXT(R"({"do":"item_count","from":"furnace","item":"coal"})"));
	TestTrue(TEXT("Only the furnace burns"),Int(*T.Result,TEXT("reserved")) == 2 && Units(TEXT("bag"),TEXT("coal"),0) == 5);
	T.Execute(TEXT(R"({"do":"item_change","stack":"hammer","revision":2,"add":{"edge":-1}})"),1,TEXT("alice"),TEXT("changed_already"));
	// The running job keeps its recipe.
	T.Execute(TEXT(R"({"do":"item_recipe","recipe":"smelt","revision":1,"remove":true})"),2);
	T.Execute(TEXT(R"({"do":"item_job_complete","job":"bars"})"),99,TEXT("alice"),TEXT("not_ready"));
	T.Execute(TEXT(R"({"do":"item_job_complete","job":"bars"})"),100);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"bars"})"),101);
	T.Execute(TEXT(R"({"do":"item_count","from":"tray","item":"bar"})"),101);
	TestEqual(TEXT("One bar so far"),Int(*T.Result,TEXT("count")),int64(1));
	T.Execute(TEXT(R"({"do":"item_quote","from":"tray","price":[{"item":"bar"}]})"),101);
	const FString Bar = Str(*Arr(*T.Result,TEXT("selection"))[0]->AsObject(),TEXT("stack"));
	T.Execute(TEXT(R"({"do":"item_inspect","stack":")") + Bar + TEXT(R"("})"),101);
	const auto* Parts = Obj(*T.Result,TEXT("cost_parts"));
	TestTrue(TEXT("It costs what went into it"),Num(*T.Result,TEXT("quality")) == 3.5 && Int(*T.Result,TEXT("cost")) == 26 && Parts && Int(*Parts,TEXT("ore")) == 20 && Int(*Parts,TEXT("coal")) == 1 && Int(*Parts,TEXT("fee")) == 5);
	T.Execute(TEXT(R"({"do":"item_job_complete","job":"bars"})"),200);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"bars"})"),200);
	TestTrue(TEXT("Two bars, two slag, the ore is spent"),Units(TEXT("tray"),TEXT("bar"),200) == 2 && Units(TEXT("tray"),TEXT("slag"),200) == 2 && Units(TEXT("bag"),TEXT("ore"),200) == 5 && Units(TEXT("furnace"),TEXT("coal"),200) == 3);
	TestTrue(TEXT("The hammer broke, the flask stayed"),Units(TEXT("bag"),TEXT("hammer"),200) == 0 && Units(TEXT("bag"),TEXT("flask"),200) == 1);
	Quote(Smelt,201,TEXT("invalid_route"));

	// It always fails, returns half of the ore and leaves slag.
	const TCHAR* Guess = TEXT(R"({"recipe":"guess","route":"forge","from":"bag","to":"tray"})");
	Start(TEXT("trial"),Guess,Quote(Guess,210),210);
	T.Execute(TEXT(R"({"do":"item_job_complete","job":"trial"})"),210);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"trial"})"),210);
	TestTrue(TEXT("Half comes back"),Units(TEXT("bag"),TEXT("ore"),210) == 3 && Units(TEXT("tray"),TEXT("slag"),210) == 4 && Units(TEXT("tray"),TEXT("bar"),210) == 2);

	// An upgrade of the blade that the player chose, up to the most that the recipe can do.
	const TCHAR* Sharpen = TEXT(R"({"recipe":"sharpen","route":"grind","target":"blade","from":"bag"})");
	Start(TEXT("edge"),Sharpen,Quote(Sharpen,220),220);
	T.Execute(TEXT(R"({"do":"item_move","stack":"blade","from":"bag","to":"tray"})"),221,TEXT("alice"),TEXT("not_free"));
	T.Execute(TEXT(R"({"do":"item_job_complete","job":"edge"})"),225);
	T.Execute(TEXT(R"({"do":"item_inspect","stack":"blade"})"),225);
	TestTrue(TEXT("Sharper, free and in its place"),Num(*T.Result,TEXT("quality")) == 2. && Bool(*T.Result,TEXT("available")) && Str(*T.Result,TEXT("container")) == TEXT("bag"));
	Quote(Sharpen,226,TEXT("best_already"));

	// The numbers of a batch are exact, and a cancelled job gives everything back.
	T.Execute(TEXT(R"({"do":[{"do":"item_give","item":"ore","to":"bag","count":9},{"do":"item_recipe","recipe":"plate","revision":0,"route":"forge","lane":"fire","duration":10,"fee":7,"currency":"coins","price":[{"item":"ore","count":2}],"output":{"item":"bar","count":3,"cost":4}}]})"),300);
	const TCHAR* Plate = TEXT(R"({"recipe":"plate","route":"forge","batch":2,"units":3,"from":"bag","to":"tray"})");
	const int64 Coins = Fact(TEXT("coins"),300), Ore = Units(TEXT("bag"),TEXT("ore"),300);
	Start(TEXT("plates"),Plate,Quote(Plate,300),300);
	TestEqual(TEXT("Fee of six runs"),Fact(TEXT("coins"),300),Coins - 42);
	T.Execute(TEXT(R"({"do":"item_job_complete","job":"plates"})"),320);
	T.Execute(TEXT(R"({"do":"item_job_cancel","job":"plates"})"),321);
	TestEqual(TEXT("The fee of two units"),Int(*T.Result,TEXT("refund")),int64(28));
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"plates"})"),322);
	TestTrue(TEXT("One unit was finished"),Units(TEXT("tray"),TEXT("bar"),322) == 8 && Units(TEXT("bag"),TEXT("ore"),322) == Ore - 4 && Fact(TEXT("coins"),322) == Coins - 14);
	T.Execute(TEXT(R"({"do":"item_export_check","roots":["bag","tray","furnace"]})"),323);
	return true;
}

// The numbers of a recipe: a batch, many kinds of inputs, shares and decimals.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemRecipeNumbers, "UnrealExtendedSQLGameplay.Items.RecipeNumbers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemRecipeNumbers::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	int64 Now = 0;
	// Quote a recipe, start exactly this offer, let all its units finish and collect them.
	auto Make = [&](const TCHAR* Job, const FString& Request)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"item_job_quote","route":"forge","from":"bag",%s})"),*Request),Now);
		const auto Offer = T.Result;
		T.Execute(FString::Printf(TEXT(R"({"do":"item_job_start","job":"%s","quote":"%s","route":"forge","from":"bag",%s})"),Job,*Str(*Offer,TEXT("quote")),*Request),Now);
		Now += 1000;
		T.Execute(TEXT(R"({"do":"item_wake"})"),Now,TEXT("alarm"));
		TestEqual(FString(Job) + TEXT(": nothing was put off"),Int(*T.Result,TEXT("deferred")),int64(0));
		return Offer;
	};
	auto Count = [&](const TCHAR* Item) { T.Execute(FString::Printf(TEXT(R"({"do":"item_count","from":"bag","item":"%s"})"),Item),Now); return Int(*T.Result,TEXT("count")); };
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":100},{"do":"item_define","item":"bar","max_stack":100},{"do":"item_define","item":"dust","max_stack":100},{"do":"item_define","item":"scrap","max_stack":100},
		{"do":"item_define","item":"saw","fields":{"edge":{"type":"real","min":0,"max":1,"default":0.05}}},{"do":"item_container_add","container":"bag","owner":"alice"},{"do":"item_container_add","container":"out","owner":"alice"},
		{"do":"item_give","item":"ore","to":"bag","count":100,"cost":700},{"do":"item_give","item":"ore","to":"bag","count":100,"cost":700},{"do":"item_give","item":"saw","to":"bag","stack":"saw"}]})"));

	T.Execute(TEXT(R"({"do":"item_recipe","recipe":"batch","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"item":"ore"}],"output":{"item":"bar","cost_parts":{"wood":3}},"byproducts":[{"item":"dust","cost":2}]})"));
	const auto Batch = Make(TEXT("a"),TEXT(R"("recipe":"batch","to":"out","batch":5)"));
	TestTrue(TEXT("Five runs cost five times as much"),Int(*Obj(*Obj(*Batch,TEXT("output")),TEXT("cost_parts")),TEXT("wood")) == 15 && Int(*Arr(*Batch,TEXT("byproducts"))[0]->AsObject(),TEXT("cost")) == 10);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"a"})"),Now);

	T.Execute(TEXT(R"({"do":"item_recipe","recipe":"scrap","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"item":"ore"}],"output":{"item":"bar"},"failure":{"chance":1,"gives":[{"item":"scrap","cost":2}]}})"));
	Make(TEXT("b"),TEXT(R"("recipe":"scrap","to":"out","batch":5)"));
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"b"})"),Now);
	T.Execute(FString::Printf(TEXT(R"({"do":"item_inspect","stack":"%s"})"),*Str(*T.Result,TEXT("stack"))),Now);
	TestTrue(TEXT("So does a batch that failed"),Str(*T.Result,TEXT("item")) == TEXT("scrap") && Int(*T.Result,TEXT("count")) == 5 && Int(*T.Result,TEXT("cost")) == 10);

	T.Execute(TEXT(R"({"do":"item_recipe","recipe":"melt","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"item":"ore","count":100}],"output":{"item":"bar"},"failure":{"chance":1,"returns":0.29}})"));
	const int64 Before = Count(TEXT("ore"));
	Make(TEXT("c"),TEXT(R"("recipe":"melt","to":"out")"));
	TestEqual(TEXT("Twenty-nine of a hundred come back"),Count(TEXT("ore")),Before - 71);

	T.Execute(TEXT(R"({"do":"item_recipe","recipe":"cut","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"item":"ore"}],"tools":[{"item":"saw","wear":{"edge":0.01}}],"output":{"item":"bar"}})"));
	Make(TEXT("d"),TEXT(R"("recipe":"cut","to":"out","units":5)"));
	T.Execute(TEXT(R"({"do":"item_inspect","stack":"saw"})"),Now);
	TestEqual(TEXT("Five times 0.01 empties an edge of 0.05"),Num(*Obj(*T.Result,TEXT("state")),TEXT("edge"),-1.),0.);

	// Seventy kinds of trinkets melt into one ingot. It costs what they cost, and its row stays small.
	FString Kinds, Gifts;
	for (int32 I=0; I<70; ++I)
	{
		Kinds += FString::Printf(TEXT(R"(%s{"do":"item_define","item":"trinket_%d","tags":["trinket"]})"),I ? TEXT(",") : TEXT(""),I);
		Gifts += FString::Printf(TEXT(R"(%s{"do":"item_give","item":"trinket_%d","to":"bag","cost":%d})"),I ? TEXT(",") : TEXT(""),I,900000000 + I);
	}
	T.Execute(TEXT("{\"do\":[") + Kinds + TEXT("]}"),Now);
	T.Execute(TEXT("{\"do\":[") + Gifts + TEXT("]}"),Now);
	T.Execute(TEXT(R"({"do":"item_recipe","recipe":"ingot","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"tag":"trinket","count":70}],"output":{"item":"bar"},"costs":"inputs"})"),Now);
	Make(TEXT("e"),TEXT(R"("recipe":"ingot","to":"out")"));
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"e"})"),Now);
	int64 Cost = 0;
	int32 Parts = 0;
	for (const auto& Pair : Obj(*Obj(*T.State,TEXT("items")),TEXT("stacks"))->Values)
	{
		const auto& Row = *Pair.Value->AsObject();
		if (Str(Row,TEXT("item")) != TEXT("bar")) continue;
		for (const auto& Lot : Arr(Row,TEXT("lots")))
			if (const auto* Inputs = Obj(*Lot->AsObject(),TEXT("parts")); Inputs && Inputs->HasField(TEXT("other")))
				for (const auto& Part : Inputs->Values) { Cost += Int(*Inputs,FString(*Part.Key)); ++Parts; }
	}
	TestTrue(TEXT("The ingot costs all of it, in 64 parts"),Cost == 70LL * 900000000 + 69 * 35 && Parts == 64);
	T.Execute(TEXT(R"({"do":"item_migrate","revision":0,"updates":[]})"),Now,TEXT("host"));

	// Every blade comes with its hilt. Of three finished units two fit into the case, and the third stays whole.
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"blade"},{"do":"item_define","item":"hilt"},{"do":"item_container_add","container":"case","owner":"alice","slots":5},
		{"do":"item_recipe","recipe":"knife","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"item":"ore"}],"output":{"item":"blade","cost":7},"byproducts":[{"item":"hilt","cost":3}]}]})"),Now);
	Make(TEXT("g"),TEXT(R"("recipe":"knife","to":"case","units":3)"));
	auto InCase = [&](const TCHAR* Item) { T.Execute(FString::Printf(TEXT(R"({"do":"item_count","from":"case","item":"%s"})"),Item),Now); return Int(*T.Result,TEXT("count")); };
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"g"})"),Now);
	TestTrue(TEXT("Two units"),Int(*T.Result,TEXT("count")) == 4 && Int(*T.Result,TEXT("left")) == 2 && InCase(TEXT("blade")) == 2 && InCase(TEXT("hilt")) == 2);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"g"})"),Now,TEXT("alice"),TEXT("no_room"));
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"g","partial":true})"),Now);
	TestTrue(TEXT("One copy of the third, because the player said so"),Int(*T.Result,TEXT("count")) == 1 && Int(*T.Result,TEXT("left")) == 1 && InCase(TEXT("blade")) == 3 && InCase(TEXT("hilt")) == 2);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"g","to":"out"})"),Now);
	T.Execute(TEXT(R"({"do":"item_job_collect","job":"g"})"),Now,TEXT("alice"),TEXT("not_ready"));

	// A release takes the edge of the saw away while a job wears it. The job goes on, the saw just no longer wears out.
	T.Execute(TEXT(R"({"do":[{"do":"item_change","stack":"saw","revision":)") + LexToString(Int(*Obj(*Obj(*Obj(*T.State,TEXT("items")),TEXT("stacks")),TEXT("saw")),TEXT("revision"))) + TEXT(R"(,"set":{"edge":1}}]})"),Now);
	T.Execute(TEXT(R"({"do":"item_job_quote","route":"forge","from":"bag","recipe":"cut","to":"out","units":2})"),Now);
	T.Execute(FString::Printf(TEXT(R"({"do":"item_job_start","job":"f","quote":"%s","route":"forge","from":"bag","recipe":"cut","to":"out","units":2})"),*Str(*T.Result,TEXT("quote"))),Now);
	// The first unit finds a text where the number was, the second one nothing at all.
	T.Execute(TEXT(R"({"do":"item_migrate","revision":1,"updates":[{"item":"saw","fields":{"edge":{"type":"text","default":"sharp"}}}]})"),Now,TEXT("host"));
	Now += 5;
	T.Execute(TEXT(R"({"do":"item_wake"})"),Now,TEXT("alarm"));
	TestTrue(TEXT("One unit is done"),Int(*T.Result,TEXT("count")) == 1 && Int(*T.Result,TEXT("deferred")) == 0);
	T.Execute(TEXT(R"({"do":"item_migrate","revision":2,"updates":[{"item":"saw","clear":["fields"]}]})"),Now,TEXT("host"));
	Now += 1000;
	T.Execute(TEXT(R"({"do":"item_wake"})"),Now,TEXT("alarm"));
	TestTrue(TEXT("The other one too"),Int(*T.Result,TEXT("count")) == 1 && Int(*T.Result,TEXT("deferred")) == 0);
	T.Execute(TEXT(R"({"do":"item_job_quote","route":"forge","from":"bag","recipe":"cut","to":"out"})"),Now);
	TestTrue(TEXT("And the recipe still works"),Bool(*T.Result,TEXT("value")));
	return true;
}
#endif
