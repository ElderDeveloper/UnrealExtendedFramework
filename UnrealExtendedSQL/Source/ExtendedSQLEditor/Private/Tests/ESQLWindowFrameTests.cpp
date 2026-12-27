// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLWindowFixture.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectIterator.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window::FrameTests
{
namespace
{
	/** The names of the listed controls in one area. */
	TArray<FString> Listed(const FDriver& Driver, const TCHAR* Area)
	{
		TArray<FString> Result;
		for (const auto& Item : Driver.List())
			if (Str(*Item->AsObject(), TEXT("area")) == Area) Result.Add(Str(*Item->AsObject(), TEXT("id")));
		return Result;
	}

	/** Changes one reward in the draft, past the window. */
	bool EditReward(const FProjectCopy& Project, const TCHAR* Reward, FString& Error)
	{
		TSharedPtr<FJsonObject> Reply;
		return Project.Bench().Run(TEXT("overview"), Json({}), Reply, Error) && Project.Bench().Run(TEXT("row_apply"), Json({{TEXT("table"), TEXT("mission")}, {TEXT("op"), TEXT("update")}, {TEXT("key"), FCells{MakeShared<FJsonValueObject>(Cell(TEXT("text"), TEXT("beacon")))}},
			{TEXT("values"), Json({{TEXT("reward"), Cell(TEXT("integer"), Reward)}})}}), Reply, Error);
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowFrameTest, "UnrealExtendedSQL.Window.Frame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowFrameTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy Project;
	FDriver D(Project);
	if (!TestTrue(TEXT("The sample opens. ") + D.Window().Message(), D.Window().IsOpen())) return false;
	const auto Same = [this](const TCHAR* What, const TArray<FString>& Now, const TArray<FString>& Wanted)
	{
		TestEqual(What, FString::Join(Now, TEXT(" ")), FString::Join(Wanted, TEXT(" ")));
	};
	Same(TEXT("Title"), Listed(D, TEXT("title")), {TEXT("menu:File"), TEXT("menu:Edit"), TEXT("menu:View"), TEXT("menu:Tools"), TEXT("menu:Help"), TEXT("")});
	Same(TEXT("Toolbar"), Listed(D, TEXT("toolbar")), {TEXT("workspace"), TEXT("openFile"), TEXT("save"), TEXT("undo"), TEXT("redo"), TEXT("validate"), TEXT("export"), TEXT("tab:sync"), TEXT("build")});
	Same(TEXT("Tabs"), Listed(D, TEXT("tabs")), {TEXT("tab:data"), TEXT("tab:schema"), TEXT("tab:query"), TEXT("tab:bp"), TEXT("tab:net"), TEXT("tab:sync"), TEXT("tab:migration"), TEXT("tab:pie")});
	Same(TEXT("Status"), Listed(D, TEXT("status")), {TEXT("left"), TEXT("right")});
	TestTrue(TEXT("Counts"), D.Label(TEXT("open:mission")) == TEXT("mission 16") && D.Label(TEXT("branch:Tables")) == TEXT("Tables 6"));
	TestTrue(TEXT("Nothing to undo"), D.IsDisabled(TEXT("undo")) && D.IsDisabled(TEXT("redo")));

	// Menus. Every entry of the plan, in its order.
	struct FMenu { const TCHAR* Key; TArray<FString> Value; };
	const FMenu Menus[] = {
		{TEXT("File"), {TEXT("dismiss"), TEXT("newProject"), TEXT("openProject"), TEXT("openFile"), TEXT("newTable"), TEXT("workspace"), TEXT("save"), TEXT("importData"), TEXT("export"), TEXT("discard"), TEXT("recover")}},
		{TEXT("Edit"), {TEXT("dismiss"), TEXT("undo"), TEXT("redo"), TEXT("beaconEdit"), TEXT("tab:sync")}},
		{TEXT("View"), {TEXT("dismiss"), TEXT("left"), TEXT("right"), TEXT("density"), TEXT("tab:pie")}},
		{TEXT("Tools"), {TEXT("dismiss"), TEXT("checkLinks"), TEXT("simulate"), TEXT("profileTable"), TEXT("tablePanel"), TEXT("handoff")}},
		{TEXT("Help"), {TEXT("dismiss"), TEXT("about"), TEXT("toResearch"), TEXT("toResearch:plan"), TEXT("keys")}}};
	for (const auto& Menu : Menus)
	{
		TestTrue(FString(TEXT("Open ")) + Menu.Key, D.Click(FString(TEXT("menu:")) + Menu.Key));
		Same(Menu.Key, Listed(D, TEXT("modal")), Menu.Value);
		if (FString(Menu.Key) == TEXT("Edit")) TestTrue(TEXT("Undo is off in the menu too"), D.IsDisabled(TEXT("undo")));
		D.Key(TEXT("Escape"));
	}
	TestFalse(TEXT("Escape closes a menu"), D.Window().HasModal());

	// Explorer
	TestTrue(TEXT("Search"), D.Write(TEXT("#treeFind"), TEXT("MIS")) && D.Has(TEXT("open:list_missions")) && D.Has(TEXT("open:mission")) && !D.Has(TEXT("open:region")) && !D.Has(TEXT("branch:Migrations")));
	TestEqual(TEXT("The search field keeps the keyboard"), D.Focused(), FString(TEXT("#treeFind")));
	TestTrue(TEXT("Nothing found"), D.Write(TEXT("#treeFind"), TEXT("zzz")) && D.Words(TEXT("explorer")).Contains(TEXT("No matching objects")));
	TestTrue(TEXT("Search again"), D.Write(TEXT("#treeFind"), TEXT("")) && D.Has(TEXT("open:region")));
	TestTrue(TEXT("Fold a group"), D.Click(TEXT("branch:Tables")) && !D.Has(TEXT("open:mission")) && D.Has(TEXT("open:list_missions")));
	TestTrue(TEXT("A search looks into folded groups"), D.Write(TEXT("#treeFind"), TEXT("mission")) && D.Has(TEXT("open:mission")));
	D.Write(TEXT("#treeFind"), TEXT(""));
	TestTrue(TEXT("Unfold it"), !D.Has(TEXT("open:mission")) && D.Click(TEXT("branch:Tables")) && D.Has(TEXT("open:mission")));

	// Where an object opens depends on the tab.
	auto& W = D.Window();
	TestTrue(TEXT("A table opens in Data"), D.Click(TEXT("open:region")) && W.Tab == TEXT("data") && W.Table == TEXT("region"));
	TestTrue(TEXT("Schema takes the open table along"), D.Click(TEXT("tab:schema")) && W.SchemaTable == TEXT("region"));
	TestTrue(TEXT("In Schema it stays there"), D.Click(TEXT("open:pilot")) && W.Tab == TEXT("schema") && W.SchemaTable == TEXT("pilot") && W.Table == TEXT("region"));
	TestTrue(TEXT("In Replication it stays there"), D.Click(TEXT("tab:net")) && D.Click(TEXT("open:progress")) && W.Tab == TEXT("net") && W.PolicyTable == TEXT("progress"));
	TestTrue(TEXT("A query opens in Queries"), D.Click(TEXT("open:pilot_scores")) && W.Tab == TEXT("query") && W.Query == TEXT("pilot_scores"));
	TestTrue(TEXT("A migration opens in Migrations"), D.Click(TEXT("open:0008_schema_update")) && W.Tab == TEXT("migration"));
	TestTrue(TEXT("A view opens in Data"), D.Click(TEXT("open:mission_board")) && W.Tab == TEXT("data") && W.Table == TEXT("mission_board"));

	TestTrue(TEXT("Table menu"), D.Click(TEXT("tableMenu:mission")));
	Same(TEXT("Table actions"), Listed(D, TEXT("modal")), {TEXT("dismiss"), TEXT("browse:mission"), TEXT("editTable:mission"), TEXT("newColumn:mission"), TEXT("duplicateTable:mission"), TEXT("schemaFor:mission"),
		TEXT("visualFor:mission"), TEXT("rulesFor:mission"), TEXT("pasteBlock:mission"), TEXT("importData:mission"), TEXT("export:mission"), TEXT("tableDDL:mission"), TEXT("dropTable:mission")});
	TestTrue(TEXT("Browse"), D.Click(TEXT("browse:mission")) && W.Table == TEXT("mission") && !W.HasModal());
	TestTrue(TEXT("A right click opens the same menu"), D.RightClick(TEXT("open:region")) && D.Has(TEXT("browse:region")) && D.Key(TEXT("Escape")));

	// Side panels
	TestTrue(TEXT("Hide the explorer"), D.Click(TEXT("left")) && !D.Has(TEXT("#treeFind")));
	TestTrue(TEXT("Hide the details"), D.Click(TEXT("right")) && Listed(D, TEXT("details")).IsEmpty());
	TestTrue(TEXT("Show both"), D.Click(TEXT("left")) && D.Click(TEXT("right")) && D.Has(TEXT("#treeFind")) && !Listed(D, TEXT("details")).IsEmpty());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowSizesTest, "UnrealExtendedSQL.Window.Sizes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowSizesTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy Project;
	FDriver D(Project, FIntPoint(1280, 800));
	const auto Outside = [&D](int32 Width)
	{
		FString Bad;
		Walk(D.Root(), [&](const TSharedRef<SWidget>& Widget)
		{
			if (!Widget->GetVisibility().IsVisible()) return false;
			const auto Control = Widget->GetMetaData<FControl>();
			if (!Control) return true;
			const FGeometry& Place = Widget->GetPaintSpaceGeometry();
			if (Place.GetAbsolutePosition().X + Place.GetAbsoluteSize().X > Width + 1) Bad += Control->Id + TEXT(" ");
			return Control->Kind != TEXT("grid"); // The table fits, its rows scroll sideways in it.
		});
		return Bad;
	};
	for (const int32 Width : {1280, 1000, 900, 700})
	{
		D.Resize(FIntPoint(Width, 800));
		TestEqual(FString::Printf(TEXT("Everything fits into %d"), Width), Outside(Width), FString());
	}
	D.Resize(FIntPoint(900, 800));
	TestFalse(TEXT("A narrow window has no explorer"), D.Has(TEXT("#treeFind")));
	TestTrue(TEXT("Its button opens one over the page"), D.Click(TEXT("left")) && D.Has(TEXT("#treeFind")));
	TestTrue(TEXT("Opening a table closes it"), D.Click(TEXT("open:region")) && D.Window().Table == TEXT("region") && !D.Has(TEXT("#treeFind")));
	TestTrue(TEXT("So does Escape"), D.Click(TEXT("left")) && D.Key(TEXT("Escape")) && !D.Has(TEXT("#treeFind")));
	D.Resize(FIntPoint(700, 800));
	TestTrue(TEXT("The other menus are hidden in a small window"), D.Has(TEXT("menu:File")) && !D.Has(TEXT("menu:Help")));

	// A text being typed survives a new size.
	D.Resize(FIntPoint(1600, 960));
	TestTrue(TEXT("Type"), D.Write(TEXT("#treeFind"), TEXT("reg")));
	D.Resize(FIntPoint(1280, 800));
	TestTrue(TEXT("The search is still there"), D.Value(TEXT("#treeFind")) == TEXT("reg") && !D.Has(TEXT("open:pilot")) && D.Focused() == TEXT("#treeFind"));

	// The gaps beside the panels change their width, and the width stays.
	D.Resize(FIntPoint(1600, 960));
	const auto WidthOf = [&D](const TCHAR* Id) { return D.Find(Id)->Widget.Pin()->GetPaintSpaceGeometry().GetLocalSize().X; };
	const float Before = WidthOf(TEXT("#treeFind"));
	TestTrue(TEXT("Drag the gap. ") + D.Error(), D.Drag(TEXT("grip:left"), FVector2f(80, 0)) && FMath::IsNearlyEqual(WidthOf(TEXT("#treeFind")), Before + 80, 2));
	D.Window().Redraw();
	D.Settle();
	TestTrue(TEXT("A redraw keeps the width"), FMath::IsNearlyEqual(WidthOf(TEXT("#treeFind")), Before + 80, 2));
	TestTrue(TEXT("A drag past the edge ends at the smallest width. ") + D.Error(), D.Drag(TEXT("grip:left"), FVector2f(-900, 0)) &&
		FMath::IsNearlyEqual(Before - WidthOf(TEXT("#treeFind")), Style::Metrics().Left - 140, 2));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowMemoryTest, "UnrealExtendedSQL.Window.Memory", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowMemoryTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	// The settings belong to whoever runs the test.
	FString Old;
	const bool bHad = GConfig->GetString(TEXT("ExtendedSQL.Window"), TEXT("Memory"), Old, GEditorPerProjectIni);
	ON_SCOPE_EXIT
	{
		if (bHad) GConfig->SetString(TEXT("ExtendedSQL.Window"), TEXT("Memory"), *Old, GEditorPerProjectIni);
		else GConfig->RemoveKey(TEXT("ExtendedSQL.Window"), TEXT("Memory"), GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	};
	GConfig->RemoveKey(TEXT("ExtendedSQL.Window"), TEXT("Memory"), GEditorPerProjectIni);
	const FProjectCopy Project;
	FOptions Options = FDriver::Quiet(Project.Bench());
	Options.bRemember = true;
	{
		FDriver D(Options);
		TestTrue(TEXT("Change the page"), D.Click(TEXT("branch:Queries")) && D.Drag(TEXT("grip:right"), FVector2f(-60, 0)) && D.Click(TEXT("right")) && D.Click(TEXT("menu:View")) && D.Click(TEXT("density")));
	}
	{
		FDriver D(Options);
		TestTrue(TEXT("Folds, panels and rows are as before"), !D.Has(TEXT("open:list_missions")) && D.Has(TEXT("open:mission")) && !D.Has(TEXT("grip:right")) && D.Window().Recall(TEXT("compact")) == TEXT("true"));
		TestTrue(TEXT("So is the width"), D.Click(TEXT("right")) && D.Window().Recall(TEXT("right width")) == TEXT("375"));
	}
	Options.Bench.Reset();
	{
		FDriver D(Options);
		TestTrue(TEXT("The last project opens by itself"), FPaths::IsSamePath(D.Window().Bench.GetSourceDirectory(), Project.Source));
		IFileManager::Get().DeleteDirectory(*D.Window().Bench.GetWorkDirectory(), false, true);
	}
	Options.bRemember = false;
	Options.Bench = Project.Bench();
	FDriver D(Options);
	TestTrue(TEXT("A window without memory starts fresh"), D.Has(TEXT("open:list_missions")) && D.Has(TEXT("grip:right")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowDraftTest, "UnrealExtendedSQL.Window.Draft", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowDraftTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy Project;
	FString Error;
	if (!TestTrue(TEXT("Edit twice"), EditReward(Project, TEXT("125"), Error) && EditReward(Project, TEXT("130"), Error))) { AddError(Error); return false; }
	FDriver D(Project);
	auto& W = D.Window();
	TestTrue(TEXT("The draft is there after a restart"), W.Project.bDraft && W.Project.Changes == 1 && D.Label(TEXT("tab:sync")).EndsWith(TEXT(" 1")));
	TestTrue(TEXT("The explorer says so"), D.Words(TEXT("explorer")).Contains(TEXT("Local draft")));
	TestTrue(TEXT("Undo with the button"), D.Click(TEXT("undo")) && !D.IsDisabled(TEXT("redo")) && W.Project.Changes == 1);
	TestTrue(TEXT("Undo with the keyboard"), D.Key(TEXT("Ctrl+Z")) && W.Project.Changes == 0 && D.IsDisabled(TEXT("undo")));
	TestTrue(TEXT("Another undo does nothing"), D.Key(TEXT("Ctrl+Z")) && W.Message().IsEmpty());
	TestTrue(TEXT("Redo with both shortcuts"), D.Key(TEXT("Ctrl+Y")) && D.Key(TEXT("Ctrl+Shift+Z")) && W.Project.Changes == 1 && D.IsDisabled(TEXT("redo")));
	TestTrue(TEXT("Save says where the draft is"), D.Key(TEXT("Ctrl+S")) && W.Message().Contains(TEXT("Draft saved in")) && W.Message().Contains(TEXT("Work")));

	// Undo belongs to a text while somebody edits one.
	TestTrue(TEXT("Type"), D.Write(TEXT("#treeFind"), TEXT("ab")) && D.Key(TEXT("Ctrl+Z")) && W.Project.Changes == 1);

	TestTrue(TEXT("Discard asks"), D.Click(TEXT("menu:File")) && D.Click(TEXT("discard")) && D.Has(TEXT("discardOk")) && W.Project.Changes == 1);
	TestTrue(TEXT("Cancel keeps the draft"), D.Click(TEXT("dismiss")) && W.Project.bDraft);
	TestTrue(TEXT("Discard. ") + D.Error(), D.Click(TEXT("menu:File")) && D.Click(TEXT("discard")) && D.Click(TEXT("discardOk")) && !W.Project.bDraft && W.Project.Changes == 0 && W.Message().Contains(TEXT("published state")));
	TestTrue(TEXT("Nothing is left to discard or to recover"), D.Click(TEXT("menu:File")) && D.IsDisabled(TEXT("discard")) && D.IsDisabled(TEXT("recover")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowRecoverTest, "UnrealExtendedSQL.Window.Recover", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowRecoverTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy Project;
	FString Error;
	if (!TestTrue(TEXT("Edit"), EditReward(Project, TEXT("131"), Error))) { AddError(Error); return false; }
	// A publication that ends after its first file, as when the power fails.
	const FString Tools = FPaths::ConvertRelativePathToFull(IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"))->GetBaseDir() / TEXT("Tools"));
	const FString Script = Project.Root / TEXT("crash.py");
	FFileHelper::SaveStringToFile(FString::Printf(TEXT("import os, sys\nfrom pathlib import Path\nsys.path.insert(0, r'%s')\nfrom esql_work import execute\n")
		TEXT("execute('sync', Path(r'%s').resolve(), Path(r'%s').resolve(), {}, lambda step: os._exit(9))\n"), *Tools, *Project.Source, *Project.Work), *Script);
	int32 Code = 0;
	FString Out, Errors;
	FPlatformProcess::ExecProcess(*FPaths::ConvertRelativePathToFull(FPaths::EngineDir() / TEXT("Binaries/ThirdParty/Python3/Win64/python.exe")), *(TEXT("-E -s -B \"") + Script + TEXT("\"")), &Code, &Out, &Errors);
	if (!TestEqual(TEXT("The publication was cut off"), Code, 9)) { AddError(Errors); return false; }

	FDriver D(Project);
	auto& W = D.Window();
	TestTrue(TEXT("The window says what happened"), !W.IsOpen() && D.Words(TEXT("work")).Contains(TEXT("interrupted")) && D.Has(TEXT("recover")));
	TestTrue(TEXT("The menu offers the way out"), D.Click(TEXT("menu:File")) && !D.IsDisabled(TEXT("recover")) && D.IsDisabled(TEXT("save")));
	TestTrue(TEXT("Recover. ") + D.Error(), D.Click(TEXT("recover")) && D.Click(TEXT("recoverOk")) && W.IsOpen());
	TestTrue(TEXT("The publication is complete"), W.Project.Changes == 0 && Project.Read(TEXT("rows/mission.rows.sql")).Contains(TEXT("131")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowProjectsTest, "UnrealExtendedSQL.Window.Projects", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowProjectsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy First, Second;
	FDriver D(First);
	auto& W = D.Window();
	auto& Files = IFileManager::Get();
	// A project opened by its folder keeps its draft in the host's Saved folder.
	TSet<FString> Drafts;
	ON_SCOPE_EXIT { for (const FString& Folder : Drafts) Files.DeleteDirectory(*Folder, false, true); };
	const auto Note = [&] { if (!W.Bench.GetWorkDirectory().StartsWith(First.Root)) Drafts.Add(W.Bench.GetWorkDirectory()); return true; };

	W.Outside.PickFolder = [&](const FString&, const FString&, FString& Path) { Path = Second.Root; return true; };
	TestTrue(TEXT("A folder without a profile is refused"), D.Click(TEXT("workspace")) && D.Click(TEXT("openProject")) && W.Message().Contains(TEXT("no profile.json")) && FPaths::IsSamePath(W.Bench.GetSourceDirectory(), First.Source));
	W.Outside.PickFolder = [&](const FString&, const FString&, FString& Path) { Path = Second.Source; return true; };
	TestTrue(TEXT("Open another project"), D.Click(TEXT("workspace")) && D.Click(TEXT("openProject")) && Note() && W.IsOpen() && FPaths::IsSamePath(W.Bench.GetSourceDirectory(), Second.Source));
	TestTrue(TEXT("The first one is offered now"), D.Click(TEXT("workspace")) && D.Has(TEXT("openDb:expedition")));
	W.Dispatch(TEXT("openDb:expedition"));
	TestTrue(TEXT("The window says so before it opens a project"), W.IsBusy() && FPaths::IsSamePath(W.Bench.GetSourceDirectory(), Second.Source));
	D.Settle();
	TestTrue(TEXT("Go back"), Note() && FPaths::IsSamePath(W.Bench.GetSourceDirectory(), First.Source));

	{
		const FProjectCopy Broken;
		Broken.Write(TEXT("schema/region.generated.sql"), TEXT("CREATE NONSENSE;\n"));
		FDriver Other(Broken);
		TestTrue(TEXT("A project that does not compile says why"), Other.Words(TEXT("work")).Contains(TEXT("region")) || Other.Window().Message().Contains(TEXT("region")));
		TestTrue(TEXT("And can be left"), Other.Click(TEXT("menu:File")) && !Other.IsDisabled(TEXT("openProject")));
	}
	{
		const FProjectCopy Gone;
		Files.Delete(*(Gone.Source / TEXT("profile.json")));
		FDriver Other(Gone);
		TestTrue(TEXT("No project"), !Other.Window().IsOpen() && Other.Has(TEXT("openProject")) && Other.IsDisabled(TEXT("save")) && Other.IsDisabled(TEXT("tab:schema")));
		TestTrue(TEXT("Only what works is offered"), Other.Click(TEXT("menu:File")) && Other.IsDisabled(TEXT("newTable")) && !Other.IsDisabled(TEXT("newProject")));
	}

#if ESQL_PROBE
	// New project. It is written into the project's Database folder, so this part exists only in the test host.
	const FString Name = TEXT("window_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(12).ToLower(), Imported = Name + TEXT("_db");
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Database") / Name);
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Folder, false, true); Files.DeleteDirectory(*(Folder + TEXT("_db")), false, true); };
	TestTrue(TEXT("Open the form"), D.Click(TEXT("menu:File")) && D.Click(TEXT("newProject")) && D.Value(TEXT("#firstTable")) == TEXT("items") && D.Value(TEXT("#durable")) == TEXT("true"));
	TestTrue(TEXT("An invalid name is refused"), D.Type(TEXT("#dbName"), TEXT("My Game")) && D.Click(TEXT("createProject")) && W.Message().Contains(TEXT("lower_case")) && D.Has(TEXT("#dbName")));
	TestTrue(TEXT("Continue. ") + D.Error(), D.Type(TEXT("#dbName"), Name) && D.Type(TEXT("#firstTable"), TEXT("weapon")) && D.Click(TEXT("#packaging")) && D.Click(TEXT("createProject")) && D.Has(TEXT("createProject:go")));
	TestTrue(TEXT("The files are listed and not written yet"), D.Words(TEXT("modal")).Contains(Name) && !FPaths::DirectoryExists(Folder));
	TestTrue(TEXT("Create. ") + D.Error(), D.Click(TEXT("createProject:go")) && Note() && FPaths::FileExists(Folder / TEXT("profile.json")) && W.Project.Table(TEXT("weapon")) && W.Table == TEXT("weapon"));

	// From a SQLite file: the first project's own working database.
	const FString Copy = First.Root / TEXT("legacy.db");
	TestEqual(TEXT("A database to read"), int32(Files.Copy(*Copy, *(First.Work / TEXT("work.db")))), int32(COPY_OK));
	W.Outside.PickFile = [&](const FString&, const FString&, const FString&, FString& Path) { Path = Copy; return true; };
	TestTrue(TEXT("Choose the file"), D.Click(TEXT("menu:File")) && D.Click(TEXT("newProject")) && D.Click(TEXT("fromDb")) && !D.Has(TEXT("#firstTable")) && D.Value(TEXT("#dbName")) == TEXT("legacy") && D.Words(TEXT("modal")).Contains(TEXT("rows of legacy.db go into")));
	TestTrue(TEXT("Continue with it. ") + D.Error(), D.Type(TEXT("#dbName"), Imported) && D.Click(TEXT("#packaging")) && D.Click(TEXT("createProject")) && D.Click(TEXT("createProject:go")) && Note());
	TestTrue(TEXT("Its rows are there"), W.Project.Table(TEXT("mission")) && W.Project.Table(TEXT("mission"))->Rows == 16);
#endif
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowToolsTest, "UnrealExtendedSQL.Window.Tools", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowToolsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy Project;
	FString Error;
	if (!TestTrue(TEXT("Edit"), EditReward(Project, TEXT("999"), Error))) { AddError(Error); return false; }
	FDriver D(Project);
	auto& W = D.Window();
	const auto Open = [&D](const TCHAR* Menu, const TCHAR* Entry) { return D.Click(FString(TEXT("menu:")) + Menu) && D.Click(Entry); };

	TestTrue(TEXT("Relationships. ") + D.Error(), Open(TEXT("Tools"), TEXT("checkLinks")) && D.Words(TEXT("modal")).Contains(TEXT("All relationships are valid.")));
	D.Click(TEXT("dismiss"));

	// The simulation counts what it says, with and without weights.
	TestTrue(TEXT("Open the simulation"), Open(TEXT("Tools"), TEXT("simulate")) && D.Value(TEXT("#simTrials")) == TEXT("1000"));
	TestTrue(TEXT("Bad numbers stay in the form"), D.Type(TEXT("#simTrials"), TEXT("1e")) && D.Click(TEXT("simulateRun")) && W.Message().Contains(TEXT("whole numbers")) && D.Value(TEXT("#simTrials")) == TEXT("1e"));
	TestTrue(TEXT("Run. ") + D.Error(), D.Type(TEXT("#simTrials"), TEXT("4000")) && D.Pick(TEXT("bind:simWeight"), TEXT("reward")) && D.Click(TEXT("#simCompare")) && D.Click(TEXT("simulateRun")));
	const FString Outcome = D.Words(TEXT("modal"));
	TestTrue(TEXT("The heavier draft row comes first. ") + Outcome.Left(400), Outcome.Contains(TEXT("4000 trials · seed 12345 · 16 outcomes")) && Outcome.Contains(TEXT("Difference")) && Outcome.Contains(TEXT("beacon")));
	TestTrue(TEXT("The form keeps its values"), D.Value(TEXT("bind:simWeight")) == TEXT("reward") && D.Value(TEXT("#simCompare")) == TEXT("true"));
	D.Click(TEXT("dismiss"));

	TestTrue(TEXT("Profile. ") + D.Error(), Open(TEXT("Tools"), TEXT("profileTable")) && D.Words(TEXT("modal")).Contains(TEXT("reward 16 0 ")));
	TestTrue(TEXT("Group. ") + D.Error(), D.Pick(TEXT("bind:profileGroup"), TEXT("region")) && D.Value(TEXT("bind:profileGroup")) == TEXT("region"));
	D.Click(TEXT("dismiss"));

	TestTrue(TEXT("Hand off. ") + D.Error(), Open(TEXT("Tools"), TEXT("handoff")) && D.Has(TEXT("handoffOpen")));
	FString Launched;
	W.Outside.Launch = [&Launched](const FString& Target) { Launched = Target; return true; };
	TestTrue(TEXT("Open the working database"), D.Click(TEXT("handoffOpen")) && FPaths::IsSamePath(Launched, Project.Work / TEXT("work.db")));
	D.Click(TEXT("dismiss"));

	TestTrue(TEXT("No custom panel"), Open(TEXT("Tools"), TEXT("tablePanel")) && D.Words(TEXT("modal")).Contains(TEXT("No panel is registered")));
	D.Click(TEXT("dismiss"));
	FESQLPanelBinding Binding;
	Binding.Profile = TEXT("expedition");
	Binding.Table = TEXT("mission");
	Binding.TablePanel = UESQLWindowTestPanel::StaticClass();
	TestTrue(TEXT("Register one"), UESQLStudioLibrary::RegisterSQLPanels(Binding, Error));
	ON_SCOPE_EXIT { UESQLStudioLibrary::UnregisterSQLPanels(Binding.Profile, Binding.Table); };
	TestTrue(TEXT("It opens in a dialog"), Open(TEXT("Tools"), TEXT("tablePanel")) && W.HasModal() && !D.Words(TEXT("modal")).Contains(TEXT("No panel")));
	UESQLWindowTestPanel* Panel = nullptr;
	for (TObjectIterator<UESQLWindowTestPanel> It; It; ++It) if (It->SQLTable == TEXT("mission")) Panel = *It;
	if (TestNotNull(TEXT("The panel has the table"), Panel))
	{
		TestTrue(TEXT("It edits the draft. ") + Error, Panel->SaveSQLCell(1, TEXT("reward"), TEXT("integer"), TEXT("81"), Error));
		D.Settle();
		TestTrue(TEXT("The window follows and closes it"), !W.HasModal() && W.Project.Changes == 2);
	}

	Binding.RowPanel = UESQLWindowTestPanel::StaticClass();
	UESQLStudioLibrary::RegisterSQLPanels(Binding, Error);
	W.Key = {MakeShared<FJsonValueObject>(Cell(TEXT("text"), TEXT("relay")))};
	TestTrue(TEXT("With two panels the user chooses"), Open(TEXT("Tools"), TEXT("tablePanel")) && D.Has(TEXT("tablePanel:table")) && D.Click(TEXT("tablePanel:row")) && W.HasModal());
	bool bRowPanel = false;
	for (TObjectIterator<UESQLWindowTestPanel> It; It; ++It) bRowPanel |= It->SelectedRow != INDEX_NONE && It->SelectedColumn == TEXT("id");
	TestTrue(TEXT("The row panel has the selected row"), bRowPanel);
	D.Click(TEXT("dismiss"));

	Launched.Reset();
	TestTrue(TEXT("Research"), D.Click(TEXT("menu:Help")) && D.Click(TEXT("toResearch:plan")) && !Launched.IsEmpty());
	TestTrue(TEXT("Keys"), Open(TEXT("Help"), TEXT("keys")) && D.Words(TEXT("modal")).Contains(TEXT("Ctrl + S")));
	TestTrue(TEXT("About"), D.Click(TEXT("dismiss")) && Open(TEXT("Help"), TEXT("about")) && D.Words(TEXT("modal")).Contains(W.Project.SQLite));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowCloseTest, "UnrealExtendedSQL.Window.ClosedKeepsNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowCloseTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	using namespace ESQL::Window::FrameTests;
	const FProjectCopy Project;
	TArray<TPair<FString, TWeakPtr<SWidget>>> Seen;
	TWeakPtr<FWindow> Window;
	{
		FDriver D(Project);
		Window = D.Window().AsShared();
		for (const TCHAR* Command : {TEXT("tab:data"), TEXT("tab:schema"), TEXT("tab:query"), TEXT("tab:bp"), TEXT("tab:net"), TEXT("tab:sync"), TEXT("tab:migration"), TEXT("tab:pie"), TEXT("menu:File"),
			TEXT("workspace"), TEXT("simulate"), TEXT("newProject"), TEXT("keys"), TEXT("handoff")})
		{
			D.Window().Dispatch(Command);
			D.Settle();
			Walk(D.Root(), [&](const TSharedRef<SWidget>& Widget) { Seen.Emplace(Command, Widget); return true; });
		}
	}
	TMap<FString, int32> Alive;
	for (const auto& Item : Seen) if (Item.Value.IsValid()) ++Alive.FindOrAdd(Item.Key + TEXT(" / ") + Item.Value.Pin()->GetTypeAsString());
	AddInfo(FString::Printf(TEXT("%d widgets were watched"), Seen.Num()));
	for (const auto& Item : Alive) AddError(FString::Printf(TEXT("%d x %s outlived the closed window"), Item.Value, *Item.Key));
	TestFalse(TEXT("The window is gone"), Window.IsValid());
	return !HasAnyErrors();
}

#endif
