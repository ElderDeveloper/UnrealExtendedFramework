// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLEvents.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLCounter.h"
#include "ESQLSubsystem.h"
#include "ESQLWrites.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Testing/EFTestHelpers.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "Misc/ScopeExit.h"
#endif

// Event readers and counters under a full queue, a suspend, heavy pages, restarts and random histories with rollbacks.
// Pass -ESQLSeed= and -ESQLScale= for other or longer histories.
namespace ESQL::StressEvents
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
		TArray<FString> Files;

		explicit FRig(const TCHAR* Id)
		{
			Profile.Id = Id;
			Profile.InitialSchema = UESQLConsumeEvents::SQLLedgerSchema() + UESQLCountEvents::SQLCounterSchema() +
				TEXT("CREATE TABLE events(id INTEGER PRIMARY KEY AUTOINCREMENT,kind TEXT NOT NULL,n INTEGER NOT NULL) STRICT;")
				TEXT("CREATE TABLE tally(reader TEXT PRIMARY KEY,seen INTEGER NOT NULL CHECK(seen>=0),total INTEGER NOT NULL) STRICT;")
				TEXT("CREATE TABLE busy(id INTEGER PRIMARY KEY,n INTEGER NOT NULL) STRICT;INSERT INTO busy VALUES(1,0);");
			Profile.Resident = {{TEXT("sql_event_counters"), {}, false}};
		}

		~FRig()
		{
			if (Session) Game.GetSubsystem<UESQLSubsystem>()->CloseSession(Profile.Id);
			for (const FString& File : Files) IFileManager::Get().Delete(*File);
		}

		bool Open()
		{
			return Game.GetSubsystem<UESQLSubsystem>()->OpenSession(Profile, Session).IsSuccess() &&
				Session->LoadContract(TEXT("INSERT INTO tally VALUES(:reader,:seen,:total) ON CONFLICT(reader) DO UPDATE SET ")
					TEXT("seen=seen+excluded.seen,total=total+excluded.total"),
					TEXT(R"({"id":"tally","mode":"write","version":1,"expect_rows":[1],"parameters":[
						{"id":"arg_1","name":"reader","type":"text"},{"id":"arg_2","name":"seen","type":"int64"},
						{"id":"arg_3","name":"total","type":"int64"}]})")).IsSuccess();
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

		int64 Sql(const FString& Text, FESQLSession::FCallback Reply = {})
		{
			FESQLCommand Command;
			Command.Statements.AddDefaulted_GetRef().Sql = Text;
			return Session->Write(MoveTemp(Command), Reply ? MoveTemp(Reply) : [](FESQLResult){});
		}

		int64 Touch(FESQLSession::FCallback Reply = {}) { return Sql(TEXT("UPDATE busy SET n=n+1 WHERE id=1"), MoveTemp(Reply)); }

		TArray<TArray<FESQLValue>> Query(const FString& Text)
		{
			auto Rows = MakeShared<TArray<TArray<FESQLValue>>>();
			FESQLStatement Statement;
			Statement.Sql = Text;
			Session->Read(MoveTemp(Statement), [Rows](FESQLResult R){ *Rows = MoveTemp(R.Rows); });
			Drain();
			return *Rows;
		}

		bool Copy(FString& Path)
		{
			Path = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressEvents-") + FGuid::NewGuid().ToString() + TEXT(".db"));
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

	static FString Append(int32 Count)
	{
		return FString::Printf(TEXT("WITH RECURSIVE i(k) AS (VALUES(1) UNION ALL SELECT k+1 FROM i WHERE k<%d) ")
			TEXT("INSERT INTO events(kind,n) SELECT 'kill',1 FROM i"), Count);
	}
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReaderMessageTest, "UnrealExtendedSQL.Stress.Events.Messages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLReaderMessageTest::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	FRig Rig(TEXT("events_messages"));
	Rig.Profile.InitialSchema += Append(4) + TEXT(";");
	auto* Bus = Rig.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	const auto Ready = FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL.Ready"));
	const auto Closed = FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL.Closed"));
	TArray<FGameplayTag> Sessions;
	auto Observer = Bus->RegisterListener<FESQLSessionEvent>(FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL")),
		[&](FGameplayTag Channel, const FESQLSessionEvent& Event)
		{
			if (Event.ProfileId == Rig.Profile.Id) Sessions.Add(Channel);
		}, EEFMessageMatch::PartialMatch);
	ON_SCOPE_EXIT { Observer.Unregister(); };
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	FESQLEventOptions Options;
	Options.Table = TEXT("events");
	Options.Reader = TEXT("messages");
	Options.PageSize = 2;
	Options.bManualConfirmation = true;
	TArray<int64> Pages;
	const auto Subscribe = [&]()
	{
		return FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
			[&](int64 Last, const TArray<FESQLRecord>&) { Pages.Add(Last); },
			[this](FESQLResult Error) { AddError(Error.Message); });
	};
	auto Reader = Subscribe();
	if (!Reader || !Rig.Drain() || Pages != TArray<int64>{2}) return false;
	if (!TestTrue(TEXT("Only explicit confirmation releases page two"), Reader->Confirm(2) && Rig.Drain() &&
		Pages == TArray<int64>{2,4})) return false;
	FString Image;
	if (!Rig.Copy(Image)) return false;
	Reader->Stop();
	if (!Rig.Reopen(Image)) return false;
	Reader = Subscribe();
	if (!TestTrue(TEXT("Ready and Closed neither replay confirmed work nor confirm the pending page"),
		Reader && Rig.Drain() && Pages == TArray<int64>{2,4,4})) return false;
	TestTrue(TEXT("Only one pair of lifecycle publications on reopen"), Sessions == TArray<FGameplayTag>{Ready, Closed, Ready});
	TestTrue(TEXT("The pending page can still be confirmed"), Reader->Confirm(4) && Rig.Drain());
	Reader->Stop();
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEventsFull, "UnrealExtendedSQL.Stress.Events.FullQueue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEventsFull::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	FRig Rig(TEXT("events_full"));
	Rig.Profile.InitialSchema += Append(256) + TEXT(";");
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	FESQLEventOptions Options;
	Options.Table = TEXT("events");
	Options.Reader = TEXT("rewards");
	Options.PageSize = 128;
	TMap<int64, int32> Paid;
	FString Failure;
	// The handler pays one reward per event. A page of them leaves no room for the reader's own confirmation.
	const auto Subscribe = [&]()
	{
		return FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
			[&](int64, const TArray<FESQLRecord>& Records)
			{
				for (const auto& Record : Records)
					Rig.Touch([&Paid, Id = Record.Values[0].IntegerValue](FESQLResult R){ if (R.IsSuccess()) ++Paid.FindOrAdd(Id); });
			},
			[&](FESQLResult R){ Failure = R.Message; });
	};
	auto Reader = Subscribe();
	Rig.Drain();
	if (!Reader || !Reader->IsActive()) Reader = Subscribe(); // As the documentation asks after a failure.
	Rig.Drain();
	int32 Twice = 0;
	for (const auto& Pair : Paid) Twice += Pair.Value > 1;
	TestEqual(TEXT("No event is paid twice"), Twice, 0);
	TestEqual(TEXT("Every event is paid"), Paid.Num(), 256);
	TestTrue(TEXT("The reader never failed. ") + Failure, Failure.IsEmpty());

	// Many systems start together while the queue is already full.
	FESQLCounterOptions Counter;
	Counter.Events.Table = TEXT("events");
	TArray<UESQLCountEvents*> Counters;
	while (Rig.Touch()) {}
	for (int32 I = 0; I < 200; ++I)
	{
		Counter.Events.Reader = FString::Printf(TEXT("quest_%d"), I);
		Counters.Add(UESQLCountEvents::CountEvents(Rig.Game.Get(), Rig.Profile.Id, Counter));
		Counters.Last()->Activate();
	}
	Rig.Drain();
	Rig.Sql(Append(1));
	Rig.Drain();
	int32 Right = 0;
	for (const auto* Item : Counters) Right += !Item->IsFinished() && Item->GetSQLCounterTotal() == 257;
	TestEqual(TEXT("Every counter registers and counts"), Right, 200);
	for (auto* Item : Counters) Item->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEventsSuspend, "UnrealExtendedSQL.Stress.Events.Suspend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEventsSuspend::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	FRig Rig(TEXT("events_suspend"));
	Rig.Profile.InitialSchema += Append(50) + TEXT(";");
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	FESQLEventOptions Options;
	Options.Table = TEXT("events");
	Options.Reader = TEXT("rewards");
	Options.PageSize = 4;
	int32 Delivered = 0;
	FString Failure;
	const auto Reader = FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
		[&](int64, const TArray<FESQLRecord>& Records){ Delivered += Records.Num(); }, [&](FESQLResult R){ Failure = R.Message; });
	FESQLCounterOptions Counter;
	Counter.Events.Table = TEXT("events");
	Counter.Events.Reader = TEXT("kills");
	auto* Kills = UESQLCountEvents::CountEvents(Rig.Game.Get(), Rig.Profile.Id, Counter);
	Kills->Activate();
	// The platform suspends the game again and again, each time with a request on the worker.
	for (int32 I = 0; I < 60; ++I)
	{
		Rig.Session->Update();
		if (!TestTrue(TEXT("Suspend"), Rig.Session->Suspend().IsSuccess())) return false;
	}
	Rig.Drain();
	TestTrue(TEXT("The reader survives. ") + Failure, Reader && Reader->IsActive());
	TestEqual(TEXT("Every event arrives once"), Delivered, 50);
	TestTrue(TEXT("The counter survives"), !Kills->IsFinished() && Kills->GetSQLCounterTotal() == 50);
	Kills->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEventsHeavy, "UnrealExtendedSQL.Stress.Events.HeavyPages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEventsHeavy::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	// Rows too large for one result, and a read budget that a full page exceeds as it would on a slow disk.
	for (const bool bLarge : {true, false})
	{
		FRig Rig(TEXT("events_heavy"));
		if (bLarge) Rig.Profile.Limits.MaxResultBytes = 1024 * 1024;
		else Rig.Profile.Limits.MaxReadSteps = 200;
		Rig.Profile.InitialSchema += FString::Printf(TEXT("CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT,body TEXT NOT NULL) STRICT;")
			TEXT("WITH RECURSIVE i(k) AS (VALUES(1) UNION ALL SELECT k+1 FROM i WHERE k<100) ")
			TEXT("INSERT INTO history(body) SELECT hex(zeroblob(%d)) FROM i;"), bLarge ? 50000 : 5);
		if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
		FESQLEventOptions Options;
		Options.Table = TEXT("history");
		Options.Reader = TEXT("archive");
		Options.PageSize = 64;
		TArray<int64> Ids;
		FString Failure;
		const auto Reader = FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
			[&](int64, const TArray<FESQLRecord>& Records){ for (const auto& Record : Records) Ids.Add(Record.Values[0].IntegerValue); },
			[&](FESQLResult R){ Failure = FString::Printf(TEXT("%d %s"), int32(R.Status), *R.Message); });
		Rig.Drain();
		bool bOrder = Ids.Num() == 100;
		for (int32 I = 0; bOrder && I < 100; ++I) bOrder = Ids[I] == I + 1;
		TestTrue(FString::Printf(TEXT("%s: %d of 100 events in order. %s"), bLarge ? TEXT("Large rows") : TEXT("Slow reads"), Ids.Num(), *Failure),
			bOrder && Reader && Reader->IsActive());
	}

	// An event that never fits ends the reader with the reason, after everything before it.
	FRig Rig(TEXT("events_stuck"));
	Rig.Profile.Limits.MaxResultBytes = 64 * 1024;
	Rig.Profile.InitialSchema += TEXT("CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT,body TEXT NOT NULL) STRICT;")
		TEXT("INSERT INTO history(body) VALUES('a'),('b'),('c'),(hex(zeroblob(50000))),('e');");
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	FESQLEventOptions Options;
	Options.Table = TEXT("history");
	Options.Reader = TEXT("archive");
	int64 Last = 0;
	FString Failure;
	const auto Reader = FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
		[&](int64 Through, const TArray<FESQLRecord>&){ Last = Through; }, [&](FESQLResult R){ Failure = R.Message; });
	Rig.Drain();
	TestTrue(FString::Printf(TEXT("Stopped after event %lld with '%s'"), Last, *Failure), Last == 3 && !Failure.IsEmpty() && Reader && !Reader->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEventsRestart, "UnrealExtendedSQL.Stress.Events.CounterRestart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEventsRestart::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	FRig Rig(TEXT("events_restart"));
	Rig.Profile.InitialSchema += Append(3) + TEXT(";");
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	FESQLCounterOptions Options;
	Options.Events.Table = TEXT("events");
	Options.Events.Reader = TEXT("kills");
	Options.Milestones = {2, 4};
	TArray<int64> Reached;
	const auto Start = [&]()
	{
		auto* Counter = UESQLCountEvents::CountEvents(Rig.Game.Get(), Rig.Profile.Id, Options);
		Counter->OnTotal.AddLambda([&](int64, int64 Threshold){ if (Threshold) Reached.Add(Threshold); });
		Counter->Activate();
		return Counter;
	};
	Rig.Session->SetProfiling(true);
	auto* First = Start();
	// The registration and the page have replied, so the confirmation is on its way when the owning widget is rebuilt.
	while (Rig.Session->GetTraceSample().Completed < 2)
	{
		Rig.Session->Update();
		FPlatformProcess::SleepNoStats(0);
	}
	TestEqual(TEXT("Not confirmed yet"), First->GetSQLCounterTotal(), int64(0));
	First->Cancel();
	auto* Second = Start();
	Rig.Drain();
	TestTrue(TEXT("The successor sees the stored total"), !Second->IsFinished() && Second->GetSQLCounterTotal() == 3);
	TestTrue(TEXT("The crossed milestone is reported once"), Reached == TArray<int64>{2});
	Rig.Sql(Append(1));
	Rig.Drain();
	TestTrue(TEXT("Counting goes on"), !Second->IsFinished() && Second->GetSQLCounterTotal() == 4 && Reached == TArray<int64>({2, 4}));
	Second->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEventsIdle, "UnrealExtendedSQL.Stress.Events.IdleReaders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEventsIdle::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	FRig Rig(TEXT("events_idle"));
	Rig.Profile.Tracked = {TEXT("events")};
	if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
	TArray<TSharedPtr<FESQLEventConsumer>> Readers;
	int32 Delivered = 0;
	for (int32 I = 0; I < 50; ++I)
	{
		FESQLEventOptions Options;
		Options.Table = TEXT("events");
		Options.Reader = FString::Printf(TEXT("reader_%d"), I);
		Readers.Add(FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
			[&](int64, const TArray<FESQLRecord>& Records){ Delivered += Records.Num(); }, [](FESQLResult){}));
	}
	Rig.Drain();
	Rig.Session->SetProfiling(true);
	for (int32 I = 0; I < 40; ++I)
	{
		Rig.Touch();
		Rig.Drain();
	}
	TestEqual(TEXT("40 commits to another table cost 40 requests, not one per reader"), Rig.Session->GetTraceSample().Completed, int64(40));
	Rig.Sql(Append(1));
	Rig.Drain();
	TestEqual(TEXT("A new event still reaches every reader"), Delivered, 50);
	return true;
}

namespace ESQL::StressEvents
{
	struct FFact { int64 Id = 0; FString Kind; int64 N = 0; };

	struct FReader
	{
		FString Name;
		TArray<FString> Kinds;
		bool bManual = false;
		TSharedPtr<FESQLEventConsumer> Handle;
		/** Last is the newest scanned event, Sure the newest confirmed one. A restart resumes at one of the two. */
		int64 Last = 0, Sure = 0, Page = 0;
		int64 PageRows = 0, PageSum = 0;
		bool bRestarted = false, bEnding = false;

		bool Accepts(const FFact& Fact) const { return Kinds.IsEmpty() || Kinds.Contains(Fact.Kind); }
	};

	struct FCounter
	{
		FString Name, Kind;
		bool bSum = false;
		UESQLCountEvents* Node = nullptr;
		TArray<int64> Fired;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEventsModel, "UnrealExtendedSQL.Stress.Events.RandomHistories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressEventsModel::RunTest(const FString&)
{
	using namespace ESQL::StressEvents;
	const int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Scale = Argument(TEXT("ESQLScale="), 1);
	const TArray<FString> Kinds = {TEXT("kill"), TEXT("loot"), TEXT("trade")};
	const TArray<int64> Milestones = {1, 7, 25, 60, 61, 200, 450, 1000};
	int32 Pages = 0;
	int64 Appended = 0;
	for (int32 History = 0; History < 6; ++History)
	{
		// A seed repeats the same operations. How far the worker is at each of them still varies.
		FRandomStream Random(Seed + History);
		FRig Rig(TEXT("events_model"));
		if (History % 2) Rig.Profile.Tracked = {TEXT("events")};
		if (!TestTrue(TEXT("Open"), Rig.Open())) return false;
		TArray<FFact> Facts;
		TArray<FReader> Readers;
		for (int32 I = 0; I < 4; ++I)
		{
			auto& Reader = Readers.AddDefaulted_GetRef();
			Reader.Name = FString::Printf(TEXT("reader_%d"), I);
			Reader.bManual = I >= 2;
			if (I % 2) Reader.Kinds = {TEXT("loot"), TEXT("trade")};
		}
		TArray<FCounter> Counters = {{TEXT("all"), {}, false}, {TEXT("kills"), TEXT("kill"), false}, {TEXT("value"), TEXT("loot"), true}};
		int32 Step = 0;
		FString Last = TEXT("start"), Problem;
		const auto Where = [&]{ return FString::Printf(TEXT("Seed %d, step %d after %s: "), Seed + History, Step, *Last); };
		const auto Note = [&](const FString& Text){ if (Problem.IsEmpty()) Problem = Where() + Text; };

		const auto Matches = [&](const FReader& Reader, int64 From, int64 Through, const TArray<FESQLRecord>& Records)
		{
			int32 Index = 0;
			for (const auto& Fact : Facts)
			{
				if (Fact.Id <= From || Fact.Id > Through || !Reader.Accepts(Fact)) continue;
				if (!Records.IsValidIndex(Index) || Records[Index].Values[0].IntegerValue != Fact.Id ||
					Records[Index].Values[1].TextValue != Fact.Kind || Records[Index].Values[2].IntegerValue != Fact.N) return false;
				++Index;
			}
			return Index == Records.Num();
		};
		const auto Subscribe = [&](int32 Which)
		{
			auto& Reader = Readers[Which];
			FESQLEventOptions Options;
			Options.Table = TEXT("events");
			Options.TypeColumn = TEXT("kind");
			Options.Reader = Reader.Name;
			Options.Types = Reader.Kinds;
			Options.PageSize = 1 + (Step * 5 + Which) % 12;
			Options.bManualConfirmation = Reader.bManual;
			Reader.Page = 0;
			Reader.bEnding = false;
			Reader.Handle = FESQLEventConsumer::Subscribe(Rig.Session.ToSharedRef(), Options,
				[&, Which](int64 Through, const TArray<FESQLRecord>& Records)
				{
					auto& R = Readers[Which];
					++Pages;
					// Only a restart can go back, and then only to the last confirmation.
					int64 From = R.Last;
					if (R.bRestarted && !Matches(R, From, Through, Records)) From = R.Sure;
					if (Through <= From || !Matches(R, From, Through, Records))
						Note(FString::Printf(TEXT("%s got %d events through %lld, expected the ones after %lld"), *R.Name, Records.Num(), Through, From));
					R.bRestarted = false;
					R.Sure = FMath::Max(R.Sure, From); // The page shows where the stored cursor stands.
					R.Last = Through;
					R.Page = R.bManual ? Through : 0;
					R.PageRows = Records.Num();
					R.PageSum = 0;
					for (const auto& Record : Records) R.PageSum += Record.Values[2].IntegerValue;
				},
				[&, Which](FESQLResult Result)
				{
					if (!Readers[Which].bEnding) Note(Readers[Which].Name + TEXT(" ended: ") + Result.Message);
				},
				[&, Which](int64 Through)
				{
					auto& R = Readers[Which];
					if (Through <= R.Sure) Note(R.Name + TEXT(" confirmed an old page"));
					R.Last = FMath::Max(R.Last, Through);
					R.Sure = Through;
				});
			if (!Reader.Handle) Note(Reader.Name + TEXT(" could not subscribe"));
		};
		const auto Count = [&](int32 Which)
		{
			FESQLCounterOptions Options;
			Options.Events.Table = TEXT("events");
			Options.Events.Reader = Counters[Which].Name;
			Options.Events.PageSize = 1 + (Step * 7 + Which) % 12;
			Options.Milestones = Milestones;
			if (!Counters[Which].Kind.IsEmpty())
			{
				Options.SubjectColumn = TEXT("kind");
				Options.Subject = FESQLValue::Text(Counters[Which].Kind);
			}
			if (Counters[Which].bSum) Options.AmountColumn = TEXT("n");
			auto* Node = UESQLCountEvents::CountEvents(Rig.Game.Get(), Rig.Profile.Id, Options);
			Node->OnTotal.AddLambda([&, Which](int64, int64 Threshold){ if (Threshold) Counters[Which].Fired.Add(Threshold); });
			Counters[Which].Node = Node;
			Node->Activate();
		};
		const auto Confirm = [&](FReader& Reader, bool bSpoil)
		{
			if (!Reader.Page || !Reader.Handle || !Reader.Handle->IsActive()) return;
			FESQLNamedCommand Call;
			Call.Command = TEXT("tally");
			Call.Inputs.Add(TEXT("reader"), FESQLValue::Text(Reader.Name));
			Call.Inputs.Add(TEXT("seen"), FESQLValue::Integer(bSpoil ? -1000000 : Reader.PageRows));
			Call.Inputs.Add(TEXT("total"), FESQLValue::Integer(Reader.PageSum));
			Reader.bEnding = bSpoil;
			if (!Reader.Handle->Confirm(Reader.Page, {Call})) Note(Reader.Name + TEXT(" refused a confirmation"));
			Reader.Page = 0;
		};
		const auto Check = [&]()
		{
			if (!Rig.Drain()) Note(TEXT("the queue never emptied"));
			TMap<FString, int64> Handled;
			for (const auto& Row : Rig.Query(TEXT("SELECT reader,handled FROM esql_cursor WHERE log='events'"))) Handled.Add(Row[0].TextValue, Row[1].IntegerValue);
			TMap<FString, TPair<int64, int64>> Tallies;
			for (const auto& Row : Rig.Query(TEXT("SELECT reader,seen,total FROM tally"))) Tallies.Add(Row[0].TextValue, {Row[1].IntegerValue, Row[2].IntegerValue});
			const int64 Newest = Facts.IsEmpty() ? 0 : Facts.Last().Id;
			for (const auto& Reader : Readers)
			{
				const int64 Cursor = Handled.FindRef(Reader.Name);
				if (!Reader.bManual)
				{
					if (Cursor != Newest) Note(FString::Printf(TEXT("%s stands at %lld of %lld"), *Reader.Name, Cursor, Newest));
					continue;
				}
				TPair<int64, int64> Want(0, 0);
				for (const auto& Fact : Facts)
					if (Fact.Id <= Cursor && Reader.Accepts(Fact)) { ++Want.Key; Want.Value += Fact.N; }
				if (Tallies.FindRef(Reader.Name) != Want)
					Note(FString::Printf(TEXT("%s counted %lld events, its cursor covers %lld"), *Reader.Name, Tallies.FindRef(Reader.Name).Key, Want.Key));
			}
			for (const auto& Counter : Counters)
			{
				int64 Total = 0;
				for (const auto& Fact : Facts)
					if (Counter.Kind.IsEmpty() || Fact.Kind == Counter.Kind) Total += Counter.bSum ? Fact.N : 1;
				TArray<int64> Want = Milestones.FilterByPredicate([&](int64 Threshold){ return Threshold <= Total; });
				if (Counter.Node->IsFinished() || Counter.Node->GetSQLCounterTotal() != Total || Counter.Fired != Want)
					Note(FString::Printf(TEXT("counter %s has %lld of %lld with %d of %d milestones"), *Counter.Name,
						Counter.Node->GetSQLCounterTotal(), Total, Counter.Fired.Num(), Want.Num()));
			}
			if (Problem.IsEmpty()) return true;
			AddError(Problem);
			return false;
		};

		for (int32 I = 0; I < Readers.Num(); ++I) Subscribe(I);
		for (int32 I = 0; I < Counters.Num(); ++I) Count(I);
		FString SavedPath;
		TArray<FFact> SavedFacts;
		TArray<TArray<int64>> SavedFired;
		const int32 Steps = 500 * Scale;
		for (Step = 0; Step < Steps; ++Step)
		{
			const int32 Kind = Random.RandRange(0, 99);
			if (Kind < 25)
			{
				Last = TEXT("append");
				FString Values;
				TArray<FFact> Added;
				for (int32 I = Random.RandRange(1, 9); I > 0; --I)
				{
					auto& Fact = Added.AddDefaulted_GetRef();
					Fact.Id = (Facts.IsEmpty() ? 0 : Facts.Last().Id) + Added.Num();
					Fact.Kind = Kinds[Random.RandRange(0, 2)];
					Fact.N = Random.RandRange(0, 5);
					Values += FString::Printf(TEXT("%s('%s',%lld)"), Values.IsEmpty() ? TEXT("") : TEXT(","), *Fact.Kind, Fact.N);
				}
				if (Rig.Sql(TEXT("INSERT INTO events(kind,n) VALUES ") + Values)) Facts.Append(Added);
			}
			else if (Kind < 55)
			{
				Last = TEXT("updates");
				for (int32 I = Random.RandRange(1, 4); I > 0; --I) Rig.Session->Update();
			}
			else if (Kind < 70)
			{
				Last = TEXT("confirm");
				for (auto& Reader : Readers) if (Random.RandRange(0, 1)) Confirm(Reader, false);
			}
			else if (Kind < 73)
			{
				Last = TEXT("a refused effect");
				auto& Reader = Readers[Random.RandRange(2, 3)];
				if (Reader.Page && Reader.Handle->IsActive())
				{
					Confirm(Reader, true);
					Rig.Drain();
					if (Reader.Handle->IsActive()) Note(TEXT("a refused effect did not end its reader"));
					Reader.bRestarted = true;
					Subscribe(Reader.Name.Right(1) == TEXT("2") ? 2 : 3);
				}
			}
			else if (Kind < 79)
			{
				const int32 Which = Random.RandRange(0, Readers.Num() - 1);
				Last = TEXT("restart of ") + Readers[Which].Name;
				Readers[Which].Handle->Stop();
				Readers[Which].bRestarted = true;
				Subscribe(Which);
			}
			else if (Kind < 84)
			{
				const int32 Which = Random.RandRange(0, Counters.Num() - 1);
				Last = TEXT("restart of counter ") + Counters[Which].Name;
				Counters[Which].Node->Cancel();
				Count(Which);
			}
			else if (Kind < 89)
			{
				Last = TEXT("a full queue");
				while (Rig.Touch()) {}
			}
			else if (Kind < 93)
			{
				Last = TEXT("suspend");
				if (!Rig.Session->Suspend().IsSuccess()) Note(TEXT("suspend failed"));
			}
			else if (Kind < 95)
			{
				Last = TEXT("save");
				if (!Check()) return false;
				if (!Rig.Copy(SavedPath)) Note(TEXT("save failed"));
				SavedFacts = Facts;
				SavedFired.Reset();
				for (const auto& Counter : Counters) SavedFired.Add(Counter.Fired);
			}
			else if (Kind < 97 && !SavedPath.IsEmpty())
			{
				Last = TEXT("load");
				for (auto& Reader : Readers) Reader.bEnding = true;
				if (!Rig.Reopen(SavedPath)) { Note(TEXT("load failed")); return Check(); }
				Facts = SavedFacts;
				TMap<FString, int64> Handled;
				for (const auto& Row : Rig.Query(TEXT("SELECT reader,handled FROM esql_cursor WHERE log='events'"))) Handled.Add(Row[0].TextValue, Row[1].IntegerValue);
				for (int32 I = 0; I < Readers.Num(); ++I)
				{
					Readers[I].Last = Readers[I].Sure = Handled.FindRef(Readers[I].Name);
					Subscribe(I);
				}
				for (int32 I = 0; I < Counters.Num(); ++I)
				{
					if (!Counters[I].Node->IsFinished()) Note(TEXT("a counter outlived its session"));
					Counters[I].Fired = SavedFired[I];
					Count(I);
				}
			}
			else
			{
				Last = TEXT("settle");
				if (!Check()) return false;
			}
			if (!Problem.IsEmpty()) return Check();
		}
		Rig.Drain();
		for (int32 I = 0; I < 20000 && Readers.ContainsByPredicate([](const FReader& R){ return R.Page != 0; }); ++I)
		{
			for (auto& Reader : Readers) Confirm(Reader, false);
			Rig.Drain();
		}
		Last = TEXT("the last page");
		if (!Check()) return false;
		for (auto& Reader : Readers)
		{
			if (Reader.Sure != Facts.Last().Id) Note(Reader.Name + TEXT(" missed the newest events"));
			Reader.Handle->Stop();
		}
		for (auto& Counter : Counters) Counter.Node->Cancel();
		if (!Problem.IsEmpty()) return Check();
		Appended += Facts.Num();
	}
	AddInfo(FString::Printf(TEXT("%d pages of %lld events, from 4 readers in 6 histories."), Pages, Appended));
	return true;
}

#endif
