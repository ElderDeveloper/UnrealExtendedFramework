// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "Messages/EFMessageSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESGEffectSubsystem.generated.h"

class FESGEffectAlarm;
struct FESQLSessionEvent;

/** Only explicit profile/scope pairs participate. Each runs on the session's own world clock. */
USTRUCT()
struct EXTENDEDSQLEFFECTS_API FESGEffectBinding
{
	GENERATED_BODY()
	UPROPERTY()
	FString Profile;
	UPROPERTY()
	FString Scope;
	UPROPERTY()
	FString Issuer = TEXT("effect_alarm");
};

/** Game-instance lifecycle for configured host alarms. Close detaches, Ready reinstalls. */
UCLASS(Config=Game)
class EXTENDEDSQLEFFECTS_API UESGEffectSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Register before opening a profile or attach to an already open profile. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Effects")
	bool WatchEffects(const FString& Profile, const FString& Scope, const FString& Issuer);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Effects")
	void UnwatchEffects(const FString& Profile, const FString& Scope);

	/** True when the alarm is installed, including an idle alarm with NextMs = -1. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Effects")
	bool EffectWake(const FString& Profile, const FString& Scope, int64& NextMs) const;
private:
	UPROPERTY(Config)
	TArray<FESGEffectBinding> Bindings;
	TMap<FString,FESGEffectBinding> Registered;
	TMap<FString,TSharedPtr<FESGEffectAlarm>> Alarms;
	FEFMessageListenerHandle ReadyListener, ClosedListener;
	void Ready(FGameplayTag Channel, const FESQLSessionEvent& Event);
	void Closed(FGameplayTag Channel, const FESQLSessionEvent& Event);
	bool Attach(const FString& Key, const FESGEffectBinding& Binding);
};
