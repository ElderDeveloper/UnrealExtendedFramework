// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Systems/Input/EFInputDeviceSubsystem.h"
#include "EFInputImageWidget.generated.h"

class UImage;

/** Follows the owning local player's device detector. No per-widget Slate processor or polling. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFInputImageWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** The image widget that will display the input icon */
	UPROPERTY(meta = (BindWidget), BlueprintReadOnly, Category = "Image")
	UImage* InputImage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Detection")
	bool bAutoDetectInput = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Detection")
	bool bUpdateOnConstruct = true;

	UFUNCTION(BlueprintPure, Category = "Input Detection")
	EEFInputDeviceType GetCurrentInputDevice() const { return CurrentInputDevice; }

	UFUNCTION(BlueprintCallable, Category = "Input Detection")
	void StartListening();

	UFUNCTION(BlueprintCallable, Category = "Input Detection")
	void StopListening();

protected:

	/** Image to display for Keyboard & Mouse input */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Images")
	UTexture2D* KeyboardMouseImage = nullptr;

	/** Image to display for PlayStation gamepad input */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Images")
	UTexture2D* PlayStationImage = nullptr;

	/** Image to display for Xbox gamepad input */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Images")
	UTexture2D* XboxImage = nullptr;

	/** Fallback image to display for generic/unknown gamepad input */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Images")
	UTexture2D* GenericGamepadImage = nullptr;

	/** Optional image for direct touch input. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Images")
	UTexture2D* TouchImage = nullptr;

	UTexture2D* GetImageForDevice(EEFInputDeviceType DeviceType) const;

	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintCallable, Category = "Input Images")
	void UpdateDisplayedImage(EEFInputDeviceType DeviceType);

	void OnInputDetected(const FKey& Key);
	EEFInputDeviceType DetermineInputDeviceFromKey(const FKey& Key) const;

private:
	EEFInputDeviceType CurrentInputDevice = EEFInputDeviceType::KeyboardMouse;
	TWeakObjectPtr<UEFInputDeviceSubsystem> Listener;
	FEFMessageListenerHandle DeviceListener;
	FDelegateHandle DeviceHandle;

	void BindDevice();
	void OnDeviceChanged(FName ProfileKey);
};
