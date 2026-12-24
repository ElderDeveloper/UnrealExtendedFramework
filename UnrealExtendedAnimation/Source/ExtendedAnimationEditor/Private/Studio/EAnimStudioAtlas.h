// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UEAnimMotionProgram;

namespace EAnimStudio
{
	namespace Atlas
	{
		TConstArrayView<FColor> PaletteColors();
	}

	// Creates linked Unreal assets next to a new program. Transient programs
	// keep their entire asset set transient, including materials and palette.
	bool CreateAtlas(UEAnimMotionProgram& Program, FString& Message, TArray<TWeakObjectPtr<UPackage>>* Linked = nullptr);
}
