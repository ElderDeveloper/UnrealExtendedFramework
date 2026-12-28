// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGWorld.h"
#include "Misc/AutomationTest.h"

#define ESG_ACTION_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, "UnrealExtendedSQLGameplay.DynamicActions." Name, \
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter) \
	bool Class::RunTest(const FString&)

namespace ESG::Dynamic::Tests
{
	/** Plans as text against a world in memory. */
	struct FPlay
	{
		FAutomationTestBase& Test;
		TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Events;
		FString Actor = TEXT("alice"), Reason;
		int64 Now = 0;
		int32 Step = 0;
		bool bGuest = false;

		explicit FPlay(FAutomationTestBase& InTest) : Test(InTest) {}

		/** Run one plan at a time. With a failure it must be refused for that reason and change nothing. */
		bool Do(const FString& Plan, int64 At = -1, const TCHAR* Failure = TEXT(""))
		{
			if (At >= 0) Now = At;
			FESGRequest Request;
			Request.Now = Now;
			Request.Issuer = Actor;
			Request.Scope = TEXT("test_world");
			Request.Request = TEXT("step_") + LexToString(++Step);
			const auto Body = Parse(Plan);
			if (bGuest) Request.Resolve = [Body](const FJsonObject&, const FJsonObject&) -> TSharedPtr<FJsonObject> { return Body; };
			const FString Before = *Failure ? Json(*State) : FString();
			const auto Reply = Evaluate(Request, *Body, State);
			Reason = Reply.Reason;
			Events = Reply.Events;
			Out = Parse(Reply.Output);
			const FString Label = FString::Printf(TEXT("%d. %s"), Step, *Plan.Left(400));
			if (Body->Values.IsEmpty()) Test.AddError(Label + TEXT(" is no JSON"));
			if (!*Failure) return Test.TestTrue(Label + TEXT(" refused: ") + Reply.Reason + TEXT(" ") + Reply.Where, Reply.bAccepted);
			Test.TestEqual(Label, Reply.bAccepted ? FString(TEXT("accepted")) : Reply.Reason, FString(Failure));
			Test.TestTrue(Label + TEXT(" changed the world"), Before == Json(*State));
			return !Reply.bAccepted;
		}
		bool Refused(const FString& Plan, const TCHAR* Failure, int64 At = -1) { return Do(Plan, At, Failure); }

		const FJsonObject* Rows(const TCHAR* Family) const
		{
			const auto* Module = Obj(*State, TEXT("dynamic_actions"));
			return Module ? Obj(*Module, Family) : nullptr;
		}
		const FJsonObject* Row(const TCHAR* Family, const FString& Key) const { return Rows(Family) ? Obj(*Rows(Family), Key) : nullptr; }
		int32 Count(const TCHAR* Family) const { return Rows(Family) ? Rows(Family)->Values.Num() : 0; }

		int64 Fact(const TCHAR* Key, const TCHAR* Owner = nullptr)
		{
			const FString Plan = Owner ? FString::Printf(TEXT(R"({"do":"rule_read","key":"%s","owner":"%s"})"), Key, Owner) : FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"), Key);
			Do(Plan);
			return Int(*Out, TEXT("value"));
		}
		void Is(const TCHAR* Key, int64 Expected, const TCHAR* Owner = nullptr) { Test.TestEqual(FString::Printf(TEXT("%s after step %d"), Key, Step), Fact(Key, Owner), Expected); }
		void Shows(const TCHAR* Field, const TCHAR* Expected) { Test.TestEqual(FString::Printf(TEXT("%s after step %d"), Field, Step), Str(*Out, Field), FString(Expected)); }
		void Shows(const TCHAR* Field, int64 Expected) { Test.TestEqual(FString::Printf(TEXT("%s after step %d"), Field, Step), Int(*Out, Field, MIN_int64), Expected); }

		/** The nth event of this name in the last plan. */
		const FJsonObject* Event(const TCHAR* Name, int32 Index = 0) const
		{
			for (const auto& V : Events) if (Str(*V->AsObject(), TEXT("event")) == Name && Index-- == 0) return V->AsObject().Get();
			return nullptr;
		}
		int32 Heard(const TCHAR* Name) const
		{
			int32 Found = 0;
			for (const auto& V : Events) Found += Str(*V->AsObject(), TEXT("event")) == Name;
			return Found;
		}
		void Restart() { State = Parse(Json(*State)); }
	};
}
#endif
