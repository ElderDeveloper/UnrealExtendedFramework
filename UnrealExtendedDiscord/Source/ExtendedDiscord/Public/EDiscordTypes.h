// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EDiscordTypes.generated.h"

/** A local ACTIVITY_JOIN notice. Only OnJoin and TakePendingJoin can supply the secret. */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordJoinRequestedMessage
{
	GENERATED_BODY()

	/** True when the invite was held for the game to consume. This is not a lobby entry. */
	UPROPERTY(BlueprintReadOnly, Category = "Extended Discord|Invites")
	bool bPending = false;
};

/** Where the connection to the player's Discord app stands. */
UENUM(BlueprintType)
enum class EEDiscordState : uint8
{
	/** Not looking for Discord: Connect was not called, or the plugin cannot run here. Extended.Status says why. */
	Off,
	/** Looking for the Discord app. That goes on by itself until the player starts it. */
	Searching,
	/** Connected: the activity shows on the player's profile. */
	Connected,
	/** Discord turned the game down, e.g. for a wrong Application ID. It is not tried again until Connect is called. */
	Refused
};

/** Local Discord availability. Profile information and refusal details stay with the subsystem. */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordConnectionChangedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Extended Discord|Connection")
	EEDiscordState State = EEDiscordState::Off;
};

/** The words in front of the game's name. */
UENUM(BlueprintType)
enum class EEDiscordActivityType : uint8
{
	/** "Playing". What a game should use. */
	Playing,
	/** "Listening to". */
	Listening,
	/** "Watching". */
	Watching,
	/** "Competing in". */
	Competing
};

/** Which text stands under the player's name in friend and member lists. The profile shows all of them. */
UENUM(BlueprintType)
enum class EEDiscordStatusText : uint8
{
	GameName,
	Details,
	State
};

/** A picture on the activity. */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordImage
{
	GENERATED_BODY()

	/** The name of an image uploaded in the Developer Portal under Rich Presence > Art Assets, or an https address. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Image;

	/** Shows when the mouse is over the image. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Text;

	/** Opens when someone clicks the image. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Url;
};

/** A button on the activity that opens a web page. Only others see it, not the player. */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordButton
{
	GENERATED_BODY()

	/** Up to 32 characters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Label;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Url;
};

/** The group the player is in. Discord shows it as "(2 of 4)" behind the activity's State. */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordParty
{
	GENERATED_BODY()

	/** The same for everyone in the group, e.g. the session's id. Must not be the join secret. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Id;

	/** Players in the group now. 0 shows no group. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	int32 Size = 0;

	/** Players the group has room for. Friends can only join while there is room. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	int32 MaxSize = 0;

	/**
	 * What another player's game needs to join this one, e.g. a lobby id. With it, and an Id, Discord
	 * offers friends to join. Discord hands it only to players who were let in, and their game gets it
	 * through On Join. Empty: nobody can join through Discord.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString JoinSecret;

	/** Friends see Join and are in at once. Off, they see Ask to Join, and On Join Request hears who asks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	bool bPublic = false;
};

/**
 * What the player's Discord profile shows about the game (Rich Presence).
 *
 *     Playing My Game            the game's name
 *     Exploring the docks        Details
 *     In a group (2 of 4)        State and Party
 *     00:12:07 elapsed           StartTimeUtc
 *
 * Everything is optional. Texts hold up to 128 characters; longer ones are cut.
 */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordActivity
{
	GENERATED_BODY()

	/** What the player is doing: "Exploring the docks", "Ranked, 2 : 1". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString Details;

	/** The line below it: "In a group", "Solo", "Hard". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FString State;

	/** Shows the time that has passed since. Unset: how long the game has been running, if Show Play Time is on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FDateTime StartTimeUtc;

	/** Shows the time that is left until then instead, e.g. in a timed match. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FDateTime EndTimeUtc;

	/** Unset: Default Image of the project settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FEDiscordImage LargeImage;

	/** A small round picture in the corner of the large one, e.g. the character. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FEDiscordImage SmallImage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	FEDiscordParty Party;

	/** Up to two. Discord does not take them together with a join secret; the secret goes first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord")
	TArray<FEDiscordButton> Buttons;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord", AdvancedDisplay)
	EEDiscordStatusText StatusText = EEDiscordStatusText::GameName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord", AdvancedDisplay)
	EEDiscordActivityType Type = EEDiscordActivityType::Playing;

	/** Shows this instead of the name the game has in the Developer Portal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Discord", AdvancedDisplay)
	FString Name;
};

/** A Discord user: the player, or someone who asks to join. */
USTRUCT(BlueprintType)
struct EXTENDEDDISCORD_API FEDiscordUser
{
	GENERATED_BODY()

	/** Discord's id for the user, a long number. */
	UPROPERTY(BlueprintReadOnly, Category = "Discord")
	FString Id;

	/** The unique name, e.g. ada.l */
	UPROPERTY(BlueprintReadOnly, Category = "Discord")
	FString UserName;

	/** The name to show, e.g. Ada */
	UPROPERTY(BlueprintReadOnly, Category = "Discord")
	FString DisplayName;

	/** Address of the user's picture, or empty when they have none. */
	UPROPERTY(BlueprintReadOnly, Category = "Discord")
	FString AvatarUrl;

	bool IsValid() const { return !Id.IsEmpty(); }
};
