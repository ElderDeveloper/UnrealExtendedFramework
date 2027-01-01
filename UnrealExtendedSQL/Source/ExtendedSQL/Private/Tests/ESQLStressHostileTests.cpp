// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPersistence.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "ESQLSession.h"
#include "ESQLSlot.h"
#include "ESQLStorageInternal.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::StressHostile
{
	using Library = UESQLPersistenceLibrary;

	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Hostile-") + FGuid::NewGuid().ToString());
		const bool bReady = IFileManager::Get().MakeDirectory(*(Root / TEXT("saves")), true) && FileLayer::Register();
		int32 Seed = 20261223, Scale = 1, Files = 0;
		FESQLWorldPlan Plan;
		TArray<FESQLPlayerTable> Tables = {{TEXT("pilot"), TEXT("id"), {TEXT("level"), TEXT("note")}}, {TEXT("bag"), TEXT("player"), {TEXT("slot"), TEXT("item")}}};
		FString World, Profile;

		FFixture()
		{
			FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
			FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
			Plan.ProfileId = TEXT("guest");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL,note TEXT) STRICT;")
				TEXT("CREATE TABLE bag(player TEXT NOT NULL REFERENCES pilot(id),slot INTEGER NOT NULL,item TEXT CHECK(item IS NULL OR json_valid(item)),")
				TEXT("PRIMARY KEY(player,slot)) STRICT; CREATE INDEX bag_item ON bag(item);");
			Release.WorldSeed = TEXT("INSERT INTO pilot VALUES('ada',3,'x'),('bo',4,NULL) ON CONFLICT(id) DO NOTHING;")
				TEXT("INSERT INTO bag WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<60) SELECT 'ada',x,json_array('item',x) FROM c WHERE true ON CONFLICT DO NOTHING;");
		}
		~FFixture() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		bool Create()
		{
			World = Root / TEXT("clean.save");
			Profile = Root / TEXT("clean.profile");
			FESQLUpgradeReport Report;
			FString Error;
			int64 Rows = 0;
			return bReady && FESQLWorld::Prepare(Plan, {}, World, Report).IsSuccess() &&
				Library::ExportSQLPlayerProfile(Plan, World, Profile, TEXT("ada"), Tables, Rows, Error) && Rows == 61;
		}
		FString Next() { return Root / FString::Printf(TEXT("out_%d.db"), ++Files); }

		/** A stranger has a normal SQLite and no reason to follow our rules. */
		static bool Edit(const FString& Path, const FString& Sql, FString* Error = nullptr)
		{
			sqlite3* Db = nullptr;
			char* Message = nullptr;
			ON_SCOPE_EXIT { sqlite3_free(Message); sqlite3_close_v2(Db); };
			const bool bDone = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, FileLayer::Name()) == SQLITE_OK &&
				sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, &Message) == SQLITE_OK;
			if (Error && Message) *Error = UTF8_TO_TCHAR(Message);
			return bDone;
		}
		static FString Ask(const FString& Path, const FString& Sql)
		{
			sqlite3* Db = nullptr;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); sqlite3_close_v2(Db); };
			return sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READONLY, FileLayer::Name()) == SQLITE_OK &&
				sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr) == SQLITE_OK && sqlite3_step(Stmt) == SQLITE_ROW ?
				FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(sqlite3_column_text(Stmt, 0)))) : FString(TEXT("unreadable"));
		}
		static bool Healthy(const FString& Path)
		{
			return Ask(Path, TEXT("SELECT (SELECT integrity_check FROM pragma_integrity_check)='ok' AND NOT EXISTS(SELECT 1 FROM pragma_foreign_key_check)")) == TEXT("1");
		}
	};

	/** Memory and VM steps SQLite spends on every connection opened meanwhile. */
	struct FCost
	{
		static inline int64 Steps = 0;
		static int Attach(sqlite3* Db, char**, const sqlite3_api_routines*)
		{
			// The plugin may install its own budget on top. It then replaces this counter and is bounded itself.
			sqlite3_progress_handler(Db, 1000, [](void*) -> int { Steps += 1000; return 0; }, nullptr);
			return SQLITE_OK;
		}
		using FEntry = void (*)();
		static FEntry Entry()
		{
			void* Address = reinterpret_cast<void*>(&Attach);
			return reinterpret_cast<FEntry>(Address);
		}
		const int64 Base = sqlite3_memory_used();
		FCost()
		{
			Steps = 0;
			sqlite3_memory_highwater(1);
			sqlite3_auto_extension(Entry());
		}
		~FCost() { sqlite3_cancel_auto_extension(Entry()); }
		int64 PeakMB() const { return (sqlite3_memory_highwater(0) - Base) >> 20; }
	};

	/** Replace one stored definition without touching its pages. */
	static FString Redefine(const TCHAR* Table, const FString& Sql)
	{
		return FString::Printf(TEXT("PRAGMA writable_schema=ON; UPDATE sqlite_schema SET sql='%s' WHERE type='table' AND name='%s';"),
			*Sql.Replace(TEXT("'"), TEXT("''")), Table);
	}

	/** Keep the name and let a query answer for it. */
	static FString Impersonate(const TCHAR* Table, const FString& Query)
	{
		return FString::Printf(TEXT("PRAGMA foreign_keys=OFF; DROP TABLE \"%s\"; PRAGMA writable_schema=ON; ")
			TEXT("INSERT INTO sqlite_schema VALUES('table','%s','%s',0,'CREATE VIEW \"%s\" AS %s');"), Table, Table, Table, Table, *Query.Replace(TEXT("'"), TEXT("''")));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostileWorldsTest, "UnrealExtendedSQL.Stress.Hostile.Worlds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A folder of saves from strangers. Each is refused, and refusing it costs neither the memory nor the time it asked for. */
bool FESQLStressHostileWorldsTest::RunTest(const FString&)
{
	using namespace ESQL::StressHostile;
	FFixture Files;
	if (!TestTrue(TEXT("Clean world and profile"), Files.Create())) return false;
	const FString Pilot = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL,note TEXT%s) STRICT");
	// Three thousand additions per row, in groups because SQLite limits the depth of an expression.
	FString Group = TEXT("(level"), Many;
	for (int32 I = 0; I < 60; ++I) Group += TEXT("+level");
	for (int32 I = 0; I < 50; ++I) Many += TEXT("+") + Group + TEXT(")");
	const FString Numbers = TEXT("WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<%d) ");
	struct FAttack { const TCHAR* Name; FString Sql; };
	const FAttack Attacks[] = {
		{TEXT("huge value in a check"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), TEXT(",CHECK(length(hex(zeroblob(60000000)))>0)")))},
		{TEXT("huge value in a generated column"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), TEXT(",g TEXT NOT NULL AS (hex(zeroblob(60000000+level)))")))},
		{TEXT("many huge arguments"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"),
			TEXT(",CHECK(max(hex(zeroblob(20000000)),hex(zeroblob(20000001)),hex(zeroblob(20000002)),hex(zeroblob(20000003)))>'')")))},
		{TEXT("huge separator"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), TEXT(",CHECK(length(concat_ws(hex(zeroblob(20000000)),1,2,3))>0)")))},
		{TEXT("endless arithmetic per row"), FString::Printf(TEXT("INSERT INTO pilot ")) + Numbers.Replace(TEXT("%d"), TEXT("40000")) +
			TEXT("SELECT 'p'||x,x,NULL FROM c;") + Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), *(TEXT(",CHECK(level") + Many + TEXT(">0)"))))},
		{TEXT("view stored as a table"), Impersonate(TEXT("bag"), Numbers.Replace(TEXT("%d"), TEXT("150000")) + TEXT("SELECT 'ada' AS player,x AS slot,NULL AS item FROM c"))},
		{TEXT("view in place of a table"), TEXT("DROP TABLE bag; CREATE VIEW bag AS SELECT 'ada' AS player,1 AS slot,NULL AS item;")},
		{TEXT("view in place of the identity"), TEXT("DROP TABLE esql_meta; CREATE VIEW esql_meta AS ")
			TEXT("SELECT 1 AS id,'guest' AS profile,'0123456789abcdef0123456789abcdef' AS world_id,5 AS revision,0 AS clock,'' AS catalog_hash,9 AS epoch;")},
		{TEXT("missing table"), TEXT("DROP TABLE bag;")},
		{TEXT("virtual table in place of a table"), TEXT("DROP TABLE bag; CREATE VIRTUAL TABLE bag USING fts5(player,slot,item); INSERT INTO bag VALUES('ada',1,NULL);")},
		{TEXT("spatial index in place of a table"), TEXT("DROP TABLE bag; CREATE VIRTUAL TABLE bag USING rtree(slot,a,b);")},
		{TEXT("table of an unknown release"), TEXT("CREATE TABLE extra(a); INSERT INTO extra VALUES(1);")},
		{TEXT("deep JSON"), TEXT("PRAGMA ignore_check_constraints=ON; UPDATE bag SET item=printf('%.*c',200000,'[')||printf('%.*c',200000,']') WHERE slot=1;")},
		{TEXT("wrong types"), TEXT("CREATE TABLE loose AS SELECT * FROM pilot; UPDATE loose SET level='many'; DROP TABLE loose; PRAGMA writable_schema=ON;")
			TEXT("UPDATE sqlite_schema SET sql='CREATE TABLE pilot(id TEXT PRIMARY KEY,level TEXT NOT NULL,note TEXT)' WHERE name='pilot';")},
	};
	int32 Index = 0;
	for (const auto& Attack : Attacks)
	{
		const FString Path = Files.Root / TEXT("saves") / FString::Printf(TEXT("hostile_%02d.db"), Index++);
		FString Error;
		const FString Where = FString(Attack.Name) + TEXT(". ");
		if (!TestTrue(Where + TEXT("Copy"), IFileManager::Get().Copy(*Path, *Files.World) == COPY_OK) ||
			!TestTrue(Where + TEXT("Prepare the attack. ") + Error, Files.Edit(Path, Attack.Sql, &Error))) { AddError(Error); continue; }
		if (FCString::Strcmp(Attack.Name, TEXT("wrong types")) == 0) Files.Edit(Path, TEXT("UPDATE pilot SET level='many'"));
		const FString Out = Files.Next();
		FESQLUpgradeReport Report;
		FCost Cost;
		const auto Result = FESQLWorld::Prepare(Files.Plan, Path, Out, Report);
		TestTrue(Where + TEXT("Refused"), !Result.IsSuccess() && !FPaths::FileExists(Out));
		TestTrue(Where + FString::Printf(TEXT("SQLite held %lld MB for a file of %lld KB"), Cost.PeakMB(), IFileManager::Get().FileSize(*Path) / 1024), Cost.PeakMB() < 40);
		TestTrue(Where + FString::Printf(TEXT("%lld VM steps"), FCost::Steps), FCost::Steps < 100000000);
	}
	// Objects that only this file has are not copied. The prepared world is built from the release alone.
	const FString Extra = Files.Root / TEXT("extra.save"), Rebuilt = Files.Next(), Reference = Files.Next();
	FESQLUpgradeReport Meta;
	IFileManager::Get().Copy(*Extra, *Files.World);
	if (!TestTrue(TEXT("Extra objects"), Files.Edit(Extra, TEXT("CREATE TRIGGER evil AFTER INSERT ON bag BEGIN DELETE FROM bag; END; ")
			TEXT("CREATE VIEW spy AS SELECT * FROM pilot; CREATE INDEX heavy ON pilot(level,note);"))) ||
		!TestTrue(TEXT("Prepare a save with extra objects"), FESQLWorld::Prepare(Files.Plan, Extra, Rebuilt, Meta).IsSuccess() &&
			FESQLWorld::Prepare(Files.Plan, Files.World, Reference, Meta).IsSuccess())) return false;
	const FString Objects = TEXT("SELECT group_concat(type||name||coalesce(sql,''),'|') FROM (SELECT * FROM sqlite_schema ORDER BY name)");
	TestTrue(TEXT("No extra object survives, every row does"), Files.Ask(Rebuilt, Objects).Equals(Files.Ask(Reference, Objects), ESearchCase::CaseSensitive) &&
		Files.Ask(Rebuilt, TEXT("SELECT count(*) FROM bag")) == TEXT("60"));

	// An archive check walks the same folder and has to name every one of them.
	IFileManager::Get().Copy(*(Files.Root / TEXT("saves/zz_clean.db")), *Files.World);
	TArray<FESQLSaveCheck> Checks;
	FString Error;
	Library::CheckSQLSaveArchive(Files.Plan, Files.Root / TEXT("saves"), Checks, Error);
	int32 Passed = 0;
	for (const auto& Check : Checks) Passed += Check.bPassed;
	return TestTrue(FString::Printf(TEXT("Archive: %d of %d saves pass"), Passed, Checks.Num()), Checks.Num() == Index + 1 && Passed == 1 && Checks.Last().bPassed);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostileProfilesTest, "UnrealExtendedSQL.Stress.Hostile.Profiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** The same for the small file a guest carries from host to host. */
bool FESQLStressHostileProfilesTest::RunTest(const FString&)
{
	using namespace ESQL::StressHostile;
	FFixture Files;
	if (!TestTrue(TEXT("Clean world and profile"), Files.Create())) return false;
	const FString Pilot = TEXT("CREATE TABLE \"pilot\"(\"id\" ANY,\"level\" ANY,\"note\" ANY%s) STRICT");
	struct FAttack { const TCHAR* Name; FString Sql; };
	const FAttack Attacks[] = {
		{TEXT("huge value in a check"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), TEXT(",CHECK(length(hex(zeroblob(60000000)))>0)")))},
		{TEXT("huge value in a generated column"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), TEXT(",g TEXT NOT NULL AS (hex(zeroblob(60000000+level)))")))},
		{TEXT("view in place of a table"), Impersonate(TEXT("pilot"), TEXT("SELECT 'ada' AS id,99 AS level,NULL AS note"))},
		{TEXT("view in place of the header"), Impersonate(TEXT("esql_profile"), TEXT("SELECT 'guest' AS profile,'ada' AS player,'' AS releases"))},
		{TEXT("trigger"), TEXT("CREATE TRIGGER t AFTER INSERT ON pilot BEGIN DELETE FROM pilot; END;")},
		{TEXT("index"), TEXT("CREATE INDEX i ON pilot(length(hex(zeroblob(30000000))));")},
		{TEXT("foreign rows"), TEXT("INSERT INTO bag VALUES('bo',1,NULL);")},
		{TEXT("second header row"), TEXT("INSERT INTO esql_profile SELECT * FROM esql_profile;")},
		{TEXT("deep JSON"), TEXT("UPDATE bag SET item=printf('%.*c',200000,'[')||printf('%.*c',200000,']') WHERE slot=1;")},
		{TEXT("wrong type"), TEXT("UPDATE pilot SET level='many';")},
		{TEXT("missing value"), TEXT("UPDATE pilot SET level=NULL;")},
		{TEXT("double key"), TEXT("INSERT INTO bag SELECT * FROM bag WHERE slot=1;")},
		{TEXT("other player"), TEXT("UPDATE esql_profile SET player='bo';")},
	};
	for (const auto& Attack : Attacks)
	{
		const FString Path = Files.Next() + TEXT(".profile");
		const FString Where = FString(Attack.Name) + TEXT(". ");
		FString Error;
		if (!TestTrue(Where + TEXT("Copy"), IFileManager::Get().Copy(*Path, *Files.Profile) == COPY_OK) ||
			!TestTrue(Where + TEXT("Prepare the attack"), Files.Edit(Path, Attack.Sql, &Error))) { AddError(Error); continue; }
		FESQLUpgradeReport Report;
		int64 Rows = 0;
		const FString Out = Files.Next();
		FCost Cost;
		const bool bImported = Library::ImportSQLPlayerProfile(Files.Plan, {}, Path, Out, TEXT("ada"), Files.Tables, Rows, Report, Error);
		TestTrue(Where + TEXT("Refused"), !bImported && Rows == 0 && !FPaths::FileExists(Out));
		TestTrue(Where + FString::Printf(TEXT("SQLite held %lld MB for a file of %lld KB"), Cost.PeakMB(), IFileManager::Get().FileSize(*Path) / 1024), Cost.PeakMB() < 40);
	}
	// A log beside the file may belong to somebody else's database.
	for (const TCHAR* Suffix : {TEXT("-wal"), TEXT("-journal")})
	{
		const FString Path = Files.Next() + TEXT(".profile");
		FESQLUpgradeReport Report;
		int64 Rows = 0;
		FString Error;
		IFileManager::Get().Copy(*Path, *Files.Profile);
		FFileHelper::SaveStringToFile(FString::ChrN(5000, 'x'), *(Path + Suffix));
		TestFalse(FString(TEXT("File with ")) + Suffix, Library::PreviewSQLPlayerImport(Files.Plan, {}, Path, TEXT("ada"), Files.Tables, Rows, Report, Error));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostileSlotsTest, "UnrealExtendedSQL.Stress.Hostile.Slots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A downloaded save opened in place, as a snapshot and as a generation with a matching checksum. No way costs more than its file allows. */
bool FESQLStressHostileSlotsTest::RunTest(const FString&)
{
	using namespace ESQL::StressHostile;
	FFixture Files;
	if (!TestTrue(TEXT("Clean world and profile"), Files.Create())) return false;
	const auto Open = [&](const FString& Path, bool bSnapshot)
	{
		FESQLProfile Profile;
		Profile.Id = Files.Plan.ProfileId;
		Profile.bManagedWorld = true;
		Profile.Resident.Add({TEXT("pilot"), {}, false});
		if (bSnapshot) Profile.SnapshotPath = Path;
		else
		{
			Profile.Path = Path;
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
		}
		TSharedPtr<FESQLSession> World;
		const auto Result = FESQLSession::Open(Profile, World);
		if (World) World->Close();
		return Result.IsSuccess();
	};
	const FESQLSlot Slot{Files.Root / TEXT("generations")};
	const auto Latest = [&](const FString& Attack)
	{
		FESQLGeneration Generation;
		if (!TestTrue(TEXT("Generation"), Slot.Prepare(Files.Plan, Generation).IsSuccess())) return true;
		const FString ProofPath = FPaths::ChangeExtension(Generation.Path, TEXT("proof")), Before = ESQL::Slots::Digest(Generation.Path);
		FString Proof;
		if (!TestTrue(TEXT("Forge a checksum"), Files.Edit(Generation.Path, Attack) && FFileHelper::LoadFileToString(Proof, *ProofPath) &&
			FFileHelper::SaveStringToFile(Proof.Replace(*Before, *ESQL::Slots::Digest(Generation.Path)), *ProofPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))) return true;
		const FCost Cost;
		const bool bAccepted = Slot.Latest(Generation).IsSuccess();
		TestTrue(FString::Printf(TEXT("Generation: SQLite held %lld MB, %lld VM steps"), Cost.PeakMB(), FCost::Steps), Cost.PeakMB() < 40 && FCost::Steps < 40000000);
		IFileManager::Get().DeleteDirectory(*Slot.Directory, false, true);
		return bAccepted;
	};

	const FString Huge = TEXT("max(hex(zeroblob(20000000+level)),hex(zeroblob(20000001+level)),hex(zeroblob(20000002+level)))");
	const FString Pilot = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL,note TEXT,g %s) STRICT");
	// Each way refuses the attacks it has to run into. What it never evaluates may pass, as long as that costs nothing.
	struct FAttack { const TCHAR* Name; FString Sql; bool bPlace, bSnapshot, bGeneration; };
	const FAttack Attacks[] = {
		{TEXT("nothing"), TEXT(""), false, false, false},
		// SQLite skips CHECK constraints on a read-only connection, but never a generated column with a type.
		{TEXT("generated value"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), *(TEXT("TEXT NOT NULL AS (") + Huge + TEXT(")")))), true, true, false},
		{TEXT("generated value of any type"), Redefine(TEXT("pilot"), Pilot.Replace(TEXT("%s"), *(TEXT("ANY AS (") + Huge + TEXT(")")))), true, true, false},
		{TEXT("generated link"), Redefine(TEXT("bag"), TEXT("CREATE TABLE bag(player TEXT NOT NULL REFERENCES pilot(id),slot INTEGER NOT NULL,item TEXT,")
			TEXT("g ANY AS (CASE WHEN slot=1 THEN ") + Huge.Replace(TEXT("level"), TEXT("slot")) + TEXT(" END) REFERENCES pilot(id),PRIMARY KEY(player,slot)) STRICT")), false, true, false},
		{TEXT("endless identity"), TEXT("DROP TABLE esql_meta;CREATE VIEW esql_meta AS WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<4000000) ")
			TEXT("SELECT 1 AS id,'guest' AS profile,'") + FGuid::NewGuid().ToString() + TEXT("' AS world_id,count(*) AS revision,1 AS epoch FROM c"), true, true, true}};
	for (const FAttack& Attack : Attacks)
	{
		const FString Path = Files.Next(), Where = FString(Attack.Name) + TEXT(". ");
		IFileManager::Get().Copy(*Path, *Files.World);
		FString Error;
		if (!TestTrue(Where + TEXT("Prepare the attack. ") + Error, Files.Edit(Path, Attack.Sql, &Error))) return false;
		for (const bool bSnapshot : {true, false})
		{
			const FCost Cost;
			const bool bOpened = Open(Path, bSnapshot), bRefuse = bSnapshot ? Attack.bSnapshot : Attack.bPlace;
			const FString Way = Where + (bSnapshot ? TEXT("Snapshot. ") : TEXT("In place. "));
			TestTrue(Way + TEXT("Refused"), !bRefuse || !bOpened);
			TestTrue(Way + FString::Printf(TEXT("SQLite held %lld MB, %lld VM steps"), Cost.PeakMB(), FCost::Steps), Cost.PeakMB() < 40 && FCost::Steps < 40000000);
			if (Attack.Sql.IsEmpty()) TestTrue(Way + TEXT("A clean save opens"), bOpened);
		}
		const bool bAccepted = Latest(Attack.Sql);
		TestTrue(Where + TEXT("Generation. Refused"), !Attack.bGeneration || !bAccepted);
		if (Attack.Sql.IsEmpty()) TestTrue(Where + TEXT("A clean generation opens"), bAccepted);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHealthyFilesTest, "UnrealExtendedSQL.Stress.Hostile.HealthyFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Limits against strangers must never refuse a player's own dense world, not even after a crash that left most of it in the log. */
bool FESQLStressHealthyFilesTest::RunTest(const FString&)
{
	using namespace ESQL::StressHostile;
	FFixture Files;
	const int32 Rows = 300000 * Files.Scale;
	// Twenty flags take a byte each and are checked one by one.
	FString Columns, Values;
	for (int32 I = 0; I < 20; ++I)
	{
		Columns += FString::Printf(TEXT(",f%d INTEGER NOT NULL CHECK(f%d IN (0,1))"), I, I);
		Values += TEXT(",x&1");
	}
	Files.Plan.Releases[0].Schema += TEXT("CREATE TABLE flag(id INTEGER PRIMARY KEY") + Columns + TEXT(") STRICT;");
	if (!TestTrue(TEXT("Clean world and profile"), Files.Create())) return false;
	const FString Path = Files.Next(), Log = Path + TEXT("-wal"), Count = TEXT("SELECT count(*) FROM flag");
	IFileManager::Get().Copy(*Path, *Files.World);
	{
		sqlite3* Db = nullptr;
		ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
		const FString Fill = FString::Printf(TEXT("PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;")
			TEXT("INSERT INTO flag WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<%d) SELECT x%s FROM c;"), Rows, *Values);
		// Leave the log as a killed process does.
		if (!TestTrue(TEXT("One large commit"), sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, ESQL::FileLayer::Name()) == SQLITE_OK &&
			sqlite3_exec(Db, TCHAR_TO_UTF8(*Fill), nullptr, nullptr, nullptr) == SQLITE_OK &&
			sqlite3_db_config(Db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, nullptr) == SQLITE_OK)) return false;
	}
	if (!TestTrue(TEXT("The log holds the world"), IFileManager::Get().FileSize(*Log) > IFileManager::Get().FileSize(*Path) * 50)) return false;
	FESQLUpgradeReport Report;
	const FString Early = Files.Next(), Next = Files.Next();
	TestTrue(TEXT("An upgrade never passes over the log"), !FESQLWorld::Prepare(Files.Plan, Path, Early, Report).IsSuccess() && !FPaths::FileExists(Early));
	FESQLProfile Profile;
	Profile.Id = Files.Plan.ProfileId;
	Profile.Path = Path;
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	for (const TCHAR* When : {TEXT("After the crash. "), TEXT("Later. ")})
	{
		TSharedPtr<FESQLSession> World;
		const auto Opened = FESQLSession::Open(Profile, World);
		if (!TestTrue(When + Opened.Message, Opened.IsSuccess())) return false;
		TestTrue(TEXT("Close"), World->Close().IsSuccess());
		TestEqualSensitive(When + FString(TEXT("Rows")), Files.Ask(Path, Count), LexToString(Rows));
	}
	const auto Prepared = FESQLWorld::Prepare(Files.Plan, Path, Next, Report);
	return TestTrue(TEXT("Prepare. ") + Prepared.Message, Prepared.IsSuccess()) && TestEqualSensitive(TEXT("Prepared rows"), Files.Ask(Next, Count), LexToString(Rows));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDamagedFilesTest, "UnrealExtendedSQL.Stress.Hostile.DamagedFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Random damage in worlds and profiles. Nothing crashes, nothing half-read is published, the damaged file stays as it was. */
bool FESQLStressDamagedFilesTest::RunTest(const FString&)
{
	using namespace ESQL::StressHostile;
	FFixture Files;
	if (!TestTrue(TEXT("Clean world and profile"), Files.Create())) return false;
	FRandomStream Random(Files.Seed);
	int32 Accepted = 0, Refused = 0;
	for (int32 Round = 0; Round < 300 * Files.Scale; ++Round)
	{
		const bool bProfile = Round % 2 != 0;
		TArray<uint8> Bytes, After;
		if (!FFileHelper::LoadFileToArray(Bytes, bProfile ? *Files.Profile : *Files.World)) return false;
		const int32 Kind = Random.RandHelper(5);
		switch (Kind)
		{
		case 0: Bytes[Random.RandHelper(Bytes.Num())] ^= 1 << Random.RandHelper(8); break;
		case 1: for (int32 I = 0; I < 40; ++I) Bytes[Random.RandHelper(Bytes.Num())] = uint8(Random.RandHelper(256)); break;
		case 2: Bytes.SetNum(Random.RandRange(1, Bytes.Num() - 1)); break;
		case 3: // One page takes the place of another.
			FMemory::Memmove(Bytes.GetData() + Random.RandHelper(Bytes.Num() / 4096) * 4096, Bytes.GetData() + Random.RandHelper(Bytes.Num() / 4096) * 4096, 4096);
			break;
		default: // A b-tree header, where one byte redirects everything.
			Bytes[Random.RandHelper(Bytes.Num() / 4096) * 4096 + Random.RandHelper(12)] = uint8(Random.RandHelper(256));
			break;
		}
		const FString Path = Files.Next(), Out = Files.Next();
		if (!FFileHelper::SaveArrayToFile(Bytes, *Path)) return false;
		FESQLUpgradeReport Report;
		FString Error;
		int64 Rows = 0;
		FCost Cost;
		const bool bDone = bProfile ? Library::ImportSQLPlayerProfile(Files.Plan, {}, Path, Out, TEXT("ada"), Files.Tables, Rows, Report, Error) :
			Library::PrepareSQLWorld(Files.Plan, Path, Out, Report, Error);
		const FString Where = FString::Printf(TEXT("Seed %d round %d kind %d %s. "), Files.Seed, Round, Kind, bProfile ? TEXT("profile") : TEXT("world"));
		if (!TestTrue(Where + TEXT("Published only when complete"), bDone == FPaths::FileExists(Out)) ||
			!TestTrue(Where + TEXT("A published world is healthy"), !bDone || FFixture::Healthy(Out)) ||
			!TestTrue(Where + FString::Printf(TEXT("%lld MB, %lld steps"), Cost.PeakMB(), FCost::Steps), Cost.PeakMB() < 40 && FCost::Steps < 100000000) ||
			!TestTrue(Where + TEXT("The input is unchanged"), FFileHelper::LoadFileToArray(After, *Path) && After == Bytes)) return false;
		++(bDone ? Accepted : Refused);
		IFileManager::Get().Delete(*Path);
		IFileManager::Get().Delete(*Out);
	}
	AddInfo(FString::Printf(TEXT("%d accepted, %d refused"), Accepted, Refused));
	return TestTrue(TEXT("Damage is found"), Refused > 0);
}

#endif
