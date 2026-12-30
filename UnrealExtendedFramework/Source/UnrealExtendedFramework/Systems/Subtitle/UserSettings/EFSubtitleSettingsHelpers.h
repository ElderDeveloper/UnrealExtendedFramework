// Copyright Moon Punch Games. All Rights Reserved.

// EFSubtitleSettingsHelpers.h - Resolve LocalSubsystem from ModularSettings
#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"

class UEFModularSettingsBase;
class UEFSubtitleLocalSubsystem;
class UEFSubtitleStyleProfile;

namespace EFSubtitleSettingsHelpers
{
	/**
	 * The subtitle subsystems a setting reaches: that of its own player for a player setting (none when the player is on
	 * another machine), and those of every local player for a local or world setting.
	 */
	TArray<UEFSubtitleLocalSubsystem*> ResolveLocalSubsystems(const UEFModularSettingsBase& Setting);

	/** Find a style profile by id from project settings. */
	UEFSubtitleStyleProfile* ResolveStyleProfile(FName ProfileId);

	/**
	 * Starts loading every style profile listed in project settings, so ResolveStyleProfile and the
	 * style setting's option list find them in memory. Keep the handle while they are needed.
	 * OnLoaded runs once they are, at once when none is listed.
	 */
	TSharedPtr<FStreamableHandle> PreloadStyleProfiles(TFunction<void()> OnLoaded = nullptr);
}
