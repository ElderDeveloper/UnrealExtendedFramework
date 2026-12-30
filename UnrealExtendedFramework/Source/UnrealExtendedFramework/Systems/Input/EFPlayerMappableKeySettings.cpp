// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFPlayerMappableKeySettings.h"

#include "Algo/StableSort.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "ModularSettings/Settings/InputBinding/EFInputTriggerBindingChord.h"
#include "Systems/Input/EFInputPromptModel.h"
#include "UserSettings/EnhancedInputUserSettings.h"

namespace EFInputPrompt
{
	static bool ResolveBinding(const FEnhancedActionKeyMapping& Mapping, const UEnhancedInputUserSettings* UserSettings,
		const UEFLocalInputBindings* Bindings, FEFInputPromptBinding& Binding)
	{
		const FName Name = Mapping.IsPlayerMappable() ? Mapping.GetMappingName() : NAME_None;
		const FEFInputBindingTarget* Gate = nullptr;
		for (const auto& Trigger : Mapping.Triggers)
		{
			if (const auto* Chord = Cast<UEFInputTriggerBindingChord>(Trigger.Get()))
			{
				if (Gate || Name.IsNone() || Chord->Target.MappingName != Name || !Chord->Target.ProfileId.IsEmpty()) return false;
				Gate = &Chord->Target;
			}
		}

		Binding.Target.MappingName = Name;
		const auto* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
		const FKeyMappingRow* Row = Profile && !Name.IsNone() ? Profile->FindKeyMappingRow(Name) : nullptr;
		if (!Row)
		{
			Binding.Target.Slot = EPlayerMappableKeySlot::Unspecified;
			Binding.Chord.Key = Mapping.Key;
			return true;
		}

		Binding.Target.ProfileId = UserSettings->GetActiveKeyProfileId();
		if (!ResolveRow(Row->Mappings, Mapping.Action, Mapping.Key, Gate, Binding)) return false;
		if (Gate && Bindings)
		{
			const auto Applied = Bindings->GetAppliedChord(Binding.Target);
			if (Applied.Key != Binding.Chord.Key) return false;
			Binding.Chord = Applied;
		}
		return true;
	}
}

FText UEFPlayerMappableKeySettings::GetPromptLabel() const
{
	return PromptLabel.IsEmpty() ? DisplayName : PromptLabel;
}

FName UEFPlayerMappableKeySettings::MakeMappingName(const FEnhancedActionKeyMapping* OwningActionKeyMapping) const
{
	if (!Name.IsNone() || !OwningActionKeyMapping || !OwningActionKeyMapping->Action)
	{
		return Super::MakeMappingName(OwningActionKeyMapping);
	}

	const UInputAction* Action = OwningActionKeyMapping->Action;
	if (const UPlayerMappableKeySettings* ActionSettings = Action->GetPlayerMappableKeySettings(); ActionSettings && ActionSettings != this)
	{
		const FName ActionMappingName = ActionSettings->GetMappingName();
		if (!ActionMappingName.IsNone())
		{
			return ActionMappingName;
		}
	}

	return Action->GetFName();
}

void EFInputPrompt::Collect(const UInputMappingContext* MappingContext, const UEnhancedInputUserSettings* UserSettings,
	ULocalPlayer* LocalPlayer, TArray<FEFInputPromptEntry>& OutPrompts, const FActionFilter* Filter)
{
	OutPrompts.Reset();

	if (!MappingContext)
	{
		return;
	}

	const auto* Bindings = LocalPlayer ? LocalPlayer->GetSubsystem<UEFLocalInputBindings>() : nullptr;

	for (const FEnhancedActionKeyMapping& Mapping : MappingContext->GetMappings())
	{
		if (!Mapping.Action || !Mapping.Key.IsValid() || (Filter && Mapping.Action != Filter->Action))
		{
			continue;
		}

		UEFPlayerMappableKeySettings* Settings = Mapping.GetPlayerMappableKeySettings<UEFPlayerMappableKeySettings>();
		if (Settings ? !Settings->bShowInPrompts : !Filter)
		{
			continue;
		}

		FEFInputPromptBinding Binding;
		if (!EFInputPrompt::ResolveBinding(Mapping, UserSettings, Bindings, Binding)) continue;
		const FKey& Current = Binding.Chord.Key;
		if (Filter && (!Filter->LiveKeys.Contains(Current) || !MatchesDevice(Current, Filter->Device))) continue;

		FEFInputPromptEntry* Entry = OutPrompts.FindByPredicate(
			[&Mapping](const FEFInputPromptEntry& Existing)
			{
				return Existing.Action == Mapping.Action;
			});

		if (!Entry)
		{
			Entry = &OutPrompts.AddDefaulted_GetRef();
			Entry->Action = Mapping.Action;
			Entry->Label = Settings ? Settings->GetPromptLabel() : FText::FromName(Mapping.Action->GetFName());
			Entry->Style = Settings ? Settings->PromptStyle : NAME_None;
			Entry->Order = Settings ? Settings->PromptOrder : 0;
			Entry->Settings = Settings;
		}

		Entry->Keys.AddUnique(Current);
		if (!Entry->Bindings.ContainsByPredicate([&Binding](const FEFInputPromptBinding& Existing)
			{ return Existing.Target == Binding.Target && Existing.Chord == Binding.Chord; }))
		{
			Entry->Bindings.Add(MoveTemp(Binding));
		}
	}

	// Stable, so actions with the same order keep their mapping order.
	Algo::StableSort(OutPrompts, [](const FEFInputPromptEntry& Left, const FEFInputPromptEntry& Right)
	{
		return Left.Order < Right.Order;
	});
}

void UEFPlayerMappableKeySettings::CollectInputPrompts(const UInputMappingContext* MappingContext,
	const UEnhancedInputUserSettings* UserSettings, TArray<FEFInputPromptEntry>& OutPrompts, ULocalPlayer* LocalPlayer)
{
	EFInputPrompt::Collect(MappingContext, UserSettings, LocalPlayer, OutPrompts);
}

bool UEFPlayerMappableKeySettings::GetActionInputPrompt(ULocalPlayer* LocalPlayer, const UInputMappingContext* MappingContext,
	const UInputAction* Action, FEFInputPromptEntry& OutPrompt)
{
	OutPrompt = {};
	if (!IsValid(LocalPlayer) || !IsValid(MappingContext) || !IsValid(Action)) return false;
	const auto* Input = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	const auto* Devices = LocalPlayer->GetSubsystem<UEFInputDeviceSubsystem>();
	if (!Input || !Devices || !Input->HasMappingContext(MappingContext)) return false;
	const EFInputPrompt::FActionFilter Filter{Action, Devices->GetCurrentInputDevice(), Input->QueryKeysMappedToAction(Action)};
	if (Filter.LiveKeys.IsEmpty()) return false;
	TArray<FEFInputPromptEntry> Prompts;
	EFInputPrompt::Collect(MappingContext, Input->GetUserSettings(), LocalPlayer, Prompts, &Filter);
	if (Prompts.IsEmpty()) return false;
	OutPrompt = MoveTemp(Prompts[0]);
	return true;
}
