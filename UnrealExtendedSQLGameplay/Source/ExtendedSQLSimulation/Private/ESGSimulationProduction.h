// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

namespace ESG::Simulation
{
	/** Move the answers of an earlier release out of the stream into rows of their own. */
	void SplitAnswers(FContext& C, const FString& Resource);
	/** When a described machine has its next unit, and how long it takes for one. Nothing for the others. */
	void ShowLine(const FRow& Root, const FRow& Stream, FRow& Out);
	/** Go on with a newer description of the line. False while units of the old kind are in the tray. */
	bool AdoptLine(FContext& C, const FString& Resource);
	/** Drop the holds of one stream that are over. */
	bool SettleHolds(FContext& C, const FString& Resource);
	bool RegisterProduction();
}
