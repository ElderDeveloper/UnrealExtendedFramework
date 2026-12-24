// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Core/EFBSubsystemBase.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "EFBAppSubsystem.h"
#include "EFBLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

bool UEFBSubsystemBase::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	// Dedicated servers use ExtendedFirebaseAdmin only, never client subsystems (§4.5, §11.13).
#if UE_SERVER
	return false;
#else
	if (IsRunningDedicatedServer())
	{
		return false;
	}
	if (const UGameInstance* GI = Cast<UGameInstance>(Outer))
	{
		if (GI->IsDedicatedServerInstance())
		{
			return false;
		}
	}
	return true;
#endif
}

void UEFBSubsystemBase::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();
	ServiceCore = MakeShared<FEFBServiceCore>(GetFirebaseService());
}

void UEFBSubsystemBase::Deinitialize()
{
	if (ServiceCore.IsValid())
	{
		ServiceCore->Shutdown();
	}
	Super::Deinitialize();
}

UEFBAppSubsystem* UEFBSubsystemBase::GetAppSubsystem() const
{
	if (const UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UEFBAppSubsystem>();
	}
	return nullptr;
}

bool UEFBSubsystemBase::ValidateGameThread(TFunction<void(const FEFBError&)> OnError) const
{
	FEFBError Err;
	if (ServiceCore.IsValid())
	{
		if (!ServiceCore->CheckGameThread(Err))
		{
			if (OnError)
			{
				ServiceCore->PostToGameThread([OnError = MoveTemp(OnError), Err]() { OnError(Err); });
			}
			return false;
		}
		return true;
	}

	if (!IsInGameThread())
	{
		if (EFBLog::IsDevFeaturesAllowed())
		{
			ensureMsgf(false, TEXT("UnrealExtendedFirebase calls must be made on the game thread."));
		}
		const FEFBError ThreadErr = FEFBError::InvalidArgument(GetFirebaseService(), TEXT("Firebase API calls must be made on the game thread."));
		if (OnError)
		{
			AsyncTask(ENamedThreads::GameThread, [OnError = MoveTemp(OnError), ThreadErr]() { OnError(ThreadErr); });
		}
		return false;
	}
	return true;
}

void UEFBSubsystemBase::DeferError(const FEFBError& Error, TFunction<void(const FEFBError&)> OnComplete) const
{
	if (!OnComplete)
	{
		return;
	}
	const FEFBError CancelledErr = FEFBError::Cancelled(GetFirebaseService());
	TSharedRef<TFunction<void(const FEFBError&)>> SharedCb = MakeShared<TFunction<void(const FEFBError&)>>(MoveTemp(OnComplete));

	if (ServiceCore.IsValid())
	{
		// DeferToNextTick handles both alive and post-shutdown states without invoking synchronously (§11.1).
		ServiceCore->DeferToNextTick(
			[SharedCb, Error]() { if (*SharedCb) (*SharedCb)(Error); },
			[SharedCb, CancelledErr]() { if (*SharedCb) (*SharedCb)(CancelledErr); });
	}
	else
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([SharedCb, CancelledErr](float)
		{
			if (*SharedCb) (*SharedCb)(CancelledErr);
			return false;
		}), 0.f);
	}
}
