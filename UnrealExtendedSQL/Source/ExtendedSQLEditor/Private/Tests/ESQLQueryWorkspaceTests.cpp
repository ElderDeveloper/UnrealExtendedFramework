// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLQueryWorkspace.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_PROBE

#include "ESQLSlateTest.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLQueryWorkspaceTest, "UnrealExtendedSQL.Editor.NamedWorkspace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLQueryWorkspaceTest::RunTest(const FString&)
{
	using ESQL::Authoring::FindControl;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Queries-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };

	const FESQLWorkbench Bench(FPaths::ProjectDir() / TEXT("Database/Expedition"), Root / TEXT("Work"));
	TSharedPtr<FJsonObject> Page;
	FString Error;
	if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return false; }
	const FString Original = Page->GetStringField(TEXT("revision"));
	const auto Widget = ESQL::MakeQueryWorkspace(Bench);
	const auto Click = [&](const TCHAR* Label)
	{
		auto Button = StaticCastSharedPtr<SButton>(FindControl(Widget, TEXT("SButton"), Label));
		if (!TestTrue(FString(TEXT("Available button ")) + Label, Button && Button->IsEnabled())) return false;
		Button->SimulateClick();
		return true;
	};
	const auto Bind = [&](const TCHAR* Value)
	{
		auto Input = StaticCastSharedPtr<SEditableTextBox>(FindControl(Widget, TEXT("SEditableTextBox")));
		if (!TestTrue(TEXT("A typed parameter is editable"), Input.IsValid())) return false;
		Input->SetText(FText::FromString(Value));
		return true;
	};
	const auto Shows = [&](const TCHAR* Prefix)
	{
		return FindControl(Widget, TEXT("STextBlock"), Prefix).IsValid();
	};
	if (!Click(TEXT("read   ·   list_missions")) || !Bind(TEXT("0")) || !Click(TEXT("Run query"))) return false;
	TestTrue(TEXT("Both SQL results and plan"), Shows(TEXT("2 of 2 rows")) && Shows(TEXT("beacon")) &&
		Shows(TEXT("relay")) && Shows(TEXT("SQLite query plan")));
	if (!Bind(TEXT("100"))) return false;
	TestFalse(TEXT("Old results hidden when parameters change"), Shows(TEXT("2 of 2 rows")));
	if (!Click(TEXT("Run query"))) return false;
	TestTrue(TEXT("Bound minimum filters rows"), Shows(TEXT("1 of 1 rows")) && Shows(TEXT("beacon")) && !Shows(TEXT("relay")));
	if (!Click(TEXT("write   ·   buy_perk")) || !Bind(TEXT("pathfinder"))) return false;
	for (int32 Attempt = 0; Attempt < 2; ++Attempt)
	{
		if (!Click(TEXT("Rehearse command"))) return false;
		TestTrue(TEXT("Independent disposable worlds"), Shows(TEXT("Rehearsal discarded   ·   affected rows per statement   1, 1")));
	}
	if (!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("Rehearsals do not touch the working database or draft"), Page->GetStringField(TEXT("revision")), Original);
	return !HasAnyErrors();
}

#endif
