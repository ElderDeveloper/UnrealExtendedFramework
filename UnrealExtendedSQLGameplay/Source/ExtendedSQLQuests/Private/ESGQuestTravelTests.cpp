// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGTransfer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestTravelTest, "UnrealExtendedSQLGameplay.Quests.GoesAlong",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestTravelTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Home(*this), Harbor(*this);
	if (!Home.Open() || !Harbor.Open()) return false;
	int32 Serial = 0;
	auto Do = [&](Tests::FSQLFixture& Sql, const FString& Plan, int64 Now, const TCHAR* Person = TEXT("ada"), const TCHAR* Refusal = TEXT(""))
	{
		FESGRequest R;
		R.Scope = &Sql == &Home ? TEXT("home") : TEXT("harbor");
		R.Issuer = Person;
		R.Request = TEXT("do_") + LexToString(++Serial);
		R.Now = Now;
		R.Input = Plan;
		const auto Reply = Sql.Run(R);
		TestEqual(R.Scope + TEXT(" ") + Plan.Left(90),Reply.Reason,FString(Refusal));
		return Parse(Reply.Output);
	};
	// The harbour pays more for the same map, and knows nothing of the garden.
	auto World = [](const TCHAR* Prize, const TCHAR* More)
	{
		return FString::Printf(TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace"},
			{"do":"quest_define","quest_id":"map","version":1,"travels":true,"steps":[
				{"quest_step_id":"chart","event":"charted","counts":"different","count_key":"place","target":3,"rewards":[{"reward_id":"ink","automatic":true,"actions":[{"do":"rule_change","key":"gold","amount":1}]}]},
				{"quest_step_id":"sail","event":"sailed","needs":["chart"],"duration":100}],
				"rewards":[{"reward_id":"prize","actions":[{"do":"rule_change","key":"gold","amount":%s}]}]},
			{"do":"quest_define","quest_id":"hunt","version":1,"travels":true,"deadline":1000,"steps":[{"quest_step_id":"wolf","event":"wolf","target":5}]},
			{"do":"quest_define","quest_id":"fork","version":1,"travels":true,"needs_steps":2,"steps":[{"quest_step_id":"left","event":"left","closes":["right"],"rewards":[{"reward_id":"l","actions":[{"do":"rule_change","key":"gold","amount":1}]}]},
				{"quest_step_id":"right","event":"right","rewards":[{"reward_id":"r","actions":[{"do":"rule_change","key":"gold","amount":1}]}]}]},
			{"do":"quest_define","quest_id":"race","version":1,"travels":true,"time_limit":50,"steps":[{"quest_step_id":"finish","event":"finished"}]},
			{"do":"quest_define","quest_id":"oath","version":1,"travels":true,"steps":[{"quest_step_id":"swear","event":"sworn"}]}%s]})"),Prize,More);
	};
	Do(Home,World(TEXT("10"),TEXT(R"(,{"do":"quest_define","quest_id":"garden","version":1,"travels":true,"steps":[{"quest_step_id":"dig","event":"dug","target":4}]})")),0);
	Do(Harbor,World(TEXT("30"),TEXT(R"(,{"do":"quest_define","quest_id":"net","version":1,"travels":true,"steps":[{"quest_step_id":"mend","event":"mended"}]})")),0);
	Do(Home,TEXT(R"({"do":"quest_start","run":"x","quest_id":"map","travels":true,"steps":[{"quest_step_id":"a","event":"b"}]})"),0,TEXT("ada"),TEXT("fixed_terms"));
	Do(Home,TEXT(R"({"do":[{"do":"quest_start","run":"m1","quest_id":"map"},{"do":"quest_start","run":"h1","quest_id":"hunt"},{"do":"quest_start","run":"g1","quest_id":"garden"},{"do":"quest_start","run":"o1","quest_id":"oath"},{"do":"quest_start","run":"f1","quest_id":"fork"},{"do":"quest_start","run":"r1","quest_id":"race"},
		{"do":"quest_start","run":"local","quest_id":"local","steps":[{"quest_step_id":"wolf","event":"wolf","target":9}]},
		{"do":"quest_start","run":"gift","quest_id":"gift","steps":[{"quest_step_id":"x","event":"gifted"}],
			"rewards":[{"reward_id":"coin","automatic":true,"actions":[{"do":"rule_change","owner":"$recipient","key":"gold","amount":5}]}]}]})"),0);
	Do(Home,TEXT(R"({"do":[{"do":"rule_emit","event":"charted","place":"cape"},{"do":"rule_emit","event":"wolf"},{"do":"rule_emit","event":"wolf"},{"do":"rule_emit","event":"dug"},{"do":"rule_emit","event":"sworn"}]})"),10);
	Do(Home,TEXT(R"({"do":"quest_settle"})"),10);
	// One more wolf that nobody has counted yet when the ship leaves.
	Do(Home,TEXT(R"({"do":"rule_emit","event":"wolf"})"),20);

	FESGResult Confirmed;
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer&) { return true; };
	Policy.Disclose = [](const FESGTransfer&) { return true; };
	Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("never_admitted"); return true; };
	UseDeclaredTravel(Policy);
	auto Go = [&](Tests::FSQLFixture& Sql, const TCHAR* Trip, EStage Stage, int64 Checkpoint, int64 Now, int64 Writer = 0, const FString& Payload = {})
	{
		FESGTransfer T;
		T.Player = TEXT("player_1");
		T.Character = TEXT("ada");
		T.Origin = TEXT("home");
		T.Destination = TEXT("harbor");
		T.TransferId = Trip;
		T.Catalog = TEXT("catalog_1");
		T.Request = FString(Trip) + TEXT("_") + LexToString(int32(Stage));
		T.Stage = Stage;
		T.Checkpoint = T.ProfileRevision = Checkpoint;
		T.Now = Now;
		T.Writer = Writer;
		T.Payload = Payload;
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		TestTrue(FString::Printf(TEXT("Stage %d of %s: %s %s"),int32(Stage),Trip,*Reply->Reason,*Reply->Where),Reply->bAccepted);
		return Parse(Reply->Output);
	};
	auto View = [&](Tests::FSQLFixture& Sql, const TCHAR* Run, int64 Now) { return Do(Sql,FString::Printf(TEXT(R"({"do":"quest_view","run":"%s"})"),Run),Now); };
	auto Part = [](const FJsonObject& Seen, const TCHAR* Map) { const auto* All = Obj(Seen,Map); return All ? *All : FJsonObject(); };
	auto Step = [](const FJsonObject& Seen, const TCHAR* Name, const TCHAR* Field) { const auto* Steps = Obj(Seen,TEXT("steps")); const auto* One = Steps ? Obj(*Steps,Name) : nullptr; return One ? Int(*One,Field,-1) : -1; };
	auto Gold = [&](Tests::FSQLFixture& Sql, int64 Now) { return Int(*Do(Sql,TEXT(R"({"do":"rule_read","key":"gold"})"),Now),TEXT("value")); };

	const auto Left = Go(Home,TEXT("trip"),EStage::Depart,1,20);
	TestFalse(TEXT("No terms in the luggage"),Str(*Left,TEXT("payload")).Contains(TEXT("rule_change")) || Str(*Left,TEXT("payload")).Contains(TEXT("local")));
	TestTrue(TEXT("The last wolf counts at home"),Step(*View(Home,TEXT("h1"),20),TEXT("wolf"),TEXT("count")) == 3 && Bool(*View(Home,TEXT("h1"),20),TEXT("travelling")));
	// Nothing at home moves it any more, not even its deadline.
	Do(Home,TEXT(R"({"do":[{"do":"rule_emit","event":"wolf"},{"do":"rule_emit","event":"charted","place":"reef"},{"do":"rule_emit","event":"gifted"}]})"),2000);
	Do(Home,TEXT(R"({"do":"quest_settle"})"),2000);
	TestEqual(TEXT("A present waits for the owner of the purse"),Str(Part(*View(Home,TEXT("gift"),2000),TEXT("blocked_by")),TEXT("coin")),FString(TEXT("recipient_away")));
	TestTrue(TEXT("Laid aside"),Str(*View(Home,TEXT("h1"),2000),TEXT("status")) == TEXT("active") && Step(*View(Home,TEXT("h1"),2000),TEXT("wolf"),TEXT("count")) == 3);
	TestEqual(TEXT("The others go on"),Step(*View(Home,TEXT("local"),2000),TEXT("wolf"),TEXT("count")),int64(4));
	Do(Home,TEXT(R"({"do":"quest_advance","run":"h1"})"),2000,TEXT("ada"),TEXT("quest_travelling"));

	// The clock of the harbour stands somewhere else.
	Do(Harbor,TEXT(R"({"do":"rule_emit","event":"wolf"})"),70000);
	const auto Came = Go(Harbor,TEXT("trip"),EStage::Admit,1,70000,0,Str(*Left,TEXT("payload")));
	Do(Harbor,TEXT(R"({"do":"quest_view","run":"g1"})"),70000,TEXT("ada"),TEXT("missing_quest"));
	Do(Harbor,TEXT(R"({"do":"quest_start","run":"n1","quest_id":"net"})"),70000);
	TestEqual(TEXT("The rest of the time"),Int(*View(Harbor,TEXT("h1"),70000),TEXT("deadline")),int64(70980));
	TestEqual(TEXT("What was done once stays done"),Str(*Do(Harbor,TEXT(R"({"do":"quest_can_start","quest_id":"oath"})"),70000),TEXT("reason")),FString(TEXT("quest_already_taken")));
	Do(Harbor,TEXT(R"({"do":[{"do":"rule_emit","event":"charted","place":"cape"},{"do":"rule_emit","event":"charted","place":"reef"},{"do":"rule_emit","event":"wolf"}]})"),70010);
	Do(Harbor,TEXT(R"({"do":"quest_settle"})"),70010);
	TestTrue(TEXT("The same places do not count twice"),Step(*View(Harbor,TEXT("m1"),70010),TEXT("chart"),TEXT("count")) == 2 && Step(*View(Harbor,TEXT("h1"),70010),TEXT("wolf"),TEXT("count")) == 4);
	if (!Harbor.Reopen()) return false;
	// The harbour changes the hunt and opens again while the visitor is there.
	Do(Harbor,TEXT(R"({"do":"quest_define","quest_id":"hunt","version":2,"travels":true,"steps":[{"quest_step_id":"bear","event":"bear"}],"upgrades":{"1":{"remove":["wolf"]}}})"),70015);
	Do(Harbor,TEXT(R"({"do":"rule_open","session":"next"})"),70015);
	TestEqual(TEXT("A visitor keeps the version of their home"),Int(*View(Harbor,TEXT("h1"),70015),TEXT("version")),int64(1));
	Do(Harbor,TEXT(R"({"do":[{"do":"rule_emit","event":"charted","place":"bay"},{"do":"rule_emit","event":"noise"}]})"),70020);
	Do(Harbor,TEXT(R"({"do":"quest_settle"})"),70020);
	Do(Harbor,TEXT(R"({"do":[{"do":"rule_emit","event":"right"},{"do":"rule_emit","event":"left"}]})"),70025);
	Do(Harbor,TEXT(R"({"do":"quest_settle"})"),70025);
	Do(Harbor,TEXT(R"({"do":"rule_emit","event":"sailed"})"),70030);
	Do(Harbor,TEXT(R"({"do":"quest_settle"})"),70030);
	TestEqual(TEXT("Done abroad"),Str(*View(Harbor,TEXT("m1"),70030),TEXT("status")),FString(TEXT("done")));
	Do(Harbor,TEXT(R"({"do":"quest_claim","run":"m1","reward_id":"prize"})"),70030);
	TestEqual(TEXT("The harbour pays its own price, once for each step"),Gold(Harbor,70030),int64(31));
	Do(Harbor,TEXT(R"({"do":"quest_settle"})"),70040);
	TestEqual(TEXT("Thirty of its fifty milliseconds were left"),Str(*View(Harbor,TEXT("r1"),70040),TEXT("reason")),FString(TEXT("deadline")));
	const auto Back = Go(Harbor,TEXT("trip"),EStage::Export,2,70040,Int(*Came,TEXT("writer")));
	Do(Harbor,TEXT(R"({"do":"quest_view","run":"h1"})"),70040,TEXT("ada"),TEXT("missing_quest"));
	TestTrue(TEXT("No trace of the visit"),Bool(*Do(Harbor,TEXT(R"({"do":"quest_can_start","quest_id":"oath"})"),70040),TEXT("value")));

	Go(Home,TEXT("trip"),EStage::Return,2,2100,Int(*Left,TEXT("writer")),Str(*Back,TEXT("payload")));
	const auto Map = View(Home,TEXT("m1"),2100);
	Do(Home,TEXT(R"({"do":"quest_view","run":"n1"})"),2100,TEXT("ada"),TEXT("missing_quest"));
	TestEqual(TEXT("Home does not know the nets, and says so"),Int(*Do(Home,TEXT(R"({"do":"rule_count","event":"quest_not_carried","after":0,"filter":{"quest_id":"net"}})"),2100),TEXT("count")),int64(1));
	const auto Fork = View(Home,TEXT("f1"),2100);
	TestTrue(TEXT("Both steps count in the order in which they were done"),Str(*Fork,TEXT("status")) == TEXT("done") && Part(*Fork,TEXT("claims")).HasField(TEXT("l")) && Part(*Fork,TEXT("claims")).HasField(TEXT("r")));
	const auto Race = View(Home,TEXT("r1"),2100);
	TestTrue(TEXT("The reason of a failure comes along"),Str(*Race,TEXT("status")) == TEXT("failed") && Str(*Race,TEXT("reason")) == TEXT("deadline"));
	TestTrue(TEXT("The result came home"),Str(*Map,TEXT("status")) == TEXT("done") && Bool(Part(*Map,TEXT("claims")),TEXT("prize")) && Bool(Part(*Map,TEXT("claims")),TEXT("ink")));
	Do(Home,TEXT(R"({"do":"quest_settle"})"),2100);
	TestEqual(TEXT("Nothing is paid twice, and the present arrives"),Gold(Home,2100),int64(36));
	const auto Hunt = View(Home,TEXT("h1"),2100);
	TestTrue(TEXT("The hunt goes on with the time that is left"),Step(*Hunt,TEXT("wolf"),TEXT("count")) == 4 && Int(*Hunt,TEXT("deadline")) == 2100 + 940 && !Hunt->HasField(TEXT("travelling")));
	TestEqual(TEXT("What nobody knew there is as it was"),Step(*View(Home,TEXT("g1"),2100),TEXT("dig"),TEXT("count")),int64(1));

	// The second journey is called off. The time until then does not count.
	const auto Again = Go(Home,TEXT("second"),EStage::Depart,3,2200);
	Do(Home,TEXT(R"({"do":"rule_emit","event":"wolf"})"),9000);
	Go(Home,TEXT("second"),EStage::Cancel,4,9100,Int(*Again,TEXT("writer")),Str(*Again,TEXT("payload")));
	Do(Home,TEXT(R"({"do":"quest_settle"})"),9100);
	TestTrue(TEXT("As it was at the departure"),Step(*View(Home,TEXT("h1"),9100),TEXT("wolf"),TEXT("count")) == 4 && Int(*View(Home,TEXT("h1"),9100),TEXT("deadline")) == 9100 + 840);
	Do(Home,TEXT(R"({"do":"rule_emit","event":"wolf"})"),9200);
	Do(Home,TEXT(R"({"do":"quest_settle"})"),9200);
	TestEqual(TEXT("And it can be finished"),Str(*View(Home,TEXT("h1"),9200),TEXT("status")),FString(TEXT("done")));
	return true;
}
#endif
