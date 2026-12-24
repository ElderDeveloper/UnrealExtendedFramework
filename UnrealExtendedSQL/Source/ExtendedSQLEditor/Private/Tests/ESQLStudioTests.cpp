// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStudio.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLCook.h"
#include "ESQLPropertyData.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "SESQLStudio.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStudioTest, "UnrealExtendedSQL.Editor.Studio",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStudioTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Studio-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Source"), Work = Root / TEXT("Work");
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*(Source / TEXT("schema")), true)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	const auto Save = [&Source](const TCHAR* Relative, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	if (!Files.MakeDirectory(*(Source / TEXT("rows"))) ||
		!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"studio_fixture","databases":{"catalog":{"storage":"image","tables":["entries"]}}})")) ||
		!Save(TEXT("schema/entries.sql"), TEXT("CREATE TABLE entries(id INTEGER PRIMARY KEY,display_name TEXT,score INTEGER) STRICT;\n")) ||
		!Save(TEXT("rows/entries.rows.sql"), TEXT("INSERT INTO entries VALUES(1,'A',25);\nINSERT INTO entries VALUES(2,'B',75);\n")))
		return false;

	const FString Table = TEXT("entries");
	const FESQLWorkbench Bench(Source, Work);
	TSharedPtr<FJsonObject> Reply;
	FString Error, Report, Review;
	TArray<FESQLColumnStats> Stats;
	TArray<FESQLColumnSuggestion> Suggestions;
	auto* Settings = GetMutableDefault<UESQLStudioSettings>();
	TGuardValue<TArray<FESQLColumnRule>> RestoreRules(Settings->Rules, TArray<FESQLColumnRule>{});
	TGuardValue<bool> RestoreDefaults(Settings->bUseDefaultRules, true);
	if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Reply, Error) ||
		!UESQLStudioLibrary::ProfileSQLTable(Source, Work, Table, TEXT(""), 4, Stats, Report, Error) ||
		!UESQLStudioLibrary::SuggestSQLColumns(Source, Work, Table, Suggestions, Review, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Complete numeric profile"), Stats.Num() == 3 && Stats[2].Mean == 50 && Stats[2].Histogram.Num() == 4);
	TestTrue(TEXT("Only the text name is suggested"), Suggestions.Num() == 1 && Suggestions[0].Column == TEXT("display_name"));
	ESQL::Properties::WithIsolatedWorkbenches([&]
	{
		const TArray<FString> Selected{TEXT("display_name")};
		if (!UESQLStudioLibrary::ApplySQLSuggestions(Source, Work, Table, Review, Selected, Error))
		{
			AddError(Error);
			return;
		}
		TestFalse(TEXT("Reject already applied review"),
			UESQLStudioLibrary::ApplySQLSuggestions(Source, Work, Table, Review, Selected, Error));
		TestFalse(TEXT("Draft does not rewrite metadata"), FPaths::FileExists(Source / TEXT("columns/entries.json")));
	});
	FESQLPanelBinding Binding;
	Binding.Profile = TEXT("studio_fixture");
	Binding.Table = Table;
	Binding.RowPanel = TSoftClassPtr<UESQLTablePanel>(FSoftObjectPath(TEXT("/Game/Test/TestPanel.TestPanel_C")));
	TestTrue(TEXT("Register row panel"), UESQLStudioLibrary::RegisterSQLPanels(Binding, Error));
	TestEqual(TEXT("Row panel lookup"), ESQL::Studio::FindPanel(Binding.Profile, Table, true).ToString(), Binding.RowPanel.ToString());
	TestTrue(TEXT("Remove binding"), UESQLStudioLibrary::UnregisterSQLPanels(Binding.Profile, Table));
	for (const auto* Function : {
		UESQLStudioLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLStudioLibrary, ProfileSQLTable)),
		UESQLStudioLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLStudioLibrary, ApplySQLSuggestions)),
		UESQLTablePanel::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLTablePanel, SaveSQLCell)),
		UESQLCookLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLCookLibrary, BuildSQLCatalogs))})
		TestTrue(TEXT("Editor Blueprint callable"), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	return !HasAnyErrors();
}

#endif
