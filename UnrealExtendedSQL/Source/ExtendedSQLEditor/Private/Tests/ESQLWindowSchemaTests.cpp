// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

namespace ESQL::Window::SchemaTests
{
namespace
{
	FVector2f PlaceOf(const FDriver& D, const TCHAR* Table)
	{
		const auto Node = D.Find(FString(TEXT("drag:")) + Table);
		return Node ? FVector2f(Node->Widget.Pin()->GetPaintSpaceGeometry().GetAbsolutePosition()) : FVector2f(-1, -1);
	}

	/** Every click and text in a row. The first problem ends it. */
	bool All(FDriver& D, std::initializer_list<TPair<const TCHAR*, const TCHAR*>> Steps)
	{
		for (const auto& Step : Steps)
		{
			const FString Id = Step.Key;
			if (!Step.Value) { if (!D.Click(Id)) return false; }
			else if (D.Find(Id) && D.Find(Id)->Kind == TEXT("select")) { if (!D.Pick(Id, Step.Value)) return false; }
			else if (!D.Type(Id, Step.Value)) return false;
		}
		return true;
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaDiagramTest, "UnrealExtendedSQL.Window.Schema.Diagram", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaDiagramTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:schema")) && D.Has(TEXT("#diagram")))) return false;
	TestTrue(TEXT("Counts"), D.Words(TEXT("work.foot")).Contains(TEXT("6 tables · 5 foreign keys")));
	for (const TCHAR* Table : {TEXT("mission"), TEXT("region"), TEXT("pilot"), TEXT("progress"), TEXT("crew_state"), TEXT("audit_log")}) TestTrue(Table, PlaceOf(D, Table).X >= 0);
	TestTrue(TEXT("A field is selected. ") + D.Error(), D.Click(TEXT("col:progress:mission_id")) && D.Window().SchemaTable == TEXT("progress") && D.Window().Column == TEXT("mission_id"));
	TestEqual(TEXT("The table in the panel"), D.Value(TEXT("bind:schemaTable")), FString(TEXT("progress")));
	const FString Details = D.Words(TEXT("details"));
	TestTrue(TEXT("Facts of a key column. ") + Details, Details.Contains(TEXT("World")) && Details.Contains(TEXT("Part 2")) && D.Has(TEXT("col:mission:id")));
	TestTrue(TEXT("Follow the link"), D.Click(TEXT("col:mission:id")) && D.Window().SchemaTable == TEXT("mission") && D.Label(TEXT("col:progress:mission_id")).Contains(TEXT("mission_id")));
	TestTrue(TEXT("Choose in the panel. ") + D.Error(), D.Pick(TEXT("bind:schemaCol"), TEXT("title")) && D.Window().Column == TEXT("title") && D.Pick(TEXT("bind:schemaTable"), TEXT("pilot")) && D.Window().Column == TEXT("id"));
	TestTrue(TEXT("Choose in the explorer"), D.Click(TEXT("open:region")) && D.Window().Tab == TEXT("schema") && D.Window().SchemaTable == TEXT("region"));

	const FVector2f Before = PlaceOf(D, TEXT("region")), Other = PlaceOf(D, TEXT("mission"));
	TestTrue(TEXT("Drag a table. ") + D.Error(), D.Drag(TEXT("drag:region"), FVector2f(80, 140), FVector2f(60, 17)) && PlaceOf(D, TEXT("region")).Equals(Before + FVector2f(80, 140), 2) && PlaceOf(D, TEXT("mission")).Equals(Other, 1));
	TestTrue(TEXT("It stays there"), D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:schema")) && PlaceOf(D, TEXT("region")).Equals(Before + FVector2f(80, 140), 2));
	TestTrue(TEXT("Arrange puts it back"), D.Click(TEXT("arrange")) && PlaceOf(D, TEXT("region")).Equals(Before, 2));
	TestTrue(TEXT("Zoom"), D.Label(TEXT("zoomFit")) == TEXT("Fit · 100%") && D.Click(TEXT("zoomOut")) && D.Click(TEXT("zoomOut")) && D.Label(TEXT("zoomFit")) == TEXT("Fit · 80%") && D.Click(TEXT("zoomIn")) && D.Label(TEXT("zoomFit")) == TEXT("Fit · 90%"));
	TestTrue(TEXT("Fit shows every table"), D.Click(TEXT("zoomFit")) && PlaceOf(D, TEXT("crew_state")).Y > 0 && PlaceOf(D, TEXT("audit_log")).Y < 900);
	for (int32 I = 0; I < 25; ++I) D.Click(TEXT("zoomOut"));
	TestEqual(TEXT("The smallest scale"), D.Label(TEXT("zoomFit")), FString(TEXT("Fit · 25%")));

	TestTrue(TEXT("DDL. ") + D.Error(), D.Click(TEXT("open:region")) && D.Click(TEXT("showSql")) && !D.Has(TEXT("arrange")) && D.Words(TEXT("work")).Contains(TEXT("CREATE TABLE \"region\"")) && !D.Words(TEXT("work")).Contains(TEXT("esql-design")));
	TestTrue(TEXT("Back"), D.Click(TEXT("showGraph")) && D.Has(TEXT("arrange")));
	TestTrue(TEXT("Browse"), D.Click(TEXT("openData")) && D.Window().Tab == TEXT("data") && D.Window().Table == TEXT("region"));
	TestTrue(TEXT("Back from the data"), D.Click(TEXT("tab:schema")) && D.Window().SchemaTable == TEXT("region"));
	TestTrue(TEXT("A double click edits. ") + D.Error(), D.Click(TEXT("col:region:name"), true) && D.Has(TEXT("spec:name:1")) && D.Words(TEXT("modal")).Contains(TEXT("Edit table · region")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("A right click opens the menu. ") + D.Error(), D.RightClick(TEXT("open:pilot")) && D.Has(TEXT("duplicateTable:pilot")) && D.Click(TEXT("schemaFor:pilot")) && D.Window().SchemaTable == TEXT("pilot"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaCreateTest, "UnrealExtendedSQL.Window.Schema.Create", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaCreateTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("newTable")) && D.Focused() == TEXT("#tableName") && D.Value(TEXT("#tableRole")) == TEXT("world"))) return false;
	// The Data tab is open. The dialog's input still reaches the designer.
	TestTrue(TEXT("Fill in. ") + D.Error(), All(D, {{TEXT("#tableName"), TEXT("voyage")}, {TEXT("spec:name:0"), TEXT("pilot_id")}, {TEXT("#specRef"), TEXT("pilot.id")},
		{TEXT("specAdd"), nullptr}, {TEXT("spec:name:1"), TEXT("mission_id")}, {TEXT("spec:pk:1"), nullptr}, {TEXT("#specRef"), TEXT("mission.id")}, {TEXT("#specPart"), TEXT("1 of 2")},
		{TEXT("specAdd"), nullptr}, {TEXT("spec:name:2"), TEXT("done")}, {TEXT("spec:type:2"), TEXT("BOOLEAN")}, {TEXT("spec:required:2"), nullptr},
		{TEXT("specAdd"), nullptr}, {TEXT("spec:name:3"), TEXT("rank")}, {TEXT("spec:required:3"), nullptr}, {TEXT("#hasDefault"), nullptr}, {TEXT("#specDefault"), TEXT("B")}, {TEXT("#specChoices"), TEXT("A\nB\nPilot's own\n\"\"")},
		{TEXT("specAdd"), nullptr}, {TEXT("spec:name:4"), TEXT("notes")}, {TEXT("spec:type:4"), TEXT("JSON")}, {TEXT("specAdd"), nullptr}, {TEXT("spec:name:5"), TEXT("stars")},
		{TEXT("spec:type:5"), TEXT("INTEGER")}, {TEXT("spec:indexed:5"), nullptr}, {TEXT("#specMin"), TEXT("0")}, {TEXT("#specMax"), TEXT("3")}}));
	TestTrue(TEXT("A key is required"), D.IsDisabled(TEXT("spec:required:1")) && D.Find(TEXT("spec:required:1"))->IsChecked());
	TestTrue(TEXT("Preview. ") + D.Error() + D.Window().Message(), D.Click(TEXT("specDDL")) && D.Words(TEXT("modal")).Contains(TEXT("PRIMARY KEY (\"mission_id\", \"pilot_id\")")));
	TestTrue(TEXT("Test. ") + D.Error(), D.Click(TEXT("specCheck")) && D.Words(TEXT("modal")).Contains(TEXT("SQLite checks passed")) && D.Words(TEXT("modal")).Contains(TEXT("Create voyage")) && !D.Has(TEXT("specApply:confirmed")));
	TestEqual(TEXT("Nothing is in the draft yet"), D.Window().Project.Tables.Num(), 6);
	if (!TestTrue(TEXT("Create. ") + D.Error() + D.Window().Message(), D.Click(TEXT("specApply")) && !D.Window().HasModal() && D.Window().Table == TEXT("voyage"))) return false;
	TestEqual(TEXT("Message"), D.Window().Message(), FString(TEXT("Created voyage · 0 rows")));
	TestTrue(TEXT("One change, one undo step"), D.Window().Project.Changes == 1 && D.Click(TEXT("undo")) && !D.Window().Project.Table(TEXT("voyage")) && D.Click(TEXT("redo")) && D.Window().Project.Table(TEXT("voyage")));
	// An empty choice, and one with two lines, are still there when somebody changes something else.
	const FString Rank = TEXT("A\nB\nPilot's own\n\"\""), Mood = TEXT("\"\"\n\"two\\nlines\"\n\"\\\"so\\\"\"");
	TestTrue(TEXT("Open again. ") + D.Error(), D.Click(TEXT("tab:schema")) && D.Click(TEXT("editTable:voyage")) && D.Click(TEXT("spec:name:3")) && D.Value(TEXT("#specChoices")) == Rank);
	TestTrue(TEXT("Another column. ") + D.Error(), All(D, {{TEXT("specAdd"), nullptr}, {TEXT("spec:name:6"), TEXT("mood")}, {TEXT("#specChoices"), *Mood}, {TEXT("specApply"), nullptr}}) && !D.Window().HasModal());
	TestTrue(TEXT("The same choices. ") + D.Value(TEXT("#specChoices")), D.Click(TEXT("editTable:voyage")) && D.Click(TEXT("spec:name:6")) && D.Value(TEXT("#specChoices")) == Mood && D.Click(TEXT("dismiss")));

	TSharedPtr<FJsonObject> Reply;
	FString Error;
	TestTrue(TEXT("Publish. ") + Error, D.Window().Bench.Run(TEXT("sync"), MakeShared<FJsonObject>(), Reply, Error));
	const FString Text = Project.Read(TEXT("schema/voyage.generated.sql"));
	for (const TCHAR* Line : {TEXT("    \"pilot_id\" TEXT NOT NULL,\n"), TEXT("    \"done\" INTEGER NOT NULL DEFAULT (0) CHECK (\"done\" IN (0, 1)),\n"),
		TEXT("    \"rank\" TEXT NOT NULL DEFAULT ('B') CHECK (\"rank\" IN ('A', 'B', 'Pilot''s own', '')),\n"), TEXT("    \"notes\" TEXT DEFAULT ('{}') CHECK (json_valid(\"notes\")),\n"),
		TEXT("    \"stars\" INTEGER CHECK (\"stars\" >= 0) CHECK (\"stars\" <= 3),\n"), TEXT("    PRIMARY KEY (\"mission_id\", \"pilot_id\"),\n    FOREIGN KEY (\"pilot_id\") REFERENCES \"pilot\" (\"id\")\n) STRICT;\n"),
		TEXT("CREATE INDEX \"ix_voyage__stars\" ON \"voyage\" (\"stars\");\n"), TEXT("{\"columns\":[\"mission_id\"],\"table\":\"mission\",\"target\":[\"id\"]}")})
		TestTrue(FString(TEXT("The file has ")) + Line + TEXT("in ") + Text, Text.Contains(Line, ESearchCase::CaseSensitive));
	TestTrue(TEXT("Listed in the world"), Project.Read(TEXT("profile.json")).Contains(TEXT("\"audit_log\",\n        \"voyage\"")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaEditTest, "UnrealExtendedSQL.Window.Schema.Edit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaEditTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:schema")) && D.Click(TEXT("editTable:mission")) && D.Has(TEXT("spec:name:10")))) return false;
	TestTrue(TEXT("A used column stays, and the button says why"), D.IsDisabled(TEXT("specRemove:3")) && D.Label(TEXT("specRemove:3")).Contains(TEXT("queries/list_missions.sql")) && !D.IsDisabled(TEXT("specRemove:4")));
	TestTrue(TEXT("The key names its readers"), D.Click(TEXT("spec:name:0")) && D.Words(TEXT("modal")).Contains(TEXT("progress.mission_id")));
	TestTrue(TEXT("Rename a used column. ") + D.Error(), D.Type(TEXT("spec:name:3"), TEXT("credits")) && D.Click(TEXT("specCheck")));
	const FString Report = D.Words(TEXT("modal"));
	TestTrue(TEXT("The report lists every file that follows. ") + Report, Report.Contains(TEXT("reward → credits")) && Report.Contains(TEXT("Update queries/list_missions.sql, queries/region_rewards.sql, views/mission_board.sql, views/region_totals.sql")));
	TestTrue(TEXT("Another edit removes the old report"), D.Type(TEXT("spec:name:4"), TEXT("rank")) && !D.Words(TEXT("modal")).Contains(TEXT("SQLite checks passed")));
	TestTrue(TEXT("Add a column. ") + D.Error(), All(D, {{TEXT("specAdd"), nullptr}, {TEXT("spec:name:11"), TEXT("priority")}, {TEXT("spec:type:11"), TEXT("INTEGER")}, {TEXT("spec:required:11"), nullptr}}));
	TestTrue(TEXT("Rows need a value. ") + D.Window().Message(), D.Click(TEXT("specApply")) && D.Window().Message() == TEXT("Row 1 of mission: priority requires a value or a default") && D.Window().HasModal());
	TestEqual(TEXT("The input stays"), D.Value(TEXT("spec:name:11")), FString(TEXT("priority")));
	TestTrue(TEXT("Give a default. ") + D.Error(), D.Click(TEXT("spec:name:11")) && D.Click(TEXT("#hasDefault")) && D.Focused() == TEXT("#specDefault") && D.Type(TEXT("#specDefault"), TEXT("5")) && D.Window().Message().IsEmpty());
	TestTrue(TEXT("Move it up. ") + D.Error(), D.Click(TEXT("specUp:11")) && D.Value(TEXT("spec:name:10")) == TEXT("priority") && D.Value(TEXT("#specDefault")) == TEXT("5"));
	TestTrue(TEXT("Remove a column nobody uses. ") + D.Error(), D.Click(TEXT("specRemove:4")) && D.Value(TEXT("spec:name:4")) == TEXT("repeatable"));
	TestTrue(TEXT("Lost values need a second click. ") + D.Error(), D.Click(TEXT("specApply")) && D.Words(TEXT("modal")).Contains(TEXT("Drop mission.difficulty and its stored values")) && D.Has(TEXT("specApply:confirmed")));
	if (!TestTrue(TEXT("Confirm. ") + D.Error() + D.Window().Message(), D.Click(TEXT("specApply:confirmed")) && !D.Window().HasModal())) return false;
	TestEqual(TEXT("Message"), D.Window().Message(), FString(TEXT("Updated mission · 16 rows")));
	const auto* Mission = D.Window().Project.Table(TEXT("mission"));
	TestTrue(TEXT("The draft"), Mission && !Mission->Column(TEXT("reward")) && !Mission->Column(TEXT("difficulty")) && Mission->Column(TEXT("credits")) && Mission->Column(TEXT("priority"))->Default == TEXT("5"));
	TestTrue(TEXT("Nothing is broken"), D.Window().Project.Problem.IsEmpty());
	TestTrue(TEXT("One undo takes everything back"), D.Click(TEXT("undo")) && D.Window().Project.Changes == 0 && D.Window().Project.Table(TEXT("mission"))->Column(TEXT("reward")));

	// Text that is not applied asks once.
	TestTrue(TEXT("Unchanged, the dialog closes at once"), D.Click(TEXT("editTable:region")) && D.Key(TEXT("Escape")) && !D.Window().HasModal());
	TestTrue(TEXT("Changed, it asks. ") + D.Error(), D.Click(TEXT("editTable:region")) && D.Type(TEXT("#tableName"), TEXT("zone")) && D.Key(TEXT("Escape")) && D.Has(TEXT("specLeave")) && D.Value(TEXT("#tableName")) == TEXT("zone"));
	TestTrue(TEXT("Keep editing"), D.Click(TEXT("specStay")) && D.Window().HasModal() && !D.Has(TEXT("specLeave")));
	TestTrue(TEXT("Discard"), D.Click(TEXT("dismiss")) && D.Click(TEXT("specLeave")) && !D.Window().HasModal() && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Rename the table. ") + D.Error() + D.Window().Message(), D.Click(TEXT("editTable:region")) && D.Type(TEXT("#tableName"), TEXT("zone")) && D.Click(TEXT("specApply")) && D.Window().SchemaTable == TEXT("zone"));
	TestTrue(TEXT("Its readers follow"), D.Window().Project.Problem.IsEmpty() && D.Window().Project.Table(TEXT("mission"))->Column(TEXT("region"))->RefTable == TEXT("zone"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaTablesTest, "UnrealExtendedSQL.Window.Schema.Tables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaTablesTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	FDriver D(Project);
	TestTrue(TEXT("Duplicate with rows. ") + D.Error(), D.Click(TEXT("tableMenu:region")) && D.Click(TEXT("duplicateTable:region")) && D.Value(TEXT("#tableName")) == TEXT("region_copy") && D.Click(TEXT("#copyData")) && D.Click(TEXT("specApply")));
	const auto* Twin = D.Window().Project.Table(TEXT("region_copy"));
	TestTrue(TEXT("The copy has the rows. ") + D.Window().Message(), Twin && Twin->Rows == 4 && !Twin->bWorld);
	TestTrue(TEXT("A second copy has a free name"), D.Click(TEXT("tableMenu:region")) && D.Click(TEXT("duplicateTable:region")) && D.Value(TEXT("#tableName")) == TEXT("region_copy2") && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("Drop asks. ") + D.Error(), D.Click(TEXT("tableMenu:region_copy")) && D.Click(TEXT("dropTable:region_copy")) && D.Words(TEXT("modal")).Contains(TEXT("4 rows")));
	TestTrue(TEXT("Drop. ") + D.Error(), D.Click(TEXT("dropNow:region_copy")) && !D.Window().Project.Table(TEXT("region_copy")) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Undo restores it"), D.Click(TEXT("undo")) && D.Window().Project.Table(TEXT("region_copy")));
	TestTrue(TEXT("A used table names its users. ") + D.Error(), D.Click(TEXT("tableMenu:region")) && D.Click(TEXT("dropTable:region")) && !D.Has(TEXT("dropNow:region")) && D.Has(TEXT("editTable:mission:region")) && D.Has(TEXT("open:region_rewards")));
	TestTrue(TEXT("Go to one"), D.Click(TEXT("editTable:mission:region")) && D.Words(TEXT("modal")).Contains(TEXT("Edit table · mission")) && D.Click(TEXT("dismiss")));

	const FString Out = Project.Root / TEXT("out.sql");
	FString Offered;
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { Offered = Name; Path = Out; return true; };
	const auto Saved = [&Out] { FString Text; FFileHelper::LoadFileToString(Text, *Out); return Text; };
	const auto Plain = [&Project](const TCHAR* Path) { return Project.Read(Path).Replace(TEXT("\r\n"), TEXT("\n")); };
	TestTrue(TEXT("Export DDL. ") + D.Error(), D.Click(TEXT("tableMenu:mission")) && D.Click(TEXT("tableDDL:mission")) && D.Click(TEXT("saveDDL:mission")) && Offered == TEXT("mission.generated.sql"));
	TestEqual(TEXT("The same text as in the project"), Saved(), Plain(TEXT("schema/mission.generated.sql")));
	TestTrue(TEXT("Export rows"), D.Click(TEXT("saveRows:mission")) && Offered == TEXT("mission.rows.sql"));
	TestEqual(TEXT("The same rows as in the project"), Saved(), Plain(TEXT("rows/mission.rows.sql")));
	D.Window().Outside.SaveFile = [](const FString&, const FString&, const FString&, const FString&, FString&) { return false; };
	IFileManager::Get().Delete(*Out);
	TestTrue(TEXT("Cancel saves nothing"), D.Click(TEXT("saveRows:mission")) && Saved().IsEmpty() && D.Click(TEXT("dismiss")));

	TestTrue(TEXT("A migration draft. ") + D.Error(), D.Click(TEXT("tab:schema")) && D.Click(TEXT("col:mission:title")) && D.Click(TEXT("editDef")) && D.Click(TEXT("draftDefinition")));
	TestTrue(TEXT("It opens"), D.Window().Tab == TEXT("migration") && D.Window().Project.Migrations.Contains(TEXT("0009_rename_title")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaKeysTest, "UnrealExtendedSQL.Window.Schema.Keys", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaKeysTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	// A table that somebody wrote by hand, with a check that the designer does not know.
	Project.Write(TEXT("schema/region.sql"), TEXT("CREATE TABLE region (id TEXT NOT NULL PRIMARY KEY, name TEXT NOT NULL UNIQUE, weather TEXT NOT NULL DEFAULT '{}', CHECK (id <> name)) STRICT;\n"));
	IFileManager::Get().Delete(*(Project.Source / TEXT("schema/region.generated.sql")));
	FDriver D(Project);
	if (!TestTrue(TEXT("Open. ") + D.Error() + D.Window().Message(), D.Click(TEXT("tab:schema")) && D.Click(TEXT("open:region")))) return false;
	TestTrue(TEXT("Handwritten: everything is shown, nothing can be edited"), D.IsDisabled(TEXT("editTable:region")) && D.IsDisabled(TEXT("dropTable:region")) && D.IsDisabled(TEXT("newColumn:region"))
		&& D.Find(TEXT("editTable:region"))->Tip.Contains(TEXT("written by hand")) && D.Has(TEXT("col:region:weather")) && !D.IsDisabled(TEXT("editDef")));
	TestTrue(TEXT("The menu says the same"), D.Click(TEXT("tableMenu:region")) && D.IsDisabled(TEXT("editTable:region")) && !D.IsDisabled(TEXT("duplicateTable:region")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("Its SQL is complete"), D.Click(TEXT("showSql")) && D.Words(TEXT("work")).Contains(TEXT("CHECK (id <> name)")) && D.Click(TEXT("showGraph")));

	// A reference to a key with two columns.
	TestTrue(TEXT("New table. ") + D.Error(), All(D, {{TEXT("newTable"), nullptr}, {TEXT("#tableName"), TEXT("replay")}, {TEXT("specAdd"), nullptr}, {TEXT("spec:name:1"), TEXT("mission_id")},
		{TEXT("specAdd"), nullptr}, {TEXT("spec:name:2"), TEXT("pilot")}, {TEXT("#specRef"), TEXT("progress (pilot_id, mission_id)")}}));
	const auto Part = [&D](const TCHAR* Id) { const auto Box = D.Find(Id); const auto* Now = Box ? Box->Options.FindByPredicate([&Box](const auto& Item) { return Item.Key == Box->Get(); }) : nullptr; return Now ? Now->Value : FString(); };
	TestTrue(TEXT("Each part finds its column"), Part(TEXT("#specLink0_0")) == TEXT("pilot") && Part(TEXT("#specLink0_1")) == TEXT("mission_id") && D.Value(TEXT("#specRef")).IsEmpty());
	TestTrue(TEXT("Choose another and back. ") + D.Error(), D.Pick(TEXT("#specLink0_0"), TEXT("id")) && Part(TEXT("#specLink0_0")) == TEXT("id") && D.Pick(TEXT("#specLink0_0"), TEXT("pilot")));
	TestTrue(TEXT("Create. ") + D.Error() + D.Window().Message(), D.Click(TEXT("specApply")) && !D.Window().HasModal());
	const auto* Replay = D.Window().Project.Table(TEXT("replay"));
	TestTrue(TEXT("One reference with two columns"), Replay && Str(*Items(*Replay->Json, TEXT("references"))[0]->AsObject(), TEXT("table")) == TEXT("progress") && D.Words(TEXT("work.foot")).Contains(TEXT("7 tables · 6 foreign keys")));
	TestTrue(TEXT("It is shown"), D.Click(TEXT("col:replay:pilot")) && D.Label(TEXT("col:progress:pilot_id")).Contains(TEXT("pilot_id")) && D.Words(TEXT("details")).Contains(TEXT("→ progress.pilot_id, mission_id")));
	TestTrue(TEXT("Rename a part of it. ") + D.Error() + D.Window().Message(), D.Click(TEXT("editTable:replay")) && D.Type(TEXT("spec:name:2"), TEXT("who")) && D.Click(TEXT("specApply")) && !D.Window().HasModal());
	TestTrue(TEXT("The reference follows"), Strings(*Items(*D.Window().Project.Table(TEXT("replay"))->Json, TEXT("references"))[0]->AsObject(), TEXT("columns")) == TArray<FString>({TEXT("who"), TEXT("mission_id")}));
	TestTrue(TEXT("Take it away. ") + D.Error(), D.Click(TEXT("editTable:replay")) && D.Click(TEXT("specUnlink:0")) && D.Click(TEXT("specApply")) && D.Words(TEXT("work.foot")).Contains(TEXT("5 foreign keys")));

	// The order of a key.
	TestTrue(TEXT("Turn the key around. ") + D.Error(), D.Click(TEXT("editTable:progress")) && D.Click(TEXT("spec:name:1")) && D.Value(TEXT("#specPart")) == TEXT("2") && D.Pick(TEXT("#specPart"), TEXT("1 of 2")) && D.Click(TEXT("specApply")));
	const FString Words = D.Words(TEXT("modal"));
	TestTrue(TEXT("Risk and policy are named. ") + Words, Words.Contains(TEXT("Key changes from pilot_id + mission_id to mission_id + pilot_id")) && Words.Contains(TEXT("Visibility resets to Server only")));
	TestTrue(TEXT("Confirm. ") + D.Error() + D.Window().Message(), D.Click(TEXT("specApply:confirmed")) && D.Window().Message().EndsWith(TEXT("Access reset to Server only")) && !D.Window().Project.Policies.Contains(TEXT("progress")));
	TestEqual(TEXT("The key"), FString::Join(D.Window().Project.Table(TEXT("progress"))->Keys, TEXT(" ")), FString(TEXT("mission_id pilot_id")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaRefusalsTest, "UnrealExtendedSQL.Window.Schema.Refusals", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaRefusalsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	FDriver D(Project, FIntPoint(900, 700));
	if (!TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:schema")) && D.Click(TEXT("newTable")))) return false;
	const auto Refused = [&](const TCHAR* What, const TCHAR* Reason)
	{
		const bool bDone = D.Click(TEXT("specApply"));
		TestTrue(FString(What) + TEXT(" · ") + D.Error() + TEXT(" · ") + D.Window().Message(), bDone && D.Window().HasModal() && D.Window().Message().Contains(Reason));
	};
	Refused(TEXT("No name"), TEXT("Use a lower_case table name that starts with a letter"));
	D.Type(TEXT("#tableName"), TEXT("mission"));
	Refused(TEXT("Taken by a table"), TEXT("mission already exists. Choose another name"));
	D.Type(TEXT("#tableName"), TEXT("list_missions"));
	Refused(TEXT("Taken by a query"), TEXT("list_missions already exists"));
	D.Type(TEXT("#tableName"), TEXT("Voyage"));
	Refused(TEXT("Upper case"), TEXT("Use a lower_case table name"));
	D.Type(TEXT("#tableName"), TEXT("voyage"));
	D.Click(TEXT("spec:pk:0"));
	Refused(TEXT("No key"), TEXT("voyage needs a primary key"));
	D.Click(TEXT("spec:pk:0"));
	D.Click(TEXT("specAdd"));
	Refused(TEXT("No column name"), TEXT("Column 2 needs a lower_case name"));
	D.Type(TEXT("spec:name:1"), TEXT("id"));
	Refused(TEXT("Twice"), TEXT("Two columns have the name id"));
	All(D, {{TEXT("spec:name:1"), TEXT("amount")}, {TEXT("spec:type:1"), TEXT("INTEGER")}, {TEXT("#hasDefault"), nullptr}, {TEXT("#specDefault"), TEXT("many")}});
	Refused(TEXT("Default"), TEXT("The default of amount is no INTEGER value"));
	All(D, {{TEXT("#specDefault"), TEXT("4")}, {TEXT("#specMin"), TEXT("5")}});
	Refused(TEXT("Default below the minimum"), TEXT("amount must be at least 5"));
	All(D, {{TEXT("#specMin"), TEXT("3")}, {TEXT("#specMax"), TEXT("2")}});
	Refused(TEXT("Limits"), TEXT("The minimum of amount is above its maximum"));
	D.Type(TEXT("#specMax"), TEXT("9223372036854775807"));
	TestTrue(TEXT("Correct, it works. ") + D.Error() + D.Window().Message(), D.Click(TEXT("specApply")) && !D.Window().HasModal());
	TestEqual(TEXT("A large number keeps every digit"), D.Window().Project.Table(TEXT("voyage"))->Column(TEXT("amount"))->Max, FString(TEXT("9223372036854775807")));

	// Pins of Blueprints and files that changed meanwhile.
	TestTrue(TEXT("Convert a column with a pin. ") + D.Error(), D.Click(TEXT("editTable:mission")) && D.Pick(TEXT("spec:type:3"), TEXT("TEXT")));
	Refused(TEXT("Pin"), TEXT("Blueprint pin"));
	TestTrue(TEXT("Leave"), D.Click(TEXT("dismiss")) && D.Click(TEXT("specLeave")));
	TestTrue(TEXT("Test a change. ") + D.Error(), D.Click(TEXT("editTable:audit_log")) && D.Click(TEXT("specAdd")) && D.Type(TEXT("spec:name:4"), TEXT("extra")) && D.Click(TEXT("specRemove:1")) && D.Click(TEXT("specApply")) && D.Has(TEXT("specApply:confirmed")));
	Project.Write(TEXT("rows/region.rows.sql"), Project.Read(TEXT("rows/region.rows.sql")).Replace(TEXT("Dusk Valley"), TEXT("Dawn Valley")));
	TestTrue(TEXT("Somebody else saved a file. The confirmation no longer counts. ") + D.Window().Message(), D.Click(TEXT("specApply:confirmed")) && D.Window().HasModal() && !D.Window().Message().IsEmpty() && D.Value(TEXT("spec:name:3")) == TEXT("extra"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSchemaLargeTest, "UnrealExtendedSQL.Window.Schema.Large", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSchemaLargeTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::SchemaTests;
	const FProjectCopy Project;
	for (const TCHAR* Folder : {TEXT("schema"), TEXT("columns"), TEXT("rows"), TEXT("seeds"), TEXT("views"), TEXT("queries"), TEXT("policies"), TEXT("migrations")})
		IFileManager::Get().DeleteDirectory(*(Project.Source / Folder), false, true);
	constexpr int32 Tables = 200;
	FString Names;
	for (int32 I = 0; I < Tables; ++I)
	{
		FString Sql = FString::Printf(TEXT("CREATE TABLE t%03d (id TEXT NOT NULL PRIMARY KEY, title TEXT NOT NULL, amount INTEGER NOT NULL DEFAULT 0, note TEXT"), I);
		for (int32 J = 1; J <= 3; ++J) Sql += FString::Printf(TEXT(", link%d TEXT REFERENCES t%03d(id)"), J, (I * 7 + J * 31) % Tables);
		Project.Write(FString::Printf(TEXT("schema/t%03d.sql"), I), Sql + TEXT(") STRICT;\n"));
		Names += FString::Printf(TEXT("%s\"t%03d\""), I ? TEXT(",") : TEXT(""), I);
	}
	Project.Write(TEXT("profile.json"), TEXT("{\"format\":1,\"id\":\"large\",\"databases\":{\"catalog\":{\"storage\":\"image\",\"tables\":[") + Names + TEXT("]}}}"));
	FDriver D(Project);
	const auto Timed = [this](const TCHAR* What, double Limit, TFunctionRef<void()> Do)
	{
		const double Start = FPlatformTime::Seconds();
		Do();
		const double Taken = (FPlatformTime::Seconds() - Start) * 1000;
		AddInfo(FString::Printf(TEXT("%s: %.1f ms"), What, Taken));
		TestTrue(FString::Printf(TEXT("%s took %.1f ms, limit %.0f"), What, Taken, Limit), Taken < Limit);
	};
	if (!TestTrue(TEXT("Open. ") + D.Error() + D.Window().Message(), D.Click(TEXT("tab:schema")) && D.Words(TEXT("work.foot")).Contains(TEXT("200 tables · 600 foreign keys")))) return false;
	D.Window().Redraw(); // The first one also asks for the table's SQL.
	Timed(TEXT("Draw the page"), 400, [&] { D.Window().Redraw(); });
	Timed(TEXT("The first frame"), 200, [&] { D.Frame(); });
	D.Settle();
	Timed(TEXT("One frame"), 40, [&] { D.Frame(); });
	int32 Built = 0;
	Walk(D.Find(TEXT("#diagram"))->Widget.Pin().ToSharedRef(), [&Built](const TSharedRef<SWidget>& Widget) { const auto Control = Widget->GetMetaData<FControl>(); Built += Control && Control->Id.StartsWith(TEXT("editTable:")); return true; });
	TestTrue(FString::Printf(TEXT("Only tables near the view are built, not %d"), Built), Built > 5 && Built < 60);
	TestTrue(TEXT("A table far away is found and shown. ") + D.Error(), D.Click(TEXT("col:t150:link2")) && D.Window().Column == TEXT("link2") && D.Click(TEXT("open:t000")) && PlaceOf(D, TEXT("t000")).X > 0);
	const auto Empty = PlaceOf(D, TEXT("t001"));
	TestTrue(TEXT("The empty sheet can be dragged. ") + D.Error(), D.Drag(TEXT("#diagram"), FVector2f(-100, -60), FVector2f(264, 300)) && PlaceOf(D, TEXT("t001")).Equals(Empty + FVector2f(-100, -60), 2)
		&& D.Drag(TEXT("#diagram"), FVector2f(100, 60), FVector2f(164, 240)) && PlaceOf(D, TEXT("t001")).Equals(Empty, 2));
	const auto Before = PlaceOf(D, TEXT("t000"));
	Timed(TEXT("Drag in four steps"), 1200, [&] { TestTrue(TEXT("Drag. ") + D.Error(), D.Drag(TEXT("drag:t000"), FVector2f(120, 90), FVector2f(60, 17))); });
	TestTrue(FString::Printf(TEXT("It moved from %s to %s"), *Before.ToString(), *PlaceOf(D, TEXT("t000")).ToString()), PlaceOf(D, TEXT("t000")).Equals(Before + FVector2f(120, 90), 2));
	TestTrue(TEXT("Every table fits at the smallest scale or scrolls"), D.Click(TEXT("zoomFit")) && D.Click(TEXT("open:t199")) && PlaceOf(D, TEXT("t199")).X > 0);
	D.Settle();
	Timed(TEXT("One frame with the smallest scale"), 80, [&] { D.Frame(); });
	TestTrue(TEXT("Arrange. ") + D.Error(), D.Click(TEXT("arrange")) && D.Click(TEXT("col:t150:link2")) && D.Window().Column == TEXT("link2"));
	return !HasAnyErrors();
}

#endif
