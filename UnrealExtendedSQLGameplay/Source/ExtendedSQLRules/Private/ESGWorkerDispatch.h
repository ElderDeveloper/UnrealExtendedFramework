// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESG
{
	struct FProvider
	{
		FString Owner;
		FESGContext::FHandler Handler;
	};

	/** Per-request copy of a closed set of pure handlers. Never read the live
	 * provider registry or invoke host extensions from a worker. */
	struct FWorkerDispatch
	{
		TMap<FString,FProvider> Handlers;
		bool bUnsupported = false;
		bool Capture(const TCHAR* Action, const TCHAR* Owner);
	};
}
