// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGCanonicalTest, "UnrealExtendedSQLGameplay.Rules.CanonicalBytes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGCanonicalTest::RunTest(const FString&)
{
	using namespace ESG;
	FRandomStream Stream(6753);
	for (int32 I=0; I<100; ++I)
	{
		TSharedPtr<FJsonObject> Payload;
		if (!TestTrue(TEXT("Nested fixture"),Decode(TEXT(R"({"z":[0,1,2,[],{},{"d":true,"a":false,"b":null}],"a":{"":"\u015f\n\\\""},"quote\"key":{"z":"☃","B":[]}})"),Payload))) return false;
		for (int32 J=0; J<I; ++J)
			Payload->SetNumberField(FString::Printf(TEXT("field_%d"),Stream.RandRange(0,1000)),double(Stream.GetUnsignedInt())/37.-100000);
		TArray<FString> Before, After;
		ESG::JsonKeys(Payload->Values, Before);
		FString Reference;
		FJsonSerializer::Serialize(Clone(*Payload),TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Reference));
		const FString Current = Json(*Payload);
		ESG::JsonKeys(Payload->Values, After);
		if (!TestTrue(TEXT("Receipt bytes match sorted Unreal serialization"),Current.Equals(Reference,ESearchCase::CaseSensitive)) ||
			!TestTrue(TEXT("Serialization preserves the caller's traversal order"),Before==After)) return false;
	}
	return true;
}
#endif
