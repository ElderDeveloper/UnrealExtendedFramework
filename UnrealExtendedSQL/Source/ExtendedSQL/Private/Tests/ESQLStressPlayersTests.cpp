// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPersistence.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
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

namespace ESQL::StressPlayers
{
	using Library = UESQLPersistenceLibrary;

	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Players-") + FGuid::NewGuid().ToString());
		const bool bReady = IFileManager::Get().MakeDirectory(*Root) && FileLayer::Register();
		int32 Files = 0;
		~FFixture() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		FString Next() { return Root / FString::Printf(TEXT("%d.db"), ++Files); }
		static bool Change(const FString& Path, const FString& Sql, FString& Error)
		{
			sqlite3* Db = nullptr;
			char* Message = nullptr;
			ON_SCOPE_EXIT { sqlite3_free(Message); sqlite3_close_v2(Db); };
			const bool bDone = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, FileLayer::Name()) == SQLITE_OK &&
				sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, &Message) == SQLITE_OK;
			if (Message) Error = UTF8_TO_TCHAR(Message);
			return bDone;
		}
		/** Everything one player owns, or everything everyone else owns, read without the plugin. SQLite may finish an interrupted file. */
		static FString Owned(const FString& Path, const FString& Player, bool bOthers = false)
		{
			const FString Who = FString::Printf(TEXT("%s'%s'"), bOthers ? TEXT("<>") : TEXT("="), *Player.Replace(TEXT("'"), TEXT("''")));
			const FString Sql = FString::Printf(TEXT("SELECT 'pilot',quote(id),quote(level),quote(note) FROM pilot WHERE id%s UNION ALL ")
				TEXT("SELECT 'bag',quote(id),quote(player),quote(size) FROM bag WHERE player%s UNION ALL ")
				TEXT("SELECT 'item',quote(i.id),quote(i.bag),quote(i.data) FROM item AS i JOIN bag AS b ON b.id=i.bag WHERE b.player%s UNION ALL ")
				TEXT("SELECT 'tag',quote(t.item),quote(t.label),'' FROM tag AS t JOIN item AS i ON i.id=t.item JOIN bag AS b ON b.id=i.bag WHERE b.player%s ")
				TEXT("ORDER BY 1,2,3,4"), *Who, *Who, *Who, *Who);
			sqlite3* Db = nullptr;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); sqlite3_close_v2(Db); };
			if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, FileLayer::Name()) != SQLITE_OK ||
				sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr) != SQLITE_OK)
				return FString(TEXT("unreadable ")) + UTF8_TO_TCHAR(sqlite3_errmsg(Db)) + FGuid::NewGuid().ToString();
			FString Out;
			while (sqlite3_step(Stmt) == SQLITE_ROW)
			{
				for (int I = 0; I < 4; ++I) Out += FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(sqlite3_column_text(Stmt, I)))) + TEXT("|");
				Out += TEXT("\n");
			}
			return Out;
		}
	};

	/** Nothing reaches the disk after the chosen operation, like after a crash. */
	struct FFrozenDisk
	{
		static inline sqlite3_vfs* Vfs = nullptr;
		static inline decltype(sqlite3_vfs::xOpen) Open = nullptr;
		static inline decltype(sqlite3_vfs::xDelete) Delete = nullptr;
		static inline const sqlite3_io_methods* Real = nullptr;
		static inline sqlite3_io_methods Methods{};
		static inline int32 Left = 0, Seen = 0;
		static bool Dead() { return ++Seen > Left; }
		explicit FFrozenDisk(int32 Operations)
		{
			Left = Operations;
			Seen = 0;
			Vfs = sqlite3_vfs_find(FileLayer::Name());
			Open = Vfs->xOpen;
			Delete = Vfs->xDelete;
			Vfs->xOpen = [](sqlite3_vfs* Self, const char* Name, sqlite3_file* File, int Flags, int* Out) -> int
			{
				if (!(Flags & SQLITE_OPEN_READONLY) && Dead()) return SQLITE_CANTOPEN;
				const int Code = Open(Self, Name, File, Flags, Out);
				if (Code != SQLITE_OK) return Code;
				Real = File->pMethods;
				Methods = *Real;
				Methods.xWrite = [](sqlite3_file* F, const void* Data, int Size, sqlite3_int64 At) -> int { return Dead() ? SQLITE_IOERR_WRITE : Real->xWrite(F, Data, Size, At); };
				Methods.xTruncate = [](sqlite3_file* F, sqlite3_int64 Size) -> int { return Dead() ? SQLITE_IOERR_TRUNCATE : Real->xTruncate(F, Size); };
				Methods.xSync = [](sqlite3_file* F, int Flag) -> int { return Dead() ? SQLITE_IOERR_FSYNC : Real->xSync(F, Flag); };
				File->pMethods = &Methods;
				return Code;
			};
			Vfs->xDelete = [](sqlite3_vfs* Self, const char* Name, int Sync) -> int { return Dead() ? SQLITE_IOERR_DELETE : Delete(Self, Name, Sync); };
		}
		~FFrozenDisk()
		{
			Vfs->xOpen = Open;
			Vfs->xDelete = Delete;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressTravelTest, "UnrealExtendedSQL.Stress.Players.Travel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Players carry linked rows between three worlds. A journey can be cut at any write, repeated, edited or replaced. */
bool FESQLStressTravelTest::RunTest(const FString&)
{
	using namespace ESQL::StressPlayers;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	int32 Seed = 20261223, Scale = 1;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	FRandomStream Random(Seed);
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("travel");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL,note ANY) STRICT;")
		TEXT("CREATE TABLE bag(id INTEGER PRIMARY KEY AUTOINCREMENT,player TEXT NOT NULL REFERENCES pilot(id) ON DELETE CASCADE,size INTEGER NOT NULL DEFAULT 1) STRICT;")
		TEXT("CREATE TABLE item(id TEXT PRIMARY KEY,bag INTEGER NOT NULL REFERENCES bag(id) ON DELETE CASCADE,data ANY) STRICT;")
		TEXT("CREATE TABLE tag(item TEXT NOT NULL REFERENCES item(id) ON DELETE CASCADE,label TEXT NOT NULL,PRIMARY KEY(item,label)) STRICT, WITHOUT ROWID;")
		// Would react to every imported or replaced row if it were allowed to.
		TEXT("CREATE TRIGGER greedy AFTER DELETE ON item BEGIN UPDATE pilot SET level=level+1000; END;")
		TEXT("CREATE TRIGGER welcome AFTER INSERT ON item BEGIN UPDATE pilot SET level=level+1000; END;");
	Release.PlayerSeed = TEXT("INSERT INTO pilot(id,level) VALUES(:player,0);");
	const TArray<FESQLPlayerTable> Tables = {{TEXT("pilot"), TEXT("id"), {TEXT("level"), TEXT("note")}}, {TEXT("bag"), TEXT("player"), {TEXT("id"), TEXT("size")}},
		{TEXT("item"), TEXT("bag"), {TEXT("id"), TEXT("data")}, TEXT("bag"), TEXT("id")}, {TEXT("tag"), TEXT("item"), {TEXT("label")}, TEXT("item"), TEXT("id")}};
	const FString Players[] = {TEXT("ada"), TEXT("ADA"), TEXT("o'neil"), TEXT("\u540d\u524d"), TEXT("ada ")};
	const TCHAR* Values[] = {TEXT("NULL"), TEXT("'12'"), TEXT("12"), TEXT("12.0"), TEXT("X''"), TEXT("X'00FF00'"), TEXT("'\u540d'"), TEXT("9223372036854775807"), TEXT("'o''neil'"), TEXT("-0.5")};
	FString Worlds[3], Error;
	FESQLUpgradeReport Report;
	int64 Rows = 0;
	for (auto& World : Worlds)
	{
		World = Files.Next();
		if (!TestTrue(TEXT("Create"), Library::PrepareSQLWorld(Plan, {}, World, Report, Error))) return false;
	}
	int32 Serial = 0, Journeys = 0, Cuts = 0, Refusals = 0;
	for (int32 Step = 0; Step < 160 * Scale; ++Step)
	{
		const FString Where = FString::Printf(TEXT("Seed %d step %d. "), Seed, Step);
		const int32 From = Random.RandHelper(3), To = (From + Random.RandRange(1, 2)) % 3;
		const FString& Player = Players[Random.RandHelper(UE_ARRAY_COUNT(Players))];
		const FString Name = TEXT("'") + Player.Replace(TEXT("'"), TEXT("''")) + TEXT("'");
		if (Files.Owned(Worlds[From], Player).IsEmpty())
		{
			// A newcomer plays here and earns rows with keys that no other world hands out.
			FString Play = TEXT("PRAGMA foreign_keys=OFF; DROP TRIGGER greedy; DROP TRIGGER welcome;");
			Play += FString::Printf(TEXT("INSERT INTO pilot VALUES(%s,%d,%s); INSERT INTO esql_player VALUES(%s) ON CONFLICT DO NOTHING;"), *Name, Random.RandRange(1, 99), Values[Random.RandHelper(UE_ARRAY_COUNT(Values))], *Name);
			for (int32 Bag = Random.RandHelper(4); Bag > 0; --Bag)
			{
				const int32 BagId = ++Serial;
				Play += FString::Printf(TEXT("INSERT INTO bag VALUES(%d,%s,%d);"), BagId, *Name, Random.RandRange(1, 9));
				for (int32 Item = Random.RandHelper(5); Item > 0; --Item)
				{
					const FString Id = FString::Printf(TEXT("'item %d'"), ++Serial);
					Play += FString::Printf(TEXT("INSERT INTO item VALUES(%s,%d,%s);"), *Id, BagId, Values[Random.RandHelper(UE_ARRAY_COUNT(Values))]);
					for (int32 Tag = Random.RandHelper(3); Tag > 0; --Tag) Play += FString::Printf(TEXT("INSERT INTO tag VALUES(%s,'tag %d');"), *Id, Tag);
				}
			}
			const FString Played = Files.Next();
			if (!TestTrue(Where + TEXT("Play. ") + Error, Files.Change(Worlds[From], Play, Error)) ||
				// The next open restores the triggers from the release.
				!TestTrue(Where + TEXT("Open. ") + Error, Library::PrepareSQLWorld(Plan, Worlds[From], Played, Report, Error))) return false;
			Worlds[From] = Played;
		}
		const FString Carried = Files.Owned(Worlds[From], Player);
		const FString Others = Files.Owned(Worlds[To], Player, true);
		const bool bKnown = !Files.Owned(Worlds[To], Player).IsEmpty();
		const FString Profile = Files.Next(), Next = Files.Next();
		TArray<uint8> Source, Target, After;
		FFileHelper::LoadFileToArray(Source, *Worlds[From]);
		FFileHelper::LoadFileToArray(Target, *Worlds[To]);

		if (Random.FRand() < 0.4f)
		{
			// The game dies while it writes the profile or the new world. The attempt fails, both worlds stay as they are.
			++Cuts;
			const int32 At = Random.RandHelper(40);
			const FString CutProfile = Files.Next(), CutWorld = Files.Next();
			bool bExported = false, bImported = false;
			{
				FFrozenDisk Disk(At);
				bExported = Library::ExportSQLPlayerProfile(Plan, Worlds[From], CutProfile, Player, Tables, Rows, Error);
			}
			if (bExported)
			{
				FFrozenDisk Disk(At);
				bImported = Library::ImportSQLPlayerProfile(Plan, Worlds[To], CutProfile, CutWorld, Player, Tables, Rows, Report, Error, true);
			}
			// What is left behind is either complete or refused. Nobody may take half a player for a whole one.
			int64 Seen = 0;
			if (!bExported && Library::PreviewSQLPlayerImport(Plan, {}, CutProfile, Player, Tables, Seen, Report, Error))
				TestTrue(Where + TEXT("Half a profile was accepted"), Library::ImportSQLPlayerProfile(Plan, {}, CutProfile, Files.Next(), Player, Tables, Seen, Report, Error) &&
					Files.Owned(Files.Root / FString::Printf(TEXT("%d.db"), Files.Files), Player).Equals(Carried, ESearchCase::CaseSensitive));
			if (bImported || Library::PreviewSQLUpgrade(Plan, CutWorld, Report, Error))
				if (!TestEqualSensitive(Where + TEXT("Half a world was accepted"), Files.Owned(CutWorld, Player), Carried)) return false;
		}
		if (!TestTrue(Where + TEXT("Export. ") + Error, Library::ExportSQLPlayerProfile(Plan, Worlds[From], Profile, Player, Tables, Rows, Error)) ||
			!TestFalse(Where + TEXT("A profile is never overwritten"), Library::ExportSQLPlayerProfile(Plan, Worlds[From], Profile, Player, Tables, Rows, Error))) return false;
		if (bKnown)
		{
			++Refusals;
			if (!TestFalse(Where + TEXT("An existing player needs consent"), Library::ImportSQLPlayerProfile(Plan, Worlds[To], Profile, Next, Player, Tables, Rows, Report, Error)) ||
				!TestFalse(Where + TEXT("A refusal leaves nothing"), FPaths::FileExists(Next))) return false;
		}
		if (Random.FRand() < 0.3f)
		{
			// Somebody else's bag, a bag of nobody, a second owner or a player under a similar name.
			const TCHAR* Edits[] = {TEXT("UPDATE item SET bag=bag+1000000"), TEXT("INSERT INTO bag(player,id) VALUES('bo',99999999)"),
				TEXT("UPDATE pilot SET id=upper(id)||'x'"), TEXT("INSERT INTO tag VALUES('item 0','free')"), TEXT("UPDATE esql_profile SET player='bo'")};
			const FString Edited = Files.Next();
			const int32 Kind = Random.RandHelper(UE_ARRAY_COUNT(Edits));
			IFileManager::Get().Copy(*Edited, *Profile);
			const bool bApplies = Kind != 0 || Carried.Contains(TEXT("item|"));
			if (!TestTrue(Where + TEXT("Edit. ") + Error, Files.Change(Edited, Edits[Kind], Error))) return false;
			if (bApplies && !TestFalse(Where + FString::Printf(TEXT("Edit %d is refused"), Kind),
				Library::ImportSQLPlayerProfile(Plan, Worlds[To], Edited, Next, Player, Tables, Rows, Report, Error, true))) return false;
		}
		if (!TestTrue(Where + TEXT("Import. ") + Error, Library::ImportSQLPlayerProfile(Plan, Worlds[To], Profile, Next, Player, Tables, Rows, Report, Error, bKnown))) return false;
		++Journeys;
		FFileHelper::LoadFileToArray(After, *Worlds[From]);
		if (!TestTrue(Where + TEXT("The world left behind is unchanged"), After == Source)) return false;
		FFileHelper::LoadFileToArray(After, *Worlds[To]);
		if (!TestTrue(Where + TEXT("The old copy of the destination is unchanged"), After == Target) ||
			!TestEqualSensitive(Where + TEXT("The player arrives complete"), Files.Owned(Next, Player), Carried) ||
			!TestEqualSensitive(Where + TEXT("Nobody else changes"), Files.Owned(Next, Player, true), Others)) return false;
		// Arriving twice, or coming home with the same luggage, changes nothing.
		const FString Again = Files.Next(), Home = Files.Next();
		if (!TestTrue(Where + TEXT("Repeat. ") + Error, Library::ImportSQLPlayerProfile(Plan, Next, Profile, Again, Player, Tables, Rows, Report, Error, true)) ||
			!TestEqualSensitive(Where + TEXT("A repeated import"), Files.Owned(Again, Player) + Files.Owned(Again, Player, true), Carried + Others) ||
			!TestTrue(Where + TEXT("Home. ") + Error, Library::ImportSQLPlayerProfile(Plan, Worlds[From], Profile, Home, Player, Tables, Rows, Report, Error, true)) ||
			!TestEqualSensitive(Where + TEXT("An import into its own source"), Files.Owned(Home, Player) + Files.Owned(Home, Player, true),
				Carried + Files.Owned(Worlds[From], Player, true))) return false;
		Worlds[To] = Next;
		// The game removes a traveller from the world left behind. Without that both worlds would hold them.
		if (Random.FRand() < 0.7f && !TestTrue(Where + TEXT("Leave. ") + Error, Files.Change(Worlds[From], FString::Printf(
			TEXT("PRAGMA foreign_keys=ON; DELETE FROM pilot WHERE id=%s; UPDATE pilot SET level=level %% 1000; DELETE FROM esql_player WHERE id=%s"), *Name, *Name), Error))) return false;
	}
	AddInfo(FString::Printf(TEXT("%d journeys, %d interrupted, %d refused without consent"), Journeys, Cuts, Refusals));
	return TestTrue(TEXT("Every situation occurred"), Journeys > 50 && Cuts > 10 && Refusals > 10);
}

#endif
