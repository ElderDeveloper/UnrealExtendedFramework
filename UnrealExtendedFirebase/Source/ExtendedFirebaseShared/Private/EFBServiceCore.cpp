// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBServiceCore.h"

#include "Async/Async.h"
#include "EFBLog.h"

FEFBCircuitBreaker::FEFBCircuitBreaker(int32 InFailureThreshold, double InOpenDurationSeconds, TSharedPtr<IEFBClock> InClock)
	: FailureThreshold(FMath::Max(InFailureThreshold, 1))
	, OpenDurationSeconds(FMath::Max(InOpenDurationSeconds, 1.0))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
}

void FEFBCircuitBreaker::Configure(int32 InFailureThreshold, double InOpenDurationSeconds)
{
	FailureThreshold = FMath::Max(InFailureThreshold, 1);
	OpenDurationSeconds = FMath::Max(InOpenDurationSeconds, 1.0);
}

bool FEFBCircuitBreaker::AllowRequest()
{
	bool bUnusedProbe = false;
	return AllowRequest(bUnusedProbe);
}

bool FEFBCircuitBreaker::AllowRequest(bool& bOutWasHalfOpenProbe)
{
	bOutWasHalfOpenProbe = false;
	if (!bIsOpen)
	{
		return true;
	}

	const double Now = Clock->NowMonotonicSeconds();
	if (Now < OpenUntilMonotonic)
	{
		return false;
	}

	// Half-open: permit exactly one probe request (§11.10).
	if (bProbeInFlight)
	{
		return false;
	}
	bProbeInFlight = true;
	bOutWasHalfOpenProbe = true;
	return true;
}

void FEFBCircuitBreaker::CancelProbe()
{
	bProbeInFlight = false;
}

void FEFBCircuitBreaker::RecordSuccess()
{
	const bool bWasOpen = bIsOpen;
	ConsecutiveFailures = 0;
	bIsOpen = false;
	bProbeInFlight = false;
	OpenUntilMonotonic = 0.0;
	if (bWasOpen && OnStateChanged)
	{
		OnStateChanged(false);
	}
}

void FEFBCircuitBreaker::RecordFailure(bool bCountsForBreaker)
{
	if (!bCountsForBreaker)
	{
		// A non-breaker response (e.g. 400 or 404) proves the service answered: reset the consecutive streak
		// and close the breaker if this was the half-open probe (§11.10).
		ConsecutiveFailures = 0;
		if (bProbeInFlight)
		{
			RecordSuccess();
		}
		return;
	}

	++ConsecutiveFailures;
	if (bProbeInFlight)
	{
		bProbeInFlight = false;
		bIsOpen = true;
		OpenUntilMonotonic = Clock->NowMonotonicSeconds() + OpenDurationSeconds;
		return;
	}

	if (!bIsOpen && ConsecutiveFailures >= FailureThreshold)
	{
		bIsOpen = true;
		bProbeInFlight = false;
		OpenUntilMonotonic = Clock->NowMonotonicSeconds() + OpenDurationSeconds;
		if (OnStateChanged)
		{
			OnStateChanged(true);
		}
	}
}

bool FEFBCircuitBreaker::IsOpen() const
{
	if (!bIsOpen)
	{
		return false;
	}
	return Clock->NowMonotonicSeconds() < OpenUntilMonotonic || bProbeInFlight;
}

void FEFBCircuitBreaker::Reset()
{
	const bool bWasOpen = bIsOpen;
	ConsecutiveFailures = 0;
	bIsOpen = false;
	bProbeInFlight = false;
	OpenUntilMonotonic = 0.0;
	if (bWasOpen && OnStateChanged)
	{
		OnStateChanged(false);
	}
}

FEFBServiceCore::FEFBServiceCore(EEFBService InService, TSharedPtr<IEFBClock> InClock)
	: Service(InService)
	, Lifetime(MakeShared<FEFBLifetime, ESPMode::ThreadSafe>())
	, CircuitBreaker(5, 30.0, InClock)
{
}

FEFBServiceCore::~FEFBServiceCore()
{
	Shutdown();
}

void FEFBServiceCore::PostToGameThread(TFunction<void()> Work)
{
	if (!Work || !Lifetime->IsAlive())
	{
		return;
	}

	TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> CapturedLifetime = Lifetime;
	AsyncTask(ENamedThreads::GameThread, [CapturedLifetime, Work = MoveTemp(Work)]() mutable
	{
		if (CapturedLifetime->IsAlive())
		{
			Work();
		}
	});
}

int64 FEFBServiceCore::DeferToNextTick(TFunction<void()> Callback, TFunction<void()> OnCancel)
{
	const int64 EntryId = ++NextId;
	if (!IsAlive())
	{
		// Core is already shutting down/dead: deliver OnCancel on the next game-thread tick without
		// relying on WeakSelf staying alive so calls made from Shutdown() callbacks always answer Cancelled (§11.1).
		TFunction<void()> CancelCopy = MoveTemp(OnCancel);
		if (CancelCopy)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([CancelCopy = MoveTemp(CancelCopy)](float) mutable
			{
				if (CancelCopy)
				{
					CancelCopy();
				}
				return false;
			}));
		}
		return EntryId;
	}

	FDeferredEntry& Entry = DeferredEntries.Add(EntryId);
	Entry.Id = EntryId;
	Entry.Callback = MoveTemp(Callback);
	Entry.OnCancel = MoveTemp(OnCancel);

	TWeakPtr<FEFBServiceCore> WeakSelf = AsShared();
	Entry.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[WeakSelf, EntryId](float)
		{
			if (const TSharedPtr<FEFBServiceCore> Self = WeakSelf.Pin())
			{
				FDeferredEntry Moved;
				if (Self->DeferredEntries.RemoveAndCopyValue(EntryId, Moved))
				{
					if (Self->IsAlive())
					{
						if (Moved.Callback)
						{
							Moved.Callback();
						}
					}
					else if (Moved.OnCancel)
					{
						Moved.OnCancel();
					}
				}
			}
			return false;
		}));

	return EntryId;
}

int64 FEFBServiceCore::RegisterCancelable(TFunction<void()> CancelFn)
{
	const int64 Handle = ++NextId;
	if (CancelFn)
	{
		PendingCancelables.Add(Handle, MoveTemp(CancelFn));
	}
	return Handle;
}

void FEFBServiceCore::UnregisterCancelable(int64 Handle)
{
	PendingCancelables.Remove(Handle);
}

void FEFBServiceCore::CancelAllPending()
{
	// Loop so any cancelables or deferred callbacks registered re-entrantly during shutdown are also flushed (§11.1).
	int32 SafetyPasses = 0;
	while ((!PendingCancelables.IsEmpty() || !DeferredEntries.IsEmpty()) && ++SafetyPasses <= 16)
	{
		TMap<int64, TFunction<void()>> ToCancel = MoveTemp(PendingCancelables);
		PendingCancelables.Reset();
		for (TPair<int64, TFunction<void()>>& Pair : ToCancel)
		{
			if (Pair.Value)
			{
				Pair.Value();
			}
		}

		TMap<int64, FDeferredEntry> ToFlush = MoveTemp(DeferredEntries);
		DeferredEntries.Reset();
		for (TPair<int64, FDeferredEntry>& Pair : ToFlush)
		{
			if (Pair.Value.TickerHandle.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(Pair.Value.TickerHandle);
			}
			if (Pair.Value.OnCancel)
			{
				Pair.Value.OnCancel();
			}
		}
	}
}

void FEFBServiceCore::Shutdown()
{
	if (!Lifetime->IsAlive())
	{
		return;
	}
	Lifetime->Kill();
	CancelAllPending();
}

bool FEFBServiceCore::CheckGameThread(FEFBError& OutError) const
{
	if (IsInGameThread())
	{
		return true;
	}
#if EFB_ALLOW_DEV_FEATURES
	ensureMsgf(false, TEXT("UnrealExtendedFirebase: public API on service %s called off the game thread."), EFBTypes::ServiceToString(Service));
#endif
	OutError = FEFBError::InvalidArgument(Service, TEXT("Firebase public calls must be made on the game thread."));
	return false;
}
