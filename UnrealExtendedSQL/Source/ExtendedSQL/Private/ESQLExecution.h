// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Containers/LruCache.h"
#include "ESQLStatement.h"

struct sqlite3;
struct sqlite3_stmt;
struct FESQLDelta;
namespace ESQL { class FFeed; struct FReplicaBatch; struct FHistoryBatch; }

/** The connection belongs exclusively to this session. Describe runs at the loading barrier. */
namespace ESQL::Execution
{
	/** Accessed only while owning the connection. Stats can be sampled during a request. */
	struct FStatementPool
	{
		struct FEntry
		{
			FString Sql;
			bool bWrite = false;
			uint32 Hash = 0;
			sqlite3_stmt* Statement = nullptr;
			TArray<FString> Columns;
			TMap<FString, int32> Bindings;
		};
		/** Points to the text inside its own entry, or to the request's during a lookup. */
		struct FKey
		{
			const FString* Sql;
			bool bWrite;
			uint32 Hash;
			bool operator==(const FKey& Other) const;
			friend uint32 GetTypeHash(const FKey& Key) { return Key.Hash; }
		};

		int32 Capacity = 0;
		TAtomic<int32> Count{0};
		TAtomic<int64> Hits{0}, Misses{0}, Evictions{0};
		sqlite3* Connection = nullptr;
		void* ActiveGuard = nullptr;
		TLruCache<FKey, TSharedPtr<FEntry>> Entries;

		void Reset();
		TSharedRef<FEntry> Acquire(const FString& Sql, bool bWrite);
		void Release(const TSharedRef<FEntry>& Entry, bool bHit, bool bKeep);
	};

	struct FLayout
	{
		FString Sql;
		TArray<FString> Parameters;
		TArray<FString> Columns;
		TArray<FString> WorldReads, CatalogReads;
		bool bUsesJson = false;
		bool bUsesClock = false;
		bool bUsesCall = false;
	};

	/** Shared by ordinary reads and worker-side resident snapshots. */
	FESQLResult SqlError(int Code);
	FESQLResult Bind(sqlite3_stmt* Prepared, const FESQLStatement& Statement, const FESQLLimits& Limits);
	FESQLResult ExtractRow(sqlite3_stmt* Prepared, int32 MaxValueBytes, int64& Remaining, TArray<FESQLValue>& Row);

	FESQLResult Describe(sqlite3* Db, const FString& Sql, bool bWrite, const FESQLLimits& Limits, TArray<FLayout>& Out);

	FESQLResult Read(sqlite3* Db, const FESQLStatement& Statement, const FESQLLimits& Limits,
		const TAtomic<bool>& Cancelled, FStatementPool* Pool = nullptr);

	/** One transaction with one result per command. With bEndEarly no further command joins after about 2 ms. The commands
	 * without a result did not run and belong to the next group. */
	TArray<FESQLResult> WriteGroup(sqlite3* Db, TConstArrayView<FESQLCommand> Commands,
		const FESQLLimits& Limits, bool bDurable = false, FFeed* Feed = nullptr, TArray<FESQLDelta>* Out = nullptr,
		bool bManagedWorld = false, TConstArrayView<FReplicaBatch> Replica = {}, FHistoryBatch* History = nullptr,
		FStatementPool* Pool = nullptr, bool bEndEarly = false);
}
