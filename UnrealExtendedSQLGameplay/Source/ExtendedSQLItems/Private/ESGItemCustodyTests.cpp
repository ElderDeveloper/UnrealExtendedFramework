// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemClearVariantTest, "UnrealExtendedSQLGameplay.Items.ClearVariant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGItemClearVariantTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":10},
		{"do":"item_container_add","container":"bag","owner":"alice","slots":2},
		{"do":"item_give","stack":"old","item":"ore","to":"bag","count":2},
		{"do":"item_give","stack":"batch","item":"ore","to":"bag","count":3,"cost":17,"variant":"bonus"}
	]})"));
	const auto Inspect=TEXT(R"({"do":"item_inspect","stack":"batch"})");
	auto Clear=[&](const TCHAR* Key)
	{
		const auto Stack=Parse(DB.Send(Key,Inspect).Output);
		return FString::Printf(TEXT(R"({"do":"item_change","stack":"batch","revision":%lld,"clear_variant":"bonus"})"),Int(*Stack,TEXT("revision")));
	};
	FESGRequest Guest;
	Guest.Scope=TEXT("test_world");
	Guest.Issuer=TEXT("alice");
	Guest.Request=TEXT("untrusted");
	Guest.Input=Clear(TEXT("initial"));
	Guest.Resolve=[](const FJsonObject& Input,const FJsonObject&){return Clone(Input);};
	TestEqual(TEXT("Only the host clears variants"),DB.Run(Guest).Reason,FString(TEXT("host_only")));
	DB.Send(TEXT("wrong"),TEXT(R"({"do":"item_change","stack":"batch","revision":1,"clear_variant":"other"})"),0,TEXT("variant_mismatch"));
	DB.Send(TEXT("hold"),TEXT(R"({"do":"item_hold","hold":"order","stacks":["batch"]})"));
	DB.Send(TEXT("held"),*Clear(TEXT("reserved")),0,TEXT("changed_already"));
	DB.Send(TEXT("free"),TEXT(R"({"do":"item_release","hold":"order","generation":1})"));
	const auto Released=Parse(DB.Send(TEXT("released"),Inspect).Output);
	DB.Send(TEXT("lock"),*FString::Printf(TEXT(R"({"do":"item_change","stack":"batch","revision":%lld,"locked":true})"),Int(*Released,TEXT("revision"))));
	const FString Step=Clear(TEXT("current"));
	DB.Send(TEXT("clear"),*Step);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Replay keeps the same revision"),DB.Send(TEXT("clear"),*Step).bReplay);
	DB.Send(TEXT("old_revision"),*Step,0,TEXT("changed_already"));
	const auto Current=Parse(DB.Send(TEXT("same_stack"),Inspect).Output);
	TestTrue(TEXT("The stack, lock and cost survived"),Int(*Current,TEXT("count"))==3 && Int(*Current,TEXT("cost"))==17 &&
		Bool(*Current,TEXT("locked")) && !Current->HasField(TEXT("variant")));
	DB.Send(TEXT("unlock"),*FString::Printf(TEXT(R"({"do":"item_change","stack":"batch","revision":%lld,"locked":false})"),Int(*Current,TEXT("revision"))));
	const auto Tagged=TEXT(R"({"do":"item_count","from":"bag","item":"ore","variant":"bonus"})");
	TestEqual(TEXT("Variant cleared"),Int(*Parse(DB.Send(TEXT("count"),Tagged).Output),TEXT("count"),-1),int64(0));
	const auto Tidy=DB.Send(TEXT("tidy"),TEXT(R"({"do":"item_tidy","container":"bag"})"));
	TestTrue(TEXT("Compatible with the old stack again"),Int(*Parse(Tidy.Output),TEXT("merged"))>0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsSharedPagesSQL, TEXT("UnrealExtendedSQLGameplay.Items.SharedPagesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsSharedPagesSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"ore\"},{\"do\":\"item_container_add\",\"container\":\"chest\",\"owner\":\"party\",\"shared\":true,\"slots\":3},{\"do\":\"item_open\",\"container\":\"chest\",\"verified\":true,\"ttl\":50},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"left\",\"to\":\"chest\",\"access\":{\"chest\":1},\"verified\":true,\"state\":{\"secret\":1},\"cost\":123},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"right\",\"to\":\"chest\",\"access\":{\"chest\":1},\"verified\":true}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_open\",\"container\":\"chest\",\"verified\":true,\"ttl\":50,\"read_only\":true}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_watch\",\"container\":\"chest\",\"access\":{\"chest\":2},\"verified\":true,\"limit\":1}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Stable page"),Int(*Out,TEXT("count"))==2 && Int(*Out,TEXT("revision"))==3 && Int(*Out,TEXT("next"))==1 && Arr(*Out,TEXT("rows")).Num()==1);
	if (Arr(*Out,TEXT("rows")).Num()!=1) return false;
	const auto Row = Arr(*Out,TEXT("rows"))[0]->AsObject();
	TestTrue(TEXT("Shared page redacts state"),Str(*Row,TEXT("stack"))==TEXT("left") && !Row->HasField(TEXT("state")) && !Row->HasField(TEXT("lots")) && !Row->HasField(TEXT("cost")));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_change\",\"stack\":\"left\",\"revision\":1,\"quality\":2,\"access\":{\"chest\":2},\"verified\":true}"), 0, TEXT("read_only"), TEXT("bob"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_watch\",\"container\":\"chest\",\"access\":{\"chest\":2},\"verified\":true,\"limit\":1,\"offset\":1,\"revision\":3}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Next page"),!Out->HasField(TEXT("next")));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_change\",\"stack\":\"left\",\"revision\":1,\"quality\":2,\"access\":{\"chest\":1},\"verified\":true}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_watch\",\"container\":\"chest\",\"access\":{\"chest\":2},\"verified\":true,\"limit\":1,\"offset\":1,\"revision\":3}"), 0, TEXT("stale_page"), TEXT("bob"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_revoke\",\"container\":\"chest\",\"viewer\":\"bob\",\"generation\":2}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_watch\",\"container\":\"chest\",\"access\":{\"chest\":2},\"verified\":true,\"limit\":1}"), 0, TEXT("access_expired"), TEXT("bob"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_open\",\"container\":\"chest\",\"verified\":true,\"ttl\":50}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_watch\",\"container\":\"chest\",\"access\":{\"chest\":2},\"verified\":true,\"limit\":1}"), 0, TEXT("access_expired"), TEXT("bob"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_change\",\"stack\":\"right\",\"revision\":1,\"quality\":5,\"verified\":true,\"access\":{\"chest\":3},\"observed\":{\"chest\":3}}"), 0, TEXT("moved_on"), TEXT("bob"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_watch\",\"container\":\"chest\",\"access\":{\"chest\":3},\"verified\":true,\"limit\":1}"), 50, TEXT("access_expired"), TEXT("bob"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsEquipmentSocketSQL, TEXT("UnrealExtendedSQLGameplay.Items.EquipmentSocketSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsEquipmentSocketSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"strength\":{\"amount\":10}}},{\"do\":\"attribute_add\",\"owner\":\"bob\",\"attributes\":{\"strength\":{\"amount\":10}}},{\"do\":\"effect_define\",\"effect\":\"power\",\"lifetime\":\"endless\",\"stacking\":{\"by\":\"source\"},\"while_active\":[{\"attribute\":\"strength\",\"amount\":2}]},{\"do\":\"item_define\",\"item\":\"gem\",\"gives\":[{\"as\":\"glow\",\"effect\":\"power\",\"in\":[\"equipment\"],\"inherit\":true}]},{\"do\":\"item_define\",\"item\":\"sword\",\"pins\":[\"hand\"]},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"buyer\",\"owner\":\"bob\"},{\"do\":\"item_give\",\"item\":\"sword\",\"stack\":\"blade\",\"to\":\"bag\"},{\"do\":\"item_container_add\",\"container\":\"socket\",\"owner\":\"alice\",\"parent\":\"blade\"},{\"do\":\"item_give\",\"item\":\"gem\",\"stack\":\"ruby\",\"to\":\"socket\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_pin\",\"mode\":\"equipment\",\"stack\":\"blade\",\"pin\":\"helm\"}"), 0, TEXT("invalid_pin"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_pin\",\"mode\":\"equipment\",\"stack\":\"blade\",\"pin\":\"hand\"}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_pin_read\",\"pin\":\"hand\"}"));
	TestTrue(TEXT("Equipped"),Str(*Out,TEXT("stack"))==TEXT("blade"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_pin_read\",\"pin\":\"hand\",\"owner\":\"alice\"}"), 0, TEXT("access_denied"), TEXT("bob"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"strength\"}"));
	TestTrue(TEXT("Socket applies once"),Int(*Out,TEXT("amount"))==12);
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_job_start\",\"job\":\"upgrade\",\"upgrade\":{\"stack\":\"blade\",\"revision\":2,\"quality\":2}}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_take\",\"stack\":\"ruby\",\"from\":\"socket\"}"), 0, TEXT("missing"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_pin\",\"pin\":\"hand\"}"), 0, TEXT("not_free"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_job_complete\",\"job\":\"upgrade\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"));
	TestTrue(TEXT("Socket preserved"),Str(*Out,TEXT("inner"))==TEXT("socket") && Int(*Out,TEXT("quality"))==2);
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"strength\"}"));
	TestTrue(TEXT("Upgrade retains one grant"),Int(*Out,TEXT("amount"))==12);
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_move\",\"stack\":\"blade\",\"from\":\"bag\",\"to\":\"buyer\"}"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_pin_read\",\"pin\":\"hand\"}"));
	TestTrue(TEXT("Prior pin cleared"),!Bool(*Out,TEXT("value")));
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"strength\"}"));
	TestTrue(TEXT("Former owner loses bonus"),Int(*Out,TEXT("amount"))==10);
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_pin\",\"mode\":\"equipment\",\"stack\":\"blade\",\"pin\":\"hand\"}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"bob\",\"attribute\":\"strength\"}"));
	TestTrue(TEXT("New owner gains bonus"),Int(*Out,TEXT("amount"))==12);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsDeepBelongingSQL, TEXT("UnrealExtendedSQLGameplay.Items.DeepBelongingSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsDeepBelongingSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"satchel\"},{\"do\":\"item_define\",\"item\":\"heirloom\",\"stays\":\"owner\",\"weight\":3},{\"do\":\"item_define\",\"item\":\"token\",\"stays\":\"container\",\"slotless\":true,\"weight\":2},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":1,\"max_weight\":5},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"buyer\",\"owner\":\"bob\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_1\",\"to\":\"bag\"},{\"do\":\"item_container_add\",\"container\":\"nest_1\",\"owner\":\"alice\",\"parent\":\"satchel_1\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_2\",\"to\":\"nest_1\"},{\"do\":\"item_container_add\",\"container\":\"nest_2\",\"owner\":\"alice\",\"parent\":\"satchel_2\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_3\",\"to\":\"nest_2\"},{\"do\":\"item_container_add\",\"container\":\"nest_3\",\"owner\":\"alice\",\"parent\":\"satchel_3\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_4\",\"to\":\"nest_3\"},{\"do\":\"item_container_add\",\"container\":\"nest_4\",\"owner\":\"alice\",\"parent\":\"satchel_4\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_5\",\"to\":\"nest_4\"},{\"do\":\"item_container_add\",\"container\":\"nest_5\",\"owner\":\"alice\",\"parent\":\"satchel_5\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_6\",\"to\":\"nest_5\"},{\"do\":\"item_container_add\",\"container\":\"nest_6\",\"owner\":\"alice\",\"parent\":\"satchel_6\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_7\",\"to\":\"nest_6\"},{\"do\":\"item_container_add\",\"container\":\"nest_7\",\"owner\":\"alice\",\"parent\":\"satchel_7\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_8\",\"to\":\"nest_7\"},{\"do\":\"item_container_add\",\"container\":\"nest_8\",\"owner\":\"alice\",\"parent\":\"satchel_8\"},{\"do\":\"item_give\",\"item\":\"token\",\"stack\":\"credit\",\"to\":\"bag\"},{\"do\":\"item_give\",\"item\":\"heirloom\",\"stack\":\"ring\",\"to\":\"nest_8\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"credit\"}"));
	TestTrue(TEXT("Slotless goods take no cells"),Arr(*Out,TEXT("cells")).IsEmpty());
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("All eight levels contribute"),Int(*Out,TEXT("weight"))==5 && Int(*Out,TEXT("count"))==10);
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_give\",\"item\":\"heirloom\",\"stack\":\"over\",\"to\":\"nest_8\"}"), 0, TEXT("too_heavy"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_move\",\"stack\":\"credit\",\"from\":\"bag\",\"to\":\"other\"}"), 0, TEXT("confined"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_hold\",\"hold\":\"lock\",\"stacks\":[\"ring\"]}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_move\",\"stack\":\"satchel_1\",\"from\":\"bag\",\"to\":\"buyer\"}"), 0, TEXT("not_free"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_release\",\"hold\":\"lock\",\"generation\":1}"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_move\",\"stack\":\"satchel_1\",\"from\":\"bag\",\"to\":\"buyer\"}"), 0, TEXT("bound"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"ninth\",\"to\":\"nest_8\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_container_add\",\"container\":\"nest_9\",\"owner\":\"alice\",\"parent\":\"ninth\"}"), 0, TEXT("not_free"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"ring\"}"));
	TestTrue(TEXT("Failed transfer preserves owner"),Str(*Out,TEXT("owner"))==TEXT("alice") && Str(*Out,TEXT("bound"))==TEXT("alice"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsHoldCommitSQL, TEXT("UnrealExtendedSQLGameplay.Items.HoldCommitSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsHoldCommitSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"ore\"},{\"do\":\"item_define\",\"item\":\"rock\"},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"buyer\",\"owner\":\"bob\",\"slots\":1},{\"do\":\"item_give\",\"item\":\"rock\",\"stack\":\"block\",\"to\":\"buyer\"},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\"},{\"do\":\"item_hold\",\"hold\":\"sale\",\"purpose\":\"trade\",\"stacks\":[\"lot\"],\"until\":60}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_hold\",\"hold\":\"other\",\"purpose\":\"trade\",\"stacks\":[\"lot\"],\"until\":60}"), 0, TEXT("not_free"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"gift\",\"generation\":1,\"to\":\"buyer\"}"), 0, TEXT("wrong_hold"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":1,\"to\":\"buyer\"}"), 0, TEXT("wrong_hold"), TEXT("bob"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":1,\"to\":\"buyer\"}"), 0, TEXT("no_room"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Failed delivery retained hold"),Int(*Out,TEXT("reserved"))==1 && Int(*Out,TEXT("available"))==0);
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_take\",\"stack\":\"block\",\"from\":\"buyer\"}"));
	Step(TEXT("commit"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":1,\"to\":\"buyer\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("commit"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":1,\"to\":\"buyer\"}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":1,\"to\":\"buyer\"}"), 0, TEXT("wrong_hold"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_count\",\"from\":\"buyer\"}"));
	TestTrue(TEXT("Only one delivery"),Int(*Out,TEXT("count"))==1);
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot_two\",\"to\":\"bag\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_hold\",\"hold\":\"sale\",\"purpose\":\"trade\",\"stacks\":[\"lot_two\"],\"until\":60}"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":2,\"to\":\"buyer\"}"), 60, TEXT("wrong_hold"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_hold_expire\",\"hold\":\"sale\",\"generation\":2}"), 60);
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_hold\",\"hold\":\"sale\",\"purpose\":\"trade\",\"stacks\":[\"lot_two\"],\"until\":100}"), 60);
	Step(TEXT("step_15"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":2,\"to\":\"buyer\"}"), 60, TEXT("wrong_hold"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_hold_settle\",\"hold\":\"sale\",\"purpose\":\"trade\",\"generation\":3,\"consume\":true}"), 60);
	Step(TEXT("step_17"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"), 60);
	TestTrue(TEXT("Spent once"),Int(*Out,TEXT("count"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsBatchQuoteSQL, TEXT("UnrealExtendedSQLGameplay.Items.BatchQuoteSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsBatchQuoteSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":20},{\"do\":\"item_define\",\"item\":\"bar\",\"max_stack\":20},{\"do\":\"item_define\",\"item\":\"dust\",\"max_stack\":20},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\",\"slots\":1},{\"do\":\"item_container_add\",\"container\":\"depot\",\"owner\":\"alice\",\"slots\":2},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"count\":8},{\"do\":\"rule_change\",\"key\":\"coins\",\"amount\":20},{\"do\":\"item_recipe\",\"recipe\":\"smelt\",\"revision\":0,\"output\":{\"item\":\"bar\",\"count\":2},\"price\":[{\"item\":\"ore\",\"count\":2}],\"byproducts\":[{\"item\":\"dust\"}],\"duration\":50,\"lane\":\"fire\",\"route\":\"forge\",\"variant\":\"iron\",\"learned_fact\":\"learned\",\"level_fact\":\"skill\",\"min_level\":2,\"fee\":3,\"currency\":\"coins\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_job_quote\",\"recipe\":\"smelt\",\"from\":\"bag\",\"to\":\"tray\",\"route\":\"camp\",\"variant\":\"iron\",\"batch\":2}"), 0, TEXT("invalid_route"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_job_quote\",\"recipe\":\"smelt\",\"from\":\"bag\",\"to\":\"tray\",\"route\":\"forge\",\"variant\":\"iron\",\"batch\":2}"), 0, TEXT("not_learned"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"rule_change\",\"key\":\"learned\",\"amount\":1}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_job_quote\",\"recipe\":\"smelt\",\"from\":\"bag\",\"to\":\"tray\",\"route\":\"forge\",\"variant\":\"iron\",\"batch\":2}"), 0, TEXT("low_level"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"rule_change\",\"key\":\"skill\",\"amount\":2}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_job_quote\",\"recipe\":\"smelt\",\"from\":\"bag\",\"to\":\"tray\",\"route\":\"forge\",\"variant\":\"iron\",\"batch\":2}"));
	TestTrue(TEXT("Batch cost and due time"),Int(*Out,TEXT("fee"))==6 && Int(*Out,TEXT("duration"))==100 && Int(*Out,TEXT("revision"))==1);
	auto Start = MakeShared<FJsonObject>();
	for (const auto* Field : {TEXT("recipe"),TEXT("batch"),TEXT("route"),TEXT("variant"),TEXT("quote")}) Start->SetField(Field,Out->TryGetField(Field));
	Start->SetStringField(TEXT("from"),TEXT("bag"));
	Start->SetStringField(TEXT("to"),TEXT("tray"));
	Start->SetStringField(TEXT("do"),TEXT("item_job_start"));
	Start->SetStringField(TEXT("job"),TEXT("batch"));
	Step(TEXT("start"),*Json(*Start));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_recipe\",\"recipe\":\"smelt\",\"revision\":1,\"output\":{\"item\":\"bar\",\"count\":4},\"price\":[{\"item\":\"ore\",\"count\":2}],\"byproducts\":[{\"item\":\"dust\"}],\"duration\":50,\"lane\":\"fire\",\"route\":\"forge\",\"variant\":\"iron\",\"learned_fact\":\"learned\",\"level_fact\":\"skill\",\"min_level\":2,\"fee\":4,\"currency\":\"coins\"}"));
	Start->SetStringField(TEXT("job"),TEXT("second"));
	Step(TEXT("stale"),*Json(*Start),0,TEXT("stale_quote"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_job_status\",\"job\":\"batch\"}"));
	TestTrue(TEXT("Version pinned"),Int(*Out,TEXT("revision"))==1 && Int(*Out,TEXT("fee"))==6 && Int(*Out,TEXT("due"))==100);
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_job_complete\",\"job\":\"batch\"}"), 99, TEXT("not_ready"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_job_complete\",\"job\":\"batch\"}"), 100);
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_job_collect\",\"job\":\"batch\"}"), 100, TEXT("no_room"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_count\",\"from\":\"tray\"}"), 100);
	TestTrue(TEXT("No partial payout"),Int(*Out,TEXT("count"))==0);
	if (!T.Reopen()) return false;
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_job_collect\",\"job\":\"batch\",\"to\":\"depot\"}"), 100);
	Step(TEXT("step_15"), TEXT("{\"do\":\"item_count\",\"from\":\"depot\",\"item\":\"bar\"}"), 100);
	TestTrue(TEXT("Original product"),Int(*Out,TEXT("count"))==4);
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_count\",\"from\":\"depot\",\"item\":\"dust\"}"), 100);
	TestTrue(TEXT("Byproduct"),Int(*Out,TEXT("count"))==2);
	Step(TEXT("step_17"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"), 100);
	TestTrue(TEXT("Original fee"),Int(*Out,TEXT("value"))==14);
	return true;
}
#endif
