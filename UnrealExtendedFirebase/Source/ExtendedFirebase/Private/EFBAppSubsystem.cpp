// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAppSubsystem.h"

#include "EFBAuthSubsystem.h"
#include "EFBBuildSettings.h"
#include "EFBLog.h"
#include "EFBMessages.h"
#include "EFBSettings.h"
#include "EFBTags.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Native/EFBAppRegistry.h"
#include "Subsystems/EFSubsystems.h"

namespace EFBAppPrivate
{
	TArray<TWeakObjectPtr<UEFBAppSubsystem>>& ActiveApps()
	{
		static TArray<TWeakObjectPtr<UEFBAppSubsystem>> Apps;
		return Apps;
	}

	TFunction<FString()>& EditorDoctorProvider()
	{
		static TFunction<FString()> Provider;
		return Provider;
	}

	const TCHAR* BackendToString(EEFBActiveBackend Backend)
	{
		switch (Backend)
		{
		case EEFBActiveBackend::Native: return TEXT("Native");
		case EEFBActiveBackend::Rest:   return TEXT("Rest");
		case EEFBActiveBackend::Fake:   return TEXT("Fake");
		default:                        return TEXT("None");
		}
	}

	FAutoConsoleCommand DoctorCmd(
		TEXT("Extended.Firebase.Doctor"),
		TEXT("Prints Firebase SDK version, compiled services, active back end, environment and emulator routing."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			bool bPrintedAny = false;
			for (const TWeakObjectPtr<UEFBAppSubsystem>& WeakApp : ActiveApps())
			{
				if (UEFBAppSubsystem* App = WeakApp.Get())
				{
					bPrintedAny = true;
					UE_LOG(LogExtendedFirebase, Display, TEXT("\n%s"), *App->BuildRuntimeDoctorReport());
				}
			}
			if (!bPrintedAny)
			{
				UE_LOG(LogExtendedFirebase, Display, TEXT("Extended.Firebase.Doctor: no active client UEFBAppSubsystem (SDK compiled in: %s, version: %d, dev features: %s)."),
					EFBLog::IsNativeSdkCompiledIn() ? TEXT("yes") : TEXT("no"),
					EFBLog::GetCompiledSdkVersion(),
					EFBLog::IsDevFeaturesAllowed() ? TEXT("enabled") : TEXT("disabled"));
			}
			if (EditorDoctorProvider())
			{
				UE_LOG(LogExtendedFirebase, Display, TEXT("\n%s"), *EditorDoctorProvider()());
			}
		}));

	FAutoConsoleCommand SignOutAllCmd(
		TEXT("Extended.Firebase.SignOutAll"),
		TEXT("Development only: signs out every active Firebase client game instance."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			if (!EFBLog::IsDevFeaturesAllowed())
			{
				UE_LOG(LogExtendedFirebase, Warning, TEXT("Extended.Firebase.SignOutAll is disabled in Test/Shipping builds."));
				return;
			}
			for (const TWeakObjectPtr<UEFBAppSubsystem>& WeakApp : ActiveApps())
			{
				if (UEFBAppSubsystem* App = WeakApp.Get())
				{
					if (UGameInstance* GI = App->GetGameInstance())
					{
						if (UEFBAuthSubsystem* Auth = GI->GetSubsystem<UEFBAuthSubsystem>())
						{
							Auth->SignOut();
						}
					}
				}
			}
		}));
}

UEFBAppSubsystem* UEFBAppSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBAppSubsystem>(WorldContextObject);
}

void UEFBAppSubsystem::SetEditorDoctorReportProvider(TFunction<FString()> Provider)
{
	EFBAppPrivate::EditorDoctorProvider() = MoveTemp(Provider);
}

void UEFBAppSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Clock = FEFBServerClock::GetDefaultClock();
	ServerClock = MakeShared<FEFBServerClock>(Clock);
	ResolveAppName();

	const UEFBSettings* Settings = UEFBSettings::Get();
	FEFBRestClientConfig RestCfg;
	RestCfg.Clock = Clock;
	RestCfg.ServerClock = ServerClock;
	if (Settings)
	{
		RestCfg.MaxConcurrentRequests = Settings->MaxConcurrentRequests;
		RestCfg.DefaultMaxRetries = Settings->MaxRetries;
		RestCfg.DefaultTimeoutSeconds = Settings->DefaultTimeoutSeconds;
		RestCfg.CircuitBreakerThreshold = Settings->CircuitBreakerFailures;
		RestCfg.CircuitBreakerOpenSeconds = Settings->CircuitBreakerSeconds;
	}
	RestClient = MakeShared<FEFBRestClient>(RestCfg);

	TWeakObjectPtr<UEFBAppSubsystem> WeakObj(this);
	RestClient->OnCircuitBreakerChanged = [WeakObj](EEFBService Service, bool bNowOpen)
	{
		if (UEFBAppSubsystem* Self = WeakObj.Get())
		{
			if (bNowOpen)
			{
				Self->OpenCircuitBreakers.Add(Service);
				Self->LastErrorCode = EFBResultCodes::Unavailable;
			}
			else
			{
				Self->OpenCircuitBreakers.Remove(Service);
			}
			FEFBServiceStateMessage Msg;
			Msg.Service = Service;
			Msg.OldState = bNowOpen ? EEFServiceState::Ready : EEFServiceState::Degraded;
			Msg.NewState = bNowOpen ? EEFServiceState::Degraded : EEFServiceState::Ready;
			Self->BroadcastFirebaseMessage(EFBTags::ServiceStateChanged, Msg);
		}
	};

	EFBAppPrivate::ActiveApps().AddUnique(this);

	// Register Extended.Status reporter (§8.1, §10.4)
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Firebase"), [WeakObj]() -> FEFServiceStatus
	{
		if (const UEFBAppSubsystem* Self = WeakObj.Get())
		{
			return Self->BuildStatus();
		}
		FEFServiceStatus St;
		St.Service = TEXT("Firebase");
		St.State = EEFServiceState::Unavailable;
		return St;
	});

	// Lifecycle & clock-gap monitoring (§11.9, §11.12)
	LastTickMonotonic = Clock->NowMonotonicSeconds();
	LastTickUtc = Clock->NowUtc();
	WatchdogTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UEFBAppSubsystem::TickClockGapWatchdog), 5.0f);
	ForegroundDelegateHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(
		this, &UEFBAppSubsystem::HandleApplicationEnteredForeground);
	BackgroundDelegateHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(
		this, &UEFBAppSubsystem::HandleApplicationWillEnterBackground);

	if (Settings && Settings->bAutoInitialize)
	{
		InitializeApp();
	}
}

void UEFBAppSubsystem::Deinitialize()
{
	EFBAppPrivate::ActiveApps().Remove(this);

	if (StatusHandle != 0)
	{
		FEFServiceStatusRegistry::Unregister(StatusHandle);
		StatusHandle = 0;
	}
	if (WatchdogTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(WatchdogTickerHandle);
		WatchdogTickerHandle.Reset();
	}
	if (ForegroundDelegateHandle.IsValid())
	{
		FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundDelegateHandle);
		ForegroundDelegateHandle.Reset();
	}
	if (BackgroundDelegateHandle.IsValid())
	{
		FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(BackgroundDelegateHandle);
		BackgroundDelegateHandle.Reset();
	}

	FlushStartingQueue(FEFBError::Cancelled(EEFBService::App));
	if (RestClient.IsValid())
	{
		RestClient->Shutdown();
	}

	OnAppReady.Clear();
	OnClockGapOrResume.Clear();
	OnWillEnterBackground.Clear();
	OnBeforeSignOut.Clear();
	OnSignOutFinalize.Clear();
	OpenCircuitBreakers.Reset();

	Super::Deinitialize();
}

void UEFBAppSubsystem::ResolveAppName()
{
	AppName = TEXT("[DEFAULT]");
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (Settings && Settings->bSeparateUserPerPIEClient)
	{
		if (const UGameInstance* GI = GetGameInstance())
		{
			if (const FWorldContext* Ctx = GI->GetWorldContext())
			{
				if (Ctx->WorldType == EWorldType::PIE && Ctx->PIEInstance > 0)
				{
					AppName = FString::Printf(TEXT("PIE_%d"), Ctx->PIEInstance);
				}
			}
		}
	}
}

EEFBActiveBackend UEFBAppSubsystem::ChooseBackend(FString& OutReason) const
{
	// Dev-only command-line override (-FirebaseBackend=rest|native, §10.5)
	if (EFBLog::IsDevFeaturesAllowed())
	{
		FString Override;
		if (FParse::Value(FCommandLine::Get(), TEXT("-FirebaseBackend="), Override) && !Override.IsEmpty())
		{
			if (Override.Equals(TEXT("rest"), ESearchCase::IgnoreCase))
			{
				OutReason = TEXT("Command line -FirebaseBackend=rest");
				return EEFBActiveBackend::Rest;
			}
			if (Override.Equals(TEXT("native"), ESearchCase::IgnoreCase))
			{
				if (EFBLog::IsNativeSdkCompiledIn())
				{
					OutReason = TEXT("Command line -FirebaseBackend=native");
					return EEFBActiveBackend::Native;
				}
				UE_LOG(LogExtendedFirebase, Error, TEXT("Command line -FirebaseBackend=native requested, but Firebase C++ SDK is not compiled in; falling back to Rest back end (§4.3)."));
				OutReason = TEXT("Command line requested native, but Firebase C++ SDK is not compiled in; fell back to Rest");
				return EEFBActiveBackend::Rest;
			}
		}
	}

	if (EFBLog::IsDefaultBackendNative())
	{
		if (EFBLog::IsNativeSdkCompiledIn())
		{
			OutReason = TEXT("Target build configuration selected Native and SDK is compiled in");
			return EEFBActiveBackend::Native;
		}
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native back end was requested for this target, but Firebase C++ SDK is not compiled in; falling back to Rest back end (§4.3)."));
	}

	OutReason = EFBLog::IsNativeSdkCompiledIn()
		? TEXT("Target default back end is Rest (shipped desktop/editor default)")
		: TEXT("Firebase C++ SDK is not installed; using zero-SDK Rest back end");
	return EEFBActiveBackend::Rest;
}

void UEFBAppSubsystem::InitializeApp(const FEFBAppOptions* OptionsOverride)
{
	if (!ValidateGameThread(nullptr))
	{
		return;
	}

	// Report build-time vs ini mismatches at start-up (§5.3)
	if (const UEFBBuildSettings* BuildSettings = UEFBBuildSettings::Get())
	{
		const TArray<FString> Mismatches = BuildSettings->FindRebuildMismatches();
		for (const FString& Mismatch : Mismatches)
		{
			UE_LOG(LogExtendedFirebase, Warning, TEXT("Firebase build setting mismatch (rebuild required): %s"), *Mismatch);
		}
	}

	const UEFBSettings* Settings = UEFBSettings::Get();
	if (OptionsOverride)
	{
		ActiveOptions = *OptionsOverride;
		EnvironmentName = TEXT("Custom");
	}
	else if (Settings)
	{
		ActiveOptions = Settings->ResolveAppOptions(&EnvironmentName);
	}
	else
	{
		ActiveOptions = FEFBAppOptions();
		EnvironmentName = TEXT("Unconfigured");
	}

	EmulatorConfig = FEFBEmulatorConfig::FromSettingsAndEnvironment();
	ActiveBackend = ChooseBackend(BackendSelectionReason);

	if (!ActiveOptions.IsConfigured())
	{
		InitError = FEFBError::NotConfigured(EEFBService::App, TEXT("No Firebase ProjectId configured for active environment."));
		LastErrorCode = InitError.Result.Code;
		SetState(EEFServiceState::NotConfigured);

		FEFBAppFailedMessage FailMsg;
		FailMsg.AppName = AppName;
		FailMsg.ReasonCode = InitError.Result.Code;
		BroadcastFirebaseMessage(EFBTags::AppInitializationFailed, FailMsg);
		FlushStartingQueue(InitError);
		return;
	}

	RestClient->SetProjectId(ActiveOptions.ProjectId);
	RestClient->SetEmulatorConfig(EmulatorConfig);

	if (ActiveBackend == EEFBActiveBackend::Native)
	{
#if WITH_EXTENDEDFIREBASE_SDK
		FEFBError NativeErr;
		const bool bUsePackagedConfig = (PLATFORM_ANDROID || PLATFORM_IOS) && Settings && Settings->bUseNativeConfigOnMobile
			&& !OptionsOverride && !EmulatorConfig.bEnabled && AppName == TEXT("[DEFAULT]");
		firebase::App* Native = FEFBAppRegistry::Get().GetOrCreateApp(AppName, ActiveOptions, EmulatorConfig, NativeErr, bUsePackagedConfig);
		if (!Native)
		{
			UE_LOG(LogExtendedFirebase, Warning, TEXT("Native firebase::App creation failed (%s); falling back to Rest back end."), *NativeErr.Result.Message);
			ActiveBackend = EEFBActiveBackend::Rest;
			BackendSelectionReason = TEXT("REST fallback. ") + NativeErr.Result.Message;
		}
		else if (bUsePackagedConfig)
		{
			// The shared environment may hold a desktop Web app ID and API key. Keep
			// follow-up service requests on the same app as the native SDK.
			const auto& Mobile = Native->options();
			ActiveOptions.AppId = UTF8_TO_TCHAR(Mobile.app_id());
			ActiveOptions.ApiKey = UTF8_TO_TCHAR(Mobile.api_key());
		}
#else
		ActiveBackend = EEFBActiveBackend::Rest;
		BackendSelectionReason = TEXT("Native SDK not compiled in; fell back to Rest");
#endif
	}

	InitError = FEFBError::Ok(EEFBService::App);
	SetState(EEFServiceState::Ready);

	UE_LOG(LogExtendedFirebase, Log, TEXT("Firebase initialized: app=%s env=%s project=%s backend=%s emulator=%s"),
		*AppName, *EnvironmentName, *ActiveOptions.ProjectId,
		EFBAppPrivate::BackendToString(ActiveBackend),
		EmulatorConfig.bEnabled ? TEXT("true") : TEXT("false"));

	FEFBAppInitializedMessage InitMsg;
	InitMsg.AppName = AppName;
	InitMsg.Environment = EnvironmentName;
	InitMsg.Backend = ActiveBackend;
	InitMsg.ProjectId = ActiveOptions.ProjectId;
	BroadcastFirebaseMessage(EFBTags::AppInitialized, InitMsg);

	FlushStartingQueue(FEFBError::Ok(EEFBService::App));
}

void UEFBAppSubsystem::ConfigureForTesting(const FEFBAppOptions& InOptions, TSharedPtr<IEFBClock> InClock, EEFBActiveBackend InBackend, const FEFBEmulatorConfig& InEmulator)
{
	if (InClock.IsValid())
	{
		TSharedPtr<IEFBRequestAuthorizer> PreservedAuthorizer;
		TFunction<void(EEFBService, bool)> PreservedBreakerCb;
		if (RestClient.IsValid())
		{
			PreservedAuthorizer = RestClient->GetConfig().DefaultAuthorizer;
			PreservedBreakerCb = RestClient->OnCircuitBreakerChanged;
			RestClient->Shutdown();
		}
		Clock = InClock;
		ServerClock = MakeShared<FEFBServerClock>(Clock);
		LastTickMonotonic = Clock->NowMonotonicSeconds();
		LastTickUtc = Clock->NowUtc();
		FEFBRestClientConfig RestCfg;
		RestCfg.ProjectId = InOptions.ProjectId;
		RestCfg.EmulatorConfig = InEmulator;
		RestCfg.Clock = Clock;
		RestCfg.ServerClock = ServerClock;
		RestCfg.DefaultAuthorizer = PreservedAuthorizer;
		RestCfg.DefaultMaxRetries = 0;
		RestClient = MakeShared<FEFBRestClient>(RestCfg);
		RestClient->OnCircuitBreakerChanged = MoveTemp(PreservedBreakerCb);
	}
	else if (RestClient.IsValid())
	{
		RestClient->SetProjectId(InOptions.ProjectId);
		RestClient->SetEmulatorConfig(InEmulator);
	}

	ActiveOptions = InOptions;
	EmulatorConfig = InEmulator;
	ActiveBackend = InBackend;
	EnvironmentName = TEXT("Test");
	BackendSelectionReason = TEXT("Configured for testing");

	if (!ActiveOptions.IsConfigured())
	{
		InitError = FEFBError::NotConfigured(EEFBService::App, TEXT("Test options missing ProjectId."));
		SetState(EEFServiceState::NotConfigured);
	}
	else
	{
		if (ActiveBackend == EEFBActiveBackend::Native)
		{
#if WITH_EXTENDEDFIREBASE_SDK
			FEFBError NativeErr;
			if (!FEFBAppRegistry::Get().GetOrCreateApp(AppName, ActiveOptions, EmulatorConfig, NativeErr))
			{
				ActiveBackend = EEFBActiveBackend::Rest;
			}
#else
			ActiveBackend = EEFBActiveBackend::Rest;
#endif
		}
		InitError = FEFBError::Ok(EEFBService::App);
		SetState(EEFServiceState::Ready);
		FlushStartingQueue(FEFBError::Ok(EEFBService::App));
	}
}

void UEFBAppSubsystem::SetStateForTesting(EEFServiceState NewState, const FEFBError& Error)
{
	InitError = Error;
	SetState(NewState);
	if (NewState == EEFServiceState::Ready || NewState == EEFServiceState::Error || NewState == EEFServiceState::NotConfigured)
	{
		FlushStartingQueue(NewState == EEFServiceState::Ready ? FEFBError::Ok(EEFBService::App) : (Error.IsOk() ? FEFBError::NotConfigured(EEFBService::App) : Error));
	}
}

void UEFBAppSubsystem::SetState(EEFServiceState NewState)
{
	if (State == NewState)
	{
		return;
	}
	const EEFServiceState OldState = State;
	State = NewState;
	if (NewState == EEFServiceState::Ready) OnAppReady.Broadcast();

	FEFBServiceStateMessage Msg;
	Msg.Service = EEFBService::App;
	Msg.OldState = OldState;
	Msg.NewState = NewState;
	BroadcastFirebaseMessage(EFBTags::ServiceStateChanged, Msg);
}

void UEFBAppSubsystem::WhenReady(TFunction<void(const FEFBError& Error)> Callback)
{
	if (!ValidateGameThread(Callback))
	{
		return;
	}
	if (!Callback)
	{
		return;
	}

	if (State == EEFServiceState::Ready || State == EEFServiceState::Degraded)
	{
		DeferError(FEFBError::Ok(EEFBService::App), MoveTemp(Callback));
		return;
	}

	if (State == EEFServiceState::Starting)
	{
		const UEFBSettings* Settings = UEFBSettings::Get();
		const int32 Cap = Settings ? FMath::Max(1, Settings->MaxCallsWhileStarting) : 64;
		if (StartingWaiters.Num() >= Cap)
		{
			DeferError(FEFBError::Make(EEFBService::App, EFBResultCodes::ResourceExhausted,
				TEXT("Too many calls queued while Firebase is starting."), true, 0, TEXT("RESOURCE_EXHAUSTED")), MoveTemp(Callback));
			return;
		}
		StartingWaiters.Add(FStartingWaiter{ MoveTemp(Callback) });
		return;
	}

	const FEFBError Err = InitError.IsOk() ? FEFBError::NotConfigured(EEFBService::App) : InitError;
	DeferError(Err, MoveTemp(Callback));
}

bool UEFBAppSubsystem::EnsureReadyOrQueue(EEFBService Service, TFunction<void()> RunWhenReady, TFunction<void(const FEFBError&)> OnError)
{
	if (State == EEFServiceState::Ready || State == EEFServiceState::Degraded)
	{
		return true;
	}

	if (State == EEFServiceState::Starting)
	{
		WhenReady([Service, RunWhenReady = MoveTemp(RunWhenReady), OnError = MoveTemp(OnError)](const FEFBError& ReadyErr) mutable
		{
			if (!ReadyErr.IsOk())
			{
				FEFBError Adapted = ReadyErr;
				Adapted.Service = Service;
				if (OnError) OnError(Adapted);
				return;
			}
			if (RunWhenReady) RunWhenReady();
		});
		return false;
	}

	FEFBError Err = InitError.IsOk() ? FEFBError::NotConfigured(Service) : InitError;
	Err.Service = Service;
	DeferError(Err, MoveTemp(OnError));
	return false;
}

void UEFBAppSubsystem::FlushStartingQueue(const FEFBError& ResultError)
{
	if (StartingWaiters.Num() == 0)
	{
		return;
	}
	TArray<FStartingWaiter> Waiters = MoveTemp(StartingWaiters);
	StartingWaiters.Reset();
	for (FStartingWaiter& W : Waiters)
	{
		DeferError(ResultError, MoveTemp(W.Callback));
	}
}

FString UEFBAppSubsystem::GetEffectiveLanguageCode() const
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (Settings && !Settings->LanguageCode.IsEmpty())
	{
		return Settings->LanguageCode;
	}
	const FCulturePtr Culture = FInternationalization::Get().GetCurrentCulture();
	return Culture.IsValid() ? Culture->GetName() : TEXT("en-US");
}

void UEFBAppSubsystem::NotifyBeforeSignOut(bool bClearFirestoreCache)
{
	// 1. Listeners and subsystems clean up first (§11.5)
	OnBeforeSignOut.Broadcast(bClearFirestoreCache);
	// 2. Cancel all remaining in-flight user-scoped REST calls without shutting down the client (§11.5)
	if (RestClient.IsValid())
	{
		RestClient->Reset();
	}
	// 3. Allow best-effort sign-out finalizers (e.g. offline presence write) to fire while token is still present
	OnSignOutFinalize.Broadcast();
}

void UEFBAppSubsystem::ConfigureRestAuthorizer(TSharedPtr<IEFBRequestAuthorizer> Authorizer)
{
	if (RestClient.IsValid())
	{
		RestClient->SetDefaultAuthorizer(MoveTemp(Authorizer));
	}
}

bool UEFBAppSubsystem::TickClockGapWatchdog(float DeltaTime)
{
	(void)DeltaTime;
	if (!Clock.IsValid())
	{
		return false;
	}
	const double NowMono = Clock->NowMonotonicSeconds();
	const FDateTime NowUtc = Clock->NowUtc();

	const double MonoDelta = NowMono - LastTickMonotonic;
	const double UtcDelta = FMath::Abs((NowUtc - LastTickUtc).GetTotalSeconds());
	LastTickMonotonic = NowMono;
	LastTickUtc = NowUtc;

	// > 60s gap between ticks (sleeping laptop, debugger pause, clock change, §11.9, §11.12)
	if (MonoDelta > 60.0 || UtcDelta > 60.0)
	{
		UE_LOG(LogExtendedFirebase, Log, TEXT("Detected clock/tick gap (mono=%.1fs, utc=%.1fs); refreshing stale state."), MonoDelta, UtcDelta);
		OnClockGapOrResume.Broadcast();
	}
	return true;
}

void UEFBAppSubsystem::HandleApplicationEnteredForeground()
{
	UE_LOG(LogExtendedFirebase, Verbose, TEXT("Application returned to foreground; notifying Firebase services."));
	OnClockGapOrResume.Broadcast();
}

void UEFBAppSubsystem::HandleApplicationWillEnterBackground()
{
	UE_LOG(LogExtendedFirebase, Verbose, TEXT("Application entering background; notifying Firebase services."));
	OnWillEnterBackground.Broadcast();
}

FEFServiceStatus UEFBAppSubsystem::BuildStatus() const
{
	FEFServiceStatus St;
	St.Service = TEXT("Firebase");
	St.State = (State == EEFServiceState::Ready && OpenCircuitBreakers.Num() > 0) ? EEFServiceState::Degraded : State;

	if (State == EEFServiceState::NotConfigured)
	{
		St.Summary = TEXT("Not configured (no ProjectId)");
		if (!InitError.IsOk())
		{
			St.Details.Add(TEXT("LastError"), InitError.Result.Code);
		}
		return St;
	}

	bool bSignedIn = false;
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UEFBAuthSubsystem* Auth = GI->GetSubsystem<UEFBAuthSubsystem>())
		{
			bSignedIn = Auth->IsSignedIn();
		}
	}

	const int32 InFlightRest = RestClient.IsValid() ? RestClient->GetInFlightCount() : 0;
	const int32 TotalPending = StartingWaiters.Num() + InFlightRest;

	// Never expose API keys, tokens, or uid (§8.1, §10.4)
	const FString AppTag = AppName.Equals(TEXT("[DEFAULT]"), ESearchCase::IgnoreCase)
		? FString()
		: FString::Printf(TEXT("[%s] "), *AppName);
	St.Summary = FString::Printf(TEXT("%s%s (%s, %s%s, user: %s, pending: %d)"),
		*AppTag,
		*ActiveOptions.ProjectId,
		*EnvironmentName,
		EFBAppPrivate::BackendToString(ActiveBackend),
		EmulatorConfig.bEnabled ? TEXT("+emulator") : TEXT(""),
		bSignedIn ? TEXT("signed in") : TEXT("signed out"),
		TotalPending);

	St.Details.Add(TEXT("AppName"), AppName);
	St.Details.Add(TEXT("Backend"), EFBAppPrivate::BackendToString(ActiveBackend));
	St.Details.Add(TEXT("Environment"), EnvironmentName);
	St.Details.Add(TEXT("Emulator"), EmulatorConfig.bEnabled ? TEXT("true") : TEXT("false"));
	St.Details.Add(TEXT("SignedIn"), bSignedIn ? TEXT("true") : TEXT("false"));
	St.Details.Add(TEXT("ActiveListeners"), LexToString(ActiveListenerCount));
	St.Details.Add(TEXT("PendingCalls"), LexToString(TotalPending));
	if (RestClient.IsValid())
	{
		St.Details.Add(TEXT("InFlightRestRequests"), LexToString(InFlightRest));
	}
	if (OpenCircuitBreakers.Num() > 0)
	{
		St.Details.Add(TEXT("OpenCircuitBreakers"), LexToString(OpenCircuitBreakers.Num()));
	}
	if (!InitError.IsOk())
	{
		St.Details.Add(TEXT("InitError"), InitError.Result.Code);
		St.Details.Add(TEXT("LastError"), InitError.Result.Code);
	}
	else if (!LastErrorCode.IsEmpty())
	{
		St.Details.Add(TEXT("LastError"), LastErrorCode);
	}
	return St;
}

FString UEFBAppSubsystem::BuildRuntimeDoctorReport() const
{
	FString Report;
	Report += TEXT("=== Extended.Firebase.Doctor (Runtime) ===\n");
	Report += FString::Printf(TEXT("  AppName:          %s\n"), *AppName);
	Report += FString::Printf(TEXT("  State:            %s\n"), FEFServiceStatusRegistry::StateToString(State));
	Report += FString::Printf(TEXT("  Environment:      %s\n"), *EnvironmentName);
	Report += FString::Printf(TEXT("  ProjectId:        %s\n"), ActiveOptions.ProjectId.IsEmpty() ? TEXT("(unconfigured)") : *ActiveOptions.ProjectId);
	Report += FString::Printf(TEXT("  ActiveBackend:    %s (%s)\n"), EFBAppPrivate::BackendToString(ActiveBackend), *BackendSelectionReason);
	Report += FString::Printf(TEXT("  NativeSDK:        %s (compiled version: %d)\n"), EFBLog::IsNativeSdkCompiledIn() ? TEXT("compiled in") : TEXT("not linked"), EFBLog::GetCompiledSdkVersion());
	Report += FString::Printf(TEXT("  DevFeatures:      %s\n"), EFBLog::IsDevFeaturesAllowed() ? TEXT("allowed") : TEXT("disabled"));
	Report += FString::Printf(TEXT("  Emulators:        %s (host=%s)\n"), EmulatorConfig.bEnabled ? TEXT("enabled") : TEXT("disabled"), *EmulatorConfig.Host);

	if (const UEFBBuildSettings* BuildSettings = UEFBBuildSettings::Get())
	{
		const TArray<FString> Mismatches = BuildSettings->FindRebuildMismatches();
		if (Mismatches.Num() > 0)
		{
			Report += TEXT("  BuildSettingsMismatches:\n");
			for (const FString& M : Mismatches)
			{
				Report += FString::Printf(TEXT("    - %s\n"), *M);
			}
		}
		else
		{
			Report += TEXT("  BuildSettings:    in sync with compiled binary\n");
		}
	}
	return Report;
}
