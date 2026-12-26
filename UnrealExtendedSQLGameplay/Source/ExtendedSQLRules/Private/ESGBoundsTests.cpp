// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGIntentComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGBoundsTest,"UnrealExtendedSQLGameplay.Rules.ReadbackLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGBoundsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Fixture(*this);
	Fixture.Profile.Limits.MaxResultBytes = 2048;
	if (!Fixture.Open()) return false;
	FESGRequest R;
	R.Issuer=TEXT("ada");
	R.Scope=TEXT("test");
	R.Input=TEXT(R"({"do":"rule_change","key":"stars","amount":1})");
	bool Stopped=false;
	for (int32 I=1; I<100; ++I)
	{
		R.Request = LexToString(I);
		auto Outcome = Fixture.Run(R);
		if (Outcome.bAccepted) continue;
		TestEqual(TEXT("no oversized commit"),Outcome.Reason,FString(TEXT("scope_too_large")));
		R.Request = TEXT("verify");
		R.Input = TEXT(R"({"do":"rule_read","key":"stars"})");
		R.bPreview = true;
		auto Read = Fixture.Run(R);
		TestTrue(TEXT("last legal scope remains readable"),I>1 && Read.bAccepted && Int(*Parse(Read.Output),TEXT("value"))==I-1);
		Stopped=true;
		break;
	}
	TestTrue(TEXT("exercised byte limit"),Stopped);
	TestTrue(TEXT("strings don't count as nesting"), SafeDepth(TEXT(R"({"text":"[[{{}}]"})")));
	TestFalse(TEXT("bound parser depth"),SafeDepth(FString::ChrN(65,'[')+FString::ChrN(65,']')));
	auto State=MakeShared<FJsonObject>();
	TestFalse(TEXT("bad bounds"),Evaluate(R,*Parse(TEXT(R"({"do":"rule_change","key":"stars","amount":1,"max":false})")),State).bAccepted);
	FESGIntent Intent;
	Intent.Verb=TEXT("buy");
	Intent.Target=TEXT("wand");
	TestFalse(TEXT("missing request"),Intent.IsValid());
	Intent.RequestId=FGuid::NewGuid();
	TestTrue(TEXT("typed intent"),Intent.IsValid());
	Intent.Target=TEXT("table.field");
	TestFalse(TEXT("host selector refused"),Intent.IsValid());
	return true;
}
#endif
