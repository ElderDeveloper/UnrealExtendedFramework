// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EMetaBridge.h"
#include "EMetaQuestLibrary.generated.h"

/** Authentication, entitlement and access to account data are independent. */
USTRUCT(BlueprintType)
struct EXTENDEDMETAQUEST_API FEMetaQuestStatus
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") bool bInitialized = false;
    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") bool bEntitled = false;
    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") bool bAccountReady = false;
    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") FString Failure;
};

/** An untrusted invitation. The game's session service must authorize the join. */
USTRUCT(BlueprintType)
struct EXTENDEDMETAQUEST_API FEMetaQuestJoin
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") FString Destination;
    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") FString Lobby;
    UPROPERTY(BlueprintReadOnly, Category="Meta|Quest") FString Match;
};

UCLASS()
class EXTENDEDMETAQUEST_API UEMetaQuestLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    /** Call this only from GameInstance.OvrPlatformSubsystemStarted(bool). */
    UFUNCTION(BlueprintCallable, Category="Meta|Quest", meta=(WorldContext="WorldContextObject"))
    static void PlatformStarted(const UObject* WorldContextObject, bool bSuccess);

    UFUNCTION(BlueprintPure, Category="Meta|Quest", meta=(WorldContext="WorldContextObject"))
    static FEMetaQuestStatus GetQuestStatus(const UObject* WorldContextObject);

    UFUNCTION(BlueprintCallable, Category="Meta|Quest", meta=(WorldContext="WorldContextObject"))
    static bool TakeQuestJoin(const UObject* WorldContextObject, FEMetaQuestJoin& Join);

    /** Direct C++ writes, with no Foundation provider fallback or queue. IDs are Horizon API names. */
    static FGuid AddCount(const UObject* WorldContextObject, const FString& Id, int64 Delta, FEMetaDone Done);
    static FGuid AddFields(const UObject* WorldContextObject, const FString& Id, const FString& Bits, FEMetaDone Done);
    static FGuid SubmitScore(const UObject* WorldContextObject, const FString& Id, int64 Score, FEMetaDone Done);
    static FGuid SetGroupPresence(const UObject* WorldContextObject, const FEMetaQuestJoin& Session, bool bJoinable, FEMetaDone Done);
};
