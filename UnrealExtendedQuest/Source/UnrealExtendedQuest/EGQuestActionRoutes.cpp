// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGQuestActionRoutes.h"

#include "EGQuestComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Messages/EFGameplayAction.h"
#if !UE_BUILD_SHIPPING
#include "Messages/EFGameplayTrace.h"
#include "UObject/Class.h"
#endif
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
		return Route.Matches(Action.ActionTag, Action.SourceTags);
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
	const auto RejectRoute = [&](const TCHAR* Reason)
	{
#if !UE_BUILD_SHIPPING
		if (const uint64 Id = EFGameplayTrace::CurrentId())
			EFGameplayTrace::Record(GetOwner(), Id, TEXT("Quest.Route"), EEFTraceOutcome::Rejected,
				Reason, this, GameplayActionRoutes.Get());
#endif
	};
	if (!HasQuestAuthority()) return RejectRoute(TEXT("NoAuthority"));
	if (!IsValid(GameplayActionRoutes.Get())) return RejectRoute(TEXT("InvalidRoutesAsset"));
	if (!Action.IsValidForWorld(GetWorld()))
	{
#if !UE_BUILD_SHIPPING
		if (EFGameplayTrace::CurrentId() &&
			((IsValid(Action.Instigator.Get()) && Action.Instigator->GetWorld() != GetWorld()) ||
			 (IsValid(Action.Target.Get()) && Action.Target->GetWorld() != GetWorld())))
			return RejectRoute(TEXT("WrongWorld"));
#endif
		return RejectRoute(TEXT("InvalidActionForHost"));
	}
	const FEGQuestActionRoute* Route = GameplayActionRoutes->FindRoute(Action);
	if (!Route) return RejectRoute(TEXT("NoMatchingRoute"));

	// Select the rule before checking its audience. A player's action must never fall through
	// to a less specific shared rule when the same asset is assigned to both hosts.
	const EEGQuestActionAudience Audience = Route->Audience;
#if !UE_BUILD_SHIPPING
	if (const uint64 Id = EFGameplayTrace::CurrentId())
	{
		const TArray<FEGQuestActionRoute>& Rows = GameplayActionRoutes->Routes;
		const int32 Winner = static_cast<int32>(Route - Rows.GetData());
		FString Detail = FString::Printf(TEXT("%s Routes[%d] Event=%s Audience=%s"), *GameplayActionRoutes->GetName(),
			Winner, *Route->QuestEventTag.ToString(), *StaticEnum<EEGQuestActionAudience>()->GetNameStringByValue(static_cast<int64>(Audience)));
		for (int32 Index = Winner + 1; Index < Rows.Num() && Detail.Len() < 2048; ++Index)
		{
			if (Rows[Index].Matches(Action.ActionTag, Action.SourceTags))
				Detail += FString::Printf(TEXT(" shadowed Routes[%d]"), Index);
		}
		EFGameplayTrace::Record(GetOwner(), Id, TEXT("Quest.Route"), EEFTraceOutcome::Info,
			Detail, this, GameplayActionRoutes.Get());
	}
#endif
	if (Audience == EEGQuestActionAudience::Instigator)
	{
		if (!CanHostPrivateQuests()) return RejectRoute(TEXT("NotPrivateHost"));
		const AActor* Source = Action.Instigator.Get();
		if (GetOwner() != Source && GetOwner() != EGQuestActions::ResolvePlayer(Source))
			return RejectRoute(TEXT("WrongPlayer"));
	}
	else if (Audience != EEGQuestActionAudience::Shared || !CanHostSharedQuests())
		return RejectRoute(TEXT("NotSharedHost"));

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
	EnqueueGameplayEvent(Event, Audience);
}
