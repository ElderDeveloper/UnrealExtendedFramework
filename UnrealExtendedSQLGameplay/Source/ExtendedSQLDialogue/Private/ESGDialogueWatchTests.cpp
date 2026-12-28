// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueSelectiveRefreshTest, "UnrealExtendedSQLGameplay.Dialogue.SelectiveRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueSelectiveRefreshTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("admit"), TEXT(R"({"do":"rule_fact","owner":"bo","key":"permit","value":1})"));
	DB.Send(TEXT("start"), TEXT(R"({"do":"dialogue_start","session":"trip","membership":"a",
		"members":[{"player":"bo","membership":"b"},{"player":"cam","membership":"c"}],
		"nodes":{"start":{"type":"start","next":"vote"},"vote":{"type":"line","options":["road","boat"],"decides":"vote","timeout":100},
		"road":{"type":"option","button":"walk","next":"shore"},
		"boat":{"type":"option","button":"ticket","guard":{"key":"permit"},"next":"sail"},
		"shore":{"type":"end"},"sail":{"type":"end"}}})"));
	DB.Send(TEXT("first"), TEXT(R"({"do":"dialogue_choose","session":"trip","membership":"a","step":2,"offer":1,"edge":"road"})"), 10);
	DB.Send(TEXT("second"), TEXT(R"({"do":"dialogue_choose","session":"trip","membership":"b","step":2,"offer":1,"edge":"boat"})"), 20, TEXT(""), TEXT("bo"));
	DB.Send(TEXT("revoke"), TEXT(R"({"do":"rule_fact","owner":"bo","key":"permit","value":0})"), 21);
	const TCHAR* View = TEXT(R"({"do":"dialogue_view","session":"trip"})");
	const auto Stale = Parse(DB.Send(TEXT("stale"), View, 21, TEXT(""), TEXT("bo")).Output);
	TestTrue(TEXT("Affected view requests publication"), Bool(*Stale, TEXT("needs_refresh")));
	TestTrue(TEXT("No old choice leaked"), Arr(*Stale, TEXT("options")).IsEmpty() && !Stale->HasField(TEXT("vote")));
	DB.Send(TEXT("sync"), TEXT(R"({"do":"dialogue_sync","session":"trip","step":2,"offer":1})"), 22);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("again"), TEXT(R"({"do":"dialogue_sync","session":"trip","step":2,"offer":2})"), 23);
	const auto Leader = Parse(DB.Send(TEXT("view"), View, 23).Output);
	const auto Passenger = Parse(DB.Send(TEXT("passenger"), View, 23, TEXT(""), TEXT("bo")).Output);
	// Only the offer that changed has a new number. The button that Ada sees still counts.
	TestEqual(TEXT("Unaffected offer keeps its number"), Int(*Leader, TEXT("offer")), int64(1));
	TestEqual(TEXT("No-op preserves revision"), Int(*Passenger, TEXT("offer")), int64(2));
	TestEqual(TEXT("Original deadline"), Int(*Leader, TEXT("ends_at")), int64(100));
	TestEqual(TEXT("Unaffected vote kept"), Str(*Leader, TEXT("vote")), FString(TEXT("road")));
	TestFalse(TEXT("Affected ballot removed"), Passenger->HasField(TEXT("vote")));
	TestEqual(TEXT("Only eligible answer remains"), Arr(*Passenger, TEXT("options")).Num(), 1);
	DB.Send(TEXT("hidden"), TEXT(R"({"do":"dialogue_choose","session":"trip","membership":"b","step":2,"offer":2,"edge":"boat"})"), 24, TEXT("choice_unavailable"), TEXT("bo"));
	DB.Send(TEXT("leave"), TEXT(R"({"do":"dialogue_leave","session":"trip","membership":"b","step":2,"offer":2})"), 25, TEXT(""), TEXT("bo"));
	DB.Send(TEXT("revoked"), View, 26, TEXT("not_member"), TEXT("bo"));
	const auto Won = DB.Send(TEXT("final"), TEXT(R"({"do":"dialogue_choose","session":"trip","membership":"c","step":2,"offer":1,"edge":"road"})"), 99, TEXT(""), TEXT("cam"));
	TestEqual(TEXT("Remaining voters decide"), Str(*Parse(Won.Output), TEXT("outcome")), FString(TEXT("shore")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueDeadlineRaceTest, "UnrealExtendedSQLGameplay.Dialogue.DeadlineRace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueDeadlineRaceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("alarm"), TEXT(R"({"do":"dialogue_start","session":"alarm","membership":"a",
		"nodes":{"start":{"type":"start","next":"wait"},"wait":{"type":"line","options":["go"],"late":"late","timeout":100,
			"interrupts":[{"priority":30,"when":{"ask":"rule_read","key":"alert","is":1},"to":"lower"},
				{"priority":10,"when":{"ask":"rule_read","key":"alert","is":1},"to":"higher"}]},
			"go":{"type":"option","button":"continue","next":"normal"},
			"late":{"type":"end"},"lower":{"type":"end"},"higher":{"type":"end"},"normal":{"type":"end"}}})"));
	DB.Send(TEXT("early"), TEXT(R"({"do":"dialogue_timeout","session":"alarm","step":2,"offer":1})"), 99, TEXT("too_early"));
	DB.Send(TEXT("alert"), TEXT(R"({"do":"rule_fact","key":"alert","value":1})"), 100);
	const TCHAR* Answer = TEXT(R"({"do":"dialogue_choose","session":"alarm","membership":"a","step":2,"offer":1,"edge":"go"})");
	const auto Redirect = DB.Send(TEXT("race"), Answer, 100);
	TestEqual(TEXT("Interrupt precedes expiry and input"), Str(*Parse(Redirect.Output), TEXT("outcome")), FString(TEXT("higher")));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("delayed"), TEXT(R"({"do":"dialogue_timeout","session":"alarm","step":2,"offer":1})"), 130, TEXT("session_closed"));
	TestTrue(TEXT("Reply replay"), DB.Send(TEXT("race"), Answer, 130).bReplay);
	DB.Send(TEXT("zero"), TEXT(R"({"do":"dialogue_start","session":"zero","membership":"z","nodes":{
		"start":{"type":"start","next":"line"},"line":{"type":"line","options":["go"],"decides":"vote","late":"late",
			"late_guard":{"key":"safe"},"timeout":20},"go":{"type":"option","button":"yes","next":"end"},
		"end":{"type":"end"},"late":{"type":"end"}}})"), 130);
	const TCHAR* Late = TEXT(R"({"do":"dialogue_choose","session":"zero","membership":"z","step":2,"offer":1,"edge":"go"})");
	DB.Send(TEXT("at"), Late, 150, TEXT("choice_unavailable"));
	DB.Send(TEXT("after"), Late, 151, TEXT("choice_unavailable"));
	DB.Send(TEXT("timer"), TEXT(R"({"do":"dialogue_timeout","session":"zero","step":2,"offer":1})"), 190);
	const auto End = DB.Send(TEXT("end"), TEXT(R"({"do":"dialogue_view","session":"zero"})"), 190);
	TestEqual(TEXT("Expired route guard falls back safely"), Str(*Parse(End.Output), TEXT("outcome")), FString(TEXT("timeout")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueNonLeaderTieTest, "UnrealExtendedSQLGameplay.Dialogue.NonLeaderTie",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueNonLeaderTieTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"dialogue_start","session":"vote","membership":"a",
		"members":[{"player":"zel","membership":"z"},{"player":"bo","membership":"b"}],"nodes":{
		"start":{"type":"start","next":"pick"},"pick":{"type":"line","decides":"vote","options":["left","right"],"timeout":50},
		"left":{"type":"option","button":"left","next":"one"},"right":{"type":"option","button":"right","next":"two"},
		"one":{"type":"end"},"two":{"type":"end"}}})"));
	DB.Send(TEXT("bo"), TEXT(R"({"do":"dialogue_choose","session":"vote","membership":"b","step":2,"offer":1,"edge":"left"})"), 10, TEXT(""), TEXT("bo"));
	DB.Send(TEXT("zel"), TEXT(R"({"do":"dialogue_choose","session":"vote","membership":"z","step":2,"offer":1,"edge":"right"})"), 11, TEXT(""), TEXT("zel"));
	DB.Send(TEXT("timer"), TEXT(R"({"do":"dialogue_timeout","session":"vote","step":2,"offer":1})"), 100);
	const auto End = DB.Send(TEXT("end"), TEXT(R"({"do":"dialogue_view","session":"vote"})"), 100);
	TestEqual(TEXT("Earliest join breaks tie without leader ballot"), Str(*Parse(End.Output), TEXT("outcome")), FString(TEXT("two")));
	return true;
}
#endif
