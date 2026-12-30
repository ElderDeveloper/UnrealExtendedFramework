// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGAlarm.h"
#include "ESGSQLFixture.h"
#include "ESGWorldFixture.h"
#include "Misc/FileHelper.h"

namespace ESG::Tests::QuestReader
{
	using namespace ESG::Quests;

	static FString Batch(const TArray<FString>& Steps) { return TEXT("{\"do\":[") + FString::Join(Steps, TEXT(",")) + TEXT("]}"); }
	static FString Noise(int32 Count)
	{
		TArray<FString> Steps;
		Steps.Init(TEXT(R"({"do":"rule_emit","event":"noise"})"), Count);
		return Batch(Steps);
	}

	/** A world in memory. The state can be damaged on purpose between two plans. */
	struct FWorld : World::FFixture
	{
		TArray<FValue> Events;
		int64 Now = 0;

		explicit FWorld(FAutomationTestBase& InTest) : World::FFixture{InTest} {}
		bool Do(const FString& Input, const FString& Actor = TEXT("alice"), const FString& Scope = TEXT("test_world"))
		{
			FESGRequest Request;
			Request.Now = Now;
			Request.Issuer = Actor;
			Request.Scope = Scope;
			Request.Request = TEXT("do_") + LexToString(++Step);
			const auto Outcome = Evaluate(Request, *Parse(Input), State);
			Result = Parse(Outcome.Output);
			Events = Outcome.Events;
			return Test.TestTrue(Input.Left(120) + TEXT(" ") + Outcome.Reason, Outcome.bAccepted);
		}
		bool Settle() { return Do(TEXT(R"({"do":"quest_settle","limit":64})")); }
		bool SettleAll()
		{
			while (Settle())
				if (!Bool(*Result, TEXT("more"))) return true;
			return false;
		}
		const FRow& Run(const TCHAR* Name) const { return *FindRun(*State, Name); }
		FString Status(const TCHAR* Name) const { return Str(Run(Name), TEXT("status")); }
		int64 Count(const TCHAR* Name, const TCHAR* Part) const { const auto* P = ProgressOf(Run(Name), Part); return P ? Int(*P, TEXT("count")) : -1; }
		TArray<const FRow*> Told(const TCHAR* Name) const
		{
			TArray<const FRow*> Found;
			for (const auto& E : Events) if (Str(*E->AsObject(), TEXT("event")) == Name) Found.Add(E->AsObject().Get());
			return Found;
		}
		/** Direct changes, as damage or an operator would make them. */
		FRow& Rules() { State = Parse(Json(*State)); return Ensure(*State, TEXT("rules")); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestAlarmTest, "UnrealExtendedSQLGameplay.Quests.GoesOnByItself",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestAlarmTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	auto Until = [&](const TCHAR* What, TFunctionRef<bool()> Done)
	{
		const double End = FPlatformTime::Seconds() + 20;
		while (!Done() && FPlatformTime::Seconds() < End)
		{
			Sql.Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		return TestTrue(What, Done());
	};
	int32 Looks = 0;
	auto Read = [&](const TCHAR* Key)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("look_") + LexToString(++Looks);
		R.Now = 1000000000;
		R.bPreview = true;
		R.Input = FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"), Key);
		return Int(*Parse(Sql.Run(R).Output), TEXT("value"), -1);
	};
	Sql.Send(TEXT("quests"), TEXT(R"({"do":[
		{"do":"quest_start","run":"sell","quest_id":"sell","steps":[{"quest_step_id":"two","event":"sale","target":2}],
			"rewards":[{"reward_id":"pay","automatic":true,"actions":[{"do":"rule_change","key":"gold","amount":5}]}]},
		{"do":"quest_start","run":"hold","quest_id":"hold","steps":[{"quest_step_id":"gate","duration":50,"when_over":"done"}],
			"rewards":[{"reward_id":"pay","automatic":true,"delay":10,"actions":[{"do":"rule_change","key":"honor","amount":1}]}]},
		{"do":"quest_start","run":"rich","quest_id":"rich","steps":[{"quest_step_id":"save","done_when":{"ask":"rule_read","key":"gold","at_least":5}}],
			"rewards":[{"reward_id":"pay","automatic":true,"actions":[{"do":"rule_change","key":"title","amount":1}]}]},
		{"do":"quest_define","quest_id":"next","version":1,"begins":[{"event":"quest_done","subject":"rich"}],"begins_for":"actor",
			"steps":[{"quest_step_id":"walk","event":"walked","contributors":"owner"}]},
		{"do":"quest_start","run":"never","quest_id":"never","steps":[{"quest_step_id":"x","event":"nothing"}]}]})"));
	auto Alarm = FESGAlarm::Start(Sql.Db.ToSharedRef(), TEXT("test_world"));
	if (!TestTrue(TEXT("Started"), Alarm.IsValid()) || !Until(TEXT("Open for play"), [&] { return Alarm->IsOpen(); })) return false;
	FString Refused;
	Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) Refused += Feature + TEXT(" ") + Result.Reason + TEXT("; "); });
	Until(TEXT("The hold is the first deadline"), [&] { return Alarm->NextDue() == 51; });
	Sql.Send(TEXT("sale_one"), TEXT(R"({"do":"rule_emit","event":"sale"})"), 5);
	Sql.Send(TEXT("sale_two"), TEXT(R"({"do":"rule_emit","event":"sale"})"), 6);
	Until(TEXT("A sale pays, and the payment completes the next quest"), [&] { return Read(TEXT("gold")) == 5 && Read(TEXT("title")) == 1; });
	Sql.Db->SetWorldTimeUs(51000);
	Until(TEXT("The hold ends"), [&] { return Alarm->NextDue() == 61; });
	TestEqual(TEXT("Its reward waits for the delay"), Read(TEXT("honor")), int64(0));
	Sql.Db->SetWorldTimeUs(61000);
	Until(TEXT("The delayed reward arrives"), [&] { return Read(TEXT("honor")) == 1; });
	Until(TEXT("Nothing is left to do"), [&] { return Alarm->NextDue() == -1 && !Sql.Db->NumPending(); });
	TestTrue(TEXT("Nothing was refused ") + Refused, Refused.IsEmpty());
	const int64 Quiet = Sql.Db->GetRevision();
	for (int32 I = 0; I < 100; ++I)
	{
		Sql.Db->Update();
		FPlatformProcess::SleepNoStats(.001f);
	}
	TestEqual(TEXT("A quiet world writes nothing"), Sql.Db->GetRevision(), Quiet);
	Sql.Send(TEXT("other"), TEXT(R"({"do":"rule_emit","event":"sale"})"), 62);
	for (int32 I = 0; I < 100; ++I)
	{
		Sql.Db->Update();
		FPlatformProcess::SleepNoStats(.001f);
	}
	TestEqual(TEXT("An event that nobody waits for costs no second commit"), Sql.Db->GetRevision(), Quiet + 1);
	Alarm.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestLostReaderTest, "UnrealExtendedSQLGameplay.Quests.LostReader",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestLostReaderTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	const TCHAR* Sale = TEXT(R"({"do":"rule_emit","event":"sale"})");
	FWorld W(*this);
	W.Do(TEXT(R"({"do":[
		{"do":"quest_start","run":"sell","quest_id":"sell","steps":[{"quest_step_id":"x","event":"sale","target":9}]},
		{"do":"quest_start","run":"other","quest_id":"other","steps":[{"quest_step_id":"x","event":"other"}]}]})"));
	W.Do(Sale);
	W.Settle();
	// An operator takes the reader away while nothing is lost yet.
	Ensure(W.Rules(), TEXT("readers")).RemoveField(TEXT("quests"));
	W.Do(Sale);
	if (!W.Settle()) return false;
	const auto Told = W.Told(TEXT("quest_reader_restored"));
	TestTrue(TEXT("Told once, nothing missed"), Told.Num() == 1 && Int(*Told[0], TEXT("count"), -1) == 0);
	TestEqual(TEXT("Both sales count"), W.Count(TEXT("sell"), TEXT("x")), int64(2));
	W.Do(Sale);
	W.Settle();
	TestTrue(TEXT("Not told again"), W.Told(TEXT("quest_reader_restored")).IsEmpty() && W.Count(TEXT("sell"), TEXT("x")) == 3);

	// Without the reader the log is free to forget what the quests have not seen.
	Ensure(W.Rules(), TEXT("readers")).RemoveField(TEXT("quests"));
	const int64 Before = Committed(*W.State);
	W.Do(Sale);
	for (int32 I = 0; I < 4; ++I) W.Do(Noise(200));
	W.Do(Sale);
	const int64 Gone = Trimmed(*W.State);
	if (!TestTrue(TEXT("The log has forgotten a sale"), Gone > Before) || !W.Settle()) return false;
	const auto Gap = W.Told(TEXT("quest_reader_restored"));
	TestTrue(TEXT("The gap has a beginning and an end"), Gap.Num() == 1 && Int(*Gap[0], TEXT("to")) == Gone && Int(*Gap[0], TEXT("count")) == Gone - Int(*Gap[0], TEXT("from")) + 1);
	while (Bool(*W.Result, TEXT("more"))) W.Settle();
	TestTrue(TEXT("The quests go on behind the gap"), W.Status(TEXT("other")) == TEXT("active") && W.Count(TEXT("sell"), TEXT("x")) == 4);
	TestEqual(TEXT("The reader is back"), ReaderAt(*W.State, TEXT("quests")), SharedPlace(*W.State));

	// A damaged file: one event is missing in the middle.
	const int64 Hole = Committed(*W.State) + 2;
	W.Do(Batch({Sale, Sale, Sale}));
	Ensure(W.Rules(), TEXT("history")).RemoveField(LexToString(Hole));
	if (!W.Settle()) return false;
	const auto Lost = W.Told(TEXT("quest_reader_restored"));
	TestTrue(TEXT("The missing event is named once"), Lost.Num() == 1 && Int(*Lost[0], TEXT("from")) == Hole && Int(*Lost[0], TEXT("to")) == Hole);
	TestEqual(TEXT("The others count"), W.Count(TEXT("sell"), TEXT("x")), int64(6));

	// A run that reads for itself loses its reader in the middle of a recount.
	W.Do(FString::Printf(TEXT(R"({"do":"quest_start","run":"past","quest_id":"past","after":%lld,"steps":[{"quest_step_id":"x","event":"sale","target":99}]})"), Hole - 2));
	Ensure(W.Rules(), TEXT("readers")).RemoveField(TEXT("quests/past"));
	if (!W.Settle()) return false;
	while (Bool(*W.Result, TEXT("more"))) W.Settle();
	TestEqual(TEXT("It still looks at the past"), W.Count(TEXT("past"), TEXT("x")), int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestHeldRunTest, "UnrealExtendedSQLGameplay.Quests.HeldRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestHeldRunTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	FWorld W(*this);
	W.Do(TEXT(R"({"do":[
		{"do":"quest_start","run":"bad","quest_id":"bad","on_fail":[{"do":"rule_change","key":"fine","amount":-1}],"steps":[{"quest_step_id":"x","event":"sale","target":3}],
			"rewards":[{"reward_id":"g","actions":[{"do":"rule_change","key":"gold","amount":1}]}]},
		{"do":"quest_start","run":"good","quest_id":"good","steps":[{"quest_step_id":"x","event":"sale","target":2}]}]})"));
	// Nothing in the game can write such a record. A broken tool could.
	W.State = Parse(Json(*W.State));
	auto& Data = Ensure(Ensure(Ensure(Ensure(*W.State, TEXT("quests")), TEXT("runs")), TEXT("bad")), TEXT("data"));
	Data.SetStringField(TEXT("text"), FString::ChrN(950000, TEXT('x')));
	W.Do(TEXT(R"({"do":"rule_emit","event":"sale"})"));
	if (!W.Settle()) return false;
	const auto Held = W.Told(TEXT("quest_held"));
	TestTrue(TEXT("One run is put aside with its reason"), Held.Num() == 1 && Str(*Held[0], TEXT("run")) == TEXT("bad") && Str(*Held[0], TEXT("reason")) == TEXT("record_too_large"));
	TestTrue(TEXT("The other one went on"), W.Count(TEXT("good"), TEXT("x")) == 1 && W.Count(TEXT("bad"), TEXT("x")) == 0);
	for (int32 I = 0; I < 25; ++I)
	{
		W.Do(Noise(200));
		W.Settle();
	}
	TestTrue(TEXT("It does not hold back the log of the world"), Trimmed(*W.State) > 4096);
	W.Execute(TEXT(R"({"do":"quest_advance","run":"bad"})"), 0, TEXT("alice"), TEXT("quest_held"));
	W.Do(TEXT(R"({"do":"quest_backlog"})"));
	TestEqual(TEXT("The host finds it"), Str(*Obj(*Obj(*W.Result, TEXT("held")), TEXT("bad")), TEXT("reason")), FString(TEXT("record_too_large")));
	W.Execute(TEXT(R"({"do":"quest_repair","run":"bad"})"), 0, TEXT("alice"), TEXT("history_unavailable"));
	const auto Before = W.State;
	W.Do(TEXT(R"({"do":"quest_fail","run":"bad","reason":"broken"})"));
	TestEqual(TEXT("The host can always end it"), W.Status(TEXT("bad")), FString(TEXT("failed")));
	W.State = Before;
	W.State = Parse(Json(*W.State));
	Ensure(Ensure(Ensure(*W.State, TEXT("quests")), TEXT("runs")), TEXT("bad")).RemoveField(TEXT("data"));
	W.Do(TEXT(R"({"do":"quest_repair","run":"bad","to_now":true})"));
	TestEqual(TEXT("Repaired"), W.Status(TEXT("bad")), FString(TEXT("active")));
	W.Do(TEXT(R"({"do":[{"do":"rule_emit","event":"sale"},{"do":"rule_emit","event":"sale"},{"do":"rule_emit","event":"sale"}]})"));
	W.Settle();
	TestEqual(TEXT("It counts again"), W.Status(TEXT("bad")), FString(TEXT("done")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestOldRecordsTest, "UnrealExtendedSQLGameplay.Quests.OldRecords",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestOldRecordsTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	// The records of the release before this one, written out: no common position, a reader for each run, a payment that a
	// job was carrying, a blocked one without a reason, one that nobody had planned yet, a condition that nobody watches,
	// and one run in the still older place.
	const TCHAR* Old = TEXT(R"({
		"rules":{"seq":6,"trimmed":0,"readers":{"quest_haul":4,"quest_code":2,"quest_saving":4},"history":{
			"1":{"seq":1,"at":0,"event":"quest_started","actor":"alice"},"2":{"seq":2,"at":0,"event":"quest_started","actor":"alice"},
			"3":{"seq":3,"at":1,"event":"press","actor":"bo","subject":"a"},"4":{"seq":4,"at":2,"event":"ore","actor":"bo","amount":2},
			"5":{"seq":5,"at":3,"event":"press","actor":"bo","subject":"b"},"6":{"seq":6,"at":4,"event":"ore","actor":"alice","amount":5}}},
		"quests":{"runs":{
			"haul":{"run":"haul","owner":"alice","quest_id":"haul","status":"active","revision":2,"cursor":4,"clock":2,"opening":0,"backfill_through":0,"needs_steps":1,"admitted":0,"version":1,"repeats":"","ends":"","reuse":"fresh","deadline":0,"can_give_up":false,"roles":{},
				"steps":[{"quest_step_id":"load","event":"ore","counts":"amounts","target":7,"rewards":[{"reward_id":"pay","actions":[{"do":"rule_change","key":"gold","amount":1}]}]}],"rewards":[],
				"progress":{"load":{"status":"open","attempt":1,"opened_after":0,"count":2,"last_actor":"bo","contributions":{"bo":2}}}},
			"past":{"run":"past","owner":"alice","quest_id":"past","status":"done","revision":3,"cursor":3,"clock":1,"ended_at":1,"needs_steps":1,"admitted":0,"version":1,"repeats":"always","steps":[],"rewards":[],"progress":{},"claims":{
				"badge":{"allocation":"owner","step":"","quest_reward":true,"earned":3,"version":1,"automatic":true,"recipients":{"alice":""},"jobs":{"alice":"quest_delivery_1"},"actions":[{"do":"rule_change","key":"badge","amount":1}]},
				"crate":{"allocation":"owner","step":"","quest_reward":true,"earned":3,"version":1,"automatic":true,"recipients":{"alice":""},"jobs":{"alice":"quest_delivery_0"},"blocked":{"alice":true},
					"ready_when":{"ask":"rule_read","key":"room","is":1},"actions":[{"do":"rule_change","key":"crate","amount":1}]},
				"letter":{"allocation":"owner","step":"","quest_reward":true,"earned":3,"version":1,"automatic":true,"recipients":{"alice":""},"actions":[{"do":"rule_change","key":"letter","amount":1}]}}},
			"saving":{"run":"saving","owner":"alice","quest_id":"saving","status":"active","revision":1,"cursor":4,"clock":2,"opening":0,"backfill_through":0,"needs_steps":1,"admitted":0,"version":1,"repeats":"","rewards":[],
				"steps":[{"quest_step_id":"full","done_when":{"ask":"rule_read","key":"coins","at_least":5}}],"progress":{"full":{"status":"open","attempt":1,"opened_after":0,"count":0}}}},
			"code":{"run":"code","owner":"alice","quest_id":"code","status":"active","revision":1,"cursor":2,"clock":0,"needs_steps":1,"admitted":0,"version":1,"repeats":"",
				"steps":[{"quest_step_id":"abc","event":"press","counts":"in_order","sequence":["x","a","b","c"]}],"rewards":[],
				"progress":{"abc":{"status":"open","attempt":1,"opened_after":0,"count":1,"contributions":{"cy":1},"last_actor":"cy"}}}}})");
	FWorld W(*this);
	W.Do(TEXT(R"({"do":"rule_later","job":"quest_delivery_1","duration":10,"actions":[{"do":"quest_auto_claim","run":"past","reward_id":"badge","job":"quest_delivery_1"}]})"));
	const auto Saved = Parse(Old);
	W.Rules().Values.Append(Obj(*Saved, TEXT("rules"))->Values);
	W.State->SetField(TEXT("quests"), Saved->TryGetField(TEXT("quests")));
	if (!TestTrue(TEXT("Readable"), FindRun(*W.State, TEXT("code")) && FindRun(*W.State, TEXT("haul")))) return false;
	W.Now = 10;
	W.Do(TEXT(R"({"do":"rule_open","session":"new_version"})"));
	while (Bool(*W.Result, TEXT("more"))) W.Do(TEXT(R"({"do":"rule_open","session":"new_version"})"));
	TestTrue(TEXT("Every run lies in the family"), Obj(*Rows(*W.State, TEXT("runs")), TEXT("code")) && !Rows(*W.State, TEXT("code")));
	W.Settle();
	while (Bool(*W.Result, TEXT("more"))) W.Settle();
	TestTrue(TEXT("Unread events count, in their order"), W.Status(TEXT("haul")) == TEXT("done") && W.Count(TEXT("code"), TEXT("abc")) == 3);
	W.Do(TEXT(R"({"do":"rule_emit","event":"press","subject":"c"})"));
	W.Settle();
	TestEqual(TEXT("The code goes on where it was"), W.Status(TEXT("code")), FString(TEXT("done")));
	const FRow* Shares = Obj(*ProgressOf(W.Run(TEXT("code")), TEXT("abc")), TEXT("contributions"));
	TestTrue(TEXT("Nobody loses a share"), Shares && Int(*Shares, TEXT("cy")) == 1 && Int(*Shares, TEXT("bo")) == 2 && Int(*Shares, TEXT("alice")) == 1);
	auto Value = [&](const TCHAR* Key)
	{
		const FRow* Facts = Obj(*Obj(*W.State, TEXT("rules")), TEXT("facts"));
		const FRow* Own = Facts ? Obj(*Facts, TEXT("alice")) : nullptr;
		return Own ? Int(*Own, Key) : 0;
	};
	TestEqual(TEXT("The old job still brings its payment"), Value(TEXT("badge")), int64(0));
	TestEqual(TEXT("What nobody had planned is paid as well"), Value(TEXT("letter")), int64(1));
	W.Do(TEXT(R"({"do":"rule_fact","key":"coins","value":5})"));
	TestEqual(TEXT("From now on somebody watches"), NextWork(*W.State, W.Now), W.Now);
	W.Do(TEXT(R"({"do":"rule_wake","limit":8})"));
	W.Do(TEXT(R"({"do":"rule_fact","key":"room","value":1})"));
	W.Settle();
	TestTrue(TEXT("Each payment arrives once"), Value(TEXT("badge")) == 1 && Value(TEXT("crate")) == 1 && Value(TEXT("letter")) == 1);
	TestEqual(TEXT("The old condition came true"), W.Status(TEXT("saving")), FString(TEXT("done")));
	W.Do(TEXT(R"({"do":"quest_claim","run":"haul","reward_id":"pay"})"));
	W.Now = 100;
	W.Do(TEXT(R"({"do":"rule_prune","before":100,"feature":"quests"})"));
	TestTrue(TEXT("Finished old runs can leave"), !FindRun(*W.State, TEXT("haul")) && !FindRun(*W.State, TEXT("past")) && !FindRun(*W.State, TEXT("code")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestOldWorldsTest, "UnrealExtendedSQLGameplay.Quests.OldWorlds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestOldWorldsTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	// Records that an earlier release has written in the middle of a game, what happened afterwards and how it must end.
	FString Path, Text;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ESGQuestOldWorlds="), Path))
	{
		AddInfo(TEXT("Skipped. Name a file with -ESGQuestOldWorlds."));
		return true;
	}
	if (!TestTrue(TEXT("The file can be read"), FFileHelper::LoadFileToString(Text, *Path))) return false;
	const auto File = Parse(Text);
	if (!TestTrue(TEXT("At least one saved world"), !Arr(*File, TEXT("cases")).IsEmpty())) return false;
	int32 Played = 0, Wrong = 0;
	for (const auto& V : Arr(*File, TEXT("cases")))
	{
		if (!TestNotNull(TEXT("Saved world object"), AsRow(V))) return false;
		const FRow& Case = *AsRow(V);
		const FString Run = Case.HasField(TEXT("run")) ? Str(Case, TEXT("run")) : TEXT("r");
		const FString Scope = Case.HasField(TEXT("scope")) ? Str(Case, TEXT("scope")) : TEXT("test_world");
		const FString Actor = Case.HasField(TEXT("actor")) ? Str(Case, TEXT("actor")) : TEXT("alice");
		if (!TestTrue(TEXT("Valid saved run, scope and actor"), Id(Run) && Id(Scope) && Id(Actor)) ||
			!TestTrue(TEXT("Saved state and expected ending"), Obj(Case, TEXT("state")) && Obj(Case, TEXT("steps")) &&
				Obj(Case, TEXT("claims")) && !Str(Case, TEXT("status")).IsEmpty() &&
				Case.HasTypedField<EJson::Array>(TEXT("events")))) return false;
		FWorld W(*this);
		W.State = Clone(*Obj(Case, TEXT("state")));
		W.Now = Int(Case, TEXT("now"));
		// Half of them go on with an alarm that looks after every event, the others with one that looks at the end.
		const bool bOften = Played++ % 2 == 0;
		auto Pages = [&](const TCHAR* Plan)
		{
			do { if (!W.Do(Plan, Actor, Scope)) return false; } while (Bool(*W.Result, TEXT("more")));
			return true;
		};
		if (!Pages(TEXT(R"({"do":"rule_open","session":"new_version","limit":1})"))) return false;
		auto Settle = [&] { return Pages(TEXT(R"({"do":"quest_settle","limit":64})")); };
		for (const auto& E : Arr(Case, TEXT("events")))
		{
			if (!TestTrue(TEXT("Follow-up plan"), AsRow(E) && Obj(*AsRow(E), TEXT("plan")))) return false;
			W.Now = Int(*AsRow(E), TEXT("at"));
			if (!W.Do(Json(*Obj(*AsRow(E), TEXT("plan"))), Actor, Scope) || (bOften && !Settle())) return false;
		}
		W.Now = Int(Case, TEXT("end"));
		if (!Settle() || !TestNotNull(TEXT("Saved quest run ") + Run, FindRun(*W.State, Run))) return false;
		FString Got = W.Status(*Run), Want = Str(Case, TEXT("status"));
		for (const FString& Step : SortedKeys(*Obj(Case, TEXT("steps"))))
		{
			const FRow* P = ProgressOf(W.Run(*Run), Step);
			if (!TestNotNull(TEXT("Expected progress for ") + Step, Obj(*Obj(Case, TEXT("steps")), Step))) return false;
			const FRow& Goal = *Obj(*Obj(Case, TEXT("steps")), Step);
			Got += FString::Printf(TEXT(" %s %s %lld"), *Step, P ? *Str(*P, TEXT("status")) : TEXT("none"), P ? Int(*P, TEXT("count")) : 0);
			Want += FString::Printf(TEXT(" %s %s %lld"), *Step, *Str(Goal, TEXT("status")), Int(Goal, TEXT("count")));
		}
		for (const FString& Person : SortedKeys(*Obj(Case, TEXT("claims"))))
		{
			if (!TestTrue(TEXT("Expected claims for ") + Person, Obj(Case, TEXT("claims"))->HasTypedField<EJson::Array>(Person))) return false;
			FRow Seen;
			VisibleClaims(W.Run(*Run), Person, Seen);
			for (const FString& Key : Obj(Seen, TEXT("claims")) ? SortedKeys(*Obj(Seen, TEXT("claims"))) : TArray<FString>()) Got += TEXT(" ") + Person + TEXT(":") + Key;
			for (const auto& Key : Arr(*Obj(Case, TEXT("claims")), Person)) Want += TEXT(" ") + Person + TEXT(":") + Key->AsString();
		}
		if (!Got.Equals(Want, ESearchCase::CaseSensitive) && ++Wrong <= 5) AddError(FString::Printf(TEXT("%s\n got  %s\n want %s"), *Str(Case, TEXT("name")), *Got, *Want));
	}
	AddInfo(FString::Printf(TEXT("%d worlds of an earlier release went on"), Played));
	TestEqual(TEXT("Different endings"), Wrong, 0);
	return Played > 0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestOnlyTheirsTest, "UnrealExtendedSQLGameplay.Quests.OnlyThoseWhoWait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestOnlyTheirsTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	FWorld W(*this);
	for (int32 Page = 0; Page < 5; ++Page)
	{
		TArray<FString> Steps;
		for (int32 I = 0; I < 100; ++I)
			Steps.Add(FString::Printf(TEXT(R"({"do":"quest_start","run":"r%d","quest_id":"q%d","owner":"p%d","steps":[{"quest_step_id":"x","event":"item_sold","filter":{"item":"i%d"},"target":2},{"quest_step_id":"y","event":"slept"}]})"),
				Page * 100 + I, Page * 100 + I, I, Page * 100 + I));
		if (!W.Do(Batch(Steps))) return false;
	}
	while (W.Settle() && Bool(*W.Result, TEXT("more"))) {}
	auto Runs = [&]
	{
		TMap<FString, FString> Texts;
		EachRun(*W.State, [&](const FString& Run, const FRow& S) { Texts.Add(Run, Json(S)); return true; });
		return Texts;
	};
	const auto Before = Runs();
	W.Do(TEXT(R"({"do":"rule_emit","event":"item_sold","item":"i77"})"));
	W.Settle();
	TestEqual(TEXT("One quest had something to do"), Int(*W.Result, TEXT("count")), int64(1));
	int32 Changed = 0;
	for (const auto& Pair : Runs()) Changed += !Before.FindChecked(Pair.Key).Equals(Pair.Value, ESearchCase::CaseSensitive);
	TestEqual(TEXT("One record of five hundred is written"), Changed, 1);
	TestEqual(TEXT("Everybody has seen the event"), Reached(*W.State, TEXT("r1"), W.Run(TEXT("r1"))), Committed(*W.State));
	TestEqual(TEXT("Nothing is due without a new event"), NextWork(*W.State, W.Now), int64(-1));
	W.Do(TEXT(R"({"do":"rule_emit","event":"rain"})"));
	TestEqual(TEXT("An event that nobody waits for wakes nobody"), NextWork(*W.State, W.Now), int64(-1));
	W.Do(Noise(200));
	W.Do(Noise(200));
	TestEqual(TEXT("But the reader moves on before it holds back the log, and names the time since when it is due"), NextWork(*W.State, 5), int64(0));
	W.Settle();
	TestEqual(TEXT("Then it sleeps again"), NextWork(*W.State, 5), int64(-1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestCampaignTest, "UnrealExtendedSQLGameplay.Quests.LongCampaign",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestCampaignTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	// Three thousand jobs of four players, each with a payment by itself. The save must stay as small as after ten.
	FWorld W(*this);
	int32 Rows = 0, Most = 0;
	for (int32 Day = 0; Day < 75; ++Day)
	{
		W.Now = Day * 1000;
		TArray<FString> Steps;
		for (int32 I = 0; I < 40; ++I)
			Steps.Add(FString::Printf(TEXT(R"({"do":"quest_start","run":"d%d_%d","quest_id":"job_%d","owner":"p%d","repeats":"always","steps":[{"quest_step_id":"x","event":"day_done"}],
				"rewards":[{"reward_id":"g","automatic":true,"actions":[{"do":"rule_change","key":"gold","amount":1}]}]})"), Day, I, I / 4, I % 4));
		Steps.Add(TEXT(R"({"do":"rule_emit","event":"day_done"})"));
		if (!W.Do(Batch(Steps))) return false;
		do { if (!W.Settle()) return false; } while (Bool(*W.Result, TEXT("more")) || NextWork(*W.State, W.Now) >= 0);
		W.Do(FString::Printf(TEXT(R"({"do":"rule_prune","before":%lld,"limit":256})"), FMath::Max<int64>(0, W.Now - 1500)));
		Rows = 0;
		for (const auto& Family : Obj(*W.State, TEXT("quests"))->Values) Rows += Family.Value->AsObject()->Values.Num();
		if (Day == 9) Most = Rows;
	}
	TestEqual(TEXT("The records do not grow with the days"), Rows, Most);
	W.Do(TEXT(R"({"do":"quest_status","quest_id":"job_3"})"), TEXT("p1"));
	TestEqual(TEXT("The past is still known"), Int(*W.Result, TEXT("done")), int64(75));
	W.Do(TEXT(R"({"do":"rule_read","key":"gold"})"), TEXT("p1"));
	TestEqual(TEXT("Every job was paid once"), Int(*W.Result, TEXT("value")), int64(750));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestSameAnswerTest, "UnrealExtendedSQLGameplay.Quests.TogetherAsAlone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestSameAnswerTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	// The same random quests and events twice: every run reads each event for itself, or all share pages of random size.
	int32 Seed = 20261227, Trials = 40;
	FParse::Value(FCommandLine::Get(), TEXT("ESGQuestSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESGQuestTrials="), Trials);
	FRandomStream Random(Seed);
	auto Pick = [&](std::initializer_list<const TCHAR*> Words) { return FString(*(Words.begin() + Random.RandHelper(int32(Words.size())))); };
	for (int32 Trial = 0; Trial < Trials; ++Trial)
	{
		FWorld Alone(*this), Together(*this);
		TArray<FString> Starts, Names;
		for (int32 Q = 0; Q < 12; ++Q)
		{
			TArray<FString> Steps;
			const int32 Count = Random.RandRange(1, 4);
			for (int32 I = 0; I < Count; ++I)
			{
				FString Step = FString::Printf(TEXT(R"({"quest_step_id":"s%d","event":"%s","priority":%d)"), I, *Pick({TEXT("ore"), TEXT("wood")}), Random.RandRange(0, 3));
				const FString Mode = Pick({TEXT("events"), TEXT("amounts"), TEXT("different"), TEXT("sum")});
				Step += FString::Printf(TEXT(R"(,"counts":"%s","target":%d)"), *Mode, Random.RandRange(1, Mode == TEXT("different") ? 3 : 6));
				if (Mode == TEXT("sum")) Step += TEXT(R"(,"count_key":"delta")");
				if (Random.RandHelper(3) == 0) Step += FString::Printf(TEXT(R"(,"filter":{"tier":{"min":%d}})"), Random.RandRange(1, 3));
				if (Random.RandHelper(4) == 0) Step += TEXT(R"(,"contributors":"owner")");
				if (I && Random.RandHelper(2)) Step += FString::Printf(TEXT(R"(,"needs":["s%d"])"), Random.RandHelper(I));
				if (Random.RandHelper(3) == 0) Step += FString::Printf(TEXT(R"(,"duration":%d,%s)"), Random.RandRange(2, 20),
					*Pick({TEXT("\"when_over\":\"done\""), TEXT("\"if_missed\":\"skip\""), TEXT("\"if_missed\":\"restart\""), TEXT("\"if_missed\":\"fail\"")}));
				if (Random.RandHelper(5) == 0) Step += FString::Printf(TEXT(R"(,"done_when":{"ask":"rule_read","owner":"bank","key":"gold","at_least":%d})"), Random.RandRange(3, 9));
				if (Random.RandHelper(6) == 0) Step += FString::Printf(TEXT(R"(,"fail_when":{"ask":"rule_read","owner":"bank","key":"alarm","at_least":%d})"), Random.RandRange(2, 4));
				if (Random.RandHelper(3) == 0) Step += TEXT(R"(,"since":"run_start")");
				Steps.Add(Step + TEXT("}"));
			}
			Names.Add(FString::Printf(TEXT("r%02d"), Q));
			Starts.Add(FString::Printf(TEXT(R"({"do":"quest_start","run":"%s","quest_id":"q%d","owner":"%s",%s"steps":[%s],"rewards":[{"reward_id":"g","actions":[{"do":"rule_change","key":"won","amount":1}]}]})"),
				*Names.Last(), Q, *Pick({TEXT("ada"), TEXT("bo")}), Random.RandHelper(3) ? TEXT("") : *FString::Printf(TEXT("\"deadline\":%d,"), Random.RandRange(5, 60)), *FString::Join(Steps, TEXT(","))));
		}
		if (!Alone.Do(Batch(Starts)) || !Together.Do(Batch(Starts))) return false;
		const FString Each = TEXT(R"({"do":[)") + FString::JoinBy(Names, TEXT(","), [](const FString& Run) { return FString::Printf(TEXT(R"({"do":"quest_advance","run":"%s","limit":1})"), *Run); }) + TEXT("]}");
		int64 Now = 0;
		for (int32 E = 0; E < 30; ++E)
		{
			Now += Random.RandHelper(4);
			Alone.Now = Together.Now = Now;
			const FString Event = Random.RandHelper(5) == 0 ?
				FString::Printf(TEXT(R"({"do":"rule_change","owner":"bank","key":"%s","amount":1})"), *Pick({TEXT("gold"), TEXT("alarm"), TEXT("silver")})) :
				FString::Printf(TEXT(R"({"do":"rule_emit","event":"%s","actor":"%s","subject":"%s","amount":%d,"delta":%d,"tier":%d})"), *Pick({TEXT("ore"), TEXT("wood"), TEXT("rain")}),
					*Pick({TEXT("ada"), TEXT("bo"), TEXT("cy")}), *Pick({TEXT("a"), TEXT("b"), TEXT("c")}), Random.RandRange(1, 3), Random.RandRange(-2, 3), Random.RandRange(1, 3));
			if (!Alone.Do(Event) || !Together.Do(Event)) return false;
			// Everything that is new, one event at a time for each run.
			while (Committed(*Alone.State) > 0)
			{
				const int64 End = Committed(*Alone.State);
				bool bLeft = false;
				for (const FString& Run : Names) bLeft |= IsActive(Alone.Run(*Run)) && Reached(*Alone.State, Run, Alone.Run(*Run)) < End;
				if (!Alone.Do(Each)) return false;
				if (!bLeft) break;
			}
			if (Together.Do(FString::Printf(TEXT(R"({"do":"quest_settle","limit":%d})"), Random.RandRange(1, 5))))
				while (Bool(*Together.Result, TEXT("more"))) Together.Do(FString::Printf(TEXT(R"({"do":"quest_settle","limit":%d})"), Random.RandRange(1, 5)));
		}
		auto Text = [](const FRow& S)
		{
			// What the players see and what they have earned. Reading positions and sequence numbers of the own events differ.
			FRow Copy;
			for (const TCHAR* Field : {TEXT("status"), TEXT("reason"), TEXT("ended_at"), TEXT("blocking")}) if (S.HasField(Field)) Copy.SetField(Field, S.TryGetField(Field));
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const FString Name = Str(*AsRow(V), TEXT("quest_step_id"));
				const auto* P = ProgressOf(S, Name);
				auto& Item = Ensure(Copy, Name);
				for (const TCHAR* Field : {TEXT("status"), TEXT("reason"), TEXT("count"), TEXT("attempt"), TEXT("due"), TEXT("contributions"), TEXT("last_actor"), TEXT("actor")})
					if (P && P->HasField(Field)) Item.SetField(Field, P->TryGetField(Field));
			}
			return Json(Copy);
		};
		for (const FString& Run : Names)
			if (const FString A = Text(Alone.Run(*Run)), B = Text(Together.Run(*Run)); !A.Equals(B, ESearchCase::CaseSensitive))
			{
				AddError(FString::Printf(TEXT("Trial %d, %s\n alone    %s\n together %s\n %s"), Trial, *Run, *A, *B, *Json(Alone.Run(*Run)).Left(2500)));
				return false;
			}
	}
	return true;
}

// Quests that begin each other for ever are a hint for the author, and only those.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestCircleTest, "UnrealExtendedSQLGameplay.Quests.PointsOutCircles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestCircleTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	FWorld W(*this);
	auto Circle = [&](const TCHAR* Quest, const TCHAR* Terms)
	{
		W.Do(FString::Printf(TEXT(R"({"do":"quest_define","quest_id":"%s","steps":[{"quest_step_id":"x","event":"go"}],%s})"), Quest, Terms));
		TArray<FString> Way;
		for (const auto& V : Arr(*W.Result, TEXT("circle"))) Way.Add(V->AsString());
		return FString::Join(Way, TEXT(" "));
	};
	TestEqual(TEXT("Nobody knows the evening yet"), Circle(TEXT("day"), TEXT(R"("repeats":"always","rewards":[{"reward_id":"next","actions":[{"do":"quest_start","quest_id":"evening","run":"$claim"}]}])")), FString());
	TestEqual(TEXT("The evening leads nowhere"), Circle(TEXT("evening"), TEXT(R"("repeats":"always")")), FString());
	TestEqual(TEXT("The night waits for one and leads to the other"), Circle(TEXT("night"), TEXT(R"("repeats":"always","begins":[{"event":"quest_done","subject":"evening"}],"begins_for":"event_owner",
		"rewards":[{"reward_id":"next","choices":{"up":{"actions":[{"do":"quest_start","quest_id":"day","run":"$claim"}]}}}])")), FString(TEXT("night day evening")));
	TestEqual(TEXT("What comes once ends every circle"), Circle(TEXT("first"), TEXT(R"("begins":[{"event":"quest_done","subject":"first"}],"begins_for":"event_owner")")), FString());
	TestEqual(TEXT("So does a limit"), Circle(TEXT("third"), TEXT(R"("repeats":"always","most_runs":3,"begins":[{"event":"quest_done","subject":"third"}],"begins_for":"event_owner")")), FString());
	return TestEqual(TEXT("A quest that waits for any other one also waits for itself"), Circle(TEXT("chores"), TEXT(R"("repeats":"always","begins":[{"event":"quest_done"}],"begins_for":"event_owner")")), FString(TEXT("chores")));
}

// A run counts the days of the world since it began, also one that an earlier build has begun without writing the day down.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestDaysTest, "UnrealExtendedSQLGameplay.Quests.DaysOfAnOlderRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestDaysTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	FWorld W(*this);
	const int64 Hour = 3600000;
	W.Now = 30 * Hour;
	if (!W.Do(TEXT(R"({"do":"quest_start","run":"a","quest_id":"a","steps":[{"quest_step_id":"x","event":"go"}]})"))) return false;
	auto Days = [&](int64 At) { W.Now = At * Hour; W.Do(TEXT(R"({"do":"quest_days","run":"a"})")); return Int(*W.Result, TEXT("value"), -1); };
	TestEqual(TEXT("Still its first day"), Days(47), int64(0));
	TestEqual(TEXT("The day after"), Days(48), int64(1));
	W.State = Parse(Json(*W.State));
	Ensure(Ensure(Ensure(*W.State, TEXT("quests")), TEXT("runs")), TEXT("a")).RemoveField(TEXT("begun_day"));
	return TestEqual(TEXT("An older run remembers when it began"), Days(97), int64(3));
}

// A look at the work inside of a plan must not be taken for the work after the plan.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestOverviewTest, "UnrealExtendedSQLGameplay.Quests.OverviewInsideAPlan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestOverviewTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	FWorld W(*this);
	if (!W.Do(Batch({TEXT(R"({"do":"quest_start","run":"a","quest_id":"a","steps":[{"quest_step_id":"x","event":"go"}]})"), TEXT(R"({"do":"quest_backlog"})"),
		TEXT(R"({"do":"quest_start","run":"b","quest_id":"b","steps":[{"quest_step_id":"x","event":"go","duration":10}]})")}))) return false;
	return TestEqual(TEXT("The alarm knows the quest that came after the look"), Quests::NextWork(*W.State, W.Now), int64(11));
}

// Quests follow every plan of the world. So a plan that nobody asks about must not touch a single row of them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestWatchTest, "UnrealExtendedSQLGameplay.Quests.WatchesWhatIsAsked",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGQuestWatchTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::QuestReader;
	if (!Enable(TEXT("attributes"))) return TestTrue(TEXT("Attributes"), false);
	FWorld W(*this);
	if (!W.Do(Batch({TEXT(R"({"do":"attribute_add","owner":"alice","attributes":{"strength":{"amount":5}}})"), TEXT(R"({"do":"attribute_add","owner":"goblin","attributes":{"health":{"kind":"pool","amount":50}}})"),
		TEXT(R"({"do":"attribute_add","owner":"pet","links":{"master":"alice"},"attributes":{"power":{"formula":{"of":"master","attribute":"strength","times":2}}}})")}))) return false;
	TestFalse(TEXT("Without a quest no hit matters"), CanMatter(*W.State, TEXT("alice")));
	TArray<FString> Quests;
	for (int32 I = 0; I < 200; ++I)
		Quests.Add(FString::Printf(TEXT(R"({"do":"quest_start","run":"q%d","quest_id":"q%d","steps":[{"quest_step_id":"rich","measure":{"key":"gold_%d"},"target":5}]})"), I, I, I));
	Quests.Add(TEXT(R"({"do":"quest_start","run":"pet","quest_id":"pet","steps":[{"quest_step_id":"strong","measure":{"ask":"attribute_amount","owner":"pet","attribute":"power"},"target":20}]})"));
	if (!W.Do(Batch(Quests)) || !W.SettleAll()) return false;
	TestTrue(TEXT("The pet matters"), CanMatter(*W.State, TEXT("pet")));
	TestTrue(TEXT("So does its master, whose strength it borrows"), CanMatter(*W.State, TEXT("alice")));
	TestFalse(TEXT("A goblin does not"), CanMatter(*W.State, TEXT("goblin")));

	const FRow* Before = Obj(*W.State, TEXT("quests"));
	if (!W.Do(TEXT(R"({"do":"attribute_change","owner":"goblin","attribute":"health","amount":-5})")) || !W.Do(TEXT(R"({"do":"rule_fact","key":"iron","value":3})")) || !W.Do(TEXT(R"({"do":"rule_fact","owner":"bo","key":"gold_7","value":9})"))) return false;
	TestTrue(TEXT("Nobody asks about this, so no row of the quests is another one"), Before == Obj(*W.State, TEXT("quests")));
	if (!W.Do(TEXT(R"({"do":"rule_fact","key":"gold_7","value":4})"))) return false;
	TestTrue(TEXT("An answer that decides nothing leaves no trace either"), Before == Obj(*W.State, TEXT("quests")));
	if (!W.Do(TEXT(R"({"do":"rule_fact","key":"gold_7","value":5})"))) return false;
	TestEqual(TEXT("One run waits to be asked"), NextWork(*W.State, W.Now), W.Now);
	W.SettleAll();
	TestEqual(TEXT("It is done"), W.Status(TEXT("q7")), FString(TEXT("done")));
	TestEqual(TEXT("Its neighbour is not"), W.Status(TEXT("q8")), FString(TEXT("active")));
	// For the log only: what watching costs a hit that nobody asks about, and a purse of somebody who has 200 open wishes.
	auto Cost = [&](const TCHAR* Input)
	{
		TSharedRef<FJsonObject> State = Share(*W.State);
		const auto Plan = Parse(Input);
		FESGRequest Request;
		Request.Now = W.Now;
		Request.Issuer = TEXT("alice");
		Request.Scope = TEXT("test_world");
		const double Start = FPlatformTime::Seconds();
		for (int32 I = 0; I < 300; ++I)
		{
			Request.Request = TEXT("cost_") + LexToString(I);
			Evaluate(Request, *Plan, State);
		}
		return (FPlatformTime::Seconds() - Start) / 300 * 1e6;
	};
	const TCHAR* Hit = TEXT(R"({"do":"attribute_change","owner":"goblin","attribute":"health","amount":-0.01})");
	const TCHAR* Purse = TEXT(R"({"do":"rule_change","key":"gold_9","amount":-1,"min":-100000})");
	const double HitCost = Cost(Hit), PurseCost = Cost(Purse);
	const auto Quests_ = W.State->TryGetField(TEXT("quests"));
	W.State = Share(*W.State);
	W.State->RemoveField(TEXT("quests"));
	AddInfo(FString::Printf(TEXT("A hit takes %.0f us with 201 watching quests and %.0f without, a purse %.0f and %.0f"), HitCost, Cost(Hit), PurseCost, Cost(Purse)));
	W.State->SetField(TEXT("quests"), Quests_);
	W.Do(TEXT(R"({"do":"attribute_modify","owner":"alice","source":"ring","parts":[{"key":"a","attribute":"strength","op":"add","amount":5}]})"));
	W.SettleAll();
	TestEqual(TEXT("The ring of the master decides for the pet"), W.Status(TEXT("pet")), FString(TEXT("done")));
	return TestEqual(TEXT("Nothing is left to do"), NextWork(*W.State, W.Now), int64(-1));
}
#endif
