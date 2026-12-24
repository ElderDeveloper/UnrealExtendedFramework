// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Crypto/EFBAdminAuthCrypto.h"
#include "EFBAdminAsyncActionBase.h"
#include "EFBDocument.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "Services/EFBAdminTypes.h"
#include "EFBAdminAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminUserPin, const FEFBAdminUserRecord&, User);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminListUsersPin, const FEFBAdminListUsersResult&, UsersResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminVerifiedIdPin, const FEFBVerifiedIdToken&, VerifiedToken);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminStringPin, const FString&, Value);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminDocumentPin, const FEFBDocument&, Document);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminQueryPin, const FEFBQueryResult&, QueryResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminDatabasePin, const FEFBDatabaseSnapshot&, Snapshot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminStorageMetaPin, const FEFBStorageMetadata&, Metadata);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminBytesPin, const TArray<uint8>&, Bytes);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminTemplatePin, const FEFBRemoteConfigTemplate&, Template);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminVerifiedAppCheckPin, const FEFBVerifiedAppCheckToken&, VerifiedToken);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminMintedAppCheckPin, const FEFBMintedAppCheckToken&, MintedToken);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminBatchResultPin, const FEFBBatchResult&, BatchResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminDocumentsPin, const TArray<FEFBDocument>&, Documents);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFBAdminListDocumentsPin, const TArray<FEFBDocument>&, Documents, const FString&, NextPageToken);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminAggregationPin, const FEFBAggregationResult&, AggregationResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminStorageListPin, const FEFBStorageListResult&, ListResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAdminTopicListPin, const FEFBTopicSubscriptionList&, SubscriptionList);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFBAdminRemoteConfigVersionsPin, const TArray<FEFBRemoteConfigVersion>&, Versions, const FString&, NextPageToken);

// ─── Admin Auth ────────────────────────────────────────────────────────────────

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminGetUserByUidAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminUserPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Get User By UID"))
	static UEFBAdminGetUserByUidAction* GetUserByUid(UObject* WorldContextObject, const FString& Uid, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Uid;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminGetUserByEmailAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminUserPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Get User By Email"))
	static UEFBAdminGetUserByEmailAction* GetUserByEmail(UObject* WorldContextObject, const FString& Email, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Email;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminCreateUserAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminUserPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Create User"))
	static UEFBAdminCreateUserAction* CreateUser(UObject* WorldContextObject, const FEFBAdminCreateUserRequest& Request, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FEFBAdminCreateUserRequest Request;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminUpdateUserAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminUserPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Update User"))
	static UEFBAdminUpdateUserAction* UpdateUser(UObject* WorldContextObject, const FEFBAdminUpdateUserRequest& Request, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FEFBAdminUpdateUserRequest Request;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminSetCustomClaimsAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Set Custom User Claims"))
	static UEFBAdminSetCustomClaimsAction* SetCustomUserClaims(UObject* WorldContextObject, const FString& Uid, const FString& CustomClaimsJson, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Uid, CustomClaimsJson;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminRevokeRefreshTokensAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Revoke Refresh Tokens"))
	static UEFBAdminRevokeRefreshTokensAction* RevokeRefreshTokens(UObject* WorldContextObject, const FString& Uid, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Uid;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDeleteUserAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Delete User"))
	static UEFBAdminDeleteUserAction* DeleteUser(UObject* WorldContextObject, const FString& Uid, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Uid;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminListUsersAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminListUsersPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin List Users"))
	static UEFBAdminListUsersAction* ListUsers(UObject* WorldContextObject, int32 MaxResults = 100, const FString& PageToken = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	int32 MaxResults = 100;
	FString PageToken;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminVerifyIdTokenAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminVerifiedIdPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Verify ID Token"))
	static UEFBAdminVerifyIdTokenAction* VerifyIdToken(UObject* WorldContextObject, const FString& IdToken, bool bCheckRevoked = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString IdToken;
	bool bCheckRevoked = false;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminCreateCustomTokenAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Create Custom Token"))
	static UEFBAdminCreateCustomTokenAction* CreateCustomToken(UObject* WorldContextObject, const FString& Uid, const FString& DeveloperClaimsJson = TEXT(""), int32 ExpiresInSeconds = 3600, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Uid, DeveloperClaimsJson;
	int32 ExpiresInSeconds = 3600;
};

// ─── Admin Firestore ───────────────────────────────────────────────────────────

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreGetDocumentAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminDocumentPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Get Document"))
	static UEFBAdminFirestoreGetDocumentAction* GetDocument(UObject* WorldContextObject, const FString& DocumentPath, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreSetDocumentAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Set Document"))
	static UEFBAdminFirestoreSetDocumentAction* SetDocument(UObject* WorldContextObject, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, FEFBWriteOptions Options = FEFBWriteOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
	TMap<FString, FEFBValue> Fields;
	FEFBWriteOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreDeleteDocumentAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Delete Document"))
	static UEFBAdminFirestoreDeleteDocumentAction* DeleteDocument(UObject* WorldContextObject, const FString& DocumentPath, FEFBWriteOptions Options = FEFBWriteOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
	FEFBWriteOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreRunQueryAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminQueryPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Run Query"))
	static UEFBAdminFirestoreRunQueryAction* RunQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& Query, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBFirestoreQuery Query;
	FString DatabaseId;
};

// ─── Admin Database ────────────────────────────────────────────────────────────

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDatabaseGetValueAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminDatabasePin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Database Get Value"))
	static UEFBAdminDatabaseGetValueAction* GetValue(UObject* WorldContextObject, const FString& Path, bool bShallow = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	bool bShallow = false;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDatabaseSetValueAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Database Set Value"))
	static UEFBAdminDatabaseSetValueAction* SetValue(UObject* WorldContextObject, const FString& Path, const FEFBValue& Value, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBValue Value;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDatabaseDeleteValueAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Database Delete Value"))
	static UEFBAdminDatabaseDeleteValueAction* DeleteValue(UObject* WorldContextObject, const FString& Path, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
};

// ─── Admin Storage, Messaging, Remote Config, App Check, Analytics ─────────────

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageUploadBytesAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStorageMetaPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Upload Bytes"))
	static UEFBAdminStorageUploadBytesAction* UploadBytes(UObject* WorldContextObject, const FString& ObjectName, const TArray<uint8>& Bytes, FEFBStorageMetadata Metadata = FEFBStorageMetadata(), const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, BucketOverride;
	TArray<uint8> Bytes;
	FEFBStorageMetadata Metadata;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageDownloadBytesAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminBytesPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Download Bytes"))
	static UEFBAdminStorageDownloadBytesAction* DownloadBytes(UObject* WorldContextObject, const FString& ObjectName, const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, BucketOverride;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageDeleteObjectAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Delete Object"))
	static UEFBAdminStorageDeleteObjectAction* DeleteObject(UObject* WorldContextObject, const FString& ObjectName, const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, BucketOverride;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageGenerateSignedUrlAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Generate V4 Signed URL"))
	static UEFBAdminStorageGenerateSignedUrlAction* GenerateSignedUrl(UObject* WorldContextObject, const FString& ObjectName, const FString& HttpMethod = TEXT("GET"), int32 ExpirationSeconds = 900, const FString& ContentType = TEXT(""), const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, HttpMethod, ContentType, BucketOverride;
	int32 ExpirationSeconds = 900;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminMessagingSendAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Messaging Send"))
	static UEFBAdminMessagingSendAction* SendMessage(UObject* WorldContextObject, const FEFBAdminMessage& Message, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	FEFBAdminMessage Message;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminMessagingSubscribeTopicAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Messaging Subscribe To Topic"))
	static UEFBAdminMessagingSubscribeTopicAction* SubscribeToTopic(UObject* WorldContextObject, const FString& Registration, const FString& Topic, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	FString Registration, Topic;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminMessagingUnsubscribeTopicAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Messaging Unsubscribe From Topic"))
	static UEFBAdminMessagingUnsubscribeTopicAction* UnsubscribeFromTopic(UObject* WorldContextObject, const FString& Registration, const FString& Topic, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	FString Registration, Topic;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminRemoteConfigGetTemplateAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminTemplatePin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Remote Config Get Template"))
	static UEFBAdminRemoteConfigGetTemplateAction* GetTemplate(UObject* WorldContextObject, bool bServerTemplate = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	bool bServerTemplate = false;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminAppCheckVerifyTokenAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminVerifiedAppCheckPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|App Check", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin App Check Verify Token"))
	static UEFBAdminAppCheckVerifyTokenAction* VerifyToken(UObject* WorldContextObject, const FString& AppCheckToken, bool bConsume = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::AppCheck; }
private:
	FString AppCheckToken;
	bool bConsume = false;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminAppCheckCreateTokenAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminMintedAppCheckPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|App Check", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin App Check Create Token"))
	static UEFBAdminAppCheckCreateTokenAction* CreateToken(UObject* WorldContextObject, const FString& AppId, int32 TtlSeconds = 3600, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::AppCheck; }
private:
	FString AppId;
	int32 TtlSeconds = 3600;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminAnalyticsSendEventsAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Analytics", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Analytics Send Server Events"))
	static UEFBAdminAnalyticsSendEventsAction* SendServerEvents(UObject* WorldContextObject, const FString& ClientId, const FString& UserId, const TArray<FEFBAdminAnalyticsEvent>& Events, bool bDebugValidate = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Analytics; }
private:
	FString ClientId, UserId;
	TArray<FEFBAdminAnalyticsEvent> Events;
	bool bDebugValidate = false;
};

// ─── Additional Admin Auth, Firestore, Database, Storage, Messaging & Remote Config Actions ───

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminGetUserByPhoneAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminUserPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Get User By Phone Number"))
	static UEFBAdminGetUserByPhoneAction* GetUserByPhoneNumber(UObject* WorldContextObject, const FString& PhoneNumber, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString PhoneNumber;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminBatchDeleteUsersAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminBatchResultPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Batch Delete Users"))
	static UEFBAdminBatchDeleteUsersAction* BatchDeleteUsers(UObject* WorldContextObject, const TArray<FString>& Uids, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	TArray<FString> Uids;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminGeneratePasswordResetLinkAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Generate Password Reset Link"))
	static UEFBAdminGeneratePasswordResetLinkAction* GeneratePasswordResetLink(UObject* WorldContextObject, const FString& Email, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Email;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminGenerateEmailVerificationLinkAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Generate Email Verification Link"))
	static UEFBAdminGenerateEmailVerificationLinkAction* GenerateEmailVerificationLink(UObject* WorldContextObject, const FString& Email, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Email;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreUpdateDocumentAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", AutoCreateRefTerm = "Transforms", DisplayName = "Admin Firestore Update Document"))
	static UEFBAdminFirestoreUpdateDocumentAction* UpdateDocument(UObject* WorldContextObject, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, FEFBWriteOptions Options = FEFBWriteOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
	TMap<FString, FEFBValue> Fields;
	TArray<FEFBFieldTransform> Transforms;
	FEFBWriteOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreCommitBatchAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Commit Batch"))
	static UEFBAdminFirestoreCommitBatchAction* CommitBatch(UObject* WorldContextObject, const FEFBWriteBatch& Batch, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBWriteBatch Batch;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreBatchWriteAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminBatchResultPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Batch Write"))
	static UEFBAdminFirestoreBatchWriteAction* BatchWrite(UObject* WorldContextObject, const FEFBWriteBatch& Batch, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBWriteBatch Batch;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreBatchGetAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminDocumentsPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Batch Get"))
	static UEFBAdminFirestoreBatchGetAction* BatchGet(UObject* WorldContextObject, const TArray<FString>& DocumentPaths, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	TArray<FString> DocumentPaths;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreRunAggregationAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminAggregationPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore Run Aggregation Query"))
	static UEFBAdminFirestoreRunAggregationAction* RunAggregationQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBFirestoreQuery Query;
	TArray<FEFBAggregationSpec> Aggregations;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminFirestoreListDocumentsAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminListDocumentsPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Firestore List Documents"))
	static UEFBAdminFirestoreListDocumentsAction* ListDocuments(UObject* WorldContextObject, const FString& CollectionPath, int32 PageSize = 100, const FString& PageToken = TEXT(""), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString CollectionPath, PageToken, DatabaseId;
	int32 PageSize = 100;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDatabaseQueryAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminDatabasePin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Database Query"))
	static UEFBAdminDatabaseQueryAction* Query(UObject* WorldContextObject, const FString& Path, const FEFBDatabaseQuery& QuerySpec, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBDatabaseQuery QuerySpec;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDatabaseUpdateChildrenAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Database Update Children"))
	static UEFBAdminDatabaseUpdateChildrenAction* UpdateChildren(UObject* WorldContextObject, const FString& Path, const TMap<FString, FEFBValue>& Updates, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	TMap<FString, FEFBValue> Updates;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminDatabasePushValueAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Database Push Value"))
	static UEFBAdminDatabasePushValueAction* PushValue(UObject* WorldContextObject, const FString& Path, const FEFBValue& Value, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBValue Value;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageGetMetadataAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStorageMetaPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Get Metadata"))
	static UEFBAdminStorageGetMetadataAction* GetMetadata(UObject* WorldContextObject, const FString& ObjectName, const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, BucketOverride;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageUpdateMetadataAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStorageMetaPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Update Metadata"))
	static UEFBAdminStorageUpdateMetadataAction* UpdateMetadata(UObject* WorldContextObject, const FString& ObjectName, const FEFBStorageMetadata& Metadata, const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, BucketOverride;
	FEFBStorageMetadata Metadata;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageListObjectsAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStorageListPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage List Objects"))
	static UEFBAdminStorageListObjectsAction* ListObjects(UObject* WorldContextObject, const FString& Prefix = TEXT(""), int32 MaxResults = 100, const FString& PageToken = TEXT(""), const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString Prefix, PageToken, BucketOverride;
	int32 MaxResults = 100;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminStorageGetDownloadUrlAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminStringPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Storage Get Download URL"))
	static UEFBAdminStorageGetDownloadUrlAction* GetDownloadUrl(UObject* WorldContextObject, const FString& ObjectName, const FString& BucketOverride = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectName, BucketOverride;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminMessagingSendEachAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminBatchResultPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Messaging Send Each"))
	static UEFBAdminMessagingSendEachAction* SendEach(UObject* WorldContextObject, const TArray<FEFBAdminMessage>& Messages, float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	TArray<FEFBAdminMessage> Messages;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminMessagingListTopicSubscriptionsAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminTopicListPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Messaging List Topic Subscriptions"))
	static UEFBAdminMessagingListTopicSubscriptionsAction* ListTopicSubscriptions(UObject* WorldContextObject, const FString& Registration, int32 PageSize = 100, const FString& PageToken = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	FString Registration, PageToken;
	int32 PageSize = 100;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminRemoteConfigValidateTemplateAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminTemplatePin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Remote Config Validate Template"))
	static UEFBAdminRemoteConfigValidateTemplateAction* ValidateTemplate(UObject* WorldContextObject, const FEFBRemoteConfigTemplate& Template, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	FEFBRemoteConfigTemplate Template;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminRemoteConfigPublishTemplateAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminTemplatePin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Remote Config Publish Template"))
	static UEFBAdminRemoteConfigPublishTemplateAction* PublishTemplate(UObject* WorldContextObject, const FEFBRemoteConfigTemplate& Template, bool bForce = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	FEFBRemoteConfigTemplate Template;
	bool bForce = false;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminRemoteConfigListVersionsAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminRemoteConfigVersionsPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Remote Config List Versions"))
	static UEFBAdminRemoteConfigListVersionsAction* ListVersions(UObject* WorldContextObject, int32 PageSize = 50, const FString& PageToken = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	int32 PageSize = 50;
	FString PageToken;
};

UCLASS()
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminRemoteConfigRollbackAction : public UEFBAdminAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAdminTemplatePin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Admin|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Admin Remote Config Rollback"))
	static UEFBAdminRemoteConfigRollbackAction* Rollback(UObject* WorldContextObject, const FString& VersionNumber, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	FString VersionNumber;
};
