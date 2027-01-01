// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPIE.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

/**
 * Random writes, reads, captures and catalog swaps on one play session, compared with an independent model after every
 * step. Damaged and incompatible catalogs, cancelled requests, a full queue and sessions that close with work waiting are
 * part of the sequence. Inspecting must never change what the game sees, and a refused swap must change nothing.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPIETest, "UnrealExtendedSQL.Stress.PIE.RandomInspection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

namespace ESQL::StressPIE
{
	using FCatalog = TMap<int32, int64>; // Mission number to reward.

	struct FState
	{
		int64 Counter = 0;
		int32 Catalog = 0;
		bool operator==(const FState& Other) const { return Counter == Other.Counter && Catalog == Other.Catalog; }
	};

	struct FFixture
	{
		FString Path;
		FCatalog Rows;
		bool bValid = false;
	};

	static FString Digest(const FState& State, const TArray<FFixture>& Files)
	{
		FString Text = LexToString(State.Counter);
		for (const auto& Pair : Files[State.Catalog].Rows) Text += FString::Printf(TEXT(" %d=%lld"), Pair.Key, Pair.Value);
		return Text;
	}

	static FString Digest(const FESQLResult& Result)
	{
		if (!Result.IsSuccess() || Result.Rows.IsEmpty()) return TEXT("failed ") + Result.Message;
		FString Text = LexToString(Result.Rows[0][0].IntegerValue);
		for (const auto& Row : Result.Rows) Text += FString::Printf(TEXT(" %lld=%lld"), Row[1].IntegerValue, Row[2].IntegerValue);
		return Text;
	}
}

bool FESQLStressPIETest::RunTest(const FString&)
{
	using namespace ESQL::StressPIE;
	int32 Seed = 20261223, Scale = 1;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	FRandomStream Random(Seed);
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Stress-PIE-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	const int32 Missions = 24;
	TArray<FFixture> Files;
	const auto Build = [&](const FString& Name, const FCatalog& Rows, const FString& Extra, bool bValid)
	{
		FESQLProfile Source;
		Source.Id = TEXT("fixture");
		Source.InitialSchema = TEXT("CREATE TABLE mission(id INTEGER PRIMARY KEY,reward INTEGER NOT NULL) STRICT;")
			TEXT("CREATE TABLE lore(id INTEGER PRIMARY KEY,body TEXT NOT NULL) STRICT;INSERT INTO lore VALUES(1,'first');");
		for (const auto& Pair : Rows) Source.InitialSchema += FString::Printf(TEXT("INSERT INTO mission VALUES(%d,%lld);"), Pair.Key, Pair.Value);
		Source.InitialSchema += Extra;
		TSharedPtr<FESQLSession> Session;
		if (!FESQLSession::Open(Source, Session).IsSuccess()) return false;
		bool bCopied = false;
		auto& File = Files.AddDefaulted_GetRef();
		File.Path = Root / Name;
		File.Rows = Rows;
		File.bValid = bValid;
		Session->CopyTo(File.Path, [&](FESQLResult Result){ bCopied = Result.IsSuccess(); });
		Session->Close();
		return bCopied;
	};
	FCatalog First;
	for (int32 I = 0; I < Missions; ++I) First.Add(I, 100 + I);
	for (int32 I = 0; I < 5; ++I)
	{
		auto Rows = First;
		if (I) for (auto& Pair : Rows) if (Random.FRand() < .4f) Pair.Value = Random.RandRange(1, 1000000);
		if (!TestTrue(TEXT("Catalog"), Build(FString::Printf(TEXT("valid_%d.db"), I), Rows, {}, true))) return false;
	}
	auto Fewer = First;
	Fewer.Remove(7);
	if (!TestTrue(TEXT("Incompatible catalogs"), Build(TEXT("keys.db"), Fewer, {}, false) &&
		Build(TEXT("schema.db"), First, TEXT("ALTER TABLE lore ADD COLUMN extra TEXT;"), false) &&
		Build(TEXT("version.db"), First, TEXT("PRAGMA user_version=9;"), false) &&
		Build(TEXT("large.db"), First, TEXT("WITH RECURSIVE n(i) AS (SELECT 2 UNION ALL SELECT i+1 FROM n WHERE i<900) INSERT INTO lore SELECT i,printf('%.*c',2000,'x') FROM n;"), false)))
		return false;
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Files[1].Path)) return false;
	const auto Damage = [&](const TCHAR* Name, TFunctionRef<void(TArray<uint8>&)> Change)
	{
		auto Copy = Bytes;
		Change(Copy);
		auto& File = Files.AddDefaulted_GetRef();
		File.Path = Root / Name;
		return FFileHelper::SaveArrayToFile(Copy, *File.Path);
	};
	if (!Damage(TEXT("short.db"), [](auto& Data){ Data.SetNum(Data.Num() * 2 / 3); }) || !Damage(TEXT("empty.db"), [](auto& Data){ Data.Reset(); }) ||
		!Damage(TEXT("noise.db"), [&](auto& Data){ for (int32 I = 100; I < Data.Num(); ++I) Data[I] = uint8(Random.RandHelper(256)); }) ||
		!Damage(TEXT("wal.db"), [](auto& Data){ Data[18] = Data[19] = 2; })) return false;
	Files.AddDefaulted_GetRef().Path = Root / TEXT("missing.db");
	Files.AddDefaulted_GetRef().Path = TEXT("relative.db");

	int32 Reads = 0, Captures = 0, Swaps = 0, RefusedSwaps = 0, Busy = 0, Sessions = 0, Steps = 0;
	for (int32 Round = 0; Round < 6 * Scale; ++Round)
	{
		EFTest::FScopedGameInstance Game;
		auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
		FWorldContext* Context = Game.Get() ? Game.Get()->GetWorldContext() : nullptr;
		if (!TestTrue(TEXT("Game instance"), Owner && Context)) return false;
		Context->WorldType = EWorldType::PIE;
		Context->PIEInstance = Round;
		ON_SCOPE_EXIT { Context->WorldType = EWorldType::Game; };
		FESQLProfile Profile;
		Profile.Id = TEXT("pie_stress");
		if (Round % 2)
		{
			Profile.Storage = EESQLStorage::Durable;
			Profile.Path = Root / FString::Printf(TEXT("world_%d.db"), Round);
		}
		Profile.InitialSchema = TEXT("CREATE TABLE counter(id INTEGER PRIMARY KEY,value INTEGER NOT NULL) STRICT;INSERT INTO counter VALUES(1,0);");
		Profile.CatalogPath = Files[0].Path;
		Profile.MaxImageMB = 1;
		Profile.Limits.MaxQueueDepth = 24;
		Profile.Resident = {FESQLResidentSpec{TEXT("mission"), {}, true}, FESQLResidentSpec{TEXT("counter"), {}, false}};
		TSharedPtr<FESQLSession> Session;
		const auto Opened = Owner->OpenSession(Profile, Session);
		if (!TestTrue(TEXT("Open. ") + Opened.Message, Opened.IsSuccess())) return false;
		++Sessions;
		Session->SetHistoryCapacity(64);

		// Accepted work runs in order. Track the state after every accepted request and what each reply must say.
		FState Tail;
		int32 Waiting = 0, Generation = 0;
		bool bCapturing = false, bSwapping = false;
		FString Failure;
		const auto Fail = [&](const FString& Text) { if (Failure.IsEmpty()) Failure = Text; };
		TMap<int32, int64> Watched;
		for (const auto& Pair : Files[0].Rows) Watched.Add(Pair.Key, Pair.Value);
		Session->WatchTable(TEXT("mission"), [&](int64, TConstArrayView<FESQLDelta> Changes)
		{
			for (const auto& Delta : Changes)
			{
				int64* Known = Watched.Find(int32(Delta.Key[0].IntegerValue));
				if (!Known || Delta.Before.Num() != 2 || Delta.After.Num() != 2 || Delta.Before[1].IntegerValue != *Known) return Fail(TEXT("A watcher missed a catalog change"));
				*Known = Delta.After[1].IntegerValue;
			}
		});
		struct FFrozen { TSharedPtr<FESQLInspection> View; FString Expected; };
		TArray<FFrozen> Views;
		TArray<int64> Tickets;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT value,m.id,m.reward FROM counter CROSS JOIN catalog.mission m ORDER BY m.id");

		const int32 Length = 90;
		for (int32 Step = 0; Step < Length && Failure.IsEmpty(); ++Step, ++Steps)
		{
			const int32 Before = Session->NumPending();
			switch (Random.RandHelper(9))
			{
			case 0: case 1:
			{
				FESQLCommand Command;
				auto& Statement = Command.Statements.AddDefaulted_GetRef();
				const bool bRefused = Random.FRand() < .2f;
				Statement.Sql = bRefused ? TEXT("UPDATE counter SET value=value+100 WHERE id=2") : TEXT("UPDATE counter SET value=value+1 WHERE id=1");
				Statement.ExpectedChanges = 1;
				const int64 Ticket = Session->Write(MoveTemp(Command), [&, bRefused](FESQLResult Result)
				{
					--Waiting;
					if (Result.Status != EESQLStatus::Busy && Result.IsSuccess() == bRefused) Fail(TEXT("A game write changed its outcome. ") + Result.Message);
				});
				++Waiting;
				if (Ticket && !bRefused) ++Tail.Counter;
				break;
			}
			case 2: case 3:
			{
				const FString Expected = Digest(Tail, Files);
				const int64 Ticket = Session->Read(Query, [&, Expected](FESQLResult Result)
				{
					--Waiting;
					++Reads;
					if (Result.Status == EESQLStatus::Cancelled || Result.Status == EESQLStatus::Busy) return;
					if (Digest(Result) != Expected) Fail(FString::Printf(TEXT("A game read returned '%s', expected '%s'"), *Digest(Result).Left(80), *Expected.Left(80)));
				});
				++Waiting;
				if (Ticket) Tickets.Add(Ticket);
				break;
			}
			case 4:
			{
				const FString Expected = Digest(Tail, Files);
				const bool bAllowed = !bCapturing && !bSwapping;
				int32 Replies = 0;
				const int64 Ticket = FESQLPIE::Capture(*Session, [&, Expected](FESQLResult Result, TSharedPtr<FESQLInspection> View)
				{
					--Waiting;
					++Replies;
					bCapturing = false;
					if (Result.IsSuccess() != View.IsValid()) return Fail(TEXT("A capture and its status disagree"));
					if (!View) return;
					++Captures;
					if (Digest(View->Read(Query)) != Expected) Fail(TEXT("A capture shows another moment"));
					Views.Add({View, Expected});
				});
				++Waiting;
				if (Ticket && !bAllowed) Fail(TEXT("Two captures or a capture during a swap were accepted"));
				if (Ticket) { bCapturing = true; Tickets.Add(Ticket); }
				else { ++Busy; bCapturing = !bAllowed && bCapturing; }
				break;
			}
			case 5: case 6:
			{
				const int32 Index = Random.RandHelper(Files.Num());
				const auto& File = Files[Index];
				const bool bSidecar = File.bValid && Random.FRand() < .15f;
				if (bSidecar) FFileHelper::SaveStringToFile(TEXT("busy"), *(File.Path + TEXT("-journal")));
				const bool bGood = File.bValid && !bSidecar;
				const bool bWasSwapping = bSwapping;
				const int64 Ticket = FESQLPIE::SwapCatalog(*Session, File.Path, [&, Index, bGood, bSidecar](FESQLResult Result)
				{
					--Waiting;
					if (Result.Status == EESQLStatus::Busy || Result.Status == EESQLStatus::Refused && bSwapping && bGood) return;
					if (Result.IsSuccess()) ++Swaps; else ++RefusedSwaps;
					if (Result.IsSuccess() != bGood) Fail(FString::Printf(TEXT("Swap to %s: %s"), *Files[Index].Path, *Result.Message));
				});
				++Waiting;
				if (Ticket && bWasSwapping) Fail(TEXT("Two swaps were accepted"));
				if (Ticket)
				{
					bSwapping = true;
					// Deliver this one before touching the sidecar again.
					const double Deadline = FPlatformTime::Seconds() + 20;
					while (Session->NumPending() && FPlatformTime::Seconds() < Deadline)
					{
						Session->Update();
						FPlatformProcess::SleepNoStats(0);
					}
					bSwapping = bCapturing = false;
					if (bGood) { Tail.Catalog = Index; ++Generation; }
				}
				if (bSidecar) IFileManager::Get().Delete(*(File.Path + TEXT("-journal")), true);
				break;
			}
			case 7:
				if (Tickets.Num()) Session->Cancel(Tickets[Random.RandHelper(Tickets.Num())]);
				break;
			default:
				Session->SetDeliveryBudget(Random.RandHelper(3));
				Session->Update();
				break;
			}
			// A frozen view keeps its moment whatever the game does later.
			if (Views.Num() && Random.FRand() < .1f)
			{
				const auto& Item = Views[Random.RandHelper(Views.Num())];
				if (Digest(Item.View->Read(Query)) != Item.Expected) Fail(TEXT("A frozen view changed"));
				if (Views.Num() > 4) Views.RemoveAt(0);
			}
			if (Session->NumPending() == 0)
			{
				Session->SetDeliveryBudget(0);
				Session->Update();
				if (Waiting) Fail(FString::Printf(TEXT("%d callbacks never came"), Waiting));
				for (const auto& Pair : Files[Tail.Catalog].Rows)
				{
					const auto* Row = Session->FindRow(TEXT("mission"), FESQLKey({FESQLValue::Integer(Pair.Key)}));
					if (!Row || (*Row)[1].IntegerValue != Pair.Value || Watched.FindRef(Pair.Key) != Pair.Value) Fail(FString::Printf(TEXT("Resident mission %d differs"), Pair.Key));
				}
				const auto* Row = Session->FindRow(TEXT("counter"), FESQLKey({FESQLValue::Integer(1)}));
				if (!Row || (*Row)[1].IntegerValue != Tail.Counter) Fail(TEXT("The resident counter differs"));
				FESQLPlayInfo Info;
				if (!FESQLPIE::Describe(*Session, Info) || Info.CatalogGeneration != Generation || !FPaths::IsSamePath(Info.Catalog, Files[Tail.Catalog].Path))
					Fail(TEXT("The inspector describes another catalog"));
				Tickets.Reset();
			}
			if (!Failure.IsEmpty()) AddError(FString::Printf(TEXT("Seed %d round %d step %d (%d pending): %s"), Seed, Round, Step, Before, *Failure));
		}
		// Half of the sessions close with work waiting. Every caller still gets one answer.
		FESQLPIE::Capture(*Session, [&](FESQLResult, TSharedPtr<FESQLInspection> View){ --Waiting; if (View) Views.Add({View, Digest(Tail, Files)}); });
		++Waiting;
		const int64 Late = FESQLPIE::SwapCatalog(*Session, Files[Random.RandHelper(Files.Num())].Path, [&](FESQLResult){ --Waiting; });
		++Waiting;
		(void)Late;
		Owner->CloseSession(Profile.Id);
		Session.Reset();
		if (Waiting) AddError(FString::Printf(TEXT("Seed %d round %d: %d callbacks never came after closing"), Seed, Round, Waiting));
		for (const auto& Item : Views)
			if (Digest(Item.View->Read(Query)) != Item.Expected) AddError(FString::Printf(TEXT("Seed %d round %d: a view died with its session"), Seed, Round));
		if (HasAnyErrors()) break;
	}
	AddInfo(FString::Printf(TEXT("Seed %d: %d sessions, %d steps, %d reads, %d captures (%d busy), %d swaps, %d refused swaps"),
		Seed, Sessions, Steps, Reads, Captures, Busy, Swaps, RefusedSwaps));
	return !HasAnyErrors();
}
#endif
