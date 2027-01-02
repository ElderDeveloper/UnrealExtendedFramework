// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EEOSVoiceSubsystem.h"
#include "Assets/EFAssetLoading.h"
#include "Shared/EEOSNativeOperation.h"
#include "Sessions/EEOSLobbySubsystem.h"
#include "EEOSVoiceCaptureState.h"
#include "EEOSVoiceReceiveRouter.h"
#include "AudioBusSubsystem.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/AudioBus.h"
#include "Sound/SoundBase.h"
#include "Shared/EEOSSettings.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemNames.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "IOnlineSubsystemEOS.h"
#include "VoiceChat.h"
// Unconditional: this header is what defines WITH_EOSVOICECHAT (the engine's own pattern, OnlineSubsystemEOS.cpp).
#include "EOSVoiceChat.h"
#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Misc/App.h"
#include "Misc/EngineVersionComparison.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "UnrealExtendedEOS.h"

#if WITH_EOS_SDK
#include "IEOSSDKManager.h"
#include "eos_lobby.h"
#include "eos_sdk.h"

/** EOS calls back on the game thread, from the platform tick. */
struct FEEOSVoiceLobbyRTCCallbacks
{
	static void EOS_CALL OnRoomConnectionChanged(const EOS_Lobby_RTCRoomConnectionChangedCallbackInfo* Data)
	{
		if (!Data || !Data->ClientData)
		{
			return;
		}

		FString LocalUserId;
		char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t BufferLength = sizeof(Buffer);
		if (Data->LocalUserId && EOS_ProductUserId_ToString(Data->LocalUserId, Buffer, &BufferLength) == EOS_EResult::EOS_Success)
		{
			LocalUserId = UTF8_TO_TCHAR(Buffer);
		}
		auto* Self = static_cast<UEEOSVoiceSubsystem*>(Data->ClientData);
		// A platform-scoped notification, not a one-shot request. Its context is captured inside the identity
		// LoggedIn broadcast, and the base class's own login-status lambda runs after that capture and advances the
		// generation once more, so a same-identity check rejected every callback and the transmit correction below
		// never ran. The local user is matched by PUID (bLocal), and logout removes the notification
		// (TearDownVoiceUser -> UnbindLobbyRTCNotification).
		if (!Self->IsEOSContextCurrent(Self->RTCNotificationContext, /*bRequireSameIdentity*/ false))
		{ Self->LogCallbackDisposition(TEXT("LobbyRTC"), 0, TEXT("StaleGeneration"), Self->RTCNotificationContext.Generation); return; }
		// Only past the context check: a retired platform must not reach the voice user it outlived.
		const bool bLocal = Self->CachedVoiceChatUser && Self->bVoiceUserLoggedIn && !LocalUserId.IsEmpty()
			&& LocalUserId.Equals(Self->CachedVoiceChatUser->GetLoggedInPlayerName(), ESearchCase::IgnoreCase);
		const auto* Lobby = Self->GetGameInstance() ? Self->GetGameInstance()->GetSubsystem<UEEOSLobbySubsystem>() : nullptr;
		const bool bLeaving = Lobby && Lobby->IsLobbyExitInProgress();
		const FString LobbyId = Data->LobbyId ? UTF8_TO_TCHAR(Data->LobbyId) : FString();
		const bool bMember = Lobby && Lobby->IsInLobby() && Lobby->GetCurrentLobbyId() == LobbyId;
		const int64 Generation = Lobby ? Lobby->GetLobbyGeneration() : 0;
		const bool bConnected = Data->bIsConnected == EOS_TRUE;
		const bool bRecovered = bConnected && bMember && Self->DisconnectedRTCLobby == LobbyId
			&& Self->DisconnectedRTCGeneration == Generation && Self->IsEOSContextCurrent(Self->DisconnectedRTCContext);
		const TCHAR* Classification = bConnected ? bRecovered ? TEXT("RecoveredSameMembership") : TEXT("Connected")
			: bLeaving ? TEXT("KnownLocalExit") : !bMember ? TEXT("NativeMembershipRemovalObserved") : TEXT("UnexplainedLossAwaitingReconnect");
		const FString RemovalReason = Lobby ? Lobby->GetObservedRemovalReason(LobbyId) : FString();
		const auto Readiness = Self->GetEOSReadiness();
		const int64 ParentRequest = Lobby ? Lobby->GetLobbyCorrelationId() : 0;
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSLobbyRTC Instance=%s Lobby=%s Generation=%lld ParentRequest=%lld ContextGeneration=%lld Route=%s Connected=%d LocalUserMatches=%d ConnectReady=%d PlatformReady=%d Classification=%s ObservedMembershipReason=%s SDKReason=%s"),
			*Self->GetOwningEOSInstanceName().ToString(), *FEEOSNativeOperationLease::SafeField(LobbyId), Generation, ParentRequest,
			Readiness.Generation, Self->bOwnsVoiceUser ? TEXT("Standalone") : TEXT("OwningOSS"), bConnected, bLocal,
			Readiness.bConnectLoggedIn, Readiness.bPlatformAvailable, Classification, RemovalReason.IsEmpty() ? TEXT("Unknown") : *FEEOSNativeOperationLease::SafeField(RemovalReason), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->DisconnectReason)));
		if (!bConnected && bLocal && bMember && !bLeaving)
		{ Self->DisconnectedRTCLobby = LobbyId; Self->DisconnectedRTCGeneration = Generation; Self->DisconnectedRTCContext = Self->CaptureEOSContext(); }
		if (bConnected && bLocal) { Self->DisconnectedRTCLobby.Empty(); Self->HandleLobbyRTCRoomConnected(LocalUserId); }

	}
};
#endif

namespace
{
	/** Must match LOBBY_SESSION_NAME in Sessions/EEOSLobbySubsystem.cpp. */
	const FName GVoiceLobbySessionName(TEXT("EOS_Lobby"));

	/**
	 * Whether an aggregate is worth pushing over the one last pushed. The engine logs every SetPlayerVolume at Log level
	 * and re-issues the player's receive state and volume in each channel, while a proximity source recomputes several
	 * times a second. Steps under MinimumStep are skipped; the endpoints always land exactly, so a fade still ends in
	 * silence or at full volume.
	 */
	bool IsPlayerVolumePushNeeded(const float* Applied, const float Target, const bool bEndpoint)
	{
		static constexpr float MinimumStep = 0.02f;
		if (!Applied)
		{
			return true;
		}
		if (*Applied == Target)
		{
			return false;
		}
		return bEndpoint || Target == 0.0f || Target == 1.0f || FMath::Abs(Target - *Applied) >= MinimumStep;
	}

	/**
	 * The editor's "use less CPU when in background" setting, which is what stretches ticks in an unfocused editor.
	 * Only an editor session applies it: "UnrealEditor -game" is built WITH_EDITOR but runs with GIsEditor false.
	 */
	void ReadEditorThrottle(bool& bOutKnown, bool& bOutThrottle)
	{
		bOutKnown = bOutThrottle = false;
#if WITH_EDITOR
		if (!GIsEditor)
		{
			return;
		}
		if (const UClass* Class = FindObject<UClass>(nullptr, TEXT("/Script/UnrealEd.EditorPerformanceSettings")))
		{
			if (const FBoolProperty* Property = FindFProperty<FBoolProperty>(Class, TEXT("bThrottleCPUWhenNotForeground")))
			{
				bOutKnown = true;
				bOutThrottle = Property->GetPropertyValue_InContainer(Class->GetDefaultObject());
			}
		}
#endif
	}
}

// ── Lifecycle ────────────────────────────────────────────────────────────────

void UEEOSVoiceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ReceiveRouter = MakeShared<FEEOSVoiceReceiveRouter, ESPMode::ThreadSafe>();

	const UEEOSSettings* Settings = GetEOSSettings();
	if (Settings && !Settings->bEnableVoiceChat)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice chat is disabled in settings — subsystem inactive"));
		return;
	}
	CadenceTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEEOSVoiceSubsystem::TickCadence), 0.0f);
	FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UEEOSVoiceSubsystem::HandlePreLoadMap);
	FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UEEOSVoiceSubsystem::HandlePostLoadMapWithWorld);

#if WITH_EOSVOICECHAT
	// The only place EOS reports a broken capture. Process-wide (every PIE client's voice user fires it), so
	// HandleMicrophoneStatus keeps only this subsystem's own player.
	MicrophoneStatusHandle = FEOSVoiceChatDelegates::OnAudioInputDeviceStatusChanged.AddWeakLambda(this,
		[this](FString PlayerName, EOS_ERTCAudioInputStatus Status)
		{
			EEOSMicrophoneState State;
			switch (Status)
			{
			case EOS_ERTCAudioInputStatus::EOS_RTCAIS_Idle:                  State = EEOSMicrophoneState::Idle; break;
			case EOS_ERTCAudioInputStatus::EOS_RTCAIS_Recording:             State = EEOSMicrophoneState::Recording; break;
			case EOS_ERTCAudioInputStatus::EOS_RTCAIS_RecordingSilent:       State = EEOSMicrophoneState::Silent; break;
			case EOS_ERTCAudioInputStatus::EOS_RTCAIS_RecordingDisconnected: State = EEOSMicrophoneState::Disconnected; break;
			case EOS_ERTCAudioInputStatus::EOS_RTCAIS_Failed:                State = EEOSMicrophoneState::Failed; break;
			default: return;
			}
			HandleMicrophoneStatus(PlayerName, State);
		});
#endif

	// Watch identity login status: the voice user can only be resolved once the local player
	// has a logged-in EOS identity (the OSS logs the voice user in with the Product User Id),
	// and it must be dropped when the identity logs out (the OSS releases it right after the
	// status-changed broadcast — see UserManagerEOS::Logout → RemoveLocalUser).
	if (IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem())
	{
		IOnlineIdentityPtr Identity = EOSSub->GetIdentityInterface();
		if (Identity.IsValid())
		{
			WatchedVoiceIdentity = Identity;
		IdentityStatusChangedHandle = Identity->AddOnLoginStatusChangedDelegate_Handle(0,
				FOnLoginStatusChangedDelegate::CreateUObject(this, &UEEOSVoiceSubsystem::HandleIdentityLoginStatusChanged));
		}
	}

	// The identity may already be logged in (subsystem init order is undefined) — try now.
	ResolveVoiceUser();

	// Periodic stale-contribution sweep: a component destroyed without EndPlay (abnormal
	// teardown) never unregisters its volume contributions, and if no live component remains
	// to drive aggregation, the dead values would pin player volumes forever. A slow sweep
	// is enough — the per-aggregation purge handles the common case promptly.
	StaleContributionSweepHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UEEOSVoiceSubsystem::HandleStaleContributionSweep), 5.0f);
}

void UEEOSVoiceSubsystem::Deinitialize()
{
	BeginEOSShutdown();
	if (CadenceTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(CadenceTicker);
	CadenceTicker.Reset(); DisconnectedRTCLobby.Empty();
	FCoreUObjectDelegates::PreLoadMap.RemoveAll(this);
	FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
	bInMapLoad = bMapLoadSinceCadenceTick = false;
#if WITH_EOSVOICECHAT
	FEOSVoiceChatDelegates::OnAudioInputDeviceStatusChanged.Remove(MicrophoneStatusHandle);
#endif
	MicrophoneStatusHandle.Reset();
	// Quietly: the teardown below would otherwise broadcast the reset into a subsystem being destroyed.
	ResetMicrophoneRecovery();
	bMicrophoneCaptureFailed = false;
	MicrophoneState = EEOSMicrophoneState::Unknown;
	if (StaleContributionSweepHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(StaleContributionSweepHandle);
		StaleContributionSweepHandle.Reset();
	}

	// Existence checks below use IOnlineSubsystem::DoesInstanceExist, never Get(): during
	// shutdown Get() would lazily CREATE the OSS (so it can never report destruction), and
	// spinning up an online subsystem mid-teardown is itself harmful.

	// Unhook the identity watcher first (the identity interface may already be gone at shutdown).
	if (WatchedVoiceIdentity.IsValid()) WatchedVoiceIdentity->ClearOnLoginStatusChangedDelegate_Handle(0, IdentityStatusChangedHandle);
	IdentityStatusChangedHandle.Reset(); WatchedVoiceIdentity.Reset();

	// If the OSS instance is already destroyed, an OSS-managed voice user wrapper died with it —
	// touching it (even to unbind its delegates) would be use-after-free. Just forget the
	// pointer; TearDownVoiceUser below then has nothing to unbind.
	if (CachedVoiceChatUser && !bOwnsVoiceUser && !IOnlineSubsystem::DoesInstanceExist(GetOwningEOSInstanceName()))
	{
		CachedVoiceChatUser = nullptr;
	}

	// Deliberately no LeaveAllVoiceRooms here: lobby-managed RTC rooms reject LeaveChannel
	// (engine: NotPermitted, "lobby rooms can only be removed with RemoveLobbyRoom") and the
	// standalone path's Logout leaves all channels internally.
	TearDownVoiceUser();
	{ FScopeLock Lock(&CaptureStatesMutex); CaptureStates.Empty(); }
	// TearDownVoiceUser already unbound the render callbacks. A bus stops on every device when it is destroyed (UAudioBus::BeginDestroy).
	StopUnplacedVoices();
	VoiceBuses.Empty();
	VoiceBusClaims.Empty();
	LocalListenerPoints.Empty();
	LoadedVoiceSound = nullptr;

	JoinedRooms.Empty();
	RoomRefCounts.Empty();
	RoomTransmitRefCounts.Empty();
	VolumeContributions.Empty();
	PlayerVolumeScales.Empty();
	AppliedPlayerVolumes.Empty();
	PendingPlayerVolumes.Empty();

	Super::Deinitialize();
}

IVoiceChatUser* UEEOSVoiceSubsystem::GetCachedVoiceChatUser() const
{
	return CachedVoiceChatUser;
}

bool UEEOSVoiceSubsystem::IsUsingStandaloneVoiceUser() const
{
	return bOwnsVoiceUser && CachedVoiceChatUser != nullptr;
}

bool UEEOSVoiceSubsystem::HasLobbyVoiceUser() const
{
	return CachedVoiceChatUser != nullptr && !bOwnsVoiceUser && bVoiceUserLoggedIn;
}

void UEEOSVoiceSubsystem::SetLocalSpeechGate(const bool bInSilenceWhenInactive, const float RmsThreshold, const float ReleaseSeconds)
{
	bSilenceWhenInactive = bInSilenceWhenInactive;
	SpeechRmsThreshold = FMath::Clamp(RmsThreshold, 0.0f, 1.0f);
	SpeechReleaseSeconds = FMath::Clamp(ReleaseSeconds, 0.05f, 2.0f);
}

void UEEOSVoiceSubsystem::SetMicrophoneTestMode(const bool bEnabled)
{
	if (bMicrophoneTest == bEnabled)
	{
		return;
	}
	bMicrophoneTest = bEnabled;
	// Clear test activity only on a mode transition, never on each policy refresh.
	bLocalSpeechActive = false;
	SpeechHoldUntilSeconds = 0.0;
}

bool UEEOSVoiceSubsystem::IsLocalSpeechActive() const
{
	return bLocalSpeechActive;
}

float UEEOSVoiceSubsystem::GetLocalCaptureLevel() const
{
	return LocalCaptureLevel;
}

void UEEOSVoiceSubsystem::HandleCapturedAudio(const FString& ChannelName, TArrayView<int16> PcmSamples, int SampleRate, int Channels)
{
	double Sum = 0.0;
	for (const int16 Sample : PcmSamples)
	{
		const double Normalized = static_cast<double>(Sample) / 32768.0;
		Sum += Normalized * Normalized;
	}

	const float Rms = PcmSamples.Num() > 0 ? static_cast<float>(FMath::Sqrt(Sum / static_cast<double>(PcmSamples.Num()))) : 0.0f;
	LocalCaptureLevel = Rms;

	// Snapshot only shared capture state. No component UObject access on this audio thread.
	TArray<TSharedPtr<FEEOSVoiceCaptureState, ESPMode::ThreadSafe>> States;
	{
		FScopeLock Lock(&CaptureStatesMutex);
		CaptureStates.GenerateValueArray(States);
	}
	if (!States.IsEmpty())
	{
		bool bPass = false;
		bool bTestCapture = false;
		bool bAnySpeech = false;
		const double CaptureTime = FPlatformTime::Seconds();
		for (const auto& State : States)
		{
			{
				FScopeLock Lock(&State->Mutex);
				bTestCapture |= State->bTest;
			}
			bPass |= State->Process(ChannelName, Rms, CaptureTime);
			bAnySpeech |= State->IsTalking();
			// Before the gate below zeroes anything: a replay take keeps what the key captured.
			State->Record(ChannelName, PcmSamples, SampleRate, Channels);
		}
		bLocalSpeechActive = bAnySpeech && !bTestCapture;
		if (!bPass || bTestCapture)
			for (int16& Sample : PcmSamples) Sample = 0;
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (Rms >= SpeechRmsThreshold)
	{
		SpeechHoldUntilSeconds = Now + static_cast<double>(SpeechReleaseSeconds);
		bLocalSpeechActive = true;
	}
	else if (Now >= SpeechHoldUntilSeconds)
	{
		bLocalSpeechActive = false;
	}

	if (bMicrophoneTest || (bSilenceWhenInactive && !bLocalSpeechActive))
	{
		for (int16& Sample : PcmSamples)
		{
			Sample = 0;
		}
	}
}

void UEEOSVoiceSubsystem::HandleAudioAboutToSend(const FString& /*ChannelName*/, TArrayView<const int16> /*PcmSamples*/, int /*SampleRate*/, int /*Channels*/, const bool bIsSpeaking)
{
	{
		FScopeLock Lock(&CaptureStatesMutex);
		if (!CaptureStates.IsEmpty()) return;
	}
	if (!bIsSpeaking)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	SpeechHoldUntilSeconds = Now + static_cast<double>(SpeechReleaseSeconds);
	bLocalSpeechActive = true;
}

// ── Voice user resolution ────────────────────────────────────────────────────

void UEEOSVoiceSubsystem::ResolveVoiceUser()
{
	if (CachedVoiceChatUser)
	{
		return;
	}

	const UEEOSSettings* Settings = GetEOSSettings();
	if (Settings && !Settings->bEnableVoiceChat)
	{
		return;
	}

	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	if (!EOSSub)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: EOS OSS not available yet — voice user resolution deferred"));
		return;
	}

	IOnlineIdentityPtr Identity = EOSSub->GetIdentityInterface();
	if (!Identity.IsValid())
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("ResolveVoiceUser"), TEXT("IdentityUnavailable"));
		return;
	}

	// The OSS may not have existed at Initialize (subsystem init order is undefined) — make
	// sure the identity watcher is bound the first time it is reachable.
	if (WatchedVoiceIdentity != Identity)
	{
		if (WatchedVoiceIdentity.IsValid()) WatchedVoiceIdentity->ClearOnLoginStatusChangedDelegate_Handle(0, IdentityStatusChangedHandle);
		IdentityStatusChangedHandle.Reset();
	}
	if (!IdentityStatusChangedHandle.IsValid())
	{
		WatchedVoiceIdentity = Identity;
		IdentityStatusChangedHandle = Identity->AddOnLoginStatusChangedDelegate_Handle(0,
			FOnLoginStatusChangedDelegate::CreateUObject(this, &UEEOSVoiceSubsystem::HandleIdentityLoginStatusChanged));
	}

	FUniqueNetIdPtr UserId = Identity->GetUniquePlayerId(0);
	if (!UserId.IsValid() || Identity->GetLoginStatus(0) != ELoginStatus::LoggedIn)
	{
		if (GetEOSReadiness().bOwnConnectLogin) { UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: No voice user — %s"), *DescribeMissingEngineLogin()); }
		else { UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Local identity not logged in yet — voice user resolves on login")); }
		return;
	}

	// ── Primary route: the OSS-managed EOS voice user ────────────────────────
	// FOnlineSubsystemEOS::GetVoiceChatUserInterface lazily creates the shared IVoiceChat
	// instance (Initialize + Connect) and creates/logs in the local voice user with the
	// Product User Id string itself. The returned wrapper is engine-owned: Login/Logout on it
	// are checkNoEntry'd, and the OSS releases it on identity logout and at shutdown. This is
	// also the exact user instance the engine attaches lobby RTC rooms to on lobby join.
	IOnlineSubsystemEOS* EOSInterface = static_cast<IOnlineSubsystemEOS*>(EOSSub);
	if (IVoiceChatUser* OSSVoiceUser = EOSInterface->GetVoiceChatUserInterface(*UserId))
	{
		CachedVoiceChatUser = OSSVoiceUser;
		bOwnsVoiceUser = false;
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice user resolved via IOnlineSubsystemEOS (OSS-managed, PUID login handled by the engine)"));

		BindVoiceUserDelegates();

		if (CachedVoiceChatUser->IsLoggedIn())
		{
			HandleVoiceChatLoggedIn(CachedVoiceChatUser->GetLoggedInPlayerName());
		}

		// Seed channels the engine already joined (e.g. we resolved after a lobby join).
		for (const FString& Channel : CachedVoiceChatUser->GetChannels())
		{
			if (!JoinedRooms.Contains(Channel))
			{
				HandleChannelJoined(Channel);
			}
		}
		return;
	}

	// ── Fallback: standalone IVoiceChat ──────────────────────────────────────
	// Only reachable when the OSS voice route is unavailable (WITH_EOSVOICECHAT disabled or
	// the engine's voice bring-up failed). NOTE: a standalone IVoiceChat runs its own EOS
	// platform instance, so lobby RTC rooms joined by the game's OSS will NOT appear on it.
	FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("ResolveVoiceUser"), TEXT("NativeLobbyVoiceRouteUnavailable"));

	const FString ProductUserId = UEEOSBlueprintLibrary::ExtractProductUserId(UserId->ToString());
	if (ProductUserId.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Local identity has no Product User Id — cannot login the standalone voice user"));
		return;
	}

	ResolveStandaloneVoiceUser(ProductUserId);
}

void UEEOSVoiceSubsystem::ResolveStandaloneVoiceUser(const FString& ProductUserId)
{
	IVoiceChat* VoiceChat = IVoiceChat::Get();
	if (!VoiceChat)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("ResolveVoiceUser"), TEXT("VoiceInterfaceUnavailable"));
		return;
	}

	if (!VoiceChat->IsInitialized() && !VoiceChat->Initialize())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: IVoiceChat::Initialize failed — voice will not function"));
		return;
	}

	if (VoiceChat->IsConnected())
	{
		CreateAndLoginStandaloneUser(ProductUserId);
		return;
	}

	VoiceChat->Connect(FOnVoiceChatConnectCompleteDelegate::CreateLambda(
		[WeakThis = TWeakObjectPtr<UEEOSVoiceSubsystem>(this), ProductUserId, Context = CaptureEOSContext()](const FVoiceChatResult& Result)
		{
			UEEOSVoiceSubsystem* Self = WeakThis.Get();
			if (!Self || !Self->IsEOSContextCurrent(Context))
			{
				return; // no user was created yet — nothing to release
			}

			if (!Result.IsSuccess())
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: IVoiceChat::Connect failed — %s"), *FEEOSNativeOperationLease::SafeField(Result.ErrorDesc));
				return;
			}

			Self->CreateAndLoginStandaloneUser(ProductUserId);
		}));
}

void UEEOSVoiceSubsystem::CreateAndLoginStandaloneUser(const FString& ProductUserId)
{
	if (CachedVoiceChatUser)
	{
		return; // resolved through another path while connecting
	}

	IVoiceChat* VoiceChat = IVoiceChat::Get();
	if (!VoiceChat)
	{
		return;
	}

	CachedVoiceChatUser = VoiceChat->CreateUser();
	if (!CachedVoiceChatUser)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Failed to create standalone voice chat user"));
		return;
	}
	bOwnsVoiceUser = true;

	// Bind before login so the LoggedIn event (which applies the configured defaults) cannot be missed.
	BindVoiceUserDelegates();

	const FPlatformUserId PlatformUserId = FPlatformMisc::GetPlatformUserForUserIndex(0);
	bVoiceLoginPending = true;
	// Deliberately NOT CreateWeakLambda: if the subsystem dies while the login is in flight,
	// this callback must still run to release the orphaned voice user — a weak lambda would
	// silently never fire. Raw `this` is never touched; access goes through the weak ptr.
	CachedVoiceChatUser->Login(PlatformUserId, ProductUserId, TEXT(""),
		FOnVoiceChatLoginCompleteDelegate::CreateLambda(
			[WeakThis = TWeakObjectPtr<UEEOSVoiceSubsystem>(this), LoginUser = CachedVoiceChatUser, Context = CaptureEOSContext()](const FString& LoggedInUserId, const FVoiceChatResult& Result)
			{
				UEEOSVoiceSubsystem* Self = WeakThis.Get();
				if (Self && Self->CachedVoiceChatUser == LoginUser && !Self->IsEOSContextCurrent(Context))
				{ Self->bVoiceLoginPending = false; Self->TearDownVoiceUser(); return; }
				if (!Self || Self->CachedVoiceChatUser != LoginUser)
				{
					// Subsystem was destroyed or deinitialized while the login was pending —
					// the login op is done now, so it is safe to release the user it was
					// operating on.
					if (IVoiceChat* CurrentVoiceChat = IVoiceChat::Get())
					{
						CurrentVoiceChat->ReleaseUser(LoginUser);
					}
					return;
				}

				Self->bVoiceLoginPending = false;
				if (Result.IsSuccess())
				{
					UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Standalone voice user logged in as '%s'"), *FEEOSNativeOperationLease::SafeField(LoggedInUserId));
					// Defaults apply from the OnVoiceChatLoggedIn event handler.
				}
				else
				{
					UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Standalone voice login failed — %s"), *FEEOSNativeOperationLease::SafeField(Result.ErrorDesc));
				}
			}));
}

void UEEOSVoiceSubsystem::BindVoiceUserDelegates()
{
	if (!CachedVoiceChatUser)
	{
		return;
	}

	LoggedInHandle      = CachedVoiceChatUser->OnVoiceChatLoggedIn().AddUObject(this, &UEEOSVoiceSubsystem::HandleVoiceChatLoggedIn);
	LoggedOutHandle     = CachedVoiceChatUser->OnVoiceChatLoggedOut().AddUObject(this, &UEEOSVoiceSubsystem::HandleVoiceChatLoggedOut);
	ChannelJoinedHandle = CachedVoiceChatUser->OnVoiceChatChannelJoined().AddUObject(this, &UEEOSVoiceSubsystem::HandleChannelJoined);
	ChannelExitedHandle = CachedVoiceChatUser->OnVoiceChatChannelExited().AddUObject(this, &UEEOSVoiceSubsystem::HandleChannelExited);
	PlayerAddedHandle   = CachedVoiceChatUser->OnVoiceChatPlayerAdded().AddUObject(this, &UEEOSVoiceSubsystem::HandlePlayerAdded);
	PlayerRemovedHandle = CachedVoiceChatUser->OnVoiceChatPlayerRemoved().AddUObject(this, &UEEOSVoiceSubsystem::HandlePlayerRemoved);
	PlayerTalkingHandle = CachedVoiceChatUser->OnVoiceChatPlayerTalkingUpdated().AddUObject(this, &UEEOSVoiceSubsystem::HandlePlayerTalkingUpdated);
	AudioDevicesChangedHandle = CachedVoiceChatUser->OnVoiceChatAvailableAudioDevicesChanged().AddUObject(this, &UEEOSVoiceSubsystem::HandleAvailableAudioDevicesChanged);
	BindLobbyRTCNotification();
}

void UEEOSVoiceSubsystem::UnbindVoiceUserDelegates()
{
	if (!CachedVoiceChatUser)
	{
		return;
	}

	CachedVoiceChatUser->OnVoiceChatLoggedIn().Remove(LoggedInHandle);
	CachedVoiceChatUser->OnVoiceChatLoggedOut().Remove(LoggedOutHandle);
	CachedVoiceChatUser->OnVoiceChatChannelJoined().Remove(ChannelJoinedHandle);
	CachedVoiceChatUser->OnVoiceChatChannelExited().Remove(ChannelExitedHandle);
	CachedVoiceChatUser->OnVoiceChatPlayerAdded().Remove(PlayerAddedHandle);
	CachedVoiceChatUser->OnVoiceChatPlayerRemoved().Remove(PlayerRemovedHandle);
	CachedVoiceChatUser->OnVoiceChatPlayerTalkingUpdated().Remove(PlayerTalkingHandle);
	CachedVoiceChatUser->OnVoiceChatAvailableAudioDevicesChanged().Remove(AudioDevicesChangedHandle);

	if (CaptureReadHandle.IsValid())
	{
		CachedVoiceChatUser->UnregisterOnVoiceChatAfterCaptureAudioReadDelegate(CaptureReadHandle);
		CaptureReadHandle.Reset();
	}
	if (CaptureSentHandle.IsValid())
	{
		CachedVoiceChatUser->UnregisterOnVoiceChatBeforeCaptureAudioSentDelegate(CaptureSentHandle);
		CaptureSentHandle.Reset();
	}

	LoggedInHandle.Reset();
	LoggedOutHandle.Reset();
	ChannelJoinedHandle.Reset();
	ChannelExitedHandle.Reset();
	PlayerAddedHandle.Reset();
	PlayerRemovedHandle.Reset();
	PlayerTalkingHandle.Reset();
	AudioDevicesChangedHandle.Reset();
}

void UEEOSVoiceSubsystem::TearDownVoiceUser()
{
	// First and unconditionally: the notification holds this object as its client data, and the
	// early return below (voice user already forgotten) must not leave it registered.
	UnbindLobbyRTCNotification();

	TGuardValue<bool> TeardownGuard(bTearingDownVoiceUser, true);
	// Inside the guard: a listener reacting to the broadcast must not start room work mid-teardown.
	ForgetMicrophoneState();
	LastSubmittedInputDevice.Reset();
	bLocalMuteApplied = false;
	AppliedInputVolume.Reset(); AppliedOutputVolume.Reset();
	bInputDevicesCached = bOutputDevicesCached = false; CachedInputDevices.Empty(); CachedOutputDevices.Empty();
	RequestedInputDevice.Reset(); RequestedOutputDevice.Reset();
	++VoiceRouteGeneration;
	++VoiceUserGeneration;
	const TSet<FString> JoinsToFail = MoveTemp(PendingJoins);
	const TSet<FString> LeavesToFail = MoveTemp(PendingLeaves);
	PendingJoins.Reset();
	PendingLeaves.Reset();
	ManagedRooms.Reset();
	TalkingRoomsByPlayer.Reset();
	for (const FString& Room : JoinsToFail) OnVoiceRoomJoinFailed.Broadcast(Room, TEXT("Voice user disconnected."));
	for (const FString& Room : LeavesToFail) OnVoiceRoomLeaveFailed.Broadcast(Room, TEXT("Voice user disconnected."));
	// While the voice user is still here to take the render callbacks back.
	UnbindVoiceRouting();
	if (!CachedVoiceChatUser)
	{
		bVoiceUserLoggedIn = false;
		bVoiceLoginPending = false;
		bDefaultsApplied = false;
		bOwnsVoiceUser = false;
		return;
	}

	UnbindVoiceUserDelegates();

	IVoiceChatUser* UserToRelease = CachedVoiceChatUser;
	CachedVoiceChatUser = nullptr;
	AppliedPlayerVolumes.Empty();
	PendingPlayerVolumes.Empty();
	bDefaultsApplied = false;

	if (!bOwnsVoiceUser)
	{
		// OSS-managed wrapper: the engine owns its lifetime. Logout/Release on the wrapper are
		// forbidden (checkNoEntry in FOnlineSubsystemEOSVoiceChatUserWrapper) — just forget it.
		bVoiceUserLoggedIn = false;
		bVoiceLoginPending = false;
		return;
	}

	bOwnsVoiceUser = false;

	// Logout and release the standalone voice user — always, if one was created, not only when
	// logged in. The subsystem gives up ownership here so no completion callback can hand the
	// user back to it afterwards.
	if (bVoiceUserLoggedIn)
	{
		bVoiceUserLoggedIn = false;

		// Release only after logout completes
		UserToRelease->Logout(
			FOnVoiceChatLogoutCompleteDelegate::CreateLambda(
				[UserToRelease](const FString& UserId, const FVoiceChatResult& Result)
				{
					UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice chat user logged out — %s"),
						Result.IsSuccess() ? TEXT("success") : TEXT("failed"));

					// Now safe to release — logout flow is complete
					if (IVoiceChat* VoiceChat = IVoiceChat::Get())
					{
						VoiceChat->ReleaseUser(UserToRelease);
					}
				}));
	}
	else if (bVoiceLoginPending)
	{
		// A login is still in flight — releasing now would pull the user out from under the
		// pending operation. The login completion delegate sees that the subsystem no longer
		// owns the user and releases it instead.
		bVoiceLoginPending = false;
	}
	else
	{
		// No login attempted (or it already failed) — safe to release immediately
		if (IVoiceChat* VoiceChat = IVoiceChat::Get())
		{
			VoiceChat->ReleaseUser(UserToRelease);
		}
	}
}

// ── Engine event handlers ────────────────────────────────────────────────────

void UEEOSVoiceSubsystem::HandleIdentityLoginStatusChanged(int32 LocalUserNum, ELoginStatus::Type OldStatus, ELoginStatus::Type NewStatus, const FUniqueNetId& NewId)
{
	if (LocalUserNum != 0)
	{
		return;
	}

	if (NewStatus == ELoginStatus::LoggedIn)
	{
		ResolveVoiceUser();
	}
	else if (NewStatus == ELoginStatus::NotLoggedIn && CachedVoiceChatUser)
	{
		// The OSS releases its voice user right after this broadcast (UserManagerEOS::Logout
		// fires the status change BEFORE RemoveLocalUser releases the wrapper), so drop our
		// reference now while it is still valid.
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Identity logged out — dropping voice user"));

		// Surface room exits to listeners; the engine tears the channels down with the user.
		// Iterate a MOVED copy: a listener reacting synchronously (e.g. re-joining a room)
		// mutates JoinedRooms, which would invalidate a live TSet iterator (UB). Anything a
		// listener adds during the broadcast lands in the fresh set and is preserved.
		TSet<FString> RoomsToClose = MoveTemp(JoinedRooms);
		JoinedRooms.Reset();
		for (const FString& Room : RoomsToClose)
		{
			OnVoiceRoomLeft.Broadcast(Room);
		}

		TearDownVoiceUser();
	}
}

void UEEOSVoiceSubsystem::HandleVoiceChatLoggedIn(const FString& PlayerName)
{
	if (bVoiceUserLoggedIn)
	{
		return;
	}
	bVoiceUserLoggedIn = true;
	bLocalMuteApplied = false;
	AppliedInputVolume.Reset(); AppliedOutputVolume.Reset();
	bInputDevicesCached = bOutputDevicesCached = false; CachedInputDevices.Empty(); CachedOutputDevices.Empty();
	RequestedInputDevice.Reset(); RequestedOutputDevice.Reset();
	++VoiceRouteGeneration;

	LastSubmittedInputDevice.Reset();
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice chat user logged in as '%s'"), *FEEOSNativeOperationLease::SafeField(PlayerName));
	ApplyVoiceDefaults();

	if (CachedVoiceChatUser && !CaptureReadHandle.IsValid())
	{
		CaptureReadHandle = CachedVoiceChatUser->RegisterOnVoiceChatAfterCaptureAudioReadDelegate(
			FOnVoiceChatAfterCaptureAudioReadDelegate2::FDelegate::CreateUObject(this, &UEEOSVoiceSubsystem::HandleCapturedAudio));
		CaptureSentHandle = CachedVoiceChatUser->RegisterOnVoiceChatBeforeCaptureAudioSentDelegate(
			FOnVoiceChatBeforeCaptureAudioSentDelegate2::FDelegate::CreateUObject(this, &UEEOSVoiceSubsystem::HandleAudioAboutToSend));
	}

	// Volumes reported before the login completed were held back (the engine cannot take them yet); push them now,
	// from scratch, since nothing was applied to this login. Routing decides first what they mean.
	AppliedPlayerVolumes.Empty();
	PendingPlayerVolumes.Empty();
	RefreshVoiceRouting();
	ApplyAllPlayerVolumes();
}

void UEEOSVoiceSubsystem::ApplyAllPlayerVolumes()
{
	TSet<FString> PlayersWithVolume;
	for (const TPair<FObjectKey, TMap<FString, float>>& SourcePair : VolumeContributions)
	{
		for (const TPair<FString, float>& Contribution : SourcePair.Value)
		{
			PlayersWithVolume.Add(Contribution.Key);
		}
	}
	for (const TPair<FString, float>& PlayerScale : PlayerVolumeScales)
	{
		PlayersWithVolume.Add(PlayerScale.Key);
	}
	// Anyone still holding a pushed volume, so a change of meaning (routing) can restore them.
	for (const TPair<FString, float>& Applied : AppliedPlayerVolumes)
	{
		PlayersWithVolume.Add(Applied.Key);
	}
	for (const FString& UserId : PlayersWithVolume)
	{
		ApplyAggregatedVolumeForPlayerInternal(UserId);
	}
}

void UEEOSVoiceSubsystem::HandleVoiceChatLoggedOut(const FString& PlayerName)
{
	bVoiceUserLoggedIn = false;
	bDefaultsApplied = false;
	bLocalMuteApplied = false;
	AppliedInputVolume.Reset(); AppliedOutputVolume.Reset();
	bInputDevicesCached = bOutputDevicesCached = false; CachedInputDevices.Empty(); CachedOutputDevices.Empty();
	RequestedInputDevice.Reset(); RequestedOutputDevice.Reset();
	++VoiceRouteGeneration;
	LastSubmittedInputDevice.Reset();
	ForgetMicrophoneState();
	RefreshVoiceRouting();
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice chat user '%s' logged out"), *FEEOSNativeOperationLease::SafeField(PlayerName));
}

void UEEOSVoiceSubsystem::HandleChannelJoined(const FString& ChannelName)
{
	JoinedRooms.Add(ChannelName);
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Joined voice room '%s'"), *FEEOSNativeOperationLease::SafeField(ChannelName));

	// A registered transmit room may just have become live.
	RecomputeTransmitChannels();

	if (bVoiceRoutingActive)
	{
		for (const FString& Member : GetRemoteRoomMembers())
		{
			EnsureVoiceStream(Member);
		}
	}

	OnVoiceRoomJoined.Broadcast(ChannelName);
	RefreshUnplacedVoices();
}

void UEEOSVoiceSubsystem::HandleChannelExited(const FString& ChannelName, const FVoiceChatResult& Reason)
{
	JoinedRooms.Remove(ChannelName);
	ManagedRooms.Remove(ChannelName);
	PendingLeaves.Remove(ChannelName);
	for (auto& Player : TalkingRoomsByPlayer)
	{
		if (Player.Value.Remove(ChannelName) && Player.Value.IsEmpty()) OnPlayerTalking.Broadcast(Player.Key, false);
	}
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Left voice room '%s'%s%s"), *FEEOSNativeOperationLease::SafeField(ChannelName),
		Reason.IsSuccess() ? TEXT("") : TEXT(" — "), Reason.IsSuccess() ? TEXT("") : *FEEOSNativeOperationLease::SafeField(Reason.ErrorDesc));

	RecomputeTransmitChannels();

	// The engine drops a room's input-state notification with the room, so a Failed report from the last room
	// must not outlive it into the next one.
	if (CachedVoiceChatUser && CachedVoiceChatUser->GetChannels().IsEmpty())
	{
		ForgetMicrophoneState();
	}

	OnVoiceRoomLeft.Broadcast(ChannelName);
	RefreshUnplacedVoices();
}

void UEEOSVoiceSubsystem::HandlePlayerAdded(const FString& ChannelName, const FString& PlayerName)
{
	if (bVoiceRoutingActive && PlayerName != GetLocalVoicePlayerName())
	{
		EnsureVoiceStream(PlayerName);
	}
	OnPlayerJoinedRoom.Broadcast(ChannelName, PlayerName);
	RefreshUnplacedVoices();
}

void UEEOSVoiceSubsystem::HandlePlayerRemoved(const FString& ChannelName, const FString& PlayerName)
{
	if (TSet<FString>* Rooms = TalkingRoomsByPlayer.Find(PlayerName))
	{
		if (Rooms->Remove(ChannelName) && Rooms->IsEmpty()) OnPlayerTalking.Broadcast(PlayerName, false);
	}
	OnPlayerLeftRoom.Broadcast(ChannelName, PlayerName);
	RefreshUnplacedVoices();
}

void UEEOSVoiceSubsystem::HandlePlayerTalkingUpdated(const FString& ChannelName, const FString& PlayerName, bool bIsTalking)
{
	TSet<FString>& Rooms = TalkingRoomsByPlayer.FindOrAdd(PlayerName);
	const bool bWasTalking = !Rooms.IsEmpty();
	if (bIsTalking) Rooms.Add(ChannelName); else Rooms.Remove(ChannelName);
	const bool bNowTalking = !Rooms.IsEmpty();
	if (bNowTalking != bWasTalking || !bIsTalking) OnPlayerTalking.Broadcast(PlayerName, bNowTalking);
}

void UEEOSVoiceSubsystem::HandleAvailableAudioDevicesChanged()
{
	// EOS delivers this through its platform tick, which is the game thread today. Dynamic
	// delegates must not broadcast from anywhere else, so hop over if that ever changes.
	if (!IsInGameThread())
	{
		AsyncTask(ENamedThreads::GameThread, [WeakThis = TWeakObjectPtr<UEEOSVoiceSubsystem>(this)]()
		{
			if (UEEOSVoiceSubsystem* Self = WeakThis.Get())
			{
				Self->HandleAvailableAudioDevicesChanged();
			}
		});
		return;
	}

	bInputDevicesCached = bOutputDevicesCached = false;
	RequestedInputDevice.Reset(); RequestedOutputDevice.Reset();
	++VoiceRouteGeneration;
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Audio devices changed (%d input, %d output)"),
		GetInputDevices().Num(), GetOutputDevices().Num());
	OnAudioDevicesChanged.Broadcast();

	// A new device list is a fresh chance for a failed capture; the listeners above have just re-applied the
	// selection, so a still-failed microphone gets a new round of re-arms.
	ResetMicrophoneRecovery();
	if (bMicrophoneCaptureFailed)
	{
		ScheduleMicrophoneRecovery();
	}
}

void UEEOSVoiceSubsystem::ApplyVoiceDefaults()
{
	if (bDefaultsApplied || !CachedVoiceChatUser)
	{
		return;
	}
	bDefaultsApplied = true;

	// IVoiceChatUser starts in TransmitMode::All, and nothing in the engine changes that when it joins
	// a lobby RTC room. Left alone, every channel joined before a voice point registered would carry
	// the raw microphone. Start closed: components open it through RecomputeTransmitChannels, and a
	// game without components opens it with one of the TransmitTo* calls.
	if (IsTransmitCompositionActive())
	{
		RecomputeTransmitChannels();
	}
	else
	{
		CachedVoiceChatUser->TransmitToNoChannels();
	}

	// Apply the configured voice defaults now that the user is live. Routed through the
	// subsystem's own wrappers so their cached state (CurrentInputVolume, bLocalMuted) stays
	// consistent with what was pushed to the IVoiceChatUser.
	if (const UEEOSSettings* VoiceSettings = GetEOSSettings())
	{
		SetOutputVolume(VoiceSettings->DefaultOutputVolume);
		SetInputVolume(VoiceSettings->DefaultInputVolume);
		SetLocalMuted(VoiceSettings->bStartMuted);
	}
}

// ── Room Management ──────────────────────────────────────────────────────────


bool UEEOSVoiceSubsystem::JoinVoiceRoom(const FString& RoomName, const FString& ChannelCredentials)
{
	auto Fail = [this, &RoomName](const FString& Error)
	{
		OnVoiceRoomJoinFailed.Broadcast(RoomName, Error);
		return false;
	};
	if (bTearingDownVoiceUser) return Fail(TEXT("Voice user is disconnecting."));
	const UEEOSSettings* Settings = GetEOSSettings();
	if (RoomName.IsEmpty()) return Fail(TEXT("Room name is empty."));
	if (Settings && !Settings->bEnableVoiceChat) return Fail(TEXT("Voice chat is disabled."));
	if (!CachedVoiceChatUser) ResolveVoiceUser();
	if (!CachedVoiceChatUser || !bVoiceUserLoggedIn)
		return Fail(GetEOSReadiness().bOwnConnectLogin ? DescribeMissingEngineLogin() : FString(TEXT("Voice user is not logged in.")));
	if (PendingLeaves.Contains(RoomName)) return Fail(TEXT("The room is still leaving."));
	if (CachedVoiceChatUser->GetChannels().Contains(RoomName))
	{
		JoinedRooms.Add(RoomName);
		OnVoiceRoomJoined.Broadcast(RoomName);
		return true;
	}
	if (PendingJoins.Contains(RoomName)) return true;
	if (ChannelCredentials.IsEmpty())
		return Fail(TEXT("Custom rooms require trusted-server credentials. Lobby rooms are joined through lobby membership."));
	PendingJoins.Add(RoomName);
	ManagedRooms.Add(RoomName);
	const uint64 Generation = VoiceUserGeneration;
	CachedVoiceChatUser->JoinChannel(RoomName, ChannelCredentials, EVoiceChatChannelType::NonPositional,
		FOnVoiceChatChannelJoinCompleteDelegate::CreateWeakLambda(this,
			[this, Generation](const FString& ChannelName, const FVoiceChatResult& Result)
			{
				if (Generation != VoiceUserGeneration) return;
				PendingJoins.Remove(ChannelName);
				if (!Result.IsSuccess())
				{
					ManagedRooms.Remove(ChannelName);
					OnVoiceRoomJoinFailed.Broadcast(ChannelName, Result.ErrorDesc);
				}
				// Successful membership is published by HandleChannelJoined, not optimistically.
			}));
	return true;
}

bool UEEOSVoiceSubsystem::LeaveVoiceRoom(const FString& RoomName)
{
	auto Fail = [this, &RoomName](const FString& Error)
	{
		OnVoiceRoomLeaveFailed.Broadcast(RoomName, Error);
		return false;
	};
	if (bTearingDownVoiceUser) return Fail(TEXT("Voice user is disconnecting."));
	if (PendingJoins.Contains(RoomName)) return Fail(TEXT("The join is still pending. Wait for its completion before leaving."));
	if (!CachedVoiceChatUser || !CachedVoiceChatUser->GetChannels().Contains(RoomName))
		return Fail(TEXT("The local user is not in this room."));
	if (!ManagedRooms.Contains(RoomName))
		return Fail(TEXT("This channel is managed externally. Lobby RTC channels leave with lobby membership; remove the component binding to stop using it locally."));
	if (PendingLeaves.Contains(RoomName)) return true;
	PendingLeaves.Add(RoomName);
	const uint64 Generation = VoiceUserGeneration;
	CachedVoiceChatUser->LeaveChannel(RoomName,
		FOnVoiceChatChannelLeaveCompleteDelegate::CreateWeakLambda(this,
			[this, Generation](const FString& ChannelName, const FVoiceChatResult& Result)
			{
				if (Generation != VoiceUserGeneration) return;
				PendingLeaves.Remove(ChannelName);
				if (!Result.IsSuccess()) OnVoiceRoomLeaveFailed.Broadcast(ChannelName, Result.ErrorDesc);
			}));
	return true;
}

void UEEOSVoiceSubsystem::LeaveAllVoiceRooms()
{
	const TArray<FString> Rooms = GetActiveVoiceRooms();
	for (const FString& Room : Rooms)
	{
		LeaveVoiceRoom(Room);
	}
}

// ── Component Aggregation ────────────────────────────────────────────────────

bool UEEOSVoiceSubsystem::RegisterVoiceRoomUser(const FString& RoomName, bool bTransmit)
{
	if (RoomName.IsEmpty())
	{
		return false;
	}

	RoomRefCounts.FindOrAdd(RoomName) += 1;
	if (bTransmit)
	{
		RoomTransmitRefCounts.FindOrAdd(RoomName) += 1;
	}

	RecomputeTransmitChannels();

	const bool bJoined = IsInRoom(RoomName);
	UE_LOG(LogExtendedEOS, Verbose, TEXT("EEOSVoiceSubsystem: Component registered on room '%s' (refs=%d, transmit=%s, joined=%s)"),
		*FEEOSNativeOperationLease::SafeField(RoomName), RoomRefCounts[RoomName], bTransmit ? TEXT("yes") : TEXT("no"), bJoined ? TEXT("yes") : TEXT("no"));
	return bJoined;
}

void UEEOSVoiceSubsystem::UnregisterVoiceRoomUser(const FString& RoomName, bool bTransmit)
{
	if (RoomName.IsEmpty())
	{
		return;
	}

	if (int32* Refs = RoomRefCounts.Find(RoomName))
	{
		if (--(*Refs) <= 0)
		{
			RoomRefCounts.Remove(RoomName);
			// Last user out: the room drops from the transmit set below. Channel membership
			// itself is owned by the lobby and ends when the lobby is left — nothing to leave here.
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Last component left room '%s' — removed from transmit composition (channel membership stays with the lobby)"), *FEEOSNativeOperationLease::SafeField(RoomName));
		}
	}

	if (bTransmit)
	{
		if (int32* TransmitRefs = RoomTransmitRefCounts.Find(RoomName))
		{
			if (--(*TransmitRefs) <= 0)
			{
				RoomTransmitRefCounts.Remove(RoomName);
			}
		}
	}

	if (IsTransmitCompositionActive())
	{
		RecomputeTransmitChannels();
	}
	else if (CachedVoiceChatUser)
	{
		// No components remain: never reopen transmission during teardown.
		CachedVoiceChatUser->TransmitToNoChannels();
	}
}

void UEEOSVoiceSubsystem::SetPlayerVolumeContribution(const UObject* Source, const FString& UserId, float Volume)
{
	if (!Source || UserId.IsEmpty())
	{
		return;
	}

	Volume = FMath::Clamp(Volume, 0.f, 2.f);
	VolumeContributions.FindOrAdd(FObjectKey(Source)).Add(UserId, Volume);
	ApplyAggregatedVolumeForPlayer(UserId);
}

void UEEOSVoiceSubsystem::ClearPlayerVolumeContribution(const UObject* Source, const FString& UserId)
{
	if (!Source || UserId.IsEmpty())
	{
		return;
	}

	const FObjectKey SourceKey(Source);
	if (TMap<FString, float>* Contributions = VolumeContributions.Find(SourceKey))
	{
		if (Contributions->Remove(UserId) > 0)
		{
			if (Contributions->Num() == 0)
			{
				VolumeContributions.Remove(SourceKey);
			}
			ApplyAggregatedVolumeForPlayer(UserId);
		}
	}
}

void UEEOSVoiceSubsystem::ClearPlayerVolumeContributions(const UObject* Source)
{
	if (!Source)
	{
		return;
	}

	TMap<FString, float> Removed;
	if (VolumeContributions.RemoveAndCopyValue(FObjectKey(Source), Removed))
	{
		for (const TPair<FString, float>& Pair : Removed)
		{
			ApplyAggregatedVolumeForPlayer(Pair.Key);
		}
	}
}

void UEEOSVoiceSubsystem::PurgeStaleVolumeContributions()
{
	// A component destroyed without EndPlay never unregisters. Removing only the dead source's
	// entry is not enough: every player it contributed for must be RE-AGGREGATED, or the last
	// value the dead source reported stays pinned on their global volume.
	TSet<FString> AffectedPlayers;
	for (auto It = VolumeContributions.CreateIterator(); It; ++It)
	{
		if (It.Key().ResolveObjectPtr() == nullptr)
		{
			for (const TPair<FString, float>& Pair : It.Value())
			{
				AffectedPlayers.Add(Pair.Key);
			}
			It.RemoveCurrent();
		}
	}

	for (const FString& Player : AffectedPlayers)
	{
		ApplyAggregatedVolumeForPlayerInternal(Player);
	}
}

bool UEEOSVoiceSubsystem::HandleStaleContributionSweep(float DeltaTime)
{
	PurgeStaleVolumeContributions();
	return true; // keep ticking
}

void UEEOSVoiceSubsystem::ApplyAggregatedVolumeForPlayer(const FString& UserId)
{
	// Purge first so a dead source can neither count toward this player's max nor stay pinned
	// on any OTHER player it contributed for (the purge re-applies those players itself).
	PurgeStaleVolumeContributions();
	ApplyAggregatedVolumeForPlayerInternal(UserId);
}

void UEEOSVoiceSubsystem::ApplyAggregatedVolumeForPlayerInternal(const FString& UserId, const bool bIgnoreMute)
{
	// The voice user exists a frame before it is logged in, and FEOSVoiceChatUser::SetPlayerVolume ends in
	// check(IsLoggedIn()). The contributions stay recorded; HandleVoiceChatLoggedIn applies them. The engine's own state
	// is asked too: during an engine-driven logout it is already LoggingOut while it still broadcasts room exits.
	if (!CachedVoiceChatUser || !bVoiceUserLoggedIn || !CachedVoiceChatUser->IsLoggedIn())
	{
		return;
	}

	// Routed through the audio engine, the voice point's sound places the voice and the listener's scale goes into the
	// player's bus (SetPlayerVolumeScale), so EOS keeps everyone at full volume: this restores anything pushed before.
	const bool bRouted = bVoiceRoutingActive;

	// Max-wins across all live contributions. IVoiceChatUser volume is GLOBAL per player —
	// there is no per-channel receive volume — so overlapping rooms must not fight downward:
	// the loudest room a player shares with us decides how loud they are.
	float MaxVolume = -1.f;
	for (const TPair<FObjectKey, TMap<FString, float>>& SourcePair : VolumeContributions)
	{
		const float* Contribution = bRouted ? nullptr : SourcePair.Value.Find(UserId);
		if (Contribution)
		{
			MaxVolume = FMath::Max(MaxVolume, *Contribution);
		}
	}

	const float* Scale = bRouted ? nullptr : PlayerVolumeScales.Find(UserId);
	const float* Applied = AppliedPlayerVolumes.Find(UserId);
	// No contributions or scale left — restore 1.0, but only if we ever overrode this player.
	const bool bRestore = MaxVolume < 0.f && !Scale;
	if (bRestore && !Applied)
	{
		PendingPlayerVolumes.Remove(UserId);
		return;
	}

	const float Unscaled = MaxVolume < 0.f ? 1.0f : MaxVolume;
	const float Target = bRestore ? 1.0f : FMath::Clamp(Unscaled * (Scale ? *Scale : 1.0f), 0.f, 2.f);
	// The end of a fade (silent, or full before the listener's own scale) always lands exactly, even with a scale.
	const bool bEndpoint = bRestore || Unscaled == 0.0f || Unscaled == 1.0f;
	if (!IsPlayerVolumePushNeeded(Applied, Target, bEndpoint))
	{
		// Unchanged, or a step too small to hear: skip the SDK call (proximity timers tick frequently). A value held
		// for a muted player is superseded by this one.
		PendingPlayerVolumes.Remove(UserId);
		if (bRestore)
		{
			AppliedPlayerVolumes.Remove(UserId); // already exactly 1.0
		}
		return;
	}

	// A muted player is not received, so a push changes nothing audible, yet the engine re-issues the player's receive
	// state with it. A push just after an unmute races the unmute's own subscribe, which the SDK refuses (EOS_NoChange).
	// Hold the value instead; SetPlayerMutedIfChanged lands it just before the unmute. (IsPlayerMuted warns while logged out.)
	if (!bIgnoreMute && bVoiceUserLoggedIn && CachedVoiceChatUser->IsPlayerMuted(UserId))
	{
		PendingPlayerVolumes.Add(UserId, Target);
		return;
	}

	PendingPlayerVolumes.Remove(UserId);
	CachedVoiceChatUser->SetPlayerVolume(UserId, Target);
	if (bRestore)
	{
		AppliedPlayerVolumes.Remove(UserId);
	}
	else
	{
		AppliedPlayerVolumes.Add(UserId, Target);
	}
}

void UEEOSVoiceSubsystem::SetPlayerVolumeScale(const FString& UserId, float Scale)
{
	if (UserId.IsEmpty())
	{
		return;
	}

	Scale = FMath::Clamp(Scale, 0.f, 2.f);
	// Kept by the router whether or not voice is routed yet, so a bus made later starts at this gain.
	if (ReceiveRouter)
	{
		ReceiveRouter->SetPlayerGain(UserId, Scale);
	}
	const float* Existing = PlayerVolumeScales.Find(UserId);
	if (FMath::IsNearlyEqual(Scale, 1.0f))
	{
		if (!Existing)
		{
			return;
		}
		PlayerVolumeScales.Remove(UserId);
	}
	else
	{
		if (Existing && FMath::IsNearlyEqual(*Existing, Scale))
		{
			return;
		}
		PlayerVolumeScales.Add(UserId, Scale);
	}

	ApplyAggregatedVolumeForPlayer(UserId);
}

float UEEOSVoiceSubsystem::GetPlayerVolumeScale(const FString& UserId) const
{
	const float* Scale = PlayerVolumeScales.Find(UserId);
	return Scale ? *Scale : 1.0f;
}

void UEEOSVoiceSubsystem::RecomputeTransmitChannels()
{
	if (!CachedVoiceChatUser || !IsTransmitCompositionActive())
	{
		return; // no components registered — leave the transmit mode alone
	}

	// Compose: rooms wanted by transmit-role components, restricted to channels actually
	// joined. Always explicit TransmitToSpecificChannels — the engine default is transmit-to-
	// ALL channels, which would leak the mic into rooms used by listener-only components.
	TSet<FString> TransmitUnion;
	const TArray<FString> Channels = CachedVoiceChatUser->GetChannels();
	for (const TPair<FString, int32>& Pair : RoomTransmitRefCounts)
	{
		if (Pair.Value > 0 && Channels.Contains(Pair.Key))
		{
			TransmitUnion.Add(Pair.Key);
		}
	}

	CachedVoiceChatUser->TransmitToSpecificChannels(TransmitUnion);
	UE_LOG(LogExtendedEOS, Verbose, TEXT("EEOSVoiceSubsystem: Transmit set recomposed (%d room(s))"), TransmitUnion.Num());
	ReArmMicrophoneOnTransmit(!TransmitUnion.IsEmpty());
}

void UEEOSVoiceSubsystem::ReapplyTransmitState()
{
	if (!CachedVoiceChatUser)
	{
		return;
	}

	// Whatever the mode is, including one a game set by hand, it is restored exactly; only the
	// detour through another mode is new, and that detour never turns sending on anywhere.
	const EVoiceChatTransmitMode Mode = CachedVoiceChatUser->GetTransmitMode();
	if (Mode == EVoiceChatTransmitMode::None)
	{
		CachedVoiceChatUser->TransmitToSpecificChannels(TSet<FString>());
		CachedVoiceChatUser->TransmitToNoChannels();
		return;
	}

	const TSet<FString> Channels = CachedVoiceChatUser->GetTransmitChannels();
	CachedVoiceChatUser->TransmitToNoChannels();
	if (Mode == EVoiceChatTransmitMode::All)
	{
		CachedVoiceChatUser->TransmitToAllChannels();
	}
	else
	{
		CachedVoiceChatUser->TransmitToSpecificChannels(Channels);
	}
}

void UEEOSVoiceSubsystem::HandleLobbyRTCRoomConnected(const FString& LocalUserId)
{
	if (!CachedVoiceChatUser || !bVoiceUserLoggedIn)
	{
		return; // login applies the transmit state itself (ApplyVoiceDefaults)
	}

	// The notification covers every local user on the platform.
	if (!LocalUserId.IsEmpty() && !LocalUserId.Equals(CachedVoiceChatUser->GetLoggedInPlayerName(), ESearchCase::IgnoreCase))
	{
		return;
	}

	// The SDK joins a lobby's RTC room sending, whatever the engine last asked for, and the engine
	// sends nothing more until its transmit mode changes. Left alone that is an open microphone until
	// the first push-to-talk press. This fires again after a reconnect, which rejoins the same way.
	ReapplyTransmitState();
	const EVoiceChatTransmitMode Mode = CachedVoiceChatUser->GetTransmitMode();
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Lobby RTC room connected - transmit state re-applied (%s)"),
		Mode == EVoiceChatTransmitMode::None ? TEXT("none")
		: Mode == EVoiceChatTransmitMode::All ? TEXT("all channels")
		: *FString::Printf(TEXT("%d channel(s)"), CachedVoiceChatUser->GetTransmitChannels().Num()));
}

void UEEOSVoiceSubsystem::BindLobbyRTCNotification()
{
#if WITH_EOS_SDK
	if (bOwnsVoiceUser) return;
	if (LobbyRTCConnectionNotifyId != 0)
	{
		// Same scope as the callback's own check (see OnRoomConnectionChanged).
		if (IsEOSContextCurrent(RTCNotificationContext, /*bRequireSameIdentity*/ false)) return;
		UnbindLobbyRTCNotification();
	}

	// The OSS's own platform, not the first active one: with several PIE clients in one process each
	// OSS instance has its own platform and its own lobbies.
	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	const IEOSPlatformHandlePtr Platform = GetOwningEOSPlatform();
	const EOS_HLobby Lobby = Platform.IsValid() ? EOS_Platform_GetLobbyInterface(*Platform) : nullptr;
	if (!Lobby)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: No EOS lobby interface - a lobby RTC room may send the microphone until the first transmit change"));
		return;
	}

	EOS_Lobby_AddNotifyRTCRoomConnectionChangedOptions Options = {};
	Options.ApiVersion = EOS_LOBBY_ADDNOTIFYRTCROOMCONNECTIONCHANGED_API_LATEST;
	LobbyRTCConnectionNotifyId = EOS_Lobby_AddNotifyRTCRoomConnectionChanged(Lobby, &Options, this, &FEEOSVoiceLobbyRTCCallbacks::OnRoomConnectionChanged);
	if (LobbyRTCConnectionNotifyId == EOS_INVALID_NOTIFICATIONID)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: EOS_Lobby_AddNotifyRTCRoomConnectionChanged failed - a lobby RTC room may send the microphone until the first transmit change"));
		LobbyRTCConnectionNotifyId = 0;
		return;
	}
	LobbyRTCPlatform = Platform; RTCNotificationContext = CaptureEOSContext();
#endif
}

void UEEOSVoiceSubsystem::UnbindLobbyRTCNotification()
{
#if WITH_EOS_SDK
	if (LobbyRTCConnectionNotifyId == 0)
	{
		return;
	}

	// A platform that is already released took its notifications with it.
	if (const IEOSPlatformHandlePtr Platform = LobbyRTCPlatform.Pin())
	{
		if (const EOS_HLobby Lobby = EOS_Platform_GetLobbyInterface(*Platform))
		{
			EOS_Lobby_RemoveNotifyRTCRoomConnectionChanged(Lobby, LobbyRTCConnectionNotifyId);
		}
	}
	LobbyRTCConnectionNotifyId = 0;
	LobbyRTCPlatform.Reset(); RTCNotificationContext = FEEOSRequestContext();
#endif
}

bool UEEOSVoiceSubsystem::IsTransmitCompositionActive() const
{
	for (const TPair<FString, int32>& Pair : RoomRefCounts)
	{
		if (Pair.Value > 0)
		{
			return true;
		}
	}
	return false;
}

// ── Per-Player Controls ──────────────────────────────────────────────────────

void UEEOSVoiceSubsystem::MutePlayer(const FString& UserId)
{
	SetPlayerMutedIfChanged(UserId, true);
}

void UEEOSVoiceSubsystem::UnmutePlayer(const FString& UserId)
{
	SetPlayerMutedIfChanged(UserId, false);
}

void UEEOSVoiceSubsystem::SetPlayerMutedIfChanged(const FString& UserId, const bool bMuted)
{
	// The engine refuses (with a warning) while logged out, and games commonly re-assert mute state
	// on every policy pass, so a missing user is not worth more than a verbose line.
	if (!CachedVoiceChatUser || !bVoiceUserLoggedIn || UserId.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Verbose, TEXT("EEOSVoiceSubsystem: %s '%s' skipped — no logged-in voice user"),
			bMuted ? TEXT("Mute") : TEXT("Unmute"), *FEEOSNativeOperationLease::SafeField(UserId));
		return;
	}

	if (CachedVoiceChatUser->IsPlayerMuted(UserId) == bMuted)
	{
		return;
	}

	// The unmute re-issues the player's receive state (UpdateReceiving enabled) with whatever volume the engine holds.
	// A volume held back while muted lands first, so the unmute is the last receive call for this player and carries
	// the current volume; pushed after it, it would race the unmute's subscribe.
	if (!bMuted && PendingPlayerVolumes.Contains(UserId))
	{
		ApplyAggregatedVolumeForPlayerInternal(UserId, /*bIgnoreMute*/ true);
	}

	CachedVoiceChatUser->SetPlayerMuted(UserId, bMuted);
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: %s '%s'"), bMuted ? TEXT("Muted") : TEXT("Unmuted"), *FEEOSNativeOperationLease::SafeField(UserId));
}

void UEEOSVoiceSubsystem::SetPlayerVolume(const FString& UserId, float Volume)
{
	Volume = FMath::Clamp(Volume, 0.f, 2.f);
	// The engine asserts (check(IsLoggedIn())) on a volume set before the voice user's login completes.
	if (CachedVoiceChatUser && bVoiceUserLoggedIn && CachedVoiceChatUser->IsLoggedIn())
	{
		CachedVoiceChatUser->SetPlayerVolume(UserId, Volume);
	}
}

float UEEOSVoiceSubsystem::GetPlayerVolume(const FString& UserId) const
{
	if (CachedVoiceChatUser)
	{
		return CachedVoiceChatUser->GetPlayerVolume(UserId);
	}
	return 1.0f;
}

bool UEEOSVoiceSubsystem::IsPlayerTalkingInRoom(const FString& UserId, const FString& RoomName) const
{
	const TSet<FString>* Rooms = TalkingRoomsByPlayer.Find(UserId);
	return Rooms && Rooms->Contains(RoomName);
}

bool UEEOSVoiceSubsystem::IsPlayerTalking(const FString& UserId) const
{
	if (CachedVoiceChatUser)
	{
		return CachedVoiceChatUser->IsPlayerTalking(UserId);
	}
	return false;
}

bool UEEOSVoiceSubsystem::IsPlayerMuted(const FString& UserId) const
{
	if (CachedVoiceChatUser)
	{
		return CachedVoiceChatUser->IsPlayerMuted(UserId);
	}
	return false;
}

// ── Volume & Muting ──────────────────────────────────────────────────────────

void UEEOSVoiceSubsystem::SetOutputVolume(float Volume)
{
	Volume = FMath::Clamp(Volume, 0.f, 1.f);
	RequestedOutputVolume = Volume;
	if (ReceiveRouter)
	{
		ReceiveRouter->MasterGain.store(Volume);
	}
	// Routed through the audio engine, the volume scales the players' buses and EOS's own output stays at full volume.
	const float DeviceVolume = bVoiceRoutingActive ? 1.0f : Volume;
	if (CachedVoiceChatUser && bVoiceUserLoggedIn && (!AppliedOutputVolume.IsSet() || !FMath::IsNearlyEqual(AppliedOutputVolume.GetValue(), DeviceVolume)))
	{
		AppliedOutputVolume = DeviceVolume;
		CachedVoiceChatUser->SetAudioOutputVolume(DeviceVolume);
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSVoiceAudio OutputRequested=%.2f Routed=%d SubmissionMade=1 AcceptedKnown=0 EffectiveGainKnown=0 Adapter=IVoiceChatUser"), Volume, bVoiceRoutingActive);
	}
}

void UEEOSVoiceSubsystem::SetInputVolume(float Volume)
{
	// 0..2 as FEOSVoiceChatUser::SetAudioInputVolume takes it (EOS volume = Volume * 50, 50 = unchanged).
	// Clamping at 1 made any boost impossible.
	Volume = FMath::Clamp(Volume, 0.f, 2.f);
	CurrentInputVolume = Volume;

	if (CachedVoiceChatUser && bVoiceUserLoggedIn && (!AppliedInputVolume.IsSet() || !FMath::IsNearlyEqual(AppliedInputVolume.GetValue(), Volume)))
	{
		AppliedInputVolume = Volume;
		CachedVoiceChatUser->SetAudioInputVolume(Volume);
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSVoiceAudio InputRequested=%.2f SubmissionMade=1 AcceptedKnown=0 EffectiveGainKnown=0 PostAGCGainKnown=0 Adapter=IVoiceChatUser"), Volume);
	}
}

float UEEOSVoiceSubsystem::GetInputVolume() const
{
	return CurrentInputVolume;
}

void UEEOSVoiceSubsystem::SetLocalMuted(bool bMuted)
{
	const bool bNeedsApply = CachedVoiceChatUser && bVoiceUserLoggedIn && (!bLocalMuteApplied || bLocalMuted != bMuted);
	bLocalMuted = bMuted;

	if (bNeedsApply)
	{
		CachedVoiceChatUser->SetAudioInputDeviceMuted(bMuted);
		bLocalMuteApplied = true;
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Local muted = %s"), bMuted ? TEXT("true") : TEXT("false"));
	}
}

// ── Transmit Modes ───────────────────────────────────────────────────────────

void UEEOSVoiceSubsystem::TransmitToAllRooms()
{
	if (CachedVoiceChatUser)
	{
		if (IsTransmitCompositionActive())
		{
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: TransmitToAllRooms — manual override; active voice components will recompose the transmit set on their next change"));
		}
		CachedVoiceChatUser->TransmitToAllChannels();
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Transmitting to all rooms"));
		ReArmMicrophoneOnTransmit(true);
	}
}

void UEEOSVoiceSubsystem::TransmitToSelectedRoom(const FString& RoomName)
{
	if (CachedVoiceChatUser)
	{
		if (IsTransmitCompositionActive())
		{
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: TransmitToSelectedRoom — manual override; active voice components will recompose the transmit set on their next change"));
		}
		TSet<FString> Channels;
		Channels.Add(RoomName);
		CachedVoiceChatUser->TransmitToSpecificChannels(Channels);
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Transmitting to '%s'"), *FEEOSNativeOperationLease::SafeField(RoomName));
		ReArmMicrophoneOnTransmit(true);
	}
}

void UEEOSVoiceSubsystem::TransmitToNoRoom()
{
	if (CachedVoiceChatUser)
	{
		if (IsTransmitCompositionActive())
		{
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: TransmitToNoRoom — manual override; active voice components will recompose the transmit set on their next change"));
		}
		CachedVoiceChatUser->TransmitToNoChannels();
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Stopped transmitting"));
	}
}

// ── Device Management ────────────────────────────────────────────────────────

TArray<FEEOSVoiceDeviceInfo> UEEOSVoiceSubsystem::GetInputDevices() const
{
	if (bInputDevicesCached) return CachedInputDevices;
	TArray<FEEOSVoiceDeviceInfo> Devices;

	if (CachedVoiceChatUser)
	{
		TArray<FVoiceChatDeviceInfo> RawDevices = CachedVoiceChatUser->GetAvailableInputDeviceInfos();
		for (const auto& RawDevice : RawDevices)
		{
			FEEOSVoiceDeviceInfo Info;
			Info.DeviceId = RawDevice.Id;
			Info.DisplayName = RawDevice.DisplayName;
			Devices.Add(Info);
		}
	}

	if (CachedVoiceChatUser) { CachedInputDevices = Devices; bInputDevicesCached = true; }
	return Devices;
}

TArray<FEEOSVoiceDeviceInfo> UEEOSVoiceSubsystem::GetOutputDevices() const
{
	if (bOutputDevicesCached) return CachedOutputDevices;
	TArray<FEEOSVoiceDeviceInfo> Devices;

	if (CachedVoiceChatUser)
	{
		TArray<FVoiceChatDeviceInfo> RawDevices = CachedVoiceChatUser->GetAvailableOutputDeviceInfos();
		for (const auto& RawDevice : RawDevices)
		{
			FEEOSVoiceDeviceInfo Info;
			Info.DeviceId = RawDevice.Id;
			Info.DisplayName = RawDevice.DisplayName;
			Devices.Add(Info);
		}
	}

	if (CachedVoiceChatUser) { CachedOutputDevices = Devices; bOutputDevicesCached = true; }
	return Devices;
}

void UEEOSVoiceSubsystem::SetInputDevice(const FString& DeviceId)
{
	if (CachedVoiceChatUser && bVoiceUserLoggedIn && (!RequestedInputDevice.IsSet() || !RequestedInputDevice.GetValue().Equals(DeviceId, ESearchCase::CaseSensitive)))
	{
		RequestedInputDevice = DeviceId;
		LastSubmittedInputDevice = DeviceId;
		CachedVoiceChatUser->SetInputDeviceId(DeviceId);
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSVoiceAudio InputDeviceSelectionSubmitted=1 RequestedDefaultDevice=%d AcceptedKnown=0 EffectiveSampleRateKnown=0 Adapter=IVoiceChatUser"), DeviceId.IsEmpty());
	}
}

void UEEOSVoiceSubsystem::SetOutputDevice(const FString& DeviceId)
{
	if (CachedVoiceChatUser && bVoiceUserLoggedIn && (!RequestedOutputDevice.IsSet() || !RequestedOutputDevice.GetValue().Equals(DeviceId, ESearchCase::CaseSensitive)))
	{
		RequestedOutputDevice = DeviceId;
		CachedVoiceChatUser->SetOutputDeviceId(DeviceId);
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSVoiceAudio OutputDeviceSelectionSubmitted=1 RequestedDefaultDevice=%d AcceptedKnown=0 EffectiveSampleRateKnown=0 Adapter=IVoiceChatUser"), DeviceId.IsEmpty());
	}
}

// ── Microphone capture state ─────────────────────────────────────────────────

void UEEOSVoiceSubsystem::HandleMicrophoneStatus(const FString& PlayerName, const EEOSMicrophoneState NewState)
{
	if (!IsInGameThread())
	{
		AsyncTask(ENamedThreads::GameThread, [WeakThis = TWeakObjectPtr<UEEOSVoiceSubsystem>(this), PlayerName, NewState]()
		{
			if (UEEOSVoiceSubsystem* Self = WeakThis.Get())
			{
				Self->HandleMicrophoneStatus(PlayerName, NewState);
			}
		});
		return;
	}

	if (bTearingDownVoiceUser || !CachedVoiceChatUser || !bVoiceUserLoggedIn
		|| !PlayerName.Equals(CachedVoiceChatUser->GetLoggedInPlayerName(), ESearchCase::IgnoreCase))
	{
		return;
	}

	SetMicrophoneState(NewState);
	if (NewState == EEOSMicrophoneState::Failed)
	{
		bMicrophoneCaptureFailed = true;
		if (!MicrophoneRecoveryTicker.IsValid())
		{
			ScheduleMicrophoneRecovery();
		}
	}
	else if (NewState == EEOSMicrophoneState::Recording || NewState == EEOSMicrophoneState::Silent)
	{
		// Capturing again. A capture that keeps working well after the last re-arm earns a fresh budget; one that
		// fails again right after a re-arm (a flapping device) keeps counting toward the cap.
		bMicrophoneCaptureFailed = false;
		CancelMicrophoneRecoveryTicker();
		static constexpr double SecondsBeforeBudgetResets = 30.0;
		if (FPlatformTime::Seconds() - LastMicrophoneReArmSeconds > SecondsBeforeBudgetResets)
		{
			MicrophoneRecoveryAttempts = 0;
		}
	}
	// Idle and Disconnected leave recovery as it is. The engine drops the room name, so an Idle may come from another
	// room while this one is still broken; an unplug is re-applied by the device-list change that follows.
}

void UEEOSVoiceSubsystem::SetMicrophoneState(const EEOSMicrophoneState NewState)
{
	if (MicrophoneState == NewState)
	{
		return;
	}
	MicrophoneState = NewState;
	if (NewState == EEOSMicrophoneState::Failed)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Microphone state -> %s"), *UEnum::GetValueAsString(NewState));
	}
	else
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Microphone state -> %s"), *UEnum::GetValueAsString(NewState));
	}
	OnMicrophoneStateChanged.Broadcast(NewState);
}

void UEEOSVoiceSubsystem::ScheduleMicrophoneRecovery()
{
	static constexpr float RecoveryDelays[] = { 1.0f, 3.0f, 10.0f };
	if (MicrophoneRecoveryAttempts >= UE_ARRAY_COUNT(RecoveryDelays))
	{
		// The Failed state stays, so the next push-to-talk or device change still re-arms it.
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Microphone still failed after %d re-arm(s); the next transmit or device change tries again"),
			MicrophoneRecoveryAttempts);
		return;
	}

	MicrophoneRecoveryTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		MicrophoneRecoveryTicker.Reset();
		if (bMicrophoneCaptureFailed)
		{
			// An identical submission may change nothing inside the SDK, so later attempts detour through another id.
			ReArmInputDevice(/*bDetour*/ MicrophoneRecoveryAttempts > 0);
			++MicrophoneRecoveryAttempts;
			ScheduleMicrophoneRecovery();
		}
		return false;
	}), RecoveryDelays[MicrophoneRecoveryAttempts]);
}

void UEEOSVoiceSubsystem::ReArmInputDevice(const bool bDetour)
{
	if (!CachedVoiceChatUser || !bVoiceUserLoggedIn)
	{
		return;
	}

	// The engine sends EOS_RTCAudio_SetAudioInputSettings on every SetInputDeviceId (it has no change check), which
	// is what restarts the SDK's recorder. The last submission is used, not RequestedInputDevice: that is only a
	// dedup cache, cleared on every device-list change, and re-arming from it could move the player to the default.
	const FString Requested = LastSubmittedInputDevice.Get(FString());
	if (bDetour)
	{
		// Step through another id and back in one go, so the device always ends where it was requested.
		const FString Other = Requested.IsEmpty() ? CachedVoiceChatUser->GetInputDeviceInfo().Id : FString();
		if (!Other.Equals(Requested))
		{
			CachedVoiceChatUser->SetInputDeviceId(Other);
		}
	}
	CachedVoiceChatUser->SetInputDeviceId(Requested);
	LastMicrophoneReArmSeconds = FPlatformTime::Seconds();
	UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Microphone capture failed - re-armed the input device (attempt %d%s)"),
		MicrophoneRecoveryAttempts + 1, bDetour ? TEXT(", through another device id") : TEXT(""));
}

void UEEOSVoiceSubsystem::CancelMicrophoneRecoveryTicker()
{
	if (MicrophoneRecoveryTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(MicrophoneRecoveryTicker);
		MicrophoneRecoveryTicker.Reset();
	}
}

void UEEOSVoiceSubsystem::ResetMicrophoneRecovery()
{
	CancelMicrophoneRecoveryTicker();
	MicrophoneRecoveryAttempts = 0;
}

void UEEOSVoiceSubsystem::ForgetMicrophoneState()
{
	ResetMicrophoneRecovery();
	bMicrophoneCaptureFailed = false;
	SetMicrophoneState(EEOSMicrophoneState::Unknown);
}

void UEEOSVoiceSubsystem::ReArmMicrophoneOnTransmit(const bool bTransmitting)
{
	// The SDK may restart capture only when sending resumes, so the player starting to talk is the moment that
	// matters most once the timed attempts are spent. Rate-limited: a transmit set can be recomposed often.
	static constexpr double MinimumSecondsBetweenReArms = 2.0;
	if (bTransmitting && bMicrophoneCaptureFailed
		&& FPlatformTime::Seconds() - LastMicrophoneReArmSeconds > MinimumSecondsBetweenReArms)
	{
		ReArmInputDevice(/*bDetour*/ true);
	}
}

// ── Queries ──────────────────────────────────────────────────────────────────

TArray<FString> UEEOSVoiceSubsystem::GetActiveVoiceRooms() const
{
	if (CachedVoiceChatUser)
	{
		return CachedVoiceChatUser->GetChannels();
	}
	return JoinedRooms.Array();
}

FString UEEOSVoiceSubsystem::GetLobbyVoiceRoomName() const
{
	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	if (!EOSSub)
	{
		return FString();
	}

	IOnlineSessionPtr Sessions = EOSSub->GetSessionInterface();
	if (!Sessions.IsValid())
	{
		return FString();
	}

	// EOS dereferences SessionInfo without checking it. A named session is published
	// before async lobby creation/join has populated that shared pointer.
	const FNamedOnlineSession* LobbySession = Sessions->GetNamedSession(GVoiceLobbySessionName);
	if (!LobbySession || !LobbySession->SessionInfo.IsValid()
		|| !LobbySession->SessionInfo->IsValid()
		|| !LobbySession->SessionSettings.bUseLobbiesIfAvailable
		|| LobbySession->SessionState == EOnlineSessionState::Creating
		|| LobbySession->SessionState == EOnlineSessionState::Destroying)
	{
		return FString();
	}

	const IOnlineIdentityPtr Identity = EOSSub->GetIdentityInterface();
	if (!Identity.IsValid() || Identity->GetLoginStatus(0) != ELoginStatus::LoggedIn
		|| !Identity->GetUniquePlayerId(0).IsValid())
	{
		return FString();
	}

	return Sessions->GetVoiceChatRoomName(0, GVoiceLobbySessionName);
}

bool UEEOSVoiceSubsystem::IsInVoiceRoom() const
{
	return GetActiveVoiceRooms().Num() > 0;
}

bool UEEOSVoiceSubsystem::IsInRoom(const FString& RoomName) const
{
	return GetActiveVoiceRooms().Contains(RoomName);
}

FString UEEOSVoiceSubsystem::GetCurrentRoomName() const
{
	const TArray<FString> Rooms = GetActiveVoiceRooms();
	return Rooms.Num() > 0 ? Rooms[0] : FString();
}

bool UEEOSVoiceSubsystem::IsLocalMuted() const
{
	return bLocalMuted;
}

FString UEEOSVoiceSubsystem::GetLocalVoicePlayerName() const
{
	return CachedVoiceChatUser && bVoiceUserLoggedIn ? CachedVoiceChatUser->GetLoggedInPlayerName() : FString();
}

TArray<FString> UEEOSVoiceSubsystem::GetPlayersInRoom(const FString& RoomName) const
{
	TArray<FString> Players;

	if (CachedVoiceChatUser && !RoomName.IsEmpty())
	{
		Players = CachedVoiceChatUser->GetPlayersInChannel(RoomName);
	}

	return Players;
}

TArray<FString> UEEOSVoiceSubsystem::GetJoinedRooms() const
{
	return GetActiveVoiceRooms();
}

void UEEOSVoiceSubsystem::RegisterCaptureState(const UObject* Source, const TSharedPtr<FEEOSVoiceCaptureState, ESPMode::ThreadSafe>& State)
{
	if (!Source || !State) return;
	FScopeLock Lock(&CaptureStatesMutex);
	CaptureStates.Add(FObjectKey(Source), State);
}

void UEEOSVoiceSubsystem::UnregisterCaptureState(const UObject* Source)
{
	FScopeLock Lock(&CaptureStatesMutex);
	CaptureStates.Remove(FObjectKey(Source));
}

FEEOSAudioSettingsSnapshot UEEOSVoiceSubsystem::GetAudioSettingsSnapshot() const
{
	FEEOSAudioSettingsSnapshot Result;
	Result.bVoiceUserAvailable = CachedVoiceChatUser && bVoiceUserLoggedIn;
	Result.RequestedInputVolume = CurrentInputVolume;
	Result.RequestedOutputVolume = AppliedOutputVolume.Get(1.0f);
	Result.bInputSubmissionMade = AppliedInputVolume.IsSet(); Result.bOutputSubmissionMade = AppliedOutputVolume.IsSet();
	Result.bInputDeviceSubmissionMade = RequestedInputDevice.IsSet(); Result.bOutputDeviceSubmissionMade = RequestedOutputDevice.IsSet();
	return Result;
}
void UEEOSVoiceSubsystem::HandlePreLoadMap(const FString& /*MapName*/)
{
	bInMapLoad = bMapLoadSinceCadenceTick = true;
}

void UEEOSVoiceSubsystem::HandlePostLoadMapWithWorld(UWorld* /*LoadedWorld*/)
{
	// The engine pairs this with every PreLoadMap, failed loads included (UEngine::LoadMap's FPostLoadMapCaller).
	bInMapLoad = false;
	// The world (and with it the audio device) may be new, and the 2D voices may have gone with the old level.
	RefreshVoiceRouting();
	RefreshUnplacedVoices();
}

bool UEEOSVoiceSubsystem::TickCadence(float)
{
	const double Now = FPlatformTime::Seconds();
	const double Gap = LastCadenceTick > 0 ? Now - LastCadenceTick : 0; LastCadenceTick = Now;
	const bool bMapLoadGap = bInMapLoad || bMapLoadSinceCadenceTick;
	bMapLoadSinceCadenceTick = false;
	if (Gap > 0.25 && bMapLoadGap)
	{
		// A blocking map load stalls the game thread by design and the RTC rides it out. Logged for the timeline but kept
		// out of the delay episode below, so it neither inflates that episode's maximum nor spends its summary interval.
		CadenceRecoveryStart = 0;
		bool bThrottleKnown = false, bThrottle = false;
		ReadEditorThrottle(bThrottleKnown, bThrottle);
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSVoiceCadence Instance=%s Phase=MapLoad MeasuredInterval=CoreTicker DelayedTicks=1 MaximumGapMs=%.0f DurationSeconds=%.1f EditorThrottleKnown=%d EditorThrottle=%d ForegroundKnown=1 Foreground=%d SDKRTCIntervalKnown=0"),
			*GetOwningEOSInstanceName().ToString(), Gap * 1000, Gap, bThrottleKnown, bThrottle, FApp::HasFocus());
	}
	else if (Gap > 0.25)
	{
		++DelayedCadenceTicks; MaximumCadenceGap = FMath::Max(MaximumCadenceGap, Gap); CadenceRecoveryStart = 0;
		if (CadenceDelayStart == 0) CadenceDelayStart = Now;
		const double Interval = FMath::Clamp(double(GetEOSSettings()->DiagnosticSummaryIntervalSeconds), 1.0, 3600.0);
		if (LastCadenceSummary == 0 || Now - LastCadenceSummary >= Interval)
		{
			bool bThrottleKnown = false, bThrottle = false;
			ReadEditorThrottle(bThrottleKnown, bThrottle);
			UE_LOG(LogExtendedEOS, Warning, TEXT("EOSVoiceCadence Instance=%s Phase=GameThreadDelay MeasuredInterval=CoreTicker DelayedTicks=%d MaximumGapMs=%.0f DurationSeconds=%.1f EditorThrottleKnown=%d EditorThrottle=%d ForegroundKnown=1 Foreground=%d SDKRTCIntervalKnown=0"),
				*GetOwningEOSInstanceName().ToString(), DelayedCadenceTicks, MaximumCadenceGap * 1000, Now - CadenceDelayStart, bThrottleKnown, bThrottle, FApp::HasFocus());
			LastCadenceSummary = Now;
		}
	}
	else if (CadenceDelayStart > 0)
	{
		if (Gap < 0.15 && CadenceRecoveryStart == 0) CadenceRecoveryStart = Now;
		if (Gap >= 0.15) CadenceRecoveryStart = 0;
		if (CadenceRecoveryStart > 0 && Now - CadenceRecoveryStart >= 1)
		{
			UE_LOG(LogExtendedEOS, Log, TEXT("EOSVoiceCadence Instance=%s Phase=GameThreadRecovered DelayedTicks=%d MaximumGapMs=%.0f DurationSeconds=%.1f SDKRTCIntervalKnown=0"),
				*GetOwningEOSInstanceName().ToString(), DelayedCadenceTicks, MaximumCadenceGap * 1000, Now - CadenceDelayStart);
			CadenceDelayStart = LastCadenceSummary = CadenceRecoveryStart = MaximumCadenceGap = 0; DelayedCadenceTicks = 0;
		}
	}
	return true;
}

// ── Audio Engine Playback ────────────────────────────────────────────────────

USoundBase* UEEOSVoiceSubsystem::GetVoiceSound() const
{
	return bVoiceRoutingActive ? LoadedVoiceSound.Get() : nullptr;
}

FName UEEOSVoiceSubsystem::GetVoiceBusParameterName() const
{
	const UEEOSSettings* Settings = GetEOSSettings();
	return Settings && !Settings->VoiceBusParameterName.IsNone() ? Settings->VoiceBusParameterName : FName(TEXT("VoiceBus"));
}

void UEEOSVoiceSubsystem::RefreshVoiceRouting()
{
	const UEEOSSettings* Settings = GetEOSSettings();
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	FAudioDevice* AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr;
	bool bWanted = Settings && Settings->bRouteVoiceThroughAudioEngine && !Settings->VoiceSound.IsNull()
		&& CachedVoiceChatUser && bVoiceUserLoggedIn && AudioDevice && !IsRunningDedicatedServer();
#if UE_VERSION_OLDER_THAN(5, 7, 0)
	// Routing places each player's own received audio; IVoiceChatUser hands it out (the unmixed
	// receive callback) from UE 5.7. Before that EOS keeps playing voice itself.
	if (bWanted)
	{
		static bool bWarned = false;
		UE_CLOG(!bWarned, LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Route Voice Through Audio Engine needs UE 5.7 or newer. EOS keeps playing voice itself."));
		bWarned = true;
		bWanted = false;
	}
#endif
	if (bWanted && !LoadedVoiceSound)
	{
		LoadedVoiceSound = EFAssets::Resolve(Settings->VoiceSound, TEXT("EOS.Voice"));
		if (!LoadedVoiceSound)
		{
			UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSVoiceSubsystem: Voice Sound '%s' did not load. EOS keeps playing voice itself."),
				*Settings->VoiceSound.ToString());
		}
	}
	bWanted = bWanted && LoadedVoiceSound;

	if (bWanted && bVoiceRoutingActive && AudioDevice->DeviceID != VoiceStreamDeviceId)
	{
		// Another audio device (a PIE world with its own): the streams fed the old device's buses.
		ReceiveRouter->RemoveAllStreams();
		VoiceStreamDeviceId = AudioDevice->DeviceID;
		for (const FString& Member : GetRemoteRoomMembers())
		{
			EnsureVoiceStream(Member);
		}
	}

	if (bWanted == bVoiceRoutingActive)
	{
		return;
	}
	if (bWanted)
	{
		BindVoiceRouting();
	}
	else
	{
		UnbindVoiceRouting();
	}
}

void UEEOSVoiceSubsystem::BindVoiceRouting()
{
#if UE_VERSION_OLDER_THAN(5, 7, 0)
	// No unmixed receive callback before UE 5.7; RefreshVoiceRouting never asks for routing there.
	return;
#else
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	FAudioDevice* AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr;
	if (!CachedVoiceChatUser || !ReceiveRouter || !AudioDevice)
	{
		return;
	}

	VoiceStreamDeviceId = AudioDevice->DeviceID;
	ReceiveRouter->bSilenceMix.store(true);
	MixedRenderHandle = CachedVoiceChatUser->RegisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(
		FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate::CreateSP(ReceiveRouter.ToSharedRef(), &FEEOSVoiceReceiveRouter::HandleMixedAudio));
	UnmixedRenderHandle = CachedVoiceChatUser->RegisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(
		FOnVoiceChatBeforeRecvAudioRenderedDelegate::FDelegate::CreateSP(ReceiveRouter.ToSharedRef(), &FEEOSVoiceReceiveRouter::HandleUnmixedAudio));
	bVoiceRoutingActive = true;
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice plays through the audio engine (%s, bus parameter '%s')"),
		*GetPathNameSafe(LoadedVoiceSound), *GetVoiceBusParameterName().ToString());

	SetOutputVolume(RequestedOutputVolume);
	ApplyAllPlayerVolumes();
	for (const FString& Member : GetRemoteRoomMembers())
	{
		EnsureVoiceStream(Member);
	}
	OnVoiceRoutingChanged.Broadcast();
	RefreshUnplacedVoices();
#endif
}

void UEEOSVoiceSubsystem::UnbindVoiceRouting()
{
	// The engine broadcasts these under the lock its unregister takes, so none is running once these return.
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 7, 0)
	if (CachedVoiceChatUser)
	{
		if (MixedRenderHandle.IsValid())
		{
			CachedVoiceChatUser->UnregisterOnVoiceChatBeforeRecvMixedAudioRenderedDelegate(MixedRenderHandle);
		}
		if (UnmixedRenderHandle.IsValid())
		{
			CachedVoiceChatUser->UnregisterOnVoiceChatBeforeRecvUnmixedAudioRenderedDelegate(UnmixedRenderHandle);
		}
	}
#endif
	MixedRenderHandle.Reset();
	UnmixedRenderHandle.Reset();
	if (ReceiveRouter)
	{
		ReceiveRouter->bSilenceMix.store(false);
		ReceiveRouter->RemoveAllStreams();
	}
	VoiceStreamDeviceId = TNumericLimits<uint32>::Max();

	if (!bVoiceRoutingActive)
	{
		return;
	}
	bVoiceRoutingActive = false;
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSVoiceSubsystem: Voice back on EOS's own output"));
	StopUnplacedVoices();
	OnVoiceRoutingChanged.Broadcast();
	// The voice points have let go of their buses by now.
	RefreshUnplacedVoices();

	// EOS plays the voices again: give it back the output volume and the per-player volumes.
	if (!bTearingDownVoiceUser && CachedVoiceChatUser && bVoiceUserLoggedIn)
	{
		SetOutputVolume(RequestedOutputVolume);
		ApplyAllPlayerVolumes();
	}
}

UAudioBus* UEEOSVoiceSubsystem::EnsureVoiceStream(const FString& UserId)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	FAudioDevice* AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr;
	UAudioBusSubsystem* BusSubsystem = AudioDevice ? AudioDevice->GetSubsystem<UAudioBusSubsystem>() : nullptr;
	if (UserId.IsEmpty() || !BusSubsystem || !ReceiveRouter)
	{
		return nullptr;
	}

	TObjectPtr<UAudioBus>& Bus = VoiceBuses.FindOrAdd(UserId);
	if (!Bus)
	{
		Bus = NewObject<UAudioBus>(this, NAME_None, RF_Transient);
		Bus->AudioBusChannels = EAudioBusChannels::Mono;
	}

	if (!ReceiveRouter->HasStream(UserId))
	{
		const Audio::FAudioBusKey BusKey(Bus->GetUniqueID());
		BusSubsystem->StartAudioBus(BusKey, FString::Printf(TEXT("EOSVoice_%s"), *UserId), 1, /*bIsAutomatic*/ false);

		const UEEOSSettings* Settings = GetEOSSettings();
		const float BufferMilliseconds = Settings ? Settings->VoiceBufferMilliseconds : 60.0f;
		const int32 SampleRate = FMath::Max(1, FMath::RoundToInt32(AudioDevice->GetSampleRate()));
		const int32 BufferFrames = FMath::Max(1, FMath::RoundToInt32(SampleRate * BufferMilliseconds / 1000.0f));
		// Sized from the cushion, so the patch holds it and the pushes after it until the mixer drains them.
		Audio::FPatchInput Patch = BusSubsystem->AddPatchInputForAudioBus(BusKey, BufferFrames, 1);
		ReceiveRouter->AddStream(UserId, MakeShared<FEEOSVoiceReceiveStream, ESPMode::ThreadSafe>(SampleRate, BufferFrames,
			[Patch](const float* Samples, const int32 NumSamples) mutable { return Patch.PushAudio(Samples, NumSamples); }));
	}
	return Bus;
}

TSet<FString> UEEOSVoiceSubsystem::GetRemoteRoomMembers() const
{
	TSet<FString> Members;
	const FString LocalPlayerName = GetLocalVoicePlayerName();
	for (const FString& Room : GetActiveVoiceRooms())
	{
		for (const FString& Member : GetPlayersInRoom(Room))
		{
			if (!Member.IsEmpty() && Member != LocalPlayerName)
			{
				Members.Add(Member);
			}
		}
	}
	return Members;
}

UAudioBus* UEEOSVoiceSubsystem::ClaimVoiceBus(const FString& UserId, const UObject* Claimant)
{
	if (!bVoiceRoutingActive || UserId.IsEmpty() || !Claimant)
	{
		return nullptr;
	}

	UAudioBus* Bus = EnsureVoiceStream(UserId);
	if (Bus)
	{
		VoiceBusClaims.FindOrAdd(UserId).Add(FObjectKey(Claimant));
		RefreshUnplacedVoices();
	}
	return Bus;
}

void UEEOSVoiceSubsystem::ReleaseVoiceBus(const FString& UserId, const UObject* Claimant)
{
	TSet<FObjectKey>* Claims = VoiceBusClaims.Find(UserId);
	if (!Claims || Claims->Remove(FObjectKey(Claimant)) == 0)
	{
		return;
	}
	if (Claims->IsEmpty())
	{
		VoiceBusClaims.Remove(UserId);
	}
	RefreshUnplacedVoices();
}

void UEEOSVoiceSubsystem::SetLocalListenerPoint(const UObject* Source, const bool bPresent)
{
	if (!Source)
	{
		return;
	}

	const FObjectKey Key(Source);
	if (bPresent == LocalListenerPoints.Contains(Key))
	{
		return;
	}
	if (bPresent)
	{
		LocalListenerPoints.Add(Key);
	}
	else
	{
		LocalListenerPoints.Remove(Key);
	}
	RefreshUnplacedVoices();
}

void UEEOSVoiceSubsystem::RefreshUnplacedVoices()
{
	if (!bVoiceRoutingActive)
	{
		StopUnplacedVoices();
		ReleaseUnusedVoiceBuses({});
		return;
	}

	// Claimants and listener points destroyed without letting go.
	for (auto It = VoiceBusClaims.CreateIterator(); It; ++It)
	{
		for (auto Claim = It->Value.CreateIterator(); Claim; ++Claim)
		{
			if (!Claim->ResolveObjectPtr())
			{
				Claim.RemoveCurrent();
			}
		}
		if (It->Value.IsEmpty())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = LocalListenerPoints.CreateIterator(); It; ++It)
	{
		if (!It->ResolveObjectPtr())
		{
			It.RemoveCurrent();
		}
	}

	// With the local player standing somewhere, a voice that no point plays has nowhere to come from, as with
	// EOS's own proximity. With nobody standing anywhere (a menu), it is simply heard.
	const TSet<FString> Members = GetRemoteRoomMembers();
	TSet<FString> Unplaced;
	if (LocalListenerPoints.IsEmpty())
	{
		for (const FString& Member : Members)
		{
			if (!VoiceBusClaims.Contains(Member))
			{
				Unplaced.Add(Member);
			}
		}
	}

	for (auto It = UnplacedVoiceAudio.CreateIterator(); It; ++It)
	{
		UAudioComponent* Audio = It->Value;
		if (Unplaced.Contains(It->Key) && IsValid(Audio) && Audio->IsPlaying())
		{
			continue;
		}
		if (IsValid(Audio))
		{
			Audio->Stop();
			Audio->DestroyComponent();
		}
		It.RemoveCurrent();
	}
	ReleaseUnusedVoiceBuses(Members);

	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	for (const FString& Member : Unplaced)
	{
		if (UnplacedVoiceAudio.Contains(Member))
		{
			continue;
		}
		UAudioBus* Bus = EnsureVoiceStream(Member);
		UAudioComponent* Audio = Bus && World
			? UGameplayStatics::CreateSound2D(World, LoadedVoiceSound, 1.0f, 1.0f, 0.0f, nullptr, /*bPersistAcrossLevelTransition*/ true, /*bAutoDestroy*/ false)
			: nullptr;
		if (!Audio)
		{
			continue;
		}
		// Nowhere to place it: heard as it is, whatever the sound's own attenuation says.
		Audio->bOverrideAttenuation = true;
		Audio->AttenuationOverrides.bAttenuate = false;
		Audio->AttenuationOverrides.bSpatialize = false;
		Audio->SetObjectParameter(GetVoiceBusParameterName(), Bus);
		Audio->Play();
		UnplacedVoiceAudio.Add(Member, Audio);
	}
}

void UEEOSVoiceSubsystem::StopUnplacedVoices()
{
	for (const TPair<FString, TObjectPtr<UAudioComponent>>& Voice : UnplacedVoiceAudio)
	{
		if (IsValid(Voice.Value))
		{
			Voice.Value->Stop();
			Voice.Value->DestroyComponent();
		}
	}
	UnplacedVoiceAudio.Empty();
}

void UEEOSVoiceSubsystem::ReleaseUnusedVoiceBuses(const TSet<FString>& Members)
{
	for (auto It = VoiceBuses.CreateIterator(); It; ++It)
	{
		if (Members.Contains(It->Key) || VoiceBusClaims.Contains(It->Key))
		{
			continue;
		}
		if (ReceiveRouter)
		{
			ReceiveRouter->RemoveStream(It->Key);
		}
		// The mixer's side of it ends when the bus is collected (UAudioBus::BeginDestroy).
		It.RemoveCurrent();
	}
}
