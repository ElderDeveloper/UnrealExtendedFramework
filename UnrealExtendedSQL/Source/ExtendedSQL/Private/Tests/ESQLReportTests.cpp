// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPIE.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR && ESQL_WITH_WIN32_VFS

#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReportTest, "UnrealExtendedSQL.Support.Report",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLReportTest::RunTest(const FString& Parameters)
{
	IFileManager& Files = IFileManager::Get();
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Report-") + FGuid::NewGuid().ToString());
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	FString Basic, Full;
	ON_SCOPE_EXIT
	{
		Files.DeleteDirectory(*Root, false, true);
		if (!Basic.IsEmpty()) Files.DeleteDirectory(*Basic, false, true);
		if (!Full.IsEmpty()) Files.DeleteDirectory(*Full, false, true);
	};
	const FString Released = Root / TEXT("private_path_v1.db");
	const FString Changed = Root / TEXT("private_path_v2.db");
	for (const FString& Path : {Released, Changed})
	{
		FESQLProfile Catalog;
		Catalog.Id = TEXT("source");
		Catalog.InitialSchema = FString::Printf(TEXT("CREATE TABLE flags(active INTEGER); INSERT INTO flags VALUES(%d)"),
			Path == Released ? 1 : 0);
		TSharedPtr<FESQLSession> Source;
		if (!TestTrue(TEXT("Create catalog"), FESQLSession::Open(Catalog, Source).IsSuccess())) return false;
		bool bSaved = false;
		Source->CopyTo(Path, [&](FESQLResult Result){ bSaved = Result.IsSuccess(); });
		Source->Close();
		if (!TestTrue(TEXT("Archive the release"), bSaved)) return false;
	}

	FESQLProfile Profile;
	Profile.Id = TEXT("private_profile");
	Profile.InitialSchema = TEXT("CREATE TABLE state(payload TEXT); INSERT INTO state VALUES('private_payload')");
	Profile.CatalogPath = Released;
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("Open world"), FESQLSession::Open(Profile, World).IsSuccess())) return false;

	TestNotNull(TEXT("Local report command"), IConsoleManager::Get().FindConsoleObject(TEXT("ESQL.Report")));
	int32 Refused = 0;
	auto Denied = [&](FESQLResult Result, FString Folder)
	{
		if (Result.Status == EESQLStatus::AccessDenied && Folder.IsEmpty()) ++Refused;
	};
	TestEqual(TEXT("Closed by default"), World->Report(Denied), int64(0));
	bool bConsent = false;
	World->SetReportPolicy([&](EESQLReportSource Source, bool bCopy)
	{
		return Source == EESQLReportSource::Project && (!bCopy || bConsent);
	});
	World->Report(Denied, true);
	World->Report(Denied, false, EESQLReportSource::Console);
	TestEqual(TEXT("No console bypass or implied consent"), Refused, 3);

	const FString Sql = TEXT("SELECT json_extract(state.payload,'$.enabled') AS enabled FROM state, catalog.flags ")
		TEXT("WHERE flags.active = 1 AND length(:secret) > 0");
	const FString Json = TEXT(R"({
		"id":"read_flag","version":1,"mode":"read","cardinality":"many",
		"parameters":[{"id":"in_01","name":"secret","type":"text"}],
		"columns":[{"id":"out_01","alias":"enabled","type":"int64"}]
	})");
	if (!TestTrue(TEXT("Load report fixture"), World->LoadContract(Sql, Json).IsSuccess())) return false;
	for (int32 I = 0; I < 201; ++I) World->ReadNamed(TEXT("private_unknown_name"), {}, {});
	World->ReadFrame(TEXT("private_frame_name"));
	FESQLStatement Raw;
	Raw.Sql = TEXT("SELECT private_sql FROM state");
	World->Read(Raw, {});
	FESQLStatement Query;
	Query.Sql = Sql;
	Query.Parameters.Add(TEXT("secret"), FESQLValue::Text(TEXT("private_parameter")));
	FESQLResult Original;
	World->ReadNamed(TEXT("read_flag"), Query.Parameters, [&](FESQLResult Result){ Original = MoveTemp(Result); });
	if (!TestTrue(TEXT("Drain failures"), World->Suspend().IsSuccess()) ||
		!TestTrue(TEXT("Malformed JSON reached SQLite"), Original.Status == EESQLStatus::Failed && Original.SQLiteCode != 0))
		return false;
	int32 Collects = 0;
	World->OnCollect().AddLambda([&](FESQLCommand&){ ++Collects; });
	const auto Drain = [&]
	{
		const double Deadline = FPlatformTime::Seconds() + 15;
		while (World->NumPending() && FPlatformTime::Seconds() < Deadline)
		{
			World->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		return World->NumPending() == 0;
	};
	World->Report([&](FESQLResult Result, FString Folder){ if (Result.IsSuccess()) Basic = MoveTemp(Folder); });
	if (!TestTrue(TEXT("Default report"), Drain() && !Basic.IsEmpty())) return false;
	TestTrue(TEXT("No implicit copy or collection"), !Files.FileExists(*(Basic / TEXT("world.db"))) && Collects == 0);
	FString Manifest;
	FEFJsonObject Parsed;
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!TestTrue(TEXT("Read structured failures"), FFileHelper::LoadFileToString(Manifest, *(Basic / TEXT("report.json"))) &&
		UEFJsonLibrary::ParseJsonObject(Manifest, Parsed) && Parsed.IsValid() &&
		Parsed.Object->TryGetArrayField(TEXT("errors"), Entries) && Entries->Num() == 200)) return false;
	TestFalse(TEXT("No raw names, SQL, paths, values or private profile"), Manifest.Contains(TEXT("private_")) ||
		Manifest.Contains(TEXT("json_extract")) || Manifest.Contains(Root));
	TestTrue(TEXT("One ring, newest last, named statement and counters intact"),
		Entries->Last()->AsObject()->GetStringField(TEXT("statement")) == TEXT("read_flag") &&
		Entries->Last()->AsObject()->GetStringField(TEXT("code")) == Original.ToEFResult().Code &&
		Parsed.Object->GetNumberField(TEXT("failures")) == 204 && Parsed.Object->GetNumberField(TEXT("reads")) == 3);
	TSharedPtr<FESQLInspection> View;
	TestTrue(TEXT("Diagnostics have no implicit replay"), FESQLInspection::OpenReport(Basic, Released, View).Status ==
		EESQLStatus::AccessDenied && !View);

	bConsent = true;
	World->Report([&](FESQLResult Result, FString Folder){ if (Result.IsSuccess()) Full = MoveTemp(Folder); }, true);
	TestEqual(TEXT("Only one report outstanding"), World->Report({}), int64(0));
	if (!TestTrue(TEXT("Explicit copy with one collection"), Drain() && !Full.IsEmpty() && Collects == 1)) return false;
	World->OnCollect().Clear();
	World->Close();
	World.Reset();
	TestTrue(TEXT("Wrong release rejected"), FESQLInspection::OpenReport(Full, Changed, View).Status ==
		EESQLStatus::SchemaMismatch && !View);
	if (!TestTrue(TEXT("Read-only archived pair"), FESQLInspection::OpenReport(Full, Released, View).IsSuccess())) return false;
	auto Replay = View->Read(Query);
	TestTrue(TEXT("Same failure from manually supplied statement and input"),
		Replay.Status == Original.Status && Replay.SQLiteCode == Original.SQLiteCode);
	Raw.Sql = TEXT("DELETE FROM state");
	TestFalse(TEXT("Read-only world"), View->Read(Raw).IsSuccess());
	Raw.Sql = TEXT("UPDATE catalog.flags SET active=0");
	TestFalse(TEXT("Read-only catalog"), View->Read(Raw).IsSuccess());
	View.Reset();
	TArray<uint8> Bytes;
	const FString Snapshot = Full / TEXT("world.db");
	if (!FFileHelper::LoadFileToArray(Bytes, *Snapshot) || Bytes.IsEmpty()) return false;
	Bytes.Last() ^= 1;
	TestTrue(TEXT("Changed world rejected"), FFileHelper::SaveArrayToFile(Bytes, *Snapshot) &&
		FESQLInspection::OpenReport(Full, Released, View).Status == EESQLStatus::Damaged && !View);

	Profile.Role = EESQLRole::Replica;
	if (!TestTrue(TEXT("Open replica"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	World->SetReportPolicy([](EESQLReportSource, bool){ return true; });
	World->Report(Denied, true);
	TestEqual(TEXT("A policy cannot promote a replica"), Refused, 4);
	World->Close();
	return true;
}

#endif
