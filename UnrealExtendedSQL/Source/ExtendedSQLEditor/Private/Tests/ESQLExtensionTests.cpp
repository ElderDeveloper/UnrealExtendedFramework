// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_PROBE

#include "ESQLWorkbench.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Layout/Children.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLExtensionTest, "UnrealExtendedSQL.Editor.ProjectExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLExtensionTest::RunTest(const FString& Parameters)
{
	const FName Module(TEXT("ESQLExampleExtensions"));
	auto& Modules = FModuleManager::Get();
	if (!TestTrue(TEXT("Project editor module registered at startup"), Modules.IsModuleLoaded(Module))) return false;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Extension-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Tracked");
	const FString Work = Root / TEXT("Work");
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT
	{
		if (!Modules.IsModuleLoaded(Module)) Modules.LoadModule(Module);
		Files.DeleteDirectory(*Root, false, true);
	};
	for (const TCHAR* Sub : {TEXT("schema"), TEXT("rows"), TEXT("columns")})
		if (!Files.MakeDirectory(*(Source / Sub), true)) return false;
	const auto Save = [&Source](const TCHAR* Relative, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	const auto Declare = [&Save](int32 Version)
	{
		return Save(TEXT("columns/mission.json"), FString::Printf(
			TEXT(R"({"table":"mission","columns":{"reward":{"type":"extension","id":"credits","version":%d}}})"), Version));
	};
	const FString Seed = TEXT("INSERT INTO \"mission\" (\"id\",\"reward\") VALUES ('beacon',120);\n");
	if (!Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"expedition","databases":{"catalog":{"storage":"image","tables":["mission"]}}})"))
		|| !Save(TEXT("schema/mission.sql"), TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY NOT NULL,reward INTEGER NOT NULL) STRICT;\n"))
		|| !Save(TEXT("rows/mission.rows.sql"), Seed)
		|| !Declare(2)) return false;

	TSharedPtr<FJsonObject> Page;
	FString Error;
	const FString Table = TEXT("mission"), Column = TEXT("reward");
	class FUnusedProvider final : public IESQLEditorExtension
	{
	public:
		virtual FString Format(const FJsonObject&) const override { return {}; }
		virtual bool Parse(const FString&, FJsonObject&, FString&) const override { return false; }
		virtual bool Import(const FString&, FJsonObject&, FString&) const override { return false; }
		virtual FString Inspect(const FJsonObject&) const override { return {}; }
		virtual bool Validate(const FJsonObject&, FString&) const override { return false; }
	};
	const auto Duplicate = FESQLExtensions::Register(TEXT("expedition"), TEXT("credits"), 1, MakeShared<FUnusedProvider>(), Error);
	TestTrue(TEXT("Exact duplicate registration rejected"), !Duplicate.IsValid() && Error.Contains(TEXT("Duplicate")));
	if (Duplicate.IsValid()) FESQLExtensions::Unregister(Duplicate);
	const auto Other = FESQLExtensions::Register(TEXT("other"), TEXT("credits"), 2, MakeShared<FUnusedProvider>(), Error);
	TestTrue(TEXT("Second profile can register an independent field"), Other.IsValid());
	ON_SCOPE_EXIT { FESQLExtensions::Unregister(Other); };
	const auto Request = [&Table]
	{
		auto Data = MakeShared<FJsonObject>();
		Data->SetStringField(TEXT("table"), Table);
		return Data;
	};
	TestFalse(TEXT("No fallback to installed v1"), FESQLWorkbench(Source, Root / TEXT("WrongVersion")).Run(TEXT("init"), Request(), Page, Error));
	TestTrue(TEXT("Exact missing version and field reported"), Error.Contains(TEXT("credits")) && Error.Contains(TEXT("v2")) && Error.Contains(TEXT("mission.reward")));
	if (!Declare(1)) return false;

	const FESQLWorkbench Bench(Source, Work);
	const auto Read = [&](const TCHAR* Action, const TCHAR* Expected)
	{
		// Construct a new client each time to verify the durable draft, including its undo history.
		if (!FESQLWorkbench(Source, Work).Run(Action, Request(), Page, Error))
		{
			AddError(FString(Action) + TEXT(" failed. ") + Error);
			return false;
		}
		const auto& Rows = Page->GetArrayField(TEXT("rows"));
		if (!TestTrue(TEXT("One two-column mission"), Rows.Num() == 1 && Rows[0]->AsArray().Num() == 2)) return false;
		const auto& Reward = Rows[0]->AsArray()[1]->AsObject();
		return TestTrue(TEXT("Exact integer amount on disk"), Reward->GetStringField(TEXT("type")) == TEXT("integer")
			&& Reward->GetStringField(TEXT("value")) == Expected);
	};
	if (!Read(TEXT("init"), TEXT("120"))) return false;
	const auto Key = Page->GetArrayField(TEXT("next"));
	const auto Reward = [&] { return Page->GetArrayField(TEXT("rows"))[0]->AsArray()[1]->AsObject(); };
	int32 Applied = 0;
	auto Editor = FESQLExtensions::MakeEditor(Bench, *Page, Table, Column, Key, *Reward(), [&Applied]{ ++Applied; }, [](bool){});
	if (!TestTrue(TEXT("Custom editor and inspector"), Editor.IsValid() && Editor->GetChildren()->Num() == 5)) return false;
	auto* Children = Editor->GetChildren();
	auto Input = StaticCastSharedRef<SEditableTextBox>(Children->GetChildAt(1));
	auto Status = StaticCastSharedRef<STextBlock>(Children->GetChildAt(2));
	auto Apply = StaticCastSharedRef<SButton>(Children->GetChildAt(3));
	TestEqual(TEXT("Custom field formatted"), Input->GetText().ToString(), FString(TEXT("120 cr")));
	TestTrue(TEXT("Inspector received the actual integer"), Status->GetText().ToString().Contains(TEXT("20 spare credits")));
	Input->SetText(FText::FromString(TEXT("150 cr")));
	Apply->SimulateClick();
	if (!TestEqual(TEXT("Field submitted through Slate"), Applied, 1) || !Read(TEXT("page"), TEXT("150"))) return false;
	if (!TestTrue(TEXT("Sheet importer submits a typed edit"),
		FESQLExtensions::ApplyText(Bench, *Page, Table, Column, Key, *Reward(), TEXT("CR:175"), true, Error))) return false;
	if (!Read(TEXT("page"), TEXT("175")) || !Read(TEXT("undo"), TEXT("150")) || !Read(TEXT("redo"), TEXT("175"))) return false;

	auto Raw = Request();
	Raw->SetArrayField(TEXT("key"), Key);
	Raw->SetStringField(TEXT("column"), Column);
	Raw->SetObjectField(TEXT("expected_cell"), Reward());
	auto Bad = MakeShared<FJsonObject>(*Reward());
	Bad->SetStringField(TEXT("value"), TEXT("1000001"));
	Raw->SetObjectField(TEXT("value"), Bad);
	TSharedPtr<FJsonObject> Reply;
	TestFalse(TEXT("Raw edit cannot bypass project validation"), Bench.Run(TEXT("edit"), Raw, Reply, Error));
	TestTrue(TEXT("Validator identified the field"), Error.Contains(TEXT("mission.reward")) && Error.Contains(TEXT("1000000")));
	if (!Read(TEXT("page"), TEXT("175"))) return false;
	if (!Save(TEXT("rows/mission.rows.sql"), Seed + TEXT("INSERT INTO \"mission\" (\"id\",\"reward\") VALUES ('ridge',1000001);\n"))) return false;
	TestFalse(TEXT("Incoming rows also go through the project validator"), Bench.Run(TEXT("preview"), Request(), Reply, Error));
	TestTrue(TEXT("Invalid incoming amount diagnosed"), Error.Contains(TEXT("mission.reward")) && Error.Contains(TEXT("1000000")));
	if (!Save(TEXT("rows/mission.rows.sql"), Seed)) return false;
	if (!TestTrue(TEXT("Module unload succeeded"), Modules.UnloadModule(Module))) return false;
	TestFalse(TEXT("Module absent"), Modules.IsModuleLoaded(Module));
	Apply->SimulateClick();
	TestTrue(TEXT("Open inspector resolves again after unload"), Applied == 1 && Status->GetText().ToString().Contains(TEXT("Missing project extension")));
	TestFalse(TEXT("Reopening fails when the field is unavailable"), Bench.Run(TEXT("page"), Request(), Reply, Error));
	TestTrue(TEXT("Missing module identifies exact type and field"), Error.Contains(TEXT("credits")) && Error.Contains(TEXT("v1")) && Error.Contains(TEXT("mission.reward")));
	TestFalse(TEXT("Missing rule blocks publishing before checkout"), Bench.Run(TEXT("sync"), Request(), Reply, Error));
	TestTrue(TEXT("Sync reports the missing rule"), Error.Contains(TEXT("Missing project extension")));
	if (!TestTrue(TEXT("Project module reload succeeded"), Modules.LoadModule(Module) != nullptr)) return false;
	if (!Read(TEXT("page"), TEXT("175"))) return false;
	return TestTrue(TEXT("Publication candidate validates after reload"), Bench.Run(TEXT("preview"), Request(), Reply, Error));
}

#endif
