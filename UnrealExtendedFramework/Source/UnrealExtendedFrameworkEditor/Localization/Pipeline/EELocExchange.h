// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#if WITH_EDITOR
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"

namespace EELocPipeline
{
enum class EMerge : uint8
{
	Unchanged,
	Draft,
	Conflict,
	Protected
};

EMerge MergeDecision(const FString* Base, const FString& Local, const FString& Incoming, bool bProtected);

/** Save one snapshot per export. The translator selects the matching snapshot on return. */
bool WriteBaseline(const FEELocalizationSession& Session, FString& OutPath, FString& Error);

struct FProposal
{
	TSharedPtr<FEELocEntry> Entry;
	FString Before;
	FString After;
};

bool PreviewPO(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, const FString& Culture, const FString& PO,
               const FString& SnapshotPath, TArray<FProposal>& OutProposals, FString& OutReport);
} // namespace EELocPipeline
#endif
