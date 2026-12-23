// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorkbench.h"

class SWidget;

namespace ESQL
{
	FString DisplayCell(const FJsonObject& Cell);
	TSharedRef<SWidget> MakeDesignTools(const FESQLWorkbench& Workbench, const FString& Table);
	TSharedRef<SWidget> MakeWorkbench(const FESQLWorkbench& Workbench = FESQLWorkbench());
}
