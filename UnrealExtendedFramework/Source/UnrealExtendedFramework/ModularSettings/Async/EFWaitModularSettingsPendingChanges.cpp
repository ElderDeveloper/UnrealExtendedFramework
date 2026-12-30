// Copyright Moon Punch Games. All Rights Reserved.

#include "EFWaitModularSettingsPendingChanges.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "TimerManager.h"
#include "UnrealExtendedFramework/ModularSettings/EFSettingsSources.h"

UEFWaitModularSettingsPendingChanges* UEFWaitModularSettingsPendingChanges::WaitForModularSettingsPendingChanges(UObject* WorldContextObject)
{
	UEFWaitModularSettingsPendingChanges* Node = NewObject<UEFWaitModularSettingsPendingChanges>();
	Node->WorldContextObject = WorldContextObject;
	Node->bLastKnownPendingState = false;
	return Node;
}

void UEFWaitModularSettingsPendingChanges::Activate()
{
	Super::Activate();

	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	if (!World)
	{
		UE_LOG(LogTemp, Error, TEXT("UEFWaitModularSettingsPendingChanges: Invalid WorldContextObject provided."));
		return;
	}

	if (UEFModularSettingsSubsystem* SettingsSubsystem = EFSettingsSources::GetSubsystem(*World))
	{
		SettingsSubsystem->OnSettingsLoaded.AddUniqueDynamic(this, &UEFWaitModularSettingsPendingChanges::CheckPendingState);

		// Initial check and immediate broadcast so the UI can set itself correctly on begin play
		bLastKnownPendingState = SettingsSubsystem->HasPendingChanges();
		OnStateChanged.Broadcast(bLastKnownPendingState);

		Listen();
	}
}

void UEFWaitModularSettingsPendingChanges::Listen()
{
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	if (!GameInstance)
	{
		return;
	}

	// Every local player's settings count, and the local and the world's even without a player.
	TArray<const APlayerState*> Players;
	for (const ULocalPlayer* LocalPlayer : GameInstance->GetLocalPlayers())
	{
		const APlayerController* Controller = LocalPlayer ? LocalPlayer->GetPlayerController(World) : nullptr;
		Players.Add(Controller ? Controller->PlayerState : nullptr);
	}
	if (Players.IsEmpty())
	{
		Players.Add(nullptr);
	}

	bool bFoundComponents = true;
	for (const APlayerState* Player : Players)
	{
		bFoundComponents &= EFSettingsSources::ForEachDelegate(*World, Player, [this](auto& OnChanged)
		{
			OnChanged.AddUniqueDynamic(this, &UEFWaitModularSettingsPendingChanges::OnSettingChanged);
		});
	}

	CheckPendingState();

	// On a client the world's and the player's settings can arrive after the node has started.
	if (!bFoundComponents)
	{
		World->GetTimerManager().SetTimer(RetryTimer, this, &UEFWaitModularSettingsPendingChanges::Listen, EFSettingsSources::RetrySeconds, false);
	}
}

void UEFWaitModularSettingsPendingChanges::OnSettingChanged(UEFModularSettingsBase* ChangedSetting)
{
	CheckPendingState();
}

void UEFWaitModularSettingsPendingChanges::CheckPendingState()
{
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	const UEFModularSettingsSubsystem* SettingsSubsystem = World ? EFSettingsSources::GetSubsystem(*World) : nullptr;
	if (!SettingsSubsystem)
	{
		return;
	}

	// Only broadcast if the state actually changed (from true to false or false to true)
	const bool bCurrentState = SettingsSubsystem->HasPendingChanges();
	if (bCurrentState != bLastKnownPendingState)
	{
		bLastKnownPendingState = bCurrentState;
		OnStateChanged.Broadcast(bCurrentState);
	}
}
