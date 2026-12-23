// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESQLNetworkProbe.generated.h"

namespace ESQLProbe::Network { struct FRun; struct FSoak; }

/** Explicit, isolated loopback transport qualification. */
UCLASS()
class UESQLNetworkProbe : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
private:
	void TickWorld(UWorld* World, ELevelTick TickType, float DeltaTime);
	FDelegateHandle TickHandle;
	TSharedPtr<ESQLProbe::Network::FRun> Run;
	void TickSoak(UWorld& World);
	void StopSoak();
	TSharedPtr<ESQLProbe::Network::FSoak> Soak;
};
