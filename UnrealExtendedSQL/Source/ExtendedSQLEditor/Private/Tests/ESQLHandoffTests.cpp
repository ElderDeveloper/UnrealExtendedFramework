// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorkbench.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLCheckout.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLHandoffTest, "UnrealExtendedSQL.Editor.ExternalHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLHandoffTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-External-") + FGuid::NewGuid().ToString());
	const FString Source = Root / TEXT("Source");
	const FString Work = Root / TEXT("Local");
	const FString Rows = Source / TEXT("rows/mission.rows.sql");
	const FString DBPath = Work / TEXT("work.db");
	const FString WalPath = DBPath + TEXT("-wal");
	IPlatformFile& FS = FPlatformFileManager::Get().GetPlatformFile();
	if (FS.DirectoryExists(*Root) || !FS.CreateDirectory(*Root)) return false;
	ON_SCOPE_EXIT { if (FS.FileExists(*Rows)) FS.SetReadOnly(*Rows, false); FS.DeleteDirectoryRecursively(*Root); };
	const auto Save = [](const FString& Path, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	const FString Original = TEXT("INSERT INTO \"mission\" (\"id\",\"title\",\"reward\") VALUES ('beacon','Light',120);\n");
	if (!FS.CreateDirectoryTree(*(Source / TEXT("schema"))) || !FS.CreateDirectoryTree(*(Source / TEXT("rows"))) ||
		!Save(Source / TEXT("profile.json"), TEXT(R"({"format":1,"id":"expedition","databases":{"catalog":{"storage":"image","tables":["mission"]}}})")) ||
		!Save(Source / TEXT("schema/mission.sql"), TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY NOT NULL,title TEXT NOT NULL,reward INTEGER NOT NULL) STRICT;\n")) ||
		!Save(Rows, Original)) return false;
	FESQLWorkbench Bench(Source, Work);
	TSharedPtr<FJsonObject> Result;
	FString Error;
	auto Run = [&](const TCHAR* Action)
	{
		if (Bench.Run(Action, MakeShared<FJsonObject>(), Result, Error)) return true;
		AddError(FString(Action) + TEXT(" failed. ") + Error);
		return false;
	};
	if (!Run(TEXT("init")) || !Run(TEXT("handoff"))) return false;
	sqlite3* Db = nullptr;
	ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
	if (sqlite3_open_v2(TCHAR_TO_UTF8(*DBPath), &Db, SQLITE_OPEN_READWRITE, "esql-fs") != SQLITE_OK) return false;
	TestFalse(TEXT("Handoff refuses a second owner"), Bench.Run(TEXT("preview"), MakeShared<FJsonObject>(), Result, Error));
	if (sqlite3_db_config(Db, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, nullptr) != SQLITE_OK ||
		sqlite3_exec(Db, "PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=WAL; UPDATE mission SET reward=150;",
			nullptr, nullptr, nullptr) != SQLITE_OK || sqlite3_close(Db) != SQLITE_OK) return false;
	Db = nullptr;
	TArray<uint8> Before, After;
	if (!TestTrue(TEXT("Committed changes remain in WAL"), FFileHelper::LoadFileToArray(Before, *WalPath) && Before.Num() > 32)) return false;
	if (!Save(Rows, Original.Replace(TEXT("Light"), TEXT("Ignite"))) || !Run(TEXT("preview"))) return false;
	TestTrue(TEXT("Recovered private WAL and reconciled tracked title"), Result->GetStringField(TEXT("sql")).Contains(TEXT("150"))
		&& Result->GetArrayField(TEXT("conflicts")).IsEmpty());
	TestTrue(TEXT("Original WAL untouched"), FFileHelper::LoadFileToArray(After, *WalPath) && Before == After);
	if (!FS.SetReadOnly(*Rows, true)) return false;
	TestFalse(TEXT("Checkout refusal prevents writes"), Bench.Run(TEXT("sync"), MakeShared<FJsonObject>(), Result, Error));
	TestTrue(TEXT("WAL preserved on checkout failure"), FFileHelper::LoadFileToArray(After, *WalPath) && Before == After);
	if (!FS.SetReadOnly(*Rows, false) || !Run(TEXT("sync"))) return false;
	FString Text;
	TestTrue(TEXT("Independent edits survive publication"), FFileHelper::LoadFileToString(Text, *Rows)
		&& Text.Contains(TEXT("'Ignite',150")) && !FS.FileExists(*WalPath));
	if (!Run(TEXT("preview"))) return false;
	TestTrue(TEXT("New base matches both sides"), Result->GetArrayField(TEXT("files")).IsEmpty()
		&& Result->GetStringField(TEXT("sql")).IsEmpty());
	return true;
}
#endif
