// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFLobbyTypes.generated.h"

/** Who can find a lobby and join it uninvited. */
UENUM(BlueprintType)
enum class EEFLobbyVisibility : uint8
{
	/** Nobody: players need an invite, or the join code when the lobby has one. */
	Private,
	/** Friends of its members, from the store's friends list. */
	FriendsOnly,
	/** Everyone. The lobby appears in searches. */
	Public
};

/** Why a player is no longer in a lobby. */
UENUM(BlueprintType)
enum class EEFLobbyLeaveReason : uint8
{
	/** Left on purpose. */
	Left,
	/** Lost the connection, or the game ended without leaving. */
	Disconnected,
	/** Removed by the owner. */
	Kicked,
	/** The lobby itself ended, e.g. its owner left a lobby that closes with them. */
	Closed
};

/** How a lobby filter compares an attribute with the filter's value. */
UENUM(BlueprintType)
enum class EEFLobbyFilterOp : uint8
{
	/** The same text, including upper and lower case. */
	Equal,
	/** Any other text. A lobby without the attribute matches. */
	NotEqual,
	/** Both are numbers and the attribute is the lower one. */
	Less,
	/** Both are numbers and the attribute is lower or the same. */
	LessOrEqual,
	/** Both are numbers and the attribute is the higher one. */
	Greater,
	/** Both are numbers and the attribute is higher or the same. */
	GreaterOrEqual
};

/** One lobby on one store. Where a single line of text is needed it reads "Steam:109775240917826312". */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyId
{
	GENERATED_BODY()

	/** The provider the lobby lives on: Steam, EOS, Local. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	FName Provider;

	/** The store's own id for the lobby. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	FString Id;

	FEFLobbyId() = default;
	FEFLobbyId(FName InProvider, const FString& InId) : Provider(InProvider), Id(InId) {}

	bool IsValid() const { return !Provider.IsNone() && !Id.IsEmpty(); }

	/** "Provider:Id", or empty when the id is not valid. */
	FString ToString() const;

	/** Reads what ToString wrote. Not valid when Text has another shape. */
	static FEFLobbyId FromString(const FString& Text);

	bool operator==(const FEFLobbyId& Other) const { return Provider == Other.Provider && Id.Equals(Other.Id, ESearchCase::CaseSensitive); }
	bool operator!=(const FEFLobbyId& Other) const { return !(*this == Other); }

	friend uint32 GetTypeHash(const FEFLobbyId& Value) { return HashCombine(GetTypeHash(Value.Provider), GetTypeHash(Value.Id)); }
};

/** One player in a lobby. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyMember
{
	GENERATED_BODY()

	/** The store's id for the player, as in FEFPlatformUser::UserId. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString UserId;

	/** The store's name for the player, or the name the player's game published where the store does not tell. Empty when neither did. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	bool bIsOwner = false;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	bool bIsLocalUser = false;

	/** What the player published with SetMemberAttributes (ready, team, character). Keys are in upper case. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	TMap<FString, FString> Attributes;

	/** An attribute, or Default when the player did not publish it. The key's case does not matter. */
	FString GetAttribute(const FString& Key, const FString& Default = FString()) const;
};

/** A lobby as it was when it was read: a search result, or the lobby the user is in. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyId Id;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString OwnerId;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString OwnerName;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	int32 MemberCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	int32 MaxMembers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	EEFLobbyVisibility Visibility = EEFLobbyVisibility::Private;

	/** False while the owner lets nobody new in (SetJoinable), e.g. during a match. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	bool bJoinable = true;

	/** The code JoinLobbyByCode takes, when the lobby was created with one. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString JoinCode;

	/** The lobby ends when its owner leaves; otherwise another member becomes the owner. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	bool bClosesWithOwner = false;

	/** The owner announced a game server for the members to join (AnnounceServer). */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	bool bHasServer = false;

	/** What the owner published with the lobby (map, mode, region). Keys are in upper case. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	TMap<FString, FString> Attributes;

	/** The players in it. Stores tell only for the lobby the user is in, so search results have none. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	TArray<FEFLobbyMember> Members;

	bool IsValid() const { return Id.IsValid(); }

	/** Places left, or 0 when the lobby is full. */
	int32 GetOpenSlots() const { return FMath::Max(MaxMembers - MemberCount, 0); }

	/** An attribute, or Default when the lobby does not have it. The key's case does not matter. */
	FString GetAttribute(const FString& Key, const FString& Default = FString()) const;

	const FEFLobbyMember* FindMember(const FString& UserId) const;
	const FEFLobbyMember* FindLocalMember() const;
};

/** What a new lobby is like. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbySettings
{
	GENERATED_BODY()

	/** Most players, the owner included. Steam holds up to 250, EOS up to 64. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby", meta = (ClampMin = "1"))
	int32 MaxMembers = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	EEFLobbyVisibility Visibility = EEFLobbyVisibility::Public;

	/**
	 * Gives the lobby a short code friends can type to join it (JoinLobbyByCode), whatever its
	 * visibility. The code is in FEFLobbyInfo::JoinCode.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	bool bUseJoinCode = false;

	/**
	 * Ends the lobby when its owner leaves, crashes or disconnects. For games where only the owner can
	 * host (their save, their listen server). Off, another member becomes the owner. Fixed at creation.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	bool bCloseWhenOwnerLeaves = false;

	/** Creates the store's voice room with the lobby, where the store has one (EOS). Fixed at creation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	bool bVoiceChat = false;

	/** Published with the lobby from the start: shown in searches and usable in filters. See EFLobby for the limits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	TMap<FString, FString> Attributes;
};

/** A condition on one lobby attribute. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyFilter
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	FString Key;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	EEFLobbyFilterOp Op = EEFLobbyFilterOp::Equal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	FString Value;

	FEFLobbyFilter() = default;
	FEFLobbyFilter(const FString& InKey, const FString& InValue, EEFLobbyFilterOp InOp = EEFLobbyFilterOp::Equal) : Key(InKey), Op(InOp), Value(InValue) {}
};

/** What FindLobbies looks for. A lobby must match every filter. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbySearch
{
	GENERATED_BODY()

	/** Most lobbies to return, 1 to 100. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby", meta = (ClampMin = "1", ClampMax = "100"))
	int32 MaxResults = 20;

	/** Only lobbies with at least this many places left. 0 also returns full lobbies, where the store lists them (Steam does not). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby", meta = (ClampMin = "0"))
	int32 MinOpenSlots = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lobby")
	TArray<FEFLobbyFilter> Filters;
};

/** An invite to a lobby. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFLobbyInvite
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FEFLobbyId LobbyId;

	/** The player who sent it. Empty when the store does not tell, e.g. for a game started from an invite. */
	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString FromUserId;

	UPROPERTY(BlueprintReadOnly, Category = "Lobby")
	FString FromName;

	bool IsValid() const { return LobbyId.IsValid(); }
};

/** Changes to a lobby, sent to the store in one piece. For providers (UEFPlatformProviderSubsystem::UpdateLobby). */
struct FEFLobbyUpdate
{
	/** Who may join now. Visibility and bJoinable are always set together. */
	TOptional<EEFLobbyVisibility> Visibility;
	TOptional<bool> bJoinable;

	TOptional<int32> MaxMembers;

	/** Attributes to write; the others stay as they are. An empty value removes the attribute. */
	TMap<FString, FString> Attributes;

	bool IsEmpty() const { return !Visibility.IsSet() && !bJoinable.IsSet() && !MaxMembers.IsSet() && Attributes.Num() == 0; }
};

/**
 * Rules and helpers every store shares.
 *
 * Attributes are text, for the lobby and for each member. The limits are the tightest of the stores,
 * so a lobby that works on one works on the others. Keys are stored in upper case because some
 * stores do not keep their case.
 */
namespace EFLobby
{
	/** Longest attribute key: letters, digits and underscores. */
	inline constexpr int32 MaxAttributeKeyLength = 60;

	/** Longest attribute value in UTF-8 bytes. The engine's EOS online subsystem cuts longer ones. */
	inline constexpr int32 MaxAttributeValueBytes = 255;

	/** Most attributes the game can put on a lobby, and on a member. EOS holds 64, some of them the engine's and the lobby layer's. */
	inline constexpr int32 MaxAttributes = 48;

	/** Most lobbies one search returns. */
	inline constexpr int32 MaxSearchResults = 100;

	/** Keys that start with this belong to the lobby layer; the game can neither write nor see them. */
	inline constexpr const TCHAR* ReservedKeyPrefix = TEXT("EF_");

	/** Key in upper case, as it is stored. */
	EXTENDEDFOUNDATION_API FString NormalizeKey(const FString& Key);

	EXTENDEDFOUNDATION_API bool IsReservedKey(const FString& Key);

	/** What is wrong with a key or value the game wants to publish, or empty when it is fine. */
	EXTENDEDFOUNDATION_API FString FindAttributeProblem(const FString& Key, const FString& Value);

	/** Whether Attributes (keys in upper case) satisfy Filter. */
	EXTENDEDFOUNDATION_API bool Matches(const FEFLobbyFilter& Filter, const TMap<FString, FString>& Attributes);

	/** A random join code. It has no vowels and no characters that are easily confused, so it spells nothing and reads well aloud. */
	EXTENDEDFOUNDATION_API FString MakeJoinCode(int32 Length = 6);

	/** Code the way MakeJoinCode writes it: upper case, without the spaces and dashes players type. */
	EXTENDEDFOUNDATION_API FString NormalizeJoinCode(const FString& Code);

	/**
	 * Whether the engine's GameNetDriver is one of a store's peer-to-peer drivers, by a part of its
	 * class name ("Steam", "EOS"). Without it a player cannot be reached by their store id.
	 */
	EXTENDEDFOUNDATION_API bool IsGameNetDriver(const TCHAR* ClassNamePart);

	/**
	 * For providers of stores that tell no names: what UserId is called, when they own the lobby with
	 * these raw attributes. The owner's game writes that on the lobby. Empty for anybody else.
	 */
	EXTENDEDFOUNDATION_API FString FindOwnerName(const TMap<FString, FString>& RawAttributes, const FString& UserId);

	EXTENDEDFOUNDATION_API const TCHAR* ReasonToString(EEFLobbyLeaveReason Reason);
	EXTENDEDFOUNDATION_API const TCHAR* VisibilityToString(EEFLobbyVisibility Visibility);
}
