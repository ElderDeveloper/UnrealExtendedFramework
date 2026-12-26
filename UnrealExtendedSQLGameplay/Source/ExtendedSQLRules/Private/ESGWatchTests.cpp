// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGWatch.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESGPlan.h"
#include "ESQLSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGRuleWatchTest, "UnrealExtendedSQLGameplay.Rules.Watch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGRuleWatchTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	FESQLProfile Profile;
	Profile.Id = TEXT("questions");
	Profile.InitialSchema = ESG::Schema();
	Profile.Tracked = { TEXT("rule_scope") };
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	TSharedPtr<FESQLSession> Db;
	if (!Owner || !TestTrue(TEXT("Open watch profile"), Owner->OpenSession(Profile, Db).IsSuccess())) return false;
	auto Drain = [&]()
	{
		const double End = FPlatformTime::Seconds() + 8.;
		while (Db->NumPending() && FPlatformTime::Seconds() < End)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		TestEqual(TEXT("All requests drained"), Db->NumPending(), 0);
	};
	auto Write = [&](const TCHAR* Scope, const TCHAR* Key)
	{
		FESGRequest R;
		R.Scope = Scope;
		R.Issuer = TEXT("ada");
		R.Request = Key;
		R.Input = TEXT(R"({"do":"rule_change","key":"keys","amount":1})");
		ESG::Submit(Db.ToSharedRef(), R, [this](FESGResult Result)
		{
			TestTrue(TEXT("Write accepted ") + Result.Reason, Result.bAccepted);
		});
		Drain();
	};
	const FString Condition = TEXT(R"({"ask":"rule_fact","key":"keys","at_least":1})");
	auto* Live = UESGWatch::WatchRule(Game.Get(), Profile.Id, TEXT("mine"), TEXT("ada"), Condition);
	int32 Calls = 0;
	Live->OnNativeAnswer.AddLambda([this, Live, &Calls](bool Known, bool Pass, int64 Revision)
	{
		++Calls;
		TestTrue(TEXT("Scope revision tracks committed fact"), Known && Revision == Calls - 1 && Pass == (Calls == 2));
		if (Pass) Live->Cancel();
	});
	Live->Activate();
	Drain();
	TestTrue(TEXT("Initial read is independent of writes"), Calls == 1 && Db->GetRevision() == 0 && Live->IsActive());
	Write(TEXT("elsewhere"), TEXT("unrelated"));
	TestEqual(TEXT("Only the observed scope wakes"), Calls, 1);
	Write(TEXT("mine"), TEXT("cross"));
	TestTrue(TEXT("Cancel during notification"), Calls == 2 && Live->IsFinished());
	Write(TEXT("mine"), TEXT("again"));
	TestEqual(TEXT("No further delivery"), Calls, 2);
	const int64 Previous = Db->GetRevision();
	auto* Once = UESGWatch::AskRule(Game.Get(), Profile.Id, TEXT("mine"), TEXT("ada"), Condition);
	int32 Answers = 0;
	Once->OnNativeAnswer.AddLambda([&Answers](bool Known, bool Pass, int64 Revision)
	{
		if (Known && Pass && Revision == 2) ++Answers;
	});
	Once->Activate();
	Drain();
	TestTrue(TEXT("One-shot question is read-only"), Once->IsFinished() && Answers == 1 && Previous == Db->GetRevision());
	auto* Cancelled = UESGWatch::WatchRule(Game.Get(), Profile.Id, TEXT("mine"), TEXT("ada"), Condition);
	Cancelled->OnNativeAnswer.AddLambda([&Answers](bool, bool, int64){ ++Answers; });
	Cancelled->Activate();
	Cancelled->Cancel();
	Drain();
	TestTrue(TEXT("Drop pending answer"), Answers == 1 && Cancelled->IsFinished());
	auto* Bad = UESGWatch::AskRule(Game.Get(), Profile.Id, TEXT("mine"), TEXT("ada"), TEXT(R"({"do":"rule_fact","key":"keys","value":20})"));
	Bad->Activate();
	Drain();
	TestTrue(TEXT("An action cannot be used as a question"), Bad->IsFinished() && Previous == Db->GetRevision());
	auto* Closing = UESGWatch::WatchRule(Game.Get(), Profile.Id, TEXT("mine"), TEXT("ada"), Condition);
	Closing->Activate();
	Db->Close();
	TestTrue(TEXT("Session close detaches watch"), Closing->IsFinished());
	return true;
}
#endif
