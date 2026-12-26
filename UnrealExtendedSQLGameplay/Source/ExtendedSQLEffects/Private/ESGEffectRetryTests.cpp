// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAlarm.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectChildRetrySQL,TEXT("UnrealExtendedSQLGameplay.Effects.ChildRetrySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectChildRetrySQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"score":{"amount":0}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":5}}},
		{"do":"effect_define","effect":"point","on_tick":[{"attribute":"score","amount":1}]},
		{"do":"effect_define","effect":"gift","starts":[{"on":"first","effect":"point","required":true}],
		 "on_tick":[{"attribute":"score","amount":{"given":"bonus"}}]},
		{"do":"effect_define","effect":"send","starts":[{"on":"first","effect":"gift","retry":true}]},
		{"do":"effect_apply","effect":"send","owner":"alice"}
	]})")).bAccepted) return false;
	const auto Wake=TEXT(R"({"do":"effect_advance"})");
	const auto Status=TEXT(R"({"do":"effect_child","child":"child_1"})");
	const auto Score=TEXT(R"({"do":"attribute_amount","attribute":"score","owner":"alice"})");
	auto Read=[&](const TCHAR* Key,int64 At)
	{
		return Int(*Parse(T.Send(Key,Score,At).Output),TEXT("amount"),-1);
	};
	const auto First=Parse(T.Send(TEXT("first"),Wake).Output);
	TestEqual(TEXT("Backoff starts after a missing amount"),Int(*First,TEXT("next")),int64(100));
	TestEqual(TEXT("Failed delivery rolled back its required child"),Read(TEXT("unpaid"),0),int64(0));
	if (!T.Reopen()) return false;
	TestTrue(TEXT("Retry receipt survives reopening"),T.Send(TEXT("first"),Wake).bReplay);
	T.Send(TEXT("early"),Wake,99);
	const auto Waiting=Parse(T.Send(TEXT("wait"),Status,99).Output);
	TestTrue(TEXT("Early wake does not spend another attempt"),Int(*Waiting,TEXT("attempts"))==1 &&
		Str(*Waiting,TEXT("status"))==TEXT("retrying") && Int(*Waiting,TEXT("retry_at"))==100);
	T.Send(TEXT("second"),Wake,100);
	T.Send(TEXT("third"),Wake,300);
	if (!T.Reopen()) return false;
	auto Alarm=FESGEffectAlarm::Start(T.Db.ToSharedRef(),TEXT("test_world"),TEXT("scheduler"));
	if (!Alarm) return false;
	T.Drain();
	if (!TestEqual(TEXT("Only the queued child is due"),Alarm->NextDue(),int64(700))) return false;
	if (!T.Db->SetWorldTimeUs(700000)) return false;
	T.Db->Update();
	T.Drain();
	TestEqual(TEXT("Exhaustion disarms that deadline"),Alarm->NextDue(),int64(-1));
	Alarm->Stop();
	const auto Spent=Parse(T.Send(TEXT("spent"),Status,700).Output);
	TestTrue(TEXT("Four attempts, diagnostic retained"),Int(*Spent,TEXT("attempts"))==4 &&
		Int(*Spent,TEXT("age_ms"))==700 && Str(*Spent,TEXT("status"))==TEXT("exhausted") &&
		Str(*Spent,TEXT("reason"))==TEXT("missing_number"));
	TestEqual(TEXT("Still no partial point"),Read(TEXT("empty"),700),int64(0));
	T.Send(TEXT("late"),TEXT(R"({"do":"effect_retry","child":"child_1","attempts":3})"),700,TEXT("stale_attempt"));
	const auto Recover=TEXT(R"({"do":"effect_retry","child":"child_1","attempts":4,"reason":"repaired","inputs":{"bonus":3}})");
	const auto Fixed=Parse(T.Send(TEXT("repair"),Recover,700).Output);
	TestTrue(TEXT("One audited recovery"),Int(*Fixed,TEXT("attempts"))==5 && Str(*Fixed,TEXT("status"))==TEXT("delivered"));
	if (!T.Reopen()) return false;
	TestTrue(TEXT("No repeated operator grant"),T.Send(TEXT("repair"),Recover,700).bReplay);
	TestEqual(TEXT("One required point and one gift"),Read(TEXT("paid"),700),int64(4));

	// A different, manually queued child can recover on its own after an
	// absent source returns. Its target and origin are still generation fenced.
	const auto Borrow=TEXT(R"({"do":"effect_apply","owner":"alice","origin":"bob","effect":"borrow"})");
	T.Send(TEXT("more"),TEXT(R"({"do":[
		{"do":"effect_define","effect":"borrowed","on_tick":[{"attribute":"score","amount":{"of":"origin","attribute":"power"}}]},
		{"do":"effect_define","effect":"borrow","starts":[{"on":"first","effect":"borrowed"}]},
		{"do":"effect_presence","owner":"bob","generation":2,"present":false}
	]})"),700);
	T.Send(TEXT("borrow"),Borrow,700);
	const auto Problem=Parse(T.Send(TEXT("try"),TEXT(R"({"do":"effect_retry","child":"child_2","attempts":0})"),700).Output);
	TestEqual(TEXT("Missing source scheduled"),Int(*Problem,TEXT("retry_at")),int64(800));
	T.Send(TEXT("return"),TEXT(R"({"do":"effect_presence","owner":"bob","generation":2,"present":true})"),750);
	T.Send(TEXT("retry"),Wake,800);
	TestEqual(TEXT("Returned source settles once"),Read(TEXT("value"),800),int64(9));
	T.Send(TEXT("again"),Borrow,800);
	T.Send(TEXT("replace"),TEXT(R"({"do":[
		{"do":"attribute_remove","owner":"bob","generation":2},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":500}}}
	]})"),800);
	const auto Failed=Parse(T.Send(TEXT("stale"),TEXT(R"({"do":"effect_retry","child":"child_3","attempts":0})"),800).Output);
	TestTrue(TEXT("Replacement failure is terminal"),Str(*Failed,TEXT("reason"))==TEXT("stale_owner") &&
		Str(*Failed,TEXT("status"))==TEXT("failed") && !Failed->HasField(TEXT("retry_at")));
	T.Send(TEXT("close"),TEXT(R"({"do":"effect_dispatch","child":"child_3","discard":true,"reason":"replaced"})"),800);
	TestEqual(TEXT("A new subject cannot be charged"),Read(TEXT("end"),800),int64(9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCaptureRetrySQL,TEXT("UnrealExtendedSQLGameplay.Effects.CaptureRetrySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectCaptureRetrySQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100},"speed":{"amount":10}}},
		{"do":"effect_apply","owner":"alice","effect":"mist","duration_ms":1000,"period_ms":100,
		 "while_active":[{"attribute":"speed","amount":3}],
		 "on_tick":[{"attribute":"health","amount":{"given":"damage"}}]}
	]})")).bAccepted) return false;
	const auto Wake=TEXT(R"({"do":"effect_advance"})");
	const auto Speed=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"speed"})");
	auto Failure=[](int32 Revision)
	{
		return FString::Printf(TEXT(R"({"do":"effect_capture","owner":"alice","handle":"effect_1","generation":1,
		 "revision":%d,"ordinal":0,"due":100,"failure":"provider_busy"})"),Revision);
	};
	auto Notices=[](const FESGResult& Result)
	{
		int32 Count=0;
		for (const auto& V : Result.Events) if (Str(*V->AsObject(),TEXT("event"))==TEXT("effect_capture_due")) ++Count;
		return Count;
	};
	T.Send(TEXT("park"),Wake,100);
	const auto Wait=Parse(T.Send(TEXT("miss"),*Failure(1),100).Output);
	TestTrue(TEXT("Failure renews the callback fence"),Int(*Wait,TEXT("revision"))==2 && Int(*Wait,TEXT("retry_at"))==200);
	T.Send(TEXT("old"),*Failure(1),150,TEXT("stale_capture"));
	T.Send(TEXT("early"),*Failure(2),150,TEXT("retry_scheduled"));
	if (!T.Reopen()) return false;
	TestEqual(TEXT("One renewed request"),Notices(T.Send(TEXT("ask"),Wake,200)),1);
	TestEqual(TEXT("No duplicate request"),Notices(T.Send(TEXT("again"),Wake,200)),0);
	T.Send(TEXT("miss_two"),*Failure(2),200);
	TestEqual(TEXT("Second retry delayed"),Notices(T.Send(TEXT("two"),Wake,399)),0);
	TestEqual(TEXT("Second retry ready"),Notices(T.Send(TEXT("three"),Wake,400)),1);
	const auto Suspended=Parse(T.Send(TEXT("miss_three"),*Failure(3),400).Output);
	TestTrue(TEXT("Pinned payload quarantined after exhaustion"),Str(*Suspended,TEXT("status"))==TEXT("suspended") &&
		Str(*Suspended,TEXT("recovery"))==TEXT("capture_1_0_3") && Int(*Suspended,TEXT("capture_failures"))==3);
	TestEqual(TEXT("Contribution removed during quarantine"),Int(*Parse(T.Send(TEXT("off"),Speed,400).Output),TEXT("amount")),int64(10));
	if (!T.Reopen()) return false;
	T.Send(TEXT("restore"),TEXT(R"({"do":"effect_recover","owner":"alice","recovery":"capture_1_0_3","revision":1})"),500);
	TestEqual(TEXT("Same contribution restored"),Int(*Parse(T.Send(TEXT("on"),Speed,500).Output),TEXT("amount")),int64(13));
	const auto Supply=TEXT(R"({"do":"effect_capture","owner":"alice","handle":"effect_1","generation":1,
		"revision":4,"ordinal":0,"due":200,"inputs":{"damage":-5}})");
	T.Send(TEXT("reply"),Supply,500);
	TestTrue(TEXT("No second execution after a lost answer"),T.Send(TEXT("reply"),Supply,500).bReplay);
	const auto Life=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})");
	TestEqual(TEXT("Original ordinal applied once"),Int(*Parse(T.Send(TEXT("life"),Life,500).Output),TEXT("amount")),int64(95));
	return true;
}
#endif
