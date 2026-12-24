// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorld.h"

namespace ESQL::Archive
{
	bool ReadPlan(const FString& File, FESQLWorldPlan& Plan, bool bResolveRelativeCatalog = false);
}
