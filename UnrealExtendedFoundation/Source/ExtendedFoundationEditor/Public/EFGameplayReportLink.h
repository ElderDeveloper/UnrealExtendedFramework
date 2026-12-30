// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Optional editor integration. The run ID is an opaque lookup key, never a path. */
namespace EFGameplayReportLink
{
	/** True when the report viewer accepted the lookup. The viewer reports asynchronous failures. */
	DECLARE_DELEGATE_RetVal_OneParam(bool, FOpen, const FString&);
	EXTENDEDFOUNDATIONEDITOR_API FOpen& OnOpen();
}
