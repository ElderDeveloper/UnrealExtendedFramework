// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if EXTENDED_DEBUG_ENABLED
class SWidget;
class UEDbgSubsystem;
TSharedRef<SWidget> MakeEDbgScenarioPanel(UEDbgSubsystem* Debug);
#endif
