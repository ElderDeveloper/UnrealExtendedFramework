// Copyright Moon Punch Games. All Rights Reserved.

// EFKeyRebindingWidget.cpp
// Implementation of the EFKeyRebindingWidget class

#include "EFKeyRebindingWidget.h"
#include "Engine/LocalPlayer.h"


UEFLocalInputBindings* UEFKeyRebindingWidget::Bindings() const
{
    auto* Player = GetOwningLocalPlayer();
    return Player ? Player->GetSubsystem<UEFLocalInputBindings>() : nullptr;
}

void UEFKeyRebindingWidget::NativeDestruct()
{
    bIsListeningForInput = false;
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
    if (auto* Local = Bindings()) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    TargetInputAction = ActionToRebind;
    Target = Binding;
    SelectedChord = FInputChord();
    bIsListeningForInput = false;
}

void UEFKeyRebindingWidget::StartRebinding()
{
    auto* Local = Bindings();
    if (Local) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    SelectedChord = FInputChord();
    CaptureOwner = Local;
    CapturedTarget = Target;
    CaptureProfile = Local ? Local->GetActiveKeyProfileId() : FString();
    bIsListeningForInput = Local && Local->ResolveTarget(TargetInputAction, nullptr, CapturedTarget);
    if (bIsListeningForInput)
    {
        SetIsFocusable(true);
        SetFocus();
    }
    else OnRebindingComplete.Broadcast(TargetInputAction, SelectedChord.Key, false);
}

void UEFKeyRebindingWidget::CancelRebinding()
{
    if (auto* Local = Bindings()) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    bIsListeningForInput = false;
    SelectedChord = FInputChord();
    OnRebindingComplete.Broadcast(TargetInputAction, SelectedChord.Key, false);
}

void UEFKeyRebindingWidget::ConfirmRebinding()
{
    bIsListeningForInput = false;
    auto* Local = Bindings();
    const bool bSuccess = Local && Local == CaptureOwner.Get() && Local->GetActiveKeyProfileId() == CaptureProfile &&
        SelectedChord.Key.IsValid() && Local->SetBindingChord(CapturedTarget, SelectedChord);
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
    if (bIsListeningForInput)
    {
        // Get the pressed key
        FKey PressedKey = InKeyEvent.GetKey();
        
        // Handle the key selection
        if (!InKeyEvent.IsRepeat()) HandleKeySelected(PressedKey, InKeyEvent);
        
        // Consume the input
        return FReply::Handled();
    }
    
    return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

FReply UEFKeyRebindingWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (bIsListeningForInput)
    {
        // Get the pressed mouse button
        FKey PressedKey = InMouseEvent.GetEffectingButton();
        
        // Handle the key selection
        HandleKeySelected(PressedKey, InMouseEvent);
        
        // Consume the input
        return FReply::Handled();
    }
    
    return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UEFKeyRebindingWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (!bIsListeningForInput || FMath::IsNearlyZero(InMouseEvent.GetWheelDelta()))
        return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
    HandleKeySelected(InMouseEvent.GetWheelDelta() > 0 ? EKeys::MouseScrollUp : EKeys::MouseScrollDown, InMouseEvent);
    return FReply::Handled();
}

void UEFKeyRebindingWidget::HandleKeySelected(const FKey& SelectedKey, const FInputEvent& Event)
{
    if (!SelectedKey.IsValid()) return;
    auto* Local = Bindings();
    if (!Local || Local != CaptureOwner.Get() || Local->GetActiveKeyProfileId() != CaptureProfile || SelectedKey == CancelKey)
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
