// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESQLCommandStorm.generated.h"

namespace ESQLProbe::Storm { struct FRun; }

/** Loopback test with -ESQLStorm. Two honest guests trade and transfer in a busy world while a third one floods the host. */
UCLASS()
class UESQLCommandStorm : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
private:
	void TickWorld(UWorld* World, ELevelTick TickType, float DeltaTime);
	FDelegateHandle TickHandle;
	TSharedPtr<ESQLProbe::Storm::FRun> Run;
};
