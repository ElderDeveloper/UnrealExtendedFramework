// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressLink.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS && ESQL_PROBE

#include "ESQLGuestWork.h"
#include "ESQLWorld.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/AutomationCommon.h"

// Real components on both ends of an in-process wire. A hostile guest sends raw remote calls, as a modified client can.
namespace ESQL::StressTransfers
{
	static int32 Option(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	struct FStart { int64 Request; FString Key; int64 Revision; int32 UploadSize; FGuid Stamp; };
	struct FPull { int64 Request; int32 Offset; };
	struct FPart { int64 Request; int32 Offset; TArray<uint8> Bytes; };

	struct FLink
	{
		FString Player;
		TSharedRef<FESQLStressWire> Wire = MakeShared<FESQLStressWire>();
		TWeakObjectPtr<UESQLStressAttachment> Host, Guest;
		TArray<FESQLAttachmentResult> Results;
		TArray<FESQLGuestCheckpointResult> Saves;
		TArray<TWeakObjectPtr<APlayerController>> Controllers;
		FString Identity, Folder;
		bool bInline = false;
		int64 Raw = 0;

		template<class T> void Send(const TCHAR* Function, T Params)
		{
			Guest->ProcessEvent(Guest->FindFunctionChecked(Function), &Params);
		}
		int64 RawStart(const FString& Key, int64 Revision = 0, int32 Size = 0)
		{
			Send(TEXT("ServerStartAttachment"), FStart{++Raw, Key, Revision, Size, FGuid()});
			return Raw;
		}
	};

	struct FRig
	{
		FAutomationTestBase& Test;
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressTransfers-") + FGuid::NewGuid().ToString());
		FTestWorldWrapper World;
		FESQLWorldPlan Plan;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Server;
		TArray<TUniquePtr<FLink>> Links;
		FESQLGuestCheckpointOptions Checkpoints;
		TFunction<bool(const FString& Player, const FString& Key, bool bUpload)> Allow;
		bool bReady = false;

		explicit FRig(FAutomationTestBase& InTest, TArray<FString> Players = {TEXT("ada"), TEXT("bo"), TEXT("cy"), TEXT("di")}) : Test(InTest)
		{
			Plan.ProfileId = Profile.Id = TEXT("stress_transfers");
			Plan.Players = MoveTemp(Players);
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL,note TEXT,secret TEXT NOT NULL DEFAULT 'none') STRICT;")
				TEXT("CREATE TABLE pulse(id INTEGER PRIMARY KEY,beat INTEGER NOT NULL) STRICT;") + FESQLAttachmentStore::Schema();
			Release.WorldSeed = TEXT("INSERT INTO pulse VALUES(1,0) ON CONFLICT(id) DO NOTHING;");
			Release.PlayerSeed = TEXT("INSERT INTO pilot VALUES(:player,1,'start','PRIVATE_'||:player) ON CONFLICT(id) DO NOTHING;");
			Profile.Path = Root / TEXT("world.db");
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			// A project may allow long commands. The tests use one as a slow disk.
			Profile.Limits.MaxCommandSteps = MAX_int32;
			Profile.Limits.MaxGroupSize = 1;
			Profile.Limits.MaxQueueDepth = 512;
			Profile.Resident = {{TEXT("sql_attachment_index")}, {TEXT("pilot")}, {TEXT("pulse")}};
			Checkpoints.Plan = Plan;
			Checkpoints.Tables.Add({TEXT("pilot"), TEXT("id"), {TEXT("level"), TEXT("note")}});
			FESQLUpgradeReport Meta;
			bReady = IFileManager::Get().MakeDirectory(*Root, true) &&
				Test.TestTrue(TEXT("World"), FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta).IsSuccess()) &&
				Test.TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Server).IsSuccess()) &&
				Test.TestTrue(TEXT("Actors"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld());
		}

		~FRig()
		{
			// The hooks refer to the test's own variables, which are gone by now.
			Allow = {};
			for (auto& Link : Links)
			{
				Link->Wire->Inspect = {};
				Leave(*Link);
			}
			if (Server) Server->Close();
			ESQL::Guest::Drain();
			IFileManager::Get().DeleteDirectory(*Root, false, true);
		}

		FLink& Join(const FString& Player, int32 Delay = 1, const TCHAR* Folder = nullptr, bool bInline = false)
		{
			auto& Link = *Links.Add_GetRef(MakeUnique<FLink>());
			Link.Player = Link.Identity = Player;
			Link.Folder = Root / (Folder ? FString(Folder) : Player);
			Link.bInline = bInline;
			Link.Wire->Delay = Delay;
			Connect(Link);
			return Link;
		}

		void Leave(FLink& Link)
		{
			Link.Wire->Calls.Reset();
			// An answer at the end of play may leave again.
			const auto Old = MoveTemp(Link.Controllers);
			for (const auto& Controller : Old) if (Controller.IsValid()) Controller->Destroy(true);
		}

		/** New controllers and components, as after a login or a map change. */
		void Connect(FLink& Link)
		{
			const FString Player = Link.Player;
			for (const bool bHost : {true, false})
			{
				if (Link.bInline && !bHost) { Link.Guest = Link.Host; break; }
				auto* Controller = World.GetTestWorld()->SpawnActor<APlayerController>();
				Link.Controllers.Add(Controller);
				auto* End = NewObject<UESQLStressAttachment>(Controller);
				End->bHost = bHost;
				End->bInline = Link.bInline;
				End->Wire = Link.Wire;
				Controller->AddInstanceComponent(End);
				End->RegisterComponent();
				(bHost ? Link.Host : Link.Guest) = End;
			}
			Link.Host->Other = Link.Guest;
			Link.Guest->Other = Link.Host;
			Link.Host->SetAttachmentSession(Server.ToSharedRef());
			Link.Host->NativePolicy = [this, Player](APlayerController*, const FString& Key, bool bUpload, int64, int32)
			{
				return Allow && Allow(Player, Key, bUpload);
			};
			Link.Host->NativeGuestPolicy = [&Link](APlayerController*) { return Link.Identity; };
			Link.Guest->OnAttachmentFinishedNative.AddLambda([&Link](const FESQLAttachmentResult& Result) { Link.Results.Add(Result); });
			Link.Guest->OnGuestCheckpointFinishedNative.AddLambda([&Link](const FESQLGuestCheckpointResult& Result) { Link.Saves.Add(Result); });
			Configure(Link);
		}

		void Configure(FLink& Link, bool bGuestOnly = false)
		{
			auto Options = Checkpoints;
			Options.LocalPlayerId = Link.Player;
			Options.Directory = Link.Folder;
			FString Error;
			if (!bGuestOnly) Test.TestTrue(TEXT("Configure the host"), Link.Host->ConfigureGuestCheckpoints(Options, Error));
			if (!Link.bInline) Test.TestTrue(TEXT("Configure the guest"), Link.Guest->ConfigureGuestCheckpoints(Options, Error));
		}

		/** Finish everything the writer holds. */
		void Drain()
		{
			while (Server->NumPending()) { Server->Update(); FPlatformProcess::SleepNoStats(0); }
		}

		void Tick()
		{
			for (auto& Link : Links) Link->Wire->Step();
			World.TickTestWorld(1.f / 30.f);
			Server->Update();
			FPlatformProcess::SleepNoStats(0.0005f);
		}

		bool Until(TFunctionRef<bool()> Done, double Seconds = 15)
		{
			const double End = FPlatformTime::Seconds() + Seconds;
			while (!Done() && FPlatformTime::Seconds() < End) Tick();
			return Done();
		}

		/** Keep the writer busy with long commands until Release, as a slow disk does. */
		TArray<int64> Slow;
		void Stall()
		{
			for (int32 I = 0; I < 256; ++I)
			{
				FESQLCommand Command;
				auto& Step = Command.Statements.AddDefaulted_GetRef();
				Step.Sql = TEXT("UPDATE pulse SET beat=beat+(WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<400000) SELECT count(*) FROM n)");
				Step.ExpectedChanges = 1;
				Slow.Add(Server->Write(MoveTemp(Command), {}));
			}
		}
		/** True if the writer was busy all the time. */
		bool Release()
		{
			int32 Cancelled = 0;
			for (const int64 Ticket : Slow) Cancelled += Server->Cancel(Ticket);
			Slow.Reset();
			return Cancelled > 0;
		}
	};

	static TArray<uint8> Bytes(int32 Count, uint8 Salt)
	{
		TArray<uint8> Data;
		Data.SetNumUninitialized(Count);
		for (int32 I = 0; I < Count; ++I) Data[I] = uint8(I * 31 + I / 251 + Salt);
		return Data;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCheckpointFloodTest, "UnrealExtendedSQL.Stress.Transfers.CheckpointFlood",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCheckpointFloodTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// Each checkpoint copies the whole world on the writer. A modified guest starts one a second and cancels it at once.
	// While the writer is slow, those copies must not pile up in front of the host's own work.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Mallory = Rig.Join(TEXT("di"));
	for (int32 I = 0; I < 5; ++I) Rig.Tick();
	Rig.Stall();
	int32 Starts = 0;
	for (double Next = FPlatformTime::Seconds(); Starts < 4;)
	{
		if (FPlatformTime::Seconds() >= Next)
		{
			const int64 Request = Mallory.RawStart({});
			Mallory.Send(TEXT("ServerRequestDownloadPart"), FPull{Request, INDEX_NONE});
			Next += 1.05;
			++Starts;
			for (int32 I = 0; I < 3; ++I) Rig.Tick();
		}
		Rig.Tick();
	}
	// A new write takes the next ticket. Every ticket between the slow writes and it belongs to the attack.
	const int64 Last = Rig.Slow.Last();
	FESQLStatement Probe;
	Probe.Sql = TEXT("SELECT 1");
	const int64 Copies = Rig.Server->Read(Probe, {}) - Last - 1;
	TestTrue(TEXT("The writer stayed busy during the attack"), Rig.Release());
	TestTrue(FString::Printf(TEXT("%d started and cancelled checkpoints put %lld world copies into the writer's queue"), Starts, Copies), Copies <= 1);
	TestTrue(TEXT("Queue drains"), Rig.Until([&]{ return !Rig.Server->NumPending(); }));
	// The guest is not locked out for good.
	const double Wait = FPlatformTime::Seconds() + 1.1;
	Rig.Until([&]{ return FPlatformTime::Seconds() >= Wait; });
	int32 Parts = 0;
	Mallory.Wire->Inspect = [&](UFunction& Function, void*) { Parts += Function.GetName() == TEXT("ClientDownloadPart"); return true; };
	Mallory.RawStart({});
	TestTrue(TEXT("A later checkpoint works"), Rig.Until([&]{ return Parts > 0; }));
	Mallory.Wire->Inspect = {};
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressUploadTimeoutTest, "UnrealExtendedSQL.Stress.Transfers.TimedOutUpload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressUploadTimeoutTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// The host answers TimedOut while the write still waits behind a slow one. The answer must be true.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	Rig.Allow = [](const FString&, const FString&, bool){ return true; };
	auto& Ada = Rig.Join(TEXT("ada"));
	Ada.Host->IdleTimeoutSeconds = 1;
	Ada.Guest->IdleTimeoutSeconds = 60;
	for (int32 I = 0; I < 5; ++I) Rig.Tick();
	Rig.Stall();
	const int64 Request = Ada.Guest->UploadAttachment(TEXT("portrait"), 0, Bytes(9000, 1));
	TestTrue(TEXT("One answer"), Request && Rig.Until([&]{ return Ada.Results.Num() > 0; }) && Ada.Results[0].Request == Request);
	if (Ada.Results.IsEmpty()) return false;
	const auto Answer = Ada.Results[0].Status;
	TestTrue(TEXT("Answered while the writer was still busy"), Rig.Release());
	TestTrue(TEXT("Queue drains"), Rig.Until([&]{ return !Rig.Server->NumPending(); }));
	const auto* Row = Rig.Server->FindRow(TEXT("sql_attachment_index"), FESQLKey({FESQLValue::Text(TEXT("portrait"))}));
	TestTrue(FString::Printf(TEXT("The guest was told %d and the upload is %s"), int32(Answer), Row ? TEXT("stored") : TEXT("not stored")),
		(Answer == EESQLAttachmentStatus::Completed) == (Row != nullptr));
	TestEqual(TEXT("Still one answer"), Ada.Results.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRetentionTest, "UnrealExtendedSQL.Stress.Transfers.CheckpointRetention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressRetentionTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// Two verified generations are promised. A damaged file must not push out a good one.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Bo = Rig.Join(TEXT("bo"));
	TArray<FString> Paths;
	for (int32 Save = 0; Save < 3; ++Save)
	{
		const double Wait = FPlatformTime::Seconds() + 1.05;
		Rig.Until([&]{ return FPlatformTime::Seconds() >= Wait; });
		Bo.Saves.Reset();
		if (!TestTrue(TEXT("Request"), Bo.Guest->RequestGuestCheckpoint() != 0) || !Rig.Until([&]{ return Bo.Saves.Num() > 0; }) ||
			!TestTrue(FString::Printf(TEXT("Save %d returned %d. %s"), Save, int32(Bo.Saves[0].Status), *Bo.Saves[0].Error),
				Bo.Saves[0].Status == EESQLAttachmentStatus::Completed)) return false;
		Paths.Add(Bo.Saves[0].Path);
		if (Save == 1) TestTrue(TEXT("Damage the second file"), FFileHelper::SaveStringToFile(TEXT("damaged"), *Paths[1]));
	}
	ESQL::Guest::Drain();
	TestEqual(TEXT("The newest file is good"), Bo.Guest->LatestGuestCheckpoint(), Paths[2]);
	TestTrue(TEXT("Damage the third file"), FFileHelper::SaveStringToFile(TEXT("damaged"), *Paths[2]));
	TestEqual(TEXT("The older verified file is still there"), Bo.Guest->LatestGuestCheckpoint(), Paths[0]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCheckpointScannerTest, "UnrealExtendedSQL.Stress.Transfers.CheckpointScanner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCheckpointScannerTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// A scanner opens the finished file just before it gets its name. Held for a moment, the save still has to arrive. Held
	// for longer it fails, but the game goes on meanwhile and the last good file stays the newest.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Bo = Rig.Join(TEXT("bo"));
	FString Good;
	for (const bool bLong : {false, true})
	{
		const double Wait = FPlatformTime::Seconds() + 1.05;
		Rig.Until([&]{ return FPlatformTime::Seconds() >= Wait; });
		Bo.Saves.Reset();
		if (!TestTrue(TEXT("Request"), Bo.Guest->RequestGuestCheckpoint() != 0)) return false;
		TUniquePtr<IFileHandle> Held;
		int32 Ticks = 0;
		const bool bAnswered = Rig.Until([&]
		{
			// Let the worker finish the file and take it before the next tick can rename it.
			ESQL::Guest::Drain();
			TArray<FString> Files;
			if (!Ticks) IFileManager::Get().FindFiles(Files, *(Bo.Folder / TEXT("*.partial")), true, false);
			if (Files.Num()) Held.Reset(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*(Bo.Folder / Files[0])));
			if (Held && ++Ticks == 5 && !bLong) Held.Reset();
			return Bo.Saves.Num() > 0;
		});
		if (!TestTrue(TEXT("One answer, and the scanner was in time"), bAnswered && Ticks > 0)) return false;
		const auto& Save = Bo.Saves[0];
		if (!bLong)
		{
			TestTrue(TEXT("A file that is held for a moment is saved. ") + Save.Error, Save.Status == EESQLAttachmentStatus::Completed);
			Good = Save.Path;
			continue;
		}
		TestTrue(TEXT("A file that stays held is reported"), Save.Status == EESQLAttachmentStatus::Invalid);
		TestTrue(FString::Printf(TEXT("The game goes on while the file is held, for %d ticks"), Ticks), Ticks > 20);
		TestEqual(TEXT("The last good file is still the newest"), Bo.Guest->LatestGuestCheckpoint(), Good);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressAttachmentModelTest, "UnrealExtendedSQL.Stress.Transfers.AttachmentModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressAttachmentModelTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// Four guests share a few keys with changing rights and lose their connection at random. A fifth one only sends
	// broken calls. The expected contents are kept apart from the plugin.
	const int32 Seed = Option(TEXT("ESQLSeed="), 17);
	const int32 Requests = 160 * FMath::Max(1, Option(TEXT("ESQLScale="), 1));
	FRandomStream Random(Seed);
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	const TArray<FString> Players = {TEXT("ada"), TEXT("bo"), TEXT("cy"), TEXT("di")};
	const TArray<FString> Keys = {TEXT("k1"), TEXT("K1"), TEXT("portrait/2"), TEXT("..\\con"), FString::ChrN(128, 'x')};
	struct FAsk
	{
		int64 Id = 0;
		FString Key;
		bool bUpload = false, bRace = false;
		int64 Revision = 0, Known = 0;
		int32 Right = 0;
		TArray<uint8> Bytes;
		double Next = 0;
	};
	TArray<FAsk> Asks;
	Asks.SetNum(Players.Num());
	TMap<FString, TArray<TArray<uint8>>> Stored;
	TMap<FString, int32> Rights; // 0 none, 1 read, 2 write
	int32 Step = 0, Counts[8] = {}, Finished = 0, Reconnects = 0, Cached = 0, Leaks = 0;
	bool bFailed = false;
	const auto Fail = [&](const FString& Why)
	{
		if (!bFailed) AddError(FString::Printf(TEXT("Seed %d, step %d. %s"), Seed, Step, *Why));
		bFailed = true;
	};
	const auto Right = [&](const FString& Player, const FString& Key) { return Rights.FindRef(Player + TEXT("|") + Key + FString::FromInt(FCrc::StrCrc32(*Key))); };
	const auto Grant = [&](const FString& Player, const FString& Key, int32 Value) { Rights.Add(Player + TEXT("|") + Key + FString::FromInt(FCrc::StrCrc32(*Key)), Value); };
	const auto Slot = [&](const FString& Key) -> TArray<TArray<uint8>>& { return Stored.FindOrAdd(Key + FString::FromInt(FCrc::StrCrc32(*Key))); };
	Rig.Allow = [&](const FString& Player, const FString& Key, bool bUpload) { return Right(Player, Key) >= (bUpload ? 2 : 1); };
	for (const auto& Player : Players)
	{
		for (const auto& Key : Keys) Grant(Player, Key, Random.RandRange(1, 2));
		Rig.Join(Player, Random.RandRange(0, 3));
	}
	auto& Mallory = Rig.Join(TEXT("mallory"));
	Mallory.Wire->Inspect = [&](UFunction& Function, void*)
	{
		// No right, so no part of any value and no request for a part may ever leave the host.
		if (Function.GetName() == TEXT("ClientDownloadPart") || Function.GetName() == TEXT("ClientRequestUploadPart")) ++Leaks;
		return true;
	};
	for (int32 I = 0; I < 5; ++I) Rig.Tick();
	const auto Others = [&](const FString& Key, int32 Me)
	{
		for (int32 I = 0; I < Asks.Num(); ++I)
			if (I != Me && Asks[I].Id && Asks[I].bUpload && Asks[I].Key.Equals(Key, ESearchCase::CaseSensitive)) return true;
		return false;
	};
	// A component admits eight starts a second, so the run takes as long as its requests need.
	double Progress = FPlatformTime::Seconds();
	while (!bFailed)
	{
		++Step;
		const double Now = FPlatformTime::Seconds();
		const bool bEnding = Finished >= Requests;
		bool bOpen = false;
		for (int32 I = 0; I < Players.Num() && !bFailed; ++I)
		{
			auto& Link = *Rig.Links[I];
			auto& Ask = Asks[I];
			auto& Versions = Slot(Ask.Key);
			if (Ask.Id && Ask.bUpload) for (auto& Other : Asks) if (&Other != &Ask && Other.Id && Other.Key.Equals(Ask.Key, ESearchCase::CaseSensitive)) Other.bRace = true;
			if (Link.Results.Num())
			{
				const auto Result = Link.Results[0];
				const FString Where = FString::Printf(TEXT("%s, %s %s revision %lld returned %d with revision %lld. "), *Link.Player,
					Ask.bUpload ? TEXT("upload") : TEXT("download"), *Ask.Key.Left(12), Ask.Revision, int32(Result.Status), Result.Revision);
				if (Link.Results.Num() != 1 || Result.Request != Ask.Id || Result.bUpload != Ask.bUpload || !Result.Key.Equals(Ask.Key, ESearchCase::CaseSensitive))
				{ Fail(Where + TEXT("Not the one answer to the request")); break; }
				++Counts[FMath::Min(7, int32(Result.Status))];
				++Finished;
				Progress = Now;
				Cached += Result.bFromCache;
				switch (Result.Status)
				{
				case EESQLAttachmentStatus::Completed:
					if (Ask.bUpload)
					{
						if (Result.Revision != Ask.Revision + 1 || Ask.Right < 2 || Versions.Num() != Ask.Revision) Fail(Where + FString::Printf(TEXT("The store holds %d revisions"), Versions.Num()));
						Versions.Add(Ask.Bytes);
					}
					else
					{
						// Another guest's upload can be stored before its answer arrives.
						bool bKnown = Versions.IsValidIndex(int32(Result.Revision - 1)) && Versions[int32(Result.Revision - 1)] == Result.Bytes;
						for (const auto& Other : Asks)
							bKnown |= Other.Id && Other.bUpload && Other.Revision + 1 == Result.Revision && Other.Bytes == Result.Bytes && Other.Key.Equals(Ask.Key, ESearchCase::CaseSensitive);
						if (!bKnown || Result.Revision < Ask.Known || Ask.Right < 1) Fail(Where + FString::Printf(TEXT("Wrong bytes, %d of %d revisions known"), Result.Bytes.Num(), Versions.Num()));
					}
					break;
				case EESQLAttachmentStatus::Conflict:
					if (!Ask.bUpload || (Versions.Num() == Ask.Revision && !Ask.bRace)) Fail(Where + TEXT("Nothing conflicts"));
					break;
				case EESQLAttachmentStatus::Unavailable:
					if (Ask.bUpload || (!Ask.bRace && Versions.Num() && (!Ask.Revision || Ask.Revision == Versions.Num()))) Fail(Where + TEXT("The value is there"));
					break;
				case EESQLAttachmentStatus::Denied:
					if (Ask.Right >= (Ask.bUpload ? 2 : 1)) Fail(Where + TEXT("It was allowed"));
					break;
				default: Fail(Where + TEXT("Unexpected status"));
				}
				Link.Results.Reset();
				Ask.Id = 0;
			}
			bOpen |= Ask.Id != 0;
			if (bEnding || bFailed) continue;
			if (Random.FRand() < 0.0015f)
			{
				// Lose the connection in any phase. A complete upload may or may not be stored, but never in part.
				const FAsk Lost = Ask;
				Rig.Leave(Link);
				if (Lost.Id && (Link.Results.Num() != 1 || Link.Results[0].Status != EESQLAttachmentStatus::Disconnected)) { Fail(TEXT("No answer at disconnect")); break; }
				Link.Results.Reset();
				Ask = {};
				Rig.Drain();
				if (Lost.Id && Lost.bUpload)
				{
					FESQLStatement Query = FESQLAttachmentStore::Fetch(Lost.Key, 0, FESQLAttachmentStore::MaxBytes);
					FESQLResult Row;
					Rig.Server->Read(Query, [&](FESQLResult Result) { Row = MoveTemp(Result); });
					Rig.Drain();
					auto& Now2 = Slot(Lost.Key);
					if (Row.Rows.Num() && Row.Rows[0][0].IntegerValue == Lost.Revision + 1 && Now2.Num() == Lost.Revision && Row.Rows[0][3].BlobValue == Lost.Bytes) Now2.Add(Lost.Bytes);
				}
				Rig.Connect(Link);
				++Reconnects;
				continue;
			}
			if (Ask.Id || Now < Ask.Next) continue;
			Ask = {};
			Ask.Next = Now + 0.15 + Random.FRand() * 0.05;
			Ask.Key = Keys[Random.RandHelper(Keys.Num())];
			// Rights change between requests, never during one.
			bool bShared = false;
			for (const auto& Other : Asks) bShared |= Other.Id && Other.Key.Equals(Ask.Key, ESearchCase::CaseSensitive);
			if (Random.FRand() < 0.2f) Grant(Link.Player, Ask.Key, Random.RandRange(0, 2));
			auto& Current = Slot(Ask.Key);
			Ask.Right = Right(Link.Player, Ask.Key);
			Ask.Known = Current.Num();
			Ask.bRace = Others(Ask.Key, I);
			Ask.bUpload = Random.FRand() < 0.45f;
			if (Ask.bUpload)
			{
				static constexpr int32 Sizes[] = {1, 100, 8191, 8192, 8193, 16384, 24577, 70001};
				Ask.Revision = Random.FRand() < 0.8f ? Current.Num() : Random.RandRange(0, Current.Num() + 1);
				Ask.Bytes = Bytes(Sizes[Random.RandHelper(UE_ARRAY_COUNT(Sizes))], uint8(Random.RandHelper(256)));
				// The answer can arrive before the call returns when there is no delay.
				Ask.Id = Link.Guest->UploadAttachment(Ask.Key, Ask.Revision, Ask.Bytes);
			}
			else
			{
				Ask.Revision = Random.FRand() < 0.6f ? 0 : Random.RandRange(0, Current.Num() + 1);
				if (Random.FRand() < 0.1f) Link.Guest->ClearAttachmentCache();
				Ask.Id = Link.Guest->DownloadAttachment(Ask.Key, Ask.Revision);
			}
			if (!Ask.Id) Fail(Link.Player + TEXT(" could not start a request"));
			bOpen = true;
		}
		if (bEnding && !bOpen) break;
		if (Now >= Progress + 30) Fail(TEXT("A request never ended"));
		if (Mallory.Guest.IsValid())
		{
			const auto Number = [&]() -> int64
			{
				static constexpr int64 Values[] = {0, 1, -1, 2, 8192, MAX_int32, MIN_int32, MAX_int64, MIN_int64, MAX_int64 - 1};
				return Random.FRand() < 0.5f ? Mallory.Raw : Values[Random.RandHelper(UE_ARRAY_COUNT(Values))];
			};
			switch (Random.RandHelper(5))
			{
			case 0: Mallory.RawStart(Keys[Random.RandHelper(Keys.Num())], Random.FRand() < 0.5f ? 0 : Number(), int32(Number())); break;
			case 1: Mallory.Send(TEXT("ServerRequestDownloadPart"), FPull{Number(), int32(Number())}); break;
			case 2: Mallory.Send(TEXT("ServerUploadPart"), FPart{Number(), int32(Number()), Bytes(Random.RandHelper(3) * 8192, 1)}); break;
			case 3: Mallory.Send(TEXT("ServerStartAttachment"), FStart{Number(), Random.FRand() < 0.5f ? FString::ChrN(129, 'x') : FString(TEXT("k1")), Number(), int32(Number()), FGuid::NewGuid()}); break;
			default: break;
			}
		}
		Rig.Tick();
	}
	TestEqual(TEXT("Parts sent to a guest without rights"), Leaks, 0);
	Rig.Drain();
	// The files hold what the answers promised.
	int32 Revisions = 0;
	for (const auto& Key : Keys)
	{
		FESQLResult Row;
		Rig.Server->Read(FESQLAttachmentStore::Fetch(Key, 0, FESQLAttachmentStore::MaxBytes), [&](FESQLResult Result) { Row = MoveTemp(Result); });
		Rig.Drain();
		const auto& Versions = Slot(Key);
		Revisions += Versions.Num();
		if (!bFailed && (Versions.Num() ? Row.Rows.Num() != 1 || Row.Rows[0][0].IntegerValue != Versions.Num() || Row.Rows[0][3].BlobValue != Versions.Last() : Row.Rows.Num() != 0))
			Fail(FString::Printf(TEXT("%s differs from the expected %d revisions"), *Key.Left(12), Versions.Num()));
	}
	AddInfo(FString::Printf(TEXT("Seed %d: %d revisions, completed %d (%d cached), denied %d, unavailable %d, conflict %d, busy %d, %d lost connections"),
		Seed, Revisions, Counts[0], Cached, Counts[1], Counts[2], Counts[3], Counts[4], Reconnects));
	return !bFailed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCheckpointModelTest, "UnrealExtendedSQL.Stress.Transfers.CheckpointModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCheckpointModelTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// Guests save while the host keeps changing their rows. Calls are damaged, permissions change and connections drop.
	// Every finished file must be one complete past state of that player, with the approved columns only.
	const int32 Seed = Option(TEXT("ESQLSeed="), 23);
	const int32 Target = 14 * FMath::Max(1, Option(TEXT("ESQLScale="), 1));
	FRandomStream Random(Seed);
	// Two IDs that differ in case only, one that is a path to a device and one of the greatest length share a folder.
	const TArray<FString> Players = {TEXT("a"), TEXT("A"), TEXT("..\\con. "), FString::ChrN(255, 'x') + TEXT("'")};
	FRig Rig(*this, Players);
	if (!Rig.bReady) return false;
	struct FSaver
	{
		int64 Id = 0;
		int32 From = 0;
		FString Fault, Last;
		double Next = 0;
		TArray<FString> Notes;
	};
	TArray<FSaver> Savers;
	Savers.SetNum(Players.Num());
	int32 Step = 0, Saved = 0, Faults = 0, Busy = 0;
	bool bFailed = false;
	const auto Fail = [&](const FString& Why)
	{
		if (!bFailed) AddError(FString::Printf(TEXT("Seed %d, step %d. %s"), Seed, Step, *Why));
		bFailed = true;
	};
	for (int32 I = 0; I < Players.Num(); ++I)
	{
		auto& Link = Rig.Join(Players[I], Random.RandRange(0, 3), TEXT("shared"));
		Savers[I].Notes = {TEXT(""), TEXT("start")};
		Link.Wire->Inspect = [&, I](UFunction& Function, void* Params)
		{
			if (Savers[I].Fault == TEXT("damage") && Function.GetName() == TEXT("ClientDownloadPart"))
			{
				auto* Data = CastFieldChecked<FArrayProperty>(Function.FindPropertyByName(TEXT("Bytes")))->ContainerPtrToValuePtr<TArray<uint8>>(Params);
				if (Data->Num()) (*Data)[Random.RandHelper(Data->Num())] ^= uint8(1 << Random.RandHelper(8));
			}
			return true;
		};
	}
	const auto CheckFile = [&](const FString& Path, const FString& Player, const FSaver& Saver)
	{
		TArray<uint8> Raw;
		if (!FFileHelper::LoadFileToArray(Raw, *Path)) return Fail(TEXT("Missing file ") + Path);
		FESQLProfile Reader;
		Reader.Id = TEXT("reader");
		Reader.Role = EESQLRole::Inspector;
		Reader.Storage = EESQLStorage::Image;
		Reader.OpenMode = EESQLOpenMode::ReadOnly;
		Reader.Path = Path;
		TSharedPtr<FESQLSession> View;
		if (!FESQLSession::Open(Reader, View).IsSuccess()) return Fail(TEXT("Cannot open ") + Path);
		FESQLResult Rows, Layout;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT * FROM pilot");
		View->Read(Query, [&](FESQLResult Result) { Rows = MoveTemp(Result); });
		Query.Sql = TEXT("SELECT name FROM sqlite_schema ORDER BY name");
		View->Read(Query, [&](FESQLResult Result) { Layout = MoveTemp(Result); });
		View->Close();
		if (Layout.Rows.Num() != 2 || Rows.Columns != TArray<FString>{TEXT("id"), TEXT("level"), TEXT("note")} || Rows.Rows.Num() != 1 ||
			!Rows.Rows[0][0].TextValue.Equals(Player, ESearchCase::CaseSensitive)) return Fail(TEXT("Unexpected rows or columns in ") + Path);
		const int64 Level = Rows.Rows[0][1].IntegerValue;
		if (Level < Saver.From || Level >= Saver.Notes.Num() || Rows.Rows[0][2].TextValue != Saver.Notes[int32(Level)])
			return Fail(FString::Printf(TEXT("%s saved level %lld '%s', expected %d to %d"), *Player.Left(8), Level, *Rows.Rows[0][2].TextValue.Left(20), Saver.From, Saver.Notes.Num() - 1));
		for (const auto& Word : {FString(TEXT("PRIVATE_")), FString(TEXT("secret"))})
		{
			const FTCHARToUTF8 Text(*Word);
			for (int32 At = 0; At + Text.Length() <= Raw.Num(); ++At)
				if (!FMemory::Memcmp(Raw.GetData() + At, Text.Get(), Text.Length())) return Fail(TEXT("Private data in ") + Path);
		}
	};
	// A component admits one checkpoint a second, so the run takes as long as its saves need.
	double Progress = FPlatformTime::Seconds();
	while (!bFailed)
	{
		++Step;
		const double Now = FPlatformTime::Seconds();
		const bool bEnding = Saved >= Target;
		bool bOpen = false;
		for (int32 I = 0; I < Players.Num() && !bFailed; ++I)
		{
			auto& Link = *Rig.Links[I];
			auto& Saver = Savers[I];
			if (Link.Saves.Num())
			{
				const auto Result = Link.Saves[0];
				const FString Where = FString::Printf(TEXT("%s, fault '%s', returned %d. %s "), *Link.Player.Left(8), *Saver.Fault, int32(Result.Status), *Result.Error);
				if (Link.Saves.Num() != 1 || Result.Request != Saver.Id) { Fail(Where + TEXT("Not the one answer to the request")); break; }
				const bool bGood = Result.Status == EESQLAttachmentStatus::Completed;
				const bool bBusy = Result.Status == EESQLAttachmentStatus::Busy;
				const bool bEnded = Saver.Fault == TEXT("stop") || Saver.Fault == TEXT("leave");
				const auto Expected = Saver.Fault.IsEmpty() ? EESQLAttachmentStatus::Completed :
					Saver.Fault == TEXT("deny") ? EESQLAttachmentStatus::Denied : EESQLAttachmentStatus::Invalid;
				// The host admits one start a second and looks at nothing else before that. A slow frame can bring two closer.
				if (bEnded ? bGood : !bBusy && Result.Status != Expected) Fail(Where);
				Busy += bBusy;
				Progress = Now;
				if (bGood) { CheckFile(Result.Path, Link.Player, Saver); Saver.Last = Result.Path; ++Saved; }
				else ++Faults;
				if (!bFailed && Link.Guest->LatestGuestCheckpoint() != Saver.Last) Fail(Where + TEXT("The last good file is not the newest"));
				Link.Saves.Reset();
				Link.Identity = Link.Player;
				Saver.Id = 0;
				Saver.Fault.Reset();
			}
			bOpen |= Saver.Id != 0;
			if (bEnding) continue;
			if (Saver.Id && Saver.Fault.IsEmpty() && Random.FRand() < 0.002f)
			{
				Saver.Fault = Random.FRand() < 0.5f ? TEXT("stop") : TEXT("leave");
				if (Saver.Fault == TEXT("stop")) { Link.Guest->StopGuestCheckpoints(); Rig.Configure(Link, true); }
				else { Rig.Leave(Link); Rig.Connect(Link); }
			}
			// A stop or a lost connection above has already ended the first one.
			if (Saver.Id && !Link.Saves.Num() && Random.FRand() < 0.01f && Link.Guest->RequestGuestCheckpoint()) Fail(TEXT("A second checkpoint started before the first ended"));
			if (Saver.Id || Now < Saver.Next) continue;
			Saver.Next = Now + 1.02;
			const float Dice = Random.FRand();
			Saver.Fault = Dice < 0.12f ? TEXT("damage") : Dice < 0.2f ? TEXT("deny") : Dice < 0.28f ? TEXT("swap") : TEXT("");
			if (Saver.Fault == TEXT("deny")) Link.Identity.Reset();
			if (Saver.Fault == TEXT("swap")) Link.Identity = Players[(I + 1) % Players.Num()];
			// The host may have committed changes that its session has not published yet.
			Saver.From = Saver.Notes.Num() - 1;
			Saver.Id = Link.Guest->RequestGuestCheckpoint();
			if (!Saver.Id) Fail(Link.Player + TEXT(" could not start a checkpoint"));
			bOpen = true;
		}
		if (bEnding && !bOpen) break;
		if (Now >= Progress + 40) Fail(TEXT("A checkpoint never ended"));
		if (!bEnding && Step % 5 == 0)
		{
			const int32 I = Random.RandHelper(Players.Num());
			auto& Notes = Savers[I].Notes;
			Notes.Add(FString::Printf(TEXT("%d_%d_%s"), I, Notes.Num(), *FString::ChrN(Random.RandHelper(3000), 'a' + Random.RandHelper(26))));
			FESQLCommand Command;
			auto& Change = Command.Statements.AddDefaulted_GetRef();
			Change.Sql = TEXT("UPDATE pilot SET level=:level,note=:note WHERE id=:id");
			Change.ExpectedChanges = 1;
			Change.Parameters.Add(TEXT("level"), FESQLValue::Integer(Notes.Num() - 1));
			Change.Parameters.Add(TEXT("note"), FESQLValue::Text(Notes.Last()));
			Change.Parameters.Add(TEXT("id"), FESQLValue::Text(Players[I]));
			Rig.Server->Write(MoveTemp(Command), [&](FESQLResult Result) { if (!Result.IsSuccess()) Fail(FString::Printf(TEXT("Host write returned %d"), int32(Result.Status))); });
			Rig.Drain();
		}
		Rig.Tick();
	}
	ESQL::Guest::Drain();
	TArray<FString> Files, Scratch;
	IFileManager::Get().FindFiles(Files, *(Rig.Links[0]->Folder / TEXT("*")), true, false);
	const int32 Whole = Files.FilterByPredicate([](const FString& File) { return File.EndsWith(TEXT(".db")); }).Num();
	if (!bFailed && (Whole > 2 * Players.Num() || Whole != Files.Num())) Fail(FString::Printf(TEXT("%d finished files of %d for %d players"), Whole, Files.Num(), Players.Num()));
	IFileManager::Get().FindFiles(Scratch, *(FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/GuestScratch/*")), true, false);
	if (!bFailed && Scratch.Num()) Fail(FString::Printf(TEXT("%d private copies of the world are left"), Scratch.Num()));
	AddInfo(FString::Printf(TEXT("Seed %d: %d saved, %d not, %d of them busy"), Seed, Saved, Faults, Busy));
	return !bFailed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCheckpointLeftoversTest, "UnrealExtendedSQL.Stress.Transfers.CheckpointLeftovers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCheckpointLeftoversTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// A killed host leaves a copy of its whole world, a killed guest an unfinished profile. Later saves remove them.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Cy = Rig.Join(TEXT("cy"));
	const FString Scratch = FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/GuestScratch");
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const TArray<FString> Old = {Scratch / Id + TEXT(".db"), Scratch / Id + TEXT(".db.portable"),
		Cy.Folder / Id + TEXT(".partial"), Cy.Folder / Id + TEXT(".partial-journal")};
	const FString Fresh = Cy.Folder / FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".partial");
	for (const auto& File : Old)
	{
		if (!TestTrue(TEXT("Leave ") + File, FFileHelper::SaveStringToFile(TEXT("unfinished"), *File))) return false;
		IFileManager::Get().SetTimeStamp(*File, FDateTime::UtcNow() - FTimespan::FromHours(3));
	}
	FFileHelper::SaveStringToFile(TEXT("another process works on this"), *Fresh);
	if (!TestTrue(TEXT("Request"), Cy.Guest->RequestGuestCheckpoint() != 0) || !Rig.Until([&]{ return Cy.Saves.Num() > 0; }) ||
		!TestTrue(TEXT("Saved"), Cy.Saves[0].Status == EESQLAttachmentStatus::Completed)) return false;
	ESQL::Guest::Drain();
	for (const auto& File : Old)
	{
		TestFalse(FPaths::GetCleanFilename(File) + TEXT(" is removed"), IFileManager::Get().FileExists(*File));
		IFileManager::Get().Delete(*File);
	}
	TestTrue(TEXT("A fresh file stays"), IFileManager::Get().FileExists(*Fresh));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressTransferCallbackTest, "UnrealExtendedSQL.Stress.Transfers.Callbacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressTransferCallbackTest::RunTest(const FString&)
{
	using namespace ESQL::StressTransfers;
	// The project may end the player from any callback, on either side of a wire and as a hosting player, whose calls
	// run inside each other. Run with -stompmalloc to find freed memory in use.
	for (const bool bInline : {false, true})
	{
		FRig Rig(*this);
		if (!Rig.bReady) return false;
		auto& Ada = Rig.Join(TEXT("ada"), 1, nullptr, bInline);
		const TCHAR* Mode = bInline ? TEXT("Inline") : TEXT("Remote");
		int32 Policy = 0, LeaveAt = 0, Finished = 0;
		Rig.Allow = [&](const FString&, const FString&, bool) { if (++Policy == LeaveAt) Rig.Leave(Ada); return true; };
		const auto Settle = [&](int32 Ticks) { for (int32 I = 0; I < Ticks; ++I) Rig.Tick(); Rig.Drain(); };
		// Wait for the first answer, then give a second one the time to show up.
		const auto Answered = [&] { Rig.Until([&]{ return Ada.Results.Num() > 0; }); Settle(10); return Ada.Results.Num() == 1; };
		const auto Again = [&]
		{
			Rig.Leave(Ada);
			Ada.Results.Reset();
			Ada.Saves.Reset();
			Policy = LeaveAt = 0;
			Rig.Connect(Ada);
			Settle(3);
		};
		// In the policy, at the start, before the write and before each part.
		for (int32 At = 1; At <= 2; ++At)
		{
			LeaveAt = At;
			Ada.Guest->UploadAttachment(TEXT("a"), 0, Bytes(100, 1));
			TestTrue(FString::Printf(TEXT("%s upload, ended by policy call %d, has one answer"), Mode, At), Answered());
			Again();
		}
		Ada.Guest->UploadAttachment(TEXT("a"), 0, Bytes(3 * 8192, 1));
		TestTrue(TEXT("Stored"), Answered() && Ada.Results[0].Status == EESQLAttachmentStatus::Completed);
		Again();
		for (int32 At = 1; At <= 4; ++At)
		{
			LeaveAt = At;
			Ada.Guest->DownloadAttachment(TEXT("a"));
			TestTrue(FString::Printf(TEXT("%s download, ended by policy call %d, has one answer"), Mode, At), Answered());
			Again();
		}
		// In the answer.
		Ada.Guest->OnAttachmentFinishedNative.AddLambda([&](const FESQLAttachmentResult&) { ++Finished; Rig.Leave(Ada); });
		Ada.Guest->DownloadAttachment(TEXT("a"));
		TestTrue(FString::Printf(TEXT("%s, leave in the answer"), Mode), Answered() && Finished == 1);
		Again();
		int32 Chain = 5;
		Ada.Guest->OnAttachmentFinishedNative.AddLambda([&](const FESQLAttachmentResult&) { if (--Chain > 0) Ada.Guest->DownloadAttachment(TEXT("a")); });
		Ada.Guest->DownloadAttachment(TEXT("a"));
		Rig.Until([&]{ return Ada.Results.Num() >= 5; });
		Settle(10);
		TestEqual(FString::Printf(TEXT("%s, five requests, each from the answer to the last one"), Mode), Ada.Results.Num(), 5);
		Again();
		// A guest checkpoint, ended by the identity check at each of its steps.
		for (int32 At = 1; At <= 4; ++At)
		{
			int32 Checks = 0;
			Ada.Host->NativeGuestPolicy = [&Ada, &Rig, &Checks, At](APlayerController*) { const FString Id = Ada.Player; if (++Checks == At) Rig.Leave(Ada); return Id; };
			Ada.Guest->RequestGuestCheckpoint();
			Rig.Until([&]{ return Ada.Saves.Num() > 0; });
			Settle(5);
			TestEqual(FString::Printf(TEXT("%s checkpoint, ended by identity check %d, answers"), Mode, At), Ada.Saves.Num(), 1);
			Again();
		}
		// The world closes under a queued upload.
		Ada.Guest->UploadAttachment(TEXT("b"), 0, Bytes(10, 2));
		Settle(1);
		Rig.Server->Close();
		Settle(5);
		TestEqual(FString::Printf(TEXT("%s, answers when the world closes"), Mode), Ada.Results.Num(), 1);
	}
	return true;
}

#endif
