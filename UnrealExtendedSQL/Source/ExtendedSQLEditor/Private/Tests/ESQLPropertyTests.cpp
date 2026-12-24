// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPropertyData.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "ESQLReferenceFixture.h"
#include "HAL/FileManager.h"
#include "IDetailsView.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "NodeFactory.h"
#include "PropertyEditorModule.h"
#include "SGraphPin.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPropertyTest, "UnrealExtendedSQL.Editor.UnrealProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLPropertyTest::RunTest(const FString& Parameters)
{
	using namespace ESQL::Properties;
	const FString Unique = TEXT("ESQLProp") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), Unique);
	const FString Source = Root / TEXT("Source");
	const FESQLWorkbench Bench(Source, Root / TEXT("Work"));
	IFileManager& FS = IFileManager::Get();
	if (FS.DirectoryExists(*Root) || !FS.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { FS.DeleteDirectory(*Root, false, true); };
	for (const TCHAR* Directory : { TEXT("schema"), TEXT("rows"), TEXT("columns") })
		if (!FS.MakeDirectory(*(Source / Directory), true)) return false;

	const FString Original = TEXT("/Game/") + Unique;
	const FString Moved = Original + TEXT("Moved");
	auto* Fixture = NewObject<UESQLReferenceFixture>(CreatePackage(*Original), *Unique, RF_Public | RF_Standalone);
	Fixture->Item.Profile = TEXT("prop_fixture");
	Fixture->Item.Table = TEXT("sample");
	Fixture->Item.Key = TEXT("Az|É");
	Fixture->Item.bHasKey = true;
	FESQLRowRef RoundTrip;
	TestTrue(TEXT("Pin and Details serialization preserves exact text"),
		ReadReference(ExportReference(Fixture->Item), RoundTrip) && Exact(RoundTrip.Key, Fixture->Item.Key));
	const auto TypedKey = [](const FString& Type, const FString& Value)
	{
		const auto Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("type"), Type);
		Entry->SetStringField(TEXT("value"), Value);
		return RowKey({MakeShared<FJsonValueObject>(Entry)});
	};
	const FString EncodedNumber = TypedKey(TEXT("integer"), TEXT("123"));
	TestFalse(TEXT("Text matching a tuple encoding remains distinct"),
		Exact(EncodedNumber, TypedKey(TEXT("text"), EncodedNumber)));
	FAssetRegistryModule::AssetCreated(Fixture);
	ON_SCOPE_EXIT
	{
		FAssetRegistryModule::AssetDeleted(Fixture);
		Fixture->ClearFlags(RF_Public | RF_Standalone);
		Fixture->MarkAsGarbage();
	};
	const FString OldPath = Fixture->GetPathName();
	const auto Save = [&Source](const TCHAR* Relative, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	const FString Insert = TEXT("INSERT INTO \"sample\" (\"id\",\"title\",\"icon\",\"marker\",\"channel\",\"kind\",\"parent\") VALUES ('Az|É','First','") +
		OldPath + TEXT("','/Script/Engine.Actor','ECC_WorldStatic','Extended.SQL.Ready','Az|É');\n");
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"prop_fixture","databases":{"catalog":{"storage":"image","tables":["sample"]}}})")) ||
		!Save(TEXT("schema/sample.sql"), TEXT("CREATE TABLE sample(id TEXT NOT NULL PRIMARY KEY,title TEXT,icon TEXT,marker TEXT,channel TEXT,kind TEXT,parent TEXT REFERENCES sample(id)) STRICT;\n")) ||
		!Save(TEXT("rows/sample.rows.sql"), Insert) ||
		!Save(TEXT("columns/sample.json"), TEXT(R"({"table":"sample","label":"title","columns":{"title":{"type":"localized","namespace":"ESQLFixture"},"icon":{"type":"asset","class":"/Script/CoreUObject.Object"},"marker":{"type":"class","base":"/Script/Engine.Actor"},"channel":{"type":"enum","enum":"/Script/Engine.ECollisionChannel"},"kind":{"type":"tag","root":"Extended.SQL"}}})"))) return false;

	WithIsolatedWorkbenches([&]
	{
		FString Error;
		FDocument Page;
		if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		ESQL::TrackWorkbench(Bench, *Page);
		auto Data = Lookup(TEXT("prop_fixture"), Error);
		if (!Data) { AddError(Error); return; }
		const auto* Table = Data->Tables.Find(TEXT("sample"));
		if (!TestNotNull(TEXT("Active profile table"), Table)) return;
		const auto Choices = Table->Choices();
		if (!TestEqual(TEXT("One saved picker choice"), Choices.Num(), 1)) return;
		TestTrue(TEXT("Label and exact text ID"), Exact(Choices[0].Value, Fixture->Item.Key) &&
			Choices[0].Title.Contains(TEXT("First")) && !Choices[0].bDraft);
		const auto DraftPage = MakeShared<FJsonObject>(*Table->Page);
		DraftPage->SetArrayField(TEXT("saved_keys"), {});
		TestTrue(TEXT("Unsaved key marked as draft"), FTable(DraftPage).Choices()[0].bDraft);

		TSet<FName> Packages;
		if (!ESQL::ValidateProperties(Bench, Error, &Packages)) { AddError(Error); return; }
		TestTrue(TEXT("Cook package collected from registry"), Packages.Contains(FName(*Original)));
		const auto& Row = Page->GetArrayField(TEXT("rows"))[0]->AsArray();
		for (int32 Index = 1; Index < Table->Columns.Num(); ++Index)
			TestTrue(*Table->Columns[Index], ESQL::MakePropertyEditor(Bench, TEXT("sample"), Table->Columns[Index],
				Choices[0].Cells, *Row[Index]->AsObject(), []{}).IsValid());

		auto& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		const auto Details = PropertyModule.CreateDetailView(FDetailsViewArgs());
		Details->SetObject(Fixture);
		TestTrue(TEXT("Details leaves original key intact"), Exact(Fixture->Item.Key, Choices[0].Value));
		UEdGraph* Graph = NewObject<UEdGraph>();
		Graph->Schema = UEdGraphSchema_K2::StaticClass();
		UEdGraphNode* Node = NewObject<UEdGraphNode>(Graph);
		UEdGraphPin* Pin = Node->CreatePin(EGPD_Input, UEdGraphSchema_K2::PC_Struct, FESQLRowRef::StaticStruct(), TEXT("Mission"));
		RoundTrip.Key = TEXT("deleted_key");
		const FString SavedDefault = ExportReference(RoundTrip);
		Pin->DefaultValue = SavedDefault;
		const auto Widget = FNodeFactory::CreatePinWidget(Pin);
		TestTrue(TEXT("Blueprint row factory preserves missing pin default"), Widget && Widget->GetType() == TEXT("SRowPin")
			&& Exact(Pin->DefaultValue, SavedDefault));

		TestTrue(TEXT("Saved literal references indexed"), FindReferences(Fixture->Item).Contains(OldPath));
		RoundTrip.Key = TEXT("az|É");
		TestFalse(TEXT("Case-distinct IDs do not alias"), FindReferences(RoundTrip).Contains(OldPath));
		const FString NewName = Unique + TEXT("Moved");
		if (!TestTrue(TEXT("Rename isolated fixture"), Fixture->Rename(*NewName, CreatePackage(*Moved),
			REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty))) return;
		FAssetRegistryModule::AssetRenamed(Fixture, OldPath);
		const FString NewPath = Fixture->GetPathName();
		const auto Found = FindReferences(Fixture->Item);
		TestTrue(TEXT("Registry reference follows asset move"), Found.Contains(NewPath) && !Found.Contains(OldPath));
		if (!Bench.Run(TEXT("page"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return; }
		TestTrue(TEXT("Asset move repairs only draft"), Page->GetBoolField(TEXT("draft")) &&
			Exact(Read(*Page->GetArrayField(TEXT("rows"))[0]->AsArray()[2]->AsObject(), TEXT("value")), NewPath));
		FString Unchanged;
		TestTrue(TEXT("SQL untouched until publish"), FFileHelper::LoadFileToString(Unchanged, *(Source / TEXT("rows/sample.rows.sql"))) &&
			Exact(Insert, Unchanged));

		FDocument Preview;
		if (!Bench.Run(TEXT("preview"), MakeShared<FJsonObject>(), Preview, Error)) { AddError(Error); return; }
		if (!ESQL::ValidateProperties(Bench, Error, nullptr, Preview.Get())) { AddError(Error); return; }
		const auto& Proposed = Preview->GetObjectField(TEXT("candidate"))->GetObjectField(TEXT("tables"))
			->GetObjectField(TEXT("sample"))->GetArrayField(TEXT("rows"))[0]->AsArray();
		const auto Reject = [&](int32 Column, const FString& Bad)
		{
			const auto Field = Proposed[Column]->AsObject();
			const FString Value = Read(*Field, TEXT("value"));
			Field->SetStringField(TEXT("value"), Bad);
			TestFalse(*FString::Printf(TEXT("Reject invalid %s"), *Table->Columns[Column]),
				ESQL::ValidateProperties(Bench, Error, nullptr, Preview.Get()));
			TestTrue(TEXT("Diagnostic includes column and key"),
				Error.Contains(TEXT("sample.") + Table->Columns[Column]) && Error.Contains(Fixture->Item.Key));
			Field->SetStringField(TEXT("value"), Value);
		};
		Reject(2, OldPath);
		Reject(3, TEXT("/Script/CoreUObject.Object"));
		Reject(4, TEXT("0"));
		Reject(5, TEXT("Extended.SQL.MissingTag"));
		Preview->GetObjectField(TEXT("candidate_metadata"))->GetObjectField(TEXT("sample"))
			->GetObjectField(TEXT("columns"))->GetObjectField(TEXT("title"))->RemoveField(TEXT("namespace"));
		TestFalse(TEXT("Localization requires a namespace"), ESQL::ValidateProperties(Bench, Error, nullptr, Preview.Get()));
	});
	return !HasAnyErrors();
}

#endif
