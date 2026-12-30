// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveableComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/ChildActorComponent.h"
#include "ESaveSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Misc/Guid.h"

UESaveableComponent::UESaveableComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

namespace ESaveableComponentPrivate
{
	bool IsPlaced(const AActor& Actor)
	{
		// The first is set for every actor that came with its level, before BeginPlay, except those that
		// clients do not load (Net Load On Client off); those still carry the flag of a loaded object.
		return Actor.IsNetStartupActor() || Actor.HasAnyFlags(RF_WasLoaded);
	}
}

bool UESaveableComponent::IsPlacedInLevel() const
{
	const AActor* Owner = GetOwner();
	return Owner && ESaveableComponentPrivate::IsPlaced(*Owner);
}

FName UESaveableComponent::GetFixedSaveId(const AActor& Actor)
{
	if (ESaveableComponentPrivate::IsPlaced(Actor))
	{
		return FName(*FString::Printf(TEXT("%s:%s"), *UESaveSubsystem::GetLevelKey(&Actor), *Actor.GetName()));
	}
	if (Actor.IsA<AGameModeBase>() || Actor.IsA<AGameStateBase>())
	{
		// One of each per level.
		return FName(*FString::Printf(TEXT("%s:%s"), *UESaveSubsystem::GetLevelKey(&Actor), Actor.IsA<AGameModeBase>() ? TEXT("GameMode") : TEXT("GameState")));
	}
	return FName();
}

bool UESaveableComponent::IsRespawnedOnLoad() const
{
	const AActor* Owner = GetOwner();
	if (!Owner || !bRespawnOnLoad || IsPlacedInLevel() || BelongsToPlayer())
	{
		return false;
	}
	// The game or the engine creates these again; a load that did too would leave two of them.
	return !Owner->IsChildActor()
		&& !Owner->IsA<AController>()
		&& !Owner->IsA<APlayerState>()
		&& !Owner->IsA<AGameModeBase>()
		&& !Owner->IsA<AGameStateBase>()
		&& !Owner->IsA<AHUD>()
		&& !Owner->IsA<APlayerCameraManager>();
}

bool UESaveableComponent::CanBeRestored() const
{
	if (!SaveId.IsNone() || BelongsToPlayer() || IsPlacedInLevel() || IsRespawnedOnLoad())
	{
		return true;
	}
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}
	if (Owner->IsA<AGameModeBase>() || Owner->IsA<AGameStateBase>())
	{
		return true;
	}
	const UESaveableComponent* Parent = Owner->GetParentActor() ? Owner->GetParentActor()->FindComponentByClass<UESaveableComponent>() : nullptr;
	return Parent && Parent->CanBeRestored();
}

bool UESaveableComponent::HasSaveAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

FName UESaveableComponent::GetResolvedSaveId()
{
	if (!SaveId.IsNone())
	{
		return SaveId;
	}
	if (!PlayerSaveId.IsNone())
	{
		return PlayerSaveId;
	}
	if (!CachedSaveId.IsNone())
	{
		return CachedSaveId;
	}

	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return NAME_None;
	}

	CachedSaveId = GetFixedSaveId(*Owner);
	if (!CachedSaveId.IsNone())
	{
		return CachedSaveId;
	}
	if (UESaveableComponent* Parent = Owner->GetParentActor() ? Owner->GetParentActor()->FindComponentByClass<UESaveableComponent>() : nullptr)
	{
		// Created by its parent, under the parent's id. Not cached: the parent may still get its saved id.
		return FName(*FString::Printf(TEXT("%s.%s"), *Parent->GetResolvedSaveId().ToString(), *GetNameSafe(Owner->GetParentComponent())));
	}
	if (RuntimeSaveId.IsNone())
	{
		RuntimeSaveId = FName(*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}
	CachedSaveId = RuntimeSaveId;
	return CachedSaveId;
}

void UESaveableComponent::SetRuntimeSaveId(FName InId)
{
	RuntimeSaveId = InId;
	CachedSaveId = NAME_None;
}

void UESaveableComponent::OnRegister()
{
	Super::OnRegister();
	// No game instance in editor worlds: the lookup returns null and nothing is registered.
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(this))
	{
		Save->RegisterComponent(this);
	}
}

void UESaveableComponent::OnUnregister()
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(this))
	{
		Save->UnregisterComponent(this);
	}
	Super::OnUnregister();
}

void UESaveableComponent::BeginPlay()
{
	Super::BeginPlay();
	UESaveSubsystem* Save = UESaveSubsystem::Get(this);
	if (!Save)
	{
		return;
	}

	Save->RegisterComponent(this);
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && !IsPlacedInLevel())
	{
		// Controlled already when the level starts, or a moment after it was spawned.
		Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UESaveableComponent::HandleControllerChanged);
		Save->IdentifyPlayer(Cast<APlayerController>(Pawn->GetController()), Pawn);
	}
	Save->ApplyToComponent(this);
}

void UESaveableComponent::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(this);
	if (APlayerController* Player = Save ? Cast<APlayerController>(NewController) : nullptr)
	{
		Save->HandlePlayerReady(Player, Pawn);
	}
}

void UESaveableComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UESaveableComponent::HandleControllerChanged);
	}
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(this))
	{
		switch (EndPlayReason)
		{
		case EEndPlayReason::Destroyed:
			Save->NotifyComponentDestroyed(this);
			break;
		case EEndPlayReason::RemovedFromWorld:
		case EEndPlayReason::LevelTransition:
			Save->NotifyComponentUnloaded(this);
			break;
		default:
			// Quitting, or play-in-editor stops.
			if (UWorld* World = GetWorld())
			{
				Save->HandleGameEnding(*World);
			}
			Save->UnregisterComponent(this);
			break;
		}
	}
	Super::EndPlay(EndPlayReason);
}
