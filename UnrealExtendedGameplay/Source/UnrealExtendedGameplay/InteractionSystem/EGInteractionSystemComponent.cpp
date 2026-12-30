// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGInteractionSystemComponent.h"

#include "Components/PrimitiveComponent.h"
#include "DrawDebugHelpers.h"
#include "EGInteraction.h"
#include "EGInteractionProviderComponent.h"
#include "EGInteractionSystemInterface.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Systems/Input/EFPlayerMappableKeySettings.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFGameplayTrace.h"

DEFINE_LOG_CATEGORY_STATIC(LogEGInteractionSystem, Log, All);

UEGInteractionSystemComponent::UEGInteractionSystemComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	SetIsReplicatedByDefault(true);
}

UEGInteractionSystemComponent* UEGInteractionSystemComponent::FindInteractionSystem(const AActor* Actor)
{
	if (!Actor)
	{
		return nullptr;
	}

	if (const IEGInteractionSystemInterface* Interface = Cast<IEGInteractionSystemInterface>(Actor))
	{
		return Interface->GetInteractionSystemComponent();
	}

	return Actor->FindComponentByClass<UEGInteractionSystemComponent>();
}

// =====================================================================
// Component lifetime
// =====================================================================

void UEGInteractionSystemComponent::BeginPlay()
{
	Super::BeginPlay();

	// Who controls the pawn decides whether this component traces, and on a client that
	// answer arrives after BeginPlay through OnRep_Controller. Re-run it on every change.
	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UEGInteractionSystemComponent::HandleOwnerControllerChanged);
	}

	RefreshOwnerControlState();
}

void UEGInteractionSystemComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UEGInteractionSystemComponent::HandleOwnerControllerChanged);
	}

	ResetControllerInteractions();
	Super::EndPlay(EndPlayReason);
}

void UEGInteractionSystemComponent::ResetControllerInteractions()
{
	if (bResettingController) return;
	// The pawn may already belong to another connection. Never send the previous
	// owner's cancels/results there, or let a callback start work during teardown.
	TGuardValue<bool> Guard(bResettingController, true);
	ClearInputBindings();
	const auto Pending = MoveTemp(PendingActivations);
	PendingActivations.Reset();
	for (const auto& Pair : Pending)
	{
		if (UEGInteraction* Interaction = Pair.Value.Get())
		{
			Interaction->HandleRevoked();
		}
	}
	CancelAllInteractions();
	ClearFocus();
	PromptProgress.Reset();
}

void UEGInteractionSystemComponent::HandleOwnerControllerChanged(APawn* /*Pawn*/, AController* OldController, AController* NewController)
{
	if (OldController != NewController)
	{
		ResetControllerInteractions();
	}
	RefreshOwnerControlState();
}

void UEGInteractionSystemComponent::RefreshOwnerControlState()
{
	const bool bLocal = IsLocallyControlled();
	bWantsLocalTick = bLocal;
	UpdateShouldTick();

	if (bLocal)
	{
		// The input component may not exist yet when possession lands on a client; the tick
		// retries the bind until it does.
		EnsureInputBindings();
		return;
	}

	ClearFocus();
	ClearInputBindings();
}

bool UEGInteractionSystemComponent::HasAuthority() const
{
	return GetOwner() && GetOwner()->HasAuthority();
}

bool UEGInteractionSystemComponent::IsLocallyControlled() const
{
	if (const APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		return OwnerPawn->IsLocallyControlled();
	}
	return GetOwner() && GetOwner()->HasLocalNetOwner();
}

bool UEGInteractionSystemComponent::GetShouldTick() const
{
	// A remote hold can also be waiting on a non-ticking task.
	return bWantsLocalTick || (!Active.IsEmpty() && HasAuthority()) || Super::GetShouldTick();
}

void UEGInteractionSystemComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// The base advances tasks. A veto on the server must win even on the
	// frame a remote player's hold would finish.
	if (!Active.IsEmpty() && !IsInteractionAllowed())
	{
		CancelAllInteractions();
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bWantsLocalTick)
	{
		return;
	}

	EnsureInputBindings();

	if (!IsInteractionAllowed())
	{
		CancelAllInteractions();
		ClearFocus();
		return;
	}

	PromptAccumulator += DeltaTime;
	TraceAccumulator += DeltaTime;
	if (TraceTickInterval > 0.0f && TraceAccumulator < TraceTickInterval)
	{
		return;
	}
	TraceAccumulator = 0.0f;

	PerformTrace();
	PostFocusTrace();

	// A new focus or grant draws at once. Otherwise presentations are only re-read at PromptRefreshInterval:
	// RefreshFocus, RefreshPrompts and an ended interaction rebuild immediately.
	if (bPromptsDirty || PromptRefreshInterval <= 0.0f || PromptAccumulator >= PromptRefreshInterval)
	{
		RebuildPrompts();
	}
}

// =====================================================================
// Input
// =====================================================================

void UEGInteractionSystemComponent::RefreshInputBindings()
{
	ClearInputBindings();
	EnsureInputBindings();
}

void UEGInteractionSystemComponent::ClearInputBindings()
{
	if (UEnhancedInputComponent* EnhancedInput = BoundInputComponent.Get())
	{
		for (const uint32 Handle : InputBindingHandles)
		{
			EnhancedInput->RemoveBindingByHandle(Handle);
		}
	}

	BoundInputComponent.Reset();
	InputBindingHandles.Reset();
	BoundSlots.Reset();
}

void UEGInteractionSystemComponent::EnsureInputBindings()
{
	if (!bAutoBindInput || InputSlots.Num() == 0)
	{
		if (BoundInputComponent.IsValid())
		{
			ClearInputBindings();
		}
		return;
	}

	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	UEnhancedInputComponent* EnhancedInput = OwnerPawn ? Cast<UEnhancedInputComponent>(OwnerPawn->InputComponent) : nullptr;
	if (!EnhancedInput)
	{
		if (BoundInputComponent.IsValid())
		{
			ClearInputBindings();
		}
		return;
	}

	// Rebind when the component changed or any slot's action differs from what was bound.
	bool bUpToDate = BoundInputComponent.Get() == EnhancedInput && BoundSlots.Num() == InputSlots.Num();
	for (int32 Index = 0; bUpToDate && Index < BoundSlots.Num(); ++Index)
	{
		const TObjectPtr<UInputAction>* Current = InputSlots.Find(BoundSlots[Index].Key);
		bUpToDate = Current && Current->Get() == BoundSlots[Index].Value.Get();
	}
	if (bUpToDate)
	{
		return;
	}

	ClearInputBindings();
	BoundInputComponent = EnhancedInput;

	for (const TPair<FGameplayTag, TObjectPtr<UInputAction>>& Slot : InputSlots)
	{
		BoundSlots.Emplace(Slot.Key, Slot.Value.Get());
		if (!Slot.Key.IsValid() || !Slot.Value)
		{
			continue;
		}

		InputBindingHandles.Add(EnhancedInput->BindAction(Slot.Value, ETriggerEvent::Started, this, &UEGInteractionSystemComponent::HandleSlotStarted, Slot.Key).GetHandle());
		InputBindingHandles.Add(EnhancedInput->BindAction(Slot.Value, ETriggerEvent::Completed, this, &UEGInteractionSystemComponent::HandleSlotReleased, Slot.Key).GetHandle());
		InputBindingHandles.Add(EnhancedInput->BindAction(Slot.Value, ETriggerEvent::Canceled, this, &UEGInteractionSystemComponent::HandleSlotReleased, Slot.Key).GetHandle());
	}
}

bool UEGInteractionSystemComponent::GetSlotInputPrompt(FGameplayTag InputTag, const UInputMappingContext* MappingContext,
	FEFInputPromptEntry& OutPrompt) const
{
	OutPrompt = {};
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : Cast<APlayerController>(GetOwner());
	const TObjectPtr<UInputAction>* Action = InputSlots.Find(InputTag);
	return IsValid(Controller) && Controller->IsLocalController() && Action && IsValid(Action->Get())
		&& UEFPlayerMappableKeySettings::GetActionInputPrompt(Controller->GetLocalPlayer(), MappingContext, Action->Get(), OutPrompt);
}

void UEGInteractionSystemComponent::HandleSlotStarted(FGameplayTag InputTag)
{
	TryActivateSlot(InputTag);
}

void UEGInteractionSystemComponent::HandleSlotReleased(FGameplayTag InputTag)
{
	ReleaseSlot(InputTag);
}

// =====================================================================
// Gating
// =====================================================================

void UEGInteractionSystemComponent::SetInteractionBlocked(bool bBlocked)
{
	if (bInteractionBlocked == bBlocked)
	{
		return;
	}

	bInteractionBlocked = bBlocked;
	UE_CLOG(bDebugLog, LogEGInteractionSystem, Log, TEXT("[%s] Interaction %s"), *GetNameSafe(GetOwner()), bBlocked ? TEXT("BLOCKED") : TEXT("UNBLOCKED"));

	if (!IsInteractionAllowed())
	{
		CancelAllInteractions();
		ClearFocus();
	}
}

bool UEGInteractionSystemComponent::IsInteractionAllowed() const
{
	return !bResettingController && !bInteractionBlocked && CanOwnerInteract();
}

// =====================================================================
// Actions
// =====================================================================

bool UEGInteractionSystemComponent::TryActivateSlot(FGameplayTag InputTag)
{
	return ActivateInstance(FindGrantedForSlot(InputTag));
}

void UEGInteractionSystemComponent::ReleaseSlot(FGameplayTag InputTag)
{
	const bool bAuthority = HasAuthority();

	// Active instances, granted or lingering after focus moved on.
	TArray<TObjectPtr<UEGInteraction>> ActiveCopy = Active;
	for (UEGInteraction* Interaction : ActiveCopy)
	{
		if (!Interaction || Interaction->GetActivationInputTag() != InputTag || !Interaction->IsActive())
		{
			continue;
		}

		Interaction->HandleInputReleased();
		if (!bAuthority && Interaction->NetPolicy != EEGInteractionNetPolicy::LocalOnly)
		{
			ServerInputReleased(Interaction->GetActivationId());
		}
	}

	// Completed visuals and revoked focus still have a pending authoritative operation.
	const auto PendingCopy = PendingActivations;
	for (const auto& Pending : PendingCopy)
	{
		UEGInteraction* Interaction = Pending.Value;
		if (Interaction && !Interaction->IsActive() && Interaction->GetActivationInputTag() == InputTag && !bAuthority)
		{
			ServerInputReleased(Interaction->GetActivationId());
		}
	}
}

bool UEGInteractionSystemComponent::TryActivateById(FGameplayTag Id)
{
	return ActivateInstance(FindGrantedInteraction(Id));
}

void UEGInteractionSystemComponent::CancelAllInteractions()
{
	TArray<TObjectPtr<UEGInteraction>> ActiveCopy = Active;
	for (UEGInteraction* Interaction : ActiveCopy)
	{
		if (Interaction)
		{
			Interaction->CancelInteraction();
		}
	}

	const auto GrantedCopy = Granted;
	for (UEGInteraction* Interaction : GrantedCopy)
	{
		if (Interaction && Interaction->IsServerPending())
		{
			if (StartingPredictions.Contains(Interaction->GetActivationId()))
			{
				PendingActivations.Remove(Interaction->GetActivationId());
			}
			else if (!bResettingController && !HasAuthority())
			{
				ServerCancel(Interaction->GetActivationId());
			}
			Interaction->HandleRevoked();
		}
	}
}

void UEGInteractionSystemComponent::RefreshFocus()
{
	if (!bWantsLocalTick)
	{
		return;
	}

	if (!IsInteractionAllowed())
	{
		ClearFocus();
		return;
	}

	PerformTrace();
	PostFocusTrace();
	RebuildPrompts();
}

void UEGInteractionSystemComponent::RefreshPrompts()
{
	RebuildPrompts();
}

bool UEGInteractionSystemComponent::ActivateInstance(UEGInteraction* Interaction)
{
	if (!Interaction || Interaction->IsActive() || Interaction->IsServerPending())
	{
		return false;
	}

	for (UEGInteraction* Running : Active)
	{
		if (Running && Running != Interaction && Running->GetProvider() == Interaction->GetProvider()
			&& Running->GetInteractionId() == Interaction->GetInteractionId())
		{
			return false;
		}
	}

	if (!IsInteractionAllowed() || !Interaction->CanActivate())
	{
		return false;
	}

	for (const auto& Pending : PendingActivations)
	{
		if (Pending.Value && Pending.Value->GetTargetActor() == Interaction->GetTargetActor())
		{
			return false;
		}
	}

	const bool bAuthority = HasAuthority();
	const int32 ActivationId = NextActivationId++;

	switch (Interaction->NetPolicy)
	{
	case EEGInteractionNetPolicy::LocalOnly:
		Interaction->BeginActivation(ActivationId, false);
		return true;

	case EEGInteractionNetPolicy::LocalPredicted:
		if (bAuthority)
		{
			// Listen host or standalone: the granted instance is the authoritative one.
			Interaction->BeginActivation(ActivationId, false);
			return true;
		}
		PendingActivations.Add(ActivationId, Interaction);
		StartingPredictions.Add(ActivationId);
		Interaction->BeginActivation(ActivationId, true);
		StartingPredictions.Remove(ActivationId);
		if (!PendingActivations.Contains(ActivationId)) return false;
		ServerActivate(Interaction->GetProvider(), Interaction->GetInteractionId(), Interaction->GetHitResult(), Interaction->GetHitComponent(), ActivationId);
		return true;

	case EEGInteractionNetPolicy::ServerOnly:
		if (bAuthority)
		{
			Interaction->BeginActivation(ActivationId, false);
			return true;
		}
		PendingActivations.Add(ActivationId, Interaction);
		Interaction->BeginServerPending(ActivationId);
		ServerActivate(Interaction->GetProvider(), Interaction->GetInteractionId(), Interaction->GetHitResult(), Interaction->GetHitComponent(), ActivationId);
		return true;
	}

	return false;
}

UEGInteraction* UEGInteractionSystemComponent::FindGrantedForSlot(FGameplayTag InputTag) const
{
	UEGInteraction* Best = nullptr;
	int32 BestPriority = TNumericLimits<int32>::Lowest();

	for (UEGInteraction* Interaction : Granted)
	{
		if (!Interaction || Interaction->GetInputTag() != InputTag || Interaction->IsActive() || Interaction->IsServerPending())
		{
			continue;
		}

		const FEGInteractionDefinition* Definition = Interaction->GetSpec().GetBase();
		const int32 Priority = Definition ? Definition->Priority : 0;
		if (Priority <= BestPriority && Best)
		{
			continue;
		}

		if (!Interaction->CanActivate())
		{
			continue;
		}

		Best = Interaction;
		BestPriority = Priority;
	}

	return Best;
}

UEGInteraction* UEGInteractionSystemComponent::FindGrantedInteraction(FGameplayTag Id) const
{
	for (UEGInteraction* Interaction : Granted)
	{
		if (Interaction && Interaction->GetInteractionId() == Id)
		{
			return Interaction;
		}
	}
	return nullptr;
}

UEGInteraction* UEGInteractionSystemComponent::FindByActivationId(int32 ActivationId) const
{
	if (const TObjectPtr<UEGInteraction>* Pending = PendingActivations.Find(ActivationId))
	{
		return Pending->Get();
	}
	for (UEGInteraction* Interaction : Active)
	{
		if (Interaction && Interaction->GetActivationId() == ActivationId)
		{
			return Interaction;
		}
	}
	for (UEGInteraction* Interaction : Granted)
	{
		if (Interaction && Interaction->GetActivationId() == ActivationId)
		{
			return Interaction;
		}
	}
	return nullptr;
}

// =====================================================================
// Called by UEGInteraction
// =====================================================================

void UEGInteractionSystemComponent::NotifyInteractionStarted(UEGInteraction* Interaction)
{
	if (!Interaction)
	{
		return;
	}

	Active.AddUnique(Interaction);
	UpdateShouldTick();
	UE_CLOG(bDebugLog, LogEGInteractionSystem, Log, TEXT("[%s] %s started %s on %s"), *GetNameSafe(GetOwner()), HasAuthority() ? TEXT("[SERVER]") : TEXT("[CLIENT]"), *Interaction->GetInteractionId().ToString(), *GetNameSafe(Interaction->GetTargetActor()));
	OnInteractionStarted.Broadcast(Interaction);
}

void UEGInteractionSystemComponent::NotifyInteractionEnded(UEGInteraction* Interaction, bool bCancelled, bool bNotifyServer)
{
	if (!Interaction)
	{
		return;
	}

	// Delegates may start another activation on this instance. Snapshot the ending one first.
	const bool bWasActive = Active.Remove(Interaction) > 0;
	UpdateShouldTick();
	const int32 ActivationId = Interaction->GetActivationId();
	const bool bCancelledBeforeSend = bCancelled && StartingPredictions.Contains(ActivationId);
	if (bCancelledBeforeSend)
	{
		PendingActivations.Remove(ActivationId);
		// There will be no authoritative result to release this prediction.
		Interaction->HandleRevoked();
	}
	const bool bPending = PendingActivations.Contains(ActivationId);
	const bool bLocalOnly = Interaction->NetPolicy == EEGInteractionNetPolicy::LocalOnly;
	const FGameplayTag InteractionId = Interaction->GetInteractionId();
	const TWeakObjectPtr<AActor> Interactor = Interaction->GetInteractorActor();
	const TWeakObjectPtr<AActor> Target = Interaction->GetTargetActor();
	const bool bCompleted = bWasActive && !bCancelled && !bLocalOnly && !bPending &&
		!Interaction->IsServerPending() && HasAuthority() && InteractionId.IsValid();
#if !UE_BUILD_SHIPPING
	if ((!bCompleted || !Interactor.IsValid()) && EFGameplayTrace::IsEnabled())
	{
		const TCHAR* Reason = bCancelled ? TEXT("Cancelled") : !bWasActive ? TEXT("Inactive") :
			bLocalOnly ? TEXT("LocalOnly") : (bPending || Interaction->IsServerPending()) ? TEXT("Pending") :
			!HasAuthority() ? TEXT("NoAuthority") : !InteractionId.IsValid() ? TEXT("InvalidId") : TEXT("InvalidInteractor");
		EFGameplayTrace::Record(this, EFGameplayTrace::NewId(), TEXT("Interaction.End"), EEFTraceOutcome::Skipped,
			FString::Printf(TEXT("%s Activation=%d %s"), *InteractionId.ToString(), ActivationId, Reason), Interaction);
	}
#endif
	// A native end listener can immediately reactivate this same object.
	Interaction->OnEndedNative.Broadcast(bCancelled);
	if (Interaction->GetActivationId() == ActivationId && PromptProgress.Contains(Interaction->GetSpec().Handle))
	{
		SetPromptProgress(Interaction->GetSpec().Handle, 0.0f);
	}

	UE_CLOG(bDebugLog, LogEGInteractionSystem, Log, TEXT("[%s] %s ended %s (%s)"), *GetNameSafe(GetOwner()), HasAuthority() ? TEXT("[SERVER]") : TEXT("[CLIENT]"), *InteractionId.ToString(), bCancelled ? TEXT("cancelled") : TEXT("completed"));
	if (!bPending)
	{
		OnInteractionEnded.Broadcast(Interaction, bCancelled);
	}

	if (HasAuthority())
	{
		if (!bCancelledBeforeSend && !bResettingController && !bLocalOnly && !IsLocallyControlled())
		{
			ClientInteractionEnded(ActivationId, bCancelled);
		}
	}
	else if (!bCancelledBeforeSend && !bResettingController && bNotifyServer && bCancelled && !bLocalOnly)
	{
		ServerCancel(ActivationId);
	}

	if (bWantsLocalTick)
	{
		RebuildPrompts();
	}

	if (bCompleted && Interactor.IsValid())
	{
		FEFGameplayAction Action;
		Action.ActionTag = EFGameplayActions::InteractionCompleted;
		Action.Instigator = Interactor.Get();
		Action.Target = Target.Get();
		Action.SourceTags.AddTag(InteractionId);
		Action.ContextName = InteractionId.GetTagName();
		Action.PublishFrom(Interaction);
	}
}

void UEGInteractionSystemComponent::NotifyActivationRejected(UEGInteraction* Interaction)
{
#if !UE_BUILD_SHIPPING
	if (const uint64 Id = EFGameplayTrace::NewId())
		EFGameplayTrace::Record(this, Id, TEXT("Interaction.Activation"), EEFTraceOutcome::Rejected,
			IsValid(Interaction) ? Interaction->GetInteractionId().ToString() : FString(TEXT("InvalidInteraction")), Interaction);
#endif
	UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Server rejected %s"), *GetNameSafe(GetOwner()), Interaction ? *Interaction->GetInteractionId().ToString() : TEXT("?"));
	OnActivationRejected.Broadcast(Interaction);
}

void UEGInteractionSystemComponent::SetPromptProgress(int32 Handle, float Progress)
{
	if (Progress <= 0.0f)
	{
		if (PromptProgress.Remove(Handle) == 0)
		{
			return;
		}
	}
	else
	{
		float& Stored = PromptProgress.FindOrAdd(Handle);
		if (FMath::IsNearlyEqual(Stored, Progress, KINDA_SMALL_NUMBER))
		{
			return;
		}
		Stored = Progress;
	}

	for (FEGInteractionPrompt& Prompt : Prompts)
	{
		if (Prompt.Handle == Handle)
		{
			Prompt.Progress = Progress;
			break;
		}
	}

	OnPromptProgressChanged.Broadcast(Handle, Progress);
}

// =====================================================================
// Authority
// =====================================================================

void UEGInteractionSystemComponent::ServerActivate_Implementation(UEGInteractionProviderComponent* Provider, FGameplayTag Id, FHitResult Hit, UPrimitiveComponent* HitComponent, int32 ActivationId)
{
	UEGInteraction* Interaction = PrepareServerActivation(Provider, Id, Hit, HitComponent, ActivationId);

	// The result goes out before the instance runs: an instant interaction ends inside
	// BeginActivation, and its end notification must not overtake the acceptance.
	ClientActivationResult(ActivationId, Interaction != nullptr);

	if (Interaction)
	{
		Interaction->BeginActivation(ActivationId, false);
	}
}

void UEGInteractionSystemComponent::ServerInputReleased_Implementation(int32 ActivationId)
{
	if (UEGInteraction* Interaction = FindByActivationId(ActivationId))
	{
		Interaction->HandleInputReleased();
	}
}

void UEGInteractionSystemComponent::ServerCancel_Implementation(int32 ActivationId)
{
	if (UEGInteraction* Interaction = FindByActivationId(ActivationId))
	{
		Interaction->CancelInteraction();
	}
}

void UEGInteractionSystemComponent::ClientActivationResult_Implementation(int32 ActivationId, bool bAccepted)
{
	if (UEGInteraction* Interaction = PendingActivations.FindRef(ActivationId).Get())
	{
		if (!bAccepted)
		{
			PendingActivations.Remove(ActivationId);
		}
		Interaction->HandleServerResult(bAccepted);
	}
}

void UEGInteractionSystemComponent::ClientInteractionEnded_Implementation(int32 ActivationId, bool bCancelled)
{
	if (UEGInteraction* Interaction = PendingActivations.FindRef(ActivationId).Get())
	{
		PendingActivations.Remove(ActivationId);
		Interaction->HandleServerEnded(bCancelled);
	}
}

UEGInteraction* UEGInteractionSystemComponent::PrepareServerActivation(UEGInteractionProviderComponent* Provider, FGameplayTag Id, const FHitResult& ClientHit, UPrimitiveComponent* ClientHitComponent, int32 ActivationId)
{
	if (!HasAuthority())
	{
		return nullptr;
	}

	if (FindByActivationId(ActivationId))
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: activation id %d is already in use"), *GetNameSafe(GetOwner()), ActivationId);
		return nullptr;
	}

	for (UEGInteraction* Running : Active)
	{
		if (Running && Running->GetProvider() == Provider && Running->GetInteractionId() == Id)
		{
			return nullptr;
		}
	}

	FHitResult ServerHit;
	FInstancedStruct Definition;
	if (!ValidateServerRequest(Provider, Id, ClientHit, ClientHitComponent, ServerHit, Definition))
	{
		return nullptr;
	}

	// Server-side instances are transient: created per request, dropped when they end. They
	// carry the server's own hit, never the client's.
	UEGInteraction* Interaction = CreateInstance(Provider, Definition, ServerHit, ServerHit.GetComponent());
	if (!Interaction)
	{
		return nullptr;
	}

	if (!Interaction->CanActivate())
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: %s refused via CanActivate"), *GetNameSafe(GetOwner()), *Id.ToString());
		return nullptr;
	}

	return Interaction;
}

bool UEGInteractionSystemComponent::ValidateServerRequest(UEGInteractionProviderComponent* Provider, FGameplayTag Id, const FHitResult& ClientHit, UPrimitiveComponent* ClientHitComponent, FHitResult& OutServerHit, FInstancedStruct& OutDefinition) const
{
	if (!IsValid(Provider) || !IsValid(Provider->GetOwner()) || !Id.IsValid())
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: no provider"), *GetNameSafe(GetOwner()));
		return false;
	}

	if (!IsInteractionAllowed())
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: interaction is gated"), *GetNameSafe(GetOwner()));
		return false;
	}

	AActor* Target = Provider->GetOwner();
	if (ClientHit.GetActor() && ClientHit.GetActor() != Target)
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: hit actor is not the provider's owner"), *GetNameSafe(GetOwner()));
		return false;
	}

	if (ClientHitComponent && ClientHitComponent->GetOwner() != Target)
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: hit component belongs to another actor"), *GetNameSafe(GetOwner()));
		return false;
	}

	// Range is measured against the target's own collision, never the point the client named.
	const FVector OwnerLocation = GetOwner()->GetActorLocation();
	FVector ClosestPoint = Target->GetActorLocation();
	float DistanceToTarget = ClientHitComponent ? ClientHitComponent->GetClosestPointOnCollision(OwnerLocation, ClosestPoint) : -1.0f;
	if (DistanceToTarget < 0.0f)
	{
		DistanceToTarget = Target->ActorGetDistanceToCollision(OwnerLocation, TraceChannel, ClosestPoint);
	}
	if (DistanceToTarget < 0.0f)
	{
		ClosestPoint = Target->GetComponentsBoundingBox(true).GetClosestPointTo(OwnerLocation);
		DistanceToTarget = FVector::Dist(OwnerLocation, ClosestPoint);
	}

	const float ValidationDistance = InteractionRange + TraceRadius + ValidationSlack;
	if (DistanceToTarget > ValidationDistance)
	{
		UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: %s is out of range (%.0f > %.0f)"), *GetNameSafe(GetOwner()), *GetNameSafe(Target), DistanceToTarget, ValidationDistance);
		return false;
	}

	// The client's point only says where to look. The server traces there itself, and the first
	// thing its line meets has to be the target: a fabricated point in open air hits nothing.
	FVector ViewLocation;
	FRotator ViewRotation;
	GetViewPoint(ViewLocation, ViewRotation);
	const FVector AimPoint = ClientHit.GetActor() ? FVector(ClientHit.ImpactPoint) : ClosestPoint;

	if (AimPoint.ContainsNaN() || ViewLocation.ContainsNaN())
	{
		return false;
	}
	const FVector Direction = (AimPoint - ViewLocation).GetSafeNormal();
	const FVector ViewDirection = ViewRotation.Vector();
	const double ForwardDistance = FVector::DotProduct(AimPoint - ViewLocation, ViewDirection);
	const float SweepRadius = TraceMode == EEGInteractionSystemTraceMode::SphereSweep ? FMath::Max(0.0f, TraceRadius) : 0.0f;
	// An assisted target may be picked off the crosshair by its size and the assist cone. Whether it is assisted is
	// read from the server's own copy of its collision, never from the client.
	float AssistRadiusAllowance = 0.0f;
	float AssistAngleAllowance = 0.0f;
	if (IsAssistShape(ClientHitComponent))
	{
		FVector AssistAnchor;
		GetAssistShape(Provider, ClientHitComponent, AssistAnchor, AssistRadiusAllowance);
		AssistRadiusAllowance = FMath::Max(AssistRadiusAllowance, AssistMinRadius);
		AssistAngleAllowance = AssistAngle * FMath::Max(1.0f, AssistReleaseScale);
	}
	// Allow the sweep width, the assist cone, plus bounded camera replication delay.
	const double LateralAllowance = SweepRadius + AssistRadiusAllowance + FMath::Max(0.0, ForwardDistance)
		* FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FMath::Clamp(ValidationAimTolerance, 0.0f, 45.0f) + AssistAngleAllowance, 0.0f, 60.0f)));
	if (Direction.IsNearlyZero() || ForwardDistance <= 0.0
		|| (AimPoint - ViewLocation - ViewDirection * ForwardDistance).SizeSquared() > FMath::Square(LateralAllowance))
	{
		return false;
	}

	FCollisionQueryParams Params;
	BuildQueryParams(Params);
	const FVector TraceEnd = ViewLocation + Direction * ValidationDistance;
	OutServerHit = FHitResult();
	if (bRequiresLineOfSight)
	{
		const UWorld* World = GetWorld();
		if (!World)
		{
			return false;
		}

		FHitResult TraceHit;
		if (!TraceThroughAssistShapes(TraceHit, ViewLocation, TraceEnd, Target, Params))
		{
			UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: %s is occluded or not where the client said"), *GetNameSafe(GetOwner()), *GetNameSafe(Target));
			return false;
		}
		OutServerHit = TraceHit;
	}
	else
	{
		// Occlusion is optional; intersecting server-owned geometry is mandatory.
		// Resolve the nearest target part instead of trusting ClientHitComponent.
		TInlineComponentArray<UPrimitiveComponent*> Primitives;
		Target->GetComponents(Primitives);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (!IsValid(Primitive) || !Primitive->IsQueryCollisionEnabled()
				|| Primitive->GetCollisionResponseToChannel(TraceChannel) == ECR_Ignore)
			{
				continue;
			}
			FHitResult PartHit;
			if (Primitive->LineTraceComponent(PartHit, ViewLocation, TraceEnd, Params)
				&& (!OutServerHit.GetComponent() || PartHit.Time < OutServerHit.Time))
			{
				OutServerHit = PartHit;
			}
		}
	}

	if (!OutServerHit.GetComponent() || OutServerHit.GetActor() != Target
		|| OutServerHit.ImpactPoint.ContainsNaN()
		|| FVector::DistSquared(OwnerLocation, OutServerHit.ImpactPoint) > FMath::Square(ValidationDistance))
	{
		return false;
	}

	FEGInteractionQuery Query;
	Query.Interactor = GetOwner();
	Query.System = const_cast<UEGInteractionSystemComponent*>(this);
	Query.Hit = OutServerHit;
	Query.HitComponent = OutServerHit.GetComponent();
	Query.bServer = true;

	TArray<FInstancedStruct> Definitions;
	Provider->GatherInteractions(Query, Definitions);
	for (const FInstancedStruct& Entry : Definitions)
	{
		const FEGInteractionDefinition* Definition = Entry.GetPtr<FEGInteractionDefinition>();
		if (!Definition || Definition->Id != Id || !Definition->InteractionClass)
		{
			continue;
		}

		// A LocalOnly class never runs on the server; a request for one is malformed.
		const UEGInteraction* DefaultInteraction = Definition->InteractionClass->GetDefaultObject<UEGInteraction>();
		if (!DefaultInteraction || DefaultInteraction->NetPolicy == EEGInteractionNetPolicy::LocalOnly)
		{
			UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: %s is local-only"), *GetNameSafe(GetOwner()), *Id.ToString());
			return false;
		}

		OutDefinition = Entry;
		return true;
	}

	UE_CLOG(bDebugLog, LogEGInteractionSystem, Warning, TEXT("[%s] Rejected: %s does not offer %s for this hit"), *GetNameSafe(GetOwner()), *GetNameSafe(Target), *Id.ToString());
	return false;
}

// =====================================================================
// Trace and focus
// =====================================================================

void UEGInteractionSystemComponent::GetViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	if (const APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		if (const APlayerController* PlayerController = Cast<APlayerController>(OwnerPawn->GetController()))
		{
			PlayerController->GetPlayerViewPoint(OutLocation, OutRotation);
			return;
		}
		OwnerPawn->GetActorEyesViewPoint(OutLocation, OutRotation);
		return;
	}

	OutLocation = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
	OutRotation = GetOwner() ? GetOwner()->GetActorRotation() : FRotator::ZeroRotator;
}

void UEGInteractionSystemComponent::BuildQueryParams(FCollisionQueryParams& OutParams) const
{
	OutParams = FCollisionQueryParams(SCENE_QUERY_STAT(EGInteractionSystemTrace), bTraceComplex, GetOwner());
	if (GetOwner() && GetOwner()->GetInstigator())
	{
		OutParams.AddIgnoredActor(GetOwner()->GetInstigator());
	}
	for (const AActor* Ignored : AdditionalIgnoredActors)
	{
		if (Ignored)
		{
			OutParams.AddIgnoredActor(Ignored);
		}
	}
}

bool UEGInteractionSystemComponent::HasLineOfSightToPoint(const FVector& From, const AActor* Target, const FVector& Point) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FCollisionQueryParams Params;
	BuildQueryParams(Params);
	if (Target)
	{
		Params.AddIgnoredActor(Target);
	}
	return !World->LineTraceTestByChannel(From, Point, TraceChannel, Params);
}

bool UEGInteractionSystemComponent::HasLineOfSight(const FVector& ViewLocation, const FHitResult& Hit) const
{
	const AActor* Target = Hit.GetActor();
	if (!Target)
	{
		return false;
	}

	// The impact point, not the actor origin: an origin inside the mesh blocks its own trace.
	const FVector TargetPoint = Hit.ImpactPoint.IsNearlyZero() ? Target->GetActorLocation() : FVector(Hit.ImpactPoint);
	return HasLineOfSightToPoint(ViewLocation, Target, TargetPoint);
}

bool UEGInteractionSystemComponent::TraceFocusLine(FHitResult& OutHit, const FVector& Start, const FVector& End, ECollisionChannel Channel, const FCollisionQueryParams& Params) const
{
	return TraceInteractionLine(OutHit, Start, End, Channel, Params);
}

bool UEGInteractionSystemComponent::TraceInteractionLine(FHitResult& OutHit, const FVector& Start, const FVector& End, ECollisionChannel Channel, const FCollisionQueryParams& Params) const
{
	const UWorld* World = GetWorld();
	return World && World->LineTraceSingleByChannel(OutHit, Start, End, Channel, Params);
}

void UEGInteractionSystemComponent::PerformTrace()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	GetViewPoint(ViewLocation, ViewRotation);
	const FVector ViewDirection = ViewRotation.Vector();
	const FVector TraceEnd = ViewLocation + ViewDirection * InteractionRange;

	FCollisionQueryParams Params;
	BuildQueryParams(Params);

	UEGInteractionProviderComponent* Provider = nullptr;
	FHitResult BestHit;

	// The precise line goes first: a sphere sweep alone cannot pick out a button on a panel.
	FHitResult LineHit;
	const bool bLineHit = TraceFocusLine(LineHit, ViewLocation, TraceEnd, TraceChannel, Params);

	if (TraceMode == EEGInteractionSystemTraceMode::Intent)
	{
		PerformIntentTrace(ViewLocation, ViewDirection, Params, bLineHit ? &LineHit : nullptr);
		DrawDebugInfo(ViewLocation, TraceEnd, FocusedProvider.IsValid());
		return;
	}

	if (bLineHit)
	{
		Provider = UEGInteractionProviderComponent::FindProvider(LineHit.GetActor());
		BestHit = LineHit;
	}

	if (!Provider && TraceMode == EEGInteractionSystemTraceMode::SphereSweep && TraceRadius > 0.0f)
	{
		TArray<FHitResult> Hits;
		if (World->SweepMultiByChannel(Hits, ViewLocation, TraceEnd, FQuat::Identity, TraceChannel, FCollisionShape::MakeSphere(TraceRadius), Params))
		{
			// Sweep results arrive sorted by distance. The first provider that is not occluded wins.
			for (const FHitResult& Hit : Hits)
			{
				UEGInteractionProviderComponent* Candidate = UEGInteractionProviderComponent::FindProvider(Hit.GetActor());
				if (!Candidate)
				{
					continue;
				}
				if (bRequiresLineOfSight && !HasLineOfSight(ViewLocation, Hit))
				{
					continue;
				}
				Provider = Candidate;
				BestHit = Hit;
				break;
			}
		}
	}

	if (Provider)
	{
		SetFocus(Provider, BestHit);
	}
	else
	{
		ClearFocus();
	}

	DrawDebugInfo(ViewLocation, TraceEnd, Provider != nullptr);
}

// =====================================================================
// Intent
// =====================================================================

void UEGInteractionSystemComponent::PerformIntentTrace(const FVector& ViewLocation, const FVector& ViewDirection, const FCollisionQueryParams& Params, const FHitResult* LineHit)
{
	UEGInteractionProviderComponent* LineProvider = LineHit ? UEGInteractionProviderComponent::FindProvider(LineHit->GetActor()) : nullptr;
	const bool bLineAssisted = LineProvider && IsAssistShape(LineHit->GetComponent());

	// Exact tier: the line on a target that takes no assist (a shelf slot, a panel part), or on one another stack
	// serves. A nearer assisted focus still inside its release cone survives a farther exact hit.
	if (LineHit && !bLineAssisted && (LineProvider || IsExactLineTarget(*LineHit)))
	{
		FHitResult KeptHit;
		if (KeepAssistFocus(ViewLocation, ViewDirection, Params, LineHit->Distance, KeptHit))
		{
			SetFocus(FocusedProvider.Get(), KeptHit);
			MarkFocusSeen(true);
			return;
		}
		if (LineProvider)
		{
			SetFocus(LineProvider, *LineHit);
			MarkFocusSeen(false);
		}
		else
		{
			// Another stack's target: this one stands aside at once, with no grace.
			ClearFocus();
		}
		return;
	}

	// Assist tier: the line found nothing exact, or an assisted target that has to be scored against its neighbours.
	UEGInteractionProviderComponent* AssistProvider = nullptr;
	FHitResult AssistHit;
	if (FindAssistTarget(ViewLocation, ViewDirection, Params, AssistProvider, AssistHit))
	{
		SetFocus(AssistProvider, AssistHit);
		MarkFocusSeen(true);
		return;
	}

	// Nothing found: a focus confirmed moments ago survives a one-trace occlusion.
	const UWorld* World = GetWorld();
	const UPrimitiveComponent* Focused = FocusedComponent.Get();
	if (FocusGraceTime > 0.0f && World && FocusedProvider.IsValid() && Focused && Focused->IsQueryCollisionEnabled()
		&& World->GetTimeSeconds() - LastFocusSeenTime <= FocusGraceTime)
	{
		return;
	}
	ClearFocus();
}

bool UEGInteractionSystemComponent::FindAssistTarget(const FVector& ViewLocation, const FVector& ViewDirection, const FCollisionQueryParams& Params, UEGInteractionProviderComponent*& OutProvider, FHitResult& OutHit)
{
	UWorld* World = GetWorld();
	if (!World || AssistChannel.GetValue() == ECC_MAX)
	{
		return false;
	}

	// Only shapes that answer AssistChannel come back: the channel is the opt-in, and the physics scene the index.
	AssistOverlaps.Reset();
	World->OverlapMultiByChannel(AssistOverlaps, ViewLocation, FQuat::Identity, AssistChannel, FCollisionShape::MakeSphere(InteractionRange), Params);
	if (AssistOverlaps.IsEmpty())
	{
		return false;
	}

	struct FCandidate
	{
		UEGInteractionProviderComponent* Provider = nullptr;
		UPrimitiveComponent* Component = nullptr;
		FVector Anchor = FVector::ZeroVector;
		float Radius = 0.0f;
		float Score = 0.0f;
	};
	TArray<FCandidate, TInlineAllocator<16>> Candidates;
	for (const FOverlapResult& Overlap : AssistOverlaps)
	{
		UPrimitiveComponent* Component = Overlap.GetComponent();
		const AActor* Actor = Overlap.GetActor();
		if (!Component || !Actor || Actor == GetOwner())
		{
			continue;
		}
		UEGInteractionProviderComponent* Provider = UEGInteractionProviderComponent::FindProvider(Actor);
		if (!Provider)
		{
			continue;
		}

		FCandidate Candidate;
		Candidate.Provider = Provider;
		Candidate.Component = Component;
		GetAssistShape(Provider, Component, Candidate.Anchor, Candidate.Radius);
		const bool bFocused = bAssistFocus && Provider == FocusedProvider.Get() && Component == FocusedComponent.Get();
		if (ScoreAssistCandidate(ViewLocation, ViewDirection, Candidate.Anchor, Candidate.Radius, bFocused, Candidate.Score))
		{
			Candidates.Add(Candidate);
		}
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score < B.Score; });

	// The best two are checked for sight: one behind a wall gives way to the next, and no more lines are spent.
	const int32 Tries = FMath::Min(Candidates.Num(), 2);
	for (int32 Index = 0; Index < Tries; ++Index)
	{
		const FCandidate& Candidate = Candidates[Index];
		if (ResolveAssistHit(ViewLocation, Candidate.Anchor, Candidate.Radius, Candidate.Component, Params, OutHit))
		{
			OutProvider = Candidate.Provider;
			return true;
		}
	}
	return false;
}

bool UEGInteractionSystemComponent::KeepAssistFocus(const FVector& ViewLocation, const FVector& ViewDirection, const FCollisionQueryParams& Params, double ExactDistance, FHitResult& OutHit) const
{
	const UEGInteractionProviderComponent* Provider = FocusedProvider.Get();
	UPrimitiveComponent* Component = FocusedComponent.Get();
	if (!bAssistFocus || !Provider || !Component || !IsAssistShape(Component))
	{
		return false;
	}

	FVector Anchor;
	float Radius = 0.0f;
	GetAssistShape(Provider, Component, Anchor, Radius);
	float Score = 0.0f;
	if (!ScoreAssistCandidate(ViewLocation, ViewDirection, Anchor, Radius, true, Score)
		|| FVector::Dist(ViewLocation, Anchor) - FMath::Max(Radius, AssistMinRadius) >= ExactDistance)
	{
		return false;
	}
	return ResolveAssistHit(ViewLocation, Anchor, Radius, Component, Params, OutHit);
}

bool UEGInteractionSystemComponent::IsAssistShape(const UPrimitiveComponent* Component) const
{
	return TraceMode == EEGInteractionSystemTraceMode::Intent && AssistChannel.GetValue() != ECC_MAX && Component
		&& Component->IsQueryCollisionEnabled() && Component->GetCollisionResponseToChannel(AssistChannel) != ECR_Ignore;
}

void UEGInteractionSystemComponent::GetAssistShape(const UEGInteractionProviderComponent* Provider, const UPrimitiveComponent* Component, FVector& OutAnchor, float& OutRadius) const
{
	OutAnchor = Component ? Component->Bounds.Origin : FVector::ZeroVector;
	OutRadius = Provider && Provider->AssistRadius > 0.0f ? Provider->AssistRadius
		: (Component ? float(Component->Bounds.BoxExtent.GetMin()) : 0.0f);
}

bool UEGInteractionSystemComponent::ScoreAssistCandidate(const FVector& ViewLocation, const FVector& ViewDirection, const FVector& Anchor, float Radius, bool bFocused, float& OutScore) const
{
	OutScore = 0.0f;
	const double EffectiveRadius = FMath::Max(Radius, AssistMinRadius);
	const FVector ToAnchor = Anchor - ViewLocation;
	const double Distance = ToAnchor.Size();
	const double Forward = FVector::DotProduct(ToAnchor, ViewDirection);
	if (Distance - EffectiveRadius > InteractionRange || Forward <= 0.0)
	{
		return false;
	}

	const float Stickiness = bFocused ? AssistStickiness : 0.0f;
	const double DistanceScore = AssistDistanceWeight * Distance / FMath::Max(InteractionRange, 1.0f);
	if (Distance <= EffectiveRadius)
	{
		// The eye is inside its measured size, and it lies ahead: as centred as anything can be.
		OutScore = float(DistanceScore) - Stickiness;
		return true;
	}

	// How far the aim is from touching the target: the angle to its centre less its angular radius.
	const double CentreAngle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Forward / Distance, -1.0, 1.0)));
	const double SizeAngle = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(EffectiveRadius / Distance, 0.0, 1.0)));
	const double EdgeAngle = FMath::Max(0.0, CentreAngle - SizeAngle);
	const double Cone = AssistAngle * (bFocused ? FMath::Max(1.0f, AssistReleaseScale) : 1.0f);
	if (EdgeAngle > Cone)
	{
		return false;
	}

	OutScore = float(EdgeAngle / FMath::Max(AssistAngle, 0.1f) + DistanceScore) - Stickiness;
	return true;
}

bool UEGInteractionSystemComponent::ResolveAssistHit(const FVector& ViewLocation, const FVector& Anchor, float Radius, UPrimitiveComponent* Component, const FCollisionQueryParams& Params, FHitResult& OutHit) const
{
	AActor* Target = Component ? Component->GetOwner() : nullptr;
	const FVector Direction = (Anchor - ViewLocation).GetSafeNormal();
	if (!Target || Direction.IsNearlyZero())
	{
		return false;
	}

	// Through the centre and out the far side, so the line cannot stop short of a shape it grazes.
	const FVector End = Anchor + Direction * (FMath::Max(Radius, AssistMinRadius) * 2.0f);
	if (bRequiresLineOfSight)
	{
		FHitResult SightHit;
		if (!TraceThroughAssistShapes(SightHit, ViewLocation, End, Target, Params))
		{
			return false;
		}
		// The hint the server re-checks names the assisted shape itself, whichever part of the target the line met.
		if (SightHit.GetComponent() == Component || !Component->LineTraceComponent(OutHit, ViewLocation, End, Params))
		{
			OutHit = SightHit;
		}
		return true;
	}

	if (!Component->LineTraceComponent(OutHit, ViewLocation, End, Params))
	{
		OutHit = FHitResult(Target, Component, Anchor, -Direction);
		OutHit.TraceStart = ViewLocation;
		OutHit.TraceEnd = End;
		OutHit.Distance = float(FVector::Dist(ViewLocation, Anchor));
	}
	return true;
}

bool UEGInteractionSystemComponent::TraceThroughAssistShapes(FHitResult& OutHit, const FVector& Start, const FVector& End, const AActor* Target, const FCollisionQueryParams& Params) const
{
	FCollisionQueryParams Widened;
	const FCollisionQueryParams* Query = &Params;
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		if (!TraceInteractionLine(OutHit, Start, End, TraceChannel, *Query))
		{
			return false;
		}
		const AActor* HitActor = OutHit.GetActor();
		if (HitActor == Target)
		{
			return true;
		}
		// Another assisted target in front (a drop, an animal) is not a wall: look past it.
		if (!HitActor || !IsAssistShape(OutHit.GetComponent()))
		{
			return false;
		}
		if (Query == &Params)
		{
			Widened = Params;
			Query = &Widened;
		}
		Widened.AddIgnoredActor(HitActor);
	}
	return false;
}

void UEGInteractionSystemComponent::MarkFocusSeen(bool bFromAssist)
{
	bAssistFocus = bFromAssist && FocusedProvider.IsValid();
	if (const UWorld* World = GetWorld())
	{
		LastFocusSeenTime = World->GetTimeSeconds();
	}
}

void UEGInteractionSystemComponent::SetFocus(UEGInteractionProviderComponent* Provider, const FHitResult& Hit)
{
	if (!Provider)
	{
		ClearFocus();
		return;
	}

	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	const bool bProviderChanged = FocusedProvider.Get() != Provider;
	const bool bPartChanged = FocusedComponent.Get() != HitComponent;
	FocusHit = Hit;

	if (!bProviderChanged && !bPartChanged)
	{
		for (UEGInteraction* Interaction : Granted)
		{
			if (Interaction)
			{
				Interaction->UpdateSpecHit(Hit, HitComponent);
			}
		}

		// Same target, same part, but its definitions moved under us.
		if (Provider->GetDefinitionsRevision() != GrantedRevision)
		{
			Regrant();
		}
		return;
	}

	if (UEGInteractionProviderComponent* Previous = FocusedProvider.Get())
	{
		if (bProviderChanged)
		{
			Previous->NotifyFocus(false, FocusedComponent.Get());
		}
	}

	FocusedProvider = Provider;
	FocusedComponent = HitComponent;

	Regrant();

	// The provider hears about every part change; it applies its outline only once.
	Provider->NotifyFocus(true, HitComponent);
	OnFocusChanged.Broadcast(Provider->GetOwner(), Provider);
}

void UEGInteractionSystemComponent::ClearFocus()
{
	bAssistFocus = false;
	const bool bHadFocus = FocusedProvider.IsValid() || FocusedProvider.IsStale() || Granted.Num() > 0;
	if (!bHadFocus)
	{
		return;
	}

	if (UEGInteractionProviderComponent* Previous = FocusedProvider.Get())
	{
		Previous->NotifyFocus(false, FocusedComponent.Get());
	}

	FocusedProvider.Reset();
	FocusedComponent.Reset();
	FocusHit = FHitResult();

	RevokeAll();
	RebuildPrompts();
	OnFocusChanged.Broadcast(nullptr, nullptr);
}

AActor* UEGInteractionSystemComponent::GetFocusedActor() const
{
	const UEGInteractionProviderComponent* Provider = FocusedProvider.Get();
	return Provider ? Provider->GetOwner() : nullptr;
}

// =====================================================================
// Grants
// =====================================================================

UEGInteraction* UEGInteractionSystemComponent::CreateInstance(UEGInteractionProviderComponent* Provider, const FInstancedStruct& Definition, const FHitResult& Hit, UPrimitiveComponent* HitComponent)
{
	const FEGInteractionDefinition* Base = Definition.GetPtr<FEGInteractionDefinition>();
	if (!Base || !Base->InteractionClass || !Provider)
	{
		return nullptr;
	}

	UEGInteraction* Interaction = NewObject<UEGInteraction>(this, Base->InteractionClass);
	if (!Interaction)
	{
		return nullptr;
	}

	FEGInteractionSpec Spec;
	Spec.Handle = NextHandle++;
	Spec.Id = Base->Id;
	Spec.Provider = Provider;
	Spec.Definition = Definition;
	Spec.Hit = Hit;
	Spec.HitComponent = HitComponent;
	Interaction->InitInteraction(this, Spec);
	return Interaction;
}

void UEGInteractionSystemComponent::Regrant()
{
	bPromptsDirty = true;
	UEGInteractionProviderComponent* Provider = FocusedProvider.Get();
	if (!Provider)
	{
		RevokeAll();
		return;
	}

	FEGInteractionQuery Query;
	Query.Interactor = GetOwner();
	Query.System = this;
	Query.Hit = FocusHit;
	Query.HitComponent = FocusedComponent.Get();
	Query.bServer = false;

	TArray<FInstancedStruct> Definitions;
	Provider->GatherInteractions(Query, Definitions);
	GrantedRevision = Provider->GetDefinitionsRevision();

	TArray<TObjectPtr<UEGInteraction>> Previous = MoveTemp(Granted);
	Granted.Reset();

	const auto MatchesDefinition = [Provider](const FEGInteractionDefinition& Base)
	{
		return [Provider, &Base](const TObjectPtr<UEGInteraction>& Candidate)
		{
			return Candidate && Candidate->GetProvider() == Provider && Candidate->GetInteractionId() == Base.Id
				&& Candidate->GetClass() == Base.InteractionClass;
		};
	};

	for (const FInstancedStruct& Definition : Definitions)
	{
		const FEGInteractionDefinition* Base = Definition.GetPtr<FEGInteractionDefinition>();
		if (!Base || !Base->Id.IsValid() || !Base->InteractionClass)
		{
			continue;
		}

		// A grant that survived the refocus keeps its instance, and with it any running hold.
		UEGInteraction* Kept = nullptr;
		const int32 Existing = Previous.IndexOfByPredicate(MatchesDefinition(*Base));
		if (Existing != INDEX_NONE)
		{
			Kept = Previous[Existing];
			Previous.RemoveAt(Existing);
		}
		else
		{
			// An instance that outlived a focus loss is still running: re-adopt it rather than
			// granting a twin that could be activated alongside it.
			const int32 Lingering = Active.IndexOfByPredicate(MatchesDefinition(*Base));
			if (Lingering != INDEX_NONE)
			{
				Kept = Active[Lingering];
			}
		}

		if (Kept)
		{
			Kept->UpdateSpecHit(FocusHit, FocusedComponent.Get());
			if (!Kept->GetDefinitionStruct().Identical(&Definition, PPF_None))
			{
				if (Kept->IsActive() || Kept->IsServerPending())
				{
					// Running: it keeps its behaviour, only the parameters it will read next change.
					Kept->UpdateSpecDefinition(Definition);
				}
				else
				{
					// Idle: a fresh instance is cheaper than reasoning about half-applied edits.
					Revoke(Kept);
					Kept = CreateInstance(Provider, Definition, FocusHit, FocusedComponent.Get());
				}
			}
			if (Kept)
			{
				Granted.Add(Kept);
			}
			continue;
		}

		if (UEGInteraction* Created = CreateInstance(Provider, Definition, FocusHit, FocusedComponent.Get()))
		{
			Granted.Add(Created);
		}
	}

	for (UEGInteraction* Dropped : Previous)
	{
		Revoke(Dropped);
	}
}

void UEGInteractionSystemComponent::RevokeAll()
{
	TArray<TObjectPtr<UEGInteraction>> Previous = MoveTemp(Granted);
	Granted.Reset();
	for (UEGInteraction* Interaction : Previous)
	{
		Revoke(Interaction);
	}
}

void UEGInteractionSystemComponent::Revoke(UEGInteraction* Interaction)
{
	if (!Interaction)
	{
		return;
	}

	PromptProgress.Remove(Interaction->GetSpec().Handle);

	if (Interaction->IsActive() && !Interaction->bCancelOnFocusLost)
	{
		// Lingers in Active until it ends on its own.
		return;
	}

	if (StartingPredictions.Contains(Interaction->GetActivationId()))
	{
		PendingActivations.Remove(Interaction->GetActivationId());
	}
	else if (!bResettingController && Interaction->IsServerPending() && !HasAuthority())
	{
		ServerCancel(Interaction->GetActivationId());
	}

	Interaction->HandleRevoked();
}

// =====================================================================
// Prompts
// =====================================================================

void UEGInteractionSystemComponent::RebuildPrompts()
{
	PromptAccumulator = 0.0f;
	bPromptsDirty = false;

	TArray<FEGInteractionPrompt> NewPrompts;
	NewPrompts.Reserve(Granted.Num());

	for (UEGInteraction* Interaction : Granted)
	{
		if (!Interaction)
		{
			continue;
		}

		FEGInteractionPrompt Prompt = Interaction->GetPresentation();
		if (!Prompt.bVisible)
		{
			continue;
		}

		const FEGInteractionSpec& Spec = Interaction->GetSpec();
		const FEGInteractionDefinition* Definition = Spec.GetBase();
		Prompt.Handle = Spec.Handle;
		Prompt.Id = Spec.Id;
		Prompt.InputTag = Definition ? Definition->InputTag : FGameplayTag();
		Prompt.Priority = Definition ? Definition->Priority : 0;
		Prompt.Target = Interaction->GetTargetActor();
		Prompt.Progress = PromptProgress.FindRef(Spec.Handle);
		NewPrompts.Add(MoveTemp(Prompt));
	}

	NewPrompts.StableSort([](const FEGInteractionPrompt& A, const FEGInteractionPrompt& B) { return A.Priority > B.Priority; });

	bool bChanged = NewPrompts.Num() != Prompts.Num();
	for (int32 Index = 0; !bChanged && Index < NewPrompts.Num(); ++Index)
	{
		bChanged = !NewPrompts[Index].IsSameAs(Prompts[Index]);
	}

	Prompts = MoveTemp(NewPrompts);
	if (bChanged)
	{
		OnPromptsChanged.Broadcast(Prompts);
	}
}

// =====================================================================
// Debug
// =====================================================================

void UEGInteractionSystemComponent::DrawDebugInfo(const FVector& Start, const FVector& End, bool bFocused) const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float Lifetime = FMath::Max(TraceTickInterval, World->GetDeltaSeconds());

	if (bDebugDraw)
	{
		const FColor Color = bFocused ? FColor::Green : FColor::Red;
		DrawDebugLine(World, Start, End, Color, false, Lifetime, 0, 1.0f);
		if (TraceMode == EEGInteractionSystemTraceMode::SphereSweep && TraceRadius > 0.0f)
		{
			DrawDebugSphere(World, End, TraceRadius, 12, Color, false, Lifetime);
		}
	}

	if (!bDebugDrawFocusInfo || !GEngine)
	{
		return;
	}

	const bool bIsServer = HasAuthority();
	FString Text = FString::Printf(TEXT("%s Interaction: %s"), bIsServer ? TEXT("[SERVER]") : TEXT("[CLIENT]"), *GetNameSafe(GetFocusedActor()));
	if (const UPrimitiveComponent* Component = FocusedComponent.Get())
	{
		Text += FString::Printf(TEXT(" / %s"), *Component->GetName());
	}
	if (!IsInteractionAllowed())
	{
		Text += TEXT(" [BLOCKED]");
	}
	for (const FEGInteractionPrompt& Prompt : Prompts)
	{
		Text += FString::Printf(TEXT("\n  [%s] %s%s"), *Prompt.InputTag.ToString(), *Prompt.Text.ToString(), Prompt.bEnabled ? TEXT("") : TEXT(" (disabled)"));
		if (Prompt.Progress > 0.0f)
		{
			Text += FString::Printf(TEXT(" %.0f%%"), Prompt.Progress * 100.0f);
		}
	}

	GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), Lifetime, FColor::White, Text);
#endif // ENABLE_DRAW_DEBUG
}

bool UEGInteractionSystemComponent::IsAwaitingServer(FGameplayTag InputTag) const
{
 for (const auto& Pending : PendingActivations)
 {
  if (Pending.Value && Pending.Value->GetActivationInputTag() == InputTag && !Pending.Value->IsActive()) return true;
 }
 return false;
}

void UEGInteractionSystemComponent::ReportExecutionFailure(int32 ActivationId, const FText& Reason)
{
 if (HasAuthority()) ClientExecutionFailed(ActivationId, Reason);
}

void UEGInteractionSystemComponent::ClientExecutionFailed_Implementation(int32 ActivationId, const FText& Reason)
{
 if (HasAuthority() || PendingActivations.Contains(ActivationId)) OnExecutionFailed.Broadcast(ActivationId, Reason);
}
