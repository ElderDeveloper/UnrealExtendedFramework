// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBFirestoreSubsystem.h"

#include "EFBAppSubsystem.h"
#include "Containers/Ticker.h"
#include "Native/EFBNativeBackends.h"
#include "EFBChecks.h"
#include "EFBSettings.h"
#include "Rest/EFBRestFirestoreBackend.h"
#include "Subsystems/EFSubsystems.h"
#include <atomic>

UEFBFirestoreSubsystem* UEFBFirestoreSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBFirestoreSubsystem>(WorldContextObject);
}

void UEFBFirestoreSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();

	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		SignOutDelegateHandle = App->OnBeforeSignOut.AddUObject(this, &UEFBFirestoreSubsystem::HandleBeforeSignOut);
	}
}

void UEFBFirestoreSubsystem::Deinitialize()
{
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (SignOutDelegateHandle.IsValid())
		{
			App->OnBeforeSignOut.Remove(SignOutDelegateHandle);
			SignOutDelegateHandle.Reset();
		}
	}
	StopAllListeners(false);
	Backend.Reset();
	Super::Deinitialize();
}

void UEFBFirestoreSubsystem::SetBackend(TSharedPtr<IEFBFirestoreBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
}

FString UEFBFirestoreSubsystem::ResolveDatabaseId(const FString& OverrideDb) const
{
	if (!OverrideDb.IsEmpty()) return OverrideDb;
	const UEFBSettings* Settings = UEFBSettings::Get();
	return (Settings && !Settings->DatabaseId.IsEmpty()) ? Settings->DatabaseId : TEXT("(default)");
}

TSharedPtr<IEFBFirestoreBackend> UEFBFirestoreSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid())
	{
		return Backend;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady())
	{
		return nullptr;
	}
	if (App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		Backend = EFBNativeBackends::CreateFirestoreBackend(App->GetAppName(), App->GetEmulatorConfig(), ServiceCore.ToSharedRef());
	}
	if (!Backend.IsValid())
	{
		Backend = MakeShared<FEFBRestFirestoreBackend>(App->GetActiveOptions().ProjectId, App->GetRestClient());
	}
	return Backend;
}

FEFBBackendCapabilities UEFBFirestoreSubsystem::GetCapabilities() const
{
	if (Backend.IsValid())
	{
		return Backend->GetCapabilities();
	}
	if (const UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (App->GetActiveBackend() == EEFBActiveBackend::Native)
		{
			FEFBBackendCapabilities NativeCaps;
			NativeCaps.bSupportsListeners = true;
			NativeCaps.bSupportsOfflineCache = true;
			return NativeCaps;
		}
	}
	return FEFBBackendCapabilities();
}

void UEFBFirestoreSubsystem::PruneInactiveListeners()
{
	ActiveListeners.RemoveAll([](const FTrackedListener& Entry)
	{
		return !Entry.Handle.IsValid();
	});
}

void UEFBFirestoreSubsystem::StopAllListeners(bool bNotifyCancelled)
{
	TArray<FTrackedListener> ToStop = MoveTemp(ActiveListeners);
	ActiveListeners.Reset();
	for (FTrackedListener& Entry : ToStop)
	{
		if (bNotifyCancelled && Entry.CancelForSignOut)
		{
			Entry.CancelForSignOut();
		}
		else
		{
			Entry.Handle.Remove();
		}
	}
}

void UEFBFirestoreSubsystem::HandleBeforeSignOut(bool bClearFirestoreCache)
{
	StopAllListeners(true);

	if (bClearFirestoreCache && Backend.IsValid() && Backend->GetCapabilities().bSupportsOfflineCache)
	{
		const FString Db = ResolveDatabaseId(FString());
		TSharedPtr<IEFBFirestoreBackend> CapturedBackend = Backend;
		TSharedRef<std::atomic<bool>> bCleared = MakeShared<std::atomic<bool>>(false);
		const UEFBSettings* Settings = UEFBSettings::Get();
		const float WaitBudget = Settings ? FMath::Clamp(Settings->SignOutWriteWaitSeconds, 0.f, 30.f) : 5.f;

		auto DoClear = [CapturedBackend, Db, bCleared]()
		{
			if (!bCleared->exchange(true, std::memory_order_acq_rel) && CapturedBackend.IsValid())
			{
				CapturedBackend->ClearPersistence(nullptr, Db);
			}
		};

		if (WaitBudget <= 0.f)
		{
			DoClear();
		}
		else
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([DoClear](float)
			{
				DoClear();
				return false;
			}), WaitBudget);

			CapturedBackend->WaitForPendingWrites([DoClear](const FEFBError&)
			{
				DoClear();
			}, Db);
		}
	}
}

void UEFBFirestoreSubsystem::GetDocument(const FString& DocumentPath, FOnDocument OnDone, const FEFBGetOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDocument()); })) return;
	const FEFBError PathErr = EFBChecks::ValidateDocumentPath(DocumentPath);
	if (!PathErr.IsOk()) { DeferError(PathErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDocument()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDocument()); });
		return;
	}
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, DocumentPath, OnDone, Options, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->GetDocument(DocumentPath, OnDone, Options, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore), FEFBDocument());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDocument()); }))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBDocument()); }); return; }
	BE->GetDocument(DocumentPath, Options, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, FOnSimple OnDone, const FEFBWriteOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreFields(DocumentPath, Fields);
	if (!CheckErr.IsOk()) { DeferError(CheckErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, DocumentPath, Fields, OnDone, Options, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->SetDocument(DocumentPath, Fields, OnDone, Options, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore));
		}, OnDone))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->SetDocument(DocumentPath, Fields, Options, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, FOnSimple OnDone, const FEFBWriteOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreFields(DocumentPath, Fields, Transforms);
	if (!CheckErr.IsOk()) { DeferError(CheckErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, DocumentPath, Fields, Transforms, OnDone, Options, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->UpdateDocument(DocumentPath, Fields, Transforms, OnDone, Options, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore));
		}, OnDone))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->UpdateDocument(DocumentPath, Fields, Transforms, Options, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::AddDocument(const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, FOnAddDocument OnDone, const FString& DatabaseId)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	const FEFBError ColErr = EFBChecks::ValidateCollectionPath(CollectionPath);
	if (!ColErr.IsOk()) { DeferError(ColErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }

	FString CleanCol = CollectionPath;
	while (CleanCol.StartsWith(TEXT("/"))) CleanCol.RightChopInline(1);
	while (CleanCol.EndsWith(TEXT("/"))) CleanCol.LeftChopInline(1);
	const FString PlaceholderDocPath = CleanCol + TEXT("/01234567890123456789");
	const FEFBError FieldsErr = EFBChecks::ValidateFirestoreFields(PlaceholderDocPath, Fields);
	if (!FieldsErr.IsOk())
	{
		DeferError(FieldsErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, CollectionPath, Fields, OnDone, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->AddDocument(CollectionPath, Fields, OnDone, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	BE->AddDocument(CollectionPath, Fields, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::DeleteDocument(const FString& DocumentPath, FOnSimple OnDone, const FEFBWriteOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError PathErr = EFBChecks::ValidateDocumentPath(DocumentPath);
	if (!PathErr.IsOk()) { DeferError(PathErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, DocumentPath, OnDone, Options, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->DeleteDocument(DocumentPath, OnDone, Options, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore));
		}, OnDone))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->DeleteDocument(DocumentPath, Options, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::CommitBatch(const FEFBWriteBatch& Batch, FOnSimple OnDone, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreBatch(Batch);
	if (!CheckErr.IsOk()) { DeferError(CheckErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, Batch, OnDone, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->CommitBatch(Batch, OnDone, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore));
		}, OnDone))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->CommitBatch(Batch, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::RunQuery(const FEFBFirestoreQuery& Query, FOnQuery OnDone, const FEFBQueryOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBQueryResult()); })) return;
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreQuery(Query);
	if (!CheckErr.IsOk()) { DeferError(CheckErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBQueryResult()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBQueryResult()); });
		return;
	}
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, Query, OnDone, Options, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->RunQuery(Query, OnDone, Options, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore), FEFBQueryResult());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBQueryResult()); }))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBQueryResult()); }); return; }
	BE->RunQuery(Query, Options, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, FOnAggregation OnDone, const FString& DatabaseId)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBAggregationResult()); })) return;
	const FEFBError CheckErr = EFBChecks::ValidateFirestoreQuery(Query);
	if (!CheckErr.IsOk() || Aggregations.Num() == 0 || Aggregations.Num() > 5)
	{
		DeferError(!CheckErr.IsOk() ? CheckErr : FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Aggregation queries require 1 to 5 aggregations.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBAggregationResult()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBAggregationResult()); });
		return;
	}
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, Query, Aggregations, OnDone, DatabaseId]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->RunAggregationQuery(Query, Aggregations, OnDone, DatabaseId);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore), FEFBAggregationResult());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBAggregationResult()); }))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBAggregationResult()); }); return; }
	BE->RunAggregationQuery(Query, Aggregations, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::RunTransaction(const TArray<FString>& ReadPaths, FTransactionMutator Mutator, FOnSimple OnDone, const FString& DatabaseId, const FEFBWriteOptions& Options)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!Mutator) { DeferError(FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Transaction mutator is null.")), MoveTemp(OnDone)); return; }
	for (const FString& Path : ReadPaths)
	{
		const FEFBError PathErr = EFBChecks::ValidateDocumentPath(Path);
		if (!PathErr.IsOk()) { DeferError(PathErr, MoveTemp(OnDone)); return; }
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBFirestoreSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Firestore,
		[WeakThis, ReadPaths, Mutator, OnDone, DatabaseId, Options]()
		{
			if (UEFBFirestoreSubsystem* Self = WeakThis.Get()) Self->RunTransaction(ReadPaths, Mutator, OnDone, DatabaseId, Options);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Firestore));
		}, OnDone))
	{
		return;
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->RunTransaction(ReadPaths, MoveTemp(Mutator), MoveTemp(OnDone), ResolveDatabaseId(DatabaseId), Options);
}

FEFBListenerHandle UEFBFirestoreSubsystem::TrackListener(UObject* Owner, FOnSnapshot OnSnapshot, TFunction<FEFBListenerHandle(FOnSnapshot)> AttachFn)
{
	PruneInactiveListeners();

	struct FListenerState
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

		void Stop(bool bDeliverCancelled)
		{
			const bool bWasActive = ActiveFlag->exchange(false, std::memory_order_acq_rel);
			DecrementOnce();
			InnerHandle.Remove();
			FOnSnapshot LocalCb = MoveTemp(OnSnapshot);
			OnSnapshot = nullptr;
			if (bDeliverCancelled && bWasActive && LocalCb && (!bHasOwner || WeakOwner.IsValid()))
			{
				LocalCb(FEFBError::Cancelled(EEFBService::Firestore), FEFBSnapshot());
			}
		}
	};

	TSharedRef<FListenerState> State = MakeShared<FListenerState>();
	State->WeakOwner = Owner;
	State->bHasOwner = (Owner != nullptr);
	State->WeakApp = GetAppSubsystem();
	State->OnSnapshot = MoveTemp(OnSnapshot);

	State->InnerHandle = AttachFn([State](const FEFBError& Err, const FEFBSnapshot& Snap)
	{
		if (!State->ActiveFlag->load(std::memory_order_acquire))
		{
			return;
		}
		if (State->bHasOwner && !State->WeakOwner.IsValid())
		{
			State->Stop(false);
			return;
		}
		if (!Err.IsOk())
		{
			State->ActiveFlag->store(false, std::memory_order_release);
			State->DecrementOnce();
			FOnSnapshot LocalCb = MoveTemp(State->OnSnapshot);
			State->OnSnapshot = nullptr;
			if (LocalCb) LocalCb(Err, Snap);
			return;
		}
		if (State->OnSnapshot)
		{
			State->OnSnapshot(Err, Snap);
		}
	});

	if (!State->InnerHandle.IsValid())
	{
		// Leave ActiveFlag true so a deferred terminal error from the backend (e.g. REST NotAvailable) is still delivered once.
		State->bDecremented.store(true, std::memory_order_release);
		return FEFBListenerHandle();
	}

	if (UEFBAppSubsystem* AppPtr = State->WeakApp.Get())
	{
		AppPtr->AdjustActiveListenerCount(1);
	}

	FEFBListenerHandle OuterHandle([State]()
	{
		State->Stop(false);
	}, State->ActiveFlag);

	FTrackedListener Entry;
	Entry.Handle = OuterHandle;
	Entry.CancelForSignOut = [State]()
	{
		State->Stop(true);
	};
	ActiveListeners.Add(MoveTemp(Entry));
	return OuterHandle;
}

FEFBListenerHandle UEFBFirestoreSubsystem::ListenToDocument(UObject* Owner, const FString& DocumentPath, FOnSnapshot OnSnapshot, const FEFBListenOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread([OnSnapshot](const FEFBError& E) { if (OnSnapshot) OnSnapshot(E, FEFBSnapshot()); }))
	{
		return FEFBListenerHandle();
	}
	const FEFBError PathErr = EFBChecks::ValidateDocumentPath(DocumentPath);
	if (!PathErr.IsOk())
	{
		DeferError(PathErr, [OnSnapshot = MoveTemp(OnSnapshot)](const FEFBError& E) mutable { if (OnSnapshot) OnSnapshot(E, FEFBSnapshot()); });
		return FEFBListenerHandle();
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnSnapshot = MoveTemp(OnSnapshot)](const FEFBError& E) mutable { if (OnSnapshot) OnSnapshot(E, FEFBSnapshot()); });
		return FEFBListenerHandle();
	}

	const FString ResolvedDb = ResolveDatabaseId(DatabaseId);
	return TrackListener(Owner, MoveTemp(OnSnapshot), [BE, DocumentPath, Options, ResolvedDb](FOnSnapshot WrappedCb)
	{
		return BE->ListenToDocument(DocumentPath, Options, MoveTemp(WrappedCb), ResolvedDb);
	});
}

FEFBListenerHandle UEFBFirestoreSubsystem::ListenToQuery(UObject* Owner, const FEFBFirestoreQuery& Query, FOnSnapshot OnSnapshot, const FEFBListenOptions& Options, const FString& DatabaseId)
{
	if (!ValidateGameThread([OnSnapshot](const FEFBError& E) { if (OnSnapshot) OnSnapshot(E, FEFBSnapshot()); }))
	{
		return FEFBListenerHandle();
	}
	const FEFBError QErr = EFBChecks::ValidateFirestoreQuery(Query);
	if (!QErr.IsOk())
	{
		DeferError(QErr, [OnSnapshot = MoveTemp(OnSnapshot)](const FEFBError& E) mutable { if (OnSnapshot) OnSnapshot(E, FEFBSnapshot()); });
		return FEFBListenerHandle();
	}
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Firestore), [OnSnapshot = MoveTemp(OnSnapshot)](const FEFBError& E) mutable { if (OnSnapshot) OnSnapshot(E, FEFBSnapshot()); });
		return FEFBListenerHandle();
	}

	const FString ResolvedDb = ResolveDatabaseId(DatabaseId);
	return TrackListener(Owner, MoveTemp(OnSnapshot), [BE, Query, Options, ResolvedDb](FOnSnapshot WrappedCb)
	{
		return BE->ListenToQuery(Query, Options, MoveTemp(WrappedCb), ResolvedDb);
	});
}

void UEFBFirestoreSubsystem::SetNetworkEnabled(bool bEnabled, FOnSimple OnDone, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->SetNetworkEnabled(bEnabled, MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::WaitForPendingWrites(FOnSimple OnDone, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->WaitForPendingWrites(MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}

void UEFBFirestoreSubsystem::ClearPersistence(FOnSimple OnDone, const FString& DatabaseId)
{
	if (!ValidateGameThread(OnDone)) return;
	TSharedPtr<IEFBFirestoreBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Firestore), MoveTemp(OnDone)); return; }
	BE->ClearPersistence(MoveTemp(OnDone), ResolveDatabaseId(DatabaseId));
}
