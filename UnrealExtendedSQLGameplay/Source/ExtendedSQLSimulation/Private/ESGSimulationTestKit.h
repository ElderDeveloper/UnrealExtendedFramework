// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGWorldFixture.h"
#include "ESGSimulationUpkeep.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace ESG::Simulation::Kit
{
	/** With -ESGVerifyImages every plan runs twice on complete copies. Long loops then do a part of their rounds. */
	inline int32 Rounds(int32 Usual, int32 Verifying) { return FParse::Param(FCommandLine::Get(), TEXT("ESGVerifyImages")) ? Verifying : Usual; }

	/** A world in memory for plans that read like the case they check. */
	struct FTown : World::FFixture
	{
		explicit FTown(FAutomationTestBase& InTest) : World::FFixture{InTest} {}

		void Do(const FString& Plan, int64 At = 0) { Execute(Plan, At); }
		/** Without the comparisons of Do, for loops with thousands of plans. */
		void Repeat(const FString& Plan, int64 At)
		{
			FESGRequest R;
			R.Scope = TEXT("test_world"); R.Issuer = TEXT("alice"); R.Request = TEXT("repeat_") + LexToString(++Step); R.Now = At;
			const auto Reply = Evaluate(R, *Parse(Plan), State);
			if (!Reply.bAccepted) Test.AddError(Plan.Left(200) + TEXT(" ") + Reply.Reason);
		}
		/** Whether a plan is accepted, for loops in which either answer is fine. */
		bool Try(const FString& Plan, int64 At = 0)
		{
			FESGRequest R;
			R.Scope = TEXT("test_world"); R.Issuer = TEXT("alice"); R.Request = TEXT("try_") + LexToString(++Step); R.Now = At;
			return Evaluate(R, *Parse(Plan), State).bAccepted;
		}
		void Refuse(const TCHAR* Reason, const FString& Plan, int64 At = 0, const FString& Actor = TEXT("alice")) { Execute(Plan, At, Actor, Reason); }
		/** Settle everything that is due. Returns the number of pages. */
		int32 Settle(int64 At, int32 Limit = 32)
		{
			int32 Pages = 0;
			do
			{
				Execute(FString::Printf(TEXT(R"({"do":"simulation_tick","limit":%d})"), Limit), At);
				// The alarm looks at every commit in the same way.
				Test.TestEqual(TEXT("The alarm knows the next due tick"), NextOfCommitted(*State, At), NextByLooking(*State));
				++Pages;
			}
			while (Bool(*Result, TEXT("more")) && Pages < 400);
			Test.TestTrue(TEXT("Everything due is settled"), Pages < 400);
			return Pages;
		}
		const FJsonObject* Family(const TCHAR* Name) const
		{
			const FJsonObject* Own = Obj(*State, TEXT("simulation"));
			return Own ? Obj(*Own, Name) : nullptr;
		}
		int32 Count(const TCHAR* Name) const { const FJsonObject* Rows = Family(Name); return Rows ? Rows->Values.Num() : 0; }
		/** A live record, or the ended one. */
		const FJsonObject& Row(const TCHAR* Name, const FString& Key) const
		{
			static const FJsonObject None;
			const FJsonObject *Live = Family(Name), *Past = Family(TEXT("ended"));
			if (Live && Obj(*Live, Key)) return *Obj(*Live, Key);
			const FString Ended = FString(Name) + TEXT("|") + Key;
			return Past && Obj(*Past, Ended) ? *Obj(*Past, Ended) : None;
		}
		FString Text(const TCHAR* Name, const FString& Key, const TCHAR* Field) const { return Str(Row(Name, Key), Field); }
		int64 Number(const TCHAR* Name, const FString& Key, const TCHAR* Field, int64 Missing = -1) const { return Int(Row(Name, Key), Field, Missing); }
		int64 Fact(const TCHAR* Key, const TCHAR* Owner = TEXT("alice")) const
		{
			const FJsonObject* Rules = Obj(*State, TEXT("rules"));
			const FJsonObject* Facts = Rules ? Obj(*Rules, TEXT("facts")) : nullptr;
			const FJsonObject* Own = Facts ? Obj(*Facts, Owner) : nullptr;
			return Own ? Int(*Own, Key) : 0;
		}
		/** Events of one name in the log. */
		int32 Events(const TCHAR* Name) const
		{
			int32 Found = 0;
			const FJsonObject* Rules = Obj(*State, TEXT("rules"));
			const FJsonObject* Log = Rules ? Obj(*Rules, TEXT("history")) : nullptr;
			if (Log) for (const auto& Pair : Log->Values) Found += Str(*Pair.Value->AsObject(), TEXT("event")) == Name;
			return Found;
		}
		void Is(const TCHAR* What, const FString& Has, const TCHAR* Wanted) { Test.TestEqual(What, Has, FString(Wanted)); }
		void Is(const TCHAR* What, int64 Has, int64 Wanted) { Test.TestEqual(What, Has, Wanted); }
	};

	/** Every event of this feature has a name of its own, so whoever counts them never counts one twice. */
	inline void CheckNamesOfEvents(FAutomationTestBase& Test, const FJsonObject& State)
	{
		TMap<FString,FString> Seen;
		for (const auto& Pair : Obj(*Obj(State, TEXT("rules")), TEXT("history"))->Values)
		{
			const FJsonObject& Event = *Pair.Value->AsObject();
			const FString Name = Str(Event, TEXT("event")), Whole = Name + TEXT(" ") + Str(Event, TEXT("occurrence"));
			if (FESGContext::EventOwner(Name) != TEXT("simulation")) continue;
			if (Str(Event, TEXT("occurrence")).IsEmpty() || !Int(Event, TEXT("payload"))) Test.AddError(TEXT("An event without a name: ") + Json(Event));
			else if (const FString* Other = Seen.Find(Whole)) Test.AddError(TEXT("Two events with one name: ") + *Other + TEXT(" ") + Json(Event));
			else Seen.Add(Whole, Json(Event));
		}
		Test.TestTrue(TEXT("There were events"), Seen.Num() > 0);
	}

	/** The middle and the slow end of many measurements, in milliseconds. A busy machine cannot spoil the middle. */
	inline FString Pace(TArray<double> Seconds)
	{
		Seconds.Sort();
		auto At = [&](double Share) { return Seconds.Num() ? Seconds[FMath::Min(Seconds.Num() - 1, int32(Seconds.Num() * Share))] * 1000. : 0.; };
		return FString::Printf(TEXT("p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f"), At(.5), At(.95), At(.99));
	}

	/** Rows as an earlier release has written them. Each entry is module, family, entity and body. */
	struct FOldRow { const TCHAR* Family; const TCHAR* Entity; const TCHAR* Body; };
	inline bool WriteOld(FAutomationTestBase& Test, ESG::Tests::FSQLFixture& SQL, const TCHAR* Header, const TArray<FOldRow>& Rows, int64 Clock = 0)
	{
		FESQLCommand Seed;
		auto Add = [&](const TCHAR* Sql) -> FESQLStatement& { auto& S = Seed.Statements.AddDefaulted_GetRef(); S.Sql = Sql; return S; };
		Add(TEXT("INSERT INTO rule_scope(scope,revision,clock_ms) VALUES('test_world',1,:clock)")).Parameters.Add(TEXT("clock"), FESQLValue::Integer(Clock));
		Add(TEXT("INSERT INTO rule_state(scope,module,version,body) VALUES('test_world','simulation',2,:body)")).Parameters.Add(TEXT("body"), FESQLValue::Text(Json(*Parse(Header))));
		for (const FOldRow& Row : Rows)
		{
			auto& S = Add(TEXT("INSERT INTO rule_record(scope,module,family,entity,body) VALUES('test_world','simulation',:family,:entity,:body)"));
			S.Parameters.Add(TEXT("family"), FESQLValue::Text(Row.Family));
			S.Parameters.Add(TEXT("entity"), FESQLValue::Text(Row.Entity));
			S.Parameters.Add(TEXT("body"), FESQLValue::Text(Json(*Parse(FString(TEXT("{\"v\":")) + Row.Body + TEXT("}")))));
		}
		auto Done = MakeShared<bool>(false);
		SQL.Db->Write(MoveTemp(Seed), [Done](FESQLResult Reply) { *Done = Reply.IsSuccess(); });
		SQL.Drain();
		return Test.TestTrue(TEXT("Rows of an earlier release"), *Done);
	}

	/** Thousands of rows of an earlier release, in commits that the limits of a session allow. */
	struct FOldRows
	{
		TArray<TSharedPtr<FJsonValue>> List;
		void Add(const TCHAR* Family, const FString& Entity, const FString& Body)
		{
			List.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueString>(Family), MakeShared<FJsonValueString>(Entity),
				MakeShared<FJsonValueString>(Json(*Parse(TEXT("{\"v\":") + Body + TEXT("}"))))}));
		}
		bool Write(FAutomationTestBase& Test, ESG::Tests::FSQLFixture& SQL) const
		{
			for (int32 First = 0; First < List.Num(); First += 100)
			{
				FJsonObject Page;
				Page.SetArrayField(TEXT("rows"), TArray<TSharedPtr<FJsonValue>>(List.GetData() + First, FMath::Min(100, List.Num() - First)));
				FESQLCommand Command;
				auto& S = Command.Statements.AddDefaulted_GetRef();
				S.Sql = TEXT("INSERT INTO rule_record(scope,module,family,entity,body) SELECT 'test_world','simulation',json_extract(value,'$[0]'),json_extract(value,'$[1]'),json_extract(value,'$[2]') FROM json_each(:page,'$.rows')");
				S.Parameters.Add(TEXT("page"), FESQLValue::Text(Json(Page)));
				auto Done = MakeShared<FString>(TEXT("no answer"));
				SQL.Db->Write(MoveTemp(Command), [Done](FESQLResult Reply) { *Done = Reply.IsSuccess() ? FString() : Reply.Message; });
				SQL.Drain();
				if (!Test.TestEqual(TEXT("Old rows are written"), *Done, FString())) return false;
			}
			return true;
		}
	};
}
#endif
