// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBDatabaseSubsystem.h"

#include "EFBAppSubsystem.h"
#include "Native/EFBNativeBackends.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBSettings.h"
#include "Rest/EFBRestDatabaseBackend.h"
#include "Subsystems/EFSubsystems.h"
#include <atomic>

namespace EFBDatabaseSubPrivate
{
	int32 CountPathDepth(const FString& Path)
	{
		TArray<FString> Segments;
		Path.ParseIntoArray(Segments, TEXT("/"), true);
		return Segments.Num();
	}

	FEFBError ValidatePriorityValue(const FEFBValue& Priority)
	{
		switch (Priority.GetType())
		{
		case EEFBValueType::Null:
		case EEFBValueType::Integer:
			return FEFBError::Ok(EEFBService::Database);
		case EEFBValueType::Double:
			if (!FMath::IsFinite(Priority.AsDouble()))
			{
				return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database priority cannot be NaN or Infinity."));
			}
			return FEFBError::Ok(EEFBService::Database);
		case EEFBValueType::String:
			return EFBChecks::ValidateDatabaseValue(Priority);
		default:
			return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database priority must be null, number, or string."));
		}
	}

	FEFBError ValidateUpdatesMap(const FString& BasePath, const TMap<FString, FEFBValue>& Updates)
	{
		const int32 BaseDepth = CountPathDepth(BasePath);
		for (const TPair<FString, FEFBValue>& Pair : Updates)
		{
			const FEFBError KeyPathErr = EFBChecks::ValidateDatabasePath(Pair.Key, /*bAllowEmptyRoot=*/false);
			if (!KeyPathErr.IsOk())
			{
				return KeyPathErr;
			}
			const int32 RelDepth = CountPathDepth(Pair.Key);
			if (BaseDepth + RelDepth > EFBChecks::MaxDatabaseDepth)
			{
				return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database update path exceeds maximum nesting depth."));
			}
			const FEFBError ValErr = EFBChecks::ValidateDatabaseValue(Pair.Value, BaseDepth + RelDepth);
			if (!ValErr.IsOk())
			{
				return ValErr;
			}
		}
		if (Updates.Num() > 0)
		{
			const FString Serialized = EFBCodecs::ValueToDatabaseJsonString(FEFBValue::MakeMap(Updates));
			const FTCHARToUTF8 Utf8(*Serialized);
			if (Utf8.Length() > EFBChecks::MaxDatabaseWriteBytes)
			{
				return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database multi-path update exceeds 16 MiB write limit."));
			}
		}
		return FEFBError::Ok(EEFBService::Database);
	}
}

UEFBDatabaseSubsystem* UEFBDatabaseSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBDatabaseSubsystem>(WorldContextObject);
}

void UEFBDatabaseSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();

	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		SignOutHandle = App->OnBeforeSignOut.AddUObject(this, &UEFBDatabaseSubsystem::HandleBeforeSignOut);
		ResumeHandle = App->OnClockGapOrResume.AddUObject(this, &UEFBDatabaseSubsystem::HandleResume);
	}
}

void UEFBDatabaseSubsystem::Deinitialize()
{
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (SignOutHandle.IsValid()) { App->OnBeforeSignOut.Remove(SignOutHandle); SignOutHandle.Reset(); }
		if (ResumeHandle.IsValid()) { App->OnClockGapOrResume.Remove(ResumeHandle); ResumeHandle.Reset(); }
	}
	if (Backend.IsValid())
	{
		const int32 Remaining = Backend->GetActiveListenerCount();
		Backend->RemoveAllListeners(/*bNotifyCancelled=*/false);
		if (Remaining > 0)
		{
			if (UEFBAppSubsystem* App = GetAppSubsystem()) App->AdjustActiveListenerCount(-Remaining);
		}
		Backend.Reset();
	}
	Super::Deinitialize();
}

void UEFBDatabaseSubsystem::SetBackend(TSharedPtr<IEFBDatabaseBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
}

TSharedPtr<IEFBDatabaseBackend> UEFBDatabaseSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid()) return Backend;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady()) return nullptr;

	const FString DbUrl = App->GetActiveOptions().DatabaseUrl;
	if (App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		Backend = EFBNativeBackends::CreateDatabaseBackend(
			App->GetAppName(), DbUrl, App->GetActiveOptions().ProjectId,
			App->GetEmulatorConfig(), App->GetServerClock(), ServiceCore.ToSharedRef());
	}
	if (!Backend.IsValid())
	{
		if (DbUrl.IsEmpty()) return nullptr;
		const UEFBSettings* Settings = UEFBSettings::Get();
		Backend = MakeShared<FEFBRestDatabaseBackend>(
			DbUrl,
			App->GetRestClient(),
			App->GetClock(),
			Settings ? Settings->MaxRestListenersPerHost : 8,
			Settings ? Settings->StreamKeepAliveTimeoutSeconds : 90.f);
	}
	return Backend;
}

FEFBBackendCapabilities UEFBDatabaseSubsystem::GetCapabilities() const
{
	if (Backend.IsValid()) return Backend->GetCapabilities();
	FEFBBackendCapabilities Caps;
	Caps.bSupportsListeners = true;
	if (const UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (App->GetActiveBackend() == EEFBActiveBackend::Native)
		{
			const UEFBSettings* Settings = UEFBSettings::Get();
			Caps.bSupportsOfflineCache = Settings ? Settings->bEnableDatabasePersistence : false;
			Caps.bSupportsOnDisconnect = true;
		}
	}
	return Caps;
}

FEFBValue UEFBDatabaseSubsystem::MakeServerTimestampSentinel()
{
	TMap<FString, FEFBValue> Map;
	Map.Add(TEXT(".sv"), FEFBValue::MakeString(TEXT("timestamp")));
	return FEFBValue::MakeMap(MoveTemp(Map));
}

void UEFBDatabaseSubsystem::HandleBeforeSignOut(bool)
{
	if (Backend.IsValid())
	{
		// RemoveAllListeners(true) notifies each listener wrapper with Cancelled,
		// where its once-guarded DecrementOnce() adjusts App->ActiveListenerCount cleanly.
		Backend->RemoveAllListeners(/*bNotifyCancelled=*/true);
	}
}

void UEFBDatabaseSubsystem::HandleResume()
{
	if (Backend.IsValid())
	{
		Backend->NotifyResumeFromBackground();
	}
}

void UEFBDatabaseSubsystem::GetValue(const FString& Path, FOnSnapshot OnDone, bool bShallow)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); })) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk()) { DeferError(PathErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, OnDone, bShallow]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->GetValue(Path, OnDone, bShallow);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), FEFBDatabaseSnapshot());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); })) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }
	BE->GetValue(Path, MoveTemp(OnDone), bShallow);
}

void UEFBDatabaseSubsystem::Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, FOnSnapshot OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); })) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError QErr = PathErr.IsOk() ? EFBChecks::ValidateDatabaseQuery(QuerySpec) : PathErr;
	if (!QErr.IsOk()) { DeferError(QErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, QuerySpec, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->Query(Path, QuerySpec, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), FEFBDatabaseSnapshot());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); })) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }
	BE->Query(Path, QuerySpec, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::SetValue(const FString& Path, const FEFBValue& Value, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError ValErr = PathErr.IsOk() ? EFBChecks::ValidateDatabaseValue(Value, EFBDatabaseSubPrivate::CountPathDepth(Path)) : PathErr;
	if (!ValErr.IsOk()) { DeferError(ValErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Value, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->SetValue(Path, Value, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), MoveTemp(OnDone)); return; }
	BE->SetValue(Path, Value, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError UpdatesErr = PathErr.IsOk() ? EFBDatabaseSubPrivate::ValidateUpdatesMap(Path, Updates) : PathErr;
	if (!UpdatesErr.IsOk()) { DeferError(UpdatesErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Updates, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->UpdateChildren(Path, Updates, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), MoveTemp(OnDone)); return; }
	BE->UpdateChildren(Path, Updates, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::PushValue(const FString& Path, const FEFBValue& Value, FOnPush OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError ValErr = PathErr.IsOk() ? EFBChecks::ValidateDatabaseValue(Value, EFBDatabaseSubPrivate::CountPathDepth(Path) + 1) : PathErr;
	if (!ValErr.IsOk()) { DeferError(ValErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Value, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->PushValue(Path, Value, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	BE->PushValue(Path, Value, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::RemoveValue(const FString& Path, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, false);
	if (!PathErr.IsOk()) { DeferError(PathErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->RemoveValue(Path, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), MoveTemp(OnDone)); return; }
	BE->RemoveValue(Path, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::SetPriority(const FString& Path, const FEFBValue& Priority, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError PrioErr = PathErr.IsOk() ? EFBDatabaseSubPrivate::ValidatePriorityValue(Priority) : PathErr;
	if (!PrioErr.IsOk()) { DeferError(PrioErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Priority, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->SetPriority(Path, Priority, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), MoveTemp(OnDone)); return; }
	BE->SetPriority(Path, Priority, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::RunTransaction(const FString& Path, FTransactionMutator Mutator, FOnSnapshot OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); })) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk() || !Mutator)
	{
		DeferError(!PathErr.IsOk() ? PathErr : FEFBError::InvalidArgument(EEFBService::Database, TEXT("Transaction mutator is null.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Mutator, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->RunTransaction(Path, Mutator, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), FEFBDatabaseSnapshot());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); })) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDatabaseSnapshot()); }); return; }
	BE->RunTransaction(Path, MoveTemp(Mutator), MoveTemp(OnDone));
}

FEFBListenerHandle UEFBDatabaseSubsystem::ListenToPath(UObject* Owner, const FString& Path, FOnSnapshot OnSnapshot)
{
	if (!ValidateGameThread([OnSnapshot](const FEFBError& E) { if (OnSnapshot) OnSnapshot(E, FEFBDatabaseSnapshot()); }))
	{
		return FEFBListenerHandle();
	}
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk())
	{
		DeferError(PathErr, [OnSnapshot = MoveTemp(OnSnapshot)](const FEFBError& E) mutable { if (OnSnapshot) OnSnapshot(E, FEFBDatabaseSnapshot()); });
		return FEFBListenerHandle();
	}

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Database, TEXT("DatabaseUrl is not configured.")),
			[OnSnapshot = MoveTemp(OnSnapshot)](const FEFBError& E) mutable { if (OnSnapshot) OnSnapshot(E, FEFBDatabaseSnapshot()); });
		return FEFBListenerHandle();
	}

	struct FDbListenerState
	{
		TWeakObjectPtr<UObject> WeakOwner;
		TWeakObjectPtr<UEFBAppSubsystem> WeakApp;
		bool bHasOwner = false;
		FEFBListenerHandle InnerHandle;
		TSharedRef<std::atomic<bool>> ActiveFlag = MakeShared<std::atomic<bool>>(true);
		std::atomic<bool> bDecremented{ false };
		FOnSnapshot OnSnapshot;

		void DecrementOnce()
		{
			if (!bDecremented.exchange(true, std::memory_order_acq_rel))
			{
				if (UEFBAppSubsystem* AppPtr = WeakApp.Get())
				{
					AppPtr->AdjustActiveListenerCount(-1);
				}
			}
		}

		void StopQuietly()
		{
			ActiveFlag->store(false, std::memory_order_release);
			DecrementOnce();
			InnerHandle.Remove();
			OnSnapshot = nullptr;
		}
	};

	TSharedRef<FDbListenerState> State = MakeShared<FDbListenerState>();
	State->WeakOwner = Owner;
	State->bHasOwner = (Owner != nullptr);
	State->WeakApp = GetAppSubsystem();
	State->OnSnapshot = MoveTemp(OnSnapshot);

	State->InnerHandle = BE->ListenToPath(Path, [State](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
	{
		if (!State->ActiveFlag->load(std::memory_order_acquire))
		{
			return;
		}
		if (!Err.IsOk())
		{
			State->ActiveFlag->store(false, std::memory_order_release);
			State->DecrementOnce();
			FOnSnapshot LocalCb = MoveTemp(State->OnSnapshot);
			State->OnSnapshot = nullptr;
			if ((!State->bHasOwner || State->WeakOwner.IsValid()) && LocalCb)
			{
				LocalCb(Err, Snap);
			}
			return;
		}
		if (State->bHasOwner && !State->WeakOwner.IsValid())
		{
			State->StopQuietly();
			return;
		}
		if (State->OnSnapshot)
		{
			State->OnSnapshot(Err, Snap);
		}
	});

	if (!State->InnerHandle.IsValid())
	{
		// Leave ActiveFlag true so a deferred terminal error from the backend (e.g. ResourceExhausted) is still delivered once.
		State->bDecremented.store(true, std::memory_order_release);
		return FEFBListenerHandle();
	}

	if (UEFBAppSubsystem* App = GetAppSubsystem()) App->AdjustActiveListenerCount(1);

	return FEFBListenerHandle([State]()
	{
		State->StopQuietly();
	}, State->ActiveFlag);
}

void UEFBDatabaseSubsystem::OnDisconnectSetValue(const FString& Path, const FEFBValue& Value, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError ValErr = PathErr.IsOk() ? EFBChecks::ValidateDatabaseValue(Value, EFBDatabaseSubPrivate::CountPathDepth(Path)) : PathErr;
	if (!ValErr.IsOk()) { DeferError(ValErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Value, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->OnDisconnectSetValue(Path, Value, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	BE->OnDisconnectSetValue(Path, Value, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::OnDisconnectUpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	const FEFBError UpdatesErr = PathErr.IsOk() ? EFBDatabaseSubPrivate::ValidateUpdatesMap(Path, Updates) : PathErr;
	if (!UpdatesErr.IsOk()) { DeferError(UpdatesErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, Updates, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->OnDisconnectUpdateChildren(Path, Updates, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	BE->OnDisconnectUpdateChildren(Path, Updates, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::OnDisconnectRemoveValue(const FString& Path, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, false);
	if (!PathErr.IsOk()) { DeferError(PathErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->OnDisconnectRemoveValue(Path, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	BE->OnDisconnectRemoveValue(Path, MoveTemp(OnDone));
}

void UEFBDatabaseSubsystem::OnDisconnectCancel(const FString& Path, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDatabasePath(Path, true);
	if (!PathErr.IsOk()) { DeferError(PathErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBDatabaseSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Database,
		[WeakThis, Path, OnDone]()
		{
			if (UEFBDatabaseSubsystem* Self = WeakThis.Get()) Self->OnDisconnectCancel(Path, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database));
		}, OnDone)) return;

	TSharedPtr<IEFBDatabaseBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Database), MoveTemp(OnDone)); return; }
	BE->OnDisconnectCancel(Path, MoveTemp(OnDone));
}
