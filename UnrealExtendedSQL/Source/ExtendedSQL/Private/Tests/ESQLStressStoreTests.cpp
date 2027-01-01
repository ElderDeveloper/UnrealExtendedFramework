// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLResidentStress.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLResident.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressListOrderTest, "UnrealExtendedSQL.Stress.Resident.ListOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressListOrderTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// SQLite orders text by its UTF-8 bytes. The keys of a list must come back in the order that ORDER BY gives.
	FRandomStream Random(Seed());
	const TCHAR* Letters[] = {TEXT("a"), TEXT("B"), TEXT("z"), TEXT("0"), TEXT("_"), TEXT("\u007f"), TEXT("\u00e9"), TEXT("\u0416"), TEXT("\u4e2d"),
		TEXT("\ud7ff"), TEXT("\ue000"), TEXT("\ufffd"), TEXT("\U00010000"), TEXT("\U0001F600"), TEXT("\U0010FFFF")};
	for (int32 Round = 0; Round < 20 * Scale(); ++Round)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("order");
		Profile.InitialSchema = TEXT("CREATE TABLE item(id ANY, part ANY, bag INTEGER, PRIMARY KEY(id,part)) STRICT;");
		TSet<FString> Used;
		for (int32 I = 0; I < 150; ++I)
		{
			const auto Value = [&]() -> FString
			{
				switch (Random.RandRange(0, 5))
				{
				case 0: return FString::FromInt(Random.RandRange(-3, 3));
				case 1: return FString::Printf(TEXT("%.1f"), Random.RandRange(-6, 6) / 2.);
				case 2: return FString::Printf(TEXT("x'%02X%s'"), Random.RandRange(0, 255), Random.FRand() < .5f ? TEXT("00") : TEXT(""));
				default: break;
				}
				FString Text;
				for (int32 J = Random.RandRange(0, 4); J > 0; --J) Text += Letters[Random.RandRange(0, UE_ARRAY_COUNT(Letters) - 1)];
				return TEXT("'") + Text + TEXT("'");
			};
			Profile.InitialSchema += TEXT("INSERT OR IGNORE INTO item VALUES(") + Value() + TEXT(",") + Value() + TEXT(",") + FString::FromInt(Random.RandRange(0, 2)) + TEXT(");");
		}
		Profile.Resident = {{TEXT("item"), {TEXT("bag")}, false}};
		Profile.Limits.ReadTimeoutMs = NoClock;
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
		for (int32 Bag = 0; Bag < 3; ++Bag)
		{
			FESQLStatement Query;
			Query.Sql = FString::Printf(TEXT("SELECT id,part FROM item WHERE bag=%d ORDER BY id,part"), Bag);
			TArray<FString> Expected;
			Session->Read(Query, [&](FESQLResult Result) { for (const auto& Row : Result.Rows) Expected.Add(Exact(Row)); });
			TArray<FESQLKey> Keys;
			TArray<FString> Listed;
			if (!TestTrue(TEXT("Read a bag"), Pump(*Session) && !Expected.IsEmpty() && Session->ListKeys(TEXT("item"), TEXT("bag"), Int(Bag), Keys))) return false;
			for (const auto& Key : Keys) Listed.Add(Exact(Key.Parts));
			if (Listed != Expected) return TestTrue(FString::Printf(TEXT("Seed %d round %d bag %d is in the order of ORDER BY"), Seed(), Round, Bag), false);
		}
		Session->Close();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressUnchangedListsTest, "UnrealExtendedSQL.Stress.Resident.UnchangedLists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressUnchangedListsTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// Health changes far more often than the owner, the zone or the kind of an actor. Its lists have nothing to do then.
	constexpr int32 Rows = 1024;
	int64 Plain = 0;
	for (const bool bLists : {false, true})
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("lists");
		Profile.InitialSchema = FString::Printf(TEXT("CREATE TABLE actor(id INTEGER PRIMARY KEY, owner INTEGER, zone TEXT, kind INTEGER, health INTEGER) STRICT;")
			TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) INSERT INTO actor SELECT i,i%%7,'zone_'||(i%%16),i%%3,100 FROM ids;"), Rows);
		Profile.Resident = {{TEXT("actor"), bLists ? TArray<FString>{TEXT("owner"), TEXT("zone"), TEXT("kind")} : TArray<FString>(), false}};
		Profile.Limits.MaxCommandSteps = 2000000;
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
		FPublishCost Cost;
		for (int32 I = 0; I < 3; ++I)
			if (!TestTrue(TEXT("Commit"), MeasurePublish(*Session, Command({TEXT("UPDATE actor SET health=health-1")}), Cost))) return false;
		TArray<FESQLKey> Keys;
		TestTrue(TEXT("The lists are intact"), !bLists || (Session->ListKeys(TEXT("actor"), TEXT("zone"), FESQLValue::Text(TEXT("zone_3")), Keys) && Keys.Num() == Rows / 16));
		AddInfo(FString::Printf(TEXT("%d changed rows with %d lists: %lld allocations"), Rows, bLists ? 3 : 0, Cost.Calls));
		if (!bLists) Plain = Cost.Calls;
		else TestTrue(FString::Printf(TEXT("Changing %d rows costs %lld allocations without lists and %lld with three lists that stay the same"), Rows, Plain, Cost.Calls),
			Cost.Calls <= Plain + Rows / 4);
		Session->Close();
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPinnedWritesTest, "UnrealExtendedSQL.Stress.Resident.PinnedWrites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressPinnedWritesTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A host pins its tables after every commit. The next commit must not copy a share of the table for each row that it changes.
	int64 Small = 0;
	for (const int32 Rows : {1024, 16384})
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("pinned");
		Profile.InitialSchema = FString::Printf(TEXT("CREATE TABLE slot(id INTEGER PRIMARY KEY, n INTEGER NOT NULL, b TEXT) STRICT;")
			TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) INSERT INTO slot SELECT i,0,'slot' FROM ids;"), Rows);
		Profile.Resident = {{TEXT("slot"), {}, false}};
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
		FPublishCost Cost;
		int64 Calls = 0;
		for (int32 I = 0; I < 16; ++I)
		{
			const auto Cut = Session->PinResidents({TEXT("slot")});
			if (!TestTrue(TEXT("Commit"), Cut && MeasurePublish(*Session, Command({FString::Printf(TEXT("UPDATE slot SET n=n+1 WHERE id=%d"), I * 61)}), Cost))) return false;
			Calls += Cost.Calls;
		}
		AddInfo(FString::Printf(TEXT("One changed row in a pinned table of %d rows: %lld allocations"), Rows, Calls / 16));
		if (Rows == 1024) Small = Calls;
		else TestTrue(FString::Printf(TEXT("One changed row of a pinned table costs %lld allocations beside 1,024 rows and %lld beside 16,384"), Small / 16, Calls / 16),
			Calls <= 2 * Small + 16 * 64);
		Session->Close();
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPinnedCutsTest, "UnrealExtendedSQL.Stress.Resident.PinnedCuts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressPinnedCutsTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// Workers read their pins while the table changes, grows and empties. Each pin must keep its revision. An authority
	// writes its rows in place on the game thread, a guest swaps in rows that were prepared from the previous ones.
	for (const bool bReplica : {false, true})
	{
		FRandomStream Random(Seed());
		const FString Name = TEXT("slot");
		ESQL::Resident::FStore Store;
		TArray<FESQLTableImage> Images{{Name, {TEXT("id"), TEXT("lane"), TEXT("n")}, {TEXT("id")}, {}}};
		Store.Open({{Name, bReplica ? TArray<FString>() : TArray<FString>{TEXT("lane")}, false}}, Images, bReplica);
		TMap<int64, FRow> Rows;
		const auto Sum = [](const FRow& Row) { return uint64(Row[0].IntegerValue * 1000003 + Row[1].IntegerValue * 31 + Row[2].IntegerValue + 7) * 11400714819323198485ull; };
		uint64 Total = 0;
		struct FReader { UE::Tasks::TTask<bool> Task; };
		TArray<FReader> Readers;
		int32 Checked = 0;
		int64 Next = 0, Bytes = 0;
		const int32 Steps = 1500 * Scale();
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			// Grow past several sizes, shrink to nothing and start again.
			const bool bShrink = Step % 500 > 400;
			TArray<FESQLDelta> Changes;
			TSet<int64> Used;
			for (int32 I = Random.RandRange(1, 48); I > 0; --I)
			{
				const bool bNew = !bShrink && Random.FRand() < .7f;
				const int64 Id = bNew ? Next++ : Random.RandRange(0, FMath::Max(0, int32(Next) - 1));
				if (Used.Contains(Id)) continue;
				Used.Add(Id);
				const FRow Before = Rows.FindRef(Id);
				FRow After;
				if (!bShrink || Random.FRand() < .1f) After = {Int(Id), Int(Random.RandRange(0, 9)), Int(Step)};
				if (Before.IsEmpty() && After.IsEmpty()) continue;
				if (!Before.IsEmpty()) Total -= Sum(Before);
				if (!After.IsEmpty()) Total += Sum(After);
				if (After.IsEmpty()) Rows.Remove(Id);
				else Rows.Add(Id, After);
				Changes.Add({Name, {Int(Id)}, Before, After, ESQLChangedColumns(Before, After)});
			}
			if (bShrink && Step % 500 == 499)
			{
				for (const auto& Pair : Rows)
					if (!Used.Contains(Pair.Key)) Changes.Add({Name, {Int(Pair.Key)}, Pair.Value, {}, ESQLChangedColumns(Pair.Value, {})});
				// The rows that this step already touched stay.
				for (auto It = Rows.CreateIterator(); It; ++It)
					if (!Used.Contains(It.Key())) { Total -= Sum(It.Value()); It.RemoveCurrent(); }
			}
			if (bReplica && !Changes.IsEmpty())
			{
				ESQL::Resident::FReplicaImage Image;
				Image.Prior = Store.Snapshot();
				for (const auto& Change : Changes)
					Bytes += (Change.After.IsEmpty() ? 0 : ESQLResidentCost(Change.After, 1, 0)) - (Change.Before.IsEmpty() ? 0 : ESQLResidentCost(Change.Before, 1, 0));
				Image.Bytes = Bytes;
				Image.Build(MoveTemp(Changes));
				Store.PublishReplica(Step, Image);
			}
			else Store.Publish(Step, MoveTemp(Changes));
			if (Random.FRand() < .5f)
			{
				const auto Cut = Store.Pin({Name});
				if (!TestTrue(TEXT("Pin"), Cut.IsValid())) return false;
				Readers.Add({UE::Tasks::Launch(UE_SOURCE_LOCATION, [Cut, Sum, Expected = Total, Count = Rows.Num()]()
				{
					uint64 Found = 0;
					int32 Seen = 0;
					const auto& Pinned = *Cut->Pinned[TEXT("slot")];
					for (const auto& Bucket : Pinned.Buckets)
						if (Bucket)
							for (const auto& Item : *Bucket)
							{
								Found += Sum(Item.Value);
								Seen += Item.Key.Parts[0].IntegerValue == Item.Value[0].IntegerValue;
							}
					return Found == Expected && Seen == Count && Pinned.Count == Count;
				})});
			}
			while (Readers.Num() > 6)
			{
				if (!Readers[0].Task.GetResult()) return TestTrue(FString::Printf(TEXT("Seed %d step %d: a pin kept its rows"), Seed(), Step), false);
				Readers.RemoveAt(0);
				++Checked;
			}
			if (Step % 50 == 0)
			{
				// Workers and writers both rely on buckets of an even, moderate size.
				int32 Largest = 0, Index = 0;
				const auto Shape = Store.Pin({Name});
				for (const auto& Bucket : Shape->Pinned[Name]->Buckets)
				{
					Largest = FMath::Max(Largest, Bucket ? Bucket->Num() : 0);
					// A split moves rows by a multiple of 64 buckets, so what is kept per bucket modulo 64 stays true.
					if (Bucket)
						for (const auto& Item : *Bucket)
							if (ESQL::FReplicaRows::BucketFor(Item.Key) != Index % ESQL::FReplicaRows::BucketCount)
								return TestTrue(FString::Printf(TEXT("Seed %d step %d: a key keeps its bucket modulo 64"), Seed(), Step), false);
					++Index;
				}
				if (Largest > FMath::Max(160, Rows.Num() / 16)) return TestTrue(FString::Printf(TEXT("Seed %d step %d: a bucket holds %d of %d rows"), Seed(), Step, Largest, Rows.Num()), false);
				int32 Found = 0;
				int64 Expected = 0;
				for (const auto& Pair : Rows)
				{
					const FRow* Row = Store.Find(Name, IntKey(Pair.Key));
					Found += Row && *Row == Pair.Value;
					Expected += ESQLResidentCost(Pair.Value, 1, bReplica ? 0 : 1);
				}
				if (Found != Rows.Num() || Store.Bytes != Expected) return TestTrue(FString::Printf(TEXT("Seed %d step %d: %d of %d rows, %lld of %lld bytes"),
					Seed(), Step, Found, Rows.Num(), Store.Bytes, Expected), false);
			}
		}
		for (auto& Reader : Readers) Checked += Reader.Task.GetResult();
		if (!TestTrue(TEXT("Workers checked their pins"), Checked > Steps / 4)) return false;
	}
	return true;
}

#endif
