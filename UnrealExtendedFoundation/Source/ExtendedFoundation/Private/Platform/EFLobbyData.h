// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFLobbyTypes.h"

class UEFPlatformProviderSubsystem;
struct FEFPlatformUser;

/**
 * What the lobby layer keeps on a lobby next to the game's own attributes, and how it reads it. The
 * keys start with EFLobby::ReservedKeyPrefix, so the game neither writes nor sees them.
 */
namespace EFLobbyData
{
	/** GetLobbyVersion of the game that made the lobby. */
	inline constexpr const TCHAR* BuildKey = TEXT("EF_BUILD");

	/** The visibility the game chose. The store is told Public for a lobby with a join code, or no search would find the code. */
	inline constexpr const TCHAR* VisibilityKey = TEXT("EF_VISIBILITY");

	/** Set while the lobby is not joinable. */
	inline constexpr const TCHAR* LockedKey = TEXT("EF_LOCKED");

	inline constexpr const TCHAR* JoinCodeKey = TEXT("EF_CODE");

	/** The players the owner removed (IsKicked). Their games leave and do not come back. */
	inline constexpr const TCHAR* KickedKey = TEXT("EF_KICKED");

	/** The announced server (FServer). */
	inline constexpr const TCHAR* ServerKey = TEXT("EF_SERVER");

	/** The owner as their own game put it there, for stores that tell only members who owns a lobby. */
	inline constexpr const TCHAR* OwnerKey = TEXT("EF_OWNER");
	inline constexpr const TCHAR* OwnerNameKey = TEXT("EF_OWNERNAME");

	/** Set when the lobby ends with the owner in OwnerKey. */
	inline constexpr const TCHAR* BoundKey = TEXT("EF_BOUND");

	/** On a member: the name their own game knows them by. */
	inline constexpr const TCHAR* MemberNameKey = TEXT("EF_NAME");

	/** Value of the keys that are only set or not. */
	inline constexpr const TCHAR* Yes = TEXT("1");

	/** The value of Key, or empty. */
	FString Find(const TMap<FString, FString>& Attributes, const TCHAR* Key);

	/** FString's own comparison ignores case; "ready" and "READY" are different values. */
	bool IsSameText(const FString& A, const FString& B);
	bool AreSameAttributes(const TMap<FString, FString>& A, const TMap<FString, FString>& B);

	EEFLobbyVisibility ParseVisibility(const FString& Text, EEFLobbyVisibility Default);

	/** The user's name, short enough for an attribute. */
	FString MakeNameValue(const FEFPlatformUser& User);

	// Kicked players: hashes of their ids, separated by spaces

	bool IsKicked(const FString& Kicked, const FString& UserId);

	/** The list with UserId as the newest entry. The oldest makes room when it is full. */
	FString AddKicked(const FString& Kicked, const FString& UserId);
	FString RemoveKicked(const FString& Kicked, const FString& UserId);

	/**
	 * The announced server: "3|203.0.113.5:7777", or "3|steam.7656...:7777|<user id>" when it is that
	 * member's own game. The number goes up with every announcement, so members notice when the same
	 * server is announced again. It stays when the server is taken back ("3|").
	 */
	struct FServer
	{
		int32 Number = 0;
		FString Address;
		FString HostId;

		FString ToString() const;
	};

	/** False for text that would open a map of the player's own game instead of joining a server, and for what the value cannot hold. */
	bool IsServerAddress(const FString& Address);

	FServer ParseServer(const FString& Value);

	/**
	 * A lobby from a provider as the game sees it: without the layer's attributes, which fill the other
	 * fields. OutReserved gets the lobby's, by key.
	 */
	FEFLobbyInfo Cook(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw, TMap<FString, FString>& OutReserved);
	FEFLobbyInfo Cook(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw);

	/** Whether nothing changed that OnLobbyUpdated reports. */
	bool IsSameLobbyState(const FEFLobbyInfo& A, const FEFLobbyInfo& B);

	/**
	 * Checks Changes, keys as the game wrote them, against the limits and adds them to OutChanges with
	 * their stored keys. Existing is what the lobby or member has now. Returns what is wrong, or empty.
	 */
	FString CollectChanges(const TMap<FString, FString>& Changes, const TMap<FString, FString>& Existing, TMap<FString, FString>& OutChanges);
}
