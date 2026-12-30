// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFLocalInputBindings.h"
#include "GameFramework/SaveGame.h"
#include "InputTriggers.h"
#include "EFInputTriggerBindingChord.generated.h"

/** Put on an individual player-mappable mapping. Supply its row, slot and hardware ID. */
UCLASS(meta = (DisplayName = "Extended Binding Chord"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputTriggerBindingChord : public UInputTrigger
{
    GENERATED_BODY()

public:
    /** Active profile is selected at runtime. Leave ProfileId blank. */
    UPROPERTY(EditAnywhere, Category = "Input") FEFInputBindingTarget Target;

    virtual ETriggerType GetTriggerType_Implementation() const override { return ETriggerType::Implicit; }
    virtual ETriggerState UpdateState_Implementation(const UEnhancedPlayerInput* PlayerInput,
        FInputActionValue ModifiedValue, float DeltaTime) override;
};

USTRUCT()
struct FEFStoredInputChord
{
    GENERATED_BODY()
    UPROPERTY() FEFInputBindingTarget Target;
    UPROPERTY() FKey Key;
    UPROPERTY() uint8 Modifiers = 0;
};

/** Enhanced Input owns the underlying keys. Only the chord requirement is additional state. */
UCLASS()
class UEFInputChordSave : public USaveGame
{
    GENERATED_BODY()
public:
    UPROPERTY() TArray<FEFStoredInputChord> Entries;
};
