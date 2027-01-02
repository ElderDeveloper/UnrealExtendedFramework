// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorld.h"

#include "ESQLConnection.h"
#include "ESQLFileLayer.h"
#include "ESQLFormat.h"
#include "ESQLLedger.h"
#include "ESQLStorageInternal.h"
#include "ESQLWorldInternal.h"
#include "HAL/FileManager.h"
#include "Hash/xxhash.h"
#include "IncludeSQLite.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::World
{
	constexpr int32 Application = 0x4553514c;

	FString Fingerprint(const void* Bytes, int32 Count)
	{
		uint8 Hash[16];
		FXxHash128::HashBuffer(Bytes, Count).ToByteArray(Hash);
		return BytesToHex(Hash, UE_ARRAY_COUNT(Hash));
	}

	FString Quote(const FString& Name)
	{
		return TEXT("\"") + Name.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\"");
	}

	FString Field(sqlite3_stmt* Stmt, int32 Index)
	{
		const auto* Value = reinterpret_cast<const char*>(sqlite3_column_text(Stmt, Index));
		return Value ? FString(UTF8_TO_TCHAR(Value)) : FString();
	}

	FString StepName(const FESQLRelease& Release)
	{
		return Release.MigrationName.IsEmpty() ? FString::Printf(TEXT("%04d_schema.sql"), Release.Version) : Release.MigrationName;
	}

	FESQLResult Failed(const FString& Message, int Code = 0)
	{
		return FESQLResult::Error(EESQLStatus::UpgradeFailed, Message, Code);
	}
}

FString FESQLWorld::Checksum(const FESQLRelease& Release)
{
	// Length-prefix every variable part. Canonical line endings keep a Windows checkout portable.
	FString Text;
	auto Add = [&Text](FString Value)
	{
		Value.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
#if ESQL_WITH_PLATFORM_SAVES
		// Releases authored on Win64 prefix UTF-16 code units, even on a UTF-32 host.
		if constexpr (sizeof(TCHAR) == 4)
		{
			int64 Units = Value.Len();
			for (const uint32 CodePoint : Value) Units += CodePoint > 0xffff;
			Text += LexToString(Units) + TEXT(":") + Value;
			return;
		}
#endif
		Text += FString::FromInt(Value.Len()) + TEXT(":") + Value;
	};
	Add(FString::FromInt(Release.Version));
	Add(ESQL::World::StepName(Release));
	Add(Release.Schema);
	Add(Release.Migration);
	Add(Release.WorldSeed);
	Add(Release.PlayerSeed);
	Add(Release.CheckSql);
	Add(FString::FromInt(Release.References.Num()));
	for (const auto& Ref : Release.References)
	{
		Add(Ref.Table);
		Add(Ref.Column);
		Add(Ref.CatalogTable);
		Add(Ref.CatalogColumn);
		Add(FString::FromInt(static_cast<int32>(Ref.WhenRemoved)));
		Add(FString::FromInt(Ref.MaxOnCollision.Num()));
		for (const auto& Name : Ref.MaxOnCollision) Add(Name);
	}
	for (const auto& Item : Release.Renames)
	{
		Add(Item.CatalogTable);
		Add(Item.OldId);
		Add(Item.NewId);
	}
	// Preserve checksums of releases created before copy rules were added.
	if (!Release.CopyRules.IsEmpty())
	{
		Add(TEXT("copy_rules_v1"));
		Add(FString::FromInt(Release.CopyRules.Num()));
		const auto AddMap = [&Add](const TMap<FString, FString>& Map)
		{
			TArray<FString> Keys;
			Map.GetKeys(Keys);
			Keys.Sort();
			Add(FString::FromInt(Keys.Num()));
			for (const auto& Key : Keys)
			{
				Add(Key);
				Add(Map.FindChecked(Key));
			}
		};
		for (const auto& Rule : Release.CopyRules)
		{
			Add(Rule.Table);
			Add(Rule.SourceTable);
			AddMap(Rule.Aliases);
			AddMap(Rule.Fills);
			Add(Rule.KeepWhere);
		}
	}
	// Keep every pre-existing release checksum stable when none of these rules are present.
	for (int32 Index = 0; Index < Release.References.Num(); ++Index)
	{
		const auto& Ref = Release.References[Index];
		if (Ref.WhenColumn.IsEmpty() && Ref.WhenValues.IsEmpty() && Ref.Prefix.IsEmpty() && Ref.SuffixSeparator.IsEmpty()) continue;
		Add(TEXT("reference_scope_v1"));
		Add(FString::FromInt(Index));
		Add(Ref.WhenColumn);
		Add(Ref.Prefix);
		Add(Ref.SuffixSeparator);
		Add(FString::FromInt(Ref.WhenValues.Num()));
		for (const auto& Value : Ref.WhenValues) Add(Value);
	}
	const FTCHARToUTF8 Utf8(*Text);
	return ESQL::World::Fingerprint(Utf8.Get(), Utf8.Length());
}

namespace ESQL::World
{
	// A runner owns a private candidate. Keep the first failure and never continue a partial upgrade.
	struct FRun
	{
		sqlite3* Db;
		FESQLResult Status;

		explicit FRun(sqlite3* InDb) : Db(InDb) {}

		bool Fail(const FString& Detail, int Code = 0)
		{
			if (Status.IsSuccess()) Status = Failed(Detail, Code);
			return false;
		}

		bool Exec(const FString& Sql, const FString& Label)
		{
			if (!Status.IsSuccess()) return false;
			const int Code = sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr);
			return Code == SQLITE_OK || Fail(Label, Code);
		}

		bool Query(const FString& Sql, TFunctionRef<bool(sqlite3_stmt*)> Visit)
		{
			if (!Status.IsSuccess()) return false;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); };
			int Code = sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr);
			if (Code != SQLITE_OK || !Stmt) return Fail(TEXT("Cannot inspect world. ") + Sql, Code);
			while ((Code = sqlite3_step(Stmt)) == SQLITE_ROW)
				if (!Visit(Stmt)) return false;
			return Code == SQLITE_DONE || Fail(TEXT("Failed reading world. ") + Sql, Code);
		}

		int64 Number(const FString& Sql)
		{
			int64 Value = -1;
			Query(Sql, [&Value](sqlite3_stmt* Row)
			{
				Value = sqlite3_column_int64(Row, 0);
				return true;
			});
			return Value;
		}

		bool Verify()
		{
			bool bOk = false;
			return Query(TEXT("PRAGMA main.integrity_check(1)"), [&](sqlite3_stmt* Row)
			{
				bOk = Field(Row, 0).Equals(TEXT("ok"));
				return bOk || Fail(TEXT("World integrity check failed."));
			}) && bOk && Query(TEXT("PRAGMA main.foreign_key_check"), [&](sqlite3_stmt* Row)
			{
				return Fail(TEXT("Invalid foreign key in ") + Field(Row, 0));
			});
		}

		enum class EScript { Schema, Migration, Seed, Check };

		static int Authorize(void* Context, int Op, const char* Name, const char* Arg, const char* Schema, const char* Trigger)
		{
			const EScript Mode = *static_cast<EScript*>(Context);
			if (Op == SQLITE_TRANSACTION || Op == SQLITE_SAVEPOINT || Op == SQLITE_ATTACH || Op == SQLITE_DETACH
				|| Op == SQLITE_PRAGMA || Op == SQLITE_CREATE_VTABLE || Op == SQLITE_DROP_VTABLE) return SQLITE_DENY;
			if (Op == SQLITE_FUNCTION && Arg && !sqlite3_stricmp(Arg, "load_extension")) return SQLITE_DENY;
			if (Mode == EScript::Schema)
			{
				// Schema files may install objects. Only the runner can write initial data or history.
				switch (Op)
				{
				case SQLITE_CREATE_TABLE:
				case SQLITE_CREATE_INDEX:
				case SQLITE_CREATE_TRIGGER:
				case SQLITE_CREATE_VIEW:
					return Name && sqlite3_strnicmp(Name, "esql_", 5) ? SQLITE_OK : SQLITE_DENY;
				case SQLITE_INSERT:
				case SQLITE_DELETE:
				case SQLITE_UPDATE:
					return Name && !sqlite3_stricmp(Name, "sqlite_master") ? SQLITE_OK : SQLITE_DENY;
				case SQLITE_SELECT:
				case SQLITE_FUNCTION:
				case SQLITE_READ:
				case SQLITE_REINDEX:
					return SQLITE_OK;
				default: return SQLITE_DENY;
				}
			}
			if (Op == SQLITE_SELECT || Op == SQLITE_FUNCTION || Op == SQLITE_RECURSIVE) return SQLITE_OK;
			const bool bTemp = Schema && !sqlite3_stricmp(Schema, "temp");
			if (Op == SQLITE_READ)
			{
				if (Schema && !sqlite3_stricmp(Schema, "catalog") && Mode == EScript::Migration) return SQLITE_DENY;
				return SQLITE_OK;
			}
			if (Mode == EScript::Check) return SQLITE_DENY;
			if (bTemp && Mode == EScript::Migration) return SQLITE_OK;
			if (!Schema || sqlite3_stricmp(Schema, "main") || !Name || !sqlite3_strnicmp(Name, "esql_", 5) ||
				!sqlite3_strnicmp(Name, "sqlite_", 7)) return SQLITE_DENY;
			if (Op == SQLITE_INSERT) return SQLITE_OK;
			if ((Op == SQLITE_UPDATE || Op == SQLITE_DELETE) && (Mode == EScript::Migration || Trigger)) return SQLITE_OK;
			return SQLITE_DENY;
		}

		bool Script(const FString& Sql, EScript Mode, const FString& Label, const FString* Player = nullptr)
		{
			if (!Status.IsSuccess()) return false;
			if (Sql.IsEmpty()) return true;
			if (Sql.Len() != FCString::Strlen(*Sql) || sqlite3_set_authorizer(Db, &Authorize, &Mode) != SQLITE_OK)
				return Fail(Label);
			ON_SCOPE_EXIT { sqlite3_set_authorizer(Db, nullptr, nullptr); };
			const FTCHARToUTF8 Text(*Sql);
			const char* Next = Text.Get();
			bool bBound = false;
			while (*Next)
			{
				sqlite3_stmt* Stmt = nullptr;
				ON_SCOPE_EXIT { sqlite3_finalize(Stmt); };
				const char* Tail = nullptr;
				int Code = sqlite3_prepare_v2(Db, Next, -1, &Stmt, &Tail);
				if (Code != SQLITE_OK || !Tail || Tail <= Next) return Fail(Label, Code);
				Next = Tail;
				if (!Stmt) continue;
				// SQLite authorizes REPLACE as INSERT, without a separate delete callback.
				// Seed statements must select their conflict target explicitly.
				if (Mode == EScript::Seed)
				{
					const char* Head = sqlite3_sql(Stmt);
					auto Keyword = [&Head](const char* Word)
					{
						while (*Head)
						{
							while (*Head && (*Head == ';' || *Head <= ' ')) ++Head;
							if (!FCStringAnsi::Strncmp(Head, "--", 2))
							{
								while (*Head && *Head != '\n') ++Head;
							}
							else if (!FCStringAnsi::Strncmp(Head, "/*", 2))
							{
								Head = FCStringAnsi::Strstr(Head + 2, "*/");
								if (!Head) return false;
								Head += 2;
							}
							else break;
						}
						const int32 Size = FCStringAnsi::Strlen(Word);
						if (sqlite3_strnicmp(Head, Word, Size)) return false;
						Head += Size;
						return true;
					};
					if (!Head || !Keyword("INSERT") || !Keyword("INTO")) return Fail(Label + TEXT(" requires INSERT INTO."));
				}
				const int N = sqlite3_bind_parameter_count(Stmt);
				if (N)
				{
					if (!Player || N != 1 || !sqlite3_bind_parameter_index(Stmt, ":player") ||
						sqlite3_bind_text(Stmt, 1, TCHAR_TO_UTF8(**Player), -1, SQLITE_TRANSIENT) != SQLITE_OK)
						return Fail(Label + TEXT(" has invalid parameters."));
					bBound = true;
				}
				Code = sqlite3_step(Stmt);
				if (Code != SQLITE_DONE) return Fail(Label, Code);
			}
			return !Player || bBound || Fail(Label + TEXT(" needs :player."));
		}
	};
}

FESQLResult FESQLWorld::ReadMeta(sqlite3* Db, FESQLUpgradeReport& Out)
{
	using namespace ESQL::World;
	if (!Db) return Failed(TEXT("Missing world."));
	FRun Run(Db);
	if (Run.Number(TEXT("PRAGMA main.application_id")) != Application)
		return Failed(TEXT("Not an Extended SQL world."));
	const int64 Version = Run.Number(TEXT("PRAGMA main.user_version"));
	if (Version <= 0 || Version > MAX_int32) return Failed(TEXT("Invalid world version."));
	Out.Version = static_cast<int32>(Version);
	bool bFound = false;
	Run.Query(TEXT("SELECT profile,world_id,revision,epoch,clock FROM main.esql_meta WHERE id=1"), [&](sqlite3_stmt* Row)
	{
		Out.ProfileId = Field(Row, 0);
		Out.WorldId = Field(Row, 1);
		Out.Revision = sqlite3_column_int64(Row, 2);
		Out.Epoch = sqlite3_column_int64(Row, 3);
		Out.ClockUs = sqlite3_column_int64(Row, 4);
		FGuid Id;
		bFound = ESQL::Format::ValidName(Out.ProfileId) && FGuid::Parse(Out.WorldId, Id) && Id.IsValid() &&
			Out.Revision >= 0 && Out.Epoch > 0 && Out.ClockUs >= 0;
		return true;
	});
	return bFound ? Run.Status : Failed(TEXT("Missing or invalid world identity."));
}

namespace ESQL::World
{
	constexpr const TCHAR* Metadata =
		TEXT("CREATE TABLE esql_meta(id INTEGER PRIMARY KEY CHECK(id=1),profile TEXT NOT NULL,world_id TEXT NOT NULL,")
		TEXT("revision INTEGER NOT NULL CHECK(revision>=0),clock INTEGER NOT NULL,catalog_hash TEXT NOT NULL,")
		TEXT("epoch INTEGER NOT NULL CHECK(epoch>0)) STRICT;")
		TEXT("CREATE TABLE esql_migration(version INTEGER PRIMARY KEY,name TEXT NOT NULL UNIQUE,checksum TEXT NOT NULL) STRICT;")
		TEXT("CREATE TABLE esql_pack(id TEXT PRIMARY KEY,version INTEGER NOT NULL CHECK(version>0),digest TEXT NOT NULL) STRICT;")
		TEXT("CREATE TABLE esql_player(id TEXT PRIMARY KEY) STRICT;");

	// Names and values from metadata are escaped separately. The source's sqlite_schema text is never executed.
	FString Literal(const FString& Value)
	{
		return TEXT("'") + Value.Replace(TEXT("'"), TEXT("''"), ESearchCase::CaseSensitive) + TEXT("'");
	}

	bool Tables(FRun& Run, const TCHAR* Schema, TArray<FString>& Out)
	{
		return Run.Query(FString::Printf(TEXT("SELECT name FROM %s.sqlite_schema WHERE type='table' ORDER BY name"), Schema),
			[&](sqlite3_stmt* Row)
			{
				const FString Name = Field(Row, 0);
				if (Name.StartsWith(TEXT("sqlite_")) && Name != TEXT("sqlite_sequence")) return true;
				if (!Format::ValidName(Name)) return Run.Fail(TEXT("Expected a lower snake case table name instead of ") + Name);
				Out.Add(Name);
				return true;
			});
	}

	bool Columns(FRun& Run, const TCHAR* Schema, const FString& Table, TArray<FString>& Out, TArray<FString>* Keys = nullptr)
	{
		const FString Sql = FString::Printf(TEXT("PRAGMA %s.table_xinfo(%s)"), Schema, *Quote(Table));
		return Run.Query(Sql, [&](sqlite3_stmt* Row)
		{
			if (sqlite3_column_int(Row, 6) != 0) return true; // Generated columns recompute on insert.
			const FString Name = Field(Row, 1);
			if (!Format::ValidName(Name)) return Run.Fail(TEXT("Expected a lower snake case column name instead of ") + Table + TEXT(".") + Name);
			Out.Add(Name);
			if (Keys && sqlite3_column_int(Row, 5) > 0) Keys->Add(Name);
			return true;
		});
	}

	bool ProjectTable(const FString& Name)
	{
		return Format::ValidName(Name) && !Name.StartsWith(TEXT("esql_")) && !Name.StartsWith(TEXT("sqlite_"));
	}

	bool ValidRules(const FESQLRelease& Release)
	{
		if (Release.Version == 1 && !Release.CopyRules.IsEmpty()) return false;
		const auto Expression = [](const FString& Text)
		{
			return !Text.TrimStartAndEnd().IsEmpty() && Text.Len() == FCString::Strlen(*Text) &&
				!Text.Contains(TEXT(";")) && !Text.Contains(TEXT("--")) && !Text.Contains(TEXT("/*"));
		};
		TSet<FString> Sources, Destinations;
		for (const auto& Rule : Release.CopyRules)
		{
			const FString& Source = Rule.SourceTable.IsEmpty() ? Rule.Table : Rule.SourceTable;
			if (!ProjectTable(Source) || !ProjectTable(Rule.Table) || Sources.Contains(Source) ||
				Destinations.Contains(Rule.Table) || (!Rule.KeepWhere.IsEmpty() && !Expression(Rule.KeepWhere))) return false;
			for (const auto& Alias : Rule.Aliases)
				if (!Format::ValidName(Alias.Key) || !Format::ValidName(Alias.Value) || Rule.Fills.Contains(Alias.Key)) return false;
			for (const auto& Fill : Rule.Fills)
				if (!Format::ValidName(Fill.Key) || !Expression(Fill.Value)) return false;
			Sources.Add(Source);
			Destinations.Add(Rule.Table);
		}
		return true;
	}

	// A same-release resume must not renumber a surviving row after a deletion.
	// The trusted and saved schemas have already been matched by CheckSaveSchema.
	static bool CopyHiddenRowId(FRun& Run, const FString& Table, int32 NumKeys,
		TArray<FString>& Targets, TArray<FString>& Values)
	{
		if (NumKeys == 1)
		{
			// An INTEGER PRIMARY KEY alias has no separate primary index. The
			// named column already copies it. INTEGER PRIMARY KEY DESC does have one.
			bool bPrimaryIndex = false;
			if (!Run.Query(TEXT("PRAGMA main.index_list(") + Quote(Table) + TEXT(")"), [&](sqlite3_stmt* Row)
			{
				if (Field(Row, 3) == TEXT("pk")) bPrimaryIndex = true;
				return true;
			})) return false;
			if (!bPrimaryIndex) return true;
		}
		// Even generated columns can shadow a rowid spelling. If all three
		// spellings are shadowed, SQL cannot refer to the hidden key.
		TArray<FString> Aliases = {TEXT("_rowid_"), TEXT("rowid"), TEXT("oid")};
		if (!Run.Query(TEXT("PRAGMA main.table_xinfo(") + Quote(Table) + TEXT(")"), [&](sqlite3_stmt* Row)
		{
			Aliases.Remove(Field(Row, 1));
			return true;
		})) return false;
		if (!Aliases.IsEmpty())
		{
			Targets.Add(Quote(Aliases[0]));
			Values.Add(TEXT("old_row.") + Quote(Aliases[0]));
		}
		return true;
	}

	bool CopyTables(FRun& Run, const FESQLRelease& Release, FESQLUpgradeReport& Out, bool bAdvance, bool bKeepRowIds)
	{
		TArray<FString> Old, Current;
		if (!Tables(Run, TEXT("old"), Old) || !Tables(Run, TEXT("main"), Current)) return false;
		FString Manual;
		if (bAdvance && Release.Migration.StartsWith(TEXT("-- copies:"), ESearchCase::CaseSensitive))
		{
			int32 End = Release.Migration.Len();
			Release.Migration.FindChar('\n', End);
			Manual = Release.Migration.Left(End).RightChop(10).TrimStartAndEnd();
			if (!Old.Contains(Manual) || !Current.Contains(Manual) || !ProjectTable(Manual))
				return Run.Fail(StepName(Release) + TEXT(" has an invalid -- copies: table."));
		}

		TMap<FString, const FESQLCopyRule*> Rules;
		FString Logs;
		if (bAdvance)
		{
			for (const auto& Rule : Release.CopyRules)
			{
				const FString& Source = Rule.SourceTable.IsEmpty() ? Rule.Table : Rule.SourceTable;
				if (!Old.Contains(Source) || !Current.Contains(Rule.Table) || Manual == Rule.Table || Manual == Source)
					return Run.Fail(TEXT("Invalid copy rule for ") + Rule.Table);
				Rules.Add(Source, &Rule);
				if (Source != Rule.Table) Logs += TEXT(" WHEN ") + Literal(Source) + TEXT(" THEN ") + Literal(Rule.Table);
			}
		}
		const bool bSequence = Old.Remove(TEXT("sqlite_sequence")) && Current.Contains(TEXT("sqlite_sequence"));
		TMap<FString, int64> Expected;
		// Use direct pragmas so project objects named pragma_* cannot shadow them.
		TSet<FString> WithoutRowId;
		if (bKeepRowIds && !Run.Query(TEXT("PRAGMA main.table_list"), [&](sqlite3_stmt* Row)
		{
			if (sqlite3_column_int(Row, 4)) WithoutRowId.Add(Field(Row, 1));
			return true;
		})) return false;
		for (const FString& Source : Old)
		{
			const auto* Rule = Rules.FindRef(Source);
			const FString& Table = Rule ? Rule->Table : Source;
			if (!Current.Contains(Table) || Expected.Contains(Table))
				return Run.Fail(TEXT("Unmapped or ambiguous source table ") + Source);
			if (bSequence && !Run.Exec(TEXT("INSERT INTO main.sqlite_sequence(name,seq) SELECT ") +
				Literal(Table) + TEXT(",seq FROM old.sqlite_sequence WHERE name=") + Literal(Source), TEXT("sqlite_sequence"))) return false;

			TArray<FString> Before, After, Keys, Targets, Values;
			if (!Columns(Run, TEXT("old"), Source, Before, &Keys) || !Columns(Run, TEXT("main"), Table, After)) return false;
			if (Rule)
			{
				for (const auto& Alias : Rule->Aliases)
					if (!After.Contains(Alias.Key) || !Before.Contains(Alias.Value) || Before.Contains(Alias.Key))
						return Run.Fail(TEXT("Invalid column alias ") + Table + TEXT(".") + Alias.Key);
				for (const auto& Fill : Rule->Fills)
					if (!After.Contains(Fill.Key) || Before.Contains(Fill.Key))
						return Run.Fail(TEXT("Invalid new column ") + Table + TEXT(".") + Fill.Key);
			}
			TSet<FString> Used;
			for (const FString& Column : After)
			{
				const FString* Alias = Rule ? Rule->Aliases.Find(Column) : nullptr;
				const FString& Original = Alias ? *Alias : Column;
				const FString* Fill = Rule ? Rule->Fills.Find(Column) : nullptr;
				if (Fill) Values.Add(TEXT("(") + *Fill + TEXT(")"));
				else if (Before.Contains(Original))
				{
					if (Used.Contains(Original)) return Run.Fail(TEXT("Duplicate column source ") + Original);
					Used.Add(Original);
					FString Value = TEXT("old_row.") + Quote(Original);
					// Reader positions and event counters belong to their event table under any name. Without this every
					// handled event is new again and every total starts over.
					if (!Logs.IsEmpty() && ((Source == TEXT("esql_cursor") && Original == TEXT("log")) ||
						(Source == TEXT("sql_event_counters") && Original == TEXT("stream"))))
						Value = TEXT("CASE ") + Value + Logs + TEXT(" ELSE ") + Value + TEXT(" END");
					Values.Add(MoveTemp(Value));
				}
				else continue;
				Targets.Add(Quote(Column));
			}
			if (bKeepRowIds && !WithoutRowId.Contains(Table) &&
				!CopyHiddenRowId(Run, Table, Keys.Num(), Targets, Values)) return false;
			for (const FString& Name : Before)
				if (!Used.Contains(Name)) Out.RemovedColumns.Add(Source + TEXT(".") + Name);

			const FString From = TEXT(" FROM old.") + Quote(Source) + TEXT(" AS old_row");
			const int64 Count = Run.Number(TEXT("SELECT count(*)") + From);
			if (Count < 0) return false;
			FString Where;
			int64 Kept = Count;
			if (Rule)
			{
				FESQLCopyReport& Info = Out.Copies.AddDefaulted_GetRef();
				Info.Version = Release.Version;
				Info.SourceTable = Source;
				Info.Table = Table;
				if (!Rule->KeepWhere.IsEmpty())
				{
					const FString Condition = TEXT("(") + Rule->KeepWhere + TEXT(")");
					Where = TEXT(" WHERE ") + Condition;
					Kept = Run.Number(TEXT("SELECT count(*)") + From + Where);
					if (Kept < 0 || Kept > Count) return Run.Fail(TEXT("Invalid keep predicate for ") + Source);
					if (Kept < Count && !Keys.IsEmpty())
					{
						for (auto& Key : Keys) Key = TEXT("quote(old_row.") + Quote(Key) + TEXT(")");
						if (!Run.Query(TEXT("SELECT ") + FString::Join(Keys, TEXT(",")) + From +
							TEXT(" WHERE ") + Condition + TEXT(" IS NOT TRUE LIMIT 8"), [&](sqlite3_stmt* Row)
						{
							TArray<FString> Parts;
							for (int32 I = 0; I < Keys.Num(); ++I) Parts.Add(Field(Row, I).Left(128));
							Info.ExcludedKeys.Add(FString::Join(Parts, TEXT(",")));
							return true;
						})) return false;
					}
				}
				Info.Copied = Kept;
				Info.Excluded = Count - Kept;
			}
			Expected.Add(Table, Kept);
			if (Table == Manual) continue;
			if (Targets.IsEmpty()) return Run.Fail(TEXT("No shared columns in ") + Table);
			const FString Sql = TEXT("INSERT OR ABORT INTO main.") + Quote(Table) + TEXT("(") +
				FString::Join(Targets, TEXT(",")) + TEXT(") SELECT ") + FString::Join(Values, TEXT(",")) + From + Where;
			const FString Label = TEXT("Could not copy table ") + Table;
			if (Rule ? !Run.Script(Sql, FRun::EScript::Migration, Label) : !Run.Exec(Sql, Label)) return false;
		}
		if (bAdvance && !Run.Script(Release.Migration, FRun::EScript::Migration, StepName(Release))) return false;
		for (const auto& Count : Expected)
			if (Run.Number(TEXT("SELECT count(*) FROM main.") + Quote(Count.Key)) != Count.Value)
				return Run.Fail(TEXT("Unexpected row count for ") + Count.Key);
		return true;
	}

	bool ValidateHistory(FRun& Run, const FESQLWorldPlan& Plan, int32 Version)
	{
		int32 Seen = 0;
		if (!Run.Query(TEXT("SELECT version,name,checksum FROM main.esql_migration ORDER BY version"), [&](sqlite3_stmt* Row)
		{
			if (Seen >= Version || sqlite3_column_int64(Row, 0) != Seen + 1) return Run.Fail(TEXT("Invalid migration history."));
			const FESQLRelease& Release = Plan.Releases[Seen++];
			if (!Field(Row, 1).Equals(StepName(Release)) || !Field(Row, 2).Equals(FESQLWorld::Checksum(Release)))
				return Run.Fail(TEXT("Release checksum or name mismatch in ") + StepName(Release));
			return true;
		})) return false;
		return Seen == Version || Run.Fail(TEXT("Missing release checksum."));
	}

	// A dropped table, or a view under its name, would come out of the upgrade empty without a word. The checksum has
	// already identified the release, so its schema says which tables this file must have.
	bool ValidateTables(FRun& Run, const FESQLRelease& Release)
	{
		FPrivateWorld Reference;
		Run.Status = Reference.Connection.Open(FESQLProfile{});
		if (!Run.Status.IsSuccess()) return false;
		FRun Own(Reference.Connection.Get());
		TArray<FString> Wanted, Found;
		if (!Own.Script(Release.Schema, FRun::EScript::Schema, StepName(Release)) || !Tables(Own, TEXT("main"), Wanted))
			return Run.Fail(Own.Status.Message, Own.Status.SQLiteCode);
		if (!Tables(Run, TEXT("main"), Found)) return false;
		for (const FString& Name : Wanted)
			if (!Found.Contains(Name)) return Run.Fail(TEXT("The save lacks a table of its own release: ") + Name);
		for (const FString& Name : Found)
			if (ProjectTable(Name) && !Wanted.Contains(Name)) return Run.Fail(TEXT("The save has a table that its own release does not know: ") + Name);
		return true;
	}

	bool PackKey(const FString& Value, FString& Pack)
	{
		FString Id;
		return Value.Split(TEXT(":"), &Pack, &Id) && Format::ValidName(Pack) && Format::ValidName(Id);
	}

	// Fold an ID chain once per release, using the exact TEXT identity stored by SQLite.
	bool AddRenames(TConstArrayView<FESQLRename> Entries, FRenames& Maps, const FString& Pack)
	{
		auto ValidId = [&Pack](const FString& Id)
		{
			FString Owner;
			return Pack.IsEmpty() ? Format::ValidName(Id) : PackKey(Id, Owner) && Owner.Equals(Pack);
		};
		for (const FESQLRename& Rename : Entries)
		{
			FAnswers& Answers = Maps.FindOrAdd(Rename.CatalogTable);
			if (!Format::ValidName(Rename.CatalogTable) || !ValidId(Rename.OldId) ||
				(!Rename.NewId.IsEmpty() && !ValidId(Rename.NewId)) || Answers.Contains(Rename.OldId)) return false;
			Answers.Add(Rename.OldId, Rename.NewId);
		}
		for (auto& Map : Maps)
		{
			for (auto& Pair : Map.Value)
			{
				int32 Left = Map.Value.Num();
				while (const FString* Next = Map.Value.Find(Pair.Value))
				{
					if (--Left < 0) return false;
					Pair.Value = *Next;
				}
			}
			Map.Value.KeySort([](const FString& A, const FString& B){ return A < B; });
		}
		return true;
	}

	// Keep the last played version even when the player elects to continue without its definitions.
	bool ReconcilePacks(FRun& Run, const FESQLWorldPlan& Plan, FRenames& Maps, FESQLUpgradeReport& Out)
	{
		TSet<FString> Active;
		if (!Plan.CatalogPath.IsEmpty() && Run.Number(
			TEXT("SELECT count(*) FROM catalog.sqlite_schema WHERE type='table' AND name='esql_catalog_pack'")) == 1)
		{
			if (!Run.Query(TEXT("SELECT p.id,p.version,p.digest,h.version,h.digest FROM catalog.esql_catalog_pack p ")
				TEXT("LEFT JOIN main.esql_pack h USING(id) ORDER BY p.ordinal"), [&](sqlite3_stmt* Row)
			{
				const FString Id = Field(Row, 0);
				const int64 Version = sqlite3_column_int64(Row, 1);
				const int64 Old = sqlite3_column_int64(Row, 3);
				if (!Format::ValidName(Id) || Active.Contains(Id) || Version < 1 || Version > MAX_int32 ||
					Field(Row, 2).Len() != 32) return Run.Fail(TEXT("Invalid catalog pack history."));
				if (Version < Old || (Version == Old && !Field(Row, 2).Equals(Field(Row, 4))))
					return Run.Fail(TEXT("Refused a downgraded or modified pack: ") + Id);
				Active.Add(Id);
				TArray<FESQLRename> Entries;
				if (!Run.Query(TEXT("SELECT table_name,old_id,new_id FROM catalog.esql_catalog_rename WHERE pack=") +
					Literal(Id) + TEXT(" ORDER BY table_name,old_id"), [&](sqlite3_stmt* Entry)
				{
					Entries.Add(FESQLRename{Field(Entry, 0), Field(Entry, 1), Field(Entry, 2)});
					return true;
				})) return false;
				return Entries.IsEmpty() || AddRenames(Entries, Maps, Id) || Run.Fail(TEXT("Invalid pack renames for ") + Id);
			})) return false;
			if (!Run.Exec(TEXT("INSERT INTO main.esql_pack(id,version,digest) ")
				TEXT("SELECT id,version,digest FROM catalog.esql_catalog_pack WHERE true ")
				TEXT("ON CONFLICT(id) DO UPDATE SET version=excluded.version,digest=excluded.digest ")
				TEXT("WHERE esql_pack.version<>excluded.version"), TEXT("Record active catalog packs"))) return false;
		}
		if (!Run.Query(TEXT("SELECT id FROM main.esql_pack ORDER BY id"), [&](sqlite3_stmt* Row)
		{
			const FString Id = Field(Row, 0);
			if (!Format::ValidName(Id)) return Run.Fail(TEXT("Invalid saved pack history."));
			if (!Active.Contains(Id)) Out.MissingPacks.Add(Id);
			return true;
		})) return false;
		for (const FString& Id : Out.MissingPacks)
		{
			if (Plan.AllowMissingPacks.Contains(Id)) continue;
			Run.Status = FESQLResult::Error(EESQLStatus::PackMissing,
				TEXT("Install or acknowledge missing packs: ") + FString::Join(Out.MissingPacks, TEXT(", ")));
			return false;
		}
		return true;
	}

	static FString ReferenceScope(const FESQLReference& Ref, const FString& Alias)
	{
		if (Ref.WhenColumn.IsEmpty()) return {};
		TArray<FString> Values;
		for (const auto& Value : Ref.WhenValues) Values.Add(Literal(Value));
		return Alias + Quote(Ref.WhenColumn) + TEXT(" COLLATE BINARY IN (") + FString::Join(Values, TEXT(",")) + TEXT(") AND ");
	}

	// Share extraction between repair and validation. An incorrectly framed field must fail validation.
	static FString ReferenceId(const FESQLReference& Ref, const FString& Column)
	{
		if (Ref.Prefix.IsEmpty() && Ref.SuffixSeparator.IsEmpty()) return Column;
		const FString Prefix = Literal(Ref.Prefix);
		const FString Tail = TEXT("substr(") + Column + TEXT(",length(") + Prefix + TEXT(")+1)");
		FString Test = TEXT("instr(") + Column + TEXT(",") + Prefix + TEXT(")=1 AND length(") + Tail + TEXT(")>0");
		FString Id = Tail;
		if (!Ref.SuffixSeparator.IsEmpty())
		{
			const FString At = TEXT("instr(") + Tail + TEXT(",") + Literal(Ref.SuffixSeparator) + TEXT(")");
			Test += TEXT(" AND ") + At + TEXT(">1");
			Id = TEXT("substr(") + Tail + TEXT(",1,") + At + TEXT("-1)");
		}
		return TEXT("(CASE WHEN ") + Test + TEXT(" THEN ") + Id + TEXT(" END)");
	}

	// Text keys ignore case in a map. SQLite keeps IDs apart that differ only in case.
	static const FString* Recorded(const FAnswers& Answers, const FString& Id)
	{
		const auto Found = Answers.FindIdByHash(GetTypeHash(Id), Id);
		return Found.IsValidId() && Answers.Get(Found).Key.Equals(Id, ESearchCase::CaseSensitive) ? &Answers.Get(Found).Value : nullptr;
	}

	static bool WholeColumn(const FESQLReference& Ref)
	{
		return Ref.WhenColumn.IsEmpty() && Ref.Prefix.IsEmpty() && Ref.SuffixSeparator.IsEmpty();
	}

	// Visit every table whose rows belong to Owner by a foreign key, with the join of such a row c to its owner b, its column
	// that holds Column of the owner and whether that column follows an update.
	bool VisitOwned(FRun& Run, const FString& Owner, const FString& Column,
		TFunctionRef<bool(const FString& Table, const FString& Join, const FString& Held, bool bFollows)> Visit)
	{
		// An omitted parent column means the owner's primary key.
		return Run.Query(TEXT("SELECT t.name,group_concat('c.\"'||f.\"from\"||'\"=b.\"'||coalesce(f.\"to\",k.name)||'\"',' AND '),")
			TEXT("coalesce(max(CASE WHEN coalesce(f.\"to\",k.name)=") + Literal(Column) + TEXT(" COLLATE NOCASE THEN f.\"from\" END),''),max(f.on_update='CASCADE') ")
			TEXT("FROM main.sqlite_schema AS t,pragma_foreign_key_list(t.name,'main') AS f LEFT JOIN pragma_table_info(") + Literal(Owner) +
			TEXT(",'main') AS k ON k.pk=f.seq+1 WHERE t.type='table' AND f.\"table\"=") + Literal(Owner) + TEXT(" COLLATE NOCASE GROUP BY t.name,f.id"),
			[&](sqlite3_stmt* Row) { return Visit(Field(Row, 0), Field(Row, 1), Field(Row, 2), sqlite3_column_int(Row, 3) != 0); });
	}

	// ON UPDATE CASCADE lets owned rows follow a rename without being declared. They have to follow a merge as well, so
	// their column counts as a reference. What happens to a removed ID stays the decision of the owner.
	bool AddFollowers(FRun& Run, const FRenames& Maps, TArray<FESQLReference>& References)
	{
		for (int32 Index = 0; Index < References.Num(); ++Index)
		{
			const FESQLReference Owner = References[Index];
			if (!Maps.Contains(Owner.CatalogTable) || !WholeColumn(Owner)) continue;
			if (!VisitOwned(Run, Owner.Table, Owner.Column, [&](const FString& Table, const FString&, const FString& Held, bool bFollows)
			{
				if (bFollows && !Held.IsEmpty() && !References.ContainsByPredicate([&](const FESQLReference& Known)
					{ return Known.Table == Table && Known.Column == Held; }))
					References.Add(FESQLReference{Table, Held, Owner.CatalogTable, Owner.CatalogColumn, EESQLRemoved::Keep, {}});
				return true;
			})) return false;
		}
		return true;
	}

	// Merged receives the old IDs of rows that another row has absorbed. They stay until every reference has moved.
	bool Repair(FRun& Run, const FESQLReference& Ref, const FAnswers& Answers, TArray<FString>& Merged, FESQLUpgradeReport& Out)
	{
		const FString Table = TEXT("main.") + Quote(Ref.Table);
		const FString RefName = Ref.Table + TEXT(".") + Ref.Column;
		const FString Column = Quote(Ref.Column);
		TArray<FString> Names, Keys;
		if (!Columns(Run, TEXT("main"), Ref.Table, Names, &Keys) || !Names.Contains(Ref.Column) ||
			(!Ref.WhenColumn.IsEmpty() && !Names.Contains(Ref.WhenColumn)))
			return Run.Fail(TEXT("Missing reference ") + RefName);
		for (const FString& Max : Ref.MaxOnCollision)
			if (!Names.Contains(Max) || Keys.Contains(Max) || !Keys.Contains(Ref.Column))
				return Run.Fail(TEXT("Invalid collision rule for ") + RefName);
		const bool bKey = Keys.Contains(Ref.Column) && WholeColumn(Ref);

		// Every open repeats the repair. Scan the table once for the recorded IDs it holds, not once per recorded ID.
		TSet<FString> Present;
		if (!Run.Query(TEXT("SELECT DISTINCT ") + ReferenceId(Ref, Column) + TEXT(" COLLATE BINARY FROM ") + Table + TEXT(" WHERE ") +
			ReferenceScope(Ref, {}) + Column + TEXT(" IS NOT NULL"), [&](sqlite3_stmt* Row)
		{
			const FString Id = Field(Row, 0);
			if (Recorded(Answers, Id)) Present.Add(Id);
			return true;
		})) return false;

		for (const auto& Pair : Answers)
		{
			if (!Present.Contains(Pair.Key)) continue;
			const FString Where = ReferenceScope(Ref, {}) + ReferenceId(Ref, Column) + TEXT(" COLLATE BINARY=") + Literal(Pair.Key);
			const int64 Count = Run.Number(TEXT("SELECT count(*) FROM ") + Table + TEXT(" WHERE ") + Where);
			if (Count < 0) return false;
			if (!Count) continue;
			Out.AppliedRenames.Add(FESQLRename{Ref.CatalogTable, Pair.Key, Pair.Value});
			if (Pair.Value.IsEmpty())
			{
				if (Ref.WhenRemoved == EESQLRemoved::Keep) continue;
				if (Ref.WhenRemoved == EESQLRemoved::Fail)
				{
					Out.Unresolved.Add(RefName + TEXT("=") + Pair.Key);
					return Run.Fail(TEXT("Missing removal rule for ") + Out.Unresolved.Last());
				}
				const bool bDrop = Ref.WhenRemoved == EESQLRemoved::Drop;
				const FString Action = bDrop ? TEXT("DELETE FROM ") + Table : TEXT("UPDATE OR ABORT ") + Table + TEXT(" SET ") + Column + TEXT("=NULL");
				if (!Run.Exec(Action + TEXT(" WHERE ") + Where, RefName + TEXT(" removal"))) return false;
				(bDrop ? Out.Dropped : Out.Cleared) += Count;
				continue;
			}

			FString Free;
			if (bKey)
			{
				TArray<FString> Join, Assign, Differ;
				for (const auto& Name : Names)
				{
					const FString Q = Quote(Name);
					if (Keys.Contains(Name))
					{
						if (Name != Ref.Column) Join.Add(TEXT("a.") + Q + TEXT("=b.") + Q);
					}
					else if (Ref.MaxOnCollision.Contains(Name))
						Assign.Add(Q + TEXT("=coalesce(max(a.") + Q + TEXT(",b.") + Q + TEXT("),a.") + Q + TEXT(",b.") + Q + TEXT(")"));
					else Differ.Add(TEXT("a.") + Q + TEXT(" COLLATE BINARY IS NOT b.") + Q);
				}
				Join.Add(TEXT("a.") + Column + TEXT("=") + Literal(Pair.Value));
				Join.Add(TEXT("b.") + Where);
				const FString Match = FString::Join(Join, TEXT(" AND "));
				const FString Pairs = TEXT("SELECT count(*) FROM ") + Table + TEXT(" AS a,") + Table + TEXT(" AS b WHERE ") + Match;
				const int64 Collisions = Run.Number(Pairs);
				if (Collisions < 0) return false;
				if (Collisions)
				{
					// Rows that agree everywhere else are the same row twice. Anything else needs a rule.
					if (!Differ.IsEmpty() && Run.Number(Pairs + TEXT(" AND (") + FString::Join(Differ, TEXT(" OR ")) + TEXT(")")) != 0)
						return Run.Fail(TEXT("Unresolved collision in ") + RefName);
					if (!Assign.IsEmpty() && !Run.Exec(TEXT("UPDATE OR ABORT ") + Table + TEXT(" AS a SET ") + FString::Join(Assign, TEXT(",")) +
						TEXT(" FROM ") + Table + TEXT(" AS b WHERE ") + Match, RefName + TEXT(" merge"))) return false;
					Merged.Add(Literal(Pair.Key));
					Free = TEXT(" AND NOT EXISTS(SELECT 1 FROM ") + Table + TEXT(" AS a WHERE ") + Match + TEXT(")");
				}
			}
			FString Value = Literal(Ref.Prefix + Pair.Value);
			if (!Ref.SuffixSeparator.IsEmpty())
				Value += TEXT("||substr(") + Column + TEXT(",length(") + Literal(Ref.Prefix + Pair.Key) + TEXT(")+1)");
			if (!Run.Exec(TEXT("UPDATE OR ABORT ") + Table + TEXT(" AS b SET ") + Column + TEXT("=") + Value +
				TEXT(" WHERE ") + Where + Free, RefName + TEXT(" key collision for ") + Pair.Key)) return false;
			Out.Renamed += sqlite3_changes(Run.Db);
		}
		return true;
	}

	// Every reference has moved, so a row that still holds a merged ID is the absorbed duplicate. Whatever else belongs to
	// it was never declared, and a foreign key action would delete or unlink those rows without a word.
	bool RemoveMerged(FRun& Run, const TArray<FESQLReference>& References, const TArray<TArray<FString>>& Merged, FESQLUpgradeReport& Out)
	{
		const auto Absorbed = [&](int32 Index, const TCHAR* Alias)
		{
			return Alias + Quote(References[Index].Column) + TEXT(" COLLATE BINARY IN (") + FString::Join(Merged[Index], TEXT(",")) + TEXT(")");
		};
		for (int32 Index = 0; Index < References.Num(); ++Index)
		{
			if (Merged[Index].IsEmpty()) continue;
			const FString& Owner = References[Index].Table;
			if (!VisitOwned(Run, Owner, References[Index].Column, [&](const FString& Table, const FString& Join, const FString&, bool)
			{
				FString Sql = TEXT("SELECT count(*) FROM main.") + Quote(Table) + TEXT(" AS c WHERE EXISTS(SELECT 1 FROM main.") + Quote(Owner) +
					TEXT(" AS b WHERE ") + Join + TEXT(" AND ") + Absorbed(Index, TEXT("b.")) + TEXT(")");
				for (int32 Other = 0; Other < References.Num(); ++Other)
					if (References[Other].Table == Table && !Merged[Other].IsEmpty())
						Sql += TEXT(" AND (") + Absorbed(Other, TEXT("c.")) + TEXT(") IS NOT TRUE");
				const int64 Count = Run.Number(Sql);
				return Count == 0 || Run.Fail(FString::Printf(TEXT("%lld rows of %s belong to merged rows of %s. Declare their reference too."),
					Count, *Table, *Owner));
			})) return false;
			Out.Merged += Run.Number(TEXT("SELECT count(*) FROM main.") + Quote(Owner) + TEXT(" AS b WHERE ") + Absorbed(Index, TEXT("b.")));
		}
		for (int32 Index = 0; Index < References.Num(); ++Index)
			if (!Merged[Index].IsEmpty() && !Run.Exec(TEXT("DELETE FROM main.") + Quote(References[Index].Table) + TEXT(" AS b WHERE ") +
				Absorbed(Index, TEXT("b.")), References[Index].Table + TEXT(".") + References[Index].Column + TEXT(" collision"))) return false;
		return Run.Status.IsSuccess();
	}

	bool CheckReferences(FRun& Run, const FESQLRelease& Release, const FRenames& Maps, FESQLUpgradeReport& Out)
	{
		for (const auto& Ref : Release.References)
		{
			const FString Key = Quote(Ref.CatalogColumn);
			const FString Table = TEXT("catalog.") + Quote(Ref.CatalogTable);
			const FAnswers* Answers = Maps.Find(Ref.CatalogTable);
			if (Answers)
			{
				for (const auto& Pair : *Answers)
				{
					if (Run.Number(TEXT("SELECT count(*) FROM ") + Table + TEXT(" WHERE ") + Key + TEXT("=") + Literal(Pair.Key)) != 0)
						return Run.Fail(TEXT("A retired catalog ID has been reused: ") + Pair.Key);
				}
			}
			const FString C = TEXT("w.") + Quote(Ref.Column);
			const FString Id = ReferenceId(Ref, C);
			const FString Sql = TEXT("SELECT DISTINCT ") + Id + TEXT(" FROM main.") + Quote(Ref.Table) + TEXT(" AS w WHERE ") +
				ReferenceScope(Ref, TEXT("w.")) + C + TEXT(" IS NOT NULL AND NOT EXISTS(SELECT 1 FROM ") + Table + TEXT(" AS c WHERE c.") +
				Key + TEXT(" COLLATE BINARY=") + Id + TEXT(") ORDER BY 1");
			if (!Run.Query(Sql, [&](sqlite3_stmt* Row)
			{
				const FString Value = Field(Row, 0);
				FString Pack;
				if (PackKey(Value, Pack) && Out.MissingPacks.Contains(Pack))
				{
					Out.WaitingReferences.Add(Ref.Table + TEXT(".") + Ref.Column + TEXT("=") + Value);
					return true;
				}
				const FString* Answer = Answers ? Recorded(*Answers, Value) : nullptr;
				if (!Answer || !Answer->IsEmpty() || Ref.WhenRemoved != EESQLRemoved::Keep)
					Out.Unresolved.Add(Ref.Table + TEXT(".") + Ref.Column + TEXT("=") + Value);
				return true;
			})) return false;
		}
		return Out.Unresolved.IsEmpty() || Run.Fail(TEXT("Unresolved catalog reference ") + Out.Unresolved[0]);
	}

	bool Seed(FRun& Run, const FESQLWorldPlan& Plan, const FESQLRelease& Release, bool bSeedWorld)
	{
		if (bSeedWorld && !Run.Script(Release.WorldSeed, FRun::EScript::Seed, TEXT("seeds/world.sql"))) return false;
		for (const auto& Player : Plan.Players)
		{
			if (Player.IsEmpty() || Player.Len() > 256 || Player.Len() != FCString::Strlen(*Player))
				return Run.Fail(TEXT("Invalid player ID."));
			if (Run.Number(TEXT("SELECT count(*) FROM esql_player WHERE id=") + Literal(Player)) != 0) continue;
			if (Release.PlayerSeed.IsEmpty() || !Run.Script(Release.PlayerSeed, FRun::EScript::Seed, TEXT("seeds/player.sql"), &Player))
				return Run.Fail(TEXT("seeds/player.sql"));
			if (!Run.Exec(TEXT("INSERT INTO esql_player(id) VALUES(") + Literal(Player) + TEXT(")"), TEXT("Record player seed"))) return false;
		}
		return Run.Status.IsSuccess();
	}

	bool Stage(FRun& Run, const FESQLWorldPlan& Plan, const FESQLRelease& Release, FRenames& Maps,
		sqlite3* Prior, FESQLUpgradeReport& Out, const FString& CatalogHash, bool bRestore, const FBeforeSeed& BeforeSeed,
		bool bPortable, bool bSeedWorld = true)
	{
		const bool bFinal = Release.Version == Plan.Releases.Num();
		const bool bAdvance = Prior && Out.Version != Release.Version;
		if (Prior)
		{
			if (!Run.Exec(TEXT("ATTACH ':memory:' AS old"), TEXT("Attach prior release"))) return false;
			sqlite3_backup* Copy = sqlite3_backup_init(Run.Db, "old", Prior, "main");
			if (!Copy) return Run.Fail(TEXT("Open prior release for migration."));
			const int Step = sqlite3_backup_step(Copy, -1);
			const int Finish = sqlite3_backup_finish(Copy);
			if (Step != SQLITE_DONE || Finish != SQLITE_OK) return Run.Fail(TEXT("Copy prior release for migration."));
		}
		const FString Label = StepName(Release);
		if (!Run.Exec(TEXT("PRAGMA foreign_keys=OFF; BEGIN"), Label) ||
			!Run.Exec(FString::Printf(TEXT("PRAGMA application_id=%d; PRAGMA user_version=%d"), Application, Release.Version), Label) ||
			!Run.Exec(Metadata, Label) || !Run.Exec(FESQLLedger::Schema(), Label) ||
			!Run.Script(Release.Schema, FRun::EScript::Schema, Label)) return false;
		// The next open reads every name back. Refuse one it cannot accept now, before a player owns such a world.
		TArray<FString> Names;
		if (!Tables(Run, TEXT("main"), Names)) return false;
		for (const FString& Name : Names)
		{
			TArray<FString> Fields;
			if (!Columns(Run, TEXT("main"), Name, Fields)) return false;
		}

		if (Prior)
		{
			if (sqlite3_db_config(Run.Db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr) != SQLITE_OK)
				return Run.Fail(TEXT("Cannot suspend triggers."));
			// A native Prepare of the same release on Win64 has always renumbered them.
			if (!CopyTables(Run, Release, Out, bAdvance, !bAdvance && (ESQL_WITH_PLATFORM_SAVES || !bSeedWorld))) return false;
			if (sqlite3_db_config(Run.Db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 1, nullptr) != SQLITE_OK)
				return Run.Fail(TEXT("Cannot resume triggers."));
		}
		else
		{
			const FString Id = FGuid::NewGuid().ToString();
			if (!Run.Exec(TEXT("INSERT INTO esql_meta VALUES(1,") + Literal(Plan.ProfileId) + TEXT(",") + Literal(Id) +
				TEXT(",0,0,'',1)"), Label)) return false;
		}

		for (int32 I = Out.Version; I < Release.Version; ++I)
		{
			const FESQLRelease& Entry = Plan.Releases[I];
			if (!Run.Exec(TEXT("INSERT INTO esql_migration VALUES(") + FString::FromInt(Entry.Version) + TEXT(",") +
				Literal(StepName(Entry)) + TEXT(",") + Literal(FESQLWorld::Checksum(Entry)) + TEXT(")"), Label)) return false;
		}
		if ((bPortable ? !Prior : bFinal) && BeforeSeed)
		{
			// Avoid cascades into unrelated owners. Validate all keys on the complete image below.
			if (sqlite3_db_config(Run.Db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr) != SQLITE_OK)
				return Run.Fail(TEXT("Cannot suspend triggers for profile import."));
			Run.Status = BeforeSeed(Run.Db);
			if (!Run.Status.IsSuccess()) return false;
			if (sqlite3_db_config(Run.Db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 1, nullptr) != SQLITE_OK)
				return Run.Fail(TEXT("Cannot resume triggers after profile import."));
		}
		// A definition can be part of a key between two world tables. Their references move one after the other, so keys are
		// checked on the finished image.
		if (!Run.Exec(TEXT("COMMIT; PRAGMA foreign_keys=ON; BEGIN; PRAGMA defer_foreign_keys=ON"), Label)) return false;
		const int64 Initial = sqlite3_total_changes64(Run.Db);
		if (bFinal && !ReconcilePacks(Run, Plan, Maps, Out)) return false;
		TArray<FESQLReference> References = Release.References;
		TArray<TArray<FString>> Merged;
		if (!AddFollowers(Run, Maps, References)) return false;
		for (const auto& Ref : References)
		{
			const FAnswers* Answers = Maps.Find(Ref.CatalogTable);
			auto& Absorbed = Merged.AddDefaulted_GetRef();
			if (Answers && !Repair(Run, Ref, *Answers, Absorbed, Out)) return false;
		}
		if (!RemoveMerged(Run, References, Merged, Out)) return false;
		if (bFinal)
		{
			if (!Seed(Run, Plan, Release, bSeedWorld) || !CheckReferences(Run, Release, Maps, Out) ||
				!Run.Script(Release.CheckSql, FRun::EScript::Check, TEXT("Project world checks failed."))) return false;
			if (!Run.Exec(TEXT("UPDATE esql_meta SET catalog_hash=") + Literal(CatalogHash) + TEXT(" WHERE catalog_hash<>") +
				Literal(CatalogHash), Label)) return false;
			// No request can reach a receipt of an earlier epoch. Keeping them would add a full retry window per restore.
			if (bRestore && !Run.Exec(TEXT("UPDATE esql_meta SET epoch=epoch+1; DELETE FROM esql_request"), TEXT("Advance restore epoch"))) return false;
		}
		if (Prior && (bAdvance || (bFinal && BeforeSeed) || sqlite3_total_changes64(Run.Db) != Initial) &&
			!Run.Exec(TEXT("UPDATE esql_meta SET revision=revision+1"), Label)) return false;
		if (!Run.Verify() || !Run.Exec(TEXT("COMMIT"), Label)) return false;
		if (Prior && !Run.Exec(TEXT("DETACH old"), Label)) return false;
		const FString PriorId = Out.WorldId;
		Run.Status = FESQLWorld::ReadMeta(Run.Db, Out);
		if (!Run.Status.IsSuccess()) return false;
		if ((Prior && !PriorId.Equals(Out.WorldId)) || !Plan.ProfileId.Equals(Out.ProfileId) || Out.Version != Release.Version)
			return Run.Fail(TEXT("World identity changed during preparation."));
		return ValidateHistory(Run, Plan, Release.Version);
	}

}

static FESQLResult ValidateWorldReleases(const FESQLWorldPlan& Plan)
{
	using namespace ESQL;
	using namespace ESQL::World;
	TSet<FString> Names;
	FRenames Maps;
	for (int32 I = 0; I < Plan.Releases.Num(); ++I)
	{
		const FESQLRelease& Entry = Plan.Releases[I];
		const FString Name = StepName(Entry);
		if (!ValidRules(Entry) || Entry.Version != I + 1 || Entry.Schema.IsEmpty() || Names.Contains(Name) ||
			!Name.StartsWith(FString::Printf(TEXT("%04d_"), I + 1)) || !Name.EndsWith(TEXT(".sql")) ||
			!Format::ValidName(Name.Mid(5, Name.Len() - 9)) || !AddRenames(Entry.Renames, Maps) ||
			(!Entry.ExpectedChecksum.IsEmpty() && !Entry.ExpectedChecksum.Equals(FESQLWorld::Checksum(Entry))))
			return Failed(TEXT("Invalid, duplicate or changed release ") + Name);
		Names.Add(Name);
		for (const auto& Ref : Entry.References)
		{
			if (!Format::ValidName(Ref.Table) || !Format::ValidName(Ref.Column) || !Format::ValidName(Ref.CatalogTable)
				|| !Format::ValidName(Ref.CatalogColumn) || Ref.Table.StartsWith(TEXT("esql_"))
				|| Ref.WhenColumn.IsEmpty() != Ref.WhenValues.IsEmpty()
				|| (!Ref.WhenColumn.IsEmpty() && (!Format::ValidName(Ref.WhenColumn) || Ref.WhenColumn == Ref.Column))
				|| Ref.Prefix.Len() != FCString::Strlen(*Ref.Prefix) || Ref.SuffixSeparator.Len() != FCString::Strlen(*Ref.SuffixSeparator)
				|| Ref.WhenValues.ContainsByPredicate([](const FString& Value) { return Value.Len() != FCString::Strlen(*Value); })
				|| (!Ref.MaxOnCollision.IsEmpty() && (!Ref.WhenColumn.IsEmpty() || !Ref.Prefix.IsEmpty() || !Ref.SuffixSeparator.IsEmpty())))
				return Failed(TEXT("Invalid reference in ") + Name);
		}
	}
	return {};
}

FESQLResult ESQL::World::Build(const FESQLWorldPlan& Plan, const FString& SourcePath, FESQLUpgradeReport& Out,
	TUniquePtr<FPrivateWorld>& Previous, bool bRestore, const FBeforeSeed& BeforeSeed, int32 PortableVersion)
{
	using namespace ESQL;
	using namespace ESQL::World;
	Out = {};
	const int32 Latest = Plan.Releases.Num();
	if (!Format::ValidName(Plan.ProfileId) || Plan.OldestSupportedVersion < 1 || Plan.OldestSupportedVersion > Latest ||
		Plan.MaxImageMB < 1 || Plan.MaxImageMB > 1024 || (SourcePath.IsEmpty() && bRestore) ||
		(PortableVersion && (!SourcePath.IsEmpty() || !BeforeSeed || PortableVersion < Plan.OldestSupportedVersion || PortableVersion > Latest)) ||
		(!SourcePath.IsEmpty() && (FPaths::IsRelative(SourcePath) || SourcePath.Len() != FCString::Strlen(*SourcePath))))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid world release plan or path."));
	if (!FileLayer::IsSupported() || !FileLayer::Register()) return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQLite file layer unavailable."));

	const auto Validated = ValidateWorldReleases(Plan);
	if (!Validated.IsSuccess()) return Validated;
	FRenames Maps;
	FString CatalogHash;
	if (!Plan.CatalogPath.IsEmpty())
	{
		TArray<uint8> Bytes;
		if (IFileManager::Get().FileSize(*Plan.CatalogPath) > int64(Plan.MaxImageMB) * 1024 * 1024 ||
			!FFileHelper::LoadFileToArray(Bytes, *Plan.CatalogPath))
			return Failed(TEXT("Cannot fingerprint catalog."));
		CatalogHash = Fingerprint(Bytes.GetData(), Bytes.Num());
	}

	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.MaxImageMB = Plan.MaxImageMB;
	Previous.Reset();
	if (!SourcePath.IsEmpty())
	{
		Previous = MakeUnique<FPrivateWorld>();
		Profile.Path = SourcePath;
		Profile.Role = EESQLRole::Inspector;
		Profile.OpenMode = EESQLOpenMode::ReadOnly;
		FESQLResult Result = Previous->Connection.Open(Profile);
		if (!Result.IsSuccess()) return Result;
		FRun Run(Previous->Connection.Get());
		const int64 Version = Run.Number(TEXT("PRAGMA user_version"));
		if (Run.Number(TEXT("PRAGMA application_id")) != Application) return Failed(TEXT("Unmanaged database."));
		if (Version > Latest) return FESQLResult::Error(EESQLStatus::TooNew, TEXT("World needs a newer release."));
		if (Version < Plan.OldestSupportedVersion) return FESQLResult::Error(EESQLStatus::TooOld, TEXT("World precedes the oldest supported release."));
		Result = FESQLWorld::ReadMeta(Previous->Connection.Get(), Out);
		Out.SourceVersion = Out.Version;
		if (!Result.IsSuccess()) return Result;
		if (!Out.ProfileId.Equals(Plan.ProfileId)) return Failed(TEXT("World belongs to a different profile."));
		if (!ValidateHistory(Run, Plan, Out.Version) || !ValidateTables(Run, Plan.Releases[Out.Version - 1]) || !Run.Verify())
			return Run.Status;
	}

	const int32 First = Previous ? FMath::Min(Out.Version + 1, Latest) : (PortableVersion ? PortableVersion : Latest);
	Profile.Path.Reset();
	Profile.Role = EESQLRole::Authority;
	Profile.OpenMode = EESQLOpenMode::Create;
	for (const auto& Release : Plan.Releases)
	{
		if (!AddRenames(Release.Renames, Maps)) return Failed(TEXT("Invalid rename graph."));
		if (Release.Version < First) continue;
		auto Next = MakeUnique<FPrivateWorld>();
		if (Release.Version == Latest) Profile.CatalogPath = Plan.CatalogPath;
		FESQLResult Result = Next->Connection.Open(Profile);
		if (!Result.IsSuccess()) return Result;
		FRun Run(Next->Connection.Get());
		if (!Stage(Run, Plan, Release, Maps, Previous ? Previous->Connection.Get() : nullptr, Out, CatalogHash,
			bRestore, BeforeSeed, PortableVersion != 0))
			return Run.Status.IsSuccess() ? Failed(StepName(Release)) : Run.Status;
		Previous = MoveTemp(Next);
	}
	return {};
}

namespace ESQL::World
{
	// A release checksum in player-controlled data is not proof of its schema.
	// Compare against a trusted reconstruction before reading even esql_meta.
	static FESQLResult CheckSaveSchema(sqlite3* Source, const FESQLRelease& Release)
	{
		FPrivateWorld Reference;
		auto Result = Reference.Connection.Open(FESQLProfile{});
		if (!Result.IsSuccess()) return Result;
		FRun Own(Reference.Connection.Get());
		const FString Label = StepName(Release);
		if (!Own.Exec(Metadata, Label) || !Own.Exec(FESQLLedger::Schema(), Label) ||
			!Own.Script(Release.Schema, FRun::EScript::Schema, Label)) return Own.Status;

		// Ignore physical root page numbers. Match the line-ending policy of Checksum.
		const char* Sql = "SELECT type,name,tbl_name,replace(sql,char(13)||char(10),char(10)) "
			"FROM main.sqlite_schema ORDER BY type,name";
		sqlite3_stmt* Expected = nullptr;
		sqlite3_stmt* Found = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Expected); sqlite3_finalize(Found); };
		if (sqlite3_prepare_v2(Own.Db, Sql, -1, &Expected, nullptr) != SQLITE_OK ||
			sqlite3_prepare_v2(Source, Sql, -1, &Found, nullptr) != SQLITE_OK)
			return Failed(TEXT("Cannot inspect the schema of the stored world."));
		const auto Mismatch = [] { return FESQLResult::Error(EESQLStatus::SchemaMismatch,
			TEXT("The stored world's schema differs from its release.")); };
		for (;;)
		{
			const int Left = sqlite3_step(Expected);
			const int Right = sqlite3_step(Found);
			if (Left == SQLITE_DONE && Right == SQLITE_DONE) return {};
			if (Left != SQLITE_ROW || Right != SQLITE_ROW) return Mismatch();
			for (int32 I = 0; I < 4; ++I)
			{
				if (sqlite3_column_type(Expected, I) != sqlite3_column_type(Found, I)) return Mismatch();
				if (sqlite3_column_type(Expected, I) == SQLITE_NULL) continue;
				const auto* A = sqlite3_column_text(Expected, I);
				const auto* B = sqlite3_column_text(Found, I);
				const int Bytes = sqlite3_column_bytes(Expected, I);
				if (!A || !B || Bytes != sqlite3_column_bytes(Found, I) || FMemory::Memcmp(A, B, Bytes))
					return Mismatch();
			}
		}
	}

	FESQLResult BuildMemory(const FESQLWorldPlan& Plan, TArray<uint8>& Source, FESQLUpgradeReport& Out,
		TUniquePtr<FPrivateWorld>& Prepared, FESQLUpgradeReport* SourceMeta, FString* SourceCatalogHash, int32 MaxValueBytes,
		const FConnection* Live)
	{
		Prepared.Reset();
		Out = {};
		if (SourceMeta) *SourceMeta = {};
		if (SourceCatalogHash) SourceCatalogHash->Reset();
		const int32 Latest = Plan.Releases.Num();
		FESQLProfile Profile;
		Profile.Id = Plan.ProfileId;
		Profile.MaxImageMB = Plan.MaxImageMB;
		Profile.Limits.MaxValueBytes = MaxValueBytes;
		if (!Profile.Limits.IsValid() || !Format::ValidName(Plan.ProfileId) ||
			Plan.OldestSupportedVersion < 1 || Plan.OldestSupportedVersion > Latest ||
			Plan.MaxImageMB < 1 || Plan.MaxImageMB > 1024 || (!Plan.CatalogPath.IsEmpty() &&
				(FPaths::IsRelative(Plan.CatalogPath) || Plan.CatalogPath.Len() != FCString::Strlen(*Plan.CatalogPath))))
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid world plan."));
		if (Live && (Source.IsEmpty() || !Live->Get()))
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a captured image from a live world."));
		if (!(Live ? FileLayer::IsRuntimeReady() : FileLayer::RegisterRuntime()))
			return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQLite memory backend unavailable."));
		auto Result = ValidateWorldReleases(Plan);
		if (!Result.IsSuccess()) return Result;
		const int32 MaxBytes = Plan.MaxImageMB * 1024 * 1024;
		TUniquePtr<FPrivateWorld> Previous;
		if (!Source.IsEmpty())
		{
			Previous = MakeUnique<FPrivateWorld>();
			Result = Previous->Connection.OpenMemoryImage(Source, MaxBytes, MaxValueBytes);
			if (!Result.IsSuccess()) return Result;
			FRun Run(Previous->Connection.Get());
			const int64 Version = Run.Number(TEXT("PRAGMA main.user_version"));
			if (Run.Number(TEXT("PRAGMA main.application_id")) != Application)
				return Failed(TEXT("Not a managed world."));
			if (Version > Latest) return FESQLResult::Error(EESQLStatus::TooNew, TEXT("World needs a newer release."));
			if (Live && Version != Latest)
				return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Captured world does not match its live release."));
			if (Version < Plan.OldestSupportedVersion)
				return FESQLResult::Error(EESQLStatus::TooOld, TEXT("World precedes the oldest supported release."));
			Result = CheckSaveSchema(Run.Db, Plan.Releases[static_cast<int32>(Version) - 1]);
			if (!Result.IsSuccess()) return Result;
			Result = FESQLWorld::ReadMeta(Run.Db, Out);
			if (!Result.IsSuccess()) return Result;
			Out.SourceVersion = Out.Version;
			if (!Out.ProfileId.Equals(Plan.ProfileId)) return Failed(TEXT("World belongs to a different profile."));
			if (!ValidateHistory(Run, Plan, Out.Version) || !Run.Verify())
				return Run.Status.IsSuccess() ? Failed(TEXT("Cannot verify the stored world.")) : Run.Status;
			if (SourceMeta) *SourceMeta = Out;
			if (SourceCatalogHash && !Run.Query(TEXT("SELECT catalog_hash FROM main.esql_meta WHERE id=1"),
				[SourceCatalogHash](sqlite3_stmt* Row) { *SourceCatalogHash = Field(Row, 0); return true; }))
				return Run.Status;
		}

		// New worlds and migrations get their release seed. Resuming an existing
		// release must not reinsert deleted rows or require a conflict clause.
		const bool bSeedWorld = Out.Version != Latest;
		const int32 First = Previous ? FMath::Min(Out.Version + 1, Latest) : Latest;
		FRenames Maps;
		for (const auto& Release : Plan.Releases)
		{
			if (!AddRenames(Release.Renames, Maps)) return Failed(TEXT("Invalid rename graph."));
			if (Release.Version < First) continue;
			auto Next = MakeUnique<FPrivateWorld>();
			if (Release.Version == Latest)
			{
				Profile.CatalogPath = Plan.CatalogPath;
				const bool bExpectCatalog = !Profile.CatalogPath.IsEmpty();
				if (Live && Next->Connection.ShareCatalogFrom(*Live) != bExpectCatalog)
					return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Captured world has a different catalog configuration."));
			}
			Result = Next->Connection.Open(Profile);
			if (!Result.IsSuccess()) return Result;
			FRun Run(Next->Connection.Get());
			// Bound private expansion as well as the stored image. Use the actual
			// page size of this SQLite build and the exact attached catalog bytes.
			const int64 PageSize = Run.Number(TEXT("PRAGMA main.page_size"));
			const int64 OriginalPages = Run.Number(TEXT("PRAGMA main.max_page_count"));
			if (PageSize <= 0 || OriginalPages <= 0) return Failed(TEXT("Cannot measure the world budget."));
			const int64 PageLimit = FMath::Min<int64>(OriginalPages, MaxBytes / PageSize);
			if (Run.Number(TEXT("PRAGMA main.max_page_count=") + LexToString(PageLimit)) != PageLimit)
				return Failed(TEXT("Cannot enforce the world budget."));
			if (!Stage(Run, Plan, Release, Maps, Previous ? Previous->Connection.Get() : nullptr, Out,
				Next->Connection.CatalogFingerprint(), false, {}, false, bSeedWorld))
			{
				if ((Run.Status.SQLiteCode & 255) == SQLITE_FULL)
					return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("The world exceeds its budget."));
				return Run.Status.IsSuccess() ? Failed(StepName(Release)) : Run.Status;
			}
			// Unlike native preparation there is no close/reopen before play. A
			// migration must not leave temp objects that shadow the rebuilt world.
			if (Run.Number(TEXT("SELECT count(*) FROM temp.sqlite_schema WHERE name NOT GLOB 'sqlite_*'")) != 0)
				return Failed(TEXT("A migration left temporary objects."));
			// The budget governs stored images. Crossing it later must reject a save,
			// not fault the live session with SQLITE_FULL during a gameplay write.
			if (Run.Number(TEXT("PRAGMA main.max_page_count=") + LexToString(OriginalPages)) != OriginalPages)
				return Failed(TEXT("Cannot restore the gameplay page limit."));
			Previous = MoveTemp(Next);
		}
		Prepared = MoveTemp(Previous);
		return {};
	}

	FESQLResult Adopt(const FESQLWorldPlan& Plan, TArray<uint8>& Source, const FString& Destination,
		const FAdoption& Change, FESQLUpgradeReport& Stored, FESQLUpgradeReport& Out)
	{
		TUniquePtr<FPrivateWorld> Prepared;
		auto Result = BuildMemory(Plan, Source, Out, Prepared, &Stored);
		if (!Result.IsSuccess()) return Result;
		const FString Id = Change.WorldId.IsEmpty() ? Out.WorldId : Change.WorldId;
		const int64 Epoch = Change.Epoch > 0 ? Change.Epoch : Out.Epoch;
		if (!Id.Equals(Out.WorldId) || Epoch != Out.Epoch)
		{
			// Same rule as a restore. No request can reach a receipt of another epoch or world.
			FRun Run(Prepared->Connection.Get());
			if (!Run.Exec(FString::Printf(TEXT("BEGIN; UPDATE main.esql_meta SET world_id=%s,epoch=%lld; DELETE FROM main.esql_request; COMMIT"),
				*Literal(Id), Epoch), TEXT("Give the stored world its new identity"))) return Run.Status;
			Result = FESQLWorld::ReadMeta(Prepared->Connection.Get(), Out);
			if (!Result.IsSuccess()) return Result;
		}
		return Prepared->Connection.CopyTo(Destination);
	}
}

FESQLResult FESQLWorld::Prepare(const FESQLWorldPlan& Plan, const FString& SourcePath,
	const FString& CandidatePath, FESQLUpgradeReport& Out, bool bRestore)
{
	Out = {};
	if (CandidatePath.IsEmpty() || FPaths::IsRelative(CandidatePath))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid world candidate path."));
	TUniquePtr<ESQL::World::FPrivateWorld> Prepared;
	FESQLResult Result = ESQL::World::Build(Plan, SourcePath, Out, Prepared, bRestore);
	return Result.IsSuccess() ? Prepared->Connection.CopyTo(CandidatePath) : Result;
}
