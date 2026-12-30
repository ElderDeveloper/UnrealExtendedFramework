// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAuthSubsystem.h"

#include "Credentials/EFCredentialStore.h"
#include "Dom/JsonObject.h"
#include "EFBAppCheckSubsystem.h"
#include "EFBAppSubsystem.h"
#include "EFBAuthorizers.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBJwtDecode.h"
#include "EFBLog.h"
#include "EFBMessages.h"
#include "EFBSettings.h"
#include "EFBTags.h"
#include "Engine/GameInstance.h"
#include "Native/EFBNativeBackends.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Rest/EFBRestAuthBackend.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Subsystems/EFSubsystems.h"

namespace EFBAuthPrivate
{
	FString SessionStoreService(const FString& ProjectId)
	{
		return FString::Printf(TEXT("UnrealExtendedFirebase.%s"), *ProjectId);
	}
}

UEFBAuthSubsystem* UEFBAuthSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBAuthSubsystem>(WorldContextObject);
}

void UEFBAuthSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();

	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		ResumeDelegateHandle = App->OnClockGapOrResume.AddUObject(this, &UEFBAuthSubsystem::MarkTokenStale);
		RewireAppRestAuthorizer();

		// Re-wire REST authorizer once App becomes Ready so live ApiKey from InitializeApp/ConfigureForTesting is picked up.
		TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
		App->WhenReady([WeakObj](const FEFBError& Err)
		{
			if (UEFBAuthSubsystem* Self = WeakObj.Get())
			{
				if (Err.IsOk())
				{
					Self->RewireAppRestAuthorizer();
				}
			}
		});

		const UEFBSettings* Settings = UEFBSettings::Get();
		if (Settings && Settings->bPersistRestSession && App->IsReady() && App->GetActiveBackend() != EEFBActiveBackend::Native)
		{
			TryRestoreSavedSession();
		}
		if (Settings && Settings->bAutoLoginOnStart)
		{
			// Auto-login waits one tick after start-up so game code can bind credential providers (§8.2, §11.5).
			AutoLoginTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakObj](float)
			{
				if (UEFBAuthSubsystem* Self = WeakObj.Get())
				{
					Self->AutoLoginTickerHandle.Reset();
					if (!Self->IsSignedIn())
					{
						if (Self->CredentialProvider || Self->OnCredentialRequested.IsBound())
						{
							Self->RequestSignInFromCredentialProvider();
						}
						else
						{
							Self->SignInAnonymously(nullptr);
						}
					}
				}
				return false;
			}), 0.f);
		}
	}
}

void UEFBAuthSubsystem::Deinitialize()
{
	if (AutoLoginTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutoLoginTickerHandle);
		AutoLoginTickerHandle.Reset();
	}
	if (CredentialTimeoutHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(CredentialTimeoutHandle);
		CredentialTimeoutHandle.Reset();
	}
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (ResumeDelegateHandle.IsValid())
		{
			App->OnClockGapOrResume.Remove(ResumeDelegateHandle);
			ResumeDelegateHandle.Reset();
		}
	}

	FlushPendingTokenWaiters(FEFBError::Cancelled(EEFBService::Auth), FString());
	bCredentialRequestInFlight = false;
	TArray<FOnUserResult> CredWaiters = MoveTemp(PendingCredentialSignInWaiters);
	PendingCredentialSignInWaiters.Reset();
	for (FOnUserResult& W : CredWaiters)
	{
		if (W) W(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
	}

	for (const FAuthListenerEntry& E : AuthListeners)
	{
		if (E.ActiveFlag.IsValid()) E.ActiveFlag->store(false, std::memory_order_release);
	}
	for (const FTokenListenerEntry& E : TokenListeners)
	{
		if (E.ActiveFlag.IsValid()) E.ActiveFlag->store(false, std::memory_order_release);
	}
	AuthListeners.Reset();
	TokenListeners.Reset();
	Backend.Reset();

	Super::Deinitialize();
}

void UEFBAuthSubsystem::SetBackend(TSharedPtr<IEFBAuthBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
	RewireAppRestAuthorizer();
}

TSharedPtr<IEFBAuthBackend> UEFBAuthSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid())
	{
		return Backend;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady())
	{
		return nullptr;
	}
	if (App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		Backend = EFBNativeBackends::CreateAuthBackend(App->GetAppName(), App->GetEmulatorConfig(), ServiceCore.ToSharedRef());
		if (Backend.IsValid() && Backend->IsNativeBackend())
		{
			TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
			Backend->SetNativeAuthCallbacks(
				[WeakObj](const FEFBUser& NativeUser, bool bNativeSignedIn)
				{
					UEFBAuthSubsystem* Self = WeakObj.Get();
					if (!Self || !Self->ServiceCore->IsAlive() || Self->bSignInInProgress) return;
					if (bNativeSignedIn && (!Self->bSignedIn || Self->CurrentUser.Uid != NativeUser.Uid))
					{
						FEFBAuthSessionData Restored;
						Restored.User = NativeUser;
						Self->ApplyNewSession(Restored, Self->bSignedIn ? EEFBAuthStateReason::AccountChanged : EEFBAuthStateReason::RestoredSession);
					}
					else if (!bNativeSignedIn && Self->bSignedIn)
					{
						Self->EndSessionInternal(EEFBAuthStateReason::SessionExpired, /*bDeletePersisted=*/false);
					}
				},
				[WeakObj](const FString& Token, const FDateTime& ExpirationUtc)
				{
					UEFBAuthSubsystem* Self = WeakObj.Get();
					if (!Self || !Self->ServiceCore->IsAlive() || !Self->bSignedIn || Token.IsEmpty()) return;
					if (Self->CurrentIdToken != Token)
					{
						Self->CurrentIdToken = Token;
						Self->IdTokenExpiresAtUtc = ExpirationUtc;
						const UEFBAppSubsystem* AppPtr = Self->GetAppSubsystem();
						const double NowMono = AppPtr ? AppPtr->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
						const FDateTime NowUtc = AppPtr ? AppPtr->GetClock()->NowUtc() : FDateTime::UtcNow();
						const double Remain = ExpirationUtc.GetTicks() > 0 ? FMath::Max(60.0, (ExpirationUtc - NowUtc).GetTotalSeconds()) : 3600.0;
						Self->IdTokenExpiresAtMonotonic = NowMono + Remain;
						Self->bTokenMarkedStale = false;
						FEFBTokenRefreshedMessage TokMsg;
						TokMsg.ExpirationTimeUtc = Self->IdTokenExpiresAtUtc;
						Self->BroadcastFirebaseMessage(EFBTags::AuthTokenRefreshed, TokMsg);
						Self->NotifyTokenListeners();
					}
				});
		}
	}
	if (!Backend.IsValid())
	{
		Backend = MakeShared<FEFBRestAuthBackend>(App->GetActiveOptions().ApiKey, App->GetRestClient());
	}
	RewireAppRestAuthorizer();
	return Backend;
}

void UEFBAuthSubsystem::RewireAppRestAuthorizer()
{
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		return;
	}

	TWeakObjectPtr<UEFBAuthSubsystem> WeakAuth(this);
	TWeakObjectPtr<UEFBAppSubsystem> WeakApp(App);

	TSharedRef<FEFBDelegateAuthorizer> Authorizer = MakeShared<FEFBDelegateAuthorizer>();
	Authorizer->ApiKey = App->GetActiveOptions().ApiKey;
	Authorizer->bDatabaseUseQueryAuth = true;
	Authorizer->bStorageUseFirebaseScheme = true;
	Authorizer->bAllowUnauthenticated = true;

	Authorizer->TokenProvider = [WeakAuth](bool bForceRefresh, TFunction<void(const FEFBError&, const FString&)> Cb)
	{
		UEFBAuthSubsystem* Auth = WeakAuth.Get();
		if (!Auth)
		{
			if (Cb) Cb(FEFBError::Cancelled(EEFBService::Auth), FString());
			return;
		}
		if (!Auth->IsSignedIn() && !Auth->IsAuthTransitionInProgress())
		{
			if (Cb) Cb(FEFBError::NotSignedIn(EEFBService::Auth), FString());
			return;
		}
		Auth->GetIdToken(bForceRefresh, MoveTemp(Cb));
	};

	Authorizer->AppCheckProvider = [WeakApp](bool bForceRefresh, bool bLimitedUse, TFunction<void(const FEFBError&, const FString&)> Cb)
	{
		UEFBAppSubsystem* AppPtr = WeakApp.Get();
		if (!AppPtr)
		{
			if (Cb) Cb(FEFBError::Ok(EEFBService::AppCheck), FString());
			return;
		}
		if (UGameInstance* GI = AppPtr->GetGameInstance())
		{
			if (UEFBAppCheckSubsystem* AppCheck = GI->GetSubsystem<UEFBAppCheckSubsystem>())
			{
				if (bLimitedUse)
				{
					AppCheck->GetLimitedUseAppCheckToken(MoveTemp(Cb));
				}
				else
				{
					AppCheck->GetAppCheckToken(bForceRefresh, MoveTemp(Cb));
				}
				return;
			}
		}
		if (Cb) Cb(FEFBError::Ok(EEFBService::AppCheck), FString());
	};

	App->ConfigureRestAuthorizer(Authorizer);
}

void UEFBAuthSubsystem::MarkTokenStale()
{
	if (bSignedIn)
	{
		bTokenMarkedStale = true;
	}
}

void UEFBAuthSubsystem::ApplyNewSession(const FEFBAuthSessionData& Session, EEFBAuthStateReason Reason)
{
	const bool bSwitchingUser = bSignedIn
		&& !CurrentUser.Uid.IsEmpty()
		&& !Session.User.Uid.IsEmpty()
		&& !CurrentUser.Uid.Equals(Session.User.Uid, ESearchCase::CaseSensitive);

	if (bSwitchingUser)
	{
		// Clean up outgoing user's listeners, REST ops, and queued platform writes before switching (§11.5, D18).
		const UEFBSettings* Settings = UEFBSettings::Get();
		const bool bClearCache = Settings ? Settings->bClearFirestoreCacheOnSignOut : false;
		if (UEFBAppSubsystem* App = GetAppSubsystem())
		{
			App->NotifyBeforeSignOut(bClearCache);
		}
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UEFPlatformSubsystem* Platform = GI->GetSubsystem<UEFPlatformSubsystem>())
			{
				Platform->DiscardQueuedWritesForProvider(TEXT("Firebase"), CurrentUser.Uid);
			}
		}
		CurrentRefreshToken.Empty();
		CurrentAccountFingerprint.Empty();
	}

	ServiceCore->AdvanceSessionGeneration();
	bSignedIn = true;
	bSignInInProgress = false;
	bTokenRefreshInProgress = false;
	bTokenMarkedStale = false;
	ConsecutiveRefreshFailures = 0;
	RefreshBackoffUntilMonotonic = 0.0;

	CurrentUser = Session.User;
	CurrentIdToken = Session.IdToken;
	if (!Session.RefreshToken.IsEmpty())
	{
		CurrentRefreshToken = Session.RefreshToken;
	}
	if (!Session.AccountFingerprint.IsEmpty())
	{
		CurrentAccountFingerprint = Session.AccountFingerprint;
	}

	// Decode claims from JWT if CustomClaimsJson not already populated (§8.2)
	FEFBDecodedJwt Decoded;
	if (EFBJwtDecode::DecodeUnverified(CurrentIdToken, Decoded))
	{
		if (CurrentUser.Uid.IsEmpty()) CurrentUser.Uid = Decoded.Subject;
		if (CurrentUser.CustomClaimsJson.IsEmpty()) CurrentUser.CustomClaimsJson = Decoded.CustomClaimsJson;
	}

	const UEFBAppSubsystem* App = GetAppSubsystem();
	const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
	const FDateTime NowUtc = App ? App->GetClock()->NowUtc() : FDateTime::UtcNow();
	const int64 LifetimeSec = FMath::Max<int64>(60, Session.ExpiresInSeconds);
	IdTokenExpiresAtMonotonic = NowMono + static_cast<double>(LifetimeSec);
	IdTokenExpiresAtUtc = NowUtc + FTimespan::FromSeconds(static_cast<double>(LifetimeSec));

	PersistSession();
	FlushPendingTokenWaiters(FEFBError::Ok(EEFBService::Auth), CurrentIdToken);

	FEFBAuthStateMessage Msg;
	Msg.ProviderId = CurrentUser.ProviderId;
	Msg.bIsAnonymous = CurrentUser.bIsAnonymous;
	Msg.Reason = Reason;
	BroadcastFirebaseMessage(EFBTags::AuthSignedIn, Msg);

	NotifyAuthListeners(Reason);
	NotifyTokenListeners();
}

void UEFBAuthSubsystem::EndSessionInternal(EEFBAuthStateReason Reason, bool bDeletePersisted)
{
	const FString PreviousUid = CurrentUser.Uid;
	const FString PreviousProvider = CurrentUser.ProviderId;
	const bool bWasAnonymous = CurrentUser.bIsAnonymous;
	const bool bWasSignedIn = bSignedIn;

	// Safe sign-out order (§11.5):
	// 1. Notify services so listeners end with Cancelled and in-flight ops stop
	const UEFBSettings* Settings = UEFBSettings::Get();
	const bool bClearCache = Settings ? Settings->bClearFirestoreCacheOnSignOut : false;
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		App->NotifyBeforeSignOut(bClearCache);
	}

	// 2. Other providers can have a user with the same ID.
	if (!PreviousUid.IsEmpty())
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UEFPlatformSubsystem* Platform = GI->GetSubsystem<UEFPlatformSubsystem>())
			{
				Platform->DiscardQueuedWritesForProvider(TEXT("Firebase"), PreviousUid);
			}
		}
	}

	// 3. Sign out native backend (creating it if needed so persisted SDK sessions are cleared even on first call)
	if (!Backend.IsValid())
	{
		if (UEFBAppSubsystem* App = GetAppSubsystem(); App && App->IsReady() && App->GetActiveBackend() == EEFBActiveBackend::Native)
		{
			GetOrCreateBackend();
		}
	}
	if (Backend.IsValid())
	{
		Backend->SignOutNative();
	}

	// 4. Advance session generation & clear session state
	ServiceCore->AdvanceSessionGeneration();
	bSignedIn = false;
	bSignInInProgress = false;
	bTokenRefreshInProgress = false;
	bTokenMarkedStale = false;
	CurrentUser = FEFBUser();
	CurrentIdToken.Empty();
	CurrentRefreshToken.Empty();
	CurrentAccountFingerprint.Empty();
	IdTokenExpiresAtMonotonic = 0.0;
	IdTokenExpiresAtUtc = FDateTime();

	if (bDeletePersisted)
	{
		DeletePersistedSession();
	}

	FlushPendingTokenWaiters(FEFBError::NotSignedIn(EEFBService::Auth), FString());

	if (bWasSignedIn)
	{
		FEFBAuthStateMessage Msg;
		Msg.ProviderId = PreviousProvider;
		Msg.bIsAnonymous = bWasAnonymous;
		Msg.Reason = Reason;
		BroadcastFirebaseMessage(EFBTags::AuthSignedOut, Msg);
		NotifyAuthListeners(Reason);
	}
}

void UEFBAuthSubsystem::SignOut()
{
	if (!ValidateGameThread(nullptr))
	{
		return;
	}
	EndSessionInternal(EEFBAuthStateReason::Requested, /*bDeletePersisted=*/true);
}

void UEFBAuthSubsystem::PersistSession() const
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!Settings || !Settings->bPersistRestSession || !App || App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		return;
	}
	if (CurrentRefreshToken.IsEmpty() || App->GetActiveOptions().ProjectId.IsEmpty())
	{
		return;
	}

	const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("refreshToken"), CurrentRefreshToken);
	Obj->SetStringField(TEXT("uid"), CurrentUser.Uid);
	Obj->SetStringField(TEXT("providerId"), CurrentUser.ProviderId);
	Obj->SetBoolField(TEXT("isAnonymous"), CurrentUser.bIsAnonymous);
	Obj->SetStringField(TEXT("email"), CurrentUser.Email);
	Obj->SetStringField(TEXT("displayName"), CurrentUser.DisplayName);
	Obj->SetStringField(TEXT("fingerprint"), CurrentAccountFingerprint);

	FEFCredentialStore::SaveForGame(
		EFBAuthPrivate::SessionStoreService(App->GetActiveOptions().ProjectId),
		App->GetAppName(),
		EFBCodecs::SerializeJsonObject(Obj));
}

void UEFBAuthSubsystem::DeletePersistedSession() const
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || App->GetActiveOptions().ProjectId.IsEmpty())
	{
		return;
	}
	FEFCredentialStore::DeleteForGame(
		EFBAuthPrivate::SessionStoreService(App->GetActiveOptions().ProjectId),
		App->GetAppName());
}

bool UEFBAuthSubsystem::TryRestoreSavedSession(const FString& OptionalFingerprint)
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || App->GetActiveOptions().ProjectId.IsEmpty() || App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		return false;
	}

	// If already signed in with a different platform fingerprint, sign out cleanly (§11.5).
	if (bSignedIn && !OptionalFingerprint.IsEmpty() && !CurrentAccountFingerprint.IsEmpty() && OptionalFingerprint != CurrentAccountFingerprint)
	{
		EndSessionInternal(EEFBAuthStateReason::AccountChanged, /*bDeletePersisted=*/true);
		return false;
	}

	FString StoredJson;
	if (!FEFCredentialStore::LoadForGame(
		EFBAuthPrivate::SessionStoreService(App->GetActiveOptions().ProjectId),
		App->GetAppName(),
		StoredJson) || StoredJson.IsEmpty())
	{
		return false;
	}

	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(StoredJson);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		return false;
	}

	FString SavedRefresh, SavedUid, SavedProvider, SavedFp;
	Obj->TryGetStringField(TEXT("refreshToken"), SavedRefresh);
	Obj->TryGetStringField(TEXT("uid"), SavedUid);
	Obj->TryGetStringField(TEXT("providerId"), SavedProvider);
	Obj->TryGetStringField(TEXT("fingerprint"), SavedFp);

	// Account fingerprint check (§11.5): never inherit another platform account's saved session!
	if (!OptionalFingerprint.IsEmpty() && !SavedFp.IsEmpty() && OptionalFingerprint != SavedFp)
	{
		UE_LOG(LogExtendedFirebase, Warning, TEXT("Saved REST session belongs to a different platform account fingerprint; signing out saved session."));
		if (bSignedIn)
		{
			EndSessionInternal(EEFBAuthStateReason::AccountChanged, /*bDeletePersisted=*/true);
		}
		else
		{
			DeletePersistedSession();
		}
		return false;
	}

	if (SavedRefresh.IsEmpty() || SavedUid.IsEmpty())
	{
		return false;
	}

	// Restored session starts signed in with stale/empty ID token so offline launches still recognize the user (§11.5).
	ServiceCore->AdvanceSessionGeneration();
	bSignedIn = true;
	CurrentUser = FEFBUser();
	CurrentUser.Uid = SavedUid;
	CurrentUser.ProviderId = SavedProvider;
	Obj->TryGetBoolField(TEXT("isAnonymous"), CurrentUser.bIsAnonymous);
	Obj->TryGetStringField(TEXT("email"), CurrentUser.Email);
	Obj->TryGetStringField(TEXT("displayName"), CurrentUser.DisplayName);
	CurrentRefreshToken = SavedRefresh;
	CurrentAccountFingerprint = SavedFp;
	CurrentIdToken.Empty();
	IdTokenExpiresAtMonotonic = 0.0;
	bTokenMarkedStale = true;

	FEFBAuthStateMessage Msg;
	Msg.ProviderId = CurrentUser.ProviderId;
	Msg.bIsAnonymous = CurrentUser.bIsAnonymous;
	Msg.Reason = EEFBAuthStateReason::RestoredSession;
	BroadcastFirebaseMessage(EFBTags::AuthSignedIn, Msg);
	NotifyAuthListeners(EEFBAuthStateReason::RestoredSession);
	return true;
}

void UEFBAuthSubsystem::SignInAnonymously(FOnUserResult OnDone, const FEFBSignInOptions& Options)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Auth,
		[WeakObj, OnDone, Options]() { if (UEFBAuthSubsystem* Self = WeakObj.Get()) Self->SignInAnonymously(OnDone, Options); else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser()); },
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }))
	{
		return;
	}

	// REST restores saved anonymous session instead of creating a duplicate user on every launch (§8.2)
	if (!bSignedIn && App->GetActiveBackend() == EEFBActiveBackend::Rest)
	{
		if (TryRestoreSavedSession(Options.AccountFingerprint))
		{
			GetIdToken(true, [WeakObj, OnDone = MoveTemp(OnDone)](const FEFBError& TokErr, const FString&) mutable
			{
				UEFBAuthSubsystem* Self = WeakObj.Get();
				if (!Self || !Self->ServiceCore->IsAlive()) return;
				if (TokErr.IsOk())
				{
					if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Self->CurrentUser);
					return;
				}
				if (OnDone) OnDone(TokErr, FEFBUser());
			});
			return;
		}
	}

	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	bSignInInProgress = true;
	const int64 Gen = ServiceCore->GetSessionGeneration();
	BE->SignInAnonymously(Options, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		Self->bSignInInProgress = false;
		if (!Err.IsOk())
		{
			Self->FlushPendingTokenWaiters(Err, FString());
			if (OnDone) OnDone(Err, FEFBUser());
			return;
		}
		Self->ApplyNewSession(Session, EEFBAuthStateReason::NewSignIn);
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Self->CurrentUser);
	});
}

void UEFBAuthSubsystem::SignInWithEmailPassword(const FString& Email, const FString& Password, FOnUserResult OnDone, const FEFBSignInOptions& Options)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	const FEFBError EmailErr = EFBChecks::ValidateEmailSyntax(Email);
	if (!EmailErr.IsOk() || Password.IsEmpty())
	{
		DeferError(!EmailErr.IsOk() ? EmailErr : FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Password cannot be empty.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Auth,
		[WeakObj, Email, Password, OnDone, Options]() { if (UEFBAuthSubsystem* Self = WeakObj.Get()) Self->SignInWithEmailPassword(Email, Password, OnDone, Options); else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser()); },
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }))
	{
		return;
	}

	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	bSignInInProgress = true;
	const int64 Gen = ServiceCore->GetSessionGeneration();
	BE->SignInWithEmailPassword(Email, Password, Options, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		Self->bSignInInProgress = false;
		if (!Err.IsOk())
		{
			Self->FlushPendingTokenWaiters(Err, FString());
			if (OnDone) OnDone(Err, FEFBUser());
			return;
		}
		Self->ApplyNewSession(Session, EEFBAuthStateReason::NewSignIn);
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Self->CurrentUser);
	});
}

void UEFBAuthSubsystem::CreateUserWithEmailPassword(const FString& Email, const FString& Password, FOnUserResult OnDone, const FEFBSignInOptions& Options)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	const FEFBError EmailErr = EFBChecks::ValidateEmailSyntax(Email);
	if (!EmailErr.IsOk() || Password.Len() < 6)
	{
		DeferError(!EmailErr.IsOk() ? EmailErr : FEFBError::Make(EEFBService::Auth, EFBResultCodes::WeakPassword, TEXT("Password must be at least 6 characters.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Auth,
		[WeakObj, Email, Password, OnDone, Options]() { if (UEFBAuthSubsystem* Self = WeakObj.Get()) Self->CreateUserWithEmailPassword(Email, Password, OnDone, Options); else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser()); },
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }))
	{
		return;
	}

	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	bSignInInProgress = true;
	const int64 Gen = ServiceCore->GetSessionGeneration();
	BE->CreateUserWithEmailPassword(Email, Password, Options, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		Self->bSignInInProgress = false;
		if (!Err.IsOk())
		{
			Self->FlushPendingTokenWaiters(Err, FString());
			if (OnDone) OnDone(Err, FEFBUser());
			return;
		}
		Self->ApplyNewSession(Session, EEFBAuthStateReason::NewSignIn);
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Self->CurrentUser);
	});
}

void UEFBAuthSubsystem::SignInWithCustomToken(const FString& CustomToken, FOnUserResult OnDone, const FEFBSignInOptions& Options)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (CustomToken.IsEmpty())
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom token cannot be empty.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Auth,
		[WeakObj, CustomToken, OnDone, Options]() { if (UEFBAuthSubsystem* Self = WeakObj.Get()) Self->SignInWithCustomToken(CustomToken, OnDone, Options); else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser()); },
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }))
	{
		return;
	}

	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	bSignInInProgress = true;
	const int64 Gen = ServiceCore->GetSessionGeneration();
	BE->SignInWithCustomToken(CustomToken, Options, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		Self->bSignInInProgress = false;
		if (!Err.IsOk())
		{
			Self->FlushPendingTokenWaiters(Err, FString());
			if (OnDone) OnDone(Err, FEFBUser());
			return;
		}
		Self->ApplyNewSession(Session, EEFBAuthStateReason::NewSignIn);
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Self->CurrentUser);
	});
}

void UEFBAuthSubsystem::SignInWithCredential(const FEFBCredential& Credential, FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Auth,
		[WeakObj, Credential, OnDone]() { if (UEFBAuthSubsystem* Self = WeakObj.Get()) Self->SignInWithCredential(Credential, OnDone); else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser()); },
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }))
	{
		return;
	}

	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	bSignInInProgress = true;
	const int64 Gen = ServiceCore->GetSessionGeneration();
	BE->SignInWithCredential(Credential, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		Self->bSignInInProgress = false;
		if (!Err.IsOk())
		{
			Self->FlushPendingTokenWaiters(Err, FString());
			if (OnDone) OnDone(Err, FEFBUser());
			return;
		}
		Self->ApplyNewSession(Session, EEFBAuthStateReason::NewSignIn);
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Self->CurrentUser);
	});
}

void UEFBAuthSubsystem::LinkWithCredential(const FEFBCredential& Credential, FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (!bSignedIn)
	{
		DeferError(FEFBError::NotSignedIn(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, Credential, OnDone = MoveTemp(OnDone)](const FEFBError& TokErr, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		if (!TokErr.IsOk()) { if (OnDone) OnDone(TokErr, FEFBUser()); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth), FEFBUser()); return; }

		BE->LinkWithCredential(Token, Credential, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen)
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
				return;
			}
			if (!Err.IsOk()) { if (OnDone) OnDone(Err, FEFBUser()); return; }
			Inner->ApplyNewSession(Session, EEFBAuthStateReason::Linked);
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Inner->CurrentUser);
		});
	});
}

void UEFBAuthSubsystem::Reauthenticate(const FEFBCredential& Credential, FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (!bSignedIn)
	{
		DeferError(FEFBError::NotSignedIn(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}

	const int64 Gen = ServiceCore->GetSessionGeneration();
	const FString ExpectedUid = CurrentUser.Uid;
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, ExpectedUid, Credential, OnDone = MoveTemp(OnDone)](const FEFBError& TokErr, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		if (!TokErr.IsOk()) { if (OnDone) OnDone(TokErr, FEFBUser()); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth), FEFBUser()); return; }

		BE->Reauthenticate(Token, Credential, [WeakObj, Gen, ExpectedUid, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBAuthSessionData& Session) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen)
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
				return;
			}
			if (!Err.IsOk()) { if (OnDone) OnDone(Err, FEFBUser()); return; }
			if (!ExpectedUid.IsEmpty() && !Session.User.Uid.IsEmpty() && Session.User.Uid != ExpectedUid)
			{
				if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::InvalidCredentials, TEXT("Reauthentication credential belongs to a different user.")), FEFBUser());
				return;
			}
			Inner->ApplyNewSession(Session, EEFBAuthStateReason::NewSignIn);
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Inner->CurrentUser);
		});
	});
}

void UEFBAuthSubsystem::UnlinkProvider(const FString& ProviderId, FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (!bSignedIn)
	{
		DeferError(FEFBError::NotSignedIn(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, ProviderId, OnDone = MoveTemp(OnDone)](const FEFBError& TokErr, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		if (!TokErr.IsOk()) { if (OnDone) OnDone(TokErr, FEFBUser()); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth), FEFBUser()); return; }

		BE->UnlinkProvider(Token, ProviderId, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBUser& Updated) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen)
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
				return;
			}
			if (Err.IsOk())
			{
				const FString PrevClaims = Inner->CurrentUser.CustomClaimsJson;
				const FString PrevUid = Inner->CurrentUser.Uid;
				Inner->CurrentUser = Updated;
				if (Inner->CurrentUser.Uid.IsEmpty()) Inner->CurrentUser.Uid = PrevUid;
				if (Inner->CurrentUser.CustomClaimsJson.IsEmpty()) Inner->CurrentUser.CustomClaimsJson = PrevClaims;
				Inner->PersistSession();
			}
			if (OnDone) OnDone(Err, Inner->CurrentUser);
		});
	});
}

void UEFBAuthSubsystem::GetIdToken(bool bForceRefresh, FOnTokenResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;

	// If a sign-in is in progress, queue behind it (§11.4)
	if (bSignInInProgress)
	{
		PendingTokenWaiters.Add(MoveTemp(OnDone));
		return;
	}

	if (!bSignedIn)
	{
		DeferError(FEFBError::NotSignedIn(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}

	const UEFBSettings* Settings = UEFBSettings::Get();
	const bool bAutoRefresh = !Settings || Settings->bAutoRefreshIdToken;
	const double Margin = Settings ? Settings->IdTokenRefreshMarginSeconds : 300.0;
	const UEFBAppSubsystem* App = GetAppSubsystem();
	const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();

	const bool bWithinValidWindow = !CurrentIdToken.IsEmpty()
		&& (!bAutoRefresh || (!bTokenMarkedStale && NowMono < (IdTokenExpiresAtMonotonic - Margin)));

	if (!bForceRefresh && bWithinValidWindow)
	{
		const FString Cached = CurrentIdToken;
		DeferError(FEFBError::Ok(EEFBService::Auth), [Cached, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
		{
			if (OnDone) OnDone(E, Cached);
		});
		return;
	}

	const bool bIsNative = Backend.IsValid() && Backend->IsNativeBackend();
	if (!bIsNative && CurrentRefreshToken.IsEmpty())
	{
		if (!CurrentIdToken.IsEmpty() && !bForceRefresh)
		{
			const FString Cached = CurrentIdToken;
			DeferError(FEFBError::Ok(EEFBService::Auth), [Cached, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, Cached); });
			return;
		}
		DeferError(FEFBError::Make(EEFBService::Auth, EFBResultCodes::SessionExpired, TEXT("No refresh token available.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}

	if (!bForceRefresh && NowMono < RefreshBackoffUntilMonotonic)
	{
		DeferError(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unavailable, TEXT("ID token refresh is in backoff after network failure."), true),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}

	PendingTokenWaiters.Add(MoveTemp(OnDone));
	if (bTokenRefreshInProgress)
	{
		return;
	}

	bTokenRefreshInProgress = true;
	StartTokenRefresh(ServiceCore->GetSessionGeneration());
}

void UEFBAuthSubsystem::StartTokenRefresh(int64 ExpectedGeneration)
{
	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
		DeferError(FEFBError::NotConfigured(EEFBService::Auth), [WeakObj, ExpectedGeneration](const FEFBError& Err)
		{
			UEFBAuthSubsystem* Self = WeakObj.Get();
			if (!Self || !Self->ServiceCore->IsAlive()) return;
			if (Self->ServiceCore->GetSessionGeneration() != ExpectedGeneration) return;
			Self->FinishTokenRefresh(Err, FString());
		});
		return;
	}

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	BE->RefreshIdToken(CurrentRefreshToken, [WeakObj, ExpectedGeneration](const FEFBError& Err, const FString& NewId, const FString& NewRefresh, int64 ExpiresIn)
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != ExpectedGeneration)
		{
			// Stale refresh from an older session generation: do NOT touch the new session's state or waiters!
			return;
		}

		if (!Err.IsOk())
		{
			Self->bTokenRefreshInProgress = false;
			// Terminal session error ends the session; network errors keep session and back off (§11.5).
			if (EFBErrorMapper::IsTerminalAuthSessionError(Err.Reason) || EFBErrorMapper::IsTerminalAuthSessionError(Err.Result.Code))
			{
				const EEFBAuthStateReason EndReason =
					Err.HasCode(EFBResultCodes::UserDisabled) ? EEFBAuthStateReason::UserDisabled :
					Err.HasCode(EFBResultCodes::UserNotFound) ? EEFBAuthStateReason::UserDeleted :
					EEFBAuthStateReason::SessionExpired;
				Self->FlushPendingTokenWaiters(Err, FString());
				Self->EndSessionInternal(EndReason, /*bDeletePersisted=*/true);
				// Ask credential provider if bound (§11.5)
				if (Self->CredentialProvider || Self->OnCredentialRequested.IsBound())
				{
					Self->RequestSignInFromCredentialProvider();
				}
				return;
			}

			++Self->ConsecutiveRefreshFailures;
			const UEFBAppSubsystem* App = Self->GetAppSubsystem();
			const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
			const double Delay = FMath::Min(60.0, 2.0 * FMath::Pow(2.0, static_cast<double>(FMath::Min(Self->ConsecutiveRefreshFailures - 1, 5))));
			Self->RefreshBackoffUntilMonotonic = NowMono + Delay;
			Self->FlushPendingTokenWaiters(Err, FString());
			return;
		}

		Self->ConsecutiveRefreshFailures = 0;
		Self->RefreshBackoffUntilMonotonic = 0.0;
		Self->bTokenMarkedStale = false;
		Self->CurrentIdToken = NewId;
		if (!NewRefresh.IsEmpty())
		{
			Self->CurrentRefreshToken = NewRefresh;
		}
		const UEFBAppSubsystem* App = Self->GetAppSubsystem();
		const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
		const FDateTime NowUtc = App ? App->GetClock()->NowUtc() : FDateTime::UtcNow();
		Self->IdTokenExpiresAtMonotonic = NowMono + static_cast<double>(FMath::Max<int64>(60, ExpiresIn));
		Self->IdTokenExpiresAtUtc = NowUtc + FTimespan::FromSeconds(static_cast<double>(FMath::Max<int64>(60, ExpiresIn)));
		Self->PersistSession();

		FEFBTokenRefreshedMessage TokMsg;
		TokMsg.ExpirationTimeUtc = Self->IdTokenExpiresAtUtc;
		Self->BroadcastFirebaseMessage(EFBTags::AuthTokenRefreshed, TokMsg);
		Self->NotifyTokenListeners();

		Self->FinishTokenRefresh(FEFBError::Ok(EEFBService::Auth), NewId);
	});
}

void UEFBAuthSubsystem::FinishTokenRefresh(const FEFBError& Error, const FString& NewToken)
{
	bTokenRefreshInProgress = false;
	FlushPendingTokenWaiters(Error, NewToken);
}

void UEFBAuthSubsystem::FlushPendingTokenWaiters(const FEFBError& Error, const FString& Token)
{
	TArray<FOnTokenResult> Waiters = MoveTemp(PendingTokenWaiters);
	PendingTokenWaiters.Reset();
	for (FOnTokenResult& Cb : Waiters)
	{
		if (Cb) Cb(Error, Token);
	}
}

void UEFBAuthSubsystem::GetIdTokenResult(bool bForceRefresh, FOnTokenFullResult OnDone)
{
	GetIdToken(bForceRefresh, [OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		if (!Err.IsOk())
		{
			if (OnDone) OnDone(Err, FEFBIdTokenResult());
			return;
		}
		FEFBIdTokenResult Res;
		Res.Token = Token;
		FEFBDecodedJwt Decoded;
		if (EFBJwtDecode::DecodeUnverified(Token, Decoded))
		{
			Res.AuthTimeUtc = FDateTime::FromUnixTimestamp(Decoded.AuthTime);
			Res.IssuedAtUtc = FDateTime::FromUnixTimestamp(Decoded.IssuedAt);
			Res.ExpirationTimeUtc = FDateTime::FromUnixTimestamp(Decoded.ExpiresAt);
			Res.SignInProvider = Decoded.SignInProvider;
			Res.ClaimsJson = Decoded.CustomClaimsJson;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Res);
	});
}

void UEFBAuthSubsystem::ReloadUser(FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (!bSignedIn) { DeferError(FEFBError::NotSignedIn(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		if (!Err.IsOk()) { if (OnDone) OnDone(Err, FEFBUser()); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth), FEFBUser()); return; }

		BE->ReloadUser(Token, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& RelErr, const FEFBUser& User) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen)
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
				return;
			}
			if (RelErr.IsOk())
			{
				const FString PrevProvider = Inner->CurrentUser.ProviderId;
				const bool bPrevAnon = Inner->CurrentUser.bIsAnonymous;
				Inner->CurrentUser = User;
				if (Inner->CurrentUser.ProviderId.IsEmpty())
				{
					Inner->CurrentUser.ProviderId = PrevProvider;
					Inner->CurrentUser.bIsAnonymous = bPrevAnon;
				}
				Inner->PersistSession();
			}
			if (OnDone) OnDone(RelErr, Inner->CurrentUser);
		});
	});
}

void UEFBAuthSubsystem::UpdateProfile(const FString& DisplayName, const FString& PhotoUrl, FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (!bSignedIn) { DeferError(FEFBError::NotSignedIn(EEFBService::Auth), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); }); return; }

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, DisplayName, PhotoUrl, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
			return;
		}
		if (!Err.IsOk()) { if (OnDone) OnDone(Err, FEFBUser()); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth), FEFBUser()); return; }

		BE->UpdateProfile(Token, DisplayName, PhotoUrl, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& UpdErr, const FEFBUser& User) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen)
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBUser());
				return;
			}
			if (UpdErr.IsOk())
			{
				const FEFBUser Prev = Inner->CurrentUser;
				Inner->CurrentUser = User;
				if (Inner->CurrentUser.Uid.IsEmpty()) Inner->CurrentUser.Uid = Prev.Uid;
				if (Inner->CurrentUser.ProviderId.IsEmpty())
				{
					Inner->CurrentUser.ProviderId = Prev.ProviderId;
					Inner->CurrentUser.bIsAnonymous = Prev.bIsAnonymous;
				}
				if (Inner->CurrentUser.CustomClaimsJson.IsEmpty()) Inner->CurrentUser.CustomClaimsJson = Prev.CustomClaimsJson;
				Inner->PersistSession();
			}
			if (OnDone) OnDone(UpdErr, Inner->CurrentUser);
		});
	});
}

void UEFBAuthSubsystem::UpdatePassword(const FString& NewPassword, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!bSignedIn) { DeferError(FEFBError::NotSignedIn(EEFBService::Auth), MoveTemp(OnDone)); return; }
	if (NewPassword.Len() < 6) { DeferError(FEFBError::Make(EEFBService::Auth, EFBResultCodes::WeakPassword, TEXT("Password too short.")), MoveTemp(OnDone)); return; }

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, NewPassword, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen)
		{
			if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth));
			return;
		}
		if (!Err.IsOk()) { if (OnDone) OnDone(Err); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth)); return; }

		BE->UpdatePassword(Token, NewPassword, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& UpdErr, const FEFBAuthSessionData& NewSession) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
			// Keep the fresh tokens returned by accounts:update after a password change (§7.3)
			if (UpdErr.IsOk() && !NewSession.IdToken.IsEmpty())
			{
				Inner->CurrentIdToken = NewSession.IdToken;
				if (!NewSession.RefreshToken.IsEmpty()) Inner->CurrentRefreshToken = NewSession.RefreshToken;
				const UEFBAppSubsystem* App = Inner->GetAppSubsystem();
				const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
				const FDateTime NowUtc = App ? App->GetClock()->NowUtc() : FDateTime::UtcNow();
				const int64 LifeSec = FMath::Max<int64>(60, NewSession.ExpiresInSeconds);
				Inner->IdTokenExpiresAtMonotonic = NowMono + static_cast<double>(LifeSec);
				Inner->IdTokenExpiresAtUtc = NowUtc + FTimespan::FromSeconds(static_cast<double>(LifeSec));
				Inner->bTokenMarkedStale = false;
				Inner->PersistSession();

				FEFBTokenRefreshedMessage TokMsg;
				TokMsg.ExpirationTimeUtc = Inner->IdTokenExpiresAtUtc;
				Inner->BroadcastFirebaseMessage(EFBTags::AuthTokenRefreshed, TokMsg);
				Inner->NotifyTokenListeners();
			}
			if (OnDone) OnDone(UpdErr);
		});
	});
}

void UEFBAuthSubsystem::SendPasswordResetEmail(const FString& Email, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError EmailErr = EFBChecks::ValidateEmailSyntax(Email);
	if (!EmailErr.IsOk()) { DeferError(EmailErr, MoveTemp(OnDone)); return; }

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), MoveTemp(OnDone)); return; }

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Auth,
		[WeakObj, Email, OnDone]() { if (UEFBAuthSubsystem* Self = WeakObj.Get()) Self->SendPasswordResetEmail(Email, OnDone); else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); }, OnDone))
	{
		return;
	}

	TSharedPtr<IEFBAuthBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid()) { DeferError(FEFBError::NotConfigured(EEFBService::Auth), MoveTemp(OnDone)); return; }
	BE->SendPasswordResetEmail(Email, App->GetEffectiveLanguageCode(), MoveTemp(OnDone));
}

void UEFBAuthSubsystem::SendEmailVerification(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!bSignedIn) { DeferError(FEFBError::NotSignedIn(EEFBService::Auth), MoveTemp(OnDone)); return; }
	UEFBAppSubsystem* App = GetAppSubsystem();
	const FString Lang = App ? App->GetEffectiveLanguageCode() : TEXT("en-US");

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, Lang, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
		if (!Err.IsOk()) { if (OnDone) OnDone(Err); return; }
		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth)); return; }
		BE->SendEmailVerification(Token, Lang, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& SendErr) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
			if (OnDone) OnDone(SendErr);
		});
	});
}

void UEFBAuthSubsystem::SendVerifyAndChangeEmail(const FString& NewEmail, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!bSignedIn) { DeferError(FEFBError::NotSignedIn(EEFBService::Auth), MoveTemp(OnDone)); return; }
	const FEFBError EmailErr = EFBChecks::ValidateEmailSyntax(NewEmail);
	if (!EmailErr.IsOk()) { DeferError(EmailErr, MoveTemp(OnDone)); return; }
	UEFBAppSubsystem* App = GetAppSubsystem();
	const FString Lang = App ? App->GetEffectiveLanguageCode() : TEXT("en-US");

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, NewEmail, Lang, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
		if (!Err.IsOk()) { if (OnDone) OnDone(Err); return; }
		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth)); return; }
		BE->SendVerifyAndChangeEmail(Token, NewEmail, Lang, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& SendErr) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
			if (OnDone) OnDone(SendErr);
		});
	});
}

void UEFBAuthSubsystem::DeleteAccount(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!bSignedIn) { DeferError(FEFBError::NotSignedIn(EEFBService::Auth), MoveTemp(OnDone)); return; }

	const int64 Gen = ServiceCore->GetSessionGeneration();
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	GetIdToken(false, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FString& Token) mutable
	{
		UEFBAuthSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Self->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
		if (!Err.IsOk()) { if (OnDone) OnDone(Err); return; }

		TSharedPtr<IEFBAuthBackend> BE = Self->GetOrCreateBackend();
		if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::NotConfigured(EEFBService::Auth)); return; }

		BE->DeleteAccount(Token, [WeakObj, Gen, OnDone = MoveTemp(OnDone)](const FEFBError& DelErr) mutable
		{
			UEFBAuthSubsystem* Inner = WeakObj.Get();
			if (!Inner || !Inner->ServiceCore->IsAlive()) return;
			if (Inner->ServiceCore->GetSessionGeneration() != Gen) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth)); return; }
			if (DelErr.IsOk())
			{
				Inner->EndSessionInternal(EEFBAuthStateReason::UserDeleted, /*bDeletePersisted=*/true);
			}
			if (OnDone) OnDone(DelErr);
		});
	});
}

FEFBListenerHandle UEFBAuthSubsystem::AddAuthStateListener(UObject* Owner, FOnAuthStateChanged Callback)
{
	const int64 Id = ++NextListenerId;
	TSharedRef<std::atomic<bool>> ActiveFlag = MakeShared<std::atomic<bool>>(true);
	FAuthListenerEntry Entry;
	Entry.Id = Id;
	Entry.Owner = Owner;
	Entry.bHasOwner = (Owner != nullptr);
	Entry.ActiveFlag = ActiveFlag;
	Entry.Callback = MoveTemp(Callback);
	AuthListeners.Add(MoveTemp(Entry));

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	return FEFBListenerHandle([WeakObj, Id, ActiveFlag]()
	{
		ActiveFlag->store(false, std::memory_order_release);
		if (UEFBAuthSubsystem* Self = WeakObj.Get())
		{
			Self->AuthListeners.RemoveAll([Id](const FAuthListenerEntry& E) { return E.Id == Id; });
		}
	}, ActiveFlag);
}

FEFBListenerHandle UEFBAuthSubsystem::AddIdTokenListener(UObject* Owner, FOnIdTokenChanged Callback)
{
	const int64 Id = ++NextListenerId;
	TSharedRef<std::atomic<bool>> ActiveFlag = MakeShared<std::atomic<bool>>(true);
	FTokenListenerEntry Entry;
	Entry.Id = Id;
	Entry.Owner = Owner;
	Entry.bHasOwner = (Owner != nullptr);
	Entry.ActiveFlag = ActiveFlag;
	Entry.Callback = MoveTemp(Callback);
	TokenListeners.Add(MoveTemp(Entry));

	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	return FEFBListenerHandle([WeakObj, Id, ActiveFlag]()
	{
		ActiveFlag->store(false, std::memory_order_release);
		if (UEFBAuthSubsystem* Self = WeakObj.Get())
		{
			Self->TokenListeners.RemoveAll([Id](const FTokenListenerEntry& E) { return E.Id == Id; });
		}
	}, ActiveFlag);
}

void UEFBAuthSubsystem::NotifyAuthListeners(EEFBAuthStateReason Reason)
{
	// Snapshot before calling so listeners may safely add/remove/sign-out re-entrantly (§11.1)
	TArray<FAuthListenerEntry> Snapshot = AuthListeners;
	AuthListeners.RemoveAll([](const FAuthListenerEntry& E)
	{
		if (E.bHasOwner && !E.Owner.IsValid())
		{
			if (E.ActiveFlag.IsValid()) E.ActiveFlag->store(false, std::memory_order_release);
			return true;
		}
		return false;
	});

	const FEFBUser UserCopy = CurrentUser;
	const bool bSignedCopy = bSignedIn;
	for (const FAuthListenerEntry& Entry : Snapshot)
	{
		if (Entry.bHasOwner && !Entry.Owner.IsValid()) continue;
		if (!AuthListeners.ContainsByPredicate([Id = Entry.Id](const FAuthListenerEntry& E) { return E.Id == Id; })) continue;
		if (Entry.Callback) Entry.Callback(UserCopy, bSignedCopy, Reason);
	}
}

void UEFBAuthSubsystem::NotifyTokenListeners()
{
	TArray<FTokenListenerEntry> Snapshot = TokenListeners;
	TokenListeners.RemoveAll([](const FTokenListenerEntry& E)
	{
		if (E.bHasOwner && !E.Owner.IsValid())
		{
			if (E.ActiveFlag.IsValid()) E.ActiveFlag->store(false, std::memory_order_release);
			return true;
		}
		return false;
	});

	const FString TokCopy = CurrentIdToken;
	const FDateTime ExpCopy = IdTokenExpiresAtUtc;
	for (const FTokenListenerEntry& Entry : Snapshot)
	{
		if (Entry.bHasOwner && !Entry.Owner.IsValid()) continue;
		if (!TokenListeners.ContainsByPredicate([Id = Entry.Id](const FTokenListenerEntry& E) { return E.Id == Id; })) continue;
		if (Entry.Callback) Entry.Callback(TokCopy, ExpCopy);
	}
}

void UEFBAuthSubsystem::SetCredentialProvider(FCredentialProviderCallback Provider)
{
	if (!ValidateGameThread(nullptr)) return;
	CredentialProvider = MoveTemp(Provider);
}

void UEFBAuthSubsystem::ClearCredentialProvider()
{
	if (!ValidateGameThread(nullptr)) return;
	CredentialProvider = nullptr;
}

void UEFBAuthSubsystem::RequestSignInFromCredentialProvider(FOnUserResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBUser()); })) return;
	if (!CredentialProvider && !OnCredentialRequested.IsBound())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Auth, TEXT("No credential provider configured.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FEFBUser()); });
		return;
	}
	if (OnDone)
	{
		PendingCredentialSignInWaiters.Add(MoveTemp(OnDone));
	}
	if (bCredentialRequestInFlight)
	{
		return;
	}

	bCredentialRequestInFlight = true;
	const int32 ReqId = ++ActiveCredentialRequestId;

	const UEFBSettings* Settings = UEFBSettings::Get();
	const float TimeoutSec = Settings ? Settings->CredentialProviderTimeoutSeconds : 30.f;
	TWeakObjectPtr<UEFBAuthSubsystem> WeakObj(this);
	CredentialTimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakObj, ReqId, TimeoutSec](float)
	{
		if (UEFBAuthSubsystem* Self = WeakObj.Get())
		{
			if (Self->bCredentialRequestInFlight && Self->ActiveCredentialRequestId == ReqId)
			{
				Self->CredentialTimeoutHandle.Reset();
				Self->FinishCredentialRequest(FEFBError::TimedOut(EEFBService::Auth, TimeoutSec), FEFBCredential());
			}
		}
		return false;
	}), TimeoutSec);

	if (CredentialProvider)
	{
		CredentialProvider([WeakObj, ReqId](const FEFBError& Err, const FEFBCredential& Cred)
		{
			if (UEFBAuthSubsystem* Self = WeakObj.Get())
			{
				if (Self->bCredentialRequestInFlight && Self->ActiveCredentialRequestId == ReqId)
				{
					Self->FinishCredentialRequest(Err, Cred);
				}
			}
		});
	}
	else if (OnCredentialRequested.IsBound())
	{
		OnCredentialRequested.Broadcast(ReqId);
	}
}

void UEFBAuthSubsystem::SubmitCredential(int32 RequestId, const FEFBCredential& Credential)
{
	if (!ValidateGameThread(nullptr)) return;
	if (!bCredentialRequestInFlight || ActiveCredentialRequestId != RequestId)
	{
		// Drop late answers silently (§8.2, §11.5)
		return;
	}
	FinishCredentialRequest(FEFBError::Ok(EEFBService::Auth), Credential);
}

void UEFBAuthSubsystem::FailCredentialRequest(int32 RequestId, const FString& Reason)
{
	if (!ValidateGameThread(nullptr)) return;
	if (!bCredentialRequestInFlight || ActiveCredentialRequestId != RequestId)
	{
		return;
	}
	FinishCredentialRequest(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated,
		Reason.IsEmpty() ? TEXT("Credential provider failed.") : Reason), FEFBCredential());
}

void UEFBAuthSubsystem::FinishCredentialRequest(const FEFBError& Error, const FEFBCredential& Credential)
{
	bCredentialRequestInFlight = false;
	if (CredentialTimeoutHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(CredentialTimeoutHandle);
		CredentialTimeoutHandle.Reset();
	}

	TArray<FOnUserResult> Waiters = MoveTemp(PendingCredentialSignInWaiters);
	PendingCredentialSignInWaiters.Reset();

	if (!Error.IsOk())
	{
		for (FOnUserResult& W : Waiters)
		{
			DeferError(Error, [W = MoveTemp(W)](const FEFBError& E) mutable { if (W) W(E, FEFBUser()); });
		}
		return;
	}

	SignInWithCredential(Credential, [Waiters = MoveTemp(Waiters)](const FEFBError& SignErr, const FEFBUser& User) mutable
	{
		for (FOnUserResult& W : Waiters) { if (W) W(SignErr, User); }
	});
}
