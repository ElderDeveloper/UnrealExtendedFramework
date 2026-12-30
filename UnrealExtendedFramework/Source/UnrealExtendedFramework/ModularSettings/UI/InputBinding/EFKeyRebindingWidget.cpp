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
    NewKey = {};
    bIsListeningForInput = false;
}

void UEFKeyRebindingWidget::StartRebinding()
{
    auto* Local = Bindings();
    if (Local) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    NewKey = {};
    bIsListeningForInput = Local && Local->ResolveTarget(TargetInputAction, nullptr, Target);
    if (bIsListeningForInput)
    {
        SetIsFocusable(true);
        SetFocus();
    }
    else OnRebindingComplete.Broadcast(TargetInputAction, NewKey, false);
}

void UEFKeyRebindingWidget::CancelRebinding()
{
    if (auto* Local = Bindings()) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    bIsListeningForInput = false;
    NewKey = {};
    OnRebindingComplete.Broadcast(TargetInputAction, NewKey, false);
}

void UEFKeyRebindingWidget::ConfirmRebinding()
{
    bIsListeningForInput = false;
    auto* Local = Bindings();
    const bool bSuccess = Local && NewKey.IsValid() && Local->SetBinding(Target, NewKey);
    OnRebindingComplete.Broadcast(TargetInputAction, NewKey, bSuccess);
}

FText UEFKeyRebindingWidget::GetCurrentKeyBindingText() const
{
    auto* Local = Bindings();
    auto Query = Target;
    if (Local && Local->ResolveTarget(TargetInputAction, nullptr, Query))
    {
        const FKey Key = Local->GetBinding(Query);
        if (Key.IsValid()) return Key.GetDisplayName();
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
        HandleKeySelected(PressedKey);
        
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
        HandleKeySelected(PressedKey);
        
        // Consume the input
        return FReply::Handled();
    }
    
    return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

void UEFKeyRebindingWidget::HandleKeySelected(const FKey& SelectedKey)
{
    if (!SelectedKey.IsValid()) return;
    bIsListeningForInput = false;
    NewKey = SelectedKey;
    auto* Local = Bindings();
    if (Local && Local->PrepareConflict(Target, NewKey, PendingConflict))
    {
        OnKeyConflictDetected.Broadcast(TargetInputAction, PendingConflict.ExistingAction, NewKey);
        return;
    }
    ConfirmRebinding();
}
