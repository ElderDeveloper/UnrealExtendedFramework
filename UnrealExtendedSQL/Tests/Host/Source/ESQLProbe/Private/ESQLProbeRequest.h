// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

namespace ESQLProbe
{
	FESQLResult Await(FESQLSession& Session, TFunctionRef<void(FESQLSession::FCallback)> Submit,
		double* GameThreadSeconds = nullptr, double TimeoutSeconds = 35.0);
	void StartBenchmark();
}
