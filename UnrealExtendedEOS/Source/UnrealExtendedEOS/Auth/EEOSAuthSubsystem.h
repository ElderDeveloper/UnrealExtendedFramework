// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EEOSSubsystem.h"
#include "Shared/EEOSNativeOperation.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Containers/Ticker.h"
#include "TimerManager.h"
#include "EEOSAuthSubsystem.generated.h"

/** Current availability, independent of account IDs, credentials, SDK results and login attempts. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDEOS_API FEEOSSessionChangedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "EOS|Auth")
	bool bIdentityLoggedIn = false;

	/** Connect can be available without a native identity login and can lapse separately. */
	UPROPERTY(BlueprintReadOnly, Category = "EOS|Auth")
	bool bGameServicesConnected = false;
};

class FOnlineAccountCredentials;
struct FEEOSConnectExpiryNotify;
struct FEEOSPlatformTicket;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLoginComplete, bool, bSuccess, const FString&, ErrorMessage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEOSLogoutComplete);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLoginStatusChanged, EEOSLoginStatus, NewStatus);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSAuthTokenRefreshed, bool, bSuccess, const FString&, NewToken);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSPersistentAuthDeleted, bool, bSuccess);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEOSAuthConnectLoginComplete, bool, bSuccess, const FString&, ProductUserId, const FString&, ErrorMessage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSConnectLoginExpiring, const FString&, ProductUserId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSConnectLoginLost, const FString&, ProductUserId);

/**
 * Signs players in to EOS. There are two ways, and they do not reach the same services:
 *
 * - Login, LoginWithDefaults: the engine's login, through its EOS online subsystem. With bUseEAS=True it is an Epic
 *   account; with bUseEAS=False the engine signs in with the platform's own ticket, so this is the login for Steam and
 *   console releases too. Every service works. Friends, presence and the overlay need an Epic account.
 * - ConnectLogin, ConnectLoginWithDeviceId, ConnectLoginWithDefaults: EOS Connect alone, for a guest on a Device ID or an
 *   account the engine cannot sign in with. The services that call the EOS SDK directly work: writing stats and scores,
 *   ban checks, reports and appeals, P2P packets, custom invites, anti-cheat, metrics, progression snapshots and account
 *   mappings. Lobbies, sessions, matchmaking, voice, storage, achievements and reading stats or leaderboards run on the
 *   engine's online interfaces. Those do not know this player, and their calls fail with that message.
 *
 * When both are there, the engine's player is the local player (UEEOSSubsystem::GetLocalProductUserId).
 *
 * A Connect login lasts about an hour. The local player's is kept renewed here, past the engine's single attempt (the
 * Connect login keep-alive, below), unless only the game has a token for it: then OnConnectLoginExpiring asks for one.
 *
 * Return-value convention (all action methods):
 * - true  = the operation was started (or completed synchronously); its completion
 *           delegate WILL fire with the result.
 * - false = rejected / failed to start. When the rejection is because an operation of
 *           the SAME kind is already in flight (login-while-login-pending,
 *           logout-while-logout-pending, already-logged-in), NO legacy completion fires for THIS
 *           call — rejections are never echoed on the shared completion delegates, so
 *           the in-flight operation's waiters cannot be poisoned by a duplicate call.
 *           Other pre-flight failures (EOS unavailable, bad arguments, missing settings)
 *           still broadcast a failure — but only when nothing of the same kind is in
 *           flight.
 */
UCLASS()
class UNREALEXTENDEDEOS_API UEEOSAuthSubsystem : public UEEOSSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── Epic Auth Actions ─────────────────────────────────────────────────────

	/**
	 * Login using the specified credential type (Epic Account Services).
	 *
	 * Notes:
	 * - DeviceCode is NOT supported by the EOS SDK (superseded by ExternalAuth,
	 *   see eos_auth_types.h) — passing it logs an error and fails.
	 * - ExternalAuth requires the external token type; use LoginWithExternalAuth()
	 *   instead. Passing ExternalAuth here logs an error and fails.
	 *
	 * @return true = login started; OnLoginComplete will fire. false = rejected/failed
	 *         to start. If rejected because a login is already in flight or the user is
	 *         already logged in, NO legacy completion fires for THIS call; other pre-flight
	 *         failures broadcast OnLoginComplete(false, ...) when no login is in flight.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Auth")
	bool Login(EEOSLoginType LoginType, const FString& Id = TEXT(""), const FString& Token = TEXT(""));

	/**
	 * Login to Epic Account Services with an external provider token (Steam, PSN, Xbox, etc.).
	 *
	 * The engine requires the credential string "externalauth:<TokenType>" — a bare
	 * "externalauth" is rejected at parse (FUserManagerEOS::CallEOSAuthLogin). This function
	 * builds the correct token-type suffix from the credential type.
	 *
	 * @param CredentialType   Which external provider issued the token
	 * @param Token            The external auth token (hex-encoded for Steam session tickets)
	 * @param ExternalAccountId Optional external account ID owning the token. If set, it must match
	 *                          the token's account or login fails (eos_auth_types.h, EOS_LCT_ExternalAuth).
	 * @return true = login started; OnLoginComplete will fire. false = rejected/failed
	 *         to start (same rules as Login — an in-flight/already-logged-in rejection
	 *         fires NO legacy completion for this call).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Auth")
	bool LoginWithExternalAuth(EEOSExternalCredentialType CredentialType, const FString& Token, const FString& ExternalAccountId = TEXT(""));

	/**
	 * Login using the default login type from Developer Settings.
	 * @return See Login() — same start/rejection semantics.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Auth")
	bool LoginWithDefaults();

	/**
	 * Logout the current user, whichever way they signed in.
	 * @return true = logout started, or done at once for a player without an engine login;
	 *         OnLogoutComplete/OnLoginStatusChanged will fire.
	 *         false = rejected/failed to start. If a logout is already in flight, NO
	 *         delegate fires for THIS call (the pending logout's OnLogoutComplete is the
	 *         single completion for both); other pre-flight failures still broadcast
	 *         OnLogoutComplete.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Auth")
	bool Logout();

	/**
	 * Report the current auth token via OnAuthTokenRefreshed.
	 *
	 * The EOS SDK refreshes the Epic auth token internally for the lifetime of the session and
	 * offers no in-process refresh primitive (EOS_LCT_RefreshToken exists only for handing a token
	 * to ANOTHER process, e.g. custom launchers, and the engine's OSS does not accept it). This
	 * therefore broadcasts OnAuthTokenRefreshed(true, <current token>) when logged in with a valid
	 * token, and OnAuthTokenRefreshed(false, "") otherwise. Login state is never modified.
	 *
	 * @return true if a valid token was reported. This method is synchronous and ALWAYS
	 *         broadcasts OnAuthTokenRefreshed (it has no in-flight state to poison).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Auth")
	bool RefreshAuthToken();

	/**
	 * Delete persistent auth credentials (clear 'remember me').
	 *
	 * - Logged in: routes through Logout — the engine's logout path calls
	 *   EOS_Auth_DeletePersistentAuth internally, so login state updates and
	 *   OnLogoutComplete/OnLoginStatusChanged fire exactly like Logout(); the deletion
	 *   result then arrives via OnPersistentAuthDeleted after the logout completes.
	 * - NOT logged in (the primary use case — clearing 'remember me' from a login
	 *   screen): calls EOS_Auth_DeletePersistentAuth directly on the platform handle,
	 *   no session required. Only OnPersistentAuthDeleted fires.
	 *
	 * @return true = deletion started; OnPersistentAuthDeleted will fire with the
	 *         result. false = rejected/failed to start. If rejected because a logout is
	 *         already in flight, NO legacy completion fires for THIS call; other pre-flight
	 *         failures broadcast OnPersistentAuthDeleted(false).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Auth")
	bool DeletePersistentAuth();

	// ── EOS Connect Actions (Game Services) ──────────────────────────────────

	/**
	 * Login to EOS Connect (Game Services) with a token the game got itself. Not for Steam or consoles, where the engine's
	 * login does this and reaches every service: see the class comment for what works with this one.
	 *
	 * When the login runs out, about an hour later, OnConnectLoginExpiring asks for a fresh token ahead of time.
	 *
	 * @param LoginType The platform to authenticate with (Steam, PSN, Xbox, etc.)
	 * @param Token The platform authentication token (hex-encoded for Steam)
	 * @param DisplayName Optional display name (required for DeviceId, Apple, Google, Nintendo)
	 * @return true = Connect login started; OnConnectLoginComplete will fire.
	 *         false = rejected/failed to start. If rejected because a Connect login is
	 *         already in flight, NO legacy completion fires for THIS call; other pre-flight
	 *         failures broadcast OnConnectLoginComplete(false, ...).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool ConnectLogin(EEOSConnectLoginType LoginType, const FString& Token = TEXT(""), const FString& DisplayName = TEXT(""));

	/**
	 * Login using anonymous Device ID — no platform credentials needed.
	 * For guests and tests: see the class comment for the services this login reaches.
	 * The device identity persists across app restarts on the same device, and the login is renewed automatically.
	 *
	 * @return true = device-id create→login chain started; OnConnectLoginComplete will
	 *         fire. false = rejected/failed to start (same rules as ConnectLogin — an
	 *         in-flight rejection fires NO legacy completion for this call).
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool ConnectLoginWithDeviceId(const FString& DisplayName = TEXT("Player"));

	/**
	 * Login to EOS Connect using DefaultConnectLoginType from EOS Settings: a Device ID, the signed-in Epic account, or the
	 * platform the game runs on (Steam, PlayStation, Xbox, Nintendo, Apple), whose ticket is fetched here. Any other
	 * type needs a token from the game and fails at once.
	 * @return See ConnectLogin() — same start/rejection semantics.
	 */
	UFUNCTION(BlueprintCallable, Category = "EOS|Connect")
	bool ConnectLoginWithDefaults();

	// ── Queries ──────────────────────────────────────────────────────────────

	/** Get the current login status */
	UFUNCTION(BlueprintPure, Category = "EOS|Auth")
	EEOSLoginStatus GetLoginStatus() const;

	/** Get the logged-in user's Epic Account ID as string */
	UFUNCTION(BlueprintPure, Category = "EOS|Auth")
	FString GetLoggedInUserId() const;

	/** Get the logged-in user's display name */
	UFUNCTION(BlueprintPure, Category = "EOS|Auth")
	FString GetDisplayName() const;

	/** Check if the user is currently logged in (Epic Auth) */
	UFUNCTION(BlueprintPure, Category = "EOS|Auth")
	bool IsLoggedIn() const;

	/** Get the current auth token (if available) */
	UFUNCTION(BlueprintPure, Category = "EOS|Auth")
	FString GetAuthToken() const;

	/** Get the login type that was used to authenticate */
	UFUNCTION(BlueprintPure, Category = "EOS|Auth")
	EEOSLoginType GetCurrentLoginType() const;

	/** Get the local player's Product User ID, from either login (needed for all Game Services) */
	UFUNCTION(BlueprintPure, Category = "EOS|Connect")
	FString GetProductUserId() const;

	/** Check if the local player's EOS Connect (Game Services) login is active. False again once it has run out. */
	UFUNCTION(BlueprintPure, Category = "EOS|Connect")
	bool IsConnectedToGameServices() const;

	// ── Delegates ────────────────────────────────────────────────────────────

	/** Fired when an Epic Auth login attempt completes */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Auth")
	FOnEOSLoginComplete OnLoginComplete;

	/** Fired when logout completes */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Auth")
	FOnEOSLogoutComplete OnLogoutComplete;

	/** Fired when the login status changes */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Auth")
	FOnEOSLoginStatusChanged OnLoginStatusChanged;

	/** Fired when auth token is refreshed */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Auth")
	FOnEOSAuthTokenRefreshed OnAuthTokenRefreshed;

	/**
	 * Fired when DeletePersistentAuth completes — true when the stored 'remember me'
	 * credentials were deleted (via the direct sessionless SDK call, or after the
	 * logout-based path finishes when a user was logged in).
	 */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Auth")
	FOnEOSPersistentAuthDeleted OnPersistentAuthDeleted;

	/** Fired when EOS Connect (Game Services) login completes */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSAuthConnectLoginComplete OnConnectLoginComplete;

	/**
	 * Fired about ten minutes before a login made with ConnectLogin runs out, when only the game can get a token for it.
	 * Call ConnectLogin again with a fresh one. Every other login is renewed without this event.
	 */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSConnectLoginExpiring OnConnectLoginExpiring;

	/**
	 * Fired when EOS no longer has the local player logged in to Connect, without a logout: the login ran out, or its
	 * renewals kept failing. A login that can be renewed is tried again until it works; any other needs a new one.
	 */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Connect")
	FOnEOSConnectLoginLost OnConnectLoginLost;

	/** Internal: called by static EOS callbacks to update Connect login state. Not intended for Blueprint use. */
	void SetConnectLoginResult(bool bSuccess, const FString& ProductUserId, const FString& Error, int64 RequestId = 0, const FString& SDKResult = FString());
	bool IsConnectRequestCurrent(int64 RequestId) const { return !bShuttingDown && RequestId && RequestId == ActiveSDKConnectRequest && IsEOSContextCurrent(SDKConnectContext); }
	/** Internal: lets account linking have the identity before the result of the Connect login that asked for it is reported. */
	void ReleaseConnectIdentity() { ConnectLease.Reset(); ConnectOperationIdentity.Reset(); }
	/** Internal: the Connect login keep-alive's static EOS callbacks (the SDK's expiry notice, a renewal's result). Not intended for Blueprint use. */
	void HandleConnectAuthExpiring(const FString& ProductUserId);
	void FinishConnectRenewal(int64 Request, bool bSuccess, const FString& ProductUserId, const FString& SDKResult);
	/** Internal: the Connect subsystem ended a product user's login (an unlinked account), or moved it to another one (a transferred Device ID). */
	void ReplaceOwnConnectLogin(const FString& ProductUserId, const FString& NewProductUserId);
	/** The name given to ConnectLoginWithDeviceId, while that login is the one this service made. */
	FString GetDeviceIdDisplayName() const;

private:

	/** Extended.Status reporter for this game instance's EOS state. */
	int32 EFStatusHandle = 0;

	EEOSLoginStatus CurrentLoginStatus = EEOSLoginStatus::NotLoggedIn;
	EEOSLoginType UsedLoginType = EEOSLoginType::AccountPortal;

	FDelegateHandle LoginDelegateHandle;
	FDelegateHandle LogoutDelegateHandle;
	FEEOSNativeOperationLease IdentityLease;
	IOnlineIdentityPtr OperationIdentity;
	FEEOSRequestContext NativeIdentityContext;
	FEEOSNativeOperationLease ConnectLease;
	IOnlineIdentityPtr ConnectOperationIdentity;
	int64 ActiveSDKConnectRequest = 0;
	FEEOSRequestContext SDKConnectContext;
	/** EFCallContext active when the current raw Connect login was admitted; active again while
	 *  SetConnectLoginResult broadcasts its result, so the caller's async node can claim it. */
	int64 ConnectCallContext = 0;
	int64 ActivePersistentAuthRequest = 0;
	bool bIdentitySubmissionRejected = false;
	bool bNativeIdentitySubmitted = false;
	bool bShuttingDown = false;
	FTimerHandle AutoLoginTimer;
	FTSTicker::FDelegateHandle IdentityTicker;
	bool TickNativeIdentity(float DeltaTime);
	void PublishSessionIfChanged();
	FEEOSSessionChangedMessage LastReportedSession;

	/** The local player's Connect login, as EOS itself reported it last (RefreshConnectState). */
	FString CachedProductUserId;
	bool bConnectedToGameServices = false;
	void RefreshConnectState();

	/** The last login this service made itself. It stays here while it has lapsed, so that it can be renewed. */
	struct FOwnConnectLogin
	{
		FString ProductUserId;
		EEOSConnectLoginType Type = EEOSConnectLoginType::DeviceId;
		FString DisplayName;
	};
	FOwnConnectLogin OwnLogin;
	/** The same for the login being made; it becomes OwnLogin when it succeeds. */
	FOwnConnectLogin PendingOwnLogin;
	void EndOwnConnectLogin();

	/** In-flight guard for the raw EOS_Connect_Login path (including the device-id
	 *  create→login chain). Set when the SDK call is issued, cleared in
	 *  SetConnectLoginResult before the completion broadcast. */
	bool bConnectLoginInFlight = false;

	/** True when the current logout was initiated by DeletePersistentAuth — makes
	 *  HandleLogoutComplete follow up with OnPersistentAuthDeleted. */
	bool bPendingPersistentAuthDeleteViaLogout = false;

	/**
	 * Connect login keep-alive, for the local player's login: the engine's, or else the one this service made. It lasts
	 * about an hour; the SDK announces its expiry about ten minutes ahead, and a fresh EOS_Connect_Login renews it. The
	 * engine renews its own once at that notice and never retries, so a platform ticket that fails at that moment lets the
	 * login lapse while the 5.6 identity still reports LoggedIn, and nothing that needs Epic's backend works for it again:
	 * no new peer reaches a host through P2P. The keep-alive renews after each notice, and at once when it sees a lapse, and
	 * retries until a renewal lands. A login whose token came from the game can only be renewed by the game
	 * (OnConnectLoginExpiring), unless it is the running platform's.
	 */
	uint64 ConnectExpiryNotifyId = 0; // EOS_NotificationId
	TWeakPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> ConnectExpiryNotifyPlatform;
	FEEOSConnectExpiryNotify* ConnectExpiryNotifyContext = nullptr;
	/** The Product User ID being renewed, and when the next attempt starts (FPlatformTime::Seconds; 0 = none due). */
	FString ConnectRenewalProductUserId;
	double ConnectRenewalDueSeconds = 0.0;
	/** The attempt in flight (its platform ticket or its EOS_Connect_Login), 0 = none, and when it started. */
	int64 ConnectRenewalRequest = 0;
	double ConnectRenewalStartedSeconds = 0.0;
	int32 ConnectRenewalFailures = 0;
	/** The player of the last identity tick, and the ticks in a row that found their Connect login lapsed. */
	FString KeepAliveProductUserId;
	int32 ConnectLapsedTicks = 0;
	bool bConnectRenewalUnsupportedReported = false;
	FString GetNativeProductUserId() const;
	/** Returns whether the login has just been found lapsed, once per lapse. */
	bool TickConnectKeepAlive(const FString& ProductUserId, bool bConnectLoggedIn);
	bool CanRenewConnectLogin() const;
	void UpdateConnectExpiryNotify();
	void RemoveConnectExpiryNotify();
	void ScheduleConnectRenewal(const FString& ProductUserId, double DelaySeconds, const TCHAR* Reason);
	void StartConnectRenewal();
	void CancelConnectRenewal();
	void FailConnectRenewal(int64 Request, const FString& Message, const FString& SDKResult = FString());

	void HandleLoginComplete(int32 LocalUserNum, bool bWasSuccessful, const FUniqueNetId& UserId, const FString& Error);
	void HandleLogoutComplete(int32 LocalUserNum, bool bWasSuccessful);

	/** Auto-chain Connect login after successful Auth login */
	void AutoConnectLoginAfterAuth();

	/**
	 * Shared Auth login entry: in-progress/logged-in guards, state transition, delegate
	 * registration. Returns true when the engine login was issued; false on rejection
	 * (in-flight/already-logged-in — no broadcast) or pre-flight failure (broadcasts).
	 */
	bool PerformAuthLogin(const FOnlineAccountCredentials& Credentials, EEOSLoginType LoginType);

	/**
	 * Log in through the engine's AutoLogin, which implements the SDK's documented standalone
	 * sequence: EOS_LCT_PersistentAuth first (silent, using the refresh token the SDK keeps in
	 * the OS keychain), automatically falling back to Account Portal when no valid token exists.
	 * A direct Login("accountportal") always prompts, and a direct Login("persistentauth") gets
	 * no fallback — the engine only auto-falls-back on its internal bIsAutoLogin path.
	 * Same guard/broadcast contract as PerformAuthLogin.
	 */
	bool PerformEngineAutoLogin();

	/**
	 * Broadcast a pre-flight login failure only when no login is in flight — a rejection
	 * echo on the shared OnLoginComplete would be indistinguishable from the in-flight
	 * login's completion and would poison its waiters.
	 */
	void BroadcastLoginPreflightFailure(const FString& Error);

	/** Kick off the configured auto-login. Deferred one tick from Initialize so Blueprints can bind first. */
	void KickOffAutoLogin();

	/**
	 * Map an external credential type to the engine's "externalauth:<TokenType>" suffix.
	 * Valid strings are the EOSShared LexFromString(EOS_EExternalCredentialType&) names
	 * (e.g. "SteamSessionTicket", "PSNIdToken"). Returns empty for None/unknown.
	 */
	static FString ExternalCredentialTypeToTokenTypeString(EEOSExternalCredentialType CredentialType);

	/** When the platform ticket of the Connect login in flight is given up on (FPlatformTime::Seconds; 0 = none asked for). */
	double ConnectTicketDeadlineSeconds = 0.0;
	/** Takes the identity for a Connect login and opens its operation, unless a step before has. False = busy, and told so. */
	bool AdmitConnectLogin();
	/** Answers a Connect login that cannot go on: through its operation once admitted, else to the caller alone. Returns false. */
	bool FailConnectLogin(const FString& Error);

#if WITH_EOS_SDK
	/** Internal: fetch the running platform's ticket, then PerformConnectLogin with it. Same returns as that one. */
	bool ConnectLoginWithPlatformTicket(const FEEOSPlatformTicket& Ticket);

	/**
	 * Internal: perform the actual EOS_Connect_Login SDK call. Returns true when the SDK
	 * call was issued; false on in-flight rejection (no legacy completion) or pre-flight failure
	 * (broadcasts OnConnectLoginComplete(false, ...)). Ticket is set when Token is the running platform's.
	 */
	bool PerformConnectLogin(EEOSConnectLoginType LoginType, const FString& Token, const FString& DisplayName, const FEEOSPlatformTicket* Ticket = nullptr);
#endif
};
