// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Async/EFPendingCalls.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Analytics/EFAnalyticsTypes.h"
#include "EMetaBridge.h"
#include "EMetaSubsystem.generated.h"

class UEFAnalyticsSubsystem;
class FEMetaSink;

UCLASS()
class EXTENDEDMETA_API UEMetaSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure, Category="Extended Framework|Meta", meta=(WorldContext="WorldContextObject"))
    static UEMetaSubsystem* Get(const UObject* WorldContextObject);

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    UFUNCTION(BlueprintPure, Category="Extended Framework|Meta")
    FName GetBuildProfile() const;

    UFUNCTION(BlueprintPure, Category="Extended Framework|Meta")
    EEMetaCapability GetCapability(FName Operation) const;

    /** Supply independent host decisions. No raw age or region is collected. False revokes permission. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Meta")
    void SetMeasurementAllowed(bool bAllowed, bool bAgePermits = false, bool bRegionPermits = false, bool bRequiresTracking = true);

    UFUNCTION(BlueprintPure, Category="Extended Framework|Meta")
    bool IsMeasurementActive() const;

    UPROPERTY(BlueprintAssignable, Category="Extended Framework|Meta")
    FEMetaStateEvent OnStateChanged;

    /** Game thread only. Disabled and invalid requests may complete inline.
     * Quest.Unlock and Quest.SubmitScore accept either Id (native) or CatalogId (configured game id).
     */
    FGuid Execute(FName Operation, const FEMetaArgs& Args, FEMetaDone Done);

    UFUNCTION(BlueprintCallable, Category="Extended Framework|Meta")
    bool CancelRequest(FGuid RequestId);

#if WITH_DEV_AUTOMATION_TESTS
    /** Only available on Off targets with no vendor bridge. */
    bool AttachTestBridge(TSharedPtr<IEMetaBridge> TestBridge);
#endif

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend class FEMetaLifecycleTest;
#endif
    struct FRequest
    {
        int64 Id;
        double Deadline;
        uint64 Generation;
        float TimeoutSeconds;
        TFunction<void()> CancelLoad;
    };

    UFUNCTION()
    void ConsentChanged(EEFAnalyticsConsent NewConsent);
    void RefreshMeasurement();
    void Attach(TSharedPtr<IEMetaBridge> InBridge);
    void Receive(FName Kind);
    bool Tick(float Delta);
    void StartCatalogWrite(FGuid RequestId, FName Operation, const FEMetaArgs& Args, float Limit);
    void Dispatch(FGuid RequestId, FName Operation, const FEMetaArgs& Args);
    void Complete(FGuid RequestId, FEMetaReply Reply);
    void Abort(FGuid RequestId, const FEFResult& Failure);
    void InvalidateAccount();
    void StopMeasurement();

    TEFPendingCalls<FEMetaReply> Pending;
    TMap<FGuid, FRequest> Requests;
    FGuid IdentityRequest;
    TSharedPtr<IEMetaBridge> Bridge;
    TSharedPtr<FEMetaSink> Sink;
    TWeakObjectPtr<UEFAnalyticsSubsystem> Analytics;
    FTSTicker::FDelegateHandle TickHandle;
    FDelegateHandle BackgroundHandle;
    FDelegateHandle ForegroundHandle;
    int32 StatusHandle = INDEX_NONE;
    uint64 Generation = 0;
    FName LastReadiness;
    bool bLastReady = false;
    bool bStopping = false;
    bool bChangingAccount = false;
    bool bConfigured = true;
    bool bPermission = false;
    bool bTrackingRequired = true;
    bool bOwnsNative = false;
};
