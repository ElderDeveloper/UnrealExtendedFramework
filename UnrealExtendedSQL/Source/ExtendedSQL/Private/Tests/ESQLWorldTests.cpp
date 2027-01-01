// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLConnection.h"
#include "ESQLPacks.h"
#include "ESQLPersistence.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::WorldTests
{
	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQLWorld-") + FGuid::NewGuid().ToString());
		const bool bReady = !IFileManager::Get().DirectoryExists(*Root) && IFileManager::Get().MakeDirectory(*Root);
		~FFixture()
		{
			if (bReady) IFileManager::Get().DeleteDirectory(*Root, false, true);
		}
		FString File(const TCHAR* Name) const { return Root / Name; }

		/** Mutate only an in-memory snapshot to simulate play between releases. */
		bool Save(const FString& From, const FString& To, const FString& Sql) const
		{
			FConnection Connection;
			ON_SCOPE_EXIT { Connection.Close(); };
			FESQLProfile Profile;
			Profile.SnapshotPath = From;
			return Connection.Open(Profile).IsSuccess() &&
				sqlite3_exec(Connection.Get(), TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr) == SQLITE_OK &&
				Connection.CopyTo(To).IsSuccess();
		}

		bool Check(const FString& Path, const char* Sql) const
		{
			FESQLProfile Profile;
			Profile.Path = Path;
			Profile.Role = EESQLRole::Inspector;
			Profile.OpenMode = EESQLOpenMode::ReadOnly;
			FConnection Connection;
			ON_SCOPE_EXIT { Connection.Close(); };
			if (!Connection.Open(Profile).IsSuccess()) return false;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); };
			return sqlite3_prepare_v2(Connection.Get(), Sql, -1, &Stmt, nullptr) == SQLITE_OK &&
				sqlite3_step(Stmt) == SQLITE_ROW && sqlite3_column_int(Stmt, 0) == 1;
		}
	};

	FESQLWorldPlan PlanFor(int32 Version)
	{
		const FString Shared = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL) STRICT;")
			TEXT("CREATE TABLE event(id INTEGER PRIMARY KEY AUTOINCREMENT,v TEXT NOT NULL) STRICT;");
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("travel");
		Plan.Players.Add(TEXT("ada"));
		for (int32 I = 1; I <= Version; ++I)
		{
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = I;
			Release.Schema = Shared;
			Release.PlayerSeed = TEXT("INSERT INTO pilot VALUES(:player,1);");
			if (I == 1)
			{
				Release.Schema += TEXT("CREATE TABLE progress(id TEXT PRIMARY KEY,minutes INTEGER NOT NULL,score INTEGER NOT NULL) STRICT;");
				Release.WorldSeed = TEXT("INSERT INTO progress VALUES('a',0,0) ON CONFLICT(id) DO NOTHING;");
			}
			else
			{
				Release.Schema += TEXT("CREATE TABLE progress(score INTEGER NOT NULL,id TEXT PRIMARY KEY,")
					TEXT("seconds INTEGER NOT NULL DEFAULT 0 CHECK (seconds>=0),bonus INTEGER NOT NULL DEFAULT 7,")
					TEXT("total INTEGER GENERATED ALWAYS AS (score+bonus) STORED) STRICT;")
					TEXT("CREATE TRIGGER audit AFTER INSERT ON progress BEGIN INSERT INTO event(v) VALUES(new.id); END;");
				Release.WorldSeed = TEXT("INSERT INTO progress(score,id) VALUES(0,'a') ON CONFLICT(id) DO NOTHING;");
				if (I == 2)
				{
					Release.MigrationName = TEXT("0002_seconds.sql");
					Release.Migration = TEXT("UPDATE progress AS dst SET seconds=60*(SELECT minutes FROM old.progress WHERE id=dst.id);");
				}
				else
				{
					Release.MigrationName = TEXT("0003_bonus.sql");
					Release.Migration = TEXT("-- copies: progress\nINSERT INTO progress(score,id,seconds,bonus) ")
						TEXT("SELECT score,id,seconds,bonus+1 FROM old.progress;");
				}
			}
		}
		return Plan;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLUpgradeWorldTest, "UnrealExtendedSQL.World.ReleaseUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLUpgradeWorldTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const FString Fresh = Files.File(TEXT("fresh.db"));
	const FString Old = Files.File(TEXT("release1.db"));
	const FString Middle = Files.File(TEXT("release2.db"));
	const FString Current = Files.File(TEXT("release3.db"));
	const FString Skip = Files.File(TEXT("skip.db"));
	const FString Bad = Files.File(TEXT("failed.db"));
	FESQLUpgradeReport Report;
	auto Upgrade = [&](const FESQLWorldPlan& Plan, const FString& From, const FString& To, bool bRestore = false)
	{
		const FESQLResult Result = FESQLWorld::Prepare(Plan, From, To, Report, bRestore);
		if (!Result.IsSuccess()) AddError(Result.Message + FString::Printf(TEXT(" (%d)"), Result.SQLiteCode));
		return Result.IsSuccess();
	};
	if (!Upgrade(PlanFor(1), {}, Fresh)) return false;
	const FString WorldId = Report.WorldId;
	TestTrue(TEXT("Seed new world and player"), Report.Version == 1 && Report.Revision == 0 && Report.Epoch == 1 &&
		Files.Check(Fresh, "SELECT (SELECT count(*) FROM pilot)=1 AND (SELECT count(*) FROM progress)=1"));
	if (!TestTrue(TEXT("Played release with trimmed event log"), Files.Save(Fresh, Old,
		TEXT("UPDATE pilot SET level=9; UPDATE progress SET minutes=4,score=17; INSERT INTO event VALUES(55,'a'); DELETE FROM event;")))) return false;
	TArray<uint8> Before, After;
	if (!FFileHelper::LoadFileToArray(Before, *Old)) return false;
	auto Latest = PlanFor(3);
	Latest.Players.Add(TEXT("o'neil"));
	if (!Upgrade(PlanFor(2), Old, Middle) || !Upgrade(Latest, Middle, Current) || !Upgrade(Latest, Old, Skip)) return false;
	TestTrue(TEXT("Skipped release ran both named migrations"), Report.Revision == 2 && Report.Version == 3 &&
		Report.WorldId == WorldId && Report.RemovedColumns.Contains(TEXT("progress.minutes")));
	for (const auto& Path : {Current, Skip})
		TestTrue(TEXT("Copied by name, applied defaults and steps, preserved players, triggers and trimmed event sequence"),
			Files.Check(Path, "SELECT (SELECT count(*) FROM pilot)=2 AND (SELECT level FROM pilot WHERE id='ada')=9 "
				"AND (SELECT count(*) FROM event)=0 AND (SELECT seq FROM sqlite_sequence WHERE name='event')=55 "
				"AND (SELECT count(*) FROM esql_migration)=3 AND (SELECT total=25 AND seconds=240 FROM progress WHERE id='a')"));
	if (!Upgrade(Latest, Current, Files.File(TEXT("same.db")))) return false;
	TestTrue(TEXT("Opening current release is idempotent"), Report.Revision == 2 && Report.Epoch == 1);
	if (!Upgrade(Latest, Current, Files.File(TEXT("restore.db")), true)) return false;
	TestTrue(TEXT("Restore starts new request epoch"), Report.Revision == 3 && Report.Epoch == 2);
	auto Refuse = [&](const FESQLWorldPlan& Plan, const FString& From, EESQLStatus Expected = EESQLStatus::UpgradeFailed)
	{
		const auto Result = FESQLWorld::Prepare(Plan, From, Bad, Report);
		return Result.Status == Expected && !IFileManager::Get().FileExists(*Bad);
	};
	TestTrue(TEXT("A prior build refuses a newer world"), Refuse(PlanFor(2), Current, EESQLStatus::TooNew));
	Latest.OldestSupportedVersion = 2;
	TestTrue(TEXT("Reject an unsupported lineage"), Refuse(Latest, Old, EESQLStatus::TooOld));
	auto Edited = PlanFor(3);
	Edited.Releases[1].Migration += TEXT(" -- edited");
	TestTrue(TEXT("An applied migration must match its checksum"), Refuse(Edited, Middle));
	Edited.Releases[1].ExpectedChecksum = FESQLWorld::Checksum(PlanFor(2).Releases.Last());
	TestTrue(TEXT("Release lock also applies to fresh worlds"), Refuse(Edited, {}));
	Edited = PlanFor(3);
	Edited.Releases[1].Version = 1;
	TestTrue(TEXT("Duplicate version"), Refuse(Edited, Old));
	Edited = PlanFor(3);
	Edited.Releases[1].Migration = TEXT("UPDATE progress SET seconds=-1");
	TestTrue(TEXT("Constraint failure leaves no output"), Refuse(Edited, Old));
	Edited.Releases[1].Migration = TEXT("DELETE FROM old.progress");
	TestTrue(TEXT("Migration cannot change old"), Refuse(Edited, Old));
	Edited.Releases[1].Migration = TEXT("DELETE FROM progress");
	TestTrue(TEXT("Row count mismatch"), Refuse(Edited, Old));
	Edited = PlanFor(3);
	Edited.Releases.Last().WorldSeed = TEXT("UPDATE progress SET score=0");
	TestTrue(TEXT("Seed cannot overwrite play"), Refuse(Edited, Old));
	Edited.Releases.Last().WorldSeed = TEXT("INSERT /* bad seed */ OR REPLACE INTO progress(id,score) VALUES ('a',0)");
	TestTrue(TEXT("Seed cannot replace a row"), Refuse(Edited, Old));
	Edited.Releases.Last().WorldSeed = TEXT("INSERT OR IGNORE INTO progress(id,score) VALUES ('b',NULL)");
	TestTrue(TEXT("Seed cannot hide an invalid row"), Refuse(Edited, Old));
	return TestTrue(TEXT("Release bytes unchanged"), FFileHelper::LoadFileToArray(After, *Old) && Before == After);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLRepairWorldTest, "UnrealExtendedSQL.World.RepairReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLRepairWorldTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const FString Old = Files.File(TEXT("release1.db"));
	const FString Catalog = Files.File(TEXT("catalog.db"));
	const FString Output = Files.File(TEXT("prepared.db"));
	const FString Bad = Files.File(TEXT("failed.db"));
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("flight");
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = TEXT("CREATE TABLE progress(pilot TEXT NOT NULL,mission TEXT NOT NULL,stars INTEGER NOT NULL,")
		TEXT("PRIMARY KEY(pilot,mission)) STRICT; CREATE TABLE history(id INTEGER PRIMARY KEY,chosen TEXT,original TEXT) STRICT;");
	First.WorldSeed = TEXT("INSERT INTO progress VALUES('ada','south',4),('ada','new',2),('bo','south',1),('bo','cut',0);")
		TEXT("INSERT INTO history VALUES(1,'cut','cut');");
	FESQLUpgradeReport Report;
	const auto Created = FESQLWorld::Prepare(Plan, {}, Old, Report);
	if (!TestTrue(*Created.Message, Created.IsSuccess())) return false;
	if (!TestTrue(TEXT("New catalog"), Files.Save({}, Catalog,
		TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY) STRICT; INSERT INTO mission VALUES('new');")))) return false;
	Plan.CatalogPath = Catalog;
	const FString Schema = First.Schema;
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 2;
	Release.Schema = Schema;
	Release.Renames = {{TEXT("mission"), TEXT("south"), TEXT("north")}, {TEXT("mission"), TEXT("north"), TEXT("new")},
		{TEXT("mission"), TEXT("cut"), {}}};
	Release.References = {
		{TEXT("progress"), TEXT("mission"), TEXT("mission"), TEXT("id"), EESQLRemoved::Drop, {}},
		{TEXT("history"), TEXT("chosen"), TEXT("mission"), TEXT("id"), EESQLRemoved::Clear, {}},
		{TEXT("history"), TEXT("original"), TEXT("mission"), TEXT("id"), EESQLRemoved::Keep, {}}};
	auto Refuse = [&]()
	{
		return FESQLWorld::Prepare(Plan, Old, Bad, Report).Status == EESQLStatus::UpgradeFailed &&
			!IFileManager::Get().FileExists(*Bad);
	};
	TestTrue(TEXT("Two rows need an explicit collision rule"), Refuse());
	Release.References[0].MaxOnCollision.Add(TEXT("stars"));
	const auto Result = FESQLWorld::Prepare(Plan, Old, Output, Report);
	if (!TestTrue(*Result.Message, Result.IsSuccess())) return false;
	TestTrue(TEXT("Rename chain changed two owners, removed and cleared one each"), Report.Merged == 1 &&
		Report.Renamed == 1 && Report.Dropped == 1 && Report.Cleared == 1 && Report.Unresolved.IsEmpty());
	TestTrue(TEXT("Collision keeps better score, removed references follow each policy"), Files.Check(Output,
		"SELECT (SELECT count(*) FROM progress)=2 AND (SELECT stars FROM progress WHERE pilot='ada' AND mission='new')=4 "
		"AND (SELECT stars FROM progress WHERE pilot='bo' AND mission='new')=1 AND (SELECT chosen IS NULL AND original='cut' FROM history)"));
	Release.Renames[1].NewId = TEXT("lost");
	TestTrue(TEXT("Unknown catalog IDs are reported before publication"), Refuse() &&
		Report.Unresolved.Contains(TEXT("progress.mission=lost")));
	Release.Renames[1].NewId = TEXT("south");
	TestTrue(TEXT("Rename cycle"), Refuse());
	Release.Renames[1].NewId = TEXT("new");
	Release.Renames.Add({TEXT("mission"), TEXT("south"), TEXT("different")});
	TestTrue(TEXT("Each ID must have exactly one answer"), Refuse());
	Release.Renames.Last() = {TEXT("mission"), TEXT("new"), {}};
	TestTrue(TEXT("Cannot reuse a retired ID"), Refuse());
	return TestTrue(TEXT("Old rows remain intact"), Files.Check(Old, "SELECT (SELECT count(*) FROM progress)=4 AND "
		"(SELECT chosen=original FROM history)"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLScopedIdsTest, "UnrealExtendedSQL.World.ScopedReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLScopedIdsTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	FFixture Files;
	if (!Files.bReady) return false;
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("routes");
	const FString Old = Files.File(TEXT("old.db"));
	const FString Current = Files.File(TEXT("current.db"));
	const FString Failed = Files.File(TEXT("failed.db"));
	const FString Schema = TEXT("CREATE TABLE links(id INTEGER PRIMARY KEY,kind TEXT,token TEXT) STRICT;");
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = Schema;
	First.WorldSeed = TEXT("INSERT INTO links VALUES(1,'nav','to/old|old|tail'),(2,'log','to/old|old|tail'),")
		TEXT("(3,'route','to/retired|b'),(4,'nav','to/older|a');");
	FESQLUpgradeReport Report;
	if (!FESQLWorld::Prepare(Plan, {}, Old, Report).IsSuccess()) return false;
	Plan.CatalogPath = Files.File(TEXT("ids.db"));
	if (!Files.Save({}, Plan.CatalogPath, TEXT("CREATE TABLE targets(id TEXT PRIMARY KEY) STRICT;")
		TEXT("INSERT INTO targets VALUES('new'),('older');"))) return false;
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 2;
	Release.Schema = Schema;
	Release.Renames = {{TEXT("targets"), TEXT("old"), TEXT("new")}, {TEXT("targets"), TEXT("retired"), {}}};
	Release.References = {{TEXT("links"), TEXT("token"), TEXT("targets"), TEXT("id"), EESQLRemoved::Clear, {},
		TEXT("kind"), {TEXT("nav"), TEXT("route")}, TEXT("to/"), TEXT("|")}};
	auto& Ref = Release.References[0];
	const FString Checksum = FESQLWorld::Checksum(Release);
	const auto Result = FESQLWorld::Prepare(Plan, Old, Current, Report);
	if (!TestTrue(TEXT("Scoped ID migration. ") + Result.Message, Result.IsSuccess())) return false;
	TestTrue(TEXT("Preserve suffixes, similar IDs and unrelated rows"), Report.Renamed == 1 && Report.Cleared == 1 &&
		Files.Check(Current, "SELECT (SELECT token='to/new|old|tail' FROM links WHERE id=1) AND "
			"(SELECT token='to/old|old|tail' FROM links WHERE id=2) AND (SELECT token IS NULL FROM links WHERE id=3) "
			"AND (SELECT token='to/older|a' FROM links WHERE id=4)"));
	Ref.SuffixSeparator = TEXT("~");
	TestTrue(TEXT("Rules are part of release identity"), FESQLWorld::Checksum(Release) != Checksum);
	TestFalse(TEXT("Reject malformed eligible tokens"), FESQLWorld::Prepare(Plan, Old, Failed, Report).IsSuccess());
	Ref.WhenValues.Reset();
	TestFalse(TEXT("Reject incomplete filter"), FESQLWorld::Prepare(Plan, Old, Failed, Report).IsSuccess());
	return !FPaths::FileExists(Failed);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLContentPacksTest, "UnrealExtendedSQL.World.ContentPacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLContentPacksTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	FFixture Files;
	if (!TestTrue(TEXT("Private pack fixture"), Files.bReady)) return false;
	FESQLWorldPlan Base;
	Base.ProfileId = TEXT("flight");
	Base.CatalogPath = Files.File(TEXT("base.db"));
	if (!TestTrue(TEXT("Standalone base"), Files.Save({}, Base.CatalogPath,
		TEXT("CREATE TABLE mission(id TEXT PRIMARY KEY,reward INTEGER NOT NULL CHECK(reward>=0),note TEXT NOT NULL,")
		TEXT("bonus INTEGER NOT NULL DEFAULT 7,prior TEXT DEFAULT NULL REFERENCES mission(id)) STRICT;")
		TEXT("INSERT INTO mission(id,reward,note) VALUES('beacon',100,'new base'),('obsolete',0,'remove');")))) return false;
	Base.Players.Add(TEXT("ada"));
	auto& Release = Base.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE progress(pilot TEXT,mission TEXT,score INTEGER,PRIMARY KEY(pilot,mission)) STRICT;");
	Release.Renames = {{TEXT("mission"), TEXT("relay"), TEXT("beacon")}};
	Release.PlayerSeed = TEXT("INSERT INTO progress SELECT :player,id,0 FROM catalog.mission;");
	Release.References = {{TEXT("progress"), TEXT("mission"), TEXT("mission"), TEXT("id"), EESQLRemoved::Drop, {}}};

	using V = FESQLValue;
	using E = EESQLPackEdit;
	const FString Mission = TEXT("mission");
	auto Reward = [&](const TCHAR* Key, int32 Value)
	{
		return FESQLPackChange{Mission, {V::Text(Key)}, E::Set, {{TEXT("reward"), V::Integer(Value)}}};
	};
	FESQLPack Winter;
	Winter.Id = TEXT("winter");
	Winter.Version = 3;
	Winter.Order = 20;
	Winter.Changes = {
		{Mission, {V::Text(TEXT("winter:ice"))}, E::Add, {
			{TEXT("reward"), V::Integer(10)}, {TEXT("prior"), V::Text(TEXT("relay"))},
			{TEXT("note"), V::Text(TEXT("'); DROP TABLE mission; --"))}}},
		Reward(TEXT("relay"), 120),
		{Mission, {V::Text(TEXT("obsolete"))}, E::Remove, {}}};
	FESQLPack Frost;
	Frost.Id = TEXT("frost");
	Frost.Needs = {{Winter.Id, 3, 4}};
	Frost.Order = -5;
	Frost.Changes = {Reward(TEXT("beacon"), 150), Reward(TEXT("obsolete"), 3), Reward(TEXT("winter:ice"), 25)};
	FESQLPack Alpha, Beta;
	Alpha.Id = TEXT("alpha");
	Beta.Id = TEXT("beta");
	FESQLPack Broken;
	Broken.Id = TEXT("broken");
	Broken.Changes = {Reward(TEXT("beacon"), 999),
		{Mission, {V::Text(TEXT("beacon"))}, E::Set, {{TEXT("prior"), V::Text(TEXT("absent"))}}}};
	FESQLPack Dependent;
	Dependent.Id = TEXT("dependent");
	Dependent.Needs = {{Broken.Id, 1, 1}};
	Dependent.Changes = {Reward(TEXT("beacon"), 888)};

	auto Compose = [&](const TArray<FESQLPack>& Inputs, const FString& To, FESQLPackReport& Report)
	{
		const FESQLResult Result = FESQLPacks::Compose(Base, Inputs, To, Report);
		if (!Result.IsSuccess()) AddError(Result.Message + FString::Printf(TEXT(" (%d)"), Result.SQLiteCode));
		return Result.IsSuccess();
	};
	FESQLPackReport Report, Again;
	const FString Full = Files.File(TEXT("full.db"));
	if (!Compose({Frost, Beta, Alpha, Dependent, Winter, Broken}, Full, Report) ||
		!Compose({Broken, Winter, Dependent, Alpha, Beta, Frost}, Files.File(TEXT("shuffle.db")), Again)) return false;
	TestTrue(TEXT("Binary tie break, prerequisites first, invalid pack and dependents excluded"),
		Report.Applied.Num() == 4 && Report.Applied[0].Id == Alpha.Id && Report.Applied[1].Id == Beta.Id &&
		Report.Applied[2].Id == Winter.Id && Report.Applied[3].Id == Frost.Id && Report.Excluded.Num() == 2 &&
		Report.Excluded.Contains(Broken.Id) && Report.Excluded.Contains(Dependent.Id) &&
		Report.Fingerprint.Len() == 32 && Report.Fingerprint.Equals(Again.Fingerprint));
	TestTrue(TEXT("Later edits win, both values and skipped targets are visible"), Report.Conflicts.Num() == 2 &&
		Report.Conflicts[0].EarlierValue.IntegerValue == 120 && Report.Conflicts[0].LaterValue.IntegerValue == 150 &&
		Report.Skipped.Num() == 1 && Report.Skipped[0].Contains(TEXT("obsolete")));
	TestTrue(TEXT("Preserved fields, new defaults, bound text, renamed keys and references"), Files.Check(Full,
		"SELECT (SELECT count(*) FROM mission)=2 AND (SELECT reward=150 AND note='new base' AND prior IS NULL "
		"FROM mission WHERE id='beacon') AND (SELECT reward=25 AND bonus=7 AND prior='beacon' "
		"AND note LIKE '%DROP TABLE%' FROM mission WHERE id='winter:ice')"));
	TestTrue(TEXT("Original is immutable"), Files.Check(Base.CatalogPath,
		"SELECT (SELECT reward FROM mission WHERE id='beacon')=100 AND EXISTS(SELECT 1 FROM mission WHERE id='obsolete')"));
	const TArray<FESQLPack> Duplicates = {Winter, Winter};
	TestFalse(TEXT("Duplicate versions fail closed"), FESQLPacks::Compose(Base, Duplicates,
		Files.File(TEXT("duplicate.db")), Again).IsSuccess());
	Alpha.Needs = {{Beta.Id, 1, 2}};
	Beta.Needs = {{Alpha.Id, 1, 2}};
	if (!Compose({Alpha, Beta, Frost}, Files.File(TEXT("disabled.db")), Again)) return false;
	TestTrue(TEXT("Cycle and disabled prerequisite"), Again.Applied.IsEmpty() && Again.Excluded.Num() == 3);
	FESQLPack Incompatible = Frost;
	Incompatible.Needs[0].Min = 4;
	FESQLPack UnknownColumn, ForeignKey, Incomplete;
	UnknownColumn.Id = TEXT("old_schema");
	UnknownColumn.Changes = {{Mission, {V::Text(TEXT("beacon"))}, E::Set, {{TEXT("gone"), V::Integer(1)}}}};
	ForeignKey.Id = TEXT("foreign_key");
	ForeignKey.Changes = {Winter.Changes[0]};
	Incomplete.Id = TEXT("incomplete");
	Incomplete.Changes = {{Mission, {V::Text(TEXT("incomplete:bad"))}, E::Add, {{TEXT("reward"), V::Integer(1)}}}};
	const FString Installed = Files.File(TEXT("installed.db"));
	if (!Compose({Winter, Incompatible, UnknownColumn, ForeignKey, Incomplete}, Installed, Again)) return false;
	TestTrue(TEXT("Reject incompatible version, unknown column, wrong namespace and missing field"),
		Again.Applied.Num() == 1 && Again.Applied[0].Id == Winter.Id && Again.Excluded.Num() == 4);

	FESQLWorldPlan Plan = Base;
	Plan.CatalogPath = Installed;
	FESQLUpgradeReport World;
	auto Open = [&](const FString& From, const FString& To)
	{
		const auto Result = FESQLWorld::Prepare(Plan, From, To, World);
		if (!Result.IsSuccess()) AddError(Result.Message + FString::Printf(TEXT(" (%d)"), Result.SQLiteCode));
		return Result.IsSuccess();
	};
	const FString New = Files.File(TEXT("new.db")), Played = Files.File(TEXT("played.db"));
	const FString Missing = Files.File(TEXT("missing.db")), Saved = Files.File(TEXT("saved.db"));
	const FString Restored = Files.File(TEXT("restored.db")), Upgrade = Files.File(TEXT("upgrade.db"));
	const FString Bad = Files.File(TEXT("refused.db"));
	if (!Open({}, New) || !TestTrue(TEXT("Earn progress"), Files.Save(New, Played,
		TEXT("UPDATE progress SET score=42 WHERE mission='winter:ice';")))) return false;
	const FString Identity = World.WorldId;
	Plan.CatalogPath = Base.CatalogPath;
	TestTrue(TEXT("Prompt before publishing a world without the pack"),
		FESQLWorld::Prepare(Plan, Played, Bad, World).Status == EESQLStatus::PackMissing &&
		World.MissingPacks.Num() == 1 && World.MissingPacks[0] == Winter.Id && !IFileManager::Get().FileExists(*Bad));
	Plan.AllowMissingPacks.Add(Winter.Id);
	if (!Open(Played, Missing)) return false;
	TestTrue(TEXT("Missing pack rows wait despite explicit removal policy"),
		World.WaitingReferences.Contains(TEXT("progress.mission=winter:ice")) && World.Dropped == 0 &&
		Files.Check(Missing, "SELECT count(*)=1 FROM esql_pack WHERE id='winter' AND version=3"));
	if (!TestTrue(TEXT("Play and save without the pack"), Files.Save(Missing, Saved,
		TEXT("UPDATE progress SET score=9 WHERE mission='beacon';")))) return false;
	Plan.AllowMissingPacks.Reset();
	TestTrue(TEXT("History survives the save"), FESQLWorld::Prepare(Plan, Saved, Bad, World).Status == EESQLStatus::PackMissing);
	Plan.CatalogPath = Installed;
	if (!Open(Saved, Restored)) return false;
	TestTrue(TEXT("Both rewards and the original owner survive reinstall"), World.WorldId == Identity &&
		World.MissingPacks.IsEmpty() && World.WaitingReferences.IsEmpty() && Files.Check(Restored,
			"SELECT count(*)=2 AND sum(score)=51 AND min(pilot)='ada' AND max(pilot)='ada' FROM progress"));
	FESQLPack Edited = Winter;
	Edited.Changes[1] = Reward(TEXT("relay"), 130);
	Plan.CatalogPath = Files.File(TEXT("edited.db"));
	if (!Compose({Edited}, Plan.CatalogPath, Again)) return false;
	TestTrue(TEXT("Same version with changed content is refused"),
		FESQLWorld::Prepare(Plan, Restored, Bad, World).Status == EESQLStatus::UpgradeFailed);
	Edited.Version = 4;
	Edited.Changes[0].Key[0] = V::Text(TEXT("winter:drill"));
	Edited.Renames = {{Mission, TEXT("winter:ice"), TEXT("winter:drill")}};
	Plan.CatalogPath = Files.File(TEXT("winter4.db"));
	if (!Compose({Frost, Edited}, Plan.CatalogPath, Again) || !Open(Restored, Upgrade)) return false;
	TestTrue(TEXT("Pack upgrade repairs saved IDs and later pack targets"), World.Renamed == 1 &&
		Files.Check(Upgrade, "SELECT score=42 FROM progress WHERE mission='winter:drill'") &&
		Files.Check(Plan.CatalogPath, "SELECT reward=25 FROM mission WHERE id='winter:drill'"));
	Plan.CatalogPath = Installed;
	return TestTrue(TEXT("A pack downgrade cannot erase the new identity"),
		FESQLWorld::Prepare(Plan, Upgrade, Bad, World).Status == EESQLStatus::UpgradeFailed);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCopyRuleTest, "UnrealExtendedSQL.World.DeclarativeCopy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLCopyRuleTest::RunTest(const FString&)
{
	using Library = UESQLPersistenceLibrary;
	for (const FName Name : {
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, SQLReleaseChecksum),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, PrepareSQLWorld),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, PreviewSQLUpgrade),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, CheckSQLSaveArchive),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, ExportSQLPlayerProfile),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, PreviewSQLPlayerImport),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, UpgradeSQLPlayerProfile),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, GetSQLPlayerLayout),
		GET_FUNCTION_NAME_CHECKED(UESQLPersistenceLibrary, ImportSQLPlayerProfile)})
	{
		const UFunction* Function = Library::StaticClass()->FindFunctionByName(Name);
		TestTrue(TEXT("Blueprint callable ") + Name.ToString(), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	ESQL::WorldTests::FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const FString Source = Files.File(TEXT("source.db"));
	const FString Target = Files.File(TEXT("target.db"));
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("samples");
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = TEXT("CREATE TABLE original(id INTEGER PRIMARY KEY AUTOINCREMENT,minutes INTEGER,old TEXT) STRICT;");
	First.WorldSeed = TEXT("INSERT INTO original VALUES(1,3,'a'),(8,NULL,'b'),(12,0,'c') ON CONFLICT(id) DO NOTHING;");
	FESQLUpgradeReport Report;
	FString Error;
	if (!Library::PrepareSQLWorld(Plan, {}, Source, Report, Error)) { AddError(Error); return false; }
	auto& Second = Plan.Releases.AddDefaulted_GetRef();
	Second.Version = 2;
	Second.Schema = TEXT("CREATE TABLE current_data(id INTEGER PRIMARY KEY AUTOINCREMENT,")
		TEXT("elapsed INTEGER,seconds INTEGER NOT NULL) STRICT;");
	auto& Rule = Second.CopyRules.AddDefaulted_GetRef();
	Rule.Table = TEXT("current_data");
	Rule.SourceTable = TEXT("original");
	Rule.Aliases.Add(TEXT("elapsed"), TEXT("minutes"));
	Rule.Fills.Add(TEXT("seconds"), TEXT("old_row.minutes*60"));
	Rule.KeepWhere = TEXT("old_row.minutes > 0");
	if (!Library::PreviewSQLUpgrade(Plan, Source, Report, Error)) { AddError(Error); return false; }
	TestTrue(TEXT("Preview excluded keys and removed columns"), Report.SourceVersion == 1 && Report.Version == 2 &&
		Report.Copies.Num() == 1 && Report.Copies[0].Copied == 1 && Report.Copies[0].Excluded == 2 &&
		Report.Copies[0].ExcludedKeys.Contains(TEXT("8")) && Report.Copies[0].ExcludedKeys.Contains(TEXT("12")) &&
		Report.RemovedColumns.Num() == 1 && Report.RemovedColumns.Contains(TEXT("original.old")));
	if (!Library::PrepareSQLWorld(Plan, Source, Target, Report, Error)) { AddError(Error); return false; }
	TestTrue(TEXT("Preserved sequence, computed fill and alias"), Files.Check(Target,
		"SELECT (SELECT seq FROM sqlite_sequence WHERE name='current_data')=12 AND "
		"(SELECT elapsed=3 AND seconds=180 FROM current_data WHERE id=1)"));
	TestTrue(TEXT("No repeated filtering on reopen"), Library::PreviewSQLUpgrade(Plan, Target, Report, Error) &&
		Report.Copies.IsEmpty() && Report.Revision == 1);
	Rule.KeepWhere = TEXT("old_row.minutes > 1");
	TestFalse(TEXT("Changed rule breaks history"), Library::PreviewSQLUpgrade(Plan, Target, Report, Error));
	Rule.KeepWhere = TEXT("1; DELETE FROM original");
	TestFalse(TEXT("No statement lists in expressions"), Library::PreviewSQLUpgrade(Plan, Source, Report, Error));
	Rule.KeepWhere = TEXT("1");
	Rule.Aliases.Add(TEXT("elapsed"), TEXT("missing"));
	TestFalse(TEXT("Missing source field"), Library::PreviewSQLUpgrade(Plan, Source, Report, Error));
	return TestTrue(TEXT("Original still intact"), Files.Check(Source, "SELECT count(*)=3 FROM original"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLArchiveTest, "UnrealExtendedSQL.World.CheckArchive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLArchiveTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	using Library = UESQLPersistenceLibrary;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	const FString Folder = Files.File(TEXT("v1"));
	if (!IFileManager::Get().MakeDirectory(*Folder)) return false;
	const FString Good = Folder / TEXT("good.db");
	const FString Bad = Files.File(TEXT("bad.db"));
	FString Error;
	TArray<FESQLSaveCheck> Checks;
	FESQLUpgradeReport Report;
	const auto Latest = PlanFor(3);
	TestFalse(TEXT("No silent success on empty archive"), Library::CheckSQLSaveArchive(Latest, Files.Root, Checks, Error));
	if (!Library::PrepareSQLWorld(PlanFor(1), {}, Good, Report, Error)) { AddError(Error); return false; }
	TArray<uint8> Before, After;
	if (!FFileHelper::LoadFileToArray(Before, *Good)) return false;
	TestTrue(TEXT("Recursive upgrade on copies"), Library::CheckSQLSaveArchive(Latest, Files.Root, Checks, Error) &&
		Checks.Num() == 1 && Checks[0].Upgrade.SourceVersion == 1 && Checks[0].Upgrade.Version == 3);
	auto Other = PlanFor(1);
	Other.ProfileId = TEXT("unrelated");
	if (!Library::PrepareSQLWorld(Other, {}, Bad, Report, Error)) { AddError(Error); return false; }
	TestTrue(TEXT("Process all files, including failures"), !Library::CheckSQLSaveArchive(Latest, Files.Root, Checks, Error) &&
		Checks.Num() == 2 && !Checks[0].bPassed && !Checks[0].Error.IsEmpty() && Checks[1].bPassed);
	return TestTrue(TEXT("Archive unchanged"), FFileHelper::LoadFileToArray(After, *Good) && Before == After);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPlayerTransferTest, "UnrealExtendedSQL.World.PlayerProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLPlayerTransferTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	using Library = UESQLPersistenceLibrary;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	auto Plan = PlanFor(1);
	Plan.Releases[0].Schema += TEXT("CREATE TABLE equipment(player TEXT REFERENCES pilot(id) ON DELETE CASCADE,")
		TEXT("slot INTEGER,data BLOB,PRIMARY KEY(player,slot)) STRICT;");
	const FString Player = TEXT("o'neil");
	Plan.Players.Add(Player);
	const FString Seed = Files.File(TEXT("initial.db"));
	const FString Played = Files.File(TEXT("played.db"));
	const FString Portable = Files.File(TEXT("rows.profile"));
	const FString Other = Files.File(TEXT("destination.db"));
	const FString Output = Files.File(TEXT("imported.db"));
	const FString Invalid = Files.File(TEXT("invalid.db"));
	const FString Tampered = Files.File(TEXT("altered.profile"));
	FString Error;
	int64 Rows = 0;
	FESQLUpgradeReport Report;
	TArray<FESQLPlayerTable> Tables;
	Tables.Add({TEXT("pilot"), TEXT("id"), {TEXT("level")}});
	Tables.Add({TEXT("equipment"), TEXT("player"), {TEXT("slot"), TEXT("data")}});
	if (!Library::PrepareSQLWorld(Plan, {}, Seed, Report, Error)) { AddError(Error); return false; }
	if (!Files.Save(Seed, Played, TEXT("UPDATE pilot SET level=17 WHERE id='o''neil';")
		TEXT("INSERT INTO equipment VALUES('o''neil',1,X'0004'),('ada',2,NULL);"))) return false;
	if (!Library::ExportSQLPlayerProfile(Plan, Played, Portable, Player, Tables, Rows, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Only selected rows and columns"), Rows == 2 &&
		Files.Check(Portable, "SELECT (SELECT count(*) FROM pilot)=1 AND (SELECT count(*) FROM sqlite_schema)=3"));
	Plan.Players.Remove(Player);
	if (!Library::PrepareSQLWorld(Plan, {}, Other, Report, Error)) { AddError(Error); return false; }
	const FString Id = Report.WorldId;
	Plan.Players.Add(Player);
	TestFalse(TEXT("A prospective newcomer has no profile to export"), Library::ExportSQLPlayerProfile(
		Plan, Other, Invalid, Player, Tables, Rows, Error));
	Plan.Players.Remove(Player);
	auto Import = [&](const FString& From, const FString& Profile, const FString& To, bool bReplace = false)
	{
		return Library::ImportSQLPlayerProfile(Plan, From, Profile, To, Player, Tables, Rows, Report, Error, bReplace);
	};
	if (!Import(Other, Portable, Output)) { AddError(Error); return false; }
	TestTrue(TEXT("Profile travels independently with blobs and correct world identity"), Report.WorldId == Id &&
		Report.Revision == 1 && Rows == 2 && Files.Check(Output, "SELECT (SELECT count(*) FROM pilot)=2 AND "
			"(SELECT level FROM pilot WHERE id='o''neil')=17 AND (SELECT data=X'0004' FROM equipment WHERE slot=1)"));
	TestFalse(TEXT("Existing player requires opt-in replacement"), Import(Output, Portable, Invalid));
	Tables[1].Columns.Remove(TEXT("slot"));
	TestFalse(TEXT("Omitted key blocked"), Import(Other, Portable, Invalid));
	Tables[1].Columns.Insert(TEXT("slot"), 0);
	FESQLRelease& Extra = Plan.Releases.AddDefaulted_GetRef();
	Extra.Version = 2;
	Extra.Schema = Plan.Releases[0].Schema;
	TestFalse(TEXT("Checkpoint requires matching release history"), Import(Other, Portable, Invalid));
	Plan.Releases.Pop();
	TestFalse(TEXT("Identity mismatch"), Library::ImportSQLPlayerProfile(Plan, Other, Portable, Invalid,
		TEXT("other"), Tables, Rows, Report, Error));
	if (!Files.Save(Portable, Tampered, TEXT("UPDATE equipment SET player='ada'"))) return false;
	TestFalse(TEXT("Reject a foreign owner even in a later table"), Import(Output, Tampered, Invalid, true));
	TestTrue(TEXT("Partial work unpublished"), Rows == 0 && !IFileManager::Get().FileExists(*Invalid));
	TestTrue(TEXT("Opt-in replacement preserves other player rows"), Import(Played, Portable, Invalid, true) &&
		Files.Check(Invalid, "SELECT count(*)=2 FROM equipment"));
	return TestTrue(TEXT("Destination intact"), Files.Check(Other, "SELECT count(*)=1 FROM pilot"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPlayerMigrationTest, "UnrealExtendedSQL.World.LinkedPlayerUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLPlayerMigrationTest::RunTest(const FString&)
{
	using namespace ESQL::WorldTests;
	using Library = UESQLPersistenceLibrary;
	FFixture Files;
	if (!Files.bReady) return false;
	const FString Player = TEXT("ada");
	const FString Empty = Files.File(TEXT("empty.db"));
	const FString Original = Files.File(TEXT("original.db"));
	const FString Portable = Files.File(TEXT("v1.profile"));
	const FString Upgraded = Files.File(TEXT("v2.profile"));
	const FString Foreign = Files.File(TEXT("foreign.profile"));
	const FString Imported = Files.File(TEXT("imported.db"));
	const FString Invalid = Files.File(TEXT("failed.db"));
	const FString Related = TEXT("CREATE TABLE bags(id INTEGER PRIMARY KEY,player TEXT REFERENCES pilot(id)) STRICT;")
		TEXT("CREATE TABLE items(id TEXT PRIMARY KEY,bag INTEGER REFERENCES bags(id)) STRICT;")
		TEXT("CREATE TABLE tags(item TEXT REFERENCES items(id),label TEXT,PRIMARY KEY(item,label)) STRICT;");
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("travel");
	auto& First = Plan.Releases.AddDefaulted_GetRef();
	First.Version = 1;
	First.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,level INTEGER NOT NULL) STRICT;") + Related;
	TArray<FESQLPlayerTable> Tables = {
		{TEXT("pilot"), TEXT("id"), {TEXT("level")}, {}, {}, 1, 1},
		{TEXT("pilot"), TEXT("id"), {TEXT("score")}, {}, {}, 2, 0},
		{TEXT("bags"), TEXT("player"), {TEXT("id")}},
		{TEXT("items"), TEXT("bag"), {TEXT("id")}, TEXT("bags"), TEXT("id")},
		{TEXT("tags"), TEXT("item"), {TEXT("label")}, TEXT("items"), TEXT("id")}};
	FESQLUpgradeReport Report;
	FString Error;
	int64 Rows = 0;
	if (!Library::PrepareSQLWorld(Plan, {}, Empty, Report, Error)) { AddError(Error); return false; }
	if (!Files.Save(Empty, Original, TEXT("INSERT INTO pilot VALUES('ada',3),('ADA',7);")
		TEXT("INSERT INTO bags VALUES(1,'ada'),(2,'ADA');INSERT INTO items VALUES('x',1),('y',2);")
		TEXT("INSERT INTO tags VALUES('x','green'),('y','red');"))) return false;
	if (!Library::ExportSQLPlayerProfile(Plan, Original, Portable, Player, Tables, Rows, Error)) { AddError(Error); return false; }
	TestTrue(TEXT("Follow integer and text keys only for the exact owner"), Rows == 4 &&
		Files.Check(Portable, "SELECT count(*)=1 AND min(label)='green' FROM tags"));
	auto& Latest = Plan.Releases.AddDefaulted_GetRef();
	Latest.Version = 2;
	Latest.Schema = TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,score INTEGER NOT NULL) STRICT;") + Related;
	auto& Rule = Latest.CopyRules.AddDefaulted_GetRef();
	Rule.Table = TEXT("pilot");
	Rule.Fills.Add(TEXT("score"), TEXT("old_row.level * 10"));
	if (!Library::UpgradeSQLPlayerProfile(Plan, Portable, Upgraded, Player, Tables, Rows, Report, Error))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Upgrade privately through historical schema"), Rows == 4 && Report.PlayerSourceVersion == 1 &&
		Report.Version == 2 && Files.Check(Upgraded, "SELECT score=30 FROM pilot") &&
		Files.Check(Portable, "SELECT level=3 FROM pilot"));
	TestTrue(TEXT("Preview current player on new world"), Library::PreviewSQLPlayerImport(Plan, {}, Upgraded, Player,
		Tables, Rows, Report, Error) && Rows == 4 && Report.PlayerSourceVersion == 2);
	Plan.bUpgradePlayerProfiles = true;
	if (!Library::ImportSQLPlayerProfile(Plan, Original, Portable, Imported, Player, Tables, Rows, Report, Error, true))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("Replace graph without affecting the other owner"), Rows == 4 && Report.PlayerSourceVersion == 1 &&
		Files.Check(Imported, "SELECT (SELECT sum(score)=100 FROM pilot) AND (SELECT count(*)=2 FROM tags)"));
	if (!Files.Save(Upgraded, Foreign, TEXT("UPDATE tags SET item='y'"))) return false;
	TestFalse(TEXT("Reject an indirect link to a different owner"), Library::ImportSQLPlayerProfile(Plan, Imported,
		Foreign, Invalid, Player, Tables, Rows, Report, Error, true));
	Tables.Last().ParentTable = TEXT("tags");
	TestFalse(TEXT("Reject circular links"), Library::PreviewSQLPlayerImport(Plan, {}, Upgraded, Player, Tables,
		Rows, Report, Error));
	return TestTrue(TEXT("Nothing published on failure"), Rows == 0 && !FPaths::FileExists(Invalid));
}
#endif
