// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"

#include "ESQLSession.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

#if ESQL_PROBE
#error A consumer must not include test-only crash hooks.
#endif

namespace
{
bool RunSample()
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Consumer"));
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	const FString Catalog = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("SQL/Catalog.db"));
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("survey");
	Plan.CatalogPath = Catalog;
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = TEXT("CREATE TABLE scores(id TEXT PRIMARY KEY,points INTEGER NOT NULL) STRICT;");
	First.WorldSeed = TEXT("INSERT INTO scores SELECT id,reward FROM catalog.mission WHERE true ON CONFLICT(id) DO NOTHING;");
	FESQLUpgradeReport Meta;
	const FString Original = Root / TEXT("v1.db");
	if (!FESQLWorld::Prepare(Plan, {}, Original, Meta).IsSuccess()) return false;
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.Path = Original;
	Profile.CatalogPath = Catalog;
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	TSharedPtr<FESQLSession> World;
	if (!FESQLSession::Open(Profile, World).IsSuccess()) return false;
	FESQLCommand Award;
	auto& Change = Award.Statements.AddDefaulted_GetRef();
	Change.Sql = TEXT("UPDATE scores SET points=points+7 WHERE id='beacon'");
	Change.ExpectedChanges = 1;
	bool bPaid = false;
	World->Write(MoveTemp(Award), [&](FESQLResult Reply) { bPaid = Reply.IsSuccess(); });
	const auto Suspended = World->Suspend();
	if (!World->Close().IsSuccess() || !Suspended.IsSuccess() || !bPaid) return false;
	World.Reset();

	// Keep the source untouched until the candidate has passed a real query.
	FESQLRelease Second = Plan.Releases[0];
	Second.Version = 2;
	Second.Schema = TEXT("CREATE TABLE scores(id TEXT PRIMARY KEY,points INTEGER NOT NULL,bonus INTEGER NOT NULL DEFAULT 0) STRICT;");
	Second.WorldSeed = TEXT("INSERT INTO scores(id,points) SELECT id,reward FROM catalog.mission WHERE true ON CONFLICT(id) DO NOTHING;");
	Second.MigrationName = TEXT("0002_bonus.sql");
	Second.Migration = TEXT("UPDATE scores SET bonus=2 WHERE points>120;");
	Plan.Releases.Add(MoveTemp(Second));
	Profile.Path = Root / TEXT("v2.db");
	if (!FESQLWorld::Prepare(Plan, Original, Profile.Path, Meta).IsSuccess() || Meta.Version != 2 ||
		!FESQLSession::Open(Profile, World).IsSuccess()) return false;
	bool bRead = false;
	FESQLStatement Read;
	Read.Sql = TEXT("SELECT points+bonus FROM scores WHERE id='beacon'");
	World->Read(MoveTemp(Read), [&](FESQLResult Answer)
	{
		bRead = Answer.IsSuccess() && Answer.Rows.Num() == 1 && Answer.Rows[0].Num() == 1 &&
			Answer.Rows[0][0].IntegerValue == 129;
	});
	return World->Close().IsSuccess() && bRead &&
		FFileHelper::SaveStringToFile(TEXT("129"), *(Root / TEXT("Passed.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
}

class FSQLConsumerModule final : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FCoreDelegates::OnFEngineLoopInitComplete.AddLambda([]
		{
			if (IsRunningGame() && !IsRunningCommandlet())
			{
				const bool bPassed = RunSample();
				FPlatformMisc::RequestExitWithStatus(false, bPassed ? 0 : 1);
			}
		});
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSQLConsumerModule, SQLConsumer, "SQLConsumer");
