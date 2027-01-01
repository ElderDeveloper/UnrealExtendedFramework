// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/CancellableAsyncAction.h"
#include "EFSettingsSources.generated.h"

class UEFModularSettingsBase;
class UEFModularSettingsSubsystem;
class UEFPlayerSettingsComponent;
class UEFWorldSettingsComponent;

/** A single real-time poll for all open rows and Blueprint listeners. Value changes stay event-driven. */
namespace EFSettingsSources
{
	FDelegateHandle Watch(FSimpleMulticastDelegate::FDelegate Refresh);
	void StopWatching(FDelegateHandle& Handle);
}

/** Shared lifetime and scope tracking for the two settings watch nodes. */
UCLASS(Abstract)
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsListener : public UCancellableAsyncAction
{
	GENERATED_BODY()

public:
	virtual void Activate() override;
	virtual void SetReadyToDestroy() override;

protected:
	TWeakObjectPtr<UObject> WorldContextObject;
	TWeakObjectPtr<UEFModularSettingsSubsystem> LocalSettings;
	bool bWatchAllPlayers = false;

	/** A null setting means the list of sources changed, including the initial bind. */
	virtual void ReceiveChange(UEFModularSettingsBase* Setting) {}

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFSettingsListenersTest;
#endif
	TWeakObjectPtr<UWorld> ListeningWorld;
	TWeakObjectPtr<UEFWorldSettingsComponent> WorldSettings;
	TArray<TWeakObjectPtr<UEFPlayerSettingsComponent>, TInlineAllocator<2>> PlayerSettings;
	FDelegateHandle RefreshHandle;
	FDelegateHandle CleanupHandle;

	void RefreshSources(bool bInitial = false);
	void OnWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	UFUNCTION()
	void OnSettingChanged(UEFModularSettingsBase* ChangedSetting);
};
