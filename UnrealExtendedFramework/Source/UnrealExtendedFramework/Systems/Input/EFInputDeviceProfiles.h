// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Messages/EFMessageSubsystem.h"
#include "Systems/Input/EFInputPreferencesSubsystem.h"
#include "EFInputDeviceProfiles.generated.h"

/** Only a reference to the Enhanced Input profile. Its keys remain in Enhanced Input. */
USTRUCT()
struct FEFDeviceControls
{
	GENERATED_BODY()
	UPROPERTY() FEFInputPreferences Preferences;
	UPROPERTY() FString KeyProfile;
};

UCLASS()
class UEFDeviceControlsSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 1;
	UPROPERTY() TMap<FName, FEFDeviceControls> Devices;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFDeviceProfileResult, FName, Device, bool, bApplied);

/** Opt-in. Load on the settings screen, switch from memory on device changes. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFInputDeviceProfiles : public ULocalPlayerSubsystem
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Controls|Profiles")
	bool SaveDeviceProfile(FName Device, bool bIncludeKeyProfile = true);

	UFUNCTION(BlueprintCallable, Category = "Controls|Profiles")
	bool LoadDeviceProfile(FName Device);

	UFUNCTION(BlueprintCallable, Category = "Controls|Profiles")
	bool SetAutomaticDeviceProfiles(bool bEnabled);

	UPROPERTY(BlueprintAssignable, Category = "Controls|Profiles")
	FEFDeviceProfileResult OnDeviceProfileResult;

private:
	bool ReadLibrary();
	bool ApplyFromMemory(FName Device);
	void DeviceChanged(FName Device);
	FString Slot() const;
	int32 OwnerId = INDEX_NONE;
	int32 AutomaticOwnerId = INDEX_NONE;
	FName LastAppliedDevice;
	FEFMessageListenerHandle DeviceListener;
	bool bNotifying = false;
	UPROPERTY(Transient) TObjectPtr<UEFDeviceControlsSave> Library;
	TWeakObjectPtr<class UEFInputDeviceSubsystem> Devices;
	bool bApplying = false;
};
