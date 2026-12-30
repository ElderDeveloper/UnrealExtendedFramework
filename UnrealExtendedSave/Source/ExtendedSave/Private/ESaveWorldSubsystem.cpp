// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveWorldSubsystem.h"

#include "ESaveSubsystem.h"
#include "Engine/World.h"

bool UESaveWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UESaveWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(&InWorld))
	{
		Save->HandleWorldBeginPlay(InWorld);
	}
}
