// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
using namespace ESG;
using namespace ESG::Dynamic::Tests;

// One press of an inline definition. $name stands for the activation.
static FString PressOf(const TCHAR* Name, const FString& Definition, const TCHAR* More = TEXT(""))
{
	return FString::Printf(TEXT(R"({"do":"dynamic_start","action":"probe","activation":"%s","immediate":true%s,"definition":%s})"), Name, More, *Definition);
}
static FString AddOf(const TCHAR* Id, const TCHAR* Key, const TCHAR* More = TEXT(""))
{
	return FString::Printf(TEXT(R"({"id":"%s","type":"action","params":{"do":"rule_change","key":"%s","amount":1}%s})"), Id, Key, More);
}

ESG_ACTION_TEST(FESGStepConditions, "StepConditions")
{
	FPlay Play(*this);
	const TCHAR* If = TEXT(R"(,"when":{"ask":"rule_fact","key":"open","at_least":1})");
	const FString Graph = FString::Printf(TEXT(R"({"root":{"id":"all","type":"sequence","children":[%s,{"id":"twice","type":"repeat","params":{"times":2},"children":[%s,%s]}]}})"),
		*AddOf(TEXT("first"), TEXT("gated"), If), *AddOf(TEXT("inner"), TEXT("gated"), If), *AddOf(TEXT("always"), TEXT("plain")));
	Play.Do(TEXT(R"({"do":"rule_fact","key":"open","value":0})"));
	Play.Do(PressOf(TEXT("shut"), Graph));
	Play.Is(TEXT("gated"), 0);
	Play.Is(TEXT("plain"), 2);
	Play.Do(TEXT(R"({"do":"rule_fact","key":"open","value":1})"));
	Play.Do(PressOf(TEXT("open"), Graph));
	Play.Is(TEXT("gated"), 3);
	// Something unknown never counts as no.
	const FString Unknown = Graph.Replace(TEXT("\"key\":\"open\""), TEXT("\"key\":\"never_set\",\"field\":\"known_value\""));
	Play.Refused(PressOf(TEXT("dark"), Unknown), TEXT("unknown"));
	// A condition that could never act is refused where it stands.
	Play.Refused(PressOf(TEXT("root"), FString::Printf(TEXT(R"({"root":%s})"), *AddOf(TEXT("only"), TEXT("plain"), If))), TEXT("invalid_graph"));
	// Values of the graph itself can be compared too.
	const FString Local = TEXT(R"({"root":{"id":"all","type":"sequence","children":[
		{"id":"roll","type":"action","params":{"do":"rule_change","key":"dice","amount":4},"outputs":{"eyes":{"type":"integer","field":"value"}}},
		{"id":"high","type":"action","when":{"ask":"dynamic_value","value":{"read":"eyes"},"at_least":4},"params":{"do":"rule_change","key":"won","amount":"$read:eyes"}},
		{"id":"low","type":"action","when":{"ask":"dynamic_value","value":{"read":"eyes"},"at_most":3},"params":{"do":"rule_change","key":"lost","amount":1}}]}})");
	Play.Do(PressOf(TEXT("dice"), Local));
	Play.Is(TEXT("won"), 4);
	Play.Is(TEXT("lost"), 0);
	return true;
}

ESG_ACTION_TEST(FESGGatesSurviveEdits, "GatesSurviveEdits")
{
	const FString Pool = FString::Printf(TEXT(R"("root":{"id":"pool","type":"weighted","children":[%s,%s]})"),
		*AddOf(TEXT("eel"), TEXT("eel"), TEXT(R"(,"weight":1000000,"when":{"ask":"rule_fact","key":"open","at_least":1})")), *AddOf(TEXT("perch"), TEXT("perch")));
	for (const TCHAR* Addressing : {TEXT("1"), TEXT("2")})
		for (const TCHAR* Edit : {TEXT(R"({"op":"wrap","key":"twice","target":{"id":"eel"},"node":{"id":"two","type":"repeat","params":{"times":2},"children":["$wrapped"]}})"),
			TEXT(R"({"op":"replace","key":"other","target":{"id":"eel"},"node":{"id":"pike","type":"action","params":{"do":"rule_change","key":"pike","amount":1}}})")})
		{
			FPlay Play(*this);
			const FString Definition = FString::Printf(TEXT(R"({"addressing":%s,%s,"modifiers":{"hook":{"ops":[%s]}}})"), Addressing, *Pool, Edit);
			Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"rod","revision":0,"grants":{"hook":1}})"));
			Play.Do(TEXT(R"({"do":"rule_fact","key":"open","value":0})"));
			Play.Do(PressOf(TEXT("shut"), Definition));
			Play.Is(TEXT("perch"), 1);
			Play.Do(TEXT(R"({"do":"rule_fact","key":"open","value":1})"));
			Play.Do(PressOf(TEXT("open"), Definition));
			Play.Is(TEXT("perch"), 1);
			TestEqual(TEXT("The edited entry keeps its place and its weight"), Play.Fact(TEXT("eel")) + Play.Fact(TEXT("pike")), int64(FCString::Strstr(Edit, TEXT("wrap")) ? 2 : 1));
		}
	return true;
}

ESG_ACTION_TEST(FESGSameStepTwice, "SameStepTwice")
{
	FPlay Play(*this);
	const FString Definition = FString::Printf(TEXT(R"({"root":{"id":"harvest","type":"sequence","children":[%s]},"modifiers":{
		"rain":{"ops":[{"op":"child","target":{"id":"harvest"},"node":%s}]},"sun":{"ops":[{"op":"child","target":{"id":"harvest"},"node":%s}]},
		"charm":{"ops":[{"op":"wrap","target":{"id":"pick"},"node":{"id":"fifth","type":"periodic","params":{"frequency":2},"children":[%s,"$wrapped"]}}]}}})"),
		*AddOf(TEXT("pick"), TEXT("crop")), *AddOf(TEXT("bonus"), TEXT("bonus")), *AddOf(TEXT("bonus"), TEXT("bonus")), *AddOf(TEXT("pick"), TEXT("golden")));
	// Two upgrades add a step of the same name, a third one names its special step like the one it wraps.
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"gear","revision":0,"grants":{"rain":1,"sun":1,"charm":1}})"));
	Play.Do(PressOf(TEXT("one"), Definition));
	Play.Do(PressOf(TEXT("two"), Definition));
	Play.Is(TEXT("bonus"), 4);
	Play.Is(TEXT("crop"), 1);
	Play.Is(TEXT("golden"), 1);
	// Entries of a pool are named by their edge, so there a second one is a mistake.
	Play.Refused(PressOf(TEXT("pool"), FString::Printf(TEXT(R"({"root":{"id":"pool","type":"weighted","children":[%s,%s]}})"), *AddOf(TEXT("eel"), TEXT("eel")), *AddOf(TEXT("eel"), TEXT("eel")))), TEXT("invalid_graph"));
	return true;
}

ESG_ACTION_TEST(FESGUniqueDeliveries, "UniqueDeliveries")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"beacon","revision":0,"definition":{
		"costs":[{"do":"rule_change","owner":"$issuer","key":"energy","amount":-1}],
		"root":{"id":"net","type":"sequence","tags":["repeatable"],"children":[{"id":"core","type":"action","params":{"do":"rule_enqueue","payload":{"sender":"$issuer","press":"$activation"}}}]},
		"modifiers":{"echo":{"priority":10,"applies":{"tag":"repeatable"},"ops":[{"key":"repeat_core","op":"wrap","target":{"id":"core"},"match":"exact",
			"node":{"id":"echo_repeat","type":"repeat","params":{"times":{"base":1,"per_stack":1}},"children":["$wrapped"]}}]}}}})"));
	Play.Do(TEXT(R"({"do":"rule_fact","key":"energy","value":9})"));
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"mast","revision":0,"grants":{"echo":1}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"beacon","activation":"one","immediate":true})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"beacon","activation":"two","immediate":true})"));
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"mast","revision":1,"grants":{"echo":2}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"beacon","activation":"three","immediate":true})"));
	const auto* Rules = Obj(*Play.State, TEXT("rules"));
	const auto* Outbox = Rules ? Obj(*Rules, TEXT("outbox")) : nullptr;
	if (!TestNotNull(TEXT("Outbox"), Outbox)) return false;
	TestEqual(TEXT("Two, two and three deliveries with keys of their own"), Outbox->Values.Num(), 7);
	int32 Named = 0;
	for (const auto& Pair : Outbox->Values)
		if (const auto* Payload = Obj(*Pair.Value->AsObject(), TEXT("payload"))) Named += Str(*Payload, TEXT("sender")) == TEXT("alice") && Str(*Payload, TEXT("press")) != TEXT("$activation");
	TestEqual(TEXT("Names inside a payload are filled in"), Named, 7);
	Play.Is(TEXT("energy"), 6);
	return true;
}

ESG_ACTION_TEST(FESGEntryInputs, "EntryInputs")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"open_bag","revision":0,"definition":{
		"inputs":{"bag":{"type":"id"},"count":{"type":"integer","min":1,"max":5,"default":1},"luck":{"type":"number","host":true,"default":1}},
		"root":{"id":"open","type":"repeat","params":{"times":{"input":"count","max":5}},"children":[
			{"id":"take","type":"action","inputs":{"key":{"type":"id"}},"params":{"do":"rule_change","key":"$input:bag","amount":{"input":"luck","times":2,"round":"floor"}}}]}}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"open_bag","activation":"a","immediate":true,"with":{"bag":"red_bag","count":3}})"));
	Play.Is(TEXT("red_bag"), 6);
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"open_bag","activation":"b","immediate":true})"), TEXT("missing_input"));
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"open_bag","activation":"b","immediate":true,"with":{"bag":"red_bag","count":6}})"), TEXT("invalid_input"));
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"open_bag","activation":"b","immediate":true,"with":{"bag":"red_bag","size":2}})"), TEXT("unknown_input"));
	Play.bGuest = true;
	Play.Refused(TEXT(R"({"do":"dynamic_start","action":"open_bag","activation":"b","with":{"bag":"red_bag","luck":9}})"), TEXT("access_denied"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"open_bag","activation":"b","with":{"bag":"blue_bag"}})"));
	Play.bGuest = false;
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"b","ordinal":1})"));
	Play.Is(TEXT("blue_bag"), 2);
	return true;
}

ESG_ACTION_TEST(FESGCountersSurviveWraps, "CountersSurviveWraps")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"farm","revision":0,"definition":{
		"root":{"id":"third","type":"periodic","params":{"frequency":3},"children":[{"id":"rare","type":"action","params":{"do":"rule_change","key":"rare","amount":1}},{"id":"plain","type":"action","params":{"do":"rule_change","key":"plain","amount":1}}]},
		"modifiers":{"hat":{"ops":[{"op":"wrap","target":{"id":"third"},"node":{"id":"show","type":"sequence","children":[{"id":"bow","type":"signal","event":"bowed"},{"id":"inner","type":"sequence","children":["$wrapped"]}]}}]}}}})"));
	for (const TCHAR* Key : {TEXT("a"), TEXT("b")}) Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_start","action":"farm","activation":"%s","immediate":true})"), Key));
	// The hat goes around the counter, two steps deep. It is still the same counter.
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"head","revision":0,"grants":{"hat":1}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"farm","activation":"c","immediate":true})"));
	Play.Is(TEXT("rare"), 1);
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"head","revision":1,"grants":{}})"));
	for (const TCHAR* Key : {TEXT("d"), TEXT("e"), TEXT("f")}) Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_start","action":"farm","activation":"%s","immediate":true})"), Key));
	Play.Is(TEXT("rare"), 2);
	Play.Is(TEXT("plain"), 4);
	return true;
}

ESG_ACTION_TEST(FESGNumbersAndClamps, "NumbersAndClamps")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"gear","revision":0,"grants":{"rich":1,"fast":3}})"));
	const TCHAR* Preview = TEXT(R"({"do":"dynamic_preview","action":"probe","definition":{
		"stats":{"speed":{"value":100,"unit":"cm","min":10,"max":130,"round":"floor"},"power":2.5},"units":{"cm":{"metre":0.01}},
		"root":{"id":"pay","type":"action","inputs":{"amount":{"type":"number","unit":"metre"}},"params":{"do":"rule_emit","event":"paid","amount":{"stat":"speed"},"extra":{"level":{"scale":4}},"power":{"stat":"power","times":2}}},
		"modifiers":{"rich":{"ops":[{"op":"stat","target":{"id":"pay"},"field":"extra.level.scale","mode":"multiply","value":3000000000}]},
			"fast":{"ops":[{"op":"stat","stat":"speed","value":17.4}]}}}})");
	if (!Play.Do(Preview)) return false;
	const auto* Params = Obj(*Obj(*Play.Out, TEXT("root")), TEXT("params"));
	TestEqual(TEXT("A global value at its limit, in the unit of the port"), Num(*Params, TEXT("amount")), 1.3);
	TestEqual(TEXT("A number beyond 32 bits"), Num(*Obj(*Obj(*Params, TEXT("extra")), TEXT("level")), TEXT("scale")), 12000000000.);
	TestEqual(TEXT("A reference with a factor"), Num(*Params, TEXT("power")), 5.);
	bool bClamped = false;
	for (const auto& V : Arr(*Play.Out, TEXT("folds"))) bClamped |= Str(*V->AsObject(), TEXT("field")) == TEXT("speed") && Num(*V->AsObject(), TEXT("before")) == 100;
	TestTrue(TEXT("The change of a number is on record"), bClamped);
	Play.Refused(TEXT(R"({"do":"dynamic_preview","action":"probe","definition":{"stats":{"speed":{"value":1,"unit":"cm"}},
		"root":{"id":"pay","type":"action","inputs":{"amount":{"type":"number","unit":"seconds"}},"params":{"do":"rule_change","key":"gold","amount":{"stat":"speed"}}}}})"), TEXT("unit_mismatch"));
	Play.Refused(TEXT(R"({"do":"dynamic_preview","action":"probe","definition":{"stats":{"speed":1},
		"root":{"id":"pay","type":"action","params":{"do":"rule_change","key":"gold","amount":{"stat":"spede"}}}}})"), TEXT("unknown_stat"));
	return true;
}

ESG_ACTION_TEST(FESGObjectsAndNames, "ObjectInputsAndNamedActions")
{
	FPlay Play(*this);
	// An object with a field called value is an ordinary object.
	const TCHAR* Box = TEXT(R"({"do":"dynamic_preview","action":"probe","definition":{"templates":{"send":{"type":"action","inputs":{"box":{"type":"object"},"kilos":{"type":"integer","unit":"kg"}},
		"params":{"do":"rule_emit","event":"sent","box":{},"kilos":1}}},"root":{"id":"one","use":"send","with":{"box":{"value":5,"tint":1},"kilos":{"value":3,"unit":"kg"}}}}})");
	if (!Play.Do(Box)) return false;
	const auto* Params = Obj(*Obj(*Play.Out, TEXT("root")), TEXT("params"));
	TestTrue(TEXT("Kept whole"), Obj(*Params, TEXT("box")) && Int(*Obj(*Params, TEXT("box")), TEXT("value")) == 5 && Int(*Params, TEXT("kilos")) == 3);
	Play.Refused(FString(Box).Replace(TEXT("\"unit\":\"kg\"}}}"), TEXT("\"unit\":\"lb\"}}}")), TEXT("unit_mismatch"));
	// An action that the project defined in data is a step and a price like any other.
	Play.Do(TEXT(R"({"do":"rule_define","name":"custom_coins","version":1,"params":{"units":"int"},"actions":[{"do":"rule_change","key":"coins","amount":"$units"}]})"));
	Play.Do(TEXT(R"({"do":"rule_fact","key":"coins","value":5})"));
	const TCHAR* Trade = TEXT(R"({"do":"dynamic_define","action":"trade","revision":0,"definition":{"costs":[{"do":"custom_coins","version":%d,"units":-3}],
		"root":{"id":"sell","type":"action","params":{"do":"custom_coins","version":1,"units":7}}}})");
	Play.Refused(FString(Trade).Replace(TEXT("%d"), TEXT("2")), TEXT("invalid_steps"));
	Play.Do(FString(Trade).Replace(TEXT("%d"), TEXT("1")));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"trade","activation":"a","immediate":true})"));
	Play.Is(TEXT("coins"), 9);
	return true;
}

ESG_ACTION_TEST(FESGPreviewWritesNothing, "PreviewWritesNothing")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"mine","revision":0,"definition":{"root":{"id":"swing","type":"action","params":{"do":"rule_change","key":"ore","amount":2}}}})"));
	const FString Before = Json(*Play.State);
	Play.Do(TEXT(R"({"do":"dynamic_preview","action":"mine"})"));
	Play.Do(TEXT(R"({"do":"dynamic_quote","action":"mine"})"));
	TestTrue(TEXT("Accepted"), Bool(*Play.Out, TEXT("value")));
	Play.Do(TEXT(R"({"do":"dynamic_view"})"));
	Play.Do(TEXT(R"({"do":"dynamic_growth","action":"mine","source":"hat","revision":0,"grants":{"luck":1}})"));
	Play.Do(TEXT(R"({"do":"dynamic_scope_info","action":"mine"})"));
	Play.Do(TEXT(R"({"do":"dynamic_build_info","action":"mine"})"));
	Play.Do(TEXT(R"({"do":"dynamic_pending"})"));
	Play.Do(TEXT(R"({"do":"dynamic_cues"})"));
	Play.Do(TEXT(R"({"do":"dynamic_check"})"));
	const auto* Now = Obj(*Play.State, TEXT("dynamic_actions"));
	TestTrue(TEXT("Questions leave no trace"), Now && Json(*Now) == Json(*Obj(*Parse(Before), TEXT("dynamic_actions"))));
	return true;
}

ESG_ACTION_TEST(FESGBrokenModifiers, "BrokenModifiersAreRefused")
{
	FPlay Play(*this);
	auto Publish = [&](const TCHAR* Extra, const TCHAR* Op) { return FString::Printf(TEXT(R"({"do":"dynamic_define","action":"mine","revision":0,"definition":{%s"root":{"id":"swing","type":"action","params":{"do":"rule_change","key":"ore","amount":2}},
		"modifiers":{"bad":{"ops":[%s]}}}})"), Extra, Op); };
	struct FCase { const TCHAR* Op; const TCHAR* Reason; };
	const FCase Cases[] = {
		{TEXT(R"({"op":"explode","target":{"id":"swing"}})"), TEXT("invalid_edit")},
		{TEXT(R"({"op":"stat","target":{"name":"swing"},"value":1})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing"},"value":1,"match":"some"})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing"},"value":1,"match":null})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing"},"value":1,"mode":3})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing","occurrence":4},"value":1})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing"},"value":{"base":"2"}})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing"},"field":"amuont","value":1})"), TEXT("invalid_stat")},
		{TEXT(R"({"op":"stat","target":{"id":"swing"},"vlaue":1,"value":1})"), TEXT("unknown_field_vlaue")},
		{TEXT(R"({"op":"rule","event":"hit","node":{"id":"x","type":"action","params":{"do":"rule_change","key":"a","amount":1}}})"), TEXT("invalid_reaction")},
		{TEXT(R"({"op":"rule","key":"k","event":"hit","occurrence":5,"node":{"id":"x","type":"action","params":{"do":"rule_change","key":"a","amount":1}}})"), TEXT("invalid_reaction")},
		{TEXT(R"({"op":"child","target":{"id":"swing"},"node":{"id":"x","type":"repeat","params":{"times":{"base":null}},"children":[]}})"), TEXT("invalid_edit")},
		{TEXT(R"({"op":"weight","target":{"id":"swing"},"entry":"eel","value":2})"), TEXT("invalid_edit")}};
	for (const auto& Case : Cases) Play.Refused(Publish(TEXT(""), Case.Op), Case.Reason);
	// A price with a spelling mistake would make the action free.
	Play.Refused(Publish(TEXT(R"("cost":[{"do":"rule_change","key":"energy","amount":-1}],)"), TEXT(R"({"op":"stat","target":{"id":"swing"},"value":1})")), TEXT("unknown_field_cost"));
	// The list of all mistakes names their places.
	Play.Do(TEXT(R"({"do":"dynamic_check","action":"mine","definition":{"root":{"id":"swing","type":"action","params":{"do":"rule_change","key":"ore","amount":2}},"modifiers":{
		"one":{"ops":[{"op":"stat","target":{"id":"swing"},"field":"amuont","value":1}]},"two":{"ops":[{"op":"wrap","key":"w","target":{"id":"swing"},"node":{"id":"r","type":"repeat","params":{"times":2},"children":[]}}]}}}})"));
	TestFalse(TEXT("Not valid"), Bool(*Play.Out, TEXT("value"), true));
	const auto& Problems = Arr(*Play.Out, TEXT("problems"));
	if (!TestEqual(TEXT("Both modifiers are named"), Problems.Num(), 2)) return false;
	TestEqual(TEXT("Modifier"), Str(*Problems[0]->AsObject(), TEXT("modifier")), FString(TEXT("one")));
	TestEqual(TEXT("Place"), Str(*Problems[0]->AsObject(), TEXT("path")), FString(TEXT("root|swing")));
	// An edit may wait for a step that another upgrade brings.
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"mine","revision":0,"definition":{"root":{"id":"swing","type":"action","params":{"do":"rule_change","key":"ore","amount":2}},"modifiers":{
		"drone":{"ops":[{"op":"child","target":{"id":"swing"},"node":{"id":"drone","type":"action","params":{"do":"rule_change","key":"ore","amount":1}}}]},
		"swarm":{"ops":[{"op":"stat","match":"exact","target":{"id":"drone"},"value":4}]}}}})"));
	// Too many searches are their own reason.
	FString Children, Mods, Grants;
	for (int32 I = 0; I < 180; ++I) Children += (I ? TEXT(",") : TEXT("")) + AddOf(*FString::Printf(TEXT("n%d"), I), TEXT("ore"));
	for (int32 I = 0; I < 60; ++I)
	{
		Mods += FString::Printf(TEXT(R"(%s"m%d":{"applies":{"id":"n1"},"ops":[{"op":"stat","target":{"id":"n%d"},"value":1}]})"), I ? TEXT(",") : TEXT(""), I, I);
		Grants += FString::Printf(TEXT(R"(%s"m%d":1)"), I ? TEXT(",") : TEXT(""), I);
	}
	Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_set_source","source":"gear","revision":0,"grants":{%s}})"), *Grants));
	Play.Refused(FString::Printf(TEXT(R"({"do":"dynamic_preview","action":"big","definition":{"root":{"id":"all","type":"sequence","children":[%s]},"modifiers":{%s}}})"), *Children, *Mods), TEXT("compiler_budget"));
	return true;
}

ESG_ACTION_TEST(FESGReplacementKeeps, "ReplacementSaysWhatItKeeps")
{
	FPlay Play(*this);
	auto Definition = [](const TCHAR* Keep) { return FString::Printf(TEXT(R"({"root":{"id":"shot","type":"action","event":"hit","tags":["bullet"],"params":{"do":"rule_change","key":"dart","amount":3},"children":[
		{"id":"burn","type":"action","params":{"do":"rule_change","key":"burn","amount":1}}]},"modifiers":{
		"laser":{"ops":[{"op":"replace","target":{"id":"shot"},"inherit":["amount"]%s,"node":{"id":"laser","type":"action","params":{"do":"rule_change","key":"laser"}}}]},
		"echo":{"ops":[{"op":"rule","key":"again","event":"hit","node":{"id":"boom","type":"action","params":{"do":"rule_change","key":"boom","amount":1}}}]}}})"), Keep); };
	Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"gun","revision":0,"grants":{"laser":1,"echo":1}})"));
	Play.Do(PressOf(TEXT("bare"), Definition(TEXT(""))));
	Play.Is(TEXT("laser"), 3);
	Play.Is(TEXT("burn"), 0);
	Play.Is(TEXT("boom"), 0);
	Play.Do(PressOf(TEXT("kept"), Definition(TEXT(R"(,"keep":["children","event","tags"])"))));
	Play.Is(TEXT("burn"), 1);
	Play.Is(TEXT("boom"), 1);
	// What a replacement drops is part of the explanation, and so is a rule that nothing can wake any more.
	Play.Do(FString::Printf(TEXT(R"({"do":"dynamic_preview","action":"probe","definition":%s})"), *Definition(TEXT(""))));
	TSet<FString> Notes;
	for (const auto& V : Arr(*Play.Out, TEXT("notes"))) Notes.Add(Str(*V->AsObject(), TEXT("code")));
	TestTrue(TEXT("Both notes"), Notes.Contains(TEXT("replacement_drops")) && Notes.Contains(TEXT("no_source")));
	return true;
}

// A random graph as text, with or without its timers. Both have the same steps at the same addresses. Nothing in it
// depends on the order in which two members of a group finish, because a timer may change just that.
struct FRandomGraph
{
	FRandomStream Dice;
	bool bTimers = false;
	int32 Names = 0, Left = 0;

	FString Leaf()
	{
		const int32 Kind = Dice.RandRange(0, 9);
		const FString Name = FString::Printf(TEXT("n%d"), ++Names);
		const int32 Key = Dice.RandRange(0, 4), Amount = Dice.RandRange(1, 9), Time = Dice.RandRange(1, 90);
		if (Kind < 3) return bTimers ? FString::Printf(TEXT(R"({"id":"%s","type":"wait","params":{"ms":%d}})"), *Name, Time) : FString();
		if (Kind < 6) return FString::Printf(TEXT(R"({"id":"%s","type":"action","params":{"do":"rule_read","key":"unit","owner":"alice"},"outputs":{"total":{"type":"integer","field":"value","reduce":"sum","empty":0}}})"), *Name);
		return FString::Printf(TEXT(R"({"id":"%s","type":"action","event":"hit","params":{"do":"rule_change","key":"k%d","owner":"$target","amount":%d}})"), *Name, Key, Amount);
	}
	FString Children(int32 Depth, int32 Least)
	{
		TArray<FString> Parts;
		const int32 Count = Dice.RandRange(Least, Least + 2);
		for (int32 I = 0; I < Count; ++I) if (const FString Child = Node(Depth + 1); !Child.IsEmpty()) Parts.Add(Child);
		// A container needs something to do in both variants.
		Parts.Add(FString::Printf(TEXT(R"({"id":"n%d","type":"action","params":{"do":"rule_change","key":"steps","owner":"$target","amount":1}})"), ++Names));
		return FString::Join(Parts, TEXT(","));
	}
	FString Node(int32 Depth)
	{
		if (Depth > 4 || --Left < 0) return Leaf();
		const FString Name = FString::Printf(TEXT("n%d"), ++Names);
		auto Wrap = [&](const TCHAR* Type, const TCHAR* Params, const FString& Inner) { return FString::Printf(TEXT(R"({"id":"%s","type":"%s"%s,"children":[%s]})"), *Name, Type, Params, *Inner); };
		auto Entry = [&] { return FString::Printf(TEXT(R"({"id":"n%d","type":"sequence","children":[%s]})"), ++Names, *Children(Depth, 1)); };
		switch (Dice.RandRange(0, 8))
		{
		case 0: return Wrap(TEXT("sequence"), TEXT(""), Children(Depth, 2));
		case 1: return Wrap(TEXT("repeat"), TEXT(R"(,"params":{"times":2})"), Children(Depth, 1));
		case 2: return Wrap(TEXT("cycle"), TEXT(""), Entry() + TEXT(",") + Entry());
		case 3: return Wrap(TEXT("weighted"), TEXT(""), Entry() + TEXT(",") + Entry());
		case 4: return Wrap(TEXT("periodic"), TEXT(R"(,"params":{"frequency":2})"), Entry() + TEXT(",") + Entry());
		case 5: return Wrap(TEXT("group"), TEXT(""), Entry() + TEXT(",") + Entry());
		case 6: return Wrap(TEXT("each"), TEXT(R"(,"params":{"set":"$input:near","limit":2})"), Children(Depth, 1));
		case 7: return Wrap(TEXT("branch"), TEXT(R"(,"when":{"ask":"rule_read","key":"gate","at_least":1})"), Entry() + TEXT(",") + Entry());
		default: return Leaf();
		}
	}
	FString Definition()
	{
		Left = 7;
		return FString::Printf(TEXT(R"({"pulses":3,"interval":1000,"auto":true,"inputs":{"near":{"type":"array"}},"root":{"id":"all","type":"sequence","children":[
			{"id":"one","type":"action","params":{"do":"rule_read","key":"unit"},"outputs":{"total":{"type":"integer","field":"value","reduce":"sum","empty":0}}},%s,
			{"id":"end","type":"action","params":{"do":"rule_change","key":"end","amount":"$read:total"}}]},
			"modifiers":{"echo":{"ops":[{"op":"rule","key":"again","event":"hit","chance":0.5,"node":{"id":"spark","type":"action","params":{"do":"rule_change","key":"sparks","owner":"$target","amount":1}}}]}}})"), *Children(0, 3));
	}
};

ESG_ACTION_TEST(FESGTimersChangeNothing, "TimersChangeNothing")
{
	int32 Stops = 0, Graphs = 0;
	for (int32 Seed = 1; Seed <= 60; ++Seed)
	{
		FString Facts[2];
		int32 Refused = 0;
		for (int32 Variant = 0; Variant < 2; ++Variant)
		{
			FRandomGraph Graph;
			Graph.Dice.Initialize(Seed * 7919);
			Graph.bTimers = Variant == 1;
			FPlay Play(*this);
			Play.Do(TEXT(R"({"do":"dynamic_set_source","source":"ring","revision":0,"grants":{"echo":1}})"));
			Play.Do(FString::Printf(TEXT(R"({"do":[{"do":"rule_fact","key":"unit","value":3},{"do":"rule_fact","key":"gate","value":%d}]})"), Seed % 2));
			const FString Start = FString::Printf(TEXT(R"({"do":"dynamic_start","action":"walk","activation":"w","seed":%d,"with":{"near":["cat","dan","eve"]},"definition":%s})"), Seed, *Graph.Definition());
			FESGRequest Request;
			Request.Issuer = TEXT("alice");
			Request.Scope = TEXT("test_world");
			Request.Request = TEXT("start");
			// A graph that needs more visits than a pulse has is refused before it is paid. Skip it in both variants.
			if (const auto Reply = Evaluate(Request, *Parse(Start), Play.State); !Reply.bAccepted)
			{
				if (Reply.Reason != TEXT("action_budget") && Reply.Reason != TEXT("invalid_graph")) AddError(FString::Printf(TEXT("Graph %d refused: %s %s"), Seed, *Reply.Reason, *Reply.Where));
				++Refused;
				continue;
			}
			int64 Next = 0;
			for (int32 Turn = 0; Next >= 0 && Turn < 4000; ++Turn)
			{
				Play.Restart();
				if (!Play.Do(TEXT(R"({"do":"dynamic_advance","limit":1})"), FMath::Max(Next, Play.Now))) return false;
				Next = Int(*Play.Out, TEXT("next"));
				Stops += Variant;
			}
			TestEqual(FString::Printf(TEXT("Graph %d ends"), Seed), Play.Count(TEXT("activations")), 0);
			Play.Do(TEXT(R"({"do":"dynamic_status","activation":"w"})"));
			if (Str(*Play.Out, TEXT("phase")) != TEXT("completed") || Int(*Play.Out, TEXT("settled")) != 3) ++Refused;
			Facts[Variant] = Json(*Obj(*Obj(*Play.State, TEXT("rules")), TEXT("facts")));
		}
		if (Refused) continue;
		++Graphs;
		TestEqual(FString::Printf(TEXT("Graph %d gives the same with and without its timers"), Seed), Facts[1], Facts[0]);
	}
	AddInfo(FString::Printf(TEXT("%d graphs, %d stops with a save round trip"), Graphs, Stops));
	return TestTrue(TEXT("Enough graphs to mean something"), Graphs >= 25);
}
#endif
