// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFPlatformCatalog.h"
#include "Platform/EFPlatformTypes.h"
#include "Settings/EFDeveloperSettings.h"
#include "EFPlatformSettings.generated.h"

/** A provider that gets a feature's writes in addition to the provider that serves the feature. */
USTRUCT()
struct EXTENDEDFOUNDATION_API FEFPlatformExtraProvider
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Providers")
	EEFPlatformFeature Feature = EEFPlatformFeature::Achievements;

	/** The provider's name: Steam, EOS, PlayFab, Firebase. */
	UPROPERTY(EditAnywhere, Category = "Providers")
	FName Provider;
};

/**
 * Project Settings > Extended Framework > Extended Platform: which store serves achievements,
 * stats, leaderboards, cloud storage, presence and lobbies.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Extended Platform"))
class EXTENDEDFOUNDATION_API UEFPlatformSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	UEFPlatformSettings();

	static const UEFPlatformSettings* Get() { return GetDefault<UEFPlatformSettings>(); }

	/**
	 * Providers to try, first to last. A feature goes to the first provider that is registered (its
	 * plugin is enabled) and can serve it now (SDK running, user signed in). Registered providers
	 * that are not listed come after these, in the order they registered.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Providers")
	TArray<FName> ProviderOrder;

	/**
	 * A provider to use for a feature before ProviderOrder is consulted, e.g. PlayFab for
	 * Leaderboards while Steam serves the rest. When it cannot serve the feature now, ProviderOrder
	 * applies.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Providers")
	TMap<EEFPlatformFeature, FName> FeatureProviders;

	/**
	 * Sends a feature's writes to more providers than the one that serves it, e.g. Achievements to EOS
	 * while Steam serves them, so that both unlock. A provider that cannot take a write yet gets it once
	 * it can. Reads and a call's own result still come from the provider that serves the feature.
	 *
	 * Companions such as Discord need no entry here. Cloud storage and lobbies always stay with one provider.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Providers", meta = (TitleProperty = "{Feature}: {Provider}"))
	TArray<FEFPlatformExtraProvider> AlsoSendTo;

	/** Maps the game's achievement, stat and leaderboard ids to each store's ids. Optional. */
	UPROPERTY(config, EditAnywhere, Category = "Catalog")
	TSoftObjectPtr<UEFPlatformCatalog> Catalog;

	/**
	 * Creates the built-in Local provider, which keeps achievements, stats and leaderboards in a
	 * file under Saved/ExtendedPlatform. It is last in ProviderOrder by default, so it serves only
	 * when no store can: in the editor, in builds without a store, or before a store has started.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Local Provider")
	bool bEnableLocalProvider = true;

	/**
	 * Lets the Local provider serve cloud storage by writing under Saved/ExtendedPlatform. Off by
	 * default, so a missing store never pretends to be a cloud; turn it on to test cloud saves offline.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Local Provider")
	bool bLocalProviderCloudStorage = false;

	/**
	 * Lets the Local provider serve lobbies in the editor, shared by the players of one Play In Editor
	 * session that run under one process. They live in memory only, so packaged builds never use them.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Local Provider")
	bool bLocalProviderLobbies = true;

	/**
	 * In the editor, lets the Local provider serve a feature whose store is enabled but not running
	 * (Steam client closed, no EOS login), instead of queueing writes for that store. Packaged builds
	 * always wait for the store.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Local Provider")
	bool bLocalFallbackInEditor = true;

	/**
	 * Holds achievement, stat and leaderboard writes made while no provider can take them (for
	 * example before the user signs in) and sends them once one can. Each write's callback runs when
	 * it is finally sent.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Writes")
	bool bQueueWritesWhileUnavailable = true;

	/**
	 * Keeps the writes that still wait when the game closes, or goes to the background, in a file under
	 * Saved/ExtendedPlatform, and sends them once a store can take them in a later session. One that belongs to
	 * an account waits until that account is signed in again; one from before sign-in goes to the first account
	 * that signs in. Writes of Blueprint nodes with a timeout are not kept.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Writes", meta = (EditCondition = "bQueueWritesWhileUnavailable"))
	bool bKeepQueuedWrites = true;

	/** Writes held at most; the oldest fails with QueueFull when a new one would exceed it. */
	UPROPERTY(config, EditAnywhere, Category = "Writes", meta = (ClampMin = "1", EditCondition = "bQueueWritesWhileUnavailable"))
	int32 MaxQueuedWrites = 256;

	/** Seconds between attempts to send queued writes. */
	UPROPERTY(config, EditAnywhere, Category = "Writes", meta = (ClampMin = "0.5", Units = "Seconds", EditCondition = "bQueueWritesWhileUnavailable"))
	float QueueRetryIntervalSeconds = 5.f;

	/**
	 * Players only find and join lobbies made with the same version. Empty uses the engine's network
	 * version, which differs between projects, project versions and engine versions that cannot play
	 * together. Set your own when several builds can.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Lobbies")
	FString LobbyVersion;

	/** Characters in a join code. Longer codes make it less likely that two lobbies share one. */
	UPROPERTY(config, EditAnywhere, Category = "Lobbies", meta = (ClampMin = "4", ClampMax = "12"))
	int32 JoinCodeLength = 6;

	/**
	 * Joins a lobby as soon as the user accepts an invite or chooses Join Game in the store's own UI.
	 * Off, the game does it when it is ready: listen to OnInviteAccepted, and check GetAcceptedInvite
	 * when the main menu opens for games started from an invite.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Lobbies")
	bool bJoinAcceptedInvites = false;

	/** Broadcast provider, overlay, primary write and lobby results under Extended.Platform.*. */
	UPROPERTY(config, EditAnywhere, Category = "Messages")
	bool bBroadcastMessages = true;
};
