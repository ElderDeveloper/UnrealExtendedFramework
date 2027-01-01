// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetLoadSubsystem.h"

#include "Assets/EFAssetDiagnosticsInternal.h"
#if !UE_BUILD_SHIPPING
#include "Messages/EFGameplayTrace.h"
#include "ExtendedFoundationModule.h"
#include "Status/EFServiceStatus.h"
#include "UObject/UObjectIterator.h"
#endif
#include "Engine/GameInstance.h"
#include "Messages/EFMessageSubsystem.h"
#include "Subsystems/SubsystemCollection.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"
#include "Subsystems/EFSubsystems.h"
#include "UObject/StrongObjectPtr.h"

namespace EFAssetMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Completed, "Extended.Assets.Completed", "A tracked group delivered its terminal result.");
}

namespace EFAssetLoadPrivate
{
	static const FName Source(TEXT("Assets"));

	struct FOwner
	{
		TWeakObjectPtr<UObject> Object;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<UGameInstance> Instance;
		FEFAssetRequestOptions Options;
		double Started = 0;
#if !UE_BUILD_SHIPPING
		TSharedPtr<FEFAssetLoadEvent> Trace;
#endif

		bool InWorld(const UWorld* Other) const
		{
			return Options.Scope == EEFAssetLoadScope::World && World.Get() == Other;
		}

		bool CanDeliver() const
		{
			UObject* Context = Object.Get();
			if (!Context || !Instance.IsValid()) return false;
			auto* Game = EF::GetGameInstance(Context);
			if (!Game) Game = Context->GetTypedOuter<UGameInstance>();
			if (Game != Instance.Get()) return false;
			if (Options.Scope == EEFAssetLoadScope::GameInstance) return true;
			UWorld* Current = EF::GetWorld(Context);
			if (!Current) Current = Game->GetWorld();
			return Current && Current == World.Get() && !Current->bIsTearingDown;
		}
	};

	static bool ValidPath(const FSoftObjectPath& Path)
	{
		return Path.IsValid() && !Path.GetAssetPath().GetAssetName().IsNone() && !Path.IsSubobject() &&
			FPackageName::IsValidObjectPath(Path.ToString());
	}
}

struct FEFAssetWork
{
	EFAssetLoadPrivate::FOwner Owner;
	TArray<FEFAssetItem> Items;
	TArray<TStrongObjectPtr<UClass>> Expected;
	TMap<FSoftObjectPath, TStrongObjectPtr<UObject>> Resident;
	TSharedPtr<FStreamableHandle> Handle;
	UEFAssetLoadSubsystem::FCompletion Complete;
	TFunction<void()> Abandoned;
	TArray<FSoftObjectPath> Missing;
	bool bQueued = false;
	bool bQueueFull = false;
	double QueuedAt = 0;
	int32 SubmittedLane = INDEX_NONE;
	bool bOptional = true;
	double QueueMs = -1;
	bool bStarting = true;
	bool bReady = false;
	bool bCancelled = false;
	bool bNoHandle = false;
};

struct FEFAssetRetention
{
	EFAssetLoadPrivate::FOwner Owner;
	double Acquired = 0;
	TMap<FSoftObjectPath, int64> Costs;
	TMap<UObject*, TStrongObjectPtr<UObject>> Objects;
};

#if !UE_BUILD_SHIPPING
namespace EFAssetLoadPrivate
{
	static FEFAssetLoadEvent Describe(const FOwner& SourceOwner, FGuid Session, int64 Id, bool bDetailed)
	{
		FEFAssetLoadEvent E;
		E.Session = Session;
		E.RequestId = Id;
		if (!bDetailed) return E;
		const UWorld* World = SourceOwner.World.Get();
		E.Group = SourceOwner.Options.Group.ToString();
		E.TransitionId = SourceOwner.Options.TransitionId;
		E.Priority = SourceOwner.Options.Priority;
		E.Scope = SourceOwner.Options.Scope == EEFAssetLoadScope::World ? TEXT("World") : TEXT("GameInstance");
		E.Owner = GetPathNameSafe(SourceOwner.Object.Get()).Left(1024);
		E.World = GetNameSafe(World);
		switch (World ? World->GetNetMode() : NM_MAX)
		{
		case NM_Standalone: E.NetMode = TEXT("Standalone"); break;
		case NM_ListenServer: E.NetMode = TEXT("ListenServer"); break;
		case NM_DedicatedServer: E.NetMode = TEXT("DedicatedServer"); break;
		case NM_Client: E.NetMode = TEXT("Client"); break;
		default: E.NetMode = TEXT("Unknown"); break;
		}
		return E;
	}

	static FEFAssetLoadEvent DescribeWork(const FEFAssetWork& Work, FGuid Session, int64 Id, double Current,
		const FEFAssetBatchResult* Batch = nullptr, bool bDetailed = true)
	{
		auto E = bDetailed && Work.Owner.Trace ? *Work.Owner.Trace : Describe(Work.Owner, Session, Id, bDetailed);
		E.Stage = Batch ? TEXT("Completed") : TEXT("Pending");
		E.DurationMs = (Current - Work.Owner.Started) * 1000.0;
		E.QueueMs = Work.bQueued ? (Current - Work.QueuedAt) * 1000.0 : Work.QueueMs;
		E.Code = Batch ? (Batch->Result.IsSuccess() ? FString(TEXT("Ready")) : Batch->Result.Code) :
			FString(Work.bCancelled ? TEXT("Cancelling") : Work.bQueued ? TEXT("Queued") : TEXT("Pending"));
		if (Batch) E.LeaseId = Batch->Lease.Id;
		if (!bDetailed) return E;
		E.TotalItems = Work.Items.Num();
		for (int32 I = 0; I < FMath::Min(E.TotalItems, E.MaxRows); ++I)
		{
			const auto& Item = Work.Items[I];
			auto& Row = E.Items.AddDefaulted_GetRef();
			Row.Path = Item.Path.ToString().Left(1024);
			Row.Expected = GetPathNameSafe(Item.ExpectedClass.Get()).Left(512);
			Row.bClassReference = Item.bClassReference;
			Row.bRequired = Item.bRequired;
			if (Batch)
			{
				const auto& Result = Batch->Items[I];
				Row.Code = Result.bUnset ? TEXT("Unset") : Result.Result.IsSuccess() ? FString(TEXT("Ready")) : Result.Result.Code;
				const UObject* Obj = Result.Object.Get();
				if (!Obj && Result.Result.HasCode(TEXT("TypeMismatch"))) Obj = Item.Path.ResolveObject();
				if (IsValid(Obj))
					Row.Actual = (Item.bClassReference && Obj->IsA<UClass>() ? Obj->GetPathName() : Obj->GetClass()->GetPathName()).Left(512);
			}
		}
		return E;
	}

	static FEFAssetLoadEvent DescribeLease(const FEFAssetRetention& Held, FGuid Session, int64 Id, double Current,
		bool bDetailed = true)
	{
		auto E = bDetailed && Held.Owner.Trace ? *Held.Owner.Trace : Describe(Held.Owner, Session, Id, bDetailed);
		E.LeaseId = Id;
		E.DurationMs = (Current - Held.Acquired) * 1000.0;
		if (!bDetailed) return E;
		E.Stage = TEXT("LiveLease");
		E.Code = TEXT("Retained");
		E.TotalItems = Held.Costs.Num();
		if (!E.Items.IsEmpty()) return E;
		// Inspector opened after acquisition. Resolve only objects already in memory.
		for (const auto& Cost : Held.Costs)
		{
			const auto& Path = Cost.Key;
			if (E.Items.Num() == E.MaxRows) break;
			auto& Row = E.Items.AddDefaulted_GetRef();
			Row.Path = Path.ToString().Left(1024);
			Row.Code = TEXT("Retained");
			if (const auto* Object = Path.ResolveObject(); IsValid(Object))
				Row.Actual = Object->IsA<UClass>() ? Object->GetPathName() : Object->GetClass()->GetPathName();
		}
		return E;
	}
}

TArray<FEFAssetLoadEvent> EFAssets::GetLiveAssets()
{
	check(IsInGameThread());
	TArray<FEFAssetLoadEvent> Out;
	for (TObjectIterator<UEFAssetLoadSubsystem> It; It; ++It)
	{
		if (It->bClosing || !It->Session.IsValid() || It->IsTemplate()) continue;
		const double Current = It->Now();
		for (const auto& Pair : It->Pending)
			Out.Add(EFAssetLoadPrivate::DescribeWork(*Pair.Value, It->Session, Pair.Key, Current));
		for (const auto& Pair : It->Leases)
			Out.Add(EFAssetLoadPrivate::DescribeLease(*Pair.Value, It->Session, Pair.Key, Current));
	}
	for (auto& Event : Out) EFAssetLoadingPrivate::Stamp(Event);
	return Out;
}
#endif

void UEFAssetLoadSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();
	Session = FGuid::NewGuid();
	bClosing = false;
#if !UE_BUILD_SHIPPING
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Assets"), [Weak = TWeakObjectPtr<UEFAssetLoadSubsystem>(this)]
	{
		FEFServiceStatus S;
		if (const auto* Service = Weak.Get())
		{
			const auto Snapshot = Service->GetAssetSnapshot();
			S.State = EEFServiceState::Ready;
			S.Summary = FString::Printf(TEXT("%s [%s]  %d pending, %d leases, %d unique paths, oldest wait %.3fs, %d timeouts"),
				*GetNameSafe(Service->GetWorld()), *Service->Session.ToString().Left(8), Snapshot.PendingRequests,
				Snapshot.ActiveLeases, Snapshot.HeldPaths, Snapshot.OldestWaitSeconds, Snapshot.Timeouts);
			S.Details.Add(TEXT("Queue"), FString::FromInt(Snapshot.QueuedRequests));
			S.Details.Add(TEXT("Retention"), FString::Printf(TEXT("%lld estimated bytes, %d unknown paths, oldest lease %.3fs"),
				Snapshot.KnownBytes, Snapshot.UnknownSizePaths, Snapshot.OldestLeaseSeconds));
			EFAssetMetricsPrivate::AppendStatus(Service->Session, S.Details);
			if (Snapshot.bOverBudget) S.State = EEFServiceState::Degraded;
		}
		return S;
	});
#endif
	WorldCleanup = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::OnWorldCleanup);
}

double UEFAssetLoadSubsystem::Now() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (TestClock) return TestClock();
#endif
	return FPlatformTime::Seconds();
}

FEFAssetRequestId UEFAssetLoadSubsystem::RequestAssets(UObject* Owner, const TArray<FEFAssetItem>& Items,
	const FEFAssetRequestOptions& Options, FCompletion OnComplete, TFunction<void()> OnAbandoned)
{
	if (!IsInGameThread() || bClosing || !IsValid(Owner) || !OnComplete ||
		Options.Lane > EEFAssetLoadLane::Critical || !FMath::IsFinite(Options.TimeoutSeconds) || Options.TimeoutSeconds < 0.f ||
		(Options.Scope != EEFAssetLoadScope::World && Options.Scope != EEFAssetLoadScope::GameInstance)) return {};

	UGameInstance* Game = EF::GetGameInstance(Owner);
	if (!Game) Game = Owner->GetTypedOuter<UGameInstance>();
	if (!Game || Game != GetGameInstance()) return {};
	UWorld* World = EF::GetWorld(Owner);
	if (!World) World = Game->GetWorld();
	if (Options.Scope == EEFAssetLoadScope::World && (!World || World->bIsTearingDown)) return {};

	FEFAssetRequestId Ticket;
	Ticket.Session = Session;
	Ticket.Id = ++NextId;
	auto Work = MakeShared<FEFAssetWork>();
	Work->Owner.Object = Owner;
	Work->Owner.Instance = Game;
	Work->Owner.World = World;
	Work->Owner.Options = Options;
	Work->Owner.Started = Now();
	Work->Complete = MoveTemp(OnComplete);
	Work->Abandoned = MoveTemp(OnAbandoned);
	Work->Items = Items;
	Pending.Add(Ticket.Id, Work);
#if !UE_BUILD_SHIPPING
	if (EFAssetLoadingPrivate::Observed())
	{
		const bool bDetailed = EFAssets::OnAssetEvent().IsBound();
		if (bDetailed)
		{
			Work->Owner.Trace = MakeShared<FEFAssetLoadEvent>(EFAssetLoadPrivate::Describe(Work->Owner, Session, Ticket.Id, true));
			auto& Trace = *Work->Owner.Trace;
			EFGameplayTrace::GetPlaytest(Game, Trace.Playtest, Trace.Attempt, Trace.Step);
		}
		auto E = EFAssetLoadPrivate::DescribeWork(*Work, Session, Ticket.Id, Work->Owner.Started, nullptr, bDetailed);
		E.Stage = TEXT("Requested");
		EFAssetLoadingPrivate::Emit(this, MoveTemp(E));
	}
#endif

	// Preserve row order, but submit each missing path only once. Already resolved assets must
	// survive a GC between submission and delivery, even when nothing else needs loading.
	TSet<FSoftObjectPath> Seen;
	for (const FEFAssetItem& Item : Items)
	{
		Work->bOptional &= !Item.bRequired;
		if (UClass* Expected = Item.ExpectedClass.Get()) Work->Expected.Emplace(Expected);
		if (!EFAssetLoadPrivate::ValidPath(Item.Path) || Seen.Contains(Item.Path)) continue;
		Seen.Add(Item.Path);
		UObject* Loaded = Item.Path.ResolveObject();
		if (IsValid(Loaded)) Work->Resident.FindOrAdd(Item.Path).Reset(Loaded);
		else Work->Missing.Add(Item.Path);
	}

	if (Work->Missing.IsEmpty()) Work->bReady = true;
	else if (Limits.Enabled())
	{
		Work->QueuedAt = Now();
		Work->bQueued = true;
		DrainQueue();
		// Check after admission so that a full background backlog cannot block a reserved slot.
		if (Work->bQueued)
		{
			int32 Waiting = 0;
			for (const auto& Pair : Pending)
				if (Pair.Value->bQueued && !Pair.Value->bCancelled) ++Waiting;
			if (Waiting > Limits.MaxQueued)
			{
				Work->bQueued = false;
				Work->bQueueFull = Work->bNoHandle = true;
				Work->Missing.Empty();
			}
#if !UE_BUILD_SHIPPING
			else EFAssetMetricsPrivate::QueueDepth(Session, Waiting);
#endif
		}
	}
	else StartIO(Ticket.Id, Work);
	Work->bStarting = false;
	if (!Pending.Contains(Ticket.Id) || bClosing) return {};
	StartTicker();
	return Ticket;
}

bool UEFAssetLoadSubsystem::ConfigureLoadLimits(const FEFAssetLoadLimits& NewLimits)
{
	const int64 Reserved = int64(NewLimits.ReservedNormal) + NewLimits.ReservedCritical;
	if (!IsInGameThread() || bClosing || !Pending.IsEmpty() || NewLimits.MaxConcurrent < 0 || NewLimits.MaxQueued < 0 ||
		NewLimits.ReservedCritical < 0 || NewLimits.ReservedNormal < 0 ||
		(Reserved && Reserved >= NewLimits.MaxConcurrent) || NewLimits.BudgetBytes < 0 ||
		!FMath::IsFinite(NewLimits.AgeSeconds) || NewLimits.AgeSeconds < 0 ||
		(NewLimits.Enabled() && (NewLimits.AgeSeconds == 0 || NewLimits.MaxQueued == 0))) return false;
	Limits = NewLimits;
	CheckBudget();
	return true;
}

void UEFAssetLoadSubsystem::CheckBudget()
{
	const bool bReached = Limits.BudgetBytes > 0 && GetAssetSnapshot().bOverBudget;
#if !UE_BUILD_SHIPPING
	if (bReached && !bOverBudget)
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("Foundation asset estimates reached the %lld byte budget. Deferring optional preloads."),
			Limits.BudgetBytes);
	}
#endif
	bOverBudget = bReached;
}

void UEFAssetLoadSubsystem::DrainQueue()
{
	if (!Limits.Enabled() || bDraining || bClosing) return;
	TGuardValue<bool> Guard(bDraining, true);
	struct FCandidate
	{
		int64 Id;
		int32 Lane, Priority;
	};
	TArray<FCandidate> Ready;
	const double Current = Now();
	int32 Active = 0, NonCritical = 0, Background = 0;
	auto Occupy = [&](int32 Lane)
	{
		++Active;
		if (Lane < 2) ++NonCritical;
		if (Lane < 1) ++Background;
	};
	for (const auto& Pair : Pending)
	{
		const auto& Work = *Pair.Value;
		if (Work.bCancelled || Work.bReady || Work.bNoHandle) continue;
		if (Work.SubmittedLane != INDEX_NONE)
		{
			Occupy(Work.SubmittedLane);
			continue;
		}
		if (!Work.bQueued) continue;
		const auto& Options = Work.Owner.Options;
		const double Age = (Current - Work.Owner.Started) / Limits.AgeSeconds;
		if (bOverBudget && Work.bOptional && Age < 1) continue;
		// Promotion eventually beats even a continuous stream of high-priority requests.
		const int32 Promoted = Age >= 3 ? 3 : FMath::Min(2, int32(Options.Lane) + int32(Age));
		Ready.Add(FCandidate{Pair.Key, Promoted, Promoted == 3 ? 0 : Options.Priority});
	}
	Ready.Sort([](const FCandidate& A, const FCandidate& B)
	{
		if (A.Lane != B.Lane) return A.Lane > B.Lane;
		if (A.Priority != B.Priority) return A.Priority > B.Priority;
		return A.Id < B.Id;
	});
	for (const auto& Choice : Ready)
	{
		if (bClosing || (Limits.MaxConcurrent && Active >= Limits.MaxConcurrent)) break;
		if (Limits.MaxConcurrent)
		{
			const int32 Shared = Limits.MaxConcurrent - Limits.ReservedCritical;
			if (Choice.Lane < 2 && NonCritical >= Shared) continue;
			if (Choice.Lane < 1 && Background >= Shared - Limits.ReservedNormal) continue;
		}
		const auto Work = Pending.FindRef(Choice.Id);
		if (!Work || !Work->bQueued || Work->bCancelled || !Work->Owner.CanDeliver()) continue;
		const float Timeout = Work->Owner.Options.TimeoutSeconds;
		if (Timeout > 0 && Now() - Work->Owner.Started >= Timeout) continue;
		Work->SubmittedLane = Choice.Lane;
		StartIO(Choice.Id, Work);
		if (!Work->bReady && !Work->bNoHandle && !Work->bCancelled) Occupy(Choice.Lane);
	}
}

void UEFAssetLoadSubsystem::StartIO(int64 Id, TSharedPtr<FEFAssetWork> Work)
{
	// A free slot on the initial admission pass never puts the request on the waiting list.
	const bool bWaited = Work->bQueued && !Work->bStarting;
	TGuardValue<bool> Guard(Work->bStarting, true);
	if (Work->bQueued)
	{
		Work->bQueued = false;
		if (bWaited) Work->QueueMs = (Now() - Work->QueuedAt) * 1000.0;
#if !UE_BUILD_SHIPPING
		if (bWaited && EFAssetMetricsPrivate::Enabled())
			EFAssetMetricsPrivate::QueueDepth(Session, GetAssetSnapshot().QueuedRequests);
#endif
		// Another request could have satisfied this one while it was waiting.
		Work->Missing.RemoveAll([&](const FSoftObjectPath& Path)
		{
			UObject* Object = Path.ResolveObject();
			if (!IsValid(Object)) return false;
			Work->Resident.FindOrAdd(Path).Reset(Object);
			return true;
		});
		if (Work->Missing.IsEmpty())
		{
			Work->bReady = true;
			return;
		}
	}
	const auto Notify = [Weak = TWeakObjectPtr<UEFAssetLoadSubsystem>(this), Id](bool bCancelled)
	{
		if (auto* Self = Weak.Get()) Self->Signal(Id, bCancelled);
	};
#if WITH_DEV_AUTOMATION_TESTS
	if (TestStart)
	{
		Work->bNoHandle = !TestStart(Work->Missing, Notify);
		return;
	}
#endif
	Work->Handle = EFAssetLoadingPrivate::Submit(MoveTemp(Work->Missing), [Notify]() { Notify(false); }, Work->Owner.Options.Priority);
	Work->bNoHandle = !Work->Handle;
	if (Work->Handle)
	{
		if (Work->Handle->WasCanceled()) Work->bCancelled = true;
		else if (Work->Handle->IsLoadingInProgress())
			Work->Handle->BindCancelDelegate(FStreamableDelegate::CreateLambda([Notify]() { Notify(true); }));
		else Work->bReady = true;
	}
}

void UEFAssetLoadSubsystem::Signal(int64 Id, bool bCancelled)
{
	if (const auto* Work = Pending.Find(Id))
	{
		(*Work)->bCancelled |= bCancelled;
		(*Work)->bReady = true;
	}
}

bool UEFAssetLoadSubsystem::CancelRequest(FEFAssetRequestId Request)
{
	if (!IsInGameThread() || bClosing || Request.Session != Session) return false;
	auto* Found = Pending.Find(Request.Id);
	if (!Found || (*Found)->bCancelled) return false;
	const auto Work = *Found;
	Work->bCancelled = true;
	if (Work->Handle && Work->Handle->IsActive()) Work->Handle->CancelHandle();
	return true;
}

bool UEFAssetLoadSubsystem::ReleaseLease(FEFAssetLease Lease)
{
	if (!IsInGameThread() || bClosing || Lease.Session != Session || !Leases.Contains(Lease.Id)) return false;
	DropLease(Lease.Id, TEXT("Explicit"));
	return true;
}

void UEFAssetLoadSubsystem::DropLease(int64 Id, const TCHAR* Reason)
{
	TSharedPtr<FEFAssetRetention> Held;
	if (!Leases.RemoveAndCopyValue(Id, Held)) return;
	CheckBudget();
#if !UE_BUILD_SHIPPING
	if (EFAssetLoadingPrivate::Observed())
	{
		auto E = EFAssetLoadPrivate::DescribeLease(*Held, Session, Id, Now(), EFAssets::OnAssetEvent().IsBound());
		E.Stage = TEXT("Released");
		E.Code = Reason;
		EFAssetLoadingPrivate::Emit(this, MoveTemp(E));
	}
#endif
}

void UEFAssetLoadSubsystem::StartTicker()
{
	if (Ticker.IsValid()) return;
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float Delta)
	{
		if (TickAssets(Delta)) return true;
		Ticker.Reset();
		return false;
	}));
}

bool UEFAssetLoadSubsystem::TickAssets(float)
{
	if (bClosing) return false;
	if (bPumping) return true;
	TGuardValue<bool> Guard(bPumping, true);
	// Snapshot IDs before any callback. A callback may create work, release a lease or tear down PIE.
	TArray<int64> Requests;
	Pending.GetKeys(Requests);
	TArray<int64> Expired;
	for (const auto& Pair : Leases)
		if (!Pair.Value->Owner.CanDeliver()) Expired.Add(Pair.Key);
	for (int64 Id : Expired) DropLease(Id, TEXT("OwnerOrWorldLost"));
	for (int64 Id : Requests)
	{
		if (bClosing) break;
		const auto* Entry = Pending.Find(Id);
		if (!Entry || (*Entry)->bStarting) continue;
		const auto Work = *Entry;
		const float Limit = Work->Owner.Options.TimeoutSeconds;
		const bool bAbandon = !Work->Owner.CanDeliver();
		if (Work->Handle && Work->Handle->WasCanceled()) Work->bCancelled = true;
		if (bAbandon || Work->bReady || Work->bCancelled || Work->bNoHandle ||
			(Limit > 0 && Now() - Work->Owner.Started >= Limit)) Finish(Id, bAbandon);
	}
	DrainQueue();
	return !bClosing && (!Pending.IsEmpty() || !Leases.IsEmpty());
}

void UEFAssetLoadSubsystem::Finish(int64 Id, bool bAbandon)
{
	using namespace EFAssetLoadPrivate;
	TSharedPtr<FEFAssetWork> Work;
	if (!Pending.RemoveAndCopyValue(Id, Work)) return;
	const float Limit = Work->Owner.Options.TimeoutSeconds;
	const bool bExpired = Limit > 0 && Now() - Work->Owner.Started >= Limit;
	if (bAbandon || Work->bCancelled || bExpired)
	{
		if (Work->Handle && Work->Handle->IsActive()) Work->Handle->CancelHandle();
		if (bAbandon)
		{
#if !UE_BUILD_SHIPPING
			if (EFAssetLoadingPrivate::Observed())
			{
				auto E = DescribeWork(*Work, Session, Id, Now(), nullptr, EFAssets::OnAssetEvent().IsBound());
				E.Stage = TEXT("Abandoned");
				E.Code = bClosing ? TEXT("Shutdown") : !Work->Owner.Object.IsValid() ? TEXT("OwnerLost") : TEXT("WorldCleanup");
				EFAssetLoadingPrivate::Emit(this, MoveTemp(E));
			}
#endif
			if (Work->Abandoned) Work->Abandoned();
			return;
		}
	}

	FEFAssetBatchResult Batch;
	Batch.RequestId.Session = Session;
	Batch.RequestId.Id = Id;
	Batch.Result = FEFResult::Success(Source);
	if (Work->bCancelled) Batch.Result = FEFResult::Cancelled(Source);
	else if (bExpired)
	{
		++TimeoutCount;
		Batch.Result = FEFResult::TimedOut(Source, Limit);
	}

	auto Retained = MakeShared<FEFAssetRetention>();
	Retained->Owner = Work->Owner;
	Batch.Items.Reserve(Work->Items.Num());
	for (const FEFAssetItem& Item : Work->Items)
	{
		FEFAssetItemResult& Row = Batch.Items.AddDefaulted_GetRef();
		Row.Path = Item.Path;
		Row.Result = FEFResult::Success(Source);
		if (Work->bCancelled || bExpired)
		{
			Row.Result = Batch.Result;
			continue;
		}
		if (Item.Path.IsNull() && !Item.bRequired) Row.bUnset = true;
		else if (!ValidPath(Item.Path))
			Row.Result = FEFResult::InvalidArgument(Source, TEXT("Expected a top-level object or class path."));
		else
		{
			// A resident reference protects against GC, not a rename or replacement.
			UObject* Object = Item.Path.ResolveObject();
			const UClass* Expected = Item.ExpectedClass.Get();
			const UClass* Class = Item.bClassReference ? Cast<UClass>(Object) : nullptr;
			if (!IsValid(Object))
			{
				Row.Result = Work->bNoHandle ? FEFResult::NotAvailable(Source, Work->bQueueFull ? TEXT("Asset queue capacity") : TEXT("Streamable handle")) :
					FEFResult::Failure(Source, TEXT("NotFound"), TEXT("Asset did not resolve."));
			}
			else if (Item.bClassReference ? (!Class || (Expected && !Class->IsChildOf(Expected))) :
				(Expected && !Object->IsA(Expected)))
			{
				Row.Result = FEFResult::Failure(Source, TEXT("TypeMismatch"), TEXT("Asset does not match the requested type."));
			}
			else
			{
				Row.Object = Object;
				int64& Cost = Retained->Costs.FindOrAdd(Item.Path, int64(-1));
				Cost = FMath::Max(Cost, Item.EstimatedBytes);
				Retained->Objects.FindOrAdd(Object).Reset(Object);
			}
		}
		if (Row.Result.IsSuccess()) continue;
		if (!Item.bRequired) ++Batch.OptionalFailures;
		else if (Batch.Result.IsSuccess()) Batch.Result = Row.Result;
	}

	if (Batch.Result.IsSuccess() && !Retained->Objects.IsEmpty())
	{
		Batch.Lease.Session = Session;
		Batch.Lease.Id = Id;
		Retained->Acquired = Now();
		Leases.Add(Id, Retained);
		CheckBudget();
	}
	// Even if a callback immediately releases the lease, local strong references protect
	// other rows throughout delivery. No streamable handle escapes the subsystem.
	Work->Handle.Reset();
#if !UE_BUILD_SHIPPING
	if (EFAssetLoadingPrivate::Observed())
	{
		auto E = DescribeWork(*Work, Session, Id, Now(), &Batch, EFAssets::OnAssetEvent().IsBound());
		if (Batch.Lease.IsValid() && Retained->Owner.Trace)
		{
			TSet<FSoftObjectPath> Recorded;
			for (int32 I = 0; I < E.Items.Num(); ++I)
			{
				const auto& Row = Batch.Items[I];
				if (!Row.Object.IsValid() || Recorded.Contains(Row.Path)) continue;
				Recorded.Add(Row.Path);
				Retained->Owner.Trace->Items.Add(E.Items[I]);
			}
		}
		EFAssetLoadingPrivate::Emit(this, MoveTemp(E));
	}
#endif
	Work->Complete(Batch);

	// The owner's callback gets the lease first. A message listener may initiate travel or deinitialize us.
	if (bClosing || !Work->Owner.CanDeliver() || Work->Owner.Instance.Get() != GetGameInstance()) return;
	if (UEFMessageSubsystem* Bus = GetGameInstance()->GetSubsystem<UEFMessageSubsystem>())
	{
		FEFAssetCompletedMessage Outcome;
		Outcome.Session = Batch.RequestId.Session;
		Outcome.RequestId = Id;
		Outcome.Group = Work->Owner.Options.Group;
		Outcome.bSuccess = Batch.Result.IsSuccess();
		Outcome.Code = Batch.Result.Code;
		Outcome.OptionalFailures = Batch.OptionalFailures;
		Bus->PublishFrom(this, EFAssetMessages::Completed, Outcome);
	}
}

void UEFAssetLoadSubsystem::OnWorldCleanup(UWorld* World, bool, bool)
{
	TArray<int64> Requests, Held;
	for (const auto& Pair : Pending) if (Pair.Value->Owner.InWorld(World)) Requests.Add(Pair.Key);
	for (const auto& Pair : Leases) if (Pair.Value->Owner.InWorld(World)) Held.Add(Pair.Key);
	for (int64 Id : Held) DropLease(Id, TEXT("WorldCleanup"));
	for (int64 Id : Requests) Finish(Id, true);
}

void UEFAssetLoadSubsystem::Deinitialize()
{
	bClosing = true;
	FWorldDelegates::OnWorldCleanup.Remove(WorldCleanup);
	if (Ticker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	Ticker.Reset();
	TArray<int64> Requests;
	Pending.GetKeys(Requests);
	for (int64 Id : Requests) Finish(Id, true);
	TArray<int64> Held;
	Leases.GetKeys(Held);
	for (int64 Id : Held) DropLease(Id, TEXT("Shutdown"));
#if !UE_BUILD_SHIPPING
	EFAssetMetricsPrivate::Forget(Session);
	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;
#endif
	Session.Invalidate();
	Super::Deinitialize();
}

FEFAssetSnapshot UEFAssetLoadSubsystem::GetAssetSnapshot() const
{
	check(IsInGameThread());
	FEFAssetSnapshot Snapshot;
	Snapshot.Timeouts = TimeoutCount;
	Snapshot.PendingRequests = Pending.Num();
	Snapshot.ActiveLeases = Leases.Num();
	const double Current = Now();
	for (const auto& Pair : Pending)
	{
		if (Pair.Value->bQueued && !Pair.Value->bCancelled) ++Snapshot.QueuedRequests;
		Snapshot.OldestWaitSeconds = FMath::Max(Snapshot.OldestWaitSeconds, Current - Pair.Value->Owner.Started);
	}
	TMap<FSoftObjectPath, int64> Costs;
	for (const auto& Pair : Leases)
	{
		Snapshot.OldestLeaseSeconds = FMath::Max(Snapshot.OldestLeaseSeconds, Current - Pair.Value->Acquired);
		for (const auto& Entry : Pair.Value->Costs)
		{
			int64& Bytes = Costs.FindOrAdd(Entry.Key, int64(-1));
			Bytes = FMath::Max(Bytes, Entry.Value);
		}
	}
	Snapshot.HeldPaths = Costs.Num();
	for (const auto& Entry : Costs)
	{
		if (Entry.Value < 0) ++Snapshot.UnknownSizePaths;
		else Snapshot.KnownBytes += FMath::Min(MAX_int64 - Snapshot.KnownBytes, Entry.Value);
	}
	Snapshot.bOverBudget = Limits.BudgetBytes > 0 && Snapshot.KnownBytes >= Limits.BudgetBytes;
	return Snapshot;
}
