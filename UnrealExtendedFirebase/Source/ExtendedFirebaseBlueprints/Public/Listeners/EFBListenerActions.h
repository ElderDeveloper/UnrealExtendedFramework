// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBListenerHandle.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "Engine/CancellableAsyncAction.h"
#include "EFBListenerActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFBListenerFailurePin, const FEFResult&, Result, const FEFBError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBFirestoreSnapshotPin, const FEFBSnapshot&, Snapshot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBDatabaseSnapshotPin, const FEFBDatabaseSnapshot&, Snapshot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FEFBAuthStateListenerPin, const FEFBUser&, User, bool, bSignedIn, EEFBAuthStateReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBRemoteMessagePin, const FEFBRemoteMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBRemoteConfigUpdatePin, const TArray<FString>&, UpdatedKeys);

/**
 * Base class for Blueprint Firebase listener nodes (§11.6, §12).
 *
 * Derives from UCancellableAsyncAction (mirroring UEFAsyncListenForMessage):
 * - OnUpdated fires on each event; OnFailure fires once, last, on terminal error.
 * - Nothing fires after Cancel() or after the Owning Object is destroyed.
 * - Automatically ends with its owning GameInstance if never explicitly cancelled.
 */
UCLASS(Abstract)
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenerActionBase : public UCancellableAsyncAction
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase")
	FEFBListenerFailurePin OnFailure;

	virtual void Activate() override;
	virtual void Cancel() override;
	virtual bool IsActive() const override { return bListenerActive; }
	virtual void BeginDestroy() override;

protected:
	void InitListener(UObject* InWorldContext, UObject* InOwner);
	virtual void StartListening() PURE_VIRTUAL(UEFBListenerActionBase::StartListening, );
	virtual EEFBService GetFirebaseService() const { return EEFBService::App; }

	void BindHandle(FEFBListenerHandle&& Handle);
	void TerminateWithError(const FEFBError& Error);
	void StopSilently(bool bMarkReadyToDestroy = true);
	bool CanDeliverEvent();

	template <typename TSubsystem>
	TSubsystem* GetSubsystem() const;

	TWeakObjectPtr<UObject> WorldContext;
	TWeakObjectPtr<UObject> OwnerObject;
	bool bHasExplicitOwner = false;

private:
	FEFBListenerHandle ListenerHandle;
	FTSTicker::FDelegateHandle OwnerWatchTicker;
	bool bListenerActive = false;
	bool bEnded = false;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenFirestoreDocumentAction : public UEFBListenerActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Firestore")
	FEFBFirestoreSnapshotPin OnUpdated;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DefaultToSelf = "Owner", DisplayName = "Listen to Firestore Document"))
	static UEFBListenFirestoreDocumentAction* ListenToFirestoreDocument(UObject* WorldContextObject, UObject* Owner, const FString& DocumentPath, FEFBListenOptions Options = FEFBListenOptions(), const FString& DatabaseId = TEXT(""));

protected:
	virtual void StartListening() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }

private:
	FString DocumentPath;
	FEFBListenOptions Options;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenFirestoreQueryAction : public UEFBListenerActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Firestore")
	FEFBFirestoreSnapshotPin OnUpdated;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Firestore", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DefaultToSelf = "Owner", DisplayName = "Listen to Firestore Query"))
	static UEFBListenFirestoreQueryAction* ListenToFirestoreQuery(UObject* WorldContextObject, UObject* Owner, const FEFBFirestoreQuery& Query, FEFBListenOptions Options = FEFBListenOptions(), const FString& DatabaseId = TEXT(""));

protected:
	virtual void StartListening() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }

private:
	FEFBFirestoreQuery Query;
	FEFBListenOptions Options;
	FString DatabaseId;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenDatabasePathAction : public UEFBListenerActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Database")
	FEFBDatabaseSnapshotPin OnUpdated;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Database", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DefaultToSelf = "Owner", DisplayName = "Listen to Realtime Database Path"))
	static UEFBListenDatabasePathAction* ListenToDatabasePath(UObject* WorldContextObject, UObject* Owner, const FString& Path);

protected:
	virtual void StartListening() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }

private:
	FString Path;
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenAuthStateAction : public UEFBListenerActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Auth")
	FEFBAuthStateListenerPin OnUpdated;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DefaultToSelf = "Owner", DisplayName = "Listen to Auth State"))
	static UEFBListenAuthStateAction* ListenToAuthState(UObject* WorldContextObject, UObject* Owner);

protected:
	virtual void StartListening() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenMessagesAction : public UEFBListenerActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Messaging")
	FEFBRemoteMessagePin OnUpdated;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DefaultToSelf = "Owner", DisplayName = "Listen to Messages"))
	static UEFBListenMessagesAction* ListenToMessages(UObject* WorldContextObject, UObject* Owner);

protected:
	virtual void StartListening() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }
};

UCLASS()
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBListenRemoteConfigUpdatesAction : public UEFBListenerActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Remote Config")
	FEFBRemoteConfigUpdatePin OnUpdated;

	/** Opt in after any required consent. The mobile SDK fetches updates. Call Activate to apply them, or Cancel to stop listening. */
	UFUNCTION(BlueprintCallable, Category = "Firebase|Remote Config", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DefaultToSelf = "Owner", DisplayName = "Listen to Remote Config Updates"))
	static UEFBListenRemoteConfigUpdatesAction* ListenToRemoteConfigUpdates(UObject* WorldContextObject, UObject* Owner);

protected:
	virtual void StartListening() override;
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }
};
