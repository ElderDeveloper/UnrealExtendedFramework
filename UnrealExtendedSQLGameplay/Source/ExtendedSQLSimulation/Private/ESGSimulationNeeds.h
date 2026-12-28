// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

// Needs such as hunger or fatigue change with time. A row keeps the last evaluated value with its rest, and
// everything between two changes of the rate follows from integers. So no tick writes anything until a
// threshold is reached, and the result does not depend on how often somebody looks.
namespace ESG::Simulation
{
	/** The value of a need at a tick. */
	int64 NeedAt(const FRow& Need, int64 Tick);
	/** The tick at which the next threshold is reached, or -1. */
	int64 NeedDue(const FRow& Need);
	/** Bring every need of an agent up to the tick and give it the rate of the current duty. */
	void Retune(FContext& C, const FString& Agent, int64 Tick);
	/** Give a new agent the needs of its profile. */
	void BeginNeeds(FContext& C, const FString& Agent, const FRow* Needs);
	/** Bring the needs of a newer profile to an agent. The values stay, and so does what the host has set for this agent alone. */
	void RenewNeeds(FContext& C, const FString& Agent, const FRow* Was, const FRow* Now);
	bool SettleNeed(FContext& C, const FString& Agent, const FString& Need);
	void RegisterNeeds();
}
