// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"

/** A native function that authored data names. It answers how much a choice is worth, how skilled an agent is
 * for a job, what a path costs, how much room a place of another system has or what a longer span yields.
 * It runs on the game thread inside the plan, only reads, and repeats its answer for the same rows. */
struct EXTENDEDSQLSIMULATION_API FESGSimulationProvider
{
	/** Raise it when the same question gets another answer. A decision records the version that it used. */
	int32 Version = 1;
	/** Questions within one decision or settlement. Further ones count as unanswered. */
	int32 Budget = 64;
	/** A whole number, or nothing while the answer is unknown, for example for a place that is not loaded.
	 * Question holds "purpose" (utility, skill, path, capacity or yield), "tick" and the IDs that it concerns. */
	TFunction<TOptional<int64>(const FESGContext& Context, const FJsonObject& Question)> Answer;
};

namespace ESG::Simulation
{
	/** Register in StartupModule, before a host installs definitions that name the provider. */
	EXTENDEDSQLSIMULATION_API bool RegisterProvider(const FString& Name, FESGSimulationProvider Provider);
	EXTENDEDSQLSIMULATION_API void UnregisterProvider(const FString& Name);
}

namespace ESG::Simulation::Providers
{
	/** The questions of one decision, counted for each provider. */
	struct FQuestions
	{
		const FESGContext& C;
		TMap<FString,int32> Asked;
		TOptional<int64> Ask(const FString& Name, const TCHAR* Purpose, FJsonObject& Question);
	};
	/** The registered version, or 0. */
	int32 VersionOf(const FString& Name);
	/** Authored data names a provider that this build does not have. */
	bool Unavailable(const FJsonObject& Spec);
}
