// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Engine/DataTable.h"
#include "ESQLCook.h"
#include "ESQLDataTable.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Settings/ProjectPackagingSettings.h"
#include "Windows/WindowsHWrapper.h"

/** The change review and every command around it, on a private copy of the sample. Edits of other tabs come through their actions. */
namespace ESQL::Window::ChangesTests
{
namespace
{
	const auto WindowTest = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	TSharedPtr<FJsonObject> SetCell(FDriver& D, const TCHAR* Table, const TCHAR* Key, const TCHAR* Column, const TCHAR* Type, const FString& Value)
	{
		const auto Values = MakeShared<FJsonObject>();
		Values->SetObjectField(Column, Cell(Type, Value));
		const auto Reply = D.Window().Call(TEXT("row_apply"), Json({{TEXT("table"), Table}, {TEXT("op"), TEXT("update")}, {TEXT("key"), FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), Key))}}, {TEXT("values"), Values}}));
		D.Window().Redraw();
		D.Settle();
		return Reply;
	}

	/** Another person changes a file of the project. */
	bool Elsewhere(const FProjectCopy& Project, const TCHAR* File, const TCHAR* Old, const TCHAR* New)
	{
		const FString Text = Project.Read(File);
		return Text.Contains(Old, ESearchCase::CaseSensitive) && Project.Write(File, Text.Replace(Old, New, ESearchCase::CaseSensitive));
	}

	const TCHAR* MissionRows = TEXT("rows/mission.rows.sql");
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowReviewTest, "UnrealExtendedSQL.Window.Changes.Review", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowReviewTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Nothing to review. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.IsDisabled(TEXT("sync")) && D.IsDisabled(TEXT("discard")) && D.Words(TEXT("work")).Contains(TEXT("No local changes")));

	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("150"));
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("rewards"), TEXT("text"), TEXT(R"([{"item":"alloy","amount":7}])"));
	D.Window().Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("region")}, {TEXT("op"), TEXT("insert")}, {TEXT("values"), Json({{TEXT("id"), Cell(TEXT("text"), TEXT("abyss"))}, {TEXT("name"), Cell(TEXT("text"), TEXT("The Abyss"))}})}}));
	D.Window().Call(TEXT("table_rename"), Json({{TEXT("table"), TEXT("audit_log")}, {TEXT("to"), TEXT("journal")}}));
	D.Window().Call(TEXT("file_save"), Json({{TEXT("path"), TEXT("migrations/0009_more.sql")}, {TEXT("text"), TEXT("PRAGMA user_version=9;")}}));
	TestTrue(TEXT("Open the review. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:sync")));
	// Only the visible cards exist, so look at the start and at the end of the list.
	const FString Work = D.Words(TEXT("work")) + (D.Has(TEXT("revert:1")) ? D.Words(TEXT("work")) : FString());
	for (const TCHAR* Part : {TEXT("4 local"), TEXT("mission / beacon"), TEXT("reward"), TEXT("$[0].amount"), TEXT("region / abyss"), TEXT("Inserted"), TEXT("Rename audit_log → journal"), TEXT("migrations/0009_more.sql"), TEXT("New file")})
		TestTrue(FString(TEXT("The review shows ")) + Part, Work.Contains(Part));
	const FString Side = D.Words(TEXT("details"));
	for (const TCHAR* Part : {TEXT("work.db"), MissionRows, TEXT("schema/audit_log.generated.sql"), TEXT("Deleted"), TEXT("schema/journal.generated.sql"), TEXT("New"), TEXT("profile.json")})
		TestTrue(FString(TEXT("The details show ")) + Part, Side.Contains(Part));

	// Each entry goes back on its own, as one step that Undo brings back.
	const bool bReverted = D.Click(TEXT("revertTable:journal"));
	TestTrue(TEXT("Revert the table. ") + D.Error() + FString::Printf(TEXT(" %d changes"), D.Window().Project.Changes), bReverted && D.Window().Project.Changes == 3 && D.Window().Project.Table(TEXT("audit_log")));
	TestTrue(TEXT("Undo. ") + D.Error(), D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Changes == 4 && D.Window().Project.Table(TEXT("journal")));
	TestTrue(TEXT("Revert the file. ") + D.Error(), D.Click(TEXT("revertFile:migrations/0009_more.sql")) && D.Window().Project.Changes == 3 && !D.Window().Project.Migrations.Contains(TEXT("0009_more")));
	TestTrue(TEXT("Revert the new row. ") + D.Error(), D.Click(TEXT("revert:1")) && D.Window().Project.Changes == 2);
	TestTrue(TEXT("Edit leads to the row. ") + D.Error(), D.Click(TEXT("editChange:0")) && D.Window().Tab == TEXT("data") && D.Window().Table == TEXT("mission") && KeyName(D.Window().Key) == TEXT("beacon"));

	// The published files change only after the second confirmation, and to exactly what was shown.
	const FString Before = Project.Read(MissionRows);
	TestTrue(TEXT("Ask first. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Click(TEXT("sync")) && D.Words(TEXT("modal")).Contains(TEXT("schema/journal.generated.sql")) && Project.Read(MissionRows) == Before);
	TestTrue(TEXT("Cancel writes nothing. ") + D.Error(), D.Click(TEXT("dismiss")) && Project.Read(MissionRows) == Before && D.Window().Project.Changes == 2);
	TestTrue(TEXT("Publish. ") + D.Error(), D.Click(TEXT("sync")) && D.Click(TEXT("syncOk")) && D.Window().Project.Changes == 0 && !D.Window().HasModal());
	TestTrue(TEXT("The result is told"), D.Window().Message().StartsWith(TEXT("Published ")));
	const FString Row = Project.Read(MissionRows);
	TestTrue(TEXT("The rows are written"), Row.Contains(TEXT("'Light the beacon','dusk',150,")) && Row.Contains(TEXT("\"amount\":7")));
	TestTrue(TEXT("The table has its new files"), Project.Read(TEXT("schema/audit_log.generated.sql")).IsEmpty() && Project.Read(TEXT("schema/journal.generated.sql")).Contains(TEXT("CREATE TABLE \"journal\"")));
	TestTrue(TEXT("Nothing is left to undo"), D.IsDisabled(TEXT("undo")) && D.IsDisabled(TEXT("sync")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowConflictsTest, "UnrealExtendedSQL.Window.Changes.Conflicts", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowConflictsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	FDriver D(Project);
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("150"));
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("title"), TEXT("text"), TEXT("Mine"));
	SetCell(D, TEXT("mission"), TEXT("relay"), TEXT("reward"), TEXT("integer"), TEXT("81"));
	if (!TestTrue(TEXT("Files change on disk"), Elsewhere(Project, MissionRows, TEXT("'Light the beacon','dusk',120,"), TEXT("'Theirs','dusk',175,")) &&
		Elsewhere(Project, TEXT("rows/region.rows.sql"), TEXT("Dusk Valley"), TEXT("Dawn Valley")))) return false;

	TestTrue(TEXT("Open the review. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Window().Project.Conflicts == 2);
	TestTrue(TEXT("The change is told"), D.Window().Message().Contains(TEXT("2 files changed on disk")) && D.Window().Message().Contains(TEXT("2 conflicts")));
	TestTrue(TEXT("Publishing waits"), D.IsDisabled(TEXT("sync")) && D.IsDisabled(TEXT("revert:0")));
	const FString Work = D.Words(TEXT("work"));
	for (const TCHAR* Part : {TEXT("mission / beacon / title"), TEXT("Light the beacon"), TEXT("Mine"), TEXT("Theirs"), TEXT("mission / beacon / reward"), TEXT("120"), TEXT("150"), TEXT("175")})
		TestTrue(FString(TEXT("The conflicts show ")) + Part, Work.Contains(Part));
	TestTrue(TEXT("Build asks for the decision too. ") + D.Error(), D.Click(TEXT("build")) && !D.Window().HasModal() && D.Window().Message().Contains(TEXT("Resolve the conflicts")));

	TestTrue(TEXT("Take theirs for the reward. ") + D.Error(), D.Click(TEXT("resolve:1:source")) && D.Window().Project.Conflicts == 1);
	TestTrue(TEXT("Undo asks again. ") + D.Error(), D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Conflicts == 2 && D.Key(TEXT("Ctrl+Y")) && D.Window().Project.Conflicts == 1);
	TestTrue(TEXT("Keep mine for the title. ") + D.Error(), D.Click(TEXT("resolve:0:local")) && D.Window().Project.Conflicts == 0 && !D.IsDisabled(TEXT("sync")));
	TestTrue(TEXT("Publish. ") + D.Error(), D.Click(TEXT("sync")) && D.Click(TEXT("syncOk")) && D.Window().Project.Changes == 0);
	const FString Rows = Project.Read(MissionRows);
	TestTrue(TEXT("Every cell has its winner"), Rows.Contains(TEXT("'Mine','dusk',175,")) && Rows.Contains(TEXT("'Repair the relay','dusk',81,")));
	TestTrue(TEXT("Their other file stays"), Project.Read(TEXT("rows/region.rows.sql")).Contains(TEXT("Dawn Valley")));

	// All at once, and a table that both sides changed.
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("1"));
	SetCell(D, TEXT("mission"), TEXT("relay"), TEXT("reward"), TEXT("integer"), TEXT("2"));
	Elsewhere(Project, MissionRows, TEXT("'Mine','dusk',175,"), TEXT("'Mine','dusk',3,"));
	Elsewhere(Project, MissionRows, TEXT("'Repair the relay','dusk',81,"), TEXT("'Repair the relay','dusk',4,"));
	TestTrue(TEXT("Reopen. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:sync")) && D.Window().Project.Conflicts == 2);
	TestTrue(TEXT("Theirs for all. ") + D.Error(), D.Click(TEXT("resolveAll:source")) && D.Window().Project.Conflicts == 0 && D.Window().Project.Changes == 0);

	// Files that do not fit stop nothing else and say why.
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("5"));
	const FString Good = Project.Read(TEXT("rows/region.rows.sql"));
	Project.Write(TEXT("rows/region.rows.sql"), Good.Replace(TEXT("INSERT INTO"), TEXT("INSRT INTO")));
	TestTrue(TEXT("The reason is shown. ") + D.Error(), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:sync")) && D.Words(TEXT("work")).Contains(TEXT("rows/region.rows.sql")) && D.IsDisabled(TEXT("sync")) && D.Has(TEXT("merge")));
	Project.Write(TEXT("rows/region.rows.sql"), Good);
	TestTrue(TEXT("Try again. ") + D.Error(), D.Click(TEXT("merge")) && !D.Has(TEXT("merge")) && !D.IsDisabled(TEXT("sync")) && D.Window().Project.Changes == 1);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowUnsavedInputTest, "UnrealExtendedSQL.Window.Changes.UnsavedInput", ESQL::Window::ChangesTests::WindowTest)

/** The window comes back and finds other files. Nothing that somebody has typed gets lost. */
bool FESQLWindowUnsavedInputTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	FDriver D(Project);
	int32 Number = 0;
	const auto Return = [&]
	{
		const FString Old = Number ? FString::Printf(TEXT("Frost Basin%d"), Number) : FString(TEXT("Frost Basin")), New = FString::Printf(TEXT("Frost Basin%d"), ++Number);
		const bool bChanged = Elsewhere(Project, TEXT("rows/region.rows.sql"), *Old, *New);
		D.Window().Refresh();
		D.Window().Redraw();
		D.Frame(4);
		return bChanged && D.Window().Message().Contains(TEXT("1 file changed on disk"));
	};
	TestTrue(TEXT("The row form keeps its value. ") + D.Error(), D.Click(TEXT("row:2")) && D.Write(TEXT("record:reward"), TEXT("150")) && Return() && D.Value(TEXT("record:reward")) == TEXT("150"));
	TestTrue(TEXT("It can be applied. ") + D.Error() + D.Window().Message(), D.Click(TEXT("applyRecord")) && D.Window().Project.Changes == 1);
	TestTrue(TEXT("A migration keeps its text. ") + D.Error(), D.Click(TEXT("tab:migration")) && D.Write(TEXT("#migrationText"), TEXT("PRAGMA user_version=12;")) && Return() && D.Value(TEXT("#migrationText")) == TEXT("PRAGMA user_version=12;"));
	TestTrue(TEXT("An open dialog keeps its name. ") + D.Error(), D.Click(TEXT("newMigration")) && D.Write(TEXT("#migrationName"), TEXT("add_more")) && Return() && D.Value(TEXT("#migrationName")) == TEXT("add_more"));
	TestTrue(TEXT("The dialog goes on. ") + D.Error() + D.Window().Message(), D.Click(TEXT("newMigrationOk")) && D.Has(TEXT("open:0009_add_more")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowExampleConflictTest, "UnrealExtendedSQL.Window.Changes.Example", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowExampleConflictTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Try it. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Click(TEXT("example")) && D.Words(TEXT("work")).Contains(TEXT("mission / array / reward")) && D.Words(TEXT("work")).Contains(TEXT("135")));
	TestTrue(TEXT("It cannot be published"), D.IsDisabled(TEXT("sync")) && D.IsDisabled(TEXT("example")) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Cancel leaves nothing. ") + D.Error(), D.Click(TEXT("cancelConflict")) && !D.Has(TEXT("resolve:example:local")) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Theirs is a real edit. ") + D.Error(), D.Click(TEXT("example")) && D.Click(TEXT("resolve:example:source")) && D.Window().Project.Changes == 1 && D.Words(TEXT("work")).Contains(TEXT("135")));
	TestTrue(TEXT("Undo. ") + D.Error(), D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Changes == 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowInterruptedTest, "UnrealExtendedSQL.Window.Changes.Interrupted", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowInterruptedTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	FDriver D(Project);
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("150"));
	SetCell(D, TEXT("region"), TEXT("dusk"), TEXT("name"), TEXT("text"), TEXT("Dawn Valley"));

	// A file that can only be read is found before anything is written.
	auto& Files = FPlatformFileManager::Get().GetPlatformFile();
	const FString Second = Project.Source / TEXT("rows/region.rows.sql");
	Files.SetReadOnly(*Second, true);
	TestTrue(TEXT("The review warns. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Click(TEXT("sync")) && D.Words(TEXT("modal")).Contains(TEXT("can only be read")));
	TestTrue(TEXT("Publishing refuses. ") + D.Error(), D.Click(TEXT("syncOk")) && D.Window().HasModal() && D.Window().Message().Contains(TEXT("read-only")) && Project.Read(MissionRows).Contains(TEXT("'dusk',120,")));
	Files.SetReadOnly(*Second, false);

	// Another program holds the second file. The first one is written already, so the publication is stuck halfway.
	HANDLE Held = ::CreateFileW(*Second, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (!TestTrue(TEXT("Hold the file"), Held != INVALID_HANDLE_VALUE)) return false;
	TestTrue(TEXT("Publish. ") + D.Error(), D.Click(TEXT("syncOk")));
	::CloseHandle(Held);
	TestTrue(TEXT("Half of it is written"), Project.Read(MissionRows).Contains(TEXT("'dusk',150,")) && Project.Read(TEXT("rows/region.rows.sql")).Contains(TEXT("Dusk Valley")));
	const FString Words = D.Words(TEXT("modal"));
	TestTrue(TEXT("Recover is offered with its files"), D.Has(TEXT("recoverOk")) && Words.Contains(TEXT("mission.rows.sql")) && Words.Contains(TEXT("region.rows.sql")));

	// The editor closes here. The next one finds the project as it was left.
	FDriver Next(Project);
	TestTrue(TEXT("A new window asks for it"), !Next.Window().IsOpen() && Next.Has(TEXT("recover")) && Next.Words(TEXT("work")).Contains(TEXT("interrupted")));
	TestTrue(TEXT("Recover. ") + Next.Error(), Next.Click(TEXT("recover")) && Next.Click(TEXT("recoverOk")) && Next.Window().IsOpen() && Next.Window().Project.Changes == 0);
	TestTrue(TEXT("Everything is written"), Project.Read(MissionRows).Contains(TEXT("'dusk',150,")) && Project.Read(TEXT("rows/region.rows.sql")).Contains(TEXT("Dawn Valley")));
	TestTrue(TEXT("Nothing more to recover. ") + Next.Error(), Next.Click(TEXT("menu:File")) && Next.IsDisabled(TEXT("recover")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowValidateTest, "UnrealExtendedSQL.Window.Changes.Validate", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowValidateTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	{
		FDriver D(Project);
		TestTrue(TEXT("All checks. ") + D.Error(), D.Click(TEXT("validate")) && D.Window().HasModal());
		const FString Words = D.Words(TEXT("modal"));
		for (const TCHAR* Part : {TEXT("STRICT schema"), TEXT("JSON values checked"), TEXT("Queries and commands"), TEXT("Replication rules"), TEXT("Integrity check"), TEXT("Project extensions"),
			TEXT("Asset references"), TEXT("Relationships"), TEXT("Replication rules in the game"), TEXT("Blueprint usage")}) TestTrue(FString(TEXT("The list has ")) + Part, Words.Contains(Part));
		TestFalse(TEXT("The sample's own checks pass"), Words.Contains(TEXT("Failed")));
	}
	// An asset column whose value names no asset. SQLite cannot know that.
	Elsewhere(Project, TEXT("columns/region.json"), TEXT("\"columns\":{"), TEXT("\"columns\":{\"name\":{\"type\":\"asset\",\"class\":\"/Script/Engine.Texture2D\"},"));
	const FString Columns = Project.Read(TEXT("columns/region.json"));
	if (Columns.Contains(TEXT("\"name\":{\"label\""))) Project.Write(TEXT("columns/region.json"), TEXT("{\"columns\":{\"name\":{\"type\":\"asset\",\"class\":\"/Script/Engine.Texture2D\"},\"settings\":{\"type\":\"json\"}},\"label\":\"name\",\"table\":\"region\"}\n"));
	FDriver D(Project);
	TestTrue(TEXT("The fault is found. ") + D.Error(), D.Click(TEXT("validate")) && D.Words(TEXT("modal")).Contains(TEXT("region.name")) && D.Has(TEXT("place:0")));
	TestTrue(TEXT("One click leads to the row. ") + D.Error(), D.Click(TEXT("place:0")) && !D.Window().HasModal() && D.Window().Tab == TEXT("data") && D.Window().Table == TEXT("region") && !D.Window().Key.IsEmpty());
	return !HasAnyErrors();
}

#if ESQL_PROBE // It changes the settings of the project, so it exists only in the test host.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowBuildTest, "UnrealExtendedSQL.Window.Changes.Build", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowBuildTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	Elsewhere(Project, TEXT("profile.json"), TEXT("\"id\": \"expedition\""), TEXT("\"id\": \"window_build\""));
	// The build writes into this Unreal project. Everything goes back at the end.
	auto* Cook = GetMutableDefault<UESQLCookSettings>();
	auto* Packaging = GetMutableDefault<UProjectPackagingSettings>();
	const TGuardValue<TArray<FString>> KeepFolders(Cook->SourceDirectories, Cook->SourceDirectories);
	const TGuardValue<bool> KeepBuild(Cook->bBuildCatalogs, Cook->bBuildCatalogs);
	const TGuardValue<TArray<FDirectoryPath>> KeepStaged(Packaging->DirectoriesToAlwaysStageAsUFS, Packaging->DirectoriesToAlwaysStageAsUFS);
	TMap<FString, FString> Configs;
	for (const TCHAR* Name : {TEXT("DefaultEditor.ini"), TEXT("DefaultGame.ini")})
	{
		const FString Path = FPaths::ProjectConfigDir() / Name;
		FString Text;
		FFileHelper::LoadFileToString(Text, *Path);
		Configs.Add(Path, FPaths::FileExists(Path) ? Text : TEXT("-"));
	}
	const FString Generated = FPaths::ProjectContentDir() / TEXT("ExtendedSQLGenerated");
	ON_SCOPE_EXIT
	{
		for (const auto& Item : Configs)
			if (Item.Value == TEXT("-")) IFileManager::Get().Delete(*Item.Key);
			else FFileHelper::SaveStringToFile(Item.Value, *Item.Key, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		IFileManager::Get().DeleteDirectory(*(Generated / TEXT("window_build")), false, true);
		IFileManager::Get().DeleteDirectory(*(Generated / TEXT(".publish-window_build")), false, true);
	};

	FDriver D(Project);
	TestTrue(TEXT("An unknown project is offered to be set up. ") + D.Error(), D.Window().Project.Build.IsEmpty() && D.Click(TEXT("build")) && D.Has(TEXT("buildSetup")));
	TestTrue(TEXT("Set up and build. ") + D.Error(), D.Click(TEXT("buildSetup")) && !D.Window().HasModal());
	const FString First = D.Window().Project.Build;
	if (!TestTrue(TEXT("The build is told and shown. ") + D.Window().Message(), First.Len() == 8 && D.Window().Project.bBuilt && D.Window().Message().Contains(First) && D.Words(TEXT("explorer")).Contains(TEXT("Revision ") + First))) return false;
	TestTrue(TEXT("The revision is that of the files"), D.Window().Project.SourceRevision.StartsWith(First));
	TestTrue(TEXT("Again without a change. ") + D.Error(), D.Click(TEXT("build")) && D.Window().Message().Contains(TEXT("up to date")));

	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("150"));
	TestTrue(TEXT("Unpublished changes ask. ") + D.Error(), D.Click(TEXT("build")) && D.Has(TEXT("buildPublish")) && D.Words(TEXT("modal")).Contains(TEXT("1 change")));
	TestTrue(TEXT("Build without them. ") + D.Error(), D.Click(TEXT("buildPublished")) && D.Window().Project.Build == First && D.Window().Project.Changes == 1);
	TestTrue(TEXT("Publish and build. ") + D.Error(), D.Click(TEXT("build")) && D.Click(TEXT("buildPublish")) && D.Has(TEXT("syncOk")) && D.Click(TEXT("syncOk")) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("A new revision. ") + D.Window().Message(), D.Window().Project.bBuilt && D.Window().Project.Build != First && Project.Read(MissionRows).Contains(TEXT("'dusk',150,")));

	FString Saved;
	const FString Target = Project.Root / TEXT("built.db");
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { Saved = Name; Path = Target; return true; };
	TestTrue(TEXT("The built catalog can be exported. ") + D.Error(), D.Click(TEXT("export")) && D.Click(TEXT("exportDb:built")) && Saved == TEXT("window_build-catalog.db") && IFileManager::Get().FileSize(*Target) > 4096);
	return !HasAnyErrors();
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowExchangeTest, "UnrealExtendedSQL.Window.Changes.Exchange", ESQL::Window::ChangesTests::WindowTest)

bool FESQLWindowExchangeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::ChangesTests;
	const FProjectCopy Project;
	FDriver D(Project);
	FString Name;
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Wanted, const FString&, FString& Path) { Name = Wanted; Path = Project.Root / Wanted; return true; };
	FString Chosen;
	D.Window().Outside.PickFile = [&](const FString&, const FString&, const FString&, FString& Path) { Path = Chosen; return !Chosen.IsEmpty(); };
	const auto Read = [](const FString& Path) { FString Text; FFileHelper::LoadFileToString(Text, *Path); return Text; };
	const auto Write = [](const FString& Path, const FString& Text) { return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); };

	for (const auto& File : {TPair<const TCHAR*, const TCHAR*>(TEXT("exportDb:draft"), TEXT("expedition.db")), {TEXT("exportDb:published"), TEXT("expedition-published.db")}, {TEXT("sourceFile"), TEXT("expedition.sql")}, {TEXT("exportProject"), TEXT("expedition.zip")}})
		TestTrue(FString(TEXT("Export ")) + File.Value + TEXT(". ") + D.Error(), D.Click(TEXT("export")) && D.Click(File.Key) && !D.Window().HasModal() && Name == File.Value && IFileManager::Get().FileSize(*(Project.Root / File.Value)) > 500);
	TestTrue(TEXT("Nothing is built"), D.Click(TEXT("export")) && D.IsDisabled(TEXT("exportDb:built")));
	TestTrue(TEXT("A table as CSV. ") + D.Error(), D.Pick(TEXT("bind:exportTable"), TEXT("mission")) && D.Click(TEXT("exportTable:csv")) && Name == TEXT("mission.csv") && D.Window().Message().Contains(TEXT("16 rows")));

	// The file changes two rows and adds one. The draft changes one of the same cells.
	const FString Csv = Project.Root / TEXT("mission.csv");
	const FString Text = Read(Csv);
	FString Beacon;
	TArray<FString> Lines;
	Text.ParseIntoArray(Lines, TEXT("\r\n"));
	for (const FString& Line : Lines) if (Line.StartsWith(TEXT("beacon,"))) Beacon = Line;
	Write(Csv, Text.Replace(TEXT("Light the beacon,dusk,120,"), TEXT("Light the beacon,dusk,130,")).Replace(TEXT("Repair the relay"), TEXT("Mend the relay")) + Beacon.Replace(TEXT("beacon,Light the beacon"), TEXT("extra,Extra")) + TEXT("\r\n"));
	SetCell(D, TEXT("mission"), TEXT("beacon"), TEXT("reward"), TEXT("integer"), TEXT("140"));
	Chosen = Csv;
	TestTrue(TEXT("Preview. ") + D.Error(), D.Click(TEXT("menu:File")) && D.Click(TEXT("importData")) && D.IsDisabled(TEXT("importOk")) && D.Click(TEXT("importFile")) && D.Value(TEXT("bind:importTable")) == TEXT("mission"));
	FString Words = D.Words(TEXT("modal"));
	TestTrue(TEXT("Counts and conflict. ") + Words.Left(400), Words.Contains(TEXT("17 rows")) && Words.Contains(TEXT("1 new, 2 changed, 14 equal")) && Words.Contains(TEXT("beacon / reward")) && Words.Contains(TEXT("140")) && Words.Contains(TEXT("130")) && D.IsDisabled(TEXT("importOk")));
	TestTrue(TEXT("The draft is untouched"), D.Window().Project.Changes == 1);
	TestTrue(TEXT("Decide and import. ") + D.Error(), D.Click(TEXT("importKeep:all:source")) && !D.IsDisabled(TEXT("importOk")) && D.Click(TEXT("importOk")) && D.Window().Table == TEXT("mission") && D.Window().Project.Table(TEXT("mission"))->Rows == 17);
	TestTrue(TEXT("The draft's value stays. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Words(TEXT("work")).Contains(TEXT("reward 120 140")));
	TestTrue(TEXT("Three rows differ, one undo step takes the file back. ") + D.Error(), D.Window().Project.Changes == 3 && D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Changes == 1);
	TestTrue(TEXT("The other choice. ") + D.Error(), D.Click(TEXT("menu:File")) && D.Click(TEXT("importData")) && D.Click(TEXT("importFile")) && D.Click(TEXT("importKeep:0:local")) && D.Click(TEXT("importOk")));
	TestTrue(TEXT("The file's value comes in. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Words(TEXT("work")).Contains(TEXT("reward 120 130")) && D.Key(TEXT("Ctrl+Z")) && D.Window().Project.Changes == 1);

	// A wrong line is named, and nothing changes.
	Write(Csv, Text.Replace(TEXT("Light the beacon,dusk,120,"), TEXT("Light the beacon,nowhere,-5,")));
	TestTrue(TEXT("Refused with its line. ") + D.Error(), D.Click(TEXT("menu:File")) && D.Click(TEXT("importData")) && D.Click(TEXT("importFile")) && D.Window().Message().Contains(TEXT("Line 4: ")) && D.Window().Message().Contains(TEXT("region nowhere")) && D.IsDisabled(TEXT("importOk")) && D.Window().Project.Changes == 1);
	TestTrue(TEXT("Close. ") + D.Error(), D.Click(TEXT("dismiss")));

	// A Data Table goes out and comes back.
	D.Window().Outside.SaveTable = [](const FString& Wanted, FString& Path) { Path = FString::Printf(TEXT("/Game/Shipped/%s.%s"), *Wanted, *Wanted); return true; };
	TestTrue(TEXT("Not among the game's assets. ") + D.Error(), D.Click(TEXT("export")) && D.Pick(TEXT("bind:exportTable"), TEXT("region")) && D.Click(TEXT("exportTable:asset")) && D.Window().Message().Contains(TEXT("/Game/Editor")));
	const FString Asset = TEXT("DT_WindowTest_") + FGuid::NewGuid().ToString();
	D.Window().Outside.SaveTable = [&Asset](const FString&, FString& Path) { Path = FString::Printf(TEXT("/Game/Editor/%s.%s"), *Asset, *Asset); return true; };
	TestTrue(TEXT("Data Table. ") + D.Error(), D.Click(TEXT("exportTable:asset")) && !D.Window().HasModal());
	const FString AssetPath = FString::Printf(TEXT("/Game/Editor/%s.%s"), *Asset, *Asset);
	auto* Table = FindObject<UDataTable>(nullptr, *AssetPath);
	if (!TestNotNull(TEXT("The asset exists"), Table)) return false;
	ON_SCOPE_EXIT { Table->ClearFlags(RF_Standalone | RF_Public); Table->GetPackage()->SetDirtyFlag(false); Table->MarkAsGarbage(); };
	for (const FName& Row : Table->GetRowNames())
		for (FESQLExchangeColumn& Item : Table->FindRow<FESQLExchangeRow>(Row, TEXT("Test"))->Cells)
			if (Item.Value.TextValue == TEXT("Frost Basin")) Item.Value.TextValue = TEXT("Ice Basin");
	D.Window().Outside.PickTable = [Table] { return Table; };
	TestTrue(TEXT("Import it. ") + D.Error(), D.Click(TEXT("menu:File")) && D.Click(TEXT("importData")) && D.Pick(TEXT("bind:importTable"), TEXT("region")) && D.Click(TEXT("importAsset")) && D.Words(TEXT("modal")).Contains(TEXT("Ice Basin")) && D.Click(TEXT("importOk")) && D.Window().Table == TEXT("region") && D.Window().Project.Changes == 2);
	return !HasAnyErrors();
}

#endif
