// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Result/EFResult.h"

class FEFHttpOperation;

/** Opaque handle deliberately omits access to bearer credentials and proofs. Game thread only. */
class EXTENDEDMETASERVER_API FEMetaServerCall
{
public:
    explicit FEMetaServerCall(TSharedPtr<FEFHttpOperation> InOperation = nullptr) : Operation(InOperation) {}
    void Cancel() const;
private:
    TWeakPtr<FEFHttpOperation> Operation;
};

enum class EMetaServerState : uint8
{
    Failed, Granted, Consumed, Review, Revoked, Updated, Sent
};

/** Only a first-party app install UUID is accepted. Never reuse a platform user ID here. */
struct FEMetaConversion
{
    FString AppId;
    FGuid InstallId;
    int32 DecisionRevision = 0;
    FGuid EventId;
    int64 EventTimeUtc = 0;
    FString Platform; // a2 or i2
    FString OSVersion;
    bool bTrackingAuthorized = false;
    FString Name; // Purchase or CompleteRegistration
    int32 Cents = 0;
    FString Currency;
};

/**
 * Game-thread API to a private HTTPS deployment of Resources/Server.
 * Rejections before dispatch may finish synchronously. Use weak UObject references.
 * Never credit inventory from a callback. The backend is the authority.
 */
class EXTENDEDMETASERVER_API FEMetaServer
{
public:
    using FDone = TFunction<void(const FEFResult&, EMetaServerState)>;

    static FEMetaServerCall Reconcile(const FString& UserId, const FString& FreshNonce,
        const FString& Sku, const FString& PurchaseId, FDone Done);
    /** Only call from the trust boundary that owns current measurement decisions. */
    static FEMetaServerCall SetDecision(const FString& AppId, const FGuid& InstallId,
        int32 Revision, bool bAuthorized, FDone Done);
    static FEMetaServerCall Submit(const FEMetaConversion& Event, FDone Done);
};
