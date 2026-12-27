// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESGValue.h"

DECLARE_LOG_CATEGORY_EXTERN(LogESGPage, Log, All);

namespace ESG::Page
{
	/** Methods of text, lists, maps and numbers, ESGBuiltins.cpp. */
	FVal SendBuiltin(const FVal& To, FStr* Method, const FCall& C);
	bool CanBuiltin(const FVal& To, FStr* Method);
	void InitBuiltins();

	/** Everything that the page reported as an error since the start. */
	TArray<FString>& PageErrors();
}
