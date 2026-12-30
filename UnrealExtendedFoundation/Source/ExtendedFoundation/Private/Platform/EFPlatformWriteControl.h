// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "HAL/PlatformTime.h"

/** Game-thread state shared by all provider copies of one queueable Blueprint write. */
struct FEFPlatformWriteControl
{
	double Deadline = 0.;
	bool bCancelled = false;

	bool CanDispatch() const
	{
		return !bCancelled && (Deadline == 0. || FPlatformTime::Seconds() < Deadline);
	}
};
