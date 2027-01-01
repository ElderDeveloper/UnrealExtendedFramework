// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPages.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

// The result cache, the statement pool and paged reads against independent models, through the public session API.
// -ESQLSeed= and -ESQLScale= run other sequences and longer ones.
namespace ESQL::StressCache
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext |
		EAutomationTestFlags::ProductFilter;

	static int32 Seed()
	{
		int32 Value = 1;
		FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Value);
		return Value;
	}

	static int32 Scaled(int32 Count)
	{
		float Scale = 1;
		FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
		return FMath::Max(1, FMath::RoundToInt32(Count * Scale));
	}

	static bool Drain(FESQLSession& Session, double Seconds = 60)
	{
		const double Deadline = FPlatformTime::Seconds() + Seconds;
		while (Session.NumPending() && FPlatformTime::Seconds() < Deadline)
		{
			Session.Update();
			FPlatformProcess::SleepNoStats(0);
		}
		return !Session.NumPending();
	}

	static FESQLCommand Command(const FString& Sql)
	{
		FESQLCommand Result;
		Result.Statements.AddDefaulted_GetRef().Sql = Sql;
		return Result;
	}

	/** The documented cache: least recently used, invalidated by table, bounded by count and by bytes. */
	struct FCacheModel
	{
		struct FEntry
		{
			FString Key;
			int64 Value;
			int64 Bytes;
			EESQLCachePolicy Policy;
			TArray<FString> Tables;
			uint64 Frame;
		};
		TArray<FEntry> Entries;
		int32 Capacity = 64;
		int64 ByteLimit = 4194304;
		int64 Hits = 0, Misses = 0, Evictions = 0;

		int64 Bytes() const
		{
			int64 Sum = 0;
			for (const auto& Entry : Entries) Sum += Entry.Bytes;
			return Sum;
		}

		void Remember(FEntry Entry)
		{
			if (!Capacity || Entry.Bytes > ByteLimit) return;
			while (Entries.Num() >= Capacity || Bytes() + Entry.Bytes > ByteLimit)
			{
				Entries.RemoveAt(0);
				++Evictions;
			}
			Entries.Add(MoveTemp(Entry));
		}

		void Remove(TFunctionRef<bool(const FEntry&)> Predicate) { Evictions += Entries.RemoveAll(Predicate); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressResultCacheTest, "UnrealExtendedSQL.Stress.Cache.Results", ESQL::StressCache::Flags)

bool FESQLStressResultCacheTest::RunTest(const FString&)
{
	using namespace ESQL::StressCache;
	FESQLProfile Profile;
	Profile.Id = TEXT("results");
	// A loaded test PC must not turn an honest read into a timeout. DescheduledRead covers that case by itself.
	Profile.Limits.ReadTimeoutMs = 60000;
	Profile.InitialSchema = TEXT("CREATE TABLE a(id INTEGER PRIMARY KEY,n INTEGER NOT NULL) STRICT;CREATE TABLE b(id INTEGER PRIMARY KEY,n INTEGER NOT NULL) STRICT;")
		TEXT("WITH RECURSIVE t(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM t WHERE i<40) INSERT INTO a SELECT i,i FROM t; INSERT INTO b SELECT id,-n FROM a;");
	Profile.Tracked = {TEXT("a"), TEXT("b")};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	for (const TCHAR* Table : {TEXT("a"), TEXT("b")})
	{
		const auto Loaded = Session->LoadContract(FString::Printf(TEXT("SELECT n FROM %s WHERE id=:id"), Table), FString::Printf(
			TEXT(R"({"id":"read_%s","version":1,"mode":"read","cardinality":"one","parameters":[{"id":"in_id","name":"id","type":"int64"}],"columns":[{"id":"out_n","alias":"n","type":"int64"}]})"), Table));
		if (!TestTrue(Loaded.Message, Loaded.IsSuccess())) return false;
	}
	FRandomStream Random(Seed());
	int64 Rows[2][41];
	for (int32 I = 1; I <= 40; ++I) { Rows[0][I] = I; Rows[1][I] = -I; }
	FCacheModel Model;
	TMap<FString, int64> Costs;
	const uint64 FirstFrame = GFrameCounter;
	ON_SCOPE_EXIT { GFrameCounter = FirstFrame; };
	// Frames only pass in the second half. An expired answer may leave at any later lookup, which makes the counts vary.
	const int32 Steps = Scaled(12000);
	bool bFrames = false;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		const auto Fail = [&](const FString& Why)
		{
			AddError(FString::Printf(TEXT("Seed %d, step %d: %s"), Seed(), Step, *Why));
			return false;
		};
		if (Step == Steps / 2)
		{
			bFrames = true;
			Session->ConfigureCaches(16, 4096, 1 << 30);
			Model.Evictions += Model.Entries.Num();
			Model.Entries.Reset();
			Model.Capacity = 4096;
			Model.ByteLimit = 1 << 30;
		}
		const int32 Kind = Random.RandHelper(1000);
		if (Kind < 900)
		{
			const int32 Table = Random.RandHelper(2), Id = 1 + Random.RandHelper(40);
			FESQLQueryCacheOptions Options;
			Options.Policy = static_cast<EESQLCachePolicy>(1 + Random.RandHelper(4));
			Options.Seconds = 1e9;
			const FString Own = Table ? TEXT("b") : TEXT("a");
			const int32 Tables = Random.RandHelper(4);
			if (Options.Policy == EESQLCachePolicy::UntilChanged)
			{
				if (Tables == 1) Options.Tables = {Own};
				else if (Tables == 2) Options.Tables = {TEXT("b"), TEXT("a")};
				else if (Tables == 3) Options.bAutomaticDependencies = true;
			}
			const TArray<FString> Watched = Options.Policy != EESQLCachePolicy::UntilChanged || !Tables ? TArray<FString>() :
				Tables == 2 ? TArray<FString>{TEXT("a"), TEXT("b")} : TArray<FString>{Own};
			const FString Key = FString::Printf(TEXT("%s/%d/%d/%s"), *Own, Id, int32(Options.Policy), *FString::Join(Watched, TEXT(",")));
			if (bFrames) Model.Entries.RemoveAll([](const auto& E){ return E.Policy == EESQLCachePolicy::Frame && E.Frame != GFrameCounter; });
			const int32 Found = Model.Entries.IndexOfByPredicate([&](const auto& E){ return E.Key == Key; });
			int64 Expected = Rows[Table][Id];
			if (Found != INDEX_NONE)
			{
				auto Entry = Model.Entries[Found];
				Model.Entries.RemoveAt(Found);
				Expected = Entry.Value;
				Model.Entries.Add(MoveTemp(Entry));
				++Model.Hits;
			}
			else ++Model.Misses;
			int32 Calls = 0;
			int64 Value = 0;
			FString Problem;
			const int64 Before = Session->GetCacheStats().ResultBytes;
			const int64 Ticket = Session->ReadCached(TEXT("read_") + Own, {{TEXT("id"), FESQLValue::Integer(Id)}}, Options, [&](FESQLResult R)
			{
				++Calls;
				if (R.IsSuccess() && R.Rows.Num() == 1) Value = R.Rows[0][0].IntegerValue;
				else Problem = FString::Printf(TEXT(", status %d %s"), int32(R.Status), *R.Message);
			});
			if ((Ticket == 0) != (Found != INDEX_NONE)) return Fail(FString::Printf(TEXT("%s should %s"), *Key, Ticket ? TEXT("hit") : TEXT("miss")));
			if (!Drain(*Session) || Calls != 1 || Value != Expected)
				return Fail(FString::Printf(TEXT("%s gave %lld in %d calls instead of %lld%s"), *Key, Value, Calls, Expected, *Problem));
			if (Found == INDEX_NONE)
			{
				// Learn what this answer costs while nothing has to leave for it. Later sums must match to the byte.
				int64* Cost = Costs.Find(Key);
				if (!Cost)
				{
					if (Model.Entries.Num() + 1 >= Model.Capacity || Before + 4096 > Model.ByteLimit)
					{
						Session->ConfigureCaches(16, 64);
						// This answer may or may not have been stored, and that is what its cost will decide from now on.
						Model.Evictions = Session->GetCacheStats().ResultEvictions;
						Model.Entries.Reset();
						Model.Capacity = 64;
						Model.ByteLimit = 4194304;
						Session->ReadCached(TEXT("read_") + Own, {{TEXT("id"), FESQLValue::Integer(Id)}}, Options, [](FESQLResult){});
						Drain(*Session);
						++Model.Misses;
						Cost = &Costs.Add(Key, Session->GetCacheStats().ResultBytes);
					}
					else Cost = &Costs.Add(Key, Session->GetCacheStats().ResultBytes - Before);
				}
				Model.Remember({Key, Expected, *Cost, Options.Policy, Watched, GFrameCounter});
			}
		}
		else if (Kind < 960)
		{
			// Every third write changes nothing, and every sixth is refused. A refusal must not cost a single entry.
			const int32 Table = Random.RandHelper(2), Id = 1 + Random.RandHelper(40), Way = Random.RandHelper(6);
			auto Write = Command(FString::Printf(TEXT("UPDATE %s SET n=n+%d WHERE id=%d"), Table ? TEXT("b") : TEXT("a"), Way < 4 ? 1000 : 0, Id));
			if (Way == 5) Write.Statements[0].ExpectedChanges = 2;
			Session->Write(Write, [](FESQLResult){});
			if (!Drain(*Session)) return Fail(TEXT("the queue stopped draining"));
			if (Way < 4) Rows[Table][Id] += 1000;
			const FString Changed = Table ? TEXT("b") : TEXT("a");
			if (Way != 5) Model.Remove([&](const auto& E)
			{
				return E.Policy == EESQLCachePolicy::Frame || (E.Policy == EESQLCachePolicy::UntilChanged &&
					(E.Tables.IsEmpty() || (Way < 4 && E.Tables.Contains(Changed))));
			});
		}
		else if (Kind < 970)
		{
			Session->ClearQueryCache();
			Model.Evictions += Model.Entries.Num();
			Model.Entries.Reset();
		}
		else if (bFrames) ++GFrameCounter;
		else if (Kind < 990)
		{
			static constexpr int32 Counts[] = {0, 1, 2, 7, 30, 64};
			Model.Evictions += Model.Entries.Num();
			Model.Entries.Reset();
			Model.Capacity = Counts[Random.RandHelper(UE_ARRAY_COUNT(Counts))];
			Model.ByteLimit = Random.RandHelper(2) ? 4194304 : Random.RandHelper(12000);
			if (!Session->ConfigureCaches(Random.RandHelper(20), Model.Capacity, Model.ByteLimit)) return Fail(TEXT("an idle session refused its caches"));
		}
		const auto Stats = Session->GetCacheStats();
		if (Stats.ResultHits != Model.Hits || Stats.ResultMisses != Model.Misses || (!bFrames && (Stats.Results != Model.Entries.Num() ||
			Stats.ResultBytes != Model.Bytes() || Stats.ResultEvictions != Model.Evictions)))
			return Fail(FString::Printf(TEXT("%lld hits, %lld misses, %d results, %lld bytes, %lld evictions instead of %lld, %lld, %d, %lld, %lld"),
				Stats.ResultHits, Stats.ResultMisses, Stats.Results, Stats.ResultBytes, Stats.ResultEvictions,
				Model.Hits, Model.Misses, Model.Entries.Num(), Model.Bytes(), Model.Evictions));
	}
	Session->ClearQueryCache();
	const auto Stats = Session->GetCacheStats();
	AddInfo(FString::Printf(TEXT("%lld hits, %lld misses, %lld evictions"), Stats.ResultHits, Stats.ResultMisses, Stats.ResultEvictions));
	return TestTrue(TEXT("Nothing stays charged"), Stats.Results == 0 && Stats.ResultBytes == 0 && Stats.ResultHits > Steps / 20);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressStatementPoolTest, "UnrealExtendedSQL.Stress.Cache.Statements", ESQL::StressCache::Flags)

bool FESQLStressStatementPoolTest::RunTest(const FString&)
{
	// Hundreds of nearly equal statements share a small pool on a file. Failures end some of them in the middle.
	using namespace ESQL::StressCache;
	const FString Folder = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressPool-") + FGuid::NewGuid().ToString());
	if (!TestTrue(TEXT("Folder"), IFileManager::Get().MakeDirectory(*Folder))) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Folder, false, true); };
	FESQLProfile Profile;
	Profile.Id = TEXT("statements");
	Profile.Storage = EESQLStorage::Durable;
	Profile.Path = Folder / TEXT("pool.db");
	Profile.Limits.MaxRows = 3;
	Profile.Limits.MaxQueueDepth = 256;
	Profile.Limits.ReadTimeoutMs = 60000;
	Profile.InitialSchema = TEXT("CREATE TABLE t(id INTEGER PRIMARY KEY,n INTEGER NOT NULL) STRICT; INSERT INTO t VALUES(1,10),(2,20),(3,30),(4,40);");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	ON_SCOPE_EXIT { Session->Close(); };
	constexpr int32 Capacity = 60;
	Session->ConfigureCaches(Capacity);
	FRandomStream Random(Seed());
	TArray<FString> Pool;
	int64 Hits = 0, Misses = 0, Evictions = 0, Total = 0;
	const auto Runs = [&](const FString& Sql, bool bSucceeds)
	{
		if (Pool.RemoveAll([&](const FString& Item){ return Item.Equals(Sql, ESearchCase::CaseSensitive); })) ++Hits;
		else ++Misses;
		if (!bSucceeds) return;
		if (Pool.Num() == Capacity)
		{
			Pool.RemoveAt(0);
			++Evictions;
		}
		Pool.Add(Sql);
	};
	int32 Wrong = 0;
	FString First;
	for (int32 Step = 0; Step < Scaled(12000); ++Step)
	{
		const int32 Which = Random.RandHelper(200), Id = 1 + Random.RandHelper(4), Way = Random.RandHelper(20);
		const auto Expect = [&, Step](const FString& Text, EESQLStatus Status, const FESQLValue& Value)
		{
			return [&, Step, Text, Status, Value](FESQLResult R)
			{
				if (R.Status == Status && (!R.IsSuccess() || !R.Columns.Num() || (R.Rows.Num() == 1 && R.Rows[0][0] == Value && R.Columns[0] == TEXT("v")))) return;
				if (!Wrong++) First = FString::Printf(TEXT("Seed %d, step %d: %s gave status %d %s"), Seed(), Step, *Text, int32(R.Status), *R.Message);
			};
		};
		if (Way == 0)
		{
			const FString Text = FString::Printf(TEXT("UPDATE t SET n=n+%03d WHERE id=:id"), Which);
			auto Write = Command(Text);
			Write.Statements[0].Parameters.Add(TEXT("id"), FESQLValue::Integer(Id));
			Write.Statements[0].ExpectedChanges = Which % 3 ? 1 : 2;
			Session->Write(Write, Expect(Text, Which % 3 ? EESQLStatus::Completed : EESQLStatus::Refused, {}));
			Runs(Text, Which % 3 != 0);
			if (Which % 3) Total += Which;
		}
		else
		{
			FESQLStatement Query;
			EESQLStatus Status = EESQLStatus::Completed;
			FESQLValue Value;
			if (Way < 12)
			{
				// Same length, same start and end, one digit apart.
				Query.Sql = FString::Printf(TEXT("SELECT :id*1000+%03d AS v FROM t WHERE id=:id"), Which);
				Query.Parameters.Add(TEXT("id"), FESQLValue::Integer(Id));
				Value = FESQLValue::Integer(Id * 1000 + Which);
			}
			else if (Way < 14)
			{
				const TCHAR* Text = Which & 1 ? TEXT("Coin") : TEXT("coin");
				Query.Sql = FString::Printf(TEXT("SELECT '%s' AS v"), Text);
				Value = FESQLValue::Text(Text);
			}
			else if (Way < 16)
			{
				// One more row than the limit. The statement stops with its cursor in the middle of the table.
				Query.Sql = FString::Printf(TEXT("SELECT id+%03d AS v FROM t"), Which);
				Status = EESQLStatus::TooManyRows;
			}
			else if (Way < 18)
			{
				Query.Sql = FString::Printf(TEXT("SELECT count(*)*0+%03d AS v FROM t a,t b,t c WHERE a.n+b.n+c.n>=0"), Which);
				Value = FESQLValue::Integer(Which);
				if (Which & 1)
				{
					Query.MaxReadSteps = 20;
					Status = EESQLStatus::TimedOut;
				}
			}
			else
			{
				// A pooled statement keeps no value of its last run.
				Query.Sql = FString::Printf(TEXT("SELECT :id*1000+%03d AS v FROM t WHERE id=:id"), Which);
				Status = EESQLStatus::InvalidArgument;
			}
			Runs(Query.Sql, Status == EESQLStatus::Completed);
			Session->Read(Query, Expect(Query.Sql, Status, Value));
		}
		if (Session->NumPending() < 200 && Random.RandHelper(30)) continue;
		if (!Drain(*Session)) { AddError(TEXT("the queue stopped draining")); return false; }
		const auto Stats = Session->GetCacheStats();
		if (Wrong || Stats.StatementHits != Hits || Stats.StatementMisses != Misses || Stats.StatementEvictions != Evictions || Stats.Statements != Pool.Num())
		{
			AddError(!First.IsEmpty() ? First : FString::Printf(TEXT("Seed %d, step %d: %lld hits, %lld misses, %lld evictions, %d kept instead of %lld, %lld, %lld, %d"),
				Seed(), Step, Stats.StatementHits, Stats.StatementMisses, Stats.StatementEvictions, Stats.Statements, Hits, Misses, Evictions, Pool.Num()));
			return false;
		}
		if (Random.RandHelper(8)) continue;
		// Only a connection without an open statement can move its whole log into the file and cut it to nothing.
		if (!TestTrue(TEXT("Suspend"), Session->Suspend(60).IsSuccess())) return false;
		if (IFileManager::Get().FileSize(*(Profile.Path + TEXT("-wal"))) > 0)
		{
			AddError(FString::Printf(TEXT("Seed %d, step %d: a statement kept its read transaction open"), Seed(), Step));
			return false;
		}
	}
	FESQLStatement Sum;
	Sum.Sql = TEXT("SELECT sum(n) AS v FROM t");
	Session->Read(Sum, [&](FESQLResult R){ TestTrue(TEXT("Every accepted write counts once"), R.IsSuccess() && R.Rows[0][0] == FESQLValue::Integer(100 + Total)); });
	AddInfo(FString::Printf(TEXT("%lld hits, %lld misses, %lld evictions"), Hits, Misses, Evictions));
	return Drain(*Session) && TestTrue(TEXT("The pool was under pressure"), Hits > 500 && Evictions > 500);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPagesTest, "UnrealExtendedSQL.Stress.Cache.PagesDuringWrites", ESQL::StressCache::Flags)

bool FESQLStressPagesTest::RunTest(const FString&)
{
	// A reader either delivers one revision completely, or stops. It never mixes two, repeats a row or skips one.
	using namespace ESQL::StressCache;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("pages");
	Profile.Limits.ReadTimeoutMs = 60000;
	Profile.InitialSchema = TEXT("CREATE TABLE s(g INTEGER NOT NULL,id INTEGER NOT NULL,v INTEGER NOT NULL,PRIMARY KEY(g,id)) STRICT,WITHOUT ROWID;")
		TEXT("CREATE TABLE other(id INTEGER PRIMARY KEY) STRICT;")
		TEXT("WITH RECURSIVE t(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM t WHERE i<60) INSERT INTO s SELECT i%4,i,0 FROM t;");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const auto Loaded = Session->LoadContract(TEXT("SELECT g,id,v FROM s WHERE :g IS NULL OR g<:g OR (g=:g AND id>:id) ORDER BY g DESC,id LIMIT :page_size"),
		TEXT(R"({"id":"browse","version":1,"mode":"read","cardinality":"many","parameters":[{"name":"g","id":"in_g","type":"int64?"},
		{"name":"id","id":"in_id","type":"int64?"},{"name":"page_size","id":"in_limit","type":"int64"}],"columns":[{"id":"out_g","alias":"g","type":"int64"},
		{"id":"out_id","alias":"id","type":"int64"},{"id":"out_v","alias":"v","type":"int64"}]})"));
	if (!TestTrue(Loaded.Message, Loaded.IsSuccess())) return false;
	FRandomStream Random(Seed());
	using FRow = TTuple<int64, int64, int64>;
	TArray<FRow> Rows;
	for (int32 I = 1; I <= 60; ++I) Rows.Add(FRow(I % 4, I, 0));
	int32 Completed = 0, Stopped = 0, Resumed = 0, Refused = 0;
	int64 NextId = 1000;
	for (int32 Round = 0; Round < Scaled(400); ++Round)
	{
		const auto Order = [](const FRow& A, const FRow& B){ return A.Get<0>() != B.Get<0>() ? A.Get<0>() > B.Get<0>() : A.Get<1>() < B.Get<1>(); };
		Rows.Sort(Order);
		const TArray<FRow> Cut = Rows;
		const int64 Revision = Session->GetRevision();
		FESQLPageOptions Options;
		Options.Query = TEXT("browse");
		Options.PageSize = 1 + Random.RandHelper(25);
		Options.bAutoAdvance = Random.RandHelper(2) == 0;
		Options.Keys.SetNum(2);
		Options.Keys[0] = {TEXT("out_g"), TEXT("g"), true};
		Options.Keys[1] = {TEXT("out_id"), TEXT("id"), false};
		TArray<FRow> Seen;
		bool bChanged = false, bFailed = false;
		FString Problem;
		int32 Delivered = 0;
		FESQLPageProgress Last;
		const int32 WriteChance = Random.RandHelper(3) * 12;
		const auto Write = [&](const FString& Sql)
		{
			auto One = Command(Sql);
			One.Statements[0].ExpectedChanges = 1;
			Session->Write(One, [&Refused](FESQLResult R){ Refused += !R.IsSuccess(); });
		};
		const auto WriteMaybe = [&]()
		{
			if (Random.RandHelper(100) >= WriteChance) return;
			const int32 Way = Random.RandHelper(4), At = Random.RandHelper(Rows.Num());
			auto& Row = Rows[At];
			bChanged = true;
			if (Way == 0) Write(TEXT("INSERT OR REPLACE INTO other VALUES(1)"));
			else if (Way == 1)
			{
				Write(FString::Printf(TEXT("UPDATE s SET v=v+1 WHERE g=%lld AND id=%lld"), Row.Get<0>(), Row.Get<1>()));
				++Row.Get<2>();
			}
			else if (Way == 2 ? Rows.Num() > 30 : Rows.Num() > 90)
			{
				Write(FString::Printf(TEXT("DELETE FROM s WHERE g=%lld AND id=%lld"), Row.Get<0>(), Row.Get<1>()));
				Rows.RemoveAt(At);
			}
			else
			{
				const FRow New(Random.RandHelper(4), ++NextId, 0);
				Write(FString::Printf(TEXT("INSERT INTO s VALUES(%lld,%lld,0)"), New.Get<0>(), New.Get<1>()));
				Rows.Add(New);
			}
		};
		const auto Start = [&]()
		{
			auto* Pages = UESQLReadPages::ReadPages(Game.Get(), Profile.Id, Options);
			Pages->OnPageNative.AddLambda([&](const TArray<FESQLRecord>& Page, const FESQLPageProgress& Progress, const FEFResult& Result)
			{
				bFailed |= !Result.IsSuccess();
				Problem = Result.Message;
				for (const auto& Row : Page) Seen.Add(FRow(Row.Values[0].IntegerValue, Row.Values[1].IntegerValue, Row.Values[2].IntegerValue));
				Last = Progress;
				++Delivered;
				// This one gets ahead of the next page. One sent after the update falls behind it.
				if (Result.IsSuccess()) WriteMaybe();
			});
			Pages->Activate();
			return Pages;
		};
		auto* Pages = Start();
		// The handlers write to this round's variables, so no reader may outlive the round.
		ON_SCOPE_EXIT
		{
			Pages->OnPageNative.Clear();
			Pages->Cancel();
			Drain(*Session);
		};
		const double Deadline = FPlatformTime::Seconds() + 60;
		while (!Pages->IsFinished() && FPlatformTime::Seconds() < Deadline)
		{
			// Draw once per page, never while waiting, so a seed always gives the same sequence.
			const int32 Before = Delivered;
			while (Delivered == Before && !Pages->IsFinished() && FPlatformTime::Seconds() < Deadline)
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			if (Pages->IsFinished()) break;
			WriteMaybe();
			if (Random.RandHelper(8) == 0)
			{
				// Leave, and continue later from the stored key and revision.
				Pages->OnPageNative.Clear();
				Pages->Cancel();
				Options.Inputs = {{TEXT("g"), Last.Continuation.Parts[0]}, {TEXT("id"), Last.Continuation.Parts[1]}};
				Options.ExpectedRevision = Last.Revision;
				++Resumed;
				Pages = Start();
			}
			else if (!Options.bAutoAdvance) Pages->RequestNextSQLPage();
		}
		Drain(*Session);
		const auto Same = [](const FRow& A, const FRow& B){ return A.Get<0>() == B.Get<0>() && A.Get<1>() == B.Get<1>() && A.Get<2>() == B.Get<2>(); };
		if (!Pages->IsFinished())
		{
			AddError(FString::Printf(TEXT("Seed %d, round %d: the reader never finished"), Seed(), Round));
			return false;
		}
		bool bPrefix = Last.Revision == Revision && Seen.Num() <= Cut.Num();
		for (int32 I = 0; bPrefix && I < Seen.Num(); ++I) bPrefix = Same(Seen[I], Cut[I]);
		const bool bComplete = !bFailed;
		Completed += bComplete;
		Stopped += !bComplete;
		if (Refused || !bPrefix || (bComplete && Seen.Num() != Cut.Num()) || (!bChanged && !bComplete))
		{
			AddError(FString::Printf(TEXT("Seed %d, round %d: %d of %d rows at revision %lld of %lld, %s after %s, %d writes refused. %s"), Seed(), Round, Seen.Num(), Cut.Num(),
				Last.Revision, Revision, bComplete ? TEXT("completed") : TEXT("stopped"), bChanged ? TEXT("writes") : TEXT("no write"), Refused, *Problem));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("%d readers completed, %d stopped at a change, %d resumed"), Completed, Stopped, Resumed));
	return TestTrue(TEXT("Both endings happened"), Completed > 20 && Stopped > 20 && Resumed > 20);
}

#endif
