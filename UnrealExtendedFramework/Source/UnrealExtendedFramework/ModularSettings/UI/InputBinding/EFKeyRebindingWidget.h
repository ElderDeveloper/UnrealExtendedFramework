// Copyright Moon Punch Games. All Rights Reserved.

// EFKeyRebindingWidget.h
// A widget that allows players to rebind keys for input actions

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "InputAction.h"
#include "ModularSettings/Settings/InputBinding/EFLocalInputBindings.h"
#include "EFKeyRebindingWidget.generated.h"

// Delegate for when rebinding is complete
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnRebindingComplete, UInputAction*, InputAction, FKey, NewKey, bool, bSuccessful);

// Delegate for when a key conflict is detected
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnKeyConflictDetected, UInputAction*, NewAction, UInputAction*, ExistingAction, FKey, ConflictKey);

/**
 * Widget that allows players to rebind keys for input actions
 * Captures key presses and assigns them to the specified input action
 */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFKeyRebindingWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    virtual void NativeDestruct() override;
    
    // Initialize the widget with an input action to rebind
    UFUNCTION(BlueprintCallable, Category = "Input")
    void InitializeForRebinding(UInputAction* ActionToRebind, int32 MappingGroup = 0);
    
    /** Select a particular row when the same action occurs in several contexts or hardware families. */
    UFUNCTION(BlueprintCallable, Category = "Input")
    void InitializeForTarget(UInputAction* ActionToRebind, const FEFInputBindingTarget& Binding);

    UFUNCTION(BlueprintPure, Category = "Input")
    FEFInputRebindConflict GetPendingConflict() const { return PendingConflict; }

    /** Capture Ctrl/Alt/Shift/Cmd with the next key. Requires a registered chord-aware mapping. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input")
    bool bCaptureChords = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input")
    FKey CancelKey = EKeys::Escape;

    UFUNCTION(BlueprintPure, Category = "Input")
    FInputChord GetSelectedChord() const { return SelectedChord; }

    // Start listening for key presses
    UFUNCTION(BlueprintCallable, Category = "Input")
    virtual void StartRebinding();
    
    // Cancel the rebinding process
    UFUNCTION(BlueprintCallable, Category = "Input")
    virtual void CancelRebinding();
    
    // Confirm the new key binding
    UFUNCTION(BlueprintCallable, Category = "Input")
    virtual void ConfirmRebinding();

    UFUNCTION(BlueprintPure, Category = "Input")
    bool IsListeningForInput() const { return bIsListeningForInput; }
    
    // Get the name of the current key binding
    UFUNCTION(BlueprintCallable, Category = "Input")
    FText GetCurrentKeyBindingText() const;
    
    // Get the name of the input action being rebound
    UFUNCTION(BlueprintCallable, Category = "Input")
    FText GetActionNameText() const;
    
    // Event dispatched when rebinding is complete
    UPROPERTY(BlueprintAssignable, Category = "Input")
    FOnRebindingComplete OnRebindingComplete;
    
    // Event dispatched when a key conflict is detected
    UPROPERTY(BlueprintAssignable, Category = "Input")
    FOnKeyConflictDetected OnKeyConflictDetected;

protected:
    // Override keyboard input to capture key presses
    virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
    
    // Override mouse input to capture mouse button presses
    virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

    virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

    // Protected so visual subclasses can add cancel/timeout behavior without
    // reimplementing the framework's conflict and persistence logic.
    bool bIsListeningForInput = false;

private:
    // The input action being rebound
    UPROPERTY()
    UInputAction* TargetInputAction;
    
    UPROPERTY(Transient) FEFInputBindingTarget Target;
    
    UPROPERTY(Transient) FEFInputBindingTarget CapturedTarget;
    UPROPERTY(Transient) FInputChord SelectedChord;
    TWeakObjectPtr<UEFLocalInputBindings> CaptureOwner;
    FString CaptureProfile;
    FPlatformUserId CaptureUser;
    uint32 CaptureRevision = 0;

    bool IsCaptureCurrent(UEFLocalInputBindings* Local) const;
    bool AcceptsEvent(const FInputEvent& Event) const;
    
    UEFLocalInputBindings* Bindings() const;
    UPROPERTY(Transient) FEFInputRebindConflict PendingConflict;
    
    // Handle a new key selection
    void HandleKeySelected(const FKey& SelectedKey, const FInputEvent& Event);
};
