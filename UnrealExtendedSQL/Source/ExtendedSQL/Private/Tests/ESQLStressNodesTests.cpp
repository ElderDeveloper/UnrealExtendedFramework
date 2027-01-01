// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLRead.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLAssets.h"
#include "ESQLCounter.h"
#include "ESQLJobs.h"
#include "ESQLPages.h"
#include "ESQLSettings.h"
#include "ESQLSubsystem.h"
#include "ESQLWrites.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/UObjectGlobals.h"

// Every async node, with its owner, its session or its game instance taken away while requests are in flight.
// Pass -ESQLSeed= and -ESQLScale= for other or longer histories.
namespace ESQL::StressNodes
{
	static int32 Argument(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	static FESQLProfile World()
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("nodes");
		Profile.InitialSchema = UESQLJobQueue::SQLJobSchema() + UESQLConsumeEvents::SQLLedgerSchema() + UESQLCountEvents::SQLCounterSchema() + UESQLSettings::Schema() +
			TEXT("INSERT INTO sql_config VALUES('volume',1,1);")
			TEXT("CREATE TABLE docs(id INTEGER PRIMARY KEY,n INTEGER NOT NULL,body TEXT) STRICT;INSERT INTO docs VALUES(1,0,'{}'),(2,0,'{}'),(3,0,'{}');")
			TEXT("CREATE TABLE events(id INTEGER PRIMARY KEY AUTOINCREMENT,kind TEXT NOT NULL) STRICT;INSERT INTO events(kind) VALUES('a'),('b'),('c');");
		Profile.Resident = {{TEXT("sql_jobs"), {TEXT("queue_id")}, false}, {TEXT("sql_event_counters"), {}, false}, {TEXT("sql_config"), {}, false},
			{TEXT("docs"), {}, false}};
		return Profile;
	}

	static bool Install(FESQLSession& Session)
	{
		return Session.LoadContract(TEXT("SELECT id,n FROM docs WHERE :after IS NULL OR id>:after ORDER BY id LIMIT :page_size"),
			TEXT(R"({"id":"browse","version":1,"mode":"read","cardinality":"many","parameters":[{"name":"after","id":"position","type":"int64?","default":null},
				{"name":"page_size","id":"limit_n","type":"int64","default":10}],
				"columns":[{"id":"key","alias":"id","type":"int64"},{"id":"value","alias":"n","type":"int64"}]})")).IsSuccess() &&
			Session.LoadContract(TEXT("UPDATE docs SET n=n+1 WHERE id=1"),
				TEXT(R"({"id":"bump","version":1,"mode":"write","parameters":[],"expect_rows":[1]})")).IsSuccess() &&
			Session.LoadContract(TEXT("UPDATE docs SET n=n+1 WHERE id=2 AND length(:job_id)+length(:payload)>0"),
				TEXT(R"({"id":"deliver","version":1,"mode":"write","expect_rows":[1],"parameters":[{"id":"a","name":"job_id","type":"text"},
					{"id":"b","name":"payload","type":"text"}]})")).IsSuccess();
	}

	static UEFAsyncActionBase* Make(UObject* Context, FRandomStream& Random, int32 Kind)
	{
		const FString Id = TEXT("nodes");
		FESQLNamedCommand Bump;
		Bump.Command = TEXT("bump");
		switch (Kind)
		{
		case 0: return UESQLRead::ReadNamed(Context, Id, TEXT("browse"), {});
		case 1:
		{
			FESQLQueryCacheOptions Cache;
			Cache.Policy = EESQLCachePolicy::UntilChanged;
			return UESQLRead::ReadCached(Context, Id, TEXT("browse"), {}, Cache);
		}
		case 2: return UESQLExecute::ExecuteNamed(Context, Id, TEXT("bump"), {});
		case 3: return UESQLExecute::ExecuteBatch(Context, Id, {Bump, Bump});
		case 4: return UESQLExecute::ApplyDefaults(Context, Id, {{TEXT("volume"), FESQLValue::Integer(Random.RandRange(0, 9))}});
		case 5: return UESQLExecute::SetConfig(Context, Id, TEXT("volume"), FESQLValue::Integer(3));
		case 6: return UESQLMutation::Transaction(Context, Id, {Bump});
		case 7: return UESQLMutation::PatchJSON(Context, Id, TEXT("docs"), FESQLKey({FESQLValue::Integer(3)}), TEXT("body"), TEXT("{\"a\":1}"));
		case 8: return UESQLMutation::JoinFrame(Context, Id, TEXT("frame"), {Bump});
		case 9:
		{
			FESQLEventOptions Options;
			Options.Table = TEXT("events");
			Options.Reader = FString::Printf(TEXT("reader_%d"), Random.RandRange(0, 5));
			Options.PageSize = 1;
			Options.bManualConfirmation = Random.RandRange(0, 1) != 0;
			return UESQLConsumeEvents::ConsumeEvents(Context, Id, Options);
		}
		case 10:
		{
			FESQLCounterOptions Options;
			Options.Events.Table = TEXT("events");
			Options.Events.Reader = FString::Printf(TEXT("counter_%d"), Random.RandRange(0, 5));
			Options.Events.PageSize = 1;
			return UESQLCountEvents::CountEvents(Context, Id, Options);
		}
		case 11:
		{
			FESQLQueueOptions Options;
			Options.Queue = FString::Printf(TEXT("queue_%d"), Random.RandRange(0, 5));
			Options.CompleteCommand = TEXT("deliver");
			Options.CheckpointSeconds = .0001;
			return UESQLJobQueue::RunQueue(Context, Id, Options);
		}
		case 12: return UESQLWatch::WatchTable(Context, Id, TEXT("docs"), Random.RandRange(0, 1) != 0);
		case 13: return UESQLWatch::WatchConfig(Context, Id, TEXT("volume"));
		case 14: return UESQLWatchQuery::WatchNamed(Context, Id, TEXT("browse"), {}, {TEXT("docs")});
		case 15:
		{
			FESQLPageOptions Options;
			Options.Query = TEXT("browse");
			Options.PageSize = 1;
			auto& Key = Options.Keys.AddDefaulted_GetRef();
			Key.FieldId = TEXT("key");
			Key.Parameter = TEXT("after");
			Options.bAutoAdvance = Random.RandRange(0, 1) != 0;
			return UESQLReadPages::ReadPages(Context, Id, Options);
		}
		default:
		{
			FESQLAssetOptions Options;
			Options.Scope = Random.RandRange(0, 1) ? FName(TEXT("panel")) : FName();
			return UESQLLoadAssets::LoadAsset(Context, FESQLValue::Text(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")), Options);
		}
		}
	}
	constexpr int32 Kinds = 17;

	static bool Drain(FESQLSession& Session, int32 Updates)
	{
		// A running timed queue can submit another checkpoint on every update.
		for (int32 I = 0; I < Updates || (Session.NumPending() && I < 20000); ++I)
		{
			Session.Update();
			FPlatformProcess::SleepNoStats(0);
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressNodesTest, "UnrealExtendedSQL.Stress.Nodes.OwnersGoAway",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressNodesTest::RunTest(const FString&)
{
	using namespace ESQL::StressNodes;
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	int32 Started = 0;
	for (int32 History = 0; History < 12 * Scale; ++History)
	{
		FRandomStream Random(Seed + History);
		TArray<TWeakObjectPtr<UEFAsyncActionBase>> Nodes;
		const int32 Ending = History % 4;
		TWeakObjectPtr<UGameInstance> Instance;
		{
			EFTest::FScopedGameInstance Game;
			Instance = Game.Get();
			auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
			TSharedPtr<FESQLSession> Session;
			const auto Profile = World();
			if (!TestTrue(TEXT("Open"), Owner->OpenSession(Profile, Session).IsSuccess() && Install(*Session))) return false;
			TArray<TWeakObjectPtr<AActor>> Actors;
			for (int32 Step = 0; Step < 60; ++Step)
			{
				const int32 Kind = Random.RandRange(0, 99);
				if (Kind < 15 || Actors.IsEmpty()) Actors.Add(Game.GetWorld()->SpawnActor<AActor>());
				else if (Kind < 65)
				{
					if (auto* Context = Actors[Random.RandRange(0, Actors.Num() - 1)].Get())
					{
						auto* Node = Make(Context, Random, Random.RandRange(0, Kinds - 1));
						Nodes.Add(Node);
						++Started;
						Node->Activate();
						if (auto* Queue = Cast<UESQLJobQueue>(Node))
							Queue->EnqueueSQLJob(FString::Printf(TEXT("job_%d"), Started), TEXT("x"), Random.RandRange(0, 1) * 1000);
						if (!Random.RandRange(0, 9)) Node->Cancel();
					}
				}
				else if (Kind < 80) Session->Update();
				else if (Kind < 86) FWorldDelegates::OnWorldPostActorTick.Broadcast(Game.GetWorld(), LEVELTICK_All, .016f);
				else if (Kind < 94)
				{
					const int32 Index = Random.RandRange(0, Actors.Num() - 1);
					if (auto* Actor = Actors[Index].Get()) Actor->Destroy();
					Actors.RemoveAt(Index);
				}
				else if (Kind < 97) CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				else if (Kind < 98)
				{
					Owner->CloseSession(Profile.Id);
					Session.Reset();
					if (!TestTrue(TEXT("Reopen"), Owner->OpenSession(Profile, Session).IsSuccess() && Install(*Session))) return false;
				}
				else Session->Suspend();
			}
			// The asset loader answers from the engine's own tick, which a test does not reach.
			for (const auto& Node : Nodes)
				if (auto* Load = Cast<UESQLLoadAssets>(Node.Get())) Load->Cancel();
			if (Ending == 0)
			{
				// Only the owners go away. Finished and persistent nodes must both let go.
				for (const auto& Actor : Actors) if (Actor.IsValid()) Actor->Destroy();
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				FWorldDelegates::OnWorldPostActorTick.Broadcast(Game.GetWorld(), LEVELTICK_All, .016f);
				Drain(*Session, 5);
			}
			else if (Ending == 1)
			{
				Owner->CloseSession(Profile.Id);
				Session.Reset();
			}
			else if (Ending == 2)
			{
				FWorldDelegates::OnWorldPostActorTick.Broadcast(Game.GetWorld(), LEVELTICK_All, .016f);
				for (const auto& Node : Nodes) if (Node.IsValid()) Node->Cancel();
				Drain(*Session, 5);
			}
			if (Ending != 3)
			{
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				TMap<FString, int32> Left;
				for (const auto& Node : Nodes)
					if (Node.IsValid()) ++Left.FindOrAdd(Node->GetClass()->GetName() + (Node->IsFinished() ? TEXT(" finished") : TEXT(" running")));
				FString Names;
				for (const auto& Pair : Left) Names += FString::Printf(TEXT(" %s x%d"), *Pair.Key, Pair.Value);
				if (!TestTrue(FString::Printf(TEXT("Seed %d, ending %d keeps%s"), Seed + History, Ending, *Names), Left.IsEmpty())) return false;
			}
		}
		// The rest goes with its game instance.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		int32 Alive = 0;
		for (const auto& Node : Nodes) Alive += Node.IsValid();
		if (!TestTrue(FString::Printf(TEXT("Seed %d: %d nodes outlive their game instance"), Seed + History, Alive), Alive == 0)) return false;
	}
	AddInfo(FString::Printf(TEXT("%d nodes started and released."), Started));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressBusyPagesTest, "UnrealExtendedSQL.Stress.Nodes.PagesWithoutRoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressBusyPagesTest::RunTest(const FString&)
{
	using namespace ESQL::StressNodes;
	// A page can find no room in the queue, or arrive during a suspend. Nothing has run then, so the stream goes on later.
	for (const bool bSuspend : {false, true})
	{
		const FString Where = bSuspend ? TEXT("Suspend on every frame.") : TEXT("Full queue behind every page.");
		EFTest::FScopedGameInstance Game;
		auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
		TSharedPtr<FESQLSession> Session;
		auto Profile = World();
		Profile.InitialSchema += TEXT("WITH RECURSIVE n(i) AS (SELECT 4 UNION ALL SELECT i+1 FROM n WHERE i<100) INSERT INTO docs SELECT i,0,'{}' FROM n;");
		Profile.Limits.MaxQueueDepth = 8;
		if (!TestTrue(TEXT("Open"), Owner->OpenSession(Profile, Session).IsSuccess() && Install(*Session))) return false;
		FESQLPageOptions Options;
		Options.Query = TEXT("browse");
		Options.PageSize = 7;
		auto& Key = Options.Keys.AddDefaulted_GetRef();
		Key.FieldId = TEXT("key");
		Key.Parameter = TEXT("after");
		TArray<int64> Seen;
		FString Problem;
		int32 Others = 0, Answered = 0;
		auto* Pages = UESQLReadPages::ReadPages(Game.Get(), Profile.Id, Options);
		Pages->OnPageNative.AddLambda([&](const TArray<FESQLRecord>& Page, const FESQLPageProgress&, const FEFResult& Result)
		{
			for (const auto& Row : Page) Seen.Add(Row.Values[0].IntegerValue);
			Problem = Result.Message;
			if (bSuspend) return;
			// Other systems take every free place before the reader asks for its next page.
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT 1 AS one");
			while (Session->Read(Query, [&Answered](FESQLResult Answer){ Answered += Answer.IsSuccess(); })) ++Others;
		});
		Pages->Activate();
		for (int32 Frame = 0; Frame < 20000 && !Pages->IsFinished(); ++Frame)
		{
			if (bSuspend) Session->Suspend();
			Session->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		Drain(*Session, 5);
		bool bOrdered = Seen.Num() == 100;
		for (int32 I = 0; bOrdered && I < Seen.Num(); ++I) bOrdered = Seen[I] == I + 1;
		TestTrue(FString::Printf(TEXT("%s %d of 100 rows in order. %s"), *Where, Seen.Num(), *Problem), bOrdered && Pages->IsFinished());
		TestEqual(Where + TEXT(" Everybody else is answered too"), Answered, Others);
		Pages->OnPageNative.Clear();
		Pages->Cancel();
		Owner->CloseSession(Profile.Id);
	}
	return true;
}

#endif
