// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLChannel.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationCommon.h"

// A cut that the host stream accepts must reach the guest. A guest that refuses one asks for a baseline,
// refuses that too and loses its connection.
namespace ESQL::GuestLimits
{
	struct FShape
	{
		TArray<FString> KeyTypes{TEXT("INTEGER")};
		FString Type = TEXT("INTEGER");
		int32 Columns = 1, Indexes = 0;
	};

	static FString Schema(const FString& Name, const FShape& Shape)
	{
		TArray<FString> Fields, Keys;
		for (int32 I = 0; I < Shape.KeyTypes.Num(); ++I)
		{
			Keys.Add(FString::Printf(TEXT("k%d"), I));
			Fields.Add(Keys.Last() + TEXT(" ") + Shape.KeyTypes[I]);
		}
		for (int32 I = 0; I < Shape.Columns; ++I) Fields.Add(FString::Printf(TEXT("c%d "), I) + Shape.Type);
		FString Sql = TEXT("CREATE TABLE ") + Name + TEXT("(") + FString::Join(Fields, TEXT(",")) + TEXT(",PRIMARY KEY(") +
			FString::Join(Keys, TEXT(",")) + TEXT(")) STRICT;");
		for (int32 I = 0; I < Shape.Indexes; ++I) Sql += FString::Printf(TEXT("CREATE INDEX %s_%d ON %s(c%d);"), *Name, I, *Name, I);
		return Sql;
	}

	static FString Rule(const FString& Name, const FShape& Shape)
	{
		TArray<FString> Keys, All, Audiences;
		for (int32 I = 0; I < Shape.KeyTypes.Num(); ++I) Keys.Add(FString::Printf(TEXT("\"k%d\""), I));
		All = Keys;
		for (int32 I = 0; I < Shape.Columns; ++I)
		{
			All.Add(FString::Printf(TEXT("\"c%d\""), I));
			Audiences.Add(FString::Printf(TEXT("\"c%d\":\"everyone\""), I));
		}
		return TEXT("{\"table\":\"") + Name + TEXT("\",\"version\":1,\"key\":[") + FString::Join(Keys, TEXT(",")) + TEXT("],\"columns\":[") +
			FString::Join(All, TEXT(",")) + TEXT("],\"audience\":{\"kind\":\"everyone\"},\"column_audiences\":{") +
			FString::Join(Audiences, TEXT(",")) + TEXT("},\"json_columns\":[],\"fields\":[],\"branch_limits\":[]}");
	}

	static FESQLProjectedRow Row(const FString& Name, const FShape& Shape, int32 Index, int64 Value)
	{
		FESQLProjectedRow Out;
		Out.Table = Name;
		for (int32 I = 0; I < Shape.KeyTypes.Num(); ++I)
			Out.Key.Parts.Add(Shape.KeyTypes[I] == TEXT("TEXT") ? FESQLValue::Text(FString::Printf(TEXT("item_%05d"), Index)) : FESQLValue::Integer(Index));
		Out.Values = Out.Key.Parts;
		for (int32 I = 0; I < Shape.Columns; ++I) Out.Values.Add(FESQLValue::Integer(Value + I));
		Out.Shown = (uint64(1) << Out.Values.Num()) - 1;
		return Out;
	}

	struct FLink
	{
		FESQLStreamServer Host;
		FESQLGuest Guest;
		int32 Refusals = 0;
		~FLink() { Guest.Forget(); }

		// Deliver until the host is idle. False when the guest refuses a cut.
		bool Settle()
		{
			TArray<uint8> Packet, Receipt, Reply;
			for (const double Until = FPlatformTime::Seconds() + 120; FPlatformTime::Seconds() < Until;)
			{
				if (Guest.Receiver.PendingReplica())
				{
					const bool bOk = Guest.Receiver.PumpReplica(Guest.Replica, Reply);
					if (Guest.Receiver.PendingReplica()) { FPlatformProcess::YieldThread(); continue; }
					if (!bOk) { ++Refusals; return false; }
					if (!Host.Acknowledge(Reply)) return false;
				}
				if (Host.Idle()) return !Guest.Receiver.Stale();
				if (!Host.Pop(Packet) || !Guest.Receiver.ReceiveReplica(Packet, Guest.Replica, Receipt, Reply) || !Host.Acknowledge(Receipt) ||
					(!Reply.IsEmpty() && !Host.Acknowledge(Reply))) return false;
			}
			return false;
		}

		bool Holds(const FESQLProjection& Rows) const
		{
			const auto Session = Guest.Replica.Session();
			TArray<FESQLTableImage> Images;
			for (const auto& Item : Rows)
			{
				const auto* Stored = Session->FindRow(Item.Table, Item.Key);
				if (!Stored || Stored->Num() != Item.Values.Num() + 1 || Stored->Last().IntegerValue != int64(Item.Shown)) return false;
				for (int32 I = 0; I < Item.Values.Num(); ++I) if (!((*Stored)[I] == Item.Values[I])) return false;
			}
			return true;
		}
	};

	// The real guest actor in a ticking world of its own. A standalone world absorbs the server calls
	// of a proxy, so its receipts go straight to the sender.
	struct FActorGuest
	{
		FTestWorldWrapper Wrapper;
		AESQLChannel* Channel = nullptr;
		TSharedRef<FESQLGuest> Guest = MakeShared<FESQLGuest>();
		FESQLStreamServer Host;
		int32 Refused = 0;

		~FActorGuest()
		{
			AActor::ProcessEventDelegate.Unbind();
			Guest->Forget();
			if (Wrapper.GetTestWorld()) Wrapper.DestroyTestWorld(true);
		}

		bool Bind(TSharedRef<FESQLPolicy> Policy)
		{
			if (!Wrapper.CreateTestWorld(EWorldType::Game) || !Wrapper.BeginPlayInTestWorld()) return false;
			Channel = Wrapper.GetTestWorld()->SpawnActor<AESQLChannel>();
			Channel->SetRole(ROLE_AutonomousProxy);
			AActor::ProcessEventDelegate.BindLambda([this](AActor* Actor, UFunction* Function, void* Parameters)
			{
				if (Actor != Channel || Function->GetFName() != TEXT("ServerReceipt")) return false;
				if (!Host.Acknowledge(*static_cast<TArray<uint8>*>(Parameters))) ++Refused;
				return true;
			});
			struct { FString Problem, World{TEXT("actor")}; int64 Epoch = 1; } Welcome;
			if (!Channel->BindGuest(Guest, {Policy->Fingerprint, TEXT("commands"), TEXT("catalog"), TEXT("packs")}, Policy)) return false;
			Channel->ProcessEvent(Channel->FindFunctionChecked(TEXT("ClientWelcome")), &Welcome);
			return Channel->Ready();
		}

		bool Settle(int32 Frames)
		{
			TArray<uint8> Packet;
			for (int32 I = 0; I < Frames && !Host.Idle(); ++I)
			{
				while (Host.Pop(Packet)) Channel->ProcessEvent(Channel->FindFunctionChecked(TEXT("ClientFragment")), &Packet);
				Wrapper.TickTestWorld(0.016f);
				FPlatformProcess::SleepNoStats(0.001f);
			}
			return Host.Idle() && !Refused;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestDenseTest, "UnrealExtendedSQL.Stress.Guest.DenseUpdates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestDenseTest::RunTest(const FString&)
{
	// The largest cut that the stream allows, with more and more of its rows changed in one commit.
	using namespace ESQL::GuestLimits;
	FShape Shape;
	Shape.Columns = 14;
	Shape.Indexes = 10;
	auto Policy = MakeShared<FESQLPolicy>();
	FLink Link;
	if (!TestTrue(TEXT("Open the indexed guest"), Policy->Compile(Schema(TEXT("stock"), Shape), {Rule(TEXT("stock"), Shape)}).IsSuccess() &&
		Link.Guest.Replica.Open(Policy).IsSuccess())) return false;
	FESQLProjection Rows;
	for (int32 I = 0; I < 8192; ++I) Rows.Add(Row(TEXT("stock"), Shape, I, I));
	if (!TestTrue(TEXT("Join with 8,192 rows of 15 columns"), Link.Host.Begin(TEXT("dense"), Rows) && Link.Settle() && Link.Holds(Rows))) return false;
	for (const int32 Percent : {1, 50, 80, 92, 93, 95, 99, 100})
	{
		const int32 Changed = Rows.Num() * Percent / 100;
		for (int32 I = 0; I < Changed; ++I) Rows[I] = Row(TEXT("stock"), Shape, I, Percent * 100000LL + I);
		if (!TestTrue(FString::Printf(TEXT("Apply a commit that changes %d of 8,192 rows"), Changed),
			Link.Host.Publish(Rows) && Link.Settle() && Link.Holds(Rows))) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestWideTest, "UnrealExtendedSQL.Stress.Guest.WideRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestWideTest::RunTest(const FString&)
{
	// Streams.md allows 1 MiB per text or blob and 4 MiB per transaction. It names no smaller limit for a row.
	using namespace ESQL::GuestLimits;
	FShape Shape;
	Shape.Type = TEXT("ANY");
	Shape.Columns = 3;
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile wide rows"), Policy->Compile(Schema(TEXT("page"), Shape), {Rule(TEXT("page"), Shape)}).IsSuccess())) return false;
	const auto Fill = [](int32 Size, uint8 Byte) { TArray<uint8> Bytes; Bytes.Init(Byte, Size); return FESQLValue::Blob(MoveTemp(Bytes)); };
	for (const int32 Each : {300000, 400000, 1048576})
	{
		FLink Link;
		if (!TestTrue(TEXT("Open the wide guest"), Link.Guest.Replica.Open(Policy).IsSuccess())) return false;
		FESQLProjection Rows{Row(TEXT("page"), Shape, 1, 0), Row(TEXT("page"), Shape, 2, 0)};
		for (int32 I = 1; I <= 3; ++I) Rows[0].Values[I] = Fill(Each, uint8(I));
		if (!TestTrue(FString::Printf(TEXT("Join with three blobs of %d bytes in one row"), Each),
			Link.Host.Begin(TEXT("wide"), Rows) && Link.Settle() && Link.Holds(Rows))) return false;
		// A sparse edit also passes through the change journal.
		Rows[0].Values[1] = Fill(Each - 1, 9);
		if (!TestTrue(TEXT("Edit the wide row"), Link.Host.Publish(Rows) && Link.Settle() && Link.Holds(Rows))) return false;
		Rows.RemoveAt(0);
		if (!TestTrue(TEXT("Remove the wide row"), Link.Host.Publish(Rows) && Link.Settle() && Link.Holds(Rows) &&
			!Link.Guest.Replica.Session()->FindRow(TEXT("page"), FESQLKey({FESQLValue::Integer(1)})))) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestTablesTest, "UnrealExtendedSQL.Stress.Guest.ManyTables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestTablesTest::RunTest(const FString&)
{
	// The first shape has the table count of the reference project and the most cells that a cut may hold.
	using namespace ESQL::GuestLimits;
	struct FCase { int32 Tables, Rows, Columns; };
	for (const FCase& Case : {FCase{70, 117, 14}, FCase{200, 3, 2}, FCase{300, 1, 1}})
	{
		FShape Shape;
		Shape.Columns = Case.Columns;
		auto Policy = MakeShared<FESQLPolicy>();
		FString Sql;
		TArray<FString> Rules;
		FESQLProjection Rows;
		for (int32 I = 0; I < Case.Tables; ++I)
		{
			const FString Name = FString::Printf(TEXT("t%d"), I);
			Sql += Schema(Name, Shape);
			Rules.Add(Rule(Name, Shape));
			for (int32 J = 0; J < Case.Rows; ++J) Rows.Add(Row(Name, Shape, J, J));
		}
		FLink Link;
		if (!TestTrue(FString::Printf(TEXT("Join a game with %d replicated tables of %d rows"), Case.Tables, Case.Rows),
			Policy->Compile(Sql, Rules).IsSuccess() && Link.Guest.Replica.Open(Policy).IsSuccess() &&
			Link.Host.Begin(TEXT("tables"), Rows) && Link.Settle() && Link.Holds(Rows))) return false;
		for (auto& Item : Rows) Item.Values[1].IntegerValue += 7;
		if (!TestTrue(FString::Printf(TEXT("Return to %d tables that all changed"), Case.Tables),
			Link.Host.Begin(TEXT("later"), Rows, Link.Guest.Receiver.Stream()) && Link.Settle() && Link.Holds(Rows))) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestStreamNumberTest, "UnrealExtendedSQL.Stress.Guest.StreamNumber",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestStreamNumberTest::RunTest(const FString&)
{
	// FESQLGuest lives as long as the game instance and offers its last stream number to every later host.
	using namespace ESQL::GuestLimits;
	FShape Shape;
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile stream numbers"), Policy->Compile(Schema(TEXT("stock"), Shape), {Rule(TEXT("stock"), Shape)}).IsSuccess())) return false;
	for (const int64 Claimed : {MAX_int64, MAX_int64 - 1, MAX_int64 - 2, int64(1) << 62})
	{
		FLink Link;
		FESQLProjection Rows{Row(TEXT("stock"), Shape, 1, 5)};
		TArray<uint8> Packet, Receipt, Reply;
		if (!Link.Guest.Replica.Open(Policy).IsSuccess() || !Link.Host.Begin(TEXT("first"), Rows) || !Link.Host.Pop(Packet)) return false;
		FMemory::Memcpy(Packet.GetData() + 1, &Claimed, sizeof(Claimed));
		Link.Guest.Receiver.ReceiveReplica(Packet, Link.Guest.Replica, Receipt, Reply);
		while (Link.Guest.Receiver.PendingReplica()) Link.Guest.Receiver.PumpReplica(Link.Guest.Replica, Reply);
		// Leave that host and join one honest host after another.
		for (int32 Visit = 0; Visit < 4; ++Visit)
		{
			Link.Guest.Forget();
			Link.Host = FESQLStreamServer();
			Rows[0].Values[1] = FESQLValue::Integer(Visit);
			if (!TestTrue(FString::Printf(TEXT("Join honest host %d after a host that claimed stream %lld"), Visit + 1, Claimed),
				Link.Guest.Replica.Open(Policy).IsSuccess() &&
				Link.Host.Begin(TEXT("honest"), Rows, Link.Guest.Receiver.Stream(), Link.Guest.Receiver.Applied()) &&
				Link.Settle() && Link.Holds(Rows))) return false;
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestBusyReadsTest, "UnrealExtendedSQL.Stress.Guest.BusyReads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestBusyReadsTest::RunTest(const FString&)
{
	// A HUD that always has one read in flight, on the real guest actor.
	using namespace ESQL::GuestLimits;
	FShape Shape;
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile busy reads"), Policy->Compile(Schema(TEXT("stock"), Shape), {Rule(TEXT("stock"), Shape)}).IsSuccess())) return false;
	FActorGuest Actor;
	FESQLProjection Rows{Row(TEXT("stock"), Shape, 1, 0)};
	if (!TestTrue(TEXT("Join"), Actor.Bind(Policy) && Actor.Host.Begin(TEXT("busy"), Rows) && Actor.Settle(2000))) return false;

	const auto Session = Actor.Guest->Replica.Session();
	int32 Answers = 0, Busy = 0;
	bool bPolling = true;
	TFunction<void()> Poll;
	// Closing answers the last read while everything it captured is still alive.
	ON_SCOPE_EXIT { bPolling = false; Session->Close(); };
	Poll = [&]
	{
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT count(*) FROM stock");
		Session->Read(MoveTemp(Query), [&](FESQLResult Result)
		{
			if (Result.Status == EESQLStatus::Busy) { ++Busy; return; }
			++Answers;
			if (bPolling) Poll();
		});
	};
	for (int32 Update = 1; Update <= 20; ++Update)
	{
		if (Session->NumPending() == 0) Poll();
		Rows[0].Values[1] = FESQLValue::Integer(Update);
		if (!TestTrue(FString::Printf(TEXT("Update %d arrives within 2,000 frames beside a polling reader (%d answers, %d busy)"), Update, Answers, Busy),
			Actor.Host.Publish(Rows) && Actor.Settle(2000) && (*Session->FindRow(TEXT("stock"), Rows[0].Key))[1] == Rows[0].Values[1])) return false;
	}
	if (!TestTrue(TEXT("The reader got answers as well"), Answers > 0)) return false;

	// The same promise without the actor. One ordinary read is queued when the last fragment arrives.
	FLink Link;
	if (!Link.Guest.Replica.Open(Policy).IsSuccess() || !Link.Host.Begin(TEXT("direct"), Rows) || !Link.Settle()) return false;
	for (int32 Update = 1; Update <= 20; ++Update)
	{
		TArray<uint8> Packet, Receipt, Reply;
		bool bAnswered = false;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT c0 FROM stock");
		const FESQLValue Old = Rows[0].Values[1];
		Rows[0].Values[1] = FESQLValue::Integer(1000 + Update);
		if (!Link.Host.Publish(Rows) || !Link.Host.Pop(Packet)) return false;
		Link.Guest.Replica.Session()->Read(MoveTemp(Query), [&](FESQLResult Result)
		{
			bAnswered = Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0][0] == Old;
		});
		bool bOk = Link.Guest.Receiver.ReceiveReplica(Packet, Link.Guest.Replica, Receipt, Reply) && Link.Host.Acknowledge(Receipt);
		for (int32 I = 0; I < 20000 && bOk && Link.Guest.Receiver.PendingReplica(); ++I)
		{
			Link.Guest.Replica.Session()->Update();
			bOk = Link.Guest.Receiver.PumpReplica(Link.Guest.Replica, Reply);
			FPlatformProcess::YieldThread();
		}
		if (!TestTrue(TEXT("A queued read answers from the old cut and never costs the guest a baseline"),
			bOk && bAnswered && Link.Host.Acknowledge(Reply) && Link.Host.Idle() && Link.Holds(Rows))) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestPausedTest, "UnrealExtendedSQL.Stress.Guest.PausedWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestPausedTest::RunTest(const FString&)
{
	// A paused world still receives calls. A guest must go on applying the data that a menu or a command reply waits for.
	using namespace ESQL::GuestLimits;
	FShape Shape;
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile the paused world"), Policy->Compile(Schema(TEXT("stock"), Shape), {Rule(TEXT("stock"), Shape)}).IsSuccess())) return false;
	FActorGuest Actor;
	FESQLProjection Rows;
	for (int32 I = 0; I < 2000; ++I) Rows.Add(Row(TEXT("stock"), Shape, I, 0));
	if (!TestTrue(TEXT("Join before the pause"), Actor.Bind(Policy) && Actor.Host.Begin(TEXT("paused"), Rows) && Actor.Settle(2000))) return false;
	auto* World = Actor.Wrapper.GetTestWorld();
	World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
	if (!TestTrue(TEXT("The world is paused"), World->IsPaused())) return false;
	for (int32 Update = 1; Update <= 3; ++Update)
	{
		for (auto& Item : Rows) Item.Values[1] = FESQLValue::Integer(Update);
		if (!TestTrue(FString::Printf(TEXT("Update %d arrives within 2,000 paused frames"), Update), Actor.Host.Publish(Rows) && Actor.Settle(2000) &&
			(*Actor.Guest->Replica.Session()->FindRow(TEXT("stock"), Rows[7].Key))[1] == Rows[7].Values[1])) return false;
	}
	return TestTrue(TEXT("Still paused"), World->IsPaused());
}
#endif
