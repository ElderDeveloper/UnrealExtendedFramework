// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGQuestPolicies.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestScaleTest, "UnrealExtendedSQLGameplay.Quests.FiveHundredRuns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestScaleTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	for (int32 Page = 0; Page < 5; ++Page)
	{
		FString Batch = TEXT("{\"do\":[");
		for (int32 I = 0; I < 100; ++I)
		{
			if (I) Batch += TEXT(",");
			const int32 N = Page * 100 + I;
			Batch += FString::Printf(TEXT(R"({"do":"quest_start","run":"run_%d","quest_id":"order_%d","after":%d,
				"steps":[{"quest_step_id":"wait","event":"finish"}]})"), N, N, Page * 100);
		}
		Batch += TEXT("]}");
		if (!DB.Send(*FString::Printf(TEXT("group_%d"), Page), *Batch).bAccepted) return false;
	}
	if (!DB.Reopen()) return false;
	const auto Snapshot = Parse(DB.Send(TEXT("view"), TEXT(R"({"do":"quest_journal"})")).Output);
	const auto& Runs = Ensure(*Snapshot, TEXT("journal"));
	TestEqual(TEXT("Five hundred entries reopened"), Runs.Values.Num(), 500);
	for (const auto& Pair : Runs.Values)
		if (!TestEqual(TEXT("Still active"), Str(*Pair.Value->AsObject(), TEXT("status")), FString(TEXT("active")))) return false;
	DB.Send(TEXT("deliver"), TEXT(R"({"do":"rule_emit","event":"finish"})"));
	// The last group of one hundred starts shares the same committed cursor.
	const TCHAR* Last = TEXT(R"({"do":"quest_advance","run":"run_499","limit":8})");
	for (int32 Through = 408; Through <= 496; Through += 8)
	{
		const auto Page = DB.Send(*(TEXT("drain_") + LexToString(Through)), Last);
		const auto View = Parse(Page.Output);
		if (!TestTrue(TEXT("Admission records advance the cursor without finishing"),
			Int(*View, TEXT("cursor")) == Through && Str(*View, TEXT("status")) == TEXT("active") && Page.Events.IsEmpty())) return false;
	}
	const auto Closed = DB.Send(TEXT("last"), Last);
	TestEqual(TEXT("Delivery follows the last admission"), Int(*Parse(Closed.Output), TEXT("cursor")), int64(501));
	TestEqual(TEXT("Can advance after reopening"), Str(*Parse(Closed.Output), TEXT("status")), FString(TEXT("done")));
	if (!DB.Reopen()) return false;
	const auto Replayed = DB.Send(TEXT("last"), Last);
	TestTrue(TEXT("Result survives second reopen"), Replayed.bReplay && Replayed.Output == Closed.Output &&
		Replayed.Revision == Closed.Revision && Replayed.Events.IsEmpty());
	const auto First = DB.Send(TEXT("first"), TEXT(R"({"do":"quest_status","run":"run_0"})"));
	TestEqual(TEXT("Oldest reader still waiting"), Str(*Parse(First.Output), TEXT("value")), FString(TEXT("active")));
	return true;
}

namespace ESG::Tests::QuestSweep
{
	struct FTrace
	{
		FString Scope, Recipient;
		int32 Count = 0, End = 0;
		FString History, Later, Prefix;
		FESGResult Preview, Settled, Payment;

		FTrace(int32 Trial, const FString& Who, int32 Units, int32 Last, const FJsonObject& Rows, const FJsonObject& Definition)
			: Scope(TEXT("sample_") + LexToString(Trial)), Recipient(Who), Count(Units), End(Last)
		{
			TArray<FString> Early, Late, Before;
			// Preserve the generated order. Commit one group at the inclusive deadline,
			// then its three late rows. Timing within each group is immaterial here.
			for (int32 I = 1; I <= 15; ++I)
			{
				auto Event = Clone(*Obj(Rows, LexToString(I)));
				Event->RemoveField(TEXT("at"));
				Event->RemoveField(TEXT("seq"));
				Event->SetStringField(TEXT("do"), TEXT("rule_emit"));
				(I <= 12 ? Early : Late).Add(Json(*Event));
			}
			for (const int32 Size : {1, 3, 8})
			{
				auto Start = Clone(Definition);
				const FString Job = TEXT("job_") + LexToString(Size);
				Start->SetStringField(TEXT("run"), Job);
				Start->SetStringField(TEXT("quest_id"), Job);
				Late.Add(Json(*Start));
				// Leave one decisive read per run. A timeout requires seeing row 13.
				const int32 LastRead = Recipient.IsEmpty() ? 13 : End;
				for (int32 Through = Size; Through < LastRead; Through += Size)
					Before.Add(FString::Printf(TEXT(R"({"do":"quest_advance","run":"%s","limit":%d})"), *Job, Size));
			}
			auto Batch = [](const TArray<FString>& Steps)
			{
				return TEXT("{\"do\":[") + FString::Join(Steps, TEXT(",")) + TEXT("]}");
			};
			History = Batch(Early);
			Later = Batch(Late);
			Prefix = Batch(Before);
		}
	};

	// Each lane owns a different scope. Callbacks capture result storage by value,
	// never a stack frame that could be destroyed during a timeout or session close.
	enum class EPass : uint8 { Standard, BeforeCut, AfterCut };
	static bool Sweep(FSQLFixture& DB, TArray<FTrace>& Cases, EPass Pass = EPass::Standard)
	{
		const TCHAR* Last = TEXT(R"({"do":[
			{"do":"quest_advance","run":"job_1","limit":1},
			{"do":"quest_advance","run":"job_3","limit":3},
			{"do":"quest_advance","run":"job_8","limit":8}]})");
		const TCHAR* Claim = TEXT(R"({"do":[
			{"do":"quest_claim","run":"job_1","reward_id":"badge"},
			{"do":"quest_claim","run":"job_3","reward_id":"badge"},
			{"do":"quest_claim","run":"job_8","reward_id":"badge"}]})");
		enum class EPhase : uint8 { History, Start, Prefix, Preview, Settle, Collect, RetrySettle, RetryCollect };
		for (auto Phase : {EPhase::History, EPhase::Start, EPhase::Prefix, EPhase::Preview,
			EPhase::Settle, EPhase::Collect, EPhase::RetrySettle, EPhase::RetryCollect})
		{
			const bool bPayout = Phase == EPhase::Collect || Phase == EPhase::RetryCollect;
			const bool bRetry = Phase == EPhase::RetrySettle || Phase == EPhase::RetryCollect;
			if ((Pass == EPass::BeforeCut && bRetry) || (Pass == EPass::AfterCut && !bRetry)) continue;
			if (Pass == EPass::Standard && (Phase == EPhase::Settle || Phase == EPhase::RetrySettle) && !DB.Reopen()) return false;
			TArray<TSharedRef<FESGResult>> Replies;
			for (const auto& Trial : Cases)
			{
				FESGRequest R;
				R.Scope = Trial.Scope;
				R.Issuer = bPayout && !Trial.Recipient.IsEmpty() ? Trial.Recipient : FString(TEXT("alice"));
				R.Now = 20;
				R.bPreview = Phase == EPhase::Preview;
				switch (Phase)
				{
				case EPhase::History: R.Request = TEXT("history"); R.Input = Trial.History; R.Now = 12; break;
				case EPhase::Start: R.Request = TEXT("start"); R.Input = Trial.Later; R.Now = 15; break;
				case EPhase::Prefix: R.Request = TEXT("prefix"); R.Input = Trial.Prefix; break;
				default:
					R.Request = bPayout ? TEXT("collect") : TEXT("settle");
					R.Input = bPayout ? Claim : Last;
				}
				auto Slot = MakeShared<FESGResult>();
				Replies.Add(Slot);
				Submit(DB.Db.ToSharedRef(), MoveTemp(R), [Slot](FESGResult Reply){ *Slot = MoveTemp(Reply); });
			}
			DB.Drain();
			for (int32 I = 0; I < Cases.Num(); ++I)
			{
				auto& Trial = Cases[I];
				const auto& Reply = *Replies[I];
				const bool bWon = !Trial.Recipient.IsEmpty();
				const bool bRefused = bPayout && !bWon;
				const FString Label = Trial.Scope + TEXT(" phase ") + LexToString(int32(Phase)) + TEXT(" ") + Reply.Reason;
				if (!DB.Test.TestTrue(Label, Reply.bTerminal == (Phase != EPhase::Preview) && Reply.bReplay == bRetry &&
					Reply.bAccepted == !bRefused && (!bRefused || Reply.Reason == TEXT("claim_unavailable")))) return false;
				if (bRetry)
				{
					const auto& Original = bPayout ? Trial.Payment : Trial.Settled;
					if (!DB.Test.TestTrue(Label + TEXT(" receipt"), Original.Revision == Reply.Revision && Original.Output == Reply.Output &&
						Original.Reason == Reply.Reason && Original.Step == Reply.Step && Reply.Events.IsEmpty())) return false;
				}
				else if (Phase == EPhase::Preview)
				{
					if (!DB.Test.TestTrue(Label + TEXT(" rollback"), Reply.Events.IsEmpty())) return false;
					Trial.Preview = Reply;
				}
				else if (Phase == EPhase::Settle)
				{
					if (!DB.Test.TestTrue(Label + TEXT(" decision"), Trial.Preview.Revision == Reply.Revision &&
						Trial.Preview.Output == Reply.Output && Reply.Events.Num() == 6 && Reply.Revision == 4)) return false;
					int32 Index = 0;
					for (const int32 Size : {1, 3, 8})
					{
						const FString Run = TEXT("job_") + LexToString(Size);
						for (const TCHAR* Kind : {bWon ? TEXT("quest_step_done") : TEXT("quest_step_skipped"),
							bWon ? TEXT("quest_done") : TEXT("quest_failed")})
						{
							const auto& Event = *Reply.Events[Index++]->AsObject();
							if (!DB.Test.TestTrue(Label + TEXT(" ") + Run + TEXT(" event ") + Kind,
								Str(Event, TEXT("event")) == Kind && Str(Event, TEXT("run")) == Run &&
								Str(Event, TEXT("actor")) == Trial.Recipient && Int(Event, TEXT("decisive_seq")) == Trial.End)) return false;
						}
					}
					Trial.Settled = Reply;
				}
				else if (Phase == EPhase::Collect)
				{
					if (!DB.Test.TestTrue(Label + TEXT(" payment events"), Reply.Events.Num() == (bWon ? 9 : 0))) return false;
					Trial.Payment = Reply;
				}
			}
		}

		// Check all three persisted outcomes independently of the last action's
		// response. A duplicated grant to any recipient would change these totals.
		TArray<TSharedRef<FESQLResult>> Results;
		for (const auto& Trial : Cases)
		{
			FESQLStatement Read;
			Read.Sql = TEXT("SELECT entity,body,")
				TEXT("(SELECT count(*) FROM rule_fact WHERE scope=:scope),")
				TEXT("(SELECT coalesce(sum(amount),0) FROM rule_fact WHERE scope=:scope AND owner=:actor AND fact='badges'),")
				TEXT("(SELECT count(*) FROM rule_receipt WHERE scope=:scope) ")
				TEXT("FROM rule_record WHERE scope=:scope AND module='quests' AND family='runs' ORDER BY entity");
			Read.Parameters.Add(TEXT("scope"), FESQLValue::Text(Trial.Scope));
			Read.Parameters.Add(TEXT("actor"), FESQLValue::Text(Trial.Recipient));
			auto Slot = MakeShared<FESQLResult>();
			Results.Add(Slot);
			DB.Db->Read(MoveTemp(Read), [Slot](FESQLResult Reply){ *Slot = MoveTemp(Reply); });
		}
		DB.Drain();
		for (int32 I = 0; I < Cases.Num(); ++I)
		{
			const auto& Trial = Cases[I];
			const auto& Result = *Results[I];
			if (!DB.Test.TestTrue(Trial.Scope + TEXT(" records ") + Result.Message, Result.IsSuccess() && Result.Rows.Num() == 3)) return false;
			const bool bWon = !Trial.Recipient.IsEmpty();
			int32 RowIndex = 0;
			for (const int32 Size : {1, 3, 8})
			{
				const auto& Row = Result.Rows[RowIndex++];
				const auto Body = Parse(Row[1].TextValue);
				auto& Run = Ensure(*Body, TEXT("v"));
				const auto& Ore = Ensure(Ensure(Run, TEXT("progress")), TEXT("ore"));
				const auto* Claims = Obj(Run, TEXT("claims"));
				const auto* Badge = Claims ? Obj(*Claims, TEXT("badge")) : nullptr;
				const auto* People = Badge ? Obj(*Badge, TEXT("recipients")) : nullptr;
				if (!DB.Test.TestTrue(Trial.Scope + TEXT(" final ") + Row[0].TextValue,
					Row[0].TextValue == TEXT("job_") + LexToString(Size) && Int(Run, TEXT("cursor")) == Trial.End &&
					Str(Run, TEXT("status")) == (bWon ? TEXT("done") : TEXT("failed")) && Int(Ore, TEXT("count")) == Trial.Count &&
					(bWon ? People && People->Values.Num() == 1 && Str(*People, Trial.Recipient) == TEXT("collect") : !Badge) &&
					Row[2].IntegerValue == int64(bWon) && Row[3].IntegerValue == (bWon ? 3 : 0) && Row[4].IntegerValue == 5)) return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestModelTest, "UnrealExtendedSQLGameplay.Quests.ThousandHistories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestModelTest::RunTest(const FString&)
{
	using namespace ESG;
	TUniquePtr<Tests::FSQLFixture> Database;
	TArray<Tests::QuestSweep::FTrace> Lanes;
	// The optional process test runs only in a disposable host prepared by ESGQuestCut.py.
	// A new process computes fresh reference replies before retrying the interrupted file.
	FString Cut;
	FParse::Value(FCommandLine::Get(), TEXT("ESGQuestCut="), Cut);
	const bool bWriter = Cut == TEXT("write");
	const bool bReader = Cut == TEXT("read");
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ESGQuestCut"));
	TUniquePtr<Tests::FSQLFixture> Recovered;
	if (!Cut.IsEmpty())
	{
		FString Marker;
		if (!TestTrue(TEXT("Isolated quest crash host"), (bWriter || bReader) &&
			FFileHelper::LoadFileToString(Marker, *(Root / TEXT("arm"))) && Marker == Cut &&
			IFileManager::Get().FileExists(*(Root / TEXT("world.db"))) == bReader)) return false;
		if (bReader)
		{
			Recovered = MakeUnique<Tests::FSQLFixture>(*this);
			Recovered->bKeepFiles = true;
			Recovered->Profile.Path = Root / TEXT("world.db");
			Recovered->Profile.InitialSchema.Reset();
			Recovered->Profile.OpenMode = EESQLOpenMode::OpenExisting;
			if (!Recovered->Open()) return false;
		}
	}
	if (!Cut.IsEmpty() || FParse::Param(FCommandLine::Get(), TEXT("ESGQuestSweep")))
	{
		Database = MakeUnique<Tests::FSQLFixture>(*this);
		if (bWriter)
		{
			Database->bKeepFiles = true;
			Database->Profile.Path = Root / TEXT("world.db");
		}
		if (!Database->Open()) return false;
	}
	FRandomStream Random(201188);
	FESGRequest R;
	R.Issuer = TEXT("alice");
	R.Request = TEXT("test");
	R.Scope = TEXT("model");
	const auto Start = Parse(TEXT(R"({"do":"quest_start","run":"job","quest_id":"job","after":0,"deadline":12,
		"steps":[{"quest_step_id":"ore","event":"ore","counts":"amounts","filter":{"intact":true},
		"target":7,"per_actor":4,"contributors":"members_at_event","rewards":[{"reward_id":"badge",
		"allocation":"credited","actions":[{"do":"rule_change","key":"badges","amount":1}]}]}]})"));
	const auto Read = Parse(TEXT(R"({"do":"quest_advance","run":"job"})"));
	const auto Fault = Parse(TEXT(R"({"do":[{"do":"quest_advance","run":"job","limit":2},{"do":"rule_change","key":"empty","amount":-1}]})"));
	for (int32 Trial = 0; Trial < 1000; ++Trial)
	{
		auto State = MakeShared<FJsonObject>();
		auto& Rules = Ensure(*State, TEXT("rules"));
		auto& History = Ensure(Rules, TEXT("history"));
		Rules.SetNumberField(TEXT("seq"), 15);
		int32 Counts[2] = {0, 0};
		FString Recipient;
		int32 End = 12;
		for (int32 I = 1; I <= 15; ++I)
		{
			const int32 Which = Random.RandRange(0, 1);
			const FString Actor = Which ? TEXT("bob") : TEXT("alice");
			const bool bMember = Random.RandRange(0, 3) != 0;
			const int32 Intact = Random.RandRange(0, 4);
			const int32 N = Random.RandRange(1, 3);
			const bool bOre = Random.RandRange(0, 4) != 0;
			auto& E = Ensure(History, LexToString(I));
			E.SetNumberField(TEXT("seq"), I);
			E.SetNumberField(TEXT("at"), I);
			E.SetStringField(TEXT("event"), bOre ? TEXT("ore") : TEXT("wood"));
			E.SetStringField(TEXT("actor"), Actor);
			E.SetBoolField(TEXT("member"), bMember);
			if (Intact) E.SetBoolField(TEXT("intact"), Intact > 1);
			E.SetNumberField(TEXT("amount"), N);
			// Independent one-record model, with no page or graph state.
			if (I > 12 || !Recipient.IsEmpty() || !bOre || Intact <= 1 || !bMember) continue;
			Counts[Which] = FMath::Min(4, Counts[Which] + N);
			if (Counts[0] + Counts[1] >= 7)
			{
				Recipient = Actor;
				End = I;
			}
		}
		if (Database)
		{
			Lanes.Emplace(Trial, Recipient, FMath::Min(7, Counts[0] + Counts[1]), End, History, *Start);
			if (Lanes.Num() == 32 || Trial == 999)
			{
				using Tests::QuestSweep::EPass;
				if (!Tests::QuestSweep::Sweep(*Database, Lanes, bWriter ? EPass::BeforeCut : EPass::Standard)) return false;
				if (Recovered && !Tests::QuestSweep::Sweep(*Recovered, Lanes, EPass::AfterCut)) return false;
				Lanes.Reset();
			}
		}
		for (const int32 Size : {1, 3, 8})
		{
			auto Attempt = State;
			R.Issuer = TEXT("alice");
			R.Now = 20;
			if (!Evaluate(R, *Start, Attempt).bAccepted) return false;
			Read->SetNumberField(TEXT("limit"), Size);
			for (int32 Page = 0; Page < 16; ++Page)
			{
				if (Page == 0 || Page == Trial % 3)
				{
					const auto Prior = Attempt;
					if (!TestTrue(TEXT("Rollback"), !Evaluate(R, *Fault, Attempt).bAccepted && &Prior.Get() == &Attempt.Get())) return false;
					// Simulated interruption between evaluation and publication.
					// Discard a successful candidate, restore the preceding image and retry.
					auto Unpublished = Attempt;
					if (!Evaluate(R, *Read, Unpublished).bAccepted) return false;
					Attempt = Parse(Json(*Attempt));
					auto Retry = Attempt;
					if (!Evaluate(R, *Read, Retry).bAccepted || Json(*Retry) != Json(*Unpublished))
					{
						AddError(FString::Printf(TEXT("Interrupted page diverged in history %d, page size %d"), Trial, Size));
						return false;
					}
				}
				if (!Evaluate(R, *Read, Attempt).bAccepted) return false;
				const auto& Run = *Quests::FindRun(*Attempt, TEXT("job"));
				if (Str(Run, TEXT("status")) == TEXT("active")) continue;
				const auto& P = *Quests::ProgressOf(Run, TEXT("ore"));
				const auto* Claims = Obj(Run, TEXT("claims"));
				const auto* Badge = Claims ? Obj(*Claims, TEXT("badge")) : nullptr;
				const auto* People = Badge ? Obj(*Badge, TEXT("recipients")) : nullptr;
				if (Int(Run, TEXT("cursor")) != End || Int(P, TEXT("count")) != FMath::Min(7, Counts[0] + Counts[1]) ||
					Str(Run, TEXT("status")) != (Recipient.IsEmpty() ? TEXT("failed") : TEXT("done")) ||
					(People ? People->Values.Num() : 0) != int32(!Recipient.IsEmpty()) || (!Recipient.IsEmpty() && !People->HasField(Recipient)))
				{
					AddError(FString::Printf(TEXT("Evidence disagrees with independent history %d"), Trial));
					return false;
				}
				break;
			}
			if (!TestTrue(TEXT("Reader reached a decision"), Str(*Quests::FindRun(*Attempt, TEXT("job")), TEXT("status")) != TEXT("active"))) return false;
			if (Recipient.IsEmpty()) continue;
			R.Issuer = Recipient;
			const auto Payment = Parse(TEXT(R"({"do":"quest_claim","run":"job","reward_id":"badge"})"));
			const auto Collected = Evaluate(R, *Payment, Attempt);
			if (!Collected.bAccepted || Str(Ensure(*Parse(Collected.Output), TEXT("receipts")), TEXT("badge")) != R.Request)
			{
				AddError(FString::Printf(TEXT("Missing receipt for trial %d, page %d"), Trial, Size));
				return false;
			}
			Attempt = Parse(Json(*Attempt));
			if (Evaluate(R, *Payment, Attempt).Reason != TEXT("claim_unavailable")) return false;
			auto& Balances = Ensure(Ensure(Ensure(*Attempt, TEXT("rules")), TEXT("facts")), Recipient);
			if (!TestEqual(TEXT("One badge after restore"), Int(Balances, TEXT("badges")), int64(1))) return false;
		}
	}
	if (bWriter)
	{
		if (HasAnyErrors() || !FFileHelper::SaveStringToFile(TEXT("ready"), *(Root / TEXT("ready")),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
		// The driver stops its own child here. Never exit or hang an interactive editor.
		for (int32 Wait = 0; Wait < 100 && FParse::Param(FCommandLine::Get(), TEXT("unattended")); ++Wait)
			FPlatformProcess::SleepNoStats(0.05f);
		AddError(TEXT("Missing process interruption"));
		return false;
	}
	if (Recovered) AddInfo(TEXT("ESGQuestCut recovered=1000 runs=3000 matching_receipts=2000"));
	if (Database)
		AddInfo(TEXT("ESGQuestSweep histories=1000 runs=3000 session_reopens=64 preview_rollbacks=1000 receipt_replays=2000"));
	return true;
}
#endif
