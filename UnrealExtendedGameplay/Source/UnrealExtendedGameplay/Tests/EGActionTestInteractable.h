// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "UnrealExtendedGameplay/Interaction/EGInteractableActor.h"
#include "EGActionTestInteractable.generated.h"

/** Concrete legacy interactable for authority, rejection and hold-completion tests. */
UCLASS(Transient, NotBlueprintable, NotPlaceable, HideDropdown)
class AEGActionTestInteractable : public AEGInteractableActor
{
	GENERATED_BODY()

public:
	bool bAccept = false;
	void UseHold() { HoldDuration = 1.f; }
	bool Interact_Implementation(AActor* Interactor, const FHitResult& HitResult) override
	{
		return bAccept && Super::Interact_Implementation(Interactor, HitResult);
	}
};
