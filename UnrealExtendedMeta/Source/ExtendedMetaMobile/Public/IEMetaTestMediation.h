// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"

/**
 * Optional game-supplied bidding adapter. Register one implementation before the first ad request.
 * Only test inventory is supported. An ad callback never grants currency or implies server verification.
 * Keep the adapter registered through outstanding calls. Complete on the game thread.
 */
class IEMetaTestMediation : public IModularFeature
{
public:
    static FName Feature() { return TEXT("ExtendedMeta.TestBidding"); }
    using FComplete = TFunction<void(bool /*succeeded*/, bool /*received reward signal*/)>;
    virtual bool CanUseTestInventory() const = 0;
    virtual void RunTestAd(FGuid Id, bool bShow, bool bRewarded, FString Placement, FComplete Complete) = 0;
    virtual void CancelTestAd(FGuid Id) = 0;
};
