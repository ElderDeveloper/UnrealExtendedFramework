// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UnrealExtendedFramework/ModularSettings/Components/EFPlayerSettingsComponent.h"
#include "UnrealExtendedFramework/ModularSettings/Components/EFWorldSettingsComponent.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"

/** For what listens to settings in every scope, the async nodes. Not part of the public API. */
namespace EFSettingsSources
{
	inline UEFModularSettingsSubsystem* GetSubsystem(const UWorld& World)
	{
		const UGameInstance* GameInstance = World.GetGameInstance();
		return GameInstance ? GameInstance->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
	}

	/**
	 * Hands the "a setting changed" delegate of the local settings, of the world's and of one player's to Function.
	 * Returns whether it found both components. They can arrive after the listener, on a client in particular.
	 */
	template <typename FunctionType>
	bool ForEachDelegate(const UWorld& World, const APlayerState* Player, FunctionType&& Function)
	{
		if (UEFModularSettingsSubsystem* Subsystem = GetSubsystem(World))
		{
			Function(Subsystem->OnSettingsChanged);
		}

		const AGameStateBase* GameState = World.GetGameState();
		UEFWorldSettingsComponent* WorldSettings = GameState ? GameState->FindComponentByClass<UEFWorldSettingsComponent>() : nullptr;
		if (WorldSettings)
		{
			Function(WorldSettings->OnSettingChanged);
		}

		UEFPlayerSettingsComponent* PlayerSettings = Player ? Player->FindComponentByClass<UEFPlayerSettingsComponent>() : nullptr;
		if (PlayerSettings)
		{
			Function(PlayerSettings->OnSettingChanged);
		}

		return WorldSettings && PlayerSettings;
	}

	/** How often a listener looks for a component that has not arrived yet. */
	constexpr float RetrySeconds = 0.5f;
}
