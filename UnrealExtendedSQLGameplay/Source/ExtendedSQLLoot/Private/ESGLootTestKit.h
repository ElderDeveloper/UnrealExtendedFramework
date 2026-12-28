// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorldFixture.h"
#if WITH_DEV_AUTOMATION_TESTS

namespace ESGLootTests
{
	/** Plans as text, and the few answers that these tests look at. */
	struct FKit : ESG::World::FFixture
	{
		explicit FKit(FAutomationTestBase& InTest) : ESG::World::FFixture{InTest} {}

		/** What the last roll offered or paid, as "coin*2 ring*1". */
		FString Awards() const
		{
			FString Text;
			for (const auto& V : ESG::Arr(*Result,TEXT("options")))
			{
				if (!Text.IsEmpty()) Text += TEXT(" ");
				Text += ESG::Str(*V->AsObject(),TEXT("entry")) + TEXT("*") + LexToString(ESG::Int(*V->AsObject(),TEXT("count")));
			}
			return Text;
		}
		void Expect(const TCHAR* What, const FString& Wanted) { Test.TestEqual(What,Awards(),Wanted); }

		/** Ask without leaving a trace in the scope, at the time of the caller. */
		int64 Read(const FString& Question, const TCHAR* Field = TEXT("value"), int64 At = 0, const FString& Actor = TEXT("alice"))
		{
			const auto Before = State;
			Execute(Question,At,Actor);
			State = Before;
			return ESG::Int(*Result,Field,-1);
		}
		int64 Fact(const FString& Key, int64 At = 0, const FString& Actor = TEXT("alice"))
		{
			return Read(FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"),*Key),TEXT("value"),At,Actor);
		}
		int64 Items(const FString& Item, const FString& Bag = TEXT("bag"))
		{
			return Read(FString::Printf(TEXT(R"({"do":"item_count","from":"%s","item":"%s"})"),*Bag,*Item),TEXT("count"));
		}
		int64 Count(const FString& Field, const FString& Group, const FString& Scope = TEXT("alice"), int64 At = 0)
		{
			return Read(FString::Printf(TEXT(R"({"do":"loot_times","group":"%s","scope":"%s"})"),*Group,*Scope),*Field,At);
		}
		const FJsonObject* Row(const TCHAR* Family, const FString& Key) const
		{
			const auto* Module = ESG::Obj(*State,TEXT("loot"));
			const auto* All = Module ? ESG::Obj(*Module,Family) : nullptr;
			return All ? ESG::Obj(*All,Key) : nullptr;
		}
		int32 Rows(const TCHAR* Family) const
		{
			const auto* Module = ESG::Obj(*State,TEXT("loot"));
			const auto* All = Module ? ESG::Obj(*Module,Family) : nullptr;
			return All ? All->Values.Num() : 0;
		}
		/** The answer of a condition for one viewer, as a guest would get it. */
		FString Ask(const FString& Question, const FString& Actor, bool bGuest, int64 At = 0)
		{
			FESGContext C;
			C.Issuer = Actor;
			C.Scope = TEXT("test_world");
			C.Now = At;
			C.bResolvedIntent = bGuest;
			C.Root = ESG::Share(*State);
			FJsonObject When;
			When.SetField(TEXT("when"),ESG::Parse(FString::Printf(TEXT(R"({"v":%s})"),*Question))->TryGetField(TEXT("v")));
			return C.Run(TEXT("rule_evaluate"),When) ? ESG::Str(*C.Output,TEXT("answer")) : C.Error;
		}
	};
}
#endif
