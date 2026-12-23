// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPlayInspector.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_PROBE
#include "ESQLPIE.h"
#include "ESQLSlateTest.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLInspectorTest, "UnrealExtendedSQL.Editor.PlayInspector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLInspectorTest::RunTest(const FString&)
{
	using ESQL::Authoring::FindControl;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Inspect-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };

	const auto Widget = ESQL::MakePlayInspector();
	const auto Click = [&](const TCHAR* Caption)
	{
		auto Button = StaticCastSharedPtr<SButton>(FindControl(Widget, TEXT("SButton"), Caption));
		if (!TestTrue(FString(TEXT("Button available ")) + Caption, Button.IsValid())) return false;
		Button->SimulateClick();
		return true;
	};
	auto Input = StaticCastSharedPtr<SEditableTextBox>(FindControl(Widget, TEXT("SEditableTextBox")));
	if (!Input || !Click(TEXT("Refresh sessions and costs"))) return false;
	for (int32 I = 0; I < 2; ++I)
	{
		const FString Path = Root / (I ? TEXT("b.db") : TEXT("a.db"));
		FESQLProfile Profile;
		Profile.Id = TEXT("inspection");
		Profile.InitialSchema = FString::Printf(
			TEXT("CREATE TABLE esql_meta(id INTEGER PRIMARY KEY,profile TEXT,world_id TEXT,revision INTEGER) STRICT;")
			TEXT("INSERT INTO esql_meta VALUES(1,'inspection','test_world',%d);")
			TEXT("CREATE TABLE stamp_%d(id INTEGER PRIMARY KEY) STRICT;"), I + 7, I);
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Create test save"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
		FESQLPlayInfo Info;
		TestFalse(TEXT("A standalone session is not exposed as a PIE world"), FESQLPIE::Describe(*Session, Info));
		bool bCopied = false;
		Session->CopyTo(Path, [&](FESQLResult Result){ bCopied = Result.IsSuccess(); });
		Session->Close();
		if (!TestTrue(TEXT("Save created"), bCopied)) return false;
		TArray<uint8> Before, After;
		if (!FFileHelper::LoadFileToArray(Before, *Path)) return false;
		Input->SetText(FText::FromString(Path));
		if (!Click(I ? TEXT("Load save B") : TEXT("Load save A"))) return false;
		TSharedPtr<FESQLInspection> View;
		if (!TestTrue(TEXT("Open a private snapshot"), FESQLInspection::OpenSave(Path, View).IsSuccess())) return false;
		TestTrue(TEXT("Identity and revision read from save"), View->GetInfo().Source.Contains(TEXT("test_world")) &&
			View->GetInfo().Revision == I + 7);
		FESQLStatement Denied;
		Denied.Sql = TEXT("DROP TABLE esql_meta");
		TestFalse(TEXT("Read only"), View->Read(Denied).IsSuccess());
		TestTrue(TEXT("Original save untouched"), FFileHelper::LoadFileToArray(After, *Path) && Before == After);
	}
	if (!Click(TEXT("Read and compare"))) return false;
	TestTrue(TEXT("One different table name"), FindControl(Widget, TEXT("STextBlock"), TEXT("Different row positions · 1")).IsValid());
	TestTrue(TEXT("Both ordered results shown"), FindControl(Widget, TEXT("STextBlock"), TEXT("A 2 · 'stamp_0'")).IsValid() &&
		FindControl(Widget, TEXT("STextBlock"), TEXT("B 2 · 'stamp_1'")).IsValid());
	return !HasAnyErrors();
}
#endif
