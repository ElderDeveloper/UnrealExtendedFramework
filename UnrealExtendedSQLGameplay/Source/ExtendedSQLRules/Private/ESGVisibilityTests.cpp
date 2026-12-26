// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWatch.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "ESGWorldFacts.h"
#include "ESQLSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGViewerGate, "UnrealExtendedSQLGameplay.Rules.ProjectedGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGViewerGate::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	FESQLProfile Profile;
	Profile.Id = TEXT("visibility");
	Profile.InitialSchema = ESG::Schema();
	Profile.Tracked = { TEXT("rule_scope") };
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	TSharedPtr<FESQLSession> Db;
	if (!Owner || !TestTrue(TEXT("open"),Owner->OpenSession(Profile,Db).IsSuccess())) return false;
	auto Drain = [&]()
	{
		const double End = FPlatformTime::Seconds() + 8.;
		while (Db->NumPending() && FPlatformTime::Seconds() < End)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		TestEqual(TEXT("all requests settled"),Db->NumPending(),0);
	};
	auto Write = [&](const FString& Key, const FString& Input)
	{
		FESGRequest Request;
		Request.Scope = TEXT("camp");
		Request.Issuer = TEXT("ada");
		Request.Request = Key;
		Request.Input = Input;
		ESG::Submit(Db.ToSharedRef(),Request,[this](FESGResult Result)
		{
			TestTrue(TEXT("change committed ") + Result.Reason,Result.bAccepted);
		});
		Drain();
	};
	Write(TEXT("seed"),TEXT(R"({"do":[{"do":"rule_fact","key":"power","value":9},
		{"do":"rule_fact","key":"power","owner":"guard","value":7}]})"));
	const FString Key = TEXT(R"({"ask":"rule_read","key":"key","is":1})");
	const FString Bound = TEXT(R"({"ask":"rule_read","owner":"guard","key":"power","plus":2})");
	const FString Power = FString::Printf(TEXT(R"({"ask":"rule_read","key":"power","at_least":%s})"),*Bound);
	const FString Tired = TEXT(R"({"ask":"rule_read","key":"exhaustion","at_least":1})");
	const FString Condition = FString::Printf(TEXT(R"({"any":[%s,{"all":[%s,{"not":%s}]}]})"),*Key,*Power,*Tired);
	auto* Gate = UESGWatch::WatchForViewer(Game.Get(),Profile.Id,TEXT("camp"),TEXT("ada"),Condition,{Key,Power,Bound});
	TArray<int32> Answers;
	Gate->OnNativeAnswer.AddLambda([this,&Answers](bool Known, bool Pass, int64 Revision)
	{
		Answers.Add(Known ? int32(Pass) : -1);
		TestEqual(TEXT("only visible transitions count"),Revision,int64(Answers.Num()));
	});
	Gate->Activate();
	Drain();
	TestTrue(TEXT("negation of hidden fact stays unknown"),Answers == TArray<int32>({-1}));
	Write(TEXT("tired"),TEXT(R"({"do":"rule_fact","key":"exhaustion","value":1})"));
	TestEqual(TEXT("secret write invisible"),Answers.Num(),1);
	Gate->SetGameplayVisibility({Tired,Power,Bound,Key});
	Drain();
	Write(TEXT("rest"),TEXT(R"({"do":"rule_fact","key":"exhaustion","value":0})"));
	TestTrue(TEXT("visible refusal and recovery"),Answers == TArray<int32>({-1,0,1}));
	Gate->SetGameplayVisibility({Key,Power,Tired});
	Drain();
	TestEqual(TEXT("computed threshold has independent visibility"),Answers.Last(),-1);
	Gate->SetGameplayVisibility({Key,Power,Bound});
	Write(TEXT("key"),TEXT(R"({"do":"rule_fact","key":"key","value":1})"));
	TestEqual(TEXT("visible key decides the alternative"),Answers.Last(),1);
	// Revoke while another read is already queued.
	Gate->RefreshGameplayRule();
	TestFalse(TEXT("invalid replacement fails closed"),Gate->SetGameplayVisibility({Key,TEXT("invalid")}));
	Drain();
	TestTrue(TEXT("no old answer after withdrawal"),Answers == TArray<int32>({-1,0,1,-1,1,-1}));
	Gate->Cancel();

	const FString Sensor = TEXT(R"({"ask":"rule_world","name":"distance","target":"bridge","version":1,"at_most":2})");
	auto* Live = UESGWatch::WatchForViewer(Game.Get(),Profile.Id,TEXT("camp"),TEXT("ada"),Sensor,{});
	int32 Samples = 0, Replies = 0;
	UESGWorldFacts::Register(Db.ToSharedRef(),TEXT("distance"),1,[&](const FString&,const FString&,const FString&)
	{
		++Samples;
		Live->SetGameplayVisibility({});
		FESGWorldSample Answer;
		Answer.Known = true;
		return Answer;
	});
	Live->OnNativeAnswer.AddLambda([&](bool Known,bool,int64)
	{
		TestFalse(TEXT("no live private observation"),Known);
		++Replies;
	});
	Live->Activate();
	Drain();
	TestTrue(TEXT("hidden provider never called"),Replies == 1 && Samples == 0);
	Live->SetGameplayVisibility({Sensor});
	Drain();
	TestTrue(TEXT("self-revoking provider fences stale success"),Samples == 1 && Replies == 1);
	Live->Cancel();
	Db->Close();
	return true;
}
#endif
