// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationTimeline.h"
#include "ESGValidation.h"

namespace ESG::Simulation
{
	using namespace ESG::World;
	FRow& Table(FContext& C, const FString& Name);
	void RegisterWork();
	void RegisterRoutes();
	void InterruptRoute(FContext& C, const FRow& Ticket, int64 At);
	bool ViewWork(FContext& C, const FRow& A);
	bool CanRelease(FContext& C, const FRow& Worker);
}
