// Copyright Moon Punch Games. All Rights Reserved.

// EFUpscalerSettings.cpp
// Apply logic for upscaler settings (DLSS, FSR, XeSS, Frame Generation, Resolution Scale).
// Frame generation also covers NVIDIA DLSS-FG (WITH_DLSSG), which runs beside any upscaler.
// All vendor API calls are behind compile-time guards defined in UnrealExtendedFramework.Build.cs.

#include "EFUpscalerSettings.h"
#include "ModularSettings/Rendering/EFRenderSettings.h"

#include "DynamicRHI.h"
#include "Interfaces/IPluginManager.h"
#include "UnrealEngine.h"


// ─────────────────────────────────────────────────────────────────────────────
//  Helper: Get or set r.ScreenPercentage CVar
// ─────────────────────────────────────────────────────────────────────────────
namespace EFUpscalerInternal
{
	/**
	 * Vendor upscaler modules (DLSS, NGX, FSR, XeSS) load in the PostEngineInit phase. A game process
	 * creates its GameInstance, and applies the saved settings, before that phase, so a vendor query
	 * made then answers "not supported" when the truth is "not loaded yet" (DLSS also logs an error).
	 * FCoreDelegates::OnPostEngineInit is no help here: it is broadcast before those modules load.
	 * ELoadingPhase::None is the starting value and sorts after PostEngineInit, so it is excluded.
	 */
	static bool AreUpscalerModulesLoaded()
	{
		const ELoadingPhase::Type Phase = IPluginManager::Get().GetLastCompletedLoadingPhase();
		return Phase != ELoadingPhase::None && Phase >= ELoadingPhase::PostEngineInit;
	}

	/**
	 * Applies Setting once the PostEngineInit phase completes, for an Apply made before the vendor modules loaded
	 * (see AreUpscalerModulesLoaded): applying then would decide support on an answer that is not final. Handle is the
	 * setting's own slot for the wait, so several early Applies wait once. PostEngineInit completes before the first
	 * frame is drawn, so nothing renders in between.
	 */
	static void ApplyOnceUpscalerModulesLoad(UEFModularSettingsBase* Setting, FDelegateHandle& Handle)
	{
		if (!Setting || Handle.IsValid())
		{
			return;
		}

		FDelegateHandle* Slot = &Handle;
		Handle = IPluginManager::Get().OnLoadingPhaseComplete().AddWeakLambda(Setting,
			[Setting, Slot](ELoadingPhase::Type Phase, bool /*bSuccess*/)
			{
				if (Phase != ELoadingPhase::PostEngineInit)
				{
					return;
				}

				// Removing a delegate while its own broadcast runs destroys it in place (TMulticastDelegateBase::
				// RemoveDelegateInstance unbinds it), its captures included. Copy what is needed first and touch
				// nothing captured after the Remove, or the packaged game reads freed memory at startup.
				UEFModularSettingsBase* Self = Setting;
				FDelegateHandle* SelfSlot = Slot;
				const FDelegateHandle Bound = *SelfSlot;
				SelfSlot->Reset();
				IPluginManager::Get().OnLoadingPhaseComplete().Remove(Bound);
				Self->RefreshAndApply();
			});
	}

	static void SetScreenPercentage(float NewValue)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			CVar->Set(NewValue);
		}
	}

	static float GetScreenPercentage()
	{
		if (const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			return CVar->GetFloat();
		}
		return 100.0f;
	}

	/** Get the active upscaler string from the subsystem (searches local settings). */
	static FString GetActiveUpscalerFromSubsystem(const UObject* WorldContext)
	{
		if (!WorldContext) return TEXT("None");
		if (const auto* Row = Cast<UEFModularSettingsBase>(WorldContext))
		{
			if (UEFRenderSettingsLibrary::IsManaged(Row->ModularSettingsSubsystem.Get()))
				return UEFRenderSettingsLibrary::ActiveUpscaler(Row->ModularSettingsSubsystem.Get());
		}

		UEFModularSettingsBase* Setting = UEFModularSettingsLibrary::GetModularSetting(
			WorldContext,
			FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler")),
			EEFSettingsSource::Local
		);

		if (UEFModularSettingsMultiSelect* MultiSelect = Cast<UEFModularSettingsMultiSelect>(Setting))
		{
			if (MultiSelect->Values.IsValidIndex(MultiSelect->SelectedIndex))
			{
				const FString& Selected = MultiSelect->Values[MultiSelect->SelectedIndex];
				return (!AreUpscalerModulesLoaded() || UEFUpscalerSelectSetting::IsUpscalerAvailable(Selected)) ? Selected : TEXT("None");
			}
		}
		return TEXT("None");
	}

#if WITH_DLSS
	static bool GetDLSSRayReconstructionValueFromSubsystem(const UObject* WorldContext)
	{
		if (!WorldContext)
		{
			return false;
		}

		if (UEFModularSettingsBool* RRSetting = Cast<UEFModularSettingsBool>(UEFModularSettingsLibrary::GetModularSetting(
			WorldContext,
			FGameplayTag::RequestGameplayTag(TEXT("Settings.Graphics.Upscaler.DLSS.RayReconstruction")),
			EEFSettingsSource::Local)))
		{
			return RRSetting->Value;
		}

		return false;
	}
#endif

	/** Turns DLSS on or off, with ray reconstruction where that is on in the settings and this machine has it. */
	static void SetDLSSEnabled([[maybe_unused]] const UObject* WorldContext, [[maybe_unused]] bool bEnabled)
	{
#if WITH_DLSS
		if (!UDLSSLibrary::IsDLSSSupported())
		{
			return;
		}

		UDLSSLibrary::EnableDLSS(bEnabled);
		UDLSSLibrary::EnableDLSSRR(bEnabled && GetDLSSRayReconstructionValueFromSubsystem(WorldContext)
			&& UEFUpscalerDLSSRRSetting::IsDLSSRayReconstructionAvailable());
#endif
	}

	/** Applies the local setting with this tag, if the project has it. */
	static void ApplySetting(const UObject* WorldContext, const TCHAR* TagName)
	{
		if (UEFModularSettingsBase* Setting = UEFModularSettingsLibrary::GetModularSetting(
			WorldContext, FGameplayTag::RequestGameplayTag(TagName), EEFSettingsSource::Local))
		{
			Setting->RefreshAndApply();
		}
	}

	static void SetFSREnabled(bool bEnabled)
	{
#if WITH_FSR
		// Not named CVarEnableFSR: the FSR plugin's FFXFSRSettings.h declares a global of that name, and
		// hiding it is C4459 (a shadowing error in UE 5 modules).
		IConsoleVariable* EnableCVar = nullptr;
#if WITH_FSR_GENERIC
		EnableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR.Enabled"));
#elif WITH_FSR4
		EnableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR4.Enabled"));
#elif WITH_FSR3
		EnableCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR3.Enabled"));
#endif
		if (EnableCVar)
		{
			EnableCVar->Set(bEnabled ? 1 : 0);
		}
#endif
	}

	static void SetXeSSEnabled(bool bEnabled)
	{
#if WITH_XESS
		if (!UXeSSBlueprintLibrary::IsXeSSSupported())
		{
			return;
		}

		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.XeSS.Enabled")))
		{
			CVar->Set(bEnabled ? 1 : 0);
		}
#endif
	}

	static void SetFSRFrameGenerationEnabled(bool bEnabled)
	{
#if WITH_FSR
#if WITH_FSR4 || WITH_FSR3
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FI.Enabled")))
		{
			CVar->Set(bEnabled ? 1 : 0);
		}
#endif
#endif
	}

	static void SetXeSSFrameGenerationEnabled(bool bEnabled)
	{
#if WITH_XESS
		if (UXeFGBlueprintLibrary::IsXeFGSupported())
		{
			UXeFGBlueprintLibrary::SetXeFGMode(bEnabled ? EXeFGMode::On : EXeFGMode::Off);
		}
#endif
	}

	/** Whether this machine's upscaler plugins can generate frames themselves (the frame generation setting's On). */
	static bool IsUpscalerFrameGenerationSupported()
	{
#if WITH_FSR4 || WITH_FSR3
		return true;
#elif WITH_XESS
		return UXeFGBlueprintLibrary::IsXeFGSupported();
#else
		return false;
#endif
	}

	/** Whether this machine runs NVIDIA DLSS frame generation at all (an RTX 40 or newer, with the plugin built in). */
	static bool IsDLSSFrameGenerationSupported()
	{
#if WITH_DLSSG
		return UStreamlineLibraryDLSSG::IsDLSSGSupported();
#else
		return false;
#endif
	}

#if WITH_DLSSG
	/** The Streamline mode a frame generation option stands for; Off for Off, On and anything unknown. */
	static EStreamlineDLSSGMode DLSSGModeFor(const FString& Option)
	{
		if (Option.Equals(TEXT("Auto"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::Auto;
		if (Option.Equals(TEXT("Dynamic"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::OnDynamic;
		if (Option.Equals(TEXT("2X"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::On2X;
		if (Option.Equals(TEXT("3X"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::On3X;
		if (Option.Equals(TEXT("4X"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::On4X;
		if (Option.Equals(TEXT("5X"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::On5X;
		if (Option.Equals(TEXT("6X"), ESearchCase::IgnoreCase)) return EStreamlineDLSSGMode::On6X;
		return EStreamlineDLSSGMode::Off;
	}

	/** DLSS frame generation keeps its resources while it is off, so a hold resumes it without a rebuild. */
	static void SetDLSSGRetainResources(bool bRetain)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streamline.DLSSG.RetainResourcesWhenOff")))
		{
			CVar->Set(bRetain, ECVF_SetByCode);
		}
	}
#endif

	/** Who holds frame generation off now (UEFUpscalerFrameGenSetting::SetFrameGenerationHeld). */
	static TArray<TWeakObjectPtr<const UObject>> FrameGenerationHolders;

	/** The frame generation setting applied last: the one a hold's end applies again. */
	static TWeakObjectPtr<UEFUpscalerFrameGenSetting> AppliedFrameGenerationSetting;
}


// ─────────────────────────────────────────────────────────────────────────────
//  Upscaler Selection — Apply
// ─────────────────────────────────────────────────────────────────────────────
bool UEFUpscalerSelectSetting::IsUpscalerAvailable(const FString& UpscalerName)
{
	if (UpscalerName == TEXT("TSR")) return UEFRenderSettingsLibrary::SupportsTSR();
	// Before the vendor modules load nothing can be known about them, so only "None" is available.
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded())
	{
		return UpscalerName == TEXT("None");
	}

#if WITH_DLSS
	if (UpscalerName == TEXT("DLSS"))
	{
		return UDLSSLibrary::IsDLSSSupported();
	}
#endif

#if WITH_FSR
	if (UpscalerName == TEXT("FSR"))
	{
		// Any graphics card can run it, but the plugin draws through D3D12 only. On the D3D11 a game falls back to (a chip
		// without 64-bit atomics, such as Intel's UHD graphics) it stays idle: chosen there, it left the slowest machines
		// rendering at full resolution under its name.
		return GDynamicRHI && RHIGetInterfaceType() == ERHIInterfaceType::D3D12;
	}
#endif

#if WITH_XESS
	if (UpscalerName == TEXT("XeSS"))
	{
		return UXeSSBlueprintLibrary::IsXeSSSupported();
	}
#endif

	if (UpscalerName == TEXT("None"))
	{
		return true;
	}

	return false;
}

bool UEFUpscalerSelectSetting::IsOptionSupported(const FString& OptionValue) const
{
	// Before the vendor modules load, support is unknown rather than absent: offering everything keeps
	// a saved DLSS from being set aside on a machine that runs it. The subsystem asks again once the
	// PostEngineInit phase has completed.
	return !EFUpscalerInternal::AreUpscalerModulesLoaded() || IsUpscalerAvailable(OptionValue);
}

FString UEFUpscalerSelectSetting::ComputeDeviceDefault() const
{
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded())
	{
		return FString();
	}

	for (const FString& Option : Values)
	{
		if (Option != TEXT("None") && IsUpscalerAvailable(Option))
		{
			return Option;
		}
	}
	return TEXT("None");
}

bool UEFUpscalerDLSSModeSetting::IsSupportedOnThisMachine() const
{
#if WITH_DLSS
	return !EFUpscalerInternal::AreUpscalerModulesLoaded() || UDLSSLibrary::IsDLSSSupported();
#else
	return false;
#endif
}

bool UEFUpscalerDLSSRRSetting::IsSupportedOnThisMachine() const
{
#if WITH_DLSS
	return !EFUpscalerInternal::AreUpscalerModulesLoaded() || IsDLSSRayReconstructionAvailable();
#else
	return false;
#endif
}

bool UEFUpscalerFSRModeSetting::IsSupportedOnThisMachine() const
{
#if WITH_FSR
	return true;
#else
	return false;
#endif
}

bool UEFUpscalerFSRSharpnessSetting::IsSupportedOnThisMachine() const
{
#if WITH_FSR
	return true;
#else
	return false;
#endif
}

bool UEFUpscalerXeSSQualityModeSetting::IsSupportedOnThisMachine() const
{
#if WITH_XESS
	return !EFUpscalerInternal::AreUpscalerModulesLoaded() || UXeSSBlueprintLibrary::IsXeSSSupported();
#else
	return false;
#endif
}

bool UEFUpscalerFrameGenSetting::IsSupportedOnThisMachine() const
{
#if WITH_DLSSG || WITH_FSR4 || WITH_FSR3 || WITH_XESS
	for (const FString& Option : Values)
	{
		if (Option != TEXT("Off") && IsOptionSupported(Option))
		{
			return true;
		}
	}
#endif
	return false;
}

bool UEFUpscalerFrameGenSetting::IsDLSSFrameGenerationOption(const FString& OptionValue)
{
	return !OptionValue.IsEmpty()
		&& !OptionValue.Equals(TEXT("Off"), ESearchCase::IgnoreCase)
		&& !OptionValue.Equals(TEXT("On"), ESearchCase::IgnoreCase);
}

bool UEFUpscalerFrameGenSetting::IsOptionSupported(const FString& OptionValue) const
{
	if (OptionValue.Equals(TEXT("Off"), ESearchCase::IgnoreCase))
	{
		return true;
	}

	// Before the vendor modules load, support is unknown rather than absent (see UEFUpscalerSelectSetting::IsOptionSupported).
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded())
	{
		return true;
	}

	// One kind of frame generation per machine: NVIDIA's where it runs, the upscaler's own elsewhere.
	const bool bDLSSFrameGeneration = EFUpscalerInternal::IsDLSSFrameGenerationSupported();
	if (OptionValue.Equals(TEXT("On"), ESearchCase::IgnoreCase))
	{
		return !bDLSSFrameGeneration && EFUpscalerInternal::IsUpscalerFrameGenerationSupported();
	}

#if WITH_DLSSG
	const EStreamlineDLSSGMode Mode = EFUpscalerInternal::DLSSGModeFor(OptionValue);
	return bDLSSFrameGeneration && Mode != EStreamlineDLSSGMode::Off && UStreamlineLibraryDLSSG::IsDLSSGModeSupported(Mode);
#else
	return false;
#endif
}

FString UEFUpscalerFrameGenSetting::AdjustValueToDevice(const FString& InValue) const
{
	// Auto and Dynamic are the same wish, the driver choosing, on the GPUs before and after Dynamic.
	if (InValue.Equals(TEXT("Auto"), ESearchCase::IgnoreCase) && IsOptionOffered(TEXT("Dynamic")))
	{
		return TEXT("Dynamic");
	}
	if (InValue.Equals(TEXT("Dynamic"), ESearchCase::IgnoreCase) && IsOptionOffered(TEXT("Auto")))
	{
		return TEXT("Auto");
	}

	// A multiplier past this GPU's limit (6X saved on an RTX 40) becomes the highest it reaches.
	const int32 Index = Values.IndexOfByPredicate([&InValue](const FString& Value) { return Value.Equals(InValue, ESearchCase::IgnoreCase); });
	if (Index != INDEX_NONE && InValue.EndsWith(TEXT("X")))
	{
		for (int32 Lower = Index - 1; Lower >= 0 && Values[Lower].EndsWith(TEXT("X")); --Lower)
		{
			if (IsIndexOffered(Lower))
			{
				return Values[Lower];
			}
		}
	}
	return Super::AdjustValueToDevice(InValue);
}

void UEFUpscalerSelectSetting::SetValueFromString(const FString& Value)
{
	if (Value.Equals(TEXT("Off"), ESearchCase::IgnoreCase)
		|| Value.Equals(TEXT("Disabled"), ESearchCase::IgnoreCase))
	{
		Super::SetValueFromString(TEXT("None"));
		return;
	}

	Super::SetValueFromString(Value);
}

void UEFUpscalerSelectSetting::Apply_Implementation()
{
	if (UEFRenderSettingsLibrary::QueueApply(this)) return;
	if (!Values.IsValidIndex(SelectedIndex))
	{
		return;
	}

	// The saved settings are applied before the vendor modules load (see AreUpscalerModulesLoaded).
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded())
	{
		EFUpscalerInternal::ApplyOnceUpscalerModulesLoad(this, UpscalerModulesLoadedHandle);
		return;
	}

	const FString RequestedUpscaler = Values[SelectedIndex];
	FString AppliedUpscaler = RequestedUpscaler;
	if (!IsUpscalerAvailable(RequestedUpscaler))
	{
		// The selection is kept, so the saved choice comes back on a machine that supports it.
		AppliedUpscaler = TEXT("None");
		UE_LOG(LogTemp, Warning, TEXT("Upscaler '%s' is not supported on this machine. Keeping the selection and applying 'None'."),
			*RequestedUpscaler);
	}

	if (AppliedUpscaler == RequestedUpscaler)
	{
		UE_LOG(LogTemp, Log, TEXT("Applying Upscaler: %s"), *AppliedUpscaler);
	}
	else
	{
		UE_LOG(LogTemp, Log, TEXT("Applying Upscaler: %s (requested: %s)"), *AppliedUpscaler, *RequestedUpscaler);
	}

	ApplyEffectiveUpscaler(AppliedUpscaler);
}

void UEFUpscalerSelectSetting::ApplyEffectiveUpscaler(const FString& AppliedUpscaler)
{
	// Managed scale is a tagged override that must be removable when modes change.
	if (!UEFRenderSettingsLibrary::IsManaged(ModularSettingsSubsystem.Get()))
		EFUpscalerInternal::SetScreenPercentage(100.0f);

	// Step 2: Enable the selected upscaler and disable the others.
	EFUpscalerInternal::SetDLSSEnabled(this, AppliedUpscaler == TEXT("DLSS"));
	EFUpscalerInternal::SetFSREnabled(AppliedUpscaler == TEXT("FSR"));
	EFUpscalerInternal::SetXeSSEnabled(AppliedUpscaler == TEXT("XeSS"));

	// Step 3: Deferred apply of the active upscaler's sub-settings (next frame).
	// This ensures the upscaler is fully initialized before we configure it.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, AppliedUpscaler](float)
	{
		// Ignore late callbacks after a mode change, preview timeout or device switch.
		if (AppliedUpscaler != EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this)) return false;
		if (AppliedUpscaler == TEXT("DLSS"))
		{
			EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.DLSS.RayReconstruction"));
			EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.DLSS.Mode"));
		}
		else if (AppliedUpscaler == TEXT("FSR"))
		{
			EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.FSR.Mode"));
			EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.FSR.Sharpness"));
		}
		else if (AppliedUpscaler == TEXT("XeSS"))
		{
			EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.XeSS.QualityMode"));
		}
		else if (!UEFRenderSettingsLibrary::IsManaged(ModularSettingsSubsystem.Get()))
		{
			// The manual resolution scale counts while no upscaler is active.
			EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.ResolutionScale"));
		}

		// Always re-apply frame gen (it depends on active upscaler)
		EFUpscalerInternal::ApplySetting(this, TEXT("Settings.Graphics.Upscaler.FrameGeneration"));

		return false; // Don't tick again
	}), 0.0f);
}


// ─────────────────────────────────────────────────────────────────────────────
//  DLSS Mode — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerDLSSModeSetting::Apply_Implementation()
{
#if WITH_DLSS
	// Too early to ask DLSS anything; the upscaler selection re-applies this once the modules load.
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded())
	{
		return;
	}

	const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);
	if (ActiveUpscaler != TEXT("DLSS") || !UDLSSLibrary::IsDLSSSupported())
	{
		return;
	}

	const int32 DLSSModeValue = GetDLSSModeValue(); // 1-based
	const UDLSSMode DLSSPluginMode = static_cast<UDLSSMode>(DLSSModeValue);

	// Query optimal screen percentage from NVIDIA
	const FVector2D ScreenRes = FVector2D(
		GSystemResolution.ResX > 0 ? GSystemResolution.ResX : 1920,
		GSystemResolution.ResY > 0 ? GSystemResolution.ResY : 1080
	);

	bool bIsSupported = false;
	float OptimalScreenPercentage = 100.0f;
	bool bIsFixedScreenPercentage = false;
	float MinScreenPercentage = 0.0f, MaxScreenPercentage = 100.0f, OptimalSharpness = 0.0f;

	UDLSSLibrary::GetDLSSModeInformation(
		DLSSPluginMode, ScreenRes,
		bIsSupported, OptimalScreenPercentage, bIsFixedScreenPercentage,
		MinScreenPercentage, MaxScreenPercentage, OptimalSharpness
	);

	// DLAA uses 100% screen percentage (as per NVIDIA docs)
	if (DLSSPluginMode == UDLSSMode::DLAA)
	{
		OptimalScreenPercentage = 100.0f;
	}

	if (bIsSupported)
	{
		if (!UEFRenderSettingsLibrary::SetVendorPercentage(ModularSettingsSubsystem.Get(), OptimalScreenPercentage))
			EFUpscalerInternal::SetScreenPercentage(OptimalScreenPercentage);
		UE_LOG(LogTemp, Log, TEXT("Applied DLSS Mode: %s (r.ScreenPercentage = %.1f)"),
			*Values[SelectedIndex], OptimalScreenPercentage);
	}
	else
	{
		UEFRenderSettingsLibrary::VendorReady(ModularSettingsSubsystem.Get(), TEXT("DLSS"), false);
		UE_LOG(LogTemp, Warning, TEXT("DLSS Mode %s is not supported on this hardware"), *Values[SelectedIndex]);
	}
#endif
}


// ─────────────────────────────────────────────────────────────────────────────
//  DLSS Ray Reconstruction — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerDLSSRRSetting::Apply_Implementation()
{
#if WITH_DLSS
	// Too early to ask DLSS anything; the upscaler selection re-applies this once the modules load.
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded() || !UDLSSLibrary::IsDLSSSupported())
	{
		return;
	}

	// DLSS itself follows the upscaler choice; this is a part of it.
	const bool bEnable = Value && IsDLSSRayReconstructionAvailable()
		&& EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this) == TEXT("DLSS");
	UDLSSLibrary::EnableDLSSRR(bEnable);
	UE_LOG(LogTemp, Log, TEXT("Applied DLSS Ray Reconstruction: %s"), bEnable ? TEXT("Enabled") : TEXT("Disabled"));
#endif
}

bool UEFUpscalerDLSSRRSetting::IsDLSSRayReconstructionAvailable()
{
#if WITH_DLSS
	const IConsoleVariable* RayTracing = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing"));
	return EFUpscalerInternal::AreUpscalerModulesLoaded() && RayTracing && RayTracing->GetBool()
		&& UDLSSLibrary::IsDLSSRRSupported();
#else
	return false;
#endif
}


// ─────────────────────────────────────────────────────────────────────────────
//  FSR Mode — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerFSRModeSetting::Apply_Implementation()
{
#if WITH_FSR
	const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);
	if (ActiveUpscaler != TEXT("FSR"))
	{
		return;
	}

	const int32 QualityMode = SelectedIndex; // 0=NativeAA, 1=Quality, etc.

	// Set FSR quality mode CVar
	IConsoleVariable* CVarQualityMode = nullptr;
#if WITH_FSR_GENERIC
	CVarQualityMode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR.QualityMode"));
#elif WITH_FSR4
	CVarQualityMode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR4.QualityMode"));
#elif WITH_FSR3
	CVarQualityMode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR3.QualityMode"));
#endif

	if (!CVarQualityMode)
		UEFRenderSettingsLibrary::VendorReady(ModularSettingsSubsystem.Get(), TEXT("FSR"), false);
	else
	{
		CVarQualityMode->Set(QualityMode);
		UEFRenderSettingsLibrary::VendorReady(ModularSettingsSubsystem.Get(), TEXT("FSR"), CVarQualityMode->GetInt() == QualityMode);
		UE_LOG(LogTemp, Log, TEXT("Applied FSR Quality Mode: %s (CVar = %d, r.ScreenPercentage = %.1f)"),
			*Values[SelectedIndex], QualityMode, EFUpscalerInternal::GetScreenPercentage());
	}
#endif
}


// ─────────────────────────────────────────────────────────────────────────────
//  FSR Sharpness — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerFSRSharpnessSetting::Apply_Implementation()
{
#if WITH_FSR
	const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);
	if (ActiveUpscaler != TEXT("FSR"))
	{
		return;
	}

	// FSR sharpness uses the normalized 0.0-1.0 UI range.
	// The CVar itself accepts 0.0+ (no upper limit), we map our 0-1 range directly.
	IConsoleVariable* CVarSharpness = nullptr;
#if WITH_FSR_GENERIC
	CVarSharpness = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR.Sharpness"));
#elif WITH_FSR4
	CVarSharpness = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR4.Sharpness"));
#elif WITH_FSR3
	CVarSharpness = IConsoleManager::Get().FindConsoleVariable(TEXT("r.FidelityFX.FSR3.Sharpness"));
#endif

	if (CVarSharpness)
	{
		CVarSharpness->Set(Value);
		UE_LOG(LogTemp, Log, TEXT("Applied FSR Sharpness: %.2f"), Value);
	}
#endif
}


// ─────────────────────────────────────────────────────────────────────────────
//  XeSS Quality Mode — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerXeSSQualityModeSetting::Apply_Implementation()
{
#if WITH_XESS
	const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);
	if (ActiveUpscaler != TEXT("XeSS") || !UXeSSBlueprintLibrary::IsXeSSSupported())
	{
		return;
	}

	const int32 QualityModeValue = GetXeSSQualityModeValue(); // 1-based
	const EXeSSQualityMode PluginMode = static_cast<EXeSSQualityMode>(QualityModeValue);

	UXeSSBlueprintLibrary::SetXeSSQualityMode(PluginMode);
	UEFRenderSettingsLibrary::VendorReady(ModularSettingsSubsystem.Get(), TEXT("XeSS"), true);
	UE_LOG(LogTemp, Log, TEXT("Applied XeSS Quality Mode: %s (r.ScreenPercentage = %.1f)"),
		*Values[SelectedIndex], EFUpscalerInternal::GetScreenPercentage());
#endif
}


// ─────────────────────────────────────────────────────────────────────────────
//  Frame Generation — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerFrameGenSetting::Apply_Implementation()
{
	if (!Values.IsValidIndex(SelectedIndex))
	{
		return;
	}

	// The Streamline support queries answer "not supported" until the vendor modules load (see AreUpscalerModulesLoaded).
	if (!EFUpscalerInternal::AreUpscalerModulesLoaded())
	{
		EFUpscalerInternal::ApplyOnceUpscalerModulesLoad(this, UpscalerModulesLoadedHandle);
		return;
	}

	EFUpscalerInternal::AppliedFrameGenerationSetting = this;
	const FString Option = Values[SelectedIndex];
	const bool bHeld = IsFrameGenerationHeld();
	const bool bOffered = IsOptionOffered(Option);
	[[maybe_unused]] const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);

	// The upscaler's own frame generation, while that upscaler is the selected one.
	[[maybe_unused]] const bool bUpscalerFrameGen = Option == TEXT("On") && bOffered && !bHeld;
#if WITH_FSR
	const bool bEnableFSRFrameGen = ActiveUpscaler == TEXT("FSR") && bUpscalerFrameGen;
	EFUpscalerInternal::SetFSRFrameGenerationEnabled(bEnableFSRFrameGen);
	if (ActiveUpscaler == TEXT("FSR"))
	{
		UE_LOG(LogTemp, Log, TEXT("FSR Frame Interpolation: %s"), bEnableFSRFrameGen ? TEXT("Enabled") : TEXT("Disabled"));
	}
#endif

#if WITH_XESS
	const bool bEnableXeSSFrameGen = ActiveUpscaler == TEXT("XeSS") && bUpscalerFrameGen;
	EFUpscalerInternal::SetXeSSFrameGenerationEnabled(bEnableXeSSFrameGen);
	if (ActiveUpscaler == TEXT("XeSS"))
	{
		UE_LOG(LogTemp, Log, TEXT("XeSS Frame Generation: %s"), bEnableXeSSFrameGen ? TEXT("Enabled") : TEXT("Disabled"));
	}
#endif

	// NVIDIA DLSS frame generation, whatever the upscaler. Streamline turns Reflex on beside it by itself
	// (t.Streamline.Reflex.Auto). The resources are kept through a hold, and given back once the player turns it off.
#if WITH_DLSSG
	// A machine without it is only ever set Off, which the plugin takes without complaint.
	const EStreamlineDLSSGMode Requested = bOffered ? EFUpscalerInternal::DLSSGModeFor(Option) : EStreamlineDLSSGMode::Off;
	const EStreamlineDLSSGMode Applied = bHeld ? EStreamlineDLSSGMode::Off : Requested;
	EFUpscalerInternal::SetDLSSGRetainResources(Requested != EStreamlineDLSSGMode::Off);
	UStreamlineLibraryDLSSG::SetDLSSGMode(Applied);
	if (EFUpscalerInternal::IsDLSSFrameGenerationSupported())
	{
		const TCHAR* State = Requested == EStreamlineDLSSGMode::Off ? TEXT("Off")
			: Applied == EStreamlineDLSSGMode::Off ? TEXT("held off") : TEXT("On");
		UE_LOG(LogTemp, Log, TEXT("DLSS Frame Generation: %s (option %s)"), State, *Option);
	}
#endif
}

bool UEFUpscalerFrameGenSetting::IsFrameGenAvailable() const
{
	if (!Values.IsValidIndex(SelectedIndex))
	{
		return false;
	}

	const FString Option = Values[SelectedIndex];
	if (Option == TEXT("Off") || !IsOptionOffered(Option))
	{
		return false;
	}

	if (IsDLSSFrameGenerationOption(Option))
	{
		return true; // DLSS frame generation runs with any upscaler.
	}

	[[maybe_unused]] const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);
#if WITH_FSR4 || WITH_FSR3
	if (ActiveUpscaler == TEXT("FSR"))
	{
		return true; // FFI is software, always available with FSR
	}
#endif

#if WITH_XESS
	if (ActiveUpscaler == TEXT("XeSS"))
	{
		return UXeFGBlueprintLibrary::IsXeFGSupported();
	}
#endif

	return false;
}

bool UEFUpscalerFrameGenSetting::IsVSyncAllowedWith(const FString& OptionValue) const
{
#if WITH_DLSSG
	if (IsDLSSFrameGenerationOption(OptionValue) && EFUpscalerInternal::AreUpscalerModulesLoaded() && IsOptionOffered(OptionValue))
	{
		return UStreamlineLibraryDLSSG::GetDLSSGIsVsyncSupportAvailable();
	}
#endif
	return true;
}

void UEFUpscalerFrameGenSetting::SetFrameGenerationHeld(const UObject* Holder, bool bHeld)
{
	if (!Holder)
	{
		return;
	}

	const bool bWasHeld = IsFrameGenerationHeld();
	TArray<TWeakObjectPtr<const UObject>>& Holders = EFUpscalerInternal::FrameGenerationHolders;
	const TWeakObjectPtr<const UObject> WeakHolder(Holder);
	if (bHeld)
	{
		Holders.AddUnique(WeakHolder);
	}
	else
	{
		Holders.Remove(WeakHolder);
	}

	// A hold let go while its game instance shuts down (a loading screen's Deinitialize) has no world to apply in.
	if (bWasHeld != IsFrameGenerationHeld())
	{
		UEFUpscalerFrameGenSetting* Setting = EFUpscalerInternal::AppliedFrameGenerationSetting.Get();
		if (Setting && Setting->GetWorld())
		{
			Setting->RefreshAndApply();
		}
	}
}

bool UEFUpscalerFrameGenSetting::IsFrameGenerationHeld()
{
	TArray<TWeakObjectPtr<const UObject>>& Holders = EFUpscalerInternal::FrameGenerationHolders;
	Holders.RemoveAll([](const TWeakObjectPtr<const UObject>& Holder) { return !Holder.IsValid(); });
	return !Holders.IsEmpty();
}


// ─────────────────────────────────────────────────────────────────────────────
//  Resolution Scale — Apply
// ─────────────────────────────────────────────────────────────────────────────
void UEFUpscalerResolutionScaleSetting::Apply_Implementation()
{
	if (UEFRenderSettingsLibrary::QueueApply(this)) return;
	// An upscaler manages r.ScreenPercentage itself. One that is selected but cannot run on this machine leaves it to this
	// setting, which the upscaler selection applies again once the vendor modules have loaded and that is known.
	const FString ActiveUpscaler = EFUpscalerInternal::GetActiveUpscalerFromSubsystem(this);
	if (ActiveUpscaler != TEXT("None")
		&& (!EFUpscalerInternal::AreUpscalerModulesLoaded() || UEFUpscalerSelectSetting::IsUpscalerAvailable(ActiveUpscaler)))
	{
		UE_LOG(LogTemp, Verbose, TEXT("Resolution Scale ignored - upscaler '%s' manages r.ScreenPercentage"), *ActiveUpscaler);
		return;
	}

	EFUpscalerInternal::SetScreenPercentage(Value);
	UE_LOG(LogTemp, Log, TEXT("Applied Resolution Scale: %.0f%%"), Value);
}
