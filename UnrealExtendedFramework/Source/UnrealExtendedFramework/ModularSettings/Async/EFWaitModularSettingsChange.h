// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ModularSettings/EFSettingsSources.h"
#include "EFWaitModularSettingsChange.generated.h"


class UEFModularSettingsBase;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnModularSettingsChangeTriggered, UEFModularSettingsBase*, Setting);

UCLASS(meta = (ExposedAsyncProxy = "AsyncTask"))
class UNREALEXTENDEDFRAMEWORK_API UEFWaitModularSettingsChange : public UEFSettingsListener
{
	GENERATED_BODY()

public:
	// Delegate to notify Blueprint when triggered
	UPROPERTY(BlueprintAssignable)
	FOnModularSettingsChangeTriggered OnTriggered;

	// Fires each time a setting changes, in whichever scope has it: local, the world's or the player's (a widget's own
	// player, otherwise the first). That includes a change that still waits for a confirmation, see GetShownValue.
	UFUNCTION(BlueprintCallable, meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"), Category = "Modular Settings|Async")
	static UEFWaitModularSettingsChange* WaitForModularSettingsChange(UObject* WorldContextObject, FGameplayTag SettingTag);

private:
	virtual void ReceiveChange(UEFModularSettingsBase* ChangedSetting) override;

	UPROPERTY()
	FGameplayTag SettingTag;
};
