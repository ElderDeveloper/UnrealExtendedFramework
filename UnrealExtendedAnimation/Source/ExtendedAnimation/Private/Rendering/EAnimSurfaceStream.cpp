// Copyright Moon Punch Games. All Rights Reserved.

#include "Rendering/EAnimSurfaceStream.h"

#if !UE_SERVER
#include "Engine/World.h"

struct FEAnimPageResources
{
	TWeakObjectPtr<UWorld> World;
	TStrongObjectPtr<UEAnimPageSet> Source;
	TSharedPtr<FEAnimPagePool> Pool;
	int64 Budget = 0;
	TMap<uint64, EAnimRender::FPageRef> Uploads;
	TMap<uint64, EAnimRender::FPageRef> Resident;
	TMap<uint64, EAnimRender::FGroupRef> Reads;
	FEAnimPageStats Lifetime;

	~FEAnimPageResources()
	{
		Pool->Invalidate();
	}

	void Pump()
	{
		for (auto It = Reads.CreateIterator(); It; ++It)
		{
			if (EAnimRender::FinishedReading(It.Value()))
			{
				Pool->Release(It.Key());
				++Lifetime.Released;
				It.RemoveCurrent();
			}
		}
		for (auto It = Uploads.CreateIterator(); It; ++It)
		{
			if (EAnimRender::Uploaded(It.Value()))
			{
				if (Pool->FinishUpload(It.Key(), true))
				{
					Resident.Add(It.Key(), It.Value());
					++Lifetime.Uploaded;
				}
				else ++Lifetime.Discarded;
				It.RemoveCurrent();
			}
		}
		for (auto It = Resident.CreateIterator(); It; ++It)
			if (!Pool->IsLive(It.Key())) It.RemoveCurrent();
	}

	void QueueUploads()
	{
		TArray<FEAnimPageUpload> Pending;
		Pool->CollectUploads(Pending);
		for (const auto& Upload : Pending)
		{
			if (Uploads.Contains(Upload.Ticket) || Resident.Contains(Upload.Ticket))
			{
				++Lifetime.TicketConflicts;
				continue;
			}
			const TSharedPtr<const TArray<FFloat16Color>> Pixels(Upload.Data, &Upload.Data->Texels);
			Uploads.Add(Upload.Ticket, EAnimRender::StagePage(Pixels));
			++Lifetime.Issued;
		}
	}
};

FEAnimSurfaceStream::~FEAnimSurfaceStream()
{
	if (Resources && WaitingLease) Resources->Pool->Release(WaitingLease);
}

bool FEAnimSurfaceStream::Open(UWorld* World, UEAnimPageSet* Pages, int64 Budget, FString& Error)
{
	check(IsInGameThread());
	if (!World || !IsValid(Pages) || !IsValid(Pages->Bank) || Budget <= 0)
	{
		Error = TEXT("Paged drawing needs a world, a page set and a positive byte budget.");
		return false;
	}
	BoundBank = Pages->Bank.Get();
	for (const auto& Take : Pages->Bank->Takes) Revisions.Add(Take.Id, Take.DerivedKey);
	static TArray<TWeakPtr<FEAnimPageResources>> Pools;
	Pools.RemoveAll([](const auto& Weak) { return !Weak.IsValid(); });
	for (auto& Weak : Pools)
	{
		auto Resource = Weak.Pin();
		if (Resource && Resource->World == World && Resource->Source.Get() == Pages)
		{
			if (Resource->Budget != Budget)
			{
				Error = TEXT("Cells sharing a page set in one world must share the same byte budget.");
				return false;
			}
			Resources = Resource;
			return true;
		}
	}
	static uint64 Generation = 0;
	Resources = MakeShared<FEAnimPageResources>();
	Resources->World = World;
	Resources->Source.Reset(Pages);
	Resources->Budget = Budget;
	Resources->Pool = MakeShared<FEAnimPagePool>(Pages, ++Generation, Budget, World);
	Pools.Add(Resources);
	return true;
}

int32 FEAnimSurfaceStream::Resident() const
{
	return Resources ? Resources->Pool->Count(EEAnimPageState::Resident) : 0;
}

SIZE_T FEAnimSurfaceStream::MetadataBytes() const
{
	SIZE_T Bytes = sizeof(*this) + Revisions.GetAllocatedSize();
	for (const auto& Pair : Revisions) Bytes += Pair.Value.GetAllocatedSize();
	if (Resources) Bytes += sizeof(FEAnimPageResources) + Resources->Pool->MetadataBytes() +
		Resources->Uploads.GetAllocatedSize() + Resources->Resident.GetAllocatedSize() + Resources->Reads.GetAllocatedSize();
	return Bytes;
}

FEAnimPageStats FEAnimSurfaceStream::Stats() const
{
	check(IsInGameThread());
	if (!Resources) return {};
	FEAnimPageStats S = Resources->Lifetime;
	const auto& Pool = *Resources->Pool;
	S.ReservedBytes = Pool.BytesInUse();
	S.Requested = Pool.Count(EEAnimPageState::Requested);
	S.Loaded = Pool.Count(EEAnimPageState::Loaded);
	S.Uploading = Pool.Count(EEAnimPageState::Uploading);
	S.Resident = Pool.Count(EEAnimPageState::Resident);
	S.Retiring = Pool.Count(EEAnimPageState::Retiring);
	S.Failed = Pool.Count(EEAnimPageState::Failed);
	S.ActiveReads = Resources->Reads.Num();
	return S;
}

namespace
{
	// A cold page never restarts either track. Sample the simulation bank at its
	// exact clocks and upload an equivalent component-space pose until both keys arrive.
	bool SampleWhileLoading(const UEAnimMotionBank& Bank, const FEAnimSurfaceFrame& Input,
		EAnimRender::FFrame& Frame, int32 First)
	{
		const auto* Base = Bank.FindTake(Input.Base);
		const auto* Layer = Bank.FindTake(Input.Overlay);
		TArray<FTransform> Local, Overlay, Components;
		if (!Base || !Base->Sample(*Bank.Rig, Input.BaseSeconds, Local)) return false;
		if (Layer && (!Layer->Sample(*Bank.Rig, Input.OverlaySeconds, Overlay) ||
			!FEAnimMotion::Compose(*Bank.Rig, *Layer, Overlay, Input.Mask, Input.Weight, Input.bAdditive, Local))) return false;
		if (!FEAnimMotion::BuildComponentPose(*Bank.Rig, Local, Components)) return false;
		const bool bRotate = Input.RotationJoint != INDEX_NONE;
		if (bRotate || Input.ContactWeight > 0)
		{
			const int32 Joint = bRotate ? Input.RotationJoint : Input.ContactJoint;
			FTransform& Goal = Components[Joint];
			if (bRotate) Goal.SetRotation((Input.RotationDelta * Goal.GetRotation()).GetNormalized());
			else Goal.SetTranslation(FMath::Lerp(Goal.GetTranslation(), Input.ContactTarget, double(Input.ContactWeight)));
			for (int32 I = Joint + 1; I < Local.Num(); ++I)
			{
				const int32 Parent = Bank.Rig->Joints[I].Parent;
				if (Parent >= 0) Components[I] = Local[I] * Components[Parent];
			}
		}
		Frame.Poses[First] = FVector4f(Frame.Overrides.Num(), 0, -1, 0);
		for (const auto& Transform : Components)
		{
			const FQuat Q = Transform.GetRotation();
			Frame.Overrides.Emplace(Q.X, Q.Y, Q.Z, Q.W);
			Frame.Overrides.Emplace(FVector3f(Transform.GetTranslation()), 0);
			Frame.Overrides.Emplace(FVector3f(Transform.GetScale3D()), 0);
		}
		return true;
	}
}

bool FEAnimSurfaceStream::Drain(TConstArrayView<FEAnimSurfaceFrame> Inputs, EAnimRender::FFrame& Frame, FString& Error)
{
	check(IsInGameThread());
	if (!Resources || !Resources->World.IsValid() || !BoundBank.IsValid())
	{
		Error = TEXT("Cannot retire an expired page binding.");
		return false;
	}
	if (Frame.Pages)
	{
		// The game thread holds a replayable packet for proxy recreation. Replace
		// its page dependency at the same source clocks, leaving pending draws intact.
		auto Snapshot = Frame;
		const int32 Stride = Snapshot.Poses.Num() / Snapshot.PoseCount;
		TSet<int32> Seen;
		for (int32 I = 0; I < Inputs.Num(); ++I)
		{
			const int32 Pose = int32(Frame.Instances[I * 4 + 1].W) / (3 * Frame.JointCount);
			if (!Inputs[I].ComponentPose.IsEmpty() || Seen.Contains(Pose)) continue;
			Seen.Add(Pose);
			if (!SampleWhileLoading(*BoundBank.Get(), Inputs[I], Snapshot, Pose * Stride))
			{
				Error = TEXT("Cannot retain a replayable pose while draining pages.");
				return false;
			}
		}
		Snapshot.Pages.Reset();
		Frame = MoveTemp(Snapshot);
	}
	Resources->Pump();
	Resources->QueueUploads();
	if (WaitingLease)
	{
		if (!Resources->Uploads.IsEmpty()) return false;
		Resources->Pool->Release(WaitingLease);
		WaitingLease = 0;
		Resources->Pump();
	}
	const auto S = Stats();
	return S.ReservedBytes == 0 && !S.ActiveReads && S.Issued == S.Uploaded + S.Discarded && S.Released == S.Reads;
}

bool FEAnimSurfaceStream::Prepare(TConstArrayView<FEAnimSurfaceFrame> Inputs, EAnimRender::FFrame& Frame, FString& Error)
{
	check(IsInGameThread());
	if (!Resources || !Resources->World.IsValid() || !BoundBank.IsValid() || BoundBank.Get() != Resources->Source->Bank ||
		!Resources->Source->Bank->Rig ||
		Resources->Source->Bank->Rig->Joints.Num() != int32(Frame.JointCount))
	{
		Error = TEXT("The page set or world has changed. Rebind the surface.");
		return false;
	}
	for (const auto& Take : BoundBank->Takes)
	{
		const FString* Expected = Revisions.Find(Take.Id);
		if (!Expected || *Expected != Take.DerivedKey)
		{
			Error = TEXT("The active motion bank was repacked. Rebind the surface.");
			return false;
		}
	}
	Resources->Pump();
	FEAnimPagePool& Pool = *Resources->Pool;
	const auto& Bank = *Resources->Source->Bank;
	const int32 Stride = Frame.Poses.Num() / Frame.PoseCount;
	TArray<int32> Representatives;
	TArray<FEAnimPageRead> Requests;
	// Within a take, the first key determines its successor, including
	// wraparound. Share the two addresses only, never the interpolation
	// factor or pose. Larger key numbers need the original double clock.
	struct FBracket
	{
		int32 A = INDEX_NONE, B = INDEX_NONE;
		bool bCompact = false;
	};
	// Before publication X/Y are either the take index and first key,
	// or the two independent texel addresses of a resident packet.
	TMap<FIntPoint, FBracket> Brackets;
	constexpr float ExactLimit = float(1 << 24);
	Representatives.Reserve(Frame.PoseCount);
	for (int32 I = 0; I < Inputs.Num(); ++I)
	{
		const int32 Index = int32(Frame.Instances[I * 4 + 1].W) / (3 * Frame.JointCount);
		if (Index < Representatives.Num()) continue;
		Representatives.Add(I);
		if (!Inputs[I].ComponentPose.IsEmpty()) continue;
		const auto& Input = Inputs[I];
		for (int32 Layer = 0; Layer < (Input.Overlay.IsNone() ? 1 : 2); ++Layer)
		{
			const FName Id = Layer ? Input.Overlay : Input.Base;
			const FVector4f& Track = Frame.Poses[Index * Stride + Layer];
			if (Track.X < ExactLimit && Track.Y < ExactLimit)
			{
				const FIntPoint Pair(int32(Track.X), int32(Track.Y));
				if (Brackets.Contains(Pair)) continue;
				Brackets.Add(Pair);
			}
			Requests.Add({Id, Layer ? Input.OverlaySeconds : Input.BaseSeconds});
		}
	}
	const uint64 Lease = Requests.IsEmpty() ? 0 : Pool.Reserve(Requests, Error);
	if (!Lease && Requests.Num()) return false;
	if (WaitingLease) Pool.Release(WaitingLease);
	WaitingLease = Lease;
	if (!Lease) return true;
	Resources->QueueUploads();
	TArray<uint64> Tickets;
	const bool bReady = Pool.Resolve(Lease, Tickets);
	TMap<uint64, int32> Offsets;
	TArray<EAnimRender::FPageRef> Pages;
	if (bReady)
	{
		int32 Texels = 0;
		for (uint64 Ticket : Tickets)
		{
			const auto* Found = Resources->Resident.Find(Ticket);
			if (!Found || !EAnimRender::Uploaded(*Found))
			{
				++Resources->Lifetime.PrematureReads;
				Error = TEXT("A promised page has no completed GPU upload.");
				return false;
			}
			const auto& Page = *Found;
			Offsets.Add(Ticket, Texels);
			Pages.Add(Page);
			Texels += EAnimRender::PageSize(Page);
			if (Texels > (1 << 24))
			{
				Error = TEXT("The active page set exceeds 24-bit texel addressing.");
				return false;
			}
		}
	}
	// Resolve a lease's page once per publication. Keep no address across
	// frames, releases or rebinds. The simulation bank remains authoritative.
	TMap<TPair<FName, int32>, int32> Resolved;
	auto PageOffset = [&](FName Id, int32 Page) -> int32
	{
		const TPair<FName, int32> Key(Id, Page);
		if (const int32* Cached = Resolved.Find(Key)) return *Cached;
		const uint64 Ticket = Pool.ResolveKey(Lease, Id, Page);
		const int32* Offset = Offsets.Find(Ticket);
		if (!Offset) return INDEX_NONE;
		Resolved.Add(Key, *Offset);
		return *Offset;
	};
	for (int32 I = 0; I < Representatives.Num(); ++I)
	{
		const auto& Input = Inputs[Representatives[I]];
		if (!Input.ComponentPose.IsEmpty()) continue;
		const int32 First = I * Stride;
		if (!bReady)
		{
			if (!SampleWhileLoading(Bank, Input, Frame, First))
			{
				Error = TEXT("The simulation bank cannot supply an equivalent pose during upload.");
				return false;
			}
			continue;
		}
		for (int32 Layer = 0; Layer < (Input.Overlay.IsNone() ? 1 : 2); ++Layer)
		{
			const FName Id = Layer ? Input.Overlay : Input.Base;
			FVector4f& Track = Frame.Poses[First + Layer];
			FBracket* Cached = Track.X < ExactLimit && Track.Y < ExactLimit
				? Brackets.Find(FIntPoint(int32(Track.X), int32(Track.Y))) : nullptr;
			if (Cached && Cached->A != INDEX_NONE)
			{
				Track.X = Cached->A;
				Track.Y = Cached->B;
				Frame.Poses[First + 3][Layer + 2] = Cached->bCompact ? 1 : 0;
				continue;
			}
			const FEAnimTake* Take = Bank.FindTake(Id);
			FEAnimKeyAddress A, B;
			float Alpha;
			if (!Take || !Take->Addresses(Layer ? Input.OverlaySeconds : Input.BaseSeconds, A, B, Alpha))
			{
				Error = TEXT("The source clock changed during page publication.");
				return false;
			}
			const int32 OffsetA = PageOffset(Take->Id, A.Page);
			const int32 OffsetB = B.Page == A.Page ? OffsetA : PageOffset(Take->Id, B.Page);
			if (OffsetA == INDEX_NONE || OffsetB == INDEX_NONE)
			{
				Error = TEXT("A stale page was discarded before publication.");
				return false;
			}
			const int32 Width = Frame.JointCount * (Take->Scales.IsEmpty() ? 2 : 3);
			Track.X = OffsetA + A.Row * Width;
			Track.Y = OffsetB + B.Row * Width;
			Track.Z = Alpha;
			Frame.Poses[First + 3][Layer + 2] = Take->Scales.IsEmpty() ? 1 : 0;
			if (Cached) *Cached = {int32(Track.X), int32(Track.Y), Take->Scales.IsEmpty()};
		}
	}
	if (bReady)
	{
		Frame.Pages = EAnimRender::GroupPages(MoveTemp(Pages));
		Resources->Reads.Add(Lease, Frame.Pages);
		++Resources->Lifetime.Reads;
		WaitingLease = 0;
	}
	return true;
}
#endif
