// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLReplica.h"

#include "ESQLFormat.h"
#include "ESQLWireBuffer.h"

namespace ESQL::Replica
{
	constexpr int32 MaxStatements = 256;
	constexpr int32 MaxBindings = 900;

	// Every cut that the stream admits has to fit. Its rows fill at most 157 inserts. Each table can add
	// a delete and a partial insert, and only the compiled policy decides how many tables there are.
	static int32 StatementBudget(const FESQLPolicy& Policy) { return MaxStatements + 2 * Policy.Columns.Num(); }

	// A narrower VALUES list can be compiled once and reset for every
	// group. Keep at least 32 rows per execution and never consume more
	// than the statement allowance left after accounting for other work.
	static constexpr int32 InsertRowsPerStep(int32 Rows, int32 Limit, int32 SpareSteps)
	{
		if (Rows < 64 || Limit <= 32) return Limit;
		const int32 Executions = (Rows + Limit - 1) / Limit + SpareSteps;
		const int32 Minimum = (Rows + Executions - 1) / Executions;
		for (int32 Size = Minimum < 32 ? 32 : Minimum; Size < Limit && Size < Rows; ++Size)
			if (Rows % Size == 0) return Size;
		return Limit;
	}

	static_assert(InsertRowsPerStep(256, 225, 0) == 128);
	static_assert(InsertRowsPerStep(256, 225, MaxStatements - 3) == 32);
	static_assert(InsertRowsPerStep(8192, 225, MaxStatements - 38) == 64);
	static_assert(InsertRowsPerStep(8192, 225, 0) == 225);
	static_assert(InsertRowsPerStep(257, 225, 32) == 225);

	// Borrow keys for the lifetime of Apply only. Use SQLite's numeric identity semantics
	// even when a duplicate would otherwise disappear as an unchanged row.
	struct FKeyRef
	{
		const FESQLKey* Key;
		bool operator==(const FKeyRef& Other) const { return *Key == *Other.Key; }
		friend uint32 GetTypeHash(const FKeyRef& Ref) { return ::GetTypeHash(*Ref.Key); }
	};

	static bool Unchanged(const TArray<FESQLValue>& Stored, const FESQLProjectedRow& Row)
	{
		if (Stored.Num() != Row.Values.Num() + 1 || Stored.Last().Type != EESQLType::Integer ||
			Stored.Last().IntegerValue != int64(Row.Shown)) return false;
		// Keys usually occupy the leading columns, and have already been
		// matched. Try the trailing payload first, still comparing every
		// storage class when a row appears unchanged.
		for (int32 I = Row.Values.Num() - 1; I >= 0; --I)
			if (!(Stored[I] == Row.Values[I])) return false;
		return true;
	}

	// Full chunks share one prepared SQL shape. The tail, if any, has its own shape.
	static void AppendBatches(FESQLCommand& Command, TArray<FReplicaBatch>& Batches, const FString& Prefix,
		int32 Width, int32 Rows, int32 PerStep, bool bDelete, TFunctionRef<FReplicaBatch::FRow(int32)> GetRow)
	{
		FString Tuple = TEXT("(?");
		for (int32 I = 1; I < Width; ++I) Tuple += TEXT(",?");
		Tuple += TEXT(")");
		for (int32 Start = 0; Start < Rows;)
		{
			const int32 Count = FMath::Min(Rows - Start, PerStep);
			const int32 Total = (Rows - Start) / Count * Count;
			auto& Statement = Command.Statements.AddDefaulted_GetRef();
			Statement.ExpectedChanges = Count;
			Statement.Sql = Prefix;
			for (int32 I = 0; I < Count; ++I)
			{
				if (I) Statement.Sql += TEXT(",");
				Statement.Sql += Tuple;
			}
			if (bDelete) Statement.Sql += TEXT(")");
			auto& Batch = Batches.AddDefaulted_GetRef();
			Batch.Rows.Reserve(Total);
			for (int32 I = 0; I < Total; ++I) Batch.Rows.Add(GetRow(Start + I));
			Start += Total;
		}
	}
}

FESQLResult FESQLReplica::Open(TSharedRef<const FESQLPolicy> Policy, const FString& CatalogPath)
{
	if (Local || Policy->Fingerprint.IsEmpty() || Policy->GuestSchema.IsEmpty())
		return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Expected a new replica and compiled policy."));
	FESQLProfile Profile;
	Profile.Id = TEXT("replica");
	Profile.Role = EESQLRole::Replica;
	Profile.InitialSchema = Policy->GuestSchema;
	Profile.CatalogPath = CatalogPath;
	Profile.Limits.MaxStatements = ESQL::Replica::MaxStatements;
	Profile.Limits.MaxCommandSteps = 2000000;
	// SQLite applies this limit to a whole row, and to its entry in the change journal. The stream
	// limits each value and the batch, so one row can be as large as a complete batch.
	Profile.Limits.MaxValueBytes = ESQL::Wire::MaxBody + 4096;
	for (const auto& Pair : Policy->Columns)
		Profile.Resident.Add(FESQLResidentSpec{Pair.Key, {}, false});
	auto Result = FESQLSession::Open(Profile, Local);
	// Pin the layout used to create this connection even if the caller later
	// recompiles the policy object. The immutable rules are shared.
	if (Result.IsSuccess()) Layout = MakeShared<FESQLPolicy>(*Policy);
	return Result;
}

void FESQLReplica::Reset()
{
	if (Local) Local->Close();
	Local.Reset();
	Incoming.Reset();
	WorkerUs = 0;
	Layout.Reset();
}

bool FESQLReplica::CanLoadInitial() const
{
	return CanApply() && Local->GetRevision() == 0 && Local->ResidentBytes() == 0;
}

bool FESQLReplica::BeginInitial(TFunction<bool(FESQLProjection&)> Decode)
{
	return CanLoadInitial() && BeginApply(MoveTemp(Decode));
}

bool FESQLReplica::BeginApply(TFunction<bool(FESQLProjection&)> Decode)
{
	if (!Decode) return false;
	return Submit([Decode = MoveTemp(Decode)](FESQLProjection& Rows, bool*) { return Decode(Rows); }, false);
}

TFunction<FESQLProjection()> FESQLReplica::PrepareSlots(TSharedPtr<const FESQLProjection> Prior)
{
	// Size only from the already validated local image. No incoming data,
	// visible cell contents or SQLite handles are shared with this job.
	// Admission is game-thread only. Include ready and retiring buffers.
	check(IsInGameThread());
	static TAtomic<int32> Pending{0};
	if (Pending.Load() >= 2) return {};
	++Pending;
	struct FSlots
	{
		FESQLProjection Rows;
		TAtomic<bool> Ready{false};
		TAtomic<bool> Claimed{false};
		~FSlots()
		{
			// A disconnect can abandon a completed reservation on the owner thread.
			if (IsInGameThread() && !Rows.IsEmpty())
			{
				FESQLSession::LaunchStreamTask([Discard = MoveTemp(Rows)]() mutable
				{
					Discard.Empty();
					--Pending;
				});
				return;
			}
			Rows.Empty();
			--Pending;
		}
	};
	auto Slots = MakeShared<FSlots>();
	FESQLSession::LaunchStreamTask([Slots, Prior = MoveTemp(Prior)]()
	{
		if (IsInGameThread() || Slots.IsUnique() || Slots->Claimed.Load()) return;
		Slots->Rows.Reserve(Prior->Num());
		for (const auto& Row : *Prior)
		{
			// A burst may finish before we do. Stop allocating as soon as
			// the decoder has taken the ordinary path or the stream is gone.
			if ((Slots->Rows.Num() & 63) == 0 && (Slots->Claimed.Load() || Slots.IsUnique()))
			{
				Slots->Rows.Empty();
				return;
			}
			auto& Slot = Slots->Rows.AddDefaulted_GetRef();
			Slot.Table.Reserve(Row.Table.Len());
			Slot.Key.Parts.Reserve(Row.Key.Parts.Num());
			Slot.Values.Reserve(Row.Values.Num());
		}
		Slots->Ready.Store(true);
	}, true);
	// Never delay the SQL worker if the final fragment arrived first. A
	// copied stream may consume the reservation at most once.
	return [Slots]()
	{
		if (!Slots->Claimed.Exchange(true) && Slots->Ready.Load()) return MoveTemp(Slots->Rows);
		return FESQLProjection{};
	};
}

bool FESQLReplica::BeginStreamApply(FDecode Decode)
{
	// Only the stream decoder has enforced one operation per typed identity.
	return Submit(MoveTemp(Decode), true);
}

bool FESQLReplica::Submit(FDecode Decode, bool bCheckedIdentities)
{
	if (!Decode || !CanApply()) return false;
	WorkerUs = 0;
	auto Rows = MakeShared<FESQLProjection>();
	Incoming = Rows;
	if (Local->BeginReplicaApply([Decode = MoveTemp(Decode), Policy = Layout, Rows, bCheckedIdentities]
		(const ESQL::FReplicaView& Prior, FESQLCommand& Command, TArray<ESQL::FReplicaBatch>& Batches, bool bUnobserved)
	{
		bool bOrderedRewrite = false;
		const bool bCheckRewrite = bCheckedIdentities && bUnobserved && Policy->Columns.Num() == 1;
		if (Decode(*Rows, bCheckRewrite ? &bOrderedRewrite : nullptr) &&
			Build(*Policy, Prior, *Rows, Command, Batches, bCheckedIdentities, bOrderedRewrite)) return true;
		Rows->Empty();
		return false;
	})) return true;
	Incoming.Reset();
	return false;
}

bool FESQLReplica::FinishInitial(FESQLProjection& Out, bool& bSuccess)
{
	TSharedPtr<FESQLProjection> Completed;
	if (!FinishApply(Completed, bSuccess)) return false;
	if (bSuccess) Out = MoveTemp(*Completed);
	return true;
}

bool FESQLReplica::FinishApply(TSharedPtr<FESQLProjection>& Out, bool& bSuccess)
{
	bSuccess = false;
	if (!Local || !Incoming.IsValid()) return true;
	const auto SessionBefore = Local;
	if (!SessionBefore->FinishReplicaApply(WorkerUs, [Expected = Incoming, &Out, &bSuccess]
	{
		if (auto Rows = Expected.Pin())
		{
			Out = MoveTemp(Rows);
			bSuccess = true;
		}
	})) return false;
	if (SessionBefore == Local) Incoming.Reset();
	return true;
}

bool FESQLReplica::Apply(const FESQLProjection& Rows)
{
	if (!CanApply()) return false;
	FESQLCommand Command;
	TArray<ESQL::FReplicaBatch> Batches;
	return Build(*Layout, Local->ReplicaView(), Rows, Command, Batches) &&
		(Command.Statements.IsEmpty() || Local->ApplyReplica(Command, Batches));
}

bool FESQLReplica::Build(const FESQLPolicy& Policy, const ESQL::FReplicaView& PriorView,
	const FESQLProjection& Rows, FESQLCommand& Command, TArray<ESQL::FReplicaBatch>& Batches,
	bool bCheckedIdentities, bool bOrderedRewrite)
{
	using namespace ESQL::Replica;
	if (Rows.Num() > 16384) return false;
	int32 Steps = 0;
	TMap<FString, TArray<const FESQLProjectedRow*>> Tables;
	bool bExactStorage = true;
	if (!Policy.GroupGuestRows(Rows, Tables, bExactStorage)) return false;
	const bool bGenerated = Rows.Num() >= 64 && Policy.HasGeneratedGuestSchema();
	// The resident image reflects the last committed transaction. Diff against it directly
	// so a sparse update never has to copy or rewrite the complete replica.
	for (const auto& Pair : Policy.Columns)
	{
		const auto Current = PriorView.FindRef(Pair.Key);
		const auto* Keys = Policy.Keys.Find(Pair.Key);
		if (!Current || !ESQL::Format::ValidName(Pair.Key) || !Keys || Keys->IsEmpty() ||
			Keys->Num() > Pair.Value.Num() || Pair.Value.Num() > 63) return false;
		const auto& Proposed = Tables.FindOrAdd(Pair.Key);
		TSet<FKeyRef> Seen;
		if (!bCheckedIdentities) Seen.Reserve(Proposed.Num());
		ESQL::FReplicaMatches Retained;
		TArray<const FESQLProjectedRow*> Changed;
		// Only the validated wire path guarantees round-trippable cells and
		// unique keys. The generated STRICT schema has no project triggers.
		const bool bMatchAll = bGenerated && bExactStorage && bCheckedIdentities &&
			Current->Count >= MinMatchedRows && Current->Count == Proposed.Num();
		// The decoder checked every identity and changed payload against the
		// published stream for this revision. Otherwise use the indexed diff.
		const bool bRewrite = bMatchAll && bOrderedRewrite && Policy.Columns.Num() == 1 && Proposed.Num() == Rows.Num();
		TArray<const TArray<FESQLValue>*> Matched;
		if (!bRewrite && bMatchAll) Matched.Reserve(Proposed.Num());
		if (!bRewrite && Current->Count) Changed.Reserve(Proposed.Num());
		for (int32 I = 0; !bRewrite && I < Proposed.Num(); ++I)
		{
			const auto* Row = Proposed[I];
			if (!bCheckedIdentities)
			{
				bool bDuplicate;
				Seen.Add(FKeyRef{&Row->Key}, &bDuplicate);
				if (bDuplicate) return false;
			}
			if (Current->Count && !Retained.MarkIf(*Current, Row->Key,
				[&](const auto& Stored)
				{
					if (bMatchAll) Matched.Add(&Stored);
					return Unchanged(Stored, *Row);
				})) Changed.Add(Row);
		}
		const int32 NumRemove = Current->Count - Retained.Num();
		const int32 NumWrite = Proposed.Num() - Retained.Num();
		if (!NumRemove && !NumWrite) continue;

		// Chunk the key deletes and bound inserts inside a single savepoint. For dense
		// changes keep the original replacement path when it needs fewer statements.
		const int32 PerDelete = MaxBindings / Keys->Num();
		const int32 PerInsert = MaxBindings / (Pair.Value.Num() + 1);
		const int32 Sparse = FMath::DivideAndRoundUp(NumRemove, PerDelete) + FMath::DivideAndRoundUp(NumWrite, PerInsert);
		const int32 Full = 1 + FMath::DivideAndRoundUp(Proposed.Num(), PerInsert);
		// An edited row is deleted, inserted and journaled twice, which costs as much as six plain inserts, even with
		// several indexes. Swapping a table's journals out and back in costs about as much as 128 of them, and one more
		// for each table in the temporary schema that SQLite searches for the triggers.
		const bool bDense = bGenerated && 3 * (NumRemove + NumWrite) > Proposed.Num() + 128 + Policy.Columns.Num();
		const bool bReplace = Current->Count && (!Retained.Num() || Sparse > Full || bDense);
		Steps += bReplace ? Full : Sparse;
		if (Steps > StatementBudget(Policy)) return false;

		// Only the compiled local schema supplies identifiers. Incoming values are always bound.
		const FString Table = TEXT("\"") + Pair.Key + TEXT("\"");
		if (bReplace)
		{
			auto& Delete = Command.Statements.AddDefaulted_GetRef();
			Delete.Sql = TEXT("DELETE FROM ") + Table;
			Delete.ExpectedChanges = Current->Count;
			auto& Batch = Batches.AddDefaulted_GetRef();
			// Large rewrites can compare the final stored table with the immutable
			// resident image instead of journaling every delete and insert.
			if (bDense || Current->Count >= MinMatchedRows)
			{
				Batch.ReplacementTable = Pair.Key;
				Batch.ReplacementPrior = Current;
				if (bRewrite) Batch.OrderedRewriteRows = Proposed.Num();
				else if (bMatchAll && Matched.Num() == Proposed.Num())
					Batch.MatchedRows = MoveTemp(Matched);
			}
		}
		else if (NumRemove)
		{
			TArray<const FESQLKey*> Remove;
			Remove.Reserve(NumRemove);
			Retained.ForEachMissing(*Current, [&](const FESQLKey& Key, const auto&){ Remove.Add(&Key); });
			TArray<FString> Names;
			for (const auto& Key : *Keys)
			{
				if (!ESQL::Format::ValidName(Key)) return false;
				Names.Add(TEXT("\"") + Key + TEXT("\""));
			}
			const FString Prefix = TEXT("DELETE FROM ") + Table + TEXT(" WHERE (") + FString::Join(Names, TEXT(",")) + TEXT(") IN (VALUES ");
			AppendBatches(Command, Batches, Prefix, Keys->Num(), Remove.Num(), PerDelete, true,
				[&](int32 I) { return ESQL::FReplicaBatch::FRow{Remove[I]->Parts, 0}; });
		}
		const auto& Write = bReplace || !Current->Count ? Proposed : Changed;
		// Only spend spare executions if the entire transaction is known.
		// Modified schemas keep the original statement boundaries for triggers.
		const int32 Spare = Policy.Columns.Num() == 1 ? MaxStatements - Steps : 0;
		const int32 Chunk = bGenerated ? InsertRowsPerStep(Write.Num(), PerInsert, Spare) : PerInsert;
		AppendBatches(Command, Batches, TEXT("INSERT INTO ") + Table + TEXT(" VALUES "),
			Pair.Value.Num() + 1, Write.Num(), Chunk, false,
			[&](int32 I) { return ESQL::FReplicaBatch::FRow{Write[I]->Values, Write[I]->Shown}; });
	}
	return true;
}
