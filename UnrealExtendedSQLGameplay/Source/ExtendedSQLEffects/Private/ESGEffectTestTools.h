// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGEffectAlarm.h"
#include "ESGSQLFixture.h"
#include "ESGWorld.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace ESG::Tests::Effects
{
	/** The alarm opens a scope, reads it and settles one page after the other. Let it work until Done. */
	inline bool Until(FSQLFixture& T, const TCHAR* What, TFunctionRef<bool()> Done)
	{
		const double End = FPlatformTime::Seconds() + 10;
		while (!Done() && FPlatformTime::Seconds() < End)
		{
			T.Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		T.Drain();
		return T.Test.TestTrue(What,Done());
	}
	/** Wait for a deadline of a new alarm. */
	inline bool DueAt(FSQLFixture& T, const TCHAR* What, const FESGEffectAlarm& Alarm, int64 Due)
	{
		const bool bDue = Until(T,What,[&] { return Alarm.NextDue() == Due; });
		if (!bDue) T.Test.AddError(FString::Printf(TEXT("The next deadline is %lld and not %lld"),Alarm.NextDue(),Due));
		return bDue;
	}

	/** A world in memory. Send returns the answer and checks the outcome. */
	struct FMemoryWorld
	{
		FAutomationTestBase& Test;
		TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
		int32 Requests = 0;
		FESGResult Last;
		/** Time inside the evaluator. */
		double Seconds = 0;
		/** Hand the rows over as a commit does, so that the next plan shares them. */
		bool bCommits = false;

		TSharedRef<FJsonObject> Send(const FString& Plan, int64 Now = 0, const FString& Refusal = {})
		{
			FESGRequest R;
			R.Scope = TEXT("memory");
			R.Issuer = TEXT("alice");
			R.Request = TEXT("r") + LexToString(++Requests);
			R.Now = Now;
			R.Input = Plan;
			const auto Input = Parse(Plan);
			const double Start = FPlatformTime::Seconds();
			Last = Evaluate(R,*Input,State);
			Seconds += FPlatformTime::Seconds() - Start;
			Test.TestEqual(Plan.Left(160),Last.Reason,Refusal);
			if (bCommits)
			{
				auto Next = Share(*State);
				for (const FString& Module : World::SortedKeys(*Next))
				{
					auto& Rows = Ensure(*Next,Module);
					for (const FString& Family : World::SortedKeys(Rows)) if (Obj(Rows,Family)) Ensure(Rows,Family);
				}
				State = Next;
			}
			return Parse(Last.Output);
		}
		double Amount(const TCHAR* Owner, const TCHAR* Attribute, int64 Now = 0)
		{
			return Num(*Send(FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"%s","attribute":"%s"})"),Owner,Attribute),Now),TEXT("amount"),MIN_int32);
		}
	};
}
#endif
