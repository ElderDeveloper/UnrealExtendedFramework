// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveWorldSubsystem.h"

#include "ESaveSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

bool UESaveWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UESaveWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(&InWorld))
	{
		// An actor with a Saveable component notices the end of the game as well, but a level may have none.
		InWorld.GetWorldSettings()->OnEndPlay.AddDynamic(this, &UESaveWorldSubsystem::HandleEndPlay);
		Save->HandleWorldBeginPlay(InWorld);
	}
}

void UESaveWorldSubsystem::HandleEndPlay(AActor*, const EEndPlayReason::Type EndPlayReason)
{
	UWorld* World = GetWorld();
	UESaveSubsystem* Save = UESaveSubsystem::Get(World);
	if (Save && World && (EndPlayReason == EEndPlayReason::Quit || EndPlayReason == EEndPlayReason::EndPlayInEditor))
	{
		Save->HandleGameEnding(*World);
	}
}
