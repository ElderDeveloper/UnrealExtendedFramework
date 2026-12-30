// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAttachmentComponent.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Engine/World.h"
#include "ESQLGuestWork.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLGuestCheckpointTest, "UnrealExtendedSQL.Network.GuestCheckpoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLGuestCheckpointTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Guest-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	ON_SCOPE_EXIT { ESQL::Guest::Drain(); };

	FESQLGuestCheckpointOptions Settings;
	Settings.LocalPlayerId = TEXT("o'neil");
	Settings.Directory = Root / TEXT("profiles");
	Settings.Tables.Add({TEXT("pilot"), TEXT("id"), {TEXT("level"), TEXT("data"), TEXT("score"), TEXT("note")}});
	auto& Plan = Settings.Plan;
	Plan.ProfileId = TEXT("checkpoints");
	Plan.CatalogPath = Root / TEXT("catalog.db");
	// The authority keeps its catalog pinned while worker exports and import
	// previews independently load and check the same immutable image.
	FESQLProfile Catalog;
	Catalog.Id = TEXT("checkpoint_catalog");
	Catalog.InitialSchema = TEXT("CREATE TABLE marker(id INTEGER PRIMARY KEY) STRICT; INSERT INTO marker VALUES(1);");
	TSharedPtr<FESQLSession> Source;
	if (!FESQLSession::Open(Catalog, Source).IsSuccess()) return false;
	bool bCopied = false;
	Source->CopyTo(Plan.CatalogPath, [&](FESQLResult Result){ bCopied = Result.IsSuccess(); });
	Source->Close();
	if (!TestTrue(TEXT("Prepare private catalog"), bCopied)) return false;
	Plan.Players = {Settings.LocalPlayerId, TEXT("other")};
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL,data BLOB,score REAL,note TEXT) STRICT;");
	Release.PlayerSeed = TEXT("INSERT INTO pilot VALUES(:player,1,randomblob(24576),3.25,NULL);");
	Release.CheckSql = TEXT("SELECT 1 WHERE NOT EXISTS(SELECT 1 FROM catalog.marker WHERE id=1);");
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.Path = Root / TEXT("live.db");
	Profile.CatalogPath = Plan.CatalogPath;
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	FESQLUpgradeReport Report;
	FString Error;
	TSharedPtr<FESQLSession> Session;
	if (!UESQLPersistenceLibrary::PrepareSQLWorld(Plan, {}, Profile.Path, Report, Error)) { AddError(Error); return false; }
	if (!TestTrue(TEXT("Open managed world"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	ON_SCOPE_EXIT { Session->Close(); };

	const UWorld::InitializationValues Options = UWorld::InitializationValues()
		.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
	auto* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Options);
	if (!World) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Controller = World->SpawnActor<APlayerController>();
	if (!Controller) return false;
	Controller->SetAsLocalPlayerController();
	auto* Component = NewObject<UESQLAttachmentComponent>(Controller);
	Controller->AddInstanceComponent(Component);
	Component->RegisterComponent();
	Component->SetAttachmentSession(Session.ToSharedRef());
	for (const FName Name : {FName(TEXT("ConfigureGuestCheckpoints")), FName(TEXT("RequestGuestCheckpoint")),
		FName(TEXT("LatestGuestCheckpoint")), FName(TEXT("FindLatestGuestCheckpointAsync")), FName(TEXT("StopGuestCheckpoints"))})
	{
		const auto* Function = Component->FindFunction(Name);
		TestTrue(TEXT("Blueprint callable"), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	TArray<FESQLGuestCheckpointResult> Results;
	Component->OnGuestCheckpointFinishedNative.AddLambda([&](const FESQLGuestCheckpointResult& Result)
	{
		TestTrue(TEXT("Completion delivered on game thread"), IsInGameThread());
		Results.Add(Result);
	});
	ON_SCOPE_EXIT { Component->OnGuestCheckpointFinishedNative.Clear(); Component->NativeGuestPolicy = {}; };
	TestEqual(TEXT("Disabled by default"), Component->RequestGuestCheckpoint(), int64(0));
	if (!Component->ConfigureGuestCheckpoints(Settings, Error)) { AddError(Error); return false; }
	const auto Lookup = [&](const FString& ExpectedPath)
	{
		Results.Reset();
		const int64 Id = Component->FindLatestGuestCheckpointAsync();
		if (!Id || !Results.IsEmpty() || Component->RequestGuestCheckpoint() != 0) return false;
		ESQL::Guest::Drain();
		Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
		return Results.Num() == 1 && Results[0].Request == Id && Results[0].bLookup && Results[0].Path == ExpectedPath &&
			Results[0].Status == (ExpectedPath.IsEmpty() ? EESQLAttachmentStatus::Unavailable : EESQLAttachmentStatus::Completed);
	};
	TestTrue(TEXT("Empty async recovery lookup"), Lookup({}));
	FString Identity = Settings.LocalPlayerId;
	const auto Await = [&](EESQLAttachmentStatus Expected, bool bCorrupt = false, bool bRevoke = false, bool bAuto = false)
	{
		Results.Reset();
		Component->NextHostCheckpoint = 0;
		if (bAuto)
		{
			Component->NextCheckpoint = FPlatformTime::Seconds() - 0.001;
			Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
		}
		else if (!TestTrue(TEXT("Manual request"), Component->RequestGuestCheckpoint() != 0)) return false;
		const double End = FPlatformTime::Seconds() + 8;
		while (Results.IsEmpty() && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			if (Component->Guest.Bytes.Num())
			{
				if (bCorrupt) { Component->Guest.Bytes[0] ^= 1; bCorrupt = false; }
				if (bRevoke) Identity.Reset();
			}
			Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		if (Results.Num() == 1 && Results[0].Status == Expected) return true;
		AddError(FString::Printf(TEXT("Expected %d, received %d. %s"), int32(Expected), Results.Num() ? int32(Results[0].Status) : -1,
			Results.Num() ? *Results[0].Error : TEXT("No completion")));
		return false;
	};
	if (!Await(EESQLAttachmentStatus::Denied)) return false;
	Component->NativeGuestPolicy = [&](APlayerController* Requester){ return Requester == Controller ? Identity : FString(); };
	if (!Await(EESQLAttachmentStatus::Completed)) return false;
	const FString First = Results[0].Path;
	TestTrue(TEXT("Only the authenticated player's rows"), Results[0].Rows == 1 && Component->LatestGuestCheckpoint() == First);
	TestTrue(TEXT("Background verification"), Lookup(First));
	Results.Reset();
	Component->NextHostCheckpoint = 0;
	const int64 Revoked = Component->RequestGuestCheckpoint();
	const double Deadline = FPlatformTime::Seconds() + 8;
	while (!Component->Host.Work && Results.IsEmpty() && FPlatformTime::Seconds() < Deadline)
	{
		Session->Update();
		FPlatformProcess::SleepNoStats(0.001f);
	}
	Identity.Reset();
	ESQL::Guest::Drain();
	Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
	TestTrue(TEXT("Revoked before worker handoff"), Revoked && Results.Num() == 1 &&
		Results[0].Request == Revoked && Results[0].Status == EESQLAttachmentStatus::Denied &&
		Component->LatestGuestCheckpoint() == First);
	Identity = Settings.LocalPlayerId;
	if (!Await(EESQLAttachmentStatus::Invalid, true) || !Await(EESQLAttachmentStatus::Denied, false, true)) return false;
	Identity = TEXT("other");
	if (!Await(EESQLAttachmentStatus::Invalid)) return false;
	TestEqual(TEXT("Previous profile survives corruption, lost permission and identity mismatch"), Component->LatestGuestCheckpoint(), First);
	Identity = Settings.LocalPlayerId;
	Settings.IntervalSeconds = 30;
	if (!Component->ConfigureGuestCheckpoints(Settings, Error) || !Await(EESQLAttachmentStatus::Completed, false, false, true)) return false;
	const FString Second = Results[0].Path;
	TestTrue(TEXT("Automatic checkpoint creates a new generation"), Second != First && Component->LatestGuestCheckpoint() == Second);
	if (!Await(EESQLAttachmentStatus::Completed)) return false;
	ESQL::Guest::Drain();
	TestFalse(TEXT("Prune only after success"), IFileManager::Get().FileExists(*First));
	TestTrue(TEXT("Simulate corrupt newest file"), FFileHelper::SaveStringToFile(TEXT("damaged"), *Results[0].Path));
	TestEqual(TEXT("Find intact fallback"), Component->LatestGuestCheckpoint(), Second);
	TestTrue(TEXT("Async fallback skips corrupt newest"), Lookup(Second));
	Results.Reset();
	// Exercise staging cancellation in a fresh admission window after eight starts.
	Component->StartWindow = FPlatformTime::Seconds() - 2.0;
	Component->NextHostCheckpoint = 0;
	const int64 Interrupted = Component->RequestGuestCheckpoint();
	const double End = FPlatformTime::Seconds() + 8;
	while (!Component->Guest.Work && Results.IsEmpty() && FPlatformTime::Seconds() < End)
	{
		Session->Update();
		Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
		FPlatformProcess::SleepNoStats(0.001f);
	}
	TestTrue(TEXT("Worker holds unpublished candidate"), Interrupted && Component->Guest.Work.IsValid());
	ESQL::Guest::Drain();
	Component->StopGuestCheckpoints();
	Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
	TestTrue(TEXT("Cancelled candidate cannot publish or complete twice"), Results.Num() == 1 &&
		Results[0].Request == Interrupted && Results[0].Status == EESQLAttachmentStatus::Disconnected &&
		Component->LatestGuestCheckpoint() == Second);
	TArray<FString> Partials;
	IFileManager::Get().FindFiles(Partials, *(Settings.Directory / TEXT("*.partial")), true, false);
	TestTrue(TEXT("Cancelled candidate cleaned up"), Partials.IsEmpty());
	Results.Reset();
	const int64 CancelledLookup = Component->FindLatestGuestCheckpointAsync();
	Component->StopGuestCheckpoints();
	ESQL::Guest::Drain();
	Component->TickComponent(0, LEVELTICK_All, &Component->PrimaryComponentTick);
	TestTrue(TEXT("Stopped lookup reports one terminal event"), CancelledLookup && Results.Num() == 1 &&
		Results[0].Request == CancelledLookup && Results[0].bLookup &&
		Results[0].Status == EESQLAttachmentStatus::Disconnected && Results[0].Path.IsEmpty());
	TestEqual(TEXT("Disabled after stop"), Component->RequestGuestCheckpoint(), int64(0));
	return true;
}
#endif
