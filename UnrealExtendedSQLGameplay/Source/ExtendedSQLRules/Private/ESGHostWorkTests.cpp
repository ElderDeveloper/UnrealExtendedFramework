// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGLive.h"
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGWorld.h"
#include "ESGWorldFixture.h"
#include "Misc/ScopeExit.h"

namespace ESG::Tests
{
	static bool Until(FAutomationTestBase&, FSQLFixture& Sql, const TCHAR* What, TFunctionRef<bool()> Done) { return Sql.Until(What,Done); }
	static int64 Value(FSQLFixture& Sql, const TCHAR* Key, const TCHAR* Owner = TEXT("alice")) { return Sql.Value(Key,Owner); }

	// A small feature of a project, as another module would register it.
	static int32 Opened = 0;
	static bool ProbeAdd(FESGContext& C, const FJsonObject& A)
	{
		if (!Id(Str(A,TEXT("row")))) return C.Fail(TEXT("invalid_row"));
		const auto* Work = Obj(*C.Root,TEXT("probe_work"));
		const auto* Rows = Work ? Obj(*Work,TEXT("rows")) : nullptr;
		if (Rows && Rows->HasField(Str(A,TEXT("row")))) C.Output->SetBoolField(TEXT("duplicate"),true);
		auto& Row = Ensure(Ensure(C.State(TEXT("probe_work")),TEXT("rows")),Str(A,TEXT("row")));
		Row.SetNumberField(TEXT("due"),double(Int(A,TEXT("due"))));
		if (A.HasField(TEXT("weight"))) Row.SetNumberField(TEXT("weight"),double(Int(A,TEXT("weight"))));
		return true;
	}
	/** Work of a known size: so many rows, new or written again. */
	static void ProbeWrite(FESGContext& C, const FString& Name, int64 Count)
	{
		auto& Store = Ensure(C.State(TEXT("probe_work")),TEXT("store"));
		for (int64 I = 0; I < Count; ++I)
		{
			auto& Row = Ensure(Store,FString::Printf(TEXT("%s_%lld"),*Name,I));
			Row.SetNumberField(TEXT("written"),double(Int(Row,TEXT("written")) + 1));
		}
	}
	static bool ProbeFill(FESGContext& C, const FJsonObject& A)
	{
		ProbeWrite(C,Str(A,TEXT("name")),Int(A,TEXT("rows")));
		return true;
	}
	static bool ProbeSettle(FESGContext& C, const FJsonObject& A)
	{
		const auto* Work = Obj(*C.Root,TEXT("probe_work"));
		const auto* Rows = Work ? Obj(*Work,TEXT("rows")) : nullptr;
		int64 Left = Int(A,TEXT("limit"));
		if (Rows)
			for (const FString& Key : World::SortedKeys(*Rows))
			{
				const auto* Row = Obj(*Obj(*Obj(*C.Root,TEXT("probe_work")),TEXT("rows")),Key);
				if (Int(*Row,TEXT("due"),-1) < 0 || Int(*Row,TEXT("due")) > C.Now || Left-- <= 0) continue;
				const int64 Weight = Int(*Row,TEXT("weight"));
				Ensure(Ensure(C.State(TEXT("probe_work")),TEXT("rows")),Key).RemoveField(TEXT("due"));
				if (Weight) ProbeWrite(C,Key,Weight);
				FJsonObject Note;
				Note.SetStringField(TEXT("row"),Key);
				C.Emit(TEXT("probe_settled"),Note);
			}
		return C.Error.IsEmpty();
	}
	static int64 ProbeNext(const FJsonObject& Root, int64)
	{
		int64 First = -1;
		if (const auto* Rows = Obj(*Obj(Root,TEXT("probe_work")),TEXT("rows")))
			for (const auto& Pair : Rows->Values)
				if (const int64 Due = Int(*Pair.Value->AsObject(),TEXT("due"),-1); Due >= 0 && (First < 0 || Due < First)) First = Due;
		return First;
	}
	static void ProbeOpen(FESGContext& C, int64& Budget, bool& bMore)
	{
		// Three pieces of work, one per page of the smallest budget.
		auto& Work = C.State(TEXT("probe_work"));
		const FString Now = Opening::Session(C);
		if (Str(Work,TEXT("session")) != Now) { Work.SetStringField(TEXT("session"),Now); Work.SetNumberField(TEXT("opened"),0); }
		while (Budget > 0 && Int(Work,TEXT("opened")) < 3) { --Budget; Work.SetNumberField(TEXT("opened"),Int(Work,TEXT("opened")) + 1); }
		bMore = Int(Work,TEXT("opened")) < 3;
		if (!bMore) { ++Opened; Opening::Report(C,TEXT("probe_work/rows/old"),TEXT("no_owner")); }
	}
	static bool ProbeFollow(FESGContext& C)
	{
		const auto* Facts = Obj(*Obj(*C.Root,TEXT("rules")),TEXT("facts"));
		const int64 Total = Facts && Obj(*Facts,TEXT("alice")) ? Int(*Obj(*Facts,TEXT("alice")),TEXT("gold")) : 0;
		if (Total > 100) return C.Fail(TEXT("too_much"));
		C.State(TEXT("probe_work")).SetNumberField(TEXT("mirror"),double(Total));
		return true;
	}
	/** Follows every feature and keeps what the last change has replaced. */
	static bool ProbeAny(FESGContext& C)
	{
		// Compare the content. The strict mode works on a copy, where every row lies somewhere else.
		if (!C.Found) return true;
		auto Gold = [](const FJsonObject& Root)
		{
			const auto* Rules = Obj(Root,TEXT("rules"));
			const auto* Facts = Rules ? Obj(*Rules,TEXT("facts")) : nullptr;
			return Facts && Obj(*Facts,TEXT("alice")) ? Int(*Obj(*Facts,TEXT("alice")),TEXT("gold")) : 0;
		};
		if (Gold(*C.Found) == Gold(*C.Root)) return true;
		C.State(TEXT("probe_any")).SetNumberField(TEXT("before"),double(Gold(*C.Found)));
		return true;
	}
	struct FProbeFeature
	{
		FProbeFeature()
		{
			Opened = 0;
			FESGContext::Register(TEXT("probe_work"),TEXT("probe_add"),&ProbeAdd,TEXT("row:id due:int weight:count? > duplicate:bool?"));
			FESGContext::Register(TEXT("probe_work"),TEXT("probe_fill"),&ProbeFill,TEXT("name:id rows:count"));
			FESGContext::Register(TEXT("probe_work"),TEXT("probe_settle"),&ProbeSettle,TEXT("limit:count"));
			FESGContext::DeclareEvents(TEXT("probe_work"),TEXT("probe_settled:probe"));
			FESGContext::DeclareNames(TEXT("probe_work"),TEXT("tool:probe probe:box"));
			FESGAlarmSource Source;
			Source.Next = &ProbeNext;
			Source.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"probe_settle","limit":%d})"),Limit); };
			RegisterAlarm(TEXT("probe_work"),Source);
			Opening::Register(TEXT("probe_work"),&ProbeOpen);
			FESGFollowUp Follow;
			Follow.Settle = &ProbeFollow;
			Follow.Watches = {TEXT("rules")};
			RegisterFollowUp(TEXT("probe_work"),Follow);
			FESGFollowUp Any;
			Any.Settle = &ProbeAny;
			Any.Watches = {TEXT("*")};
			RegisterFollowUp(TEXT("probe_any"),Any);
		}
		~FProbeFeature()
		{
			UnregisterFollowUp(TEXT("probe_any"));
			UnregisterFollowUp(TEXT("probe_work"));
			Opening::Unregister(TEXT("probe_work"));
			UnregisterAlarm(TEXT("probe_work"));
			FESGContext::Unregister(TEXT("probe_work"));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScopeAlarmTest, "UnrealExtendedSQLGameplay.Rules.ScopeAlarm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGScopeAlarmTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FProbeFeature Probe;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"rule_schedule","job":"blocked","duration":10,"actions":[{"do":"rule_change","key":"never","amount":-1}]},
		{"do":"rule_schedule","job":"bread","duration":20,"actions":[{"do":"rule_change","key":"bread","amount":1}]},
		{"do":"rule_change","key":"silver","amount":5},
		{"do":"rule_quote","quote":"swap","revision":0,"expires":30,"parties":["bo"],"hold":[{"do":"rule_change","key":"silver","amount":-2}],
			"release":[{"do":"rule_change","key":"silver","amount":2}],"settle":[{"do":"rule_change","key":"sold","amount":1}]},
		{"do":"rule_trigger","trigger":"baked","event":"job_finished","revision":0,"holder":"scope","filter":{"job":"bread"},"actions":[{"do":"rule_change","key":"smell","amount":1}]},
		{"do":"probe_add","row":"late","due":25}]})"));
	auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"),TEXT("alarm"),TEXT("rules_1"));
	if (!TestTrue(TEXT("started"),Alarm.IsValid())) return false;
	FString Report;
	Alarm->OnOpened.AddLambda([&](const FESGResult& Result) { Report = Result.Output; });
	TArray<FString> Woken;
	Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { Woken.Add(Feature + (Result.bAccepted ? TEXT("") : TEXT(" ") + Result.Reason)); });
	if (!Tests::Until(*this,Sql,TEXT("The scope opens"),[&] { return Alarm->IsOpen(); })) return false;
	const auto Opened = Parse(Report);
	TestTrue(TEXT("Opened once with a report"),Tests::Opened == Tests::Calls(1) && Str(*Opened,TEXT("status")) == TEXT("open") && Str(*Opened,TEXT("catalog")) == TEXT("rules_1") &&
		Arr(*Opened,TEXT("problems")).Num() == 1 && Str(*Arr(*Opened,TEXT("problems"))[0]->AsObject(),TEXT("feature")) == TEXT("probe_work"));
	Tests::Until(*this,Sql,TEXT("The first deadline"),[&] { return Alarm->NextDue() == 10; });
	TestEqual(TEXT("Nothing before its time"),Woken.Num(),0);
	Sql.Db->SetWorldTimeUs(20000);
	Tests::Until(*this,Sql,TEXT("Sleeps until the next one"),[&] { return Alarm->NextDue() == 25; });
	TestTrue(TEXT("A refused job holds nobody back, the trigger saw the bread"),Tests::Value(Sql,TEXT("bread")) == 1 && Tests::Value(Sql,TEXT("smell")) == 1 && Tests::Value(Sql,TEXT("silver")) == 3);
	Sql.Db->SetWorldTimeUs(40000);
	Tests::Until(*this,Sql,TEXT("Nothing is left"),[&] { return Alarm->NextDue() == -1 && Sql.Db->NumPending() == 0; });
	TestTrue(TEXT("The offer lapsed and another feature settled"),Tests::Value(Sql,TEXT("silver")) == 5 && Woken.Contains(TEXT("probe_work")));
	const auto Rows = [&](const TCHAR* Family) { const auto Scope = Parse(Sql.Send(*(FString(TEXT("usage_")) + Family + LexToString(Sql.Db->GetRevision())),TEXT(R"({"do":"rule_usage"})"),Sql.Db->GetWorldTimeUs() / 1000).Output); return Int(*Obj(*Scope,TEXT("families")),FString(TEXT("rules/")) + Family); };
	TestTrue(TEXT("Finished work is still there"),Rows(TEXT("job_generations")) > 0 && Rows(TEXT("quotes")) == 1);
	Sql.Db->SetWorldTimeUs(100000);
	Alarm->KeepFinishedMs = 5;
	Tests::Until(*this,Sql,TEXT("Finished work leaves by itself"),[&] { return Rows(TEXT("quotes")) == 0; });
	Alarm->KeepFinishedMs = 0;
	Sql.Drain();
	const int64 Quiet = Sql.Db->GetRevision();
	const double End = FPlatformTime::Seconds() + .2;
	while (FPlatformTime::Seconds() < End) { Sql.Db->Update(); FPlatformProcess::SleepNoStats(.002f); }
	TestEqual(TEXT("An idle scope writes nothing"),Sql.Db->GetRevision(),Quiet);
	// Watching again is no new session. New definitions and a reopened world are one.
	const auto Watch = [&](const TCHAR* Catalog, const TCHAR* What)
	{
		if (Alarm) Alarm->Stop();
		Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"),TEXT("alarm"),Catalog);
		Alarm->OnOpened.AddLambda([&](const FESGResult& Result) { Report = Result.Output; });
		Tests::Until(*this,Sql,What,[&] { return Alarm->IsOpen(); });
	};
	Watch(TEXT("rules_1"),TEXT("Opens again"));
	TestEqual(TEXT("The same session"),Tests::Opened,Tests::Calls(1));
	Watch(TEXT("rules_2"),TEXT("Opens with new definitions"));
	TestEqual(TEXT("The features look at their rows again"),Tests::Opened,Tests::Calls(2));
	TestTrue(TEXT("Under the same host, so the players are still there"),!Bool(*Parse(Report),TEXT("new_host")) && Str(*Parse(Report),TEXT("host")) == Str(*Opened,TEXT("host")) && Bool(*Opened,TEXT("new_host")));
	Alarm.Reset();
	if (!Sql.Reopen()) return false;
	Watch(TEXT("rules_2"),TEXT("Opens after a restart"));
	TestTrue(TEXT("A new session at the saved time"),Tests::Opened == Tests::Calls(3) && Sql.Db->GetWorldTimeUs() == 100000 && Bool(*Parse(Report),TEXT("new_host")));
	Alarm.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGOpeningTest, "UnrealExtendedSQLGameplay.Rules.OpenWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGOpeningTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FProbeFeature Probe;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("before"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"));
	auto Page = [&](const TCHAR* Key) { return Parse(Sql.Send(Key,TEXT(R"({"do":"rule_open","session":"monday","limit":1})")).Output); };
	TestTrue(TEXT("First page"),Bool(*Page(TEXT("one")),TEXT("more")));
	FESGRequest Early;
	Early.Scope = TEXT("test_world");
	Early.Issuer = TEXT("alice");
	Early.Request = TEXT("early");
	Early.Input = TEXT(R"({"do":"rule_change","key":"gold","amount":1})");
	const auto Waits = Sql.Run(Early);
	TestTrue(TEXT("Nobody plays in a half opened world"),!Waits.bAccepted && !Waits.bTerminal && Waits.Reason == TEXT("world_not_ready"));
	if (!Sql.Reopen()) return false;
	TestTrue(TEXT("Goes on after a crash"),Bool(*Page(TEXT("two")),TEXT("more")));
	auto Last = Page(TEXT("three"));
	if (Bool(*Last,TEXT("more"))) Last = Page(TEXT("four"));
	TestTrue(TEXT("Open"),!Bool(*Last,TEXT("more")) && Str(*Last,TEXT("status")) == TEXT("open") && Tests::Opened == Tests::Calls(1));
	TestTrue(TEXT("The same request passes now"),Sql.Run(Early).bAccepted);
	return true;
}

// Rare work of the host may be large. Nobody else holds up the queue for long.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGStepBudgetTest, "UnrealExtendedSQLGameplay.Rules.StepBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGStepBudgetTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FProbeFeature Probe;
	enum class ESender { Host, Guest, Page };
	int32 Serial = 0;
	auto Fill = [&](Tests::FSQLFixture& Sql, ESender Sender, const TCHAR* Name, int32 Rows)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("fill_") + LexToString(++Serial);
		R.bTrace = true;
		R.Input = FString::Printf(TEXT(R"({"do":"probe_fill","name":"%s","rows":%d})"),Name,Rows);
		R.bDivisible = Sender == ESender::Page;
		if (Sender == ESender::Guest) R.Resolve = [](const FJsonObject& Input, const FJsonObject&) { return TSharedPtr<FJsonObject>(Clone(Input)); };
		return Sql.Run(R);
	};
	const FString TooLarge = TEXT("plan_too_large");
	{
		Tests::FSQLFixture Sql(*this);
		if (!Sql.Open()) return false;
		const auto Guest = Fill(Sql,ESender::Guest,TEXT("guest"),1500);
		TestTrue(TEXT("A guest keeps to the usual share"),!Guest.bAccepted && !Guest.bTerminal && Guest.Reason == TooLarge);
		TestEqual(TEXT("So does work that can be divided"),Fill(Sql,ESender::Page,TEXT("page"),1500).Reason,TooLarge);
		TestTrue(TEXT("A smaller part passes"),Fill(Sql,ESender::Page,TEXT("page"),300).bAccepted && Fill(Sql,ESender::Guest,TEXT("guest"),300).bAccepted);
		const auto First = Fill(Sql,ESender::Host,TEXT("town"),7400), Again = Fill(Sql,ESender::Host,TEXT("town"),7400);
		TestTrue(TEXT("The host writes a full scope in one commit ") + First.Reason,First.bAccepted && Again.bAccepted && Again.Cost.WriteSteps > PlanSteps);
		AddInfo(FString::Printf(TEXT("7,400 rows: %lld steps for new ones, %lld for changed ones, %.0f ms"),First.Cost.WriteSteps,Again.Cost.WriteSteps,Again.Cost.ElapsedMs));
	}
	{
		// A project that has set a limit of its own keeps it, for everybody.
		Tests::FSQLFixture Sql(*this);
		Sql.Profile.Limits.MaxCommandSteps = 150000;
		if (!Sql.Open()) return false;
		TestTrue(TEXT("Its guests may take all of it"),Fill(Sql,ESender::Guest,TEXT("guest"),1500).bAccepted);
		AddExpectedErrorPlain(TEXT("does not fit into one commit"),EAutomationExpectedErrorFlags::Contains,1);
		TestEqual(TEXT("Its host has no more"),Fill(Sql,ESender::Host,TEXT("town"),6000).Reason,TooLarge);
	}
	// The alarm divides its work until it fits, and gives a single large piece what it needs.
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	FString Work;
	for (int32 I = 0; I < 10; ++I) Work += FString::Printf(TEXT(R"({"do":"probe_add","row":"box_%d","due":10,"weight":400},)"),I);
	Sql.Send(TEXT("work"),*(TEXT("{\"do\":[") + Work + TEXT(R"({"do":"probe_add","row":"crate","due":20,"weight":1500}]})")));
	auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
	TArray<FString> Pages;
	Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { Pages.Add(Result.bAccepted ? LexToString(Result.Events.Num()) : Result.Reason); });
	Tests::Until(*this,Sql,TEXT("The scope opens"),[&] { return Alarm->IsOpen(); });
	Sql.Db->SetWorldTimeUs(10000);
	Tests::Until(*this,Sql,TEXT("Everything of the first moment"),[&] { return Alarm->NextDue() == 20; });
	TestTrue(TEXT("In parts that fit"),Pages.Num() >= 4 && !Pages.Contains(TooLarge));
	const int32 Parts = Pages.Num();
	Sql.Db->SetWorldTimeUs(20000);
	Tests::Until(*this,Sql,TEXT("The large piece"),[&] { return Alarm->NextDue() == -1; });
	TestTrue(TEXT("In one part"),Pages.Num() == Parts + 1 && Pages.Last() == TEXT("1"));
	Alarm.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEarlierSaveTest, "UnrealExtendedSQLGameplay.Rules.EarlierSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEarlierSaveTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FProbeFeature Probe;
	World::FFixture T{*this};
	// A quest reader as the first release named it, one of a feature that has left the game and one that nobody knows.
	T.State = Parse(TEXT(R"({"rules":{"readers":{"quest_order_1":3,"probe_work/box":4,"gone/box":5,"mystery":6},"seq":9},"gone":{"rows":{"a":1}}})"));
	T.Execute(TEXT(R"({"do":"rule_open","session":"monday"})"));
	const auto* Readers = Obj(*Obj(*T.State,TEXT("rules")),TEXT("readers"));
	TestTrue(TEXT("Only the reader of a missing feature leaves"),Readers && Int(*Readers,TEXT("probe_work/box")) == 4 && Int(*Readers,TEXT("mystery")) == 6 && !Readers->HasField(TEXT("gone/box")));
	const auto Misses = [&](const TCHAR* Feature)
	{
		return Arr(*T.Result,TEXT("problems")).ContainsByPredicate([&](const auto& V)
			{ return Str(*V->AsObject(),TEXT("feature")) == Feature && Str(*V->AsObject(),TEXT("reason")) == TEXT("feature_missing"); });
	};
	TestTrue(TEXT("The report names it"),Misses(TEXT("gone")) && !Misses(TEXT("quest_order_1")) && !Misses(TEXT("mystery")));
	TestEqual(TEXT("The first release named a quest reader by its run"),Misses(TEXT("quests")),!FModuleManager::Get().IsModuleLoaded(TEXT("ExtendedSQLQuests")));

	T.State = MakeShared<FJsonObject>();
	T.Execute(TEXT(R"({"do":[{"do":"rule_trigger","trigger":"done","event":"probe_settled","revision":0,"filter":{"subject":"old","row":"old"},"actions":[{"do":"rule_change","key":"n","amount":1}]},
		{"do":"rule_trigger","trigger":"other","event":"job_finished","revision":0,"filter":{"subject":"old"},"actions":[{"do":"rule_change","key":"n","amount":1}]}]})"));
	Ensure(Ensure(Ensure(*T.State,TEXT("probe_work")),TEXT("rows")),TEXT("bench")).SetStringField(TEXT("tool"),TEXT("old"));
	Ensure(Ensure(Ensure(*T.State,TEXT("probe_work")),TEXT("rows")),TEXT("bench")).SetStringField(TEXT("probe"),TEXT("old"));
	T.Execute(TEXT(R"({"do":"rule_rename","kind":"probe","from":"old","to":"new"})"));
	const auto& Bench = *Obj(*Obj(*Obj(*T.State,TEXT("probe_work")),TEXT("rows")),TEXT("bench"));
	TestTrue(TEXT("A feature says which of its fields names the thing"),Str(Bench,TEXT("tool")) == TEXT("new") && Str(Bench,TEXT("probe")) == TEXT("old"));
	const auto Filter = [&](const TCHAR* Trigger) { return Clone(*Obj(*Obj(*Obj(*Obj(*T.State,TEXT("rules")),TEXT("triggers")),Trigger),TEXT("filter"))); };
	TestTrue(TEXT("The declared subject of an event follows"),Str(*Filter(TEXT("done")),TEXT("subject")) == TEXT("new") && Str(*Filter(TEXT("done")),TEXT("row")) == TEXT("old"));
	TestEqual(TEXT("Another subject stays"),Str(*Filter(TEXT("other")),TEXT("subject")),FString(TEXT("old")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFollowUpTest, "UnrealExtendedSQLGameplay.Rules.FollowUp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGFollowUpTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FProbeFeature Probe;
	World::FFixture T{*this};
	auto Mirror = [&] { const auto* Work = Obj(*T.State,TEXT("probe_work")); return Work ? Int(*Work,TEXT("mirror"),-1) : -1; };
	T.Execute(TEXT(R"({"do":"rule_change","key":"gold","amount":7})"));
	TestTrue(TEXT("In the same plan, the answer stays"),Mirror() == 7 && Int(*T.Result,TEXT("value")) == 7);
	T.Execute(TEXT(R"({"do":"rule_change","key":"gold","amount":200})"));
	TestTrue(TEXT("A refused follow-up does not refuse the plan"),Mirror() == 7 && Int(*T.Result,TEXT("value")) == 207);
	auto Before = [&] { const auto* Any = Obj(*T.State,TEXT("probe_any")); return Any ? Int(*Any,TEXT("before"),-1) : -1; };
	TestEqual(TEXT("One that follows everything knows the rows before the change"),Before(),int64(7));
	T.Execute(TEXT(R"({"do":[{"do":"rule_change","key":"gold","amount":-200},{"do":"rule_change","key":"gold","amount":1}]})"));
	TestTrue(TEXT("Before the plan, not before its last step"),Before() == 207 && Mirror() == 8);
	T.Execute(TEXT(R"({"do":"rule_change","key":"silver","amount":1})"));
	TestEqual(TEXT("Nothing to do"),Before(),int64(207));

	// A step that was done before tells whoever ran it, however deep it lies.
	FESGContext C;
	C.Issuer = TEXT("alice");
	C.Request = TEXT("mark");
	const auto Deep = Parse(TEXT(R"({"do":[{"when":{"ask":"rule_read","key":"gold","at_least":0},"then":[{"do":"probe_add","row":"gift","due":1}]},{"do":"rule_change","key":"silver","amount":1}]})"));
	TestTrue(TEXT("The first time"),C.Run(TEXT("rule_plan"),*Deep) && !C.bRepeated);
	TestTrue(TEXT("The second time"),C.Run(TEXT("rule_plan"),*Deep) && C.bRepeated);
	C.bRepeated = false;
	FString Refusal;
	C.Attempt([&] { return C.Run(TEXT("rule_plan"),*Deep) && C.Fail(TEXT("changed_my_mind")); },Refusal);
	TestFalse(TEXT("A refused attempt leaves no mark"),C.bRepeated);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveSavedTest, "UnrealExtendedSQLGameplay.Rules.Live.SavedOnClose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveSavedTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("start"),TEXT(R"({"do":[{"do":"rule_fact","key":"energy","value":40},{"do":"rule_fact","key":"ammo","value":30}]})"),5);
	FESGLiveConfig Ammo{TEXT("test_world"),TEXT("host"),TEXT("ammo"),EESGLivePolicy::Checkpoint,100000,50};
	FESGLiveConfig Energy{TEXT("test_world"),TEXT("host"),TEXT("stamina"),EESGLivePolicy::Checkpoint,100000,50};
	// The value lives somewhere else. The writer only knows how to ask for it and how to store it.
	Energy.Read = [](const FString& Owner) { return FString::Printf(TEXT(R"({"ask":"rule_read","owner":"%s","key":"energy"})"),*Owner); };
	Energy.Write = [](const FString& Owner, int32 Before, int32 After) { return FString::Printf(TEXT(R"({"do":"rule_change","owner":"%s","key":"energy","amount":%d})"),*Owner,After - Before); };
	auto Gun = FESGLive::Open(Sql.Db.ToSharedRef(),Ammo), Lungs = FESGLive::Open(Sql.Db.ToSharedRef(),Energy);
	Sql.Drain();
	if (!TestTrue(TEXT("ready"),Gun && Lungs && Gun->IsReady() && Lungs->IsReady())) return false;
	const auto Shots = Gun->Attach(TEXT("alice")), Breath = Lungs->Attach(TEXT("alice"));
	int32 Now = 0;
	TestTrue(TEXT("Starts at the saved value of the other feature"),Lungs->Read(Breath,Now) && Now == 40);
	for (int32 I = 1; I <= 9; ++I) TestTrue(TEXT("fire"),Gun->Set(Shots,30 - I,10 + I) && Lungs->Set(Breath,40 - 2 * I,10 + I));
	TestTrue(TEXT("Nothing is written yet"),Gun->IsDirty() && Tests::Value(Sql,TEXT("ammo")) == 30);
	// The map ends without a barrier. The close takes both along.
	if (!Sql.Reopen()) return false;
	Gun.Reset();
	Lungs.Reset();
	TestTrue(TEXT("Both survived"),Tests::Value(Sql,TEXT("ammo")) == 21 && Tests::Value(Sql,TEXT("energy")) == 22);

	Gun = FESGLive::Open(Sql.Db.ToSharedRef(),Ammo);
	Lungs = FESGLive::Open(Sql.Db.ToSharedRef(),Energy);
	Sql.Drain();
	const auto Again = Gun->Attach(TEXT("alice")), Deep = Lungs->Attach(TEXT("alice"));
	Gun->Set(Again,20,50);
	Lungs->Set(Deep,10,50);
	Sql.Send(TEXT("foreign"),TEXT(R"({"do":[{"do":"rule_change","key":"energy","amount":3},{"do":"rule_change","key":"ammo","amount":9}]})"),50);
	Gun->Flush(51);
	Lungs->Flush(51);
	Sql.Drain();
	TestTrue(TEXT("A foreign write is noticed"),!Gun->LastError().IsEmpty() && !Lungs->LastError().IsEmpty() && !Gun->Set(Again,1,52));
	TestTrue(TEXT("Retry repeats the refusal"),Gun->Retry(52));
	Sql.Drain();
	TestFalse(TEXT("Still refused"),Gun->LastError().IsEmpty());
	TestTrue(TEXT("Read again"),Gun->Reload() && Lungs->Reload());
	Sql.Drain();
	TestTrue(TEXT("The staged value stands on top"),Gun->LastError().IsEmpty() && Gun->Read(Again,Now) && Now == 20 && Gun->Read(Again,Now,true) && Now == 30);
	TestTrue(TEXT("Both go on"),Gun->BeginBarrier(53) != EESGBarrier::Blocked && Lungs->BeginBarrier(53) != EESGBarrier::Blocked);
	Sql.Drain();
	TestTrue(TEXT("Drained"),Gun->Barrier() == EESGBarrier::Ready && Lungs->Barrier() == EESGBarrier::Ready);
	TestTrue(TEXT("Written"),Tests::Value(Sql,TEXT("ammo")) == 20 && Tests::Value(Sql,TEXT("energy")) == 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveFailedSaveTest, "UnrealExtendedSQLGameplay.Rules.Live.FailedSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveFailedSaveTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("start"),TEXT(R"({"do":[{"do":"rule_fact_define","key":"ammo","revision":0,"default":30,"min":0,"max":99},{"do":"rule_fact","owner":"cy","key":"ammo","value":8}]})"),5);
	auto Open = [&]()
	{
		auto Gun = FESGLive::Open(Sql.Db.ToSharedRef(),{TEXT("test_world"),TEXT("host"),TEXT("ammo"),EESGLivePolicy::Checkpoint,100000,60});
		Sql.Drain();
		TestTrue(TEXT("ready"),Gun && Gun->IsReady());
		return Gun;
	};
	auto Gun = Open();
	auto Ada = Gun->Attach(TEXT("ada")), Bo = Gun->Attach(TEXT("bo")), Cy = Gun->Attach(TEXT("cy"));
	int32 Now = 0;
	TestTrue(TEXT("A new holder starts with the declared value"),Gun->Read(Ada,Now) && Now == 30);
	TestTrue(TEXT("fire"),Gun->Set(Ada,12,10) && Gun->Set(Bo,200,10) && Gun->Set(Cy,5,10));
	AddExpectedErrorPlain(TEXT("The staged ammo of bo in test_world cannot be saved: limit"),EAutomationExpectedErrorFlags::Contains,1);
	if (!Sql.Reopen()) return false;
	Gun.Reset();
	TestTrue(TEXT("One value that no plan accepts costs nobody else"),Tests::Value(Sql,TEXT("ammo"),TEXT("ada")) == 12 && Tests::Value(Sql,TEXT("ammo"),TEXT("cy")) == 5 && Tests::Value(Sql,TEXT("ammo"),TEXT("bo")) == 30);

	// Somebody else writes in the last moment. The save as a whole is refused, and nothing may be forgotten.
	Gun = Open();
	Ada = Gun->Attach(TEXT("ada"));
	Bo = Gun->Attach(TEXT("bo"));
	TestTrue(TEXT("fire"),Gun->Set(Ada,11,20));
	FESQLCommand Foreign;
	auto& Step = Foreign.Statements.AddDefaulted_GetRef();
	Step.Sql = TEXT("UPDATE rule_scope SET revision=revision+1 WHERE scope='test_world'");
	Sql.Db->Write(MoveTemp(Foreign),[](FESQLResult) {});
	TestFalse(TEXT("The save fails"),Sql.Db->Suspend().IsSuccess());
	TestTrue(TEXT("Still staged"),Gun->IsDirty() && Gun->Read(Ada,Now) && Now == 11 && Gun->Read(Ada,Now,true) && Now == 12);
	Sql.Drain();
	TestTrue(TEXT("The next write"),Gun->Flush(21));
	Tests::Until(*this,Sql,TEXT("Everything is written"),[&] { return !Gun->IsDirty() || !Gun->LastError().IsEmpty(); });
	TestEqual(TEXT("No refusal"),Gun->LastError(),FString());
	TestEqual(TEXT("In the file"),Tests::Value(Sql,TEXT("ammo"),TEXT("ada")),int64(11));

	// A save that works confirms its values, also those that are changed while it runs.
	TArray<FString> LeftOut;
	Gun->OnSettled.AddLambda([&](const FESGResult& Result) { if (Result.Reason == TEXT("live_refused")) LeftOut.Add(Result.Where); });
	TestTrue(TEXT("fire"),Gun->Set(Ada,10,30) && Gun->Set(Bo,300,30));
	AddExpectedErrorPlain(TEXT("The staged ammo of bo in test_world cannot be saved: limit"),EAutomationExpectedErrorFlags::Contains,1);
	TestTrue(TEXT("The save works"),Sql.Db->Suspend().IsSuccess());
	TestTrue(TEXT("fire on"),Gun->Set(Ada,9,31));
	Tests::Until(*this,Sql,TEXT("Confirmed"),[&] { return Gun->Read(Ada,Now,true) && Now == 10; });
	TestTrue(TEXT("The later shot is still staged"),Gun->IsDirty() && Gun->Read(Ada,Now) && Now == 9);
	TestTrue(TEXT("The owner that was left out is named and goes on with its saved value"),LeftOut == TArray<FString>{TEXT("bo")} && Gun->Read(Bo,Now) && Now == 30);

	// An owner whose value is refused keeps the others waiting until the host gives it up.
	TestTrue(TEXT("one bad value"),Gun->Set(Bo,400,32) && Gun->Flush(32));
	Sql.Drain();
	TestFalse(TEXT("Refused"),Gun->LastError().IsEmpty());
	TestTrue(TEXT("Given up"),Gun->Discard(Bo) && Gun->Flush(33));
	Sql.Drain();
	TestTrue(TEXT("The others are written"),Gun->LastError().IsEmpty() && !Gun->IsDirty() && Tests::Value(Sql,TEXT("ammo"),TEXT("ada")) == 9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGBusyScopeTest, "UnrealExtendedSQLGameplay.Rules.BusyScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGBusyScopeTest::RunTest(const FString&)
{
	using namespace ESG;
	if (OwnerOf(TEXT("attribute_settle")).IsEmpty()) { AddInfo(TEXT("Attributes are not enabled")); return true; }
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("start"),TEXT(R"({"do":[{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":5000,"maximum":9000,"whole":true}}},
		{"do":"rule_schedule","job":"bread","due":10,"actions":[{"do":"rule_change","key":"bread","amount":1}]}]})"));
	auto Gun = FESGLive::Open(Sql.Db.ToSharedRef(),{TEXT("test_world"),TEXT("host"),TEXT("ammo"),EESGLivePolicy::Checkpoint,100000,60});
	Sql.Drain();
	auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(),TEXT("test_world"));
	Tests::Until(*this,Sql,TEXT("The scope opens"),[&] { return Alarm->IsOpen() && Alarm->NextDue() == 10; });
	const auto Shots = Gun->Attach(TEXT("alice"));
	TestTrue(TEXT("fire"),Gun->Set(Shots,17,10));
	// A hit in every update, long enough to outlast every tail that is kept in memory.
	int32 Hits = 0, Accepted = 0, Quick = 0;
	int32 BreadAfter = -1;
	Alarm->OnWake.AddLambda([&](const FString&, const FESGResult& Result) { if (Result.bAccepted && BreadAfter < 0) BreadAfter = Hits; });
	for (; Hits < 200; ++Hits)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("hit_") + LexToString(Hits);
		R.Now = 20 + Hits;
		R.bTrace = true;
		R.Input = TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"wolf","attribute":"health","amount":-1}]})");
		Submit(Sql.Db.ToSharedRef(),R,[&](FESGResult Result) { Accepted += Result.bAccepted; Quick += Result.Cost.bProjected; });
		do
		{
			Sql.Db->Update();
			FPlatformProcess::SleepNoStats(.002f);
		}
		while (Sql.Db->NumPending() > 64);
	}
	Sql.Drain();
	AddInfo(FString::Printf(TEXT("%d hits, %d settled in SQL, the job after %d"),Accepted,Quick,BreadAfter));
	TestEqual(TEXT("Every hit"),Accepted,200);
	TestTrue(TEXT("Due work does not wait for a quiet scope"),BreadAfter >= 0 && BreadAfter < 150 && Tests::Value(Sql,TEXT("bread")) == 1);
	Alarm.Reset();
	if (!Sql.Reopen()) return false;
	Gun.Reset();
	TestEqual(TEXT("The close still has the rows and saves the live value"),Tests::Value(Sql,TEXT("ammo")),int64(17));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGCompanionsTest, "UnrealExtendedSQLGameplay.Rules.Companions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGCompanionsTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	TFunction<void(FJsonObject&)> Edit;
	FESGResult Source;
	int64 Now = 0;
	FESGTransferPolicy Policy;
	Policy.Trust = Policy.Disclose = [](const FESGTransfer&) { return true; };
	Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("player_decision"); return true; };
	Policy.Prepare = [&](const FESGTransfer&, const FJsonObject&, FJsonObject& Records, FJsonObject&) { if (Edit) Edit(Records); return true; };
	auto Go = [&](const TCHAR* Who, EStage Stage, int64 Checkpoint, int64 Writer, int64 Sequence, const FString& Payload, const TCHAR* Refusal = TEXT(""), bool bAtOrigin = false)
	{
		static int32 Serial = 0;
		FESGTransfer T;
		T.Player = FString(TEXT("player_")) + Who;
		T.Character = Who;
		T.Origin = TEXT("home");
		T.Destination = TEXT("harbor");
		T.TransferId = FString(Who) + TEXT("_trip");
		T.Catalog = TEXT("catalog_1");
		T.Request = TEXT("step_") + LexToString(++Serial);
		T.Stage = Stage;
		T.Checkpoint = T.ProfileRevision = Checkpoint;
		T.Writer = Writer;
		T.Sequence = Sequence;
		T.Payload = Payload;
		T.AtOrigin = bAtOrigin;
		T.Now = Now;
		Policy.CommittedSource = {};
		if (Stage == EStage::Admit) Policy.CommittedSource = [&](const FESGTransfer&, FESGResult& Out) { Out = Source; return true; };
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		Edit = {};
		TestEqual(FString::Printf(TEXT("%s stage %d"),Who,int32(Stage)),Reply->Reason,FString(Refusal));
		return Reply->Output;
	};
	auto Thing = [](const TCHAR* Who) { return Parse(FString::Printf(TEXT(R"({"owner":"%s","kind":"item","version":1,"data":{}})"),Who)); };
	auto Text = [](const FString& Output) { return Str(*Parse(Output),TEXT("payload")); };
	auto WriterOf = [](const FString& Output) { return Int(*Parse(Output),TEXT("writer")); };
	Edit = [&](FJsonObject& Records)
	{
		Records.SetObjectField(TEXT("sword"),Thing(TEXT("bo")));
		auto Letter = Thing(TEXT("bo"));
		Letter->SetArrayField(TEXT("refs"),{MakeShared<FJsonValueString>(TEXT("sword"))});
		Records.SetObjectField(TEXT("letter"),Letter);
	};
	const FString BoLeft = Go(TEXT("bo"),EStage::Depart,1,0,0,{});
	Edit = [&](FJsonObject& Records) { Records.SetObjectField(TEXT("coin"),Thing(TEXT("ada"))); };
	const FString AdaLeft = Go(TEXT("ada"),EStage::Depart,1,0,0,{});
	// The host asks the home world for the present state of the character, not for an old answer.
	auto Admit = [&](const TCHAR* Who, const FString& Left)
	{
		Source.bAccepted = true;
		Source.bTerminal = false;
		Source.Revision = 1;
		Source.Output = Go(Who,EStage::Inspect,1,0,0,{},TEXT(""),true);
		TestFalse(TEXT("Inspect shows no records"),Source.Output.Contains(TEXT("sword")));
		return Go(Who,EStage::Admit,1,0,0,Text(Left));
	};
	const FString BoIn = Admit(TEXT("bo"),BoLeft), AdaIn = Admit(TEXT("ada"),AdaLeft);
	// Abroad Bo gives Ada the sword, and Ada comes home first.
	Edit = [](FJsonObject& Records) { Records.RemoveField(TEXT("sword")); Records.RemoveField(TEXT("letter")); };
	Go(TEXT("bo"),EStage::Visit,1,WriterOf(BoIn),1,{});
	Edit = [&](FJsonObject& Records) { Records.SetObjectField(TEXT("sword"),Thing(TEXT("ada"))); };
	Go(TEXT("ada"),EStage::Visit,1,WriterOf(AdaIn),1,{});
	const FString AdaOut = Go(TEXT("ada"),EStage::Export,2,WriterOf(AdaIn),1,{});
	Go(TEXT("ada"),EStage::Return,2,WriterOf(AdaLeft),1,Text(AdaOut));
	// A false export lists the sword a second time. Bo comes home, but without it.
	bool bSword = true, bLetter = false;
	Edit = [&](FJsonObject& Records) { bSword = Records.HasField(TEXT("sword")); bLetter = Records.HasField(TEXT("letter")) && Arr(*Obj(Records,TEXT("letter")),TEXT("refs")).IsEmpty(); };
	const auto BoBack = Parse(Go(TEXT("bo"),EStage::Return,2,WriterOf(BoLeft),1,Text(BoLeft)));
	TestTrue(TEXT("The gift is at home already"),!bSword && bLetter && Arr(*BoBack,TEXT("left_out")).Num() == 1 && Arr(*BoBack,TEXT("left_out"))[0]->AsString() == TEXT("sword"));
	// Cleaning takes the records of the finished visit abroad. At home they are the belongings of the character.
	FESGRequest Clean;
	Clean.Scope = TEXT("home");
	Clean.Issuer = TEXT("host");
	Clean.Request = TEXT("clean");
	Clean.Now = 1000;
	Clean.Input = TEXT(R"({"do":"rule_prune","before":900})");
	TestTrue(TEXT("Clean home"),Sql.Run(Clean).bAccepted);
	Clean.Scope = TEXT("harbor");
	const auto Harbor = Sql.Run(Clean);
	TestTrue(TEXT("Clean the harbor"),Harbor.bAccepted && Harbor.Output.Contains(TEXT("transfer_records")));
	bSword = false;
	Edit = [&](FJsonObject& Records) { bSword = Records.HasField(TEXT("sword")) && Records.HasField(TEXT("coin")); };
	FESGTransfer Next;
	Next.Player = TEXT("player_ada");
	Next.Character = TEXT("ada");
	Next.Origin = TEXT("home");
	Next.Destination = TEXT("island");
	Next.TransferId = TEXT("next_trip");
	Next.Catalog = TEXT("catalog_1");
	Next.Request = TEXT("next");
	Next.Stage = EStage::Depart;
	Next.Checkpoint = Next.ProfileRevision = 9;
	Next.Now = 1000;
	bool bLeft = false;
	SubmitTransfer(Sql.Db.ToSharedRef(),Next,Policy,[&](FESGResult Result) { bLeft = Result.bAccepted; });
	Sql.Drain();
	TestTrue(TEXT("Leaves again with everything"),bLeft && bSword);

	Now = 1000;
	// Cy gives Dan a drum abroad, and Dan leaves at once, long before Cy has a checkpoint without it.
	Edit = [&](FJsonObject& Records) { Records.SetObjectField(TEXT("drum"),Thing(TEXT("cy"))); Records.SetObjectField(TEXT("flute"),Thing(TEXT("cy"))); };
	const FString CyLeft = Go(TEXT("cy"),EStage::Depart,1,0,0,{});
	Edit = [&](FJsonObject& Records) { Records.SetObjectField(TEXT("shell"),Thing(TEXT("dan"))); };
	const FString DanLeft = Go(TEXT("dan"),EStage::Depart,1,0,0,{});
	const FString CyIn = Admit(TEXT("cy"),CyLeft), DanIn = Admit(TEXT("dan"),DanLeft);
	auto WithDrum = [&](const TCHAR* Who) { return [&Thing,Who](FJsonObject& Records) { Records.SetObjectField(TEXT("drum"),Thing(Who)); }; };
	Edit = WithDrum(TEXT("dan"));
	Go(TEXT("dan"),EStage::Visit,1,WriterOf(DanIn),1,{});
	Edit = WithDrum(TEXT("cy"));
	Go(TEXT("cy"),EStage::Visit,1,WriterOf(CyIn),1,{});
	Edit = WithDrum(TEXT("dan"));
	const FString DanOut = Go(TEXT("dan"),EStage::Export,2,WriterOf(DanIn),1,{});
	// It has left the harbor, so a false claim to it counts for nothing.
	Edit = WithDrum(TEXT("cy"));
	TestTrue(TEXT("Cy does not have it"),Go(TEXT("cy"),EStage::Visit,1,WriterOf(CyIn),2,{}).Contains(TEXT("\"left_out\":[\"drum\"]")));
	const FString CyOut = Go(TEXT("cy"),EStage::Export,2,WriterOf(CyIn),2,{});
	TestTrue(TEXT("The drum left with Dan"),Text(DanOut).Contains(TEXT("drum")) && !Text(CyOut).Contains(TEXT("drum")) && Text(CyOut).Contains(TEXT("flute")));
	Go(TEXT("cy"),EStage::Return,2,WriterOf(CyLeft),2,Text(CyOut));
	Go(TEXT("dan"),EStage::Return,2,WriterOf(DanLeft),1,Text(DanOut));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTransferRecoveryTest, "UnrealExtendedSQLGameplay.Rules.TransferRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTransferRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	FString Evidence = TEXT("player_decision");
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer&) { return true; };
	Policy.Disclose = [](const FESGTransfer&) { return true; };
	Policy.AllowCancel = [&](const FESGTransfer&, FString& Out) { Out = Evidence; return !Out.IsEmpty(); };
	// One gem. Whoever holds it takes it along, and the home counts it.
	Policy.Prepare = [](const FESGTransfer& T, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)
	{
		const FString Gem = FString::Printf(TEXT(R"({"do":"rule_change","owner":"%s","key":"gem","amount":%d})"),*T.Character,T.Stage == EStage::Depart || T.Stage == EStage::Export ? -1 : 1);
		if (T.Stage == EStage::Depart)
			Records = *Parse(FString::Printf(TEXT(R"({"gem":{"owner":"%s","kind":"item","version":1,"data":{}}})"),*T.Character));
		if (T.Stage != EStage::Visit && Records.HasField(TEXT("gem"))) Plan = *Parse(Gem);
		return true;
	};
	auto Run = [&](FESGTransfer T, const TCHAR* Request)
	{
		T.Request = Request;
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),MoveTemp(T),Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		return *Reply;
	};
	auto Gems = [&](const TCHAR* Scope, const TCHAR* Owner)
	{
		static int32 Serial = 0;
		FESGRequest R;
		R.Scope = Scope;
		R.Issuer = Owner;
		R.Request = TEXT("gems_") + LexToString(++Serial);
		R.bPreview = true;
		R.Input = TEXT(R"({"do":"rule_read","key":"gem"})");
		return Int(*Parse(Sql.Run(R).Output),TEXT("value"),-1);
	};
	FESGRequest Give;
	Give.Scope = TEXT("home");
	Give.Issuer = TEXT("pilot");
	Give.Request = TEXT("give");
	Give.Input = TEXT(R"({"do":"rule_change","key":"gem","amount":1})");
	Sql.Run(Give);

	auto Ticket = [](const TCHAR* Player, const TCHAR* Character, const TCHAR* Id, int64 Checkpoint)
	{
		FESGTransfer T;
		T.Player = Player;
		T.Character = Character;
		T.Origin = TEXT("home");
		T.Destination = TEXT("harbor");
		T.TransferId = Id;
		T.Catalog = TEXT("one");
		T.Checkpoint = T.ProfileRevision = Checkpoint;
		return T;
	};
	auto T = Ticket(TEXT("ada"),TEXT("pilot"),TEXT("trip"),1);
	T.Stage = EStage::Depart;
	const auto Left = Run(T,TEXT("leave"));
	if (!TestTrue(TEXT("Departs ") + Left.Reason,Left.bAccepted)) return false;
	const auto Repeated = Run(T,TEXT("leave_again"));
	TestTrue(TEXT("The same step under a new request gives the same answer"),Repeated.bAccepted && !Repeated.bReplay && Repeated.Output == Left.Output && Gems(TEXT("home"),TEXT("pilot")) == 0);
	const int64 HomeWriter = Int(*Parse(Left.Output),TEXT("writer"));

	// The visited world never answers again. The player decides to go on at home.
	auto Cancel = T;
	Cancel.Stage = EStage::Cancel;
	Cancel.Checkpoint = Cancel.ProfileRevision = 2;
	Cancel.Writer = HomeWriter;
	Evidence.Reset();
	TestEqual(TEXT("Not without evidence"),Run(Cancel,TEXT("cancel_no")).Reason,FString(TEXT("cancel_denied")));
	Evidence = TEXT("player_decision");
	const auto Back = Run(Cancel,TEXT("cancel"));
	TestTrue(TEXT("At home again with the gem ") + Back.Reason,Back.bAccepted && Str(*Parse(Back.Output),TEXT("cancelled")) == TEXT("player_decision") && Gems(TEXT("home"),TEXT("pilot")) == 1);
	auto Late = T;
	Late.Stage = EStage::Return;
	Late.Payload = Str(*Parse(Left.Output),TEXT("payload"));
	Late.Checkpoint = Late.ProfileRevision = 3;
	Late.Writer = HomeWriter;
	TestEqual(TEXT("A late return is refused"),Run(Late,TEXT("late")).Reason,FString(TEXT("stale_writer")));
	auto Look = T;
	Look.Stage = EStage::Inspect;
	Look.AtOrigin = true;
	TestEqual(TEXT("Inspect at home"),Str(*Parse(Run(Look,TEXT("inspect")).Output),TEXT("status")),FString(TEXT("home")));

	// A full journey. Afterwards the gem changes hands at home and travels with somebody else to the same harbor.
	auto Second = Ticket(TEXT("ada"),TEXT("pilot"),TEXT("trip_two"),4);
	Second.Stage = EStage::Depart;
	const auto Go = Run(Second,TEXT("go"));
	Second.Stage = EStage::Admit;
	Second.Payload = Str(*Parse(Go.Output),TEXT("payload"));
	const auto In = Run(Second,TEXT("in"));
	TestTrue(TEXT("Visits ") + In.Reason,In.bAccepted && Gems(TEXT("harbor"),TEXT("pilot")) == 1);
	Second.Stage = EStage::Export;
	Second.Payload.Reset();
	Second.Checkpoint = Second.ProfileRevision = 5;
	Second.Writer = Int(*Parse(In.Output),TEXT("writer"));
	const auto Out = Run(Second,TEXT("out"));
	TestTrue(TEXT("A repeated export returns the same records"),Out.bAccepted && Run(Second,TEXT("out_again")).Output == Out.Output);
	Second.Stage = EStage::Return;
	Second.Payload = Str(*Parse(Out.Output),TEXT("payload"));
	Second.Writer = Int(*Parse(Go.Output),TEXT("writer"));
	if (!TestTrue(TEXT("Returns"),Run(Second,TEXT("home")).bAccepted)) return false;
	Give.Request = TEXT("hand_over");
	Give.Input = TEXT(R"({"do":[{"do":"rule_change","key":"gem","amount":-1},{"do":"rule_change","owner":"sailor","key":"gem","amount":1}]})");
	Sql.Run(Give);
	auto Other = Ticket(TEXT("bea"),TEXT("sailor"),TEXT("trip_three"),1);
	Other.Stage = EStage::Depart;
	const auto Sails = Run(Other,TEXT("sails"));
	TestTrue(TEXT("The new owner may leave with it ") + Sails.Reason,Sails.bAccepted);
	Other.Stage = EStage::Admit;
	Other.Payload = Str(*Parse(Sails.Output),TEXT("payload"));
	const auto Arrives = Run(Other,TEXT("arrives"));
	TestTrue(TEXT("And may visit the same harbor ") + Arrives.Reason,Arrives.bAccepted && Gems(TEXT("harbor"),TEXT("sailor")) == 1);
	auto Thief = Ticket(TEXT("cas"),TEXT("thief"),TEXT("trip_four"),1);
	Thief.Stage = EStage::Admit;
	Thief.Payload = Other.Payload.Replace(TEXT("sailor"),TEXT("thief"));
	const auto Copy = Run(Thief,TEXT("copy"));
	TestTrue(TEXT("Two copies of one gem never visit at once"),Copy.bAccepted && Copy.Output.Contains(TEXT("\"left_out\":[\"gem\"]")) && Gems(TEXT("harbor"),TEXT("thief")) == 0 && Gems(TEXT("harbor"),TEXT("sailor")) == 1);

	// Cleaning keeps the counters that refuse old checkpoints.
	FESGRequest Prune;
	Prune.Scope = TEXT("harbor");
	Prune.Issuer = TEXT("host");
	Prune.Request = TEXT("prune");
	Prune.Now = 1000;
	Prune.Input = TEXT(R"({"do":"rule_prune","before":900})");
	const auto Pruned = Sql.Run(Prune);
	TestTrue(TEXT("A finished visit leaves, first its records ") + Pruned.Reason,Pruned.bAccepted && Pruned.Output.Contains(TEXT("\"rules/transfer_records\":1")) && Pruned.Output.Contains(TEXT("\"rules/transfers\":1")));
	auto Old = Ticket(TEXT("ada"),TEXT("pilot"),TEXT("trip_old"),5);
	Old.Stage = EStage::Admit;
	Old.Now = 1000;
	Old.Payload = Second.Payload;
	TestEqual(TEXT("An old checkpoint stays refused"),Run(Old,TEXT("old")).Reason,FString(TEXT("stale_checkpoint")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDeclaredTravelTest, "UnrealExtendedSQLGameplay.Rules.DeclaredTravel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGDeclaredTravelTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Home(*this), Host(*this);
	if (!Home.Open() || !Host.Open()) return false;
	// The harbour knows the purse, the best catch and the title, but not the garden. Its toll stays behind.
	const TCHAR* Shared = TEXT(R"({"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace","writer":"quests"},
		{"do":"rule_fact_define","key":"best_catch","revision":0,"travels":"max","versioned":true},{"do":"rule_fact_define","key":"title","revision":0,"type":"text","travels":"replace"},)");
	auto Seed = [&](Tests::FSQLFixture& Sql, const TCHAR* Scope, const TCHAR* More)
	{
		FESGRequest R;
		R.Scope = Scope;
		R.Issuer = TEXT("host");
		R.Request = TEXT("seed");
		R.Input = FString(TEXT(R"({"do":[)")) + Shared + More + TEXT("]}");
		const auto Reply = Sql.Run(R);
		return TestTrue(FString(Scope) + TEXT(" ") + Reply.Reason,Reply.bAccepted);
	};
	if (!Seed(Home,TEXT("home"),TEXT(R"({"do":"rule_fact_define","key":"garden","revision":0,"travels":"replace"},{"do":"rule_fact_define","key":"house","revision":0},
			{"do":"rule_carry_facts","owner":"ada","facts":{"gold":20,"best_catch":7,"garden":3},"words":{"title":"baker"}},{"do":"rule_fact","owner":"ada","key":"house","value":1})")) ||
		!Seed(Host,TEXT("harbor"),TEXT(R"({"do":"rule_fact_define","key":"toll","revision":0},{"do":"rule_fact","owner":"ada","key":"toll","value":2})"))) return false;
	auto Read = [&](Tests::FSQLFixture& Sql, const TCHAR* Scope, const TCHAR* Key)
	{
		static int32 Serial = 0;
		FESGRequest R;
		R.Scope = Scope;
		R.Issuer = TEXT("host");
		R.Request = TEXT("read_") + LexToString(++Serial);
		R.bPreview = true;
		R.Input = FString::Printf(TEXT(R"({"do":"%s","owner":"ada","key":"%s"})"),FCString::Strcmp(Key,TEXT("title")) == 0 ? TEXT("rule_word") : TEXT("rule_read"),Key);
		const auto Out = Parse(Sql.Run(R).Output);
		return FCString::Strcmp(Key,TEXT("title")) == 0 ? Str(*Out,TEXT("value")) : LexToString(Int(*Out,TEXT("value")));
	};
	auto All = [&](Tests::FSQLFixture& Sql, const TCHAR* Scope)
	{
		TArray<FString> Parts;
		for (const TCHAR* Key : {TEXT("gold"),TEXT("best_catch"),TEXT("title")}) Parts.Add(Read(Sql,Scope,Key));
		return FString::Join(Parts,TEXT(" "));
	};
	FESGResult Confirmed;
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer&) { return true; };
	Policy.Disclose = [](const FESGTransfer&) { return true; };
	Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("never_admitted"); return true; };
	Policy.CommittedSource = [&Confirmed](const FESGTransfer&, FESGResult& Source) { Source = Confirmed; return true; };
	UseDeclaredTravel(Policy);
	auto Go = [&](Tests::FSQLFixture& Sql, const FESGTransfer& T, const TCHAR* Refusal = TEXT(""))
	{
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		TestTrue(FString::Printf(TEXT("Stage %d of %s: %s"),int32(T.Stage),*T.TransferId,*Reply->Reason),Reply->Reason == Refusal && Reply->bAccepted == !*Refusal);
		return *Reply;
	};
	auto Ticket = [](const TCHAR* Trip, EStage Stage, int64 Checkpoint)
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
		return T;
	};
	auto T = Ticket(TEXT("trip"),EStage::Depart,1);
	Confirmed = Go(Home,T);
	const int64 HomeWriter = Int(*Parse(Confirmed.Output),TEXT("writer"));
	T.Payload = Str(*Parse(Confirmed.Output),TEXT("payload"));
	TestFalse(TEXT("The house stays"),T.Payload.Contains(TEXT("house")));
	T = Ticket(TEXT("trip"),EStage::Admit,1);
	T.Payload = Str(*Parse(Confirmed.Output),TEXT("payload"));
	const auto Admitted = Go(Host,T);
	TestEqual(TEXT("The same purse abroad"),All(Host,TEXT("harbor")),FString(TEXT("20 7 baker")));
	FESGRequest Spend;
	Spend.Scope = TEXT("harbor");
	Spend.Issuer = TEXT("host");
	Spend.Request = TEXT("spend");
	Spend.Input = TEXT(R"({"do":[{"do":"rule_carry_facts","owner":"ada","facts":{"gold":12,"best_catch":5},"words":{"title":"sailor"}},{"do":"rule_change","owner":"ada","key":"toll","amount":1}]})");
	TestTrue(TEXT("Spent abroad"),Host.Run(Spend).bAccepted);
	T = Ticket(TEXT("trip"),EStage::Export,2);
	T.Writer = Int(*Parse(Admitted.Output),TEXT("writer"));
	Confirmed = Go(Host,T);
	TestEqual(TEXT("Nothing of it stays behind"),All(Host,TEXT("harbor")),FString(TEXT("0 0 ")));
	TestEqual(TEXT("The toll does"),Read(Host,TEXT("harbor"),TEXT("toll")),FString(TEXT("3")));
	TestEqual(TEXT("Home waits"),All(Home,TEXT("home")),FString(TEXT("20 7 baker")));
	T = Ticket(TEXT("trip"),EStage::Return,2);
	T.Writer = HomeWriter;
	T.Payload = Str(*Parse(Confirmed.Output),TEXT("payload"));
	TestTrue(TEXT("The unknown garden came along"),T.Payload.Contains(TEXT("garden")));
	if (!Home.Reopen()) return false;
	Go(Home,T);
	TestEqual(TEXT("The purse is replaced, the record keeps the best"),All(Home,TEXT("home")),FString(TEXT("12 7 sailor")));
	TestEqual(TEXT("What nobody abroad knew"),Read(Home,TEXT("home"),TEXT("garden")) + Read(Home,TEXT("home"),TEXT("house")),FString(TEXT("31")));
	// The second journey is called off. A project may add its own part, and names the reason when it refuses.
	bool bPacked = false;
	Policy.Versions.Reset();
	Policy.Prepare = [&bPacked](const FESGTransfer& Step, const FJsonObject&, FJsonObject& Records, FJsonObject& Plan)
	{
		if (!bPacked) { Plan.SetStringField(TEXT("refused"),TEXT("still_packing")); return false; }
		if (Step.Stage == EStage::Depart) Records.SetObjectField(TEXT("letter"),Parse(TEXT(R"({"owner":"ada","kind":"letter","version":4,"data":{}})")));
		if (Step.Stage == EStage::Depart) Plan = *Parse(TEXT(R"({"when":{"ask":"rule_read","owner":"ada","key":"gold","at_least":1},"do":"rule_change","owner":"ada","key":"trips","amount":1})"));
		return true;
	};
	UseDeclaredTravel(Policy);
	Policy.CommittedSource = {};
	T = Ticket(TEXT("second"),EStage::Depart,3);
	Go(Home,T,TEXT("still_packing"));
	bPacked = true;
	T.Request += TEXT("_again");
	const auto Second = Go(Home,T);
	TestTrue(TEXT("Both parts"),Str(*Parse(Second.Output),TEXT("payload")).Contains(TEXT("letter")) && Str(*Parse(Second.Output),TEXT("payload")).Contains(TEXT("sailor")));
	TestEqual(TEXT("The own step ran"),Read(Home,TEXT("home"),TEXT("trips")),FString(TEXT("1")));
	T = Ticket(TEXT("second"),EStage::Cancel,4);
	T.Writer = Int(*Parse(Second.Output),TEXT("writer"));
	T.Payload = Str(*Parse(Second.Output),TEXT("payload"));
	Go(Home,T);
	TestEqual(TEXT("Everything is still there"),All(Home,TEXT("home")),FString(TEXT("12 7 sailor")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGExplainTest, "UnrealExtendedSQLGameplay.Rules.Explain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGExplainTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("start"),TEXT(R"({"do":[{"do":"rule_fact","key":"coins","value":7},{"do":"rule_schedule","job":"late","due":5,"actions":[{"do":"rule_change","key":"coins","amount":-50}]}]})"));
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Request = TEXT("why");
	R.Now = 10;
	R.bPreview = R.bExplain = true;
	R.Input = TEXT(R"({"do":[{"do":"rule_change","key":"coins","amount":-5},{"when":{"ask":"rule_read","key":"coins","at_most":2},"then":[{"do":"rule_change","key":"keys","amount":1}],"else":[]},{"do":"rule_wake"}]})");
	const auto Tried = Sql.Run(R);
	TestTrue(TEXT("Accepted ") + Tried.Reason,Tried.bAccepted);
	TArray<FString> Lines;
	for (const auto& Step : Tried.Trace)
	{
		const auto& S = *Step->AsObject();
		Lines.Add(FString::Printf(TEXT("%lld %s%s%s"),Int(S,TEXT("depth")),*Str(S,TEXT("do")),S.HasField(TEXT("refused")) ? *(TEXT(" ") + Str(S,TEXT("refused"))) : TEXT(""),Bool(S,TEXT("undone")) ? TEXT(" undone") : TEXT("")));
	}
	TestEqual(TEXT("Every step in order"),FString::Join(Lines,TEXT(", ")),
		FString(TEXT("0 rule_plan, 1 rule_change, 1 rule_branch, 2 rule_change, 1 rule_wake, 2 rule_change insufficient undone")));
	if (Tried.Trace.Num() > 2)
	{
		const auto& Branch = *Tried.Trace[2]->AsObject();
		TestEqual(TEXT("The condition held"),Str(Branch,TEXT("when")),FString(TEXT("true")));
		TestTrue(TEXT("Its question and the value found"),Arr(Branch,TEXT("asked")).Num() == 1 && Int(*Arr(Branch,TEXT("asked"))[0]->AsObject(),TEXT("have")) == 2);
		TestEqual(TEXT("Arguments and answer"),Json(*Obj(*Tried.Trace[1]->AsObject(),TEXT("with"))) + TEXT(" ") + LexToString(Int(*Obj(*Tried.Trace[1]->AsObject(),TEXT("answer")),TEXT("value"))),
			FString(TEXT("{\"amount\":-5,\"key\":\"coins\"} 2")));
	}
	TArray<FString> Records;
	for (const auto& Change : Tried.Changes) Records.Add(Str(*Change->AsObject(),TEXT("record")));
	TestEqual(TEXT("Changed records"),FString::Join(Records,TEXT(", ")),FString(TEXT("rules/facts/alice, rules/jobs/late")));
	if (Tried.Changes.Num())
	{
		const auto& Row = *Tried.Changes[0]->AsObject();
		TestTrue(TEXT("Before and after"),Int(*Obj(Row,TEXT("before")),TEXT("coins")) == 7 && Int(*Obj(Row,TEXT("after")),TEXT("coins")) == 2 && Int(*Obj(Row,TEXT("after")),TEXT("keys")) == 1);
	}
	TestTrue(TEXT("Its events"),Tried.Events.Num() == 3 && Sql.Notifications == 1);
	TestEqual(TEXT("Nothing happened"),Tests::Value(Sql,TEXT("coins")),int64(7));
	// The commit explains the same, and a refusal says how far it came.
	R.bPreview = false;
	const auto Done = Sql.Run(R);
	TestTrue(TEXT("Committed the same"),Done.bAccepted && Done.Trace.Num() == Tried.Trace.Num() && Done.Changes.Num() == Tried.Changes.Num());
	TestTrue(TEXT("A stored answer has no steps"),Sql.Run(R).Trace.IsEmpty());
	R.Request = TEXT("poor");
	const auto Poor = Sql.Run(R);
	TestTrue(TEXT("Refused at the first step"),!Poor.bAccepted && Poor.Trace.Num() == 2 && Str(*Poor.Trace[1]->AsObject(),TEXT("refused")) == TEXT("insufficient") && Poor.Changes.IsEmpty());
	R.Request = TEXT("nosy");
	R.Disclose = [] { return false; };
	const auto Hidden = Sql.Run(R);
	TestTrue(TEXT("Nothing for a viewer who may not know"),Hidden.Trace.IsEmpty() && Hidden.Changes.IsEmpty() && Hidden.Events.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGReleasedBacklogTest, "UnrealExtendedSQLGameplay.Rules.ReleasedBacklog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGReleasedBacklogTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	// Nobody wakes this trigger. Its reader holds everything that happens until it is taken away.
	TestTrue(TEXT("trigger"),Sql.Send(TEXT("found"),TEXT(R"({"do":"rule_trigger","trigger":"found","event":"rare","revision":0,"actions":[{"do":"rule_change","key":"gold","amount":1}]})"),1).bAccepted);
	FString Page = TEXT(R"({"do":[)");
	for (int32 I = 0; I < 250; ++I) Page += I ? TEXT(R"(,{"do":"rule_emit","event":"noise"})") : TEXT(R"({"do":"rule_emit","event":"noise"})");
	Page += TEXT("]}");
	int64 Now = 1;
	int32 Pages = 0;
	FString Reason;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Input = Page;
	for (; Pages < 20 && Reason.IsEmpty(); ++Pages)
	{
		R.Request = TEXT("page_") + LexToString(Pages);
		R.Now = ++Now;
		Reason = Sql.Run(R).Reason;
	}
	TestEqual(TEXT("A reader that nobody moves stops the scope"),Reason,FString(TEXT("reader_behind")));
	auto Kept = [&]
	{
		auto Out = MakeShared<int64>(-1);
		FESQLStatement Q;
		Q.Sql = TEXT("SELECT count(*) FROM rule_event");
		Sql.Db->Read(MoveTemp(Q),[Out](FESQLResult Result) { if (Result.IsSuccess()) *Out = Result.Rows[0][0].IntegerValue; });
		Sql.Drain();
		return *Out;
	};
	const int64 Before = Kept();
	const auto Gone = Sql.Send(TEXT("stop"),TEXT(R"({"do":"rule_trigger_stop","trigger":"found"})"),++Now);
	TestTrue(TEXT("The reader may leave with a long history behind it ") + Gone.Reason,Before > 3800 && Gone.bAccepted && Kept() < Before && Kept() > 3000);
	if (!Sql.Reopen()) return false;
	int32 Rounds = 0;
	while (Kept() > 512 && Rounds < 40) TestTrue(TEXT("Play goes on"),Sql.Send(*(TEXT("step_") + LexToString(++Rounds)),TEXT(R"({"do":"rule_emit","event":"noise"})"),++Now).bAccepted);
	TestTrue(TEXT("The rest leaves in parts"),Kept() == 512 && Rounds > 8 && Rounds < 20);
	TestTrue(TEXT("A full page fits at once again"),Sql.Send(TEXT("last"),*Page,++Now).bAccepted && Kept() == 512);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGThingLuckTest, "UnrealExtendedSQLGameplay.Rules.LuckOfAThing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGThingLuckTest::RunTest(const FString&)
{
	using namespace ESG;
	auto State = MakeShared<FJsonObject>();
	auto Make = [&](const TCHAR* Issuer, const TCHAR* Request)
	{
		FESGContext C;
		C.Root = State;
		C.Issuer = Issuer;
		C.Request = Request;
		C.Entropy = 77;
		return C;
	};
	auto A = Make(TEXT("ada"),TEXT("one")), B = Make(TEXT("bo"),TEXT("two"));
	const double First = A.RandomOf(TEXT("chest_7|1|pick|0"));
	TestTrue(TEXT("Whoever opens it"),First == B.RandomOf(TEXT("chest_7|1|pick|0")) && First >= 0 && First < 1);
	TestTrue(TEXT("The next filling"),First != A.RandomOf(TEXT("chest_7|2|pick|0")));
	TestTrue(TEXT("A draw of a request is another one"),First != A.Random(TEXT("chest_7|1|pick|0")) && A.Random(TEXT("x")) != B.Random(TEXT("x")) && A.Random(TEXT("x")) == Make(TEXT("ada"),TEXT("one")).Random(TEXT("x")));
	auto Look = Make(TEXT("ada"),TEXT("one"));
	Look.bPreview = true;
	TestTrue(TEXT("A forecast does not tell it"),First != Look.RandomOf(TEXT("chest_7|1|pick|0")));
	auto Other = Make(TEXT("ada"),TEXT("one"));
	Other.Scope = TEXT("another");
	TestTrue(TEXT("Another world"),First != Other.RandomOf(TEXT("chest_7|1|pick|0")));

	// The secret is there before anybody draws. A first draw that is refused could otherwise be repeated until it is good.
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	Sql.Send(TEXT("fact"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"),1);
	auto Kept = MakeShared<int64>(0);
	auto SecretNow = [&]
	{
		FESQLStatement Q;
		Q.Sql = TEXT("SELECT coalesce(json_extract(body,'$.secret'),0) FROM rule_state WHERE module='rules'");
		Sql.Db->Read(MoveTemp(Q),[Kept](FESQLResult Result) { *Kept = Result.IsSuccess() && Result.Rows.Num() ? Result.Rows[0][0].IntegerValue : 0; });
		Sql.Drain();
		return *Kept;
	};
	const int64 Made = SecretNow();
	Sql.Send(TEXT("lucky"),TEXT(R"({"do":[{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"won","amount":1}]},{"do":"rule_change","key":"gold","amount":-5}]})"),2,TEXT("insufficient"));
	Sql.Send(TEXT("again"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"),3);
	TestTrue(TEXT("Made once, before the first draw"),Made != 0 && SecretNow() == Made);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGReceiptsTest, "UnrealExtendedSQLGameplay.Rules.StoredAnswers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGReceiptsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	auto Answers = [&]
	{
		auto Out = MakeShared<int64>(-1);
		FESQLStatement Q;
		Q.Sql = TEXT("SELECT count(*) FROM rule_receipt");
		Sql.Db->Read(MoveTemp(Q),[Out](FESQLResult Result) { if (Result.IsSuccess()) *Out = Result.Rows[0][0].IntegerValue; });
		Sql.Drain();
		return *Out;
	};
	for (int32 I = 1; I <= 12; ++I) Sql.Send(*(TEXT("work_") + LexToString(I)),TEXT(R"({"do":"rule_change","key":"n","amount":1})"),I);
	TestEqual(TEXT("One answer per request"),Answers(),int64(12));
	FESGRequest Alarm;
	Alarm.Scope = TEXT("test_world");
	Alarm.Issuer = TEXT("alarm");
	Alarm.Now = 12;
	Alarm.bTransient = true;
	const int64 Before = Sql.Db->GetRevision();
	for (int32 I = 0; I < 5; ++I)
	{
		Alarm.Request = TEXT("wake_") + LexToString(I);
		Alarm.Input = TEXT(R"({"do":"rule_wake","limit":16})");
		TestTrue(TEXT("Nothing due"),Sql.Run(Alarm).bAccepted);
	}
	TestTrue(TEXT("A wake without work writes nothing"),Answers() == 12 && Sql.Db->GetRevision() == Before);
	Alarm.Input = TEXT(R"({"do":"rule_change","key":"n","amount":1})");
	TestTrue(TEXT("Host work without a stored answer"),Sql.Run(Alarm).bAccepted && Answers() == 12 && Tests::Value(Sql,TEXT("n"),TEXT("alarm")) == 1);
	int64 Removed = 0;
	auto Forget = [&](int64 Through, int32 Limit)
	{
		ForgetReceipts(Sql.Db.ToSharedRef(),TEXT("test_world"),TEXT("alice"),Through,Limit,[&](FESQLResult Result) { TestTrue(TEXT("forget ") + Result.Message,Result.IsSuccess()); Removed = Result.Changes; });
		Sql.Drain();
	};
	Forget(8,5);
	TestTrue(TEXT("A page of old answers"),Removed == 5 && Answers() == 7);
	Forget(8,5);
	TestTrue(TEXT("The rest up to that revision"),Removed == 3 && Answers() == 4);
	const auto Kept = Sql.Send(TEXT("work_12"),TEXT(R"({"do":"rule_change","key":"n","amount":1})"),12);
	TestTrue(TEXT("Recent answers still protect"),Kept.bReplay && Tests::Value(Sql,TEXT("n")) == 12);
	return true;
}
#endif
