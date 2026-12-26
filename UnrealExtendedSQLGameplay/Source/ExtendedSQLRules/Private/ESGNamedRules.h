// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

namespace ESG::Named
{
	struct FAnswers
	{
		FJsonObject Values;
		TArray<FESQLStatement> Guards;
		FString Failure;
		int64 Steps = 0;
		int32 Reads = 0;
		bool bTransient = false;
	};

	void Sample(TSharedRef<FESQLSession> Session, const FESGRequest& Request, const FJsonObject& Input,
		TFunction<void(FAnswers)> Reply);
}
