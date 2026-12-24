// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

namespace ESQL::Format
{
	EXTENDEDSQL_API bool ValidName(const FString& Id);
	EXTENDEDSQL_API bool ReadLimit(const FJsonObject& Object, const TCHAR* Name, int32& Out);
}
