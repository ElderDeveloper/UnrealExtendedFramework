// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBNativeBackends.h"

#if WITH_EXTENDEDFIREBASE_SDK

#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Native/EFBAppRegistry.h"
#include "Native/EFBFutureBridge.h"
#include "Native/EFBNativeCodecs.h"
#include "Native/EFBThirdPartyIncludes.h"
#include <exception>

namespace EFBNativeServicePrivate
{
	FString ToLocalFileUri(const FString& InPath)
	{
		if (InPath.StartsWith(TEXT("file://"), ESearchCase::IgnoreCase))
		{
			return InPath;
		}
		FString FullPath = FPaths::ConvertRelativePathToFull(InPath);
		FullPath.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (FullPath.StartsWith(TEXT("/")))
		{
			return TEXT("file://") + FullPath;
		}
		// Windows drive path (e.g. C:/...) requires triple slash file:///C:/...
		return TEXT("file:///") + FullPath;
	}
}

// ─── Storage Native Back End ──────────────────────────────────────────────────

#if WITH_EFB_STORAGE
namespace
{
	FEFBError CatchStorageSdkException(const std::exception& Ex)
	{
		return FEFBError::InvalidArgument(EEFBService::Storage,
			FString::Printf(TEXT("Storage native SDK exception: %s"), UTF8_TO_TCHAR(Ex.what())));
	}

	class FEFBNativeStorageListener final : public firebase::storage::Listener
	{
	public:
		FEFBNativeStorageListener(
			TSharedRef<FEFBServiceCore> InCore,
			TSharedRef<FEFBTransferHandle::FControl> InControl,
			TFunction<void(const FEFBTransferProgress&)> InOnProgress)
			: ServiceCore(MoveTemp(InCore))
			, Lifetime(ServiceCore->GetLifetime())
			, Control(MoveTemp(InControl))
			, OnProgressCb(MoveTemp(InOnProgress))
		{
		}

		virtual void OnPaused(firebase::storage::Controller*) override {}

		virtual void OnProgress(firebase::storage::Controller* Controller) override
		{
			if (!Controller || !Lifetime->IsAlive() || !OnProgressCb) return;
			FEFBTransferProgress Prog;
			Prog.BytesTransferred = Controller->bytes_transferred();
			Prog.TotalBytes = Controller->total_byte_count();
			Prog.Fraction = Prog.TotalBytes > 0
				? FMath::Clamp(static_cast<float>(Prog.BytesTransferred) / static_cast<float>(Prog.TotalBytes), 0.f, 1.f)
				: 0.f;
			TSharedRef<FEFBTransferHandle::FControl> Ctrl = Control;
			auto Cb = OnProgressCb;
			ServiceCore->PostToGameThread([Ctrl, Cb, Prog]()
			{
				if (!Ctrl->bDone && Cb) Cb(Prog);
			});
		}

	private:
		TSharedRef<FEFBServiceCore> ServiceCore;
		TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime;
		TSharedRef<FEFBTransferHandle::FControl> Control;
		TFunction<void(const FEFBTransferProgress&)> OnProgressCb;
	};

	class FEFBNativeStorageBackend final : public IEFBStorageBackend, public TSharedFromThis<FEFBNativeStorageBackend>
	{
	public:
		FEFBNativeStorageBackend(firebase::storage::Storage* InStorage, int64 InDefaultDownloadMaxBytes, TSharedRef<FEFBServiceCore> InCore)
			: NativeStorage(InStorage)
			, DefaultDownloadMaxBytes(InDefaultDownloadMaxBytes)
			, ServiceCore(MoveTemp(InCore))
		{
		}

		virtual bool IsNativeBackend() const override { return true; }

		virtual FEFBBackendCapabilities GetCapabilities() const override
		{
			FEFBBackendCapabilities Caps;
			Caps.bSupportsTransferPause = true;
			return Caps;
		}

		static firebase::storage::Metadata BuildNativeMeta(const FEFBTransferOptions& Options)
		{
			FEFBStorageMetadata Meta;
			Meta.ContentType = Options.ContentType;
			Meta.CacheControl = Options.CacheControl;
			Meta.ContentDisposition = Options.ContentDisposition;
			Meta.ContentEncoding = Options.ContentEncoding;
			Meta.ContentLanguage = Options.ContentLanguage;
			Meta.CustomMetadata = Options.CustomMetadata;
			firebase::storage::Metadata NativeMeta;
			EFBNativeCodecs::ApplyEFBMetadataToNative(Meta, NativeMeta);
			return NativeMeta;
		}

		FEFBTransferHandle WireController(const TSharedRef<firebase::storage::Controller>& Ctrl, const TSharedRef<FEFBTransferHandle::FControl>& HandleCtrl)
		{
			HandleCtrl->CancelFn = [Ctrl]() { Ctrl->Cancel(); };
			HandleCtrl->PauseFn = [Ctrl]() { return Ctrl->Pause(); };
			HandleCtrl->ResumeFn = [Ctrl]() { return Ctrl->Resume(); };
			ActiveControls.RemoveAll([](const TWeakPtr<FEFBTransferHandle::FControl>& W) { return !W.IsValid(); });
			ActiveControls.Add(HandleCtrl);
			return FEFBTransferHandle(HandleCtrl);
		}

		void RetireTransferObjectsLater(
			const TSharedPtr<firebase::storage::StorageReference>& Ref,
			const TSharedPtr<firebase::storage::Controller>& Ctrl = nullptr,
			const TSharedPtr<FEFBNativeStorageListener>& Listener = nullptr,
			const TSharedPtr<TArray<uint8>>& Buffer = nullptr)
		{
			// Firebase desktop StorageReferenceInternal::AsyncSendRequestWithRetry runs on a detached
			// std::thread with a raw `this` pointer (`StorageReferenceInternal*`) and may still touch
			// StorageReference / Listener / Controller mutexes briefly after completing the Future;
			// defer destruction on the game thread so ~StorageReference() / ~Listener() / ~Controller()
			// never frees objects or closes Win32 mutex handles underneath an unwinding worker thread.
			if (!Ref.IsValid() && !Ctrl.IsValid() && !Listener.IsValid() && !Buffer.IsValid()) return;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Ref, Ctrl, Listener, Buffer](float) { return false; }), 1.0f);
		}

		virtual FEFBTransferHandle PutBytes(const FString& ObjectPath, const TArray<uint8>& Bytes, const FEFBTransferOptions& Options,
			TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				auto BufferKeepAlive = MakeShared<TArray<uint8>>(Bytes);
				auto Ctrl = MakeShared<firebase::storage::Controller>();
				auto HandleCtrl = MakeShared<FEFBTransferHandle::FControl>();
				TSharedPtr<FEFBNativeStorageListener> Listener;
				if (OnProgress)
				{
					Listener = MakeShared<FEFBNativeStorageListener>(ServiceCore, HandleCtrl, MoveTemp(OnProgress));
				}

				const firebase::storage::Metadata NativeMeta = BuildNativeMeta(Options);
				const firebase::Future<firebase::storage::Metadata> Fut = RefKeepAlive
					->PutBytes(BufferKeepAlive->GetData(), static_cast<size_t>(BufferKeepAlive->Num()), NativeMeta, Listener.Get(), &Ctrl.Get());

				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<firebase::storage::Metadata, FEFBStorageMetadata>(
					Fut, ServiceCore, EEFBService::Storage, true,
					[](const firebase::storage::Metadata& M) { return EFBNativeCodecs::MetadataToEFBMetadata(M); },
					[WeakSelf, RefKeepAlive, BufferKeepAlive, Ctrl, Listener, HandleCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& Err, FEFBStorageMetadata Meta) mutable
					{
						HandleCtrl->bDone = true;
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive, Ctrl, Listener, BufferKeepAlive);
						}
						if (OnDone) OnDone(Err, Meta);
					},
					Options.TimeoutSeconds);

				return WireController(Ctrl, HandleCtrl);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBStorageMetadata()); });
				return FEFBTransferHandle();
			}
		}

		virtual FEFBTransferHandle PutFile(const FString& ObjectPath, const FString& LocalFilePath, const FEFBTransferOptions& Options,
			TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override
		{
			if (!EFJson::IsFileAccessAllowed(LocalFilePath, /*bForWrite=*/false, TEXT("UEFBStorageSubsystem::PutFile")))
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
				{
					if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::PermissionDenied, TEXT("File access denied by policy.")), FEFBStorageMetadata());
				});
				return FEFBTransferHandle();
			}

			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				auto Ctrl = MakeShared<firebase::storage::Controller>();
				auto HandleCtrl = MakeShared<FEFBTransferHandle::FControl>();
				TSharedPtr<FEFBNativeStorageListener> Listener;
				if (OnProgress)
				{
					Listener = MakeShared<FEFBNativeStorageListener>(ServiceCore, HandleCtrl, MoveTemp(OnProgress));
				}
				const FString FileUri = EFBNativeServicePrivate::ToLocalFileUri(LocalFilePath);
				const firebase::storage::Metadata NativeMeta = BuildNativeMeta(Options);

				const firebase::Future<firebase::storage::Metadata> Fut = RefKeepAlive
					->PutFile(EFBFutureBridge::ToStdString(FileUri).c_str(), NativeMeta, Listener.Get(), &Ctrl.Get());

				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<firebase::storage::Metadata, FEFBStorageMetadata>(
					Fut, ServiceCore, EEFBService::Storage, true,
					[](const firebase::storage::Metadata& M) { return EFBNativeCodecs::MetadataToEFBMetadata(M); },
					[WeakSelf, RefKeepAlive, Ctrl, Listener, HandleCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& Err, FEFBStorageMetadata Meta) mutable
					{
						HandleCtrl->bDone = true;
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive, Ctrl, Listener);
						}
						if (OnDone) OnDone(Err, Meta);
					},
					Options.TimeoutSeconds);

				return WireController(Ctrl, HandleCtrl);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBStorageMetadata()); });
				return FEFBTransferHandle();
			}
		}

		virtual FEFBTransferHandle GetBytes(const FString& ObjectPath, const FEFBTransferOptions& Options,
			TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				const int64 MaxBytes = Options.MaxDownloadBytes > 0 ? Options.MaxDownloadBytes : DefaultDownloadMaxBytes;
				auto Buffer = MakeShared<TArray<uint8>>();
				Buffer->SetNumUninitialized(static_cast<int32>(FMath::Clamp<int64>(MaxBytes, 1, 256 * 1024 * 1024)));
				auto Ctrl = MakeShared<firebase::storage::Controller>();
				auto HandleCtrl = MakeShared<FEFBTransferHandle::FControl>();
				TSharedPtr<FEFBNativeStorageListener> Listener;
				if (OnProgress)
				{
					Listener = MakeShared<FEFBNativeStorageListener>(ServiceCore, HandleCtrl, MoveTemp(OnProgress));
				}

				const firebase::Future<size_t> Fut = RefKeepAlive
					->GetBytes(Buffer->GetData(), static_cast<size_t>(Buffer->Num()), Listener.Get(), &Ctrl.Get());

				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<size_t, int64>(
					Fut, ServiceCore, EEFBService::Storage, false,
					[](const size_t& BytesRead) { return static_cast<int64>(BytesRead); },
					[WeakSelf, RefKeepAlive, Buffer, Ctrl, Listener, HandleCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& Err, int64 BytesRead) mutable
					{
						HandleCtrl->bDone = true;
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive, Ctrl, Listener, Buffer);
						}
						if (!Err.IsOk())
						{
							if (OnDone) OnDone(Err, {});
							return;
						}
						Buffer->SetNum(static_cast<int32>(FMath::Clamp<int64>(BytesRead, 0, Buffer->Num())), EAllowShrinking::No);
						if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), *Buffer);
					},
					Options.TimeoutSeconds);

				return WireController(Ctrl, HandleCtrl);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, {}); });
				return FEFBTransferHandle();
			}
		}

		virtual FEFBTransferHandle GetFile(const FString& ObjectPath, const FString& LocalFilePath, const FEFBTransferOptions& Options,
			TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&)> OnDone) override
		{
			if (!EFJson::IsFileAccessAllowed(LocalFilePath, /*bForWrite=*/true, TEXT("UEFBStorageSubsystem::GetFile")))
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
				{
					if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::PermissionDenied, TEXT("File access denied by policy.")));
				});
				return FEFBTransferHandle();
			}

			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				const int64 MaxBytes = Options.MaxDownloadBytes > 0 ? Options.MaxDownloadBytes : 0;
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(LocalFilePath), true);
				const FString TempFile = LocalFilePath + TEXT(".efbtmp.") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
				const FString TempUri = EFBNativeServicePrivate::ToLocalFileUri(TempFile);

				auto Ctrl = MakeShared<firebase::storage::Controller>();
				auto HandleCtrl = MakeShared<FEFBTransferHandle::FControl>();
				TSharedPtr<FEFBNativeStorageListener> Listener;
				if (OnProgress)
				{
					Listener = MakeShared<FEFBNativeStorageListener>(ServiceCore, HandleCtrl, MoveTemp(OnProgress));
				}

				const firebase::Future<size_t> Fut = RefKeepAlive
					->GetFile(EFBFutureBridge::ToStdString(TempUri).c_str(), Listener.Get(), &Ctrl.Get());

				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<size_t, int64>(
					Fut, ServiceCore, EEFBService::Storage, false,
					[](const size_t& BytesRead) { return static_cast<int64>(BytesRead); },
					[WeakSelf, RefKeepAlive, TempFile, LocalFilePath, MaxBytes, Ctrl, Listener, HandleCtrl, OnDone = MoveTemp(OnDone)](const FEFBError& Err, int64 BytesRead) mutable
					{
						HandleCtrl->bDone = true;
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive, Ctrl, Listener);
						}
						if (!Err.IsOk())
						{
							IFileManager::Get().Delete(*TempFile);
							if (OnDone) OnDone(Err);
							return;
						}
						const int64 ActualSize = IFileManager::Get().FileSize(*TempFile);
						if (MaxBytes > 0 && (BytesRead > MaxBytes || ActualSize > MaxBytes))
						{
							IFileManager::Get().Delete(*TempFile);
							if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::ResourceExhausted,
								FString::Printf(TEXT("Downloaded file exceeded MaxDownloadBytes (%lld bytes)."), MaxBytes)));
							return;
						}
						if (!IFileManager::Get().Move(*LocalFilePath, *TempFile, /*bReplace=*/true, /*bEvenIfReadOnly=*/true))
						{
							IFileManager::Get().Delete(*TempFile);
							if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to rename downloaded temp file.")));
							return;
						}
						if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage));
					},
					Options.TimeoutSeconds);

				return WireController(Ctrl, HandleCtrl);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
				return FEFBTransferHandle();
			}
		}

		virtual void GetDownloadUrl(const FString& ObjectPath, TFunction<void(const FEFBError&, const FString&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<std::string, FString>(
					RefKeepAlive->GetDownloadUrl(),
					ServiceCore, EEFBService::Storage, false,
					[](const std::string& S) { return EFBFutureBridge::FromStdString(S); },
					[WeakSelf, RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Url) mutable
					{
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive);
						}
						if (OnDone) OnDone(Err, Url);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FString()); });
			}
		}

		virtual void GetMetadata(const FString& ObjectPath, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<firebase::storage::Metadata, FEFBStorageMetadata>(
					RefKeepAlive->GetMetadata(),
					ServiceCore, EEFBService::Storage, false,
					[](const firebase::storage::Metadata& M) { return EFBNativeCodecs::MetadataToEFBMetadata(M); },
					[WeakSelf, RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBStorageMetadata& Meta) mutable
					{
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive);
						}
						if (OnDone) OnDone(Err, Meta);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBStorageMetadata()); });
			}
		}

		virtual void UpdateMetadata(const FString& ObjectPath, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				firebase::storage::Metadata NativeMeta;
				EFBNativeCodecs::ApplyEFBMetadataToNative(Metadata, NativeMeta);
				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<firebase::storage::Metadata, FEFBStorageMetadata>(
					RefKeepAlive->UpdateMetadata(NativeMeta),
					ServiceCore, EEFBService::Storage, true,
					[](const firebase::storage::Metadata& M) { return EFBNativeCodecs::MetadataToEFBMetadata(M); },
					[WeakSelf, RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBStorageMetadata& Meta) mutable
					{
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive);
						}
						if (OnDone) OnDone(Err, Meta);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBStorageMetadata()); });
			}
		}

		virtual void List(const FString& Prefix, int32 MaxResults, const FString& PageToken, bool bIncludeMetadata, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnDone, bool bRecursive = false) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(Prefix).c_str()));
				const int32 Clamped = FMath::Clamp(MaxResults, 1, 1000);
				const std::string TokUtf8 = EFBFutureBridge::ToStdString(PageToken);
				const firebase::Future<firebase::storage::StorageListResult> Fut = RefKeepAlive
					->List(Clamped, TokUtf8.empty() ? nullptr : TokUtf8.c_str());

				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<firebase::storage::StorageListResult, FEFBStorageListResult>(
					Fut, ServiceCore, EEFBService::Storage, false,
					[](const firebase::storage::StorageListResult& Res)
					{
						FEFBStorageListResult Out;
						Out.NextPageToken = EFBFutureBridge::FromStdString(Res.next_page_token());
						for (firebase::storage::StorageReference Ref : Res.items())
						{
							FEFBStorageItem Item;
							Item.Name = EFBFutureBridge::FromStdString(Ref.name());
							Item.FullPath = EFBFutureBridge::FromStdString(Ref.full_path());
							Item.Bucket = EFBFutureBridge::FromStdString(Ref.bucket());
							Out.Items.Add(MoveTemp(Item));
						}
						for (firebase::storage::StorageReference Pref : Res.prefixes())
						{
							Out.Prefixes.Add(EFBFutureBridge::FromStdString(Pref.full_path()));
						}
						return Out;
					},
					[WeakSelf, RefKeepAlive, bIncludeMetadata, bRecursive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, FEFBStorageListResult Page) mutable
					{
						TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin();
						if (Self.IsValid())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive);
						}
						if (!Err.IsOk() || !Self.IsValid())
						{
							if (OnDone) OnDone(Err.IsOk() ? FEFBError::Cancelled(EEFBService::Storage) : Err, FEFBStorageListResult());
							return;
						}

						auto FinishWithOptionalMetadata = [WeakSelf, bIncludeMetadata, OnDone = MoveTemp(OnDone)](FEFBStorageListResult Combined) mutable
						{
							TSharedPtr<FEFBNativeStorageBackend> Inner = WeakSelf.Pin();
							if (!bIncludeMetadata || Combined.Items.Num() == 0 || !Inner.IsValid())
							{
								if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), Combined);
								return;
							}

							struct FMetaGather
							{
								FEFBStorageListResult Result;
								int32 Remaining = 0;
								bool bFailed = false;
								TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnDone;
							};
							TSharedRef<FMetaGather> Gather = MakeShared<FMetaGather>();
							Gather->Result = MoveTemp(Combined);
							Gather->Remaining = Gather->Result.Items.Num();
							Gather->OnDone = MoveTemp(OnDone);

							for (int32 i = 0; i < Gather->Result.Items.Num(); ++i)
							{
								Inner->GetMetadata(Gather->Result.Items[i].FullPath, [Gather, i](const FEFBError& MetaErr, const FEFBStorageMetadata& Meta)
								{
									if (Gather->bFailed) return;
									if (!MetaErr.IsOk())
									{
										Gather->bFailed = true;
										if (Gather->OnDone) Gather->OnDone(MetaErr, FEFBStorageListResult());
										return;
									}
									Gather->Result.Items[i].SizeBytes = Meta.SizeBytes;
									Gather->Result.Items[i].UpdatedAt = Meta.UpdatedAt;
									Gather->Result.Items[i].bHasMetadata = true;
									if (--Gather->Remaining == 0 && Gather->OnDone)
									{
										Gather->OnDone(FEFBError::Ok(EEFBService::Storage), Gather->Result);
									}
								});
							}
						};

						if (!bRecursive || Page.Prefixes.Num() == 0)
						{
							FinishWithOptionalMetadata(MoveTemp(Page));
							return;
						}

						// Recurse into child prefixes so nested cloud files are returned just like delimiter-less REST List.
						struct FSubGather
						{
							FEFBStorageListResult Combined;
							int32 Remaining = 0;
							bool bFailed = false;
							TFunction<void(FEFBStorageListResult)> OnAll;
							TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnFail;
						};
						TSharedRef<FSubGather> Sub = MakeShared<FSubGather>();
						TArray<FString> ChildPrefixes = MoveTemp(Page.Prefixes);
						Page.Prefixes.Reset();
						Sub->Combined = MoveTemp(Page);
						Sub->Remaining = ChildPrefixes.Num();
						Sub->OnAll = MoveTemp(FinishWithOptionalMetadata);
						Sub->OnFail = [Sub](const FEFBError& E, const FEFBStorageListResult&) { (void)E; };

						for (const FString& ChildPrefix : ChildPrefixes)
						{
							Self->List(ChildPrefix, 1000, FString(), /*bIncludeMetadata=*/false,
								[Sub](const FEFBError& SubErr, const FEFBStorageListResult& SubRes)
								{
									if (Sub->bFailed) return;
									if (SubErr.IsOk())
									{
										Sub->Combined.Items.Append(SubRes.Items);
									}
									if (--Sub->Remaining == 0 && Sub->OnAll)
									{
										Sub->OnAll(MoveTemp(Sub->Combined));
									}
								}, /*bRecursive=*/true);
						}
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBStorageListResult()); });
			}
		}

		virtual void DeleteObject(const FString& ObjectPath, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::storage::StorageReference>(
					NativeStorage->GetReference(EFBFutureBridge::ToStdString(ObjectPath).c_str()));
				TWeakPtr<FEFBNativeStorageBackend> WeakSelf = AsWeak();
				EFBFutureBridge::BindVoid(
					RefKeepAlive->Delete(),
					ServiceCore, EEFBService::Storage, true,
					[WeakSelf, RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
					{
						if (TSharedPtr<FEFBNativeStorageBackend> Self = WeakSelf.Pin())
						{
							Self->RetireTransferObjectsLater(RefKeepAlive);
						}
						if (OnDone) OnDone(Err);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchStorageSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void CancelAllTransfers() override
		{
			for (const TWeakPtr<FEFBTransferHandle::FControl>& WeakCtrl : ActiveControls)
			{
				if (TSharedPtr<FEFBTransferHandle::FControl> Ctrl = WeakCtrl.Pin())
				{
					if (!Ctrl->bDone && Ctrl->CancelFn)
					{
						Ctrl->bDone = true;
						Ctrl->CancelFn();
					}
				}
			}
			ActiveControls.Reset();
		}

	private:
		firebase::storage::Storage* NativeStorage = nullptr;
		int64 DefaultDownloadMaxBytes = 16 * 1024 * 1024;
		TSharedRef<FEFBServiceCore> ServiceCore;
		TArray<TWeakPtr<FEFBTransferHandle::FControl>> ActiveControls;
	};
}
#endif

TSharedPtr<IEFBStorageBackend> EFBNativeBackends::CreateStorageBackend(
	const FString& AppName, const FString& Bucket, const FEFBEmulatorConfig& Emulator,
	int64 DefaultDownloadMaxBytes, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
#if WITH_EFB_STORAGE
	firebase::storage::Storage* St = FEFBAppRegistry::Get().GetStorage(AppName, Bucket, Emulator);
	if (!St) return nullptr;
	return MakeShared<FEFBNativeStorageBackend>(St, DefaultDownloadMaxBytes, ServiceCore);
#else
	(void)AppName; (void)Bucket; (void)Emulator; (void)DefaultDownloadMaxBytes; (void)ServiceCore;
	return nullptr;
#endif
}

// ─── Functions Native Back End ────────────────────────────────────────────────

#if WITH_EFB_FUNCTIONS
namespace
{
	class FEFBNativeFunctionsBackend final : public IEFBFunctionsBackend
	{
	public:
		FEFBNativeFunctionsBackend(FString InAppName, FString InDefaultRegion, FEFBEmulatorConfig InEmulator, TSharedRef<FEFBServiceCore> InCore)
			: AppName(MoveTemp(InAppName))
			, DefaultRegion(InDefaultRegion.IsEmpty() ? TEXT("us-central1") : MoveTemp(InDefaultRegion))
			, Emulator(MoveTemp(InEmulator))
			, ServiceCore(MoveTemp(InCore))
		{
		}

		virtual void CallFunction(const FString& FunctionName, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone) override
		{
			const FString Region = Options.Region.IsEmpty() ? DefaultRegion : Options.Region;
			firebase::functions::Functions* Fn = FEFBAppRegistry::Get().GetFunctions(AppName, Region, Emulator);
			if (!Fn)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Functions, TEXT("Native Functions unavailable.")), FEFBCallResult()); });
				return;
			}
			try
			{
				firebase::functions::HttpsCallableOptions NativeOpts;
				NativeOpts.limited_use_app_check_token = Options.bLimitedUseAppCheckToken;
				auto RefKeepAlive = MakeShared<firebase::functions::HttpsCallableReference>(
					Fn->GetHttpsCallable(EFBFutureBridge::ToStdString(FunctionName).c_str(), NativeOpts));
				const firebase::Future<firebase::functions::HttpsCallableResult> Fut = Payload.IsNull()
					? RefKeepAlive->Call()
					: RefKeepAlive->Call(EFBNativeCodecs::ValueToVariant(Payload));
				EFBFutureBridge::Bind<firebase::functions::HttpsCallableResult, FEFBCallResult>(
					Fut, ServiceCore, EEFBService::Functions, true,
					[](const firebase::functions::HttpsCallableResult& Res)
					{
						FEFBCallResult Out;
						Out.Data = EFBNativeCodecs::VariantToValue(Res.data());
						return Out;
					},
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBCallResult& Res) mutable
					{
						FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
							[RefKeepAlive](float) { return false; }), 1.0f);
						if (OnDone) OnDone(Err, Res);
					},
					Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = FEFBError::InvalidArgument(EEFBService::Functions, FString::Printf(TEXT("Functions native SDK exception: %s"), UTF8_TO_TCHAR(Ex.what())));
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBCallResult()); });
			}
		}

		virtual void CallFunctionByUrl(const FString& Url, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone) override
		{
			firebase::functions::Functions* Fn = FEFBAppRegistry::Get().GetFunctions(AppName, DefaultRegion, Emulator);
			if (!Fn)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Functions, TEXT("Native Functions unavailable.")), FEFBCallResult()); });
				return;
			}
			try
			{
				firebase::functions::HttpsCallableOptions NativeOpts;
				NativeOpts.limited_use_app_check_token = Options.bLimitedUseAppCheckToken;
				auto RefKeepAlive = MakeShared<firebase::functions::HttpsCallableReference>(
					Fn->GetHttpsCallableFromURL(EFBFutureBridge::ToStdString(Url).c_str(), NativeOpts));
				const firebase::Future<firebase::functions::HttpsCallableResult> Fut = Payload.IsNull()
					? RefKeepAlive->Call()
					: RefKeepAlive->Call(EFBNativeCodecs::ValueToVariant(Payload));
				EFBFutureBridge::Bind<firebase::functions::HttpsCallableResult, FEFBCallResult>(
					Fut, ServiceCore, EEFBService::Functions, true,
					[](const firebase::functions::HttpsCallableResult& Res)
					{
						FEFBCallResult Out;
						Out.Data = EFBNativeCodecs::VariantToValue(Res.data());
						return Out;
					},
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBCallResult& Res) mutable
					{
						FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
							[RefKeepAlive](float) { return false; }), 1.0f);
						if (OnDone) OnDone(Err, Res);
					},
					Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = FEFBError::InvalidArgument(EEFBService::Functions, FString::Printf(TEXT("Functions native SDK exception: %s"), UTF8_TO_TCHAR(Ex.what())));
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBCallResult()); });
			}
		}

	private:
		FString AppName;
		FString DefaultRegion;
		FEFBEmulatorConfig Emulator;
		TSharedRef<FEFBServiceCore> ServiceCore;
	};
}
#endif

TSharedPtr<IEFBFunctionsBackend> EFBNativeBackends::CreateFunctionsBackend(
	const FString& AppName, const FString& DefaultRegion, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
#if WITH_EFB_FUNCTIONS
	return MakeShared<FEFBNativeFunctionsBackend>(AppName, DefaultRegion, Emulator, ServiceCore);
#else
	(void)AppName; (void)DefaultRegion; (void)Emulator; (void)ServiceCore;
	return nullptr;
#endif
}

// ─── Remote Config Native Back End ────────────────────────────────────────────

#if WITH_EFB_REMOTE_CONFIG
namespace
{
	class FEFBNativeRemoteConfigBackend final : public IEFBRemoteConfigBackend, public TSharedFromThis<FEFBNativeRemoteConfigBackend>
	{
	public:
		FEFBNativeRemoteConfigBackend(firebase::remote_config::RemoteConfig* InRc, TSharedRef<FEFBServiceCore> InCore)
			: NativeRc(InRc)
			, ServiceCore(MoveTemp(InCore))
		{
		}

		virtual bool IsNativeBackend() const override { return true; }

		virtual FEFBBackendCapabilities GetCapabilities() const override
		{
			FEFBBackendCapabilities Caps;
#if PLATFORM_ANDROID || PLATFORM_IOS
			Caps.bSupportsRealtimeConfig = true;
#else
			Caps.bSupportsRealtimeConfig = false; // Desktop SDK listener is a no-op (§8.7)
#endif
			return Caps;
		}

		virtual void Fetch(const FString&, const FString&, const FString&, const FString&,
			const TMap<FString, FString>& CustomSignals, float FetchTimeoutSeconds,
			TFunction<void(const FEFBError&, const FEFBRemoteConfigFetchOutcome&)> OnDone) override
		{
			if (!NativeRc)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::RemoteConfig, TEXT("Native Remote Config unavailable.")), FEFBRemoteConfigFetchOutcome()); });
				return;
			}

			TWeakPtr<FEFBNativeRemoteConfigBackend> WeakSelf = AsWeak();
			TSharedRef<FEFBServiceCore> Core = ServiceCore;

			auto RunFetchStep = [WeakSelf, Core, FetchTimeoutSeconds, OnDone = MoveTemp(OnDone)]() mutable
			{
				TSharedPtr<FEFBNativeRemoteConfigBackend> Self = WeakSelf.Pin();
				if (!Self.IsValid() || !Self->NativeRc)
				{
					if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::RemoteConfig), FEFBRemoteConfigFetchOutcome());
					return;
				}
				try
				{
					// Fetch ONLY — never auto-activate; caller invokes Activate() explicitly (§8.7).
					EFBFutureBridge::BindVoid(Self->NativeRc->Fetch(0), Core, EEFBService::RemoteConfig, false,
						[OnDone = MoveTemp(OnDone)](const FEFBError& FetchErr) mutable
						{
							FEFBRemoteConfigFetchOutcome Outcome;
							Outcome.State = FetchErr.IsOk() ? TEXT("UPDATE") : FString();
							if (OnDone) OnDone(FetchErr, Outcome);
						},
						FetchTimeoutSeconds);
				}
				catch (const std::exception& Ex)
				{
					if (OnDone) OnDone(FEFBError::InvalidArgument(EEFBService::RemoteConfig, FString::Printf(TEXT("RemoteConfig Fetch exception: %s"), UTF8_TO_TCHAR(Ex.what()))), FEFBRemoteConfigFetchOutcome());
				}
			};

			auto RunSignalsThenFetch = [WeakSelf, Core, CustomSignals, RunFetchStep = MoveTemp(RunFetchStep)]() mutable
			{
				TSharedPtr<FEFBNativeRemoteConfigBackend> Self = WeakSelf.Pin();
				if (!Self.IsValid() || !Self->NativeRc) return;
				if (CustomSignals.Num() == 0)
				{
					RunFetchStep();
					return;
				}
				try
				{
					std::map<std::string, firebase::Variant> NativeSignals;
					for (const auto& Pair : CustomSignals)
					{
						NativeSignals.emplace(EFBFutureBridge::ToStdString(Pair.Key), firebase::Variant::FromMutableString(EFBFutureBridge::ToStdString(Pair.Value)));
					}
					EFBFutureBridge::BindVoid(Self->NativeRc->SetCustomSignals(NativeSignals), Core, EEFBService::RemoteConfig, false,
						[RunFetchStep = MoveTemp(RunFetchStep)](const FEFBError&) mutable
						{
							RunFetchStep();
						});
				}
				catch (const std::exception&)
				{
					RunFetchStep();
				}
			};

			try
			{
				if (FetchTimeoutSeconds > 0.f)
				{
					firebase::remote_config::ConfigSettings NativeSettings = NativeRc->GetConfigSettings();
					NativeSettings.fetch_timeout_in_milliseconds = static_cast<uint64_t>(FetchTimeoutSeconds * 1000.f);
					EFBFutureBridge::BindVoid(NativeRc->SetConfigSettings(NativeSettings), Core, EEFBService::RemoteConfig, false,
						[RunSignalsThenFetch = MoveTemp(RunSignalsThenFetch)](const FEFBError&) mutable
						{
							RunSignalsThenFetch();
						});
				}
				else
				{
					RunSignalsThenFetch();
				}
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = FEFBError::InvalidArgument(EEFBService::RemoteConfig, FString::Printf(TEXT("RemoteConfig config exception: %s"), UTF8_TO_TCHAR(Ex.what())));
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBRemoteConfigFetchOutcome()); });
			}
		}

		virtual void ActivateNative(TFunction<void(const FEFBError&, bool bChanged, const TMap<FString, FString>& Entries)> OnDone) override
		{
			if (!NativeRc)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::RemoteConfig, TEXT("Native Remote Config unavailable.")), false, {}); });
				return;
			}
			try
			{
				TWeakPtr<FEFBNativeRemoteConfigBackend> WeakSelf = AsWeak();
				EFBFutureBridge::Bind<bool, bool>(
					NativeRc->Activate(), ServiceCore, EEFBService::RemoteConfig, false,
					[](const bool& Changed) { return Changed; },
					[WeakSelf, OnDone = MoveTemp(OnDone)](const FEFBError& Err, bool bChanged) mutable
					{
						TMap<FString, FString> Entries;
						TSharedPtr<FEFBNativeRemoteConfigBackend> Self = WeakSelf.Pin();
						if (Err.IsOk() && Self.IsValid() && Self->NativeRc)
						{
							try
							{
								for (const std::string& K : Self->NativeRc->GetKeys())
								{
									Entries.Add(EFBFutureBridge::FromStdString(K), EFBFutureBridge::FromStdString(Self->NativeRc->GetString(K.c_str())));
								}
							}
							catch (const std::exception&)
							{
							}
						}
						if (OnDone) OnDone(Err, bChanged, Entries);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = FEFBError::InvalidArgument(EEFBService::RemoteConfig, FString::Printf(TEXT("RemoteConfig Activate exception: %s"), UTF8_TO_TCHAR(Ex.what())));
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, false, {}); });
			}
		}

	private:
		firebase::remote_config::RemoteConfig* NativeRc = nullptr;
		TSharedRef<FEFBServiceCore> ServiceCore;
	};
}
#endif

TSharedPtr<IEFBRemoteConfigBackend> EFBNativeBackends::CreateRemoteConfigBackend(const FString& AppName, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
#if WITH_EFB_REMOTE_CONFIG
	firebase::remote_config::RemoteConfig* Rc = FEFBAppRegistry::Get().GetRemoteConfig(AppName);
	if (!Rc) return nullptr;
	return MakeShared<FEFBNativeRemoteConfigBackend>(Rc, ServiceCore);
#else
	(void)AppName; (void)ServiceCore;
	return nullptr;
#endif
}

// ─── App Check Native Back End ────────────────────────────────────────────────

#if WITH_EFB_APP_CHECK
namespace
{
	class FEFBNativeAppCheckBackend final : public IEFBAppCheckBackend
	{
	public:
		FEFBNativeAppCheckBackend(firebase::app_check::AppCheck* InAppCheck, TSharedRef<FEFBServiceCore> InCore)
			: NativeAppCheck(InAppCheck)
			, ServiceCore(MoveTemp(InCore))
		{
		}

		virtual bool IsNativeBackend() const override { return true; }

		virtual void GetNativeToken(bool bForceRefresh, bool bLimitedUse, TFunction<void(const FEFBError&, const FString&, int64)> OnDone) override
		{
			if (!NativeAppCheck)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::AppCheck, TEXT("Native App Check unavailable.")), FString(), 0); });
				return;
			}
			try
			{
				const firebase::Future<firebase::app_check::AppCheckToken> Fut = bLimitedUse
					? NativeAppCheck->GetLimitedUseAppCheckToken()
					: NativeAppCheck->GetAppCheckToken(bForceRefresh);

				struct FTokenPair { FString Token; int64 TtlSec = 3600; };
				EFBFutureBridge::Bind<firebase::app_check::AppCheckToken, FTokenPair>(
					Fut, ServiceCore, EEFBService::AppCheck, false,
					[](const firebase::app_check::AppCheckToken& T)
					{
						FTokenPair P;
						P.Token = EFBFutureBridge::FromStdString(T.token);
						if (T.expire_time_millis > 0)
						{
							const int64 NowMs = FDateTime::UtcNow().ToUnixTimestamp() * 1000LL;
							P.TtlSec = FMath::Max<int64>(60, (static_cast<int64>(T.expire_time_millis) - NowMs) / 1000LL);
						}
						return P;
					},
					[OnDone = MoveTemp(OnDone)](const FEFBError& Err, FTokenPair P) mutable
					{
						if (OnDone) OnDone(Err, P.Token, P.TtlSec);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = FEFBError::InvalidArgument(EEFBService::AppCheck, FString::Printf(TEXT("AppCheck native SDK exception: %s"), UTF8_TO_TCHAR(Ex.what())));
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FString(), 0); });
			}
		}

		virtual void SetNativeAutoRefreshEnabled(bool bEnabled) override
		{
			if (NativeAppCheck)
			{
				try
				{
					NativeAppCheck->SetTokenAutoRefreshEnabled(bEnabled);
				}
				catch (const std::exception&)
				{
				}
			}
		}

		virtual void ExchangeDebugToken(const FString&, bool bLimitedUse, TFunction<void(const FEFBError&, const FString&, int64)> OnDone) override
		{
			GetNativeToken(/*bForceRefresh=*/true, bLimitedUse, MoveTemp(OnDone));
		}

		virtual void ExchangeCustomToken(const FString&, bool, TFunction<void(const FEFBError&, const FString&, int64)> OnDone) override
		{
			ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
			{
				if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::AppCheck, TEXT("ExchangeCustomToken uses the REST App Check exchange endpoint.")), FString(), 0);
			});
		}

	private:
		firebase::app_check::AppCheck* NativeAppCheck = nullptr;
		TSharedRef<FEFBServiceCore> ServiceCore;
	};
}
#endif

TSharedPtr<IEFBAppCheckBackend> EFBNativeBackends::CreateAppCheckBackend(const FString& AppName, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
#if WITH_EFB_APP_CHECK
	firebase::app_check::AppCheck* Ac = FEFBAppRegistry::Get().GetAppCheck(AppName);
	if (!Ac) return nullptr;
	return MakeShared<FEFBNativeAppCheckBackend>(Ac, ServiceCore);
#else
	(void)AppName; (void)ServiceCore;
	return nullptr;
#endif
}

#else // !WITH_EXTENDEDFIREBASE_SDK

TSharedPtr<IEFBStorageBackend> EFBNativeBackends::CreateStorageBackend(const FString&, const FString&, const FEFBEmulatorConfig&, int64, const TSharedRef<FEFBServiceCore>&) { return nullptr; }
TSharedPtr<IEFBFunctionsBackend> EFBNativeBackends::CreateFunctionsBackend(const FString&, const FString&, const FEFBEmulatorConfig&, const TSharedRef<FEFBServiceCore>&) { return nullptr; }
TSharedPtr<IEFBRemoteConfigBackend> EFBNativeBackends::CreateRemoteConfigBackend(const FString&, const TSharedRef<FEFBServiceCore>&) { return nullptr; }
TSharedPtr<IEFBAppCheckBackend> EFBNativeBackends::CreateAppCheckBackend(const FString&, const TSharedRef<FEFBServiceCore>&) { return nullptr; }

#endif
