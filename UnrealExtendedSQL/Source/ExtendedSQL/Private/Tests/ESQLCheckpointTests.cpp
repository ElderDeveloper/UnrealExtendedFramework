// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCheckpoints.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLDecision.h"
#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCheckpointsTest, "UnrealExtendedSQL.Persistence.CheckpointsAndDecisions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCheckpointsTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Checkpoint-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	auto* Saves = Game.GetSubsystem<UESQLCheckpointSubsystem>();
	if (!Owner || !Saves) return false;
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("checkpoints");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE state(id INTEGER PRIMARY KEY, temporary INTEGER NOT NULL) STRICT;");
	Release.WorldSeed = TEXT("INSERT INTO state VALUES(1,99) ON CONFLICT(id) DO NOTHING;");
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.Path = Root / TEXT("live.db");
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	Profile.Resident.Add({ TEXT("state"), {}, false });

	FESQLUpgradeReport Report;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open durable world"), FESQLWorld::Prepare(Plan, {}, Profile.Path, Report).IsSuccess() &&
		Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	int32 Saved = 0, Started = 0, Failed = 0;
	int32 FirstSeed = 0, Decisions = 0;
	FESQLSaveInfo Last;
	const auto Handle = Saves->OnCheckpointNative.AddLambda([&](const FString& Id, EESQLCheckpointEvent Event,
		const FESQLSaveInfo& Info, const FString&)
	{
		TestEqual(TEXT("Checkpoint profile"), Id, Profile.Id);
		if (Event == EESQLCheckpointEvent::Started) ++Started;
		else if (Event == EESQLCheckpointEvent::Saved)
		{
			++Saved;
			Last = Info;
		}
		else ++Failed;
	});
	ON_SCOPE_EXIT
	{
		Saves->OnCheckpointNative.Remove(Handle);
		if (Session && Session->IsOpen()) Owner->CloseSession(Profile.Id);
	};

	const auto Drain = [&]()
	{
		const double Deadline = FPlatformTime::Seconds() + 10;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		} while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
		return Session->NumPending() == 0;
	};
	if (!Session->LoadContract(TEXT("UPDATE state SET temporary=0 WHERE id=1"),
		TEXT(R"({"id":"reset_temp","version":1,"mode":"write","expect_rows":[1],"parameters":[]})")).IsSuccess() ||
		!Session->LoadContract(TEXT("UPDATE state SET temporary=0 WHERE id=2"),
		TEXT(R"({"id":"missing","version":1,"mode":"write","expect_rows":[1],"parameters":[]})")).IsSuccess()) return false;

	const auto Decide = [&](const FString& Fingerprint)
	{
		UESQLDecision::Request(Session.ToSharedRef(), TEXT("draw"), TEXT("round_1"), Fingerprint,
			[&](FESQLResult Answer, int32 Seed)
			{
				++Decisions;
				if (Decisions == 1)
				{
					TestTrue(TEXT("Seed committed"), Answer.IsSuccess() && !Answer.bReceiptReplay);
					FirstSeed = Seed;
				}
				else if (Decisions == 3)
					TestTrue(TEXT("Changed fingerprint refused"), Answer.Status == EESQLStatus::Refused);
				else TestTrue(TEXT("Exact retry reuses seed"), Answer.IsSuccess() && Answer.bReceiptReplay && Seed == FirstSeed);
			});
	};
	Decide(TEXT("v1"));
	if (!Drain()) return false;
	const int64 Revision = Session->GetRevision();
	Decide(TEXT("v1"));
	Decide(TEXT("v2"));
	TestTrue(TEXT("Retries preserve revision"), Drain() && Session->GetRevision() == Revision && Decisions == 3);
	auto* Node = UESQLDecision::RandomDecision(Owner, Profile.Id, TEXT("draw"), TEXT("round_1"), TEXT("v1"));
	Node->Activate();
	TestTrue(TEXT("Decision async action completed"), Drain() && Node->IsFinished());

	FString Error;
	FESQLCheckpointOptions Options;
	Options.Directory = Root / TEXT("automatic");
	Options.Retain = 2;
	Options.Transform.AddDefaulted_GetRef().Command = TEXT("reset_temp");
	if (!TestTrue(TEXT("Configure checkpoints"), Saves->ConfigureSQLCheckpoints(Profile.Id, Options, Error))) return false;
	Saves->SetSQLSaveBlocked(Profile.Id, TEXT("inventory"), true);
	Saves->SetSQLSaveBlocked(Profile.Id, TEXT("travel"), true);
	Saves->RequestSQLCheckpoint(Profile.Id);
	Saves->RequestSQLCheckpoint(Profile.Id);
	Saves->SetSQLSaveBlocked(Profile.Id, TEXT("travel"), false);
	FESQLCheckpointState State;
	TestTrue(TEXT("Defers while a blocker remains"), Drain() && !Started && Saves->GetSQLCheckpointState(Profile.Id, State) &&
		State.bPending && State.Blockers.Num() == 1);
	Saves->SetSQLSaveBlocked(Profile.Id, TEXT("inventory"), false);
	if (!TestTrue(TEXT("One save for two deferred requests"), Drain() && Started == 1 && Saved == 1 && Last.Generation == 1 &&
		Last.Metadata.Revision == Revision && Last.Bytes > 0)) return false;
	const auto ReadValue = [](const TSharedPtr<FESQLSession>& Source)
	{
		const auto* Row = Source->FindRow(TEXT("state"), FESQLKey({ FESQLValue::Integer(1) }));
		return Row ? Row->Last().IntegerValue : int64(-1);
	};
	FESQLProfile Snapshot;
	Snapshot.Id = Profile.Id;
	Snapshot.bManagedWorld = true;
	Snapshot.SnapshotPath = Last.Path;
	Snapshot.Resident = Profile.Resident;
	TSharedPtr<FESQLSession> Copy;
	TestTrue(TEXT("Only the private copy changed"), FESQLSession::Open(Snapshot, Copy).IsSuccess() &&
		ReadValue(Copy) == 0 && ReadValue(Session) == 99 && Session->GetRevision() == Revision);
	if (Copy) Copy->Close();

	TArray<FESQLSaveInfo> Found;
	FESQLSaveInfo Selected;
	TestTrue(TEXT("Browse verified slots"), Saves->ListSQLSaveSlots(Root, Plan, Found, Error) && Found.Num() == 1 &&
		Saves->LatestCompatibleSQLSave(Found, Selected) && Selected.Path == Last.Path && Selected.Metadata.WorldId == Session->GetWorldId());
	FESQLWorldPlan Other = Plan;
	Other.ProfileId = TEXT("different");
	TestTrue(TEXT("Foreign profile cannot continue"), Saves->ListSQLSaveSlots(Root, Other, Found, Error) && Found.Num() == 1 &&
		!Saves->LatestCompatibleSQLSave(Found, Selected) && !Found[0].Error.IsEmpty());

	Options.Transform.AddDefaulted_GetRef().Command = TEXT("missing");
	FESQLGeneration After;
	TestTrue(TEXT("Failed transform leaves previous save intact"), Saves->ConfigureSQLCheckpoints(Profile.Id, Options, Error) &&
		Saves->RequestSQLCheckpoint(Profile.Id) && Drain() && Failed == 1 && FESQLSlot{Options.Directory}.Latest(After).IsSuccess() &&
		After.Path == Last.Path && ReadValue(Session) == 99);

	Options.Transform.Reset();
	Options.IntervalSeconds = .001;
	TestTrue(TEXT("Pause auto schedule"), Saves->ConfigureSQLCheckpoints(Profile.Id, Options, Error) &&
		Saves->PauseSQLAutosave(Profile.Id, true));
	FPlatformProcess::SleepNoStats(.005f);
	TestTrue(TEXT("Paused timer keeps manual saves"), Drain() && Saved == 1 && Saves->RequestSQLCheckpoint(Profile.Id) && Drain() && Saved == 2);
	const FString PriorSave = Last.Path;
	Saves->PauseSQLAutosave(Profile.Id, false);
	FPlatformProcess::SleepNoStats(.005f);
	Session->Update();
	Saves->PauseSQLAutosave(Profile.Id, true);
	TestTrue(TEXT("Timer publishes and prunes oldest"), Drain() && Saved == 3 && !FPaths::FileExists(Snapshot.SnapshotPath));

	TestTrue(TEXT("Corrupt newest proof falls back to a verified generation"), Saved == 3 &&
		FFileHelper::SaveStringToFile(TEXT("broken"), *FPaths::ChangeExtension(Last.Path, TEXT("proof"))) &&
		Saves->ListSQLSaveSlots(Root, Plan, Found, Error) && Saves->LatestCompatibleSQLSave(Found, Selected) &&
		Selected.Path == PriorSave && FPaths::FileExists(Last.Path));

	if (!TestTrue(TEXT("Close removes checkpoint schedule"), Owner->CloseSession(Profile.Id).IsSuccess() &&
		!Saves->GetSQLCheckpointState(Profile.Id, State))) return false;
	Session.Reset();
	if (!TestTrue(TEXT("Reopen durable world"), Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	Decide(TEXT("v1"));
	TestTrue(TEXT("Durable retry"), Drain() && Decisions == 4 && Session->GetRevision() == Revision);
	return true;
}

#endif
