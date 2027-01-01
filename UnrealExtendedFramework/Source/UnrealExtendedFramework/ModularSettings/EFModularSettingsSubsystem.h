// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "GameplayTagContainer.h"
#include "Engine/DataAsset.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/EFDeveloperSettings.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Settings/EFModularSettingsBase.h"
#include "UnrealExtendedFramework/ModularSettings/Device/EFModularSettingsDeviceRules.h"
#include "UnrealExtendedFramework/ModularSettings/Rendering/EFViewAdjustments.h"
#include "UnrealExtendedFramework/ModularSettings/SaveGame/EFSettingsSaveGame.h"
#include "EFModularSettingsSubsystem.generated.h"

class FEFSettingsViewExtension;
class UEFAudioMixProfile;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSettingsSaved);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSettingsLoaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEFSettingsSaveStatusChanged, EEFSettingsSaveStatus, Status, int64, RequestId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSettingsChanged, UEFModularSettingsBase*, Setting);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnDeviceRulesChanged);



UCLASS(BlueprintType, meta = (DisplayName = "Modular Settings Container"))
class UNREALEXTENDEDFRAMEWORK_API UEFModularSettingsContainer : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Instanced, Category = "Modular Settings")
	TArray<TObjectPtr<UEFModularSettingsBase>> Settings;
};

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Extended Settings"))
class UNREALEXTENDEDFRAMEWORK_API UEFModularProjectSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Config, Category = "Modular Settings", meta = (AllowedClasses = "/Script/UnrealExtendedFramework.EFModularSettingsContainer"))
	TArray<TSoftObjectPtr<UEFModularSettingsContainer>> LocalSettingsContainers;

	/** Optional. Channels join local settings before device rules and sparse saves are resolved. */
	UPROPERTY(EditDefaultsOnly, Config, Category = "Modular Settings")
	TSoftObjectPtr<UEFAudioMixProfile> AudioMixProfile;

	UPROPERTY(EditDefaultsOnly, Config, Category = "Modular Settings", meta = (AllowedClasses = "/Script/UnrealExtendedFramework.EFModularSettingsContainer"))
	TArray<TSoftObjectPtr<UEFModularSettingsContainer>> WorldSettingsContainers;

	UPROPERTY(EditDefaultsOnly, Config, Category = "Modular Settings", meta = (AllowedClasses = "/Script/UnrealExtendedFramework.EFModularSettingsContainer"))
	TArray<TSoftObjectPtr<UEFModularSettingsContainer>> PlayerSettingsContainers;

	/**
	 * Local settings that belong to the device rather than the player, as gameplay tags; a tag also
	 * covers its children (Settings.Graphics covers every graphics setting). They are saved per device
	 * family, so a PC and a Steam Deck sharing one cloud save each keep their own. A setting's own Scope
	 * overrides this list. List exact tags where a parent would catch personal settings too (FOV and
	 * language usually sit beside display settings).
	 */
	UPROPERTY(EditDefaultsOnly, Config, Category = "Device Rules")
	TArray<FString> DeviceScopedSettings;

	/**
	 * Read [<Profile> ModularSettingsDeviceRules] sections from DeviceProfiles.ini and apply them to
	 * local settings (defaults, availability, options, ranges). Off, every setting keeps its authored
	 * default and stays visible.
	 */
	UPROPERTY(EditDefaultsOnly, Config, Category = "Device Rules")
	bool bApplyDeviceRules = true;

	/** Register device-scoped render modes, manual scale, TSR and supersampling presets.
	 * Existing authored rows take precedence. Off preserves the original upscaler-only setup. */
	UPROPERTY(EditDefaultsOnly, Config, Category = "Rendering")
	bool bEnableRenderSettings = false;
};


UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFModularSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:

	UPROPERTY(BlueprintAssignable, Category = "Modular Settings")
	FOnSettingsChanged OnSettingsChanged;
	
	virtual void Initialize(FSubsystemCollectionBase&) override;
	virtual void Deinitialize() override;

	/** Local operations for an opt-in menu. These never commit another player's draft. */
	TArray<UEFModularSettingsBase*> GetSettingsInApplyOrder() const;
	void ApplyLocalChanges(FGameplayTag Category = FGameplayTag(), bool bRemovedHeldValue = false);
	void RevertLocalChanges();
	bool HasPendingLocalChanges() const;

	/** Data for the inspector. A sparse save omits settings at their default. */
	bool GetPersistedValue(FGameplayTag Tag, FString& OutValue) const;
	bool GetHeldValue(FGameplayTag Tag, FString& OutValue) const;
	FString GetSourceAsset(FGameplayTag Tag) const { return SourceAssets.FindRef(Tag); }
	int64 GetLastChangeSerial(FGameplayTag Tag) const { return LastChanges.FindRef(Tag); }

	UFUNCTION(BlueprintPure, Category = "Modular Settings|Saving")
	EEFSettingsSaveStatus GetSaveStatus() const { return SaveStatus; }

	/** Resubmit the failed snapshot without applying the settings twice. */
	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Saving")
	bool RetrySave();

	UPROPERTY(BlueprintAssignable, Category = "Modular Settings|Saving")
	FOnEFSettingsSaveStatusChanged OnSaveStatusChanged;

	// ---- Confirming changes ----
	// These four cover the changes that were requested without applying them, in every scope: the local settings, the
	// local players' and, on the server, the world's.

	// Applies and saves every change that waits
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void ApplyAllChanges();

	// Drops every change that waits
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void RevertPendingChanges();

	// Puts back what the last ApplyAllChanges replaced
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void RevertToPreviousSettings();
	
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void RefreshAllSettings();

	// Check if there are unapplied changes
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	bool HasPendingChanges() const;

	// Resets the local settings under a tag (an invalid one means all of them), then applies and saves them
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void ResetToDefaults(FGameplayTag CategoryTag);
	
	// Persistence of the local settings. The subsystem loads and saves by itself; these are for a game that needs more.
	// Both saves write every value as it is now, with a change that waits for a confirmation.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void SaveToDisk();
	
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void LoadFromDisk();

	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void SaveToDiskAsync();

	// SaveToDiskAsync without the changes that wait: the save that follows a setting applied at once.
	void SaveConfirmedToDiskAsync();

	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void LoadFromDiskAsync();
	
	// True if the tag exists in any scope: Player (PlayerState component), World
	// (GameState component), or Local (this subsystem). Only local settings are
	// stored here; the other scopes are resolved through the current world.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	bool HasSetting(FGameplayTag Tag) const;

	// True only if the tag is a Local setting owned by this subsystem.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	bool HasLocalSetting(FGameplayTag Tag) const { return Settings.Contains(Tag); }

	// Register setting (called by registry)
	void RegisterSetting(UEFModularSettingsBase* Setting, const UObject* SourceAsset = nullptr);

	// Get setting by category
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	TArray<UEFModularSettingsBase*> GetSettingsByCategory(FName Category) const;

	/** The asynchronous settings write succeeded. */
	UPROPERTY(BlueprintAssignable, Category = "Modular Settings")
	FOnSettingsSaved OnSettingsSaved;

	/** The asynchronous settings write failed, including when a backup could not be made. */
	UPROPERTY(BlueprintAssignable, Category = "Modular Settings")
	FOnSettingsSaved OnSettingsSaveFailed;

	UPROPERTY(BlueprintAssignable, Category = "Modular Settings")
	FOnSettingsLoaded OnSettingsLoaded;

	/**
	 * The device rules were resolved again (device profile switch, or machine capabilities known once
	 * the PostEngineInit phase completed): availability, offered options and defaults may have changed.
	 * Settings pages rebuild their rows on this. OnSettingsChanged has already fired for every setting.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Modular Settings|Device")
	FOnDeviceRulesChanged OnDeviceRulesChanged;

	/** The device profile the rules were resolved for. */
	UFUNCTION(BlueprintPure, Category = "Modular Settings|Device")
	FString GetActiveDeviceProfileName() const { return DeviceRules.ActiveProfile; }

	/** The save bucket device-scoped settings use on this device ("Desktop", "SteamDeck"). */
	UFUNCTION(BlueprintPure, Category = "Modular Settings|Device")
	FString GetDeviceFamily() const { return DeviceRules.DeviceFamily; }

	/** Rule sections applied because a hardware rule matched this machine. */
	UFUNCTION(BlueprintPure, Category = "Modular Settings|Device")
	TArray<FString> GetMatchedHardwareRuleSections() const { return DeviceRules.HardwareSections; }

	/**
	 * The saved values as read from disk, before any of them reaches a setting: the player's own and this device family's.
	 * Both are empty when there is no save yet. A game mends here what an older build of its own saved wrong, once, by
	 * editing or removing entries; a value taken out follows the device default again. Bind at module startup, before a
	 * game instance starts.
	 */
	using FStoredValues = TMap<FGameplayTag, FString>;
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnStoredValuesLoaded, FStoredValues& /*UserValues*/, FStoredValues& /*DeviceValues*/);
	static FOnStoredValuesLoaded& OnStoredValuesLoaded();

	/** Everything the device rules resolved to. */
	const FEFResolvedDeviceRules& GetDeviceRules() const { return DeviceRules; }

	/** The hardware the rules were evaluated against. */
	const FEFDeviceHardwareInfo& GetDeviceHardware() const { return DeviceRules.Hardware; }

	/** Resolves the device rules again and re-applies every local setting. */
	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Device")
	void RefreshDeviceRules();

	/** Whether a setting is saved per device family (see UEFModularProjectSettings::DeviceScopedSettings). */
	UFUNCTION(BlueprintPure, Category = "Modular Settings|Device")
	bool IsDeviceScoped(const UEFModularSettingsBase* Setting) const;

	/**
	 * Applies the local settings that work on the player's controller (bNeedsPlayerController) again. The plugin
	 * calls this each time a local player gets a controller: at the start of the game, and after every map change.
	 */
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	void ApplyPlayerControllerSettings();

	/**
	 * Puts back the value that was saved for a setting, if the setting could not take it when it was loaded and can
	 * now: its option list has been filled, or the option is no longer locked. Does nothing once the player has
	 * chosen something else. Refreshing a setting (RefreshNow) and unlocking an option call this.
	 */
	void RetryHeldValue(UEFModularSettingsBase* Setting);

	/** Changes this game's views on top of its cameras and volumes: what Brightness, Contrast and Saturation do. */
	void AdjustViews(TFunctionRef<void(FEFViewAdjustments&)> Change);

	UPROPERTY(Transient)
	TObjectPtr<UEFAudioMixProfile> InstalledAudioProfile;

	/* Storage */
	UPROPERTY()
	TMap<FGameplayTag, TObjectPtr<UEFModularSettingsBase>> Settings;
	
	// Snapshot Storage for reverting after apply
	UPROPERTY()
	TMap<FGameplayTag, FString> PreviousSettingsSnapshot;
	
public:
	// Typed lookup across all scopes (see GetSettingByTag).
	template<typename T>
	T* GetSetting(FGameplayTag Tag) const
	{
		return Cast<T>(GetSettingByTag(Tag));
	}

	// Finds the setting in any scope: Local (this subsystem) first, then Player
	// (PlayerState component) and World (GameState component), which are resolved
	// through the current world.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	UEFModularSettingsBase* GetSettingByTag(FGameplayTag Tag) const;

	// Local-scope only: the settings owned by this subsystem. Use this for
	// anything that reads or writes the local save (console commands, the
	// library's Local source) so a same-named Player/World setting is not
	// mutated outside its component's replication path.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	UEFModularSettingsBase* GetLocalSettingByTag(FGameplayTag Tag) const
	{
		return Settings.FindRef(Tag);
	}

private:
	friend class UEFRenderSettingsLibrary;
	friend class FEFSettingCommits;
	TMap<FGameplayTag, FString> SourceAssets;
	TMap<FGameplayTag, int64> LastChanges;
	int64 ChangeSerial = 0;

	// Keep the durable image separate from the working values used to build successive writes.
	UPROPERTY(Transient)
	TObjectPtr<UEFSettingsSaveGame> PersistedSnapshot;
	UPROPERTY(Transient)
	TObjectPtr<UEFSettingsSaveGame> FailedSnapshot;
	EEFSettingsSaveStatus SaveStatus = EEFSettingsSaveStatus::Idle;
	int64 WriteSequence = 0;
	bool bStopping = false;
	void SetSaveStatus(EEFSettingsSaveStatus Status, int64 Request);
	void WriteSettings(bool bConfirmedOnly, bool bAsync, UEFSettingsSaveGame* Retry = nullptr);
	void FinishWrite(int64 Request, UEFSettingsSaveGame* Image, bool bAsync, bool bSuccess);
	void RequestLoad(bool bAsync, bool bNotify = true);
	friend struct FEFRenderSession;
	TSharedPtr<struct FEFRenderSession> RenderSession;

	friend struct FEFSettingsTestAccess;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFLocalPersistenceTest;
#endif

	/** The settings file. */
	FString SaveSlotName = TEXT("ModularSettingsSave");
	FEFSettingsSlotGuard SlotGuard;
	// Only the latest load may release the write guard or change the settings.
	uint64 LoadSequence = 0;
	bool bAwaitingAsyncLoad = false;
	uint64 BeginAsyncLoad();

	/** A saved value its setting could not take, and the value the setting got instead. */
	struct FHeldValue
	{
		FString Value;
		FString StandIn;
	};

	/** Keeps a saved value in the save file while the setting holds something else (the value it has now). */
	void HoldValue(const UEFModularSettingsBase& Setting, const FString& SavedValue);

	/** Remembers a setting's value as the saved one and applies it. */
	void CommitAndApply(UEFModularSettingsBase& Setting);

	/** Applies one setting. Overall Quality then leaves the settings it manages alone, because they are applied on their own. */
	void ApplyAlone(UEFModularSettingsBase& Setting);

	/** Takes a save read from disk (or none): migrates version 1, remembers every bucket, applies values. */
	void ProcessLoadedSave(UEFSettingsSaveGame* LoadedGame, bool bNotify = true);
	void HandleAsyncLoadComplete(const FString& SlotName, int32 UserIndex, class USaveGame* LoadedGame, uint64 Request);

	/** Keeps the version 1 file as <slot>_v1, then keeps the user-scoped values that are still valid. */
	void MigrateVersion1Save(const UEFSettingsSaveGame& LoadedGame);

	/** A version 2 save of the current state: sparse, user values plus every device family's bucket. */
	UEFSettingsSaveGame* BuildSaveGame(bool bConfirmedOnly);

	void SaveLocalSettings(bool bConfirmedOnly);

	/** What to write for a setting: false when nothing should be written (the value is the default). */
	bool DetermineValueToWrite(const UEFModularSettingsBase* Setting, FString& OutValue);

	/** The value the loaded save holds for a setting, from the bucket the setting belongs to. */
	const FString* FindStoredValue(const UEFModularSettingsBase* Setting) const;

	void ResolveDeviceRules();
	void ApplyDeviceRulesToSettings();
	void ResolveSettingDefaults();
	void ApplyStoredValues();
	void ApplyAllSettingsInOrder();

	/** Re-resolve after a device profile switch or once machine capabilities are known. */
	void ReapplyDeviceRules(const TCHAR* Reason, bool bSaveCurrentFamilyFirst);
	void HandleActiveDeviceProfileChanged();
	void ScheduleDeviceRulesReapply(const TCHAR* Reason, bool bSaveCurrentFamilyFirst);

	void HandleDeviceDumpCommand(const TArray<FString>& Args);

	/** Hands ViewAdjustments to the view extension, which exists from the first adjustment on. */
	void UpdateViewExtension();

	FEFViewAdjustments ViewAdjustments;
	TSharedPtr<FEFSettingsViewExtension, ESPMode::ThreadSafe> ViewExtension;

	/** Resolved device rules for the active device profile. */
	FEFResolvedDeviceRules DeviceRules;

	/** User preferences as last loaded or staged for writing. */
	TMap<FGameplayTag, FString> LoadedUserValues;

	/** Device preferences as last loaded or staged for writing. */
	TMap<FString, TMap<FGameplayTag, FString>> LoadedDeviceBuckets;

	/**
	 * Saved values that cannot be applied: on this device (Hidden/Locked setting, hidden option) or for now (no
	 * options yet, locked option). Written back unchanged; see RetryHeldValue.
	 */
	TMap<FGameplayTag, FHeldValue> HeldValues;

	/** Device-scoped tags from the project settings. */
	TArray<FGameplayTag> DeviceScopedTags;

	/**
	 * Set while saved values are being put into the settings. A preset applied on the way (Overall
	 * Quality pushing its sub-settings, possibly with immediate apply) can ask for a save; writing then
	 * would store a half-loaded state and overwrite the values still to be read, so saves wait.
	 */
	bool bApplyingStoredValues = false;

	/** Hands the quality levels to the renderer once the engine has started (Initialize runs before that in a game). */
	void HandleEngineStarted();

	FDelegateHandle EngineStartedHandle;
	FDelegateHandle DeviceProfileChangedHandle;
	FDelegateHandle LoadingPhaseHandle;
	FTSTicker::FDelegateHandle PendingReapplyHandle;
	bool bPendingReapplySavesFirst = false;
	FString PendingReapplyReason;

	void RegisterConsoleCommands();
	void UnregisterConsoleCommands();
	void RegisterConsoleCommand(const TCHAR* Name, const TCHAR* Help, const FConsoleCommandWithArgsDelegate& Delegate);
	bool ApplyConsoleSettingValue(FGameplayTag Tag, const FString& ValueString, const TCHAR* CommandLabel);
	void LogSettingValue(FGameplayTag Tag, const TCHAR* Label) const;
	void LogUpscalerStatus() const;

	void HandleSetCommand(const TArray<FString>& Args);
	void HandleUpscalerSetCommand(const TArray<FString>& Args);
	void HandleUpscalerDLSSModeCommand(const TArray<FString>& Args);
	void HandleUpscalerDLSSRayReconstructionCommand(const TArray<FString>& Args);
	void HandleUpscalerFSRModeCommand(const TArray<FString>& Args);
	void HandleUpscalerFSRSharpnessCommand(const TArray<FString>& Args);
	void HandleUpscalerXeSSQualityModeCommand(const TArray<FString>& Args);
	void HandleUpscalerFrameGenerationCommand(const TArray<FString>& Args);
	void HandleRenderCommand(const TArray<FString>& Args);
	void HandleUpscalerResolutionScaleCommand(const TArray<FString>& Args);
	void HandleUpscalerStatusCommand(const TArray<FString>& Args);
	void HandleDisplayTestAspectCommand(const TArray<FString>& Args);

	TArray<FString> RegisteredConsoleCommands;
};
