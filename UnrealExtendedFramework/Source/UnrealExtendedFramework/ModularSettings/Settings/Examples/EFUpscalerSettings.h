// Copyright Moon Punch Games. All Rights Reserved.

// EFUpscalerSettings.h
// Modular Settings for image upscalers (DLSS, FSR, XeSS), frame generation, and resolution scale.
// Uses compile-time guards: WITH_DLSS, WITH_DLSSG, WITH_FSR, WITH_XESS (set by UnrealExtendedFramework.Build.cs).

#pragma once

#include "CoreMinimal.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"

// Compile-time upscaler guards — default to 0 if not defined by Build.cs
#ifndef WITH_DLSS
#define WITH_DLSS 0
#endif
#ifndef WITH_DLSSG
#define WITH_DLSSG 0
#endif
#ifndef WITH_FSR4
#define WITH_FSR4 0
#endif
#ifndef WITH_FSR3
#define WITH_FSR3 0
#endif
#ifndef WITH_FSR
#define WITH_FSR WITH_FSR3 || WITH_FSR4
#endif
#ifndef WITH_FSR_GENERIC
#define WITH_FSR_GENERIC 0
#endif
#ifndef WITH_XESS
#define WITH_XESS 0
#endif

// Vendor includes (compile-guarded)
#if WITH_DLSS
#include "DLSSLibrary.h"
#endif

#if WITH_DLSSG
#include "StreamlineLibraryDLSSG.h"
#endif

#if WITH_FSR
#include "FFXFSRSettings.h"
#endif
#if WITH_FSR4
#include "FFXFSR4Settings.h"
#elif WITH_FSR3
#include "FFXFSR3Settings.h"
#endif

#if WITH_XESS
#include "XeSSBlueprintLibrary.h"
#include "XeFGBlueprintLibrary.h"
#endif

#include "Internationalization/StringTableRegistry.h"
#include "EFUpscalerSettings.generated.h"


// ─────────────────────────────────────────────────────────────────────────────
//  Upscaler Selection (DLSS / FSR / XeSS)
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Upscaler Selection")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerSelectSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFUpscalerSelectSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.Upscaler");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = TEXT("");

		Values.Add(TEXT("None"));
		DisplayNames.Add(LOCTABLE("ExtendedFramework", "Common.None"));

#if WITH_DLSS
		Values.Add(TEXT("DLSS"));
		DisplayNames.Add(LOCTABLE("ExtendedFramework", "Settings.UpscalerDLSS"));
		if (DefaultValue.IsEmpty())
		{
			DefaultValue = TEXT("DLSS");
		}
#endif

#if WITH_FSR
		Values.Add(TEXT("FSR"));
		DisplayNames.Add(LOCTABLE("ExtendedFramework", "Settings.UpscalerFSR"));
		if (DefaultValue.IsEmpty())
		{
			DefaultValue = TEXT("FSR");
		}
#endif

#if WITH_XESS
		Values.Add(TEXT("XeSS"));
		DisplayNames.Add(LOCTABLE("ExtendedFramework", "Settings.UpscalerXeSS"));
		if (DefaultValue.IsEmpty())
		{
			DefaultValue = TEXT("XeSS");
		}
#endif

		if (DefaultValue.IsEmpty())
		{
			DefaultValue = TEXT("None");
		}

		const int32 DefaultIndex = Values.Find(DefaultValue);
		SelectedIndex = DefaultIndex != INDEX_NONE ? DefaultIndex : 0;
	}

	virtual void Apply_Implementation() override;
	virtual void SetValueFromString(const FString& Value) override;

	/** An upscaler this machine cannot run is not offered (DLSS on AMD, XeSS without support). */
	virtual bool IsOptionSupported(const FString& OptionValue) const override;

	/** The first upscaler, in option order, that this machine supports. */
	virtual FString ComputeDeviceDefault() const override;

	/** Returns the currently selected upscaler key (DLSS/FSR/XeSS). Returns "None" on invalid index. */
	UFUNCTION(BlueprintPure, Category = "Upscaler")
	FString GetActiveUpscaler() const
	{
		return Values.IsValidIndex(SelectedIndex) ? Values[SelectedIndex] : TEXT("None");
	}

	/** Check if a specific upscaler is available on this hardware at runtime. */
	UFUNCTION(BlueprintPure, Category = "Upscaler")
	static bool IsUpscalerAvailable(const FString& UpscalerName);

	/** Execute the resolved selection without changing the saved preference. */
	void ApplyEffectiveUpscaler(const FString& AppliedUpscaler);

private:
	/** Set while an Apply made before the vendor modules loaded is waiting for the PostEngineInit phase. */
	FDelegateHandle UpscalerModulesLoadedHandle;
};


// ─────────────────────────────────────────────────────────────────────────────
//  DLSS Quality Mode
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended DLSS Mode")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerDLSSModeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFUpscalerDLSSModeSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.DLSS.Mode"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.DLSSMode");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = TEXT("Auto");

		// Maps to UDLSSMode enum (1=Auto, 2=DLAA, 3=UltraQuality, 4=Quality, 5=Balanced, 6=Performance, 7=UltraPerformance)
		Values = {
			TEXT("Auto"),
			TEXT("DLAA"),
			TEXT("UltraQuality"),
			TEXT("Quality"),
			TEXT("Balanced"),
			TEXT("Performance"),
			TEXT("UltraPerformance")
		};

		DisplayNames = {
			LOCTABLE("ExtendedFramework", "Settings.DLSSAuto"),
			LOCTABLE("ExtendedFramework", "Settings.DLSSDLAA"),
			LOCTABLE("ExtendedFramework", "Common.UltraQuality"),
			LOCTABLE("ExtendedFramework", "Common.Quality"),
			LOCTABLE("ExtendedFramework", "Common.Balanced"),
			LOCTABLE("ExtendedFramework", "Common.Performance"),
			LOCTABLE("ExtendedFramework", "Common.UltraPerformance")
		};

		SelectedIndex = 0;
	}

	virtual void Apply_Implementation() override;

	/** Hidden on a machine without DLSS. */
	virtual bool IsSupportedOnThisMachine() const override;

	/** Convert our index (0-based) to the vendor enum value (1-based for UDLSSMode). */
	int32 GetDLSSModeValue() const { return SelectedIndex + 1; }
};


// ─────────────────────────────────────────────────────────────────────────────
//  DLSS Ray Reconstruction
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended DLSS Ray Reconstruction")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerDLSSRRSetting : public UEFModularSettingsBool
{
	GENERATED_BODY()

public:
	UEFUpscalerDLSSRRSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.DLSS.RayReconstruction"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.DLSSRR");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = false;
		Value = false;
	}

	virtual void Apply_Implementation() override;

	/** Hidden on a machine without it: no RTX graphics card, or a project without hardware ray tracing. */
	virtual bool IsSupportedOnThisMachine() const override;

	UFUNCTION(BlueprintPure, Category = "DLSS")
	static bool IsDLSSRayReconstructionAvailable();
};


// ─────────────────────────────────────────────────────────────────────────────
//  FSR Quality Mode
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended FSR Mode")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerFSRModeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFUpscalerFSRModeSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.FSR.Mode"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.FSRMode");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = TEXT("Quality");

		// Maps to r.FidelityFX.FSR4.QualityMode (0=NativeAA, 1=Quality, 2=Balanced, 3=Performance, 4=UltraPerformance)
		Values = {
			TEXT("NativeAA"),
			TEXT("Quality"),
			TEXT("Balanced"),
			TEXT("Performance"),
			TEXT("UltraPerformance")
		};

		DisplayNames = {
			LOCTABLE("ExtendedFramework", "Settings.FSRNativeAA"),
			LOCTABLE("ExtendedFramework", "Common.Quality"),
			LOCTABLE("ExtendedFramework", "Common.Balanced"),
			LOCTABLE("ExtendedFramework", "Common.Performance"),
			LOCTABLE("ExtendedFramework", "Common.UltraPerformance")
		};

		int32 DefaultIndex = Values.Find(DefaultValue);
		SelectedIndex = DefaultIndex != INDEX_NONE ? DefaultIndex : 1;
	}

	virtual void Apply_Implementation() override;

	/** Hidden when the build has no FSR. */
	virtual bool IsSupportedOnThisMachine() const override;
};


// ─────────────────────────────────────────────────────────────────────────────
//  FSR Sharpness
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended FSR Sharpness")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerFSRSharpnessSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()

public:
	UEFUpscalerFSRSharpnessSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.FSR.Sharpness"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.FSRSharpness");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = 0.0f;
		Value = 0.0f;
		Min = 0.0f;
		Max = 1.0f;
	}

	virtual void Apply_Implementation() override;

	/** Hidden when the build has no FSR. */
	virtual bool IsSupportedOnThisMachine() const override;
};


// ─────────────────────────────────────────────────────────────────────────────
//  XeSS Quality Mode
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended XeSS Quality Mode")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerXeSSQualityModeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFUpscalerXeSSQualityModeSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.XeSS.QualityMode"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.XeSSQualityMode");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = TEXT("Quality");

		// Maps to EXeSSQualityMode (1=UltraPerformance, 2=Performance, 3=Balanced, 4=Quality, 5=UltraQuality, 6=UltraQualityPlus, 7=AntiAliasing)
		Values = {
			TEXT("UltraPerformance"),
			TEXT("Performance"),
			TEXT("Balanced"),
			TEXT("Quality"),
			TEXT("UltraQuality"),
			TEXT("UltraQualityPlus"),
			TEXT("AntiAliasing")
		};

		DisplayNames = {
			LOCTABLE("ExtendedFramework", "Common.UltraPerformance"),
			LOCTABLE("ExtendedFramework", "Common.Performance"),
			LOCTABLE("ExtendedFramework", "Common.Balanced"),
			LOCTABLE("ExtendedFramework", "Common.Quality"),
			LOCTABLE("ExtendedFramework", "Common.UltraQuality"),
			LOCTABLE("ExtendedFramework", "Settings.XeSSUltraQualityPlus"),
			LOCTABLE("ExtendedFramework", "Settings.XeSSAntiAliasing")
		};

		int32 DefaultIndex = Values.Find(DefaultValue);
		SelectedIndex = DefaultIndex != INDEX_NONE ? DefaultIndex : 3;
	}

	virtual void Apply_Implementation() override;

	/** Hidden on a machine without XeSS. */
	virtual bool IsSupportedOnThisMachine() const override;

	/** Convert our 0-based index to vendor enum value (1-based for EXeSSQualityMode). */
	int32 GetXeSSQualityModeValue() const { return SelectedIndex + 1; }
};


// ─────────────────────────────────────────────────────────────────────────────
//  Frame Generation (NVIDIA DLSS-FG / FSR FFI / XeSS XeFG)
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Frame Generation")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerFrameGenSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFUpscalerFrameGenSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.FrameGeneration"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.FrameGeneration");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = TEXT("Off");

		// On is the upscaler's own frame generation (FSR frame interpolation, XeSS XeFG), used while that upscaler is
		// selected. The rest are NVIDIA DLSS frame generation (the StreamlineDLSSG plugin), which runs beside any upscaler
		// or none: Auto turns it off where it would cost frame rate, Dynamic picks the multiplier every frame to meet the
		// display's refresh rate, and 2X to 6X present that many frames for each one rendered. Which of them a machine
		// offers is IsOptionSupported's answer: 2X and Auto on RTX 40, Dynamic and up to 6X on RTX 50.
		Values = {
			TEXT("Off"),
			TEXT("On"),
			TEXT("Auto"),
			TEXT("Dynamic"),
			TEXT("2X"),
			TEXT("3X"),
			TEXT("4X"),
			TEXT("5X"),
			TEXT("6X")
		};

		DisplayNames = {
			LOCTABLE("ExtendedFramework", "Common.Off"),
			LOCTABLE("ExtendedFramework", "Common.On"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGenerationAuto"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGenerationDynamic"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGeneration2X"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGeneration3X"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGeneration4X"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGeneration5X"),
			LOCTABLE("ExtendedFramework", "Settings.FrameGeneration6X")
		};

		SelectedIndex = 0;
	}

	virtual void Apply_Implementation() override;

	/** Hidden when this machine offers no option but Off. */
	virtual bool IsSupportedOnThisMachine() const override;

	/**
	 * Whether this machine runs an option. A machine with DLSS frame generation is offered only its modes; any other
	 * is offered On when its upscaler can generate frames. Every option is offered until the vendor modules load.
	 */
	virtual bool IsOptionSupported(const FString& OptionValue) const override;

	/** A saved choice this GPU cannot run becomes its nearest one: Auto and Dynamic stand for each other, and a
	 *  multiplier past the GPU's limit becomes the highest it reaches. */
	virtual FString AdjustValueToDevice(const FString& InValue) const override;

	/** Whether the selected option generates frames on this machine with the current upscaler. */
	UFUNCTION(BlueprintPure, Category = "FrameGen")
	bool IsFrameGenAvailable() const;

	/** Whether an option is one of NVIDIA DLSS frame generation's modes (not Off, not On). */
	static bool IsDLSSFrameGenerationOption(const FString& OptionValue);

	/**
	 * Whether V-Sync may be on beside this option. DLSS frame generation takes the game's V-Sync only on a driver that
	 * supports it (NVIDIA's DLSS-G guide, VSync with Frame Generation); elsewhere the menu must turn V-Sync off and lock it.
	 */
	UFUNCTION(BlueprintPure, Category = "FrameGen")
	bool IsVSyncAllowedWith(const FString& OptionValue) const;

	/**
	 * Holds frame generation off while any holder holds it: a loading screen, a full-screen menu, a pause. NVIDIA asks
	 * for it there, because nothing moves and the generated frames only cost. The player's choice is kept and comes back
	 * when the last holder lets go, and DLSS frame generation keeps its resources meanwhile, so it resumes without a
	 * rebuild. A holder that is destroyed stops holding; let go explicitly all the same, since that is when it resumes.
	 */
	UFUNCTION(BlueprintCallable, Category = "FrameGen", meta = (DefaultToSelf = "Holder"))
	static void SetFrameGenerationHeld(const UObject* Holder, bool bHeld);

	UFUNCTION(BlueprintPure, Category = "FrameGen")
	static bool IsFrameGenerationHeld();

private:
	/** Set while an Apply made before the vendor modules loaded is waiting for the PostEngineInit phase. */
	FDelegateHandle UpscalerModulesLoadedHandle;
};


// ─────────────────────────────────────────────────────────────────────────────
//  Resolution Scale (r.ScreenPercentage — active only when no valid upscaler is selected)
// ─────────────────────────────────────────────────────────────────────────────
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Resolution Scale")
class UNREALEXTENDEDFRAMEWORK_API UEFUpscalerResolutionScaleSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()

public:
	UEFUpscalerResolutionScaleSetting()
	{
		SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.ResolutionScale"));
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.ResolutionScale");
		ConfigCategory = TEXT("Graphics");
		DefaultValue = 100.0f;
		Value = 100.0f;
		Min = DisplayMin = 25.0f;
		Max = DisplayMax = 200.0f;
	}

	virtual void Apply_Implementation() override;
};
