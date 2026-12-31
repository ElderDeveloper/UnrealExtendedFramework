// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Platform/EFLobbyTypes.h"
#include "Platform/EFPlatformProvider.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFLobbySubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFOnLobbyEntered, const FEFLobbyInfo&, Lobby);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFOnLobbyLeft, const FEFLobbyId&, LobbyId, EEFLobbyLeaveReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFOnLobbyUpdated, const FEFLobbyInfo&, Lobby);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFOnLobbyMember, const FEFLobbyMember&, Member);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFOnLobbyMemberLeft, const FEFLobbyMember&, Member, EEFLobbyLeaveReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFOnLobbyInvite, const FEFLobbyInvite&, Invite);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFOnLobbyServerAnnounced, const FString&, Address);

/**
 * One lobby API for every store: create, find and join lobbies, see who is in, invite friends and
 * send everyone to the game server. The same calls work on Steam and EOS, and in Play In Editor
 * without a store.
 *
 *     // Host
 *     FEFLobbySettings Settings;
 *     Settings.MaxMembers = 4;
 *     Settings.Attributes.Add(TEXT("MAP"), TEXT("Harbor"));
 *     UEFLobbySubsystem::Get(this)->CreateLobby(Settings, [](const FEFResult& Result, const FEFLobbyInfo& Lobby) { ... });
 *
 *     // Guest
 *     FEFLobbySearch Search;
 *     Search.Filters.Add(FEFLobbyFilter(TEXT("MAP"), TEXT("Harbor")));
 *     UEFLobbySubsystem::Get(this)->FindLobbies(Search, [](const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies) { ... });
 *
 * The local user is in one lobby at a time. Creating or joining another one leaves the first.
 *
 * - Every call answers its callback exactly once, on the game thread, never before the call returns.
 *   Callbacks may be empty.
 * - The events fire for every change, also the ones the local user made. GetCurrentLobby already
 *   shows the new state when they do.
 * - One create or join runs at a time; another one fails with Busy until it is done. LeaveLobby and
 *   CancelPendingEntry stop it.
 * - Players only find and join lobbies of the same LobbyVersion (Project Settings > Extended
 *   Framework > Extended Platform). A player the owner kicked cannot come back unless the owner
 *   invites them.
 * - The lobby gathers players; it does not connect them. The owner starts a game server and calls
 *   AnnounceServer, then every member calls TravelToServer from OnServerAnnounced.
 *
 * What a member publishes and which players leave is up to each player's own game, as on any store
 * without a server of yours in between. Check what matters on the game server.
 */
UCLASS()
class EXTENDEDFOUNDATION_API UEFLobbySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FOnResult = UEFPlatformProviderSubsystem::FOnResult;
	using FOnLobby = UEFPlatformProviderSubsystem::FOnLobby;
	using FOnLobbies = UEFPlatformProviderSubsystem::FOnLobbies;

	static UEFLobbySubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Finding and entering

	/** Creates a lobby with the local user as its owner. */
	void CreateLobby(const FEFLobbySettings& Settings, FOnLobby OnDone = nullptr);

	/** Finds public lobbies, without the user's own. The members of a result are not known, only their number. Searches run one after another. */
	void FindLobbies(const FEFLobbySearch& Search, FOnLobbies OnDone);

	/** Reads a lobby the user is not in, e.g. to show what an invite is about. Not every store can tell about every lobby. */
	void QueryLobby(const FEFLobbyId& LobbyId, FOnLobby OnDone);

	/**
	 * Joins a lobby from a search, an invite or a saved id. Fails with LobbyFull, LobbyLocked,
	 * LobbyKicked, VersionMismatch or NotFound (see EFPlatformResultCodes). If the store already
	 * released the old lobby, we try to rejoin it once. The caller still gets the target failure.
	 * Check GetCurrentLobby after the callback to see whether the old lobby could be restored.
	 */
	void JoinLobby(const FEFLobbyId& LobbyId, FOnLobby OnDone = nullptr);

	/** Joins the lobby with this join code. Case, spaces and dashes do not matter. */
	void JoinLobbyByCode(const FString& Code, FOnLobby OnDone = nullptr);

	/** Joins the lobby of GetAcceptedInvite. The invite is gone afterwards, unless no store can serve lobbies yet. */
	void JoinAcceptedInvite(FOnLobby OnDone = nullptr);

	/** Leaves the lobby and stops a create or join that is still running. Succeeds when there is nothing to leave. */
	void LeaveLobby(FOnResult OnDone = nullptr);

	/** Stops a create or join that is still running: it answers Cancelled, and the user ends up in no new lobby. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby")
	void CancelPendingEntry();

	// Changing the lobby (owner only)

	/** Writes lobby attributes; the others stay as they are. An empty value removes the attribute. See EFLobby for the limits. */
	void SetLobbyAttributes(const TMap<FString, FString>& Attributes, FOnResult OnDone = nullptr);

	void SetVisibility(EEFLobbyVisibility Visibility, FOnResult OnDone = nullptr);

	/** False lets nobody new in, not even with an invite, and hides the lobby from searches. */
	void SetJoinable(bool bJoinable, FOnResult OnDone = nullptr);

	/** Not below the number of players who are in. */
	void SetMaxMembers(int32 MaxMembers, FOnResult OnDone = nullptr);

	/**
	 * Removes a member and keeps them out until the owner invites them again. Answers once they are
	 * gone. Steam cannot remove anyone: there the member's own game leaves, so remove them from the game
	 * server as well.
	 */
	void KickMember(const FString& UserId, FOnResult OnDone = nullptr);

	/** Makes another member the owner. Not in a lobby that closes with its owner. */
	void PromoteMember(const FString& UserId, FOnResult OnDone = nullptr);

	/**
	 * Tells every member which server to join. With an empty Address it is this game itself: open the map
	 * with ?listen first, and use the store's net driver as GameNetDriver, so that members reach it
	 * through the store. Announcing again sends everyone again, also to the same address.
	 */
	void AnnounceServer(const FString& Address = FString(), FOnResult OnDone = nullptr);

	/** Takes the announcement back, e.g. after the match. */
	void ClearServer(FOnResult OnDone = nullptr);

	// Any member

	/** Writes attributes of the local user (ready, team, character); the others stay as they are. An empty value removes the attribute. */
	void SetMemberAttributes(const TMap<FString, FString>& Attributes, FOnResult OnDone = nullptr);

	/** Sends an invite through the store. Success means sent, not accepted. From the owner it also lets a kicked player in again. */
	void InviteUser(const FString& UserId, FOnResult OnDone = nullptr);

	/** Opens the store's own window for inviting friends. */
	void ShowInviteUI(FOnResult OnDone = nullptr);

	/**
	 * Sends the local user's game to the announced server. Options are added to the address ("?Name=Ada").
	 * Does nothing for the owner of a lobby whose server is their own game.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby")
	FEFResult TravelToServer(const FString& Options = TEXT(""));

	// The current lobby

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	bool IsInLobby() const { return Current.IsValid(); }

	/** The lobby the user is in, kept up to date. Not valid when they are in none. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	const FEFLobbyInfo& GetCurrentLobby() const { return Current; }

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	bool IsLobbyOwner() const;

	/** Where TravelToServer goes, or empty while the owner has announced nothing. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	FString GetServerAddress() const;

	/** A create or join is still running. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	bool IsEntering() const { return LiveEntry.Id != 0; }

	/** The invite the user accepted in the store's own UI and no lobby was joined for yet. Also set when the game was started from one. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	const FEFLobbyInvite& GetAcceptedInvite() const { return AcceptedInvite; }

	/** Forgets GetAcceptedInvite, e.g. when the user declines to leave their match for it. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby")
	void ClearAcceptedInvite();

	/** What lobbies are marked with, so that only games of the same version meet. */
	static FString GetLobbyVersion();

	// Events

	/** The user created or joined a lobby. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyEntered OnLobbyEntered;

	/** The user is out of the lobby. Kicked, Disconnected and Closed did not come from the user. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyLeft OnLobbyLeft;

	/** The lobby itself changed: attributes, visibility, size, joinable. Members have their own events. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyUpdated OnLobbyUpdated;

	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyMember OnMemberJoined;

	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyMemberLeft OnMemberLeft;

	/** A member's attributes or name changed. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyMember OnMemberUpdated;

	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyMember OnOwnerChanged;

	/** The owner announced a server. Call TravelToServer when the game is ready to go. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyServerAnnounced OnServerAnnounced;

	/** Somebody invited the user. Join with JoinLobby(Invite.LobbyId) from the game's own UI; the store's UI shows the invite too. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyInvite OnInviteReceived;

	/** The user accepted an invite or chose Join Game in the store's own UI. Call JoinAcceptedInvite when the game is ready, or turn on bJoinAcceptedInvites. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Lobby")
	FEFOnLobbyInvite OnInviteAccepted;

	// Called by UEFPlatformProviderSubsystem

	void HandleLobbyChanged(const FEFLobbyId& LobbyId);
	void HandleLobbyMemberLeft(const FEFLobbyId& LobbyId, const FString& UserId, EEFLobbyLeaveReason Reason);
	void HandleLobbyEnded(const FEFLobbyId& LobbyId, EEFLobbyLeaveReason Reason);
	void HandleInviteReceived(const FEFLobbyInvite& Invite);
	void HandleInviteAccepted(const FEFLobbyInvite& Invite);
	void HandleProviderShutdown(UEFPlatformProviderSubsystem& Provider);

private:
	friend class FEFLobbyCallsTest;
	using FProviderPtr = TWeakObjectPtr<UEFPlatformProviderSubsystem>;

	/** The create or join the game is waiting for. Id is 0 when there is none. */
	struct FLiveEntry
	{
		int64 Id = 0;
		FOnLobby OnDone;
		/** Taken before the native join. A refresh may notice the departure before the join answers. */
		FEFLobbyId PreviousId;
		FProviderPtr PreviousProvider;
		FString PreviousUserId;
		/** Set only for the single recovery attempt. Never turn a recovery into a successful switch. */
		TOptional<FEFResult> SwitchFailure;

		bool CanReturnWith(const UEFPlatformProviderSubsystem* Provider) const;
		void Answer(const FEFResult& Result, const FEFLobbyInfo& Lobby) const;
	};

	/** A create, join or leave. They run one at a time, in order. */
	struct FStep
	{
		TFunction<void()> Run;
		/** Answers the caller instead of running, when the subsystem shuts down first. */
		TFunction<void(const FEFResult& Result)> Abort;
	};

	struct FSearchRequest
	{
		int64 Id = 0;
		FProviderPtr Provider;
		FEFLobbySearch Search;
		/** Gets the lobbies as the provider returned them. */
		FOnLobbies OnDone;
	};

	/** A kick or promotion that was sent and is not visible in the lobby yet. */
	struct FMemberWait
	{
		FString UserId;
		/** True waits for UserId to be the owner, false for them to be gone. */
		bool bPromotion = false;
		double Deadline = 0.0;
		/** Answered at the deadline. */
		FEFResult Otherwise;
		FOnResult OnDone;
	};

	// Providers

	UEFPlatformProviderSubsystem* FindLobbyProvider(FEFResult& OutProblem) const;
	UEFPlatformProviderSubsystem* FindProviderOf(const FEFLobbyId& LobbyId, FEFResult& OutProblem) const;

	// Entering and leaving

	void EnqueueStep(TFunction<void()> Run, TFunction<void(const FEFResult& Result)> Abort = nullptr);
	void RunSteps();
	/** The running step is done; the next one starts on the next tick at the latest. */
	void FinishStep() { bStepRunning = false; }

	/** Makes OnDone the live entry and returns its id, or answers Busy and returns 0. */
	int64 BeginEntry(FOnLobby OnDone);
	bool IsLive(int64 EntryId) const { return EntryId != 0 && LiveEntry.Id == EntryId; }
	/** Answers the entry's caller, unless it was cancelled. */
	void AnswerEntry(int64 EntryId, const FEFResult& Result);
	/** AnswerEntry for a step that ends here. */
	void FinishEntry(int64 EntryId, const FEFResult& Result);

	void RunCreate(int64 EntryId, const FEFLobbySettings& Settings);
	void RunJoin(int64 EntryId, const FEFLobbyId& LobbyId);
	void RunJoinByCode(int64 EntryId, const FString& Code);
	void RunNativeJoin(int64 EntryId, FProviderPtr WeakProvider, const FString& LobbyId);
	void RunLeave(FOnResult OnDone);

	/** The provider answered a create or join: takes the lobby, or leaves it when it may not be kept. */
	void HandleEntryAnswer(int64 EntryId, FProviderPtr WeakProvider, const FEFResult& Result, const FString& LobbyId, bool bJoined);

	/** Why the local user may not be in this lobby, or success. Without bCheckRoom a full lobby passes, for a user who is in it. */
	FEFResult CheckAdmission(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw, bool bCheckRoom) const;

	void EnterLobby(UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw);
	/** Forgets the lobby and returns the kicks and promotions that were waiting. */
	TArray<FMemberWait> ResetLobby();
	/** The user is out of the lobby: forgets it and tells everyone. */
	void EndLobby(EEFLobbyLeaveReason Reason);
	/** EndLobby for a lobby the store still has the user in. */
	void WithdrawFromLobby(EEFLobbyLeaveReason Reason);

	// Searching

	void EnqueueSearch(FProviderPtr Provider, const FEFLobbySearch& Search, FOnLobbies OnDone);
	void RunNextSearch();
	void HandleSearchAnswer(int64 SearchId, const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies);

	/** Whether a lobby from the provider belongs in the results of Search. Stores differ in what they filter themselves. */
	bool IsSearched(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw, const FEFLobbySearch& Search) const;

	// Keeping up with the lobby

	/** Reads the lobby from the provider and reports what is new. */
	void RefreshLobby();
	void RefreshAfterWrite(const FEFResult& Result);
	/** Leaves new members out of Current for a moment when the store does not know their name yet, so that they are introduced with it. */
	void HoldBackNameless(const FEFLobbyInfo& Previous);
	void BroadcastChanges(const FEFLobbyInfo& Previous, bool bNewServer);
	/** Broadcasts OnServerAnnounced when the lobby has a server. */
	void AnnounceIfServer();

	/** Puts the local user's name on a lobby they got from its previous owner. */
	void TakeOverLobby(UEFPlatformProviderSubsystem& Provider);

	/** Answers kicks and promotions that are visible now or have waited too long. */
	void CheckMemberWaits();

	bool Tick(float DeltaTime);
	void EnsureTicker();

	// Writing

	/** The current lobby's provider, or null after answering OnDone with why Operation cannot run. */
	UEFPlatformProviderSubsystem* RequireLobby(const TCHAR* Operation, bool bOwnerOnly, const FOnResult& OnDone);

	/** Sends Update for the current lobby. GetCurrentLobby shows it before OnDone hears about it. */
	void WriteLobby(UEFPlatformProviderSubsystem& Provider, const FEFLobbyUpdate& Update, FOnResult OnDone);
	void WriteAccess(UEFPlatformProviderSubsystem& Provider, EEFLobbyVisibility Visibility, bool bJoinable, FOnResult OnDone);
	void WaitForMember(const FString& UserId, bool bPromotion, const FEFResult& Otherwise, FOnResult OnDone);

	/** An EF_ attribute as this game wrote it last, even when the store does not show it yet. */
	FString GetReserved(const TCHAR* Key) const;

	/** The lobby the user is in, as the game sees it. */
	FEFLobbyInfo Current;
	/** Its EF_ attributes. */
	TMap<FString, FString> CurrentReserved;
	FProviderPtr CurrentProvider;
	/** Changes with every lobby entered or left, so code that broadcasts notices a listener that left. */
	int32 LobbySerial = 0;
	bool bRefreshWanted = false;
	bool bRefreshing = false;
	double LastRefreshTime = 0.0;
	/** The provider reported the lobby's end; the next tick acts on it. */
	TOptional<EEFLobbyLeaveReason> ReportedEnd;
	/** Why members left, from the provider, until the refresh that finds them gone. */
	TMap<FString, EEFLobbyLeaveReason> LeaveReasons;
	/** New members whose names are not known yet, by when they were first seen. */
	TMap<FString, double> NamelessSince;
	TArray<FMemberWait> MemberWaits;

	/**
	 * EF_ attributes on their way to the store. Two kicks in a row both extend the same list, so the
	 * second must start from what the first wrote.
	 */
	struct FReservedWrite
	{
		FString Value;
		int64 WriteId = 0;
	};
	TMap<FString, FReservedWrite> ReservedWrites;
	int64 LastWriteId = 0;

	FLiveEntry LiveEntry;
	int64 LastEntryId = 0;
	TArray<FStep> Steps;
	bool bStepRunning = false;

	TArray<FSearchRequest> Searches;
	/** The search the provider works on, the first of Searches, or 0. */
	int64 RunningSearchId = 0;
	int64 LastSearchId = 0;

	FEFLobbyInvite AcceptedInvite;
	/** Whether bJoinAcceptedInvites still has to join it. */
	bool bAutoJoinInvite = false;

	FTSTicker::FDelegateHandle TickerHandle;
	int32 StatusHandle = 0;
	bool bReady = false;
};
