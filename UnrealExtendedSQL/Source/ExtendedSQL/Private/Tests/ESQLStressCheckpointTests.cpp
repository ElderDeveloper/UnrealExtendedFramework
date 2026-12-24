// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressDisk.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLCheckpoints.h"
#include "ESQLPersistence.h"
#include "ESQLSubsystem.h"
#include "GameFramework/SaveGame.h"
#include "HAL/Event.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::StressCheckpoints
{
	using namespace StressDisk;

	/** One durable profile in a game instance, as a Blueprint project sets it up. */
	struct FGame
	{
		EFTest::FScopedGameInstance Instance;
		UESQLSubsystem* Owner = Instance.GetSubsystem<UESQLSubsystem>();
		UESQLCheckpointSubsystem* Saves = Instance.GetSubsystem<UESQLCheckpointSubsystem>();
		FESQLWorldPlan Plan;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Session;
		int64 Turn = 0;

		explicit FGame(const FString& Root, const TCHAR* Id = TEXT("trade"))
		{
			Plan.ProfileId = Id;
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = TEXT("CREATE TABLE purse(id INTEGER PRIMARY KEY,turn INTEGER NOT NULL) STRICT;");
			Release.WorldSeed = TEXT("INSERT INTO purse(id,turn) VALUES(1,0) ON CONFLICT(id) DO NOTHING;");
			Profile.Id = Id;
			Profile.Path = Root / Plan.ProfileId + TEXT("_1.db");
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			Profile.Resident.Add({TEXT("purse"), {}, false});
		}
		~FGame() { Close(); }

		bool Open()
		{
			FString Error;
			if (!IFileManager::Get().FileExists(*Profile.Path))
			{
				FESQLUpgradeReport Report;
				if (!UESQLPersistenceLibrary::PrepareSQLWorld(Plan, {}, Profile.Path, Report, Error)) return false;
			}
			Session.Reset();
			return Owner->OpenSession(Profile, Session).IsSuccess();
		}
		bool Close()
		{
			if (!Session || !Session->IsOpen()) return true;
			return Owner->CloseSession(Profile.Id).IsSuccess();
		}
		void Pump(double Seconds = 60)
		{
			const double End = FPlatformTime::Seconds() + Seconds;
			do
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(0);
			} while (Session->NumPending() && FPlatformTime::Seconds() < End);
		}
		void Play()
		{
			FESQLCommand Command;
			auto& Step = Command.Statements.AddDefaulted_GetRef();
			Step.Sql = TEXT("UPDATE purse SET turn=:turn WHERE id=1");
			Step.Parameters.Add(TEXT("turn"), FESQLValue::Integer(++Turn));
			Step.ExpectedChanges = 1;
			Session->Write(MoveTemp(Command), [](FESQLResult){});
		}
		int64 Stored() const
		{
			const auto* Row = Session->FindRow(TEXT("purse"), FESQLKey({FESQLValue::Integer(1)}));
			return Row ? (*Row)[1].IntegerValue : -1;
		}
		/** Request a checkpoint and return its event. */
		bool Checkpoint(FESQLSaveInfo& Saved, FString& Message)
		{
			int32 Done = 0;
			bool bSaved = false;
			const auto Handle = Saves->OnCheckpointNative.AddLambda([&](const FString&, EESQLCheckpointEvent Event,
				const FESQLSaveInfo& Info, const FString& Text)
			{
				if (Event == EESQLCheckpointEvent::Started) return;
				++Done;
				bSaved = Event == EESQLCheckpointEvent::Saved;
				Saved = Info;
				Message = Text;
			});
			Saves->RequestSQLCheckpoint(Profile.Id);
			const double End = FPlatformTime::Seconds() + 60;
			while (!Done && FPlatformTime::Seconds() < End) Pump();
			Saves->OnCheckpointNative.Remove(Handle);
			return Done == 1 && bSaved;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSuccessorTest, "UnrealExtendedSQL.Stress.Checkpoints.SuccessorWorlds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressSuccessorTest::RunTest(const FString&)
{
	using namespace ESQL::StressCheckpoints;
	// The documented life of an autosave slot. The player continues an older save, and later a game update migrates the
	// world. Both times the same slot has to go on protecting the world that is being played.
	FTestFolder Folder(TEXT("Successor"));
	FGame Game(Folder.Root);
	if (!TestTrue(TEXT("Open"), Game.Owner && Game.Saves && Game.Open())) return false;
	FESQLCheckpointOptions Options;
	Options.Directory = Folder.Root / TEXT("slots/automatic");
	FString Error, Message;
	FESQLSaveInfo First, Saved;
	const auto Configure = [&] { return Game.Saves->ConfigureSQLCheckpoints(Game.Profile.Id, Options, Error); };
	Game.Play();
	if (!TestTrue(TEXT("First checkpoint"), Configure() && Game.Checkpoint(First, Message))) return false;
	for (int32 I = 0; I < 3; ++I) Game.Play();
	if (!TestTrue(TEXT("Second checkpoint"), Game.Checkpoint(Saved, Message))) return false;

	const FString Old = Game.Profile.Path;
	Game.Close();
	FESQLUpgradeReport Report;
	Game.Profile.Path = Folder.Root / TEXT("trade_2.db");
	if (!TestTrue(TEXT("Restore the older save. ") + Error, UESQLPersistenceLibrary::PrepareSQLWorld(Game.Plan, First.Path,
		Game.Profile.Path, Report, Error, true) && Game.Open() && Configure() && Game.Stored() == 1)) return false;
	Game.Play();
	bool bSaved = Game.Checkpoint(Saved, Message);
	TestTrue(TEXT("Checkpoint after a restore. ") + Message, bSaved && Saved.Generation == 3 &&
		Saved.Metadata.Epoch == Report.Epoch && Saved.Metadata.Revision == Game.Session->GetRevision());
	Game.Close();

	// The abandoned world from before the restore is a stale writer. It must never become the newest save.
	const FString Restored = Game.Profile.Path;
	Game.Profile.Path = Old;
	if (!TestTrue(TEXT("Open the abandoned world"), Game.Open() && Configure())) return false;
	for (int32 I = 0; I < 5; ++I) Game.Play();
	if (bSaved) TestFalse(TEXT("A stale writer is refused"), Game.Checkpoint(Saved, Message));
	Game.Close();

	auto& Update = Game.Plan.Releases.AddDefaulted_GetRef();
	Update.Version = 2;
	Update.Schema = TEXT("CREATE TABLE purse(id INTEGER PRIMARY KEY,turn INTEGER NOT NULL,coins INTEGER NOT NULL DEFAULT 5) STRICT;");
	Update.WorldSeed = Game.Plan.Releases[0].WorldSeed;
	Game.Profile.Path = Folder.Root / TEXT("trade_3.db");
	if (!TestTrue(TEXT("Migrate the live world. ") + Error, UESQLPersistenceLibrary::PrepareSQLWorld(Game.Plan, Restored,
		Game.Profile.Path, Report, Error) && Report.Version == 2 && Game.Open() && Configure())) return false;
	Game.Play();
	bSaved = Game.Checkpoint(Saved, Message);
	TestTrue(TEXT("Checkpoint after a game update. ") + Message, bSaved && Saved.Metadata.Version == 2 &&
		Saved.Metadata.Revision == Game.Session->GetRevision());
	TArray<FESQLSaveInfo> Listed;
	TestTrue(TEXT("The menu continues with it"), Game.Saves->ListSQLSaveSlots(Folder.Root / TEXT("slots"), Game.Plan, Listed, Error) &&
		Game.Saves->LatestCompatibleSQLSave(Listed, First) && First.Path == Saved.Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressScheduleTest, "UnrealExtendedSQL.Stress.Checkpoints.RandomSchedule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressScheduleTest::RunTest(const FString&)
{
	using namespace ESQL::StressCheckpoints;
	// Drive the scheduler with random requests, blockers, pauses, reconfigurations, suspends and closes. Check its events
	// against a model after every step.
	FTestFolder Folder(TEXT("Schedule"));
	FGame Game(Folder.Root);
	if (!TestTrue(TEXT("Open"), Game.Owner && Game.Saves && Game.Open())) return false;
	FGame Other(Folder.Root, TEXT("rival"));
	if (!TestTrue(TEXT("Open another profile"), Other.Open())) return false;
	if (!TestTrue(TEXT("Commands"), Game.Session->LoadContract(TEXT("UPDATE purse SET turn=turn WHERE id=2"),
		TEXT(R"({"id":"refuse","version":1,"mode":"write","expect_rows":[1],"parameters":[]})")).IsSuccess())) return false;

	// A SaveGame class of the acceptance host. Without it the schedule only makes SQL saves.
	UClass* PairedClass = FindObject<UClass>(nullptr, TEXT("/Script/ESQLProbeEditor.ESQLSaveProbe"));
	FString Where, Error;
	bool bConfigured = false, bSaving = false, bWanted = false, bPaused = false, bAuto = false, bRefuses = false;
	TSet<FName> Blockers;
	int32 Started = 0, Saved = 0, Failed = 0;
	FESQLCheckpointOptions Options;
	const auto Handle = Game.Saves->OnCheckpointNative.AddLambda([&](const FString&, EESQLCheckpointEvent Event,
		const FESQLSaveInfo& Info, const FString& Message)
	{
		if (Event == EESQLCheckpointEvent::Started)
		{
			TestTrue(Where + TEXT(" A save starts only when configured, idle, unblocked and wanted"), bConfigured && !bSaving &&
				Blockers.IsEmpty() && (bWanted || (bAuto && !bPaused)));
			++Started;
			bSaving = true;
			bWanted = false;
			return;
		}
		TestTrue(Where + TEXT(" One end for each start. ") + Message, bSaving);
		bSaving = false;
		if (Event == EESQLCheckpointEvent::Failed)
		{
			++Failed;
			TestTrue(Where + TEXT(" A failure has a reason"), !Info.Error.IsEmpty() && !Message.IsEmpty());
			return;
		}
		++Saved;
		FESQLGeneration Latest;
		TestTrue(Where + TEXT(" The saved event names the newest save"), !bRefuses && FESQLSlot{Options.Directory}.Latest(Latest).IsSuccess() &&
			Latest.Path == Info.Path && Latest.Number == Info.Generation && Latest.Meta.Revision == Info.Metadata.Revision);
	});
	ON_SCOPE_EXIT { Game.Saves->OnCheckpointNative.Remove(Handle); };

	FRandomStream Random(Seed());
	const FName Names[] = {TEXT("trade"), TEXT("travel"), TEXT("dialogue")};
	int32 Suspended = 0, Reopened = 0;
	for (int32 Step = 0; Step < 1000 * Scale() && !HasAnyErrors(); ++Step)
	{
		const int32 Kind = Random.RandRange(0, 15);
		Where = FString::Printf(TEXT("Seed %d step %d kind %d."), Seed(), Step, Kind);
		FESQLCheckpointState State;
		switch (Kind)
		{
		case 0: case 1: case 2:
			Game.Play();
			break;
		case 3: case 4: case 5:
			TestEqual(Where + TEXT(" Request"), Game.Saves->RequestSQLCheckpoint(Game.Profile.Id), bConfigured);
			bWanted |= bConfigured;
			break;
		case 6: case 7:
		{
			const FName Name = Names[Random.RandRange(0, 2)];
			const bool bBlock = Random.RandRange(0, 2) == 0;
			TestEqual(Where + TEXT(" Blocker"), Game.Saves->SetSQLSaveBlocked(Game.Profile.Id, Name, bBlock), bConfigured);
			if (bConfigured && bBlock) Blockers.Add(Name);
			else Blockers.Remove(Name);
			break;
		}
		case 8:
			bPaused = bConfigured && Random.RandRange(0, 1) == 0;
			TestEqual(Where + TEXT(" Pause"), Game.Saves->PauseSQLAutosave(Game.Profile.Id, bPaused), bConfigured);
			break;
		case 9: case 10:
		{
			FESQLCheckpointOptions Next;
			const bool bPaired = Random.RandRange(0, 3) == 0 && PairedClass;
			const bool bRefuse = !bPaired && Random.RandRange(0, 3) == 0;
			Next.Directory = Folder.Root / (bPaired ? TEXT("paired") : TEXT("auto"));
			Next.IntervalSeconds = Random.RandRange(0, 1) ? 1e-6 : 0;
			Next.Retain = Random.RandRange(2, 3);
			if (bRefuse) Next.Transform.AddDefaulted_GetRef().Command = TEXT("refuse");
			// Nothing but the schedule refers to the object.
			if (bPaired) Next.PairedSaveGame = NewObject<USaveGame>(GetTransientPackage(), PairedClass);
			const bool bExpected = !bSaving && !bWanted;
			const bool bDone = Game.Saves->ConfigureSQLCheckpoints(Game.Profile.Id, Next, Error);
			TestEqual(Where + TEXT(" Configure while idle. ") + Error, bDone, bExpected);
			if (bDone)
			{
				Options = Next;
				Options.PairedSaveGame = nullptr;
				bConfigured = true;
				bRefuses = bRefuse;
				bAuto = Next.IntervalSeconds > 0;
			}
			if (bPaired && Random.RandRange(0, 1)) CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			break;
		}
		case 11:
			TestEqual(Where + TEXT(" Stop"), Game.Saves->StopSQLCheckpoints(Game.Profile.Id), bConfigured && !bSaving);
			if (bConfigured && !bSaving) bConfigured = bWanted = bPaused = bAuto = false, Blockers.Reset();
			break;
		case 12:
			if (Random.RandRange(0, 2)) break;
			++Suspended;
			TestTrue(Where + TEXT(" Suspend"), Game.Session->Suspend(60).IsSuccess());
			TestFalse(Where + TEXT(" No save is left open by a suspend"), bSaving);
			break;
		case 13:
			if (Random.RandRange(0, 5)) break;
			++Reopened;
			TestTrue(Where + TEXT(" Close"), Game.Close());
			TestFalse(Where + TEXT(" A save that ran at close has its end"), bSaving);
			TestFalse(Where + TEXT(" The schedule ends with the session"), Game.Saves->GetSQLCheckpointState(Game.Profile.Id, State));
			bConfigured = bWanted = bPaused = bAuto = false;
			Blockers.Reset();
			if (!TestTrue(Where + TEXT(" Reopen"), Game.Open() && Game.Session->LoadContract(TEXT("UPDATE purse SET turn=turn WHERE id=2"),
				TEXT(R"({"id":"refuse","version":1,"mode":"write","expect_rows":[1],"parameters":[]})")).IsSuccess())) return false;
			break;
		default:
			Game.Session->Update();
			if (Random.RandRange(0, 1)) break;
			// Let everything finish. A wish that nothing blocks may not stay open.
			bAuto = false;
			if (bConfigured) Game.Saves->PauseSQLAutosave(Game.Profile.Id, true);
			bPaused = bConfigured;
			for (int32 I = 0; I < 4; ++I) Game.Pump();
			TestFalse(Where + TEXT(" Idle"), bSaving);
			TestTrue(Where + TEXT(" An unblocked request was served"), !bWanted || !Blockers.IsEmpty());
			TestEqual(Where + TEXT(" Last commit"), Game.Stored(), Game.Turn);
			bAuto = bConfigured && Options.IntervalSeconds > 0;
		}
		if (bConfigured && TestTrue(Where + TEXT(" State"), Game.Saves->GetSQLCheckpointState(Game.Profile.Id, State)))
			TestTrue(Where + TEXT(" State agrees with the model"), State.bSaving == bSaving && State.bAutoPaused == bPaused &&
				State.Blockers.Num() == Blockers.Num() && (!bWanted || State.bPending));
	}
	TestTrue(TEXT("Reached every kind of end"), Saved > 10 && Failed > 3 && Suspended > 5 && Reopened > 3);

	// Another profile points at the same folder. It must neither replace nor hide the saves of the first one.
	FESQLGeneration Before, After;
	const FESQLSlot Slot{Folder.Root / TEXT("auto")};
	FESQLCheckpointOptions Shared;
	Shared.Directory = Slot.Directory;
	FESQLSaveInfo Info;
	FString Message;
	TestTrue(TEXT("Saves of the first profile"), Slot.Latest(Before).IsSuccess());
	TestTrue(TEXT("Both use one folder"), Other.Saves->ConfigureSQLCheckpoints(Other.Profile.Id, Shared, Error));
	TestFalse(TEXT("The second profile is refused"), Other.Checkpoint(Info, Message));
	TestTrue(TEXT("With a reason. ") + Message, !Message.IsEmpty() && Slot.Latest(After).IsSuccess() && After.Path == Before.Path);
	AddInfo(FString::Printf(TEXT("Seed %d. %d started, %d saved, %d failed, %d suspends, %d reopened"), Seed(), Started, Saved, Failed,
		Suspended, Reopened));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPausedTimerTest, "UnrealExtendedSQL.Stress.Checkpoints.PausedTimer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressPausedTimerTest::RunTest(const FString&)
{
	using namespace ESQL::StressCheckpoints;
	// RandomSchedule found this with seed 7. A timed save finds the session busy. The game pauses the timer before the
	// next update, for example for a scene that must not be saved. No save may start until the game asks for one.
	FTestFolder Folder(TEXT("Paused"));
	FDisk Disk(Folder.Root);
	FGame Game(Folder.Root);
	Game.Profile.Limits.MaxQueueDepth = 1;
	if (!TestTrue(TEXT("Open"), Disk.IsInstalled() && Game.Owner && Game.Saves && Game.Open())) return false;
	FEvent* Resume = FPlatformProcess::GetSynchEventFromPool(true);
	ON_SCOPE_EXIT { FPlatformProcess::ReturnSynchEventToPool(Resume); };
	int32 Started = 0, Ended = 0;
	const auto Handle = Game.Saves->OnCheckpointNative.AddLambda([&](const FString&, EESQLCheckpointEvent Event,
		const FESQLSaveInfo&, const FString&) { ++(Event == EESQLCheckpointEvent::Started ? Started : Ended); });
	FESQLCheckpointOptions Options;
	Options.Directory = Folder.Root / TEXT("slot");
	Options.IntervalSeconds = 1e-6;
	FString Error;
	if (!TestTrue(TEXT("Configure"), Game.Saves->ConfigureSQLCheckpoints(Game.Profile.Id, Options, Error))) return false;
	// The disk stops the writer, so a command and a copy fill the queue.
	Disk.Fault = [Resume](ECall Call, const FString&, int64) -> uint32
	{
		if (Call == ECall::Write) Resume->Wait(20000);
		return 0;
	};
	Game.Play();
	Game.Session->CopyTo(Folder.Root / TEXT("copy.db"), [](FESQLResult){});
	Game.Session->Update();
	TestEqual(TEXT("The timed save found a full queue"), Started, 0);
	Game.Saves->PauseSQLAutosave(Game.Profile.Id, true);
	FESQLCheckpointState State;
	TestTrue(TEXT("Nothing is pending while the timer is paused"),
		Game.Saves->GetSQLCheckpointState(Game.Profile.Id, State) && !State.bPending && State.bAutoPaused);
	Resume->Trigger();
	for (int32 I = 0; I < 4; ++I) Game.Pump();
	TestEqual(TEXT("No save starts while the timer is paused"), Started, 0);
	TestTrue(TEXT("The idle schedule accepts a new configuration. ") + Error,
		Game.Saves->ConfigureSQLCheckpoints(Game.Profile.Id, Options, Error) && Game.Saves->RequestSQLCheckpoint(Game.Profile.Id));
	for (int32 I = 0; I < 4; ++I) Game.Pump();
	TestTrue(TEXT("A request still works"), Started == 1 && Ended == 1);
	Game.Saves->PauseSQLAutosave(Game.Profile.Id, false);
	// With this interval the queue is never empty again, so wait for the event and not for an idle session.
	for (const double End = FPlatformTime::Seconds() + 20; Started < 2 && FPlatformTime::Seconds() < End;)
	{
		Game.Session->Update();
		FPlatformProcess::SleepNoStats(0);
	}
	TestTrue(TEXT("The timer runs again after the pause"), Started >= 2);
	Game.Saves->OnCheckpointNative.Remove(Handle);
	Disk.Fault = {};
	Game.Close();
	return true;
}

#endif
