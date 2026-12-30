// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "UserSettings/EnhancedInputUserSettings.h"
#include "EFLocalInputBindings.generated.h"

class UInputAction;
class UInputMappingContext;

/** A row in one local player's Enhanced Input profile. An empty profile resolves to the active one. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFInputBindingTarget
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FName MappingName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") EPlayerMappableKeySlot Slot = EPlayerMappableKeySlot::First;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FString ProfileId;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input") FName HardwareDeviceId;

    bool operator==(const FEFInputBindingTarget& Other) const
    {
        return Slot == Other.Slot && MappingName == Other.MappingName && ProfileId == Other.ProfileId &&
            HardwareDeviceId == Other.HardwareDeviceId;
    }
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFInputRebindConflict
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Input") FEFInputBindingTarget Target;
    UPROPERTY(BlueprintReadOnly, Category = "Input") FEFInputBindingTarget Existing;
    UPROPERTY(BlueprintReadOnly, Category = "Input") TObjectPtr<UInputAction> TargetAction;
    UPROPERTY(BlueprintReadOnly, Category = "Input") TObjectPtr<UInputAction> ExistingAction;
    UPROPERTY(BlueprintReadOnly, Category = "Input") FKey OriginalKey;
    UPROPERTY(BlueprintReadOnly, Category = "Input") FKey RequestedKey;
    UPROPERTY(Transient) FGuid Id;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEFLocalBindingsChanged);

/** Player-scoped Enhanced Input access. Widget owners never fall back to player zero. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFLocalInputBindings : public ULocalPlayerSubsystem
{
    GENERATED_BODY()

public:
    UPROPERTY(BlueprintAssignable, Category = "Input")
    FEFLocalBindingsChanged OnBindingsChanged;

    UFUNCTION(BlueprintPure, Category = "Input")
    FString GetActiveKeyProfileId() const;

    /** Fill in the unique profile, mapping name and device. Ambiguous rows must be specified explicitly. */
    UFUNCTION(BlueprintCallable, Category = "Input")
    bool ResolveTarget(UInputAction* Action, UInputMappingContext* Context, UPARAM(ref) FEFInputBindingTarget& Target) const;

    UFUNCTION(BlueprintPure, Category = "Input")
    FKey GetBinding(const FEFInputBindingTarget& Target) const;

    /** Refuses a key in use. Use PrepareConflict and ResolveConflict to explicitly replace or swap. */
    UFUNCTION(BlueprintCallable, Category = "Input")
    bool SetBinding(const FEFInputBindingTarget& Target, FKey Key, bool bSaveImmediately = true);

    UFUNCTION(BlueprintCallable, Category = "Input")
    bool PrepareConflict(const FEFInputBindingTarget& Target, FKey Key, FEFInputRebindConflict& Conflict);

    UFUNCTION(BlueprintCallable, Category = "Input")
    bool ResolveConflict(const FEFInputRebindConflict& Conflict, bool bSwap, bool bSaveImmediately = true);

    UFUNCTION(BlueprintCallable, Category = "Input")
    void CancelConflict(const FEFInputRebindConflict& Conflict);

    const FEFInputRebindConflict& GetPendingConflict() const { return Pending; }
    void NotifyBindingsChanged();
    static EPlayerMappableKeySlot SlotForGroup(int32 Group);

private:
    UEnhancedInputUserSettings* Settings() const;
    bool bWriting = false;
    UPROPERTY(Transient) FEFInputRebindConflict Pending;
};
