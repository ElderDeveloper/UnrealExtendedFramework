// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFLobbyTypes.h"
#include "Platform/EFPlatformTypes.h"
#include "Result/EFResult.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFPlatformProvider.generated.h"

/**
 * Base for a store or back end that serves the platform layer: achievements, stats, leaderboards,
 * cloud storage and presence behind one API (UEFPlatformSubsystem), and lobbies behind another
 * (UEFLobbySubsystem).
 *
 * Each online plugin adds one subclass (Steam, EOS, PlayFab, Discord); the foundation ships a Local
 * provider. The subclass is a game instance subsystem, so it exists for every game instance and can
 * reach that game instance's other subsystems. It registers itself with UEFPlatformSubsystem in
 * Initialize; the platform subsystem then picks a provider per feature from the project settings.
 *
 *     UCLASS()
 *     class UESteamPlatformProvider : public UEFPlatformProviderSubsystem
 *     {
 *         virtual FName GetProviderName() const override { return TEXT("Steam"); }
 *         virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const override { ... }
 *         virtual void UnlockAchievement(const FString& AchievementId, FOnResult OnDone) override { ... }
 *     };
 *
 * Rules for implementations:
 * - Ids arrive already mapped to this provider's names (see UEFPlatformCatalog).
 * - Every call answers OnDone exactly once, on the game thread, with an FEFResult whose Source is
 *   the provider's name. OnDone is never empty when the platform subsystem calls; it may be called
 *   before the call returns.
 * - Features a provider does not implement keep the default, which answers NotAvailable.
 * - Answer calls still pending in Deinitialize with FEFResult::Cancelled.
 *
 * Rules for lobbies. The lobby subsystem keeps one lobby per game instance and does the thinking
 * (who may enter, join codes, kicked players, events), so a provider only talks to its store:
 * - FEFLobbyInfo::Attributes and FEFLobbyMember::Attributes are the store's data as it is, with keys
 *   in upper case, including the lobby layer's own EF_ keys. The subsystem reads and hides those.
 * - Create, join and leave never overlap: the next one starts when the last one was answered. The
 *   same goes for searches. Everything else can arrive at any time.
 * - Create and join may be called while the user is in another lobby of this provider. Leave that one
 *   when the store allows only one, and keep it when the new one turns out to be closed or full.
 * - Call NotifyLobbyChanged whenever the store reports a change. The subsystem then reads the lobby
 *   with GetLobby and works out what is new, so a report too many does no harm.
 * - Leave the lobby in Deinitialize.
 */
UCLASS(Abstract)
class EXTENDEDFOUNDATION_API UEFPlatformProviderSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FOnResult = TFunction<void(const FEFResult& Result)>;
	using FOnAchievements = TFunction<void(const FEFResult& Result, const TArray<FEFAchievementState>& Achievements)>;
	using FOnStats = TFunction<void(const FEFResult& Result, const TArray<FEFStatValue>& Stats)>;
	using FOnLeaderboard = TFunction<void(const FEFResult& Result, const TArray<FEFLeaderboardEntry>& Entries)>;
	using FOnCloudFile = TFunction<void(const FEFResult& Result, const TArray<uint8>& Data)>;
	using FOnCloudFiles = TFunction<void(const FEFResult& Result, const TArray<FEFCloudFileInfo>& Files)>;
	using FOnLobby = TFunction<void(const FEFResult& Result, const FEFLobbyInfo& Lobby)>;
	using FOnLobbies = TFunction<void(const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies)>;

	/** Registers with the platform subsystem. Subclasses that override it must call Super first. */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Unregisters. Subclasses that override it must call Super last. */
	virtual void Deinitialize() override;

	/** The name used in settings, the catalog and results: Steam, EOS, PlayFab, Discord, Local. */
	virtual FName GetProviderName() const PURE_VIRTUAL(UEFPlatformProviderSubsystem::GetProviderName, return NAME_None;);

	/**
	 * Whether the provider can serve Feature now: SDK initialized, user signed in, feature enabled
	 * in its settings. The platform subsystem skips providers that cannot, so this must be cheap.
	 */
	virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const { return false; }

	/**
	 * Whether the provider implements Feature at all, available now or not. Return false for
	 * features it never serves (PlayFab has no achievements). While a registered store supports a
	 * feature, the Local provider does not take it over, so writes wait for that store instead.
	 * Lobbies are off by default, because most back ends have none.
	 */
	virtual bool SupportsFeature(EEFPlatformFeature Feature) const { return Feature != EEFPlatformFeature::Lobbies; }

	/** True only for the Local provider: it serves a feature when no other registered provider supports it. */
	virtual bool IsFallbackProvider() const { return false; }

	/**
	 * True for a service that runs next to the store instead of replacing it, such as Discord. It gets
	 * the writes of every feature it supports in addition to the provider that serves the feature, and
	 * serves one itself only when no other provider can. Its user is never taken for the player's store
	 * account (Foundation 1.11).
	 */
	virtual bool IsCompanion() const { return false; }

	/** The user the provider acts for. bSignedIn is false when there is none. */
	virtual FEFPlatformUser GetLocalUser() const;

	bool IsAnyFeatureAvailable() const;

	// Achievements

	/** Unlocks the achievement permanently. */
	virtual void UnlockAchievement(const FString& AchievementId, FOnResult OnDone);

	/**
	 * Reports progress from 0 to 1. Reaching 1 unlocks. The default unlocks at 1 and answers
	 * NotAvailable below it; providers that show progress override it.
	 */
	virtual void SetAchievementProgress(const FString& AchievementId, float Progress, FOnResult OnDone);

	/** Every achievement the provider knows for the local user, with ProviderId filled in. */
	virtual void QueryAchievements(FOnAchievements OnDone);

	// Stats

	/** Applies the updates (ProviderId and Value are set). Answer once for the whole batch. */
	virtual void UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone);

	/** Current values of StatIds for the local user, with ProviderId filled in. */
	virtual void QueryStats(const TArray<FString>& StatIds, FOnStats OnDone);

	// Leaderboards

	/** Submits Score for the local user. Whether a lower score replaces a higher one is the board's own setting. */
	virtual void SubmitScore(const FString& LeaderboardId, int64 Score, FOnResult OnDone);

	/** Up to Count entries in Range, best first. */
	virtual void QueryLeaderboard(const FString& LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone);

	// Cloud storage (per user)

	virtual void WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone);

	/**
	 * The same, done when it returns. For what has to be in the cloud before the game ends: by then the answer to
	 * WriteCloudFile would come too late. When it succeeds, a WriteCloudFile of the same file from before does not come
	 * after it. Only a store that keeps its files on this machine and uploads them later can do this, as Steam does. The
	 * default fails with NotAvailable (Foundation 1.13).
	 */
	virtual FEFResult WriteCloudFileNow(const FString& FileName, const TArray<uint8>& Data);

	/** Fails with code NotFound when the file does not exist. */
	virtual void ReadCloudFile(const FString& FileName, FOnCloudFile OnDone);

	/** Succeeds when the file does not exist. */
	virtual void DeleteCloudFile(const FString& FileName, FOnResult OnDone);

	virtual void ListCloudFiles(FOnCloudFiles OnDone);

	// Presence

	/**
	 * Sets the text friends see (Status) and any provider-specific key/value properties. Properties are
	 * the ones meant for this provider: "Steam:connect" reaches Steam alone, as "connect". A companion
	 * gets only properties that name it.
	 */
	virtual void SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone);

	// Lobbies (see the rules above)

	/** Most players one lobby can hold on this store. */
	virtual int32 GetMaxLobbyMembers() const { return 64; }

	/** Creates a lobby with the user in it as its owner. Answer once its attributes are published, with at least the id. */
	virtual void CreateLobby(const FEFLobbySettings& Settings, FOnLobby OnDone);

	/**
	 * Finds public lobbies. The subsystem applies the filters again and drops what does not match, so a
	 * store that cannot compare on its server returns more lobbies than MaxResults instead.
	 */
	virtual void FindLobbies(const FEFLobbySearch& Search, FOnLobbies OnDone);

	/** Reads a lobby the user is not in, before joining it. Fails when the store does not tell; the subsystem then just tries to join. */
	virtual void QueryLobby(const FString& LobbyId, FOnLobby OnDone);

	/** Joins a lobby from a search, an invite or an id. Answer once GetLobby can read it, with at least the id. */
	virtual void JoinLobby(const FString& LobbyId, FOnLobby OnDone);

	virtual void LeaveLobby(const FString& LobbyId, FOnResult OnDone);

	/** Changes a lobby the user owns. */
	virtual void UpdateLobby(const FString& LobbyId, const FEFLobbyUpdate& Update, FOnResult OnDone);

	/** Writes attributes of the local user; the others stay as they are. An empty value removes the attribute. */
	virtual void SetLobbyMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone);

	/**
	 * Removes a member. The subsystem has already put them on the lobby's list of kicked players, which
	 * makes their game leave, so a store that cannot remove anyone just answers with success.
	 */
	virtual void KickLobbyMember(const FString& LobbyId, const FString& UserId, FOnResult OnDone);

	virtual void PromoteLobbyMember(const FString& LobbyId, const FString& UserId, FOnResult OnDone);

	/** Sends an invite through the store. Success means sent, not accepted. */
	virtual void InviteToLobby(const FString& LobbyId, const FString& UserId, FOnResult OnDone);

	/** Opens the store's own window for inviting friends. */
	virtual void ShowLobbyInviteUI(const FString& LobbyId, FOnResult OnDone);

	/** The lobby the user is in, from the store's local copy. False when the user is not (or no longer) in it. */
	virtual bool GetLobby(const FString& LobbyId, FEFLobbyInfo& OutLobby) const { return false; }

	/**
	 * Where members reach this game through the store while it is a listen server. Empty when the game's
	 * net driver is not the store's (EFLobby::IsGameNetDriver).
	 */
	virtual FString GetListenServerAddress() const { return FString(); }

	/**
	 * What a member passes to ClientTravel to reach Address, which GetListenServerAddress returned in the
	 * game of HostUserId. Only for stores whose travel address depends on more than the host.
	 */
	virtual FString ResolveListenServerAddress(const FString& HostUserId, const FString& Address) const { return Address; }

	// Reports to the lobby subsystem, by the provider and its helper objects

	/** Something in the lobby changed: a member, an attribute, the owner. */
	void NotifyLobbyChanged(const FString& LobbyId);

	/** A member is gone, and why. Reports the change too. */
	void NotifyLobbyMemberLeft(const FString& LobbyId, const FString& UserId, EEFLobbyLeaveReason Reason);

	/** The local user is out of the lobby without having left it. */
	void NotifyLobbyEnded(const FString& LobbyId, EEFLobbyLeaveReason Reason);

	/** Somebody invited the local user. */
	void NotifyLobbyInviteReceived(const FString& LobbyId, const FString& FromUserId, const FString& FromName);

	/** The local user accepted an invite or chose Join Game in the store's own UI, or the game was started that way. */
	void NotifyLobbyInviteAccepted(const FString& LobbyId, const FString& FromUserId, const FString& FromName);

protected:
	/** A NotAvailable result from this provider saying Operation is not supported. */
	FEFResult NotSupported(const TCHAR* Operation) const;
};

/** Codes platform results use beyond EFResultCodes. */
namespace EFPlatformResultCodes
{
	/** The achievement, stat, leaderboard or cloud file does not exist. */
	inline constexpr const TCHAR* NotFound = TEXT("NotFound");
	/** The provider has no signed-in user. */
	inline constexpr const TCHAR* NotSignedIn = TEXT("NotSignedIn");
	/** The write was queued and dropped because the queue was full. */
	inline constexpr const TCHAR* QueueFull = TEXT("QueueFull");
	/**
	 * The game shut down before a store could take the write. It is kept on this machine and sent in a later
	 * session, so do not repeat it (Foundation 1.19).
	 */
	inline constexpr const TCHAR* KeptForNextSession = TEXT("KeptForNextSession");

	// Lobbies

	/** Another call is in the way, e.g. joining while a join is still running. */
	inline constexpr const TCHAR* Busy = TEXT("Busy");
	/** The call needs a lobby and the user is in none. */
	inline constexpr const TCHAR* NotInLobby = TEXT("NotInLobby");
	/** Only the lobby's owner can do this. */
	inline constexpr const TCHAR* NotLobbyOwner = TEXT("NotLobbyOwner");
	/** The lobby has no place left. */
	inline constexpr const TCHAR* LobbyFull = TEXT("LobbyFull");
	/** The owner lets nobody new in, or the user needs an invite. */
	inline constexpr const TCHAR* LobbyLocked = TEXT("LobbyLocked");
	/** The owner removed the user from this lobby. */
	inline constexpr const TCHAR* LobbyKicked = TEXT("LobbyKicked");
	/** The lobby was made by another version of the game. */
	inline constexpr const TCHAR* VersionMismatch = TEXT("VersionMismatch");
}
