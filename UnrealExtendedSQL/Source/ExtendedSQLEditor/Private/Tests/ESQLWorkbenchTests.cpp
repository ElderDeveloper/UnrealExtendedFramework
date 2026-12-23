// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorkbench.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLDataTable.h"
#include "SESQLWorkbench.h"
#include "Framework/Docking/TabManager.h"
#include "Layout/Children.h"
#include "Widgets/SWidget.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

namespace
{
	bool FindGrid(SWidget& Widget, int32 ExpectedSlots)
	{
		FChildren* Children = Widget.GetChildren();
		if (!Children) return false;
		if (Widget.GetType() == TEXT("SGridPanel") && Children->Num() == ExpectedSlots) return true;
		for (int32 I = 0; I < Children->Num(); ++I)
			if (FindGrid(*Children->GetChildAt(I), ExpectedSlots)) return true;
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWorkbenchExchangeTest, "UnrealExtendedSQL.Editor.GridAndExchange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWorkbenchExchangeTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Grid-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Tracked");
	const FString Work = Root / TEXT("Work");
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	if (!Files.MakeDirectory(*(Source / TEXT("schema")), true) || !Files.MakeDirectory(*(Source / TEXT("rows")), true)) return false;
	const auto Save = [&Source](const TCHAR* Relative, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"example","databases":{"catalog":{"storage":"image","tables":["sample"]}}})")) ||
		!Save(TEXT("schema/sample.sql"), TEXT("CREATE TABLE sample(a TEXT NOT NULL,b TEXT NOT NULL,n INTEGER,v TEXT,p BLOB,r REAL,s TEXT,PRIMARY KEY(a,b)) STRICT;\n")) ||
		!Save(TEXT("rows/sample.rows.sql"),
			TEXT("INSERT INTO \"sample\" (\"a\",\"b\",\"n\",\"v\",\"p\",\"r\",\"s\") VALUES ('a','b|c',9223372036854775807,NULL,X'0001FF',1.25,'');\n")
			TEXT("INSERT INTO \"sample\" (\"a\",\"b\",\"n\",\"v\",\"p\",\"r\",\"s\") VALUES ('a|b','c',-9223372036854775808,'',X'',2.5,'');\n"))) return false;

	const FESQLWorkbench Bench(Source, Work);
	FString Error;
	TSharedPtr<FJsonObject> Response;
	const auto Request = []
	{
		auto Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("table"), TEXT("sample"));
		return Object;
	};
	const auto Run = [&](const TCHAR* Action, TSharedRef<FJsonObject> Data)
	{
		if (Bench.Run(Action, Data, Response, Error)) return true;
		AddError(FString(Action) + TEXT(" failed. ") + Error);
		return false;
	};
	auto Page = Request();
	Page->SetNumberField(TEXT("limit"), 1);
	if (!Run(TEXT("init"), Page)) return false;
	if (!TestTrue(TEXT("One row, two key components"), Response->GetBoolField(TEXT("more"))
		&& Response->GetArrayField(TEXT("next")).Num() == 2 && Response->GetArrayField(TEXT("rows")).Num() == 1)) return false;
	auto FirstKey = Response->GetArrayField(TEXT("next"));
	Page->SetArrayField(TEXT("after"), FirstKey);
	if (!Run(TEXT("page"), Page)) return false;
	if (!TestTrue(TEXT("Cursor uses tuple boundaries"), !Response->GetBoolField(TEXT("more"))
		&& Response->GetArrayField(TEXT("rows")).Num() == 1
		&& Response->GetArrayField(TEXT("next"))[0]->AsObject()->GetStringField(TEXT("value")) == TEXT("a|b"))) return false;
	const FString Mixed = TEXT("O'Brien, \"İstanbul\"\r\n雪");
	auto Value = MakeShared<FJsonObject>();
	Value->SetStringField(TEXT("type"), TEXT("text"));
	Value->SetStringField(TEXT("value"), Mixed);
	auto Edit = Request();
	Edit->SetArrayField(TEXT("key"), Response->GetArrayField(TEXT("next")));
	Edit->SetStringField(TEXT("column"), TEXT("v"));
	Edit->SetObjectField(TEXT("value"), Value);
	if (!Run(TEXT("edit"), Edit)) return false;
	TestTrue(TEXT("Draft script escapes quotes and CRLF"), Response->GetStringField(TEXT("sql")).Contains(TEXT("O''Brien"))
		&& Response->GetStringField(TEXT("sql")).Contains(TEXT("char(13)")));
	if (!Run(TEXT("handoff"), Request())) return false;
	TestTrue(TEXT("Draft retained after all handles close"), Response->GetBoolField(TEXT("draft"))
		&& FPaths::FileExists(Response->GetStringField(TEXT("path"))));
	TestTrue(TEXT("Tools tab registered"), FGlobalTabmanager::Get()->HasTabSpawner(TEXT("ExtendedSQLWorkbench")));
	const TSharedRef<SWidget> Widget = ESQL::MakeWorkbench(Bench);
	TestTrue(TEXT("Reopened Slate grid includes seven headers and two rows"), FindGrid(*Widget, 21));
	if (!Run(TEXT("preview"), Request())) return false;
	TestTrue(TEXT("Proposed SQL includes local edit"), Response->GetStringField(TEXT("sql")).Contains(TEXT("UPDATE")));

	if (!Run(TEXT("export"), Request())) return false;
	const auto Export = Response;
	TArray<FString> Columns;
	if (!Export->TryGetStringArrayField(TEXT("columns"), Columns)) return false;
	auto* Table = NewObject<UDataTable>();
	const bool bFilled = ESQL::FillDataTable(*Export, *Table, Error);
	if (!TestTrue(TEXT("Constructed Unreal Data Table"), bFilled)) { AddError(Error); return false; }
	auto Names = Table->GetRowNames();
	Names.Sort(FNameLexicalLess());
	if (!TestEqual(TEXT("Both composite keys remain distinct"), Names.Num(), 2)) return false;
	auto* First = Table->FindRow<FESQLExchangeRow>(Names[0], TEXT("Exchange"));
	auto* Second = Table->FindRow<FESQLExchangeRow>(Names[1], TEXT("Exchange"));
	if (!First || !Second || First->Cells.Num() != 7 || Second->Cells.Num() != 7) return false;
	TestTrue(TEXT("Empty text remains distinct"), First->Cells[6].Value.Type == EESQLType::Text && First->Cells[6].Value.TextValue.IsEmpty());
	TestTrue(TEXT("Full signed range"), First->Cells[2].Value.IntegerValue == MAX_int64 && Second->Cells[2].Value.IntegerValue == MIN_int64);
	TestTrue(TEXT("NULL and Unicode including CRLF"), First->Cells[3].Value.Type == EESQLType::Null && Second->Cells[3].Value.TextValue == Mixed);
	TestTrue(TEXT("Binary data"), First->Cells[4].Value.BlobValue == TArray<uint8>({0, 1, 255})
		&& Second->Cells[4].Value.Type == EESQLType::Blob && Second->Cells[4].Value.BlobValue.IsEmpty());
	TestTrue(TEXT("Real values"), First->Cells[5].Value.RealValue == 1.25 && Second->Cells[5].Value.RealValue == 2.5);
	auto Import = Request();
	if (!ESQL::ReadDataTable(*Table, Columns, *Import, Error)) { AddError(Error); return false; }
	const auto Verify = [&](const FJsonObject& Actual)
	{
		const auto& ExpectedRows = Export->GetArrayField(TEXT("rows"));
		const auto& Rows = Actual.GetArrayField(TEXT("rows"));
		if (Rows.Num() != ExpectedRows.Num()) return false;
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const auto& Cells = Rows[I]->AsArray();
			const auto& Expected = ExpectedRows[I]->AsArray();
			if (Cells.Num() != Expected.Num()) return false;
			for (int32 J = 0; J < Cells.Num(); ++J)
			{
				for (const TCHAR* Key : {TEXT("type"), TEXT("value")})
					if (Cells[J]->AsObject()->GetStringField(Key) != Expected[J]->AsObject()->GetStringField(Key)) return false;
			}
		}
		return true;
	};
	if (!Run(TEXT("discard"), Request()) || !Run(TEXT("page"), Request())) return false;
	const auto Empty = Response->GetArrayField(TEXT("rows"))[1]->AsArray()[3]->AsObject();
	TestTrue(TEXT("Unchanged database kept empty text"), Empty->GetStringField(TEXT("type")) == TEXT("text")
		&& Empty->GetStringField(TEXT("value")).IsEmpty());
	if (!Run(TEXT("import"), Import)) return false;
	TestTrue(TEXT("Data Table recreated the draft"), Verify(*Response));
	for (const TCHAR* Format : {TEXT("csv"), TEXT("json")})
	{
		auto File = Request();
		File->SetStringField(TEXT("format"), Format);
		File->SetStringField(TEXT("path"), Root / (FString(TEXT("rows.")) + Format));
		if (!Run(TEXT("export"), File)) return false;
		// Import to an independent workspace so a retained exchange base cannot mask a lost value.
		const FESQLWorkbench Other(Source, Root / Format);
		if (!Other.Run(TEXT("init"), Request(), Response, Error) || !Other.Run(TEXT("import"), File, Response, Error))
		{
			AddError(Error);
			return false;
		}
		TestTrue(FString(Format) + TEXT(" preserves typed values"), Verify(*Response));
	}
	return true;
}
#endif
