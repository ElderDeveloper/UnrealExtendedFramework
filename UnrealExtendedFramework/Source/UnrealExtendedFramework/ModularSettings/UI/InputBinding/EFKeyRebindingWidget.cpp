// Copyright Moon Punch Games. All Rights Reserved.

// EFKeyRebindingWidget.cpp
// Implementation of the EFKeyRebindingWidget class

#include "EFKeyRebindingWidget.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateUser.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"


UEFLocalInputBindings* UEFKeyRebindingWidget::Bindings() const
{
    auto* Player = GetOwningLocalPlayer();
    return Player ? Player->GetSubsystem<UEFLocalInputBindings>() : nullptr;
}

bool UEFKeyRebindingWidget::IsCaptureCurrent(UEFLocalInputBindings* Local) const
{
    if (!Local || Local != CaptureOwner.Get() || CaptureUser != Local->GetLocalPlayer()->GetPlatformUserId() ||
        CaptureRevision != Local->GetBindingRevision() || Local->GetActiveKeyProfileId() != CaptureProfile) return false;
    auto Query = CapturedTarget;
    return Local->ResolveTarget(TargetInputAction, nullptr, Query) && Query == CapturedTarget;
}

bool UEFKeyRebindingWidget::AcceptsEvent(const FInputEvent& Event) const
{
    // Pointer paths and focus can cross split-screen widgets owned by different Slate users.
    auto* Player = GetOwningLocalPlayer();
    if (!bIsListeningForInput || !Player) return false;
    const auto User = Player->GetSlateUser();
    if (!User || User->GetUserIndex() != int32(Event.GetUserIndex())) return false;
    const FInputDeviceId Device = Event.GetInputDeviceId();
    if (!Device.IsValid()) return true;
    const auto Assigned = IPlatformInputDeviceMapper::Get().GetUserForInputDevice(Device);
    return !Assigned.IsValid() || !Player->GetPlatformUserId().IsValid() || Assigned == Player->GetPlatformUserId();
}

void UEFKeyRebindingWidget::NativeDestruct()
{
    bIsListeningForInput = false;
    CaptureOwner.Reset();
    Super::NativeDestruct();
}

void UEFKeyRebindingWidget::InitializeForRebinding(UInputAction* ActionToRebind, int32 MappingGroup)
{
    FEFInputBindingTarget Binding;
    Binding.Slot = UEFLocalInputBindings::SlotForGroup(MappingGroup);
    InitializeForTarget(ActionToRebind, Binding);
}

void UEFKeyRebindingWidget::InitializeForTarget(UInputAction* ActionToRebind, const FEFInputBindingTarget& Binding)
{
    if (auto* Owner = CaptureOwner.Get()) Owner->CancelConflict(PendingConflict);
    CaptureOwner.Reset();
    PendingConflict = {};
    TargetInputAction = ActionToRebind;
    Target = Binding;
    SelectedChord = FInputChord();
    bIsListeningForInput = false;
}

void UEFKeyRebindingWidget::StartRebinding()
{
    auto* Local = Bindings();
    if (auto* Owner = CaptureOwner.Get()) Owner->CancelConflict(PendingConflict);
    PendingConflict = {};
    SelectedChord = FInputChord();
    CaptureOwner = Local;
    CapturedTarget = Target;
    CaptureProfile = Local ? Local->GetActiveKeyProfileId() : FString();
    bIsListeningForInput = Local && Local->ResolveTarget(TargetInputAction, nullptr, CapturedTarget);
    if (bIsListeningForInput)
    {
        CaptureUser = Local->GetLocalPlayer()->GetPlatformUserId();
        CaptureRevision = Local->GetBindingRevision();
        SetIsFocusable(true);
        SetFocus();
    }
    else OnRebindingComplete.Broadcast(TargetInputAction, SelectedChord.Key, false);
}

void UEFKeyRebindingWidget::CancelRebinding()
{
    if (auto* Owner = CaptureOwner.Get()) Owner->CancelConflict(PendingConflict);
    CaptureOwner.Reset();
    PendingConflict = {};
    bIsListeningForInput = false;
    SelectedChord = FInputChord();
    OnRebindingComplete.Broadcast(TargetInputAction, SelectedChord.Key, false);
}

void UEFKeyRebindingWidget::ConfirmRebinding()
{
    bIsListeningForInput = false;
    auto* Local = Bindings();
    const bool bReady = SelectedChord.Key.IsValid() && IsCaptureCurrent(Local);
    CaptureOwner.Reset();
    const bool bSuccess = bReady && Local->SetBindingChord(CapturedTarget, SelectedChord);
    OnRebindingComplete.Broadcast(TargetInputAction, SelectedChord.Key, bSuccess);
}

FText UEFKeyRebindingWidget::GetCurrentKeyBindingText() const
{
    auto* Local = Bindings();
    auto Query = Target;
    if (Local && Local->ResolveTarget(TargetInputAction, nullptr, Query))
    {
        const auto Chord = Local->GetBindingChord(Query);
        if (Chord.Key.IsValid()) return Chord.GetInputText();
    }
    return NSLOCTEXT("ExtendedInput", "NotBound", "Not Bound");
}

FText UEFKeyRebindingWidget::GetActionNameText() const
{
    if (TargetInputAction)
    {
        return FText::FromName(TargetInputAction->GetFName());
    }
    
    return FText::GetEmpty();
}

FReply UEFKeyRebindingWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
    if (AcceptsEvent(InKeyEvent))
    {
        if (!InKeyEvent.IsRepeat()) HandleKeySelected(InKeyEvent.GetKey(), InKeyEvent);
        return FReply::Handled();
    }
    return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

FReply UEFKeyRebindingWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (AcceptsEvent(InMouseEvent))
    {
        HandleKeySelected(InMouseEvent.GetEffectingButton(), InMouseEvent);
        return FReply::Handled();
    }
    return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UEFKeyRebindingWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (!AcceptsEvent(InMouseEvent) || FMath::IsNearlyZero(InMouseEvent.GetWheelDelta()))
        return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
    HandleKeySelected(InMouseEvent.GetWheelDelta() > 0 ? EKeys::MouseScrollUp : EKeys::MouseScrollDown, InMouseEvent);
    return FReply::Handled();
}

void UEFKeyRebindingWidget::HandleKeySelected(const FKey& SelectedKey, const FInputEvent& Event)
{
    if (!SelectedKey.IsValid()) return;
    auto* Local = Bindings();
    if (SelectedKey == CancelKey || !IsCaptureCurrent(Local))
    {
        CancelRebinding();
        return;
    }
    if (bCaptureChords && SelectedKey.IsModifierKey()) return;
    bIsListeningForInput = false;
    SelectedChord.Key = SelectedKey;
    if (bCaptureChords && !SelectedKey.IsGamepadKey())
    {
        SelectedChord.bShift = Event.IsShiftDown();
        SelectedChord.bCtrl = Event.IsControlDown();
        SelectedChord.bAlt = Event.IsAltDown();
        SelectedChord.bCmd = Event.IsCommandDown();
    }
    if (Local->PrepareChordConflict(CapturedTarget, SelectedChord, PendingConflict))
    {
        OnKeyConflictDetected.Broadcast(TargetInputAction, PendingConflict.ExistingAction, SelectedKey);
        return;
    }
    ConfirmRebinding();
}
