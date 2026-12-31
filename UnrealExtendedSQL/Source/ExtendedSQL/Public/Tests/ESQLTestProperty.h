// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/EngineVersionComparison.h"
#include "UObject/UnrealType.h"

namespace ESQL
{
	// UE 5.8 dropped object flags from the property constructors used by synthetic schemas.
	template <typename PropertyType>
	PropertyType* NewTestProperty(FFieldVariant Owner, const FName& Name)
	{
#if UE_VERSION_OLDER_THAN(5, 8, 0)
		return new PropertyType(Owner, Name, RF_Public);
#else
		return new PropertyType(Owner, Name);
#endif
	}
}

#endif
