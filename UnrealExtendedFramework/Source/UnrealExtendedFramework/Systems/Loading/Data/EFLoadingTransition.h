// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Result/EFResult.h"
#include "Systems/Loading/Data/EFLoadingScreenSettings.h"
#include "EFLoadingTransition.generated.h"

/** Optional per-transition overrides. An empty visual slot inherits project settings. */
UCLASS(BlueprintType)
class UNREALEXTENDEDFRAMEWORK_API UEFLoadingTransitionProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Track requests and retain assets through travel. Implies resident-only presentation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preparation")
	bool bUseTrackedAssetLoading = false;

	/** Any unset or unresolved entry fails the transition before automatic travel. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preparation")
	TArray<TSoftObjectPtr<UObject>> RequiredAssets;

	/** Best-effort assets for a game's custom widget factory. Never a readiness gate. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preparation")
	TArray<TSoftObjectPtr<UObject>> OptionalVisuals;

	/** Use only resident visuals, with solid colour and the Slate font as fallbacks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation")
	bool bFastPresentation = false;

	bool UsesResidentVisuals() const { return bFastPresentation || bUseTrackedAssetLoading; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation")
	TSoftObjectPtr<UTexture2D> BackgroundImage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation")
	TSoftObjectPtr<UFont> LoadingTipFont;

	/** A non-empty list replaces the project layers, preserving row order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation", meta = (TitleProperty = "Material"))
	TArray<FEFLoadingScreenMaterialLayer> MaterialLayers;

	/** Omit animated materials and the spinner. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Accessibility")
	bool bReduceMotion = false;

	/** White text on solid black, with no image or material underneath. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Accessibility")
	bool bHighContrast = false;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};

UENUM(BlueprintType)
enum class EEFLoadingPhase : uint8
{
	None,
	Preparing,
	ReadyForTravel,
	LoadingMap,
	WaitingForHolds,
	WaitingForWorld,
	Settling,
	Finished
};

UENUM(BlueprintType)
enum class EEFLoadingQueryState : uint8
{
	NotEvaluated,
	Ready,
	Blocked
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFLoadingQueryCheck
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	FName Name;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	EEFLoadingQueryState State = EEFLoadingQueryState::NotEvaluated;
};

/** Value snapshot scoped to one GameInstance. Times use FPlatformTime, not the world's game clock. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFLoadingTransition
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	int64 TransitionId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	FString SourceMap;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	FString TargetMap;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	EEFLoadingPhase Phase = EEFLoadingPhase::None;

	/** No invented percentage for map or World Partition streaming. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	FText ProgressText;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	bool bAssetsPrepared = false;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	bool bScreenVisible = false;

	/** Can be true during Settling while the screen is still up. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	bool bWorldReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	TArray<FString> Blockers;

	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	TArray<FEFLoadingQueryCheck> Queries;

	/** Meaningful only at Finished. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading")
	FEFResult Result;

	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double StartedAtSeconds = 0.0;

	/** Monotonic start of the latest hold or world timeout budget. Cleared while the map loads. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double ReadinessStartedAtSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double FinishedAtSeconds = 0.0;

	/** Wall time to resolve required assets, independent of optional visual streaming. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double PreparationSeconds = 0.0;

	/** Accumulated CPU time selecting and preparing visual resources. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double PresentationSeconds = 0.0;

	/** Accumulated CPU time constructing both Slate surfaces, including a custom factory. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double WidgetCreationSeconds = 0.0;

	/** Matched PreLoadMap to PostLoadMap or abort, excluding the travel delay. */
	UPROPERTY(BlueprintReadOnly, Category = "Loading|Timing")
	double MapLoadingSeconds = 0.0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFLoadingTransitionEvent, const FEFLoadingTransition&, Transition);
DECLARE_MULTICAST_DELEGATE_OneParam(FEFLoadingTransitionNativeEvent, const FEFLoadingTransition&);
