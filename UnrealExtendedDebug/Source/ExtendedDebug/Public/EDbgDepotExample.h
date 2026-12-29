// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if EXTENDED_DEBUG_ENABLED

class UEDbgSubsystem;

namespace EDbgDepotExample
{
	/** Installs an isolated in-memory door and inventory. Never replaces existing game bindings. */
	EXTENDEDDEBUG_API bool Install(UEDbgSubsystem& Debug, bool bFaultOnSecondAttempt = false);
}

#endif
