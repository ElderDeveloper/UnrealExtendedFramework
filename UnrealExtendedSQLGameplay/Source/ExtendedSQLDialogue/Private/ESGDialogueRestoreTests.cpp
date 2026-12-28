// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueStackMigrationTest, "UnrealExtendedSQLGameplay.Dialogue.StackMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueStackMigrationTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const auto Open = DB.Send(TEXT("open"), TEXT(R"({"do":"dialogue_start","session":"trip","membership":"a",
		"provider":"generator","provider_version":2,"after_load":"continue","texts":{"fare":{"en":"Fare {price}"}},
		"nodes":{
			"start":{"type":"start","next":"grant"},
			"grant":{"type":"step","actions":[{"do":"rule_change","key":"permits","amount":1}],"next":"outer"},
			"outer":{"type":"call","entry":"inner","returns":{"fee":"integer"},"next":"sold"},
			"inner":{"type":"call","entry":"roll","args":{"coins":5},"returns":{"cost":"integer"},"next":"back"},
			"roll":{"type":"roll","inputs":{"coins":"integer"},"yes":"review","no":"review"},
			"review":{"type":"line","speaker":"agent","memory":"message","text":"fare","timeout":100,"words":{"price":{"local":"coins"}},"next":"return"},
			"return":{"type":"end","values":{"cost":{"local":"coins"}}},
			"back":{"type":"end","values":{"fee":{"local":"cost"}}},
			"sold":{"type":"step","actions":[{"do":"rule_change","key":"total","amount":{"local":"fee"}}],"next":"finish"},
			"finish":{"type":"end","outcome":"crossed"}
		}})"));
	TestEqual(TEXT("Nested wait"), Int(*Parse(Open.Output), TEXT("step")), int64(6));
	DB.Send(TEXT("heard"), TEXT(R"({"do":"dialogue_deliver","session":"trip","membership":"a","step":6})"));
	if (!DB.Reopen()) return false;
	const auto Suspend = DB.Send(TEXT("missing"), TEXT(R"({"do":"dialogue_restore","session":"trip","step":6,"offer":1,"service_revision":0})"), 5);
	TestEqual(TEXT("Missing provider suspends"), Str(*Parse(Suspend.Output), TEXT("phase")), FString(TEXT("suspended")));
	const TCHAR* View = TEXT(R"({"do":"dialogue_view","session":"trip","membership":"a"})");
	TestFalse(TEXT("Nothing playable"), Parse(DB.Send(TEXT("held"), View, 5).Output)->HasField(TEXT("text")));
	DB.Send(TEXT("held_continue"), TEXT(R"({"do":"dialogue_continue","session":"trip","membership":"a","step":6,"offer":1})"), 5, TEXT("dialogue_suspended"));
	auto Patch = Parse(TEXT(R"({"do":"dialogue_restore","session":"trip","step":6,"offer":1,"service_revision":0,
		"provider":"generator","provider_version":2,"graph_version":2,
		"node_map":{"review":"notice","back":"middle","sold":"middle","roll":"check"},
		"text_map":{"fare":"price"},"speaker_map":{"agent":"pilot"},"memory_map":{"message":"intro"}})"));
	DB.Send(TEXT("collision"), *Json(*Patch), 6, TEXT("invalid_migration"));
	if (!DB.Reopen()) return false;
	Ensure(*Patch, TEXT("node_map")).SetStringField(TEXT("sold"), TEXT("charge"));
	const auto Resume = DB.Send(TEXT("resume"), *Json(*Patch), 7);
	TestTrue(TEXT("No recast, no replay"), Resume.Events.IsEmpty());
	const auto Prompt = Parse(DB.Send(TEXT("view"), View, 7).Output);
	TestEqual(TEXT("New text key"), Str(*Prompt, TEXT("text")), FString(TEXT("price")));
	TestEqual(TEXT("Remapped speaker"), Str(*Prompt, TEXT("speaker")), FString(TEXT("pilot")));
	TestEqual(TEXT("Original words"), Str(*Prompt, TEXT("localized")), FString(TEXT("Fare 5")));
	TestEqual(TEXT("Original deadline"), Int(*Prompt, TEXT("ends_at")), int64(100));
	const auto Archive = DB.Send(TEXT("replay"), TEXT(R"({"do":"dialogue_replay","session":"trip","membership":"a","step":6})"), 7);
	TestEqual(TEXT("Replay migrated"), Str(*Parse(Archive.Output), TEXT("text")), FString(TEXT("price")));
	const auto Memory = DB.Send(TEXT("memory"), TEXT(R"({"do":"dialogue_times","key":"intro"})"), 7);
	TestEqual(TEXT("Hearing retained"), Int(*Parse(Memory.Output), TEXT("count")), int64(1));
	const auto Visits = DB.Send(TEXT("visits"), TEXT(R"({"do":"dialogue_visited","session":"trip","node":"notice"})"), 7);
	TestEqual(TEXT("One visit"), Int(*Parse(Visits.Output), TEXT("count")), int64(1));
	if (!DB.Reopen()) return false;
	const auto End = DB.Send(TEXT("return"), TEXT(R"({"do":"dialogue_continue","session":"trip","membership":"a","step":6,"offer":2})"), 10);
	TestEqual(TEXT("Both continuations"), Str(*Parse(End.Output), TEXT("outcome")), FString(TEXT("crossed")));
	TestEqual(TEXT("Correct returned value"), Int(*Parse(DB.Send(TEXT("total"), TEXT(R"({"do":"rule_read","key":"total"})"), 10).Output), TEXT("value")), int64(5));
	TestEqual(TEXT("No repeated payment"), Int(*Parse(DB.Send(TEXT("paid"), TEXT(R"({"do":"rule_read","key":"permits"})"), 10).Output), TEXT("value")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueReconcileOnLoadTest, "UnrealExtendedSQLGameplay.Dialogue.ReconcileOnLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueReconcileOnLoadTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"dialogue_start","session":"trade","membership":"a","after_load":"end",
		"nodes":{"start":{"type":"start","next":"sale"},"sale":{"type":"step","service":"stall","operation":"ticket","external":true,"next":"leave"},
		"leave":{"type":"end","complete":true}}})"));
	DB.Send(TEXT("send"), TEXT(R"({"do":"dialogue_dispatch","session":"trade","step":2,"offer":0,"service_revision":1,
		"service":"stall","operation":"ticket","dispatch":"pending"})"));
	if (!DB.Reopen()) return false;
	const TCHAR* Restore = TEXT(R"({"do":"dialogue_restore","session":"trade","step":2,"offer":0,"service_revision":1})");
	const auto Pending = DB.Send(TEXT("restore"), Restore);
	TestTrue(TEXT("Must reconcile before ending"), Bool(*Parse(Pending.Output), TEXT("reconcile")) && Pending.Events.IsEmpty());
	const TCHAR* Finish = TEXT(R"({"do":"dialogue_resume","session":"trade","step":2,"offer":0,"service_revision":1,
		"service":"stall","operation":"ticket","dispatch":"pending","receipt":"paid"})");
	const auto Reply = DB.Send(TEXT("finish"), Finish);
	TestEqual(TEXT("Close membership once"), Reply.Events.Num(), 1);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Replayed close"), DB.Send(TEXT("finish"), Finish).bReplay);
	DB.Send(TEXT("again"), Restore, 0, TEXT("session_closed"));
	const auto Closed = Parse(DB.Send(TEXT("view"), TEXT(R"({"do":"dialogue_view","session":"trade"})")).Output);
	TestEqual(TEXT("Settled receipt"), Str(*Closed, TEXT("receipt")), FString(TEXT("paid")));
	TestEqual(TEXT("No success branch"), Str(*Closed, TEXT("outcome")), FString(TEXT("after_load")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueReconnectVoteTest, "UnrealExtendedSQLGameplay.Dialogue.ReconnectVote",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueReconnectVoteTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"dialogue_start","session":"group","membership":"a","members":[{"player":"bo","membership":"b"}],
		"nodes":{"start":{"type":"start","next":"choice"},"choice":{"type":"line","decides":"vote","options":["yes","no"]},
		"yes":{"type":"option","button":"agree","next":"end"},"no":{"type":"option","button":"decline","next":"end"},
		"end":{"type":"end"}}})"));
	DB.Send(TEXT("vote"), TEXT(R"({"do":"dialogue_choose","session":"group","membership":"b","step":2,"offer":1,"edge":"yes"})"), 0, TEXT(""), TEXT("bo"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("load"), TEXT(R"({"do":"dialogue_restore","session":"group","step":2,"offer":1,"service_revision":0,
		"graph_version":2,"node_map":{"yes":"accept"}})"));
	const TCHAR* Join = TEXT(R"({"do":"dialogue_join","session":"group","membership":"b"})");
	const auto Returned = DB.Send(TEXT("another_controller"), Join, 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("Ballot survived"), Str(*Parse(Returned.Output), TEXT("vote")), FString(TEXT("accept")));
	TestTrue(TEXT("No second admission"), Returned.Events.IsEmpty());
	DB.Send(TEXT("prior"), TEXT(R"({"do":"dialogue_choose","session":"group","membership":"b","step":2,"offer":1,"edge":"yes"})"), 0, TEXT("stale_offer"), TEXT("bo"));
	DB.Send(TEXT("revoke"), TEXT(R"({"do":"dialogue_revoke","session":"group","step":2,"offer":2,"service_revision":0,
		"player":"bo","membership":"b"})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("new_join"), Join, 0, TEXT("not_member"), TEXT("bo"));
	DB.Send(TEXT("removed"), TEXT(R"({"do":"dialogue_view","session":"group"})"), 0, TEXT("not_member"), TEXT("bo"));
	// The talk goes on for the others. The ballot of the one who left does not count.
	const auto Other = DB.Send(TEXT("remaining"), TEXT(R"({"do":"dialogue_view","session":"group"})"));
	TestEqual(TEXT("Open for the others"), Str(*Parse(Other.Output), TEXT("phase")), FString(TEXT("waiting")));
	const auto Last = DB.Send(TEXT("last"), TEXT(R"({"do":"dialogue_choose","session":"group","membership":"a","step":2,"offer":2,"edge":"no"})"));
	TestEqual(TEXT("Remaining voter decides"), Str(*Parse(Last.Output), TEXT("outcome")), FString(TEXT("end")));
	return true;
}
#endif
