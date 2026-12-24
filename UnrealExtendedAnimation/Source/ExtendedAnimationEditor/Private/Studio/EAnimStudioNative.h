// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class SWidget;

namespace EAnimStudio
{
	TArray<FName> Screens();
	FText Title(FName Screen);

	// Follows existing references only. Project settings and validation have no backing asset.
	UObject* NativeAsset(UObject* Asset, FName Screen);
	bool SupportsScreen(UObject* Asset, FName Screen);
	FName ScreenList(UObject* Asset, FName Screen);
}
