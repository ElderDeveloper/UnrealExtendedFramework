// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && EXTENDED_DEBUG_ENABLED

#include "EDbgScenario.h"
#include "EDbgSettings.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgScenarioTest, "UnrealExtendedDebug.Scenario",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgScenarioTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("Scenario checks require Extended Debug enabled"), UEDbgSettings::Get()->bEnabled))
	{
		return false;
	}
	FEDbgScenarioPolicy Policy;
	Policy.Map = TEXT("L_DepotTest");
	Policy.Profile = TEXT("DepotTemporary");
	Policy.Actions = { TEXT("ResetDepot"), TEXT("Interact") };
	Policy.Observations.Add(TEXT("Door.Open"), EEDbgObservationType::Boolean);
	Policy.Observations.Add(TEXT("KeyCount"), EEDbgObservationType::Int32);

	FString Json;
	FString Error;
	if (!TestTrue(TEXT("Load the depot fixture"), EFTest::LoadPluginFixture(TEXT("UnrealExtendedDebug"), TEXT("Tests/Fixtures/DepotDoor.json"), Json))
		|| !TestTrue(TEXT("Validate the depot scenario"), EDbgScenario::Validate(Json, Policy, Error)))
	{
		if (!Error.IsEmpty())
		{
			AddError(Error);
		}
		return false;
	}
	auto Reject = [this, &Policy, &Error](const TCHAR* Label, const FString& Input)
	{
		Error.Reset();
		TestFalse(Label, EDbgScenario::Validate(Input, Policy, Error));
		TestFalse(TEXT("Rejection includes a diagnostic"), Error.IsEmpty());
	};

	Reject(TEXT("Invalid JSON"), TEXT("{"));
	Reject(TEXT("Excessive nesting"), FString::ChrN(500, TEXT('[')) + FString::ChrN(500, TEXT(']')));
	Reject(TEXT("Oversize input"), Json + FString::ChrN(16384, TEXT(' ')));
	Reject(TEXT("Unknown version"), Json.Replace(TEXT("\"version\": 1"), TEXT("\"version\": 2")));
	Reject(TEXT("Keys are case-sensitive"), Json.Replace(TEXT("version"), TEXT("Version"), ESearchCase::CaseSensitive));
	Reject(TEXT("Duplicate member"), Json.Replace(TEXT("\"version\": 1"), TEXT("\"version\": 2, \"version\": 1")));
	Reject(TEXT("Unknown field"), Json.Replace(TEXT("\"seed\""), TEXT("\"command\"")));
	Reject(TEXT("Invalid seed"), Json.Replace(TEXT("42"), TEXT("2147483648")));
	Reject(TEXT("Excessive repeats"), Json.Replace(TEXT("\"repeats\": 3"), TEXT("\"repeats\": 11")));
	Reject(TEXT("File path as id"), Json.Replace(TEXT("DepotDoor"), TEXT("../DepotDoor")));
	Reject(TEXT("Unapproved map"), Json.Replace(TEXT("L_DepotTest"), TEXT("L_Main")));
	Reject(TEXT("Unapproved profile"), Json.Replace(TEXT("DepotTemporary"), TEXT("RealSave")));
	Reject(TEXT("Unknown action"), Json.Replace(TEXT("Interact"), TEXT("Other")));
	Reject(TEXT("Action case matters"), Json.Replace(TEXT("Interact"), TEXT("interact"), ESearchCase::CaseSensitive));
	Reject(TEXT("No command arguments"), Json.Replace(TEXT("\"Interact\""), TEXT("\"Interact\", \"args\": []")));
	Reject(TEXT("Zero timeout"), Json.Replace(TEXT("2000"), TEXT("0")));
	Reject(TEXT("Excessive timeout"), Json.Replace(TEXT("2000"), TEXT("30001")));
	Reject(TEXT("Unknown observation"), Json.Replace(TEXT("KeyCount"), TEXT("Inventory")));
	Reject(TEXT("Observation case matters"), Json.Replace(TEXT("Door.Open"), TEXT("door.open"), ESearchCase::CaseSensitive));
	Reject(TEXT("Boolean is not a string"), Json.Replace(TEXT("true"), TEXT("\"true\"")));
	Reject(TEXT("Integer is not fractional"), Json.Replace(TEXT("\"KeyCount\": 1"), TEXT("\"KeyCount\": 1.5")));

	Policy.Actions.Add(TEXT("analyticsconsent"));
	Reject(TEXT("Even allowlisted built-ins are reserved"), Json.Replace(TEXT("Interact"), TEXT("analyticsconsent")));
	TestTrue(TEXT("The second invalid step is identified"), Error.StartsWith(TEXT("Step 2.")));
	{
		TGuardValue<bool> Disabled(GetMutableDefault<UEDbgSettings>()->bEnabled, false);
		Reject(TEXT("Disabled configuration"), Json);
	}
	TestTrue(TEXT("Seed is optional"), EDbgScenario::Validate(Json.Replace(TEXT("\"seed\": 42,"), TEXT("")), Policy, Error));
	TestTrue(TEXT("Success clears the previous diagnostic"), Error.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && EXTENDED_DEBUG_ENABLED
