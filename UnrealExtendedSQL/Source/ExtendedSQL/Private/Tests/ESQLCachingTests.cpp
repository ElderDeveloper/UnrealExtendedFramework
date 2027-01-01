// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLRead.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCachingTest, "UnrealExtendedSQL.Session.Caches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCachingTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("cached");
	Profile.InitialSchema = TEXT("CREATE TABLE counts(id INTEGER PRIMARY KEY,qty INTEGER NOT NULL) STRICT;")
		TEXT("INSERT INTO counts VALUES (1,10),(2,20); CREATE TABLE other(id INTEGER PRIMARY KEY) STRICT;");
	Profile.Tracked = {TEXT("counts"), TEXT("other")};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open test session"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const FString Sql = TEXT("SELECT qty FROM counts WHERE id=:id");
	const FString Json = TEXT(R"({"id":"read_qty","version":1,"mode":"read","cardinality":"many",
		"parameters":[{"id":"in_01","name":"id","type":"int64"}],
		"columns":[{"id":"out_01","alias":"qty","type":"int64"}]})");
	if (!TestTrue(TEXT("Install read"), Session->LoadContract(Sql, Json).IsSuccess())) return false;
	if (!TestTrue(TEXT("Enable caches from subsystem"), UESQLCacheLibrary::ConfigureSQLCaches(Game.Get(), Profile.Id, 2, 4))) return false;
	auto Drain = [&]()
	{
		const double Deadline = FPlatformTime::Seconds() + 5;
		while (Session->NumPending() && FPlatformTime::Seconds() < Deadline)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		return TestEqual(TEXT("Drained queue"), Session->NumPending(), 0);
	};
	TArray<int64> Values;
	int32 Cancelled = 0;
	FESQLQueryCacheOptions Options;
	Options.Policy = EESQLCachePolicy::UntilChanged;
	Options.Tables = {TEXT("counts")};
	auto Read = [&](int64 Id)
	{
		return Session->ReadCached(TEXT("read_qty"), UESQLRead::BindInteger(TEXT("id"), Id), Options,
			[&](FESQLResult Result)
		{
			if (Result.Status == EESQLStatus::Cancelled) { ++Cancelled; return; }
			if (TestTrue(TEXT("Typed result"), Result.IsSuccess() && Result.Rows.Num() == 1 &&
				Result.PinIds.Num() == 1 && Result.PinIds[0] == TEXT("out_01")))
				Values.Add(Result.Rows[0][0].IntegerValue);
		});
	};
	auto Write = [&](const TCHAR* Text)
	{
		FESQLCommand Command;
		Command.Statements.AddDefaulted_GetRef().Sql = Text;
		Session->Write(MoveTemp(Command), [this](FESQLResult R){ TestTrue(TEXT("Write committed"), R.IsSuccess()); });
	};
	const int64 First = Read(1);
	const int64 Second = Read(1);
	TestTrue(TEXT("Distinct tickets share a single queued statement"), First && Second && First != Second && Session->NumPending() == 1);
	TestFalse(TEXT("Do not reconfigure a busy connection"), Session->ConfigureCaches(0));
	TestTrue(TEXT("Cancel only one subscriber"), Session->Cancel(First) && !Session->Cancel(First));
	if (!Drain()) return false;
	TestTrue(TEXT("One delivery each"), Cancelled == 1 && Values == TArray<int64>({10}));
	TestTrue(TEXT("Immediate hit"), !Read(1) && Values.Num() == 2);
	Read(2);
	if (!Drain()) return false;
	TestTrue(TEXT("Bindings are fresh"), Values.Num() == 3 && Values.Last() == 20 && Session->GetCacheStats().StatementHits == 1);
	Write(TEXT("INSERT INTO other VALUES(1)"));
	if (!Drain()) return false;
	TestEqual(TEXT("Unrelated table preserves hit"), Read(1), int64(0));
	const TCHAR* Update = TEXT("UPDATE counts SET qty=qty+1 WHERE id=1");
	Write(Update);
	TestTrue(TEXT("Pending write prevents stale hit"), Read(1) != 0);
	Write(Update);
	Read(1);
	if (!Drain()) return false;
	TestTrue(TEXT("Do not merge across a write"), Values == TArray<int64>({10,10,20,10,11,12}));
	FESQLCacheStats Stats;
	TestTrue(TEXT("Shared statistics"), UESQLCacheLibrary::GetSQLCacheStats(Game.Get(), Profile.Id, Stats) &&
		Stats.Coalesced == 1 && Stats.StatementEvictions > 0 && Stats.Statements <= 2 && Stats.ResultBytes > 0);
	Write(Update);
	if (!Drain()) return false;
	TestTrue(TEXT("Dependency invalidated before next read"), Read(1) != 0);
	if (!Drain()) return false;
	TestTrue(TEXT("New value"), !Values.IsEmpty() && Values.Last() == 13);
	Options.Tables = {TEXT("not_tracked")};
	bool bRejected = false;
	Session->ReadCached(TEXT("read_qty"), {}, Options, [&](FESQLResult R){ bRejected = R.Status == EESQLStatus::InvalidArgument; });
	TestTrue(TEXT("Untracked dependencies refused"), bRejected);
	Options.Policy = EESQLCachePolicy::Session;
	Read(1);
	if (!Drain()) return false;
	Write(Update);
	if (!Drain()) return false;
	TestTrue(TEXT("Explicit session snapshot"), !Read(1) && Values.Last() == 13);
	Options.Policy = EESQLCachePolicy::Timed;
	Options.Seconds = 0.001;
	Read(1);
	if (!Drain()) return false;
	FPlatformProcess::SleepNoStats(0.005f);
	TestTrue(TEXT("Expired entry misses"), Read(1) != 0);
	UESQLCacheLibrary::ClearSQLQueryCache(Game.Get(), Profile.Id);
	if (!Drain()) return false;
	TestTrue(TEXT("Clear fences outstanding reads"), Session->GetCacheStats().Results == 0);
	Options.Policy = EESQLCachePolicy::Frame;
	Read(1);
	if (!Drain()) return false;
	TestTrue(TEXT("Frame hit"), !Read(1) && Values.Last() == 14);
	FESQLStatement Invalid;
	Invalid.Sql = Sql;
	Session->Read(Invalid, [this](FESQLResult R){ TestTrue(TEXT("No carryover binding"), R.Status == EESQLStatus::InvalidArgument); });
	Invalid.Sql = Update;
	Session->Read(Invalid, [this](FESQLResult R){ TestFalse(TEXT("Pooled write cannot become read"), R.IsSuccess()); });
	Invalid.Sql = TEXT("SELECT 1; SELECT 2;");
	Session->Read(Invalid, [this](FESQLResult R){ TestFalse(TEXT("Tail rejected"), R.IsSuccess()); });
	if (!Drain()) return false;
	TestTrue(TEXT("Tiny result budget"), Session->ConfigureCaches(1, 1, 1));
	Read(1);
	if (!Drain()) return false;
	TestEqual(TEXT("Oversized result not retained"), Session->GetCacheStats().Results, 0);
	TestTrue(TEXT("Pool released before closing"), Session->Close().IsSuccess() && Session->GetCacheStats().Statements == 0);
	return true;
}

#endif
