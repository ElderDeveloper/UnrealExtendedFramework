// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFPlatformProvider.h"
#include "EDiscordPlatformProvider.generated.h"

/**
 * Discord in the Extended platform layer (UEFPlatformSubsystem), named "Discord".
 *
 * A companion of the store: the presence a game sets with Set Platform Presence also shows on the player's
 * Discord profile, without any Discord code in the game. Discord has nothing to offer for the other features.
 *
 * The presence's text becomes the first line of the activity. Properties fill in the rest:
 *
 *     Discord:state                              the line below it
 *     Discord:large_image, Discord:large_text    the name of an art asset or an https address, and its tooltip
 *     Discord:small_image, Discord:small_text
 *
 * A presence replaces both lines. An image it does not mention stays, and so do the group, the buttons and
 * the time that were set through UEDiscordSubsystem.
 *
 * Turned off with Show Platform Presence in the project settings.
 */
UCLASS()
class EXTENDEDDISCORD_API UEDiscordPlatformProvider : public UEFPlatformProviderSubsystem
{
	GENERATED_BODY()

public:
	virtual FName GetProviderName() const override { return TEXT("Discord"); }
	virtual bool IsCompanion() const override { return true; }

	/** Presence, wherever the plugin can run. */
	virtual bool SupportsFeature(EEFPlatformFeature Feature) const override;

	/** Presence even while the Discord app is not running: UEDiscordSubsystem keeps the activity and shows it once it is. */
	virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const override { return SupportsFeature(Feature); }

	virtual FEFPlatformUser GetLocalUser() const override;
	virtual void SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone) override;
};
