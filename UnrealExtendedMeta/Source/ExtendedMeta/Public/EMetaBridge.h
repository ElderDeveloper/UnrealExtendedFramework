// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "EMetaTypes.h"

class UGameInstance;
using FEMetaArgs = TMap<FString, FString>;
using FEMetaDone = TFunction<void(FEMetaReply)>;
using FEMetaNotify = TFunction<void(FName, FEMetaReply)>;

/** Game-thread interface. One bridge per live game instance. All UE objects are borrowed. */
class EXTENDEDMETA_API IEMetaBridge
{
public:
    virtual ~IEMetaBridge() = default;
    virtual void Start(UGameInstance* Game, FEMetaNotify Notify) = 0;
    virtual bool Supports(FName Operation) const = 0;
    virtual bool IsReady() const = 0;
    virtual void Execute(FGuid RequestId, FName Operation, const FEMetaArgs& Args, FEMetaDone Done) = 0;
    virtual void Cancel(FGuid RequestId) = 0;
    virtual void Stop() = 0;
    virtual bool TrackingPermitted() const { return false; }
    virtual void SetMeasurementAllowed(bool bAllowed, bool bRequiresTracking) {}
    virtual void Flush() {}
    virtual void DiscardPending() {}
};

namespace EMeta
{
    using FFactory = TFunction<TSharedPtr<IEMetaBridge>()>;
    EXTENDEDMETA_API bool Register(FName Profile, FFactory Factory);
    EXTENDEDMETA_API void Unregister(FName Profile);
    EXTENDEDMETA_API FName BuildProfile();
}
