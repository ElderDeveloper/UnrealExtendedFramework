// Copyright Moon Punch Games. All Rights Reserved.

// EFKeyConflictWidget.cpp
// Implementation of the EFKeyConflictWidget class

#include "EFKeyConflictWidget.h"
#include "Engine/LocalPlayer.h"

UEFLocalInputBindings* UEFKeyConflictWidget::Bindings() const
{
    auto* Player = GetOwningLocalPlayer();
    return Player ? Player->GetSubsystem<UEFLocalInputBindings>() : nullptr;
}

void UEFKeyConflictWidget::NativeDestruct()
{
    if (auto* Local = Bindings()) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    Super::NativeDestruct();
}

void UEFKeyConflictWidget::InitializeWithConflict(UInputAction* NewAction, UInputAction* ExistingAction, const FKey& ConflictKey)
{
    // Original Blueprint pins do not carry a slot. Recover the exact identity from this player's selection.
    auto* Local = Bindings();
    auto Conflict = Local ? Local->GetPendingConflict() : FEFInputRebindConflict{};
    if (Local && !Conflict.Id.IsValid())
    {
        FEFInputBindingTarget First;
        if (Local->ResolveTarget(NewAction, nullptr, First)) Local->PrepareConflict(First, ConflictKey, Conflict);
    }
    if (Conflict.TargetAction != NewAction || Conflict.ExistingAction != ExistingAction || Conflict.RequestedKey != ConflictKey)
        Conflict = {};
    InitializeForConflict(Conflict);
}

void UEFKeyConflictWidget::InitializeForConflict(const FEFInputRebindConflict& Conflict)
{
    PendingConflict = Conflict;
    NewInputAction = Conflict.TargetAction;
    ExistingInputAction = Conflict.ExistingAction;
    ConflictingKey = Conflict.RequestedKey;
}

void UEFKeyConflictWidget::ChooseSwapBindings()
{
    auto* Local = Bindings();
    OnConflictResolved.Broadcast(Local && Local->ResolveConflict(PendingConflict, true));
}

void UEFKeyConflictWidget::ChooseOverrideBinding()
{
    auto* Local = Bindings();
    OnConflictResolved.Broadcast(Local && Local->ResolveConflict(PendingConflict, false));
}

void UEFKeyConflictWidget::ChooseCancel()
{
    if (auto* Local = Bindings()) Local->CancelConflict(PendingConflict);
    PendingConflict = {};
    OnConflictResolved.Broadcast(false);
}

FText UEFKeyConflictWidget::GetNewActionNameText() const
{
    if (NewInputAction)
    {
        return FText::FromName(NewInputAction->GetFName());
    }
    
    return FText::GetEmpty();
}

FText UEFKeyConflictWidget::GetExistingActionNameText() const
{
    if (ExistingInputAction)
    {
        return FText::FromName(ExistingInputAction->GetFName());
    }
    
    return FText::GetEmpty();
}

FText UEFKeyConflictWidget::GetConflictingKeyText() const
{
    if (ConflictingKey.IsValid())
    {
        return PendingConflict.RequestedChord.GetInputText();
    }
    
    return FText::FromString(TEXT("None"));
}
