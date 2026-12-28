// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace ESG::Tests::GrantRecovery
{
	// Apply a known legacy-save defect only to the disposable SQL fixture.
	// An unexpected row count fails the test before any reconciliation runs.
	static bool ReopenWith(FSQLFixture& DB, const TArray<FString>& Statements)
	{
		FESQLCommand Change;
		for (const FString& Sql : Statements)
		{
			auto& Row = Change.Statements.AddDefaulted_GetRef();
			Row.Sql = Sql;
			Row.ExpectedChanges = 1;
		}
		auto Status = MakeShared<FESQLResult>();
		DB.Db->Write(MoveTemp(Change), [Status](FESQLResult Reply){ *Status = MoveTemp(Reply); });
		DB.Drain();
		return DB.Test.TestTrue(TEXT("Prepare recovery save ") + Status->Message, Status->IsSuccess()) && DB.Reopen();
	}

	static const TCHAR* Repair = TEXT(R"({"do":"item_reconcile_grants"})");
	static const TCHAR* Speed = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"speed"})");
	static const TCHAR* Find = TEXT(R"({"do":"effect_find","owner":"alice","effect":"light"})");
	static const TCHAR* Count = TEXT(R"({"do":"item_gives","stack":"lamp","owner":"alice"})");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemGrantRepairSQL, "UnrealExtendedSQLGameplay.Items.GrantRepairSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGItemGrantRepairSQL::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::GrantRecovery;
	if (!IsFeatureLoaded(TEXT("effects")) || !IsFeatureLoaded(TEXT("attributes")))
	{
		AddInfo(TEXT("GrantRepairSQL requires Effects and Attributes."));
		return true;
	}
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	if (!DB.Send(TEXT("init"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":10}}},
		{"do":"effect_define","effect":"light","lifetime":"endless","period_ms":1000,
			"stacking":{"by":"source"},"while_active":[{"attribute":"speed","amount":3}]},
		{"do":"item_define","item":"lantern","gives":[{"as":"glow","effect":"light","in":["carried"]}]},
		{"do":"item_container_add","container":"pack","owner":"alice","role":"carried"},
		{"do":"item_give","item":"lantern","to":"pack","stack":"lamp"}]})"),10).bAccepted) return false;

	const auto First = Parse(DB.Send(TEXT("initial"),Find,10).Output);
	TestTrue(TEXT("Original handle and alarm"),Str(*First,TEXT("handle"))==TEXT("effect_1") && Int(*First,TEXT("next"))==1010);
	TestEqual(TEXT("Initial speed"), Int(*Parse(DB.Send(TEXT("initial_power"),Speed,10).Output),TEXT("amount")), int64(13));

	const TCHAR* DropIndex = TEXT("DELETE FROM rule_record WHERE scope='test_world' AND module='items' AND family='grants' AND entity='lamp/glow/alice'");
	const TCHAR* DropContribution = TEXT("DELETE FROM attribute_source WHERE scope='test_world' AND owner='alice'");
	if (!ReopenWith(DB,{
		DropIndex, DropContribution,
		TEXT("UPDATE rule_record SET body=json_set(body,'$.v.effect','different') ")
		TEXT("WHERE scope='test_world' AND module='effects' AND family='live' AND entity='effect_1'")
	})) return false;
	DB.Send(TEXT("mismatch"),Repair,20,TEXT("grant_conflict"));
	TestEqual(TEXT("Failed repair did not publish a rebuilt index"),Int(*Parse(DB.Send(TEXT("invalid"),Count,20).Output),TEXT("count")),int64(0));
	if (!ReopenWith(DB,{
		TEXT("UPDATE rule_record SET body=json_set(body,'$.v.effect','light') ")
		TEXT("WHERE scope='test_world' AND module='effects' AND family='live' AND entity='effect_1' AND json_extract(body,'$.v.effect')='different'")
	})) return false;
	DB.Send(TEXT("restore"),Repair,30);
	TestEqual(TEXT("Rebuilt missing grant index"),Int(*Parse(DB.Send(TEXT("indexed"),Count,30).Output),TEXT("count")),int64(1));
	const auto Restored = Parse(DB.Send(TEXT("old_handle"),Find,30).Output);
	TestTrue(TEXT("Surviving grant retains its cadence"),Int(*Restored,TEXT("count"))==1 &&
		Str(*Restored,TEXT("handle"))==TEXT("effect_1") && Int(*Restored,TEXT("next"))==1010);
	TestEqual(TEXT("Restored reversible contribution"),Int(*Parse(DB.Send(TEXT("restored_power"),Speed,30).Output),TEXT("amount")),int64(13));

	// The live effect alone vanished. Its old attribute contribution and item index still exist.
	if (!ReopenWith(DB,{
		TEXT("DELETE FROM rule_record WHERE scope='test_world' AND module='effects' AND family='live' AND entity='effect_1'")
	})) return false;
	DB.Send(TEXT("missing"),Repair,40);
	const auto New = Parse(DB.Send(TEXT("new_handle"),Find,40).Output);
	TestTrue(TEXT("Only the lost application is recreated"),Int(*New,TEXT("count"))==1 &&
		Str(*New,TEXT("handle"))==TEXT("effect_2") && Int(*New,TEXT("next"))==1040);
	TestEqual(TEXT("Old contribution no longer stacks"),Int(*Parse(DB.Send(TEXT("one_bonus"),Speed,40).Output),TEXT("amount")),int64(13));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("again"),Repair,50);
	TestEqual(TEXT("Repeated repair keeps the replacement"),Str(*Parse(DB.Send(TEXT("same"),Find,50).Output),TEXT("handle")),FString(TEXT("effect_2")));

	// A container migration removed the carried role while leaving an unindexed live handle.
	if (!ReopenWith(DB,{
		DropIndex,
		TEXT("UPDATE rule_record SET body=json_set(body,'$.v.role','storage') ")
		TEXT("WHERE scope='test_world' AND module='items' AND family='containers' AND entity='pack'")
	})) return false;
	DB.Send(TEXT("orphan"),Repair,60);
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Orphan effect gone"),Int(*Parse(DB.Send(TEXT("withdrawn"),Find,60).Output),TEXT("count")),int64(0));
	TestEqual(TEXT("Orphan contribution gone"),Int(*Parse(DB.Send(TEXT("baseline"),Speed,60).Output),TEXT("amount")),int64(10));
	TestEqual(TEXT("No orphan index"),Int(*Parse(DB.Send(TEXT("empty"),Count,60).Output),TEXT("count")),int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemGrantRolesSQL, "UnrealExtendedSQLGameplay.Items.GrantRolesSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGItemGrantRolesSQL::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::GrantRecovery;
	if (!IsFeatureLoaded(TEXT("effects")) || !IsFeatureLoaded(TEXT("attributes")))
	{
		AddInfo(TEXT("GrantRolesSQL requires Effects and Attributes."));
		return true;
	}
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	if (!DB.Send(TEXT("init"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":10}}},
		{"do":"attribute_add","owner":"bob","attributes":{"speed":{"amount":20}}},
		{"do":"effect_define","effect":"light","lifetime":"endless","period_ms":1000,
			"stacking":{"by":"source"},"while_active":[{"attribute":"speed","amount":{"level":1},"per_copy":true}]},
		{"do":"item_define","item":"lantern","max_stack":5,"gives":[
			{"as":"torch","effect":"light","in":["held"],"level_from":"quality","copies_from":"count"},
			{"as":"beacon","effect":"light","in":["placed"],"level":5}]},
		{"do":"item_container_add","container":"pack","owner":"alice","role":"storage"},
		{"do":"item_container_add","container":"hand","owner":"alice","role":"held"},
		{"do":"item_container_add","container":"stand","owner":"bob","role":"placed"},
		{"do":"item_give","item":"lantern","to":"pack","stack":"lamp","quality":2,"count":2}]})"),10).bAccepted) return false;
	TestEqual(TEXT("Stored copy has no grant"),Int(*Parse(DB.Send(TEXT("stored"),Count,10).Output),TEXT("count")),int64(0));

	DB.Send(TEXT("equip"),TEXT(R"({"do":"item_move","stack":"lamp","from":"pack","to":"hand"})"),20);
	TestEqual(TEXT("Held pair grants four"),Int(*Parse(DB.Send(TEXT("held"),Speed,20).Output),TEXT("amount")),int64(14));
	const auto Inspect = Parse(DB.Send(TEXT("inspect"),TEXT(R"({"do":"item_inspect","stack":"lamp"})"),20).Output);
	const auto Upgrade = FString::Printf(TEXT(R"({"do":"item_change","stack":"lamp","revision":%lld,"quality":3})"),Int(*Inspect,TEXT("revision")));
	DB.Send(TEXT("upgrade"),*Upgrade,30);
	DB.Send(TEXT("consume"),TEXT(R"({"do":"item_take","from":"hand","stack":"lamp","count":1})"),40);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("resync"),Repair,50);
	const auto Held = Parse(DB.Send(TEXT("cadence"),Find,50).Output);
	TestTrue(TEXT("New level and quantity keep the first alarm"),Int(*Held,TEXT("count"))==1 &&
		Str(*Held,TEXT("handle"))==TEXT("effect_1") && Int(*Held,TEXT("next"))==1020);
	TestEqual(TEXT("One held copy at level three"),Int(*Parse(DB.Send(TEXT("boost"),Speed,50).Output),TEXT("amount")),int64(13));

	DB.Send(TEXT("place"),TEXT(R"({"do":"item_move","stack":"lamp","from":"hand","to":"stand"})"),60);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("placed"),Repair,70);
	TestEqual(TEXT("Prior owner loses held bonus"),Int(*Parse(DB.Send(TEXT("lost"),Speed,70).Output),TEXT("amount")),int64(10));
	TestEqual(TEXT("Held grant withdrawn"),Int(*Parse(DB.Send(TEXT("former"),Find,70).Output),TEXT("count")),int64(0));
	const TCHAR* BobSpeed = TEXT(R"({"do":"attribute_amount","owner":"bob","attribute":"speed"})");
	const TCHAR* Beacon = TEXT(R"({"do":"item_gives","owner":"bob","stack":"lamp","grant":"beacon"})");
	TestEqual(TEXT("One placed grant"),Int(*Parse(DB.Send(TEXT("one"),Beacon,70).Output),TEXT("count")),int64(1));
	TestEqual(TEXT("Placed grant belongs to new owner"),Int(*Parse(DB.Send(TEXT("bonus"),BobSpeed,70).Output),TEXT("amount")),int64(25));

	DB.Send(TEXT("store"),TEXT(R"({"do":"item_container_set","container":"stand","role":"storage"})"),80);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("last"),Repair,90);
	TestEqual(TEXT("Role loss alone withdraws the grant"),Int(*Parse(DB.Send(TEXT("stored_again"),Beacon,90).Output),TEXT("count")),int64(0));
	TestEqual(TEXT("No stale contribution"),Int(*Parse(DB.Send(TEXT("unplaced"),BobSpeed,90).Output),TEXT("amount")),int64(20));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGNamedEquipmentSQL, "UnrealExtendedSQLGameplay.Items.NamedEquipmentSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGNamedEquipmentSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	if (!DB.Send(TEXT("gear"),TEXT(R"({"do":[
		{"do":"item_define","item":"bow","tags":["weapon"],"also_fills":["off_hand"]},
		{"do":"item_define","item":"shield","tags":["shield"]},
		{"do":"item_container_add","container":"pack","owner":"alice"},
		{"do":"item_container_add","container":"gear","owner":"alice","role":"equipment",
		 "slot_names":[{"name":"off_hand","accepts":["weapon","shield"]},{"name":"main_hand","accepts":["weapon"]}]}
	]})")).bAccepted) return false;

	DB.Send(TEXT("duplicate"),TEXT(R"({"do":"item_container_set","container":"gear",
		"slot_names":[{"name":"main_hand"},{"name":"main_hand"}]})"),0,TEXT("invalid_slot"));
	DB.Send(TEXT("missing"),TEXT(R"({"do":"item_give","item":"shield","to":"gear","slot_name":"hat"})"),0,TEXT("invalid_slot"));
	DB.Send(TEXT("mixed"),TEXT(R"({"do":"item_give","item":"shield","to":"gear","slot_name":"off_hand","slot":0})"),0,TEXT("invalid_slot"));
	DB.Send(TEXT("wrong_tag"),TEXT(R"({"do":"item_give","item":"shield","to":"gear","slot_name":"main_hand"})"),0,TEXT("no_room"));
	DB.Send(TEXT("collapsed"),TEXT(R"({"do":"item_give","item":"bow","to":"gear","slot_name":"off_hand"})"),0,TEXT("no_room"));

	const auto Offhand=TEXT(R"({"do":"item_give","item":"shield","stack":"block","to":"gear","slot_name":"off_hand"})");
	const auto Inspect=TEXT(R"({"do":"item_inspect","stack":"weapon"})");
	DB.Send(TEXT("bow"),TEXT(R"({"do":"item_give","item":"bow","stack":"weapon","to":"gear","slot_name":"main_hand"})"));
	if (!DB.Reopen()) return false;
	const auto Bow=Parse(DB.Send(TEXT("inspect"),Inspect).Output);
	TestTrue(TEXT("Named anchor claims both hands"),Int(*Bow,TEXT("slot"),-1)==1 && Arr(*Bow,TEXT("cells")).Num()==2);
	DB.Send(TEXT("claimed"),Offhand,0,TEXT("no_room"));
	DB.Send(TEXT("stash"),TEXT(R"({"do":"item_move","stack":"weapon","from":"gear","to":"pack"})"));
	DB.Send(TEXT("defend"),Offhand);
	const auto Equip=TEXT(R"({"do":"item_move","stack":"weapon","from":"pack","to":"gear","slot_name":"main_hand"})");
	DB.Send(TEXT("occupied"),Equip,0,TEXT("no_room"));
	DB.Send(TEXT("typo"),TEXT(R"({"do":"item_move","stack":"weapon","from":"pack","to":"gear","slot_name":"head"})"),0,TEXT("invalid_slot"));
	TestEqual(TEXT("Failed move leaves bow in pack"),Str(*Parse(DB.Send(TEXT("still"),Inspect).Output),TEXT("container")),FString(TEXT("pack")));
	DB.Send(TEXT("swap"),TEXT(R"({"do":"item_move","moves":[
		{"stack":"weapon","from":"pack","to":"gear","slot_name":"main_hand"},
		{"stack":"block","from":"gear","to":"pack"}]})"));
	TestEqual(TEXT("Parallel move released the secondary slot"),Int(*Parse(DB.Send(TEXT("swapped"),Inspect).Output),TEXT("slot"),-1),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemGrantPolicySQL, "UnrealExtendedSQLGameplay.Items.GrantPolicySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGItemGrantPolicySQL::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::GrantRecovery;
	if (!IsFeatureLoaded(TEXT("effects")) || !IsFeatureLoaded(TEXT("attributes")))
	{
		AddInfo(TEXT("GrantPolicySQL requires Effects and Attributes."));
		return true;
	}
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const auto Declare=TEXT(R"({"do":"item_define","item":"ring","tags":["band"],"gives":[{"effect":"light","in":["equipment"]}]})");
	const auto Invalid=TEXT(R"({"do":"effect_define","effect":"light","lifetime":"endless","stacking":{"max":2}})");
	const auto Valid=TEXT(R"({"do":"effect_define","effect":"light","lifetime":"endless","stacking":{"max":2,"numbers":"each"},
		"while_active":[{"attribute":"speed","amount":10}],"shows":[{"cue":"appear","on":"applied"}]})");
	DB.Send(TEXT("unresolved"),Declare,0,TEXT("unknown_effect"));
	DB.Send(TEXT("bad"),Invalid);
	DB.Send(TEXT("shared"),Declare,0,TEXT("incompatible_grant"));
	DB.Send(TEXT("timed"),TEXT(R"({"do":"effect_define","effect":"light","duration_ms":10,"stacking":{"by":"source"}})"));
	DB.Send(TEXT("expires"),Declare,0,TEXT("incompatible_grant"));
	DB.Send(TEXT("correct"),Valid);
	if (!DB.Send(TEXT("define"),Declare).bAccepted) return false;
	DB.Send(TEXT("replace"),Invalid,0,TEXT("incompatible_grant"));
	const auto Check=TEXT(R"({"do":"effect_check","effects":[{"effect_id":"light","lifetime":"endless","stacking":{"max":2}}]})");
	const auto Preview=Parse(DB.Send(TEXT("check"),Check).Output);
	const auto& Errors=Arr(*Preview,TEXT("problems"));
	TestTrue(TEXT("Batch reports the offending row"),!Bool(*Preview,TEXT("value"),true) && Errors.Num()==1 &&
		Str(*Errors[0]->AsObject(),TEXT("field"))==TEXT("effects/0/stacking") &&
		Str(*Errors[0]->AsObject(),TEXT("reason"))==TEXT("incompatible_grant"));
	DB.Send(TEXT("compile"),*FString(Check).Replace(TEXT("effect_check"),TEXT("effect_compile")),0,TEXT("invalid_catalog"));
	if (!DB.Send(TEXT("install"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":100}}},
		{"do":"item_container_add","owner":"alice","container":"pack","role":"storage"},
		{"do":"item_container_add","owner":"alice","container":"jewelry","role":"equipment","slot_names":[
		 {"name":"left","accepts":["band"]},{"name":"right","accepts":["band"]},{"name":"spare","accepts":["band"]}]},
		{"do":"item_give","to":"jewelry","stack":"alpha","item":"ring","slot_name":"right"},
		{"do":"item_give","to":"jewelry","stack":"beta","item":"ring","slot_name":"left"}
	]})")).bAccepted) return false;
	const auto List=TEXT(R"({"do":"item_gives","owner":"alice","effect":"light"})");
	const auto Projection=DB.Send(TEXT("list"),List);
	const auto View=Parse(Projection.Output);
	const auto& Grants=Arr(*View,TEXT("grants"));
	if (!TestEqual(TEXT("One grant per worn source"),Grants.Num(),2)) return false;
	TestTrue(TEXT("Sorted source and grant keys"),Str(*Grants[0]->AsObject(),TEXT("source"))==TEXT("alpha") &&
		Str(*Grants[1]->AsObject(),TEXT("source"))==TEXT("beta") && Str(*Grants[1]->AsObject(),TEXT("grant"))==TEXT("light"));
	for (int32 I=0; I<4; ++I)
	{
		if (!DB.Reopen()) return false;
		DB.Send(*FString::Printf(TEXT("repair_%d"),I),Repair);
		TestEqual(TEXT("Stable grant list"),DB.Send(*FString::Printf(TEXT("list_%d"),I),List).Output,Projection.Output);
		TestEqual(TEXT("Two rings never become five"),Int(*Parse(DB.Send(*FString::Printf(TEXT("speed_%d"),I),Speed).Output),TEXT("amount")),int64(120));
	}
	TestEqual(TEXT("Only the two original applications emitted cues"),
		Int(*Parse(DB.Send(TEXT("appearances"),TEXT(R"({"do":"rule_count","event":"effect_cue"})")).Output),TEXT("count")),int64(2));
	DB.Send(TEXT("overflow"),TEXT(R"({"do":"item_give","to":"jewelry","stack":"gamma","item":"ring","slot_name":"spare"})"),0,TEXT("stack_full"));
	TestEqual(TEXT("A full group cannot alias a handle"),DB.Send(TEXT("unchanged"),List).Output,Projection.Output);
	DB.Send(TEXT("prepare"),TEXT(R"({"do":"item_give","to":"pack","stack":"gamma","item":"ring"})"));
	DB.Send(TEXT("exchange"),TEXT(R"({"do":"item_move","moves":[
		{"stack":"gamma","from":"pack","to":"jewelry","slot_name":"left"},
		{"stack":"beta","from":"jewelry","to":"pack"}]})"));
	const auto Replaced=Parse(DB.Send(TEXT("replacement"),List).Output);
	TestTrue(TEXT("Exchange frees capacity before admitting the replacement"),Arr(*Replaced,TEXT("grants")).Num()==2 &&
		Str(*Arr(*Replaced,TEXT("grants"))[1]->AsObject(),TEXT("source"))==TEXT("gamma"));
	DB.Send(TEXT("swap_back"),TEXT(R"({"do":"item_move","moves":[
		{"stack":"gamma","from":"jewelry","to":"pack"},
		{"stack":"beta","from":"pack","to":"jewelry","slot_name":"left"}]})"));
	TestEqual(TEXT("Restored pair"),DB.Send(TEXT("restored_pair"),List).Output,Projection.Output);
	const auto Unequip=TEXT(R"({"do":"item_move","stack":"alpha","from":"jewelry","to":"pack"})");
	const auto Bonus=[&](const TCHAR* Key) { return Int(*Parse(DB.Send(Key,Speed).Output),TEXT("amount")); };
	const auto Problems=[&](const TCHAR* Key) { return Arr(*Parse(DB.Send(Key,Repair).Output),TEXT("problems")); };
	// Simulate a save whose catalog predates the publication rule.
	const TArray<FString> OldCatalog={TEXT("UPDATE rule_record SET body=json_remove(body,'$.v.stacking.numbers') ")
		TEXT("WHERE module='effects' AND scope='test_world' AND family='catalog' AND entity='light'")};
	if (!ReopenWith(DB,OldCatalog)) return false;
	DB.Send(TEXT("legacy"),Unequip,0,TEXT("incompatible_grant"));
	TestEqual(TEXT("Rejected transfer leaves both bonuses"),Bonus(TEXT("both")),int64(120));
	// The definition that the project publishes now decides, also for rings that were put on before.
	DB.Send(TEXT("restore"),Valid);
	DB.Send(TEXT("unequip"),Unequip);
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Removing one leaves the other"),Bonus(TEXT("after")),int64(110));
	const auto Last=Parse(DB.Send(TEXT("one"),List).Output);
	TestTrue(TEXT("The surviving ring kept its source"),Arr(*Last,TEXT("grants")).Num()==1 &&
		Str(*Arr(*Last,TEXT("grants"))[0]->AsObject(),TEXT("source"))==TEXT("beta"));

	// A row of a former release carries its own definition. This one let two items share an effect.
	if (!ReopenWith(DB,{TEXT("UPDATE rule_record SET body=json_set(body,'$.v.program',json('{\"effect\":\"light\",\"lifetime\":\"endless\",\"stacking\":{\"max\":2},\"while_active\":[{\"attribute\":\"speed\",\"amount\":10}]}')) ")
		TEXT("WHERE module='effects' AND scope='test_world' AND family='live' AND json_extract(body,'$.v.source')='beta'")})) return false;
	const auto TakeOff=TEXT(R"({"do":"item_move","stack":"beta","from":"jewelry","to":"pack"})");
	DB.Send(TEXT("stuck"),TakeOff,0,TEXT("incompatible_grant"));
	TestTrue(TEXT("The repair brings it to the present definition"),Problems(TEXT("follow")).IsEmpty());
	TestEqual(TEXT("Without a gap"),Bonus(TEXT("followed")),int64(110));
	DB.Send(TEXT("off"),TakeOff);
	TestEqual(TEXT("Now it comes off"),Bonus(TEXT("bare")),int64(100));
	DB.Send(TEXT("on"),TEXT(R"({"do":"item_move","stack":"beta","from":"pack","to":"jewelry","slot_name":"left"})"));

	// Without a fit definition the stack is named. It neither changes nor stops the others.
	if (!ReopenWith(DB,OldCatalog)) return false;
	const auto Damaged=Problems(TEXT("bad_catalog"));
	TestTrue(TEXT("The damaged grant is reported"),Damaged.Num()==1 && Str(*Damaged[0]->AsObject(),TEXT("stack"))==TEXT("beta") &&
		Str(*Damaged[0]->AsObject(),TEXT("reason"))==TEXT("incompatible_grant"));
	TestEqual(TEXT("And still gives its bonus"),Bonus(TEXT("damaged")),int64(110));
	DB.Send(TEXT("restore_again"),Valid);
	TestTrue(TEXT("It recovers with its definition"),Problems(TEXT("recovered")).IsEmpty());
	FESGRequest Viewer;
	Viewer.Scope=TEXT("test_world");
	Viewer.Issuer=TEXT("alice");
	Viewer.Request=TEXT("self_grants");
	Viewer.Resolve=[](const FJsonObject& Input,const FJsonObject&){return Clone(Input);};
	Viewer.Input=List;
	const auto Self=Parse(DB.Run(Viewer).Output);
	TestTrue(TEXT("Guest sees only the count"),Int(*Self,TEXT("count"))==1 && !Self->HasField(TEXT("grants")));
	Viewer.Issuer=TEXT("bob");
	TestEqual(TEXT("Other holder is private"),DB.Run(Viewer).Reason,FString(TEXT("access_denied")));
	return true;
}
#endif
