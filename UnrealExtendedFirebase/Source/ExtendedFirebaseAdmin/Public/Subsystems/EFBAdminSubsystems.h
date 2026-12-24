// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBAdminClient.h"
#include "EFBErrors.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFBAdminSubsystems.generated.h"

/** Base class for Admin UGameInstanceSubsystems enforcing §9.1 host gating. */
UCLASS(Abstract)
class EXTENDEDFIREBASEADMIN_API UEFBAdminSubsystemBase : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

protected:
	TSharedPtr<FEFBAdminClient> GetAdminClient() const;
	FEFBError MakeNotReadyError(EEFBService Service) const;
};

/**
 * Owns the GameInstance's FEFBAdminClient on dedicated servers, editor (when enabled), and commandlets (§9.1, §9.6).
 */
UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminAppSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** True when an FEFBAdminClient was initialized with valid credentials or emulator mode. */
	UFUNCTION(BlueprintPure, Category = "Firebase|Admin")
	bool IsAdminReady() const { return AdminClient.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "Firebase|Admin")
	FString GetProjectId() const { return AdminClient.IsValid() ? AdminClient->GetProjectId() : FString(); }

	const FEFBError& GetInitError() const { return InitError; }
	TSharedPtr<FEFBAdminClient> GetClient() const { return AdminClient; }

	/** Injects a custom FEFBAdminClient (useful in server startup code and automation tests). */
	void SetClientForTesting(TSharedPtr<FEFBAdminClient> InClient);

private:
	TSharedPtr<FEFBAdminClient> AdminClient;
	FEFBError InitError;
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminAuthSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void GetUserByUid(const FString& Uid, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void GetUserByEmail(const FString& Email, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void GetUserByPhoneNumber(const FString& PhoneNumber, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void CreateUser(const FEFBAdminCreateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void UpdateUser(const FEFBAdminUpdateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void SetCustomUserClaims(const FString& Uid, const FString& CustomClaimsJson, TFunction<void(const FEFBError&)> OnComplete);
	void RevokeRefreshTokens(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete);
	void DeleteUser(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete);
	void BatchDeleteUsers(const TArray<FString>& Uids, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete);
	void ListUsers(int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBAdminListUsersResult&)> OnComplete);
	void GeneratePasswordResetLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete);
	void GenerateEmailVerificationLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete);
	void VerifyIdToken(const FString& IdToken, bool bCheckRevoked, TFunction<void(const FEFBError&, const FEFBVerifiedIdToken&)> OnComplete);
	void CreateCustomToken(const FString& Uid, const FString& DeveloperClaimsJson, TFunction<void(const FEFBError&, const FString&)> OnComplete, int32 ExpiresInSeconds = 3600);
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminFirestoreSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void GetDocument(const FString& DocumentPath, TFunction<void(const FEFBError&, const FEFBDocument&)> OnComplete, const FString& DatabaseId = FString());
	void SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());
	void UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());
	void DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());
	void Commit(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString(), const FString& TransactionId = FString());
	void BatchWrite(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete, const FString& DatabaseId = FString());
	void BatchGet(const TArray<FString>& DocumentPaths, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&)> OnComplete, const FString& DatabaseId = FString(), const FString& TransactionId = FString());
	void RunQuery(const FEFBFirestoreQuery& Query, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnComplete, const FString& DatabaseId = FString());
	void RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnComplete, const FString& DatabaseId = FString());
	void ListDocuments(const FString& CollectionPath, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&, const FString& NextPageToken)> OnComplete, const FString& DatabaseId = FString());
	void BeginTransaction(bool bReadOnly, TFunction<void(const FEFBError&, const FString& TransactionId)> OnComplete, const FString& DatabaseId = FString());
	void RollbackTransaction(const FString& TransactionId, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());
	void RunTransaction(
		const TArray<FString>& ReadPaths,
		TFunction<bool(const TArray<FEFBDocument>& ReadDocs, FEFBWriteBatch& OutWrites, FEFBError& OutAbortError)> Mutator,
		TFunction<void(const FEFBError&)> OnComplete,
		const FString& DatabaseId = FString(),
		int32 MaxAttempts = 5);
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminDatabaseSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void SetAuthVariableOverride(const FString& OverrideJson);
	void GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete, bool bShallow = false, bool bRequestETag = false);
	void Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete);
	void SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag = FString());
	void UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnComplete);
	void PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString&)> OnComplete);
	void DeleteValue(const FString& Path, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag = FString());
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminStorageSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void UploadBytes(const FString& ObjectName, const TArray<uint8>& Bytes, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride = FString());
	void DownloadBytes(const FString& ObjectName, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnComplete, const FString& BucketOverride = FString());
	void GetMetadata(const FString& ObjectName, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride = FString());
	void UpdateMetadata(const FString& ObjectName, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride = FString());
	void ListObjects(const FString& Prefix, int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnComplete, const FString& BucketOverride = FString());
	void DeleteObject(const FString& ObjectName, TFunction<void(const FEFBError&)> OnComplete, const FString& BucketOverride = FString());
	void GetDownloadUrl(const FString& ObjectName, TFunction<void(const FEFBError&, const FString& DownloadUrl)> OnComplete, const FString& BucketOverride = FString());
	void GenerateSignedUrl(const FString& ObjectName, const FEFBSignedUrlOptions& Options, TFunction<void(const FEFBError&, const FString&)> OnComplete, const FString& BucketOverride = FString());
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminMessagingSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void Send(const FEFBAdminMessage& Message, TFunction<void(const FEFBError&, const FString&)> OnComplete);
	void SendEach(const TArray<FEFBAdminMessage>& Messages, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete);
	void SubscribeToTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete);
	void UnsubscribeFromTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete);
	void ListTopicSubscriptions(const FString& Registration, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBTopicSubscriptionList&)> OnComplete);
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminRemoteConfigSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void GetTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void ValidateTemplate(const FEFBRemoteConfigTemplate& Template, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void PublishTemplate(const FEFBRemoteConfigTemplate& Template, bool bForce, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void ListVersions(int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBRemoteConfigVersion>&, const FString&)> OnComplete);
	void Rollback(const FString& VersionNumber, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void GetServerTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminAppCheckSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void VerifyToken(const FString& AppCheckToken, bool bConsume, TFunction<void(const FEFBError&, const FEFBVerifiedAppCheckToken&)> OnComplete);
	void CreateToken(const FString& AppId, int32 TtlSeconds, TFunction<void(const FEFBError&, const FEFBMintedAppCheckToken&)> OnComplete);
};

UCLASS()
class EXTENDEDFIREBASEADMIN_API UEFBAdminAnalyticsSubsystem : public UEFBAdminSubsystemBase
{
	GENERATED_BODY()

public:
	void SendEvents(const FString& ClientId, const FString& UserId, const TArray<FEFBAdminAnalyticsEvent>& Events, TFunction<void(const FEFBError&)> OnComplete, bool bDebugValidate = false);
};
