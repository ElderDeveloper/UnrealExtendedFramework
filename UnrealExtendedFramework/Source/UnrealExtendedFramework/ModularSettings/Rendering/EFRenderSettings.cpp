// Copyright Moon Punch Games. All Rights Reserved.

#include "EFRenderSettings.h"

#include "EFRenderMath.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFUpscalerSettings.h"
#include "ModularSettings/Settings/Examples/EFDisplaySettings.h"
#include "ModularSettings/Settings/Examples/EFGraphicsSettings.h"
#include "NativeGameplayTags.h"
#include "RHI.h"

#define LOCTEXT_NAMESPACE "EFRenderSettings"

namespace EFRenderRows
{
	// The packaged host may never have opened the editor to generate its project tag INI.
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Resolution, "Settings.Graphics.Resolution");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DisplayMode, "Settings.Display.DisplayMode");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DisplayMonitor, "Settings.Display.DisplayMonitor");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Upscaler, "Settings.Graphics.Upscaler");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ScaleTag, "Settings.Graphics.Upscaler.ResolutionScale");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DLSSMode, "Settings.Graphics.Upscaler.DLSS.Mode");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DLSSRay, "Settings.Graphics.Upscaler.DLSS.RayReconstruction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FSRMode, "Settings.Graphics.Upscaler.FSR.Mode");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FSRSharpness, "Settings.Graphics.Upscaler.FSR.Sharpness");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(XeSSMode, "Settings.Graphics.Upscaler.XeSS.QualityMode");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FrameGeneration, "Settings.Graphics.Upscaler.FrameGeneration");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Mode, "Settings.Graphics.Rendering.Mode");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Supersampling, "Settings.Graphics.Rendering.Supersampling");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AntiAliasing, "Settings.Display.AntiAliasingType");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TSRScale, "Settings.Graphics.Rendering.TSRScale");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TargetFPS, "Settings.Graphics.Rendering.TargetFPS");

	template<class T>
	bool Compatible(UEFModularSettingsSubsystem& Owner)
	{
		auto* Existing = Owner.GetLocalSettingByTag(GetDefault<T>()->SettingTag);
		return !Existing || Cast<T>(Existing);
	}

	template<class T>
	T* Ensure(UEFModularSettingsSubsystem& Owner)
	{
		const FGameplayTag Tag = GetDefault<T>()->SettingTag;
		if (auto* Row = Owner.GetLocalSettingByTag(Tag)) return Cast<T>(Row);
		auto* Row = NewObject<T>(&Owner);
		Row->Scope = EEFSettingScope::Device;
		Owner.RegisterSetting(Row);
		return Row;
	}
}

UEFRenderingModeSetting::UEFRenderingModeSetting()
{
	SettingTag = EFRenderRows::Mode;
	Scope = EEFSettingScope::Device;
	ConfigCategory = TEXT("Graphics");
	DisplayName = LOCTEXT("Mode", "Rendering Mode");
	DefaultValue = TEXT("Native");
	Values = { TEXT("Native"), TEXT("Custom"), TEXT("Supersampling"), TEXT("Upscaling"), TEXT("Dynamic") };
	DisplayNames = { LOCTEXT("Native", "Native"), LOCTEXT("Custom", "Custom scale"),
		LOCTEXT("Super", "Supersampling"), LOCTEXT("Upscaling", "Upscaling"), LOCTEXT("Dynamic", "Dynamic resolution") };
}

bool UEFRenderingModeSetting::IsOptionSupported(const FString& OptionValue) const
{
	if (OptionValue != TEXT("Dynamic") || !GEngine || !GEngine->IsInitialized()) return true;
	if (GUsingNullRHI || IsRunningDedicatedServer()) return false;
	FDynamicResolutionStateInfos Info;
	GEngine->GetDynamicResolutionCurrentStateInfos(Info);
	return Info.Status != EDynamicResolutionStatus::Unsupported;
}

UEFSupersamplingSetting::UEFSupersamplingSetting()
{
	SettingTag = EFRenderRows::Supersampling;
	Scope = EEFSettingScope::Device;
	ConfigCategory = TEXT("Graphics");
	DisplayName = LOCTEXT("Preset", "Supersampling quality");
	DefaultValue = TEXT("SS150");
	for (int32 Index = UE_ARRAY_COUNT(EFRenderMath::Presets) - 1; Index >= 0; --Index)
	{
		const auto& Entry = EFRenderMath::Presets[Index];
		Values.Add(Entry.Name);
		DisplayNames.Add(FText::AsPercent(Entry.Percentage / 100.f));
	}
	SelectedIndex = Values.Find(DefaultValue);
}

UEFRenderTSRScaleSetting::UEFRenderTSRScaleSetting()
{
	SettingTag = EFRenderRows::TSRScale;
	Scope = EEFSettingScope::Device;
	ConfigCategory = TEXT("Graphics");
	DisplayName = LOCTEXT("TSRScale", "TSR input scale (%)");
	DefaultValue = Value = 200.f / 3.f;
	Min = DisplayMin = 25.f;
	Max = DisplayMax = 100.f;
}

UEFRenderTargetFPSSetting::UEFRenderTargetFPSSetting()
{
	SettingTag = EFRenderRows::TargetFPS;
	Scope = EEFSettingScope::Device;
	ConfigCategory = TEXT("Graphics");
	DisplayName = LOCTEXT("FPS", "Dynamic resolution target (FPS)");
	DefaultValue = Value = 60.f;
	Min = DisplayMin = 30.f;
	Max = DisplayMax = 240.f;
}

void UEFRenderingModeSetting::Apply_Implementation() { UEFRenderSettingsLibrary::QueueApply(this); }
void UEFSupersamplingSetting::Apply_Implementation() { UEFRenderSettingsLibrary::QueueApply(this); }
void UEFRenderTSRScaleSetting::Apply_Implementation() { UEFRenderSettingsLibrary::QueueApply(this); }
void UEFRenderTargetFPSSetting::Apply_Implementation() { UEFRenderSettingsLibrary::QueueApply(this); }

bool UEFRenderSettingsLibrary::SupportsTSR()
{
	return !IsRunningDedicatedServer() && !GUsingNullRHI && GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5;
}

bool UEFRenderSettingsLibrary::IsManaged(const UEFModularSettingsSubsystem* Settings)
{
	using namespace EFRenderRows;
	return Settings && Cast<UEFRenderingModeSetting>(Settings->GetLocalSettingByTag(Mode)) &&
		Cast<UEFSupersamplingSetting>(Settings->GetLocalSettingByTag(Supersampling)) &&
		Cast<UEFRenderTSRScaleSetting>(Settings->GetLocalSettingByTag(TSRScale)) &&
		Cast<UEFRenderTargetFPSSetting>(Settings->GetLocalSettingByTag(TargetFPS)) &&
		Cast<UEFAntiAliasingTypeSetting>(Settings->GetLocalSettingByTag(AntiAliasing)) &&
		Cast<UEFUpscalerResolutionScaleSetting>(Settings->GetLocalSettingByTag(ScaleTag)) &&
		Cast<UEFUpscalerSelectSetting>(Settings->GetLocalSettingByTag(Upscaler));
}

void UEFRenderSettingsLibrary::Install(UEFModularSettingsSubsystem& Settings, bool bEnable)
{
	using namespace EFRenderRows;
	if (!bEnable && !Cast<UEFRenderingModeSetting>(Settings.GetLocalSettingByTag(Mode))) return;
	// Validate every pre-existing row before registering anything. A custom tag collision
	// must not install a partial profile that changes the project's AA or screen percentage.
	if (!Compatible<UEFRenderingModeSetting>(Settings) || !Compatible<UEFSupersamplingSetting>(Settings) ||
		!Compatible<UEFRenderTSRScaleSetting>(Settings) || !Compatible<UEFRenderTargetFPSSetting>(Settings) ||
		!Compatible<UEFAntiAliasingTypeSetting>(Settings) || !Compatible<UEFUpscalerResolutionScaleSetting>(Settings) ||
		!Compatible<UEFUpscalerSelectSetting>(Settings)
#if WITH_DLSS
		|| !Compatible<UEFUpscalerDLSSModeSetting>(Settings) || !Compatible<UEFUpscalerDLSSRRSetting>(Settings)
#endif
#if WITH_FSR
		|| !Compatible<UEFUpscalerFSRModeSetting>(Settings)
#endif
#if WITH_XESS
		|| !Compatible<UEFUpscalerXeSSQualityModeSetting>(Settings)
#endif
	)
	{
		UE_LOG(LogTemp, Warning, TEXT("An incompatible local setting already owns a render setting tag. Skipping render profile installation."));
		return;
	}
	Ensure<UEFRenderingModeSetting>(Settings);
	Ensure<UEFSupersamplingSetting>(Settings);
	Ensure<UEFRenderTSRScaleSetting>(Settings);
	Ensure<UEFRenderTargetFPSSetting>(Settings);
	if (!Settings.HasLocalSetting(Resolution))
	{
		// Simply turning on render controls must not resize the window or overwrite the game's video mode.
		auto* Output = NewObject<UEFResolutionSetting>(&Settings);
		Output->Scope = EEFSettingScope::Device;
		Output->FollowGameUserSettings();
		Settings.RegisterSetting(Output);
	}
	if (!Settings.HasLocalSetting(AntiAliasing))
	{
		// Reuse the Display tag so existing menus, device rules and save files keep working.
		auto* Method = NewObject<UEFAntiAliasingTypeSetting>(&Settings);
		Method->Scope = EEFSettingScope::Device;
		Method->DefaultValue = TEXT("Project");
		Method->SelectedIndex = Method->Values.Add(Method->DefaultValue);
		Method->DisplayNames.Add(LOCTEXT("Project", "Project default"));
		Settings.RegisterSetting(Method);
	}
	auto* Scale = Ensure<UEFUpscalerResolutionScaleSetting>(Settings);
	if (Scale && Scale->DisplayMin == 0.f && Scale->DisplayMax == 1.f)
	{
		Scale->DisplayMin = Scale->Min;
		Scale->DisplayMax = Scale->Max;
	}
	if (auto* Selector = Ensure<UEFUpscalerSelectSetting>(Settings))
	{
		if (!Selector->Values.Contains(TEXT("TSR")))
		{
			while (Selector->DisplayNames.Num() < Selector->Values.Num())
				Selector->DisplayNames.Add(FText::FromString(Selector->Values[Selector->DisplayNames.Num()]));
			Selector->Values.Add(TEXT("TSR"));
			Selector->DisplayNames.Add(LOCTEXT("TSR", "TSR"));
		}
#if WITH_DLSS
		Ensure<UEFUpscalerDLSSModeSetting>(Settings);
		Ensure<UEFUpscalerDLSSRRSetting>(Settings);
#endif
#if WITH_FSR
		Ensure<UEFUpscalerFSRModeSetting>(Settings);
#endif
#if WITH_XESS
		Ensure<UEFUpscalerXeSSQualityModeSetting>(Settings);
#endif
	}
}

FIntPoint UEFRenderSettingsLibrary::EstimateRenderSize(FIntPoint Output, float Percentage)
{
	return EFRenderMath::ScaledSize(Output, Percentage);
}

#undef LOCTEXT_NAMESPACE
