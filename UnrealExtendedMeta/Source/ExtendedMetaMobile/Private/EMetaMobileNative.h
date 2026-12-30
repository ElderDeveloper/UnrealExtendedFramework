// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#include "EMetaBridge.h"

namespace EMetaMobile
{
    // Calls from native UI threads can only test liveness and schedule an isolated game-thread reply.
    bool IsLive(int64 Ticket);
    bool AppleTrackingPermitted();
    void Complete(int64 Ticket, FString Error = {}, FString AccessToken = {}, FString AuthenticationToken = {}, FString RawNonce = {}, bool bTestReward = false);
    bool Submit(int64 Ticket, const FString& Operation, const FEMetaArgs& Args, const FEMetaArgs& Parameters);
    bool SubmitTestAd(int64 Ticket, bool bShow, bool bRewarded, const FString& Placement);
    void ResetTestAds();
    void CancelQueuedAndroid(int64 Ticket);
    void Attach();
    void Detach();
}
