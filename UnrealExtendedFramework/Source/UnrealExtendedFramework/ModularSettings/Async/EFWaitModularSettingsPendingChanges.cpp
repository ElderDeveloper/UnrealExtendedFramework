// Copyright Moon Punch Games. All Rights Reserved.

#include "EFWaitModularSettingsPendingChanges.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"

UEFWaitModularSettingsPendingChanges* UEFWaitModularSettingsPendingChanges::WaitForModularSettingsPendingChanges(UObject* WorldContextObject)
{
	auto* Node = NewObject<UEFWaitModularSettingsPendingChanges>();
	Node->WorldContextObject = WorldContextObject;
	Node->bWatchAllPlayers = true;
	return Node;
}

void UEFWaitModularSettingsPendingChanges::ReceiveChange(UEFModularSettingsBase*)
{
	if (!LocalSettings.IsValid()) return;
	const bool bPending = LocalSettings->HasPendingChanges();
	if (!LastPendingState.IsSet() || LastPendingState.GetValue() != bPending)
	{
		LastPendingState = bPending;
		OnStateChanged.Broadcast(bPending);
	}
}
