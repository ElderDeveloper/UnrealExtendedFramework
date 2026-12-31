// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ESaveWorldSubsystem.generated.h"

/**
 * Tells the save subsystem that a level starts, and that the game ends. Unreal calls it when players are there and no
 * actor has begun play yet.
 */
UCLASS()
class UESaveWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** For the world settings, an actor that every level has. */
	UFUNCTION()
	void HandleEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);
};
