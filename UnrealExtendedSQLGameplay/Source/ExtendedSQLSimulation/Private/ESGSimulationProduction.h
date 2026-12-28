// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

namespace ESG::Simulation
{
	/** Move the answers of an earlier release out of the stream into rows of their own. */
	void SplitAnswers(FContext& C, const FString& Resource);
	/** Drop the holds of one stream that are over. */
	bool SettleHolds(FContext& C, const FString& Resource);
	bool RegisterProduction();
}
