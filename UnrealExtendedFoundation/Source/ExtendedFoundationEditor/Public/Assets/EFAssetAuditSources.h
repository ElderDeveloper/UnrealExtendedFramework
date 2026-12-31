// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Optional, editor-only root providers. Gather on explicit scans, never at startup or during cook. */
namespace EFAssetAudit
{
	struct EXTENDEDFOUNDATIONEDITOR_API FSources
	{
		/** Register a long package name and a short origin label, e.g. SQL. */
		void Add(FName Package, const FString& Source);
		TMap<FName, FString> Roots;
		/** Providers that actually ran, including those that returned zero roots. */
		TSet<FString> Active;
		/** Unreadable catalogs and missing coverage prevent a negative result. */
		TArray<FString> Gaps;
		TArray<FString> Notes;
	};

	DECLARE_MULTICAST_DELEGATE_OneParam(FGatherSources, FSources&);
	EXTENDEDFOUNDATIONEDITOR_API FGatherSources& OnGatherSources();
}
