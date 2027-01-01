// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLLedger.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLWorld.h"
#include "ESQLFunctions.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::LedgerTests
{
	using FCallback = FESQLSession::FCallback;

	static FESQLCommand Change(FString Sql, int64 Expected = 1)
	{
		FESQLCommand Body;
		auto& Step = Body.Statements.AddDefaulted_GetRef();
		Step.Sql = MoveTemp(Sql);
		Step.ExpectedChanges = Expected;
		return Body;
	}

	static FESQLCommand Buy(int64 Amount, bool bReorder = false)
	{
		auto Command = Change(TEXT("UPDATE wallet SET credits=credits-:price WHERE id=:account AND credits>=:price"));
		auto& Params = Command.Statements[0].Parameters;
		if (bReorder) Params.Add(TEXT("account"), FESQLValue::Text(TEXT("ada")));
		Params.Add(TEXT("price"), FESQLValue::Integer(Amount));
		if (!bReorder) Params.Add(TEXT("account"), FESQLValue::Text(TEXT("ada")));
		return Command;
	}

	struct FFixture
	{
		TSharedPtr<FESQLSession> World;
		FESQLProfile Profile;
		FESQLWorldPlan Plan;
		FESQLUpgradeReport Report;

		bool Open(const FString& Path, bool bRestore = false)
		{
			const FString Source = Profile.Path;
			Profile.Path = Path;
			Profile.Id = Plan.ProfileId = TEXT("ledger");
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			if (Plan.Releases.IsEmpty())
			{
				auto& Release = Plan.Releases.AddDefaulted_GetRef();
				Release.Version = 1;
				Release.Schema = TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL) STRICT;")
					TEXT("CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT, reward INTEGER NOT NULL) STRICT;");
				Release.WorldSeed = TEXT("INSERT INTO wallet VALUES('ada',100) ON CONFLICT(id) DO NOTHING;");
			}
			if (World)
			{
				if (!World->Close().IsSuccess()) return false;
				World.Reset();
			}
			if ((Source.IsEmpty() || bRestore) && !FESQLWorld::Prepare(Plan, Source, Path, Report, bRestore).IsSuccess()) return false;
			return FESQLSession::Open(Profile, World).IsSuccess();
		}

		FESQLResult Wait(TFunctionRef<void(FCallback)> Submit)
		{
			int32 Delivered = 0;
			FESQLResult Reply;
			Submit([&](FESQLResult Result){ ++Delivered; Reply = MoveTemp(Result); });
			const double Deadline = FPlatformTime::Seconds() + 10;
			while (!Delivered && FPlatformTime::Seconds() < Deadline)
			{
				World->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			if (Delivered == 1) return Reply;
			World->Close();
			return FESQLResult::Error(EESQLStatus::TimedOut, TEXT("Expected one reply."));
		}

		FESQLResult Execute(FESQLCommand Command)
		{
			return Wait([&](FCallback Done){ World->Write(MoveTemp(Command), MoveTemp(Done)); });
		}

		int64 Number(const TCHAR* Sql)
		{
			FESQLStatement Query;
			Query.Sql = Sql;
			auto Result = Wait([&](FCallback Done){ World->Read(Query, MoveTemp(Done)); });
			return Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 1 &&
				Result.Rows[0][0].Type == EESQLType::Integer ? Result.Rows[0][0].IntegerValue : -1;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLGameplayTimeTest, "UnrealExtendedSQL.Stress.GameplayTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLGameplayTimeTest::RunTest(const FString&)
{
	using namespace ESQL::LedgerTests;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Clock-") + FGuid::NewGuid().ToString());
	if (IFileManager::Get().DirectoryExists(*Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	FFixture Fixture;
	const auto Double = [](const FString& Known, const FString& Given)
	{
		return FESQLValue::Integer(Known == TEXT("four") && Given == TEXT("two") ? 8 : -1);
	};
	const FString Key = TEXT("test_clock_double");
	const bool Registered = ESQLFunctions::Register(Key, Double);
	ON_SCOPE_EXIT
	{
		if (Fixture.World) Fixture.World->Close();
		if (Registered) ESQLFunctions::Unregister(Key);
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	if (!TestTrue(TEXT("Unique callback"), Registered && !ESQLFunctions::Register(Key, Double))) return false;
	const FString Path = Root / TEXT("profile.db");
	if (!TestTrue(TEXT("Create a managed clock"), Fixture.Open(Path))) return false;
	const FString Contract = TEXT(R"({"id":"stamp","version":1,"mode":"write","parameters":[],"expect_rows":[1]})");
	const FString Sql = TEXT("UPDATE wallet SET credits=esql_now_us()+esql_call(/* name */'test_clock_double','four','two')");
	TestFalse(TEXT("A missing callback prevents contract admission"),
		Fixture.World->LoadContract(Sql.Replace(*Key, TEXT("test_no_callback")), Contract).IsSuccess());
	TestFalse(TEXT("A computed callback needs a whitelist"),
		Fixture.World->LoadContract(TEXT("UPDATE wallet SET credits=esql_call(id,'','')"), Contract).IsSuccess());
	if (!TestTrue(TEXT("Registered callback resolves"), Fixture.World->LoadContract(Sql, Contract).IsSuccess())) return false;
	TestTrue(TEXT("Advance host microseconds"), Fixture.World->SetWorldTimeUs(1729871));
	TestFalse(TEXT("Clock cannot go backwards"), Fixture.World->SetWorldTimeUs(17));
	TestEqual(TEXT("Seconds preserve the last digit"), Fixture.Number(TEXT("SELECT esql_now()=1.729871")), int64(1));
	auto Saved = Fixture.Wait([&](FCallback Done)
	{
		Fixture.World->WriteNamed(TEXT("stamp"), {}, MoveTemp(Done));
		Fixture.World->SetWorldTimeUs(2000000);
	});
	if (!TestTrue(TEXT("Clock and calculation commit"), Saved.IsSuccess())) return false;
	TestEqual(TEXT("Snapshot at submission"), Fixture.Number(TEXT("SELECT credits FROM wallet")), int64(1729879));
	auto Preview = Change(TEXT("UPDATE wallet SET credits=esql_now_us()"));
	Preview.bPreview = true;
	TestTrue(TEXT("Preview succeeds"), Fixture.Execute(MoveTemp(Preview)).IsSuccess());
	TestFalse(TEXT("Failed command rolls back"), Fixture.Execute(Change(TEXT("UPDATE wallet SET credits=esql_now_us()"), 2)).IsSuccess());
	if (!TestTrue(TEXT("Reopen a managed world"), Fixture.Open(Path))) return false;
	TestEqual(TEXT("Only committed time persisted"), Fixture.World->GetWorldTimeUs(), int64(1729871));
	TestEqual(TEXT("Clock available on first read"), Fixture.Number(TEXT("SELECT esql_now_us()")), int64(1729871));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLLedgerTest, "UnrealExtendedSQL.Persistence.Ledger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLLedgerTest::RunTest(const FString&)
{
	using namespace ESQL::LedgerTests;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Ledger-") + FGuid::NewGuid().ToString());
	if (IFileManager::Get().DirectoryExists(*Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	FFixture Fixture;
	ON_SCOPE_EXIT
	{
		if (Fixture.World) Fixture.World->Close();
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	const FString Path = Root / TEXT("profile.db");
	if (!TestTrue(TEXT("Create a managed world"), Fixture.Open(Path))) return false;
	FESQLLedger Ledger(Fixture.World.ToSharedRef());
	const auto Register = [&](const TCHAR* Reader, bool bNow)
	{
		auto Reply = Fixture.Wait([&](FCallback Done){ Ledger.RegisterReader(TEXT("history"), Reader, bNow, MoveTemp(Done)); });
		return TestTrue(FString::Printf(TEXT("Register %s (%d): %s"), Reader, Reply.SQLiteCode, *Reply.Message), Reply.IsSuccess());
	};
	const auto Next = [&](const TCHAR* Reader)
	{
		auto Reply = Fixture.Wait([&](FCallback Done){ Ledger.ReadNext(TEXT("history"), Reader, MoveTemp(Done)); });
		if (!Reply.IsSuccess()) AddError(FString::Printf(TEXT("Read %s (%d): %s"), Reader, Reply.SQLiteCode, *Reply.Message));
		return !Reply.IsSuccess() ? int64(-1) : Reply.Rows.IsEmpty() ? int64(0) : Reply.Rows[0][0].IntegerValue;
	};
	const auto Consume = [&](const TCHAR* Reader, int64 Event, int64 Delta)
	{
		return Fixture.Wait([&](FCallback Done){ Ledger.Consume(TEXT("history"), Reader, Event, Buy(Delta), MoveTemp(Done)); });
	};
	const auto Trim = [&]
	{
		auto Reply = Fixture.Wait([&](FCallback Done){ Ledger.Trim(TEXT("history"), MoveTemp(Done)); });
		return Reply.IsSuccess() ? Reply.Changes : int64(-1);
	};
	const auto Append = [&]
	{
		auto Reply = Fixture.Execute(Change(TEXT("INSERT INTO history(reward) VALUES(1)")));
		return TestTrue(FString::Printf(TEXT("Append event (%d): %s"), Reply.SQLiteCode, *Reply.Message), Reply.IsSuccess());
	};
	if (!Append() || !Register(TEXT("quest"), false) || !Register(TEXT("analytics"), true) || !Append()) return false;
	if (!TestEqual(TEXT("Reader from start"), Next(TEXT("quest")), int64(1)) ||
		!TestEqual(TEXT("Reader from now"), Next(TEXT("analytics")), int64(2))) return false;
	TestTrue(TEXT("Rejected work and skipped IDs never advance a cursor"),
		Consume(TEXT("quest"), 1, 110).Status == EESQLStatus::Refused &&
		Consume(TEXT("quest"), 2, 1).Status == EESQLStatus::Refused && Next(TEXT("quest")) == 1 && Trim() == 0);
	TestTrue(TEXT("Only the shared prefix may be trimmed"),
		Consume(TEXT("quest"), 1, 1).IsSuccess() && Consume(TEXT("quest"), 2, 1).IsSuccess() &&
		Trim() == 1 && Next(TEXT("analytics")) == 2 && !Consume(TEXT("quest"), 2, 1).IsSuccess());
	TestTrue(TEXT("Cursors and side effects commit together"), Consume(TEXT("analytics"), 2, 1).IsSuccess() &&
		Trim() == 1 && Next(TEXT("analytics")) == 0 && Fixture.Number(TEXT("SELECT credits FROM wallet")) == 97);

	FESQLRequestId Id{Fixture.Report.WorldId, Fixture.Report.Epoch, TEXT("ada"), 1};
	const auto Request = [&](FESQLCommand Body, int32 Version = 1)
	{
		return Fixture.Wait([&](FCallback Done){ Ledger.Submit(Id, TEXT("buy"), Version, MoveTemp(Body), MoveTemp(Done)); });
	};
	int32 Shared = 0;
	const auto Joined = [&](FESQLResult R){ if (R.IsSuccess() && R.bReceiptStored) ++Shared; };
	const int64 Ticket = Ledger.Submit(Id, TEXT("buy"), 1, Buy(7), Joined);
	const int64 JoinedTicket = Ledger.Submit(Id, TEXT("buy"), 1, Buy(7, true), Joined);
	TestTrue(TEXT("In-flight duplicates join and different payloads fail"), Ticket && Ticket == JoinedTicket &&
		Request(Buy(6)).Status == EESQLStatus::Refused && Fixture.Number(TEXT("SELECT credits FROM wallet")) == 90 && Shared == 2);
	const auto Revision = Fixture.World->GetRevision();
	if (!TestTrue(TEXT("Reopen after lost purchase reply"), Fixture.Open(Path))) return false;
	Ledger = FESQLLedger(Fixture.World.ToSharedRef());
	auto Duplicate = Request(Buy(7));
	TestTrue(TEXT("Replays return the stored reply without another mutation"), Duplicate.bReceiptReplay &&
		Duplicate.IsSuccess() && Duplicate.Changes == 1 && Duplicate.Revision == Revision &&
		Request(Buy(7), 2).Status == EESQLStatus::Refused && Fixture.Number(TEXT("SELECT credits FROM wallet")) == 90);
	Id.Number = 2;
	auto Refused = Buy(200);
	Refused.Statements.Insert(Change(TEXT("UPDATE wallet SET credits=credits+50")).Statements[0], 0);
	auto Failure = Request(Refused);
	TestTrue(TEXT("A refused purchase records its reply and rolls back earlier effects"), Failure.bReceiptStored &&
		Failure.Status == EESQLStatus::Refused && Fixture.Number(TEXT("SELECT credits FROM wallet")) == 90);
	TestTrue(TEXT("The same refusal survives a balance change"), Fixture.Execute(Change(TEXT("UPDATE wallet SET credits=300"))).IsSuccess() &&
		Request(Refused).bReceiptReplay && Request(Refused).Status == EESQLStatus::Refused && Fixture.Number(TEXT("SELECT credits FROM wallet")) == 300);
	if (!TestTrue(TEXT("Persist retry floor before pruning"), Fixture.Wait([&](FCallback Done)
		{ Ledger.Prune(Id, 1, MoveTemp(Done)); }).IsSuccess() && Fixture.Open(Path))) return false;
	Ledger = FESQLLedger(Fixture.World.ToSharedRef());
	Id.Number = 1;
	TestTrue(TEXT("A pruned receipt cannot execute"), Request(Buy(7)).Status == EESQLStatus::OutcomeUnknown &&
		Fixture.Number(TEXT("SELECT credits FROM wallet")) == 300);
	Id.Number = 3;
	TestTrue(TEXT("An expired receipt does not fault the writer"), Request(Buy(1)).IsSuccess());
	if (!TestTrue(TEXT("Restore to a different file"), Fixture.Open(Root / TEXT("restored.db"), true))) return false;
	Ledger = FESQLLedger(Fixture.World.ToSharedRef());
	TestTrue(TEXT("Previous epoch cannot replay after restore"), Request(Buy(1)).Status == EESQLStatus::OutcomeUnknown &&
		Fixture.Number(TEXT("SELECT credits FROM wallet")) == 299);
	Id.Epoch = Fixture.Report.Epoch;
	Id.Number = 1;
	TestTrue(TEXT("New epoch accepts its own first request"), Request(Buy(1)).IsSuccess() && Fixture.Number(TEXT("SELECT credits FROM wallet")) == 298);
	TestTrue(TEXT("Restoring an empty log preserves cursors and sequence"), Append() && Next(TEXT("quest")) == 3 && Next(TEXT("analytics")) == 3);
	return true;
}
#endif
