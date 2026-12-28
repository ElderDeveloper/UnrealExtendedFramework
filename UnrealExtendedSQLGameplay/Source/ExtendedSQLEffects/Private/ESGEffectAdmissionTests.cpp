// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGEffectSubsystem.h"
#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectAdmissionSQL,TEXT("UnrealExtendedSQLGameplay.Effects.AdmissionSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectAdmissionSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":500},"energy":{"kind":"pool","amount":5}}},
		{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":500}}},
		{"do":"effect_define","effect":"prick","on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"effect_apply","effect":"thorns","owner":"wolf","origin":"wolf","lifetime":"endless","alters":[{"attribute":"health","times":1}],
		 "starts":[{"on":"altered","whom":"striker","effect":"prick"}]},
		{"do":"effect_apply","effect":"burn","owner":"wolf","origin":"hero","duration_ms":73,"period_ms":1,
		 "on_tick":[{"attribute":"health","amount":-1}]}
	]})")).bAccepted) return false;
	FESGRequest R;
	R.Request = TEXT("purchase");
	R.Issuer = TEXT("alice");
	R.Scope = TEXT("test_world");
	R.Now = 73;
	R.Input = TEXT(R"({"do":[
		{"do":"attribute_change","owner":"wolf","attribute":"energy","amount":-2},
		{"do":"effect_hit","owner":"wolf","attribute":"health","amount":1}
	]})");
	auto Submit = [&]()
	{
		auto Outcome = MakeShared<FESGResult>();
		FESGEffectAlarm::SubmitAfterDue(T.Db.ToSharedRef(),R,[Outcome](FESGResult Reply){ *Outcome=MoveTemp(Reply); });
		T.Drain();
		return *Outcome;
	};
	const auto Wait = T.Run(R);
	if (!TestTrue(TEXT("No receipt before the alarm catches up"), !Wait.bTerminal && Wait.Reason == TEXT("alarm_first") &&
		Wait.Events.IsEmpty())) return false;
	R.bPreview = true;
	TestTrue(TEXT("Preview never drives a real wake"), Submit().Reason == TEXT("alarm_first"));
	R.bPreview = false;
	if (!T.Reopen()) return false;
	const auto Energy = TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"energy"})");
	const auto Life = TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"health"})");
	TestEqual(TEXT("Price rolled back"),Int(*Parse(T.Send(TEXT("unspent"),Energy).Output),TEXT("amount")),int64(5));
	TestEqual(TEXT("Earlier ticks rolled back"),Int(*Parse(T.Send(TEXT("unhurt"),Life).Output),TEXT("amount")),int64(500));
	const auto Bought = Submit();
	if (!TestTrue(TEXT("Same request after drain ") + Bought.Reason, Bought.bTerminal && Bought.bAccepted && !Bought.bReplay))
		return false;
	TestEqual(TEXT("Price charged once"),Int(*Parse(T.Send(TEXT("paid"),Energy,73).Output),TEXT("amount")),int64(3));
	TestEqual(TEXT("72 earlier losses then one heal"),Int(*Parse(T.Send(TEXT("hurt"),Life,73).Output),TEXT("amount")),int64(429));
	if (!T.Reopen()) return false;
	const auto Replay = Submit();
	TestTrue(TEXT("Receipt replay does not run a wake"),Replay.bReplay && Replay.Events.IsEmpty() && Replay.Revision==Bought.Revision);
	// Every tick owns an independent reflection budget, including the 65th. Each reflection belongs to the moment of
	// its tick, so the pages that caught up have delivered it already.
	T.Send(TEXT("first_child"),TEXT(R"({"do":"effect_dispatch","child":"child_1"})"),73,TEXT("settled"));
	T.Send(TEXT("last_child"),TEXT(R"({"do":"effect_dispatch","child":"child_72"})"),73,TEXT("settled"));
	T.Send(TEXT("no_child"),TEXT(R"({"do":"effect_dispatch","child":"child_73"})"),73,TEXT("unknown_child"));
	if (!T.Reopen()) return false;
	const auto ReturnHit = TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})");
	TestEqual(TEXT("All reflected periodic hits delivered"),Int(*Parse(T.Send(TEXT("reflected"),ReturnHit,73).Output),TEXT("amount")),int64(428));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectParkedGraphSQL,TEXT("UnrealExtendedSQLGameplay.Effects.ParkedGraphSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectParkedGraphSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"a","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"attribute_add","owner":"b","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"attribute_add","owner":"c","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"attribute_add","owner":"d","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_apply","owner":"c","origin":"a","effect":"same","duration_ms":1100,"period_ms":900,
		 "on_tick":[{"attribute":"health","amount":{"attribute":"health","of":"origin","when":"tick","times":-0.1}}]},
		{"do":"effect_apply","owner":"a","effect":"pending","duration_ms":1100,"period_ms":900,
		 "on_tick":[{"attribute":"health","amount":{"given":"damage"}}]},
		{"do":"effect_apply","owner":"d","origin":"c","effect":"later","duration_ms":1100,"period_ms":975,
		 "on_tick":[{"attribute":"health","amount":{"attribute":"health","of":"origin","when":"tick","times":-0.1}}]},
		{"do":"effect_apply","owner":"b","origin":"a","effect":"pinned","duration_ms":1100,"period_ms":1000,
		 "on_tick":[{"attribute":"health","amount":{"attribute":"health","of":"origin","when":"start","times":-0.1}}]}
	]})")).bAccepted) return false;
	const auto Wake = TEXT(R"({"do":"effect_advance","limit":1})");
	const auto Status=Parse(T.Send(TEXT("late"),Wake,1000).Output);
	TestTrue(TEXT("Provider and both live dependents parked"),Int(*Status,TEXT("parked"))==3 && Int(*Status,TEXT("next"))==1100);
	auto Read = [&](const TCHAR* Key, const TCHAR* Owner)
	{
		const auto Input=FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"%s","attribute":"health"})"),Owner);
		return Int(*Parse(T.Send(Key,*Input,1000).Output),TEXT("amount"));
	};
	TestEqual(TEXT("Snapshot reader took its turn"),Read(TEXT("ready"),TEXT("b")),int64(90));
	TestEqual(TEXT("Earlier ID did not publish its capture"),Read(TEXT("same"),TEXT("c")),int64(100));
	if (!T.Reopen()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Request = TEXT("later_hit");
	R.Input = TEXT(R"({"do":"effect_hit","owner":"d","attribute":"health","amount":-1})");
	R.Now = 1000;
	const auto Waiting = T.Run(R);
	TestTrue(TEXT("New hit cannot overtake a transitive wait"),!Waiting.bTerminal && Waiting.Reason==TEXT("alarm_first"));
	const auto Resume = TEXT(R"({"do":"effect_capture","owner":"a","handle":"effect_2","generation":1,"revision":1,"due":900,"ordinal":0,"inputs":{"damage":-5}})");
	const auto Reply=Parse(T.Send(TEXT("resolve"),Resume,1000).Output);
	TestTrue(TEXT("Live read released at original due time"),Int(*Reply,TEXT("next"))==975 && Int(*Reply,TEXT("parked"))==0);
	TestEqual(TEXT("Same instant uses pre-hit amount"),Read(TEXT("released"),TEXT("c")),int64(90));
	TestEqual(TEXT("Later instant awaits next page"),Read(TEXT("next"),TEXT("d")),int64(100));
	TestTrue(TEXT("Waiting request remains admissible"),T.Run(R).bAccepted);
	TestEqual(TEXT("Later instant used 90, then direct hit"),Read(TEXT("later"),TEXT("d")),int64(90));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectNamedRolesSQL,TEXT("UnrealExtendedSQLGameplay.Effects.NamedRolesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectNamedRolesSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"a","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"attribute_add","owner":"b","attributes":{"health":{"kind":"pool","amount":1000}}},
		{"do":"effect_apply","owner":"a","effect":"pending","duration_ms":1100,"period_ms":900,
		 "on_tick":[{"attribute":"health","amount":{"given":"damage"}}]},
		{"do":"effect_define","effect":"echo","on_tick":[
		 {"attribute":"health","amount":{"attribute":"health","of":"mentor","times":-1}}]},
		{"do":"effect_define","effect":"relay","duration_ms":950,"starts":[
		 {"on":"over","effect":"echo","whom":"target","from":"target","others":{"mentor":"origin"}}]},
		{"do":"effect_apply","effect":"relay","owner":"b","origin":"a"},
		{"do":"effect_use_def","use":"pulse","version":1,"cooldown_ms":500,
		 "effects":[{"effect":"echo","others":{"mentor":"a"}}]}
	]})")).bAccepted) return false;
	const auto Status=Parse(T.Send(TEXT("wake"),TEXT(R"({"do":"effect_advance"})"),1000).Output);
	if (!TestEqual(TEXT("Only the mentor is parked"),Int(*Status,TEXT("parked")),int64(1)) || !T.Reopen()) return false;
	TArray<FESGRequest> Readers;
	auto Add=[&](const TCHAR* Key,const TCHAR* Plan)
	{
		auto& R=Readers.AddDefaulted_GetRef();
		R.Scope=TEXT("test_world");
		R.Issuer=TEXT("alice");
		R.Request=Key;
		R.Input=Plan;
		R.Now=1000;
	};
	Add(TEXT("direct"),TEXT(R"({"do":"effect_apply","owner":"b","effect":"echo","others":{"mentor":"a"}})"));
	Add(TEXT("batch"),TEXT(R"({"do":"effect_settle","steps":[
		{"do":"effect_hit","owner":"b","attribute":"health","amount":-1},
		{"do":"effect_apply","owner":"b","effect":"echo","others":{"mentor":"a"}}]})"));
	Add(TEXT("dispatch"),TEXT(R"({"do":"effect_dispatch","child":"child_1","attempts":0})"));
	Add(TEXT("action"),TEXT(R"({"do":"effect_use","use":"pulse","owner":"b","version":1})"));
	for (const auto& R : Readers)
	{
		const auto Waiting=T.Run(R);
		TestTrue(R.Request+TEXT(" waits without a receipt"),!Waiting.bTerminal && Waiting.Reason==TEXT("alarm_first"));
	}
	auto Health=[&](const TCHAR* Key)
	{
		return Int(*Parse(T.Send(Key,TEXT(R"({"do":"attribute_amount","owner":"b","attribute":"health"})"),1000).Output),TEXT("amount"));
	};
	TestEqual(TEXT("No partial hit or child dispatch"),Health(TEXT("unchanged")),int64(1000));
	T.Send(TEXT("independent"),TEXT(R"({"do":"effect_hit","owner":"b","attribute":"health","amount":-2})"),1000);
	TestEqual(TEXT("Independent work continues"),Health(TEXT("other")),int64(998));
	if (!T.Send(TEXT("resolve"),TEXT(R"({"do":"effect_capture","owner":"a","handle":"effect_1","generation":1,
		"revision":1,"due":900,"ordinal":0,"inputs":{"damage":-5}})"),1000).bAccepted || !T.Reopen()) return false;
	for (const auto& R : Readers)
	{
		const auto Released=T.Run(R);
		// The first command after the capture has delivered the waiting child already.
		const bool bChild=R.Request==TEXT("dispatch");
		TestTrue(R.Request+TEXT(" resumes once ")+Released.Reason,Released.bAccepted!=bChild && (!bChild || Released.Reason==TEXT("settled")) &&
			!Released.bReplay && T.Run(R).bReplay);
	}
	TestEqual(TEXT("Each reads 95 after capture, plus the staged hit"),Health(TEXT("final")),int64(617));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectReadySQL,TEXT("UnrealExtendedSQLGameplay.Effects.ReadySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectReadySQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	EFTest::FScopedGameInstance Game;
	auto* Owner=Game.GetSubsystem<UESQLSubsystem>();
	auto* Alarms=Game.GetSubsystem<UESGEffectSubsystem>();
	if (!TestTrue(TEXT("SQL and Effects game-instance owners"),Owner && Alarms)) return false;
	const FString Scope=TEXT("test_world");
	const FString Issuer=TEXT("scheduler");
	if (!TestTrue(TEXT("Register before opening"),Alarms->WatchEffects(T.Profile.Id,Scope,Issuer))) return false;
	int64 Next=0;
	TestFalse(TEXT("No wake until Ready"),Alarms->EffectWake(T.Profile.Id,Scope,Next));
	auto Open=[&]()
	{
		const auto Status=Owner->OpenSession(T.Profile,T.Db);
		if (!TestTrue(TEXT("Open ") + Status.Message,Status.IsSuccess())) return false;
		T.Drain();
		return TestTrue(TEXT("Ready attaches one clock"),Alarms->EffectWake(T.Profile.Id,Scope,Next));
	};
	if (!Open()) return false;
	TestTrue(TEXT("Second registration is idempotent"),Alarms->WatchEffects(T.Profile.Id,Scope,Issuer));
	TestFalse(TEXT("Cannot replace the scheduler on a live scope"),Alarms->WatchEffects(T.Profile.Id,Scope,TEXT("another")));
	if (!T.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":200},"power":{"amount":3},"speed":{"amount":10}}},
		{"do":"effect_apply","owner":"hero","effect":"burn","duration_ms":73,"period_ms":1,"on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"effect_apply","owner":"hero","effect":"aura","lifetime":"endless",
		 "while_active":[{"attribute":"speed","amount":{"attribute":"power","when":"always"}}]}
	]})"),1000).bAccepted) return false;
	auto Until=[&](const TCHAR* What,int64 Due)
	{
		return Tests::Effects::Until(T,What,[&] { return Alarms->EffectWake(T.Profile.Id,Scope,Next) && Next==Due; });
	};
	Until(TEXT("Scope notification updated deadline"),1001);
	auto Reopen=[&]()
	{
		if (!Owner->CloseSession(T.Profile.Id).IsSuccess()) return false;
		TestFalse(TEXT("Closed detaches old alarm"),Alarms->EffectWake(T.Profile.Id,Scope,Next));
		T.Db.Reset();
		T.Profile.InitialSchema.Reset();
		T.Profile.OpenMode = EESQLOpenMode::OpenExisting;
		return Open();
	};
	if (!Reopen()) return false;
	Until(TEXT("Restored deadline"),1001);
	TestEqual(TEXT("Clock restored with the rows"),T.Db->GetWorldTimeUs(),int64(1000000));
	if (!T.Db->SetWorldTimeUs(1073000)) return false;
	Until(TEXT("Recovered alarm drains beyond 64 instants"),-1);
	const auto Health=TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})");
	TestEqual(TEXT("Every wake ordinal ran once"),Int(*Parse(T.Send(TEXT("first"),Health,1073).Output),TEXT("amount")),int64(128));
	T.Send(TEXT("external"),TEXT(R"({"do":"attribute_change","owner":"hero","attribute":"power","amount":2})"),1073);
	const auto Speed=TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"speed"})");
	TestEqual(TEXT("No deadline needed to wake a live reader"),Int(*Parse(T.Send(TEXT("changed"),Speed,1073).Output),TEXT("amount")),int64(15));
	if (!Reopen()) return false;
	TestEqual(TEXT("No double delivery on second restore"),Int(*Parse(T.Send(TEXT("second"),Health,1073).Output),TEXT("amount")),int64(128));
	Alarms->UnwatchEffects(T.Profile.Id,Scope);
	TestFalse(TEXT("Unregister stops current alarm"),Alarms->EffectWake(T.Profile.Id,Scope,Next));
	return Owner->CloseSession(T.Profile.Id).IsSuccess();
}
#endif
