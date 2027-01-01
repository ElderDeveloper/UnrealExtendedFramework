// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "EDbgMessages.generated.h"

/** Development build notifications. Commands and project bindings stay private to their executors. */
#if EXTENDED_DEBUG_ENABLED && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EDbgMessages
{
	EXTENDEDDEBUG_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(CheatExecuted);
	EXTENDEDDEBUG_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(PlaytestFinished);
}
#endif

/** The handler ran on this machine. Its downstream operations can complete independently. */
USTRUCT(BlueprintType)
struct EXTENDEDDEBUG_API FEDbgCheatExecuted
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Debug")
	bool bServerCommand = false;
};

UENUM(BlueprintType)
enum class EEDbgOutcome : uint8 { Idle, Running, Passed, Mismatch, Timeout, Rejected, Cancelled, SetupError, CleanupError, WriteError };

/** One final outcome per run. Detailed evidence and identifiers stay in the local playtest. */
USTRUCT(BlueprintType)
struct EXTENDEDDEBUG_API FEDbgPlaytestFinished
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Debug")
	EEDbgOutcome Outcome = EEDbgOutcome::Idle;

	UPROPERTY(BlueprintReadOnly, Category="Debug")
	int32 Attempts = 0;

	UPROPERTY(BlueprintReadOnly, Category="Debug")
	int32 FailedAttempts = 0;

	UPROPERTY(BlueprintReadOnly, Category="Debug")
	bool bReportWritten = false;
};
