// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Matchmaking/ESteamMatchmakingSubsystem.h"
#include "Platform/EFPlatformProvider.h"
#include "Shared/ESteamTypes.h"
#include "ESteamPlatformLobbies.generated.h"

class UESteamFriendsSubsystem;
class UESteamPlatformProvider;
class UESteamUtilsSubsystem;

/**
 * The lobbies of the "Steam" platform provider: carries the provider's lobby calls to
 * UESteamMatchmakingSubsystem and tells the provider what Steam reports about the lobby. Lobbies that
 * something else makes with the same Steam account, such as the online subsystem, are left alone.
 *
 * Where Steam differs from other stores:
 * - A user is in one lobby at a time, so the last one is left before the next is created or joined.
 * - Nobody can be removed. A kick succeeds at once, and the lobby layer's list of kicked players makes
 *   the member's own game leave.
 * - The keys of a member's attributes cannot be listed, so every member publishes them too (KeysKey).
 * - Only members are told who owns a lobby and who is in it.
 */
UCLASS()
class UNREALEXTENDEDSTEAM_API UESteamPlatformLobbies : public UObject
{
	GENERATED_BODY()

public:
	using FOnResult = UEFPlatformProviderSubsystem::FOnResult;
	using FOnLobby = UEFPlatformProviderSubsystem::FOnLobby;
	using FOnLobbies = UEFPlatformProviderSubsystem::FOnLobbies;

	/** Most players Steam allows in one lobby. */
	static constexpr int32 MaxMembers = 250;

	/** Listens to the subsystems until Stop. The provider owns this object. */
	void Start(UESteamPlatformProvider& InProvider, UESteamMatchmakingSubsystem* InMatchmaking, UESteamFriendsSubsystem* InFriends, UESteamUtilsSubsystem* InUtils);

	/** Leaves the lobby and answers the calls still pending with Cancelled. */
	void Stop();

	/** The Steam client shut down: the lobby is gone and nothing pending will be answered. */
	void HandleSteamShutdown();

	/** Answers calls Steam did not. */
	void TickTimeouts();

	int32 GetPendingCallCount() const { return Calls.Num(); }

	// The provider's lobby calls. Steam is up and the user is logged on.

	void Create(const FEFLobbySettings& Settings, FOnLobby OnDone);
	void Find(const FEFLobbySearch& Search, FOnLobbies OnDone);
	void Query(const FString& LobbyId, FOnLobby OnDone);
	void Join(const FString& LobbyId, FOnLobby OnDone);
	void Leave(const FString& LobbyId, FOnResult OnDone);
	void Update(const FString& LobbyId, const FEFLobbyUpdate& Changes, FOnResult OnDone);
	void SetMemberAttributes(const FString& LobbyId, const TMap<FString, FString>& Attributes, FOnResult OnDone);
	void Promote(const FString& LobbyId, const FString& UserId, FOnResult OnDone);
	void Invite(const FString& LobbyId, const FString& UserId, FOnResult OnDone);
	void ShowInviteUI(const FString& LobbyId, FOnResult OnDone);
	bool Get(const FString& LobbyId, FEFLobbyInfo& OutLobby) const;

	/** The lobby in "+connect_lobby <id>", which Steam adds to the command line of a game it starts from an invite. Not valid without one. */
	static FESteamId FindLobbyOnCommandLine(const TCHAR* CommandLine);

	/** Why Steam did not let the user in, in the platform layer's terms. */
	static FEFResult MakeEnterProblem(EESteamLobbyEnterResponse Response);

private:
	enum class ECall : uint8
	{
		Create,
		Join,
		Query,
		Find
	};

	struct FCall
	{
		/** EFCallContext the Steam request runs under; its answer comes back under the same one. */
		int64 Id = 0;
		ECall Kind = ECall::Create;
		/** The lobby to join or query. */
		FESteamId LobbyId;
		/** The lobby to create. */
		FEFLobbySettings Settings;
		double DeadlineSeconds = 0.0;
		FOnLobby OnLobby;
		FOnLobbies OnLobbies;
	};

	FCall& AddCall(ECall Kind, float TimeoutSeconds);
	bool TakeCall(int64 Id, FCall& OutCall);
	/** Takes the call of this kind whose answer is being broadcast now. */
	bool TakeAnsweredCall(ECall Kind, FCall& OutCall);
	/** Fails the call with Id, if it is still pending. */
	void FailCall(int64 Id, const FEFResult& Result);
	void FailAllCalls(const FEFResult& Result);
	static void Answer(const FCall& Call, const FEFResult& Result, const FEFLobbyInfo& Lobby = FEFLobbyInfo());

	/** Makes Lobby the one the user is in. */
	void Enter(FESteamId Lobby);
	void LeaveCurrent();
	/** The user is out of their lobby without having left it. */
	void HandleEnded(EEFLobbyLeaveReason Reason);

	/** The user's lobby when LobbyId names it; otherwise answers OnDone with a failure. */
	bool RequireCurrent(const FString& LobbyId, const FOnResult& OnDone) const;

	/** Answers the queries for Lobby. */
	void AnswerQueries(FESteamId Lobby, bool bFound);

	FEFLobbyInfo MakeInfo(FESteamId Lobby, bool bWithMembers) const;

	UFUNCTION()
	void HandleLobbyCreated(bool bSuccess, FESteamId LobbyId);

	UFUNCTION()
	void HandleLobbyEntered(bool bSuccess, FESteamId LobbyId);

	UFUNCTION()
	void HandleLobbyListReceived(bool bSuccess, const TArray<FESteamId>& Lobbies);

	UFUNCTION()
	void HandleLobbyDataUpdated(FESteamId LobbyId, FESteamId MemberId, bool bSuccess);

	UFUNCTION()
	void HandleLobbyMemberStateChanged(FESteamId LobbyId, FESteamId UserId, bool bEntered, EESteamChatMemberStateChange StateChange);

	UFUNCTION()
	void HandleLobbyKicked(FESteamId LobbyId, FESteamId AdminId, bool bKickedDueToDisconnect);

	UFUNCTION()
	void HandleLobbyInviteReceived(FESteamId FriendId, FESteamId LobbyId);

	UFUNCTION()
	void HandleLobbyJoinRequested(FESteamId LobbyId, FESteamId FriendId);

	UFUNCTION()
	void HandlePersonaStateChanged(FESteamId SteamId, int32 ChangeFlags);

	TWeakObjectPtr<UESteamPlatformProvider> Provider;
	TWeakObjectPtr<UESteamMatchmakingSubsystem> Matchmaking;
	TWeakObjectPtr<UESteamFriendsSubsystem> Friends;
	TWeakObjectPtr<UESteamUtilsSubsystem> Utils;

	TArray<FCall> Calls;
	/** Creates and joins that timed out. When Steam answers them after all, the user must leave that lobby again. */
	TArray<int64> AbandonedCalls;

	/** The lobby the user is in, when it was made or joined here. */
	FESteamId Current;
	/** Keys of the member attributes the user has set in it. */
	TArray<FString> MemberKeys;
	/** Members whose names Steam was asked for. Written from const Get. */
	mutable TSet<FESteamId> RequestedNames;
};
