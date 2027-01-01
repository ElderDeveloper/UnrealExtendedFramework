// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && (ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS)

#include "ESQLFileLayer.h"
#if ESQL_WITH_LINUX_VFS
#include "ESQLLinuxStorage.h"
#endif
#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#if ESQL_WITH_CONSOLE_MEMORY
#include "Interfaces/IPluginManager.h"
#endif

namespace ESQL::PortableTests
{
	static FESQLStatement Statement(const TCHAR* Text, int64 Expected = -1)
	{
		FESQLStatement Out;
		Out.Sql = Text;
		Out.ExpectedChanges = Expected;
		return Out;
	}

	static bool Scalar(const FESQLResult& Result, int64 Expected)
	{
		return Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 1 &&
			Result.Rows[0][0] == FESQLValue::Integer(Expected);
	}

#if !ESQL_WITH_CONSOLE_MEMORY
	static FString Scratch()
	{
#if ESQL_WITH_LINUX_VFS
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("automation") /
			(TEXT("esql-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower()));
#else
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") /
			(TEXT("ESQL-") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
#endif
	}

	// A standalone two-page database. No native file backend or sqlite3_serialize symbol needed.
	// Python 3.11+: import sqlite3, zlib, base64
	// db = sqlite3.connect(':memory:')
	// db.executescript('PRAGMA page_size=512; CREATE TABLE goods(id INTEGER PRIMARY KEY, price INTEGER); INSERT INTO goods VALUES(1,37);')
	// print(base64.b64encode(zlib.compress(db.serialize(), 9)).decode())
	static bool CatalogBytes(TArray<uint8>& Image)
	{
		const FString Encoded = TEXT("eNoLDvTJLElVSMsvyk0sUTBmYGJgZGRwUFBggAAmBgRgBGIWND5RgBekmHE9AxCNAsqAPyObuLg4Y31J")
			TEXT("YlJOanp+fkoxmGByDnJ1DHFVCHF08nFVAAtpZKYoePqFuLq7BikEBHn6OgZFKni7RuooFBRlJqfCpDQhcfOLAYhGwYgCLIzMDIyqAKMQIVY=");
		TArray<uint8> Packed;
		Image.SetNumUninitialized(1024);
		return FBase64::Decode(Encoded, Packed)
			&& FCompression::UncompressMemory(NAME_Zlib, Image.GetData(), Image.Num(), Packed.GetData(), Packed.Num());
	}
#endif
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPortableMemoryTest, "UnrealExtendedSQL.Portable.Memory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPortableMemoryTest::RunTest(const FString&)
{
	using namespace ESQL::PortableTests;
	FESQLProfile Profile;
	Profile.Id = TEXT("portable");
	Profile.InitialSchema = TEXT("CREATE TABLE bag(id INTEGER PRIMARY KEY, amount INTEGER) STRICT; INSERT INTO bag VALUES(1,10);");
	const auto* DefaultVfs = sqlite3_vfs_find(nullptr);
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("Memory authority supported"), Profile.CheckSupport().IsSuccess()) ||
		!TestTrue(TEXT("Open memory authority"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	const auto* Layer = sqlite3_vfs_find(ESQL::FileLayer::Name());
	TestTrue(TEXT("Memory backend registered"), Layer && UESQLSubsystem::SupportsSQLMemorySessions());
	TestTrue(TEXT("Opening a session preserves the engine default"), DefaultVfs == sqlite3_vfs_find(nullptr));
#if ESQL_WITH_LINUX_VFS
	TestTrue(TEXT("Linux server native storage preserves the engine VFS"), DefaultVfs && Layer != DefaultVfs &&
		UESQLSubsystem::SupportsSQLNativeFiles());
#elif ESQL_WITH_MEMORY_VFS
	TestTrue(TEXT("Memory backend cannot become the default"), DefaultVfs && Layer != DefaultVfs);
	TestFalse(TEXT("No native storage"), UESQLSubsystem::SupportsSQLNativeFiles());
#else
	TestTrue(TEXT("Windows native storage available"), UESQLSubsystem::SupportsSQLNativeFiles());
#endif
	TestFalse(TEXT("Ordinary memory has no managed identity"), World->IsManagedAuthority());
	TestTrue(TEXT("Supply the gameplay clock"), World->SetWorldTimeUs(1234567));

	FESQLCommand Spend;
	Spend.Statements.Add(Statement(TEXT("UPDATE bag SET amount=amount-2 WHERE id=1"), 1));
	FESQLCommand Refused = Spend;
	Refused.Statements.Add(Statement(TEXT("UPDATE bag SET amount=0 WHERE id=2"), 1));
	TArray<FESQLResult> Replies;
	auto Capture = [&Replies](FESQLResult Result) { Replies.Add(MoveTemp(Result)); };
	World->Write(Spend, Capture);
	World->Write(Refused, Capture);
	World->Read(Statement(TEXT("SELECT amount FROM bag WHERE id=1")), Capture);
	World->Read(Statement(TEXT("SELECT esql_now_us()=1234567 AND sqrt(81)=9 AND pow(2,3)=8 AND length(randomblob(4))=4 ")
		TEXT("AND upper('a\u00e9')='A\u00e9' AND lower('A\u00c9')='a\u00c9' AND 'AbC' LIKE 'a%' AND '\u00e9' NOT LIKE '\u00c9'")), Capture);
	TestTrue(TEXT("Drain authority"), World->Close().IsSuccess());
	if (!TestEqual(TEXT("One reply per request"), Replies.Num(), 4)) return false;
	TestTrue(TEXT("Only the first debit commits"), Replies[0].IsSuccess() && Replies[0].Changes == 1 &&
		Replies[1].Status == EESQLStatus::Refused && Scalar(Replies[2], 8) && Replies[2].Revision == 1);
	TestTrue(TEXT("Clock, math, random bytes and ASCII case rules"), Scalar(Replies[3], 1));

	Profile.Role = EESQLRole::Replica;
	TSharedPtr<FESQLSession> Guest;
	if (!TestTrue(TEXT("Memory replica supported"), Profile.CheckSupport().IsSuccess()) ||
		!TestTrue(TEXT("Open replica"), FESQLSession::Open(Profile, Guest).IsSuccess())) return false;
	Replies.Reset();
	TestTrue(TEXT("Replica refuses ordinary writes immediately"), Guest->Write(Spend, Capture) == 0);
	Guest->Read(Statement(TEXT("SELECT amount FROM bag WHERE id=1")), Capture);
	TestTrue(TEXT("Drain replica"), Guest->Close().IsSuccess());
	TestTrue(TEXT("Guest sees only its own seed"), Replies.Num() == 2 && Replies[0].Status == EESQLStatus::AccessDenied &&
		Scalar(Replies[1], 10));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPortableCatalogTest, "UnrealExtendedSQL.Portable.Catalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPortableCatalogTest::RunTest(const FString&)
{
	using namespace ESQL::PortableTests;
#if !ESQL_WITH_CONSOLE_MEMORY
	const FString Root = Scratch();
	if (!TestTrue(TEXT("Create catalog scratch directory"), IFileManager::Get().MakeDirectory(*Root, true))) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	TArray<uint8> Image;
	if (!TestTrue(TEXT("Decode fixture"), CatalogBytes(Image))) return false;
#endif
	FESQLProfile Reader;
	Reader.Id = TEXT("goods");
	Reader.Storage = EESQLStorage::Image;
	Reader.OpenMode = EESQLOpenMode::ReadOnly;
	Reader.Role = EESQLRole::Catalog;
	// Pass -ESQLPortableCatalog=<absolute UFS path> to exercise the staged goods fixture in a cooked game.
	if (FParse::Value(FCommandLine::Get(), TEXT("ESQLPortableCatalog="), Reader.Path))
	{
		AddInfo(TEXT("Using the catalog supplied by -ESQLPortableCatalog."));
	}
	else
	{
#if ESQL_WITH_CONSOLE_MEMORY
		const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
		if (!TestTrue(TEXT("Find the SQL plugin for the staged fixture"), Plugin.IsValid())) return false;
		Reader.Path = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Tests/Fixtures/goods.db"));
		AddInfo(TEXT("Using the console UFS fixture staged with UnrealExtendedSQL."));
#else
		AddInfo(TEXT("Using the local Saved fixture. Staged catalog loading is untested."));
		Reader.Path = Root / TEXT("goods.db");
		if (!TestTrue(TEXT("Write local fixture"), FFileHelper::SaveArrayToFile(Image, *Reader.Path))) return false;
#endif
	}
	TSharedPtr<FESQLSession> Catalog;
	if (!TestTrue(TEXT("Catalog supported"), Reader.CheckSupport().IsSuccess()) ||
		!TestTrue(TEXT("Open immutable catalog"), FESQLSession::Open(Reader, Catalog).IsSuccess())) return false;
	FESQLCommand Change;
	Change.Statements.Add(Statement(TEXT("UPDATE goods SET price=0")));
	TArray<FESQLResult> Replies;
	auto Capture = [&Replies](FESQLResult Result) { Replies.Add(MoveTemp(Result)); };
	Catalog->Write(Change, Capture);
	Catalog->Read(Statement(TEXT("SELECT price FROM goods WHERE id=1")), Capture);
	TestTrue(TEXT("Drain catalog"), Catalog->Close().IsSuccess());
	TestTrue(TEXT("Standalone catalog is read-only"), Replies.Num() == 2 &&
		Replies[0].Status == EESQLStatus::AccessDenied && Scalar(Replies[1], 37));

	FESQLProfile Profile;
	Profile.Id = TEXT("shop");
	Profile.CatalogPath = Reader.Path;
	Profile.InitialSchema = TEXT("CREATE TABLE orders(total INTEGER) STRICT");
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("Attached catalog supported"), Profile.CheckSupport().IsSuccess()) ||
		!TestTrue(TEXT("Attach catalog"), FESQLSession::Open(Profile, World).IsSuccess() && World->HasCatalog())) return false;
	Replies.Reset();
	Change.Statements[0].Sql = TEXT("UPDATE catalog.goods SET price=0");
	World->Write(Change, Capture);
	FESQLCommand Buy;
	Buy.Statements.Add(Statement(TEXT("INSERT INTO orders SELECT price*2 FROM catalog.goods WHERE id=1"), 1));
	World->Write(Buy, Capture);
	World->Read(Statement(TEXT("SELECT total FROM orders")), Capture);
	TestTrue(TEXT("Drain attached world"), World->Close().IsSuccess());
	TestTrue(TEXT("Only the world is writable"), Replies.Num() == 3 && Replies[0].Status == EESQLStatus::AccessDenied &&
		Replies[1].IsSuccess() && Scalar(Replies[2], 74));

	// A normal write also goes through the command authorizer. Initial schema SQL
	// reaches SQLite directly, so this catches a missing SQLITE_DESERIALIZE_READONLY.
	FESQLProfile Attempt = Profile;
	Attempt.InitialSchema = TEXT("UPDATE catalog.goods SET price=0 WHERE id=1");
	TSharedPtr<FESQLSession> Failed;
	const auto Denied = FESQLSession::Open(Attempt, Failed);
	if (!TestTrue(TEXT("SQLite itself refuses catalog writes"), !Failed &&
		Denied.Status == EESQLStatus::SchemaMismatch && (Denied.SQLiteCode & 255) == SQLITE_READONLY)) return false;

#if !ESQL_WITH_CONSOLE_MEMORY
	Reader.Path = Root / TEXT("invalid.db");
	Image[18] = Image[19] = 2;
	TestTrue(TEXT("A WAL header is not a standalone catalog"), FFileHelper::SaveArrayToFile(Image, *Reader.Path) &&
		FESQLSession::Open(Reader, Failed).Status == EESQLStatus::Damaged && !Failed);
	Profile.CatalogPath = Reader.Path;
	Profile.MaxImageMB = 1;
	Image.SetNumZeroed(1024 * 1024 + 1);
	TestTrue(TEXT("Enforce the attachment byte limit before loading"), FFileHelper::SaveArrayToFile(Image, *Reader.Path) &&
		FESQLSession::Open(Profile, Failed).Status == EESQLStatus::TooLarge && !Failed);
#endif
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPortableNativeBoundaryTest, "UnrealExtendedSQL.Portable.NativeBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLPortableNativeBoundaryTest::RunTest(const FString&)
{
	using namespace ESQL::PortableTests;
#if ESQL_WITH_CONSOLE_MEMORY
	// A syntactically valid path only. Every storage call must fail before it can touch the filesystem.
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() /
		(TEXT("ESQL-NoStorage-") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
#else
	const FString Root = Scratch();
#if ESQL_WITH_LINUX_VFS
	ESQL::LinuxFiles::FDescriptor Directory(ESQL::LinuxFiles::Directory(TCHAR_TO_UTF8(*Root), true));
	if (!TestTrue(TEXT("Create server probe directory"), Directory.Get() >= 0)) return false;
#else
	if (!TestTrue(TEXT("Create native probe directory"), IFileManager::Get().MakeDirectory(*Root, true))) return false;
#endif
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
#endif
	const FString Copy = Root / TEXT("snapshot.db");
	FESQLProfile Memory;
	Memory.Id = TEXT("native_probe");
	Memory.InitialSchema = TEXT("CREATE TABLE probe(n INTEGER); INSERT INTO probe VALUES(23);");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open copy source"), FESQLSession::Open(Memory, Session).IsSuccess())) return false;
	int32 Collected = 0;
	const auto Collector = Session->OnCollect().AddLambda([&Collected](FESQLCommand&) { ++Collected; });
	TArray<FESQLResult> Replies;
	const int64 Ticket = Session->CopyTo(Copy, [&Replies](FESQLResult Result) { Replies.Add(MoveTemp(Result)); });
#if !ESQL_WITH_WIN32_VFS && !ESQL_WITH_LINUX_VFS
	FESQLSlot Slot;
	Slot.Directory = Root / TEXT("slot");
	Slot.bSQLOnly = true;
	FESQLGeneration Latest;
	TestTrue(TEXT("Direct slot reads unsupported"), Slot.Latest(Latest).Status == EESQLStatus::Unsupported);
	TestTrue(TEXT("Direct slot pruning unsupported"), Slot.Prune().Status == EESQLStatus::Unsupported);
	TestTrue(TEXT("Direct slot deletion unsupported"), Slot.Delete().Status == EESQLStatus::Unsupported);
	int32 SlotReplies = 0, PairedReplies = 0, DeniedReplies = 0, ReportReplies = 0, MetadataReplies = 0;
	const int64 Save = Session->SaveSlot(Slot, {}, [&](FESQLResult Result, FESQLGeneration)
	{
		++SlotReplies;
		TestTrue(TEXT("SQL-only slot unsupported"), Result.Status == EESQLStatus::Unsupported);
	});
	Slot.bSQLOnly = false;
	const int64 Paired = Session->SaveGameSlot(Slot, nullptr, [&](FESQLResult Result, FESQLGeneration)
	{
		++PairedReplies;
		TestTrue(TEXT("Paired slot refused before serialization"), Result.Status == EESQLStatus::Unsupported);
	});
	const int64 DeniedReport = Session->Report([&](FESQLResult Result, FString)
	{
		++DeniedReplies;
		TestTrue(TEXT("Report policy takes precedence"), Result.Status == EESQLStatus::AccessDenied);
	}, true);
	Session->SetReportPolicy([](EESQLReportSource, bool) { return true; });
	const int64 Report = Session->Report([&](FESQLResult Result, FString)
	{
		++ReportReplies;
		TestTrue(TEXT("World report unsupported"), Result.Status == EESQLStatus::Unsupported);
	}, true);
	const int64 Metadata = Session->Report([&](FESQLResult Result, FString)
	{
		++MetadataReplies;
		TestTrue(TEXT("Metadata report unsupported"), Result.Status == EESQLStatus::Unsupported);
	}, false);
	const auto RepliedOnce = [&]()
	{
		return Replies.Num() == 1 && Replies[0].Status == EESQLStatus::Unsupported && SlotReplies == 1 &&
			PairedReplies == 1 && DeniedReplies == 1 && ReportReplies == 1 && MetadataReplies == 1;
	};
	TestTrue(TEXT("Native operations fail synchronously before collection or queueing"),
		!Ticket && !Save && !Paired && !DeniedReport && !Report && !Metadata &&
		!Collected && !Session->NumPending() && RepliedOnce());
#endif
	Session->OnCollect().Remove(Collector);
	TestTrue(TEXT("Close copy source"), Session->Close().IsSuccess());
#if ESQL_WITH_LINUX_VFS
	int64 Size;
	TestTrue(TEXT("Server published a standalone snapshot"), Ticket > 0 && Collected == 1 &&
		Replies.Num() == 1 && Replies[0].IsSuccess() && ESQL::LinuxStorage::Size(Copy, Size) && Size >= 100);
#elif ESQL_WITH_WIN32_VFS
	TestTrue(TEXT("Windows can publish a standalone snapshot"), Ticket > 0 && Collected == 1 &&
		Replies.Num() == 1 && Replies[0].IsSuccess() && FPaths::FileExists(Copy));
#else
	TestTrue(TEXT("Unsupported operations never reply twice"), RepliedOnce());
	// Even a caller bypassing profile validation must not get a native handle through the memory VFS.
	sqlite3* Db = nullptr;
	const int Code = sqlite3_open_v2(TCHAR_TO_UTF8(*Copy), &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, ESQL::FileLayer::Name());
	sqlite3_close_v2(Db);
	TestEqual(TEXT("Memory VFS refuses native SQLite creation"), Code, SQLITE_CANTOPEN);
	// A named open may stop at xFullPathname. SQLite can also request an unnamed temporary file.
	auto* Vfs = sqlite3_vfs_find(ESQL::FileLayer::Name());
	if (!TestTrue(TEXT("Memory VFS file layout"), Vfs && Vfs->xOpen && Vfs->szOsFile == int(sizeof(sqlite3_file)))) return false;
	const sqlite3_io_methods Prior{};
	sqlite3_file Temp{&Prior};
	const int Flags = SQLITE_OPEN_TEMP_DB | SQLITE_OPEN_CREATE | SQLITE_OPEN_READWRITE | SQLITE_OPEN_DELETEONCLOSE;
	TestTrue(TEXT("Temporary spills fail without installing file methods"),
		Vfs->xOpen(Vfs, nullptr, &Temp, Flags, nullptr) == SQLITE_CANTOPEN && !Temp.pMethods);
#if ESQL_WITH_CONSOLE_MEMORY
	// Check a short request and one spanning multiple seed buffers without overwriting the caller's bounds.
	if (!TestTrue(TEXT("Console random provider installed"), Vfs->xRandomness != nullptr)) return false;
	for (const int Size : {1, 8, 32, 65})
	{
		char Bytes[67]{};
		Bytes[0] = Bytes[Size + 1] = 42;
		TestTrue(TEXT("Console random fill respects request bounds"),
			Vfs->xRandomness(Vfs, Size, Bytes + 1) == Size && Bytes[0] == 42 && Bytes[Size + 1] == 42);
	}
#endif
#endif

	auto CheckNative = [this](const TCHAR* Label, const FESQLProfile& Profile)
	{
		TSharedPtr<FESQLSession> Opened;
		const auto Support = Profile.CheckSupport();
		const auto Result = FESQLSession::Open(Profile, Opened);
#if ESQL_WITH_WIN32_VFS || ESQL_WITH_LINUX_VFS
		if (!TestTrue(Label, Support.IsSuccess() && Result.IsSuccess() && Opened)) return;
		FESQLResult Read;
		Opened->Read(Statement(TEXT("SELECT n FROM probe")), [&Read](FESQLResult Answer) { Read = MoveTemp(Answer); });
#if ESQL_WITH_LINUX_VFS
		TestTrue(TEXT("Linux server native readback"), Opened->Close().IsSuccess() && Scalar(Read, 23));
#else
		TestTrue(TEXT("Windows native readback"), Opened->Close().IsSuccess() && Scalar(Read, 23));
#endif
#else
		TestTrue(Label, Support.Status == EESQLStatus::Unsupported && Result.Status == EESQLStatus::Unsupported && !Opened);
#endif
	};
	FESQLProfile Native = Memory;
	Native.Storage = EESQLStorage::Durable;
	Native.Path = Root / TEXT("world.db");
	CheckNative(TEXT("Create durable world"), Native);
#if ESQL_WITH_WIN32_VFS || ESQL_WITH_LINUX_VFS
	TSharedPtr<FESQLSession> Duplicate;
	TestTrue(TEXT("Create refuses an existing world"), FESQLSession::Open(Native, Duplicate).Status == EESQLStatus::InUse && !Duplicate);
#endif
	Native.InitialSchema.Reset();
	Native.OpenMode = EESQLOpenMode::OpenExisting;
	CheckNative(TEXT("Reopen durable world"), Native);
	Native.Storage = EESQLStorage::Image;
	Native.Role = EESQLRole::Inspector;
	Native.OpenMode = EESQLOpenMode::ReadOnly;
	Native.Path = Copy;
	CheckNative(TEXT("Inspect native snapshot"), Native);
	Memory.InitialSchema.Reset();
	Memory.SnapshotPath = Copy;
	CheckNative(TEXT("Restore memory from snapshot"), Memory);
	Memory.SnapshotPath.Reset();
	Memory.InitialImagePath = Copy;
	CheckNative(TEXT("Seed memory from initial image"), Memory);
#if ESQL_WITH_MEMORY_VFS
	Memory.InitialImagePath.Reset();
#if !ESQL_WITH_LINUX_VFS
	Memory.bManagedWorld = true;
	CheckNative(TEXT("Managed memory worlds still require native storage"), Memory);
	Memory.bManagedWorld = false;
	Memory.RequiredWorldVersion = 1;
	CheckNative(TEXT("Versioned memory requires native support"), Memory);
	Memory.RequiredWorldVersion = 0;
#endif
	Memory.InitialSchema = TEXT("ATTACH ':memory:' AS extra");
	TSharedPtr<FESQLSession> Extra;
	const auto Denied = FESQLSession::Open(Memory, Extra);
	TestTrue(TEXT("Schema cannot select another database or VFS"), !Extra &&
		Denied.Status == EESQLStatus::SchemaMismatch && Denied.SQLiteCode == SQLITE_AUTH);
#endif

	Native.Path.Reset();
	TSharedPtr<FESQLSession> Invalid;
	TestTrue(TEXT("Invalid profiles fail validation before the platform check"),
		Native.CheckSupport().Status == EESQLStatus::InvalidProfile &&
		FESQLSession::Open(Native, Invalid).Status == EESQLStatus::InvalidProfile && !Invalid);
#if !ESQL_WITH_WIN32_VFS && !ESQL_WITH_LINUX_VFS && !ESQL_WITH_CONSOLE_MEMORY
	TArray<FString> Leftovers;
	IFileManager::Get().FindFiles(Leftovers, *(Root / TEXT("*")), true, true);
	TestTrue(TEXT("Native probes leave no artifacts"), Leftovers.IsEmpty());
#endif
	return !HasAnyErrors();
}

#endif
