// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Listeners/EFBListenerActions.h"

#include "EFBAuthSubsystem.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBFirestoreSubsystem.h"
#include "EFBMessagingSubsystem.h"
#include "EFBRemoteConfigSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Subsystems/EFSubsystems.h"

template <typename TSubsystem>
TSubsystem* UEFBListenerActionBase::GetSubsystem() const
{
	return EF::GetGameInstanceSubsystem<TSubsystem>(WorldContext.Get());
}

void UEFBListenerActionBase::InitListener(UObject* InWorldContext, UObject* InOwner)
{
	WorldContext = InWorldContext;
	OwnerObject = InOwner ? InOwner : InWorldContext;
	bHasExplicitOwner = OwnerObject.IsValid();
	RegisterWithGameInstance(InWorldContext);
}

void UEFBListenerActionBase::Activate()
{
	if (bEnded || bListenerActive)
	{
		return;
	}
	if (bHasExplicitOwner && !OwnerObject.IsValid())
	{
		StopSilently();
		return;
	}

	bListenerActive = true;

	if (bHasExplicitOwner)
	{
		TWeakObjectPtr<UEFBListenerActionBase> WeakSelf(this);
		OwnerWatchTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float)
		{
			UEFBListenerActionBase* Self = WeakSelf.Get();
			if (!Self || Self->bEnded)
			{
				return false;
			}
			if (Self->bHasExplicitOwner && !Self->OwnerObject.IsValid())
			{
				Self->StopSilently();
				return false;
			}
			return true;
		}), 0.1f);
	}

	StartListening();
}

void UEFBListenerActionBase::Cancel()
{
	StopSilently();
	Super::Cancel();
}

void UEFBListenerActionBase::BeginDestroy()
{
	StopSilently(/*bMarkReadyToDestroy=*/false);
	Super::BeginDestroy();
}

void UEFBListenerActionBase::BindHandle(FEFBListenerHandle&& Handle)
{
	if (bEnded)
	{
		Handle.Remove();
		return;
	}
	ListenerHandle = MoveTemp(Handle);
}

bool UEFBListenerActionBase::CanDeliverEvent()
{
	if (bEnded || !bListenerActive)
	{
		return false;
	}
	if (bHasExplicitOwner && !OwnerObject.IsValid())
	{
		StopSilently();
		return false;
	}
	return true;
}

void UEFBListenerActionBase::TerminateWithError(const FEFBError& Error)
{
	if (bEnded)
	{
		return;
	}
	const bool bOwnerAlive = !bHasExplicitOwner || OwnerObject.IsValid();
	StopSilently();
	if (bOwnerAlive)
	{
		OnFailure.Broadcast(Error.ToEFResult(), Error);
	}
}

void UEFBListenerActionBase::StopSilently(bool bMarkReadyToDestroy)
{
	if (bEnded)
	{
		return;
	}
	bEnded = true;
	bListenerActive = false;
	ListenerHandle.Remove();
	if (OwnerWatchTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(OwnerWatchTicker);
		OwnerWatchTicker.Reset();
	}
	if (bMarkReadyToDestroy)
	{
		SetReadyToDestroy();
	}
}

// ─── Firestore Document Listener ───────────────────────────────────────────────

UEFBListenFirestoreDocumentAction* UEFBListenFirestoreDocumentAction::ListenToFirestoreDocument(
	UObject* WorldContextObject, UObject* Owner, const FString& InDocumentPath, FEFBListenOptions InOptions, const FString& InDatabaseId)
{
	UEFBListenFirestoreDocumentAction* Node = NewObject<UEFBListenFirestoreDocumentAction>();
	Node->InitListener(WorldContextObject, Owner);
	Node->DocumentPath = InDocumentPath;
	Node->Options = InOptions;
	Node->DatabaseId = InDatabaseId;
	return Node;
}

void UEFBListenFirestoreDocumentAction::StartListening()
{
	UEFBFirestoreSubsystem* Firestore = GetSubsystem<UEFBFirestoreSubsystem>();
	if (!Firestore)
	{
		TerminateWithError(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("UEFBFirestoreSubsystem unavailable.")));
		return;
	}
	TWeakObjectPtr<UEFBListenFirestoreDocumentAction> WeakThis(this);
	BindHandle(Firestore->ListenToDocument(OwnerObject.Get(), DocumentPath,
		[WeakThis](const FEFBError& Err, const FEFBSnapshot& Snap)
		{
			UEFBListenFirestoreDocumentAction* Self = WeakThis.Get();
			if (!Self || !Self->CanDeliverEvent()) return;
			if (!Err.IsOk())
			{
				Self->TerminateWithError(Err);
				return;
			}
			Self->OnUpdated.Broadcast(Snap);
		}, Options, DatabaseId));
}

// ─── Firestore Query Listener ──────────────────────────────────────────────────

UEFBListenFirestoreQueryAction* UEFBListenFirestoreQueryAction::ListenToFirestoreQuery(
	UObject* WorldContextObject, UObject* Owner, const FEFBFirestoreQuery& InQuery, FEFBListenOptions InOptions, const FString& InDatabaseId)
{
	UEFBListenFirestoreQueryAction* Node = NewObject<UEFBListenFirestoreQueryAction>();
	Node->InitListener(WorldContextObject, Owner);
	Node->Query = InQuery;
	Node->Options = InOptions;
	Node->DatabaseId = InDatabaseId;
	return Node;
}

void UEFBListenFirestoreQueryAction::StartListening()
{
	UEFBFirestoreSubsystem* Firestore = GetSubsystem<UEFBFirestoreSubsystem>();
	if (!Firestore)
	{
		TerminateWithError(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("UEFBFirestoreSubsystem unavailable.")));
		return;
	}
	TWeakObjectPtr<UEFBListenFirestoreQueryAction> WeakThis(this);
	BindHandle(Firestore->ListenToQuery(OwnerObject.Get(), Query,
		[WeakThis](const FEFBError& Err, const FEFBSnapshot& Snap)
		{
			UEFBListenFirestoreQueryAction* Self = WeakThis.Get();
			if (!Self || !Self->CanDeliverEvent()) return;
			if (!Err.IsOk())
			{
				Self->TerminateWithError(Err);
				return;
			}
			Self->OnUpdated.Broadcast(Snap);
		}, Options, DatabaseId));
}

// ─── Realtime Database Path Listener ───────────────────────────────────────────

UEFBListenDatabasePathAction* UEFBListenDatabasePathAction::ListenToDatabasePath(UObject* WorldContextObject, UObject* Owner, const FString& InPath)
{
	UEFBListenDatabasePathAction* Node = NewObject<UEFBListenDatabasePathAction>();
	Node->InitListener(WorldContextObject, Owner);
	Node->Path = InPath;
	return Node;
}

void UEFBListenDatabasePathAction::StartListening()
{
	UEFBDatabaseSubsystem* Database = GetSubsystem<UEFBDatabaseSubsystem>();
	if (!Database)
	{
		TerminateWithError(FEFBError::NotAvailable(EEFBService::Database, TEXT("UEFBDatabaseSubsystem unavailable.")));
		return;
	}
	TWeakObjectPtr<UEFBListenDatabasePathAction> WeakThis(this);
	BindHandle(Database->ListenToPath(OwnerObject.Get(), Path,
		[WeakThis](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
		{
			UEFBListenDatabasePathAction* Self = WeakThis.Get();
			if (!Self || !Self->CanDeliverEvent()) return;
			if (!Err.IsOk())
			{
				Self->TerminateWithError(Err);
				return;
			}
			Self->OnUpdated.Broadcast(Snap);
		}));
}

// ─── Auth State Listener ───────────────────────────────────────────────────────

UEFBListenAuthStateAction* UEFBListenAuthStateAction::ListenToAuthState(UObject* WorldContextObject, UObject* Owner)
{
	UEFBListenAuthStateAction* Node = NewObject<UEFBListenAuthStateAction>();
	Node->InitListener(WorldContextObject, Owner);
	return Node;
}

void UEFBListenAuthStateAction::StartListening()
{
	UEFBAuthSubsystem* Auth = GetSubsystem<UEFBAuthSubsystem>();
	if (!Auth)
	{
		TerminateWithError(FEFBError::NotAvailable(EEFBService::Auth, TEXT("UEFBAuthSubsystem unavailable.")));
		return;
	}
	TWeakObjectPtr<UEFBListenAuthStateAction> WeakThis(this);
	BindHandle(Auth->AddAuthStateListener(OwnerObject.Get(),
		[WeakThis](const FEFBUser& User, bool bSignedIn, EEFBAuthStateReason Reason)
		{
			UEFBListenAuthStateAction* Self = WeakThis.Get();
			if (!Self || !Self->CanDeliverEvent()) return;
			Self->OnUpdated.Broadcast(User, bSignedIn, Reason);
		}));
}

// ─── Messaging Listener ────────────────────────────────────────────────────────

UEFBListenMessagesAction* UEFBListenMessagesAction::ListenToMessages(UObject* WorldContextObject, UObject* Owner)
{
	UEFBListenMessagesAction* Node = NewObject<UEFBListenMessagesAction>();
	Node->InitListener(WorldContextObject, Owner);
	return Node;
}

void UEFBListenMessagesAction::StartListening()
{
	UEFBMessagingSubsystem* Messaging = GetSubsystem<UEFBMessagingSubsystem>();
	if (!Messaging)
	{
		TerminateWithError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("UEFBMessagingSubsystem unavailable.")));
		return;
	}
	TWeakObjectPtr<UEFBListenMessagesAction> WeakThis(this);
	BindHandle(Messaging->AddMessageListener(OwnerObject.Get(),
		[WeakThis](const FEFBRemoteMessage& Msg)
		{
			UEFBListenMessagesAction* Self = WeakThis.Get();
			if (!Self || !Self->CanDeliverEvent()) return;
			Self->OnUpdated.Broadcast(Msg);
		}));
}

UEFBListenRemoteConfigUpdatesAction* UEFBListenRemoteConfigUpdatesAction::ListenToRemoteConfigUpdates(UObject* WorldContextObject, UObject* Owner)
{
	auto* Node = NewObject<UEFBListenRemoteConfigUpdatesAction>();
	Node->InitListener(WorldContextObject, Owner);
	return Node;
}

void UEFBListenRemoteConfigUpdatesAction::StartListening()
{
	auto* Config = GetSubsystem<UEFBRemoteConfigSubsystem>();
	if (!Config)
	{
		TerminateWithError(FEFBError::NotAvailable(EEFBService::RemoteConfig, TEXT("UEFBRemoteConfigSubsystem unavailable.")));
		return;
	}
	TWeakObjectPtr<UEFBListenRemoteConfigUpdatesAction> WeakThis(this);
	BindHandle(Config->ListenForUpdates(OwnerObject.Get(),
		[WeakThis](const FEFBError& Error, const TArray<FString>& Keys)
		{
			auto* Self = WeakThis.Get();
			if (!Self || !Self->CanDeliverEvent()) return;
			if (!Error.IsOk()) Self->TerminateWithError(Error);
			else Self->OnUpdated.Broadcast(Keys);
		}));
}
