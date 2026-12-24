// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLVisual.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLSlateTest.h"
#include "ESQLWorkbench.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Input/SButton.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLVisualTest, "UnrealExtendedSQL.Editor.VisualQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLVisualTest::RunTest(const FString&)
{
	using ESQL::Authoring::FindControl;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Visual-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Tracked"), Work = Root / TEXT("Work");
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	for (const TCHAR* Dir : {TEXT("schema"), TEXT("rows")})
		if (!Files.MakeDirectory(*(Source / Dir), true)) return false;
	const auto Save = [&](const TCHAR* Name, const FString& Value)
	{
		return FFileHelper::SaveStringToFile(Value, *(Source / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"graph_probe","databases":{"catalog":{"storage":"image","tables":["district","station"]}}})"))
		|| !Save(TEXT("schema/district.sql"), TEXT("CREATE TABLE district(realm TEXT,zone TEXT,PRIMARY KEY(realm,zone)) STRICT;\n"))
		|| !Save(TEXT("schema/station.sql"), TEXT("CREATE TABLE station(id INTEGER PRIMARY KEY,realm TEXT,zone TEXT,")
			TEXT("FOREIGN KEY(realm,zone) REFERENCES district(realm,zone)) STRICT;\n"))
		|| !Save(TEXT("rows/district.rows.sql"), TEXT("INSERT INTO \"district\" (\"realm\",\"zone\") VALUES ('A','east');\n")
			TEXT("INSERT INTO \"district\" (\"realm\",\"zone\") VALUES ('A','west');\n"))
		|| !Save(TEXT("rows/station.rows.sql"), TEXT("INSERT INTO \"station\" (\"id\",\"realm\",\"zone\") VALUES (0,'A','west');\n"))) return false;

	const FESQLWorkbench Bench(Source, Work);
	TSharedPtr<FJsonObject> Result;
	FString Error;
	if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Result, Error)) { AddError(Error); return false; }
	bool bDirty = false, bClosed = false;
	auto Designer = ESQL::MakeVisualDesigner(Bench, TEXT("district"), [&](bool Value){ bDirty = Value; }, [&]{ bClosed = true; });
	const auto Click = [&](const TCHAR* Label)
	{
		auto Button = StaticCastSharedPtr<SButton>(FindControl(Designer, TEXT("SButton"), Label));
		if (!TestTrue(FString(TEXT("Available button ")) + Label, Button && Button->IsEnabled())) return false;
		Button->SimulateClick();
		return true;
	};
	if (!Click(TEXT("+ Join station on realm = realm, zone = zone")) || !Click(TEXT("All fields from district"))
		|| !Click(TEXT("All fields from station")) || !Click(TEXT("Generate SQL and pins"))) return false;
	TestTrue(TEXT("Designer warns before losing unsaved changes"), bDirty);
	TestTrue(TEXT("Joined integer pin is optional without sampling rows"),
		FindControl(Designer, TEXT("STextBlock"), TEXT("Out   id → Id   ·   int64?")).IsValid());
	if (!Click(TEXT("Run query"))) return false;
	TestTrue(TEXT("Unmatched row retained"), FindControl(Designer, TEXT("STextBlock"), TEXT("2 of 2 rows")).IsValid());
	TestTrue(TEXT("Separate null and numeric cells"), FindControl(Designer, TEXT("STextBlock"), TEXT("NULL")).IsValid()
		&& FindControl(Designer, TEXT("STextBlock"), TEXT("0")).IsValid());
	if (!Click(TEXT("Save query to draft")) || !TestTrue(TEXT("Designer saved the draft"), !bDirty && bClosed)) return false;
	TestFalse(TEXT("Query still unpublished"), Files.FileExists(*(Source / TEXT("queries/list_district.sql"))));

	if (!FESQLWorkbench(Source, Work).Run(TEXT("visual_info"), MakeShared<FJsonObject>(), Result, Error))
	{
		AddError(Error);
		return false;
	}
	const auto Graph = Result->GetObjectField(TEXT("designs"))->GetObjectField(TEXT("list_district"));
	const auto& Outputs = Graph->GetArrayField(TEXT("columns"));
	if (!TestEqual(TEXT("Five saved outputs"), Outputs.Num(), 5)) return false;
	const auto Field = Outputs[0]->AsObject();
	const FString Identity = Field->GetStringField(TEXT("id"));
	Field->SetStringField(TEXT("alias"), TEXT("new_name"));
	Field->SetStringField(TEXT("member"), TEXT("NewName"));
	auto Request = MakeShared<FJsonObject>();
	Request->SetObjectField(TEXT("design"), Graph);
	if (!Bench.Run(TEXT("visual_compile"), Request, Result, Error)) { AddError(Error); return false; }
	const auto Pin = Result->GetObjectField(TEXT("contract"))->GetArrayField(TEXT("columns"))[0]->AsObject();
	TestEqual(TEXT("Alias renamed"), Pin->GetStringField(TEXT("alias")), FString(TEXT("new_name")));
	TestEqual(TEXT("Member renamed"), Pin->GetStringField(TEXT("member")), FString(TEXT("NewName")));
	return TestTrue(TEXT("Stable pin after reopen and rename"), !Identity.IsEmpty() && Pin->GetStringField(TEXT("id")) == Identity);
}
#endif
