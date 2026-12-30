// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EMetaFacebookInput.h"
#include "Shared/EPFSubsystem.h"
#include "EMetaPlayFabExample.generated.h"

class FEFHttpOperation;

/** Optional consumer example. PlayFab's shared session is process-wide. Use one player per process. */
UCLASS()
class UEMetaPlayFabExample final : public UEPFSubsystem
{
    GENERATED_BODY()
public:
    /** Capture the current session ticket before Mobile.Login. Use an empty ticket for SignIn. */
    void Authenticate(const FString& ExpectedTicket, EMetaFacebook::EIntent Intent,
                      const FEMetaReply& Reply, EMetaFacebook::FDone Done);
    void CancelPending();
    virtual void Deinitialize() override;

private:
    void Finish(const FEFResult& Result);
    TSharedPtr<FEFHttpOperation> Active;
    EMetaFacebook::FDone Pending;
    bool bClosing = false;
};
