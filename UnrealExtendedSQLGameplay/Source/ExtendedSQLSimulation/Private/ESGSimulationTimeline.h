// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

namespace ESG::Simulation
{
	/** File an interval that is over. Its totals and a digest of its timeline stay, so a repeated call gets its answer. */
	void CloseInterval(FContext& C, const FString& Interval);
	bool RegisterIntervals();
}
