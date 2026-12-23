// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

struct sqlite3;

namespace ESQL
{
	struct FHistoryBatch;
	/** Worker-only state. The SQLite journal shares the command's savepoint, while staged
	 * deltas stay private to the current transaction until COMMIT succeeds. */
	class FFeed final
	{
	public:
		FESQLResult Open(sqlite3* Db, const FESQLProfile& Profile, TArray<FESQLTableImage>& Initial);
		static bool Authorize(const char* Name, const char* Schema, const char* Source);

		void BeginGroup();
		FESQLResult PrepareReplacements(sqlite3* Db, TConstArrayView<FReplicaBatch> Replica);
		FESQLResult PrepareMatchedImage(TConstArrayView<FReplicaBatch> Replica);
		FESQLResult Stage(sqlite3* Db, TConstArrayView<FReplicaBatch> Replica = {},
			FHistoryBatch* History = nullptr, int32 Command = 0);
		void Committed(TArray<FESQLDelta>* Out);
		int64 ResidentBytes() const { return CommittedBytes; }

		// Optional worker-owned output for a single unwatched same-key
		// replacement. Never published unless the whole group commits.
		TSharedPtr<FReplicaRows> MatchedDestination;

	private:
#if WITH_EDITOR
		friend class FConnection;
#endif
		struct FTable
		{
			FString Name;
			FString Journal;
			FString Lookup;
			FString ReplicaTriggers;
			TSharedPtr<const FReplicaRows> ReplacementPrior;
			TArray<int32> KeyColumns;
			TMap<int32, FString> KeyCollations;
			int32 Width = 0;
			int32 NumLists = 0;
			bool bResident = true;
			TMap<FESQLKey, FESQLDelta> Staged;

			FESQLResult Install(sqlite3* Db, int32 Index, const TArray<FString>& Columns, bool bReplica = false);
			int64 Cost(const TArray<FESQLValue>& Row) const;
		};

		FESQLResult InstallDeferred(sqlite3* Db);
		FESQLResult StageMatched(const FTable& Table, TConstArrayView<FReplicaBatch> Replacement,
			TArray<FESQLDelta>& Changes, int64& Added, int64& Removed) const;
		FESQLResult ScanReplica(sqlite3* Db, const FTable& Table, TArray<FESQLDelta>& Changes,
			int64& Added, int64& Removed) const;
		FESQLResult StageInitialReplica(sqlite3* Db);

		TArray<FTable> Tables;
		// Set by the triggers for every journal they fill. The connection holds a reference too.
		TSharedPtr<TBitArray<>> Touched;
		// Only a replica opened with empty residents can defer its journals. Keep
		// the column names until the transaction installing them actually commits.
		TArray<TArray<FString>> DeferredColumns;
		TOptional<TArray<FESQLDelta>> ScannedChanges;
		TOptional<int64> PreparedBytes;
		int64 MaxBytes = 0;
		int64 CommittedBytes = 0;
		int64 GroupBytes = 0;
		int32 MaxValueBytes = 0;
	};
}
