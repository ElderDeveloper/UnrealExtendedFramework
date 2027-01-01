// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLExecution.h"
#include "ESQLFileLayer.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWalBatchTest, "UnrealExtendedSQL.Storage.WalBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWalBatchTest::RunTest(const FString&)
{
	using ESQL::Execution::WriteGroup;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Wal-") + FGuid::NewGuid().ToString());
	auto& Files = IFileManager::Get();
	if (!TestTrue(TEXT("Private WAL directory"), !Files.DirectoryExists(*Root) && Files.MakeDirectory(*Root))) return false;
	const FString Path = Root / TEXT("source.db");
	sqlite3* Db = nullptr;
	ON_SCOPE_EXIT
	{
		if (Db) sqlite3_close_v2(Db);
		Files.DeleteDirectory(*Root, false, true);
	};

	const auto Close = [&]()
	{
		const int Code = sqlite3_close(Db);
		if (Code == SQLITE_OK) Db = nullptr;
		return TestEqual(TEXT("All WAL handles released"), Code, SQLITE_OK);
	};
	const auto Open = [&](const FString& File, bool bCreate)
	{
		const int Flags = SQLITE_OPEN_READWRITE | (bCreate ? SQLITE_OPEN_CREATE : 0);
		return TestEqual(TEXT("Open durable file"), sqlite3_open_v2(TCHAR_TO_UTF8(*File), &Db, Flags,
				ESQL::FileLayer::Name()), SQLITE_OK)
			&& TestTrue(TEXT("Use the production VFS"), ESQL::FileLayer::Configure(Db))
			&& TestEqual(TEXT("Exclusive WAL connection"), sqlite3_exec(Db,
				"PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=WAL;"
				"PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=0; PRAGMA temp_store=MEMORY;",
				nullptr, nullptr, nullptr), SQLITE_OK);
	};
	const auto NormalSync = [&]()
	{
		sqlite3_stmt* Query = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Query); };
		return sqlite3_prepare_v2(Db, "PRAGMA main.synchronous", -1, &Query, nullptr) == SQLITE_OK
			&& sqlite3_step(Query) == SQLITE_ROW && sqlite3_column_int(Query, 0) == 1;
	};
	const auto Pattern = [](int32 Size, int32 Salt)
	{
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(Size);
		for (int32 I = 0; I < Size; ++I) Bytes[I] = uint8(I * 31 + I / 251 + (I >> 12) * 13 + Salt);
		return Bytes;
	};
	constexpr int32 SmallCut = 64 * 1024;
	constexpr int32 Chunk = 256 * 1024;
	const TArray<uint8> Marker = Pattern(317, 17);
	// Cross several WAL buffers while staying below the default 1 MiB value limit.
	const TArray<uint8> First = Pattern(2 * Chunk + 119, 37);
	const TArray<uint8> Second = Pattern(3 * Chunk + 313, 83);
	const FESQLLimits Limits;
	const auto Change = [](const TCHAR* Sql, const TArray<uint8>* Payload = nullptr, int64 Expected = 1)
	{
		FESQLStatement Statement;
		Statement.Sql = Sql;
		Statement.ExpectedChanges = Expected;
		if (Payload) Statement.Parameters.Add(TEXT("data"), FESQLValue::Blob(*Payload));
		return Statement;
	};
	const auto Verify = [&](const FString& Label, int64 Phase, const TArray<uint8>& Payload)
	{
		const TAtomic<bool> Cancelled{false};
		FESQLStatement Read;
		Read.Sql = TEXT("SELECT id,phase,data FROM chunks ORDER BY id");
		const auto State = ESQL::Execution::Read(Db, Read, Limits, Cancelled);
		if (!TestTrue(Label + TEXT(" - complete rows"), State.IsSuccess() && State.Rows.Num() == 2
			&& State.Rows[0].Num() == 3 && State.Rows[1].Num() == 3
			&& State.Rows[0][0].IntegerValue == 1 && State.Rows[0][1].IntegerValue == Phase
			&& State.Rows[0][2].BlobValue == Marker && State.Rows[1][0].IntegerValue == 2
			&& State.Rows[1][1].IntegerValue == Phase && State.Rows[1][2].BlobValue == Payload)) return false;
		Read.Sql = TEXT("PRAGMA integrity_check");
		const auto Integrity = ESQL::Execution::Read(Db, Read, Limits, Cancelled);
		return TestTrue(Label + TEXT(" - integrity"), Integrity.IsSuccess() && Integrity.Rows.Num() == 1
			&& Integrity.Rows[0].Num() == 1 && Integrity.Rows[0][0].TextValue == TEXT("ok"));
	};

	// Keep the checkpointed main file empty of rows. The only copies of
	// either generation will be the actual frames left by WriteGroup.
	if (!Open(Path, true)
		|| !TestEqual(TEXT("Create chunks"), sqlite3_exec(Db,
			"CREATE TABLE chunks(id INTEGER PRIMARY KEY, phase INTEGER NOT NULL, data BLOB NOT NULL) STRICT;",
			nullptr, nullptr, nullptr), SQLITE_OK)
		|| !TestEqual(TEXT("Checkpoint schema only"), sqlite3_wal_checkpoint_v2(Db, "main",
			SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr), SQLITE_OK)
		|| !TestEqual(TEXT("Preserve uncheckpointed bytes on close"),
			sqlite3_db_config(Db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, nullptr), SQLITE_OK)) return false;

	TArray<FESQLCommand> Mixed;
	Mixed.SetNum(5);
	Mixed[0].Statements.Add(Change(TEXT("INSERT INTO chunks VALUES(1,0,:data)"), &Marker));
	Mixed[1].bFullSync = true;
	Mixed[1].Statements.Add(Change(TEXT("INSERT INTO chunks VALUES(2,1,:data)"), &First));
	Mixed[2].Statements.Add(Change(TEXT("UPDATE chunks SET data=:data WHERE id=1"), &Second, 2));
	Mixed[3].bPreview = true;
	Mixed[3].Statements.Add(Change(TEXT("INSERT INTO chunks VALUES(3,3,:data)"), &Marker));
	Mixed[4].Statements.Add(Change(TEXT("UPDATE chunks SET phase=1 WHERE id=1 AND phase=0")));
	const auto Results = WriteGroup(Db, Mixed, Limits, true);
	if (!TestTrue(TEXT("Refusal and preview isolated within a mixed durability group"), Results.Num() == 5
			&& Results[0].IsSuccess() && Results[1].IsSuccess() && Results[2].Status == EESQLStatus::Refused
			&& Results[3].IsSuccess() && Results[3].bPreview && Results[4].IsSuccess())
		|| !TestTrue(TEXT("Full sync restored the connection policy"), NormalSync())
		|| !Verify(TEXT("Mixed group"), 1, First)) return false;

	sqlite3_file* Wal = nullptr;
	sqlite3_int64 FirstEnd = 0;
	if (!TestEqual(TEXT("Read the actual WAL boundary"),
			sqlite3_file_control(Db, "main", SQLITE_FCNTL_JOURNAL_POINTER, &Wal), SQLITE_OK)
		|| !TestTrue(TEXT("First group crosses multiple buffers"), Wal && Wal->pMethods
			&& Wal->pMethods->xFileSize(Wal, &FirstEnd) == SQLITE_OK && FirstEnd > 2 * Chunk)) return false;

	FESQLCommand Preview;
	Preview.bPreview = true;
	Preview.Statements.Add(Change(TEXT("UPDATE chunks SET phase=8 WHERE id=1")));
	const auto Previewed = WriteGroup(Db, MakeArrayView(&Preview, 1), Limits, true);
	sqlite3_int64 AfterPreview = 0;
	if (!TestTrue(TEXT("Run a preview against an existing page"), Previewed.Num() == 1 &&
			Previewed[0].IsSuccess() && Previewed[0].bPreview && Previewed[0].Changes == 1)
		|| !TestTrue(TEXT("A preview alone appended no restored pages"),
			Wal->pMethods->xFileSize(Wal, &AfterPreview) == SQLITE_OK && FirstEnd == AfterPreview)
		|| !Verify(TEXT("Preview rolled back"), 1, First)) return false;

	// A lone command owns the outer transaction. Its final statement can
	// refuse a change after writing it, or SQLite can roll back the transaction
	// itself. Neither case should publish the earlier insert or grow the WAL.
	for (const bool bAutoRollback : {false, true})
	{
		const FString Label = bAutoRollback ? TEXT("SQLite rollback") : TEXT("Final guard refusal");
		FESQLCommand Solo;
		Solo.bFullSync = true;
		Solo.Statements.Add(Change(TEXT("INSERT INTO chunks VALUES(3,7,:data)"), &Marker));
		if (bAutoRollback)
			Solo.Statements.Add(Change(TEXT("INSERT OR ROLLBACK INTO chunks VALUES(1,9,:data)"), &Marker));
		else
		{
			Solo.Statements.Add(Change(TEXT("UPDATE chunks SET phase=9 WHERE id=1"), nullptr, 2));
			Solo.Statements.Last().RefusalReason = TEXT("wrong_row_count");
		}
		const auto Failed = WriteGroup(Db, MakeArrayView(&Solo, 1), Limits, true);
		sqlite3_int64 End = 0;
		if (!TestTrue(Label + TEXT(" - original error"), Failed.Num() == 1 && (bAutoRollback
				? Failed[0].Status == EESQLStatus::Constraint
				: Failed[0].Status == EESQLStatus::Refused && Failed[0].Message == TEXT("wrong_row_count")))
			|| !TestTrue(Label + TEXT(" - transaction ended"), sqlite3_get_autocommit(Db) != 0)
			|| !TestTrue(Label + TEXT(" - restored NORMAL"), NormalSync())
			|| !TestTrue(Label + TEXT(" - no new WAL frames"),
				Wal->pMethods->xFileSize(Wal, &End) == SQLITE_OK && End == FirstEnd)
			|| !Verify(Label, 1, First)) return false;
	}

	FESQLCommand Replace;
	Replace.bFullSync = true;
	Replace.Statements.Add(Change(TEXT("UPDATE chunks SET phase=2 WHERE id=1")));
	Replace.Statements.Add(Change(TEXT("UPDATE chunks SET phase=2,data=:data WHERE id=2"), &Second));
	const auto Full = WriteGroup(Db, MakeArrayView(&Replace, 1), Limits, true);
	if (!TestTrue(TEXT("Second full commit"), Full.Num() == 1 && Full[0].IsSuccess() && Full[0].Changes == 2)
		|| !TestTrue(TEXT("Second commit restored NORMAL"), NormalSync()) || !Close()) return false;

	TArray<uint8> MainBytes, WalBytes;
	if (!TestTrue(TEXT("Save main and WAL before recovery"), FFileHelper::LoadFileToArray(MainBytes, *Path)
			&& FFileHelper::LoadFileToArray(WalBytes, *(Path + TEXT("-wal")))
			&& WalBytes.Num() > FirstEnd + 3 * Chunk)) return false;
	// Recover independent files cut through a frame or just across a
	// buffer boundary. No prefix includes the second commit marker.
	for (const int32 Extra : {1, SmallCut - 1, SmallCut + 1, 2 * SmallCut - 1, 2 * SmallCut + 1,
		Chunk - 1, Chunk + 1, 2 * Chunk - 1, 2 * Chunk + 1})
	{
		const FString Cut = Root / FString::Printf(TEXT("cut_%d.db"), Extra);
		const TArrayView64<const uint8> Prefix(WalBytes.GetData(), FirstEnd + Extra);
		if (!TestTrue(TEXT("Copy torn tail"), FFileHelper::SaveArrayToFile(MainBytes, *Cut)
				&& FFileHelper::SaveArrayToFile(Prefix, *(Cut + TEXT("-wal"))))
			|| !Open(Cut, false) || !Verify(FString::Printf(TEXT("Cut at +%d"), Extra), 1, First) || !Close()) return false;
	}

	if (!Open(Path, false) || !Verify(TEXT("Recover complete WAL"), 2, Second)) return false;
	FESQLCommand Ordinary;
	Ordinary.Statements.Add(Change(TEXT("UPDATE chunks SET phase=3 WHERE phase=2"), nullptr, 2));
	const auto Normal = WriteGroup(Db, MakeArrayView(&Ordinary, 1), Limits, true);
	if (!TestTrue(TEXT("An ordinary commit after recovery"), Normal.Num() == 1 && Normal[0].IsSuccess())
		|| !Close() || !Open(Path, false) || !Verify(TEXT("Reopen after normal checkpoint"), 3, Second)) return false;

	// Spill overflow pages, then overwrite them in the same transaction. SQLite
	// must read back the frames and rewrite their checksums at nonadjacent offsets.
	int Spills = 0, Peak = 0;
	if (!TestEqual(TEXT("Force cache spills"), sqlite3_exec(Db,
			"PRAGMA main.cache_size=8; PRAGMA cache_spill=ON;", nullptr, nullptr, nullptr), SQLITE_OK)
		|| !TestEqual(TEXT("Reset spill count"), sqlite3_db_status(Db, SQLITE_DBSTATUS_CACHE_SPILL, &Spills, &Peak, 1), SQLITE_OK)
		|| !TestEqual(TEXT("Keep rewritten frames for recovery"),
			sqlite3_db_config(Db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, nullptr), SQLITE_OK)) return false;
	const TArray<uint8> Final = Pattern(Second.Num(), 137);
	FESQLCommand Rewrite;
	Rewrite.bFullSync = true;
	Rewrite.Statements.Add(Change(TEXT("UPDATE chunks SET data=zeroblob(length(data)) WHERE id=2")));
	Rewrite.Statements.Add(Change(TEXT("UPDATE chunks SET phase=4,data=:data WHERE id=2"), &Final));
	Rewrite.Statements.Add(Change(TEXT("UPDATE chunks SET phase=4 WHERE id=1")));
	const auto Spilled = WriteGroup(Db, MakeArrayView(&Rewrite, 1), Limits, true);
	return TestTrue(TEXT("Commit rewritten pages"), Spilled.Num() == 1 && Spilled[0].IsSuccess() && Spilled[0].Changes == 3)
		&& TestTrue(TEXT("Dirty pages reached the WAL before commit"),
			sqlite3_db_status(Db, SQLITE_DBSTATUS_CACHE_SPILL, &Spills, &Peak, 0) == SQLITE_OK && Spills > 0)
		&& TestTrue(TEXT("Spill commit restored NORMAL"), NormalSync())
		&& Close() && Open(Path, false) && Verify(TEXT("Recover overwritten WAL frames"), 4, Final) && Close();
}

#endif
