// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLResident.h"

#include "Misc/Crc.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

bool operator==(const FESQLValue& A, const FESQLValue& B)
{
	if (A.Type != B.Type) return false;
	switch (A.Type)
	{
	case EESQLType::Integer: return A.IntegerValue == B.IntegerValue;
	case EESQLType::Real: return A.RealValue == B.RealValue;
	case EESQLType::Text: return A.TextValue.Equals(B.TextValue, ESearchCase::CaseSensitive);
	case EESQLType::Blob: return A.BlobValue == B.BlobValue;
	default: return true;
	}
}

namespace ESQL::Resident
{
	// SQLite compares a numeric key across storage classes. Do not round a large integer to compare it.
	static int32 CompareInteger(int64 Integer, double Real)
	{
		// A caller can construct a key from a Blueprint value before SQL validates it.
		if (FMath::IsNaN(Real) || Real >= 9223372036854775808.0) return -1;
		if (Real < -9223372036854775808.0) return 1;
		const int64 Whole = static_cast<int64>(Real);
		if (Integer != Whole) return Integer < Whole ? -1 : 1;
		const double Approx = static_cast<double>(Integer);
		return Approx == Real ? 0 : Approx < Real ? -1 : 1;
	}

	// SQLite's UTF-8 BINARY order matches Unicode scalar order. UTF-32 already has
	// that order. In UTF-16 a surrogate pair must sort after every BMP character.
	static int32 CompareText(const FString& A, const FString& B)
	{
		static_assert(sizeof(TCHAR) == 2 || sizeof(TCHAR) == 4, "Expected UTF-16 or UTF-32");
		const auto Rank = [](uint32 Unit)
		{
			if constexpr (sizeof(TCHAR) == 4) return Unit;
			else return Unit >= 0xE000 ? Unit - 0x800 : Unit >= 0xD800 ? Unit + 0x2000 : Unit;
		};
		const TCHAR* Left = *A;
		const TCHAR* Right = *B;
		for (int32 I = 0; I < FMath::Min(A.Len(), B.Len()); ++I)
			if (Left[I] != Right[I]) return Rank(Left[I]) < Rank(Right[I]) ? -1 : 1;
		return A.Len() - B.Len();
	}

	int32 Compare(const FESQLValue& A, const FESQLValue& B)
	{
		if (A.Type == EESQLType::Integer && B.Type == EESQLType::Real) return CompareInteger(A.IntegerValue, B.RealValue);
		if (B.Type == EESQLType::Integer && A.Type == EESQLType::Real) return -CompareInteger(B.IntegerValue, A.RealValue);
		if (A.Type != B.Type) return A.Type < B.Type ? -1 : 1;
		if (A == B) return 0;
		if (A.Type == EESQLType::Integer) return A.IntegerValue < B.IntegerValue ? -1 : 1;
		if (A.Type == EESQLType::Real) return A.RealValue < B.RealValue ? -1 : 1;
		if (A.Type == EESQLType::Text) return CompareText(A.TextValue, B.TextValue);
		const int32 Length = FMath::Min(A.BlobValue.Num(), B.BlobValue.Num());
		const int32 Order = Length ? FMemory::Memcmp(A.BlobValue.GetData(), B.BlobValue.GetData(), Length) : 0;
		return Order ? Order : A.BlobValue.Num() - B.BlobValue.Num();
	}

	static bool EqualParts(const TArray<FESQLValue>& A, const TArray<FESQLValue>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (int32 I = 0; I < A.Num(); ++I)
			if (Compare(A[I], B[I])) return false;
		return true;
	}

	static bool Less(const FESQLKey& A, const FESQLKey& B)
	{
		for (int32 I = 0; I < FMath::Min(A.Parts.Num(), B.Parts.Num()); ++I)
			if (const int32 Order = Compare(A.Parts[I], B.Parts[I])) return Order < 0;
		return A.Parts.Num() < B.Parts.Num();
	}
}

bool FESQLKey::operator==(const FESQLKey& Other) const
{
	return ESQL::Resident::EqualParts(Parts, Other.Parts);
}

static uint32 HashParts(TConstArrayView<FESQLValue> Parts)
{
	uint32 Hash = 0;
	for (const auto& V : Parts)
	{
		uint32 Part = 0;
		// Integral reals share their integer's identity. Hashing small integer IDs
		// through double left the low bits identical in power-of-two map buckets.
		if (V.Type == EESQLType::Integer) Part = GetTypeHash(V.IntegerValue);
		else if (V.Type == EESQLType::Real)
		{
			const double Number = V.RealValue;
			Part = Number >= -9223372036854775808.0 && Number < 9223372036854775808.0 &&
				static_cast<double>(static_cast<int64>(Number)) == Number
				? GetTypeHash(static_cast<int64>(Number)) : GetTypeHash(Number);
		}
		else if (V.Type == EESQLType::Text) Part = FCrc::MemCrc32(*V.TextValue, V.TextValue.Len() * sizeof(TCHAR));
		else if (V.Type == EESQLType::Blob && !V.BlobValue.IsEmpty()) Part = FCrc::MemCrc32(V.BlobValue.GetData(), V.BlobValue.Num());
		Hash = HashCombine(Hash, Part);
	}
	return Hash;
}

uint32 GetTypeHash(const FESQLKey& Key) { return HashParts(Key.Parts); }

uint64 ESQLChangedColumns(const TArray<FESQLValue>& Before, const TArray<FESQLValue>& After)
{
	// Zeros of either sign are equal, but SQLite stores the sign and returns it.
	const auto Signed = [](const FESQLValue& A, const FESQLValue& B)
	{
		return A.Type == EESQLType::Real && FMemory::Memcmp(&A.RealValue, &B.RealValue, sizeof(double)) != 0;
	};
	uint64 Mask = 0;
	for (int32 I = 0; I < FMath::Max(Before.Num(), After.Num()); ++I)
		if (!Before.IsValidIndex(I) || !After.IsValidIndex(I) || !(Before[I] == After[I]) || Signed(Before[I], After[I]))
			Mask |= (uint64(1) << FMath::Min(I, 63));
	return Mask;
}

int64 ESQLResidentCost(const TArray<FESQLValue>& Row, int32 NumKeys, int32 NumLists)
{
	return ESQL::RowCost(Row, NumKeys, NumLists);
}

void ESQL::FReplicaRows::Split()
{
	const int32 From = Buckets.Num() - (1 << FMath::FloorLog2(Buckets.Num()));
	const auto Full = Buckets[From];
	Buckets.AddDefaulted();
	// No row changes here. Both halves keep the number, so nobody visits them again for the split.
	if (Version) Versions.Add(CopyTemp(Versions[From]));
	if (!Full) return;
	// Pins may still read the old bucket.
	auto Stay = MakeShared<FBucket>(), Leave = MakeShared<FBucket>();
	for (const auto& Item : *Full)
	{
		const uint32 Hash = GetTypeHash(Item.Key);
		(IndexOf(Hash) == From ? Stay : Leave)->AddByHash(Hash, Item.Key, Item.Value);
	}
	Buckets[From] = Stay;
	Buckets.Last() = Leave;
}

namespace ESQL::Resident
{
	// Finds a list by the value inside a row, without building a key around a copy.
	struct FListValue
	{
		const FESQLValue& Value;
		uint32 Hash = HashParts(MakeArrayView(&Value, 1));
		friend bool operator==(const FESQLKey& Key, const FListValue& Other)
		{
			return Key.Parts.Num() == 1 && !Compare(Key.Parts[0], Other.Value);
		}
	};

	// Only the game thread writes to a store, but several sessions share the count.
	static uint64 LastVersion = 0;

	void FStore::Open(const TArray<FESQLResidentSpec>& Specs, TArray<FESQLTableImage>& Images, bool bReplica)
	{
		for (FESQLTableImage& Image : Images)
		{
			FTable& Table = Tables.Add(Image.Table);
			Table.Columns = MoveTemp(Image.Columns);
			Table.Keys = Image.Keys;
			const FESQLResidentSpec* Spec = Specs.FindByPredicate([&](const auto& S){return S.Table == Image.Table;});
			// A tracked-only table retains its layout for watchers, never the rows.
			if (!Spec) continue;
			Table.bResident = true;
			Table.bCatalog = Spec->bCatalog;
			for (const FString& Column : Spec->Lists)
				Table.Lists.Add(Column).Column = Table.Columns.IndexOfByKey(Column);
			for (const FString& Name : Image.Keys) Table.KeyFields.Add(Table.Columns.IndexOfByKey(Name));
			FReplicaEdit Writer;
			TSharedPtr<FReplicaRows> Seed;
			if (bReplica && Table.Lists.IsEmpty()) Seed = MakeShared<FReplicaRows>(Image.Rows.Num());
			else
			{
				Table.Rows = MakeShared<FReplicaRows>(Image.Rows.Num());
				Table.Rows->Versions.SetNumUninitialized(Table.Rows->Buckets.Num());
				for (auto& Version : Table.Rows->Versions) Table.Rows->Version = Version = ++LastVersion;
			}
			for (auto& Row : Image.Rows)
			{
				FESQLKey Key;
				for (int32 Index : Table.KeyFields) Key.Parts.Add(Row[Index]);
				if (Seed)
				{
					Bytes += ESQLResidentCost(Row, Key.Parts.Num(), 0);
					const uint32 Hash = GetTypeHash(Key);
					Writer.Edit(*Seed, Hash).AddByHash(Hash, MoveTemp(Key), MoveTemp(Row));
					++Seed->Count;
				}
				else Put(Table, MoveTemp(Key), MoveTemp(Row));
			}
			Table.Replica = MoveTemp(Seed);
		}
	}

	FReplicaRows::FBucket& FStore::Edit(FTable& Table, uint32 Hash)
	{
		// New readers acquire pins only on this thread. Once the last pin is
		// released, no worker can acquire another reference to these rows.
		if (!Table.Rows.IsUnique()) Table.Rows = MakeShared<FReplicaRows>(*Table.Rows);
		if (Table.Rows->IsCrowded(Table.Rows->Count + 1)) Table.Rows->Split();
		const int32 Index = Table.Rows->IndexOf(Hash);
		Table.Rows->Version = Table.Rows->Versions[Index] = ++LastVersion;
		auto& Bucket = Table.Rows->Buckets[Index];
		if (!Bucket) Bucket = MakeShared<FReplicaRows::FBucket>();
		else if (!Bucket.IsUnique()) Bucket = MakeShared<FReplicaRows::FBucket>(*Bucket);
		return const_cast<FReplicaRows::FBucket&>(*Bucket);
	}

	void FStore::Put(FTable& Table, FESQLKey Key, FRow Row)
	{
		const auto Charge = [&](const FRow& Values){ return ESQLResidentCost(Values, Table.Keys.Num(), Table.Lists.Num()); };
		const uint32 Hash = GetTypeHash(Key);
		auto& Rows = Edit(Table, Hash);
		FRow* Old = Rows.FindByHash(Hash, Key);
		if (Old) Bytes -= Charge(*Old);
		if (!Row.IsEmpty()) Bytes += Charge(Row);
		// The maps keep the key as it is stored. ANY can change its storage type without changing its identity.
		bool bKept = Old && !Row.IsEmpty();
		for (int32 I = 0; bKept && I < Table.KeyFields.Num(); ++I) bKept = (*Old)[Table.KeyFields[I]] == Row[Table.KeyFields[I]];
		for (auto& Pair : Table.Lists)
		{
			FList& List = Pair.Value;
			if (bKept && (*Old)[List.Column] == Row[List.Column]) continue;
			TOptional<FESQLKey> Entry;
			if (Old)
			{
				const FListValue From{(*Old)[List.Column]};
				auto* Bucket = List.Buckets.FindByHash(From.Hash, From);
				check(Bucket);
				const auto Id = Bucket->FindIdByHash(Hash, Key);
				if (bKept) Entry = MoveTemp((*Bucket)[Id]);
				Bucket->Remove(Id);
				if (Bucket->IsEmpty()) List.Buckets.RemoveByHash(From.Hash, From);
			}
			if (Row.IsEmpty()) continue;
			const FListValue To{Row[List.Column]};
			auto* Bucket = List.Buckets.FindByHash(To.Hash, To);
			if (!Bucket) Bucket = &List.Buckets.AddByHash(To.Hash, FESQLKey({To.Value}));
			Bucket->AddByHash(Hash, Entry ? MoveTemp(*Entry) : FESQLKey(Key));
		}
		if (bKept)
		{
			*Old = MoveTemp(Row);
			return;
		}
		Table.Rows->Count += int32(!Row.IsEmpty()) - int32(Old != nullptr);
		if (Old) Rows.RemoveByHash(Hash, Key);
		if (!Row.IsEmpty()) Rows.AddByHash(Hash, MoveTemp(Key), MoveTemp(Row));
	}

	const FRow* FStore::Find(const FString& Name, const FESQLKey& Key) const
	{
		const FTable* Table = Tables.Find(Name);
		const auto* Rows = Table ? Table->View() : nullptr;
		return Rows ? Rows->Find(Key) : nullptr;
	}

	FReplicaView FStore::Snapshot() const
	{
		FReplicaView Result;
		for (const auto& Pair : Tables)
			if (Pair.Value.Replica) Result.Add(Pair.Key, Pair.Value.Replica);
		return Result;
	}

	TSharedPtr<const FESQLResidentCut> FStore::Pin(const TArray<FString>& Names) const
	{
		auto Cut = MakeShared<FESQLResidentCut>();
		for (const auto& Name : Names)
		{
			const FTable* Table = Tables.Find(Name);
			if (!Table || !Table->bResident || Cut->Pinned.Contains(Name)) return nullptr;
			auto& Image = Cut->Images.AddDefaulted_GetRef();
			Image.Table = Name;
			Image.Columns = Table->Columns;
			Image.Keys = Table->Keys;
			if (Table->Replica) Cut->Pinned.Add(Name, Table->Replica);
			else Cut->Pinned.Add(Name, Table->Rows);
		}
		return Cut;
	}

	bool FStore::Capture(const TArray<FString>& Names, TArray<FESQLTableImage>& Images) const
	{
		Images.Reset();
		const auto Cut = Pin(Names);
		if (!Cut) return false;
		Images = Cut->Images;
		for (auto& Image : Images)
		{
			const auto& Rows = *Cut->Pinned.FindChecked(Image.Table);
			Image.Rows.Reserve(Rows.Count);
			// The slots of a bucket remember every row that came and went. A copy can be projected for a guest, so its
			// order must not tell about rows that the guest may not see. A split never changes an index modulo BucketCount.
			TArray<TPair<uint32, const TPair<FESQLKey, FRow>*>> Items;
			for (int32 Block = 0; Block < FReplicaRows::BucketCount; ++Block)
			{
				Items.Reset();
				for (int32 I = Block; I < Rows.Buckets.Num(); I += FReplicaRows::BucketCount)
					if (Rows.Buckets[I])
						for (const auto& Item : *Rows.Buckets[I]) Items.Emplace(GetTypeHash(Item.Key), &Item);
				Items.Sort([](const auto& A, const auto& B)
				{
					return A.Key != B.Key ? A.Key < B.Key : Less(A.Value->Key, B.Value->Key);
				});
				for (const auto& Item : Items) Image.Rows.Add(Item.Value->Value);
			}
		}
		return true;
	}

	const TArray<FString>* FStore::Columns(const FString& Name, bool bResidentOnly) const
	{
		const FTable* Table = Tables.Find(Name);
		return Table && (!bResidentOnly || Table->bResident) ? &Table->Columns : nullptr;
	}

	bool FStore::ListKeys(const FString& Name, const FString& Column, const FESQLValue& Value, TArray<FESQLKey>& Out) const
	{
		Out.Reset();
		const FTable* Table = Tables.Find(Name);
		const FList* List = Table ? Table->Lists.Find(Column) : nullptr;
		if (!List || (Value.Type == EESQLType::Real && !FMath::IsFinite(Value.RealValue))) return false;
		if (const auto* Bucket = List->Buckets.Find(FESQLKey({Value})))
		{
			Out = Bucket->Array();
			Out.Sort(&Less);
		}
		return true;
	}

	int64 FStore::Watch(const FString& Name, FESQLKey Key, const FString& Column, FESQLSession::FWatcher Handler)
	{
		FTable* Table = Tables.Find(Name);
		const bool bAll = Name.IsEmpty() && Column.IsEmpty() && Key.Parts.IsEmpty();
		if ((!bAll && !Table) || !Handler || Watches.Num() >= 4096) return 0;
		FList* List = Column.IsEmpty() ? nullptr : Table->Lists.Find(Column);
		if (!Column.IsEmpty())
		{
			if (!List || Key.Parts.Num() != 1) return 0;
		}
		else if (!Key.Parts.IsEmpty() && Key.Parts.Num() != Table->Keys.Num()) return 0;
		for (const auto& Part : Key.Parts)
			if (Part.Type == EESQLType::Real && !FMath::IsFinite(Part.RealValue)) return 0;
		auto& Handles = bAll ? AllWatches : List ? List->Watches.FindOrAdd(Key) :
			Key.Parts.IsEmpty() ? Table->Watches : Table->RowWatches.FindOrAdd(Key);
		Handles.Add(++LastHandle);
		auto Watcher = MakeShared<FWatch>();
		Watcher->Name = Name;
		Watcher->Key = MoveTemp(Key);
		Watcher->Column = Column;
		Watcher->Handler = MoveTemp(Handler);
		Watches.Add(LastHandle, Watcher);
		return LastHandle;
	}

	bool FStore::Unwatch(int64 Id)
	{
		// Released last. A handler can own an object that unsubscribes again when it is destroyed.
		TSharedPtr<FWatch> Watcher;
		if (!Watches.RemoveAndCopyValue(Id, Watcher)) return false;
		if (Watcher->Name.IsEmpty())
		{
			AllWatches.RemoveSingleSwap(Id);
			return true;
		}
		FTable& Table = Tables.FindChecked(Watcher->Name);
		if (Watcher->Key.Parts.IsEmpty())
		{
			Table.Watches.RemoveSingleSwap(Id);
			return true;
		}
		auto& Index = Watcher->Column.IsEmpty() ? Table.RowWatches : Table.Lists.FindChecked(Watcher->Column).Watches;
		auto& Handles = Index.FindChecked(Watcher->Key);
		Handles.RemoveSingleSwap(Id);
		if (Handles.IsEmpty()) Index.Remove(Watcher->Key);
		return true;
	}

	void FStore::Dispatch(int64 Revision, TArray<FCall> Calls)
	{
		// Registration order, whatever the subscribers wait for.
		Calls.Sort([](const FCall& A, const FCall& B){ return A.Handle < B.Handle; });
		for (const FCall& Call : Calls)
		{
			// Invoking user code may remove this watch or register another, which waits for the next publication.
			const auto Watcher = Watches.FindRef(Call.Handle);
			if (!Watcher) continue;
			TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(Watcher->Name.IsEmpty() ? TEXT("ExtendedSQL_AllTables") : *Watcher->Name);
			Watcher->Handler(Revision, Call.Changes);
		}
	}

	void FReplicaImage::Build(TArray<FESQLDelta> Changes)
	{
		// Both the initial scan and the journal emit one net effect per key,
		// including local triggers. Subscriptions can change during the apply.
		if (Changes.IsEmpty()) return;
		if (Prior.Num() == 1)
			Tables.Add(Changes[0].Table).Changes = MoveTemp(Changes);
		else
			for (auto& Change : Changes)
				Tables.FindOrAdd(Change.Table).Changes.Add(MoveTemp(Change));
		for (auto& Pair : Tables)
		{
			auto& Table = Pair.Value;
			const auto& Previous = Prior.FindChecked(Pair.Key);
			int32 Replaced = 0;
			for (const auto& Change : Table.Changes)
				if (!Change.Before.IsEmpty()) ++Replaced;
			// A full replacement can start with empty buckets.
			const bool bRebuild = Replaced == Previous->Count;
			auto Next = bRebuild ? MakeShared<FReplicaRows>(Table.Changes.Num()) : MakeShared<FReplicaRows>(*Previous);
			while (!bRebuild && Next->IsCrowded(Previous->Count + Table.Changes.Num())) Next->Split();
			FReplicaEdit Writer;
			const int32 Reserve = bRebuild ? Table.Changes.Num() / Next->Buckets.Num() : 0;
			Table.Indices.Reserve(Table.Changes.Num());
			for (int32 I = 0; I < Table.Changes.Num(); ++I)
			{
				const auto& Change = Table.Changes[I];
				FESQLKey Key(Change.Key);
				const uint32 Hash = GetTypeHash(Key);
				if (!bRebuild && !Change.Before.IsEmpty())
				{
					verify(Writer.Edit(*Next, Hash).RemoveByHash(Hash, Key) == 1);
					--Next->Count;
				}
				if (!Change.After.IsEmpty())
				{
					Writer.Edit(*Next, Hash, Reserve).AddByHash(Hash, MoveTemp(Key), Change.After);
					++Next->Count;
				}
				Table.Indices.Add(Hash, I);
			}
			Table.Rows = MoveTemp(Next);
		}
	}

	void FReplicaImage::PrepareMatchedNotifications()
	{
		// A watcher arrived after submission. Both sides of the same-key
		// rewrite are still pinned, including the original key storage types.
		for (auto& Pair : Tables)
		{
			auto& Table = Pair.Value;
			const auto& Previous = Prior.FindChecked(Pair.Key);
			Table.Changes.Reserve(Table.Rows->Count);
			Table.Indices.Reserve(Table.Rows->Count);
			for (int32 I = 0; I < Table.Rows->Buckets.Num(); ++I)
			{
				const auto& Bucket = Table.Rows->Buckets[I];
				if (!Bucket) continue;
				for (const auto& Row : *Bucket)
				{
					const auto& Before = Previous->Buckets[I]->FindChecked(Row.Key);
					const uint64 Mask = ESQLChangedColumns(Before, Row.Value);
					if (!Mask) continue;
					Table.Indices.Add(GetTypeHash(Row.Key), Table.Changes.Num());
					Table.Changes.Add(FESQLDelta{Pair.Key, Row.Key.Parts, Before, Row.Value, Mask});
				}
			}
		}
	}

	void FStore::PublishReplica(int64 Revision, FReplicaImage& Image)
	{
		check(IsInGameThread());
		for (auto& Pair : Image.Tables)
		{
			FTable& Table = Tables.FindChecked(Pair.Key);
			// FESQLReplica opens only unindexed row and table subscriptions.
			check(Table.Replica && Table.Lists.IsEmpty());
			Swap(Table.Replica, Pair.Value.Rows);
		}
		Bytes = Image.Bytes;
		if (Watches.IsEmpty()) return;
		TArray<FCall> Calls;
		TArray<FESQLDelta> Combined;
		for (const auto& Pair : Image.Tables)
		{
			const TConstArrayView<FESQLDelta> Changes = Pair.Value.Changes;
			if (Changes.IsEmpty()) continue;
			const FTable& Table = Tables.FindChecked(Pair.Key);
			for (const int64 Handle : Table.Watches) Calls.Add({Handle, Changes});
			// A replacement changes every row. Ask from the smaller side, the worker prepared an index for the other one.
			if (Table.RowWatches.Num() < Changes.Num())
			{
				for (const auto& Watched : Table.RowWatches)
					for (auto It = Pair.Value.Indices.CreateConstKeyIterator(GetTypeHash(Watched.Key)); It; ++It)
						if (EqualParts(Changes[It.Value()].Key, Watched.Key.Parts))
							for (const int64 Handle : Watched.Value) Calls.Add({Handle, Changes.Slice(It.Value(), 1)});
			}
			else
				for (int32 I = 0; I < Changes.Num(); ++I)
					if (const auto* Handles = Table.RowWatches.Find(FESQLKey(Changes[I].Key)))
						for (const int64 Handle : *Handles) Calls.Add({Handle, Changes.Slice(I, 1)});
			if (!AllWatches.IsEmpty() && Image.Tables.Num() > 1) Combined.Append(Changes);
		}
		const TConstArrayView<FESQLDelta> All = Image.Tables.Num() == 1 ?
			MakeArrayView(Image.Tables.CreateConstIterator().Value().Changes) : MakeArrayView(Combined);
		if (!All.IsEmpty())
			for (const int64 Handle : AllWatches) Calls.Add({Handle, All});
		Dispatch(Revision, MoveTemp(Calls));
	}

	void FStore::Publish(int64 Revision, TArray<FESQLDelta> Changes, bool bOneCommit)
	{
		if (Changes.IsEmpty()) return;
		// Several commits may be ready at one update point. Report only the net effect
		// visible since the last publication, by table and in first-change order.
		if (!bOneCommit)
		{
			struct FMerge { TMap<FESQLKey, int32> Seen; TArray<FESQLDelta> Net; };
			TMap<FString, FMerge> Merged;
			for (auto& Change : Changes)
			{
				auto& Part = Merged.FindOrAdd(Change.Table);
				FESQLKey Key(Change.Key);
				if (const int32* Existing = Part.Seen.Find(Key))
				{
					Part.Net[*Existing].Key = MoveTemp(Change.Key);
					Part.Net[*Existing].After = MoveTemp(Change.After);
				}
				else
				{
					Part.Seen.Add(MoveTemp(Key), Part.Net.Num());
					Part.Net.Add(MoveTemp(Change));
				}
			}
			Changes.Reset();
			for (auto& Pair : Merged)
				for (auto& Change : Pair.Value.Net)
					if ((Change.Mask = ESQLChangedColumns(Change.Before, Change.After)) != 0) Changes.Add(MoveTemp(Change));
		}

		struct FPart { FTable* Table; int32 First; int32 Num; };
		TArray<FPart, TInlineAllocator<8>> Parts;
		const bool bWatched = !Watches.IsEmpty();
		for (int32 I = 0; I < Changes.Num(); ++I)
		{
			auto& Change = Changes[I];
			if (!I || Change.Table != Changes[I - 1].Table) Parts.Add({&Tables.FindChecked(Change.Table), I, 0});
			++Parts.Last().Num;
			if (!Parts.Last().Table->bResident) continue;
			Put(*Parts.Last().Table, FESQLKey(bWatched ? Change.Key : MoveTemp(Change.Key)),
				bWatched ? Change.After : MoveTemp(Change.After));
		}
		if (!bWatched) return;

		TArray<FCall> Calls;
		// Built once for each watched value. All of its subscribers borrow the same selection.
		TArray<TArray<FESQLDelta>> Selections;
		if (!Changes.IsEmpty())
			for (const int64 Handle : AllWatches) Calls.Add({Handle, Changes});
		for (const auto& Part : Parts)
		{
			const auto Rows = MakeArrayView(Changes).Slice(Part.First, Part.Num);
			for (const int64 Handle : Part.Table->Watches) Calls.Add({Handle, Rows});
			if (!Part.Table->RowWatches.IsEmpty())
				for (int32 I = 0; I < Rows.Num(); ++I)
					if (const auto* Handles = Part.Table->RowWatches.Find(FESQLKey(Rows[I].Key)))
						for (const int64 Handle : *Handles) Calls.Add({Handle, Rows.Slice(I, 1)});
			for (const auto& Pair : Part.Table->Lists)
			{
				const FList& List = Pair.Value;
				if (List.Watches.IsEmpty()) continue;
				TMap<const FHandles*, int32> Selected;
				// A row that moves appears once in each affected list, and a retained row appears just once with both sides.
				const auto Select = [&](const FHandles* Handles, const FESQLDelta& Change, bool bBefore, bool bAfter)
				{
					const int32* Index = Selected.Find(Handles);
					auto& Selection = Index ? Selections[*Index] : Selections[Selected.Add(Handles, Selections.AddDefaulted())];
					Selection.Add(FESQLDelta{Change.Table, Change.Key, bBefore ? Change.Before : FRow(),
						bAfter ? Change.After : FRow(), Change.Mask});
				};
				for (const auto& Change : Rows)
				{
					const auto Find = [&](const FRow& Row) -> const FHandles*
					{
						if (Row.IsEmpty()) return nullptr;
						const FListValue Value{Row[List.Column]};
						return List.Watches.FindByHash(Value.Hash, Value);
					};
					const auto* Before = Find(Change.Before);
					const auto* After = Find(Change.After);
					if (Before) Select(Before, Change, true, Before == After);
					if (After && After != Before) Select(After, Change, false, true);
				}
				for (const auto& Item : Selected)
					for (const int64 Handle : *Item.Key) Calls.Add({Handle, Selections[Item.Value]});
			}
		}
		Dispatch(Revision, MoveTemp(Calls));
	}
}
