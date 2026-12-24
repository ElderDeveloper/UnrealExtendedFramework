// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IncludeSQLite.h"
#include "Input/DragAndDrop.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"

namespace ESQL::Window::FileTests
{
namespace
{
	const ANSICHAR* ShopScript =
		"CREATE TABLE region(id TEXT PRIMARY KEY NOT NULL, title TEXT NOT NULL);"
		"CREATE TABLE mission(id TEXT PRIMARY KEY NOT NULL, region TEXT REFERENCES region(id), reward INTEGER NOT NULL DEFAULT 5 CHECK (reward>=0), big INTEGER, share REAL,"
		" notes_json TEXT DEFAULT '{\"a\":1}', picture BLOB, twice INTEGER GENERATED ALWAYS AS (reward*2) VIRTUAL);"
		"CREATE INDEX mission_reward ON mission(reward DESC);"
		"CREATE TABLE log(line TEXT, at);"
		"CREATE VIEW rich AS SELECT id,reward FROM mission WHERE reward>10;"
		"INSERT INTO region VALUES('dusk','Dusk Valley'),('ember','Ember Peak');"
		"INSERT INTO mission(id,region,reward,big,share,notes_json,picture) VALUES('array','dusk',110,9223372036854775807,1.0,'{\"stops\":[1,2],\"name\":\"x\"}',x'00ff10'),"
		"('beacon','ember',7,NULL,0.5,NULL,NULL),('cavern',NULL,20,-3,NULL,'[]',NULL);"
		"INSERT INTO log VALUES('one',1),('two',2),('one',1);";

	/** Runs SQL on a file past the window. The last value of the result comes back as text. */
	FString Sql(const FString& Path, const ANSICHAR* Text)
	{
		sqlite3* Db = nullptr;
		FString Result;
		ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
		if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE | (FPaths::FileExists(Path) ? 0 : SQLITE_OPEN_CREATE), "esql-fs") != SQLITE_OK) return TEXT("Cannot open");
		const auto Take = [](void* Out, int Count, char** Values, char**) { *static_cast<FString*>(Out) = Count && Values[Count - 1] ? UTF8_TO_TCHAR(Values[Count - 1]) : TEXT("NULL"); return 0; };
		return sqlite3_exec(Db, Text, Take, &Result, nullptr) == SQLITE_OK ? Result : FString(UTF8_TO_TCHAR(sqlite3_errmsg(Db)));
	}

	/** A database in the folder of a copied project, and a window that opens it. */
	struct FOpened
	{
		FProjectCopy Project;
		FString Path = Project.Root / TEXT("game data.db");
		FString Made = Sql(Path, ShopScript);
		FDriver D{Project};

		bool Open(const FString& File = {})
		{
			D.Window().Outside.PickFile = [Wanted = File.IsEmpty() ? Path : File](const FString&, const FString&, const FString&, FString& Out) { Out = Wanted; return true; };
			return D.Click(TEXT("openFile")) && D.Window().GetGuest().IsValid();
		}
		TArray<uint8> Bytes() const { TArray<uint8> Data; FFileHelper::LoadFileToArray(Data, *Path); return Data; }
		FString Message() const { return D.Window().Message(); }
		/** The file that the last save has replaced. The test leaves nothing in the project's folder. */
		TArray<uint8> TakeBackup()
		{
			TArray<uint8> Data;
			D.Click(TEXT("fileInfo"));
			if (const auto Line = D.Find(TEXT("fileFolder:backup")))
			{
				FFileHelper::LoadFileToArray(Data, *Line->Tip);
				IFileManager::Get().Delete(*Line->Tip);
			}
			D.Click(TEXT("dismiss"));
			return Data;
		}
	};

	/** The visible rows of the first table, "array | dusk | 110". */
	FString Lines(const FDriver& D)
	{
		TArray<FString> Result;
		const auto Tables = D.Grids();
		if (Tables.IsEmpty()) return {};
		for (const auto& Line : Items(*Tables[0]->AsObject(), TEXT("rows")))
		{
			TArray<FString> Cells;
			for (const auto& Value : Line->AsArray()) Cells.Add(Value->AsString());
			Result.Add(FString::Join(Cells, TEXT(" | ")));
		}
		return FString::Join(Result, TEXT("\n"));
	}
	/** What the window shows, for a check that failed. */
	FString Seen(const FDriver& D) { return FString::Printf(TEXT(" | %s | %s | %s"), *D.Error(), *D.Window().Message(), *Lines(D).Left(300)); }
	constexpr auto FileFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}
}


#define STEP(What, ...) if (!(__VA_ARGS__)) AddError(TEXT(What) + Seen(D))

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileOpenTest, "UnrealExtendedSQL.Window.File.Open", ESQL::Window::FileTests::FileFlags)

bool FESQLFileOpenTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	FOpened Of;
	auto& D = Of.D;
	const auto Before = Of.Bytes();
	D.Click(TEXT("open:region"));
	if (!TestTrue(TEXT("It opens. ") + Of.Message(), Of.Open())) return false;
	STEP("The first table with JSON is shown", Lines(D).StartsWith(TEXT("1 | array | dusk | 110 | 9223372036854775807 | 1 | 2 keys | BLOB · 3 bytes | 220")));
	STEP("Every object is listed", D.Label(TEXT("fileTable:1")) == TEXT("mission 3") && D.Label(TEXT("fileTable:3")) == TEXT("rich view"));
	STEP("The bar offers what can be done", D.IsDisabled(TEXT("dbSave")) && D.IsDisabled(TEXT("dbUndo")) && D.Has(TEXT("dbSaveAs")) && !D.Has(TEXT("save")) && !D.Has(TEXT("menu:File")));
	STEP("Search the objects by column", D.Type(TEXT("#treeFind"), TEXT("notes")) && D.Has(TEXT("fileTable:1")) && !D.Has(TEXT("fileTable:0")) && D.Type(TEXT("#treeFind"), TEXT("")));
	STEP("Only views", D.Pick(TEXT("bind:fileKind"), TEXT("Views")) && !D.Has(TEXT("fileTable:1")) && D.Click(TEXT("fileTable:3")));
	STEP("A view is only read", Lines(D) == TEXT("1 | array | 110\n2 | cavern | 20") && !D.Has(TEXT("dbRowNew")) && D.Words(TEXT("details")).Contains(TEXT("Read-only")));

	// The explorer lies over a narrow page until the user has chosen.
	D.Resize(FIntPoint(900, 800));
	STEP("Narrow", !D.Has(TEXT("fileTable:3")) && D.Click(TEXT("left")) && D.Click(TEXT("fileTable:3")) && !D.Has(TEXT("fileTable:3")) && Lines(D).StartsWith(TEXT("1 | array | 110")));
	D.Resize(FIntPoint(1600, 960));

	// Pages, filters and sorting
	D.Pick(TEXT("bind:fileKind"), TEXT("All relations"));
	D.Click(TEXT("fileTable:1"));
	STEP("Sort", D.Click(TEXT("fileSort:2")) && Lines(D).StartsWith(TEXT("1 | beacon")) && D.Click(TEXT("fileSort:2")) && Lines(D).StartsWith(TEXT("1 | array")));
	STEP("Filter all rows with Enter", D.Write(TEXT("#fileSearch"), TEXT("EMBER")) && D.Key(TEXT("Enter")) && Lines(D).StartsWith(TEXT("1 | beacon")) && D.Words(TEXT("work")).Contains(TEXT("1–1 of 1 filtered rows")));
	STEP("Nothing found", D.Write(TEXT("#fileSearch"), TEXT("zzz")) && D.Key(TEXT("Enter")) && D.Words(TEXT("work")).Contains(TEXT("No matches")) && D.IsDisabled(TEXT("dbRowEdit")) && D.Click(TEXT("fileClear")));

	// The inspector
	STEP("A structured value is a tree", D.Click(TEXT("fileCell:0:5")) && D.Has(TEXT("dbCellJFold:1")) && D.Click(TEXT("dbCellJFold:0")) && !D.Has(TEXT("dbCellJFold:1")) && D.Click(TEXT("dismiss")));
	STEP("Bytes are shown as such", D.Click(TEXT("fileCell:0:6")) && D.Words(TEXT("modal")).Contains(TEXT("00 ff 10")) && D.Click(TEXT("dismiss")));
	STEP("Check", D.Click(TEXT("fileCheck")) && Lines(D).Contains(TEXT("Quick check | ok")) && D.Click(TEXT("dismiss")));
	STEP("Scan", D.Click(TEXT("tab:schema")) && D.Click(TEXT("scanPaths")) && D.Words(TEXT("work")).Contains(TEXT("3 rows scanned · 2 paths")));
	for (const TCHAR* Tab : {TEXT("bp"), TEXT("net"), TEXT("pie")})
		STEP("A tab that needs a project says so", D.Click(FString(TEXT("tab:")) + Tab) && D.Words(TEXT("work")).Contains(TEXT("An opened file")) && !D.IsDisabled(TEXT("newProject")));
	STEP("It offers one", D.Click(TEXT("newProject")) && D.Value(TEXT("#dbName")) == TEXT("game_data") && D.Words(TEXT("modal")).Contains(TEXT("rows of game data.db go into")) && D.Click(TEXT("dismiss")));
	STEP("The opened file was only read", Of.Bytes() == Before);

	// Back to the project
	STEP("Close", D.Click(TEXT("endFile")) && D.Click(TEXT("closeFile")) && !D.Window().GetGuest().IsValid());
	STEP("The project is where it was", D.Window().Table == TEXT("region") && D.Has(TEXT("menu:File")) && D.Has(TEXT("open:region")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileRefuseTest, "UnrealExtendedSQL.Window.File.Refuse", ESQL::Window::FileTests::FileFlags)

bool FESQLFileRefuseTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	FOpened Of;
	auto& D = Of.D;
	const FString Text = Of.Project.Root / TEXT("text.db"), Damaged = Of.Project.Root / TEXT("damaged.db");
	FFileHelper::SaveStringToFile(FString::ChrN(500, 'x'), *Text);
	auto Bytes = Of.Bytes();
	for (int32 I = 100; I < Bytes.Num(); ++I) Bytes[I] = 7;
	FFileHelper::SaveArrayToFile(Bytes, *Damaged);
	STEP("No database", !Of.Open(Text) && D.Words(TEXT("modal")).Contains(TEXT("The header is not SQLite 3")));
	STEP("Another file can be chosen", D.Has(TEXT("openFile")) && !Of.Open(Damaged) && D.Words(TEXT("modal")).Contains(TEXT("cannot be read")) && D.Click(TEXT("dismiss")));
	STEP("No file", !Of.Open(Of.Project.Root / TEXT("missing.db")) && D.Words(TEXT("modal")).Contains(TEXT("Cannot find")) && D.Click(TEXT("dismiss")));
	STEP("The project stays", D.Window().IsOpen() && D.Has(TEXT("open:mission")));
	D.Window().Outside.PickFile = [](const FString&, const FString&, const FString&, FString&) { return false; };
	STEP("No choice changes nothing", D.Click(TEXT("openFile")) && !D.Window().HasModal());
	{
		// The user closes the dialog before the file is read.
		D.Window().Outside.PickFile = [&Of](const FString&, const FString&, const FString&, FString& Out) { Out = Of.Path; return true; };
		D.Window().Dispatch(TEXT("openFile"));
		STEP("Reading can be cancelled", D.Has(TEXT("abortOpen")));
		D.Window().Dispatch(TEXT("abortOpen"));
	}
	D.Settle();
	STEP("Cancel", !D.Window().GetGuest() && !D.Window().HasModal());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileRowsTest, "UnrealExtendedSQL.Window.File.Rows", ESQL::Window::FileTests::FileFlags)

bool FESQLFileRowsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	FOpened Of;
	auto& D = Of.D;
	if (!Of.Open()) { AddError(Of.Message()); return false; }
	const auto Line = [&D](int32 Index) { TArray<FString> All; Lines(D).ParseIntoArray(All, TEXT("\n")); return All.IsValidIndex(Index) ? All[Index] : FString(); };

	// A mistake keeps the dialog and what was typed.
	STEP("Edit", D.Click(TEXT("row:1")) && D.Click(TEXT("dbRowEdit")) && D.Value(TEXT("#dbValue2")) == TEXT("7") && !D.Has(TEXT("#dbValue7")));
	STEP("No number", D.Write(TEXT("#dbValue2"), TEXT("9223372036854775808")) && D.Click(TEXT("dbRowSave")) && Of.Message() == TEXT("reward · Enter a signed 64-bit integer.") && D.Value(TEXT("#dbValue2")) == TEXT("9223372036854775808"));
	STEP("A rule of the table", D.Write(TEXT("#dbValue2"), TEXT("-1")) && D.Click(TEXT("dbRowSave")) && Of.Message().Contains(TEXT("CHECK constraint failed")) && D.Window().HasModal());
	STEP("Save the row", D.Write(TEXT("#dbValue2"), TEXT("8")) && D.Click(TEXT("dbRowSave")) && !D.Window().HasModal() && Line(1).StartsWith(TEXT("2 | beacon | ember | 8 |")));
	STEP("Now there is something to save", D.Words(TEXT("toolbar")).Contains(TEXT("Unsaved changes")) && !D.IsDisabled(TEXT("dbSave")));
	STEP("Undo and redo", D.Key(TEXT("Ctrl+Z")) && Line(1).Contains(TEXT("| 7 |")) && D.IsDisabled(TEXT("dbUndo")) && !D.Words(TEXT("toolbar")).Contains(TEXT("Unsaved")) && D.Key(TEXT("Ctrl+Y")) && Line(1).Contains(TEXT("| 8 |")));

	// Typing chooses Value, and NULL is a choice of its own.
	STEP("Open by a double click", D.Click(TEXT("row:1"), true) && D.Value(TEXT("#dbMode3")) == TEXT("null"));
	STEP("Typing chooses the value", D.Write(TEXT("#dbValue3"), TEXT("5")) && D.Value(TEXT("#dbMode3")) == TEXT("value"));
	STEP("NULL", D.Pick(TEXT("#dbMode4"), TEXT("NULL")) && D.Click(TEXT("dbRowSave")) && Line(1) == TEXT("2 | beacon | ember | 8 | 5 | NULL | NULL | NULL | 16"));
	STEP("Find a column", D.Click(TEXT("dbRowEdit")) && D.Write(TEXT("#dbFilterRow"), TEXT("rew")) && D.Has(TEXT("#dbValue2")) && !D.Has(TEXT("#dbValue0")) && D.Words(TEXT("modal")).Contains(TEXT("1 of 8 columns")));
	STEP("Without a change nothing happens", D.Click(TEXT("dbRowSave")) && !D.Window().HasModal());

	// A new row takes the defaults, a copy the values.
	STEP("Add", D.Click(TEXT("dbRowNew")) && D.Value(TEXT("#dbMode2")) == TEXT("default") && D.Write(TEXT("#dbValue0"), TEXT("new")) && D.Click(TEXT("dbRowLookup:1")) && D.Has(TEXT("dbRowPick:1:1")));
	STEP("Choose a key", D.Write(TEXT("#dbLookup"), TEXT("emb")) && D.Key(TEXT("Enter")) && !D.Has(TEXT("dbRowPick:1:1")) && D.Click(TEXT("dbRowPick:1:0")) && D.Value(TEXT("#dbValue1")) == TEXT("ember") && D.Value(TEXT("#dbValue0")) == TEXT("new"));
	STEP("Added and shown", D.Click(TEXT("dbRowSave")) && Line(3) == TEXT("4 | new | ember | 5 | NULL | NULL | 1 key | NULL | 10") && D.Words(TEXT("details")).Contains(TEXT("new")));
	STEP("The key is taken", D.Click(TEXT("dbRowDuplicate")) && D.Click(TEXT("dbRowSave")) && Of.Message().Contains(TEXT("UNIQUE constraint failed")));
	STEP("Duplicate", D.Write(TEXT("#dbValue0"), TEXT("copy")) && D.Click(TEXT("dbRowSave")) && Lines(D).Contains(TEXT("copy | ember | 5")));
	STEP("Delete asks", D.Click(TEXT("dbRowDelete")) && D.Words(TEXT("modal")).Contains(TEXT("copy")) && D.Click(TEXT("dbRowConfirmDelete")) && !Lines(D).Contains(TEXT("copy")));

	// JSON as a tree
	D.Click(TEXT("row:0"));
	STEP("The tree of a field", D.Click(TEXT("dbRowEdit")) && D.Click(TEXT("dbRowJson:5")) && D.Click(TEXT("dbRowJSelect:3")) && D.Value(TEXT("#jVal")) == TEXT("2"));
	STEP("Change a value", D.Write(TEXT("#jVal"), TEXT("2.50")) && D.Click(TEXT("dbRowJUpdate")) && D.Click(TEXT("dbRowDown")) == false && D.Click(TEXT("dbRowUp")));
	STEP("Add a key", D.Click(TEXT("dbRowJSelect:0")) && D.Click(TEXT("dbRowJAdd:0")) && D.Focused() == TEXT("#dbKey") && D.Write(TEXT("#dbKey"), TEXT("more")) && D.Write(TEXT("#jVal"), TEXT("text")));
	STEP("Raw text keeps it", D.Click(TEXT("dbRowRaw")) && TestEqual(TEXT("The text"), D.Value(TEXT("#dbRawText")), TEXT("{\"stops\":[2.50,1],\"name\":\"x\",\"more\":\"text\"}")));
	STEP("Broken text is not taken", D.Write(TEXT("#dbRawText"), TEXT("{")) && D.Click(TEXT("dbRowUseJson")) && D.Has(TEXT("#dbRawText")) && !Of.Message().IsEmpty() && D.Write(TEXT("#dbRawText"), TEXT("[1.10]")));
	STEP("Use it", D.Click(TEXT("dbRowUseJson")) && D.Value(TEXT("#dbValue5")) == TEXT("[1.10]") && D.Click(TEXT("dbRowSave")) && Line(0).Contains(TEXT("| 1 item |")));

	// Two rows with the same content, and a file that has no key at all.
	STEP("A table without a key", D.Click(TEXT("fileTable:0")) && D.Click(TEXT("row:2")) && D.Key(TEXT("Delete")) && D.Click(TEXT("dbRowConfirmDelete")) && Lines(D) == TEXT("1 | one | 1\n2 | two | 2"));
	TestEqual(TEXT("The opened file never changed"), Sql(Of.Path, "SELECT count(*)||' '||(SELECT reward FROM mission WHERE id='beacon') FROM log"), TEXT("3 7"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileSchemaTest, "UnrealExtendedSQL.Window.File.Schema", ESQL::Window::FileTests::FileFlags)

bool FESQLFileSchemaTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	FOpened Of;
	auto& D = Of.D;
	if (!Of.Open() || !D.Click(TEXT("tab:schema"))) { AddError(Of.Message()); return false; }
	const auto Apply = [&D] { return D.Click(TEXT("dbSchemaReview")) && D.Click(TEXT("dbSchemaApply")) && !D.Window().HasModal(); };
	STEP("Columns", Lines(D).Contains(TEXT("1 id | TEXT | TEXT | TEXT | Yes | —")) && Lines(D).Contains(TEXT("notes_json | TEXT | TEXT | JSON | No | '{\"a\":1}'")));
	STEP("Relations", D.Click(TEXT("fileMode:links")) && D.Label(TEXT("fileTable:2")).Contains(TEXT("region")));
	STEP("Indexes", D.Click(TEXT("fileMode:indexes")) && D.Words(TEXT("work")).Contains(TEXT("reward DESC · BINARY")));
	STEP("SQL", D.Click(TEXT("fileMode:ddl")) && D.Words(TEXT("work")).Contains(TEXT("Current SQLite definition")));

	// A new table
	STEP("New table", D.Click(TEXT("dbSchemaNew")) && D.Click(TEXT("dbSchemaReview")) && Of.Message() == TEXT("Enter a table name without control characters."));
	STEP("A taken name", D.Write(TEXT("#dbTableName"), TEXT("Region")) && D.Click(TEXT("dbSchemaReview")) && Of.Message().Contains(TEXT("already used")) && D.Write(TEXT("#dbTableName"), TEXT("crew")));
	STEP("Columns of the form", D.Click(TEXT("dbSchemaPlus")) && D.Write(TEXT("db-col:name:1"), TEXT("home")) && D.Pick(TEXT("#dbRef"), TEXT("region.id")) && D.Pick(TEXT("#dbOnDelete"), TEXT("CASCADE")) &&
		D.Click(TEXT("dbSchemaPlus")) && D.Write(TEXT("db-col:name:2"), TEXT("data")) && D.Pick(TEXT("db-col:type:2"), TEXT("JSON")) && D.Value(TEXT("#dbDefault")) == TEXT("{}") && D.Click(TEXT("dbSchemaUp:2")));
	STEP("Back keeps the form", D.Click(TEXT("dbSchemaReview")) && D.Words(TEXT("modal")).Contains(TEXT("ON DELETE CASCADE")) && D.Click(TEXT("dbSchemaBack")) && D.Value(TEXT("db-col:name:1")) == TEXT("data") && D.Value(TEXT("#dbTableName")) == TEXT("crew"));
	STEP("Create it", Apply() && D.Label(TEXT("fileTable:0")) == TEXT("crew 0") && Lines(D).Contains(TEXT("data | TEXT | TEXT | JSON | No | '{}'")));
	STEP("Rename it", D.Click(TEXT("dbSchemaMenu")) && D.Click(TEXT("dbSchemaRenameTable")) && D.Write(TEXT("#dbNewName"), TEXT("staff")) && Apply() && D.Has(TEXT("fileTable:4")));

	// A column of a table with rows
	D.Click(TEXT("fileTable:1"));
	if (!D.Has(TEXT("fileColumn:5"))) D.Click(TEXT("tab:schema"));
	STEP("Add a column", D.Click(TEXT("dbSchemaAdd")) && D.Write(TEXT("db-col:name:0"), TEXT("rank")) && D.Click(TEXT("db-col:required:0")) && D.Click(TEXT("dbSchemaReview")) && Of.Message().Contains(TEXT("needs a default for the 3 existing rows")));
	STEP("With a default", D.Click(TEXT("#dbDefaultOn")) && D.Write(TEXT("#dbDefault"), TEXT("it's")) && Apply() && Lines(D).Contains(TEXT("rank | TEXT | TEXT | TEXT | Yes | 'it''s'")));
	STEP("Edit a column", D.Click(TEXT("fileColumn:2")) && D.Click(TEXT("dbColumnEdit")) && D.Value(TEXT("#dbColDefault")) == TEXT("5") && D.Click(TEXT("dbSchemaReview")) && Of.Message().Contains(TEXT("Change at least one setting")));
	STEP("The preview follows", D.Write(TEXT("#dbColDefault"), TEXT("6")) && D.Words(TEXT("modal")).Contains(TEXT("DEFAULT 6")) && Apply() && Lines(D).Contains(TEXT("reward | INTEGER | INTEGER | INTEGER | Yes | 6")));
	STEP("Its index and its rows are still there", D.Click(TEXT("fileMode:indexes")) && D.Words(TEXT("work")).Contains(TEXT("mission_reward")) && D.Click(TEXT("tab:data")) && Lines(D).StartsWith(TEXT("1 | array | dusk | 110")) && D.Click(TEXT("tab:schema")));

	// Indexes
	D.Click(TEXT("fileMode:columns"));
	STEP("Create an index", D.Click(TEXT("dbSchemaMenu")) && D.Click(TEXT("dbSchemaIndex")) && D.Click(TEXT("index-col:0")) && D.Pick(TEXT("#dbIndexSort0"), TEXT("DESC")) && D.Click(TEXT("#dbUnique")) && D.Write(TEXT("#dbIndexName"), TEXT("both")) &&
		D.Click(TEXT("dbSchemaReview")) && D.Words(TEXT("modal")).Contains(TEXT("CREATE UNIQUE INDEX \"both\"")) && D.Words(TEXT("modal")).Contains(TEXT("\"id\" DESC")) && D.Click(TEXT("dbSchemaApply")));
	STEP("Drop the other", D.Click(TEXT("dbSchemaMenu")) && D.Click(TEXT("dbSchemaDropIndex")) && D.Pick(TEXT("#dbIndexChoice"), TEXT("mission_reward")) && Apply() && D.Click(TEXT("fileMode:indexes")) && !D.Words(TEXT("work")).Contains(TEXT("mission_reward")));

	// Removal
	D.Click(TEXT("fileMode:columns"));
	STEP("Drop a column", D.Click(TEXT("fileColumn:4")) && D.Click(TEXT("dbSchemaMenu")) && D.Click(TEXT("dbSchemaDropColumn")) && Apply() && !Lines(D).Contains(TEXT("share")));
	STEP("Rename a column", D.Click(TEXT("fileColumn:3")) && D.Click(TEXT("dbSchemaRenameColumn")) && D.Value(TEXT("#dbNewName")) == TEXT("big") && D.Write(TEXT("#dbNewName"), TEXT("large")) && Apply() && Lines(D).Contains(TEXT("large | INTEGER")));
	D.Click(TEXT("fileTable:2"));
	D.Click(TEXT("tab:schema"));
	STEP("A table in use stays", D.Click(TEXT("dbSchemaMenu")) && D.Click(TEXT("dbSchemaDropTable")) && D.Click(TEXT("dbSchemaReview")) && Of.Message().Contains(TEXT("Used by mission.region")) && D.Click(TEXT("dismiss")));

	// Any SQL, all or nothing
	STEP("SQL", D.Click(TEXT("dbSQL")) && D.Write(TEXT("#dbWriteSQL"), TEXT("DELETE FROM log; SELECT 1")) && D.Click(TEXT("dbRunSQL")) && Of.Message().Contains(TEXT("Use Queries for SELECT")));
	STEP("One step", D.Write(TEXT("#dbWriteSQL"), TEXT("DELETE FROM log; INSERT INTO log VALUES('new',1)")) && D.Click(TEXT("dbRunSQL")) && D.Label(TEXT("fileTable:0")) == TEXT("log 1") && D.Click(TEXT("dbUndo")) && D.Label(TEXT("fileTable:0")) == TEXT("log 3"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileSaveTest, "UnrealExtendedSQL.Window.File.Save", ESQL::Window::FileTests::FileFlags)

bool FESQLFileSaveTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	FOpened Of;
	auto& D = Of.D;
	auto& W = D.Window();
	if (!Of.Open()) { AddError(Of.Message()); return false; }
	const auto Edit = [&D](const TCHAR* Reward) { return D.Click(TEXT("row:1")) && D.Click(TEXT("dbRowEdit")) && D.Write(TEXT("#dbValue2"), Reward) && D.Click(TEXT("dbRowSave")) && !D.Window().HasModal(); };
	const auto Stored = [&Of] { return Sql(Of.Path, "SELECT reward FROM mission WHERE id='beacon'"); };
	const auto Before = Of.Bytes();
	STEP("Nothing to save", D.Key(TEXT("Ctrl+S")) && Of.Message() == TEXT("There are no unsaved changes."));
	STEP("Edit", Edit(TEXT("8")) && Stored() == TEXT("7"));

	// The tab does not close over unsaved changes.
	TestFalse(TEXT("Closing asks"), CanClose(D.Root()));
	D.Settle();
	STEP("The question", D.Words(TEXT("modal")).Contains(TEXT("unsaved database changes")) && D.Label(TEXT("closeFile")) == TEXT("Discard changes") && D.Click(TEXT("dismiss")));

	STEP("Save", D.Key(TEXT("Ctrl+S")) && Stored() == TEXT("8") && D.IsDisabled(TEXT("dbSave")) && Of.Message().Contains(TEXT("Backups")));
	STEP("Now the tab may close", CanClose(D.Root()));
	STEP("The backup holds the old file, byte for byte", Of.TakeBackup() == Before);
	STEP("Undo after a save is a change again", D.Click(TEXT("dbUndo")) && !D.IsDisabled(TEXT("dbSave")) && !CanClose(D.Root()) && D.Click(TEXT("dismiss")) && D.Click(TEXT("dbRedo")) && D.IsDisabled(TEXT("dbSave")));

	// Somebody else writes to the file.
	Sql(Of.Path, "UPDATE mission SET reward=99 WHERE id='beacon'");
	STEP("Another program's change is not overwritten", Edit(TEXT("9")) && D.Click(TEXT("dbSave")) && Of.Message().Contains(TEXT("Another program changed game data.db")) && Stored() == TEXT("99"));
	const FString Copy = Of.Project.Root / TEXT("copy.db");
	W.Outside.SaveFile = [Copy](const FString&, const FString&, const FString&, const FString&, FString& Out) { Out = Copy; return true; };
	STEP("A bad name", D.Click(TEXT("dbSaveAs")) && D.Write(TEXT("#dbOutputName"), TEXT("a/b.db")) && D.Click(TEXT("dbDownload")) && Of.Message().Contains(TEXT("valid filename")));
	STEP("Save a copy", D.Write(TEXT("#dbOutputName"), TEXT("copy.db")) && D.Key(TEXT("Enter")) && Sql(Copy, "SELECT reward FROM mission WHERE id='beacon'") == TEXT("9") && CanClose(D.Root()));
	TArray<uint8> Kept;
	STEP("The bytes of the file as it was opened", D.Click(TEXT("fileInfo")) && D.Click(TEXT("fileDownload")) && FFileHelper::LoadFileToArray(Kept, *Copy) && Kept == Before);
	D.Click(TEXT("dismiss"));

	// Another file asks first, and a dropped one opens as well.
	STEP("Edit again", Edit(TEXT("10")) && Of.Open(Copy) && D.Words(TEXT("modal")).Contains(TEXT("Unsaved database changes will be lost")));
	STEP("Open it", D.Click(TEXT("openFile:sure")) && D.Label(TEXT("fileInfo")) == TEXT("copy.db") && D.IsDisabled(TEXT("dbUndo")));
	W.Dropped({Of.Path, Copy});
	STEP("One file at a time", Of.Message().Contains(TEXT("single, self-contained")));
	W.Dropped({Of.Path});
	D.Settle();
	STEP("Dropped", D.Click(TEXT("openFile:sure")) && D.Label(TEXT("fileInfo")) == TEXT("game data.db") && Lines(D).Contains(TEXT("| 99 |")));

	// A new project from what is shown
	STEP("New project", D.Click(TEXT("fileInfo")) && D.Click(TEXT("newProject")) && D.Value(TEXT("#dbName")) == TEXT("game_data") && D.Words(TEXT("modal")).Contains(TEXT("rows of game data.db go into")) && D.Click(TEXT("dismiss")));
	STEP("Close", D.Click(TEXT("endFile")) && D.Click(TEXT("closeFile")) && W.IsOpen() && !W.GetGuest());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileQueryTest, "UnrealExtendedSQL.Window.File.Query", ESQL::Window::FileTests::FileFlags)

/** The query page of the project, on the shown version of a file. */
bool FESQLFileQueryTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	FOpened Of;
	auto& D = Of.D;
	auto& W = D.Window();
	// The project keeps its own open query, with what the user has not saved.
	STEP("A query of the project", D.Click(TEXT("tab:query")) && D.Click(TEXT("manual")) && D.Write(TEXT("#sqlText"), TEXT("SELECT 'of the project'")));
	const FString Before = W.Query;
	if (!Of.Open()) { AddError(Of.Message()); return false; }
	STEP("An unsaved edit", D.Click(TEXT("row:1")) && D.Click(TEXT("dbRowEdit")) && D.Write(TEXT("#dbValue2"), TEXT("8")) && D.Click(TEXT("dbRowSave")));
	STEP("The graph of the open table runs by itself", D.Click(TEXT("tab:query")) && D.Value(TEXT("vq:table")) == TEXT("mission") && Lines(D).Contains(TEXT("beacon | ember | 8")));
	STEP("Nothing is saved here", D.IsDisabled(TEXT("saveQuery")) && D.IsDisabled(TEXT("resetQuery")) && D.IsDisabled(TEXT("nameQuery")) && D.Find(TEXT("nameQuery"))->Tip == TEXT("Belongs to a project"));
	STEP("Join by the foreign key", D.Pick(TEXT("vq:join"), TEXT("region")) && D.Value(TEXT("vq:left")) == TEXT("a.region") && D.Value(TEXT("vq:right")) == TEXT("b.id") && D.Click(TEXT("proj:region_title")) && D.Click(TEXT("run")) && Lines(D).Contains(TEXT("Ember Peak")));
	STEP("A parameter with the keys that exist", D.Pick(TEXT("vq:where"), TEXT("a.region")) && D.Pick(TEXT("param:region"), TEXT("dusk")) && D.Click(TEXT("run")) && Lines(D).Contains(TEXT("array")) && !Lines(D).Contains(TEXT("beacon")));
	STEP("Plan", D.Click(TEXT("plan")) && Lines(D).Contains(TEXT("SCAN")) && D.Words(TEXT("details")).Contains(TEXT("1 of 100")));

	STEP("SQL", D.Click(TEXT("manual")) && D.Value(TEXT("#sqlText")).Contains(TEXT("FROM \"mission\" AS a")));
	STEP("Any name and any function", D.Write(TEXT("#sqlText"), TEXT("SELECT id AS \"The ID\", notes_json, date('2026-01-01') AS day FROM mission ORDER BY id")) && D.Click(TEXT("run")) && Lines(D).Contains(TEXT("| 2026-01-01")));
	STEP("A JSON cell opens", D.Click(TEXT("resultJson:0:1")) && D.Words(TEXT("modal")).Contains(TEXT("stops")) && D.Click(TEXT("dismiss")));
	STEP("It only reads", D.Write(TEXT("#sqlText"), TEXT("DELETE FROM log")) && D.Click(TEXT("run")) && D.Words(TEXT("work")).Contains(TEXT("only reads")));
	STEP("Edit SQL takes the text", D.Click(TEXT("dbSQL")) && D.Value(TEXT("#dbWriteSQL")) == TEXT("DELETE FROM log") && D.Click(TEXT("dbRunSQL")) && !W.HasModal() && D.Label(TEXT("fileTable:0")) == TEXT("log 0"));
	STEP("The page follows the new version", D.Write(TEXT("#sqlText"), TEXT("SELECT count(*) AS n FROM log")) && D.Click(TEXT("run")) && Lines(D) == TEXT("0"));
	STEP("And the one before it", D.Click(TEXT("dbUndo")) && D.Click(TEXT("run")) && Lines(D) == TEXT("3"));
	STEP("Another table", D.Click(TEXT("fileTable:2")) && D.Value(TEXT("vq:table")) == TEXT("region"));
	STEP("A reference of two columns", D.Click(TEXT("dbSQL")) && D.Write(TEXT("#dbWriteSQL"), TEXT("CREATE TABLE parent(a INT, b INT, PRIMARY KEY(a,b)); CREATE TABLE child(x INT, y INT, FOREIGN KEY(x,y) REFERENCES parent)")) && D.Click(TEXT("dbRunSQL")) &&
		D.Pick(TEXT("vq:table"), TEXT("child")) && D.Pick(TEXT("vq:join"), TEXT("parent")) && D.Value(TEXT("vq:left")) == TEXT("a.x") && D.Value(TEXT("vq:left:0.1")) == TEXT("a.y") && D.Value(TEXT("vq:right:0.1")) == TEXT("b.b"));

	STEP("Close", D.Click(TEXT("endFile")) && D.Click(TEXT("closeFile")) && !W.GetGuest());
	STEP("The project's query waited", W.Query == Before && W.Tab == TEXT("query") && D.Value(TEXT("#sqlText")) == TEXT("SELECT 'of the project'"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFileLargeTest, "UnrealExtendedSQL.Window.File.Large", ESQL::Window::FileTests::FileFlags)

/** The window goes on while the tool reads and writes a large file. -ESQLLarge=<file> measures one of your own, on a copy. */
bool FESQLFileLargeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FileTests;
	// The whole PC can stop for a moment while other programs work. The window itself would hold at the same action every time.
	const auto Run = [this]
	{
		TSet<FString> Held;
		FOpened Of;
		auto& D = Of.D;
		auto& W = D.Window();
		FString Given;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ESQLLarge="), Given)) IFileManager::Get().Copy(*Of.Path, *Given);
		else Sql(Of.Path, "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<60000) INSERT INTO log SELECT 'line '||i, i FROM n");
		const auto Measure = [&](const TCHAR* What, const FString& Command)
		{
			const double Start = FPlatformTime::Seconds();
			double Longest = 0;
			int32 Frames = 0;
			W.Dispatch(Command);
			Longest = FPlatformTime::Seconds() - Start;
			while ((W.IsWaiting() || W.IsBusy()) && FPlatformTime::Seconds() - Start < 60)
			{
				const double Before = FPlatformTime::Seconds();
				D.Frame();
				++Frames;
				Longest = FMath::Max(Longest, FPlatformTime::Seconds() - Before);
				FPlatformProcess::Sleep(.002f);
			}
			D.Settle();
			const double Total = FPlatformTime::Seconds() - Start;
			AddInfo(FString::Printf(TEXT("%s: %.0f ms, longest frame %.0f ms of %d"), What, Total * 1000, Longest * 1000, Frames));
			if (Total > 1 && Longest >= Total / 2) Held.Add(What);
			return !W.HasModal() || W.Message().IsEmpty();
		};
		W.Outside.PickFile = [&Of](const FString&, const FString&, const FString&, FString& Out) { Out = Of.Path; return true; };
		STEP("Open", Measure(TEXT("Open"), TEXT("openFile")) && W.GetGuest().IsValid());
		if (!W.GetGuest()) return Held;
		// The table with the most rows.
		int32 Most = -1;
		FString Largest;
		for (const FString& Id : W.Ids(TEXT("fileTable:")))
		{
			FString Name, Rows;
			D.Label(Id).Split(TEXT(" "), &Name, &Rows, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			if (FCString::Atoi(*Rows) > Most) { Most = FCString::Atoi(*Rows); Largest = Id; }
		}
		STEP("Page", Measure(TEXT("Page"), Largest) && Most > 100);
		STEP("Next page", Measure(TEXT("Next page"), TEXT("fileNext")) && D.Words(TEXT("work")).Contains(TEXT("101–200 of")));
		W.SetValue(TEXT("#fileSearch"), TEXT("nothing like this"));
		STEP("Search", Measure(TEXT("Search"), TEXT("fileFind")) && D.Words(TEXT("work")).Contains(TEXT("No matches")));
		STEP("All rows", Measure(TEXT("All rows"), TEXT("fileClear")) && D.Has(TEXT("filePick:0")));
		STEP("Delete a row", D.Click(TEXT("dbRowDelete")) && Measure(TEXT("Delete a row"), TEXT("dbRowConfirmDelete")) && !D.IsDisabled(TEXT("dbUndo")));
		STEP("Undo", Measure(TEXT("Undo"), TEXT("dbUndo")));
		STEP("Redo", Measure(TEXT("Redo"), TEXT("dbRedo")));
		STEP("Save", Measure(TEXT("Save"), TEXT("dbSave")) && D.IsDisabled(TEXT("dbSave")));
		STEP("Backup", !Of.TakeBackup().IsEmpty());
		STEP("Close", Measure(TEXT("Close"), TEXT("closeFile")) && !W.GetGuest());
		return Held;
	};
	const TSet<FString> Held = Run();
	const TSet<FString> Again = Held.IsEmpty() ? Held : Run();
	for (const FString& What : Held) TestFalse(What + TEXT(" holds the window"), Again.Contains(What));
	return !HasAnyErrors();
}

#undef STEP
#endif
