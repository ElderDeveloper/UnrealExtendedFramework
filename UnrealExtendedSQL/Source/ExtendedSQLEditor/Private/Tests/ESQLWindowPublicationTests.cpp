// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Window/ESQLWindowDriver.h"
#include "EFFoundationVersion.h"
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "Messages/EFGameplayTrace.h"
#include "Misc/ScopeExit.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowPublicationTest, "UnrealExtendedSQL.Window.Publication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowPublicationTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	FProjectCopy Copy;
	if (!TestTrue(TEXT("Create a table with an editable field"), Copy.Write(TEXT("schema/items.generated.sql"),
		TEXT("CREATE TABLE items(id TEXT PRIMARY KEY NOT NULL, title TEXT NOT NULL) STRICT;\n")))) return false;
	FDriver View(Copy);
	FWindow& Window = View.Window();
	if (!TestTrue(TEXT("Open the Workbench"), Window.IsOpen())) return false;
	const FESQLWorkbench Other = Copy.Bench();
	const auto Run = [&](const TCHAR* Action, TSharedRef<FJsonObject> Request)
	{
		TSharedPtr<FJsonObject> Reply;
		FString Error;
		if (Other.Run(Action, Request, Reply, Error)) return true;
		AddError(FString(Action) + TEXT(" failed. ") + Error);
		return false;
	};
	const auto Stage = [&](const TCHAR* Title, bool bInsert = false)
	{
		const auto Id = Cell(TEXT("text"), TEXT("one"));
		const auto Values = Json({{TEXT("title"), Cell(TEXT("text"), Title)}});
		const auto Row = Json({{TEXT("op"), bInsert ? TEXT("insert") : TEXT("update")}, {TEXT("table"), TEXT("items")}, {TEXT("values"), Values}});
		if (bInsert) Values->SetObjectField(TEXT("id"), Id);
		else Row->SetArrayField(TEXT("key"), FCells{MakeShared<FJsonValueObject>(Id)});
		return Run(TEXT("row_apply"), Row);
	};
	const auto Publish = [&](const TCHAR* Title) { return Stage(Title) && Run(TEXT("sync"), Json({})); };
	const auto Shown = [&] { return View.Value(TEXT("record:title")); };
	const FString Original = Window.Project.Revision;
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	TArray<FEFGameplayTraceEntry> Rows;
	const auto Observer = EFGameplayTrace::OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Row)
	{
		if (Row.Origin.OwnerModule != TEXT("ExtendedSQLEditor")) return;
		TestNull(TEXT("Publishing does not target PIE"), Owner);
		Rows.Add(Row);
	});
	ON_SCOPE_EXIT { EFGameplayTrace::OnRecord().Remove(Observer); };
#endif
	if (!Stage(TEXT("First"), true)) return false;
	// A mistaken refresh here would reveal the other editor's as yet unpublished draft.
	ESQL::OnWorkbenchPublished().Broadcast({Copy.Source + TEXT("_other"), Copy.Work, {}});
	ESQL::OnWorkbenchPublished().Broadcast({Copy.Source, Copy.Work + TEXT("_other"), {}});
	View.Settle();
	TestEqual(TEXT("Ignore other projects and working folders"), Window.Project.Revision, Original);
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	TestTrue(TEXT("Unpublished drafts do not emit"), Rows.IsEmpty());
#endif
	if (!Run(TEXT("sync"), Json({}))) return false;
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	const TCHAR* Scope = GIsEditor && !IsRunningCommandlet() ? TEXT("Editor") : TEXT("Process");
	TestTrue(TEXT("A single scoped publication without project or revision data"), Rows.Num() == 1 &&
		Rows[0].Origin.Scope == Scope && Rows[0].Stage == TEXT("SQL.WorkbenchPublished") &&
		Rows[0].Outcome == EEFTraceOutcome::Changed && Rows[0].Detail.IsEmpty() && Rows[0].Context.IsEmpty() && Rows[0].Asset.IsEmpty());
#endif
	TestEqual(TEXT("The callback does not reenter the tool"), Window.Project.Revision, Original);
	View.Settle();
	if (!TestEqual(TEXT("The first published row appears without a tab switch"), Shown(), FString(TEXT("First")))) return false;

	Window.Wait(TEXT("Testing a pending operation"));
	if (!Publish(TEXT("Second"))) return false;
	View.Frame(4);
	TestEqual(TEXT("Wait while busy"), Shown(), FString(TEXT("First")));
	Window.Wait({});
	View.Settle();
	TestEqual(TEXT("Idle window refreshes"), Shown(), FString(TEXT("Second")));
	const FString BeforeDialog = Window.Project.Revision;
	Window.Modal(TEXT("Keep this dialog open"), {Text(TEXT("An unfinished operation"))});
	if (!Publish(TEXT("Third")) || !Publish(TEXT("Fourth"))) return false;
	View.Settle();
	TestTrue(TEXT("The dialog stays open"), Window.HasModal());
	TestEqual(TEXT("No reload under a dialog"), Window.Project.Revision, BeforeDialog);
	Window.CloseModal();
	View.Settle();
	TestEqual(TEXT("Load the latest publication after closing the dialog"), Shown(), FString(TEXT("Fourth")));

	// These characters are in the Slate form only. The shared Workbench draft is still clean.
	if (!TestTrue(TEXT("Type into the selected row"), View.Write(TEXT("record:title"), TEXT("Local")))) return false;
	if (!Publish(TEXT("Fifth"))) return false;
	View.Settle();
	TestEqual(TEXT("Keep uncommitted input"), Shown(), FString(TEXT("Local")));
	TestTrue(TEXT("Explain the pending refresh"), View.Words(TEXT("status")).Contains(TEXT("New project changes")));
	Window.Dispatch(TEXT("discardRow"));
	View.Settle();
	TestEqual(TEXT("Refresh automatically after reset"), Shown(), FString(TEXT("Fifth")));
	TestFalse(TEXT("Clear the pending notice"), View.Words(TEXT("status")).Contains(TEXT("New project changes")));

	if (!View.Write(TEXT("record:title"), TEXT("Keep")) || !Publish(TEXT("Sixth"))) return false;
	View.Settle();
	Window.Dispatch(TEXT("applyRecord"));
	View.Settle();
	if (!TestTrue(TEXT("An old form cannot overwrite a published change"), View.Has(TEXT("rowReload")))) return false;
	Window.Dispatch(TEXT("rowReload"));
	View.Settle();
	TestEqual(TEXT("Loading current values preserves local text"), Shown(), FString(TEXT("Keep")));
	Window.Dispatch(TEXT("discardRow"));
	View.Settle();
	TestEqual(TEXT("The new published value survived"), Shown(), FString(TEXT("Sixth")));
	TestFalse(TEXT("No accidental draft"), Window.Project.bDraft);
	return true;
}

#endif
