// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Platform/EFLobbySubsystem.h"
#include "Platform/EFLobbyTypes.h"
#include "Platform/EFPlatformAsyncActions.h"
#include "EFLobbyAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFLobbyPin, const FEFLobbyInfo&, Lobby);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFLobbiesPin, const TArray<FEFLobbyInfo>&, Lobbies);

/** Nodes that end with one lobby: create, join, query. */
UCLASS()
class EXTENDEDFOUNDATION_API UEFAsyncLobby : public UEFPlatformAsyncQueryBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FEFLobbyPin OnSuccess;

	/** Creates a lobby with the local user as its owner. Leaves the lobby they are in. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Create Lobby", AutoCreateRefTerm = "Settings"))
	static UEFAsyncLobby* CreateLobby(UObject* WorldContextObject, const FEFLobbySettings& Settings, float TimeoutSeconds = 60.f);

	/** Joins a lobby from Find Lobbies, an invite or a saved id. On Failure, the result's Code tells why: LobbyFull, LobbyLocked, LobbyKicked, VersionMismatch, NotFound. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Join Lobby"))
	static UEFAsyncLobby* JoinLobby(UObject* WorldContextObject, const FEFLobbyId& LobbyId, float TimeoutSeconds = 60.f);

	/** Joins the lobby with this join code (Use Join Code in the lobby's settings). Case, spaces and dashes do not matter. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Join Lobby By Code"))
	static UEFAsyncLobby* JoinLobbyByCode(UObject* WorldContextObject, const FString& Code, float TimeoutSeconds = 60.f);

	/** Joins the lobby whose invite the user accepted in the store's own UI (On Invite Accepted, Get Accepted Invite). */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Join Accepted Lobby Invite"))
	static UEFAsyncLobby* JoinAcceptedLobbyInvite(UObject* WorldContextObject, float TimeoutSeconds = 60.f);

	/** Reads a lobby the user is not in, e.g. to show what an invite is about. Not every store can tell about every lobby. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Query Lobby"))
	static UEFAsyncLobby* QueryLobby(UObject* WorldContextObject, const FEFLobbyId& LobbyId, float TimeoutSeconds = 30.f);

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;

private:
	using FCall = TFunction<void(UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnLobby OnDone)>;

	static UEFAsyncLobby* Make(UObject* WorldContextObject, float TimeoutSeconds, bool bInEntersLobby, FCall InCall);

	FCall Call;
	/** Creating and joining stop when the node is cancelled, so the user does not end up in a lobby nobody waits for. */
	bool bEntersLobby = false;
};

UCLASS()
class EXTENDEDFOUNDATION_API UEFAsyncFindLobbies : public UEFPlatformAsyncQueryBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FEFLobbiesPin OnSuccess;

	/** Finds public lobbies that match every filter. An empty result is a success. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Find Lobbies", AutoCreateRefTerm = "Search"))
	static UEFAsyncFindLobbies* FindLobbies(UObject* WorldContextObject, const FEFLobbySearch& Search, float TimeoutSeconds = 60.f);

protected:
	virtual void ExecuteAction() override;

private:
	FEFLobbySearch RequestedSearch;
};

/** Nodes that change the lobby the user is in and report only success or failure. */
UCLASS()
class EXTENDEDFOUNDATION_API UEFAsyncLobbyWrite : public UEFPlatformAsyncWriteBase
{
	GENERATED_BODY()

public:
	/** Leaves the lobby and stops a create or join that is still running. Succeeds when there is nothing to leave. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Leave Lobby"))
	static UEFAsyncLobbyWrite* LeaveLobby(UObject* WorldContextObject, float TimeoutSeconds = 30.f);

	/** Owner only. Writes lobby attributes; the others stay as they are. An empty value removes the attribute. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Set Lobby Attributes"))
	static UEFAsyncLobbyWrite* SetLobbyAttributes(UObject* WorldContextObject, const TMap<FString, FString>& Attributes, float TimeoutSeconds = 30.f);

	/** Writes attributes of the local user (ready, team, character); the others stay as they are. An empty value removes the attribute. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Set Lobby Member Attributes"))
	static UEFAsyncLobbyWrite* SetLobbyMemberAttributes(UObject* WorldContextObject, const TMap<FString, FString>& Attributes, float TimeoutSeconds = 30.f);

	/** Owner only. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Set Lobby Visibility"))
	static UEFAsyncLobbyWrite* SetLobbyVisibility(UObject* WorldContextObject, EEFLobbyVisibility Visibility, float TimeoutSeconds = 30.f);

	/** Owner only. False lets nobody new in, not even with an invite, and hides the lobby from searches. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Set Lobby Joinable"))
	static UEFAsyncLobbyWrite* SetLobbyJoinable(UObject* WorldContextObject, bool bJoinable, float TimeoutSeconds = 30.f);

	/** Owner only. Not below the number of players who are in. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Set Lobby Max Members"))
	static UEFAsyncLobbyWrite* SetLobbyMaxMembers(UObject* WorldContextObject, int32 MaxMembers, float TimeoutSeconds = 30.f);

	/** Owner only. Removes a member and keeps them out until the owner invites them again. Remove them from the game server as well. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Kick Lobby Member"))
	static UEFAsyncLobbyWrite* KickLobbyMember(UObject* WorldContextObject, const FString& UserId, float TimeoutSeconds = 30.f);

	/** Owner only. Makes another member the owner. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Promote Lobby Member"))
	static UEFAsyncLobbyWrite* PromoteLobbyMember(UObject* WorldContextObject, const FString& UserId, float TimeoutSeconds = 30.f);

	/** Owner only. Tells every member which server to join (On Server Announced). An empty address is this game itself, opened with ?listen. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Announce Lobby Server"))
	static UEFAsyncLobbyWrite* AnnounceLobbyServer(UObject* WorldContextObject, const FString& Address, float TimeoutSeconds = 30.f);

	/** Owner only. Takes the announced server back, e.g. after the match. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Clear Lobby Server"))
	static UEFAsyncLobbyWrite* ClearLobbyServer(UObject* WorldContextObject, float TimeoutSeconds = 30.f);

	/** Sends an invite through the store. Success means sent, not accepted. From the owner it also lets a kicked player in again. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Invite To Lobby"))
	static UEFAsyncLobbyWrite* InviteToLobby(UObject* WorldContextObject, const FString& UserId, float TimeoutSeconds = 30.f);

	/** Opens the store's own window for inviting friends. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Lobby", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Show Lobby Invite UI"))
	static UEFAsyncLobbyWrite* ShowLobbyInviteUI(UObject* WorldContextObject, float TimeoutSeconds = 30.f);

protected:
	virtual void ExecuteAction() override;

private:
	using FCall = TFunction<void(UEFLobbySubsystem& Lobbies, UEFLobbySubsystem::FOnResult OnDone)>;

	static UEFAsyncLobbyWrite* Make(UObject* WorldContextObject, float TimeoutSeconds, FCall InCall);

	FCall Call;
};

UCLASS(meta = (ScriptName = "EFLobbyLibrary"))
class EXTENDEDFOUNDATION_API UEFLobbyLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** One of the lobby's attributes, or Default when it does not have it. The key's case does not matter. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	static FString GetLobbyAttribute(const FEFLobbyInfo& Lobby, const FString& Key, const FString& Default) { return Lobby.GetAttribute(Key, Default); }

	/** One of the player's attributes, or Default when they did not publish it. The key's case does not matter. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	static FString GetLobbyMemberAttribute(const FEFLobbyMember& Member, const FString& Key, const FString& Default) { return Member.GetAttribute(Key, Default); }

	/** Places left in the lobby. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	static int32 GetLobbyOpenSlots(const FEFLobbyInfo& Lobby) { return Lobby.GetOpenSlots(); }

	/** The player with this id, when they are in the lobby. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	static bool FindLobbyMember(const FEFLobbyInfo& Lobby, const FString& UserId, FEFLobbyMember& Member);

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby")
	static bool IsValidLobbyId(const FEFLobbyId& LobbyId) { return LobbyId.IsValid(); }

	/** The id as one line of text, e.g. to send it through a chat of your own. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby", meta = (DisplayName = "To String (Lobby Id)", CompactNodeTitle = "->", BlueprintAutocast))
	static FString Conv_LobbyIdToString(const FEFLobbyId& LobbyId) { return LobbyId.ToString(); }

	/** Reads what To String wrote. The id is not valid when the text has another shape. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby", meta = (DisplayName = "String To Lobby Id"))
	static FEFLobbyId Conv_StringToLobbyId(const FString& Text) { return FEFLobbyId::FromString(Text); }

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Lobby", meta = (DisplayName = "Equal (Lobby Id)", CompactNodeTitle = "=="))
	static bool EqualEqual_LobbyId(const FEFLobbyId& A, const FEFLobbyId& B) { return A == B; }
};
