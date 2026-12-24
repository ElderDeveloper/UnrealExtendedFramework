// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#if ESQL_PROBE
#include "ESQLSlot.h"
#define ESQL_FAULT(Name) FESQLStorageProbe::Point(TEXT(Name))
#else
#define ESQL_FAULT(Name) false
#endif
