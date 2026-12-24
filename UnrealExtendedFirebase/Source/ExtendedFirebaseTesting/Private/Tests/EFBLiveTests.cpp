// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Misc/CommandLine.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Opt-in Live Firebase project smoke test harness (§16.3, D17).
 * Never runs by default; requires -FirebaseRunLiveTests and live Blaze project credentials in env vars.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBLiveSuiteGateTest,
	"UnrealExtendedFirebase.Live.SmokeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBLiveSuiteGateTest::RunTest(const FString&)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("FirebaseRunLiveTests")))
	{
		AddInfo(TEXT("Skipped UnrealExtendedFirebase.Live.SmokeGate (pass -FirebaseRunLiveTests with a dedicated Blaze test project, §16.3)."));
		return true;
	}

	const FString ProjectId = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_LIVE_TEST_PROJECT_ID"));
	const FString ApiKey = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_LIVE_TEST_API_KEY"));
	if (ProjectId.IsEmpty() || ApiKey.IsEmpty())
	{
		AddError(TEXT("-FirebaseRunLiveTests was passed without FIREBASE_LIVE_TEST_PROJECT_ID and FIREBASE_LIVE_TEST_API_KEY environment variables."));
		return false;
	}

	AddInfo(FString::Printf(TEXT("Live suite credentials detected for project '%s'."), *ProjectId));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
