// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFModularSettingsLibrary.h"
#include "SaveGame/EFSettingsSaveGame.h"
#include "Settings/InputBinding/EFLocalInputBindings.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "EFSettingsSession.generated.h"

class UEFModularSettingsSubsystem;
class UEFPlayerSettingsComponent;
class UEFWorldSettingsComponent;

/** Scopes the menu owns until Apply or Discard. Player and bindings always mean the owning local player. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFSettingsSessionOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings") bool bLocal = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings") bool bPlayer = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings") bool bWorld = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings") bool bBindings = false;

	bool SharesScope(const FEFSettingsSessionOptions& Other) const
	{
		return (bLocal && Other.bLocal) || (bWorld && Other.bWorld);
	}
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFSettingsDifference
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Settings") EEFSettingsSource Source = EEFSettingsSource::Local;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") FGameplayTag Tag;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") FString Applied;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") FString Draft;
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFSettingsPendingChanges
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Settings") TArray<FEFSettingsDifference> Settings;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") TArray<FEFInputBindingChange> Bindings;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") bool bInputConflict = false;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") bool bRenderPreview = false;
};

UENUM(BlueprintType)
enum class EEFSettingsSessionResult : uint8
{
	Inactive,
	Busy,
	SourceChanged,
	InvalidValue,
	BindingProfileChanged,
	BindingConflict,
	PreviewRequiresDecision,
	Ready,
	Applied,
	AppliedSaveFailed,
	/** A source changed during a callback. Check each scope before opening another session. */
	Interrupted
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFSettingsSessionSaveStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Settings") EEFSettingsSaveStatus Local = EEFSettingsSaveStatus::Idle;
	UPROPERTY(BlueprintReadOnly, Category = "Settings") EEFSettingsSaveStatus Player = EEFSettingsSaveStatus::Idle;
	/** Enhanced Input accepts a save request without reporting the final disk result. */
	UPROPERTY(BlueprintReadOnly, Category = "Settings") bool bBindingSaveFailed = false;
};

/**
 * Optional one-shot menu session. Open before editing, then use the normal deferred row setters and binding nodes.
 * Local and World are shared, so only one local player can own each at a time. Existing drafts are never adopted.
 * Instant edits stay instant. Confirm or cancel a render preview separately. Closing a menu must discard its session.
 */
UCLASS(BlueprintType)
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsSession : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Session")
	bool BeginSettingsSession(FEFSettingsSessionOptions Options);

	UFUNCTION(BlueprintPure, Category = "Modular Settings|Session")
	bool IsSessionActive() const { return bActive; }

	UFUNCTION(BlueprintPure, Category = "Modular Settings|Session")
	bool HasPendingChanges() const;

	UFUNCTION(BlueprintPure, Category = "Modular Settings|Session")
	TArray<FEFSettingsDifference> GetSettingsDiff() const;

	UFUNCTION(BlueprintPure, Category = "Modular Settings|Session")
	FEFSettingsPendingChanges GetPendingChanges() const;

	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Session")
	EEFSettingsSessionResult ValidateChanges();

	/** Preflight every selected scope. Applied confirms runtime changes, not disk completion or server acceptance. */
	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Session")
	EEFSettingsSessionResult ApplyChanges();

	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Session")
	bool DiscardChanges();

	/** Current state of the selected stores, also available after Apply. */
	UFUNCTION(BlueprintPure, Category = "Modular Settings|Session")
	FEFSettingsSessionSaveStatus GetSaveStatus() const;

	/** Retries failed stores only, without applying any rows or changing input mappings. */
	UFUNCTION(BlueprintCallable, Category = "Modular Settings|Session")
	bool RetrySave();

	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;
	virtual void Deinitialize() override;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFSettingsSessionTest;
#endif
	bool Begin(UWorld* World, const FEFSettingsSessionOptions& Options);
	bool SourcesCurrent() const;
	bool OwnsBindings() const;
	EEFSettingsSessionResult CheckChanges() const;
	void Finish(bool bDiscard);
	void OnWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	bool bActive = false;
	bool bBusy = false;
	TWeakObjectPtr<UWorld> SessionWorld;
	TWeakObjectPtr<UEFModularSettingsSubsystem> Local;
	TWeakObjectPtr<UEFPlayerSettingsComponent> PlayerSettings;
	TWeakObjectPtr<UEFWorldSettingsComponent> WorldSettings;
	TWeakObjectPtr<UEFLocalInputBindings> Input;
	FEFSettingsSessionOptions Scopes;
	int32 UserId = INDEX_NONE;
	uint64 EditId = 0;
	FDelegateHandle CleanupHandle;
};
