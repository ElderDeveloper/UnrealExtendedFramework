// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAppCheckSubsystem.h"

#include "Credentials/EFCredentialStore.h"
#include "Dom/JsonObject.h"
#include "EFBAppSubsystem.h"
#include "EFBLog.h"
#include "EFBMessages.h"
#include "EFBSettings.h"
#include "EFBTags.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Native/EFBNativeBackends.h"
#include "Rest/EFBRestAppCheckBackend.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Subsystems/EFSubsystems.h"

UEFBAppCheckSubsystem* UEFBAppCheckSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBAppCheckSubsystem>(WorldContextObject);
}

void UEFBAppCheckSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();

	if (const UEFBSettings* Settings = UEFBSettings::Get())
	{
		bAutoRefreshEnabled = Settings->bAutoRefreshAppCheckToken;
	}

	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		ResumeDelegateHandle = App->OnClockGapOrResume.AddUObject(this, &UEFBAppCheckSubsystem::HandleClockGapOrResume);
	}
}

void UEFBAppCheckSubsystem::Deinitialize()
{
	CancelAutoRefresh();
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		if (ResumeDelegateHandle.IsValid())
		{
			App->OnClockGapOrResume.Remove(ResumeDelegateHandle);
			ResumeDelegateHandle.Reset();
		}
	}
	FlushPendingWaiters(FEFBError::Cancelled(EEFBService::AppCheck), FString());
	Listeners.Reset();
	CustomProvider = nullptr;
	RestExchangeBackend.Reset();
	Backend.Reset();
	Super::Deinitialize();
}

void UEFBAppCheckSubsystem::SetBackend(TSharedPtr<IEFBAppCheckBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
	RestExchangeBackend.Reset();
}

void UEFBAppCheckSubsystem::SetDebugTokenForTesting(const FString& InDebugToken)
{
	DebugTokenOverride = InDebugToken;
	CachedToken.Empty();
	TokenExpiresAtMonotonic = 0.0;
	bTokenMarkedStale = false;
}

void UEFBAppCheckSubsystem::SetCustomProvider(FCustomProviderDelegate Provider)
{
	CustomProvider = MoveTemp(Provider);
	CachedToken.Empty();
	TokenExpiresAtMonotonic = 0.0;
	bTokenMarkedStale = false;
	CancelAutoRefresh();
}

void UEFBAppCheckSubsystem::ClearCustomProvider()
{
	CustomProvider = nullptr;
	CachedToken.Empty();
	TokenExpiresAtMonotonic = 0.0;
	bTokenMarkedStale = false;
	CancelAutoRefresh();
}

void UEFBAppCheckSubsystem::SetTokenAutoRefreshEnabled(bool bEnabled)
{
	bAutoRefreshEnabled = bEnabled;
	if (Backend.IsValid())
	{
		Backend->SetNativeAutoRefreshEnabled(bEnabled);
	}
	if (!bAutoRefreshEnabled)
	{
		CancelAutoRefresh();
	}
	else if (!CachedToken.IsEmpty() && !AutoRefreshTickerHandle.IsValid())
	{
		const UEFBAppSubsystem* App = GetAppSubsystem();
		const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
		const int64 RemainingSec = FMath::Max<int64>(60, static_cast<int64>(TokenExpiresAtMonotonic - NowMono));
		ScheduleAutoRefresh(RemainingSec);
	}
}

bool UEFBAppCheckSubsystem::ResolveDebugToken(const FString& ProjectId, const FString& AppName, FString& OutDebugToken, FString& OutSource)
{
	OutDebugToken.Empty();
	OutSource.Empty();

	// Never use debug tokens in builds without development features (§8.8).
	if (!EFBLog::IsDevFeaturesAllowed())
	{
		return false;
	}

	// 1. Command line
	FString CliToken;
	if (FParse::Value(FCommandLine::Get(), TEXT("-FirebaseAppCheckDebugToken="), CliToken) && !CliToken.IsEmpty())
	{
		OutDebugToken = CliToken;
		OutSource = TEXT("CommandLine");
		return true;
	}

	// 2. Environment variables read by Firebase C++ SDK (§8.8)
	static const TCHAR* EnvNames[] = {
		TEXT("FIREBASE_APPCHECK_DEBUG_TOKEN"),
		TEXT("AppCheckDebugToken"),
		TEXT("APP_CHECK_DEBUG_TOKEN")
	};
	for (const TCHAR* EnvName : EnvNames)
	{
		FString EnvVal = FPlatformMisc::GetEnvironmentVariable(EnvName);
		if (!EnvVal.IsEmpty())
		{
			OutDebugToken = MoveTemp(EnvVal);
			OutSource = EnvName;
			return true;
		}
	}

	// 3. ~/.config/configstore/firebase-appcheck.json (§8.8)
	FString HomeDir = FPlatformMisc::GetEnvironmentVariable(TEXT("USERPROFILE"));
	if (HomeDir.IsEmpty())
	{
		HomeDir = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME"));
	}
	if (!HomeDir.IsEmpty())
	{
		const FString ConfigStorePath = FPaths::Combine(HomeDir, TEXT(".config"), TEXT("configstore"), TEXT("firebase-appcheck.json"));
		FString FileJson;
		if (IFileManager::Get().FileExists(*ConfigStorePath) && FFileHelper::LoadFileToString(FileJson, *ConfigStorePath))
		{
			TSharedPtr<FJsonObject> Obj;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FileJson);
			if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
			{
				FString Tok;
				if (Obj->TryGetStringField(TEXT("debugToken"), Tok) && !Tok.IsEmpty())
				{
					OutDebugToken = MoveTemp(Tok);
					OutSource = TEXT("ConfigStore");
					return true;
				}
				if (!ProjectId.IsEmpty() && Obj->TryGetStringField(ProjectId, Tok) && !Tok.IsEmpty())
				{
					OutDebugToken = MoveTemp(Tok);
					OutSource = TEXT("ConfigStore");
					return true;
				}
			}
		}
	}

	// 4. Credential Store (per-game or editor store, §8.8)
	if (!ProjectId.IsEmpty())
	{
		FString Stored;
		if (FEFCredentialStore::LoadForGame(FString::Printf(TEXT("UnrealExtendedFirebase.AppCheck.%s"), *ProjectId), AppName, Stored) && !Stored.IsEmpty())
		{
			OutDebugToken = MoveTemp(Stored);
			OutSource = TEXT("CredentialStore");
			return true;
		}
		if (FEFCredentialStore::Load(TEXT("UnrealExtendedFirebaseAdmin"), FString::Printf(TEXT("AppCheck.%s"), *ProjectId), Stored) && !Stored.IsEmpty())
		{
			OutDebugToken = MoveTemp(Stored);
			OutSource = TEXT("EditorCredentialStore");
			return true;
		}
	}

	return false;
}

EEFBAppCheckProviderType UEFBAppCheckSubsystem::GetActiveProviderType() const
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (Settings && !Settings->bEnableAppCheck && !CustomProvider && DebugTokenOverride.IsEmpty())
	{
		return EEFBAppCheckProviderType::None;
	}
	if (CustomProvider)
	{
		return EEFBAppCheckProviderType::Custom;
	}

	const UEFBAppSubsystem* App = GetAppSubsystem();
	const bool bNativeBackend = (Backend.IsValid() && Backend->IsNativeBackend())
		|| (App && App->GetActiveBackend() == EEFBActiveBackend::Native);
	const bool bDevDebugAllowed = EFBLog::IsDevFeaturesAllowed() && (!Settings || Settings->bUseDebugProviderInDevelopment);

	if (bNativeBackend)
	{
#if PLATFORM_ANDROID
		return bDevDebugAllowed ? EEFBAppCheckProviderType::Debug : EEFBAppCheckProviderType::PlayIntegrity;
#elif PLATFORM_IOS
		return bDevDebugAllowed ? EEFBAppCheckProviderType::Debug : EEFBAppCheckProviderType::AppAttest;
#else
		// Native desktop C++ SDK 13.12+ auto-generates a debug token when DebugAppCheckProviderFactory is installed.
		return bDevDebugAllowed ? EEFBAppCheckProviderType::Debug : EEFBAppCheckProviderType::None;
#endif
	}

	if (bDevDebugAllowed)
	{
		if (!DebugTokenOverride.IsEmpty())
		{
			return EEFBAppCheckProviderType::Debug;
		}
		if (App)
		{
			FString Tok, Src;
			if (ResolveDebugToken(App->GetActiveOptions().ProjectId, App->GetAppName(), Tok, Src))
			{
				return EEFBAppCheckProviderType::Debug;
			}
		}
	}
	return EEFBAppCheckProviderType::None;
}

FString UEFBAppCheckSubsystem::GetProviderStatusReason() const
{
	switch (GetActiveProviderType())
	{
	case EEFBAppCheckProviderType::Custom:
		return TEXT("Custom App Check provider registered");
	case EEFBAppCheckProviderType::Debug:
		return TEXT("Development Debug App Check provider active");
	case EEFBAppCheckProviderType::PlayIntegrity:
		return TEXT("Android Play Integrity App Check provider active");
	case EEFBAppCheckProviderType::AppAttest:
		return TEXT("Apple App Attest App Check provider active");
	case EEFBAppCheckProviderType::DeviceCheck:
		return TEXT("Apple DeviceCheck App Check provider active");
	default:
		if (const UEFBSettings* Settings = UEFBSettings::Get(); Settings && !Settings->bEnableAppCheck)
		{
			return TEXT("App Check disabled in settings");
		}
		return TEXT("No App Check provider configured on desktop; requests proceed without App Check token");
	}
}

TSharedPtr<IEFBAppCheckBackend> UEFBAppCheckSubsystem::GetOrCreateBackend()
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
		Backend = EFBNativeBackends::CreateAppCheckBackend(App->GetAppName(), ServiceCore.ToSharedRef());
		if (Backend.IsValid())
		{
			Backend->SetNativeAutoRefreshEnabled(bAutoRefreshEnabled);
		}
	}
	if (!Backend.IsValid())
	{
		const FEFBAppOptions Opts = App->GetActiveOptions();
		Backend = MakeShared<FEFBRestAppCheckBackend>(Opts.ProjectId, Opts.AppId, Opts.ApiKey, App->GetRestClient());
	}
	return Backend;
}

TSharedPtr<IEFBAppCheckBackend> UEFBAppCheckSubsystem::GetOrCreateRestBackend()
{
	TSharedPtr<IEFBAppCheckBackend> BE = GetOrCreateBackend();
	if (BE.IsValid() && !BE->IsNativeBackend())
	{
		return BE;
	}
	if (RestExchangeBackend.IsValid())
	{
		return RestExchangeBackend;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady())
	{
		return nullptr;
	}
	const FEFBAppOptions Opts = App->GetActiveOptions();
	RestExchangeBackend = MakeShared<FEFBRestAppCheckBackend>(Opts.ProjectId, Opts.AppId, Opts.ApiKey, App->GetRestClient());
	return RestExchangeBackend;
}

void UEFBAppCheckSubsystem::HandleClockGapOrResume()
{
	if (!CachedToken.IsEmpty())
	{
		bTokenMarkedStale = true;
	}
}

void UEFBAppCheckSubsystem::CancelAutoRefresh()
{
	if (AutoRefreshTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutoRefreshTickerHandle);
		AutoRefreshTickerHandle.Reset();
	}
}

void UEFBAppCheckSubsystem::ScheduleAutoRefresh(int64 TtlSeconds)
{
	CancelAutoRefresh();
	if (!bAutoRefreshEnabled || TtlSeconds < 60)
	{
		return;
	}
	const float HalfTtl = FMath::Max(30.f, static_cast<float>(TtlSeconds) * 0.5f);
	TWeakObjectPtr<UEFBAppCheckSubsystem> WeakObj(this);
	AutoRefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakObj](float)
	{
		if (UEFBAppCheckSubsystem* Self = WeakObj.Get())
		{
			Self->AutoRefreshTickerHandle.Reset();
			if (Self->bAutoRefreshEnabled && Self->ServiceCore->IsAlive())
			{
				Self->GetAppCheckToken(true, nullptr);
			}
		}
		return false;
	}), HalfTtl);
}

void UEFBAppCheckSubsystem::ApplyNewToken(const FString& Token, int64 TtlSeconds)
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
	const FDateTime NowUtc = App ? App->GetClock()->NowUtc() : FDateTime::UtcNow();
	const int64 SafeTtl = FMath::Max<int64>(60, TtlSeconds);

	CachedToken = Token;
	bTokenMarkedStale = false;
	LastTokenTtlSeconds = static_cast<double>(SafeTtl);
	TokenExpiresAtMonotonic = NowMono + LastTokenTtlSeconds;
	TokenExpiresAtUtc = NowUtc + FTimespan::FromSeconds(LastTokenTtlSeconds);

	ScheduleAutoRefresh(SafeTtl);

	// Broadcast expiration time only — never the token (§8.8, §10.2)
	FEFBAppCheckTokenMessage Msg;
	Msg.ExpirationTimeUtc = TokenExpiresAtUtc;
	BroadcastFirebaseMessage(EFBTags::AppCheckTokenRefreshed, Msg);
	NotifyListeners(TokenExpiresAtUtc);
}

void UEFBAppCheckSubsystem::FlushPendingWaiters(const FEFBError& Err, const FString& Token)
{
	TArray<FOnTokenResult> Waiters = MoveTemp(PendingWaiters);
	PendingWaiters.Reset();
	for (FOnTokenResult& Cb : Waiters)
	{
		if (Cb) Cb(Err, Token);
	}
}

void UEFBAppCheckSubsystem::NotifyListeners(const FDateTime& ExpirationUtc)
{
	Listeners.RemoveAll([](const FTokenListenerEntry& E)
	{
		return (E.bHasOwner && !E.Owner.IsValid())
			|| (E.ActiveFlag.IsValid() && !E.ActiveFlag->load(std::memory_order_acquire));
	});
	TArray<FTokenListenerEntry> Snapshot = Listeners;
	for (const FTokenListenerEntry& E : Snapshot)
	{
		if (E.ActiveFlag.IsValid() && !E.ActiveFlag->load(std::memory_order_acquire)) continue;
		if (E.bHasOwner && !E.Owner.IsValid()) continue;
		if (E.Callback) E.Callback(ExpirationUtc);
	}
}

FEFBListenerHandle UEFBAppCheckSubsystem::AddTokenListener(UObject* Owner, FOnTokenChanged Callback)
{
	const int64 Id = ++NextListenerId;
	const TSharedRef<std::atomic<bool>> ActiveFlag = MakeShared<std::atomic<bool>>(true);
	FTokenListenerEntry Entry;
	Entry.Id = Id;
	Entry.Owner = Owner;
	Entry.bHasOwner = (Owner != nullptr);
	Entry.ActiveFlag = ActiveFlag;
	Entry.Callback = MoveTemp(Callback);
	Listeners.Add(MoveTemp(Entry));

	TWeakObjectPtr<UEFBAppCheckSubsystem> WeakObj(this);
	return FEFBListenerHandle([WeakObj, Id, ActiveFlag]()
	{
		ActiveFlag->store(false, std::memory_order_release);
		if (UEFBAppCheckSubsystem* Self = WeakObj.Get())
		{
			Self->Listeners.RemoveAll([Id](const FTokenListenerEntry& E) { return E.Id == Id; });
		}
	}, ActiveFlag);
}

void UEFBAppCheckSubsystem::GetAppCheckToken(bool bForceRefresh, FOnTokenResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::AppCheck), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBAppCheckSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::AppCheck,
		[WeakThis, bForceRefresh, OnDone]()
		{
			if (UEFBAppCheckSubsystem* Self = WeakThis.Get()) Self->GetAppCheckToken(bForceRefresh, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::AppCheck), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }))
	{
		return;
	}

	const EEFBAppCheckProviderType ProviderType = GetActiveProviderType();
	if (ProviderType == EEFBAppCheckProviderType::None)
	{
		// No provider configured -> empty token so requests proceed without header and enforcement decides (§8.8).
		DeferError(FEFBError::Ok(EEFBService::AppCheck), [OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
		{
			if (OnDone) OnDone(E, FString());
		});
		return;
	}

	const double NowMono = App->GetClock()->NowMonotonicSeconds();
	const double Margin = FMath::Min(300.0, LastTokenTtlSeconds * 0.5);
	if (!bForceRefresh && !bTokenMarkedStale && !CachedToken.IsEmpty() && NowMono < (TokenExpiresAtMonotonic - Margin))
	{
		const FString Copy = CachedToken;
		DeferError(FEFBError::Ok(EEFBService::AppCheck), [Copy, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
		{
			if (OnDone) OnDone(E, Copy);
		});
		return;
	}

	if (OnDone)
	{
		PendingWaiters.Add(MoveTemp(OnDone));
	}
	if (bRefreshInFlight)
	{
		return;
	}
	bRefreshInFlight = true;
	StartFetchToken(/*bLimitedUse=*/false);
}

void UEFBAppCheckSubsystem::GetLimitedUseAppCheckToken(FOnTokenResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::AppCheck), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBAppCheckSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::AppCheck,
		[WeakThis, OnDone]()
		{
			if (UEFBAppCheckSubsystem* Self = WeakThis.Get()) Self->GetLimitedUseAppCheckToken(OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::AppCheck), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }))
	{
		return;
	}

	if (GetActiveProviderType() == EEFBAppCheckProviderType::None)
	{
		DeferError(FEFBError::Ok(EEFBService::AppCheck), [OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
		{
			if (OnDone) OnDone(E, FString());
		});
		return;
	}

	StartFetchToken(/*bLimitedUse=*/true, MoveTemp(OnDone));
}

void UEFBAppCheckSubsystem::StartFetchToken(bool bLimitedUse, FOnTokenResult SingleUseCallback)
{
	TWeakObjectPtr<UEFBAppCheckSubsystem> WeakObj(this);
	auto HandleResult = [WeakObj, bLimitedUse, SingleUseCallback = MoveTemp(SingleUseCallback)](
		const FEFBError& Err, const FString& Token, int64 TtlSeconds) mutable
	{
		UEFBAppCheckSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (bLimitedUse)
		{
			if (SingleUseCallback) SingleUseCallback(Err, Err.IsOk() ? Token : FString());
			return;
		}
		Self->bRefreshInFlight = false;
		if (!Err.IsOk())
		{
			Self->FlushPendingWaiters(Err, FString());
			return;
		}
		Self->ApplyNewToken(Token, TtlSeconds);
		Self->FlushPendingWaiters(FEFBError::Ok(EEFBService::AppCheck), Token);
	};

	const EEFBAppCheckProviderType ProviderType = GetActiveProviderType();
	if (ProviderType == EEFBAppCheckProviderType::Custom && CustomProvider)
	{
		CustomProvider(bLimitedUse, MoveTemp(HandleResult));
		return;
	}

	TSharedPtr<IEFBAppCheckBackend> BE = GetOrCreateBackend();
	if (BE.IsValid() && BE->IsNativeBackend())
	{
		BE->GetNativeToken(/*bForceRefresh=*/!bLimitedUse, bLimitedUse, MoveTemp(HandleResult));
		return;
	}

	if (ProviderType == EEFBAppCheckProviderType::Debug)
	{
		FString DebugTok = DebugTokenOverride;
		FString Source = TEXT("TestOverride");
		if (DebugTok.IsEmpty())
		{
			if (const UEFBAppSubsystem* App = GetAppSubsystem())
			{
				ResolveDebugToken(App->GetActiveOptions().ProjectId, App->GetAppName(), DebugTok, Source);
			}
		}

		if (!BE.IsValid() || DebugTok.IsEmpty())
		{
			const FEFBError Err = FEFBError::NotConfigured(EEFBService::AppCheck, TEXT("Debug App Check token unavailable."));
			DeferError(Err, [HandleResult = MoveTemp(HandleResult)](const FEFBError& E) mutable { HandleResult(E, FString(), 0); });
			return;
		}
		BE->ExchangeDebugToken(DebugTok, bLimitedUse, MoveTemp(HandleResult));
		return;
	}

	const FEFBError Err = FEFBError::NotAvailable(EEFBService::AppCheck, TEXT("No App Check provider available."));
	DeferError(Err, [HandleResult = MoveTemp(HandleResult)](const FEFBError& E) mutable { HandleResult(E, FString(), 0); });
}

void UEFBAppCheckSubsystem::ExchangeCustomToken(const FString& CustomJwt, bool bLimitedUse, FOnTokenResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	if (CustomJwt.IsEmpty())
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::AppCheck, TEXT("Custom token cannot be empty.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App) { DeferError(FEFBError::NotConfigured(EEFBService::AppCheck), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }); return; }
	TWeakObjectPtr<UEFBAppCheckSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::AppCheck,
		[WeakThis, CustomJwt, bLimitedUse, OnDone]()
		{
			if (UEFBAppCheckSubsystem* Self = WeakThis.Get()) Self->ExchangeCustomToken(CustomJwt, bLimitedUse, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::AppCheck), FString());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); }))
	{
		return;
	}

	TSharedPtr<IEFBAppCheckBackend> BE = GetOrCreateRestBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::AppCheck),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
		return;
	}

	BE->ExchangeCustomToken(CustomJwt, bLimitedUse, [WeakThis, bLimitedUse, OnDone = MoveTemp(OnDone)](
		const FEFBError& Err, const FString& Token, int64 TtlSeconds) mutable
	{
		UEFBAppCheckSubsystem* Self = WeakThis.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (Err.IsOk() && !bLimitedUse)
		{
			Self->ApplyNewToken(Token, TtlSeconds);
		}
		if (OnDone) OnDone(Err, Err.IsOk() ? Token : FString());
	});
}
