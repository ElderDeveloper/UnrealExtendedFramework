// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#if WITH_EDITOR

#include "CoreMinimal.h"

struct FEELocContext;
struct FEELocEntry;
class SWidget;

namespace EELocContextWidgets
{
	/** A single manifest location opens immediately. Other entries prompt for an explicit choice. */
	bool ChooseUsage(const FEELocEntry& Entry, const TSharedRef<SWidget>& Parent);
	TSharedRef<SWidget> VoiceTransport(const FEELocContext& Context);
}

#endif
