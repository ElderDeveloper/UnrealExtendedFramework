// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootRolledBundleSQL, TEXT("UnrealExtendedSQLGameplay.Loot.RolledBundleSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootRolledBundleSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"sword\",\"max_stack\":30},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":2}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_define\",\"table\":\"affix_pool\",\"entries\":[{\"id\":\"frost\",\"weight\":1,\"actions\":[],\"value\":1},{\"id\":\"fire\",\"weight\":1,\"actions\":[],\"value\":1},{\"id\":\"stone\",\"weight\":1,\"actions\":[],\"value\":1}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_define\",\"table\":\"child\",\"entries\":[{\"id\":\"swords\",\"chance\":1,\"count\":2,\"quality\":4,\"affixes\":{\"table\":\"affix_pool\",\"count\":2},\"actions\":[{\"do\":\"item_give\",\"to\":\"bag\",\"item\":\"sword\",\"stack\":\"blade\",\"state\":{\"wear\":{\"roll\":[5,9]}}}]}],\"multiplier\":3}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"supply\",\"entries\":[{\"id\":\"supply\",\"chance\":1,\"table\":\"child\"}],\"seed\":42,\"defer\":true,\"multiplier\":4}"));
	TestTrue(TEXT("Two affix draws and an inclusive roll"), Int(*Out,TEXT("draws"))==3 && Int(*Out,TEXT("stream"))==-1762140473);
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_define\",\"table\":\"affix_pool\",\"entries\":[{\"id\":\"replacement\",\"weight\":1,\"actions\":[]},{\"id\":\"replacement_two\",\"weight\":1,\"actions\":[]}]}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_take\",\"roll\":\"supply\",\"revision\":1}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"));
	TestTrue(TEXT("Quantity compounds once"), Int(*Out,TEXT("count"))==24 && Int(*Out,TEXT("quality"))==4);
	const auto* State = Obj(*Out,TEXT("state"));
	if (!TestTrue(TEXT("Recorded state"), State && Int(*State,TEXT("wear"))==7)) return false;
	const auto& Affixes = Arr(*State,TEXT("affixes"));
	TestTrue(TEXT("Distinct frozen affixes"), Affixes.Num()==2 && Affixes[0]->AsString()!=Affixes[1]->AsString() && !Affixes[0]->AsString().StartsWith(TEXT("replacement")) && !Affixes[1]->AsString().StartsWith(TEXT("replacement")));
	Step(TEXT("step_8"), TEXT("{\"do\":\"loot_define\",\"table\":\"cycle\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"affixes\":{\"table\":\"cycle\"}}]}"), 0, TEXT("invalid_child"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"loot_define\",\"table\":\"hidden\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"item_give\",\"state\":{\"suffix\":{\"table\":\"hidden\"}}}]}]}"), 0, TEXT("invalid_child"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootStreamVersionsSQL, TEXT("UnrealExtendedSQLGameplay.Loot.StreamVersionsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootStreamVersionsSQL::RunTest(const FString& Parameters)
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
	R.bPreview = true;
	Step(TEXT("step_1"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"tier\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"quality_min\":1,\"quality_max\":2,\"by_level\":{\"3\":{\"count\":3},\"4\":{\"value\":6}}}],\"seed\":42,\"level\":4,\"qualities\":{\"1\":0,\"2\":1},\"stream_version\":2,\"policy_version\":7,\"catalog_version\":11}"));
	const FString Quote = Result.Output;
	R.bPreview = false;
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"tier\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"quality_min\":1,\"quality_max\":2,\"by_level\":{\"3\":{\"count\":3},\"4\":{\"value\":6}}}],\"seed\":42,\"level\":4,\"qualities\":{\"1\":0,\"2\":1},\"stream_version\":2,\"policy_version\":7,\"catalog_version\":11}"));
	TestTrue(TEXT("Public versions and matching preview"), Quote == Result.Output && Int(*Out,TEXT("catalog_version"))==11 && Int(*Out,TEXT("policy_version"))==7 && Int(*Out,TEXT("stream_version"))==2 && Int(*Out,TEXT("draws"))==1);
	const auto& Awards = Arr(*Out,TEXT("options"));
	if (!TestTrue(TEXT("One graded award"),Awards.Num()==1)) return false;
	const auto& ResultEntry = *Awards[0]->AsObject();
	TestTrue(TEXT("Tier overlays and weighted quality"),Int(ResultEntry,TEXT("count"))==3 && Int(ResultEntry,TEXT("quality"))==2 && Int(ResultEntry,TEXT("value"))==18);
	const int64 Start = Int(*Out,TEXT("start_stream"));
	const int64 Next = int32(uint32(Start)*196314165u + 907633515u);
	TestTrue(TEXT("Explicit v2 stream state"),Start != 42 && Int(*Out,TEXT("stream"))==Next);
	if (!T.Reopen()) return false;
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_open\",\"roll\":\"tier\"}"));
	TestTrue(TEXT("Reopen restores stream"), Int(*Out,TEXT("stream"))==Next && Int(*Out,TEXT("start_stream"))==Start);
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"exact\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"quality_min\":1,\"quality_max\":2,\"by_level\":{\"3\":{\"count\":3},\"4\":{\"value\":6}}}],\"seed\":42,\"level\":4,\"qualities\":{\"1\":0,\"2\":1},\"stream_version\":2,\"policy_version\":7,\"catalog_version\":11,\"exact_tier\":true}"));
	TestTrue(TEXT("Exact tier skips lower override"),Arr(*Out,TEXT("options")).Num()==1 && Int(*Arr(*Out,TEXT("options"))[0]->AsObject(),TEXT("count"))==1);
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"unknown\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"quality_min\":1,\"quality_max\":2,\"by_level\":{\"3\":{\"count\":3},\"4\":{\"value\":6}}}],\"seed\":42,\"level\":4,\"qualities\":{\"1\":0,\"2\":1},\"stream_version\":3,\"policy_version\":7,\"catalog_version\":11}"), 0, TEXT("bad_roll"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"bad\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"by_level\":{\"2\":{\"weight\":1}}}],\"seed\":42}"), 0, TEXT("invalid_level"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootWeightedPitySQL, TEXT("UnrealExtendedSQLGameplay.Loot.WeightedPitySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootWeightedPitySQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"chest_1\",\"entries\":[{\"id\":\"rune\",\"scope\":\"world\",\"pity_scope\":\"party\",\"help_after\":3,\"weight\":0.00001,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]},{\"id\":\"junk\",\"weight\":1000000,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"chest_2\",\"entries\":[{\"id\":\"rune\",\"scope\":\"world\",\"pity_scope\":\"party\",\"help_after\":3,\"weight\":0.00001,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]},{\"id\":\"junk\",\"weight\":1000000,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"chest_3\",\"entries\":[{\"id\":\"rune\",\"scope\":\"world\",\"pity_scope\":\"party\",\"help_after\":3,\"weight\":0.00001,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]},{\"id\":\"junk\",\"weight\":1000000,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_times\",\"group\":\"rune\",\"scope\":\"party\"}"));
	TestTrue(TEXT("Three eligible losses"),Int(*Out,TEXT("misses"))==3);
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"chest_4\",\"entries\":[{\"id\":\"rune\",\"scope\":\"world\",\"pity_scope\":\"party\",\"help_after\":3,\"weight\":0.00001,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]},{\"id\":\"junk\",\"weight\":1000000,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42}"));
	TestTrue(TEXT("Fourth weighted draw guaranteed"),Int(*Out,TEXT("draws"))==1 && Arr(*Out,TEXT("options")).Num()==1 && Str(*Arr(*Out,TEXT("options"))[0]->AsObject(),TEXT("entry"))==TEXT("rune"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_times\",\"group\":\"rune\",\"scope\":\"world\"}"));
	TestTrue(TEXT("Issuance scope"),Int(*Out,TEXT("issued"))==1 && Int(*Out,TEXT("misses"))==0);
	Step(TEXT("step_7"), TEXT("{\"do\":\"loot_times\",\"group\":\"rune\",\"scope\":\"party\"}"));
	TestTrue(TEXT("Independent pity scope"),Int(*Out,TEXT("issued"))==0 && Int(*Out,TEXT("misses"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootSharedSourceSQL, TEXT("UnrealExtendedSQLGameplay.Loot.SharedSourceSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootSharedSourceSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"loot_source\",\"source\":\"cache\",\"players\":[\"alice\",\"bob\"],\"shared\":true}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"first\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42,\"source\":\"cache\",\"generation\":1,\"choose\":1}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"second\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42,\"source\":\"cache\",\"generation\":1,\"choose\":1}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("One shared occurrence"),Str(*Out,TEXT("roll"))==TEXT("first"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_restock\",\"source\":\"cache\",\"generation\":1,\"revision\":1,\"players\":[\"alice\",\"bob\"]}"), 0, TEXT("source_busy"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_access\",\"source\":\"cache\",\"generation\":1,\"revision\":1,\"players\":[\"alice\"]}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_view\",\"roll\":\"first\",\"generation\":1}"), 0, TEXT("denied"), TEXT("bob"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"first\",\"revision\":1,\"picked\":[\"option_1\"],\"generation\":1}"), 0, TEXT("denied"), TEXT("bob"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"loot_access\",\"source\":\"cache\",\"generation\":1,\"revision\":2,\"players\":[\"alice\",\"bob\"]}"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"loot_view\",\"roll\":\"first\",\"generation\":1,\"access_revision\":1}"), 0, TEXT("denied"), TEXT("bob"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"loot_view\",\"roll\":\"first\",\"generation\":1}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Public view omits private stream"),!Out->HasField(TEXT("trace")) && !Out->HasField(TEXT("seed")) && Arr(*Out,TEXT("options")).Num()==1);
	Step(TEXT("claim"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"first\",\"revision\":1,\"picked\":[\"option_1\"],\"generation\":1}"), 0, TEXT(""), TEXT("bob"));
	if (!T.Reopen()) return false;
	Step(TEXT("claim"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"first\",\"revision\":1,\"picked\":[\"option_1\"],\"generation\":1}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Replayed settlement"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_11"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"first\",\"revision\":1,\"picked\":[\"option_1\"],\"generation\":1}"), 0, TEXT("stale_offer"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"loot_restock\",\"source\":\"cache\",\"generation\":1,\"revision\":3,\"players\":[\"alice\",\"bob\"]}"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"loot_view\",\"roll\":\"first\",\"generation\":1}"), 0, TEXT("denied"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"old\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42,\"source\":\"cache\",\"generation\":1}"), 0, TEXT("denied"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"fresh\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42,\"source\":\"cache\",\"generation\":2}"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"rule_read\",\"key\":\"credit\"}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Winner paid once"),Int(*Out,TEXT("value"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootBuildOffersSQL, TEXT("UnrealExtendedSQLGameplay.Loot.BuildOffersSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootBuildOffersSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"rule_fact\",\"key\":\"rank\",\"value\":0}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"incompatible\",\"entries\":[{\"id\":\"book\",\"actions\":[{\"do\":\"rule_change\",\"key\":\"rank\",\"amount\":1,\"max\":1}],\"chance\":1},{\"id\":\"other\",\"actions\":[{\"do\":\"rule_change\",\"key\":\"rank\",\"amount\":1,\"max\":1}],\"chance\":1}],\"seed\":42,\"choose\":2,\"preflight\":true,\"exclude_on\":[\"limit\"]}"), 0, TEXT("incompatible_choices"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"rule_fact\",\"key\":\"rank\",\"value\":1}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_define\",\"table\":\"fallback\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"only_when\":{\"ask\":\"rule_read\",\"key\":\"rank\",\"is\":1}}]}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"backup\",\"entries\":[{\"id\":\"book\",\"actions\":[{\"do\":\"rule_change\",\"key\":\"rank\",\"amount\":1,\"max\":1}],\"chance\":1}],\"seed\":42,\"choose\":1,\"preflight\":true,\"exclude_on\":[\"limit\"],\"fallback\":\"fallback\"}"));
	TestTrue(TEXT("Known maximum uses alternate"),Arr(*Out,TEXT("options")).Num()==1 && Str(*Arr(*Out,TEXT("options"))[0]->AsObject(),TEXT("entry"))==TEXT("cash"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"rule_fact\",\"key\":\"rank\",\"value\":0}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"backup\",\"revision\":1,\"picked\":[\"option_1\"]}"), 0, TEXT("stale_build"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"loot_times\",\"group\":\"cash\",\"table\":\"fallback\"}"));
	TestTrue(TEXT("Refusal preserved the hold"),Int(*Out,TEXT("reserved"))==1 && Int(*Out,TEXT("issued"))==0);
	Step(TEXT("step_9"), TEXT("{\"do\":\"rule_fact\",\"key\":\"rank\",\"value\":1}"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"backup\",\"revision\":1,\"picked\":[\"option_1\"]}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"unknown\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"only_when\":{\"ask\":\"rule_scalar\",\"key\":\"no_such_sample\",\"is\":1}}],\"seed\":42,\"choose\":1,\"preflight\":true,\"exclude_on\":[\"limit\"]}"), 0, TEXT("eligibility_unknown"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"full\",\"entries\":[{\"id\":\"book\",\"actions\":[{\"do\":\"rule_change\",\"key\":\"rank\",\"amount\":1,\"max\":1}],\"chance\":1}],\"seed\":42,\"choose\":1,\"preflight\":true}"), 0, TEXT("build_unknown"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"short\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42,\"choose\":1,\"preflight\":true,\"exclude_on\":[\"limit\"],\"offer_size\":2}"), 0, TEXT("short_offer"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"partial\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}],\"seed\":42,\"choose\":1,\"preflight\":true,\"exclude_on\":[\"limit\"],\"offer_size\":2,\"allow_fewer\":true}"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootLimitsSQL, TEXT("UnrealExtendedSQLGameplay.Loot.LimitsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootLimitsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"zero\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"value\":1}],\"seed\":42,\"most_value\":0}"));
	TestTrue(TEXT("Explicit zero"),Arr(*Out,TEXT("options")).IsEmpty());
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"essential\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"value\":3},{\"id\":\"required\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"value\":4,\"sort\":9,\"mandatory\":true}],\"seed\":42,\"most_value\":5}"));
	TestTrue(TEXT("Reserve required budget"),Arr(*Out,TEXT("options")).Num()==1 && Str(*Arr(*Out,TEXT("options"))[0]->AsObject(),TEXT("entry"))==TEXT("required"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"short\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"value\":5,\"mandatory\":true}],\"seed\":42,\"most_value\":4}"), 0, TEXT("impossible_guarantee"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"unique\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"scope\":\"world\",\"group\":\"unique\",\"limit_by\":\"units\",\"most_times\":3,\"count\":4,\"divisible\":true}],\"seed\":42,\"choose\":1}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_times\",\"group\":\"unique\",\"scope\":\"world\"}"));
	TestTrue(TEXT("Trim to three reserved units"),Int(*Out,TEXT("reserved"))==3 && Int(*Out,TEXT("generation"))==1);
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_reset\",\"scope\":\"world\",\"group\":\"unique\",\"generation\":1,\"revision\":1}"), 0, TEXT("counter_busy"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"unique\",\"revision\":1,\"picked\":[\"option_1\"]}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"loot_times\",\"group\":\"unique\",\"scope\":\"world\"}"));
	TestTrue(TEXT("All units issued"),Int(*Out,TEXT("issued"))==3 && Int(*Out,TEXT("reserved"))==0);
	Step(TEXT("step_9"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"contender\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"scope\":\"world\",\"group\":\"unique\",\"limit_by\":\"units\",\"most_times\":3,\"count\":4,\"divisible\":true}],\"seed\":42}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("No more units"),Arr(*Out,TEXT("options")).IsEmpty());
	Step(TEXT("step_10"), TEXT("{\"do\":\"loot_reset\",\"scope\":\"world\",\"group\":\"unique\",\"generation\":1,\"revision\":2}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"obsolete\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"scope\":\"world\",\"group\":\"unique\",\"limit_by\":\"units\",\"most_times\":3,\"count\":4,\"divisible\":true,\"generation\":1}],\"seed\":42}"), 0, TEXT("stale_counter"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"new\",\"entries\":[{\"id\":\"cash\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}],\"scope\":\"world\",\"group\":\"unique\",\"limit_by\":\"units\",\"most_times\":3,\"count\":4,\"divisible\":true,\"generation\":2,\"expected_revision\":3}],\"seed\":42}"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"loot_times\",\"group\":\"unique\",\"scope\":\"world\"}"));
	TestTrue(TEXT("Fresh generation fenced"),Int(*Out,TEXT("generation"))==2 && Int(*Out,TEXT("issued"))==3);
	return true;
}
#endif
