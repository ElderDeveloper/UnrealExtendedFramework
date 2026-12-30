// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreTypes.h"
#include "CoreFwd.h"

namespace ESQL
{
	/** Resolve the source directory without opening or focusing an editor tab. */
	EXTENDEDSQLEDITOR_API bool ResolveWorkbenchProfile(const FString& ProfileId, FString& Source, FText& Error);

	/** Focus the shared SQL Workbench and request a configured source profile by ID.
	 * Opening and any prompt about pending changes continue inside the Workbench. */
	EXTENDEDSQLEDITOR_API bool OpenWorkbenchProfile(const FString& ProfileId, FText& Error);
}
