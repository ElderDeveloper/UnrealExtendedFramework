// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveObject.h"

UWorld* UESaveObject::GetWorld() const
{
	// Unreal asks the class's default object whether there is a world to be had, and takes the inherited answer for a no.
	return HasAnyFlags(RF_ClassDefaultObject) || !GetOuter() ? nullptr : GetOuter()->GetWorld();
}
