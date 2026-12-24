// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

/** Values follow the compiled guest column order, including key columns. */
struct EXTENDEDSQLNET_API FESQLProjectedRow
{
	FString Table;
	FESQLKey Key;
	TArray<FESQLValue> Values;
	uint64 Shown = 0;

	bool IsShown(int32 Index) const
	{
		return Index >= 0 && Index < 63 && Values.IsValidIndex(Index) && (Shown & (uint64(1) << Index)) != 0;
	}
};

using FESQLProjection = TArray<FESQLProjectedRow>;
