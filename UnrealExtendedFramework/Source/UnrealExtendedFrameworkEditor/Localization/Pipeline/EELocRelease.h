// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#if WITH_EDITOR
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Localization/Validation/EELocalizationValidator.h"

namespace EELocPipeline
{
struct FReleaseReport
{
	int32 Errors = 0;
	int32 Pending = 0;
	int32 Unsaved = 0;
	FString ByCulture;
	bool bDirty = false;
	bool bReady = false;
	FString Summary;
	TArray<FEELocIssue> Issues;
};

/** Shared by the editor and unattended validation. An empty or unreadable target never passes. */
FReleaseReport ValidateRelease(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews);
bool IsFresh(const FEELocIssue& Issue, const FEELocalizationSession& Session);
FString NormalizeWhitespace(const FString& Source, const FString& Text);
} // namespace EELocPipeline
#endif
