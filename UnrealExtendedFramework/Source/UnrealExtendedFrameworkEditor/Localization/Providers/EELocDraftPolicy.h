// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#if WITH_EDITOR
#include "EELocTranslationProvider.h"

struct FEELocEntry;

/** A job token can be consumed once. Late completions and cancellations cannot republish it. */
struct FEELocDraftTicket
{
	uint64 Revision = 0;
	FString Culture;
	int32 Batch = 0;
	bool bCancelled = false;

	int32 Begin() { return ++Batch; }
	void Cancel()
	{
		bCancelled = true;
		++Batch;
	}
	bool Current(uint64 ActiveRevision, const FString& ActiveCulture) const
	{
		return !bCancelled && Revision == ActiveRevision && Culture == ActiveCulture;
	}
	bool Consume(int32 Serial)
	{
		if (bCancelled || Batch != Serial)
			return false;
		++Batch;
		return true;
	}
};

/** Only explicit provider hints and preferred terminology cross the project boundary. */
namespace EELocDraftPolicy
{
bool Permitted(const FString& Target);
int32 CharacterBudget();
FEELocTranslationRequest Build(const FEELocEntry& Entry, const FString& Native, const FString& Culture);
FString Describe(const FEELocTranslationRequest& Request);
} // namespace EELocDraftPolicy
#endif
