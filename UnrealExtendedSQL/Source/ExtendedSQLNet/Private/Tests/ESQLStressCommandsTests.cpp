// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressLink.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS && ESQL_PROBE

#include "ESQLWorld.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Tests/AutomationCommon.h"

#include <limits>

// Real host and guest channels in one process. Every worker finishes within its tick, so a run depends only on
// the seed. A tick is a 30 Hz frame. The wire delay is in ticks each way.
namespace ESQL::StressCommands
{
	constexpr double Frame = 1. / 30.;

	static int32 Option(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	struct FPlayer
	{
		FString Id;
		TSharedRef<FESQLPeer> Peer = MakeShared<FESQLPeer>();
		TSharedRef<FESQLGuest> Guest = MakeShared<FESQLGuest>();
		TSharedRef<FESQLStressWire> Wire = MakeShared<FESQLStressWire>();
		TWeakObjectPtr<APlayerController> Controller;
		TWeakObjectPtr<AESQLStressChannel> Host, Client;
		uint64 Handle = 0;
		int64 Published = -1;
		bool bStopped = false;

		const TArray<FESQLValue>* Row(const TCHAR* Table, FESQLValue Key) const
		{
			const auto View = Guest->Replica.Session();
			return View ? View->FindRow(Table, FESQLKey({MoveTemp(Key)})) : nullptr;
		}
		int64 Credits() const
		{
			const auto* Wallet = Row(TEXT("wallet"), FESQLValue::Text(Id));
			return Wallet && (*Wallet)[1].Type == EESQLType::Integer ? (*Wallet)[1].IntegerValue : -1;
		}
		bool Current() const { return Client.IsValid() && Client->Ready() && !Guest->Receiver.Stale(); }
	};

	struct FRig
	{
		FAutomationTestBase& Test;
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressCommands-") + FGuid::NewGuid().ToString());
		FTestWorldWrapper World;
		FESQLWorldPlan Plan;
		FESQLProfile Profile;
		FESQLUpgradeReport Meta;
		FESQLJoin Identity;
		TSharedPtr<FESQLSession> Server;
		TSharedPtr<FESQLAuthority> Gate;
		TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
		TArray<TUniquePtr<FPlayer>> Players;
		TMap<uint64, FString> Logins;
		uint64 NextHandle = 0;
		double Clock = 100;
		int64 Ticks = 0;
		bool bReady = false, bPumpBeforePublish = false;
		FDelegateHandle Flush;

		explicit FRig(FAutomationTestBase& InTest, const FString& Places = {}) : Test(InTest)
		{
			const FString Schema =
				TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL CHECK(credits>=0)) STRICT;")
				TEXT("CREATE TABLE crate(id INTEGER PRIMARY KEY,owner TEXT) STRICT;")
				TEXT("CREATE TABLE pulse(id INTEGER PRIMARY KEY,beat INTEGER NOT NULL) STRICT;")
				TEXT("CREATE TABLE place(id INTEGER PRIMARY KEY,label TEXT NOT NULL) STRICT;");
			const auto Rule = [](const TCHAR* Table, const TCHAR* Columns, const TCHAR* Owner, const TCHAR* Seen)
			{
				return FString::Printf(TEXT(R"({"table":"%s","version":1,"key":["id"],"columns":[%s],)")
					TEXT(R"("audience":{"kind":"everyone",%s"group_columns":{}},"column_audiences":{%s},)")
					TEXT(R"("json_columns":[],"fields":[],"branch_limits":[]})"), Table, Columns, Owner, Seen);
			};
			const auto Compiled = Policy->Compile(Schema, {
				Rule(TEXT("wallet"), TEXT(R"("id","credits")"), TEXT(R"("owner_column":"id",)"), TEXT(R"("credits":"owner")")),
				Rule(TEXT("crate"), TEXT(R"("id","owner")"), TEXT(""), TEXT(R"("owner":"everyone")")),
				Rule(TEXT("pulse"), TEXT(R"("id","beat")"), TEXT(""), TEXT(R"("beat":"everyone")")),
				Rule(TEXT("place"), TEXT(R"("id","label")"), TEXT(""), TEXT(R"("label":"everyone")"))});
			Plan.ProfileId = Profile.Id = TEXT("stress_commands");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = Schema;
			Release.WorldSeed = TEXT("INSERT INTO wallet VALUES('ada',1000),('bo',1000),('cy',1000),('di',1000) ON CONFLICT(id) DO NOTHING;")
				TEXT("INSERT INTO crate(id) WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<64) SELECT i FROM n WHERE true ON CONFLICT(id) DO NOTHING;")
				TEXT("INSERT INTO pulse VALUES(1,0) ON CONFLICT(id) DO NOTHING;") + Places;
			Profile.Path = Root / TEXT("world.db");
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			for (const TCHAR* Table : {TEXT("wallet"), TEXT("crate"), TEXT("pulse"), TEXT("place")}) Profile.Resident.Add({Table});
			bReady = Test.TestTrue(TEXT("Policy"), Compiled.IsSuccess()) && IFileManager::Get().MakeDirectory(*Root, true) &&
				Test.TestTrue(TEXT("World"), FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta).IsSuccess()) && Open() &&
				Test.TestTrue(TEXT("Actors"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld());
			// The guest's channel looks at its worker once more before the flush.
			Flush = FWorldDelegates::OnWorldPostActorTick.AddLambda([this](UWorld* Ticked, ELevelTick, float)
			{
				if (Ticked == World.GetTestWorld()) WaitForGuests();
			});
		}

		~FRig()
		{
			FWorldDelegates::OnWorldPostActorTick.Remove(Flush);
			// The hook may use locals of the test.
			for (auto& Player : Players) { Player->Wire->Inspect = nullptr; Leave(*Player); }
			if (Server) Server->Close();
			IFileManager::Get().DeleteDirectory(*Root, false, true);
		}

		bool Open()
		{
			if (!Test.TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Server).IsSuccess())) return false;
			Gate = MakeShared<FESQLAuthority>(Server.ToSharedRef(), Meta.Epoch, [this](uint64 Handle, FString& Id, bool& bSpectator)
			{
				bSpectator = false;
				const auto* Login = Logins.Find(Handle);
				if (Login) Id = *Login;
				return Login != nullptr;
			}, [this]{ return Clock; });
			const auto Step = [](FESQLCommand& Out, const TCHAR* Sql, const FString& Id, int64 Value)
			{
				auto& Change = Out.Statements.AddDefaulted_GetRef();
				Change.Sql = Sql;
				Change.ExpectedChanges = 1;
				Change.Parameters.Add(TEXT("id"), FESQLValue::Text(Id));
				Change.Parameters.Add(TEXT("value"), FESQLValue::Integer(Value));
				return true;
			};
			const bool bRegistered = Gate->Register(TEXT("buy"), 1, {EESQLType::Integer},
				[Step](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Out)
				{
					return Args[0].IntegerValue > 0 && Step(Out,
						TEXT("UPDATE wallet SET credits=credits-:value WHERE id=:id AND credits>=:value"), Id, Args[0].IntegerValue);
				}, 20, TEXT("insufficient_credits")) &&
				Gate->Register(TEXT("take"), 1, {EESQLType::Integer},
				[Step](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Out)
				{
					return Step(Out, TEXT("UPDATE crate SET owner=:id WHERE id=:value AND owner IS NULL"), Id, Args[0].IntegerValue);
				}, 20, TEXT("taken")) &&
				// No balance check here, so the table's own rule refuses it.
				Gate->Register(TEXT("gift"), 1, {EESQLType::Integer},
				[Step](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Out)
				{
					return Args[0].IntegerValue > 0 && Step(Out,
						TEXT("UPDATE wallet SET credits=credits-:value WHERE id=:id"), Id, Args[0].IntegerValue);
				}, 20, TEXT("insufficient_credits")) &&
				Gate->Register(TEXT("wish"), 1, {EESQLType::Integer},
				[Step](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Out)
				{
					return Args[0].IntegerValue > 0 && Step(Out,
						TEXT("UPDATE wallet SET credits=credits-:value WHERE id=:id AND credits>=:value"), Id, Args[0].IntegerValue);
				}, 2, TEXT("insufficient_credits"));
			Identity = {Policy->Fingerprint, Gate->Fingerprint(), TEXT("stress"), TEXT("none")};
			return Test.TestTrue(TEXT("Register"), bRegistered);
		}

		/** The host goes back to a save. A restored world starts a new request epoch. */
		bool Restore(const FString& Save)
		{
			for (auto& Player : Players) Leave(*Player);
			Gate.Reset();
			Server->Close();
			Server.Reset();
			Profile.Path = Root / FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".db");
			return Test.TestTrue(TEXT("Restore"), FESQLWorld::Prepare(Plan, Save, Profile.Path, Meta, true).IsSuccess()) && Open();
		}

		FPlayer& Add(const TCHAR* Id)
		{
			auto& Player = *Players.Add_GetRef(MakeUnique<FPlayer>());
			Player.Id = Id;
			return Player;
		}

		/** A fresh pair of actors, as after a login or a map change. The peer and the guest state survive. */
		bool Join(FPlayer& Player, uint64* Evicted = nullptr)
		{
			auto* Map = World.GetTestWorld();
			FActorSpawnParameters Spawn;
			Spawn.Owner = Map->SpawnActor<APlayerController>();
			auto* Host = Map->SpawnActor<AESQLStressChannel>(Spawn);
			auto* Client = Map->SpawnActor<AESQLStressChannel>(Spawn);
			if (!Host || !Client) return false;
			Player.Wire->Calls.Reset();
			Host->Wire = Client->Wire = Player.Wire;
			Host->Other = Client;
			Client->Other = Host;
			Host->bHost = true;
			Client->SetRole(ROLE_AutonomousProxy);
			Player.Controller = CastChecked<APlayerController>(Spawn.Owner);
			Player.Host = Host;
			Player.Client = Client;
			Player.Published = -1;
			Player.bStopped = false;
			Player.Handle = ++NextHandle;
			Logins.Add(Player.Handle, Player.Id);
			uint64 Retired = 0;
			const bool bBound = Host->BindHost(Gate.ToSharedRef(), Player.Handle, Player.Peer, Identity, Server->GetWorldId(), Meta.Epoch, Retired) &&
				Client->BindGuest(Player.Guest, Identity, Policy);
			if (Evicted) *Evicted = Retired;
			return bBound;
		}

		void Leave(FPlayer& Player)
		{
			Player.Wire->Calls.Reset();
			if (auto* Client = Player.Client.Get()) Client->Destroy(true);
			if (auto* Host = Player.Host.Get()) Host->Destroy(true);
			if (auto* Controller = Player.Controller.Get()) Controller->Destroy(true);
		}

		/** Commit trusted host work within this tick. */
		void Commit(const FString& Sql, int64 Changes = 1)
		{
			FESQLCommand Command;
			auto& Step = Command.Statements.AddDefaulted_GetRef();
			Step.Sql = Sql;
			Step.ExpectedChanges = Changes;
			Server->Write(MoveTemp(Command), [this, Sql](FESQLResult Result)
			{
				if (!Result.IsSuccess()) Test.AddError(FString::Printf(TEXT("Tick %lld, host write %s returned %d"), Ticks, *Sql, int32(Result.Status)));
			});
		}

		void Drain()
		{
			const double End = FPlatformTime::Seconds() + 30;
			while (Server->NumPending() && FPlatformTime::Seconds() < End)
			{
				Server->Update();
				if (Server->NumPending()) FPlatformProcess::SleepNoStats(0);
			}
			Server->Update();
		}

		// Every look at a worker waits for it first, so a run depends on its seed and not on the speed of the machine.
		void WaitForGuests()
		{
			for (auto& Player : Players)
				if (const auto View = Player->Guest->Replica.Session()) View->WaitForReplicaProbe(10);
		}
		void PumpHost(FPlayer& Player)
		{
			// One finished job can start the next, first for the receipts and then for the newest cut.
			auto& Sender = Player.Peer->Sender;
			for (int32 I = 0; I < 4 && Player.Host.IsValid() && Player.Host->Ready() && (!I || Sender.Pending()); ++I)
			{
				Sender.WaitForProbe(10);
				Player.Host->Pump();
			}
		}

		/** The order the plugin's README asks for: pump finished work, update the authority, publish, pump. */
		void Tick(TFunctionRef<void()> HostWork)
		{
			++Ticks;
			Clock += Frame;
			for (auto& Player : Players) Player->Wire->Step();
			WaitForGuests();
			World.TickTestWorld(Frame);
			for (auto& Player : Players) PumpHost(*Player);
			HostWork();
			Drain();
			if (bPumpBeforePublish)
				for (auto& Player : Players) PumpHost(*Player);
			TSharedPtr<const FESQLResidentCut> Cut;
			for (auto& Player : Players)
			{
				auto* Host = Player->Host.Get();
				if (!Host || !Host->Ready()) continue;
				if (Player->Published != Server->GetRevision())
				{
					if (!Cut) Cut = Server->PinResidents({TEXT("wallet"), TEXT("crate"), TEXT("pulse"), TEXT("place")});
					if (!Cut || !Host->Publish(Policy, Cut.ToSharedRef(), {})) { Player->bStopped = true; continue; }
					Player->Published = Server->GetRevision();
				}
				PumpHost(*Player);
			}
		}
		void Tick() { Tick([]{}); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressBusyReplyTest, "UnrealExtendedSQL.Stress.Commands.BusyWorldReplies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressBusyReplyTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// Other players keep changing rows this guest can see. Every purchase must still be answered, once, after its
	// own data has arrived, and the guest must stay connected.
	struct FTrial { int32 ChangeEvery, Delay; bool bText; };
	for (const FTrial Trial : {FTrial{1, 1, false}, FTrial{1, 3, false}, FTrial{3, 2, false}, FTrial{5, 4, false}, FTrial{1, 3, true}, FTrial{0, 3, false}})
	{
		FRig Rig(*this, TEXT("INSERT INTO place VALUES(1,'home') ON CONFLICT(id) DO NOTHING;"));
		// In a quiet world a project may also pump between the update and the publication.
		Rig.bPumpBeforePublish = !Trial.ChangeEvery;
		if (!Rig.bReady) return false;
		auto& Ada = Rig.Add(TEXT("ada"));
		Ada.Wire->Delay = Trial.Delay;
		const int32 Purchases = 40;
		const int32 Limit = 8 * Trial.Delay + 10;
		TMap<int64, int64> Sent;
		TArray<int64> Answers;
		int64 Slowest = 0;
		Ada.Guest->OnReply = [&](int64 Number, EESQLStatus Status, const FString&)
		{
			Answers.Add(Number);
			const int64 Took = Rig.Ticks - Sent.FindRef(Number);
			Slowest = FMath::Max(Slowest, Took);
			if (Status != EESQLStatus::Completed) AddError(FString::Printf(TEXT("Purchase %lld returned %d"), Number, int32(Status)));
			if (Ada.Credits() > 1000 - Number)
				AddError(FString::Printf(TEXT("Purchase %lld was answered before its data, credits %lld"), Number, Ada.Credits()));
		};
		if (!TestTrue(TEXT("Join"), Rig.Join(Ada))) return false;
		const auto Work = [&]
		{
			if (!Trial.ChangeEvery || Rig.Ticks % Trial.ChangeEvery) return;
			Rig.Commit(Trial.bText ? FString::Printf(TEXT("UPDATE place SET label='moved %lld'"), Rig.Ticks) : FString(TEXT("UPDATE pulse SET beat=beat+1")));
		};
		for (int32 I = 0; I < 200 && !Ada.Current(); ++I) Rig.Tick();
		if (!TestTrue(TEXT("Joined"), Ada.Current())) return false;
		const FString Where = FString::Printf(TEXT("%s change every %d ticks, delay %d"), Trial.bText ? TEXT("text") : TEXT("number"), Trial.ChangeEvery, Trial.Delay);
		for (int32 Number = 1; Number <= Purchases && Ada.Guest->Error.IsEmpty(); ++Number)
		{
			for (int32 I = 0; I < 200 && !Ada.Current(); ++I) Rig.Tick(Work);
			Sent.Add(Number, Rig.Ticks);
			Ada.Client->Request(Number, TEXT("buy"), 1, {FESQLValue::Integer(1)});
			for (int32 I = 0; I < 8; ++I) Rig.Tick(Work);
		}
		for (int32 I = 0; I < Limit; ++I) Rig.Tick(Work);
		TestEqual(Where + TEXT(", the guest stays connected"), Ada.Guest->Error, FString());
		TestEqual(Where + TEXT(", purchases answered"), Answers.Num(), Purchases);
		for (int32 I = 0; I < Answers.Num(); ++I)
			if (!TestEqual(Where + TEXT(", one answer each, in order"), Answers[I], int64(I + 1))) break;
		TestTrue(FString::Printf(TEXT("%s, slowest answer took %lld ticks, limit %d"), *Where, Slowest, Limit), Slowest <= Limit);
		AddInfo(FString::Printf(TEXT("%s: %d answers, slowest %lld ticks"), *Where, Answers.Num(), Slowest));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressBusyJoinTest, "UnrealExtendedSQL.Stress.Commands.BusyWorldJoin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressBusyJoinTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// A baseline above the 64 KiB window needs several round trips. Labels change meanwhile, because others play.
	FRig Rig(*this, TEXT("INSERT INTO place WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<3000) ")
		TEXT("SELECT i,printf('%048d',i) FROM n WHERE true ON CONFLICT(id) DO NOTHING;"));
	if (!Rig.bReady) return false;
	auto& Bo = Rig.Add(TEXT("bo"));
	Bo.Wire->Delay = 3;
	if (!TestTrue(TEXT("Join"), Rig.Join(Bo))) return false;
	int32 Changes = 0;
	// Twelve changes, one every 10 ticks, then the world is quiet.
	const auto Work = [&]
	{
		if (Rig.Ticks % 10 == 0 && Changes < 12)
			Rig.Commit(FString::Printf(TEXT("UPDATE place SET label='moved %d' WHERE id=%d"), ++Changes, 1 + Changes * 37 % 3000));
	};
	for (int32 I = 0; I < 600 && !Bo.Current() && Bo.Guest->Error.IsEmpty(); ++I) Rig.Tick(Work);
	AddInfo(FString::Printf(TEXT("%d changes, stream %lld, %lld bytes, tick %lld"), Changes, Bo.Peer->Sender.Stream(),
		Bo.Host.IsValid() ? Bo.Host->BytesSent : 0, Rig.Ticks));
	TestEqual(TEXT("A late guest is not refused because others play"), Bo.Guest->Error, FString());
	TestTrue(TEXT("The late guest holds a current view"), Bo.Current());
	return true;
}

namespace ESQL::StressCommands
{
	// A guest that follows the plugin's documents. Numbers are consecutive, an open request keeps its number and inputs
	// until it is answered, and a busy answer means to send the same again later.
	struct FBuyer
	{
		struct FOrder
		{
			int64 Number = 0;
			FString Name;
			int64 Value = 0;
			bool bResend = false;
			// Decided by the balance after every earlier request of this player.
			bool bJudged = false, bPaid = false;
		};
		FPlayer& Player;
		TArray<FOrder> Open;
		TMap<int64, FOrder> Closed;
		TMap<int64, EESQLStatus> Results;
		int64 Next = 1;
		int64 Credits = 1000;
		int64 WaitUntil = 0;
		// The tick of each recent call and whether it was a wish.
		TArray<TPair<int64, bool>> Sends;
		int32 Sent = 0, Answered = 0;

		explicit FBuyer(FPlayer& InPlayer) : Player(InPlayer) {}

		/** Stay below 20 starts a second. Wishes have a ceiling of two, and the eighth request over a limit within a
		 * second ends the connection, so send some over it but never eight. The host counts arrivals. After a map
		 * change with a shorter delay they can be five ticks closer together than the calls were. */
		bool MaySend(int64 Tick, const FString& Name)
		{
			int32 Wishes = 0;
			Sends.RemoveAll([Tick](const TPair<int64, bool>& Then){ return Tick - Then.Key >= 36; });
			for (const auto& Then : Sends) Wishes += Then.Value;
			return Player.Current() && Sends.Num() < 18 && Tick >= WaitUntil && (Name != TEXT("wish") || Wishes < 7);
		}
		void Judge(FOrder& Order)
		{
			if (Order.bJudged || Order.Name == TEXT("take")) return;
			Order.bJudged = true;
			Order.bPaid = Credits >= Order.Value;
			if (Order.bPaid) Credits -= Order.Value;
		}
		void Send(const FOrder& Order, int64 Tick)
		{
			Sends.Add({Tick, Order.Name == TEXT("wish")});
			++Sent;
			Player.Client->Request(Order.Number, Order.Name, 1, {FESQLValue::Integer(Order.Value)});
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCommandModelTest, "UnrealExtendedSQL.Stress.Commands.Model",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCommandModelTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	const int32 Seed = Option(TEXT("ESQLSeed="), 41);
	const int32 Steps = 1200 * FMath::Max(1, Option(TEXT("ESQLScale="), 1));
	FRandomStream Random(Seed);
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	TArray<TUniquePtr<FBuyer>> Buyers;
	TMap<int64, TArray<FString>> Winners;
	bool bFailed = false;
	const auto Fail = [&](const FString& Why)
	{
		if (!bFailed) AddError(FString::Printf(TEXT("Seed %d, tick %lld. %s"), Seed, Rig.Ticks, *Why));
		bFailed = true;
	};
	int32 Counts[8] = {};
	enum { Orders, Busy, Refusals, Duplicates, Rejoins, Restarts, Evictions, Reopens };
	// What reached the host, for the message when it ends a connection.
	TMap<FString, TArray<TPair<int64, bool>>> Arrivals;
	for (const TCHAR* Id : {TEXT("ada"), TEXT("bo"), TEXT("cy")})
		Buyers.Add(MakeUnique<FBuyer>(Rig.Add(Id)));

	const auto Listen = [&](FBuyer& Buyer)
	{
		Buyer.Player.Guest->OnReply = [&](int64 Number, EESQLStatus Status, const FString& Reason)
		{
			++Buyer.Answered;
			const FString Where = FString::Printf(TEXT("%s %lld returned %d '%s'. "), *Buyer.Player.Id, Number, int32(Status), *Reason);
			if (const auto* Known = Buyer.Results.Find(Number))
			{
				if (Status != EESQLStatus::Busy && Status != *Known) Fail(Where + TEXT("Another answer for a finished request"));
				return;
			}
			const int32 Index = Buyer.Open.IndexOfByPredicate([Number](const FBuyer::FOrder& Order){ return Order.Number == Number; });
			if (Index == INDEX_NONE) return Fail(Where + TEXT("Nobody asked"));
			if (Status == EESQLStatus::Busy)
			{
				Buyer.Open[Index].bResend = true;
				Buyer.WaitUntil = Rig.Ticks + 35;
				++Counts[Busy];
				return;
			}
			if (Status != EESQLStatus::Completed && Status != EESQLStatus::Refused) return Fail(Where + TEXT("Unexpected status"));
			// All commands of a player run in number order. An earlier one can still wait for its own answer.
			for (int32 I = 0; I <= Index; ++I) Buyer.Judge(Buyer.Open[I]);
			const auto Order = Buyer.Open[Index];
			Buyer.Open.RemoveAt(Index);
			Buyer.Results.Add(Number, Status);
			Buyer.Closed.Add(Number, Order);
			const bool bTake = Order.Name == TEXT("take");
			const bool bPaid = Status == EESQLStatus::Completed;
			if (!bPaid)
			{
				++Counts[Refusals];
				if (Reason != (bTake ? TEXT("taken") : TEXT("insufficient_credits"))) return Fail(Where + TEXT("A stored refusal lost its public reason"));
			}
			if (bTake && bPaid) Winners.FindOrAdd(Order.Value).Add(Buyer.Player.Id);
			if (bTake) return;
			if (bPaid != Order.bPaid)
				return Fail(Where + FString::Printf(TEXT("Expected %d. The balance is now %lld and the price was %lld"), int32(Order.bPaid), Buyer.Credits, Order.Value));
			if (Buyer.Player.Credits() > Buyer.Credits)
				Fail(Where + FString::Printf(TEXT("Answered before its data, the guest sees %lld instead of %lld"), Buyer.Player.Credits(), Buyer.Credits));
		};
	};
	const auto Rejoin = [&](FBuyer& Buyer, bool bEvict)
	{
		const auto Host = Buyer.Player.Host;
		const auto Client = Buyer.Player.Client;
		const auto Controller = Buyer.Player.Controller;
		uint64 Evicted = 0;
		const uint64 Before = Buyer.Player.Handle;
		if (!bEvict) Rig.Leave(Buyer.Player);
		// Calls on their way are lost.
		Arrivals.FindOrAdd(Buyer.Player.Id).RemoveAll([Now = Buyer.Player.Wire->Now](const TPair<int64, bool>& Call){ return Call.Key > Now; });
		Buyer.Player.Wire->Delay = Random.RandRange(1, 6);
		if (!Rig.Join(Buyer.Player, &Evicted)) Fail(TEXT("Cannot join again"));
		if (bEvict && Evicted != Before) Fail(TEXT("The first login was not replaced"));
		if (bEvict)
		{
			if (Client.IsValid()) Client->Destroy(true);
			if (Host.IsValid()) Host->Destroy(true);
			if (Controller.IsValid()) Controller->Destroy(true);
		}
		Buyer.Sent = Buyer.Answered = 0;
		for (auto& Order : Buyer.Open) Order.bResend = true;
	};
	const auto Load = [&](const FBuyer& Buyer)
	{
		int32 Most = 0, MostWishes = 0;
		const auto& Calls = Arrivals.FindOrAdd(Buyer.Player.Id);
		for (int32 I = 0; I < Calls.Num(); ++I)
		{
			int32 Within = 0, Wishes = 0;
			for (int32 J = I; J < Calls.Num() && Calls[J].Key - Calls[I].Key < 30; ++J) { ++Within; Wishes += Calls[J].Value; }
			Most = FMath::Max(Most, Within);
			MostWishes = FMath::Max(MostWishes, Wishes);
		}
		return FString::Printf(TEXT(". Up to %d requests and %d wishes reached the host within a second"), Most, MostWishes);
	};
	for (auto& Buyer : Buyers)
	{
		Listen(*Buyer);
		Buyer->Player.Wire->Inspect = [&, Id = Buyer->Player.Id, Wire = &Buyer->Player.Wire.Get()](UFunction& Function, void* Params)
		{
			if (Function.GetName() != TEXT("ServerRequest")) return true;
			const auto* Name = CastFieldChecked<FStrProperty>(Function.FindPropertyByName(TEXT("Name")))->ContainerPtrToValuePtr<FString>(Params);
			auto& Calls = Arrivals.FindOrAdd(Id);
			Calls.Add({Wire->Now + Wire->Delay, *Name == TEXT("wish")});
			Calls.RemoveAll([Wire](const TPair<int64, bool>& Call){ return Wire->Now - Call.Key > 60; });
			return true;
		};
		Buyer->Player.Wire->Delay = Random.RandRange(1, 6);
		if (!TestTrue(TEXT("Join"), Rig.Join(Buyer->Player))) return false;
	}
	int64 BusyUntil = 0;
	const auto Work = [&]
	{
		if (Random.FRand() < 0.01f) BusyUntil = Rig.Ticks + Random.RandRange(20, 150);
		if (Rig.Ticks < BusyUntil) Rig.Commit(TEXT("UPDATE pulse SET beat=beat+1"));
	};
	const auto Play = [&](FBuyer& Buyer, bool bNew)
	{
		if (!Buyer.Player.Guest->Error.IsEmpty()) return Fail(Buyer.Player.Id + TEXT(" was disconnected: ") + Buyer.Player.Guest->Error + Load(Buyer));
		if (!Buyer.Player.Current() || Rig.Ticks < Buyer.WaitUntil) return;
		bool bResent = false;
		for (auto& Order : Buyer.Open)
		{
			if (!Order.bResend) continue;
			if (!Buyer.MaySend(Rig.Ticks, Order.Name)) return;
			Order.bResend = false;
			bResent = true;
			Buyer.Send(Order, Rig.Ticks);
		}
		if (bResent || !bNew) return;
		if (Random.FRand() < 0.15f)
		{
			for (int32 Burst = Random.RandRange(1, 6); Burst > 0 && Buyer.Open.Num() < 12; --Burst)
			{
				FBuyer::FOrder Order;
				const int32 Kind = Random.RandHelper(8);
				Order.Name = Kind < 3 ? TEXT("buy") : Kind < 5 ? TEXT("take") : Kind < 6 ? TEXT("gift") : TEXT("wish");
				if (!Buyer.MaySend(Rig.Ticks, Order.Name)) break;
				Order.Number = Buyer.Next++;
				Order.Value = Kind >= 3 && Kind < 5 ? Random.RandRange(1, 64) : Random.RandRange(1, 60);
				Buyer.Open.Add(Order);
				Buyer.Send(Order, Rig.Ticks);
				++Counts[Orders];
			}
		}
		else if (Random.FRand() < 0.05f && Buyer.Closed.Num())
		{
			// A finished request arrives again, as after a lost answer.
			const auto* Old = Buyer.Closed.Find(Buyer.Next - Buyer.Open.Num() - 1 - Random.RandHelper(FMath::Min(20, Buyer.Closed.Num())));
			if (Old && Buyer.MaySend(Rig.Ticks, Old->Name)) { Buyer.Send(*Old, Rig.Ticks); ++Counts[Duplicates]; }
		}
	};
	const auto Reopen = [&]
	{
		for (auto& Buyer : Buyers) Rig.Leave(Buyer->Player);
		Rig.Gate.Reset();
		if (!Rig.Server->Close().IsSuccess()) Fail(TEXT("Close"));
		Rig.Server.Reset();
		if (!Rig.Open()) return Fail(TEXT("Open"));
		for (auto& Buyer : Buyers)
		{
			// The host keeps its peers with the game instance, so a restarted host has none.
			Buyer->Player.Peer = MakeShared<FESQLPeer>();
			Rejoin(*Buyer, false);
		}
	};
	for (int32 Step = 0; Step < Steps && !bFailed; ++Step)
	{
		for (auto& Buyer : Buyers) Play(*Buyer, true);
		const double Dice = Random.FRand();
		auto& Victim = *Buyers[Random.RandHelper(Buyers.Num())];
		// Two baselines a minute is the documented budget, so a map change resumes and the rest stays rare.
		if (Dice < 0.004) { Rejoin(Victim, false); ++Counts[Rejoins]; }
		else if (Dice < 0.006) { Rejoin(Victim, true); ++Counts[Evictions]; }
		else if (Dice < 0.007 && Rig.Ticks > 100)
		{
			Rig.Leave(Victim.Player);
			Victim.Player.Guest = MakeShared<FESQLGuest>();
			Listen(Victim);
			Rig.Clock += 60;
			Rejoin(Victim, false);
			++Counts[Restarts];
		}
		else if (Dice < 0.008) { Rig.Clock += 60; Reopen(); ++Counts[Reopens]; }
		for (auto& Buyer : Buyers)
			if (Buyer->Open.IsEmpty() && Buyer->Credits < 40 && Random.FRand() < 0.3f)
			{
				// The host pays only while nothing of this player is open, so the order of events stays known.
				Rig.Commit(FString::Printf(TEXT("UPDATE wallet SET credits=credits+300 WHERE id='%s'"), *Buyer->Player.Id));
				Rig.Drain();
				Buyer->Credits += 300;
			}
		Rig.Tick(Work);
	}
	// The world goes quiet and every open request gets its answer.
	for (int32 I = 0; I < 1200 && !bFailed && Buyers.ContainsByPredicate([](const TUniquePtr<FBuyer>& B){ return !B->Open.IsEmpty() || B->Sent != B->Answered; }); ++I)
	{
		for (auto& Buyer : Buyers) Play(*Buyer, false);
		Rig.Tick();
	}
	int32 Finished = 0;
	for (auto& Buyer : Buyers)
	{
		Finished += Buyer->Results.Num();
		if (bFailed) break;
		if (Buyer->Open.Num() || Buyer->Sent != Buyer->Answered)
			Fail(FString::Printf(TEXT("%s has %d open requests, sent %d and got %d answers"), *Buyer->Player.Id, Buyer->Open.Num(), Buyer->Sent, Buyer->Answered));
		const auto* Wallet = Rig.Server->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(Buyer->Player.Id)}));
		if (!Wallet || (*Wallet)[1].IntegerValue != Buyer->Credits || Buyer->Player.Credits() != Buyer->Credits)
			Fail(FString::Printf(TEXT("%s has %lld, expected %lld"), *Buyer->Player.Id, Wallet ? (*Wallet)[1].IntegerValue : -1, Buyer->Credits));
	}
	for (int64 Crate = 1; Crate <= 64 && !bFailed; ++Crate)
	{
		const auto* Row = Rig.Server->FindRow(TEXT("crate"), FESQLKey({FESQLValue::Integer(Crate)}));
		const auto Taken = Winners.FindRef(Crate);
		if (!Row || Taken.Num() > 1 || (Taken.Num() ? (*Row)[1].TextValue != Taken[0] : (*Row)[1].Type != EESQLType::Null))
			Fail(FString::Printf(TEXT("Crate %lld was sold %d times"), Crate, Taken.Num()));
	}
	AddInfo(FString::Printf(TEXT("Seed %d: %d orders, %d finished, %d busy, %d refused, %d repeats, %d map changes, %d restarts, %d second logins, %d reopens"),
		Seed, Counts[Orders], Finished, Counts[Busy], Counts[Refusals], Counts[Duplicates], Counts[Rejoins], Counts[Restarts], Counts[Evictions], Counts[Reopens]));
	return !bFailed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressBusyGapTest, "UnrealExtendedSQL.Stress.Commands.BusyGap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressBusyGapTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// The third wish within a second is busy. The purchases behind it cannot run before it, so nobody has judged them
	// and a refusal would be untrue. A guest that believes one goes on with the next number, which can never run.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Ada = Rig.Add(TEXT("ada"));
	TMap<int64, TPair<EESQLStatus, FString>> Answers;
	Ada.Guest->OnReply = [&](int64 Number, EESQLStatus Status, const FString& Reason) { Answers.Add(Number, {Status, Reason}); };
	if (!TestTrue(TEXT("Join"), Rig.Join(Ada))) return false;
	const auto Wait = [&](int32 Ticks) { for (int32 I = 0; I < Ticks; ++I) Rig.Tick(); };
	const auto Ask = [&](int64 Number)
	{
		Ada.Client->Request(Number, Number <= 3 ? TEXT("wish") : TEXT("buy"), 1, {FESQLValue::Integer(1)});
	};
	const auto Is = [&](int64 Number, EESQLStatus Status) { const auto* Answer = Answers.Find(Number); return Answer && Answer->Key == Status; };
	Wait(20);
	for (int64 Number = 1; Number <= 5; ++Number) Ask(Number);
	Wait(20);
	TestTrue(TEXT("The ceiling lets two wishes through"), Is(1, EESQLStatus::Completed) && Is(2, EESQLStatus::Completed) && Is(3, EESQLStatus::Busy));
	for (const int64 Number : {4, 5})
		TestTrue(FString::Printf(TEXT("Purchase %lld waits for the busy wish and is not refused"), Number), Is(Number, EESQLStatus::Busy));
	Wait(31);
	for (int64 Number = 3; Number <= 5; ++Number) if (Is(Number, EESQLStatus::Busy)) Ask(Number);
	Wait(20);
	Ask(6);
	Wait(20);
	TestTrue(TEXT("The next purchase works"), Is(6, EESQLStatus::Completed));
	TestEqual(TEXT("Credits after six requests"), Ada.Credits(), int64(994));
	// A table's own rule refuses this one and uses up its number. Only the registered reason tells the guest so.
	Ada.Client->Request(7, TEXT("gift"), 1, {FESQLValue::Integer(5000)});
	Wait(20);
	TestTrue(TEXT("The table refuses a gift"), Is(7, EESQLStatus::Refused));
	TestEqual(TEXT("Its public reason"), Answers.FindRef(7).Value, FString(TEXT("insufficient_credits")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostShareTest, "UnrealExtendedSQL.Stress.Commands.HostShare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressHostShareTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// Eight guests use their whole allowance in one frame. The host's own writes share that queue.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	TMap<EESQLStatus, int32> Answers;
	for (uint64 Handle = 101; Handle <= 108; ++Handle)
	{
		FString Player;
		uint64 Evicted = 0;
		Rig.Logins.Add(Handle, FString::Printf(TEXT("p%d"), int32(Handle)));
		if (!TestTrue(TEXT("Login"), Rig.Gate->Connect(Handle, Player, Evicted))) return false;
		for (int64 Number = 1; Number <= 16; ++Number)
			Rig.Gate->Submit(Handle, Rig.Server->GetWorldId(), Rig.Meta.Epoch, Number, TEXT("buy"), 1, {FESQLValue::Integer(1)},
				[&Answers](EESQLStatus Status, FString) { ++Answers.FindOrAdd(Status); });
	}
	EESQLStatus Host = EESQLStatus::Failed;
	FESQLCommand Command;
	auto& Step = Command.Statements.AddDefaulted_GetRef();
	Step.Sql = TEXT("UPDATE pulse SET beat=beat+1");
	Step.ExpectedChanges = 1;
	Rig.Server->Write(MoveTemp(Command), [&Host](FESQLResult Result) { Host = Result.Status; });
	Rig.Drain();
	TestTrue(FString::Printf(TEXT("The host's own write returned %d while guests held the queue"), int32(Host)), Host == EESQLStatus::Completed);
	int32 Total = 0;
	for (const auto& Answer : Answers) Total += Answer.Value;
	TestEqual(TEXT("One answer per guest request"), Total, 8 * 16);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEarlyRequestTest, "UnrealExtendedSQL.Stress.Commands.EarlyRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEarlyRequestTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// After a map change the guest's view is stale for a moment. A purchase made then must still get an answer.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Ada = Rig.Add(TEXT("ada"));
	Ada.Wire->Delay = 2;
	TArray<EESQLStatus> Answers;
	Ada.Guest->OnReply = [&](int64 Number, EESQLStatus Status, const FString&) { Answers.Add(Status); };
	if (!TestTrue(TEXT("Join"), Rig.Join(Ada))) return false;
	for (int32 I = 0; I < 100 && !Ada.Current(); ++I) Rig.Tick();
	Rig.Leave(Ada);
	if (!TestTrue(TEXT("Join the next map"), Rig.Join(Ada))) return false;
	int32 Asked = 0;
	for (int32 I = 0; I < 100 && !Ada.Current(); ++I)
	{
		++Asked;
		Ada.Client->Request(1, TEXT("buy"), 1, {FESQLValue::Integer(35)});
		Rig.Tick();
	}
	for (int32 I = 0; I < 20; ++I) Rig.Tick();
	TestTrue(TEXT("The view was stale for a moment"), Asked > 1 && Ada.Current());
	TestEqual(TEXT("One answer per request"), Answers.Num(), Asked);
	for (const auto Status : Answers) TestTrue(TEXT("Told to try again"), Status == EESQLStatus::Busy);
	TestEqual(TEXT("Nothing was bought"), Ada.Credits(), int64(1000));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRestoredRequestTest, "UnrealExtendedSQL.Stress.Commands.RestoredWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressRestoredRequestTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// The answer to a purchase is lost. The host then goes back to a save that already contains the purchase.
	// The guest keeps the number and the inputs until it is answered, as documented, and must not pay twice.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Ada = Rig.Add(TEXT("ada"));
	bool bOpen = false;
	TArray<EESQLStatus> Answers;
	Ada.Guest->OnReply = [&](int64 Number, EESQLStatus Status, const FString&)
	{
		Answers.Add(Status);
		if (Number == 1 && Status != EESQLStatus::Busy) bOpen = false;
	};
	if (!TestTrue(TEXT("Join"), Rig.Join(Ada))) return false;
	for (int32 I = 0; I < 100 && !Ada.Current(); ++I) Rig.Tick();
	Ada.Wire->Inspect = [](UFunction& Function, void*) { return Function.GetName() != TEXT("ClientResult"); };
	bOpen = true;
	Ada.Client->Request(1, TEXT("buy"), 1, {FESQLValue::Integer(35)});
	for (int32 I = 0; I < 20; ++I) Rig.Tick();
	Ada.Wire->Inspect = {};
	if (!TestTrue(TEXT("Paid once, and the answer is lost"), Ada.Credits() == 965 && bOpen)) return false;
	const FString Save = Rig.Root / TEXT("save.db");
	bool bSaved = false;
	Rig.Server->CopyTo(Save, [&](FESQLResult Result) { bSaved = Result.IsSuccess(); });
	Rig.Drain();
	if (!TestTrue(TEXT("Save"), bSaved) || !Rig.Restore(Save)) return false;
	Ada.Peer = MakeShared<FESQLPeer>();
	if (!TestTrue(TEXT("Join the restored world"), Rig.Join(Ada))) return false;
	for (int32 I = 0; I < 100 && !Ada.Current(); ++I) Rig.Tick();
	if (bOpen) Ada.Client->Request(1, TEXT("buy"), 1, {FESQLValue::Integer(35)});
	for (int32 I = 0; I < 20; ++I) Rig.Tick();
	TestEqual(TEXT("Credits after one purchase"), Ada.Credits(), int64(965));
	TestTrue(TEXT("One answer, and it asks the guest to compare with the world"), Answers == TArray<EESQLStatus>{EESQLStatus::OutcomeUnknown});
	// The new epoch counts from one again.
	bOpen = true;
	Answers.Reset();
	Ada.Client->Request(1, TEXT("buy"), 1, {FESQLValue::Integer(5)});
	for (int32 I = 0; I < 20; ++I) Rig.Tick();
	TestTrue(TEXT("A new purchase works"), Answers == TArray<EESQLStatus>{EESQLStatus::Completed} && Ada.Credits() == 960);
	return true;
}

namespace ESQL::StressCommands
{
	// Parameters in the order of the remote calls. A modified client can send anything that serializes.
	struct FRequestCall { FString World; int64 Epoch; int64 Number; FString Name; int32 Version; TArray<FESQLValue> Arguments; };
	struct FHelloCall { int32 Protocol; FString Projection, Commands, Catalog, Packs; int64 OldStream, OldBatch; };
	struct FBytesCall { TArray<uint8> Bytes; };

	template<class T> static void Raw(AESQLStressChannel& Channel, const TCHAR* Function, T Params)
	{
		Channel.ProcessEvent(Channel.FindFunctionChecked(Function), &Params);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostileGuestTest, "UnrealExtendedSQL.Stress.Commands.HostileGuest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressHostileGuestTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// One guest sends 40 broken calls a tick and joins again after each expulsion. Another one keeps trading.
	const int32 Seed = Option(TEXT("ESQLSeed="), 5);
	const int32 Steps = 600 * FMath::Max(1, Option(TEXT("ESQLScale="), 1));
	FRandomStream Random(Seed);
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Ada = Rig.Add(TEXT("ada"));
	auto& Mallory = Rig.Add(TEXT("di"));
	Ada.Wire->Delay = 2;
	TMap<int64, int64> Sent;
	int64 Next = 1, Answered = 0, Slowest = 0;
	Ada.Guest->OnReply = [&](int64 Number, EESQLStatus Status, const FString&)
	{
		++Answered;
		Slowest = FMath::Max(Slowest, Rig.Ticks - Sent.FindRef(Number));
		if (Number != Answered || Status != EESQLStatus::Completed || Ada.Credits() > 1000 - Number)
			AddError(FString::Printf(TEXT("Seed %d, tick %lld. Purchase %lld returned %d with %lld credits"), Seed, Rig.Ticks, Number, int32(Status), Ada.Credits()));
	};
	if (!TestTrue(TEXT("Join"), Rig.Join(Ada) && Rig.Join(Mallory))) return false;
	const auto Odd = [&]() -> int64
	{
		static constexpr int64 Values[] = {0, 1, 2, 3, -1, 16, 64, MAX_int32, MIN_int32, MAX_int64, MAX_int64 - 1, MIN_int64};
		return Values[Random.RandHelper(UE_ARRAY_COUNT(Values))];
	};
	const auto Text = [&]() -> FString
	{
		switch (Random.RandHelper(6))
		{
		case 0: return {};
		case 1: { FString Cut(TEXT("a_b")); Cut[1] = 0; return Cut; }
		case 2: return FString::ChrN(5000, 'x');
		case 3: return FString::ChrN(3, TCHAR(0xD800));
		case 4: return TEXT("buy");
		default: return TEXT("'; DROP TABLE wallet; --");
		}
	};
	const auto Value = [&]() -> FESQLValue
	{
		switch (Random.RandHelper(8))
		{
		case 0: return FESQLValue::Real(std::numeric_limits<double>::quiet_NaN());
		case 1: return FESQLValue::Real(std::numeric_limits<double>::infinity());
		case 2: return FESQLValue::Text(Text());
		case 3: { TArray<uint8> Bytes; Bytes.SetNumZeroed(Random.RandHelper(6000)); return FESQLValue::Blob(MoveTemp(Bytes)); }
		case 4: { auto Mixed = FESQLValue::Integer(1); Mixed.TextValue = TEXT("extra"); return Mixed; }
		case 5: { auto Unknown = FESQLValue::Integer(1); Unknown.Type = EESQLType(6 + Random.RandHelper(200)); return Unknown; }
		case 6: return FESQLValue::Null();
		default: return FESQLValue::Integer(Odd());
		}
	};
	int32 Calls = 0, Expelled = 0;
	int64 Return = 0;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		if (Ada.Current() && Rig.Ticks % 8 == 0 && Next <= 900)
		{
			Sent.Add(Next, Rig.Ticks);
			Ada.Client->Request(Next++, TEXT("buy"), 1, {FESQLValue::Integer(1)});
		}
		if (!Rig.Gate->IsConnected(Mallory.Handle))
		{
			if (!Return) { Return = Rig.Ticks + 10; ++Expelled; }
			else if (Rig.Ticks >= Return)
			{
				Return = 0;
				Rig.Clock += 30;
				Rig.Leave(Mallory);
				if (!TestTrue(TEXT("Join again"), Rig.Join(Mallory))) return false;
			}
		}
		for (int32 I = 0; I < 40; ++I)
		{
			++Calls;
			auto& Channel = *Mallory.Client;
			TArray<uint8> Bytes;
			for (int32 Count = Random.RandHelper(3) ? 21 : Random.RandHelper(300); Count > 0; --Count) Bytes.Add(uint8(Random.RandHelper(256)));
			switch (Random.RandHelper(8))
			{
			case 0: if (Bytes.Num()) Bytes[0] = uint8(0x62 + Random.RandHelper(5)); Raw(Channel, TEXT("ServerReceipt"), FBytesCall{Bytes}); break;
			case 1: Raw(Channel, TEXT("ServerHello"), FHelloCall{int32(Odd()), Text(), Rig.Identity.Commands, Text(), TEXT("none"), Odd(), Odd()}); break;
			default:
			{
				FRequestCall Order{Random.RandHelper(3) ? Rig.Server->GetWorldId() : Text(), Random.RandHelper(3) ? Rig.Meta.Epoch : Odd(), Odd(),
					Random.RandHelper(3) ? TEXT("take") : Text(), int32(Random.RandRange(0, 2)), {}};
				for (int32 Arg = Random.RandHelper(3); Arg > 0; --Arg) Order.Arguments.Add(Value());
				Raw(Channel, TEXT("ServerRequest"), MoveTemp(Order));
			}
			}
		}
		Rig.Tick([&]{ if (Rig.Ticks % 3 == 0) Rig.Commit(TEXT("UPDATE pulse SET beat=beat+1")); });
	}
	Rig.Leave(Mallory);
	for (int32 I = 0; I < 60; ++I) Rig.Tick();
	TestEqual(TEXT("The honest guest stays connected"), Ada.Guest->Error, FString());
	TestEqual(TEXT("Each honest purchase is answered"), Answered, Next - 1);
	TestTrue(FString::Printf(TEXT("Slowest answer %lld ticks"), Slowest), Slowest <= 26);
	const auto Credits = [&](const TCHAR* Id) { const auto* Row = Rig.Server->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(Id)})); return Row ? (*Row)[1].IntegerValue : -1; };
	TestTrue(TEXT("Every balance is as expected"), Credits(TEXT("ada")) == 1000 - Answered && Credits(TEXT("bo")) == 1000 && Credits(TEXT("cy")) == 1000 && Credits(TEXT("di")) == 1000);
	for (int64 Crate = 1; Crate <= 64; ++Crate)
	{
		const auto* Row = Rig.Server->FindRow(TEXT("crate"), FESQLKey({FESQLValue::Integer(Crate)}));
		if (!Row || ((*Row)[1].Type != EESQLType::Null && (*Row)[1].TextValue != TEXT("di"))) { AddError(FString::Printf(TEXT("Seed %d. Crate %lld has a wrong owner"), Seed, Crate)); break; }
	}
	TestTrue(TEXT("The hostile guest was expelled"), Expelled > 0);
	AddInfo(FString::Printf(TEXT("Seed %d: %d broken calls, %d expulsions, %lld honest purchases, slowest %lld ticks"), Seed, Calls, Expelled, Answered, Slowest));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReplyCallbackTest, "UnrealExtendedSQL.Stress.Commands.Callbacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressReplyCallbackTest::RunTest(const FString&)
{
	using namespace ESQL::StressCommands;
	// A project does anything inside an answer. Run with -stompmalloc to turn a use after free into a crash.
	FRig Rig(*this);
	if (!Rig.bReady) return false;
	auto& Ada = Rig.Add(TEXT("ada"));
	int32 Answers = 0;
	int64 Next = 1;
	const auto Wait = [&]{ for (int32 I = 0; I < 100 && !Ada.Current(); ++I) Rig.Tick(); return Ada.Current(); };
	const auto Buy = [&]
	{
		const int32 Before = Answers;
		Ada.Client->Request(Next++, TEXT("buy"), 1, {FESQLValue::Integer(1)});
		for (int32 I = 0; I < 40 && Answers == Before; ++I) Rig.Tick();
		return Answers == Before + 1;
	};
	// A callback that is replaced while it runs must live until it returns.
	TSharedPtr<int32> Token = MakeShared<int32>(1);
	const TWeakPtr<int32> Running = Token;
	bool bAlive = false;
	int32 Left = 0;
	const TFunction<void(int64, EESQLStatus, const FString&)> Plain = [&Answers](int64, EESQLStatus, const FString&) { ++Answers; };
	if (!TestTrue(TEXT("Join"), Rig.Join(Ada) && Wait())) return false;
	Ada.Guest->OnReply = [&Ada, &Plain, &Running, &bAlive, Token = MoveTemp(Token)](int64 Number, EESQLStatus Status, const FString& Reason)
	{
		// The captures may be gone after the assignment.
		const auto& Then = Plain;
		const auto* Watch = &Running;
		bool* Alive = &bAlive;
		Ada.Guest->OnReply = Then;
		*Alive = Watch->IsValid();
		Then(Number, Status, Reason);
	};
	TestTrue(TEXT("Answered"), Buy());
	TestTrue(TEXT("The running callback outlives its replacement"), bAlive);
	Ada.Guest->OnReply = [&](int64 Number, EESQLStatus, const FString&) { if (++Answers == 2) Ada.Client->Request(Next++, TEXT("buy"), 1, {FESQLValue::Integer(1)}); };
	TestTrue(TEXT("Ask again"), Buy());
	for (int32 I = 0; I < 20; ++I) Rig.Tick();
	TestEqual(TEXT("Both are answered"), Answers, 3);
	Ada.Guest->OnReply = [&](int64, EESQLStatus, const FString&) { ++Answers; Rig.Leave(Ada); ++Left; };
	TestTrue(TEXT("Leave"), Buy() && Left == 1 && !Ada.Client.IsValid());
	Ada.Guest->OnReply = Plain;
	if (!TestTrue(TEXT("Join again"), Rig.Join(Ada) && Wait())) return false;
	Ada.Guest->OnReply = [&](int64, EESQLStatus, const FString&) { ++Answers; Rig.Leave(Ada); Rig.Join(Ada); ++Left; };
	TestTrue(TEXT("Change the map"), Buy() && Left == 2);
	Ada.Guest->OnReply = Plain;
	Rig.Clock += 60;
	if (!TestTrue(TEXT("Current again"), Wait())) return false;
	Ada.Guest->OnReply = [&](int64, EESQLStatus, const FString&) { ++Answers; Ada.Guest->Forget(); };
	TestTrue(TEXT("Log out"), Buy());
	for (int32 I = 0; I < 10; ++I) Rig.Tick();
	return true;
}

#endif
