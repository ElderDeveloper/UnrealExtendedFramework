// Copyright Moon Punch Games. All Rights Reserved.


#include "EFModularSettingsLibrary.h"
#include "EFSettingCommits.h"
#include "Engine/GameInstance.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetStringLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Components/EFPlayerSettingsComponent.h"
#include "UnrealExtendedFramework/ModularSettings/Components/EFWorldSettingsComponent.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

UEFModularSettingsBase* UEFModularSettingsLibrary::GetModularSetting(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	// Registered local settings can apply their siblings before the first world exists.
	// Keep Auto, Player and World resolution tied to the caller's actual world.
	if (Source == EEFSettingsSource::Local)
	{
		const auto* Setting = Cast<UEFModularSettingsBase>(WorldContextObject);
		if (Setting && IsValid(Setting->ModularSettingsSubsystem))
		{
			return Setting->ModularSettingsSubsystem->GetLocalSettingByTag(Tag);
		}
	}
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	if (!World) return nullptr;

	auto TryPlayer = [&]() -> UEFModularSettingsBase*
	{
		APlayerState* TargetPlayer = SpecificPlayer;
		if (!TargetPlayer)
		{
			// A split-screen widget may be constructed before its owner's PlayerState arrives.
			// Never read or write the other local player's settings while it waits.
			const auto* Widget = Cast<UUserWidget>(WorldContextObject);
			const auto* Controller = Widget ? Widget->GetOwningPlayer() : World->GetFirstPlayerController();
			if (Controller) TargetPlayer = Controller->PlayerState;
		}

		if (TargetPlayer)
		{
			if (UEFPlayerSettingsComponent* PlayerComp = TargetPlayer->FindComponentByClass<UEFPlayerSettingsComponent>())
			{
				return PlayerComp->GetSettingByTag(Tag);
			}
		}
		return nullptr;
	};

	auto TryWorld = [&]() -> UEFModularSettingsBase*
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			if (UEFWorldSettingsComponent* WorldComp = GS->FindComponentByClass<UEFWorldSettingsComponent>())
			{
				return WorldComp->GetSettingByTag(Tag);
			}
		}
		return nullptr;
	};

	auto TryLocal = [&]() -> UEFModularSettingsBase*
	{
		if (World->GetGameInstance())
		{
			if (UEFModularSettingsSubsystem* Subsystem = World->GetGameInstance()->GetSubsystem<UEFModularSettingsSubsystem>())
			{
				return Subsystem->GetLocalSettingByTag(Tag);
			}
		}
		return nullptr;
	};

	switch (Source)
	{
	case EEFSettingsSource::Local:
		return TryLocal();
	case EEFSettingsSource::World:
		return TryWorld();
	case EEFSettingsSource::Player:
		return TryPlayer();
	case EEFSettingsSource::Auto:
	default:
		if (UEFModularSettingsBase* Setting = TryPlayer()) return Setting;
		if (UEFModularSettingsBase* Setting = TryWorld()) return Setting;
		return TryLocal();
	}
}


bool UEFModularSettingsLibrary::HasModularSetting(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	return GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer) != nullptr;
}


bool UEFModularSettingsLibrary::GetModularBool(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsBool* Setting = Cast<UEFModularSettingsBool>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		return Setting->Value;
	}
	return false;
}


namespace
{
	// Routes a change through the scope that owns the setting. Player and World
	// settings go through their component so the value replicates; Local
	// settings are changed in place and persisted by the subsystem. Every path
	// checks the value as UEFModularSettingsBase::RequestChange does (refresh ->
	// validate), so lock and range checks behave identically across scopes.
	//
	// Without bApplyImmediately the change waits for the subsystem's
	// ApplyAllChanges: a Local setting has the new value already and is dirty, a
	// Player or World one keeps the old value until then (GetShownValue).
	bool ChangeModularSetting(const UObject* WorldContextObject, UEFModularSettingsBase* Setting, const FString& NewValue, bool bApplyImmediately)
	{
		if (!Setting)
		{
			return false;
		}

		if (UEFPlayerSettingsComponent* PlayerComp = Cast<UEFPlayerSettingsComponent>(Setting->GetOuter()))
		{
			return bApplyImmediately
				? PlayerComp->RequestUpdateSetting(Setting->SettingTag, NewValue)
				: PlayerComp->RequestPendingChange(Setting->SettingTag, NewValue);
		}

		if (UEFWorldSettingsComponent* WorldComp = Cast<UEFWorldSettingsComponent>(Setting->GetOuter()))
		{
			return bApplyImmediately
				? WorldComp->UpdateSettingValue(Setting->SettingTag, NewValue)
				: WorldComp->RequestPendingChange(Setting->SettingTag, NewValue);
		}

		FEFSettingCommits Commits;
		if (bApplyImmediately) Commits.TrackInstant(Setting);
		if (!Setting->RequestChange(NewValue))
		{
			return false;
		}

		if (bApplyImmediately)
		{
			Setting->SaveCurrentValue();
			Setting->RefreshAndApply();
			Setting->ClearDirty();
		}

		UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
		if (World && World->GetGameInstance())
		{
			if (UEFModularSettingsSubsystem* Subsystem = World->GetGameInstance()->GetSubsystem<UEFModularSettingsSubsystem>())
			{
				Subsystem->OnSettingsChanged.Broadcast(Setting);

				if (bApplyImmediately)
				{
					Subsystem->SaveConfirmedToDiskAsync();
					Commits.Publish(Subsystem);
				}
			}
		}

		return true;
	}
}


void UEFModularSettingsLibrary::SetModularBool(const UObject* WorldContextObject, FGameplayTag Tag, bool bValue, EEFSettingsSource Source, APlayerState* SpecificPlayer, bool bApplyImmediately)
{
	if (UEFModularSettingsBool* Setting = Cast<UEFModularSettingsBool>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		ChangeModularSetting(WorldContextObject, Setting, bValue ? TEXT("true") : TEXT("false"), bApplyImmediately);
	}
}


float UEFModularSettingsLibrary::GetModularFloat(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsFloat* Setting = Cast<UEFModularSettingsFloat>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		return Setting->Value;
	}
	return 0.0f;
}


void UEFModularSettingsLibrary::SetModularFloat(const UObject* WorldContextObject, FGameplayTag Tag, float Value, EEFSettingsSource Source, APlayerState* SpecificPlayer, bool bApplyImmediately)
{
	if (UEFModularSettingsFloat* Setting = Cast<UEFModularSettingsFloat>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		ChangeModularSetting(WorldContextObject, Setting, FString::SanitizeFloat(Value), bApplyImmediately);
	}
}


int32 UEFModularSettingsLibrary::GetModularSelectedIndex(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		return Setting->SelectedIndex;
	}
	return INDEX_NONE;
}


bool UEFModularSettingsLibrary::SetModularSelectedIndex(const UObject* WorldContextObject, FGameplayTag Tag, int32 Index, EEFSettingsSource Source, APlayerState* SpecificPlayer, bool bApplyImmediately)
{
	UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer));
	if (!Setting || !Setting->Values.IsValidIndex(Index))
	{
		return false;
	}

	// Already there, and no other choice waits to be confirmed.
	if (Setting->SelectedIndex == Index && Setting->GetShownValue() == Setting->Values[Index]
		&& !(bApplyImmediately && Setting->HasUnappliedChange()))
	{
		return true;
	}

	const FString Option = Setting->Values[Index];
	return ChangeModularSetting(WorldContextObject, Setting, Option, bApplyImmediately);
}


FString UEFModularSettingsLibrary::GetModularSelectedOption(const UObject* WorldContextObject, FGameplayTag Tag,EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		return Setting->GetValueAsString();
	}
	return TEXT("");
}


void UEFModularSettingsLibrary::AdjustModularIndex(const UObject* WorldContextObject, FGameplayTag Tag, int32 Amount, bool bWrap, EEFSettingsSource Source, APlayerState* SpecificPlayer, bool bApplyImmediately)
{
	UEFModularSettingsBase* SettingBase = GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer);
	if (UEFModularSettingsMultiSelect* MultiSelectSetting = Cast<UEFModularSettingsMultiSelect>(SettingBase))
	{
		const int32 NumOptions = MultiSelectSetting->Values.Num();
		if (!NumOptions || !Amount) return;

		// Visit at most one full turn, even for MIN_int32 or a single selectable option.
		// Start from the value on screen, which can be pending on the player or world.
		const int32 ShownIndex = MultiSelectSetting->GetShownIndex();
		const int32 CurrentIndex = ShownIndex != INDEX_NONE ? ShownIndex : MultiSelectSetting->SelectedIndex;
		const int32 Step = Amount > 0 ? 1 : -1;
		const int64 Steps = FMath::Abs(static_cast<int64>(Amount));
		TArray<int32, TInlineAllocator<16>> Choices;
		int64 Candidate = CurrentIndex;
		for (int32 Attempt = 0; Attempt < NumOptions; ++Attempt)
		{
			Candidate += Step;
			if (Candidate < 0 || Candidate >= NumOptions)
			{
				if (!bWrap) break;
				Candidate = Candidate < 0 ? NumOptions - 1 : 0;
			}
			const int32 Index = static_cast<int32>(Candidate);
			if (!MultiSelectSetting->IsIndexLocked(Index) && MultiSelectSetting->IsIndexOffered(Index))
			{
				Choices.Add(Index);
				if (Choices.Num() == Steps) break;
			}
		}
		if (Choices.IsEmpty()) return;

		const int32 NewIndex = bWrap ? Choices[static_cast<int32>((Steps - 1) % Choices.Num())] : Choices.Last();
		if (NewIndex != CurrentIndex)
		{
			SetModularSelectedIndex(WorldContextObject, Tag, NewIndex, Source, SpecificPlayer, bApplyImmediately);
		}
	}
}


TArray<FText> UEFModularSettingsLibrary::GetModularOptions(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		return Setting->DisplayNames;
	}
	return TArray<FText>();
}


TArray<FText> UEFModularSettingsLibrary::GetModularOfferedOptions(const UObject* WorldContextObject, FGameplayTag Tag, TArray<int32>& OutIndices, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	OutIndices.Reset();
	TArray<FText> Options;
	if (const UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		for (const int32 Index : Setting->GetOfferedIndices())
		{
			OutIndices.Add(Index);
			Options.Add(Setting->GetOptionText(Index));
		}
	}
	return Options;
}


bool UEFModularSettingsLibrary::IsModularSettingVisible(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	const UEFModularSettingsBase* Setting = GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer);
	return Setting && Setting->IsVisibleOnThisDevice();
}


bool UEFModularSettingsLibrary::IsModularSettingEditable(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	const UEFModularSettingsBase* Setting = GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer);
	return Setting && Setting->IsEditableOnThisDevice();
}


EEFSettingAvailability UEFModularSettingsLibrary::GetModularSettingAvailability(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	const UEFModularSettingsBase* Setting = GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer);
	return Setting ? Setting->GetAvailability() : EEFSettingAvailability::Hidden;
}


void UEFModularSettingsLibrary::ApplyModularSetting(const UObject* WorldContextObject, FGameplayTag Tag, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsBase* Setting = GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer))
	{
		Setting->RefreshAndApply();
	}
}


bool UEFModularSettingsLibrary::IsModularOptionLocked(const UObject* WorldContextObject, FGameplayTag Tag, int32 Index, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		return Setting->IsIndexLocked(Index);
	}
	return false;
}


void UEFModularSettingsLibrary::SetModularOptionLocked(const UObject* WorldContextObject, FGameplayTag Tag, int32 Index, bool bLocked, EEFSettingsSource Source, APlayerState* SpecificPlayer)
{
	if (UEFModularSettingsMultiSelect* Setting = Cast<UEFModularSettingsMultiSelect>(GetModularSetting(WorldContextObject, Tag, Source, SpecificPlayer)))
	{
		if (Setting->Values.IsValidIndex(Index))
		{
			// Player-scope locks route through the component so client calls reach
			// the server and replicate back to everyone, mirroring SetModularBool.
			if (UEFPlayerSettingsComponent* PlayerComp = Cast<UEFPlayerSettingsComponent>(Setting->GetOuter()))
			{
				PlayerComp->RequestSetOptionLocked(Tag, Setting->Values[Index], bLocked);
			}
			else
			{
				Setting->SetOptionLocked(Setting->Values[Index], bLocked);
			}
		}
	}
}
