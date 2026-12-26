// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"

namespace ESG::Extensions
{
	bool NativeQuestion(const FString& Name);
	bool Action(FESGContext& Context, const FJsonObject& Parameters);
	TSharedPtr<FJsonValue> Question(FESGContext& Context, const FJsonObject& Parameters);
}

void RegisterESGExtensions();
