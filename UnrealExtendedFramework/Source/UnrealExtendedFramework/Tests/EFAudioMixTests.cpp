// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Audio/EFAudioMixProfile.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFAudioSettings.h"
#include "Systems/Audio/EFAccessibilitySubmix.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioProfileTest, "UnrealExtendedFramework.AudioMix.Profile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioProfileTest::RunTest(const FString&)
{
	auto* Profile = NewObject<UEFAudioMixProfile>();
	if (!TestEqual(TEXT("Default bus layout"), Profile->Channels.Num(), 9)) return false;
	TArray<FString> Issues;
	Profile->FindIssues(Issues);
	TestFalse(TEXT("An empty mix is not playable"), Issues.IsEmpty());
	Profile->Mix = NewObject<USoundMix>();
	Profile->Mix->Duration = -1.f;
	for (auto& Channel : Profile->Channels) Channel.SoundClass = NewObject<USoundClass>();
	Profile->Channels[1].DefaultVolume = .7f;
	Profile->Accessibility = NewObject<UEFAccessibilitySubmixPreset>();
	Issues.Reset();
	Profile->FindIssues(Issues);
	if (!TestTrue(TEXT("Distinct, registered settings"), Issues.IsEmpty())) return false;
	auto* Owner = NewObject<UEFModularSettingsSubsystem>(NewObject<UGameInstance>());
	auto* Master = NewObject<UEFModularAudioSettingMasterVolume>(Owner);
	Owner->RegisterSetting(Master);
	if (!TestTrue(TEXT("Install"), Profile->Install(*Owner))) return false;
	TestTrue(TEXT("Existing volume row retained"), Owner->Settings.FindRef(Master->SettingTag).Get() == Master);
	TestEqual(TEXT("No duplicate row"), Owner->Settings.Num(), 13);
	const auto* Music = Cast<UEFAudioChannelSetting>(Owner->Settings.FindRef(Profile->Channels[1].SettingTag));
	TestTrue(TEXT("Defaults captured for sparse saves"), Music && Music->Value == .7f &&
		Music->GetAuthoredDefaultValue() == Music->GetDefaultValueAsString());
	Profile->Channels[2] = Profile->Channels[1];
	Profile->FadeSeconds = -1;
	Profile->Channels[0].DefaultVolume = 5;
	Profile->FindIssues(Issues);
	TestTrue(TEXT("Duplicate class, duplicate tag, bad fade and level"), Issues.Num() >= 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioFocusTest, "UnrealExtendedFramework.AudioMix.Focus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioFocusTest::RunTest(const FString&)
{
	TestEqual(TEXT("Inactive"), UEFAudioMixProfile::EffectiveVolume(.45f, true, false), 0.f);
	TestEqual(TEXT("Resumed"), UEFAudioMixProfile::EffectiveVolume(.45f, true, true), .45f);
	TestEqual(TEXT("Opt out"), UEFAudioMixProfile::EffectiveVolume(.45f, false, false), .45f);
	TestEqual(TEXT("Constrain gain"), UEFAudioMixProfile::EffectiveVolume(5.f, false, true), 1.f);
	return true;
}
#endif
