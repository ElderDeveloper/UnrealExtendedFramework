// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGOpening.h"
#include "ESGRetention.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGWorld.h"
#include "ESGWorldFixture.h"
#include "Misc/ScopeExit.h"

namespace ESG::Tests
{
	// A feature whose next version gives everybody in a town a hat, one row each. It also keeps old letters.
	static bool TownPeople(FESGContext& C, const FJsonObject& A)
	{
		auto& People = Ensure(C.State(TEXT("probe_town")),TEXT("people"));
		for (int64 I = 0; I < Int(A,TEXT("people")); ++I) Ensure(People,FString::Printf(TEXT("p_%lld"),I)).SetNumberField(TEXT("age"),30);
		for (int64 I = 0; I < Int(A,TEXT("letters")); ++I) Ensure(Ensure(C.State(TEXT("probe_town")),TEXT("letters")),FString::Printf(TEXT("l_%lld"),I)).SetNumberField(TEXT("closed_at"),double(C.Now));
		return true;
	}
	static void TownOpen(FESGContext& C, int64& Budget, bool& bMore)
	{
		const auto* Town = Obj(*C.Root,TEXT("probe_town"));
		const auto* People = Town ? Obj(*Town,TEXT("people")) : nullptr;
		if (!People) return;
		for (const FString& Name : World::SortedKeys(*People))
		{
			const auto* Now = Obj(*C.Root,TEXT("probe_town"));
			if (const auto* Hats = Obj(*Now,TEXT("hats")); Hats && Hats->HasField(Name)) continue;
			if (Budget <= 0) { bMore = true; return; }
			--Budget;
			Ensure(Ensure(C.State(TEXT("probe_town")),TEXT("hats")),Name).SetStringField(TEXT("color"),TEXT("red"));
		}
	}
	static void TownPrune(FESGContext& C, int64 Before, Retention::FBudget& Budget)
	{
		Retention::Drop(C,TEXT("probe_town"),TEXT("letters"),Budget,[&](const FString&, const FJsonObject& Row) { return Retention::Ended(Row,Before); });
	}
	/** Finds work for ever and never gets anywhere. */
	static void MazeOpen(FESGContext& C, int64& Budget, bool& bMore) { if (Obj(*C.Root,TEXT("probe_town"))) bMore = true; }
	struct FTown
	{
		explicit FTown(bool bMaze = false)
		{
			FESGContext::Register(TEXT("probe_town"),TEXT("probe_people"),&TownPeople,TEXT("people:int letters:int"));
			Opening::Register(TEXT("probe_town"),&TownOpen);
			Retention::Register(TEXT("probe_town"),&TownPrune);
			if (bMaze) Opening::Register(TEXT("probe_maze"),&MazeOpen);
		}
		~FTown()
		{
			Opening::Unregister(TEXT("probe_maze"));
			Retention::Unregister(TEXT("probe_town"));
			Opening::Unregister(TEXT("probe_town"));
			FESGContext::Unregister(TEXT("probe_town"));
		}
	};
	static int64 RowsOf(FSQLFixture& Sql, const TCHAR* Family)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("rows_") + LexToString(++Sql.Looks);
		R.Now = 1000000000;
		R.bPreview = true;
		R.Input = TEXT(R"({"do":"rule_usage"})");
		const auto Answer = Parse(Sql.Run(R).Output);
		return !*Family ? Int(*Answer,TEXT("value")) : Obj(*Answer,TEXT("families")) ? Int(*Obj(*Answer,TEXT("families")),Family) : -1;
	}
	/** Finished offers. They leave when the host lets them. */
	static void Fill(FSQLFixture& Sql, int32 Offers, int32 People, int32 Letters)
	{
		for (int32 Done = 0; Done < Offers;)
		{
			FString Steps;
			for (int32 End = FMath::Min(Offers,Done + 60); Done < End; ++Done)
				Steps += FString::Printf(TEXT(R"({"do":"rule_quote","quote":"q_%d","revision":0,"expires":50,"parties":["alice"],"settle":[{"do":"rule_change","key":"sold","amount":1}]},{"do":"rule_consent","quote":"q_%d","revision":1},)"),Done,Done);
			Sql.Send(*(TEXT("offers_") + LexToString(Done)),*(TEXT("{\"do\":[") + Steps.LeftChop(1) + TEXT("]}")),1);
		}
		Sql.Send(TEXT("people"),*FString::Printf(TEXT(R"({"do":[{"do":"probe_people","people":%d,"letters":%d},{"do":"rule_schedule","job":"bread","due":40,"actions":[{"do":"rule_change","key":"bread","amount":1}]}]})"),People,Letters),1);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFullWorldTest, "UnrealExtendedSQLGameplay.Rules.FullWorldOpens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGFullWorldTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FTown Town;
	auto Problems = [](const FString& Report)
	{
		TArray<FString> Out;
		const auto Data = Parse(Report);
		for (const auto& Problem : Arr(*Data,TEXT("problems"))) Out.Add(Str(*Problem->AsObject(),TEXT("feature")) + TEXT(" ") + Str(*Problem->AsObject(),TEXT("reason")));
		return FString::Join(Out,TEXT(", "));
	};
	auto Watch = [&](Tests::FSQLFixture& Sql, TArray<FString>& Reports, int64 Keep)
	{
		auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
		Alarm->KeepFinishedMs = Keep;
		Alarm->OnOpened.AddLambda([&Reports](const FESGResult& Result) { Reports.Add(Result.Output); });
		Alarm->OnWake.AddLambda([this](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) AddError(TEXT("The alarm of ") + Feature + TEXT(" reports ") + Result.Reason); });
		return Alarm;
	};
	// Two hundred people and 240 offers with their events, or 750 letters. That leaves room for some of the hats.
	auto Database = [&](Tests::FSQLFixture& Sql) { Sql.Profile.Limits.MaxRows = 1060; return Sql.Open(); };
	{
		// The host has not allowed any cleaning. The world opens without what does not fit, and says so.
		Tests::FSQLFixture Sql(*this);
		if (!Database(Sql)) return false;
		Tests::Fill(Sql,240,200,0);
		TArray<FString> Reports;
		auto Alarm = Watch(Sql,Reports,0);
		if (!Sql.Until(TEXT("It opens"),[&] { return Alarm->IsOpen(); })) return false;
		TestEqual(TEXT("The report"),Problems(Reports[0]),FString(TEXT("probe_town scope_too_large")));
		const int64 Hats = Tests::RowsOf(Sql,TEXT("probe_town/hats"));
		TestTrue(FString::Printf(TEXT("%lld hats, as many as there was room for"),Hats),Hats > 0 && Hats < 200);
		Sql.Db->SetWorldTimeUs(41000);
		Sql.Until(TEXT("The clock runs"),[&] { return Sql.Value(TEXT("bread")) == 1; });
		// Whoever makes room is welcome, whoever needs more is not.
		FESGRequest More;
		More.Scope = TEXT("test_world");
		More.Issuer = TEXT("alice");
		More.Request = TEXT("more");
		More.Now = 41;
		More.Input = TEXT(R"({"do":"probe_people","people":240,"letters":0})");
		TestEqual(TEXT("No room for more people"),Sql.Run(More).Reason,FString(TEXT("scope_too_large")));
		Sql.Send(TEXT("clean"),TEXT(R"({"do":"rule_prune","before":41,"limit":200})"),41);
		TestEqual(TEXT("The host can clean"),Tests::RowsOf(Sql,TEXT("rules/quotes")),int64(40));
		Alarm.Reset();
	}
	{
		// The host allows it. The finished offers leave while the world opens, and everybody gets a hat.
		Tests::FSQLFixture Sql(*this);
		if (!Database(Sql)) return false;
		Tests::Fill(Sql,240,200,0);
		Sql.Db->SetWorldTimeUs(30000);
		TArray<FString> Reports;
		auto Alarm = Watch(Sql,Reports,5);
		if (!Sql.Until(TEXT("It opens"),[&] { return Alarm->IsOpen(); })) return false;
		TestTrue(TEXT("Nothing to report ") + Problems(Reports[0]),Reports.Num() == 1 && Problems(Reports[0]).IsEmpty());
		TestTrue(TEXT("Two hundred hats"),Tests::RowsOf(Sql,TEXT("probe_town/hats")) == 200 && Tests::RowsOf(Sql,TEXT("rules/quotes")) < 240);
		Alarm.Reset();
	}
	{
		// The room is taken by old letters of the feature that wants to open. They leave when it is open, and it gets a second chance.
		Tests::FSQLFixture Sql(*this);
		if (!Database(Sql)) return false;
		Tests::Fill(Sql,0,200,750);
		Sql.Db->SetWorldTimeUs(30000);
		TArray<FString> Reports;
		auto Alarm = Watch(Sql,Reports,5);
		if (!Sql.Until(TEXT("It opens twice"),[&] { return Reports.Num() == 2 && Alarm->IsOpen(); })) return false;
		TestTrue(TEXT("First without the hats, then with them ") + Problems(Reports[0]) + TEXT(" / ") + Problems(Reports.Last()),
			Reports.Num() == 2 && Problems(Reports[0]) == TEXT("probe_town scope_too_large") && Problems(Reports[1]).IsEmpty() && !Bool(*Parse(Reports[1]),TEXT("new_host")));
		TestTrue(TEXT("Two hundred hats"),Tests::RowsOf(Sql,TEXT("probe_town/hats")) == 200 && Tests::RowsOf(Sql,TEXT("probe_town/letters")) <= 0);
		Alarm.Reset();
	}
	{
		// The world fills up while it is played. A job that needs a row gets it, although the next quiet cleaning is far away.
		Tests::FSQLFixture Sql(*this);
		if (!Database(Sql)) return false;
		Sql.Send(TEXT("start"),TEXT(R"({"do":"rule_change","key":"n","amount":1})"),1);
		Sql.Db->SetWorldTimeUs(100000);
		TArray<FString> Reports;
		auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
		Alarm->KeepFinishedMs = 5;
		Alarm->OnWake.AddLambda([&Reports](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) Reports.Add(Feature + TEXT(" ") + Result.Reason); });
		if (!Sql.Until(TEXT("It opens"),[&] { return Alarm->IsOpen(); })) return false;
		// The first cleaning finds nothing yet. The next one comes in a minute.
		const double Quiet = FPlatformTime::Seconds() + .3;
		while (FPlatformTime::Seconds() < Quiet) { Sql.Db->Update(); FPlatformProcess::SleepNoStats(.002f); }
		// Letters until nothing more fits, and a baker who has to come at 200.
		Sql.Send(TEXT("job"),TEXT(R"({"do":"rule_schedule","job":"baker","due":200,"actions":[{"do":"probe_people","people":40,"letters":0}]})"),100);
		const int64 Room = 1060 - 16 - Tests::RowsOf(Sql,TEXT(""));
		Sql.Send(TEXT("letters"),*FString::Printf(TEXT(R"({"do":"probe_people","people":0,"letters":%lld})"),Room - 20),100);
		const double Before = FPlatformTime::Seconds();
		Sql.Db->SetWorldTimeUs(200000);
		Sql.Until(TEXT("The baker comes"),[&] { return Alarm->NextDue() == -1; });
		TestTrue(TEXT("Without a minute of waiting ") + FString::Join(Reports,TEXT(", ")),FPlatformTime::Seconds() - Before < 20 && Tests::RowsOf(Sql,TEXT("probe_town/people")) == 40);
		Alarm.Reset();
	}
	// By hand, without an alarm.
	Tests::FSQLFixture Sql(*this);
	if (!Database(Sql)) return false;
	Tests::Fill(Sql,240,200,3);
	auto Try = [&](const TCHAR* Plan, int64 Now)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("host");
		R.Request = TEXT("try_") + LexToString(++Sql.Looks);
		R.Now = Now;
		R.Input = Plan;
		return Sql.Run(R);
	};
	const TCHAR* Page = TEXT(R"({"do":"rule_open","session":"monday","limit":32})");
	const TCHAR* Smallest = TEXT(R"({"do":"rule_open","session":"monday","limit":1})");
	auto Pages = [&](int64 Now) { for (const TCHAR* Plan : {Page,Smallest}) for (int32 I = 0; I < 40 && Try(Plan,Now).bAccepted; ++I) {} };
	Pages(2);
	TestEqual(TEXT("The smallest page does not fit"),Try(Smallest,2).Reason,FString(TEXT("scope_too_large")));
	const auto Begun = Try(TEXT(R"({"do":"rule_open","session":"monday","limit":0})"),2);
	TestTrue(TEXT("One without work always does"),Begun.bAccepted && Bool(*Parse(Begun.Output),TEXT("more")) && Str(*Parse(Begun.Output),TEXT("feature")) == TEXT("probe_town"));
	TestEqual(TEXT("Nobody plays yet"),Try(TEXT(R"({"do":"rule_change","key":"n","amount":1})"),2).Reason,FString(TEXT("world_not_ready")));
	TestTrue(TEXT("The host may look and clean"),Try(TEXT(R"({"do":"rule_usage"})"),2).bAccepted && Try(TEXT(R"({"do":"rule_prune","before":2,"limit":50})"),3).bAccepted);
	TestTrue(TEXT("There is room again"),Try(Page,3).bAccepted);
	TestEqual(TEXT("Nobody touches the letters before the town has opened"),Tests::RowsOf(Sql,TEXT("probe_town/letters")),int64(3));
	Pages(3);
	const auto Last = Try(TEXT(R"({"do":"rule_open","session":"monday","limit":1,"give_up":"scope_too_large"})"),3);
	TestTrue(TEXT("Open without the rest ") + Last.Reason,Last.bAccepted && !Bool(*Parse(Last.Output),TEXT("more")) && Problems(Last.Output) == TEXT("probe_town scope_too_large"));
	TestTrue(TEXT("Everybody plays"),Try(TEXT(R"({"do":"rule_change","key":"sold","amount":1})"),3).bAccepted);
	TestTrue(TEXT("Now they leave"),Try(TEXT(R"({"do":"rule_prune","before":3,"feature":"probe_town"})"),3).bAccepted && Tests::RowsOf(Sql,TEXT("probe_town/letters")) <= 0);
	// A save of an earlier build may be full to the last row. Not even the event of the opening has a place then.
	Sql.Profile.Limits.MaxRows = int32(Tests::RowsOf(Sql,TEXT("")));
	if (!Sql.Reopen()) return false;
	TestEqual(TEXT("No ordinary page fits"),Try(TEXT(R"({"do":"rule_open","session":"tuesday","limit":1})"),4).Reason,FString(TEXT("scope_too_large")));
	FESGResult Opened;
	for (int32 I = 0; I < 40; ++I)
	{
		Opened = Try(TEXT(R"({"do":"rule_open","session":"tuesday","limit":1,"give_up":"scope_too_large"})"),4);
		if (!Opened.bAccepted || !Bool(*Parse(Opened.Output),TEXT("more"))) break;
	}
	TestTrue(TEXT("It opens all the same ") + Opened.Reason,Opened.bAccepted && Str(*Parse(Opened.Output),TEXT("status")) == TEXT("open"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEndlessOpeningTest, "UnrealExtendedSQLGameplay.Rules.EndlessOpening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEndlessOpeningTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FTown Town(true);
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":"probe_people","people":3,"letters":0})"));
	T.Execute(TEXT(R"({"do":"rule_open","session":"monday"})"));
	TestTrue(TEXT("Somebody is not ready"),Bool(*T.Result,TEXT("more")) && Str(*T.Result,TEXT("feature")) == TEXT("probe_maze"));
	// Many pages later.
	Ensure(Ensure(Ensure(*T.State,TEXT("rules")),TEXT("sessions")),TEXT("current")).SetNumberField(TEXT("work"),65535);
	T.Execute(TEXT(R"({"do":"rule_open","session":"monday"})"));
	const auto& Found = Arr(*T.Result,TEXT("problems"));
	TestTrue(TEXT("The world opens without it"),!Bool(*T.Result,TEXT("more")) && Found.Num() == 1 && Str(*Found[0]->AsObject(),TEXT("feature")) == TEXT("probe_maze") && Str(*Found[0]->AsObject(),TEXT("reason")) == TEXT("no_end"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGUndatedTest, "UnrealExtendedSQLGameplay.Rules.UndatedRecords",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGUndatedTest::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	// What the first release has left behind: finished and open work side by side, and never a time.
	T.State = Parse(TEXT(R"({"rules":{
		"quotes":{"sold":{"closed":"settled","revision":1},"open":{"revision":1,"expires":900000,"writer":"alice","consent":{"bo":false},"settle":[],"release":[]}},
		"debts":{"paid":{"debt":"paid","owner":"alice","beneficiary":"bank","asset":"gold","balance":0,"due":0},"rent":{"debt":"rent","owner":"alice","beneficiary":"bank","asset":"gold","balance":5,"due":0}},
		"allocations":{"week_1":{"asset":"gold","gross":50,"income":"week_1","net":25,"owner":"alice","payments":{}}},
		"outbox":{"sent":{"attempt":1,"delivery":"sent","payload":{},"status":"sent"},"lost":{"attempt":1,"delivery":"lost","payload":{},"status":"unresolved"}},
		"pages":{"done":{"committed":1,"more":false,"owner":"alice","source":"r","through":1,"total":1},"half":{"committed":1,"more":true,"owner":"alice","source":"r","through":1,"total":2}},
		"jobs":{"bread":{"job":"bread","line":"oven","clock":"world","status":"running","due":900000,"generation":3,"sequence":1,"issuer":"alice","plan":{"job":"bread","actions":[{"do":"rule_change","key":"n","amount":1}]},"admitted":0,"duration":900000,"units":1,"interval":0,"priority":0}},
		"job_generations":{"bread":3,"cake":7},
		"lines":{"oven":{"capacity":4,"clock":"world","generation":1,"lanes":1},"cold":{"capacity":4,"clock":"world","generation":1,"lanes":1}},
		"enqueue":1}})"));
	auto Left = [&](const TCHAR* Family)
	{
		const auto* Rows = Obj(*Obj(*T.State,TEXT("rules")),Family);
		return Rows ? FString::Join(World::SortedKeys(*Rows),TEXT(" ")) : FString();
	};
	T.Execute(TEXT(R"({"do":"rule_prune","before":900})"),1000);
	TestEqual(TEXT("Their time begins when somebody first looks"),Int(*T.Result,TEXT("count")),int64(0));
	T.Execute(TEXT(R"({"do":"rule_prune","before":1000})"),2000);
	TestEqual(TEXT("Not before that"),Int(*T.Result,TEXT("count")),int64(0));
	T.Execute(TEXT(R"({"do":"rule_prune","before":1001})"),2000);
	TestEqual(TEXT("Everything that is over"),Int(*T.Result,TEXT("count")),int64(7));
	TestEqual(TEXT("Open work stays"),Left(TEXT("quotes")) + Left(TEXT("debts")) + Left(TEXT("allocations")) + Left(TEXT("outbox")) + Left(TEXT("pages")) + Left(TEXT("job_generations")) + Left(TEXT("lines")),
		FString(TEXT("openrentlosthalfbreadoven")));
	T.Execute(TEXT(R"({"do":"rule_prune","before":1001})"),2000);
	TestFalse(TEXT("Nothing is left to remember"),Obj(*T.State,TEXT("rules"))->HasField(TEXT("undated")));
	return true;
}

namespace ESG::Tests
{
	// Baking has to wait until the fire is lit, and says so.
	static bool Kitchen(FESGContext& C, const FJsonObject&)
	{
		auto& State = C.State(TEXT("probe_kitchen"));
		const bool bFire = C.Operation == TEXT("probe_fire");
		if (!bFire && !Bool(State,TEXT("fire"))) return C.Fail(TEXT("alarm_first"));
		State.SetBoolField(bFire ? TEXT("fire") : TEXT("bread"),true);
		return true;
	}
	static int64 KitchenDue(const FJsonObject& Root, const TCHAR* What, int64 At)
	{
		const auto* State = Obj(Root,TEXT("probe_kitchen"));
		return State && !Bool(*State,What) ? At : -1;
	}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGOthersFirstTest, "UnrealExtendedSQLGameplay.Rules.OthersFirst",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGOthersFirstTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext::Register(TEXT("probe_kitchen"),TEXT("probe_bake"),&Tests::Kitchen,TEXT(""));
	FESGContext::Register(TEXT("probe_kitchen"),TEXT("probe_fire"),&Tests::Kitchen,TEXT(""));
	FESGContext::Register(TEXT("probe_kitchen"),TEXT("probe_kitchen_open"),[](FESGContext& C, const FJsonObject&) { C.State(TEXT("probe_kitchen")).SetBoolField(TEXT("open"),true); return true; },TEXT(""));
	FESGAlarmSource Bake, Fire;
	Bake.Next = [](const FJsonObject& Root, int64) { return Tests::KitchenDue(Root,TEXT("bread"),5); };
	Bake.Plan = [](int32) { return FString(TEXT(R"({"do":"probe_bake"})")); };
	Fire.Next = [](const FJsonObject& Root, int64) { return Tests::KitchenDue(Root,TEXT("fire"),8); };
	Fire.Plan = [](int32) { return FString(TEXT(R"({"do":"probe_fire"})")); };
	Bake.bReadsOthers = Fire.bReadsOthers = true;
	RegisterAlarm(TEXT("probe_oven"),Fire);
	// Once a feature bakes and refuses, and once a job does it. Its wake is accepted and says why it has done nothing.
	for (const bool bJob : {false,true})
	{
		Tests::FSQLFixture Sql(*this);
		if (!Sql.Open()) break;
		if (!bJob) RegisterAlarm(TEXT("probe_bakery"),Bake);
		ON_SCOPE_EXIT { if (!bJob) UnregisterAlarm(TEXT("probe_bakery")); };
		Sql.Send(TEXT("open"),TEXT(R"({"do":"probe_kitchen_open"})"));
		if (bJob) Sql.Send(TEXT("plan"),TEXT(R"({"do":"rule_schedule","job":"bread","due":5,"actions":[{"do":"probe_bake"}]})"));
		auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
		TArray<FString> Woken;
		Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { Woken.Add(Feature + (Result.bAccepted ? TEXT("") : TEXT(" ") + Result.Reason)); });
		Sql.Until(TEXT("The scope opens"),[&] { return Alarm->IsOpen(); });
		Sql.Db->SetWorldTimeUs(6000);
		// Nobody else is due yet. The bread is tried again now and then, like any other work that cannot be done.
		const double End = FPlatformTime::Seconds() + .3;
		while (FPlatformTime::Seconds() < End) { Sql.Db->Update(); FPlatformProcess::SleepNoStats(.002f); }
		TestTrue(TEXT("Waiting is no failure to report"),Woken.IsEmpty());
		const double Before = FPlatformTime::Seconds();
		Sql.Db->SetWorldTimeUs(10000);
		Sql.Until(TEXT("Both are done"),[&] { return Alarm->NextDue() == -1; });
		TestTrue(TEXT("The fire goes first ") + FString::Join(Woken,TEXT(", ")),Woken == TArray<FString>{TEXT("probe_oven"),bJob ? TEXT("rules") : TEXT("probe_bakery")});
		AddInfo(FString::Printf(TEXT("%.0f ms"),(FPlatformTime::Seconds() - Before) * 1000));
		Alarm.Reset();
	}
	UnregisterAlarm(TEXT("probe_oven"));
	FESGContext::Unregister(TEXT("probe_kitchen"));
	return true;
}
#endif
