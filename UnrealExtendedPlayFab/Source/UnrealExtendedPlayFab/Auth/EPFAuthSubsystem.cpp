// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EPFAuthSubsystem.h"
#include "Shared/EPFSettings.h"
#include "UnrealExtendedPlayFab.h"
#include "Dom/JsonObject.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "Engine/GameInstance.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"
#endif
#include "Status/EFServiceStatus.h"

namespace
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PlayFabSessionChanged, "Extended.PlayFab.SessionChanged");
#endif

	// Compare the committed session with the one before the operation. A same-account token
	// refresh leaves the generation intact. Waiters can also supersede the result synchronously.
	struct FEPFSessionBefore
	{
		explicit FEPFSessionBefore(const UEPFAuthSubsystem& Auth)
			: Generation(Auth.GetSessionGeneration()), bAuthenticated(Auth.IsLoggedIn()) {}

		void Notify(UEPFAuthSubsystem& Auth) const
		{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
			if (Auth.GetSessionGeneration() != Generation + 1 || (!bAuthenticated && !Auth.IsLoggedIn())) return;
			if (auto* Messages = UEFMessageSubsystem::Get(&Auth))
			{
				FEPFSessionChangedMessage Change;
				Change.bAuthenticated = Auth.IsLoggedIn();
				Change.bReplacedAccount = bAuthenticated && Change.bAuthenticated;
				Messages->PublishFrom(&Auth, PlayFabSessionChanged, Change);
			}
#endif
		}

		uint64 Generation;
		bool bAuthenticated;
	};

	const TCHAR* DeviceLoginConfigSection = TEXT("/Script/UnrealExtendedPlayFab.EPFAuthSubsystem");
	const TCHAR* DeviceLoginIdConfigKey = TEXT("PersistentDeviceLoginId");
	const TCHAR* DeviceLoginIdSourceConfigKey = TEXT("PersistentDeviceLoginIdSource");

	FString GetDeviceLoginConfigPath()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ExtendedPlayFabAuth.ini"));
	}

	bool LoadPersistedDeviceLoginId(FString& OutLoginId, FString& OutSource)
	{
		const FString ConfigPath = GetDeviceLoginConfigPath();
		const bool bHasLoginId = GConfig->GetString(DeviceLoginConfigSection, DeviceLoginIdConfigKey, OutLoginId, ConfigPath);
		GConfig->GetString(DeviceLoginConfigSection, DeviceLoginIdSourceConfigKey, OutSource, ConfigPath);
		return bHasLoginId && !OutLoginId.IsEmpty();
	}

	void SavePersistedDeviceLoginId(const FString& LoginId, const FString& Source)
	{
		const FString ConfigPath = GetDeviceLoginConfigPath();
		GConfig->SetString(DeviceLoginConfigSection, DeviceLoginIdConfigKey, *LoginId, ConfigPath);
		GConfig->SetString(DeviceLoginConfigSection, DeviceLoginIdSourceConfigKey, *Source, ConfigPath);
		GConfig->Flush(false, ConfigPath);
	}

	FString DescribeSteamTicketForLog(const FString& SteamTicket)
	{
		if (SteamTicket.IsEmpty())
		{
			return TEXT("<empty>");
		}

		const int32 PrefixLen = FMath::Min(8, SteamTicket.Len());
		return FString::Printf(TEXT("prefix=%s..., len=%d"), *SteamTicket.Left(PrefixLen), SteamTicket.Len());
	}

	const TCHAR* GetLoginMethodName(const UEPFAuthSubsystem::ELastLoginMethod LoginMethod)
	{
		switch (LoginMethod)
		{
		case LM_Steam:
			return TEXT("Steam");
		case LM_CustomId:
			return TEXT("CustomId");
		case LM_DeviceId:
			return TEXT("DeviceId");
		case LM_Email:
			return TEXT("Email");
		case LM_PlayFab:
			return TEXT("PlayFab");
		default:
			return TEXT("None");
		}
	}

	FString GetLoginIdentifierLabel(const UEPFAuthSubsystem::ELastLoginMethod LoginMethod)
	{
		switch (LoginMethod)
		{
		case LM_Steam:
			return TEXT("SteamTicket");
		case LM_CustomId:
			return TEXT("CustomId");
		case LM_DeviceId:
			return TEXT("PersistedDeviceLoginId");
		case LM_Email:
			return TEXT("Email");
		case LM_PlayFab:
			return TEXT("Username");
		default:
			return TEXT("Identifier");
		}
	}

	FString GetLoginIdentifierValueForLog(const UEPFAuthSubsystem::ELastLoginMethod LoginMethod, const FString& Credential)
	{
		switch (LoginMethod)
		{
		case LM_Steam:
			return DescribeSteamTicketForLog(Credential);
		case LM_CustomId:
		case LM_DeviceId:
		case LM_Email:
		case LM_PlayFab:
			return Credential.IsEmpty() ? TEXT("<empty>") : Credential;
		default:
			return TEXT("<none>");
		}
	}
}

void UEPFAuthSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	Collection.InitializeDependency<UEFMessageSubsystem>();
#endif

	// Extended.Status: configuration and session state for this game instance. No tickets or keys.
	TWeakObjectPtr<UEPFAuthSubsystem> WeakThis(this);
	EFStatusHandle = FEFServiceStatusRegistry::Register(TEXT("PlayFab"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UEPFAuthSubsystem* This = WeakThis.Get();
		if (!This)
		{
			Status.State = EEFServiceState::Unavailable;
			Status.Summary = TEXT("Not running.");
			return Status;
		}
		if (!This->IsConfigured())
		{
			Status.State = EEFServiceState::NotConfigured;
			Status.Summary = TEXT("No PlayFab title id is set (Project Settings > Extended Framework > Extended PlayFab).");
			return Status;
		}

		if (This->IsReauthenticating())
		{
			Status.State = EEFServiceState::Degraded;
			Status.Summary = TEXT("Re-authenticating.");
		}
		else if (This->IsLoggedIn())
		{
			Status.State = EEFServiceState::Ready;
			Status.Summary = TEXT("Logged in.");
		}
		else
		{
			Status.State = EEFServiceState::Starting;
			Status.Summary = TEXT("Not logged in.");
		}

		const FEPFError LastError = This->GetLastError();
		if (LastError.bHasError)
		{
			// Both the error name and the message can be supplied by the server.
			static const TCHAR* const PublicCodes[] = {
				TEXT("Cancelled"), TEXT("NotConfigured"), TEXT("SecretKeyForbidden"), TEXT("MissingAuthentication"),
				TEXT("ConnectionFailure"), TEXT("InvalidJson"), TEXT("NotAuthenticated"), TEXT("NotAuthorized"),
				TEXT("InvalidSessionTicket"), TEXT("AuthTokenDoesNotExist"), TEXT("ExpiredAuthToken"),
				TEXT("InvalidEntityToken"), TEXT("EntityTokenExpired"), TEXT("InvalidParams"),
				TEXT("InvalidUsernameOrPassword"), TEXT("AccountNotFound"), TEXT("AccountBanned")
			};
			FString PublicCode = LastError.HttpStatusCode > 0
				? FString::Printf(TEXT("HTTP %d"), LastError.HttpStatusCode)
				: FString(TEXT("Unknown"));
			for (const TCHAR* Code : PublicCodes)
			{
				if (LastError.ErrorCode.Equals(Code, ESearchCase::IgnoreCase))
				{
					PublicCode = Code;
					break;
				}
			}
			Status.Details.Add(TEXT("Last error"), PublicCode);
		}
		return Status;
	});

	const UEPFSettings* Settings = GetSettings();
	if (Settings && Settings->bAutoLoginOnStart)
	{
		// Deferred one tick for two reasons: Blueprints get to bind OnLoginComplete before any
		// result broadcasts, and the game's credential provider is registered by another game
		// instance subsystem that may not exist yet during this one's Initialize. The game
		// instance timer manager is safe here — it is created in the UGameInstance constructor,
		// while subsystems initialize later inside UGameInstance::Init.
		if (UGameInstance* GI = GetGameInstance())
		{
			const uint64 StartupAttempt = PlayFabSession->LoginAttempt;
			GI->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, StartupAttempt]()
			{
				if (StartupAttempt == PlayFabSession->LoginAttempt) TryAutoLogin();
			}));
		}
	}
}

void UEPFAuthSubsystem::SetCredentialProvider(FEPFCredentialProvider Provider)
{
	CredentialProvider = MoveTemp(Provider);
}

void UEPFAuthSubsystem::ClearCredentialProvider()
{
	CredentialProvider.Unbind();
}

void UEPFAuthSubsystem::TryAutoLogin()
{
	RequestCredentialsAndLogin(TEXT("auto-login"));
}

void UEPFAuthSubsystem::RequestCredentialsAndLogin(const TCHAR* Reason)
{
	if (!CredentialProvider.IsBound())
	{
		EF_LOG(ExtendedPlayFab, Warning,
			TEXT("EPFAuthSubsystem — %s requested but no credential provider is registered. "
				 "Call SetCredentialProvider from a module that can mint one (Steam/EOS/custom id)."), Reason);
		return;
	}

	if (bCredentialRequestInFlight || bLoginInFlight)
	{
		EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAuthSubsystem — %s ignored: a credential request is already in flight."), Reason);
		return;
	}

	// Armed before Execute, because a provider is free to reply synchronously.
	const uint64 Attempt = ++PlayFabSession->LoginAttempt;
	bCredentialRequestInFlight = true;
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(
			CredentialRequestTimeoutTimer, this, &UEPFAuthSubsystem::OnCredentialRequestTimeout,
			CredentialRequestTimeoutSeconds, false);
	}

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Requesting credentials for %s..."), Reason);
	CredentialProvider.Execute(FEPFCredentialsReady::CreateUObject(this, &UEPFAuthSubsystem::HandleProvidedCredentials, Attempt));
}

void UEPFAuthSubsystem::HandleProvidedCredentials(bool bSuccess, const FEPFLoginCredentials& Credentials, uint64 Attempt)
{
	if (!bCredentialRequestInFlight || Attempt != PlayFabSession->LoginAttempt)
	{
		// A late reply from a request that already timed out; signing in on it would race
		// whatever the timeout's failure broadcast prompted the game to do.
		return;
	}

	FinishCredentialRequest();

	if (!bSuccess || Credentials.Method == LM_None)
	{
		EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAuthSubsystem — Credential provider returned no usable credential."));
		CompleteReauth(false);
		OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("Credential provider returned no usable credential")), TEXT(""));
		return;
	}

	LoginWithCredentials(Credentials);
	// An asynchronous credential reply continues the same refresh with a new HTTP attempt.
	if (bReauthInFlight && ReauthAttempt == Attempt)
	{
		ReauthAttempt = PlayFabSession->LoginAttempt;
	}
}

void UEPFAuthSubsystem::LoginWithCredentials(const FEPFLoginCredentials& Credentials)
{
	switch (Credentials.Method)
	{
	case LM_Steam:
		LoginWithSteam(Credentials.Credential1);
		break;
	case LM_CustomId:
	case LM_DeviceId:
		LoginWithCustomId(Credentials.Credential1);
		break;
	case LM_Email:
		LoginWithEmail(Credentials.Credential1, Credentials.Credential2);
		break;
	case LM_PlayFab:
		LoginWithPlayFab(Credentials.Credential1, Credentials.Credential2);
		break;
	default:
		break;
	}
}

void UEPFAuthSubsystem::OnCredentialRequestTimeout()
{
	FinishCredentialRequest();

	EF_LOG(ExtendedPlayFab, Warning,
		TEXT("EPFAuthSubsystem — Credential provider did not answer within %.0f seconds."), CredentialRequestTimeoutSeconds);
	CompleteReauth(false);
	OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("Credential provider timed out")), TEXT(""));
}

void UEPFAuthSubsystem::FinishCredentialRequest()
{
	bCredentialRequestInFlight = false;

	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().ClearTimer(CredentialRequestTimeoutTimer);
	}
}

bool UEPFAuthSubsystem::CanReauthenticate() const
{
	// A provider mints something new; a stored credential is only reusable when it is a durable
	// secret. A spent Steam ticket is neither, so LM_Steam without a provider is not a route back.
	if (CredentialProvider.IsBound())
	{
		return true;
	}

	switch (LastLoginMethod)
	{
	case LM_CustomId:
	case LM_DeviceId:
	case LM_Email:
	case LM_PlayFab:
		return !SavedCredential1.IsEmpty();
	default:
		return false;
	}
}

void UEPFAuthSubsystem::NotifySessionRejected()
{
	if (bReauthInFlight)
	{
		// Several subsystems can be rejected in the same frame; they all wait on the one attempt.
		return;
	}

	if (!IsAuthenticated() || !CanReauthenticate())
	{
		EF_LOG(ExtendedPlayFab, Warning,
			TEXT("EPFAuthSubsystem — Session rejected but no way to re-authenticate (no credential provider, no reusable stored credential)."));

		// Broadcast directly rather than via CompleteReauth: nothing is in flight, and that
		// function deliberately ignores calls when the flag is clear — routing through it would
		// silently strand every waiter instead of answering them.
		OnReauthFinished.Broadcast(false);
		return;
	}

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Session rejected; re-authenticating..."));

	bReauthInFlight = true;
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(
			ReauthTimeoutTimer, this, &UEPFAuthSubsystem::OnReauthTimeout, ReauthTimeoutSeconds, false);
	}

	// Same routing as the periodic refresh: provider first, stored credential as fallback.
	RefreshSession();
	// The provider may have replied synchronously and already started the login.
	if (bReauthInFlight) ReauthAttempt = PlayFabSession->LoginAttempt;
}

void UEPFAuthSubsystem::OnReauthTimeout()
{
	if (!bReauthInFlight) return;
	// A manual login or registration may have superseded the refresh. Its own
	// response still matters even when the old request's waiters have timed out.
	if (ReauthAttempt == PlayFabSession->LoginAttempt)
	{
		++PlayFabSession->LoginAttempt;
		bLoginInFlight = false;
		FinishCredentialRequest();
	}
	EF_LOG(ExtendedPlayFab, Warning,
		TEXT("EPFAuthSubsystem — Re-authentication did not settle within %.0f seconds."), ReauthTimeoutSeconds);
	CompleteReauth(false);
}

void UEPFAuthSubsystem::CompleteReauth(bool bSuccess)
{
	if (!bReauthInFlight)
	{
		// Either nothing was waiting, or the timeout already answered for this attempt.
		return;
	}

	bReauthInFlight = false;

	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().ClearTimer(ReauthTimeoutTimer);
	}

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Re-authentication %s."), bSuccess ? TEXT("succeeded") : TEXT("failed"));
	OnReauthFinished.Broadcast(bSuccess);
}

void UEPFAuthSubsystem::Deinitialize()
{
	FEFServiceStatusRegistry::Unregister(EFStatusHandle);
	EFStatusHandle = 0;

	ResetSession();
	OnReauthFinished.Clear();
	CredentialProvider.Unbind();
	Super::Deinitialize();
}

uint64 UEPFAuthSubsystem::BeginLogin()
{
	// Starting an explicit login supersedes pending provider replies and older HTTP attempts.
	FinishCredentialRequest();
	bLoginInFlight = true;
	return ++PlayFabSession->LoginAttempt;
}

void UEPFAuthSubsystem::SendLogin(const FString& Path, const TSharedRef<FJsonObject>& Body, FEPFLoginCredentials Credentials)
{
	const uint64 Attempt = BeginLogin();
	SendPlayFabRequestDetailed(Path, Body, EEPFAuthMode::None,
		FOnPlayFabResponseDetailed::CreateUObject(this, &UEPFAuthSubsystem::HandleLoginResponse, MoveTemp(Credentials), Attempt),
		Attempt);
}

void UEPFAuthSubsystem::LoginWithSteam(const FString& SteamTicket)
{
	if (!IsConfigured())
	{
		LogNotConfigured(TEXT("LoginWithSteam"));
		OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("TitleId not configured")), TEXT(""));
		return;
	}

	const UEPFSettings* Settings = GetSettings();

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("SteamTicket"), SteamTicket);
	Body->SetBoolField(TEXT("CreateAccount"), Settings->bCreateAccountOnFirstLogin);
	Body->SetStringField(TEXT("TitleId"), Settings->TitleId);

	SendLogin(TEXT("/Client/LoginWithSteam"), Body, { LM_Steam, SteamTicket, FString() });

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::LoginWithSteam — Logging in..."));
}

void UEPFAuthSubsystem::LoginWithCustomId(const FString& CustomId)
{
	if (!IsConfigured())
	{
		LogNotConfigured(TEXT("LoginWithCustomId"));
		OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("TitleId not configured")), TEXT(""));
		return;
	}

	const UEPFSettings* Settings = GetSettings();

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("CustomId"), CustomId);
	Body->SetBoolField(TEXT("CreateAccount"), Settings->bCreateAccountOnFirstLogin);
	Body->SetStringField(TEXT("TitleId"), Settings->TitleId);

	SendLogin(TEXT("/Client/LoginWithCustomID"), Body, { LM_CustomId, CustomId, FString() });

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::LoginWithCustomId — Logging in as '%s'..."), *CustomId);
}

void UEPFAuthSubsystem::LoginWithDeviceId()
{
	const FString PlatformDeviceId = FPlatformMisc::GetDeviceId();
	FString PersistedLoginId;
	FString PersistedLoginIdSource;
	const bool bLoadedPersistedLoginId = LoadPersistedDeviceLoginId(PersistedLoginId, PersistedLoginIdSource);

	if (!bLoadedPersistedLoginId)
	{
		PersistedLoginId = !PlatformDeviceId.IsEmpty()
			? PlatformDeviceId
			: FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
		PersistedLoginIdSource = !PlatformDeviceId.IsEmpty() ? TEXT("platform_device_id") : TEXT("generated_guid");
		SavePersistedDeviceLoginId(PersistedLoginId, PersistedLoginIdSource);
	}
	else if (PersistedLoginIdSource.IsEmpty())
	{
		PersistedLoginIdSource = TEXT("legacy_saved_value");
	}

	LoginWithCustomId(PersistedLoginId);

	EF_LOG(
		ExtendedPlayFab,
		Log,
		TEXT("EPFAuthSubsystem::LoginWithDeviceId — Platform device ID: %s"),
		PlatformDeviceId.IsEmpty() ? TEXT("<empty>") : *PlatformDeviceId
	);
	EF_LOG(
		ExtendedPlayFab,
		Log,
		TEXT("EPFAuthSubsystem::LoginWithDeviceId — Persisted login ID (%s, source=%s): %s"),
		bLoadedPersistedLoginId ? TEXT("loaded") : TEXT("created"),
		*PersistedLoginIdSource,
		*PersistedLoginId
	);

	if (PlatformDeviceId.IsEmpty())
	{
		EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAuthSubsystem::LoginWithDeviceId — Platform device ID is empty; using persisted local ID for PlayFab login."));
	}
	else if (PlatformDeviceId == PersistedLoginId)
	{
		EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::LoginWithDeviceId — Platform device ID matches the persisted PlayFab login ID."));
	}
	else
	{
		EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::LoginWithDeviceId — Platform device ID differs from the persisted PlayFab login ID."));
	}
}

void UEPFAuthSubsystem::LoginWithEmail(const FString& Email, const FString& Password)
{
	if (!IsConfigured())
	{
		LogNotConfigured(TEXT("LoginWithEmail"));
		OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("TitleId not configured")), TEXT(""));
		return;
	}

	const UEPFSettings* Settings = GetSettings();

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("Email"), Email);
	Body->SetStringField(TEXT("Password"), Password);
	Body->SetStringField(TEXT("TitleId"), Settings->TitleId);

	SendLogin(TEXT("/Client/LoginWithEmailAddress"), Body, { LM_Email, Email, Password });

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::LoginWithEmail — Logging in with email..."));
}

void UEPFAuthSubsystem::LoginWithPlayFab(const FString& Username, const FString& Password)
{
	if (!IsConfigured())
	{
		LogNotConfigured(TEXT("LoginWithPlayFab"));
		OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("TitleId not configured")), TEXT(""));
		return;
	}

	const UEPFSettings* Settings = GetSettings();

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("Username"), Username);
	Body->SetStringField(TEXT("Password"), Password);
	Body->SetStringField(TEXT("TitleId"), Settings->TitleId);

	SendLogin(TEXT("/Client/LoginWithPlayFab"), Body, { LM_PlayFab, Username, Password });

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::LoginWithPlayFab — Logging in as '%s'..."), *Username);
}

void UEPFAuthSubsystem::RegisterUser(const FString& Username, const FString& Email, const FString& Password)
{
	if (!IsConfigured())
	{
		LogNotConfigured(TEXT("RegisterUser"));
		OnRegistrationComplete.Broadcast(FEPFResult::Failure(TEXT("TitleId not configured")), TEXT(""));
		return;
	}

	const UEPFSettings* Settings = GetSettings();

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("Username"), Username);
	Body->SetStringField(TEXT("Email"), Email);
	Body->SetStringField(TEXT("Password"), Password);
	Body->SetBoolField(TEXT("RequireBothUsernameAndEmail"), true);
	Body->SetStringField(TEXT("TitleId"), Settings->TitleId);

	const uint64 Attempt = BeginLogin();
	SendPlayFabRequestDetailed(
		TEXT("/Client/RegisterPlayFabUser"),
		Body,
		EEPFAuthMode::None,
		FOnPlayFabResponseDetailed::CreateLambda([this, Attempt](const FEPFResult& Result, TSharedPtr<FJsonObject> Response)
		{
			if (Attempt != PlayFabSession->LoginAttempt)
			{
				OnRegistrationComplete.Broadcast(Result, TEXT(""));
				return;
			}
			bLoginInFlight = false;
			const FEPFSessionBefore Before(*this);
			FString PlayFabId;
			if (Result.bSuccess && Response.IsValid())
			{
				// The previous user's silent refresh must not undo a successful registration.
				GetGameInstance()->GetTimerManager().ClearTimer(SessionRefreshTimer);
				LastLoginMethod = LM_None;
				SavedCredential1.Empty();
				SavedCredential2.Empty();
				CachedDisplayName.Empty();
				bNewlyCreated = true;
				PlayFabId = Response->GetStringField(TEXT("PlayFabId"));

				FEPFAuthContext AuthContext;
				AuthContext.PlayFabId = PlayFabId;
				AuthContext.SessionTicket = Response->GetStringField(TEXT("SessionTicket"));

				// Parse Entity Token if available
				const TSharedPtr<FJsonObject>* EntityTokenObj = nullptr;
				if (Response->TryGetObjectField(TEXT("EntityToken"), EntityTokenObj) && EntityTokenObj)
				{
					AuthContext.EntityToken = (*EntityTokenObj)->GetStringField(TEXT("EntityToken"));
					const TSharedPtr<FJsonObject>* EntityObj = nullptr;
					if ((*EntityTokenObj)->TryGetObjectField(TEXT("Entity"), EntityObj) && EntityObj)
					{
						AuthContext.EntityId = (*EntityObj)->GetStringField(TEXT("Id"));
						AuthContext.EntityType = (*EntityObj)->GetStringField(TEXT("Type"));
					}
				}

				SetSharedAuthContext(AuthContext);

				EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Registration successful"));
			}
			CompleteReauth(false);
			if (Result.bSuccess && Response.IsValid()) Before.Notify(*this);
			if (Attempt != PlayFabSession->LoginAttempt)
			{
				OnRegistrationComplete.Broadcast(FEPFResult::Failure(TEXT("PlayFab registration superseded"), TEXT("Cancelled")), TEXT(""));
				return;
			}
			OnRegistrationComplete.Broadcast(Result, PlayFabId);
		}), Attempt
	);

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::RegisterUser — Registering '%s'..."), *Username);
}

void UEPFAuthSubsystem::AddUsernamePassword(const FString& Username, const FString& Email, const FString& Password)
{
	if (Username.IsEmpty() || Password.IsEmpty()) { OnUsernamePasswordAdded.Broadcast(FEPFResult::Failure(TEXT("Username and password are required"))); return; }

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("Username"), Username);
	Body->SetStringField(TEXT("Email"), Email);
	Body->SetStringField(TEXT("Password"), Password);

	SendPlayFabRequestDetailed(TEXT("/Client/AddUsernamePassword"), Body, EEPFAuthMode::SessionTicket,
		FOnPlayFabResponseDetailed::CreateLambda([this](const FEPFResult& Result, TSharedPtr<FJsonObject>)
		{
			if (Result.bSuccess) EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Username/password added"));
			OnUsernamePasswordAdded.Broadcast(Result);
		}));
}

void UEPFAuthSubsystem::SendAccountRecoveryEmail(const FString& Email)
{
	if (!IsConfigured())
	{
		LogNotConfigured(TEXT("SendAccountRecoveryEmail"));
		OnAccountRecoveryEmailSent.Broadcast(FEPFResult::Failure(TEXT("TitleId not configured")));
		return;
	}

	const UEPFSettings* Settings = GetSettings();

	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("Email"), Email);
	Body->SetStringField(TEXT("TitleId"), Settings->TitleId);

	SendPlayFabRequestDetailed(TEXT("/Client/SendAccountRecoveryEmail"), Body, EEPFAuthMode::None,
		FOnPlayFabResponseDetailed::CreateLambda([this](const FEPFResult& Result, TSharedPtr<FJsonObject>)
		{
			if (Result.bSuccess) EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Recovery email sent"));
			OnAccountRecoveryEmailSent.Broadcast(Result);
		}));
}

void UEPFAuthSubsystem::UpdateDisplayName(const FString& DisplayName)
{
	TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("DisplayName"), DisplayName);

	SendPlayFabRequestDetailed(
		TEXT("/Client/UpdateUserTitleDisplayName"),
		Body,
		EEPFAuthMode::SessionTicket,
		FOnPlayFabResponseDetailed::CreateLambda([this, DisplayName](const FEPFResult& Result, TSharedPtr<FJsonObject> Response)
		{
			if (Result.bSuccess) 			{
				CachedDisplayName = DisplayName;
				EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Display name updated to '%s'"), *DisplayName);
			}
			else
			{
				EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAuthSubsystem — Failed to update display name to '%s'"), *DisplayName);
			}
			OnDisplayNameUpdated.Broadcast(Result, Result.bSuccess ? DisplayName : TEXT(""));
		})
	);
}

void UEPFAuthSubsystem::ResetSession()
{
	// Invalidate the attempt and account before waking waiters. Even a later sign-in
	// to the same player must not revive a request issued before logout.
	ClearSharedAuthContext();
	bLoginInFlight = false;
	FinishCredentialRequest();
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().ClearTimer(SessionRefreshTimer);
	}
	LastLoginMethod = LM_None;
	SavedCredential1.Empty();
	SavedCredential2.Empty();
	CachedDisplayName.Empty();
	bNewlyCreated = false;
	CompleteReauth(false);
}

void UEPFAuthSubsystem::Logout()
{
	if (bLoggingOut) return;
	TGuardValue<bool> Guard(bLoggingOut, true);
	const FEPFSessionBefore Before(*this);
	if (IsLoggedIn()) OnLoggingOut.Broadcast();
	ResetSession();
	Before.Notify(*this);
	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem::Logout — Session cleared"));
	OnLogoutComplete.Broadcast();
}

bool UEPFAuthSubsystem::IsLoggedIn() const
{
	return IsAuthenticated();
}

FString UEPFAuthSubsystem::GetDisplayName() const
{
	return CachedDisplayName;
}

bool UEPFAuthSubsystem::WasNewlyCreated() const
{
	return bNewlyCreated;
}

FString UEPFAuthSubsystem::GetEntityId() const
{
	return UEPFSubsystem::GetEntityId();
}

FString UEPFAuthSubsystem::GetEntityType() const
{
	return UEPFSubsystem::GetEntityType();
}

FString UEPFAuthSubsystem::GetEntityToken() const
{
	return UEPFSubsystem::GetEntityToken();
}

void UEPFAuthSubsystem::HandleLoginResponse(const FEPFResult& Result, TSharedPtr<FJsonObject> JsonResponse,
	FEPFLoginCredentials Credentials, uint64 Attempt)
{
	if (Attempt != PlayFabSession->LoginAttempt)
	{
		// CancelIfStale supplied the cancellation for this call context. Do not
		// complete another attempt's re-auth waiters or touch its credentials.
		OnLoginComplete.Broadcast(Result, TEXT(""));
		return;
	}
	bLoginInFlight = false;
	if (Result.bSuccess && JsonResponse.IsValid())
	{
		LastLoginMethod = Credentials.Method;
		SavedCredential1 = MoveTemp(Credentials.Credential1);
		SavedCredential2 = MoveTemp(Credentials.Credential2);
		CachedDisplayName.Empty();
		FEPFAuthContext AuthContext;
		AuthContext.SessionTicket = JsonResponse->GetStringField(TEXT("SessionTicket"));
		AuthContext.PlayFabId = JsonResponse->GetStringField(TEXT("PlayFabId"));
		bNewlyCreated = JsonResponse->GetBoolField(TEXT("NewlyCreated"));

		// Try to get display name from InfoResultPayload if available
		const TSharedPtr<FJsonObject>* InfoPayload = nullptr;
		if (JsonResponse->TryGetObjectField(TEXT("InfoResultPayload"), InfoPayload) && InfoPayload)
		{
			const TSharedPtr<FJsonObject>* AccountInfo = nullptr;
			if ((*InfoPayload)->TryGetObjectField(TEXT("AccountInfo"), AccountInfo) && AccountInfo)
			{
				const TSharedPtr<FJsonObject>* TitleInfo = nullptr;
				if ((*AccountInfo)->TryGetObjectField(TEXT("TitleInfo"), TitleInfo) && TitleInfo)
				{
					CachedDisplayName = (*TitleInfo)->GetStringField(TEXT("DisplayName"));
				}
			}
		}

		EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Login successful"));

		// Parse Entity Token for Entity API (Groups, Matchmaking)
		const TSharedPtr<FJsonObject>* EntityTokenObj = nullptr;
		if (JsonResponse->TryGetObjectField(TEXT("EntityToken"), EntityTokenObj) && EntityTokenObj)
		{
			AuthContext.EntityToken = (*EntityTokenObj)->GetStringField(TEXT("EntityToken"));
			const TSharedPtr<FJsonObject>* EntityObj = nullptr;
			if ((*EntityTokenObj)->TryGetObjectField(TEXT("Entity"), EntityObj) && EntityObj)
			{
				AuthContext.EntityId = (*EntityObj)->GetStringField(TEXT("Id"));
				AuthContext.EntityType = (*EntityObj)->GetStringField(TEXT("Type"));
			}
		}

		const FEPFSessionBefore Before(*this);
		SetSharedAuthContext(AuthContext);

		// Start session refresh timer on successful login
		StartSessionRefreshTimer();

		// Before OnLoginComplete: a request replayed by a waiter must go out against the token
		// this response just installed, not race whatever a login listener starts doing.
		CompleteReauth(true);
		Before.Notify(*this);
		if (Attempt != PlayFabSession->LoginAttempt)
		{
			OnLoginComplete.Broadcast(FEPFResult::Failure(TEXT("PlayFab login superseded"), TEXT("Cancelled")), TEXT(""));
			return;
		}
		OnLoginComplete.Broadcast(FEPFResult::Success(), AuthContext.PlayFabId);
	}
	else
	{
		const FString ErrorMessage = !Result.ErrorMessage.IsEmpty()
			? Result.ErrorMessage
			: (JsonResponse.IsValid() ? JsonResponse->GetStringField(TEXT("errorMessage")) : TEXT("Unknown error"));
		const FString LoginIdentifierLabel = GetLoginIdentifierLabel(Credentials.Method);
		const FString LoginIdentifierValue = GetLoginIdentifierValueForLog(Credentials.Method, Credentials.Credential1);
		EF_LOG(
			ExtendedPlayFab,
			Warning,
			TEXT("EPFAuthSubsystem — Login failed [%s] %s=%s: %s"),
			GetLoginMethodName(Credentials.Method),
			*LoginIdentifierLabel,
			*LoginIdentifierValue,
			*ErrorMessage
		);
		CompleteReauth(false);
		OnLoginComplete.Broadcast(Result.bSuccess ? Result : FEPFResult::Failure(ErrorMessage), TEXT(""));
	}
}


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// Session Refresh
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━

void UEPFAuthSubsystem::SetAutoSessionRefresh(bool bEnabled)
{
	bAutoRefreshEnabled = bEnabled;
	if (!bEnabled)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			GI->GetTimerManager().ClearTimer(SessionRefreshTimer);
		}
	}
	else if (IsAuthenticated() && !SessionRefreshTimer.IsValid())
	{
		StartSessionRefreshTimer();
	}
}

void UEPFAuthSubsystem::StartSessionRefreshTimer()
{
	if (!bAutoRefreshEnabled) return;

	UGameInstance* GI = GetGameInstance();
	if (!GI) return;

	// PlayFab session tickets expire after 24 hours.
	// Refresh every 30 minutes to stay well within the window.
	GI->GetTimerManager().SetTimer(
		SessionRefreshTimer,
		this,
		&UEPFAuthSubsystem::RefreshSession,
		1800.0f, // 30 min
		true     // looping
	);

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAuthSubsystem — Session refresh timer started (30 min interval)"));
}

void UEPFAuthSubsystem::RefreshSession()
{
	if (!IsAuthenticated() || bLoginInFlight || bCredentialRequestInFlight) return;

	// Prefer a freshly minted credential. This is the difference between a refresh that works
	// and one that only looks like it does: a Steam auth ticket is spent by the login it was
	// minted for, so replaying SavedCredential1 re-authenticates with something PlayFab rejects.
	// Without a provider, only reusable credentials can refresh the session.
	if (CredentialProvider.IsBound())
	{
		RequestCredentialsAndLogin(TEXT("session refresh"));
		return;
	}

	if (!CanReauthenticate())
	{
		EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAuthSubsystem::RefreshSession — No reusable credentials, cannot refresh"));
		return;
	}

	const FString LoginIdentifierLabel = GetLoginIdentifierLabel(LastLoginMethod);
	const FString LoginIdentifierValue = GetLoginIdentifierValueForLog(LastLoginMethod, SavedCredential1);
	EF_LOG(
		ExtendedPlayFab,
		Log,
		TEXT("EPFAuthSubsystem::RefreshSession — Silently re-authenticating with %s [%s=%s]..."),
		GetLoginMethodName(LastLoginMethod),
		*LoginIdentifierLabel,
		*LoginIdentifierValue
	);

	switch (LastLoginMethod)
	{
	case LM_CustomId:
	case LM_DeviceId:
		LoginWithCustomId(SavedCredential1);
		break;
	case LM_Email:
		LoginWithEmail(SavedCredential1, SavedCredential2);
		break;
	case LM_PlayFab:
		LoginWithPlayFab(SavedCredential1, SavedCredential2);
		break;
	default:
		break;
	}
}
