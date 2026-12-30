// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionFixture.h"
#include "ESGActionPrediction.h"
#include "ESGActionSources.h"
#include "ESGDynamicRows.h"
#include "ESGTransfer.h"
#include "Misc/ScopeExit.h"

// What happens to actions between two evenings: saved rows that are not in order, content that got another name, a
// character that travels, and presses that the host has refused.
#if WITH_DEV_AUTOMATION_TESTS
using namespace ESG;
using namespace ESG::Dynamic::Tests;

/** The rows of one family for a change behind the back of the plugin, as a broken disk or an editor of saves makes it. */
static FJsonObject& SavedRow(FPlay& Play, const TCHAR* Family, const FString& Key)
{
	Play.Restart();
	return Ensure(Ensure(Ensure(*Play.State, TEXT("dynamic_actions")), Family), Key);
}

ESG_ACTION_TEST(FESGDamagedBuilds, "DamagedBuildsStandStill")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"drill","revision":0,"definition":{"pulses":9,"interval":1000,"auto":true,"root":{"id":"d","type":"action","params":{"do":"rule_change","key":"ore","amount":1}}}})"), 0);
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"drill","activation":"mine","input_slot":"main","input_generation":1,"sequence":1})"));
	const FString Build = Str(*Play.Row(TEXT("activations"), TEXT("mine")), TEXT("build"));
	Ensure(Ensure(Ensure(SavedRow(Play, TEXT("builds"), Build), TEXT("build")), TEXT("root")), TEXT("params")).SetNumberField(TEXT("amount"), 1000);
	Play.Do(TEXT(R"({"do":"rule_open","session":"second_evening"})"), 10);
	TestTrue(TEXT("The host learns of it"), Json(*Play.Out).Contains(TEXT("build_damaged")) && Json(*Play.Out).Contains(TEXT("activations/mine")));
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 1000);
	TestEqual(TEXT("And is told that the action waits for a decision"), Play.Heard(TEXT("dynamic_stuck")), 1);
	Play.Refused(TEXT(R"({"do":"dynamic_settle_pulse","activation":"mine","ordinal":1})"), TEXT("build_damaged"));
	Play.Refused(TEXT(R"({"do":"dynamic_cancel","activation":"mine"})"), TEXT("build_damaged"));
	Play.Is(TEXT("ore"), 0);
	// The player is not blocked: the button is free, and the next start compiles again instead of taking the broken one.
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"drill","activation":"next","input_slot":"main","input_generation":2,"sequence":1})"));
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"next","ordinal":1})"));
	Play.Is(TEXT("ore"), 1);
	// The same definition gives the same build again. So the one that stood still can go on.
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 6000);
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 6000);
	TestTrue(TEXT("Repaired by the same content"), Play.Fact(TEXT("ore")) > 1);
	// Nobody can repair this one. Giving it up needs no build.
	FPlay Lost(*this);
	Lost.Do(TEXT(R"({"do":"dynamic_start","action":"once","activation":"lost","definition":{"pulses":2,"root":{"id":"d","type":"action","params":{"do":"rule_change","key":"ore","amount":1}}}})"));
	const FString Key = Str(*Lost.Row(TEXT("activations"), TEXT("lost")), TEXT("build"));
	Lost.Restart();
	Ensure(Ensure(*Lost.State, TEXT("dynamic_actions")), TEXT("builds")).RemoveField(Key);
	Lost.Do(TEXT(R"({"do":"rule_open","session":"second_evening"})"), 10);
	TestTrue(TEXT("Missing"), Json(*Lost.Out).Contains(TEXT("missing_build")));
	Lost.Do(TEXT(R"({"do":"dynamic_abandon","activation":"lost","reason":"save_broken"})"));
	Lost.Shows(TEXT("phase"), TEXT("cancelled"));
	TestEqual(TEXT("Nothing is left"), Lost.Count(TEXT("activations")), 0);
	return true;
}

ESG_ACTION_TEST(FESGStoredContent, "StoredContentIsNamedAndRuns")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"dig","revision":0,"definition":{"root":{"id":"core","type":"action","tags":["tool"],"params":{"do":"rule_change","key":"ore","amount":1}}}})"));
	// An older release published these without a look at them.
	SavedRow(Play, TEXT("library"), TEXT("modifier|typo")) = *Parse(TEXT(R"({"revision":1,"body":{"applies":{"tag":"tool"},"ops":[{"op":"child","key":"k","target":{"id":"core"},"node":{"id":"oops","type":"sequence","kind":"delivery","children":[{"id":"z","type":"action","params":{"do":"rule_change","key":"z","amount":1}}]}}]}})"));
	SavedRow(Play, TEXT("live"), TEXT("title")) = *Parse(TEXT(R"({"revision":1,"layer":0,"grants":{"typo":{"question":{"ask":"rule_word","key":"title"}}}})"));
	Play.Do(TEXT(R"({"do":"dynamic_check"})"));
	const FString Found = Json(*Play.Out);
	TestTrue(TEXT("The upgrade is named: ") + Found, !Bool(*Play.Out, TEXT("value"), true) && Found.Contains(TEXT("modifier|typo.ops[0]")));
	TestTrue(TEXT("So is the source"), Found.Contains(TEXT("source|title.typo")) && Found.Contains(TEXT("comparison_type")));
	// A source without a number gives nothing. It does not stop the others.
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"a","immediate":true})"));
	Play.Is(TEXT("ore"), 1);
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"ring","revision":0,"grants":{"typo":1}})"));
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"b","immediate":true})"), TEXT("invalid_graph"));
	// These two fields had no meaning in an older release, and nobody looked at them. The actions still work.
	SavedRow(Play, TEXT("definitions"), TEXT("saw")) = *Parse(TEXT(R"({"revision":4,"definition":{"root":{"id":"core","type":"action","with":{"amount":3},"params":{"do":"rule_change","key":"planks","amount":1}},
		"modifiers":{"sharp":{"ops":[{"op":"stat","target":{"id":"core","occurrence":5},"value":1}]}}}})"));
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"ring","revision":1,"grants":{"sharp":1}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"saw","activation":"c","immediate":true})"));
	Play.Is(TEXT("planks"), 1);
	return true;
}

ESG_ACTION_TEST(FESGRenamedContentInBuilds, "RenamedContentKeepsItsBuilds")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":9},{"do":"item_container_add","container":"bag","owner":"alice","slots":4}]})"), 0);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"mine","revision":0,"definition":{"pulses":3,"root":{"id":"g","type":"action","params":{"do":"item_give","item":"ore","count":1,"to":"bag"}}}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"mine","activation":"a","immediate":true})"));
	Play.Do(TEXT(R"({"do":"item_migrate","revision":0,"updates":[{"item":"ore","renamed":"iron_ore"}]})"));
	for (const auto& Pair : Play.Rows(TEXT("builds"))->Values) TestTrue(TEXT("Still stored under its content"), Dynamic::DigestOf(*Obj(*Pair.Value->AsObject(), TEXT("build"))) == FString(*Pair.Key));
	Play.Do(TEXT(R"({"do":"rule_open","session":"next_release"})"), 10);
	TestFalse(TEXT("Nothing is damaged"), Json(*Play.Out).Contains(TEXT("activations/a")));
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"a","ordinal":2})"));
	Play.Do(TEXT(R"({"do":"item_count","item":"iron_ore","from":"bag"})"));
	TestEqual(TEXT("The running action gives the renamed thing"), Int(*Play.Out, TEXT("count")), int64(2));
	return true;
}

ESG_ACTION_TEST(FESGUpgradesTravel, "UpgradesTravel")
{
	using EStage = EESGTransferStage;
	FPlay Home(*this), Harbor(*this);
	const TCHAR* Dig = TEXT(R"({"do":"dynamic_define","action":"dig","revision":0,"definition":{"reserve":[{"do":"rule_change","key":"deposit","amount":-1}],"on_cancel":[{"do":"rule_change","key":"deposit","amount":1}],"ends":{"owner_lost":"cancel"},"pulses":9,"input":{"conflict":"queue"},
		"root":{"id":"core","type":"action","params":{"do":"rule_change","key":"ore","amount":1}},"modifiers":{"sharp":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},"heavy":{"ops":[{"op":"stat","target":{"id":"core"},"value":10}]}}}})");
	for (FPlay* World : {&Home, &Harbor}) { World->Do(Dig); World->Do(TEXT(R"({"do":"rule_fact","key":"deposit","value":2})")); }
	Home.Do(TEXT(R"({"do":"dynamic_draft","draft":"level_two","actions":["dig"],"pool":{"sharp":1},"travels":true})"), 1000);
	Home.Do(TEXT(R"({"do":"dynamic_pick","draft":"level_two","choice":"sharp"})"));
	Home.Do(TEXT(R"({"do":"dynamic_set_source","source":"blessing","kind":"shrine","revision":0,"grants":{"sharp":2},"travels":true,"until":61000})"));
	Home.Do(TEXT(R"({"do":"dynamic_set_source","source":"hammer","revision":0,"grants":{"heavy":1}})"));
	Home.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"held","input_slot":"main","input_generation":1,"sequence":1})"));
	Home.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"waits","input_slot":"main","input_generation":1,"sequence":2})"));
	Home.Is(TEXT("deposit"), 1);

	FESGTransferPolicy Policy;
	UseDeclaredTravel(Policy);
	auto Records = MakeShared<FJsonObject>();
	auto Go = [&](FPlay& Here, EStage Stage, int64 Now)
	{
		FESGTransfer T;
		T.Player = TEXT("player_1");
		T.Character = TEXT("alice");
		T.Stage = Stage;
		T.Now = Now;
		FJsonObject Plan;
		TestTrue(TEXT("Prepared"), Policy.Prepare(T, *Here.State, *Records, Plan));
		Here.Actor = TEXT("player_1");
		if (Plan.HasField(TEXT("do"))) Here.Do(Json(Plan), Now);
		Here.Actor = TEXT("alice");
		return Plan.HasField(TEXT("do"));
	};
	TestTrue(TEXT("Something was going on"), Go(Home, EStage::Depart, 11000));
	Home.Do(TEXT(R"({"do":"dynamic_status","activation":"held"})"));
	Home.Shows(TEXT("cause"), TEXT("owner_lost"));
	Home.Is(TEXT("deposit"), 2);
	TestEqual(TEXT("The press that waited is gone too"), Home.Count(TEXT("activations")), 0);
	TestFalse(TEXT("Nobody leaves twice"), Go(Home, EStage::Depart, 11000));
	TestTrue(TEXT("One record, and the hammer stays"), Records->Values.Num() == 1 && Json(*Records).Contains(TEXT("\"kind\":\"upgrades\"")) && !Json(*Records).Contains(TEXT("heavy")));

	// The harbor has a clock of its own. The blessing lasts as long as it would have at home.
	TestTrue(TEXT("Arrived"), Go(Harbor, EStage::Admit, 500));
	Harbor.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"one","immediate":true})"), 50499);
	Harbor.Is(TEXT("ore"), 4);
	Harbor.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"two","immediate":true})"), 50500);
	Harbor.Is(TEXT("ore"), 6);
	Harbor.Do(TEXT(R"({"do":"dynamic_draft","draft":"level_three","source":"level_two","actions":["dig"],"pool":{"heavy":1}})"));
	Harbor.Do(TEXT(R"({"do":"dynamic_pick","draft":"level_three","choice":"heavy"})"));
	TestTrue(TEXT("Leaves again"), Go(Harbor, EStage::Export, 60000));
	Harbor.Is(TEXT("deposit"), 2);
	Harbor.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"ghost","immediate":true})"));
	Harbor.Is(TEXT("ore"), 7);

	Home.Restart();
	TestTrue(TEXT("Back home with the new one"), Go(Home, EStage::Return, 70000));
	Home.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"again","immediate":true})"));
	Home.Is(TEXT("ore"), 22);
	TestFalse(TEXT("A repeated return changes nothing"), Go(Home, EStage::Return, 70000));
	Home.bGuest = true;
	Home.Refused(TEXT(R"({"do":"dynamic_arrive","owner":"alice","sources":{"draft|gift":{"grants":{"heavy":9}}}})"), TEXT("host_only"));
	Home.Refused(TEXT(R"({"do":"dynamic_leave","owner":"bob"})"), TEXT("host_only"));
	return true;
}

ESG_ACTION_TEST(FESGCuesHaveKeys, "EveryCueHasItsOwnKey")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"twin","revision":0,"definition":{"targets":true,"pulses":2,"cues":{"spark":{"on":"signal","event":"hit"},"boom":{"on":"signal","event":"hit","once":"target"}},
		"root":{"id":"r","type":"repeat","params":{"times":2},"children":[{"id":"h","type":"action","event":"hit","params":{"do":"rule_change","key":"hits","amount":1}}]}}})"));
	TSet<FString> Keys;
	int32 Cues = 0;
	auto Collect = [&] { for (const auto& V : Play.Events) if (Str(*V->AsObject(), TEXT("event")) == TEXT("dynamic_cue")) { ++Cues; Keys.Add(Str(*V->AsObject(), TEXT("key"))); } };
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"twin","activation":"a","immediate":true,"candidates":{"ann":1,"bob":1}})"));
	Collect();
	TestEqual(TEXT("Four sparks and two booms"), Cues, 6);
	Play.Restart();
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"a","ordinal":2,"candidates":{"ann":1,"bob":1}})"));
	Collect();
	TestTrue(TEXT("No two of them share a key"), Cues == 12 && Keys.Num() == 12);
	return true;
}

ESG_ACTION_TEST(FESGRefusedPresses, "RefusedPressesAreTakenBack")
{
	FESGActionPrediction Rounds;
	Rounds.SetBuild(TEXT("1/0"));
	Rounds.Reconcile({1, 0, 5, TEXT("1/0")});
	TestTrue(TEXT("Three shots are shown"), Rounds.Press(1, 1) && Rounds.Press(2, 1) && Rounds.Press(3, 1) && Rounds.GetUnits() == 2);
	// The host paid for the first one. A wall stopped the second one, and it cost nothing.
	TestTrue(TEXT("Answer"), Rounds.Reconcile({2, 2, 4, TEXT("1/0"), {2}}));
	const auto Undone = Rounds.TakeUndone();
	TestTrue(TEXT("The second cue is taken back, once"), Undone.Num() == 1 && Undone[0] == 2 && Rounds.TakeUndone().IsEmpty());
	TestEqual(TEXT("The third still counts"), Rounds.GetUnits(), int64(3));
	// An answer that got lost is repeated in the next one.
	TestTrue(TEXT("Next"), Rounds.Reconcile({3, 3, 4, TEXT("1/0"), {2, 3}}) && Rounds.TakeUndone() == TArray<int64>{3} && Rounds.GetUnits() == 4);
	return true;
}

ESG_ACTION_TEST(FESGDescribedSteps, "StepsSayWhatTheyNeed")
{
	ON_SCOPE_EXIT { for (const TCHAR* Name : {TEXT("test_heavy"), TEXT("test_told"), TEXT("test_foreign")}) UnregisterActionStep(Name); };
	TestTrue(TEXT("Five commands at a visit"), RegisterActionStep(TEXT("test_heavy"), TEXT(R"({"version":1,"type":"action","work":5,"reads":["rules"],"thread":"any","params":{"do":"rule_change","key":"ore","amount":1}})")));
	TestTrue(TEXT("Something on the screen"), RegisterActionStep(TEXT("test_told"), TEXT(R"({"version":1,"type":"action","kind":"delivery","thread":"game","params":{"do":"rule_enqueue","payload":{"show":"sparks"}}})")));
	TestTrue(TEXT("A feature that nobody has"), RegisterActionStep(TEXT("test_foreign"), TEXT(R"({"version":1,"type":"action","reads":["weather"],"params":{"do":"rule_change","key":"rain","amount":1}})")));
	TestFalse(TEXT("The game thread cannot wait inside a plan"), RegisterActionStep(TEXT("test_bad"), TEXT(R"({"version":1,"type":"action","thread":"game","params":{"do":"rule_change","key":"ore","amount":1}})")));
	TestFalse(TEXT("No such type"), RegisterActionStep(TEXT("test_bad"), TEXT(R"({"version":1,"type":"acton"})")));
	TestFalse(TEXT("A field that nobody reads"), RegisterActionStep(TEXT("test_bad"), TEXT(R"({"version":1,"type":"action","wrok":5,"params":{"do":"rule_change","key":"ore","amount":1}})")));
	FPlay Play(*this);
	auto Define = [](const TCHAR* Action, const TCHAR* Step, int32 Times) { return FString::Printf(TEXT(R"({"do":"dynamic_define","action":"%s","revision":0,"definition":{"root":{"id":"many","type":"repeat","params":{"times":%d},"children":[{"id":"one","use":"%s"}]}}})"), Action, Times, Step); };
	Play.Do(Define(TEXT("fits"), TEXT("test_heavy"), 38));
	Play.Refused(Define(TEXT("too_much"), TEXT("test_heavy"), 39), TEXT("invalid_graph"));
	Play.Do(TEXT(R"({"do":"dynamic_preview","action":"fits"})"));
	TestEqual(TEXT("The bound counts them"), Int(*Obj(*Play.Out, TEXT("bound")), TEXT("visits")), int64(191));
	Play.Refused(Define(TEXT("rain"), TEXT("test_foreign"), 1), TEXT("missing_provider"));
	Play.Do(Define(TEXT("show"), TEXT("test_told"), 2));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"show","activation":"a","immediate":true})"));
	const auto* Messages = Obj(*Obj(*Play.State, TEXT("rules")), TEXT("outbox"));
	TestTrue(TEXT("Two messages wait for the commit"), Messages && Messages->Values.Num() == 2);
	return true;
}

ESG_ACTION_TEST(FESGOwedReactionsCanEnd, "OwedReactionsCanEnd")
{
	// The action is over, but a later reaction of it waits for somebody who will never answer.
	FPlay Play(*this);
	const TCHAR* Throw = TEXT(R"({"do":"dynamic_start","action":"throw","activation":"a","immediate":true,"definition":{"auto":true,"root":{"id":"t","type":"action","event":"thrown","params":{"do":"rule_change","key":"thrown","amount":1}},
		"modifiers":{"fuse":{"ops":[{"op":"rule","key":"boom","event":"thrown","defer":true,"node":{"id":"w","type":"wait","params":{"slot":"land"},"children":[{"id":"b","type":"action","params":{"do":"rule_change","key":"booms","amount":1}}]}}]}}}})");
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"bomb","revision":0,"grants":{"fuse":1}})"), 0);
	Play.Do(Throw);
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 1);
	TestEqual(TEXT("It waits"), Play.Count(TEXT("activations")), 1);
	const auto Before = Play.State;
	Play.Do(TEXT(R"({"do":"dynamic_abandon","activation":"a","reason":"level_unloaded"})"), 10);
	TestTrue(TEXT("Given up"), Play.Count(TEXT("activations")) == 0 && Play.Heard(TEXT("dynamic_trigger_discarded")) == 1);
	// A reset of its counters settles the same question by itself.
	Play.State = Before;
	Play.Do(TEXT(R"({"do":"dynamic_reset","action":"throw","generation":0})"), 20);
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 20);
	TestTrue(TEXT("Nothing waits for ever"), Play.Count(TEXT("activations")) == 0 && Play.Heard(TEXT("dynamic_trigger_discarded")) == 1);
	return true;
}
#endif
