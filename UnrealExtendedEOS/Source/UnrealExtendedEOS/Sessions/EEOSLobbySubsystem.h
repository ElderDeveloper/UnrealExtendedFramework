// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EEOSSubsystem.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "Containers/Ticker.h"
#include "Engine/EngineBaseTypes.h"
#include "EEOSLobbyJoinRequest.h"
#include "EEOSLobbyExitRequest.h"
#include "EEOSLobbyNative.h"
#include "Shared/EEOSNativeOperation.h"
#include "EEOSLobbySubsystem.generated.h"

class UEEOSSearchCoordinator;
class UNetDriver;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLobbyCreated, bool, bSuccess, const FString&, LobbyId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLobbiesFound, const TArray<FEEOSSessionSearchResult>&, Results);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLobbyJoined, bool, bSuccess, const FString&, LobbyId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLobbyMemberJoined, const FString&, MemberId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLobbyMemberLeft, const FString&, MemberId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLobbyAttributeChanged, const FString&, Key, const FString&, Value);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLobbyAttributeRemoved, const FString&, Key);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLobbyMemberAttributesChanged, const FString&, MemberId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLobbyRemoved, const FString&, LobbyId, const FString&, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEOSLobbyOwnerChanged, const FString&, NewOwnerId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLobbyPromotionComplete, bool, bSuccess, const FString&, MemberId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEOSLobbyDestroyed, bool, bSuccess, const FString&, LobbyId);

/**
 * Manages EOS lobbies with member management, attribute syncing, and lobby discovery.
 *
 * Boolean acceptance and completion are separate. Busy/shared ownership rejection emits
 * OnOperationRejected without a legacy completion. Idle preflight failures retain their
 * method's legacy failure event; immediate attribute setters and submission/travel helpers
 * are exceptions documented below. Accepted membership/search work has a detailed terminal
 * outcome. During shutdown terminal records are internal and gameplay events are suppressed.
 * Docs/EOSOperations.md describes admission, retained updates, and native result limits.
 */
UCLASS()
class UNREALEXTENDEDEOS_API UEEOSLobbySubsystem : public UEEOSSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Cancel continuations and drain lobby exit before GameInstance teardown. C++ shutdown only. */
	bool ShutdownLobby(float MaxSeconds = 2.0f);

	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	bool IsLobbyOperationInFlight() const { return IsMembershipOperationInFlight(); }

	// ── Create / Join / Leave ────────────────────────────────────────────────

	/** Create a new lobby. If a lobby already exists its owner deletes it (other members leave) first and the create
	 *  runs from the destroy completion. Completion: OnLobbyCreated (exactly once).
	 *  @return false if rejected (a lobby membership operation is already in flight — no legacy completion
	 *  will fire) or failed pre-flight (EOS unavailable / interface missing — these DO
	 *  broadcast OnLobbyCreated(false)); true if the create started. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool CreateLobby(int32 MaxMembers = 4, bool bIsPublic = true, bool bUseVoiceChat = false);

	/** Search for available lobbies.
	 *  @return false if rejected (our own lobby search, or any sibling subsystem's
	 *  session/lobby search, is already in flight — no legacy completion will fire) or failed
	 *  pre-flight (EOS unavailable / interface missing, and the synchronous engine
	 *  FindSessions failure — these DO broadcast OnLobbiesFound with empty results);
	 *  true if the search started (OnLobbiesFound fires once). */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool FindLobbies(int32 MaxResults = 20);

	/** Search for lobbies with custom attribute filters.
	 *  @return same contract as FindLobbies. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool FindLobbiesFiltered(int32 MaxResults, const TMap<FString, FString>& SearchFilters);

	/** Join a lobby from search results. An existing owned lobby is deleted; other members leave first. The target
	 *  result is retained until leaving finishes. Membership operations cannot overlap.
	 *  @return false if rejected (a membership operation is already in flight — no legacy completion will fire)
	 *  or failed pre-flight (EOS unavailable / invalid index / interface missing — these DO
	 *  broadcast OnLobbyJoined(false)); true if the join started (OnLobbyJoined fires once). */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool JoinLobby(int32 SearchResultIndex);

	/** Join a lobby from the last search by its id rather than its position. An index stays valid only while the
	 *  search it came from is the last one; once another search replaces the results it names a different lobby,
	 *  where an id that is no longer there fails instead. Same completion contract as JoinLobby. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool JoinLobbyById(const FString& LobbyId);

	/**
	 * Join a lobby from an invite or other result that is not in the last search list.
	 * Same leave-then-join path and completion contract as JoinLobby.
	 * @param bAuthorized The user may enter a lobby that EOS lists to nobody, as with an invite. Without it, a
	 *        lobby that EOS does not list any more fails with StaleResult, and the user keeps their current one.
	 */
	bool JoinLobbyResult(const FOnlineSessionSearchResult& SearchResult, bool bAuthorized = true);

	/** Leave the current lobby (any member). Completion: OnLobbyDestroyed (exactly once).
	 *  While a lobby write is still on its way, the call is accepted and the leave starts after it, or after
	 *  15 seconds when EOS does not answer the write. Writes still in the queue are canceled.
	 *  @return false if rejected (a create, join, exit or promotion is already in flight — no legacy completion
	 *  will fire) or failed pre-flight (not in a lobby / EOS unavailable / interface missing —
	 *  these DO broadcast OnLobbyDestroyed(false)); true if the leave was accepted. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool LeaveLobby();

	/** Destroy the current lobby (owner only — non-owners should call LeaveLobby).
	 *  Uses EOS_Lobby_DestroyLobby, removing it for every member regardless of host migration.
	 *  Completion: OnLobbyDestroyed after local session/voice cleanup (exactly once).
	 *  Waits for a lobby write that is still on its way, as LeaveLobby does.
	 *  @return false if rejected (a create, join, exit or promotion is already in flight — no legacy completion
	 *  will fire) or failed pre-flight (not in a lobby / not the owner / EOS unavailable /
	 *  interface missing — these DO broadcast OnLobbyDestroyed(false)); true if the destroy
	 *  was accepted. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool DestroyLobby();

	// ── Lobby Attributes ─────────────────────────────────────────────────────

	/** Set a lobby-level attribute (owner only; synced to all members).
	 *  OnLobbyAttributeChanged broadcasts from the update completion on success. While another lobby write is
	 *  on its way, this one waits its turn like QueueLobbyAttribute.
	 *  @return false if rejected (the membership is changing, or the queue is full) or failed pre-flight
	 *  (EOS unavailable / not the owner / interface or settings missing); no legacy change event fires
	 *  for a false return. Detailed rejection/completion records remain separate. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool SetLobbyAttribute(const FString& Key, const FString& Value);

	/** Get a lobby-level attribute by key */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FString GetLobbyAttribute(const FString& Key) const;

	/** Get all lobby attributes as key-value pairs */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	TMap<FString, FString> GetAllLobbyAttributes() const;

	// ── Member Attributes ────────────────────────────────────────────────────

	/** Set a per-member attribute for the LOCAL member (e.g., ready status, character selection).
	 *  Any member may call this; it is published to the lobby via the engine's MemberSettings path, and the
	 *  others hear of it through OnLobbyMemberAttributesChanged. While another lobby write is on its way, this
	 *  one waits its turn like QueueMemberAttribute.
	 *  @return false if rejected (the membership is changing, or the queue is full) or failed pre-flight;
	 *  no legacy completion fires for a false return. Detailed records are separate. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool SetMemberAttribute(const FString& Key, const FString& Value);

	/** Retained writes. A nonzero request ID is accepted work; follow OnLobbyUpdateCompleted.
	 * Queued writes are bounded and generation-scoped. Replaced pending writes are Superseded. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	int64 QueueLobbyAttribute(const FString& Key, const FString& Value);
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	int64 QueueMemberAttribute(const FString& Key, const FString& Value);
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	int64 QueueLobbyVisibility(bool bIsPublic);
	/** Owner-only capacity update; rejects shrinking below current membership. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	int64 QueueLobbyCapacity(int32 MaxMembers);
	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEEOSOperationOutcome OnLobbyUpdateCompleted;
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FEEOSOperationOutcome GetLobbyUpdateOutcome(int64 RequestId) const;
	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyAttributeRemoved OnLobbyAttributeRemoved;

	/** Get a member attribute by user ID (composite net-id string or bare Product User ID) and key */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FString GetMemberAttribute(const FString& MemberId, const FString& Key) const;

	// ── Member Management ────────────────────────────────────────────────────

	/** Get list of all member IDs in the current lobby (from the engine's MemberSettings —
	 *  the EOS lobby flow never populates RegisteredPlayers). */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	TArray<FString> GetLobbyMembers() const;

	/** Current SDK/native member-count observation, or -1 when unavailable. */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	int32 GetLobbyMemberCount() const;
	/** Cached SDK/native observation; unknown values remain unknown and do not guarantee a join slot. */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FEEOSCapacitySnapshot GetLobbyCapacity() const;
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FEEOSLobbyVisibilitySnapshot GetConfirmedLobbyVisibility() const { return ConfirmedVisibility; }
	UFUNCTION(BlueprintPure, Category = "EOS|Diagnostics")
	int64 GetLobbyGeneration() const { return int64(LobbyGeneration); }
	/** Observed local removal reason for this exact lobby; empty means no observed reason. */
	UFUNCTION(BlueprintPure, Category = "EOS|Diagnostics")
	FString GetObservedRemovalReason(const FString& LobbyId) const { return LobbyId == LastRemovedLobbyId ? LastRemovalReason : FString(); }
	/** Root request for the latest membership transition; useful for voice/travel correlation. */
	UFUNCTION(BlueprintPure, Category = "EOS|Diagnostics")
	int64 GetLobbyCorrelationId() const { return MembershipLease.IsValid() ? MembershipLease.GetRequestId() : LastMembershipRequestId; }
	/** Involuntary local removal, distinct from owner-requested backend deletion. */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyRemoved OnLobbyRemoved;

	/** Get the lobby owner's user ID */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FString GetLobbyOwner() const;

	/** Check if the local player is the lobby owner */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	bool IsLobbyOwner() const;

	/** Kick a member from the lobby (owner only; EOS_Lobby_KickMember).
	 *  OnLobbyMemberLeft broadcasts on SDK success. A lobby attribute/capacity/joinability update
	 *  in flight does not block a kick.
	 *  @return false if rejected (shutting down; a create/join/leave/promotion is in flight, reported
	 *  through OnOperationRejected as Busy; or a kick for the same member is already in flight) or failed
	 *  pre-flight (EOS unavailable / not in a lobby / not the owner / unparsable ids); OnLobbyMemberLeft
	 *  never fires for a false return. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool KickMember(const FString& MemberId);

	/** Promote a member to lobby owner (owner only; EOS_Lobby_PromoteMember).
	 *  Transfers EOS ownership only; it does not migrate a gameplay server.
	 *  OnLobbyPromotionComplete reports SDK success/failure once. OnLobbyOwnerChanged fires
	 *  when the native owner changes, including remote/automatic promotion, without duplicates.
	 *  @return false if the request could not be issued (EOS unavailable / not in a lobby /
	 *  not the owner / transfer disabled / unparsable ids); no legacy completion fires for a false return. Detailed records are separate. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool PromoteMember(const FString& MemberId);

	// ── Lobby Settings ───────────────────────────────────────────────────────

	/** Change lobby joinability (public, friends-only, invite-only). Owner only — routed
	 *  through UpdateSession, so it shares the single in-flight lobby-update slot with
	 *  SetLobbyAttribute/SetMemberAttribute and waits its turn behind them, like QueueLobbyVisibility.
	 *  @return false if rejected (the membership is changing, or the queue is full) or failed pre-flight;
	 *  no legacy completion fires for a false return. Detailed records are separate. */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool SetLobbyJoinable(bool bIsPublic);

	/** Send a lobby invite to a specific user. A lobby write on its way does not block it.
	 *  @return false if the invite could not be issued (EOS unavailable / interface missing /
	 *  unparsable user id / the membership is changing). */
	UFUNCTION(BlueprintCallable, Category = "EOS|Lobbies")
	bool InviteToLobby(const FString& UserId);

	// ── Queries ──────────────────────────────────────────────────────────────

	/** Check if currently in a lobby */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	bool IsInLobby() const;

	/** Whether an accepted leave or destroy has not finished yet, including one that still waits for a lobby write. */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	bool IsLobbyExitInProgress() const;

	/** Get the current lobby's backend id (the real EOS lobby id) */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FString GetCurrentLobbyId() const;

	/** The engine session name this subsystem's lobby lives under. Game code needs it to
	 *  resolve a connect string for the lobby host: GetResolvedConnectString defaults to
	 *  "GameSession", which is the sessions flow, not this one. */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	static FName GetLobbySessionName();

	/** Last join error, including pre-flight and leave-before-join failures. */
	UFUNCTION(BlueprintPure, Category = "EOS|Lobbies")
	FString GetLastLobbyJoinError() const { return LastLobbyJoinError; }

	// ── Delegates ────────────────────────────────────────────────────────────

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyCreated OnLobbyCreated;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbiesFound OnLobbiesFound;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyJoined OnLobbyJoined;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyMemberJoined OnLobbyMemberJoined;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyMemberLeft OnLobbyMemberLeft;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyAttributeChanged OnLobbyAttributeChanged;

	/** A member changed their attributes, for example ready or not. Read them with GetMemberAttribute.
	 *  Not sent for what a member brings along when joining: OnLobbyMemberJoined covers that. */
	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyMemberAttributesChanged OnLobbyMemberAttributesChanged;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyOwnerChanged OnLobbyOwnerChanged;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyPromotionComplete OnLobbyPromotionComplete;

	UPROPERTY(BlueprintAssignable, Category = "EOS|Lobbies")
	FOnEOSLobbyDestroyed OnLobbyDestroyed;

	// ── C++ only ─────────────────────────────────────────────────────────────
	// What the platform layer's provider needs beyond the calls above, open to games as well.
	// Except for creating and looking up, these use the SDK without the online subsystem, so
	// they neither wait for its operations nor block them (EEOSLobbyNative.cpp).

	/** The result, or null when EOS shows this user no lobby with that id (gone, or invite only without an invite). */
	using FOnLobbyLookup = TFunction<void(const FOnlineSessionSearchResult* Result)>;
	using FOnLobbyRequest = TFunction<void(const FEEOSOperationOutcome& Outcome)>;

	/** CreateLobby with everything a lobby can start with. Same completion contract. */
	bool CreateLobbyWithOptions(const FEEOSLobbyOptions& Options);

	/** The native results behind the last OnLobbiesFound, in its order, for JoinLobbyResult. */
	TArray<FOnlineSessionSearchResult> GetNativeSearchResults() const;

	/** Looks a lobby up by its id, for JoinLobbyResult. Returns false, and does not call OnDone, while another search runs. */
	bool FindLobbyById(const FString& LobbyId, FOnLobbyLookup OnDone);

	/** Gives up on a FindLobbyById that EOS does not answer. Its OnDone is not called. */
	void CancelLobbyLookup();

	/** Whether the one search EOS runs at a time is taken, here or by another subsystem. Joining needs it as well. */
	bool IsSearchBusy() const;

	/** A delayed SDK reply must belong to the same lobby, membership and signed-in account. */
	bool IsCurrentLobbyMembership(const FString& LobbyId, int64 Generation) const
	{
		return !bShuttingDown && bInLobby && GetLobbyGeneration() == Generation
			&& CurrentLobbyId.Equals(LobbyId, ESearchCase::CaseSensitive) && IsEOSContextCurrent(LobbyContext);
	}

	/** The current lobby as the SDK knows it, with all members. False when the user is in none. */
	bool ReadLobby(FEEOSLobbyDetails& OutLobby) const;

	/** Applies all Changes in one request. EOS refuses what is for the owner only. OnDone is called once, but not after a shutdown. */
	void ApplyLobbyChanges(const FEEOSLobbyChanges& Changes, FOnLobbyRequest OnDone);

	/** InviteToLobby that reports what EOS answered. OnDone is called once, but not after a shutdown. */
	void SendLobbyInvite(const FString& ProductUserId, FOnLobbyRequest OnDone);

	/** Whether creating, joining and leaving would be refused at the moment, because the last such step is not over. */
	bool IsLobbyChanging() const;

	/** Makes a new lobby or a shutdown pass the current one on to another member. By default that deletes a lobby the user owns, for everybody. */
	void SetHandOverOnExit(bool bHandOver) { HandOverLobbyId = bHandOver ? CurrentLobbyId : FString(); }

	/** Everything the SDK reports about lobbies. */
	FOnEEOSLobbyEvent OnLobbyEvent;

private:

	FString CurrentLobbyId;
	/** SetHandOverOnExit was called for this lobby. */
	FString HandOverLobbyId;
	bool DeletesLobbyOnExit() const { return IsLobbyOwner() && (HandOverLobbyId.IsEmpty() || HandOverLobbyId != CurrentLobbyId); }

	// FindLobbyById

	FOnLobbyLookup PendingLookup;
	uint64 LookupToken = 0;
	/** When the lookup that holds the search slot started; 0 while there is none. */
	double LookupStartSeconds = 0.0;
	void HandleLobbyLookup(int32 LocalUserNum, bool bWasSuccessful, const FOnlineSessionSearchResult& Result, uint64 Token);
	void ExpireLobbyLookup();
	void EndLobbyLookup();

	// OnLobbyEvent

	/** The platform the notifications are registered with. */
	TWeakPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> EventPlatform;
	/** EOS_NotificationId of each notification, 0 when not registered. */
	uint64 UpdatedNotification = 0;
	uint64 MemberUpdatedNotification = 0;
	uint64 MemberStatusNotification = 0;
	uint64 InviteNotification = 0;
	/** Registers with the platform once there is one, and again when it was replaced. */
	void EnsureLobbyEvents();
	void RemoveLobbyEvents();
	void SendLobbyEvent(const FEEOSLobbyEvent& Event) const;

	/** The local user's Product User ID; empty without a Connect login. */
	FString GetLocalLobbyUserId() const;
	/** Brings the online subsystem's copy of the lobby up to date with Changes. */
	void MirrorLobbyChanges(const FEEOSLobbyChanges& Changes);
	FEEOSOperationOutcome MakeRequestOutcome(FName Operation, EEOSOperationCode Code, const FString& Message, const FString& SDKResult = FString()) const;
	int64 LastMembershipRequestId = 0;
	int64 ExitChildRequestId = 0;
	uint64 LobbyGeneration = 0;
	int64 LobbySearchGeneration = 0;
	double LobbySearchTime = 0;
	FEEOSNativeOperationLease MembershipLease;
	FEEOSNativeOperationLease UpdateLease;
	IOnlineSessionPtr OperationSessions;
	IOnlineSessionPtr SearchSessions;
	FEEOSRequestContext SearchContext;
	IOnlineSessionPtr NotificationSessions;
	FEEOSRequestContext MembershipContext;
	/** EFCallContext active when the pending search / membership operation was admitted; active
	 *  again while its terminal result is broadcast, so the caller's async node can claim it. */
	int64 SearchCallContext = 0;
	int64 MembershipCallContext = 0;
	FEEOSRequestContext LobbyContext;
	FEEOSRequestContext UpdateContext;
	FEEOSLobbyVisibilitySnapshot ConfirmedVisibility;
	FString LastRemovedLobbyId;
	/** A lobby we were removed from whose native session is being released; RefreshLobbyState never re-adopts it. */
	FString ReleasedRemovedLobbyId;
	FString LastRemovalReason;
	bool bJoinTargetAuthorizedDetails = false;
	bool CanDeliverLobbyNotification(FName SessionName, bool bAllowRemoval = false) const;
	void UnbindLifetimeNotifications();
	void RetireActiveLobbyUpdate(const FString& Reason);
	bool bInLobby = false;
	/** Lobby the engine has reported joining whose member list it is still resolving.
	 *  FOnlineSessionEOS fires the join completion before it fills MemberSettings (member ids
	 *  resolve asynchronously), so for this lobby alone a successful native join stands in for
	 *  the member-list check. Cleared once MemberSettings lists the local user, or when the
	 *  named lobby is gone or replaced. */
	FString JoinedLobbyAwaitingMemberList;
	/** Owner, listed member, or the lobby the engine just reported joining (see above). */
	bool IsLocalLobbyMember(const FNamedOnlineSession* Session, const FUniqueNetIdPtr& Local) const;
#if WITH_DEV_AUTOMATION_TESTS
	// Only the offline switch fixture supplies a signed-in user and named session.
	// Keep them per subsystem so another game instance still queries its own OSS.
	FUniqueNetIdPtr TestLobbyUser;
	TSharedPtr<FNamedOnlineSession> TestNamedLobby;
#endif
	TMap<FString, FString> CachedLobbyAttributes;
	TSharedPtr<class FOnlineSessionSearch> LobbySearch;

	// ── Per-operation delegate scoping ───────────────────────────────────────
	// The engine's IOnlineSession delegate lists are interface-wide and shared with the
	// Sessions and Matchmaking subsystems. Each pending lobby operation stores its own
	// delegate handle (a valid handle == operation in flight; new calls are rejected),
	// and every handler filters on LOBBY_SESSION_NAME before clearing its handle or
	// broadcasting. Find is the exception: its completion carries no session name, so it
	// is serialized across plugin callers by UEEOSSearchCoordinator. An external native
	// caller bypassing that coordinator cannot be attributed by a name-less completion.

	FDelegateHandle CreateLobbyCompleteHandle;
	FDelegateHandle FindLobbiesCompleteHandle;
	FDelegateHandle JoinLobbyCompleteHandle;
	FEEOSLobbyJoinRequest JoinRequest;
	FEEOSLobbyExitRequest ExitRequest;
	FString ExitSDKResult;
	EOS_HPlatform ExitPlatform = nullptr;
	TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> ExitPlatformOwner;
	TSharedPtr<struct FEEOSLateLobbyCleanup> ExitDrain;
	uint64 ExitClosedNotificationId = 0;
	int32 ExpectedNativeExitCompletions = 0;
	int32 NativeExitCompletions = 0;
	FString CachedLobbyOwnerId;
	uint64 PromotionToken = 0;
	FString PromotionLobbyId;
	bool bPromotionPending = false;
	bool bShutdownFlushed = false;
	bool bDeinitialized = false;
	FTSTicker::FDelegateHandle LobbyOwnerTickerHandle;
	FString LastLobbyJoinError;
	int64 LastStallWarningRequest = 0;
	bool bShuttingDown = false;
	FDelegateHandle NetworkFailureHandle;
	FDelegateHandle TravelFailureHandle;
	FDelegateHandle DestroyLobbyCompleteHandle;
	FDelegateHandle UpdateLobbyCompleteHandle;

	// ── Subsystem-lifetime notification handles ──────────────────────────────
	// Bound once (in Initialize, or lazily via a 1 Hz retry ticker when the OSS isn't
	// loaded yet — losing the race must not leave member events dead all session), cleared
	// in Deinitialize. Handlers filter on LOBBY_SESSION_NAME (other named sessions also
	// raise these notifications).

	FDelegateHandle ParticipantJoinedHandle;
	FDelegateHandle ParticipantLeftHandle;
	FDelegateHandle SessionSettingsUpdatedHandle;
	FDelegateHandle ParticipantSettingsUpdatedHandle;

	/** Lifetime destroy listener for REMOTE lobby closure (owner destroyed the lobby /
	 *  backend closed it). Consumed only when no own leave/destroy op is in flight — the
	 *  handle-scoped listener takes precedence for our own operations. */
	FDelegateHandle LifetimeDestroyHandle;

	FTSTicker::FDelegateHandle NotificationRetryTickerHandle;

	/** Register all subsystem-lifetime notifications; returns true once registered. */
	bool TryRegisterLifetimeNotifications();
	/** Ticker body for the lazy registration retry; stops ticking on success. */
	bool TickRetryRegisterNotifications(float DeltaTime);

	// ── Search coordination ──────────────────────────────────────────────────

	/** The shared search coordinator (may be null during GameInstance teardown). */
	UEEOSSearchCoordinator* GetSearchCoordinator() const;
	/** Acquire the cross-subsystem search slot; false while any session/lobby search is in flight. */
	bool TryAcquireSearchSlot();
	/** Release the search slot if this subsystem holds it (safe to call on every terminal path). */
	void ReleaseSearchSlot();

	/** Settings staged for CreateLobby's destroy-then-create chain. */
	FOnlineSessionSettings PendingCreateLobbySettings;

	/** Which UpdateSession-driven operation is in flight — the engine's update completion
	 *  carries only the session name, so a single in-flight update is correlated by kind. */
	enum class EPendingLobbyUpdate : uint8 { None, LobbyAttribute, MemberAttribute, Joinability, Capacity };
	EPendingLobbyUpdate PendingUpdateKind = EPendingLobbyUpdate::None;
	FString PendingAttributeKey;
	FString PendingAttributeValue;
	FString PendingUpdateLobbyId;
	uint64 PendingUpdateGeneration = 0;
	int64 PendingUpdateRequestId = 0;
	bool bUpdateSubmissionRejected = false;
	TOptional<FOnlineSessionSetting> PreviousUpdateSetting;
	bool bPreviousVisibility = false;
	int32 PreviousPublicConnections = 0;
	int32 PreviousPrivateConnections = 0;
	bool bCreatedMemberEntry = false;
	FUniqueNetIdPtr PendingUpdateMember;
	IOnlineSessionPtr UpdateSessions;
	struct FQueuedLobbyUpdate
	{
		int64 RequestId = 0;
		FString LobbyId;
		uint64 Generation = 0;
		EPendingLobbyUpdate Kind = EPendingLobbyUpdate::None;
		FString Key, Value;
	};
	TArray<FQueuedLobbyUpdate> QueuedUpdates;
	TArray<int64> UpdateFollowers;
	TMap<int64, FEEOSOperationOutcome> UpdateOutcomeHistory;
	TMap<int64, FEEOSOperationOutcome> AcceptedUpdateMetadata;
	TMap<int64, double> AcceptedUpdateStartSeconds;
	TArray<int64> UpdateOutcomeOrder;
	void PublishLobbyUpdateOutcome(const FEEOSOperationOutcome& Outcome);
	IOnlineSessionPtr GetLobbySessions() const;
	bool AcquireLobbyMembership(FName Operation, const FString& TargetId = FString(), int64 RequestId = 0);
	bool SubmitLobbyCreation();
	void FinishLobbyCreation(bool bSuccess, EEOSOperationCode Code, const FString& Message, EEOSResultSource Source = EEOSResultSource::Plugin, const FString& NativeResult = FString());
	bool StartLobbyUpdate(EPendingLobbyUpdate Kind, const FString& Key, const FString& Value, int64 RequestId = 0);
	/** Starts the write, or queues it while another one is on its way. */
	bool WriteLobby(EPendingLobbyUpdate Kind, const FString& Key, const FString& Value);
	int64 EnqueueLobbyUpdate(EPendingLobbyUpdate Kind, const FString& Key, const FString& Value);
	void PumpLobbyUpdates();
	void CancelQueuedLobbyUpdates();
	void RollbackStagedLobbyUpdate();
	void EmitQueuedUpdateOutcome(const FQueuedLobbyUpdate& Request, EEOSOperationCode Code, const FString& Message);

	/** Bare PUIDs kicked by our own EOS_Lobby_KickMember call. The SDK completion is the single
	 *  OnLobbyMemberLeft source for those members; the engine's participant-left notification is
	 *  suppressed for the same PUID ONLY when its Reason is Kicked (a voluntary leave racing a
	 *  kick must still broadcast). Entries are removed by whichever of the two fires second, on
	 *  kick failure (only when still present — a consumed suppression is never "un-consumed"),
	 *  on member rejoin, and on lobby teardown. */
	TSet<FString> PendingKickedPuids;

	/** Bare PUIDs with an EOS_Lobby_KickMember call currently in flight (per-target guard —
	 *  double-kicking the same member would double-broadcast OnLobbyMemberLeft). */
	TSet<FString> InFlightKickPuids;

	/** Reset all local lobby state (does not touch delegate handles). Returns the lobby id
	 *  that was current before the reset. */
	FString ResetLobbyState();

	void HandleCreateSessionComplete(FName InSessionName, bool bWasSuccessful);
	void HandleFindSessionsComplete(bool bWasSuccessful);
	/** A create, join, exit or promotion is running, or an exit waits for a write. */
	bool IsMembershipChangeInFlight() const;
	/** The above, or a lobby write is running. */
	bool IsMembershipOperationInFlight() const;

	/** An accepted LeaveLobby or DestroyLobby that waits for the lobby write on its way: the native update
	 *  completion carries only the session name, so leaving first would leave its answer to the next lobby. */
	struct FWaitingExit
	{
		FName Operation;
		int64 RequestId = 0;
		FString LobbyId;
		bool bDestroy = false;
		int64 CallContext = 0;
		double AcceptedSeconds = 0.0;
	};
	TOptional<FWaitingExit> WaitingExit;
	bool RequestLobbyExit(FName Operation, bool bDestroy);
	bool BeginLobbyExit(FName Operation, bool bDestroy, int64 RequestId = 0);
	/** Starts the waiting exit once the write is answered, or once it has waited long enough. */
	void PumpWaitingExit();
	/** Answers an exit that did not start. */
	void FailLobbyExit(FName Operation, EEOSOperationCode Code, const FString& Message, const FString& LobbyId);
	/** Reports a lobby that ended by itself. This answers an exit that was still waiting for it, too. */
	void BroadcastLobbyEnded(bool bSuccess, const FString& LobbyId);
	/** Gives up on a lobby write that EOS does not answer. */
	void AbandonLobbyUpdate();
	void ClearActiveLobbyUpdate();

	bool StartLobbyExit(const IOnlineSessionPtr& Sessions, bool bDeleteBackend, FEEOSLobbyExitRequest::EContinuation Continuation);
	void HandleBackendLobbyDeleted(uint64 Token, const FString& LobbyId, bool bDeleted, const FString& SDKResult);
	void FinishLobbyExit(bool bNativeSuccess);
	void ObserveBackendLobbyClosed(const FString& LobbyId);
	void RemoveExitCloseNotification();
	void StartNativeLobbyCleanup(const IOnlineSessionPtr& Sessions);
	void HandlePromotionComplete(uint64 Token, uint64 Generation, const FString& LobbyId, const FString& MemberId, bool bSuccess);
	bool TickLobbyOwner(float DeltaTime);
	void RefreshLobbyOwner();
	bool UpdateCachedLobbyOwner(const FString& OwnerId);
	bool ShouldHandleLocalMemberRemoval() const;
	void ReconcileRemoteLobbyExit(const FNamedOnlineSession* Session, bool bWasSuccessful);
	bool BeginJoinLobby(const FOnlineSessionSearchResult& SearchResult);
	bool StartJoiningLobby();
	bool RefreshJoinTargetCapacity(const FString& ExistingLobbyId);
	void HandleJoinCapacityPreflight(int64 RequestId, const FString& ExistingLobbyId, const FEEOSCapacitySnapshot& Capacity, const FString& SDKResult);
	void FinishJoiningLobby(bool bSuccess, const FString& Error, EEOSOperationCode Code = EEOSOperationCode::NativeFailure,
		const FString& NativeResult = FString(), EEOSResultSource Source = EEOSResultSource::Plugin, const FString& SDKResult = FString());
	void RefreshLobbyState(const FNamedOnlineSession* Session);
	void HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error);
	/** World is null while a client is still connecting; NetDriver then tells whether the connection was ours. */
	void HandleConnectionFailure(UWorld* World, const UNetDriver* NetDriver, const TCHAR* Reason, const FString& Error);
	/** Whether our game instance is connecting through this driver and has not entered the host's world yet. */
	bool IsPendingConnection(const UNetDriver* NetDriver) const;
	bool ShouldLeaveAfterConnectionFailure(const UGameInstance* FailureGameInstance) const;
	friend struct FEEOSLobbyTestAccess;

	void HandleJoinSessionComplete(FName InSessionName, EOnJoinSessionCompleteResult::Type Result);
	void HandleDestroySessionComplete(FName InSessionName, bool bWasSuccessful);
	void HandleLifetimeSessionDestroyed(FName InSessionName, bool bWasSuccessful);
	void HandleUpdateLobbySessionComplete(FName InSessionName, bool bWasSuccessful);
	void HandleSessionParticipantJoined(FName InSessionName, const FUniqueNetId& UniqueId);
	void HandleSessionParticipantLeft(FName InSessionName, const FUniqueNetId& UniqueId, EOnSessionParticipantLeftReason Reason);
	void HandleSessionSettingsUpdated(FName InSessionName, const FOnlineSessionSettings& UpdatedSettings);
	void HandleParticipantSettingsUpdated(FName InSessionName, const FUniqueNetId& UniqueId, const FOnlineSessionSettings& UpdatedSettings);

	/** Rebuild CachedLobbyAttributes from the given settings; optionally broadcast
	 *  OnLobbyAttributeChanged for keys whose value actually changed. */
	void RefreshCachedLobbyAttributes(const FOnlineSessionSettings& InSettings, bool bBroadcastChanges);
};
