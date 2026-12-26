// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootArchiveContrastTest,"UnrealExtendedSQLGameplay.Loot.ArchiveContrast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootArchiveContrastTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const auto Empty=Parse(DB.Send(TEXT("empty"),TEXT(R"({"do":"loot_roll","roll":"empty","gate":1,"seed":7,
		"entries":[{"id":"none","chance":1,"help_step":0.01,"most_times":1,"actions":[]}]})")).Output);
	TestTrue(TEXT("Fixed gate and certain hit leave seed unchanged"),Int(*Empty,TEXT("stream"))==7 &&
		!Int(*Empty,TEXT("draws")) && Arr(*Empty,TEXT("options")).IsEmpty());
	const auto NoWin=Parse(DB.Send(TEXT("nothing"),TEXT(R"({"do":"loot_times","group":"none"})")).Output);
	TestTrue(TEXT("Empty payload consumes no supply"),!Int(*NoWin,TEXT("issued")) && !Int(*NoWin,TEXT("reserved")) &&
		!Int(*NoWin,TEXT("misses")));
	const auto Luck=Parse(TEXT(R"({"do":"loot_roll","roll":"little","seed":7,"fortune":1,"entries":[
		{"id":"reward","chance":0.5,"value":12,"actions":[{"do":"rule_change","key":"credits","amount":1}]}]})"));
	const auto Low=Parse(DB.Send(TEXT("little"),*Json(*Luck)).Output);
	TestTrue(TEXT("One point is one percent"),Int(*Low,TEXT("draws"))==1 && Arr(*Low,TEXT("options")).IsEmpty());
	Luck->SetNumberField(TEXT("fortune"),100);
	Luck->SetStringField(TEXT("roll"),TEXT("full"));
	const auto High=Parse(DB.Send(TEXT("full"),*Json(*Luck)).Output);
	if (!TestEqual(TEXT("Boost crosses the draw"),Arr(*High,TEXT("options")).Num(),1)) return false;
	TestEqual(TEXT("Unlimited is a valid finite debit"),Int(*Arr(*High,TEXT("options"))[0]->AsObject(),TEXT("value")),int64(12));
	DB.Send(TEXT("child"),TEXT(R"({"do":"loot_define","table":"child","most_value":20,"entries":[
		{"id":"expensive","chance":1,"value":10,"actions":[{"do":"rule_change","key":"credits","amount":10}]}]})"));
	const auto Parent=Parse(DB.Send(TEXT("parent"),TEXT(R"({"do":"loot_roll","roll":"parent","seed":0,"most_value":1,
		"entries":[{"id":"nested","chance":1,"table":"child"}]})")).Output);
	TestTrue(TEXT("Child obeys parent cap"),Arr(*Parent,TEXT("options")).IsEmpty());
	const auto First=TEXT(R"({"do":"loot_roll","roll":"same","seed":1,"entries":[{"id":"unique","chance":1,
		"expected_revision":0,"actions":[{"do":"rule_change","key":"credits","amount":1}]}]})");
	const auto Accepted=DB.Send(TEXT("win"),First);
	auto Stale=Parse(First);
	Stale->SetStringField(TEXT("roll"),TEXT("stale"));
	DB.Send(TEXT("stale"),*Json(*Stale),0,TEXT("stale_counter"));
	const auto Waiting=TEXT(R"({"do":"loot_roll","roll":"expires","seed":11,"defer":true,"ends_at":1,"entries":[
		{"id":"late","chance":1,"most_times":1,"actions":[{"do":"rule_change","key":"credits","amount":10}]}]})");
	DB.Send(TEXT("open"),Waiting);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("late"),TEXT(R"({"do":"loot_take","roll":"expires","revision":1})"),1,TEXT("expired"));
	DB.Send(TEXT("expire"),TEXT(R"({"do":"loot_expire","roll":"expires","revision":1})"),1);
	DB.Send(TEXT("compact_expired"),TEXT(R"({"do":"loot_compact","roll":"expires","revision":2})"),1);
	DB.Send(TEXT("compact_paid"),TEXT(R"({"do":"loot_compact","roll":"same","revision":2})"),1);
	if (!DB.Reopen()) return false;
	auto Duplicate=DB.Send(TEXT("win"),First,1);
	TestTrue(TEXT("Exact result survives compaction and lost reply"),
		Duplicate.bReplay && Duplicate.Output==Accepted.Output && Duplicate.Events.IsEmpty());
	auto Refreshed=Parse(Waiting);
	Refreshed->SetNumberField(TEXT("ends_at"),100);
	const auto Expired=DB.Send(TEXT("fresh"),*Json(*Refreshed),1);
	TestTrue(TEXT("New request cannot resurrect expired key"),Expired.Events.IsEmpty() &&
		Str(*Parse(Expired.Output),TEXT("status"))==TEXT("expired"));
	const auto Old=DB.Send(TEXT("repeat"),First,1);
	TestTrue(TEXT("Fresh request cannot pay compacted key"),Old.Events.IsEmpty() &&
		Bool(*Parse(Old.Output),TEXT("compacted")));
	const auto Counter=Parse(DB.Send(TEXT("count"),TEXT(R"({"do":"loot_times","group":"unique"})"),1).Output);
	TestTrue(TEXT("Miss count unchanged, revision advanced"),!Int(*Counter,TEXT("misses")) &&
		Int(*Counter,TEXT("revision"))>0 && Int(*Counter,TEXT("issued"))==1 && !Int(*Counter,TEXT("reserved")));
	const auto Late=Parse(DB.Send(TEXT("hold"),TEXT(R"({"do":"loot_times","group":"late"})"),1).Output);
	TestTrue(TEXT("Expired charge released"),!Int(*Late,TEXT("reserved")) && !Int(*Late,TEXT("issued")));
	TestEqual(TEXT("Exactly the two payable grants"),Int(*Parse(DB.Send(TEXT("sum"),
		TEXT(R"({"do":"rule_read","key":"credits"})"),1).Output),TEXT("value")),int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootExhaustivePairTest,"UnrealExtendedSQLGameplay.Loot.ExhaustivePair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootExhaustivePairTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const auto Plan=Parse(TEXT(R"({"do":"loot_forecast","roll":"pair","seed":47,"stream_version":2,
		"picks":2,"trials":4000,"entries":[
			{"id":"heavy","weight":9,"value":1,"actions":[{"do":"rule_emit","event":"heavy"}]},
			{"id":"light","weight":1,"value":1,"actions":[{"do":"rule_emit","event":"light"}]}]})"));
	for (const auto* Target : {TEXT("heavy"),TEXT("light")})
	{
		Plan->SetStringField(TEXT("entry"),Target);
		int64 Hits=0;
		for (int32 I=0; I<25; ++I)
		{
			Plan->SetNumberField(TEXT("offset"),I*4000);
			const auto Key=FString::Printf(TEXT("%s_%d"),Target,I);
			const auto Reply=DB.Send(*Key,*Json(*Plan));
			const auto Data=Parse(Reply.Output);
			if (!TestTrue(TEXT("One per entry with no empty outcome"),Reply.bAccepted && Int(*Data,TEXT("hits"))==4000 &&
				Num(*Data,TEXT("empty_rate"),-1)==0 && Num(*Data,TEXT("mean"))==1 && Num(*Data,TEXT("mean_value"))==1))
				return false;
			Hits+=Int(*Data,TEXT("hits"));
		}
		TestEqual(TEXT("Zero tolerance across 100,000 identical seeds"),Hits,int64(100000));
		if (!DB.Reopen()) return false;
	}
	const auto State=Parse(DB.Send(TEXT("check"),TEXT(R"({"do":"loot_times","group":"heavy"})")).Output);
	TestTrue(TEXT("Forecast never creates a hold"),!Int(*State,TEXT("issued")) && !Int(*State,TEXT("reserved")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootSpillTest,"UnrealExtendedSQLGameplay.Loot.SpillCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootSpillTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("source"),TEXT(R"({"do":"loot_source","source":"box","players":["alice"]})"));
	const auto Open=TEXT(R"({"do":[
		{"do":"rule_change","key":"inside","amount":2},
		{"do":"loot_roll","source":"box","generation":1,"roll":"spill","provider":"placement","seed":1,
			"defer":true,"entries":[{"id":"marker","chance":1,"actions":[
				{"do":"loot_external","grant":"place","zone":"shore","use_count":true}]}]},
		{"do":"loot_dispatch","roll":"spill","revision":1,"generation":1,"provider":"placement","dispatch":"delivery"}]})");
	if (!DB.Send(TEXT("open"),Open).bAccepted) return false;
	// Detach the only former viewer before any placement callback.
	DB.Send(TEXT("detach"),TEXT(R"({"do":"loot_access","source":"box","generation":1,"revision":1,"players":["bob"]})"));
	if (!DB.Reopen()) return false;
	const auto Pending=Parse(DB.Send(TEXT("find"),TEXT(R"({"do":"loot_outbox","provider":"placement","dispatch":"delivery"})")).Output);
	TestTrue(TEXT("Delivery independent of original actor"),Str(*Pending,TEXT("owner"))==TEXT("alice") &&
		Arr(*Pending,TEXT("payload")).Num()==1 && Json(*Pending).Contains(TEXT("shore")));
	DB.Send(TEXT("view"),TEXT(R"({"do":"loot_view","roll":"spill","generation":1})"),0,TEXT("denied"));
	const auto Confirm=TEXT(R"({"do":"loot_reconcile","roll":"spill","revision":2,"generation":1,"provider":"placement",
		"dispatch":"delivery","confirmation":"placed"})");
	DB.Send(TEXT("ack"),Confirm);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Recovery never redelivers"),DB.Send(TEXT("ack"),Confirm).bReplay && DB.Send(TEXT("open"),Open).bReplay);
	TestEqual(TEXT("Container credited once"),Int(*Parse(DB.Send(TEXT("inside"),TEXT(R"({"do":"rule_read","key":"inside"})")).Output),TEXT("value")),int64(2));
	TestEqual(TEXT("Outstanding quantity issued once"),Int(*Parse(DB.Send(TEXT("issued"),TEXT(R"({"do":"loot_times","group":"marker"})")).Output),TEXT("issued")),int64(1));
	return true;
}
#endif
