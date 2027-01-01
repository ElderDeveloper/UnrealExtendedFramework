// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLCounter.h"
#include "ESQLFileLayer.h"
#include "ESQLLedger.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::StressUpgrade
{
	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Upgrade-") + FGuid::NewGuid().ToString());
		const bool bReady = IFileManager::Get().MakeDirectory(*Root) && FileLayer::Register();
		int32 Seed = 20261223, Scale = 1, Files = 0;
		FFixture()
		{
			FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
			FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
		}
		~FFixture() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		FString Next() { return Root / FString::Printf(TEXT("%d.db"), ++Files); }

		/** Play between two releases, or author a catalog, with SQLite alone. */
		static bool Change(const FString& Path, const FString& Sql, bool bCreate = false)
		{
			sqlite3* Db = nullptr;
			ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
			return sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE | (bCreate ? SQLITE_OPEN_CREATE : 0),
				FileLayer::Name()) == SQLITE_OK && sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr) == SQLITE_OK;
		}

		/** One line per row, every value as an SQL literal. */
		static FString Rows(const FString& Path, const FString& Sql)
		{
			sqlite3* Db = nullptr;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); sqlite3_close_v2(Db); };
			if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READONLY, FileLayer::Name()) != SQLITE_OK ||
				sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr) != SQLITE_OK)
				return FString(TEXT("unreadable ")) + UTF8_TO_TCHAR(sqlite3_errmsg(Db));
			FString Out;
			int Code;
			while ((Code = sqlite3_step(Stmt)) == SQLITE_ROW)
			{
				for (int I = 0; I < sqlite3_column_count(Stmt); ++I)
					Out += FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(sqlite3_column_text(Stmt, I)))) + TEXT("|");
				Out += TEXT("\n");
			}
			return Code == SQLITE_DONE ? Out : FString(TEXT("failed ")) + UTF8_TO_TCHAR(sqlite3_errmsg(Db));
		}
	};

	/** Count the VM steps of every connection opened meanwhile. Work is the assertion, never time. */
	struct FStepCounter
	{
		static inline int64 Steps = 0;
		static int Attach(sqlite3* Db, char**, const sqlite3_api_routines*)
		{
			sqlite3_progress_handler(Db, 100, [](void*) -> int { Steps += 100; return 0; }, nullptr);
			return SQLITE_OK;
		}
		using FEntry = void (*)();
		static FEntry Entry()
		{
			// SQLite declares every entry point without parameters and calls it with three.
			void* Address = reinterpret_cast<void*>(&Attach);
			return reinterpret_cast<FEntry>(Address);
		}
		FStepCounter() { Steps = 0; sqlite3_auto_extension(Entry()); }
		~FStepCounter() { sqlite3_cancel_auto_extension(Entry()); }
	};

	static FString Literal(const FString& Text) { return TEXT("'") + Text.Replace(TEXT("'"), TEXT("''")) + TEXT("'"); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLinkedDefinitionsTest, "UnrealExtendedSQL.Stress.Upgrade.LinkedDefinitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Two world tables name the same definitions and one owns rows of the other. Every recorded answer must reach both. */
bool FESQLStressLinkedDefinitionsTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const TCHAR* Actions[] = { TEXT(""), TEXT(" ON DELETE RESTRICT ON UPDATE RESTRICT"), TEXT(" ON DELETE CASCADE ON UPDATE CASCADE"),
		TEXT(" ON DELETE CASCADE") };
	int32 Merges = 0, Drops = 0, Renames = 0;
	for (int32 Round = 0; Round < 36 * Files.Scale; ++Round)
	{
		const int32 Seed = Files.Seed + Round;
		FRandomStream Random(Seed);
		const FString Where = FString::Printf(TEXT("seed %d, action '%s'. "), Seed, Actions[Round % 4]);
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("linked");
		FESQLRelease First;
		First.Version = 1;
		First.Schema = FString::Printf(TEXT("CREATE TABLE bag(player TEXT NOT NULL,item TEXT NOT NULL,amount INTEGER NOT NULL,PRIMARY KEY(player,item)) STRICT;")
			TEXT("CREATE TABLE gem(player TEXT NOT NULL,item TEXT NOT NULL,slot INTEGER NOT NULL,PRIMARY KEY(player,item,slot),")
			TEXT("FOREIGN KEY(player,item) REFERENCES bag(player,item)%s) STRICT;"), Actions[Round % 4]);
		Plan.Releases.Add(First);
		FESQLUpgradeReport Report;
		const FString Old = Files.Next(), New = Files.Next();
		Plan.CatalogPath.Reset();
		if (!TestTrue(Where + TEXT("Create"), FESQLWorld::Prepare(Plan, {}, Old, Report).IsSuccess())) return false;

		// Ten old IDs. Each stays, moves to a new ID, moves in two steps, joins another ID or is cut from the game.
		FESQLRelease Next = First;
		Next.Version = 2;
		TMap<FString, FString> Answer;
		TSet<FString> Catalog = { TEXT("item_0") };
		Answer.Add(TEXT("item_0"), TEXT("item_0"));
		for (int32 I = 1; I < 10; ++I)
		{
			const FString Id = FString::Printf(TEXT("item_%d"), I), Fresh = Id + TEXT("_new"), Middle = Id + TEXT("_mid");
			FString To = Id;
			switch (Random.RandRange(0, 4))
			{
			case 0: break;
			case 1: To = Fresh; Next.Renames.Add({TEXT("item"), Id, To}); break;
			case 2: To = Fresh; Next.Renames.Add({TEXT("item"), Middle, To}); Next.Renames.Add({TEXT("item"), Id, Middle}); break;
			case 3: To = TEXT("item_0"); Next.Renames.Add({TEXT("item"), Id, To}); break;
			default: To.Reset(); Next.Renames.Add({TEXT("item"), Id, {}}); break;
			}
			Answer.Add(Id, To);
			if (!To.IsEmpty()) Catalog.Add(To);
		}
		// Independent expectation. A slot belongs to one gem of a player, so only the owner row can collide.
		TMap<FString, int32> Bag;
		TArray<FString> Gems;
		FString Play;
		for (const TCHAR* Player : {TEXT("ada"), TEXT("bo'b")})
		{
			int32 Slot = 0;
			for (const auto& Pair : Answer)
			{
				if (Random.FRand() < 0.3f) continue;
				const int32 Amount = Random.RandRange(1, 99);
				Play += FString::Printf(TEXT("INSERT INTO bag VALUES(%s,'%s',%d);"), *Literal(Player), *Pair.Key, Amount);
				const FString Key = Literal(Player) + TEXT("|") + Literal(Pair.Value);
				if (Pair.Value.IsEmpty()) ++Drops;
				else
				{
					if (Bag.Contains(Key)) ++Merges;
					else if (Pair.Value != Pair.Key) ++Renames;
					Bag.Add(Key, FMath::Max(Amount, Bag.FindRef(Key)));
				}
				for (int32 Count = Random.RandRange(0, 3); Count > 0; --Count)
				{
					Play += FString::Printf(TEXT("INSERT INTO gem VALUES(%s,'%s',%d);"), *Literal(Player), *Pair.Key, ++Slot);
					if (!Pair.Value.IsEmpty()) Gems.Add(Key + FString::Printf(TEXT("|%d|"), Slot));
				}
			}
		}
		if (!TestTrue(Where + TEXT("Play"), Files.Change(Old, Play))) return false;
		Plan.CatalogPath = Files.Next();
		FString Author = TEXT("CREATE TABLE item(id TEXT PRIMARY KEY) STRICT;");
		for (const FString& Id : Catalog) Author += FString::Printf(TEXT("INSERT INTO item VALUES('%s');"), *Id);
		if (!TestTrue(Where + TEXT("Catalog"), Files.Change(Plan.CatalogPath, Author, true))) return false;

		FESQLReference BagRef{TEXT("bag"), TEXT("item"), TEXT("item"), TEXT("id"), EESQLRemoved::Drop, {TEXT("amount")}};
		FESQLReference GemRef{TEXT("gem"), TEXT("item"), TEXT("item"), TEXT("id"), EESQLRemoved::Drop, {}};
		if (Random.FRand() < 0.5f) Next.References = {BagRef, GemRef};
		else Next.References = {GemRef, BagRef};
		Plan.Releases.Add(Next);
		const auto Result = FESQLWorld::Prepare(Plan, Old, New, Report);
		if (!TestTrue(Where + TEXT("Upgrade. ") + Result.Message, Result.IsSuccess())) return false;

		TArray<FString> Lines;
		for (const auto& Pair : Bag) Lines.Add(FString::Printf(TEXT("%s|%d|"), *Pair.Key, Pair.Value));
		Lines.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		Gems.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		TArray<FString> Actual;
		Files.Rows(New, TEXT("SELECT quote(player),quote(item),amount FROM bag")).ParseIntoArray(Actual, TEXT("\n"));
		Actual.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		if (!TestEqualSensitive(Where + TEXT("Owners"), FString::Join(Actual, TEXT(" ")), FString::Join(Lines, TEXT(" ")))) return false;
		Files.Rows(New, TEXT("SELECT quote(player),quote(item),slot FROM gem")).ParseIntoArray(Actual, TEXT("\n"));
		Actual.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		if (!TestEqualSensitive(Where + TEXT("Owned rows"), FString::Join(Actual, TEXT(" ")), FString::Join(Gems, TEXT(" ")))) return false;
	}
	return TestTrue(TEXT("Every kind of answer occurred"), Merges > 0 && Drops > 0 && Renames > 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCompositeMergeTest, "UnrealExtendedSQL.Stress.Upgrade.CompositeMerges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/**
 * Both parts of one key are definitions, rows of another table belong to that key and rows of the same table to each other.
 * Merges in one part make new collisions in the other. The best value of every final key survives with everything it owns.
 */
bool FESQLStressCompositeMergeTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	int32 Merged = 0;
	for (int32 Round = 0; Round < 40 * Files.Scale; ++Round)
	{
		const int32 Seed = Files.Seed + Round;
		FRandomStream Random(Seed);
		const FString Where = FString::Printf(TEXT("seed %d. "), Seed);
		const TCHAR* Action = Round % 2 ? TEXT("ON DELETE CASCADE") : TEXT("");
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("composite");
		FESQLRelease First;
		First.Version = 1;
		First.Schema = FString::Printf(TEXT("CREATE TABLE best(mission TEXT NOT NULL,ship TEXT NOT NULL,stars INTEGER NOT NULL,after_mission TEXT,after_ship TEXT,")
			TEXT("PRIMARY KEY(mission,ship),FOREIGN KEY(after_mission,after_ship) REFERENCES best(mission,ship) %s) STRICT;")
			TEXT("CREATE TABLE ghost(id INTEGER PRIMARY KEY,mission TEXT NOT NULL,ship TEXT NOT NULL,FOREIGN KEY(mission,ship) REFERENCES best %s) STRICT;"), Action, Action);
		Plan.Releases.Add(First);
		FESQLUpgradeReport Report;
		const FString Old = Files.Next(), New = Files.Next();
		if (!TestTrue(Where + TEXT("Create"), FESQLWorld::Prepare(Plan, {}, Old, Report).IsSuccess())) return false;

		// Six old IDs collapse into few new ones in both catalogs.
		FESQLRelease Next = First;
		Next.Version = 2;
		TMap<FString, FString> Answer;
		FString Author = TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY) STRICT;CREATE TABLE ship(id TEXT PRIMARY KEY) STRICT;");
		for (const TCHAR* Kind : {TEXT("mission"), TEXT("ship")})
			for (int32 I = 0; I < 6; ++I)
			{
				const FString Id = FString::Printf(TEXT("%s_%d"), Kind, I);
				const int32 Target = Random.RandHelper(3);
				const FString To = I < 3 ? Id : Target < 2 ? FString::Printf(TEXT("%s_%d"), Kind, Target) : FString::Printf(TEXT("%s_new_%d"), Kind, I % 2);
				Answer.Add(Id, To);
				if (To != Id) Next.Renames.Add({Kind, Id, To});
				Author += FString::Printf(TEXT("INSERT INTO %s VALUES('%s') ON CONFLICT DO NOTHING;"), Kind, *To);
			}
		Plan.CatalogPath = Files.Next();
		if (!TestTrue(Where + TEXT("Catalog"), Files.Change(Plan.CatalogPath, Author, true))) return false;

		// Rows of one final key must agree in what they follow, or the merge has no answer. So every row follows a root or nothing.
		TMap<FString, int32> Best;
		TArray<FString> Ghosts, Keys;
		FString Play = TEXT("PRAGMA foreign_keys=OFF;");
		int32 Id = 0;
		for (int32 M = 0; M < 6; ++M)
			for (int32 S = 0; S < 6; ++S)
			{
				if (Random.FRand() < 0.35f && (M || S)) continue;
				const FString Mission = FString::Printf(TEXT("mission_%d"), M), Ship = FString::Printf(TEXT("ship_%d"), S);
				const FString Final = Answer[Mission] + TEXT("|") + Answer[Ship];
				const bool bFollows = GetTypeHash(Final) % 2 != 0;
				const int32 Stars = Random.RandRange(1, 99);
				Play += FString::Printf(TEXT("INSERT INTO best VALUES('%s','%s',%d,%s,%s);"), *Mission, *Ship, Stars,
					bFollows ? TEXT("'mission_0'") : TEXT("NULL"), bFollows ? TEXT("'ship_0'") : TEXT("NULL"));
				Merged += Best.Contains(Final);
				Best.Add(Final, FMath::Max(Stars, Best.FindRef(Final)));
				for (int32 Count = Random.RandHelper(3); Count > 0; --Count)
				{
					Play += FString::Printf(TEXT("INSERT INTO ghost VALUES(%d,'%s','%s');"), ++Id, *Mission, *Ship);
					Ghosts.Add(FString::Printf(TEXT("%d|%s|"), Id, *Final));
				}
			}
		if (!TestTrue(Where + TEXT("Play"), Files.Change(Old, Play))) return false;
		const auto Ref = [](const TCHAR* Table, const TCHAR* Column, const TCHAR* Catalog, bool bMerge)
		{
			return FESQLReference{Table, Column, Catalog, TEXT("id"), EESQLRemoved::Fail, bMerge ? TArray<FString>{TEXT("stars")} : TArray<FString>()};
		};
		Next.References = {Ref(TEXT("best"), TEXT("mission"), TEXT("mission"), true), Ref(TEXT("best"), TEXT("ship"), TEXT("ship"), true),
			Ref(TEXT("best"), TEXT("after_mission"), TEXT("mission"), false), Ref(TEXT("best"), TEXT("after_ship"), TEXT("ship"), false),
			Ref(TEXT("ghost"), TEXT("mission"), TEXT("mission"), false), Ref(TEXT("ghost"), TEXT("ship"), TEXT("ship"), false)};
		for (int32 I = Next.References.Num() - 1; I > 0; --I) Next.References.Swap(I, Random.RandRange(0, I));
		Plan.Releases.Add(Next);
		const auto Result = FESQLWorld::Prepare(Plan, Old, New, Report);
		if (!TestTrue(Where + TEXT("Upgrade. ") + Result.Message, Result.IsSuccess())) return false;
		TArray<FString> Expected, Actual;
		for (const auto& Pair : Best)
			Expected.Add(FString::Printf(TEXT("%s|%d|%s|"), *Pair.Key, Pair.Value, GetTypeHash(Pair.Key) % 2 ? TEXT("mission_0|ship_0") : TEXT("-|-")));
		Expected.Sort();
		Ghosts.Sort([](const FString& A, const FString& B) { return FCString::Atoi(*A) < FCString::Atoi(*B); });
		Files.Rows(New, TEXT("SELECT mission,ship,stars,coalesce(after_mission,'-'),coalesce(after_ship,'-') FROM best")).ParseIntoArray(Actual, TEXT("\n"));
		Actual.Sort();
		if (!TestEqualSensitive(Where + TEXT("Best runs"), FString::Join(Actual, TEXT(" ")), FString::Join(Expected, TEXT(" "))) ||
			!TestEqualSensitive(Where + TEXT("Ghosts"), Files.Rows(New, TEXT("SELECT id,mission,ship FROM ghost ORDER BY id")).Replace(TEXT("\n"), TEXT(" ")).TrimEnd(),
				FString::Join(Ghosts, TEXT(" ")))) return false;
	}
	return TestTrue(TEXT("Rows were merged"), Merged > 0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMergedOwnerTest, "UnrealExtendedSQL.Stress.Upgrade.MergedOwners",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/**
 * Two missions become one, and medals belong to both. A key that follows its owner takes them along, a declared one too.
 * The same medal twice is one medal. Whatever the release did not name is never deleted: the upgrade is refused instead.
 */
bool FESQLStressMergedOwnerTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const FString All = TEXT("gold|1|north|\niron|3|north|\ntin|2|north|\n");
	struct FCase { const TCHAR* Name; const TCHAR* Action; const TCHAR* Medals; bool bDeclared; FString Expected; };
	const TCHAR* Different = TEXT("('gold',1,'south'),('iron',3,'south'),('tin',2,'north')");
	const TCHAR* Twice = TEXT("('gold',1,'south'),('gold',1,'north'),('iron',3,'south'),('tin',2,'north')");
	const TCHAR* Disputed = TEXT("('gold',1,'south'),('gold',7,'north')");
	const FCase Cases[] = {
		{TEXT("follows"), TEXT("ON DELETE CASCADE ON UPDATE CASCADE"), Different, false, All},
		{TEXT("follows, unlinked on delete"), TEXT("ON DELETE SET NULL ON UPDATE CASCADE"), Different, false, All},
		{TEXT("follows, twice"), TEXT("ON DELETE CASCADE ON UPDATE CASCADE"), Twice, false, All},
		{TEXT("follows, disputed"), TEXT("ON DELETE CASCADE ON UPDATE CASCADE"), Disputed, false, {}},
		{TEXT("declared"), TEXT("ON DELETE CASCADE"), Different, true, All},
		{TEXT("declared, twice"), TEXT("ON DELETE CASCADE"), Twice, true, All},
		{TEXT("declared, disputed"), TEXT("ON DELETE CASCADE"), Disputed, true, {}},
		{TEXT("forgotten"), TEXT("ON DELETE CASCADE"), Different, false, {}},
		{TEXT("forgotten, plain key"), TEXT(""), Different, false, {}}};
	for (const FCase& Case : Cases)
	{
		const FString Where = FString(Case.Name) + TEXT(". ");
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("medals");
		auto& First = Plan.Releases.AddDefaulted_GetRef();
		First.Version = 1;
		First.Schema = FString::Printf(TEXT("CREATE TABLE progress(mission TEXT PRIMARY KEY,stars INTEGER NOT NULL) STRICT;")
			TEXT("CREATE TABLE medal(kind TEXT NOT NULL,won INTEGER NOT NULL,mission TEXT REFERENCES progress(mission) %s,PRIMARY KEY(kind,mission)) STRICT;"), Case.Action);
		FESQLUpgradeReport Report;
		const FString Old = Files.Next(), New = Files.Next();
		if (!TestTrue(Where + TEXT("Fixture"), FESQLWorld::Prepare(Plan, {}, Old, Report).IsSuccess() && Files.Change(Old,
			FString(TEXT("INSERT INTO progress VALUES('south',4),('north',2);INSERT INTO medal VALUES")) + Case.Medals))) return false;
		Plan.CatalogPath = Files.Next();
		if (!Files.Change(Plan.CatalogPath, TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY) STRICT;INSERT INTO mission VALUES('north')"), true)) return false;
		FESQLRelease Next = Plan.Releases[0];
		Next.Version = 2;
		Next.Renames.Add({TEXT("mission"), TEXT("south"), TEXT("north")});
		Next.References.Add({TEXT("progress"), TEXT("mission"), TEXT("mission"), TEXT("id"), EESQLRemoved::Fail, {TEXT("stars")}});
		if (Case.bDeclared) Next.References.Add({TEXT("medal"), TEXT("mission"), TEXT("mission"), TEXT("id"), EESQLRemoved::Fail, {}});
		Plan.Releases.Add(Next);
		const auto Result = FESQLWorld::Prepare(Plan, Old, New, Report);
		if (Case.Expected.IsEmpty())
		{
			TestTrue(Where + TEXT("The conflict is refused"), !Result.IsSuccess() && !FPaths::FileExists(New));
			continue;
		}
		if (!TestTrue(Where + Result.Message, Result.IsSuccess())) continue;
		TestEqualSensitive(Where + TEXT("Medals"), Files.Rows(New, TEXT("SELECT kind,won,mission FROM medal ORDER BY kind")), Case.Expected);
		TestEqualSensitive(Where + TEXT("The better run"), Files.Rows(New, TEXT("SELECT mission,stars FROM progress")), FString(TEXT("north|4|\n")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRenamedLogTest, "UnrealExtendedSQL.Stress.Upgrade.RenamedEventLog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A renamed event table keeps the position of every reader, or its effects happen twice. Also when two logs trade names. */
bool FESQLStressRenamedLogTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const FString Log = TEXT("CREATE TABLE %s(id INTEGER PRIMARY KEY AUTOINCREMENT,v INTEGER NOT NULL) STRICT;");
	const auto Tables = [&Log](const TCHAR* A, const TCHAR* B)
	{
		return Log.Replace(TEXT("%s"), A) + Log.Replace(TEXT("%s"), B) + UESQLCountEvents::SQLCounterSchema();
	};
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("logs");
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = Tables(TEXT("history"), TEXT("trades"));
	FESQLUpgradeReport Report;
	const FString Old = Files.Next();
	if (!FESQLWorld::Prepare(Plan, {}, Old, Report).IsSuccess() || !Files.Change(Old,
		TEXT("INSERT INTO history(v) VALUES(10),(20),(30);INSERT INTO trades(v) VALUES(1),(2),(3),(4),(5);")
		TEXT("INSERT INTO esql_cursor VALUES('history','quest',2),('history','stats',3),('trades','quest',4);DELETE FROM history WHERE id=1;")
		TEXT("INSERT INTO sql_event_counters VALUES('history','stats',60),('trades','quest',10)")))
		return TestTrue(TEXT("Fixture"), false);
	const auto Rename = [](FESQLRelease& Release, const TCHAR* From, const TCHAR* To)
	{
		auto& Rule = Release.CopyRules.AddDefaulted_GetRef();
		Rule.SourceTable = From;
		Rule.Table = To;
	};
	FESQLRelease Next = Plan.Releases[0];
	Next.Version = 2;
	Next.Schema = Tables(TEXT("event_log"), TEXT("trades"));
	Rename(Next, TEXT("history"), TEXT("event_log"));
	Plan.Releases.Add(Next);
	const FString Renamed = Files.Next();
	auto Result = FESQLWorld::Prepare(Plan, Old, Renamed, Report);
	if (!TestTrue(TEXT("Rename. ") + Result.Message, Result.IsSuccess())) return false;
	const FString Cursors = TEXT("SELECT log,reader,handled FROM esql_cursor ORDER BY log,reader");
	TestEqualSensitive(TEXT("Positions follow the table"), Files.Rows(Renamed, Cursors),
		FString(TEXT("event_log|quest|2|\nevent_log|stats|3|\ntrades|quest|4|\n")));
	const FString Totals = TEXT("SELECT stream,reader,total FROM sql_event_counters ORDER BY stream");
	TestEqualSensitive(TEXT("Totals follow the table"), Files.Rows(Renamed, Totals), FString(TEXT("event_log|stats|60|\ntrades|quest|10|\n")));

	// The reader itself must continue with the first event it has not handled.
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.Path = Renamed;
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	FESQLLedger Ledger(World.ToSharedRef());
	int64 Event = 0;
	Ledger.RegisterReader(TEXT("event_log"), TEXT("quest"), false, {});
	Ledger.ReadNext(TEXT("event_log"), TEXT("quest"), [&Event](FESQLResult Reply)
	{
		Event = Reply.IsSuccess() && Reply.Rows.Num() ? Reply.Rows[0][0].IntegerValue : -1;
	});
	World->Close();
	TestEqual(TEXT("Next event of a registered reader"), Event, int64(3));

	FESQLRelease Swap = Plan.Releases[0];
	Swap.Version = 2;
	Rename(Swap, TEXT("history"), TEXT("trades"));
	Rename(Swap, TEXT("trades"), TEXT("history"));
	Plan.Releases[1] = Swap;
	const FString Swapped = Files.Next();
	Result = FESQLWorld::Prepare(Plan, Old, Swapped, Report);
	return TestTrue(TEXT("Swap. ") + Result.Message, Result.IsSuccess()) &&
		TestEqualSensitive(TEXT("Two logs trade names"), Files.Rows(Swapped, Cursors), FString(TEXT("history|quest|4|\ntrades|quest|2|\ntrades|stats|3|\n"))) &&
		TestEqualSensitive(TEXT("Totals trade names"), Files.Rows(Swapped, Totals), FString(TEXT("history|quest|10|\ntrades|stats|60|\n"))) &&
		TestEqualSensitive(TEXT("Sequences trade too"), Files.Rows(Swapped, TEXT("SELECT name,seq FROM sqlite_sequence ORDER BY name")),
			FString(TEXT("history|5|\ntrades|3|\n")));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRenameCostTest, "UnrealExtendedSQL.Stress.Upgrade.RenameCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Every open repeats the repair. Years of recorded renames must not multiply with the rows of the world. */
bool FESQLStressRenameCostTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const int32 Rows = 10000 * Files.Scale;
	const auto Measure = [&](int32 Renames) -> int64
	{
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("cost");
		auto& Release = Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = TEXT("CREATE TABLE note(id INTEGER PRIMARY KEY,item TEXT,token TEXT) STRICT;");
		Plan.CatalogPath = Files.Next();
		if (!Files.Change(Plan.CatalogPath, TEXT("CREATE TABLE item(id TEXT PRIMARY KEY) STRICT;INSERT INTO item VALUES('kept')"), true)) return -1;
		for (int32 I = 0; I < Renames; ++I) Release.Renames.Add({TEXT("item"), FString::Printf(TEXT("old_%d"), I), TEXT("kept")});
		Release.References.Add({TEXT("note"), TEXT("item"), TEXT("item"), TEXT("id"), EESQLRemoved::Drop, {}});
		FESQLReference Embedded{TEXT("note"), TEXT("token"), TEXT("item"), TEXT("id"), EESQLRemoved::Clear, {}};
		Embedded.Prefix = TEXT("to/");
		Embedded.SuffixSeparator = TEXT("|");
		Release.References.Add(Embedded);
		FESQLUpgradeReport Report;
		const FString World = Files.Next(), Opened = Files.Next();
		if (!FESQLWorld::Prepare(Plan, {}, World, Report).IsSuccess() || !Files.Change(World, FString::Printf(
			TEXT("INSERT INTO note SELECT x,'kept','to/kept|'||x FROM (WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<%d) SELECT x FROM c);")
			TEXT("UPDATE note SET item='old_0',token='to/old_0|a|b' WHERE id=7"), Rows))) return -1;
		FStepCounter Counter;
		const auto Result = FESQLWorld::Prepare(Plan, World, Opened, Report);
		const int64 Steps = Counter.Steps;
		if (!TestTrue(Result.Message, Result.IsSuccess()) || !TestEqualSensitive(TEXT("The used rename is applied"),
			Files.Rows(Opened, TEXT("SELECT item,token FROM note WHERE id=7")), FString(TEXT("kept|to/kept|a|b|\n")))) return -1;
		return Steps;
	};
	const int64 Few = Measure(1), Many = Measure(400);
	AddInfo(FString::Printf(TEXT("%d rows: %lld steps with 1 rename, %lld with 400"), Rows, Few, Many));
	// Copying one row takes more than ten steps. Fewer would mean that the counter saw nothing.
	return TestTrue(TEXT("The counter works"), Few > Rows * 10) && TestTrue(FString::Printf(TEXT("400 recorded renames need %lld steps instead of %lld"), Many, Few), Few > 0 && Many > 0 && Many < Few * 2);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEpochsTest, "UnrealExtendedSQL.Stress.Upgrade.RestoredEpochs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A restore starts a new request epoch. No request can reach an older receipt again, so none may pile up. */
bool FESQLStressEpochsTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("epochs");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY) STRICT;");
	FESQLUpgradeReport Report;
	FString World = Files.Next();
	if (!FESQLWorld::Prepare(Plan, {}, World, Report).IsSuccess()) return false;
	const FString Play = TEXT("INSERT INTO esql_request(epoch,player,number,name,last_seen) ")
		TEXT("WITH RECURSIVE c(x) AS (SELECT 0 UNION ALL SELECT x+1 FROM c WHERE x<128) ")
		TEXT("SELECT epoch,'player_'||p.value,x,'buy',128 FROM esql_meta,c,json_each('[1,2,3,4]') AS p");
	const int64 Limit = 4 * 129;
	for (int32 Restore = 1; Restore <= 25 * Files.Scale; ++Restore)
	{
		const FString Next = Files.Next();
		if (!TestTrue(TEXT("Four players fill their retry window"), Files.Change(World, Play)) ||
			!TestTrue(TEXT("Restore"), FESQLWorld::Prepare(Plan, World, Next, Report, true).IsSuccess())) return false;
		World = Next;
	}
	const FString Kept = Files.Rows(World, TEXT("SELECT count(*) FROM esql_request"));
	return TestTrue(FString::Printf(TEXT("%s receipts remain after %lld epochs"), *Kept.TrimEnd(), Report.Epoch), FCString::Atoi64(*Kept) <= Limit);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressUnknownIdsTest, "UnrealExtendedSQL.Stress.Upgrade.UnknownIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Only the recorded ID may stay as history. A similar one is unknown and must be named. */
bool FESQLStressUnknownIdsTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	for (const TCHAR* Id : {TEXT("Cut"), TEXT("CUT"), TEXT("cut "), TEXT(" cut"), TEXT("cuts"), TEXT("cu"), TEXT("cut'"), TEXT("c\u00fct")})
	{
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("unknown");
		auto& Release = Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = TEXT("CREATE TABLE history(id INTEGER PRIMARY KEY,item TEXT) STRICT;");
		Release.Renames.Add({TEXT("item"), TEXT("cut"), {}});
		Release.References.Add({TEXT("history"), TEXT("item"), TEXT("item"), TEXT("id"), EESQLRemoved::Keep, {}});
		Plan.CatalogPath = Files.Next();
		FESQLUpgradeReport Report;
		const FString World = Files.Next();
		if (!Files.Change(Plan.CatalogPath, TEXT("CREATE TABLE item(id TEXT PRIMARY KEY) STRICT;INSERT INTO item VALUES('kept')"), true) ||
			!FESQLWorld::Prepare(Plan, {}, World, Report).IsSuccess() ||
			!Files.Change(World, TEXT("INSERT INTO history VALUES(1,'cut'),(2,'kept')"))) return false;
		TestTrue(TEXT("The removed ID stays"), FESQLWorld::Prepare(Plan, World, Files.Next(), Report).IsSuccess());
		if (!Files.Change(World, TEXT("INSERT INTO history VALUES(3,") + Literal(Id) + TEXT(")"))) return false;
		const auto Result = FESQLWorld::Prepare(Plan, World, Files.Next(), Report);
		const FString Name = FString(TEXT("history.item=")) + Id;
		TestTrue(FString::Printf(TEXT("'%s' is reported"), Id), Result.Status == EESQLStatus::UpgradeFailed &&
			Report.Unresolved.ContainsByPredicate([&Name](const FString& Entry) { return Entry.Equals(Name); }));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReopenableNamesTest, "UnrealExtendedSQL.Stress.Upgrade.ReopenableNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Every world that can be created can be opened again. A refusal has to come before players own saves. */
bool FESQLStressReopenableNamesTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const TCHAR* Schemas[] = {
		TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER) STRICT;"),
		TEXT("CREATE TABLE \"order\"(\"group\" TEXT PRIMARY KEY,\"index\" INTEGER,\"select\" INTEGER) STRICT;"),
		TEXT("CREATE TABLE Pilot(id TEXT PRIMARY KEY) STRICT;"),
		TEXT("CREATE TABLE pilot(Id TEXT PRIMARY KEY) STRICT;"),
		TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,\"last name\" TEXT) STRICT;"),
		TEXT("CREATE TABLE \"2nd_pilot\"(id TEXT PRIMARY KEY) STRICT;"),
		TEXT("CREATE TABLE _pilot(id TEXT PRIMARY KEY) STRICT;"),
		TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,_note TEXT) STRICT;")};
	int32 Created = 0;
	for (const TCHAR* Schema : Schemas)
	{
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("names");
		auto& Release = Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = Schema;
		FESQLUpgradeReport Report;
		const FString World = Files.Next();
		const auto Made = FESQLWorld::Prepare(Plan, {}, World, Report);
		if (!Made.IsSuccess()) continue;
		++Created;
		const auto Again = FESQLWorld::Prepare(Plan, World, Files.Next(), Report);
		TestTrue(FString::Printf(TEXT("%s was created and then refused. %s"), Schema, *Again.Message), Again.IsSuccess());
	}
	return TestTrue(TEXT("Ordinary names and SQL keywords work"), Created >= 2);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMissingTablesTest, "UnrealExtendedSQL.Stress.Upgrade.MissingTables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A save that lost a table, or holds something else under its name, must not come out of an upgrade with an empty one. */
bool FESQLStressMissingTablesTest::RunTest(const FString&)
{
	using namespace ESQL::StressUpgrade;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("whole");
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY) STRICT;CREATE TABLE bag(id INTEGER PRIMARY KEY AUTOINCREMENT,item TEXT) STRICT;")
		TEXT("CREATE INDEX bag_item ON bag(item);CREATE VIEW full_bag AS SELECT * FROM bag;");
	First.WorldSeed = TEXT("INSERT INTO pilot VALUES('ada') ON CONFLICT(id) DO NOTHING;INSERT INTO bag(id,item) VALUES(1,'rope') ON CONFLICT(id) DO NOTHING;");
	FESQLUpgradeReport Report;
	const FString World = Files.Next();
	if (!TestTrue(TEXT("Create"), FESQLWorld::Prepare(Plan, {}, World, Report).IsSuccess())) return false;
	FESQLRelease Next = First;
	Next.Version = 2;
	Next.WorldSeed.Reset();
	Next.Schema = First.Schema + TEXT("CREATE TABLE stash(id INTEGER PRIMARY KEY,item TEXT) STRICT;");
	FESQLWorldPlan Later = Plan;
	Later.Releases.Add(Next);
	struct FCase { const TCHAR* Edit; const TCHAR* Table; };
	const FCase Cases[] = {{TEXT(""), nullptr}, {TEXT("DROP VIEW full_bag;DROP INDEX bag_item;"), nullptr}, {TEXT("CREATE INDEX extra ON pilot(id);"), nullptr},
		{TEXT("DROP VIEW full_bag;DROP TABLE bag;"), TEXT("bag")}, {TEXT("DROP VIEW full_bag;DROP TABLE bag;CREATE VIEW bag AS SELECT 1 AS id,'rope' AS item;"), TEXT("bag")},
		// The next release brings a table of this name. Its rows cannot have come from a game that did not know it.
		{TEXT("CREATE TABLE stash(id INTEGER PRIMARY KEY,item TEXT);INSERT INTO stash VALUES(1,'crown');"), TEXT("stash")}};
	for (const FCase& Case : Cases)
		for (const auto* Target : {&Plan, &Later})
		{
			const FString Save = Files.Next(), Out = Files.Next();
			IFileManager::Get().Copy(*Save, *World);
			if (!TestTrue(TEXT("Edit"), Files.Change(Save, Case.Edit))) return false;
			const auto Result = FESQLWorld::Prepare(*Target, Save, Out, Report);
			const FString Where = FString::Printf(TEXT("'%s' to release %d. "), Case.Edit, Target->Releases.Num());
			if (!Case.Table) TestTrue(Where + Result.Message, Result.IsSuccess() && Files.Rows(Out, TEXT("SELECT item FROM bag")) == TEXT("rope|\n"));
			else TestTrue(Where + TEXT("The table is named. ") + Result.Message, !Result.IsSuccess() && Result.Message.Contains(Case.Table) && !FPaths::FileExists(Out));
		}
	return true;
}

#endif
