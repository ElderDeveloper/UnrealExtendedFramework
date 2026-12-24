// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

namespace ESQL::Guest
{
	// Shutdown and test teardown only. Gameplay polls completed work on the controller tick.
	void Drain();
}
