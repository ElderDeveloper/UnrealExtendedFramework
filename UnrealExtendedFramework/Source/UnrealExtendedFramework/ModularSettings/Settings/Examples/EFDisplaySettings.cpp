// Copyright Moon Punch Games. All Rights Reserved.

#include "EFDisplaySettings.h"

#include "GenericPlatform/GenericApplication.h"
#include "Misc/App.h"
#include "Widgets/SWindow.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Display Mode
// ─────────────────────────────────────────────────────────────────────────────

/** The size the game window has in this mode, the way the Resolution setting writes it. Empty when it is not known. */
static FString GetAppliedResolution(EWindowMode::Type WindowMode)
{
	if (WindowMode == EWindowMode::WindowedFullscreen)
	{
		int32 MonitorWidth = 0;
		int32 MonitorHeight = 0;
		UEFMonitorLibrary::GetCurrentMonitorResolution(MonitorWidth, MonitorHeight);
		if (MonitorWidth > 0 && MonitorHeight > 0)
		{
			return FString::Printf(TEXT("%dx%d"), MonitorWidth, MonitorHeight);
		}
	}

	if (GEngine && GEngine->GameViewport)
	{
		FVector2D ViewportSize;
		GEngine->GameViewport->GetViewportSize(ViewportSize);
		if (ViewportSize.X > 0.0f && ViewportSize.Y > 0.0f)
		{
			return FString::Printf(TEXT("%.0fx%.0f"), ViewportSize.X, ViewportSize.Y);
		}
	}

	if (const UGameUserSettings* UserSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		const FIntPoint Resolution = UserSettings->GetScreenResolution();
		if (Resolution.X > 0 && Resolution.Y > 0)
		{
			return FString::Printf(TEXT("%dx%d"), Resolution.X, Resolution.Y);
		}
	}

	return FString();
}

void UEFDisplayModeSetting::SyncResolutionSetting(const UEFModularSettingsBase& Setting, EWindowMode::Type WindowMode)
{
	UEFModularSettingsMultiSelect* ResolutionSetting = Cast<UEFModularSettingsMultiSelect>(
		UEFModularSettingsLibrary::GetModularSetting(
			&Setting,
			FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Resolution")),
			EEFSettingsSource::Local));

	if (!ResolutionSetting)
	{
		return;
	}

	ResolutionSetting->RefreshNow();

	const FString AppliedResolution = GetAppliedResolution(WindowMode);
	if (AppliedResolution.IsEmpty())
	{
		return;
	}

	ResolutionSetting->SetValueFromString(AppliedResolution);
	ResolutionSetting->SaveCurrentValue();
	ResolutionSetting->ClearDirty();
	ResolutionSetting->NotifyValueChanged();
}


// ─────────────────────────────────────────────────────────────────────────────
//  Display Monitor
// ─────────────────────────────────────────────────────────────────────────────
namespace EFDisplayMonitor
{
	static const TCHAR* const Primary = TEXT("Primary");

	/** A screen the setting offers beside the primary one. */
	struct FScreen
	{
		FString Option;
		int32 Index = INDEX_NONE;
		FIntPoint Size = FIntPoint::ZeroValue;
	};

	static TArray<FScreen> GetOtherScreens()
	{
		FDisplayMetrics DisplayMetrics;
		FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

		TArray<FScreen> Screens;
		for (int32 Index = 0; Index < DisplayMetrics.MonitorInfo.Num(); ++Index)
		{
			const FMonitorInfo& Monitor = DisplayMetrics.MonitorInfo[Index];
			if (Monitor.bIsPrimary)
			{
				continue;
			}

			// The id stays the same between sessions, while the order can change when a screen is plugged in.
			FString Option = Monitor.ID;
			if (Option.IsEmpty() || Screens.ContainsByPredicate([&Option](const FScreen& Screen) { return Screen.Option == Option; }))
			{
				Option += FString::Printf(TEXT("#%d"), Index + 1);
			}
			Screens.Add({ Option, Index, FIntPoint(Monitor.NativeWidth, Monitor.NativeHeight) });
		}
		return Screens;
	}
}

void UEFDisplayMonitorSetting::ListMonitors()
{
	const FString Selected = GetValueAsString();

	Values = { EFDisplayMonitor::Primary };
	DisplayNames = { LOCTABLE("ExtendedFramework", "Settings.DisplayPrimary") };
	for (const EFDisplayMonitor::FScreen& Screen : EFDisplayMonitor::GetOtherScreens())
	{
		Values.Add(Screen.Option);
		DisplayNames.Add(FText::Format(LOCTABLE("ExtendedFramework", "Settings.DisplayMonitorFormat"),
			FText::FromString(FString::FromInt(Screen.Index + 1)),
			FText::FromString(FString::FromInt(Screen.Size.X)),
			FText::FromString(FString::FromInt(Screen.Size.Y))));
	}

	SelectedIndex = FMath::Max(0, Values.Find(Selected));
}

void UEFDisplayMonitorSetting::RefreshValues_Implementation()
{
	const FString Selected = GetValueAsString();
	ListMonitors();
	if (!Values.Contains(Selected))
	{
		// Unplugged. The system has moved the window to a screen that is left.
		MissingMonitor = Selected;
	}
}

void UEFDisplayMonitorSetting::SetSelectedIndex_Implementation(int32 Index)
{
	MissingMonitor.Reset();
	Super::SetSelectedIndex_Implementation(Index);
}

FString UEFDisplayMonitorSetting::GetValueToSave() const
{
	return MissingMonitor.IsEmpty() ? Super::GetValueToSave() : MissingMonitor;
}

FString UEFDisplayMonitorSetting::AdjustValueToDevice(const FString& InValue) const
{
	return InValue.Equals(TEXT("Secondary"), ESearchCase::IgnoreCase) && Values.Num() > 1
		? Values[1]
		: Super::AdjustValueToDevice(InValue);
}

int32 UEFDisplayMonitorSetting::FindSelectedMonitor() const
{
	const FString Selected = GetValueAsString();
	if (Selected == EFDisplayMonitor::Primary)
	{
		return UEFMonitorLibrary::GetPrimaryMonitorIndex();
	}

	const TArray<EFDisplayMonitor::FScreen> Screens = EFDisplayMonitor::GetOtherScreens();
	const EFDisplayMonitor::FScreen* Screen = Screens.FindByPredicate([&Selected](const EFDisplayMonitor::FScreen& Candidate) { return Candidate.Option == Selected; });
	return Screen ? Screen->Index : INDEX_NONE;
}

void UEFDisplayMonitorSetting::Apply_Implementation()
{
	if (!GetWorld() || !FApp::CanEverRender() || !IsSupportedOnThisMachine())
	{
		return;
	}

#if WITH_EDITOR
	if (GIsEditor)
	{
		return;
	}
#endif

	if (GetValueAsString() == EFDisplayMonitor::Primary && !bHasMovedWindow)
	{
		return;
	}
	bHasMovedWindow = true;

	if (MoveHandle.IsValid())
	{
		// Still moving. The steps read the selection when they run; only the last one has to be told of a new one.
		if (MoveStep == EMoveStep::RestoreMode)
		{
			MoveStep = EMoveStep::Move;
		}
		return;
	}

	MoveStep = EMoveStep::LeaveFullscreen;
	MoveHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		const bool bContinue = TickMove();
		if (!bContinue)
		{
			MoveHandle.Reset();
		}
		return bContinue;
	}));
}

bool UEFDisplayMonitorSetting::TickMove()
{
	// The saved settings are applied before the game opens its window.
	const TSharedPtr<SWindow> Window = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr;
	UGameUserSettings* UserSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Window.IsValid() || !UserSettings)
	{
		return true;
	}

	const int32 Monitor = FindSelectedMonitor();
	switch (MoveStep)
	{
	case EMoveStep::LeaveFullscreen:
		if (Monitor == INDEX_NONE || Monitor == UEFMonitorLibrary::GetGameWindowMonitorIndex())
		{
			return false;
		}

		MoveStep = EMoveStep::Move;
		if (Window->GetWindowMode() == EWindowMode::Windowed)
		{
			return TickMove();
		}

		// A window that fills its screen cannot be moved. The engine puts it on the screen it is on when it fills one
		// again. Not saved: the player's mode comes back in a moment.
		ModeToRestore = UserSettings->GetFullscreenMode();
		UserSettings->SetFullscreenMode(EWindowMode::Windowed);
		UserSettings->ApplyResolutionSettings(false);
		return true;

	case EMoveStep::Move:
		UEFMonitorLibrary::MoveGameWindowToMonitor(Monitor);
		MoveStep = EMoveStep::RestoreMode;
		return true;

	case EMoveStep::RestoreMode:
		if (ModeToRestore.IsSet())
		{
			UserSettings->SetFullscreenMode(ModeToRestore.GetValue());
			ModeToRestore.Reset();

			// The resolution was chosen for a larger screen.
			const FDisplayInfo Screen = UEFMonitorLibrary::GetMonitorInfoByIndex(UEFMonitorLibrary::GetGameWindowMonitorIndex());
			const FIntPoint Resolution = UserSettings->GetScreenResolution();
			if (Resolution.X > Screen.NativeWidth || Resolution.Y > Screen.NativeHeight)
			{
				UserSettings->SetScreenResolution(FIntPoint(Screen.NativeWidth, Screen.NativeHeight));
				UserSettings->SaveSettings();
			}
			UserSettings->ApplyResolutionSettings(false);
		}

		UE_LOG(LogTemp, Log, TEXT("Applied Display Monitor: %s"), *GetValueAsString());
		UEFDisplayModeSetting::SyncResolutionSetting(*this, UserSettings->GetFullscreenMode());
		return false;
	}
	return false;
}
