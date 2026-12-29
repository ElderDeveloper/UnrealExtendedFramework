// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

struct FESGContext;
namespace ESG::Evidence
{
	/** Every declared event passes here. Its totals outlast the log. */
	bool Count(FESGContext& C, const FString& Type, const FJsonObject& Event);
}

namespace ESG
{
	/** Occurrence receipts live outside the snapshot. Only keys encountered in
	 * this plan can be joined into its next consistent read. */
	struct FNoteIndex
	{
		FJsonObject Keys, Prior, New;
		bool bProbe = false;

		void Include(FESQLStatement& Query);
		bool Capture(FESQLResult& Read);
		bool Append(const FString& Scope, int64 Revision, FESQLCommand& Batch, const FESQLLimits& Limits) const;
	};
}
