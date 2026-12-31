// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimPages.h"

#include "Assets/EFAssetLoading.h"
#include "EAnimAssetLoading.h"
#include "Engine/World.h"
#include "Misc/Crc.h"

bool UEAnimMotionPage::Validate(FString& Error) const
{
	if (DerivedKey.IsEmpty() || PageIndex < 0 || Pixels.IsEmpty() ||
		PayloadCRC != FCrc::MemCrc32(Pixels.GetData(), Pixels.Num() * sizeof(FFloat16Color)))
	{
		Error = FString::Printf(TEXT("Page '%s' is missing or corrupt. Rebuild visual pages."), *GetName());
		return false;
	}
	return true;
}

bool UEAnimPageSet::Validate(FString& Error) const
{
	if (!Bank || !Bank->Rig || Bank->Takes.Num() != Tables.Num())
	{
		Error = TEXT("Page set requires a matching bank, rig and take count.");
		return false;
	}
	if (!Bank->Validate(*Bank->Rig, Error)) return false;
	for (const FEAnimTake& Take : Bank->Takes)
	{
		const FEAnimPageTable* Table = Tables.Find(Take.Id);
		if (!Table || Table->DerivedKey != Take.DerivedKey || Table->Pages.Num() != FMath::DivideAndRoundUp(Take.KeyCount, Take.RowsPerPage))
		{
			Error = FString::Printf(TEXT("Take '%s' requires a visual page rebuild."), *Take.Id.ToString());
			return false;
		}
		for (int32 I = 0; I < Table->Pages.Num(); ++I)
		{
			const auto& Ref = Table->Pages[I];
			const int32 Rows = FMath::Min(Take.RowsPerPage, Take.KeyCount - I * Take.RowsPerPage);
			const int64 Bytes = int64(Rows) * Take.Presence.Num() * (Take.Scales.IsEmpty() ? 2 : 3) * sizeof(FFloat16Color);
			if (Ref.Asset.IsNull() || Ref.Bytes != Bytes)
			{
				Error = FString::Printf(TEXT("Take '%s', page %d needs a valid payload."), *Take.Id.ToString(), I);
				return false;
			}
		}
	}
	return true;
}

bool UEAnimPageSet::Build(UEAnimMotionBank* Source, TFunctionRef<UEAnimMotionPage*(FName, int32)> Factory, FString& Error)
{
	if (!Source || !Source->Rig)
	{
		Error = TEXT("A bank with a rig is required.");
		return false;
	}
	if (!Source->Validate(*Source->Rig, Error)) return false;
	TMap<FName, FEAnimPageTable> NewTables;
	TSet<FSoftObjectPath> Unique;
	const int32 N = Source->Rig->Joints.Num();
	for (const FEAnimTake& Take : Source->Takes)
	{
		FEAnimPageTable& Table = NewTables.Add(Take.Id);
		Table.DerivedKey = Take.DerivedKey;
		const int32 Stride = Take.Scales.IsEmpty() ? 2 : 3;
		for (int32 Key = 0; Key < Take.KeyCount; Key += Take.RowsPerPage)
		{
			const int32 Page = Table.Pages.Num();
			const int32 Count = FMath::Min(Take.RowsPerPage, Take.KeyCount - Key) * N;
			if (Count > (1 << 25) / Stride)
			{
				Error = TEXT("Page exceeds RGBA16F payload limit. Reduce rows per page.");
				return false;
			}
			UEAnimMotionPage* Asset = Factory(Take.Id, Page);
			if (!Asset || Unique.Contains(FSoftObjectPath(Asset)))
			{
				Error = TEXT("The page factory must create a distinct asset for each page.");
				return false;
			}
			Unique.Add(FSoftObjectPath(Asset));
			Asset->DerivedKey = Take.DerivedKey;
			Asset->PageIndex = Page;
			TArray<FFloat16Color>& Pixels = Asset->Pixels.Texels;
			Pixels.Reset(Count * Stride);
			for (int32 I = Key * N; I < Key * N + Count; ++I)
			{
				Pixels.Add(Take.Rotations[I]);
				FFloat16Color Offset = Take.Translations[I];
				Offset.A = FFloat16(float(Take.Presence[I % N]));
				Pixels.Add(Offset);
				if (Stride == 3) Pixels.Add(Take.Scales[I]);
			}
			FEAnimPageRef& Ref = Table.Pages.AddDefaulted_GetRef();
			Ref.Asset = Asset;
			Ref.Bytes = Pixels.Num() * sizeof(FFloat16Color);
			Ref.CRC = FCrc::MemCrc32(Pixels.GetData(), Ref.Bytes);
			Asset->PayloadCRC = Ref.CRC;
		}
	}
	Bank = Source;
	Tables = MoveTemp(NewTables);
	return true;
}

FEAnimPagePool::FEAnimPagePool(UEAnimPageSet* InSource, uint64 WorldGeneration, int64 BudgetBytes, UWorld* OwnerWorld)
	: Source(InSource), LoadWorld(OwnerWorld), World(WorldGeneration), Budget(FMath::Max<int64>(0, BudgetBytes))
{
}

bool FEAnimPagePool::Current(const FPage& P) const
{
	if (!World || !Source || !Source->Bank) return false;
	const FEAnimTake* Take = Source->Bank->FindTake(P.Take);
	const FEAnimPageTable* Table = Source->Tables.Find(P.Take);
	if (!Take || !Table || Take->DerivedKey != P.DerivedKey || Table->DerivedKey != P.DerivedKey ||
		!Table->Pages.IsValidIndex(P.Index)) return false;
	const FEAnimPageRef& Ref = Table->Pages[P.Index];
	return P.Ref.Asset == Ref.Asset && P.Ref.Bytes == Ref.Bytes && P.Ref.CRC == Ref.CRC;
}

SIZE_T FEAnimPagePool::MetadataBytes() const
{
	SIZE_T Bytes = sizeof(*this) + Pages.GetAllocatedSize() + Leases.GetAllocatedSize();
	for (const auto& Pair : Pages) Bytes += Pair.Value.DerivedKey.GetAllocatedSize();
	for (const auto& Pair : Leases) Bytes += Pair.Value.GetAllocatedSize();
	return Bytes;
}

uint64 FEAnimPagePool::Reserve(TConstArrayView<FEAnimPageRead> Reads, FString& Error)
{
	auto Fail = [&](const TCHAR* Reason) -> uint64 { Error = Reason; return 0; };
	if (Reads.IsEmpty() || !World || !Source || !Source->Bank || !Source->Bank->Rig ||
		LoadWorld.IsStale() || (LoadWorld.IsValid() && (LoadWorld->bIsTearingDown || LoadWorld->GetNetMode() == NM_DedicatedServer)))
		return Fail(TEXT("The world, page set or read list is unavailable."));
	TArray<FPage> Pending;
	TArray<uint64> Tickets;
	TSet<TPair<FName, int32>> Required;
	int64 Additional = 0;
	for (const FEAnimPageRead& Read : Reads)
	{
		const FEAnimTake* Take = Source->Bank->FindTake(Read.Take);
		const FEAnimPageTable* Table = Source->Tables.Find(Read.Take);
		FEAnimKeyAddress A, B;
		float Alpha;
		if (!Take || !Table || Table->DerivedKey != Take->DerivedKey || !Take->Addresses(Read.Seconds, A, B, Alpha))
			return Fail(TEXT("Missing or stale take in the client page set."));
		for (int32 I : { A.Page, B.Page })
		{
			// A lease owns one reference per distinct page. The manifest cannot
			// change before this planning pass finishes and loading begins.
			bool bAlreadyRequested = false;
			Required.Add({Read.Take, I}, &bAlreadyRequested);
			if (bAlreadyRequested) continue;
			if (!Table->Pages.IsValidIndex(I)) return Fail(TEXT("Missing bracketing page."));
			const FEAnimPageRef& Ref = Table->Pages[I];
			const int32 Rows = FMath::Min(Take->RowsPerPage, Take->KeyCount - I * Take->RowsPerPage);
			const int64 Needed = int64(Rows) * Take->Presence.Num() * (Take->Scales.IsEmpty() ? 2 : 3) * sizeof(FFloat16Color);
			if (Ref.Asset.IsNull() || Ref.Bytes <= 0 || Ref.Bytes != Needed) return Fail(TEXT("Invalid visual page payload size."));
			uint64 Existing = 0;
			for (const auto& Pair : Pages)
			{
				const FPage& P = Pair.Value;
				if (P.Take == Read.Take && P.Index == I && P.State != EEAnimPageState::Retiring && P.State != EEAnimPageState::Failed && Current(P))
				{
					Existing = P.Ticket;
					break;
				}
			}
			if (Existing)
			{
				Tickets.Add(Existing);
				continue;
			}
			FPage& P = Pending.AddDefaulted_GetRef();
			P.Take = Read.Take;
			P.DerivedKey = Table->DerivedKey;
			P.Index = I;
			P.Ref = Ref;
			// Source asset, immutable upload copy, persistent GPU page and transient draw atlas.
			P.Bytes = 4LL * Ref.Bytes;
			Additional += P.Bytes;
		}
	}
	if (Additional > Budget - Used) return Fail(TEXT("Working set cannot fit both keys, overlapping blends, staging and live readers."));
	Used += Additional;
	const int32 FirstNew = Tickets.Num();
	for (FPage& P : Pending)
	{
		P.Ticket = ++Serial;
		Tickets.Add(P.Ticket);
		Pages.Add(Serial, MoveTemp(P));
	}
	const uint64 Lease = ++Serial;
	Leases.Add(Lease, Tickets);
	for (uint64 Ticket : Tickets) ++Pages.FindChecked(Ticket).Readers;

	// Install the complete lease first. Cached assets and preload errors can answer inline.
	for (int32 I = FirstNew; I < Tickets.Num(); ++I)
	{
		const uint64 Ticket = Tickets[I];
		const FPage* Page = Pages.Find(Ticket);
		if (!Page || Page->State != EEAnimPageState::Requested) continue;
		const FSoftObjectPath Path = Page->Ref.Asset.ToSoftObjectPath();
		if (Path.ResolveObject())
		{
			Loaded(Ticket, World);
			continue;
		}
		const TWeakPtr<FEAnimPagePool> Weak = AsShared();
		auto Cancel = EAnimAssetLoading::Request(LoadWorld.Get(), TEXT("Animation.Page"),
			UEAnimMotionPage::StaticClass(), {Path}, [Weak, Ticket, Generation = World]()
			{
				if (const auto Pool = Weak.Pin()) Pool->Loaded(Ticket, Generation);
			}, Page->Ref.Bytes);
		if (FPage* P = Pages.Find(Ticket); P && P->State == EEAnimPageState::Requested)
		{
			P->CancelLoad = MoveTemp(Cancel);
			if (!P->CancelLoad) P->State = EEAnimPageState::Failed;
		}
		else if (Cancel) Cancel();
	}
	return Lease;
}

void FEAnimPagePool::Loaded(uint64 Ticket, uint64 RequestedWorld)
{
	FPage* P = Pages.Find(Ticket);
	if (!P || P->State != EEAnimPageState::Requested || World != RequestedWorld) return;
	const UEAnimMotionPage* Asset = EFAssets::TryResolve(P->Ref.Asset);
	if (!Current(*P) || !Asset || Asset->DerivedKey != P->DerivedKey || Asset->PageIndex != P->Index ||
		Asset->Pixels.Num() != P->Ref.Bytes / int32(sizeof(FFloat16Color)) ||
		Asset->PayloadCRC != P->Ref.CRC || FCrc::MemCrc32(Asset->Pixels.GetData(), P->Ref.Bytes) != P->Ref.CRC)
	{
		P->State = EEAnimPageState::Failed;
	}
	else
	{
		P->Staging = MakeShared<FEAnimPlane, ESPMode::ThreadSafe>(Asset->Pixels);
		P->State = EEAnimPageState::Loaded;
	}
	P->CancelLoad = nullptr;
}

void FEAnimPagePool::CollectUploads(TArray<FEAnimPageUpload>& Out)
{
	Out.Reset();
	for (auto& Pair : Pages)
	{
		FPage& P = Pair.Value;
		if (P.State != EEAnimPageState::Loaded) continue;
		if (!Current(P))
		{
			P.State = EEAnimPageState::Failed;
			continue;
		}
		P.State = EEAnimPageState::Uploading;
		P.bInFlight = true;
		Out.Add(FEAnimPageUpload{P.Ticket, P.Take, P.Index, P.Staging});
	}
}

bool FEAnimPagePool::FinishUpload(uint64 Ticket, bool bSuccess)
{
	FPage* P = Pages.Find(Ticket);
	if (!P || !P->bInFlight) return false;
	P->bInFlight = false;
	P->Staging.Reset();
	if (P->State == EEAnimPageState::Retiring)
	{
		Retire(Ticket);
		return false;
	}
	P->State = bSuccess && Current(*P) ? EEAnimPageState::Resident : EEAnimPageState::Failed;
	return P->State == EEAnimPageState::Resident;
}

bool FEAnimPagePool::Resolve(uint64 Lease, TArray<uint64>& Tickets) const
{
	Tickets.Reset();
	const TArray<uint64>* Group = Leases.Find(Lease);
	if (!Group) return false;
	for (uint64 Ticket : *Group)
	{
		const FPage* P = Pages.Find(Ticket);
		if (!P || P->State != EEAnimPageState::Resident || !Current(*P)) return false;
	}
	Tickets = *Group;
	return true;
}

uint64 FEAnimPagePool::ResolveKey(uint64 Lease, FName Take, int32 Page) const
{
	const TArray<uint64>* Group = Leases.Find(Lease);
	if (!Group) return 0;
	uint64 Found = 0;
	for (uint64 Ticket : *Group)
	{
		const FPage* P = Pages.Find(Ticket);
		if (!P || P->State != EEAnimPageState::Resident || !Current(*P)) return 0;
		if (P->Take == Take && P->Index == Page) Found = Ticket;
	}
	return Found;
}

void FEAnimPagePool::Release(uint64 Lease)
{
	TArray<uint64> Group;
	if (!Leases.RemoveAndCopyValue(Lease, Group)) return;
	for (uint64 Ticket : Group)
	{
		FPage& P = Pages.FindChecked(Ticket);
		if (--P.Readers == 0) Retire(Ticket);
	}
}

void FEAnimPagePool::Retire(uint64 Ticket)
{
	FPage& P = Pages.FindChecked(Ticket);
	P.State = EEAnimPageState::Retiring;
	auto Cancel = MoveTemp(P.CancelLoad);
	if (!P.Readers && !P.bInFlight)
	{
		Used -= P.Bytes;
		Pages.Remove(Ticket);
	}
	if (Cancel) Cancel();
}

void FEAnimPagePool::Invalidate()
{
	World = 0;
	TArray<uint64> Tickets;
	Pages.GetKeys(Tickets);
	for (uint64 Ticket : Tickets) Retire(Ticket);
}

int32 FEAnimPagePool::Count(EEAnimPageState State) const
{
	int32 N = 0;
	for (const auto& Pair : Pages) if (Pair.Value.State == State) ++N;
	return N;
}
