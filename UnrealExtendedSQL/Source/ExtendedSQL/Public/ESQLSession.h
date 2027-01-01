// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESQLStatement.h"
#include "ESQLSlot.h"
#include "ESQLHistory.h"
#include "ESQLCaching.h"

struct FESQLTraceSample;
class UESQLFrameWriter;
class USaveGame;

/** Description of a loaded contract, without exposing its SQL or connection. */
struct EXTENDEDSQL_API FESQLContractInfo
{
	int32 Version = 0, MaxSteps = 0;
	FString SourceRevision;
	bool bWrite = false, bScalar = false, bOptional = false;
	TMap<FString,FString> Parameters, Columns;
};

enum class EESQLRole : uint8 { Authority, Catalog, Inspector, Replica };
enum class EESQLStorage : uint8 { Memory, Image, Durable };
enum class EESQLOpenMode : uint8 { ReadOnly, OpenExisting, Create };
enum class EESQLReportSource : uint8 { Project, Console };

namespace ESQL
{
	struct FReplicaRows;
	// Private adapter input. Cells are borrowed during execution. An asynchronous
	// load owns its projection until publication. Zero Shown denotes a key delete.
	struct FReplicaBatch
	{
		struct FRow
		{
			TConstArrayView<FESQLValue> Cells;
			uint64 Shown;
		};
		TArray<FRow> Rows;
		FString ReplacementTable;
		TSharedPtr<const FReplicaRows> ReplacementPrior;
		// For a complete rewrite of the same keys, these pinned preimages
		// correspond to the following bound inserts in statement order.
		TArray<const TArray<FESQLValue>*> MatchedRows;
		// For an unobserved single-table rewrite the stream may prove every
		// key and change in order without gathering individual preimages.
		int32 OrderedRewriteRows = 0;
		int32 NumMatched() const { return OrderedRewriteRows ? OrderedRewriteRows : MatchedRows.Num(); }
	};

	// A worker pins the last published tables without borrowing the session or
	// copying its rows. A sparse commit only detaches the buckets it changes.
	struct FReplicaRows
	{
		using FBucket = TMap<FESQLKey, TArray<FESQLValue>>;
		static constexpr int32 BucketCount = 64; // The fewest. Always walk Buckets itself.
		static int32 BucketForHash(uint32 Hash, int32 Total = BucketCount)
		{
			// Keep the low bits available for the map inside the bucket. One more
			// bucket takes its rows from a single other one, which Split relies on.
			// The index modulo BucketCount never changes. Host streams rely on that.
			const int32 Round = 1 << FMath::FloorLog2(Total);
			const int32 Index = int32((Hash * 2654435769u) >> 16) & (2 * Round - 1);
			return Index < Total ? Index : Index - Round;
		}
		static int32 BucketFor(const FESQLKey& Key, int32 Total = BucketCount) { return BucketForHash(GetTypeHash(Key), Total); }

		// The first change of a pinned bucket copies all of its rows. A larger
		// table gets more buckets, so one changed row never copies many others.
		// Far smaller buckets would slow down the workers that walk every row.
		static constexpr int32 MaxBucketRows = 32, MaxBuckets = 4096;
		explicit FReplicaRows(int32 Rows = 0) { Buckets.SetNum(FMath::Clamp(2 * Rows / MaxBucketRows, BucketCount, MaxBuckets)); }
		bool IsCrowded(int32 Rows) const { return Rows > Buckets.Num() * MaxBucketRows && Buckets.Num() < MaxBuckets; }
		/** Add one bucket. A growing table never moves more than one bucket at a time. */
		void Split();
		int32 IndexOf(uint32 Hash) const { return BucketForHash(Hash, Buckets.Num()); }
		const TArray<FESQLValue>* Find(const FESQLKey& Key) const
		{
			const uint32 Hash = GetTypeHash(Key);
			const auto& Bucket = Buckets[IndexOf(Hash)];
			return Bucket ? Bucket->FindByHash(Hash, Key) : nullptr;
		}
		TArray<TSharedPtr<const FBucket>> Buckets;
		/** Every change of a resident bucket takes the next number in the process, and the table keeps the newest. A
		 * reader compares numbers instead of keeping an older pin. A split leaves both halves the same number, so
		 * always compare all buckets that share an index modulo BucketCount. A table without a number, such as a
		 * replica, has none for its buckets either. */
		TArray<uint64> Versions;
		uint64 Version = 0;
		int32 Count = 0;
	};

	// Map slots stay stable for the lifetime of the pinned image. A bit per
	// slot lets the diff and the SQLite scan reuse its existing key index.
	class FReplicaMatches
	{
	public:
		template <typename Predicate>
		bool MarkIf(const FReplicaRows& Prior, const FESQLKey& Key, Predicate Accept)
		{
			const uint32 Hash = GetTypeHash(Key);
			const int32 Index = Prior.IndexOf(Hash);
			const auto& Bucket = Prior.Buckets[Index];
			if (!Bucket) return false;
			if (Matched.IsEmpty()) Matched.SetNum(Prior.Buckets.Num());
			const auto Id = Bucket->FindIdByHash(Hash, Key);
			if (!Id.IsValidId() || !Accept(Bucket->Get(Id).Value)) return false;
			auto& Bits = Matched[Index];
			if (!Bits.Num()) Bits.Init(false, Bucket->GetMaxIndex());
			if (!Bits[Id.AsInteger()])
			{
				Bits[Id.AsInteger()] = true;
				++Count;
			}
			return true;
		}

		int32 Num() const { return Count; }

		template <typename Visitor>
		void ForEachMissing(const FReplicaRows& Prior, Visitor Visit) const
		{
			if (Count == Prior.Count) return;
			for (int32 I = 0; I < Prior.Buckets.Num(); ++I)
			{
				const auto& Bucket = Prior.Buckets[I];
				if (!Bucket) continue;
				const auto* Bits = Matched.IsEmpty() || !Matched[I].Num() ? nullptr : &Matched[I];
				for (auto It = Bucket->CreateConstIterator(); It; ++It)
					if (!Bits || !(*Bits)[It.GetId().AsInteger()]) Visit(It.Key(), It.Value());
			}
		}

	private:
		TArray<TBitArray<>> Matched;
		int32 Count = 0;
	};
	using FReplicaView = TMap<FString, TSharedPtr<const FReplicaRows>>;
	using FBuildReplica = TFunction<bool(const FReplicaView&, FESQLCommand&, TArray<FReplicaBatch>&, bool bUnobserved)>;
}

struct EXTENDEDSQL_API FESQLResidentSpec
{
	FString Table;
	TArray<FString> Lists;
	bool bCatalog = false;
};

struct FESQLTableImage
{
	FString Table;
	TArray<FString> Columns, Keys;
	TArray<TArray<FESQLValue>> Rows;
};

/** Immutable publication shared by all viewers. Only the game thread acquires
 * buckets from the live store. Workers may keep them after the session closes. */
struct FESQLResidentCut
{
	TArray<FESQLTableImage> Images;
	ESQL::FReplicaView Pinned;
};

/** Empty Before denotes insertion. Empty After denotes removal from the watched selection. */
struct EXTENDEDSQL_API FESQLDelta
{
	FString Table;
	TArray<FESQLValue> Key, Before, After;
	uint64 Mask = 0;
};

namespace ESQL
{
	/** Keep the wire and resident budgets identical, including copied keys and secondary list entries. */
	FORCEINLINE int64 RowCost(TConstArrayView<FESQLValue> Row, int32 NumKeys, int32 NumLists)
	{
		int64 Payload = 0;
		for (const auto& Value : Row) Payload += (Value.TextValue.Len() + 1LL) * sizeof(TCHAR) + Value.BlobValue.Num();
		// Reserve room for the map, set and allocator slack even when rows share a bucket.
		const int64 KeyBytes = NumKeys * int64(sizeof(FESQLValue)) + Payload;
		return 128 + Row.Num() * int64(sizeof(FESQLValue)) + Payload + KeyBytes +
			NumLists * (320 + KeyBytes + sizeof(FESQLValue) + Payload);
	}
}

/** Conservative row charge includes copied keys and secondary list entries. */
EXTENDEDSQL_API int64 ESQLResidentCost(const TArray<FESQLValue>& Row, int32 NumKeys, int32 NumLists);
EXTENDEDSQL_API uint64 ESQLChangedColumns(const TArray<FESQLValue>& Before, const TArray<FESQLValue>& After);

/** One resolved connection in a format-1 profile. Paths are explicit, never inferred from the current map. */
struct EXTENDEDSQL_API FESQLProfile
{
	FString Id;
	int32 Format = 1;
	EESQLRole Role = EESQLRole::Authority;
	EESQLStorage Storage = EESQLStorage::Memory;
	EESQLOpenMode OpenMode = EESQLOpenMode::Create;
	FString Path;
	FString CatalogPath;
	/** Optional standalone snapshot to copy into a fresh, writable memory world. */
	FString SnapshotPath;
	/** Require a managed identity and persist the group revision in the same transaction. */
	bool bManagedWorld = false;
	/** Zero leaves the version decision to the caller. A positive value requires an exact managed release. */
	int32 RequiredWorldVersion = 0;
	/** Trusted project DDL. Only for a newly created database. */
	FString InitialSchema;
	FESQLLimits Limits;
	int32 MaxImageMB = 64;
	TArray<FESQLResidentSpec> Resident;
	int64 MaxResidentBytes = 32 * 1024 * 1024;
	/** Additional authority tables with row notifications but no in-memory copy. */
	TArray<FString> Tracked;
	/** Standalone database to copy into main before InitialSchema. New unmanaged authority memory worlds only. */
	FString InitialImagePath;

	FESQLResult Validate() const;
	/** Game-thread preflight. Validates the profile and backend without reading a catalog or opening a database. */
	FESQLResult CheckSupport() const;
	/** A packaged catalog can be read through UFS. Native saves, managed worlds and inspectors need the file backend. */
	bool RequiresNativeFiles() const;
	/** Resolve a named database from a project profile. The caller supplies paths, role and open intent. */
	static FESQLResult FromJson(const FString& Json, const FString& Database, FESQLProfile& InOutProfile);
};

/** The session is game-thread owned. Load and shutdown are barriers. Work submitted during play is asynchronous. */
class EXTENDEDSQL_API FESQLSession final : public TSharedFromThis<FESQLSession>
{
public:
	using FCallback = TFunction<void(FESQLResult)>;
	static FESQLResult Open(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out);
	~FESQLSession();
	FESQLSession(const FESQLSession&) = delete;
	FESQLSession& operator=(const FESQLSession&) = delete;

	/** A zero ticket means immediate refusal. Other callbacks run at Update or Close. */
	int64 Read(FESQLStatement Statement, FCallback Callback);
	/** Inspect successful rows on the session worker before delivery. The projector runs on
	 * detached data only, without a connection or game objects. The final callback receives
	 * status and costs on the game thread. Consume the projection only on final success. */
	int64 ReadProjected(FESQLStatement Statement, TFunction<void(const FESQLResult&)> Project, FCallback Callback);
	/** One authority ticket. Read and prepare a guarded command on the serial worker, then
	 * execute it before the next request. Prepare only uses detached rows. Returning false
	 * skips the write and delivers the read status and costs without rows. Returning true
	 * delivers the normal Write result. No cancellation after work starts. */
	int64 WriteProjected(FESQLStatement Query, TFunction<bool(const FESQLResult&, FESQLCommand&)> Prepare, FCallback Callback);
	int64 Write(FESQLCommand Command, FCallback Callback);
	/** Register trusted SQL and its contract during loading while the queue is empty. */
	FESQLResult LoadContract(const FString& Sql, const FString& ContractJson);
	bool DescribeContract(const FString& Name, FESQLContractInfo& Out) const;
	/** Bind a registered query as a checked execution inside a caller-owned command. */
	FESQLResult BindPrecondition(FESQLPrecondition Rule, FESQLStatement& Out) const;
	int64 ReadNamed(const FString& Name, TMap<FString, FESQLValue> Inputs, FCallback Callback);
	/** Hits may answer inline (ticket zero). Other tickets, including negative ones, are cancellable. */
	int64 ReadCached(const FString& Name, TMap<FString, FESQLValue> Inputs, FESQLQueryCacheOptions Options, FCallback Callback);
	bool ConfigureCaches(int32 StatementCapacity, int32 ResultCapacity = 64, int64 ResultByteLimit = 4194304);
	void ClearQueryCache();
	FESQLCacheStats GetCacheStats() const;
	bool GetQueryDependencies(const FString& Name, FESQLDependencies& Dependencies) const;
	/** Soft time budget between whole publications. Close and suspend always drain. */
	bool SetDeliveryBudget(int32 MaxGroupsPerUpdate, double MaxMilliseconds = 0.0);
	int64 WriteNamed(const FString& Name, TMap<FString, FESQLValue> Inputs, FCallback Callback);
	/** Bind every call before submission. One savepoint, revision and terminal result for the entire batch. */
	FESQLResult BindBatch(TArray<FESQLNamedCommand> Calls, FESQLCommand& Out) const;
	int64 WriteBatch(TArray<FESQLNamedCommand> Calls, FCallback Callback);
	int64 PatchJSON(const FString& Table, const FESQLKey& Key, const FString& Column, FString Patch, FCallback Callback);
	void SetProfiling(bool bEnabled);
	FESQLTraceSample GetTraceSample() const;
	/** Synchronous, budgeted read of a memory or image session at the published revision. */
	FESQLResult ReadFrame(const FString& Name, TMap<FString, FESQLValue> Inputs = {}) const;

	/** Borrowed native views expire at the next Update or Close. No SQL is executed. */
	const TArray<FESQLValue>* FindRow(const FString& Table, const FESQLKey& Key) const;
	const TArray<FString>* ResidentColumns(const FString& Table) const;
	bool HasResidentKey(const FString& Table, const TArray<FString>& Key, bool bRequireWritable = false) const;
	/** Copy the named resident tables at one published cut. No worker access or SQL. The order of the rows depends on
	 * their keys alone. */
	bool CaptureResidents(const TArray<FString>& Tables, TArray<FESQLTableImage>& Images) const;
	/** Pin one view of the selected tables without copying row data. */
	TSharedPtr<const FESQLResidentCut> PinResidents(const TArray<FString>& Tables) const;
	bool ListKeys(const FString& Table, const FString& Column, const FESQLValue& Value, TArray<FESQLKey>& Out) const;
	int64 GetRevision() const;
	/** The host advances a nondecreasing world clock in microseconds on the game thread.
	 * Each queued statement sees the time at submission. Managed commits persist it. */
	bool SetWorldTimeUs(int64 Microseconds);
	int64 GetWorldTimeUs() const;
	int64 ResidentBytes() const;

	/** One net change per key and one call per update. A time budget can split an update into several publications,
	 * each with its own call. Keep the handle to unsubscribe. */
	using FWatcher = TFunction<void(int64 Revision, TConstArrayView<FESQLDelta> Changes)>;
	int64 WatchAll(FWatcher Handler);
	int64 WatchTable(const FString& Table, FWatcher Handler);
	int64 WatchRow(const FString& Table, FESQLKey Key, FWatcher Handler);
	int64 WatchList(const FString& Table, const FString& Column, FESQLValue Value, FWatcher Handler);
	bool Unwatch(int64 Handle);
	/** Schema of any tracked or resident table, in delta order. */
	const TArray<FString>* ChangeColumns(const FString& Table) const;
	/** Opt in to a bounded in-memory history. Zero disables capture and clears previous values. */
	bool SetHistoryCapacity(int32 MaxEntries);
	int32 GetHistoryCapacity() const;
	int64 GetHistoryVersion() const;
	void ClearHistory();
	TArray<FESQLHistoryEntry> GetHistory(int32 MaxEntries = 100, const FString& Table = {}) const;
	FSimpleMulticastDelegate& OnUpdated();
	FSimpleMulticastDelegate& OnClosed();
	/** Copy committed pages into a new, standalone file between groups. Never overwrites a file. */
	int64 CopyTo(FString Destination, FCallback Callback);
	/** Authority only. Denied by default. The project checks the local caller and consent on every request. */
	using FReportPolicy = TFunction<bool(EESQLReportSource Source, bool bIncludeWorld)>;
	using FReportCallback = TFunction<void(FESQLResult, FString Directory)>;
	void SetReportPolicy(FReportPolicy Policy);
	/** Write redacted counters and recent failures under Saved. A world contains private data. */
	int64 Report(FReportCallback Callback, bool bIncludeWorld = false, EESQLReportSource Source = EESQLReportSource::Project);
	/** Game-thread collectors append to a single atomic command before copying, suspending or closing. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnCollect, FESQLCommand&);
	FOnCollect& OnCollect();
	using FSnapshotCallback = TFunction<void(FESQLResult, FESQLGeneration)>;
	int64 SaveSlot(FESQLSlot Slot, TOptional<FESQLActorSnapshot> Actors, FSnapshotCallback Callback);
	/** Serialize a trusted SaveGame on the game thread and commit it with this collection's SQL snapshot. */
	int64 SaveGameSlot(FESQLSlot Slot, USaveGame* Game, FSnapshotCallback Callback);
	/** Drain accepted work, collect and checkpoint before returning to the platform. */
	FESQLResult Suspend(double TimeoutSeconds = 5.0);
	const FString& GetWorldId() const;
	/** Managed request epoch loaded at open, or zero for an unmanaged session. */
	int64 GetWorldEpoch() const;
	bool IsManagedAuthority() const;
	/** True if an immutable catalog is attached. Its tables are read as catalog.<table>. */
	bool HasCatalog() const;
	bool CanSwitchSave() const;
	bool IsDurableAuthority() const;
	bool Cancel(int64 Ticket);
	void Update();
	FESQLResult Close();
	bool IsOpen() const;
	int32 NumPending() const;
	/** The queue depth of the profile. A request that finds this many pending is refused as busy. */
	int32 MaxPending() const;
	/** Immutable session limits for producers that must read back their own committed state. */
	FESQLLimits GetLimits() const;
	const FString& GetId() const;

	/** Weak game-instance subsystem for local notifications. Standalone sessions have no owner. */
	TWeakObjectPtr<const UObject> GetMessageContext() const { check(IsInGameThread()); return MessageContext; }

private:
	TWeakObjectPtr<const UObject> MessageContext;
	friend class UESQLFrameWriter;
	friend class UESQLSubsystem;
#if ESQL_WITH_PLATFORM_SAVES
	friend struct FESQLPlatformOperation;
	// Only a privately validated and rebuilt memory world may bypass the native managed profile gate.
	static FESQLResult OpenInternal(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out, ESQL::FConnection* Prepared);
	using FPlatformCapture = TFunction<void(FESQLResult, TArray<uint8>, TArray<uint8>)>;
	void CapturePlatform(int32 MaxBytes, const FESQLWorldPlan& Plan, USaveGame* Game, FPlatformCapture Callback);
#endif
	/** Loading barrier for an idle candidate that nobody plays yet. */
	bool CheckForeignKeys();
	/** Closed, and the last callback has returned. IsOpen turns false before the remaining ones run. */
	bool HasEnded() const;
	int64 SubmitBatch(TArray<FESQLNamedCommand> Calls, FCallback Callback, bool bFrameGroup);
	bool ConnectFrameWriter(UESQLFrameWriter* Writer);
	bool FlushFrameWrites();
	// Only the optional typed replica adapter can publish to this read-only memory role.
	friend class FESQLReplica;
	friend class FExtendedSQLNetModule;
	friend class FExtendedSQLModule;
	friend class FESQLHostStream;
	static void LaunchStreamTask(TUniqueFunction<void()> Work, bool bInteractive = false);
	static void DrainReplicaLoads();
	bool BeginReplicaApply(ESQL::FBuildReplica Build);
	bool FinishReplicaApply(double& WorkerUs, TFunctionRef<void()> TakeProjection);
	FESQLResult RunFrameQuery(const FString& Name, TMap<FString, FESQLValue>& Inputs) const;
	bool CanApplyReplica() const;
	/** Refuse new reads as Busy while the returned token lives, so queued ones drain and a received cut can start. */
	TSharedPtr<uint8> HoldReplicaReads();
	ESQL::FReplicaView ReplicaView() const;
	bool ApplyReplica(const FESQLCommand& Command, TConstArrayView<ESQL::FReplicaBatch> Batches);
#if WITH_EDITOR
	friend class FESQLPIE;
#endif
	struct FImpl;
	explicit FESQLSession(const FESQLProfile& Profile);
	TUniquePtr<FImpl> Impl;
};
