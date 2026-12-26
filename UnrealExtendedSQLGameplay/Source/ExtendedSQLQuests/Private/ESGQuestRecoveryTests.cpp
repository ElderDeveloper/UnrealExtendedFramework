// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestOpeningRegression, "UnrealExtendedSQLGameplay.Quests.FirstOpening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestOpeningRegression::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	FString Seed = TEXT("{\"do\":[");
	for (int32 I = 1; I < 40; ++I) Seed += TEXT("{\"do\":\"rule_emit\",\"event\":\"noise\"},");
	Seed += TEXT(R"({"do":"rule_emit","event":"opened"}]})");
	DB.Send(TEXT("open"), *Seed, 40);
	DB.Send(TEXT("sale"), TEXT(R"({"do":"rule_emit","event":"sale","actor":"bo"})"), 41);
	DB.Send(TEXT("again"), TEXT(R"({"do":"rule_emit","event":"opened"})"), 42);
	if (!DB.Reopen()) return false;
	// Both "run" and "runs" remain valid authored names inside the compact family.
	for (const int32 Size : {1, 2, 3, 8})
	{
		const FString Key = Size == 1 ? FString(TEXT("run")) : Size == 2 ? FString(TEXT("runs")) :
			TEXT("store_") + LexToString(Size);
		const FString Begin = FString::Printf(TEXT(R"({"do":"quest_start","run":"%s","quest_id":"%s","after":0,
			"begins":[{"event":"opened"}],"steps":[{"quest_step_id":"deal","event":"sale"}]})"), *Key, *Key);
		DB.Send(*Key, *Begin, 45);
		if (!DB.Reopen()) return false;
		const FString Page = FString::Printf(TEXT(R"({"do":"quest_advance","run":"%s","limit":%d})"), *Key, Size);
		const auto Result = DB.Send(*(Key + TEXT("_page")), *Page, 45);
		const auto View = Parse(Result.Output);
		TestEqual(TEXT("Earliest matching trigger"), Int(*View, TEXT("opening")), int64(40));
		TestEqual(TEXT("Sale immediately following opening"), Int(*View, TEXT("cursor")), int64(41));
		TestEqual(TEXT("Single completion"), Str(*View, TEXT("status")), FString(TEXT("done")));
		TestEqual(TEXT("Step and run events"), Result.Events.Num(), 2);
		const auto Repeat = DB.Send(*(Key + TEXT("_again")), *Page, 45);
		TestTrue(TEXT("No second credit"), Repeat.Events.IsEmpty() &&
			Int(Ensure(Ensure(*Parse(Repeat.Output), TEXT("steps")), TEXT("deal")), TEXT("count")) == 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestLegacyDeadline, "UnrealExtendedSQLGameplay.Quests.LegacyDeadline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestLegacyDeadline::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Old(*this), DB(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId = Old.Profile.Id;
	Plan.Releases = Releases();
	const int32 Latest = Plan.Releases.Last().Version;
	Plan.Releases.SetNum(1);
	FESQLUpgradeReport Report;
	const auto Created = FESQLWorld::Prepare(Plan, {}, Old.Profile.Path, Report);
	if (!TestTrue(TEXT("Create v1 ") + Created.Message, Created.IsSuccess())) return false;
	for (auto* Profile : {&Old.Profile, &DB.Profile})
	{
		Profile->InitialSchema.Reset();
		Profile->bManagedWorld = true;
		Profile->OpenMode = EESQLOpenMode::OpenExisting;
	}
	Old.Profile.RequiredWorldVersion = 1;
	DB.Profile.RequiredWorldVersion = Latest;
	if (!Old.Open()) return false;
	const auto WorldId = Old.Db->GetWorldId();
	// Construct a representative v1 module document. Old scopes have one key
	// per run, including a user-chosen run named "runs", and no family wrapper.
	auto Root = MakeShared<FJsonObject>();
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	auto Stage = [&](const TCHAR* Key, const TCHAR* Input, int64 Now)
	{
		R.Now = Now;
		R.Request = Key;
		const auto Reply = Evaluate(R, *Parse(Input), Root);
		return TestTrue(FString(Key) + TEXT(" ") + Reply.Reason, Reply.bAccepted);
	};
	if (!Stage(TEXT("start"), TEXT(R"({"do":[
		{"do":"quest_start","run":"runs","quest_id":"permit","deadline":45,"steps":[
			{"quest_step_id":"permit","event":"sale","rewards":[
				{"reward_id":"token","allocation":"credited","actions":[{"do":"rule_change","key":"token","amount":1}]}]},
			{"quest_step_id":"load","needs":["permit"],"event":"ore","target":2}]},
		{"do":"quest_start","run":"run","quest_id":"reserve","deadline":45,
			"steps":[{"quest_step_id":"load","event":"ore","target":3}]}]})"), 40) ||
		!Stage(TEXT("evidence"), TEXT(R"({"do":[{"do":"rule_emit","event":"sale","actor":"bo"},{"do":"rule_emit","event":"ore"}]})"), 41) ||
		!Stage(TEXT("part"), TEXT(R"({"do":[{"do":"quest_advance","run":"runs"},{"do":"quest_advance","run":"run"}]})"), 42) ||
		!Stage(TEXT("exact"), TEXT(R"({"do":"rule_emit","event":"ore"})"), 45) ||
		!Stage(TEXT("late"), TEXT(R"({"do":"rule_emit","event":"ore"})"), 46)) return false;

	auto& Legacy = Ensure(Ensure(*Root, TEXT("quests")), TEXT("runs"));
	auto& OldClaim = Ensure(Ensure(Ensure(Legacy, TEXT("runs")), TEXT("claims")), TEXT("token"));
	if (!TestTrue(TEXT("Outstanding step payment"), Ensure(OldClaim, TEXT("recipients")).HasField(TEXT("bo")))) return false;
	OldClaim.RemoveField(TEXT("recipients"));
	OldClaim.SetStringField(TEXT("recipient"), TEXT("bo"));
	OldClaim.SetBoolField(TEXT("automatic"), true);
	const int64 LastEligible = Int(Ensure(*Root, TEXT("rules")), TEXT("seq")) - 1;

	FESQLCommand Seed;
	auto& Header = Seed.Statements.AddDefaulted_GetRef();
	Header.Sql = TEXT("INSERT INTO rule_scope VALUES('test_world',5,46)");
	Header.ExpectedChanges = 1;
	for (const TCHAR* Module : {TEXT("rules"), TEXT("quests")})
	{
		auto& Row = Seed.Statements.AddDefaulted_GetRef();
		Row.Sql = TEXT("INSERT INTO rule_state VALUES('test_world',:module,1,:body)");
		Row.Parameters.Add(TEXT("module"), FESQLValue::Text(Module));
		const auto& Body = FCString::Strcmp(Module, TEXT("quests")) == 0 ? Legacy : Ensure(*Root, TEXT("rules"));
		Row.Parameters.Add(TEXT("body"), FESQLValue::Text(Json(Body)));
		Row.ExpectedChanges = 1;
	}
	auto Written = MakeShared<FESQLResult>();
	Old.Db->Write(MoveTemp(Seed), [Written](FESQLResult Result){ *Written = MoveTemp(Result); });
	Old.Drain();
	if (!TestTrue(TEXT("Write v1 ") + Written->Message, Written->IsSuccess())) return false;
	Old.Db->Close();
	Old.Db.Reset();
	Plan.Releases = Releases();
	const auto Upgrade = FESQLWorld::Prepare(Plan, Old.Profile.Path, DB.Profile.Path, Report);
	if (!TestTrue(TEXT("Upgrade quest documents ") + Upgrade.Message, Upgrade.IsSuccess() &&
		Report.SourceVersion == 1 && Report.Version == Latest) || !DB.Open()) return false;
	TestEqual(TEXT("Retain world ID"), DB.Db->GetWorldId(), WorldId);
	const auto Before = Parse(DB.Send(TEXT("view"), TEXT(R"({"do":"quest_view","run":"runs"})"), 90).Output);
	TestEqual(TEXT("Retained cursor"), Int(*Before, TEXT("cursor")), int64(4));
	TestEqual(TEXT("Retained prefix"), Int(Ensure(Ensure(*Before, TEXT("steps")), TEXT("load")), TEXT("count")), int64(1));
	const auto Exact = Parse(DB.Send(TEXT("win"), TEXT(R"({"do":"quest_advance","run":"runs","limit":8})"), 90).Output);
	TestEqual(TEXT("Final eligible ore completes first run"), Str(*Exact, TEXT("status")), FString(TEXT("done")));
	TestEqual(TEXT("Inclusive deadline"), Int(*Exact, TEXT("cursor")), LastEligible);
	if (!DB.Reopen()) return false;
	const auto Late = Parse(DB.Send(TEXT("lose"), TEXT(R"({"do":"quest_advance","run":"run","limit":8})"), 91).Output);
	TestEqual(TEXT("Next ore cannot complete second run"), Str(*Late, TEXT("status")), FString(TEXT("failed")));
	TestEqual(TEXT("Late delivery excluded"), Int(*Late, TEXT("cursor")), LastEligible);
	TestEqual(TEXT("Two deliveries counted"), Int(Ensure(Ensure(*Late, TEXT("steps")), TEXT("load")), TEXT("count")), int64(2));
	const TCHAR* Payment = TEXT(R"({"do":"quest_claim","run":"runs","reward_id":"token"})");
	DB.Send(TEXT("wrong"), Payment, 91, TEXT("claim_unavailable"));
	const auto Paid = DB.Send(TEXT("pay"), Payment, 91, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("Legacy recipient sees receipt"), Str(Ensure(*Parse(Paid.Output), TEXT("receipts")), TEXT("token")), FString(TEXT("pay")));
	if (!DB.Reopen()) return false;
	const auto Replay = DB.Send(TEXT("pay"), Payment, 92, TEXT(""), TEXT("bo"));
	TestTrue(TEXT("Replay original payment"), Replay.bReplay && Replay.Output == Paid.Output && Replay.Revision == Paid.Revision);
	DB.Send(TEXT("duplicate"), Payment, 92, TEXT("claim_unavailable"), TEXT("bo"));
	const auto Balance = DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"token"})"), 92, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("One token"), Int(*Parse(Balance.Output), TEXT("value")), int64(1));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestLessonQuota, "UnrealExtendedSQLGameplay.Quests.LessonQuota",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestLessonQuota::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"quest_start","run":"lesson","quest_id":"lesson","steps":[
		{"quest_step_id":"proof","event":"packed","also":[{"event":"sold"}],"counts":"different","count_key":"copy","target":3},
		{"quest_step_id":"clear","needs":["proof"],"done_when":{"ask":"rule_fact","key":"counter","is":0}}]})"));
	// Stand-in for the project's producer. The guarded increment and evidence
	// publication share a command, so a stale craft cannot append a fourth copy.
	const TCHAR* Craft = TEXT(R"({"do":[
		{"do":"rule_change","key":"made","amount":1,"max":3},
		{"do":"rule_emit","event":"packed","copy":"pending"}]})");
	DB.Send(TEXT("pair"), TEXT(R"({"do":[
		{"do":"rule_change","key":"made","amount":2,"max":3},
		{"do":"rule_emit","event":"packed","copy":"first"},
		{"do":"rule_emit","event":"sold","copy":"first","actor":"bo"},
		{"do":"rule_emit","event":"sold","copy":"second","actor":"bo"}]})"));
	const TCHAR* Read = TEXT(R"({"do":"quest_advance","run":"lesson"})");
	const auto Waiting = Parse(DB.Send(TEXT("wait"), Read).Output);
	TestEqual(TEXT("Credit a sold copy once"), Int(Ensure(Ensure(*Waiting, TEXT("steps")), TEXT("proof")), TEXT("count")), int64(2));
	TArray<TSharedRef<FESGResult>> Replies;
	for (const TCHAR* Copy : {TEXT("third"), TEXT("fourth")})
	{
		FESGRequest Request;
		Request.Scope = TEXT("test_world");
		Request.Request = Copy;
		Request.Issuer = TEXT("alice");
		auto Input = Parse(Craft);
		Arr(*Input, TEXT("do"))[1]->AsObject()->SetStringField(TEXT("copy"), Copy);
		Request.Input = Json(*Input);
		auto Slot = MakeShared<FESGResult>();
		Replies.Add(Slot);
		Submit(DB.Db.ToSharedRef(), MoveTemp(Request), [Slot](FESGResult Result){ *Slot = MoveTemp(Result); });
	}
	DB.Drain();
	TestTrue(TEXT("Exactly one craft reaches the quota"), Replies[0]->bAccepted != Replies[1]->bAccepted);
	const auto& Blocked = Replies[0]->bAccepted ? *Replies[1] : *Replies[0];
	TestTrue(TEXT("Recheck quota before writing evidence"), Blocked.bTerminal && Blocked.Reason == TEXT("limit") && Blocked.Events.IsEmpty());
	if (!DB.Reopen()) return false;
	const auto Done = Parse(DB.Send(TEXT("finish"), Read).Output);
	TestEqual(TEXT("An already empty counter qualifies"), Str(*Done, TEXT("status")), FString(TEXT("done")));
	TestEqual(TEXT("Only three made"), Int(*Parse(DB.Send(TEXT("total"), TEXT(R"({"do":"rule_read","key":"made"})")).Output), TEXT("value")), int64(3));
	return true;
}
#endif
