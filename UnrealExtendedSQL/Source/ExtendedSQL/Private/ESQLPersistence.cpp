// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPersistence.h"

#include "ESQLFileLayer.h"
#include "ESQLFormat.h"
#include "ESQLWorldInternal.h"
#include "HAL/FileManager.h"
#include "IncludeSQLite.h"
#include "Misc/Paths.h"

namespace ESQL::Persistence
{
	using namespace World;

	static bool Finish(const FESQLResult& Result, FString& Error)
	{
		Error = Result.Message;
		if (Result.SQLiteCode) Error += FString::Printf(TEXT(" (SQLite %d)"), Result.SQLiteCode);
		return Result.IsSuccess();
	}

	static FESQLResult Invalid(const FString& Detail)
	{
		return FESQLResult::Error(EESQLStatus::InvalidProfile, Detail);
	}

	struct FStatement
	{
		sqlite3_stmt* Handle = nullptr;
		~FStatement() { sqlite3_finalize(Handle); }

		bool Open(sqlite3* Db, const FString& Sql)
		{
			return sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Handle, nullptr) == SQLITE_OK && Handle;
		}
	};

	static bool Execute(sqlite3* Db, const FString& Sql)
	{
		return sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr) == SQLITE_OK;
	}

	static bool CountIs(sqlite3* Db, const FString& From, int64 Expected)
	{
		FStatement Check;
		return Check.Open(Db, TEXT("SELECT count(*) FROM ") + From) && sqlite3_step(Check.Handle) == SQLITE_ROW &&
			sqlite3_column_int64(Check.Handle, 0) == Expected && sqlite3_step(Check.Handle) == SQLITE_DONE;
	}

	static const FString Header = TEXT("CREATE TABLE esql_profile(profile TEXT, player TEXT, releases TEXT) STRICT");

	static FString HistorySignature(const FString& History)
	{
		const FTCHARToUTF8 Bytes(*History);
		return Fingerprint(Bytes.Get(), Bytes.Length());
	}

	static FESQLResult Layout(const FESQLWorldPlan& Plan, int32 Version, const TArray<FESQLPlayerTable>& Tables,
		TArray<FESQLPlayerTable>& Active, FString& Signature)
	{
		if (!Format::ValidName(Plan.ProfileId) || Version < 1 || Version > Plan.Releases.Num())
			return Invalid(TEXT("Missing profile ID or releases."));
		FString History;
		for (int32 Index = 0; Index < Version; ++Index)
		{
			const auto& Release = Plan.Releases[Index];
			const FString Checksum = FESQLWorld::Checksum(Release);
			if (Release.Version != Index + 1 || (!Release.ExpectedChecksum.IsEmpty() && !Release.ExpectedChecksum.Equals(Checksum)))
				return Invalid(TEXT("Invalid or changed player profile release."));
			History += Checksum;
		}
		TMap<FString, const FESQLPlayerTable*> Seen;
		for (const auto& Spec : Tables)
		{
			if (Spec.FirstVersion < 1 || (Spec.LastVersion && Spec.LastVersion < Spec.FirstVersion))
				return Invalid(TEXT("Invalid player projection interval for ") + Spec.Table);
			if (Version < Spec.FirstVersion || (Spec.LastVersion && Version > Spec.LastVersion)) continue;
			if (!ProjectTable(Spec.Table) || Seen.Contains(Spec.Table) || !Format::ValidName(Spec.OwnerColumn))
				return Invalid(TEXT("Invalid or duplicate profile table ") + Spec.Table);
			TSet<FString> Names = { Spec.OwnerColumn };
			for (const auto& Column : Spec.Columns)
			{
				if (!Format::ValidName(Column) || Names.Contains(Column))
					return Invalid(TEXT("Invalid or duplicate profile field in ") + Spec.Table);
				Names.Add(Column);
			}
			if (!Spec.ParentTable.IsEmpty() || !Spec.ParentColumn.IsEmpty())
			{
				const auto* Parent = Seen.FindRef(Spec.ParentTable);
				if (!Parent || (Parent->OwnerColumn != Spec.ParentColumn && !Parent->Columns.Contains(Spec.ParentColumn)))
					return Invalid(TEXT("Declare the parent and project its key before ") + Spec.Table);
			}
			Seen.Add(Spec.Table, &Spec);
			Active.Add(Spec);
		}
		if (Active.IsEmpty()) return Invalid(TEXT("No player tables declared for this release."));
		Signature = HistorySignature(History);
		return {};
	}

	static bool ValidPlayer(const FString& Player)
	{
		return !Player.IsEmpty() && Player.Len() <= 256 && Player.Len() == FCString::Strlen(*Player);
	}

	static TArray<FString> Projected(const FESQLPlayerTable& Spec)
	{
		TArray<FString> Fields = { Quote(Spec.OwnerColumn) };
		for (const auto& Column : Spec.Columns) Fields.Add(Quote(Column));
		return Fields;
	}

	static FString Schema(const FESQLPlayerTable& Spec)
	{
		return TEXT("CREATE TABLE ") + Quote(Spec.Table) + TEXT("(") +
			FString::Join(Projected(Spec), TEXT(" ANY,")) + TEXT(" ANY) STRICT");
	}

	static FESQLResult CreateSchema(sqlite3* Db, const FString& Project, const FString& Player,
		const TArray<FESQLPlayerTable>& Active, const FString& Signature)
	{
		if (!Db || !ValidPlayer(Player) || !CountIs(Db, TEXT("main.sqlite_schema"), 0) ||
			!Execute(Db, TEXT("BEGIN"))) return Invalid(TEXT("Provide a blank database and a player ID."));
		FString Sql = Header + TEXT(";INSERT INTO esql_profile VALUES(") + Literal(Project) +
			TEXT(",") + Literal(Player) + TEXT(",") + Literal(Signature) + TEXT(");");
		for (const auto& Spec : Active) Sql += Schema(Spec) + TEXT(";");
		if (Execute(Db, Sql + TEXT("COMMIT"))) return {};
		Execute(Db, TEXT("ROLLBACK"));
		return Invalid(TEXT("Cannot create portable profile layout."));
	}

	// Links require a single unique parent key, with identical storage type on both sides. Explicit
	// BINARY comparisons keep case folding and implicit collation from broadening the ownership set.
	static FESQLResult Ownership(sqlite3* Db, const FString& Owner, const TArray<FESQLPlayerTable>& Active,
		TMap<FString, FString>& Predicates)
	{
		for (const auto& Spec : Active)
		{
			const FString Metadata = TEXT("pragma_table_xinfo(") + Literal(Spec.Table) + TEXT(",'main') WHERE hidden=0 AND ");
			TArray<FString> Names = { Literal(Spec.OwnerColumn) };
			for (const auto& Column : Spec.Columns) Names.Add(Literal(Column));
			const FString Selection = TEXT("name IN (") + FString::Join(Names, TEXT(",")) + TEXT(")");
			if (!CountIs(Db, TEXT("main.sqlite_schema WHERE type='table' AND name=") + Literal(Spec.Table), 1) ||
				!CountIs(Db, Metadata + Selection, Names.Num()) || !CountIs(Db, Metadata + TEXT("pk>0 AND NOT ") + Selection, 0))
				return Invalid(TEXT("Expected writable columns and all key fields for ") + Spec.Table);

			const FString Field = Quote(Spec.OwnerColumn) + TEXT(" COLLATE BINARY");
			if (Spec.ParentTable.IsEmpty())
			{
				if (!CountIs(Db, Metadata + TEXT("type='TEXT' AND name=") + Literal(Spec.OwnerColumn), 1))
					return Invalid(TEXT("Expected a TEXT owner for ") + Spec.Table);
				Predicates.Add(Spec.Table, Field + TEXT("=") + Owner);
				continue;
			}
			const FString Keys = TEXT("pragma_table_xinfo(") + Literal(Spec.ParentTable) + TEXT(",'main') WHERE pk>0");
			const FString Key = Keys + TEXT(" AND name=") + Literal(Spec.ParentColumn);
			if (!CountIs(Db, Keys, 1) || !CountIs(Db, Key + TEXT(" AND type IN ('TEXT','INTEGER')"), 1) ||
				!CountIs(Db, Metadata + TEXT("name=") + Literal(Spec.OwnerColumn) + TEXT(" AND type=(SELECT type FROM ") + Key + TEXT(")"), 1))
				return Invalid(TEXT("Expected a matching single TEXT or INTEGER parent key for ") + Spec.Table);
			Predicates.Add(Spec.Table, Field + TEXT(" IN (SELECT ") + Quote(Spec.ParentColumn) +
				TEXT(" FROM main.") + Quote(Spec.ParentTable) + TEXT(" WHERE ") + Predicates.FindChecked(Spec.ParentTable) + TEXT(")"));
		}
		return {};
	}

	// Export only a projection of project-owned tables. Never copy DDL, triggers, ledger rows or world metadata.
	static FESQLResult Transfer(sqlite3* Db, sqlite3* Portable, const FESQLWorldPlan& Plan, const FString& Player,
		const TArray<FESQLPlayerTable>& Tables, int32 Version, bool bImport, bool bReplace, int64& Count)
	{
		if (!ValidPlayer(Player)) return Invalid(TEXT("Provide a player ID."));
		TArray<FESQLPlayerTable> Active;
		FString Signature;
		auto Result = Layout(Plan, Version, Tables, Active, Signature);
		if (!Result.IsSuccess()) return Result;
		const FString Owner = Literal(Player);
		TMap<FString, FString> Predicates;
		Result = Ownership(Db, Owner, Active, Predicates);
		if (!Result.IsSuccess()) return Result;
		if (!bImport)
		{
			Result = CreateSchema(Portable, Plan.ProfileId, Player, Active, Signature);
			if (!Result.IsSuccess()) return Result;
			if (!Execute(Portable, TEXT("BEGIN"))) return Invalid(TEXT("Cannot start player transfer."));
		}
		else
		{
			if (!CountIs(Portable, TEXT("main.sqlite_schema"), Active.Num() + 1) ||
				!CountIs(Portable, TEXT("main.sqlite_schema WHERE sql=") + Literal(Header), 1) ||
				!CountIs(Portable, TEXT("main.esql_profile"), 1) ||
				!CountIs(Portable, TEXT("main.esql_profile WHERE profile=") + Literal(Plan.ProfileId) +
				TEXT(" AND player=") + Owner + TEXT(" AND releases=") + Literal(Signature), 1))
				return Invalid(TEXT("Profile identity, release history or layout mismatch."));
			if (!bReplace && !CountIs(Db, TEXT("esql_player WHERE id=") + Owner, 0))
				return Invalid(TEXT("This player is already registered."));
			for (const auto& Spec : Active)
				if (!CountIs(Portable, TEXT("main.sqlite_schema WHERE type='table' AND sql=") + Literal(Schema(Spec)), 1))
					return Invalid(TEXT("Unexpected profile columns for ") + Spec.Table);

			// Check the whole portable graph. Remove children first while the old owner links still exist.
			for (int32 Index = Active.Num() - 1; Index >= 0; --Index)
			{
				const FString& Table = Active[Index].Table;
				const FString Name = TEXT("main.") + Quote(Table);
				const FString& Predicate = Predicates.FindChecked(Table);
				if (!CountIs(Portable, Name + TEXT(" WHERE (") + Predicate + TEXT(") IS NOT TRUE"), 0))
					return Invalid(TEXT("Foreign or unlinked player row in ") + Table);
				const FString Owned = Name + TEXT(" WHERE ") + Predicate;
				if (bReplace ? !Execute(Db, TEXT("DELETE FROM ") + Owned) : !CountIs(Db, Owned, 0))
					return Invalid(TEXT("Cannot replace player rows in ") + Table);
			}
		}
		for (const auto& Spec : Active)
		{
			const FString Name = Quote(Spec.Table);
			const auto Fields = Projected(Spec);
			const FString List = FString::Join(Fields, TEXT(","));
			const FString Owned = TEXT(" WHERE ") + Predicates.FindChecked(Spec.Table);
			const int64 Start = Count;
			FStatement Read, Write;
			TArray<FString> Parameters;
			Parameters.Init(TEXT("?"), Fields.Num());
			if (!Read.Open(bImport ? Portable : Db, TEXT("SELECT ") + List + TEXT(" FROM main.") + Name +
				(bImport ? FString() : Owned)) ||
				!Write.Open(bImport ? Db : Portable, TEXT("INSERT OR ABORT INTO main.") + Name + TEXT("(") +
					List + TEXT(") VALUES(") + FString::Join(Parameters, TEXT(",")) + TEXT(")")))
				return Invalid(TEXT("Cannot prepare player transfer for ") + Spec.Table);
			int Code;
			while ((Code = sqlite3_step(Read.Handle)) == SQLITE_ROW)
			{
				for (int32 I = 0; I < Fields.Num(); ++I)
					if (sqlite3_bind_value(Write.Handle, I + 1, sqlite3_column_value(Read.Handle, I)) != SQLITE_OK)
						return Invalid(TEXT("Cannot transfer field in ") + Spec.Table);
				if (sqlite3_step(Write.Handle) != SQLITE_DONE || sqlite3_reset(Write.Handle) != SQLITE_OK)
					return Invalid(TEXT("Player row violates destination constraints in ") + Spec.Table);
				++Count;
			}
			if (Code != SQLITE_DONE || !CountIs(bImport ? Db : Portable, Name + Owned, Count - Start))
				return Invalid(TEXT("Player ownership or row count changed in ") + Spec.Table);
		}
		if (Count == 0) return Invalid(TEXT("Refused an empty player profile."));
		if (bImport)
		{
			if (!Execute(Db, TEXT("INSERT INTO esql_player VALUES(") + Owner + TEXT(") ON CONFLICT(id) DO NOTHING")))
				return Invalid(TEXT("Cannot register player."));
		}
		else if (!Execute(Portable, TEXT("COMMIT"))) return Invalid(TEXT("Cannot finalize the player profile."));
		return {};
	}

	static FESQLResult OpenPortable(const FESQLWorldPlan& Plan, const FString& ProfilePath, const FString& Player,
		const TArray<FESQLPlayerTable>& Tables, bool bForceUpgrade, TUniquePtr<FPrivateWorld>& Portable,
		int64& ProjectedRows, FESQLUpgradeReport& Report)
	{
		if (ProfilePath.IsEmpty() || FPaths::IsRelative(ProfilePath) || ProfilePath.Len() != FCString::Strlen(*ProfilePath) ||
			!ValidPlayer(Player) || Plan.MaxImageMB < 1 || Plan.MaxImageMB > 1024)
			return Invalid(TEXT("Provide an absolute player profile path, player ID and valid image limit."));
		if (!FileLayer::IsSupported() || !FileLayer::Register()) return Invalid(TEXT("SQLite file layer unavailable."));
		FESQLProfile Reader;
		Reader.Role = EESQLRole::Inspector;
		Reader.OpenMode = EESQLOpenMode::ReadOnly;
		Reader.Path = ProfilePath;
		Reader.MaxImageMB = Plan.MaxImageMB;
		Portable = MakeUnique<FPrivateWorld>();
		auto Result = Portable->Connection.Open(Reader);
		if (!Result.IsSuccess()) return Result;
		sqlite3* Db = Portable->Connection.Get();
		if (!CountIs(Db, TEXT("main.sqlite_schema WHERE type='table' AND sql=") + Literal(Header), 1))
			return Invalid(TEXT("Missing player profile header."));

		int32 Version = 0;
		FString History;
		for (const auto& Entry : Plan.Releases)
		{
			History += FESQLWorld::Checksum(Entry);
			if (CountIs(Db, TEXT("main.esql_profile WHERE releases=") + Literal(HistorySignature(History)), 1))
			{
				Version = Entry.Version;
				break;
			}
		}
		if (!Version || Version < Plan.OldestSupportedVersion ||
			(!bForceUpgrade && !Plan.bUpgradePlayerProfiles && Version != Plan.Releases.Num()))
			return Invalid(TEXT("The profile does not match a supported release history."));
		Report.PlayerSourceVersion = Version;
		if (!bForceUpgrade && Version == Plan.Releases.Num()) return {};

		// Rehydrate with the exact historical projection and trusted project schema. Replay the world
		// migration chain in isolation, then project again so no private data reaches the destination.
		FESQLWorldPlan Isolated = Plan;
		Isolated.Players.Reset();
		TUniquePtr<FPrivateWorld> Migrated;
		Result = Build(Isolated, {}, Report, Migrated, false, [&](sqlite3* Target)
		{
			int64 OriginalRows = 0;
			return Transfer(Target, Db, Plan, Player, Tables, Version, true, false, OriginalRows);
		}, Version);
		Report.PlayerSourceVersion = Version;
		if (!Result.IsSuccess()) return Result;
		Portable = MakeUnique<FPrivateWorld>();
		Result = Portable->Connection.Open(FESQLProfile{});
		if (!Result.IsSuccess()) return Result;
		return Transfer(Migrated->Connection.Get(), Portable->Connection.Get(), Plan, Player, Tables,
			Plan.Releases.Num(), false, false, ProjectedRows);
	}

	static FESQLResult Import(const FESQLWorldPlan& Plan, const FString& SourcePath, const FString& ProfilePath,
		const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables, bool bReplaceExisting, int64& Count,
		FESQLUpgradeReport& Report, TUniquePtr<FPrivateWorld>& Candidate)
	{
		Report = {};
		TUniquePtr<FPrivateWorld> Portable;
		FESQLUpgradeReport Upgrade;
		int64 ProjectedRows = 0;
		auto Result = OpenPortable(Plan, ProfilePath, PlayerId, Tables, false, Portable, ProjectedRows, Upgrade);
		if (Result.IsSuccess())
		{
			Result = Build(Plan, SourcePath, Report, Candidate, false, [&](sqlite3* Db)
			{
				return Transfer(Db, Portable->Connection.Get(), Plan, PlayerId, Tables, Plan.Releases.Num(),
					true, bReplaceExisting, Count);
			});
		}
		Report.PlayerSourceVersion = Upgrade.PlayerSourceVersion;
		Report.AppliedRenames.Append(MoveTemp(Upgrade.AppliedRenames));
		return Result;
	}
}

FString UESQLPersistenceLibrary::SQLReleaseChecksum(const FESQLRelease& Release)
{
	return FESQLWorld::Checksum(Release);
}

bool UESQLPersistenceLibrary::PrepareSQLWorld(const FESQLWorldPlan& Plan, const FString& SourcePath,
	const FString& CandidatePath, FESQLUpgradeReport& Report, FString& Error, bool bRestore)
{
	return ESQL::Persistence::Finish(FESQLWorld::Prepare(Plan, SourcePath, CandidatePath, Report, bRestore), Error);
}

bool UESQLPersistenceLibrary::PreviewSQLUpgrade(const FESQLWorldPlan& Plan, const FString& SourcePath,
	FESQLUpgradeReport& Report, FString& Error)
{
	TUniquePtr<ESQL::World::FPrivateWorld> Candidate;
	return ESQL::Persistence::Finish(ESQL::World::Build(Plan, SourcePath, Report, Candidate), Error);
}

bool UESQLPersistenceLibrary::CheckSQLSaveArchive(const FESQLWorldPlan& Plan, const FString& Directory,
	TArray<FESQLSaveCheck>& Checks, FString& Error, FString Extension)
{
	Checks.Reset();
	Error.Reset();
	if (Directory.IsEmpty() || Directory.Len() != FCString::Strlen(*Directory) ||
		FPaths::IsRelative(Directory) || !ESQL::Format::ValidName(Extension))
	{
		Error = TEXT("Provide an absolute directory and a file extension without a period.");
		return false;
	}
	if (!ESQL::FileLayer::IsNativeReady())
	{
		Error = TEXT("Native SQL save archives are unavailable on this target.");
		return false;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *Directory, *(TEXT("*.") + Extension), true, false);
	Files.Sort();
	int32 Failed = 0;
	for (const auto& File : Files)
	{
		auto& Check = Checks.AddDefaulted_GetRef();
		Check.File = File;
		Check.bPassed = PreviewSQLUpgrade(Plan, File, Check.Upgrade, Check.Error);
		if (!Check.bPassed) ++Failed;
	}
	if (Files.IsEmpty()) Error = TEXT("No archived saves found.");
	else if (Failed) Error = FString::Printf(TEXT("%d of %d archived saves failed."), Failed, Files.Num());
	return Error.IsEmpty();
}

bool UESQLPersistenceLibrary::ExportSQLPlayerProfile(const FESQLWorldPlan& Plan, const FString& SourcePath,
	const FString& ProfilePath, const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables,
	int64& Rows, FString& Error)
{
	using namespace ESQL;
	Rows = 0;
	if (SourcePath.IsEmpty()) return Persistence::Finish(Persistence::Invalid(TEXT("Missing source world.")), Error);
	TUniquePtr<World::FPrivateWorld> Source;
	FESQLUpgradeReport Report;
	// Inspect players who already exist. A caller's newcomer list cannot synthesize an export.
	FESQLWorldPlan Existing = Plan;
	Existing.Players.Reset();
	auto Result = World::Build(Existing, SourcePath, Report, Source);
	World::FPrivateWorld Portable;
	if (Result.IsSuccess()) Result = Portable.Connection.Open(FESQLProfile{});
	int64 Count = 0;
	if (Result.IsSuccess()) Result = Persistence::Transfer(Source->Connection.Get(), Portable.Connection.Get(),
		Plan, PlayerId, Tables, Plan.Releases.Num(), false, false, Count);
	if (Result.IsSuccess()) Result = Portable.Connection.CopyTo(ProfilePath);
	if (Result.IsSuccess()) Rows = Count;
	return Persistence::Finish(Result, Error);
}

bool UESQLPersistenceLibrary::GetSQLPlayerLayout(const FESQLWorldPlan& Plan, const TArray<FESQLPlayerTable>& Tables,
	TArray<FESQLPlayerTable>& Active, FString& Signature, FString& Error)
{
	using namespace ESQL::Persistence;
	TArray<FESQLPlayerTable> Resolved;
	Signature.Reset();
	auto Result = Layout(Plan, Plan.Releases.Num(), Tables, Resolved, Signature);
	Active.Reset();
	if (Result.IsSuccess()) Active = MoveTemp(Resolved);
	return Finish(Result, Error);
}

bool UESQLPersistenceLibrary::CreateSQLPlayerLayout(sqlite3* Db, const FESQLWorldPlan& Plan, const FString& PlayerId,
	const TArray<FESQLPlayerTable>& Tables, FString& Error)
{
	TArray<FESQLPlayerTable> Active;
	FString Signature;
	if (!GetSQLPlayerLayout(Plan, Tables, Active, Signature, Error)) return false;
	return ESQL::Persistence::Finish(ESQL::Persistence::CreateSchema(Db, Plan.ProfileId, PlayerId, Active, Signature), Error);
}

bool UESQLPersistenceLibrary::UpgradeSQLPlayerProfile(const FESQLWorldPlan& Plan, const FString& ProfilePath,
	const FString& CandidatePath, const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables,
	int64& Rows, FESQLUpgradeReport& Report, FString& Error)
{
	using namespace ESQL;
	Rows = 0;
	Report = {};
	TUniquePtr<World::FPrivateWorld> Portable;
	int64 Count = 0;
	auto Result = Persistence::OpenPortable(Plan, ProfilePath, PlayerId, Tables, true, Portable, Count, Report);
	if (Result.IsSuccess()) Result = Portable->Connection.CopyTo(CandidatePath);
	if (Result.IsSuccess()) Rows = Count;
	return Persistence::Finish(Result, Error);
}

bool UESQLPersistenceLibrary::PreviewSQLPlayerImport(const FESQLWorldPlan& Plan, const FString& SourcePath,
	const FString& ProfilePath, const FString& PlayerId, const TArray<FESQLPlayerTable>& Tables,
	int64& Rows, FESQLUpgradeReport& Report, FString& Error, bool bReplaceExisting)
{
	using namespace ESQL;
	TUniquePtr<World::FPrivateWorld> Candidate;
	int64 Count = 0;
	const auto Result = Persistence::Import(Plan, SourcePath, ProfilePath, PlayerId, Tables, bReplaceExisting,
		Count, Report, Candidate);
	Rows = Result.IsSuccess() ? Count : 0;
	return Persistence::Finish(Result, Error);
}

bool UESQLPersistenceLibrary::ImportSQLPlayerProfile(const FESQLWorldPlan& Plan, const FString& SourcePath,
	const FString& ProfilePath, const FString& CandidatePath, const FString& PlayerId,
	const TArray<FESQLPlayerTable>& Tables, int64& Rows, FESQLUpgradeReport& Report, FString& Error, bool bReplaceExisting)
{
	using namespace ESQL;
	Rows = 0;
	TUniquePtr<World::FPrivateWorld> Candidate;
	int64 Count = 0;
	auto Result = Persistence::Import(Plan, SourcePath, ProfilePath, PlayerId, Tables, bReplaceExisting,
		Count, Report, Candidate);
	if (Result.IsSuccess()) Result = Candidate->Connection.CopyTo(CandidatePath);
	if (Result.IsSuccess()) Rows = Count;
	return Persistence::Finish(Result, Error);
}
