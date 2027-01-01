// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "Async/Fundamental/Scheduler.h"
#include "ESQLRead.h"
#include "HAL/FileManager.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Task.h"
#include <atomic>

// Every test here uses the public session API only and compares it with an independent model.
// -ESQLSeed= and -ESQLScale= run other sequences and longer ones.
namespace ESQL::StressQueue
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

	/** Sees every statement SQLite really ran, on any connection opened meanwhile. A result only reports its own work. */
	class FTrace
	{
	public:
		static inline std::atomic<int64> Steps{0}, Group{0}, LargestGroup{0}, Groups{0}, Marks{0}, NormalMarks{0};

		FTrace() { sqlite3_auto_extension(Entry()); Reset(); }
		~FTrace() { sqlite3_cancel_auto_extension(Entry()); }
		static void Reset() { Steps = Group = LargestGroup = Groups = Marks = NormalMarks = 0; }

	private:
		static void (*Entry())() { return reinterpret_cast<void (*)()>(reinterpret_cast<void*>(&FTrace::Attach)); }
		static int Attach(sqlite3* Db, const char**, const struct sqlite3_api_routines*)
		{
			return sqlite3_trace_v2(Db, SQLITE_TRACE_PROFILE, &FTrace::Finished, nullptr);
		}
		static int Finished(unsigned, void*, void* Prepared, void*)
		{
			auto* Statement = static_cast<sqlite3_stmt*>(Prepared);
			const int64 Count = sqlite3_stmt_status(Statement, SQLITE_STMTSTATUS_VM_STEP, 0);
			const char* Sql = sqlite3_sql(Statement);
			Steps += Count;
			if (!Sql) return 0;
			if (FCStringAnsi::Strstr(Sql, "marker"))
			{
				const auto* Task = LowLevelTasks::FTask::GetActiveTask();
				NormalMarks += int64(!Task || !Task->IsBackgroundTask());
				++Marks;
			}
			if (FCStringAnsi::Strstr(Sql, "hold")) FPlatformProcess::SleepNoStats(0.06f);
			if (!FCStringAnsi::Strcmp(Sql, "BEGIN")) Group = 0;
			Group += Count;
			if (!FCStringAnsi::Strcmp(Sql, "COMMIT"))
			{
				++Groups;
				LargestGroup = FMath::Max(LargestGroup.load(), Group.load());
			}
			return 0;
		}
	};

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

	/** Watches the worker without an update, which could start it again. */
	static bool WaitFor(const std::atomic<int64>& Counter, int64 Count, double Seconds)
	{
		const double Deadline = FPlatformTime::Seconds() + Seconds;
		while (Counter < Count && FPlatformTime::Seconds() < Deadline) FPlatformProcess::SleepNoStats(0);
		return Counter >= Count;
	}

	static FESQLStatement Sql(const TCHAR* Text, int64 Expected = -1, const TCHAR* Reason = TEXT(""))
	{
		FESQLStatement Statement;
		Statement.Sql = Text;
		Statement.ExpectedChanges = Expected;
		Statement.RefusalReason = Reason;
		return Statement;
	}

	static FESQLStatement& Bind(FESQLStatement& Statement, const TCHAR* Name, int64 Value)
	{
		Statement.Parameters.Add(Name, FESQLValue::Integer(Value));
		return Statement;
	}

	constexpr int32 NumAccounts = 8;

	// The CHECK, the full rollback in a trigger and the endless scan each end a command in a different way.
	static const TCHAR* Schema = TEXT("CREATE TABLE acct(id INTEGER PRIMARY KEY, amount INTEGER NOT NULL CHECK(amount>=0),")
		TEXT(" note TEXT NOT NULL) STRICT;")
		TEXT("CREATE TABLE log(id INTEGER PRIMARY KEY, n INTEGER NOT NULL) STRICT;")
		TEXT("CREATE TRIGGER halt BEFORE UPDATE OF note ON acct WHEN new.note='halt' BEGIN SELECT RAISE(ROLLBACK,'halt'); END;")
		TEXT("WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<8) INSERT INTO acct SELECT i,100,'' FROM n;")
		TEXT("INSERT INTO log VALUES(1,0);");

	static const TCHAR* EndlessScan = TEXT("UPDATE log SET n=(WITH RECURSIVE t(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM t)")
		TEXT(" SELECT max(x) FROM t) WHERE id=1");

	struct FState
	{
		int64 Amount[NumAccounts + 1] = {0, 100, 100, 100, 100, 100, 100, 100, 100};
		int64 Note[NumAccounts + 1] = {};
		int64 Log = 0;
		bool operator==(const FState& Other) const { return !FMemory::Memcmp(this, &Other, sizeof(FState)); }
	};

	/** One submitted request. Check compares its answer with the model and applies a successful write to it. */
	struct FOp
	{
		FString What;
		int32 Step = 0;
		int32 Serial = 0;
		int64 Ticket = 0;
		int32 Calls = 0;
		bool bWrite = false;
		bool bCopy = false;
		bool bCached = false;
		bool bAnyRevision = false;
		bool bCancelled = false;
		bool bInline = false;
		TFunction<bool(const FESQLResult&, FState&)> Check;
	};
	using FOpRef = TSharedRef<FOp>;

	/** Random requests, cancels, barriers and nested calls against one session. The model applies each request at its
	 * callback, because that order is the promise. */
	class FMix
	{
	public:
		FMix(FAutomationTestBase& InTest, int32 InSeed, bool bInDurable) : Test(InTest), RoundSeed(InSeed), Random(InSeed), bDurable(bInDurable) {}

		bool Run(int32 Steps)
		{
			Folder = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-StressQueue-") + FGuid::NewGuid().ToString());
			if (!IFileManager::Get().MakeDirectory(*Folder)) return Fail(TEXT("temporary folder"));
			ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Folder, false, true); };
			if (!Open()) return false;
			for (Step = 0; Step < Steps && !bFailed; ++Step) Act();
			if (!bFailed) CheckThreshold(TEXT("after the mix"));
			if (!bFailed) CloseFullQueue();
			for (const auto& Op : Ops)
				if (Op->Calls != 1) { Fail(FString::Printf(TEXT("%s from step %d was answered %d times"), *Op->What, Op->Step, Op->Calls)); break; }
			if (Session) Session->Close();
			return !bFailed;
		}

		int32 Accepted = 0, Refused = 0, Cancelled = 0, Hits = 0;

	private:
		FAutomationTestBase& Test;
		const int32 RoundSeed;
		FRandomStream Random;
		const bool bDurable;
		FString Folder;
		TSharedPtr<FESQLSession> Session;
		int32 Depth = 0, Step = 0, Nested = 0, Copies = 0, Answered = 0, AnsweredBefore = 0;
		int64 LastTicket = 0;
		bool bFailed = false, bBarrier = false, bClosing = false, bCalm = false;
		FState Now, Mirror;
		TMap<int64, FState> Cuts;
		TArray<FOpRef> Ops;
		static constexpr int64 Threshold = 512 * 1024;

		bool Fail(const FString& Why)
		{
			if (!bFailed) Test.AddError(FString::Printf(TEXT("Seed %d, step %d: %s"), RoundSeed, Step, *Why));
			bFailed = true;
			return false;
		}

		bool Expect(bool bCondition, const TCHAR* Why) { return bCondition || Fail(Why); }
		int32 Pick(int32 Count) { return Random.RandHelper(Count); }
		bool Chance(int32 Percent) { return Pick(100) < Percent; }
		int32 Account() { return 1 + Pick(NumAccounts); }

		bool Open()
		{
			FESQLProfile Profile;
			Profile.Id = TEXT("mix");
			Profile.InitialSchema = Schema;
			Profile.Resident = {{TEXT("acct"), {}, false}};
			Profile.Tracked = {TEXT("log")};
			Profile.MaxResidentBytes = Threshold;
			Profile.Limits.MaxQueueDepth = Depth = 4 + Pick(60);
			Profile.Limits.MaxGroupSize = 1 + Pick(32);
			// A loaded test PC must not turn an honest read into a timeout. The step budgets stay as they are.
			Profile.Limits.ReadTimeoutMs = 60000;
			if (bDurable)
			{
				Profile.Storage = EESQLStorage::Durable;
				Profile.Path = Folder / TEXT("mix.db");
			}
			const auto Opened = FESQLSession::Open(Profile, Session);
			if (!Opened.IsSuccess()) return Fail(TEXT("open: ") + Opened.Message);
			const TCHAR* Id = TEXT(R"({"id":"in_id","name":"id","type":"int64"})");
			const TCHAR* Amount = TEXT(R"({"id":"in_n","name":"n","type":"int64"})");
			const auto Load = [&](const TCHAR* Text, const FString& Json)
			{
				const auto Result = Session->LoadContract(Text, Json);
				return Result.IsSuccess() || Fail(TEXT("contract: ") + Result.Message);
			};
			if (!Load(TEXT("UPDATE acct SET amount=amount+:n WHERE id=:id; UPDATE log SET n=n+1 WHERE id=1;"),
				FString::Printf(TEXT(R"({"id":"grant","version":1,"mode":"write","expect_rows":[1,1],"parameters":[%s,%s]})"), Id, Amount)) ||
				!Load(TEXT("UPDATE acct SET amount=amount-:n WHERE id=:id AND amount>=:n; UPDATE log SET n=n+1 WHERE id=1;"),
				FString::Printf(TEXT(R"({"id":"spend","version":1,"mode":"write","expect_rows":[1,1],"refused_as":["poor","log"],"parameters":[%s,%s]})"), Id, Amount)) ||
				!Load(TEXT("UPDATE acct SET amount=amount-:n WHERE id=:id AND amount>=:n RETURNING amount"),
				FString::Printf(TEXT(R"({"id":"take","version":1,"mode":"write","expect_rows":[1],"refused_as":["poor"],"cardinality":"one","parameters":[%s,%s],"columns":[{"id":"left_n","alias":"amount","type":"int64"}]})"), Id, Amount)) ||
				!Load(TEXT("SELECT amount FROM acct WHERE id=:id"),
				FString::Printf(TEXT(R"({"id":"balance","version":1,"mode":"read","cardinality":"optional","parameters":[%s],"columns":[{"id":"out_n","alias":"amount","type":"int64"}]})"), Id)) ||
				!Load(TEXT("SELECT amount FROM acct WHERE id=:id"),
				FString::Printf(TEXT(R"({"id":"peek","version":1,"mode":"read","cardinality":"optional","budget":{"class":"frame","fixtures":[{}]},"parameters":[%s],"columns":[{"id":"out_n","alias":"amount","type":"int64"}]})"), Id)) ||
				!Load(TEXT("SELECT n FROM log WHERE id=1"),
				TEXT(R"({"id":"written","version":1,"mode":"read","cardinality":"one","parameters":[],"columns":[{"id":"out_n","alias":"n","type":"int64"}]})")))
				return false;
			Cuts.Add(0, Now);
			Session->WatchTable(TEXT("acct"), [this](int64, TConstArrayView<FESQLDelta> Changes)
			{
				for (const auto& Change : Changes)
				{
					const int64 Id = Change.Key[0].IntegerValue;
					Expect(Change.Before.Num() == 3 && Change.After.Num() == 3 && Change.Before[1].IntegerValue == Mirror.Amount[Id] &&
						Change.Before[2].TextValue.Len() == Mirror.Note[Id], TEXT("a watcher missed an earlier value"));
					if (bFailed) return;
					Mirror.Amount[Id] = Change.After[1].IntegerValue;
					Mirror.Note[Id] = Change.After[2].TextValue.Len();
				}
				Nest(5, int32(Session->GetRevision()));
			});
			Session->OnUpdated().AddLambda([this]
			{
				if (Answered != AnsweredBefore) Nest(5, Answered);
				AnsweredBefore = Answered;
			});
			Session->OnCollect().AddLambda([this](FESQLCommand& Command)
			{
				// A collector owns the barrier. Nothing it calls may start, finish or close anything.
				const int32 Pending = Session->NumPending();
				const TGuardValue<bool> Guard(bBarrier, true);
				Nest(30, Step);
				Session->Update();
				Expect(Session->Close().Status == EESQLStatus::Busy && Session->Suspend().Status == EESQLStatus::Busy &&
					Session->NumPending() == Pending, TEXT("a collector got past its own barrier"));
				Command.Statements.Add(Sql(TEXT("UPDATE log SET n=n+1000 WHERE id=1"), 1));
			});
			return CheckThreshold(TEXT("before the mix"));
		}

		/** Deliveries depend on the worker's pace. Nested calls therefore draw from a stream of their own, and the outer
		 * sequence depends on the seed alone. */
		void Nest(int32 Percent, int32 Salt)
		{
			if (Nested >= 2 || bFailed || bClosing) return;
			const TGuardValue<FRandomStream> Stream(Random, FRandomStream(HashCombineFast(RoundSeed, Salt)));
			if (!Chance(Percent)) return;
			const TGuardValue<int32> Guard(Nested, Nested + 1);
			if (Chance(70)) Request();
			else if (Chance(50)) CancelAny();
			else Configure();
		}

		void Receive(FOp& Op, const FESQLResult& Answer)
		{
			if (++Op.Calls != 1 || !IsInGameThread()) { Fail(Op.What + TEXT(" was answered twice")); return; }
			if (bFailed) return;
			const FString What = FString::Printf(TEXT("%s from step %d, status %d %s"), *Op.What, Op.Step, int32(Answer.Status), *Answer.Message);
			if (Op.bInline)
			{
				if (!Answer.IsSuccess())
				{
					++Refused;
					if (Answer.Status != (bClosing ? EESQLStatus::Closed : EESQLStatus::Busy)) Fail(TEXT("wrong refusal. ") + What);
				}
				else
				{
					++Hits;
					// A hit keeps the revision it was read at. Only an idle queue may answer from the cache.
					FState* Cut = Cuts.Find(Answer.Revision);
					if (!Op.bCached || Session->NumPending() || !Cut || !Op.Check(Answer, *Cut) ||
						(!Nested && !Op.bAnyRevision && !Op.Check(Answer, Now))) Fail(TEXT("wrong hit. ") + What);
				}
				Nest(Answer.IsSuccess() ? 20 : 3, Op.Serial);
				return;
			}
			if (Op.Ticket > 0)
			{
				if (Op.Ticket <= LastTicket) Fail(TEXT("callback out of order. ") + What);
				LastTicket = Op.Ticket;
			}
			if (Op.bCancelled || Answer.Status == EESQLStatus::Cancelled)
			{
				++Cancelled;
				if (!Op.bCancelled || Answer.Status != EESQLStatus::Cancelled) Fail(TEXT("wrong cancellation. ") + What);
			}
			else
			{
				if (!Op.Check(Answer, Now)) Fail(TEXT("wrong answer. ") + What);
				Cuts.Add(Answer.Revision, Now);
			}
			++Answered;
			Nest(4, Op.Serial);
		}

		void Submit(FOpRef Op, TFunctionRef<int64(FESQLSession::FCallback)> Send)
		{
			const int32 Before = Session->NumPending();
			Op->Step = Step;
			Op->bInline = true;
			Op->Serial = Ops.Add(Op);
			Op->Ticket = Send([this, Op](FESQLResult Answer){ Receive(*Op, Answer); });
			Op->bInline = false;
			if (bFailed) return;
			if ((Op->Ticket == 0) != (Op->Calls == 1)) Fail(Op->What + TEXT(": a zero ticket must mean an answered request"));
			else if (Op->Ticket) ++Accepted;
			if (!Op->bCached && !bClosing && (Op->Ticket == 0) != (bBarrier || Before >= Depth))
				Fail(FString::Printf(TEXT("%s: ticket %lld with %d of %d waiting"), *Op->What, Op->Ticket, Before, Depth));
		}

		void Write(const TCHAR* What, FESQLCommand Command, TFunction<bool(const FESQLResult&, FState&)> Check)
		{
			FOpRef Op = MakeShared<FOp>();
			Op->What = What;
			Op->bWrite = true;
			Op->Check = MoveTemp(Check);
			Submit(Op, [&](FESQLSession::FCallback Reply){ return Session->Write(MoveTemp(Command), MoveTemp(Reply)); });
		}

		void Read(const TCHAR* What, FESQLStatement Query, TFunction<bool(const FESQLResult&, FState&)> Check)
		{
			FOpRef Op = MakeShared<FOp>();
			Op->What = What;
			Op->Check = MoveTemp(Check);
			if (Chance(30) && !Query.MaxReadSteps) Query.MaxReadSteps = 1500;
			Submit(Op, [&](FESQLSession::FCallback Reply){ return Session->Read(MoveTemp(Query), MoveTemp(Reply)); });
		}

		static bool Refuses(const FESQLResult& R, const TCHAR* Reason) { return R.Status == EESQLStatus::Refused && R.Message == Reason && R.Rows.IsEmpty(); }

		static bool Spends(const FESQLResult& R, FState& S, int32 Id, int64 N)
		{
			if (S.Amount[Id] < N) return Refuses(R, TEXT("poor"));
			S.Amount[Id] -= N;
			++S.Log;
			return R.IsSuccess() && R.Changes == 2;
		}

		void RequestWrite()
		{
			const int32 Id = Account(), Other = Account();
			const int64 N = 1 + Pick(60);
			FESQLCommand Command;
			// Every failing command changes a row first. Nothing of it may stay behind, and nothing of its neighbours may go.
			Bind(Bind(Command.Statements.Add_GetRef(Sql(TEXT("UPDATE acct SET amount=amount+:n WHERE id=:id"), 1)), TEXT("n"), N), TEXT("id"), Id);
			switch (Pick(10))
			{
			case 0:
				Command.Statements.Add(Sql(TEXT("UPDATE acct SET amount=-1 WHERE id=1")));
				return Write(TEXT("broken check"), Command, [](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::Constraint; });
			case 1:
				Command.Statements.Add(Sql(TEXT("UPDATE acct SET note='halt' WHERE id=1")));
				return Write(TEXT("full rollback"), Command, [](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::Constraint; });
			case 2:
				Command.Statements.Add(Sql(EndlessScan));
				return Write(TEXT("endless scan"), Command, [](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::Refused; });
			case 3:
				Command.Statements.Add(Sql(TEXT("UPDATE acct SET amount=amount+1 WHERE id=99"), 1, TEXT("missing")));
				return Write(TEXT("missing row"), Command, [](const FESQLResult& R, FState&){ return Refuses(R, TEXT("missing")); });
			case 4:
			{
				const int32 Size = Pick(4000);
				auto& Note = Command.Statements.Add_GetRef(Sql(TEXT("UPDATE acct SET note=:note WHERE id=:id"), 1));
				Note.Parameters.Add(TEXT("note"), FESQLValue::Text(FString::ChrN(Size, 'n')));
				Bind(Note, TEXT("id"), Id);
				return Write(TEXT("note"), Command, [=](const FESQLResult& R, FState& S)
				{
					S.Amount[Id] += N;
					S.Note[Id] = Size;
					return R.IsSuccess() && R.Changes == 2;
				});
			}
			case 5:
			case 6:
				Command.Statements[0].Sql = TEXT("UPDATE acct SET amount=amount-:n WHERE id=:id AND amount>=:n");
				Command.Statements[0].RefusalReason = TEXT("poor");
				Command.Statements.Add(Sql(TEXT("UPDATE log SET n=n+1 WHERE id=1"), 1));
				return Write(TEXT("spend"), Command, [=](const FESQLResult& R, FState& S){ return Spends(R, S, Id, N); });
			case 7:
			{
				// The guard may already be stale when it is sent, or become stale while it waits.
				FOpRef Op = MakeShared<FOp>();
				Op->What = TEXT("guarded move");
				Op->bWrite = true;
				const int64 Seen = Chance(80) ? Now.Amount[Id] : 1000000;
				Op->Check = [=](const FESQLResult& R, FState& S)
				{
					if (S.Amount[Id] != Seen) return Refuses(R, TEXT("stale"));
					if (S.Amount[Id] < N) return Refuses(R, TEXT("poor"));
					S.Amount[Id] -= N;
					S.Amount[Other] += N;
					S.Log += 2;
					return R.IsSuccess() && R.Changes == 4;
				};
				TArray<FESQLNamedCommand> Calls;
				auto& Spend = Calls.AddDefaulted_GetRef();
				Spend.Command = TEXT("spend");
				Spend.Inputs = {{TEXT("id"), FESQLValue::Integer(Id)}, {TEXT("n"), FESQLValue::Integer(N)}};
				auto& Guard = Spend.Preconditions.AddDefaulted_GetRef();
				Guard.Query = TEXT("balance");
				Guard.Inputs = {{TEXT("id"), FESQLValue::Integer(Id)}};
				Guard.Requirement = EESQLRequirement::ScalarEquals;
				Guard.Expected = FESQLValue::Integer(Seen);
				Guard.Refusal = TEXT("stale");
				auto& Grant = Calls.AddDefaulted_GetRef();
				Grant.Command = TEXT("grant");
				Grant.Inputs = {{TEXT("id"), FESQLValue::Integer(Other)}, {TEXT("n"), FESQLValue::Integer(N)}};
				return Submit(Op, [&](FESQLSession::FCallback Reply){ return Session->WriteBatch(Calls, MoveTemp(Reply)); });
			}
			case 8:
			{
				FOpRef Op = MakeShared<FOp>();
				Op->What = TEXT("take");
				Op->bWrite = true;
				Op->Check = [=](const FESQLResult& R, FState& S)
				{
					if (S.Amount[Id] < N) return Refuses(R, TEXT("poor"));
					S.Amount[Id] -= N;
					return R.IsSuccess() && R.Rows.Num() == 1 && R.Rows[0][0] == FESQLValue::Integer(S.Amount[Id]);
				};
				return Submit(Op, [&](FESQLSession::FCallback Reply)
				{
					return Session->WriteNamed(TEXT("take"), {{TEXT("id"), FESQLValue::Integer(Id)}, {TEXT("n"), FESQLValue::Integer(N)}}, MoveTemp(Reply));
				});
			}
			default:
				Command.Statements.Add(Sql(TEXT("UPDATE log SET n=n+1 WHERE id=1"), 1));
				return Write(TEXT("grant"), Command, [=](const FESQLResult& R, FState& S)
				{
					S.Amount[Id] += N;
					++S.Log;
					return R.IsSuccess() && R.Changes == 2;
				});
			}
		}

		void RequestCached()
		{
			FOpRef Op = MakeShared<FOp>();
			Op->What = TEXT("cached read");
			Op->bCached = true;
			FESQLQueryCacheOptions Options;
			const int32 Policy = Pick(4);
			Options.Policy = Policy == 0 ? EESQLCachePolicy::Frame : Policy == 3 ? EESQLCachePolicy::Session : EESQLCachePolicy::UntilChanged;
			Op->bAnyRevision = Policy == 3;
			Options.bAutomaticDependencies = Policy == 1;
			const bool bLog = Chance(30);
			if (Policy == 2) Options.Tables = {bLog ? TEXT("log") : TEXT("acct")};
			const int32 Id = 1 + Pick(2);
			Op->Check = [=](const FESQLResult& R, FState& S)
			{
				return R.IsSuccess() && R.Rows.Num() == 1 && R.Rows[0][0] == FESQLValue::Integer(bLog ? S.Log : S.Amount[Id]);
			};
			TMap<FString, FESQLValue> Inputs;
			if (!bLog) Inputs = UESQLRead::BindInteger(TEXT("id"), Id);
			Submit(Op, [&](FESQLSession::FCallback Reply)
			{
				return Session->ReadCached(bLog ? TEXT("written") : TEXT("balance"), Inputs, Options, MoveTemp(Reply));
			});
		}

		void RequestRead()
		{
			const int32 Id = Account();
			switch (Pick(9))
			{
			case 0:
				return Read(TEXT("too many rows"), Sql(TEXT("SELECT a.id AS x,b.id AS y,c.id AS z FROM acct a,acct b,acct c")),
					[](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::TooManyRows && R.Rows.IsEmpty(); });
			case 1:
			{
				auto Query = Sql(TEXT("SELECT count(*) AS n FROM acct a,acct b"));
				Query.MaxReadSteps = 1;
				return Read(TEXT("one step"), Query, [](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::TimedOut && R.Rows.IsEmpty(); });
			}
			case 2:
				return Read(TEXT("too large"), Sql(Chance(50) ? TEXT("SELECT zeroblob(2000000) AS p") : TEXT("SELECT id,zeroblob(900000) AS p FROM acct")),
					[](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::TooLarge && R.Rows.IsEmpty(); });
			case 3:
				return Read(TEXT("bad column"), Sql(TEXT("SELECT nothing FROM acct")),
					[](const FESQLResult& R, FState&){ return R.Status == EESQLStatus::Failed && R.Rows.IsEmpty(); });
			case 4:
			case 5:
			{
				// Anything from a few of these to a single one holds the worker until the next delivery.
				const int32 Size = Chance(20) ? 600000 : Pick(60000);
				auto Query = Sql(TEXT("SELECT zeroblob(:size) AS p,n FROM log WHERE id=1"));
				return Read(TEXT("large read"), Bind(Query, TEXT("size"), Size), [=](const FESQLResult& R, FState& S)
				{
					return R.IsSuccess() && R.Rows.Num() == 1 && R.Rows[0][0].BlobValue.Num() == Size && R.Rows[0][1] == FESQLValue::Integer(S.Log);
				});
			}
			case 6:
				return Read(TEXT("all accounts"), Sql(TEXT("SELECT id,amount,length(note) AS size FROM acct ORDER BY id")), [](const FESQLResult& R, FState& S)
				{
					bool bSame = R.IsSuccess() && R.Rows.Num() == NumAccounts;
					for (int32 I = 0; bSame && I < NumAccounts; ++I)
						bSame = R.Rows[I][1] == FESQLValue::Integer(S.Amount[I + 1]) && R.Rows[I][2] == FESQLValue::Integer(S.Note[I + 1]);
					return bSame;
				});
			default:
			{
				FOpRef Op = MakeShared<FOp>();
				Op->What = TEXT("balance");
				Op->Check = [=](const FESQLResult& R, FState& S){ return R.IsSuccess() && R.Rows.Num() == 1 && R.Rows[0][0] == FESQLValue::Integer(S.Amount[Id]); };
				return Submit(Op, [&](FESQLSession::FCallback Reply)
				{
					return Session->ReadNamed(TEXT("balance"), UESQLRead::BindInteger(TEXT("id"), Id), MoveTemp(Reply));
				});
			}
			}
		}

		void Request()
		{
			const int32 Kind = Pick(100);
			if (Kind < 35) RequestWrite();
			else if (Kind < 65) RequestRead();
			else RequestCached();
		}

		void CancelAny()
		{
			if (Ops.IsEmpty() || Chance(10))
			{
				// Tickets nobody holds. Positive ones are either delivered long ago or not issued yet.
				for (int64 Ticket : {int64(0), MIN_int64, MAX_int64, int64(-1000000), FMath::Max<int64>(0, LastTicket - Depth * 2 - 2)})
					if (Session->Cancel(Ticket)) Fail(FString::Printf(TEXT("cancelled an unknown ticket %lld"), Ticket));
				return;
			}
			const FOpRef Op = Ops[Ops.Num() - 1 - Pick(FMath::Min(Ops.Num(), Depth * 2))];
			// What a cancelled copy does with its collected values belongs to the save tests.
			if (Op->bCopy) return;
			const bool bTaken = Session->Cancel(Op->Ticket);
			if (bTaken && (Op->Calls || Op->bCancelled || !Op->Ticket)) Fail(Op->What + TEXT(" was cancelled after its answer or twice"));
			// A waiting read can always be taken back. Callbacks of one delivery have left the queue together.
			if (!bTaken && !Op->bWrite && !Op->Calls && !Op->bCancelled && Op->Ticket && !Nested) Fail(Op->What + TEXT(" refused its cancellation"));
			Op->bCancelled |= bTaken;
		}

		void Configure()
		{
			const int32 Kind = Pick(6);
			if (Kind == 0) Session->ClearQueryCache();
			else if (Kind == 1) Session->SetDeliveryBudget(Pick(4), Chance(30) ? 0.01 : 0.0);
			else if (Kind == 2) Session->SetHistoryCapacity(Pick(3) * 40);
			else if (Kind == 3) Session->SetProfiling(Chance(50));
			else if (Kind == 4)
			{
				const bool bIdle = !Session->NumPending();
				if (Session->ConfigureCaches(Chance(30) ? 0 : 1 + Pick(12), Chance(10) ? 0 : 1 + Pick(8), Chance(10) ? 1 : 1 << 20) != bIdle)
					Fail(TEXT("caches were configured on a busy session or refused on an idle one"));
			}
			else
			{
				const int32 Id = Account();
				const bool bIdle = !Session->NumPending();
				const auto R = Session->ReadFrame(TEXT("peek"), UESQLRead::BindInteger(TEXT("id"), Id));
				if (bDurable) Expect(R.Status == EESQLStatus::AccessDenied, TEXT("a durable world answered a frame read"));
				else if (R.Status != EESQLStatus::Busy && (!bIdle || !R.IsSuccess() || R.Rows.Num() != 1 ||
					(!Nested && R.Rows[0][0] != FESQLValue::Integer(Now.Amount[Id])))) Fail(TEXT("wrong frame read ") + R.Message);
			}
		}

		void CheckIdle()
		{
			if (Session->NumPending() || bFailed) return;
			for (int32 Id = 1; Id <= NumAccounts; ++Id)
			{
				const auto* Row = Session->FindRow(TEXT("acct"), FESQLKey({FESQLValue::Integer(Id)}));
				if (!Row || (*Row)[1].IntegerValue != Now.Amount[Id] || (*Row)[2].TextValue.Len() != Now.Note[Id] ||
					Mirror.Amount[Id] != Now.Amount[Id] || Mirror.Note[Id] != Now.Note[Id])
				{
					Fail(FString::Printf(TEXT("resident row %d differs from the model"), Id));
					return;
				}
			}
		}

		void Act()
		{
			// Bursts fill the queue. Calm stretches deliver between two requests, so an answer can come from the cache.
			if (Step % 50 == 0) bCalm = Chance(50);
			if (bCalm && Chance(60))
			{
				Expect(Drain(*Session), TEXT("the queue stopped draining"));
				CheckIdle();
			}
			const int32 Kind = Pick(1000);
			if (Kind < 650) Request();
			else if (Kind < 840) CancelAny();
			else if (Kind < 900) Configure();
			else if (Kind < 960) { Session->Update(); CheckIdle(); }
			else if (Kind < 985) { Expect(Drain(*Session), TEXT("the queue stopped draining")); CheckIdle(); }
			else if (Kind < (bDurable ? 989 : 995))
			{
				// Suspend drops a waiting copy, so let that finish first. Callbacks run inside the barrier, and whatever they
				// request is refused as busy.
				if (Ops.ContainsByPredicate([](const FOpRef& Op){ return Op->bCopy && !Op->Calls; }) && !Expect(Drain(*Session), TEXT("the queue stopped draining"))) return;
				FESQLResult Result;
				{
					const TGuardValue<bool> Guard(bBarrier, true);
					Result = Session->Suspend(60);
				}
				if (!Result.IsSuccess() || Session->NumPending()) { Fail(TEXT("suspend: ") + Result.Message); return; }
				Now.Log += 1000;
				Cuts.Add(Session->GetRevision(), Now);
				CheckIdle();
			}
			else if (Copies < 6)
			{
				++Copies;
				FOpRef Op = MakeShared<FOp>();
				Op->What = TEXT("copy");
				Op->bWrite = Op->bCopy = true;
				Op->Check = [](const FESQLResult& R, FState& S) { S.Log += 1000; return R.IsSuccess(); };
				const int32 Before = Session->NumPending();
				Op->Step = Step;
				Op->bInline = true;
				Op->Serial = Ops.Add(Op);
				Op->Ticket = Session->CopyTo(Folder / FString::Printf(TEXT("copy%d.db"), Copies), [this, Op](FESQLResult Answer){ Receive(*Op, Answer); });
				Op->bInline = false;
				// One copy may exceed the depth by one, so a full queue cannot lock out every save.
				Expect((Op->Ticket == 0) == (Before > Depth), TEXT("a copy was refused with room left, or accepted without"));
			}
		}

		/** Waiting results are charged and released to the byte, or the threshold moves for good. The second read may run
		 * without a delivery exactly while the first one stays below the threshold. */
		bool CheckThreshold(const TCHAR* When)
		{
			if (!Expect(Drain(*Session), TEXT("the queue stopped draining"))) return false;
			Session->SetDeliveryBudget(0);
			const auto Blob = [&](int32 Size, int64& Cost)
			{
				auto Query = Sql(TEXT("SELECT zeroblob(:size) AS p"));
				return Session->Read(Bind(Query, TEXT("size"), Size), [&Cost](FESQLResult R)
				{
					Cost = R.Rows.Num() == 1 ? ESQLResidentCost(R.Rows[0], 0, 0) + R.Columns[0].GetAllocatedSize() + sizeof(FString) : -1;
				});
			};
			int64 Cost = 0;
			Blob(0, Cost);
			if (!Expect(Drain(*Session) && Cost > 0, TEXT("the sample read failed"))) return false;
			// Every payload byte is charged twice, as a value and as a possible key.
			const int32 Below = static_cast<int32>((Threshold - 1 - Cost) / 2);
			for (int32 Extra = 0; Extra < 2; ++Extra)
			{
				FTrace::Marks = 0;
				Blob(Below + Extra, Cost);
				Session->Read(Sql(TEXT("SELECT 'marker' AS m")), {});
				const bool bRan = WaitFor(FTrace::Marks, 1, Extra ? 0.02 : 20);
				Drain(*Session);
				if ((Cost < Threshold) != (Extra == 0)) return Fail(TEXT("the sample read has another cost"));
				if (bRan != (Extra == 0))
					return Fail(FString::Printf(TEXT("%s a result of %lld bytes %s the worker at a threshold of %lld"), When, Cost,
						bRan ? TEXT("did not pause") : TEXT("paused"), Threshold));
			}
			LastTicket = 0;
			for (const auto& Op : Ops) LastTicket = FMath::Max(LastTicket, Op->Ticket);
			return !bFailed;
		}

		void CloseFullQueue()
		{
			while (Session->NumPending() < Depth && !bFailed) Chance(50) ? RequestWrite() : RequestRead();
			const int32 Way = Pick(3);
			const auto CloseIt = [this]{ bClosing = true; Session->Close(); };
			if (Way == 0) CloseIt();
			else
			{
				// Close from a callback or an observer waits for the end of that update.
				if (Way == 1) Session->OnUpdated().AddLambda(CloseIt);
				else Session->WatchAll([CloseIt](int64, TConstArrayView<FESQLDelta>){ CloseIt(); });
				const double Deadline = FPlatformTime::Seconds() + 60;
				while (Session->IsOpen() && FPlatformTime::Seconds() < Deadline)
				{
					if (!Session->NumPending() && !bClosing) CloseIt();
					else Session->Update();
				}
			}
			Expect(!Session->IsOpen() && !Session->NumPending(), TEXT("close left work behind"));
			bClosing = true;
			Request();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressQueueMixTest, "UnrealExtendedSQL.Stress.Queue.RandomMix", ESQL::StressQueue::Flags)

bool FESQLStressQueueMixTest::RunTest(const FString&)
{
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	int32 Accepted = 0, Refused = 0, Cancelled = 0, Hits = 0;
	for (int32 Round = 0; Round < Scaled(5); ++Round)
	{
		const int32 RoundSeed = Seed() * 1000 + Round;
		FMix Mix(*this, RoundSeed, Round % 3 == 2);
		if (!Mix.Run(4000)) return false;
		AddInfo(FString::Printf(TEXT("Seed %d: %d accepted, %d refused, %d cancelled, %d hits"), RoundSeed, Mix.Accepted, Mix.Refused, Mix.Cancelled, Mix.Hits));
		Accepted += Mix.Accepted;
		Refused += Mix.Refused;
		Cancelled += Mix.Cancelled;
		Hits += Mix.Hits;
	}
	return TestTrue(TEXT("The mix reached every kind of answer"), Accepted && Refused && Cancelled && Hits);
}

namespace ESQL::StressQueue
{
	/** A result that reaches the threshold holds the worker until the next Update. Everything sent before that waits together. */
	static void Hold(FESQLSession& Session)
	{
		Session.Read(Sql(TEXT("SELECT zeroblob(1000000) AS p")), {});
	}

	static const TCHAR* TradeSchema = TEXT("CREATE TABLE owner(id INTEGER PRIMARY KEY, gold INTEGER NOT NULL CHECK(gold>=0)) STRICT;")
		TEXT("CREATE TABLE item(id INTEGER PRIMARY KEY AUTOINCREMENT,")
		TEXT(" owner INTEGER NOT NULL REFERENCES owner(id) DEFERRABLE INITIALLY DEFERRED,")
		TEXT(" slot INTEGER NOT NULL, body TEXT NOT NULL DEFAULT '{}', UNIQUE(owner,slot)) STRICT;")
		TEXT("CREATE TRIGGER item_full BEFORE INSERT ON item WHEN new.slot=17 BEGIN SELECT RAISE(ROLLBACK,'full'); END;")
		TEXT("CREATE TRIGGER item_fail BEFORE INSERT ON item WHEN new.slot=18 BEGIN SELECT RAISE(FAIL,'fail'); END;")
		TEXT("CREATE TRIGGER item_abort BEFORE INSERT ON item WHEN new.slot=19 BEGIN SELECT RAISE(ABORT,'abort'); END;")
		TEXT("CREATE TRIGGER item_skip BEFORE INSERT ON item WHEN new.slot=20 BEGIN SELECT RAISE(IGNORE); END;")
		TEXT("WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM n WHERE i<8) INSERT INTO owner SELECT i,100 FROM n;");

	/** One to four statements that may succeed, change nothing, break any kind of rule or run out of steps. */
	static FESQLCommand RandomTrade(FRandomStream& Random)
	{
		static constexpr const TCHAR* Statements[] = {
			TEXT("UPDATE owner SET gold=gold-:pn WHERE id=:pa AND gold>=:pn"),
			TEXT("UPDATE owner SET gold=gold-:pn WHERE id=:pa"),
			TEXT("UPDATE owner SET gold=gold+:pn WHERE id=:pa"),
			TEXT("INSERT INTO item(owner,slot) VALUES(:pa,:ps)"),
			TEXT("INSERT OR REPLACE INTO item(owner,slot,body) VALUES(:pa,:ps,'{\"r\":1}')"),
			TEXT("INSERT OR IGNORE INTO item(owner,slot) VALUES(:pa,:ps)"),
			TEXT("INSERT OR FAIL INTO item(owner,slot) VALUES(:pa,:ps),(:pa,:ps+1),(:pa,:ps+2)"),
			TEXT("INSERT OR ROLLBACK INTO item(owner,slot) VALUES(:pa,:ps)"),
			TEXT("DELETE FROM item WHERE owner=:pa AND slot>:ps"),
			TEXT("DELETE FROM owner WHERE id=:pa"),
			TEXT("INSERT INTO owner VALUES(:pa,:pn)"),
			TEXT("UPDATE item SET body=json_patch(body,json_object('k',:pn)) WHERE owner=:pa"),
			TEXT("UPDATE item SET owner=:pb WHERE owner=:pa"),
			TEXT("UPDATE owner SET id=:pb WHERE id=:pa"),
			TEXT("UPDATE owner SET gold=(WITH RECURSIVE t(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM t) SELECT max(x) FROM t) WHERE id=:pa")
		};
		FESQLCommand Command;
		for (int32 Left = 1 + Random.RandHelper(4); Left > 0; --Left)
		{
			auto& Statement = Command.Statements.Add_GetRef(Sql(Statements[Random.RandHelper(UE_ARRAY_COUNT(Statements))],
				Random.RandHelper(3) ? -1 : 1));
			const TPair<const TCHAR*, int64> Values[] = {{TEXT("pa"), 1 + Random.RandHelper(9)}, {TEXT("pb"), 1 + Random.RandHelper(9)},
				{TEXT("pn"), Random.RandHelper(80)}, {TEXT("ps"), Random.RandHelper(21)}};
			for (const auto& Value : Values)
				if (Statement.Sql.Contains(FString(TEXT(":")) + Value.Key)) Bind(Statement, Value.Key, Value.Value);
		}
		return Command;
	}

	static FString Describe(const FESQLResult& R)
	{
		FString Text = FString::Printf(TEXT("%d/%d/%lld/%s"), int32(R.Status), R.SQLiteCode, R.Changes, *R.Message);
		for (const auto& Row : R.Rows)
			for (const auto& Cell : Row)
				Text += FString::Printf(TEXT("|%d:%lld:%s"), int32(Cell.Type), Cell.IntegerValue, *Cell.TextValue);
		return Text;
	}

	static FString DescribeWorld(FESQLSession& Session)
	{
		FString Text;
		for (const TCHAR* Query : {TEXT("SELECT * FROM owner ORDER BY id"), TEXT("SELECT * FROM item ORDER BY id"), TEXT("SELECT name,seq FROM sqlite_sequence")})
			Session.Read(Sql(Query), [&Text](FESQLResult R){ Text += Describe(R) + TEXT("\n"); });
		if (!Drain(Session)) return TEXT("the queue stopped draining");
		// The resident copy must equal the same rows in SQL, whatever the groups looked like.
		for (const TCHAR* Table : {TEXT("owner"), TEXT("item")})
		{
			TArray<FESQLTableImage> Images;
			Session.CaptureResidents({Table}, Images);
			FESQLResult Rows;
			if (Images.Num()) Rows.Rows = MoveTemp(Images[0].Rows);
			Rows.Rows.Sort([](const auto& A, const auto& B){ return A[0].IntegerValue < B[0].IntegerValue; });
			Text += Describe(Rows) + TEXT("\n");
		}
		for (const auto& Entry : Session.GetHistory(4096))
		{
			FESQLResult Rows;
			Rows.Rows = {Entry.Change.Key.Parts, Entry.Change.Before, Entry.Change.After};
			Text += Entry.Change.Table + Describe(Rows) + TEXT(";");
		}
		Session.ClearHistory();
		return Text;
	}

	static const TCHAR* SinkSchema = TEXT("CREATE TABLE sink(id INTEGER PRIMARY KEY, n INTEGER NOT NULL) STRICT;")
		TEXT("CREATE TRIGGER sink_stop BEFORE UPDATE ON sink WHEN old.id=0 BEGIN SELECT RAISE(ROLLBACK,'stop'); END;")
		TEXT("WITH RECURSIVE t(x) AS (VALUES(0) UNION ALL SELECT x+1 FROM t WHERE x<256) INSERT INTO sink SELECT x,0 FROM t;");

	/** Adds Count to one row, at about 17 steps each. Row zero undoes the whole transaction instead. */
	static FESQLCommand Work(int32 Id, int32 Count)
	{
		FESQLCommand Command;
		auto& Statement = Command.Statements.Add_GetRef(Sql(TEXT("UPDATE sink SET n=n+(WITH RECURSIVE t(x) AS (VALUES(1) UNION ALL")
			TEXT(" SELECT x+1 FROM t WHERE x<:count) SELECT count(*) FROM t) WHERE id=:id"), 1));
		Bind(Bind(Statement, TEXT("count"), Count), TEXT("id"), Id);
		return Command;
	}

	static FESQLProfile GroupProfile(const TCHAR* InitialSchema, int32 GroupSize)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("groups");
		Profile.InitialSchema = InitialSchema;
		Profile.MaxResidentBytes = 1024 * 1024;
		Profile.Limits.MaxGroupSize = GroupSize;
		Profile.Limits.MaxQueueDepth = 1024;
		Profile.Limits.MaxRows = 10000;
		Profile.Limits.ReadTimeoutMs = 60000;
		return Profile;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGroupsMatchSinglesTest, "UnrealExtendedSQL.Stress.Queue.GroupsMatchSingles", ESQL::StressQueue::Flags)

bool FESQLStressGroupsMatchSinglesTest::RunTest(const FString&)
{
	// Commands give the same rows and answers whether they commit one by one or in groups.
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	auto Profile = GroupProfile(TradeSchema, 32);
	Profile.Resident = {{TEXT("owner"), {}, false}, {TEXT("item"), {TEXT("owner")}, false}};
	TSharedPtr<FESQLSession> Single, Grouped;
	if (!TestTrue(TEXT("Open both worlds"), FESQLSession::Open(Profile, Single).IsSuccess() && FESQLSession::Open(Profile, Grouped).IsSuccess())) return false;
	for (const auto& Session : {Single, Grouped})
	{
		Session->SetHistoryCapacity(4096);
		Session->ConfigureCaches(8);
	}
	FRandomStream Random(Seed());
	int32 Sent = 0, Done = 0;
	int64 Commits = 0;
	for (int32 Burst = 0; Burst < Scaled(60); ++Burst)
	{
		TArray<FESQLCommand> Commands;
		for (int32 Left = 1 + Random.RandHelper(40); Left > 0; --Left) Commands.Add(RandomTrade(Random));
		TArray<FString> Alone, Together;
		for (const auto& Command : Commands)
		{
			Single->Write(Command, [&](FESQLResult R){ Done += R.IsSuccess(); Alone.Add(Describe(R)); });
			Drain(*Single);
		}
		Hold(*Grouped);
		FTrace::Reset();
		for (const auto& Command : Commands) Grouped->Write(Command, [&](FESQLResult R){ Together.Add(Describe(R)); });
		Drain(*Grouped);
		Commits += FTrace::Groups;
		Sent += Commands.Num();
		for (int32 I = 0; I < Commands.Num(); ++I)
			if (!Alone.IsValidIndex(I) || !Together.IsValidIndex(I) || Alone[I] != Together[I])
			{
				AddError(FString::Printf(TEXT("Seed %d, burst %d, command %d of %d: %s alone, %s in a group. First statement: %s"), Seed(), Burst, I,
					Commands.Num(), Alone.IsValidIndex(I) ? *Alone[I] : TEXT("no answer"), Together.IsValidIndex(I) ? *Together[I] : TEXT("no answer"),
					*Commands[I].Statements[0].Sql));
				return false;
			}
		if (DescribeWorld(*Single) != DescribeWorld(*Grouped))
		{
			AddError(FString::Printf(TEXT("Seed %d, burst %d: rows, resident rows or history differ"), Seed(), Burst));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("%d commands, %d succeeded, %lld group commits"), Sent, Done, Commits));
	return TestTrue(TEXT("The bursts really ran in groups"), Commits < Sent && Done > Sent / 8);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGroupLimitTest, "UnrealExtendedSQL.Stress.Queue.GroupLimit", ESQL::StressQueue::Flags)

bool FESQLStressGroupLimitTest::RunTest(const FString&)
{
	// 256 commands wait together. Each stays inside its own budget, and none may wait for the work of all the others.
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(GroupProfile(SinkSchema, 256), Session).IsSuccess())) return false;
	constexpr int32 Count = 1500;
	int32 Done = 0;
	bool bInOrder = true;
	Hold(*Session);
	FTrace::Reset();
	for (int32 I = 1; I <= 256; ++I)
		Session->Write(Work(I, Count), [&, I](FESQLResult R){ bInOrder &= R.IsSuccess() && ++Done == I; });
	TestTrue(TEXT("Every command succeeds, in order"), Drain(*Session) && bInOrder && Done == 256);
	const int64 Total = FTrace::Steps, Largest = FTrace::LargestGroup;
	AddInfo(FString::Printf(TEXT("%lld steps, %lld in the largest of %lld groups"), Total, Largest, FTrace::Groups.load()));
	TestTrue(FString::Printf(TEXT("A group ends long before %lld steps, but the largest took %lld"), Total, Largest), Largest * 4 < Total);
	Session->Read(Sql(TEXT("SELECT sum(n) AS n FROM sink")), [&](FESQLResult R)
	{
		TestTrue(TEXT("Every command ran exactly once"), R.IsSuccess() && R.Rows[0][0] == FESQLValue::Integer(256 * Count));
	});
	return Drain(*Session);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRollbackWorkTest, "UnrealExtendedSQL.Stress.Queue.RollbackWork", ESQL::StressQueue::Flags)

bool FESQLStressRollbackWorkTest::RunTest(const FString&)
{
	// A command that undoes the transaction makes its neighbours run again. That may cost a few times their work, not a
	// share of it for each failure in the group.
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(GroupProfile(SinkSchema, 128), Session).IsSuccess())) return false;
	constexpr int32 Count = 1200;
	FTrace::Reset();
	Session->Write(Work(1, Count), {});
	Drain(*Session);
	const int64 Alone = FTrace::Steps;
	int32 Done = 0, Undone = 0;
	Hold(*Session);
	FTrace::Reset();
	for (int32 I = 0; I < 128; ++I)
		Session->Write(Work(I & 1 ? 0 : I + 1, I & 1 ? 1 : Count), [&, I](FESQLResult R)
		{
			if (I & 1) Undone += R.Status == EESQLStatus::Constraint;
			else Done += R.IsSuccess();
		});
	TestTrue(TEXT("Each command gets its own answer"), Drain(*Session) && Done == 64 && Undone == 64);
	const int64 Total = FTrace::Steps;
	AddInfo(FString::Printf(TEXT("%lld steps for %lld of useful work"), Total, Alone * 64));
	TestTrue(FString::Printf(TEXT("64 rollbacks turned %lld steps of work into %lld"), Alone * 64, Total), Total < Alone * 64 * 8);
	Session->Read(Sql(TEXT("SELECT sum(n) AS n FROM sink")), [&](FESQLResult R)
	{
		TestTrue(TEXT("Every survivor counts exactly once"), R.IsSuccess() && R.Rows[0][0] == FESQLValue::Integer(65 * Count));
	});
	return Drain(*Session);
}

namespace ESQL::StressQueue
{
	/** Something slow occupies every background worker, as shader compiling and loading do behind a loading screen. */
	class FBusyBackground
	{
	public:
		FBusyBackground()
		{
			for (int32 Left = 2 * int32(LowLevelTasks::FScheduler::Get().GetNumWorkers()); Left > 0; --Left)
				Tasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [Shared = State]
				{
					++Shared->Running;
					while (!Shared->bFree && FPlatformTime::Seconds() < Shared->GiveUp) FPlatformProcess::SleepNoStats(0.002f);
				}, UE::Tasks::ETaskPriority::BackgroundHigh));
			for (int32 Before = -1; State->Running != Before;)
			{
				Before = State->Running;
				FPlatformProcess::SleepNoStats(0.05f);
			}
		}
		~FBusyBackground()
		{
			State->bFree = true;
			UE::Tasks::Wait(Tasks);
		}
		/** The work gives up by itself, so a session that waits for it cannot hang the test. */
		bool StillBusy() const { return FPlatformTime::Seconds() < State->GiveUp; }

	private:
		struct FState
		{
			std::atomic<bool> bFree{false};
			std::atomic<int32> Running{0};
			const double GiveUp = FPlatformTime::Seconds() + 6;
		};
		TSharedRef<FState> State = MakeShared<FState>();
		TArray<UE::Tasks::FTask> Tasks;
	};

	/** Puts the worker to sleep when each statement starts. It then misses its deadline without having worked at all. */
	class FDescheduled
	{
	public:
		FDescheduled() { sqlite3_auto_extension(Entry()); }
		~FDescheduled() { sqlite3_cancel_auto_extension(Entry()); }

	private:
		static void (*Entry())() { return reinterpret_cast<void (*)()>(reinterpret_cast<void*>(&FDescheduled::Attach)); }
		static int Attach(sqlite3* Db, const char**, const struct sqlite3_api_routines*)
		{
			return sqlite3_trace_v2(Db, SQLITE_TRACE_STMT, [](unsigned, void*, void* Prepared, void*) -> int
			{
				const char* Text = sqlite3_sql(static_cast<sqlite3_stmt*>(Prepared));
				if (Text && FCStringAnsi::Strstr(Text, "sleepy")) FPlatformProcess::SleepNoStats(0.06f);
				return 0;
			}, nullptr);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressBusyBackgroundTest, "UnrealExtendedSQL.Stress.Queue.BusyBackground", ESQL::StressQueue::Flags)

bool FESQLStressBusyBackgroundTest::RunTest(const FString&)
{
	// Suspend and close hold the game thread. They must not also wait for unrelated work that occupies the background.
	using namespace ESQL::StressQueue;
	const FDescheduled Descheduled;
	for (int32 Case = 0; Case < 6; ++Case)
	{
		const bool bQueued = Case % 3 != 0, bLookup = Case % 3 == 2, bClose = Case >= 3;
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open"), FESQLSession::Open(GroupProfile(SinkSchema, 32), Session).IsSuccess())) return false;
		bool bWritten = !bQueued, bCollected = false;
		Session->OnCollect().AddLambda([&](FESQLCommand& Command)
		{
			bCollected = true;
			Command.Statements.Add(Sql(TEXT("UPDATE sink SET n=1 WHERE id=1"), 1));
		});
		FESQLResult Result;
		bool bInTime = false;
		{
			const FBusyBackground Busy;
			// The pipe is idle, or the last frame's write already waits for a background worker, or it sits behind a lookup that
			// a normal worker is still busy with. That worker must not hand the write to the background now.
			if (bLookup)
			{
				auto Lookup = Sql(TEXT("SELECT n,'sleepy' AS s FROM sink WHERE id=2"));
				Lookup.MaxReadSteps = 1500;
				Session->Read(Lookup, {});
			}
			if (bQueued) Session->Write(Work(2, 1), [&](FESQLResult R){ bWritten = R.IsSuccess(); });
			Result = bClose ? Session->Close() : Session->Suspend(3);
			bInTime = Busy.StillBusy();
		}
		const FString What = FString::Printf(TEXT("%s with %s"), bClose ? TEXT("Close") : TEXT("Suspend"),
			bLookup ? TEXT("a write behind a lookup") : bQueued ? TEXT("a queued write") : TEXT("an idle queue"));
		TestTrue(What + TEXT(" waited for unrelated background work. ") + Result.Message, Result.IsSuccess() && bInTime);
		TestTrue(What + TEXT(" wrote everything"), bCollected && (bWritten || !Result.IsSuccess()));
		Session->OnCollect().Clear();
		Session->Close();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressDescheduledReadTest, "UnrealExtendedSQL.Stress.Queue.DescheduledRead", ESQL::StressQueue::Flags)

bool FESQLStressDescheduledReadTest::RunTest(const FString&)
{
	// A busy machine takes the core away for longer than the deadline. A lookup of a few steps is as good as finished and
	// must deliver its answer. A read that never ends must still stop.
	using namespace ESQL::StressQueue;
	const FDescheduled Descheduled;
	auto Profile = GroupProfile(SinkSchema, 32);
	Profile.Limits.ReadTimeoutMs = 50;
	Profile.Limits.MaxReadSteps = MAX_int32;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	for (int32 Capacity = 0; Capacity < 2; ++Capacity)
	{
		Session->ConfigureCaches(Capacity * 8);
		for (int32 I = 0; I < 3; ++I)
			Session->Read(Sql(TEXT("SELECT id,'sleepy' AS s FROM sink WHERE id=7")), [this](FESQLResult R)
			{
				TestTrue(TEXT("A lookup lost its answer to a busy machine. ") + R.Message, R.IsSuccess() && R.Rows.Num() == 1);
			});
		Session->Read(Sql(TEXT("WITH RECURSIVE t(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM t) SELECT count(*) AS n FROM t WHERE 'sleepy'<>''")), [this](FESQLResult R)
		{
			TestTrue(TEXT("An endless read stops at the deadline"), R.Status == EESQLStatus::TimedOut);
		});
		if (!TestTrue(TEXT("Drained"), Drain(*Session))) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressClosedAnswersTest, "UnrealExtendedSQL.Stress.Queue.ClosedAnswers", ESQL::StressQueue::Flags)

bool FESQLStressClosedAnswersTest::RunTest(const FString&)
{
	// A caller that meets a closed world retries in the next one. It must not be told that its arguments are wrong.
	using namespace ESQL::StressQueue;
	auto Profile = GroupProfile(Schema, 32);
	Profile.Tracked = {TEXT("acct")};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	const auto Loaded = Session->LoadContract(TEXT("SELECT amount FROM acct"),
		TEXT(R"({"id":"all","version":1,"mode":"read","cardinality":"many","parameters":[],"columns":[{"id":"out_n","alias":"amount","type":"int64"}]})"));
	if (!TestTrue(Loaded.Message, Loaded.IsSuccess())) return false;
	Session->Close();
	FESQLQueryCacheOptions Listed, Automatic;
	Listed.Policy = Automatic.Policy = EESQLCachePolicy::UntilChanged;
	Listed.Tables = {TEXT("acct")};
	Automatic.bAutomaticDependencies = true;
	FESQLNamedCommand Call;
	Call.Command = TEXT("all");
	const FESQLKey Key({FESQLValue::Integer(1)});
	const TPair<const TCHAR*, TFunction<int64(FESQLSession::FCallback)>> Requests[] = {
		{TEXT("Read"), [&](auto Reply){ return Session->Read(Sql(TEXT("SELECT 1")), MoveTemp(Reply)); }},
		{TEXT("Write"), [&](auto Reply){ return Session->Write(Work(1, 1), MoveTemp(Reply)); }},
		{TEXT("ReadNamed"), [&](auto Reply){ return Session->ReadNamed(TEXT("all"), {}, MoveTemp(Reply)); }},
		{TEXT("WriteNamed"), [&](auto Reply){ return Session->WriteNamed(TEXT("all"), {}, MoveTemp(Reply)); }},
		{TEXT("ReadCached with a table"), [&](auto Reply){ return Session->ReadCached(TEXT("all"), {}, Listed, MoveTemp(Reply)); }},
		{TEXT("ReadCached with automatic tables"), [&](auto Reply){ return Session->ReadCached(TEXT("all"), {}, Automatic, MoveTemp(Reply)); }},
		{TEXT("WriteBatch"), [&](auto Reply){ return Session->WriteBatch({Call}, MoveTemp(Reply)); }},
		{TEXT("PatchJSON"), [&](auto Reply){ return Session->PatchJSON(TEXT("acct"), Key, TEXT("note"), TEXT("{}"), MoveTemp(Reply)); }},
		{TEXT("CopyTo"), [&](auto Reply){ return Session->CopyTo(FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-never.db")), MoveTemp(Reply)); }}
	};
	for (const auto& Request : Requests)
	{
		int32 Calls = 0;
		FESQLResult Answer;
		const int64 Ticket = Request.Value([&](FESQLResult R){ ++Calls; Answer = MoveTemp(R); });
		TestTrue(FString::Printf(TEXT("%s on a closed session answered %d times, status %d %s"), Request.Key, Calls, int32(Answer.Status), *Answer.Message),
			Ticket == 0 && Calls == 1 && Answer.Status == EESQLStatus::Closed);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCommandAfterLookupTest, "UnrealExtendedSQL.Stress.Queue.CommandAfterLookup", ESQL::StressQueue::Flags)

bool FESQLStressCommandAfterLookupTest::RunTest(const FString&)
{
	// Read the price, then buy, in one frame. The purchase must commit without another update, and still not on a normal worker.
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(GroupProfile(SinkSchema, 32), Session).IsSuccess())) return false;
	auto Lookup = Sql(TEXT("SELECT n FROM sink WHERE id=3")), Held = Sql(TEXT("SELECT n,'hold' AS s FROM sink WHERE id=3"));
	Lookup.MaxReadSteps = Held.MaxReadSteps = 1500;
	auto Buy = Work(4, 1);
	Buy.Statements[0].Sql += TEXT(" AND 'marker'<>''");
	int32 Asked = 0, Answers = 0, Successes = 0;
	const auto Count = [&](FESQLResult R){ ++Answers; Successes += R.IsSuccess(); };
	for (int32 Round = 0; Round < Scaled(12); ++Round)
	{
		// The trace holds the normal worker after the first lookup, until everything else is in the queue.
		FTrace::Reset();
		Session->Read(Held, Count);
		for (int32 More = Round % 4; More > 0; --More, ++Asked) Session->Read(Lookup, Count);
		// A long read has background priority too. It takes the same way as the command.
		const bool bRead = Round & 1;
		if (bRead) Session->Read(Sql(TEXT("SELECT count(*) AS n FROM sink a,sink b WHERE a.id<40 AND 'marker'<>''")), Count);
		Session->Write(Buy, Count);
		for (int32 I = 0; I < 5; ++I) Session->Read(Lookup, Count);
		Asked += 7 + int32(bRead);
		const bool bRan = WaitFor(FTrace::Marks, 1 + int32(bRead), 20) && WaitFor(FTrace::Groups, 1, 20);
		if (!TestTrue(FString::Printf(TEXT("Round %d: work behind a lookup waited for another update"), Round), bRan)) return false;
		TestEqual(FString::Printf(TEXT("Round %d: background work on a normal worker"), Round), FTrace::NormalMarks.load(), int64(0));
		TestTrue(TEXT("Every request is answered once"), Drain(*Session) && Answers == Asked && Successes == Asked);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEndingRunTest, "UnrealExtendedSQL.Stress.Queue.EndingRun", ESQL::StressQueue::Flags)

bool FESQLStressEndingRunTest::RunTest(const FString&)
{
	// A command arrives at any moment of the request before it, even while the worker is just leaving. It never needs another
	// update to start. The first rounds leave out the lookups, whose worker has to pass the command on.
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open"), FESQLSession::Open(GroupProfile(SinkSchema, 32), Session).IsSuccess())) return false;
	auto Lookup = Sql(TEXT("SELECT n FROM sink WHERE id=3"));
	Lookup.MaxReadSteps = 1500;
	auto Buy = Work(4, 1);
	Buy.Statements[0].Sql += TEXT(" AND 'marker'<>''");
	int32 Answers = 0, Successes = 0;
	const auto Count = [&](FESQLResult R){ ++Answers; Successes += R.IsSuccess(); };
	FRandomStream Random(Seed());
	const int32 Rounds = Scaled(12000);
	for (int32 Round = 0; Round < Rounds; ++Round)
	{
		const int32 First = Random.RandHelper(Round < Rounds / 2 ? 2 : 3), Gap = Random.RandHelper(80);
		FTrace::Reset();
		if (First == 0) Session->Read(Sql(TEXT("SELECT n FROM sink WHERE id=3")), Count);
		else if (First == 1) Session->Write(Work(5, 1), Count);
		else Session->Read(Lookup, Count);
		for (const double Until = FPlatformTime::Seconds() + Gap * 1e-6; FPlatformTime::Seconds() < Until;) FPlatformProcess::YieldCycles(50);
		Session->Write(Buy, Count);
		const bool bRan = WaitFor(FTrace::Marks, 1, 20);
		const bool bAnswered = Drain(*Session) && Answers == 2 * Round + 2 && Successes == Answers;
		if (bRan && bAnswered && !FTrace::NormalMarks) continue;
		AddError(FString::Printf(TEXT("Seed %d, round %d, a command %d us after %s: %s, %d answers, %d good, %lld on a normal worker"), Seed(), Round, Gap,
			First == 0 ? TEXT("a read") : First == 1 ? TEXT("a command") : TEXT("a lookup"), bRan ? TEXT("started") : TEXT("waited for another update"),
			Answers, Successes, FTrace::NormalMarks.load()));
		return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHandoverTest, "UnrealExtendedSQL.Stress.Queue.Handover", ESQL::StressQueue::Flags)

bool FESQLStressHandoverTest::RunTest(const FString&)
{
	// A normal worker passes the queue on while the game thread suspends, closes, waits for an idle pipe or cancels, a few
	// microseconds sooner or later each time. Nothing may be lost, run twice, reordered or left waiting. Only a barrier may
	// bring background work to a normal worker.
	using namespace ESQL::StressQueue;
	const FTrace Counters;
	FRandomStream Random(Seed());
	int64 Sum = 0;
	int32 Barriers = 0, Closes = 0, Cancelled = 0;
	TSharedPtr<FESQLSession> Session;
	for (int32 Round = 0; Round < Scaled(3000); ++Round)
	{
		const auto Fail = [&](const TCHAR* Why)
		{
			AddError(FString::Printf(TEXT("Seed %d, round %d: %s"), Seed(), Round, Why));
			return false;
		};
		if (!Session)
		{
			Sum = 0;
			auto Profile = GroupProfile(SinkSchema, 1 + Random.RandHelper(8));
			Profile.MaxResidentBytes = Random.RandHelper(2) ? 4096 : 1024 * 1024;
			if (!FESQLSession::Open(Profile, Session).IsSuccess()) return Fail(TEXT("open"));
			if (Random.RandHelper(2)) Session->ConfigureCaches(8);
		}
		FTrace::Reset();
		auto Order = MakeShared<TArray<int32>>();
		auto Bad = MakeShared<int32>(0);
		TArray<TPair<int64, int32>> Tickets;
		const int32 Requests = 1 + Random.RandHelper(12);
		for (int32 I = 0; I < Requests; ++I)
		{
			const auto Reply = [Order, Bad, I](FESQLResult R)
			{
				Order->Add(I);
				*Bad += !R.IsSuccess() && R.Status != EESQLStatus::Cancelled;
			};
			// Mostly lookups first, so that a normal worker starts and then meets something it has to pass on.
			const int32 Kind = I == 0 ? 0 : Random.RandHelper(5);
			if (Kind < 3)
			{
				auto Lookup = Sql(TEXT("SELECT n FROM sink WHERE id=5"));
				Lookup.MaxReadSteps = 1500;
				Tickets.Emplace(Session->Read(Lookup, Reply), 0);
			}
			else if (Kind == 3) Tickets.Emplace(Session->Read(Sql(TEXT("SELECT zeroblob(3000) AS p FROM sink WHERE id=5 AND 'marker'<>''")), Reply), 0);
			else
			{
				const int32 Count = 1 + Random.RandHelper(30);
				auto Command = Work(5, Count);
				Command.Statements[0].Sql += TEXT(" AND 'marker'<>''");
				Tickets.Emplace(Session->Write(Command, Reply), Count);
				Sum += Count;
			}
			if (Random.RandHelper(3) == 0) FPlatformProcess::YieldCycles(Random.RandHelper(60000));
		}
		for (int32 Left = Random.RandHelper(3); Left > 0; --Left)
		{
			auto& Ticket = Tickets[Random.RandHelper(Tickets.Num())];
			if (!Session->Cancel(Ticket.Key)) continue;
			++Cancelled;
			Sum -= Ticket.Value;
		}
		FPlatformProcess::YieldCycles(Random.RandHelper(120000));
		const int32 End = Random.RandHelper(100);
		if (End < 45)
		{
			++Barriers;
			if (!Session->Suspend(60).IsSuccess()) return Fail(TEXT("suspend"));
		}
		else if (End < 55)
		{
			++Closes;
			int64 Final = -1;
			Session->Read(Sql(TEXT("SELECT n FROM sink WHERE id=5")), [&](FESQLResult R){ if (R.IsSuccess()) Final = R.Rows[0][0].IntegerValue; });
			if (!Session->Close().IsSuccess() || Final != Sum) return Fail(TEXT("close lost or repeated a write"));
			Session.Reset();
		}
		else
		{
			if (!Drain(*Session)) return Fail(TEXT("the queue stopped"));
			if (FTrace::NormalMarks) return Fail(TEXT("background work ran on a normal worker"));
			// These two wait for an idle pipe as well.
			if (End < 70 && !Session->ConfigureCaches(Random.RandHelper(9))) return Fail(TEXT("an idle session refused its caches"));
			if (End > 90) Session->LoadContract(TEXT("SELECT 1 AS n"), FString::Printf(
				TEXT(R"({"id":"c%d","version":1,"mode":"read","cardinality":"one","parameters":[],"columns":[{"id":"n","alias":"n","type":"int64"}]})"), Round));
		}
		bool bOrdered = Order->Num() == Requests && !*Bad;
		for (int32 I = 0; bOrdered && I < Requests; ++I) bOrdered = (*Order)[I] == I;
		if (!bOrdered) return Fail(TEXT("an answer is missing, wrong or out of order"));
		if (!Session) continue;
		int64 Now = -1;
		Session->Read(Sql(TEXT("SELECT n FROM sink WHERE id=5")), [&](FESQLResult R){ if (R.IsSuccess()) Now = R.Rows[0][0].IntegerValue; });
		if (!Drain(*Session) || Now != Sum) return Fail(TEXT("a write was lost or repeated"));
	}
	AddInfo(FString::Printf(TEXT("Seed %d: %d suspends, %d closes, %d cancelled"), Seed(), Barriers, Closes, Cancelled));
	return TestTrue(TEXT("Every way to wait was used"), Barriers && Closes && Cancelled);
}

#endif
