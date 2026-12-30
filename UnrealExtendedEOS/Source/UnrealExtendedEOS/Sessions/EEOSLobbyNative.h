// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EEOSOperationTypes.h"

// Types of the C++ only part of UEEOSLobbySubsystem, which talks to the EOS SDK without the online
// subsystem in between: a whole lobby in one read, several changes in one request, events as they come.

/** What UEEOSLobbySubsystem::CreateLobbyWithOptions makes. */
struct FEEOSLobbyOptions
{
	int32 MaxMembers = 4;

	/** Who finds and joins the lobby. Presence needs an Epic account; without one the lobby is invite only. */
	EEOSLobbyPermission Permission = EEOSLobbyPermission::Public;

	bool bVoiceChat = false;

	/** Whether the lobby goes to another member when its owner leaves. Unset: Allow Lobby Host Migration in the project settings. */
	TOptional<bool> bHostMigration;

	/** Lobby attributes, published together with the lobby. EOS stores the keys in upper case. */
	TMap<FString, FString> Attributes;
};

/** Changes that UEEOSLobbySubsystem::ApplyLobbyChanges sends to EOS in one request. An empty value removes the attribute. */
struct FEEOSLobbyChanges
{
	/** For the lobby's owner only, like MaxMembers and Attributes. */
	TOptional<EEOSLobbyPermission> Permission;
	TOptional<int32> MaxMembers;
	TMap<FString, FString> Attributes;

	/** Attributes of the local user. */
	TMap<FString, FString> MemberAttributes;

	bool IsEmpty() const
	{
		return !Permission.IsSet() && !MaxMembers.IsSet() && Attributes.Num() == 0 && MemberAttributes.Num() == 0;
	}

	/** Adds later changes. Where both change the same thing, Later wins. */
	void Append(const FEEOSLobbyChanges& Later)
	{
		if (Later.Permission.IsSet())
		{
			Permission = Later.Permission;
		}
		if (Later.MaxMembers.IsSet())
		{
			MaxMembers = Later.MaxMembers;
		}
		Attributes.Append(Later.Attributes);
		MemberAttributes.Append(Later.MemberAttributes);
	}
};

/** A member in FEEOSLobbyDetails. EOS knows members by Product User ID only; it tells no names. */
struct FEEOSLobbyMember
{
	FString ProductUserId;
	TMap<FString, FString> Attributes;
};

/** The EOS SDK's own copy of a lobby. */
struct FEEOSLobbyDetails
{
	FString LobbyId;
	/** Product User ID. */
	FString OwnerId;
	EEOSLobbyPermission Permission = EEOSLobbyPermission::Unknown;
	int32 MaxMembers = 0;
	int32 AvailableSlots = 0;
	/** Keys in upper case, without the ones the online subsystem uses for itself. */
	TMap<FString, FString> Attributes;
	/** Empty unless the local user is in the lobby. */
	TArray<FEEOSLobbyMember> Members;
};

enum class EEOSLobbyEventType : uint8
{
	/** The owner changed something about the lobby. */
	Updated,
	/** A member changed their attributes. */
	MemberUpdated,
	MemberJoined,
	MemberLeft,
	MemberDisconnected,
	MemberKicked,
	/** The member is the owner now. */
	MemberPromoted,
	/** The lobby is gone, and the member with it. */
	Closed,
	/** Somebody invited the local user. */
	InviteReceived
};

/** What the EOS SDK reports about a lobby, for any lobby the local user is in or invited to. */
struct FEEOSLobbyEvent
{
	EEOSLobbyEventType Type = EEOSLobbyEventType::Updated;
	FString LobbyId;
	/** Product User ID of the member, or of the user who sent the invite. Empty for Updated. */
	FString ProductUserId;
	/** The lobby of an invite. */
	FEEOSLobbyDetails InvitedTo;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEEOSLobbyEvent, const FEEOSLobbyEvent&);
