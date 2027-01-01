// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputDeviceSubsystem.h"

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#endif
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Systems/Input/EFInputPreferencesSubsystem.h"
#include "Widgets/SViewport.h"

namespace EFInputDevice
{
	static bool IsPad(EEFInputDeviceType Device)
	{
		return Device == EEFInputDeviceType::GenericGamepad || Device == EEFInputDeviceType::Xbox ||
			Device == EEFInputDeviceType::PlayStation;
	}

	static FName Category(EEFInputDeviceType Device)
	{
		switch (Device)
		{
		case EEFInputDeviceType::KeyboardMouse: return TEXT("KeyboardMouse");
		case EEFInputDeviceType::PlayStation: return TEXT("PlayStation");
		case EEFInputDeviceType::Xbox: return TEXT("Xbox");
		case EEFInputDeviceType::GenericGamepad: return TEXT("GenericGamepad");
		case EEFInputDeviceType::Touch: return TEXT("Touch");
		default: return NAME_None;
		}
	}
}

class FEFInputDeviceDetector final : public IInputProcessor
{
public:
	explicit FEFInputDeviceDetector(UEFInputDeviceSubsystem* InOwner) : Owner(InOwner) {}

	virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}

	virtual bool HandleKeyDownEvent(FSlateApplication& Slate, const FKeyEvent& Event) override
	{
		if (!Event.IsRepeat() && Accept(Slate, Event)) Owner->ObserveKey(Event.GetKey(), Event.GetInputDeviceId().GetId());
		return false;
	}

	virtual bool HandleAnalogInputEvent(FSlateApplication& Slate, const FAnalogInputEvent& Event) override
	{
		if (Event.GetKey().IsGamepadKey() && Accept(Slate, Event))
			Owner->ObserveAxis(Event.GetKey(), Event.GetAnalogValue(), Event.GetInputDeviceId().GetId());
		return false;
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		if (Event.GetCursorDelta().SizeSquared() >= 4.0) ObservePointer(Slate, Event);
		return false;
	}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication& Slate, const FPointerEvent& Event) override
	{
		ObservePointer(Slate, Event);
		return false;
	}

	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& Slate, const FPointerEvent& Event,
		const FPointerEvent* Gesture) override
	{
		if (Gesture || !FMath::IsNearlyZero(Event.GetWheelDelta())) ObservePointer(Slate, Gesture ? *Gesture : Event);
		return false;
	}

private:
	TWeakObjectPtr<UEFInputDeviceSubsystem> Owner;

	void ObservePointer(FSlateApplication& Slate, const FPointerEvent& Event) const
	{
		if (Accept(Slate, Event))
			Owner->ReportInputDevice(Event.IsTouchEvent() ? EEFInputDeviceType::Touch : EEFInputDeviceType::KeyboardMouse);
	}

	bool Accept(FSlateApplication& Slate, const FInputEvent& Event) const
	{
		ULocalPlayer* Player = Owner.IsValid() ? Owner->GetLocalPlayer() : nullptr;
		if (!Player) return false;
		const auto User = Player->GetSlateUser();
		if (!User || User->GetUserIndex() != int32(Event.GetUserIndex())) return false;
		const FInputDeviceId Device = Event.GetInputDeviceId();
		if (Device.IsValid())
		{
			const auto Assigned = IPlatformInputDeviceMapper::Get().GetUserForInputDevice(Device);
			if (Assigned.IsValid() && Player->GetPlatformUserId().IsValid() && Assigned != Player->GetPlatformUserId()) return false;
		}
#if WITH_EDITOR
		if (GIsEditor)
		{
			// Separate PIE clients can share the same Slate and platform user.
			auto* Game = Player->GetGameInstance();
			auto* Viewport = Game ? Game->GetGameViewportClient() : nullptr;
			if (!Viewport) return false;
			const auto Root = Viewport->GetGameViewportWidget();
			for (auto Focus = Slate.GetUserFocusedWidget(Event.GetUserIndex()); Focus; Focus = Focus->GetParentWidget())
				if (Focus.Get() == Root.Get()) return true;
			return false;
		}
#endif
		return true;
	}
};

void UEFInputDeviceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RegisterDetector();
}

void UEFInputDeviceSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	HeldAxes.Reset();
	RegisterDetector();
}

void UEFInputDeviceSubsystem::RegisterDetector()
{
	if (Detector || !FSlateApplication::IsInitialized() || IsRunningCommandlet() || IsRunningDedicatedServer()) return;
	Detector = MakeShared<FEFInputDeviceDetector>(this);
	FSlateApplication::Get().RegisterInputPreProcessor(Detector);
}

void UEFInputDeviceSubsystem::Deinitialize()
{
	bClosing = true;
	if (Detector && FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(Detector);
	Detector.Reset();
	OnDeviceChanged.Clear();
	OnInputDeviceChanged.Clear();
	Super::Deinitialize();
}

EEFInputDeviceType UEFInputDeviceSubsystem::ClassifyKey(const FKey& Key)
{
	if (!Key.IsValid()) return EEFInputDeviceType::Unknown;
	if (Key.IsTouch()) return EEFInputDeviceType::Touch;
	if (!Key.IsGamepadKey()) return EEFInputDeviceType::KeyboardMouse;
	const FString Name = Key.GetFName().ToString();
	if (Name.Contains(TEXT("PlayStation")) || Name.Contains(TEXT("DualShock")) || Name.Contains(TEXT("DualSense")))
		return EEFInputDeviceType::PlayStation;
	if (Name.Contains(TEXT("Xbox"))) return EEFInputDeviceType::Xbox;
	return EEFInputDeviceType::GenericGamepad;
}

void UEFInputDeviceSubsystem::ObserveKey(const FKey& Key, int32 DeviceId)
{
	EEFInputDeviceType Device = ClassifyKey(Key);
	if (EFInputDevice::IsPad(Device))
	{
		if (DeviceId != INDEX_NONE && LastPad == DeviceId && Device == EEFInputDeviceType::GenericGamepad)
			Device = LastPadFamily;
		LastPadFamily = Device;
		LastPad = DeviceId;
	}
	ReportInputDevice(Device);
}

void UEFInputDeviceSubsystem::ObserveAxis(const FKey& Axis, float Value, int32 DeviceId)
{
	if (!FMath::IsFinite(Value)) return;
	if (AxisDevice != DeviceId)
	{
		AxisDevice = DeviceId;
		HeldAxes.Reset();
	}
	const float Motion = FMath::Abs(Value);
	if (Motion < 0.15f)
	{
		HeldAxes.Remove(Axis);
		return;
	}
	if (Motion < 0.25f || HeldAxes.Contains(Axis)) return;
	const auto* Service = GetLocalPlayer()->GetSubsystem<UEFInputPreferencesSubsystem>();
	if (Service && Motion <= Service->GetPreferences().ControllerDeadzone) return;
	HeldAxes.Add(Axis);
	ObserveKey(Axis, DeviceId);
}

void UEFInputDeviceSubsystem::SetDeviceProfileKey(EEFInputDeviceType Device, FName ProfileKey)
{
	if (EFInputDevice::Category(Device).IsNone()) return;
	if (ProfileKey.IsNone()) ProfileKeys.Remove(Device);
	else ProfileKeys.Add(Device, ProfileKey);
	if (Device == CurrentDevice) ReportInputDevice(LastDetected);
}

void UEFInputDeviceSubsystem::SetGamepadTypeOverride(EEFInputDeviceType Device)
{
	if (!EFInputDevice::IsPad(Device) && Device != EEFInputDeviceType::Unknown) return;
	GamepadOverride = Device;
	if (EFInputDevice::IsPad(LastDetected)) ReportInputDevice(LastDetected);
}

FEFMessageListenerHandle UEFInputDeviceSubsystem::ListenForDeviceChanges(UObject* Owner, TFunction<void(FName)> Callback)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	if (!IsInGameThread() || bClosing || !IsValid(Owner) || !Callback) return {};
	if (auto* Bus = UEFMessageSubsystem::Get(this))
	{
		return Bus->RegisterListenerFrom<FEFInputDeviceChangedMessage>(this, EFFrameworkMessages::InputDeviceChanged,
			[this, Changed = MoveTemp(Callback)](FGameplayTag, const FEFInputDeviceChangedMessage& Event)
			{
				// A previous listener may have switched profiles, including A -> B -> A.
				if (!bClosing && Event.Revision == DeviceRevision && Event.Device == CurrentDevice)
					Changed(CurrentProfile);
			}, Owner);
	}
#endif
	return {};
}

void UEFInputDeviceSubsystem::ReportInputDevice(EEFInputDeviceType Device)
{
	if (!IsInGameThread() || bClosing) return;
	if (EFInputDevice::Category(Device).IsNone()) return;
	LastDetected = Device;
	if (EFInputDevice::IsPad(Device) && GamepadOverride != EEFInputDeviceType::Unknown) Device = GamepadOverride;
	const FName* Custom = ProfileKeys.Find(Device);
	const FName Key = Custom ? *Custom : EFInputDevice::Category(Device);
	if (Device == CurrentDevice && Key == CurrentProfile) return;
	CurrentDevice = Device;
	CurrentProfile = Key;
	const int64 Revision = ++DeviceRevision;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (auto* Bus = UEFMessageSubsystem::Get(this))
	{
		FEFInputDeviceChangedMessage Event;
		Event.LocalPlayerIndex = Bus->GetGameInstance()->GetLocalPlayers().IndexOfByKey(GetLocalPlayer());
		Event.Device = Device;
		Event.Revision = Revision;
		Bus->PublishFrom(this, EFFrameworkMessages::InputDeviceChanged, Event);
	}
#endif
	if (bClosing || Revision != DeviceRevision) return;
	OnDeviceChanged.Broadcast(Key);
	if (!bClosing && Revision == DeviceRevision) OnInputDeviceChanged.Broadcast(Device, Key);
}
