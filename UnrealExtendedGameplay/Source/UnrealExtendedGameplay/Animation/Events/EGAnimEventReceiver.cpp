// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGAnimEventReceiver.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "UnrealExtendedGameplay/EGGameplayMessages.h"
#endif

#include "Animation/AnimInstance.h"
#include "Components/ActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

AActor* FEGAnimEvent::GetOwner() const
{
	return Mesh ? Mesh->GetOwner() : nullptr;
}

int32 EGAnimEvents::NewWindowId()
{
	// Notifies fire on the game thread; the counter wraps long before it matters.
	static int32 NextId = 0;
	NextId = (NextId == MAX_int32) ? 1 : NextId + 1;
	return NextId;
}

void EGAnimEvents::Dispatch(const FEGAnimEvent& Event)
{
	USkeletalMeshComponent* const Mesh = Event.Mesh;
	if (!IsValid(Mesh) || !Event.Tag.IsValid())
	{
		return;
	}

	AActor* const Owner = Mesh->GetOwner();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const FGameplayTag Tag = Event.Tag;
	const EEGAnimEventPhase Phase = Event.Phase;
	const int32 WindowId = Event.WindowId;
#endif
	if (IsValid(Owner))
	{
		if (Owner->Implements<UEGAnimEventReceiver>())
		{
			IEGAnimEventReceiver::Execute_ReceiveAnimEvent(Owner, Event);
		}

		if (!IsValid(Owner) || !IsValid(Mesh)) return;
		// Copy first: a receiver may add or remove components while handling the event.
		TInlineComponentArray<UActorComponent*> Components(Owner);
		for (UActorComponent* Component : Components)
		{
			if (IsValid(Component) && Component->Implements<UEGAnimEventReceiver>())
			{
				IEGAnimEventReceiver::Execute_ReceiveAnimEvent(Component, Event);
			}
		}
	}

	if (!IsValid(Mesh)) return;
	if (UAnimInstance* const AnimInstance = Mesh->GetAnimInstance())
	{
		if (AnimInstance->Implements<UEGAnimEventReceiver>())
		{
			IEGAnimEventReceiver::Execute_ReceiveAnimEvent(AnimInstance, Event);
		}
	}
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// The actor, components and animation instance are local consumers of the same dispatch.
	if (Phase != EEGAnimEventPhase::Tick && IsValid(Mesh) && IsValid(Owner) && Mesh->GetOwner() == Owner)
	{
		if (auto* Bus = UEFMessageSubsystem::Get(Mesh))
		{
			FEGAnimNotifyMessage Message;
			Message.Owner = Owner;
			Message.Tag = Tag;
			Message.Phase = Phase;
			Message.WindowId = WindowId;
			Bus->PublishFrom(Mesh, EGGameplayMessages::AnimNotify, Message);
		}
	}
#endif
}
