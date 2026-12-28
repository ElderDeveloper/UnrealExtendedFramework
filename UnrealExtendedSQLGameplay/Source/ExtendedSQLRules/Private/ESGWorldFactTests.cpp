// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFacts.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGWatch.h"
#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLiveGate, "UnrealExtendedSQLGameplay.Rules.LiveGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLiveGate::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	double Distance=3;
	int Calls=0;
	auto Sensor=[&](const FString& Scope,const FString& Actor,const FString& Target)
	{
		FESGWorldSample Sample;
		++Calls;
		Sample.Known=Scope==TEXT("test_world") && Actor==TEXT("alice") && Target==TEXT("anvil");
		Sample.Value=Distance;
		return Sample;
	};
	const auto Lease=UESGWorldFacts::Register(F.Db.ToSharedRef(),TEXT("range"),2,Sensor);
	TestTrue(TEXT("unique version"),Lease.IsValid() && !UESGWorldFacts::Register(F.Db.ToSharedRef(),TEXT("range"),2,Sensor).IsValid());
	const TCHAR* Take=TEXT(R"({"when":{"ask":"rule_world","name":"range","version":2,"target":"anvil","at_most":4},"do":"rule_change","key":"ore","amount":1})");
	F.Send(TEXT("one"),Take);
	Distance=9;
	TestTrue(TEXT("same grant bypasses world callback"),F.Send(TEXT("one"),Take).bReplay && Calls==Tests::Calls(1));
	F.Send(TEXT("moved"),Take,0,TEXT("condition"));
	F.Send(TEXT("other"),Take,0,TEXT("unknown"),TEXT("bob"));
	F.Send(TEXT("wrong"),TEXT(R"({"when":{"not":{"ask":"rule_world","name":"range","version":1,"target":"anvil","at_most":4}},"do":"rule_change","key":"ore","amount":1})"),0,TEXT("unknown"));
	TestTrue(TEXT("remove provider"),UESGWorldFacts::Remove(F.Db.ToSharedRef(),Lease));
	F.Send(TEXT("gone"),Take,0,TEXT("unknown"));
	FGuid Local;
	Local=UESGWorldFacts::Register(F.Db.ToSharedRef(),TEXT("range"),2,[&](const FString&,const FString&,const FString&)
	{
		FESGWorldSample Result;
		Result.Known=true;
		UESGWorldFacts::Remove(F.Db.ToSharedRef(),Local);
		return Result;
	});
	TestFalse(TEXT("old handle cannot remove replacement"),UESGWorldFacts::Remove(F.Db.ToSharedRef(),Lease));
	F.Send(TEXT("unbind"),Take,0,TEXT("unknown"));
	Distance=0;
	TestTrue(TEXT("reregister"),UESGWorldFacts::Register(F.Db.ToSharedRef(),TEXT("range"),2,Sensor).IsValid());
	if (!F.Reopen()) return false;
	F.Send(TEXT("new_session"),Take,0,TEXT("unknown"));
	const auto Count=F.Send(TEXT("count"),TEXT(R"({"do":"rule_read","key":"ore"})"));
	TestEqual(TEXT("only first grant"),Int(*Parse(Count.Output),TEXT("value")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGClockWatch, "UnrealExtendedSQLGameplay.Rules.ClockWatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGClockWatch::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	FESQLProfile Profile;
	Profile.Id=TEXT("clock_watch");
	Profile.InitialSchema=ESG::Schema();
	Profile.Tracked={TEXT("rule_scope")};
	auto* Owner=Game.GetSubsystem<UESQLSubsystem>();
	TSharedPtr<FESQLSession> Db;
	if (!Owner || !TestTrue(TEXT("open"),Owner->OpenSession(Profile,Db).IsSuccess())) return false;
	auto Drain=[&]()
	{
		Db->Update();
		const double End=FPlatformTime::Seconds() + 60;
		while (Db->NumPending() && FPlatformTime::Seconds()<End)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		TestEqual(TEXT("all reads settled"),Db->NumPending(),0);
	};
	auto* Live=UESGWatch::WatchRule(Game.Get(),Profile.Id,TEXT("town"),TEXT("alice"),
		TEXT(R"({"all":[{"ask":"rule_now","at_least":200},{"ask":"rule_world","name":"distance","target":"door","version":1,"at_most":2}]})"));
	TArray<int32> Answers;
	Live->OnNativeAnswer.AddLambda([this,&Answers](bool Known,bool Pass,int64 Revision)
	{
		TestEqual(TEXT("no SQL commits"),Revision,int64(0));
		Answers.Add(!Known ? -1 : Pass ? 1 : 0);
	});
	Live->Activate();
	Drain();
	TestTrue(TEXT("false dominates unknown"),Answers==TArray<int32>({0}));
	TestTrue(TEXT("advance while no writer"),Db->SetWorldTimeUs(200000));
	Drain();
	TestTrue(TEXT("missing live input"),Answers==TArray<int32>({0,-1}));
	double Meters=1;
	UESGWorldFacts::Register(Db.ToSharedRef(),TEXT("distance"),1,[&Meters](const FString&,const FString&,const FString&)
	{
		FESGWorldSample Sample;
		Sample.Known=true;
		Sample.Value=Meters;
		return Sample;
	});
	Live->RefreshGameplayRule();
	Live->RefreshGameplayRule();
	Drain();
	TestTrue(TEXT("coalesced live update"),Answers==TArray<int32>({0,-1,1}));
	Meters=5;
	Db->SetWorldTimeUs(300000);
	Drain();
	TestTrue(TEXT("movement at same SQL revision"),Answers==TArray<int32>({0,-1,1,0}));
	Live->Cancel();
	Db->SetWorldTimeUs(400000);
	Drain();
	TestEqual(TEXT("no late updates"),Answers.Num(),4);
	Db->Close();
	return true;
}
#endif
