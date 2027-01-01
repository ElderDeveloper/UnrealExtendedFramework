// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameplayTagContainer.h"
#include "Messages/EFMessageCatalog.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlanTrialCatalogTest, "PlanTrial.Messages.Catalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPlanTrialCatalogTest::RunTest(const FString&)
{
	// The host has no C++ dependency on provider payloads. Check their actual UHT types,
	// including the optional Save resolver, after loading the complete plugin set.
	TArray<FString> Expected;
	if (!TestTrue(TEXT("Reviewed channel inventory"), FFileHelper::LoadFileToStringArray(Expected,
		*FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("PlanTrialChannels.txt"))) && !Expected.IsEmpty())) return false;

	TSet<FName> Seen;
	for (const FString& Row : Expected)
	{
		TArray<FString> Parts;
		if (!TestTrue(Row, Row.ParseIntoArrayWS(Parts) == 4 && Parts[0] == TEXT("channel"))) return false;
		const FName Key(*Parts[1]);
		TestFalse(Row, Seen.Contains(Key));
		Seen.Add(Key);
		TestTrue(Row, FGameplayTag::RequestGameplayTag(Key, false).IsValid());
		const auto* Contract = EFMessages::Find(Key);
		if (!TestNotNull(Row, Contract)) continue;
		TestEqual(Row, Contract->Owner, FName(*Parts[2]));
		TestEqual(Row, Contract->Version, 1);
		TestFalse(Row, Contract->bAllowDerived);
		TArray<FString> Options;
		Parts[3].ParseIntoArray(Options, TEXT(","));
		if (!TestTrue(Row, !Options.IsEmpty())) continue;
		TestEqual(Row, Contract->bAuthorityOnly, Options.Num() > 1 && Options[1] == TEXT("true"));
		const bool bSignal = Options[0] == TEXT("Signal");
		TestEqual(Row, Contract->Accepts(nullptr), bSignal);
		if (bSignal)
		{
			TestTrue(Row, !Contract->Resolve && Contract->AnalyticsFields.IsEmpty());
			continue;
		}
		const UScriptStruct* Type = Contract->Resolve ? Contract->Resolve() : nullptr;
		if (!TestNotNull(Row, Type)) continue;
		TestEqual(Row, Type->GetName(), Options[0].RightChop(1));
		TestTrue(Row, Contract->Accepts(Type));
		for (FName Field : Contract->AnalyticsFields)
			TestNotNull(Parts[1] + TEXT(".") + Field.ToString(), FindFProperty<FProperty>(Type, Field));
	}
	for (FName Key : EFMessages::Channels())
	{
		if (Key.ToString().StartsWith(TEXT("Extended.")))
			TestTrue(TEXT("Unexpected live channel ") + Key.ToString(), Seen.Contains(Key));
	}
	return true;
}

#endif
