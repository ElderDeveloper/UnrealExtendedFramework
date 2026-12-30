// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Platform/EFPlatformProvider.h"
#include "EMetaBridge.h"
#include "EMetaQuestGuards.h"
#include "EMetaQuestProvider.generated.h"

class UEFPlatformSubsystem;
class UEMetaSubsystem;

UCLASS()
class UEMetaQuestProvider final : public UEFPlatformProviderSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual FName GetProviderName() const override { return TEXT("MetaQuest"); }
    virtual bool SupportsFeature(EEFPlatformFeature Feature) const override;
    virtual bool IsFeatureAvailable(EEFPlatformFeature Feature) const override;
    virtual FEFPlatformUser GetLocalUser() const override;

    virtual void UnlockAchievement(const FString& Id, FOnResult OnDone) override;
    virtual void SetAchievementProgress(const FString& Id, float Progress, FOnResult OnDone) override;
    virtual void QueryAchievements(FOnAchievements OnDone) override;
    virtual void SubmitScore(const FString& Id, int64 Score, FOnResult OnDone) override;
    virtual void QueryLeaderboard(const FString& Id, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone) override;
    virtual void SetPresence(const FString& Status, const TMap<FString,FString>& Properties, FOnResult OnDone) override;

    void ObserveQueueUser(uint64 Current, EMetaQuest::EQueueObservation Observation);

private:
    EMetaQuest::FQueueOwner QueuedOwner;
    TWeakObjectPtr<UEFPlatformSubsystem> WriteQueue;
    TWeakObjectPtr<UEMetaSubsystem> Requests;
    void Run(FName Operation, FEMetaArgs Args, FEMetaDone Done);
    TSet<FGuid> Outstanding;
    bool bStopping = false;
};
