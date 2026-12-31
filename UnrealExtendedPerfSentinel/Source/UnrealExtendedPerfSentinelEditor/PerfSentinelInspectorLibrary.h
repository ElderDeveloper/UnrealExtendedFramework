// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PerfSentinelInspectorLibrary.generated.h"

/** Identity and trace-clock interval of the selected observation. No content identifiers. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDPERFSENTINELEDITOR_API FPerfSentinelTraceSelection
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") FString BuildId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") FString RunId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") FString SessionId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") FString ProcessId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") FString RequestId;
	/** Leaf name in the configured trace directory, for example Capture_42.utrace. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") FString TraceName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") double StartSeconds = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PerfSentinel") double EndSeconds = -1;
};

/** Editor-only navigation. Foundation owns the trace reader and the selection. */
UCLASS()
class UNREALEXTENDEDPERFSENTINELEDITOR_API UPerfSentinelInspectorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="PerfSentinel|Navigation")
	static bool IsFoundationInspectorAvailable();

	UFUNCTION(BlueprintCallable, Category="PerfSentinel|Navigation")
	static bool OpenFoundationAssetInspector(const FPerfSentinelTraceSelection& Selection);
};
