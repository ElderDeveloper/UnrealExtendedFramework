// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Settings/Examples/EFInputSettings.h"

void UEFModularSettingsInput::Apply_Implementation()
{
	auto* Controller = EFInputSettingsHelper::GetFirstLocalPlayerController(this);
	if (Controller && CurrentKey.IsValid() && !ApplyToPlayer(Controller->GetLocalPlayer(), CurrentKey))
	{
		UE_LOG(LogTemp, Warning, TEXT("Cannot apply %s. Check the local player's mappable row, slot, profile and conflicts."),
			*GetNameSafe(InputAction.Get()));
	}
}

bool UEFModularSettingsInput::ApplyToPlayer(ULocalPlayer* Player, const FKey& Key)
{
	if (!Player || !InputAction || !Key.IsValid()) return false;
	auto* Bindings = Player->GetSubsystem<UEFLocalInputBindings>();
	auto* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	auto* User = Input ? Input->GetUserSettings() : nullptr;
	if (!User || !Bindings || Bindings->IsEditingBindings()) return false;
	if (MappingContext && !Bindings->RegisterChordContext(MappingContext)) return false;
	auto Target = BindingTarget;
	if (!Bindings->ResolveTarget(InputAction, MappingContext, Target)) return false;
	const auto Existing = Bindings->GetBindingChord(Target);
	if (Existing.Key == Key) return true;
	if (Existing.bShift || Existing.bCtrl || Existing.bAlt || Existing.bCmd) return false;
	return Bindings->SetBinding(Target, Key, false);
}
