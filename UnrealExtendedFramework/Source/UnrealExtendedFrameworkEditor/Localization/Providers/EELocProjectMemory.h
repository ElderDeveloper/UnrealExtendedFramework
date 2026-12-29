// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#if WITH_EDITOR
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"

/** Per-workbench, in-memory index for a language pair. No paths or matches leave the editor. */
class FEELocProjectMemory
{
public:
	struct FCandidate
	{
		FString Target, Namespace, Key, Location, Source, Text;
		FString Identity;
		int32 Rank = 0;
	};
	bool Find(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, uint64 Revision, const FEELocEntry& Entry,
	          const FString& Culture, TArray<FCandidate>& Candidates, TArray<FString>& Unavailable);
	bool Current(const FString& Target) const;

private:
	struct FIndex
	{
		TMap<FString, FString> Files;
		FString Directory;
		TMultiMap<uint32, FCandidate> Matches;
		bool bActive = false;
		uint64 Revision = 0;
	};
	static FIndex Build(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, const FString& Culture);
	TMap<FString, FIndex> Indices;
	FString Native, Foreign, ActiveTarget;
};
#endif
