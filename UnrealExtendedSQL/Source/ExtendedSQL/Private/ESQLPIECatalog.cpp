// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPIECatalog.h"

#if WITH_EDITOR
#include "ESQLFeed.h"
#include "ESQLFormat.h"
#include "IncludeSQLite.h"
#include "Misc/ScopeExit.h"

namespace ESQL::PIE
{
namespace
{
	// The private verification connection has the old image as main and the new one as catalog.
	bool Empty(sqlite3* Pair, const FString& Sql)
	{
		sqlite3_stmt* Statement = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Statement); };
		return sqlite3_prepare_v2(Pair, TCHAR_TO_UTF8(*Sql), -1, &Statement, nullptr) == SQLITE_OK &&
			sqlite3_step(Statement) == SQLITE_DONE;
	}

	bool SameRows(sqlite3* Pair, const FString& Projection, const FString& Source)
	{
		const FString Select = TEXT("SELECT ") + Projection + TEXT(" FROM ");
		const FString A = Select + TEXT("main.") + Source;
		const FString B = Select + TEXT("catalog.") + Source;
		return Empty(Pair, A + TEXT(" EXCEPT ") + B) && Empty(Pair, B + TEXT(" EXCEPT ") + A);
	}

	bool SameKeys(sqlite3* Pair, const FString& Table)
	{
		if (!Format::ValidName(Table)) return false;
		const FString Quoted = TEXT("\"") + Table + TEXT("\"");
		sqlite3_stmt* Fields = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Fields); };
		const FString Sql = TEXT("PRAGMA main.table_xinfo(") + Quoted + TEXT(")");
		if (sqlite3_prepare_v2(Pair, TCHAR_TO_UTF8(*Sql), -1, &Fields, nullptr) != SQLITE_OK) return false;
		TArray<FString> Keys;
		int Code = SQLITE_OK;
		while ((Code = sqlite3_step(Fields)) == SQLITE_ROW)
		{
			if (sqlite3_column_int(Fields, 5) == 0) continue;
			const char* Raw = reinterpret_cast<const char*>(sqlite3_column_text(Fields, 1));
			if (!Raw) return false;
			const FString Column(UTF8_TO_TCHAR(Raw));
			if (!Format::ValidName(Column)) return false;
			Keys.Add(FString::Printf(TEXT("typeof(\"%s\"),\"%s\" COLLATE BINARY"), *Column, *Column));
		}
		return Code == SQLITE_DONE && !Keys.IsEmpty() && SameRows(Pair, FString::Join(Keys, TEXT(",")), Quoted);
	}

	bool SameHeader(sqlite3* Pair, const char* Source, const char* Candidate)
	{
		sqlite3_stmt* A = nullptr;
		sqlite3_stmt* B = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(A); sqlite3_finalize(B); };
		return sqlite3_prepare_v2(Pair, Source, -1, &A, nullptr) == SQLITE_OK &&
			sqlite3_prepare_v2(Pair, Candidate, -1, &B, nullptr) == SQLITE_OK &&
			sqlite3_step(A) == SQLITE_ROW && sqlite3_step(B) == SQLITE_ROW &&
			sqlite3_column_int64(A, 0) == sqlite3_column_int64(B, 0);
	}

	bool Compatible(sqlite3* Pair)
	{
		if (!SameRows(Pair, TEXT("type,name,tbl_name,sql"), TEXT("sqlite_schema")) ||
			!Empty(Pair, TEXT("PRAGMA catalog.foreign_key_check")) ||
			!SameHeader(Pair, "PRAGMA main.user_version", "PRAGMA catalog.user_version") ||
			!SameHeader(Pair, "PRAGMA main.application_id", "PRAGMA catalog.application_id")) return false;
		sqlite3_stmt* Tables = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Tables); };
		if (sqlite3_prepare_v2(Pair, "PRAGMA main.table_list", -1, &Tables, nullptr) != SQLITE_OK) return false;
		int Code = SQLITE_OK;
		while ((Code = sqlite3_step(Tables)) == SQLITE_ROW)
		{
			const char* Raw = reinterpret_cast<const char*>(sqlite3_column_text(Tables, 1));
			if (!Raw) return false;
			if (!sqlite3_strnicmp(Raw, "sqlite_", 7)) continue;
			const char* Type = reinterpret_cast<const char*>(sqlite3_column_text(Tables, 2));
			if (!Type) return false;
			if (!sqlite3_stricmp(Type, "view")) continue;
			if (sqlite3_stricmp(Type, "table") || !sqlite3_column_int(Tables, 5) || !SameKeys(Pair, UTF8_TO_TCHAR(Raw))) return false;
		}
		return Code == SQLITE_DONE;
	}

	FESQLKey KeyOf(const TArray<FESQLValue>& Row, const TArray<int32>& Fields)
	{
		FESQLKey Key;
		for (const int32 Index : Fields) Key.Parts.Add(Row[Index]);
		return Key;
	}
}

FESQLResult PrepareReplacement(sqlite3* Pair, sqlite3* World, const FESQLProfile& Profile,
	int64& Bytes, TArray<FESQLDelta>& Changes)
{
	if (!Compatible(Pair)) return FESQLResult::Error(EESQLStatus::SchemaMismatch,
		TEXT("Reopen to change schema, versions or keys. Live replacement needs STRICT tables with primary keys."));
	TArray<FESQLTableImage> Original, Next;
	// Only the attached catalog is scanned. This never installs new triggers on the writer.
	FFeed Before, After;
	auto Result = Before.Open(World, Profile, Original);
	if (!Result.IsSuccess()) return Result;
	Result = After.Open(Pair, Profile, Next);
	if (!Result.IsSuccess()) return Result;
	for (int32 I = 0; I < Profile.Resident.Num(); ++I)
	{
		auto& Old = Original[I];
		auto& New = Next[I];
		if (Old.Rows.Num() != New.Rows.Num() || Old.Columns != New.Columns || Old.Keys != New.Keys)
			return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Reopen to change resident keys."));
		TArray<int32> Fields;
		for (const auto& Name : Old.Keys) Fields.Add(Old.Columns.IndexOfByKey(Name));
		TMap<FESQLKey, int32> ByKey;
		for (int32 J = 0; J < Old.Rows.Num(); ++J) ByKey.Add(KeyOf(Old.Rows[J], Fields), J);
		for (auto& Row : New.Rows)
		{
			FESQLKey Key = KeyOf(Row, Fields);
			const int32* Index = ByKey.Find(Key);
			if (!Index) return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Reopen to change resident keys."));
			auto& Previous = Old.Rows[*Index];
			if (const uint64 Mask = ESQLChangedColumns(Previous, Row))
			{
				const int32 Lists = Profile.Resident[I].Lists.Num();
				Bytes -= ESQLResidentCost(Previous, Fields.Num(), Lists);
				Bytes += ESQLResidentCost(Row, Fields.Num(), Lists);
				Changes.Add(FESQLDelta{New.Table, MoveTemp(Key.Parts), MoveTemp(Previous), MoveTemp(Row), Mask});
			}
		}
	}
	if (Bytes > Profile.MaxResidentBytes)
		return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("The new catalog exceeds the resident budget."));
	return {};
}
}
#endif
