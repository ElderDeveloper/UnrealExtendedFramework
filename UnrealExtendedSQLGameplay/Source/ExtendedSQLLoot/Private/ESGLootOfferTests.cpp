// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootTestKit.h"
#include "ESGSQLFixture.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootOfferSeats, "UnrealExtendedSQLGameplay.Loot.OfferSeats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootOfferSeats::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	auto Entry = [](const TCHAR* Name, int32 Value) { return FString::Printf(TEXT(R"({"id":"%s","chance":1,"value":%d,"actions":[{"do":"rule_change","key":"%s","amount":1}]})"),Name,Value,Name); };
	const FString Three = Entry(TEXT("a"),8) + TEXT(",") + Entry(TEXT("b"),8) + TEXT(",") + Entry(TEXT("c"),8);
	// The player takes one, so the budget has to cover one.
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"one","seed":42,"choose":1,"offer_size":3,"most_value":10,"entries":[)") + Three + TEXT("]}"));
	T.Expect(TEXT("Three options worth eight under a cap of ten"),TEXT("a*1 b*1 c*1"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"two","seed":42,"choose":2,"most_value":15,"entries":[)") + Three + TEXT("]}"),0,TEXT("alice"),TEXT("short_offer"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"two","seed":42,"choose":2,"most_value":16,"entries":[)") + Three + TEXT("]}"));
	T.Expect(TEXT("Any two of them fit"),TEXT("a*1 b*1 c*1"));
	// An offer of three draws three, unless its table says otherwise.
	FString Pool;
	for (int32 I=0; I<5; ++I) Pool += FString::Printf(TEXT(R"(%s{"id":"p%d","weight":1,"actions":[{"do":"rule_change","key":"p","amount":1}]})"),I ? TEXT(",") : TEXT(""),I);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"pool","seed":42,"choose":1,"offer_size":3,"entries":[)") + Pool + TEXT("]}"));
	TestEqual(TEXT("Three seats"),ESG::Arr(*T.Result,TEXT("options")).Num(),3);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"small","seed":42,"choose":1,"offer_size":3,"picks":1,"entries":[)") + Pool + TEXT("]}"),0,TEXT("alice"),TEXT("short_offer"));
	if (!ESG::IsFeatureLoaded(TEXT("items"))) return true;
	// Six candidates of which three fit into the full bag. The heavy ones must not eat the seats.
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"rock","max_stack":1},{"do":"item_define","item":"leaf","max_stack":50},
		{"do":"item_container_add","container":"bag","owner":"alice","slots":1},{"do":"item_give","item":"leaf","to":"bag"}]})"));
	FString Mixed;
	for (int32 I=0; I<6; ++I)
		Mixed += FString::Printf(TEXT(R"(%s{"id":"%s%d","weight":%d,"actions":[{"do":"item_give","item":"%s","to":"bag"}]})"),
			I ? TEXT(",") : TEXT(""),I<3 ? TEXT("rock") : TEXT("leaf"),I,I<3 ? 100 : 1,I<3 ? TEXT("rock") : TEXT("leaf"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"fit","seed":42,"choose":1,"offer_size":3,"preflight":true,"exclude_on":["no_room"],"entries":[)") + Mixed + TEXT("]}"));
	TestEqual(TEXT("Three leaves"),ESG::Arr(*T.Result,TEXT("options")).Num(),3);
	for (const auto& V : ESG::Arr(*T.Result,TEXT("options"))) TestTrue(TEXT("Only what fits"),ESG::Str(*V->AsObject(),TEXT("entry")).StartsWith(TEXT("leaf")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootMandatoryBelow, "UnrealExtendedSQLGameplay.Loot.RequiredRewardInChild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootMandatoryBelow::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":"loot_define","table":"pack","entries":[
		{"id":"key","chance":1,"mandatory":true,"value":4,"actions":[{"do":"rule_change","key":"key","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"r","seed":42,"most_value":5,"entries":[
		{"id":"cash","chance":1,"value":3,"actions":[{"do":"rule_change","key":"cash","amount":1}]},
		{"id":"pack","chance":1,"table":"pack","sort":5}]})"));
	T.Expect(TEXT("The key keeps its share of the budget"),TEXT("key*1"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"s","seed":42,"most_value":7,"entries":[
		{"id":"cash","chance":1,"value":3,"actions":[{"do":"rule_change","key":"cash","amount":1}]},
		{"id":"pack","chance":1,"table":"pack","sort":5}]})"));
	T.Expect(TEXT("With room for both, both come"),TEXT("cash*1 key*1"));
	// A required reward takes the largest quantity that fits instead of closing the chest for good.
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"t","seed":42,"most_value":5,"entries":[
		{"id":"ore","chance":1,"mandatory":true,"min":1,"max":9,"value":2,"actions":[{"do":"rule_change","key":"ore","amount":1}]}]})"));
	TestTrue(TEXT("One or two ore"),T.Fact(TEXT("ore")) >= 1 && T.Fact(TEXT("ore")) <= 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootCancelOffer, "UnrealExtendedSQLGameplay.Loot.CancelledOffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootCancelOffer::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	const TCHAR* Prize = TEXT(R"("entries":[{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1}]},
		{"id":"egg","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})");
	T.Execute(TEXT(R"({"do":"loot_source","source":"vault","players":["alice","bob"]})"));
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"gone","seed":42,"choose":1,"source":"vault","generation":1,)")) + Prize);
	TestEqual(TEXT("The unique egg is held"),T.Count(TEXT("reserved"),TEXT("egg"),TEXT("world")),int64(1));
	T.Execute(TEXT(R"({"do":"loot_expire","roll":"gone","revision":1,"generation":1})"),20,TEXT("alice"),TEXT("still_open"));
	T.Execute(TEXT(R"({"do":"loot_restock","source":"vault","generation":1,"revision":1,"players":["bob"]})"),20,TEXT("alice"),TEXT("source_busy"));
	T.Execute(TEXT(R"({"do":"loot_cancel","roll":"gone","revision":7})"),20,TEXT("host"),TEXT("stale_offer"));
	T.Execute(TEXT(R"({"do":"loot_cancel","roll":"gone","reason":"player_left"})"),20,TEXT("host"));
	TestEqual(TEXT("The egg is free again"),T.Count(TEXT("reserved"),TEXT("egg"),TEXT("world"),20),int64(0));
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"gone","revision":2,"generation":1,"picked":["option_1"]})"),21,TEXT("alice"),TEXT("stale_offer"));
	T.Execute(TEXT(R"({"do":"loot_open","roll":"again","seed":1,"source":"vault","generation":1,"entries":[{"id":"a","chance":1,"actions":[]}]})"),21);
	TestEqual(TEXT("The chest stays used"),ESG::Str(*T.Result,TEXT("status")),FString(TEXT("cancelled")));
	T.Execute(TEXT(R"({"do":"loot_restock","source":"vault","generation":1,"revision":1,"players":["alice","bob"]})"),22);
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"next","seed":1,"choose":1,"source":"vault","generation":2,)")) + Prize,23,TEXT("bob"));
	T.Expect(TEXT("Bob is offered the egg"),TEXT("coin*1 egg*1"));
	// The host can give the chest back when the mistake was its own.
	T.Execute(TEXT(R"({"do":"loot_cancel","roll":"next","reopen":true})"),24,TEXT("host"));
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"third","seed":1,"choose":1,"source":"vault","generation":2,)")) + Prize,25,TEXT("bob"));
	TestEqual(TEXT("Bob opens it once more"),ESG::Str(*T.Result,TEXT("roll")),FString(TEXT("third")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootQuarantineEnd, "UnrealExtendedSQLGameplay.Loot.QuarantinedOfferEnds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootQuarantineEnd::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	const TCHAR* Offer = TEXT(R"({"do":"loot_roll","roll":"q","seed":42,"choose":1,"ends_at":100,"entries":[
		{"id":"egg","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})");
	const TCHAR* Isolate = TEXT(R"({"do":"loot_upgrade","roll":"q","owner":"alice","revision":1,"from_catalog":1,"catalog_version":2,"quarantine":true})");
	T.Execute(Offer);
	T.Execute(Isolate,5);
	T.Execute(TEXT(R"({"do":"loot_expire","roll":"q","revision":2})"),99,TEXT("alice"),TEXT("still_open"));
	T.Execute(TEXT(R"({"do":"loot_expire","roll":"q","revision":2})"),200);
	TestEqual(TEXT("The deadline frees the egg"),T.Count(TEXT("reserved"),TEXT("egg"),TEXT("world"),200),int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootNewDestination, "UnrealExtendedSQLGameplay.Loot.AnotherDestination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootNewDestination::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	if (!ESG::IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires Items.")); return true; }
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"sword","max_stack":1},{"do":"item_container_add","container":"pouch","owner":"alice","slots":1},
		{"do":"item_container_add","container":"chest","owner":"alice","slots":3},{"do":"item_give","item":"sword","to":"pouch"}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"drop","seed":42,"defer":true,"entries":[{"id":"blade","chance":1,"quality":3,"actions":[{"do":"item_give","item":"sword","to":"pouch"}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_take","roll":"drop","revision":1})"),0,TEXT("alice"),TEXT("no_room"));
	T.Execute(TEXT(R"({"do":"loot_take","roll":"drop","revision":1,"to":"chest"})"));
	TestEqual(TEXT("The same award in another chest"),T.Items(TEXT("sword"),TEXT("chest")),int64(1));
	T.Execute(TEXT(R"({"do":"loot_receipt","roll":"drop"})"));
	TestEqual(TEXT("The receipt names it"),ESG::Str(*T.Result,TEXT("to")),FString(TEXT("chest")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootRerollPrice, "UnrealExtendedSQLGameplay.Loot.RerollPrices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootRerollPrice::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":"rule_fact","key":"coins","value":20})"));
	// A table that pins the counter of its first roll can still be replaced.
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"f","seed":42,"choose":1,"reroll":{"currency":"coins","fee":0,"grow":5,"limit":3},
		"entries":[{"id":"a","chance":1,"expected_revision":0,"most_times":3,"actions":[{"do":"rule_change","key":"a","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_reroll","roll":"f","revision":1})"));
	TestEqual(TEXT("The first one is free"),T.Fact(TEXT("coins")),int64(20));
	T.Execute(TEXT(R"({"do":"loot_reroll","roll":"f","revision":2})"));
	TestEqual(TEXT("The second one costs five"),T.Fact(TEXT("coins")),int64(15));
	T.Execute(TEXT(R"({"do":"loot_reroll","roll":"f","revision":3})"));
	TestEqual(TEXT("The third one costs ten"),T.Fact(TEXT("coins")),int64(5));
	T.Execute(TEXT(R"({"do":"loot_reroll","roll":"f","revision":4})"),0,TEXT("alice"),TEXT("no_rerolls"));
	TestEqual(TEXT("One hold for one offer"),T.Count(TEXT("reserved"),TEXT("a")),int64(1));
	// Any action can be the price.
	T.Execute(TEXT(R"({"do":"rule_fact","key":"dice","value":1})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"g","seed":42,"choose":1,"reroll":{"price":[{"do":"rule_change","key":"dice","amount":-1,"min":0}],"limit":2},
		"entries":[{"id":"b","chance":1,"actions":[{"do":"rule_change","key":"b","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_reroll","roll":"g","revision":1})"));
	TestEqual(TEXT("The die is spent"),T.Fact(TEXT("dice")),int64(0));
	T.Execute(TEXT(R"({"do":"loot_reroll","roll":"g","revision":2})"),0,TEXT("alice"),TEXT("insufficient"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootPlayerViews, "UnrealExtendedSQLGameplay.Loot.PlayerViews",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootPlayerViews::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":[{"do":"loot_source","source":"hoard","players":["alice","bob"],"shared":true},
		{"do":"loot_source","source":"locker","players":["alice","bob"]}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"party","choose":1,"source":"hoard","generation":1,"ends_at":500,"reroll":{"currency":"coins","fee":3},
		"entries":[{"id":"ruby","chance":1,"value":70,"actions":[{"do":"rule_change","key":"ruby","amount":1}]},{"id":"opal","chance":1,"actions":[{"do":"rule_change","key":"opal","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"mine","defer":true,"source":"locker","generation":1,
		"entries":[{"id":"boots","chance":1,"quality":2,"actions":[{"do":"rule_change","key":"boots","amount":1}]}]})"));
	auto Offers = [&](const TCHAR* Player, int64 At) -> TSharedRef<FJsonObject>
	{
		const auto Before = T.State;
		T.Execute(TEXT(R"({"do":"loot_offers"})"),At,Player);
		T.State = Before;
		return ESG::Clone(*ESG::Obj(*T.Result,TEXT("offers")));
	};
	const auto Alice = Offers(TEXT("alice"),10), Bob = Offers(TEXT("bob"),10), Carol = Offers(TEXT("carol"),10);
	TestTrue(TEXT("Alice has both"),Alice->HasField(TEXT("party")) && Alice->HasField(TEXT("mine")) && Alice->Values.Num() == 2);
	TestTrue(TEXT("Bob sees the shared chest only"),Bob->HasField(TEXT("party")) && Bob->Values.Num() == 1);
	TestEqual(TEXT("Carol sees nothing"),Carol->Values.Num(),0);
	const FString Text = ESG::Json(*Alice);
	for (const TCHAR* Secret : {TEXT("actions"),TEXT("trace"),TEXT("stream"),TEXT("seed"),TEXT("counter"),TEXT("value"),TEXT("draws"),TEXT("roster")})
		TestFalse(FString(TEXT("Hidden from the player: ")) + Secret,Text.Contains(FString(TEXT("\"")) + Secret + TEXT("\"")));
	const auto& Row = *ESG::Obj(*Alice,TEXT("party"));
	TestTrue(TEXT("Deadline, choices and price"),ESG::Int(Row,TEXT("ends_at")) == 500 && ESG::Int(*ESG::Obj(Row,TEXT("reroll")),TEXT("fee")) == 3 &&
		ESG::Obj(*ESG::Obj(Row,TEXT("options")),TEXT("option_1")) && ESG::Obj(*ESG::Obj(Row,TEXT("options")),TEXT("option_2")));
	TestFalse(TEXT("Over at the deadline"),Offers(TEXT("alice"),500)->HasField(TEXT("party")));
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"party","revision":1,"generation":1,"picked":["option_1"]})"),20,TEXT("bob"));
	T.Execute(TEXT(R"({"do":"loot_view","source":"hoard"})"),21);
	TestTrue(TEXT("Alice sees that it is empty, not what Bob took"),ESG::Str(*T.Result,TEXT("status")) == TEXT("paid") && !T.Result->HasField(TEXT("options")));
	T.Execute(TEXT(R"({"do":"loot_view","source":"hoard"})"),21,TEXT("bob"));
	T.Expect(TEXT("Bob sees his opal"),TEXT("opal*1"));
	T.Execute(TEXT(R"({"do":"loot_view","source":"locker"})"),21,TEXT("bob"));
	TestEqual(TEXT("Bob has not opened his locker"),ESG::Str(*T.Result,TEXT("status")),FString(TEXT("ready")));
	T.Execute(TEXT(R"({"do":"loot_view","source":"hoard"})"),21,TEXT("carol"),TEXT("denied"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootHiddenCounts, "UnrealExtendedSQLGameplay.Loot.HiddenCounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootHiddenCounts::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"x","seed":42,"entries":[
		{"id":"egg","chance":1e-7,"help_after":9,"visible":"holder","actions":[{"do":"rule_change","key":"egg","amount":1}]},
		{"id":"orb","chance":1e-7,"help_after":9,"visible":"host","actions":[{"do":"rule_change","key":"orb","amount":1}]},
		{"id":"gem","chance":1e-7,"help_after":9,"actions":[{"do":"rule_change","key":"gem","amount":1}]}]})"),0,TEXT("bob"));
	auto Ask = [&](const TCHAR* Group, const TCHAR* Player, bool bGuest)
	{
		return T.Ask(FString::Printf(TEXT(R"({"ask":"loot_times","group":"%s","scope":"bob","field":"misses","at_least":1})"),Group),Player,bGuest);
	};
	TestEqual(TEXT("Bob knows his own"),Ask(TEXT("egg"),TEXT("bob"),true),FString(TEXT("true")));
	TestEqual(TEXT("Alice does not"),Ask(TEXT("egg"),TEXT("alice"),true),FString(TEXT("unknown")));
	TestEqual(TEXT("Nobody but the host knows this one"),Ask(TEXT("orb"),TEXT("bob"),true),FString(TEXT("unknown")));
	TestEqual(TEXT("The host does"),Ask(TEXT("orb"),TEXT("alice"),false),FString(TEXT("true")));
	TestEqual(TEXT("Without a rule every approved question is answered"),Ask(TEXT("gem"),TEXT("alice"),true),FString(TEXT("true")));
	T.Execute(TEXT(R"({"do":"loot_reset","scope":7,"group":"egg","generation":1,"revision":1})"),0,TEXT("bob"),TEXT("invalid_counter"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootSecretSeed, "UnrealExtendedSQLGameplay.Loot.UnseededRolls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootSecretSeed::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Plan = TEXT(R"({"do":"loot_roll","roll":"%s","keep":"all","entries":[
		{"id":"a","chance":0.5,"actions":[{"do":"rule_change","key":"a","amount":1}]}]})");
	const FString First = FString(Plan).Replace(TEXT("%s"),TEXT("one"));
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Request = TEXT("open");
	R.Input = First;
	R.bPreview = true;
	const auto Quote = Parse(DB.Run(R).Output);
	R.bPreview = false;
	const auto Reply = DB.Run(R);
	const auto Real = Parse(Reply.Output);
	TestTrue(TEXT("The private stream is recorded for the host"),Reply.bAccepted && Int(*Real,TEXT("stream_version")) == 3 && Real->HasField(TEXT("start_stream")) && !Real->HasField(TEXT("seed")));
	TestTrue(TEXT("A preview does not tell the result"),Int(*Quote,TEXT("start_stream")) != Int(*Real,TEXT("start_stream")));
	if (!DB.Reopen()) return false;
	const auto Again = DB.Run(R);
	TestTrue(TEXT("The same request keeps its result"),Again.bReplay && Again.Output == Reply.Output);
	const auto Other = Parse(DB.Send(TEXT("other"),*FString(Plan).Replace(TEXT("%s"),TEXT("two"))).Output);
	TestTrue(TEXT("Another chest has another stream"),Int(*Other,TEXT("start_stream")) != Int(*Real,TEXT("start_stream")));
	// Drops that leave nothing behind may share one name. Each of them is still a roll of its own.
	DB.Send(TEXT("crumbs"),TEXT(R"({"do":[
		{"do":"loot_roll","roll":"crumb","keep":"none","entries":[{"id":"x","chance":1,"min":1,"max":1000000,"actions":[{"do":"rule_change","key":"first","amount":1}]}]},
		{"do":"loot_roll","roll":"crumb","keep":"none","entries":[{"id":"x","chance":1,"min":1,"max":1000000,"actions":[{"do":"rule_change","key":"second","amount":1}]}]}]})"));
	auto Fact = [&](const TCHAR* Key) { return Int(*Parse(DB.Send(Key,*FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"),Key)).Output),TEXT("value")); };
	TestTrue(TEXT("Two crumbs are not the same"),Fact(TEXT("first")) != Fact(TEXT("second")));
	DB.Send(TEXT("half"),TEXT(R"({"do":"loot_roll","roll":"three","stream_version":2,"entries":[{"id":"a","chance":1,"actions":[]}]})"),0,TEXT("bad_roll"));
	return true;
}
#endif
