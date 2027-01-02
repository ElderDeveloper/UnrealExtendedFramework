// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSharedWorldSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "GameFramework/SaveGame.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::SharedWorldTest
{
	static FESQLWorldPlan MakePlan(int32 Releases)
	{
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("farm");
		auto& First = Plan.Releases.AddDefaulted_GetRef();
		First.Version = 1;
		First.Schema = TEXT("CREATE TABLE crop(id INTEGER PRIMARY KEY, grown INTEGER NOT NULL) STRICT;");
		First.WorldSeed = TEXT("INSERT INTO crop(id,grown) VALUES(1,0) ON CONFLICT(id) DO NOTHING;");
		if (Releases < 2) return Plan;
		auto Second = First;
		Second.Version = 2;
		Second.MigrationName = TEXT("0002_color.sql");
		Second.Schema = TEXT("CREATE TABLE crop(id INTEGER PRIMARY KEY, grown INTEGER NOT NULL, color TEXT NOT NULL DEFAULT 'green') STRICT;");
		Plan.Releases.Add(MoveTemp(Second));
		return Plan;
	}

	/** One PC with a folder of its own. All of them share the same storage and the same clock. */
	struct FPC
	{
		const FString Directory;
		const TSharedRef<FESQLStorageHosting> Hosting;
		FESQLSharedOptions Options;
		TUniquePtr<FESQLSharedWorld> World;
		FESQLSharedOpened Opened;
		FESQLSharedReply Reply;
		int32 Openings = 0, Replies = 0;
		TArray<EESQLSharedEvent> Events;

		FPC(const FString& Root, const TCHAR* Name, const TSharedRef<double>& Clock, int32 Releases = 1, bool bPaired = false)
			: Directory(Root / Name), Hosting(MakeShared<FESQLStorageHosting>(MakeShared<FESQLFolderStorage>(Root / TEXT("cloud")), 3, [Clock]{ return *Clock; }))
		{
			Options.Directory = Directory;
			Options.Plan = MakePlan(Releases);
			Options.Profile.Resident.Add({TEXT("crop"), {}, false});
			Options.HostId = Options.HostName = Name;
			Options.Join = FString(TEXT("lobby_")) + Name;
			Options.SaveSeconds = 0;
			Options.Clock = [Clock]{ return *Clock; };
			if (bPaired) Options.Game = []{ return GetMutableDefault<USaveGame>(); };
			Start();
		}
		~FPC() { Crash(); }

		void Start()
		{
			World = MakeUnique<FESQLSharedWorld>(Hosting, Options);
			World->OnEvent().AddLambda([this](EESQLSharedEvent Event, const FESQLResult&) { Events.Add(Event); });
		}
		/** Nothing gets stored any more, as when the game dies. */
		void Crash()
		{
			const auto Session = World ? World->GetSession() : nullptr;
			World.Reset();
			if (Session) Session->Close();
		}
		bool Wait(TFunctionRef<bool()> Done) const
		{
			const double End = FPlatformTime::Seconds() + 30;
			while (!Done())
			{
				if (FPlatformTime::Seconds() > End) return false;
				if (const auto Session = World->GetSession(); Session && Session->IsOpen()) Session->Update();
				World->Tick();
				FPlatformProcess::SleepNoStats(0.001f);
			}
			return true;
		}
		bool Open(const FESQLSharedOpen& Request = {})
		{
			const int32 Before = Openings;
			World->Open(Request, [this](FESQLSharedOpened Answer) { ++Openings; Opened = MoveTemp(Answer); });
			return Wait([&]{ return Openings > Before; }) && Opened.Result.IsSuccess();
		}
		bool Create() { FESQLSharedOpen New; New.bCreateIfMissing = true; return Open(New); }
		bool Save() { const int32 Before = Replies; World->Save(Keep()); return Wait([&]{ return Replies > Before; }) && Reply.Result.IsSuccess(); }
		bool Leave() { const int32 Before = Replies; World->Leave(Keep()); return Wait([&]{ return Replies > Before; }) && Reply.Result.IsSuccess(); }
		FESQLSharedWorld::FDone Keep() { return [this](FESQLSharedReply Answer) { ++Replies; Reply = MoveTemp(Answer); }; }
		int64 Grown() const
		{
			FESQLKey Key;
			Key.Parts.Add(FESQLValue::Integer(1));
			const auto Session = World->GetSession();
			const auto* Row = Session ? Session->FindRow(TEXT("crop"), Key) : nullptr;
			return Row ? (*Row)[1].IntegerValue : -1;
		}
		bool Grow(int32 Count)
		{
			int32 Done = 0;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				FESQLCommand Command;
				Command.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE crop SET grown=grown+1 WHERE id=1");
				World->GetSession()->Write(MoveTemp(Command), [&Done](FESQLResult Result) { Done += Result.IsSuccess(); });
			}
			return Wait([&]{ return Done == Count; });
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSharedWorldTest, "UnrealExtendedSQL.Persistence.SharedWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSharedWorldTest::RunTest(const FString&)
{
	using namespace ESQL::SharedWorldTest;
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Shared-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	const auto Clock = MakeShared<double>(1000);
	FESQLSharedOpen Now;
	Now.TakeOver = EESQLSharedTakeOver::Now;
	{
		FPC Ada(Root, TEXT("ada"), Clock), Bo(Root, TEXT("bo"), Clock);
		// Hand the world over and back.
		TestTrue(TEXT("Nothing stored yet"), !Bo.Open() && Bo.Opened.Result.Status == EESQLStatus::NotFound);
		const bool bCreated = Ada.Create();
		if (!TestTrue(TEXT("Create. ") + Ada.Opened.Result.Message, bCreated && Ada.Opened.bCreated && Ada.Grow(3))) return false;
		TestTrue(TEXT("Until the first copy a friend can only join"), !Bo.Open(Now) && Bo.Opened.Result.Status == EESQLStatus::InUse &&
			Bo.Opened.State.Join.Equals(TEXT("lobby_ada")));
		const FString World = Ada.World->GetSession()->GetWorldId();
		const int64 Epoch = Ada.World->GetSession()->GetWorldEpoch();
		TestTrue(TEXT("Leave"), Ada.Leave() && !Ada.World->GetSession() && Ada.World->GetPhase() == EESQLSharedPhase::Idle);
		const bool bFollowed = Bo.Open();
		if (!TestTrue(TEXT("The friend goes on. ") + Bo.Opened.Result.Message, bFollowed && Bo.Grown() == 3)) return false;
		TestTrue(TEXT("Same world and same requests"), Bo.World->GetSession()->GetWorldId().Equals(World) && Bo.World->GetSession()->GetWorldEpoch() == Epoch);
		TestTrue(TEXT("One host at a time"), !Ada.Open() && Ada.Opened.Result.Status == EESQLStatus::InUse && Ada.World->IsHostedByOther());
		TestTrue(TEXT("A save without a change stores nothing"), Bo.Save() && Bo.World->GetState().Newest()->Sequence == 1);

		// A crash costs the host nothing if nobody else has hosted since.
		TestTrue(TEXT("Store and go on"), Bo.Grow(2) && Bo.Save() && Bo.Grow(2));
		Bo.Crash();
		Bo.Start();
		TestTrue(TEXT("Go on with the own file"), Bo.Open() && Bo.Opened.bResumed && Bo.Grown() == 7 && Bo.World->GetSession()->GetWorldEpoch() == Epoch);

		// Otherwise its progress is kept aside.
		TestTrue(TEXT("Take over"), Ada.Open(Now) && Ada.Grown() == 5 && Ada.World->GetSession()->GetWorldEpoch() == Epoch + 1);
		TestTrue(TEXT("The replaced host cannot store"), !Bo.Save() && Bo.Reply.bLost && Bo.World->GetPhase() == EESQLSharedPhase::Lost &&
			Bo.Events.Last() == EESQLSharedEvent::Lost);
		Bo.Crash();
		Bo.Start();
		TestTrue(TEXT("The new host leaves"), Ada.Grow(1) && Ada.Leave());
		if (!TestTrue(TEXT("The old one follows"), Bo.Open() && Bo.Grown() == 6 && Bo.Opened.Leftovers.Num() == 1)) return false;
		const FString Leftover = Bo.Opened.Leftovers[0];
		TestTrue(TEXT("Leave again"), Bo.Leave());
		FESQLSharedOpen Rescue;
		Rescue.SourcePath = Leftover;
		TestTrue(TEXT("Or go on with what was left"), Bo.Open(Rescue) && Bo.Grown() == 7 && Bo.World->GetSession()->GetWorldId().Equals(World) &&
			Bo.World->GetSession()->GetWorldEpoch() == Epoch + 2);
		const FGuid Older = Bo.World->GetState().Newest()->Id;
		TestTrue(TEXT("Store it"), Bo.Leave() && Bo.World->GetState().Newest()->Id != Older);
		Rescue = {};
		Rescue.Copy = Older;
		TestTrue(TEXT("Go back to an older copy"), Ada.Open(Rescue) && Ada.Grown() == 6 && Ada.World->GetSession()->GetWorldEpoch() == Epoch + 3 && Ada.Leave());

		// A silent host gets replaced after its lease.
		TestTrue(TEXT("Host and vanish"), Ada.Open() && Ada.Grow(1) && Ada.Save());
		Ada.Crash();
		FESQLSharedOpen Patient;
		Patient.TakeOver = EESQLSharedTakeOver::WhenSilent;
		const int32 Before = Bo.Openings;
		Bo.World->Open(Patient, [&Bo](FESQLSharedOpened Answer) { ++Bo.Openings; Bo.Opened = MoveTemp(Answer); });
		TestTrue(TEXT("Wait"), Bo.Wait([&]{ return Bo.Events.Last() == EESQLSharedEvent::Waiting; }) && Bo.Openings == Before);
		TestTrue(TEXT("Take over after the lease"), Bo.Wait([&]{ *Clock += 1; return Bo.Openings > Before; }) && Bo.Opened.Result.IsSuccess() && Bo.Grown() == 7);
		TestTrue(TEXT("Leave at last"), Bo.Leave());
	}
	{
		// Two versions of the game.
		FPC Ada(Root, TEXT("new"), Clock, 2), Bo(Root, TEXT("old"), Clock);
		TestTrue(TEXT("Update the world on the way in"), Ada.Open() && Ada.Opened.bUpdated && Ada.Opened.Upgrade.Version == 2 && Ada.Grown() == 7 && Ada.Leave());
		TestTrue(TEXT("An old game leaves it alone"), !Bo.Open() && Bo.Opened.Result.Status == EESQLStatus::TooNew && !Bo.Opened.State.IsHosted());
		// A worker deletes the files right after the world has been left.
		TestTrue(TEXT("Nothing stays on a PC that has left"), Ada.Wait([&Ada]
		{
			TArray<FString> Files;
			IFileManager::Get().FindFilesRecursive(Files, *Ada.Directory, TEXT("*"), true, false);
			return Files.IsEmpty();
		}));
	}
	{
		// A world that is always stored together with a game object.
		const FString Pairs = Root / TEXT("pairs");
		FPC Ada(Pairs, TEXT("ada"), Clock, 1, true), Bo(Pairs, TEXT("bo"), Clock, 1, true), Plain(Pairs, TEXT("plain"), Clock);
		TestTrue(TEXT("Store both"), Ada.Create() && Ada.Opened.PairedData.IsEmpty() && Ada.Grow(2) && Ada.Leave());
		TestTrue(TEXT("Load both"), Bo.Open() && Bo.Grown() == 2 && !Bo.Opened.PairedData.IsEmpty() && Bo.Leave());
		TestTrue(TEXT("Never open one without the other"), !Plain.Open() && Plain.Opened.Result.Status == EESQLStatus::InvalidProfile && Bo.Open() && Bo.Leave());
	}
	{
		EFTest::FScopedGameInstance Game;
		auto* Shared = Game.GetSubsystem<UESQLSharedWorldSubsystem>();
		if (!TestNotNull(TEXT("Shared world subsystem"), Shared)) return false;
		FESQLSharedWorldSetup Setup;
		Setup.ProfileId = TEXT("no_such_profile");
		Setup.SharedId = TEXT("our farm");
		TestTrue(TEXT("Need a signed-in player"), Shared->Open(Setup).Status == EESQLStatus::InvalidArgument);
		Setup.PlayerId = TEXT("ada");
		TestTrue(TEXT("Need storage"), Shared->Open(Setup).Status == EESQLStatus::Unsupported && !Shared->LookAtSharedWorld(Setup.SharedId));
		Shared->UseSharedWorldFolder(Root / TEXT("nodes"));
		TestTrue(TEXT("Need a staged profile"), Shared->Open(Setup).Status == EESQLStatus::InvalidProfile);
		int32 Seen = 0;
		Shared->OnSharedWorldSeenNative.AddLambda([&](const FString& Id, const FESQLSharedReply& Reply)
		{
			Seen += Id.Equals(Setup.SharedId) && Reply.Result.IsSuccess() && !Reply.State.IsHosted();
		});
		TestTrue(TEXT("Look at a world that nobody has stored"), Shared->LookAtSharedWorld(Setup.SharedId) && Seen == 1);
		FESQLSharedWorldInfo Info;
		TestFalse(TEXT("Nothing is open"), Shared->GetSharedWorld(Setup.ProfileId, Info) || Shared->SaveSharedWorld(Setup.ProfileId) ||
			Shared->LeaveSharedWorld(Setup.ProfileId));
	}
	return !HasAnyErrors();
}

#endif
