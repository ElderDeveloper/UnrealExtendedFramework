// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGPlacementInputBinder.h"

#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementTags.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionComponent.h"

namespace EGPlacementInputPrivate
{
	UEnhancedInputLocalPlayerSubsystem* GetInputSubsystem(const APlayerController* Player)
	{
		const ULocalPlayer* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
		return LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	}
}

bool UEGPlacementInputBinder::Bind(UEGPlacementSessionComponent* Session, APlayerController* Player)
{
	Unbind();
	UEnhancedInputComponent* Input = Player ? Cast<UEnhancedInputComponent>(Player->InputComponent) : nullptr;
	if (!IsValid(Session) || !IsValid(Input))
	{
		UE_LOG(LogEGPlacement, Warning, TEXT("Placement input binder: %s."), !Session ? TEXT("no session") : TEXT("the player has no Enhanced Input component"));
		return false;
	}
	BoundSession = Session;
	BoundInput = Input;

	auto Add = [this, Input](const UInputAction* Action, ETriggerEvent Event, void (UEGPlacementInputBinder::*Handler)(const FInputActionInstance&))
	{
		if (Action)
		{
			Handles.Add(Input->BindAction(Action, Event, this, Handler).GetHandle());
		}
	};
	Add(ConfirmAction, ETriggerEvent::Started, &UEGPlacementInputBinder::HandleConfirm);
	Add(CancelAction, ETriggerEvent::Started, &UEGPlacementInputBinder::HandleCancel);
	Add(RotateAction, ETriggerEvent::Triggered, &UEGPlacementInputBinder::HandleRotate);
	Add(AdjustDistanceAction, ETriggerEvent::Triggered, &UEGPlacementInputBinder::HandleAdjustDistance);
	Add(FreePositionAction, ETriggerEvent::Started, &UEGPlacementInputBinder::HandleFreePosition);
	Add(FreePositionAction, ETriggerEvent::Completed, &UEGPlacementInputBinder::HandleFreePositionReleased);
	Add(FreePositionAction, ETriggerEvent::Canceled, &UEGPlacementInputBinder::HandleFreePositionReleased);
	Add(FreeRotationAction, ETriggerEvent::Started, &UEGPlacementInputBinder::HandleFreeRotation);
	Add(FreeRotationAction, ETriggerEvent::Completed, &UEGPlacementInputBinder::HandleFreeRotationReleased);
	Add(FreeRotationAction, ETriggerEvent::Canceled, &UEGPlacementInputBinder::HandleFreeRotationReleased);

	// Public session-ended events are intentionally suppressed during world cleanup.
	Session->OnInternalStateChanged.AddWeakLambda(this, [this](EEGPlacementSessionState State, bool bSilent)
	{
		if (State == EEGPlacementSessionState::Idle && (bSilent || bUnbindWhenSessionEnds))
		{
			Unbind();
		}
	});
	OwnedMapping.AddIfMissing(EGPlacementInputPrivate::GetInputSubsystem(Player), MappingContext, Priority);
	return IsBound();
}

void UEGPlacementInputBinder::Unbind()
{
	if (UEnhancedInputComponent* Input = BoundInput.Get())
	{
		for (const uint32 Handle : Handles)
		{
			Input->RemoveBindingByHandle(Handle);
		}
	}
	Handles.Reset();
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->OnInternalStateChanged.RemoveAll(this);
		Session->ClearModifiers();
	}
	BoundSession.Reset();
	BoundInput.Reset();
	OwnedMapping.Remove();
}

void UEGPlacementInputBinder::BeginDestroy()
{
	Unbind();
	Super::BeginDestroy();
}

void UEGPlacementInputBinder::HandleConfirm(const FInputActionInstance& Instance)
{
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->Confirm();
	}
}

void UEGPlacementInputBinder::HandleCancel(const FInputActionInstance& Instance)
{
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->Cancel();
	}
}

void UEGPlacementInputBinder::HandleRotate(const FInputActionInstance& Instance)
{
	const float Value = Instance.GetValue().Get<float>();
	if (UEGPlacementSessionComponent* Session = BoundSession.Get(); Session && !FMath::IsNearlyZero(Value))
	{
		Session->Rotate(FMath::Sign(Value));
	}
}

void UEGPlacementInputBinder::HandleAdjustDistance(const FInputActionInstance& Instance)
{
	const float Value = Instance.GetValue().Get<float>();
	if (UEGPlacementSessionComponent* Session = BoundSession.Get(); Session && !FMath::IsNearlyZero(Value))
	{
		Session->AdjustDistance(Value);
	}
}

void UEGPlacementInputBinder::HandleFreePosition(const FInputActionInstance& Instance)
{
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->SetFreePosition(true);
	}
}

void UEGPlacementInputBinder::HandleFreePositionReleased(const FInputActionInstance& Instance)
{
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->SetFreePosition(false);
	}
}

void UEGPlacementInputBinder::HandleFreeRotation(const FInputActionInstance& Instance)
{
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->SetFreeRotation(true);
	}
}

void UEGPlacementInputBinder::HandleFreeRotationReleased(const FInputActionInstance& Instance)
{
	if (UEGPlacementSessionComponent* Session = BoundSession.Get())
	{
		Session->SetFreeRotation(false);
	}
}
