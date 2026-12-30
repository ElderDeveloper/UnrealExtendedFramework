// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputPreferencesSubsystem.h"

#include "Curves/CurveFloat.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"
#include "NativeGameplayTags.h"

namespace EFControlTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ControllerSensitivityX, "Settings.Controls.ControllerSensitivityX");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ControllerSensitivityY, "Settings.Controls.ControllerSensitivityY");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ControllerOuterDeadzone, "Settings.Controls.ControllerOuterDeadzone");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ControllerExponent, "Settings.Controls.ControllerExponent");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(InvertControllerX, "Settings.Controls.InvertControllerX");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(InvertControllerY, "Settings.Controls.InvertControllerY");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(RadialDeadzone, "Settings.Controls.RadialDeadzone");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ToggleInsteadOfHold, "Settings.Controls.ToggleInsteadOfHold");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ControllerCurve, "Settings.Controls.ControllerCurve");
}

UEFControllerSensitivityXSetting::UEFControllerSensitivityXSetting()
{
	SettingTag = EFControlTags::ControllerSensitivityX;
	DisplayName = NSLOCTEXT("EFControls", "ControllerSensitivityX", "Controller Sensitivity X");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = 1.0f;
	Min = 0.1f;
	Max = 5.0f;
}

UEFControllerSensitivityYSetting::UEFControllerSensitivityYSetting()
{
	SettingTag = EFControlTags::ControllerSensitivityY;
	DisplayName = NSLOCTEXT("EFControls", "ControllerSensitivityY", "Controller Sensitivity Y");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = 1.0f;
	Min = 0.1f;
	Max = 5.0f;
}

UEFControllerOuterDeadzoneSetting::UEFControllerOuterDeadzoneSetting()
{
	SettingTag = EFControlTags::ControllerOuterDeadzone;
	DisplayName = NSLOCTEXT("EFControls", "ControllerOuterDeadzone", "Controller Outer Deadzone");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = 1.0f;
	Min = 0.51f;
	Max = 1.0f;
}

UEFControllerExponentSetting::UEFControllerExponentSetting()
{
	SettingTag = EFControlTags::ControllerExponent;
	DisplayName = NSLOCTEXT("EFControls", "ControllerExponent", "Controller Exponent");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = 1.0f;
	Min = 0.1f;
	Max = 5.0f;
}

UEFInvertControllerXSetting::UEFInvertControllerXSetting()
{
	SettingTag = EFControlTags::InvertControllerX;
	DisplayName = NSLOCTEXT("EFControls", "InvertControllerX", "Invert Controller X");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = false;
}

UEFInvertControllerYSetting::UEFInvertControllerYSetting()
{
	SettingTag = EFControlTags::InvertControllerY;
	DisplayName = NSLOCTEXT("EFControls", "InvertControllerY", "Invert Controller Y");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = false;
}

UEFRadialDeadzoneSetting::UEFRadialDeadzoneSetting()
{
	SettingTag = EFControlTags::RadialDeadzone;
	DisplayName = NSLOCTEXT("EFControls", "RadialDeadzone", "Radial Deadzone");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = true;
}

UEFToggleInsteadOfHoldSetting::UEFToggleInsteadOfHoldSetting()
{
	SettingTag = EFControlTags::ToggleInsteadOfHold;
	DisplayName = NSLOCTEXT("EFControls", "ToggleInsteadOfHold", "Toggle Instead Of Hold");
	ConfigCategory = TEXT("Controls");
	Value = DefaultValue = false;
}

UEFControllerCurveSetting::UEFControllerCurveSetting()
{
	SettingTag = EFControlTags::ControllerCurve;
	DisplayName = NSLOCTEXT("EFControls", "ControllerCurve", "Controller Curve");
	ConfigCategory = TEXT("Controls");
	Values = { TEXT("Linear"), TEXT("Exponential"), TEXT("Custom") };
	DisplayNames = { NSLOCTEXT("EFControls", "Linear", "Linear"), NSLOCTEXT("EFControls", "Exponential", "Exponential"),
		NSLOCTEXT("EFControls", "Custom", "Custom") };
	DefaultValue = Values[0];
	SelectedIndex = 0;
}

void UEFControllerCurveSetting::OnRegistered()
{
	Super::OnRegistered();
	if (CustomCurve) return;
	const FString Selected = GetValueAsString();
	const int32 Index = Values.Find(TEXT("Custom"));
	if (Index == INDEX_NONE) return;
	Values.RemoveAt(Index);
	if (DisplayNames.IsValidIndex(Index)) DisplayNames.RemoveAt(Index);
	if (!Values.Contains(DefaultValue)) DefaultValue = Values.IsEmpty() ? FString() : Values[0];
	SelectedIndex = Values.Find(Values.Contains(Selected) ? Selected : DefaultValue);
}

bool FEFInputPreferences::Set(const UEFModularSettingsBase& Row, bool bSaved)
{
	if (!Row.IsA<UEFModularSettingsFloat>() && !Row.IsA<UEFModularSettingsBool>() && !Row.IsA<UEFControllerCurveSetting>()) return false;
	const FString Text = bSaved ? Row.GetSavedValueAsString() : Row.GetValueAsString();
	const float Number = FCString::Atof(*Text);
	if (!FMath::IsFinite(Number)) return false;
	if (Row.IsA<UEFMouseSensitivitySetting>()) { MouseSensitivity = FMath::Clamp(Number, 0.1f, 5.0f); return true; }
	if (Row.IsA<UEFMouseSensitivityXSetting>()) { MouseSensitivityX = FMath::Clamp(Number, 0.1f, 5.0f); return true; }
	if (Row.IsA<UEFMouseSensitivityYSetting>()) { MouseSensitivityY = FMath::Clamp(Number, 0.1f, 5.0f); return true; }
	if (Row.IsA<UEFMouseWheelSensitivitySetting>()) { MouseWheelSensitivity = FMath::Clamp(Number, 0.1f, 3.0f); return true; }
	if (Row.IsA<UEFControllerSensitivitySetting>()) { ControllerSensitivity = FMath::Clamp(Number, 0.1f, 3.0f); return true; }
	if (Row.IsA<UEFControllerDeadzoneSetting>()) { ControllerDeadzone = FMath::Clamp(Number, 0.0f, 0.5f); return true; }
	if (Row.IsA<UEFControllerVibrationStrengthSetting>()) { ControllerVibrationStrength = FMath::Clamp(Number, 0.0f, 1.0f); return true; }
	if (Row.IsA<UEFControllerSensitivityXSetting>()) { ControllerSensitivityX = FMath::Clamp(Number, 0.1f, 5.0f); return true; }
	if (Row.IsA<UEFControllerSensitivityYSetting>()) { ControllerSensitivityY = FMath::Clamp(Number, 0.1f, 5.0f); return true; }
	if (Row.IsA<UEFControllerOuterDeadzoneSetting>()) { ControllerOuterDeadzone = FMath::Clamp(Number, 0.51f, 1.0f); return true; }
	if (Row.IsA<UEFControllerExponentSetting>()) { ControllerExponent = FMath::Clamp(Number, 0.1f, 5.0f); return true; }
	if (Row.IsA<UEFReverseMouseYSetting>()) { bReverseMouseY = Text.ToBool(); return true; }
	if (Row.IsA<UEFMouseSmoothingSetting>()) { bMouseSmoothing = Text.ToBool(); return true; }
	if (Row.IsA<UEFMouseAccelerationSetting>()) { bMouseAcceleration = Text.ToBool(); return true; }
	if (Row.IsA<UEFControllerVibrationSetting>()) { bControllerVibration = Text.ToBool(); return true; }
	if (Row.IsA<UEFInvertControllerXSetting>()) { bInvertControllerX = Text.ToBool(); return true; }
	if (Row.IsA<UEFInvertControllerYSetting>()) { bInvertControllerY = Text.ToBool(); return true; }
	if (Row.IsA<UEFRadialDeadzoneSetting>()) { bRadialDeadzone = Text.ToBool(); return true; }
	if (Row.IsA<UEFToggleInsteadOfHoldSetting>()) { bToggleInsteadOfHold = Text.ToBool(); return true; }
	if (const auto* Curve = Cast<UEFControllerCurveSetting>(&Row))
	{
		CustomCurve = Curve->CustomCurve;
		ControllerCurve = Text == TEXT("Exponential") ? EEFInputResponseCurve::Exponential :
			(Text == TEXT("Custom") && CustomCurve ? EEFInputResponseCurve::Custom : EEFInputResponseCurve::Linear);
		return true;
	}
	return false;
}

bool FEFInputPreferences::IsValid() const
{
	return FMath::IsWithinInclusive(MouseSensitivity, 0.1f, 5.0f) &&
		FMath::IsWithinInclusive(MouseSensitivityX, 0.1f, 5.0f) &&
		FMath::IsWithinInclusive(MouseSensitivityY, 0.1f, 5.0f) &&
		FMath::IsWithinInclusive(MouseWheelSensitivity, 0.1f, 3.0f) &&
		FMath::IsWithinInclusive(ControllerSensitivity, 0.1f, 3.0f) &&
		FMath::IsWithinInclusive(ControllerDeadzone, 0.0f, 0.5f) &&
		FMath::IsWithinInclusive(ControllerVibrationStrength, 0.0f, 1.0f) &&
		FMath::IsWithinInclusive(ControllerSensitivityX, 0.1f, 5.0f) &&
		FMath::IsWithinInclusive(ControllerSensitivityY, 0.1f, 5.0f) &&
		FMath::IsWithinInclusive(ControllerOuterDeadzone, 0.51f, 1.0f) &&
		FMath::IsWithinInclusive(ControllerExponent, 0.1f, 5.0f) &&
		ControllerCurve <= EEFInputResponseCurve::Custom &&
		(ControllerCurve != EEFInputResponseCurve::Custom || ::IsValid(CustomCurve.Get())) &&
		!StickCenter.ContainsNaN() && !StickNegativeRange.ContainsNaN() && !StickPositiveRange.ContainsNaN() &&
		StickCenter.GetAbsMax() <= 0.5 && StickNegativeRange.GetMin() >= 0.05 && StickPositiveRange.GetMin() >= 0.05 &&
		StickNegativeRange.GetAbsMax() <= 1.5 && StickPositiveRange.GetAbsMax() <= 1.5;
}

bool FEFStickCalibration::Start(FVector2D Rest)
{
	bRecording = !Rest.ContainsNaN() && Rest.GetAbsMax() <= 0.5;
	if (bRecording) Center = Low = High = Rest;
	return bRecording;
}

bool FEFStickCalibration::Sample(FVector2D Raw)
{
	if (!bRecording || Raw.ContainsNaN() || Raw.GetAbsMax() > 1.0) return false;
	Low.X = FMath::Min(Low.X, Raw.X);
	Low.Y = FMath::Min(Low.Y, Raw.Y);
	High.X = FMath::Max(High.X, Raw.X);
	High.Y = FMath::Max(High.Y, Raw.Y);
	return true;
}

bool FEFStickCalibration::Finish(FEFInputPreferences& InOut, bool bCommit)
{
	if (!bRecording) return false;
	bRecording = false;
	if (!bCommit || (Center - Low).GetMin() < 0.25 || (High - Center).GetMin() < 0.25) return false;
	InOut.StickCenter = Center;
	InOut.StickNegativeRange = Center - Low;
	InOut.StickPositiveRange = High - Center;
	return true;
}

void UEFInputPreferencesSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Local players can join long after the game instance applied its settings.
	if (auto* Game = GetLocalPlayer()->GetGameInstance())
	{
		if (const auto* Settings = Game->GetSubsystem<UEFModularSettingsSubsystem>())
		{
			for (const auto& Pair : Settings->Settings)
			{
				if (Pair.Value) Update(*Pair.Value, Pair.Value->IsDirty());
			}
		}
	}
}

void UEFInputPreferencesSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	Calibration.bRecording = false;
	ApplyHardware(NewPlayerController);
	// The shared settings subsystem may have loaded before the first local player existed.
	ULocalPlayer* Player = GetLocalPlayer();
	auto* Game = Player->GetGameInstance();
	if (!NewPlayerController || !Game || Game->GetFirstGamePlayer() != Player) return;
	if (auto* Settings = Game->GetSubsystem<UEFModularSettingsSubsystem>())
	{
		for (const auto& Pair : Settings->Settings)
		{
			if (auto* Row = Cast<UEFModularSettingsInput>(Pair.Value.Get()))
				Row->ApplyToPlayer(Player, Row->IsDirty() ? FKey(FName(*Row->GetSavedValueAsString())) : Row->CurrentKey);
		}
	}
}

void UEFInputPreferencesSubsystem::ApplySetting(const UEFModularSettingsBase& Row)
{
	if (Row.IsTemplate()) return;
	if (auto* Player = Row.GetTypedOuter<ULocalPlayer>())
	{
		if (auto* Service = Player->GetSubsystem<UEFInputPreferencesSubsystem>()) Service->Update(Row, false);
		return;
	}
	if (auto* Game = Row.GetTypedOuter<UGameInstance>())
	{
		for (ULocalPlayer* Player : Game->GetLocalPlayers())
			if (auto* Service = Player->GetSubsystem<UEFInputPreferencesSubsystem>()) Service->Update(Row, false);
		return;
	}
	if (auto* PC = EFInputSettingsHelper::GetFirstLocalPlayerController(&Row))
		if (auto* Service = ULocalPlayer::GetSubsystem<UEFInputPreferencesSubsystem>(PC->GetLocalPlayer()))
			Service->Update(Row, false);
}

void UEFInputPreferencesSubsystem::Update(const UEFModularSettingsBase& Row, bool bSaved)
{
	if (!Preferences.Set(Row, bSaved)) return;
	bApplyLegacyMouse |= Row.IsA<UEFMouseSensitivitySetting>();
	bApplyHaptics |= Row.IsA<UEFControllerVibrationSetting>();
	bApplyStrength |= Row.IsA<UEFControllerVibrationStrengthSetting>();
	ApplyHardware(GetLocalPlayer()->GetPlayerController(GetWorld()));
}

bool UEFInputPreferencesSubsystem::SetInputPreferences(const FEFInputPreferences& NewPreferences)
{
	if (!NewPreferences.IsValid()) return false;
	Preferences = NewPreferences;
	bApplyLegacyMouse = bApplyHaptics = bApplyStrength = true;
	ApplyHardware(GetLocalPlayer()->GetPlayerController(GetWorld()));
	return true;
}

void UEFInputPreferencesSubsystem::ApplyToController() const
{
	ApplyHardware(GetLocalPlayer()->GetPlayerController(GetWorld()));
}

void UEFInputPreferencesSubsystem::ApplyHardware(APlayerController* Controller) const
{
	if (!IsValid(Controller) || !Controller->IsLocalController()) return;
	if (bApplyLegacyMouse && Controller->PlayerInput) Controller->PlayerInput->SetMouseSensitivity(Preferences.MouseSensitivity);
	if (bApplyHaptics) Controller->SetDisableHaptics(!Preferences.bControllerVibration);
	if (bApplyStrength || bApplyHaptics)
		Controller->ForceFeedbackScale = Preferences.bControllerVibration ? Preferences.ControllerVibrationStrength : 0.f;
}
