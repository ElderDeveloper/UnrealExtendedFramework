// Copyright Moon Punch Games. All Rights Reserved.

// EFSubtitleSettingsHelpers.cpp
#include "EFSubtitleSettingsHelpers.h"

#include "Assets/EFAssetLoading.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "UnrealExtendedFramework/Systems/Subtitle/Data/EFSubtitleProjectSettings.h"
#include "UnrealExtendedFramework/Systems/Subtitle/Data/EFSubtitleStyleProfile.h"
#include "UnrealExtendedFramework/Systems/Subtitle/Subsystem/EFSubtitleLocalSubsystem.h"

namespace EFSubtitleSettingsHelpers
{
	TArray<UEFSubtitleLocalSubsystem*> ResolveLocalSubsystems(const UEFModularSettingsBase& Setting)
	{
		TArray<UEFSubtitleLocalSubsystem*> Subsystems;
		for (const APlayerController* PC : Setting.GetAffectedPlayerControllers())
		{
			const ULocalPlayer* LP = PC->GetLocalPlayer();
			if (UEFSubtitleLocalSubsystem* Local = LP ? LP->GetSubsystem<UEFSubtitleLocalSubsystem>() : nullptr)
			{
				Subsystems.Add(Local);
			}
		}
		return Subsystems;
	}

	UEFSubtitleStyleProfile* ResolveStyleProfile(FName ProfileId)
	{
		if (ProfileId.IsNone())
		{
			return nullptr;
		}

		const UEFSubtitleProjectSettings* Settings = GetDefault<UEFSubtitleProjectSettings>();
		if (!Settings)
		{
			return nullptr;
		}

		for (const TSoftObjectPtr<UEFSubtitleStyleProfile>& SoftProfile : Settings->AvailableStyleProfiles)
		{
			if (UEFSubtitleStyleProfile* Profile = EFAssets::Resolve(SoftProfile, TEXT("EFSubtitleSettingsHelpers::ResolveStyleProfile")))
			{
				if (Profile->ProfileId == ProfileId)
				{
					return Profile;
				}
			}
		}

		return nullptr;
	}

	TSharedPtr<FStreamableHandle> PreloadStyleProfiles(TFunction<void()> OnLoaded)
	{
		const UEFSubtitleProjectSettings* Settings = GetDefault<UEFSubtitleProjectSettings>();
		if (!Settings)
		{
			return nullptr;
		}

		TArray<FSoftObjectPath> Paths;
		Paths.Reserve(Settings->AvailableStyleProfiles.Num());
		for (const TSoftObjectPtr<UEFSubtitleStyleProfile>& SoftProfile : Settings->AvailableStyleProfiles)
		{
			Paths.Add(SoftProfile.ToSoftObjectPath());
		}
		return EFAssets::Preload(MoveTemp(Paths), MoveTemp(OnLoaded));
	}
}
