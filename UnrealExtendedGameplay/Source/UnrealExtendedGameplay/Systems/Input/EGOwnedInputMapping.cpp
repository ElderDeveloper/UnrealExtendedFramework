// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGOwnedInputMapping.h"

#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"

void FEGOwnedInputMapping::AddIfMissing(UEnhancedInputLocalPlayerSubsystem* Subsystem, UInputMappingContext* Context, int32 Priority)
{
	Remove();
	if (Subsystem && Context && !Subsystem->HasMappingContext(Context))
	{
		// Remember ownership before Enhanced Input can notify listeners.
		BoundSubsystem = Subsystem;
		AddedContext = Context;
		Subsystem->AddMappingContext(Context, Priority);
	}
}

void FEGOwnedInputMapping::Remove()
{
	UEnhancedInputLocalPlayerSubsystem* Subsystem = BoundSubsystem.Get();
	UInputMappingContext* Context = AddedContext.Get();
	BoundSubsystem.Reset();
	AddedContext.Reset();
	if (Subsystem && Context)
	{
		Subsystem->RemoveMappingContext(Context);
	}
}
