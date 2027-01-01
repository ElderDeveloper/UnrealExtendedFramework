// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLHistory.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "ESQLExecution.h"
#include "ESQLFeed.h"
#include "ESQLHistoryInternal.h"
#include "ESQLConnection.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLHistoryTest, "UnrealExtendedSQL.Session.ChangeHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLHistoryTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	if (!TestNotNull(TEXT("Game instance SQL owner"), Owner)) return false;
	FESQLProfile Profile;
	const FString Json = TEXT(R"({"format":1,"id":"history","databases":{"world":{"storage":"memory"}},
		"tracked":["world.inventory"],"resident":[{"table":"world.summary"}]})");
	if (!TestTrue(TEXT("Read profile"), FESQLProfile::FromJson(Json, TEXT("world"), Profile).IsSuccess() &&
		Profile.Tracked.Num() == 1 && Profile.Tracked[0] == TEXT("inventory"))) return false;
	FESQLProfile Invalid;
	TestFalse(TEXT("Reject duplicate tracking"), FESQLProfile::FromJson(
		Json.Replace(TEXT("world.inventory"), TEXT("world.summary")), TEXT("world"), Invalid).IsSuccess());
	Profile.MaxResidentBytes = 4096;
	Profile.InitialSchema = TEXT("CREATE TABLE inventory(owner TEXT, slot INTEGER, qty INTEGER, PRIMARY KEY(owner,slot)) STRICT;")
		TEXT("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<5000) ")
		TEXT("INSERT INTO inventory SELECT 'ada', i, 1 FROM n;")
		TEXT("CREATE TABLE summary(id INTEGER PRIMARY KEY, qty INTEGER) STRICT; INSERT INTO summary VALUES(1,5000);")
		TEXT("CREATE TRIGGER total AFTER UPDATE ON inventory BEGIN UPDATE summary SET qty=qty+NEW.qty-OLD.qty; END;");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Track 5000 rows with a 4 KiB resident budget"), Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const auto& Id = Profile.Id;
	const auto Key = FESQLKey({FESQLValue::Text(TEXT("ada")), FESQLValue::Integer(2)});
	const int64 InitialBytes = Session->ResidentBytes();
	TestTrue(TEXT("No resident copy or replica pin"), !Session->FindRow(TEXT("inventory"), Key) &&
		!Session->ResidentColumns(TEXT("inventory")) && !Session->PinResidents({TEXT("inventory")}));
	TestTrue(TEXT("Change columns available to Blueprint"), UESQLHistoryLibrary::GetColumns(Game.Get(), Id, TEXT("inventory")) ==
		TArray<FString>({TEXT("owner"), TEXT("slot"), TEXT("qty")}));
	TestTrue(TEXT("History is opt-in"), Session->GetHistoryCapacity() == 0 && !Session->SetHistoryCapacity(4097));
	const FString Contract = TEXT(R"({"id":"gain","version":1,"mode":"write","parameters":[],"expect_rows":[1]})");
	const FString Gain = TEXT("UPDATE inventory SET qty=qty+1 WHERE owner='ada' AND slot=2");
	if (!TestTrue(TEXT("Install named update"), Session->LoadContract(Gain, Contract).IsSuccess())) return false;
	const auto Pump = [&]()
	{
		const double Until = FPlatformTime::Seconds() + 5;
		while (Session->NumPending() && FPlatformTime::Seconds() < Until)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		return TestEqual(TEXT("Queue drained"), Session->NumPending(), 0);
	};
	Session->WriteNamed(TEXT("gain"), {}, {});
	if (!Pump()) return false;
	TestTrue(TEXT("Disabled by default"), Session->GetHistory().IsEmpty());
	TestTrue(TEXT("Enable in Blueprint"), UESQLHistoryLibrary::SetCapacity(Game.Get(), Id, 8));
	int32 Calls = 0;
	int64 All = Session->WatchAll([&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		const auto* Summary = Session->FindRow(TEXT("summary"), FESQLKey({FESQLValue::Integer(1)}));
		TestTrue(TEXT("A single global publication includes trigger effects"), Changes.Num() == 2 &&
			Changes[0].Table != Changes[1].Table && Summary && Summary->Last().IntegerValue == 5002 &&
			Revision == Session->GetRevision() && Session->GetHistory().Num() == 2);
		++Calls;
		Session->Unwatch(All);
	});
	const int64 Ticket = Session->WriteNamed(TEXT("gain"), {}, {});
	if (!Pump()) return false;
	auto Rows = UESQLHistoryLibrary::GetHistory(Game.Get(), Id, TEXT("inventory"), 1);
	TestTrue(TEXT("Command, key, mask and values"), Calls == 1 && Rows.Num() == 1 && Rows[0].Ticket == Ticket &&
		Rows[0].Command == TEXT("gain") && Rows[0].Change.Key == Key && Rows[0].Change.Mask == 4 &&
		Rows[0].Change.Before.Last().IntegerValue == 2 && Rows[0].Change.After.Last().IntegerValue == 3);
	TestTrue(TEXT("Tracked rows never enter the cache"), Session->ResidentBytes() == InitialBytes && !Session->FindRow(TEXT("inventory"), Key));
	FESQLCommand Refused;
	Refused.Statements.AddDefaulted_GetRef().Sql = Gain;
	Refused.Statements[0].ExpectedChanges = 2;
	Session->Write(Refused, [this](FESQLResult R){ TestFalse(TEXT("Rollback"), R.IsSuccess()); });
	FESQLCommand NoOp;
	NoOp.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE inventory SET qty=qty WHERE owner='ada' AND slot=2");
	Session->Write(NoOp, {});
	if (!Pump()) return false;
	TestEqual(TEXT("No rollback or no-op records"), Session->GetHistory().Num(), 2);
	Session->WriteNamed(TEXT("gain"), {}, {});
	UESQLHistoryLibrary::ClearHistory(Game.Get(), Id);
	if (!Pump()) return false;
	TestTrue(TEXT("Clear excludes queued commands"), Session->GetHistory().IsEmpty());
	Session->SetHistoryCapacity(1);
	FESQLCommand Remove;
	Remove.DebugName = TEXT("discard");
	Remove.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM inventory WHERE owner='ada' AND slot=2");
	Session->WriteNamed(TEXT("gain"), {}, {});
	Session->Write(Remove, {});
	if (!Pump()) return false;
	Rows = Session->GetHistory();
	TestTrue(TEXT("Bounded delete history"), Rows.Num() == 1 && Rows[0].Command == TEXT("discard") &&
		Rows[0].Change.Before.Last().IntegerValue == 5 && Rows[0].Change.After.IsEmpty());
	Owner->CloseSession(Id);
	TestTrue(TEXT("Close drops private values"), Session->GetHistory().IsEmpty());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLHistoryGroupTest, "UnrealExtendedSQL.Execution.HistoryGroup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLHistoryGroupTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("history_group");
	Profile.Tracked = {TEXT("balance")};
	Profile.InitialSchema = TEXT("CREATE TABLE balance(id INTEGER PRIMARY KEY,n INTEGER) STRICT;")
		TEXT("INSERT INTO balance VALUES(1,0);")
		TEXT("CREATE TRIGGER negative BEFORE UPDATE ON balance WHEN NEW.n<0 BEGIN SELECT RAISE(ROLLBACK,'negative'); END;");
	ESQL::FConnection Db;
	ESQL::FFeed Feed;
	TArray<FESQLTableImage> Initial;
	if (!TestTrue(TEXT("Track without residents"), Db.Open(Profile).IsSuccess() &&
		Feed.Open(Db.Get(), Profile, Initial).IsSuccess() && Initial.Num() == 1 && Initial[0].Rows.IsEmpty())) return false;
	TArray<FESQLCommand> Commands;
	ESQL::FHistoryBatch Trace;
	Trace.Log.Capacity = 8;
	for (int32 N : {7, -1, 0})
	{
		Commands.AddDefaulted_GetRef().Statements.AddDefaulted_GetRef().Sql = FString::Printf(TEXT("UPDATE balance SET n=%d"), N);
		Trace.Sources.Add({TEXT("change"), Commands.Num()});
	}
	TArray<FESQLDelta> Net;
	const auto Replies = ESQL::Execution::WriteGroup(Db.Get(), Commands, Profile.Limits, false, &Feed, &Net, false, {}, &Trace);
	const auto Entries = Trace.Log.Read(8, {});
	TestTrue(TEXT("Retried group publishes no net change"), Replies.Num() == 3 && Replies[0].IsSuccess() &&
		!Replies[1].IsSuccess() && Replies[2].IsSuccess() && Net.IsEmpty());
	TestTrue(TEXT("History preserves both commands once after retry"), Trace.bCommitted && Entries.Num() == 2 &&
		Entries[0].Ticket == 3 && Entries[1].Ticket == 1 && Entries[0].Change.Before.Last().IntegerValue == 7);
	Db.Close();
	return !HasAnyErrors();
}
#endif
