// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace EFRenderProbe
{
	class FHandle;

	/** Game thread only. Release the handle when this world goes away. No registration on a server or NullRHI. */
	TSharedPtr<FHandle, ESPMode::ThreadSafe> Start(UWorld* World);

	/**
	 * Request a sample and read the last completed one for the first game view (not the whole split-screen buffer).
	 * False and zero sizes if unavailable, still waiting for the first sample, or older than half a second.
	 */
	bool Read(const TSharedPtr<FHandle, ESPMode::ThreadSafe>& Handle, FIntPoint& OutRenderSize, FIntPoint& OutOutputSize);
}
