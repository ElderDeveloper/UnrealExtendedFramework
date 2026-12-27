// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSubsystem.h"

// The bundles lie in the content folder of the project, so these tests exist only in the test host.
#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS && ESQL_PROBE

#include "ESQLFileLayer.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "Windows/WindowsHWrapper.h"

namespace ESQL::StressSwitch
{
	/** A throwaway bundle under the test host's content, opened through the public nodes only. */
	struct FBundle
	{
		const FString Id = TEXT("stress_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
		const FString Folder = FPaths::ProjectContentDir() / TEXT("SQL") / Id;
		EFTest::FScopedGameInstance Game;
		UESQLSubsystem* Owner = Game.GetSubsystem<UESQLSubsystem>();
		int32 Scale = 1;
		FString Error;
		bool bReady = false;

		FBundle()
		{
			FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
			bReady = Owner && Put(TEXT("world.sql"), TEXT("CREATE TABLE parent(id INTEGER PRIMARY KEY) STRICT;")
					TEXT("CREATE TABLE child(id INTEGER PRIMARY KEY,parent INTEGER NOT NULL REFERENCES parent(id)) STRICT;")
					TEXT("CREATE TABLE note(id INTEGER PRIMARY KEY,v INTEGER NOT NULL) STRICT;")) &&
				Put(TEXT("profile.json"), FString::Printf(TEXT(R"({"format":1,"id":"%s","databases":{"world":{"storage":"durable"}},"resident":[{"table":"world.note"}]})"), *Id)) &&
				Put(TEXT("contracts.txt"), TEXT("bump\nlook\nchildren")) &&
				Put(TEXT("bump.sql"), TEXT("UPDATE note SET v=v+1 WHERE id=1")) &&
				Put(TEXT("bump.contract.json"), TEXT(R"({"id":"bump","version":1,"mode":"write","parameters":[],"expect_rows":[1]})")) &&
				Put(TEXT("look.sql"), TEXT("SELECT v FROM note WHERE id=1")) &&
				Put(TEXT("look.contract.json"), TEXT(R"({"id":"look","version":1,"mode":"read","cardinality":"one","parameters":[],"columns":[{"id":"v","alias":"v","type":"int64"}]})")) &&
				Put(TEXT("children.sql"), TEXT("SELECT max(id) AS n FROM child")) &&
				Put(TEXT("children.contract.json"), TEXT(R"({"id":"children","version":1,"mode":"read","cardinality":"one","parameters":[],"columns":[{"id":"n","alias":"n","type":"int64"}]})")) &&
				Seed(10);
		}
		~FBundle()
		{
			if (Owner) Owner->CloseProfile(Id, Error);
			IFileManager::Get().DeleteDirectory(*Folder, false, true);
		}
		bool Put(const TCHAR* File, const FString& Text) const { return FFileHelper::SaveStringToFile(Text, *(Folder / File)); }
		bool Seed(int32 Children) const
		{
			return Put(TEXT("seed.sql"), FString::Printf(TEXT("INSERT INTO parent VALUES(1) ON CONFLICT(id) DO NOTHING; INSERT INTO note VALUES(1,0) ON CONFLICT(id) DO NOTHING;")
				TEXT("INSERT INTO child(id,parent) WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<%d) SELECT x,1 FROM c"), Children));
		}
		bool Open(const FString& Slot, bool bCreate = true) { return Owner->OpenDurableProfile(Id, Slot, Error, bCreate); }
		bool Close() { return Owner->CloseProfile(Id, Error); }
		TSharedPtr<FESQLSession> Session() const { return Owner->FindSession(Id); }
		int64 Ask(const TCHAR* Query) const
		{
			const auto Active = Session();
			auto Reply = MakeShared<TOptional<int64>>();
			if (!Active || !Active->ReadNamed(Query, {}, [Reply](FESQLResult R) { *Reply = R.IsSuccess() ? R.Rows[0][0].IntegerValue : -1; })) return -1;
			Drain(Active);
			return Reply->Get(-1);
		}
		static bool Drain(const TSharedPtr<FESQLSession>& Active)
		{
			const double Deadline = FPlatformTime::Seconds() + 15;
			while (Active->IsOpen() && Active->NumPending() && FPlatformTime::Seconds() < Deadline)
			{
				Active->Update();
				FPlatformProcess::SleepNoStats(0);
			}
			return !Active->NumPending();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGrownSaveTest, "UnrealExtendedSQL.Stress.Switch.GrownSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A save that opens can also be switched to, however much the player collected. A broken link is still found among many. */
bool FESQLStressGrownSaveTest::RunTest(const FString&)
{
	using namespace ESQL::StressSwitch;
	FBundle Bundle;
	if (!TestTrue(TEXT("Bundle"), Bundle.bReady && Bundle.Open(TEXT("small")) && Bundle.Close())) return false;
	for (const int32 Rows : {1000, 30000, 200000 * Bundle.Scale})
	{
		const FString Slot = FString::Printf(TEXT("grown_%d"), Rows);
		if (!TestTrue(TEXT("Grow"), Bundle.Seed(Rows) && Bundle.Open(Slot) && Bundle.Close() && Bundle.Open(TEXT("small")))) return false;
		const bool bSwitched = Bundle.Owner->SwitchSQLSave(Bundle.Id, Slot, Bundle.Error);
		TestTrue(FString::Printf(TEXT("Switch to a save with %d linked rows. %s"), Rows, *Bundle.Error), bSwitched);
		TestEqual(TEXT("The switched save answers"), Bundle.Ask(TEXT("children")), int64(bSwitched ? Rows : 10));
		Bundle.Close();
	}
	// Break one link near the end of the largest save.
	const FString Path = Bundle.Owner->GetDurableProfilePath(Bundle.Id, TEXT("grown_30000"));
	sqlite3* Db = nullptr;
	const bool bBroken = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, ESQL::FileLayer::Name()) == SQLITE_OK &&
		sqlite3_exec(Db, "PRAGMA locking_mode=EXCLUSIVE; UPDATE child SET parent=77 WHERE id=29990", nullptr, nullptr, nullptr) == SQLITE_OK;
	sqlite3_close_v2(Db);
	if (!TestTrue(TEXT("Break a link"), bBroken && Bundle.Open(TEXT("small")))) return false;
	const auto Active = Bundle.Session();
	TestFalse(TEXT("A broken link is refused"), Bundle.Owner->SwitchSQLSave(Bundle.Id, TEXT("grown_30000"), Bundle.Error));
	return TestTrue(TEXT("The active save stays"), Bundle.Session() == Active && Active->IsOpen() && Bundle.Ask(TEXT("children")) == 10);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressNextWorldTest, "UnrealExtendedSQL.Stress.Switch.NextWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A callback opens the next world while others still wait, after closing its own or while closing delivers it. None may land there. */
bool FESQLStressNextWorldTest::RunTest(const FString&)
{
	using namespace ESQL::StressSwitch;
	FBundle Bundle;
	if (!TestTrue(TEXT("Bundle"), Bundle.bReady)) return false;
	constexpr int32 Requests = 40, TheGame = INDEX_NONE, ClosedEvent = Requests;
	// Who closes the world and which request opens the next one. With one delivery per update the rest arrives while it closes.
	struct FCase { int32 Closes, Opens, PerUpdate; };
	const FCase Cases[] = {{0, 0, 0}, {7, 7, 0}, {Requests - 1, Requests - 1, 0}, {0, 20, 1}, {0, ClosedEvent, 1},
		{TheGame, 0, 0}, {TheGame, 7, 0}, {TheGame, Requests - 1, 0}};
	for (const FCase& Case : Cases)
	{
		const int32 Index = static_cast<int32>(&Case - Cases);
		const FString First = FString::Printf(TEXT("first_%d"), Index), Next = FString::Printf(TEXT("next_%d"), Index);
		if (!TestTrue(TEXT("Slots"), Bundle.Open(Next) && Bundle.Close() && Bundle.Open(First))) return false;
		const auto Old = Bundle.Session();
		int32 Answered = 0, Strays = 0;
		bool bNext = false;
		Old->SetDeliveryBudget(Case.PerUpdate);
		// The first listener runs last. The checkpoint scheduler listens like this and finds its schedule by profile ID.
		Old->OnClosed().AddLambda([&] { Strays += Bundle.Session().IsValid(); });
		if (Case.Opens == ClosedEvent) Old->OnClosed().AddLambda([&] { bNext = Bundle.Open(Next, false); });
		for (int32 I = 0; I < Requests; ++I)
			Old->WriteNamed(TEXT("bump"), {}, [&, I](FESQLResult Result)
			{
				Answered += Result.IsSuccess();
				// Every Blueprint node finds its session by profile ID. Do the same.
				const auto Active = Bundle.Session();
				if (Active && Active != Old)
				{
					++Strays;
					Active->WriteNamed(TEXT("bump"), {}, {});
				}
				if (I == Case.Closes) Bundle.Close();
				if (I == Case.Opens) bNext = Bundle.Open(Next, false);
			});
		if (Case.Closes == TheGame) Bundle.Close();
		const double Deadline = FPlatformTime::Seconds() + 15;
		while (Old->IsOpen() && FPlatformTime::Seconds() < Deadline)
		{
			Old->Update();
			FPlatformProcess::SleepNoStats(0);
		}
		const FString Where = FString::Printf(TEXT("Case %d. Request %d closes, %d opens (-1 is the game, 40 the closed event). "), Index, Case.Closes, Case.Opens);
		TestEqual(Where + TEXT("Every caller got its real result"), Answered, Requests);
		TestEqual(Where + TEXT("Callbacks inside the next world"), Strays, 0);
		if (!bNext && !TestTrue(Where + TEXT("The next world opens after the last callback. ") + Bundle.Error, Bundle.Open(Next, false))) return false;
		TestEqual(Where + TEXT("The next world is unchanged"), Bundle.Ask(TEXT("look")), int64(0));
		TestTrue(Where + TEXT("The first world kept everything"), Bundle.Close() && Bundle.Open(First, false) && Bundle.Ask(TEXT("look")) == Requests);
		Bundle.Close();
	}

	// Two profiles share the subsystem, which updates one after the other. A closed world is announced at the end, or by the
	// next call that opens or closes one. A listener answers by opening a world at once.
	const FString Side = TEXT("side");
	TMap<FString, bool> Told;
	TArray<TSharedPtr<FESQLSession>> Worlds;
	TFunction<void(const FString&)> Answer;
	FString Named;
	const auto Listen = [&](const TCHAR* Tag, bool bOpen)
	{
		return Bundle.Game.GetSubsystem<UEFMessageSubsystem>()->RegisterListener<FESQLSessionEvent>(FGameplayTag::RequestGameplayTag(FName(Tag)),
			[&, bOpen](FGameplayTag, const FESQLSessionEvent& Event)
			{
				Named = Event.ProfileId;
				Told.Add(Named, bOpen);
				if (bOpen) Worlds.Add(Bundle.Owner->FindSession(Named));
				else if (Answer) Answer(Event.ProfileId);
			});
	};
	auto Ready = Listen(TEXT("Extended.SQL.Ready"), true), Closed = Listen(TEXT("Extended.SQL.Closed"), false);
	ON_SCOPE_EXIT { Ready.Unregister(); Closed.Unregister(); };
	const auto OpenSide = [&]
	{
		FESQLProfile Profile;
		Profile.Id = Side;
		TSharedPtr<FESQLSession> World;
		return Bundle.Owner->OpenSession(Profile, World).IsSuccess();
	};
	for (const bool bRace : {true, false})
	{
		const FString Where = bRace ? TEXT("Two open the same profile. ") : TEXT("Two worlds have closed. ");
		if (!TestTrue(Where + TEXT("Open"), Bundle.Open(TEXT("first_0"), false) && OpenSide())) return false;
		const auto Main = Bundle.Session(), Other = Bundle.Owner->FindSession(Side);
		Answer = [&](const FString& Id)
		{
			if (Id != Bundle.Id) return;
			if (bRace) Bundle.Open(TEXT("next_0"), false);
			else OpenSide();
		};
		bool bSecond = false;
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT 1");
		Other->Read(Query, [&](FESQLResult)
		{
			if (bRace) bSecond = Bundle.Open(TEXT("next_1"), false);
			else Bundle.Owner->CloseProfile(Side, Bundle.Error);
		});
		Main->Read(Query, [&](FESQLResult)
		{
			Bundle.Close();
			// The other world closes inside this callback, so both wait for their message.
			if (!bRace) Bundle.Drain(Other);
		});
		if (!TestTrue(Where + TEXT("Both answer"), Bundle.Drain(Main) && Bundle.Drain(Other))) return false;
		if (!bRace) TestTrue(Where + TEXT("The next world opens. ") + Bundle.Error, Bundle.Open(TEXT("next_0"), false));
		TestFalse(Where + TEXT("The second one is refused"), bSecond);
		for (const auto& World : Worlds)
			TestTrue(Where + World->GetId() + TEXT(" is open and can be found"), !World->IsOpen() || Bundle.Owner->FindSession(World->GetId()) == World);
		for (const auto& Pair : Told)
		{
			const auto Found = Bundle.Owner->FindSession(Pair.Key);
			TestEqual(Where + TEXT("The last message tells whether it is open. ") + Pair.Key, Pair.Value, Found && Found->IsOpen());
		}
		Answer = nullptr;
		Worlds.Reset();
		Bundle.Owner->CloseProfile(Side, Bundle.Error);
		Bundle.Owner->CloseProfile(Bundle.Id.ToUpper(), Bundle.Error);
		TestEqualSensitive(Where + TEXT("The message names the profile exactly"), Named, Bundle.Id);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCollectorTest, "UnrealExtendedSQL.Stress.Switch.ClosingCollector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Closing from inside a collection is refused. A refused close leaves the profile open, reachable and usable. */
bool FESQLStressCollectorTest::RunTest(const FString&)
{
	using namespace ESQL::StressSwitch;
	FBundle Bundle;
	if (!TestTrue(TEXT("Bundle"), Bundle.bReady && Bundle.Open(TEXT("main")))) return false;
	const auto Active = Bundle.Session();
	int32 Calls = 0;
	bool bClosed = false;
	Active->OnCollect().AddLambda([&](FESQLCommand&)
	{
		if (!Calls++) bClosed = Bundle.Close();
	});
	TestTrue(TEXT("Collect"), Active->Suspend().IsSuccess() && Calls == 1);
	TestTrue(TEXT("The answer matches the state"), bClosed != Active->IsOpen());
	TestTrue(TEXT("A session that is still open is still registered"), !Active->IsOpen() || Bundle.Session() == Active);
	TestTrue(TEXT("Play goes on"), Active->WriteNamed(TEXT("bump"), {}, {}) != 0 && Bundle.Ask(TEXT("look")) == 1);
	TestTrue(TEXT("Close later. ") + Bundle.Error, Bundle.Close() && !Active->IsOpen());
	return TestTrue(TEXT("Open again. ") + Bundle.Error, Bundle.Open(TEXT("main"), false) && Bundle.Ask(TEXT("look")) == 1);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressRepeatedSwitchTest, "UnrealExtendedSQL.Stress.Switch.Repeated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A hundred switches. Contracts, resident rows, caches and watchers always belong to the active world and nothing piles up. */
bool FESQLStressRepeatedSwitchTest::RunTest(const FString&)
{
	using namespace ESQL::StressSwitch;
	FBundle Bundle;
	const FString Slots[] = {TEXT("one"), TEXT("two"), TEXT("three")};
	if (!TestTrue(TEXT("Bundle"), Bundle.bReady)) return false;
	for (const FString& Slot : Slots) if (!TestTrue(TEXT("Slot"), Bundle.Open(Slot) && Bundle.Close())) return false;
	// Candidates that must never take over: damaged bytes, another project's world and a world this bundle cannot play.
	const TCHAR* Unusable[] = {TEXT("missing"), TEXT("damaged"), TEXT("foreign"), TEXT("unplayable")};
	const auto Path = [&](const TCHAR* Slot) { return Bundle.Owner->GetDurableProfilePath(Bundle.Id, Slot); };
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("somebody_else");
	Plan.Releases.AddDefaulted_GetRef().Version = 1;
	Plan.Releases[0].Schema = TEXT("CREATE TABLE unrelated(id INTEGER PRIMARY KEY) STRICT;");
	FESQLUpgradeReport Report;
	bool bPrepared = FFileHelper::SaveStringToFile(FString::ChrN(20000, 'x'), *Path(TEXT("damaged"))) &&
		FESQLWorld::Prepare(Plan, {}, Path(TEXT("foreign")), Report).IsSuccess();
	Plan.ProfileId = Bundle.Id;
	bPrepared = bPrepared && FESQLWorld::Prepare(Plan, {}, Path(TEXT("unplayable")), Report).IsSuccess();
	int64 Expected[3] = {};
	if (!TestTrue(TEXT("Unusable candidates"), bPrepared) || !Bundle.Open(Slots[0])) return false;
	DWORD Handles = 0, HandlesNow = 0;
	int64 Memory = 0;
	TArray<TWeakPtr<FESQLSession>> Old;
	for (int32 I = 1; I <= 110 * Bundle.Scale; ++I)
	{
		if (I == 10)
		{
			::GetProcessHandleCount(::GetCurrentProcess(), &Handles);
			Memory = sqlite3_memory_used();
		}
		const FString Where = FString::Printf(TEXT("Switch %d. "), I);
		const auto Before = Bundle.Session();
		int32 Stale = 0, Seen = 0;
		const int64 Handle = Before->WatchTable(TEXT("note"), [&](int64, TConstArrayView<FESQLDelta>) { ++Stale; });
		if (I % 7 == 0)
		{
			for (const TCHAR* Slot : Unusable)
				TestFalse(Where + Slot, Bundle.Owner->SwitchSQLSave(Bundle.Id, Slot, Bundle.Error));
			TestFalse(Where + TEXT("The active slot"), Bundle.Owner->SwitchSQLSave(Bundle.Id, Slots[(I - 1) % 3], Bundle.Error));
			if (!TestTrue(Where + TEXT("A refused switch keeps the world"), Bundle.Session() == Before && Before->IsOpen())) return false;
			Before->WriteNamed(TEXT("bump"), {}, {});
			FBundle::Drain(Before);
			++Expected[(I - 1) % 3];
			if (!TestTrue(Where + TEXT("The world can still be written and watched"), Bundle.Ask(TEXT("look")) == Expected[(I - 1) % 3] && Stale == 1)) return false;
			Stale = 0;
		}
		if (!TestTrue(Where + Bundle.Error, Bundle.Owner->SwitchSQLSave(Bundle.Id, Slots[I % 3], Bundle.Error))) return false;
		const auto Active = Bundle.Session();
		Old.Add(Before);
		TestFalse(Where + TEXT("A watcher does not move to the next world"), Active->Unwatch(Handle));
		const int64 Watch = Active->WatchTable(TEXT("note"), [&](int64, TConstArrayView<FESQLDelta>) { ++Seen; });
		const auto* Row = Active->FindRow(TEXT("note"), FESQLKey({FESQLValue::Integer(1)}));
		FESQLQueryCacheOptions Cache;
		Cache.Policy = EESQLCachePolicy::Session;
		int64 Cached = -1;
		Active->ReadCached(TEXT("look"), {}, Cache, [&](FESQLResult R) { Cached = R.IsSuccess() ? R.Rows[0][0].IntegerValue : -2; });
		FBundle::Drain(Active);
		int64& Value = Expected[I % 3];
		if (!TestTrue(Where + FString::Printf(TEXT("World holds %lld, cached %lld"), Value, Cached), Row && (*Row)[1].IntegerValue == Value && Cached == Value)) return false;
		Active->WriteNamed(TEXT("bump"), {}, {});
		FBundle::Drain(Active);
		++Value;
		if (!TestTrue(Where + FString::Printf(TEXT("Only the active world's watcher ran. %d and %d"), Stale, Seen), Stale == 0 && Seen == 1)) return false;
		Active->Unwatch(Watch);
	}
	::GetProcessHandleCount(::GetCurrentProcess(), &HandlesNow);
	TestTrue(FString::Printf(TEXT("Handles %u to %u"), Handles, HandlesNow), HandlesNow < Handles + 20);
	TestTrue(FString::Printf(TEXT("SQLite memory %lld to %lld"), Memory, sqlite3_memory_used()), sqlite3_memory_used() < Memory + 512 * 1024);
	return TestFalse(TEXT("Every closed session is released"), Old.ContainsByPredicate([](const auto& Weak) { return Weak.IsValid(); }));
}

#endif
