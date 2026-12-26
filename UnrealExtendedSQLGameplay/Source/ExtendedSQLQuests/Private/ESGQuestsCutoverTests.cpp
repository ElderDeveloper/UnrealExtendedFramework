// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsAdmissionCutoverTest, "UnrealExtendedSQLGameplay.Quests.AdmissionCutover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsAdmissionCutoverTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Ore=TEXT(R"({"do":"rule_emit","event":"ore"})");
	auto Batch=[&](const TCHAR* Action,int32 Count)
	{
		FJsonObject Command;
		TArray<TSharedPtr<FJsonValue>> Actions;
		for (int32 I=0; I<Count; ++I) Actions.Add(MakeShared<FJsonValueObject>(Parse(Action)));
		Command.SetArrayField(TEXT("do"),Actions);
		return Json(Command);
	};
	DB.Send(TEXT("prior"),*Batch(Ore,20));
	DB.Send(TEXT("start"),TEXT(R"({"do":"quest_start","quest_id":"commission","run":"mine","after":0,"steps":[
		{"quest_step_id":"career","event":"ore","target":10},
		{"quest_step_id":"order","event":"ore","since_admission":true,"target":2}]})"));
	DB.Send(TEXT("fresh"),Ore);
	// Pin more than a retention window behind the original cursor. After draining,
	// only the finished career objective needs the oldest, now trimmed records.
	const auto Other=Batch(TEXT(R"({"do":"rule_emit","event":"other"})"),50);
	for (int32 I=0; I<10; ++I)
		if (!DB.Send(*(TEXT("other_")+LexToString(I)),*Other).bAccepted) return false;
	auto Count=[](FJsonObject& View,const TCHAR* Id)
	{
		return Int(Ensure(Ensure(View,TEXT("steps")),Id),TEXT("count"),-1);
	};
	const auto First=Parse(DB.Send(TEXT("page"),TEXT(R"({"do":"quest_advance","run":"mine","limit":9})")).Output);
	TestTrue(TEXT("Opening still backfilling"),Bool(*First,TEXT("backfilling")));
	TestEqual(TEXT("Pinned records still count"),Count(*First,TEXT("career")),int64(9));
	TestEqual(TEXT("New work untouched"),Count(*First,TEXT("order")),int64(0));
	if (!DB.Reopen()) return false;
	const TCHAR* Read=TEXT(R"({"do":"quest_advance","run":"mine","limit":128})");
	auto View=First;
	for (int32 I=0; I<5; ++I) View=Parse(DB.Send(*(TEXT("drain_")+LexToString(I)),Read).Output);
	TestEqual(TEXT("Retroactive attempt finalized"),Count(*View,TEXT("career")),int64(10));
	TestEqual(TEXT("Only one post-cutover event"),Count(*View,TEXT("order")),int64(1));
	const int64 Through=Int(*View,TEXT("cursor"));
	TestTrue(TEXT("More than ordinary retention consumed"),Through>512 && Through<532);
	DB.Send(TEXT("unavailable"),TEXT(R"({"do":"quest_start","quest_id":"late","run":"late","after":0,"steps":[
		{"quest_step_id":"other","event":"ore"}]})"),0,TEXT("history_unavailable"));
	for (int32 I=0; I<4; ++I)
	{
		const auto Recount=FString::Printf(TEXT(R"({"do":"quest_recount","run":"mine","revision":%lld,"limit":128})"),Int(*View,TEXT("revision")));
		View=Parse(DB.Send(*(TEXT("recount_")+LexToString(I)),*Recount).Output);
		if (!I)
		{
			TestEqual(TEXT("Live recount starts at the admission boundary"),Int(*View,TEXT("recount_cursor")),int64(148));
			if (!DB.Reopen()) return false;
		}
		TestEqual(TEXT("No count change during repair"),Count(*View,TEXT("order")),int64(1));
	}
	TestEqual(TEXT("Recount committed"),Int(*View,TEXT("recounted_through")),Through);
	DB.Send(TEXT("next"),Ore);
	const auto Final=Parse(DB.Send(TEXT("finish"),Read).Output);
	TestEqual(TEXT("Second new event completes"),Str(*Final,TEXT("status")),FString(TEXT("done")));

	DB.Send(TEXT("expiring"),TEXT(R"({"do":"quest_start","quest_id":"daily","run":"job","repeats":"always",
		"rest":20,"failure_rest":0,"deadline":1,"steps":[{"quest_step_id":"make","event":"make"}]})"));
	const auto Timeout=Parse(DB.Send(TEXT("expiry"),TEXT(R"({"do":"quest_advance","run":"job"})"),2).Output);
	TestEqual(TEXT("Job expired"),Str(*Timeout,TEXT("status")),FString(TEXT("failed")));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("retry"),TEXT(R"({"do":"quest_start","quest_id":"daily","run":"retry","repeats":"always",
		"rest":20,"failure_rest":0,"steps":[{"quest_step_id":"make","event":"make"}]})"),2);
	DB.Send(TEXT("made"),TEXT(R"({"do":"rule_emit","event":"make"})"),3);
	DB.Send(TEXT("deliver"),TEXT(R"({"do":"quest_advance","run":"retry"})"),3);
	const auto* NewJob=TEXT(R"({"do":"quest_start","quest_id":"daily","run":"later","steps":[{"quest_step_id":"make","event":"make"}]})");
	DB.Send(TEXT("early"),NewJob,22,TEXT("quest_cooldown"));
	DB.Send(TEXT("ready"),NewJob,23);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsTrackerWorldSwitchTest, "UnrealExtendedSQLGameplay.Quests.TrackerWorldSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsTrackerWorldSwitchTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Visitor=[&](const TCHAR* Key,const TCHAR* Plan,bool bHome=false,bool bResolved=false,const TCHAR* Refusal=TEXT(""))
	{
		FESGRequest R;
		R.Issuer=TEXT("bob");
		R.Scope=bHome ? TEXT("home") : TEXT("test_world");
		R.Request=Key;
		if (bResolved)
		{
			R.Input=TEXT(R"({"verb":"refresh","version":1})");
			R.Resolve=[Body=FString(Plan)](const FJsonObject&,const FJsonObject&)->TSharedPtr<FJsonObject>{ return Parse(Body); };
		}
		else R.Input=Plan;
		auto Reply=DB.Run(R);
		TestTrue(FString(Key)+TEXT(" ")+Reply.Reason,Reply.bTerminal && Reply.bAccepted==!*Refusal && Reply.Reason==Refusal);
		return Parse(Reply.Output);
	};
	const auto* Publish=TEXT(R"({"do":"quest_publish","travel":1,"revision":0,"locations":{"alpha":"dock","beta":"mill"}})");
	const auto* Tracker=TEXT(R"({"do":"quest_tracker","travel":1,"after":0})");
	const auto* Step=TEXT(R"({"do":"quest_advance","run":"board"})");
	Visitor(TEXT("admit"),TEXT(R"({"do":"quest_start","run":"board","quest_id":"local","steps":[
		{"quest_step_id":"home","event":"home","poi":"porch"}]})"),true);
	Visitor(TEXT("follow"),TEXT(R"({"do":"quest_track","run":"board"})"),true);
	Visitor(TEXT("first"),Publish,true);
	DB.Send(TEXT("admit"),TEXT(R"({"do":"quest_start","run":"board","quest_id":"travel","share":true,
		"members":["bob"],"roles":{"guide":"alpha"},"replaceable":["guide"],"allow_roster_change":true,
		"steps":[{"quest_step_id":"trip","event":"arrive","show_role":"guide","actor_role":"guide"},
			{"quest_step_id":"secret","event":"secret","hidden":true,"optional":true}]})"));
	DB.Send(TEXT("follow"),TEXT(R"({"do":"quest_track","run":"board","shared":true})"));
	DB.Send(TEXT("p"),TEXT(R"({"do":"quest_start","run":"personal","quest_id":"other","steps":[
		{"quest_step_id":"secret","event":"secret"}]})"));
	Visitor(TEXT("forgery"),TEXT(R"({"do":"quest_start","owner":"alice","quest_id":"fake","run":"fake",
		"steps":[{"quest_step_id":"fake","event":"arrive"}]})"),false,true,TEXT("quest_private"));
	Visitor(TEXT("probe"),TEXT(R"({"do":"quest_advance","run":"personal"})"),false,true,TEXT("quest_private"));
	const auto Abroad=Visitor(TEXT("first"),Publish);
	TestTrue(TEXT("Host location only"),Ensure(*Abroad,TEXT("markers")).HasField(TEXT("dock")) &&
		!Json(*Abroad).Contains(TEXT("porch")) && !Json(*Abroad).Contains(TEXT("secret")));
	const auto Progress=Visitor(TEXT("advance"),Step,false,true);
	TestFalse(TEXT("No authority cursor in a guest reply"),Progress->HasField(TEXT("cursor")) || Progress->HasField(TEXT("opening")));
	const auto Change=FString::Printf(TEXT(R"({"do":"quest_change","run":"board","revision":%lld,"roles":{"guide":"beta"}})"),Int(*Progress,TEXT("revision")));
	DB.Send(TEXT("transfer"),*Change);
	if (!DB.Reopen()) return false;
	const auto Assigned=Visitor(TEXT("assigned"),Tracker,false,true);
	auto& Points=Ensure(*Assigned,TEXT("markers"));
	TestTrue(TEXT("Show the replacement only"),Points.Values.Num()==1 && Points.HasField(TEXT("mill")));
	const auto* Arrived=TEXT(R"({"do":"rule_emit","event":"arrive"})");
	DB.Send(TEXT("stale"),Arrived,0,TEXT(""),TEXT("alpha"));
	TestEqual(TEXT("Former guide cannot finish"),Str(*Parse(DB.Send(TEXT("old"),Step).Output),TEXT("status")),FString(TEXT("active")));
	DB.Send(TEXT("arrived"),Arrived,0,TEXT(""),TEXT("beta"));
	DB.Send(TEXT("finish"),Step);
	const auto Cue=Visitor(TEXT("completed"),Tracker,false,true);
	TestTrue(TEXT("One authorized cue"),Ensure(*Cue,TEXT("feedback")).Values.Num()==1 &&
		Ensure(*Cue,TEXT("feedback")).HasField(TEXT("board")));
	if (!DB.Reopen()) return false;
	const auto Home=Visitor(TEXT("back"),Tracker,true,true);
	TestTrue(TEXT("Personal tracker restored"),Str(*Home,TEXT("scope"))==TEXT("home") &&
		Ensure(*Home,TEXT("markers")).HasField(TEXT("porch")) && !Home->HasField(TEXT("feedback")));
	const auto Back=Visitor(TEXT("again"),TEXT(R"({"do":"quest_publish","travel":2,"revision":1,"after":0})"));
	TestTrue(TEXT("Silent baseline on rejoin"),!Back->HasField(TEXT("feedback")) && Ensure(*Back,TEXT("markers")).Values.IsEmpty());
	Visitor(TEXT("delayed"),Tracker,false,true,TEXT("stale_guidance"));
	return true;
}
#endif
