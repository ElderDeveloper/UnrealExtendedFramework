// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFPlatformProvider.h"
#include "Sessions/EEOSLobbyNative.h"
#include "Shared/EEOSTypes.h"
#include "EEOSPlatformLobbies.generated.h"

class FOnlineSessionSearchResult;
class UEEOSLobbySubsystem;
class UEEOSPlatformProvider;
class UEEOSSessionSubsystem;
class UEEOSUISubsystem;

/**
 * The lobbies of the "EOS" platform provider: carries the provider's lobby calls to UEEOSLobbySubsystem
 * and tells the provider what EOS reports about the lobby. The lobby is the one of the lobby subsystem,
 * so its voice chat and its Blueprint calls work on it too.
 *
 * Where EOS differs from other stores:
 * - The lobby subsystem does one thing at a time and refuses the next. Calls wait here until it is free.
 * - Friends-only needs an Epic account, because friends are part of those. Without one the lobby is
 *   invite only.
 * - A lobby is joined with a native search result. An id alone is looked up first.
 * - EOS compares text for equality only the way the lobby subsystem searches; other filters are applied
 *   to a larger search.
 * - Writes are sent one after the other. Those that wait go out together, because EOS limits how many
 *   requests a player makes per minute.
 */
UCLASS()
class UNREALEXTENDEDEOS_API UEEOSPlatformLobbies : public UObject
{
	GENERATED_BODY()

public:
	using FOnResult = UEFPlatformProviderSubsystem::FOnResult;
	using FOnLobby = UEFPlatformProviderSubsystem::FOnLobby;
	using FOnLobbies = UEFPlatformProviderSubsystem::FOnLobbies;

	/** Listens to the subsystems until Stop. The provider owns this object. */
	void Start(UEEOSPlatformProvider& InProvider, UEEOSLobbySubsystem* InLobbies, UEEOSSessionSubsystem* InSessions, UEEOSUISubsystem* InUI);

	/** Leaves the lobby and answers the calls still pending with Cancelled. */
	void Stop();

	/** Starts the calls that wait and answers those EOS did not. */
	void Tick();

	int32 GetPendingCallCount() const { return Calls.Num(); }

	// The provider's lobby calls. EOS is up and the user has a Product User ID.

	void Create(const FEFLobbySettings& Settings, FOnLobby OnDone);
	void Find(const FEFLobbySearch& Search, FOnLobbies OnDone);
	void Query(const FString& LobbyId, FOnLobby OnDone);
	void Join(const FString& LobbyId, FOnLobby OnDone);
	void Leave(const FString& LobbyId, FOnResult OnDone);
	void Update(const FString& LobbyId, const FEFLobbyUpdate& Changes, FOnResult OnDone);
	void SetMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone);
	void Kick(const FString& LobbyId, const FString& UserId, FOnResult OnDone);
	void Promote(const FString& LobbyId, const FString& UserId, FOnResult OnDone);
	void Invite(const FString& LobbyId, const FString& UserId, FOnResult OnDone);
	void ShowInviteUI(const FString& LobbyId, FOnResult OnDone);
	bool Get(const FString& LobbyId, FEFLobbyInfo& OutLobby) const;

	/**
	 * What to pass to ClientTravel to reach the game of HostUserId, which listens on Port. EngineAddress
	 * is what the online subsystem resolves the lobby to. Its form changes with the engine
	 * ("EOS:<id>:GameNetDriver:97" up to 5.6, "[EOS:<id>]" since 5.7), so it serves as the pattern.
	 */
	static FString MakeTravelAddress(const FString& EngineAddress, const FString& HostUserId, int32 Port);

	/** Why something did not work, in the platform layer's terms. */
	static FEFResult MakeProblem(const FEEOSOperationOutcome& Outcome);

private:
	friend class FEEOSLobbyVisibilityTest;

	enum class ECall : uint8
	{
		Create,
		Join,
		Leave,
		Find,
		Query,
		Write,
		Kick,
		Promote,
		Invite
	};

	struct FCall
	{
		/** EFCallContext the EOS request runs under, where its answer comes back under the same one. */
		int64 Id = 0;
		ECall Kind = ECall::Create;
		FString LobbyId;
		/** The member to kick or promote, or the user to invite. */
		FString UserId;
		FEFLobbySettings Settings;
		/** A create is still pending while EOS confirms the permission of this membership. */
		int64 CreatedGeneration = INDEX_NONE;
		EEOSLobbyPermission RequestedPermission = EEOSLobbyPermission::Unknown;
		FEFLobbySearch Search;
		double DeadlineSeconds = 0.0;
		/** EOS has the request. Until then the next tick tries to start it. */
		bool bStarted = false;
		/** Joins that found the lobby changed since the last look at it. */
		int32 StaleJoins = 0;
		FOnLobby OnLobby;
		FOnLobbies OnLobbies;
		FOnResult OnResult;
	};

	/** A lobby that can be joined, because EOS showed it to this user. */
	struct FKnownLobby
	{
		FString LobbyId;
		TSharedPtr<const FOnlineSessionSearchResult> Native;
		double SeenSeconds = 0.0;
		/** From an invite the user accepted. EOS may show the lobby to them in no other way. */
		bool bInvited = false;
		/** From a search or an invite, and no query has answered with it yet. The next query looks again. */
		bool bNews = false;
	};

	/** Changes that go to EOS in one request, and the calls that made them. */
	struct FWrite
	{
		FEEOSLobbyChanges Changes;
		TArray<int64> CallIds;
	};

	// Calls

	FCall& AddCall(ECall Kind, const FString& LobbyId);
	FCall* FindCall(int64 Id);
	bool TakeCall(int64 Id, FCall& OutCall);
	/** Takes the call of this kind whose answer is being broadcast now. */
	bool TakeAnsweredCall(ECall Kind, FCall& OutCall);
	/** Whether the user is on the way out of the current lobby by their own choice. */
	bool IsMoving() const;
	/** Hands the call to EOS, unless that has to wait for something else. */
	void StartCall(int64 Id);
	/** The lobby subsystem refused the call without an answer: tries again later when it is busy, or fails the call. */
	void HandleRefused(int64 Id, int64 LastRejection);
	int64 GetLastRejection() const;
	static void Answer(const FCall& Call, const FEFResult& Result, const FEFLobbyInfo& Lobby = FEFLobbyInfo());
	/** Answers the call with Id, if it is still pending. */
	void FinishCall(int64 Id, const FEFResult& Result);
	/** A create or join that nobody waits for any more ended: leaves the lobby again when the user got in. */
	void LeaveAbandoned(bool bEntered, const FString& LobbyId, bool bCreated);

	bool IsCreatedLobby(const FCall& Call) const;
	static bool ConfirmsPermission(const FCall& Call, const FEEOSLobbyDetails& Details);
	void CloseUnconfirmed(const FCall& Call);
	void FinishCreate(int64 Id, const FEFResult& Result, const FEEOSLobbyDetails& Details);

	void StartCreate(int64 Id);
	void StartJoin(int64 Id);
	void StartLeave(int64 Id);
	void StartFind(int64 Id);
	void StartLookup(int64 Id);
	void StartKick(int64 Id);
	void StartPromote(int64 Id);
	void HandleLookup(int64 Id, const FOnlineSessionSearchResult* Result);

	// Writing

	/** Queues Changes for the current lobby. */
	void Write(const FString& LobbyId, const FEEOSLobbyChanges& Changes, FWrite& Queue, FOnResult OnDone);
	void SendWrites();
	void HandleWritten(uint64 Token, const TArray<int64>& CallIds, const FEEOSOperationOutcome& Outcome);

	// The lobby

	/** Makes LobbyId the one the user is in; empty for none. */
	void Enter(const FString& LobbyId, bool bInClosesWithOwner = false);
	/** A create or join failed. Ends the current lobby when the user is out of it by now. */
	void CheckCurrent();
	/** The user is out of their lobby without having left it. */
	void HandleEnded(EEFLobbyLeaveReason Reason);
	/** The current lobby when LobbyId names it; otherwise answers OnDone with a failure. */
	bool RequireCurrent(const FString& LobbyId, const FOnResult& OnDone) const;
	EEOSLobbyPermission ToPermission(EEFLobbyVisibility Visibility) const;
	FEFLobbyInfo MakeInfo(const FEEOSLobbyDetails& Details) const;
	FEFLobbyInfo MakeInfo(const FOnlineSessionSearchResult& Native) const;

	FKnownLobby& Remember(const FOnlineSessionSearchResult& Native, bool bInvited = false);
	/** EOS does not show the lobby any more. Keeps one from an invite. */
	void Forget(const FString& LobbyId);
	/** A lobby EOS showed at most MaxAgeSeconds ago. */
	FKnownLobby* FindKnown(const FString& LobbyId, double MaxAgeSeconds);
	/** A lobby as a join can use it: from a search not long ago, or from an invite. */
	const FKnownLobby* FindJoinable(const FString& LobbyId);

	UFUNCTION()
	void HandleLobbyCreated(bool bSuccess, const FString& LobbyId);

	UFUNCTION()
	void HandleLobbyJoined(bool bSuccess, const FString& LobbyId);

	UFUNCTION()
	void HandleLobbyDestroyed(bool bSuccess, const FString& LobbyId);

	UFUNCTION()
	void HandleLobbiesFound(const TArray<FEEOSSessionSearchResult>& Results);

	UFUNCTION()
	void HandlePromotionComplete(bool bSuccess, const FString& MemberId);

	UFUNCTION()
	void HandleInviteAccepted(const FEEOSSessionInvite& Invite);

	void HandleLobbyEvent(const FEEOSLobbyEvent& Event);

	TWeakObjectPtr<UEEOSPlatformProvider> Provider;
	TWeakObjectPtr<UEEOSLobbySubsystem> Lobbies;
	TWeakObjectPtr<UEEOSSessionSubsystem> Sessions;
	TWeakObjectPtr<UEEOSUISubsystem> UI;
	FDelegateHandle EventHandle;

	/** Oldest first. */
	TArray<FCall> Calls;
	/** Creates and joins that timed out. When EOS answers them after all, the user must leave that lobby again. */
	TArray<int64> AbandonedCalls;
	/** The call that FindLobbyById runs for. */
	int64 LookupCall = 0;

	/** The lobby the user is in, when it was made or joined here. */
	FString Current;
	bool bClosesWithOwner = false;
	/** The lobby subsystem is out of Current. EOS says why a moment later. */
	bool bOutOfCurrent = false;
	/** Why EOS ended Current while the user was moving to another lobby. Matters when the move fails. */
	TOptional<EEFLobbyLeaveReason> EndReason;

	/** What the owner writes, and what every member does. Apart, so that EOS refusing one does not take the other with it. */
	FWrite LobbyWrites;
	FWrite MemberWrites;
	/** The write EOS has; 0 when there is none. */
	uint64 ActiveWrite = 0;
	uint64 LastWrite = 0;
	double WriteDeadlineSeconds = 0.0;

	/** Newest last. */
	TArray<FKnownLobby> KnownLobbies;
	/** Who sent the last invite to a lobby, by its id. EOS does not repeat it when the user accepts. */
	TMap<FString, FString> InviteSenders;
};
