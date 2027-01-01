// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressDisk.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "ESQLSession.h"
#include "ESQLSlot.h"
#include "ESQLWorld.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

/** A world that was closed normally. A changed value has to be found at the next open, and a healthy world never refused. */
namespace ESQL::StressClosed
{
	using namespace ESQL::StressDisk;

	const TCHAR* const World = TEXT("live.db");
	const TCHAR* const Proof = TEXT("live.db.proof");

	struct FHome
	{
		const FString Root, Path;
		FESQLWorldPlan Plan;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Session;

		explicit FHome(const FString& Folder) : Root(Folder), Path(Folder / World)
		{
			IFileManager::Get().MakeDirectory(*Root, true);
			Plan.ProfileId = TEXT("home");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			// Every kind of value, a secondary index and, after the first turn, free pages.
			Release.Schema = TEXT("CREATE TABLE item(id INTEGER PRIMARY KEY,owner INTEGER NOT NULL,weight REAL NOT NULL,")
				TEXT("name TEXT NOT NULL,data BLOB NOT NULL) STRICT;CREATE INDEX item_owner ON item(owner,name);")
				TEXT("CREATE TABLE place(id INTEGER PRIMARY KEY,x INTEGER NOT NULL) STRICT;");
			Release.WorldSeed = TEXT("INSERT INTO item WITH RECURSIVE n(id) AS (SELECT 1 UNION ALL SELECT id+1 FROM n WHERE id<220) ")
				TEXT("SELECT id,(id*7919)%50,id*0.37,printf('item %05d in a chest',id),CAST(printf('%09d%09d',id*31,id*77) AS BLOB) ")
				TEXT("FROM n WHERE true ON CONFLICT(id) DO NOTHING;INSERT INTO place VALUES(1,0) ON CONFLICT(id) DO NOTHING;");
			Profile.Id = Plan.ProfileId;
			Profile.Path = Path;
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			Profile.Limits.ReadTimeoutMs = 60000;
		}
		~FHome() { if (Session) Session->Close(); }

		FESQLResult Create()
		{
			FESQLUpgradeReport Report;
			return FESQLWorld::Prepare(Plan, {}, Path, Report);
		}

		FESQLResult Open()
		{
			Session.Reset();
			return FESQLSession::Open(Profile, Session);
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

		FESQLResult Run(TConstArrayView<FString> Statements)
		{
			FESQLCommand Command;
			for (const FString& Sql : Statements) Command.Statements.AddDefaulted_GetRef().Sql = Sql;
			auto Answer = FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply."));
			Session->Write(MoveTemp(Command), [&Answer](FESQLResult Result) { Answer = MoveTemp(Result); });
			Pump();
			return Answer;
		}

		FESQLResult Write(int64 Turn)
		{
			return Run({FString::Printf(TEXT("UPDATE item SET weight=weight+%lld,name=printf('turn %05d item %%05d',id) WHERE id%%7=%lld"),
				Turn, int32(Turn), Turn % 7), FString::Printf(TEXT("UPDATE place SET x=%lld"), Turn),
				TEXT("INSERT INTO item SELECT id+1000,owner,weight,name,data FROM item WHERE id<120"), TEXT("DELETE FROM item WHERE id>1000")});
		}

		/** Open, write and close as a player does. */
		FESQLResult Play(int64 Turn)
		{
			FESQLResult Result = Open();
			if (Result.IsSuccess()) Result = Write(Turn);
			return Result.IsSuccess() ? Session->Close() : Result;
		}

		FESQLResult Save(const FESQLSlot& Slot, FESQLGeneration& Out)
		{
			auto Answer = FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply."));
			Session->SaveSlot(Slot, {}, [&](FESQLResult Result, FESQLGeneration Generation)
			{
				Answer = MoveTemp(Result);
				Out = MoveTemp(Generation);
			});
			Pump();
			return Answer;
		}

		/** Every value in the file and in its index, read without a session. */
		static FString Content(const FString& File)
		{
			FString Out;
			sqlite3* Db = nullptr;
			ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
			if (sqlite3_open_v2(TCHAR_TO_UTF8(*File), &Db, SQLITE_OPEN_READONLY, FileLayer::Name()) != SQLITE_OK) return TEXT("unreadable");
			const auto Add = [&](const FString& Sql, TArray<FString>* Names = nullptr)
			{
				sqlite3_stmt* Row = nullptr;
				int Code = sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Row, nullptr);
				while (Code == SQLITE_OK && (Code = sqlite3_step(Row)) == SQLITE_ROW)
				{
					for (int32 I = 0; I < sqlite3_column_count(Row); ++I)
						Out += UTF8_TO_TCHAR(sqlite3_column_text(Row, I)) + FString(TEXT("|"));
					if (Names) Names->Add(UTF8_TO_TCHAR(sqlite3_column_text(Row, 0)));
					Code = SQLITE_OK;
				}
				if (Code != SQLITE_DONE) Out += FString::Printf(TEXT("error %d"), Code);
				sqlite3_finalize(Row);
			};
			TArray<FString> Names;
			Add(TEXT("SELECT name,sql FROM sqlite_schema WHERE type='table' ORDER BY name"), &Names);
			Add(TEXT("SELECT user_version,application_id FROM pragma_user_version,pragma_application_id"));
			Add(TEXT("SELECT owner,name,id FROM item INDEXED BY item_owner ORDER BY owner,name,id"));
			Add(TEXT("SELECT quote(weight),quote(data) FROM item NOT INDEXED ORDER BY id"));
			for (const FString& Name : Names) Add(TEXT("SELECT * FROM \"") + Name + TEXT("\" NOT INDEXED"));
			return Out;
		}

		static FString StateOf(const FString& File)
		{
			sqlite3* Db = nullptr;
			ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
			FESQLUpgradeReport Meta;
			if (sqlite3_open_v2(TCHAR_TO_UTF8(*File), &Db, SQLITE_OPEN_READONLY, FileLayer::Name()) != SQLITE_OK ||
				!FESQLWorld::ReadMeta(Db, Meta).IsSuccess()) return {};
			return FString::Printf(TEXT("%s %lld %lld"), *Meta.WorldId, Meta.Epoch, Meta.Revision);
		}
	};

	inline bool Put(const FString& Path, const TArray<uint8>& Bytes) { return FFileHelper::SaveArrayToFile(Bytes, *Path); }
	inline bool Exists(const FString& Path) { return IFileManager::Get().FileExists(*Path); }
	/** The operator ignores case, and one bit can be all that separates a from A. */
	inline bool SameText(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }

	/** Exact, because the engine rounds file times to a second. */
	inline uint64 TimeOf(const FString& Path)
	{
		WIN32_FILE_ATTRIBUTE_DATA Info{};
		::GetFileAttributesExW(*Path, GetFileExInfoStandard, &Info);
		return (static_cast<uint64>(Info.ftLastWriteTime.dwHighDateTime) << 32) | Info.ftLastWriteTime.dwLowDateTime;
	}

	inline bool SetTime(const FString& Path, uint64 Time)
	{
		const HANDLE File = ::CreateFileW(*Path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		const FILETIME Value{static_cast<DWORD>(Time), static_cast<DWORD>(Time >> 32)};
		const bool bSet = File != INVALID_HANDLE_VALUE && ::SetFileTime(File, nullptr, nullptr, &Value);
		::CloseHandle(File);
		return bSet;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedDamageTest, "UnrealExtendedSQL.Stress.Closed.Damage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressClosedDamageTest::RunTest(const FString&)
{
	using namespace ESQL::StressClosed;
	// Damage a closed world at random places. No such world may open with another value than it was closed with.
	FTestFolder Folder(TEXT("Damage"));
	FHome Home(Folder.Root / TEXT("home"));
	FDiskImage Older;
	bool bPlayed = Home.Create().IsSuccess();
	for (int64 Turn = 1; Turn <= 4; ++Turn)
	{
		if (Turn == 4) Older = FDiskImage::Load(Home.Root);
		bPlayed &= Home.Play(Turn).IsSuccess();
	}
	if (!TestTrue(TEXT("Play four sessions"), bPlayed)) return false;
	const FDiskImage Closed = FDiskImage::Load(Home.Root);
	const TArray<uint8>& Good = Closed.Files.FindChecked(World);
	const FString Content = FHome::Content(Home.Path), State = FHome::StateOf(Home.Path);
	const uint64 Time = TimeOf(Home.Path);

	// The identity of the world takes few bytes, so aim at all of them once.
	TArray<int32> Identity;
	const FTCHARToUTF8 Id(*State.Left(32));
	for (int32 At = 0; At + Id.Length() < Good.Num(); ++At)
		if (FMemory::Memcmp(Good.GetData() + At, Id.Get(), Id.Length()) == 0)
			for (int32 I = At - 24; I < At + Id.Length() + 8; ++I) Identity.Add(I);
	if (!TestTrue(TEXT("Found the identity"), Identity.Num() > 0)) return false;

	FRandomStream Random(Seed());
	const int32 Aimed = Identity.Num() * 8, Trials = Aimed + 700 * Scale();
	TMap<FString, int32> Broken;
	int32 Refused = 0, Harmless = 0, Changed = 0, Otherwise = 0, Rewritten = 0, Same = 0;
	for (int32 Trial = 0; Trial < Trials; ++Trial)
	{
		TArray<uint8> Bytes = Good;
		FString What;
		const int32 Kind = Trial < Aimed ? 0 : Random.RandRange(0, 9);
		if (Kind < 7)
		{
			const int32 At = Trial < Aimed ? Identity[Trial / 8] : Random.RandRange(0, Good.Num() - 1);
			const int32 Bit = Trial < Aimed ? Trial % 8 : Random.RandRange(0, 7);
			Bytes[At] ^= 1 << Bit;
			What = FString::Printf(TEXT("bit %d of byte %d"), Bit, At);
		}
		else if (Kind == 7)
		{
			const int32 At = Random.RandRange(0, Good.Num() / 512 - 1) * 512;
			for (int32 I = At; I < At + 512; ++I) Bytes[I] = Random.FRand() < .5f ? 0 : static_cast<uint8>(Random.RandHelper(256));
			What = FString::Printf(TEXT("sector at %d"), At);
		}
		else if (Kind == 8)
		{
			// The disk confirmed the last write of a page and never did it.
			const TArray<uint8>& Before = Older.Files.FindChecked(World);
			const int32 At = Random.RandRange(0, FMath::Min(Good.Num(), Before.Num()) / 4096 - 1) * 4096;
			FMemory::Memcpy(Bytes.GetData() + At, Before.GetData() + At, 4096);
			What = FString::Printf(TEXT("older page at %d"), At);
		}
		else
		{
			const int32 At = Random.RandRange(0, Good.Num() - 16);
			for (int32 I = At; I < At + 16; ++I) Bytes[I] = static_cast<uint8>(Random.RandHelper(256));
			What = FString::Printf(TEXT("16 bytes at %d"), At);
		}
		if (Bytes == Good)
		{
			++Same;
			continue;
		}
		// Damage on the medium leaves the time of the last write alone. A program that writes into the file does not.
		const bool bMedium = Trial < Aimed || Trial % 4 != 0;
		bool bReady = Put(Home.Path, Bytes);
		if (const auto* Signed = Closed.Files.Find(Proof)) bReady &= Put(Home.Root / Proof, *Signed);
		if (bMedium) bReady &= SetTime(Home.Path, Time);
		if (!TestTrue(TEXT("Write case"), bReady)) return false;
		const auto Result = Home.Open();
		if (Home.Session) Home.Session->Close();
		if (Result.Status == EESQLStatus::Damaged)
		{
			++Refused;
			const FDiskImage After = FDiskImage::Load(Home.Root);
			if (bMedium && (After.Files.FindChecked(World) != Bytes ||
				(Closed.Files.Contains(Proof) && After.Files.FindRef(Proof) != Closed.Files.FindChecked(Proof))))
				++Broken.FindOrAdd(TEXT("A refused world was changed"));
			continue;
		}
		if (!Result.IsSuccess())
		{
			++Otherwise;
			if (bMedium) ++Broken.FindOrAdd(TEXT("Refused, but not as damaged. ") + Result.Message);
			continue;
		}
		if (SameText(FHome::Content(Home.Path), Content))
		{
			++Harmless;
			continue;
		}
		// A program that writes another revision into the file makes it another state of the world.
		if (!bMedium && !SameText(FHome::StateOf(Home.Path), State))
		{
			++Rewritten;
			continue;
		}
		if (++Changed == 1)
			AddError(FString::Printf(TEXT("Seed %d trial %d. The world opened with a changed value after damage to %s"), Seed(), Trial, *What));
	}
	for (const auto& Problem : Broken) AddError(FString::Printf(TEXT("%d of %d. %s"), Problem.Value, Trials, *Problem.Key));
	TestEqual(TEXT("Worlds that opened with a changed value"), Changed, 0);
	AddInfo(FString::Printf(TEXT("Seed %d. %d trials, %d refused as damaged, %d refused otherwise, %d opened with a changed value, %d opened with the same ")
		TEXT("values, %d got another revision from a program, %d without a change. %d bytes"), Seed(), Trials, Refused, Otherwise, Changed, Harmless,
		Rewritten, Same, Good.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedProofTest, "UnrealExtendedSQL.Stress.Closed.DamagedProof",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressClosedProofTest::RunTest(const FString&)
{
	using namespace ESQL::StressClosed;
	// Damage can hit the checksum file instead of the world. The world is healthy then and has to open.
	FTestFolder Folder(TEXT("DamagedProof"));
	FHome Home(Folder.Root / TEXT("home"));
	if (!TestTrue(TEXT("Play"), Home.Create().IsSuccess() && Home.Play(1).IsSuccess() && Home.Play(2).IsSuccess())) return false;
	const FDiskImage Closed = FDiskImage::Load(Home.Root);
	const FString Content = FHome::Content(Home.Path);
	const uint64 Time = TimeOf(Home.Path);
	TArray<TArray<uint8>> Cases;
	const TArray<uint8> Signed = Closed.Files.FindRef(Proof);
	for (int32 At = 0; At < Signed.Num(); ++At)
	{
		TArray<uint8> Bytes = Signed;
		Bytes[At] ^= 1 << ((At * 5 + Seed()) % 8);
		Cases.Add(MoveTemp(Bytes));
		Cases.Emplace(Signed.GetData(), At);
	}
	Cases.AddDefaulted_GetRef().SetNumZeroed(Signed.Num());
	Cases.AddDefaulted_GetRef().Init('|', 900);
	Cases.AddDefaulted_GetRef().Init('A', 3000000);
	int32 Failed = 0;
	for (int32 I = 0; I < Cases.Num(); ++I)
	{
		if (!TestTrue(TEXT("Write case"), Closed.Save(Home.Root) && SetTime(Home.Path, Time) &&
			Put(Home.Root / Proof, Cases[I]))) return false;
		const auto Result = Home.Open();
		if (Home.Session) Home.Session->Close();
		if (Result.IsSuccess() && SameText(FHome::Content(Home.Path), Content)) continue;
		if (++Failed == 1) AddError(FString::Printf(TEXT("Seed %d case %d. A healthy world was refused. %s"), Seed(), I, *Result.Message));
	}
	TestEqual(TEXT("Healthy worlds that were refused"), Failed, 0);
	AddInfo(FString::Printf(TEXT("%d damaged proofs"), Cases.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedCrashTest, "UnrealExtendedSQL.Stress.Closed.Crashes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressClosedCrashTest::RunTest(const FString&)
{
	using namespace ESQL::StressClosed;
	// Several sessions that open, write, checkpoint, suspend and close. Stop them after every file call, also while the next
	// start recovers, and cut the power at random. A healthy world has to open each time. To make it harder, put back
	// checksums of earlier closes, as if their deletion had been lost.
	FTestFolder Folder(TEXT("ClosedCrash"));
	FRandomStream Random(Seed());
	TArray<FStep> Steps;
	TMap<int64, FString> History;
	TArray<TArray<uint8>> Proofs;
	int32 Created = 0;
	{
		FHome Home(Folder.Root / TEXT("play"));
		FDisk Disk(Home.Root);
		Disk.bRecord = true;
		bool bPlayed = Disk.IsInstalled() && Home.Create().IsSuccess();
		// Crash.NewProfile covers the creation itself.
		Created = Disk.Steps.Num();
		int64 Turn = 0;
		const auto Remember = [&](const TCHAR* Word)
		{
			Disk.Note(FString::Printf(TEXT("%s %lld"), Word, Home.Session->GetRevision()));
		};
		for (int32 Session = 0; Session < 7 && bPlayed; ++Session)
		{
			bPlayed &= Home.Open().IsSuccess();
			if (!bPlayed) break;
			bPlayed &= TestFalse(TEXT("No checksum lies beside a world in play"), Exists(Home.Root / Proof));
			Remember(TEXT("open"));
			// The third session writes nothing and the fourth writes the same values again, which moves only the revision.
			const int32 Writes = Session == 2 ? 0 : Session == 3 ? 1 : Random.RandRange(1, 4);
			for (int32 I = 0; I < Writes && bPlayed; ++I)
			{
				bPlayed &= (Session == 3 ? Home.Run({TEXT("UPDATE place SET x=x")}) : Home.Write(++Turn)).IsSuccess();
				Remember(TEXT("commit"));
				if (Random.FRand() < .3f)
				{
					bPlayed &= Home.Session->Suspend(60).IsSuccess();
					Remember(TEXT("sync"));
				}
			}
			const int64 Revision = Home.Session->GetRevision();
			bPlayed &= Home.Session->Close().IsSuccess();
			Disk.Note(FString::Printf(TEXT("sync %lld"), Revision));
			TArray<uint8> Bytes;
			if (FFileHelper::LoadFileToArray(Bytes, *(Home.Root / Proof), FILEREAD_Silent)) Proofs.AddUnique(MoveTemp(Bytes));
		}
		if (!TestTrue(TEXT("Hooks and sessions"), bPlayed)) return false;
		Steps = MoveTemp(Disk.Steps);
	}

	const FString Case = Folder.Root / TEXT("case");
	TMap<FString, int32> Broken;
	int32 Starts = 0;
	// Start again. The file must open at a committed state that is not older than what the caller was told.
	const auto Start = [&](const FDiskImage& Image, int64 Least, bool bAgain, TArray<FStep>* Recovery) -> FString
	{
		IFileManager::Get().DeleteDirectory(*Case, false, true);
		if (!Image.Save(Case)) return TEXT("Cannot write the case");
		if (!Image.Files.Contains(World)) return {};
		++Starts;
		FHome Home(Case);
		TUniquePtr<FDisk> Disk;
		if (Recovery)
		{
			Disk = MakeUnique<FDisk>(Case);
			Disk->bRecord = true;
		}
		const auto Opened = Home.Open();
		if (!Opened.IsSuccess()) return TEXT("A healthy world is refused. ") + Opened.Message;
		const int64 Revision = Home.Session->GetRevision();
		if (Revision < Least) return TEXT("An acknowledged commit is lost");
		if (Exists(Case / Proof)) return TEXT("An outdated checksum lies beside a world in play");
		if (!Home.Session->Close().IsSuccess()) return TEXT("The session does not close");
		if (Recovery) *Recovery = MoveTemp(Disk->Steps);
		Disk.Reset();
		const FString Content = FHome::Content(Home.Path);
		const FString Known = History.FindRef(Revision);
		if (Known.IsEmpty()) History.Add(Revision, Content);
		else if (!SameText(Known, Content)) return TEXT("The same revision has other values");
		// Go on, so that the next starts meet the checksums of this one.
		for (int32 Round = 0; bAgain && Round < 2; ++Round)
		{
			const auto Played = Home.Play(100 + Round);
			if (!Played.IsSuccess()) return TEXT("A later start refuses a healthy world. ") + Played.Message;
		}
		return {};
	};
	const auto Fail = [&](const FString& Problem, const TCHAR* Kind, int32 Point)
	{
		if (Problem.IsEmpty()) return;
		if (++Broken.FindOrAdd(Problem.Left(60)) == 1)
			AddError(FString::Printf(TEXT("Seed %d. %s behind operation %d of %d, %s. %s"), Seed(), Kind, Point, Steps.Num(),
				Point ? *Steps[Point - 1].Path : TEXT("start"), *Problem));
	};
	const auto Told = [&](int32 Point, bool bPower)
	{
		int64 Least = 0;
		for (int32 I = 0; I < Point; ++I)
			if (Steps[I].Kind == ECall::Note && (!bPower || Steps[I].Path.StartsWith(TEXT("sync"))))
				Least = FCString::Atoi64(*Steps[I].Path.RightChop(Steps[I].Path.Find(TEXT(" ")) + 1));
		return Least;
	};
	const auto Revive = [&](FDiskImage Image)
	{
		if (Proofs.Num()) Image.Files.Add(Proof, Proofs[Random.RandHelper(Proofs.Num())]);
		return Image;
	};

	FDiskImage Image;
	int32 Points = 0;
	for (int32 I = 0; I < Steps.Num(); ++I)
	{
		Image.Apply(Steps[I]);
		if (I < Created || Steps[I].Kind == ECall::Note || Steps[I].Kind == ECall::Sync) continue;
		// Plain writes to the log are alike. Take a share of them and every other call.
		if (++Points % FMath::Max(1, 3 / Scale()) && Steps[I].Kind == ECall::Write && !Steps[I].Path.Equals(Proof)) continue;
		TArray<FStep> Recovery;
		Fail(Start(Image, Told(I + 1, false), Points % 5 == 0, Points % 4 == 0 ? &Recovery : nullptr), TEXT("Crash"), I + 1);
		Fail(Start(Revive(Image), Told(I + 1, false), Points % 5 == 1, nullptr), TEXT("Crash with an older checksum"), I + 1);
		if (Recovery.IsEmpty()) continue;
		FDiskImage Next = Image;
		const int32 Second = Random.RandRange(1, Recovery.Num());
		for (int32 J = 0; J < Second; ++J) Next.Apply(Recovery[J]);
		// The recovery may have moved the world on by itself. Compare only what was acknowledged before it.
		Fail(Start(Next, Told(I + 1, false), false, nullptr), TEXT("Second crash"), I + 1);
	}
	for (int32 Trial = 0; Trial < 150 * Scale(); ++Trial)
	{
		const int32 Point = Random.RandRange(Created, Steps.Num());
		const FDiskImage Cut = LosePower(Steps, Point, Random);
		Fail(Start(Trial % 2 ? Revive(Cut) : Cut, Told(Point, true), Trial % 5 == 0, nullptr), TEXT("Power failure"), Point);
	}
	for (const auto& Problem : Broken) AddInfo(FString::Printf(TEXT("%d of %d starts. %s"), Problem.Value, Starts, *Problem.Key));
	AddInfo(FString::Printf(TEXT("Seed %d. %d operations, %d starts, %d different checksums"), Seed(), Steps.Num(), Starts, Proofs.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedOtherFileTest, "UnrealExtendedSQL.Stress.Closed.OtherFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressClosedOtherFileTest::RunTest(const FString&)
{
	using namespace ESQL::StressClosed;
	// A player restores a backup, a tool puts a save in place, an older build plays on. The checksum of the last close stays
	// beside another healthy file. Each has to open, also when the game crashes at any file call of that first start.
	FTestFolder Folder(TEXT("OtherFile"));
	FHome Home(Folder.Root / TEXT("home"));
	FHome Foreign(Folder.Root / TEXT("foreign"));
	FESQLSlot Plain{Folder.Root / TEXT("plain")}, Changed{Folder.Root / TEXT("changed")};
	Changed.Transform.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE place SET x=-1");
	FESQLGeneration Early, Same, Transformed;
	bool bReady = Home.Create().IsSuccess() && Foreign.Create().IsSuccess() && Foreign.Play(3).IsSuccess() && Home.Play(1).IsSuccess();
	const FDiskImage First = FDiskImage::Load(Home.Root);
	const uint64 FirstTime = TimeOf(Home.Path);
	bReady &= Home.Open().IsSuccess() && Home.Write(2).IsSuccess() && Home.Save(Plain, Early).IsSuccess() && Home.Write(3).IsSuccess() &&
		Home.Save(Plain, Same).IsSuccess() && Home.Save(Changed, Transformed).IsSuccess() && Home.Session->Close().IsSuccess();
	if (!TestTrue(TEXT("Play"), bReady)) return false;
	const FDiskImage Last = FDiskImage::Load(Home.Root);
	const FString LastState = FHome::StateOf(Home.Path);

	FESQLUpgradeReport Report;
	const FString Rebuilt = Folder.Root / TEXT("rebuilt.db"), Restored = Folder.Root / TEXT("restored.db"), Fresh = Folder.Root / TEXT("fresh.db");
	bReady = FESQLWorld::Prepare(Home.Plan, Home.Path, Rebuilt, Report).IsSuccess() &&
		FESQLWorld::Prepare(Home.Plan, Same.Path, Restored, Report, true).IsSuccess() && FESQLWorld::Prepare(Home.Plan, {}, Fresh, Report).IsSuccess();
	// An older build has to start first. No two closes of a real world share one tick of the system clock.
	FPlatformProcess::SleepNoStats(.02f);
	bReady &= Home.Play(4).IsSuccess();
	const FDiskImage Later = FDiskImage::Load(Home.Root);
	if (!TestTrue(TEXT("Prepare the other files"), bReady)) return false;
	// These three are at the very revision of the last close and still have other bytes.
	for (const FString& Path : {Same.Path, Transformed.Path, Rebuilt})
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *Path);
		TestTrue(TEXT("Same state, other bytes. ") + FPaths::GetCleanFilename(Path),
			SameText(FHome::StateOf(Path), LastState) && Bytes != Last.Files.FindChecked(World));
	}

	struct FCase { const TCHAR* Name; TArray<uint8> Bytes; uint64 Time; };
	TArray<FCase> Cases;
	const auto Add = [&](const TCHAR* Name, const FString& Path)
	{
		FCase& Case = Cases.Add_GetRef({Name, {}, TimeOf(Path)});
		FFileHelper::LoadFileToArray(Case.Bytes, *Path);
	};
	Cases.Add({TEXT("An older backup of the file"), First.Files.FindChecked(World), FirstTime});
	Cases.Add({TEXT("The work of a build without checksums"), Later.Files.FindChecked(World), TimeOf(Home.Path)});
	Add(TEXT("An older save"), Early.Path);
	Add(TEXT("The save of the last revision"), Same.Path);
	Add(TEXT("A transformed save of the last revision"), Transformed.Path);
	Add(TEXT("A rebuilt world of the same revision"), Rebuilt);
	Add(TEXT("A restored world"), Restored);
	Add(TEXT("A new world"), Fresh);
	Add(TEXT("Another world"), Foreign.Path);

	int32 Crashes = 0;
	const auto Start = [&](const TCHAR* Name, const FDiskImage* Crashed, const FCase& Case, TArray<FStep>* Steps)
	{
		const FString Root = Folder.Root / TEXT("case");
		IFileManager::Get().DeleteDirectory(*Root, false, true);
		FHome Next(Root);
		FDiskImage Image;
		if (Crashed) Image = *Crashed;
		else
		{
			Image.Files.Add(World, Case.Bytes);
			if (const auto* Signed = Last.Files.Find(Proof)) Image.Files.Add(Proof, *Signed);
		}
		if (!TestTrue(TEXT("Write case"), Image.Save(Root) && SetTime(Next.Path, Case.Time))) return;
		const FString Before = Crashed ? FString() : FHome::Content(Next.Path);
		TUniquePtr<FDisk> Disk;
		if (Steps)
		{
			Disk = MakeUnique<FDisk>(Root);
			Disk->bRecord = true;
		}
		auto Result = Next.Open();
		TestTrue(FString::Printf(TEXT("%s opens%s. %s"), Name, Crashed ? TEXT(" after a crash") : TEXT(""), *Result.Message), Result.IsSuccess());
		if (!Result.IsSuccess()) return;
		TestTrue(FString::Printf(TEXT("%s closes"), Name), Next.Session->Close().IsSuccess());
		if (Steps) *Steps = MoveTemp(Disk->Steps);
		Disk.Reset();
		if (!Crashed) TestTrue(FString::Printf(TEXT("%s keeps its values"), Name), SameText(FHome::Content(Next.Path), Before));
		Result = Next.Play(9);
		TestTrue(FString::Printf(TEXT("%s goes on. %s"), Name, *Result.Message), Result.IsSuccess() && Next.Open().IsSuccess());
	};
	for (const FCase& Case : Cases)
	{
		TArray<FStep> Steps;
		Start(Case.Name, nullptr, Case, &Steps);
		FDiskImage Image;
		Image.Files.Add(World, Case.Bytes);
		if (const auto* Signed = Last.Files.Find(Proof)) Image.Files.Add(Proof, *Signed);
		for (const FStep& Step : Steps)
		{
			Image.Apply(Step);
			++Crashes;
			Start(Case.Name, &Image, Case, nullptr);
		}
	}

	// Changed on purpose with a database tool. The answer says what to do, and doing it opens the world as edited.
	if (Last.Files.Contains(Proof))
	{
		TestTrue(TEXT("Put the last close back"), Last.Save(Home.Root));
		sqlite3* Db = nullptr;
		TestTrue(TEXT("Edit"), sqlite3_open_v2(TCHAR_TO_UTF8(*Home.Path), &Db, SQLITE_OPEN_READWRITE, ESQL::FileLayer::Name()) == SQLITE_OK &&
			sqlite3_exec(Db, "PRAGMA locking_mode=EXCLUSIVE;UPDATE place SET x=777", nullptr, nullptr, nullptr) == SQLITE_OK);
		sqlite3_close(Db);
		const auto Refused = Home.Open();
		TestTrue(TEXT("The edit is named with its remedy. ") + Refused.Message,
			Refused.Status == EESQLStatus::Damaged && Refused.Message.Contains(Proof));
		TestTrue(TEXT("The remedy works"), IFileManager::Get().Delete(*(Home.Root / Proof)) && Home.Open().IsSuccess() &&
			Home.Session->Close().IsSuccess() && FHome::Content(Home.Path).Contains(TEXT("777")));
	}
	AddInfo(FString::Printf(TEXT("%d files, %d crashes"), Cases.Num(), Crashes));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedFaultTest, "UnrealExtendedSQL.Stress.Closed.Faults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressClosedFaultTest::RunTest(const FString&)
{
	using namespace ESQL::StressClosed;
	// The checksum is an extra. Without it the world opens, plays and closes as before, whatever goes wrong with the file.
	FTestFolder Folder(TEXT("ClosedFaults"));
	FHome Home(Folder.Root / TEXT("home"));
	if (!TestTrue(TEXT("Play"), Home.Create().IsSuccess() && Home.Play(1).IsSuccess())) return false;
	const FDiskImage Closed = FDiskImage::Load(Home.Root);
	int32 Calls = 0;
	{
		FDisk Disk(Home.Root);
		TAtomic<int32> Count{0};
		Disk.Fault = [&Count](ECall, const FString& Path, int64) -> uint32 { Count += Path.EndsWith(TEXT(".proof")); return 0; };
		if (!TestTrue(TEXT("Count"), Disk.IsInstalled() && Home.Play(2).IsSuccess())) return false;
		Calls = Count.Load();
	}
	for (const uint32 Error : {uint32(ERROR_DISK_FULL), uint32(ERROR_ACCESS_DENIED), uint32(ERROR_WRITE_FAULT)})
	{
		// One call fails, or every call from this one on.
		for (int32 Trial = 0; Trial < Calls * 2; ++Trial)
		{
			const FString Where = FString::Printf(TEXT("Error %u, call %d of %d%s."), Error, Trial / 2 + 1, Calls, Trial % 2 ? TEXT(" and later") : TEXT(""));
			Closed.Save(Home.Root);
			{
				FDisk Disk(Home.Root);
				TAtomic<int32> Count{0};
				Disk.Fault = [&](ECall Call, const FString& Path, int64) -> uint32
				{
					if (!Path.EndsWith(TEXT(".proof"))) return 0;
					const int32 Now = Count++;
					return Call != ECall::Close && (Trial % 2 ? Now >= Trial / 2 : Now == Trial / 2) ? Error : 0;
				};
				const auto Played = Home.Play(3);
				TestTrue(Where + TEXT(" The session is not disturbed. ") + Played.Message, Played.IsSuccess());
			}
			const auto Next = Home.Play(4);
			TestTrue(Where + TEXT(" The world opens again. ") + Next.Message, Next.IsSuccess());
		}
	}

	// Another program holds the file for longer than any retry.
	if (Closed.Files.Contains(Proof))
	{
		Closed.Save(Home.Root);
		const HANDLE Held = ::CreateFileW(*(Home.Root / Proof), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
		const auto Played = Home.Play(5);
		TestTrue(TEXT("A held checksum does not stop the game. ") + Played.Message, Held != INVALID_HANDLE_VALUE && Played.IsSuccess());
		::CloseHandle(Held);
		TestTrue(TEXT("The checksum that stayed is outdated and does no harm"), Exists(Home.Root / Proof) && Home.Play(6).IsSuccess());
	}

	// A session that met a storage fault cannot vouch for its file. The next start checks the structure.
	Closed.Save(Home.Root);
	{
		FDisk Disk(Home.Root);
		TestTrue(TEXT("Open"), Home.Open().IsSuccess());
		Disk.Fault = [](ECall Call, const FString& Path, int64) -> uint32
		{
			return Call == ECall::Write && Path.EndsWith(TEXT("-wal")) ? ERROR_WRITE_FAULT : 0;
		};
		TestFalse(TEXT("The write fails"), Home.Write(7).IsSuccess());
		Disk.Fault = {};
		Home.Session->Close();
	}
	TestFalse(TEXT("No checksum after a storage fault"), Exists(Home.Root / Proof));
	TestTrue(TEXT("The world opens after the fault"), Home.Play(8).IsSuccess());
	AddInfo(FString::Printf(TEXT("%d calls on the checksum file per session"), Calls));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedReadersTest, "UnrealExtendedSQL.Stress.Closed.Readers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressClosedReadersTest::RunTest(const FString&)
{
	using namespace ESQL::StressClosed;
	// An upgrade, an inspection and a restore into memory read a closed world. They leave its checksum alone. After a game
	// update the upgrade is the first to read the player's world, so it has to notice a changed value as well.
	FTestFolder Folder(TEXT("Readers"));
	FHome Home(Folder.Root / TEXT("home"));
	if (!TestTrue(TEXT("Play"), Home.Create().IsSuccess() && Home.Play(1).IsSuccess() && Home.Play(2).IsSuccess())) return false;
	const FDiskImage Closed = FDiskImage::Load(Home.Root);
	const uint64 Time = TimeOf(Home.Path);
	int32 Made = 0;
	const auto Read = [&](const TCHAR* How)
	{
		TSharedPtr<FESQLSession> Reader;
		FESQLProfile Profile;
		Profile.Id = Home.Plan.ProfileId;
		FESQLUpgradeReport Report;
		if (FCString::Strcmp(How, TEXT("upgrade")) == 0)
			return FESQLWorld::Prepare(Home.Plan, Home.Path, Folder.Root / FString::Printf(TEXT("made_%d.db"), ++Made), Report);
		if (FCString::Strcmp(How, TEXT("inspection")) == 0)
		{
			Profile.Path = Home.Path;
			Profile.Storage = EESQLStorage::Image;
			Profile.Role = EESQLRole::Inspector;
			Profile.OpenMode = EESQLOpenMode::ReadOnly;
		}
		else Profile.SnapshotPath = Home.Path;
		const auto Result = FESQLSession::Open(Profile, Reader);
		if (Reader) Reader->Close();
		return Result;
	};
	// A value outside of every index. The structure stays sound, and so does a comparison with the indexes.
	TArray<uint8> Bytes = Closed.Files.FindChecked(World);
	const FTCHARToUTF8 Text(TEXT("000000279000000693"));
	int32 At = 0;
	while (At + Text.Length() < Bytes.Num() && FMemory::Memcmp(Bytes.GetData() + At, Text.Get(), Text.Length())) ++At;
	if (!TestTrue(TEXT("Found a value"), At + Text.Length() < Bytes.Num())) return false;
	Bytes[At + 17] ^= 1;
	for (const TCHAR* How : {TEXT("upgrade"), TEXT("inspection"), TEXT("restore")})
	{
		Closed.Save(Home.Root);
		SetTime(Home.Path, Time);
		const auto Healthy = Read(How);
		TestTrue(FString::Printf(TEXT("The %s of a healthy world. %s"), How, *Healthy.Message), Healthy.IsSuccess());
		TestTrue(FString::Printf(TEXT("The %s leaves both files alone"), How),
			FDiskImage::Load(Home.Root).Files.OrderIndependentCompareEqual(Closed.Files) && TimeOf(Home.Path) == Time);
		Put(Home.Path, Bytes);
		const auto Damaged = Read(How);
		TestTrue(FString::Printf(TEXT("The %s notices a changed value. %s"), How, *Damaged.Message), Damaged.Status == EESQLStatus::Damaged);
		TestEqual(FString::Printf(TEXT("The %s keeps the checksum"), How), Exists(Home.Root / Proof), Closed.Files.Contains(Proof));
	}
	return true;
}

#endif
