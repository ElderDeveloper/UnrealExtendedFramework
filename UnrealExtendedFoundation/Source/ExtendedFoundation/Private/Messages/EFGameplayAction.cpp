// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFGameplayAction.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Messages/EFMessageSubsystem.h"

namespace EFGameplayActions
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Channel, "Extended.Message.GameplayAction", "Local authority notification carrying FEFGameplayAction.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InteractionCompleted, "Extended.Action.InteractionCompleted", "An interaction completed on the authority.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(PlacementApplied, "Extended.Action.PlacementApplied", "A placement commit reported Applied.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AbilityCommitted, "Extended.Action.AbilityCommitted", "An ability committed on the authority.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EnemyKilled, "Extended.Action.EnemyKilled", "The game confirmed an enemy kill.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ItemCollected, "Extended.Action.ItemCollected", "The game confirmed receipt of an item.");
}

bool FEFGameplayAction::IsValidForWorld(const UWorld* World) const
{
	if (!IsInGameThread() || !IsValid(World) || World->GetNetMode() == NM_Client) return false;
	if (!IsValid(Instigator.Get()) || Instigator->GetWorld() != World || !Instigator->HasAuthority()) return false;
	if (Target && (!IsValid(Target.Get()) || Target->GetWorld() != World)) return false;
	if (!ActionTag.IsValid() || !FMath::IsFinite(Magnitude) || Magnitude <= 0.f ||
		static_cast<double>(Magnitude) > MAX_int32) return false;

	// Single-delivery callbacks have no stream. Retriable actions must identify both parts.
	return PublisherId.IsNone() ? Sequence == 0 : Sequence > 0;
}

bool FEFGameplayAction::Publish() const
{
	if (!IsInGameThread() || !IsValid(Instigator.Get()) || !IsValidForWorld(Instigator->GetWorld())) return false;
	UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(Instigator.Get());
	if (!Messages) return false;
	Messages->BroadcastMessage(EFGameplayActions::Channel, *this);
	return true;
}
