// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBListenerHandle.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBTypes.h"
#include "EFBStorageSubsystem.generated.h"

/**
 * Client Firebase Cloud Storage subsystem (§8.5).
 * Supports bytes/file uploads & downloads with progress & cancel handles, metadata, list/listAll,
 * download URLs, and per-object serialized write queues replacing older queued saves.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBStorageSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnProgress = TFunction<void(const FEFBTransferProgress&)>;
	using FOnMetadata = TFunction<void(const FEFBError&, const FEFBStorageMetadata&)>;
	using FOnBytes = TFunction<void(const FEFBError&, const TArray<uint8>&)>;
	using FOnSimple = TFunction<void(const FEFBError&)>;
	using FOnUrl = TFunction<void(const FEFBError&, const FString& DownloadUrl)>;
	using FOnList = TFunction<void(const FEFBError&, const FEFBStorageListResult&)>;

	static UEFBStorageSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Firebase|Storage")
	FEFBBackendCapabilities GetCapabilities() const;

	FEFBTransferHandle PutBytes(const FString& ObjectPath, const TArray<uint8>& Bytes, FOnMetadata OnDone, const FEFBTransferOptions& Options = FEFBTransferOptions(), FOnProgress OnProgress = nullptr);
	FEFBTransferHandle PutFile(const FString& ObjectPath, const FString& LocalFilePath, FOnMetadata OnDone, const FEFBTransferOptions& Options = FEFBTransferOptions(), FOnProgress OnProgress = nullptr);
	FEFBTransferHandle GetBytes(const FString& ObjectPath, FOnBytes OnDone, const FEFBTransferOptions& Options = FEFBTransferOptions(), FOnProgress OnProgress = nullptr);
	FEFBTransferHandle GetFile(const FString& ObjectPath, const FString& LocalFilePath, FOnSimple OnDone, const FEFBTransferOptions& Options = FEFBTransferOptions(), FOnProgress OnProgress = nullptr);

	void GetDownloadUrl(const FString& ObjectPath, FOnUrl OnDone);
	void GetMetadata(const FString& ObjectPath, FOnMetadata OnDone);
	void UpdateMetadata(const FString& ObjectPath, const FEFBStorageMetadata& Metadata, FOnMetadata OnDone);
	void List(const FString& Prefix, int32 MaxResults, const FString& PageToken, FOnList OnDone, bool bIncludeMetadata = false, bool bRecursive = false);
	/** Pages through all results; fails as a whole if any page fails (§8.5, §11.11). */
	void ListAll(const FString& Prefix, FOnList OnDone, bool bIncludeMetadata = false, bool bRecursive = false);
	void DeleteObject(const FString& ObjectPath, FOnSimple OnDone);

	void SetBackend(TSharedPtr<IEFBStorageBackend> InBackend);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }

private:
	struct FPendingNativeUpload
	{
		FString ObjectPath;
		TFunction<FEFBTransferHandle(TFunction<void(const FEFBError&, const FEFBStorageMetadata&)>)> StartFn;
		FOnMetadata OnDone;
		TSharedRef<FEFBTransferHandle::FControl> OuterControl;
		FEFBTransferHandle InnerHandle;
		bool bCancelled = false;
	};

	TSharedPtr<IEFBStorageBackend> GetOrCreateBackend();
	FEFBTransferHandle EnqueueNativeUpload(const FString& ObjectPath, FOnMetadata OnDone, TFunction<FEFBTransferHandle(FOnMetadata)> StartFn);
	void StartNativeUploadNow(const TSharedRef<FPendingNativeUpload>& Upload);
	void FinishNativeUploadAndAdvance(const TSharedRef<FPendingNativeUpload>& Upload, const FEFBError& Err, const FEFBStorageMetadata& Meta);
	void CancelPendingNativeUploads();
	void HandleBeforeSignOut(bool);

	TSharedPtr<IEFBStorageBackend> Backend;
	TMap<FString, TSharedRef<FPendingNativeUpload>> NativeInFlightUploads;
	TMap<FString, TSharedRef<FPendingNativeUpload>> NativeQueuedReplacements;
	FDelegateHandle SignOutHandle;
};
