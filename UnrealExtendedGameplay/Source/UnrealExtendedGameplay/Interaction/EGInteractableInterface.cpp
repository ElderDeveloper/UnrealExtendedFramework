// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGInteractableInterface.h"

#include "EGInteractionComponent.h"
#include "GameFramework/Actor.h"
#include "Messages/EFGameplayAction.h"

void IEGInteractableInterface::CompleteInteraction(UObject* Target, AActor* Interactor, const FHitResult& HitResult)
{
	if (!IsValid(Target) || !IsValid(Interactor) || !Interactor->HasAuthority() ||
		Target->GetWorld() != Interactor->GetWorld()) return;
	AActor* TargetActor = Cast<AActor>(Target);
	if (TargetActor && !TargetActor->HasAuthority()) return;

	// A pickup can consume itself during Interact. Keep its class identity even in that case.
	const FName Context = Target->GetClass()->GetFName();
	if (!Execute_Interact(Target, Interactor, HitResult) || !IsValid(Interactor)) return;
	FEFGameplayAction Action;
	Action.ActionTag = EFGameplayActions::InteractionCompleted;
	Action.Instigator = Interactor;
	Action.Target = IsValid(TargetActor) ? TargetActor : nullptr;
	Action.ContextName = Context;
	Action.PublishFrom(IsValid(Target) ? Target : Interactor);
}

void IEGInteractableInterface::InteractionStart_Implementation(AActor* Interactor)
{
	// Press-and-release interactables complete on the press. Hold interactables override this.
	// The hold trio carries no hit, so resolve the validated one the component published.
	CompleteInteraction(Cast<UObject>(this), Interactor, UEGInteractionComponent::GetInteractionHit(Interactor));
}

void IEGInteractableInterface::InteractionTick_Implementation(AActor* Interactor, float DeltaTime)
{
	(void)Interactor;
	(void)DeltaTime;
}

void IEGInteractableInterface::InteractionEnd_Implementation(AActor* Interactor)
{
	(void)Interactor;
}
