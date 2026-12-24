// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

/**
 * Firebase Storage v0 REST implementation of IEFBStorageBackend (§7.3, §8.5, §11.3).
 *
 * - Small uploads (<= 256 KiB): X-Goog-Upload-Protocol: multipart
 * - Larger uploads: resumable protocol starting at 256 KiB chunks, doubling up to 32 MiB (308 Resume Incomplete)
 * - Per-object write serialization replacing older queued writes to the same object name (§8.5)
 * - Foundation 1.4 progress callbacks and MaxResponseBytes enforcement
 * - Safe file I/O gated by EFJson::IsFileAccessAllowed and temp+rename on GetFile
 */
class FEFBRestStorageBackend final : public IEFBStorageBackend, public TSharedFromThis<FEFBRestStorageBackend>
{
public:
	FEFBRestStorageBackend(
		FString InBucket,
		FString InAppId,
		TSharedRef<FEFBRestClient> InRestClient,
		int64 InDefaultDownloadMaxBytes = 16 * 1024 * 1024,
		int64 InMaxRestTransferBytes = 64 * 1024 * 1024);
	~FEFBRestStorageBackend();

	virtual FEFBBackendCapabilities GetCapabilities() const override;
	virtual FEFBTransferHandle PutBytes(const FString& ObjectPath, const TArray<uint8>& Bytes, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override;
	virtual FEFBTransferHandle PutFile(const FString& ObjectPath, const FString& LocalFilePath, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override;
	virtual FEFBTransferHandle GetBytes(const FString& ObjectPath, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnDone) override;
	virtual FEFBTransferHandle GetFile(const FString& ObjectPath, const FString& LocalFilePath, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void GetDownloadUrl(const FString& ObjectPath, TFunction<void(const FEFBError&, const FString&)> OnDone) override;
	virtual void GetMetadata(const FString& ObjectPath, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override;
	virtual void UpdateMetadata(const FString& ObjectPath, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) override;
	virtual void List(const FString& Prefix, int32 MaxResults, const FString& PageToken, bool bIncludeMetadata, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnDone, bool bRecursive = false) override;
	virtual void DeleteObject(const FString& ObjectPath, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void CancelAllTransfers() override;

private:
	struct FPendingUpload
	{
		FString ObjectPath;
		TSharedRef<TArray<uint8>> Bytes;
		FEFBTransferOptions Options;
		TFunction<void(const FEFBTransferProgress&)> OnProgress;
		TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone;
		TSharedRef<FEFBTransferHandle::FControl> Control;
		FEFBRestRequestHandle ActiveHttpHandle;
		int32 ResumableRecoveriesLeft = 3;
		bool bCancelled = false;
	};

	void StartOrQueueUpload(const TSharedRef<FPendingUpload>& Upload);
	void BeginUploadNow(const TSharedRef<FPendingUpload>& Upload);
	void SendNextResumableChunk(const TSharedRef<FPendingUpload>& Upload, const FString& SessionUrl, int32 Offset, int32 ChunkSize);
	void QueryResumableSessionOffset(const TSharedRef<FPendingUpload>& Upload, const FString& SessionUrl, int32 ChunkSize, const FEFBError& OriginalError);
	void FinishUploadAndAdvanceQueue(const TSharedRef<FPendingUpload>& Upload, const FEFBError& Error, const FEFBStorageMetadata& Metadata);
	void AttachGmpHeader(FEFBRestRequest& Req) const;
	float ComputeTransferTimeout(int64 SizeBytes, float ExplicitTimeout) const;

	FString Bucket;
	FString AppId;
	TSharedRef<FEFBRestClient> RestClient;
	int64 DefaultDownloadMaxBytes = 16 * 1024 * 1024;
	int64 MaxRestTransferBytes = 64 * 1024 * 1024;

	/** Active upload per object name + at most one queued replacement upload (§8.5). */
	TMap<FString, TSharedRef<FPendingUpload>> InFlightUploadsByObject;
	TMap<FString, TSharedRef<FPendingUpload>> QueuedReplacementUploadByObject;
	TArray<TSharedPtr<FEFBTransferHandle::FControl>> ActiveTransferControls;
};
