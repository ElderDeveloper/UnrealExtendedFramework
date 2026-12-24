// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorkbench.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLDataTable.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace
{
	/** A small authoring project in a private folder. */
	struct FToolStressProject
	{
		const FString Root = FPaths::Combine(FPaths::ConvertRelativePathToFull(FPlatformProcess::UserTempDir()),
			TEXT("ESQL-Tools-") + FGuid::NewGuid().ToString());

		~FToolStressProject() { IFileManager::Get().DeleteDirectory(*Root, false, true); }

		bool Create(const FString& Source) const
		{
			const auto Save = [&Source](const TCHAR* Relative, const TCHAR* Text)
			{
				return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			};
			return Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"stress","databases":{"catalog":{"storage":"image","tables":["sample"]}}})")) &&
				Save(TEXT("schema/sample.sql"), TEXT("CREATE TABLE sample(id INTEGER PRIMARY KEY,amount REAL NOT NULL) STRICT;\n")) &&
				Save(TEXT("rows/sample.rows.sql"), TEXT("INSERT INTO \"sample\" (\"id\",\"amount\") VALUES (1,1.5);\n"));
		}
	};

	TSharedRef<FJsonObject> ToolStressCell(const TCHAR* Type, const TCHAR* Value)
	{
		auto Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("type"), Type);
		Object->SetStringField(TEXT("value"), Value);
		return Object;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLinkedProjectTest, "UnrealExtendedSQL.Stress.Tools.LinkedProject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressLinkedProjectTest::RunTest(const FString& Parameters)
{
	// Teams open projects through a subst drive, a junction or a mapped share, mostly to keep paths short.
	const FToolStressProject Project;
	const FString Real = Project.Root / TEXT("Real"), Link = Project.Root / TEXT("Link");
	if (!TestTrue(TEXT("Fixture"), Project.Create(Real / TEXT("Database/stress")))) return false;
	FString Native = Link, Target = Real;
	FPaths::MakePlatformFilename(Native);
	FPaths::MakePlatformFilename(Target);
	int32 Code = -1;
	FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *FString::Printf(TEXT("/d /c mklink /J \"%s\" \"%s\""), *Native, *Target), &Code, nullptr, nullptr);
	if (!TestEqual(TEXT("Junction"), Code, 0)) return false;
	// Remove only the junction, never the files behind it.
	ON_SCOPE_EXIT { FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *FString::Printf(TEXT("/d /c rmdir \"%s\""), *Native), &Code, nullptr, nullptr); };

	const FESQLWorkbench Bench(Link / TEXT("Database/stress"), Link / TEXT("Saved/Work"));
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	const auto Run = [&](const TCHAR* Action, TSharedRef<FJsonObject> Request)
	{
		if (Bench.Run(Action, Request, Reply, Error)) return true;
		AddError(FString(Action) + TEXT(" failed. ") + Error);
		return false;
	};
	if (!Run(TEXT("init"), MakeShared<FJsonObject>())) return false;
	auto Edit = MakeShared<FJsonObject>();
	Edit->SetStringField(TEXT("table"), TEXT("sample"));
	Edit->SetArrayField(TEXT("key"), { MakeShared<FJsonValueObject>(ToolStressCell(TEXT("integer"), TEXT("1"))) });
	Edit->SetStringField(TEXT("column"), TEXT("amount"));
	Edit->SetObjectField(TEXT("value"), ToolStressCell(TEXT("real"), TEXT("2.5")));
	if (!Run(TEXT("edit"), Edit) || !Run(TEXT("sync"), MakeShared<FJsonObject>())) return false;
	FString Rows;
	TestTrue(TEXT("The edit reached the source"), FFileHelper::LoadFileToString(Rows, *(Real / TEXT("Database/stress/rows/sample.rows.sql")))
		&& Rows.Contains(TEXT("(1,2.5)")));

	auto Setup = MakeShared<FJsonObject>();
	Setup->SetStringField(TEXT("profile"), TEXT("starter"));
	Setup->SetBoolField(TEXT("durable"), true);
	Setup->SetBoolField(TEXT("preview"), false);
	const bool bCreated = FESQLWorkbench(Link / TEXT("Database/starter"), Link / TEXT("Saved/Starter")).Run(TEXT("setup_project"), Setup, Reply, Error);
	if (!TestTrue(TEXT("New SQL project"), bCreated)) AddError(Error);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDataTableTest, "UnrealExtendedSQL.Stress.Tools.DataTableNegativeZero",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressDataTableTest::RunTest(const FString& Parameters)
{
	const FToolStressProject Project;
	const FString Source = Project.Root / TEXT("Source");
	if (!TestTrue(TEXT("Fixture"), Project.Create(Source))) return false;
	const FESQLWorkbench Bench(Source, Project.Root / TEXT("Work"));
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("table"), TEXT("sample"));
	if (!TestTrue(TEXT("Open"), Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Reply, Error)) ||
		!TestTrue(TEXT("Export"), Bench.Run(TEXT("export"), Request, Reply, Error))) return false;
	TArray<FString> Columns;
	Reply->TryGetStringArrayField(TEXT("columns"), Columns);
	auto* Table = NewObject<UDataTable>();
	if (!TestTrue(TEXT("Data Table"), ESQL::FillDataTable(*Reply, *Table, Error))) return false;
	for (const auto& Row : Table->GetRowMap())
		reinterpret_cast<FESQLExchangeRow*>(Row.Value)->Cells[1].Value = FESQLValue::Real(-0.0);
	auto Import = MakeShared<FJsonObject>(*Request);
	if (!TestTrue(TEXT("Read"), ESQL::ReadDataTable(*Table, Columns, *Import, Error))) return false;
	if (!Bench.Run(TEXT("import"), Import, Reply, Error)) { AddError(TEXT("import failed. ") + Error); return false; }
	const auto Amount = Reply->GetArrayField(TEXT("rows"))[0]->AsArray()[1]->AsObject();
	TestEqual(TEXT("Stored as SQLite stores it"), Amount->GetStringField(TEXT("value")), TEXT("0.0"));
	return true;
}

#endif
