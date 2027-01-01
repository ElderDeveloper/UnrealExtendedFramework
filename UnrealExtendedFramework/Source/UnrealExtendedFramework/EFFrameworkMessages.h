// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "EFFrameworkMessages.generated.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EFFrameworkMessages
{
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(SubtitleSequenceFinished);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LoadingPhaseChanged);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LoadingFinished);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(SettingCommitted);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(NoticeDelivered);
}
#endif

/** Final flags apply only to Finished. Paths, queries and diagnostic text stay with the transition. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFLoadingMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Loading") int64 TransitionId = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Loading") EEFLoadingPhase Phase = EEFLoadingPhase::None;
	UPROPERTY(BlueprintReadOnly, Category = "Loading") bool bScreenVisible = false;
	UPROPERTY(BlueprintReadOnly, Category = "Loading") bool bSucceeded = false;
	UPROPERTY(BlueprintReadOnly, Category = "Loading") bool bCancelled = false;
};

/** Query the settings subsystem for the value. Drafts and previews are local. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFSettingCommittedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Settings") FGameplayTag SettingTag;
};

/** Identifies the local recipient without copying the notice text. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFNoticeDeliveredMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Presentation") int32 LocalPlayerIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Presentation") FName Key;
	UPROPERTY(BlueprintReadOnly, Category = "Presentation") int64 TransitionId = 0;
};

/** The scheduler retired this sequence. Client display timing is independent. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFSubtitleSequenceMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Subtitles") int32 SequenceId = 0;
};
