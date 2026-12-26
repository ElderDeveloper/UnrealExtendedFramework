// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESGEffects
{
	bool ValidOutputs(const FJsonObject& Declaration, const FJsonObject& Values);
	bool CheckProvider(FESGContext& C, const FJsonObject& Call, const FJsonObject& Stamp);
}
