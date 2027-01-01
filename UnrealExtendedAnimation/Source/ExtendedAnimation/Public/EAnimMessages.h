// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "EAnimSubsystem.h"
#include "EAnimMessages.generated.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EAnimMessages
{
	EXTENDEDANIMATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Started);
	EXTENDEDANIMATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Marker);
	EXTENDEDANIMATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Terminal);
}
#endif

/** The initial state resolved from the program, identified by its playback token. */
USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimStartedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animation") FEAnimToken Token;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") FName State;
};

/** Token includes the playback serial, even when a slot is reused. */
USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimMarkerMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animation") FEAnimToken Token;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") FEAnimEvent Marker;
};

/** One terminal result per playback serial. */
USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimTerminalMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animation") FEAnimToken Token;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") FEFResult Result;
};
