// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBStorageSubsystem.h"

#include "EFBAppSubsystem.h"
#include "Native/EFBNativeBackends.h"
#include "EFBChecks.h"
#include "EFBSettings.h"
#include "Rest/EFBRestStorageBackend.h"
#include "Subsystems/EFSubsystems.h"

UEFBStorageSubsystem* UEFBStorageSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBStorageSubsystem>(WorldContextObject);
}

void UEFBStorageSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();

	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		SignOutHandle = App->OnBeforeSignOut.AddUObject(this, &UEFBStorageSubsystem::HandleBeforeSignOut);
	}
}

void UEFBStorageSubsystem::Deinitialize()
{
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (SignOutHandle.IsValid()) { App->OnBeforeSignOut.Remove(SignOutHandle); SignOutHandle.Reset(); }
	}
	CancelPendingNativeUploads();
	if (Backend.IsValid())
	{
		Backend->CancelAllTransfers();
		Backend.Reset();
	}
	Super::Deinitialize();
}

void UEFBStorageSubsystem::SetBackend(TSharedPtr<IEFBStorageBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
}

void UEFBStorageSubsystem::CancelPendingNativeUploads()
{
	TMap<FString, TSharedRef<FPendingNativeUpload>> Queued = MoveTemp(NativeQueuedReplacements);
	NativeQueuedReplacements.Reset();
	for (auto& Pair : Queued)
	{
		Pair.Value->bCancelled = true;
		Pair.Value->OuterControl->bDone = true;
		if (Pair.Value->OnDone)
		{
			FOnMetadata Cb = MoveTemp(Pair.Value->OnDone);
			Pair.Value->OnDone = nullptr;
			Cb(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		}
	}

	TMap<FString, TSharedRef<FPendingNativeUpload>> InFlight = MoveTemp(NativeInFlightUploads);
	NativeInFlightUploads.Reset();
	for (auto& Pair : InFlight)
	{
		Pair.Value->bCancelled = true;
		Pair.Value->OuterControl->bDone = true;
		Pair.Value->InnerHandle.Cancel();
	}
}

void UEFBStorageSubsystem::HandleBeforeSignOut(bool)
{
	CancelPendingNativeUploads();
	if (Backend.IsValid())
	{
		Backend->CancelAllTransfers();
	}
}

FEFBTransferHandle UEFBStorageSubsystem::EnqueueNativeUpload(const FString& ObjectPath, FOnMetadata OnDone, TFunction<FEFBTransferHandle(FOnMetadata)> StartFn)
{
	const TSharedRef<FEFBTransferHandle::FControl> OuterControl = MakeShared<FEFBTransferHandle::FControl>();
	const TSharedRef<FPendingNativeUpload> Upload = MakeShared<FPendingNativeUpload>(FPendingNativeUpload{
		ObjectPath,
		MoveTemp(StartFn),
		MoveTemp(OnDone),
		OuterControl
	});

	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	OuterControl->CancelFn = [WeakThis, Upload]()
	{
		Upload->bCancelled = true;
		UEFBStorageSubsystem* Self = WeakThis.Get();
		if (Upload->InnerHandle.IsValid())
		{
			Upload->InnerHandle.Cancel();
			return;
		}
		if (Self)
		{
			if (const TSharedRef<FPendingNativeUpload>* Queued = Self->NativeQueuedReplacements.Find(Upload->ObjectPath))
			{
				if (&(*Queued).Get() == &Upload.Get())
				{
					Self->NativeQueuedReplacements.Remove(Upload->ObjectPath);
					if (Upload->OnDone)
					{
						FOnMetadata Cb = MoveTemp(Upload->OnDone);
						Upload->OnDone = nullptr;
						Cb(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
					}
					return;
				}
			}
		}
	};
	OuterControl->PauseFn = [Upload]() -> bool { return Upload->InnerHandle.Pause(); };
	OuterControl->ResumeFn = [Upload]() -> bool { return Upload->InnerHandle.Resume(); };

	if (NativeInFlightUploads.Contains(ObjectPath))
	{
		if (TSharedRef<FPendingNativeUpload>* Older = NativeQueuedReplacements.Find(ObjectPath))
		{
			const TSharedRef<FPendingNativeUpload> Replaced = *Older;
			Replaced->bCancelled = true;
			Replaced->OuterControl->bDone = true;
			DeferError(FEFBError::Cancelled(EEFBService::Storage), [Cb = MoveTemp(Replaced->OnDone)](const FEFBError& E) mutable
			{
				if (Cb) Cb(E, FEFBStorageMetadata());
			});
			Replaced->OnDone = nullptr;
		}
		NativeQueuedReplacements.Add(ObjectPath, Upload);
		return FEFBTransferHandle(OuterControl);
	}

	NativeInFlightUploads.Add(ObjectPath, Upload);
	StartNativeUploadNow(Upload);
	return FEFBTransferHandle(OuterControl);
}

void UEFBStorageSubsystem::StartNativeUploadNow(const TSharedRef<FPendingNativeUpload>& Upload)
{
	if (Upload->bCancelled)
	{
		FinishNativeUploadAndAdvance(Upload, FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		return;
	}
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	Upload->InnerHandle = Upload->StartFn([WeakThis, Upload](const FEFBError& Err, const FEFBStorageMetadata& Meta)
	{
		if (UEFBStorageSubsystem* Self = WeakThis.Get())
		{
			Self->FinishNativeUploadAndAdvance(Upload, Err, Meta);
		}
		else if (Upload->OnDone)
		{
			Upload->OuterControl->bDone = true;
			FOnMetadata Cb = MoveTemp(Upload->OnDone);
			Upload->OnDone = nullptr;
			Cb(Err, Meta);
		}
	});
}

void UEFBStorageSubsystem::FinishNativeUploadAndAdvance(const TSharedRef<FPendingNativeUpload>& Upload, const FEFBError& Err, const FEFBStorageMetadata& Meta)
{
	Upload->OuterControl->bDone = true;
	if (const TSharedRef<FPendingNativeUpload>* Active = NativeInFlightUploads.Find(Upload->ObjectPath))
	{
		if (&(*Active).Get() == &Upload.Get())
		{
			NativeInFlightUploads.Remove(Upload->ObjectPath);
		}
	}
	if (TSharedRef<FPendingNativeUpload>* Next = NativeQueuedReplacements.Find(Upload->ObjectPath))
	{
		const TSharedRef<FPendingNativeUpload> NextUpload = *Next;
		NativeQueuedReplacements.Remove(Upload->ObjectPath);
		NativeInFlightUploads.Add(NextUpload->ObjectPath, NextUpload);
		StartNativeUploadNow(NextUpload);
	}
	if (Upload->OnDone)
	{
		FOnMetadata Cb = MoveTemp(Upload->OnDone);
		Upload->OnDone = nullptr;
		Cb(Err, Meta);
	}
}

TSharedPtr<IEFBStorageBackend> UEFBStorageSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid()) return Backend;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady()) return nullptr;

	const FEFBAppOptions Opts = App->GetActiveOptions();
	if (Opts.StorageBucket.IsEmpty()) return nullptr;

	const UEFBSettings* Settings = UEFBSettings::Get();
	const int64 DefaultMaxBytes = Settings ? Settings->DefaultDownloadMaxBytes : (16 * 1024 * 1024);
	if (App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		Backend = EFBNativeBackends::CreateStorageBackend(
			App->GetAppName(), Opts.StorageBucket, App->GetEmulatorConfig(), DefaultMaxBytes, ServiceCore.ToSharedRef());
	}
	if (!Backend.IsValid())
	{
		Backend = MakeShared<FEFBRestStorageBackend>(
			Opts.StorageBucket,
			Opts.AppId,
			App->GetRestClient(),
			DefaultMaxBytes,
			Settings ? Settings->MaxRestTransferBytes : (64 * 1024 * 1024));
	}
	return Backend;
}

FEFBBackendCapabilities UEFBStorageSubsystem::GetCapabilities() const
{
	if (Backend.IsValid()) return Backend->GetCapabilities();
	FEFBBackendCapabilities Caps;
	if (const UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (App->GetActiveBackend() == EEFBActiveBackend::Native)
		{
			Caps.bSupportsTransferPause = true;
		}
	}
	return Caps;
}

FEFBTransferHandle UEFBStorageSubsystem::PutBytes(const FString& ObjectPath, const TArray<uint8>& Bytes, FOnMetadata OnDone, const FEFBTransferOptions& Options, FOnProgress OnProgress)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }))
	{
		return FEFBTransferHandle();
	}
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	const FEFBError MetaErr = NameErr.IsOk() ? EFBChecks::ValidateStorageCustomMetadata(Options.CustomMetadata) : NameErr;
	if (!MetaErr.IsOk())
	{
		DeferError(MetaErr, [OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBStorageMetadata()); });
		return FEFBTransferHandle();
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBStorageMetadata()); });
		return FEFBTransferHandle();
	}
	if (App->GetState() == EEFServiceState::Starting)
	{
		TSharedRef<FEFBTransferHandle::FControl> DeferredCtrl = MakeShared<FEFBTransferHandle::FControl>();
		TSharedRef<FEFBTransferHandle> InnerHandle = MakeShared<FEFBTransferHandle>();
		DeferredCtrl->CancelFn = [InnerHandle]() { InnerHandle->Cancel(); };
		DeferredCtrl->PauseFn = [InnerHandle]() { return InnerHandle->Pause(); };
		DeferredCtrl->ResumeFn = [InnerHandle]() { return InnerHandle->Resume(); };
		TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
		App->EnsureReadyOrQueue(EEFBService::Storage,
			[WeakThis, DeferredCtrl, InnerHandle, ObjectPath, Bytes, OnDone, Options, OnProgress]() mutable
			{
				if (DeferredCtrl->bDone) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata()); return; }
				UEFBStorageSubsystem* Self = WeakThis.Get();
				if (!Self) { DeferredCtrl->bDone = true; if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata()); return; }
				*InnerHandle = Self->PutBytes(ObjectPath, Bytes, [DeferredCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& E, const FEFBStorageMetadata& M) mutable
				{
					DeferredCtrl->bDone = true;
					if (OnDone) OnDone(E, M);
				}, Options, MoveTemp(OnProgress));
			},
			[DeferredCtrl, OnDone](const FEFBError& E)
			{
				DeferredCtrl->bDone = true;
				if (OnDone) OnDone(E, FEFBStorageMetadata());
			});
		return FEFBTransferHandle(DeferredCtrl);
	}

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBStorageMetadata()); });
		return FEFBTransferHandle();
	}
	if (BE->IsNativeBackend())
	{
		return EnqueueNativeUpload(ObjectPath, MoveTemp(OnDone), [BE, ObjectPath, Bytes, Options, OnProgress = MoveTemp(OnProgress)](FOnMetadata WrappedDone) mutable
		{
			return BE->PutBytes(ObjectPath, Bytes, Options, MoveTemp(OnProgress), MoveTemp(WrappedDone));
		});
	}
	return BE->PutBytes(ObjectPath, Bytes, Options, MoveTemp(OnProgress), MoveTemp(OnDone));
}

FEFBTransferHandle UEFBStorageSubsystem::PutFile(const FString& ObjectPath, const FString& LocalFilePath, FOnMetadata OnDone, const FEFBTransferOptions& Options, FOnProgress OnProgress)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }))
	{
		return FEFBTransferHandle();
	}
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	const FEFBError MetaErr = NameErr.IsOk() ? EFBChecks::ValidateStorageCustomMetadata(Options.CustomMetadata) : NameErr;
	if (!MetaErr.IsOk())
	{
		DeferError(MetaErr, [OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBStorageMetadata()); });
		return FEFBTransferHandle();
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBStorageMetadata()); });
		return FEFBTransferHandle();
	}
	if (App->GetState() == EEFServiceState::Starting)
	{
		TSharedRef<FEFBTransferHandle::FControl> DeferredCtrl = MakeShared<FEFBTransferHandle::FControl>();
		TSharedRef<FEFBTransferHandle> InnerHandle = MakeShared<FEFBTransferHandle>();
		DeferredCtrl->CancelFn = [InnerHandle]() { InnerHandle->Cancel(); };
		DeferredCtrl->PauseFn = [InnerHandle]() { return InnerHandle->Pause(); };
		DeferredCtrl->ResumeFn = [InnerHandle]() { return InnerHandle->Resume(); };
		TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
		App->EnsureReadyOrQueue(EEFBService::Storage,
			[WeakThis, DeferredCtrl, InnerHandle, ObjectPath, LocalFilePath, OnDone, Options, OnProgress]() mutable
			{
				if (DeferredCtrl->bDone) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata()); return; }
				UEFBStorageSubsystem* Self = WeakThis.Get();
				if (!Self) { DeferredCtrl->bDone = true; if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata()); return; }
				*InnerHandle = Self->PutFile(ObjectPath, LocalFilePath, [DeferredCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& E, const FEFBStorageMetadata& M) mutable
				{
					DeferredCtrl->bDone = true;
					if (OnDone) OnDone(E, M);
				}, Options, MoveTemp(OnProgress));
			},
			[DeferredCtrl, OnDone](const FEFBError& E)
			{
				DeferredCtrl->bDone = true;
				if (OnDone) OnDone(E, FEFBStorageMetadata());
			});
		return FEFBTransferHandle(DeferredCtrl);
	}

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBStorageMetadata()); });
		return FEFBTransferHandle();
	}
	if (BE->IsNativeBackend())
	{
		return EnqueueNativeUpload(ObjectPath, MoveTemp(OnDone), [BE, ObjectPath, LocalFilePath, Options, OnProgress = MoveTemp(OnProgress)](FOnMetadata WrappedDone) mutable
		{
			return BE->PutFile(ObjectPath, LocalFilePath, Options, MoveTemp(OnProgress), MoveTemp(WrappedDone));
		});
	}
	return BE->PutFile(ObjectPath, LocalFilePath, Options, MoveTemp(OnProgress), MoveTemp(OnDone));
}

FEFBTransferHandle UEFBStorageSubsystem::GetBytes(const FString& ObjectPath, FOnBytes OnDone, const FEFBTransferOptions& Options, FOnProgress OnProgress)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, {}); }))
	{
		return FEFBTransferHandle();
	}
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	if (!NameErr.IsOk())
	{
		DeferError(NameErr, [OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, {}); });
		return FEFBTransferHandle();
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, {}); });
		return FEFBTransferHandle();
	}
	if (App->GetState() == EEFServiceState::Starting)
	{
		TSharedRef<FEFBTransferHandle::FControl> DeferredCtrl = MakeShared<FEFBTransferHandle::FControl>();
		TSharedRef<FEFBTransferHandle> InnerHandle = MakeShared<FEFBTransferHandle>();
		DeferredCtrl->CancelFn = [InnerHandle]() { InnerHandle->Cancel(); };
		DeferredCtrl->PauseFn = [InnerHandle]() { return InnerHandle->Pause(); };
		DeferredCtrl->ResumeFn = [InnerHandle]() { return InnerHandle->Resume(); };
		TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
		App->EnsureReadyOrQueue(EEFBService::Storage,
			[WeakThis, DeferredCtrl, InnerHandle, ObjectPath, OnDone, Options, OnProgress]() mutable
			{
				if (DeferredCtrl->bDone) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), {}); return; }
				UEFBStorageSubsystem* Self = WeakThis.Get();
				if (!Self) { DeferredCtrl->bDone = true; if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), {}); return; }
				*InnerHandle = Self->GetBytes(ObjectPath, [DeferredCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& E, const TArray<uint8>& Data) mutable
				{
					DeferredCtrl->bDone = true;
					if (OnDone) OnDone(E, Data);
				}, Options, MoveTemp(OnProgress));
			},
			[DeferredCtrl, OnDone](const FEFBError& E)
			{
				DeferredCtrl->bDone = true;
				if (OnDone) OnDone(E, {});
			});
		return FEFBTransferHandle(DeferredCtrl);
	}

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, {}); });
		return FEFBTransferHandle();
	}
	return BE->GetBytes(ObjectPath, Options, MoveTemp(OnProgress), MoveTemp(OnDone));
}

FEFBTransferHandle UEFBStorageSubsystem::GetFile(const FString& ObjectPath, const FString& LocalFilePath, FOnSimple OnDone, const FEFBTransferOptions& Options, FOnProgress OnProgress)
{
	if (!ValidateGameThread(OnDone))
	{
		return FEFBTransferHandle();
	}
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	if (!NameErr.IsOk())
	{
		DeferError(NameErr, MoveTemp(OnDone));
		return FEFBTransferHandle();
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")), MoveTemp(OnDone));
		return FEFBTransferHandle();
	}
	if (App->GetState() == EEFServiceState::Starting)
	{
		TSharedRef<FEFBTransferHandle::FControl> DeferredCtrl = MakeShared<FEFBTransferHandle::FControl>();
		TSharedRef<FEFBTransferHandle> InnerHandle = MakeShared<FEFBTransferHandle>();
		DeferredCtrl->CancelFn = [InnerHandle]() { InnerHandle->Cancel(); };
		DeferredCtrl->PauseFn = [InnerHandle]() { return InnerHandle->Pause(); };
		DeferredCtrl->ResumeFn = [InnerHandle]() { return InnerHandle->Resume(); };
		TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
		App->EnsureReadyOrQueue(EEFBService::Storage,
			[WeakThis, DeferredCtrl, InnerHandle, ObjectPath, LocalFilePath, OnDone, Options, OnProgress]() mutable
			{
				if (DeferredCtrl->bDone) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage)); return; }
				UEFBStorageSubsystem* Self = WeakThis.Get();
				if (!Self) { DeferredCtrl->bDone = true; if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage)); return; }
				*InnerHandle = Self->GetFile(ObjectPath, LocalFilePath, [DeferredCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
				{
					DeferredCtrl->bDone = true;
					if (OnDone) OnDone(E);
				}, Options, MoveTemp(OnProgress));
			},
			[DeferredCtrl, OnDone](const FEFBError& E)
			{
				DeferredCtrl->bDone = true;
				if (OnDone) OnDone(E);
			});
		return FEFBTransferHandle(DeferredCtrl);
	}

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Storage, TEXT("StorageBucket is not configured.")), MoveTemp(OnDone));
		return FEFBTransferHandle();
	}
	return BE->GetFile(ObjectPath, LocalFilePath, Options, MoveTemp(OnProgress), MoveTemp(OnDone));
}

void UEFBStorageSubsystem::GetDownloadUrl(const FString& ObjectPath, FOnUrl OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	if (!NameErr.IsOk()) { DeferError(NameErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Storage,
		[WeakThis, ObjectPath, OnDone]()
		{
			if (UEFBStorageSubsystem* Self = WeakThis.Get()) Self->GetDownloadUrl(ObjectPath, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	BE->GetDownloadUrl(ObjectPath, MoveTemp(OnDone));
}

void UEFBStorageSubsystem::GetMetadata(const FString& ObjectPath, FOnMetadata OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); })) return;
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	if (!NameErr.IsOk()) { DeferError(NameErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }); return; }
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Storage,
		[WeakThis, ObjectPath, OnDone]()
		{
			if (UEFBStorageSubsystem* Self = WeakThis.Get()) Self->GetMetadata(ObjectPath, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); })) return;

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }); return; }
	BE->GetMetadata(ObjectPath, MoveTemp(OnDone));
}

void UEFBStorageSubsystem::UpdateMetadata(const FString& ObjectPath, const FEFBStorageMetadata& Metadata, FOnMetadata OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); })) return;
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	const FEFBError MetaErr = NameErr.IsOk() ? EFBChecks::ValidateStorageCustomMetadata(Metadata.CustomMetadata) : NameErr;
	if (!MetaErr.IsOk()) { DeferError(MetaErr, [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }); return; }
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Storage,
		[WeakThis, ObjectPath, Metadata, OnDone]()
		{
			if (UEFBStorageSubsystem* Self = WeakThis.Get()) Self->UpdateMetadata(ObjectPath, Metadata, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); })) return;

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageMetadata()); }); return; }
	BE->UpdateMetadata(ObjectPath, Metadata, MoveTemp(OnDone));
}

void UEFBStorageSubsystem::List(const FString& Prefix, int32 MaxResults, const FString& PageToken, FOnList OnDone, bool bIncludeMetadata, bool bRecursive)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); })) return;

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); }); return; }
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Storage,
		[WeakThis, Prefix, MaxResults, PageToken, OnDone, bIncludeMetadata, bRecursive]()
		{
			if (UEFBStorageSubsystem* Self = WeakThis.Get()) Self->List(Prefix, MaxResults, PageToken, OnDone, bIncludeMetadata, bRecursive);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageListResult());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); })) return;

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); }); return; }
	BE->List(Prefix, MaxResults, PageToken, bIncludeMetadata, MoveTemp(OnDone), bRecursive);
}

void UEFBStorageSubsystem::ListAll(const FString& Prefix, FOnList OnDone, bool bIncludeMetadata, bool bRecursive)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); })) return;

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); }); return; }
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Storage,
		[WeakThis, Prefix, OnDone, bIncludeMetadata, bRecursive]()
		{
			if (UEFBStorageSubsystem* Self = WeakThis.Get()) Self->ListAll(Prefix, OnDone, bIncludeMetadata, bRecursive);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageListResult());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); })) return;

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBStorageListResult()); }); return; }

	struct FPager : public TSharedFromThis<FPager>
	{
		TWeakObjectPtr<UEFBStorageSubsystem> WeakSub;
		FString Prefix;
		bool bIncludeMetadata = false;
		bool bRecursive = false;
		FEFBStorageListResult Accumulated;
		FOnList OnDone;

		void NextPage(const FString& Token)
		{
			UEFBStorageSubsystem* Sub = WeakSub.Get();
			if (!Sub || !Sub->ServiceCore->IsAlive())
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageListResult());
				return;
			}
			TSharedRef<FPager> Self = AsShared();
			Sub->List(Prefix, 1000, Token, [Self](const FEFBError& Err, const FEFBStorageListResult& Page)
			{
				if (!Err.IsOk())
				{
					// Fail as a whole on any page error (§11.11)
					if (Self->OnDone) Self->OnDone(Err, FEFBStorageListResult());
					return;
				}
				Self->Accumulated.Items.Append(Page.Items);
				Self->Accumulated.Prefixes.Append(Page.Prefixes);
				if (!Page.NextPageToken.IsEmpty())
				{
					Self->NextPage(Page.NextPageToken);
					return;
				}
				if (Self->OnDone) Self->OnDone(FEFBError::Ok(EEFBService::Storage), Self->Accumulated);
			}, bIncludeMetadata, bRecursive);
		}
	};

	TSharedRef<FPager> Pager = MakeShared<FPager>();
	Pager->WeakSub = this;
	Pager->Prefix = Prefix;
	Pager->bIncludeMetadata = bIncludeMetadata;
	Pager->bRecursive = bRecursive;
	Pager->OnDone = MoveTemp(OnDone);
	Pager->NextPage(FString());
}

void UEFBStorageSubsystem::DeleteObject(const FString& ObjectPath, FOnSimple OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError NameErr = EFBChecks::ValidateStorageObjectName(ObjectPath);
	if (!NameErr.IsOk()) { DeferError(NameErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), MoveTemp(OnDone)); return; }
	TWeakObjectPtr<UEFBStorageSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Storage,
		[WeakThis, ObjectPath, OnDone]()
		{
			if (UEFBStorageSubsystem* Self = WeakThis.Get()) Self->DeleteObject(ObjectPath, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Storage));
		}, OnDone)) return;

	TSharedPtr<IEFBStorageBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Storage), MoveTemp(OnDone)); return; }
	BE->DeleteObject(ObjectPath, MoveTemp(OnDone));
}
