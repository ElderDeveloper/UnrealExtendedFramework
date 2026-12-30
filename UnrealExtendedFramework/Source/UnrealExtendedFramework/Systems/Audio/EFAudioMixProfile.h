// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ModularSettings/Settings/EFModularSettingsBase.h"
#include "Subsystems/WorldSubsystem.h"
#include "EFAudioMixProfile.generated.h"

class USoundClass;
class USoundMix;
class USoundBase;
class UEFAccessibilitySubmixPreset;

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFAudioChannel
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix", meta = (Categories = "Settings.Audio"))
	FGameplayTag SettingTag;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix") FText Label;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix") TObjectPtr<USoundClass> SoundClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix", meta = (ClampMin = "0", ClampMax = "1"))
	float DefaultVolume = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix")
	bool bApplyToChildren = true;
};

UCLASS(BlueprintType)
class UNREALEXTENDEDFRAMEWORK_API UEFAudioMixProfile : public UDataAsset
{
	GENERATED_BODY()
public:
	UEFAudioMixProfile();
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix") TObjectPtr<USoundMix> Mix;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix") TArray<FEFAudioChannel> Channels;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix", meta = (ClampMin = "0", ClampMax = "10"))
	float FadeSeconds = 0.1f;
	/** This preset must also be present on the project's stereo submix. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix") TObjectPtr<UEFAccessibilitySubmixPreset> Accessibility;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mix") TObjectPtr<USoundBase> OutputTestClip;

	void FindIssues(TArray<FString>& Issues) const;
	/** Shared by runtime registration and the pre-cook commandlet, regardless of UI category. */
	void FindInstallIssues(const TMap<FGameplayTag, TObjectPtr<UEFModularSettingsBase>>& ExistingRows,
		TArray<FString>& Issues) const;
	bool Install(UEFModularSettingsSubsystem& Owner);
	static bool IsVolumeRow(const UEFModularSettingsBase* Row);
	static float EffectiveVolume(float Gain, bool bMuteWhenUnfocused, bool bFocused);
};

UCLASS(BlueprintType, EditInlineNew)
class UNREALEXTENDEDFRAMEWORK_API UEFAudioChannelSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	virtual void Apply_Implementation() override;
};

UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFAudioToggleSetting : public UEFModularSettingsBool
{
	GENERATED_BODY()
public:
	virtual void Apply_Implementation() override;
};

UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFAudioBalanceSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	virtual void Apply_Implementation() override;
};

UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFAudioRangeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()
public:
	virtual void Apply_Implementation() override;
};

USTRUCT()
struct FEFAudioDuck
{
	GENERATED_BODY()
	UPROPERTY() FName Source;
	UPROPERTY() TObjectPtr<USoundMix> Mix;
};

/** Owns exactly the pushes made for this world. Never edits authored classes or device volume. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFAudioMixSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	static void ApplyRow(const UEFModularSettingsBase& Row);
	static void ApplyVolume(const UEFModularSettingsFloat& Row, USoundMix* FallbackMix, USoundClass* FallbackClass);

	UFUNCTION(BlueprintCallable, Category = "Audio|Mix")
	int32 AcquireDuck(FName Source, USoundMix* DuckMix);
	UFUNCTION(BlueprintCallable, Category = "Audio|Mix")
	bool ReleaseDuck(int32 Handle);

	UFUNCTION(BlueprintPure, Category = "Audio|Mix")
	UEFAudioMixProfile* GetMixProfile() const { return Profile; }
	UFUNCTION(BlueprintPure, Category = "Audio|Mix")
	bool IsFocusMuted() const { return bMuteWhenUnfocused && !bFocused; }
	const TMap<int32, FEFAudioDuck>& GetDucks() const { return Ducks; }
	const TMap<FGameplayTag, float>& GetGains() const { return Gains; }
	FName GetDynamicRange() const { return Range; }
	bool IsMono() const { return bMono; }
	float GetBalance() const { return Balance; }
	bool HasPushedMix() const { return bPushed; }

private:
	void FocusChanged(bool bActive);
	void Update(const UEFModularSettingsBase& Row, bool bSaved);
	void Refresh(FGameplayTag Changed = FGameplayTag());
	UPROPERTY(Transient) TObjectPtr<UEFAudioMixProfile> Profile;
	UPROPERTY(Transient) TMap<int32, FEFAudioDuck> Ducks;
	TMap<FGameplayTag, float> Gains;
	int32 NextDuck = 0;
	bool bPushed = false;
	bool bFocused = true;
	bool bMuteWhenUnfocused = false;
	bool bMono = false;
	float Balance = 0.f;
	FName Range = TEXT("Normal");
};
