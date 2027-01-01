// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Messages/EFMessageSubsystem.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "EFInputDeviceSubsystem.generated.h"

class IInputProcessor;

UENUM(BlueprintType)
enum class EEFInputDeviceType : uint8
{
	KeyboardMouse UMETA(DisplayName = "Keyboard & Mouse"),
	PlayStation UMETA(DisplayName = "PlayStation Gamepad"),
	Xbox UMETA(DisplayName = "Xbox Gamepad"),
	GenericGamepad UMETA(DisplayName = "Generic Gamepad"),
	Unknown UMETA(DisplayName = "Unknown"),
	Touch UMETA(DisplayName = "Touch")
};

DECLARE_MULTICAST_DELEGATE_OneParam(FEFOnDeviceProfileChanged, FName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFOnLocalInputDeviceChanged, EEFInputDeviceType, Device, FName, ProfileKey);

/** One non-consuming detector per local player. All icons and profile listeners share this state. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFInputDeviceSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

	UFUNCTION(BlueprintPure, Category = "Extended Input|Devices")
	EEFInputDeviceType GetCurrentInputDevice() const { return CurrentDevice; }

	UFUNCTION(BlueprintPure, Category = "Extended Input|Devices")
	FName GetDeviceProfileKey() const { return CurrentProfile; }

	/** Allow different devices to share a profile. None restores the default category name. */
	UFUNCTION(BlueprintCallable, Category = "Extended Input|Devices")
	void SetDeviceProfileKey(EEFInputDeviceType Device, FName ProfileKey);

	/** Use a known gamepad family from the platform or the player's glyph preference. Unknown resumes detection. */
	UFUNCTION(BlueprintCallable, Category = "Extended Input|Devices")
	void SetGamepadTypeOverride(EEFInputDeviceType Device);

	/** Supply input from a platform that bypasses Slate. Call only for activity owned by this player. */
	UFUNCTION(BlueprintCallable, Category = "Extended Input|Devices")
	void ReportInputDevice(EEFInputDeviceType Device);

	UPROPERTY(BlueprintAssignable, Category = "Extended Input|Devices")
	FEFOnLocalInputDeviceChanged OnInputDeviceChanged;

	/** Bind to this detector alone. A missing handle lets older hosts use OnDeviceChanged. */
	FEFMessageListenerHandle ListenForDeviceChanges(UObject* Owner, TFunction<void(FName)> Callback);

	FEFOnDeviceProfileChanged OnDeviceChanged;
	static EEFInputDeviceType ClassifyKey(const FKey& Key);

private:
	friend class FEFInputDeviceDetector;
	friend class FEFInputDeviceTest;
	void RegisterDetector();
	void ObserveAxis(const FKey& Axis, float Value, int32 DeviceId);
	void ObserveKey(const FKey& Key, int32 DeviceId);

	int64 DeviceRevision = 0;
	bool bClosing = false;
	TSharedPtr<IInputProcessor> Detector;
	TMap<EEFInputDeviceType, FName> ProfileKeys;
	EEFInputDeviceType CurrentDevice = EEFInputDeviceType::KeyboardMouse;
	EEFInputDeviceType GamepadOverride = EEFInputDeviceType::Unknown;
	EEFInputDeviceType LastDetected = EEFInputDeviceType::KeyboardMouse;
	FName CurrentProfile = TEXT("KeyboardMouse");
	TSet<FKey> HeldAxes;
	int32 AxisDevice = INDEX_NONE;
	int32 LastPad = INDEX_NONE;
	EEFInputDeviceType LastPadFamily = EEFInputDeviceType::GenericGamepad;
};
