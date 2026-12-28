// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsSelectorAllocationSQL, TEXT("UnrealExtendedSQLGameplay.Items.SelectorAllocationSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsSelectorAllocationSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6},{\"do\":\"item_define\",\"item\":\"pouch\"},{\"do\":\"item_define\",\"item\":\"red\"},{\"do\":\"item_define\",\"item\":\"blue\"},{\"do\":\"item_give\",\"item\":\"pouch\",\"stack\":\"pocket\",\"to\":\"bag\"},{\"do\":\"item_container_add\",\"container\":\"inside\",\"parent\":\"pocket\",\"slots\":3},{\"do\":\"item_give\",\"item\":\"red\",\"stack\":\"red_a\",\"to\":\"inside\",\"quality\":4,\"bound\":\"alice\",\"variant\":\"sweet\",\"state\":{\"seal\":1,\"grade\":\"Prime\"}},{\"do\":\"item_give\",\"item\":\"blue\",\"stack\":\"blue_b\",\"to\":\"bag\",\"variant\":\"sweet\",\"state\":{\"seal\":1}},{\"do\":\"item_give\",\"item\":\"red\",\"stack\":\"red_c\",\"to\":\"bag\",\"variant\":\"bitter\",\"state\":{\"seal\":1}}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_count\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"variant\":\"sweet\",\"traits\":{\"seal\":1}}"));
	TestTrue(TEXT("Repeated roots count each matching copy once"),Int(*Out,TEXT("available"))==2 && Int(*Out,TEXT("count"))==2);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_count\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}"));
	TestTrue(TEXT("Same selector for counts"),Int(*Out,TEXT("count"))==1);
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sour\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":3,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"bob\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":2}]}"), 0, TEXT("missing"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"bob\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"bag\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1,\"birth\":99}]}"), 0, TEXT("missing"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"), 0, TEXT("missing"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"item\":\"red\",\"bound\":false}]}"), 0, TEXT("bad_price"));
	R.bPreview = true;
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_take\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"));
	const FString Preview = Result.Output;
	R.bPreview = false;
	Step(TEXT("step_15"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"));
	if (!TestTrue(TEXT("Flow assigns both copies"),Arr(*Out,TEXT("selection")).Num()==2)) return false;
	auto Pinned = MakeShared<FJsonObject>();
	Pinned->SetStringField(TEXT("do"),TEXT("item_take"));
	Pinned->SetStringField(TEXT("from"),TEXT("bag"));
	Pinned->SetArrayField(TEXT("price"),Arr(*Out,TEXT("selection")));
	Pinned->SetArrayField(TEXT("selection"),Arr(*Out,TEXT("selection")));
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_hold\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}],\"hold\":\"work\"}"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"item_count\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"variant\":\"sweet\",\"traits\":{\"seal\":1}}"));
	TestTrue(TEXT("Reservation uses the same assignment"),Int(*Out,TEXT("reserved"))==2 && Int(*Out,TEXT("available"))==0);
	if (!T.Reopen()) return false;
	Step(TEXT("step_18"), TEXT("{\"do\":\"item_release\",\"hold\":\"work\",\"generation\":1}"));
	Step(TEXT("stale"),*Json(*Pinned),0,TEXT("missing"));
	// Changing the flexible price back to its original definition must not
	// silently consent to the new revisions of those same physical copies.
	auto Original = Parse(TEXT(R"({"do":"item_take","from":"bag","price":[{"stack":"red_a"},{"any":["red","blue"],"variant":"sweet"}]})"));
	Original->SetArrayField(TEXT("selection"),Arr(*Pinned,TEXT("selection")));
	Step(TEXT("stale_quote"),*Json(*Original),0,TEXT("stale_selection"));
	R.bPreview = true;
	Step(TEXT("step_19"), TEXT("{\"do\":\"item_take\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"));
	const FString Approved = Result.Output;
	R.bPreview = false;
	TestTrue(TEXT("Release advances revisions"),Approved != Preview);
	Step(TEXT("step_20"), TEXT("{\"do\":\"item_quote\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"price\":[{\"any\":[\"red\",\"blue\"],\"traits\":{\"seal\":1},\"variant\":\"sweet\"},{\"stack\":\"red_a\",\"item\":\"red\",\"container\":\"inside\",\"owner\":\"alice\",\"bound\":\"alice\",\"variant\":\"sweet\",\"quality\":4,\"state\":{\"grade\":\"Prime\",\"seal\":1},\"custody\":1}]}"));
	Pinned->SetArrayField(TEXT("selection"),Arr(*Out,TEXT("selection")));
	Pinned->SetArrayField(TEXT("price"),Arr(*Out,TEXT("selection")));
	Step(TEXT("pay"),*Json(*Pinned));
	TestTrue(TEXT("Preview and payment select the same quantities and revisions"),Approved == Result.Output);
	if (!T.Reopen()) return false;
	Step(TEXT("step_21"), TEXT("{\"do\":\"item_count\",\"roots\":[\"bag\",\"inside\",\"bag\",\"inside\"],\"variant\":\"sweet\",\"traits\":{\"seal\":1}}"));
	TestTrue(TEXT("Both paid"),Int(*Out,TEXT("count"))==0);
	Step(TEXT("step_22"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"red_c\"}"));
	TestTrue(TEXT("Wrong variant survived"),Str(*Out,TEXT("variant"))==TEXT("bitter"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsWorldFootprintSQL, TEXT("UnrealExtendedSQLGameplay.Items.WorldFootprintSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsWorldFootprintSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"frame\",\"width\":3,\"height\":1,\"rotate\":true},{\"do\":\"item_define\",\"item\":\"stone\"},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":9,\"columns\":3},{\"do\":\"item_container_add\",\"container\":\"field\",\"owner\":\"world\",\"world\":true,\"slots\":3,\"columns\":3},{\"do\":\"item_give\",\"item\":\"frame\",\"stack\":\"rig\",\"to\":\"bag\",\"slot\":2,\"turn\":true,\"state\":{\"maker\":\"smith\"},\"cost\":43},{\"do\":\"item_container_add\",\"container\":\"socket\",\"parent\":\"rig\",\"slots\":2},{\"do\":\"item_give\",\"item\":\"stone\",\"stack\":\"gem\",\"to\":\"socket\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"rig\"}"));
	const auto& Cells = Arr(*Out,TEXT("cells"));
	TestTrue(TEXT("Rotated cells"),Cells.Num()==3 && Cells[0]->AsNumber()==2 && Cells[1]->AsNumber()==5 && Cells[2]->AsNumber()==8);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_give\",\"item\":\"stone\",\"stack\":\"collision\",\"to\":\"bag\",\"slot\":5}"), 0, TEXT("no_room"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"bag\",\"to\":\"bag\",\"slot\":1}"), 0, TEXT("no_room"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"bag\",\"to\":\"socket\"}"), 0, TEXT("moving_interior"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_move\",\"moves\":[{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"bag\",\"to\":\"field\"},{\"do\":\"item_move\",\"stack\":\"gem\",\"from\":\"socket\",\"to\":\"bag\"}],\"verified\":true}"), 0, TEXT("moving_interior"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"bag\",\"to\":\"field\"}"), 0, TEXT("access_denied"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"bag\",\"to\":\"field\",\"verified\":true}"));
	TestTrue(TEXT("World generation and stable identity"),Int(*Out,TEXT("spawn"))==1 && Str(*Out,TEXT("stack"))==TEXT("rig"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"gem\",\"verified\":true}"));
	TestTrue(TEXT("Socket moved with holder"),Str(*Out,TEXT("owner"))==TEXT("world") && Int(*Out,TEXT("custody"))==2);
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_give\",\"item\":\"stone\",\"stack\":\"block\",\"to\":\"bag\",\"slot\":2}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"field\",\"to\":\"bag\",\"verified\":true,\"spawn\":1,\"turn\":true,\"slot\":2}"), 0, TEXT("no_room"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"rig\",\"verified\":true}"));
	TestTrue(TEXT("Blocked pickup preserves world copy"),Str(*Out,TEXT("container"))==TEXT("field") && Int(*Out,TEXT("spawn"))==1 && Int(*Out,TEXT("birth"))==1);
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_take\",\"from\":\"bag\",\"stack\":\"block\"}"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"field\",\"to\":\"bag\",\"verified\":true,\"spawn\":1,\"turn\":true,\"slot\":2}"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"bag\",\"to\":\"field\",\"verified\":true}"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"field\",\"to\":\"bag\",\"verified\":true,\"spawn\":1,\"turn\":true,\"slot\":2}"), 0, TEXT("stale_spawn"));
	Step(TEXT("collect"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"field\",\"to\":\"bag\",\"verified\":true,\"spawn\":2,\"turn\":true,\"slot\":2}"));
	if (!T.Reopen()) return false;
	Step(TEXT("collect"), TEXT("{\"do\":\"item_move\",\"stack\":\"rig\",\"from\":\"field\",\"to\":\"bag\",\"verified\":true,\"spawn\":2,\"turn\":true,\"slot\":2}"));
	TestTrue(TEXT("Recovered reply"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_17"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"rig\"}"));
	TestTrue(TEXT("Original placement, traits and ID"),Str(*Out,TEXT("stack"))==TEXT("rig") && Int(*Out,TEXT("birth"))==1 && Int(*Out,TEXT("cost"))==43 && !Out->HasField(TEXT("spawn")) && Str(Ensure(*Out,TEXT("state")),TEXT("maker"))==TEXT("smith"));
	Step(TEXT("step_18"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"gem\"}"));
	TestTrue(TEXT("Socket owner restored"),Str(*Out,TEXT("owner"))==TEXT("alice") && Int(*Out,TEXT("custody"))==5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsIdentityPoliciesSQL, TEXT("UnrealExtendedSQLGameplay.Items.IdentityPoliciesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsIdentityPoliciesSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"item_define\",\"item\":\"package\",\"identity\":{\"version\":2,\"price\":[\"product\"]}}"), 0, TEXT("invalid_item"));
	Step(TEXT("step_2"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"package\",\"max_stack\":10,\"identity\":{\"version\":1,\"price\":[\"product\"],\"restock\":[\"product\",\"rarity\",\"maker\"]}},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":8},{\"do\":\"item_give\",\"item\":\"package\",\"stack\":\"first\",\"to\":\"bag\",\"slot\":0,\"cost_shape\":{\"ink\":1,\"paper\":2},\"state\":{\"product\":\"rare_book\",\"rarity\":\"uncommon\",\"maker\":\"alice\"},\"variant\":\"bound_edition\",\"quality\":2,\"cost\":15},{\"do\":\"item_give\",\"item\":\"package\",\"stack\":\"second\",\"to\":\"bag\",\"slot\":1,\"cost_shape\":{\"ink\":1,\"paper\":2},\"state\":{\"product\":\"rare_book\",\"rarity\":\"uncommon\",\"maker\":\"alice\"},\"variant\":\"bound_edition\",\"quality\":3,\"cost\":9},{\"do\":\"item_give\",\"item\":\"package\",\"stack\":\"rare\",\"to\":\"bag\",\"slot\":2,\"cost_shape\":{\"ink\":1,\"paper\":2},\"state\":{\"product\":\"rare_book\",\"rarity\":\"rare\",\"maker\":\"alice\"},\"variant\":\"bound_edition\",\"quality\":2},{\"do\":\"item_give\",\"item\":\"package\",\"stack\":\"other\",\"to\":\"bag\",\"slot\":3,\"cost_shape\":{\"ink\":1,\"paper\":1},\"state\":{\"product\":\"rare_book\",\"rarity\":\"uncommon\",\"maker\":\"alice\"},\"variant\":\"bound_edition\",\"quality\":2},{\"do\":\"item_give\",\"item\":\"package\",\"stack\":\"maker\",\"to\":\"bag\",\"slot\":4,\"cost_shape\":{\"ink\":1,\"paper\":2},\"state\":{\"product\":\"rare_book\",\"rarity\":\"uncommon\",\"maker\":\"bob\"},\"variant\":\"bound_edition\",\"quality\":2},{\"do\":\"item_give\",\"item\":\"package\",\"stack\":\"raw\",\"to\":\"bag\",\"slot\":5}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"second\",\"policy\":\"stack\"}"));
	TestTrue(TEXT("Physical quality differs"),!Bool(*Out,TEXT("value")) && Str(*Out,TEXT("difference"))==TEXT("quality"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"second\",\"policy\":\"restock\"}"));
	TestTrue(TEXT("Stock ignores quality and cost"),Bool(*Out,TEXT("value")));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"rare\",\"policy\":\"price\"}"));
	TestTrue(TEXT("Price ignores wrapping"),Bool(*Out,TEXT("value")));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"rare\",\"policy\":\"restock\"}"));
	TestTrue(TEXT("Restock distinguishes wrapping"),!Bool(*Out,TEXT("value")) && Str(*Out,TEXT("difference"))==TEXT("rarity"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"maker\",\"policy\":\"restock\"}"));
	TestTrue(TEXT("Stock distinguishes crafter"),Str(*Out,TEXT("difference"))==TEXT("maker"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"other\",\"policy\":\"stack\"}"));
	TestTrue(TEXT("Different cost recipe"),Str(*Out,TEXT("difference"))==TEXT("cost_shape"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"raw\",\"policy\":\"price\"}"));
	TestTrue(TEXT("Missing product excludes a lookup"),!Bool(*Out,TEXT("eligible")) && !Bool(*Out,TEXT("value")));
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_compare\",\"left\":\"first\",\"right\":\"second\",\"policy\":\"stack\",\"version\":2}"), 0, TEXT("invalid_policy"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_tidy\",\"container\":\"bag\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"other\"}"));
	TestTrue(TEXT("Physical merge rejected"),Int(*Out,TEXT("count"))==1 && !Out->HasField(TEXT("cost")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsLotIntervalsSQL, TEXT("UnrealExtendedSQLGameplay.Items.LotIntervalsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsLotIntervalsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":10},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":3},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\",\"slots\":2},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"count\":7,\"cost\":11},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"receiver\",\"to\":\"tray\",\"count\":3,\"cost\":8}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_move\",\"stack\":\"lot\",\"from\":\"bag\",\"to\":\"tray\",\"count\":3}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"receiver\"}"));
	TestTrue(TEXT("First slice is floor of 33 over 7"),Int(*Out,TEXT("count"))==6 && Int(*Out,TEXT("cost"))==12);
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_move\",\"stack\":\"lot\",\"from\":\"bag\",\"to\":\"tray\",\"count\":1}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"receiver\"}"));
	TestTrue(TEXT("One more unit preserves original denominator"),Int(*Out,TEXT("count"))==7 && Int(*Out,TEXT("cost"))==14 && Arr(*Out,TEXT("lots")).Num()==2);
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_move\",\"stack\":\"receiver\",\"from\":\"tray\",\"to\":\"bag\",\"count\":4}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("Transferred full lot plus one original share"),Int(*Out,TEXT("count"))==7 && Int(*Out,TEXT("cost"))==14);
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"receiver\"}"));
	TestTrue(TEXT("Residual retains exact remaining shares"),Int(*Out,TEXT("count"))==3 && Int(*Out,TEXT("cost"))==5);
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_move\",\"stack\":\"receiver\",\"from\":\"tray\",\"to\":\"bag\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("Both origins and exact total conserved"),Int(*Out,TEXT("count"))==10 && Int(*Out,TEXT("cost"))==19 && Arr(*Out,TEXT("lots")).Num()==2);
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"receiver\"}"), 0, TEXT("missing"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"uncosted\",\"to\":\"tray\"}"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_move\",\"stack\":\"lot\",\"from\":\"bag\",\"to\":\"tray\",\"count\":1}"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"uncosted\"}"));
	TestTrue(TEXT("Unknown stays unknown after merge"),!Out->HasField(TEXT("cost")) && Int(*Out,TEXT("count"))==2);
	return true;
}
#endif
