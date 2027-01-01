// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLResidentStress.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLReactive.h"
#include "ESQLResident.h"
#include "ESQLSubsystem.h"
#include "ESQLWatch.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/UObjectGlobals.h"

namespace ESQL::ResidentStress
{
	static bool OpenSlots(TSharedPtr<FESQLSession>& Session, int32 Rows, int32 Lanes, TArray<FString> Lists = {TEXT("lane")})
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("slots");
		Profile.InitialSchema = FString::Printf(TEXT("CREATE TABLE slot(id INTEGER PRIMARY KEY, lane INTEGER NOT NULL, n INTEGER NOT NULL, a INTEGER, b TEXT) STRICT;")
			TEXT("CREATE TABLE other(id INTEGER PRIMARY KEY, n INTEGER) STRICT; INSERT INTO other VALUES(1,0);")
			TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) INSERT INTO slot SELECT i,i %% %d,0,i %% 7,'slot' FROM ids;"), Rows, Lanes);
		Profile.Resident = {{TEXT("slot"), MoveTemp(Lists), false}};
		Profile.Tracked = {TEXT("other")};
		Profile.Limits.MaxCommandSteps = 20000000;
		Profile.Limits.ReadTimeoutMs = NoClock;
		return FESQLSession::Open(Profile, Session).IsSuccess();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressMatchingCostTest, "UnrealExtendedSQL.Stress.Watch.MatchingCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressMatchingCostTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// One changed row and one interested watcher. The others watch rows, lists and tables that stay the same.
	for (const TCHAR* Kind : {TEXT("row"), TEXT("list"), TEXT("table")})
	{
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open 4,096 rows"), OpenSlots(Session, 4096, 4096))) return false;
		int32 Matching = 0, Idle = 0, Watching = 0;
		const auto Hit = [&](int64, TConstArrayView<FESQLDelta> Changes){ Matching += Changes.Num(); };
		const auto Miss = [&](int64, TConstArrayView<FESQLDelta>){ ++Idle; };
		Session->WatchRow(TEXT("slot"), IntKey(0), Hit);
		FPublishCost Few, Many;
		for (const int32 Target : {16, 4000})
		{
			for (; Watching < Target; ++Watching)
			{
				const int64 Handle = Kind[0] == 'r' ? Session->WatchRow(TEXT("slot"), IntKey(Watching + 1), Miss) :
					Kind[0] == 'l' ? Session->WatchList(TEXT("slot"), TEXT("lane"), Int(Watching + 1), Miss) : Session->WatchTable(TEXT("other"), Miss);
				if (!TestTrue(TEXT("Watch"), Handle != 0)) return false;
			}
			// The first rounds fill maps that keep their memory.
			auto& Cost = Target == 16 ? Few : Many;
			for (int32 I = 0; I < 4; ++I)
				if (!TestTrue(TEXT("Commit"), MeasurePublish(*Session, Command({TEXT("UPDATE slot SET n=n+1 WHERE id=0")}), Cost))) return false;
		}
		TestTrue(TEXT("Only the interested watcher ran"), Matching == 8 && Idle == 0);
		auto& Counter = FCountingMalloc::Get();
		Counter.Begin();
		for (int32 I = 0; I < 8; ++I) Session->Update();
		Counter.End();
		TestEqual(TEXT("A quiet update allocates nothing"), Counter.Calls, int64(0));
		AddInfo(FString::Printf(TEXT("One changed row, idle %s watchers: 16 -> %lld allocations and %lld bytes, 4,000 -> %lld and %lld"),
			Kind, Few.Calls, Few.Bytes, Many.Calls, Many.Bytes));
		TestTrue(FString::Printf(TEXT("Publishing one row costs %lld bytes beside 16 idle %s watchers and %lld beside 4,000"), Few.Bytes, Kind, Many.Bytes),
			Many.Bytes <= Few.Bytes + 512 && Many.Calls <= Few.Calls + 4);
		Session->Close();
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSharedBatchTest, "UnrealExtendedSQL.Stress.Watch.SharedBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressSharedBatchTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// Many widgets on one table or one list see the same rows. The rows are borrowed, so nobody needs a private copy.
	constexpr int32 Rows = 512, Watchers = 128;
	for (const bool bList : {false, true})
	{
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open one lane"), OpenSlots(Session, Rows, 1))) return false;
		int64 Seen = 0;
		FPublishCost One, All;
		int32 Watching = 0;
		for (const int32 Target : {1, Watchers})
		{
			for (; Watching < Target; ++Watching)
			{
				const auto Handler = [&](int64, TConstArrayView<FESQLDelta> Changes) { Seen += Changes.Num(); };
				if (!TestTrue(TEXT("Watch"), (bList ? Session->WatchList(TEXT("slot"), TEXT("lane"), Int(0), Handler) :
					Session->WatchTable(TEXT("slot"), Handler)) != 0)) return false;
			}
			auto& Cost = Target == 1 ? One : All;
			for (int32 I = 0; I < 3; ++I)
				if (!TestTrue(TEXT("Commit"), MeasurePublish(*Session, Command({TEXT("UPDATE slot SET n=n+1")}), Cost))) return false;
		}
		TestEqual(TEXT("Every watcher saw every row"), Seen, int64(3 * Rows * (1 + Watchers)));
		AddInfo(FString::Printf(TEXT("%d changed rows, %s watchers: 1 -> %lld allocations and %lld bytes, %d -> %lld and %lld"),
			Rows, bList ? TEXT("list") : TEXT("table"), One.Calls, One.Bytes, Watchers, All.Calls, All.Bytes));
		TestTrue(FString::Printf(TEXT("%d rows cost %lld allocations for one %s watcher and %lld for %d"), Rows, One.Calls,
			bList ? TEXT("list") : TEXT("table"), All.Calls, Watchers), All.Calls <= One.Calls + 2 * Rows);
		Session->Close();
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReactiveProgressTest, "UnrealExtendedSQL.Stress.Watch.ReactiveProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressReactiveProgressTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A running game updates sessions first and lets actors write afterwards. The refresh that follows one frame's change is
	// therefore always queued before the next frame's write, and both are finished when the next update delivers them.
	FESQLProfile Profile;
	Profile.Id = TEXT("score");
	Profile.Limits.ReadTimeoutMs = NoClock;
	Profile.InitialSchema = TEXT("CREATE TABLE score(id INTEGER PRIMARY KEY, n INTEGER NOT NULL) STRICT; INSERT INTO score VALUES(1,0);")
		TEXT("CREATE TABLE loose(id INTEGER PRIMARY KEY, n INTEGER NOT NULL) STRICT; INSERT INTO loose VALUES(1,0);");
	Profile.Tracked = {TEXT("score")};
	for (const bool bTracked : {true, false})
	{
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
		const FString Table = bTracked ? TEXT("score") : TEXT("loose");
		if (!TestTrue(TEXT("Contract"), Session->LoadContract(TEXT("SELECT n FROM ") + Table + TEXT(" WHERE id=1"),
			TEXT(R"({"version":1,"mode":"read","id":"total","cardinality":"one","parameters":[],"columns":[{"id":"n","alias":"n","type":"int64"}]})")).IsSuccess())) return false;
		TArray<int64> Shown;
		bool bForward = true;
		auto Live = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), TEXT("total"), {}, {}, [&](FESQLResult Result)
		{
			if (!Result.IsSuccess()) return;
			const int64 Value = Result.Rows[0][0].IntegerValue;
			bForward &= Value == Result.Revision && (Shown.IsEmpty() || Value > Shown.Last());
			Shown.Add(Value);
		}, true);
		constexpr int32 Frames = 200;
		int32 Longest = 0, Since = 0;
		for (int32 Frame = 1; Frame <= Frames; ++Frame)
		{
			Session->Update();
			Session->Write(Command({TEXT("UPDATE ") + Table + TEXT(" SET n=n+1 WHERE id=1")}), {});
			const int32 Before = Shown.Num();
			// Delivers the refresh and the write in one publication, like the next frame does once the worker is done.
			if (!TestTrue(TEXT("Frame"), Session->Suspend(120.0).IsSuccess())) return false;
			Since = Shown.Num() > Before ? 0 : Since + 1;
			Longest = FMath::Max(Longest, Since);
		}
		const int32 During = Shown.Num();
		Pump(*Session);
		AddInfo(FString::Printf(TEXT("%s source: %d results in %d frames with one write each, %d frames without one"),
			bTracked ? TEXT("Tracked") : TEXT("Untracked"), During, Frames, Longest));
		TestTrue(FString::Printf(TEXT("A live query keeps answering while its table is written every frame (%d results, longest silence %d of %d frames)"),
			During, Longest, Frames), During >= Frames / 8 && Longest <= 8);
		TestTrue(TEXT("Results only move forward and end at the last commit"), bForward && Shown.Num() && Shown.Last() == Frames);
		Live.Reset();
		Session->Close();
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDeliveryBudgetTest, "UnrealExtendedSQL.Stress.Watch.DeliveryBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressDeliveryBudgetTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), OpenSlots(Session, 8, 2))) return false;
	FRandomStream Random(Seed());
	int32 Calls = 0, Answered = 0, Sent = 0, MostCalls = 0;
	int64 Shown = 0;
	bool bOrdered = true;
	Session->WatchRow(TEXT("slot"), IntKey(0), [&](int64, TConstArrayView<FESQLDelta> Changes)
	{
		++Calls;
		bOrdered &= Changes.Num() == 1 && Changes[0].Before[2].IntegerValue == Shown && Changes[0].After[2].IntegerValue > Shown;
		Shown = Changes[0].After[2].IntegerValue;
	});
	for (int32 Round = 0; Round < 40; ++Round)
	{
		const int32 Budget = Random.RandRange(1, 5);
		if (!TestTrue(TEXT("Set the budget"), Session->SetDeliveryBudget(Budget))) return false;
		for (int32 I = Random.RandRange(1, 12); I > 0; --I)
		{
			const int32 Ticket = ++Sent;
			// A read between two writes keeps them in separate worker groups.
			Session->Write(Command({TEXT("UPDATE slot SET n=n+1 WHERE id=0")}), [&, Ticket](FESQLResult Result)
			{
				bOrdered &= Result.IsSuccess() && ++Answered == Ticket && Shown >= Result.Revision;
			});
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT 1");
			Session->Read(Query, {});
		}
		FPlatformProcess::SleepNoStats(.001f);
		int32 Pending = Session->NumPending(), Updates = 0;
		if (!Pump(*Session, [&]
		{
			MostCalls = FMath::Max(MostCalls, Calls);
			bOrdered &= Pending - Session->NumPending() <= Budget;
			Pending = Session->NumPending();
			Calls = 0;
			++Updates;
		})) return TestTrue(TEXT("Drain"), false);
	}
	TestTrue(TEXT("Every answer in order, after its change was published, within the group budget"), bOrdered && Answered == Sent && Shown == Sent);
	TestEqual(TEXT("One call per watcher and update"), MostCalls, 1);
	Session->Close();
	return !HasAnyErrors();
}

namespace ESQL::ResidentStress
{
	/** Handlers that subscribe, unsubscribe, write, read, pump, suspend, close or drop the session while it dispatches. */
	class FReentrancyModel
	{
	public:
		enum class EEnd : uint8 { Close, CloseInWatcher, CloseInCompletion, DropInWatcher, DropInCompletion };
		explicit FReentrancyModel(int32 InSeed) : Number(InSeed), Random(InSeed) {}
		FString Failure;
		int64 Dispatched = 0, Actions = 0;

		bool Run(EEnd InEnd, int32 Rounds)
		{
			if (!OpenSlots(Session, 24, 4)) return Fail(TEXT("Open"));
			Session->OnClosed().AddLambda([this]{ ++Closed; });
			// The first handle sees the whole publication before anything else runs.
			Session->WatchAll([this](int64, TConstArrayView<FESQLDelta> Changes) { Begin(Changes); });
			for (int32 I = 0; I < 24; ++I) Add();
			for (int32 Round = 0; Round < Rounds; ++Round)
			{
				Quota = 6;
				const int32 Written = Random.RandRange(1, 3);
				for (int32 I = 0; I < Written; ++I) Write();
				if (!Pump(*Session, [this]{ Finish(); })) return Fail(TEXT("Never drained"));
				if (!Failure.IsEmpty()) return false;
			}
			End = InEnd;
			bEnding = true;
			for (int32 I = 0; I < 4; ++I) Write();
			if (End == EEnd::Close) Session->Close();
			else
			{
				// A handler may drop this last owner while Update is still on the stack.
				const double Deadline = FPlatformTime::Seconds() + 30;
				while (Session && Session->IsOpen())
				{
					Session->Update();
					FPlatformProcess::SleepNoStats(0);
					if (FPlatformTime::Seconds() > Deadline) return Fail(TEXT("Still open"));
				}
			}
			Finish();
			Session.Reset();
			if (Answered != Accepted) return Fail(FString::Printf(TEXT("%d of %d answers"), Answered, Accepted));
			if (Closed != 1) return Fail(FString::Printf(TEXT("Closed %d times"), Closed));
			return Failure.IsEmpty();
		}

	private:
		struct FWatch
		{
			int32 Kind = 0; // Row, list, table, everything.
			int64 Value = 0;
			int64 Handle = 0;
			bool bAlive = true;
			int32 Created = 0;
		};
		int32 Number, Dispatch = 0, Depth = 0, Closed = 0, Accepted = 0, Answered = 0;
		FRandomStream Random;
		TSharedPtr<FESQLSession> Session;
		TArray<TSharedPtr<FWatch>> Watches; // In handle order.
		TArray<TSharedPtr<FWatch>> Due;
		int32 NextDue = 0, Quota = 0;
		EEnd End = EEnd::Close;
		bool bEnding = false, bEnded = false, bInDispatch = false;

		bool Fail(const FString& Why)
		{
			if (Failure.IsEmpty()) Failure = FString::Printf(TEXT("Seed %d dispatch %d: %s"), Number, Dispatch, *Why);
			return false;
		}

		void Add()
		{
			if (!Session || !Session->IsOpen() || Watches.Num() > 400) return;
			auto Watch = MakeShared<FWatch>();
			Watch->Kind = Random.RandRange(0, 3);
			Watch->Value = Watch->Kind == 0 ? Random.RandRange(0, 27) : Random.RandRange(0, 4);
			Watch->Created = Dispatch;
			auto Handler = [this, Watch](int64, TConstArrayView<FESQLDelta> Changes){ Called(Watch, Changes); };
			Watch->Handle = Watch->Kind == 0 ? Session->WatchRow(TEXT("slot"), IntKey(Watch->Value), MoveTemp(Handler)) :
				Watch->Kind == 1 ? Session->WatchList(TEXT("slot"), TEXT("lane"), Int(Watch->Value), MoveTemp(Handler)) :
				Watch->Kind == 2 ? Session->WatchTable(Watch->Value % 2 ? TEXT("slot") : TEXT("other"), MoveTemp(Handler)) : Session->WatchAll(MoveTemp(Handler));
			if (!Watch->Handle || (!Watches.IsEmpty() && Watch->Handle <= Watches.Last()->Handle)) Fail(TEXT("Handles must grow"));
			Watches.Add(Watch);
		}

		void Remove()
		{
			if (!Session || Watches.IsEmpty()) return;
			auto& Watch = Watches[Random.RandRange(0, Watches.Num() - 1)];
			if (Session->Unwatch(Watch->Handle) != Watch->bAlive) Fail(TEXT("Unwatch disagrees"));
			Watch->bAlive = false;
			if (!bInDispatch) Watches.RemoveAll([](const auto& Item){ return !Item->bAlive; });
		}

		void Write()
		{
			if (!Session) return;
			const FString Row = FString::FromInt(Random.RandRange(0, 27));
			const FString Lane = FString::FromInt(Random.RandRange(0, 4));
			const FString Sql = Random.FRand() < .2f ? TEXT("INSERT OR REPLACE INTO slot VALUES(") + Row + TEXT(",") + Lane + TEXT(",0,0,'new')") :
				Random.FRand() < .2f ? TEXT("DELETE FROM slot WHERE id=") + Row :
				Random.FRand() < .3f ? FString(TEXT("UPDATE other SET n=n+1")) : TEXT("UPDATE slot SET n=n+1,lane=") + Lane + TEXT(" WHERE id%5=") + FString::FromInt(Random.RandRange(0, 4));
			const int64 Ticket = Session->Write(Command({Sql}), [this](FESQLResult Result)
			{
				if (Result.Status == EESQLStatus::Closed) return; // Refused inline, not accepted.
				++Answered;
				if (bInDispatch) CheckDue(nullptr);
				bInDispatch = false;
				Act(false);
			});
			Accepted += Ticket != 0;
		}

		bool Matches(const FWatch& Watch, TConstArrayView<FESQLDelta> Changes, int32& Count) const
		{
			Count = 0;
			for (const auto& Delta : Changes)
			{
				const bool bSlot = Delta.Table == TEXT("slot");
				const auto In = [&](const FRow& Row) { return !Row.IsEmpty() && Row[1].IntegerValue == Watch.Value; };
				Count += Watch.Kind == 3 || (Watch.Kind == 2 && bSlot == (Watch.Value % 2 != 0)) ||
					(Watch.Kind == 0 && bSlot && Delta.Key[0].IntegerValue == Watch.Value) || (Watch.Kind == 1 && bSlot && (In(Delta.Before) || In(Delta.After)));
			}
			return Count > 0;
		}

		void Begin(TConstArrayView<FESQLDelta> Changes)
		{
			if (bInDispatch) Fail(TEXT("Nested dispatch"));
			++Dispatch;
			bInDispatch = true;
			Due.Reset();
			NextDue = 0;
			Expected.Reset();
			for (const auto& Watch : Watches)
			{
				int32 Count = 0;
				if (Watch->bAlive && Matches(*Watch, Changes, Count)) { Due.Add(Watch); Expected.Add(Count); }
			}
			Act(true);
		}

		// Everything that was due before this handler has run or was removed first.
		void CheckDue(const FWatch* Current)
		{
			while (NextDue < Due.Num() && Due[NextDue].Get() != Current)
			{
				if (Due[NextDue]->bAlive) Fail(FString::Printf(TEXT("Handle %lld was due and never ran"), Due[NextDue]->Handle));
				++NextDue;
			}
		}

		void Called(const TSharedPtr<FWatch>& Watch, TConstArrayView<FESQLDelta> Changes)
		{
			++Dispatched;
			if (!Watch->bAlive) Fail(TEXT("Called after removal"));
			CheckDue(Watch.Get());
			if (NextDue >= Due.Num()) Fail(TEXT("Called without a matching change, twice or in the publication that it was added in"));
			else if (Expected[NextDue++] != Changes.Num()) Fail(TEXT("Wrong number of changes"));
			Act(true);
		}

		void Finish()
		{
			if (bInDispatch) CheckDue(nullptr);
			bInDispatch = false;
			Watches.RemoveAll([](const auto& Item){ return !Item->bAlive; });
		}

		void Act(bool bWatcher)
		{
			if (Depth) { Fail(TEXT("Handler inside a handler")); return; }
			TGuardValue<int32> Guard(Depth, 1);
			if (bEnding && !bEnded && ((bWatcher && (End == EEnd::CloseInWatcher || End == EEnd::DropInWatcher)) ||
				(!bWatcher && (End == EEnd::CloseInCompletion || End == EEnd::DropInCompletion))))
			{
				bEnded = true;
				if (!Session) return;
				if (End == EEnd::DropInWatcher || End == EEnd::DropInCompletion) Session.Reset();
				else Session->Close();
				return;
			}
			if (!Session) return;
			for (int32 I = Random.RandRange(0, 2); I > 0; --I)
			{
				++Actions;
				switch (Random.RandRange(0, 11))
				{
				case 0: case 1: case 2: Remove(); break;
				case 3: case 4: case 5: Add(); break;
				case 6: if (Quota-- > 0 && !bEnding) Write(); break;
				case 7: Session->Update(); break;
				case 8: if (Session->IsOpen() && Session->Suspend().Status != EESQLStatus::Busy) Fail(TEXT("Suspend inside a dispatch")); break;
				case 9: Session->SetHistoryCapacity(Random.RandRange(0, 64)); break;
				case 10: Session->SetDeliveryBudget(Random.RandRange(0, 2)); break;
				default: Session->GetHistory(8); Session->Cancel(Random.RandRange(1, 1000000)); break;
				}
			}
		}
		TArray<int32> Expected;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReentrancyTest, "UnrealExtendedSQL.Stress.Watch.Reentrancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressReentrancyTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	int64 Dispatched = 0, Actions = 0;
	const int32 First = Seed(), Runs = 40 * Scale();
	for (int32 I = 0; I < Runs; ++I)
	{
		FReentrancyModel Model(First + I);
		const bool bPassed = Model.Run(FReentrancyModel::EEnd(I % 5), 40);
		Dispatched += Model.Dispatched;
		Actions += Model.Actions;
		if (!bPassed) { AddError(Model.Failure); return false; }
	}
	AddInfo(FString::Printf(TEXT("%d sessions from seed %d: %lld watcher calls, %lld actions inside handlers"), Runs, First, Dispatched, Actions));
	return TestTrue(TEXT("Handlers did real work"), Dispatched > Runs * 100 && Actions > Runs * 100);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressOwningHandlersTest, "UnrealExtendedSQL.Stress.Watch.OwningHandlers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressOwningHandlersTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A view that its own handlers keep alive and that unsubscribes in its destructor. The last handler to go, whether it is
	// removed or released by Close, destroys the view, which then calls back into the session.
	struct FView
	{
		TWeakPtr<FESQLSession> Session;
		TArray<int64> Handles;
		int32* Alive;
		~FView()
		{
			if (const auto Active = Session.Pin())
				for (const int64 Handle : Handles) Active->Unwatch(Handle);
			--*Alive;
		}
	};
	for (int32 Round = 0; Round < 8; ++Round)
	{
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open"), OpenSlots(Session, 16, 4))) return false;
		int32 Alive = 0, Calls = 0;
		TArray<int64> First;
		for (int32 I = 0; I < 64; ++I)
		{
			auto View = MakeShared<FView>();
			View->Session = Session;
			View->Alive = &++Alive;
			const auto Handler = [View, &Calls](int64, TConstArrayView<FESQLDelta>) { ++Calls; };
			View->Handles.Add(Session->WatchRow(TEXT("slot"), IntKey(I % 16), Handler));
			View->Handles.Add(Session->WatchList(TEXT("slot"), TEXT("lane"), Int(I % 4), Handler));
			View->Handles.Add(Session->WatchTable(TEXT("slot"), Handler));
			View->Handles.Add(Session->WatchAll(Handler));
			// Half of the views lose their last handler to Unwatch, the others to Close.
			if (I % 2) First.Append(View->Handles);
		}
		Session->Write(Command({TEXT("UPDATE slot SET n=n+1")}), {});
		TestTrue(TEXT("Publish"), Pump(*Session) && Calls == 256);
		for (const int64 Handle : First) TestTrue(TEXT("Unsubscribe"), Session->Unwatch(Handle) || Alive < 64);
		TestEqual(TEXT("Half of the views are gone"), Alive, 32);
		Session->Close();
		TestEqual(TEXT("Close releases the others"), Alive, 0);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDroppedSessionTest, "UnrealExtendedSQL.Stress.Watch.CollectorDropsSession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressDroppedSessionTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A collector that ends the game drops the last owner of the session in the middle of the copy that asked for it.
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), OpenSlots(Session, 16, 4))) return false;
	const FString Path = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Collector-") + FGuid::NewGuid().ToString() + TEXT(".db"));
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*Path, false, false, true); };
	int32 Answers = 0, Owners = 0;
	bool bCopied = false;
	Session->Write(Command({TEXT("UPDATE slot SET n=1")}), [&](FESQLResult Result){ Answers += Result.IsSuccess(); });
	Session->OnCollect().AddLambda([&](FESQLCommand&)
	{
		if (!Session) return;
		// Without an owner of its own the call would go on in a destroyed session. Only drop it when that is safe.
		Owners = Session.GetSharedReferenceCount();
		if (Owners > 1) Session.Reset();
	});
	Session->CopyTo(Path, [&](FESQLResult Result){ ++Answers; bCopied = Result.IsSuccess(); });
	TestTrue(FString::Printf(TEXT("The copy owns the session that it uses (%d owners)"), Owners), Owners > 1);
	if (Session) Session->Close();
	return TestTrue(TEXT("Both requests are answered and the copy is complete"), Answers == 2 && bCopied && FPaths::FileExists(Path));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressStoreDispatchTest, "UnrealExtendedSQL.Stress.Watch.StoreDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressStoreDispatchTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// The store of an authority and the prepared image of a guest dispatch by different code. Both must match plain counting.
	const int32 First = Seed();
	int64 Calls = 0;
	for (int32 Run = 0; Run < 60 * Scale(); ++Run)
	{
		const bool bReplica = Run % 2 != 0;
		FRandomStream Random(First + Run);
		ESQL::Resident::FStore Store;
		const TArray<FString> Names = {TEXT("alpha"), TEXT("beta")};
		TArray<FESQLTableImage> Images;
		TArray<FESQLResidentSpec> Specs;
		TArray<TMap<int64, FRow>> Rows;
		Rows.SetNum(2);
		for (int32 T = 0; T < 2; ++T)
		{
			Specs.Add({Names[T], bReplica ? TArray<FString>() : TArray<FString>{TEXT("lane")}, false});
			auto& Image = Images.AddDefaulted_GetRef();
			Image.Table = Names[T];
			Image.Columns = {TEXT("id"), TEXT("lane")};
			Image.Keys = {TEXT("id")};
			for (int64 Id = 0; Id < 40; ++Id)
			{
				Rows[T].Add(Id, {Int(Id), Int(Id % 5)});
				Image.Rows.Add(Rows[T][Id]);
			}
		}
		Store.Open(Specs, Images, bReplica);
		struct FWatch { int64 Handle; int32 Kind, Table; int64 Value; };
		TArray<FWatch> Watches;
		TArray<TPair<int64, FString>> Seen;
		const auto Spell = [&](TConstArrayView<FESQLDelta> Changes)
		{
			TArray<FString> Parts;
			for (const auto& Delta : Changes) Parts.Add(Delta.Table + Exact(Delta.Key) + Exact(Delta.Before) + TEXT(">") + Exact(Delta.After));
			Parts.Sort();
			return FString::Join(Parts, TEXT("|"));
		};
		for (int32 Round = 1; Round <= 40; ++Round)
		{
			for (int32 I = Random.RandRange(0, 12); I > 0; --I)
			{
				if (Watches.Num() > 60 || (Watches.Num() && Random.FRand() < .4f))
				{
					const int32 Index = Random.RandRange(0, Watches.Num() - 1);
					if (!Store.Unwatch(Watches[Index].Handle) || Store.Unwatch(Watches[Index].Handle)) return TestTrue(TEXT("Unwatch exactly once"), false);
					Watches.RemoveAt(Index);
					continue;
				}
				FWatch Watch{0, Random.RandRange(0, bReplica ? 2 : 3), Random.RandRange(0, 1), Random.RandRange(0, 45)};
				if (Watch.Kind == 3) Watch.Value %= 6;
				auto Slot = MakeShared<int64>(0);
				Watch.Handle = Store.Watch(Watch.Kind == 0 ? FString() : Names[Watch.Table], Watch.Kind >= 2 ? IntKey(Watch.Value) : FESQLKey(),
					Watch.Kind == 3 ? TEXT("lane") : TEXT(""), [&, Slot](int64, TConstArrayView<FESQLDelta> Changes) { Seen.Emplace(*Slot, Spell(Changes)); });
				*Slot = Watch.Handle;
				if (!Watch.Handle) return TestTrue(TEXT("Watch"), false);
				Watches.Add(Watch);
			}
			TArray<FESQLDelta> Changes;
			for (int32 T = 0; T < 2; ++T)
			{
				if (Random.FRand() < .3f) continue;
				TSet<int64> Used;
				for (int32 I = Random.RandRange(1, 10); I > 0; --I)
				{
					const int64 Id = Random.RandRange(0, 45);
					if (Used.Contains(Id)) continue;
					Used.Add(Id);
					const FRow Before = Rows[T].FindRef(Id);
					FRow After;
					if (Before.IsEmpty() || Random.FRand() < .8f) After = {Int(Id), Int(Before.IsEmpty() ? Random.RandRange(0, 5) : (Before[1].IntegerValue + Random.RandRange(1, 5)) % 6)};
					Changes.Add({Names[T], {Int(Id)}, Before, After, ESQLChangedColumns(Before, After)});
					if (After.IsEmpty()) Rows[T].Remove(Id);
					else Rows[T].Add(Id, After);
				}
			}
			TArray<TPair<int64, FString>> Expected;
			for (const auto& Watch : Watches)
			{
				TArray<FESQLDelta> Selected;
				for (auto Delta : Changes)
				{
					if (Watch.Kind != 0 && Delta.Table != Names[Watch.Table]) continue;
					if (Watch.Kind == 2 && Delta.Key[0].IntegerValue != Watch.Value) continue;
					if (Watch.Kind == 3)
					{
						if (!Delta.Before.IsEmpty() && Delta.Before[1].IntegerValue != Watch.Value) Delta.Before.Reset();
						if (!Delta.After.IsEmpty() && Delta.After[1].IntegerValue != Watch.Value) Delta.After.Reset();
						if (Delta.Before.IsEmpty() && Delta.After.IsEmpty()) continue;
					}
					Selected.Add(Delta);
				}
				if (!Selected.IsEmpty()) Expected.Emplace(Watch.Handle, Spell(Selected));
			}
			Expected.Sort([](const auto& A, const auto& B){ return A.Key < B.Key; });
			Seen.Reset();
			if (bReplica)
			{
				if (Changes.IsEmpty()) continue;
				ESQL::Resident::FReplicaImage Image;
				Image.Prior = Store.Snapshot();
				Image.Build(MoveTemp(Changes));
				Store.PublishReplica(Round, Image);
			}
			else Store.Publish(Round, MoveTemp(Changes));
			Calls += Seen.Num();
			bool bRows = true;
			for (int32 T = 0; T < 2; ++T)
				for (int64 Id = 0; Id <= 45; ++Id)
				{
					const FRow* Stored = Store.Find(Names[T], IntKey(Id));
					const FRow* Wanted = Rows[T].Find(Id);
					bRows &= Wanted ? Stored && *Stored == *Wanted : !Stored;
				}
			if (!bRows || Seen != Expected)
				return TestTrue(FString::Printf(TEXT("Seed %d round %d, %s: %d calls instead of %d, rows %s"), First + Run, Round,
					bReplica ? TEXT("replica") : TEXT("authority"), Seen.Num(), Expected.Num(), bRows ? TEXT("equal") : TEXT("differ")), false);
		}
	}
	AddInfo(FString::Printf(TEXT("%lld matching calls"), Calls));
	return TestTrue(TEXT("Both dispatchers ran"), Calls > 1000);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLostContextTest, "UnrealExtendedSQL.Stress.Watch.LostContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressLostContextTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("context");
	Profile.Limits.ReadTimeoutMs = NoClock;
	Profile.InitialSchema = TEXT("CREATE TABLE slot(id INTEGER PRIMARY KEY, n INTEGER) STRICT; INSERT INTO slot VALUES(1,0);");
	Profile.Resident = {{TEXT("slot"), {}, false}};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	if (!TestTrue(TEXT("Contract"), Session->LoadContract(TEXT("SELECT n FROM slot WHERE id=1"),
		TEXT(R"({"version":1,"mode":"read","id":"total","cardinality":"one","parameters":[],"columns":[{"id":"n","alias":"n","type":"int64"}]})")).IsSuccess())) return false;
	// The session has room for a fixed number of watchers. Those that remain after their owners are gone leave less of it.
	const auto Free = [&]()
	{
		TArray<int64> Handles;
		while (const int64 Handle = Session->WatchTable(TEXT("slot"), [](int64, TConstArrayView<FESQLDelta>){})) Handles.Add(Handle);
		for (const int64 Handle : Handles) Session->Unwatch(Handle);
		return Handles.Num();
	};
	const int32 Room = Free();
	TestEqual(TEXT("Documented number of watchers"), Room, 4096);
	TArray<TWeakObjectPtr<AActor>> Actors;
	TArray<TWeakObjectPtr<UESQLWatchAction>> Nodes;
	for (int32 I = 0; I < 200; ++I)
	{
		AActor* Actor = Game.GetWorld()->SpawnActor<AActor>();
		Actors.Add(Actor);
		UESQLWatchAction* Node = I % 4 == 0 ? static_cast<UESQLWatchAction*>(UESQLWatchQuery::WatchNamed(Actor, Profile.Id, TEXT("total"), {}, {TEXT("slot")})) :
			I % 4 == 1 ? UESQLWatch::WatchAll(Actor, Profile.Id) : I % 4 == 2 ? UESQLWatch::WatchTable(Actor, Profile.Id, TEXT("slot")) :
			UESQLWatch::WatchRow(Actor, Profile.Id, TEXT("slot"), IntKey(1));
		Node->Activate();
		Nodes.Add(Node);
		if (I % 32 == 31) Pump(*Session);
	}
	TestEqual(TEXT("Every node watches"), Free(), Room - 200);
	// Half of the owners disappear like the actors of a level that was left. The others are cancelled by hand.
	for (int32 I = 0; I < 200; ++I)
		if (I / 4 % 2) Actors[I]->Destroy();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestEqual(TEXT("A collection ends the nodes of destroyed owners"), Free(), Room - 100);
	for (const auto& Node : Nodes)
		if (Node.IsValid()) Node->Cancel();
	TestEqual(TEXT("Cancelled nodes leave nothing"), Free(), Room);
	Session->Write(Command({TEXT("UPDATE slot SET n=1")}), {});
	TestTrue(TEXT("Publish without them"), Pump(*Session));
	Owner->CloseSession(Profile.Id);
	return !HasAnyErrors();
}

#endif
