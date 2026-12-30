// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFGameplayAction.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Messages/EFMessageSubsystem.h"
#include "Messages/EFGameplayTraceInternal.h"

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
	static const TCHAR* ValidationError(const FEFGameplayAction& Action, const UWorld* World)
	{
		if (!IsInGameThread() || !IsValid(World)) return TEXT("InvalidWorld");
		if (World->GetNetMode() == NM_Client) return TEXT("ClientCannotPublish");
		if (!IsValid(Action.Instigator.Get())) return TEXT("InvalidInstigator");
		if (Action.Instigator->GetWorld() != World) return TEXT("WrongInstigatorWorld");
		if (!Action.Instigator->HasAuthority()) return TEXT("NoAuthority");
		if (Action.Target && (!IsValid(Action.Target.Get()) || Action.Target->GetWorld() != World)) return TEXT("InvalidTarget");
		if (!Action.ActionTag.IsValid()) return TEXT("InvalidActionTag");
		if (!FMath::IsFinite(Action.Magnitude) || Action.Magnitude <= 0.f ||
			static_cast<double>(Action.Magnitude) > MAX_int32) return TEXT("InvalidMagnitude");
		if (Action.PublisherId.IsNone() ? Action.Sequence != 0 : Action.Sequence <= 0) return TEXT("InvalidPublisherSequence");
		return nullptr;
	}
}

bool FEFGameplayAction::IsValidForWorld(const UWorld* World) const
{
	return EFGameplayActions::ValidationError(*this, World) == nullptr;
}

bool FEFGameplayAction::Publish() const
{
	return PublishFrom(nullptr);
}

bool FEFGameplayAction::PublishFrom(const UObject* Source) const
{
	if (!IsInGameThread()) return false;
	const bool bHasActor = IsValid(Instigator.Get());
	const TCHAR* Error = bHasActor ? EFGameplayActions::ValidationError(*this, Instigator->GetWorld()) : TEXT("InvalidInstigator");
	UEFMessageSubsystem* Messages = Error ? nullptr : UEFMessageSubsystem::Get(Instigator.Get());
	if (!Messages)
	{
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::Describe(bHasActor ? Instigator.Get() : Source, EFGameplayTrace::NewId(), *this, Source,
			EEFTraceOutcome::Rejected, Error ? Error : TEXT("NoMessageSubsystem"));
#endif
		return false;
	}
	Messages->BroadcastInternal(EFGameplayActions::Channel, FInstancedStruct::Make(*this), Source);
	return true;
}
