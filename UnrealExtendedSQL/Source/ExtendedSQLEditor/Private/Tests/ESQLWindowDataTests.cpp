// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLExtensions.h"
#include "ESQLReferenceFixture.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "Widgets/Views/STableViewBase.h"

/** The Data tab, used as a person does. Each test works on its own copy of a real project. */
namespace ESQL::Window::DataTests
{
namespace
{
	constexpr auto DataFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** One stored value of the draft, read with a client of its own. "(none)" for a missing row. */
	FString Stored(const FProjectCopy& Project, const TCHAR* Table, const TCHAR* Key, const TCHAR* Column)
	{
		TSharedPtr<FJsonObject> Reply;
		FString Error;
		if (!Project.Bench().Run(TEXT("page"), Json({{TEXT("table"), Table}, {TEXT("limit"), 1000}}), Reply, Error)) return Error;
		const auto Names = Strings(*Reply, TEXT("columns"));
		for (const auto& Line : Items(*Reply, TEXT("rows")))
			if (Str(*Line->AsArray()[0]->AsObject(), TEXT("value")) == Key)
			{
				const auto Cell = Line->AsArray()[Names.IndexOfByKey(Column)]->AsObject();
				return IsNull(*Cell) ? FString(TEXT("NULL")) : Str(*Cell, TEXT("value"));
			}
		return TEXT("(none)");
	}

	/** The words of one row of the grid. */
	FString Line(const FDriver& D, int32 Index)
	{
		const auto Control = D.Find(FString::Printf(TEXT("row:%d"), Index));
		return Control ? Words(Control->Widget.Pin().ToSharedRef()) : FString();
	}

	/** A catalog table with a column of every special kind, for a copy of the sample. */
	bool AddGear(const FProjectCopy& Project, const FString& Asset)
	{
		const FString Profile = Project.Read(TEXT("profile.json")).Replace(TEXT("\"mission\","), TEXT("\"gear\",\n        \"mission\","));
		return Project.Write(TEXT("profile.json"), Profile) &&
			Project.Write(TEXT("schema/gear.sql"), TEXT("CREATE TABLE gear(id INTEGER PRIMARY KEY, name TEXT, picture TEXT, class TEXT, channel TEXT, kind TEXT, weight REAL, data BLOB, serial INTEGER UNIQUE, mission TEXT REFERENCES mission(id), any_value ANY, note TEXT NOT NULL DEFAULT (upper('x'))) STRICT;\n")) &&
			Project.Write(TEXT("rows/gear.rows.sql"), FString::Printf(TEXT("INSERT INTO \"gear\" (\"id\",\"name\",\"picture\",\"class\",\"channel\",\"kind\",\"weight\",\"data\",\"serial\",\"mission\",\"any_value\",\"note\") VALUES (1,'Lamp','%s','/Script/Engine.Actor','ECC_Pawn','Extended.SQL.Ready',1.5,X'00FF',7,NULL,5,'First'||char(10)||'Second');\n"), *Asset)) &&
			Project.Write(TEXT("columns/gear.json"), TEXT(R"({"table":"gear","label":"name","columns":{"name":{"type":"localized","namespace":"Gear"},"picture":{"type":"asset","class":"/Script/CoreUObject.Object","display":{"as":"image"}},"class":{"type":"class","base":"/Script/Engine.Actor"},"channel":{"type":"enum","enum":"/Script/Engine.ECollisionChannel"},"kind":{"type":"tag","root":"Extended.SQL"}}})"));
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataGridTest, "UnrealExtendedSQL.Window.Data.Grid", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataGridTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Foot = [&D](const TCHAR* Words) { return D.Words(TEXT("work.foot")).Contains(Words); };
	if (!TestTrue(TEXT("The first table. ") + D.Error(), D.Window().Table == TEXT("mission") && Foot(TEXT("16 of 16 rows")))) return false;
	TestTrue(TEXT("A row shows labels and words, not keys: ") + Line(D, 0), Line(D, 0).Contains(TEXT("Align the array")) && Line(D, 0).Contains(TEXT("Dusk Valley")) && Line(D, 0).Contains(TEXT("1 item")));
	TestTrue(TEXT("Title of a column"), D.Label(TEXT("sort:time_limit_sec")) == TEXT("Time limit (s)"));

	// Order
	TestTrue(TEXT("Sort. ") + D.Error(), D.Click(TEXT("sort:reward")) && Line(D, 0).Contains(TEXT("Patrol the pass")));
	TestTrue(TEXT("The selected row stays selected"), D.Value(TEXT("record:id")) == TEXT("array"));
	TestTrue(TEXT("And back"), D.Click(TEXT("sort:reward")) && Line(D, 0).Contains(TEXT("Crown of fire")));
	TestTrue(TEXT("A row of the sorted list"), D.Click(TEXT("row:0")) && D.Value(TEXT("record:id")) == TEXT("summit") && D.Window().Key.Num() == 1);

	// Search and filter
	TestTrue(TEXT("Search in labels. ") + D.Error(), D.Type(TEXT("#gridFind"), TEXT("frost ba")) && Foot(TEXT("4 of 16 rows")) && D.Focused() == TEXT("#gridFind"));
	TestTrue(TEXT("The first match is selected"), D.Value(TEXT("record:region")) == TEXT("frost"));
	TestTrue(TEXT("Nothing matches"), D.Type(TEXT("#gridFind"), TEXT("zzz")) && Foot(TEXT("0 of 16 rows")) && D.Words(TEXT("work")).Contains(TEXT("No matching rows.")) && D.IsDisabled(TEXT("delete")) &&
		D.Words(TEXT("details")).Contains(TEXT("Clear the filter")));
	TestTrue(TEXT("Clear"), D.Click(TEXT("clearFilters")) && Foot(TEXT("16 of 16 rows")) && D.Value(TEXT("#gridFind")).IsEmpty() && !D.IsDisabled(TEXT("delete")));
	const auto Filter = [&D](const TCHAR* Column, const TCHAR* Op, const TCHAR* Value)
	{
		return D.Click(TEXT("filter")) && D.Pick(TEXT("bind:filterCol"), Column) && D.Pick(TEXT("bind:filterOp"), Op) && D.Type(TEXT("#filterVal"), Value) && D.Click(TEXT("filterBy"));
	};
	TestTrue(TEXT("Greater. ") + D.Error(), Filter(TEXT("reward"), TEXT("Greater than"), TEXT("300")) && Foot(TEXT("3 of 16 rows")) && D.Label(TEXT("clearFilters")).Contains(TEXT("reward")));
	TestTrue(TEXT("Equals in any column"), Filter(TEXT("Any column"), TEXT("Equals"), TEXT("elite")) && Foot(TEXT("3 of 16 rows")));
	TestTrue(TEXT("NULL"), Filter(TEXT("title"), TEXT("Is NULL"), TEXT("")) && Foot(TEXT("0 of 16 rows")) && D.Click(TEXT("clearFilters")));

	// Columns and density
	TestTrue(TEXT("Hide a column. ") + D.Error(), D.Click(TEXT("gridColumns")) && D.Click(TEXT("show:title")) && D.Click(TEXT("#denseRows")) && D.Click(TEXT("setCols")) && !D.Has(TEXT("sort:title")) && D.Has(TEXT("sort:id")));
	const auto Height = [&D] { return D.Find(TEXT("row:0"))->Widget.Pin()->GetPaintSpaceGeometry().GetLocalSize().Y; };
	TestTrue(TEXT("Compact rows"), FMath::IsNearlyEqual(Height(), 32, 1));
	TestTrue(TEXT("The table keeps its columns"), D.Click(TEXT("open:region")) && D.Has(TEXT("sort:name")) && D.Click(TEXT("open:mission")) && !D.Has(TEXT("sort:title")));
	D.Click(TEXT("gridColumns"));
	for (const FString& Id : D.Window().Ids(TEXT("show:"))) if (D.Value(Id) == TEXT("true")) D.Click(Id);
	TestTrue(TEXT("One column has to stay"), D.Click(TEXT("setCols")) && D.Window().Message() == TEXT("Keep a visible column."));
	TestTrue(TEXT("Show all"), D.Click(TEXT("allCols")) && D.Click(TEXT("setCols")) && D.Has(TEXT("sort:title")));

	// The bar under the table takes its room after the first layout. The last row stays whole above it.
	D.Resize(FIntPoint(1280, 800));
	const auto Cut = [&D](const TCHAR* Id)
	{
		const auto Line = D.Find(Id) ? D.Find(Id)->Widget.Pin() : nullptr;
		auto Around = Line;
		while (Around && Around->GetTypeAsString() != TEXT("SLines")) Around = Around->GetParentWidget();
		if (!Around || StaticCastSharedPtr<STableViewBase>(Around)->GetScrollOffset() <= 0) return 1000.f; // It has to scroll.
		return Line->GetPaintSpaceGeometry().GetLayoutBoundingRect().Bottom - Around->GetPaintSpaceGeometry().GetLayoutBoundingRect().Bottom;
	};
	TestTrue(TEXT("A new last row. ") + D.Error(), D.Click(TEXT("new")) && D.Type(TEXT("entry:id"), TEXT("whiteout")) && D.Type(TEXT("entry:title"), TEXT("Wait")) && D.Click(TEXT("addRecord")) && D.Value(TEXT("record:id")) == TEXT("whiteout"));
	TestTrue(FString::Printf(TEXT("It is whole. Cut by %.1f"), Cut(TEXT("row:16"))), Cut(TEXT("row:16")) < 1);
	D.Window().Redraw();
	D.Settle();
	TestTrue(FString::Printf(TEXT("And stays whole. Cut by %.1f"), Cut(TEXT("row:16"))), Cut(TEXT("row:16")) < 1 && D.Click(TEXT("undo")));

	// A table starts at its first column. The user's place stays only while the table is open.
	D.Resize(FIntPoint(1280, 800));
	const auto AtStart = [&D]
	{
		float Offset = -1; // A cell that is scrolled away is not painted, so its place would be an old one.
		Walk(D.Root(), [&Offset](const TSharedRef<SWidget>& Widget)
		{
			if (const auto Kept = Widget->GetMetaData<FKept>(); Kept && Kept->Key == TEXT("scroll x #grid")) Offset = FCString::Atof(*Kept->Save());
			return true;
		});
		return Offset == 0;
	};
	TestTrue(TEXT("At the start"), AtStart());
	TestTrue(TEXT("A tick at the far end stays in view. ") + D.Error(), D.Click(TEXT("tick:0:optional")) && D.Click(TEXT("tick:0:optional")) && !AtStart());
	TestTrue(TEXT("Another table and back"), D.Click(TEXT("open:region")) && D.Click(TEXT("open:mission")) && AtStart());
	TestTrue(TEXT("A new row shows its key. ") + D.Error(), D.Click(TEXT("tick:0:optional")) && D.Click(TEXT("tick:0:optional")) && D.Click(TEXT("new")) && D.Type(TEXT("entry:id"), TEXT("moor")) && D.Type(TEXT("entry:title"), TEXT("Cross the moor")) &&
		D.Click(TEXT("addRecord")) && AtStart() && D.Click(TEXT("undo")));
	D.Resize(FIntPoint(1600, 960));

	// Views
	TestTrue(TEXT("A view. ") + D.Error(), D.Click(TEXT("open:mission_board")) && !D.Has(TEXT("new")) && !D.Has(TEXT("applyRecord")) && Foot(TEXT("Derived view")) && D.Has(TEXT("browse:mission")) && D.Has(TEXT("browse:region")) && !D.Has(TEXT("browse:pilot")));
	TestTrue(TEXT("Search in a view"), D.Type(TEXT("#gridFind"), TEXT("ember")) && Foot(TEXT("4 of 16 rows")) && D.Words(TEXT("details")).Contains(TEXT("Ember Peak")));
	TestTrue(TEXT("Its SQL"), D.Click(TEXT("ddl")) && D.Words(TEXT("modal")).Contains(TEXT("CREATE VIEW mission_board")) && D.Click(TEXT("dismiss")));
	TestTrue(TEXT("The SQL of a table"), D.Click(TEXT("browse:region")) && D.Click(TEXT("ddl")) && D.Words(TEXT("modal")).Contains(TEXT("CREATE TABLE \"region\"")) && !D.Words(TEXT("modal")).Contains(TEXT("esql-design")));
	TestTrue(TEXT("Its rows in Queries. ") + D.Error(), D.Click(TEXT("queryTable")) && D.Window().Tab == TEXT("query") && D.Value(TEXT("#sqlText")) == TEXT("SELECT * FROM \"region\" LIMIT 100;"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataKeysTest, "UnrealExtendedSQL.Window.Data.Keyboard", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataKeysTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Id = [&D] { return D.Value(TEXT("record:id")); };
	TestTrue(TEXT("Arrows. ") + D.Error(), D.Click(TEXT("row:2")) && D.Focused() == TEXT("#grid") && D.Key(TEXT("ArrowDown")) && Id() == TEXT("cavern") && D.Key(TEXT("ArrowUp")) && D.Key(TEXT("ArrowUp")) && Id() == TEXT("ascent"));
	TestTrue(TEXT("Both ends"), D.Key(TEXT("ArrowUp")) && D.Key(TEXT("ArrowUp")) && Id() == TEXT("array") && D.Key(TEXT("End")) && Id() == TEXT("survey") && D.Key(TEXT("Home")) && Id() == TEXT("array") && D.Key(TEXT("PageDown")) && Id() == TEXT("survey"));
	TestTrue(TEXT("Ctrl+F"), D.Key(TEXT("Ctrl+F")) && D.Focused() == TEXT("#gridFind"));
	TestTrue(TEXT("Ctrl+D"), D.Click(TEXT("row:0")) && D.Key(TEXT("Ctrl+D")) && D.Value(TEXT("entry:id")) == TEXT("array_copy") && D.Key(TEXT("Escape")) && !D.Window().HasModal());
	TestTrue(TEXT("Delete asks"), D.Click(TEXT("row:0")) && D.Key(TEXT("Delete")) && D.Has(TEXT("removeRecord")) && D.Key(TEXT("Escape")));
	TestTrue(TEXT("Delete in a text is no row command"), D.Click(TEXT("record:title")) && D.Key(TEXT("Delete")) && !D.Window().HasModal());
	D.Click(TEXT("discardRow"));
	TestTrue(TEXT("A double click opens the field. ") + D.Error(), D.Click(TEXT("row:4"), true) && Id() == TEXT("evac") && D.Focused().StartsWith(TEXT("record:")) | D.Focused().StartsWith(TEXT("jsonField:")));
	TestTrue(TEXT("Enter in the grid opens the last column"), D.Click(TEXT("row:1")) && D.Key(TEXT("Enter")) && !D.Focused().StartsWith(TEXT("#")));
	TestTrue(TEXT("Enter applies"), D.Write(TEXT("record:reward"), TEXT("321")) && D.Key(TEXT("Enter")) && Stored(Project, TEXT("mission"), TEXT("ascent"), TEXT("reward")) == TEXT("321"));
	TestTrue(TEXT("Moving with unsaved input is refused"), D.Write(TEXT("record:reward"), TEXT("5")));
	D.Window().Focus(TEXT("#grid"));
	TestTrue(TEXT("It says why"), D.Key(TEXT("ArrowDown")) && Id() == TEXT("ascent") && D.Window().Message().Contains(TEXT("Apply the selected row before moving")) && D.Value(TEXT("record:reward")) == TEXT("5"));
	TestTrue(TEXT("Enter in a new row adds it"), D.Click(TEXT("discardRow")) && D.Click(TEXT("open:region")) && D.Click(TEXT("new")) && D.Type(TEXT("entry:id"), TEXT("moor")) && D.Write(TEXT("entry:name"), TEXT("Moor")) && D.Key(TEXT("Enter")) &&
		Stored(Project, TEXT("region"), TEXT("moor"), TEXT("name")) == TEXT("Moor"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataFormTest, "UnrealExtendedSQL.Window.Data.Form", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataFormTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Now = [&Project](const TCHAR* Column, const TCHAR* Key = TEXT("beacon")) { return Stored(Project, TEXT("mission"), Key, Column); };
	TestTrue(TEXT("Nothing to apply. ") + D.Error(), D.Click(TEXT("row:2")) && D.Value(TEXT("record:id")) == TEXT("beacon") && D.IsDisabled(TEXT("applyRecord")));
	TestTrue(TEXT("Three fields. ") + D.Error(), D.Type(TEXT("record:title"), TEXT("Light it's \"big\" fire")) && D.Pick(TEXT("record:region"), TEXT("frost")) && D.Pick(TEXT("record:difficulty"), TEXT("Hard")) && !D.IsDisabled(TEXT("applyRecord")));
	TestTrue(TEXT("Same text again is no change"), D.Click(TEXT("discardRow")) && D.IsDisabled(TEXT("applyRecord")) && D.Value(TEXT("record:title")) == TEXT("Light the beacon") && D.Value(TEXT("record:region")) == TEXT("dusk"));
	D.Type(TEXT("record:title"), TEXT("Light it's \"big\" fire"));
	D.Pick(TEXT("record:region"), TEXT("frost"));
	D.Pick(TEXT("record:difficulty"), TEXT("Hard"));
	TestTrue(TEXT("Apply. ") + D.Error(), D.Click(TEXT("applyRecord")) && D.Window().Message() == TEXT("Applied row to mission.") && D.IsDisabled(TEXT("applyRecord")));
	TestEqual(TEXT("Title"), Now(TEXT("title")), FString(TEXT("Light it's \"big\" fire")));
	TestTrue(TEXT("The others"), Now(TEXT("region")) == TEXT("frost") && Now(TEXT("difficulty")) == TEXT("Hard") && D.Window().Project.Changes == 1);
	TestTrue(TEXT("The row is marked in the grid"), Line(D, 2).Contains(TEXT("●")) && !Line(D, 1).Contains(TEXT("●")));
	TestTrue(TEXT("One step back. ") + D.Error(), D.Click(TEXT("undo")) && Now(TEXT("title")) == TEXT("Light the beacon") && Now(TEXT("region")) == TEXT("dusk") && Now(TEXT("difficulty")) == TEXT("Standard") &&
		D.Value(TEXT("record:title")) == TEXT("Light the beacon") && !D.Window().Project.bCanUndo);
	TestTrue(TEXT("And forward"), D.Click(TEXT("redo")) && D.Value(TEXT("record:region")) == TEXT("frost") && D.Click(TEXT("undo")));

	// A tick in the grid is applied at once.
	TestTrue(TEXT("Tick. ") + D.Error(), D.Click(TEXT("tick:2:repeatable")) && Now(TEXT("repeatable")) == TEXT("0") && D.Label(TEXT("tick:2:repeatable")) == TEXT("False"));
	TestTrue(TEXT("Of another row"), D.Click(TEXT("tick:4:optional")) && Now(TEXT("optional"), TEXT("evac")) == TEXT("0") && D.Value(TEXT("record:id")) == TEXT("evac"));
	TestTrue(TEXT("In the form"), D.Click(TEXT("record:optional")) && D.Click(TEXT("applyRecord")) && Now(TEXT("optional"), TEXT("evac")) == TEXT("1"));

	// Wrong input stays in the form and says why.
	D.Click(TEXT("row:2"));
	const TPair<const TCHAR*, const TCHAR*> Wrong[] = {{TEXT(""), TEXT("Enter a valid INTEGER for reward.")}, {TEXT("1.5"), TEXT("Enter a valid INTEGER for reward.")},
		{TEXT("99999999999999999999"), TEXT("Enter a signed 64-bit integer for reward.")}, {TEXT("-1"), TEXT("reward must be at least 0")}};
	for (const auto& Case : Wrong)
	{
		TestTrue(FString(TEXT("Refused: ")) + Case.Key + TEXT(" ") + D.Window().Message(), D.Type(TEXT("record:reward"), Case.Key) && D.Click(TEXT("applyRecord")) && D.Window().Message().Contains(Case.Value) &&
			D.Value(TEXT("record:reward")) == Case.Key && !D.IsDisabled(TEXT("applyRecord")));
		TestTrue(TEXT("The stored value stays"), Now(TEXT("reward")) == TEXT("120"));
	}
	TestTrue(TEXT("Other spellings"), D.Type(TEXT("record:reward"), TEXT("+0150")) && D.Click(TEXT("applyRecord")) && Now(TEXT("reward")) == TEXT("150") && D.Value(TEXT("record:reward")) == TEXT("150"));
	TestTrue(TEXT("A title that another row has"), D.Type(TEXT("record:title"), TEXT("Repair the relay")) && D.Click(TEXT("applyRecord")) && D.Window().Message().Contains(TEXT("UNIQUE")) && D.Click(TEXT("discardRow")));
	TestTrue(TEXT("An empty key"), D.Type(TEXT("record:id"), TEXT(" ")) && D.Click(TEXT("applyRecord")) && D.Window().Message() == TEXT("Enter a primary key for id."));
	TestTrue(TEXT("A key that exists"), D.Type(TEXT("record:id"), TEXT("relay")) && D.Click(TEXT("applyRecord")) && D.Window().Message().Contains(TEXT("mission already has a row relay")) && D.Click(TEXT("discardRow")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataLeaveTest, "UnrealExtendedSQL.Window.Data.UnsavedInput", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataLeaveTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Reward = [&Project] { return Stored(Project, TEXT("mission"), TEXT("array"), TEXT("reward")); };
	// Everything that would lose the input asks, and Stay keeps it.
	for (const TCHAR* Command : {TEXT("tab:schema"), TEXT("tab:sync"), TEXT("open:region"), TEXT("row:3"), TEXT("new"), TEXT("duplicate"), TEXT("delete"), TEXT("refs"), TEXT("follow:region"), TEXT("sort:title"),
		TEXT("filter"), TEXT("gridColumns"), TEXT("jsonField:rewards"), TEXT("jsonCell:4:rewards"), TEXT("tick:3:optional"), TEXT("tableMenu:mission"), TEXT("editTable:mission"), TEXT("rowSchema"), TEXT("rulesFor:mission"),
		TEXT("visualFor:mission"), TEXT("validate"), TEXT("export"), TEXT("build")})
	{
		D.Write(TEXT("record:reward"), TEXT("777"));
		TestTrue(FString(TEXT("Asks before ")) + Command + TEXT(" ") + D.Error(), D.Click(Command) && D.Has(TEXT("rowKeep")));
		TestTrue(FString(TEXT("Stays after ")) + Command, D.Click(TEXT("dismiss")) && D.Window().Tab == TEXT("data") && D.Window().Table == TEXT("mission") && D.Value(TEXT("record:id")) == TEXT("array") && D.Value(TEXT("record:reward")) == TEXT("777"));
	}
	TestEqual(TEXT("Nothing was written"), Reward(), FString(TEXT("110")));
	TestTrue(TEXT("Search asks too"), D.Write(TEXT("#gridFind"), TEXT("b")) && D.Has(TEXT("rowKeep")) && D.Click(TEXT("dismiss")) && D.Value(TEXT("#gridFind")).IsEmpty());

	TestTrue(TEXT("Discard and go on. ") + D.Error(), D.Click(TEXT("row:3")) && D.Click(TEXT("rowDiscard")) && D.Value(TEXT("record:id")) == TEXT("cavern") && Reward() == TEXT("110"));
	TestTrue(TEXT("Apply and go on. ") + D.Error(), D.Click(TEXT("row:0")) && D.Write(TEXT("record:reward"), TEXT("111")) && D.Click(TEXT("open:pilot")) && D.Click(TEXT("rowKeep")) && D.Window().Table == TEXT("pilot") && Reward() == TEXT("111"));
	TestTrue(TEXT("A wrong value keeps the question open. ") + D.Error(), D.Click(TEXT("open:mission")) && D.Write(TEXT("record:reward"), TEXT("-")) && D.Click(TEXT("tab:schema")) && D.Click(TEXT("rowKeep")) &&
		D.Has(TEXT("rowKeep")) && D.Window().Message().Contains(TEXT("INTEGER")) && D.Window().Tab == TEXT("data"));
	TestTrue(TEXT("Then discard"), D.Click(TEXT("rowDiscard")) && D.Window().Tab == TEXT("schema") && D.Click(TEXT("tab:data")) && D.Value(TEXT("record:reward")) == TEXT("111"));
	TestTrue(TEXT("Save applies the form. ") + D.Error(), D.Write(TEXT("record:reward"), TEXT("112")) && D.Key(TEXT("Ctrl+S")) && Reward() == TEXT("112") && !D.Window().HasModal());
	TestTrue(TEXT("The row moved, but the clicked one opens. ") + D.Error(), D.Write(TEXT("record:id"), TEXT("zebra")) && D.Click(TEXT("row:1")) && D.Click(TEXT("rowKeep")) && D.Value(TEXT("record:id")) == TEXT("ascent") && Stored(Project, TEXT("mission"), TEXT("zebra"), TEXT("reward")) == TEXT("112"));
	TestTrue(TEXT("The input lives through a new size"), D.Write(TEXT("record:reward"), TEXT("9")));
	D.Resize(FIntPoint(1280, 800));
	D.Resize(FIntPoint(900, 700));
	TestTrue(TEXT("Still there"), D.Value(TEXT("record:reward")) == TEXT("9") && !D.IsDisabled(TEXT("applyRecord")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataStaleTest, "UnrealExtendedSQL.Window.Data.ChangedMeanwhile", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataStaleTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	D.Click(TEXT("row:2"));
	D.Write(TEXT("record:reward"), TEXT("130"));
	// Another program publishes a new title for the same row.
	const FString Rows = Project.Read(TEXT("rows/mission.rows.sql"));
	TestTrue(TEXT("Change the file"), Rows.Contains(TEXT("'Light the beacon'")) && Project.Write(TEXT("rows/mission.rows.sql"), Rows.Replace(TEXT("'Light the beacon'"), TEXT("'Light the tower'"))));
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	TestTrue(TEXT("Another editor writes the row in the draft. ") + Error, Project.Bench().Run(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), D.Window().Key},
		{TEXT("values"), Json({{TEXT("time_limit_sec"), Cell(TEXT("integer"), TEXT("99"))}})}}), Reply, Error));
	TestTrue(TEXT("The old form cannot write over it. ") + D.Error(), D.Click(TEXT("applyRecord")) && D.Has(TEXT("rowReload")) && D.Words(TEXT("modal")).Contains(TEXT("changed since the row was loaded")));
	TestEqual(TEXT("Nothing written"), Stored(Project, TEXT("mission"), TEXT("beacon"), TEXT("reward")), FString(TEXT("120")));
	TestTrue(TEXT("Load the new values. ") + D.Error(), D.Click(TEXT("rowReload")) && D.Value(TEXT("record:time_limit_sec")) == TEXT("99") && D.Value(TEXT("record:reward")) == TEXT("130") && !D.IsDisabled(TEXT("applyRecord")));
	TestTrue(TEXT("Now it applies. ") + D.Window().Message(), D.Click(TEXT("applyRecord")) && Stored(Project, TEXT("mission"), TEXT("beacon"), TEXT("reward")) == TEXT("130") && Stored(Project, TEXT("mission"), TEXT("beacon"), TEXT("time_limit_sec")) == TEXT("99"));

	// The row disappears.
	D.Write(TEXT("record:reward"), TEXT("131"));
	TestTrue(TEXT("Rename it elsewhere"), Project.Bench().Run(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), D.Window().Key}, {TEXT("values"), Json({{TEXT("id"), Cell(TEXT("text"), TEXT("tower"))}})}}), Reply, Error));
	TestTrue(TEXT("It says so"), D.Click(TEXT("applyRecord")) && D.Window().Message().Contains(TEXT("no longer has the row beacon")));
	TestTrue(TEXT("Go on with another row. ") + D.Error(), D.Click(TEXT("discardRow")) && D.Click(TEXT("open:mission")) && D.Has(TEXT("record:id")) && Stored(Project, TEXT("mission"), TEXT("tower"), TEXT("reward")) == TEXT("130"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataRowsTest, "UnrealExtendedSQL.Window.Data.NewAndDelete", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataRowsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Total = [&D] { return D.Window().Project.Table(D.Window().Table)->Rows; };
	TestTrue(TEXT("Defaults are filled in. ") + D.Error(), D.Click(TEXT("new")) && D.Value(TEXT("entry:reward")) == TEXT("0") && D.Value(TEXT("entry:difficulty")) == TEXT("Standard") && D.Value(TEXT("entry:region")) == TEXT("dusk") && D.Value(TEXT("entry:objectives")) == TEXT("[]"));
	TestTrue(TEXT("A key is needed"), D.Click(TEXT("addRecord")) && D.Window().Message() == TEXT("Enter a primary key for id.") && D.Has(TEXT("entry:id")));
	TestTrue(TEXT("Bad JSON"), D.Type(TEXT("entry:id"), TEXT("meteor")) && D.Type(TEXT("entry:title"), TEXT("Catch a meteor")) && D.Type(TEXT("entry:objectives"), TEXT("[1,")) && D.Click(TEXT("addRecord")) && !D.Window().Message().IsEmpty() && D.Value(TEXT("entry:title")) == TEXT("Catch a meteor"));
	TestTrue(TEXT("Added. ") + D.Error() + D.Window().Message(), D.Type(TEXT("entry:objectives"), TEXT("[1]")) && D.Click(TEXT("addRecord")) && !D.Window().HasModal() && Total() == 17 && D.Value(TEXT("record:id")) == TEXT("meteor"));
	TestTrue(TEXT("It stands at its place"), Line(D, 7).Contains(TEXT("Catch a meteor")) && Line(D, 7).Contains(TEXT("●")));

	// A copy gets a key and a unique title of its own.
	TestTrue(TEXT("Copy. ") + D.Error(), D.Click(TEXT("duplicate")) && D.Value(TEXT("entry:id")) == TEXT("meteor_copy") && D.Value(TEXT("entry:title")) == TEXT("Catch a meteor_copy") && D.Click(TEXT("addRecord")) && Total() == 18);
	TestTrue(TEXT("A second copy. ") + D.Error(), D.Type(TEXT("#gridFind"), TEXT("meteor")) && D.Click(TEXT("row:0")) && D.Click(TEXT("duplicate")) && D.Value(TEXT("entry:id")) == TEXT("meteor_copy_2") && D.Click(TEXT("addRecord")) && Total() == 19);
	TestTrue(TEXT("The new row is shown, whatever the filter was"), D.Value(TEXT("#gridFind")).IsEmpty() && D.Value(TEXT("record:id")) == TEXT("meteor_copy_2"));

	// Delete
	TestTrue(TEXT("Delete. ") + D.Error(), D.Click(TEXT("delete")) && D.Click(TEXT("removeRecord")) && Total() == 18 && D.Value(TEXT("record:id")) == TEXT("outpost"));
	TestTrue(TEXT("A used row stays. ") + D.Error(), D.Click(TEXT("open:pilot")) && D.Click(TEXT("delete")) && !D.Has(TEXT("removeRecord")) && D.Words(TEXT("modal")).Contains(TEXT("This would violate 3 foreign key references")));
	TestTrue(TEXT("Who uses it. ") + D.Error(), D.Click(TEXT("refs")) && D.Has(TEXT("goRow:progress:0")) && D.Label(TEXT("goRow:progress:1")).Contains(TEXT("progress.pilot_id · ada / relay")));
	TestTrue(TEXT("Go there. ") + D.Error(), D.Click(TEXT("goRow:progress:1")) && D.Window().Table == TEXT("progress") && D.Value(TEXT("record:mission_id")) == TEXT("relay") && D.Value(TEXT("record:pilot_id")) == TEXT("ada"));
	TestTrue(TEXT("Follow a link into the other database. ") + D.Error(), D.Click(TEXT("follow:mission_id")) && D.Window().Table == TEXT("mission") && D.Value(TEXT("record:id")) == TEXT("relay"));

	// Every row of a table
	D.Click(TEXT("open:audit_log"));
	while (Total() > 0 && D.Click(TEXT("delete")) && D.Click(TEXT("removeRecord"))) {}
	TestTrue(TEXT("An empty table. ") + D.Error(), Total() == 0 && D.Words(TEXT("work")).Contains(TEXT("This table is empty.")) && D.Words(TEXT("details")).Contains(TEXT("No rows to inspect.")) && D.IsDisabled(TEXT("duplicate")));
	TestTrue(TEXT("Its first row"), D.Click(TEXT("new")) && D.Has(TEXT("addRecord")) && D.Click(TEXT("dismiss")) && D.Click(TEXT("undo")) && Total() == 1);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataChainTest, "UnrealExtendedSQL.Window.Data.EditChain", ESQL::Window::DataTests::DataFlags)

/** The steps of Tests/EditorParity/steps/data.json up to the published files. */
bool FESQLWindowDataChainTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const FString Before = Project.Read(TEXT("rows/mission.rows.sql"));
	bool bDone = D.Click(TEXT("row:2")) && D.Type(TEXT("record:title"), TEXT("Light the \"old\" beacon's fire")) && D.Type(TEXT("record:reward"), TEXT("125")) && D.Pick(TEXT("record:difficulty"), TEXT("Hard")) && D.Click(TEXT("applyRecord"));
	TestTrue(TEXT("Three fields. ") + D.Error(), bDone);
	bDone = D.Type(TEXT("record:id"), TEXT("lighthouse")) && D.Click(TEXT("applyRecord"));
	TestTrue(TEXT("A new key takes its references along. ") + D.Error(), bDone && Stored(Project, TEXT("mission"), TEXT("beacon"), TEXT("id")) == TEXT("(none)") && D.Click(TEXT("open:progress")) && D.Value(TEXT("record:mission_id")) == TEXT("lighthouse"));
	TestTrue(TEXT("Add. ") + D.Error(), D.Click(TEXT("open:mission")) && D.Click(TEXT("new")) && D.Type(TEXT("entry:id"), TEXT("meteor")) && D.Type(TEXT("entry:title"), TEXT("Catch a meteor")) && D.Click(TEXT("addRecord")));
	TestTrue(TEXT("Copy. ") + D.Error(), D.Click(TEXT("duplicate")) && D.Click(TEXT("addRecord")));
	TestTrue(TEXT("Delete. ") + D.Error(), D.Click(TEXT("delete")) && D.Click(TEXT("removeRecord")));
	TestTrue(TEXT("Back twice, forward once. ") + D.Error(), D.Click(TEXT("undo")) && D.Click(TEXT("undo")) && D.Click(TEXT("redo")) && D.Window().Project.Table(TEXT("mission"))->Rows == 18);
	TestEqual(TEXT("The files wait for the publication"), Project.Read(TEXT("rows/mission.rows.sql")), Before);
	TestTrue(TEXT("Publish. ") + D.Error(), D.Click(TEXT("tab:sync")) && D.Click(TEXT("sync")) && D.Click(TEXT("syncOk")));
	const FString After = Project.Read(TEXT("rows/mission.rows.sql")), Progress = Project.Read(TEXT("seeds/progress.rows.sql"));
	TestTrue(TEXT("The row under its new key"), After.Contains(TEXT("VALUES ('lighthouse','Light the \"old\" beacon''s fire','dusk',125,'Hard',1,")) && !After.Contains(TEXT("('beacon'")));
	TestTrue(TEXT("The new rows"), After.Contains(TEXT("('meteor','Catch a meteor','dusk',0,'Standard',0,'[]','[]',180,0,'beacon')")) && After.Contains(TEXT("('meteor_copy','Catch a meteor_copy',")));
	TestTrue(TEXT("The reference in the other database"), Progress.Contains(TEXT("('ada','lighthouse',2,")));
	TestTrue(TEXT("The window sees the publication. ") + D.Window().Message(), D.Window().Project.Changes == 0 && D.IsDisabled(TEXT("undo")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataPasteTest, "UnrealExtendedSQL.Window.Data.PasteBlock", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataPasteTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto Now = [&Project](const TCHAR* Key, const TCHAR* Column) { return Stored(Project, TEXT("mission"), Key, Column); };
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("row:1")) && D.Click(TEXT("tableMenu:mission")) && D.Click(TEXT("pasteBlock:mission")) && D.IsDisabled(TEXT("pasteApply")) && D.Words(TEXT("modal")).Contains(TEXT("ascent")));
	TestTrue(TEXT("An empty block"), D.Click(TEXT("pasteReview")) && D.Window().Message().Contains(TEXT("Paste cells first")));
	TestTrue(TEXT("Review. ") + D.Error() + D.Window().Message(), D.Pick(TEXT("bind:pasteColumn"), TEXT("reward")) && D.Type(TEXT("#pasteText"), TEXT("321\tHard\n121\tEasy\n211\tHard\n")) && D.Click(TEXT("pasteReview")) && !D.IsDisabled(TEXT("pasteApply")));
	const FString Shown = D.Words(TEXT("modal"));
	TestTrue(TEXT("What changes: ") + Shown, Shown.Contains(TEXT("5 cells change")) && Shown.Contains(TEXT("beacon")) && Shown.Contains(TEXT("121")) && Shown.Contains(TEXT("Elite")));
	TestTrue(TEXT("A review writes nothing"), Now(TEXT("ascent"), TEXT("reward")) == TEXT("320"));
	TestTrue(TEXT("Other text needs another review"), D.Write(TEXT("#pasteText"), TEXT("1")) && D.IsDisabled(TEXT("pasteApply")));
	TestTrue(TEXT("Apply. ") + D.Error(), D.Type(TEXT("#pasteText"), TEXT("321\tHard\n121\tEasy\n211\tHard\n")) && D.Click(TEXT("pasteReview")) && D.Click(TEXT("pasteApply")) && D.Window().Message().Contains(TEXT("Pasted 5 cells")));
	TestTrue(TEXT("The rows below the first one"), Now(TEXT("ascent"), TEXT("reward")) == TEXT("321") && Now(TEXT("ascent"), TEXT("difficulty")) == TEXT("Hard") && Now(TEXT("beacon"), TEXT("difficulty")) == TEXT("Easy") && Now(TEXT("cavern"), TEXT("reward")) == TEXT("211"));
	TestTrue(TEXT("One undo step"), D.Click(TEXT("undo")) && Now(TEXT("ascent"), TEXT("reward")) == TEXT("320") && Now(TEXT("cavern"), TEXT("reward")) == TEXT("210"));

	// Ctrl+V reviews the clipboard at once. The block follows the shown order.
	D.Window().Outside.Copy(TEXT("9\r\n8\r\n"));
	TestTrue(TEXT("Every driver has a clipboard of its own"), FDriver::Quiet(Project.Bench()).Outside.Clipboard().IsEmpty());
	TestTrue(TEXT("In the sorted grid. ") + D.Error(), D.Click(TEXT("sort:reward")) && D.Click(TEXT("sort:reward")) && D.Click(TEXT("row:0")) && D.Key(TEXT("Ctrl+V")) && D.Has(TEXT("pasteApply")));
	TestTrue(TEXT("Into reward. ") + D.Window().Message(), D.Pick(TEXT("bind:pasteColumn"), TEXT("reward")) && D.Click(TEXT("pasteReview")) && D.Click(TEXT("pasteApply")) && Now(TEXT("summit"), TEXT("reward")) == TEXT("9") && Now(TEXT("rift"), TEXT("reward")) == TEXT("8"));
	const TPair<const TCHAR*, const TCHAR*> Wrong[] = {{TEXT("x"), TEXT("Enter a valid INTEGER for reward")}, {TEXT("\\N"), TEXT("reward requires a value")}, {TEXT("1\t2\t3\t4\t5\t6\t7\t8\t9"), TEXT("rectangle")}, {TEXT("1\n2\t3"), TEXT("rectangle")}, {TEXT("-4"), TEXT("reward must be at least 0")}};
	D.Click(TEXT("tableMenu:mission"));
	D.Click(TEXT("pasteBlock:mission"));
	D.Pick(TEXT("bind:pasteColumn"), TEXT("reward"));
	TestTrue(TEXT("The driver keeps the real clipboard out of a text field"), D.Type(TEXT("#pasteText"), TEXT("1")) && !D.Key(TEXT("Ctrl+V")) && D.Value(TEXT("#pasteText")) == TEXT("1"));
	for (const auto& Case : Wrong)
		TestTrue(FString(TEXT("Refused ")) + Case.Key + TEXT(": ") + D.Window().Message(), D.Type(TEXT("#pasteText"), Case.Key) && D.Click(TEXT("pasteReview")) && D.Window().Message().Contains(Case.Value) && D.IsDisabled(TEXT("pasteApply")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataKindsTest, "UnrealExtendedSQL.Window.Data.ColumnKinds", ESQL::Window::DataTests::DataFlags)

/** The editors for Unreal's own kinds, for NULL, for any type and for a long list. */
bool FESQLWindowDataKindsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FString Name = TEXT("ESQLGear") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	auto* Asset = NewObject<UESQLReferenceFixture>(CreatePackage(*(TEXT("/Game/") + Name)), *Name, RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Asset);
	ON_SCOPE_EXIT { FAssetRegistryModule::AssetDeleted(Asset); Asset->ClearFlags(RF_Public | RF_Standalone); Asset->MarkAsGarbage(); };
	const FProjectCopy Project;
	if (!TestTrue(TEXT("Write the table"), AddGear(Project, Asset->GetPathName()))) return false;
	FDriver D(Project);
	const auto Now = [&Project](const TCHAR* Column) { return Stored(Project, TEXT("gear"), TEXT("1"), Column); };
	if (!TestTrue(TEXT("Open. ") + D.Error() + D.Window().Message(), D.Click(TEXT("open:gear")) && D.Value(TEXT("record:name")) == TEXT("Lamp"))) return false;
	TestTrue(TEXT("Each with Unreal's picker"), D.Has(TEXT("pick:picture")) && D.Has(TEXT("pick:class")) && D.Has(TEXT("pick:channel")) && D.Has(TEXT("pick:kind")) && D.Words(TEXT("details")).Contains(TEXT("Translated in Gear")));
	TestFalse(TEXT("The asset is there"), D.Words(TEXT("details")).Contains(TEXT("Missing or incompatible")));
	TestTrue(TEXT("Choose a name of an enum. ") + D.Error(), D.Click(TEXT("pick:channel")) && D.Type(TEXT("#pickFind"), TEXT("WorldStatic")) && D.Click(TEXT("picked:0")) && D.Value(TEXT("record:channel")) == TEXT("ECC_WorldStatic") && !D.IsDisabled(TEXT("applyRecord")));
	TestTrue(TEXT("A tag"), D.Click(TEXT("pick:kind")) && D.Has(TEXT("picked:0")) && D.Click(TEXT("pickBack")) && D.Value(TEXT("record:channel")) == TEXT("ECC_WorldStatic"));
	TestTrue(TEXT("NULL. ") + D.Error(), D.Click(TEXT("null:weight")) && D.IsDisabled(TEXT("record:weight")) && D.Click(TEXT("applyRecord")) && Now(TEXT("weight")) == TEXT("NULL") && Now(TEXT("channel")) == TEXT("ECC_WorldStatic"));
	TestTrue(TEXT("And a value again. ") + D.Error(), D.Click(TEXT("null:weight")) && D.Focused() == TEXT("record:weight") && D.Type(TEXT("record:weight"), TEXT("2")) && D.Click(TEXT("applyRecord")) && Now(TEXT("weight")) == TEXT("2.0"));
	TestTrue(TEXT("A wrong REAL"), D.Type(TEXT("record:weight"), TEXT("1e")) && D.Click(TEXT("applyRecord")) && D.Window().Message() == TEXT("Enter a valid REAL for weight.") && D.Click(TEXT("discardRow")));
	TestTrue(TEXT("Bytes"), D.Value(TEXT("record:data")) == TEXT("00ff") && D.Type(TEXT("record:data"), TEXT("0AF")) && D.Click(TEXT("applyRecord")) && D.Window().Message() == TEXT("Use pairs of hex digits for data.") && D.Type(TEXT("record:data"), TEXT("0AFF")) && D.Click(TEXT("applyRecord")) && Now(TEXT("data")) == TEXT("0aff"));
	TestTrue(TEXT("Any type. ") + D.Error(), D.Value(TEXT("kind:any_value")) == TEXT("integer") && D.Pick(TEXT("kind:any_value"), TEXT("TEXT")) && D.Type(TEXT("record:any_value"), TEXT("five")) && D.Click(TEXT("applyRecord")) && Now(TEXT("any_value")) == TEXT("five"));
	TestTrue(TEXT("A text of two lines keeps them. ") + D.Error(), D.Value(TEXT("record:note")) == TEXT("First\nSecond") && D.Type(TEXT("record:note"), TEXT("One\nTwo\nThree")) && D.Click(TEXT("applyRecord")) && Now(TEXT("note")) == TEXT("One\nTwo\nThree"));
	TestTrue(TEXT("An empty reference takes the first row when NULL goes. ") + D.Error(), D.Click(TEXT("null:mission")) && D.Value(TEXT("record:mission")) == TEXT("array") && D.Click(TEXT("applyRecord")) && Now(TEXT("mission")) == TEXT("array"));
	TestTrue(TEXT("A path that is no asset"), D.Type(TEXT("record:picture"), TEXT("/Game/Nothing.Nothing")) && D.Click(TEXT("applyRecord")) && D.Words(TEXT("details")).Contains(TEXT("Missing or incompatible")));
	TestTrue(TEXT("A new row counts on. The table computes the note. ") + D.Error() + D.Window().Message(), D.Click(TEXT("new")) && D.Value(TEXT("entry:id")) == TEXT("2") && D.Value(TEXT("null:name")) == TEXT("true") && D.Click(TEXT("addRecord")) && Stored(Project, TEXT("gear"), TEXT("2"), TEXT("note")) == TEXT("X"));
	TestTrue(TEXT("A copy gets a serial number of its own. ") + D.Error(), D.Click(TEXT("row:0")) && D.Click(TEXT("duplicate")) && D.Value(TEXT("entry:id")) == TEXT("3") && D.Value(TEXT("entry:serial")) == TEXT("8") && D.Click(TEXT("dismiss")));
	return !HasAnyErrors();
}

namespace ESQL::Window::DataTests
{
namespace
{
	/** "120 cr" in the field, "CR:120" in a sheet. */
	class FCreditsField final : public IESQLEditorExtension
	{
	public:
		virtual FString Format(const FJsonObject& Cell) const override { return Str(Cell, TEXT("value")) + TEXT(" cr"); }
		virtual bool Parse(const FString& Text, FJsonObject& Out, FString& Error) const override { return Read(Text.EndsWith(TEXT(" cr")) ? Text.LeftChop(3) : FString(), Out, Error); }
		virtual bool Import(const FString& Text, FJsonObject& Out, FString& Error) const override { return Read(Text.StartsWith(TEXT("CR:")) ? Text.RightChop(3) : FString(), Out, Error); }
		virtual FString Inspect(const FJsonObject& Cell) const override { return TEXT("Buys ") + LexToString(FCString::Atoi(*Str(Cell, TEXT("value"))) / 100) + TEXT(" lamps"); }
		virtual bool Validate(const FJsonObject& Cell, FString& Error) const override
		{
			Error = TEXT("At most 1000 cr.");
			return Str(Cell, TEXT("type")) == TEXT("integer") && FCString::Atoi(*Str(Cell, TEXT("value"))) <= 1000;
		}

	private:
		static bool Read(const FString& Number, FJsonObject& Out, FString& Error)
		{
			Error = TEXT("Write an amount such as 120 cr.");
			Out.SetStringField(TEXT("type"), TEXT("integer"));
			Out.SetStringField(TEXT("value"), Number);
			return !Number.IsEmpty() && Number.IsNumeric();
		}
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataExtensionTest, "UnrealExtendedSQL.Window.Data.ProjectExtension", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataExtensionTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	const FString Columns = Project.Read(TEXT("columns/mission.json")), Plain = TEXT("\"label\":\"Reward\"}");
	TestTrue(TEXT("Declare the field"), Columns.Contains(Plain) && Project.Write(TEXT("columns/mission.json"), Columns.Replace(*Plain, TEXT("\"id\":\"window_credits\",\"label\":\"Reward\",\"type\":\"extension\",\"version\":1}"))));
	FString Error;
	auto Token = FESQLExtensions::Register(TEXT("expedition"), TEXT("window_credits"), 1, MakeShared<FCreditsField>(), Error);
	ON_SCOPE_EXIT { FESQLExtensions::Unregister(Token); };
	const auto Now = [&Project] { return Stored(Project, TEXT("mission"), TEXT("array"), TEXT("reward")); };
	FDriver D(Project);
	if (!TestTrue(TEXT("The project's own text and note. ") + D.Error() + D.Window().Message(), D.Value(TEXT("record:reward")) == TEXT("110 cr") && D.Words(TEXT("details")).Contains(TEXT("Buys 1 lamps")) && D.IsDisabled(TEXT("applyRecord")))) return false;
	TestTrue(TEXT("Apply. ") + D.Error() + D.Window().Message(), D.Type(TEXT("record:reward"), TEXT("250 cr")) && D.Click(TEXT("applyRecord")) && Now() == TEXT("250") && D.Words(TEXT("details")).Contains(TEXT("Buys 2 lamps")));
	TestTrue(TEXT("Wrong text"), D.Type(TEXT("record:reward"), TEXT("250")) && D.Click(TEXT("applyRecord")) && D.Window().Message().Contains(TEXT("such as 120 cr")) && Now() == TEXT("250"));
	TestTrue(TEXT("Against the project's rule"), D.Type(TEXT("record:reward"), TEXT("2000 cr")) && D.Click(TEXT("applyRecord")) && D.Window().Message().Contains(TEXT("At most 1000 cr")));
	TestTrue(TEXT("Import the text of a sheet. ") + D.Error(), D.Type(TEXT("record:reward"), TEXT("CR:175")) && D.Click(TEXT("import:reward")) && D.Value(TEXT("record:reward")) == TEXT("175 cr") && D.Click(TEXT("applyRecord")) && Now() == TEXT("175"));
	TestTrue(TEXT("In a new row. ") + D.Error() + D.Window().Message(), D.Click(TEXT("new")) && D.Type(TEXT("entry:id"), TEXT("lamp")) && D.Type(TEXT("entry:title"), TEXT("A lamp")) && D.Type(TEXT("entry:reward"), TEXT("5 cr")) && D.Click(TEXT("addRecord")) && Stored(Project, TEXT("mission"), TEXT("lamp"), TEXT("reward")) == TEXT("5"));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataLockedTest, "UnrealExtendedSQL.Window.Data.ReadOnlyTables", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataLockedTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	const FString Rows = Project.Read(TEXT("seeds/crew_state.rows.sql"));
	IFileManager::Get().Delete(*(Project.Source / TEXT("seeds/crew_state.rows.sql")));
	TestTrue(TEXT("A script fills the table"), Project.Write(TEXT("seeds/world.sql"), Rows));
	FDriver D(Project);
	TestTrue(TEXT("The reason is told. ") + D.Error(), D.Click(TEXT("open:crew_state")) && D.IsDisabled(TEXT("new")) && D.IsDisabled(TEXT("delete")) && D.IsDisabled(TEXT("duplicate")) && D.Words(TEXT("details")).Contains(TEXT("Created by seeds/world.sql")));
	TestTrue(TEXT("The fields are shown but locked"), D.IsDisabled(TEXT("record:crew_id")) && D.IsDisabled(TEXT("applyRecord")) && !D.Value(TEXT("record:crew_id")).IsEmpty());
	TestTrue(TEXT("No way around it"), D.Click(TEXT("row:0")) && D.Key(TEXT("Delete")) && !D.Has(TEXT("removeRecord")) && D.Key(TEXT("Ctrl+V")) && D.Window().Message().Contains(TEXT("Created by seeds/world.sql")) && D.Key(TEXT("Ctrl+D")) && !D.Has(TEXT("addRecord")));
	TestTrue(TEXT("The menu says it too. ") + D.Error(), D.Click(TEXT("tableMenu:crew_state")) && D.IsDisabled(TEXT("pasteBlock:crew_state")) && D.IsDisabled(TEXT("importData:crew_state")) && !D.IsDisabled(TEXT("export:crew_state")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDataManyTest, "UnrealExtendedSQL.Window.Data.HundredThousandRows", ESQL::Window::DataTests::DataFlags)

bool FESQLWindowDataManyTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::DataTests;
	const FProjectCopy Project;
	constexpr int32 Count = 100000;
	FString Rows;
	Rows.Reserve(Count * 90);
	for (int32 I = 0; I < Count; ++I) Rows += FString::Printf(TEXT("INSERT INTO \"part\" (\"id\",\"name\",\"mission\") VALUES (%d,'Part %d','array');\n"), I, I * 7919 % Count);
	TestTrue(TEXT("Write"), Project.Write(TEXT("profile.json"), Project.Read(TEXT("profile.json")).Replace(TEXT("\"mission\","), TEXT("\"mission\",\n        \"part\","))) &&
		Project.Write(TEXT("schema/part.sql"), TEXT("CREATE TABLE part(id INTEGER PRIMARY KEY, name TEXT NOT NULL, mission TEXT REFERENCES mission(id)) STRICT;\n")) &&
		Project.Write(TEXT("rows/part.rows.sql"), Rows));
	FDriver D(Project);
	const auto Timed = [this](const TCHAR* What, double Limit, TFunctionRef<bool()> Do)
	{
		const double Start = FPlatformTime::Seconds();
		const bool bDone = Do();
		const double Took = FPlatformTime::Seconds() - Start;
		AddInfo(FString::Printf(TEXT("%s: %.0f ms"), What, Took * 1000));
		TestTrue(FString::Printf(TEXT("%s, below %.0f s"), What, Limit), bDone && Took < Limit);
	};
	Timed(TEXT("Open"), 30, [&] { return D.Click(TEXT("open:part")) && D.Words(TEXT("work.foot")).Contains(TEXT("100000 of 100000 rows")); });
	TestEqual(TEXT("Only what is visible exists"), D.Window().Ids(TEXT("row:")).Num() < 60, true);
	Timed(TEXT("Last row"), 30, [&] { return D.Key(TEXT("End")) || true; });
	D.Click(TEXT("row:3"));
	Timed(TEXT("End key"), 30, [&] { return D.Key(TEXT("End")) && D.Value(TEXT("record:id")) == TEXT("99999"); });
	D.Settle();
	TestTrue(TEXT("The rows around it are loaded: ") + Line(D, 99995), Line(D, 99995).Contains(TEXT("Part")));
	Timed(TEXT("Search"), 30, [&] { return D.Type(TEXT("#gridFind"), TEXT("Part 4242")) && D.Words(TEXT("work.foot")).Contains(TEXT("11 of 100000 rows")); });
	Timed(TEXT("Clear and sort"), 60, [&] { return D.Click(TEXT("clearFilters")) && D.Click(TEXT("sort:name")) && Line(D, 0).Contains(TEXT("Part 0")); });
	TestTrue(TEXT("A click while the search runs"), D.Click(TEXT("row:5")) && D.Window().Key.Num() == 1);
	const FString Clicked = D.Value(TEXT("record:id"));
	D.Window().OnInput(TEXT("#gridFind"), TEXT("Part"));
	TestTrue(TEXT("It waits for the user to stop"), D.Window().IsWaiting());
	D.Settle();
	TestTrue(TEXT("The clicked row is found in the result. ") + D.Error(), D.Value(TEXT("record:id")) == Clicked && D.Words(TEXT("work.foot")).Contains(TEXT("100000 of 100000 rows")));
	D.Wheel(TEXT("#grid"), -400);
	TestTrue(TEXT("Scrolled rows arrive"), !D.Words(TEXT("work")).Contains(TEXT("…")));
	Timed(TEXT("Edit"), 60, [&] { return D.Click(TEXT("row:1")) && D.Type(TEXT("record:name"), TEXT("Part zero")) && D.Click(TEXT("applyRecord")) && D.Window().Project.Changes == 1; });
	return !HasAnyErrors();
}

#endif
