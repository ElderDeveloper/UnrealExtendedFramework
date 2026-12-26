// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioAuthority.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioViewReceiverTest,"UnrealExtendedSQLGameplay.Scenarios.ViewReceiver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioViewReceiverTest::RunTest(const FString&)
{
	using namespace ESG;
	FScenarioViewReceiver Receiver;
	const auto One=FGuid::NewGuid(), Two=FGuid::NewGuid(), Three=FGuid::NewGuid(), Four=FGuid::NewGuid();
	const auto Run=TEXT("survey"), Player=TEXT("alice");
	const FString View=TEXT(R"({"state":"active","epoch":1,"roster":3,"inventory":1,"objectives":1,
		"participant":{"player":"alice","participant":"pilot","run":"survey","life":1,"connected":true}})");
	const FTCHARToUTF8 Text(*View);
	TConstArrayView<uint8> Data(reinterpret_cast<const uint8*>(Text.Get()),Text.Length());
	TestTrue(TEXT("ticket required"),!Receiver.Append(One,0,Data,true) && !Receiver.Apply(One));
	TestTrue(TEXT("sequential only"),Receiver.Begin(One,1,Run,Player) && !Receiver.Append(One,2,Data,true) &&
		Receiver.Append(One,0,Data.Left(13),false) && !Receiver.Append(One,0,Data,true) && !Receiver.Current());
	TestTrue(TEXT("replacement clears the partial view"),Receiver.Begin(Two,2,Run,Player) &&
		!Receiver.Append(One,13,Data.RightChop(13),true) && !Receiver.Begin(One,1,Run,Player));
	TestTrue(TEXT("wait for confirmed delivery"),Receiver.Append(Two,0,Data.Left(10),false) &&
		Receiver.Append(Two,10,Data.RightChop(10),true) && !Receiver.Current() && !Receiver.Apply(One) &&
		Receiver.Apply(Two) && Receiver.Current() && !Receiver.Apply(Two));
	Receiver.Revoke(One);
	TestTrue(TEXT("stale removal has no effect"),Receiver.Current()!=nullptr);
	Receiver.Revoke(Two);
	TestTrue(TEXT("revocation clears the public view"),!Receiver.Current() && !Receiver.Begin(Two,2,Run,Player));
	TestTrue(TEXT("wrong viewer cannot apply"),Receiver.Begin(Three,3,Run,TEXT("bob")) &&
		!Receiver.Append(Three,0,Data,true) && !Receiver.Apply(Three) && !Receiver.Current());
	TArray<uint8> Large;
	Large.SetNumZeroed(16385);
	TestTrue(TEXT("size and malformed final bytes"),Receiver.Begin(Four,4,Run,Player) &&
		!Receiver.Append(Four,0,Large,false) && !Receiver.Append(Four,0,Data.Left(12),true) && !Receiver.Apply(Four));
	return true;
}
#endif
