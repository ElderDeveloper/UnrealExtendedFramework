// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericWindow.h"

class UEFModularSettingsSubsystem;
class UEFResolutionSetting;
class UGameUserSettings;
class UGameViewportClient;

/** Optional physical output change. The render preview owns the timeout and the modular save. */
struct FEFDisplayPreview
{
	bool Begin(UEFModularSettingsSubsystem& Owner, FIntPoint RequestedSize);
	bool CanConfirm(UEFModularSettingsSubsystem& Owner) const;
	void Confirm(UEFModularSettingsSubsystem& Owner);
	void Cancel();
	bool IsActive() const { return Target.X > 0; }

private:
	TWeakObjectPtr<UGameViewportClient> Viewport;
	TWeakObjectPtr<UGameUserSettings> Settings;
	TWeakObjectPtr<UEFResolutionSetting> Resolution;
	EWindowMode::Type Mode = EWindowMode::Windowed;
	FIntPoint Original = FIntPoint::ZeroValue;
	FIntPoint Configured = FIntPoint::ZeroValue;
	FIntPoint Target = FIntPoint::ZeroValue;
	FString OriginalChoice;
};
