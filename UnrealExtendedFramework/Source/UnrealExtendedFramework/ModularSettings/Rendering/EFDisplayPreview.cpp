// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Rendering/EFDisplayPreview.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "Libraries/Monitor/EFMonitorLibrary.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFDisplaySettings.h"
#include "ModularSettings/Settings/Examples/EFGraphicsSettings.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"

namespace EFDisplayPreview
{
	static FString Choice(FIntPoint Size)
	{
		return FString::Printf(TEXT("%dx%d"), Size.X, Size.Y);
	}

	static UGameViewportClient* GetViewport(UEFModularSettingsSubsystem& Owner)
	{
#if PLATFORM_DESKTOP
		if (!GEngine || IsRunningDedicatedServer() || IsRunningCommandlet()) return nullptr;
		UGameInstance* Game = Owner.GetGameInstance();
		UWorld* World = Game ? Game->GetWorld() : nullptr;
		if (!World || World->WorldType != EWorldType::Game || World->GetNetMode() == NM_DedicatedServer) return nullptr;
		UGameViewportClient* Client = Game->GetGameViewportClient();
		// RequestResolutionChange is process-wide. Never target another instance or an editor viewport.
		if (Client && Client == GEngine->GameViewport && Client->Viewport && Client->GetWindow().IsValid()) return Client;
#endif
		return nullptr;
	}

	static UEFModularSettingsBase* GetMonitor(UEFModularSettingsSubsystem& Owner)
	{
		return Owner.GetLocalSettingByTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMonitor"), false));
	}

	static bool HasDisplayDraft(UEFModularSettingsSubsystem& Owner)
	{
		const auto* Display = Owner.GetLocalSettingByTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMode"), false));
		const auto* Monitor = GetMonitor(Owner);
		return (Display && Display->HasUnappliedChange()) || (Monitor && Monitor->HasUnappliedChange());
	}

	static UEFResolutionSetting* GetResolution(UEFModularSettingsSubsystem& Owner)
	{
		const auto Tag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Resolution"), false);
		return Cast<UEFResolutionSetting>(Owner.GetLocalSettingByTag(Tag));
	}

	static bool EligibleRow(UEFModularSettingsSubsystem& Owner, UEFResolutionSetting* Row, FIntPoint Size)
	{
		if (!Row || Row != GetResolution(Owner) || !Row->IsEditableOnThisDevice() ||
			Row->HasUnappliedChange() || HasDisplayDraft(Owner)) return false;

		// Rebuild even within the same frame. EnsureFresh/CanChangeTo would also retry and
		// apply a held resolution, which must never happen while probing a preview.
		Row->RefreshValues();
		const FString Value = Choice(Size);
		if (Row != GetResolution(Owner) || !Row->Validate(Value) || Row != GetResolution(Owner) ||
			!Row->IsEditableOnThisDevice() || Row->HasUnappliedChange() || HasDisplayDraft(Owner)) return false;

		const int32 Index = Row->Values.Find(Value);
		return Row->IsIndexOffered(Index) && !Row->IsIndexLocked(Index);
	}
}

bool FEFDisplayPreview::IsOutputCurrent() const
{
	if (!IsActive()) return true;
	if (!IsInGameThread()) return false;
	auto* Owner = PreviewOwner.Get();
	auto* Client = Viewport.Get();
	auto* User = Settings.Get();
	if (!Owner || !Client || !User || Client != EFDisplayPreview::GetViewport(*Owner) ||
		User != GEngine->GetGameUserSettings() || User->GetScreenResolution() != Configured ||
		User->GetFullscreenMode() != Mode || Client->GetWindow()->GetWindowMode() != Mode) return false;

	const auto* Monitor = Cast<UEFDisplayMonitorSetting>(EFDisplayPreview::GetMonitor(*Owner));
	return (!Monitor || !Monitor->IsMovingWindow()) && UEFMonitorLibrary::GetCurrentOutputId() == OutputId;
}

bool FEFDisplayPreview::IsTargetSupported() const
{
	// Recheck the device independently of the row. A replaced monitor can reuse the same
	// output ID, and exclusive fullscreen also needs a valid rollback mode.
	const auto Modes = UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions();
	return Modes.Contains(Target) && (Mode == EWindowMode::Windowed || Modes.Contains(Original));
}

bool FEFDisplayPreview::Begin(UEFModularSettingsSubsystem& Owner, FIntPoint RequestedSize)
{
	if (!IsInGameThread() || IsActive() || RequestedSize.X <= 0 || RequestedSize.Y <= 0) return false;
	auto* Client = EFDisplayPreview::GetViewport(Owner);
	if (!Client) return false;
	auto* User = GEngine->GetGameUserSettings();
	const auto CurrentMode = Client->GetWindow()->GetWindowMode();
	if (!User || User->GetFullscreenMode() != CurrentMode ||
		(CurrentMode != EWindowMode::Windowed && CurrentMode != EWindowMode::Fullscreen)) return false;

	FEFDisplayPreview Next;
	Next.PreviewOwner = &Owner;
	Next.Viewport = Client;
	Next.Settings = User;
	Next.Mode = CurrentMode;
	Next.Original = Client->Viewport->GetSizeXY();
	Next.Configured = User->GetScreenResolution();
	Next.Target = RequestedSize;
	Next.OutputId = UEFMonitorLibrary::GetCurrentOutputId();
	if (Next.Original.X <= 0 || Next.Original.Y <= 0 || Next.OutputId.Len() == 0 || !Next.IsOutputCurrent()) return false;

	auto* Row = EFDisplayPreview::GetResolution(Owner);
	if (!EFDisplayPreview::EligibleRow(Owner, Row, RequestedSize) || !Next.IsOutputCurrent() ||
		Client->Viewport->GetSizeXY() != Next.Original || !Next.IsTargetSupported()) return false;
	Next.Resolution = Row;
	Next.OriginalChoice = Row->GetValueAsString();
	Next.SavedChoice = Row->GetSavedValueAsString();
	*this = Next;
	// An already matching viewport may still need to be persisted on confirmation.
	if (Original != Target) UGameUserSettings::RequestResolutionChange(Target.X, Target.Y, Mode, false);
	return true;
}

bool FEFDisplayPreview::CanConfirm(UEFModularSettingsSubsystem& Owner) const
{
	if (!IsActive()) return true;
	if (!IsOutputCurrent() || PreviewOwner.Get() != &Owner || Viewport.Get()->Viewport->GetSizeXY() != Target) return false;
	auto* Row = Resolution.Get();
	return EFDisplayPreview::EligibleRow(Owner, Row, Target) && Row->GetValueAsString() == OriginalChoice &&
		Row->GetSavedValueAsString() == SavedChoice && IsOutputCurrent() &&
		Viewport.Get()->Viewport->GetSizeXY() == Target && IsTargetSupported();
}

UEFResolutionSetting* FEFDisplayPreview::Confirm(UEFModularSettingsSubsystem& Owner)
{
	if (!IsActive() || !CanConfirm(Owner)) return nullptr;
	auto* Row = Resolution.Get();
	auto* User = Settings.Get();
	const FString Value = EFDisplayPreview::Choice(Target);
	if (Original == Target && Configured == Target && OriginalChoice == Value && SavedChoice == Value)
	{
		*this = FEFDisplayPreview{};
		return nullptr;
	}
	if (OriginalChoice != Value) Row->SetValueFromString(Value);
	if (Row->GetValueAsString() != Value) return nullptr;

	// The viewport is already at the requested size. Applying all settings here would also
	// reapply unrelated scalability and upscaler settings during the render transaction.
	Row->SaveCurrentValue();
	User->SetScreenResolution(Target);
	User->ConfirmVideoMode();
	*this = FEFDisplayPreview{};
	User->SaveSettings();
	return Row;
}

void FEFDisplayPreview::Cancel()
{
	if (!IsActive() || !IsInGameThread()) return;
	// A user-resized window may have arbitrary dimensions. Never carry an exclusive
	// mode onto a different screen or restore one the current screen no longer offers.
	if (Original != Target && IsOutputCurrent() &&
		(Mode == EWindowMode::Windowed || UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions().Contains(Original)))
	{
		// Reissue even before the first resize reaches Slate, superseding a queued request.
		UGameUserSettings::RequestResolutionChange(Original.X, Original.Y, Mode, false);
	}
	*this = FEFDisplayPreview{};
}
