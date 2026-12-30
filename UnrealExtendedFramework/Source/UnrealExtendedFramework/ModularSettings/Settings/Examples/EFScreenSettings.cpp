// Copyright Moon Punch Games. All Rights Reserved.

#include "EFScreenSettings.h"

#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/Engine.h"
#include "Engine/UserInterfaceSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "GenericPlatform/GenericApplication.h"
#include "HDRHelper.h"
#include "Internationalization/StringTableRegistry.h"
#include "Kismet/KismetInternationalizationLibrary.h"
#include "Misc/Optional.h"
#include "Rendering/RenderingCommon.h"
#include "UnrealExtendedFramework/ModularSettings/Rendering/EFViewAdjustments.h"
#include "Widgets/Layout/SSafeZone.h"

// ─────────────────────────────────────────────────────────────────────────────
//  HDR
// ─────────────────────────────────────────────────────────────────────────────
UEFHDRSetting::UEFHDRSetting()
{
	SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.HDR"));
	DisplayName = LOCTABLE("ExtendedFramework", "Settings.HDR");
	ConfigCategory = TEXT("Display");
	Scope = EEFSettingScope::Device;
}

bool UEFHDRSetting::IsSupportedOnThisMachine() const
{
	const UGameUserSettings* UserSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	return UserSettings && UserSettings->SupportsHDRDisplayOutput() && IsHDRAllowed();
}

void UEFHDRSetting::Apply_Implementation()
{
	UGameUserSettings* UserSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (GIsEditor || !UserSettings || !CanRefreshLocally())
	{
		return;
	}

	// Asked for only when it changes something. A device profile can turn HDR on by itself, and off, the default, must not
	// take that away before the player has decided anything.
	if (UserSettings->IsHDREnabled() != Value)
	{
		UserSettings->EnableHDRDisplayOutput(Value);
		UserSettings->SaveSettings();
		UE_LOG(LogTemp, Log, TEXT("Applied HDR: %s"), UserSettings->IsHDREnabled() ? TEXT("on") : TEXT("off"));
	}
}

// ─────────────────────────────────────────────────────────────────────────────
//  Field of view
// ─────────────────────────────────────────────────────────────────────────────
UEFFieldOfViewSetting::UEFFieldOfViewSetting()
{
	SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.FOV"));
	DisplayName = LOCTABLE("ExtendedFramework", "Settings.FieldOfView");
	ConfigCategory = TEXT("Display");
	Scope = EEFSettingScope::User;

	DefaultValue = 90.0f;
	Value = 90.0f;
	Min = 60.0f;
	Max = 120.0f;
	DisplayMin = 60.0f;
	DisplayMax = 120.0f;
}

void UEFFieldOfViewSetting::Apply_Implementation()
{
	AdjustViews([this](FEFViewAdjustments& Views)
	{
		Views.SetFieldOfView(Value, CameraFieldOfView);
		Views.bAffectsPlacedCameras = bAffectsPlacedCameras;
	});
}

// ─────────────────────────────────────────────────────────────────────────────
//  UI scale
// ─────────────────────────────────────────────────────────────────────────────
namespace EFUIScale
{
	/** The project's own scale, while a setting has changed it. The whole process shares one. */
	static TOptional<float> ProjectScale;

	static void Set(float Scale)
	{
		UUserInterfaceSettings* Interface = GetMutableDefault<UUserInterfaceSettings>();
		if (!ProjectScale.IsSet())
		{
			ProjectScale = Interface->ApplicationScale;
		}

		Interface->ApplicationScale = ProjectScale.GetValue() * Scale;
		if (FMath::IsNearlyEqual(Scale, 1.0f))
		{
			ProjectScale.Reset();
		}
	}
}

UEFUIScaleSetting::UEFUIScaleSetting()
{
	SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.UIScale"));
	DisplayName = LOCTABLE("ExtendedFramework", "Settings.UIScale");
	ConfigCategory = TEXT("Display");
	Scope = EEFSettingScope::Device;

	// Not wider: the player has to be able to reach this row again.
	DefaultValue = 1.0f;
	Value = 1.0f;
	Min = 0.75f;
	Max = 1.5f;
	DisplayMin = 75.0f;
	DisplayMax = 150.0f;
}

void UEFUIScaleSetting::Apply_Implementation()
{
	const bool bChange = !FMath::IsNearlyEqual(Value, 1.0f);
	if (CanRefreshLocally() && (bChange || bChangedScale))
	{
		EFUIScale::Set(Value);
		bChangedScale = bChange;
	}
}

void UEFUIScaleSetting::OnUnregistered()
{
	if (bChangedScale)
	{
		EFUIScale::Set(1.0f);
		bChangedScale = false;
	}
	Super::OnUnregistered();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Safe zone
// ─────────────────────────────────────────────────────────────────────────────
UEFSafeZoneSetting::UEFSafeZoneSetting()
{
	SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.SafeZone"));
	DisplayName = LOCTABLE("ExtendedFramework", "Settings.SafeZone");
	ConfigCategory = TEXT("Display");
	Scope = EEFSettingScope::Device;

	DefaultValue = 1.0f;
	Value = 1.0f;
	Min = 0.0f;
	Max = 1.0f;
	DisplayMin = 0.0f;
	DisplayMax = 100.0f;
}

bool UEFSafeZoneSetting::IsSupportedOnThisMachine() const
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}

	FDisplayMetrics Metrics;
	FDisplayMetrics::RebuildDisplayMetrics(Metrics);
	const FVector4& Padding = Metrics.TitleSafePaddingSize;
	return Padding.X > 0.0 || Padding.Y > 0.0 || Padding.Z > 0.0 || Padding.W > 0.0;
}

void UEFSafeZoneSetting::Apply_Implementation()
{
	const bool bChange = !FMath::IsNearlyEqual(Value, 1.0f);
	if (CanRefreshLocally() && FSlateApplication::IsInitialized() && (bChange || bChangedScale))
	{
		SSafeZone::SetGlobalSafeZoneScale(Value);
		bChangedScale = bChange;
	}
}

void UEFSafeZoneSetting::OnUnregistered()
{
	if (bChangedScale && FSlateApplication::IsInitialized())
	{
		SSafeZone::SetGlobalSafeZoneScale(TOptional<float>());
		bChangedScale = false;
	}
	Super::OnUnregistered();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Colorblind mode
// ─────────────────────────────────────────────────────────────────────────────
UEFColorBlindSetting::UEFColorBlindSetting()
{
	SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.ColorBlind"));
	DisplayName = LOCTABLE("ExtendedFramework", "Settings.ColorBlind");
	ConfigCategory = TEXT("Display");
	Scope = EEFSettingScope::User;
	DefaultValue = TEXT("Off");

	Values = {
		TEXT("Off"),
		TEXT("Deuteranope"),
		TEXT("Protanope"),
		TEXT("Tritanope")
	};
	DisplayNames = {
		LOCTABLE("ExtendedFramework", "Common.Off"),
		LOCTABLE("ExtendedFramework", "Settings.ColorBlindDeuteranope"),
		LOCTABLE("ExtendedFramework", "Settings.ColorBlindProtanope"),
		LOCTABLE("ExtendedFramework", "Settings.ColorBlindTritanope")
	};
	SelectedIndex = 0;
}

void UEFColorBlindSetting::Apply_Implementation()
{
	const FString Selected = GetValueAsString();
	EColorVisionDeficiency Deficiency = EColorVisionDeficiency::NormalVision;
	if (Selected == TEXT("Deuteranope")) Deficiency = EColorVisionDeficiency::Deuteranope;
	else if (Selected == TEXT("Protanope")) Deficiency = EColorVisionDeficiency::Protanope;
	else if (Selected == TEXT("Tritanope")) Deficiency = EColorVisionDeficiency::Tritanope;

	const bool bCorrect = Deficiency != EColorVisionDeficiency::NormalVision;
	if (CanRefreshLocally() && FSlateApplication::IsInitialized() && (bCorrect || bCorrecting))
	{
		UWidgetBlueprintLibrary::SetColorVisionDeficiencyType(Deficiency, bCorrect ? Strength : 0.0f, /*CorrectDeficiency*/ true, /*ShowCorrectionWithDeficiency*/ false);
		bCorrecting = bCorrect;
	}
}

void UEFColorBlindSetting::OnUnregistered()
{
	if (bCorrecting && FSlateApplication::IsInitialized())
	{
		UWidgetBlueprintLibrary::SetColorVisionDeficiencyType(EColorVisionDeficiency::NormalVision, 0.0f, /*CorrectDeficiency*/ true, /*ShowCorrectionWithDeficiency*/ false);
		bCorrecting = false;
	}
	Super::OnUnregistered();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Language
// ─────────────────────────────────────────────────────────────────────────────
namespace EFLanguage
{
	static const TCHAR* const System = TEXT("System");

	struct FStartCulture
	{
		FString Language;
		FString Locale;
	};

	/** What the game started in, once a setting has changed it. The whole process shares one. */
	static TOptional<FStartCulture> Start;

	/** A language as its speakers write it. */
	static FText GetOwnName(const FString& Culture)
	{
		const FString Name = UKismetInternationalizationLibrary::GetCultureDisplayName(Culture, /*Localized*/ false);
		return FText::FromString(Name.Left(1).ToUpper() + Name.RightChop(1));
	}
}

UEFLanguageSetting::UEFLanguageSetting()
{
	SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.Language"));
	DisplayName = LOCTABLE("ExtendedFramework", "Settings.Language");
	ConfigCategory = TEXT("Display");
	Scope = EEFSettingScope::User;
	DefaultValue = EFLanguage::System;

	Values = { DefaultValue };
	DisplayNames = { LOCTABLE("ExtendedFramework", "Settings.LanguageSystem") };
	SelectedIndex = 0;
}

void UEFLanguageSetting::ListLanguages()
{
	const FString Selected = GetValueAsString();

	Values = { EFLanguage::System };
	DisplayNames = { LOCTABLE("ExtendedFramework", "Settings.LanguageSystem") };
	for (const FString& Culture : UKismetInternationalizationLibrary::GetLocalizedCultures(/*IncludeGame*/ true, /*IncludeEngine*/ false, /*IncludeEditor*/ false, /*IncludeAdditional*/ false))
	{
		Values.Add(Culture);
		DisplayNames.Add(EFLanguage::GetOwnName(Culture));
	}

	SelectedIndex = FMath::Max(0, Values.Find(Selected));
}

bool UEFLanguageSetting::IsSupportedOnThisMachine() const
{
	return Values.Num() > 2;
}

void UEFLanguageSetting::Apply_Implementation()
{
	const FString Selected = GetValueAsString();
	const bool bSystem = Selected.IsEmpty() || Selected == EFLanguage::System;
	if (GIsEditor || !CanRefreshLocally() || (bSystem && !EFLanguage::Start.IsSet()))
	{
		return;
	}

	if (!EFLanguage::Start.IsSet())
	{
		EFLanguage::Start = EFLanguage::FStartCulture{ UKismetInternationalizationLibrary::GetCurrentLanguage(), UKismetInternationalizationLibrary::GetCurrentLocale() };
	}

	// Not saved in the engine's own config: this setting is the one that remembers.
	if (bSystem)
	{
		UKismetInternationalizationLibrary::SetCurrentLanguage(EFLanguage::Start->Language, /*SaveToConfig*/ false);
		UKismetInternationalizationLibrary::SetCurrentLocale(EFLanguage::Start->Locale, /*SaveToConfig*/ false);
	}
	else if (UKismetInternationalizationLibrary::GetCurrentLanguage() != Selected)
	{
		UKismetInternationalizationLibrary::SetCurrentLanguageAndLocale(Selected, /*SaveToConfig*/ false);
	}
	UE_LOG(LogTemp, Log, TEXT("Applied Language: %s (%s)"), *Selected, *UKismetInternationalizationLibrary::GetCurrentLanguage());
}
