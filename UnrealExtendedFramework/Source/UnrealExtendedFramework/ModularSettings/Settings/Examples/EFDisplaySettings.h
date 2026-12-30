// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Misc/Optional.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/Libraries/Monitor/EFMonitorLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/GameUserSettings.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"
#include "Internationalization/StringTableRegistry.h"
#include "ModularSettings/Rendering/EFRenderSettings.h"
#include "EFDisplaySettings.generated.h"

// Display Mode Setting (formerly Fullscreen)
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Display Mode")
class UNREALEXTENDEDFRAMEWORK_API UEFDisplayModeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFDisplayModeSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMode"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.DisplayMode");
		ConfigCategory = TEXT("Display");
		// Borderless, as UGameUserSettings::GetDefaultWindowMode: a first launch and a reset fill the desktop.
		DefaultValue = TEXT("Borderless");

		Values = {
			TEXT("Windowed"),
			TEXT("Borderless"),
			TEXT("Fullscreen")
		};

		DisplayNames = {
			LOCTABLE("ExtendedFramework", "Settings.Windowed"),
			LOCTABLE("ExtendedFramework", "Settings.Borderless"),
			LOCTABLE("ExtendedFramework", "Settings.Fullscreen")
		};

		int32 DefaultIndex = Values.Find(DefaultValue);
		SelectedIndex = DefaultIndex != INDEX_NONE ? DefaultIndex : 0;
	}

	virtual void Apply_Implementation() override
	{
		if (!Values.IsValidIndex(SelectedIndex))
		{
			return;
		}

		UWorld* World = GetWorld();
		if (!World || IsRunningDedicatedServer())
		{
			return;
		}

#if WITH_EDITOR
		if (GIsEditor && World->WorldType == EWorldType::PIE)
		{
			return;
		}
#endif

		const FString Mode = Values[SelectedIndex];
		EWindowMode::Type WindowMode = EWindowMode::Windowed;

		if (Mode == TEXT("Windowed"))
		{
			WindowMode = EWindowMode::Windowed;
		}
		else if (Mode == TEXT("Borderless"))
		{
			WindowMode = EWindowMode::WindowedFullscreen;
		}
		else if (Mode == TEXT("Fullscreen"))
		{
			WindowMode = EWindowMode::Fullscreen;
		}

		if (GEngine)
		{
			// Prefer GameUserSettings: persists across runs and applies using UE's platform pipeline.
			if (UGameUserSettings* UserSettings = GEngine->GetGameUserSettings())
			{
				UserSettings->SetFullscreenMode(WindowMode);

				// false = don't check "command line overrides" as authoritative
				UserSettings->ApplySettings(false);
				SyncResolutionSetting(*this, WindowMode);

				// Writes to GameUserSettings.ini
				UserSettings->SaveSettings();

				UE_LOG(LogTemp, Log, TEXT("Applied & saved Display Mode via GameUserSettings: %s"), *Mode);
				return;
			}

			// Fallback (non-persistent): only if GameUserSettings isn't available for some reason.
			if (GEngine->GameViewport && GEngine->GameViewport->GetWindow().IsValid())
			{
				GEngine->GameViewport->GetWindow()->SetWindowMode(WindowMode);
				UE_LOG(LogTemp, Warning, TEXT("Applied Display Mode via Slate window (non-persistent): %s"), *Mode);
			}
		}
	}

	UFUNCTION(BlueprintCallable, Category = "Display Settings")
	FString GetCurrentWindowMode() const
	{
		if (GEngine)
		{
			if (UGameUserSettings* UserSettings = GEngine->GetGameUserSettings())
			{
				switch (UserSettings->GetFullscreenMode())
				{
					case EWindowMode::Windowed: return TEXT("Windowed");
					case EWindowMode::WindowedFullscreen: return TEXT("Borderless");
					case EWindowMode::Fullscreen: return TEXT("Fullscreen");
					default: return TEXT("Windowed");
				}
			}

			if (GetWorld() && GEngine->GameViewport && GEngine->GameViewport->GetWindow().IsValid())
			{
				switch (GEngine->GameViewport->GetWindow()->GetWindowMode())
				{
					case EWindowMode::Windowed: return TEXT("Windowed");
					case EWindowMode::WindowedFullscreen: return TEXT("Borderless");
					case EWindowMode::Fullscreen: return TEXT("Fullscreen");
					default: return TEXT("Windowed");
				}
			}
		}

		return TEXT("Windowed");
	}

	/**
	 * Gives the Resolution setting beside Setting the size the game window has now, and the resolutions of the screen it is
	 * on. For a setting that changes the window some other way.
	 */
	static void SyncResolutionSetting(const UEFModularSettingsBase& Setting, EWindowMode::Type WindowMode);
};

/**
 * Display Monitor Setting (formerly Display Mode): the screen the game window is on.
 *
 * The options are "Primary" and every other screen attached when the setting is refreshed. While a chosen screen is
 * unplugged the window is on the primary one, and the save keeps the choice.
 *
 * The engine opens the window on the primary screen, or where the command line says (-WinX, -WinY). "Primary" leaves it
 * there until this setting has moved it. The editor's windows are never moved.
 */
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Display Monitor")
class UNREALEXTENDEDFRAMEWORK_API UEFDisplayMonitorSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()
	
public:
	UEFDisplayMonitorSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMonitor"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.DisplayMonitor");
		ConfigCategory = TEXT("Display");
		DefaultValue = TEXT("Primary");
		bRefreshBeforeApply = true;
		
		Values = { DefaultValue };
		DisplayNames = { LOCTABLE("ExtendedFramework", "Settings.DisplayPrimary") };
		SelectedIndex = 0;
	}

	virtual void OnRegistered() override { ListMonitors(); }
	virtual void RefreshValues_Implementation() override;
	virtual void SetSelectedIndex_Implementation(int32 Index) override;
	virtual FString GetValueToSave() const override;

	/** "Secondary", which older versions saved, is the first screen that is not the primary one. */
	virtual FString AdjustValueToDevice(const FString& InValue) const override;

	/** Hidden where the player cannot have a second screen (consoles, phones). */
	virtual bool IsSupportedOnThisMachine() const override { return PLATFORM_DESKTOP != 0; }

	/** Moves the window within the next few frames, or once the game has one. */
	virtual void Apply_Implementation() override;

private:
	void ListMonitors();

	/** The chosen screen as an index into FDisplayMetrics::MonitorInfo; INDEX_NONE while it is not attached. */
	int32 FindSelectedMonitor() const;

	/** One step per frame, so the window has followed one change before the next. False once done. */
	bool TickMove();

	enum class EMoveStep : uint8 { LeaveFullscreen, Move, RestoreMode };
	EMoveStep MoveStep = EMoveStep::LeaveFullscreen;
	FTSTicker::FDelegateHandle MoveHandle;

	/** The mode to go back to after a window that fills its screen was moved. */
	TOptional<EWindowMode::Type> ModeToRestore;

	/** Whether the window may be on another screen than the one the engine opened it on. */
	bool bHasMovedWindow = false;

	/** The screen the player chose, while it is unplugged. */
	FString MissingMonitor;
};

/**
 * Brightness Setting: lifts (above 1) or deepens (below 1) the scene's midtones and shadows. 1 is the game's own look.
 *
 * Like contrast and saturation it is multiplied into the final colour grading of this game's views, so it works on top of
 * the post-process volumes and leaves the UI alone (see FEFSettingsViewExtension).
 */
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Brightness")
class UNREALEXTENDEDFRAMEWORK_API UEFBrightnessSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
	
public:
	UEFBrightnessSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.Brightness"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.Brightness");
		ConfigCategory = TEXT("Display");
		DefaultValue = 1.0f;
		
		Value = 1.0f;
		Min = 0.5f;
		Max = 2.0f;
	}
	
	virtual void Apply_Implementation() override
	{
		AdjustViews([this](FEFViewAdjustments& Views) { Views.Brightness = Value; });
	}
};

/** Contrast Setting: 1 is the game's own look. */
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Contrast")
class UNREALEXTENDEDFRAMEWORK_API UEFContrastSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
	
public:
	UEFContrastSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.Contrast"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.Contrast");
		ConfigCategory = TEXT("Display");
		DefaultValue = 1.0f;
		
		Value = 1.0f;
		Min = 0.5f;
		Max = 2.0f;
	}
	
	virtual void Apply_Implementation() override
	{
		AdjustViews([this](FEFViewAdjustments& Views) { Views.Contrast = Value; });
	}
};

/** Saturation Setting: 1 is the game's own look, 0 is black and white. */
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Saturation")
class UNREALEXTENDEDFRAMEWORK_API UEFSaturationSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
	
public:
	UEFSaturationSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.Saturation"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.Saturation");
		ConfigCategory = TEXT("Display");
		DefaultValue = 1.0f;
		
		Value = 1.0f;
		Min = 0.0f;
		Max = 2.0f;
	}
	
	virtual void Apply_Implementation() override
	{
		AdjustViews([this](FEFViewAdjustments& Views) { Views.Saturation = Value; });
	}
};

// Frame Rate Limit Setting
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Frame Rate Limit")
class UNREALEXTENDEDFRAMEWORK_API UEFFrameRateLimitSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()
	
public:
	UEFFrameRateLimitSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.FrameRateLimit"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.FrameRateLimit");
		ConfigCategory = TEXT("Display");
		DefaultValue = TEXT("Unlimited");
		
		// 40 and 45 are handheld caps (a 40 Hz or 90 Hz screen); device rules decide where they are offered.
		for (const int32 Cap : GetStandardCaps())
		{
			Values.Add(FString::FromInt(Cap));
			DisplayNames.Add(GetCapDisplayName(Cap));
		}
		Values.Add(TEXT("Unlimited"));
		DisplayNames.Add(LOCTABLE("ExtendedFramework", "Settings.FPSUnlimited"));
		
		int32 DefaultIndex = Values.Find(DefaultValue);
		SelectedIndex = DefaultIndex != INDEX_NONE ? DefaultIndex : 0;
	}

	/**
	 * A container asset saves its own copy of the option list, so caps added to the class later would
	 * never reach it. Missing standard caps are merged in, in ascending order, before "Unlimited".
	 */
	virtual void OnRegistered() override
	{
		Super::OnRegistered();

		const FString Selected = GetValueAsString();
		bool bChanged = false;
		for (const int32 Cap : GetStandardCaps())
		{
			const FString CapValue = FString::FromInt(Cap);
			if (Values.Contains(CapValue))
			{
				continue;
			}

			// Before the first numeric option that is larger, else before the first non-numeric one.
			int32 InsertAt = Values.Num();
			for (int32 Index = 0; Index < Values.Num(); ++Index)
			{
				if (!Values[Index].IsNumeric() || FCString::Atoi(*Values[Index]) > Cap)
				{
					InsertAt = Index;
					break;
				}
			}

			Values.Insert(CapValue, InsertAt);
			if (DisplayNames.Num() >= InsertAt)
			{
				DisplayNames.Insert(GetCapDisplayName(Cap), InsertAt);
			}
			bChanged = true;
		}

		if (bChanged)
		{
			const int32 SelectedAgain = Values.Find(Selected);
			SelectedIndex = SelectedAgain != INDEX_NONE ? SelectedAgain : FMath::Max(0, Values.Find(DefaultValue));
		}
	}

	static const TArray<int32>& GetStandardCaps()
	{
		static const TArray<int32> Caps = { 30, 40, 45, 60, 90, 120, 144 };
		return Caps;
	}

	static FText GetCapDisplayName(int32 Cap)
	{
		switch (Cap)
		{
		case 30: return LOCTABLE("ExtendedFramework", "Settings.FPS30");
		case 40: return LOCTABLE("ExtendedFramework", "Settings.FPS40");
		case 45: return LOCTABLE("ExtendedFramework", "Settings.FPS45");
		case 60: return LOCTABLE("ExtendedFramework", "Settings.FPS60");
		case 90: return LOCTABLE("ExtendedFramework", "Settings.FPS90");
		case 120: return LOCTABLE("ExtendedFramework", "Settings.FPS120");
		case 144: return LOCTABLE("ExtendedFramework", "Settings.FPS144");
		default: return FText::AsNumber(Cap);
		}
	}
	
	virtual void Apply_Implementation() override
	{
		if (Values.IsValidIndex(SelectedIndex))
		{
			FString FPSValue = Values[SelectedIndex];
			float MaxFPS = 0.0f; // 0 = unlimited in UE
			
			if (FPSValue != TEXT("Unlimited"))
			{
				MaxFPS = FCString::Atof(*FPSValue);
			}
			
			if (UGameUserSettings* UserSettings = GEngine->GetGameUserSettings())
			{
				UserSettings->SetFrameRateLimit(MaxFPS);
				UserSettings->ApplySettings(false);
				UserSettings->SaveSettings();

				UE_LOG(LogTemp, Log, TEXT("Applied & saved Frame Rate Limit via GameUserSettings: %s"), *FPSValue);
			}
		}
	}
};

// Anti-Aliasing Type Setting
UCLASS(Blueprintable,EditInlineNew,  DisplayName = "Extended Anti-Aliasing Type")
class UNREALEXTENDEDFRAMEWORK_API UEFAntiAliasingTypeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()
	
public:
	UEFAntiAliasingTypeSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.AntiAliasingType"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.AntiAliasingType");
		ConfigCategory = TEXT("Display");
		DefaultValue = TEXT("TSR");
		
		// 0: None, 1: FXAA, 2: TAA, 3: MSAA, 4: TSR, 5: SMAA
		Values = { 
			TEXT("None"), 
			TEXT("FXAA"), 
			TEXT("TAA"),
			TEXT("MSAA"),
			TEXT("TSR"),
			TEXT("SMAA")
		};
		
		DisplayNames = {
			LOCTABLE("ExtendedFramework", "Common.None"),
			LOCTABLE("ExtendedFramework", "Settings.AAFXAA"),
			LOCTABLE("ExtendedFramework", "Settings.AATAA"),
			LOCTABLE("ExtendedFramework", "Settings.AAMSAA"),
			LOCTABLE("ExtendedFramework", "Settings.AATSR"),
			LOCTABLE("ExtendedFramework", "Settings.AASMAA")
		};
		
		int32 DefaultIndex = Values.Find(DefaultValue);
		SelectedIndex = DefaultIndex != INDEX_NONE ? DefaultIndex : 0;
	}
	
	virtual bool IsOptionSupported(const FString& OptionValue) const override
	{
		return OptionValue != TEXT("TSR") || !UEFRenderSettingsLibrary::IsManaged(ModularSettingsSubsystem.Get())
			|| UEFRenderSettingsLibrary::SupportsTSR();
	}

	virtual void Apply_Implementation() override
	{
		if (UEFRenderSettingsLibrary::QueueApply(this)) return;
		if (Values.IsValidIndex(SelectedIndex))
		{
			FString AAType = Values[SelectedIndex];
			int32 AAValue = 0;
			
			if (AAType == TEXT("None")) AAValue = 0;
			else if (AAType == TEXT("FXAA")) AAValue = 1;
			else if (AAType == TEXT("TAA")) AAValue = 2;
			else if (AAType == TEXT("MSAA")) AAValue = 3;
			else if (AAType == TEXT("TSR")) AAValue = 4;
			else if (AAType == TEXT("SMAA")) AAValue = 5;
			
			if (GetWorld())
			{
				FString Command = FString::Printf(TEXT("r.AntiAliasingMethod %d"), AAValue);
				GEngine->Exec(GetWorld(), *Command);
				UE_LOG(LogTemp, Log, TEXT("Applied Anti-Aliasing Type: %s"), *AAType);
			}
		}
	}
};
