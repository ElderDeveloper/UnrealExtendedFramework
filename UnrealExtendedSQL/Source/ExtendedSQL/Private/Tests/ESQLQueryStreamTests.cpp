// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPages.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS
#include "ESQLReactive.h"
#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLQueryStreamTest, "UnrealExtendedSQL.Session.QueryStreams",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLQueryStreamTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("stream");
	Profile.Tracked = {TEXT("scores"), TEXT("teams"), TEXT("extra")};
	Profile.InitialSchema = TEXT("CREATE TABLE scores(id INTEGER PRIMARY KEY, team INTEGER NOT NULL) STRICT;")
		TEXT("CREATE TABLE teams(id INTEGER PRIMARY KEY, name TEXT NOT NULL) STRICT;")
		TEXT("CREATE VIEW totals AS SELECT s.id AS id,t.name FROM scores s JOIN teams t ON s.team=t.id;")
		TEXT("CREATE TABLE extra(id INTEGER PRIMARY KEY) STRICT; CREATE TABLE unseen(id INTEGER PRIMARY KEY) STRICT;")
		TEXT("INSERT INTO teams VALUES(1,'a'); INSERT INTO scores VALUES(1,1),(2,1),(3,1),(4,1),(5,1);");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open query stream"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const auto Install = [&](const FString& Sql, const FString& Spec)
	{
		const auto R = Session->LoadContract(Sql, Spec);
		return TestTrue(TEXT("Read contract. ") + R.Message, R.IsSuccess());
	};
	const FString Spec = TEXT(R"({"id":"merged","version":1,"mode":"read","cardinality":"many",
		"parameters":[],"columns":[{"id":"key","alias":"id","type":"int64"}]})");
	if (!Install(TEXT("SELECT id FROM totals ORDER BY id"), Spec) ||
		!Install(TEXT("SELECT id FROM unseen"), Spec.Replace(TEXT("merged"), TEXT("untracked"))) ||
		!Install(TEXT("SELECT id FROM scores WHERE :after IS NULL OR id>:after ORDER BY id LIMIT :page_size"),
			TEXT(R"({"id":"browse","version":1,"mode":"read","cardinality":"many",
			"parameters":[{"name":"after","id":"position","type":"int64?"},{"name":"page_size","id":"limit_n","type":"int64"}],
			"columns":[{"id":"key","alias":"id","type":"int64"}]})"))) return false;
	const auto Drain = [&]()
	{
		const double Deadline = FPlatformTime::Seconds() + 5;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		} while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
		return TestEqual(TEXT("Drain"), Session->NumPending(), 0);
	};
	FESQLDependencies Depends;
	TestTrue(TEXT("Physical tables behind view"), UESQLCacheLibrary::GetSQLQueryDependencies(Game.Get(), Profile.Id,
		TEXT("merged"), Depends) && !Depends.bAnyCommit && Depends.Tracked == TArray<FString>{TEXT("scores"), TEXT("teams")});
	TestTrue(TEXT("Fallback for untracked data"), Session->GetQueryDependencies(TEXT("untracked"), Depends) && Depends.bAnyCommit);
	int32 Merged = 0, Loose = 0;
	auto Watch = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), TEXT("merged"), {}, {},
		[&](FESQLResult Answer){ if (Answer.IsSuccess()) ++Merged; }, true);
	auto Other = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), TEXT("untracked"), {}, {},
		[&](FESQLResult Answer){ if (Answer.IsSuccess()) ++Loose; }, true);
	FESQLQueryCacheOptions Cache;
	Cache.Policy = EESQLCachePolicy::UntilChanged;
	Cache.bAutomaticDependencies = true;
	auto Cached = [&](){ return Session->ReadCached(TEXT("merged"), {}, Cache, [](FESQLResult){}); };
	const auto Write = [&](const TCHAR* Sql)
	{
		FESQLCommand Body;
		Body.Statements.AddDefaulted_GetRef().Sql = Sql;
		Session->Write(MoveTemp(Body), [this](FESQLResult R){ TestTrue(TEXT("Write"), R.IsSuccess()); });
		Drain();
	};
	Drain();
	Cached();
	Drain();
	Write(TEXT("INSERT INTO extra VALUES(1)"));
	TestTrue(TEXT("Unrelated edit preserves cache and skips tracked refresh"), Merged == 1 && Loose == 2 && Cached() == 0);
	Write(TEXT("UPDATE teams SET name='b'"));
	TestTrue(TEXT("Join invalidation"), Merged == 2 && Cached() != 0);
	Drain();
	Watch.Reset();
	Other.Reset();
	TestTrue(TEXT("Set delivery budget"), UESQLCacheLibrary::SetSQLDeliveryBudget(Game.Get(), Profile.Id, 1));
	int32 Delivered = 0;
	for (int32 I = 0; I < 4; ++I)
		Session->ReadNamed(TEXT("merged"), {}, [&](FESQLResult){ ++Delivered; });
	FPlatformProcess::SleepNoStats(.025f);
	Session->Update();
	TestTrue(TEXT("One group per update"), Delivered <= 1 && Session->NumPending() >= 3);
	TestTrue(TEXT("All deferred callbacks finish"), Drain() && Delivered == 4);
	Session->SetDeliveryBudget(0);
	FESQLPageOptions Options;
	Options.Query = TEXT("browse");
	Options.PageSize = 2;
	auto& Key = Options.Keys.AddDefaulted_GetRef();
	Key.FieldId = TEXT("key");
	Key.Parameter = TEXT("after");
	auto* Pages = UESQLReadPages::ReadPages(Game.Get(), Profile.Id, Options);
	TArray<int64> Values;
	int32 Calls = 0;
	Pages->OnPageNative.AddLambda([&](const TArray<FESQLRecord>& Records, const FESQLPageProgress& Progress, const FEFResult&)
	{
		for (const auto& Record : Records) Values.Add(Record.Values[0].IntegerValue);
		++Calls;
		TestEqual(TEXT("Progress"), Progress.Delivered, int64(Values.Num()));
	});
	Pages->Activate();
	TestTrue(TEXT("Lookahead without duplicates"), Drain() && Calls == 3 && Values == TArray<int64>{1,2,3,4,5} && Pages->IsFinished());
	Options.bAutoAdvance = false;
	auto* Manual = UESQLReadPages::ReadPages(Game.Get(), Profile.Id, Options);
	int32 Seen = 0;
	Manual->OnPageNative.AddLambda([&](const TArray<FESQLRecord>& Rows, const FESQLPageProgress&, const FEFResult&){ Seen += Rows.Num(); });
	Manual->Activate();
	Drain();
	Write(TEXT("DELETE FROM scores WHERE id=4"));
	TestTrue(TEXT("A revision change rejects continuation"), Manual->RequestNextSQLPage() && Drain() && Manual->IsFinished() && Seen == 2);
	auto* Cancelled = UESQLReadPages::ReadPages(Game.Get(), Profile.Id, Options);
	Cancelled->Activate();
	Cancelled->Cancel();
	TestTrue(TEXT("Cancel pending read"), Drain() && Cancelled->IsFinished());
	return true;
}

#endif
