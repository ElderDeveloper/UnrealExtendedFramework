// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionFixture.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
using namespace ESG;
using namespace ESG::Dynamic::Tests;

ESG_ACTION_TEST(FESGEndedActionsLeave, "EndedActionsLeave")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"tap","revision":0,"definition":{"root":{"id":"hit","type":"action","params":{"do":"rule_change","key":"hits","amount":1}}}})"));
	for (int32 I = 0; I < 600; ++I)
		if (!Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_start","action":"tap","activation":"press_%d","immediate":true})"), I), I)) return false;
	TestEqual(TEXT("No running row is left"), Play.Count(TEXT("activations")), 0);
	TestEqual(TEXT("The last results stay for late replies"), Play.Count(TEXT("closed")), 256);
	TestEqual(TEXT("One build for all presses"), Play.Count(TEXT("builds")), 1);
	Play.Do(TEXT(R"({"do":"dynamic_status","activation":"press_599"})"));
	Play.Shows(TEXT("phase"), TEXT("completed"));
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"tap","activation":"press_599","immediate":true})"), TEXT("invalid_activation"));
	Play.Refused(TEXT(R"({"do":"dynamic_status","activation":"press_10"})"), TEXT("activation_unavailable"));
	Play.Is(TEXT("hits"), 600);
	// More than that can end at one moment. The last one still gets its answer, although its name comes first.
	for (int32 I = 0; I < 257; ++I)
		if (!Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_start","action":"tap","activation":"wave_%d","immediate":true})"), I), 1000)) return false;
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"tap","activation":"alone","immediate":true})"), 1000);
	Play.Shows(TEXT("phase"), TEXT("completed"));
	TestEqual(TEXT("Still a bounded number of results"), Play.Count(TEXT("closed")), 256);
	// A cancelled action leaves too, unless a reaction is still owed.
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"ring","revision":0,"grants":{"echo":1}})"));
	const TCHAR* Echo = TEXT(R"({"do":"dynamic_start","action":"beat","activation":"%s","definition":{"pulses":2,"root":{"id":"hit","type":"action","event":"struck","params":{"do":"rule_change","key":"beats","amount":1}},
		"modifiers":{"echo":{"ops":[{"op":"rule","key":"later","event":"struck","defer":true,"node":{"id":"late","type":"action","params":{"do":"rule_change","key":"late","amount":1}}}]}}}})");
	Play.Do(FString(Echo).Replace(TEXT("%s"), TEXT("owing")));
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"owing","ordinal":1})"));
	const auto* Queued = Play.Event(TEXT("dynamic_trigger_queued"));
	if (!TestNotNull(TEXT("A queued reaction"), Queued)) return false;
	const int64 Sequence = Int(*Queued, TEXT("seq"));
	Play.Do(TEXT(R"({"do":"dynamic_cancel","activation":"owing"})"));
	TestEqual(TEXT("The owed reaction keeps its action"), Play.Count(TEXT("activations")), 1);
	Play.Restart();
	Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_dispatch","activation":"owing","event":1,"seq":%lld})"), Sequence));
	Play.Is(TEXT("late"), 1);
	TestEqual(TEXT("Then it leaves with its build"), Play.Count(TEXT("activations")) + Play.Count(TEXT("builds")), 1);
	// The other way round: the reaction first, the cancel after it.
	Play.Do(FString(Echo).Replace(TEXT("%s"), TEXT("quick")));
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"quick","ordinal":1})"));
	const int64 Next = Int(*Play.Event(TEXT("dynamic_trigger_queued")), TEXT("seq"));
	Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_dispatch","activation":"quick","event":1,"seq":%lld})"), Next));
	Play.Do(TEXT(R"({"do":"dynamic_cancel","activation":"quick"})"));
	TestEqual(TEXT("Nothing of the graph stays behind"), Play.Count(TEXT("activations")) + Play.Count(TEXT("builds")), 1);
	return true;
}

ESG_ACTION_TEST(FESGBuildsAreShared, "BuildsAreShared")
{
	FPlay Play(*this);
	auto Define = [&](int32 Index) { return FString::Printf(TEXT(R"({"do":"dynamic_define","action":"act_%d","revision":0,"definition":{"root":{"id":"core","type":"periodic","params":{"frequency":5},"children":[
		{"id":"rare","type":"action","params":{"do":"rule_change","key":"rare","amount":%d}},{"id":"plain","type":"action","params":{"do":"rule_change","key":"plain","amount":1}}]},
		"modifiers":{"more":{"ops":[{"op":"stat","target":{"id":"plain"},"value":1}]}}}})"), Index, Index + 1); };
	auto Press = [&](int32 Index, const TCHAR* Who, const TCHAR* Key) { return FString::Printf(TEXT(R"({"do":"dynamic_start","action":"act_%d","activation":"%s_%s_%d","immediate":true})"), Index, Who, Key, Index); };
	Play.Do(Define(0));
	for (const TCHAR* Who : {TEXT("alice"), TEXT("bob"), TEXT("cara")})
	{
		Play.Actor = Who;
		Play.Do(Press(0, Who, TEXT("one")));
	}
	TestEqual(TEXT("Three players use one build"), Play.Count(TEXT("builds")), 1);
	const auto* Memory = Play.Row(TEXT("memory"), TEXT("owner|bob|act_0"));
	if (!TestNotNull(TEXT("A counter row of its own"), Memory)) return false;
	TestTrue(TEXT("A counter change writes no graph"), Json(*Memory).Len() < 200);
	// Bob takes the upgrade. The others keep the plain build.
	Play.Actor = TEXT("bob");
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"pick","revision":0,"grants":{"more":2}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"act_0","activation":"held","held_until":5000})"));
	TestEqual(TEXT("Two different builds"), Play.Count(TEXT("builds")), 2);
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"pick","revision":1,"grants":{}})"));
	Play.Do(Press(0, TEXT("bob"), TEXT("two")));
	TestEqual(TEXT("The held action keeps the one it started with"), Play.Count(TEXT("builds")), 2);
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"held","ordinal":1})"));
	TestEqual(TEXT("It leaves after the last use"), Play.Count(TEXT("builds")), 1);
	Play.Is(TEXT("plain"), 5, TEXT("bob"));
	// Many actions fill a bounded cache instead of a row that grows.
	Play.Actor = TEXT("alice");
	for (int32 I = 1; I <= 300; ++I)
		if (!Play.Do(Define(I)) || !Play.Do(Press(I, TEXT("alice"), TEXT("many")), 100000 + I)) return false;
	TestTrue(TEXT("The cache has a limit"), Play.Count(TEXT("cached")) <= 256 && Play.Count(TEXT("builds")) <= 256);
	const auto* Holder = Play.Row(TEXT("holders"), TEXT("alice"));
	TestTrue(TEXT("No row collects builds or counters"), !Holder || Json(*Holder).Len() < 200);
	Play.Do(TEXT(R"({"do":"dynamic_build_info","action":"act_300"})"));
	TestTrue(TEXT("Current"), Bool(*Play.Out, TEXT("value")));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"act_1","activation":"again","immediate":true})"), 200000);
	Play.Shows(TEXT("phase"), TEXT("completed"));
	// Large builds make room earlier. Every player of this action has another number of upgrades. All of them start at
	// one moment, and each new one comes first by name, so nothing but its age protects its own build.
	FString Steps;
	for (int32 I = 0; I < 150; ++I) Steps += FString::Printf(TEXT(R"(,{"id":"n%d","type":"action","when":{"ask":"rule_read","key":"never","is":1},"params":{"do":"rule_emit","event":"spark","note":"%s"}})"), I, *FString::ChrN(250, TEXT('x')));
	Play.Do(FString(TEXT(R"({"do":"dynamic_define","action":"giant","revision":0,"definition":{"root":{"id":"s","type":"sequence","children":[{"id":"core","type":"action","params":{"do":"rule_change","key":"power","amount":1}})")) + Steps +
		TEXT(R"(]},"modifiers":{"more":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]}}}})"));
	for (int32 I = 40; I >= 1; --I)
	{
		Play.Actor = FString::Printf(TEXT("player_%02d"), I);
		if (!Play.Do(FString::Printf(TEXT(R"({"do":[{"do":"dynamic_set_source","source":"gear","revision":0,"grants":{"more":%d}},{"do":"dynamic_start","action":"giant","activation":"giant_%d","immediate":true}]})"), I, I))) return false;
	}
	int64 Size = 0;
	for (const auto& Pair : Play.Rows(TEXT("builds"))->Values) Size += Json(*Pair.Value->AsObject()).Len();
	TestTrue(FString::Printf(TEXT("%d builds with %lld characters leave room for others"), Play.Count(TEXT("builds")), Size), Size < 700 * 1024);
	Play.Is(TEXT("power"), 41, TEXT("player_40"));
	return true;
}

ESG_ACTION_TEST(FESGOldActionRowsOpen, "OldRowsOpen")
{
	FPlay Play(*this);
	// The layout of the release before: one row per player and per scope, and the build inside each activation.
	Play.State = Parse(TEXT(R"({"rules":{"facts":{"alice":{"energy":9}},"seq":20},"dynamic_actions":{
		"definitions":{"crop":{"revision":1,"definition":{"root":{"id":"second","type":"periodic","params":{"frequency":3},"children":[
			{"id":"rare","type":"action","params":{"do":"rule_change","key":"rare","amount":1}},{"id":"plain","type":"action","params":{"do":"rule_change","key":"plain","amount":1}}]}}}},
		"holders":{"alice":{"input_revision":4,"sources":{"hat":{"grants":{"luck":2},"layer":1,"revision":3},"shoe":{"grants":{},"layer":0,"revision":2}},
			"builds":{"crop":{"compiler":5,"version":1,"key":"old","compiles":7,"build":{"root":{"id":"second"}}}},
			"memory":{"crop":{"generation":0,"revision":2,"periodic":{"root|second":2}}},
			"inputs":{"left":{"epoch":2,"activation":"held","sequence":5}}}},
		"scopes":{"object|lathe":{"owner":"alice","transfer":"rebind","generation":3,"bound":{"alice":{"crop":{"generation":0,"revision":1,"periodic":{"root|second":1}}}}},
			"world|town":{"transfer":"carry","generation":1,"memory":{"crop":{"generation":0,"revision":1,"periodic":{"root|second":2}}}}},
		"activations":{
			"done":{"issuer":"alice","activation":"done","action":"crop","phase":"completed","revision":2,"ordinal":1,"generation":0,"scope":"owner","draw_version":2,"seed":0,"due":0,"held_until":0,"pending":{}},
			"held":{"issuer":"alice","activation":"held","action":"stamp","phase":"active","revision":3,"ordinal":0,"generation":0,"scope":"owner","draw_version":2,"seed":0,"due":0,"held_until":0,
				"input_slot":"left","input_generation":2,"sequence":5,"pending":{"mass":true},"answers":{"product":"grain"},"locks":{"mill":{"generation":4,"since":0}},"bound":{"mass":4},
				"build":{"input_revision":4,"definition_revision":1,"compiles":1,"work":1,"rules":[],"handlers":{"rule_change":"rules"},"targets":true,"wait_for":["name","mass"],
					"callbacks":{"name":{"provider":"clerk","generation":7,"result":"product","output":{"type":"id"}},"mass":{"provider":"scale","generation":9,"target":"mill","result":"mass"}},
					"root":{"type":"action","id":"ship","params":{"do":"rule_change","key":"$answer:product","amount":"$answer:mass"}}}},
			"owing":{"issuer":"alice","activation":"owing","action":"echo","phase":"completed","revision":2,"ordinal":1,"generation":0,"scope":"owner","draw_version":2,"seed":0,"due":0,"held_until":0,"queued":1,"through":0,"pending":{},
				"budgets":{"1":{"remaining":190,"pending":1}},
				"outbox":{"1":{"activation":"owing","issuer":"alice","signal":"struck","source":"hit","slot":"hit","target":"alice","rule_key":"ring|later","occurrence":"root|hit","pulse":1,"generation":1,"target_generation":0,
					"incoming":1,"coefficient":1,"eligible":1,"draw":5,"draw_version":2,"seq":18,"origin_seq":18,"event_id":1,"stream":"owing|0|1|deferred","rule":{"modifier":"ring","key":"later","event":"struck","defer":true,
						"node":{"id":"late","type":"action","params":{"do":"rule_change","key":"late","amount":1}}}}},
				"deferred_build":{"work":1,"handlers":{"rule_change":"rules"},"root":{"id":"hit","type":"action","event":"struck","params":{"do":"rule_change","key":"beats","amount":1}},
					"rules":[{"modifier":"ring","key":"later","event":"struck","defer":true,"node":{"id":"late","type":"action","params":{"do":"rule_change","key":"late","amount":1}}}]}}}}})"));
	const auto Old = Play.State;
	// Reading changes nothing and finds everything.
	Play.Do(TEXT(R"({"do":"dynamic_status","activation":"done"})"));
	Play.Shows(TEXT("phase"), TEXT("completed"));
	Play.Do(TEXT(R"({"do":"dynamic_scope_info","scope":"object","holder":"lathe","scope_generation":3,"action":"crop"})"));
	TestEqual(TEXT("Counter of a machine"), Int(*Obj(*Play.Out, TEXT("periodic")), TEXT("root|second")), int64(1));
	TestEqual(TEXT("Reading leaves old rows alone"), Json(*Obj(*Play.State, TEXT("dynamic_actions"))), Json(*Obj(*Old, TEXT("dynamic_actions"))));
	// The third harvest is the special one, although its counter moved to a row of its own.
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"crop","activation":"third","immediate":true})"));
	Play.Is(TEXT("rare"), 1);
	Play.Refused(TEXT(R"({"do":"dynamic_set_source","source":"shoe","revision":1,"grants":{"luck":1}})"), TEXT("source_changed"));
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"shoe","revision":2,"grants":{"luck":1}})"));
	Play.Shows(TEXT("revision"), 3);
	Play.Shows(TEXT("input_revision"), 5);
	TestTrue(TEXT("One row per source"), Play.Row(TEXT("sources"), TEXT("alice|host|hat")) && Play.Row(TEXT("sources"), TEXT("alice|host|shoe")));
	const auto* Holder = Play.Row(TEXT("holders"), TEXT("alice"));
	TestTrue(TEXT("The player row is small"), Holder && !Holder->HasField(TEXT("sources")) && !Holder->HasField(TEXT("builds")) && !Holder->HasField(TEXT("memory")) && Obj(*Holder, TEXT("inputs")));
	// A wait that was open in the old save takes its answer and pays once.
	Play.Refused(TEXT(R"({"do":"dynamic_resume","activation":"held","revision":3,"input_generation":2,"slot":"mass","provider":"scale","generation":9,"answer":6,"settle":true,"ordinal":1,"candidates":{"mill":5}})"), TEXT("stale_callback"));
	Play.Do(TEXT(R"({"do":"dynamic_resume","activation":"held","revision":3,"input_generation":2,"slot":"mass","provider":"scale","generation":9,"answer":6,"settle":true,"ordinal":1,"candidates":{"mill":4}})"));
	Play.Shows(TEXT("phase"), TEXT("completed"));
	Play.Is(TEXT("grain"), 6);
	// So does a reaction that was still in the queue.
	Play.Do(TEXT(R"({"do":"dynamic_dispatch","activation":"owing","event":1,"seq":18})"));
	Play.Is(TEXT("late"), 1);
	TestNull(TEXT("Settled work leaves"), Play.Row(TEXT("activations"), TEXT("owing")));
	Play.Do(TEXT(R"({"do":"dynamic_transfer_scope","scope":"object","holder":"lathe","scope_generation":3,"owner":"bob"})"));
	TestNotNull(TEXT("The counter of the former owner"), Play.Row(TEXT("memory"), TEXT("object|lathe|alice|crop")));
	// Opening the world converts the rest. The result of an ended action stays with the other results.
	Play.Do(TEXT(R"({"do":"rule_open","session":"second_evening"})"));
	TestEqual(TEXT("No ended action is in the way"), Play.Count(TEXT("activations")), 0);
	Play.Do(TEXT(R"({"do":"dynamic_status","activation":"done"})"));
	Play.Shows(TEXT("phase"), TEXT("completed"));
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"crop","activation":"done","immediate":true})"), TEXT("invalid_activation"));
	TestNotNull(TEXT("Counter of the town"), Play.Row(TEXT("memory"), TEXT("world|town|crop")));
	// A new name finds the old rows too, before anybody has opened the world.
	FPlay Fresh(*this);
	Fresh.State = Parse(Json(*Old));
	Fresh.Do(TEXT(R"({"do":"dynamic_rename","action":"crop","to":"harvest"})"));
	TestNotNull(TEXT("Counter of the town under the new name"), Fresh.Row(TEXT("memory"), TEXT("world|town|harvest")));
	TestNotNull(TEXT("Counter of the machine under the new name"), Fresh.Row(TEXT("memory"), TEXT("object|lathe|alice|harvest")));
	Fresh.Do(TEXT(R"({"do":"dynamic_start","action":"harvest","activation":"third","immediate":true})"));
	Fresh.Is(TEXT("rare"), 1);
	Fresh.Refused(TEXT(R"({"do":"dynamic_start","action":"crop","activation":"fourth","immediate":true})"), TEXT("invalid_action"));
	return true;
}

ESG_ACTION_TEST(FESGActionReceiptsStay, "ReceiptsOutliveActions")
{
	ESG::Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("define"), TEXT(R"({"do":"dynamic_define","action":"mine","revision":0,"definition":{"root":{"id":"swing","type":"action","params":{"do":"rule_change","key":"ore","amount":2}}}})"));
	const TCHAR* Press = TEXT(R"({"do":"dynamic_start","action":"mine","activation":"first","immediate":true})");
	const auto First = DB.Send(TEXT("press"), Press);
	if (!DB.Reopen()) return false;
	// The action is over and its row is small, but the same request still gets its answer and pays nothing.
	const auto Again = DB.Send(TEXT("press"), Press);
	TestTrue(TEXT("The first answer"), Again.bReplay && Again.Output == First.Output);
	TestEqual(TEXT("Paid once"), Int(*Parse(DB.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"ore"})")).Output), TEXT("value")), int64(2));
	return true;
}
#endif
