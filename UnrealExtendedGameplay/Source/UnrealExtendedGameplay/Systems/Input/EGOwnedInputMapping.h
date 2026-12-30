// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputMappingContext;

/** A temporary mapping installed by gameplay. The controller and its settings can change before exit. */
struct FEGOwnedInputMapping
{
	void AddIfMissing(UEnhancedInputLocalPlayerSubsystem* Subsystem, UInputMappingContext* Context, int32 Priority);
	void Remove();

private:
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> BoundSubsystem;
	TWeakObjectPtr<UInputMappingContext> AddedContext;
};
