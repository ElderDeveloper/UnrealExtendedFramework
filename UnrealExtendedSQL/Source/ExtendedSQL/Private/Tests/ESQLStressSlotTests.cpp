// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressDisk.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLCheckpoints.h"
#include "ESQLSession.h"
#include "Async/Async.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace ESQL::StressSlots
{
	using namespace StressDisk;

	struct FSaved
	{
		FString Stem;
		int64 Number = 0;
		int64 Revision = 0;
		int64 Value = 0;
		TArray<uint8> Actors;
	};

	/** A small managed world in memory whose single value names the revision it was saved at. */
	struct FVault
	{
		FESQLWorldPlan Plan;
		FESQLSlot Slot;
		TSharedPtr<FESQLSession> Session;
		TArray<FSaved> Saves;
		int64 Value = 0;

		explicit FVault(const FString& Directory)
		{
			Slot.Directory = Directory;
			Plan.ProfileId = TEXT("vault");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = TEXT("CREATE TABLE chest(id INTEGER PRIMARY KEY,gold INTEGER NOT NULL,body TEXT NOT NULL) STRICT;");
			Release.WorldSeed = TEXT("INSERT INTO chest VALUES(1,0,printf('%0400d',1)) ON CONFLICT(id) DO NOTHING;");
		}
		~FVault() { if (Session) Session->Close(); }

		bool Start()
		{
			FESQLGeneration First;
			if (!Slot.Prepare(Plan, First).IsSuccess()) return false;
			Remember(First);
			return Open(First.Path);
		}

		bool Open(const FString& Path)
		{
			if (Session) Session->Close();
			Session.Reset();
			FESQLProfile Profile;
			Profile.Id = Plan.ProfileId;
			Profile.SnapshotPath = Path;
			Profile.bManagedWorld = true;
			return FESQLSession::Open(Profile, Session).IsSuccess();
		}

		void Remember(const FESQLGeneration& Generation)
		{
			FSaved& Save = Saves.AddDefaulted_GetRef();
			Save.Stem = FPaths::GetBaseFilename(Generation.Path);
			Save.Number = Generation.Number;
			Save.Revision = Generation.Meta.Revision;
			Save.Value = Value;
			if (Generation.Actors) Save.Actors = Generation.Actors->Bytes;
		}

		void Pump()
		{
			const double End = FPlatformTime::Seconds() + 60;
			while (Session->NumPending() && FPlatformTime::Seconds() < End)
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(0);
			}
		}

		/** Change the world, then save it, optionally with actor bytes for the same revision. */
		FESQLResult Save(bool bPaired, bool bRemember = true)
		{
			FESQLCommand Command;
			auto& Step = Command.Statements.AddDefaulted_GetRef();
			Step.Sql = TEXT("UPDATE chest SET gold=:gold WHERE id=1");
			Step.Parameters.Add(TEXT("gold"), FESQLValue::Integer(++Value));
			Step.ExpectedChanges = 1;
			Session->Write(MoveTemp(Command), [](FESQLResult){});
			Pump();
			TOptional<FESQLActorSnapshot> Actors;
			if (bPaired) Actors = FESQLActorSnapshot{Session->GetWorldId(), Session->GetRevision(), {uint8(Value), 7, 9}};
			FESQLResult Answer = FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply."));
			Session->SaveSlot(Slot, MoveTemp(Actors), [&](FESQLResult Result, FESQLGeneration Generation)
			{
				Answer = MoveTemp(Result);
				if (Answer.IsSuccess() && bRemember) Remember(Generation);
			});
			Pump();
			return Answer;
		}
	};

	/** Hold a file as a backup tool or a virus scanner does, without sharing it. */
	struct FHeld
	{
		HANDLE File;
		explicit FHeld(const FString& Path)
			: File(::CreateFileW(*Path, GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
		~FHeld() { Release(); }
		bool IsHeld() const { return File != INVALID_HANDLE_VALUE; }
		void Release()
		{
			if (IsHeld()) ::CloseHandle(File);
			File = INVALID_HANDLE_VALUE;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHeldSaveTest, "UnrealExtendedSQL.Stress.Slots.HeldSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressHeldSaveTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	FTestFolder Folder(TEXT("Held"));
	FVault Vault(Folder.Root / TEXT("saves/slot"));
	if (!TestTrue(TEXT("Start"), Vault.Start())) return false;
	for (int32 I = 0; I < 2; ++I)
		if (!TestTrue(TEXT("Save"), Vault.Save(true).IsSuccess())) return false;
	const FSaved Newest = Vault.Saves.Last();
	for (const TCHAR* Kind : {TEXT(".db"), TEXT(".proof"), TEXT(".actor")})
	{
		const FString Path = Vault.Slot.Directory / Newest.Stem + Kind;
		FESQLGeneration Found;
		{
			// The file is intact. Nobody may offer the older save as the newest one because of a passing reader.
			FHeld Held(Path);
			if (!TestTrue(TEXT("Hold the file"), Held.IsHeld())) return false;
			auto Result = Vault.Slot.Latest(Found);
			TestFalse(FString::Printf(TEXT("Held %s, but save %lld was opened in place of %lld"), Kind, Found.Number, Newest.Number),
				Result.IsSuccess());
			TestTrue(FString::Printf(TEXT("Held %s is not reported as damage. %s"), Kind, *Result.Message),
				Result.Status != EESQLStatus::Damaged && Result.Status != EESQLStatus::NotFound);
			TArray<FESQLSaveInfo> Saves;
			FString Error;
			FESQLSaveInfo Choice;
			UESQLCheckpointSubsystem::ListSQLSaveSlots(FPaths::GetPath(Vault.Slot.Directory), Vault.Plan, Saves, Error);
			TestTrue(FString::Printf(TEXT("The menu reports the held %s and offers no older save"), Kind), Saves.Num() == 1 &&
				!Saves[0].bCompatible && !Saves[0].Error.IsEmpty() && Saves[0].Generation == 0);
		}
		FHeld Held(Path);
		auto Scanner = Async(EAsyncExecution::Thread, [&Held]
		{
			FPlatformProcess::SleepNoStats(.15f);
			Held.Release();
		});
		const auto Result = Vault.Slot.Latest(Found);
		Scanner.Wait();
		TestTrue(FString::Printf(TEXT("A %s held for a moment delays the newest save. Found %lld of %lld. %s"), Kind,
			Found.Number, Newest.Number, *Result.Message), Result.IsSuccess() && Found.Number == Newest.Number);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRandomDamageTest, "UnrealExtendedSQL.Stress.Slots.RandomDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressRandomDamageTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	FTestFolder Folder(TEXT("Damage"));
	FVault Vault(Folder.Root / TEXT("saves/slot"));
	if (!TestTrue(TEXT("Start"), Vault.Start())) return false;
	for (const bool bPaired : {true, false, true, true, false})
		if (!TestTrue(TEXT("Save"), Vault.Save(bPaired).IsSuccess())) return false;
	const FDiskImage Original = FDiskImage::Load(Vault.Slot.Directory);
	TArray<FString> Names;
	Original.Files.GetKeys(Names);
	Names.Sort();

	FRandomStream Random(Seed());
	const int32 Trials = 200 * Scale();
	int32 Fallbacks = 0, Broken = 0;
	for (int32 Trial = 0; Trial < Trials && !HasAnyErrors(); ++Trial)
	{
		FDiskImage Image = Original;
		FString Story;
		// The lock is an empty file. Tools that copy or clean folders drop such files.
		if (Random.RandRange(0, 7) == 0 && Image.Files.Remove(TEXT("esql.lock"))) Story += TEXT(" no lock");
		for (int32 Left = Random.RandRange(1, 4); Left > 0; --Left)
		{
			// Newer saves are hit more often, so the fallback walks through several of them.
			FString Name = Names[Random.RandRange(0, Names.Num() - 1)];
			for (int32 I = 0; I < 2; ++I)
			{
				const FString Other = Names[Random.RandRange(0, Names.Num() - 1)];
				if (Other > Name) Name = Other;
			}
			auto* Bytes = Image.Files.Find(Name);
			if (!Bytes) continue;
			const int32 Kind = Random.RandRange(0, 6);
			Story += FString::Printf(TEXT(" %d:%s"), Kind, *Name);
			if (Kind == 0 && Bytes->Num()) (*Bytes)[Random.RandRange(0, Bytes->Num() - 1)] ^= uint8(1 << Random.RandRange(0, 7));
			else if (Kind == 1) Bytes->SetNum(Random.RandRange(0, Bytes->Num()));
			else if (Kind == 2) Image.Files.Remove(Name);
			else if (Kind == 3) Bytes->Append({uint8(Random.RandRange(0, 255)), 0});
			else if (Kind == 4 && Bytes->Num() >= 1024)
				FMemory::Memzero(Bytes->GetData() + 512 * Random.RandRange(0, Bytes->Num() / 512 - 1), 512);
			else
			{
				const FString Other = Names[Random.RandRange(0, Names.Num() - 1)];
				Story += TEXT("~") + Other;
				if (auto* Second = Image.Files.Find(Other); Second && Kind == 5) Swap(*Bytes, *Second);
				else if (Second) { const auto Copy = *Second; *Image.Files.Find(Name) = Copy; }
			}
		}
		IFileManager::Get().DeleteDirectory(*Vault.Slot.Directory, false, true);
		if (!TestTrue(TEXT("Write damaged slot"), Image.Save(Vault.Slot.Directory))) return false;

		// A save counts as healthy only when all of its files have the bytes of one publication. The checksum file does not
		// name its save, so a complete set that changed places with another one is healthy too.
		const FSaved* Expected = nullptr;
		int64 Number = 0;
		bool bAny = false;
		for (const FSaved& Save : Vault.Saves)
		{
			bAny |= Image.Files.Contains(Save.Stem + TEXT(".db"));
			for (const FSaved& Source : Vault.Saves)
			{
				bool bHealthy = true;
				for (const TCHAR* Kind : {TEXT(".db"), TEXT(".proof"), TEXT(".actor")})
				{
					const auto* Before = Original.Files.Find(Source.Stem + Kind);
					const auto* After = Image.Files.Find(Save.Stem + Kind);
					bHealthy &= !Before == !After && (!Before || *Before == *After);
				}
				if (!bHealthy) continue;
				Expected = &Source;
				Number = Save.Number;
			}
		}
		const FString Where = FString::Printf(TEXT("Seed %d trial %d.%s"), Seed(), Trial, *Story);
		TArray<FESQLSaveInfo> Listed;
		FString Error;
		UESQLCheckpointSubsystem::ListSQLSaveSlots(FPaths::GetPath(Vault.Slot.Directory), Vault.Plan, Listed, Error);
		FESQLGeneration Found;
		const auto Result = Vault.Slot.Latest(Found);
		if (Expected)
		{
			TArray<uint8> Bytes;
			TestTrue(FString::Printf(TEXT("%s Open save %lld, found %lld. %s"), *Where, Number, Found.Number, *Result.Message),
				Result.IsSuccess() && Found.Number == Number && Found.Meta.Revision == Expected->Revision &&
				Found.Actors.IsSet() == !Expected->Actors.IsEmpty() && (!Found.Actors || Found.Actors->Bytes == Expected->Actors) &&
				FFileHelper::LoadFileToArray(Bytes, *Found.Path) && Bytes == Original.Files.FindChecked(Expected->Stem + TEXT(".db")));
			TestTrue(FString::Printf(TEXT("%s The menu lists save %lld. Listed %d"), *Where, Number, Listed.Num()),
				Listed.Num() == 1 && Listed[0].bCompatible && Listed[0].Generation == Number);
			Fallbacks += Expected != &Vault.Saves.Last();
		}
		else
		{
			TestTrue(FString::Printf(TEXT("%s No healthy save, found %lld. %s"), *Where, Found.Number, *Result.Message),
				Result.Status == (bAny ? EESQLStatus::Damaged : EESQLStatus::NotFound));
			++Broken;
		}
		for (const FSaved& Save : Vault.Saves)
			if (Image.Files.Contains(Save.Stem + TEXT(".db")))
				TestTrue(Where + TEXT(" Damaged saves stay for diagnosis"),
					IFileManager::Get().FileExists(*(Vault.Slot.Directory / Save.Stem + TEXT(".db"))));
	}
	TestTrue(TEXT("Damage reached the fallback"), Fallbacks > Trials / 4);
	AddInfo(FString::Printf(TEXT("Seed %d. %d trials, %d fallbacks, %d without a healthy save"), Seed(), Trials, Fallbacks, Broken));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressScannerTest, "UnrealExtendedSQL.Stress.Slots.Scanner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressScannerTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// A scanner opens every new file for a moment. Delay each open, rename and delete of a full life of a slot in turn.
	// Windows reports a file in use then, or a missing right.
	int32 Points = 1, Delayed = 0;
	TMap<FString, int32> Failures;
	for (int32 Point = 0; Point < 2 * Points; ++Point)
	{
		const uint32 Reason = Point % 2 ? ERROR_ACCESS_DENIED : ERROR_SHARING_VIOLATION;
		FTestFolder Folder(TEXT("Scanner"));
		FDisk Disk(Folder.Root);
		if (!TestTrue(TEXT("Install hooks"), Disk.IsInstalled())) return false;
		FVault Vault(Folder.Root / TEXT("slot"));
		TAtomic<int32> Calls{0};
		FString Target;
		Disk.Fault = [&](ECall Call, const FString& Path, int64) -> uint32
		{
			if ((Call != ECall::Open && Call != ECall::Rename && Call != ECall::Delete) || Calls++ != Point / 2) return 0;
			Target = FString::Printf(TEXT("%s, error %u, %s"), Call == ECall::Open ? TEXT("Open") : Call == ECall::Rename ? TEXT("Rename")
				: TEXT("Delete"), Reason, *Path.RightChop(Path.Find(TEXT("."))));
			return Reason;
		};
		FString Failed;
		const auto Expect = [&](const TCHAR* Step, const FESQLResult& Result)
		{
			if (Failed.IsEmpty() && (!Result.IsSuccess() || !Result.Message.IsEmpty()))
				Failed = FString::Printf(TEXT("%s: %s"), Step, *Result.Message);
			return Failed.IsEmpty();
		};
		FESQLGeneration Found;
		Vault.Slot.Retain = 2;
		if (Expect(TEXT("prepare"), Vault.Start() ? FESQLResult() : FESQLResult::Error(EESQLStatus::Failed, TEXT("refused"))) &&
			Expect(TEXT("save"), Vault.Save(true)) && Expect(TEXT("save and retire"), Vault.Save(true)) &&
			Expect(TEXT("prune"), Vault.Slot.Prune(2)) && Expect(TEXT("read"), Vault.Slot.Latest(Found)))
		{
			Expect(TEXT("delete"), Vault.Slot.Delete());
		}
		if (Target.IsEmpty()) break;
		Points = Point / 2 + 2;
		++Delayed;
		if (!Failed.IsEmpty()) Failures.FindOrAdd(Target + TEXT(" in ") + Failed)++;
	}
	TestTrue(TEXT("Reached every call"), Delayed > 60);
	for (const auto& Failure : Failures)
		AddError(FString::Printf(TEXT("A file that was held for a moment failed the call, %d times. %s"), Failure.Value, *Failure.Key));
	AddInfo(FString::Printf(TEXT("%d delayed calls"), Delayed));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLeftoversTest, "UnrealExtendedSQL.Stress.Slots.Leftovers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressLeftoversTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// Several earlier crashes, foreign files and sidecars of other tools together. None of them may hide a healthy save.
	FTestFolder Folder(TEXT("Leftovers"));
	FVault Vault(Folder.Root / TEXT("slot"));
	if (!TestTrue(TEXT("Start"), Vault.Start())) return false;
	for (int32 I = 0; I < 3; ++I)
		if (!TestTrue(TEXT("Save"), Vault.Save(I == 1).IsSuccess())) return false;
	const FDiskImage Original = FDiskImage::Load(Vault.Slot.Directory);
	const TCHAR* Suffixes[] = {TEXT(".tmp"), TEXT(".tmp-journal"), TEXT(".tmp-wal"), TEXT(".tmp-shm"), TEXT(".actor"),
		TEXT(".proof"), TEXT(".proof.tmp"), TEXT(".db-wal"), TEXT(".db-shm"), TEXT(".db-journal")};
	const TCHAR* Foreign[] = {TEXT("desktop.ini"), TEXT("g1.db"), TEXT("notes.txt"), TEXT("g_backup.zip"), TEXT("esql.delete.tmp")};
	FRandomStream Random(Seed());
	for (int32 Trial = 0; Trial < 40 * Scale() && !HasAnyErrors(); ++Trial)
	{
		FDiskImage Image = Original;
		FString Story;
		TSet<FString> Uncommitted, Kept;
		for (int32 Left = Random.RandRange(1, 8); Left > 0; --Left)
		{
			TArray<uint8> Bytes;
			Bytes.Init(uint8(Random.RandRange(0, 255)), Random.RandRange(0, 3) ? Random.RandRange(1, 5000) : 0);
			FString Name;
			if (Random.RandRange(0, 3) == 0)
			{
				Name = Foreign[Random.RandRange(0, UE_ARRAY_COUNT(Foreign) - 1)];
				if (!Name.StartsWith(TEXT("esql"))) Kept.Add(Name);
			}
			else if (Random.RandRange(0, 2) == 0)
			{
				// A tool that looked into a save can leave a journal or a log beside it.
				Name = Vault.Saves[Random.RandRange(0, Vault.Saves.Num() - 1)].Stem + Suffixes[Random.RandRange(7, 9)];
			}
			else
			{
				Name = FString::Printf(TEXT("g%019d_%s%s"), Random.RandRange(1, 9), *FGuid::NewGuid().ToString(EGuidFormats::Digits),
					Suffixes[Random.RandRange(0, 6)]);
				Uncommitted.Add(Name);
			}
			Story += TEXT(" ") + Name + FString::Printf(TEXT("(%d)"), Bytes.Num());
			Image.Files.Add(Name, MoveTemp(Bytes));
		}
		const FString Where = FString::Printf(TEXT("Seed %d trial %d.%s"), Seed(), Trial, *Story);
		IFileManager::Get().DeleteDirectory(*Vault.Slot.Directory, false, true);
		if (!TestTrue(TEXT("Write leftovers"), Image.Save(Vault.Slot.Directory))) return false;
		FESQLGeneration Found;
		const auto Result = Vault.Slot.Latest(Found);
		TestTrue(FString::Printf(TEXT("%s Open save %lld, found %lld. %s"), *Where, Vault.Saves.Last().Number, Found.Number, *Result.Message),
			Result.IsSuccess() && Found.Number == Vault.Saves.Last().Number && Found.Meta.Revision == Vault.Saves.Last().Revision);
		for (const FString& Name : Uncommitted)
			TestFalse(Where + TEXT(" Removed ") + Name, IFileManager::Get().FileExists(*(Vault.Slot.Directory / Name)));
		for (const FString& Name : Kept)
			TestTrue(Where + TEXT(" Left alone ") + Name, IFileManager::Get().FileExists(*(Vault.Slot.Directory / Name)));
		const auto Saved = Vault.Save(false, false);
		TestTrue(FString::Printf(TEXT("%s The next save works. %s"), *Where, *Saved.Message), Saved.IsSuccess() &&
			Vault.Slot.Latest(Found).IsSuccess() && Found.Number == Vault.Saves.Last().Number + 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressFailedSaveTest, "UnrealExtendedSQL.Stress.Slots.FailedSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressFailedSaveTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// Fail every file call of a paired save in turn. The previous save stays, nothing of the attempt keeps its space, and
	// the next save works at once.
	FTestFolder Folder(TEXT("Failed"));
	FDisk Disk(Folder.Root);
	FVault Vault(Folder.Root / TEXT("slot"));
	if (!TestTrue(TEXT("Start"), Disk.IsInstalled() && Vault.Start() && Vault.Save(true).IsSuccess())) return false;
	TMap<FString, int32> Problems;
	int32 Failed = 0;
	for (int32 Point = 0;; ++Point)
	{
		Vault.Slot.Prune(2);
		const auto Before = FDiskImage::Load(Vault.Slot.Directory);
		const int64 Used = Disk.Used.Load();
		TAtomic<int32> Calls{0};
		FString Target;
		Disk.Fault = [&](ECall Call, const FString& Path, int64 Growth) -> uint32
		{
			if (Call == ECall::Close || Call == ECall::Read || Call == ECall::Delete || Path.EndsWith(TEXT(".lock")) || Calls++ != Point) return 0;
			Target = FString::Printf(TEXT("%d %s"), int32(Call), *Path.RightChop(Path.Find(TEXT("."))));
			return Growth > 0 ? ERROR_DISK_FULL : ERROR_IO_DEVICE;
		};
		const auto Result = Vault.Save(true, false);
		Disk.Fault = {};
		if (Target.IsEmpty()) break;
		++Failed;
		// Look before the next access cleans up. A full disk needs the space now, for the live world's own log.
		const int64 Left = Disk.Used.Load() - Used;
		FESQLGeneration Found;
		const auto Latest = Vault.Slot.Latest(Found);
		const int64 Previous = Vault.Saves.Last().Number;
		if (!Result.IsSuccess() && Result.Status != EESQLStatus::OutcomeUnknown)
		{
			if (!Latest.IsSuccess() || Found.Number != Previous)
				Problems.FindOrAdd(FString::Printf(TEXT("After a refused save %lld is open in place of %lld. "), Found.Number, Previous) + Latest.Message)++;
			if (Left > 0) Problems.FindOrAdd(FString::Printf(TEXT("The failed attempt keeps %lld bytes. %s"), Left, *Result.Message))++;
		}
		else if (Latest.IsSuccess() && Found.Number > Previous) Vault.Remember(Found);
		const auto Next = Vault.Save(true);
		if (!Next.IsSuccess()) Problems.FindOrAdd(TEXT("The next save failed. ") + Next.Message)++;
		const auto After = FDiskImage::Load(Vault.Slot.Directory);
		for (const auto& File : Before.Files)
			if (After.Files.FindRef(File.Key) != File.Value) Problems.FindOrAdd(TEXT("An older save changed"))++;
	}
	for (const auto& Problem : Problems)
		AddError(FString::Printf(TEXT("%d of %d failed calls. %s"), Problem.Value, Failed, *Problem.Key));
	TestTrue(FString::Printf(TEXT("Reached the calls of a save, %d"), Failed), Failed > 25);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDeepFolderTest, "UnrealExtendedSQL.Stress.Slots.DeepFolder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressDeepFolderTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// Windows refuses paths from 260 characters unless a program asks for them. The engine's own file functions do.
	// A deep user folder with long profile and slot names reaches that length only for some of the files of a slot.
	for (const int32 Length : {150, 185, 191, 196, 204, 230, 300})
	{
		FTestFolder Folder(TEXT("Deep"));
		FString Directory = Folder.Root / TEXT("\u015fehir");
		while (Directory.Len() < Length) Directory /= FString::ChrN(FMath::Clamp(Length - Directory.Len() - 1, 1, 60), 'd');
		FDisk Disk(Folder.Root);
		Disk.bShortPaths = true;
		FVault Vault(Directory);
		FString Failed;
		const auto Expect = [&](const TCHAR* Step, const FESQLResult& Result)
		{
			if (Failed.IsEmpty() && !Result.IsSuccess()) Failed = FString::Printf(TEXT("%s: %s"), Step, *Result.Message);
			return Failed.IsEmpty();
		};
		FESQLGeneration Found;
		Vault.Slot.Retain = 2;
		if (Expect(TEXT("prepare"), Vault.Slot.Prepare(Vault.Plan, Found)) && (Vault.Remember(Found), Vault.Open(Found.Path)) &&
			Expect(TEXT("save"), Vault.Save(false)) && Expect(TEXT("paired save"), Vault.Save(true)) && Expect(TEXT("save"), Vault.Save(true)))
		{
			Expect(TEXT("read"), Vault.Slot.Latest(Found));
			TestEqual(TEXT("Newest save"), Found.Number, int64(4));
			FESQLUpgradeReport Report;
			FESQLProfile Live;
			Live.Id = Vault.Plan.ProfileId;
			Live.Path = Directory / TEXT("live_world_of_a_long_running_campaign.db");
			Live.Storage = EESQLStorage::Durable;
			Live.OpenMode = EESQLOpenMode::OpenExisting;
			Live.bManagedWorld = true;
			TSharedPtr<FESQLSession> World;
			if (Expect(TEXT("create live world"), FESQLWorld::Prepare(Vault.Plan, Found.Path, Live.Path, Report)) &&
				Expect(TEXT("open live world"), FESQLSession::Open(Live, World)))
				Expect(TEXT("close live world"), World->Close());
			Expect(TEXT("delete"), Vault.Slot.Delete());
		}
		TestTrue(FString::Printf(TEXT("A slot folder of %d characters works. %s"), Directory.Len(), *Failed),
			Failed.IsEmpty() && Vault.Slot.Latest(Found).Status == EESQLStatus::NotFound);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressBrokenSlotTest, "UnrealExtendedSQL.Stress.Slots.NoHealthySave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressBrokenSlotTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// Every save of a slot is damaged while the world itself plays on. It must not stay without a copy for ever.
	FTestFolder Folder(TEXT("Broken"));
	FVault Vault(Folder.Root / TEXT("slot"));
	if (!TestTrue(TEXT("Start"), Vault.Start() && Vault.Save(false).IsSuccess())) return false;
	for (const FSaved& Save : Vault.Saves)
	{
		TArray<uint8> Bytes;
		const FString Path = Vault.Slot.Directory / Save.Stem + TEXT(".db");
		if (!FFileHelper::LoadFileToArray(Bytes, *Path)) return false;
		Bytes[Bytes.Num() / 2] ^= 1;
		if (!FFileHelper::SaveArrayToFile(Bytes, *Path)) return false;
	}
	FESQLGeneration Found;
	TestTrue(TEXT("Damage found"), Vault.Slot.Latest(Found).Status == EESQLStatus::Damaged);
	TestTrue(TEXT("A new game never starts silently over damaged saves"), Vault.Slot.Prepare(Vault.Plan, Found).Status == EESQLStatus::Damaged);
	const auto Result = Vault.Save(false);
	TestTrue(TEXT("The healthy world can be saved again. ") + Result.Message, Result.IsSuccess());
	TestTrue(TEXT("It opens"), Vault.Slot.Latest(Found).IsSuccess() && Found.Meta.Revision == Vault.Session->GetRevision());
	for (const FSaved& Save : Vault.Saves)
		TestTrue(TEXT("Damaged saves stay for diagnosis"),
			IFileManager::Get().FileExists(*(Vault.Slot.Directory / Save.Stem + TEXT(".db"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCopyRetryTest, "UnrealExtendedSQL.Stress.Slots.CopyRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCopyRetryTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// Copy to a path the project chose. Fail or kill the copy at each file call. The path then holds a complete copy or
	// nothing, and copying there again works without any cleanup by the project.
	FTestFolder Folder(TEXT("Copy"));
	FVault Vault(Folder.Root / TEXT("slot"));
	if (!TestTrue(TEXT("Start"), Vault.Start())) return false;
	const FString Exports = Folder.Root / TEXT("exports");
	const FString Target = Exports / TEXT("world.db");
	FDisk Disk(Exports);
	if (!TestTrue(TEXT("Install hooks"), Disk.IsInstalled())) return false;
	const auto Copy = [&]
	{
		auto Answer = FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply."));
		Vault.Session->CopyTo(Target, [&Answer](FESQLResult Result) { Answer = MoveTemp(Result); });
		Vault.Pump();
		return Answer;
	};
	const auto Clear = [&]
	{
		IFileManager::Get().DeleteDirectory(*Exports, false, true);
		return IFileManager::Get().MakeDirectory(*Exports, true);
	};
	TMap<FString, int32> Problems;
	// The path must hold a whole world or be free. Either way the next copy finds nothing in its way.
	const auto Check = [&](const FString& Where)
	{
		if (IFileManager::Get().FileExists(*Target))
		{
			FESQLProfile Reader;
			Reader.Id = Vault.Plan.ProfileId;
			Reader.SnapshotPath = Target;
			Reader.bManagedWorld = true;
			TSharedPtr<FESQLSession> World;
			const auto Opened = FESQLSession::Open(Reader, World);
			if (!Opened.IsSuccess()) Problems.FindOrAdd(Where + TEXT(" left a file that is no world. ") + Opened.Message)++;
			if (World) World->Close();
			IFileManager::Get().Delete(*Target);
		}
		const auto Again = Copy();
		if (!Again.IsSuccess()) Problems.FindOrAdd(Where + TEXT(" blocks the next copy. ") + Again.Message)++;
	};
	int32 Failed = 0;
	for (int32 Point = 0;; ++Point)
	{
		if (!TestTrue(TEXT("Fresh folder"), Clear())) return false;
		TAtomic<int32> Calls{0};
		TAtomic<bool> bHit{false};
		Disk.Fault = [&](ECall Call, const FString&, int64 Growth) -> uint32
		{
			if (Call == ECall::Close || Call == ECall::Read || Calls++ != Point) return 0;
			bHit.Store(true);
			return Growth > 0 ? ERROR_DISK_FULL : ERROR_IO_DEVICE;
		};
		const auto Result = Copy();
		Disk.Fault = {};
		if (!bHit.Load()) break;
		++Failed;
		if (Result.IsSuccess() != IFileManager::Get().FileExists(*Target))
			Problems.FindOrAdd(FString::Printf(TEXT("A failed call returned %s but the file is %s. %s"), Result.IsSuccess() ? TEXT("success")
				: TEXT("an error"), IFileManager::Get().FileExists(*Target) ? TEXT("there") : TEXT("missing"), *Result.Message))++;
		Check(TEXT("A failed call"));
	}
	Clear();
	Disk.bRecord = true;
	if (!TestTrue(TEXT("Record a copy"), Copy().IsSuccess())) return false;
	Disk.bRecord = false;
	const auto Steps = MoveTemp(Disk.Steps);
	FDiskImage Image;
	for (const FStep& Step : Steps)
	{
		Image.Apply(Step);
		if (!TestTrue(TEXT("Fresh folder"), Clear() && Image.Save(Exports))) return false;
		Check(TEXT("A killed copy"));
	}
	for (const auto& Problem : Problems)
		AddError(FString::Printf(TEXT("%d of %d failures and %d kills. %s"), Problem.Value, Failed, Steps.Num(), *Problem.Key));
	TestTrue(TEXT("Reached the calls of a copy"), Failed > 15 && Steps.Num() > 15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSlotModelTest, "UnrealExtendedSQL.Stress.Slots.Model",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressSlotModelTest::RunTest(const FString&)
{
	using namespace ESQL::StressSlots;
	// Random saves, retention, prunes, damage, repairs, restores, deletions and leftovers against a model of the slot.
	FTestFolder Folder(TEXT("Model"));
	FDisk Disk(Folder.Root);
	FVault Vault(Folder.Root / TEXT("slot"));
	struct FKnown
	{
		FSaved Save;
		int64 Epoch = 1;
		FString Broken;
		TArray<uint8> Before;
	};
	TArray<FKnown> Model;
	int64 Epoch = 1, Highest = 0;
	const auto Add = [&](const FESQLGeneration& Generation)
	{
		Vault.Remember(Generation);
		FKnown& Known = Model.AddDefaulted_GetRef();
		Known.Save = Vault.Saves.Last();
		Known.Epoch = Generation.Meta.Epoch;
		Highest = Known.Save.Number;
	};
	const auto Newest = [&]() -> const FKnown*
	{
		for (int32 I = Model.Num() - 1; I >= 0; --I) if (Model[I].Broken.IsEmpty()) return &Model[I];
		return nullptr;
	};
	// Healthy saves beyond the limit go. Damaged ones neither count nor go.
	const auto Retire = [&](int32 Keep, int32 Count)
	{
		for (int32 I = Count - 1; I >= 0; --I)
			if (Model[I].Broken.IsEmpty() && --Keep < 0) Model.RemoveAt(I);
	};
	const auto Path = [&](const FString& Name) { return Vault.Slot.Directory / Name; };
	const auto Begin = [&]
	{
		FESQLGeneration First;
		if (!Vault.Slot.Prepare(Vault.Plan, First).IsSuccess()) return false;
		Vault.Value = 0;
		Epoch = 1;
		Add(First);
		return Vault.Open(First.Path);
	};
	if (!TestTrue(TEXT("Start"), Disk.IsInstalled() && Begin())) return false;
	FRandomStream Random(Seed());
	int32 Counts[8] = {};
	for (int32 Step = 0; Step < 500 * Scale() && !HasAnyErrors(); ++Step)
	{
		const int32 Kind = Random.RandRange(0, 19);
		const FString Where = FString::Printf(TEXT("Seed %d step %d kind %d."), Seed(), Step, Kind);
		if (Kind < 9)
		{
			Vault.Slot.Retain = Random.RandRange(0, 3);
			if (Vault.Slot.Retain == 1) Vault.Slot.Retain = 2;
			const int32 Previous = Model.Num();
			const auto Result = Vault.Save(Random.RandRange(0, 2) == 0, false);
			FESQLGeneration Found;
			if (!TestTrue(Where + TEXT(" Save. ") + Result.Message, Result.IsSuccess() && Result.Message.IsEmpty() &&
				Vault.Slot.Latest(Found).IsSuccess())) return false;
			TestTrue(Where + TEXT(" A new number, never used before"), Found.Number > Highest &&
				!Model.ContainsByPredicate([&](const FKnown& Known) { return Known.Save.Stem == FPaths::GetBaseFilename(Found.Path); }));
			Add(Found);
			if (Vault.Slot.Retain && Previous >= Vault.Slot.Retain) Retire(Vault.Slot.Retain - 1, Previous);
			++Counts[0];
		}
		else if (Kind < 13)
		{
			FKnown& Known = Model[FMath::Max(Random.RandRange(0, Model.Num() - 1), Random.RandRange(0, Model.Num() - 1))];
			if (!Known.Broken.IsEmpty()) continue;
			Known.Broken = Known.Save.Stem + (Random.RandRange(0, 1) ? TEXT(".db") : Known.Save.Actors.Num() && Random.RandRange(0, 1)
				? TEXT(".actor") : TEXT(".proof"));
			if (!FFileHelper::LoadFileToArray(Known.Before, *Path(Known.Broken))) return false;
			auto Bytes = Known.Before;
			Bytes[Random.RandRange(0, Bytes.Num() - 1)] ^= uint8(1 << Random.RandRange(0, 7));
			if (!FFileHelper::SaveArrayToFile(Bytes, *Path(Known.Broken))) return false;
			++Counts[1];
		}
		else if (Kind == 13)
		{
			for (FKnown& Known : Model)
			{
				if (Known.Broken.IsEmpty() || Random.RandRange(0, 1)) continue;
				if (!FFileHelper::SaveArrayToFile(Known.Before, *Path(Known.Broken))) return false;
				Known.Broken.Reset();
				++Counts[2];
			}
			// A repaired save can again be newer than the running world expects. Continue from the newest one.
			if (const FKnown* Last = Newest())
			{
				if (!TestTrue(Where + TEXT(" Continue"), Vault.Open(Path(Last->Save.Stem + TEXT(".db"))))) return false;
				Vault.Value = Last->Save.Value;
				Epoch = Last->Epoch;
			}
		}
		else if (Kind < 16)
		{
			const int32 Keep = Random.RandRange(2, 4);
			TestTrue(Where + TEXT(" Prune"), Vault.Slot.Prune(Keep).IsSuccess());
			Retire(Keep, Model.Num());
			++Counts[3];
		}
		else if (Kind == 16)
		{
			const FKnown* Last = Newest();
			FESQLGeneration Found;
			const auto Result = Vault.Slot.Prepare(Vault.Plan, Found, true);
			if (!Last || !Last->Save.Actors.IsEmpty())
			{
				TestTrue(Where + TEXT(" No restore without a healthy SQL save. ") + Result.Message,
					Result.Status == (Last ? EESQLStatus::Refused : EESQLStatus::Damaged));
				continue;
			}
			if (!TestTrue(Where + TEXT(" Restore. ") + Result.Message, Result.IsSuccess() && Found.Number > Highest &&
				Found.Meta.Epoch == Last->Epoch + 1)) return false;
			// The world from before the restore is obsolete from now on.
			const bool bStale = Epoch <= Last->Epoch;
			Vault.Slot.Retain = 0;
			if (bStale) TestTrue(Where + TEXT(" A stale writer is refused"), Vault.Save(false, false).Status == EESQLStatus::Refused);
			Vault.Value = Last->Save.Value;
			Add(Found);
			Epoch = Found.Meta.Epoch;
			if (!TestTrue(Where + TEXT(" Open the restored world"), Vault.Open(Found.Path))) return false;
			++Counts[4];
		}
		else if (Kind == 17 && Random.RandRange(0, 3) == 0)
		{
			TestTrue(Where + TEXT(" Delete"), Vault.Slot.Delete().IsSuccess());
			FESQLGeneration Found;
			TestTrue(Where + TEXT(" Deleted"), Vault.Slot.Latest(Found).Status == EESQLStatus::NotFound);
			Model.Reset();
			if (!TestTrue(Where + TEXT(" Start again"), Begin())) return false;
			++Counts[5];
		}
		else
		{
			const TCHAR* Suffixes[] = {TEXT(".tmp"), TEXT(".tmp-journal"), TEXT(".proof"), TEXT(".proof.tmp"), TEXT(".actor"), TEXT(".db-wal")};
			for (int32 Left = Random.RandRange(1, 4); Left > 0; --Left)
				FFileHelper::SaveStringToFile(TEXT("left by a crash"), *Path(FString::Printf(TEXT("g%019lld_%s%s"),
					Highest + Random.RandRange(-1, 2), *FGuid::NewGuid().ToString(EGuidFormats::Digits), Suffixes[Random.RandRange(0, 5)])));
			++Counts[6];
		}

		FESQLGeneration Found;
		const auto Result = Vault.Slot.Latest(Found);
		const FKnown* Expected = Newest();
		if (Expected)
			TestTrue(FString::Printf(TEXT("%s Save %lld opens, found %lld. %s"), *Where, Expected->Save.Number, Found.Number, *Result.Message),
				Result.IsSuccess() && Found.Number == Expected->Save.Number && Found.Meta.Revision == Expected->Save.Revision &&
				Found.Meta.Epoch == Expected->Epoch && Found.Actors.IsSet() == !Expected->Save.Actors.IsEmpty() &&
				(!Found.Actors || Found.Actors->Bytes == Expected->Save.Actors));
		else TestTrue(Where + TEXT(" Only damaged saves. ") + Result.Message, Result.Status == EESQLStatus::Damaged);
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *Path(TEXT("*")), true, false);
		TSet<FString> Kept = {TEXT("esql.lock")};
		for (const FKnown& Known : Model)
		{
			Kept.Append({Known.Save.Stem + TEXT(".db"), Known.Save.Stem + TEXT(".proof")});
			if (Known.Save.Actors.Num()) Kept.Add(Known.Save.Stem + TEXT(".actor"));
		}
		for (const FString& File : Files) TestTrue(Where + TEXT(" Unexpected file ") + File, Kept.Contains(File));
		TestEqual(Where + TEXT(" Files"), Files.Num(), Kept.Num());
		// Leave some room for damage, but do not let the folder grow for ever.
		if (Model.Num() > 12)
		{
			TestTrue(TEXT("Clear"), Vault.Slot.Delete().IsSuccess());
			Model.Reset();
			if (!TestTrue(TEXT("Start again"), Begin())) return false;
		}
	}
	for (int32 I = 0; I < 7; ++I) TestTrue(FString::Printf(TEXT("Reached operation %d"), I), Counts[I] > 0);
	AddInfo(FString::Printf(TEXT("Seed %d. %d saves, %d damaged, %d repaired, %d prunes, %d restores, %d deletions, %d leftovers"),
		Seed(), Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], Counts[5], Counts[6]));
	return true;
}

#endif
