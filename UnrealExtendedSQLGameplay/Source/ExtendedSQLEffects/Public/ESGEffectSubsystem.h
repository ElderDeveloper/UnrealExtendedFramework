// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESGEffectSubsystem.generated.h"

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

/** The former names of the alarm nodes. They start the one alarm of a scope, the same as Watch Gameplay Scope.
 * New projects use that node directly. */
UCLASS(Config=Game)
class EXTENDEDSQLEFFECTS_API UESGEffectSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Register before opening a profile or attach to an already open profile. False when the scope is watched under
	 * another issuer already. That alarm serves Effects as well. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Effects")
	bool WatchEffects(const FString& Profile, const FString& Scope, const FString& Issuer);

	/** Stops the alarm of the scope, for every feature. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Effects")
	void UnwatchEffects(const FString& Profile, const FString& Scope);

	/** True when the alarm is installed, including an idle alarm with NextMs = -1. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Effects")
	bool EffectWake(const FString& Profile, const FString& Scope, int64& NextMs) const;
private:
	UPROPERTY(Config)
	TArray<FESGEffectBinding> Bindings;
};
