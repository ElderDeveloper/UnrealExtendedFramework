// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBListenerHandle.h"
#include "EFBAsyncActionBase.h"
#include "EFBDocument.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "EFBAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBUserSuccessPin, const FEFBUser&, User);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBStringSuccessPin, const FString&, Value);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBBoolSuccessPin, bool, bChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBDocumentSuccessPin, const FEFBDocument&, Document);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBQuerySuccessPin, const FEFBQueryResult&, QueryResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBAggregationSuccessPin, const FEFBAggregationResult&, AggregationResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBDatabaseSnapSuccessPin, const FEFBDatabaseSnapshot&, Snapshot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBTransferProgressPin, const FEFBTransferProgress&, Progress);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBStorageMetaSuccessPin, const FEFBStorageMetadata&, Metadata);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBStorageBytesSuccessPin, const TArray<uint8>&, Bytes);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBStorageListSuccessPin, const FEFBStorageListResult&, ListResult);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBCallResultSuccessPin, const FEFBCallResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBBatchResultPin, const FEFBBatchResult&, BatchResult);

// ═══════════════════════════════════════════════════════════════════════════════
// APP (§11.4, §12)
// ═══════════════════════════════════════════════════════════════════════════════

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBInitializeAppAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|App")
	FEFBAsyncSuccessPin OnReady;

	/** Initializes Firebase with default settings (or explicit OptionsOverride if ProjectId is set) and completes when Ready (§8.1, §12). */
	UFUNCTION(BlueprintCallable, Category = "Firebase|App", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Initialize Firebase App"))
	static UEFBInitializeAppAction* InitializeApp(UObject* WorldContextObject, FEFBAppOptions OptionsOverride = FEFBAppOptions(), float TimeoutSeconds = 30.f);

protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::App; }

private:
	FEFBAppOptions OptionsOverride;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBWaitForFirebaseAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|App")
	FEFBAsyncSuccessPin OnReady;

	UFUNCTION(BlueprintCallable, Category = "Firebase|App", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Wait For Firebase"))
	static UEFBWaitForFirebaseAction* WaitForFirebase(UObject* WorldContextObject, float TimeoutSeconds = 30.f);

protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::App; }
};

// ═══════════════════════════════════════════════════════════════════════════════
// AUTH (§8.2, §12)
// ═══════════════════════════════════════════════════════════════════════════════

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSignInAnonymouslyAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Sign In Anonymously"))
	static UEFBAuthSignInAnonymouslyAction* SignInAnonymously(UObject* WorldContextObject, FEFBSignInOptions Options = FEFBSignInOptions(), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FEFBSignInOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSignInEmailPasswordAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Sign In With Email & Password"))
	static UEFBAuthSignInEmailPasswordAction* SignInWithEmailPassword(UObject* WorldContextObject, const FString& Email, const FString& Password, FEFBSignInOptions Options = FEFBSignInOptions(), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Email, Password;
	FEFBSignInOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthCreateUserEmailPasswordAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Create User With Email & Password"))
	static UEFBAuthCreateUserEmailPasswordAction* CreateUserWithEmailPassword(UObject* WorldContextObject, const FString& Email, const FString& Password, FEFBSignInOptions Options = FEFBSignInOptions(), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Email, Password;
	FEFBSignInOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSignInCustomTokenAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Sign In With Custom Token"))
	static UEFBAuthSignInCustomTokenAction* SignInWithCustomToken(UObject* WorldContextObject, const FString& CustomToken, FEFBSignInOptions Options = FEFBSignInOptions(), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString CustomToken;
	FEFBSignInOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSignInCredentialAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Sign In With Credential"))
	static UEFBAuthSignInCredentialAction* SignInWithCredential(UObject* WorldContextObject, const FEFBCredential& Credential, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FEFBCredential Credential;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthLinkCredentialAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Link With Credential"))
	static UEFBAuthLinkCredentialAction* LinkWithCredential(UObject* WorldContextObject, const FEFBCredential& Credential, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FEFBCredential Credential;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthUnlinkProviderAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Unlink Provider"))
	static UEFBAuthUnlinkProviderAction* UnlinkProvider(UObject* WorldContextObject, const FString& ProviderId, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString ProviderId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthGetIdTokenAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Get ID Token"))
	static UEFBAuthGetIdTokenAction* GetIdToken(UObject* WorldContextObject, bool bForceRefresh = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	bool bForceRefresh = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthReloadUserAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Reload User"))
	static UEFBAuthReloadUserAction* ReloadUser(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthUpdateProfileAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Update Profile"))
	static UEFBAuthUpdateProfileAction* UpdateProfile(UObject* WorldContextObject, const FString& DisplayName, const FString& PhotoUrl = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString DisplayName, PhotoUrl;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthUpdatePasswordAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Update Password"))
	static UEFBAuthUpdatePasswordAction* UpdatePassword(UObject* WorldContextObject, const FString& NewPassword, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString NewPassword;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSendPasswordResetAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Send Password Reset Email"))
	static UEFBAuthSendPasswordResetAction* SendPasswordResetEmail(UObject* WorldContextObject, const FString& Email, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString Email;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSendEmailVerificationAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Send Email Verification"))
	static UEFBAuthSendEmailVerificationAction* SendEmailVerification(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthReauthenticateAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBUserSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Reauthenticate With Credential"))
	static UEFBAuthReauthenticateAction* ReauthenticateWithCredential(UObject* WorldContextObject, const FEFBCredential& Credential, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FEFBCredential Credential;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthSendVerifyAndChangeEmailAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Send Verify And Change Email"))
	static UEFBAuthSendVerifyAndChangeEmailAction* SendVerifyAndChangeEmail(UObject* WorldContextObject, const FString& NewEmail, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	FString NewEmail;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAuthDeleteAccountAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firebase Delete Account"))
	static UEFBAuthDeleteAccountAction* DeleteAccount(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
};

// ═══════════════════════════════════════════════════════════════════════════════
// FIRESTORE (§8.3, §12)
// ═══════════════════════════════════════════════════════════════════════════════

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreGetDocumentAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBDocumentSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Get Document"))
	static UEFBFirestoreGetDocumentAction* GetDocument(UObject* WorldContextObject, const FString& DocumentPath, FEFBGetOptions Options = FEFBGetOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
	FEFBGetOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreSetDocumentAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Set Document"))
	static UEFBFirestoreSetDocumentAction* SetDocument(UObject* WorldContextObject, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, FEFBWriteOptions Options = FEFBWriteOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
	TMap<FString, FEFBValue> Fields;
	FEFBWriteOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreUpdateDocumentAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", AutoCreateRefTerm = "Transforms", DisplayName = "Firestore Update Document"))
	static UEFBFirestoreUpdateDocumentAction* UpdateDocument(UObject* WorldContextObject, const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, FEFBWriteOptions Options = FEFBWriteOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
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
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreAddDocumentAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Add Document"))
	static UEFBFirestoreAddDocumentAction* AddDocument(UObject* WorldContextObject, const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString CollectionPath, DatabaseId;
	TMap<FString, FEFBValue> Fields;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreDeleteDocumentAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Delete Document"))
	static UEFBFirestoreDeleteDocumentAction* DeleteDocument(UObject* WorldContextObject, const FString& DocumentPath, FEFBWriteOptions Options = FEFBWriteOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DocumentPath, DatabaseId;
	FEFBWriteOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreCommitBatchAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Commit Batch"))
	static UEFBFirestoreCommitBatchAction* CommitBatch(UObject* WorldContextObject, const FEFBWriteBatch& Batch, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBWriteBatch Batch;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreRunQueryAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBQuerySuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Run Query"))
	static UEFBFirestoreRunQueryAction* RunQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& Query, FEFBQueryOptions Options = FEFBQueryOptions(), const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBFirestoreQuery Query;
	FEFBQueryOptions Options;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreRunAggregationAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAggregationSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Run Aggregation Query"))
	static UEFBFirestoreRunAggregationAction* RunAggregationQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FEFBFirestoreQuery Query;
	TArray<FEFBAggregationSpec> Aggregations;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreSetNetworkEnabledAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Set Network Enabled"))
	static UEFBFirestoreSetNetworkEnabledAction* SetNetworkEnabled(UObject* WorldContextObject, bool bEnabled, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	bool bEnabled = true;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreWaitForPendingWritesAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Wait For Pending Writes"))
	static UEFBFirestoreWaitForPendingWritesAction* WaitForPendingWrites(UObject* WorldContextObject, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFirestoreClearPersistenceAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Firestore Clear Persistence"))
	static UEFBFirestoreClearPersistenceAction* ClearPersistence(UObject* WorldContextObject, const FString& DatabaseId = TEXT(""), float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }
private:
	FString DatabaseId;
};

// ═══════════════════════════════════════════════════════════════════════════════
// REALTIME DATABASE (§8.4, §12)
// ═══════════════════════════════════════════════════════════════════════════════

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseGetValueAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBDatabaseSnapSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Get Value"))
	static UEFBDatabaseGetValueAction* GetValue(UObject* WorldContextObject, const FString& Path, bool bShallow = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	bool bShallow = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseSetValueAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Set Value"))
	static UEFBDatabaseSetValueAction* SetValue(UObject* WorldContextObject, const FString& Path, const FEFBValue& Value, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBValue Value;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseUpdateChildrenAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Update Children"))
	static UEFBDatabaseUpdateChildrenAction* UpdateChildren(UObject* WorldContextObject, const FString& Path, const TMap<FString, FEFBValue>& Updates, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	TMap<FString, FEFBValue> Updates;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabasePushValueAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Push Value"))
	static UEFBDatabasePushValueAction* PushValue(UObject* WorldContextObject, const FString& Path, const FEFBValue& Value, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBValue Value;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseRemoveValueAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Remove Value"))
	static UEFBDatabaseRemoveValueAction* RemoveValue(UObject* WorldContextObject, const FString& Path, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseQueryAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBDatabaseSnapSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Query"))
	static UEFBDatabaseQueryAction* Query(UObject* WorldContextObject, const FString& Path, const FEFBDatabaseQuery& QuerySpec, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBDatabaseQuery QuerySpec;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseSetPriorityAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database Set Priority"))
	static UEFBDatabaseSetPriorityAction* SetPriority(UObject* WorldContextObject, const FString& Path, const FEFBValue& Priority, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBValue Priority;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseOnDisconnectSetValueAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database OnDisconnect Set Value"))
	static UEFBDatabaseOnDisconnectSetValueAction* OnDisconnectSetValue(UObject* WorldContextObject, const FString& Path, const FEFBValue& Value, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
	FEFBValue Value;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseOnDisconnectRemoveValueAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database OnDisconnect Remove Value"))
	static UEFBDatabaseOnDisconnectRemoveValueAction* OnDisconnectRemoveValue(UObject* WorldContextObject, const FString& Path, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDatabaseOnDisconnectCancelAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Database OnDisconnect Cancel"))
	static UEFBDatabaseOnDisconnectCancelAction* OnDisconnectCancel(UObject* WorldContextObject, const FString& Path, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }
private:
	FString Path;
};

// ═══════════════════════════════════════════════════════════════════════════════
// CLOUD STORAGE (§8.5, §12 — with OnProgress + CancelWork)
// ═══════════════════════════════════════════════════════════════════════════════

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStoragePutBytesAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageMetaSuccessPin OnSuccess;
	UPROPERTY(BlueprintAssignable) FEFBTransferProgressPin OnProgress;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Put Bytes"))
	static UEFBStoragePutBytesAction* PutBytes(UObject* WorldContextObject, const FString& ObjectPath, const TArray<uint8>& Bytes, FEFBTransferOptions Options = FEFBTransferOptions(), float TimeoutSeconds = 0.f);
protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override { TransferHandle.Cancel(); }
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath;
	TArray<uint8> Bytes;
	FEFBTransferOptions Options;
	FEFBTransferHandle TransferHandle;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStoragePutFileAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageMetaSuccessPin OnSuccess;
	UPROPERTY(BlueprintAssignable) FEFBTransferProgressPin OnProgress;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Put File"))
	static UEFBStoragePutFileAction* PutFile(UObject* WorldContextObject, const FString& ObjectPath, const FString& LocalFilePath, FEFBTransferOptions Options = FEFBTransferOptions(), float TimeoutSeconds = 0.f);
protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override { TransferHandle.Cancel(); }
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath, LocalFilePath;
	FEFBTransferOptions Options;
	FEFBTransferHandle TransferHandle;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageGetBytesAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageBytesSuccessPin OnSuccess;
	UPROPERTY(BlueprintAssignable) FEFBTransferProgressPin OnProgress;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Get Bytes"))
	static UEFBStorageGetBytesAction* GetBytes(UObject* WorldContextObject, const FString& ObjectPath, FEFBTransferOptions Options = FEFBTransferOptions(), float TimeoutSeconds = 0.f);
protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override { TransferHandle.Cancel(); }
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath;
	FEFBTransferOptions Options;
	FEFBTransferHandle TransferHandle;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageGetFileAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UPROPERTY(BlueprintAssignable) FEFBTransferProgressPin OnProgress;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Get File"))
	static UEFBStorageGetFileAction* GetFile(UObject* WorldContextObject, const FString& ObjectPath, const FString& LocalFilePath, FEFBTransferOptions Options = FEFBTransferOptions(), float TimeoutSeconds = 0.f);
protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override { TransferHandle.Cancel(); }
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath, LocalFilePath;
	FEFBTransferOptions Options;
	FEFBTransferHandle TransferHandle;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageGetDownloadUrlAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Get Download URL"))
	static UEFBStorageGetDownloadUrlAction* GetDownloadUrl(UObject* WorldContextObject, const FString& ObjectPath, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageGetMetadataAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageMetaSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Get Metadata"))
	static UEFBStorageGetMetadataAction* GetMetadata(UObject* WorldContextObject, const FString& ObjectPath, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageUpdateMetadataAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageMetaSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Update Metadata"))
	static UEFBStorageUpdateMetadataAction* UpdateMetadata(UObject* WorldContextObject, const FString& ObjectPath, const FEFBStorageMetadata& Metadata, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath;
	FEFBStorageMetadata Metadata;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageListAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageListSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage List Objects"))
	static UEFBStorageListAction* ListObjects(UObject* WorldContextObject, const FString& Prefix, int32 MaxResults = 100, const FString& PageToken = TEXT(""), bool bIncludeMetadata = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString Prefix, PageToken;
	int32 MaxResults = 100;
	bool bIncludeMetadata = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageListAllAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStorageListSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage List All Objects"))
	static UEFBStorageListAllAction* ListAllObjects(UObject* WorldContextObject, const FString& Prefix, bool bIncludeMetadata = false, bool bRecursive = false, float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString Prefix;
	bool bIncludeMetadata = false;
	bool bRecursive = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBStorageDeleteObjectAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Storage", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Storage Delete Object"))
	static UEFBStorageDeleteObjectAction* DeleteObject(UObject* WorldContextObject, const FString& ObjectPath, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Storage; }
private:
	FString ObjectPath;
};

// ═══════════════════════════════════════════════════════════════════════════════
// FUNCTIONS, REMOTE CONFIG, APP CHECK, MESSAGING, INSTALLATIONS, ERASURE (§12)
// ═══════════════════════════════════════════════════════════════════════════════

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFunctionsCallAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBCallResultSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Functions", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Call Firebase Function"))
	static UEFBFunctionsCallAction* CallFunction(UObject* WorldContextObject, const FString& FunctionName, const FEFBValue& Payload, FEFBCallOptions Options = FEFBCallOptions(), float TimeoutSeconds = 70.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Functions; }
private:
	FString FunctionName;
	FEFBValue Payload;
	FEFBCallOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBFunctionsCallByUrlAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBCallResultSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Functions", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Call Firebase Function By URL"))
	static UEFBFunctionsCallByUrlAction* CallFunctionByUrl(UObject* WorldContextObject, const FString& Url, const FEFBValue& Payload, FEFBCallOptions Options = FEFBCallOptions(), float TimeoutSeconds = 70.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Functions; }
private:
	FString Url;
	FEFBValue Payload;
	FEFBCallOptions Options;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBRemoteConfigFetchAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Remote Config Fetch"))
	static UEFBRemoteConfigFetchAction* Fetch(UObject* WorldContextObject, float MinimumFetchIntervalOverrideSeconds = -1.f, float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	float MinIntervalOverride = -1.f;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBRemoteConfigActivateAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBBoolSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Remote Config Activate"))
	static UEFBRemoteConfigActivateAction* ActivateRemoteConfig(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBRemoteConfigFetchAndActivateAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBBoolSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Remote Config Fetch And Activate"))
	static UEFBRemoteConfigFetchAndActivateAction* FetchAndActivate(UObject* WorldContextObject, float MinimumFetchIntervalOverrideSeconds = -1.f, float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
private:
	float MinIntervalOverride = -1.f;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAppCheckGetTokenAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|App Check", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "App Check Get Token"))
	static UEFBAppCheckGetTokenAction* GetAppCheckToken(UObject* WorldContextObject, bool bForceRefresh = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::AppCheck; }
private:
	bool bForceRefresh = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAppCheckGetLimitedUseTokenAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|App Check", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "App Check Get Limited-Use Token"))
	static UEFBAppCheckGetLimitedUseTokenAction* GetLimitedUseAppCheckToken(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::AppCheck; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBMessagingRequestPermissionAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Messaging Request Permission"))
	static UEFBMessagingRequestPermissionAction* RequestPermission(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBMessagingRegisterAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Messaging Register"))
	static UEFBMessagingRegisterAction* Register(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBMessagingUnregisterAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Messaging Unregister"))
	static UEFBMessagingUnregisterAction* Unregister(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBMessagingSubscribeTopicAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Messaging Subscribe To Topic"))
	static UEFBMessagingSubscribeTopicAction* SubscribeToTopic(UObject* WorldContextObject, const FString& Topic, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	FString Topic;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBMessagingUnsubscribeTopicAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Messaging Unsubscribe From Topic"))
	static UEFBMessagingUnsubscribeTopicAction* UnsubscribeFromTopic(UObject* WorldContextObject, const FString& Topic, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
private:
	FString Topic;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBInstallationsGetIdAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Installations", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Installations Get ID"))
	static UEFBInstallationsGetIdAction* GetInstallationId(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Installations; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBInstallationsGetTokenAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBStringSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Installations", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Installations Get Auth Token"))
	static UEFBInstallationsGetTokenAction* GetInstallationToken(UObject* WorldContextObject, bool bForceRefresh = false, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Installations; }
private:
	bool bForceRefresh = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBInstallationsDeleteAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBAsyncSuccessPin OnSuccess;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Installations", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Installations Delete"))
	static UEFBInstallationsDeleteAction* DeleteInstallation(UObject* WorldContextObject, float TimeoutSeconds = 30.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Installations; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBDeleteUserAndDataAction : public UEFBAsyncActionBase
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintAssignable) FEFBBatchResultPin OnCompleted;
	UFUNCTION(BlueprintCallable, Category = "Firebase|Privacy", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", AutoCreateRefTerm = "ExtraLeaderboardIds", DisplayName = "Firebase Delete User And Data"))
	static UEFBDeleteUserAndDataAction* DeleteUserAndData(UObject* WorldContextObject, const TArray<FString>& ExtraLeaderboardIds, float TimeoutSeconds = 60.f);
protected:
	virtual void ExecuteAction() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
private:
	TArray<FString> ExtraLeaderboardIds;
};
