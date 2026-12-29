// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Loading/EFAsyncWaitLoadingTransition.h"

#include "Systems/Loading/EFLoadingScreenSubsystem.h"

UEFAsyncWaitLoadingTransition* UEFAsyncWaitLoadingTransition::WaitForLoadingTransition(
	UObject* WorldContextObject, int64 TransitionId, float TimeoutSeconds)
{
	UEFAsyncWaitLoadingTransition* Node = NewObject<UEFAsyncWaitLoadingTransition>();
	Node->ObservedId = TransitionId;
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}

UEFAsyncWaitLoadingTransition* UEFAsyncWaitLoadingTransition::WaitForLoadingPreparation(
	UObject* WorldContextObject, int64 TransitionId, float TimeoutSeconds)
{
	UEFAsyncWaitLoadingTransition* Node = WaitForLoadingTransition(WorldContextObject, TransitionId, TimeoutSeconds);
	Node->bPreparationOnly = true;
	return Node;
}

void UEFAsyncWaitLoadingTransition::ExecuteAction()
{
	UEFLoadingScreenSubsystem* Owner = RequireGameInstanceSubsystem<UEFLoadingScreenSubsystem>();
	if (!Owner)
	{
		return;
	}
	Screen = Owner;
	CallId = Owner->WaitForLoadingTransition(ObservedId,
		MakeWeakCallback<const FEFResult&, const FEFLoadingTransition&>(
			[this](const FEFResult& Result, const FEFLoadingTransition& Transition)
			{
				if (bDetaching || !FinishAction())
				{
					return;
				}
				if (Result.IsSuccess())
				{
					OnSuccess.Broadcast(Result, Transition);
				}
				else
				{
					OnFailure.Broadcast(Result, Transition);
				}
			}), bPreparationOnly);
}

void UEFAsyncWaitLoadingTransition::CancelWork()
{
	// The foundation broadcasts the node's own Cancelled or TimedOut result after this returns.
	bDetaching = true;
	if (UEFLoadingScreenSubsystem* Owner = Screen.Get())
	{
		Owner->CancelLoadingWait(CallId);
	}
}

void UEFAsyncWaitLoadingTransition::BroadcastFailure(const FEFResult& Result)
{
	FEFLoadingTransition Snapshot;
	if (UEFLoadingScreenSubsystem* Owner = Screen.Get())
	{
		Owner->FindLoadingTransition(ObservedId, Snapshot);
	}
	Snapshot.TransitionId = ObservedId;
	OnFailure.Broadcast(Result, Snapshot);
}
