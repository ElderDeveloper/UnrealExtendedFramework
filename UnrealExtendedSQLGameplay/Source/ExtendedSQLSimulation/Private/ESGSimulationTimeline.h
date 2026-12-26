// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"

namespace ESG::Simulation
{
	bool Replay(FESGContext& C, const FJsonObject& A, FJsonObject& Stream);
	bool Condition(FESGContext& C, const FJsonObject& Spec, bool& Pass);
}
