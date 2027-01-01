// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

namespace ESQL::StorageTests
{
	constexpr int Create = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;

	struct FStorageTestFolder
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ExtendedSQL-") + FGuid::NewGuid().ToString());
		const bool bCreated = !IFileManager::Get().DirectoryExists(*Root) && IFileManager::Get().MakeDirectory(*Root);

		~FStorageTestFolder()
		{
			if (bCreated)
			{
				IFileManager::Get().DeleteDirectory(*Root, false, true);
			}
		}
	};

	struct FStorageTestDb
	{
		sqlite3* Db = nullptr;

		~FStorageTestDb() { Close(); }

		int Close()
		{
			const int Code = sqlite3_close_v2(Db);
			Db = nullptr;
			return Code;
		}

		int Open(const FString& Path, int Flags)
		{
			Close();
			const int Code = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, Flags, FileLayer::Name());
			if (Code != SQLITE_OK) return Code;
			return FileLayer::Configure(Db) ? SQLITE_OK : SQLITE_ERROR;
		}

		int Run(const char* Sql) const
		{
			return sqlite3_exec(Db, Sql, nullptr, nullptr, nullptr);
		}

		FString Scalar(const char* Sql) const
		{
			sqlite3_stmt* Statement = nullptr;
			FString Result;
			if (sqlite3_prepare_v2(Db, Sql, -1, &Statement, nullptr) == SQLITE_OK && sqlite3_step(Statement) == SQLITE_ROW)
			{
				if (const unsigned char* Value = sqlite3_column_text(Statement, 0))
				{
					Result = UTF8_TO_TCHAR(reinterpret_cast<const char*>(Value));
				}
			}
			sqlite3_finalize(Statement);
			return Result;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStorageConnectionTest, "UnrealExtendedSQL.Storage.Connection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStorageConnectionTest::RunTest(const FString& Parameters)
{
	using namespace ESQL::StorageTests;
	sqlite3_vfs* Layer = sqlite3_vfs_find(ESQL::FileLayer::Name());
	if (!TestNotNull(TEXT("Named layer registered"), Layer)) return false;
	TestTrue(TEXT("Default VFS unchanged"), Layer != sqlite3_vfs_find(nullptr));
	FStorageTestDb Memory;
	if (!TestEqual(TEXT("Open memory"), Memory.Open(TEXT(":memory:"), Create), SQLITE_OK)) return false;
	const int64 Before = FDateTime::UtcNow().ToUnixTimestamp();
	const int64 Seconds = FCString::Atoi64(*Memory.Scalar("SELECT unixepoch()"));
	TestTrue(TEXT("Clock in UTC"), Seconds >= Before - 1 && Seconds <= FDateTime::UtcNow().ToUnixTimestamp() + 1);
	TestEqual(TEXT("SQL randomness"), Memory.Scalar("SELECT typeof(random())='integer' AND length(randomblob(24))=24 "
		"AND randomblob(24)<>randomblob(24) AND length(randomblob(-1))=1"), FString(TEXT("1")));
	TestEqual(TEXT("Locale-independent functions"), Memory.Scalar("SELECT lower('TITLE')='title' AND upper('i')='I' "
		"AND floor(-1.5)=-2 AND 'Test' LIKE 'te%'"), FString(TEXT("1")));
	sqlite3_limit(Memory.Db, SQLITE_LIMIT_LENGTH, 1024);
	TestEqual(TEXT("Randomness obeys value budget"), Memory.Run("SELECT randomblob(1025)"), SQLITE_TOOBIG);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStorageOwnershipTest, "UnrealExtendedSQL.Storage.Ownership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStorageOwnershipTest::RunTest(const FString& Parameters)
{
	using namespace ESQL::StorageTests;
	FStorageTestFolder Folder;
	if (!TestTrue(TEXT("Unique test folder"), Folder.bCreated)) return false;
	const FString Path = Folder.Root / TEXT("world \u015f.db");
	FStorageTestDb Owner, Other;
	TestEqual(TEXT("Missing file refused"), Other.Open(Path, SQLITE_OPEN_READWRITE), SQLITE_CANTOPEN);
	TestFalse(TEXT("Missing file not created"), IFileManager::Get().FileExists(*Path));
	if (!TestEqual(TEXT("Create"), Owner.Open(Path, Create), SQLITE_OK)) return false;
	TestEqual(TEXT("Create fixture"), Owner.Run("CREATE TABLE state(id INTEGER PRIMARY KEY); INSERT INTO state VALUES(7)"), SQLITE_OK);
	TestEqual(TEXT("Second writer refused"), Other.Open(Path, SQLITE_OPEN_READWRITE), SQLITE_BUSY);
	TestEqual(TEXT("Busy inspection refused"), Other.Open(Path, SQLITE_OPEN_READONLY), SQLITE_BUSY);

	sqlite3_file* File = nullptr;
	if (!TestEqual(TEXT("Pager handle"), sqlite3_file_control(Owner.Db, "main", SQLITE_FCNTL_FILE_POINTER, &File), SQLITE_OK)
		|| !TestNotNull(TEXT("Pager file"), File)) return false;
	int Held = -1;
	TestEqual(TEXT("Shared transaction"), Owner.Run("BEGIN; SELECT * FROM state"), SQLITE_OK);
	TestEqual(TEXT("Shared lock check"), File->pMethods->xCheckReservedLock(File, &Held), SQLITE_OK);
	TestEqual(TEXT("Shared lock permits hot journal recovery"), Held, 0);
	TestEqual(TEXT("Write transaction"), Owner.Run("UPDATE state SET id=8"), SQLITE_OK);
	TestEqual(TEXT("Reserved lock check"), File->pMethods->xCheckReservedLock(File, &Held), SQLITE_OK);
	TestEqual(TEXT("Write lock reported"), Held, 1);
	TestEqual(TEXT("Roll back"), Owner.Run("ROLLBACK"), SQLITE_OK);
	TestEqual(TEXT("Release owner"), Owner.Close(), SQLITE_OK);
	TestEqual(TEXT("Create never overwrites"), Other.Open(Path, Create), SQLITE_CANTOPEN);

	TArray<uint8> Before, After;
	if (!TestTrue(TEXT("Source bytes"), FFileHelper::LoadFileToArray(Before, *Path))) return false;
	if (!TestEqual(TEXT("Read-only source"), Owner.Open(Path, SQLITE_OPEN_READONLY), SQLITE_OK)) return false;
	TestEqual(TEXT("Second reader"), Other.Open(Path, SQLITE_OPEN_READONLY), SQLITE_OK);
	TestEqual(TEXT("Read-only mode visible"), sqlite3_db_readonly(Owner.Db, "main"), 1);
	TestEqual(TEXT("Write refused"), Owner.Run("DELETE FROM state"), SQLITE_READONLY);
	TestEqual(TEXT("Snapshot in memory"), Other.Open(TEXT(":memory:"), Create), SQLITE_OK);
	sqlite3_backup* Copy = sqlite3_backup_init(Other.Db, "main", Owner.Db, "main");
	if (!TestNotNull(TEXT("Begin copy"), Copy)) return false;
	TestEqual(TEXT("Copy complete"), sqlite3_backup_step(Copy, -1), SQLITE_DONE);
	TestEqual(TEXT("Copy finished"), sqlite3_backup_finish(Copy), SQLITE_OK);
	Owner.Close();
	TestEqual(TEXT("Snapshot sees committed state"), Other.Scalar("SELECT id FROM state"), FString(TEXT("7")));
	TestEqual(TEXT("Edit isolated copy"), Other.Run("DELETE FROM state"), SQLITE_OK);
	IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
	if (!TestTrue(TEXT("Mark fixture read-only"), Files.SetReadOnly(*Path, true))) return false;
	TestEqual(TEXT("Protected file still readable"), Owner.Open(Path, SQLITE_OPEN_READONLY), SQLITE_OK);
	TestEqual(TEXT("Protected file second reader"), Other.Open(Path, SQLITE_OPEN_READONLY), SQLITE_OK);
	Owner.Close();
	Other.Close();
	TestTrue(TEXT("Restore fixture attribute"), Files.SetReadOnly(*Path, false));
	TestTrue(TEXT("Read original after copy"), FFileHelper::LoadFileToArray(After, *Path));
	TestTrue(TEXT("Source bytes unchanged"), Before == After);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStorageRecoveryTest, "UnrealExtendedSQL.Storage.Recovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStorageRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace ESQL::StorageTests;
	FStorageTestFolder Folder;
	if (!TestTrue(TEXT("Unique test folder"), Folder.bCreated)) return false;
	const FString Path = Folder.Root / TEXT("world.db");
	FStorageTestDb World;
	if (!TestEqual(TEXT("New world"), World.Open(Path, Create), SQLITE_OK)) return false;
	TestEqual(TEXT("Take exclusive ownership"), World.Scalar("PRAGMA locking_mode=EXCLUSIVE"), FString(TEXT("exclusive")));
	TestEqual(TEXT("Enable WAL"), World.Scalar("PRAGMA journal_mode=WAL"), FString(TEXT("wal")));
	TestEqual(TEXT("Leave committed pages in the log"), sqlite3_db_config(World.Db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, nullptr), SQLITE_OK);
	TestEqual(TEXT("Commit"), World.Run("PRAGMA wal_autocheckpoint=0; CREATE TABLE state(v); INSERT INTO state VALUES(31)"), SQLITE_OK);
	TestEqual(TEXT("Close without checkpoint"), World.Close(), SQLITE_OK);
	TestTrue(TEXT("WAL has pages"), IFileManager::Get().FileSize(*(Path + TEXT("-wal"))) > 32);
	TestEqual(TEXT("Do not inspect stale main bytes"), World.Open(Path, SQLITE_OPEN_READONLY), SQLITE_BUSY);
	if (!TestEqual(TEXT("Reopen existing"), World.Open(Path, SQLITE_OPEN_READWRITE), SQLITE_OK)) return false;
	TestEqual(TEXT("Recover exclusively"), World.Scalar("PRAGMA locking_mode=EXCLUSIVE"), FString(TEXT("exclusive")));
	TestEqual(TEXT("Recover committed row"), World.Scalar("SELECT v FROM state"), FString(TEXT("31")));
	TestEqual(TEXT("World integrity"), World.Scalar("PRAGMA integrity_check"), FString(TEXT("ok")));
	TestEqual(TEXT("Normal close"), World.Close(), SQLITE_OK);
	TestFalse(TEXT("Journal checkpointed and removed"), IFileManager::Get().FileExists(*(Path + TEXT("-wal"))));
	const FString Orphan = Folder.Root / TEXT("orphan.db");
	TestTrue(TEXT("Place unrelated journal"), FFileHelper::SaveStringToFile(TEXT("previous generation"), *(Orphan + TEXT("-journal"))));
	TestEqual(TEXT("Do not adopt a previous journal"), World.Open(Orphan, Create), SQLITE_BUSY);
	TestFalse(TEXT("Refused generation did not create a file"), IFileManager::Get().FileExists(*Orphan));
	return true;
}

#endif
