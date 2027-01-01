// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPacks.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::StressPacks
{
	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Packs-") + FGuid::NewGuid().ToString());
		const bool bReady = IFileManager::Get().MakeDirectory(*Root) && FileLayer::Register();
		int32 Files = 0;
		~FFixture() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		FString Next() { return Root / FString::Printf(TEXT("%d.db"), ++Files); }
		static bool Change(const FString& Path, const FString& Sql, bool bCreate = false)
		{
			sqlite3* Db = nullptr;
			ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
			return sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE | (bCreate ? SQLITE_OPEN_CREATE : 0), FileLayer::Name()) == SQLITE_OK &&
				sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr) == SQLITE_OK;
		}
		static FString Rows(const FString& Path, const FString& Sql)
		{
			FString Out;
			sqlite3* Db = nullptr;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); sqlite3_close_v2(Db); };
			if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READONLY, FileLayer::Name()) != SQLITE_OK ||
				sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr) != SQLITE_OK) return FString(TEXT("unreadable ")) + UTF8_TO_TCHAR(sqlite3_errmsg(Db));
			while (sqlite3_step(Stmt) == SQLITE_ROW)
				for (int I = 0; I < sqlite3_column_count(Stmt); ++I) Out += FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(sqlite3_column_text(Stmt, I)))) + TEXT("|");
			return Out;
		}
	};

	/** One pack as its author sees it: living IDs, and every ID it ever retired with its present answer. */
	struct FPackModel
	{
		FString Id;
		int32 Version = 1, Serial = 0, Order = 0;
		TArray<FString> Items;
		TMap<FString, FString> Retired;

		FESQLPack Build() const
		{
			FESQLPack Pack;
			Pack.Id = Id;
			Pack.Version = Version;
			Pack.Order = Order;
			for (const FString& Item : Items)
				Pack.Changes.Add({TEXT("item"), {FESQLValue::Text(Item)}, EESQLPackEdit::Add, {{TEXT("price"), FESQLValue::Integer(Version)}}});
			// The base item belongs to nobody, so every pack may tune it.
			Pack.Changes.Add({TEXT("item"), {FESQLValue::Text(TEXT("coin"))}, EESQLPackEdit::Set, {{TEXT("price"), FESQLValue::Integer(Order + 10)}}});
			for (const auto& Pair : Retired) Pack.Renames.Add({TEXT("item"), Pair.Key, Pair.Value});
			return Pack;
		}
		void Update(FRandomStream& Random)
		{
			++Version;
			for (int32 Count = Random.RandRange(1, 3); Count > 0; --Count)
			{
				const int32 Index = Random.RandHelper(Items.Num());
				const bool bCut = Items.Num() > 2 && Random.FRand() < 0.3f;
				const FString Old = Items[Index], New = bCut ? FString() : FString::Printf(TEXT("%s:item_%d"), *Id, ++Serial);
				if (bCut) Items.RemoveAt(Index);
				else Items[Index] = New;
				for (auto& Pair : Retired) if (Pair.Value == Old) Pair.Value = New;
				Retired.Add(Old, New);
			}
			Items.Add(FString::Printf(TEXT("%s:item_%d"), *Id, ++Serial));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPacksTest, "UnrealExtendedSQL.Stress.Upgrade.ReturningPacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** Packs leave, come back renamed and are updated while a world is played on. Its rows wait for their pack and are never lost. */
bool FESQLStressPacksTest::RunTest(const FString&)
{
	using namespace ESQL::StressPacks;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	int32 Base = 20261223, Scale = 1, Waited = 0, Returned = 0, Refused = 0;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Base);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	for (int32 Round = 0; Round < 9 * Scale; ++Round)
	{
		const int32 Seed = Base + Round;
		FRandomStream Random(Seed);
		// Names that contain each other must stay separate namespaces.
		TArray<FPackModel> Packs;
		for (const TCHAR* Id : {TEXT("win"), TEXT("winter"), TEXT("winter_2"), TEXT("er")})
		{
			auto& Pack = Packs.AddDefaulted_GetRef();
			Pack.Id = Id;
			Pack.Order = Random.RandRange(-5, 5);
			for (int32 I = 0; I < 3; ++I) Pack.Items.Add(FString::Printf(TEXT("%s:item_%d"), Id, ++Pack.Serial));
		}
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("modded");
		auto& Release = Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = TEXT("CREATE TABLE owned(id INTEGER PRIMARY KEY,item TEXT,token TEXT) STRICT;");
		// The most dangerous policy: a removed definition takes its row along. Waiting rows must not be touched by it.
		Release.References.Add({TEXT("owned"), TEXT("item"), TEXT("item"), TEXT("id"), EESQLRemoved::Drop, {}});
		FESQLReference Token{TEXT("owned"), TEXT("token"), TEXT("item"), TEXT("id"), EESQLRemoved::Clear, {}};
		Token.Prefix = TEXT("use/");
		Token.SuffixSeparator = TEXT("|");
		Release.References.Add(Token);
		FESQLWorldPlan Source = Plan;
		Source.CatalogPath = Files.Next();
		if (!Files.Change(Source.CatalogPath, TEXT("CREATE TABLE item(id TEXT PRIMARY KEY,price INTEGER NOT NULL) STRICT;INSERT INTO item VALUES('coin',1)"), true)) return false;

		struct FRow { FString Item, Token; };
		TMap<int32, FRow> Model;
		TMap<FString, int32> Played; // The version this world last saw of every pack.
		FString World;
		int32 Serial = 0;
		for (int32 Step = 0; Step < 25; ++Step)
		{
			const FString Where = FString::Printf(TEXT("Seed %d step %d. "), Seed, Step);
			TArray<FESQLPack> Enabled;
			TSet<FString> Active;
			for (auto& Pack : Packs)
			{
				if (Random.FRand() < 0.35f) Pack.Update(Random);
				if (Random.FRand() < 0.35f) continue;
				Enabled.Add(Pack.Build());
				Active.Add(Pack.Id);
			}
			Plan.CatalogPath = Files.Next();
			FESQLPackReport Composed;
			auto Result = FESQLPacks::Compose(Source, Enabled, Plan.CatalogPath, Composed);
			if (!TestTrue(Where + TEXT("Compose. ") + Result.Message, Result.IsSuccess() && Composed.Applied.Num() == Enabled.Num())) return false;
			TArray<FString> Missing;
			for (const auto& Pair : Played) if (!Active.Contains(Pair.Key)) Missing.Add(Pair.Key);
			FESQLUpgradeReport Report;
			Plan.AllowMissingPacks.Reset();
			if (Missing.Num())
			{
				// The player is asked every time, and nothing is published before the answer.
				const FString Early = Files.Next();
				++Refused;
				if (!TestTrue(Where + TEXT("Ask for the missing packs"), FESQLWorld::Prepare(Plan, World, Early, Report).Status == EESQLStatus::PackMissing &&
					Report.MissingPacks.Num() == Missing.Num() && !FPaths::FileExists(Early))) return false;
				Plan.AllowMissingPacks.Append(Missing);
			}
			const FString Next = Files.Next();
			Result = FESQLWorld::Prepare(Plan, World, Next, Report);
			if (!TestTrue(Where + TEXT("Open. ") + Result.Message, Result.IsSuccess())) return false;
			World = Next;

			// Independent expectation: an active pack applies its answers, a missing one changes nothing.
			const auto Answer = [&](const FString& Item) -> FString
			{
				for (const auto& Pack : Packs)
					if (Active.Contains(Pack.Id))
						if (const FString* To = Pack.Retired.Find(Item)) return *To;
				return Item;
			};
			int32 Waiting = 0;
			for (auto It = Model.CreateIterator(); It; ++It)
			{
				auto& Row = It.Value();
				const FString Item = Answer(Row.Item);
				if (Item.IsEmpty()) { It.RemoveCurrent(); continue; }
				if (Item != Row.Item) ++Returned;
				Row.Item = Item;
				if (!Row.Token.IsEmpty()) Row.Token = Answer(Row.Token);
				FString Owner, Name;
				Waiting += Row.Item.Split(TEXT(":"), &Owner, &Name) && !Active.Contains(Owner);
			}
			Waited += Waiting;
			FString Expected;
			Model.KeySort([](int32 A, int32 B) { return A < B; });
			for (const auto& Pair : Model)
				Expected += FString::Printf(TEXT("%d|%s|%s|"), Pair.Key, *Pair.Value.Item, Pair.Value.Token.IsEmpty() ? TEXT("-") : *(TEXT("use/") + Pair.Value.Token + TEXT("|x|y")));
			if (!TestEqualSensitive(Where + TEXT("Rows"), Files.Rows(World, TEXT("SELECT id,item,coalesce(token,'-') FROM owned ORDER BY id")), Expected)) return false;
			for (const auto& Pack : Enabled) Played.Add(Pack.Id, Pack.Version);

			// Play with what is installed today.
			TArray<FString> Shop = {TEXT("coin")};
			for (const auto& Pack : Packs) if (Active.Contains(Pack.Id)) Shop.Append(Pack.Items);
			FString Play;
			for (int32 Count = Random.RandRange(1, 5); Count > 0; --Count)
			{
				const FRow Row{Shop[Random.RandHelper(Shop.Num())], Random.FRand() < 0.5f ? Shop[Random.RandHelper(Shop.Num())] : FString()};
				Model.Add(++Serial, Row);
				Play += FString::Printf(TEXT("INSERT INTO owned VALUES(%d,'%s',%s);"), Serial, *Row.Item, Row.Token.IsEmpty() ? TEXT("NULL") : *(TEXT("'use/") + Row.Token + TEXT("|x|y'")));
			}
			if (!TestTrue(Where + TEXT("Play"), Files.Change(World, Play))) return false;

			// An older or silently edited pack never opens a world that saw a newer one.
			if (Enabled.Num() && Random.FRand() < 0.3f)
			{
				const int32 Index = Random.RandHelper(Enabled.Num());
				auto Wrong = Enabled;
				if (Wrong[Index].Version > 1 && Random.FRand() < 0.5f) --Wrong[Index].Version;
				else Wrong[Index].Changes.Last().Fields.Add(TEXT("price"), FESQLValue::Integer(99));
				FESQLWorldPlan Old = Plan;
				Old.CatalogPath = Files.Next();
				if (!TestTrue(Where + TEXT("Compose the wrong pack"), FESQLPacks::Compose(Source, Wrong, Old.CatalogPath, Composed).IsSuccess()) ||
					!TestTrue(Where + TEXT("The wrong pack is refused"), FESQLWorld::Prepare(Old, World, Files.Next(), Report).Status == EESQLStatus::UpgradeFailed)) return false;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d rows waited, %d rows came back renamed, %d opens asked first"), Waited, Returned, Refused));
	return TestTrue(TEXT("Rows waited and returned"), Waited > 0 && Returned > 0 && Refused > 0);
}

namespace ESQL::StressPacks
{
	/** VM steps of every connection opened meanwhile. */
	struct FStepCounter
	{
		static inline int64 Steps = 0;
		static int Attach(sqlite3* Db, char**, const sqlite3_api_routines*)
		{
			sqlite3_progress_handler(Db, 100, [](void*) -> int { Steps += 100; return 0; }, nullptr);
			return SQLITE_OK;
		}
		using FEntry = void (*)();
		static FEntry Entry()
		{
			void* Address = reinterpret_cast<void*>(&Attach);
			return reinterpret_cast<FEntry>(Address);
		}
		FStepCounter() { Steps = 0; sqlite3_auto_extension(Entry()); }
		~FStepCounter() { sqlite3_cancel_auto_extension(Entry()); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPackCostTest, "UnrealExtendedSQL.Stress.Packs.ComposeCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/** A small pack costs what it changes, not another pass over the catalog. A broken one is still found, wherever its row hangs. */
bool FESQLStressPackCostTest::RunTest(const FString&)
{
	using namespace ESQL::StressPacks;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	FESQLWorldPlan Base;
	Base.ProfileId = TEXT("modded");
	Base.CatalogPath = Files.Next();
	// Text nobody modifies makes up most of a real catalog.
	if (!Files.Change(Base.CatalogPath, TEXT("CREATE TABLE speaker(id TEXT PRIMARY KEY) STRICT;INSERT INTO speaker VALUES('narrator');")
		TEXT("CREATE TABLE line(id TEXT PRIMARY KEY,speaker TEXT NOT NULL REFERENCES speaker(id),said TEXT NOT NULL) STRICT;")
		TEXT("INSERT INTO line WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x<20000) SELECT 'line_'||x,'narrator','Hello '||x FROM c;")
		TEXT("CREATE TABLE kind(id TEXT PRIMARY KEY) STRICT;INSERT INTO kind VALUES('tool'),('toy');")
		TEXT("CREATE TABLE item(id TEXT PRIMARY KEY,kind TEXT NOT NULL REFERENCES kind(id),price INTEGER NOT NULL CHECK(price>=0)) STRICT;")
		TEXT("INSERT INTO item VALUES('rope','tool',5),('ball','toy',2);"), true)) return false;
	const auto Price = [](int32 Value) { return FESQLPackChange{TEXT("item"), {FESQLValue::Text(TEXT("rope"))}, EESQLPackEdit::Set, {{TEXT("price"), FESQLValue::Integer(Value)}}}; };
	const auto Measure = [&](int32 Count) -> int64
	{
		TArray<FESQLPack> Packs;
		for (int32 I = 0; I < Count; ++I)
		{
			auto& Pack = Packs.AddDefaulted_GetRef();
			Pack.Id = FString::Printf(TEXT("pack_%d"), I);
			Pack.Changes.Add(Price(I));
		}
		FESQLPackReport Report;
		FStepCounter Counter;
		const auto Result = FESQLPacks::Compose(Base, Packs, Files.Next(), Report);
		return TestTrue(Result.Message, Result.IsSuccess() && Report.Applied.Num() == Count) ? FStepCounter::Steps : -1;
	};
	const int64 One = Measure(1), Many = Measure(65);
	AddInfo(FString::Printf(TEXT("%lld steps with one pack, %lld with 65"), One, Many));
	TestTrue(TEXT("The counter works"), One > 20000 * 5);
	TestTrue(FString::Printf(TEXT("64 more one-row packs take %lld steps instead of %lld"), Many - One, One), Many > 0 && Many - One < One);

	// Each breaks a reference in another way. Every one is excluded alone and leaves the others in place.
	FESQLPack Orphan, Uprooted, Negative, Fine;
	Orphan.Id = TEXT("orphan");
	Orphan.Changes = {{TEXT("item"), {FESQLValue::Text(TEXT("orphan:gem"))}, EESQLPackEdit::Add,
		{{TEXT("kind"), FESQLValue::Text(TEXT("jewel"))}, {TEXT("price"), FESQLValue::Integer(1)}}}};
	Uprooted.Id = TEXT("uprooted");
	Uprooted.Changes = {{TEXT("kind"), {FESQLValue::Text(TEXT("toy"))}, EESQLPackEdit::Remove, {}}};
	Negative.Id = TEXT("negative");
	Negative.Changes = {Price(-1)};
	Fine.Id = TEXT("zeta");
	// The kind follows the item that needs it. References are judged at the end of the pack.
	Fine.Changes = {{TEXT("item"), {FESQLValue::Text(TEXT("zeta:gem"))}, EESQLPackEdit::Add,
			{{TEXT("kind"), FESQLValue::Text(TEXT("zeta:jewel"))}, {TEXT("price"), FESQLValue::Integer(9)}}},
		{TEXT("kind"), {FESQLValue::Text(TEXT("zeta:jewel"))}, EESQLPackEdit::Add, {}}};
	FESQLPackReport Report;
	const FString Out = Files.Next();
	const TArray<FESQLPack> Mixed = {Orphan, Uprooted, Negative, Fine};
	const auto Result = FESQLPacks::Compose(Base, Mixed, Out, Report);
	return TestTrue(TEXT("Only the broken packs are excluded. ") + Result.Message, Result.IsSuccess() && Report.Applied.Num() == 1 && Report.Applied[0].Id == Fine.Id &&
			Report.Excluded.Contains(Orphan.Id) && Report.Excluded.Contains(Uprooted.Id) && Report.Excluded.Contains(Negative.Id)) &&
		TestEqualSensitive(TEXT("Catalog"), Files.Rows(Out, TEXT("SELECT id,kind,price FROM item ORDER BY id")), FString(TEXT("ball|toy|2|rope|tool|5|zeta:gem|zeta:jewel|9|"))) &&
		TestEqualSensitive(TEXT("Kinds"), Files.Rows(Out, TEXT("SELECT id FROM kind ORDER BY id")), FString(TEXT("tool|toy|zeta:jewel|")));
}

#endif
