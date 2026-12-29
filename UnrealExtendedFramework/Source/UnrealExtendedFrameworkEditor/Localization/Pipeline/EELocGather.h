// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class FEELocalizationSession;
class FEELocReviewStore;

namespace EELocPipeline
{
	/** Run a caller-generated, isolated GatherText configuration under Saved/Localization. */
	bool RunIsolatedCommandlet(const FString& ConfigPath, FString& OutError);

	/** Returns true only when a verified manifest/archive change was accepted and installed. */
	bool GatherWithPreview(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews,
		TFunctionRef<bool(const FString&)> Confirm, FString& OutReport, TArray<FString>* OutFiles = nullptr);
}

#endif // WITH_EDITOR
