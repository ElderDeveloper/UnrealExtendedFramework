// Copyright Moon Punch Games. All Rights Reserved.

#include "EFDisplaySettings.h"

#include "Engine/World.h"
#include "GenericPlatform/GenericApplication.h"
#include "Libraries/Monitor/EFMonitorModes.h"
#include "Misc/App.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Display Mode
// ─────────────────────────────────────────────────────────────────────────────

namespace EFDisplayMode
{
	static void CancelTicker(FTSTicker::FDelegateHandle& Handle)
	{
		if (Handle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Handle);
		Handle.Reset();
	}

	static UEFModularSettingsMultiSelect* Resolution(const UEFModularSettingsBase& Setting)
	{
		return Cast<UEFModularSettingsMultiSelect>(UEFModularSettingsLibrary::GetModularSetting(
			&Setting, FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Resolution"), false), EEFSettingsSource::Local));
	}

	static bool WaitForOutput(const UEFModularSettingsBase& Setting, EWindowMode::Type Mode)
	{
		if (Mode == EWindowMode::Fullscreen &&
			(!GEngine || !GEngine->GameViewport || !GEngine->GameViewport->GetWindow().IsValid())) return true;
		const auto* Monitor = Cast<UEFDisplayMonitorSetting>(UEFModularSettingsLibrary::GetModularSetting(
			&Setting, FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMonitor"), false), EEFSettingsSource::Local));
		return Monitor && Monitor->IsMovingWindow();
	}

	static FString Format(FIntPoint Size)
	{
		return FString::Printf(TEXT("%dx%d"), Size.X, Size.Y);
	}

	static bool MayUse(const UEFModularSettingsMultiSelect* Row, FIntPoint Size)
	{
		if (!Row) return true;
		const FString Value = Format(Size);
		return (Row->IsEditableOnThisDevice() || Row->GetSavedValueAsString() == Value) &&
			Row->IsOptionOffered(Value) && !Row->IsOptionLocked(Value);
	}

	static FIntPoint FullscreenSize(const UEFModularSettingsBase& Setting, FIntPoint Preferred)
	{
		if (UEFMonitorLibrary::GetCurrentOutputId().IsEmpty()) return FIntPoint::ZeroValue;
		const auto Modes = UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions();
		const auto* Row = Resolution(Setting);
		if (Modes.Contains(Preferred) && MayUse(Row, Preferred)) return Preferred;

		// A saved or windowed size can fit the panel without being a mode at all.
		// Prefer the actual desktop when offered, then the largest verified mode.
		FDisplayMetrics Metrics;
		FDisplayMetrics::RebuildDisplayMetrics(Metrics);
		const int32 Index = UEFMonitorLibrary::GetGameWindowMonitorIndex();
		if (Metrics.MonitorInfo.IsValidIndex(Index))
		{
			const FIntPoint Desktop = EFMonitorModes::Desktop(Metrics.MonitorInfo[Index]);
			if (Modes.Contains(Desktop) && MayUse(Row, Desktop)) return Desktop;
		}
		for (int32 I = Modes.Num() - 1; I >= 0; --I)
		{
			if (MayUse(Row, Modes[I])) return Modes[I];
		}
		return FIntPoint::ZeroValue;
	}

	static FIntPoint LiveSize(EWindowMode::Type Mode)
	{
		if (!GEngine || !GEngine->GameViewport || !GEngine->GameViewport->Viewport ||
			!GEngine->GameViewport->GetWindow().IsValid() ||
			GEngine->GameViewport->GetWindow()->GetWindowMode() != Mode) return FIntPoint::ZeroValue;
		const auto* User = GEngine->GetGameUserSettings();
		const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
		return User && User->GetFullscreenMode() == Mode && User->GetScreenResolution() == Size
			? Size : FIntPoint::ZeroValue;
	}

	static void ApplyMode(const UEFModularSettingsBase& Setting, UGameUserSettings& User,
		EWindowMode::Type Mode, bool bSaveMode)
	{
		const FIntPoint Preferred = User.GetScreenResolution();
		if (Mode == EWindowMode::Fullscreen)
		{
			const FIntPoint Size = FullscreenSize(Setting, Preferred);
			if (Size == FIntPoint::ZeroValue)
			{
				// Let the OS manage the desktop. Never invent a resolution for an unknown output.
				Mode = EWindowMode::WindowedFullscreen;
			}
			else if (Size != Preferred)
			{
				User.SetScreenResolution(Size);
			}
		}

		UEFRenderSettingsLibrary::QueueApply(&Setting);
		User.SetFullscreenMode(Mode);
		User.ApplyResolutionSettings(false);
		if (bSaveMode || User.GetScreenResolution() != Preferred) User.SaveSettings();
		UEFDisplayModeSetting::SyncResolutionSetting(Setting, Mode);
	}
}

void UEFDisplayModeSetting::Apply_Implementation()
{
	if (!IsInGameThread() || !GEngine || !GetWorld() || IsRunningDedicatedServer() || IsRunningCommandlet() ||
		!FApp::CanEverRender() || !IsIndexOffered(SelectedIndex) || IsIndexLocked(SelectedIndex)) return;
#if WITH_EDITOR
	if (GIsEditor && GetWorld()->WorldType != EWorldType::Game) return;
#endif

	const FString Choice = Values[SelectedIndex];
	EWindowMode::Type Mode;
	if (Choice == TEXT("Windowed")) Mode = EWindowMode::Windowed;
	else if (Choice == TEXT("Borderless")) Mode = EWindowMode::WindowedFullscreen;
	else if (Choice == TEXT("Fullscreen")) Mode = EWindowMode::Fullscreen;
	else return;

	EFDisplayMode::CancelTicker(PendingMode);
	if (EFDisplayMode::WaitForOutput(*this, Mode))
	{
		// Do not choose a fullscreen size for the primary while the destination is still unknown.
		PendingMode = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Choice, Mode](float)
		{
			const bool bCurrent = GEngine && GetWorld() && GetValueAsString() == Choice;
			if (bCurrent && EFDisplayMode::WaitForOutput(*this, Mode)) return true;
			PendingMode.Reset();
			if (bCurrent) Apply_Implementation();
			return false;
		}));
		return;
	}

	if (UGameUserSettings* User = GEngine->GetGameUserSettings())
	{
		EFDisplayMode::ApplyMode(*this, *User, Mode, /*bSaveMode*/ true);
	}
	else if (Mode != EWindowMode::Fullscreen && GEngine->GameViewport && GEngine->GameViewport->GetWindow().IsValid())
	{
		GEngine->GameViewport->GetWindow()->SetWindowMode(Mode);
	}
}

void UEFDisplayModeSetting::OnUnregistered()
{
	EFDisplayMode::CancelTicker(PendingMode);
	Super::OnUnregistered();
}

void UEFDisplayModeSetting::SyncResolutionSetting(const UEFModularSettingsBase& Setting, EWindowMode::Type WindowMode)
{
	// A borderless desktop is not the player's windowed/fullscreen preference. During a
	// transition Slate can also still report the old viewport; never persist that as the new one.
	if (!IsInGameThread() || WindowMode == EWindowMode::WindowedFullscreen) return;
	const FIntPoint Size = EFDisplayMode::LiveSize(WindowMode);
	if (Size.X <= 0 || Size.Y <= 0) return;
	const FString OutputId = UEFMonitorLibrary::GetCurrentOutputId();
	auto* Row = EFDisplayMode::Resolution(Setting);
	if (OutputId.IsEmpty() || !Row || Row->HasUnappliedChange() || !Row->IsEditableOnThisDevice() ||
		!EFDisplayMode::MayUse(Row, Size)) return;

	// Only refresh the choices. RefreshNow would also apply a held save from another screen.
	Row->RefreshValues();
	const FString Value = EFDisplayMode::Format(Size);
	if (!GEngine || Row != EFDisplayMode::Resolution(Setting) || !Row->Validate(Value) ||
		!Row->IsEditableOnThisDevice() || Row->HasUnappliedChange() || EFDisplayMode::LiveSize(WindowMode) != Size ||
		UEFMonitorLibrary::GetCurrentOutputId() != OutputId ||
		!UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions().Contains(Size)) return;
	const int32 Index = Row->Values.Find(Value);
	if (!Row->IsIndexOffered(Index) || Row->IsIndexLocked(Index)) return;

	Row->SetValueFromString(Value);
	if (Row->GetValueAsString() != Value) return;
	Row->SaveCurrentValue();
	Row->NotifyValueChanged();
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

void UEFDisplayMonitorSetting::OnUnregistered()
{
	EFDisplayMode::CancelTicker(MoveHandle);
	// The windowed step is temporary. Keep it out of any save made during shutdown,
	// without applying another screen change or queuing work for the next game.
	UGameUserSettings* User = MovingSettings.Get();
	if (ModeToRestore.IsSet() && User && GEngine && User == GEngine->GetGameUserSettings() &&
		User->GetFullscreenMode() == EWindowMode::Windowed)
	{
		User->SetFullscreenMode(ModeToRestore.GetValue());
	}
	MovingSettings.Reset();
	ModeToRestore.Reset();
	MoveStep = EMoveStep::LeaveFullscreen;
	bHasMovedWindow = false;
	Super::OnUnregistered();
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
		MovingSettings = UserSettings;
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
			const auto Mode = ModeToRestore.GetValue();
			ModeToRestore.Reset();
			MovingSettings.Reset();
			// Validate on the actual destination, including when the move was refused or the
			// requested monitor disappeared. A resolution from the old display is only a preference.
			EFDisplayMode::ApplyMode(*this, *UserSettings, Mode, /*bSaveMode*/ false);
		}
		else
		{
			UEFDisplayModeSetting::SyncResolutionSetting(*this, UserSettings->GetFullscreenMode());
		}
		return false;
	}
	return false;
}
