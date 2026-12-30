// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsWidgetBase.h"
#include "../EFModularSettingsSubsystem.h"
#include "../Components/EFWorldSettingsComponent.h"
#include "../Components/EFPlayerSettingsComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Internationalization/StringTableRegistry.h"
#include "TimerManager.h"

void UEFSettingsWidgetBase::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	
}

void UEFSettingsWidgetBase::SettingsPreConstruct_Implementation()
{
	if (SettingsLabel)
	{
		FSlateFontInfo SettingsLabelFontInfo = SettingsLabel->GetFont();
		SettingsLabelFontInfo.Size = SettingsLabelFontSize;
		SettingsLabel->SetFont(FSlateFontInfo(SettingsLabelFontInfo));
		SettingsLabel->SetText(SettingsDisplayName);
	}
}

void UEFSettingsWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	SettingsPreConstruct();
	
	TryBindToSettingsSources();
}

void UEFSettingsWidgetBase::NativeDestruct()
{
	UnbindSettingsSources();
	Super::NativeDestruct();
}

void UEFSettingsWidgetBase::UnbindSettingsSources()
{
	if (auto* World = BindingWorld.Get())
		World->GetTimerManager().ClearTimer(BindingRetryTimer);
	if (auto* Subsystem = BoundLocal.Get())
	{
		Subsystem->OnSettingsChanged.RemoveDynamic(this, &UEFSettingsWidgetBase::OnSettingChanged);
		Subsystem->OnDeviceRulesChanged.RemoveDynamic(this, &UEFSettingsWidgetBase::RefreshFromSetting);
	}
	if (auto* Component = BoundWorld.Get())
		Component->OnSettingChanged.RemoveDynamic(this, &UEFSettingsWidgetBase::OnSettingChanged);
	if (auto* Component = BoundPlayer.Get())
		Component->OnSettingChanged.RemoveDynamic(this, &UEFSettingsWidgetBase::OnSettingChanged);
	BoundLocal.Reset();
	BoundWorld.Reset();
	BoundPlayer.Reset();
	BindingWorld.Reset();
}

void UEFSettingsWidgetBase::TryBindToSettingsSources()
{
	UnbindSettingsSources();
	UWorld* World = GetWorld();
	if (!World) return;
	BindingWorld = World;
	const bool bAuto = SettingsSource == EEFSettingsSource::Auto;
	if (auto* Game = World->GetGameInstance(); Game && (bAuto || SettingsSource == EEFSettingsSource::Local))
	{
		BoundLocal = Game->GetSubsystem<UEFModularSettingsSubsystem>();
		if (BoundLocal.IsValid())
		{
			BoundLocal->OnSettingsChanged.AddUniqueDynamic(this, &UEFSettingsWidgetBase::OnSettingChanged);
			BoundLocal->OnDeviceRulesChanged.AddUniqueDynamic(this, &UEFSettingsWidgetBase::RefreshFromSetting);
		}
	}
	if (auto* State = World->GetGameState(); State && (bAuto || SettingsSource == EEFSettingsSource::World))
	{
		BoundWorld = State->FindComponentByClass<UEFWorldSettingsComponent>();
		if (BoundWorld.IsValid())
			BoundWorld->OnSettingChanged.AddUniqueDynamic(this, &UEFSettingsWidgetBase::OnSettingChanged);
	}
	if (auto* Controller = GetOwningPlayer(); Controller && (bAuto || SettingsSource == EEFSettingsSource::Player))
	{
		if (APlayerState* Player = Controller->PlayerState)
		{
			BoundPlayer = Player->FindComponentByClass<UEFPlayerSettingsComponent>();
			if (BoundPlayer.IsValid())
				BoundPlayer->OnSettingChanged.AddUniqueDynamic(this, &UEFSettingsWidgetBase::OnSettingChanged);
		}
	}

	if (auto* Setting = GetTrackedSetting())
		ShowSetting(*Setting);
	else if (SettingsSource != EEFSettingsSource::Local)
		World->GetTimerManager().SetTimer(BindingRetryTimer, this, &UEFSettingsWidgetBase::TryBindToSettingsSources, 0.5f, false);
}

UEFModularSettingsBase* UEFSettingsWidgetBase::GetTrackedSetting() const
{
	return UEFModularSettingsLibrary::GetModularSetting(this, SettingsTag, SettingsSource);
}

void UEFSettingsWidgetBase::RefreshFromSetting()
{
	if (auto* Setting = GetTrackedSetting())
		ShowSetting(*Setting);
}

void UEFSettingsWidgetBase::OnSettingChanged(UEFModularSettingsBase* ChangedSetting)
{
	// Identical tags are allowed in different scopes. Only the resolved owner can update the control.
	if (ChangedSetting && ChangedSetting->SettingTag == SettingsTag && ChangedSetting == GetTrackedSetting())
		ShowSetting(*ChangedSetting);
}

void UEFSettingsWidgetBase::ShowSetting(UEFModularSettingsBase& Setting)
{
	TGuardValue<bool> Refreshing(bIsRefreshing, true);
	ShowAvailability(Setting);
	OnTrackedSettingsChanged(&Setting);
}

void UEFSettingsWidgetBase::ShowAvailability(const UEFModularSettingsBase& Setting)
{
	// Only what was done here is undone: the page can have its own reasons to hide or disable a row.
	if (!Setting.IsVisibleOnThisDevice())
	{
		if (GetVisibility() != ESlateVisibility::Collapsed)
		{
			VisibilityWhenShown = GetVisibility();
			SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	else if (VisibilityWhenShown.IsSet())
	{
		SetVisibility(VisibilityWhenShown.GetValue());
		VisibilityWhenShown.Reset();
	}

	// Only the server changes the world's settings.
	const UEFWorldSettingsComponent* WorldSettings = Setting.GetTypedOuter<UEFWorldSettingsComponent>();
	if (!Setting.IsEditableOnThisDevice() || (WorldSettings && WorldSettings->GetOwnerRole() != ROLE_Authority))
	{
		if (GetIsEnabled())
		{
			bDisabledBySetting = true;
			SetIsEnabled(false);
		}
	}
	else if (bDisabledBySetting)
	{
		bDisabledBySetting = false;
		SetIsEnabled(true);
	}
}

void UEFSettingsWidgetBase::ChangeSetting(TFunctionRef<void(bool bApplyImmediately)> Change)
{
	if (bIsRefreshing)
	{
		return;
	}

	Change(ConfirmationType == EEFSettingConfirmationType::Instant);
	RefreshFromSetting();
}

FText UEFSettingsWidgetBase::GetOptionLabel(const UEFModularSettingsMultiSelect& Setting, int32 Index)
{
	const FText Text = Setting.GetOptionText(Index);
	return Setting.IsIndexLocked(Index) ? FText::Format(LOCTABLE("ExtendedFramework", "Settings.LockedFormat"), Text) : Text;
}
