// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLReleaseReview.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLArchivePlan.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReleaseReviewTest, "UnrealExtendedSQL.Editor.ReleaseReview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReleaseReviewTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Review-") + FGuid::NewGuid().ToString());
	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Root) || !Files.MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	FESQLReleaseSuite Suite;
	Suite.PlanFile = Root / TEXT("plan.json");
	Suite.ArchiveDirectory = Root;
	const FString Json = TEXT(R"({"ProfileId":"review","Releases":[{"Version":1,)")
		TEXT(R"("Schema":"CREATE TABLE wallet(owner TEXT PRIMARY KEY,credits INTEGER) STRICT;",)")
		TEXT(R"("Renames":[{"CatalogTable":"unused","OldId":"old","NewId":"new"}],)")
		TEXT(R"("WorldSeed":"INSERT INTO wallet VALUES ('test',42) ON CONFLICT(owner) DO NOTHING;"}]})");
	FESQLWorldPlan Plan;
	if (!FFileHelper::SaveStringToFile(Json, *Suite.PlanFile) || !ESQL::Archive::ReadPlan(Suite.PlanFile, Plan)) return false;
	FString Error;
	FESQLReleaseProposal Proposal;
	const FString Schema = TEXT("CREATE /* spacing */ TABLE wallet ( owner TEXT PRIMARY KEY, credits INTEGER ) STRICT; -- ignored");
	if (!UESQLReleaseLibrary::ProposeSQLRelease(Plan, Schema, Proposal, Error)) { AddError(Error); return false; }
	TestFalse(TEXT("Comments and whitespace do not propose a new version"), Proposal.bChanged);
	const FString Update = TEXT("CREATE TABLE wallet(owner TEXT PRIMARY KEY,credits INTEGER) STRICT; CREATE TABLE audit(id INTEGER PRIMARY KEY) STRICT;");
	if (!UESQLReleaseLibrary::ProposeSQLRelease(Plan, Update, Proposal, Error)) { AddError(Error); return false; }
	TestTrue(TEXT("Append only"), Proposal.bChanged && Proposal.ProposedPlan.Releases.Num() == 2 &&
		Proposal.ProposedPlan.Releases.Last().Version == 2 && Plan.Releases.Num() == 1);
	const FString World = Root / TEXT("sample.db");
	FESQLUpgradeReport Report;
	if (!FESQLWorld::Prepare(Plan, {}, World, Report).IsSuccess()) return false;
	Suite.bRequirePairs = true;
	Suite.PlayerId = TEXT("test");
	auto& Table = Suite.PlayerTables.AddDefaulted_GetRef();
	Table.Table = TEXT("wallet");
	Table.OwnerColumn = TEXT("owner");
	Table.Columns.Add(TEXT("credits"));
	FESQLReleaseReview Review;
	TestFalse(TEXT("Missing pair fails"), UESQLReleaseLibrary::CheckSQLReleaseSuite(Suite, Review, Error));
	int64 Count = 0;
	if (!UESQLPersistenceLibrary::ExportSQLPlayerProfile(Plan, World, World + TEXT(".player"), Suite.PlayerId,
		Suite.PlayerTables, Count, Error) || !UESQLReleaseLibrary::CheckSQLReleaseSuite(Suite, Review, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Archived world and player both checked"), Count == 1 && Review.Worlds.Num() == 1 &&
		Review.Players.Num() == 1 && Review.Players[0].bPassed);
	TestTrue(TEXT("Uncovered rename reported"), Review.Uncovered.Num() == 1 &&
		Review.Uncovered[0].Contains(TEXT("unused.old")));
	Suite.PlayerId = TEXT("different");
	TestFalse(TEXT("Wrong profile owner fails"), UESQLReleaseLibrary::CheckSQLReleaseSuite(Suite, Review, Error));
	return !HasAnyErrors();
}

#endif
