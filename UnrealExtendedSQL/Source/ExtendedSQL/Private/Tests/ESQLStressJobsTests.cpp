// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLJobs.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/MemoryBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

// Timed jobs under a full queue, a suspend, many queues, a long backlog, a slow worker and random histories with rollbacks.
// Pass -ESQLSeed= and -ESQLScale= for other or longer histories.
namespace ESQL::StressJobs
{
	static int32 Argument(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	struct FRig
	{
		EFTest::FScopedGameInstance Game;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Session;
		FESQLQueueOptions Options;
		TArray<FString> Files;

		explicit FRig(const TCHAR* Id)
		{
			Profile.Id = Id;
			Profile.InitialSchema = UESQLJobQueue::SQLJobSchema() + UESQLJobQueue::SQLFailedJobSchema() +
				TEXT("CREATE TABLE delivered(id TEXT PRIMARY KEY,value TEXT NOT NULL) STRICT;")
				TEXT("CREATE TABLE cancelled(id TEXT PRIMARY KEY,value TEXT NOT NULL) STRICT;")
				TEXT("CREATE TABLE gate(id INTEGER PRIMARY KEY,open INTEGER NOT NULL,noise INTEGER NOT NULL) STRICT;INSERT INTO gate VALUES(1,1,0);");
			Profile.Resident = {{TEXT("sql_jobs"), {TEXT("queue_id")}, false}, {TEXT("sql_failed_jobs"), {TEXT("queue_id")}, false},
				{TEXT("delivered"), {}, false}, {TEXT("cancelled"), {}, false}};
			Options.Queue = TEXT("work");
			Options.CompleteCommand = TEXT("deliver");
			Options.CancelCommand = TEXT("undo");
			Options.bManualClock = true;
		}

		~FRig()
		{
			if (Session) Game.GetSubsystem<UESQLSubsystem>()->CloseSession(Profile.Id);
			for (const FString& File : Files) IFileManager::Get().Delete(*File);
		}

		bool Open()
		{
			const FString Parameters = TEXT(R"("mode":"write","version":1,"expect_rows":[1],"parameters":[
				{"id":"arg_1","name":"job_id","type":"text"},{"id":"arg_2","name":"payload","type":"text"}]})");
			return Game.GetSubsystem<UESQLSubsystem>()->OpenSession(Profile, Session).IsSuccess() &&
				Session->LoadContract(TEXT("INSERT INTO delivered(id,value) SELECT :job_id,:payload WHERE (SELECT open FROM gate)=1"),
					TEXT("{\"id\":\"deliver\",") + Parameters).IsSuccess() &&
				Session->LoadContract(TEXT("INSERT INTO cancelled(id,value) VALUES(:job_id,:payload)"),
					TEXT("{\"id\":\"undo\",") + Parameters).IsSuccess();
		}

		UESQLJobQueue* Run()
		{
			auto* Queue = UESQLJobQueue::RunQueue(Game.Get(), Profile.Id, Options);
			Queue->Activate();
			return Queue;
		}

		bool Drain()
		{
			const double Deadline = FPlatformTime::Seconds() + 30;
			do
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
			return !Session->NumPending();
		}

		void Sql(const FString& Text)
		{
			FESQLCommand Command;
			Command.Statements.AddDefaulted_GetRef().Sql = Text;
			Session->Write(MoveTemp(Command), [](FESQLResult){});
		}

		// Another system that writes more than one update can take.
		int32 Fill()
		{
			int32 Accepted = 0;
			for (;; ++Accepted)
			{
				FESQLCommand Command;
				Command.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE gate SET noise=noise+1 WHERE id=1");
				if (!Session->Write(MoveTemp(Command), [](FESQLResult){})) return Accepted;
			}
		}

		// Everything accepted so far is ready before the next Update, so its replies arrive together.
		void Settle()
		{
#if ESQL_PROBE
			Session->WaitForProbe(30);
#else
			FPlatformProcess::SleepNoStats(.05f);
#endif
		}

		bool Copy(FString& Path)
		{
			Path = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressJobs-") + FGuid::NewGuid().ToString() + TEXT(".db"));
			Files.Add(Path);
			auto Saved = MakeShared<bool>(false);
			Session->CopyTo(Path, [Saved](FESQLResult R){ *Saved = R.IsSuccess(); });
			return Drain() && *Saved;
		}

		bool Reopen(const FString& Path)
		{
			Game.GetSubsystem<UESQLSubsystem>()->CloseSession(Profile.Id);
			Session.Reset();
			Profile.InitialSchema.Reset();
			Profile.SnapshotPath = Path;
			return Open();
		}
	};

	// Counts allocations of the game thread. Every block still belongs to the wrapped allocator.
	class FAllocationCount final : public FMalloc
	{
	public:
		static FAllocationCount& Get()
		{
			// Another thread can still be inside a call when counting stops, so this is never destroyed.
			static FAllocationCount* Instance = new FAllocationCount;
			return *Instance;
		}
		void Start() { Calls = 0; Inner = UE::Private::GMalloc; UE::Private::GMalloc = this; }
		int64 Stop() { UE::Private::GMalloc = Inner; return Calls; }
		virtual void* Malloc(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->Malloc(Size, Alignment); }
		virtual void* TryMalloc(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->TryMalloc(Size, Alignment); }
		virtual void* Realloc(void* Block, SIZE_T Size, uint32 Alignment) override { Note(); return Inner->Realloc(Block, Size, Alignment); }
		virtual void* TryRealloc(void* Block, SIZE_T Size, uint32 Alignment) override { Note(); return Inner->TryRealloc(Block, Size, Alignment); }
		virtual void* MallocZeroed(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->MallocZeroed(Size, Alignment); }
		virtual void* TryMallocZeroed(SIZE_T Size, uint32 Alignment) override { Note(); return Inner->TryMallocZeroed(Size, Alignment); }
		virtual void Free(void* Block) override { Inner->Free(Block); }
		virtual SIZE_T QuantizeSize(SIZE_T Count, uint32 Alignment) override { return Inner->QuantizeSize(Count, Alignment); }
		virtual bool GetAllocationSize(void* Block, SIZE_T& Size) override { return Inner->GetAllocationSize(Block, Size); }
		virtual void Trim(bool bThreads) override { Inner->Trim(bThreads); }
		virtual void SetupTLSCachesOnCurrentThread() override { Inner->SetupTLSCachesOnCurrentThread(); }
		virtual void MarkTLSCachesAsUsedOnCurrentThread() override { Inner->MarkTLSCachesAsUsedOnCurrentThread(); }
		virtual void MarkTLSCachesAsUnusedOnCurrentThread() override { Inner->MarkTLSCachesAsUnusedOnCurrentThread(); }
		virtual void ClearAndDisableTLSCachesOnCurrentThread() override { Inner->ClearAndDisableTLSCachesOnCurrentThread(); }
		virtual void UpdateStats() override { Inner->UpdateStats(); }
		virtual void GetAllocatorStats(FGenericMemoryStats& Stats) override { Inner->GetAllocatorStats(Stats); }
		virtual bool IsInternallyThreadSafe() const override { return Inner->IsInternallyThreadSafe(); }
		virtual bool ValidateHeap() override { return Inner->ValidateHeap(); }
		virtual const TCHAR* GetDescriptiveName() override { return Inner->GetDescriptiveName(); }

	private:
		void Note() { if (IsInGameThread()) ++Calls; }
		FMalloc* Inner = nullptr;
		int64 Calls = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsFull, "UnrealExtendedSQL.Stress.Jobs.FullQueue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsFull::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	FRig Rig(TEXT("jobs_full"));
	Rig.Options.CheckpointSeconds = 1;
	Rig.Options.MaxRetries = 1;
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	auto* Queue = Rig.Run();
	TMap<EESQLJobEvent, int32> Seen;
	Queue->OnJob.AddLambda([&](EESQLJobEvent Event, const FESQLJob&, const FEFResult&){ ++Seen.FindOrAdd(Event); });
	Queue->EnqueueSQLJob(TEXT("one"), TEXT("a"), 10);
	Queue->EnqueueSQLJob(TEXT("two"), TEXT("b"), 1);
	Rig.Drain();

	TestEqual(TEXT("The other system fills the queue"), Rig.Fill(), Rig.Profile.Limits.MaxQueueDepth);
	Queue->AdvanceSQLJobs(2);
	if (!TestTrue(TEXT("A checkpoint without room keeps the queue"), Rig.Drain() && !Queue->IsFinished() &&
		Queue->GetSQLJobs().Num() == 2 && Queue->GetSQLJobs()[0].Elapsed == 2)) return false;
	Rig.Fill();
	Queue->AdvanceSQLJobs(8);
	if (!TestTrue(TEXT("A completion without room is not an attempt"), Rig.Drain() && !Queue->IsFinished() &&
		Queue->GetSQLJobs().Num() == 2 && Queue->GetSQLJobs()[0].Attempts == 0)) return false;
	Queue->AdvanceSQLJobs(0);
	TestTrue(TEXT("The due job completes once there is room"), Rig.Drain() && Seen.FindRef(EESQLJobEvent::Completed) == 1);

	// The refusal of a blocked delivery arrives while another reply of the same update has just filled the queue.
	const auto Block = [&]()
	{
		FESQLCommand Command;
		Command.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE gate SET open=0 WHERE id=1");
		Rig.Session->Write(MoveTemp(Command), [&](FESQLResult){ Rig.Fill(); });
		Queue->AdvanceSQLJobs(5);
		Rig.Settle();
	};
	Block();
	if (!TestTrue(TEXT("A failed attempt without room to record it"), Rig.Drain() && !Queue->IsFinished() &&
		Queue->GetSQLJobs().Num() == 1 && Queue->GetSQLJobs()[0].Attempts == 1)) return false;
	Block();
	if (!TestTrue(TEXT("No room to archive leaves the job"), Rig.Drain() && !Queue->IsFinished())) return false;
	Queue->AdvanceSQLJobs(5);
	const auto Parked = Rig.Drain() ? Queue->GetFailedSQLJobs() : TArray<FESQLJob>();
	TestTrue(TEXT("The bounded retry still ends in the failure table"), Queue->GetSQLJobs().IsEmpty() && Parked.Num() == 1 &&
		Parked[0].JobId == TEXT("two") && Parked[0].Attempts == 2 && Seen.FindRef(EESQLJobEvent::Stopped) == 0);
	Queue->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsSuspend, "UnrealExtendedSQL.Stress.Jobs.Suspend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsSuspend::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	FRig Rig(TEXT("jobs_suspend"));
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	auto* Queue = Rig.Run();
	Queue->EnqueueSQLJob(TEXT("one"), TEXT("a"), 1);
	Rig.Sql(TEXT("UPDATE gate SET open=0"));
	Rig.Drain();
	// The platform suspends while the delivery is on the worker. Its refusal arrives inside the suspend.
	Queue->AdvanceSQLJobs(1);
	TestTrue(TEXT("Suspend"), Rig.Session->Suspend().IsSuccess());
	if (!TestTrue(TEXT("The queue survives"), Rig.Drain() && !Queue->IsFinished() && Queue->GetSQLJobs()[0].Attempts == 1)) return false;
	Rig.Sql(TEXT("UPDATE gate SET open=1"));
	Rig.Drain();
	Queue->AdvanceSQLJobs(2);
	TestTrue(TEXT("And delivers after the resume"), Rig.Drain() && Queue->GetSQLJobs().IsEmpty() &&
		Rig.Session->FindRow(TEXT("delivered"), FESQLKey({FESQLValue::Text(TEXT("one"))})));
	Queue->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsMany, "UnrealExtendedSQL.Stress.Jobs.ManyQueues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsMany::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	FRig Rig(TEXT("jobs_many"));
	Rig.Options.CheckpointSeconds = 10;
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	TArray<UESQLJobQueue*> Queues;
	const auto Start = [&](int32 Count)
	{
		Queues.Reset();
		for (int32 I = 0; I < Count; ++I)
		{
			Rig.Options.Queue = FString::Printf(TEXT("machine_%d"), I);
			Queues.Add(Rig.Run());
		}
	};
	const int32 Count = 150;
	Start(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		Queues[I]->EnqueueSQLJob(FString::Printf(TEXT("job_%d"), I), TEXT("x"), 1000);
		if (I % 100 == 99) Rig.Drain();
	}
	Rig.Drain();
	// Machines that started together also write their checkpoints together, more than the request queue can hold.
	for (auto* Queue : Queues) Queue->AdvanceSQLJobs(20);
	Rig.Drain();
	int32 Stopped = 0;
	for (const auto* Queue : Queues) Stopped += Queue->IsFinished();
	TestEqual(TEXT("Queues stopped by 150 checkpoints in one frame"), Stopped, 0);
	// Every machine is in the middle of its job when the game saves.
	for (int32 I = 0; I < Count; ++I) Queues[I]->AdvanceSQLJobs(I % 8 + .25);
	FString Path;
	if (!TestTrue(TEXT("Save with 150 running queues"), Rig.Copy(Path))) return false;
	const auto Suspended = Rig.Session->Suspend();
	TestTrue(TEXT("Suspend with 150 running queues. ") + Suspended.Message, Suspended.IsSuccess());
	if (!TestTrue(TEXT("Load the save"), Rig.Reopen(Path))) return false;
	Start(Count);
	int32 Exact = 0;
	for (int32 I = 0; I < Count; ++I)
	{
		const auto Jobs = Queues[I]->GetSQLJobs();
		Exact += Jobs.Num() == 1 && Jobs[0].JobId == FString::Printf(TEXT("job_%d"), I) && Jobs[0].Elapsed == 20 + I % 8 + .25;
	}
	TestEqual(TEXT("Every queue resumes its own progress"), Exact, Count);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsBacklog, "UnrealExtendedSQL.Stress.Jobs.Backlog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsBacklog::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	int64 PerJob[2] = {};
	const int32 Waiting[2] = {100, 5000};
	for (int32 Case = 0; Case < 2; ++Case)
	{
		FRig Rig(TEXT("jobs_backlog"));
		Rig.Profile.InitialSchema += FString::Printf(TEXT("WITH RECURSIVE i(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM i WHERE n<%d) ")
			TEXT("INSERT INTO sql_jobs(queue_id,job_id,payload,duration) SELECT 'work','job_'||n,'x',1.0 FROM i;"), Waiting[Case]);
		if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
		auto* Queue = Rig.Run();
		constexpr int32 Jobs = 50;
		for (int32 I = 0; I < Jobs; ++I)
		{
			Queue->AdvanceSQLJobs(1);
			Rig.Settle();
			auto& Count = FAllocationCount::Get();
			Count.Start();
			Rig.Session->Update();
			PerJob[Case] += Count.Stop();
			Rig.Drain(); // Outside of the test host a busy computer can need longer than Settle waits.
		}
		PerJob[Case] /= Jobs;
		TestEqual(TEXT("Jobs completed in order"), Queue->GetSQLJobs().Num(), Waiting[Case] - Jobs);
		Queue->Cancel();
	}
	AddInfo(FString::Printf(TEXT("Allocations per finished job: %lld with %d waiting, %lld with %d waiting."), PerJob[0], Waiting[0], PerJob[1], Waiting[1]));
	TestTrue(TEXT("A long queue costs the game thread no more per job"), PerJob[1] < 2 * PerJob[0]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsClock, "UnrealExtendedSQL.Stress.Jobs.SlowWorker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsClock::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	FRig Rig(TEXT("jobs_clock"));
	Rig.Profile.Limits.MaxReadSteps = MAX_int32;
	Rig.Profile.Limits.ReadTimeoutMs = 60000;
	Rig.Options.bManualClock = false;
	Rig.Options.CheckpointSeconds = .001;
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	auto* Queue = Rig.Run();
	Queue->EnqueueSQLJob(TEXT("one"), TEXT("a"), 1000);
	Rig.Drain();
	Rig.Session->Update();
	const double Before = Queue->GetSQLJobs()[0].Elapsed;
	const double Start = FPlatformTime::Seconds();
	// Each checkpoint waits behind a slow query, as it would behind a save on a slow disk.
	for (int32 I = 0; I < 10; ++I)
	{
		FESQLStatement Slow;
		Slow.Sql = TEXT("WITH RECURSIVE i(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM i WHERE n<200000) SELECT count(*) FROM i");
		Rig.Session->Read(MoveTemp(Slow), [](FESQLResult){});
		do
		{
			Rig.Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		while (Rig.Session->NumPending() > 1);
	}
	// The next update receives the last checkpoint and counts the time that passed behind it.
	Rig.Settle();
	const double Active = FPlatformTime::Seconds() - Start;
	Rig.Session->Update();
	const double Counted = Queue->GetSQLJobs()[0].Elapsed - Before;
	AddInfo(FString::Printf(TEXT("Counted %.1f%% of %.0f ms."), Counted / Active * 100, Active * 1000));
	TestTrue(TEXT("The clock runs while a checkpoint is written"), Counted > Active * .98);
	Queue->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsEdited, "UnrealExtendedSQL.Stress.Jobs.EditedByTheProject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsEdited::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	FRig Rig(TEXT("jobs_edited"));
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	auto* Queue = Rig.Run();
	for (const TCHAR* Id : {TEXT("one"), TEXT("two"), TEXT("three")}) Queue->EnqueueSQLJob(Id, TEXT("x"), 10);
	Rig.Drain();
	Queue->AdvanceSQLJobs(4);
	// A project command hurries the running job past its current progress.
	Rig.Sql(TEXT("UPDATE sql_jobs SET duration=3 WHERE job_id='one'"));
	const auto Early = Rig.Session->Suspend();
	TestTrue(TEXT("A save right after the edit. ") + Early.Message, Early.IsSuccess());
	Rig.Drain();
	const auto Later = Rig.Session->Suspend();
	TestTrue(TEXT("A save after the edit is visible. ") + Later.Message, Later.IsSuccess());
	Queue->AdvanceSQLJobs(0);
	if (!TestTrue(TEXT("The shorter job is due"), Rig.Drain() && !Queue->IsFinished() && Queue->GetSQLJobs().Num() == 2)) return false;
	// Another system removes a job while its delivery is on the way.
	Rig.Sql(TEXT("DELETE FROM sql_jobs WHERE job_id='two'"));
	Queue->AdvanceSQLJobs(10);
	if (!TestTrue(TEXT("A job that is gone does not stop the others"), Rig.Drain() && !Queue->IsFinished())) return false;
	TestNull(TEXT("Its effect rolled back"), Rig.Session->FindRow(TEXT("delivered"), FESQLKey({FESQLValue::Text(TEXT("two"))})));
	Queue->AdvanceSQLJobs(10);
	TestTrue(TEXT("The next job runs"), Rig.Drain() && Queue->GetSQLJobs().IsEmpty() &&
		Rig.Session->FindRow(TEXT("delivered"), FESQLKey({FESQLValue::Text(TEXT("three"))})));
	// Another system hands the running job to a queue that nobody runs.
	for (const TCHAR* Id : {TEXT("four"), TEXT("five")}) Queue->EnqueueSQLJob(Id, TEXT("x"), 10);
	Rig.Drain();
	Queue->AdvanceSQLJobs(4);
	Rig.Sql(TEXT("UPDATE sql_jobs SET queue_id='other' WHERE job_id='four'"));
	Rig.Drain();
	Queue->AdvanceSQLJobs(10);
	TestTrue(TEXT("A job that moved away is left alone"), Rig.Drain() && Queue->GetSQLJobs().IsEmpty() &&
		!Rig.Session->FindRow(TEXT("delivered"), FESQLKey({FESQLValue::Text(TEXT("four"))})) &&
		Rig.Session->FindRow(TEXT("delivered"), FESQLKey({FESQLValue::Text(TEXT("five"))})));
	Queue->Cancel();
	return true;
}

namespace ESQL::StressJobs
{
	struct FExpected
	{
		struct FJob
		{
			FString Id, Payload;
			double Duration = 0, Elapsed = 0;
			int64 Attempts = 0;
		};
		TArray<FJob> Jobs, Failed;
		TMap<FString, FString> Delivered, Cancelled;
		double Retry = 0, Saved = 0;
		bool bOpen = true;

		static double Delay(const FESQLQueueOptions& Options, int64 Attempts)
		{
			double Seconds = Options.RetrySeconds;
			for (int64 I = 1; I < Attempts; ++I) Seconds *= Options.RetryMultiplier;
			return !Attempts ? 0 : Options.MaxRetrySeconds > 0 ? FMath::Min(Seconds, Options.MaxRetrySeconds) : Seconds;
		}

		void Resume(const FESQLQueueOptions& Options)
		{
			// Only the stored progress of the running job survives its runner. The delay starts over.
			if (Jobs.IsEmpty()) return;
			Jobs[0].Elapsed = Saved;
			Retry = Delay(Options, Jobs[0].Attempts);
		}

		void Pop()
		{
			Jobs.RemoveAt(0);
			Retry = 0;
			Saved = Jobs.IsEmpty() ? 0 : Jobs[0].Elapsed;
		}

		// bRoom is false while the session refuses new work. Time still passes.
		void Advance(const FESQLQueueOptions& Options, double Seconds, bool bRoom)
		{
			if (Jobs.IsEmpty()) return;
			auto& Job = Jobs[0];
			Job.Elapsed = FMath::Min(Job.Duration, Job.Elapsed + Seconds);
			Retry = FMath::Max(0., Retry - Seconds);
			if (Job.Elapsed < Job.Duration || Retry > 0)
			{
				if (bRoom && Job.Elapsed - Saved >= Options.CheckpointSeconds) Saved = Job.Elapsed;
				return;
			}
			if (!bRoom) return;
			if (bOpen)
			{
				Delivered.Add(Job.Id, Job.Payload);
				Pop();
			}
			else if (Options.MaxRetries >= 0 && Job.Attempts >= Options.MaxRetries)
			{
				++Failed.Add_GetRef(Job).Attempts;
				Pop();
			}
			else
			{
				Retry = Delay(Options, ++Job.Attempts);
				Saved = Job.Elapsed;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressJobsModel, "UnrealExtendedSQL.Stress.Jobs.RandomHistories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressJobsModel::RunTest(const FString&)
{
	using namespace ESQL::StressJobs;
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	for (int32 History = 0; History < 6; ++History)
	{
		FRandomStream Random(Seed + History);
		FRig Rig(TEXT("jobs_model"));
		Rig.Options.MaxRetries = Random.RandRange(-1, 2);
		Rig.Options.RetryMultiplier = Random.RandRange(1, 2);
		Rig.Options.MaxRetrySeconds = Random.RandRange(0, 1) * 3;
		Rig.Options.CheckpointSeconds = 1.5;
		if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
		FExpected Model, SavedModel;
		FString SavedPath;
		auto* Queue = Rig.Run();
		int32 Step = 0, NextId = 0;
		FString Last;
		const auto Pick = [&](const TArray<FExpected::FJob>& From){ return Random.RandRange(0, From.Num() - 1); };
		const auto Where = [&]{ return FString::Printf(TEXT("Seed %d, step %d after %s"), Seed + History, Step, *Last); };
		const auto Check = [&]()
		{
			if (!TestTrue(Where() + TEXT(": still running"), Rig.Drain() && !Queue->IsFinished())) return false;
			const auto Jobs = Queue->GetSQLJobs();
			bool bSame = Jobs.Num() == Model.Jobs.Num();
			for (int32 I = 0; bSame && I < Jobs.Num(); ++I)
			{
				const auto& Want = Model.Jobs[I];
				bSame = Jobs[I].JobId == Want.Id && Jobs[I].Payload == Want.Payload && Jobs[I].Duration == Want.Duration &&
					Jobs[I].Elapsed == Want.Elapsed && Jobs[I].Attempts == Want.Attempts && (I || Jobs[I].RetryRemainingSeconds == Model.Retry);
			}
			if (!bSame)
			{
				FString Text = Where() + TEXT(": waiting jobs differ.");
				for (const auto& J : Jobs) Text += FString::Printf(TEXT(" got %s %g/%g x%lld r%g"), *J.JobId, J.Elapsed, J.Duration, J.Attempts, J.RetryRemainingSeconds);
				for (const auto& J : Model.Jobs) Text += FString::Printf(TEXT(" want %s %g/%g x%lld r%g"), *J.Id, J.Elapsed, J.Duration, J.Attempts, Model.Retry);
				AddError(Text);
				return false;
			}
			auto Failed = Queue->GetFailedSQLJobs();
			bSame = Failed.Num() == Model.Failed.Num();
			for (const auto& Want : Model.Failed)
				bSame &= Failed.ContainsByPredicate([&](const FESQLJob& J){ return J.JobId == Want.Id && J.Payload == Want.Payload &&
					J.Elapsed == Want.Elapsed && J.Attempts == Want.Attempts; });
			for (const auto& Pair : {MakeTuple(TEXT("delivered"), &Model.Delivered), MakeTuple(TEXT("cancelled"), &Model.Cancelled)})
			{
				TArray<FESQLTableImage> Images;
				bSame &= Rig.Session->CaptureResidents({Pair.Get<0>()}, Images) && Images[0].Rows.Num() == Pair.Get<1>()->Num();
				if (bSame) for (const auto& Row : Images[0].Rows)
					bSame &= Pair.Get<1>()->FindRef(Row[0].TextValue) == Row[1].TextValue;
			}
			return TestTrue(Where() + TEXT(": failures and effects match"), bSame);
		};
		const int32 Steps = 400 * Scale;
		for (Step = 0; Step < Steps; ++Step)
		{
			const int32 Kind = Random.RandRange(0, 99);
			if (Kind < 22 && Model.Jobs.Num() < 12)
			{
				Last = TEXT("enqueue");
				for (int32 I = Random.RandRange(1, 3); I > 0; --I)
				{
					auto& Job = Model.Jobs.AddDefaulted_GetRef();
					Job.Id = FString::Printf(TEXT("job_%d"), NextId++);
					Job.Payload = FString::Printf(TEXT("p%d"), Random.RandRange(0, 9));
					Job.Duration = Random.RandRange(0, 6) * .5;
					if (Model.Jobs.Num() == 1) Model.Retry = Model.Saved = 0;
					if (!TestTrue(Where() + TEXT(": submitted"), Queue->EnqueueSQLJob(Job.Id, Job.Payload, Job.Duration))) return false;
				}
			}
			else if (Kind < 25 && (Model.Jobs.Num() || Model.Failed.Num()))
			{
				Last = TEXT("a reserved id");
				const auto& From = Model.Jobs.Num() ? Model.Jobs : Model.Failed;
				Queue->EnqueueSQLJob(From[Pick(From)].Id, TEXT("other"), 0);
			}
			else if (Kind < 62)
			{
				const double Seconds = Random.RandRange(0, 8) * .25;
				const bool bRoom = Random.RandRange(0, 5) != 0;
				Last = FString::Printf(TEXT("%s %g s"), bRoom ? TEXT("advance") : TEXT("advance with a full queue"), Seconds);
				if (!bRoom) Rig.Fill();
				if (!TestTrue(Where() + TEXT(": clock accepted"), Queue->AdvanceSQLJobs(Seconds))) return false;
				Model.Advance(Rig.Options, Seconds, bRoom);
			}
			else if (Kind < 70)
			{
				Last = TEXT("gate");
				Model.bOpen = !Model.bOpen;
				Rig.Sql(FString::Printf(TEXT("UPDATE gate SET open=%d"), int32(Model.bOpen)));
			}
			else if (Kind < 75 && Model.Jobs.Num())
			{
				Last = TEXT("cancel");
				const int32 Index = Pick(Model.Jobs);
				if (!TestTrue(Where() + TEXT(": cancel accepted"), Queue->CancelSQLJob(Model.Jobs[Index].Id))) return false;
				Model.Cancelled.Add(Model.Jobs[Index].Id, Model.Jobs[Index].Payload);
				if (Index) Model.Jobs.RemoveAt(Index);
				else Model.Pop();
			}
			else if (Kind < 80 && Model.Failed.Num())
			{
				const int32 Index = Pick(Model.Failed);
				const bool bDiscard = Random.RandRange(0, 1) != 0, bRestart = Random.RandRange(0, 1) != 0;
				Last = bDiscard ? TEXT("discard") : TEXT("recover");
				const auto Failures = Queue->GetFailedSQLJobs();
				const auto* Entry = Failures.FindByPredicate([&](const FESQLJob& J){ return J.JobId == Model.Failed[Index].Id; });
				const FString Failure = Entry ? Entry->FailureId : FString();
				if (!TestTrue(Where() + TEXT(": failure resolved"), bDiscard ? Queue->DiscardFailedSQLJob(Failure) : Queue->RetryFailedSQLJob(Failure, bRestart))) return false;
				auto Job = Model.Failed[Index];
				Model.Failed.RemoveAt(Index);
				if (!bDiscard)
				{
					Job.Attempts = 0;
					if (bRestart) Job.Elapsed = 0;
					Model.Jobs.Add(Job);
					if (Model.Jobs.Num() == 1) { Model.Retry = 0; Model.Saved = Job.Elapsed; }
				}
			}
			else if (Kind < 83 && Model.Jobs.Num())
			{
				Last = TEXT("a deleted head with its delivery on the way");
				Rig.Sql(FString::Printf(TEXT("DELETE FROM sql_jobs WHERE job_id='%s'"), *Model.Jobs[0].Id));
				Queue->AdvanceSQLJobs(100);
				Model.Pop();
			}
			else if (Kind < 86 && Model.Jobs.Num() && Model.Jobs[0].Duration > Model.Saved)
			{
				Last = TEXT("a hurried head");
				auto& Job = Model.Jobs[0];
				Job.Duration = (Job.Duration + Model.Saved) / 2;
				Job.Elapsed = FMath::Min(Job.Elapsed, Job.Duration);
				Rig.Sql(FString::Printf(TEXT("UPDATE sql_jobs SET duration=%.17g WHERE job_id='%s'"), Job.Duration, *Job.Id));
			}
			else if (Kind < 90)
			{
				Last = TEXT("suspend");
				if (!TestTrue(Where() + TEXT(": suspended"), Rig.Session->Suspend().IsSuccess())) return false;
				if (Model.Jobs.Num()) Model.Saved = Model.Jobs[0].Elapsed;
			}
			else if (Kind < 93)
			{
				Last = TEXT("restart");
				Queue->Cancel();
				Queue = Rig.Run();
				Model.Resume(Rig.Options);
			}
			else if (Kind < 96)
			{
				Last = TEXT("save");
				if (!TestTrue(Where() + TEXT(": saved"), Rig.Copy(SavedPath))) return false;
				if (Model.Jobs.Num()) Model.Saved = Model.Jobs[0].Elapsed;
				SavedModel = Model;
			}
			else if (Kind < 98 && !SavedPath.IsEmpty())
			{
				Last = TEXT("load");
				if (!TestTrue(Where() + TEXT(": loaded"), Rig.Reopen(SavedPath) && Queue->IsFinished())) return false;
				Queue = Rig.Run();
				Model = SavedModel;
				Model.Resume(Rig.Options);
			}
			if (!Check()) return false;
		}
		Queue->Cancel();
	}
	return true;
}

#endif
