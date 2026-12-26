// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsRaceHoldUpgradeSQL, TEXT("UnrealExtendedSQLGameplay.Items.RaceHoldUpgradeSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsRaceHoldUpgradeSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"bob\"},{\"do\":\"item_define\",\"item\":\"blade\"},{\"do\":\"item_give\",\"item\":\"blade\",\"stack\":\"blade\",\"to\":\"bag\"}]}"));
	FESGRequest Try[2] = {R,R};
	Try[0].Request = TEXT("reserve");
	Try[0].Input = TEXT("{\"do\":\"item_hold\",\"hold\":\"craft\",\"purpose\":\"material\",\"stacks\":[{\"stack\":\"blade\",\"container\":\"bag\",\"revision\":1}]}");
	Try[1].Request = TEXT("compete");
	Try[1].Input = TEXT("{\"do\":\"item_job_start\",\"job\":\"compete\",\"upgrade\":{\"stack\":\"blade\",\"revision\":1,\"quality\":2}}");
	FESGResult Reply[2];
	for (int32 I=0; I<2; ++I)
	{
		Submit(T.Db.ToSharedRef(),Try[I],[&Reply,I](FESGResult Response){ Reply[I]=MoveTemp(Response); });
	}
	T.Drain();
	if (!TestTrue(TEXT("Exactly one contender committed"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted != Reply[1].bAccepted)) return false;
	if (!T.Reopen()) return false;
	for (int32 I=0; I<2; ++I)
	{
		const auto Replay = T.Run(Try[I]);
		TestTrue(TEXT("Stable decision"),Replay.bReplay && Replay.bAccepted==Reply[I].bAccepted && Replay.Reason==Reply[I].Reason && Replay.Events.IsEmpty());
	}
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Single settlement"),Int(*Out,TEXT("reserved"))==1 && Int(*Out,TEXT("available"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsRaceHoldWithdrawalSQL, TEXT("UnrealExtendedSQLGameplay.Items.RaceHoldWithdrawalSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsRaceHoldWithdrawalSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"bob\"},{\"do\":\"item_define\",\"item\":\"blade\"},{\"do\":\"item_give\",\"item\":\"blade\",\"stack\":\"blade\",\"to\":\"bag\"}]}"));
	FESGRequest Try[2] = {R,R};
	Try[0].Request = TEXT("reserve");
	Try[0].Input = TEXT("{\"do\":\"item_hold\",\"hold\":\"craft\",\"purpose\":\"material\",\"stacks\":[{\"stack\":\"blade\",\"container\":\"bag\",\"revision\":1}]}");
	Try[1].Request = TEXT("compete");
	Try[1].Input = TEXT("{\"do\":\"item_take\",\"from\":\"bag\",\"stack\":\"blade\",\"revision\":1}");
	FESGResult Reply[2];
	for (int32 I=0; I<2; ++I)
	{
		Submit(T.Db.ToSharedRef(),Try[I],[&Reply,I](FESGResult Response){ Reply[I]=MoveTemp(Response); });
	}
	T.Drain();
	if (!TestTrue(TEXT("Exactly one contender committed"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted != Reply[1].bAccepted)) return false;
	if (!T.Reopen()) return false;
	for (int32 I=0; I<2; ++I)
	{
		const auto Replay = T.Run(Try[I]);
		TestTrue(TEXT("Stable decision"),Replay.bReplay && Replay.bAccepted==Reply[I].bAccepted && Replay.Reason==Reply[I].Reason && Replay.Events.IsEmpty());
	}
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Single settlement"),Int(*Out,TEXT("reserved"))==int64(Reply[0].bAccepted) && Int(*Out,TEXT("available"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsRaceHoldTransferSQL, TEXT("UnrealExtendedSQLGameplay.Items.RaceHoldTransferSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsRaceHoldTransferSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"bob\"},{\"do\":\"item_define\",\"item\":\"blade\"},{\"do\":\"item_give\",\"item\":\"blade\",\"stack\":\"blade\",\"to\":\"bag\"}]}"));
	FESGRequest Try[2] = {R,R};
	Try[0].Request = TEXT("reserve");
	Try[0].Input = TEXT("{\"do\":\"item_hold\",\"hold\":\"craft\",\"purpose\":\"material\",\"stacks\":[{\"stack\":\"blade\",\"container\":\"bag\",\"revision\":1}]}");
	Try[1].Request = TEXT("compete");
	Try[1].Input = TEXT("{\"do\":\"item_move\",\"stack\":\"blade\",\"from\":\"bag\",\"to\":\"other\",\"revision\":1}");
	FESGResult Reply[2];
	for (int32 I=0; I<2; ++I)
	{
		Submit(T.Db.ToSharedRef(),Try[I],[&Reply,I](FESGResult Response){ Reply[I]=MoveTemp(Response); });
	}
	T.Drain();
	if (!TestTrue(TEXT("Exactly one contender committed"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted != Reply[1].bAccepted)) return false;
	if (!T.Reopen()) return false;
	for (int32 I=0; I<2; ++I)
	{
		const auto Replay = T.Run(Try[I]);
		TestTrue(TEXT("Stable decision"),Replay.bReplay && Replay.bAccepted==Reply[I].bAccepted && Replay.Reason==Reply[I].Reason && Replay.Events.IsEmpty());
	}
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Single settlement"),Int(*Out,TEXT("reserved"))==int64(Reply[0].bAccepted) && Int(*Out,TEXT("available"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsRaceHoldSaleSQL, TEXT("UnrealExtendedSQLGameplay.Items.RaceHoldSaleSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsRaceHoldSaleSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"bob\"},{\"do\":\"item_define\",\"item\":\"blade\"},{\"do\":\"item_give\",\"item\":\"blade\",\"stack\":\"blade\",\"to\":\"bag\"}]}"));
	FESGRequest Try[2] = {R,R};
	Try[0].Request = TEXT("reserve");
	Try[0].Input = TEXT("{\"do\":\"item_hold\",\"hold\":\"craft\",\"purpose\":\"material\",\"stacks\":[{\"stack\":\"blade\",\"container\":\"bag\",\"revision\":1}]}");
	Try[1].Request = TEXT("compete");
	Try[1].Input = TEXT("{\"do\":\"item_hold\",\"hold\":\"invoice\",\"purpose\":\"trade\",\"stacks\":[{\"stack\":\"blade\",\"revision\":1}]}");
	FESGResult Reply[2];
	for (int32 I=0; I<2; ++I)
	{
		Submit(T.Db.ToSharedRef(),Try[I],[&Reply,I](FESGResult Response){ Reply[I]=MoveTemp(Response); });
	}
	T.Drain();
	if (!TestTrue(TEXT("Exactly one contender committed"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted != Reply[1].bAccepted)) return false;
	if (!T.Reopen()) return false;
	for (int32 I=0; I<2; ++I)
	{
		const auto Replay = T.Run(Try[I]);
		TestTrue(TEXT("Stable decision"),Replay.bReplay && Replay.bAccepted==Reply[I].bAccepted && Replay.Reason==Reply[I].Reason && Replay.Events.IsEmpty());
	}
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Single settlement"),Int(*Out,TEXT("reserved"))==1 && Int(*Out,TEXT("available"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsNestedExpirySQL, TEXT("UnrealExtendedSQLGameplay.Items.NestedExpirySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsNestedExpirySQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"satchel\"},{\"do\":\"item_define\",\"item\":\"dust\"},{\"do\":\"item_define\",\"item\":\"fruit\",\"lasts\":5,\"turns_into\":\"dust\",\"most_owned\":2},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_1\",\"to\":\"bag\"},{\"do\":\"item_container_add\",\"container\":\"nest_1\",\"owner\":\"alice\",\"parent\":\"satchel_1\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_2\",\"to\":\"nest_1\"},{\"do\":\"item_container_add\",\"container\":\"nest_2\",\"owner\":\"alice\",\"parent\":\"satchel_2\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_3\",\"to\":\"nest_2\"},{\"do\":\"item_container_add\",\"container\":\"nest_3\",\"owner\":\"alice\",\"parent\":\"satchel_3\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_4\",\"to\":\"nest_3\"},{\"do\":\"item_container_add\",\"container\":\"nest_4\",\"owner\":\"alice\",\"parent\":\"satchel_4\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_5\",\"to\":\"nest_4\"},{\"do\":\"item_container_add\",\"container\":\"nest_5\",\"owner\":\"alice\",\"parent\":\"satchel_5\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_6\",\"to\":\"nest_5\"},{\"do\":\"item_container_add\",\"container\":\"nest_6\",\"owner\":\"alice\",\"parent\":\"satchel_6\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_7\",\"to\":\"nest_6\"},{\"do\":\"item_container_add\",\"container\":\"nest_7\",\"owner\":\"alice\",\"parent\":\"satchel_7\"},{\"do\":\"item_give\",\"item\":\"satchel\",\"stack\":\"satchel_8\",\"to\":\"nest_7\"},{\"do\":\"item_container_add\",\"container\":\"nest_8\",\"owner\":\"alice\",\"parent\":\"satchel_8\"},{\"do\":\"item_give\",\"item\":\"fruit\",\"stack\":\"fresh\",\"to\":\"nest_8\"},{\"do\":\"item_hold\",\"hold\":\"frozen\",\"stacks\":[\"fresh\"],\"until\":8}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_give\",\"item\":\"fruit\",\"stack\":\"later\",\"to\":\"bag\"}"), 2);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_give\",\"item\":\"fruit\",\"stack\":\"one_more\",\"to\":\"nest_7\"}"), 2, TEXT("too_many"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"fruit\"}"), 6);
	TestTrue(TEXT("Earlier hold never hides other alarms"),Int(Ensure(*Out,TEXT("next_expiry")),TEXT("expires"))==5 && Int(Ensure(*Out,TEXT("next_unheld_expiry")),TEXT("expires"))==7);
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_expire\",\"stack\":\"fresh\"}"), 6, TEXT("blocked"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_expire\",\"stack\":\"later\",\"birth\":10,\"expires\":7,\"custody\":1}"), 7);
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_hold_expire\",\"hold\":\"frozen\",\"generation\":1}"), 8);
	if (!T.Reopen()) return false;
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_expire\",\"stack\":\"fresh\",\"birth\":9,\"expires\":6,\"custody\":1}"), 8, TEXT("stale_expiry"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_expire\",\"stack\":\"fresh\",\"birth\":9,\"expires\":5,\"custody\":1}"), 8);
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"dust\"}"), 8);
	TestTrue(TEXT("Nested and loose item both converted"),Int(*Out,TEXT("count"))==2 && !Out->HasField(TEXT("next_expiry")));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_count\",\"from\":\"nest_8\",\"item\":\"dust\"}"), 8);
	TestTrue(TEXT("Conversion stays in socket"),Int(*Out,TEXT("count"))==1);
	return true;
}
#endif
