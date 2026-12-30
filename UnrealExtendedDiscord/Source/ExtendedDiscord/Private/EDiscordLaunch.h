// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Tells the player's computer how to start the game, for Discord to do so when the player accepts an
 * invite while the game is not running. Discord opens the address discord-<application id>:// then.
 */
namespace EDiscordLaunch
{
	/**
	 * SteamAppId 0 starts the executable that runs now; otherwise Steam starts the game. For the current
	 * user of the computer only. Returns false, with the reason, when it could not be done.
	 */
	bool Register(const FString& ApplicationId, int32 SteamAppId, FString& OutProblem);
}
