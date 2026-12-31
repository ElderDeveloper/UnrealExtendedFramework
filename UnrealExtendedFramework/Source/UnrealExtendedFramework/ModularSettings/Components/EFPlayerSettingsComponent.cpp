// Copyright Moon Punch Games. All Rights Reserved.


#include "EFPlayerSettingsComponent.h"
#include "Assets/EFAssetLoading.h"

#include "Engine/ActorChannel.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/SaveGame/EFSettingsSaveGame.h"

const FString UEFPlayerSettingsComponent::OldSaveSlotName = TEXT("PlayerSettingsSave");
const FString UEFPlayerSettingsComponent::NewSaveSlotName = TEXT("EFPlayerSettings");
const int32 UEFPlayerSettingsComponent::SaveUserIndex = 0;

UEFPlayerSettingsComponent::UEFPlayerSettingsComponent() 
{
  PrimaryComponentTick.bCanEverTick = false;
  SetIsReplicatedByDefault(true);

  // The setting objects are registered on THIS component's subobject list, not the
  // owner's — a component may use the registered list even when its actor does not
  // (UActorChannel::ReplicateSubobject handles that case explicitly). Registering on
  // the owner instead ensures out unless every actor hosting this component also sets
  // the flag, and the registration would then be silently ignored.
  bReplicateUsingRegisteredSubObjectList = true;
}

UEFModularSettingsBase* UEFPlayerSettingsComponent::AddSettingFromTemplate_Local(UEFModularSettingsBase* Template) 
{
  if (!Template)
  {
    return nullptr;
  }

  if (!Template->SettingTag.IsValid()) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent] Template has invalid SettingTag. ""Outer=%s"),*GetNameSafe(Template->GetOuter()));
    return nullptr;
  }

  if (UEFModularSettingsBase* ExistingSetting = GetSettingByTag(Template->SettingTag)) 
  {
    // Already exists
    return ExistingSetting;
  }

  UEFModularSettingsBase* NewSetting = DuplicateObject<UEFModularSettingsBase>(Template, this);
  if (!NewSetting) 
  {
    return nullptr;
  }

  Settings.Add(NewSetting);

  // Only register as replicated subobject on server
  if (GetOwnerRole() == ROLE_Authority)
  {
    AddReplicatedSubObject(NewSetting);
  }

  // Same contract as UEFModularSettingsSubsystem::RegisterSetting - this is where a
  // setting builds its option list and binds its delegates. Callers apply the saved /
  // replicated value after this returns, so a dynamic list is populated in time.
  NewSetting->OnRegistered();

  OnSettingChanged.Broadcast(NewSetting);
  return NewSetting;
}

void UEFPlayerSettingsComponent::BeginPlay() 
{
  Super::BeginPlay();

  auto ConsumeTemplate = [this](UEFModularSettingsBase*Template) 
  {
    if (!Template || !Template->SettingTag.IsValid()) 
    {
      return;
    }

    // Track the definition on the server so clients/late-joiners also create
    // the object.
    if (GetOwnerRole() == ROLE_Authority) 
    {
      bool bExists = false;
      for (const FEFPlayerSettingDefinition &Def : SettingDefinitions) 
      {
        if (Def.Tag == Template->SettingTag) 
        {
          bExists = true;
          break;
        }
      }

      if (!bExists)
      {
        FEFPlayerSettingDefinition NewDef;
        NewDef.Tag = Template->SettingTag;
        NewDef.Template = Template;
        NewDef.CurrentValue = Template->GetValueAsString();
        if (const UEFModularSettingsMultiSelect* MultiTemplate = Cast<UEFModularSettingsMultiSelect>(Template))
        {
          NewDef.LockedOptions = MultiTemplate->GetLockedOptions();
        }
        SettingDefinitions.Add(NewDef);
      }
    }

    AddSettingFromTemplate_Local(Template);
  };

  // Only create settings from templates on the server (authority).
  // On clients, OTHER players' settings arrive via replication (OnRep_SettingDefinitions,
  // OnRep_RuntimeSettingDefinitions, and OnRep_Settings). Creating local copies here
  // would produce default-value objects that interfere with the replicated subobjects,
  // causing late-joiners to see stale defaults instead of the server's current values.
  if (GetOwnerRole() == ROLE_Authority)
  {
    // Project containers
    if (const UEFModularProjectSettings* ProjectSettings = GetDefault<UEFModularProjectSettings>()) 
    {
      for (const TSoftObjectPtr<UEFModularSettingsContainer>& ContainerPtr : ProjectSettings->PlayerSettingsContainers) 
      {
        if (UEFModularSettingsContainer* Container = EFAssets::Resolve(ContainerPtr, TEXT("Settings.Player")))
        {
          for (UEFModularSettingsBase* Template : Container->Settings) 
          {
            ConsumeTemplate(Template);
          }
        }
      }
    }

    for (UEFModularSettingsBase* Template : DefaultSettings) 
    {
      ConsumeTemplate(Template);
    }
  }

  // --- Deferred load: check if we can identify the local player now ---
  if (IsLocalPlayerComponent())
  {
    RefreshLocalPlayerSettings();
    LoadState = EPlayerSettingsLoadState::LoadingFromDisk;
    LoadPlayerSettings();
  }
  else
  {
    // PlayerState may not have replicated yet. Retry on a timer.
    LoadState = EPlayerSettingsLoadState::WaitingForOwner;
    OwnerRetryCount = 0;
    
    if (UWorld* World = GetWorld())
    {
      World->GetTimerManager().SetTimer(
        OwnerRetryTimer, this, &UEFPlayerSettingsComponent::RetryIdentifyOwner,
        0.1f, true); // Every 100ms
    }
  }
}

void UEFPlayerSettingsComponent::RetryIdentifyOwner()
{
  OwnerRetryCount++;
  
  if (IsLocalPlayerComponent())
  {
    // Found the local player — stop retrying and load
    if (UWorld* World = GetWorld())
    {
      World->GetTimerManager().ClearTimer(OwnerRetryTimer);
    }

    RefreshLocalPlayerSettings();
    LoadState = EPlayerSettingsLoadState::LoadingFromDisk;
    LoadPlayerSettings();
    return;
  }
  
  if (OwnerRetryCount >= MaxOwnerRetries)
  {
    // Give up — this component is not for the local player
    if (UWorld* World = GetWorld())
    {
      World->GetTimerManager().ClearTimer(OwnerRetryTimer);
    }
    
    LoadState = EPlayerSettingsLoadState::Ready;
    UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] Not local player component after %d retries. Skipping load."), OwnerRetryCount);
  }
}

void UEFPlayerSettingsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const 
{
  Super::GetLifetimeReplicatedProps(OutLifetimeProps);
  DOREPLIFETIME(UEFPlayerSettingsComponent, Settings);
  DOREPLIFETIME(UEFPlayerSettingsComponent, SettingDefinitions);
  DOREPLIFETIME(UEFPlayerSettingsComponent, RuntimeSettingDefinitions);
}

UEFModularSettingsBase* UEFPlayerSettingsComponent::GetSettingByTag(FGameplayTag Tag) const 
{
  for (auto Setting : Settings) 
  {
    if (Setting && Setting->SettingTag == Tag) 
    {
      return Setting;
    }
  }
  return nullptr;
}

TArray<UEFModularSettingsBase*> UEFPlayerSettingsComponent::GetSettingsByCategory(FName Category) const 
{
  TArray<UEFModularSettingsBase*> FoundSettings;
  for (auto Setting : Settings) 
  {
    if (Setting && Setting->ConfigCategory == Category) 
    {
      FoundSettings.Add(Setting);
    }
  }
  return FoundSettings;
}

bool UEFPlayerSettingsComponent::RequestUpdateSetting(FGameplayTag Tag, const FString &NewValue, bool bFromLoad)
{
  UEFModularSettingsBase *Setting = GetSettingByTag(Tag);

  if (GetOwnerRole() == ROLE_Authority)
  {
    // Authority path (listen-server host or dedicated server)
    if (!Setting || !Setting->RequestChange(NewValue))
    {
      return false;
    }

    if (!bFromLoad)
    {
      DropPendingLoadedValue(Tag);
    }

    Setting->Apply();
    OnSettingChanged.Broadcast(Setting);

    // Keep the definition's CurrentValue in sync so late-joiners get it.
    UpdateDefinitionCurrentValue(Tag, Setting->GetValueAsString());

    // Only save on explicit user changes, NOT during load
    if (!bFromLoad)
    {
      RequestSave();
    }

    return true;
  }

  // Client: run the pipeline locally first. RequestChange refreshes before it
  // validates, so any lock change the refresh discovers is forwarded to the
  // server (ServerSetOptionLocked) BEFORE the update below. Both RPCs are
  // reliable on the same channel, so the server validates against the
  // updated lock state.
  if (Setting)
  {
    if (!Setting->RequestChange(NewValue))
    {
      // Rejected locally (locked / unknown / out of range). Do not push a value
      // the server might accept against stale lock state.
      return false;
    }

    if (!bFromLoad)
    {
      DropPendingLoadedValue(Tag);
    }

    Setting->Apply();
    OnSettingChanged.Broadcast(Setting);

    // Only save on explicit user changes, NOT during load
    if (!bFromLoad)
    {
      RequestSave();
    }
  }

  // Send to server. When the setting does not exist locally yet, the server
  // still validates on its side, as before.
  ServerUpdateSetting(Tag, NewValue);
  return Setting != nullptr;
}

bool UEFPlayerSettingsComponent::ServerUpdateSetting_Validate(FGameplayTag Tag, const FString &NewValue) 
{
  // Reject obviously invalid tags; value validation is done against the
  // setting.
  return Tag.IsValid();
}

void UEFPlayerSettingsComponent::ServerUpdateSetting_Implementation(FGameplayTag Tag, const FString &NewValue)
{
  if (UEFModularSettingsBase *Setting = GetSettingByTag(Tag))
  {
    // RequestChange refreshes only when this machine owns the player's data
    // (never for a remote client), then validates against the replicated lock
    // state the owning client pushed up.
    if (Setting->RequestChange(NewValue))
    {
      Setting->Apply();
      OnSettingChanged.Broadcast(Setting);

      // Keep the definition's CurrentValue in sync so late-joiners get it.
      UpdateDefinitionCurrentValue(Tag, Setting->GetValueAsString());

      // For server/listen-server player: OnRep doesn't fire, so save here.
      // Uses coalescing to batch multiple updates.
      RequestSave();
    }
  }
}

void UEFPlayerSettingsComponent::RequestSetOptionLocked(FGameplayTag Tag, const FString &OptionValue, bool bLocked)
{
  // SetOptionLocked applies locally and forwards to the server off-authority.
  if (UEFModularSettingsMultiSelect *Setting = Cast<UEFModularSettingsMultiSelect>(GetSettingByTag(Tag)))
  {
    Setting->SetOptionLocked(OptionValue, bLocked);
  }
}

bool UEFPlayerSettingsComponent::ServerSetOptionLocked_Validate(FGameplayTag Tag, const FString &OptionValue, bool bLocked)
{
  return Tag.IsValid();
}

void UEFPlayerSettingsComponent::ServerSetOptionLocked_Implementation(FGameplayTag Tag, const FString &OptionValue, bool bLocked)
{
  if (UEFModularSettingsMultiSelect *Setting = Cast<UEFModularSettingsMultiSelect>(GetSettingByTag(Tag)))
  {
    // OnOptionLockChanged keeps the replicated definition in sync; LockedOptions
    // property replication updates every client's subobject instance.
    Setting->SetOptionLocked(OptionValue, bLocked);
  }
}

void UEFPlayerSettingsComponent::UpdateDefinitionLockedOptions(FGameplayTag Tag, const TArray<FString> &InLockedOptions)
{
  if (GetOwnerRole() != ROLE_Authority)
  {
    return;
  }

  for (FEFPlayerSettingDefinition &Def : SettingDefinitions)
  {
    if (Def.Tag == Tag)
    {
      Def.LockedOptions = InLockedOptions;
      return;
    }
  }
}

void UEFPlayerSettingsComponent::OnRep_Settings()
{
  // If we haven't loaded our saved values yet, don't broadcast server defaults
  // to the UI — they would be overwritten shortly anyway.
  if (LoadState < EPlayerSettingsLoadState::SyncingWithServer)
  {
    return;
  }

  for (auto Setting : Settings) 
  {
    if (Setting) 
    {
      OnSettingChanged.Broadcast(Setting);
    }
  }

  // Try to apply any pending values for newly replicated settings
  TryApplyPendingValues();

  // Replicated subobject instances arrive without machine-local state — for
  // the local player's component, recompute it (inventory locks, device lists).
  RefreshLocalPlayerSettings();
}

void UEFPlayerSettingsComponent::OnRep_SettingDefinitions() 
{
  // Build any missing settings from replicated definitions.
  for (const FEFPlayerSettingDefinition &Def : SettingDefinitions) 
  {
    if (!Def.Tag.IsValid()) 
    {
      continue;
    }

    if (GetSettingByTag(Def.Tag)) 
    {
      continue;
    }

    UEFModularSettingsBase* Template = EFAssets::Resolve(Def.Template, TEXT("Settings.Player"));
    if (!Template) 
    {
      UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent] Failed to load template for ""tag %s"),*Def.Tag.ToString());
      continue;
    }

    // Safety: ensure the loaded template tag matches the replicated tag.
    if (Template->SettingTag != Def.Tag) 
    {
      UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent] Template tag mismatch. Def=%s ""Template=%s"),*Def.Tag.ToString(), *Template->SettingTag.ToString());
    }

    AddSettingFromTemplate_Local(Template);
  }

  // Apply the server's current values from the replicated definitions.
  // This ensures late-joiners see the correct state even if subobject
  // property replication hasn't delivered the values yet.
  for (const FEFPlayerSettingDefinition &Def : SettingDefinitions) 
  {
    if (!Def.Tag.IsValid() || Def.CurrentValue.IsEmpty()) 
    {
      continue;
    }

    if (UEFModularSettingsBase* Setting = GetSettingByTag(Def.Tag))
    {
      if (Setting->GetValueAsString() != Def.CurrentValue)
      {
        Setting->SetValueFromString(Def.CurrentValue);
        Setting->Apply();
        OnSettingChanged.Broadcast(Setting);
      }
    }
  }

  // Apply the server's lock state. Like CurrentValue above, this covers
  // instances built locally from definitions, which subobject property
  // replication of LockedOptions never reaches.
  for (const FEFPlayerSettingDefinition &Def : SettingDefinitions)
  {
    if (!Def.Tag.IsValid())
    {
      continue;
    }

    if (UEFModularSettingsMultiSelect* MultiSetting = Cast<UEFModularSettingsMultiSelect>(GetSettingByTag(Def.Tag)))
    {
      MultiSetting->SetLockedOptions(Def.LockedOptions);
    }
  }

  // Try to apply pending values to any newly created settings
  TryApplyPendingValues();

  // Newly created settings need their machine-local refresh (inventory locks,
  // device lists) when this is the local player's component.
  RefreshLocalPlayerSettings();
}

UEFModularSettingsBool *UEFPlayerSettingsComponent::AddBoolSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,bool DefaultValue, bool InitialValue) 
{
  if (!Tag.IsValid()) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent::AddBoolSetting] Invalid tag ""provided."));
    return nullptr;
  }

  // Check if setting already exists
  if (UEFModularSettingsBool*Existing = Cast<UEFModularSettingsBool>(GetSettingByTag(Tag))) 
  {
    return Existing;
  }

  // Only server can create new settings
  if (GetOwnerRole() != ROLE_Authority) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent::AddBoolSetting] Only server can ""create settings."));
    return nullptr;
  }

  // Create the runtime definition that will be replicated to clients
  FEFRuntimeSettingDefinition Def;
  Def.Tag = Tag;
  Def.DisplayName = DisplayName;
  Def.ConfigCategory = ConfigCategory;
  Def.SettingType = 0; // Bool
  Def.BoolDefaultValue = DefaultValue;
  Def.BoolValue = InitialValue;
  RuntimeSettingDefinitions.Add(Def);

  // Create the setting locally on server
  UEFModularSettingsBool* NewSetting = Cast<UEFModularSettingsBool>(CreateSettingFromRuntimeDefinition(Def));

  return NewSetting;
}

UEFModularSettingsFloat *UEFPlayerSettingsComponent::AddFloatSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,float DefaultValue, float InitialValue, float Min, float Max) 
{
  if (!Tag.IsValid()) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent::AddFloatSetting] Invalid tag ""provided."));
    return nullptr;
  }

  // Check if setting already exists
  if (UEFModularSettingsFloat*Existing = Cast<UEFModularSettingsFloat>(GetSettingByTag(Tag))) 
  {
    return Existing;
  }

  // Only server can create new settings
  if (GetOwnerRole() != ROLE_Authority) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent::AddFloatSetting] Only server can ""create settings."));
    return nullptr;
  }

  // Create the runtime definition that will be replicated to clients
  FEFRuntimeSettingDefinition Def;
  Def.Tag = Tag;
  Def.DisplayName = DisplayName;
  Def.ConfigCategory = ConfigCategory;
  Def.SettingType = 1; // Float
  Def.FloatDefaultValue = DefaultValue;
  Def.FloatMin = Min;
  Def.FloatMax = Max;
  Def.FloatValue = FMath::Clamp(InitialValue, Min, Max);
  RuntimeSettingDefinitions.Add(Def);

  // Create the setting locally on server
  UEFModularSettingsFloat*NewSetting = Cast<UEFModularSettingsFloat>(CreateSettingFromRuntimeDefinition(Def));

  return NewSetting;
}

UEFModularSettingsMultiSelect* UEFPlayerSettingsComponent::AddMultiSelectSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,const TArray<FString> &Values, const TArray<FText> &ValueDisplayNames,int32 DefaultIndex, int32 InitialIndex) 
{
  if (!Tag.IsValid()) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent::AddMultiSelectSetting] Invalid ""tag provided."));
    return nullptr;
  }

  // Check if setting already exists
  if (UEFModularSettingsMultiSelect *Existing = Cast<UEFModularSettingsMultiSelect>(GetSettingByTag(Tag))) 
  {
    return Existing;
  }

  // Only server can create new settings
  if (GetOwnerRole() != ROLE_Authority) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent::AddMultiSelectSetting] Only ""server can create settings."));
    return nullptr;
  }

  // Create the runtime definition that will be replicated to clients
  FEFRuntimeSettingDefinition Def;
  Def.Tag = Tag;
  Def.DisplayName = DisplayName;
  Def.ConfigCategory = ConfigCategory;
  Def.SettingType = 2; // MultiSelect
  Def.MultiSelectValues = Values;
  Def.MultiSelectDisplayNames = ValueDisplayNames;
  Def.MultiSelectDefaultValue = Values.IsValidIndex(DefaultIndex) ? Values[DefaultIndex] : TEXT("");
  Def.MultiSelectIndex = Values.IsValidIndex(InitialIndex) ? InitialIndex : 0;
  RuntimeSettingDefinitions.Add(Def);

  // Create the setting locally on server
  UEFModularSettingsMultiSelect* NewSetting = Cast<UEFModularSettingsMultiSelect>(CreateSettingFromRuntimeDefinition(Def));

  return NewSetting;
}

UEFModularSettingsBase* UEFPlayerSettingsComponent::CreateSettingFromRuntimeDefinition(const FEFRuntimeSettingDefinition &Def) 
{
  if (!Def.Tag.IsValid()) 
  {
    return nullptr;
  }

  // Already exists?
  if (UEFModularSettingsBase *ExistingSetting = GetSettingByTag(Def.Tag)) 
  {
    return ExistingSetting;
  }

  UEFModularSettingsBase* NewSetting = nullptr;

  switch (Def.SettingType) 
  {
  case 0: // Bool
  {
    UEFModularSettingsBool* BoolSetting = NewObject<UEFModularSettingsBool>(this);
    BoolSetting->SettingTag = Def.Tag;
    BoolSetting->DisplayName = Def.DisplayName;
    BoolSetting->ConfigCategory = Def.ConfigCategory;
    BoolSetting->DefaultValue = Def.BoolDefaultValue;
    BoolSetting->Value = Def.BoolValue;
    NewSetting = BoolSetting;
  } break;

  case 1: // Float
  {
    UEFModularSettingsFloat* FloatSetting = NewObject<UEFModularSettingsFloat>(this);
    FloatSetting->SettingTag = Def.Tag;
    FloatSetting->DisplayName = Def.DisplayName;
    FloatSetting->ConfigCategory = Def.ConfigCategory;
    FloatSetting->DefaultValue = Def.FloatDefaultValue;
    FloatSetting->Min = Def.FloatMin;
    FloatSetting->Max = Def.FloatMax;
    FloatSetting->Value = Def.FloatValue;
    NewSetting = FloatSetting;
  } break;

  case 2: // MultiSelect
  {
    UEFModularSettingsMultiSelect* MultiSetting = NewObject<UEFModularSettingsMultiSelect>(this);
    MultiSetting->SettingTag = Def.Tag;
    MultiSetting->DisplayName = Def.DisplayName;
    MultiSetting->ConfigCategory = Def.ConfigCategory;
    MultiSetting->Values = Def.MultiSelectValues;
    MultiSetting->DisplayNames = Def.MultiSelectDisplayNames;
    MultiSetting->DefaultValue = Def.MultiSelectDefaultValue;
    MultiSetting->SelectedIndex = Def.MultiSelectIndex;
    NewSetting = MultiSetting;
  } break;
  }

  if (NewSetting) 
  {
    Settings.Add(NewSetting);

    // Only register as replicated subobject on server
    if (GetOwnerRole() == ROLE_Authority)
    {
      AddReplicatedSubObject(NewSetting);
    }

    NewSetting->OnRegistered();

    OnSettingChanged.Broadcast(NewSetting);
  }

  return NewSetting;
}

void UEFPlayerSettingsComponent::OnRep_RuntimeSettingDefinitions() 
{
  // Build any missing settings from replicated runtime definitions.
  for (const FEFRuntimeSettingDefinition& Def : RuntimeSettingDefinitions) 
  {
    if (!Def.Tag.IsValid())
    {
      continue;
    }

    if (GetSettingByTag(Def.Tag)) 
    {
      continue;
    }

    CreateSettingFromRuntimeDefinition(Def);
  }

  // Try to apply pending values to any newly created settings
  TryApplyPendingValues();

  // Newly created settings need their machine-local refresh (inventory locks,
  // device lists) when this is the local player's component.
  RefreshLocalPlayerSettings();
}

// ============================================================================
// Persistence Methods
// ============================================================================

bool UEFPlayerSettingsComponent::IsLocalPlayerComponent() const 
{
  // Check if this component is attached to the local player's PlayerState
  AActor* Owner = GetOwner();
  if (!Owner) 
  {
    return false;
  }

  // Check if owner is a PlayerState
  if (APlayerState* PS = Cast<APlayerState>(Owner)) 
  {
    // Get the local player controller
    if (UWorld* World = GetWorld()) 
    {
      APlayerController* LocalPC = World->GetFirstPlayerController();
      if (LocalPC && LocalPC->PlayerState == PS) 
      {
        return true;
      }
    }
  }

  // Check if owner is a PlayerController
  if (APlayerController* PC = Cast<APlayerController>(Owner)) 
  {
    return PC->IsLocalController();
  }

  // Check if owner is a Pawn with a local controller
  if (APawn* Pawn = Cast<APawn>(Owner)) 
  {
    AController* Controller = Pawn->GetController();
    if (APlayerController* PC = Cast<APlayerController>(Controller)) 
    {
      return PC->IsLocalController();
    }
  }

  return false;
}

FString UEFPlayerSettingsComponent::GetPlayerSettingsSaveSlotName() const 
{
  return NewSaveSlotName;
}

// ============================================================================
// Save Coalescing
// ============================================================================

void UEFPlayerSettingsComponent::RequestSave()
{
  // Only save for local player
  if (!IsLocalPlayerComponent())
  {
    return;
  }

  bSavePending = true;

  // Reset the coalescing timer — actual save happens after 0.5s of inactivity
  if (UWorld* World = GetWorld())
  {
    World->GetTimerManager().ClearTimer(SaveCoalesceTimer);
    World->GetTimerManager().SetTimer(
      SaveCoalesceTimer, this, &UEFPlayerSettingsComponent::ExecutePendingSave,
      0.5f, false);
  }
}

void UEFPlayerSettingsComponent::ExecutePendingSave()
{
  if (!bSavePending)
  {
    return;
  }

  bSavePending = false;
  SavePlayerSettings();
}

void UEFPlayerSettingsComponent::SavePlayerSettings() 
{
  // Only save for local player
  if (!IsLocalPlayerComponent()) 
  {
    return;
  }

  UEFSettingsSaveGame* SaveGameInstance = Cast<UEFSettingsSaveGame>(UGameplayStatics::CreateSaveGameObject(UEFSettingsSaveGame::StaticClass()));

  if (!SaveGameInstance) 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent] Failed to create save game object."));
    return;
  }

  // Write ONLY player settings — no read-modify-write of other data
  SaveGameInstance->PlayerSettings.Empty();
  for (UEFModularSettingsBase* Setting : Settings)
  {
    if (Setting && Setting->SettingTag.IsValid())
    {
      SaveGameInstance->PlayerSettings.Add(Setting->SettingTag,Setting->GetValueToSave());
    }
  }

  // A value loaded from disk that this session has not applied yet is still the player's
  // choice. Writing the default the setting shows in its place would lose it for good.
  for (const TPair<FGameplayTag, FString>& Pending : PendingLoadedValues)
  {
    SaveGameInstance->PlayerSettings.Add(Pending.Key, Pending.Value);
  }

  // Write to disk using the dedicated player settings slot
  if (UGameplayStatics::SaveGameToSlot(SaveGameInstance,GetPlayerSettingsSaveSlotName(),SaveUserIndex)) 
  {
    UE_LOG(LogTemp, Log,TEXT("[UEFPlayerSettingsComponent] Saved %d player settings to ""slot: %s"),SaveGameInstance->PlayerSettings.Num(),*GetPlayerSettingsSaveSlotName());
  } 
  else 
  {
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent] Failed to save player settings."));
  }
}

// ============================================================================
// Load + Deferred Application
// ============================================================================

bool UEFPlayerSettingsComponent::TryMigrateFromOldSaveFormat()
{
  // Check if old shared save slot exists and has player data
  if (!UGameplayStatics::DoesSaveGameExist(OldSaveSlotName, SaveUserIndex))
  {
    return false;
  }

  UEFSettingsSaveGame* OldSave = Cast<UEFSettingsSaveGame>(
    UGameplayStatics::LoadGameFromSlot(OldSaveSlotName, SaveUserIndex));

  if (!OldSave || OldSave->PlayerSettings.Num() == 0)
  {
    return false;
  }

  UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] Migrating %d settings from old save format (%s -> %s)"),
    OldSave->PlayerSettings.Num(), *OldSaveSlotName, *NewSaveSlotName);

  // Copy player settings into pending values map
  PendingLoadedValues = OldSave->PlayerSettings;

  return true;
}

void UEFPlayerSettingsComponent::LoadPlayerSettings() 
{
  // Only load for local player
  if (!IsLocalPlayerComponent()) 
  {
    return;
  }

  LoadState = EPlayerSettingsLoadState::LoadingFromDisk;

  // Try new save slot first
  if (UGameplayStatics::DoesSaveGameExist(GetPlayerSettingsSaveSlotName(), SaveUserIndex))
  {
    UEFSettingsSaveGame* LoadedGame = Cast<UEFSettingsSaveGame>(
      UGameplayStatics::LoadGameFromSlot(GetPlayerSettingsSaveSlotName(), SaveUserIndex));

    if (LoadedGame)
    {
      PendingLoadedValues = LoadedGame->PlayerSettings;
      UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] Loaded %d pending values from slot: %s"),
        PendingLoadedValues.Num(), *GetPlayerSettingsSaveSlotName());
    }
    else
    {
      UE_LOG(LogTemp, Warning, TEXT("[UEFPlayerSettingsComponent] Failed to load player settings from slot: %s"),
        *GetPlayerSettingsSaveSlotName());
    }
  }
  else if (!TryMigrateFromOldSaveFormat())
  {
    UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] No saved player settings found. Using defaults."));
  }

  // Try to apply whatever we can right now
  LoadState = EPlayerSettingsLoadState::SyncingWithServer;
  TryApplyPendingValues();

  // If all pending values were applied, we're done
  if (PendingLoadedValues.Num() == 0)
  {
    LoadState = EPlayerSettingsLoadState::Ready;
  }
  // Otherwise, remaining values will be applied as settings arrive via OnRep
}

void UEFPlayerSettingsComponent::TryApplyPendingValues()
{
  if (PendingLoadedValues.Num() == 0)
  {
    return;
  }

  if (!IsLocalPlayerComponent())
  {
    return;
  }

  // A copy: applying a value broadcasts OnSettingChanged, and a listener may change the
  // pending map (a player's own choice drops its entry) while this loop is walking it.
  const TMap<FGameplayTag, FString> Snapshot = PendingLoadedValues;
  int32 AppliedCount = 0;

  for (const TPair<FGameplayTag, FString>& Pair : Snapshot)
  {
    const FString* StillPending = PendingLoadedValues.Find(Pair.Key);
    if (!StillPending || *StillPending != Pair.Value)
    {
      continue;
    }

    UEFModularSettingsBase* Setting = GetSettingByTag(Pair.Key);
    if (!Setting)
    {
      continue;
    }

    // Not yet (an option locked until this machine knows what the player owns). Applying it
    // would reset the setting to its default, and the save after the load would then write
    // that default to disk. Kept pending; a lock change retries it.
    if (!Setting->CanApplyLoadedValue(Pair.Value))
    {
      UE_LOG(LogTemp, Verbose, TEXT("[UEFPlayerSettingsComponent] Holding saved value '%s' for %s until the setting can take it."),
        *Pair.Value, *Pair.Key.ToString());
      continue;
    }

    // Removed before applying, so nothing the apply broadcasts to sees it as still pending.
    PendingLoadedValues.Remove(Pair.Key);

    // Apply the saved value locally
    Setting->SetValueFromString(Pair.Value);
    Setting->SaveCurrentValue();
    Setting->ClearDirty();

    // Send RPC to server with bFromLoad=true to prevent circular save
    RequestUpdateSetting(Pair.Key, Pair.Value, /*bFromLoad=*/true);

    ++AppliedCount;
  }

  if (AppliedCount > 0)
  {
    UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] Applied %d pending values. %d remaining."),
      AppliedCount, PendingLoadedValues.Num());
  }

  // Transition to Ready once all pending values are applied
  if (PendingLoadedValues.Num() == 0 && LoadState == EPlayerSettingsLoadState::SyncingWithServer)
  {
    LoadState = EPlayerSettingsLoadState::Ready;
    
    // Save to the new slot (ensures migration is persisted)
    RequestSave();
  }
}

void UEFPlayerSettingsComponent::RetryPendingLoadedValuesNextTick()
{
  if (bPendingRetryScheduled || PendingLoadedValues.Num() == 0)
  {
    return;
  }

  UWorld* World = GetWorld();
  if (!World)
  {
    return;
  }

  bPendingRetryScheduled = true;
  World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
  {
    bPendingRetryScheduled = false;
    TryApplyPendingValues();
  }));
}

void UEFPlayerSettingsComponent::DropPendingLoadedValue(FGameplayTag Tag)
{
  if (PendingLoadedValues.Remove(Tag) == 0)
  {
    return;
  }

  if (PendingLoadedValues.Num() == 0 && LoadState == EPlayerSettingsLoadState::SyncingWithServer)
  {
    LoadState = EPlayerSettingsLoadState::Ready;
  }
}

void UEFPlayerSettingsComponent::RefreshLocalPlayerSettings()
{
  if (!IsLocalPlayerComponent())
  {
    return;
  }

  for (UEFModularSettingsBase* Setting : Settings)
  {
    if (Setting)
    {
      Setting->RefreshValues();
    }
  }
}

void UEFPlayerSettingsComponent::UpdateDefinitionCurrentValue(FGameplayTag Tag, const FString& NewValue)
{
  for (FEFPlayerSettingDefinition& Def : SettingDefinitions)
  {
    if (Def.Tag == Tag)
    {
      Def.CurrentValue = NewValue;
      return;
    }
  }
}
