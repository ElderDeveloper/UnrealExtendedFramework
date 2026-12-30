// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFLobbyTypes.h"

#include "Engine/Engine.h"
#include "Misc/Guid.h"
#include "Platform/EFLobbyData.h"

namespace EFLobbyTypesPrivate
{
	/** No vowels, so a code spells nothing, and none of 0, 1, I, L and O. */
	const TCHAR* const JoinCodeCharacters = TEXT("BCDFGHJKMNPQRSTVWXYZ23456789");

	bool IsKeyCharacter(TCHAR Character)
	{
		return (Character >= TEXT('A') && Character <= TEXT('Z')) || (Character >= TEXT('0') && Character <= TEXT('9')) || Character == TEXT('_');
	}

	const FString& Get(const TMap<FString, FString>& Attributes, const FString& Key, const FString& Default)
	{
		const FString* Value = Attributes.Find(EFLobby::NormalizeKey(Key));
		return Value ? *Value : Default;
	}
}

// Structs

FString FEFLobbyId::ToString() const
{
	return IsValid() ? FString::Printf(TEXT("%s:%s"), *Provider.ToString(), *Id) : FString();
}

FEFLobbyId FEFLobbyId::FromString(const FString& Text)
{
	FString ProviderPart;
	FString IdPart;
	if (!Text.TrimStartAndEnd().Split(TEXT(":"), &ProviderPart, &IdPart) || ProviderPart.IsEmpty() || IdPart.IsEmpty())
	{
		return FEFLobbyId();
	}
	return FEFLobbyId(FName(*ProviderPart), IdPart);
}

FString FEFLobbyMember::GetAttribute(const FString& Key, const FString& Default) const
{
	return EFLobbyTypesPrivate::Get(Attributes, Key, Default);
}

FString FEFLobbyInfo::GetAttribute(const FString& Key, const FString& Default) const
{
	return EFLobbyTypesPrivate::Get(Attributes, Key, Default);
}

const FEFLobbyMember* FEFLobbyInfo::FindMember(const FString& UserId) const
{
	return UserId.IsEmpty() ? nullptr : Members.FindByPredicate([&UserId](const FEFLobbyMember& Member) { return Member.UserId == UserId; });
}

const FEFLobbyMember* FEFLobbyInfo::FindLocalMember() const
{
	return Members.FindByPredicate([](const FEFLobbyMember& Member) { return Member.bIsLocalUser; });
}

// Attributes

FString EFLobby::NormalizeKey(const FString& Key)
{
	return Key.TrimStartAndEnd().ToUpper();
}

bool EFLobby::IsReservedKey(const FString& Key)
{
	return Key.StartsWith(ReservedKeyPrefix, ESearchCase::IgnoreCase);
}

FString EFLobby::FindAttributeProblem(const FString& Key, const FString& Value)
{
	const FString Normalized = NormalizeKey(Key);
	if (Normalized.IsEmpty())
	{
		return TEXT("an attribute has an empty key");
	}
	if (Normalized.Len() > MaxAttributeKeyLength)
	{
		return FString::Printf(TEXT("the attribute key '%s' is longer than %d characters"), *Key, MaxAttributeKeyLength);
	}
	for (const TCHAR Character : Normalized)
	{
		if (!EFLobbyTypesPrivate::IsKeyCharacter(Character))
		{
			return FString::Printf(TEXT("the attribute key '%s' may only contain letters, digits and underscores"), *Key);
		}
	}
	if (IsReservedKey(Normalized))
	{
		return FString::Printf(TEXT("the attribute key '%s' starts with %s, which the lobby layer keeps for itself"), *Key, ReservedKeyPrefix);
	}
	const int32 ValueBytes = FTCHARToUTF8(*Value).Length();
	if (ValueBytes > MaxAttributeValueBytes)
	{
		return FString::Printf(TEXT("the value of attribute '%s' takes %d bytes; stores keep at most %d"), *Key, ValueBytes, MaxAttributeValueBytes);
	}
	return FString();
}

bool EFLobby::Matches(const FEFLobbyFilter& Filter, const TMap<FString, FString>& Attributes)
{
	const FString* Actual = Attributes.Find(NormalizeKey(Filter.Key));
	if (Filter.Op == EEFLobbyFilterOp::Equal)
	{
		return Actual && Actual->Equals(Filter.Value, ESearchCase::CaseSensitive);
	}
	if (Filter.Op == EEFLobbyFilterOp::NotEqual)
	{
		return !Actual || !Actual->Equals(Filter.Value, ESearchCase::CaseSensitive);
	}

	if (!Actual || !Actual->IsNumeric() || !Filter.Value.IsNumeric())
	{
		return false;
	}
	const double Left = FCString::Atod(**Actual);
	const double Right = FCString::Atod(*Filter.Value);
	switch (Filter.Op)
	{
	case EEFLobbyFilterOp::Less:           return Left < Right;
	case EEFLobbyFilterOp::LessOrEqual:    return Left <= Right;
	case EEFLobbyFilterOp::Greater:        return Left > Right;
	case EEFLobbyFilterOp::GreaterOrEqual: return Left >= Right;
	default:                               return false;
	}
}

// Join codes

FString EFLobby::MakeJoinCode(int32 Length)
{
	const int32 NumCharacters = FCString::Strlen(EFLobbyTypesPrivate::JoinCodeCharacters);
	FString Code;
	while (Code.Len() < Length)
	{
		// Guids come from the operating system; the engine's random stream can be seeded the same in every process.
		const FGuid Random = FGuid::NewGuid();
		for (int32 Part = 0; Part < 4 && Code.Len() < Length; ++Part)
		{
			// The middle bits: a guid's version and variant, the same in all of them, sit at the ends.
			const uint32 Bits = (Random[Part] >> 8) & 0xFFFF;
			Code.AppendChar(EFLobbyTypesPrivate::JoinCodeCharacters[Bits % NumCharacters]);
		}
	}
	return Code;
}

FString EFLobby::NormalizeJoinCode(const FString& Code)
{
	FString Normalized;
	for (const TCHAR Character : Code)
	{
		if (FChar::IsAlnum(Character))
		{
			Normalized.AppendChar(FChar::ToUpper(Character));
		}
	}
	return Normalized;
}

// Net driver and names

bool EFLobby::IsGameNetDriver(const TCHAR* ClassNamePart)
{
	const FNetDriverDefinition* Definition = GEngine
		? GEngine->NetDriverDefinitions.FindByPredicate([](const FNetDriverDefinition& Candidate) { return Candidate.DefName == FName(TEXT("GameNetDriver")); })
		: nullptr;
	return Definition && Definition->DriverClassName.ToString().Contains(ClassNamePart);
}

FString EFLobby::FindOwnerName(const TMap<FString, FString>& RawAttributes, const FString& UserId)
{
	const bool bOwner = !UserId.IsEmpty() && EFLobbyData::Find(RawAttributes, EFLobbyData::OwnerKey) == UserId;
	return bOwner ? EFLobbyData::Find(RawAttributes, EFLobbyData::OwnerNameKey) : FString();
}

const TCHAR* EFLobby::ReasonToString(EEFLobbyLeaveReason Reason)
{
	switch (Reason)
	{
	case EEFLobbyLeaveReason::Left:         return TEXT("Left");
	case EEFLobbyLeaveReason::Disconnected: return TEXT("Disconnected");
	case EEFLobbyLeaveReason::Kicked:       return TEXT("Kicked");
	case EEFLobbyLeaveReason::Closed:       return TEXT("Closed");
	default:                                return TEXT("Unknown");
	}
}

const TCHAR* EFLobby::VisibilityToString(EEFLobbyVisibility Visibility)
{
	switch (Visibility)
	{
	case EEFLobbyVisibility::Private:     return TEXT("Private");
	case EEFLobbyVisibility::FriendsOnly: return TEXT("FriendsOnly");
	case EEFLobbyVisibility::Public:      return TEXT("Public");
	default:                              return TEXT("Unknown");
	}
}
