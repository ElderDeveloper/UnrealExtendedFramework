// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

#if WITH_EDITOR
struct sqlite3;

namespace ESQL::PIE
{
	FESQLResult PrepareReplacement(sqlite3* Pair, sqlite3* World, const FESQLProfile& Profile,
		int64& Bytes, TArray<FESQLDelta>& Changes);
}
#endif
