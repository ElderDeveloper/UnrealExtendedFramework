// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class UEFLoadingTransitionProfile;

namespace EFTransitionValidation
{
	/** Editor inspection only. Resolves references synchronously, never called during travel. */
	UNREALEXTENDEDFRAMEWORK_API TArray<FText> Check(const UEFLoadingTransitionProfile& Profile);
}
#endif
