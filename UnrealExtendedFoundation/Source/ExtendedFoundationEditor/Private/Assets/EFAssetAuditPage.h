// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING
class SWidget;

namespace EFAssetAudit
{
	/** An optional starting path only pre-fills the form. All scans require an explicit click. */
	TSharedRef<SWidget> MakePage(const FString& Root);
}
#endif
