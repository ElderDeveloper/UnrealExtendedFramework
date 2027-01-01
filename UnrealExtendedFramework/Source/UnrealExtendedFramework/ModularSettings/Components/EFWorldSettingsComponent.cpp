// Copyright Moon Punch Games. All Rights Reserved.


#include "EFWorldSettingsComponent.h"
#include "Assets/EFAssetLoading.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif

#include "EFSettingsList.h"
#include "Engine/ActorChannel.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"

UEFWorldSettingsComponent::UEFWorldSettingsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);

	// Settings are registered on THIS component's subobject list, not the owner's — a
	// component may use the registered list even when its actor does not. Registering on
	// the owner ensures out unless every host actor also sets the flag.
	bReplicateUsingRegisteredSubObjectList = true;
}

UEFModularSettingsBase* UEFWorldSettingsComponent::AddSettingFromTemplate_Local(UEFModularSettingsBase* Template)
{
	if (!Template)
	{
		return nullptr;
	}

	if (!Template->SettingTag.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[UEFWorldSettingsComponent] Template has invalid SettingTag. Outer=%s"), *GetNameSafe(Template->GetOuter()));
		return nullptr;
	}

	if (UEFModularSettingsBase* ExistingSetting = GetSettingByTag(Template->SettingTag))
	{
		return ExistingSetting;
	}

	UEFModularSettingsBase* NewSetting = DuplicateObject<UEFModularSettingsBase>(Template, this);
	if (!NewSetting)
	{
		return nullptr;
	}

	// Only the server's list replicates; see UEFPlayerSettingsComponent::AddNewSetting.
	if (GetOwnerRole() == ROLE_Authority)
	{
		Settings.Add(NewSetting);
		AddReplicatedSubObject(NewSetting);
	}
	else
	{
		LocalSettings.Add(NewSetting);
	}

	// Same contract as UEFModularSettingsSubsystem::RegisterSetting - this is where a
	// setting builds its option list and binds its delegates. Callers apply the saved /
	// replicated value after this returns, so a dynamic list is populated in time.
	NewSetting->OnRegistered();

	// What it starts with is what a revert goes back to.
	NewSetting->SaveCurrentValue();

	return NewSetting;
}

void UEFWorldSettingsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EFSettingsList::EndPlay(EFSettingsList::GetAll(Settings, LocalSettings), EndPlayReason);
	Super::EndPlay(EndPlayReason);
}

void UEFWorldSettingsComponent::BeginPlay()
{
	Super::BeginPlay();

	auto ConsumeTemplate = [this](UEFModularSettingsBase* Template)
	{
		if (!Template || !Template->SettingTag.IsValid())
		{
			return;
		}

		bool bExists = false;
		for (const FEFWorldSettingDefinition& Def : SettingDefinitions)
		{
			if (Def.Tag == Template->SettingTag)
			{
				bExists = true;
				break;
			}
		}

		if (!bExists)
		{
			FEFWorldSettingDefinition NewDef;
			NewDef.Tag = Template->SettingTag;
			NewDef.Template = Template;
			NewDef.CurrentValue = Template->GetValueAsString();
			if (const UEFModularSettingsMultiSelect* MultiTemplate = Cast<UEFModularSettingsMultiSelect>(Template))
			{
				NewDef.LockedOptions = MultiTemplate->GetLockedOptions();
			}
			SettingDefinitions.Add(NewDef);
		}

		AddSettingFromTemplate_Local(Template);
	};

	// Only create settings from templates on the server.
	// Clients receive the current world setting set through replicated definitions
	// and replicated subobjects; creating local defaults here causes late joiners
	// to read stale default values before the replicated state arrives.
	if (GetOwnerRole() == ROLE_Authority)
	{
		if (const UEFModularProjectSettings* ProjectSettings = GetDefault<UEFModularProjectSettings>())
			{
				for (const TSoftObjectPtr<UEFModularSettingsContainer>& ContainerPtr : ProjectSettings->WorldSettingsContainers)
				{
					if (UEFModularSettingsContainer* Container = EFAssets::Resolve(ContainerPtr, TEXT("Settings.World")))
					{
						for (UEFModularSettingsBase* Template : Container->Settings)
						{
							ConsumeTemplate(Template);
						}
					}
				}
			}

		for (UEFModularSettingsBase* DefaultSetting : DefaultSettings)
		{
			ConsumeTemplate(DefaultSetting);
		}
	}
}


void UEFWorldSettingsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UEFWorldSettingsComponent, Settings);
	DOREPLIFETIME(UEFWorldSettingsComponent, SettingDefinitions);
}


UEFModularSettingsBase* UEFWorldSettingsComponent::GetSettingByTag(FGameplayTag Tag) const
{
	return EFSettingsList::Find(Settings, LocalSettings, Tag);
}


TArray<UEFModularSettingsBase*> UEFWorldSettingsComponent::GetSettingsByCategory(FName Category) const
{
	return EFSettingsList::GetByCategory(Settings, LocalSettings, Category);
}


TArray<UEFModularSettingsBase*> UEFWorldSettingsComponent::GetAllSettings() const
{
	return EFSettingsList::GetAll(Settings, LocalSettings);
}

bool UEFWorldSettingsComponent::ValidatePendingChanges()
{
	return !HasPendingChanges() || (CanEditSettings() && PendingChanges.Validate(
		[this](const FGameplayTag& Tag) { return GetSettingByTag(Tag); }));
}

#if WITH_EDITOR
FString UEFWorldSettingsComponent::GetSourceAsset(FGameplayTag Tag) const
{
	for (const auto& Def : SettingDefinitions)
	{
		if (Def.Tag == Tag) return Def.Template.ToSoftObjectPath().GetAssetPath().ToString();
	}
	return {};
}
#endif

int32 UEFWorldSettingsComponent::FindSettingIndex(FGameplayTag Tag) const
{
	for (int32 i = 0; i < Settings.Num(); ++i)
	{
		if (Settings[i] && Settings[i]->SettingTag == Tag)
		{
			return i;
		}
	}
	return INDEX_NONE;
}


bool UEFWorldSettingsComponent::UpdateSettingValue(FGameplayTag Tag, const FString& NewValue)
{
	if (!CanEditSettings()) return false;

	UEFModularSettingsBase* Setting = GetSettingByTag(Tag);
	if (!Setting || !Setting->RequestChange(NewValue))
	{
		return false;
	}

	PendingChanges.Forget(Tag);
	Setting->RefreshAndApply();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const FString Previous = Setting->GetSavedValueAsString();
#endif
	Setting->SaveCurrentValue();
	UpdateDefinitionCurrentValue(Tag, Setting->GetValueAsString());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (!Setting->AreValuesEqual(Previous, Setting->GetSavedValueAsString()))
	{
		if (auto* Bus = UEFMessageSubsystem::Get(this))
			Bus->PublishFrom(this, EFFrameworkMessages::WorldSettingCommitted, FEFSettingCommittedMessage{ Tag });
	}
#endif
	if (IsValid(this) && IsValid(Setting)) OnSettingChanged.Broadcast(Setting);
	return true;
}


bool UEFWorldSettingsComponent::RequestPendingChange(FGameplayTag Tag, const FString& NewValue)
{
	UEFModularSettingsBase* Setting = CanEditSettings() ? GetSettingByTag(Tag) : nullptr;
	if (!Setting || !PendingChanges.Request(*Setting, NewValue))
	{
		return false;
	}

	// The value in effect has not changed, but what a row shows has.
	OnSettingChanged.Broadcast(Setting);
	return true;
}


void UEFWorldSettingsComponent::ApplyPendingChanges()
{
	PendingChanges.Apply(
		[this](const FGameplayTag& Tag) { return GetSettingByTag(Tag); },
		[this](const FGameplayTag& Tag, const FString& Value)
		{
			if (UpdateSettingValue(Tag, Value))
			{
				return true;
			}
			// The option may have been locked since staging. Refresh the row and keep its draft.
			OnSettingChanged.Broadcast(GetSettingByTag(Tag));
			return false;
		});
}


void UEFWorldSettingsComponent::RevertPendingChanges()
{
	for (const FGameplayTag& Tag : PendingChanges.Revert())
	{
		if (UEFModularSettingsBase* Setting = GetSettingByTag(Tag))
		{
			OnSettingChanged.Broadcast(Setting);
		}
	}
}


void UEFWorldSettingsComponent::RevertToPreviousSettings()
{
	PendingChanges.RevertToPrevious([this](const FGameplayTag& Tag, const FString& Value) { return UpdateSettingValue(Tag, Value); });
}


void UEFWorldSettingsComponent::OnRep_Settings()
{
	for (UEFModularSettingsBase* Setting : Settings)
	{
		// One that took its tag from an asset has none here; the setting built from its definition stands for it.
		if (Setting && Setting->SettingTag.IsValid())
		{
			OnSettingChanged.Broadcast(Setting);
		}
	}
}

void UEFWorldSettingsComponent::OnRep_SettingDefinitions()
{
	for (const FEFWorldSettingDefinition& Def : SettingDefinitions)
	{
		if (!Def.Tag.IsValid() || GetSettingByTag(Def.Tag))
		{
			continue;
		}

		UEFModularSettingsBase* Template = EFAssets::Resolve(Def.Template, TEXT("Settings.World"));
		if (!Template)
		{
			UE_LOG(LogTemp, Warning, TEXT("[UEFWorldSettingsComponent] Failed to load template for tag %s"), *Def.Tag.ToString());
			continue;
		}

		if (Template->SettingTag != Def.Tag)
		{
			UE_LOG(LogTemp, Warning, TEXT("[UEFWorldSettingsComponent] Template tag mismatch. Def=%s Template=%s"), *Def.Tag.ToString(), *Template->SettingTag.ToString());
		}

		AddSettingFromTemplate_Local(Template);
	}

	for (const FEFWorldSettingDefinition& Def : SettingDefinitions)
	{
		if (!Def.Tag.IsValid())
		{
			continue;
		}

		if (UEFModularSettingsBase* Setting = GetSettingByTag(Def.Tag))
		{
			// Covers instances built locally from definitions, which subobject
			// property replication never reaches.
			EFSettingsList::TakeDefinitionState(*Setting, Def.CurrentValue, Def.LockedOptions);
			OnSettingChanged.Broadcast(Setting);
		}
	}
}

void UEFWorldSettingsComponent::UpdateDefinitionCurrentValue(FGameplayTag Tag, const FString& NewValue)
{
	for (FEFWorldSettingDefinition& Def : SettingDefinitions)
	{
		if (Def.Tag == Tag)
		{
			Def.CurrentValue = NewValue;
			return;
		}
	}
}

void UEFWorldSettingsComponent::UpdateDefinitionLockedOptions(FGameplayTag Tag, const TArray<FString>& InLockedOptions)
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	for (FEFWorldSettingDefinition& Def : SettingDefinitions)
	{
		if (Def.Tag == Tag)
		{
			Def.LockedOptions = InLockedOptions;
			return;
		}
	}
}
