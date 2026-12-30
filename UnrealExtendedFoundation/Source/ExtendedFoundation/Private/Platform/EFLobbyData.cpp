// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFLobbyData.h"

#include "Misc/Crc.h"
#include "Platform/EFPlatformProvider.h"

namespace EFLobbyDataPrivate
{
	/** Splits what the store holds into the game's attributes and the layer's. */
	void Split(const TMap<FString, FString>& Raw, TMap<FString, FString>& OutGame, TMap<FString, FString>& OutReserved)
	{
		OutGame.Reset();
		OutReserved.Reset();
		for (const TPair<FString, FString>& Pair : Raw)
		{
			// A store that cannot remove an attribute empties it instead.
			if (!Pair.Value.IsEmpty())
			{
				const FString Key = EFLobby::NormalizeKey(Pair.Key);
				(EFLobby::IsReservedKey(Key) ? OutReserved : OutGame).Add(Key, Pair.Value);
			}
		}
	}

	/** Most kicked players that fit in one attribute: 8 characters each and a space between them. */
	constexpr int32 MaxKicked = (EFLobby::MaxAttributeValueBytes + 1) / 9;

	FString HashUser(const FString& UserId)
	{
		return FString::Printf(TEXT("%08X"), FCrc::StrCrc32(*UserId));
	}

	TArray<FString> ParseKicked(const FString& Kicked)
	{
		TArray<FString> Hashes;
		Kicked.ParseIntoArray(Hashes, TEXT(" "));
		return Hashes;
	}
}

FString EFLobbyData::Find(const TMap<FString, FString>& Attributes, const TCHAR* Key)
{
	const FString* Value = Attributes.Find(Key);
	return Value ? *Value : FString();
}

bool EFLobbyData::IsSameText(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::CaseSensitive);
}

bool EFLobbyData::AreSameAttributes(const TMap<FString, FString>& A, const TMap<FString, FString>& B)
{
	if (A.Num() != B.Num())
	{
		return false;
	}
	for (const TPair<FString, FString>& Pair : A)
	{
		const FString* Other = B.Find(Pair.Key);
		if (!Other || !IsSameText(*Other, Pair.Value))
		{
			return false;
		}
	}
	return true;
}

EEFLobbyVisibility EFLobbyData::ParseVisibility(const FString& Text, EEFLobbyVisibility Default)
{
	for (const EEFLobbyVisibility Visibility : { EEFLobbyVisibility::Private, EEFLobbyVisibility::FriendsOnly, EEFLobbyVisibility::Public })
	{
		if (Text == EFLobby::VisibilityToString(Visibility))
		{
			return Visibility;
		}
	}
	return Default;
}

FString EFLobbyData::MakeNameValue(const FEFPlatformUser& User)
{
	FString Name = User.DisplayName;
	while (FTCHARToUTF8(*Name).Length() > EFLobby::MaxAttributeValueBytes)
	{
		Name.LeftChopInline(1);
	}
	return Name;
}

// Kicked players

bool EFLobbyData::IsKicked(const FString& Kicked, const FString& UserId)
{
	return !UserId.IsEmpty() && EFLobbyDataPrivate::ParseKicked(Kicked).Contains(EFLobbyDataPrivate::HashUser(UserId));
}

FString EFLobbyData::AddKicked(const FString& Kicked, const FString& UserId)
{
	const FString Hash = EFLobbyDataPrivate::HashUser(UserId);
	TArray<FString> Hashes = EFLobbyDataPrivate::ParseKicked(Kicked);
	Hashes.Remove(Hash);
	Hashes.Add(Hash);
	while (Hashes.Num() > EFLobbyDataPrivate::MaxKicked)
	{
		Hashes.RemoveAt(0);
	}
	return FString::Join(Hashes, TEXT(" "));
}

FString EFLobbyData::RemoveKicked(const FString& Kicked, const FString& UserId)
{
	TArray<FString> Hashes = EFLobbyDataPrivate::ParseKicked(Kicked);
	Hashes.Remove(EFLobbyDataPrivate::HashUser(UserId));
	return FString::Join(Hashes, TEXT(" "));
}

// The announced server

FString EFLobbyData::FServer::ToString() const
{
	return FString::Printf(TEXT("%d|%s"), Number, *Address) + (HostId.IsEmpty() ? FString() : TEXT("|") + HostId);
}

bool EFLobbyData::IsServerAddress(const FString& Address)
{
	return !Address.IsEmpty() && !Address.StartsWith(TEXT("/")) && !Address.StartsWith(TEXT("?")) && !Address.Contains(TEXT("|"));
}

EFLobbyData::FServer EFLobbyData::ParseServer(const FString& Value)
{
	TArray<FString> Parts;
	Value.ParseIntoArray(Parts, TEXT("|"), /*bCullEmpty*/ false);

	FServer Server;
	Server.Number = Parts.Num() > 0 ? FCString::Atoi(*Parts[0]) : 0;
	if (Parts.Num() > 1 && IsServerAddress(Parts[1]))
	{
		Server.Address = Parts[1];
		Server.HostId = Parts.Num() > 2 ? Parts[2] : FString();
	}
	return Server;
}

// Lobbies

FEFLobbyInfo EFLobbyData::Cook(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw, TMap<FString, FString>& OutReserved)
{
	FEFLobbyInfo Lobby = Raw;
	Lobby.Id.Provider = Provider.GetProviderName();
	EFLobbyDataPrivate::Split(Raw.Attributes, Lobby.Attributes, OutReserved);

	Lobby.JoinCode = Find(OutReserved, JoinCodeKey);
	Lobby.bClosesWithOwner = OutReserved.Contains(BoundKey);
	Lobby.bJoinable = Raw.bJoinable && !OutReserved.Contains(LockedKey);
	Lobby.Visibility = ParseVisibility(Find(OutReserved, VisibilityKey), Raw.Visibility);
	if (Lobby.OwnerId.IsEmpty())
	{
		Lobby.OwnerId = Find(OutReserved, OwnerKey);
	}

	const FString LocalUserId = Provider.GetLocalUser().UserId;
	for (FEFLobbyMember& Member : Lobby.Members)
	{
		const TMap<FString, FString> RawAttributes = MoveTemp(Member.Attributes);
		TMap<FString, FString> Reserved;
		EFLobbyDataPrivate::Split(RawAttributes, Member.Attributes, Reserved);
		if (Member.DisplayName.IsEmpty())
		{
			Member.DisplayName = Find(Reserved, MemberNameKey);
		}
		Member.bIsOwner = Member.UserId == Lobby.OwnerId;
		Member.bIsLocalUser = Member.UserId == LocalUserId;
		if (Member.bIsOwner && !Member.DisplayName.IsEmpty())
		{
			Lobby.OwnerName = Member.DisplayName;
		}
	}
	if (Lobby.Members.Num() > 0)
	{
		Lobby.MemberCount = Lobby.Members.Num();
	}
	if (Lobby.OwnerName.IsEmpty() && Lobby.OwnerId == Find(OutReserved, OwnerKey))
	{
		Lobby.OwnerName = Find(OutReserved, OwnerNameKey);
	}

	// A member's own game stops being the lobby's server when they stop being its owner.
	const FServer Server = ParseServer(Find(OutReserved, ServerKey));
	Lobby.bHasServer = !Server.Address.IsEmpty() && (Server.HostId.IsEmpty() || Server.HostId == Lobby.OwnerId);
	return Lobby;
}

FEFLobbyInfo EFLobbyData::Cook(const UEFPlatformProviderSubsystem& Provider, const FEFLobbyInfo& Raw)
{
	TMap<FString, FString> Ignored;
	return Cook(Provider, Raw, Ignored);
}

bool EFLobbyData::IsSameLobbyState(const FEFLobbyInfo& A, const FEFLobbyInfo& B)
{
	return A.MaxMembers == B.MaxMembers && A.Visibility == B.Visibility && A.bJoinable == B.bJoinable && A.bHasServer == B.bHasServer
		&& AreSameAttributes(A.Attributes, B.Attributes);
}

FString EFLobbyData::CollectChanges(const TMap<FString, FString>& Changes, const TMap<FString, FString>& Existing, TMap<FString, FString>& OutChanges)
{
	TSet<FString> Keys;
	Existing.GetKeys(Keys);
	for (const TPair<FString, FString>& Pair : Changes)
	{
		const FString Problem = EFLobby::FindAttributeProblem(Pair.Key, Pair.Value);
		if (!Problem.IsEmpty())
		{
			return Problem;
		}
		const FString Key = EFLobby::NormalizeKey(Pair.Key);
		OutChanges.Add(Key, Pair.Value);
		if (Pair.Value.IsEmpty())
		{
			Keys.Remove(Key);
		}
		else
		{
			Keys.Add(Key);
		}
	}
	return Keys.Num() > EFLobby::MaxAttributes
		? FString::Printf(TEXT("%d attributes are too many; stores hold at most %d of the game's"), Keys.Num(), EFLobby::MaxAttributes)
		: FString();
}
