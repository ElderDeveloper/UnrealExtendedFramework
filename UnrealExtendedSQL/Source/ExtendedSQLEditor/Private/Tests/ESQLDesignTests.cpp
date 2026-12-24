// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLDesign.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLSlateTest.h"
#include "ESQLCook.h"
#include "ESQLPropertyData.h"
#include "ESQLReferenceLibrary.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "SESQLWorkbench.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLDesignTest, "UnrealExtendedSQL.Editor.DesignTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLDesignTest::RunTest(const FString&)
{
	using ESQL::Authoring::FindControl;
	for (const TCHAR* Method : {TEXT("LoadSQLDraft"), TEXT("RunSQLSimulation"), TEXT("ValidateSQLRelationships")})
	{
		const auto* Function = UESQLDesignLibrary::StaticClass()->FindFunctionByName(Method);
		TestTrue(Method, Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Design-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Source"), Work = Root / TEXT("Work"), Table = TEXT("part");
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	for (const TCHAR* Folder : {TEXT("schema"), TEXT("rows"), TEXT("columns")})
		if (!Files.MakeDirectory(*(Source / Folder), true)) return false;
	const auto Save = [&](const TCHAR* Path, const TCHAR* Input)
	{
		return FFileHelper::SaveStringToFile(Input, *(Source / Path), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"fixture","databases":{"catalog":{"storage":"image","tables":["part"]}}})")) ||
		!Save(TEXT("schema/part.sql"), TEXT("CREATE TABLE part(id TEXT NOT NULL PRIMARY KEY, weight INTEGER, traits TEXT) STRICT;\n")) ||
		!Save(TEXT("columns/part.json"), TEXT(R"({"table":"part","columns":{"traits":{"type":"json"}},"relationships":[{"column":"traits","path":"parent.id","optional":true,"target":"part","graph":"tree"}]})")) ||
		!Save(TEXT("rows/part.rows.sql"),
			TEXT("INSERT INTO \"part\" (\"id\",\"weight\",\"traits\") VALUES ('A',1,'{\"icons\":[\"/Game/Old.Old\"]}');\n")
			TEXT("INSERT INTO \"part\" (\"id\",\"weight\",\"traits\") VALUES ('a',1,'{\"parent\":{\"id\":\"A\"}}');\n"))) return false;

	const FESQLWorkbench Bench(Source, Work);
	TSharedPtr<FJsonObject> Page;
	FString Error;
	ESQL::Properties::WithIsolatedWorkbenches([&]
	{
		TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Source});
		TArray<FESQLRowRef> Choices;
		TArray<FString> Titles, Locations;
		if (!UESQLReferenceLibrary::GetSQLRowChoices(TEXT("fixture"), Table, {}, Choices, Titles, Error) ||
			Choices.Num() != 2 || !UESQLReferenceLibrary::FindSQLDeepReferences(Choices[0], Locations, Error))
		{
			AddError(TEXT("Unopened profile failed. ") + Error);
			return;
		}
		TestTrue(TEXT("Reports nested references"), FString::Join(Locations, TEXT("\n")).Contains(TEXT("traits.parent.id")));
		TestFalse(TEXT("Picker creates no draft"), Files.DirectoryExists(*Work));
	});
	if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return false; }
	const auto Update = MakeShared<FJsonObject>();
	Update->SetStringField(TEXT("table"), Table);
	Update->SetStringField(TEXT("column"), TEXT("weight"));
	Update->SetArrayField(TEXT("key"), {Page->GetArrayField(TEXT("rows"))[0]->AsArray()[0]});
	const auto Weight = MakeShared<FJsonObject>();
	Weight->SetStringField(TEXT("type"), TEXT("integer"));
	Weight->SetStringField(TEXT("value"), TEXT("0"));
	Update->SetObjectField(TEXT("value"), Weight);
	if (!Bench.Run(TEXT("edit"), Update, Page, Error)) { AddError(Error); return false; }
	const FString Revision = Page->GetStringField(TEXT("revision"));

	auto* Draft = UESQLDesignLibrary::LoadSQLDraft(Source, Work, Error);
	if (!Draft) { AddError(Error); return false; }
	TestEqual(TEXT("Draft size"), Draft->GetRowCount(Table), 2);
	FESQLRowFilter Filter;
	Filter.Column = TEXT("traits");
	Filter.JsonPath = TEXT("parent.id");
	const auto Rows = Draft->GetFilteredRows(Table, Filter);
	TestTrue(TEXT("JSON presence"), Rows.Num() == 1 && Rows[0].Key.Equals(TEXT("a"), ESearchCase::CaseSensitive));
	Filter.Value = TEXT("a");
	TestTrue(TEXT("Exact JSON equality"), Draft->GetFilteredRows(Table, Filter).IsEmpty());
	Filter.JsonPath.Reset();
	Filter.Column = TEXT("weight");
	Filter.Value = TEXT("0");
	TestEqual(TEXT("Integer filter uses the draft"), Draft->GetFilteredRows(Table, Filter).Num(), 1);
	Filter.Column = TEXT("missing");
	TestTrue(TEXT("Invalid filter fails closed"), Draft->GetFilteredRows(Table, Filter).IsEmpty());

	FESQLRelationshipRule Rule;
	Rule.Table = Rule.TargetTable = Table;
	Rule.Column = TEXT("id");
	Rule.Graph = TEXT("self");
	TestFalse(TEXT("Additional self-cycle rejected"), UESQLDesignLibrary::ValidateSQLRelationships(Source, Work, {Rule}, Error));
	TestTrue(TEXT("Cycle path returned. ") + Error, Error.Contains(TEXT("cycle part[")));

	TArray<FESQLSimulationOutcome> First, Repeat;
	auto Run = [&](TArray<FESQLSimulationOutcome>& Result)
	{
		return UESQLDesignLibrary::RunSQLSimulation(Source, Work, Table, UESQLSimulation::StaticClass(), TEXT("weight"),
			1000, 42, true, Result, Error);
	};
	if (!Run(First) || !Run(Repeat)) { AddError(Error); return false; }
	if (!TestTrue(TEXT("Case-distinct outcomes on both runs"), First.Num() == 2 && Repeat.Num() == 2)) return false;
	TestTrue(TEXT("Baseline and draft are independent"), First[0].DraftCount == 0 && First[1].DraftCount == 1000 &&
		First[0].BaselineCount > 0 && First[0].BaselineCount < 1000);
	TestEqual(TEXT("Seeded results repeat"), First[0].BaselineCount, Repeat[0].BaselineCount);
	TestFalse(TEXT("Bound the iteration count"), UESQLDesignLibrary::RunSQLSimulation(Source, Work, Table,
		nullptr, {}, 100001, 0, false, Repeat, Error));

	const auto Pane = ESQL::MakeDesignTools(Bench, Table);
	const auto Check = StaticCastSharedPtr<SButton>(FindControl(Pane, TEXT("SButton"), TEXT("Check draft relationships")));
	const auto Output = StaticCastSharedPtr<SMultiLineEditableTextBox>(FindControl(Pane, TEXT("SMultiLineEditableTextBox")));
	if (!TestTrue(TEXT("Validation controls present"), Check && Output)) return false;
	Check->SimulateClick();
	const FString Report = Output->GetText().ToString();
	TestTrue(TEXT("Persistent graph rule checked. ") + Report, Report.Contains(TEXT("References 1")));
	const auto Simulate = StaticCastSharedPtr<SButton>(FindControl(Pane, TEXT("SButton"), TEXT("Run simulation")));
	if (!TestTrue(TEXT("Simulation controls present"), Simulate.IsValid())) return false;
	Simulate->SimulateClick();
	TestTrue(TEXT("Simulation displays results"), Output->GetText().ToString().Contains(TEXT("1000 trials")));
	if (!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("Analysis never writes the draft"), Page->GetStringField(TEXT("revision")), Revision);
	ESQL::Properties::WithIsolatedWorkbenches([&]
	{
		TGuardValue<TArray<FString>> Sources(GetMutableDefault<UESQLCookSettings>()->SourceDirectories, TArray<FString>{Source});
		ESQL::TrackWorkbench(Bench, *Page);
		TArray<FESQLAssetRepair> Repairs;
		FString UndoRevision, Rejected;
		if (!UESQLReferenceLibrary::PreviewSQLAssetRepair(TEXT("/Game/Old.Old"), TEXT("/Game/New.New"), Repairs, Error) ||
			Repairs.Num() != 1 || Repairs[0].Hits.Num() != 1 ||
			!UESQLReferenceLibrary::ApplySQLAssetRepair(Repairs[0], UndoRevision, Error))
		{
			AddError(TEXT("Asset review failed. ") + Error);
			return;
		}
		TestFalse(TEXT("Stale review rejected"), UESQLReferenceLibrary::ApplySQLAssetRepair(Repairs[0], Rejected, Error));
		if (!UESQLReferenceLibrary::UndoSQLAssetRepair(Repairs[0], UndoRevision, Error) ||
			!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		TestFalse(TEXT("Cannot undo earlier edits"), UESQLReferenceLibrary::UndoSQLAssetRepair(Repairs[0], UndoRevision, Error));
		const auto Item = Page->GetArrayField(TEXT("rows"))[0]->AsArray()[2]->AsObject();
		TestTrue(TEXT("One undo restores nested path"), Item->GetStringField(TEXT("value")).Contains(TEXT("/Game/Old.Old")));
	});
	return !HasAnyErrors();
}

#endif

