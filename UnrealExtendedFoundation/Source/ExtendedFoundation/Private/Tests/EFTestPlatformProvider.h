// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Platform/EFPlatformProvider.h"
#include "EFTestPlatformProvider.generated.h"

/** Manually registered by platform queue tests. Never created by a game instance. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UEFTestPlatformProvider final : public UEFPlatformProviderSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return false; }
	virtual FName GetProviderName() const override { return Store; }
	virtual bool SupportsFeature(EEFPlatformFeature Feature) const override
	{
		return Feature == EEFPlatformFeature::Achievements && bHandlesAchievements;
	}
	virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const override
	{
		return bReady && SupportsFeature(Feature);
	}
	virtual FEFPlatformUser GetLocalUser() const override
	{
		FEFPlatformUser User;
		User.Provider = Store;
		User.UserId = Account;
		User.bSignedIn = !Account.IsEmpty();
		return User;
	}
	virtual void UnlockAchievement(const FString& AchievementId, FOnResult OnDone) override
	{
		Unlocks.Add(AchievementId);
		OnDone(FEFResult::Success(Store));
	}

	FName Store;
	FString Account;
	bool bHandlesAchievements = true;
	bool bReady = false;
	TArray<FString> Unlocks;
};
