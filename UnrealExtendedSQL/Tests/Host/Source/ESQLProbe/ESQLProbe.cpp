// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"

#include "ESQLSession.h"
#include "ESQLAssets.h"
#include "ESQLMapping.h"
#include "ESQLPersistence.h"
#include "ESQLSettings.h"
#include "ESQLSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/SaveGame.h"
#include "ESQLProbeRequest.h"
#include "ESQLExpedition.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"

namespace ESQLProbe
{
bool RunCrashCase(const FString& Directory);
bool RunGenerationCase(const FString& Directory);
bool RunTransferCase(const FString& Directory, int32 Stop);

static FString GetDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ESQLProbe"));
}

static FESQLStatement Statement(FString Sql, int64 ExpectedChanges = -1)
{
	FESQLStatement Result;
	Result.Sql = MoveTemp(Sql);
	Result.ExpectedChanges = ExpectedChanges;
	return Result;
}

static bool IsInteger(const FESQLResult& Result, int64 Expected)
{
	return Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 1
		&& Result.Rows[0][0].Type == EESQLType::Integer && Result.Rows[0][0].IntegerValue == Expected;
}

// This standalone host drives the update point itself. The wait also measures a real
// round trip through the writer without adding the frame time of a rendered level.
FESQLResult Await(FESQLSession& Session, TFunctionRef<void(FESQLSession::FCallback)> Submit,
	double* GameThreadSeconds, double TimeoutSeconds)
{
	FESQLResult Answer;
	int32 Answers = 0;
	bool bGameThread = false;
	const double Start = FPlatformTime::Seconds();
	Submit([&](FESQLResult Value)
	{
		++Answers;
		bGameThread = IsInGameThread();
		Answer = MoveTemp(Value);
	});
	double Active = FPlatformTime::Seconds() - Start;
	const double Deadline = Start + TimeoutSeconds;
	while (!Answers && Session.WaitForProbe(Deadline - FPlatformTime::Seconds()))
	{
		const double BeforeUpdate = FPlatformTime::Seconds();
		Session.Update();
		Active += FPlatformTime::Seconds() - BeforeUpdate;
	}
	if (!Answers)
	{
		Session.Close();
		return FESQLResult::Error(EESQLStatus::TimedOut, TEXT("No completion within the probe deadline"));
	}
	if (Answers != 1 || !bGameThread)
	{
		return FESQLResult::Error(EESQLStatus::Failed, TEXT("Expected exactly one game-thread callback"));
	}
	if (GameThreadSeconds) *GameThreadSeconds = Active;
	return Answer;
}

static FESQLResult Read(FESQLSession& Session, FESQLStatement Query, double* GameThreadSeconds = nullptr)
{
	return Await(Session, [&](FESQLSession::FCallback Done)
	{
		Session.Read(MoveTemp(Query), MoveTemp(Done));
	}, GameThreadSeconds, 5.0);
}

struct FReport
{
	FESQLResult AssetQuery;
	TSharedRef<FJsonObject> Summary = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Checks = MakeShared<FJsonObject>();
	bool bPassed = true;

	bool Expect(bool bCondition, const TCHAR* Name, const FESQLResult* Result = nullptr)
	{
		Checks->SetBoolField(Name, bCondition);
		if (!bCondition && bPassed)
		{
			bPassed = false;
			Summary->SetStringField(TEXT("first_failure"), Name);
			if (Result)
			{
				Summary->SetStringField(TEXT("failure_message"), Result->Message);
				Summary->SetNumberField(TEXT("sqlite_code"), Result->SQLiteCode);
				Summary->SetNumberField(TEXT("status"), static_cast<int32>(Result->Status));
			}
		}
		return bCondition;
	}

	bool Save() const
	{
		Summary->SetBoolField(TEXT("passed"), bPassed);
		Summary->SetBoolField(TEXT("editor_build"), WITH_EDITOR != 0);
		Summary->SetBoolField(TEXT("shipping_build"), UE_BUILD_SHIPPING != 0);
		Summary->SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
		Summary->SetStringField(TEXT("platform"), FPlatformProperties::PlatformName());
		Summary->SetObjectField(TEXT("checks"), Checks);
		FString Output;
		return FJsonSerializer::Serialize(Summary, TJsonWriterFactory<>::Create(&Output))
			&& FFileHelper::SaveStringToFile(Output, *(GetDirectory() / TEXT("Results.json")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
};

static void Exercise(FReport& Report)
{
	const FString Directory = GetDirectory() / FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (!Report.Expect(IFileManager::Get().MakeDirectory(*Directory, true), TEXT("create_user_directory")))
	{
		return;
	}
	const FString Catalog = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Probe/Catalog.db"));
	FESQLProfile Profile;
	Profile.Id = TEXT("probe");
	Profile.Storage = EESQLStorage::Durable;
	Profile.Path = Directory / TEXT("World.db");
	Profile.InitialSchema = TEXT("CREATE TABLE progress(id TEXT PRIMARY KEY, stars INTEGER NOT NULL) STRICT;");
	Profile.CatalogPath = Catalog;
	TSharedPtr<FESQLSession> World;
	FESQLResult Result = FESQLSession::Open(Profile, World);
	if (!Report.Expect(Result.IsSuccess() && World.IsValid(), TEXT("open_world_with_catalog"), &Result))
	{
		return;
	}

	TSharedPtr<FESQLSession> Other;
	auto Existing = Profile;
	Existing.OpenMode = EESQLOpenMode::OpenExisting;
	Existing.InitialSchema.Reset();
	Result = FESQLSession::Open(Existing, Other);
	Report.Expect(Result.Status == EESQLStatus::InUse && !Other, TEXT("refuse_second_owner"), &Result);
	FESQLProfile Memory = Profile;
	Memory.Storage = EESQLStorage::Memory;
	Memory.Path.Reset();
	Memory.InitialSchema.Reset();
	Result = FESQLSession::Open(Memory, Other);
	if (Report.Expect(Result.IsSuccess() && Other.IsValid(), TEXT("shared_catalog_in_memory"), &Result))
	{
		Result = Read(*Other, Statement(TEXT("SELECT reward FROM catalog.mission WHERE id='beacon'")));
		Report.Expect(IsInteger(Result, 120), TEXT("shared_catalog_value"), &Result);
		if (FParse::Param(FCommandLine::Get(), TEXT("ESQLVerifyAssets")))
		{
			auto& Asset = Report.AssetQuery;
			Asset = Read(*Other, Statement(TEXT("SELECT path FROM catalog.release_asset WHERE id='receipt'")));
			const bool bFound = Asset.IsSuccess() && Asset.Rows.Num() == 1 && Asset.Rows[0].Num() == 1 &&
				Asset.Rows[0][0].Type == EESQLType::Text && Asset.Rows[0][0].TextValue.StartsWith(TEXT("/Game/"));
			Report.Expect(bFound, TEXT("sql_only_class_reference"), &Asset);
		}
		Other->Close();
		Other.Reset();
	}
	FESQLCommand Seed;
	Seed.Statements.Add(Statement(TEXT("INSERT INTO progress VALUES ('beacon', 2)"), 1));
	int32 Writes = 0;
	World->Write(Seed, [&Writes](FESQLResult Write) { Writes += Write.IsSuccess() ? 1 : -1; });
	FESQLStatement Join = Statement(TEXT("SELECT reward + stars FROM catalog.mission m JOIN progress p ON m.id=p.id WHERE m.id=:key"));
	Join.Parameters.Add(TEXT("key"), FESQLValue::Text(TEXT("beacon")));
	Result = Read(*World, Join);
	if (!Report.Expect(IsInteger(Result, 122) && Writes == 1, TEXT("prepared_catalog_join"), &Result))
	{
		World->Close();
		return;
	}

	const int64 Before = FDateTime::UtcNow().ToUnixTimestamp();
	Result = Read(*World, Statement(TEXT("SELECT unixepoch(), hex(randomblob(16)) AS first_draw, hex(randomblob(16)) AS second_draw, lower('TITLE'), floor(1.75)")));
	const int64 After = FDateTime::UtcNow().ToUnixTimestamp();
	if (Report.Expect(Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 5, TEXT("runtime_functions"), &Result))
	{
		const auto& Cells = Result.Rows[0];
		Report.Expect(Cells[0].IntegerValue >= Before - 1 && Cells[0].IntegerValue <= After + 1, TEXT("utc_clock"));
		Report.Expect(Cells[1].TextValue.Len() == 32 && Cells[1].TextValue != Cells[2].TextValue, TEXT("random_samples"));
		Report.Expect(Cells[3].TextValue == TEXT("title") && Cells[4].RealValue == 1.0, TEXT("text_math"));
	}

	TArray<double> RoundTrips;
	TArray<double> GameThread;
	for (int32 Sample = 0; Sample < 128; ++Sample)
	{
		double Active = 0;
		const double Start = FPlatformTime::Seconds();
		Result = Read(*World, Join, &Active);
		RoundTrips.Add((FPlatformTime::Seconds() - Start) * 1000000.0);
		GameThread.Add(Active * 1000000.0);
		if (!Report.Expect(IsInteger(Result, 122), TEXT("timed_join"), &Result))
		{
			World->Close();
			return;
		}
	}
	RoundTrips.Sort();
	GameThread.Sort();
	Report.Summary->SetNumberField(TEXT("submit_update_p50_us"), GameThread[63]);
	Report.Summary->SetNumberField(TEXT("submit_update_p95_us"), GameThread[121]);
	Report.Summary->SetNumberField(TEXT("submit_update_p99_us"), GameThread[126]);
	Report.Summary->SetNumberField(TEXT("join_samples"), RoundTrips.Num());
	Report.Summary->SetNumberField(TEXT("join_p50_us"), RoundTrips[63]);
	Report.Summary->SetNumberField(TEXT("join_p95_us"), RoundTrips[121]);
	Report.Summary->SetNumberField(TEXT("join_p99_us"), RoundTrips[126]);
	Report.Summary->SetNumberField(TEXT("join_steps"), Result.Steps);

	const FString Copy = Directory / TEXT("Copy.db");
	int32 Copies = 0;
	World->CopyTo(Copy, [&Copies, &Report](FESQLResult Completion)
	{
		++Copies;
		Report.Expect(Completion.IsSuccess(), TEXT("verified_copy"), &Completion);
	});
	FESQLCommand Award;
	Award.Statements.Add(Statement(TEXT("UPDATE progress SET stars=stars+1 WHERE id='beacon'"), 1));
	World->Write(Award, [&Writes](FESQLResult Completion) { Writes += Completion.IsSuccess() ? 1 : -1; });
	FESQLCommand Reject = Award;
	Reject.Statements.Add(Statement(TEXT("DELETE FROM progress WHERE id='missing'"), 1));
	int32 Refusals = 0;
	World->Write(Reject, [&Refusals](FESQLResult Completion) { Refusals += Completion.Status == EESQLStatus::Refused ? 1 : -1; });
	Result = Read(*World, Join);
	Report.Expect(IsInteger(Result, 123) && Copies == 1 && Writes == 2 && Refusals == 1, TEXT("copy_commit_rollback"), &Result);

	TArray<uint8> Original;
	TArray<uint8> Unchanged;
	Report.Expect(FFileHelper::LoadFileToArray(Original, *Copy) && !Original.IsEmpty(), TEXT("standalone_copy"));
	FESQLProfile Inspect;
	Inspect.Id = TEXT("inspection");
	Inspect.Role = EESQLRole::Inspector;
	Inspect.Storage = EESQLStorage::Image;
	Inspect.OpenMode = EESQLOpenMode::ReadOnly;
	Inspect.Path = Profile.Path;
	Result = FESQLSession::Open(Inspect, Other);
	Report.Expect(Result.Status == EESQLStatus::InUse && !Other, TEXT("busy_inspection_refused"), &Result);
	Inspect.Path = Copy;
	Result = FESQLSession::Open(Inspect, Other);
	if (Report.Expect(Result.IsSuccess() && Other.IsValid(), TEXT("private_snapshot"), &Result))
	{
		Result = Read(*Other, Statement(TEXT("SELECT stars FROM progress WHERE id='beacon'")));
		Report.Expect(IsInteger(Result, 2), TEXT("copy_before_later_commit"), &Result);
		Result = Read(*Other, Statement(TEXT("DELETE FROM progress RETURNING stars")));
		Report.Expect(Result.Status == EESQLStatus::AccessDenied, TEXT("snapshot_read_only"), &Result);
		Other->Close();
		Other.Reset();
	}
	Report.Expect(FFileHelper::LoadFileToArray(Unchanged, *Copy) && Original == Unchanged, TEXT("source_bytes_unchanged"));
	Inspect.Path = Directory / TEXT("Absent.db");
	Result = FESQLSession::Open(Inspect, Other);
	Report.Expect(Result.Status == EESQLStatus::NotFound && !Other && !FPaths::FileExists(Inspect.Path), TEXT("missing_source"), &Result);

	int32 Cancelled = 0;
	const int64 Ticket = World->Read(Statement(TEXT("WITH RECURSIVE t(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM t WHERE n<100000000) SELECT sum(n) FROM t")),
		[&Cancelled](FESQLResult Completion) { Cancelled += Completion.Status == EESQLStatus::Cancelled ? 1 : -1; });
	const bool bCancel = World->Cancel(Ticket);
	World->Write(Award, [&Writes](FESQLResult Completion) { Writes += Completion.IsSuccess() ? 1 : -1; });
	Result = World->Close();
	Report.Expect(bCancel && Cancelled == 1, TEXT("read_cancelled_once"));
	Report.Expect(Result.IsSuccess() && Writes == 3 && World->NumPending() == 0, TEXT("drain_on_close"), &Result);
	World.Reset();
	Result = FESQLSession::Open(Existing, World);
	if (Report.Expect(Result.IsSuccess() && World.IsValid(), TEXT("reopen"), &Result))
	{
		Result = Read(*World, Join);
		Report.Expect(IsInteger(Result, 124), TEXT("persisted_changes"), &Result);
		World->Close();
	}
}

static void Finish(const FReport& Report)
{
	const bool bSaved = Report.Save();
	FPlatformMisc::RequestExitWithStatus(false, bSaved && Report.bPassed ? 0 : 1, TEXT("ESQLProbe"));
}

// Check that a staged profile can carry a player's wallet to another world in a packaged game.
static void ExerciseCampaign(FReport& Report)
{
	UESQLSubsystem* SQL = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (!Context.World() || Context.WorldType != EWorldType::Game) continue;
		auto* Game = Context.World()->GetGameInstance();
		if (Game) SQL = Game->GetSubsystem<UESQLSubsystem>();
		if (SQL) break;
	}
	if (!Report.Expect(SQL != nullptr, TEXT("campaign_owner"))) return;
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("campaign");
	FString Error;
	const auto Check = [&](bool bPassed, const TCHAR* Name)
	{
		if (!bPassed) Report.Summary->SetStringField(TEXT("campaign_error"), Error);
		return Report.Expect(bPassed, Name);
	};
	const FString Slot = TEXT("s") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	if (!Check(SQL->LoadBundleRelease(Plan.ProfileId, Plan.Releases.AddDefaulted_GetRef(), Error), TEXT("campaign_release")) ||
		!Check(SQL->OpenDurableProfile(Plan.ProfileId, Slot, Error), TEXT("campaign_open"))) return;
	const auto Session = SQL->FindSession(Plan.ProfileId);
	const int64 Price = UESQLSettings::GetSQLConfigInteger(SQL, Plan.ProfileId, TEXT("prices.ticket"));
	TArray<FESQLNamedCommand> Calls;
	for (const TCHAR* Id : {TEXT("charge"), TEXT("record_purchase")})
	{
		auto& Call = Calls.AddDefaulted_GetRef();
		Call.Command = Id;
		Call.Inputs.Add(TEXT("amount"), FESQLValue::Integer(Price));
	}
	const auto Result = Await(*Session, [&](FESQLSession::FCallback Reply)
	{
		Session->WriteBatch(MoveTemp(Calls), MoveTemp(Reply));
	});
	const bool bClosed = SQL->CloseProfile(Plan.ProfileId, Error);
	if (!Report.Expect(bClosed && Price == 5 && Result.IsSuccess() && Result.Changes == 2, TEXT("campaign_purchase"), &Result)) return;
	const FString Save = SQL->GetDurableProfilePath(Plan.ProfileId, Slot);
	const FString Travel = Slot + TEXT("_travel");
	const FString Candidate = SQL->GetDurableProfilePath(Plan.ProfileId, Travel);
	const FString Checkpoint = Save + TEXT(".player");
	FESQLPlayerTable Wallet;
	Wallet.Table = TEXT("wallet");
	Wallet.OwnerColumn = TEXT("id");
	Wallet.Columns = {TEXT("credits")};
	FESQLUpgradeReport Upgrade;
	int64 Count = 0;
	if (!Check(UESQLPersistenceLibrary::ExportSQLPlayerProfile(Plan, Save, Checkpoint,
		TEXT("main"), {Wallet}, Count, Error) && Count == 1, TEXT("campaign_export"))) return;
	if (!Check(UESQLPersistenceLibrary::ImportSQLPlayerProfile(Plan, {}, Checkpoint, Candidate,
		TEXT("main"), {Wallet}, Count, Upgrade, Error, true) && Count == 1, TEXT("campaign_import"))) return;
	if (!Check(SQL->OpenDurableProfile(Plan.ProfileId, Travel, Error, false), TEXT("campaign_arrival"))) return;
	const auto* Row = SQL->FindSession(Plan.ProfileId)->FindRow(TEXT("wallet"), FESQLKey({ FESQLValue::Text(TEXT("main")) }));
	Report.Expect(Row && Row->Num() == 2 && (*Row)[1].IntegerValue == 15, TEXT("campaign_balance"));
	SQL->CloseProfile(Plan.ProfileId, Error);
}

static void ExerciseGenerated(FReport& Report)
{
	UESQLSubsystem* SQL = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (!Context.World() || Context.WorldType != EWorldType::Game) continue;
		if (auto* Game = Context.World()->GetGameInstance()) SQL = Game->GetSubsystem<UESQLSubsystem>();
		if (SQL) break;
	}
	if (!Report.Expect(SQL != nullptr, TEXT("generated_owner"))) return;
	const FString Id = TEXT("expedition");
	auto Status = SQL->OpenMemoryProfile(Id);
	if (!Report.Expect(Status.IsSuccess(), TEXT("generated_open"), &Status)) return;
	const auto Session = SQL->FindSession(Id);
	if (!Report.Expect(Session && Session->ConfigureCaches(8), TEXT("generated_caches"))) return;
	FESQLQueryCacheOptions Cache;
	Cache.Policy = EESQLCachePolicy::Session;
	auto Missions = [&](int64 Minimum)
	{
		return Await(*Session, [&](FESQLSession::FCallback Reply)
		{
			Session->ReadCached(TEXT("list_missions"), UESQLRead::BindInteger(TEXT("minimum"), Minimum), Cache, MoveTemp(Reply));
		});
	};
	auto All = Missions(0);
	FString Error;
	TArray<FESQLProbeMission> Rows;
	Report.Expect(All.IsSuccess() && UESQLMapping::ReadMany(UESQLRead::TakeRecords(All), Rows, Error) &&
		Rows.Num() == 2 && Rows[0].MissionId == TEXT("beacon") && Rows[1].Credits == 80, TEXT("generated_mapping"), &All);
	auto Filtered = Missions(100);
	auto Again = Missions(100);
	const auto Stats = Session->GetCacheStats();
	Report.Expect(Filtered.IsSuccess() && Filtered.Rows.Num() == 1 && Again.Rows == Filtered.Rows &&
		Stats.StatementHits == 1 && Stats.ResultHits == 1, TEXT("generated_reuse"), &Filtered);
	Status = Session->LoadContract(TEXT("UPDATE wallet SET credits=credits+1 WHERE id='pilot' RETURNING credits"),
		TEXT(R"({"id":"award","version":1,"mode":"write","parameters":[],"expect_rows":[1],"cardinality":"one",
			"columns":[{"id":"balance","alias":"credits","type":"int64"}]})"));
	if (Report.Expect(Status.IsSuccess(), TEXT("generated_returning_contract"), &Status))
	{
		const auto Award = Await(*Session, [&](FESQLSession::FCallback Reply)
		{
			Session->WriteNamed(TEXT("award"), {}, MoveTemp(Reply));
		});
		Report.Expect(Award.IsSuccess() && Award.Rows.Num() == 1 && Award.Rows[0].Num() == 1 &&
			Award.Rows[0][0] == FESQLValue::Integer(101) && Award.PinIds == TArray<FString>{TEXT("balance")},
			TEXT("generated_returning"), &Award);
	}
	Report.Expect(SQL->CloseProfile(Id, Error), TEXT("generated_close"));
}

static void Run()
{
	auto Report = MakeShared<FReport>();
	Exercise(*Report);
	if (Report->bPassed && FParse::Param(FCommandLine::Get(), TEXT("ESQLVerifyGenerated"))) ExerciseGenerated(*Report);
	if (Report->bPassed && FParse::Param(FCommandLine::Get(), TEXT("ESQLVerifyCampaign"))) ExerciseCampaign(*Report);
	if (!Report->bPassed || !FParse::Param(FCommandLine::Get(), TEXT("ESQLVerifyAssets"))) return Finish(*Report);
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (!Context.World() || Context.WorldType != EWorldType::Game) continue;
		auto* Game = Context.World()->GetGameInstance();
		auto* Resolver = Game ? Game->GetSubsystem<UESQLAssetSubsystem>() : nullptr;
		if (!Resolver) continue;
		FESQLAssetOptions Options;
		Options.bClassReference = true;
		Options.ExpectedClass = USaveGame::StaticClass();
		Options.Scope = TEXT("release");
		// The SQL session has already closed. Exercise the same async path
		// used by a game loading a column from its cooked catalog.
		Resolver->PreloadColumn(Report->AssetQuery, TEXT("path"), Options,
			[Report, Resolver](const TArray<FESQLLoadedAsset>& Fields, const FEFResult& Result)
		{
			Report->Expect(Result.IsSuccess() && Fields.Num() == 1 && Fields[0].AssetClass.Get() &&
				Fields[0].AssetClass->GetPathName() == Report->AssetQuery.Rows[0][0].TextValue &&
				Resolver->FindCached(TEXT("release"), Fields[0].Path) == Fields[0].Object.Get(),
				TEXT("sql_only_class_resolved"));
			Resolver->ReleaseScope(TEXT("release"));
			Finish(*Report);
		});
		return;
	}
	Report->Expect(false, TEXT("asset_resolver_available"));
	Finish(*Report);
}
}

class FESQLProbeModule final : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		int32 TransferStop = -1;
		if (FParse::Param(FCommandLine::Get(), TEXT("ESQLGeneration")))
		{
			FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("ExtendedSQL"));
			const bool bPassed = ESQLProbe::RunGenerationCase(ESQLProbe::GetDirectory());
			FPlatformMisc::RequestExitWithStatus(true, bPassed ? 0 : 1, TEXT("ESQLGeneration"));
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("ESQLTransferVerify")) || FParse::Value(FCommandLine::Get(), TEXT("ESQLTransfer="), TransferStop))
		{
			FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("ExtendedSQL"));
			const bool bPassed = ESQLProbe::RunTransferCase(ESQLProbe::GetDirectory(), TransferStop);
			FPlatformMisc::RequestExitWithStatus(true, bPassed ? 0 : 1, TEXT("ESQLTransfer"));
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("ESQLProbeCrash")))
		{
			// CrashProbe.py runs isolated processes. Skip map loading and the normal game loop.
			FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("ExtendedSQL"));
			const bool bPassed = ESQLProbe::RunCrashCase(ESQLProbe::GetDirectory());
			FPlatformMisc::RequestExitWithStatus(true, bPassed ? 0 : 1, TEXT("ESQLProbeCrash"));
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("ESQLPlay")) || FParse::Param(FCommandLine::Get(), TEXT("ESQLLive")) ||
			FParse::Param(FCommandLine::Get(), TEXT("ESQLBuy")) || FParse::Param(FCommandLine::Get(), TEXT("ESQLResume")))
		{
			FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&AESQLExpedition::StartGame);
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("ESQLBenchmark")))
		{
			FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&ESQLProbe::StartBenchmark);
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("ESQLProbe")))
		{
			FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&ESQLProbe::Run);
		}
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FESQLProbeModule, ESQLProbe, "ESQLProbe");
