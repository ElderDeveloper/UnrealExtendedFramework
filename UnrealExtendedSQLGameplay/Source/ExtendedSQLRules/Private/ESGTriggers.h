// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG { struct FWakePage; }
namespace ESG::Retention { struct FBudget; }
namespace ESG::Triggers
{
	/** Read recorded events in order and run the plans of completed patterns. One unit of the budget is one event that a
	 * trigger counts for one holder, one retained event or plan that is tried again, or one window that has ended. */
	bool React(FWakePage& Page);
	/** Now, when a trigger has events to read or rows to clear. Otherwise its next expiry or retry, or -1. */
	int64 NextDue(const FJsonObject& Root, int64 Now);
	/** Drop progress that counts for nothing any more. */
	void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget);
}
