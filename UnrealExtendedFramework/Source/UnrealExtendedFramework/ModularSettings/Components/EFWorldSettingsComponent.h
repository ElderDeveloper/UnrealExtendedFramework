// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "UnrealExtendedFramework/ModularSettings/Components/EFSettingsList.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "EFWorldSettingsComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWorldSettingChanged, UEFModularSettingsBase*, Setting);

USTRUCT(BlueprintType)
struct FEFWorldSettingDefinition
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTag Tag;

	UPROPERTY()
	TSoftObjectPtr<UEFModularSettingsBase> Template;

	UPROPERTY()
	FString CurrentValue;

	// Locked options of a MultiSelect setting, kept in sync by the server so
	// clients that built the setting from this definition receive lock state.
	UPROPERTY()
	TArray<FString> LockedOptions;
};

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class UNREALEXTENDEDFRAMEWORK_API UEFWorldSettingsComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	UEFWorldSettingsComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(BlueprintAssignable, Category = "Modular Settings")
	FOnWorldSettingChanged OnSettingChanged;

	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	UEFModularSettingsBase* GetSettingByTag(FGameplayTag Tag) const;

	UFUNCTION(BlueprintCallable, Category = "Modular Settings")
	TArray<UEFModularSettingsBase*> GetSettingsByCategory(FName Category) const;

	UFUNCTION(BlueprintPure, Category = "Modular Settings")
	TArray<UEFModularSettingsBase*> GetAllSettings() const;

	UFUNCTION(BlueprintPure, Category = "Modular Settings")
	bool CanEditSettings() const { return GetOwnerRole() == ROLE_Authority; }

	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
	bool ValidatePendingChanges();

#if WITH_EDITOR
	FString GetSourceAsset(FGameplayTag Tag) const;
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	UEFModularSettingsBase* AddSettingFromTemplate_Local(UEFModularSettingsBase* Template);

	UPROPERTY(EditDefaultsOnly, Instanced, Category = "Modular Settings")
	TArray<TObjectPtr<UEFModularSettingsBase>> DefaultSettings;

	// The server fills this list; on a client every update of it replaces what the
	// client has, so a client adds to LocalSettings.
	UPROPERTY(ReplicatedUsing = OnRep_Settings)
	TArray<TObjectPtr<UEFModularSettingsBase>> Settings;

	// Settings a client built itself, from the definitions below.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UEFModularSettingsBase>> LocalSettings;

	UPROPERTY(ReplicatedUsing = OnRep_SettingDefinitions)
	TArray<FEFWorldSettingDefinition> SettingDefinitions;

	// Helper to find setting index by tag
	int32 FindSettingIndex(FGameplayTag Tag) const;

public:
	// Server-side update through the setting's RequestChange pipeline
	// (refresh -> validate -> set), then Apply. Returns false when the change
	// was rejected (unknown or locked option, out of range) or off-authority.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings", BlueprintAuthorityOnly)
	bool UpdateSettingValue(FGameplayTag Tag, const FString& NewValue);

	// ---- Changes that wait for a confirmation ("Apply On Confirm") ----
	// As in UEFPlayerSettingsComponent, on the server only. The subsystem's
	// ApplyAllChanges, RevertPendingChanges, HasPendingChanges and
	// RevertToPreviousSettings include these.

	// Lets a change wait for ApplyPendingChanges; the clients hear of it then.
	// Returns false off-authority, and when the setting would refuse the value.
	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Confirm")
	bool RequestPendingChange(FGameplayTag Tag, const FString& NewValue);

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
	const FString* FindPendingValue(FGameplayTag Tag) const { return PendingChanges.Find(Tag); }

	// Keeps SettingDefinitions[].LockedOptions in sync on the server. Called by
	// UEFModularSettingsMultiSelect::OnOptionLockChanged; no-op off-authority.
	void UpdateDefinitionLockedOptions(FGameplayTag Tag, const TArray<FString>& InLockedOptions);

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFSettingsWorldConfirmTest;
#endif
	FEFPendingSettingChanges PendingChanges;

	UFUNCTION()
	void OnRep_Settings();

	UFUNCTION()
	void OnRep_SettingDefinitions();

	void UpdateDefinitionCurrentValue(FGameplayTag Tag, const FString& NewValue);
};
