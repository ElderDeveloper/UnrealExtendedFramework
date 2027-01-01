// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLLedger.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::StressLedger
{
	using FCallback = FESQLSession::FCallback;
	using FWorldPtr = TSharedPtr<FESQLSession>;

	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Ledger-") + FGuid::NewGuid().ToString());
		const bool bReady = IFileManager::Get().MakeDirectory(*Root) && FileLayer::Register();
		int32 Seed = 20261223, Scale = 1;
		FESQLWorldPlan Plan;
		FFixture(const TCHAR* Profile, const TCHAR* Schema, const TCHAR* First)
		{
			FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
			FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
			Plan.ProfileId = Profile;
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = Schema;
			Release.WorldSeed = First;
		}
		~FFixture() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		FString File(const FString& Name) const { return Root / Name; }
		bool Make(const FString& Path, const FString& From = {}, bool bRestore = false, FESQLUpgradeReport* Out = nullptr) const
		{
			FESQLUpgradeReport Report;
			const bool bMade = FESQLWorld::Prepare(Plan, From, Path, Report, bRestore).IsSuccess();
			if (Out) *Out = Report;
			return bMade;
		}
		FWorldPtr Open(const FString& Path, const TArray<FString>& Tracked = {}) const
		{
			FESQLProfile Profile;
			Profile.Id = Plan.ProfileId;
			Profile.Path = Path;
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			Profile.Tracked = Tracked;
			FWorldPtr World;
			FESQLSession::Open(Profile, World);
			return World;
		}
		/** Prepare a closed file with SQLite alone. */
		static bool Change(const FString& Path, const FString& Sql)
		{
			sqlite3* Db = nullptr;
			ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
			return sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, FileLayer::Name()) == SQLITE_OK &&
				sqlite3_exec(Db, "PRAGMA locking_mode=EXCLUSIVE; PRAGMA journal_mode=DELETE", nullptr, nullptr, nullptr) == SQLITE_OK &&
				sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr) == SQLITE_OK;
		}
	};

	/** Pump until every awaited reply arrived. */
	static bool Pump(TArrayView<const FWorldPtr> Worlds, TFunctionRef<bool()> Done)
	{
		const double Deadline = FPlatformTime::Seconds() + 30;
		while (!Done())
		{
			if (FPlatformTime::Seconds() > Deadline) return false;
			for (const auto& World : Worlds) if (World) World->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		return true;
	}

	static FESQLResult Wait(TArrayView<const FWorldPtr> Worlds, TFunctionRef<void(FCallback)> Submit)
	{
		// A late reply must not write into a finished frame.
		auto Reply = MakeShared<TOptional<FESQLResult>>();
		Submit([Reply](FESQLResult Result) { *Reply = MoveTemp(Result); });
		return Pump(Worlds, [&] { return Reply->IsSet(); }) ? MoveTemp(Reply->GetValue()) :
			FESQLResult::Error(EESQLStatus::TimedOut, TEXT("No reply."));
	}

	/** A read has 50 ms of real time, which a busy PC can exceed. Only the answer counts here. */
	static FESQLResult Patient(TFunctionRef<FESQLResult()> Ask)
	{
		auto Reply = Ask();
		for (int32 Attempt = 0; Reply.Status == EESQLStatus::TimedOut && Attempt < 20; ++Attempt) Reply = Ask();
		return Reply;
	}

	static int64 Number(const FWorldPtr& World, const FString& Sql)
	{
		FESQLStatement Query;
		Query.Sql = Sql;
		const auto Reply = Patient([&] { return Wait(MakeArrayView(&World, 1), [&](FCallback Done) { World->Read(Query, MoveTemp(Done)); }); });
		return Reply.IsSuccess() && Reply.Rows.Num() == 1 ? Reply.Rows[0][0].IntegerValue : MIN_int64;
	}

	static FESQLCommand Adjust(const FString& Account, int64 Amount)
	{
		FESQLCommand Command;
		auto& Step = Command.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("UPDATE wallet SET credits=credits+:amount WHERE id=:account AND credits+:amount BETWEEN 0 AND 1000000");
		Step.Parameters.Add(TEXT("amount"), FESQLValue::Integer(Amount));
		Step.Parameters.Add(TEXT("account"), FESQLValue::Text(Account));
		Step.ExpectedChanges = 1;
		return Command;
	}

	static FString Quoted(const FString& Text) { return TEXT("'") + Text.Replace(TEXT("'"), TEXT("''")) + TEXT("'"); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressLongLogTest, "UnrealExtendedSQL.Stress.Ledger.LongLog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A log that a slow reader let grow must still be trimmed, or it grows for the rest of the save's life. */
bool FESQLStressLongLogTest::RunTest(const FString&)
{
	using namespace ESQL::StressLedger;
	FFixture Files(TEXT("log"), TEXT("CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT,kind TEXT NOT NULL,v INTEGER NOT NULL) STRICT;")
		TEXT("CREATE INDEX history_kind ON history(kind,v); CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL) STRICT;"),
		TEXT("INSERT INTO wallet VALUES('ada',0) ON CONFLICT(id) DO NOTHING;"));
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const int32 Events = 20000 * Files.Scale, Handled = Events - 1500;
	for (const bool bTracked : {false, true})
	{
		const FString Path = Files.File(bTracked ? TEXT("tracked.db") : TEXT("plain.db"));
		if (!TestTrue(TEXT("Fixture"), Files.Make(Path) && Files.Change(Path, FString::Printf(
			TEXT("INSERT INTO history(kind,v) WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<%d) SELECT 'kill',x%%7 FROM c;")
			TEXT("INSERT INTO esql_cursor VALUES('history','quest',%d),('history','stats',%d)"), Events, Handled, Events)))) return false;
		const FWorldPtr World = Files.Open(Path, bTracked ? TArray<FString>{TEXT("history")} : TArray<FString>());
		if (!TestTrue(TEXT("Open"), World.IsValid())) return false;
		ON_SCOPE_EXIT { World->Close(); };
		FESQLLedger Ledger(World.ToSharedRef());
		// Play continues while the log is trimmed.
		int32 Played = 0, Refused = 0;
		const auto Play = [&] { World->Write(Adjust(TEXT("ada"), 1), [&](FESQLResult R) { ++(R.IsSuccess() ? Played : Refused); }); };
		Play();
		auto Reply = MakeShared<TOptional<FESQLResult>>();
		Ledger.Trim(TEXT("history"), [Reply](FESQLResult R) { *Reply = MoveTemp(R); });
		Play();
		if (!TestTrue(TEXT("Trim answers"), Pump(MakeArrayView(&World, 1), [&] { return Reply->IsSet() && !World->NumPending(); }))) return false;
		const FString Case = bTracked ? TEXT("Tracked log. ") : TEXT("Plain log. ");
		TestTrue(Case + TEXT("Trim ") + (*Reply)->Message, (*Reply)->IsSuccess());
		TestEqual(Case + TEXT("Removed events"), (*Reply)->Changes, int64(Handled));
		TestEqual(Case + TEXT("Unhandled events stay"), Number(World, TEXT("SELECT count(*)*100000+min(id) FROM history")), int64(1500) * 100000 + Handled + 1);
		TestEqual(Case + TEXT("Play during a trim"), Number(World, TEXT("SELECT credits FROM wallet")), int64(2));
		TestTrue(Case + TEXT("Nothing else was refused"), Played == 2 && Refused == 0);
		const auto Again = Wait(MakeArrayView(&World, 1), [&](FCallback Done) { Ledger.Trim(TEXT("history"), MoveTemp(Done)); });
		TestTrue(Case + TEXT("A second trim finds nothing"), Again.IsSuccess() && Again.Changes == 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRefusedCreditTest, "UnrealExtendedSQL.Stress.Ledger.RefusedCredit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** One account that cannot receive money must not hold back what everyone else is owed. */
bool FESQLStressRefusedCreditTest::RunTest(const FString&)
{
	using namespace ESQL::StressLedger;
	FFixture Files(TEXT("bank"), TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL) STRICT;"),
		TEXT("INSERT INTO wallet VALUES('ada',100),('bo',100),('cy',100) ON CONFLICT(id) DO NOTHING;"));
	const FString Home = Files.File(TEXT("home.db")), Away = Files.File(TEXT("away.db"));
	FESQLUpgradeReport From, To;
	if (!TestTrue(TEXT("Fixture"), Files.bReady && Files.Make(Home, {}, false, &From) && Files.Make(Away, {}, false, &To))) return false;
	// Three debits survived a crash before their credits. Ada's account is gone from the other world.
	FString Open = TEXT("UPDATE wallet SET credits=credits-10;");
	for (const TCHAR* Player : {TEXT("ada"), TEXT("bo"), TEXT("cy")})
		Open += FString::Printf(TEXT("INSERT INTO esql_transfer VALUES('%s','move_%s','%s','%s',10,0);"), *From.WorldId, Player, *To.WorldId, Player);
	if (!TestTrue(TEXT("Open debits"), Files.Change(Home, Open) && Files.Change(Away, TEXT("DELETE FROM wallet WHERE id='ada'")))) return false;
	const TArray<FWorldPtr> Worlds = {Files.Open(Home), Files.Open(Away)};
	if (!TestTrue(TEXT("Open"), Worlds[0] && Worlds[1])) return false;
	ON_SCOPE_EXIT { for (const auto& World : Worlds) World->Close(); };
	FESQLLedger Ledger(Worlds[0].ToSharedRef());
	const auto Recover = [&]
	{
		return Patient([&] { return Wait(Worlds, [&](FCallback Done) { Ledger.RecoverTransfers(Worlds[1].ToSharedRef(), To.WorldId, &Adjust, MoveTemp(Done)); }); });
	};
	const auto First = Recover();
	TestFalse(TEXT("The refused credit is reported"), First.IsSuccess());
	TestEqual(TEXT("Everyone else is paid"), Number(Worlds[1], TEXT("SELECT sum(credits) FROM wallet")), int64(220));
	TestEqual(TEXT("Only the refused transfer stays open"), Number(Worlds[0], TEXT("SELECT count(*) FROM esql_transfer WHERE phase=0")), int64(1));
	Recover();
	TestEqual(TEXT("A repeat pays nobody twice"), Number(Worlds[1], TEXT("SELECT sum(credits) FROM wallet")), int64(220));
	FESQLCommand Join;
	Join.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO wallet VALUES('ada',0)");
	Wait(Worlds, [&](FCallback Done) { Worlds[1]->Write(Join, MoveTemp(Done)); });
	TestTrue(TEXT("The debit is still recoverable later"), Recover().IsSuccess() &&
		Number(Worlds[1], TEXT("SELECT credits FROM wallet WHERE id='ada'")) == 10 &&
		Number(Worlds[0], TEXT("SELECT count(*) FROM esql_transfer WHERE phase=0")) == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReceiptsTest, "UnrealExtendedSQL.Stress.Ledger.Receipts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Random numbered purchases, retries, conflicts, gaps, prunes, reopens and restores against an independent account book. */
bool FESQLStressReceiptsTest::RunTest(const FString&)
{
	using namespace ESQL::StressLedger;
	FFixture Files(TEXT("shop"), TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL) STRICT;"), TEXT(""));
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	struct FReply { int64 Price = 0; bool bPaid = false; };
	struct FAccount { int64 Credits = 500, Latest = 0, Floor = 1; TMap<int64, FReply> Book; };
	// Names that only differ in case, spaces, quotes or code points are different people.
	TArray<FString> Names = {TEXT("ada"), TEXT("ADA"), TEXT(" ada"), TEXT("o'neil\"--"), TEXT("a|b;%"), TEXT("\u540d\u524d"), TEXT("\U0001F600"), FString::ChrN(256, 'x')};
	TArray<FAccount> Accounts;
	Accounts.SetNum(Names.Num());
	FString First;
	for (const FString& Name : Names) First += FString::Printf(TEXT("INSERT INTO wallet VALUES(%s,500);"), *Quoted(Name));
	int32 Generation = 0;
	FString Path = Files.File(TEXT("shop0.db"));
	FESQLUpgradeReport Meta;
	if (!TestTrue(TEXT("Fixture"), Files.Make(Path, {}, false, &Meta) && Files.Change(Path, First))) return false;
	FWorldPtr World = Files.Open(Path);
	if (!TestTrue(TEXT("Open"), World.IsValid())) return false;
	ON_SCOPE_EXIT { if (World) World->Close(); };
	auto Ledger = MakeUnique<FESQLLedger>(World.ToSharedRef());
	const FString WorldId = Meta.WorldId;
	int64 Epoch = Meta.Epoch;
	TArray<FAccount> Saved = Accounts;
	FString SavedPath;
	FRandomStream Random(Files.Seed);
	int32 Counts[8] = {};

	const auto Reopen = [&]
	{
		World->Close();
		World = Files.Open(Path);
		if (World) Ledger = MakeUnique<FESQLLedger>(World.ToSharedRef());
		return World.IsValid();
	};
	const auto Send = [&](int32 Who, int64 AtEpoch, int64 Number, int64 Price, FCallback Done)
	{
		Ledger->Submit({WorldId, AtEpoch, Names[Who], Number}, TEXT("buy"), 1, Adjust(Names[Who], -Price), MoveTemp(Done));
	};
	for (int32 Step = 0; Step < 1500 * Files.Scale; ++Step)
	{
		const int32 Who = Random.RandHelper(Names.Num());
		FAccount& Account = Accounts[Who];
		const int32 Action = Random.RandHelper(100);
		const FString Where = FString::Printf(TEXT("Seed %d step %d player %d action %d. "), Files.Seed, Step, Who, Action);
		if (Action < 45)
		{
			// A burst of consecutive numbers, some of them sent twice before any reply arrives.
			const int32 Count = Random.RandRange(1, 6);
			struct FSent { int64 Number, Price; bool bPaid; TOptional<FESQLResult> A, B; bool bTwice; };
			auto Sent = MakeShared<TArray<FSent>>();
			for (int32 I = 0; I < Count; ++I)
			{
				const int64 Price = Random.RandRange(1, 120);
				const bool bPaid = Account.Credits >= Price;
				if (bPaid) Account.Credits -= Price;
				Account.Book.Add(++Account.Latest, {Price, bPaid});
				Account.Floor = FMath::Max(Account.Floor, Account.Latest - 127);
				Sent->Add({Account.Latest, Price, bPaid, {}, {}, Random.FRand() < 0.3f});
			}
			for (int32 I = 0; I < Count; ++I)
			{
				const FSent Item = (*Sent)[I];
				Send(Who, Epoch, Item.Number, Item.Price, [Sent, I](FESQLResult R) { (*Sent)[I].A = MoveTemp(R); });
				if (Item.bTwice) Send(Who, Epoch, Item.Number, Item.Price, [Sent, I](FESQLResult R) { (*Sent)[I].B = MoveTemp(R); });
			}
			if (!TestTrue(Where + TEXT("Replies"), Pump(MakeArrayView(&World, 1), [&]
				{ return !Sent->ContainsByPredicate([](const FSent& S) { return !S.A || (S.bTwice && !S.B); }); }))) return false;
			for (const FSent& Item : *Sent)
				for (const auto* Reply : {&Item.A, Item.bTwice ? &Item.B : &Item.A})
					if (!TestTrue(Where + TEXT("New request ") + (*Reply)->Message, (*Reply)->Status == (Item.bPaid ? EESQLStatus::Completed : EESQLStatus::Refused) &&
						(*Reply)->Changes == int64(Item.bPaid))) return false;
			++Counts[0];
		}
		else if (Action < 75 && Account.Latest)
		{
			const int64 Number = FMath::Max<int64>(1, Account.Latest - Random.RandHelper(140));
			const bool bOther = Random.FRand() < 0.3f;
			const FReply Known = Account.Book.FindRef(Number);
			const auto Reply = Wait(MakeArrayView(&World, 1), [&](FCallback Done) { Send(Who, Epoch, Number, Known.Price + bOther, MoveTemp(Done)); });
			const EESQLStatus Expected = Number < Account.Floor ? EESQLStatus::OutcomeUnknown : bOther ? EESQLStatus::Refused :
				Known.bPaid ? EESQLStatus::Completed : EESQLStatus::Refused;
			if (!TestTrue(Where + FString::Printf(TEXT("Retry of %lld from %lld to %lld gave %s. "), Number, Account.Floor, Account.Latest, *Reply.ToEFResult().Code) + Reply.Message,
				Reply.Status == Expected && (Number < Account.Floor || bOther || (Reply.bReceiptReplay && Reply.Changes == int64(Known.bPaid))))) return false;
			++Counts[Number < Account.Floor ? 1 : bOther ? 2 : 3];
		}
		else if (Action < 82)
		{
			// A gap, the largest number, an older epoch and a foreign world never execute.
			const int32 Kind = Random.RandHelper(4);
			const auto Reply = Wait(MakeArrayView(&World, 1), [&](FCallback Done)
			{
				if (Kind == 3) Ledger->Submit({FGuid::NewGuid().ToString(), Epoch, Names[Who], Account.Latest + 1}, TEXT("buy"), 1, Adjust(Names[Who], -1), MoveTemp(Done));
				else Send(Who, Kind == 2 ? Epoch + (Random.FRand() < 0.5f && Epoch > 1 ? -1 : 1) : Epoch,
					Kind == 0 ? Account.Latest + Random.RandRange(2, 9) : Kind == 1 ? MAX_int64 - 1 : Account.Latest + 1, 1, MoveTemp(Done));
			});
			if (!TestTrue(Where + TEXT("Out of order ") + Reply.Message, Reply.Status == (Kind == 2 ? EESQLStatus::OutcomeUnknown : EESQLStatus::Refused))) return false;
			++Counts[4];
		}
		else if (Action < 88)
		{
			const int32 Keep = Random.RandHelper(129);
			const auto Reply = Wait(MakeArrayView(&World, 1), [&](FCallback Done) { Ledger->Prune({WorldId, Epoch, Names[Who], 0}, Keep, MoveTemp(Done)); });
			if (!TestTrue(Where + TEXT("Prune ") + Reply.Message, Reply.IsSuccess())) return false;
			if (Account.Latest) Account.Floor = FMath::Max(Account.Floor, Account.Latest - Keep + 1);
			++Counts[5];
		}
		else if (Action < 94)
		{
			// Money from elsewhere. A purchase refused before must stay refused.
			const auto Reply = Wait(MakeArrayView(&World, 1), [&](FCallback Done) { World->Write(Adjust(Names[Who], 200), MoveTemp(Done)); });
			if (!TestTrue(Where + TEXT("Deposit"), Reply.IsSuccess())) return false;
			Account.Credits += 200;
		}
		else if (Action < 97)
		{
			if (!TestTrue(Where + TEXT("Reopen"), Reopen())) return false;
			++Counts[6];
		}
		else
		{
			// Save now, or go back to the last save. A restore forgets the lost timeline and starts a new epoch.
			World->Close();
			if (SavedPath.IsEmpty() || Random.FRand() < 0.4f)
			{
				SavedPath = Files.File(FString::Printf(TEXT("save%d.db"), Generation++));
				if (!TestTrue(Where + TEXT("Save"), Files.Make(SavedPath, Path))) return false;
				Saved = Accounts;
			}
			else
			{
				const FString Restored = Files.File(FString::Printf(TEXT("shop%d.db"), Generation++));
				if (!TestTrue(Where + TEXT("Restore"), Files.Make(Restored, SavedPath, true, &Meta))) return false;
				Accounts = Saved;
				for (auto& Each : Accounts) { Each.Latest = 0; Each.Floor = 1; Each.Book.Reset(); }
				Epoch = Meta.Epoch;
				// A second restore of the same save would reuse this epoch number. The restored world becomes the save.
				SavedPath = Restored;
				Saved = Accounts;
				const FString Playing = Files.File(FString::Printf(TEXT("play%d.db"), Generation++));
				if (!TestTrue(Where + TEXT("Play the restored world"), Files.Make(Playing, Restored))) return false;
				Path = Playing;
				++Counts[7];
			}
			World = Files.Open(Path);
			if (!TestTrue(Where + TEXT("Open"), World.IsValid())) return false;
			Ledger = MakeUnique<FESQLLedger>(World.ToSharedRef());
		}
		const int64 Actual = Number(World, TEXT("SELECT credits FROM wallet WHERE id=") + Quoted(Names[Who]));
		if (!TestEqual(Where + TEXT("Balance"), Actual, Accounts[Who].Credits)) return false;
	}
	FString Seen;
	for (const int32 Count : Counts) Seen += FString::Printf(TEXT(" %d"), Count);
	AddInfo(TEXT("New, expired, conflicting, replayed, out of order, pruned, reopened, restored:") + Seen);
	const int64 Rows = Number(World, TEXT("SELECT max(n) FROM (SELECT count(*) AS n FROM esql_request GROUP BY epoch,player)"));
	return TestTrue(TEXT("At most one window of receipts per player"), Rows <= 129);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressTransfersTest, "UnrealExtendedSQL.Stress.Ledger.Transfers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Money moves between three worlds while either side closes at any phase. Nothing is lost or paid twice. */
bool FESQLStressTransfersTest::RunTest(const FString&)
{
	using namespace ESQL::StressLedger;
	FFixture Files(TEXT("bank"), TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL) STRICT;"),
		TEXT("INSERT INTO wallet VALUES('ada',300),('bo',300) ON CONFLICT(id) DO NOTHING;"));
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	constexpr int32 Num = 3;
	TArray<FWorldPtr> Worlds;
	TArray<FString> Paths, Ids;
	int64 Expected[Num][2];
	for (int32 I = 0; I < Num; ++I)
	{
		FESQLUpgradeReport Meta;
		Paths.Add(Files.File(FString::Printf(TEXT("bank%d.db"), I)));
		if (!TestTrue(TEXT("Fixture"), Files.Make(Paths[I], {}, false, &Meta))) return false;
		Ids.Add(Meta.WorldId);
		Worlds.Add(Files.Open(Paths[I]));
		if (!TestTrue(TEXT("Open"), Worlds[I].IsValid())) return false;
		Expected[I][0] = Expected[I][1] = 300;
	}
	const FString Players[] = {TEXT("ada"), TEXT("bo")};
	struct FMove { int32 From, To, Who; int64 Amount; FString Id; };
	TArray<FMove> History;
	TSet<int32> Closing;
	FRandomStream Random(Files.Seed);
	int32 Interrupted = 0, Repeated = 0, Waiting = 0;
	// Declared after everything a callback touches, because closing delivers what is left.
	ON_SCOPE_EXIT { for (const auto& World : Worlds) if (World) World->Close(); };
	for (int32 Step = 0; Step < 80 * Files.Scale; ++Step)
	{
		const FString Where = FString::Printf(TEXT("Seed %d step %d. "), Files.Seed, Step);
		const int32 Batch = Random.RandRange(1, 4);
		Closing.Reset();
		for (int32 I = 0; I < Batch; ++I)
		{
			FMove Move;
			const bool bRepeat = History.Num() && Random.FRand() < 0.35f;
			if (bRepeat) Move = History[Random.RandHelper(History.Num())];
			else
			{
				Move.From = Random.RandHelper(Num);
				Move.To = (Move.From + Random.RandRange(1, Num - 1)) % Num;
				Move.Who = Random.RandHelper(2);
				Move.Amount = Random.RandRange(1, 150);
				Move.Id = FString::Printf(TEXT("move_%d_%d"), Step, I);
			}
			const bool bChanged = bRepeat && Random.FRand() < 0.3f;
			if (!Worlds[Move.From]->IsOpen() || !Worlds[Move.To]->IsOpen()) continue;
			// Cut either side after a random phase. The debit then waits for its recovery.
			const int32 Cut = Random.FRand() < 0.35f ? Random.RandRange(0, 2) : -1;
			const int32 Victim = Random.FRand() < 0.5f ? Move.From : Move.To;
			// The same request can also arrive twice at once.
			for (int32 Copy = Random.FRand() < 0.3f ? 2 : 1; Copy > 0; --Copy)
			{
				++Waiting;
				FESQLLedger(Worlds[Move.From].ToSharedRef()).Transfer(Worlds[Move.To].ToSharedRef(),
					{Ids[Move.From], Ids[Move.To], Move.Id, Players[Move.Who], Move.Amount + bChanged}, &Adjust,
					[&, bChanged, Where](FESQLResult Result)
					{
						--Waiting;
						if (bChanged) TestFalse(Where + TEXT("A changed repeat is refused"), Result.IsSuccess());
					},
					[&, Cut, Victim, Move](EESQLTransferPhase Phase)
					{
						if (Phase == EESQLTransferPhase::Debited && !History.ContainsByPredicate([&](const FMove& Known) { return Known.Id == Move.Id; }))
						{
							History.Add(Move);
							Expected[Move.From][Move.Who] -= Move.Amount;
							Expected[Move.To][Move.Who] += Move.Amount;
						}
						if (int32(Phase) != Cut) return;
						Closing.Add(Victim);
						Worlds[Victim]->Close();
					});
			}
			Repeated += bRepeat;
		}
		if (!TestTrue(Where + TEXT("Every transfer answers"), Pump(Worlds, [&] { return Waiting == 0; }))) return false;
		Interrupted += Closing.Num();
		for (int32 I = 0; I < Num; ++I)
		{
			if (Worlds[I]->IsOpen()) continue;
			Worlds[I] = Files.Open(Paths[I]);
			if (!TestTrue(Where + TEXT("Reopen"), Worlds[I].IsValid())) return false;
		}
		// Recover every pair at once, twice. A recovery that ran out of real time is repeated, as a project would.
		bool bAgain = false;
		for (int32 Pass = 0; Pass < 2 || (bAgain && Pass < 20); ++Pass)
		{
			bAgain = false;
			for (int32 A = 0; A < Num; ++A)
				for (int32 B = 0; B < Num; ++B)
				{
					if (A == B) continue;
					++Waiting;
					FESQLLedger(Worlds[A].ToSharedRef()).RecoverTransfers(Worlds[B].ToSharedRef(), Ids[B], &Adjust, [&, Where](FESQLResult Result)
					{
						--Waiting;
						if (Result.Status == EESQLStatus::TimedOut) bAgain = true;
						else TestTrue(Where + TEXT("Recovery ") + Result.Message, Result.IsSuccess());
					});
				}
			if (!TestTrue(Where + TEXT("Every recovery answers"), Pump(Worlds, [&] { return Waiting == 0; }))) return false;
		}
		for (int32 I = 0; I < Num; ++I)
			for (int32 Who = 0; Who < 2; ++Who)
				if (!TestEqual(Where + FString::Printf(TEXT("World %d account %s"), I, *Players[Who]),
					Number(Worlds[I], TEXT("SELECT credits FROM wallet WHERE id=") + Quoted(Players[Who])), Expected[I][Who])) return false;
	}
	AddInfo(FString::Printf(TEXT("%d transfers, %d repeats, %d interruptions"), History.Num(), Repeated, Interrupted));
	return TestTrue(TEXT("Interruptions and repeats happened"), Interrupted > 0 && Repeated > 0);
}

#endif
