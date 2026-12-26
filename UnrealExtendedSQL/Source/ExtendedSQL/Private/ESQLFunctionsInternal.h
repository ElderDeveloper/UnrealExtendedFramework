// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESQLFunctions.h"

struct sqlite3;

namespace ESQL::Functions
{
	bool Install(sqlite3* Db);
	void SetClock(sqlite3* Db, int64 Microseconds);
	void SetCalculations(sqlite3* Db, const TSet<FString>* Allowed);
	FESQLResult Validate(const FString& Sql, const TSet<FString>& Declared, TSet<FString>& Allowed);
}
