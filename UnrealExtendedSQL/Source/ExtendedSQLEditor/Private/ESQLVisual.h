// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FESQLWorkbench;
class SWidget;

namespace ESQL
{
	TSharedRef<SWidget> MakeVisualDesigner(const FESQLWorkbench& Workbench, const FString& Table,
		TFunction<void(bool)> OnDirty, TFunction<void()> OnClose);
}
