// Copyright Moon Punch Games. All Rights Reserved.


#include "EFPlayerSettingsComponent.h"
#include "Assets/EFAssetLoading.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif

#include "EFPlayerSettingsStorage.h"
#include "EFSettingsList.h"
#include "Engine/ActorChannel.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/SaveGame/EFSettingsSaveGame.h"

const FString UEFPlayerSettingsComponent::OldSaveSlotName = TEXT("PlayerSettingsSave");
const FString UEFPlayerSettingsComponent::NewSaveSlotName = TEXT("EFPlayerSettings");

namespace EFPlayerSettingsPrivate
{
  // The replicated definition of a setting, in either of the component's lists.
  template <typename DefinitionType>
  static DefinitionType* FindDefinition(TArray<DefinitionType>& Definitions, const FGameplayTag& Tag)
  {
    return Definitions.FindByPredicate([&Tag](const DefinitionType& Def) { return Def.Tag == Tag; });
  }

  template <typename DefinitionType>
  static const DefinitionType* FindDefinition(const TArray<DefinitionType>& Definitions, const FGameplayTag& Tag)
  {
    return Definitions.FindByPredicate([&Tag](const DefinitionType& Def) { return Def.Tag == Tag; });
  }
}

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

  AddNewSetting(*NewSetting);
  return NewSetting;
}

void UEFPlayerSettingsComponent::AddNewSetting(UEFModularSettingsBase& NewSetting)
{
  // Only the server's list replicates. A client keeps what it builds in a list of its own: every update of the
  // replicated one makes it as long as the server's again, and what the client had added to it was lost.
  if (GetOwnerRole() == ROLE_Authority)
  {
    Settings.Add(&NewSetting);
    AddReplicatedSubObject(&NewSetting);
  }
  else
  {
    LocalSettings.Add(&NewSetting);
  }

  // Same contract as UEFModularSettingsSubsystem::RegisterSetting - this is where a
  // setting builds its option list and binds its delegates. Callers apply the saved /
  // replicated value after this returns, so a dynamic list is populated in time.
  NewSetting.OnRegistered();

  // What it starts with is what a revert goes back to.
  NewSetting.SaveCurrentValue();

  // On a client the player's controller is there before the settings are.
  if (NewSetting.bNeedsPlayerController && IsLocalPlayerComponent())
  {
    NewSetting.RefreshAndApply();
  }

  OnSettingChanged.Broadcast(&NewSetting);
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
  ReadSavedValuesOnce();
  if (bReadSavedValues)
  {
    // Read earlier when a setting changed another one while they were being created; the rest exist now.
    TryApplyPendingValues();
    return;
  }

  // A dedicated server has no local player.
  if (GetNetMode() == NM_DedicatedServer)
  {
    LoadState = EPlayerSettingsLoadState::Ready;
    return;
  }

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

void UEFPlayerSettingsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
  if (bSavePending || SlotGuard.HasPendingBackup())
  {
    WritePlayerSettings(/*bEndingPlay*/ true);
  }
  bSlotReadable = false;

  if (UWorld* World = GetWorld())
  {
    World->GetTimerManager().ClearTimer(OwnerRetryTimer);
  }
  CancelSaveTicker();

  EFSettingsList::EndPlay(GetAllSettings(), EndPlayReason);
  Super::EndPlay(EndPlayReason);
}

void UEFPlayerSettingsComponent::RetryIdentifyOwner()
{
  OwnerRetryCount++;

  // Found the local player: stops retrying and loads
  ReadSavedValuesOnce();
  if (bReadSavedValues)
  {
    return;
  }

  if (OwnerRetryCount == MaxOwnerRetries)
  {
    // Most likely another player's component, so nothing waits for a saved value any longer. The player this
    // machine belongs to can still turn up late (a long loading screen), hence a slow look from here on.
    LoadState = EPlayerSettingsLoadState::Ready;
    if (UWorld* World = GetWorld())
    {
      World->GetTimerManager().SetTimer(
        OwnerRetryTimer, this, &UEFPlayerSettingsComponent::RetryIdentifyOwner,
        SlowOwnerRetrySeconds, true);
    }
    UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] Not local player component after %d retries. Skipping load."), OwnerRetryCount);
  }
}

void UEFPlayerSettingsComponent::ReadSavedValuesOnce()
{
  if (bReadSavedValues || !HasBegunPlay() || ResolveLocalUserIndex() == INDEX_NONE)
  {
    return;
  }

  if (UWorld* World = GetWorld())
  {
    World->GetTimerManager().ClearTimer(OwnerRetryTimer);
  }

  RefreshLocalPlayerSettings();
  LoadPlayerSettings();

  // A saved value has been applied by now; a default that works on the controller has not.
  ApplyPlayerControllerSettings();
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
  return EFSettingsList::Find(Settings, LocalSettings, Tag);
}

TArray<UEFModularSettingsBase*> UEFPlayerSettingsComponent::GetAllSettings() const
{
  return EFSettingsList::GetAll(Settings, LocalSettings);
}

TArray<UEFModularSettingsBase*> UEFPlayerSettingsComponent::GetSettingsByCategory(FName Category) const 
{
  return EFSettingsList::GetByCategory(Settings, LocalSettings, Category);
}

bool UEFPlayerSettingsComponent::CanEditSettings() const
{
  return GetOwnerRole() == ROLE_Authority || IsLocalPlayerComponent();
}

bool UEFPlayerSettingsComponent::ValidatePendingChanges()
{
  return !HasPendingChanges() || (CanEditSettings() && PendingChanges.Validate(
    [this](const FGameplayTag& Tag) { return GetSettingByTag(Tag); }));
}

#if WITH_EDITOR
FString UEFPlayerSettingsComponent::GetSourceAsset(FGameplayTag Tag) const
{
  const auto* Def = EFPlayerSettingsPrivate::FindDefinition(SettingDefinitions, Tag);
  return Def ? Def->Template.ToSoftObjectPath().GetAssetPath().ToString() : FString();
}

bool UEFPlayerSettingsComponent::GetPersistedValue(FGameplayTag Tag, FString& OutValue) const
{
  const auto* Value = OwnsLoadedSettings() ? PersistedValues.Find(Tag) : nullptr;
  OutValue = Value ? *Value : FString();
  return Value != nullptr;
}
#endif

bool UEFPlayerSettingsComponent::RequestUpdateSetting(FGameplayTag Tag, const FString &InValue, bool bFromLoad)
{
  if (!CanEditSettings()) return false;

  // A copy, because the caller may hand over an entry of the option list, which RequestChange can rebuild.
  const FString NewValue = InValue;

  if (!bFromLoad)
  {
    ReadSavedValuesOnce();
  }

  UEFModularSettingsBase *Setting = GetSettingByTag(Tag);

  if (GetOwnerRole() == ROLE_Authority)
  {
    // Authority path (listen-server host or dedicated server)
    if (!Setting || !Setting->RequestChange(NewValue))
    {
      return false;
    }

    if (!bFromLoad) PendingChanges.Forget(Tag);
    FinishChange(*Setting, bFromLoad);
    return true;
  }

  // Client: run the pipeline locally first. RequestChange refreshes before it
  // validates, so any lock change the refresh discovers is forwarded to the
  // server (ServerSetOptionLocked) BEFORE the update below. Both RPCs are
  // reliable on the same channel, so the server validates against the
  // updated lock state.
  if (Setting && !Setting->RequestChange(NewValue))
  {
    // Rejected locally (locked / unknown / out of range). Do not push a value
    // the server might accept against stale lock state.
    return false;
  }

  // Rejected immediate edits must leave an earlier, valid draft intact.
  if (Setting && !bFromLoad) PendingChanges.Forget(Tag);

  // Numbered, so the owner can tell the answer to this change from the answer
  // to an earlier one (ShouldTakeServerValue).
  const int32 Request = ++LastRequest;
  if (Setting && IsLocalPlayerComponent())
  {
    OwnChanges.Add(Tag, FOwnChange{ Request, Setting->GetValueAsString() });

    if (!LastServerValues.Contains(Tag))
    {
      if (const FEFPlayerSettingDefinition* Def = EFPlayerSettingsPrivate::FindDefinition(SettingDefinitions, Tag))
      {
        LastServerValues.Add(Tag, Def->CurrentValue);
      }
    }
  }

  // Send to server. When the setting does not exist locally yet, the server
  // still validates on its side, as before. Sent before anything here hears of
  // the change: a listener that answers it with another one has to arrive second.
  ServerUpdateSetting(Tag, NewValue, Request);

  if (Setting)
  {
    FinishChange(*Setting, bFromLoad);
  }
  return Setting != nullptr;
}

bool UEFPlayerSettingsComponent::RequestPendingChange(FGameplayTag Tag, const FString &NewValue)
{
  UEFModularSettingsBase *Setting = CanEditSettings() ? GetSettingByTag(Tag) : nullptr;
  if (!Setting || !PendingChanges.Request(*Setting, NewValue))
  {
    return false;
  }

  // The value in effect has not changed, but what a row shows has.
  OnSettingChanged.Broadcast(Setting);
  return true;
}

void UEFPlayerSettingsComponent::ApplyPendingChanges()
{
  PendingChanges.Apply(
    [this](const FGameplayTag &Tag) { return GetSettingByTag(Tag); },
    [this](const FGameplayTag &Tag, const FString &Value)
    {
      if (RequestUpdateSetting(Tag, Value))
      {
        return true;
      }
      // The option may have been locked since staging. Refresh the row and keep its draft.
      OnSettingChanged.Broadcast(GetSettingByTag(Tag));
      return false;
    });
}

void UEFPlayerSettingsComponent::RevertPendingChanges()
{
  for (const FGameplayTag &Tag : PendingChanges.Revert())
  {
    if (UEFModularSettingsBase *Setting = GetSettingByTag(Tag))
    {
      OnSettingChanged.Broadcast(Setting);
    }
  }
}

void UEFPlayerSettingsComponent::RevertToPreviousSettings()
{
  PendingChanges.RevertToPrevious([this](const FGameplayTag &Tag, const FString &Value) { return RequestUpdateSetting(Tag, Value); });
}

void UEFPlayerSettingsComponent::FinishChange(UEFModularSettingsBase &Setting, bool bFromLoad)
{
  if (!bFromLoad)
  {
    DropPendingLoadedValue(Setting.SettingTag);
  }

  Setting.RefreshAndApply();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
  const bool bReportCommit = !bFromLoad && GetOwnerRole() == ROLE_Authority;
  const FString Previous = bReportCommit ? Setting.GetSavedValueAsString() : FString();
#endif
  Setting.SaveCurrentValue();

  // Finish the authority snapshot before either listener can issue another edit.
  if (GetOwnerRole() == ROLE_Authority)
  {
    UpdateDefinitionCurrentValue(Setting.SettingTag, Setting.GetValueAsString());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
    if (bReportCommit && !Setting.AreValuesEqual(Previous, Setting.GetSavedValueAsString()))
    {
      if (auto* Bus = UEFMessageSubsystem::Get(this))
      {
        Bus->PublishFrom(this, EFFrameworkMessages::PlayerSettingCommitted, FEFSettingCommittedMessage{ Setting.SettingTag });
      }
    }
#endif
  }
  if (!IsValid(this) || !IsValid(&Setting)) return;
  OnSettingChanged.Broadcast(&Setting);

  // Only the local player can persist a choice.
  if (!bFromLoad && IsLocalPlayerComponent())
  {
    RequestSave();
  }
}

bool UEFPlayerSettingsComponent::ServerUpdateSetting_Validate(FGameplayTag Tag, const FString &NewValue, int32 Request) 
{
  // Reject obviously invalid tags; value validation is done against the
  // setting.
  return Tag.IsValid();
}

void UEFPlayerSettingsComponent::ServerUpdateSetting_Implementation(FGameplayTag Tag, const FString &NewValue, int32 Request)
{
  // RequestChange refreshes only when this machine owns the player's data
  // (never for a remote client), then validates against the replicated lock
  // state the owning client pushed up.
  UEFModularSettingsBase *Setting = GetSettingByTag(Tag);
  if (Setting && Setting->RequestChange(NewValue))
  {
    // A remote value is a new authority commit even when the owner read it from
    // disk. Only a restoration performed by the authority itself is silent.
    FinishChange(*Setting, /*bFromLoad=*/false);
  }

  // Refused or not, the client need not wait for this one any longer.
  AcknowledgeRequest(Tag, Request);
}

int32 UEFPlayerSettingsComponent::GetAckedRequest(FGameplayTag Tag) const
{
  if (const FEFPlayerSettingDefinition* Def = EFPlayerSettingsPrivate::FindDefinition(SettingDefinitions, Tag))
  {
    return Def->AckedRequest;
  }
  const FEFRuntimeSettingDefinition* RuntimeDef = EFPlayerSettingsPrivate::FindDefinition(RuntimeSettingDefinitions, Tag);
  return RuntimeDef ? RuntimeDef->AckedRequest : 0;
}

bool UEFPlayerSettingsComponent::ShouldTakeServerValue(FGameplayTag Tag, const FString &ServerValue, int32 AckedRequest)
{
  const FString* Previous = LastServerValues.Find(Tag);
  const bool bServerChangedIt = !Previous || *Previous != ServerValue;
  LastServerValues.Add(Tag, ServerValue);

  // A value this machine never changed is the server's to decide. One it did change is its own until the server
  // has dealt with the newest change, and stays so when the server refused it: the player's choice is still what
  // the file should hold. After that a different value is a change the server made itself.
  const FOwnChange* Own = OwnChanges.Find(Tag);
  return !Own || (Own->Request <= AckedRequest && bServerChangedIt);
}

bool UEFPlayerSettingsComponent::KeepOwnValue(UEFModularSettingsBase &Setting)
{
  const FOwnChange* Own = OwnChanges.Find(Setting.SettingTag);
  if (!Own || Own->Request <= GetAckedRequest(Setting.SettingTag) || Setting.GetValueAsString() == Own->Value)
  {
    return false;
  }

  Setting.SetValueFromString(Own->Value);
  Setting.ClearDirty();
  return true;
}

void UEFPlayerSettingsComponent::RequestSetOptionLocked(FGameplayTag Tag, const FString &OptionValue, bool bLocked)
{
  if (!CanEditSettings()) return;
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

  if (FEFPlayerSettingDefinition *Def = EFPlayerSettingsPrivate::FindDefinition(SettingDefinitions, Tag))
  {
    Def->LockedOptions = InLockedOptions;
  }
  else if (FEFRuntimeSettingDefinition *RuntimeDef = EFPlayerSettingsPrivate::FindDefinition(RuntimeSettingDefinitions, Tag))
  {
    RuntimeDef->LockedOptions = InLockedOptions;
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

  for (UEFModularSettingsBase* Setting : Settings) 
  {
    // One that took its tag from an asset has none here; the setting built from its definition stands for it.
    if (Setting && Setting->SettingTag.IsValid()) 
    {
      KeepOwnValue(*Setting);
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

  // Apply the server's current values and lock state from the replicated
  // definitions. This ensures late-joiners see the correct state even if
  // subobject property replication hasn't delivered the values yet, and covers
  // instances built locally from definitions, which it never reaches.
  for (const FEFPlayerSettingDefinition &Def : SettingDefinitions) 
  {
    TakeDefinitionState(Def.Tag, Def.CurrentValue, Def.LockedOptions, Def.AckedRequest);
  }

  // Try to apply pending values to any newly created settings
  TryApplyPendingValues();

  // Newly created settings need their machine-local refresh (inventory locks,
  // device lists) when this is the local player's component.
  RefreshLocalPlayerSettings();
}

void UEFPlayerSettingsComponent::TakeDefinitionState(FGameplayTag Tag, const FString &CurrentValue, const TArray<FString> &LockedOptions, int32 AckedRequest)
{
  if (!Tag.IsValid())
  {
    return;
  }

  const bool bTakeValue = ShouldTakeServerValue(Tag, CurrentValue, AckedRequest);
  UEFModularSettingsBase* Setting = GetSettingByTag(Tag);
  if (Setting && EFSettingsList::TakeDefinitionState(*Setting, bTakeValue ? CurrentValue : FString(), LockedOptions))
  {
    OnSettingChanged.Broadcast(Setting);
  }
}

bool UEFPlayerSettingsComponent::CanAddRuntimeSetting(FGameplayTag Tag, const UClass *SettingClass, const TCHAR *FunctionName, UEFModularSettingsBase *&OutExisting) const
{
  OutExisting = nullptr;
  if (!Tag.IsValid()) 
  {
    UE_LOG(LogTemp, Warning, TEXT("[UEFPlayerSettingsComponent::%s] Invalid tag provided."), FunctionName);
    return false;
  }

  // Check if setting already exists
  if (UEFModularSettingsBase* Existing = GetSettingByTag(Tag))
  {
    if (Existing->IsA(SettingClass))
    {
      OutExisting = Existing;
    }
    else
    {
      UE_LOG(LogTemp, Warning, TEXT("[UEFPlayerSettingsComponent::%s] '%s' already belongs to a setting of another kind (%s)."),
        FunctionName, *Tag.ToString(), *GetNameSafe(Existing->GetClass()));
    }
    return false;
  }

  // Only server can create new settings
  if (GetOwnerRole() != ROLE_Authority) 
  {
    UE_LOG(LogTemp, Warning, TEXT("[UEFPlayerSettingsComponent::%s] Only server can create settings."), FunctionName);
    return false;
  }
  return true;
}

UEFModularSettingsBase* UEFPlayerSettingsComponent::AddRuntimeSetting(FEFRuntimeSettingDefinition Def)
{
  // The runtime definition is replicated to clients. It goes in first: the new
  // setting may change its value as it registers.
  RuntimeSettingDefinitions.Add(Def);

  // Create the setting locally on server
  UEFModularSettingsBase* NewSetting = CreateSettingFromRuntimeDefinition(Def);
  if (NewSetting)
  {
    UpdateDefinitionCurrentValue(Def.Tag, NewSetting->GetValueAsString());
  }

  // On the host, the player's saved value for it has been waiting since the load
  TryApplyPendingValues();
  return NewSetting;
}

UEFModularSettingsBool *UEFPlayerSettingsComponent::AddBoolSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,bool DefaultValue, bool InitialValue) 
{
  UEFModularSettingsBase* Existing = nullptr;
  if (!CanAddRuntimeSetting(Tag, UEFModularSettingsBool::StaticClass(), TEXT("AddBoolSetting"), Existing))
  {
    return Cast<UEFModularSettingsBool>(Existing);
  }

  FEFRuntimeSettingDefinition Def;
  Def.Tag = Tag;
  Def.DisplayName = DisplayName;
  Def.ConfigCategory = ConfigCategory;
  Def.SettingType = 0; // Bool
  Def.BoolDefaultValue = DefaultValue;
  Def.BoolValue = InitialValue;
  return Cast<UEFModularSettingsBool>(AddRuntimeSetting(MoveTemp(Def)));
}

UEFModularSettingsFloat *UEFPlayerSettingsComponent::AddFloatSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,float DefaultValue, float InitialValue, float Min, float Max) 
{
  UEFModularSettingsBase* Existing = nullptr;
  if (!CanAddRuntimeSetting(Tag, UEFModularSettingsFloat::StaticClass(), TEXT("AddFloatSetting"), Existing))
  {
    return Cast<UEFModularSettingsFloat>(Existing);
  }

  FEFRuntimeSettingDefinition Def;
  Def.Tag = Tag;
  Def.DisplayName = DisplayName;
  Def.ConfigCategory = ConfigCategory;
  Def.SettingType = 1; // Float
  Def.FloatDefaultValue = DefaultValue;
  Def.FloatMin = Min;
  Def.FloatMax = Max;
  Def.FloatValue = FMath::Clamp(InitialValue, Min, Max);
  return Cast<UEFModularSettingsFloat>(AddRuntimeSetting(MoveTemp(Def)));
}

UEFModularSettingsMultiSelect* UEFPlayerSettingsComponent::AddMultiSelectSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,const TArray<FString> &Values, const TArray<FText> &ValueDisplayNames,int32 DefaultIndex, int32 InitialIndex) 
{
  UEFModularSettingsBase* Existing = nullptr;
  if (!CanAddRuntimeSetting(Tag, UEFModularSettingsMultiSelect::StaticClass(), TEXT("AddMultiSelectSetting"), Existing))
  {
    return Cast<UEFModularSettingsMultiSelect>(Existing);
  }

  FEFRuntimeSettingDefinition Def;
  Def.Tag = Tag;
  Def.DisplayName = DisplayName;
  Def.ConfigCategory = ConfigCategory;
  Def.SettingType = 2; // MultiSelect
  Def.MultiSelectValues = Values;
  Def.MultiSelectDisplayNames = ValueDisplayNames;
  Def.MultiSelectDefaultValue = Values.IsValidIndex(DefaultIndex) ? Values[DefaultIndex] : TEXT("");
  Def.MultiSelectIndex = Values.IsValidIndex(InitialIndex) ? InitialIndex : 0;
  return Cast<UEFModularSettingsMultiSelect>(AddRuntimeSetting(MoveTemp(Def)));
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
    AddNewSetting(*NewSetting);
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

  // The values and locks as the server has them now, for new settings and for
  // those that changed since.
  for (const FEFRuntimeSettingDefinition& Def : RuntimeSettingDefinitions)
  {
    TakeDefinitionState(Def.Tag, Def.CurrentValue, Def.LockedOptions, Def.AckedRequest);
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
  return GetLocalController() != nullptr;
}

APlayerController* UEFPlayerSettingsComponent::GetLocalController() const
{
  AActor* Owner = GetOwner();
  if (!Owner) 
  {
    return nullptr;
  }

  // Attached to a PlayerState: look for the local player it belongs to. The world's first controller is not enough,
  // because on a dedicated server that is whoever joined first, and in split screen there is more than one.
  if (const APlayerState* PS = Cast<APlayerState>(Owner)) 
  {
    if (const UWorld* World = GetWorld()) 
    {
      for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
      {
        APlayerController* PC = It->Get();
        if (PC && PC->PlayerState == PS && PC->IsLocalController())
        {
          return PC;
        }
      }
    }
    return nullptr;
  }

  // Attached to a PlayerController, or to a Pawn that one controls
  APlayerController* PC = Cast<APlayerController>(Owner);
  if (const APawn* Pawn = Cast<APawn>(Owner)) 
  {
    PC = Cast<APlayerController>(Pawn->GetController());
  }
  return PC && PC->IsLocalController() ? PC : nullptr;
}

void UEFPlayerSettingsComponent::ApplyPlayerControllerSettings()
{
  if (!IsLocalPlayerComponent())
  {
    return;
  }

  for (UEFModularSettingsBase* Setting : GetAllSettings())
  {
    if (Setting->bNeedsPlayerController)
    {
      Setting->RefreshAndApply();
    }
  }
}

int32 UEFPlayerSettingsComponent::ResolveLocalUserIndex(bool bEndingPlay) const
{
  const APlayerController* PC = GetLocalController();
  if (bEndingPlay && !PC)
  {
    // Travel may already have detached the controller. Only finish the already queued
    // write to its captured slot. A surviving local player can still signal an account switch.
    const ULocalPlayer* Player = LoadedPlayer.Get();
    return Player ? Player->GetPlatformUserId().GetInternalId() : LoadedUserIndex;
  }
  if (!PC) return INDEX_NONE;
#if WITH_DEV_AUTOMATION_TESTS
  if (TestPlatformUser.IsSet()) return TestPlatformUser.GetValue();
#endif
  const ULocalPlayer* Player = PC->GetLocalPlayer();
  const UGameInstance* Game = Player ? Player->GetGameInstance() : nullptr;
  if (!Game) return INDEX_NONE;
  const auto Id = Player->GetPlatformUserId();
  if (!Id.IsValid()) return INDEX_NONE;

  // A guest sharing an account must not overwrite its first local player's file.
  for (const ULocalPlayer* Candidate : Game->GetLocalPlayers())
  {
    if (Candidate == Player) return Id.GetInternalId();
    if (Candidate && Candidate->GetPlatformUserId() == Id) break;
  }
  return INDEX_NONE;
}

bool UEFPlayerSettingsComponent::OwnsLoadedSettings() const
{
  return EFPlayerSettingsStorage::CanAccess(LoadedUserIndex, ResolveLocalUserIndex(), bSlotReadable);
}

FString UEFPlayerSettingsComponent::GetPlayerSettingsSaveSlotName() const
{
  return EFPlayerSettingsStorage::Slot(LoadedUserIndex, FirstSaveSlotName);
}

// ============================================================================
// Save Coalescing
// ============================================================================

void UEFPlayerSettingsComponent::CancelSaveTicker()
{
  if (SaveTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(SaveTicker);
  SaveTicker.Reset();
}

void UEFPlayerSettingsComponent::RequestSave()
{
  CancelSaveTicker();
  if (!OwnsLoadedSettings())
  {
    // A change made under a different account must not reach this file if the original
    // user comes back. Require a fresh load before any later write.
    bSlotReadable = false;
    bSavePending = false;
    SaveStatus = EEFSettingsSaveStatus::Failed;
    return;
  }
  bSavePending = true;
  SaveStatus = EEFSettingsSaveStatus::Queued;

  // An open menu may pause the world. Coalesce slider movement in real time.
  SaveTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
  {
    SaveTicker.Reset();
    ExecutePendingSave();
    return false;
  }), 0.5f);
}

bool UEFPlayerSettingsComponent::RetryPlayerSettingsSave()
{
  if (SaveStatus != EEFSettingsSaveStatus::Failed || !bReadSavedValues || !IsLocalPlayerComponent()) return false;
  WritePlayerSettings();
  return SaveStatus == EEFSettingsSaveStatus::Saved || SaveStatus == EEFSettingsSaveStatus::Queued;
}

void UEFPlayerSettingsComponent::ExecutePendingSave()
{
  if (!bSavePending)
  {
    return;
  }

  SavePlayerSettings();
}

void UEFPlayerSettingsComponent::SavePlayerSettings() 
{
  // Only save for local player
  if (!IsLocalPlayerComponent())
  {
    if (bSavePending) SaveStatus = EEFSettingsSaveStatus::Failed;
    return;
  }

  ReadSavedValuesOnce();
  WritePlayerSettings();
}

void UEFPlayerSettingsComponent::WritePlayerSettings(bool bEndingPlay)
{
  if (bWritingSave)
  {
    if (!bEndingPlay) RequestSave();
    return;
  }
  TGuardValue<bool> WritingGuard(bWritingSave, true);
  CancelSaveTicker();

  // Check again after the coalescing delay. The controller or platform user may have changed.
  const int32 User = ResolveLocalUserIndex(bEndingPlay);
  bSavePending = false;
  if (User == INDEX_NONE || User != LoadedUserIndex)
  {
    SaveStatus = EEFSettingsSaveStatus::Failed;
    return;
  }

  // Backup retries are allowed only for the owner. A successful copy does not unlock the slot.
  if (!SlotGuard.CanWrite(SaveSlotName, LoadedUserIndex) || !bSlotReadable)
  {
    SaveStatus = EEFSettingsSaveStatus::Failed;
    return;
  }
  SaveStatus = EEFSettingsSaveStatus::Saving;
  bSavePending = true;

  UEFSettingsSaveGame* SaveGameInstance = Cast<UEFSettingsSaveGame>(UGameplayStatics::CreateSaveGameObject(UEFSettingsSaveGame::StaticClass()));

  if (!SaveGameInstance) 
  {
    SaveStatus = EEFSettingsSaveStatus::Failed;
    UE_LOG(LogTemp, Warning,TEXT("[UEFPlayerSettingsComponent] Failed to create save game object."));
    return;
  }

  // A change raised while gathering the values may schedule a new save of its own.
  bSavePending = false;

  // Write ONLY player settings — no read-modify-write of other data
  SaveGameInstance->PlayerSettings.Empty();
  for (UEFModularSettingsBase* Setting : GetAllSettings())
  {
    if (Setting->HasValueToSave())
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

  // GetValueToSave can invoke game logic. Do not write across an account change.
  if (!bSlotReadable || User != ResolveLocalUserIndex(bEndingPlay))
  {
    SaveStatus = EEFSettingsSaveStatus::Failed;
    return;
  }
  if (UGameplayStatics::SaveGameToSlot(SaveGameInstance, SaveSlotName, LoadedUserIndex))
  {
#if WITH_EDITOR
    PersistedValues = SaveGameInstance->PlayerSettings;
#endif
    if (SaveStatus == EEFSettingsSaveStatus::Saving) SaveStatus = EEFSettingsSaveStatus::Saved;
    UE_LOG(LogTemp, Log,TEXT("[UEFPlayerSettingsComponent] Saved %d player settings to ""slot: %s"),SaveGameInstance->PlayerSettings.Num(),*SaveSlotName);
  } 
  else 
  {
    bSavePending = true;
    SaveStatus = EEFSettingsSaveStatus::Failed;
    UE_LOG(LogTemp, Error,TEXT("[UEFPlayerSettingsComponent] Failed to save player settings to slot: %s"),*SaveSlotName);
  }
}

// ============================================================================
// Load + Deferred Application
// ============================================================================

bool UEFPlayerSettingsComponent::TryMigrateFromOldSaveFormat()
{
  if (!EFPlayerSettingsStorage::UsesLegacySlot(LoadedUserIndex) || SaveSlotName != NewSaveSlotName ||
      !UGameplayStatics::DoesSaveGameExist(OldSaveSlotName, LoadedUserIndex))
  {
    return false;
  }

  const UEFSettingsSaveGame* OldSave = EFSettingsSlots::Load(OldSaveSlotName, LoadedUserIndex);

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
  const int32 User = ResolveLocalUserIndex();
  if (bWritingSave || User == INDEX_NONE || (bReadSavedValues && LoadedUserIndex != User)) return;

  CancelSaveTicker();
  bSavePending = false;
  SaveStatus = EEFSettingsSaveStatus::Idle;
#if WITH_EDITOR
  PersistedValues.Reset();
#endif
  LoadedUserIndex = User;
  LoadedPlayer = GetLocalController()->GetLocalPlayer();
  SaveSlotName = GetPlayerSettingsSaveSlotName();
  LoadState = EPlayerSettingsLoadState::LoadingFromDisk;
  bReadSavedValues = true;
  bSlotReadable = false;
  PendingLoadedValues.Reset();

  const UEFSettingsSaveGame* LoadedGame = SlotGuard.Load(SaveSlotName, LoadedUserIndex);
  if (LoadedGame)
  {
    PendingLoadedValues = LoadedGame->PlayerSettings;
#if WITH_EDITOR
    PersistedValues = LoadedGame->PlayerSettings;
#endif
  }
  else if (UGameplayStatics::DoesSaveGameExist(SaveSlotName, LoadedUserIndex))
  {
    // Even a verified backup is not permission to replace a player's unreadable profile.
    // An explicit reload after recovery may restore access to this user's file.
    LoadState = EPlayerSettingsLoadState::Ready;
    return;
  }
  else if (!TryMigrateFromOldSaveFormat())
  {
    UE_LOG(LogTemp, Log, TEXT("[UEFPlayerSettingsComponent] No saved player settings found. Using defaults."));
  }
  bSlotReadable = true;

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

  if (!OwnsLoadedSettings())
  {
    return;
  }

  // A copy: applying a value broadcasts OnSettingChanged, and a listener may change the
  // pending map (a player's own choice drops its entry) while this loop is walking it.
  const TMap<FGameplayTag, FString> Snapshot = PendingLoadedValues;
  int32 AppliedCount = 0;

  for (const TPair<FGameplayTag, FString>& Pair : Snapshot)
  {
    // A change listener can switch accounts between entries of the snapshot.
    if (!OwnsLoadedSettings()) return;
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

  for (UEFModularSettingsBase* Setting : GetAllSettings())
  {
    Setting->RefreshNow();
  }
}

void UEFPlayerSettingsComponent::UpdateDefinitionCurrentValue(FGameplayTag Tag, const FString& NewValue)
{
  if (FEFPlayerSettingDefinition* Def = EFPlayerSettingsPrivate::FindDefinition(SettingDefinitions, Tag))
  {
    Def->CurrentValue = NewValue;
  }
  else if (FEFRuntimeSettingDefinition* RuntimeDef = EFPlayerSettingsPrivate::FindDefinition(RuntimeSettingDefinitions, Tag))
  {
    RuntimeDef->CurrentValue = NewValue;
  }
}

void UEFPlayerSettingsComponent::AcknowledgeRequest(FGameplayTag Tag, int32 Request)
{
  if (FEFPlayerSettingDefinition* Def = EFPlayerSettingsPrivate::FindDefinition(SettingDefinitions, Tag))
  {
    Def->AckedRequest = Request;
  }
  else if (FEFRuntimeSettingDefinition* RuntimeDef = EFPlayerSettingsPrivate::FindDefinition(RuntimeSettingDefinitions, Tag))
  {
    RuntimeDef->AckedRequest = Request;
  }
}
