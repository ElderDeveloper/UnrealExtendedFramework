// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFLobbyAsyncActions.h"
#include "Platform/EFLobbySubsystem.h"
#include "EFLobbyTestListener.generated.h"

/** Writes down what a lobby subsystem or node reports, one line per event. For the foundation's lobby tests; not for use in games. */
UCLASS()
class UEFLobbyTestListener : public UObject
{
	GENERATED_BODY()

public:
	TArray<FString> Events;

	/** Called for every line, e.g. to leave the lobby from inside an event. */
	TFunction<void(const FString& Line)> OnLine;

	/** The Local provider numbers the players of one process: the second one's id ends with -2. */
	static FString NameOf(const FString& UserId)
	{
		return UserId.EndsWith(TEXT("-2")) ? TEXT("Ben") : UserId.EndsWith(TEXT("-3")) ? TEXT("Cem") : TEXT("Ada");
	}

	void Listen(UEFLobbySubsystem& Lobbies)
	{
		Lobbies.OnLobbyEntered.AddDynamic(this, &UEFLobbyTestListener::HandleEntered);
		Lobbies.OnLobbyLeft.AddDynamic(this, &UEFLobbyTestListener::HandleLeft);
		Lobbies.OnLobbyUpdated.AddDynamic(this, &UEFLobbyTestListener::HandleUpdated);
		Lobbies.OnMemberJoined.AddDynamic(this, &UEFLobbyTestListener::HandleMemberJoined);
		Lobbies.OnMemberLeft.AddDynamic(this, &UEFLobbyTestListener::HandleMemberLeft);
		Lobbies.OnMemberUpdated.AddDynamic(this, &UEFLobbyTestListener::HandleMemberUpdated);
		Lobbies.OnOwnerChanged.AddDynamic(this, &UEFLobbyTestListener::HandleOwnerChanged);
		Lobbies.OnServerAnnounced.AddDynamic(this, &UEFLobbyTestListener::HandleServer);
		Lobbies.OnInviteReceived.AddDynamic(this, &UEFLobbyTestListener::HandleInviteReceived);
		Lobbies.OnInviteAccepted.AddDynamic(this, &UEFLobbyTestListener::HandleInviteAccepted);
	}

	UFUNCTION()
	void HandleEntered(const FEFLobbyInfo& Lobby) { Add(TEXT("entered")); }

	UFUNCTION()
	void HandleLeft(const FEFLobbyId& LobbyId, EEFLobbyLeaveReason Reason) { Add(FString(TEXT("out ")) + EFLobby::ReasonToString(Reason)); }

	UFUNCTION()
	void HandleUpdated(const FEFLobbyInfo& Lobby) { Add(TEXT("updated")); }

	UFUNCTION()
	void HandleMemberJoined(const FEFLobbyMember& Member) { Add(TEXT("+") + NameOf(Member.UserId) + (Member.DisplayName.IsEmpty() ? TEXT(" without a name") : TEXT(""))); }

	UFUNCTION()
	void HandleMemberLeft(const FEFLobbyMember& Member, EEFLobbyLeaveReason Reason) { Add(TEXT("-") + NameOf(Member.UserId) + TEXT(" ") + EFLobby::ReasonToString(Reason)); }

	UFUNCTION()
	void HandleMemberUpdated(const FEFLobbyMember& Member) { Add(TEXT("member ") + NameOf(Member.UserId)); }

	UFUNCTION()
	void HandleOwnerChanged(const FEFLobbyMember& Member) { Add(TEXT("owner ") + NameOf(Member.UserId)); }

	UFUNCTION()
	void HandleServer(const FString& Address) { Add(TEXT("server ") + Address); }

	UFUNCTION()
	void HandleInviteReceived(const FEFLobbyInvite& Invite) { Add(TEXT("invite from ") + NameOf(Invite.FromUserId)); }

	UFUNCTION()
	void HandleInviteAccepted(const FEFLobbyInvite& Invite) { Add(TEXT("accepted")); }

	// Nodes

	UFUNCTION()
	void HandleNodeLobby(const FEFLobbyInfo& Lobby) { Add(TEXT("node success")); }

	UFUNCTION()
	void HandleNodeFailure(const FEFResult& Result) { Add(TEXT("node ") + Result.Code); }

	/** The lines so far, joined, and starts over. */
	FString Take()
	{
		const FString Lines = FString::Join(Events, TEXT(", "));
		Events.Reset();
		return Lines;
	}

private:
	void Add(const FString& Line)
	{
		Events.Add(Line);
		if (OnLine)
		{
			OnLine(Line);
		}
	}
};
