// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGItemPolicies.h"
#include "ESGSQLFixture.h"
#include "ESGView.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemAlarm, "UnrealExtendedSQLGameplay.Items.AlarmSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemAlarm::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	auto Until = [&](const TCHAR* What, TFunctionRef<bool()> Done)
	{
		const double End = FPlatformTime::Seconds() + 20;
		while (!Done() && FPlatformTime::Seconds() < End)
		{
			T.Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		return TestTrue(What,Done());
	};
	int32 Serial = 0;
	auto Ask = [&](const TCHAR* Question)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = FString::Printf(TEXT("ask_%d"),++Serial);
		R.Now = 1000000000;
		R.bPreview = true;
		R.Input = Question;
		return Parse(T.Run(R).Output);
	};
	auto Units = [&](const TCHAR* Item) { return Int(*Ask(*FString::Printf(TEXT(R"({"do":"item_tagged","from":"bag","item":"%s"})"),Item)),TEXT("count"),-1); };
	T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":100}}},
		{"do":"effect_define","effect":"light","lifetime":"endless","stacking":{"by":"source"},"while_active":[{"attribute":"speed","amount":1}]},
		{"do":"item_define","item":"ore","max_stack":20},{"do":"item_define","item":"bar","max_stack":20},{"do":"item_define","item":"mush","max_stack":20},
		{"do":"item_define","item":"fish","max_stack":5,"lasts":50,"turns_into":"mush"},
		{"do":"item_define","item":"ring","gives":[{"effect":"light","in":["equipment"]}]},
		{"do":"item_container_add","container":"bag","owner":"alice"},
		{"do":"item_container_add","container":"gear","owner":"alice","role":"equipment"},
		{"do":"item_container_add","container":"chest","owner":"party","shared":true},
		{"do":"item_open","container":"chest","verified":true,"ttl":2000000000},
		{"do":"item_give","item":"ore","to":"bag","count":10,"stack":"ore"},{"do":"item_give","item":"fish","to":"bag","count":3},
		{"do":"item_give","item":"bar","to":"bag","stack":"blade","separate":true},{"do":"item_give","item":"ring","to":"gear","count":4},
		{"do":"item_job_start","job":"smelt","from":"bag","price":[{"item":"ore","count":2}],"units":2,"duration":20,"output":{"item":"bar","to":"bag"},"auto":true},
		{"do":"item_hold","hold":"sale","until":30,"price":[{"item":"ore","count":3}],"from":"bag"}
	]})"));
	T.Send(TEXT("attempt"),TEXT(R"({"do":"item_attempt_start","attempt":"polish","stack":"blade","deadline":45,"fee":{"from":"bag","item":"ore"},"returns":{"timeout":["fee"]}})"));
	auto Alarm = FESGAlarm::Start(T.Db.ToSharedRef(),TEXT("test_world"),TEXT("alarm"),TEXT("items_1"));
	if (!TestTrue(TEXT("Started"),Alarm.IsValid()) || !Until(TEXT("The world opens"),[&] { return Alarm->IsOpen(); })) return false;
	TArray<FString> Failures;
	Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) Failures.Add(Feature + TEXT(" ") + Result.Reason); });
	Until(TEXT("The first unit is next"),[&] { return Alarm->NextDue() == 20; });
	auto ChestIsOpen = [&]
	{
		const auto Bags = Ask(TEXT(R"({"do":"item_bags"})"));
		return !Bags->HasField(TEXT("missing")) && Obj(*Obj(*Bags,TEXT("bags")),TEXT("chest")) != nullptr;
	};
	TestFalse(TEXT("The opening closed the chest"),ChestIsOpen());
	T.Db->SetWorldTimeUs(20000);
	Until(TEXT("Then the reservation"),[&] { return Alarm->NextDue() == 30; });
	TestTrue(TEXT("One bar was delivered"),Units(TEXT("bar")) == 2 && Units(TEXT("ore")) == 7);
	T.Db->SetWorldTimeUs(49000);
	Until(TEXT("Then the fish"),[&] { return Alarm->NextDue() == 50; });
	const auto Ore = Ask(TEXT(R"({"do":"item_count","from":"bag","item":"ore"})"));
	TestTrue(TEXT("The reservation ended, the job is done and the late attempt returned its fee"),Units(TEXT("bar")) == 3 && Int(*Ore,TEXT("count")) == 6 && Int(*Ore,TEXT("available")) == 6);
	T.Db->SetWorldTimeUs(60000);
	Until(TEXT("Nothing is left"),[&] { return Alarm->NextDue() == -1 && T.Db->NumPending() == 0; });
	TestTrue(TEXT("The fish spoiled"),Units(TEXT("fish")) == 0 && Units(TEXT("mush")) == 3);
	// Bread lives by the days of a town. The alarm settles it when the calendar goes on, although no item changed.
	T.Send(TEXT("baked"),TEXT(R"({"do":[{"do":"rule_calendar","clock":"town","to":0},{"do":"item_define","item":"bread","max_stack":5,"lasts":2,"clock":"town","turns_into":"mush"},{"do":"item_give","item":"bread","to":"bag","count":2}]})"),60);
	T.Send(TEXT("first_day"),TEXT(R"({"do":"rule_calendar","clock":"town","revision":1,"to":1})"),60);
	Until(TEXT("One day is not enough"),[&] { return Alarm->NextDue() == -1 && T.Db->NumPending() == 0; });
	TestEqual(TEXT("Still fresh"),Units(TEXT("bread")),int64(2));
	T.Send(TEXT("second_day"),TEXT(R"({"do":"rule_calendar","clock":"town","revision":2,"to":2})"),60);
	Until(TEXT("The bread is stale"),[&] { return Units(TEXT("bread")) == 0 && Units(TEXT("mush")) == 5; });
	Until(TEXT("And that is all"),[&] { return Alarm->NextDue() == -1 && T.Db->NumPending() == 0; });
	// Definitions that are installed during play close nothing. The players are still there.
	T.Send(TEXT("look_inside"),TEXT(R"({"do":"item_open","container":"chest","verified":true,"ttl":2000000000})"),60);
	Alarm.Reset();
	Alarm = FESGAlarm::Start(T.Db.ToSharedRef(),TEXT("test_world"),TEXT("alarm"),TEXT("items_2"));
	Until(TEXT("The world opens for the new definitions"),[&] { return Alarm->IsOpen(); });
	TestTrue(TEXT("The chest stays open"),ChestIsOpen());
	Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) Failures.Add(Feature + TEXT(" ") + Result.Reason); });
	TestTrue(TEXT("Nothing was refused ") + FString::Join(Failures,TEXT(", ")),Failures.IsEmpty());
	T.Drain();
	const int64 Quiet = T.Db->GetRevision();
	const double End = FPlatformTime::Seconds() + .2;
	while (FPlatformTime::Seconds() < End) { T.Db->Update(); FPlatformProcess::SleepNoStats(.002f); }
	TestEqual(TEXT("An idle world writes nothing"),T.Db->GetRevision(),Quiet);
	Alarm->KeepFinishedMs = 5;
	T.Db->SetWorldTimeUs(100000000);
	Until(TEXT("Finished work leaves"),[&] { const auto Use = Ask(TEXT(R"({"do":"rule_usage"})")); return Obj(*Use,TEXT("families")) && !Obj(*Use,TEXT("families"))->HasField(TEXT("items/jobs")) && !Obj(*Use,TEXT("families"))->HasField(TEXT("items/attempts")); });
	Alarm.Reset();
	return T.Reopen();
}

/** A project's own rule: the brighter label wins, but two finished ones stay apart. */
static bool MixBrighter(const FJsonValue& Held, int64, const FJsonValue& Incoming, int64, TSharedPtr<FJsonValue>& Joined)
{
	if (Held.AsNumber() >= 100 && Incoming.AsNumber() >= 100) return false;
	Joined = MakeShared<FJsonValueNumber>(FMath::Max(Held.AsNumber(),Incoming.AsNumber()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemOwnMixing, "UnrealExtendedSQLGameplay.Items.OwnMixing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemOwnMixing::RunTest(const FString&)
{
	using namespace ESG;
	const TCHAR* Lamp = TEXT(R"({"do":"item_define","item":"lamp","max_stack":10,"fields":{"glow":{"type":"int","merge":"custom_brighter"}}})");
	{
		World::FFixture T{*this};
		T.Execute(Lamp,0,TEXT("alice"),TEXT("invalid_field"));
	}
	TestFalse(TEXT("Only names of a project"),ESG::Items::RegisterMixing(TEXT("brighter"),&MixBrighter));
	TestTrue(TEXT("Registered"),ESG::Items::RegisterMixing(TEXT("custom_brighter"),&MixBrighter));
	TestFalse(TEXT("Once"),ESG::Items::RegisterMixing(TEXT("custom_brighter"),&MixBrighter));
	{
		World::FFixture T{*this};
		T.Execute(Lamp);
		T.Execute(TEXT(R"({"do":[{"do":"item_container_add","container":"bag","owner":"alice"},{"do":"item_give","item":"lamp","to":"bag","stack":"a","count":2,"state":{"glow":40}},
			{"do":"item_give","item":"lamp","to":"bag","count":1,"state":{"glow":100}}]})"));
		T.Execute(TEXT(R"({"do":"item_inspect","stack":"a"})"));
		TestTrue(TEXT("The brighter one wins"),Int(*T.Result,TEXT("count")) == 3 && Int(*Obj(*T.Result,TEXT("state")),TEXT("glow")) == 100);
		T.Execute(TEXT(R"({"do":"item_give","item":"lamp","to":"bag","stack":"b","count":1,"state":{"glow":100}})"));
		T.Execute(TEXT(R"({"do":"item_inspect","stack":"b"})"));
		TestEqual(TEXT("Two finished ones stay apart"),Int(*T.Result,TEXT("count")),int64(1));
		T.Execute(TEXT(R"({"do":"item_tidy","container":"bag"})"));
		TestEqual(TEXT("Also when the bag is sorted"),Int(*T.Result,TEXT("merged"),-1),int64(0));
	}
	ESG::Items::UnregisterMixing(TEXT("custom_brighter"));
	return true;
}

// A curse that only the host knows. The player learns nothing about it, not even from the single units of a stack.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemHiddenField, "UnrealExtendedSQLGameplay.Items.HiddenFieldSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemHiddenField::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("init"),TEXT(R"({"do":[{"do":"item_define","item":"ring","max_stack":5,"fields":{"cursed":{"type":"bool","visible":"host","merge":"origin"},"old":{"type":"bool","visible":"host"}}},{"do":"item_container_add","container":"bag","owner":"alice"},
		{"do":"item_give","item":"ring","to":"bag","stack":"a","count":2,"state":{"cursed":true,"old":true}},{"do":"item_give","item":"ring","to":"bag","stack":"b","state":{"cursed":false,"old":false}}]})"));
	TestTrue(TEXT("The host sees it"),T.Send(TEXT("host"),TEXT(R"({"do":"item_inspect","stack":"a"})")).Output.Contains(TEXT("cursed")));
	FESGRequest Player;
	Player.Scope = TEXT("test_world");
	Player.Issuer = TEXT("alice");
	Player.Resolve = [](const FJsonObject& Input, const FJsonObject&) { return Clone(Input); };
	Player.Request = TEXT("player");
	Player.Input = TEXT(R"({"do":"item_inspect","stack":"a"})");
	const auto Seen = T.Run(Player);
	TestTrue(TEXT("The player sees the stack"),Seen.bAccepted && Int(*Parse(Seen.Output),TEXT("count")) == 2);
	TestFalse(TEXT("But no curse, also not in the lots"),Seen.Output.Contains(TEXT("cursed")) || Seen.Output.Contains(TEXT("\"old\"")));
	Player.Request = TEXT("compare");
	Player.Input = TEXT(R"({"do":"item_compare","left":"a","right":"b"})");
	const auto Compared = T.Run(Player);
	TestTrue(TEXT("They differ, and nobody says why"),Compared.bAccepted && !Bool(*Parse(Compared.Output),TEXT("value"),true) && !Compared.Output.Contains(TEXT("old")));

	// A recipe asks for a skill and takes a favour that only the host may know. It works for the player all the same, and
	// the offer does not tell the number.
	T.Send(TEXT("forge"),TEXT(R"({"do":[{"do":"rule_fact_define","key":"skill","revision":0,"visible":"host"},{"do":"rule_fact_define","key":"favour","revision":0,"visible":"host"},{"do":"rule_change","key":"skill","amount":4},{"do":"rule_change","key":"favour","amount":9},
		{"do":"item_define","item":"ore","max_stack":9},{"do":"item_define","item":"bar"},{"do":"item_give","item":"ore","to":"bag","count":5},
		{"do":"item_recipe","recipe":"smelt","revision":0,"route":"forge","lane":"fire","duration":5,"price":[{"item":"ore"}],"output":{"item":"bar"},"learned_fact":"skill","level_fact":"skill","min_level":3,"fee":2,"currency":"favour"}]})"));
	const TCHAR* Offer = TEXT(R"({"do":"item_job_quote","recipe":"smelt","route":"forge","from":"bag","to":"bag"})");
	TestEqual(TEXT("The host sees the level"),Int(*Parse(T.Send(TEXT("host_offer"),Offer).Output),TEXT("level")),int64(4));
	auto Press = [&](const TCHAR* Request, const FString& Input)
	{
		Player.Request = Request;
		Player.Input = Input;
		const auto Reply = T.Run(Player);
		TestTrue(FString(Request) + TEXT(" ") + Reply.Reason,Reply.bAccepted);
		return Parse(Reply.Output);
	};
	const auto Shown = Press(TEXT("offer"),Offer);
	TestTrue(TEXT("The player gets the offer without it"),Int(*Shown,TEXT("fee")) == 2 && !Shown->HasField(TEXT("level")));
	Press(TEXT("begin"),FString::Printf(TEXT(R"({"do":"item_job_start","job":"j","recipe":"smelt","route":"forge","from":"bag","to":"bag","quote":"%s"})"),*Str(*Shown,TEXT("quote"))));
	TestFalse(TEXT("Nor does the running job tell it"),Press(TEXT("status"),TEXT(R"({"do":"item_job_status","job":"j"})"))->HasField(TEXT("level")));
	Press(TEXT("cancel"),TEXT(R"({"do":"item_job_cancel","job":"j"})"));
	TestEqual(TEXT("The favour came back"),Int(*Parse(T.Send(TEXT("favour"),TEXT(R"({"do":"rule_read","key":"favour"})")).Output),TEXT("value")),int64(9));
	return true;
}

// Only an opened chest runs out by the clock. A window with the own bags costs nothing while nobody changes them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemViewClock, "UnrealExtendedSQLGameplay.Items.ViewClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemViewClock::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"mush"},{"do":"item_define","item":"berry","lasts":50,"turns_into":"mush"},
		{"do":"item_container_add","container":"bag","owner":"alice"},{"do":"item_container_add","container":"gear","owner":"alice","role":"equipment"},
		{"do":"item_container_add","container":"party","owner":"crew","shared":true},{"do":"item_give","item":"ore","to":"bag","count":3},{"do":"item_give","item":"berry","to":"bag"}]})"));
	auto Seen = [&](const TCHAR* Question, int64 At, bool bExpectLive)
	{
		bool bLive = !bExpectLive;
		const auto Answer = Look(*T.State,TEXT("test_world"),TEXT("alice"),*Parse(Question),At,{},&bLive);
		TestEqual(FString::Printf(TEXT("%s at %lld follows the clock"),Question,At),bLive,bExpectLive);
		return Answer;
	};
	const TCHAR* Bags = TEXT(R"({"ask":"item_bags"})");
	const TCHAR* Party = TEXT(R"({"ask":"item_contents","container":"party"})");
	Seen(Bags,1,false);
	TestNotNull(TEXT("The own bag"),Seen(TEXT(R"({"ask":"item_contents","container":"bag"})"),1,false).Get());
	Seen(TEXT(R"({"ask":"item_worn"})"),1,false);
	Seen(TEXT(R"({"ask":"item_work"})"),1,false);
	TestNull(TEXT("A closed chest"),Seen(Party,1,false).Get());
	T.Execute(TEXT(R"({"do":[{"do":"item_open","container":"party","verified":true,"ttl":20},{"do":"item_give","item":"ore","to":"party","count":2,"verified":true,"access":{"party":1}}]})"),1);
	const auto Open = Seen(Party,2,true);
	TestTrue(TEXT("The opened chest"),Open && Int(*Open,TEXT("count")) == 1);
	const auto All = Seen(Bags,2,true);
	TestTrue(TEXT("It stands beside the own bags"),All && Obj(*All,TEXT("bags"))->HasField(TEXT("party")));
	TestNull(TEXT("It ran out and nobody wrote anything"),Seen(Party,21,false).Get());
	const auto Left = Seen(Bags,21,false);
	TestTrue(TEXT("The own bags stay"),Left && Obj(*Left,TEXT("bags"))->Values.Num() == 2);
	return true;
}
#endif
