// Copyright Moon Punch Games. All Rights Reserved.

#include "EFInputImageWidget.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Engine/LocalPlayer.h"

UTexture2D* UEFInputImageWidget::GetImageForDevice(EEFInputDeviceType DeviceType) const
{
	switch (DeviceType)
	{
	case EEFInputDeviceType::KeyboardMouse:
		return KeyboardMouseImage;
	case EEFInputDeviceType::PlayStation:
		return PlayStationImage ? PlayStationImage : GenericGamepadImage;
	case EEFInputDeviceType::Xbox:
		return XboxImage ? XboxImage : GenericGamepadImage;
	case EEFInputDeviceType::GenericGamepad:
		return GenericGamepadImage;
	case EEFInputDeviceType::Touch:
		return TouchImage;
	default:
		return nullptr;
	}
}

void UEFInputImageWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Start listening if auto-detect is enabled
	if (bAutoDetectInput)
	{
		BindDevice();
	}

	// Update the image immediately if requested
	if (bUpdateOnConstruct)
	{
		UpdateDisplayedImage(CurrentInputDevice);
	}
}

void UEFInputImageWidget::NativeDestruct()
{
	StopListening();
	Super::NativeDestruct();
}

void UEFInputImageWidget::StartListening()
{
	BindDevice();
	if (Listener.IsValid()) UpdateDisplayedImage(CurrentInputDevice);
}

void UEFInputImageWidget::BindDevice()
{
	ULocalPlayer* Player = GetOwningLocalPlayer();
	auto* Device = Player ? Player->GetSubsystem<UEFInputDeviceSubsystem>() : nullptr;
	if (Device && Listener.Get() == Device && (DeviceListener.IsValid() || DeviceHandle.IsValid())) return;
	StopListening();
	if (!Device) return;
	Listener = Device;
	DeviceListener = Device->ListenForDeviceChanges(this, [this](FName Key) { OnDeviceChanged(Key); });
	if (!DeviceListener.IsValid()) DeviceHandle = Device->OnDeviceChanged.AddUObject(this, &UEFInputImageWidget::OnDeviceChanged);
	CurrentInputDevice = Device->GetCurrentInputDevice();
}

void UEFInputImageWidget::StopListening()
{
	DeviceListener.Unregister();
	if (auto* Device = Listener.Get()) Device->OnDeviceChanged.Remove(DeviceHandle);
	DeviceHandle.Reset();
	Listener.Reset();
}

void UEFInputImageWidget::OnDeviceChanged(FName)
{
	auto* Device = Listener.Get();
	if (!Device || Device->GetCurrentInputDevice() == CurrentInputDevice) return;
	CurrentInputDevice = Device->GetCurrentInputDevice();
	UpdateDisplayedImage(CurrentInputDevice);
}

void UEFInputImageWidget::UpdateDisplayedImage(EEFInputDeviceType DeviceType)
{
	// Clear stale glyphs too, e.g. if the widget has no image for touch input.
	if (InputImage) InputImage->SetBrushFromTexture(GetImageForDevice(DeviceType));
}

void UEFInputImageWidget::OnInputDetected(const FKey& Key)
{
	if (auto* Source = Listener.Get())
	{
		Source->ReportInputDevice(DetermineInputDeviceFromKey(Key));
		return;
	}
	const auto Device = DetermineInputDeviceFromKey(Key);
	if (Device != EEFInputDeviceType::Unknown && Device != CurrentInputDevice)
	{
		CurrentInputDevice = Device;
		UpdateDisplayedImage(CurrentInputDevice);
	}
}

EEFInputDeviceType UEFInputImageWidget::DetermineInputDeviceFromKey(const FKey& Key) const
{
	return UEFInputDeviceSubsystem::ClassifyKey(Key);
}
