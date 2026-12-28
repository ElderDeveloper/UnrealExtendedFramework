// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGDynamicRows.h"

namespace ESG::Dynamic
{
	/** Where the counters of an activation live. The player must still be allowed to use them. Empty after a
	 * refusal. Kind and Name select another scope or a shared key for one node. */
	FString MemoryOf(FESGContext& C, const FRow& Activation, const FString& Kind = {}, const FString& Name = {});
	/** Why an activation can no longer reach its counters: a reset, another owner or a scope that has ended. */
	FString CutOff(const FESGContext& C, const FRow& Activation);
	/** Counters are read and written by key, because any command in between may replace the row. */
	const FRow* SeeMemory(const FESGContext& C, const FString& Key);
	FRow& EditMemory(FESGContext& C, const FString& Key);

	/** The current generation of the counters. dynamic_reset raises it and so ends what started before. */
	int64 MemoryEpoch(const FESGContext& C, const FString& Key);
	int64 MemoryRevision(const FESGContext& C, const FString& Key);

	/** Cooldown and charges of an action. Both are absolute times, so nothing has to tick. */
	struct FReadiness
	{
		int64 ReadyAt = 0, FullAt = 0;
		int64 Charges = -1, Max = 0;
		const TCHAR* Blocked = nullptr;
	};
	FReadiness ReadinessOf(const FESGContext& C, const FRow& Build, const FRow* Memory);
	/** Start the cooldown and spend a charge, if this phase does so. At is the time for which the phase was planned. */
	void SpendReadiness(FESGContext& C, const FString& Activation, const FRow& Build, const FString& MemoryKey, const TCHAR* Phase, int64 At);
	/** False when a build neither counts nor waits. Its actions need no memory row. */
	bool NeedsMemory(const FRow& Build);
}
