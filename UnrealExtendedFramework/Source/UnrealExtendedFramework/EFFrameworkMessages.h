// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "Systems/Input/EFInputDeviceSubsystem.h"
#include "EFFrameworkMessages.generated.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EFFrameworkMessages
{
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(ActiveAudioDeviceChanged);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(VoiceRouteChanged);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputDeviceChanged);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputProfileResult);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(PlayerSettingCommitted);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(WorldSettingCommitted);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(SubtitleSequenceFinished);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LoadingPhaseChanged);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LoadingFinished);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(SettingCommitted);
	UNREALEXTENDEDFRAMEWORK_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(NoticeDelivered);
}
#endif

/** Query the active endpoint locally. Endpoint identifiers and labels stay with the mixer. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFActiveAudioDeviceChangedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio") bool bInput = false;
};

/** Read the route for this voice provider on the publishing audio subsystem. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFVoiceRouteChangedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio") FName Provider;
};

/** Consumers read the current profile key from the source. Never copy device IDs or raw input. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFInputDeviceChangedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Input") int32 LocalPlayerIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Input") EEFInputDeviceType Device = EEFInputDeviceType::Unknown;
	UPROPERTY(BlueprintReadOnly, Category = "Input") int64 Revision = 0;
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFInputProfileResultMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Input") int32 LocalPlayerIndex = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Input") bool bApplied = false;
};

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

/** Read the value from the local subsystem or the publishing player or world component. Drafts and previews are local. */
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
