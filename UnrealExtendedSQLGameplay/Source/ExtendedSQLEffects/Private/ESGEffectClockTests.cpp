// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAlarm.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectBoundaryMatrix,TEXT("UnrealExtendedSQLGameplay.Effects.BoundaryMatrix"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectBoundaryMatrix::RunTest(const FString&)
{
	using namespace ESG;
	for (bool TickFirst : {false,true})
	for (const FString& Mode : TArray<FString>{TEXT("plain"),TEXT("refresh"),TEXT("suppress"),TEXT("freeze")})
	{
		const FString Policy = TickFirst ? TEXT("tick_first") : TEXT("expiry_first");
		const FString Label = Policy + TEXT(" ") + Mode + TEXT(" ");
		TArray<FString> Baseline;
		for (bool Interrupted : {false,true})
		{
			Tests::FSQLFixture SQL(*this);
			if (!SQL.Open()) return false;
			const FString Start = FString::Printf(TEXT(R"({"do":[
				{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100}}},
				{"do":"effect_apply","owner":"alice","effect":"burn","seconds":3,"period":1,"final_tick":"%s",
				 "on_tick":[{"attribute":"health","amount":-10}],"shows":[{"cue":"embers","lasts":1}]}
			]})"),*Policy);
			if (!SQL.Send(TEXT("begin"),*Start).bAccepted) return false;
			if (Mode == TEXT("refresh"))
				SQL.Send(TEXT("control"),TEXT(R"({"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"refresh","due":3000})"));
			if (Mode == TEXT("suppress") || Mode == TEXT("freeze"))
			{
				const FString Control = FString::Printf(TEXT(R"({"do":[
					{"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"%s","reason":"cinematic","due":%d},
					{"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"resume","reason":"cinematic","due":2500}
				]})"), *Mode, Mode == TEXT("freeze") ? 1500 : 2000);
				SQL.Send(TEXT("control"),*Control);
			}
			TArray<FString> Trace;
			const TCHAR* Wake = TEXT(R"({"do":"effect_advance"})");
			const TCHAR* Health = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})");
			const TCHAR* Cues = TEXT(R"({"do":"effect_cues","owner":"alice","generation":1})");
			auto Drain = [&](const TCHAR* Key,int64 Stamp)
			{
				const auto Batch = SQL.Send(Key,Wake,Stamp);
				for (const auto& V : Batch.Events) Trace.Add(Json(*V->AsObject()));
			};
			if (Interrupted)
			{
				Drain(TEXT("before"),2999);
				const int64 At2999 = Mode == TEXT("freeze") || Mode == TEXT("suppress") ? 90 : 80;
				TestEqual(Label+TEXT("health at 2999"),Int(*Parse(SQL.Send(TEXT("h1"),Health,2999).Output),TEXT("amount")),At2999);
				TestEqual(Label+TEXT("one live loop"),Int(*Parse(SQL.Send(TEXT("c1"),Cues,2999).Output),TEXT("count")),int64(1));
				if (!SQL.Reopen()) return false;
				// The world clock has reached the deadline, but the alarm has not committed.
				TestEqual(Label+TEXT("saved before due work"),Int(*Parse(SQL.Send(TEXT("pre"),Health,3000).Output),TEXT("amount")),At2999);
				if (!SQL.Reopen()) return false;
				Drain(TEXT("boundary"),3000);
				if (!SQL.Reopen()) return false;
				const auto Replay = SQL.Send(TEXT("boundary"),Wake,3000);
				TestTrue(Label+TEXT("no duplicate publication"),Replay.bReplay && Replay.Events.IsEmpty());
				const bool Extended = Mode == TEXT("refresh") || Mode == TEXT("freeze");
				const int64 At3000 = At2999 - (Extended || TickFirst ? 10 : 0);
				TestEqual(Label+TEXT("health at 3000"),Int(*Parse(SQL.Send(TEXT("h2"),Health,3000).Output),TEXT("amount")),At3000);
				TestEqual(Label+TEXT("loop on boundary"),Int(*Parse(SQL.Send(TEXT("c2"),Cues,3000).Output),TEXT("count")),int64(Extended));
				const auto M = Parse(SQL.Send(TEXT("find"),TEXT(R"({"do":"effect_find","owner":"alice"})"),3000).Output);
				if (Extended) TestEqual(Label+TEXT("timer revision"),Int(*M,TEXT("revision")),int64(Mode == TEXT("refresh") ? 2 : 3));
				TestEqual(Label+TEXT("active on boundary"),Int(*M,TEXT("count")),int64(Extended));
			}
			Drain(TEXT("final"),6000);
			const int64 Ticks = 2 + int64(TickFirst) + (Mode == TEXT("refresh") ? 3 : Mode == TEXT("suppress") ? -1 : 0);
			TestEqual(Label+TEXT("final health"),Int(*Parse(SQL.Send(TEXT("health"),Health,6000).Output),TEXT("amount")),100-10*Ticks);
			TestEqual(Label+TEXT("no live loop"),Int(*Parse(SQL.Send(TEXT("end"),Cues,6000).Output),TEXT("count")),int64(0));
			if (!Interrupted) Baseline = MoveTemp(Trace);
			else TestTrue(Label+TEXT("identical ordered events including logical time"), Baseline == Trace);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectSeededHistory,TEXT("UnrealExtendedSQLGameplay.Effects.SeededRecoverySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectSeededHistory::RunTest(const FString&)
{
	using namespace ESG;
	int32 Reopens=0, EventRows=0;
	for (int32 Seed=501; Seed<=512; ++Seed)
	{
		FRandomStream Stream(Seed);
		const int32 Period=Stream.RandRange(60,180);
		const int32 Ticks=Stream.RandRange(6,12);
		const int32 Duration=Ticks*Period;
		const auto* Policy=Seed%2 ? TEXT("tick_first") : TEXT("expiry_first");
		const FString Setup=FString::Printf(TEXT(R"({"do":[
			{"do":"attribute_add","owner":"ada","attributes":{"health":{"kind":"pool","amount":100,"tells":true}}},
			{"do":"effect_apply","owner":"ada","effect":"burn","duration_ms":%d,"period_ms":%d,"final_tick":"%s","seed":%d,
			 "on_tick":[{"attribute":"health","amount":{"random":[-4,-2],"whole":true}}],
			 "shows":[{"cue":"embers","lasts":true},{"cue":"smoke","on":"ticked","only":"changed"}]}
		]})"),Duration,Period,Policy,Seed);
		TArray<int32> Times;
		for (int32 Time=0; Time<Duration; )
		{
			Time=FMath::Min(Duration,Time+Stream.RandRange(1,Period*3));
			Times.Add(Time);
		}
		const int32 Cut=Stream.RandRange(0,Times.Num()-1);
		TArray<FString> Reference;
		for (bool Interrupt : {false,true})
		{
			Tests::FSQLFixture World(*this);
			if (!World.Open() || !World.Send(TEXT("start"),*Setup).bAccepted) return false;
			TArray<FString> Trace;
			for (int32 I=0; I<Times.Num(); ++I)
			{
				const auto Key=FString::Printf(TEXT("wake_%d"),I);
				const auto* Wake=TEXT(R"({"do":"effect_advance"})");
				const auto Reply=World.Send(*Key,Wake,Times[I]);
				Trace.Add(Reply.Output);
				for (const auto& Event : Reply.Events)
				{
					Trace.Add(Json(*Event->AsObject()));
					if (Interrupt) ++EventRows;
				}
				if (Interrupt && (I==Cut || I==Times.Num()-1))
				{
					if (!World.Reopen()) return false;
					++Reopens;
					const auto Retry=World.Send(*Key,Wake,Times[I]);
					if (!TestTrue(TEXT("Recovered exact timer receipt without new events"),
						Retry.bReplay && Retry.Events.IsEmpty() && Retry.Revision==Reply.Revision &&
						Retry.Output.Equals(Reply.Output,ESearchCase::CaseSensitive))) return false;
				}
			}
			const auto Balance=World.Send(TEXT("health"),TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"health"})"),Duration);
			const auto Cues=World.Send(TEXT("cues"),TEXT(R"({"do":"effect_cues","owner":"ada","generation":1})"),Duration);
			const int64 Amount=Int(*Parse(Balance.Output),TEXT("amount"),-1);
			const int64 Count=Ticks-1+Seed%2;
			TestTrue(TEXT("Bounded damage and no loop after expiration"),Amount>=100-4*Count && Amount<=100-2*Count &&
				Int(*Parse(Cues.Output),TEXT("count"),-1)==0);
			Trace.Add(Balance.Output);
			Trace.Add(Cues.Output);
			if (!Interrupt) Reference=MoveTemp(Trace);
			else
			{
				if (!TestEqual(TEXT("Identical number of replies and events"),Trace.Num(),Reference.Num())) return false;
				for (int32 I=0; I<Trace.Num(); ++I)
					if (!TestTrue(TEXT("Identical reply, event or cue bytes"),Reference[I].Equals(Trace[I],ESearchCase::CaseSensitive))) return false;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("SeededEffects trials=12 first_seed=501 last_seed=512 reopens=%d events=%d"),Reopens,EventRows));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectPresenceTest,TEXT("UnrealExtendedSQLGameplay.Effects.SourcePresence"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectPresenceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("begin"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100},"speed":{"amount":10}}},
		{"do":"effect_define","effect":"ring","lifetime":"endless","stacking":{"by":"source"},"labels":["dash"],
		 "reacts":{"immune_to":[{"tags":{"any":["fear"]}}]},"while_active":[{"attribute":"speed","amount":2}],
		 "shows":[{"cue":"spark","lasts":1,"at":"target","socket":"hand","fallback":"world"}]},
		{"do":"effect_apply","effect":"ring","owner":"alice","source":"relic","grant":"left"},
		{"do":"effect_apply","effect":"ring","owner":"alice","source":"relic","grant":"right"},
		{"do":"effect_apply","owner":"alice","effect":"wound","duration_ms":3000,"period_ms":1000,"on_tick":[{"attribute":"health","amount":-10}]}
	]})"));
	const TCHAR* Cues = TEXT(R"({"do":"effect_cues","owner":"alice","generation":1})");
	const TCHAR* Speed = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"speed"})");
	const TCHAR* Fear = TEXT(R"({"do":"effect_apply","effect":"fear","owner":"alice","tags":["fear"],"lifetime":"endless"})");
	const TCHAR* Wake = TEXT(R"({"do":"effect_advance"})");
	auto Amount = [&](const TCHAR* Key,const TCHAR* Plan,int64 Stamp)
	{
		return Int(*Parse(SQL.Send(Key,Plan,Stamp).Output),TEXT("amount"));
	};
	if (!SQL.Reopen()) return false;
	TestEqual(TEXT("Two restored source grants"),Amount(TEXT("speed1"),Speed,100),int64(14));
	TestEqual(TEXT("Two owner loops"),Int(*Parse(SQL.Send(TEXT("owner"),Cues,100).Output),TEXT("count")),int64(2));
	TestEqual(TEXT("Foreign audience"),Int(*Parse(SQL.Send(TEXT("viewer"),Cues,100,TEXT(""),TEXT("bob")).Output),TEXT("count")),int64(0));
	SQL.Send(TEXT("one"),TEXT(R"({"do":"effect_remove","owner":"alice","handle":"effect_1","revision":1})"),200);
	SQL.Send(TEXT("immune"),Fear,200,TEXT("immune"));
	SQL.Send(TEXT("stop_ring"),TEXT(R"({"do":"effect_stop","owner":"alice","handle":"effect_2","revision":1,"reason":"silence"})"),300);
	SQL.Send(TEXT("fear"),Fear,300);
	TestEqual(TEXT("Suppressed contribution withdrawn"),Amount(TEXT("speed2"),Speed,300),int64(10));
	SQL.Send(TEXT("restore_ring"),TEXT(R"({"do":"effect_keep","owner":"alice","handle":"effect_2","revision":2,"reason":"silence"})"),400);
	SQL.Send(TEXT("immune_again"),Fear,400,TEXT("immune"));
	SQL.Send(TEXT("stop"),TEXT(R"({"do":"effect_stop","owner":"alice","handle":"effect_3","revision":1,"reason":"cutscene"})"),500);
	SQL.Send(TEXT("away"),TEXT(R"({"do":"effect_presence","owner":"alice","generation":1,"present":false})"),1000);
	TestEqual(TEXT("No contribution while away"),Amount(TEXT("absent_speed"),Speed,1000),int64(10));
	TestEqual(TEXT("No loops while away"),Int(*Parse(SQL.Send(TEXT("absent_cues"),Cues,1000).Output),TEXT("count")),int64(0));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("cannot_act"),TEXT(R"({"do":"effect_use","owner":"alice","use":"dash"})"),1400,TEXT("owner_away"));
	SQL.Send(TEXT("keep"),TEXT(R"({"do":"effect_keep","owner":"alice","handle":"effect_3","revision":3,"reason":"cutscene"})"),1500);
	const auto Alarm = Parse(SQL.Send(TEXT("sleep"),TEXT(R"({"do":"effect_alarm"})"),1500).Output);
	TestEqual(TEXT("Owner hold still freezes every member"),Int(*Alarm,TEXT("next")),int64(-1));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("stale"),TEXT(R"({"do":"effect_presence","owner":"alice","generation":2,"present":true})"),2500,TEXT("stale_owner"));
	SQL.Send(TEXT("back"),TEXT(R"({"do":"effect_presence","owner":"alice","generation":1,"present":true})"),2500);
	SQL.Send(TEXT("dash"),TEXT(R"({"do":"effect_use","owner":"alice","use":"dash","must_be_given":true})"),2500);
	TestEqual(TEXT("Only remaining grant restored"),Amount(TEXT("rejoin_speed"),Speed,2500),int64(12));
	const auto Visible = Parse(SQL.Send(TEXT("rejoined"),Cues,2500).Output);
	TestTrue(TEXT("One loop and watermark"),Int(*Visible,TEXT("count"))==1 && Int(*Visible,TEXT("watermark"))>0);
	TestEqual(TEXT("Revoking visibility gives empty desired set"),Int(*Parse(SQL.Send(TEXT("revoked"),TEXT(R"({"do":"effect_cues","owner":"alice","generation":1,"visible":false})"),2500).Output),TEXT("count")),int64(0));
	SQL.Send(TEXT("before"),Wake,2999);
	const TCHAR* Health = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})");
	TestEqual(TEXT("Frozen offset intact"),Amount(TEXT("h1"),Health,2999),int64(100));
	SQL.Send(TEXT("due"),Wake,3000);
	TestEqual(TEXT("Overlapping intervals counted once"),Amount(TEXT("h2"),Health,3000),int64(90));
	SQL.Send(TEXT("handover"),TEXT(R"({"do":[
		{"do":"effect_define","effect":"aura","lifetime":"endless","stacking":{"by":"target","numbers":"each","max":2},
		 "shows":[{"cue":"shine","lasts":1,"first":true,"amount":{"level":1},"range":[0,10]}]},
		{"do":"effect_apply","owner":"alice","effect":"aura","level":4},
		{"do":"effect_apply","owner":"alice","effect":"aura","level":8}
	]})"),3100);
	const auto Before = Parse(SQL.Send(TEXT("before_handoff"),Cues,3100).Output);
	SQL.Send(TEXT("remove_first"),TEXT(R"({"do":"effect_remove","owner":"alice","handle":"effect_5","revision":2})"),3200);
	if (!SQL.Reopen()) return false;
	const auto After = Parse(SQL.Send(TEXT("after_handoff"),Cues,3200).Output);
	auto Strength = [](const FJsonObject& View)
	{
		const auto* Loops = Obj(View,TEXT("loops"));
		const auto* Aura = Loops ? Obj(*Loops,TEXT("effect_5/shine")) : nullptr;
		return Aura ? Num(*Aura,TEXT("strength")) : -1.;
	};
	TestTrue(TEXT("Group handover keeps loop key and updates intensity"),Int(*Before,TEXT("count")) == 2 && Int(*After,TEXT("count")) == 2 &&
		FMath::IsNearlyEqual(Strength(*Before),.4) && FMath::IsNearlyEqual(Strength(*After),.8));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectAlarmTest,TEXT("UnrealExtendedSQLGameplay.Effects.AlarmRecovery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectAlarmTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"waiting","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"attribute_add","owner":"ready","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_apply","owner":"waiting","effect":"poison","period_ms":500,"duration_ms":2500,
		 "on_tick":[{"attribute":"health","amount":{"given":"damage"}}]},
		{"do":"effect_apply","owner":"ready","effect":"poison","period_ms":1000,"duration_ms":2500,
		 "on_tick":[{"attribute":"health","amount":-3}]}
	]})"));
	const TCHAR* Wake = TEXT(R"({"do":"effect_advance","limit":1})");
	auto Status = Parse(SQL.Send(TEXT("late"),Wake,1000).Output);
	TestTrue(TEXT("Missing earlier input does not occupy the one runnable slot"),
		Int(*Status,TEXT("parked")) == 1 && Int(*Status,TEXT("next")) == 2000 && Int(*Status,TEXT("oldest_wait")) == 500);
	const TCHAR* Ready = TEXT(R"({"do":"attribute_amount","owner":"ready","attribute":"health"})");
	const TCHAR* Waiting = TEXT(R"({"do":"attribute_amount","owner":"waiting","attribute":"health"})");
	TestEqual(TEXT("Independent owner ran"),Int(*Parse(SQL.Send(TEXT("free"),Ready,1000).Output),TEXT("amount")),int64(97));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("probe"),Wake,1000);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("obsolete"),TEXT(R"({"do":"effect_capture","owner":"waiting","handle":"effect_1","generation":1,"revision":1,"due":1000,"ordinal":0,"inputs":{"damage":-5}})"),
		1000,TEXT("stale_capture"));
	const TCHAR* Reply = TEXT(R"({"do":"effect_capture","owner":"waiting","handle":"effect_1","generation":1,"revision":1,"due":500,"ordinal":0,"inputs":{"damage":-5}})");
	const auto Confirmed = SQL.Send(TEXT("reply"),Reply,1000);
	TestTrue(TEXT("Original tick time retained"),Confirmed.Events.ContainsByPredicate([](const auto& E)
	{
		return Str(*E->AsObject(),TEXT("event"))==TEXT("effect_tick") && Int(*E->AsObject(),TEXT("due"))==500;
	}));
	TestTrue(TEXT("Lost capture confirmation"),SQL.Send(TEXT("reply"),Reply,1000).bReplay);
	SQL.Send(TEXT("duplicate"),Reply,1000,TEXT("stale_capture"));
	TestEqual(TEXT("One captured ordinal"),Int(*Parse(SQL.Send(TEXT("first"),Waiting,1000).Output),TEXT("amount")),int64(95));
	SQL.Send(TEXT("second"),Wake,1000);
	TestEqual(TEXT("Next ordinal remains runnable"),Int(*Parse(SQL.Send(TEXT("after"),Waiting,1000).Output),TEXT("amount")),int64(90));
	if (!SQL.Reopen()) return false;
	if (!TestTrue(TEXT("Restore host time"),SQL.Db->SetWorldTimeUs(1000000))) return false;
	int32 Notifications = 0;
	auto Alarm = FESGEffectAlarm::Start(SQL.Db.ToSharedRef(),TEXT("test_world"),TEXT("alice"),[&](const FESGResult& ReplyResult)
	{
		TestTrue(TEXT("Alarm accepted ") + ReplyResult.Reason,ReplyResult.bAccepted && ReplyResult.bTerminal);
		++Notifications;
	});
	if (!TestTrue(TEXT("Alarm attached"),Alarm.IsValid())) return false;
	SQL.Drain();
	TestEqual(TEXT("Restore earliest due"),Alarm->NextDue(),int64(1500));
	TestEqual(TEXT("Idle inspection is a preview"),Notifications,0);
	SQL.Send(TEXT("control"),TEXT(R"({"do":"effect_schedule","owner":"waiting","handle":"effect_1","revision":2,"action":"suppress","reason":"cinema","due":1250})"),1000);
	TestEqual(TEXT("Scope watch updates earlier alarm"),Alarm->NextDue(),int64(1250));
	if (!TestTrue(TEXT("Advance host time"),SQL.Db->SetWorldTimeUs(2500000))) return false;
	SQL.Db->Update();
	SQL.Drain();
	TestEqual(TEXT("Wake drains late frame once"),Notifications,1);
	TestEqual(TEXT("No outstanding deadline"),Alarm->NextDue(),int64(-1));
	Alarm->Stop();
	TestEqual(TEXT("No suppressed damage"),Int(*Parse(SQL.Send(TEXT("finish"),Waiting,2500).Output),TEXT("amount")),int64(90));
	TestEqual(TEXT("Ready owner ran twice"),Int(*Parse(SQL.Send(TEXT("free_after"),Ready,2500).Output),TEXT("amount")),int64(94));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectResumeTest,TEXT("UnrealExtendedSQLGameplay.Effects.ResumeControls"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectResumeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("begin"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_apply","owner":"alice","effect":"fire","period_ms":1000,"duration_ms":5000,"on_tick":[{"attribute":"health","amount":-4}]},
		{"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"suppress","due":500,"reason":"hide"},
		{"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"resume","due":2000,"reason":"hide","resume":"tick"},
		{"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"suppress","due":2200,"reason":"hide"},
		{"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":1,"action":"resume","due":2600,"reason":"hide","resume":"restart"}
	]})"));
	if (!SQL.Reopen()) return false;
	const auto At3000 = Parse(SQL.Send(TEXT("advance"),TEXT(R"({"do":"effect_advance"})"),3000).Output);
	TestEqual(TEXT("Restart waits one full period"),Int(*At3000,TEXT("next")),int64(3600));
	const auto Mark = Parse(SQL.Send(TEXT("state"),TEXT(R"({"do":"effect_find","owner":"alice","handle":"effect_1"})"),3000).Output);
	TestEqual(TEXT("Coincident resume and due consume only one ordinal"),Int(*Mark,TEXT("ordinal")),int64(2));
	TestEqual(TEXT("One skipped and one applied"),Int(*Parse(SQL.Send(TEXT("value"),TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})"),3000).Output),TEXT("amount")),int64(96));
	SQL.Send(TEXT("retire"),TEXT(R"({"do":"effect_retire","owner":"alice","generation":1})"),3200);
	SQL.Send(TEXT("old_control"),TEXT(R"({"do":"effect_schedule","owner":"alice","handle":"effect_1","revision":5,"action":"refresh","due":4000})"),3200,TEXT("changed_already"));
	return true;
}
#endif
