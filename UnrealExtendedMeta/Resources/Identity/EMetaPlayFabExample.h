// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EMetaFacebookInput.h"
#include "Shared/EPFSubsystem.h"
#include "EMetaPlayFabExample.generated.h"

class FEFHttpOperation;

/** Optional consumer example. Each game instance shares one PlayFab session among its subsystems. */
UCLASS()
class UEMetaPlayFabExample final : public UEPFSubsystem
{
    GENERATED_BODY()
public:
    /** Capture both values before Mobile.Login. The ticket is empty for SignIn. */
    void Authenticate(uint64 ExpectedGeneration, const FString& ExpectedTicket, EMetaFacebook::EIntent Intent,
                      const FEMetaReply& Reply, EMetaFacebook::FDone Done);
    void CancelPending();
    virtual void Deinitialize() override;

private:
    void Finish(const FEFResult& Result);
    TSharedPtr<FEFHttpOperation> Active;
    EMetaFacebook::FDone Pending;
    bool bClosing = false;
};
