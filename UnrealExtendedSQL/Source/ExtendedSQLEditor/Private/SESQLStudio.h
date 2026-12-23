// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLStudio.h"
#include "ESQLWorkbench.h"

namespace ESQL::Studio
{
	TSoftClassPtr<UESQLTablePanel> FindPanel(const FString& Profile, const FString& Table, bool bRow);
	TSharedRef<SWidget> MakeTools(const FESQLWorkbench& Bench, const FString& Table, TFunction<void()> Reload);
}
