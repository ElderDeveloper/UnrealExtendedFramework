// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EEOSP2PSubsystem.h"
#include "Shared/EEOSNativeOperation.h"
#include "Misc/ConfigCacheIni.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "OnlineSubsystem.h"
#include "Shared/EEOSSettings.h"
#include "Async/EFCallContext.h"
#include "UnrealExtendedEOS.h"
#include "IEOSSDKManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/PendingNetGame.h"
#include "Engine/World.h"

#include "eos_p2p.h"
#include "eos_p2p_types.h"
#include "eos_connect.h"
#include "eos_sdk.h"

/**
 * Heap context passed as ClientData to the persistent EOS P2P notifications.
 * The EOS platform outlives this subsystem, so the callbacks must resolve a weak
 * pointer instead of dereferencing a raw 'this'.
 */
struct FEEOSP2PNotifyContext
{
	TWeakObjectPtr<UEEOSP2PSubsystem> Self;
	FEEOSRequestContext Ownership;
};

namespace EEOSP2P
{
	/** The one socket of this service. The engine's are named after their net drivers, such as GameNetDriver. */
	static const char* const SocketName = "ExtendedEOS";

	static EOS_P2P_SocketId MakeSocketId()
	{
		EOS_P2P_SocketId SocketId = {};
		SocketId.ApiVersion = EOS_P2P_SOCKETID_API_LATEST;
		FCStringAnsi::Strncpy(SocketId.SocketName, SocketName, EOS_P2P_SOCKETID_SOCKETNAME_SIZE);
		return SocketId;
	}

	/** Whether a caller who names a socket means this service's. Empty does. */
	static bool IsOwnSocket(const FString& Name)
	{
		return Name.IsEmpty() || Name.Equals(ANSI_TO_TCHAR(SocketName), ESearchCase::CaseSensitive);
	}
}

/** Parse the DefaultRelayMode settings string ("NoRelays" | "AllowRelays" | "ForceRelays", case-insensitive).
 *  Unknown values warn and fall back to AllowRelays. */
static EEOSRelayControl UEEOSP2PSubsystem_ParseRelayMode(const FString& RelayModeString)
{
	if (RelayModeString.Equals(TEXT("NoRelays"), ESearchCase::IgnoreCase))
	{
		return EEOSRelayControl::NoRelays;
	}
	if (RelayModeString.Equals(TEXT("AllowRelays"), ESearchCase::IgnoreCase))
	{
		return EEOSRelayControl::AllowRelays;
	}
	if (RelayModeString.Equals(TEXT("ForceRelays"), ESearchCase::IgnoreCase))
	{
		return EEOSRelayControl::ForceRelays;
	}

	UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem: Unknown DefaultRelayMode '%s' in Extended EOS settings — falling back to AllowRelays"), *FEEOSNativeOperationLease::SafeField(RelayModeString));
	return EEOSRelayControl::AllowRelays;
}

void UEEOSP2PSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	static TSet<FName> ReportedConfiguration;
	bool bLegacyP2P = false;
	const FName Instance = GetOwningEOSInstanceName();
	if (!ReportedConfiguration.Contains(Instance) && GConfig && (GConfig->GetBool(TEXT("/Script/OnlineSubsystemEOS.NetDriverEOS"), TEXT("bIsUsingP2PSockets"), bLegacyP2P, GEngineIni)
		|| GConfig->GetBool(TEXT("/Script/SocketSubsystemEOS.NetDriverEOSBase"), TEXT("bIsUsingP2PSockets"), bLegacyP2P, GEngineIni)))
	{
		ReportedConfiguration.Add(Instance);
		UE_LOG(LogExtendedEOS, Log, TEXT("EOSP2PConfig Instance=%s DeprecatedKey=bIsUsingP2PSockets ConfiguredValue=%d Policy=ProjectOwned NoSettingsChanged=1"), *FEEOSNativeOperationLease::SafeField(Instance.ToString()), bLegacyP2P);
	}

	const UEEOSSettings* Settings = GetEOSSettings();
	const EEOSRelayControl DefaultRelayMode = UEEOSP2PSubsystem_ParseRelayMode(Settings->DefaultRelayMode);
	if (DefaultRelayMode != EEOSRelayControl::AllowRelays)
	{
		WantedRelayMode = DefaultRelayMode;
		StartTicker();
	}

	if (!Settings->bEnableP2P)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: P2P is disabled in settings"));
		return;
	}

	FindNetDrivers();
	StartTicker();
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Initialization deferred until the EOS platform and Connect login are ready"));
}

void UEEOSP2PSubsystem::StartTicker()
{
	// Every P2P SDK call and notification registration requires the local user's Product
	// User ID, but Connect login happens after subsystem Initialize. The ticker therefore
	// drives lazy initialization: each tick it retries TryLazyInitNotifications() until the
	// EOS platform handle and a logged-in Connect user are both available (this also covers
	// the platform handle itself not being ready yet), then drains incoming packets.
	// Without Enable P2P it only waits for a platform that has to get the relay mode.
	if (!ReceiveTickerHandle.IsValid() && !IsEOSShuttingDown())
	{
		ReceiveTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &UEEOSP2PSubsystem::PollIncomingPackets), GetEOSSettings()->bEnableP2P ? 0.0f : 0.25f);
	}
}

void UEEOSP2PSubsystem::Deinitialize()
{
	BeginEOSShutdown();
	// Stop the ticker first — this also stops lazy-init retries if init never completed
	if (ReceiveTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ReceiveTickerHandle);
		ReceiveTickerHandle.Reset();
	}

	// Close open connections while the notifications are still registered. Peers whose close
	// succeeds are removed from ConnectedPeers here; any close that fails leaves the peer in
	// the list and TeardownNotifications synthesizes its close event below.
	CloseAllConnections();

	// Remove notification callbacks against the platform they were registered on and free (or
	// intentionally leak) the notify context — see TeardownNotifications for the full contract.
	TeardownNotifications(TEXT("Shutdown"));

	ConnectedPeers.Empty();
	Super::Deinitialize();
}

// ── Channels ─────────────────────────────────────────────────────────────────

void UEEOSP2PSubsystem::FindNetDrivers()
{
	bHasEOSNetDriver = false;
	NetDriverNameChannels.Reset();
	if (!GEngine) return;
	for (const FNetDriverDefinition& Definition : GEngine->NetDriverDefinitions)
	{
		if (Definition.DriverClassName.ToString().Contains(TEXT("EOS")))
		{
			bHasEOSNetDriver = true;
			NetDriverNameChannels.AddUnique(static_cast<uint8>(GetTypeHash(Definition.DefName.ToString())));
		}
	}
}

bool UEEOSP2PSubsystem::IsNetDriverChannel(uint8 Channel) const
{
	// FSocketEOS receives on a channel that follows from the net driver's name (newer engines) or from the port of
	// the match (older ones, UE 5.6 among them). Both are left alone on every version.
	if (!bHasEOSNetDriver) return false;
	if (NetDriverNameChannels.Contains(Channel) || Channel == static_cast<uint8>(FURL::UrlConfig.DefaultPort)) return true;

	const FWorldContext* Context = GetGameInstance() ? GetGameInstance()->GetWorldContext() : nullptr;
	const UWorld* World = Context ? Context->World() : nullptr;
	const UPendingNetGame* Pending = Context ? Context->PendingNetGame : nullptr;
	return (World && Channel == static_cast<uint8>(World->URL.Port)) || (Pending && Channel == static_cast<uint8>(Pending->URL.Port));
}

int32 UEEOSP2PSubsystem::GetNumChannels() const
{
	// EOS numbers them with a byte.
	return FMath::Clamp(GetEOSSettings()->P2PChannels, 1, 256);
}

bool UEEOSP2PSubsystem::IsServiceChannel(int32 Channel) const
{
	return Channel >= 0 && Channel < GetNumChannels() && !IsNetDriverChannel(static_cast<uint8>(Channel));
}

// ── Lazy Initialization ──────────────────────────────────────────────────────

bool UEEOSP2PSubsystem::IsPlatformStillActive(EOS_HPlatform PlatformHandle)
{
	if (!PlatformHandle)
	{
		return false;
	}

	if (IEOSSDKManager* SDKManager = IEOSSDKManager::Get())
	{
		for (const IEOSPlatformHandlePtr& Active : SDKManager->GetActivePlatforms())
		{
			if (Active.IsValid() && static_cast<EOS_HPlatform>(*Active) == PlatformHandle)
			{
				return true;
			}
		}
	}
	return false;
}

EOS_ProductUserId UEEOSP2PSubsystem::GetLocalProductUserId(EOS_HPlatform PlatformHandle) const
{
	if (!PlatformHandle) return nullptr;
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const auto Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const auto Local = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
	if (!Local.IsValid() || !Local->IsValid() || Identity->GetLoginStatus(0) != ELoginStatus::LoggedIn) return nullptr;
	const FString Puid = UEEOSBlueprintLibrary::ExtractProductUserId(Local->ToString());
	EOS_ProductUserId User = Puid.IsEmpty() ? nullptr : EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*Puid));
	EOS_HConnect Connect = EOS_Platform_GetConnectInterface(PlatformHandle);
	return User && EOS_ProductUserId_IsValid(User) && Connect && EOS_Connect_GetLoginStatus(Connect, User) == EOS_ELoginStatus::EOS_LS_LoggedIn ? User : nullptr;
}

void UEEOSP2PSubsystem::TeardownNotifications(const FString& CloseReason)
{
	if (!bNotificationsInitialized)
	{
		return;
	}

	// Remove the notifications from the platform they were REGISTERED on. GetPlatformHandle()
	// resolves the current owning instance — under platform churn / multi-instance PIE
	// that can be a different platform, where the RemoveNotify calls would silently no-op
	// while the original platform keeps calling into the (about to be freed) notify context.
	bool bNotificationsRemoved = false;
	if (NotifyContext && NotifyContext->Ownership.Platform.IsValid())
	{
		EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(RegisteredPlatform);
		if (P2PHandle)
		{
			if (ConnectionRequestNotifId != EOS_INVALID_NOTIFICATIONID)
			{
				EOS_P2P_RemoveNotifyPeerConnectionRequest(P2PHandle, ConnectionRequestNotifId);
			}
			if (ConnectionClosedNotifId != EOS_INVALID_NOTIFICATIONID)
			{
				EOS_P2P_RemoveNotifyPeerConnectionClosed(P2PHandle, ConnectionClosedNotifId);
			}
			if (ConnectionEstablishedNotifId != EOS_INVALID_NOTIFICATIONID)
			{
				EOS_P2P_RemoveNotifyPeerConnectionEstablished(P2PHandle, ConnectionEstablishedNotifId);
			}
			bNotificationsRemoved = true;
		}
	}

	ConnectionRequestNotifId = 0;
	ConnectionClosedNotifId = 0;
	ConnectionEstablishedNotifId = 0;

	// Free the notify context only if removal actually ran against the registration platform.
	// If the registration platform is gone (or its P2P interface unreachable), intentionally
	// leak the context: the platform may still hold callbacks referencing it, and the weak
	// pointer inside keeps any late callback safe. A re-init allocates a fresh context.
	if (NotifyContext)
	{
		if (bNotificationsRemoved)
		{
			delete NotifyContext;
		}
		else
		{
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Registration platform no longer reachable — leaking the notify context intentionally (weak-pointer safe)"));
		}
		NotifyContext = nullptr;
	}

	// The tracked connections died with the registered identity/platform, and the SDK's
	// PeerConnectionClosed notification can no longer deliver their close events (it was
	// bound to the old PUID / just removed). Synthesize exactly one close per tracked peer
	// so listeners see a consistent lifecycle. Iterate a moved copy: a listener may call
	// back into this subsystem (e.g. CloseConnection) and mutate the arrays.
	TArray<FString> ClosedPeers = MoveTemp(ConnectedPeers);
	ConnectedPeers.Reset();
	for (const FString& PeerId : ClosedPeers)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Connection to %s ended with the local identity — %s"), *FEEOSNativeOperationLease::SafeField(PeerId), *FEEOSNativeOperationLease::SafeField(CloseReason));
		OnConnectionClosed.Broadcast(PeerId, CloseReason);
	}

	RegisteredLocalUserId = nullptr;
	RegisteredPlatform = nullptr;
	bNotificationsInitialized = false;
}

bool UEEOSP2PSubsystem::TryLazyInitNotifications()
{
	if (bNotificationsInitialized)
	{
		return true;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		return false; // Platform not up yet — retry next tick
	}

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(PlatformHandle);
	if (!P2PHandle)
	{
		return false;
	}

	EOS_ProductUserId LocalUserId = GetLocalProductUserId(PlatformHandle);
	if (!LocalUserId)
	{
		return false; // No Connect user logged in yet — retry next tick
	}

	// Shared heap context with a weak self pointer for all persistent notifications
	NotifyContext = new FEEOSP2PNotifyContext{this, CaptureEOSContext()};

	// Only connections on the service's own socket. The others belong to the game's net driver.
	const EOS_P2P_SocketId ServiceSocket = EEOSP2P::MakeSocketId();

	// Register connection request notification so incoming connections trigger OnConnectionRequest
	EOS_P2P_AddNotifyPeerConnectionRequestOptions RequestOptions = {};
	RequestOptions.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONREQUEST_API_LATEST;
	RequestOptions.LocalUserId = LocalUserId;
	RequestOptions.SocketId = &ServiceSocket;

	ConnectionRequestNotifId = EOS_P2P_AddNotifyPeerConnectionRequest(P2PHandle, &RequestOptions, NotifyContext,
		[](const EOS_P2P_OnIncomingConnectionRequestInfo* Data)
		{
			const FEEOSP2PNotifyContext* Ctx = static_cast<const FEEOSP2PNotifyContext*>(Data->ClientData);
			UEEOSP2PSubsystem* Self = Ctx ? Ctx->Self.Get() : nullptr;
			if (!Self || !Self->IsEOSContextCurrent(Ctx->Ownership)) return;

			char RemoteUserIdStr[EOS_PRODUCTUSERID_MAX_LENGTH + 1];
			int32_t BufferLen = sizeof(RemoteUserIdStr);
			if (EOS_ProductUserId_ToString(Data->RemoteUserId, RemoteUserIdStr, &BufferLen) == EOS_EResult::EOS_Success)
			{
				FString RemoteId = ANSI_TO_TCHAR(RemoteUserIdStr);
				FString SocketName = Data->SocketId ? ANSI_TO_TCHAR(Data->SocketId->SocketName) : FString();
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Incoming connection request from %s on socket '%s'"), *FEEOSNativeOperationLease::SafeField(RemoteId), *FEEOSNativeOperationLease::SafeField(SocketName));
				// Carry the requesting socket name through so AcceptConnection can accept on it
				Self->OnConnectionRequest.Broadcast(RemoteId, SocketName);
			}
		});

	// Register connection closed notification
	EOS_P2P_AddNotifyPeerConnectionClosedOptions ClosedOptions = {};
	ClosedOptions.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONCLOSED_API_LATEST;
	ClosedOptions.LocalUserId = LocalUserId;
	ClosedOptions.SocketId = &ServiceSocket;

	ConnectionClosedNotifId = EOS_P2P_AddNotifyPeerConnectionClosed(P2PHandle, &ClosedOptions, NotifyContext,
		[](const EOS_P2P_OnRemoteConnectionClosedInfo* Data)
		{
			const FEEOSP2PNotifyContext* Ctx = static_cast<const FEEOSP2PNotifyContext*>(Data->ClientData);
			UEEOSP2PSubsystem* Self = Ctx ? Ctx->Self.Get() : nullptr;
			if (!Self || !Self->IsEOSContextCurrent(Ctx->Ownership)) return;

			char RemoteUserIdStr[EOS_PRODUCTUSERID_MAX_LENGTH + 1];
			int32_t BufferLen = sizeof(RemoteUserIdStr);
			if (EOS_ProductUserId_ToString(Data->RemoteUserId, RemoteUserIdStr, &BufferLen) == EOS_EResult::EOS_Success)
			{
				FString RemoteId = ANSI_TO_TCHAR(RemoteUserIdStr);
				Self->ConnectedPeers.Remove(RemoteId);

				FString ReasonStr = TEXT("Unknown");
				switch (Data->Reason)
				{
				case EOS_EConnectionClosedReason::EOS_CCR_ClosedByLocalUser: ReasonStr = TEXT("ClosedByLocalUser"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_ClosedByPeer: ReasonStr = TEXT("ClosedByPeer"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_TimedOut: ReasonStr = TEXT("TimedOut"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_TooManyConnections: ReasonStr = TEXT("TooManyConnections"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_InvalidMessage: ReasonStr = TEXT("InvalidMessage"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_InvalidData: ReasonStr = TEXT("InvalidData"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_ConnectionFailed: ReasonStr = TEXT("ConnectionFailed"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_ConnectionClosed: ReasonStr = TEXT("ConnectionClosed"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_NegotiationFailed: ReasonStr = TEXT("NegotiationFailed"); break;
				case EOS_EConnectionClosedReason::EOS_CCR_UnexpectedError: ReasonStr = TEXT("UnexpectedError"); break;
				default: break;
				}

				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Connection closed from %s — %s"), *FEEOSNativeOperationLease::SafeField(RemoteId), *FEEOSNativeOperationLease::SafeField(ReasonStr));
				// This notification is the single source of OnConnectionClosed broadcasts —
				// CloseConnection deliberately does not broadcast locally.
				Self->OnConnectionClosed.Broadcast(RemoteId, ReasonStr);
			}
		});

	// Register connection established notification
	EOS_P2P_AddNotifyPeerConnectionEstablishedOptions EstOptions = {};
	EstOptions.ApiVersion = EOS_P2P_ADDNOTIFYPEERCONNECTIONESTABLISHED_API_LATEST;
	EstOptions.LocalUserId = LocalUserId;
	EstOptions.SocketId = &ServiceSocket;

	ConnectionEstablishedNotifId = EOS_P2P_AddNotifyPeerConnectionEstablished(P2PHandle, &EstOptions, NotifyContext,
		[](const EOS_P2P_OnPeerConnectionEstablishedInfo* Data)
		{
			const FEEOSP2PNotifyContext* Ctx = static_cast<const FEEOSP2PNotifyContext*>(Data->ClientData);
			UEEOSP2PSubsystem* Self = Ctx ? Ctx->Self.Get() : nullptr;
			if (!Self || !Self->IsEOSContextCurrent(Ctx->Ownership)) return;

			char RemoteUserIdStr[EOS_PRODUCTUSERID_MAX_LENGTH + 1];
			int32_t BufferLen = sizeof(RemoteUserIdStr);
			if (EOS_ProductUserId_ToString(Data->RemoteUserId, RemoteUserIdStr, &BufferLen) == EOS_EResult::EOS_Success)
			{
				FString RemoteId = ANSI_TO_TCHAR(RemoteUserIdStr);
				FString SocketName = Data->SocketId ? ANSI_TO_TCHAR(Data->SocketId->SocketName) : FString();

				Self->ConnectedPeers.AddUnique(RemoteId);
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Connection established with %s on socket '%s'"), *FEEOSNativeOperationLease::SafeField(RemoteId), *FEEOSNativeOperationLease::SafeField(SocketName));
				Self->OnConnectionEstablished.Broadcast(RemoteId, SocketName);
			}
		});

	// Pin the identity and platform this registration is bound to: the notifications are
	// per-local-user filtered SDK-side, and removal must target this exact platform later.
	RegisteredLocalUserId = LocalUserId;
	RegisteredPlatform = PlatformHandle;

	for (int32 Channel = 0; Channel < GetNumChannels(); ++Channel)
	{
		if (IsNetDriverChannel(static_cast<uint8>(Channel)))
		{
			UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem: The game's EOS net driver receives on P2P channel %d, so this service does without it"), Channel);
		}
	}

	bNotificationsInitialized = true;
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Lazy initialization complete — P2P notifications registered for the local Connect user"));
	return true;
}

// ── Receive Polling ──────────────────────────────────────────────────────────

bool UEEOSP2PSubsystem::PollIncomingPackets(float DeltaTime)
{
	ApplyRelayMode();
	if (!GetEOSSettings()->bEnableP2P)
	{
		return true;
	}

	// While registered, verify the registration is still current BEFORE anything else:
	// the SDK notifications are bound to (RegisteredPlatform, RegisteredLocalUserId).
	if (bNotificationsInitialized)
	{
		if (!IsPlatformStillActive(RegisteredPlatform))
		{
			// The platform we registered on is gone (churn / PIE instance shutdown). Removal is
			// impossible — TeardownNotifications takes the intentional-leak path for the context.
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Registration platform disappeared — tearing down P2P state and re-initializing"));
			TeardownNotifications(TEXT("PlatformLost"));
		}
		else if (!NotifyContext || !IsEOSContextCurrent(NotifyContext->Ownership) || GetLocalProductUserId(RegisteredPlatform) != RegisteredLocalUserId)
		{
			// The Connect identity changed under us: logout (now nullptr) or a re-login as a
			// different user (device-id transfer / account switch). The per-user-filtered
			// notifications and every tracked connection belong to the OLD identity — tear it
			// all down. If a user is logged in, lazy init below re-registers with the new PUID
			// this same tick; on plain logout it idles until the next login.
			UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: Local Connect identity changed — re-binding P2P notifications"));
			TeardownNotifications(TEXT("LocalUserChanged"));
		}
	}

	// Retry lazy init until the platform and a logged-in Connect user are available
	// (also re-registers right after a teardown above)
	if (!TryLazyInitNotifications())
	{
		return true; // Keep ticking
	}

	// A listener can end the registration, for example by logging the player out.
	for (int32 Channel = 0; Channel < GetNumChannels() && bNotificationsInitialized; ++Channel)
	{
		if (IsServiceChannel(Channel))
		{
			ReceivePackets(static_cast<uint8>(Channel));
		}
	}

	return true; // Keep ticking
}

void UEEOSP2PSubsystem::ReceivePackets(uint8 Channel)
{
	// Receive on the platform/identity the notifications are registered with — never the
	// current GetPlatformHandle(), which may point at a different platform instance. The
	// platform is held, because a listener can also end the game.
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = NotifyContext->Ownership.Platform;
	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(RegisteredPlatform);
	if (!P2PHandle) return;

	const EOS_ProductUserId LocalUserId = RegisteredLocalUserId;

	// Drain all available packets in this frame
	while (bNotificationsInitialized && RegisteredLocalUserId == LocalUserId)
	{
		// Check if there is a packet to receive
		EOS_P2P_GetNextReceivedPacketSizeOptions SizeOptions = {};
		SizeOptions.ApiVersion = EOS_P2P_GETNEXTRECEIVEDPACKETSIZE_API_LATEST;
		SizeOptions.LocalUserId = LocalUserId;
		SizeOptions.RequestedChannel = &Channel;

		uint32_t PacketSize = 0;
		EOS_EResult SizeResult = EOS_P2P_GetNextReceivedPacketSize(P2PHandle, &SizeOptions, &PacketSize);
		if (SizeResult != EOS_EResult::EOS_Success)
		{
			break; // No more packets
		}

		// Receive the packet
		EOS_P2P_ReceivePacketOptions RecvOptions = {};
		RecvOptions.ApiVersion = EOS_P2P_RECEIVEPACKET_API_LATEST;
		RecvOptions.LocalUserId = LocalUserId;
		RecvOptions.MaxDataSizeBytes = PacketSize;
		RecvOptions.RequestedChannel = &Channel;

		// An empty packet has to be taken out as well. Left where it is, it would hold up the ones behind it.
		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(FMath::Max(PacketSize, 1u));

		EOS_ProductUserId OutPeerId = nullptr;
		EOS_P2P_SocketId OutSocketId = {};
		uint8_t OutChannel = 0;
		uint32_t OutBytesWritten = 0;

		EOS_EResult RecvResult = EOS_P2P_ReceivePacket(P2PHandle, &RecvOptions,
			&OutPeerId, &OutSocketId, &OutChannel, Buffer.GetData(), &OutBytesWritten);

		if (RecvResult != EOS_EResult::EOS_Success)
		{
			break;
		}
		if (FCStringAnsi::Strcmp(OutSocketId.SocketName, EEOSP2P::SocketName) != 0)
		{
			// Somebody else's packet on one of this service's channels: what is in it, only they know.
			FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("ReceivePacket"), TEXT("ForeignSocket"));
		}
		else if (OutBytesWritten > 0)
		{
			Buffer.SetNum(OutBytesWritten);

			// Convert sender ID to string
			char PeerIdStr[EOS_PRODUCTUSERID_MAX_LENGTH + 1];
			int32_t PeerIdLen = sizeof(PeerIdStr);
			FString RemoteId;
			if (EOS_ProductUserId_ToString(OutPeerId, PeerIdStr, &PeerIdLen) == EOS_EResult::EOS_Success)
			{
				RemoteId = ANSI_TO_TCHAR(PeerIdStr);
			}

			OnPacketReceived.Broadcast(RemoteId, static_cast<int32>(OutChannel), Buffer);
		}
	}
}

// ── Sending ──────────────────────────────────────────────────────────────────

bool UEEOSP2PSubsystem::SendPacket(const FString& RemoteUserId, const TArray<uint8>& Data, int32 Channel, EEOSPacketReliability Reliability)
{
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("SendPacket"));
		return false;
	}

	if (Data.Num() > EOS_P2P_MAX_PACKET_SIZE)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SendPacket — Payload of %d bytes exceeds EOS_P2P_MAX_PACKET_SIZE (%d)"), Data.Num(), EOS_P2P_MAX_PACKET_SIZE);
		return false;
	}

	if (!IsServiceChannel(Channel))
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SendPacket — Channel %d is not one of this service's: 0 to %d (P2P Channels in the project settings), without the one the game's EOS net driver receives on"),
			Channel, GetNumChannels() - 1);
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("SendPacket"), TEXT("CapabilityUnavailable"));
		return false;
	}

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(PlatformHandle);
	if (!P2PHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("SendPacket"), TEXT("CapabilityUnavailable"));
		return false;
	}

	EOS_ProductUserId LocalPUID = GetLocalProductUserId(PlatformHandle);
	if (!LocalPUID)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SendPacket — No logged-in Connect user; cannot send"));
		return false;
	}

	EOS_ProductUserId RemotePUID = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*RemoteUserId));
	if (!EOS_ProductUserId_IsValid(RemotePUID))
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SendPacket — Invalid remote user ID: %s"), *FEEOSNativeOperationLease::SafeField(RemoteUserId));
		return false;
	}

	const EOS_P2P_SocketId SocketId = EEOSP2P::MakeSocketId();

	// Map reliability
	EOS_EPacketReliability EosReliability;
	switch (Reliability)
	{
	case EEOSPacketReliability::UnreliableUnordered: EosReliability = EOS_EPacketReliability::EOS_PR_UnreliableUnordered; break;
	case EEOSPacketReliability::ReliableUnordered:   EosReliability = EOS_EPacketReliability::EOS_PR_ReliableUnordered; break;
	case EEOSPacketReliability::UnreliableOrdered:   // EOS SDK does not support UnreliableOrdered — fall through to ReliableOrdered
	case EEOSPacketReliability::ReliableOrdered:
	default:                                        EosReliability = EOS_EPacketReliability::EOS_PR_ReliableOrdered; break;
	}

	EOS_P2P_SendPacketOptions Options = {};
	Options.ApiVersion = EOS_P2P_SENDPACKET_API_LATEST;
	Options.LocalUserId = LocalPUID;
	Options.RemoteUserId = RemotePUID;
	Options.SocketId = &SocketId;
	Options.Channel = static_cast<uint8>(Channel);
	Options.DataLengthBytes = Data.Num();
	Options.Data = Data.GetData();
	Options.bAllowDelayedDelivery = EOS_TRUE;
	Options.Reliability = EosReliability;
	Options.bDisableAutoAcceptConnection = EOS_FALSE;

	EOS_EResult Result = EOS_P2P_SendPacket(P2PHandle, &Options);
	if (Result != EOS_EResult::EOS_Success)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SendPacket — Failed to send %d bytes to %s: %s"),
			Data.Num(), *FEEOSNativeOperationLease::SafeField(RemoteUserId), ANSI_TO_TCHAR(EOS_EResult_ToString(Result)));
		return false;
	}

	return true;
}

bool UEEOSP2PSubsystem::SendStringPacket(const FString& RemoteUserId, const FString& Message, int32 Channel, EEOSPacketReliability Reliability)
{
	TArray<uint8> Data;
	FTCHARToUTF8 Converter(*Message);
	Data.Append(reinterpret_cast<const uint8*>(Converter.Get()), Converter.Length());
	return SendPacket(RemoteUserId, Data, Channel, Reliability);
}

void UEEOSP2PSubsystem::BroadcastPacket(const TArray<uint8>& Data, int32 Channel, EEOSPacketReliability Reliability)
{
	for (const FString& PeerId : ConnectedPeers)
	{
		SendPacket(PeerId, Data, Channel, Reliability);
	}
}

// ── Connection Management ────────────────────────────────────────────────────

bool UEEOSP2PSubsystem::AcceptConnection(const FString& RemoteUserId, const FString& SocketName)
{
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("AcceptConnection"));
		return false;
	}

	if (!EEOSP2P::IsOwnSocket(SocketName))
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::AcceptConnection — Socket '%s' is not this service's"), *FEEOSNativeOperationLease::SafeField(SocketName));
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("AcceptConnection"), TEXT("CapabilityUnavailable"));
		return false;
	}

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(PlatformHandle);
	if (!P2PHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("AcceptConnection"), TEXT("CapabilityUnavailable"));
		return false;
	}

	EOS_ProductUserId LocalPUID = GetLocalProductUserId(PlatformHandle);
	if (!LocalPUID)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::AcceptConnection — No logged-in Connect user; cannot accept"));
		return false;
	}

	EOS_ProductUserId RemotePUID = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*RemoteUserId));
	if (!EOS_ProductUserId_IsValid(RemotePUID))
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::AcceptConnection — Invalid remote user ID: %s"), *FEEOSNativeOperationLease::SafeField(RemoteUserId));
		return false;
	}

	const EOS_P2P_SocketId SocketId = EEOSP2P::MakeSocketId();

	EOS_P2P_AcceptConnectionOptions Options = {};
	Options.ApiVersion = EOS_P2P_ACCEPTCONNECTION_API_LATEST;
	Options.LocalUserId = LocalPUID;
	Options.RemoteUserId = RemotePUID;
	Options.SocketId = &SocketId;

	EOS_EResult Result = EOS_P2P_AcceptConnection(P2PHandle, &Options);
	if (Result == EOS_EResult::EOS_Success)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem::AcceptConnection — Accepted connection from %s"), *FEEOSNativeOperationLease::SafeField(RemoteUserId));
		// Note: OnConnectionEstablished will fire from the notification callback when the connection is actually established
		return true;
	}

	UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::AcceptConnection — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Result)));
	return false;
}

void UEEOSP2PSubsystem::CloseConnection(const FString& RemoteUserId, const FString& SocketName)
{
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("CloseConnection"));
		return;
	}

	if (!EEOSP2P::IsOwnSocket(SocketName))
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::CloseConnection — Socket '%s' is not this service's"), *FEEOSNativeOperationLease::SafeField(SocketName));
		return;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("CloseConnection"), TEXT("CapabilityUnavailable"));
		return;
	}

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(PlatformHandle);
	if (!P2PHandle)
	{
		return;
	}

	EOS_ProductUserId LocalPUID = GetLocalProductUserId(PlatformHandle);
	if (!LocalPUID)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::CloseConnection — No logged-in Connect user; cannot close"));
		return;
	}

	EOS_ProductUserId RemotePUID = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*RemoteUserId));

	const EOS_P2P_SocketId SocketId = EEOSP2P::MakeSocketId();

	EOS_P2P_CloseConnectionOptions Options = {};
	Options.ApiVersion = EOS_P2P_CLOSECONNECTION_API_LATEST;
	Options.LocalUserId = LocalPUID;
	Options.RemoteUserId = RemotePUID;
	Options.SocketId = &SocketId;

	EOS_EResult Result = EOS_P2P_CloseConnection(P2PHandle, &Options);
	if (Result == EOS_EResult::EOS_Success)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem::CloseConnection — Closed connection to %s"), *FEEOSNativeOperationLease::SafeField(RemoteUserId));
		ConnectedPeers.Remove(RemoteUserId);
		// No local OnConnectionClosed broadcast here: the PeerConnectionClosed notification
		// (EOS_CCR_ClosedByLocalUser) delivers it — exactly one close event per actual close.
	}
	else
	{
		// Nothing was closed — do not broadcast a close event
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::CloseConnection — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Result)));
	}
}

void UEEOSP2PSubsystem::CloseAllConnections()
{
	TArray<FString> PeersCopy = ConnectedPeers;
	for (const FString& PeerId : PeersCopy)
	{
		CloseConnection(PeerId);
	}
}

// ── Relay & NAT ──────────────────────────────────────────────────────────────

void UEEOSP2PSubsystem::SetRelayControl(EEOSRelayControl RelayMode)
{
	WantedRelayMode = RelayMode;
	RelayModePlatform.Reset();
	ApplyRelayMode();
	StartTicker();
}

void UEEOSP2PSubsystem::ApplyRelayMode()
{
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = GetOwningEOSPlatform();
	if (!WantedRelayMode.IsSet() || !Platform.IsValid() || RelayModePlatform.Pin() == Platform)
	{
		return;
	}
	RelayModePlatform = Platform;

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(*Platform);
	if (!P2PHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("SetRelayControl"), TEXT("CapabilityUnavailable"));
		return;
	}

	EOS_ERelayControl EosRelayMode;
	switch (WantedRelayMode.GetValue())
	{
	case EEOSRelayControl::NoRelays:    EosRelayMode = EOS_ERelayControl::EOS_RC_NoRelays; break;
	case EEOSRelayControl::ForceRelays: EosRelayMode = EOS_ERelayControl::EOS_RC_ForceRelays; break;
	case EEOSRelayControl::AllowRelays:
	default:                           EosRelayMode = EOS_ERelayControl::EOS_RC_AllowRelays; break;
	}

	// Note: EOS_P2P_SetRelayControlOptions is platform-wide — it takes no LocalUserId.
	EOS_P2P_SetRelayControlOptions Options = {};
	Options.ApiVersion = EOS_P2P_SETRELAYCONTROL_API_LATEST;
	Options.RelayControl = EosRelayMode;

	EOS_EResult Result = EOS_P2P_SetRelayControl(P2PHandle, &Options);
	if (Result == EOS_EResult::EOS_Success || Result == EOS_EResult::EOS_NoChange)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem::SetRelayControl — Set to %d"), static_cast<int32>(WantedRelayMode.GetValue()));
	}
	else
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SetRelayControl — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Result)));
	}
}

EEOSRelayControl UEEOSP2PSubsystem::GetRelayControl() const
{
	// The engine can set the mode too, so EOS is asked.
	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	EOS_HP2P P2PHandle = PlatformHandle ? EOS_Platform_GetP2PInterface(PlatformHandle) : nullptr;
	EOS_P2P_GetRelayControlOptions Options = {};
	Options.ApiVersion = EOS_P2P_GETRELAYCONTROL_API_LATEST;
	EOS_ERelayControl Mode = EOS_ERelayControl::EOS_RC_AllowRelays;
	if (P2PHandle && EOS_P2P_GetRelayControl(P2PHandle, &Options, &Mode) == EOS_EResult::EOS_Success)
	{
		switch (Mode)
		{
		case EOS_ERelayControl::EOS_RC_NoRelays:    return EEOSRelayControl::NoRelays;
		case EOS_ERelayControl::EOS_RC_ForceRelays: return EEOSRelayControl::ForceRelays;
		default:                                    return EEOSRelayControl::AllowRelays;
		}
	}
	return WantedRelayMode.Get(EEOSRelayControl::AllowRelays);
}

bool UEEOSP2PSubsystem::QueryNATType()
{
	// Failure-to-start paths return false WITHOUT broadcasting: OnNATTypeQueried is a shared
	// multicast, and a rejection broadcast would be indistinguishable from (or misreported as)
	// a legitimately started query's completion. The bool return carries the rejection.
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("QueryNATType"));
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		return false;
	}

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(PlatformHandle);
	if (!P2PHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("QueryNATType"), TEXT("CapabilityUnavailable"));
		return false;
	}

	// Note: EOS_P2P_QueryNATTypeOptions takes no LocalUserId — the query is platform-wide.
	EOS_P2P_QueryNATTypeOptions Options = {};
	Options.ApiVersion = EOS_P2P_QUERYNATTYPE_API_LATEST;

	// Heap context with a weak self pointer — the EOS platform outlives this subsystem,
	// so the callback must not dereference a raw 'this'
	struct FQueryNATTypeContext
	{
		TWeakObjectPtr<UEEOSP2PSubsystem> Self;
		/** EFCallContext of the caller; active again while the result is broadcast. */
		int64 CallContext = 0;
	};
	FQueryNATTypeContext* Context = new FQueryNATTypeContext{this, EFCallContext::GetActive()};

	EOS_P2P_QueryNATType(P2PHandle, &Options, Context,
		[](const EOS_P2P_OnQueryNATTypeCompleteInfo* Data)
		{
			if (!Data || !Data->ClientData || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FQueryNATTypeContext> Ctx(static_cast<FQueryNATTypeContext*>(Data->ClientData));

			// The NAT type belongs to the network, not to whoever is logged in by now.
			UEEOSP2PSubsystem* Self = Ctx->Self.Get();
			if (!Self || Self->IsEOSShuttingDown()) return;
			EFCallContext::FScope CallScope(Ctx->CallContext);

			if (Data->ResultCode == EOS_EResult::EOS_Success)
			{
				switch (Data->NATType)
				{
				case EOS_ENATType::EOS_NAT_Open:     Self->CachedNATType = EEOSNATType::Open; break;
				case EOS_ENATType::EOS_NAT_Moderate:  Self->CachedNATType = EEOSNATType::Moderate; break;
				case EOS_ENATType::EOS_NAT_Strict:    Self->CachedNATType = EEOSNATType::Strict; break;
				default:                              Self->CachedNATType = EEOSNATType::Unknown; break;
				}
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem: NAT type = %d"), static_cast<int32>(Self->CachedNATType));
			}
			else
			{
				Self->CachedNATType = EEOSNATType::Unknown;
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::QueryNATType — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			}

			Self->OnNATTypeQueried.Broadcast(Self->CachedNATType);
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem::QueryNATType — Querying NAT type..."));
	return true;
}

void UEEOSP2PSubsystem::SetPortRange(int32 Port, int32 MaxAdditionalPorts)
{
	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle) return;

	EOS_HP2P P2PHandle = EOS_Platform_GetP2PInterface(PlatformHandle);
	if (!P2PHandle) return;

	EOS_P2P_SetPortRangeOptions Options = {};
	Options.ApiVersion = EOS_P2P_SETPORTRANGE_API_LATEST;
	Options.Port = static_cast<uint16>(Port);
	Options.MaxAdditionalPortsToTry = static_cast<uint16>(MaxAdditionalPorts);

	EOS_EResult Result = EOS_P2P_SetPortRange(P2PHandle, &Options);
	if (Result == EOS_EResult::EOS_Success)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSP2PSubsystem::SetPortRange — Port=%d, MaxAdditional=%d"), Port, MaxAdditionalPorts);
	}
	else
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSP2PSubsystem::SetPortRange — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Result)));
	}
}

// ── Queries ──────────────────────────────────────────────────────────────────

EEOSNATType UEEOSP2PSubsystem::GetNATType() const
{
	return CachedNATType;
}

TArray<FString> UEEOSP2PSubsystem::GetConnectedPeers() const
{
	return ConnectedPeers;
}

bool UEEOSP2PSubsystem::IsConnectedToPeer(const FString& RemoteUserId) const
{
	return ConnectedPeers.Contains(RemoteUserId);
}

int32 UEEOSP2PSubsystem::GetConnectionCount() const
{
	return ConnectedPeers.Num();
}
