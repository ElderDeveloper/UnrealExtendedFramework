// Copyright Moon Punch Games. All Rights Reserved.


#include "EFWaitModularSettingsChange.h"
#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "TimerManager.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/EFSettingsSources.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"


UEFWaitModularSettingsChange* UEFWaitModularSettingsChange::WaitForModularSettingsChange(UObject* WorldContextObject,FGameplayTag SettingTag)
{
	UEFWaitModularSettingsChange* Node = NewObject<UEFWaitModularSettingsChange>();
	Node->SettingTag = SettingTag;
	Node->WorldContextObject = WorldContextObject;
	
	return Node;
}

void UEFWaitModularSettingsChange::Activate()
{
	Super::Activate();

	if (!GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull))
	{
		UE_LOG(LogTemp, Error, TEXT("UEFWaitModularSettingsChange: Invalid WorldContextObject provided."));
		return;
	}

	Listen();
}

void UEFWaitModularSettingsChange::Listen()
{
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	if (!World)
	{
		return;
	}

	// A widget's own player, as in UEFModularSettingsLibrary::GetModularSetting.
	const UUserWidget* Widget = Cast<UUserWidget>(WorldContextObject);
	const APlayerController* Controller = Widget ? Widget->GetOwningPlayer() : World->GetFirstPlayerController();
	const bool bFoundComponents = EFSettingsSources::ForEachDelegate(*World, Controller ? Controller->PlayerState : nullptr, [this](auto& OnChanged)
	{
		OnChanged.AddUniqueDynamic(this, &UEFWaitModularSettingsChange::OnSettingChanged);
	});

	// On a client the world's and the player's settings can arrive after the node has started.
	if (!bFoundComponents && !UEFModularSettingsLibrary::HasModularSetting(WorldContextObject, SettingTag))
	{
		World->GetTimerManager().SetTimer(RetryTimer, this, &UEFWaitModularSettingsChange::Listen, EFSettingsSources::RetrySeconds, false);
	}
}

void UEFWaitModularSettingsChange::OnSettingChanged(UEFModularSettingsBase* ChangedSetting)
{
	if (ChangedSetting && ChangedSetting->SettingTag == SettingTag)
	{
		OnTriggered.Broadcast(ChangedSetting);
	}
}
