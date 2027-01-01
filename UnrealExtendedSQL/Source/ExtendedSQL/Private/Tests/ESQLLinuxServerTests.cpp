// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_LINUX_VFS

#include "ESQLLinuxStorage.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLLinuxServerTest, "UnrealExtendedSQL.Session.LinuxServer",
	EAutomationTestFlags::ServerContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLLinuxServerTest::RunTest(const FString&)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("automation") /
		(TEXT("linux-sql-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower()));
	ESQL::LinuxFiles::FDescriptor Folder(ESQL::LinuxFiles::Directory(TCHAR_TO_UTF8(*Root), true));
	if (!TestTrue(TEXT("Create private directory"), Folder.Get() >= 0)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	FESQLProfile Profile;
	Profile.Id = TEXT("server");
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.Path = Root / TEXT("World.db");
	Profile.bManagedWorld = true;
	TSharedPtr<FESQLSession> Writer, Other;
	if (!TestTrue(TEXT("OpenExisting never creates"), FESQLSession::Open(Profile, Writer).Status == EESQLStatus::NotFound))
		return false;

	FESQLWorldPlan Plan;
	Plan.ProfileId = Profile.Id;
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE bag(id INTEGER PRIMARY KEY, amount INTEGER NOT NULL) STRICT;");
	Release.WorldSeed = TEXT("INSERT INTO bag VALUES(1,10) ON CONFLICT(id) DO NOTHING;");
	FESQLUpgradeReport Meta;
	if (!TestTrue(TEXT("Prepare a managed world"), FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta).IsSuccess()) ||
		!TestTrue(TEXT("Acquire exclusive writer"), FESQLSession::Open(Profile, Writer).IsSuccess())) return false;
	TestTrue(TEXT("Competing owner refused"), FESQLSession::Open(Profile, Other).Status == EESQLStatus::InUse && !Other);
	FESQLProfile Distinct;
	Distinct.Id = TEXT("peer");
	Distinct.Storage = EESQLStorage::Durable;
	Distinct.Path = Root / TEXT("world.db");
	Distinct.InitialSchema = TEXT("CREATE TABLE other(id INTEGER PRIMARY KEY);");
	if (!TestTrue(TEXT("Case-distinct writer accepted"), FESQLSession::Open(Distinct, Other).IsSuccess())) return false;
	TestTrue(TEXT("Independent writer closes"), Other->Close().IsSuccess());

	FESQLCommand Add;
	Add.bFullSync = true;
	auto& Step = Add.Statements.AddDefaulted_GetRef();
	Step.Sql = TEXT("UPDATE bag SET amount=amount+5 WHERE id=1");
	Step.ExpectedChanges = 1;
	FESQLCommand Rollback = Add;
	Rollback.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE bag SET amount=0 WHERE id=2");
	Rollback.Statements.Last().ExpectedChanges = 1;
	TArray<FESQLResult> Results;
	const auto Receive = [&Results](FESQLResult Result) { Results.Add(MoveTemp(Result)); };
	Writer->Write(Add, Receive);
	Writer->Write(Rollback, Receive);
	const auto Drained = Writer->Suspend();
	const auto Closed = Writer->Close();
	if (!TestTrue(TEXT("FULL commit survives rejected command and suspend"), Drained.IsSuccess() && Closed.IsSuccess() &&
		Results.Num() == 2 && Results[0].IsSuccess() && Results[1].Status == EESQLStatus::Refused)) return false;
	Writer.Reset();

	const FString Proof = Profile.Path + TEXT(".proof");
	int64 Bytes = 0;
	if (!TestTrue(TEXT("Clean close signs the world"), ESQL::LinuxStorage::Size(Proof, Bytes) && Bytes > 0) ||
		!TestTrue(TEXT("Reopen checked world"), FESQLSession::Open(Profile, Writer).IsSuccess())) return false;
	TestTrue(TEXT("Retire proof while playing"), ESQL::LinuxStorage::Size(Proof, Bytes) && Bytes < 0);
	FESQLStatement Read;
	Read.Sql = TEXT("SELECT amount FROM bag WHERE id=1");
	Writer->Read(Read, Receive);
	const bool bSameWorld = Writer->GetWorldId() == Meta.WorldId;
	const auto Reclosed = Writer->Close();
	TestTrue(TEXT("World identity and committed row survive reopen"), bSameWorld &&
		Reclosed.IsSuccess() && Results.Num() == 3 && Results.Last().IsSuccess() && Results.Last().Rows.Num() == 1 &&
		Results.Last().Rows[0].Num() == 1 && Results.Last().Rows[0][0] == FESQLValue::Integer(15));
	return !HasAnyErrors();
}

#endif
