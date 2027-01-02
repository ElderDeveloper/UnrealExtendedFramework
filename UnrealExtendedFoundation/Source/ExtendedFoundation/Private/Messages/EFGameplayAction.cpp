// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFGameplayAction.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Messages/EFMessageSubsystem.h"
#include "Messages/EFGameplayTraceInternal.h"
#include "Messages/EFMessageRefusal.h"

namespace EFGameplayActions
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Channel, "Extended.Message.GameplayAction", "Local authority notification carrying FEFGameplayAction.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InteractionCompleted, "Extended.Action.InteractionCompleted", "An interaction completed on the authority.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(PlacementApplied, "Extended.Action.PlacementApplied", "A placement commit reported Applied.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AbilityCommitted, "Extended.Action.AbilityCommitted", "An ability committed on the authority.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EnemyKilled, "Extended.Action.EnemyKilled", "The game confirmed an enemy kill.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ItemCollected, "Extended.Action.ItemCollected", "The game confirmed receipt of an item.");
}

namespace EFGameplayActions
{
	FEFMessageRefusal Validate(const FEFGameplayAction& Action, const UWorld* World)
	{
		if (!IsInGameThread())
			return { TEXT("NotOnGameThread"), TEXT("send it from the game thread") };
		if (!IsValid(Action.Instigator.Get()))
			return { TEXT("InvalidInstigator"), TEXT("set Instigator to an actor that still exists") };
		if (!IsValid(World))
			return { TEXT("InvalidWorld"), TEXT("there is no world to send it in") };
		if (World->GetNetMode() == NM_Client)
			return { TEXT("ClientCannotPublish"), TEXT("only the server may send gameplay actions") };
		if (Action.Instigator->GetWorld() != World)
			return { TEXT("WrongInstigatorWorld"), TEXT("the instigator is in another world") };
		if (!Action.Instigator->HasAuthority())
			return { TEXT("NoAuthority"), TEXT("this machine has no authority over the instigator") };
		if (Action.Target && (!IsValid(Action.Target.Get()) || Action.Target->GetWorld() != World))
			return { TEXT("InvalidTarget"), TEXT("the target is in another world or is being destroyed") };
		if (!Action.ActionTag.IsValid())
			return { TEXT("InvalidActionTag"), TEXT("set ActionTag to the outcome") };
		if (!FMath::IsFinite(Action.Magnitude) || Action.Magnitude <= 0.f ||
			static_cast<double>(Action.Magnitude) > MAX_int32)
			return { TEXT("InvalidMagnitude"), TEXT("Magnitude must be above 0 and at most 2147483647") };
		if (Action.PublisherId.IsNone() ? Action.Sequence != 0 : Action.Sequence <= 0)
			return { TEXT("InvalidPublisherSequence"), TEXT("set a PublisherId and a Sequence above 0, or neither") };
		return {};
	}
}

bool FEFGameplayAction::IsValidForWorld(const UWorld* World) const
{
	return !EFGameplayActions::Validate(*this, World);
}

bool FEFGameplayAction::Publish() const
{
	return PublishFrom(nullptr);
}

bool FEFGameplayAction::PublishFrom(const UObject* Source) const
{
	const bool bGameThread = IsInGameThread();
	const AActor* Actor = bGameThread && IsValid(Instigator.Get()) ? Instigator.Get() : nullptr;
	FEFMessageRefusal Refusal = EFGameplayActions::Validate(*this, Actor ? Actor->GetWorld() : nullptr);
	// The source still tells which game refused an action without an instigator.
	const UObject* Context = Actor ? Actor : Source;
	UEFMessageSubsystem* Messages = bGameThread ? UEFMessageSubsystem::Get(Context) : nullptr;
	if (!Refusal && !Messages) Refusal = { TEXT("NoMessageSubsystem"), TEXT("the instigator's world has no game instance") };
	if (Refusal)
	{
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::Describe(Context, EFGameplayTrace::NewId(), *this, Source, EEFTraceOutcome::Rejected, Refusal.Reason);
#endif
		UEFMessageSubsystem::WarnRefused(Messages, ActionTag, bGameThread ? Source : nullptr, Refusal.Reason, Refusal.Help);
		return false;
	}
	return Messages->PublishFrom(Source, EFGameplayActions::Channel, *this) == EEFMessageResult::Sent;
}
