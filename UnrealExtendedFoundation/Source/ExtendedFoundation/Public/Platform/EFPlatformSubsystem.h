// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Platform/EFPlatformProvider.h"
#include "Platform/EFPlatformTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFPlatformSubsystem.generated.h"

class UEFPlatformCatalog;
class UEFPlatformAsyncWriteBase;
struct FEFPlatformWrite;
struct FEFPlatformWriteControl;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFOnAchievementUnlocked, FName, AchievementId, FName, Provider);

/**
 * One API for achievements, stats, leaderboards, cloud storage and presence on every store. Lobbies
 * have their own subsystem, UEFLobbySubsystem, on top of the same providers.
 *
 *     UEFPlatformSubsystem::Get(this)->UnlockAchievement(TEXT("FirstBlood"));
 *     UEFPlatformSubsystem::Get(this)->SubmitScore(TEXT("HighScore"), Score, [](const FEFResult& Result) { ... });
 *
 * Each call goes to the provider chosen for its feature (Project Settings > Extended Framework >
 * Extended Platform): a provider override for the feature, else the first provider in
 * ProviderOrder that is registered and can serve it now. Ids are the game's own and are mapped to
 * each store's ids through the catalog.
 *
 * Writes also go to companions such as Discord, and to the providers listed for the feature under
 * Also Send To. The call's result and every read still come from the provider that serves the feature.
 *
 * - Every call answers its callback exactly once, on the game thread, never before the call
 *   returns. Callbacks may be empty for fire-and-forget writes.
 * - Achievement, stat and leaderboard writes made while no provider can take them are queued and
 *   sent once one can (bQueueWritesWhileUnavailable), in a later session if need be
 *   (bKeepQueuedWrites). Reads and cloud storage fail at once with NotAvailable instead.
 * - The serving store publishes accepted writes under Extended.Platform.*. Unlocks retain
 *   the OnAchievementUnlocked compatibility delegate.
 * - Extended.Status shows which provider serves each feature.
 */
UCLASS()
class EXTENDEDFOUNDATION_API UEFPlatformSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FOnResult = UEFPlatformProviderSubsystem::FOnResult;
	using FOnAchievements = UEFPlatformProviderSubsystem::FOnAchievements;
	using FOnStats = UEFPlatformProviderSubsystem::FOnStats;
	using FOnLeaderboard = UEFPlatformProviderSubsystem::FOnLeaderboard;
	using FOnCloudFile = UEFPlatformProviderSubsystem::FOnCloudFile;
	using FOnCloudFiles = UEFPlatformProviderSubsystem::FOnCloudFiles;

	DECLARE_MULTICAST_DELEGATE(FOnProvidersChanged);

	static UEFPlatformSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Providers

	/** Called by UEFPlatformProviderSubsystem::Initialize. */
	void RegisterProvider(UEFPlatformProviderSubsystem* Provider);

	/** Called by UEFPlatformProviderSubsystem::Deinitialize. */
	void UnregisterProvider(UEFPlatformProviderSubsystem* Provider);

	/** Providers report their own local overlay. Repeated state callbacks are coalesced per game. */
	void NotifyOverlayChanged(FName Provider, bool bActive);

	/** Call once per confirmed match, after the provider has stored its result. No lobby admission implied. */
	void NotifyMatchFound(FName Provider);

	/** Registered providers in the order features are offered to them. */
	TArray<UEFPlatformProviderSubsystem*> GetProviders() const;

	UEFPlatformProviderSubsystem* FindProvider(FName ProviderName) const;

	/** The provider that serves Feature now, or null when none can. */
	UEFPlatformProviderSubsystem* GetProvider(EEFPlatformFeature Feature) const;

	/**
	 * The providers that get Feature's writes in addition to GetProvider(Feature): companions such as
	 * Discord, and those listed under Also Send To in the settings. One that cannot take a write yet is
	 * included; it gets the write once it can.
	 */
	TArray<UEFPlatformProviderSubsystem*> GetExtraProviders(EEFPlatformFeature Feature) const;

	/** The NotAvailable result to answer with when GetProvider(Feature) is null. Names the registered providers. */
	FEFResult NoProvider(EEFPlatformFeature Feature) const;

	/** Name of the provider that serves Feature now, or None. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Platform")
	FName GetProviderName(EEFPlatformFeature Feature) const;

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Platform")
	bool IsFeatureAvailable(EEFPlatformFeature Feature) const { return GetProvider(Feature) != nullptr; }

	/** The user of the first provider in order that has one signed in; bSignedIn is false when none has. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Platform")
	FEFPlatformUser GetLocalUser() const;

	// Achievements

	void UnlockAchievement(FName AchievementId, FOnResult OnDone = nullptr);
	void SetAchievementProgress(FName AchievementId, float Progress, FOnResult OnDone = nullptr);
	void QueryAchievements(FOnAchievements OnDone);

	// Stats

	void UpdateStat(FName StatId, int64 Value, EEFStatUpdateMode Mode = EEFStatUpdateMode::Set, FOnResult OnDone = nullptr);
	void UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone = nullptr);
	void QueryStats(const TArray<FName>& StatIds, FOnStats OnDone);

	// Leaderboards

	void SubmitScore(FName LeaderboardId, int64 Score, FOnResult OnDone = nullptr);
	void QueryLeaderboard(FName LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone);

	// Cloud storage

	void WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone);
	void ReadCloudFile(const FString& FileName, FOnCloudFile OnDone);
	void DeleteCloudFile(const FString& FileName, FOnResult OnDone);
	void ListCloudFiles(FOnCloudFiles OnDone);

	// Presence

	/**
	 * Sets the text friends see, plus provider-specific properties. A property named "Steam:connect"
	 * goes to Steam alone, as "connect"; one without a provider's name goes to every store. The providers
	 * of GetExtraProviders show it too, those that are not ready yet as soon as they are.
	 */
	void SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone = nullptr);

	// Queue

	/** Writes waiting for a provider. */
	int32 GetQueuedWriteCount() const { return QueuedWrites.Num(); }

	/** Retries queued writes. An account-bound write waits for its own provider. */
	void FlushQueuedWrites();

	/** Cancels queued writes on sign-out, kept ones included, and suppresses late announcements. In-flight calls still answer. NAME_None matches all providers. */
	int32 DiscardQueuedWritesForProvider(FName ProviderName, const FString& UserId);

	/** Discards writes tagged with UserId across all providers. For a store sign-out use DiscardQueuedWritesForProvider. */
	int32 DiscardQueuedWritesForUser(const FString& UserId);

	/** Discards all queued writes, also those kept from earlier sessions (answering their callbacks with Cancelled, Foundation 1.4). */
	int32 DiscardAllQueuedWrites();

	// Catalog

	/** The catalog from the settings, loaded on first use, or null. */
	const UEFPlatformCatalog* GetCatalog() const;

	/** Replaces the catalog from the settings, e.g. in tests. Null returns to the settings' catalog. */
	void SetCatalogOverride(const UEFPlatformCatalog* InCatalog);

	FString ToProviderId(EEFPlatformCatalogKind Kind, FName Id, FName ProviderName) const;
	FName FromProviderId(EEFPlatformCatalogKind Kind, const FString& ProviderId, FName ProviderName) const;

	/** An achievement was unlocked (or reached progress 1) on Provider. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Platform")
	FEFOnAchievementUnlocked OnAchievementUnlocked;

	/** A provider registered or unregistered. */
	FOnProvidersChanged OnProvidersChanged;

private:
	// Public C++ calls have no owner and retain fire-and-forget semantics.
	friend class UEFPlatformAsyncWriteBase;
	friend class UEFAsyncUnlockAchievement;
	friend class UEFAsyncSetAchievementProgress;
	friend class UEFAsyncUpdateStat;
	friend class UEFAsyncSubmitScore;

	void CancelQueuedWrite(const UEFPlatformAsyncWriteBase* Owner);
	void UnlockAchievementInternal(FName AchievementId, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner);
	void SetAchievementProgressInternal(FName AchievementId, float Progress, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner);
	void UpdateStatsInternal(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner);
	void SubmitScoreInternal(FName LeaderboardId, int64 Score, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner);

	struct FQueuedWrite
	{
		/** What it asks for. The copies of one call share it. */
		TSharedPtr<const FEFPlatformWrite> What;
		EEFPlatformFeature Feature = EEFPlatformFeature::Achievements;
		/** User ids belong to one store. Both fields stay empty for writes made before sign-in. */
		FName ProviderName;
		FString UserId;
		/** A copy for one of GetExtraProviders, which ProviderName names from the start. */
		bool bExtra = false;
		/** Kept from an earlier session. The call that asked for it is over, so nobody waits for the answer. */
		bool bRestored = false;
		/** Who has got this write already. Its copies share the set: an extra provider may turn out to be the one that serves the feature. */
		TSharedPtr<TSet<FName>> SentTo;
		TSharedPtr<FEFPlatformWriteControl> Control;
		double Started = 0.;
		FString Description;
		FOnResult OnDone;
	};

	/** Sends the write to Feature's provider and the extra ones, now or once they can take it. OnDone is answered asynchronously either way. */
	void RouteWrite(const FEFPlatformWrite& What, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner);

	void SendOrQueue(FQueuedWrite&& Write);
	void SendNow(UEFPlatformProviderSubsystem& Provider, FQueuedWrite&& Write);

	/** Makes the provider's own call for the write, with the ids this store has. */
	void CallProvider(UEFPlatformProviderSubsystem& Provider, const FEFPlatformWrite& What, FOnResult Done) const;

	/** Tells the game that a store took the write. Only the provider that serves the feature can settle it for the event stream. */
	void Announce(const FEFPlatformWrite& What, FName ProviderName);

	/** The provider that can take Write now, or null. */
	UEFPlatformProviderSubsystem* FindTarget(const FQueuedWrite& Write) const;
	/** Whether the queue can let go of Write: there is a provider, and the account it belongs to is known. */
	bool IsReady(const FQueuedWrite& Write) const;

	/** Shows the latest presence on the extra providers that are due and can take it. */
	void SendDuePresence();

	/** Calls OnDone with Result on the next tick. */
	void AnswerLater(FOnResult OnDone, const FEFResult& Result);

	void BroadcastAchievementUnlocked(FName AchievementId, FName ProviderName);

	void EnsureQueueTicker();
	void StopQueueTickerWhenIdle();
	bool IsQueueIdle() const;
	bool TickQueue(float DeltaTime);

	/** The file that keeps the queue between sessions, or empty when this game instance keeps none. */
	FString FindQueueFile() const;
	/** Whether a queued write may go on waiting in a later session. */
	bool CanKeep(const FQueuedWrite& Write) const;
	/** Queues what an earlier session left waiting. */
	void RestoreQueuedWrites();
	/** For a write of an earlier session that Provider gets now: an achievement stays in the file until there is an answer. */
	FOnResult FollowRestoredWrite(uint64 Id, const UEFPlatformProviderSubsystem& Provider, const FQueuedWrite& Write, FOnResult Done);
	/** Brings the file in line with what waits now. Returns whether it is. */
	bool SaveQueuedWrites();
	bool RemoveQueueFile();
	/** The app goes to the background or ends. There may be no other chance to save the queue. */
	void HandleAppLeaving() { SaveQueuedWrites(); }

	TArray<TWeakObjectPtr<UEFPlatformProviderSubsystem>> Providers;
	TSet<FName> ActiveOverlays;
	bool bClosed = false;
	TArray<FQueuedWrite> QueuedWrites;

	/** Achievements kept from an earlier session that were sent, but that no store has confirmed. Without that they are sent again in the next one. */
	TMap<uint64, FQueuedWrite> Unconfirmed;
	FString QueueFile;
	/** What QueueFile holds. */
	FString SavedQueue;
	/** Open while this game instance has QueueFile to itself. */
	TUniquePtr<FArchive> QueueLock;
	/** Something was queued, sent, answered or cancelled since the file was written. */
	bool bQueueChanged = false;
	bool bSaveFailed = false;
	FDelegateHandle BackgroundHandle;
	FDelegateHandle TerminateHandle;

	/** One record per provider copy, from dispatch until completion or cancellation. */
	struct FDispatchedWrite
	{
		FName Provider;
		double Started = 0.;
		TSharedPtr<FEFPlatformWriteControl> Control;
		FString UserId;
		bool bMayAnnounce = true;
	};
	struct FWriteCounters
	{
		int32 Cancelled = 0;
		int32 Unknown = 0;
		int32 Late = 0;
		int32 Pending = 0;
		double OldestSeconds = 0.;
	};
	uint64 NextWriteId = 0;
	TMap<uint64, FDispatchedWrite> PendingWrites;
	TMap<FName, FWriteCounters> WriteCounters;
	FOnResult TrackWrite(uint64 Id, FName Name, FOnResult Done);
	void MarkAbandoned(const TSharedPtr<FEFPlatformWriteControl>& Control);
	void RecordCancellation(FName ProviderName);
	bool SkipCancelled(const FQueuedWrite& Write);
	void DescribeWrites(TMap<FString, FString>& Details) const;

	/** The latest presence, kept for extra providers that were not ready for it: those in PresenceDue. */
	FString PresenceStatus;
	TMap<FString, FString> PresenceProperties;
	TArray<FName> PresenceDue;

	FTSTicker::FDelegateHandle QueueTickerHandle;

	/** Held so the loaded catalog is not garbage collected. Written from const GetCatalog(). */
	UPROPERTY(Transient)
	TObjectPtr<UEFPlatformCatalog> LoadedCatalog;

	UPROPERTY(Transient)
	TObjectPtr<UEFPlatformCatalog> CatalogOverride;

	/** Loads the configured catalog in the background from Initialize, so its first use does not hitch. */
	TSharedPtr<FStreamableHandle> CatalogPreloadHandle;

	bool bCatalogLoadAttempted = false;
	int32 StatusHandle = 0;
};
