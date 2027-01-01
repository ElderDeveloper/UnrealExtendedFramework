// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsWidgetBase.h"
#include "../EFModularSettingsSubsystem.h"
#include "../EFSettingsSources.h"
#include "../Components/EFWorldSettingsComponent.h"
#include "../Components/EFPlayerSettingsComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Internationalization/StringTableRegistry.h"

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
	if (!SourceWatch.IsValid())
	{
		SourceWatch = EFSettingsSources::Watch(FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &ThisClass::CheckSettingSource));
	}
	TryBindToSettingsSources();
}

void UEFSettingsWidgetBase::NativeDestruct()
{
	EFSettingsSources::StopWatching(SourceWatch);
	UnbindSettingsSources();
	Super::NativeDestruct();
}

void UEFSettingsWidgetBase::UnbindSettingsSources()
{
	ShownSetting.Reset();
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
	else if (GetIsEnabled())
	{
		// The old controller may have gone away before its replacement is ready.
		bDisabledBySetting = true;
		SetIsEnabled(false);
	}
}

UEFModularSettingsBase* UEFSettingsWidgetBase::GetTrackedSetting() const
{
	return UEFModularSettingsLibrary::GetModularSetting(this, SettingsTag, SettingsSource);
}

void UEFSettingsWidgetBase::CheckSettingSource()
{
	// Auto may have already resolved a fallback when a more specific row arrives.
	// Compare the actual object too, as the component may outlive a replicated row.
	if (!SourceWatch.IsValid() || bIsRefreshing) return;
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		EFSettingsSources::StopWatching(SourceWatch);
		UnbindSettingsSources();
		return;
	}
	if (World != BindingWorld.Get() || ShownSetting.IsStale() || ShownSetting.Get() != GetTrackedSetting())
		TryBindToSettingsSources();
}

void UEFSettingsWidgetBase::RefreshFromSetting()
{
	auto* Setting = GetTrackedSetting();
	if (SourceWatch.IsValid() && (ShownSetting.IsStale() || ShownSetting.Get() != Setting))
		TryBindToSettingsSources();
	else if (Setting)
		ShowSetting(*Setting);
}

void UEFSettingsWidgetBase::OnSettingChanged(UEFModularSettingsBase* ChangedSetting)
{
	// Identical tags are allowed in different scopes. Only the resolved owner can update the control.
	if (ChangedSetting && ChangedSetting->SettingTag == SettingsTag && ChangedSetting == GetTrackedSetting())
		RefreshFromSetting();
}

void UEFSettingsWidgetBase::ShowSetting(UEFModularSettingsBase& Setting)
{
	TGuardValue<bool> Refreshing(bIsRefreshing, true);
	ShownSetting = &Setting;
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

	const auto* WorldSettings = Setting.GetTypedOuter<UEFWorldSettingsComponent>();
	const auto* PlayerSettings = Setting.GetTypedOuter<UEFPlayerSettingsComponent>();
	if (!Setting.IsEditableOnThisDevice() || (WorldSettings && !WorldSettings->CanEditSettings()) ||
		(PlayerSettings && !PlayerSettings->CanEditSettings()))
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

	// Never send input from the old row to a different scope between two polls.
	if (!ShownSetting.IsValid() || ShownSetting.Get() != GetTrackedSetting())
	{
		CheckSettingSource();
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
