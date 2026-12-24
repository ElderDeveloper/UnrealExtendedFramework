// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLPIE.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

namespace ESQL::Window::InspectorTests
{
namespace
{
	constexpr EAutomationTestFlags InspectorFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** A database file made with SQL. */
	bool MakeFile(FAutomationTestBase& Test, const FString& Path, const FString& Schema)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("inspection");
		Profile.InitialSchema = Schema;
		TSharedPtr<FESQLSession> Session;
		bool bCopied = false;
		if (Test.TestTrue(TEXT("Create ") + Path, FESQLSession::Open(Profile, Session).IsSuccess()))
		{
			Session->CopyTo(Path, [&bCopied](FESQLResult Result) { bCopied = Result.IsSuccess(); });
			Session->Close();
		}
		return Test.TestTrue(TEXT("Write ") + Path, bCopied);
	}

	/** Answers the next file dialogs. */
	void Offer(FDriver& D, const TArray<FString>& Paths)
	{
		const auto Left = MakeShared<TArray<FString>>(Paths);
		D.Window().Outside.PickFile = [Left](const FString&, const FString&, const FString&, FString& Out)
		{
			if (Left->IsEmpty()) return false;
			Out = (*Left)[0];
			Left->RemoveAt(0);
			return true;
		};
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowInspectorCopiesTest, "UnrealExtendedSQL.Window.Inspector.Copies", ESQL::Window::InspectorTests::InspectorFlags)

bool FESQLWindowInspectorCopiesTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::InspectorTests;
	const FProjectCopy Project;
	const FString Old = Project.Root / TEXT("old.db"), New = Project.Root / TEXT("new.db");
	const auto Meta = [](int32 Revision)
	{
		return FString::Printf(TEXT("CREATE TABLE esql_meta(id INTEGER PRIMARY KEY,profile TEXT,world_id TEXT,revision INTEGER) STRICT; INSERT INTO esql_meta VALUES(1,'inspection','w',%d);"), Revision);
	};
	if (!MakeFile(*this, Old, Meta(7) + TEXT("CREATE TABLE crew(name TEXT NOT NULL,seat INTEGER NOT NULL,pay REAL,note TEXT,PRIMARY KEY(name,seat)) STRICT;")
			TEXT("INSERT INTO crew VALUES('Ada',1,1.5,'a'),('Ada',2,2.0,NULL),('bo',1,3.0,'x'),('Émile',1,0.1,'é');")
			TEXT("CREATE TABLE gone(id INTEGER PRIMARY KEY) STRICT; INSERT INTO gone VALUES(1); CREATE TABLE same(id INTEGER PRIMARY KEY) STRICT; INSERT INTO same VALUES(1),(2);")) ||
		!MakeFile(*this, New, Meta(9) + TEXT("CREATE TABLE crew(name TEXT NOT NULL,seat INTEGER NOT NULL,pay REAL,note TEXT,extra TEXT,PRIMARY KEY(name,seat)) STRICT;")
			TEXT("INSERT INTO crew(name,seat,pay,note) VALUES('Ada',1,1.5,'a'),('Ada',2,2.0,''),('Zoe',1,5.0,'new'),('Émile',1,0.1,'é');")
			TEXT("CREATE TABLE same(id INTEGER PRIMARY KEY) STRICT; INSERT INTO same VALUES(2),(1);"))) return false;
	TArray<uint8> Before, After;
	FFileHelper::LoadFileToArray(Before, *Old);

	FDriver D(Project);
	TestTrue(TEXT("Without a game the page says what to do. ") + D.Error(), D.Click(TEXT("tab:pie")) && D.Words(TEXT("work")).Contains(TEXT("Press Play in the Unreal Editor")) && D.IsDisabled(TEXT("pieTake:a")) &&
		D.IsDisabled(TEXT("pieApply")) && D.IsDisabled(TEXT("bind:pieSession")));
	Offer(D, {Old, New});
	TestTrue(TEXT("One copy. ") + D.Error(), D.Click(TEXT("pieDiff")) && D.IsDisabled(TEXT("pieTake:a")) && D.Click(TEXT("pieOpen:a")) && D.Words(TEXT("work")).Contains(TEXT("old.db · revision 7")) &&
		D.Words(TEXT("work")).Contains(TEXT("Choose the second copy")));
	TestTrue(TEXT("Two copies. ") + D.Error(), D.Click(TEXT("pieOpen:b")) && D.Has(TEXT("pieTable:crew")) && D.Words(TEXT("work")).Contains(TEXT("2 of 3 differ")));
	const FString Page = D.Words(TEXT("work"));
	TestTrue(TEXT("The counts of crew. ") + Page, Page.Contains(TEXT("crew 4 4 1 1 1 Different")) && Page.Contains(TEXT("gone 1 — 0 1 0 Only in A")) && Page.Contains(TEXT("same 2 2 0 0 0 Same")));
	TestTrue(TEXT("The rows in the order of SQLite: Z before b before É"), Page.Find(TEXT("Changed Ada / 2")) < Page.Find(TEXT("Added Zoe / 1")) && Page.Find(TEXT("Added Zoe / 1")) < Page.Find(TEXT("Removed bo / 1")) && Page.Contains(TEXT("Changed Ada / 2")));
	TestTrue(TEXT("NULL is not an empty text"), Page.Contains(TEXT("note NULL → ''")));
	TestTrue(TEXT("A column of one side only"), Page.Contains(TEXT("Columns only in B: extra")));
	TestFalse(TEXT("The plugin's own tables are left out"), Page.Contains(TEXT("esql_meta")));
	TestTrue(TEXT("One row in full. ") + D.Error(), D.Click(TEXT("row:0")) && D.Words(TEXT("details")).Contains(TEXT("pay 2.0 2.0")));
	TestTrue(TEXT("Another table"), D.Click(TEXT("pieTable:same")) && D.Words(TEXT("work")).Contains(TEXT("Every row is the same.")));

	// Any read-only SQL over both.
	TestTrue(TEXT("SQL. ") + D.Error(), D.Click(TEXT("pieHow:sql")) && D.Type(TEXT("#pieSql"), TEXT("SELECT revision FROM esql_meta")) && D.Click(TEXT("pieRead")) && D.Words(TEXT("work")).Contains(TEXT("A 1 7 B 1 9")));
	TestTrue(TEXT("Writes are refused"), D.Type(TEXT("#pieSql"), TEXT("DROP TABLE crew")) && D.Key(TEXT("Ctrl+Enter")) && D.Words(TEXT("work")).Contains(TEXT("A ·")));
	TestTrue(TEXT("The files stay as they were"), FFileHelper::LoadFileToArray(After, *Old) && Before == After);

	// The draft against the published project, through the same page.
	TestTrue(TEXT("Current draft. ") + D.Error(), D.Click(TEXT("pieDraft:a")));
	const auto Key = FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), TEXT("beacon")))};
	TestTrue(TEXT("Edit"), D.Window().Call(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), Key}, {TEXT("values"), Json({{TEXT("reward"), Cell(TEXT("integer"), TEXT("9000"))}})}})).IsValid());
	TestTrue(TEXT("Again. ") + D.Error(), D.Click(TEXT("pieDraft:b")) && D.Click(TEXT("pieHow:tables")) && D.Words(TEXT("work")).Contains(TEXT("Changed beacon reward")) && D.Words(TEXT("work")).Contains(TEXT("→ 9000")));

	// Broken input leaves the copies alone.
	const FString Bad = Project.Root / TEXT("bad.db");
	FFileHelper::SaveStringToFile(TEXT("no database"), *Bad);
	Offer(D, {Bad});
	TestTrue(TEXT("Not a database"), D.Click(TEXT("pieOpen:a")) && !D.Window().Message().IsEmpty() && D.Words(TEXT("details")).Contains(TEXT("Current draft")));
	TestTrue(TEXT("A report needs its folder. ") + D.Error(), D.Click(TEXT("pieReport:a")) && D.Type(TEXT("#pieFolder"), Project.Root) && D.Click(TEXT("pieReportOk:a")) && D.Window().Message().Contains(TEXT("report manifest")) && D.Click(TEXT("dismiss")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowInspectorBigTest, "UnrealExtendedSQL.Window.Inspector.BigCopies", ESQL::Window::InspectorTests::InspectorFlags)

bool FESQLWindowInspectorBigTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::InspectorTests;
	const FProjectCopy Project;
	TSharedPtr<FESQLInspection> Copies[2];
	for (int32 I = 0; I < 2; ++I)
	{
		const FString Path = Project.Root / FString::Printf(TEXT("big%d.db"), I);
		if (!MakeFile(*this, Path, FString::Printf(TEXT("CREATE TABLE item(id INTEGER PRIMARY KEY,name TEXT) STRICT; WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<100000) ")
			TEXT("INSERT INTO item SELECT i,'item '||(i+(i%%1000=0)*%d) FROM n WHERE i<>%d;"), I, 500 + I)) || !TestTrue(TEXT("Open"), FESQLInspection::OpenSave(Path, Copies[I]).IsSuccess())) return false;
	}
	FESQLTableDifference Result;
	const double Start = FPlatformTime::Seconds();
	TestTrue(TEXT("Compare"), FESQLInspection::Compare(*Copies[0], *Copies[1], TEXT("item"), 50, 10, Result).IsSuccess());
	const double Seconds = FPlatformTime::Seconds() - Start;
	TestTrue(FString::Printf(TEXT("100,000 rows in %.0f ms"), Seconds * 1000), Seconds < 1.5);
	TestTrue(TEXT("Every difference is counted, only the asked part is kept"), Result.Changed == 100 && Result.Added == 1 && Result.Removed == 1 && Result.Rows.Num() == 10);
	AddInfo(FString::Printf(TEXT("%.0f ms"), Seconds * 1000));
	TestFalse(TEXT("An unknown table is an error"), FESQLInspection::Compare(*Copies[0], *Copies[1], TEXT("nothing"), 0, 10, Result).IsSuccess());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowInspectorExampleTest, "UnrealExtendedSQL.Window.Inspector.Example", ESQL::Window::InspectorTests::InspectorFlags)

bool FESQLWindowInspectorExampleTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::InspectorTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:pie")) && D.Click(TEXT("pieExample")) && D.Words(TEXT("work")).Contains(TEXT("Visible state · ada")));
	TestTrue(TEXT("Step by step"), D.Click(TEXT("stage:1")) && D.Words(TEXT("details")).Contains(TEXT("Buffering")) && D.Click(TEXT("stage:2")) && D.Words(TEXT("details")).Contains(TEXT("Ready")));
	TestTrue(TEXT("Ownership moves"), D.Click(TEXT("stage:3")) && D.Words(TEXT("work")).Contains(TEXT("beacon No visible record")) && D.Pick(TEXT("bind:pieRole"), TEXT("Client 2 · Bo")) && D.Words(TEXT("work")).Contains(TEXT("beacon 3")));
	TestTrue(TEXT("Nobody receives the audit log. ") + D.Error(), D.Click(TEXT("pieCompare")) && D.Pick(TEXT("bind:pieTable"), TEXT("audit_log")) && D.Words(TEXT("work")).Contains(TEXT("Server · audit_log 3 rows")) && D.Words(TEXT("work")).Contains(TEXT("0 / 3 rows")));
	TestTrue(TEXT("Its owners receive their progress"), D.Pick(TEXT("bind:pieTable"), TEXT("progress")) && D.Words(TEXT("work")).Contains(TEXT("/ 6 rows")) && !D.Words(TEXT("work")).Contains(TEXT("6 / 6 rows")) && D.Click(TEXT("pieExample")));
	TestTrue(TEXT("The server sees all"), D.Pick(TEXT("bind:pieRole"), TEXT("Server")) && D.Words(TEXT("work")).Contains(TEXT("server only Visible")));
	return !HasAnyErrors();
}

#endif
