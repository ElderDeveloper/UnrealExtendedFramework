// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsSuspendedUpgradeTest, "UnrealExtendedSQLGameplay.Quests.SuspendedUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsSuspendedUpgradeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"quest_start","run":"order","quest_id":"order","steps":[
		{"quest_step_id":"old","event":"ore","counts":"amounts","duration":100,"target":3}]})"));
	DB.Send(TEXT("credit"), TEXT(R"({"do":"rule_emit","event":"ore","amount":2})"), 10, TEXT(""), TEXT("bo"));
	DB.Send(TEXT("page"), TEXT(R"({"do":"quest_advance","run":"order"})"), 10);
	const auto Upgrade = Parse(TEXT(R"({"do":"quest_upgrade","run":"order","revision":2,"version":2,"step_map":{"old":"ore"},
		"steps":[{"quest_step_id":"permit","event":"permit"},
			{"quest_step_id":"ore","event":"ore","counts":"amounts","duration":100,"target":3,"needs":["permit"],
				"rewards":[{"reward_id":"badge","allocation":"credited","actions":[{"do":"rule_change","key":"badges","amount":1}]}]}]})"));
	const auto Suspended = Parse(DB.Send(TEXT("insert"), *Json(*Upgrade), 20).Output);
	const auto& Paused = Ensure(Ensure(*Suspended, TEXT("steps")), TEXT("ore"));
	TestEqual(TEXT("Child suspended"), Str(Paused, TEXT("status")), FString(TEXT("suspended")));
	TestFalse(TEXT("Clock suspended"), Paused.HasField(TEXT("due")));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("ignored"), TEXT(R"({"do":"rule_emit","event":"ore","amount":1})"), 25);
	DB.Send(TEXT("permit"), TEXT(R"({"do":"rule_emit","event":"permit"})"), 30);
	const auto Reopened = Parse(DB.Send(TEXT("resume"), TEXT(R"({"do":"quest_advance","run":"order"})"), 30).Output);
	const auto& Open = Ensure(Ensure(*Reopened, TEXT("steps")), TEXT("ore"));
	TestEqual(TEXT("Pre-upgrade count retained"), Int(Open, TEXT("count")), int64(2));
	TestEqual(TEXT("Only time actually spent paused is added"), Int(Open, TEXT("due")), int64(110));
	const auto Recount = Parse(DB.Send(TEXT("recount"), TEXT(R"({"do":"quest_recount","run":"order","revision":4})"), 31).Output);
	TestEqual(TEXT("Recount includes preserved prefix"), Int(Ensure(Ensure(*Recount, TEXT("steps")), TEXT("ore")), TEXT("count")), int64(2));
	if (!DB.Reopen()) return false;
	Upgrade->RemoveField(TEXT("step_map"));
	Upgrade->SetNumberField(TEXT("version"), 3);
	Upgrade->SetNumberField(TEXT("revision"), 5);
	Arr(*Upgrade, TEXT("steps"))[1]->AsObject()->SetNumberField(TEXT("target"), 2);
	const auto Relaxed = Parse(DB.Send(TEXT("relax"), *Json(*Upgrade), 40).Output);
	TestEqual(TEXT("Relaxed target completes"), Str(*Relaxed, TEXT("status")), FString(TEXT("done")));
	DB.Send(TEXT("wrong"), TEXT(R"({"do":"quest_claim","run":"order","reward_id":"badge"})"), 40, TEXT("claim_unavailable"));
	DB.Send(TEXT("beneficiary"), TEXT(R"({"do":"quest_claim","run":"order","reward_id":"badge"})"), 40, TEXT(""), TEXT("bo"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsClaimCollisionTest, "UnrealExtendedSQLGameplay.Quests.ClaimCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsClaimCollisionTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"quest_start","run":"change","quest_id":"change","steps":[
		{"quest_step_id":"old","event":"work","optional":true,"rewards":[
			{"reward_id":"one","actions":[{"do":"rule_change","key":"gold","amount":1}]},
			{"reward_id":"two","actions":[{"do":"rule_change","key":"gold","amount":2}]}]},
		{"quest_step_id":"temporary","event":"old_task","optional":true},
		{"quest_step_id":"finish","event":"finish"}]})"));
	DB.Send(TEXT("work"), TEXT(R"({"do":"rule_emit","event":"work"})"));
	DB.Send(TEXT("page"), TEXT(R"({"do":"quest_advance","run":"change"})"));
	const auto Patch = Parse(TEXT(R"({"do":"quest_upgrade","run":"change","revision":2,"version":2,
		"step_map":{"old":"new"},"reward_map":{"one":"merged","two":"merged"},"remove":["temporary"],
		"steps":[{"quest_step_id":"new","event":"work","optional":true},{"quest_step_id":"finish","event":"finish"}]})"));
	DB.Send(TEXT("collision"), *Json(*Patch), 0, TEXT("claim_collision"));
	if (!DB.Reopen()) return false;
	const auto Prior = Parse(DB.Send(TEXT("old"), TEXT(R"({"do":"quest_view","run":"change"})")).Output);
	TestEqual(TEXT("Failed upgrade leaves previous graph"), Int(*Prior, TEXT("version")), int64(1));
	TestTrue(TEXT("Original step still available"), Ensure(*Prior, TEXT("steps")).HasField(TEXT("temporary")));
	Ensure(*Patch, TEXT("reward_map")).SetStringField(TEXT("two"), TEXT("double"));
	const auto New = Parse(DB.Send(TEXT("remap"), *Json(*Patch)).Output);
	TestFalse(TEXT("Explicitly removed step"), Ensure(*New, TEXT("steps")).HasField(TEXT("temporary")));
	DB.Send(TEXT("old_claim"), TEXT(R"({"do":"quest_claim","run":"change","reward_id":"two"})"), 0, TEXT("claim_unavailable"));
	DB.Send(TEXT("renamed"), TEXT(R"({"do":"quest_claim","run":"change","reward_id":"double"})"));
	TestEqual(TEXT("Earning terms immutable"), Int(*Parse(DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"gold"})")).Output), TEXT("value")), int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsPublishedTrackerTest, "UnrealExtendedSQLGameplay.Quests.PublishedTracker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsPublishedTrackerTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("offer"), TEXT(R"({"do":"quest_start","run":"board","quest_id":"board","share":true,"members":["bo"],
		"roles":{"guide":"driver"},"allow_roster_change":true,"steps":[
			{"quest_step_id":"show","event":"leave","show_role":"guide","fallback_poi":"gate"},
			{"quest_step_id":"secret","event":"hidden","hidden":true,"optional":true},
			{"quest_step_id":"quiet","event":"quiet","quiet":true,"optional":true}]})"));
	DB.Send(TEXT("follow"), TEXT(R"({"do":"quest_track","run":"board","shared":true})"));
	const auto First = Parse(DB.Send(TEXT("first"), TEXT(R"({"do":"quest_publish","travel":1,"revision":0,"locations":{"driver":"dock"},
		"overrides":{"board":{"show":"station"}}})"), 0, TEXT(""), TEXT("bo")).Output);
	TestTrue(TEXT("Runtime override wins"), Ensure(*First, TEXT("markers")).HasField(TEXT("station")));
	TestFalse(TEXT("Hidden and quiet omitted"), Json(*First).Contains(TEXT("secret")) || Json(*First).Contains(TEXT("quiet")));
	if (!DB.Reopen()) return false;
	const auto Moved = Parse(DB.Send(TEXT("travel"), TEXT(R"({"do":"quest_publish","travel":2,"revision":1,"locations":{"driver":"dock"},
		"unavailable":["dock"]})"), 0, TEXT(""), TEXT("bo")).Output);
	auto& Markers = Ensure(*Moved, TEXT("markers"));
	TestTrue(TEXT("No stale markers after travel"), Markers.HasField(TEXT("gate")) && Markers.Values.Num() == 1);
	DB.Send(TEXT("old"), TEXT(R"({"do":"quest_publish","travel":1,"revision":2})"), 0, TEXT("stale_guidance"), TEXT("bo"));
	DB.Send(TEXT("wrong_scope"), TEXT(R"({"do":"quest_tracker","scope":"prior_world","travel":2})"), 0, TEXT("stale_guidance"), TEXT("bo"));
	DB.Send(TEXT("leave"), TEXT(R"({"do":"rule_emit","event":"leave"})"));
	DB.Send(TEXT("advance"), TEXT(R"({"do":"quest_advance","run":"board"})"));
	const auto Feedback = Parse(DB.Send(TEXT("feedback"), TEXT(R"({"do":"quest_tracker","travel":2,"after":1})"), 0, TEXT(""), TEXT("bo")).Output);
	TestTrue(TEXT("One celebration for the final step and run"), Ensure(*Feedback, TEXT("feedback")).HasField(TEXT("board")));
	const auto Prime = Parse(DB.Send(TEXT("switch"), TEXT(R"({"do":"quest_publish","travel":3,"revision":2,"after":0})"), 0, TEXT(""), TEXT("bo")).Output);
	TestFalse(TEXT("Switching worlds primes silently"), Prime->HasField(TEXT("feedback")));
	return true;
}
#endif
