// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EPFAnalyticsSubsystem.h"
#include "UnrealExtendedPlayFab.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Analytics/EFAnalyticsSubsystem.h"
#include "Analytics/EPFAnalyticsSinkSubsystem.h"
#include "Messages/EFMessageSubsystem.h"
#include "Async/EFCallContext.h"
#endif
#include "Engine/GameInstance.h"
#include "Auth/EPFAuthSubsystem.h"
#include "Shared/EPFSettings.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "GameFramework/GameModeBase.h"
#include "Containers/Ticker.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"

namespace
{
	constexpr const TCHAR* TelemetryNamespace = TEXT("custom.telemetry");
	constexpr const TCHAR* TelemetrySchemaVersion = TEXT("1");
	constexpr const TCHAR* TelemetrySourceAuto = TEXT("auto");
	constexpr const TCHAR* TelemetrySourceManual = TEXT("manual");
	constexpr const TCHAR* TelemetryScopePlayer = TEXT("player");
	constexpr const TCHAR* TelemetryScopeCharacter = TEXT("character");
	constexpr const TCHAR* TelemetryScopeTitle = TEXT("title");

	/** One event in the plugin's telemetry envelope, as WriteTelemetryEvents takes it. */
	TSharedRef<FJsonObject> MakeTelemetryEventJson(
		const FString& EventName,
		const TMap<FString, FString>& Body,
		const FString& EventSource,
		const FString& EventScope,
		const FString& TargetId,
		const FString& ClientTimestamp,
		bool bWasQueuedOffline,
		const TMap<FString, FString>& ExtraPayloadFields,
		const FString& OriginalId = FString())
	{
		TSharedRef<FJsonObject> EventObj = MakeShared<FJsonObject>();
		EventObj->SetStringField(TEXT("EventNamespace"), TelemetryNamespace);
		EventObj->SetStringField(TEXT("Name"), EventName);
		EventObj->SetStringField(TEXT("OriginalTimestamp"), ClientTimestamp);
		if (!OriginalId.IsEmpty()) EventObj->SetStringField(TEXT("OriginalId"), OriginalId);

		TSharedRef<FJsonObject> PayloadObj = MakeShared<FJsonObject>();
		// Extra fields go in first, so the envelope's own fields win a name clash.
		for (const TPair<FString, FString>& Field : ExtraPayloadFields)
		{
			PayloadObj->SetStringField(Field.Key, Field.Value);
		}
		PayloadObj->SetStringField(TEXT("schema_version"), TelemetrySchemaVersion);
		PayloadObj->SetStringField(TEXT("event_source"), EventSource);
		PayloadObj->SetStringField(TEXT("event_scope"), EventScope);
		PayloadObj->SetStringField(TEXT("client_timestamp"), ClientTimestamp);
		PayloadObj->SetBoolField(TEXT("was_queued_offline"), bWasQueuedOffline);
		if (!TargetId.IsEmpty())
		{
			PayloadObj->SetStringField(TEXT("target_id"), TargetId);
		}

		TSharedRef<FJsonObject> PropertiesObj = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& Pair : Body)
		{
			PropertiesObj->SetStringField(Pair.Key, Pair.Value);
		}
		PayloadObj->SetObjectField(TEXT("properties"), PropertiesObj);
		EventObj->SetObjectField(TEXT("Payload"), PayloadObj);
		return EventObj;
	}
}

// ── Helpers ───────────────────────────────────────────────────────────────────

FString UEPFAnalyticsSubsystem::GetQueueFilePath() const
{
	// Use path-safe, case-preserving components even on case-insensitive filesystems.
	const FString PlayerId = GetPlayFabId();
	if (PlayerId.IsEmpty() || !IsConfigured()) return {};
	const FTCHARToUTF8 Title(*GetSettings()->TitleId);
	const FTCHARToUTF8 Player(*PlayerId);
	return FPaths::ProjectSavedDir() / TEXT("EPF") / TEXT("Analytics") /
		BytesToHex(reinterpret_cast<const uint8*>(Title.Get()), Title.Length()) /
		(BytesToHex(reinterpret_cast<const uint8*>(Player.Get()), Player.Length()) + TEXT(".json"));
}

void UEPFAnalyticsSubsystem::ResetAccountCache()
{
	// Anonymous startup events belong only to the first login in this game
	// instance. A signed-out interval after logout must not feed the next user.
	TArray<FEPFQueuedEvent> Startup;
	if (bBeforeFirstLogin) Startup = MoveTemp(OfflineQueue);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// Foundation can still be holding a batch for consent or an unavailable sink.
	// Cut off only PlayFab delivery. Other destinations retain their own policies.
	else if (const auto* Stream = UEFAnalyticsSubsystem::Get(this))
	{
		FoundationCutoff = Stream->GetLastSequence();
	}
#endif
	bBeforeFirstLogin = false;
	OfflineQueue.Reset();
	if (GetPlayFabId().IsEmpty()) return;

	LoadQueueFromDisk();
	OfflineQueue.Append(MoveTemp(Startup));
	const int32 Excess = OfflineQueue.Num() - FMath::Max(1, GetSettings()->OfflineQueueLimit);
	if (Excess > 0) OfflineQueue.RemoveAt(0, Excess);
}

// ── Lifecycle ─────────────────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	EventsLoggedCount = 0;
	SessionStartTime  = FDateTime::UtcNow();

	const UEPFSettings* Settings = GetSettings();
	bAutoAnalyticsEnabled = Settings && Settings->bAutoAnalyticsEnabled;

	if (!GetPlayFabId().IsEmpty()) ResetAccountCache();

	if (bAutoAnalyticsEnabled)
	{
		RegisterAutoTrackingHooks();

		if (Settings && Settings->AutoAnalyticsConfig.bTrackSessionStart)
		{
			TMap<FString, FString> Body;
			Body.Add(TEXT("Platform"),     FString(FPlatformProperties::PlatformName()));
			DispatchOrQueue(TEXT("session_start"), Body);
		}
	}
}

void UEPFAnalyticsSubsystem::Deinitialize()
{
	if (bAutoAnalyticsEnabled)
	{
		const UEPFSettings* Settings = GetSettings();
		if (Settings && Settings->AutoAnalyticsConfig.bTrackSessionEnd)
		{
			const FDateTime Now = FDateTime::UtcNow();
			const FTimespan Duration = Now - SessionStartTime;

			TMap<FString, FString> Body;
			Body.Add(TEXT("SessionDurationSeconds"), FString::FromInt(FMath::FloorToInt32(Duration.GetTotalSeconds())));
			Body.Add(TEXT("EventsLogged"),           FString::FromInt(EventsLoggedCount));
			DispatchOrQueue(TEXT("session_end"), Body);
		}

		UnregisterAutoTrackingHooks();
	}

	Super::Deinitialize();
}

// ── Auto Tracking Toggle ──────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::SetAutoAnalyticsEnabled(bool bEnabled)
{
	if (bAutoAnalyticsEnabled == bEnabled)
	{
		return;
	}

	bAutoAnalyticsEnabled = bEnabled;

	if (bEnabled)
	{
		RegisterAutoTrackingHooks();
	}
	else
	{
		UnregisterAutoTrackingHooks();
	}

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAnalyticsSubsystem — Auto analytics %s"),
		bEnabled ? TEXT("enabled") : TEXT("disabled"));
}

bool UEPFAnalyticsSubsystem::IsAutoAnalyticsEnabled() const
{
	return bAutoAnalyticsEnabled;
}

// ── Hook Registration ─────────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::RegisterAutoTrackingHooks()
{
	const UEPFSettings* Settings = GetSettings();
	const FEPFAutoAnalyticsConfig& Cfg = Settings ? Settings->AutoAnalyticsConfig : FEPFAutoAnalyticsConfig();

	// ── PlayFab auth (login / logout) ─────────────────────────────────────────
	if (UEPFAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UEPFAuthSubsystem>())
	{
		Auth->OnLoginComplete.AddUniqueDynamic(this,  &UEPFAnalyticsSubsystem::OnPlayFabLoginCompleted);
		Auth->OnLoggingOut.AddUObject(this, &UEPFAnalyticsSubsystem::OnPlayFabLoggingOut);
	}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (auto* Messages = UEFMessageSubsystem::Get(this))
	{
		const auto Channel = FGameplayTag::RequestGameplayTag(TEXT("Extended.PlayFab.SessionChanged"));
		// Enabling while signed in must not reinterpret a replay as a new login.
		if (IsAuthenticated()) LastAutoLoginGeneration = GetSessionGeneration();
		auto OnSession = [this](FGameplayTag Tag, const FEPFSessionChangedMessage& Change)
		{
			if (!Change.bAuthenticated || !bAutoAnalyticsEnabled || !IsAuthenticated() ||
				LastAutoLoginGeneration == GetSessionGeneration()) return;
			const auto* Bus = UEFMessageSubsystem::Get(this);
			const auto* Record = Bus ? Bus->GetCurrentMessage() : nullptr;
			if (!Record || Record->SourceClass != UEPFAuthSubsystem::StaticClass()->GetFName()) return;
			LastAutoLoginGeneration = GetSessionGeneration();
			const auto* Config = GetSettings();
			if (!Config || !Config->AutoAnalyticsConfig.bTrackLogin) return;
			// If this destination already receives the session message, let Foundation own
			// consent and batching. An unrelated sink must not disable automatic login tracking.
			const auto* Stream = UEFAnalyticsSubsystem::Get(this);
			const auto* Adapter = GetGameInstance()->GetSubsystem<UEPFAnalyticsSinkSubsystem>();
			if (Stream && Stream->IsMessageForwarded(Tag) && Adapter && Adapter->GetSink() &&
				Stream->HasSink(FEPFAnalyticsSink::StaticSinkName(), Adapter->GetSink().Get())) return;
			EFCallContext::FScope AutoLoginWrite(EFCallContext::New());
			DispatchOrQueue(TEXT("player_login"), {});
		};
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		auto Listener = Messages->RegisterListenerFrom<FEPFSessionChangedMessage>(
			GetGameInstance()->GetSubsystem<UEPFAuthSubsystem>(), Channel, MoveTemp(OnSession), this);
#else
		auto Listener = Messages->RegisterListener<FEPFSessionChangedMessage>(Channel, MoveTemp(OnSession), EEFMessageMatch::ExactMatch, this);
#endif
		RemoveSessionListener = [Listener]() mutable { Listener.Unregister(); };
	}
#endif

	// ── Level transitions ─────────────────────────────────────────────────────
	PreLoadMapHandle  = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this,          &UEPFAnalyticsSubsystem::OnPreLoadMap);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UEPFAnalyticsSubsystem::OnPostLoadMap);

	// ── App focus ─────────────────────────────────────────────────────────────
	AppDeactivateHandle = FCoreDelegates::ApplicationWillDeactivateDelegate.AddUObject(this, &UEPFAnalyticsSubsystem::OnAppDeactivated);
	AppActivateHandle   = FCoreDelegates::ApplicationHasReactivatedDelegate.AddUObject(this, &UEPFAnalyticsSubsystem::OnAppActivated);

	// ── Network failure ───────────────────────────────────────────────────────
	if (Cfg.bTrackNetworkFailure && GEngine)
	{
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddWeakLambda(this,
			[this](UWorld* World, UNetDriver*, ENetworkFailure::Type FailureType, const FString&)
			{
				const UEPFSettings* S = GetSettings();
				if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackNetworkFailure ||
					!World || World->GetGameInstance() != GetGameInstance()) return;

				TMap<FString, FString> Body;
				Body.Add(TEXT("FailureType"), ENetworkFailure::ToString(FailureType));
				DispatchOrQueue(TEXT("network_failure"), Body);
			});
	}

	// ── Crash detection ───────────────────────────────────────────────────────
	// In a crash context we MUST NOT make a network call.
	// Write directly to the offline queue on disk — it will be sent on the next session.
	if (Cfg.bTrackCrash)
	{
		CrashHandle = FCoreDelegates::OnHandleSystemError.AddLambda([this]()
		{
			const UEPFSettings* S = GetSettings();
			if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackCrash) return;

			FEPFQueuedEvent Queued;
			Queued.EventName  = TEXT("crash_detected");
			Queued.Timestamp  = FDateTime::UtcNow().ToIso8601();
			Queued.Body.Add(TEXT("Platform"), FString(FPlatformProperties::PlatformName()));
			OfflineQueue.Add(MoveTemp(Queued));
			SaveQueueToDisk(); // Best-effort — writes before the process dies
		});
	}

	// ── Low memory ────────────────────────────────────────────────────────────
	if (Cfg.bTrackLowMemory)
	{
		LowMemoryHandle = FCoreDelegates::ApplicationShouldUnloadResourcesDelegate.AddWeakLambda(this, [this]()
		{
			const UEPFSettings* S = GetSettings();
			if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackLowMemory) return;
			DispatchOrQueue(TEXT("low_memory_warning"), {});
		});
	}

	// ── Multiplayer player connections (server / listen-server only) ───────────
	if (Cfg.bTrackPlayerConnections)
	{
		PlayerJoinedHandle = FGameModeEvents::GameModePostLoginEvent.AddWeakLambda(this,
			[this](AGameModeBase* GameMode, APlayerController*)
			{
				const UEPFSettings* S = GetSettings();
				if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackPlayerConnections ||
					!GameMode || GameMode->GetGameInstance() != GetGameInstance()) return;
				DispatchOrQueue(TEXT("player_joined"), {});
			});

		PlayerLeftHandle = FGameModeEvents::GameModeLogoutEvent.AddWeakLambda(this,
			[this](AGameModeBase* GameMode, AController*)
			{
				const UEPFSettings* S = GetSettings();
				if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackPlayerConnections ||
					!GameMode || GameMode->GetGameInstance() != GetGameInstance()) return;
				DispatchOrQueue(TEXT("player_left"), {});
			});
	}

	// ── Input device (gamepad connected / disconnected) ────────────────────────
	// FCoreDelegates::OnUserInputDeviceConnectionChange was removed in UE5.
	// The delegate now lives on IPlatformInputDeviceMapper.
	if (Cfg.bTrackInputDeviceChanged)
	{
		InputDeviceHandle = IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().AddWeakLambda(this,
			[this](EInputDeviceConnectionState ConnectionState, FPlatformUserId /*UserId*/, FInputDeviceId /*DeviceId*/)
			{
				const UEPFSettings* S = GetSettings();
				if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackInputDeviceChanged) return;

				const bool bConnected = (ConnectionState == EInputDeviceConnectionState::Connected);
				TMap<FString, FString> Body;
				Body.Add(TEXT("Connected"), bConnected ? TEXT("true") : TEXT("false"));
				DispatchOrQueue(TEXT("input_device_changed"), Body);
			});
	}

	// ── FPS sampling (recurring ticker) ──────────────────────────────────────
	if (Cfg.bTrackFrameRate)
	{
		const float Interval = FMath::Max(Cfg.FrameRateSampleIntervalSeconds, 30.0f);
		FpsTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateWeakLambda(this, [this](float DeltaTime) -> bool
			{
				const UEPFSettings* S = GetSettings();
				if (!bAutoAnalyticsEnabled || !S || !S->AutoAnalyticsConfig.bTrackFrameRate)
				{
					return false; // Stop ticking if disabled at runtime
				}
				// Use FApp::GetDeltaTime() for current frame time (GAverageFPS is not reliably exported)
				const float FrameDelta = FApp::GetDeltaTime();
				const float FPS = (FrameDelta > SMALL_NUMBER) ? (1.0f / FrameDelta) : 0.0f;
				TMap<FString, FString> Body;
				Body.Add(TEXT("AverageFPS"), FString::Printf(TEXT("%.1f"), FPS));
				DispatchOrQueue(TEXT("fps_sample"), Body);
				return true; // Keep ticking
			}),
			Interval
		);
	}

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAnalyticsSubsystem — Auto-tracking hooks registered"));
}

void UEPFAnalyticsSubsystem::UnregisterAutoTrackingHooks()
{
	if (RemoveSessionListener)
	{
		RemoveSessionListener();
		RemoveSessionListener = nullptr;
	}
	// PlayFab auth — RemoveDynamic mirrors AddDynamic (no FDelegateHandle involved)
	if (UEPFAuthSubsystem* Auth = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEPFAuthSubsystem>() : nullptr)
	{
		Auth->OnLoginComplete.RemoveDynamic(this,  &UEPFAnalyticsSubsystem::OnPlayFabLoginCompleted);
		Auth->OnLoggingOut.RemoveAll(this);
	}

	// Level transitions
	FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);

	// App focus
	FCoreDelegates::ApplicationWillDeactivateDelegate.Remove(AppDeactivateHandle);
	FCoreDelegates::ApplicationHasReactivatedDelegate.Remove(AppActivateHandle);

	// Engine-level hooks
	if (GEngine) { GEngine->OnNetworkFailure().Remove(NetworkFailureHandle); }
	FCoreDelegates::OnHandleSystemError.Remove(CrashHandle);
	FCoreDelegates::ApplicationShouldUnloadResourcesDelegate.Remove(LowMemoryHandle);
	FGameModeEvents::GameModePostLoginEvent.Remove(PlayerJoinedHandle);
	FGameModeEvents::GameModeLogoutEvent.Remove(PlayerLeftHandle);
	// Input device mapper
	IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().Remove(InputDeviceHandle);

	// FPS ticker
	if (FpsTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(FpsTickerHandle);
	}

	// Reset all handles
	PreLoadMapHandle    = FDelegateHandle();
	PostLoadMapHandle   = FDelegateHandle();
	AppDeactivateHandle = FDelegateHandle();
	AppActivateHandle   = FDelegateHandle();
	NetworkFailureHandle= FDelegateHandle();
	CrashHandle         = FDelegateHandle();
	LowMemoryHandle     = FDelegateHandle();
	PlayerJoinedHandle  = FDelegateHandle();
	PlayerLeftHandle    = FDelegateHandle();
	InputDeviceHandle   = FDelegateHandle();
	FpsTickerHandle     = FTSTicker::FDelegateHandle();

	EF_LOG(ExtendedPlayFab, Log, TEXT("EPFAnalyticsSubsystem — Auto-tracking hooks unregistered"));
}

// ── Auto-Tracking Callbacks ───────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::OnPlayFabLoginCompleted(const FEPFResult& Result, const FString& PlayFabId)
{
	if (!Result.bSuccess || !PlayFabId.Equals(GetPlayFabId(), ESearchCase::CaseSensitive)) return;

	const UEPFSettings* Settings = GetSettings();
	if (!Settings) return;

#if !EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (Settings->AutoAnalyticsConfig.bTrackLogin && LastAutoLoginGeneration != GetSessionGeneration())
	{
		LastAutoLoginGeneration = GetSessionGeneration();
		DispatchOrQueue(TEXT("player_login"), {});
	}
#endif

	if (Settings->AutoAnalyticsConfig.bTrackDeviceInfo)
	{
		TMap<FString, FString> Body;
		Body.Add(TEXT("OS"), FPlatformMisc::GetOSVersion());
		Body.Add(TEXT("Device"), FString(FPlatformProperties::PlatformName()));
		WriteTelemetryEvent(TEXT("device_info"), Body, TelemetrySourceAuto, TelemetryScopePlayer);
	}

	// Authenticated — flush any events that were queued offline.
	FlushOfflineQueue();
}

void UEPFAnalyticsSubsystem::OnPlayFabLoggingOut()
{
	const UEPFSettings* Settings = GetSettings();
	if (Settings && Settings->AutoAnalyticsConfig.bTrackLogout && !GetEntityToken().IsEmpty())
	{
		// Best effort under the departing token. Never transfer logout to the next player.
		WriteTelemetryEvent(TEXT("player_logout"), {}, TelemetrySourceAuto, TelemetryScopePlayer);
	}
}

void UEPFAnalyticsSubsystem::OnPreLoadMap(const FWorldContext& Context, const FString& MapName)
{
	if (Context.OwningGameInstance != GetGameInstance()) return;
	const UEPFSettings* Settings = GetSettings();
	if (Settings && Settings->AutoAnalyticsConfig.bTrackLevelChange)
	{
		TMap<FString, FString> Body;
		// Travel options can contain account-specific values.
		int32 Options;
		Body.Add(TEXT("MapName"), MapName.FindChar(TEXT('?'), Options) ? MapName.Left(Options) : MapName);
		DispatchOrQueue(TEXT("level_change_started"), Body);
	}
}

void UEPFAnalyticsSubsystem::OnPostLoadMap(UWorld* World)
{
	const UEPFSettings* Settings = GetSettings();
	if (Settings && Settings->AutoAnalyticsConfig.bTrackLevelChange && World && World->GetGameInstance() == GetGameInstance())
	{
		TMap<FString, FString> Body;
		Body.Add(TEXT("MapName"), World->GetMapName());
		DispatchOrQueue(TEXT("level_loaded"), Body);
	}
}

void UEPFAnalyticsSubsystem::OnAppDeactivated()
{
	const UEPFSettings* Settings = GetSettings();
	if (Settings && Settings->AutoAnalyticsConfig.bTrackAppBackground)
	{
		DispatchOrQueue(TEXT("app_backgrounded"), {});
	}
}

void UEPFAnalyticsSubsystem::OnAppActivated()
{
	const UEPFSettings* Settings = GetSettings();
	if (Settings && Settings->AutoAnalyticsConfig.bTrackAppForeground)
	{
		DispatchOrQueue(TEXT("app_foregrounded"), {});
	}
}

// ── Dispatch or Queue ─────────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::DispatchOrQueue(const FString& EventName, const TMap<FString, FString>& Body)
{
	if (!GetEntityToken().IsEmpty())
	{
		WriteTelemetryEvent(EventName, Body, TelemetrySourceAuto, TelemetryScopePlayer);
		return;
	}

	if (!bBeforeFirstLogin && GetPlayFabId().IsEmpty()) return;
	const UEPFSettings* Settings = GetSettings();
	const int32 QueueLimit = Settings ? FMath::Max(Settings->OfflineQueueLimit, 1) : 100;

	// Drop the oldest entry if we're at capacity.
	if (OfflineQueue.Num() >= QueueLimit)
	{
		OfflineQueue.RemoveAt(0);
		EF_LOG(ExtendedPlayFab, Warning,
			TEXT("EPFAnalyticsSubsystem — Offline queue full (%d), dropping oldest event"), QueueLimit);
	}

	FEPFQueuedEvent Queued;
	Queued.EventName  = EventName;
	Queued.Body       = Body;
	Queued.Timestamp  = FDateTime::UtcNow().ToIso8601();
	OfflineQueue.Add(MoveTemp(Queued));

	SaveQueueToDisk();

	EF_LOG(ExtendedPlayFab, Verbose,
		TEXT("EPFAnalyticsSubsystem — Queued offline event '%s' (%d in queue)"), *EventName, OfflineQueue.Num());
}

void UEPFAnalyticsSubsystem::WriteTelemetryEvent(
	const FString& EventName,
	const TMap<FString, FString>& Body,
	const FString& EventSource,
	const FString& EventScope,
	const FString& TargetId,
	const FString& OriginalTimestamp)
{
	if (EventName.IsEmpty())
	{
		OnEventLogged.Broadcast(FEPFResult::Failure(TEXT("EventName cannot be empty")));
		return;
	}

	const FString ClientTimestamp = OriginalTimestamp.IsEmpty() ? FDateTime::UtcNow().ToIso8601() : OriginalTimestamp;

	TSharedRef<FJsonObject> RequestBody = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Events;
	Events.Add(MakeShared<FJsonValueObject>(MakeTelemetryEventJson(
		EventName, Body, EventSource, EventScope, TargetId, ClientTimestamp, !OriginalTimestamp.IsEmpty(), TMap<FString, FString>())));
	RequestBody->SetArrayField(TEXT("Events"), Events);

	SendPlayFabRequestDetailed(
		TEXT("/Event/WriteTelemetryEvents"),
		RequestBody,
		EEPFAuthMode::EntityToken,
		FOnPlayFabResponseDetailed::CreateLambda([this, EventName](const FEPFResult& Result, TSharedPtr<FJsonObject> Response)
		{
			if (Result.bSuccess)
			{
				EventsLoggedCount++;
				EF_LOG(ExtendedPlayFab, Verbose, TEXT("EPFAnalyticsSubsystem — Telemetry event logged: %s"), *EventName);
			}
			else
			{
				EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAnalyticsSubsystem — Failed to log telemetry event: %s"), *EventName);
			}

			OnEventLogged.Broadcast(Result);
		})
	);
}

// ── Offline Queue Actions ─────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::FlushOfflineQueue()
{
	if (OfflineQueue.IsEmpty())
	{
		return;
	}

	if (GetEntityToken().IsEmpty())
	{
		EF_LOG(ExtendedPlayFab, Warning,
			TEXT("EPFAnalyticsSubsystem — FlushOfflineQueue called without an entity token; skipping."));
		return;
	}

	EF_LOG(ExtendedPlayFab, Log,
		TEXT("EPFAnalyticsSubsystem — Flushing %d offline events"), OfflineQueue.Num());

	// Snapshot and clear so any new events during flush go to a fresh queue.
	TArray<FEPFQueuedEvent> Snapshot = MoveTemp(OfflineQueue);
	OfflineQueue.Reset();
	SaveQueueToDisk(); // write empty file immediately

	const uint64 OwnerGeneration = GetSessionGeneration();
	for (const FEPFQueuedEvent& Queued : Snapshot)
	{
		if (OwnerGeneration != GetSessionGeneration())
		{
			OnOfflineQueueFlushed.Broadcast(FEPFResult::Failure(TEXT("PlayFab session changed"), TEXT("Cancelled")));
			return;
		}
		WriteTelemetryEvent(Queued.EventName, Queued.Body, TelemetrySourceAuto, TelemetryScopePlayer, FString(), Queued.Timestamp);
	}

	// Broadcast a single flush-complete notification using the last dispatched state.
	OnOfflineQueueFlushed.Broadcast(FEPFResult::Success());
}

void UEPFAnalyticsSubsystem::ClearOfflineQueue()
{
	const int32 Dropped = OfflineQueue.Num();
	OfflineQueue.Reset();
	SaveQueueToDisk();

	EF_LOG(ExtendedPlayFab, Log,
		TEXT("EPFAnalyticsSubsystem — Cleared offline queue (%d events discarded)"), Dropped);
}

int32 UEPFAnalyticsSubsystem::GetOfflineQueueCount() const
{
	return OfflineQueue.Num();
}

// ── Disk Persistence ──────────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::SaveQueueToDisk() const
{
	const FString FilePath = GetQueueFilePath();
	if (FilePath.IsEmpty()) return;
	TArray<TSharedPtr<FJsonValue>> EventArray;

	for (const FEPFQueuedEvent& Queued : OfflineQueue)
	{
		TSharedRef<FJsonObject> EventObj = MakeShared<FJsonObject>();
		EventObj->SetStringField(TEXT("EventName"), Queued.EventName);
		EventObj->SetStringField(TEXT("Timestamp"),  Queued.Timestamp);

		TSharedRef<FJsonObject> BodyObj = MakeShared<FJsonObject>();
		for (const auto& Pair : Queued.Body)
		{
			BodyObj->SetStringField(Pair.Key, Pair.Value);
		}
		EventObj->SetObjectField(TEXT("Body"), BodyObj);

		EventArray.Add(MakeShared<FJsonValueObject>(EventObj));
	}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetArrayField(TEXT("events"), EventArray);

	FString JsonString;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
	if (FJsonSerializer::Serialize(Root, Writer))
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
		if (!FFileHelper::SaveStringToFile(JsonString, *FilePath))
		{
			EF_LOG(ExtendedPlayFab, Warning,
				TEXT("EPFAnalyticsSubsystem — Failed to save offline queue to: %s"), *FilePath);
		}
	}
}

void UEPFAnalyticsSubsystem::LoadQueueFromDisk()
{
	const FString FilePath = GetQueueFilePath();

	if (FilePath.IsEmpty() || !FPaths::FileExists(FilePath))
	{
		return; // Nothing to load yet.
	}

	FString JsonString;
	if (!FFileHelper::LoadFileToString(JsonString, *FilePath))
	{
		EF_LOG(ExtendedPlayFab, Warning,
			TEXT("EPFAnalyticsSubsystem — Failed to read offline queue from: %s"), *FilePath);
		return;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		EF_LOG(ExtendedPlayFab, Warning,
			TEXT("EPFAnalyticsSubsystem — Offline queue file is corrupt and will be discarded."));
		IFileManager::Get().Delete(*FilePath);
		return;
	}

	const TArray<TSharedPtr<FJsonValue>>* EventArray = nullptr;
	if (!Root->TryGetArrayField(TEXT("events"), EventArray))
	{
		return;
	}

	OfflineQueue.Reset();

	for (const TSharedPtr<FJsonValue>& Value : *EventArray)
	{
		const TSharedPtr<FJsonObject>* ObjPtr = nullptr;
		if (!Value->TryGetObject(ObjPtr) || !ObjPtr) continue;

		const TSharedPtr<FJsonObject>& Obj = *ObjPtr;

		FEPFQueuedEvent Queued;
		Obj->TryGetStringField(TEXT("EventName"), Queued.EventName);
		Obj->TryGetStringField(TEXT("Timestamp"),  Queued.Timestamp);

		const TSharedPtr<FJsonObject>* BodyObjPtr = nullptr;
		if (Obj->TryGetObjectField(TEXT("Body"), BodyObjPtr) && BodyObjPtr)
		{
			for (const auto& Pair : (*BodyObjPtr)->Values)
			{
				FString StrVal;
				if (Pair.Value->TryGetString(StrVal))
				{
					Queued.Body.Add(FString(Pair.Key.Len(), *Pair.Key), StrVal);
				}
			}
		}

		if (!Queued.EventName.IsEmpty())
		{
			OfflineQueue.Add(MoveTemp(Queued));
		}
	}

	if (OfflineQueue.Num() > 0)
	{
		EF_LOG(ExtendedPlayFab, Log,
			TEXT("EPFAnalyticsSubsystem — Loaded %d offline events from disk"), OfflineQueue.Num());
	}
}

// ── Manual Event Actions ──────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::LogEvent(const FString& EventName, const TMap<FString, FString>& Body)
{
	WriteTelemetryEvent(EventName, Body, TelemetrySourceManual, TelemetryScopePlayer);
}

void UEPFAnalyticsSubsystem::LogSimpleEvent(const FString& EventName)
{
	TMap<FString, FString> EmptyBody;
	LogEvent(EventName, EmptyBody);
}

void UEPFAnalyticsSubsystem::LogEvents(const TArray<FEPFAnalyticsEvent>& Events)
{
	for (const FEPFAnalyticsEvent& Event : Events)
	{
		LogEvent(Event.EventName, Event.Body);
	}
}

void UEPFAnalyticsSubsystem::LogCharacterEvent(const FString& CharacterId, const FString& EventName, const TMap<FString, FString>& Body)
{
	if (CharacterId.IsEmpty() || EventName.IsEmpty()) { OnEventLogged.Broadcast(FEPFResult::Failure(TEXT("CharacterId and EventName are required"))); return; }

	WriteTelemetryEvent(EventName, Body, TelemetrySourceManual, TelemetryScopeCharacter, CharacterId);
}

void UEPFAnalyticsSubsystem::LogTitleEvent(const FString& EventName, const TMap<FString, FString>& Body)
{
	if (EventName.IsEmpty()) { OnEventLogged.Broadcast(FEPFResult::Failure(TEXT("EventName cannot be empty"))); return; }

	TMap<FString, FString> EnrichedBody = Body;
	WriteTelemetryEvent(EventName, EnrichedBody, TelemetrySourceManual, TelemetryScopeTitle);
}

void UEPFAnalyticsSubsystem::ReportDeviceInfo()
{
	TMap<FString, FString> Body;
	Body.Add(TEXT("OS"), FPlatformMisc::GetOSVersion());
	Body.Add(TEXT("Device"), FString(FPlatformProperties::PlatformName()));
	WriteTelemetryEvent(TEXT("device_info"), Body, TelemetrySourceManual, TelemetryScopePlayer);
}

// ── Batch Write ───────────────────────────────────────────────────────────────

void UEPFAnalyticsSubsystem::WriteEvents(const TArray<FEPFTelemetryEventData>& Events, const FString& EventSource, FOnEventsWritten OnDone)
{
	if (Events.IsEmpty() || Events.Num() > MaxEventsPerWrite)
	{
		if (OnDone)
		{
			OnDone(FEFResult::InvalidArgument(TEXT("PlayFab"),
				FString::Printf(TEXT("WriteEvents takes 1 to %d events, got %d"), MaxEventsPerWrite, Events.Num())));
		}
		return;
	}

	TArray<TSharedPtr<FJsonValue>> EventValues;
	EventValues.Reserve(Events.Num());
	for (const FEPFTelemetryEventData& Event : Events)
	{
		if (Event.EventName.IsEmpty())
		{
			if (OnDone)
			{
				OnDone(FEFResult::InvalidArgument(TEXT("PlayFab"), TEXT("WriteEvents got an event with no name")));
			}
			return;
		}

		const FDateTime Timestamp = Event.TimestampUtc.GetTicks() > 0 ? Event.TimestampUtc : FDateTime::UtcNow();
		EventValues.Add(MakeShared<FJsonValueObject>(MakeTelemetryEventJson(
			Event.EventName, Event.Properties, EventSource, TelemetryScopePlayer, FString(), Timestamp.ToIso8601(), false, Event.PayloadFields, Event.OriginalId)));
	}

	TSharedRef<FJsonObject> RequestBody = MakeShared<FJsonObject>();
	RequestBody->SetArrayField(TEXT("Events"), EventValues);

	const int32 EventCount = Events.Num();
	SendPlayFabRequestDetailed(
		TEXT("/Event/WriteTelemetryEvents"),
		RequestBody,
		EEPFAuthMode::EntityToken,
		FOnPlayFabResponseDetailed::CreateLambda([this, EventCount, OnDone](const FEPFResult& Result, TSharedPtr<FJsonObject>)
		{
			if (Result.bSuccess)
			{
				EventsLoggedCount += EventCount;
				EF_LOG(ExtendedPlayFab, Verbose, TEXT("EPFAnalyticsSubsystem — %d telemetry events written"), EventCount);
			}
			else
			{
				EF_LOG(ExtendedPlayFab, Warning, TEXT("EPFAnalyticsSubsystem — Failed to write %d telemetry events: %s"), EventCount, *Result.ErrorMessage);
			}

			OnEventLogged.Broadcast(Result);
			if (OnDone)
			{
				OnDone(Result.ToEFResult());
			}
		})
	);
}

// ── Queries ───────────────────────────────────────────────────────────────────

int32 UEPFAnalyticsSubsystem::GetEventsLoggedCount() const
{
	return EventsLoggedCount;
}
