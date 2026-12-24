// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EAnimProgram.h"

namespace EAnimStudio
{
	// Fit one box to the longest rest segment leaving each joint. Short
	// helpers inherit their nearest ancestor's body. Never edit the asset here.
	TArray<FEAnimBody> FitBodies(const UEAnimRigBinding& Rig);
}
