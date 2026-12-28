// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
class FAutomationTestBase;

namespace ESG::Tests
{
	/** Plays a case that is written as a JSON file, so rules and content can be tested without C++. Every step runs in
	 * memory, in memory after a save round trip, as a preview, in a database that is closed and opened again after each
	 * step, and once more under the same request. All of them must agree. See Docs/Testing.md for the format.
	 * The files under Tests/Scenarios of this plugin and in the folder of -ESGScenarios=<path> run as the automation
	 * tests UnrealExtendedSQLGameplay.Played. */
	struct EXTENDEDSQLRULES_API FScenarioPlayer
	{
		explicit FScenarioPlayer(FAutomationTestBase& InTest) : Test(InTest) {}
		void Play(const FJsonObject& Scenario);
		/** One line per step: the answer, its events, a dump, or a problem. */
		TArray<FString> Lines;
		/** Everything that differed from the file or between the ways of playing it. */
		TArray<FString> Problems;
	private:
		FAutomationTestBase& Test;
		void Problem(const FString& Text) { Problems.Add(Text); Lines.Add(TEXT("PROBLEM ") + Text); }
	};
}
#endif
