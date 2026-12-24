// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBListenerHandle.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBTypes.h"
#include "EFBAuthSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFBOnCredentialRequested, int32, RequestId);

/**
 * Client Firebase Authentication subsystem (§8.2, §11.5).
 *
 * Manages sign-in, linking, profile updates, single-flight monotonic ID token refresh,
 * session generations, per-game persisted REST sessions with account fingerprint validation,
 * credential provider callbacks, and safe sign-out ordering.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBAuthSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnUserResult = TFunction<void(const FEFBError&, const FEFBUser&)>;
	using FOnSimpleResult = TFunction<void(const FEFBError&)>;
	using FOnTokenResult = TFunction<void(const FEFBError&, const FString& IdToken)>;
	using FOnTokenFullResult = TFunction<void(const FEFBError&, const FEFBIdTokenResult&)>;
	using FOnAuthStateChanged = TFunction<void(const FEFBUser& User, bool bSignedIn, EEFBAuthStateReason Reason)>;
	using FOnIdTokenChanged = TFunction<void(const FString& Token, const FDateTime& ExpirationUtc)>;
	using FCredentialProviderCallback = TFunction<void(TFunction<void(const FEFBError&, const FEFBCredential&)> Submit)>;

	static UEFBAuthSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// State getters
	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	bool IsSignedIn() const { return bSignedIn; }

	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	FEFBUser GetCurrentUser() const { return CurrentUser; }

	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	FString GetCurrentUid() const { return bSignedIn ? CurrentUser.Uid : FString(); }

	UFUNCTION(BlueprintPure, Category = "Firebase|Auth")
	int64 GetSessionGeneration() const { return ServiceCore.IsValid() ? ServiceCore->GetSessionGeneration() : 0; }

	bool IsAuthTransitionInProgress() const { return bSignInInProgress || bTokenRefreshInProgress; }

	// Sign-in & account lifecycle (§8.2)
	void SignInAnonymously(FOnUserResult OnDone, const FEFBSignInOptions& Options = FEFBSignInOptions());
	void SignInWithEmailPassword(const FString& Email, const FString& Password, FOnUserResult OnDone, const FEFBSignInOptions& Options = FEFBSignInOptions());
	void CreateUserWithEmailPassword(const FString& Email, const FString& Password, FOnUserResult OnDone, const FEFBSignInOptions& Options = FEFBSignInOptions());
	void SignInWithCustomToken(const FString& CustomToken, FOnUserResult OnDone, const FEFBSignInOptions& Options = FEFBSignInOptions());
	void SignInWithCredential(const FEFBCredential& Credential, FOnUserResult OnDone);
	void LinkWithCredential(const FEFBCredential& Credential, FOnUserResult OnDone);
	void Reauthenticate(const FEFBCredential& Credential, FOnUserResult OnDone);
	void UnlinkProvider(const FString& ProviderId, FOnUserResult OnDone);

	/** Runs §11.5 safe sign-out order (listeners -> in-flight REST -> native writes -> clear session & bump generation). */
	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth")
	void SignOut();

	void GetIdToken(bool bForceRefresh, FOnTokenResult OnDone);
	void GetIdTokenResult(bool bForceRefresh, FOnTokenFullResult OnDone);

	void ReloadUser(FOnUserResult OnDone);
	void UpdateProfile(const FString& DisplayName, const FString& PhotoUrl, FOnUserResult OnDone);
	void UpdatePassword(const FString& NewPassword, FOnSimpleResult OnDone);
	void SendPasswordResetEmail(const FString& Email, FOnSimpleResult OnDone);
	void SendEmailVerification(FOnSimpleResult OnDone);
	void SendVerifyAndChangeEmail(const FString& NewEmail, FOnSimpleResult OnDone);
	void DeleteAccount(FOnSimpleResult OnDone);

	// Listeners (§8.2, §11.6)
	FEFBListenerHandle AddAuthStateListener(UObject* Owner, FOnAuthStateChanged Callback);
	FEFBListenerHandle AddIdTokenListener(UObject* Owner, FOnIdTokenChanged Callback);

	// Credential provider (§8.2, §11.5)
	void SetCredentialProvider(FCredentialProviderCallback Provider);
	void ClearCredentialProvider();
	void RequestSignInFromCredentialProvider(FOnUserResult OnDone = nullptr);

	/** Blueprint event raised when a credential is needed; answer via SubmitCredential(RequestId, Credential). */
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Auth")
	FEFBOnCredentialRequested OnCredentialRequested;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth")
	void SubmitCredential(int32 RequestId, const FEFBCredential& Credential);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Auth")
	void FailCredentialRequest(int32 RequestId, const FString& Reason);

	/** Marks the current ID token stale so the next request triggers a fresh refresh (§11.9, §11.12). */
	void MarkTokenStale();

	/** Injects a custom back end (Native in Phase 4, or Fake in tests). */
	void SetBackend(TSharedPtr<IEFBAuthBackend> InBackend);

	/** Attempts to restore a persisted REST session, checking OptionalFingerprint against the stored fingerprint (§11.5). */
	bool TryRestoreSavedSession(const FString& OptionalFingerprint = FString());

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Auth; }

private:
	struct FAuthListenerEntry
	{
		int64 Id = 0;
		TWeakObjectPtr<UObject> Owner;
		bool bHasOwner = false;
		TSharedPtr<std::atomic<bool>> ActiveFlag;
		FOnAuthStateChanged Callback;
	};

	struct FTokenListenerEntry
	{
		int64 Id = 0;
		TWeakObjectPtr<UObject> Owner;
		bool bHasOwner = false;
		TSharedPtr<std::atomic<bool>> ActiveFlag;
		FOnIdTokenChanged Callback;
	};

	TSharedPtr<IEFBAuthBackend> GetOrCreateBackend();
	void ApplyNewSession(const FEFBAuthSessionData& Session, EEFBAuthStateReason Reason);
	void EndSessionInternal(EEFBAuthStateReason Reason, bool bDeletePersistedSession);
	void FinishTokenRefresh(const FEFBError& Error, const FString& NewToken);
	void StartTokenRefresh(int64 ExpectedGeneration);
	void PersistSession() const;
	void DeletePersistedSession() const;
	void NotifyAuthListeners(EEFBAuthStateReason Reason);
	void NotifyTokenListeners();
	void RewireAppRestAuthorizer();
	void FinishCredentialRequest(const FEFBError& Error, const FEFBCredential& Credential);
	void FlushPendingTokenWaiters(const FEFBError& Error, const FString& Token);

	TSharedPtr<IEFBAuthBackend> Backend;
	bool bSignedIn = false;
	FEFBUser CurrentUser;
	FString CurrentIdToken;
	FString CurrentRefreshToken;
	FString CurrentAccountFingerprint;
	double IdTokenExpiresAtMonotonic = 0.0;
	FDateTime IdTokenExpiresAtUtc;
	bool bTokenMarkedStale = false;

	bool bSignInInProgress = false;
	bool bTokenRefreshInProgress = false;
	double RefreshBackoffUntilMonotonic = 0.0;
	int32 ConsecutiveRefreshFailures = 0;
	TArray<FOnTokenResult> PendingTokenWaiters;

	FCredentialProviderCallback CredentialProvider;
	bool bCredentialRequestInFlight = false;
	int32 ActiveCredentialRequestId = 0;
	FTSTicker::FDelegateHandle CredentialTimeoutHandle;
	TArray<FOnUserResult> PendingCredentialSignInWaiters;

	int64 NextListenerId = 0;
	TArray<FAuthListenerEntry> AuthListeners;
	TArray<FTokenListenerEntry> TokenListeners;

	FTSTicker::FDelegateHandle AutoLoginTickerHandle;
	FDelegateHandle ResumeDelegateHandle;
};
