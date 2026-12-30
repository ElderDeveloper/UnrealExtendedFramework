// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveableInterface.h"
#include "GameFramework/SaveGame.h"
#include "ESaveObject.generated.h"

/**
 * A game's own class for what it saves. Every variable in it is saved, marked or not, except Transient ones, and so
 * are objects that live in it.
 *
 *     UCLASS()
 *     class UMyProgress : public UESaveObject
 *     {
 *         GENERATED_BODY()
 *
 *     public:
 *         UPROPERTY(BlueprintReadWrite, Category = "Progress")
 *         int32 Money = 0;
 *     };
 *
 *     UESaveSubsystem::Get(this)->GetSaveObject<UMyProgress>()->Money += 50;
 *
 * The save subsystem makes the object, one for each class: Get Save Object returns the one of the slot that is being
 * played, Get Profile Object the one in the player's profile. Its events are those of the Saveable interface. On After
 * Load runs whenever it got its values: from a save, or the defaults of a new game.
 *
 * Any other USaveGame class works in the same way. This one adds the version of its data.
 */
UCLASS(Abstract, Blueprintable)
class EXTENDEDSAVE_API UESaveObject : public USaveGame, public IESaveable
{
	GENERATED_BODY()

public:
	/**
	 * Raise it when what older saves hold needs a repair, and do that in On Upgrade. If older builds of the game must
	 * leave the new saves alone, such as one on the player's second computer, raise Current Schema Version too.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Save", meta = (ClampMin = "0"))
	int32 DataVersion = 0;

	/**
	 * Called when the values come from a save with an older Data Version, before On After Load. Variables that did not
	 * exist then have their defaults. SavedVersion is 0 for a save from before the class had a version.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Extended Save")
	void OnUpgrade(int32 SavedVersion);
	virtual void OnUpgrade_Implementation(int32 SavedVersion) {}

	/** Lets its Blueprints use nodes that need a world. */
	virtual UWorld* GetWorld() const override;
};
