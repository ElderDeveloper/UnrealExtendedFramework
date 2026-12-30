// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "GameplayTagContainer.h"
#include "Settings/EFDeveloperSettings.h"
#include "EAStudioSettings.generated.h"

/** Which path may submit this gameplay action. Only the Studio helper is controlled here. */
UENUM(BlueprintType)
enum class EEAStudioActionOwner : uint8
{
    Helper,
    ForwardedMessage,
    External,
    Conflict UMETA(Hidden)
};

USTRUCT()
struct EXTENDEDANALYTICS_API FEAStudioActionMapping
{
    GENERATED_BODY()

    /** Exact case-sensitive key: attempt/level, resource_source/currency/reason,
     * resource_sink/currency/reason or design_event/category/action. */
    UPROPERTY(EditAnywhere, Category="Instrumentation")
    FString ActionKey;

    /** External covers an existing project call or provider. Studio never invokes it. */
    UPROPERTY(EditAnywhere, Category="Instrumentation")
    EEAStudioActionOwner Owner = EEAStudioActionOwner::Helper;

    /** Actual gameplay tag to check against Foundation forwarding. Required for ForwardedMessage. */
    UPROPERTY(EditAnywhere, Category="Instrumentation")
    FGameplayTag MessageChannel;
};

/** Project policy for Analytics Studio. Local capture also needs an explicit grant in each game instance. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Analytics Studio"))
class EXTENDEDANALYTICS_API UEAStudioSettings : public UEFDeveloperSettings
{
    GENERATED_BODY()

public:
    /** One rule per action, up to 128. Unlisted actions use helpers. Restart the game instance after edits. */
    UPROPERTY(Config, EditAnywhere, Category="Instrumentation", meta=(TitleProperty="ActionKey"))
    TArray<FEAStudioActionMapping> ActionOwners;

    /** Non-secret project slug for Foundation files that have no project ID. */
    UPROPERTY(Config, EditAnywhere, Category="Import Preview")
    FString LegacyProjectId;

    /** Additional approved event names. The preview field restrictions still apply. */
    UPROPERTY(Config, EditAnywhere, Category="Import Preview")
    TArray<FString> ExtraEventNames;

    /** Legacy event name to canonical event name, applied when importing. */
    UPROPERTY(Config, EditAnywhere, Category="Legacy Mapping v1")
    TMap<FString, FString> EventRoles;

    /** Legacy attribute key to canonical key, applied when importing. */
    UPROPERTY(Config, EditAnywhere, Category="Legacy Mapping v1")
    TMap<FString, FString> FieldAliases;

    /** Allow the host to request local recording. Disabled by default, independent of gameplay helpers. */
    UPROPERTY(Config, EditAnywhere, Category="Local Recording")
    bool bEnableLocalRecording = false;

    /** Stable lower-case project slug, separate from the fallback for legacy imports. */
    UPROPERTY(Config, EditAnywhere, Category="Local Recording")
    FString ProjectId;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording")
    FString BuildLabel;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording")
    FString EnvironmentLabel;

    /** Recording permission for additional event names, separate from preview approval. */
    UPROPERTY(Config, EditAnywhere, Category="Local Recording")
    TArray<FString> ExtraRecordedEventNames;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording", meta=(ClampMin="1", ClampMax="365"))
    int32 RetentionDays = 14;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording", meta=(ClampMin="2", ClampMax="4096"))
    int32 MaxHistoryMiB = 128;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording", meta=(ClampMin="64", ClampMax="16384"))
    int32 SegmentKiB = 2048;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording", meta=(ClampMin="1", ClampMax="16384"))
    int32 MaxQueuedEvents = 1024;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording", meta=(ClampMin="16", ClampMax="65536"))
    int32 MaxQueueKiB = 2048;

    UPROPERTY(Config, EditAnywhere, Category="Local Recording", meta=(ClampMin="512", ClampMax="8192"))
    int32 MaxEventBytes = 4096;
};
