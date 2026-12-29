// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGQuestActionRoutes.h"

#include "EGQuestComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageSubsystem.h"

namespace EGQuestActions
{
	const APlayerState* ResolvePlayer(const AActor* Actor)
	{
		if (const auto* Player = Cast<APlayerState>(Actor)) return Player;
		if (const auto* Pawn = Cast<APawn>(Actor)) return Pawn->GetPlayerState();
		if (const auto* Controller = Cast<AController>(Actor)) return Controller->GetPlayerState<APlayerState>();
		return nullptr;
	}
}

const FEGQuestActionRoute* UEGQuestActionRoutes::FindRoute(const FEFGameplayAction& Action) const
{
	return Routes.FindByPredicate([&Action](const FEGQuestActionRoute& Route)
	{
		return Route.ActionTag.MatchesTagExact(Action.ActionTag) && Route.QuestEventTag.IsValid() &&
			(!Route.SourceTag.IsValid() || Action.SourceTags.HasTagExact(Route.SourceTag));
	});
}

void UEGQuestComponent::BeginPlay()
{
	SetGameplayActionRoutes(GameplayActionRoutes);
	Super::BeginPlay();
}

void UEGQuestComponent::SetGameplayActionRoutes(UEGQuestActionRoutes* Routes)
{
	GameplayActionListener.Unregister();
	GameplayActionRoutes = Routes;
	if (!IsValid(Routes) || !HasQuestAuthority() || !GetWorld() || GetWorld()->GetNetMode() == NM_Client) return;

	if (UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(this))
	{
		GameplayActionListener = Messages->RegisterListener<FEFGameplayAction>(
			EFGameplayActions::Channel, this, &UEGQuestComponent::HandleGameplayAction);
	}
}

void UEGQuestComponent::HandleGameplayAction(FGameplayTag /*Channel*/, const FEFGameplayAction& Action)
{
	if (!HasQuestAuthority() || !IsValid(GameplayActionRoutes.Get()) || !Action.IsValidForWorld(GetWorld())) return;
	const FEGQuestActionRoute* Route = GameplayActionRoutes->FindRoute(Action);
	if (!Route) return;

	// Select the rule before checking its audience. A player's action must never fall through
	// to a less specific shared rule when the same asset is assigned to both hosts.
	const EEGQuestActionAudience Audience = Route->Audience;
	if (Audience == EEGQuestActionAudience::Instigator)
	{
		if (!CanHostPrivateQuests()) return;
		const AActor* Source = Action.Instigator.Get();
		if (GetOwner() != Source && GetOwner() != EGQuestActions::ResolvePlayer(Source)) return;
	}
	else if (Audience != EEGQuestActionAudience::Shared || !CanHostSharedQuests()) return;

	FEGQuestGameplayEvent Event;
	Event.EventTag = Route->QuestEventTag;
	Event.ContextTags = Action.SourceTags;
	Event.ContextTags.AddTag(Action.ActionTag);
	Event.ContextName = Action.ContextName;
	Event.Magnitude = Action.Magnitude;
	Event.Instigator = Action.Instigator;
	Event.Target = Action.Target;
	Event.PublisherId = Action.PublisherId;
	Event.Sequence = Action.Sequence;
	Event.ServerTime = GetServerTime();

	// Use the same transaction, cursor and tracker code as direct quest events. Copy the
	// payload because a commit callback can publish an action while another input is executing.
	ExecuteOrQueue([this, Event, Audience]() { return NotifyGameplayEventNow(Event, Audience); });
}
