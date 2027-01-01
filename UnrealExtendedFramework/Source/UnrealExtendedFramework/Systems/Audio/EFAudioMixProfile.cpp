// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Audio/EFAudioMixProfile.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFAudioSettings.h"
#include "NativeGameplayTags.h"
#include "Systems/Audio/EFAccessibilitySubmix.h"

namespace EFMixTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Master, "Settings.Audio.MasterVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Music, "Settings.Audio.MusicVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SFX, "Settings.Audio.SFXVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Voice, "Settings.Audio.VoiceVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ambient, "Settings.Audio.AmbientVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(UI, "Settings.Audio.UIVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Dialogue, "Settings.Audio.DialogueVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Cinematic, "Settings.Audio.CinematicVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VoiceChat, "Settings.Audio.VoiceChatVolume");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Mute, "Settings.Audio.MuteWhenUnfocused");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Mono, "Settings.Audio.Mono");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Balance, "Settings.Audio.Balance");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Range, "Settings.Audio.DynamicRange");
}

#define LOCTEXT_NAMESPACE "EFAudioMix"
UEFAudioMixProfile::UEFAudioMixProfile()
{
	auto Add = [this](FGameplayTag Tag, FText Label)
	{
		auto& Channel = Channels.AddDefaulted_GetRef();
		Channel.SettingTag = Tag;
		Channel.Label = MoveTemp(Label);
	};
	Add(EFMixTags::Master, LOCTEXT("Master", "Master"));
	Add(EFMixTags::Music, LOCTEXT("Music", "Music"));
	Add(EFMixTags::SFX, LOCTEXT("Effects", "Sound effects"));
	Add(EFMixTags::Voice, LOCTEXT("Voice", "Voice"));
	Add(EFMixTags::Ambient, LOCTEXT("Ambient", "Ambience"));
	Add(EFMixTags::UI, LOCTEXT("UI", "Interface"));
	Add(EFMixTags::Dialogue, LOCTEXT("Dialogue", "Dialogue"));
	Add(EFMixTags::Cinematic, LOCTEXT("Cinematic", "Cinematics"));
	Add(EFMixTags::VoiceChat, LOCTEXT("Chat", "Voice chat"));
}

void UEFAudioMixProfile::FindIssues(TArray<FString>& Issues) const
{
	if (!Mix || !FMath::IsFinite(Mix->Duration) || Mix->Duration >= 0.f) Issues.Add(TEXT("Select an indefinite Sound Mix (Duration < 0)."));
	if (!FMath::IsWithinInclusive(FadeSeconds, 0.f, 10.f)) Issues.Add(TEXT("Fade must be in [0, 10] seconds."));
	if (!Channels.Num()) Issues.Add(TEXT("At least one volume channel is required."));
	TSet<FGameplayTag> Seen;
	TSet<const USoundClass*> Classes;
	const FGameplayTag Root = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio"), false);
	for (const auto& Channel : Channels)
	{
		const auto Tag = Channel.SettingTag;
		if (!Tag.IsValid() || Tag == Root || !Tag.MatchesTag(Root) || Seen.Contains(Tag) ||
			Tag == EFMixTags::Mute || Tag == EFMixTags::Mono || Tag == EFMixTags::Balance || Tag == EFMixTags::Range ||
			Tag.GetTagName() == TEXT("Settings.Audio.InputDevice") || Tag.GetTagName() == TEXT("Settings.Audio.OutputDevice") ||
			Tag.GetTagName() == TEXT("Settings.Audio.VoiceInputDevice") || Tag.GetTagName() == TEXT("Settings.Audio.VoiceOutputDevice") ||
			Tag.GetTagName() == TEXT("Settings.Audio.MicrophoneGain"))
			Issues.Add(FString::Printf(TEXT("Invalid, repeated or reserved audio tag %s"), *Tag.ToString()));
		Seen.Add(Tag);
		if (!Channel.SoundClass || Classes.Contains(Channel.SoundClass.Get()))
			Issues.Add(FString::Printf(TEXT("%s requires a distinct Sound Class"), *Tag.ToString()));
		Classes.Add(Channel.SoundClass.Get());
		if (!FMath::IsWithinInclusive(Channel.DefaultVolume, 0.f, 1.f))
			Issues.Add(FString::Printf(TEXT("%s needs a gain in [0,1]"), *Tag.ToString()));
	}
}

bool UEFAudioMixProfile::IsVolumeRow(const UEFModularSettingsBase* Row)
{
	return Row && (Row->IsA<UEFAudioChannelSetting>() || Row->IsA<UEFModularAudioSettingMasterVolume>() ||
		Row->IsA<UEFModularAudioSettingMusicVolume>() || Row->IsA<UEFModularAudioSettingVoiceVolume>() ||
		Row->IsA<UEFModularAudioSettingSFXVolume>() || Row->IsA<UEFModularAudioSettingAmbientVolume>());
}

void UEFAudioMixProfile::FindInstallIssues(
	const TMap<FGameplayTag, TObjectPtr<UEFModularSettingsBase>>& ExistingRows, TArray<FString>& Issues) const
{
	FindIssues(Issues);
	for (const auto& Channel : Channels)
	{
		const auto* Existing = ExistingRows.Find(Channel.SettingTag);
		if (Existing && !IsVolumeRow(Existing->Get()))
			Issues.Add(FString::Printf(TEXT("Another setting owns %s"), *Channel.SettingTag.ToString()));
	}
	for (const FGameplayTag Tag : TArray<FGameplayTag>{EFMixTags::Mute, EFMixTags::Mono, EFMixTags::Balance, EFMixTags::Range})
		if (ExistingRows.Contains(Tag)) Issues.Add(FString::Printf(TEXT("Reserved setting %s"), *Tag.ToString()));
}

bool UEFAudioMixProfile::Install(UEFModularSettingsSubsystem& Owner)
{
	TArray<FString> Issues;
	FindInstallIssues(Owner.Settings, Issues);
	if (!Issues.IsEmpty())
	{
		for (const auto& Issue : Issues) UE_LOG(LogTemp, Error, TEXT("Audio profile %s: %s"), *GetName(), *Issue);
		return false;
	}

	Owner.InstalledAudioProfile = this;
	auto Register = [&Owner](UEFModularSettingsBase* Row, FGameplayTag Tag, FText Label)
	{
		Row->ConfigCategory = TEXT("Audio");
		Row->SettingTag = Tag;
		Row->DisplayName = Label.IsEmpty() ? FText::FromName(Tag.GetTagName()) : MoveTemp(Label);
		Owner.RegisterSetting(Row, Owner.InstalledAudioProfile.Get());
	};
	for (const auto& Channel : Channels)
	{
		if (Owner.Settings.Contains(Channel.SettingTag)) continue;
		auto* Volume = NewObject<UEFAudioChannelSetting>(&Owner);
		Volume->Value = Volume->DefaultValue = Channel.DefaultVolume;
		Register(Volume, Channel.SettingTag, Channel.Label);
	}
	Register(NewObject<UEFAudioToggleSetting>(&Owner), EFMixTags::Mute, LOCTEXT("Mute", "Mute in background"));
	if (Accessibility)
	{
		Register(NewObject<UEFAudioToggleSetting>(&Owner), EFMixTags::Mono, LOCTEXT("Mono", "Mono audio"));
		auto* Pan = NewObject<UEFAudioBalanceSetting>(&Owner);
		Pan->Min = Pan->DisplayMin = -1.f;
		Pan->Value = Pan->DefaultValue = 0.f;
		Register(Pan, EFMixTags::Balance, LOCTEXT("Balance", "Left / right balance"));
		auto* Mode = NewObject<UEFAudioRangeSetting>(&Owner);
		Mode->Values = { TEXT("Night"), TEXT("Normal"), TEXT("Wide") };
		Mode->DisplayNames = { LOCTEXT("Night", "Night"), LOCTEXT("Normal", "Normal"), LOCTEXT("Wide", "Wide") };
		Mode->DefaultValue = Mode->Values[1];
		Mode->SelectedIndex = 1;
		Register(Mode, EFMixTags::Range, LOCTEXT("Range", "Dynamic range"));
	}
	return true;
}
#undef LOCTEXT_NAMESPACE

float UEFAudioMixProfile::EffectiveVolume(float Gain, bool bMuteWhenUnfocused, bool bFocused)
{
	if ((bMuteWhenUnfocused && !bFocused) || !FMath::IsFinite(Gain)) return 0.f;
	return FMath::Clamp(Gain, 0.f, 1.f);
}

void UEFAudioChannelSetting::Apply_Implementation() { UEFAudioMixSubsystem::ApplyRow(*this); }
void UEFAudioBalanceSetting::Apply_Implementation() { UEFAudioMixSubsystem::ApplyRow(*this); }
void UEFAudioRangeSetting::Apply_Implementation() { UEFAudioMixSubsystem::ApplyRow(*this); }
void UEFAudioToggleSetting::Apply_Implementation() { UEFAudioMixSubsystem::ApplyRow(*this); }

bool UEFAudioMixSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

namespace EFLegacyMix
{
	static void Apply(UWorld* World, USoundMix* Mix, USoundClass* Class, float Gain)
	{
		if (World && Mix && Class && World->GetNetMode() != NM_DedicatedServer && World->AllowAudioPlayback())
			UGameplayStatics::SetSoundMixClassOverride(World, Mix, Class, Gain, 1.f, 0.f);
	}

	template<class T>
	static bool Restore(UWorld& World, const UEFModularSettingsBase& Row)
	{
		const auto* Volume = Cast<T>(&Row);
		if (!Volume) return false;
		const float Gain = Row.IsDirty() ? FCString::Atof(*Row.GetSavedValueAsString()) : Volume->Value;
		Apply(&World, Volume->GlobalSoundMix.Get(), Volume->SoundClass.Get(), Gain);
		return true;
	}
}

void UEFAudioMixSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	auto* Game = InWorld.GetGameInstance();
	if (!Game || InWorld.GetNetMode() == NM_DedicatedServer || !InWorld.AllowAudioPlayback() || bPushed) return;
	auto* Settings = Game->GetSubsystem<UEFModularSettingsSubsystem>();
	if (!Settings) return;
	Profile = Settings->InstalledAudioProfile;
	if (Profile)
		for (const auto& Channel : Profile->Channels) Gains.Add(Channel.SettingTag, Channel.DefaultVolume);

	// The game instance may have applied saved values before any playable world existed.
	// Restore standalone volume rows too, including channels omitted from a partial profile.
	for (const auto& Pair : Settings->Settings)
	{
		if (!Pair.Value) continue;
		const auto& Row = *Pair.Value;
		if (Profile && (Gains.Contains(Pair.Key) || Pair.Key == EFMixTags::Mute ||
			Pair.Key == EFMixTags::Mono || Pair.Key == EFMixTags::Balance || Pair.Key == EFMixTags::Range))
		{
			Update(Row, Row.IsDirty());
			continue;
		}
		if (!UEFAudioMixProfile::IsVolumeRow(&Row)) continue;
		if (EFLegacyMix::Restore<UEFModularAudioSettingMasterVolume>(InWorld, Row)) continue;
		if (EFLegacyMix::Restore<UEFModularAudioSettingMusicVolume>(InWorld, Row)) continue;
		if (EFLegacyMix::Restore<UEFModularAudioSettingSFXVolume>(InWorld, Row)) continue;
		if (EFLegacyMix::Restore<UEFModularAudioSettingVoiceVolume>(InWorld, Row)) continue;
		EFLegacyMix::Restore<UEFModularAudioSettingAmbientVolume>(InWorld, Row);
	}
	if (!Profile) return;
	if (FSlateApplication::IsInitialized())
	{
		bFocused = FSlateApplication::Get().IsActive();
		FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &UEFAudioMixSubsystem::FocusChanged);
	}
	UGameplayStatics::PushSoundMixModifier(&InWorld, Profile->Mix);
	bPushed = true;
	Refresh();
}

void UEFAudioMixSubsystem::ApplyVolume(const UEFModularSettingsFloat& Row, USoundMix* FallbackMix, USoundClass* FallbackClass)
{
	const auto* Owner = Row.ModularSettingsSubsystem.Get();
	const auto* Config = Owner ? Owner->InstalledAudioProfile.Get() : nullptr;
	if (Config && Config->Channels.ContainsByPredicate([&Row](const FEFAudioChannel& C){ return C.SettingTag == Row.SettingTag; }))
	{
		ApplyRow(Row);
		return;
	}
	EFLegacyMix::Apply(Row.GetWorld(), FallbackMix, FallbackClass, Row.Value);
}

void UEFAudioMixSubsystem::ApplyRow(const UEFModularSettingsBase& Row)
{
	if (!Row.ModularSettingsSubsystem || !Row.GetWorld()) return;
	auto* Service = Row.GetWorld()->GetSubsystem<UEFAudioMixSubsystem>();
	if (Service && Service->bPushed)
	{
		Service->Update(Row, false);
		Service->Refresh(Row.SettingTag);
	}
}

void UEFAudioMixSubsystem::Update(const UEFModularSettingsBase& Row, bool bSaved)
{
	const auto Tag = Row.SettingTag;
	const FString Text = bSaved ? Row.GetSavedValueAsString() : Row.GetValueAsString();
	if (Tag == EFMixTags::Mute) bMuteWhenUnfocused = Text.ToBool();
	else if (Tag == EFMixTags::Mono) bMono = Text.ToBool();
	else if (Tag == EFMixTags::Balance) Balance = FMath::Clamp(FCString::Atof(*Text), -1.f, 1.f);
	else if (Tag == EFMixTags::Range) Range = FName(*Text);
	else if (float* Gain = Gains.Find(Tag)) *Gain = UEFAudioMixProfile::EffectiveVolume(FCString::Atof(*Text), false, true);
}

void UEFAudioMixSubsystem::FocusChanged(bool bActive)
{
	if (bFocused == bActive) return;
	bFocused = bActive;
	if (bMuteWhenUnfocused) Refresh(EFMixTags::Mute);
}

void UEFAudioMixSubsystem::Refresh(FGameplayTag Changed)
{
	if (!Profile || !bPushed) return;
	for (const auto& Channel : Profile->Channels)
	{
		if (Changed.IsValid() && Changed != EFMixTags::Mute && Changed != Channel.SettingTag) continue;
		const float Gain = UEFAudioMixProfile::EffectiveVolume(Gains.FindRef(Channel.SettingTag), bMuteWhenUnfocused, bFocused);
		UGameplayStatics::SetSoundMixClassOverride(GetWorld(), Profile->Mix, Channel.SoundClass,
			Gain, 1.f, Profile->FadeSeconds, Channel.bApplyToChildren);
	}
	if (Profile->Accessibility && (!Changed.IsValid() || Changed == EFMixTags::Mono || Changed == EFMixTags::Range || Changed == EFMixTags::Balance))
		Profile->Accessibility->SetControls(bMono, Balance, Range);
}

int32 UEFAudioMixSubsystem::AcquireDuck(FName Source, USoundMix* DuckMix)
{
	if (!DuckMix || Source.IsNone() || !GetWorld() || !GetWorld()->AllowAudioPlayback() ||
		GetWorld()->GetNetMode() == NM_DedicatedServer || (Profile && Profile->Mix == DuckMix) ||
		!FMath::IsFinite(DuckMix->Duration) || DuckMix->Duration >= 0.f || NextDuck == MAX_int32) return 0;
	bool bAlreadyActive = false;
	for (const auto& Pair : Ducks) bAlreadyActive |= Pair.Value.Mix == DuckMix;
	if (!bAlreadyActive) UGameplayStatics::PushSoundMixModifier(GetWorld(), DuckMix);
	auto& Duck = Ducks.Add(++NextDuck);
	Duck.Source = Source;
	Duck.Mix = DuckMix;
	return NextDuck;
}

bool UEFAudioMixSubsystem::ReleaseDuck(int32 Handle)
{
	FEFAudioDuck Duck;
	if (!Ducks.RemoveAndCopyValue(Handle, Duck)) return false;
	for (const auto& Pair : Ducks) if (Pair.Value.Mix == Duck.Mix) return true;
	UGameplayStatics::PopSoundMixModifier(GetWorld(), Duck.Mix);
	return true;
}

void UEFAudioMixSubsystem::Deinitialize()
{
	if (FSlateApplication::IsInitialized())
		FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
	TArray<int32> Handles;
	Ducks.GetKeys(Handles);
	for (int32 Handle : Handles) ReleaseDuck(Handle);
	if (Profile && bPushed)
	{
		for (const auto& Channel : Profile->Channels)
			UGameplayStatics::ClearSoundMixClassOverride(GetWorld(), Profile->Mix, Channel.SoundClass, 0.f);
		UGameplayStatics::PopSoundMixModifier(GetWorld(), Profile->Mix);
	}
	bPushed = false;
	Profile = nullptr;
	Gains.Reset();
	Super::Deinitialize();
}
