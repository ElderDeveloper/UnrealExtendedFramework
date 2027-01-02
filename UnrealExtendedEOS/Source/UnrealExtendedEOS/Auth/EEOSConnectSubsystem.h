// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EEOSSubsystem.h"
#include "Shared/EEOSNativeOperation.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "eos_connect_types.h"
#include "EEOSConnectSubsystem.generated.h"

struct FEEOSConnectCallbackContext;
class UEEOSAuthSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSConnectLoginComplete, bool, bSuccess, const FString&, ProductUserId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSDeviceIdCreated, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSDeviceIdDeleted, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSAccountLinked, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSAccountUnlinked, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSDeviceIdAccountTransferred, bool, bSuccess, const FString&, PreservedProductUserId);

/**
 * Handles the EOS Connect interface for cross-platform identity.
 * The Connect interface manages Product User IDs used by game services (stats, lobbies, etc.)
 *
 * Return-value convention (action methods): true accepts work or a synchronous result.
 * Busy rejects without a legacy completion and emits OnOperationRejected instead. This
 * includes cross-operation identity/SDK mutation ownership, not only the same method.
 * Other preflight failures use the method's legacy failure delegate. Accepted work has
 * a detailed terminal outcome; teardown records it internally without gameplay events.
 * IsConnected reads the owning platform's live Connect status, not the last callback.
 *
 * UEEOSAuthSubsystem signs players in. The two Device ID logins here run through it.
 */
UCLASS()
class UNREALEXTENDEDEOS_API UEEOSConnectSubsystem : public UEEOSSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── Actions ──────────────────────────────────────────────────────────────

	/**
	 * Report the Connect login the local player already has, from either way of signing in (see UEEOSAuthSubsystem).
	 * Synchronous: it signs nobody in.
	 * @return true if an active Connect session (Product User ID) was found; false
	 *         otherwise. OnConnectLoginComplete ALWAYS fires (this method has no
	 *         in-flight state to poison).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool ConnectLogin();

	/**
	 * Create a Device ID for anonymous authentication and sign in with it, under the name "Player".
	 * The same login as UEEOSAuthSubsystem::ConnectLoginWithDeviceId, which takes a name.
	 * @return true = started; OnDeviceIdCreated will fire. false = rejected/failed to
	 *         start. If rejected because another login or logout is in flight, NO legacy
	 *         completion fires for THIS call; other pre-flight failures
	 *         broadcast OnDeviceIdCreated(false).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool CreateDeviceId();

	/**
	 * Delete the local device ID.
	 * @return true = started; OnDeviceIdDeleted will fire. false = rejected/failed to start. Busy emits only a detailed rejection;
	 *         other preflight failures broadcast OnDeviceIdDeleted(false).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool DeleteDeviceId();

	/**
	 * Login with Device ID (creates if needed, then connects).
	 * The same login as UEEOSAuthSubsystem::ConnectLoginWithDeviceId, which describes what a guest can use.
	 * @return true = started; OnConnectLoginComplete will fire. false = rejected/failed
	 *         to start. If rejected because another login or logout is in flight, NO
	 *         legacy completion fires for THIS call; other pre-flight failures
	 *         broadcast OnConnectLoginComplete(false, "").
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool LoginWithDeviceId(const FString& DisplayName = TEXT("Player"));

	/**
	 * Link an external account to the current Product User ID.
	 *
	 * The stored ContinuanceToken is single-use: it is consumed (and cleared from the
	 * cache) the moment the SDK call is issued, so a second LinkAccount while one is in
	 * flight fails the token check — obtain a fresh token by attempting the Connect
	 * login again.
	 *
	 * @return true = started; OnAccountLinked will fire while the recipient is active.
	 *         Busy emits only a detailed rejection; other preflight failures emit false.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool LinkAccount(EEOSExternalCredentialType CredentialType, const FString& Token);

	/**
	 * Unlink an external account from the current Product User ID.
	 * @return true = started; OnAccountUnlinked will fire while the recipient is active.
	 *         Busy emits only a detailed rejection; other preflight failures emit false.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool UnlinkAccount(EEOSExternalCredentialType CredentialType);

	/**
	 * Transfer the anonymous Device ID login into the account-linking keychain of a real
	 * external-account user (EOS_Connect_TransferDeviceIdAccount).
	 *
	 * Both product users must be currently logged in (eos_connect_types.h contract):
	 * - DeviceIdProductUserId  → Options.LocalDeviceUserId   (user created via Device ID login)
	 * - ExternalProductUserId  → Options.PrimaryLocalUserId  (user backed by a real external account)
	 *
	 * @param DeviceIdProductUserId  PUID originally created with the anonymous Device ID login
	 * @param ExternalProductUserId  PUID already associated with a real external account (Epic, PSN, Xbox, ...)
	 * @param bKeepExternalAccountProgression  Which game progression survives (Options.ProductUserIdToPreserve):
	 *        true → the external-account user's PUID is preserved; false → the Device ID user's PUID is
	 *        preserved. The OTHER product user is discarded forever.
	 *
	 * Completion is reported via OnDeviceIdAccountTransferred for accepted work and idle preflight failures.
	 * Busy emits only a detailed rejection; shutdown suppresses gameplay delivery.
	 *
	 * Edge: if the transfer succeeds but the preserved PUID cannot be stringified,
	 * success is still broadcast with an EMPTY PreservedProductUserId, and a warning is
	 * logged. GetProductUserId() and IsConnected() read the live status either way.
	 *
	 * @return true = started; OnDeviceIdAccountTransferred will fire while the recipient is active.
	 *         Busy emits only a detailed rejection; other preflight failures emit false.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool TransferDeviceIdAccount(const FString& DeviceIdProductUserId, const FString& ExternalProductUserId, bool bKeepExternalAccountProgression = true);

	// ── Queries ──────────────────────────────────────────────────────────────

	/** Get the local player's Product User ID as string, while EOS has them logged in to Connect */
	UFUNCTION(BlueprintPure, Category = "EOS|Connect")
	FString GetProductUserId() const;

	/** Check if a Connect login is active */
	UFUNCTION(BlueprintPure, Category = "EOS|Connect")
	bool IsConnected() const;

	/** Get the display name used with Device ID */
	UFUNCTION(BlueprintPure, Category = "EOS|Connect")
	FString GetDeviceIdDisplayName() const;

	/** Check if a ContinuanceToken is available for LinkAccount */
	UFUNCTION(BlueprintPure, Category = "EOS|Connect")
	bool HasContinuanceToken() const;

	/**
	 * Store a ContinuanceToken received from a login that returned EOS_InvalidUser.
	 * This token is required by LinkAccount(). Broadcasts OnInvalidUserDetected when non-null.
	 *
	 * Lifetime: a ContinuanceToken is single-use and short-lived. The SDK only guarantees it
	 * for continuing the CURRENT login flow (eos_connect.h documents it as "a continuance token
	 * from a previous call to Login — always try login first"); it expires shortly after the
	 * failed login and cannot be persisted across sessions. Consume it promptly via
	 * LinkAccount()/CreateUser — a stale token makes those calls fail and a new one must be
	 * obtained by attempting the Connect login again.
	 */
	void StoreContinuanceToken(EOS_ContinuanceToken Token);

	// ── Delegates ────────────────────────────────────────────────────────────

	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSConnectLoginComplete OnConnectLoginComplete;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSDeviceIdCreated OnDeviceIdCreated;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSDeviceIdDeleted OnDeviceIdDeleted;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSAccountLinked OnAccountLinked;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSAccountUnlinked OnAccountUnlinked;

	/** Fired when TransferDeviceIdAccount completes (on success, PreservedProductUserId is the surviving PUID) */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSDeviceIdAccountTransferred OnDeviceIdAccountTransferred;

	/** Fired when a Connect login returns EOS_InvalidUser — a ContinuanceToken is now available for LinkAccount */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSAccountLinked OnInvalidUserDetected;

private:

	/** The device login of ours that the auth subsystem is running: CreateDeviceId or LoginWithDeviceId, else none. */
	FName ActiveDeviceLogin;
	UEEOSAuthSubsystem* GetAuth() const;
	bool StartDeviceLogin(FName Operation, const FString& DisplayName);
	void FinishDeviceLogin(FName Operation, bool bSuccess, const FString& ProductUserId, const FString& Error);
	UFUNCTION()
	void HandleAuthConnectLoginComplete(bool bSuccess, const FString& ProductUserId, const FString& ErrorMessage);

	bool bShuttingDown = false;
	FEEOSNativeOperationLease SDKMutationLease;
	int64 ActiveSDKMutation = 0;
	FName ActiveSDKOperation;
	FEEOSRequestContext SDKMutationContext;
	int64 LastIdentityGeneration = 0;
	FTSTicker::FDelegateHandle ConnectWatcher;
	bool TickConnectIdentity(float DeltaTime);
	FEEOSConnectCallbackContext* BeginSDKMutation(FName Operation);
	FEEOSOperationOutcome FinishSDKMutation(bool bSuccess, const FString& SDKResult, bool bCanceled = false);
	void CancelSDKMutation();

	/** ContinuanceToken from a prior EOS_InvalidUser login, needed by LinkAccount */
	EOS_ContinuanceToken CachedContinuanceToken = nullptr;
};
