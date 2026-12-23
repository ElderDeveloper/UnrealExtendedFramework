// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Float16Color.h"

namespace EAnimRender
{
	struct FGPUPage;
	struct FGPUPageGroup;

	using FPageRef = TSharedPtr<FGPUPage, ESPMode::ThreadSafe>;
	using FGroupRef = TSharedPtr<FGPUPageGroup, ESPMode::ThreadSafe>;

	EXTENDEDANIMATIONSHADERS_API FPageRef StagePage(TSharedPtr<const TArray<FFloat16Color>> Pixels);
	EXTENDEDANIMATIONSHADERS_API bool Uploaded(const FPageRef& Page);
	EXTENDEDANIMATIONSHADERS_API int32 PageSize(const FPageRef& Page);
	EXTENDEDANIMATIONSHADERS_API FGroupRef GroupPages(TArray<FPageRef>&& Pages);
	EXTENDEDANIMATIONSHADERS_API bool FinishedReading(const FGroupRef& Group);
}
