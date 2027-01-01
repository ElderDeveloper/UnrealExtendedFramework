// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::ImageTests
{
	static bool Create(const FString& Path, const char* Sql)
	{
		sqlite3* Db = nullptr;
		const bool bOK = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
			FileLayer::Name()) == SQLITE_OK && FileLayer::Configure(Db) &&
			sqlite3_exec(Db, Sql, nullptr, nullptr, nullptr) == SQLITE_OK;
		return sqlite3_close_v2(Db) == SQLITE_OK && bOK;
	}

	static bool ReadAndClose(const TSharedPtr<FESQLSession>& Session, int64 Expected, const TCHAR* Sql = TEXT("SELECT value FROM counter"))
	{
		FESQLStatement Read;
		Read.Sql = Sql;
		bool bMatched = false;
		Session->Read(Read, [&](FESQLResult Result)
		{
			bMatched = Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0][0] == FESQLValue::Integer(Expected);
		});
		return Session->Close().IsSuccess() && bMatched;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLInitialImageTest, "UnrealExtendedSQL.Session.InitialImage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLInitialImageTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Image-") + FGuid::NewGuid().ToString());
	if (FPaths::DirectoryExists(Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	using ESQL::ImageTests::Create;
	using ESQL::ImageTests::ReadAndClose;
	FESQLProfile Profile;
	Profile.Id = TEXT("example");
	Profile.InitialImagePath = Root / TEXT("initial.db");
	Profile.CatalogPath = Root / TEXT("catalog.db");
	Profile.InitialSchema = TEXT("CREATE TABLE totals(value INTEGER); INSERT INTO totals SELECT value FROM catalog.settings;"
		"UPDATE counter SET value=value+(SELECT value FROM totals);");
	TArray<uint8> Original, Catalog, Bytes;
	if (!TestTrue(TEXT("Standalone images"),
		Create(Profile.InitialImagePath, "CREATE TABLE counter(value INTEGER); INSERT INTO counter VALUES(9);") &&
		Create(Profile.CatalogPath, "CREATE TABLE settings(value INTEGER); INSERT INTO settings VALUES(3);") &&
		FFileHelper::LoadFileToArray(Original, *Profile.InitialImagePath) && FFileHelper::LoadFileToArray(Catalog, *Profile.CatalogPath)))
		return false;

	TSharedPtr<FESQLSession> First, Second, Restored;
	if (!TestTrue(TEXT("Image and catalog together"), FESQLSession::Open(Profile, First).IsSuccess() && First->HasCatalog()) ||
		!TestTrue(TEXT("Two simultaneous worlds"), FESQLSession::Open(Profile, Second).IsSuccess())) return false;
	FESQLCommand Increment;
	auto& Write = Increment.Statements.AddDefaulted_GetRef();
	Write.Sql = TEXT("UPDATE counter SET value=value+1");
	Write.ExpectedChanges = 1;
	bool bChanged = false, bCopied = false;
	const FString Snapshot = Root / TEXT("progress.db");
	First->Write(Increment, [&](FESQLResult Result) { bChanged = Result.IsSuccess(); });
	First->CopyTo(Snapshot, [&](FESQLResult Result) { bCopied = Result.IsSuccess(); });
	TestTrue(TEXT("Writable main and a standalone snapshot"), ReadAndClose(First, 13) && bChanged && bCopied);
	TestTrue(TEXT("Second world independent"), ReadAndClose(Second, 12));

	FESQLProfile Other = Profile;
	Other.SnapshotPath = Snapshot;
	Other.InitialSchema.Reset();
	TestFalse(TEXT("Cannot mix a snapshot with a seed image"), Other.Validate().IsSuccess());
	Other.InitialImagePath.Reset();
	if (!TestTrue(TEXT("Snapshot still restores"), FESQLSession::Open(Other, Restored).IsSuccess())) return false;
	TestTrue(TEXT("Restore preserves progress"), ReadAndClose(Restored, 13));

	Other = Profile;
	Other.CatalogPath = Profile.InitialImagePath;
	TestFalse(TEXT("Catalog requires a distinct path"), Other.Validate().IsSuccess());
	Other = Profile;
	Other.Role = EESQLRole::Replica;
	TestFalse(TEXT("Replica refused"), Other.Validate().IsSuccess());
	Other = Profile;
	Other.Storage = EESQLStorage::Durable;
	Other.Path = Root / TEXT("world.db");
	TestFalse(TEXT("Durable creation refused"), Other.Validate().IsSuccess());
	Other = Profile;
	Other.bManagedWorld = true;
	TestFalse(TEXT("Managed creation refused"), Other.Validate().IsSuccess());
	Other = Profile;
	Other.InitialImagePath = TEXT("relative.db");
	TestFalse(TEXT("Initial image path must be absolute"), Other.Validate().IsSuccess());

	const auto Refused = [&](EESQLStatus Status)
	{
		TSharedPtr<FESQLSession> Session;
		return FESQLSession::Open(Other, Session).Status == Status && !Session.IsValid();
	};
	Other = Profile;
	Other.InitialSchema += TEXT("INSERT INTO absent VALUES(1);");
	TestTrue(TEXT("Failed schema publishes nothing"), Refused(EESQLStatus::SchemaMismatch));
	Other = Profile;
	Other.InitialSchema.Reset();
	Other.CatalogPath.Reset();
	Other.InitialImagePath = Root / TEXT("missing.db");
	TestTrue(TEXT("No implicit file"), Refused(EESQLStatus::NotFound) && !FPaths::FileExists(Other.InitialImagePath));
	Other.InitialImagePath = Root / TEXT("managed.db");
	TestTrue(TEXT("Managed source refused"), Create(Other.InitialImagePath, "CREATE TABLE esql_meta(id INTEGER);")
		&& Refused(EESQLStatus::InvalidProfile));
	Other.InitialImagePath = Root / TEXT("broken.db");
	TestTrue(TEXT("Broken foreign keys refused"), Create(Other.InitialImagePath,
		"PRAGMA foreign_keys=OFF; CREATE TABLE parent(id INTEGER PRIMARY KEY);"
		"CREATE TABLE child(id INTEGER REFERENCES parent); INSERT INTO child VALUES(7);") && Refused(EESQLStatus::Damaged));
	Other.MaxImageMB = 1;
	Other.InitialImagePath = Root / TEXT("oversized.db");
	TestTrue(TEXT("Size limit enforced before copying"), Create(Other.InitialImagePath,
		"CREATE TABLE payload(value BLOB); INSERT INTO payload VALUES(zeroblob(1048576));") && Refused(EESQLStatus::TooLarge));
	Other.InitialImagePath = Profile.InitialImagePath;
	const FString Journal = Other.InitialImagePath + TEXT("-journal");
	TestTrue(TEXT("No recovery attempted"), FFileHelper::SaveStringToFile(TEXT("pending"), *Journal) &&
		Refused(EESQLStatus::InUse) && FPaths::FileExists(Journal));
	TestTrue(TEXT("Initial bytes unchanged"), FFileHelper::LoadFileToArray(Bytes, *Profile.InitialImagePath) && Bytes == Original);
	TestTrue(TEXT("Catalog bytes unchanged"), FFileHelper::LoadFileToArray(Bytes, *Profile.CatalogPath) && Bytes == Catalog);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCatalogReplacementTest, "UnrealExtendedSQL.Session.CatalogReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCatalogReplacementTest::RunTest(const FString& Parameters)
{
	using ESQL::ImageTests::Create;
	using ESQL::ImageTests::ReadAndClose;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Catalog-") + FGuid::NewGuid().ToString());
	if (FPaths::DirectoryExists(Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	FESQLProfile Reader;
	Reader.Id = TEXT("reader");
	Reader.CatalogPath = Root / TEXT("current.db");
	const FString Next = Root / TEXT("next.db");
	TArray<uint8> Replacement;
	if (!TestTrue(TEXT("Same-sized standalone catalogs"),
		Create(Reader.CatalogPath, "CREATE TABLE settings(value INTEGER); INSERT INTO settings VALUES(11);") &&
		Create(Next, "CREATE TABLE settings(value INTEGER); INSERT INTO settings VALUES(22);") &&
		FFileHelper::LoadFileToArray(Replacement, *Next) && Replacement.Num() >= 100 &&
		IFileManager::Get().FileSize(*Reader.CatalogPath) == Replacement.Num())) return false;

	TSharedPtr<FESQLSession> Earlier, Current, Attempt;
	if (!TestTrue(TEXT("Open earlier catalog"), FESQLSession::Open(Reader, Earlier).IsSuccess())) return false;
	Replacement[0] ^= 1;
	TestTrue(TEXT("Invalid replacement cannot reuse cached data"),
		FFileHelper::SaveArrayToFile(Replacement, *Reader.CatalogPath) &&
		FESQLSession::Open(Reader, Attempt).Status == EESQLStatus::Damaged && !Attempt.IsValid());
	Replacement[0] ^= 1;
	if (!TestTrue(TEXT("Open replacement at the same path"), FFileHelper::SaveArrayToFile(Replacement, *Reader.CatalogPath)
		&& FESQLSession::Open(Reader, Current).IsSuccess())) return false;

	const TCHAR* Query = TEXT("SELECT value FROM catalog.settings");
	TestTrue(TEXT("New session sees replacement"), ReadAndClose(Current, 22, Query));
	FESQLProfile Writer;
	Writer.Id = TEXT("writer");
	Writer.Storage = EESQLStorage::Durable;
	Writer.OpenMode = EESQLOpenMode::OpenExisting;
	Writer.Path = Reader.CatalogPath;
	TestTrue(TEXT("Earlier image still protects the path"), FESQLSession::Open(Writer, Attempt).Status == EESQLStatus::InUse);
	TestTrue(TEXT("Existing session sees original"), ReadAndClose(Earlier, 11, Query));
	TestTrue(TEXT("Last reader releases path"), FESQLSession::Open(Writer, Attempt).IsSuccess());
	if (Attempt) Attempt->Close();
	return true;
}
#endif
