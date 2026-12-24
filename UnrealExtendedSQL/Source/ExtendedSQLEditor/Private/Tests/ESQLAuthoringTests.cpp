// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAuthoring.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Json/EFJsonLibrary.h"
#include "ESQLSlateTest.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "SESQLWorkbench.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLAuthoringTest, "UnrealExtendedSQL.Editor.DeliveryDraft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLAuthoringTest::RunTest(const FString&)
{
	using ESQL::Authoring::FindControl;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Delivery-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Tracked"), Work = Root / TEXT("Work");
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	for (const TCHAR* Dir : {TEXT("schema"), TEXT("rows"), TEXT("views")})
		if (!Files.MakeDirectory(*(Source / Dir), true)) return false;
	const auto Save = [&](const TCHAR* Name, const FString& Value)
	{
		return FFileHelper::SaveStringToFile(Value, *(Source / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	const FString View = TEXT("-- Manual statement\nCREATE VIEW names AS SELECT id FROM mission;\n");
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"draft_probe","databases":{"catalog":{"storage":"image","tables":["mission"]}}})"))
		|| !Save(TEXT("schema/mission.sql"), TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY NOT NULL) STRICT;\n"))
		|| !Save(TEXT("views/names.sql"), View)
		|| !Save(TEXT("rows/mission.rows.sql"), TEXT("INSERT INTO \"mission\" (\"id\") VALUES ('beacon');\n"))) return false;

	TSharedPtr<FJsonObject> Reply;
	const auto Run = [&](const TCHAR* Name, const TCHAR* Json, const FString& Reviewed = {})
	{
		FEFJsonObject Request;
		if (!UEFJsonLibrary::ParseJsonObject(Json, Request)) return false;
		if (!Reviewed.IsEmpty()) Request.Object->SetStringField(TEXT("expected_revision"), Reviewed);
		FString Error;
		if (FESQLWorkbench(Source, Work).Run(Name, Request.Object.ToSharedRef(), Reply, Error)) return true;
		AddError(FString(Name) + TEXT(" failed. ") + Error);
		return false;
	};
	const TCHAR* Design = TEXT(R"({"design":{"table":"delivery","columns":[
		{"name":"id","type":"TEXT"},{"name":"mission_id","type":"TEXT","not_null":true},
		{"name":"quantity","type":"INTEGER","default":{"type":"integer","value":"1"}},
		{"name":"route","type":"TEXT","json":true,"default":{"type":"text","value":"{\"stop\":[1,2]}"}},
		{"name":"cargo","type":"TEXT","json":true,"default":{"type":"text","value":"[]"}}],
		"keys":["id"],"references":[{"columns":["mission_id"],"table":"mission","target":["id"]}]}})");
	const TCHAR* Insert = TEXT(R"({"table":"delivery","columns":["id","mission_id"],"insert":true,"rows":[
		[{"type":"text","value":"a"},{"type":"text","value":"beacon"}],
		[{"type":"text","value":"b"},{"type":"text","value":"beacon"}]]})");
	const TCHAR* Page = TEXT(R"({"table":"delivery"})");
	if (!Run(TEXT("init"), TEXT("{}")) || !Run(TEXT("schema_preview"), Design)) return false;
	const FString Review = Reply->GetStringField(TEXT("revision"));
	if (!Run(TEXT("schema_apply"), Design, Review) || !Run(TEXT("import"), Insert)) return false;
	const auto Grid = ESQL::MakeWorkbench(FESQLWorkbench(Source, Work));
	const auto Click = [&](const TCHAR* Label)
	{
		auto Button = StaticCastSharedPtr<SButton>(FindControl(Grid, TEXT("SButton"), Label));
		if (!TestTrue(FString(TEXT("Available button ")) + Label, Button && Button->IsEnabled())) return false;
		Button->SimulateClick();
		return true;
	};
	const auto Type = [&](const TCHAR* Value)
	{
		auto Editor = StaticCastSharedPtr<SMultiLineEditableTextBox>(FindControl(Grid, TEXT("SMultiLineEditableTextBox")));
		if (!TestTrue(TEXT("Active editor"), Editor.IsValid())) return false;
		Editor->SetText(FText::FromString(Value));
		return true;
	};
	if (!Click(TEXT("Schema"))) return false;
	auto Keys = StaticCastSharedPtr<SEditableTextBox>(FindControl(Grid, TEXT("SEditableTextBox")));
	if (!TestTrue(TEXT("Ordered primary key field"), Keys && Keys->GetText().ToString() == TEXT("id"))) return false;
	Keys->SetText(FText::FromString(TEXT("mission_id")));
	if (!Click(TEXT("Rehearse schema"))) return false;
	TestTrue(TEXT("Designer reports duplicate key and withholds apply"),
		FindControl(Grid, TEXT("STextBlock"), TEXT("Duplicate key")).IsValid() &&
		!FindControl(Grid, TEXT("SButton"), TEXT("Apply reviewed schema")));
	Keys->SetText(FText::FromString(TEXT("mission_id, id")));
	if (!Click(TEXT("Rehearse schema")) || !Click(TEXT("Apply reviewed schema"))) return false;
	if (!Run(TEXT("page"), Page) || !TestEqual(TEXT("Composite key applied"), Reply->GetArrayField(TEXT("keys")).Num(), 2)) return false;

	if (!Click(TEXT("{\"stop\"")) || !Click(TEXT("stop    array")) || !Click(TEXT("1    number")) ||
		!Type(TEXT("9")) || !Click(TEXT("Apply value")) || !Click(TEXT("[]")) ||
		!Type(TEXT("[9007199254740993]")) || !Click(TEXT("Apply value"))) return false;
	TestTrue(TEXT("Lossy input stays available for repair"), FindControl(Grid, TEXT("STextBlock"), TEXT("Line 1, column 2: Unsafe JSON integer")).IsValid());
	if (!Type(TEXT("[\"雪\"]")) || !Click(TEXT("Apply value")) || !Run(TEXT("page"), Page)) return false;
	const auto& Edited = Reply->GetArrayField(TEXT("rows"))[0]->AsArray();
	const auto Value = [](const auto& Row, int32 Index){ return Row[Index]->AsObject()->GetStringField(TEXT("value")); };
	TestEqual(TEXT("Tree changed just the nested number"), Value(Edited, 3), FString(TEXT("{\"stop\":[1,9]}")));
	TestEqual(TEXT("Independent raw JSON"), Value(Edited, 4), FString(TEXT("[\"雪\"]")));
	if (!Click(TEXT("[\"雪\"]")) || !Click(TEXT("Paste block here")) || !Type(TEXT("[1]\n[2]")) ||
		!Click(TEXT("Review paste")) || !Click(TEXT("Apply block to draft")) || !Click(TEXT("Undo")) || !Run(TEXT("page"), Page)) return false;
	TestEqual(TEXT("Undo restored both rows"), Value(Reply->GetArrayField(TEXT("rows"))[0]->AsArray(), 4), FString(TEXT("[\"雪\"]")));
	if (!Click(TEXT("Redo")) || !Run(TEXT("preview"), Page)) return false;
	const auto Approved = Reply;
	if (!Run(TEXT("init"), Page)) return false;
	const auto& Rows = Reply->GetArrayField(TEXT("rows"));
	TestTrue(TEXT("Reopened both pasted rows"), Rows.Num() == 2 && Value(Rows[0]->AsArray(), 4) == TEXT("[1]") &&
		Value(Rows[1]->AsArray(), 4) == TEXT("[2]"));
	if (!Run(TEXT("preview"), Page)) return false;
	for (const TCHAR* Name : {TEXT("candidate"), TEXT("candidate_metadata"), TEXT("revision"), TEXT("sql")})
		TestTrue(*FString::Printf(TEXT("Same %s after reopen"), Name),
			FJsonValue::CompareEqual(*Approved->TryGetField(Name), *Reply->TryGetField(Name)));
	if (!Run(TEXT("sync"), Page, Approved->GetStringField(TEXT("revision")))) return false;
	FString Kept;
	TestTrue(TEXT("Unchanged manual view"), FFileHelper::LoadFileToString(Kept, *(Source / TEXT("views/names.sql"))) && Kept == View);
	if (!Run(TEXT("preview"), Page)) return false;
	return TestTrue(TEXT("Published state matches preview without a further diff"), Reply->GetArrayField(TEXT("files")).IsEmpty() &&
		FJsonValue::CompareEqual(*Approved->TryGetField(TEXT("candidate")), *Reply->TryGetField(TEXT("candidate"))));
}
#endif
