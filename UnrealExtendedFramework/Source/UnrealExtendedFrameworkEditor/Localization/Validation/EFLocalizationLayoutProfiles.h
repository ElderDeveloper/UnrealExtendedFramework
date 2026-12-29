// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Fonts/SlateFontInfo.h"
#include "EFLocalizationLayoutProfiles.generated.h"

class UUserWidget;

/** The plain-text area of one use of a localization key. No widget or level needs to be loaded. */
USTRUCT()
struct FEFLocalizationLayoutProfile
{
	GENERATED_BODY()

	/** Descriptive label, for example WBP_QuestHUD.Objective. */
	UPROPERTY(EditAnywhere, Category = "Usage")
	FString WidgetPath;

	/** Optional preview-safe UMG class. Loaded only when the user explicitly opens the widget. */
	UPROPERTY(EditAnywhere, Category = "Widget preview")
	TSoftClassPtr<UUserWidget> PreviewWidget;

	/** Name of the UTextBlock to populate on a transient preview instance. */
	UPROPERTY(EditAnywhere, Category = "Widget preview")
	FName PreviewTextBlock;

	/** Widget host size in physical pixels, before the window's zoom-to-fit. */
	UPROPERTY(EditAnywhere, Category = "Widget preview")
	FIntPoint PreviewSize = FIntPoint(1280, 720);

	UPROPERTY(EditAnywhere, Category = "Usage")
	FString Namespace;

	UPROPERTY(EditAnywhere, Category = "Usage")
	FString Key;

	/** Leave empty for every translation, or enter the exact culture code. */
	UPROPERTY(EditAnywhere, Category = "Usage")
	FString Culture;

	UPROPERTY(EditAnywhere, Category = "Layout")
	FSlateFontInfo Font;

	/** Physical pixels available to text after padding, icons and other siblings. */
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1"))
	int32 MaxWidthPixels = 320;

	/** Effective physical pixels per Slate unit, including DPI and widget scaling. */
	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "0.01"))
	float Scale = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Layout")
	bool bWrap = true;

	UPROPERTY(EditAnywhere, Category = "Layout", meta = (ClampMin = "1", ClampMax = "100"))
	int32 MaxLines = 2;

	/** Optional writing guideline. Zero means no requested character limit. */
	UPROPERTY(EditAnywhere, Category = "Translation", meta = (ClampMin = "0"))
	int32 PreferredLength = 0;

	/** This short hint is explicitly shared with enabled translation providers after user confirmation. */
	UPROPERTY(EditAnywhere, Category = "Translation", meta = (MaxLength = "256"))
	FString ApprovedProviderContext;

	/** Exact protected token -> final visible text, for example {Key} -> Left Shift. */
	UPROPERTY(EditAnywhere, Category = "Samples")
	TMap<FString, FString> TokenSamples;

	/** Use actual numbers so plural categories and number formatting follow the target culture. */
	UPROPERTY(EditAnywhere, Category = "Samples")
	TArray<int32> CountSamples = {0, 1, 12, 99999};
};

/** Optional editor-only checks for text rendered in Slate and UMG. */
UCLASS(BlueprintType)
class UNREALEXTENDEDFRAMEWORKEDITOR_API UEFLocalizationLayoutProfiles : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Localization Dashboard target name. Empty applies to all targets. */
	UPROPERTY(EditAnywhere, Category = "Profiles")
	FString TargetName;

	UPROPERTY(EditAnywhere, Category = "Profiles")
	TArray<FEFLocalizationLayoutProfile> Profiles;
};
