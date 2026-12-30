// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/InputChord.h"
#include "EFInputBindingSubsystem.h"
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
    UPROPERTY(BlueprintReadOnly, Category = "Input") FInputChord OriginalChord;
    UPROPERTY(BlueprintReadOnly, Category = "Input") FInputChord RequestedChord;
    UPROPERTY(Transient) FGuid Id;
};

struct FEFLocalBindingState;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEFLocalBindingsChanged);

/** Player-scoped Enhanced Input access. Widget owners never fall back to player zero. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFLocalInputBindings : public ULocalPlayerSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

    UPROPERTY(BlueprintAssignable, Category = "Input")
    FEFLocalBindingsChanged OnBindingsChanged;

    UFUNCTION(BlueprintPure, Category = "Input")
    FString GetActiveKeyProfileId() const;

    UFUNCTION(BlueprintPure, Category = "Input|Profiles")
    TArray<FEFInputKeyProfileInfo> GetAvailableKeyProfiles() const;

    UFUNCTION(BlueprintCallable, Category = "Input|Profiles")
    bool CreateKeyProfile(const FString& ProfileId, const FText& DisplayName, bool bSetAsActive = true, bool bSaveImmediately = true);

    UFUNCTION(BlueprintCallable, Category = "Input|Profiles")
    bool SetActiveKeyProfile(const FString& ProfileId, bool bSaveImmediately = true);

    /** While editing, only this service sees staged changes. A different active profile invalidates Apply. */
    UFUNCTION(BlueprintCallable, Category = "Input|Editing")
    bool BeginBindingEdit();

    UFUNCTION(BlueprintCallable, Category = "Input|Editing")
    bool ApplyBindingEdit(bool bSaveImmediately = true);

    UFUNCTION(BlueprintCallable, Category = "Input|Editing")
    void DiscardBindingEdit();

    UFUNCTION(BlueprintPure, Category = "Input|Editing")
    bool IsEditingBindings() const;

    UFUNCTION(BlueprintCallable, Category = "Input|Editing")
    bool SaveBindings();

    UFUNCTION(BlueprintCallable, Category = "Input|Editing")
    void SetReservedKeys(const TArray<FKey>& Keys);

    UFUNCTION(BlueprintPure, Category = "Input|Editing")
    bool IsReservedKey(FKey Key) const { return ReservedKeys.Contains(Key); }

    /** Verify that the mapping has an implicit Extended Binding Chord trigger without modifying shared contexts. */
    UFUNCTION(BlueprintCallable, Category = "Input|Chords")
    bool RegisterChordContext(UInputMappingContext* Context);

    UFUNCTION(BlueprintPure, Category = "Input|Chords")
    FInputChord GetBindingChord(const FEFInputBindingTarget& Target) const;

    UFUNCTION(BlueprintCallable, Category = "Input|Chords")
    bool SetBindingChord(const FEFInputBindingTarget& Target, const FInputChord& Chord, bool bSaveImmediately = true);

    UFUNCTION(BlueprintCallable, Category = "Input|Chords")
    bool PrepareChordConflict(const FEFInputBindingTarget& Target, const FInputChord& Chord, FEFInputRebindConflict& Conflict);

    /** Runtime ignores pending edits until Apply. */
    uint8 GetAppliedModifiers(const FEFInputBindingTarget& Target) const;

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
    friend struct FEFLocalBindingState;
    bool FinishChanges(bool bSave);
    TSharedPtr<FEFLocalBindingState> State;
    UPROPERTY(Transient) TSet<FKey> ReservedKeys;
    bool bWriting = false;
    FString PendingProfile;
    int32 PendingUserId = INDEX_NONE;
    UPROPERTY(Transient) FEFInputRebindConflict Pending;
};
