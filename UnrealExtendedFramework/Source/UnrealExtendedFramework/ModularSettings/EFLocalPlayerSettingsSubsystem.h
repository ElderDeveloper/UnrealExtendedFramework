// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "EFLocalPlayerSettingsSubsystem.generated.h"

/**
 * Applies the settings that work on the player's controller each time a local player gets one.
 *
 * Local settings load with the game instance, before the first player exists, and every map change makes a new
 * controller. Without this a saved subtitle choice, say, only reached the player once something applied it again.
 * UEFModularSettingsBase::bNeedsPlayerController marks these settings. What the control settings give the controller
 * comes from UEFInputPreferencesSubsystem, which keeps the values applied for this player.
 */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFLocalPlayerSettingsSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

private:
	void ApplySettings();

	FTSTicker::FDelegateHandle PendingApplyHandle;
};
