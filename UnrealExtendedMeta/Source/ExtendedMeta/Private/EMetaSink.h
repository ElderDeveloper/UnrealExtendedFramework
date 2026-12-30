// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "Analytics/EFAnalyticsSubsystem.h"
#include "EMetaBridge.h"
#include "EMetaPolicy.h"

class FEMetaSink final : public IEFAnalyticsSink
{
public:
    FEMetaSink(UEFAnalyticsSubsystem& Source, TSharedRef<IEMetaBridge> InBridge, bool bInTrackingRequired);
    virtual FName GetSinkName() const override { return TEXT("MetaAppEvents"); }
    virtual void SendEvents(const TArray<FEFAnalyticsEvent>& Events) override;
    virtual void Flush(bool bShuttingDown) override;
    virtual void DiscardPending() override;
    virtual FString DescribeStatus() const override;
    bool Active() const;
private:
    bool Map(const FEFAnalyticsEvent& Event, FName& Operation, FEMetaArgs& Args);
    TWeakObjectPtr<UEFAnalyticsSubsystem> Analytics;
    TSharedRef<IEMetaBridge> Bridge;
    FString Session;
    const bool bTrackingRequired;
    EMetaPolicy::FWindow Window;
    TSet<FString> Purchases;
    int64 Submitted = 0;
    int64 Dropped = 0;
};
