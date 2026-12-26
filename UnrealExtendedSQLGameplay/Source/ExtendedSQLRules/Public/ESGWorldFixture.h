// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "Misc/AutomationTest.h"

namespace ESG::World
{
	struct FFixture
	{
		FAutomationTestBase& Test;
		TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		int32 Step = 0;

		void Execute(const FString& Input, int64 At = 0, const FString& Actor = TEXT("alice"), const FString& Failure = {})
		{
			FESGRequest Request;
			Request.Now = At;
			Request.Issuer = Actor;
			Request.Scope = TEXT("test_world");
			Request.Request = TEXT("operation_") + LexToString(++Step);
			const FString Before = Json(*State);
			const FESGResult Outcome = Evaluate(Request, *Parse(Input), State);
			const FString Label = Request.Request + TEXT(" ") + Input;
			if (Failure.IsEmpty())
			{
				Test.TestTrue(Label + TEXT(" ") + Outcome.Reason, Outcome.bAccepted);
				Result = Parse(Outcome.Output);
			}
			else
			{
				Test.TestFalse(Label, Outcome.bAccepted);
				Test.TestEqual(Label, Outcome.Reason, Failure);
				Test.TestTrue(Label + TEXT(" unchanged"), Before == Json(*State) && Outcome.Events.IsEmpty());
			}
		}

		void Restart() { State = Parse(Json(*State)); }
	};
}
#endif
