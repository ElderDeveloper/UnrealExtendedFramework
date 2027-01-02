// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Platform/EFPlatformProvider.h"
#include "EFTestPlatformProvider.generated.h"

/** A store or companion for the platform tests, which register it by hand. Answers immediately unless a test holds its response. Never created by a game instance. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UEFTestPlatformProvider final : public UEFPlatformProviderSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return false; }
	virtual FName GetProviderName() const override { return Store; }
	virtual bool IsCompanion() const override { return bCompanion; }
	virtual bool SupportsFeature(EEFPlatformFeature Feature) const override
	{
		return Feature == EEFPlatformFeature::Achievements ? bHandlesAchievements : OtherFeatures.Contains(Feature);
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
		Answer(TEXT("Unlock ") + AchievementId, OnDone);
	}
	virtual void SetAchievementProgress(const FString& AchievementId, float Progress, FOnResult OnDone) override
	{
		Answer(TEXT("Progress ") + AchievementId, OnDone);
	}
	virtual void SubmitScore(const FString& LeaderboardId, int64 Score, FOnResult OnDone) override
	{
		Answer(FString::Printf(TEXT("Score %s %lld"), *LeaderboardId, Score), OnDone);
	}
	virtual void UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone) override
	{
		LastUpdates = Updates;
		TArray<FString> Parts;
		for (const FEFStatUpdate& Update : Updates)
		{
			Parts.Add(FString::Printf(TEXT("%s %lld"), *Update.ProviderId, Update.Value));
		}
		Answer(FString::Join(Parts, TEXT(" ")), OnDone);
	}
	virtual void SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone) override
	{
		TArray<FString> Parts = { Status };
		for (const TPair<FString, FString>& Property : Properties)
		{
			Parts.Add(Property.Key + TEXT("=") + Property.Value);
		}
		Answer(FString::Join(Parts, TEXT(" ")), OnDone);
	}

	/** The calls since this was asked last. */
	FString TakeCalls()
	{
		const FString Taken = FString::Join(Calls, TEXT(", "));
		Calls.Reset();
		return Taken;
	}

	FName Store;
	FString Account;
	bool bHandlesAchievements = true;
	TArray<EEFPlatformFeature> OtherFeatures;
	bool bCompanion = false;
	bool bReady = false;
	bool bFails = false;
	bool bHold = false;
	FOnResult PendingReply;
	TArray<FString> Unlocks;
	TArray<FEFStatUpdate> LastUpdates;

private:
	void Answer(const FString& Call, const FOnResult& OnDone)
	{
		Calls.Add(Call);
		if (bHold)
		{
			PendingReply = OnDone;
			return;
		}
		OnDone(bFails ? FEFResult::Failure(Store, EFResultCodes::Failed, TEXT("made to fail")) : FEFResult::Success(Store));
	}

	TArray<FString> Calls;
};
