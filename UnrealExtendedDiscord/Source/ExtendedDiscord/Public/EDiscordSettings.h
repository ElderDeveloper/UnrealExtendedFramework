// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Settings/EFDeveloperSettings.h"
#include "EDiscordSettings.generated.h"

/** Project Settings > Extended Framework > Extended Discord. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Extended Discord"))
class EXTENDEDDISCORD_API UEDiscordSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UEDiscordSettings* Get() { return GetDefault<UEDiscordSettings>(); }

	/**
	 * The game's Application ID from discord.com/developers/applications, a long number. The name the
	 * application has there is the one players see. Not a secret. Empty: the plugin stays off.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Discord")
	FString ApplicationId;

	/** Looks for the player's Discord app when the game starts. Off: the game calls Connect, e.g. from its options menu. */
	UPROPERTY(config, EditAnywhere, Category = "Discord")
	bool bConnectOnStart = true;

	/** Also in play-in-editor. Off, your own profile does not show a game you have not announced yet. */
	UPROPERTY(config, EditAnywhere, Category = "Discord")
	bool bConnectInEditor = false;

	/** Shows the presence the game sets through Extended Platform (Set Platform Presence), next to Steam's or EOS's. */
	UPROPERTY(config, EditAnywhere, Category = "Activity")
	bool bShowPlatformPresence = true;

	/** Shows how long the game has been running while the activity has no time of its own. */
	UPROPERTY(config, EditAnywhere, Category = "Activity")
	bool bShowPlayTime = true;

	/** The large image while the activity has none: a name from Rich Presence > Art Assets, or an https address. */
	UPROPERTY(config, EditAnywhere, Category = "Activity")
	FString DefaultImage;

	/** Shows when the mouse is over the default image. */
	UPROPERTY(config, EditAnywhere, Category = "Activity")
	FString DefaultImageText;

	/**
	 * Tells the player's computer how to start the game, so that Discord can when they accept an invite
	 * while it is not running. For games that friends can join. Not done in the editor.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Invites")
	bool bRegisterLaunchCommand = false;

	/** Starts the game through Steam then. 0 starts its executable directly. */
	UPROPERTY(config, EditAnywhere, Category = "Invites", meta = (ClampMin = "0", EditCondition = "bRegisterLaunchCommand"))
	int32 SteamAppId = 0;
};
