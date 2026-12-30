// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Result/EFResult.h"
#include "EMetaTypes.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDMETA_API FEMetaRow
{
    GENERATED_BODY()

    UPROPERTY(Transient, BlueprintReadOnly, Category="Meta")
    TMap<FString, FString> Fields;
};

USTRUCT(BlueprintType)
struct EXTENDEDMETA_API FEMetaReply
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Meta")
    FEFResult Result;

    UPROPERTY(Transient, BlueprintReadOnly, Category="Meta")
    TMap<FString, FString> Data;

    UPROPERTY(Transient, BlueprintReadOnly, Category="Meta")
    TArray<FEMetaRow> Rows;
};

UENUM(BlueprintType)
enum class EEMetaCapability : uint8
{
    Excluded, Misconfigured, Initializing, Ready, Unavailable
};

/** Broadcast-only state. Sensitive responses travel exclusively over the owning callback. */
USTRUCT(BlueprintType)
struct EXTENDEDMETA_API FEMetaStateChange
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Meta")
    FName Kind;

    UPROPERTY(BlueprintReadOnly, Category="Meta")
    bool bReady = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEMetaStateEvent, const FEMetaStateChange&, Change);
