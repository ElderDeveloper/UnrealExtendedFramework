// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"

/** Deterministic injected clock for offline Firebase tests (§16.1). */
class FEFBTestClock final : public IEFBClock
{
public:
	double MonotonicSeconds = 1000.0;
	FDateTime UtcNow = FDateTime(2026, 12, 10, 12, 0, 0);

	virtual double NowMonotonicSeconds() const override { return MonotonicSeconds; }
	virtual FDateTime NowUtc() const override { return UtcNow; }

	void AdvanceSeconds(double DeltaSeconds)
	{
		MonotonicSeconds += DeltaSeconds;
		UtcNow += FTimespan::FromSeconds(DeltaSeconds);
	}
};
