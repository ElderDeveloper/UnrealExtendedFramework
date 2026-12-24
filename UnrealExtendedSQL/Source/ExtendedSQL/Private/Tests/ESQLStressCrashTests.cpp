// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressDisk.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLSession.h"
#include "ESQLSubsystem.h"
#include "IncludeSQLite.h"
#include "GameFramework/SaveGame.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::StressCrash
{
	using namespace StressDisk;

	/** The complete content of the world at one revision. */
	struct FState
	{
		int64 Turn = 0;
		int64 Place = 0;
		bool operator==(const FState& Other) const { return Turn == Other.Turn && Place == Other.Place; }
	};

	/** Epoch and revision name a state, so a reopened file can be compared with what was really committed there. */
	using FHistory = TMap<TPair<int64, int64>, TArray<FState, TInlineAllocator<1>>>;

	struct FFound
	{
		int64 Epoch = 0, Revision = -1;
		FState State;
	};

	/** What callers were told before a crash. */
	struct FTold
	{
		bool bWorld = false, bGone = false, bGoneStarted = false;
		int64 Commit = 0, Synced = 0;
		TMap<FString, int64> Slots;

		explicit FTold(TConstArrayView<FStep> Steps)
		{
			for (const FStep& Step : Steps)
			{
				if (Step.Kind != ECall::Note) continue;
				TArray<FString> Words;
				Step.Path.ParseIntoArrayWS(Words);
				if (Words[0] == TEXT("world")) bWorld = true;
				else if (Words[0] == TEXT("commit")) Commit = FCString::Atoi64(*Words[1]);
				else if (Words[0] == TEXT("sync")) Synced = Commit = FCString::Atoi64(*Words[1]);
				else if (Words[0] == TEXT("slot")) Slots.Add(Words[1], FCString::Atoi64(*Words[2]));
				else if (Words[0] == TEXT("deleting")) bGoneStarted = true;
				else if (Words[0] == TEXT("gone")) bGone = true;
			}
		}
	};

	struct FVoyage
	{
		FString Root;
		FESQLWorldPlan Plan;
		FESQLProfile Profile;
		FESQLSlot Main, Pair, Gone;
		TSharedPtr<FESQLSession> Session;
		FState Now;
		int64 Epoch = 1;
		int64 Place = 0;
		int32 PairedSaves = 0;

		explicit FVoyage(const FString& Folder) : Root(Folder)
		{
			Plan.ProfileId = TEXT("voyage");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = TEXT("CREATE TABLE cell(id INTEGER PRIMARY KEY,turn INTEGER NOT NULL,body TEXT NOT NULL) STRICT;")
				TEXT("CREATE INDEX cell_turn ON cell(turn);")
				TEXT("CREATE TABLE place(id INTEGER PRIMARY KEY,x INTEGER NOT NULL) STRICT;")
				TEXT("CREATE TABLE scratch(id INTEGER PRIMARY KEY,n INTEGER NOT NULL) STRICT;");
			Release.WorldSeed = TEXT("INSERT INTO cell WITH RECURSIVE n(id) AS (SELECT 1 UNION ALL SELECT id+1 FROM n WHERE id<12) ")
				TEXT("SELECT id,0,printf('%01200d',id) FROM n WHERE true ON CONFLICT(id) DO NOTHING;")
				TEXT("INSERT INTO place VALUES(1,0) ON CONFLICT(id) DO NOTHING;INSERT INTO scratch VALUES(1,5) ON CONFLICT(id) DO NOTHING;");
			Profile.Id = Plan.ProfileId;
			Profile.Path = Root / TEXT("live.db");
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			Profile.Limits.ReadTimeoutMs = 60000;
			Main.Directory = Root / TEXT("main");
			Main.Retain = 2;
			auto& Clear = Main.Transform.Statements.AddDefaulted_GetRef();
			Clear.Sql = TEXT("UPDATE scratch SET n=0 WHERE id=1");
			Clear.ExpectedChanges = 1;
			Pair.Directory = Root / TEXT("pair");
			Gone.Directory = Root / TEXT("gone");
		}
		~FVoyage() { if (Session) Session->Close(); }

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

		FESQLResult Open(bool bCollect = true)
		{
			Session.Reset();
			auto Result = FESQLSession::Open(Profile, Session);
			if (!Result.IsSuccess() || !bCollect) return Result;
			Session->OnCollect().AddLambda([this](FESQLCommand& Command)
			{
				auto& Step = Command.Statements.AddDefaulted_GetRef();
				Step.Sql = TEXT("UPDATE place SET x=:x WHERE id=1");
				Step.Parameters.Add(TEXT("x"), FESQLValue::Integer(Place));
				Step.ExpectedChanges = 1;
			});
			return Result;
		}

		FESQLResult Write(int64 Turn, bool bFullSync = false)
		{
			FESQLCommand Command;
			Command.bFullSync = bFullSync;
			auto& Step = Command.Statements.AddDefaulted_GetRef();
			Step.Sql = TEXT("UPDATE cell SET turn=:turn,body=printf('%01200d',:turn*100+id)");
			Step.Parameters.Add(TEXT("turn"), FESQLValue::Integer(Turn));
			Step.ExpectedChanges = 12;
			auto Answer = FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply."));
			Session->Write(MoveTemp(Command), [&Answer](FESQLResult Result) { Answer = MoveTemp(Result); });
			Pump();
			return Answer;
		}

		FESQLResult Save(const FESQLSlot& Slot, bool bPaired, FESQLGeneration& Out)
		{
			auto Answer = FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply."));
			const auto Reply = [&](FESQLResult Result, FESQLGeneration Generation)
			{
				Answer = MoveTemp(Result);
				Out = MoveTemp(Generation);
			};
			// The acceptance host has a SaveGame class. Alternate between it and plain actor bytes.
			UClass* Class = FindObject<UClass>(nullptr, TEXT("/Script/ESQLProbeEditor.ESQLSaveProbe"));
			if (bPaired && Class && (++PairedSaves & 1) == 0)
				Session->SaveGameSlot(Slot, NewObject<USaveGame>(GetTransientPackage(), Class), Reply);
			else
			{
				TOptional<FESQLActorSnapshot> Actors;
				// The collection that belongs to this save commits first and advances the revision once.
				if (bPaired) Actors = FESQLActorSnapshot{Session->GetWorldId(), Session->GetRevision() + 1, {1, 3, 7}};
				Session->SaveSlot(Slot, MoveTemp(Actors), Reply);
			}
			Pump();
			return Answer;
		}

		/** Read every row through an open session. A mixed turn or a changed body is a torn commit. */
		static FString Read(FESQLSession& Source, FFound& Out)
		{
			FString Error = TEXT("No reply.");
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT revision,epoch,(SELECT x FROM place),(SELECT min(turn) FROM cell),(SELECT max(turn) FROM cell),")
				TEXT("(SELECT count(*) FROM cell WHERE turn=0 AND body=printf('%01200d',id) OR body=printf('%01200d',turn*100+id)) FROM esql_meta");
			Source.Read(MoveTemp(Query), [&](FESQLResult Result)
			{
				Error = TEXT("Cannot read the rows. ") + Result.Message;
				if (!Result.IsSuccess() || Result.Rows.Num() != 1) return;
				const auto& Row = Result.Rows[0];
				Out.Revision = Row[0].IntegerValue;
				Out.Epoch = Row[1].IntegerValue;
				Out.State = {Row[3].IntegerValue, Row[2].IntegerValue};
				Error = Row[3].IntegerValue == Row[4].IntegerValue && Row[5].IntegerValue == 12 && Result.Revision == Out.Revision
					? FString() : TEXT("Torn rows.");
			});
			const double End = FPlatformTime::Seconds() + 60;
			while (Source.NumPending() && FPlatformTime::Seconds() < End)
			{
				Source.Update();
				FPlatformProcess::SleepNoStats(0);
			}
			return Error;
		}

		static FString ReadCopy(const FESQLWorldPlan& Plan, const FString& Path, FFound& Out)
		{
			FESQLProfile Copy;
			Copy.Id = Plan.ProfileId;
			Copy.SnapshotPath = Path;
			Copy.bManagedWorld = true;
			// The default of 50 ms would make this depend on the load of the machine.
			Copy.Limits.ReadTimeoutMs = 60000;
			TSharedPtr<FESQLSession> Reader;
			const auto Result = FESQLSession::Open(Copy, Reader);
			if (!Result.IsSuccess()) return Result.Message;
			const FString Error = Read(*Reader, Out);
			Reader->Close();
			return Error;
		}

		/**
		 * Start the game again as the documentation describes it. The live file is created once from the newest save and
		 * reopened from then on. Return the first broken promise, or nothing.
		 */
		static FString Restart(const FString& Folder, const FHistory& History, const FTold& Told, bool bPower, bool bContinue)
		{
			FVoyage Next(Folder);
			FESQLGeneration Latest;
			const auto Compare = [&](const FFound& Found, const TCHAR* What)
			{
				const auto* States = History.Find({Found.Epoch, Found.Revision});
				return States && States->Contains(Found.State) ? FString() : FString::Printf(
					TEXT("%s holds turn %lld and position %lld at epoch %lld revision %lld, which was never committed"),
					What, Found.State.Turn, Found.State.Place, Found.Epoch, Found.Revision);
			};
			for (const auto& Entry : {MakeTuple(TEXT("main"), &Next.Main), MakeTuple(TEXT("pair"), &Next.Pair)})
			{
				const int64 Published = Told.Slots.FindRef(Entry.Key);
				FESQLGeneration Generation;
				const auto Result = Entry.Value->Latest(Generation);
				if (!Result.IsSuccess() && (Published || Result.Status != EESQLStatus::NotFound))
					return FString::Printf(TEXT("Slot %s does not open. %s"), Entry.Key, *Result.Message);
				if (Generation.Number < Published)
					return FString::Printf(TEXT("Slot %s lost save %lld and opened %lld"), Entry.Key, Published, Generation.Number);
				if (!Result.IsSuccess()) continue;
				FFound Found;
				FString Error = ReadCopy(Next.Plan, Generation.Path, Found);
				if (Error.IsEmpty()) Error = Compare(Found, Entry.Key);
				if (!Error.IsEmpty()) return FString::Printf(TEXT("Slot %s save %lld. %s"), Entry.Key, Generation.Number, *Error);
				if (Entry.Value == &Next.Main) Latest = MoveTemp(Generation);
			}
			FESQLGeneration Deleted;
			const auto Erased = Next.Gone.Latest(Deleted);
			if (Told.bGone ? Erased.Status != EESQLStatus::NotFound
				: (Told.Slots.Contains(TEXT("gone")) && !Told.bGoneStarted && !Erased.IsSuccess()))
				return TEXT("The deleted slot. ") + Erased.Message;
			if (Latest.Path.IsEmpty()) return {};

			if (!IFileManager::Get().FileExists(*Next.Profile.Path))
			{
				if (Told.bWorld) return TEXT("The live world disappeared");
				FESQLUpgradeReport Report;
				const auto Created = FESQLWorld::Prepare(Next.Plan, Latest.Path, Next.Profile.Path, Report);
				if (!Created.IsSuccess()) return TEXT("The live world cannot be created again. ") + Created.Message;
			}
			// Without a collector this start writes nothing, so a second crash can be compared with the same history.
			const auto Opened = Next.Open(false);
			if (!Opened.IsSuccess())
				return FString::Printf(TEXT("The live world does not open%s. %s"),
					Told.bWorld ? TEXT("") : TEXT(" after its creation was interrupted"), *Opened.Message);
			FFound Found;
			FString Error = Read(*Next.Session, Found);
			if (!Error.IsEmpty()) return TEXT("The live world. ") + Error;
			Error = Compare(Found, TEXT("The live world"));
			if (!Error.IsEmpty()) return Error;
			const int64 Least = bPower ? Told.Synced : Told.Commit;
			if (Found.Revision < Least)
				return FString::Printf(TEXT("The live world is at revision %lld and lost commit %lld"), Found.Revision, Least);
			// Behind a restore of the slot this live world is obsolete, and the slot refuses it on purpose.
			if (!bContinue || Latest.Meta.Epoch > Found.Epoch) return {};
			FESQLGeneration Saved;
			const auto Write = Next.Write(9000);
			const auto Save = Write.IsSuccess() ? Next.Save(Next.Main, false, Saved) : Write;
			if (!Save.IsSuccess() || Saved.Number <= Latest.Number) return TEXT("The next save failed. ") + Save.Message;
			const auto Closed = Next.Session->Close();
			if (!Closed.IsSuccess()) return TEXT("Close. ") + Closed.Message;
			// Only complete saves and the lock may remain. A leftover candidate would cost the size of a world every time.
			TArray<FString> Names;
			IFileManager::Get().FindFiles(Names, *(Next.Main.Directory / TEXT("*")), true, false);
			for (const FString& Name : Names)
				if (Name.Contains(TEXT(".tmp"))) return TEXT("A leftover stays behind. ") + Name;
			return {};
		}
	};

	/** Play a complete session and note every answer. Stop at the first failure and return it. */
	inline FESQLResult Play(FVoyage& Voyage, FDisk& Disk, FHistory& History, FString& Where)
	{
		int64 Revision = 0;
		const auto Expect = [&](FState State)
		{
			Voyage.Now = State;
			History.FindOrAdd({Voyage.Epoch, Revision + 1}).AddUnique(State);
		};
		FESQLGeneration Generation;
		FESQLResult Result;
		const auto Did = [&](const TCHAR* Step, FESQLResult Answer, const FString& Note)
		{
			Where = Step;
			Result = MoveTemp(Answer);
			if (Result.IsSuccess()) Disk.Note(Note);
			return Result.IsSuccess();
		};
		const auto Write = [&](int64 Turn, bool bFullSync)
		{
			Expect({Turn, Voyage.Now.Place});
			if (!Did(TEXT("write"), Voyage.Write(Turn, bFullSync), FString::Printf(TEXT("%s %lld"),
				bFullSync ? TEXT("sync") : TEXT("commit"), Revision + 1))) return false;
			++Revision;
			return true;
		};
		const auto Save = [&](const FESQLSlot& Slot, const TCHAR* Name, bool bPaired)
		{
			Expect({Voyage.Now.Turn, ++Voyage.Place});
			const auto Answer = Voyage.Save(Slot, bPaired, Generation);
			// The collection commits before the copy, so the revision may have moved even when the copy failed.
			if (Voyage.Session->GetRevision() > Revision)
			{
				++Revision;
				Disk.Note(FString::Printf(TEXT("sync %lld"), Revision));
			}
			return Did(TEXT("save"), Answer, FString::Printf(TEXT("slot %s %lld"), Name, Generation.Number));
		};
		const auto Barrier = [&](const TCHAR* Step, TFunctionRef<FESQLResult()> Run)
		{
			Expect({Voyage.Now.Turn, ++Voyage.Place});
			if (!Did(Step, Run(), FString::Printf(TEXT("sync %lld"), Revision + 1))) return false;
			++Revision;
			return true;
		};

		History.FindOrAdd({1, 0}).AddUnique({});
		FESQLUpgradeReport Report;
		if (!Did(TEXT("prepare"), Voyage.Main.Prepare(Voyage.Plan, Generation), TEXT("slot main 1")) ||
			!Did(TEXT("prepare other"), Voyage.Gone.Prepare(Voyage.Plan, Generation), TEXT("slot gone 1")))
			return Result;
		FESQLGeneration Source;
		if (!Did(TEXT("read"), Voyage.Main.Latest(Source), TEXT("read")) ||
			!Did(TEXT("create"), FESQLWorld::Prepare(Voyage.Plan, Source.Path, Voyage.Profile.Path, Report), TEXT("world")) ||
			!Did(TEXT("open"), Voyage.Open(), TEXT("open"))) return Result;
		if (!Write(1, false) || !Write(2, true) || !Write(3, false) || !Save(Voyage.Main, TEXT("main"), false) ||
			!Write(4, false) || !Save(Voyage.Pair, TEXT("pair"), true) ||
			!Barrier(TEXT("suspend"), [&] { return Voyage.Session->Suspend(60); }) ||
			!Write(5, false) || !Save(Voyage.Main, TEXT("main"), false) || !Save(Voyage.Main, TEXT("main"), false) ||
			!Save(Voyage.Pair, TEXT("pair"), true) || !Save(Voyage.Pair, TEXT("pair"), true) ||
			!Did(TEXT("prune"), Voyage.Pair.Prune(2), TEXT("prune"))) return Result;
		Disk.Note(TEXT("deleting"));
		if (!Did(TEXT("delete"), Voyage.Gone.Delete(), TEXT("gone")) || !Write(6, false) ||
			!Barrier(TEXT("close"), [&] { return Voyage.Session->Close(); }) ||
			!Did(TEXT("reopen"), Voyage.Open(), TEXT("open")) || !Write(7, false) || !Write(8, false) ||
			!Barrier(TEXT("close"), [&] { return Voyage.Session->Close(); })) return Result;
		// A restore starts a new epoch in the same slot.
		if (!Did(TEXT("read"), Voyage.Main.Latest(Source), TEXT("read"))) return Result;
		FFound Restored;
		if (!FVoyage::ReadCopy(Voyage.Plan, Source.Path, Restored).IsEmpty())
			return FESQLResult::Error(EESQLStatus::Failed, TEXT("Unreadable source of the restore."));
		History.FindOrAdd({Restored.Epoch + 1, Restored.Revision + 1}).AddUnique(Restored.State);
		Did(TEXT("restore"), Voyage.Main.Prepare(Voyage.Plan, Generation, true), FString::Printf(TEXT("slot main %lld"), Source.Number + 1));
		return Result;
	}

	/** Tell apart a file change from a note, so that each crash point is a different folder. */
	inline TArray<int32> Changes(TConstArrayView<FStep> Steps)
	{
		TArray<int32> Points;
		for (int32 I = 0; I < Steps.Num(); ++I)
			if (Steps[I].Kind != ECall::Note && Steps[I].Kind != ECall::Sync) Points.Add(I + 1);
		return Points;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCrashPointsTest, "UnrealExtendedSQL.Stress.Crash.EveryOperation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCrashPointsTest::RunTest(const FString&)
{
	using namespace ESQL::StressCrash;
	// Record a complete session once. Then rebuild the folder as it was after each single file operation and start again.
	FTestFolder Folder(TEXT("Crash"));
	FHistory History;
	TArray<FStep> Steps;
	{
		FDisk Disk(Folder.Root / TEXT("play"));
		FVoyage Voyage(Folder.Root / TEXT("play"));
		Disk.bRecord = true;
		FString Where;
		const auto Played = Play(Voyage, Disk, History, Where);
		if (!TestTrue(TEXT("Hooks and session. ") + Where + TEXT(" ") + Played.Message, Disk.IsInstalled() && Played.IsSuccess()))
			return false;
		Steps = MoveTemp(Disk.Steps);
	}
	FDiskImage Image;
	for (const FStep& Step : Steps) Image.Apply(Step);
	const FDiskImage Real = FDiskImage::Load(Folder.Root / TEXT("play"));
	bool bSame = Image.Files.Num() == Real.Files.Num();
	for (const auto& File : Real.Files)
	{
		const auto* Copy = Image.Files.Find(File.Key);
		bSame &= Copy && *Copy == File.Value;
	}
	if (!TestTrue(TEXT("The recording reproduces the real folder"), bSame)) return false;

	FRandomStream Random(Seed());
	const TArray<int32> Points = Changes(Steps);
	// Keep every step that changes a name or a size and a share of the plain writes.
	const int32 Stride = FMath::Max(1, 6 / Scale());
	int32 Crashes = 0, Again = 0;
	TMap<FString, int32> Broken;
	const auto Fail = [&](const FString& Problem, int32 Point, const TCHAR* Kind)
	{
		int32& Count = Broken.FindOrAdd(Problem.Left(48));
		if (++Count == 1)
			AddError(FString::Printf(TEXT("Seed %d. %s at operation %d of %d, %s. %s"), Seed(), Kind, Point, Steps.Num(),
				*Steps[Point - 1].Path, *Problem));
	};
	Image = {};
	int32 Applied = 0;
	for (int32 I = 0; I < Points.Num(); ++I)
	{
		const int32 Point = Points[I];
		while (Applied < Point) Image.Apply(Steps[Applied++]);
		if (Steps[Point - 1].Kind == ECall::Write && I % Stride) continue;
		const FTold Told(MakeArrayView(Steps.GetData(), Point));
		const FString Case = Folder.Root / TEXT("case");
		if (!TestTrue(TEXT("Write case"), Image.Save(Case))) return false;
		++Crashes;
		const bool bNested = Crashes % 8 == 0;
		TArray<FStep> Recovery;
		FString Problem;
		{
			TUniquePtr<FDisk> Disk;
			if (bNested)
			{
				Disk = MakeUnique<FDisk>(Case);
				Disk->bRecord = true;
			}
			Problem = FVoyage::Restart(Case, History, Told, false, Crashes % 4 == 0 && !bNested);
			if (Disk) Recovery = MoveTemp(Disk->Steps);
		}
		IFileManager::Get().DeleteDirectory(*Case, false, true);
		if (!Problem.IsEmpty()) Fail(Problem, Point, TEXT("Crash"));
		else if (!Recovery.IsEmpty())
		{
			// The game crashes once more while it recovers.
			const int32 Second = Random.RandRange(1, Recovery.Num());
			FDiskImage Next = Image;
			for (int32 J = 0; J < Second; ++J) Next.Apply(Recovery[J]);
			Next.Save(Case);
			Problem = FVoyage::Restart(Case, History, Told, false, true);
			IFileManager::Get().DeleteDirectory(*Case, false, true);
			++Again;
			if (!Problem.IsEmpty()) Fail(Problem, Point, *FString::Printf(TEXT("Second crash (%d)"), Second));
		}
	}
	for (const auto& Problem : Broken)
		AddInfo(FString::Printf(TEXT("%d of %d crashes. %s"), Problem.Value, Crashes, *Problem.Key));
	AddInfo(FString::Printf(TEXT("%d operations, %d crashes, %d during recovery"), Steps.Num(), Crashes, Again));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPowerLossTest, "UnrealExtendedSQL.Stress.Crash.PowerLoss",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressPowerLossTest::RunTest(const FString&)
{
	using namespace ESQL::StressCrash;
	// As above, but the power fails. Writes since the last sync of a file arrive at random, whole or in part.
	FTestFolder Folder(TEXT("Power"));
	FHistory History;
	TArray<FStep> Steps;
	{
		FDisk Disk(Folder.Root / TEXT("play"));
		FVoyage Voyage(Folder.Root / TEXT("play"));
		Disk.bRecord = true;
		FString Where;
		const auto Played = Play(Voyage, Disk, History, Where);
		if (!TestTrue(TEXT("Hooks and session. ") + Where + TEXT(" ") + Played.Message, Disk.IsInstalled() && Played.IsSuccess()))
			return false;
		Steps = MoveTemp(Disk.Steps);
	}
	FRandomStream Random(Seed());
	const int32 Trials = 100 * Scale();
	TMap<FString, int32> Broken;
	for (int32 Trial = 0; Trial < Trials; ++Trial)
	{
		const int32 Point = Random.RandRange(1, Steps.Num());
		const FTold Told(MakeArrayView(Steps.GetData(), Point));
		const FString Case = Folder.Root / TEXT("case");
		if (!TestTrue(TEXT("Write case"), LosePower(Steps, Point, Random).Save(Case))) return false;
		const FString Problem = FVoyage::Restart(Case, History, Told, true, Trial % 4 == 0);
		IFileManager::Get().DeleteDirectory(*Case, false, true);
		if (Problem.IsEmpty()) continue;
		int32& Count = Broken.FindOrAdd(Problem.Left(48));
		if (++Count == 1)
			AddError(FString::Printf(TEXT("Seed %d trial %d. Power failure at operation %d of %d, %s. %s"), Seed(), Trial, Point,
				Steps.Num(), *Steps[Point - 1].Path, *Problem));
	}
	for (const auto& Problem : Broken)
		AddInfo(FString::Printf(TEXT("%d of %d power failures. %s"), Problem.Value, Trials, *Problem.Key));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDiskFaultTest, "UnrealExtendedSQL.Stress.Crash.DiskFaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressDiskFaultTest::RunTest(const FString&)
{
	using namespace ESQL::StressCrash;
	// The disk fills at a different moment of the same session each time, or one file call fails. Answers must be true,
	// name a full disk, and leave everything that was saved before in place.
	int64 Most = 0;
	TAtomic<int32> Calls{0};
	const auto Counts = [](ECall Call) { return Call != ECall::Close && Call != ECall::Read && Call != ECall::Open; };
	{
		FTestFolder Folder(TEXT("Fault"));
		FDisk Disk(Folder.Root);
		FVoyage Voyage(Folder.Root);
		FHistory History;
		FString Where;
		Disk.Fault = [&](ECall Call, const FString&, int64) -> uint32
		{
			Most = FMath::Max(Most, Disk.Used.Load());
			if (Counts(Call)) ++Calls;
			return 0;
		};
		const auto Played = Play(Voyage, Disk, History, Where);
		if (!TestTrue(TEXT("Hooks and session. ") + Where + TEXT(" ") + Played.Message, Disk.IsInstalled() && Played.IsSuccess()))
			return false;
	}
	FRandomStream Random(Seed());
	TMap<FString, int32> Broken, Stops;
	const int32 Trials = 32 * Scale();
	for (int32 Trial = 0; Trial < Trials; ++Trial)
	{
		FTestFolder Folder(TEXT("Fault"));
		FHistory History;
		FString Where, Problem;
		const bool bSpace = Trial % 2 == 0;
		const int64 Capacity = bSpace ? Most * (Trial + 1) / Trials + Random.RandRange(-4096, 0) : MAX_int64;
		TAtomic<int32> Left{bSpace ? -1 : Random.RandRange(1, Calls.Load())};
		TArray<FStep> Steps;
		FESQLResult Played;
		{
			FDisk Disk(Folder.Root);
			Disk.bRecord = true;
			TAtomic<bool> bHit{false};
			Disk.Fault = [&](ECall Call, const FString&, int64 Growth) -> uint32
			{
				if (!bSpace)
				{
					if (!Counts(Call) || --Left != 0) return 0;
					bHit.Store(true);
					return ERROR_IO_DEVICE;
				}
				if (Growth <= 0 || Disk.Used.Load() + Growth <= Capacity) return 0;
				bHit.Store(true);
				return ERROR_DISK_FULL;
			};
			FVoyage Voyage(Folder.Root);
			Played = Play(Voyage, Disk, History, Where);
			// Closing collects once more. That commit may still fit on the disk.
			if (Voyage.Session && Voyage.Session->IsOpen())
			{
				const int64 Last = Voyage.Session->GetRevision();
				for (int64 Revision = Last + 1; Revision <= Last + 2; ++Revision)
					History.FindOrAdd({Voyage.Epoch, Revision}).AddUnique({Voyage.Now.Turn, Voyage.Place});
				Voyage.Session->Close();
			}
			Steps = MoveTemp(Disk.Steps);
			Steps.RemoveAll([](const FStep& Step) { return Step.Kind != ECall::Note; });
			if (Played.IsSuccess()) Where = TEXT("none");
			++Stops.FindOrAdd(Where);
			if (Played.IsSuccess()) {}
			else if (!bHit.Load()) Problem = TEXT("Failed without a fault. ") + Played.Message;
			else if (bSpace && (Played.SQLiteCode & 0xff) != SQLITE_FULL && !Played.Message.Contains(TEXT("full")))
				Problem = FString::Printf(TEXT("%s hides the full disk. Status %d, SQLite %d, %s"), *Where, int32(Played.Status),
					Played.SQLiteCode, *Played.Message);
		}
		// The player frees some space and starts again.
		const FTold Told(Steps);
		const FString After = FVoyage::Restart(Folder.Root, History, Told, false, true);
		for (const FString& Text : {Problem, After})
		{
			if (Text.IsEmpty()) continue;
			int32& Count = Broken.FindOrAdd(Text.Left(48));
			if (++Count == 1)
				AddError(FString::Printf(TEXT("Seed %d trial %d. %s during %s. %s"), Seed(), Trial, bSpace ?
					*FString::Printf(TEXT("Full at %lld bytes"), Capacity) : TEXT("One failed call"), *Where, *Text));
		}
	}
	for (const auto& Problem : Broken) AddInfo(FString::Printf(TEXT("%d of %d faults. %s"), Problem.Value, Trials, *Problem.Key));
	FString Story;
	for (const auto& Stop : Stops) Story += FString::Printf(TEXT(" %s %d"), *Stop.Key, Stop.Value);
	AddInfo(FString::Printf(TEXT("Largest folder %lld bytes, %d calls. Stopped at%s"), Most, Calls.Load(), *Story));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressNewFileTest, "UnrealExtendedSQL.Stress.Crash.NewFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressNewFileTest::RunTest(const FString&)
{
	using namespace ESQL::StressCrash;
	// A project without release plans creates its durable file from an initial schema and opens it from then on. Kill the
	// first start at every file call. The next start finds a complete file or none at all.
	FTestFolder Folder(TEXT("NewFile"));
	const FString Root = Folder.Root / TEXT("world");
	const auto Start = [](const FString& Directory, TSharedPtr<FESQLSession>& Session)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("diary");
		Profile.Path = Directory / TEXT("diary.db");
		Profile.Storage = EESQLStorage::Durable;
		Profile.Limits.ReadTimeoutMs = 60000;
		const bool bNew = !IFileManager::Get().FileExists(*Profile.Path);
		Profile.OpenMode = bNew ? EESQLOpenMode::Create : EESQLOpenMode::OpenExisting;
		if (bNew) Profile.InitialSchema = TEXT("CREATE TABLE page(id INTEGER PRIMARY KEY,body TEXT NOT NULL) STRICT;")
			TEXT("INSERT INTO page VALUES(1,'first');PRAGMA user_version=3;");
		return FESQLSession::Open(Profile, Session);
	};
	const auto Read = [](FESQLSession& Session)
	{
		bool bFound = false;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT body FROM page WHERE id=1");
		Session.Read(MoveTemp(Query), [&bFound](FESQLResult Result)
		{
			bFound = Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0][0].TextValue == TEXT("first");
		});
		Session.Close();
		return bFound;
	};
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	TArray<FStep> Steps;
	{
		FDisk Disk(Root);
		Disk.bRecord = true;
		TSharedPtr<FESQLSession> Session;
		const auto Opened = Start(Root, Session);
		if (!TestTrue(TEXT("First start. ") + Opened.Message, Disk.IsInstalled() && Opened.IsSuccess() && Read(*Session))) return false;
		Steps = MoveTemp(Disk.Steps);
	}
	int32 Broken = 0, First = 0;
	FString Reason;
	FDiskImage Image;
	for (int32 I = 0; I < Steps.Num(); ++I)
	{
		Image.Apply(Steps[I]);
		if (Steps[I].Kind == ECall::Sync) continue;
		const FString Case = Folder.Root / TEXT("case");
		if (!TestTrue(TEXT("Write case"), Image.Save(Case))) return false;
		TSharedPtr<FESQLSession> Session;
		const auto Opened = Start(Case, Session);
		if ((!Opened.IsSuccess() || !Read(*Session)) && !Broken++)
		{
			First = I + 1;
			Reason = Opened.IsSuccess() ? TEXT("The file opens without its tables.") : Opened.Message;
		}
		Session.Reset();
		IFileManager::Get().DeleteDirectory(*Case, false, true);
	}
	TestEqual(FString::Printf(TEXT("Starts without a usable file after a crash in the first one, of %d. First at operation %d. %s"),
		Steps.Num(), First, *Reason), Broken, 0);
	return true;
}

#if ESQL_PROBE
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressNewProfileTest, "UnrealExtendedSQL.Stress.Crash.NewProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressNewProfileTest::RunTest(const FString&)
{
	using namespace ESQL::StressCrash;
	// The player starts a new game through Open SQL Durable Profile and the process ends at any file call of the first
	// start. The same call has to work at the next start, because the player has no other way to use this slot again.
	const FString Id = TEXT("campaign"), Slot = TEXT("stress_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	const FString Path = Owner ? Owner->GetDurableProfilePath(Id, Slot) : FString();
	if (!TestFalse(TEXT("Sample profile of the acceptance host"), Path.IsEmpty())) return false;
	const FString Root = FPaths::GetPath(Path);
	const auto Clear = [&]
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Path + TEXT("*")), true, false);
		for (const FString& File : Files) IFileManager::Get().Delete(*(Root / File));
	};
	ON_SCOPE_EXIT { Clear(); };
	FString Error;
	TArray<FStep> Steps;
	{
		FDisk Disk(Root);
		Disk.bRecord = true;
		if (!TestTrue(TEXT("First start. ") + Error, Disk.IsInstalled() && Owner->OpenDurableProfile(Id, Slot, Error) &&
			Owner->CloseProfile(Id, Error))) return false;
		Steps = MoveTemp(Disk.Steps);
	}
	int32 Broken = 0, First = 0;
	FString Reason;
	FDiskImage Image;
	for (int32 I = 0; I < Steps.Num(); ++I)
	{
		Image.Apply(Steps[I]);
		if (Steps[I].Kind == ECall::Sync || Steps[I].Kind == ECall::Note) continue;
		Clear();
		if (!TestTrue(TEXT("Write case"), Image.Save(Root))) return false;
		const bool bOpened = Owner->OpenDurableProfile(Id, Slot, Error);
		const auto Session = Owner->FindSession(Id);
		const auto* Wallet = Session ? Session->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(TEXT("main"))})) : nullptr;
		if (!bOpened || !Wallet)
		{
			if (!Broken++) { First = I + 1; Reason = Error; }
		}
		FString Ignored;
		Owner->CloseProfile(Id, Ignored);
	}
	TestEqual(FString::Printf(TEXT("Starts that fail for ever after a crash in the first one, of %d. First at operation %d. %s"), Steps.Num(),
		First, *Reason), Broken, 0);
	return true;
}
#endif

#endif
