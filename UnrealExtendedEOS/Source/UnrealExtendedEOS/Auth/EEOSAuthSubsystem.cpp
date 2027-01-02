// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EEOSAuthSubsystem.h"
#include "Shared/EEOSNativeOperation.h"
#include "Shared/EEOSIdentityUtils.h"
#include "Auth/EEOSConnectSubsystem.h"
#include "Shared/EEOSSettings.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "EOSSettings.h"
#include "OnlineSubsystemUtils.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "UnrealExtendedEOS.h"
#include "Async/EFCallContext.h"
#include "Status/EFServiceStatus.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EEOSSessionChanged, "Extended.EOS.SessionChanged");

#if WITH_EOS_SDK
#include "IEOSSDKManager.h"
#include "OnlineSubsystemEOSTypesPublic.h"
#include "eos_connect.h"
#include "eos_auth.h"
#include "eos_sdk.h"

/** The running platform's login ticket for EOS Connect, asked for the way the engine's own login asks for it
 *  (FUserManagerEOS::GetPlatformAuthToken and ToEOS_EExternalCredentialType). */
struct FEEOSPlatformTicket
{
	IOnlineIdentityPtr Identity;
	/** What the platform's identity is asked for. Only Steam has more than one kind. */
	FString TokenType;
	EOS_EExternalCredentialType Credential = EOS_EExternalCredentialType::EOS_ECT_STEAM_SESSION_TICKET;
	/** The ConnectLogin type of the same account; unset for a Nintendo service account, which ConnectLogin does not know. */
	TOptional<EEOSConnectLoginType> LoginType;
	/** EOS wants the player's name along with the ticket (EOS_Connect_LoginOptions::UserLoginInfo). */
	bool bNeedsDisplayName = false;

	bool IsFor(EEOSConnectLoginType Type) const { return LoginType.IsSet() && LoginType.GetValue() == Type; }

	/** False when no platform subsystem runs, or none that EOS Connect has a login for. */
	static bool Find(FEEOSPlatformTicket& OutTicket)
	{
		IOnlineSubsystem* Platform = IOnlineSubsystem::GetByPlatform();
		if (!Platform) return false;
		const FName Name = Platform->GetSubsystemName();
		if (Name == STEAM_SUBSYSTEM)
		{
			OutTicket.TokenType = UEOSSettings::GetSettings().SteamTokenType;
			OutTicket.Credential = OutTicket.TokenType == TEXT("App")
				? EOS_EExternalCredentialType::EOS_ECT_STEAM_APP_TICKET : EOS_EExternalCredentialType::EOS_ECT_STEAM_SESSION_TICKET;
			OutTicket.LoginType = EEOSConnectLoginType::Steam;
		}
		else if (Name == PS4_SUBSYSTEM || Name == PS5_SUBSYSTEM)
		{
			OutTicket.Credential = EOS_EExternalCredentialType::EOS_ECT_PSN_ID_TOKEN;
			OutTicket.LoginType = EEOSConnectLoginType::PSN;
		}
		else if (Name == GDK_SUBSYSTEM)
		{
			OutTicket.Credential = EOS_EExternalCredentialType::EOS_ECT_XBL_XSTS_TOKEN;
			OutTicket.LoginType = EEOSConnectLoginType::XboxLive;
		}
		else if (Name == APPLE_SUBSYSTEM)
		{
			OutTicket.Credential = EOS_EExternalCredentialType::EOS_ECT_APPLE_ID_TOKEN;
			OutTicket.LoginType = EEOSConnectLoginType::Apple;
			OutTicket.bNeedsDisplayName = true;
		}
		// By name: the engine renamed SWITCH_SUBSYSTEM to NINTENDO_SUBSYSTEM within the supported versions.
		else if (Name == FName(TEXT("SWITCH")) || Name == FName(TEXT("NINTENDO")))
		{
			const bool bNintendoAccount = UEOSSettings::GetSettings().NintendoTokenType == TEXT("NintendoAccount");
			OutTicket.Credential = bNintendoAccount
				? EOS_EExternalCredentialType::EOS_ECT_NINTENDO_ID_TOKEN : EOS_EExternalCredentialType::EOS_ECT_NINTENDO_NSA_ID_TOKEN;
			if (bNintendoAccount) OutTicket.LoginType = EEOSConnectLoginType::Nintendo;
			OutTicket.bNeedsDisplayName = true;
		}
		else return false;
		OutTicket.Identity = Platform->GetIdentityInterface();
		return OutTicket.Identity.IsValid();
	}

	/** Answers with the ticket, or with an empty string when the platform gave none. The platform may also never answer. */
	void Request(UObject* Owner, TFunction<void(const FString&)> OnDone) const
	{
		Identity->GetLinkedAccountAuthToken(0, TokenType, IOnlineIdentity::FOnGetLinkedAccountAuthTokenCompleteDelegate::CreateWeakLambda(Owner,
			[OnDone = MoveTemp(OnDone)](int32, bool bWasSuccessful, const FExternalAuthToken& AuthToken)
			{
				const FString Token = AuthToken.HasTokenString() ? AuthToken.TokenString
					: AuthToken.HasTokenData() ? BytesToHex(AuthToken.TokenData.GetData(), AuthToken.TokenData.Num()) : FString();
				OnDone(bWasSuccessful ? Token : FString());
			}));
	}
};

/** The options of one EOS_Connect_Login, together with the text they point to. */
class FEEOSConnectLoginOptions
{
public:
	/** DisplayName is null for the accounts EOS wants no name for. */
	FEEOSConnectLoginOptions(EOS_EExternalCredentialType Type, const FString& Token, const FString* DisplayName)
		: TokenUtf8(*Token), DisplayNameUtf8(DisplayName ? *FitDisplayName(*DisplayName) : TEXT(""))
	{
		Credentials.ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST;
		Credentials.Type = Type;
		Credentials.Token = Token.IsEmpty() ? nullptr : TokenUtf8.Get();
		UserInfo.ApiVersion = EOS_CONNECT_USERLOGININFO_API_LATEST;
		UserInfo.DisplayName = DisplayNameUtf8.Length() > 0 ? DisplayNameUtf8.Get() : nullptr;
		Options.ApiVersion = EOS_CONNECT_LOGIN_API_LATEST;
		Options.Credentials = &Credentials;
		Options.UserLoginInfo = DisplayName ? &UserInfo : nullptr;
	}
	FEEOSConnectLoginOptions(const FEEOSConnectLoginOptions&) = delete;
	FEEOSConnectLoginOptions& operator=(const FEEOSConnectLoginOptions&) = delete;
	const EOS_Connect_LoginOptions* Get() const { return &Options; }

	/** The name cut to the 32 bytes of UTF-8 that EOS allows. */
	static FString FitDisplayName(FString Name)
	{
		while (FTCHARToUTF8(*Name).Length() > EOS_CONNECT_USERLOGININFO_DISPLAYNAME_MAX_LENGTH) Name.LeftChopInline(1);
		// Not through the middle of a character that takes two TCHARs.
		if (!Name.IsEmpty() && StringConv::IsHighSurrogate(Name[Name.Len() - 1])) Name.LeftChopInline(1);
		return Name;
	}

private:
	FTCHARToUTF8 TokenUtf8;
	FTCHARToUTF8 DisplayNameUtf8;
	EOS_Connect_Credentials Credentials = {};
	EOS_Connect_UserLoginInfo UserInfo = {};
	EOS_Connect_LoginOptions Options = {};
};

/** What EOS notes about this device in the player's keychain, such as "PC Windows" or "iPhone 6S". Never the computer's
 *  name, which is often its owner's. */
static FString GetDeviceModelForEOS()
{
#if PLATFORM_MAC
	return TEXT("Mac");
#elif PLATFORM_DESKTOP
	return FString::Printf(TEXT("PC %s"), ANSI_TO_TCHAR(FPlatformProperties::IniPlatformName()));
#else
	return FPlatformMisc::GetDeviceMakeAndModel().Replace(TEXT("|"), TEXT(" ")).Left(EOS_CONNECT_CREATEDEVICEID_DEVICEMODEL_MAX_LENGTH);
#endif
}
#endif

// ── Initialize / Deinitialize ────────────────────────────────────────────────

void UEEOSAuthSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();

	// Extended.Status: login and game-services state for this game instance. No tokens.
	TWeakObjectPtr<UEEOSAuthSubsystem> WeakThis(this);
	EFStatusHandle = FEFServiceStatusRegistry::Register(TEXT("EOS"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UEEOSAuthSubsystem* This = WeakThis.Get();
		if (!This || !This->IsEOSAvailable())
		{
			Status.State = EEFServiceState::Unavailable;
			Status.Summary = TEXT("The EOS online subsystem is not available.");
			return Status;
		}

		const bool bLoggedIn = This->IsLoggedIn();
		const bool bConnected = This->IsConnectedToGameServices();
		switch (This->CurrentLoginStatus)
		{
		case EEOSLoginStatus::LoggingIn: Status.State = EEFServiceState::Starting; break;
		case EEOSLoginStatus::Failed:    Status.State = bConnected ? EEFServiceState::Degraded : EEFServiceState::Error; break;
		default:                         Status.State = (bLoggedIn || bConnected) ? EEFServiceState::Ready : EEFServiceState::Starting; break;
		}

		Status.Summary = bLoggedIn
			? TEXT("Logged in")
			: (bConnected ? TEXT("Connected to game services without an Epic account") : TEXT("Not logged in"));
		Status.Details.Add(TEXT("Epic account"), bLoggedIn ? TEXT("logged in") : TEXT("not logged in"));
		Status.Details.Add(TEXT("Game services (Connect)"), bConnected ? TEXT("connected") : TEXT("not connected"));
		return Status;
	});

	TickNativeIdentity(0);
	IdentityTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEEOSAuthSubsystem::TickNativeIdentity), 0.5f);

	const UEEOSSettings* Settings = GetEOSSettings();
	if (Settings && (Settings->bAutoLoginOnStart || Settings->bAutoConnectLoginOnStart))
	{
		// Defer one tick so Blueprints (GameInstance, early widgets) can bind to the login
		// delegates before any auto-login result broadcasts. The GameInstance timer manager
		// is safe to use here: it is created in the UGameInstance constructor, while
		// subsystems initialize later inside UGameInstance::Init.
		AutoLoginTimer = GetGameInstance()->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				KickOffAutoLogin();
			}));
	}
}

void UEEOSAuthSubsystem::KickOffAutoLogin()
{
	if (bShuttingDown) return;
	const UEEOSSettings* Settings = GetEOSSettings();
	if (!Settings)
	{
		return;
	}

	if (Settings->bAutoLoginOnStart)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Auto-login enabled, attempting login..."));
		LoginWithDefaults();
	}
	else if (Settings->bAutoConnectLoginOnStart)
	{
		// No Auth login, go straight to Connect login (e.g. Steam, DeviceId)
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Auto Connect login enabled (no Auth login)"));
		ConnectLoginWithDefaults();
	}
}

void UEEOSAuthSubsystem::Deinitialize()
{
	FEFServiceStatusRegistry::Unregister(EFStatusHandle);
	EFStatusHandle = 0;
	SetOwnConnectLogin(FString());

	BeginEOSShutdown(); bShuttingDown = true;
	if (GetGameInstance()) GetGameInstance()->GetTimerManager().ClearTimer(AutoLoginTimer);
	if (IdentityTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(IdentityTicker);
	IdentityTicker.Reset();
	RemoveConnectExpiryNotify();
	ConnectRenewalRequest = 0; ConnectRenewalDueSeconds = 0.0; ConnectRenewalFailures = 0; ConnectLapsedTicks = 0; ConnectRenewalProductUserId.Empty();
	KeepAliveProductUserId.Empty(); ConnectTicketDeadlineSeconds = 0.0; OwnLogin = FOwnConnectLogin(); PendingOwnLogin = FOwnConnectLogin();
	if (bNativeIdentitySubmitted && (LoginDelegateHandle.IsValid() || LogoutDelegateHandle.IsValid()))
		EEOSIdentity::FRetired::Hold(OperationIdentity, IdentityLease, GetOwningEOSInstanceName(), LogoutDelegateHandle.IsValid());
	if (OperationIdentity.IsValid())
	{
		OperationIdentity->ClearOnLoginCompleteDelegate_Handle(0, LoginDelegateHandle);
		OperationIdentity->ClearOnLogoutCompleteDelegate_Handle(0, LogoutDelegateHandle);
	}
	LoginDelegateHandle.Reset(); LogoutDelegateHandle.Reset(); IdentityLease.Reset(); OperationIdentity.Reset(); bNativeIdentitySubmitted = false; ConnectLease.Reset(); ConnectOperationIdentity.Reset(); ActiveSDKConnectRequest = 0; ConnectCallContext = 0; ActivePersistentAuthRequest = 0;
	CachedProductUserId.Empty(); bConnectedToGameServices = false;
	Super::Deinitialize();
}

// ── Epic Auth Login ──────────────────────────────────────────────────────────

bool UEEOSAuthSubsystem::Login(EEOSLoginType LoginType, const FString& Id, const FString& Token)
{
	FOnlineAccountCredentials Credentials;

	switch (LoginType)
	{
	case EEOSLoginType::Password:
		Credentials.Type = TEXT("password");
		Credentials.Id = Id;
		Credentials.Token = Token;
		break;
	case EEOSLoginType::ExchangeCode:
		Credentials.Type = TEXT("exchangecode");
		Credentials.Token = Token;
		break;
	case EEOSLoginType::PersistentAuth:
		Credentials.Type = TEXT("persistentauth");
		break;
	case EEOSLoginType::DeviceCode:
		// EOS_LCT_DeviceCode is "Not supported. Superseded by EOS_LCT_ExternalAuth."
		// (eos_auth_types.h) and "devicecode" does not exist in the engine's credential
		// parser (FUserManagerEOS ToEOS_ELoginCredentialType) — fail fast and clearly.
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::Login — DeviceCode login is not supported by this EOS SDK (superseded by ExternalAuth). Use LoginWithExternalAuth instead."));
		BroadcastLoginPreflightFailure(TEXT("DeviceCode login is not supported by this EOS SDK"));
		return false;
	case EEOSLoginType::Developer:
		{
			const UEEOSSettings* Settings = GetEOSSettings();
			Credentials.Type = TEXT("developer");
			Credentials.Id = Settings ? Settings->DevAuthToolAddress : TEXT("localhost:6547");
			Credentials.Token = Settings ? Settings->DevAuthCredentialName : TEXT("");
		}
		break;
	case EEOSLoginType::AccountPortal:
		Credentials.Type = TEXT("accountportal");
		break;
	case EEOSLoginType::ExternalAuth:
		// A bare "externalauth" (no ":<TokenType>" suffix) is rejected by the engine
		// (FUserManagerEOS::CallEOSAuthLogin: "External Auth Token Type not specified").
		// The token type cannot be derived from this signature — use the dedicated API.
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::Login — ExternalAuth requires the external token type. Call LoginWithExternalAuth(CredentialType, Token) instead."));
		BroadcastLoginPreflightFailure(TEXT("ExternalAuth requires a credential type — use LoginWithExternalAuth"));
		return false;
	}

	return PerformAuthLogin(Credentials, LoginType);
}

bool UEEOSAuthSubsystem::LoginWithExternalAuth(EEOSExternalCredentialType CredentialType, const FString& Token, const FString& ExternalAccountId)
{
	const FString TokenType = ExternalCredentialTypeToTokenTypeString(CredentialType);
	if (TokenType.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::LoginWithExternalAuth — Invalid external credential type (%d)"), static_cast<int32>(CredentialType));
		BroadcastLoginPreflightFailure(TEXT("Invalid external credential type"));
		return false;
	}

	if (Token.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::LoginWithExternalAuth — Token is empty (type=%s)"), *FEEOSNativeOperationLease::SafeField(TokenType));
		BroadcastLoginPreflightFailure(TEXT("External auth token is empty"));
		return false;
	}

	// The engine splits Credentials.Type on ':' and maps the suffix through
	// LexFromString(EOS_EExternalCredentialType&) — see FUserManagerEOS::CallEOSAuthLogin.
	FOnlineAccountCredentials Credentials;
	Credentials.Type = FString::Printf(TEXT("externalauth:%s"), *TokenType);
	Credentials.Id = ExternalAccountId; // Optional; if set, must match the token's account
	Credentials.Token = Token;

	return PerformAuthLogin(Credentials, EEOSLoginType::ExternalAuth);
}

void UEEOSAuthSubsystem::BroadcastLoginPreflightFailure(const FString& Error)
{
	// R1: never echo a failure on the shared OnLoginComplete while a legitimate login is
	// in flight — waiters could not tell the echo from the real completion.
	if (bShuttingDown || IdentityLease.IsValid() || LoginDelegateHandle.IsValid() || LogoutDelegateHandle.IsValid() || bConnectLoginInFlight)
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::Busy, TEXT("Preflight failed while an admitted identity mutation owns the shared completion route."));
		return;
	}
	OnLoginComplete.Broadcast(false, Error);
}

bool UEEOSAuthSubsystem::PerformAuthLogin(const FOnlineAccountCredentials& Credentials, EEOSLoginType LoginType)
{
	// In-progress guard FIRST (R1): a second Login while one is pending must not stack
	// another delegate registration, and it must NOT broadcast — a failure echo on the
	// shared OnLoginComplete would poison the in-flight login's waiters. Log + reject;
	// no delegate fires for this call.
	if (bShuttingDown || IdentityLease.IsValid() || LoginDelegateHandle.IsValid() || LogoutDelegateHandle.IsValid() || bConnectLoginInFlight)
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::Busy, TEXT("An identity operation is already pending."));
		return false;
	}

	// The engine rejects Login while logged in ("Already logged in") — guard here so the
	// rejection can't flip CurrentLoginStatus from LoggedIn to Failed. Log-only (R1).
	if (IsLoggedIn())
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::AlreadyLoggedIn, TEXT("Native identity is already logged in; healthy state preserved and no native login submitted."));
		return false;
	}

	// Pre-flight failures below broadcast: no login is in flight (guard above), so the
	// failure signal is unambiguous.
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("Login"));
		OnLoginComplete.Broadcast(false, TEXT("EOS is not available"));
		return false;
	}

	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr IdentityInterface = EOSSub->GetIdentityInterface();
	if (!IdentityInterface.IsValid())
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("Login"), TEXT("CapabilityUnavailable"));
		OnLoginComplete.Broadcast(false, TEXT("Identity interface not available"));
		return false;
	}

	if (!IdentityLease.TryAcquire(IdentityInterface.Get(), TEXT("Identity0"), this, TEXT("Login")))
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::Busy, TEXT("Another plugin identity operation is pending.")); return false;
	}
	OperationIdentity = IdentityInterface; NativeIdentityContext = CaptureEOSContext();
	const int64 Request = BeginOperation(TEXT("Login"), FString(), IdentityLease.GetRequestId());
	bIdentitySubmissionRejected = false; bNativeIdentitySubmitted = false;
	CurrentLoginStatus = EEOSLoginStatus::LoggingIn;
	UsedLoginType = LoginType;

	LoginDelegateHandle = IdentityInterface->AddOnLoginCompleteDelegate_Handle(0, FOnLoginCompleteDelegate::CreateUObject(this, &UEEOSAuthSubsystem::HandleLoginComplete));
	OnLoginStatusChanged.Broadcast(CurrentLoginStatus);
	if (bShuttingDown || IdentityLease.GetRequestId() != Request) return false;
	bNativeIdentitySubmitted = true;
	const bool bStarted = IdentityInterface->Login(0, Credentials);
	if (!bStarted && LoginDelegateHandle.IsValid() && IdentityLease.GetRequestId() == Request)
	{
		bIdentitySubmissionRejected = true;
		HandleLoginComplete(0, false, *FUniqueNetIdString::Create(FString(), NAME_None), TEXT("Native Login refused submission."));
	}
	if (!bStarted) return false;

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem::Login — Attempting login with type: %s"), *FEEOSNativeOperationLease::SafeField(Credentials.Type));
	return true;
}

bool UEEOSAuthSubsystem::PerformEngineAutoLogin()
{
	// Same guard order/contract as PerformAuthLogin (R1).
	if (LoginDelegateHandle.IsValid())
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}
	if (IsLoggedIn())
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::AlreadyLoggedIn, TEXT("Native identity is already logged in; healthy state preserved."));
		return false;
	}
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("LoginWithDefaults"));
		OnLoginComplete.Broadcast(false, TEXT("EOS is not available"));
		return false;
	}

	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr IdentityInterface = EOSSub->GetIdentityInterface();
	if (!IdentityInterface.IsValid())
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("LoginWithDefaults"), TEXT("CapabilityUnavailable"));
		OnLoginComplete.Broadcast(false, TEXT("Identity interface not available"));
		return false;
	}

	// Without bPreferPersistentAuth the engine's AutoLogin skips the persistent-auth branch
	// entirely — and in an EAS + EOS-platform configuration that leaves it with no valid branch
	// at all, so it refuses without ever firing a completion. Warn precisely instead of leaving
	// the caller to decode "No valid configuration for AutoLogin".
	if (!UEOSSettings::GetSettings().bPreferPersistentAuth)
	{
		UE_LOG(LogExtendedEOS, Warning,
			TEXT("EEOSAuthSubsystem: bPreferPersistentAuth is false in [/Script/OnlineSubsystemEOS.EOSSettings] — ")
			TEXT("silent re-login is disabled and AutoLogin may refuse outright. Set bPreferPersistentAuth=true in DefaultEngine.ini."));
	}

	if (!IdentityLease.TryAcquire(IdentityInterface.Get(), TEXT("Identity0"), this, TEXT("Login")))
	{
		RejectOperation(TEXT("Login"), EEOSOperationCode::Busy, TEXT("Another plugin identity operation is pending.")); return false;
	}
	OperationIdentity = IdentityInterface; NativeIdentityContext = CaptureEOSContext();
	const int64 Request = BeginOperation(TEXT("Login"), FString(), IdentityLease.GetRequestId());
	bIdentitySubmissionRejected = false; bNativeIdentitySubmitted = false;
	CurrentLoginStatus = EEOSLoginStatus::LoggingIn;
	// First attempt of the engine chain; it may fall back to Account Portal internally.
	UsedLoginType = EEOSLoginType::PersistentAuth;

	LoginDelegateHandle = IdentityInterface->AddOnLoginCompleteDelegate_Handle(0, FOnLoginCompleteDelegate::CreateUObject(this, &UEEOSAuthSubsystem::HandleLoginComplete));
	OnLoginStatusChanged.Broadcast(CurrentLoginStatus);
	if (bShuttingDown || IdentityLease.GetRequestId() != Request) return false;

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem::LoginWithDefaults — Auto-login (persistent auth first, Account Portal fallback)"));

	bNativeIdentitySubmitted = true;
	const bool bStarted = IdentityInterface->AutoLogin(0);
	if (!bStarted && LoginDelegateHandle.IsValid() && IdentityLease.GetRequestId() == Request)
	{
		bIdentitySubmissionRejected = true;
		HandleLoginComplete(0, false, *FUniqueNetIdString::Create(FString(), NAME_None), TEXT("AutoLogin refused; inspect native EOS configuration."));
	}
	return bStarted;
}

FString UEEOSAuthSubsystem::ExternalCredentialTypeToTokenTypeString(EEOSExternalCredentialType CredentialType)
{
	// These strings must match the EOSShared LexFromString(EOS_EExternalCredentialType&)
	// names (EOSShared.cpp) — anything else fails the engine's suffix parse.
	switch (CredentialType)
	{
	case EEOSExternalCredentialType::Steam:    return TEXT("SteamSessionTicket");
	case EEOSExternalCredentialType::PSN:      return TEXT("PSNIdToken");
	case EEOSExternalCredentialType::XboxLive: return TEXT("XBLXSTSToken");
	case EEOSExternalCredentialType::Nintendo: return TEXT("NintendoIdToken");
	case EEOSExternalCredentialType::Discord:  return TEXT("DiscordAccessToken");
	case EEOSExternalCredentialType::OpenID:   return TEXT("OpenIdAccessToken");
	case EEOSExternalCredentialType::Apple:    return TEXT("AppleIdToken");
	case EEOSExternalCredentialType::Google:   return TEXT("GoogleIdToken");
	case EEOSExternalCredentialType::None:
	default:
		return FString();
	}
}

bool UEEOSAuthSubsystem::LoginWithDefaults()
{
	const UEEOSSettings* Settings = GetEOSSettings();
	if (Settings)
	{
		// AccountPortal and PersistentAuth are the two halves of the SDK's standalone auto-login
		// sequence (eos_auth_types.h: persistent token first, manual prompt as fallback), so both
		// route through the engine's AutoLogin — that is what actually consumes the keychain
		// token. Calling Login(AccountPortal) directly would prompt the browser on every launch.
		// Other types (Developer, ExternalAuth, Password, ExchangeCode) stay explicit.
		if (Settings->DefaultLoginType == EEOSLoginType::AccountPortal ||
			Settings->DefaultLoginType == EEOSLoginType::PersistentAuth)
		{
			return PerformEngineAutoLogin();
		}
		return Login(Settings->DefaultLoginType);
	}

	FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("LoginWithDefaults"), TEXT("CapabilityUnavailable"));
	BroadcastLoginPreflightFailure(TEXT("EOS Settings not available"));
	return false;
}

bool UEEOSAuthSubsystem::Logout()
{
	// In-progress guard FIRST (R1): don't stack a second delegate registration and don't
	// broadcast for the rejected duplicate. The pending logout's completion is the single
	// OnLogoutComplete broadcast for both calls (the delegate has no failure payload to
	// report a per-call rejection with).
	if (bShuttingDown || IdentityLease.IsValid() || LoginDelegateHandle.IsValid() || LogoutDelegateHandle.IsValid() || bConnectLoginInFlight)
	{
		RejectOperation(TEXT("Logout"), EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}

	// The engine has nothing to log out for a player who signed in with ConnectLogin alone.
	if (!OwnLogin.ProductUserId.IsEmpty() && !IsLoggedIn() && !bPendingPersistentAuthDeleteViaLogout)
	{
		BeginOperation(TEXT("Logout"));
		CurrentLoginStatus = EEOSLoginStatus::NotLoggedIn;
		EndOwnConnectLogin();
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Logged out of EOS Connect"));
		const auto Outcome = CompleteOperation(TEXT("Logout"), true, EEOSOperationCode::Succeeded, TEXT("Logged out of EOS Connect."));
		FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
		OnLoginStatusChanged.Broadcast(CurrentLoginStatus); OnLogoutComplete.Broadcast(); OnOperationCompleted.Broadcast(Outcome);
		PublishSessionIfChanged();
		return true;
	}

	// Pre-flight failures below broadcast: no logout is in flight (guard above).
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("Logout"));
		OnLogoutComplete.Broadcast();
		return false;
	}

	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr IdentityInterface = EOSSub->GetIdentityInterface();
	if (!IdentityInterface.IsValid())
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("Logout"), TEXT("CapabilityUnavailable"));
		OnLogoutComplete.Broadcast();
		return false;
	}

	if (!IdentityLease.TryAcquire(IdentityInterface.Get(), TEXT("Identity0"), this, TEXT("Logout")))
	{
		RejectOperation(TEXT("Logout"), EEOSOperationCode::Busy, TEXT("Another plugin identity operation is pending.")); return false;
	}
	OperationIdentity = IdentityInterface; NativeIdentityContext = CaptureEOSContext();
	const int64 Request = BeginOperation(TEXT("Logout"), FString(), IdentityLease.GetRequestId());
	bIdentitySubmissionRejected = false;
	LogoutDelegateHandle = IdentityInterface->AddOnLogoutCompleteDelegate_Handle(0, FOnLogoutCompleteDelegate::CreateUObject(this, &UEEOSAuthSubsystem::HandleLogoutComplete));
	bNativeIdentitySubmitted = true;
	const bool bStarted = IdentityInterface->Logout(0);
	if (!bStarted && LogoutDelegateHandle.IsValid() && IdentityLease.GetRequestId() == Request)
	{
		bIdentitySubmissionRejected = true;
		HandleLogoutComplete(0, false);
	}
	if (!bStarted) return false;

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem::Logout — Logging out..."));
	return true;
}

bool UEEOSAuthSubsystem::RefreshAuthToken()
{
	// There is no usable in-process refresh primitive:
	// - The EOS SDK auto-refreshes the Epic auth token internally while logged in.
	// - EOS_LCT_RefreshToken (eos_auth_types.h) only exists for handing a token to another
	//   local process (custom launcher flows), and the engine's credential parser
	//   (FUserManagerEOS ToEOS_ELoginCredentialType) does not accept it anyway.
	// - Login-while-logged-in is rejected by the engine ("Already logged in").
	// So report the CURRENT cached token and never touch login state.
	if (!IsLoggedIn())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::RefreshAuthToken — Not logged in"));
		OnAuthTokenRefreshed.Broadcast(false, TEXT(""));
		return false;
	}

	const FString Token = GetAuthToken();
	if (Token.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::RefreshAuthToken — Logged in but no auth token is available"));
		OnAuthTokenRefreshed.Broadcast(false, TEXT(""));
		return false;
	}

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem::RefreshAuthToken — Returning current auth token (the SDK refreshes it internally)"));
	OnAuthTokenRefreshed.Broadcast(true, Token);
	return true;
}

bool UEEOSAuthSubsystem::DeletePersistentAuth()
{
	// In-progress guard FIRST (R1): the logged-in path routes through Logout, so a
	// pending logout means this call cannot start. Log + reject; no delegate fires for
	// this call.
	if (bShuttingDown || IdentityLease.IsValid() || LoginDelegateHandle.IsValid() || LogoutDelegateHandle.IsValid() || bConnectLoginInFlight)
	{
		RejectOperation(TEXT("DeletePersistentAuth"), EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}

	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("DeletePersistentAuth"));
		OnPersistentAuthDeleted.Broadcast(false);
		return false;
	}

	// Logged-in path: route through Logout as before. The engine's logout path deletes
	// the persistent credentials itself (FUserManagerEOS::CallEOSAuthLogout →
	// EOS_Auth_DeletePersistentAuth), so a normal logout both clears 'remember me' and —
	// via HandleLogoutComplete — updates CurrentLoginStatus/bConnectedToGameServices and
	// broadcasts OnLogoutComplete/OnLoginStatusChanged exactly like Logout(), then
	// follows up with OnPersistentAuthDeleted.
	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr IdentityInterface = EOSSub ? EOSSub->GetIdentityInterface() : nullptr;
	if (IdentityInterface.IsValid() && IdentityInterface->GetUniquePlayerId(0).IsValid())
	{
		bPendingPersistentAuthDeleteViaLogout = true;
		const bool bStarted = Logout();
		if (!bStarted && bPendingPersistentAuthDeleteViaLogout) bPendingPersistentAuthDeleteViaLogout = false;
		return bStarted;
	}

	// Sessionless path (the primary use case — clearing 'remember me' from a login
	// screen): the engine's logout route needs a live session and would delete nothing.
	// Do what the engine itself does in sessionless contexts: call
	// EOS_Auth_DeletePersistentAuth directly on the platform handle.
#if WITH_EOS_SDK
	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("DeletePersistentAuth"), TEXT("CapabilityUnavailable"));
		OnPersistentAuthDeleted.Broadcast(false);
		return false;
	}

	EOS_HAuth AuthHandle = EOS_Platform_GetAuthInterface(PlatformHandle);
	if (!AuthHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("DeletePersistentAuth"), TEXT("CapabilityUnavailable"));
		OnPersistentAuthDeleted.Broadcast(false);
		return false;
	}

	EOS_Auth_DeletePersistentAuthOptions Options = {};
	Options.ApiVersion = EOS_AUTH_DELETEPERSISTENTAUTH_API_LATEST;
	// RefreshToken is Console-only (the caller manages token storage there); on Desktop
	// and Mobile it must be NULL (eos_auth_types.h, EOS_Auth_DeletePersistentAuthOptions).
	Options.RefreshToken = nullptr;

	const auto PlatformOwner = GetOwningEOSPlatform();
	if (!PlatformOwner.IsValid() || !IdentityInterface.IsValid())
	{
		RejectOperation(TEXT("DeletePersistentAuth"), EEOSOperationCode::UnsupportedCapability, TEXT("An owning platform and identity interface are required."));
		OnPersistentAuthDeleted.Broadcast(false); return false;
	}
	if (!IdentityLease.TryAcquire(IdentityInterface.Get(), TEXT("Identity0"), this, TEXT("DeletePersistentAuth")))
	{
		RejectOperation(TEXT("DeletePersistentAuth"), EEOSOperationCode::Busy, TEXT("Another plugin identity operation is pending.")); return false;
	}
	OperationIdentity = IdentityInterface; NativeIdentityContext = CaptureEOSContext();
	ActivePersistentAuthRequest = BeginOperation(TEXT("DeletePersistentAuth"), FString(), IdentityLease.GetRequestId());
	struct FDeletePersistentAuthContext
	{
		TWeakObjectPtr<UEEOSAuthSubsystem> Self;
		TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform;
		FEEOSNativeOperationLease Lease;
		IOnlineIdentityPtr Identity;
		int64 RequestId;
		FEEOSRequestContext Context;
	};
	EOS_Auth_DeletePersistentAuth(AuthHandle, &Options,
		new FDeletePersistentAuthContext{this, PlatformOwner, IdentityLease, IdentityInterface, ActivePersistentAuthRequest, CaptureEOSContext()},
		[](const EOS_Auth_DeletePersistentAuthCallbackInfo* Data)
		{
			if (!Data || !Data->ClientData || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FDeletePersistentAuthContext> Ctx(static_cast<FDeletePersistentAuthContext*>(Data->ClientData));
			const bool bSuccess = Data->ResultCode == EOS_EResult::EOS_Success;
			AsyncTask(ENamedThreads::GameThread, [Weak = Ctx->Self, Platform = MoveTemp(Ctx->Platform), NativeLease = MoveTemp(Ctx->Lease),
				Identity = MoveTemp(Ctx->Identity), Request = Ctx->RequestId, Context = Ctx->Context, bSuccess, SDKResult = FString(ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)))]() mutable
			{
				UEEOSAuthSubsystem* Self = Weak.Get();
				if (!Self || Self->bShuttingDown || Self->ActivePersistentAuthRequest != Request) return;
				const bool bCurrent = Self->IsEOSContextCurrent(Context);
				Self->ActivePersistentAuthRequest = 0; Self->IdentityLease.Reset(); Self->OperationIdentity.Reset();
				NativeLease.Reset(); Identity.Reset();
				const auto Outcome = Self->CompleteOperation(TEXT("DeletePersistentAuth"), bSuccess && bCurrent, !bCurrent ? EEOSOperationCode::Canceled : bSuccess ? EEOSOperationCode::Succeeded : EEOSOperationCode::NativeFailure,
					!bCurrent ? TEXT("Original identity/platform retired.") : bSuccess ? TEXT("Persistent auth credentials deleted.") : TEXT("Persistent auth deletion failed."), FString(), FString(), EEOSResultSource::SDKCallback, SDKResult);
				FEEOSOutcomeDispatchScope Dispatch(Self, Outcome);
				Self->OnPersistentAuthDeleted.Broadcast(bSuccess && bCurrent); Self->OnOperationCompleted.Broadcast(Outcome);
			});
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem::DeletePersistentAuth — No logged-in user, deleting persistent auth credentials directly via EOS_Auth_DeletePersistentAuth"));
	return true;
#else
	FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("DeletePersistentAuth"), TEXT("CapabilityUnavailable"));
	OnPersistentAuthDeleted.Broadcast(false);
	return false;
#endif
}

// ── EOS Connect Login (Game Services) ────────────────────────────────────────

bool UEEOSAuthSubsystem::AdmitConnectLogin()
{
	if (ConnectLease.IsValid()) return true;
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const auto Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	if (!Identity.IsValid() || !ConnectLease.TryAcquire(Identity.Get(), TEXT("Identity0"), this, TEXT("ConnectLogin")))
	{
		RejectOperation(TEXT("ConnectLogin"), EEOSOperationCode::Busy, TEXT("Another plugin identity operation is pending.")); return false;
	}
	ConnectOperationIdentity = Identity;
	ActiveSDKConnectRequest = BeginOperation(TEXT("ConnectLogin"), FString(), ConnectLease.GetRequestId());
	SDKConnectContext = CaptureEOSContext();
	ConnectCallContext = EFCallContext::GetActive();
	return true;
}

bool UEEOSAuthSubsystem::FailConnectLogin(const FString& Error)
{
	if (ActiveSDKConnectRequest) SetConnectLoginResult(false, FString(), Error, ActiveSDKConnectRequest);
	else OnConnectLoginComplete.Broadcast(false, FString(), Error);
	return false;
}

bool UEEOSAuthSubsystem::ConnectLogin(EEOSConnectLoginType LoginType, const FString& Token, const FString& DisplayName)
{
#if WITH_EOS_SDK
	return PerformConnectLogin(LoginType, Token, DisplayName);
#else
	FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("ConnectLogin"), TEXT("CapabilityUnavailable"));
	OnConnectLoginComplete.Broadcast(false, TEXT(""), TEXT("EOS SDK not available"));
	return false;
#endif
}

bool UEEOSAuthSubsystem::ConnectLoginWithDeviceId(const FString& DisplayName)
{
#if WITH_EOS_SDK
	// In-flight guard FIRST (R1/m8): the create→login chain counts as a Connect login in
	// flight. Log + reject; no delegate fires for this call.
	if (bShuttingDown || bConnectLoginInFlight || IdentityLease.IsValid())
	{
		RejectOperation(TEXT("ConnectLogin"), EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}

	const IEOSPlatformHandlePtr PlatformOwner = GetOwningEOSPlatform();
	if (!PlatformOwner.IsValid())
	{
		return FailConnectLogin(TEXT("Owning EOS platform is unavailable."));
	}
	const EOS_HPlatform PlatformHandle = *PlatformOwner;
	EOS_HConnect ConnectHandle = EOS_Platform_GetConnectInterface(PlatformHandle);
	if (!ConnectHandle)
	{
		return FailConnectLogin(TEXT("Connect interface not available"));
	}

	// First, create the device ID (idempotent — succeeds or returns DuplicateNotAllowed)
	EOS_Connect_CreateDeviceIdOptions CreateOpts = {};
	CreateOpts.ApiVersion = EOS_CONNECT_CREATEDEVICEID_API_LATEST;
	const FTCHARToUTF8 DeviceModelUtf8(*GetDeviceModelForEOS());
	CreateOpts.DeviceModel = DeviceModelUtf8.Get();

	if (!AdmitConnectLogin()) return false;
	struct FDeviceIdContext
	{
		TWeakObjectPtr<UEEOSAuthSubsystem> Self;
		FString DisplayName;
		IEOSPlatformHandlePtr Platform;
		FEEOSNativeOperationLease Lease;
		int64 RequestId;
		IOnlineIdentityPtr Identity;
	};
	// EOS refuses a Device ID login without a name.
	FDeviceIdContext* Ctx = new FDeviceIdContext{this, DisplayName.IsEmpty() ? FString(TEXT("Player")) : DisplayName, PlatformOwner, ConnectLease, ActiveSDKConnectRequest, ConnectOperationIdentity};

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Creating DeviceId..."));


	// Use a static EOS_CALL wrapper function for the callback
	struct FDeviceIdCallbackWrapper
	{
		static void EOS_CALL Callback(const EOS_Connect_CreateDeviceIdCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FDeviceIdContext> C(static_cast<FDeviceIdContext*>(Data->ClientData));
			if (!C.IsValid()) return;
			if (!C->Self.IsValid() || !C->Self->IsConnectRequestCurrent(C->RequestId)) return; // Subsystem destroyed while in flight — context freed by TUniquePtr

			if (Data->ResultCode == EOS_EResult::EOS_Success ||
				Data->ResultCode == EOS_EResult::EOS_DuplicateNotAllowed)
			{
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: DeviceId ready, performing Connect login..."));

				AsyncTask(ENamedThreads::GameThread, [WeakSelf = C->Self, DisplayName = C->DisplayName, Request = C->RequestId, Lease = C->Lease, Platform = C->Platform, Identity = C->Identity]()
				{
					if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
					{
						// Hand the in-flight slot from the device-id phase to the login
						// phase: clear the flag so PerformConnectLogin's own guard doesn't
						// reject our chain (it re-arms the flag when it issues the login).
						Self->bConnectLoginInFlight = false;
						Self->PerformConnectLogin(EEOSConnectLoginType::DeviceId, TEXT(""), DisplayName);
					}
				});
			}
			else
			{
				FString ErrorMsg = FString::Printf(TEXT("CreateDeviceId failed: %hs"), EOS_EResult_ToString(Data->ResultCode));
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: %s"), *FEEOSNativeOperationLease::SafeField(ErrorMsg));

				AsyncTask(ENamedThreads::GameThread, [WeakSelf = C->Self, ErrorMsg, Request = C->RequestId, Lease = C->Lease, Platform = C->Platform, Identity = C->Identity]() mutable
				{
					if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
					{
						Lease.Reset();
						Self->SetConnectLoginResult(false, TEXT(""), ErrorMsg, Request);
					}
				});
			}
		}
	};

	// Arm the in-flight guard for the whole chain: it is released either by
	// SetConnectLoginResult (all failure/completion paths funnel there) or handed to
	// PerformConnectLogin on the success continuation above.
	bConnectLoginInFlight = true;

	EOS_Connect_CreateDeviceId(ConnectHandle, &CreateOpts, Ctx, &FDeviceIdCallbackWrapper::Callback);
	return true;
#else
	OnConnectLoginComplete.Broadcast(false, TEXT(""), TEXT("EOS SDK not available"));
	return false;
#endif
}

bool UEEOSAuthSubsystem::ConnectLoginWithDefaults()
{
	const UEEOSSettings* Settings = GetEOSSettings();
	if (!Settings)
	{
		// R1: only broadcast the pre-flight failure when no Connect login is in flight.
		if (bConnectLoginInFlight)
		{
			FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("ConnectLogin"), TEXT("CapabilityUnavailable"));
			return false;
		}
		OnConnectLoginComplete.Broadcast(false, TEXT(""), TEXT("Settings not available"));
		return false;
	}

	if (Settings->DefaultConnectLoginType == EEOSConnectLoginType::DeviceId)
	{
		return ConnectLoginWithDeviceId(TEXT("Player"));
	}

	// Epic can piggyback on an active Auth login — use the Epic auth token if we have one.
	if (Settings->DefaultConnectLoginType == EEOSConnectLoginType::Epic && IsLoggedIn())
	{
		const FString EpicToken = GetAuthToken();
		if (!EpicToken.IsEmpty())
		{
			return ConnectLogin(EEOSConnectLoginType::Epic, EpicToken);
		}
	}

#if WITH_EOS_SDK
	// The platform the game runs on hands out its own ticket, the one the engine's login uses.
	if (FEEOSPlatformTicket Ticket; FEEOSPlatformTicket::Find(Ticket) && Ticket.IsFor(Settings->DefaultConnectLoginType))
	{
		return ConnectLoginWithPlatformTicket(Ticket);
	}
#endif

	// Any other type needs a token that only the game can get. Issuing a token-less EOS_Connect_Login would just fail
	// at the SDK — fail fast with a clear config error instead.
	const FString TypeName = StaticEnum<EEOSConnectLoginType>()->GetNameStringByValue(static_cast<int64>(Settings->DefaultConnectLoginType));
	const FString ErrorMsg = Settings->DefaultConnectLoginType == EEOSConnectLoginType::Epic
		? FString(TEXT("Default Connect Login Type is Epic, and no Epic account is signed in. Call LoginWithDefaults first, or choose another type."))
		: FString::Printf(TEXT("Default Connect Login Type is %s, and the game is not running on that platform's online subsystem. Call ConnectLogin with a token from the platform, or choose Device ID."), *TypeName);
	UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem::ConnectLoginWithDefaults — %s"), *ErrorMsg);
	// R1: only broadcast the pre-flight failure when no Connect login is in flight.
	if (!bConnectLoginInFlight)
	{
		OnConnectLoginComplete.Broadcast(false, TEXT(""), ErrorMsg);
	}
	return false;
}

#if WITH_EOS_SDK

// ── Static EOS_CALL callbacks for Connect ────────────────────────────────────

struct FConnectLoginContext
{
	TWeakObjectPtr<UEEOSAuthSubsystem> Self;
	bool bAutoCreateUser;
	IEOSPlatformHandlePtr Platform;
	FEEOSNativeOperationLease Lease;
	int64 RequestId;
	IOnlineIdentityPtr Identity;
	FString SDKResult;
};

static void EOS_CALL OnConnectCreateUserComplete(const EOS_Connect_CreateUserCallbackInfo* Data)
{
	if (!Data || !Data->ClientData) return;
	if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
	TUniquePtr<FConnectLoginContext> Ctx(static_cast<FConnectLoginContext*>(Data->ClientData));
	if (!Ctx->Self.IsValid() || !Ctx->Self->IsConnectRequestCurrent(Ctx->RequestId)) return; // Subsystem destroyed while in flight — context freed by TUniquePtr

	Ctx->SDKResult = ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode));
	if (Data->ResultCode == EOS_EResult::EOS_Success)
	{
		char PuidBuf[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t PuidLen = sizeof(PuidBuf);
		EOS_ProductUserId_ToString(Data->LocalUserId, PuidBuf, &PuidLen);
		FString ProductUserId(UTF8_TO_TCHAR(PuidBuf));

		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: CreateUser succeeded — ProductUserId: %s"), *FEEOSNativeOperationLease::SafeField(ProductUserId));

		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Ctx->Self, ProductUserId, Request = Ctx->RequestId, SDKResult = Ctx->SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
			{
				Self->SetConnectLoginResult(true, ProductUserId, TEXT(""), Request, SDKResult);
			}
		});
	}
	else
	{
		FString ErrorMsg = FString::Printf(TEXT("CreateUser failed: %hs"), EOS_EResult_ToString(Data->ResultCode));
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: %s"), *FEEOSNativeOperationLease::SafeField(ErrorMsg));

		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Ctx->Self, ErrorMsg, Request = Ctx->RequestId, SDKResult = Ctx->SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
			{
				Self->SetConnectLoginResult(false, TEXT(""), ErrorMsg, Request, SDKResult);
			}
		});
	}
}

static void EOS_CALL OnConnectLoginCallbackStatic(const EOS_Connect_LoginCallbackInfo* Data)
{
	if (!Data || !Data->ClientData) return;
	if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
	TUniquePtr<FConnectLoginContext> Ctx(static_cast<FConnectLoginContext*>(Data->ClientData));
	if (!Ctx->Self.IsValid() || !Ctx->Self->IsConnectRequestCurrent(Ctx->RequestId)) return; // Subsystem destroyed while in flight — context freed by TUniquePtr

	Ctx->SDKResult = ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode));
	if (Data->ResultCode == EOS_EResult::EOS_Success)
	{
		// Login succeeded — extract ProductUserId
		char PuidBuf[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t PuidLen = sizeof(PuidBuf);
		EOS_ProductUserId_ToString(Data->LocalUserId, PuidBuf, &PuidLen);
		FString ProductUserId(UTF8_TO_TCHAR(PuidBuf));

		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Connect login succeeded — ProductUserId: %s"), *FEEOSNativeOperationLease::SafeField(ProductUserId));

		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Ctx->Self, ProductUserId, Request = Ctx->RequestId, SDKResult = Ctx->SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
			{
				Self->SetConnectLoginResult(true, ProductUserId, TEXT(""), Request, SDKResult);
			}
		});
	}
	else if (Data->ResultCode == EOS_EResult::EOS_InvalidUser && Ctx->bAutoCreateUser && Data->ContinuanceToken)
	{
		// First-time user — create a new ProductUser
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Connect login returned InvalidUser, creating new ProductUser..."));

		const EOS_HConnect Connect = Ctx->Platform.IsValid() ? EOS_Platform_GetConnectInterface(*Ctx->Platform) : nullptr;
		if (Connect)
		{
			EOS_Connect_CreateUserOptions Options = {};
			Options.ApiVersion = EOS_CONNECT_CREATEUSER_API_LATEST; Options.ContinuanceToken = Data->ContinuanceToken;
			EOS_Connect_CreateUser(Connect, &Options, Ctx.Release(), &OnConnectCreateUserComplete);
			return;
		}
		// Fallback if we can't get the handle
		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Ctx->Self, Request = Ctx->RequestId, SDKResult = Ctx->SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
			{
				Self->SetConnectLoginResult(false, TEXT(""), TEXT("Failed to create user — Connect interface unavailable"), Request, SDKResult);
			}
		});
	}
	else if (Data->ResultCode == EOS_EResult::EOS_InvalidUser && !Ctx->bAutoCreateUser && Data->ContinuanceToken)
	{
		// Auto-create is disabled: hand the ContinuanceToken to the Connect subsystem so the
		// game can decide to LinkAccount (StoreContinuanceToken broadcasts OnInvalidUserDetected),
		// and report this login attempt as failed. The token is single-use and short-lived —
		// consume it promptly, never cache it across sessions.
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Connect login returned InvalidUser and auto-create is disabled — storing ContinuanceToken for LinkAccount"));

		EOS_ContinuanceToken ContinuanceToken = Data->ContinuanceToken;
		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Ctx->Self, ContinuanceToken, Request = Ctx->RequestId, SDKResult = Ctx->SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
			{
				if (UGameInstance* GameInstance = Self->GetGameInstance())
				{
					if (UEEOSConnectSubsystem* ConnectSubsystem = GameInstance->GetSubsystem<UEEOSConnectSubsystem>())
					{
						// The login is over, so a listener of OnInvalidUserDetected can call LinkAccount right away.
						Self->ReleaseConnectIdentity();
						ConnectSubsystem->StoreContinuanceToken(ContinuanceToken);
					}
				}
				Self->SetConnectLoginResult(false, TEXT(""),
					TEXT("Connect login returned EOS_InvalidUser — no product user exists for these credentials. A ContinuanceToken was stored: call LinkAccount to link an existing user, or enable bAutoCreateProductUser."), Request, SDKResult);
			}
		});
	}
	else
	{
		FString ErrorMsg = FString::Printf(TEXT("Connect login failed: %hs"), EOS_EResult_ToString(Data->ResultCode));
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: %s"), *FEEOSNativeOperationLease::SafeField(ErrorMsg));

		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Ctx->Self, ErrorMsg, Request = Ctx->RequestId, SDKResult = Ctx->SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get(); Self && Self->IsConnectRequestCurrent(Request))
			{
				Self->SetConnectLoginResult(false, TEXT(""), ErrorMsg, Request, SDKResult);
			}
		});
	}
}

static EOS_EExternalCredentialType ToCredentialType(EEOSConnectLoginType LoginType)
{
	switch (LoginType)
	{
	case EEOSConnectLoginType::Steam:    return EOS_EExternalCredentialType::EOS_ECT_STEAM_SESSION_TICKET;
	case EEOSConnectLoginType::PSN:      return EOS_EExternalCredentialType::EOS_ECT_PSN_ID_TOKEN;
	case EEOSConnectLoginType::XboxLive: return EOS_EExternalCredentialType::EOS_ECT_XBL_XSTS_TOKEN;
	case EEOSConnectLoginType::Nintendo: return EOS_EExternalCredentialType::EOS_ECT_NINTENDO_ID_TOKEN;
	case EEOSConnectLoginType::Discord:  return EOS_EExternalCredentialType::EOS_ECT_DISCORD_ACCESS_TOKEN;
	case EEOSConnectLoginType::DeviceId: return EOS_EExternalCredentialType::EOS_ECT_DEVICEID_ACCESS_TOKEN;
	case EEOSConnectLoginType::OpenID:   return EOS_EExternalCredentialType::EOS_ECT_OPENID_ACCESS_TOKEN;
	case EEOSConnectLoginType::Apple:    return EOS_EExternalCredentialType::EOS_ECT_APPLE_ID_TOKEN;
	case EEOSConnectLoginType::Google:   return EOS_EExternalCredentialType::EOS_ECT_GOOGLE_ID_TOKEN;
	case EEOSConnectLoginType::Epic:
	default:                             return EOS_EExternalCredentialType::EOS_ECT_EPIC;
	}
}

bool UEEOSAuthSubsystem::ConnectLoginWithPlatformTicket(const FEEOSPlatformTicket& Ticket)
{
	if (bShuttingDown || bConnectLoginInFlight || IdentityLease.IsValid())
	{
		RejectOperation(TEXT("ConnectLogin"), EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}
	if (!GetOwningEOSPlatform().IsValid()) return FailConnectLogin(TEXT("Owning EOS platform is unavailable."));
	if (!AdmitConnectLogin()) return false;

	// Fetching the ticket is the first step of the login and holds its in-flight slot.
	bConnectLoginInFlight = true;
	constexpr double TicketTimeoutSeconds = 30.0;
	ConnectTicketDeadlineSeconds = FPlatformTime::Seconds() + TicketTimeoutSeconds;
	// The platform's identity keeps the callback: a reference to that identity in there would keep both alive.
	FEEOSPlatformTicket Sent = Ticket; Sent.Identity.Reset();
	Ticket.Request(this, [this, Sent, DisplayName = Ticket.Identity->GetPlayerNickname(0), Request = ActiveSDKConnectRequest](const FString& Token)
	{
		if (!IsConnectRequestCurrent(Request) || ConnectTicketDeadlineSeconds <= 0.0) return;
		ConnectTicketDeadlineSeconds = 0.0;
		if (Token.IsEmpty())
		{
			FailConnectLogin(TEXT("The platform gave no login ticket."));
			return;
		}
		// Hand the slot to the login itself, which takes it again.
		bConnectLoginInFlight = false;
		PerformConnectLogin(Sent.LoginType.GetValue(), Token, DisplayName, &Sent);
	});
	return true;
}

bool UEEOSAuthSubsystem::PerformConnectLogin(EEOSConnectLoginType LoginType, const FString& Token, const FString& DisplayName, const FEEOSPlatformTicket* Ticket)
{
	// In-flight guard FIRST (R1/m8): a second raw Connect login while one is pending
	// would double-connect and last-writer-win CachedProductUserId. Log + reject; no
	// delegate fires for this call.
	if (bShuttingDown || bConnectLoginInFlight || IdentityLease.IsValid())
	{
		RejectOperation(TEXT("ConnectLogin"), EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}

	// Pre-flight failures below broadcast: no Connect login is in flight (guard above).
	const IEOSPlatformHandlePtr PlatformOwner = GetOwningEOSPlatform();
	if (!PlatformOwner.IsValid())
	{
		return FailConnectLogin(TEXT("Owning EOS platform is unavailable."));
	}
	const EOS_HPlatform PlatformHandle = *PlatformOwner;
	EOS_HConnect ConnectHandle = EOS_Platform_GetConnectInterface(PlatformHandle);
	if (!ConnectHandle)
	{
		return FailConnectLogin(TEXT("Connect interface not available"));
	}

	// EOS wants the player's name with DeviceId, Apple, Google and Nintendo logins.
	const bool bNeedsUserInfo = LoginType == EEOSConnectLoginType::DeviceId || LoginType == EEOSConnectLoginType::Apple ||
		LoginType == EEOSConnectLoginType::Google || LoginType == EEOSConnectLoginType::Nintendo;
	const FEEOSConnectLoginOptions LoginOptions(Ticket ? Ticket->Credential : ToCredentialType(LoginType), Token, bNeedsUserInfo ? &DisplayName : nullptr);

	// Check if auto-create is enabled
	const UEEOSSettings* Settings = GetEOSSettings();
	bool bAutoCreate = Settings ? Settings->bAutoCreateProductUser : true;

	if (!AdmitConnectLogin()) return false;
	FConnectLoginContext* Ctx = new FConnectLoginContext{this, bAutoCreate, PlatformOwner, ConnectLease, ActiveSDKConnectRequest, ConnectOperationIdentity, FString()};

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Performing EOS Connect login (type=%d)..."), (int32)LoginType);

	// Arm the in-flight guard — every completion path (login success/failure, the
	// CreateUser chain, the ContinuanceToken hand-off) funnels through
	// SetConnectLoginResult, which releases it before broadcasting.
	bConnectLoginInFlight = true;
	PendingOwnLogin.Type = LoginType; PendingOwnLogin.DisplayName = DisplayName;

	EOS_Connect_Login(ConnectHandle, LoginOptions.Get(), Ctx, &OnConnectLoginCallbackStatic);
	return true;
}

#endif // WITH_EOS_SDK

// ── SetConnectLoginResult ────────────────────────────────────────────────────

void UEEOSAuthSubsystem::SetConnectLoginResult(bool bSuccess, const FString& ProductUserId, const FString& Error, int64 RequestId, const FString& SDKResult)
{
	if (bShuttingDown || (RequestId && RequestId != ActiveSDKConnectRequest)) return;
	// Every completion path (device-id chain, CreateUser, continuance token) lands here on a later
	// tick: report under the call context of the caller that started the login (see EFCallContext).
	const int64 CallContext = ActiveSDKConnectRequest ? ConnectCallContext : EFCallContext::GetActive();
	bConnectLoginInFlight = false; ConnectTicketDeadlineSeconds = 0.0; ActiveSDKConnectRequest = 0; ConnectCallContext = 0; ConnectLease.Reset(); ConnectOperationIdentity.Reset();
	const bool bConnected = bSuccess && !ProductUserId.IsEmpty();
	if (bConnected)
	{
		const FString NativeProductUserId = GetNativeProductUserId();
		if (ProductUserId != NativeProductUserId)
		{
			// Not the engine's player, so this service has to remember and renew the login itself.
			OwnLogin = PendingOwnLogin; OwnLogin.ProductUserId = ProductUserId;
		}
		if (NativeProductUserId.IsEmpty() || ProductUserId == NativeProductUserId)
		{
			CachedProductUserId = ProductUserId; bConnectedToGameServices = true;
			SetOwnConnectLogin(NativeProductUserId.IsEmpty() ? ProductUserId : FString());
		}
	}
	else
	{
		// A failed attempt does not end the login that was there before.
		RefreshConnectState();
	}
	PendingOwnLogin = FOwnConnectLogin();
	auto Outcome = CompleteOperation(TEXT("ConnectLogin"), bConnected,
		bConnected ? EEOSOperationCode::Succeeded : EEOSOperationCode::NativeFailure,
		Error.IsEmpty() ? TEXT("Connect login completed.") : Error, FString(), FString(), SDKResult.IsEmpty() ? EEOSResultSource::Plugin : EEOSResultSource::SDKCallback, SDKResult);
	FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
	EFCallContext::FScope CallScope(CallContext);
	OnConnectLoginComplete.Broadcast(bConnected, bConnected ? ProductUserId : FString(), Error);
	OnOperationCompleted.Broadcast(Outcome);
	PublishSessionIfChanged();
}

void UEEOSAuthSubsystem::RefreshConnectState()
{
	const FString NativeProductUserId = GetNativeProductUserId();
	// Once the engine has signed the same player in, the login is the engine's.
	if (!NativeProductUserId.IsEmpty() && OwnLogin.ProductUserId == NativeProductUserId) OwnLogin = FOwnConnectLogin();
	const FString& ProductUserId = NativeProductUserId.IsEmpty() ? OwnLogin.ProductUserId : NativeProductUserId;
	// EOS's own word, not the identity's: a lapsed Connect login leaves the 5.6 identity LoggedIn.
	bConnectedToGameServices = IsProductUserConnected(ProductUserId);
	CachedProductUserId = bConnectedToGameServices ? ProductUserId : FString();
	SetOwnConnectLogin(NativeProductUserId.IsEmpty() ? CachedProductUserId : FString());
}

void UEEOSAuthSubsystem::EndOwnConnectLogin()
{
	const FString ProductUserId = OwnLogin.ProductUserId;
	OwnLogin = FOwnConnectLogin();
	CancelConnectRenewal();
#if WITH_EOS_SDK && defined(EOS_CONNECT_LOGOUT_API_LATEST) // Older SDKs have no such call; there the login just runs out.
	if (ProductUserId != GetNativeProductUserId() && IsProductUserConnected(ProductUserId))
	{
		EOS_Connect_LogoutOptions Options = {};
		Options.ApiVersion = EOS_CONNECT_LOGOUT_API_LATEST;
		Options.LocalUserId = EOS_ProductUserId_FromString(TCHAR_TO_UTF8(*ProductUserId));
		EOS_Connect_Logout(EOS_Platform_GetConnectInterface(GetPlatformHandle()), &Options, nullptr, [](const EOS_Connect_LogoutCallbackInfo*) {});
	}
#endif
	RefreshConnectState();
}

void UEEOSAuthSubsystem::ReplaceOwnConnectLogin(const FString& ProductUserId, const FString& NewProductUserId)
{
	if (bShuttingDown || ProductUserId.IsEmpty() || OwnLogin.ProductUserId != ProductUserId) return;
	if (NewProductUserId.IsEmpty()) OwnLogin = FOwnConnectLogin();
	else OwnLogin.ProductUserId = NewProductUserId;
	if (!ConnectLease.IsValid()) RefreshConnectState();
}

FString UEEOSAuthSubsystem::GetDeviceIdDisplayName() const
{
	return !OwnLogin.ProductUserId.IsEmpty() && OwnLogin.Type == EEOSConnectLoginType::DeviceId ? OwnLogin.DisplayName : FString();
}

// ── Connect login keep-alive ─────────────────────────────────────────────────
//
// An EOS Connect login lasts about an hour, and every Game Service acts for it: lobbies, and the P2P signalling through
// which a new peer's connection request reaches this machine. The SDK announces the expiry about ten minutes ahead
// (EOS_Connect_AddNotifyAuthExpiration), and renewing is a fresh EOS_Connect_Login with fresh credentials. The engine
// renews once at that notice (FUserManagerEOS::AutoRefreshConnectLogin) and never retries. When the platform cannot mint
// a ticket at that moment (Steam reconnecting to its servers), its 5.6 code calls Logout, which removes nothing from a
// login without an Epic account, so the identity keeps reporting LoggedIn over a login that has lapsed: peers already
// connected keep their links, and nobody new gets through. The keep-alive renews after every notice, whether or not the
// engine's attempt landed (that cannot be read back, and a second login is harmless), renews at once when it sees a
// lapse, and retries with a backoff until a renewal lands or the identity logs out. For a player who signed in with
// ConnectLogin alone the engine does nothing, and the keep-alive is all there is.

#if WITH_EOS_SDK

struct FEEOSConnectExpiryNotify
{
	TWeakObjectPtr<UEEOSAuthSubsystem> Self;
};

namespace EEOSConnectKeepAlive
{
	/** After a notice the engine's own attempt goes first; the keep-alive's follows this long after. */
	constexpr double AfterNoticeSeconds = 30.0;
	/** An attempt with no answer by then is abandoned (its late answer is ignored) and retried. */
	constexpr double AttemptTimeoutSeconds = 60.0;
	/** Identity ticks (0.5 s apart) a lapse must last before the keep-alive acts on it, past a status still settling. */
	constexpr int32 LapsedTicksBeforeRenewal = 3;

	struct FRenewal
	{
		TWeakObjectPtr<UEEOSAuthSubsystem> Self;
		IEOSPlatformHandlePtr Platform;
		int64 Request = 0;
	};

	static FString ProductUserIdToString(EOS_ProductUserId UserId)
	{
		char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t Length = sizeof(Buffer);
		return UserId && EOS_ProductUserId_ToString(UserId, Buffer, &Length) == EOS_EResult::EOS_Success ? FString(UTF8_TO_TCHAR(Buffer)) : FString();
	}

	static void EOS_CALL OnAuthExpiration(const EOS_Connect_AuthExpirationCallbackInfo* Data)
	{
		if (!Data || !Data->ClientData) return;
		// The context lives until the notification is removed (RemoveConnectExpiryNotify); only its weak pointer is read.
		const TWeakObjectPtr<UEEOSAuthSubsystem> WeakSelf = static_cast<const FEEOSConnectExpiryNotify*>(Data->ClientData)->Self;
		const FString ProductUserId = ProductUserIdToString(Data->LocalUserId);
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, ProductUserId]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get()) Self->HandleConnectAuthExpiring(ProductUserId);
		});
	}

	static void EOS_CALL OnRenewalLogin(const EOS_Connect_LoginCallbackInfo* Data)
	{
		if (!Data || !Data->ClientData || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
		TUniquePtr<FRenewal> Renewal(static_cast<FRenewal*>(Data->ClientData));
		const bool bSuccess = Data->ResultCode == EOS_EResult::EOS_Success;
		const FString ProductUserId = bSuccess ? ProductUserIdToString(Data->LocalUserId) : FString();
		const FString SDKResult = ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode));
		AsyncTask(ENamedThreads::GameThread, [WeakSelf = Renewal->Self, Request = Renewal->Request, bSuccess, ProductUserId, SDKResult]()
		{
			if (UEEOSAuthSubsystem* Self = WeakSelf.Get()) Self->FinishConnectRenewal(Request, bSuccess, ProductUserId, SDKResult);
		});
	}

	/** Issues the renewal's EOS_Connect_Login; false when it could not be issued. */
	static bool SubmitLogin(UEEOSAuthSubsystem* Self, const IEOSPlatformHandlePtr& Platform, int64 Request, const FEEOSConnectLoginOptions& Options)
	{
		const EOS_HConnect Connect = Platform.IsValid() ? EOS_Platform_GetConnectInterface(*Platform) : nullptr;
		if (!Connect) return false;
		EOS_Connect_Login(Connect, Options.Get(), new FRenewal{Self, Platform, Request}, &OnRenewalLogin);
		return true;
	}
}

#endif // WITH_EOS_SDK

FString UEEOSAuthSubsystem::GetNativeProductUserId() const
{
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const auto Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const auto Local = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
	return Local.IsValid() && Local->IsValid() && Identity->GetLoginStatus(0) == ELoginStatus::LoggedIn
		? UEEOSBlueprintLibrary::ExtractProductUserId(Local->ToString()) : FString();
}

bool UEEOSAuthSubsystem::CanRenewConnectLogin() const
{
#if WITH_EOS_SDK
	// The engine's login: where its platform has no ticket either, StartConnectRenewal says so.
	if (!GetNativeProductUserId().IsEmpty()) return true;
	if (OwnLogin.Type == EEOSConnectLoginType::DeviceId) return true;
	if (OwnLogin.Type == EEOSConnectLoginType::Epic)
	{
		IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
		return EEOSIdentity::HasLocalEpicAccount(OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr());
	}
	FEEOSPlatformTicket Ticket;
	return FEEOSPlatformTicket::Find(Ticket) && Ticket.IsFor(OwnLogin.Type);
#else
	return false;
#endif
}

bool UEEOSAuthSubsystem::TickConnectKeepAlive(const FString& ProductUserId, bool bConnectLoggedIn)
{
#if WITH_EOS_SDK
	UpdateConnectExpiryNotify();
	if (KeepAliveProductUserId != ProductUserId)
	{
		// Logged out, or another user now: nothing of the old login is left to renew.
		if (ConnectRenewalProductUserId != ProductUserId) CancelConnectRenewal();
		KeepAliveProductUserId = ProductUserId;
		ConnectLapsedTicks = 0;
	}
	if (ProductUserId.IsEmpty()) return false;
	ConnectLapsedTicks = bConnectLoggedIn ? 0 : ConnectLapsedTicks + 1;
	const bool bJustLapsed = ConnectLapsedTicks == EEOSConnectKeepAlive::LapsedTicksBeforeRenewal;
	if (bJustLapsed)
	{
		const bool bRenew = CanRenewConnectLogin();
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: the Connect login of %s has lapsed; %s"),
			*FEEOSNativeOperationLease::SafeField(ProductUserId), bRenew ? TEXT("renewing it") : TEXT("only the game can get a token for a new one"));
		if (bRenew && !ConnectRenewalRequest && ConnectRenewalDueSeconds <= 0.0)
		{
			ConnectRenewalFailures = 0;
			ScheduleConnectRenewal(ProductUserId, 0.0, TEXT("Lapsed"));
		}
	}
	const double Now = FPlatformTime::Seconds();
	if (ConnectRenewalRequest && Now - ConnectRenewalStartedSeconds > EEOSConnectKeepAlive::AttemptTimeoutSeconds)
	{
		FailConnectRenewal(ConnectRenewalRequest, TEXT("The renewal got no answer."));
	}
	if (!ConnectRenewalRequest && ConnectRenewalDueSeconds > 0.0 && Now >= ConnectRenewalDueSeconds)
	{
		StartConnectRenewal();
	}
	return bJustLapsed;
#else
	return false;
#endif
}

void UEEOSAuthSubsystem::UpdateConnectExpiryNotify()
{
#if WITH_EOS_SDK
	const IEOSPlatformHandlePtr Platform = GetOwningEOSPlatform();
	if (ConnectExpiryNotifyContext && ConnectExpiryNotifyPlatform.Pin() == Platform) return; // Registered on the live platform.
	RemoveConnectExpiryNotify();
	const EOS_HConnect Connect = Platform.IsValid() ? EOS_Platform_GetConnectInterface(*Platform) : nullptr;
	if (!Connect) return;
	EOS_Connect_AddNotifyAuthExpirationOptions Options = {};
	Options.ApiVersion = EOS_CONNECT_ADDNOTIFYAUTHEXPIRATION_API_LATEST;
	FEEOSConnectExpiryNotify* Context = new FEEOSConnectExpiryNotify{this};
	const EOS_NotificationId Id = EOS_Connect_AddNotifyAuthExpiration(Connect, &Options, Context, &EEOSConnectKeepAlive::OnAuthExpiration);
	if (Id == EOS_INVALID_NOTIFICATIONID)
	{
		delete Context;
		return;
	}
	ConnectExpiryNotifyId = Id; ConnectExpiryNotifyPlatform = Platform; ConnectExpiryNotifyContext = Context;
#endif
}

void UEEOSAuthSubsystem::RemoveConnectExpiryNotify()
{
#if WITH_EOS_SDK
	if (!ConnectExpiryNotifyContext) return;
	if (const IEOSPlatformHandlePtr Platform = ConnectExpiryNotifyPlatform.Pin())
	{
		if (const EOS_HConnect Connect = EOS_Platform_GetConnectInterface(*Platform))
		{
			EOS_Connect_RemoveNotifyAuthExpiration(Connect, ConnectExpiryNotifyId);
		}
	}
	// Removal is synchronous, and a platform whose handle is gone is no longer ticked: neither calls back again.
	delete ConnectExpiryNotifyContext;
	ConnectExpiryNotifyContext = nullptr; ConnectExpiryNotifyId = 0; ConnectExpiryNotifyPlatform.Reset();
#endif
}

void UEEOSAuthSubsystem::HandleConnectAuthExpiring(const FString& ProductUserId)
{
	if (bShuttingDown) return;
	const FString NativeProductUserId = GetNativeProductUserId();
	if (ProductUserId.IsEmpty() || ProductUserId != (NativeProductUserId.IsEmpty() ? OwnLogin.ProductUserId : NativeProductUserId))
	{
		UE_LOG(LogExtendedEOS, Verbose, TEXT("EEOSAuthSubsystem: Connect login expiry notice for %s, not the local player's; left to its owner"),
			*FEEOSNativeOperationLease::SafeField(ProductUserId));
		return;
	}
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: the Connect login of %s expires in about ten minutes"), *FEEOSNativeOperationLease::SafeField(ProductUserId));
	if (ConnectRenewalRequest || ConnectRenewalDueSeconds > 0.0) return; // A renewal is already on its way.
	if (!CanRenewConnectLogin())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: only the game can get a token to renew the Connect login of %s. Call ConnectLogin again with a fresh one (OnConnectLoginExpiring)."),
			*FEEOSNativeOperationLease::SafeField(ProductUserId));
		OnConnectLoginExpiring.Broadcast(ProductUserId);
		return;
	}
	ConnectRenewalFailures = 0;
#if WITH_EOS_SDK
	ScheduleConnectRenewal(ProductUserId, EEOSConnectKeepAlive::AfterNoticeSeconds, TEXT("ExpiryNotice"));
#endif
}

void UEEOSAuthSubsystem::ScheduleConnectRenewal(const FString& ProductUserId, double DelaySeconds, const TCHAR* Reason)
{
	ConnectRenewalProductUserId = ProductUserId;
	ConnectRenewalDueSeconds = FPlatformTime::Seconds() + DelaySeconds;
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: renewing the Connect login of %s in %.0f s (%s)"),
		*FEEOSNativeOperationLease::SafeField(ProductUserId), DelaySeconds, Reason);
}

void UEEOSAuthSubsystem::StartConnectRenewal()
{
	ConnectRenewalDueSeconds = 0.0;
	if (IdentityLease.IsValid() || ConnectLease.IsValid() || bConnectLoginInFlight)
	{
		// The plugin's own login or logout is under way; try again after it.
		ScheduleConnectRenewal(ConnectRenewalProductUserId, 5.0, TEXT("IdentityBusy"));
		return;
	}
	const int64 Request = BeginOperation(TEXT("ConnectRenewal"), ConnectRenewalProductUserId);
	ConnectRenewalRequest = Request;
	ConnectRenewalStartedSeconds = FPlatformTime::Seconds();
#if WITH_EOS_SDK
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const IEOSPlatformHandlePtr Platform = GetOwningEOSPlatform();
	if (!Identity.IsValid() || !Platform.IsValid())
	{
		FailConnectRenewal(Request, TEXT("The EOS identity or platform is unavailable."));
		return;
	}

	// A login this service made renews with what it was made with, the engine's with what the engine uses.
	const bool bOwn = GetNativeProductUserId().IsEmpty();
	if (bOwn && OwnLogin.Type == EEOSConnectLoginType::DeviceId)
	{
		// The SDK keeps the Device ID itself and only wants the player's name again.
		if (!EEOSConnectKeepAlive::SubmitLogin(this, Platform, Request,
			FEEOSConnectLoginOptions(EOS_EExternalCredentialType::EOS_ECT_DEVICEID_ACCESS_TOKEN, FString(), &OwnLogin.DisplayName)))
		{
			FailConnectRenewal(Request, TEXT("The EOS platform is gone."));
		}
		return;
	}

	// With an Epic account the Connect login rides on its access token, which the SDK keeps fresh by itself.
	if (bOwn ? OwnLogin.Type == EEOSConnectLoginType::Epic : EEOSIdentity::HasLocalEpicAccount(Identity))
	{
		const FString Token = Identity->GetAuthToken(0);
		if (Token.IsEmpty() || !EEOSConnectKeepAlive::SubmitLogin(this, Platform, Request,
			FEEOSConnectLoginOptions(EOS_EExternalCredentialType::EOS_ECT_EPIC, Token, nullptr)))
		{
			FailConnectRenewal(Request, TEXT("The Epic account has no access token."));
		}
		return;
	}

	// Without one it rides on the platform's ticket, minted fresh for every login.
	FEEOSPlatformTicket Ticket;
	if (!FEEOSPlatformTicket::Find(Ticket) || (bOwn && !Ticket.IsFor(OwnLogin.Type)))
	{
		if (!bConnectRenewalUnsupportedReported)
		{
			bConnectRenewalUnsupportedReported = true;
			IOnlineSubsystem* PlatformOSS = IOnlineSubsystem::GetByPlatform();
			UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: no Connect login renewal for the platform '%s'; the engine's single attempt is the only one"),
				PlatformOSS ? *PlatformOSS->GetSubsystemName().ToString() : TEXT("none"));
		}
		ConnectRenewalRequest = 0;
		CompleteOperation(TEXT("ConnectRenewal"), false, EEOSOperationCode::UnsupportedCapability, TEXT("No renewal credentials for this platform."));
		return;
	}
	const TWeakPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> WeakPlatform = Platform;
	Ticket.Request(this, [this, Request, WeakPlatform, Credential = Ticket.Credential, bNeedsDisplayName = Ticket.bNeedsDisplayName,
		DisplayName = Ticket.Identity->GetPlayerNickname(0)](const FString& Token)
	{
		if (bShuttingDown || Request != ConnectRenewalRequest) return;
		if (Token.IsEmpty())
		{
			FailConnectRenewal(Request, TEXT("The platform gave no login ticket."));
			return;
		}
		if (!EEOSConnectKeepAlive::SubmitLogin(this, WeakPlatform.Pin(), Request, FEEOSConnectLoginOptions(Credential, Token, bNeedsDisplayName ? &DisplayName : nullptr)))
		{
			FailConnectRenewal(Request, TEXT("The EOS platform is gone."));
		}
	});
#else
	FailConnectRenewal(Request, TEXT("Built without the EOS SDK."));
#endif
}

void UEEOSAuthSubsystem::CancelConnectRenewal()
{
	if (ConnectRenewalRequest)
	{
		CompleteOperation(TEXT("ConnectRenewal"), false, EEOSOperationCode::Canceled, TEXT("Its identity is no longer logged in."));
	}
	ConnectRenewalRequest = 0; ConnectRenewalDueSeconds = 0.0; ConnectRenewalFailures = 0; ConnectRenewalProductUserId.Empty();
}

void UEEOSAuthSubsystem::FailConnectRenewal(int64 Request, const FString& Message, const FString& SDKResult)
{
	if (bShuttingDown || !Request || Request != ConnectRenewalRequest) return;
	ConnectRenewalRequest = 0;
	++ConnectRenewalFailures;
	CompleteOperation(TEXT("ConnectRenewal"), false, EEOSOperationCode::NativeFailure, Message, FString(), FString(),
		SDKResult.IsEmpty() ? EEOSResultSource::Plugin : EEOSResultSource::SDKCallback, SDKResult);
	UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: renewing the Connect login of %s failed (%s%s%s), attempt %d"),
		*FEEOSNativeOperationLease::SafeField(ConnectRenewalProductUserId), *Message, SDKResult.IsEmpty() ? TEXT("") : TEXT(": "), *SDKResult, ConnectRenewalFailures);
	// 10, 20, 40 and 80 s, then every two minutes: several tries inside the notice's ten minutes, and on after a lapse.
	const double Delay = FMath::Min(10.0 * double(1 << FMath::Min(ConnectRenewalFailures - 1, 4)), 120.0);
	ScheduleConnectRenewal(ConnectRenewalProductUserId, Delay, TEXT("Retry"));
}

void UEEOSAuthSubsystem::FinishConnectRenewal(int64 Request, bool bSuccess, const FString& ProductUserId, const FString& SDKResult)
{
	if (bShuttingDown || !Request || Request != ConnectRenewalRequest) return;
	const FString Expected = ConnectRenewalProductUserId;
#if WITH_EOS_SDK
	if (!bSuccess && SDKResult == ANSI_TO_TCHAR(EOS_EResult_ToString(EOS_EResult::EOS_InvalidUser)))
	{
		// The account was unlinked or its player deleted, so every further attempt would get the same answer.
		ConnectRenewalRequest = 0; ConnectRenewalFailures = 0;
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: the account of %s has no EOS product user any more; its Connect login is not renewed again"),
			*FEEOSNativeOperationLease::SafeField(Expected));
		CompleteOperation(TEXT("ConnectRenewal"), false, EEOSOperationCode::NativeFailure, TEXT("The account has no product user any more."),
			FString(), FString(), EEOSResultSource::SDKCallback, SDKResult);
		return;
	}
#endif
	if (!bSuccess)
	{
		FailConnectRenewal(Request, TEXT("EOS_Connect_Login failed."), SDKResult);
		return;
	}
	ConnectRenewalRequest = 0; ConnectRenewalDueSeconds = 0.0; ConnectRenewalFailures = 0; ConnectLapsedTicks = 0;
	if (ProductUserId != Expected)
	{
		// The platform account now maps to another product user: this identity's login was not renewed, and trying
		// again would log in the same other user.
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: renewing the Connect login of %s logged in %s instead; not retried"),
			*FEEOSNativeOperationLease::SafeField(Expected), *FEEOSNativeOperationLease::SafeField(ProductUserId));
		CompleteOperation(TEXT("ConnectRenewal"), false, EEOSOperationCode::NativeFailure, TEXT("The renewal logged in another product user."),
			ProductUserId, FString(), EEOSResultSource::SDKCallback, SDKResult);
		return;
	}
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: renewed the Connect login of %s"), *FEEOSNativeOperationLease::SafeField(ProductUserId));
	CompleteOperation(TEXT("ConnectRenewal"), true, EEOSOperationCode::Succeeded, TEXT("Connect login renewed."), ProductUserId, FString(),
		EEOSResultSource::SDKCallback, SDKResult);
	// A Connect login under way was admitted under the state before; the next identity tick after it does this.
	if (!ConnectLease.IsValid()) RefreshConnectState();
}

// ── Queries ──────────────────────────────────────────────────────────────────

EEOSLoginStatus UEEOSAuthSubsystem::GetLoginStatus() const
{
	return CurrentLoginStatus;
}

FString UEEOSAuthSubsystem::GetLoggedInUserId() const
{
	if (!IsEOSAvailable()) return FString();

	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr IdentityInterface = EOSSub->GetIdentityInterface();
	if (!IdentityInterface.IsValid()) return FString();

	FUniqueNetIdPtr UserId = IdentityInterface->GetUniquePlayerId(0);
	return UserId.IsValid() ? UserId->ToString() : FString();
}

FString UEEOSAuthSubsystem::GetDisplayName() const
{
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const auto Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const FString EpicName = EEOSIdentity::SafeLocalNickname(Identity);
	if (!EpicName.IsEmpty()) return EpicName;
	IOnlineSubsystem* Platform = IOnlineSubsystem::GetByPlatform();
	const auto PlatformIdentity = Platform && Platform != OSS ? Platform->GetIdentityInterface() : IOnlineIdentityPtr();
	return PlatformIdentity.IsValid() && PlatformIdentity->GetLoginStatus(0) == ELoginStatus::LoggedIn ? PlatformIdentity->GetPlayerNickname(0) : FString();
}

bool UEEOSAuthSubsystem::IsLoggedIn() const
{
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const auto Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const auto Local = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
	return Local.IsValid() && Local->IsValid() && Identity->GetLoginStatus(0) == ELoginStatus::LoggedIn;
}

FString UEEOSAuthSubsystem::GetAuthToken() const
{
	if (!IsEOSAvailable()) return FString();

	IOnlineSubsystem* EOSSub = GetExistingEOSOnlineSubsystem();
	IOnlineIdentityPtr IdentityInterface = EOSSub ? EOSSub->GetIdentityInterface() : IOnlineIdentityPtr();
	if (!EEOSIdentity::HasLocalEpicAccount(IdentityInterface)) return FString();

	return IdentityInterface->GetAuthToken(0);
}

EEOSLoginType UEEOSAuthSubsystem::GetCurrentLoginType() const
{
	return UsedLoginType;
}

FString UEEOSAuthSubsystem::GetProductUserId() const
{
	const FString NativeProductUserId = GetNativeProductUserId();
	return !NativeProductUserId.IsEmpty() ? NativeProductUserId : bConnectedToGameServices ? CachedProductUserId : FString();
}

bool UEEOSAuthSubsystem::IsConnectedToGameServices() const
{
	return bConnectedToGameServices;
}

// ── Handlers ─────────────────────────────────────────────────────────────────

void UEEOSAuthSubsystem::HandleLoginComplete(int32 LocalUserNum, bool bWasSuccessful, const FUniqueNetId& UserId, const FString& Error)
{
	if (LocalUserNum != 0 || !LoginDelegateHandle.IsValid())
	{ LogCallbackDisposition(TEXT("Login"), IdentityLease.GetRequestId(), LocalUserNum != 0 ? TEXT("DifferentOwner") : TEXT("Duplicate")); return; }
	const bool bCurrent = bShuttingDown || IsEOSContextCurrent(NativeIdentityContext, false);
	LogCallbackDisposition(TEXT("Login"), IdentityLease.GetRequestId(), bShuttingDown ? TEXT("ShutdownInternalOnly") : bCurrent ? TEXT("Consumed") : TEXT("StaleGeneration"), NativeIdentityContext.Generation);
	if (OperationIdentity.IsValid()) OperationIdentity->ClearOnLoginCompleteDelegate_Handle(0, LoginDelegateHandle);
	LoginDelegateHandle.Reset(); IdentityLease.Reset(); OperationIdentity.Reset(); bNativeIdentitySubmitted = false;
	const bool bSubmissionRejected = bIdentitySubmissionRejected; bIdentitySubmissionRejected = false;
	const auto Local = NativeIdentityContext.Identity.IsValid() ? NativeIdentityContext.Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
	const bool bReady = bCurrent && bWasSuccessful && IsLoggedIn() && UserId.IsValid() && Local.IsValid() && *Local == UserId;
	CurrentLoginStatus = IsLoggedIn() ? EEOSLoginStatus::LoggedIn : EEOSLoginStatus::Failed;
	// What the next TickNativeIdentity used to do when it moved Failed to NotLoggedIn. It now keeps Failed, so the
	// Product User ID of an identity that is no longer signed in is dropped here instead.
	if (CurrentLoginStatus == EEOSLoginStatus::Failed) RefreshConnectState();
	const FString ResultMessage = !bCurrent ? TEXT("Original identity/platform retired.") : !Error.IsEmpty() ? Error : bReady ? TEXT("Native login completed.") : TEXT("Native login did not leave a usable identity.");
	const auto Outcome = CompleteOperation(TEXT("Login"), bReady, !bCurrent ? EEOSOperationCode::Canceled : bReady ? EEOSOperationCode::Succeeded : bSubmissionRejected ? EEOSOperationCode::NativeStartRejected : EEOSOperationCode::NativeFailure,
		ResultMessage, UserId.IsValid() ? UserId.ToString() : FString(), bSubmissionRejected ? FString() : bWasSuccessful ? TEXT("Success") : TEXT("Failure"),
		bSubmissionRejected ? EEOSResultSource::Plugin : EEOSResultSource::NativeCallback);
	FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
	if (bShuttingDown) return;
	if (bReady) AutoConnectLoginAfterAuth();
	OnLoginStatusChanged.Broadcast(CurrentLoginStatus); OnLoginComplete.Broadcast(bReady, bReady ? Error : ResultMessage); OnOperationCompleted.Broadcast(Outcome);
	if (bCurrent) PublishSessionIfChanged();
}

void UEEOSAuthSubsystem::HandleLogoutComplete(int32 LocalUserNum, bool bWasSuccessful)
{
	if (LocalUserNum != 0 || !LogoutDelegateHandle.IsValid())
	{ LogCallbackDisposition(TEXT("Logout"), IdentityLease.GetRequestId(), LocalUserNum != 0 ? TEXT("DifferentOwner") : TEXT("Duplicate")); return; }
	const bool bCurrent = bShuttingDown || IsEOSContextCurrent(NativeIdentityContext, false);
	LogCallbackDisposition(TEXT("Logout"), IdentityLease.GetRequestId(), bShuttingDown ? TEXT("ShutdownInternalOnly") : bCurrent ? TEXT("Consumed") : TEXT("StaleGeneration"), NativeIdentityContext.Generation);
	// Consume the DeletePersistentAuth marker up front (re-entrancy safe: a listener
	// starting a new operation from inside a broadcast must see clean state).
	const bool bNotifyPersistentAuthDeleted = bPendingPersistentAuthDeleteViaLogout;
	bPendingPersistentAuthDeleteViaLogout = false;

	if (bWasSuccessful && bCurrent)
	{
		CurrentLoginStatus = EEOSLoginStatus::NotLoggedIn;
		EndOwnConnectLogin();
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Logout successful"));
	}
	else
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSAuthSubsystem: Logout failed"));
	}

	// Clear the engine delegate registration AND the in-progress guard BEFORE
	// broadcasting (see HandleLoginComplete — same R1/m6 reasoning).
	if (OperationIdentity.IsValid()) OperationIdentity->ClearOnLogoutCompleteDelegate_Handle(0, LogoutDelegateHandle);
	LogoutDelegateHandle.Reset(); IdentityLease.Reset(); OperationIdentity.Reset(); bNativeIdentitySubmitted = false;
	CurrentLoginStatus = IsLoggedIn() ? EEOSLoginStatus::LoggedIn : EEOSLoginStatus::NotLoggedIn;
	const bool bSubmissionRejected = bIdentitySubmissionRejected; bIdentitySubmissionRejected = false;
	const bool bLoggedOut = bCurrent && bWasSuccessful && !IsLoggedIn();
	const auto Outcome = CompleteOperation(TEXT("Logout"), bLoggedOut, !bCurrent ? EEOSOperationCode::Canceled : bLoggedOut ? EEOSOperationCode::Succeeded : bSubmissionRejected ? EEOSOperationCode::NativeStartRejected : EEOSOperationCode::NativeFailure,
		bLoggedOut ? TEXT("Logged out.") : bSubmissionRejected ? TEXT("Native logout refused submission.") : TEXT("Native logout did not clear the identity."), FString(),
		bSubmissionRejected ? FString() : bWasSuccessful ? TEXT("Success") : TEXT("Failure"), bSubmissionRejected ? EEOSResultSource::Plugin : EEOSResultSource::NativeCallback);
	FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
	if (bShuttingDown) return;
	OnLoginStatusChanged.Broadcast(CurrentLoginStatus);
	OnLogoutComplete.Broadcast();

	// The engine's logout path deletes the persistent credentials
	// (FUserManagerEOS::CallEOSAuthLogout → EOS_Auth_DeletePersistentAuth), so a
	// successful DeletePersistentAuth-initiated logout means the deletion happened.
	if (bNotifyPersistentAuthDeleted)
	{
		OnPersistentAuthDeleted.Broadcast(bWasSuccessful && bCurrent);
	}
	OnOperationCompleted.Broadcast(Outcome);
	if (bCurrent) PublishSessionIfChanged();
}

void UEEOSAuthSubsystem::AutoConnectLoginAfterAuth()
{
	const UEEOSSettings* Settings = GetEOSSettings();
	if (!Settings || !Settings->bAutoConnectLoginOnStart) return;

	// m8: don't double-connect — skip the auto-chain if we already have a Connect
	// session or one is being established. A session of a player who was signed in before (a guest) is not it.
	const FString EnginePuid = GetNativeProductUserId();
	if (bConnectedToGameServices && (EnginePuid.IsEmpty() || CachedProductUserId == EnginePuid))
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Auto-chain Connect login skipped — already connected to Game Services"));
		return;
	}
	if (bConnectLoginInFlight)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Auto-chain Connect login skipped — a Connect login is already pending"));
		return;
	}

	// With bUseEOSConnect=true in [/Script/OnlineSubsystemEOS.EOSSettings], the ENGINE's login
	// flow already performed the Connect login — the identity net id arrives as "EAS|PUID" with
	// a real PUID half. Re-logging-in through the raw SDK here is redundant and actually fails
	// against the backend (product-id mismatch on the re-used auth token). Adopt the engine's
	// Connect session instead; only fall back to the raw chain for EAS-only configurations.
	if (!EnginePuid.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Adopting the engine's Connect session (PUID: %s) — no raw Connect login needed"), *FEEOSNativeOperationLease::SafeField(EnginePuid));
		SetConnectLoginResult(true, EnginePuid, TEXT(""));
		return;
	}

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSAuthSubsystem: Auto-chaining Connect login after Auth success..."));

	// After Epic Auth login, use the Epic ID Token to do Connect login
	// This gets us a ProductUserId from the already-authenticated Epic account
	ConnectLogin(EEOSConnectLoginType::Epic, GetAuthToken());
}


bool UEEOSAuthSubsystem::TickNativeIdentity(float)
{
	if (bShuttingDown) return false;
	if (ConnectLease.IsValid() && !IsEOSContextCurrent(SDKConnectContext))
	{
		const auto Outcome = CompleteOperation(TEXT("ConnectLogin"), false, EEOSOperationCode::Canceled, TEXT("Original identity/platform retired; SDK completion remains owned by its retained context."));
		const int64 CallContext = ConnectCallContext;
		ActiveSDKConnectRequest = 0; ConnectCallContext = 0; bConnectLoginInFlight = false; ConnectTicketDeadlineSeconds = 0.0; ConnectLease.Reset(); ConnectOperationIdentity.Reset();
		PendingOwnLogin = FOwnConnectLogin(); RefreshConnectState();
		FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
		EFCallContext::FScope CallScope(CallContext);
		OnConnectLoginComplete.Broadcast(false, FString(), FString()); OnOperationCompleted.Broadcast(Outcome);
		if (bShuttingDown) return false;
	}
	if (ConnectTicketDeadlineSeconds > 0.0 && FPlatformTime::Seconds() > ConnectTicketDeadlineSeconds)
	{
		FailConnectLogin(TEXT("The platform gave no login ticket in time."));
		if (bShuttingDown) return false;
	}
	if (IdentityLease.IsValid() || ConnectLease.IsValid()) return true;
	const auto Status = IsLoggedIn() ? EEOSLoginStatus::LoggedIn : EEOSLoginStatus::NotLoggedIn;
	// A failed login leaves the native identity where it was (HandleLoginComplete sets Failed only
	// while it is not logged in). Failed is that attempt's terminal answer: keep it until the native
	// state actually moves, or this tick would overwrite it and broadcast a second change 0.5 s later.
	const bool bKeepTerminalFailure = CurrentLoginStatus == EEOSLoginStatus::Failed && Status == EEOSLoginStatus::NotLoggedIn;
	if (CurrentLoginStatus != Status && !bKeepTerminalFailure)
	{
		CurrentLoginStatus = Status;
		// A Connect login made from the Epic account ends with that account; a guest's has nothing to do with it.
		if (Status == EEOSLoginStatus::NotLoggedIn && OwnLogin.Type == EEOSConnectLoginType::Epic) EndOwnConnectLogin();
		else RefreshConnectState();
		OnLoginStatusChanged.Broadcast(Status);
		if (bShuttingDown || IdentityLease.IsValid() || ConnectLease.IsValid() || CurrentLoginStatus != Status) return !bShuttingDown;
	}
	RefreshConnectState();
	const FString NativeProductUserId = GetNativeProductUserId();
	const FString ProductUserId = NativeProductUserId.IsEmpty() ? OwnLogin.ProductUserId : NativeProductUserId;
	if (TickConnectKeepAlive(ProductUserId, bConnectedToGameServices)) OnConnectLoginLost.Broadcast(ProductUserId);
	if (bShuttingDown) return false;
	PublishSessionIfChanged();
	return true;
}

void UEEOSAuthSubsystem::PublishSessionIfChanged()
{
	// Raw Connect, adopted native sessions and the existing liveness check can all observe the
	// same edge. Read the committed state after legacy callbacks, including any nested operation.
	if (bShuttingDown || !IsInGameThread() || IdentityLease.IsValid() || ConnectLease.IsValid() ||
		CurrentLoginStatus == EEOSLoginStatus::LoggingIn) return;
	const bool bLoggedIn = CurrentLoginStatus == EEOSLoginStatus::LoggedIn;
	if (LastReportedSession.bIdentityLoggedIn == bLoggedIn &&
		LastReportedSession.bGameServicesConnected == bConnectedToGameServices) return;
	if (auto* Messages = UEFMessageSubsystem::Get(this))
	{
		LastReportedSession.bIdentityLoggedIn = bLoggedIn;
		LastReportedSession.bGameServicesConnected = bConnectedToGameServices;
		EFCallContext::FScope NoContext(0);
		Messages->PublishFrom(this, TAG_EEOSSessionChanged, LastReportedSession);
	}
}
