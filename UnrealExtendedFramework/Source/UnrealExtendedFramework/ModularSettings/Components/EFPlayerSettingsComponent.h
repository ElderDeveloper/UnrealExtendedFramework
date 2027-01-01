// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameplayTagContainer.h"
#include "UnrealExtendedFramework/ModularSettings/Components/EFSettingsList.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "UnrealExtendedFramework/ModularSettings/SaveGame/EFSettingsSaveGame.h"
#include "EFPlayerSettingsComponent.generated.h"

class APlayerController;
class ULocalPlayer;


DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPlayerSettingChanged,UEFModularSettingsBase *, Setting);

// For asset-based settings (loaded from containers/data assets)
USTRUCT(BlueprintType)
struct FEFPlayerSettingDefinition {
  GENERATED_BODY()

  // Unique key for the setting
  UPROPERTY(EditAnywhere, BlueprintReadWrite)
  FGameplayTag Tag;

  // A template object (typically from a data asset/container) that will be
  // duplicated on both server and clients. Replicating a soft object path lets
  // clients resolve it and DuplicateObject to build the same subobject graph.
  UPROPERTY(EditAnywhere, BlueprintReadWrite)
  TSoftObjectPtr<UEFModularSettingsBase> Template;

  // Current value as string. The server keeps this in sync whenever a setting
  // changes. Late-joining clients apply this after creating settings from the
  // template, ensuring they always see the server's current state regardless
  // of subobject property replication timing.
  UPROPERTY()
  FString CurrentValue;

  // Locked options of a MultiSelect setting, kept in sync by the server for the
  // same reason as CurrentValue: clients that built the setting from this
  // definition never receive the subobject's LockedOptions property.
  UPROPERTY()
  TArray<FString> LockedOptions;

  // The owning client's newest change of this setting that the server has dealt
  // with, taken or refused. While a newer one is on its way, that client keeps
  // its own value: the one in this definition is older.
  UPROPERTY()
  int32 AckedRequest = 0;
};

// For runtime-created settings (created via AddBoolSetting, etc.)
// Contains all the data needed to reconstruct settings on clients
USTRUCT(BlueprintType)
struct FEFRuntimeSettingDefinition {
  GENERATED_BODY()

  UPROPERTY()
  FGameplayTag Tag;

  UPROPERTY()
  FText DisplayName;

  UPROPERTY()
  FName ConfigCategory = NAME_None;

  UPROPERTY()
  uint8 SettingType = 0; // 0: Bool, 1: Float, 2: MultiSelect

  // Bool settings
  UPROPERTY()
  bool BoolDefaultValue = false;

  UPROPERTY()
  bool BoolValue = false;

  // Float settings
  UPROPERTY()
  float FloatDefaultValue = 0.f;

  UPROPERTY()
  float FloatValue = 0.f;

  UPROPERTY()
  float FloatMin = 0.f;

  UPROPERTY()
  float FloatMax = 1.f;

  // MultiSelect settings
  UPROPERTY()
  TArray<FString> MultiSelectValues;

  UPROPERTY()
  TArray<FText> MultiSelectDisplayNames;

  UPROPERTY()
  FString MultiSelectDefaultValue;

  UPROPERTY()
  int32 MultiSelectIndex = 0;

  // The value and the locked options now, and the newest change dealt with, as
  // in FEFPlayerSettingDefinition. The values above are the ones the setting was
  // created with.
  UPROPERTY()
  FString CurrentValue;

  UPROPERTY()
  TArray<FString> LockedOptions;

  UPROPERTY()
  int32 AckedRequest = 0;
};

// Load lifecycle state machine for the player settings component.
// Prevents race conditions between BeginPlay, replication, and disk I/O.
UENUM()
enum class EPlayerSettingsLoadState : uint8
{
  WaitingForOwner,      // BeginPlay ran but can't identify local player yet
  WaitingForSettings,   // Local player identified, waiting for settings to exist
  LoadingFromDisk,      // Load from disk in progress
  SyncingWithServer,    // Sending loaded values to server via RPCs
  Ready                 // All settings loaded and synced
};

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class UNREALEXTENDEDFRAMEWORK_API UEFPlayerSettingsComponent
    : public UActorComponent {
  GENERATED_BODY()

public:
  UEFPlayerSettingsComponent();

  virtual void GetLifetimeReplicatedProps(
      TArray<FLifetimeProperty> &OutLifetimeProps) const override;

  UPROPERTY(BlueprintAssignable, Category = "Modular Settings")
  FOnPlayerSettingChanged OnSettingChanged;

  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  UEFModularSettingsBase *GetSettingByTag(FGameplayTag Tag) const;

  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  TArray<UEFModularSettingsBase *> GetSettingsByCategory(FName Category) const;

  UFUNCTION(BlueprintPure, Category = "Modular Settings")
  TArray<UEFModularSettingsBase*> GetAllSettings() const;

  /** Only the authority or the player owning this copy may change it. */
  UFUNCTION(BlueprintPure, Category = "Modular Settings")
  bool CanEditSettings() const;

  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
  bool ValidatePendingChanges();

#if WITH_EDITOR
  FString GetSourceAsset(FGameplayTag Tag) const;
  bool GetPersistedValue(FGameplayTag Tag, FString& OutValue) const;
#endif

  // Creates and adds a new Bool setting at runtime.
  // Returns the created setting, or existing setting if Tag already exists
  // (null when that one is not a Bool; the same goes for the two below).
  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  UEFModularSettingsBool *AddBoolSetting(FGameplayTag Tag, FText DisplayName,
                                         FName ConfigCategory,
                                         bool DefaultValue, bool InitialValue);

  // Creates and adds a new Float setting at runtime.
  // Returns the created setting, or existing setting if Tag already exists.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  UEFModularSettingsFloat *
  AddFloatSetting(FGameplayTag Tag, FText DisplayName, FName ConfigCategory,
                  float DefaultValue, float InitialValue, float Min, float Max);

  // Creates and adds a new MultiSelect setting at runtime.
  // Returns the created setting, or existing setting if Tag already exists.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  UEFModularSettingsMultiSelect *
  AddMultiSelectSetting(FGameplayTag Tag, FText DisplayName,
                        FName ConfigCategory, const TArray<FString> &Values,
                        const TArray<FText> &ValueDisplayNames,
                        int32 DefaultIndex, int32 InitialIndex);

protected:
  virtual void BeginPlay() override;

  // Writes a change that is still waiting for its half second (RequestSave):
  // the player may have changed it on the way out of the map or the game.
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

  UPROPERTY(EditDefaultsOnly, Instanced, Category = "Modular Settings")
  TArray<TObjectPtr<UEFModularSettingsBase>> DefaultSettings;

  // Instanced settings (created via DuplicateObject). Values replicate via
  // subobject replication. The server fills this list; on a client every update
  // of it replaces what the client has, so a client adds to LocalSettings.
  UPROPERTY(ReplicatedUsing = OnRep_Settings)
  TArray<TObjectPtr<UEFModularSettingsBase>> Settings;

  // Settings a client built itself, from the definitions below.
  UPROPERTY(Transient)
  TArray<TObjectPtr<UEFModularSettingsBase>> LocalSettings;

  // Replicated "what exists" list for asset-based settings (from
  // containers/data assets).
  UPROPERTY(ReplicatedUsing = OnRep_SettingDefinitions)
  TArray<FEFPlayerSettingDefinition> SettingDefinitions;

  // Replicated definitions for runtime-created settings (AddBoolSetting, etc.)
  // Contains all data needed to reconstruct settings on clients.
  UPROPERTY(ReplicatedUsing = OnRep_RuntimeSettingDefinitions)
  TArray<FEFRuntimeSettingDefinition> RuntimeSettingDefinitions;

  // Centralized local creation (used by BeginPlay defaults and by OnRep for
  // runtime adds).
  UEFModularSettingsBase *
  AddSettingFromTemplate_Local(UEFModularSettingsBase *Template);

  // Create a setting from runtime definition data
  UEFModularSettingsBase *
  CreateSettingFromRuntimeDefinition(const FEFRuntimeSettingDefinition &Def);

public:
  // Client-to-Server request. Runs the setting's RequestChange pipeline
  // (refresh -> validate -> set) locally, applies, and forwards to the server.
  // Returns whether the change was accepted locally; a rejected change is not
  // sent to the server (also false when the setting does not exist locally,
  // in which case the request is still forwarded for the server to validate).
  // bFromLoad suppresses the client-side save to prevent circular
  // save-during-load.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  bool RequestUpdateSetting(FGameplayTag Tag, const FString &NewValue, bool bFromLoad = false);

  // ---- Changes that wait for a confirmation ("Apply On Confirm") ----
  // The subsystem's ApplyAllChanges, RevertPendingChanges, HasPendingChanges and
  // RevertToPreviousSettings include every local player's; these are one player's.

  // Lets a change wait for ApplyPendingChanges. The setting keeps its value until
  // then, here and on the server; a settings row shows GetShownValue. Returns
  // false when the setting would refuse the value.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
  bool RequestPendingChange(FGameplayTag Tag, const FString &NewValue);

  UFUNCTION(BlueprintPure, Category = "Modular Settings|Confirm")
  bool HasPendingChanges() const { return !PendingChanges.IsEmpty(); }

  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
  void ApplyPendingChanges();

  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
  void RevertPendingChanges();

  // Puts back what the last ApplyPendingChanges replaced.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
  void RevertToPreviousSettings();

  // The value waiting for a setting, or null.
  const FString *FindPendingValue(FGameplayTag Tag) const { return PendingChanges.Find(Tag); }

  // Lock/unlock a MultiSelect option. Applies locally for responsiveness and
  // routes to the server off-authority; the server's LockedOptions then
  // replicates to every client.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings")
  void RequestSetOptionLocked(FGameplayTag Tag, const FString &OptionValue, bool bLocked);

  // Keeps a definition's LockedOptions in sync on the server. Called by
  // UEFModularSettingsMultiSelect::OnOptionLockChanged; no-op off-authority.
  void UpdateDefinitionLockedOptions(FGameplayTag Tag, const TArray<FString> &InLockedOptions);

  // Save all settings to disk (local player only). Uses coalescing timer to
  // batch rapid changes into a single write.
  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Persistence")
  void SavePlayerSettings();

  UFUNCTION(BlueprintPure, Category = "Modular Settings|Persistence")
  EEFSettingsSaveStatus GetPlayerSaveStatus() const { return SaveStatus; }

  /** Retry a failed local write. Never reapply settings or send a second update. */
  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Persistence")
  bool RetryPlayerSettingsSave();

  // Load settings from disk into PendingLoadedValues (local player only).
  UFUNCTION(BlueprintCallable, Category = "Modular Settings|Persistence")
  void LoadPlayerSettings();

  // Try to apply pending loaded values to settings that now exist.
  // Called after settings are created via replication or template instantiation.
  // A value its setting cannot take yet (UEFModularSettingsBase::CanApplyLoadedValue)
  // stays pending, and is still what SavePlayerSettings writes for that tag.
  void TryApplyPendingValues();

  // Schedules TryApplyPendingValues for the next tick when values are still pending.
  // Called when a setting's locks change. Deferred rather than inline: on a client the
  // lock change is forwarded to the server only after it has been announced locally,
  // and a value sent now would reach the server ahead of the unlock that makes it valid.
  void RetryPendingLoadedValuesNextTick();

  // The server's value of a setting has just replicated. While a newer change of
  // this player's is on its way, puts that one back and returns true: the server
  // is still answering an older one. Called by the setting classes.
  bool KeepOwnValue(UEFModularSettingsBase &Setting);

protected:
  // Request numbers the owning client's changes; see AckedRequest.
  UFUNCTION(Server, Reliable, WithValidation)
  void ServerUpdateSetting(FGameplayTag Tag, const FString &NewValue, int32 Request);

public:
  // Called by UEFModularSettingsMultiSelect::SetOptionLocked to forward
  // client-side lock changes to the authoritative instance.
  UFUNCTION(Server, Reliable, WithValidation)
  void ServerSetOptionLocked(FGameplayTag Tag, const FString &OptionValue, bool bLocked);

protected:

  // The save slot of the platform user bound to this component.
  FString GetPlayerSettingsSaveSlotName() const;

public:
  // Check if this component belongs to a local player (never true on a
  // dedicated server)
  bool IsLocalPlayerComponent() const;

  // The controller of the local player this component belongs to; null for a
  // player on another machine.
  APlayerController *GetLocalController() const;

  // Applies this player's settings that work on the controller
  // (bNeedsPlayerController) again. Called when the player gets a new one.
  void ApplyPlayerControllerSettings();

  // Runs RefreshValues() on every setting when this is the local player's
  // component. Settings whose RefreshValues reads machine-local data (PlayFab
  // inventory, audio devices) need an explicit trigger on the owning machine —
  // clients otherwise only refresh as a side effect of applying saved values,
  // which never happens on a fresh machine. Idempotent; safe to call from
  // every creation/identification path.
  void RefreshLocalPlayerSettings();

protected:

private:
  friend struct FEFSettingsTestAccess;

  FEFPendingSettingChanges PendingChanges;

  UFUNCTION()
  void OnRep_Settings();

  UFUNCTION()
  void OnRep_RuntimeSettingDefinitions();

  UFUNCTION()
  void OnRep_SettingDefinitions();

  // ---- Load state machine ----
  EPlayerSettingsLoadState LoadState = EPlayerSettingsLoadState::WaitingForOwner;

  // Values loaded from disk, waiting to be applied once their settings exist and
  // can take them. Entries are removed as they are applied, or when the player
  // makes their own choice for that setting.
  TMap<FGameplayTag, FString> PendingLoadedValues;

  // Drops a pending loaded value because the player chose something themselves.
  void DropPendingLoadedValue(FGameplayTag Tag);

  bool bPendingRetryScheduled = false;

  // Timer for retrying IsLocalPlayerComponent() when PlayerState isn't ready yet.
  FTimerHandle OwnerRetryTimer;
  int32 OwnerRetryCount = 0;
  static constexpr int32 MaxOwnerRetries = 50; // 50 * 0.1s = 5 seconds, then
  static constexpr float SlowOwnerRetrySeconds = 1.0f; // a look every second
  void RetryIdentifyOwner();

  // Loads the saved values once, as soon as the component is known to belong to
  // a local player. Called before the player's first change and before a save
  // too: a value loaded later would replace the change, and a save that never
  // read the file would replace the file with defaults.
  void ReadSavedValuesOnce();
  bool bReadSavedValues = false;
  FEFSettingsSlotGuard SlotGuard;

  // ---- Changes of the owning client on their way to the server ----
  struct FOwnChange
  {
    int32 Request = 0;
    FString Value;
  };

  // Each setting's newest change made on this machine.
  TMap<FGameplayTag, FOwnChange> OwnChanges;
  int32 LastRequest = 0;

  // The server's value for each setting when it last replicated.
  TMap<FGameplayTag, FString> LastServerValues;

  // The newest change of a setting the server has dealt with.
  int32 GetAckedRequest(FGameplayTag Tag) const;

  // Whether a replicated value is news to this machine: not on the owning
  // client while a newer change of its own is on its way, nor when the server
  // has refused one, which leaves the server's value as it was.
  bool ShouldTakeServerValue(FGameplayTag Tag, const FString &ServerValue, int32 AckedRequest);

  // Brings a setting to the state its definition arrived with.
  void TakeDefinitionState(FGameplayTag Tag, const FString &CurrentValue, const TArray<FString> &LockedOptions, int32 AckedRequest);

  // What follows an accepted change on the machine that made it.
  void FinishChange(UEFModularSettingsBase &Setting, bool bFromLoad);

  // Takes a new setting into the list this machine may add to.
  void AddNewSetting(UEFModularSettingsBase &NewSetting);

  // Whether a runtime setting may be created with this tag here. When the tag is
  // taken, OutExisting is the setting that has it.
  bool CanAddRuntimeSetting(FGameplayTag Tag, const UClass *SettingClass, const TCHAR *FunctionName, UEFModularSettingsBase *&OutExisting) const;

  // Creates a runtime setting on the server and announces it to the clients.
  UEFModularSettingsBase *AddRuntimeSetting(FEFRuntimeSettingDefinition Def);

  // ---- Save coalescing ----
  FTSTicker::FDelegateHandle SaveTicker;
  void CancelSaveTicker();
  EEFSettingsSaveStatus SaveStatus = EEFSettingsSaveStatus::Idle;
  bool bWritingSave = false;
#if WITH_EDITOR
  TMap<FGameplayTag, FString> PersistedValues;
#endif
  bool bSavePending = false;
  void RequestSave();       // Starts/restarts a 0.5s coalescing timer
  void ExecutePendingSave(); // Actually writes to disk

  // An account change must not send this component's values to either user's file.
  int32 ResolveLocalUserIndex(bool bEndingPlay = false) const;
  bool OwnsLoadedSettings() const;
  void WritePlayerSettings(bool bEndingPlay = false);

  FString FirstSaveSlotName = NewSaveSlotName;
  FString SaveSlotName;
  int32 LoadedUserIndex = INDEX_NONE;
  TWeakObjectPtr<ULocalPlayer> LoadedPlayer;
  bool bSlotReadable = false;

#if WITH_DEV_AUTOMATION_TESTS
  // The isolated controller fixture has no signed-in player.
  TOptional<int32> TestPlatformUser;
#endif

  // ---- Migration ----
  // Attempts to migrate from old shared save slot if new slot doesn't exist
  bool TryMigrateFromOldSaveFormat();

  // Keeps a definition's CurrentValue in sync on the server.
  void UpdateDefinitionCurrentValue(FGameplayTag Tag, const FString& NewValue);

  // Tells the owning client that its change has been dealt with.
  void AcknowledgeRequest(FGameplayTag Tag, int32 Request);

  static const FString OldSaveSlotName;     // "PlayerSettingsSave"
  static const FString NewSaveSlotName;     // "EFPlayerSettings"
};
