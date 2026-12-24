// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorkbench.h"

class SWidget;

namespace ESQL
{
	/** A named query picker or an embedded runner for a reviewed visual query. */
	TSharedRef<SWidget> MakeQueryWorkspace(const FESQLWorkbench& Workbench, TSharedPtr<FJsonObject> Visual = nullptr);
}
