// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStream.h"

#include "ESQLPolicy.h"
#include "ESQLReplica.h"
#include "ESQLWireBuffer.h"
#include "Containers/StringConv.h"
#include "HAL/PlatformTime.h"
#include "Misc/Crc.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/VarInt.h"

#include <type_traits>

namespace ESQL::Wire
{
	// Reliable RPC envelopes use fixed-size headers, without reflected arrays or strings inside them.
	// Distinct data tags also reject v1 packets on direct stream transports without a channel hello.
	constexpr uint8 Baseline = 0x71, Delta = 0x72, Received = 0x63, Applied = 0x64, Recover = 0x65;
	constexpr int32 Header = 29, Payload = 2048 - Header;
	constexpr int32 MaxRows = 8192, MaxCells = 131072;
	// A sender counts up by one per connection, recovery or revocation, from its own or the guest's last number.
	constexpr int64 MaxStreamJump = MAX_int32;

	// The projection owns the table strings and composite keys for the duration
	// of a batch. The decoder reserves all possible slots before indexing them.
	struct FId
	{
		const FESQLProjectedRow* Row;

		bool operator==(const FId& Other) const
		{
			return Row->Table.Equals(Other.Row->Table, ESearchCase::CaseSensitive) && Row->Key == Other.Row->Key;
		}
		friend uint32 GetTypeHash(const FId& Id)
		{
			return HashCombineFast(GetTypeHash(Id.Row->Table), GetTypeHash(Id.Row->Key));
		}
	};

	using FLookup = TMap<FId, int32>;

	struct FProjectionBudget
	{
		static constexpr int64 MaxBytes = 32 * 1024 * 1024;
		int32 Cells = 0;
		int64 Bytes = 0;

		bool Accept(const FESQLProjectedRow& Row)
		{
			const int32 Width = Row.Values.Num();
			if (Row.Table.IsEmpty() || Row.Table.Len() > 256 || Row.Key.Parts.IsEmpty() || Row.Key.Parts.Num() > 63 ||
				Width < Row.Key.Parts.Num() || Width > 63 || !Row.Shown || (Row.Shown >> Width) != 0) return false;
			Cells += Width + Row.Key.Parts.Num();
			Bytes += RowCost(Row.Values, 0, 0) + RowCost(Row.Key.Parts, 0, 0);
			if (Cells > MaxCells || Bytes > MaxBytes) return false;
			for (int32 J = 0; J < Width; ++J)
				if (!(Row.Shown & (uint64(1) << J)) && Row.Values[J].Type != EESQLType::Null) return false;
			for (const FESQLValue& Part : Row.Key.Parts)
				if (Part.Type == EESQLType::Null || (Part.Type == EESQLType::Real && !FMath::IsFinite(Part.RealValue))) return false;
			return true;
		}
	};

	static bool Validate(const FESQLProjection& Rows, FLookup* Out)
	{
		if (Rows.Num() > MaxRows) return false;
		if (Out) Out->Reserve(Rows.Num());
		FProjectionBudget Budget;
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FESQLProjectedRow& Row = Rows[I];
			if (!Budget.Accept(Row)) return false;
			if (Out)
			{
				Out->Add(FId{&Row}, I);
				if (Out->Num() != I + 1) return false;
			}
		}
		return true;
	}

	static bool SameIdentity(const FESQLProjectedRow& A, const FESQLProjectedRow& B)
	{
		return A.Table.Equals(B.Table, ESearchCase::CaseSensitive) && A.Key.Parts == B.Key.Parts;
	}

	// Before is an owned projection already checked for unique keys. If the same
	// identities appear in the same order, each slot is its own lookup in both directions.
	static bool SameIdentities(const FESQLProjection& Before, const FESQLProjection& After)
	{
		if (Before.Num() != After.Num()) return false;
		for (int32 I = 0; I < Before.Num(); ++I)
			if (!SameIdentity(Before[I], After[I])) return false;
		return true;
	}

	// Never deserialize a peer-supplied array count using an unbounded archive operator.
	template<class TArchive, class TString>
	static bool Text(TArchive& Ar, TString& Value, int32 Limit)
	{
		if constexpr (!TArchive::bReading)
		{
			if (Value.Len() > Limit || Value.Len() != FCString::Strlen(*Value)) return false;
			const FTCHARToUTF8 Encoded(*Value);
			const int32 Size = Encoded.Length();
			return Size <= Limit && Ar.Scalar(Size) && Ar.Write(Encoded.Get(), Size);
		}
		else
		{
			int32 Size = 0;
			if (!Ar.Scalar(Size) || Size < 0 || Size > Limit) return false;
			if (!Size) { Value.Reset(); return true; }
			const uint8* Bytes = Ar.Take(Size);
			if (!Bytes) return false;
			const FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(Bytes), Size);
			Value = FString(Decoded.Length(), Decoded.Get());
			const FTCHARToUTF8 Check(*Value);
			return Check.Length() == Size && FMemory::Memcmp(Check.Get(), Bytes, Size) == 0;
		}
	}

	// Validate the length before calling Unreal's buffer decoder. A truncated field must
	// never read beyond this batch, and every value has just one permitted encoding.
	template <typename TArchive, typename T>
	static bool Packed(TArchive& Ar, T& Value)
	{
		static_assert(std::is_same_v<std::remove_const_t<T>, int64> || std::is_same_v<std::remove_const_t<T>, uint64>);
		if constexpr (!TArchive::bReading)
		{
			// Small masks and signed magnitudes fit the single-byte VarInt representation.
			if constexpr (std::is_signed_v<T>)
			{
				if (Value >= -64 && Value < 64)
					return Ar.Scalar(uint8((uint64(Value) << 1) ^ uint64(Value >> 63)));
			}
			else if (Value < 128) return Ar.Scalar(uint8(Value));
			// Unreal's general encoder needs nine writable bytes.
			// Only the consumed prefix counts towards the body and its checksum.
			uint8* Buffer = Ar.Space(9);
			if constexpr (std::is_signed_v<T>) Ar.Offset += WriteVarInt(Value, Buffer);
			else Ar.Offset += WriteVarUInt(Value, Buffer);
			return Ar.Offset <= MaxBody;
		}
		else
		{
			if (!Ar.Remaining) return false;
			if (*Ar.Next < 128)
			{
				const uint8 Small = *Ar.Take(1);
				if constexpr (std::is_signed_v<T>) Value = -int64(Small & 1) ^ int64(Small >> 1);
				else Value = Small;
				return true;
			}
			const uint32 Size = MeasureVarUInt(Ar.Next);
			const uint8* Buffer = Ar.Take(Size);
			if (!Buffer) return false;
			uint32 Read;
			if constexpr (std::is_signed_v<T>)
			{
				Value = ReadVarInt(Buffer, Read);
				return MeasureVarInt(Value) == Size;
			}
			else
			{
				Value = ReadVarUInt(Buffer, Read);
				return MeasureVarUInt(Value) == Size;
			}
		}
	}

	template<class TArchive, class TValue>
	static bool Cell(TArchive& Ar, TValue& Value)
	{
		uint8 Tag = static_cast<uint8>(Value.Type);
		if (!Ar.Scalar(Tag)) return false;
		if constexpr (TArchive::bReading) Value.Type = static_cast<EESQLType>(Tag);
		switch (Value.Type)
		{
		case EESQLType::Null: return true;
		case EESQLType::Integer: return Packed(Ar, Value.IntegerValue);
		case EESQLType::Real:
			return Ar.Scalar(Value.RealValue) && FMath::IsFinite(Value.RealValue);
		case EESQLType::Text: return Text(Ar, Value.TextValue, MaxValue);
		case EESQLType::Blob:
		{
			int32 Size = Value.BlobValue.Num();
			if (!Ar.Scalar(Size) || Size < 0 || Size > MaxValue) return false;
			if constexpr (TArchive::bReading)
			{
				const uint8* Data = Ar.Take(Size);
				if (!Data) return false;
				Value.BlobValue.SetNumUninitialized(Size);
				if (Size) FMemory::Memcpy(Value.BlobValue.GetData(), Data, Size);
				return true;
			}
			else return Ar.Write(Value.BlobValue.GetData(), Size);
		}
		default: return false;
		}
	}

	template<class TArchive, class TRow>
	static bool Identity(TArchive& Ar, TRow& Id, FString& PreviousTable)
	{
		// Only consecutive identities in this transaction may share a table name.
		constexpr uint8 RepeatTable = 0x80;
		uint8 Descriptor = static_cast<uint8>(Id.Key.Parts.Num());
		if (!TArchive::bReading && Id.Table.Equals(PreviousTable, ESearchCase::CaseSensitive)) Descriptor |= RepeatTable;
		if (!Ar.Scalar(Descriptor)) return false;
		const uint8 Count = Descriptor & 0x7f;
		if (!Count || Count > 63) return false;
		if (Descriptor & RepeatTable)
		{
			if (PreviousTable.IsEmpty()) return false;
			if constexpr (TArchive::bReading) Id.Table = PreviousTable;
		}
		else
		{
			if (!Text(Ar, Id.Table, 256) || Id.Table.IsEmpty()) return false;
			PreviousTable = Id.Table;
		}
		if constexpr (TArchive::bReading)
		{
			Id.Key.Parts.Reserve(Count);
			Id.Key.Parts.SetNum(Count);
		}
		for (auto& Part : Id.Key.Parts)
			if (!Cell(Ar, Part) || Part.Type == EESQLType::Null) return false;
		return true;
	}

	static bool WriteRow(FBodyWriter& Ar, const FESQLProjectedRow& Row, uint64 Changed, FString& PreviousTable)
	{
		if (!Identity(Ar, Row, PreviousTable)) return false;
		const uint8 Width = static_cast<uint8>(Row.Values.Num());
		if (!Ar.Scalar(Width) || !Packed(Ar, Row.Shown) || !Packed(Ar, Changed)) return false;
		for (int32 I = 0; I < Width; ++I)
			if ((Changed & (uint64(1) << I)) && !Cell(Ar, Row.Values[I])) return false;
		return true;
	}

	using FBlocks = TArray<TSharedPtr<const FESQLProjection>>;
	using FCut = TArray<TSharedPtr<const FBlocks>>;

	// Walks the rows that differ between two cuts and optionally writes them. A block that both cuts share is equal.
	struct FDiff
	{
		// Without it the walk only compares. A difference can exceed a body that holds either cut.
		FBodyWriter* Ar = nullptr;
		// The policy already proved that every key is unique.
		bool bUnique = false;
		// Repeat the unchanged columns of a changed row.
		bool bMerge = false;
		// Sees each row of the earlier cut that is different now. After is null if it left the view.
		TFunctionRef<void(const FESQLProjectedRow& Before, const FESQLProjectedRow* After)>* Visit = nullptr;
		// Sees each row that the body carries, with the end of its bytes.
		TFunctionRef<void(const FESQLProjectedRow& Row, int32 End)>* Written = nullptr;
		int32 Count = 0;
		FString PreviousTable;
		const FESQLProjection None;

		bool Rows(const FESQLProjection& Before, const FESQLProjection& After)
		{
			FLookup Old, New;
			const bool bAligned = SameIdentities(Before, After);
			// The policy already proved uniqueness for pinned baselines. A delta
			// still needs its lookup to find removed rows when identities differ.
			const bool bNeedIndex = !bAligned && !(bUnique && Before.IsEmpty());
			if (After.Num() > MaxRows || (bNeedIndex && !Validate(After, &New)) ||
				(!bAligned && !Validate(Before, &Old))) return false;
			FProjectionBudget Budget;
			if (!bAligned)
			{
				for (const FESQLProjectedRow& Row : Before)
				{
					if (New.Contains(FId{&Row})) continue;
					if (Visit) (*Visit)(Row, nullptr);
					if (Ar && (!Identity(*Ar, Row, PreviousTable) || !Ar->Scalar(uint8(0)))) return false;
					++Count;
				}
			}
			for (int32 RowIndex = 0; RowIndex < After.Num(); ++RowIndex)
			{
				const FESQLProjectedRow& Row = After[RowIndex];
				// A pinned baseline or an aligned delta needs no new lookup.
				// Check its complete budget here, even for unchanged rows.
				if (!bNeedIndex && !Budget.Accept(Row)) return false;
				const int32* Prev = bAligned ? &RowIndex : (Old.IsEmpty() ? nullptr : Old.Find(FId{&Row}));
				uint64 Changed = Row.Shown;
				if (Prev)
				{
					const FESQLProjectedRow& Prior = Before[*Prev];
					if (Prior.Values.Num() != Row.Values.Num()) return false;
					const uint64 Diff = ESQLChangedColumns(Prior.Values, Row.Values) | (Prior.Shown ^ Row.Shown);
					if (!Diff) continue;
					if (Visit) (*Visit)(Prior, &Row);
					if (!bMerge) Changed &= Diff;
				}
				if (Ar && !WriteRow(*Ar, Row, Changed, PreviousTable)) return false;
				if (Ar && Written) (*Written)(Row, Ar->Offset);
				++Count;
			}
			return true;
		}

		bool Cuts(const FCut& Old, const FCut& New)
		{
			// A key stays in its block, so each pair of blocks can be compared on its own.
			if (!Old.IsEmpty() && Old.Num() != New.Num()) return false;
			for (int32 Table = 0; Table < New.Num(); ++Table)
			{
				if (!Old.IsEmpty() && Old[Table] == New[Table]) continue;
				for (int32 I = 0; I < New[Table]->Num(); ++I)
				{
					const auto* Prior = Old.IsEmpty() ? nullptr : (*Old[Table])[I].Get();
					const auto* Next = (*New[Table])[I].Get();
					if (Prior != Next && !Rows(Prior ? *Prior : None, Next ? *Next : None)) return false;
				}
			}
			return true;
		}
	};

	static bool Encode(const FCut& Before, const FCut& After, TArray<uint8>& Bytes, bool bMerge = false, bool bUnique = false,
		TFunctionRef<void(const FESQLProjectedRow& Row, int32 End)>* Written = nullptr)
	{
		// Reserve a typical compact row per identity. Larger values grow on demand.
		int32 Reserve = 0;
		if (Before.IsEmpty())
			for (const auto& Table : After)
				for (const auto& Block : *Table) if (Block) Reserve += Block->Num() * 16;
		Bytes.Reset(Reserve);
		FBodyWriter Ar{Bytes};
		FDiff Diff{&Ar, bUnique, bMerge, nullptr, Written};
		if (!Ar.Scalar(Diff.Count) || !Diff.Cuts(Before, After)) return false;
		Bytes.SetNumUninitialized(Ar.Offset, EAllowShrinking::No);
		FMemory::Memcpy(Bytes.GetData(), &Diff.Count, sizeof(Diff.Count));
		return true;
	}

	// The caller of a direct stream names no policy. A nested permission can disappear inside a JSON string
	// with no column mask change, so any other text or blob counts as withheld.
	static bool MayWithhold(const FESQLProjectedRow& Before, const FESQLProjectedRow* After)
	{
		if (!After || (Before.Shown & ~After->Shown)) return true;
		for (int32 I = 0; I < Before.Values.Num(); ++I)
		{
			const auto Kind = Before.Values[I].Type;
			if ((Kind == EESQLType::Text || Kind == EESQLType::Blob) && !(Before.Values[I] == After->Values[I])) return true;
		}
		return false;
	}

	static bool PayloadChanged(const FESQLProjectedRow& Before, const FESQLProjectedRow& After)
	{
		if (Before.Shown != After.Shown || Before.Values.Num() != After.Values.Num()) return true;
		// Leading columns often repeat the key we just checked.
		for (int32 I = After.Values.Num() - 1; I >= 0; --I)
			if (!(Before.Values[I] == After.Values[I])) return true;
		return false;
	}

	static bool Decode(const TArray<uint8>& Bytes, const FESQLProjection& Prior, FESQLProjection& Rows,
		bool* OutOrderedRewrite = nullptr, FESQLProjection* SlotsReady = nullptr)
	{
		if (OutOrderedRewrite) *OutOrderedRewrite = false;
		if (Bytes.Num() > MaxBody) return false;
		FBodyReader Ar{Bytes.GetData(), Bytes.Num()};
		int32 Count = 0;
		if (!Ar.Scalar(Count) || Count < 0 || Count > 2 * MaxRows) return false;
		// An empty resume carries forward an already validated projection.
		if (!Count) return !Ar.Remaining;
		const bool bEmpty = Rows.IsEmpty();
		if (bEmpty && Count > MaxRows) return false;
		const int32 PriorCount = Rows.Num();
		const bool bReserved = bEmpty && SlotsReady && SlotsReady->Num() == Count;
		if (bReserved) Rows = MoveTemp(*SlotsReady);
		FLookup Slots;
		TBitArray<> ChangedSlots;
		if (Count > 1)
		{
			// At most one new row per operation. Reserve before borrowing any row
			// pointers and defer removals so slots remain stable through the batch.
			Rows.Reserve(PriorCount + Count);
			if (!bEmpty)
			{
				if (!Validate(Rows, &Slots)) return false;
				ChangedSlots.Init(false, PriorCount);
			}
		}
		FString PreviousTable;
		bool bAligned = bEmpty && Prior.Num() == Count;
		bool bAllChanged = bAligned && OutOrderedRewrite;
		FProjectionBudget Budget;
		int32 Cells = 0;
		for (int32 K = 0; K < Count; ++K)
		{
			// A full cut cannot remove or revise any existing slot. Decode
			// its identity directly into the final, already reserved row.
			FESQLProjectedRow Lookup;
			FESQLProjectedRow& Id = !bEmpty ? Lookup : (bReserved ? Rows[K] : Rows.AddDefaulted_GetRef());
			if (!Identity(Ar, Id, PreviousTable)) return false;
			uint8 Width = 0;
			if (!Ar.Scalar(Width)) return false;
			Cells += Width + Id.Key.Parts.Num();
			if (Width > 63 || Cells > 2 * MaxCells) return false;
			int32 Slot = INDEX_NONE;
			if (!bEmpty && Count == 1)
			{
				Slot = Rows.IndexOfByPredicate([&Id](const FESQLProjectedRow& Row)
				{
					return Row.Table.Equals(Id.Table, ESearchCase::CaseSensitive) && Row.Key == Id.Key;
				});
			}
			else if (!bEmpty)
			{
				if (const int32* Prev = Slots.Find(FId{&Id}))
				{
					Slot = *Prev;
					if (Slot >= PriorCount || ChangedSlots[Slot]) return false;
					ChangedSlots[Slot] = true;
				}
			}
			if (!Width)
			{
				if (Slot == INDEX_NONE) return false;
				Rows[Slot].Values.Reset();
				continue;
			}
			uint64 Shown = 0, Changed = 0;
			if (!Packed(Ar, Shown) || !Packed(Ar, Changed) || !Shown || (Shown >> Width) || (Changed & ~Shown)) return false;
			FESQLProjectedRow& Row = bEmpty ? Id : (Slot != INDEX_NONE ? Rows[Slot] : Rows.AddDefaulted_GetRef());
			if (Slot != INDEX_NONE && Row.Values.Num() != Width) return false;
			if ((Shown & ~Row.Shown) & ~Changed) return false;
			if (!bEmpty)
			{
				Row.Table = MoveTemp(Id.Table);
				Row.Key = MoveTemp(Id.Key);
			}
			if (!bEmpty && Count > 1 && Slot == INDEX_NONE) Slots.Add(FId{&Row}, Rows.Num() - 1);
			Row.Shown = Shown;
			if (bEmpty) Row.Values.Reserve(Width);
			Row.Values.SetNum(Width);
			for (int32 I = 0; I < Width; ++I)
			{
				const uint64 Bit = uint64(1) << I;
				if (!(Shown & Bit))
				{
					if (Slot != INDEX_NONE) Row.Values[I] = FESQLValue::Null();
				}
				else if (Changed & Bit)
				{
					if (Slot != INDEX_NONE) Row.Values[I] = FESQLValue::Null();
					if (!Cell(Ar, Row.Values[I])) return false;
				}
			}
			// Check the newly filled arrays while they are hot. Only an exact
			// match at every slot can inherit the prior image's uniqueness.
			if (bAligned)
			{
				if (!Budget.Accept(Row)) return false;
				bAligned = SameIdentity(Prior[K], Row);
				// A retained payload only rules out the rewrite. Keep checking
				// identities and budgets for the remainder of the snapshot.
				if (bAllChanged) bAllChanged = bAligned && PayloadChanged(Prior[K], Row);
			}
		}
		if (Ar.Remaining) return false;
		if (bAligned)
		{
			if (OutOrderedRewrite) *OutOrderedRewrite = bAllChanged;
			return true;
		}
		// A changed or reordered key needs duplicate checks across the entire
		// batch, including any matching prefix.
		if (bEmpty) return Validate(Rows, &Slots);
		Slots.Reset();
		Rows.RemoveAll([](const FESQLProjectedRow& Row) { return Row.Values.IsEmpty(); });
		return Validate(Rows, nullptr);
	}

	static void Reply(TArray<uint8>& Bytes, uint8 Tag, int64 StreamId, int64 BatchId, int32 End)
	{
		FMemoryWriter Ar(Bytes);
		Ar << Tag << StreamId << BatchId << End;
	}
}

bool FESQLStreamServer::Reject()
{
	Scope.Reset();
	ConfirmedBody.Empty();
	bCompact = false;
	Wire.Empty();
	Waiting.Reset();
	Sending.Empty();
	ConfirmedRows.Empty();
	View = {};
	LastConfirmed = 0;
	Window.Reset();
	OutstandingBytes = 0;
	return false;
}

FESQLStreamServer::FCut FESQLStreamServer::Lend(const FESQLProjection& Rows)
{
	auto Blocks = MakeShared<FBlocks>();
	Blocks->Emplace(TSharedPtr<const FESQLProjection>(), &Rows);
	return {Blocks};
}

FESQLStreamServer::FCut FESQLStreamServer::Take(FESQLProjection&& Rows)
{
	auto Blocks = MakeShared<FBlocks>();
	Blocks->Add(MakeShared<FESQLProjection>(MoveTemp(Rows)));
	return {Blocks};
}

// Copy rows that a direct caller lent. A slow reader needs just one replacement. Preserve each row's backing
// allocations across a burst instead of destroying the entire previous cut.
void FESQLStreamServer::Keep(FCut& Cut)
{
	if (Cut.Num() != 1 || Cut[0]->Num() != 1 || (*Cut[0])[0].GetSharedReferenceCount()) return;
	const auto& Lent = *(*Cut[0])[0];
	TSharedPtr<FESQLProjection> Copy;
	if (Waiting && Waiting->Num() == 1 && (*Waiting)[0].IsUnique() && (*Waiting)[0]->Num() == 1 && (*(*Waiting)[0])[0].IsUnique())
		Copy = ConstCastSharedPtr<FESQLProjection>((*(*Waiting)[0])[0]);
	else Copy = MakeShared<FESQLProjection>();
	Copy->SetNum(Lent.Num());
	for (int32 I = 0; I < Lent.Num(); ++I) (*Copy)[I] = Lent[I];
	auto Blocks = MakeShared<FBlocks>();
	Blocks->Add(Copy);
	Cut[0] = Blocks;
}

bool FESQLStreamServer::Start(FCut Current, bool bFull, bool bResume, bool bUnique, bool bRestart)
{
	Offset = 0;
	bBaseline = bFull;
	bCatchUp = bResume;
	if (!bFull)
	{
		if (!ESQL::Wire::Encode(ConfirmedRows, Current, Wire, bResume, bUnique)) bBaseline = true;
		else if (!bResume && Wire.Num() == sizeof(int32))
		{
			// No sender-visible activity for a projection that did not change.
			Wire.Reset();
			Sending.Reset();
			Waiting.Reset();
			return true;
		}
	}
	if (bBaseline || bResume)
	{
		TArray<uint8> Full;
		if (!ESQL::Wire::Encode({}, Current, Full, false, bUnique)) return Reject();
		// An interrupted catch-up that saves nothing over a baseline need not keep the confirmed rows.
		if (bBaseline || Wire.Num() > Full.Num() || (bRestart && Wire.Num() == Full.Num()))
		{
			if (!bFull && !bResume)
			{
				if (Serial == MAX_int64) return Reject();
				++Serial;
			}
			bBaseline = true;
			Wire = MoveTemp(Full);
			ConfirmedRows.Reset();
			LastConfirmed = 0;
		}
	}
	Checksum = FCrc::MemCrc32(Wire.GetData(), Wire.Num());
	Keep(Current);
	Waiting.Reset();
	Sending = MoveTemp(Current);
	return true;
}

bool FESQLStreamServer::Begin(const FString& World, const FESQLProjection& Current, int64 PriorStream,
	int64 PriorBatch, double AwaySeconds)
{
	return BeginImpl(World, Lend(Current), PriorStream, PriorBatch, AwaySeconds);
}

bool FESQLStreamServer::Begin(const FString& World, FESQLProjection&& Current, int64 PriorStream,
	int64 PriorBatch, double AwaySeconds)
{
	return BeginImpl(World, Take(MoveTemp(Current)), PriorStream, PriorBatch, AwaySeconds);
}

// A fresh sender has no previous state to diff, even if the guest supplied
// an old stream number. Keep the authorized wire image as its first cut.
bool FESQLStreamServer::BeginPinned(const FString& World, const FESQLPolicy& Policy, const FESQLResidentCut& Cut,
	const FESQLViewer& Viewer, int64 PriorStream)
{
	using namespace ESQL::Wire;
	check(!Serial && !IsInGameThread());
	if (World.IsEmpty() || PriorStream < 0 || PriorStream >= MAX_int64 - 1) return Reject();
	FProjectionBudget Budget;
	FString Previous;
	FESQLProjection Unused;
	int32 Count = 0;
	Wire.Reserve(4096);
	FBodyWriter Ar{Wire};
	if (!Ar.Scalar(Count)) return Reject();
	auto Append = [&](const FESQLProjectedRow& Row)
	{
		return ++Count <= MaxRows && Budget.Accept(Row) && WriteRow(Ar, Row, Row.Shown, Previous);
	};
	TFunctionRef<bool(const FESQLProjectedRow&)> Emit(Append);
	if (!Policy.ProjectImpl(Cut.Images, &Cut.Pinned, Viewer, Unused, &Emit, &View).IsSuccess()) return Reject();
	View.Visible.Empty();
	Wire.SetNumUninitialized(Ar.Offset, EAllowShrinking::No);
	FMemory::Memcpy(Wire.GetData(), &Count, sizeof(Count));
	Checksum = FCrc::MemCrc32(Wire.GetData(), Wire.Num());
	Scope = World;
	Serial = PriorStream + 1;
	bBaseline = bCompact = true;
	return true;
}

// Only the next worker preparing a change or a resume needs random access
// to prior cells. Receipts and terminal acknowledgments just transfer ownership.
bool FESQLStreamServer::ExpandPinned()
{
	if (!bCompact) return true;
	check(!IsInGameThread() && !Waiting && Sending.IsEmpty() && ConfirmedRows.IsEmpty());
	const bool bConfirmed = !ConfirmedBody.IsEmpty();
	FESQLProjection Rows;
	if (!ESQL::Wire::Decode(bConfirmed ? ConfirmedBody : Wire, {}, Rows)) return Reject();
	FESQLPolicy::Adopt(MoveTemp(Rows), View);
	(bConfirmed ? ConfirmedRows : Sending) = View.Rows;
	ConfirmedBody.Empty();
	bCompact = false;
	return true;
}

bool FESQLStreamServer::Project(const FESQLPolicy& Policy, const FESQLResidentCut& Cut, const FESQLViewer& Viewer)
{
	using namespace ESQL::Wire;
	return Policy.Update(Cut, Viewer, View).IsSuccess() && View.Count <= MaxRows && View.Cells <= MaxCells &&
		View.Bytes <= FProjectionBudget::MaxBytes;
}

bool FESQLStreamServer::BeginProjected(const FString& World, int64 PriorStream, int64 PriorBatch, double AwaySeconds)
{
	// Rows of other guest tables are no base for a catch-up.
	return BeginImpl(World, View.Rows, PriorStream, View.bNewLayout ? 0 : PriorBatch, AwaySeconds, true);
}

bool FESQLStreamServer::BeginImpl(const FString& World, FCut Current, int64 PriorStream, int64 PriorBatch,
	double AwaySeconds, bool bUnique)
{
	if (World.IsEmpty() || PriorStream < 0 || PriorBatch < 0 || Serial >= MAX_int64 - 1 ||
		PriorStream >= MAX_int64 - 1 || !FMath::IsFinite(AwaySeconds) || AwaySeconds < 0) return Reject();
	const bool bSame = Scope.Equals(World, ESearchCase::CaseSensitive) && AwaySeconds <= 60 &&
		PriorStream == Serial && PriorBatch > 0;
	// A returning guest can have applied our last complete packet before the confirmation was lost.
	if (bSame && !Wire.IsEmpty() && Offset == Wire.Num() && PriorBatch == LastConfirmed + 1)
	{
		ConfirmedRows = MoveTemp(Sending);
		LastConfirmed = PriorBatch;
	}
	const bool bResume = bSame && PriorBatch == LastConfirmed;
	Scope = World;
	Serial = FMath::Max(Serial, PriorStream) + 1;
	Window.Reset();
	OutstandingBytes = 0;
	return Start(MoveTemp(Current), !bResume, bResume, bUnique);
}

bool FESQLStreamServer::Publish(const FESQLProjection& Current)
{
	return PublishImpl(Lend(Current), &ESQL::Wire::MayWithhold);
}

bool FESQLStreamServer::Publish(FESQLProjection&& Current)
{
	return PublishImpl(Take(MoveTemp(Current)), &ESQL::Wire::MayWithhold);
}

bool FESQLStreamServer::PublishProjected(FWithheld Withheld)
{
	if (!View.bNewLayout) return PublishImpl(View.Rows, Withheld, true);
	if (Scope.IsEmpty() || Serial == MAX_int64) return Reject();
	++Serial;
	return Start(View.Rows, true, false, true);
}

bool FESQLStreamServer::PublishImpl(FCut Current, FWithheld Withheld, bool bUnique)
{
	using namespace ESQL::Wire;
	if (Scope.IsEmpty()) return false;
	if (Wire.IsEmpty()) return Start(MoveTemp(Current), false, false, bUnique);
	// No fragment of this batch has left the host. The newer cut takes its place and its number.
	if (!Offset) return Start(MoveTemp(Current), bBaseline, bCatchUp, bUnique);
	bool bLostAccess = false;
	// Rows with bytes that have not left the host. Only these can still be recalled.
	TOptional<TSet<const FESQLProjectedRow*>> Unsent;
	auto Check = [&](const FESQLProjectedRow& Before, const FESQLProjectedRow* After)
	{
		if (bLostAccess || Offset == Wire.Num() || !Withheld(Before, After)) return;
		if (!Unsent)
		{
			// The same rows give the same body, so nobody has to keep the position of each row.
			Unsent.Emplace();
			auto Find = [&](const FESQLProjectedRow& Row, int32 End) { if (End > Offset) Unsent->Add(&Row); };
			TFunctionRef<void(const FESQLProjectedRow&, int32)> Written(Find);
			TArray<uint8> Again;
			const FCut None;
			verify(Encode(bBaseline ? None : ConfirmedRows, Sending, Again, bCatchUp, bUnique, &Written) && Again.Num() == Wire.Num());
		}
		bLostAccess = Unsent->Contains(&Before);
	};
	TFunctionRef<void(const FESQLProjectedRow&, const FESQLProjectedRow*)> Visit(Check);
	FDiff Diff{nullptr, bUnique, false, &Visit};
	if (!Diff.Cuts(Sending, Current)) return Reject();
	if (!Diff.Count)
	{
		Waiting.Reset();
		return true;
	}
	// Abandon unsent fragments. Already emitted RPCs still consume transport capacity. A guest that holds
	// the confirmed rows needs only their changes, as after a reconnect.
	if (bLostAccess)
	{
		if (Serial == MAX_int64) return Reject();
		++Serial;
		return Start(MoveTemp(Current), bBaseline, !bBaseline, bUnique, true);
	}
	Keep(Current);
	Waiting = MoveTemp(Current);
	return true;
}

bool FESQLStreamServer::Pop(TArray<uint8>& Packet)
{
	Packet.Reset();
	if (Offset >= Wire.Num() || Window.Num() >= 32) return false;
	const int32 Size = FMath::Min(ESQL::Wire::Payload, Wire.Num() - Offset);
	const int32 Limit = bBaseline ? 65536 : 16384;
	if (OutstandingBytes + ESQL::Wire::Header + Size > Limit) return false;
	FMemoryWriter Ar(Packet);
	uint8 Tag = bBaseline ? ESQL::Wire::Baseline : ESQL::Wire::Delta;
	int64 BatchId = LastConfirmed + 1;
	int32 Total = Wire.Num();
	Ar << Tag << Serial << BatchId << Offset << Total << Checksum;
	Ar.Serialize(Wire.GetData() + Offset, Size);
	Offset += Size;
	Window.Add(FTicket{Serial, BatchId, Offset, Packet.Num()});
	OutstandingBytes += Packet.Num();
	return true;
}

bool FESQLStreamServer::IsFragmentReceipt(const TArray<uint8>& Ack)
{
	return Ack.Num() == 21 && Ack[0] == ESQL::Wire::Received;
}

bool FESQLStreamServer::Acknowledge(const TArray<uint8>& Ack)
{
	if (Ack.Num() != 21 || Scope.IsEmpty()) return false;
	FMemoryReader Ar(Ack);
	uint8 Tag = 0;
	int64 StreamId = 0, BatchId = 0;
	int32 End = 0;
	Ar << Tag << StreamId << BatchId << End;
	if (Ar.IsError() || StreamId <= 0 || StreamId > Serial || BatchId <= 0 ||
		(Tag != ESQL::Wire::Received && Tag != ESQL::Wire::Applied && Tag != ESQL::Wire::Recover)) return false;
	if (Tag == ESQL::Wire::Received)
	{
		if (End <= 0 || End > ESQL::Wire::MaxBody) return false;
		const int32 Index = Window.IndexOfByPredicate([&](const FTicket& Ticket)
		{
			return Ticket.StreamId == StreamId && Ticket.BatchId == BatchId && Ticket.End == End;
		});
		if (Index != INDEX_NONE)
		{
			OutstandingBytes -= Window[Index].Bytes;
			Window.RemoveAtSwap(Index);
			return true;
		}
	}
	if (StreamId < Serial || BatchId <= LastConfirmed) return true;
	if (Wire.IsEmpty() || Offset <= 0 || BatchId != LastConfirmed + 1) return false;
	if (Tag == ESQL::Wire::Received)
		return End <= Offset && (End == Wire.Num() || End % ESQL::Wire::Payload == 0);
	if (Tag == ESQL::Wire::Recover)
	{
		const double Now = FPlatformTime::Seconds();
		if (End != 0 || (LastRecovery >= 0 && Now - LastRecovery < 30) || Serial == MAX_int64) return false;
		LastRecovery = Now;
		Window.Reset();
		OutstandingBytes = 0;
		++Serial;
		if (bCompact)
		{
			// No newer cut has been queued. Replay the same authorized bytes.
			Offset = 0;
			return true;
		}
		SendingCut = LatestCut;
		FCut Latest = Waiting ? MoveTemp(Waiting.GetValue()) : MoveTemp(Sending);
		return Start(MoveTemp(Latest), true, false);
	}
	if (End != Wire.Num() || Offset != End || !Window.IsEmpty()) return false;
	LastConfirmed = BatchId;
	AppliedCut = SendingCut;
	SendingCut = LatestCut;
	if (bCompact) ConfirmedBody = MoveTemp(Wire);
	else ConfirmedRows = MoveTemp(Sending);
	Wire.Reset();
	if (!Waiting) return true;
	FCut Next = MoveTemp(Waiting.GetValue());
	return Start(MoveTemp(Next), false, false);
}

void FESQLStreamClient::Disconnect(bool bForget)
{
	PendingBatch = 0;
	PendingSession.Reset();
	bApplying = false;
	ReadHold.Reset();
	Staging.Empty();
	TakeSlots = nullptr;
	bStale = true;
	bNeedNewStream = true;
	if (bForget)
	{
		Replica = MakeShared<FESQLProjection>();
		LastApplied = 0;
	}
}

bool FESQLStreamClient::Receive(const TArray<uint8>& Packet, TFunctionRef<bool(const FESQLProjection&)> Apply,
	TArray<uint8>& Receipt, TArray<uint8>& Confirmation)
{
	return ReceiveImpl(Packet, &Apply, nullptr, Receipt, Confirmation);
}

bool FESQLStreamClient::ReceiveReplica(const TArray<uint8>& Packet, FESQLReplica& Target,
	TArray<uint8>& Receipt, TArray<uint8>& Confirmation)
{
	return ReceiveImpl(Packet, nullptr, &Target, Receipt, Confirmation);
}

bool FESQLStreamClient::Recover(int64 Batch, TArray<uint8>& Confirmation)
{
	Disconnect();
	ESQL::Wire::Reply(Confirmation, ESQL::Wire::Recover, Serial, Batch, 0);
	return false;
}

bool FESQLStreamClient::Publish(int64 Batch, TArray<uint8>& Confirmation)
{
	LastApplied = Batch;
	PendingBatch = 0;
	PendingSession.Reset();
	bApplying = false;
	Staging.Reset();
	bStale = false;
	ESQL::Wire::Reply(Confirmation, ESQL::Wire::Applied, Serial, LastApplied, Expected);
	return true;
}

bool FESQLStreamClient::PumpReplica(FESQLReplica& Target, TArray<uint8>& Confirmation)
{
	Confirmation.Reset();
	if (!PendingReplica() || bFinishing) return true;
	const auto Session = PendingSession.Pin();
	if (!Session || Session != Target.Session() || !Session->IsOpen())
	{
		// A different SQL session cannot resume from this stream's projection.
		Disconnect(true);
		return false;
	}
	if (!bApplying) return StartReplica(Target) || Recover(PendingBatch, Confirmation);
	TGuardValue<bool> Guard(bFinishing, true);
	bool bSuccess = false;
	if (!Target.FinishApply(Replica, bSuccess)) return true;
	// A game-thread watcher may have disconnected or replaced the target during publication.
	if (!PendingReplica() || Session != Target.Session() || !Session->IsOpen())
	{
		Disconnect(true);
		return false;
	}
	if (!bSuccess) return Recover(PendingBatch, Confirmation);
	PublishedSession = Session;
	PublishedRevision = Session->GetRevision();
	return Publish(PendingBatch, Confirmation);
}

bool FESQLStreamClient::StartReplica(FESQLReplica& Target)
{
	if (!Target.CanApply())
	{
		// A game that always has a read in flight would otherwise never let a cut in.
		ReadHold = Target.HoldReads();
		return ReadHold.IsValid();
	}
	ReadHold.Reset();
	// Keep the old image alive through worker cleanup even on replacement.
	// Only PumpReplica may swap the published view and confirm this cut.
	TSharedPtr<const FESQLProjection> Prior = Replica;
	const auto Session = Target.Session();
	const bool bCurrent = bBaseline && Prior->Num() >= FESQLReplica::MinMatchedRows &&
		Session == PublishedSession.Pin() && Session->GetRevision() == PublishedRevision;
	bApplying = Target.BeginStreamApply([Body = MoveTemp(Staging), Digest = Checksum, bFull = bBaseline, bCurrent,
		Prior = MoveTemp(Prior), Reserve = MoveTemp(TakeSlots)]
		(FESQLProjection& Rows, bool* OutOrderedRewrite)
		{
			if (FCrc::MemCrc32(Body.GetData(), Body.Num()) != Digest) return false;
			if (!bFull) Rows = *Prior;
			FESQLProjection Prepared = bFull && Reserve ? Reserve() : FESQLProjection{};
			return ESQL::Wire::Decode(Body, *Prior, Rows, bCurrent ? OutOrderedRewrite : nullptr, &Prepared);
		});
	return bApplying;
}

bool FESQLStreamClient::ReceiveImpl(const TArray<uint8>& Packet, TFunctionRef<bool(const FESQLProjection&)>* Apply,
	FESQLReplica* Target, TArray<uint8>& Receipt, TArray<uint8>& Confirmation)
{
	Receipt.Reset();
	Confirmation.Reset();
	if (PendingReplica() || bFinishing) return false;
	if (Packet.Num() <= ESQL::Wire::Header || Packet.Num() > ESQL::Wire::Header + ESQL::Wire::Payload)
		return false;
	FMemoryReader Ar(Packet);
	uint8 Tag = 0;
	int64 StreamId = 0, BatchId = 0;
	int32 At = 0, Size = 0;
	uint32 Digest = 0;
	Ar << Tag << StreamId << BatchId << At << Size << Digest;
	const bool bFull = Tag == ESQL::Wire::Baseline;
	const int32 Chunk = Packet.Num() - ESQL::Wire::Header;
	if (Ar.IsError() || (!bFull && Tag != ESQL::Wire::Delta) || StreamId <= 0 || BatchId <= 0 ||
		Size < 4 || Size > ESQL::Wire::MaxBody || At < 0 || At >= Size || At % ESQL::Wire::Payload ||
		Chunk != FMath::Min(ESQL::Wire::Payload, Size - At)) return false;
	// The guest offers its last number to every later host. Never adopt one that leaves no room to count on.
	if (StreamId > Serial && StreamId - Serial > ESQL::Wire::MaxStreamJump) return false;
	ESQL::Wire::Reply(Receipt, ESQL::Wire::Received, StreamId, BatchId, At + Chunk);
	if (StreamId < Serial || (StreamId == Serial && bNeedNewStream)) return true;
	if (StreamId > Serial)
	{
		Staging.Reset();
		TakeSlots = nullptr;
		Serial = StreamId;
		bNeedNewStream = false;
		bStale = true;
		if (bFull) LastApplied = 0;
	}
	if (BatchId <= LastApplied)
	{
		if (At + Chunk == Size) ESQL::Wire::Reply(Confirmation, ESQL::Wire::Applied, Serial, BatchId, Size);
		return true;
	}
	if (BatchId != LastApplied + 1 || bFull != (LastApplied == 0)) return Recover(BatchId, Confirmation);
	if (Staging.IsEmpty())
	{
		bBaseline = bFull;
		Expected = Size;
		Checksum = Digest;
		if (Target) Staging.Reserve(Size);
	}
	if (bFull != bBaseline || Size != Expected || Digest != Checksum || At > Staging.Num()) return Recover(BatchId, Confirmation);
	const uint8* Data = Packet.GetData() + ESQL::Wire::Header;
	// A burst delivered in one frame leaves no time to hide allocation.
	// Look for a frame break with another full window still to go.
	if (Staging.IsEmpty())
	{
		FirstDeliveryFrame.Reset();
		if (Target && bFull && Size > 65536 && Replica->Num() >= 2048)
		{
			int32 Count;
			FMemory::Memcpy(&Count, Data, sizeof(Count));
			if (Count == Replica->Num()) FirstDeliveryFrame = uint64(GFrameCounter);
		}
	}
	else if (FirstDeliveryFrame.IsSet() && Target && At == Staging.Num() &&
		FirstDeliveryFrame.GetValue() != GFrameCounter)
	{
		FirstDeliveryFrame.Reset();
		if (Size - At > 65536) TakeSlots = FESQLReplica::PrepareSlots(Replica);
	}
	if (At < Staging.Num())
	{
		if (At + Chunk > Staging.Num() || FMemory::Memcmp(Data, Staging.GetData() + At, Chunk)) return Recover(BatchId, Confirmation);
		return true;
	}
	Staging.Append(Data, Chunk);
	if (Staging.Num() < Expected) return true;
	if (Target)
	{
		PendingBatch = BatchId;
		PendingSession = Target->Session();
		return StartReplica(*Target) || Recover(BatchId, Confirmation);
	}
	if (FCrc::MemCrc32(Staging.GetData(), Expected) != Checksum) return Recover(BatchId, Confirmation);
	FESQLProjection Candidate;
	if (!bBaseline) Candidate = *Replica;
	if (!ESQL::Wire::Decode(Staging, *Replica, Candidate)) return Recover(BatchId, Confirmation);
	TGuardValue<bool> Guard(bFinishing, true);
	const bool bSuccess = (*Apply)(Candidate);
	if (bNeedNewStream) return false;
	if (!bSuccess) return Recover(BatchId, Confirmation);
	PublishedSession.Reset();
	Replica = MakeShared<FESQLProjection>(MoveTemp(Candidate));
	return Publish(BatchId, Confirmation);
}
