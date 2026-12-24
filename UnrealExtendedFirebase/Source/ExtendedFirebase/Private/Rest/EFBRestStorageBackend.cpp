// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestStorageBackend.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBRestStoragePrivate
{
	constexpr int32 MultipartThresholdBytes = 256 * 1024;
	constexpr int32 InitialChunkBytes = 256 * 1024;
	constexpr int32 MaxChunkBytes = 32 * 1024 * 1024;

	void DeferCallback(TFunction<void()> Fn)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Fn = MoveTemp(Fn)](float) mutable
		{
			if (Fn) Fn();
			return false;
		}), 0.f);
	}

	FEFBStorageMetadata ParseV0Metadata(const TSharedPtr<FJsonObject>& Obj)
	{
		FEFBStorageMetadata Meta;
		if (!Obj.IsValid()) return Meta;
		Obj->TryGetStringField(TEXT("name"), Meta.Name);
		Obj->TryGetStringField(TEXT("bucket"), Meta.Bucket);
		Obj->TryGetStringField(TEXT("generation"), Meta.Generation);
		Obj->TryGetStringField(TEXT("metageneration"), Meta.Metageneration);
		Obj->TryGetStringField(TEXT("contentType"), Meta.ContentType);
		Obj->TryGetStringField(TEXT("cacheControl"), Meta.CacheControl);
		Obj->TryGetStringField(TEXT("contentDisposition"), Meta.ContentDisposition);
		Obj->TryGetStringField(TEXT("contentEncoding"), Meta.ContentEncoding);
		Obj->TryGetStringField(TEXT("contentLanguage"), Meta.ContentLanguage);
		Obj->TryGetStringField(TEXT("downloadTokens"), Meta.DownloadTokens);

		FString SizeStr, CreatedStr, UpdatedStr;
		if (Obj->TryGetStringField(TEXT("size"), SizeStr)) Meta.SizeBytes = FCString::Atoi64(*SizeStr);
		if (Obj->TryGetStringField(TEXT("timeCreated"), CreatedStr)) FEFBTimestamp::FromRfc3339(CreatedStr, Meta.CreatedAt);
		if (Obj->TryGetStringField(TEXT("updated"), UpdatedStr)) FEFBTimestamp::FromRfc3339(UpdatedStr, Meta.UpdatedAt);

		const TSharedPtr<FJsonObject>* Custom = nullptr;
		if (Obj->TryGetObjectField(TEXT("metadata"), Custom) && Custom && Custom->IsValid())
		{
			for (const auto& Pair : (*Custom)->Values)
			{
				FString V;
				if (Pair.Value.IsValid() && Pair.Value->TryGetString(V))
				{
					Meta.CustomMetadata.Add(FString(Pair.Key), V);
				}
			}
		}
		return Meta;
	}

	TSharedRef<FJsonObject> TransferOptionsToMetadataJson(const FString& ObjectPath, const FEFBTransferOptions& Options)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), ObjectPath);
		if (!Options.ContentType.IsEmpty()) Obj->SetStringField(TEXT("contentType"), Options.ContentType);
		if (!Options.CacheControl.IsEmpty()) Obj->SetStringField(TEXT("cacheControl"), Options.CacheControl);
		if (!Options.ContentDisposition.IsEmpty()) Obj->SetStringField(TEXT("contentDisposition"), Options.ContentDisposition);
		if (!Options.ContentEncoding.IsEmpty()) Obj->SetStringField(TEXT("contentEncoding"), Options.ContentEncoding);
		if (!Options.ContentLanguage.IsEmpty()) Obj->SetStringField(TEXT("contentLanguage"), Options.ContentLanguage);
		if (Options.CustomMetadata.Num() > 0)
		{
			const TSharedRef<FJsonObject> Custom = MakeShared<FJsonObject>();
			for (const TPair<FString, FString>& P : Options.CustomMetadata)
			{
				Custom->SetStringField(P.Key, P.Value);
			}
			Obj->SetObjectField(TEXT("metadata"), Custom);
		}
		return Obj;
	}
}

FEFBRestStorageBackend::FEFBRestStorageBackend(
	FString InBucket,
	FString InAppId,
	TSharedRef<FEFBRestClient> InRestClient,
	int64 InDefaultDownloadMaxBytes,
	int64 InMaxRestTransferBytes)
	: Bucket(MoveTemp(InBucket))
	, AppId(MoveTemp(InAppId))
	, RestClient(MoveTemp(InRestClient))
	, DefaultDownloadMaxBytes(FMath::Max<int64>(1024, InDefaultDownloadMaxBytes))
	, MaxRestTransferBytes(FMath::Max<int64>(1024, InMaxRestTransferBytes))
{
}

FEFBRestStorageBackend::~FEFBRestStorageBackend()
{
	CancelAllTransfers();
}

FEFBBackendCapabilities FEFBRestStorageBackend::GetCapabilities() const
{
	FEFBBackendCapabilities Caps;
	Caps.bSupportsTransferPause = false; // Native only (§8.5)
	return Caps;
}

void FEFBRestStorageBackend::AttachGmpHeader(FEFBRestRequest& Req) const
{
	if (!AppId.IsEmpty())
	{
		Req.Http.Headers.Add(TEXT("X-Firebase-GMPID"), AppId);
	}
}

float FEFBRestStorageBackend::ComputeTransferTimeout(int64 SizeBytes, float ExplicitTimeout) const
{
	if (ExplicitTimeout > 0.f) return ExplicitTimeout;
	// Scale timeout with size: 30s base + 1s per 64 KiB, capped at 600s (§7.4, §8.5)
	const float Scaled = 30.f + static_cast<float>(SizeBytes) / (64.f * 1024.f);
	return FMath::Clamp(Scaled, 30.f, 600.f);
}

void FEFBRestStorageBackend::CancelAllTransfers()
{
	// Clear queued replacement uploads FIRST so cancelling in-flight transfers does not promote them.
	TMap<FString, TSharedRef<FPendingUpload>> Queued = MoveTemp(QueuedReplacementUploadByObject);
	QueuedReplacementUploadByObject.Reset();
	for (auto& Pair : Queued)
	{
		Pair.Value->bCancelled = true;
		Pair.Value->Control->bDone = true;
		ActiveTransferControls.Remove(Pair.Value->Control);
		if (Pair.Value->OnDone)
		{
			TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> Cb = MoveTemp(Pair.Value->OnDone);
			Pair.Value->OnDone = nullptr;
			Cb(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		}
	}

	TArray<TSharedPtr<FEFBTransferHandle::FControl>> Controls = MoveTemp(ActiveTransferControls);
	ActiveTransferControls.Reset();
	for (const TSharedPtr<FEFBTransferHandle::FControl>& Ctrl : Controls)
	{
		if (Ctrl.IsValid() && !Ctrl->bDone && Ctrl->CancelFn)
		{
			Ctrl->bDone = true;
			TFunction<void()> Fn = MoveTemp(Ctrl->CancelFn);
			Ctrl->CancelFn = nullptr;
			Fn();
		}
	}
}

FEFBTransferHandle FEFBRestStorageBackend::PutBytes(
	const FString& ObjectPath,
	const TArray<uint8>& Bytes,
	const FEFBTransferOptions& Options,
	TFunction<void(const FEFBTransferProgress&)> OnProgress,
	TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone)
{
	if (Bytes.Num() > MaxRestTransferBytes)
	{
		EFBRestStoragePrivate::DeferCallback([OnDone = MoveTemp(OnDone), Limit = MaxRestTransferBytes]() mutable
		{
			if (OnDone) OnDone(FEFBError::InvalidArgument(EEFBService::Storage,
				FString::Printf(TEXT("Upload exceeds MaxRestTransferBytes (%lld bytes)."), Limit)), FEFBStorageMetadata());
		});
		return FEFBTransferHandle();
	}

	const TSharedRef<FEFBTransferHandle::FControl> Control = MakeShared<FEFBTransferHandle::FControl>();
	const TSharedRef<FPendingUpload> Upload = MakeShared<FPendingUpload>(FPendingUpload{
		ObjectPath,
		MakeShared<TArray<uint8>>(Bytes),
		Options,
		MoveTemp(OnProgress),
		MoveTemp(OnDone),
		Control
	});

	TWeakPtr<FEFBRestStorageBackend> WeakSelf = AsWeak();
	Control->CancelFn = [WeakSelf, Upload]()
	{
		Upload->bCancelled = true;
		if (TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin())
		{
			if (Upload->ActiveHttpHandle.IsValid())
			{
				Self->RestClient->Cancel(Upload->ActiveHttpHandle);
				Upload->ActiveHttpHandle.Reset();
			}
			// If queued as replacement, remove from queue and complete as Cancelled
			if (const TSharedRef<FPendingUpload>* Queued = Self->QueuedReplacementUploadByObject.Find(Upload->ObjectPath))
			{
				if (&(*Queued).Get() == &Upload.Get())
				{
					Self->QueuedReplacementUploadByObject.Remove(Upload->ObjectPath);
					if (Upload->OnDone) Upload->OnDone(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
					return;
				}
			}
			Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		}
	};

	ActiveTransferControls.Add(Control);
	StartOrQueueUpload(Upload);
	return FEFBTransferHandle(Control);
}

void FEFBRestStorageBackend::StartOrQueueUpload(const TSharedRef<FPendingUpload>& Upload)
{
	// One active write per object name; newer queued write replaces any older queued write (§8.5)
	if (InFlightUploadsByObject.Contains(Upload->ObjectPath))
	{
		if (TSharedRef<FPendingUpload>* OlderQueued = QueuedReplacementUploadByObject.Find(Upload->ObjectPath))
		{
			const TSharedRef<FPendingUpload> Replaced = *OlderQueued;
			Replaced->bCancelled = true;
			Replaced->Control->bDone = true;
			EFBRestStoragePrivate::DeferCallback([Cb = MoveTemp(Replaced->OnDone)]() mutable
			{
				if (Cb) Cb(FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
			});
		}
		QueuedReplacementUploadByObject.Add(Upload->ObjectPath, Upload);
		return;
	}

	InFlightUploadsByObject.Add(Upload->ObjectPath, Upload);
	BeginUploadNow(Upload);
}

void FEFBRestStorageBackend::BeginUploadNow(const TSharedRef<FPendingUpload>& Upload)
{
	if (Upload->bCancelled)
	{
		FinishUploadAndAdvanceQueue(Upload, FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		return;
	}

	const FString MetaJson = EFBCodecs::SerializeJsonObject(EFBRestStoragePrivate::TransferOptionsToMetadataJson(Upload->ObjectPath, Upload->Options));
	const FString ContentType = Upload->Options.ContentType.IsEmpty() ? TEXT("application/octet-stream") : Upload->Options.ContentType;
	const int64 TotalBytes = Upload->Bytes->Num();

	if (Upload->OnProgress)
	{
		EFBRestStoragePrivate::DeferCallback([Upload, TotalBytes]()
		{
			if (!Upload->bCancelled && Upload->OnProgress)
			{
				Upload->OnProgress(FEFBTransferProgress{ 0, TotalBytes, 0.f });
			}
		});
	}

	TWeakPtr<FEFBRestStorageBackend> WeakSelf = AsWeak();

	// Small upload <= 256 KiB: single multipart upload (§7.3)
	if (TotalBytes <= EFBRestStoragePrivate::MultipartThresholdBytes)
	{
		const FString Boundary = TEXT("efb_v0_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FEFBRestRequest Req;
		Req.Service = EEFBService::Storage;
		Req.bIsWrite = true;
		Req.RetryKind = EEFBRetryKind::IdempotentWrite;
		Req.Http.Verb = EEFHttpVerb::Post;
		Req.Http.Url = EFBRestEndpoints::FirebaseStorageUploadUrl(Bucket, Upload->ObjectPath);
		Req.Http.Headers.Add(TEXT("X-Goog-Upload-Protocol"), TEXT("multipart"));
		Req.Http.ContentType = FString::Printf(TEXT("multipart/related; boundary=%s"), *Boundary);
		Req.Http.BodyBytes = EFBRestEndpoints::BuildMultipartUploadBody(MetaJson, *Upload->Bytes, ContentType, Boundary);
		Req.Http.TimeoutSeconds = ComputeTransferTimeout(TotalBytes, Upload->Options.TimeoutSeconds);
		AttachGmpHeader(Req);

		Req.OnProgress = [Upload, TotalBytes](uint64 BytesSent, uint64, int64)
		{
			if (!Upload->bCancelled && Upload->OnProgress && TotalBytes > 0)
			{
				const int64 Clamped = FMath::Min<int64>(static_cast<int64>(BytesSent), TotalBytes);
				Upload->OnProgress(FEFBTransferProgress{ Clamped, TotalBytes, static_cast<float>(Clamped) / static_cast<float>(TotalBytes) });
			}
		};

		Upload->ActiveHttpHandle = RestClient->Send(Req, [WeakSelf, Upload, TotalBytes](const FEFBRestResponse& Resp)
		{
			TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin();
			if (!Self.IsValid() || Upload->bCancelled) return;
			Upload->ActiveHttpHandle.Reset();

			if (!Resp.IsOk())
			{
				Self->FinishUploadAndAdvanceQueue(Upload, Resp.Error, FEFBStorageMetadata());
				return;
			}
			if (Upload->OnProgress)
			{
				Upload->OnProgress(FEFBTransferProgress{ TotalBytes, TotalBytes, 1.f });
			}
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to parse Storage upload metadata JSON.")), FEFBStorageMetadata());
				return;
			}
			Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Ok(EEFBService::Storage), EFBRestStoragePrivate::ParseV0Metadata(Root));
		});
		return;
	}

	// Resumable upload (> 256 KiB): start session (§7.3)
	FEFBRestRequest StartReq;
	StartReq.Service = EEFBService::Storage;
	StartReq.bIsWrite = true;
	StartReq.bExpectJson = false;
	StartReq.RetryKind = EEFBRetryKind::IdempotentWrite;
	StartReq.Http.Verb = EEFHttpVerb::Post;
	StartReq.Http.Url = EFBRestEndpoints::FirebaseStorageUploadUrl(Bucket, Upload->ObjectPath);
	StartReq.Http.Headers.Add(TEXT("X-Goog-Upload-Protocol"), TEXT("resumable"));
	StartReq.Http.Headers.Add(TEXT("X-Goog-Upload-Command"), TEXT("start"));
	StartReq.Http.Headers.Add(TEXT("X-Goog-Upload-Header-Content-Length"), LexToString(TotalBytes));
	StartReq.Http.Headers.Add(TEXT("X-Goog-Upload-Header-Content-Type"), ContentType);
	StartReq.Http.Body = MetaJson;
	AttachGmpHeader(StartReq);

	Upload->ActiveHttpHandle = RestClient->Send(StartReq, [WeakSelf, Upload](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Upload->bCancelled) return;
		Upload->ActiveHttpHandle.Reset();

		if (!Resp.IsOk())
		{
			Self->FinishUploadAndAdvanceQueue(Upload, Resp.Error, FEFBStorageMetadata());
			return;
		}
		FString SessionUrl = Resp.GetHeader(TEXT("X-Goog-Upload-URL"));
		if (SessionUrl.IsEmpty()) SessionUrl = Resp.GetHeader(TEXT("Location"));
		if (SessionUrl.IsEmpty())
		{
			Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Resumable upload start missing X-Goog-Upload-URL.")), FEFBStorageMetadata());
			return;
		}
		Self->SendNextResumableChunk(Upload, SessionUrl, 0, EFBRestStoragePrivate::InitialChunkBytes);
	});
}

void FEFBRestStorageBackend::SendNextResumableChunk(const TSharedRef<FPendingUpload>& Upload, const FString& SessionUrl, int32 Offset, int32 ChunkSize)
{
	if (Upload->bCancelled)
	{
		FinishUploadAndAdvanceQueue(Upload, FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		return;
	}

	const int32 Total = Upload->Bytes->Num();
	const int32 SendBytes = FMath::Min(ChunkSize, Total - Offset);
	const bool bIsFinal = (Offset + SendBytes) >= Total;

	FEFBRestRequest ChunkReq;
	ChunkReq.Service = EEFBService::Storage;
	ChunkReq.bIsWrite = true;
	ChunkReq.bExpectJson = bIsFinal;
	ChunkReq.bAllowResumable308 = true;
	ChunkReq.RetryKind = EEFBRetryKind::IdempotentWrite;
	ChunkReq.Http.Verb = EEFHttpVerb::Put;
	ChunkReq.Http.Url = SessionUrl;
	ChunkReq.Http.ContentType = TEXT("application/octet-stream");
	ChunkReq.Http.Headers.Add(TEXT("X-Goog-Upload-Command"), bIsFinal ? TEXT("upload, finalize") : TEXT("upload"));
	ChunkReq.Http.Headers.Add(TEXT("X-Goog-Upload-Offset"), LexToString(Offset));
	ChunkReq.Http.BodyBytes.Append(Upload->Bytes->GetData() + Offset, SendBytes);
	ChunkReq.Http.TimeoutSeconds = ComputeTransferTimeout(SendBytes, Upload->Options.TimeoutSeconds);
	AttachGmpHeader(ChunkReq);

	if (Upload->OnProgress && Total > 0)
	{
		ChunkReq.OnProgress = [Upload, Offset, SendBytes, Total](uint64 BytesSent, uint64, int64)
		{
			if (!Upload->bCancelled && Upload->OnProgress)
			{
				const int64 SentInChunk = FMath::Min<int64>(static_cast<int64>(BytesSent), SendBytes);
				const int64 Overall = FMath::Min<int64>(static_cast<int64>(Offset) + SentInChunk, Total);
				Upload->OnProgress(FEFBTransferProgress{ Overall, Total, static_cast<float>(Overall) / static_cast<float>(Total) });
			}
		};
	}

	TWeakPtr<FEFBRestStorageBackend> WeakSelf = AsWeak();
	const int32 NextOffset = Offset + SendBytes;
	const int32 NextChunkSize = FMath::Min(ChunkSize * 2, EFBRestStoragePrivate::MaxChunkBytes);

	Upload->ActiveHttpHandle = RestClient->Send(ChunkReq, [WeakSelf, Upload, SessionUrl, ChunkSize, NextOffset, NextChunkSize, Total, bIsFinal](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Upload->bCancelled) return;
		Upload->ActiveHttpHandle.Reset();

		if (!Resp.IsOk())
		{
			if (Resp.Error.IsRetryable() && Upload->ResumableRecoveriesLeft > 0)
			{
				--Upload->ResumableRecoveriesLeft;
				Self->QueryResumableSessionOffset(Upload, SessionUrl, ChunkSize, Resp.Error);
				return;
			}
			Self->FinishUploadAndAdvanceQueue(Upload, Resp.Error, FEFBStorageMetadata());
			return;
		}

		const FString UploadStatus = Resp.GetHeader(TEXT("X-Goog-Upload-Status"));
		if (UploadStatus.Equals(TEXT("cancelled"), ESearchCase::IgnoreCase))
		{
			Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
			return;
		}

		if (Upload->OnProgress && Total > 0)
		{
			Upload->OnProgress(FEFBTransferProgress{ NextOffset, Total, static_cast<float>(NextOffset) / static_cast<float>(Total) });
		}

		if (!bIsFinal && !UploadStatus.Equals(TEXT("final"), ESearchCase::IgnoreCase))
		{
			Self->SendNextResumableChunk(Upload, SessionUrl, NextOffset, NextChunkSize);
			return;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to parse Storage resumable upload metadata JSON.")), FEFBStorageMetadata());
			return;
		}
		Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Ok(EEFBService::Storage), EFBRestStoragePrivate::ParseV0Metadata(Root));
	});
}

void FEFBRestStorageBackend::QueryResumableSessionOffset(const TSharedRef<FPendingUpload>& Upload, const FString& SessionUrl, int32 ChunkSize, const FEFBError& OriginalError)
{
	if (Upload->bCancelled)
	{
		FinishUploadAndAdvanceQueue(Upload, FEFBError::Cancelled(EEFBService::Storage), FEFBStorageMetadata());
		return;
	}

	FEFBRestRequest QueryReq;
	QueryReq.Service = EEFBService::Storage;
	QueryReq.bIsWrite = true;
	QueryReq.bExpectJson = false;
	QueryReq.bAllowResumable308 = true;
	QueryReq.RetryKind = EEFBRetryKind::SafeRead;
	QueryReq.Http.Verb = EEFHttpVerb::Post;
	QueryReq.Http.Url = SessionUrl;
	QueryReq.Http.Headers.Add(TEXT("X-Goog-Upload-Command"), TEXT("query"));
	AttachGmpHeader(QueryReq);

	TWeakPtr<FEFBRestStorageBackend> WeakSelf = AsWeak();
	Upload->ActiveHttpHandle = RestClient->Send(QueryReq, [WeakSelf, Upload, SessionUrl, ChunkSize, OriginalError](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Upload->bCancelled) return;
		Upload->ActiveHttpHandle.Reset();

		if (!Resp.IsOk())
		{
			Self->FinishUploadAndAdvanceQueue(Upload, OriginalError, FEFBStorageMetadata());
			return;
		}

		const FString UploadStatus = Resp.GetHeader(TEXT("X-Goog-Upload-Status"));
		if (UploadStatus.Equals(TEXT("final"), ESearchCase::IgnoreCase))
		{
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
			{
				Self->FinishUploadAndAdvanceQueue(Upload, FEFBError::Ok(EEFBService::Storage), EFBRestStoragePrivate::ParseV0Metadata(Root));
			}
			else
			{
				Self->GetMetadata(Upload->ObjectPath, [WeakSelf, Upload](const FEFBError& MetaErr, const FEFBStorageMetadata& Meta)
				{
					if (TSharedPtr<FEFBRestStorageBackend> Inner = WeakSelf.Pin())
					{
						Inner->FinishUploadAndAdvanceQueue(Upload, MetaErr, Meta);
					}
				});
			}
			return;
		}

		if (UploadStatus.Equals(TEXT("active"), ESearchCase::IgnoreCase))
		{
			const FString ReceivedStr = Resp.GetHeader(TEXT("X-Goog-Upload-Size-Received"));
			const int32 Total = Upload->Bytes->Num();
			const int32 ServerOffset = FMath::Clamp(static_cast<int32>(FCString::Atoi64(*ReceivedStr)), 0, Total);
			if (ServerOffset < Total)
			{
				Self->SendNextResumableChunk(Upload, SessionUrl, ServerOffset, ChunkSize);
				return;
			}
		}

		Self->FinishUploadAndAdvanceQueue(Upload, OriginalError, FEFBStorageMetadata());
	});
}

void FEFBRestStorageBackend::FinishUploadAndAdvanceQueue(const TSharedRef<FPendingUpload>& Upload, const FEFBError& Error, const FEFBStorageMetadata& Metadata)
{
	Upload->Control->bDone = true;
	ActiveTransferControls.Remove(Upload->Control);

	if (const TSharedRef<FPendingUpload>* Active = InFlightUploadsByObject.Find(Upload->ObjectPath))
	{
		if (&(*Active).Get() == &Upload.Get())
		{
			InFlightUploadsByObject.Remove(Upload->ObjectPath);
		}
	}

	// Promote queued replacement upload if one is waiting for this object name (§8.5)
	if (TSharedRef<FPendingUpload>* Next = QueuedReplacementUploadByObject.Find(Upload->ObjectPath))
	{
		const TSharedRef<FPendingUpload> NextUpload = *Next;
		QueuedReplacementUploadByObject.Remove(Upload->ObjectPath);
		InFlightUploadsByObject.Add(NextUpload->ObjectPath, NextUpload);
		BeginUploadNow(NextUpload);
	}

	if (Upload->OnDone)
	{
		TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> Cb = MoveTemp(Upload->OnDone);
		Upload->OnDone = nullptr;
		Cb(Error, Metadata);
	}
}

FEFBTransferHandle FEFBRestStorageBackend::PutFile(
	const FString& ObjectPath,
	const FString& LocalFilePath,
	const FEFBTransferOptions& Options,
	TFunction<void(const FEFBTransferProgress&)> OnProgress,
	TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone)
{
	if (!EFJson::IsFileAccessAllowed(LocalFilePath, /*bForWrite=*/false, TEXT("UEFBStorageSubsystem::PutFile")))
	{
		EFBRestStoragePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::PermissionDenied, TEXT("File access denied by policy.")), FEFBStorageMetadata());
		});
		return FEFBTransferHandle();
	}

	const int64 FileSize = IFileManager::Get().FileSize(*LocalFilePath);
	if (FileSize < 0)
	{
		EFBRestStoragePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::NotFound, TEXT("Local file could not be read.")), FEFBStorageMetadata());
		});
		return FEFBTransferHandle();
	}
	if (FileSize > MaxRestTransferBytes)
	{
		EFBRestStoragePrivate::DeferCallback([OnDone = MoveTemp(OnDone), Limit = MaxRestTransferBytes]() mutable
		{
			if (OnDone) OnDone(FEFBError::InvalidArgument(EEFBService::Storage,
				FString::Printf(TEXT("Upload file exceeds MaxRestTransferBytes (%lld bytes)."), Limit)), FEFBStorageMetadata());
		});
		return FEFBTransferHandle();
	}

	TArray<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *LocalFilePath))
	{
		EFBRestStoragePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::NotFound, TEXT("Local file could not be read.")), FEFBStorageMetadata());
		});
		return FEFBTransferHandle();
	}
	return PutBytes(ObjectPath, FileBytes, Options, MoveTemp(OnProgress), MoveTemp(OnDone));
}

FEFBTransferHandle FEFBRestStorageBackend::GetBytes(
	const FString& ObjectPath,
	const FEFBTransferOptions& Options,
	TFunction<void(const FEFBTransferProgress&)> OnProgress,
	TFunction<void(const FEFBError&, const TArray<uint8>&)> OnDone)
{
	const int64 MaxBytes = Options.MaxDownloadBytes > 0
		? FMath::Min(Options.MaxDownloadBytes, MaxRestTransferBytes)
		: FMath::Min(DefaultDownloadMaxBytes, MaxRestTransferBytes);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bExpectJson = false;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FirebaseStorageObjectUrl(Bucket, ObjectPath);
	Req.Http.QueryParameters.Add(TEXT("alt"), TEXT("media"));
	Req.Http.ResponseBodyMode = EEFHttpResponseBodyMode::Bytes;
	Req.Http.MaxResponseBytes = MaxBytes;
	Req.Http.TimeoutSeconds = ComputeTransferTimeout(MaxBytes, Options.TimeoutSeconds);
	AttachGmpHeader(Req);

	const TSharedRef<FEFBTransferHandle::FControl> Control = MakeShared<FEFBTransferHandle::FControl>();
	if (OnProgress)
	{
		Req.OnProgress = [Control, OnProgress](uint64, uint64 BytesReceived, int64 TotalBytes)
		{
			if (!Control->bDone)
			{
				const float Frac = TotalBytes > 0 ? FMath::Clamp(static_cast<float>(BytesReceived) / static_cast<float>(TotalBytes), 0.f, 1.f) : 0.f;
				OnProgress(FEFBTransferProgress{ static_cast<int64>(BytesReceived), TotalBytes, Frac });
			}
		};
	}

	TWeakPtr<FEFBRestStorageBackend> WeakSelf = AsWeak();
	const FEFBRestRequestHandle HttpHandle = RestClient->Send(Req, [WeakSelf, Control, OnProgress, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		Control->bDone = true;
		if (TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin())
		{
			Self->ActiveTransferControls.Remove(Control);
		}
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, {});
			return;
		}
		if (OnProgress)
		{
			OnProgress(FEFBTransferProgress{ Resp.BodyBytes.Num(), Resp.BodyBytes.Num(), 1.f });
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), Resp.BodyBytes);
	});

	Control->CancelFn = [WeakSelf, Control, HttpHandle]()
	{
		if (TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin())
		{
			Self->ActiveTransferControls.Remove(Control);
			Self->RestClient->Cancel(HttpHandle);
		}
	};
	ActiveTransferControls.Add(Control);
	return FEFBTransferHandle(Control);
}

FEFBTransferHandle FEFBRestStorageBackend::GetFile(
	const FString& ObjectPath,
	const FString& LocalFilePath,
	const FEFBTransferOptions& Options,
	TFunction<void(const FEFBTransferProgress&)> OnProgress,
	TFunction<void(const FEFBError&)> OnDone)
{
	if (!EFJson::IsFileAccessAllowed(LocalFilePath, /*bForWrite=*/true, TEXT("UEFBStorageSubsystem::GetFile")))
	{
		EFBRestStoragePrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::PermissionDenied, TEXT("File access denied by policy.")));
		});
		return FEFBTransferHandle();
	}

	return GetBytes(ObjectPath, Options, MoveTemp(OnProgress), [LocalFilePath, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const TArray<uint8>& Data) mutable
	{
		if (!Err.IsOk())
		{
			if (OnDone) OnDone(Err);
			return;
		}
		// Write to a temporary file and atomically rename on completion (§8.5)
		const FString Dir = FPaths::GetPath(LocalFilePath);
		if (!Dir.IsEmpty()) IFileManager::Get().MakeDirectory(*Dir, true);
		const FString TempPath = LocalFilePath + TEXT(".efb.") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
		if (!FFileHelper::SaveArrayToFile(Data, *TempPath))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to write temporary download file.")));
			return;
		}
		if (!IFileManager::Get().Move(*LocalFilePath, *TempPath, /*bReplace=*/true, /*bEvenIfReadOnly=*/true))
		{
			IFileManager::Get().Delete(*TempPath);
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to move downloaded file to target path.")));
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage));
	});
}

void FEFBRestStorageBackend::GetDownloadUrl(const FString& ObjectPath, TFunction<void(const FEFBError&, const FString&)> OnDone)
{
	GetMetadata(ObjectPath, [BucketCopy = Bucket, ObjectPath, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBStorageMetadata& Meta) mutable
	{
		if (!Err.IsOk())
		{
			if (OnDone) OnDone(Err, FString());
			return;
		}
		FString Tokens = Meta.DownloadTokens;
		if (Tokens.IsEmpty())
		{
			if (const FString* Custom = Meta.CustomMetadata.Find(TEXT("firebaseStorageDownloadTokens")))
			{
				Tokens = *Custom;
			}
		}
		if (Tokens.IsEmpty())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::NotFound, TEXT("Storage object has no download token.")), FString());
			return;
		}
		int32 Comma = INDEX_NONE;
		if (Tokens.FindChar(TEXT(','), Comma)) Tokens = Tokens.Left(Comma);
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), EFBRestEndpoints::FirebaseStorageDownloadUrl(BucketCopy, ObjectPath, Tokens.TrimStartAndEnd()));
	});
}

void FEFBRestStorageBackend::GetMetadata(const FString& ObjectPath, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FirebaseStorageObjectUrl(Bucket, ObjectPath);
	AttachGmpHeader(Req);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBStorageMetadata());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to parse Storage metadata JSON.")), FEFBStorageMetadata());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), EFBRestStoragePrivate::ParseV0Metadata(Root));
	});
}

void FEFBRestStorageBackend::UpdateMetadata(const FString& ObjectPath, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone)
{
	FEFBTransferOptions Opts;
	Opts.ContentType = Metadata.ContentType;
	Opts.CacheControl = Metadata.CacheControl;
	Opts.ContentDisposition = Metadata.ContentDisposition;
	Opts.ContentEncoding = Metadata.ContentEncoding;
	Opts.ContentLanguage = Metadata.ContentLanguage;
	Opts.CustomMetadata = Metadata.CustomMetadata;

	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsWrite = true;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = EFBRestEndpoints::FirebaseStorageObjectUrl(Bucket, ObjectPath);
	Req.Http.Body = EFBCodecs::SerializeJsonObject(EFBRestStoragePrivate::TransferOptionsToMetadataJson(ObjectPath, Opts));
	AttachGmpHeader(Req);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBStorageMetadata());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to parse updated Storage metadata JSON.")), FEFBStorageMetadata());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), EFBRestStoragePrivate::ParseV0Metadata(Root));
	});
}

void FEFBRestStorageBackend::List(const FString& Prefix, int32 MaxResults, const FString& PageToken, bool bIncludeMetadata, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnDone, bool bRecursive)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::FirebaseStorageListUrl(Bucket);
	if (!bRecursive) Req.Http.QueryParameters.Add(TEXT("delimiter"), TEXT("/"));
	if (!Prefix.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("prefix"), Prefix);
	if (MaxResults > 0) Req.Http.QueryParameters.Add(TEXT("maxResults"), LexToString(FMath::Clamp(MaxResults, 1, 1000)));
	if (!PageToken.IsEmpty()) Req.Http.QueryParameters.Add(TEXT("pageToken"), PageToken);
	AttachGmpHeader(Req);

	TWeakPtr<FEFBRestStorageBackend> WeakSelf = AsWeak();
	RestClient->Send(Req, [WeakSelf, bIncludeMetadata, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBStorageListResult());
			return;
		}
		FEFBStorageListResult Out;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Storage, EFBResultCodes::Internal, TEXT("Failed to parse Storage list JSON.")), FEFBStorageListResult());
			return;
		}
		Root->TryGetStringField(TEXT("nextPageToken"), Out.NextPageToken);
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (Root->TryGetArrayField(TEXT("items"), Items) && Items)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Items)
			{
				if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
				FEFBStorageItem Item;
				Val->AsObject()->TryGetStringField(TEXT("name"), Item.FullPath);
				Val->AsObject()->TryGetStringField(TEXT("bucket"), Item.Bucket);
				Item.Name = FPaths::GetCleanFilename(Item.FullPath);
				Out.Items.Add(MoveTemp(Item));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Prefixes = nullptr;
		if (Root->TryGetArrayField(TEXT("prefixes"), Prefixes) && Prefixes)
		{
			for (const TSharedPtr<FJsonValue>& Val : *Prefixes)
			{
				FString P;
				if (Val.IsValid() && Val->TryGetString(P)) Out.Prefixes.Add(P);
			}
		}

		TSharedPtr<FEFBRestStorageBackend> Self = WeakSelf.Pin();
		if (!bIncludeMetadata || Out.Items.Num() == 0 || !Self.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage), Out);
			return;
		}

		// Optional metadata fetch per item (explicit opt-in via bIncludeMetadata, §8.5; fail-as-a-whole on error §11.11)
		struct FMetaGather
		{
			FEFBStorageListResult Result;
			FEFBError FirstError;
			bool bFailed = false;
			int32 Remaining = 0;
			TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnDone;
		};
		TSharedRef<FMetaGather> Gather = MakeShared<FMetaGather>();
		Gather->Result = MoveTemp(Out);
		Gather->Remaining = Gather->Result.Items.Num();
		Gather->OnDone = MoveTemp(OnDone);

		for (int32 i = 0; i < Gather->Result.Items.Num(); ++i)
		{
			Self->GetMetadata(Gather->Result.Items[i].FullPath, [Gather, i](const FEFBError& Err, const FEFBStorageMetadata& Meta)
			{
				if (Err.IsOk())
				{
					Gather->Result.Items[i].SizeBytes = Meta.SizeBytes;
					Gather->Result.Items[i].UpdatedAt = Meta.UpdatedAt;
					Gather->Result.Items[i].bHasMetadata = true;
				}
				else if (!Gather->bFailed)
				{
					Gather->bFailed = true;
					Gather->FirstError = Err;
				}
				if (--Gather->Remaining == 0 && Gather->OnDone)
				{
					if (Gather->bFailed)
					{
						Gather->OnDone(Gather->FirstError, FEFBStorageListResult());
					}
					else
					{
						Gather->OnDone(FEFBError::Ok(EEFBService::Storage), Gather->Result);
					}
				}
			});
		}
	});
}

void FEFBRestStorageBackend::DeleteObject(const FString& ObjectPath, TFunction<void(const FEFBError&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Storage;
	Req.bIsWrite = true;
	Req.bExpectJson = false;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::FirebaseStorageObjectUrl(Bucket, ObjectPath);
	AttachGmpHeader(Req);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		// NotFound on a repeated delete (> 1 attempt) counts as Applied (§11.3)
		if (!Resp.IsOk() && Resp.Attempts > 1 && Resp.Error.HasCode(EFBResultCodes::NotFound))
		{
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Storage));
			return;
		}
		if (OnDone) OnDone(Resp.Error);
	});
}
