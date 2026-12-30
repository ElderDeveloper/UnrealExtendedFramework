// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ESaveableComponent.generated.h"

class AController;
class APawn;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FESaveableComponentEvent);

/**
 * Makes its actor part of the save game: the actor's SaveGame properties (and its components'),
 * its transform, and whether it was destroyed.
 *
 * - Placed actors are saved under their level and name. A placed actor destroyed during play (a
 *   pickup, a killed enemy) stays destroyed when the save is loaded.
 * - Actors spawned at run time get a generated id and are spawned again on load, then restored.
 * - A player's pawn, controller and state, the game mode and game state, and child actors are
 *   restored but never spawned: the game creates them itself. A player's state comes back when that
 *   player has a pawn again, also in a co-op game where players join one by one.
 * - On a client, replicated actors belong to the server and are left alone.
 * - When a streaming level unloads, its actors' state is kept in memory, so it is back when the
 *   level streams in again and is included in the next save.
 *
 * When a level starts, its actors have their saved state before the first of them begins play. In a
 * load into the running level, On After Load is called when all of them have it.
 *
 * Mark the variables to keep with SaveGame (the "SaveGame" checkbox in a Blueprint variable's
 * advanced details, or UPROPERTY(SaveGame) in C++). Implement IESaveable on the actor or its
 * components for OnBeforeSave and OnAfterLoad callbacks.
 */
UCLASS(ClassGroup = "Extended", meta = (BlueprintSpawnableComponent, DisplayName = "Saveable"))
class EXTENDEDSAVE_API UESaveableComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UESaveableComponent();

	/**
	 * A fixed id for this actor. Leave it empty: placed actors then use their level and name, and
	 * spawned actors a generated id. Set it to keep a save working after renaming a placed actor.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Save")
	FName SaveId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Save")
	bool bSaveTransform = true;

	/** A placed actor destroyed during play stays destroyed when the save is loaded. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Save")
	bool bRememberDestruction = true;

	/** Also saves the SaveGame properties of the actor's other components. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Save")
	bool bSaveComponents = true;

	/**
	 * An actor spawned at run time is spawned again on load. Turn this off when the game always spawns
	 * the actor itself, so that it is not there twice, and set a Save Id so that it finds its state.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Save")
	bool bRespawnOnLoad = true;

	/** Just before the actor's state is written. */
	UPROPERTY(BlueprintAssignable, Category = "Save")
	FESaveableComponentEvent OnSaving;

	/** Just after the actor's state was restored from a save. */
	UPROPERTY(BlueprintAssignable, Category = "Save")
	FESaveableComponentEvent OnLoaded;

	/** The id the actor is saved under. Valid from BeginPlay. */
	UFUNCTION(BlueprintPure, Category = "Save")
	FName GetResolvedSaveId();

	/** True for actors that are part of a level, false for actors spawned at run time. */
	UFUNCTION(BlueprintPure, Category = "Save")
	bool IsPlacedInLevel() const;

	/** Whether a load spawns this actor when it is missing. */
	bool IsRespawnedOnLoad() const;

	/** Whether a load can match the saved state with this actor again. False for one the game creates anew every time without a Save Id. */
	bool CanBeRestored() const;

	/** True for a player's pawn, controller or state, once the player is known. */
	bool BelongsToPlayer() const { return !PlayerSaveId.IsNone(); }

	/** The id of a player's actor, or None. */
	FName GetPlayerSaveId() const { return PlayerSaveId; }

	/** False for a replicated actor on a client: its state is the server's to save and restore. */
	bool HasSaveAuthority() const;

	/** Gives a respawned actor the id it was saved under. Called by the save subsystem before BeginPlay. */
	void SetRuntimeSaveId(FName InId);

	/** Ties the actor to a player. Called by the save subsystem once it knows whose the actor is. */
	void SetPlayerSaveId(FName InId) { PlayerSaveId = InId; }

	/** The id of an actor that needs no Saveable component to be the same in every run: one placed in a level, or the game mode or game state. None for others. */
	static FName GetFixedSaveId(const AActor& Actor);

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class UESaveSubsystem;

	/** Pawns only: a player's pawn is recognized when the player takes control of it. */
	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	/** The generated id of a spawned actor. */
	FName RuntimeSaveId;

	/** The id of a player's actor, the same every run. */
	FName PlayerSaveId;

	/** Resolved on first use, once the actor knows whether it was placed. */
	FName CachedSaveId;

	/** The load whose state the actor has, counted by the save subsystem. */
	int32 RestoredLoad = INDEX_NONE;
};
