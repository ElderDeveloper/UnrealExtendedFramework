// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSlot.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESQLCheckpoints.generated.h"

class USaveGame;

/** A verified immutable generation. Timestamps are UTC and Bytes measures the SQL file. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSaveInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	FString Slot;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	FString Directory;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	FString Path;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	FDateTime SavedUtc = FDateTime::MinValue();
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	int64 Bytes = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	int64 Generation = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	FESQLUpgradeReport Metadata;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	bool bHasActors = false;
	/** Set by List SQL Save Slots after previewing the requested world plan. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	bool bCompatible = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	FString Error;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLCheckpointOptions
{
	GENERATED_BODY()

	/** Private absolute directory for this slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Saves")
	FString Directory;
	/** Real-time interval in seconds. Set zero for manual checkpoints only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Saves", meta=(ClampMin="0"))
	double IntervalSeconds = 0;
	/** Two or more verified generations, or zero for unlimited. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Saves")
	int32 Retain = 3;
	/** Bound as a single batch. Runs exclusively on the private copy before publication. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Saves")
	TArray<FESQLNamedCommand> Transform;
	/** Optional. Serialize this object's current state at each save. Incompatible with Transform. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL|Saves")
	TObjectPtr<USaveGame> PairedSaveGame = nullptr;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLCheckpointState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	bool bAutoPaused = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	bool bPending = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	bool bSaving = false;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Saves")
	TArray<FName> Blockers;
};

UENUM(BlueprintType)
enum class EESQLCheckpointEvent : uint8 { Started, Saved, Failed };

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FESQLCheckpointNotification, const FString&, ProfileId,
	EESQLCheckpointEvent, Event, const FESQLSaveInfo&, Save, const FString&, Message);
DECLARE_MULTICAST_DELEGATE_FourParams(FESQLCheckpointNative, const FString&, EESQLCheckpointEvent,
	const FESQLSaveInfo&, const FString&);

/** A game instance owns one optional checkpoint schedule per open managed SQL writer. */
UCLASS(BlueprintType)
class EXTENDEDSQL_API UESQLCheckpointSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** A suggested absolute root for the given profile, isolated by PIE instance. Append a private slot name. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Saves")
	FString GetSQLSaveRoot(const FString& ProfileId) const;

	/** Synchronous loading barrier. Includes incompatible and damaged slots with an error, newest first. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves")
	static bool ListSQLSaveSlots(const FString& Root, const FESQLWorldPlan& Plan, TArray<FESQLSaveInfo>& Saves, FString& Error);

	/** Pass the result of List SQL Save Slots to select the latest compatible SQL-only save. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Saves")
	static bool LatestCompatibleSQLSave(const TArray<FESQLSaveInfo>& Saves, FESQLSaveInfo& Save);

	/** Read the latest verified pair from a trusted local directory. Save.Path is the matching immutable SQL file. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves", meta=(DeterminesOutputType="ExpectedClass"))
	static USaveGame* LoadPairedSQLSave(const FString& Directory, TSubclassOf<USaveGame> ExpectedClass,
		FESQLSaveInfo& Save, FString& Error);

	/** Install or replace a schedule while idle. Configuration and blockers end with the session. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves")
	bool ConfigureSQLCheckpoints(const FString& ProfileId, const FESQLCheckpointOptions& Options, FString& Error);

	/** Coalesces manual requests until the next unblocked session update. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves")
	bool RequestSQLCheckpoint(const FString& ProfileId);

	/** Each named blocker defers both timed and manual requests until released. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves")
	bool SetSQLSaveBlocked(const FString& ProfileId, FName Blocker, bool bBlocked);

	/** Restart the timer on resume. Manual requests still work while paused. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves")
	bool PauseSQLAutosave(const FString& ProfileId, bool bPaused);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Saves")
	bool GetSQLCheckpointState(const FString& ProfileId, FESQLCheckpointState& State) const;

	/** Drop pending requests and remove the schedule. Returns false while a save is running. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Saves")
	bool StopSQLCheckpoints(const FString& ProfileId);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Saves")
	FESQLCheckpointNotification OnCheckpoint;
	FESQLCheckpointNative OnCheckpointNative;

private:
	struct FSchedule;
	TMap<FString, TSharedPtr<FSchedule>> Schedules;
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<USaveGame>> PairedGames;
	void UpdateSchedule(FString ProfileId);
	void Detach(FString ProfileId);
	void Notify(const FString& ProfileId, EESQLCheckpointEvent Event, const FESQLSaveInfo& Save, const FString& Message);
};
