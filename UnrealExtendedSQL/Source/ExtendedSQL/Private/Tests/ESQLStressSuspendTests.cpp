// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressDisk.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSession.h"
#include "ESQLSubsystem.h"
#include "ESQLWrites.h"
#include "HAL/Event.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::StressSuspend
{
	using namespace StressDisk;

	struct FWorldFixture
	{
		FESQLWorldPlan Plan;
		FESQLProfile Profile;
		FESQLSlot Slot;
		TSharedPtr<FESQLSession> Session;

		/** Rows of about 1 KB give the world a size. */
		FWorldFixture(const FString& Root, int32 Rows)
		{
			Slot.Directory = Root / TEXT("slot");
			Plan.ProfileId = TEXT("camp");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = TEXT("CREATE TABLE place(id INTEGER PRIMARY KEY,x INTEGER NOT NULL) STRICT;")
				TEXT("CREATE TABLE entry(id INTEGER PRIMARY KEY) STRICT;CREATE TABLE bulk(id INTEGER PRIMARY KEY,body TEXT NOT NULL) STRICT;");
			Release.WorldSeed = FString::Printf(TEXT("INSERT INTO place VALUES(1,0) ON CONFLICT(id) DO NOTHING;")
				TEXT("INSERT INTO bulk WITH RECURSIVE n(id) AS (SELECT 1 UNION ALL SELECT id+1 FROM n WHERE id<%d) ")
				TEXT("SELECT id,printf('%%01000d',id) FROM n WHERE true ON CONFLICT(id) DO NOTHING;"), FMath::Max(1, Rows));
			Profile.Id = Plan.ProfileId;
			Profile.Path = Root / TEXT("live.db");
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			// The default of 50 ms would make these tests depend on the load of the machine.
			Profile.Limits.ReadTimeoutMs = 60000;
		}
		~FWorldFixture() { if (Session) Session->Close(); }

		bool Start()
		{
			FESQLUpgradeReport Report;
			return FESQLWorld::Prepare(Plan, {}, Profile.Path, Report).IsSuccess() && Open();
		}
		bool Open()
		{
			Session.Reset();
			return FESQLSession::Open(Profile, Session).IsSuccess();
		}
		bool Pump()
		{
			const double End = FPlatformTime::Seconds() + 60;
			while (Session->NumPending() && FPlatformTime::Seconds() < End)
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			return Session->NumPending() == 0;
		}
		int64 Scalar(const FString& Sql)
		{
			int64 Value = -1;
			FESQLStatement Query;
			Query.Sql = Sql;
			Session->Read(MoveTemp(Query), [&Value](FESQLResult Result)
			{
				if (Result.IsSuccess() && Result.Rows.Num() == 1) Value = Result.Rows[0][0].IntegerValue;
			});
			Pump();
			return Value;
		}
		int64 Insert(int64 Id, FESQLSession::FCallback Callback)
		{
			FESQLCommand Command;
			auto& Step = Command.Statements.AddDefaulted_GetRef();
			Step.Sql = TEXT("INSERT INTO entry VALUES(:id)");
			Step.Parameters.Add(TEXT("id"), FESQLValue::Integer(Id));
			return Session->Write(MoveTemp(Command), MoveTemp(Callback));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCollectedTest, "UnrealExtendedSQL.Stress.Suspend.CollectedValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCollectedTest::RunTest(const FString&)
{
	using namespace ESQL::StressSuspend;
	FTestFolder Folder(TEXT("Collected"));
	FWorldFixture World(Folder.Root, 1);
	if (!TestTrue(TEXT("Start"), World.Start())) return false;
	// The position is offered once per change, as a system does that tracks what it has already handed over.
	int64 Position = 0, Handed = 0;
	World.Session->OnCollect().AddLambda([&](FESQLCommand& Command)
	{
		if (Handed == Position) return;
		auto& Step = Command.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("UPDATE place SET x=:x WHERE id=1");
		Step.Parameters.Add(TEXT("x"), FESQLValue::Integer(Position));
		Step.ExpectedChanges = 1;
		Handed = Position;
	});
	FRandomStream Random(Seed());
	int64 Entry = 0;
	int32 Copies = 0, Cancelled = 0, Suspends = 0, Answers = 0, Requests = 0;
	for (int32 Step = 0; Step < 300 * Scale() && !HasAnyErrors(); ++Step)
	{
		const FString Where = FString::Printf(TEXT("Seed %d step %d."), Seed(), Step);
		if (Random.RandRange(0, 2)) ++Position;
		for (int32 Left = Random.RandRange(0, 6); Left > 0; --Left)
			World.Insert(++Entry, [](FESQLResult){});
		int64 Ticket = 0;
		const int32 Kind = Random.RandRange(0, 3);
		const auto Reply = [&](const FESQLResult& Result)
		{
			++Answers;
			if (Result.Status == EESQLStatus::Cancelled) ++Cancelled;
			else TestTrue(Where + TEXT(" Copy. ") + Result.Message, Result.IsSuccess());
		};
		if (Kind == 0) Ticket = World.Session->CopyTo(Folder.Root / FString::Printf(TEXT("copy_%d.db"), Step), Reply);
		else if (Kind == 1)
		{
			World.Slot.Retain = 2;
			Ticket = World.Session->SaveSlot(World.Slot, {}, [Reply](FESQLResult Result, FESQLGeneration) { Reply(Result); });
		}
		Requests += Ticket != 0;
		Copies += Ticket != 0;
		if (Ticket && Random.RandRange(0, 1)) World.Session->Cancel(Ticket);
		if (Random.RandRange(0, 3) == 0)
		{
			++Suspends;
			const auto Result = World.Session->Suspend();
			TestTrue(Where + TEXT(" Suspend. ") + Result.Message, Result.IsSuccess());
			TestEqual(Where + TEXT(" The world holds the current position after suspend"), World.Scalar(TEXT("SELECT x FROM place")), Position);
		}
		else if (Random.RandRange(0, 1))
		{
			TestTrue(Where + TEXT(" Drain"), World.Pump());
			TestEqual(Where + TEXT(" Every position a collector handed over is stored"), World.Scalar(TEXT("SELECT x FROM place")), Handed);
		}
	}
	TestTrue(TEXT("Close"), World.Session->Close().IsSuccess());
	TestEqual(TEXT("One answer per copy"), Answers, Requests);
	TestTrue(TEXT("Reopen"), World.Open());
	TestEqual(TEXT("The last position survives"), World.Scalar(TEXT("SELECT x FROM place")), Position);
	TestTrue(TEXT("Copies were cancelled and suspends ran"), Cancelled > 10 && Suspends > 10);
	AddInfo(FString::Printf(TEXT("Seed %d. %d copies, %d cancelled, %d suspends"), Seed(), Copies, Cancelled, Suspends));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDroppedCopyTest, "UnrealExtendedSQL.Stress.Suspend.DroppedCopy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressDroppedCopyTest::RunTest(const FString&)
{
	using namespace ESQL::StressSuspend;
	// Suspend while a copy of an 8 MB world is at different stages. The rest of the copy is useless work that the
	// platform's time limit pays for, so the writer must reach the flush after a small part of it.
	constexpr int32 Rows = 7000;
	for (const int32 Stage : {5, 400, 1700})
	{
		FTestFolder Folder(TEXT("Dropped"));
		FDisk Disk(Folder.Root);
		FWorldFixture World(Folder.Root, Rows);
		if (!TestTrue(TEXT("Start"), Disk.IsInstalled() && World.Start())) return false;
		FESQLResult Saved;
		World.Session->SaveSlot(World.Slot, {}, [&](FESQLResult Result, FESQLGeneration) { Saved = MoveTemp(Result); });
		World.Pump();
		if (!TestTrue(TEXT("First copy. ") + Saved.Message, Saved.IsSuccess())) return false;
		const int32 Pages = int32(IFileManager::Get().FileSize(*World.Profile.Path) / 4096);

		FEvent* Reached = FPlatformProcess::GetSynchEventFromPool(true);
		FEvent* Resume = FPlatformProcess::GetSynchEventFromPool(true);
		TAtomic<int32> Writes{0}, After{0}, Syncs{0};
		TAtomic<bool> bStopped{false};
		Disk.Fault = [&](ECall Call, const FString& Path, int64) -> uint32
		{
			if (!Path.Contains(TEXT(".tmp"))) return 0;
			if (bStopped.Load())
			{
				if (Call == ECall::Read || Call == ECall::Write) ++After;
				if (Call == ECall::Sync) ++Syncs;
				return 0;
			}
			if (Call == ECall::Write && ++Writes == Stage)
			{
				Reached->Trigger();
				Resume->Wait(20000);
				bStopped.Store(true);
			}
			return 0;
		};
		int32 Replies = 0;
		World.Session->SaveSlot(World.Slot, {}, [&](FESQLResult Result, FESQLGeneration) { ++Replies; Saved = MoveTemp(Result); });
		TestTrue(TEXT("The copy reached its stage"), Reached->Wait(20000));
		// Suspend marks the copy before it collects for the flush. Let the writer continue only then.
		const auto Handle = World.Session->OnCollect().AddLambda([Resume](FESQLCommand&) { Resume->Trigger(); });
		const double Start = FPlatformTime::Seconds();
		const auto Result = World.Session->Suspend(60);
		const double Milliseconds = (FPlatformTime::Seconds() - Start) * 1000;
		World.Session->OnCollect().Remove(Handle);
		Disk.Fault = {};
		TestTrue(TEXT("Suspended. ") + Result.Message, Result.IsSuccess());
		TestTrue(TEXT("The copy was dropped. ") + Saved.Message, Replies == 1 && Saved.Status == EESQLStatus::Cancelled);
		TestTrue(FString::Printf(TEXT("Stage %d. The dropped copy still read or wrote %d pages of a world with %d, and synced %d times"),
			Stage, After.Load(), Pages, Syncs.Load()), After.Load() < Pages / 4);
		FESQLGeneration Found;
		TestTrue(TEXT("The previous copy stays"), World.Slot.Latest(Found).IsSuccess() && Found.Number == 1);
		TestTrue(TEXT("The next copy works"), (World.Session->SaveSlot(World.Slot, {}, [&](FESQLResult Next, FESQLGeneration)
			{ Saved = MoveTemp(Next); }), World.Pump()) && Saved.IsSuccess());
		AddInfo(FString::Printf(TEXT("Stage %d of %d pages. %d page calls after suspend, %.1f ms"), Stage, Pages, After.Load(), Milliseconds));
		World.Session->Close();
		FPlatformProcess::ReturnSynchEventToPool(Reached);
		FPlatformProcess::ReturnSynchEventToPool(Resume);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSlowDiskTest, "UnrealExtendedSQL.Stress.Suspend.SlowDisk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressSlowDiskTest::RunTest(const FString&)
{
	using namespace ESQL::StressSuspend;
	// A disk that stops answering for a moment makes suspend run out of time. Nothing accepted may be lost or answered twice.
	FTestFolder Folder(TEXT("Slow"));
	FDisk Disk(Folder.Root);
	FWorldFixture World(Folder.Root, 1);
	if (!TestTrue(TEXT("Start"), Disk.IsInstalled() && World.Start())) return false;
	FEvent* Resume = FPlatformProcess::GetSynchEventFromPool(true);
	ON_SCOPE_EXIT { FPlatformProcess::ReturnSynchEventToPool(Resume); };
	int64 Position = 0;
	World.Session->OnCollect().AddLambda([&](FESQLCommand& Command)
	{
		auto& Step = Command.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("UPDATE place SET x=:x WHERE id=1");
		Step.Parameters.Add(TEXT("x"), FESQLValue::Integer(Position));
	});
	FRandomStream Random(Seed());
	int64 Entry = 0;
	int32 Expired = 0;
	for (int32 Round = 0; Round < 12 * Scale() && !HasAnyErrors(); ++Round)
	{
		const FString Where = FString::Printf(TEXT("Seed %d round %d."), Seed(), Round);
		TArray<int32> Answers;
		const int32 Writes = Random.RandRange(1, 5);
		Answers.Init(0, Writes);
		TAtomic<int32> Until{Random.RandRange(1, 12)};
		Resume->Reset();
		Disk.Fault = [&](ECall Call, const FString& Path, int64) -> uint32
		{
			if (Path.StartsWith(TEXT("live.db")) && --Until == 0) Resume->Wait(20000);
			return 0;
		};
		for (int32 I = 0; I < Writes; ++I)
			World.Insert(++Entry, [&Answers, I](FESQLResult Result) { Answers[I] += Result.IsSuccess() ? 1 : 100; });
		++Position;
		const auto First = World.Session->Suspend(.03);
		TestTrue(Where + TEXT(" A suspend that ran out of time says so. ") + First.Message,
			First.IsSuccess() || First.Status == EESQLStatus::OutcomeUnknown);
		if (!First.IsSuccess())
		{
			++Expired;
			TestTrue(Where + TEXT(" Still open and draining"), World.Session->IsOpen() && World.Session->NumPending() > 0);
			World.Session->Update();
		}
		Resume->Trigger();
		++Position;
		const bool bClose = Round % 3 == 2;
		const auto Second = bClose ? World.Session->Close() : World.Session->Suspend(20);
		TestTrue(Where + TEXT(" The next barrier finishes the work. ") + Second.Message, Second.IsSuccess());
		for (const int32 Answer : Answers) TestEqual(Where + TEXT(" One successful answer per write"), Answer, 1);
		Disk.Fault = {};
		if (bClose)
		{
			TestFalse(Where + TEXT(" A clean close leaves no log"), IFileManager::Get().FileExists(*(World.Profile.Path + TEXT("-wal"))));
			if (!TestTrue(Where + TEXT(" Reopen"), World.Open())) return false;
			World.Session->OnCollect().AddLambda([&](FESQLCommand& Command)
			{
				auto& Step = Command.Statements.AddDefaulted_GetRef();
				Step.Sql = TEXT("UPDATE place SET x=:x WHERE id=1");
				Step.Parameters.Add(TEXT("x"), FESQLValue::Integer(Position));
			});
		}
		TestEqual(Where + TEXT(" Last collected position"), World.Scalar(TEXT("SELECT x FROM place")), Position);
		TestEqual(Where + TEXT(" Every write"), World.Scalar(TEXT("SELECT count(*) FROM entry")), Entry);
	}
	TestTrue(TEXT("Some suspends ran out of time"), Expired > 2);
	World.Session->Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressWaitingWorkTest, "UnrealExtendedSQL.Stress.Suspend.WaitingWork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressWaitingWorkTest::RunTest(const FString&)
{
	using namespace ESQL::StressSuspend;
	// Close or suspend a world with a full queue, half of the time on a disk that starts to refuse writes. Every caller
	// gets one answer, and the reopened world and every copy agree with all of them.
	FTestFolder Folder(TEXT("Waiting"));
	FDisk Disk(Folder.Root);
	FWorldFixture World(Folder.Root, 1);
	if (!TestTrue(TEXT("Start"), Disk.IsInstalled() && World.Start())) return false;
	World.Slot.Retain = 2;
	FRandomStream Random(Seed());
	// Entry 0 exists from the start. Adding it again is the refused command.
	TSet<int64> Stored = {0};
	World.Insert(0, [](FESQLResult){});
	int64 Entry = 0, Published = 0;
	int32 Faults = 0, Unknown = 0, Copies = 0, Refused = 0;
	for (int32 Round = 0; Round < 60 * Scale() && !HasAnyErrors(); ++Round)
	{
		const FString Where = FString::Printf(TEXT("Seed %d round %d."), Seed(), Round);
		struct FCall
		{
			int64 Id = 0;
			FString File;
			bool bSlot = false, bCancelled = false;
			int32 Answers = 0;
			FESQLResult Result;
			int64 Generation = 0;
		};
		TArray<FCall> Calls;
		Calls.SetNum(Random.RandRange(1, 40));
		const bool bFault = Random.RandRange(0, 1) == 1;
		const bool bOnce = Random.RandRange(0, 1) == 1;
		TAtomic<int32> Left{Random.RandRange(1, 60)};
		TAtomic<bool> bHit{false};
		if (bFault) Disk.Fault = [&](ECall Call, const FString&, int64 Growth) -> uint32
		{
			if (Call == ECall::Close || Call == ECall::Read || Call == ECall::Open || --Left > 0 || (bOnce && bHit.Load())) return 0;
			bHit.Store(true);
			return Growth > 0 ? ERROR_DISK_FULL : ERROR_IO_DEVICE;
		};
		TMap<int64, int32> Tickets;
		for (int32 I = 0; I < Calls.Num(); ++I)
		{
			FCall& Call = Calls[I];
			const auto Answer = [&Call](FESQLResult Result) { ++Call.Answers; Call.Result = MoveTemp(Result); };
			int64 Ticket = 0;
			switch (Random.RandRange(0, 9))
			{
			case 0:
				Call.File = Folder.Root / FString::Printf(TEXT("copy_%d_%d.db"), Round, I);
				Ticket = World.Session->CopyTo(Call.File, Answer);
				break;
			case 1:
				Call.bSlot = true;
				Ticket = World.Session->SaveSlot(World.Slot, {}, [&Call](FESQLResult Result, FESQLGeneration Generation)
				{
					++Call.Answers;
					Call.Result = MoveTemp(Result);
					Call.Generation = Generation.Number;
				});
				break;
			case 2:
			{
				FESQLStatement Query;
				Query.Sql = TEXT("SELECT count(*) FROM entry");
				Ticket = World.Session->Read(MoveTemp(Query), Answer);
				break;
			}
			default:
				Call.Id = Random.RandRange(0, 7) ? ++Entry : -1;
				Ticket = World.Insert(FMath::Max<int64>(0, Call.Id), Answer);
			}
			TestTrue(Where + TEXT(" Accepted"), Ticket != 0);
			if (Random.RandRange(0, 9) == 0) Call.bCancelled = World.Session->Cancel(Ticket);
			if (Random.RandRange(0, 14) == 0) World.Session->Update();
			if (Random.RandRange(0, 29) == 0) World.Session->Suspend(60);
		}
		if (Random.RandRange(0, 2) == 0) World.Session->Suspend(60);
		const auto Closed = World.Session->Close();
		TestTrue(Where + TEXT(" A close without a fault succeeds. ") + Closed.Message, Closed.IsSuccess() || bHit.Load());
		Faults += bHit.Load();
		Disk.Fault = {};
		if (Random.RandRange(0, 2) == 0)
		{
			// The disk is still unwell at the next start. That start may fail, but it may not lose anything.
			Left = Random.RandRange(1, 12);
			Disk.Fault = [&](ECall Call, const FString&, int64) -> uint32
			{
				return Call != ECall::Close && --Left == 0 ? ERROR_IO_DEVICE : 0;
			};
			if (World.Open()) World.Session->Close();
			Disk.Fault = {};
		}
		if (!TestTrue(Where + TEXT(" The world opens again"), World.Open())) return false;
		TSet<int64> Found;
		FESQLStatement All;
		All.Sql = TEXT("SELECT group_concat(id) FROM entry");
		FString List;
		World.Session->Read(All, [&List](FESQLResult Result) { if (Result.IsSuccess()) List = Result.Rows[0][0].TextValue; });
		World.Pump();
		const auto Parse = [](const FString& Text, TSet<int64>& Out)
		{
			TArray<FString> Ids;
			Text.ParseIntoArray(Ids, TEXT(","));
			for (const FString& Id : Ids) Out.Add(FCString::Atoi64(*Id));
		};
		Parse(List, Found);
		for (const FCall& Call : Calls)
		{
			const FString What = FString::Printf(TEXT("%s Call %d entry %lld %s. %d %s"), *Where, int32(&Call - Calls.GetData()), Call.Id,
				Call.File.IsEmpty() ? Call.bSlot ? TEXT("save") : TEXT("") : TEXT("copy"), int32(Call.Result.Status), *Call.Result.Message);
			TestEqual(What + TEXT(" One answer"), Call.Answers, 1);
			const bool bUnknown = Call.Result.Status == EESQLStatus::OutcomeUnknown;
			Unknown += bUnknown;
			if (Call.bCancelled) TestTrue(What + TEXT(" A cancelled call does not succeed"), !Call.Result.IsSuccess());
			if (Call.Id > 0 && !bUnknown)
				TestEqual(What + TEXT(" The answer matches the world"), Found.Contains(Call.Id), Call.Result.IsSuccess());
			if (Call.Id < 0 && !bFault) Refused += Call.Result.Status == EESQLStatus::Constraint;
			if (Call.bSlot && Call.Result.IsSuccess()) Published = FMath::Max(Published, Call.Generation);
			if (Call.File.IsEmpty()) continue;
			TestEqual(What + TEXT(" A file exists exactly for a successful copy"),
				IFileManager::Get().FileExists(*Call.File), Call.Result.IsSuccess());
			if (!Call.Result.IsSuccess()) continue;
			// The copy holds what was accepted before it and nothing that came later.
			++Copies;
			FESQLProfile Reader;
			Reader.Id = World.Plan.ProfileId;
			Reader.SnapshotPath = Call.File;
			Reader.bManagedWorld = true;
			Reader.Limits.ReadTimeoutMs = 60000;
			TSharedPtr<FESQLSession> Copy;
			if (!TestTrue(What + TEXT(" The copy opens"), FESQLSession::Open(Reader, Copy).IsSuccess())) continue;
			FString Text;
			Copy->Read(All, [&Text](FESQLResult Result) { if (Result.IsSuccess()) Text = Result.Rows[0][0].TextValue; });
			Copy->Close();
			TSet<int64> Held, Expected = Stored;
			Parse(Text, Held);
			for (const FCall& Earlier : Calls)
			{
				if (&Earlier == &Call) break;
				if (Earlier.Id > 0 && Earlier.Result.IsSuccess()) Expected.Add(Earlier.Id);
			}
			TestTrue(What + TEXT(" The copy holds exactly the work before it"), Held.Num() == Expected.Num() && Held.Includes(Expected));
		}
		for (const int64 Id : Stored) TestTrue(FString::Printf(TEXT("%s Entry %lld from an earlier round"), *Where, Id), Found.Contains(Id));
		Stored = MoveTemp(Found);
		if (Published)
		{
			FESQLGeneration Latest;
			const auto Result = World.Slot.Latest(Latest);
			TestTrue(FString::Printf(TEXT("%s Save %lld or a later one opens. %lld %s"), *Where, Published, Latest.Number, *Result.Message),
				Result.IsSuccess() && Latest.Number >= Published);
		}
	}
	TestTrue(TEXT("Reached faults, refusals and copies"), Faults > 10 && Copies > 10 && Refused > 5);
	AddInfo(FString::Printf(TEXT("Seed %d. %lld entries, %d faults, %d unknown outcomes, %d copies"), Seed(), Entry, Faults, Unknown, Copies));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRefusedFrameTest, "UnrealExtendedSQL.Stress.Suspend.RefusedFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressRefusedFrameTest::RunTest(const FString&)
{
	using namespace ESQL::StressSuspend;
	// One system hands in a frame transaction that the session cannot take. The rest of the world still has to be
	// collected and synced before the platform stops the process.
	FTestFolder Folder(TEXT("Frame"));
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	auto* Frames = Game.GetSubsystem<UESQLFrameWriter>();
	if (!Owner || !Frames) return false;
	for (const bool bFull : {false, true})
	{
		const FString Where = bFull ? TEXT("Full queue.") : TEXT("Unknown command.");
		FWorldFixture World(Folder.Root / (bFull ? TEXT("full") : TEXT("unknown")), 1);
		if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(World.Profile.Path), true)) return false;
		World.Profile.Limits.MaxQueueDepth = 8;
		FESQLUpgradeReport Report;
		if (!TestTrue(TEXT("Start"), FESQLWorld::Prepare(World.Plan, {}, World.Profile.Path, Report).IsSuccess() &&
			Owner->OpenSession(World.Profile, World.Session).IsSuccess())) return false;
		if (!TestTrue(TEXT("Command"), World.Session->LoadContract(TEXT("INSERT INTO entry VALUES(1000)"),
			TEXT(R"({"id":"add","version":1,"mode":"write","expect_rows":[1],"parameters":[]})")).IsSuccess())) return false;
		World.Session->OnCollect().AddLambda([](FESQLCommand& Command)
		{
			Command.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE place SET x=77 WHERE id=1");
		});
		int32 Done = 0, FrameAnswers = 0;
		const int32 Writes = bFull ? 8 : 2;
		for (int32 I = 1; I <= Writes; ++I)
			World.Insert(I, [&Done](FESQLResult Result) { Done += Result.IsSuccess(); });
		FESQLNamedCommand Call;
		Call.Command = bFull ? TEXT("add") : TEXT("missing");
		Frames->Enqueue(World.Session.ToSharedRef(), TEXT("trade"), {Call}, [&](FESQLResult Result)
		{
			++FrameAnswers;
			TestFalse(Where + TEXT(" The frame transaction is refused"), Result.IsSuccess());
		});
		const auto Result = World.Session->Suspend(20);
		TestEqual(Where + TEXT(" Its owner has the answer"), FrameAnswers, 1);
		TestEqual(Where + TEXT(" The caller learns about a group without room"), Result.IsSuccess(), !bFull);
		TestTrue(Where + TEXT(" Accepted work was drained. ") + Result.Message, Done == Writes && World.Session->NumPending() == 0);
		TestTrue(Where + TEXT(" The log was written back"), IFileManager::Get().FileSize(*(World.Profile.Path + TEXT("-wal"))) <= 0);
		TestEqual(Where + TEXT(" The collected position is stored"), World.Scalar(TEXT("SELECT x FROM place")), int64(77));
		TestTrue(Where + TEXT(" The next suspend is clean"), World.Session->Suspend(20).IsSuccess());
		Owner->CloseSession(World.Profile.Id);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressFullDiskSuspendTest, "UnrealExtendedSQL.Stress.Suspend.FullDisk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressFullDiskSuspendTest::RunTest(const FString&)
{
	using namespace ESQL::StressSuspend;
	// DiskFaults found this at one of its fill levels. The disk is full when the platform suspends the game. The answer has
	// to name that, or the game cannot tell the player what to do. Everything acknowledged before is still there.
	for (const bool bClose : {false, true})
	{
		const FString Where = bClose ? TEXT("Close.") : TEXT("Suspend.");
		FTestFolder Folder(TEXT("FullDisk"));
		FDisk Disk(Folder.Root);
		FWorldFixture World(Folder.Root, 1);
		if (!TestTrue(TEXT("Start"), Disk.IsInstalled() && World.Start())) return false;
		int32 Done = 0;
		for (int32 I = 1; I <= 5; ++I) World.Insert(I, [&Done](FESQLResult Result) { Done += Result.IsSuccess(); });
		World.Pump();
		World.Session->OnCollect().AddLambda([](FESQLCommand& Command)
		{
			Command.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE place SET x=x+1 WHERE id=1");
		});
		Disk.Fault = [](ECall, const FString&, int64 Growth) -> uint32 { return Growth > 0 ? ERROR_DISK_FULL : 0; };
		const auto Result = bClose ? World.Session->Close() : World.Session->Suspend(20);
		TestFalse(Where + TEXT(" Not a success"), Result.IsSuccess());
		TestTrue(FString::Printf(TEXT("%s The full disk is named. Status %d, SQLite %d, %s"), *Where, int32(Result.Status),
			Result.SQLiteCode, *Result.Message), (Result.SQLiteCode & 0xff) == SQLITE_FULL || Result.Message.Contains(TEXT("full")));
		World.Session->Close();
		Disk.Fault = {};
		TestTrue(Where + TEXT(" Opens again"), World.Open());
		TestEqual(Where + TEXT(" Every acknowledged write"), World.Scalar(TEXT("SELECT count(*) FROM entry")), int64(Done));
	}
	return true;
}

#endif
