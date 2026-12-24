// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLStatement.h"

namespace ESQL::Assets
{
	FEFResult Parse(const FESQLValue* Value, FSoftObjectPath& Out);
}
