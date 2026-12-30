// Copyright Moon Punch Games. All Rights Reserved.

#include "EFInputTriggerBindingChord.h"
#include "EFInputBindingModel.h"
#include "EnhancedPlayerInput.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"

ETriggerState UEFInputTriggerBindingChord::UpdateState_Implementation(const UEnhancedPlayerInput* PlayerInput,
    FInputActionValue ModifiedValue, float DeltaTime)
{
    if (!PlayerInput || !IsActuated(ModifiedValue)) return ETriggerState::None;
    const auto* PC = Cast<APlayerController>(PlayerInput->GetOuter());
    auto* Player = PC ? PC->GetLocalPlayer() : nullptr;
    auto* Bindings = Player ? Player->GetSubsystem<UEFLocalInputBindings>() : nullptr;
    if (!Bindings || Target.MappingName.IsNone()) return ETriggerState::None;
    const auto Held = [PC](FKey Left, FKey Right) { return PC->IsInputKeyDown(Left) || PC->IsInputKeyDown(Right); };
    const uint8 Mask = (Held(EKeys::LeftShift, EKeys::RightShift) ? 1 : 0) |
        (Held(EKeys::LeftControl, EKeys::RightControl) ? 2 : 0) |
        (Held(EKeys::LeftAlt, EKeys::RightAlt) ? 4 : 0) |
        (Held(EKeys::LeftCommand, EKeys::RightCommand) ? 8 : 0);
    // Plain input without any saved chords needs no profile lookup.
    const bool bMatches = Mask == 0 ? Bindings->GetAppliedModifiers(Target) == 0
        : EFInputBinding::MatchesHeldModifiers(Bindings->GetAppliedChord(Target), Mask);
    return bMatches ? ETriggerState::Triggered : ETriggerState::None;
}
