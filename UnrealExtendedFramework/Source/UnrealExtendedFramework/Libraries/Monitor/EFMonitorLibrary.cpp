// Copyright Moon Punch Games. All Rights Reserved.


#include "EFMonitorLibrary.h"
#include "EFMonitorModes.h"
#include "GenericPlatform/GenericWindow.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "GenericPlatform/GenericApplication.h"
#include "HAL/ThreadingBase.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"


// ================================ SHARED HELPER ================================

EMonitorAspectRatio UEFMonitorLibrary::ClassifyAspectRatio(int32 Width, int32 Height, float& Ratio, bool& IsWide)
{
	// BUG FIX: Guard against division by zero
	if (Height <= 0)
	{
		Ratio = 0.f;
		IsWide = false;
		return EMonitorAspectRatio::Custom;
	}

	Ratio = (float)Width / (float)Height;
	EMonitorAspectRatio AspRatio = EMonitorAspectRatio::Custom;

	float asp = ((float)Width / 4.0f) * 3.0f;
	if ((int32)asp == Height)
	{
		AspRatio = EMonitorAspectRatio::Aspect4_3;
		IsWide = false;
	}
	asp = ((float)Width / 5.0f) * 4.0f;
	if ((int32)asp == Height)
	{
		AspRatio = EMonitorAspectRatio::Aspect5_4;
		IsWide = false;
	}
	asp = ((float)Width / 16.0f) * 9.0f;
	if ((int32)asp == Height)
	{
		AspRatio = EMonitorAspectRatio::Aspect16_9;
		IsWide = true;
	}
	asp = ((float)Width / 16.0f) * 10.0f;
	if ((int32)asp == Height)
	{
		AspRatio = EMonitorAspectRatio::Aspect16_10;
		IsWide = true;
	}
	if (AspRatio == EMonitorAspectRatio::Custom)
	{
		IsWide = Ratio > 1.334f;
	}
	return AspRatio;
}


// ================================ MONITOR INFO ================================

FDisplayInfo UEFMonitorLibrary::GetMonitorInfoByIndex(const int32 Index)
{
	// BUG FIX: Previously allocated FDisplayMetrics on heap with new/delete.
	// Stack allocation is sufficient and avoids leak risk.
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	FDisplayInfo mi;

	// BUG FIX: Added bounds check to prevent crash on invalid index
	if (!DisplayMetrics.MonitorInfo.IsValidIndex(Index))
	{
		UE_LOG(LogTemp, Warning, TEXT("GetMonitorInfoByIndex: Index %d out of range (have %d monitors)"), Index, DisplayMetrics.MonitorInfo.Num());
		return mi;
	}

	const auto& Monitor = DisplayMetrics.MonitorInfo[Index];
	mi.Name = Monitor.Name;
	mi.ID = Monitor.ID;
	mi.NativeWidth = Monitor.NativeWidth;
	mi.NativeHeight = Monitor.NativeHeight;
	mi.MaxResolution = Monitor.MaxResolution;
	if (mi.MaxResolution.X == 0 || mi.MaxResolution.Y == 0)
	{
		mi.MaxResolution.X = mi.NativeWidth;
		mi.MaxResolution.Y = mi.NativeHeight;
	}
	mi.DisplayRect.Left = Monitor.DisplayRect.Left;
	mi.DisplayRect.Top = Monitor.DisplayRect.Top;
	mi.DisplayRect.Right = Monitor.DisplayRect.Right;
	mi.DisplayRect.Bottom = Monitor.DisplayRect.Bottom;
	mi.WorkArea.Left = Monitor.WorkArea.Left;
	mi.WorkArea.Top = Monitor.WorkArea.Top;
	mi.WorkArea.Right = Monitor.WorkArea.Right;
	mi.WorkArea.Bottom = Monitor.WorkArea.Bottom;
	mi.bIsPrimary = Monitor.bIsPrimary;
	mi.DPI = Monitor.DPI;
	return mi;
}

int32 UEFMonitorLibrary::GetNAttachedMonitors()
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	return DisplayMetrics.MonitorInfo.Num();
}

EMonitorAspectRatio UEFMonitorLibrary::GetMonitorAspectRatio(int32 Index, float& Ratio, bool& IsWide)
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	if (!DisplayMetrics.MonitorInfo.IsValidIndex(Index))
	{
		Ratio = 0.f;
		IsWide = false;
		return EMonitorAspectRatio::Custom;
	}

	return ClassifyAspectRatio(
		DisplayMetrics.MonitorInfo[Index].NativeWidth,
		DisplayMetrics.MonitorInfo[Index].NativeHeight,
		Ratio, IsWide);
}

int32 UEFMonitorLibrary::GetPrimaryMonitorIndex()
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	for (int32 i = 0; i < DisplayMetrics.MonitorInfo.Num(); i++)
	{
		if (DisplayMetrics.MonitorInfo[i].bIsPrimary)
		{
			return i;
		}
	}
	return -1;
}

FIntPoint UEFMonitorLibrary::GetMaxMonitorResolution(int32 Index)
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	if (!DisplayMetrics.MonitorInfo.IsValidIndex(Index))
	{
		return FIntPoint(ForceInitToZero);
	}

	FIntPoint maxRes = DisplayMetrics.MonitorInfo[Index].MaxResolution;
	if (maxRes.X == 0 || maxRes.Y == 0)
	{
		maxRes.X = DisplayMetrics.MonitorInfo[Index].NativeWidth;
		maxRes.Y = DisplayMetrics.MonitorInfo[Index].NativeHeight;
	}
	return maxRes;
}

void UEFMonitorLibrary::GetMonitorSafeAreas(FRect& TitleSafeArea, float& TitleSafeRatio, FRect& ActionSafeArea)
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	TitleSafeArea.Left = DisplayMetrics.TitleSafePaddingSize.X;
	TitleSafeArea.Top = DisplayMetrics.TitleSafePaddingSize.Y;
	TitleSafeArea.Right = DisplayMetrics.TitleSafePaddingSize.Z;
	TitleSafeArea.Bottom = DisplayMetrics.TitleSafePaddingSize.W;
	TitleSafeRatio = DisplayMetrics.GetDebugTitleSafeZoneRatio();
	ActionSafeArea.Left = DisplayMetrics.ActionSafePaddingSize.X;
	ActionSafeArea.Top = DisplayMetrics.ActionSafePaddingSize.Y;
	ActionSafeArea.Right = DisplayMetrics.ActionSafePaddingSize.Z;
	ActionSafeArea.Bottom = DisplayMetrics.ActionSafePaddingSize.W;
}


void UEFMonitorLibrary::PrintDisplayInfoToLog()
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	DisplayMetrics.PrintToLog();
}

EMonitorAspectRatio UEFMonitorLibrary::GetResolutionAspectRatio(FIntPoint Resolution, float& Ratio, bool& IsWide)
{
	return ClassifyAspectRatio(Resolution.X, Resolution.Y, Ratio, IsWide);
}


// ================================ GAME WINDOW MONITOR ================================

int32 UEFMonitorLibrary::FindMonitorIndexForWindow(const FDisplayMetrics& DisplayMetrics, const FSlateRect& WindowBounds)
{
	int32 FallbackIndex = INDEX_NONE;
	int32 BestIndex = INDEX_NONE;
	double BestOverlap = 0.0;
	for (int32 MonitorIndex = 0; MonitorIndex < DisplayMetrics.MonitorInfo.Num(); ++MonitorIndex)
	{
		const FMonitorInfo& Monitor = DisplayMetrics.MonitorInfo[MonitorIndex];
		if (FallbackIndex == INDEX_NONE || Monitor.bIsPrimary)
		{
			FallbackIndex = MonitorIndex;
		}
		const float Width = FMath::Max(0.0f, FMath::Min(WindowBounds.Right, static_cast<float>(Monitor.DisplayRect.Right))
			- FMath::Max(WindowBounds.Left, static_cast<float>(Monitor.DisplayRect.Left)));
		const float Height = FMath::Max(0.0f, FMath::Min(WindowBounds.Bottom, static_cast<float>(Monitor.DisplayRect.Bottom))
			- FMath::Max(WindowBounds.Top, static_cast<float>(Monitor.DisplayRect.Top)));
		const double Overlap = static_cast<double>(Width) * Height;
		if (Overlap > BestOverlap || (Overlap > 0.0 && Overlap == BestOverlap && Monitor.bIsPrimary))
		{
			BestOverlap = Overlap;
			BestIndex = MonitorIndex;
		}
	}
	return BestIndex != INDEX_NONE ? BestIndex : FallbackIndex;
}

int32 UEFMonitorLibrary::GetGameWindowMonitorIndex()
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	FSlateRect WindowBounds(0.0f, 0.0f, 0.0f, 0.0f);
	if (FSlateApplication::IsInitialized() && GEngine && GEngine->GameViewport)
	{
		const TSharedPtr<SWindow> GameWindow = GEngine->GameViewport->GetWindow();
		if (GameWindow.IsValid()) WindowBounds = GameWindow->GetRectInScreen();
	}
	const int32 MonitorIndex = FindMonitorIndexForWindow(DisplayMetrics, WindowBounds);
	return MonitorIndex != INDEX_NONE ? MonitorIndex : 0;
}

void UEFMonitorLibrary::GetCurrentMonitorResolution(int32& OutWidth, int32& OutHeight)
{
	int32 MonitorIndex = GetGameWindowMonitorIndex();

	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	if (MonitorIndex >= 0 && MonitorIndex < DisplayMetrics.MonitorInfo.Num())
	{
		OutWidth = DisplayMetrics.MonitorInfo[MonitorIndex].NativeWidth;
		OutHeight = DisplayMetrics.MonitorInfo[MonitorIndex].NativeHeight;
	}
	else
	{
		OutWidth = DisplayMetrics.PrimaryDisplayWidth;
		OutHeight = DisplayMetrics.PrimaryDisplayHeight;
	}
}

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#endif

namespace EFMonitorModes
{
	static TSharedPtr<SWindow> GameWindow()
	{
		if (!IsInGameThread() || IsRunningDedicatedServer() || IsRunningCommandlet() ||
			!FSlateApplication::IsInitialized() || !GEngine || !GEngine->GameViewport) return nullptr;
		return GEngine->GameViewport->GetWindow();
	}

#if PLATFORM_WINDOWS
	static bool WindowOutput(const TSharedPtr<SWindow>& Window, MONITORINFOEXW& Info, bool bAllowStartup)
	{
		HMONITOR Output = nullptr;
		if (Window.IsValid())
		{
			const auto Native = Window->GetNativeWindow();
			const HWND Handle = Native.IsValid() ? static_cast<HWND>(Native->GetOSWindowHandle()) : nullptr;
			if (Handle)
			{
				if (!::IsWindow(Handle)) return false;
				Output = ::MonitorFromWindow(Handle, MONITOR_DEFAULTTONULL);
				if (!Output) return false;
			}
		}
		if (!Output)
		{
			// A game can apply its saved resolution before the viewport is constructed.
			if (!bAllowStartup || ::GetSystemMetrics(SM_CMONITORS) != 1) return false;
			Output = ::MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTONULL);
		}
		Info.cbSize = sizeof(Info);
		return Output && ::GetMonitorInfoW(Output, &Info) && Info.szDevice[0] &&
			Info.rcMonitor.right > Info.rcMonitor.left && Info.rcMonitor.bottom > Info.rcMonitor.top;
	}

	static FIntPoint WindowsLimit(const MONITORINFOEXW& Info)
	{
		FDisplayMetrics Metrics;
		FDisplayMetrics::RebuildDisplayMetrics(Metrics);
		// Do not use a different panel's EDID when Slate and Win32 disagree about bounds or monitor order.
		const FMonitorInfo* Match = nullptr;
		for (const FMonitorInfo& Monitor : Metrics.MonitorInfo)
		{
			const auto& Rect = Monitor.DisplayRect;
			if (Rect.Left != Info.rcMonitor.left || Rect.Top != Info.rcMonitor.top ||
				Rect.Right != Info.rcMonitor.right || Rect.Bottom != Info.rcMonitor.bottom) continue;
			if (Match) return FIntPoint::ZeroValue;
			Match = &Monitor;
		}
		return Match ? PanelLimit(*Match) : FIntPoint::ZeroValue;
	}

	static void AddWindowsMode(TArray<FIntPoint>& Modes, const DEVMODEW& Mode, FIntPoint Limit)
	{
		if ((Mode.dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)) != (DM_PELSWIDTH | DM_PELSHEIGHT) ||
			Mode.dmPelsWidth > static_cast<uint32>(MAX_int32) || Mode.dmPelsHeight > static_cast<uint32>(MAX_int32) ||
			((Mode.dmFields & DM_BITSPERPEL) && Mode.dmBitsPerPel < 24)) return;
		AddMode(Modes, FIntPoint(static_cast<int32>(Mode.dmPelsWidth), static_cast<int32>(Mode.dmPelsHeight)), Limit);
	}
#else
	static int32 WindowOutput(const SWindow& Window, FDisplayMetrics& Metrics)
	{
		FDisplayMetrics::RebuildDisplayMetrics(Metrics);
		const FSlateRect Bounds = Window.GetRectInScreen();
		const int32 Index = UEFMonitorLibrary::FindMonitorIndexForWindow(Metrics, Bounds);
		if (!Metrics.MonitorInfo.IsValidIndex(Index)) return INDEX_NONE;
		// FindMonitorIndexForWindow deliberately falls back to primary at startup. A mode change needs real overlap.
		const auto& Rect = Metrics.MonitorInfo[Index].DisplayRect;
		return Bounds.Right > Bounds.Left && Bounds.Bottom > Bounds.Top &&
			Bounds.Right > Rect.Left && Bounds.Left < Rect.Right && Bounds.Bottom > Rect.Top && Bounds.Top < Rect.Bottom
			? Index : INDEX_NONE;
	}
#endif
}

FString UEFMonitorLibrary::GetCurrentOutputId()
{
	const auto Window = EFMonitorModes::GameWindow();
	if (!Window.IsValid()) return {};
#if PLATFORM_WINDOWS
	MONITORINFOEXW Info{};
	if (!EFMonitorModes::WindowOutput(Window, Info, false)) return {};
	return FString(Info.szDevice);
#else
	FDisplayMetrics Metrics;
	const int32 Index = EFMonitorModes::WindowOutput(*Window, Metrics);
	return EFMonitorModes::PortableIdentity(Metrics, Index);
#endif
}

TArray<FIntPoint> UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions()
{
	if (!IsInGameThread() || IsRunningDedicatedServer() || IsRunningCommandlet()) return {};
	const auto Window = EFMonitorModes::GameWindow();
	TArray<FIntPoint> Modes;
#if PLATFORM_WINDOWS
	MONITORINFOEXW Info{};
	if (!EFMonitorModes::WindowOutput(Window, Info, true)) return {};
	const FIntPoint Limit = EFMonitorModes::WindowsLimit(Info);
	// Start at zero to refresh Win32's mode cache. Use the display-filtered list, never EDS_RAWMODE.
	for (uint32 Index = 0; ; ++Index)
	{
		DEVMODEW Mode{};
		Mode.dmSize = sizeof(Mode);
		if (!::EnumDisplaySettingsW(Info.szDevice, Index, &Mode)) break;
		EFMonitorModes::AddWindowsMode(Modes, Mode, Limit);
	}
	DEVMODEW Current{};
	Current.dmSize = sizeof(Current);
	if (::EnumDisplaySettingsW(Info.szDevice, ENUM_CURRENT_SETTINGS, &Current))
		EFMonitorModes::AddWindowsMode(Modes, Current, Limit);
	EFMonitorModes::Sort(Modes);
	return Modes;
#else
	if (!FSlateApplication::IsInitialized()) return {};
	FDisplayMetrics Metrics;
	int32 Index = INDEX_NONE;
	if (Window.IsValid()) Index = EFMonitorModes::WindowOutput(*Window, Metrics);
	else
	{
		FDisplayMetrics::RebuildDisplayMetrics(Metrics);
		if (Metrics.MonitorInfo.Num() == 1) Index = 0;
	}
	if (Index != INDEX_NONE && Metrics.MonitorInfo.Num() == 1 && GDynamicRHI && !GUsingNullRHI)
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(Modes);
	return EFMonitorModes::PortableModes(Metrics, Index, Modes);
#endif
}

#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

bool UEFMonitorLibrary::MoveGameWindowToMonitor(int32 MonitorIndex)
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
	if (!DisplayMetrics.MonitorInfo.IsValidIndex(MonitorIndex) || !FSlateApplication::IsInitialized() || !GEngine || !GEngine->GameViewport)
	{
		return false;
	}

	const TSharedPtr<SWindow> GameWindow = GEngine->GameViewport->GetWindow();
	if (!GameWindow.IsValid() || GameWindow->GetWindowMode() != EWindowMode::Windowed)
	{
		return false;
	}

	// A window that is larger than the work area starts at its corner, which keeps the title bar in reach.
	const auto& WorkArea = DisplayMetrics.MonitorInfo[MonitorIndex].WorkArea;
	const FSlateRect Bounds = GameWindow->GetRectInScreen();
	const float FreeWidth = FMath::Max(0.0f, (WorkArea.Right - WorkArea.Left) - (Bounds.Right - Bounds.Left));
	const float FreeHeight = FMath::Max(0.0f, (WorkArea.Bottom - WorkArea.Top) - (Bounds.Bottom - Bounds.Top));
	GameWindow->MoveWindowTo(FVector2D(WorkArea.Left + FreeWidth * 0.5f, WorkArea.Top + FreeHeight * 0.5f));
	return true;
}

bool UEFMonitorLibrary::IsGameOnPrimaryMonitor()
{
	int32 MonitorIndex = GetGameWindowMonitorIndex();

	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	if (MonitorIndex >= 0 && MonitorIndex < DisplayMetrics.MonitorInfo.Num())
	{
		return DisplayMetrics.MonitorInfo[MonitorIndex].bIsPrimary;
	}

	return true;
}


int32 UEFMonitorLibrary::GetMonitorRefreshRate(int32 Index)
{
	FDisplayMetrics DisplayMetrics;
	FDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);

	if (Index < 0 || Index >= DisplayMetrics.MonitorInfo.Num())
	{
		return 0;
	}

	// Get all supported resolutions and find the max refresh rate
	// that fits within this monitor's native resolution
	TArray<FScreenResolutionRHI> Resolutions;
	if (RHIGetAvailableResolutions(Resolutions, true))
	{
		const FMonitorInfo& Monitor = DisplayMetrics.MonitorInfo[Index];
		int32 MaxRefreshRate = 0;

		for (const FScreenResolutionRHI& Res : Resolutions)
		{
			if (static_cast<int32>(Res.Width) <= Monitor.NativeWidth &&
				static_cast<int32>(Res.Height) <= Monitor.NativeHeight)
			{
				MaxRefreshRate = FMath::Max(MaxRefreshRate, static_cast<int32>(Res.RefreshRate));
			}
		}
		return MaxRefreshRate;
	}

	return 0;
}
