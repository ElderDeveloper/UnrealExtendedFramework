// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFeed.h"

#include "ESQLExecution.h"
#include "ESQLFormat.h"
#include "ESQLHistoryInternal.h"
#include "ESQLResident.h"
#include "IncludeSQLite.h"
#include "Misc/ScopeExit.h"

namespace ESQL
{
	namespace
	{
		FString QuoteColumn(const FString& Name)
		{
			return TEXT("\"") + Name.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\"");
		}

		FESQLResult Scan(sqlite3* Db, const FString& Sql, TFunctionRef<FESQLResult(sqlite3_stmt*)> Visit)
		{
			sqlite3_stmt* Statement = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Statement); };
			int Code = sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Statement, nullptr);
			if (Code != SQLITE_OK) return Execution::SqlError(Code);
			while ((Code = sqlite3_step(Statement)) == SQLITE_ROW)
			{
				FESQLResult Result = Visit(Statement);
				if (!Result.IsSuccess()) return Result;
			}
			return Code == SQLITE_DONE ? FESQLResult() : Execution::SqlError(Code);
		}

		FESQLResult SchemaError(const FString& Table)
		{
			return FESQLResult::Error(EESQLStatus::SchemaMismatch,
				Table + TEXT(" requires a STRICT table, an explicit primary key and valid resident list columns."));
		}

		FESQLResult OverBudget()
		{
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Resident data exceeds the profile's memory budget."));
		}

		FESQLResult ClearJournal(sqlite3* Db, const FString& Journal)
		{
			const FString Clear = TEXT("DELETE FROM temp.") + Journal;
			const int Code = sqlite3_exec(Db, TCHAR_TO_UTF8(*Clear), nullptr, nullptr, nullptr);
			return Code == SQLITE_OK ? FESQLResult() : Execution::SqlError(Code);
		}

		// Every table of a profile has a journal, and a command fills few of them. Looking into each one costs a
		// compiled statement, so the triggers name the tables that they touch. Returns its second argument.
		void Touch(sqlite3_context* Context, int, sqlite3_value** Arguments)
		{
			auto& Tables = **static_cast<TSharedPtr<TBitArray<>>*>(sqlite3_user_data(Context));
			Tables[sqlite3_value_int(Arguments[0])] = true;
			sqlite3_result_value(Context, Arguments[1]);
		}
	}

	bool FFeed::Authorize(const char* Name, const char* Schema, const char* Source)
	{
		// Only the generated trigger may access its corresponding temporary journal.
		if (!Schema || sqlite3_stricmp(Schema, "temp") || !Source) return false;
		const int32 Size = FCStringAnsi::Strlen(Name);
		if (sqlite3_strnicmp(Name, Source, Size)) return false;
		const char* Suffix = Source + Size;
		return !sqlite3_stricmp(Suffix, "_insert") || !sqlite3_stricmp(Suffix, "_update") ||
			!sqlite3_stricmp(Suffix, "_move") || !sqlite3_stricmp(Suffix, "_delete");
	}

	int64 FFeed::FTable::Cost(const TArray<FESQLValue>& Row) const
	{
		return Row.IsEmpty() ? 0 : ESQLResidentCost(Row, KeyColumns.Num(), NumLists);
	}

	FESQLResult FFeed::FTable::Install(sqlite3* Db, int32 Index, const TArray<FString>& Columns, bool bReplica)
	{
		// Preserve SQLite storage types, including integer-looking text in STRICT ANY.
		// Exactly one row per key retains the first preimage. A later indexed lookup
		// reads the final row, including generated values and other triggers' writes.
		TArray<FString> Fields, Primary, Previous, Inserted, OldMatch, NewMatch, Moved, Join, Taken;
		for (int32 I = 0; I < Columns.Num(); ++I)
		{
			const FString Field = FString::Printf(TEXT("v%d"), I);
			const FString Column = QuoteColumn(Columns[I]);
			Fields.Add(Field + TEXT(" ANY"));
			Previous.Add(TEXT("OLD.") + Column);
			Inserted.Add(KeyColumns.Contains(I) ? TEXT("NEW.") + Column : FString(TEXT("NULL")));
		}
		for (int32 I : KeyColumns)
		{
			const FString Field = FString::Printf(TEXT("v%d"), I);
			const FString Column = QuoteColumn(Columns[I]);
			Primary.Add(Field);
			// The STRICT ANY journal has no affinity. A numeric trigger column would
			// force a scan for every change. Unary + removes the expression's affinity
			// without converting its stored value, so SQLite can probe the journal key.
			OldMatch.Add(Field + TEXT(" IS +OLD.") + Column + TEXT(" COLLATE BINARY"));
			NewMatch.Add(Field + TEXT(" IS +NEW.") + Column + TEXT(" COLLATE BINARY"));
			Moved.Add(TEXT("+NEW.") + Column + TEXT(" COLLATE BINARY IS NOT +OLD.") + Column);
			// The first equality uses the table's key index, whose collation can differ from the
			// column's. The second distinguishes a case-only key change even when the index uses NOCASE.
			const FString* Collation = KeyCollations.Find(I);
			const auto Match = [&](TArray<FString>& Terms, const FString& Value)
			{
				Terms.Add(TEXT("t.") + Column + (Collation ? TEXT(" COLLATE ") + QuoteColumn(*Collation) : FString()) + TEXT(" = ") + Value);
				Terms.Add(TEXT("t.") + Column + TEXT(" COLLATE BINARY IS ") + Value);
			};
			Match(Join, TEXT("j.") + Field);
			Match(Taken, TEXT("NEW.") + Column);
		}

		const auto All = [](const TArray<FString>& Terms) { return FString::Join(Terms, TEXT(" AND ")); };
		const FString Table = TEXT("main.") + QuoteColumn(Name);
		Lookup = TEXT("SELECT j.*,t.* FROM temp.") + Journal + TEXT(" j LEFT JOIN ") + Table + TEXT(" t ON ") + All(Join);
		// SQLite runs foreign key actions after it has changed the row and before any AFTER trigger. An action that
		// comes back to this table would journal that half-changed row, so read every preimage before the change.
		// OR REPLACE on the parent statement can override an INSERT OR IGNORE conflict policy inside a trigger.
		// The existence checks keep the oldest row. An unqualified UPDATE also catches every dependency of
		// generated columns and all three special aliases of an integer primary key.
		const auto Trigger = [&](const TCHAR* Suffix, const TCHAR* Event, const FString& When, int32 Present, const TArray<FString>& Values)
		{
			return TEXT("CREATE TEMP TRIGGER ") + Journal + Suffix + Event + TEXT(" ON ") + Table + TEXT(" WHEN ") + When +
				TEXT(" BEGIN INSERT INTO ") + Journal + FString::Printf(TEXT(" VALUES(esql_feed_touch(%d,%d),"), Index, Present) +
				FString::Join(Values, TEXT(",")) + TEXT(");END;");
		};
		const auto Unknown = [&](const TArray<FString>& Match)
		{
			return TEXT("NOT EXISTS(SELECT 1 FROM ") + Journal + TEXT(" WHERE ") + All(Match) + TEXT(")");
		};
		// A key that is neither journaled nor in the table was absent when the command began. One that is still
		// taken either stops the statement or is removed first by REPLACE, which journals it on its own.
		const FString Vacant = TEXT("(") + FString::Join(Moved, TEXT(" OR ")) + TEXT(") AND ") + Unknown(NewMatch) +
			TEXT(" AND NOT EXISTS(SELECT 1 FROM ") + Table + TEXT(" t WHERE ") + All(Taken) + TEXT(")");
		const FString Triggers = Trigger(TEXT("_insert"), TEXT(" AFTER INSERT"), Unknown(NewMatch), 0, Inserted) +
			Trigger(TEXT("_delete"), TEXT(" BEFORE DELETE"), Unknown(OldMatch), 1, Previous);
		if (bReplica) ReplicaTriggers = Triggers;
		const FString Sql = TEXT("CREATE TEMP TABLE ") + Journal + TEXT("(present INTEGER NOT NULL,") +
			FString::Join(Fields, TEXT(",")) + TEXT(",PRIMARY KEY(") + FString::Join(Primary, TEXT(",")) +
			TEXT(")) STRICT, WITHOUT ROWID;") + Triggers +
			Trigger(TEXT("_update"), TEXT(" BEFORE UPDATE"), Unknown(OldMatch), 1, Previous) +
			Trigger(TEXT("_move"), TEXT(" BEFORE UPDATE"), Vacant, 0, Inserted);
		const int Code = sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr);
		return Code == SQLITE_OK ? FESQLResult() : Execution::SqlError(Code);
	}

	FESQLResult FFeed::Open(sqlite3* Db, const FESQLProfile& Profile, TArray<FESQLTableImage>& Initial)
	{
		Initial.Reset();
		if (!Db) return FESQLResult::Error(EESQLStatus::Closed, TEXT("No connection to load resident data."));
		MaxBytes = Profile.MaxResidentBytes;
		MaxValueBytes = Profile.Limits.MaxValueBytes;
		Touched = MakeShared<TBitArray<>>();
		TArray<FESQLTableImage> Images;
		TArray<FESQLResidentSpec> Specs = Profile.Resident;
		for (const FString& Name : Profile.Tracked) Specs.Add({Name, {}, false});
		for (const FESQLResidentSpec& Spec : Specs)
		{
			if (!Format::ValidName(Spec.Table) || Spec.Table.StartsWith(TEXT("esql_")) ||
				Images.ContainsByPredicate([&](const FESQLTableImage& Item){ return Item.Table == Spec.Table; }))
				return SchemaError(Spec.Table);
			const FString Schema = Spec.bCatalog ? TEXT("catalog.") : TEXT("main.");
			const FString Name = QuoteColumn(Spec.Table);
			bool bStrict = false;
			FESQLResult Result = Scan(Db, TEXT("PRAGMA ") + Schema + TEXT("table_list(") + Name + TEXT(")"),
				[&](sqlite3_stmt* Statement) -> FESQLResult
				{
					bStrict = sqlite3_column_int(Statement, 5) != 0;
					return {};
				});
			if (!Result.IsSuccess()) return Result;
			if (!bStrict) return SchemaError(Spec.Table);

			FESQLTableImage& Image = Images.AddDefaulted_GetRef();
			Image.Table = Spec.Table;
			FTable Table;
			Table.Name = Spec.Table;
			Table.bResident = !Profile.Tracked.Contains(Spec.Table);
			Table.NumLists = Spec.Lists.Num();
			Result = Scan(Db, TEXT("PRAGMA ") + Schema + TEXT("table_xinfo(") + Name + TEXT(")"),
				[&](sqlite3_stmt* Statement) -> FESQLResult
				{
					const char* Column = reinterpret_cast<const char*>(sqlite3_column_text(Statement, 1));
					if (!Column) return Execution::SqlError(SQLITE_NOMEM);
					const int32 Index = Image.Columns.Emplace(UTF8_TO_TCHAR(Column));
					const int32 Order = sqlite3_column_int(Statement, 5);
					if (Order > 0)
					{
						if (Order > Table.KeyColumns.Num()) Table.KeyColumns.SetNumZeroed(Order);
						Table.KeyColumns[Order - 1] = Index;
					}
					return {};
				});
			if (!Result.IsSuccess()) return Result;
			Table.Width = Image.Columns.Num();
			if (Table.KeyColumns.IsEmpty()) return SchemaError(Spec.Table);
			for (int32 Index : Table.KeyColumns) Image.Keys.Add(Image.Columns[Index]);
			for (const FString& List : Spec.Lists)
				if (!Image.Columns.Contains(List)) return SchemaError(Spec.Table);

			if (Table.bResident)
			{
				Result = Scan(Db, TEXT("SELECT * FROM ") + Schema + Name, [&](sqlite3_stmt* Statement) -> FESQLResult
				{
					TArray<FESQLValue>& Row = Image.Rows.AddDefaulted_GetRef();
					int64 Remaining = MaxBytes - CommittedBytes;
					FESQLResult Status = Execution::ExtractRow(Statement, MaxValueBytes, Remaining, Row);
					if (!Status.IsSuccess()) return Status;
					CommittedBytes += Table.Cost(Row);
					if (CommittedBytes > MaxBytes) return OverBudget();
					return {};
				});
				if (!Result.IsSuccess()) return Result;
			}
			if (!Spec.bCatalog && (Profile.Role == EESQLRole::Authority || Profile.Role == EESQLRole::Replica))
			{
				if (2 * Table.Width + 1 > sqlite3_limit(Db, SQLITE_LIMIT_COLUMN, -1))
					return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Before and after values exceed SQLite's column limit."));
				Result = Scan(Db, TEXT("SELECT x.cid,x.coll FROM pragma_index_list('") + Spec.Table +
					TEXT("','main') l,pragma_index_xinfo(l.name,'main') x WHERE l.origin='pk' AND x.key"), [&](sqlite3_stmt* Statement) -> FESQLResult
					{
						if (const auto* Collation = reinterpret_cast<const char*>(sqlite3_column_text(Statement, 1)))
							Table.KeyCollations.Add(sqlite3_column_int(Statement, 0), UTF8_TO_TCHAR(Collation));
						return {};
					});
				if (!Result.IsSuccess()) return Result;
				Table.Journal = FString::Printf(TEXT("esql_feed_%d"), Tables.Num());
				if (Touched->Add(false) == 0)
				{
					const int Code = sqlite3_create_function_v2(Db, "esql_feed_touch", 2, SQLITE_UTF8, new TSharedPtr<TBitArray<>>(Touched), &Touch,
						nullptr, nullptr, [](void* Shared) { delete static_cast<TSharedPtr<TBitArray<>>*>(Shared); });
					if (Code != SQLITE_OK) return Execution::SqlError(Code);
				}
				if (Profile.Role == EESQLRole::Replica)
					DeferredColumns.Add(Image.Columns);
				else
				{
					Result = Table.Install(Db, Tables.Num(), Image.Columns);
					if (!Result.IsSuccess()) return Result;
				}
				Tables.Add(MoveTemp(Table));
			}
		}
		// If any resident was seeded, even a trigger on another table can touch
		// an existing row. Capture preimages from the first write in that case.
		if (!DeferredColumns.IsEmpty() && CommittedBytes != 0)
		{
			FESQLResult Result = InstallDeferred(Db);
			if (!Result.IsSuccess()) return Result;
			DeferredColumns.Empty();
		}
		Initial = MoveTemp(Images);
		return {};
	}

	FESQLResult FFeed::InstallDeferred(sqlite3* Db)
	{
		for (int32 I = 0; I < Tables.Num(); ++I)
		{
			FESQLResult Result = Tables[I].Install(Db, I, DeferredColumns[I], true);
			if (!Result.IsSuccess()) return Result;
		}
		return {};
	}

	void FFeed::BeginGroup()
	{
		// RAISE(ROLLBACK) on a later command can force the writer to replay survivors.
		GroupBytes = CommittedBytes;
		PreparedBytes.Reset();
		ScannedChanges.Reset();
		for (FTable& Table : Tables)
		{
			Table.ReplacementPrior.Reset();
			Table.Staged.Reset();
		}
	}

	FESQLResult FFeed::PrepareReplacements(sqlite3* Db, TConstArrayView<FReplicaBatch> Replica)
	{
		// DDL is inside the same savepoint as the replacement. Only our own
		// temporary triggers are detached. Project triggers and constraints run
		// normally, including writes to tables that still use their journals.
		for (const auto& Batch : Replica)
		{
			if (!Batch.ReplacementPrior) continue;
			FTable* Table = Tables.FindByPredicate([&](const FTable& Item){ return Item.Name == Batch.ReplacementTable; });
			if (!Table || Table->ReplicaTriggers.IsEmpty() || Table->ReplacementPrior || !DeferredColumns.IsEmpty() ||
				!Batch.Rows.IsEmpty() || sqlite3_get_autocommit(Db))
				return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid replica replacement."));
			const FString Drop = TEXT("DROP TRIGGER temp.") + Table->Journal;
			// The replacement deletes and inserts. Leave the update triggers, creating them again costs more.
			const FString Sql = Drop + TEXT("_insert;") + Drop + TEXT("_delete;");
			const int Code = sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, nullptr);
			if (Code != SQLITE_OK) return Execution::SqlError(Code);
			Table->ReplacementPrior = Batch.ReplacementPrior;
		}
		return {};
	}

	FESQLResult FFeed::ScanReplica(sqlite3* Db, const FTable& Table, TArray<FESQLDelta>& Changes,
		int64& Added, int64& Removed) const
	{
		// Compare SQLite's final values, including triggers, against the pinned
		// key index. Only changed rows need an owned preimage.
		const auto* Prior = Table.ReplacementPrior.Get();
		FReplicaMatches Matched;
		if (Prior) Changes.Reserve(Changes.Num() + Prior->Count);
		FESQLResult Result = Scan(Db, TEXT("SELECT * FROM main.") + QuoteColumn(Table.Name),
			[&](sqlite3_stmt* Statement) -> FESQLResult
			{
				FESQLDelta Delta;
				int64 Remaining = MaxBytes - Added;
				FESQLResult Status = Execution::ExtractRow(Statement, MaxValueBytes, Remaining, Delta.After);
				if (!Status.IsSuccess()) return Status;
				if (Delta.After.Num() != Table.Width) return SchemaError(Table.Name);
				FESQLKey Key;
				Key.Parts.Reserve(Table.KeyColumns.Num());
				for (int32 Index : Table.KeyColumns) Key.Parts.Add(Delta.After[Index]);
				const TArray<FESQLValue>* Before = nullptr;
				if (Prior) Matched.MarkIf(*Prior, Key, [&](const auto& Stored)
				{
					Before = &Stored;
					return true;
				});
				Delta.Mask = ESQLChangedColumns(Before ? *Before : Delta.Before, Delta.After);
				if (Delta.Mask)
				{
					if (Before) Delta.Before = *Before;
					Added += Table.Cost(Delta.After);
					Removed += Table.Cost(Delta.Before);
					if (Added > MaxBytes) return OverBudget();
					Delta.Table = Table.Name;
					Delta.Key = MoveTemp(Key.Parts);
					Changes.Add(MoveTemp(Delta));
				}
				return {};
			});
		if (!Result.IsSuccess() || !Prior || Matched.Num() == Prior->Count) return Result;
		Matched.ForEachMissing(*Prior, [&](const FESQLKey& Key, const auto& Row)
		{
			auto& Delta = Changes.AddDefaulted_GetRef();
			Delta.Table = Table.Name;
			Delta.Key = Key.Parts;
			Delta.Before = Row;
			Delta.Mask = ESQLChangedColumns(Delta.Before, Delta.After);
			Removed += Table.Cost(Delta.Before);
		});
		return {};
	}

	FESQLResult FFeed::StageInitialReplica(sqlite3* Db)
	{
		// With no preimages the final SQLite rows are already the unique deltas.
		// Read every resident table, including effects from other tables' triggers.
		int64 Bytes = CommittedBytes, Removed = 0;
		TArray<FESQLDelta> Changes;
		for (const FTable& Table : Tables)
		{
			FESQLResult Result = ScanReplica(Db, Table, Changes, Bytes, Removed);
			if (!Result.IsSuccess()) return Result;
			// A second command in this group supersedes the first scan. Its
			// journal entries must not spill into the next transaction.
			if (ScannedChanges.IsSet())
			{
				Result = ClearJournal(Db, Table.Journal);
				if (!Result.IsSuccess()) return Result;
			}
		}
		if (!ScannedChanges.IsSet())
		{
			// DDL shares the command savepoint. A failed install or COMMIT rolls
			// back the journals along with the rows, so a retry can install again.
			FESQLResult Result = InstallDeferred(Db);
			if (!Result.IsSuccess()) return Result;
		}
		GroupBytes = Bytes;
		ScannedChanges = MoveTemp(Changes);
		return {};
	}

	FESQLResult FFeed::PrepareMatchedImage(TConstArrayView<FReplicaBatch> Replica)
	{
		// The SQL owner only reads the bindings while this task runs. This
		// speculative image has no SQLite handle, journal or visible state.
		check(MatchedDestination && Tables.Num() == 1 && Replica.Num() > 1);
		const auto& Table = Tables[0];
		if (!Table.ReplacementPrior || Replica[0].ReplacementPrior != Table.ReplacementPrior)
			return SchemaError(Table.Name);
		int64 Added = 0, Removed = 0;
		TArray<FESQLDelta> Unused;
		auto Result = StageMatched(Table, Replica, Unused, Added, Removed);
		if (Result.IsSuccess()) PreparedBytes = Added;
		return Result;
	}

	FESQLResult FFeed::StageMatched(const FTable& Table, TConstArrayView<FReplicaBatch> Replacement,
		TArray<FESQLDelta>& Changes, int64& Added, int64& Removed) const
	{
		// The adapter matched every key against this immutable table during
		// its diff. Publication requires SQLite to accept all bindings and row
		// counts. On the unmodified, typed schema those bindings are the stored
		// values. Other schemas must read back the effects of project triggers.
		const auto& Prior = Replacement[0].MatchedRows;
		const int32 Count = Replacement[0].NumMatched();
		if (Count != Table.ReplacementPrior->Count || (!MatchedDestination && Prior.Num() != Count))
			return SchemaError(Table.Name);
		Resident::FReplicaEdit Writer;
		if (MatchedDestination)
		{
			check(Tables.Num() == 1 && !Removed && !Added);
			Removed = CommittedBytes;
		}
		else Changes.Reserve(Changes.Num() + Prior.Num());
		int32 Index = 0;
		for (const auto& Batch : Replacement.RightChop(1))
		{
			if (Batch.Rows.IsEmpty() || Batch.Rows.Num() > Count - Index) return SchemaError(Table.Name);
			for (const auto& Row : Batch.Rows)
			{
				const auto* Before = MatchedDestination ? nullptr : Prior[Index];
				++Index;
				if (!Row.Shown || Row.Cells.Num() + 1 != Table.Width || (Before && Before->Num() != Table.Width))
					return SchemaError(Table.Name);
				TArray<FESQLValue> After;
				After.Reserve(Table.Width);
				After.AddDefaulted(Table.Width);
				for (int32 I = 0; I < Row.Cells.Num(); ++I) After[I].InitFromCell(Row.Cells[I]);
				After.Last().Type = EESQLType::Integer;
				After.Last().IntegerValue = int64(Row.Shown);
				// A fresh image needs every row, including unchanged bindings.
				const uint64 Mask = Before ? ESQLChangedColumns(*Before, After) : 0;
				if (!MatchedDestination && !Mask) continue;
				Added += Table.Cost(After);
				if (Added > MaxBytes) return OverBudget();
				FESQLKey Key;
				Key.Parts.Reserve(Table.KeyColumns.Num());
				for (int32 Column : Table.KeyColumns) Key.Parts.AddDefaulted_GetRef().InitFromCell(After[Column]);
				if (MatchedDestination)
				{
					const uint32 Hash = GetTypeHash(Key);
					const auto& Old = Table.ReplacementPrior->Buckets[Table.ReplacementPrior->IndexOf(Hash)];
					if (!Old) return SchemaError(Table.Name);
					auto& Bucket = Writer.Edit(*MatchedDestination, Hash, Old->Num());
					Bucket.AddByHash(Hash, MoveTemp(Key), MoveTemp(After));
					++MatchedDestination->Count;
				}
				else
				{
					Removed += Table.Cost(*Before);
					Changes.Add(FESQLDelta{Table.Name, MoveTemp(Key.Parts), *Before, MoveTemp(After), Mask});
				}
			}
			if (Index == Count) return {};
		}
		return SchemaError(Table.Name);
	}

	FESQLResult FFeed::Stage(sqlite3* Db, TConstArrayView<FReplicaBatch> Replica, FHistoryBatch* History, int32 Command)
	{
		if (!DeferredColumns.IsEmpty()) return StageInitialReplica(Db);
		TArray<TPair<int32, FESQLDelta>> Changes;
		TArray<FESQLDelta> Scanned;
		int64 Added = 0;
		int64 Removed = 0;
		int64 TrackedBytes = 0;
		for (int32 I = 0; I < Tables.Num(); ++I)
		{
			FTable& Table = Tables[I];
			if (Table.ReplacementPrior)
			{
				const int32 Start = Replica.IndexOfByPredicate([&](const FReplicaBatch& Batch)
				{
					return Batch.NumMatched() > 0 && Batch.ReplacementPrior == Table.ReplacementPrior;
				});
				if (PreparedBytes.IsSet())
				{
					if (!MatchedDestination || Start != 0 || Tables.Num() != 1 ||
						MatchedDestination->Count != Table.ReplacementPrior->Count) return SchemaError(Table.Name);
					Added = PreparedBytes.GetValue();
					Removed = CommittedBytes;
				}
				else
				{
					FESQLResult Status = Start == INDEX_NONE
						? ScanReplica(Db, Table, Scanned, Added, Removed)
						: StageMatched(Table, Replica.RightChop(Start), Scanned, Added, Removed);
					if (!Status.IsSuccess()) return Status;
				}
				const int Code = sqlite3_exec(Db, TCHAR_TO_UTF8(*Table.ReplicaTriggers), nullptr, nullptr, nullptr);
				if (Code != SQLITE_OK) return Execution::SqlError(Code);
				if (!(*Touched)[I]) continue;
				// A local trigger updated the new rows. They are staged already, so the next transaction must not find them.
				FESQLResult Status = ClearJournal(Db, Table.Journal);
				if (!Status.IsSuccess()) return Status;
				(*Touched)[I] = false;
				continue;
			}
			if (!(*Touched)[I]) continue;
			FESQLResult Result = Scan(Db, Table.Lookup, [&](sqlite3_stmt* Statement) -> FESQLResult
			{
				TArray<FESQLValue> Cells;
				int64 Remaining = MaxBytes * 2 + 1;
				FESQLResult Status = Execution::ExtractRow(Statement, MaxValueBytes, Remaining, Cells);
				if (!Status.IsSuccess()) return Status;
				if (Cells.Num() != 2 * Table.Width + 1) return SchemaError(Table.Name);
				const int32 Start = 1 + Table.Width;
				FESQLDelta Delta;
				Delta.Table = Table.Name;
				if (Cells[0].IntegerValue)
					Delta.Before.Append(Cells.GetData() + 1, Table.Width);
				if (Cells[Start + Table.KeyColumns[0]].Type != EESQLType::Null)
					Delta.After.Append(Cells.GetData() + Start, Table.Width);
				Delta.Mask = ESQLChangedColumns(Delta.Before, Delta.After);
				if (Delta.Mask)
				{
					// ANY can change a numeric key's storage type without changing its identity.
					const auto& Identity = Delta.After.IsEmpty() ? Delta.Before : Delta.After;
					for (int32 Index : Table.KeyColumns) Delta.Key.Add(Identity[Index]);
					if (Table.bResident)
					{
						Added += Table.Cost(Delta.After);
						Removed += Table.Cost(Delta.Before);
						if (Added > MaxBytes) return OverBudget();
					}
					else
					{
						TrackedBytes += Table.Cost(Delta.Before) + Table.Cost(Delta.After);
						if (TrackedBytes > MaxBytes)
							return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Change batch exceeds the profile's memory budget."));
					}
					Changes.Emplace(I, MoveTemp(Delta));
				}
				return {};
			});
			if (!Result.IsSuccess()) return Result;
			Result = ClearJournal(Db, Table.Journal);
			if (!Result.IsSuccess()) return Result;
			(*Touched)[I] = false;
		}
		if (GroupBytes - Removed + Added > MaxBytes) return OverBudget();
		GroupBytes += Added - Removed;
		if (!Scanned.IsEmpty()) ScannedChanges = MoveTemp(Scanned);
		for (auto& Pair : Changes)
		{
			auto& Staged = Tables[Pair.Key].Staged;
			FESQLDelta& Delta = Pair.Value;
			if (History)
			{
				const auto& Source = History->Sources[Command];
				if (Source.Ticket) History->Log.Record(Delta, Source.Name, Source.Ticket, 0);
			}
			FESQLKey Key(Delta.Key);
			if (FESQLDelta* First = Staged.Find(Key))
			{
				First->Key = MoveTemp(Delta.Key);
				First->After = MoveTemp(Delta.After);
				First->Mask = ESQLChangedColumns(First->Before, First->After);
				if (!First->Mask) Staged.Remove(Key);
			}
			else Staged.Add(MoveTemp(Key), MoveTemp(Delta));
		}
		return {};
	}

	void FFeed::Committed(TArray<FESQLDelta>* Out)
	{
		CommittedBytes = GroupBytes;
		// A rejected first command can still leave an empty group to commit.
		// Only a successful stage (even with zero rows) installed the journals.
		if (ScannedChanges.IsSet())
		{
			if (Out) *Out = MoveTemp(ScannedChanges.GetValue());
			ScannedChanges.Reset();
			DeferredColumns.Empty();
		}
		for (FTable& Table : Tables)
		{
			Table.ReplacementPrior.Reset();
			if (Out)
				for (auto& Pair : Table.Staged) Out->Add(MoveTemp(Pair.Value));
			Table.Staged.Reset();
		}
	}
}
