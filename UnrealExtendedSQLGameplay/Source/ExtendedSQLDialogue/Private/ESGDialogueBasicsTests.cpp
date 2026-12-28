// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueTest, "UnrealExtendedSQLGameplay.Dialogue.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	if (!TestTrue(TEXT("Start a vote"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"crossing","membership":"a","members":[{"player":"bo","membership":"b"}],
		"nodes":{"start":{"type":"start","next":"fare"},
			"fare":{"type":"line","text":"price","decides":"vote","options":["pay","walk"],"timeout":100},
			"pay":{"type":"option","button":"buy","next":"trade"},
			"walk":{"type":"option","button":"leave","next":"end"},
			"trade":{"type":"step","service":"shop","operation":"ticket","next":"end"},
			"end":{"type":"end","outcome":"journey","complete":true}}
	})")))) return false;
	TestTrue(TEXT("Leader approval"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"crossing","membership":"a","step":2,"offer":1,"edge":"pay"})")));
	C.Issuer = TEXT("bo");
	TestFalse(TEXT("Reject borrowed membership"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"crossing","membership":"a","step":2,"offer":1,"edge":"pay"})")));
	TestTrue(TEXT("Tie goes to leader"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"crossing","membership":"b","step":2,"offer":1,"edge":"walk"})")));
	TestEqual(TEXT("Service started"), Str(*C.Output, TEXT("phase")), FString(TEXT("service")));
	C.Issuer = TEXT("ada");
	TestTrue(TEXT("Transfer"), Run(TEXT("dialogue_transfer"), TEXT(R"({"session":"crossing","membership":"a","step":4,"offer":1,"service_revision":1,"to":"bo"})")));
	TestFalse(TEXT("Reject stale owner"), Run(TEXT("dialogue_resume"), TEXT(R"({"session":"crossing","step":4,"offer":1,"service_revision":1,"service":"shop","operation":"ticket","receipt":"paid"})")));
	TestTrue(TEXT("Resume"), Run(TEXT("dialogue_resume"), TEXT(R"({"session":"crossing","step":4,"offer":2,"service_revision":2,"service":"shop","operation":"ticket","receipt":"paid"})")));
	C.Issuer = TEXT("bo");
	TestTrue(TEXT("Read receipt"), Run(TEXT("dialogue_view"), TEXT(R"({"session":"crossing"})")));
	TestEqual(TEXT("Frozen receipt"), Str(*C.Output, TEXT("receipt")), FString(TEXT("paid")));
	TestTrue(TEXT("Acknowledge"), Run(TEXT("dialogue_continue"), TEXT(R"({"session":"crossing","membership":"b","step":4,"offer":2,"service_revision":2})")));
	TestFalse(TEXT("Already closed"), Run(TEXT("dialogue_continue"), TEXT(R"({"session":"crossing","membership":"b","step":4,"offer":2,"service_revision":2})")));
	TestFalse(TEXT("Reject silent loops"), Run(TEXT("dialogue_start"), TEXT(R"({"session":"cycle","membership":"x","nodes":{"start":{"type":"start","next":"start"}}})")));
	TestTrue(TEXT("Ambient line"), Run(TEXT("dialogue_say_line"), TEXT(R"({"occurrence":"welcome_1","text":"welcome","cooldown":5})")));
	TestTrue(TEXT("Read listener history"), Run(TEXT("dialogue_times"), TEXT(R"({"key":"welcome"})")));
	TestEqual(TEXT("Preview does not count"), Int(*C.Output, TEXT("count")), int64(0));
	TestTrue(TEXT("Mark once"), Run(TEXT("dialogue_deliver"), TEXT(R"({"occurrence":"welcome_1"})")));
	TestFalse(TEXT("Drop repeated callback"), Run(TEXT("dialogue_deliver"), TEXT(R"({"occurrence":"welcome_1"})")));
	TestTrue(TEXT("Read committed history"), Run(TEXT("dialogue_times"), TEXT(R"({"key":"welcome"})")));
	TestEqual(TEXT("One line delivered"), Int(*C.Output, TEXT("count")), int64(1));
	TestTrue(TEXT("Wait after a call, check and roll"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"road","membership":"b2","nodes":{
			"start":{"type":"start","next":"call"},
			"call":{"type":"call","entry":"test","next":"now"},
			"test":{"type":"check","guard":{"key":"trust","min":1},"yes":"return","no":"roll"},
			"roll":{"type":"roll","yes":"return","no":"return"},
			"return":{"type":"end"},
			"now":{"type":"line","variants":["hi","hello"],"next":"success","timeout":100,"late":"gone"},
			"success":{"type":"end"},"gone":{"type":"end"}
		}})")));
	C.Now = 100;
	const TCHAR* Late = TEXT(R"({"session":"road","membership":"b2","step":6,"offer":1})");
	TestFalse(TEXT("Reject at deadline"), Run(TEXT("dialogue_continue"), Late));
	TestTrue(TEXT("Timer wins"), Run(TEXT("dialogue_timeout"), Late));
	TestTrue(TEXT("Read outcome"), Run(TEXT("dialogue_view"), TEXT(R"({"session":"road"})")));
	TestEqual(TEXT("Follow late edge"), Str(*C.Output, TEXT("outcome")), FString(TEXT("gone")));
	TestTrue(TEXT("Begin leader handoff"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"relay","membership":"b3","members":[{"player":"ada","membership":"a3"},{"player":"cam","membership":"c3"}],
		"nodes":{"start":{"type":"start","next":"line"},
			"line":{"type":"line","options":["go"]},"go":{"type":"option","button":"go","next":"open"},
			"open":{"type":"line","decides":"anyone","options":["take"]},
			"take":{"type":"option","button":"take","next":"closed"},
			"closed":{"type":"line","options":["hidden"],"empty":"finish"},
			"hidden":{"type":"option","button":"hidden","only":"dee","next":"finish"},"finish":{"type":"end"}}
	})")));
	C.Issuer = TEXT("cam");
	TestFalse(TEXT("Leader only"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"relay","membership":"c3","offer":1,"step":2,"edge":"go"})")));
	C.Issuer = TEXT("bo");
	TestTrue(TEXT("Departed leader"), Run(TEXT("dialogue_leave"), TEXT(R"({"session":"relay","membership":"b3","offer":1,"step":2})")));
	C.Issuer = TEXT("ada");
	TestTrue(TEXT("First remaining member takes control"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"relay","membership":"a3","offer":2,"step":2,"edge":"go"})")));
	C.Issuer = TEXT("cam");
	TestTrue(TEXT("Anyone can answer"), Run(TEXT("dialogue_choose"), TEXT(R"({"session":"relay","membership":"c3","offer":3,"step":4,"edge":"take"})")));
	TestEqual(TEXT("No visible options uses empty exit"), Str(*C.Output, TEXT("outcome")), FString(TEXT("finish")));
	TestTrue(TEXT("Schedule interrupt"), Run(TEXT("dialogue_start"), TEXT(R"({
		"session":"alarm","membership":"c4","nodes":{"start":{"type":"start","next":"line"},
			"line":{"type":"line","next":"end","timeout":1,"guard":{"key":"alarm"},"interrupt":"exit"},
			"end":{"type":"end"},"exit":{"type":"end"}}})")));
	C.Now = 101;
	TestTrue(TEXT("Set alarm"), Run(TEXT("rule_fact"), TEXT(R"({"key":"alarm","value":1})")));
	TestTrue(TEXT("Interrupt at exact deadline"), Run(TEXT("dialogue_timeout"), TEXT(R"({"session":"alarm","offer":1,"step":2})")));
	TestTrue(TEXT("Read alarm"), Run(TEXT("dialogue_view"), TEXT(R"({"session":"alarm"})")));
	TestEqual(TEXT("Interrupt wins"), Str(*C.Output, TEXT("outcome")), FString(TEXT("exit")));
	TestFalse(TEXT("Stale alarm"), Run(TEXT("dialogue_timeout"), TEXT(R"({"session":"alarm","offer":1,"step":2})")));
	return true;
}
#endif
