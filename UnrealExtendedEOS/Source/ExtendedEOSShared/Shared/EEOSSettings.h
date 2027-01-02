// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Settings/EFDeveloperSettings.h"
#include "EEOSTypes.h"
#include "EEOSSettings.generated.h"

class USoundBase;

/**
 * Developer settings for Epic Online Services configuration.
 * These settings appear in Project Settings → Extended Framework → Extended EOS.
 *
 * The credentials (product, sandbox, deployment, client and encryption key) are not here. The engine reads them from
 * Project Settings → Plugins → Online Subsystem EOS, and this plugin uses the EOS platform that the engine creates with them.
 */
UCLASS(config=Game, defaultconfig, meta=(DisplayName="Extended EOS"))
class EXTENDEDEOSSHARED_API UEEOSSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:

	UEEOSSettings();

	virtual void PostInitProperties() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	// ── Auth Settings ────────────────────────────────────────────────────────

	/** Default login type to use when calling Login without specifying a type */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Auth",
		meta = (DisplayName = "Default Login Type"))
	EEOSLoginType DefaultLoginType = EEOSLoginType::AccountPortal;

	/** If true, call LoginWithDefaults when the game starts */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Auth",
		meta = (DisplayName = "Auto Login on Start"))
	bool bAutoLoginOnStart = false;

	/**
	 * If true, a login through an engine setup without bUseEOSConnect is followed by a Connect login. Without Auto
	 * Login on Start, the game starts with ConnectLoginWithDefaults instead, which reaches only some of the services
	 * (see UEEOSAuthSubsystem).
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Auth",
		meta = (DisplayName = "Auto Connect Login on Start"))
	bool bAutoConnectLoginOnStart = false;

	/**
	 * What ConnectLoginWithDefaults signs in with: a Device ID for guests, the signed-in Epic account, or the platform
	 * the game runs on. Any other type needs a token from the game (ConnectLogin). On Steam and consoles use
	 * LoginWithDefaults, the engine's login, which reaches every service.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Auth",
		meta = (DisplayName = "Default Connect Login Type"))
	EEOSConnectLoginType DefaultConnectLoginType = EEOSConnectLoginType::DeviceId;

	/** If true, automatically create a new ProductUser when Connect login returns EOS_InvalidUser (first-time player) */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Auth",
		meta = (DisplayName = "Auto Create Product User"))
	bool bAutoCreateProductUser = true;


	// ── Session Settings ─────────────────────────────────────────────────────

	/**
	 * Default for UEEOSSessionSubsystem::CreateSession's bShouldAdvertise — false creates
	 * sessions that are not returned by any search (invite/presence joins only).
	 * CreateSessionAdvanced is unaffected: it carries its own explicit
	 * FEEOSSessionSettings::bShouldAdvertise.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Sessions",
		meta = (DisplayName = "Public Sessions by Default"))
	bool bPublicSessionsByDefault = true;

	/**
	 * Route UEEOSSessionSubsystem and matchmaking onto the EOS lobby backend instead of the sessions backend.
	 * Applied consistently to all three halves of the flow — CreateSession sets
	 * bUseLobbiesIfAvailable, FindSessions/FindSessionsFiltered add the "LOBBYSEARCH" query
	 * filter, and JoinSession joins on the lobby path — because a lobby-backed session created
	 * without the matching search filter is invisible to every search.
	 *
	 * This does NOT change UEEOSLobbySubsystem (always lobbies) or CreateSessionAdvanced (uses
	 * its own explicit FEEOSSessionSettings::bUseLobbiesIfAvailable). Changing it at runtime
	 * while a session exists is not supported — the create, search and join must agree.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Sessions",
		meta = (DisplayName = "Use Lobbies by Default"))
	bool bUseLobbiesByDefault = false;

	/**
	 * Whether a lobby created by UEEOSLobbySubsystem::CreateLobby survives its owner
	 * leaving. On: EOS promotes another member to owner and the lobby stays open —
	 * for games that can hand authority to another player. Off: the lobby closes
	 * when the owner leaves, crashes or disconnects — for games where only the
	 * owner can ever hold authority (the owner's save, the owner's server).
	 * Fixed at creation; EOS cannot change it on a live lobby.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Sessions",
		meta = (DisplayName = "Allow Lobby Host Migration"))
	bool bAllowLobbyHostMigration = true;

	/** Allow explicit EOS ownership transfer. This does not move a gameplay listen server;
	 *  disable it for games without a server handoff. Independent of automatic host migration. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Lobbies")
	bool bAllowLobbyOwnerTransfer = true;

	/** Leave a non-owned lobby when game connection/travel fails in its GameInstance.
	 *  Disable for persistent social lobbies that should survive game disconnections. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Sessions")
	bool bLeaveLobbyOnConnectionFailure = true;


	// ── Voice Settings ───────────────────────────────────────────────────────

	/** Default output (speaker) volume (0.0 to 1.0) */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice",
		meta = (DisplayName = "Default Output Volume", ClampMin = 0.0, ClampMax = 1.0))
	float DefaultOutputVolume = 1.0f;

	/** Default input (microphone) volume (0.0 to 1.0) */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice",
		meta = (DisplayName = "Default Input Volume", ClampMin = 0.0, ClampMax = 1.0))
	float DefaultInputVolume = 1.0f;

	/** If true, microphone starts muted */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice",
		meta = (DisplayName = "Start Muted"))
	bool bStartMuted = false;

	/**
	 * Play other players' voices through the audio engine instead of EOS's own 2D output. EOS hands over
	 * each player's received audio separately; every player gets a mono audio bus, and their voice point
	 * (UEEOSVoiceChatComponent on their pawn) plays Voice Sound from where it stands with that bus as the
	 * Voice Bus Parameter. Distance, spatialization, effects, sound class and submix sends then all come from
	 * the sound. Needs Voice Sound: without one, EOS keeps playing voice itself.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice|Audio Engine",
		meta = (DisplayName = "Route Voice Through Audio Engine"))
	bool bRouteVoiceThroughAudioEngine = false;

	/**
	 * The sound that plays one player's voice, normally a MetaSound Source with an Audio Bus input named
	 * Voice Bus Parameter feeding an "Audio Bus Reader (1)" node. It must keep playing on its own: no
	 * One-Shot interface, and virtualization set to Play When Silent so it is not dropped out of range.
	 * A voice point's own Voice Sound overrides it.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice|Audio Engine",
		meta = (DisplayName = "Voice Sound", EditCondition = "bRouteVoiceThroughAudioEngine"))
	TSoftObjectPtr<USoundBase> VoiceSound;

	/** The Voice Sound's Audio Bus input that receives the speaking player's bus. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice|Audio Engine",
		meta = (DisplayName = "Voice Bus Parameter", EditCondition = "bRouteVoiceThroughAudioEngine"))
	FName VoiceBusParameterName = TEXT("VoiceBus");

	/**
	 * Audio held back before a player's voice starts, in milliseconds. EOS delivers received audio in
	 * uneven chunks; this is the cushion that keeps them from crackling. More is smoother, less is quicker.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Voice|Audio Engine",
		meta = (DisplayName = "Voice Buffer (ms)", ClampMin = "10.0", ClampMax = "500.0", Units = "ms", EditCondition = "bRouteVoiceThroughAudioEngine"))
	float VoiceBufferMilliseconds = 60.0f;


	// ── Sanctions ────────────────────────────────────────────────────────────

	/**
	 * How often UEEOSSanctionsSubsystem repeats a sanction check that failed for a reason that may pass, such as a
	 * timeout or a lost connection, before it answers that the check failed. The pauses grow: 2, 4, 8 ... seconds.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Sanctions",
		meta = (DisplayName = "Sanction Check Retries", ClampMin = 0, ClampMax = 8))
	int32 SanctionCheckRetries = 3;


	// ── P2P Settings ─────────────────────────────────────────────────────────

	/**
	 * How players reach each other: NoRelays, AllowRelays or ForceRelays. ForceRelays hides their IP addresses from each
	 * other and adds some delay. The mode holds for the whole EOS platform, so also for the EOS net driver and without
	 * Enable P2P. AllowRelays changes nothing: EOS starts that way, and RelayControl under [SocketSubsystemEOS] in
	 * DefaultEngine.ini, the engine's own setting, stays in force.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "P2P",
		meta = (DisplayName = "Default Relay Mode"))
	FString DefaultRelayMode = TEXT("AllowRelays");

	/**
	 * How many channels UEEOSP2PSubsystem has, counted from 0. It reads no others, because the EOS net driver receives
	 * the game's own packets on one of them. Each costs a little time per frame.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "P2P",
		meta = (DisplayName = "P2P Channels", EditCondition = "bEnableP2P", ClampMin = 1, ClampMax = 64))
	int32 P2PChannels = 8;


	// ── Developer / Debug ────────────────────────────────────────────────────

	/** Host address for the Developer Auth Tool (e.g. localhost:6547) */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Developer",
		meta = (DisplayName = "Dev Auth Tool Address", EditCondition = "DefaultLoginType == EEOSLoginType::Developer"))
	FString DevAuthToolAddress = TEXT("localhost:6547");

	/** Credential name configured in the Developer Auth Tool */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Developer",
		meta = (DisplayName = "Dev Auth Credential Name", EditCondition = "DefaultLoginType == EEOSLoginType::Developer"))
	FString DevAuthCredentialName;

	/**
	 * Raise the LogExtendedEOS category to Verbose (per-subsystem Initialize/Deinitialize
	 * traces and other detail suppressed at the default Log level).
	 *
	 * This setting OWNS the category's runtime verbosity: it is applied at module startup and
	 * re-applied on every Project Settings edit, so it takes effect live and a
	 * -LogCmds="LogExtendedEOS ..." override for this one category is overwritten. It does not
	 * affect the EOS SDK's own categories (LogEOSSDK) — raise those with -LogCmds.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Developer",
		meta = (DisplayName = "Enable Verbose Logging"))
	bool bEnableVerboseLogging = false;

	/** Essential admitted/terminal summaries. Project compile-time logging policy still applies. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Diagnostics")
	bool bEnableOperationLogging = true;
	/** Enables intermediate transitions and callback disposition in this plugin category only. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Diagnostics")
	bool bEnableDetailedOperationLogging = false;
	/** Allow plugin diagnostics in shipping when the project's logging policy permits them. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Diagnostics")
	bool bEnableShippingDiagnostics = true;
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Diagnostics", meta = (ClampMin = "1.0", ClampMax = "3600.0"))
	float DiagnosticSummaryIntervalSeconds = 10.0f;


	// ── Feature Toggles ──────────────────────────────────────────────────────

	/** Enable Anti-Cheat functionality */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Features",
		meta = (DisplayName = "Enable Anti-Cheat"))
	bool bEnableAntiCheat = false;

	/** Enable Voice Chat functionality */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Features",
		meta = (DisplayName = "Enable Voice Chat"))
	bool bEnableVoiceChat = false;

	/** Enable UEEOSP2PSubsystem: custom packets between players, next to the game's own connection. The EOS net driver does not need it. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Features",
		meta = (DisplayName = "Enable P2P"))
	bool bEnableP2P = false;

	/**
	 * Enable Leaderboard features. When false, every UEEOSLeaderboardSubsystem action is a
	 * no-op that fails closed: it logs, broadcasts its failure delegate so waiters are
	 * released, returns false, and performs no backend call.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Features",
		meta = (DisplayName = "Enable Leaderboards"))
	bool bEnableLeaderboards = true;

	/**
	 * Enable Achievement tracking. When false, every UEEOSAchievementSubsystem action is a
	 * no-op that fails closed — including the local-only partial progress tracking, so the
	 * cache never diverges from a backend that is not being read.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Features",
		meta = (DisplayName = "Enable Achievements"))
	bool bEnableAchievements = true;


	// ── Removed settings ─────────────────────────────────────────────────────
	// Nothing ever read these. They are no longer shown or saved and stay empty. Only the names are left, so that
	// projects which refer to them still compile.

	UPROPERTY(BlueprintReadOnly, Category = "Deprecated", meta = (DeprecatedProperty, DeprecationMessage = "Always empty. The credentials are in the engine's Online Subsystem EOS settings."))
	FString ProductId;

	UPROPERTY(BlueprintReadOnly, Category = "Deprecated", meta = (DeprecatedProperty, DeprecationMessage = "Always empty. The credentials are in the engine's Online Subsystem EOS settings."))
	FString SandboxId;

	UPROPERTY(BlueprintReadOnly, Category = "Deprecated", meta = (DeprecatedProperty, DeprecationMessage = "Always empty. The credentials are in the engine's Online Subsystem EOS settings."))
	FString DeploymentId;

	UPROPERTY(BlueprintReadOnly, Category = "Deprecated", meta = (DeprecatedProperty, DeprecationMessage = "Always empty. The credentials are in the engine's Online Subsystem EOS settings."))
	FString ClientId;

	UPROPERTY(BlueprintReadOnly, Category = "Deprecated", meta = (DeprecatedProperty, DeprecationMessage = "Always empty. The credentials are in the engine's Online Subsystem EOS settings."))
	FString ClientSecret;

	UPROPERTY(BlueprintReadOnly, Category = "Deprecated", meta = (DeprecatedProperty, DeprecationMessage = "Always empty. The credentials are in the engine's Online Subsystem EOS settings."))
	FString EncryptionKey;


	// ── Helpers ──────────────────────────────────────────────────────────────

	/** Get the singleton settings instance */
	static const UEEOSSettings* Get()
	{
		return GetDefault<UEEOSSettings>();
	}

	/**
	 * Push bEnableVerboseLogging onto the LogExtendedEOS category. Called from
	 * PostInitProperties, from FUnrealExtendedEOSModule::StartupModule (Default phase — after
	 * the engine has processed -LogCmds / [Core.Log], so the setting wins on a cold boot), and
	 * from PostEditChangeProperty so an edit in Project Settings takes effect immediately.
	 */
	void ApplyLogVerbosity() const;

#if WITH_EDITOR
	/** The credentials an older version of this page left in DefaultGame.ini, by key. Nothing reads them, and the file ships with the game. */
	static TArray<FString> FindLeftoverCredentials();
#endif
};
