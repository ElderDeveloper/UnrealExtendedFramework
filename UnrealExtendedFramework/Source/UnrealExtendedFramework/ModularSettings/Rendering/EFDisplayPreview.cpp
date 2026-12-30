// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Rendering/EFDisplayPreview.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "Libraries/Monitor/EFMonitorLibrary.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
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

	static UEFResolutionSetting* EligibleRow(UEFModularSettingsSubsystem& Owner, FIntPoint Size)
	{
		const auto Tag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Resolution"), false);
		auto* Row = Cast<UEFResolutionSetting>(Owner.GetLocalSettingByTag(Tag));
		if (!Row || Row->HasUnappliedChange()) return nullptr;

		// CanChangeTo refreshes the list and can restore a previously unavailable resolution.
		// Re-read both rows after the refresh in case a change listener staged another choice.
		const FString Value = Choice(Size);
		if (!Row->CanChangeTo(Value) || Row != Owner.GetLocalSettingByTag(Tag) || Row->HasUnappliedChange()) return nullptr;
		const auto* Display = Owner.GetLocalSettingByTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMode"), false));
		if (Display && Display->HasUnappliedChange()) return nullptr;

		const int32 Index = Row->Values.Find(Value);
		if (!Row->IsIndexOffered(Index) || Row->IsIndexLocked(Index)) return nullptr;
		return Row;
	}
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

	auto* Row = EFDisplayPreview::EligibleRow(Owner, RequestedSize);
	if (!Row || Client != EFDisplayPreview::GetViewport(Owner) || User != GEngine->GetGameUserSettings() ||
		CurrentMode != Client->GetWindow()->GetWindowMode() || CurrentMode != User->GetFullscreenMode()) return false;
	const auto CurrentSize = Client->Viewport->GetSizeXY();
	if (CurrentSize.X <= 0 || CurrentSize.Y <= 0) return false;
	if (CurrentSize == RequestedSize) return true;

	// The row can retain a saved mode from a different monitor. Exclusive output needs hardware support.
	if (CurrentMode == EWindowMode::Fullscreen &&
		!UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions().Contains(RequestedSize)) return false;

	Viewport = Client;
	Settings = User;
	Resolution = Row;
	OriginalChoice = Row->GetValueAsString();
	Mode = CurrentMode;
	Original = CurrentSize;
	Configured = User->GetScreenResolution();
	Target = RequestedSize;
	// Leave both the modular row and GameUserSettings.ini untouched until the user accepts.
	UGameUserSettings::RequestResolutionChange(Target.X, Target.Y, Mode, false);
	return true;
}

bool FEFDisplayPreview::CanConfirm(UEFModularSettingsSubsystem& Owner) const
{
	if (!IsActive()) return true;
	if (!IsInGameThread()) return false;
	auto* Row = EFDisplayPreview::EligibleRow(Owner, Target);
	if (!Row || Row != Resolution.Get() || Row->GetValueAsString() != OriginalChoice) return false;
	auto* Client = EFDisplayPreview::GetViewport(Owner);
	auto* User = Settings.Get();
	if (!Client || Client != Viewport.Get() || !User || User != GEngine->GetGameUserSettings() ||
		User->GetScreenResolution() != Configured || User->GetFullscreenMode() != Mode ||
		Client->GetWindow()->GetWindowMode() != Mode || Client->Viewport->GetSizeXY() != Target) return false;
	return true;
}

void FEFDisplayPreview::Confirm(UEFModularSettingsSubsystem& Owner)
{
	if (!IsActive() || !CanConfirm(Owner)) return;
	auto* Row = Resolution.Get();
	auto* User = Settings.Get();
	const FString Value = EFDisplayPreview::Choice(Target);
	Row->SetValueFromString(Value);
	if (Row->GetValueAsString() != Value) return;

	// The viewport is already at the requested size. Applying all settings here would also
	// reapply unrelated scalability and upscaler settings during the render transaction.
	Row->SaveCurrentValue();
	User->SetScreenResolution(Target);
	User->ConfirmVideoMode();
	*this = FEFDisplayPreview{};
	User->SaveSettings();
	Owner.OnSettingsChanged.Broadcast(Row);
}

void FEFDisplayPreview::Cancel()
{
	if (!IsActive() || !IsInGameThread()) return;
	auto* Client = Viewport.Get();
	auto* User = Settings.Get();
	if (GEngine && Client && Client == GEngine->GameViewport && User && User == GEngine->GetGameUserSettings() &&
		User->GetFullscreenMode() == Mode && User->GetScreenResolution() == Configured &&
		Client->GetWindow().IsValid() && Client->GetWindow()->GetWindowMode() == Mode)
	{
		// Reissue even before the first resize reaches Slate, superseding a queued request.
		UGameUserSettings::RequestResolutionChange(Original.X, Original.Y, Mode, false);
	}
	*this = FEFDisplayPreview{};
}
