// Copyright Moon Punch Games. All Rights Reserved.

#include "EFLocalPlayerSettingsSubsystem.h"

#include "EFModularSettingsSubsystem.h"
#include "Components/EFPlayerSettingsComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Systems/Input/EFInputPreferencesSubsystem.h"

void UEFLocalPlayerSettingsSubsystem::Deinitialize()
{
	if (PendingApplyHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PendingApplyHandle);
		PendingApplyHandle.Reset();
	}
	Super::Deinitialize();
}

void UEFLocalPlayerSettingsSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);

	if (!NewPlayerController || PendingApplyHandle.IsValid())
	{
		return;
	}

	// The controller is still being set up and has no input objects yet, so the settings follow a tick later. A world
	// timer would not do: those stand still while the game is paused.
	PendingApplyHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		PendingApplyHandle.Reset();
		ApplySettings();
		return false;
	}), 0.0f);
}

void UEFLocalPlayerSettingsSubsystem::ApplySettings()
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const UGameInstance* GameInstance = LocalPlayer ? LocalPlayer->GetGameInstance() : nullptr;
	if (!GameInstance)
	{
		return;
	}

	if (const UEFInputPreferencesSubsystem* Controls = LocalPlayer->GetSubsystem<UEFInputPreferencesSubsystem>())
	{
		Controls->ApplyToController();
	}

	if (UEFModularSettingsSubsystem* Settings = GameInstance->GetSubsystem<UEFModularSettingsSubsystem>())
	{
		Settings->ApplyPlayerControllerSettings();
	}

	// The player's own settings apply themselves once they have loaded. Here for a player state that outlives its
	// controller.
	const APlayerController* Controller = LocalPlayer->GetPlayerController(LocalPlayer->GetWorld());
	const APlayerState* PlayerState = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
	if (UEFPlayerSettingsComponent* Component = PlayerState ? PlayerState->FindComponentByClass<UEFPlayerSettingsComponent>() : nullptr)
	{
		Component->ApplyPlayerControllerSettings();
	}
}
