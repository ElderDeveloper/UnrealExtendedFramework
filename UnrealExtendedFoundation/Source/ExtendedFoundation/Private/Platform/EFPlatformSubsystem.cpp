// Copyright Moon Punch Games. All Rights Reserved.

#include "Platform/EFPlatformSubsystem.h"

#include "Assets/EFAssetLoading.h"
#include "Async/Async.h"
#include "CoreGlobals.h"
#include "Engine/GameInstance.h"
#include "ExtendedFoundationModule.h"
#include "HAL/FileManager.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Platform/EFLocalPlatformProvider.h"
#include "Platform/EFPlatformAsyncActions.h"
#include "Platform/EFPlatformCallbacks.h"
#include "Platform/EFPlatformCatalog.h"
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformWriteControl.h"
#include "Platform/EFPlatformWrites.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"

namespace EFPlatformPrivate
{
	const TCHAR* const Source = TEXT("Platform");
	constexpr int32 MaxLeaderboardEntries = 100;

	template<typename T>
	void SendOnBus(UEFPlatformSubsystem& Platform, FGameplayTag Channel, const T& Payload)
	{
		if (!UEFPlatformSettings::Get()->bBroadcastMessages) return;
		if (auto* Messages = UEFMessageSubsystem::Get(&Platform))
			Messages->PublishFrom(&Platform, Channel, Payload);
	}

	// Some providers copy their completion before handing it to an SDK. All copies share a
	// single game-thread settlement, including when the provider answers from a worker.
	UEFPlatformSubsystem::FOnResult OnceOnGameThread(UEFPlatformSubsystem::FOnResult Callback)
	{
		using FResultCallback = UEFPlatformSubsystem::FOnResult;
		const auto Pending = MakeShared<FResultCallback, ESPMode::ThreadSafe>(MoveTemp(Callback));
		auto Settle = [Pending](const FEFResult& Result)
		{
			if (!*Pending) return;
			FResultCallback Call = MoveTemp(*Pending);
			*Pending = nullptr;
			Call(Result);
		};
		return [Settle](const FEFResult& Result)
		{
			if (IsInGameThread()) Settle(Result);
			else AsyncTask(ENamedThreads::GameThread, [Settle, Result]() { Settle(Result); });
		};
	}

	const TCHAR* const LockExtension = TEXT(".lock");

	/** The store may have got the write, or not: the connection broke, or the answer never came. */
	bool IsOutcomeUnknown(const FEFResult& Result)
	{
		return Result.IsTimedOut() || Result.IsCancelled() || Result.HasCode(TEXT("DeadlineExceeded"))
			|| Result.HasCode(TEXT("ConnectionFailure")) || Result.HasCode(TEXT("Unavailable"))
			|| Result.HttpStatus == 408 || Result.HttpStatus >= 500;
	}

	/**
	 * The properties meant for Provider. "Discord:large_image" is for Discord alone, which gets it as
	 * "large_image". A key without a provider's name is for the stores, not for a companion.
	 */
	TMap<FString, FString> PropertiesFor(const UEFPlatformProviderSubsystem& Provider, const TMap<FString, FString>& Properties)
	{
		const FString Name = Provider.GetProviderName().ToString();
		TMap<FString, FString> General;
		TMap<FString, FString> Own;
		for (const TPair<FString, FString>& Property : Properties)
		{
			FString Owner;
			FString Key;
			if (!Property.Key.Split(TEXT(":"), &Owner, &Key))
			{
				General.Add(Property.Key, Property.Value);
			}
			else if (Owner.Equals(Name, ESearchCase::IgnoreCase))
			{
				Own.Add(Key, Property.Value);
			}
		}
		if (Provider.IsCompanion())
		{
			return Own;
		}
		General.Append(Own);  // the key that names the provider wins
		return General;
	}
}

using EFPlatformPrivate::Deferred;

UEFPlatformSubsystem* UEFPlatformSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFPlatformSubsystem>(WorldContextObject);
}

void UEFPlatformSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	bClosed = false;
	// Providers register during initialization, before a world necessarily exists.
	Collection.InitializeDependency<UEFMessageSubsystem>();

	// GetCatalog runs when a game first unlocks or submits something; have the catalog ready by then.
	const TSoftObjectPtr<UEFPlatformCatalog>& ConfiguredCatalog = UEFPlatformSettings::Get()->Catalog;
	if (!ConfiguredCatalog.IsNull() && !ConfiguredCatalog.Get())
	{
		CatalogPreloadHandle = EFAssets::Preload({ ConfiguredCatalog.ToSoftObjectPath() });
	}

	TWeakObjectPtr<UEFPlatformSubsystem> WeakThis(this);
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Platform"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UEFPlatformSubsystem* This = WeakThis.Get();
		if (!This)
		{
			Status.State = EEFServiceState::Unavailable;
			return Status;
		}

		This->DescribeWrites(Status.Details);
		const TArray<UEFPlatformProviderSubsystem*> Registered = This->GetProviders();
		if (Registered.Num() == 0)
		{
			Status.State = EEFServiceState::NotConfigured;
			Status.Summary = TEXT("no provider registered (enable a store plugin, or bEnableLocalProvider)");
			return Status;
		}

		TArray<FString> Routes;
		int32 Served = 0;
		for (const EEFPlatformFeature Feature : EFPlatform::AllFeatures())
		{
			const UEFPlatformProviderSubsystem* Provider = This->GetProvider(Feature);
			Served += Provider ? 1 : 0;
			FString Route = Provider ? Provider->GetProviderName().ToString() : FString(TEXT("none"));
			for (const UEFPlatformProviderSubsystem* Extra : This->GetExtraProviders(Feature))
			{
				Route += TEXT(" + ") + Extra->GetProviderName().ToString();
			}
			Routes.Add(FString::Printf(TEXT("%s: %s"), EFPlatform::FeatureToString(Feature), *Route));
		}
		Status.State = Served > 0 ? EEFServiceState::Ready : EEFServiceState::Starting;
		Status.Summary = FString::Join(Routes, TEXT(", "));

		for (const UEFPlatformProviderSubsystem* Provider : Registered)
		{
			TArray<FString> Available;
			for (const EEFPlatformFeature Feature : EFPlatform::AllFeatures())
			{
				if (Provider->IsFeatureAvailable(Feature))
				{
					Available.Add(EFPlatform::FeatureToString(Feature));
				}
			}
			Status.Details.Add(Provider->GetProviderName().ToString(), FString::Printf(TEXT("%s, %s"),
				Available.Num() ? *FString::Join(Available, TEXT(", ")) : TEXT("nothing available now"),
				Provider->GetLocalUser().bSignedIn ? TEXT("signed in") : TEXT("not signed in")));
		}
		if (This->GetQueuedWriteCount() > 0)
		{
			Status.State = EEFServiceState::Degraded;
			Status.Details.Add(TEXT("Queued writes"), LexToString(This->GetQueuedWriteCount()));
		}
		return Status;
	});

	QueueFile = FindQueueFile();
	if (!QueueFile.IsEmpty())
	{
		// Two copies of the game, or two players of one play-in-editor session, would both send what waits in the file.
		// It belongs to the first, which keeps this open as long as it runs.
		QueueLock.Reset(IFileManager::Get().CreateFileWriter(*(QueueFile + EFPlatformPrivate::LockExtension), FILEWRITE_Silent));
		if (!QueueLock) QueueFile.Reset();
	}
	if (!QueueFile.IsEmpty())
	{
		// A phone may end an app that is in the background, and a forced exit comes without Deinitialize.
		BackgroundHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(this, &UEFPlatformSubsystem::HandleAppLeaving);
		TerminateHandle = FCoreDelegates::GetApplicationWillTerminateDelegate().AddUObject(this, &UEFPlatformSubsystem::HandleAppLeaving);
		RestoreQueuedWrites();
	}
}

void UEFPlatformSubsystem::Deinitialize()
{
	bClosed = true;
	ActiveOverlays.Reset();
	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;

	if (QueueTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(QueueTickerHandle);
		QueueTickerHandle.Reset();
	}
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(BackgroundHandle);
	BackgroundHandle.Reset();
	FCoreDelegates::GetApplicationWillTerminateDelegate().Remove(TerminateHandle);
	TerminateHandle.Reset();

	// Callers may be tearing down too; answer them, with a clear Cancelled. A caller whose write is kept must not
	// take that for a reason to repeat it, so it hears another code.
	const bool bSaved = SaveQueuedWrites();
	PresenceDue.Reset();
	TArray<FQueuedWrite> Pending = MoveTemp(QueuedWrites);
	QueuedWrites.Reset();
	for (FQueuedWrite& Write : Pending)
	{
		if (Write.OnDone)
		{
			Write.OnDone(bSaved && CanKeep(Write)
				? FEFResult::Failure(EFPlatformPrivate::Source, EFPlatformResultCodes::KeptForNextSession, TEXT("The game shut down. The write is sent in a later session."))
				: FEFResult::Cancelled(EFPlatformPrivate::Source));
		}
	}

	Unconfirmed.Reset();
	if (QueueLock)
	{
		QueueLock.Reset();
		IFileManager::Get().Delete(*(QueueFile + EFPlatformPrivate::LockExtension), false, true, true);
		QueueFile.Reset();
	}
	Providers.Reset();
	PendingWrites.Reset();
	WriteCounters.Reset();
	OnProvidersChanged.Clear();
	CatalogPreloadHandle.Reset();
	Super::Deinitialize();
}

// Providers

void UEFPlatformSubsystem::RegisterProvider(UEFPlatformProviderSubsystem* Provider)
{
	if (bClosed || !IsValid(Provider) || Provider->GetGameInstance() != GetGameInstance()) return;
	const FName Name = Provider->GetProviderName();
	if (Name.IsNone()) return;
	Providers.RemoveAll([](const TWeakObjectPtr<UEFPlatformProviderSubsystem>& Existing) { return !Existing.IsValid(); });
	if (const auto* Existing = FindProvider(Name))
	{
		if (Existing == Provider) return;
		UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: two providers are named %s; %s is ignored."),
			*Name.ToString(), *Provider->GetClass()->GetName());
		return;
	}

	Providers.Add(Provider);
	UE_LOG(LogExtendedFoundation, Log, TEXT("Platform: provider %s registered."), *Name.ToString());
	EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::ProvidersChanged, FEFPlatformProviderMessage{ Name, true });
	OnProvidersChanged.Broadcast();

	// Providers often become available a moment after they register (SDK start, sign-in).
	if (!bClosed && QueuedWrites.Num() > 0) EnsureQueueTicker();
}

void UEFPlatformSubsystem::UnregisterProvider(UEFPlatformProviderSubsystem* Provider)
{
	if (!Provider || bClosed) return;
	const FName Name = Provider->GetProviderName();
	if (FindProvider(Name) != Provider) return;
	Providers.RemoveAll([Provider](const TWeakObjectPtr<UEFPlatformProviderSubsystem>& Existing)
	{
		return !Existing.IsValid() || Existing.Get() == Provider;
	});
	// A store can register again with exactly the same name, object and account.
	for (auto& Pair : PendingWrites)
		if (Pair.Value.Provider == Name) Pair.Value.bMayAnnounce = false;
	EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::ProvidersChanged, FEFPlatformProviderMessage{ Name, false });
	OnProvidersChanged.Broadcast();
}

void UEFPlatformSubsystem::NotifyMatchFound(FName Provider)
{
	// Only the provider can distinguish another poll of the same ticket from a new match.
	if (!IsInGameThread() || bClosed || Provider.IsNone()) return;
	EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::MatchFound, FEFPlatformMatchFoundMessage{ Provider });
}

void UEFPlatformSubsystem::NotifyOverlayChanged(FName Provider, bool bActive)
{
	// Standalone store UI can be present without a write provider.
	if (!IsInGameThread() || bClosed || Provider.IsNone() || ActiveOverlays.Contains(Provider) == bActive) return;
	if (bActive) ActiveOverlays.Add(Provider);
	else ActiveOverlays.Remove(Provider);
	EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::OverlayChanged, FEFPlatformOverlayMessage{ Provider, bActive });
}

TArray<UEFPlatformProviderSubsystem*> UEFPlatformSubsystem::GetProviders() const
{
	TArray<UEFPlatformProviderSubsystem*> Registered;
	for (const TWeakObjectPtr<UEFPlatformProviderSubsystem>& Weak : Providers)
	{
		if (UEFPlatformProviderSubsystem* Provider = Weak.Get())
		{
			Registered.Add(Provider);
		}
	}

	TArray<UEFPlatformProviderSubsystem*> Ordered;
	for (const FName& Name : UEFPlatformSettings::Get()->ProviderOrder)
	{
		for (UEFPlatformProviderSubsystem* Provider : Registered)
		{
			if (Provider->GetProviderName() == Name)
			{
				Ordered.AddUnique(Provider);
			}
		}
	}
	for (UEFPlatformProviderSubsystem* Provider : Registered)
	{
		Ordered.AddUnique(Provider);
	}
	return Ordered;
}

UEFPlatformProviderSubsystem* UEFPlatformSubsystem::FindProvider(FName ProviderName) const
{
	for (const TWeakObjectPtr<UEFPlatformProviderSubsystem>& Weak : Providers)
	{
		UEFPlatformProviderSubsystem* Provider = Weak.Get();
		if (Provider && Provider->GetProviderName() == ProviderName)
		{
			return Provider;
		}
	}
	return nullptr;
}

UEFPlatformProviderSubsystem* UEFPlatformSubsystem::GetProvider(EEFPlatformFeature Feature) const
{
	if (const FName* Preferred = UEFPlatformSettings::Get()->FeatureProviders.Find(Feature))
	{
		UEFPlatformProviderSubsystem* Provider = FindProvider(*Preferred);
		if (Provider && Provider->IsFeatureAvailable(Feature))
		{
			return Provider;
		}
	}

	const TArray<UEFPlatformProviderSubsystem*> Ordered = GetProviders();

	// A store that supports the feature but is not ready yet (SDK starting, user not signed in) must
	// not lose writes to the Local provider; they wait in the queue instead. In the editor that store
	// is often simply not running, so Local may stand in (bLocalFallbackInEditor).
	const bool bEditorFallback = GIsEditor && UEFPlatformSettings::Get()->bLocalFallbackInEditor;
	const bool bStoreSupportsFeature = Ordered.ContainsByPredicate([Feature](const UEFPlatformProviderSubsystem* Provider)
	{
		return !Provider->IsFallbackProvider() && !Provider->IsCompanion() && Provider->SupportsFeature(Feature);
	});

	UEFPlatformProviderSubsystem* Companion = nullptr;
	for (UEFPlatformProviderSubsystem* Provider : Ordered)
	{
		if ((Provider->IsFallbackProvider() && bStoreSupportsFeature && !bEditorFallback) || !Provider->IsFeatureAvailable(Feature))
		{
			continue;
		}
		if (!Provider->IsCompanion())
		{
			return Provider;
		}
		Companion = Companion ? Companion : Provider;
	}

	// A companion stands in only where there is no store for the feature, not while one is still starting.
	return bStoreSupportsFeature ? nullptr : Companion;
}

TArray<UEFPlatformProviderSubsystem*> UEFPlatformSubsystem::GetExtraProviders(EEFPlatformFeature Feature) const
{
	TArray<UEFPlatformProviderSubsystem*> Extras;
	if (Feature == EEFPlatformFeature::CloudStorage || Feature == EEFPlatformFeature::Lobbies)
	{
		return Extras;  // the same file in two clouds would drift apart, and a player is in one lobby
	}

	const UEFPlatformSettings* Settings = UEFPlatformSettings::Get();
	auto IsListed = [Settings, Feature](const UEFPlatformProviderSubsystem* Provider)
	{
		return Settings->AlsoSendTo.ContainsByPredicate([Provider, Feature](const FEFPlatformExtraProvider& Entry)
		{
			return Entry.Feature == Feature && Entry.Provider == Provider->GetProviderName();
		});
	};

	// When a listed provider stands in for the store that usually serves the feature, because that one is not
	// ready yet, the usual one still has to get the write.
	const TArray<UEFPlatformProviderSubsystem*> Ordered = GetProviders();
	const UEFPlatformProviderSubsystem* Usual = nullptr;
	if (Ordered.ContainsByPredicate(IsListed))
	{
		const FName* Preferred = Settings->FeatureProviders.Find(Feature);
		Usual = Preferred ? FindProvider(*Preferred) : nullptr;
		for (const UEFPlatformProviderSubsystem* Provider : Ordered)
		{
			if (!Usual && !Provider->IsFallbackProvider() && !Provider->IsCompanion() && !IsListed(Provider) && Provider->SupportsFeature(Feature))
			{
				Usual = Provider;
			}
		}
	}

	const UEFPlatformProviderSubsystem* Serving = GetProvider(Feature);
	for (UEFPlatformProviderSubsystem* Provider : Ordered)
	{
		if (Provider != Serving && (Provider->IsCompanion() || Provider == Usual || IsListed(Provider)) && Provider->SupportsFeature(Feature))
		{
			Extras.Add(Provider);
		}
	}
	return Extras;
}

FName UEFPlatformSubsystem::GetProviderName(EEFPlatformFeature Feature) const
{
	const UEFPlatformProviderSubsystem* Provider = GetProvider(Feature);
	return Provider ? Provider->GetProviderName() : NAME_None;
}

FEFPlatformUser UEFPlatformSubsystem::GetLocalUser() const
{
	TOptional<FEFPlatformUser> First;
	for (const UEFPlatformProviderSubsystem* Provider : GetProviders())
	{
		if (Provider->IsCompanion())
		{
			continue;  // a Discord account says nothing about the player's store account
		}
		const FEFPlatformUser User = Provider->GetLocalUser();
		if (User.bSignedIn)
		{
			return User;
		}
		if (!First.IsSet())
		{
			First = User;
		}
	}
	return First.Get(FEFPlatformUser());
}

// Helpers

void UEFPlatformSubsystem::AnswerLater(FOnResult OnDone, const FEFResult& Result)
{
	Deferred<const FEFResult&>(MoveTemp(OnDone), MakeShared<bool>(false))(Result);
}

FEFResult UEFPlatformSubsystem::NoProvider(EEFPlatformFeature Feature) const
{
	TArray<FString> Names;
	for (const UEFPlatformProviderSubsystem* Provider : GetProviders())
	{
		Names.Add(Provider->GetProviderName().ToString());
	}
	return FEFResult::NotAvailable(EFPlatformPrivate::Source, FString::Printf(TEXT("no provider can serve %s now (registered: %s)"),
		EFPlatform::FeatureToString(Feature), Names.Num() ? *FString::Join(Names, TEXT(", ")) : TEXT("none")));
}

UEFPlatformSubsystem::FOnResult UEFPlatformSubsystem::TrackWrite(uint64 Id, FName Name, FOnResult Done)
{
	return [Weak = TWeakObjectPtr<UEFPlatformSubsystem>(this), Id, Name, Done = MoveTemp(Done)](const FEFResult& Result)
	{
		if (UEFPlatformSubsystem* Self = Weak.Get(); Self && !Self->bClosed)
		{
			FDispatchedWrite Sent;
			FWriteCounters& Counts = Self->WriteCounters.FindOrAdd(Name);
			if (!Self->PendingWrites.RemoveAndCopyValue(Id, Sent))
			{
				// Cancellation already recorded the unknown outcome.
				++Counts.Late;
			}
			else if (Sent.Control && !Sent.Control->CanDispatch())
			{
				++Counts.Unknown;
				++Counts.Late;
			}
			else if (EFPlatformPrivate::IsOutcomeUnknown(Result))
			{
				++Counts.Unknown;
			}
		}
		if (Done) Done(Result);
	};
}

void UEFPlatformSubsystem::MarkAbandoned(const TSharedPtr<FEFPlatformWriteControl>& Control)
{
	for (auto It = PendingWrites.CreateIterator(); It; ++It)
	{
		if (It.Value().Control == Control)
		{
			++WriteCounters.FindOrAdd(It.Value().Provider).Unknown;
			It.RemoveCurrent();
		}
	}
}

void UEFPlatformSubsystem::RecordCancellation(FName ProviderName)
{
	++WriteCounters.FindOrAdd(ProviderName).Cancelled;
}

bool UEFPlatformSubsystem::SkipCancelled(const FQueuedWrite& Write)
{
	// A synchronous observer can tear down the game while a batch is detached
	// from QueuedWrites. Do not put remaining writes or mirrors back on its ticker.
	if (bClosed)
	{
		if (Write.OnDone) AnswerLater(Write.OnDone, FEFResult::Cancelled(EFPlatformPrivate::Source));
		return true;
	}
	if (Write.Control && !Write.Control->CanDispatch())
	{
		RecordCancellation(Write.ProviderName);
		return true;
	}
	return false;
}

void UEFPlatformSubsystem::DescribeWrites(TMap<FString, FString>& Details) const
{
	// Take a snapshot on demand. No account, stat, score or other request data in the report.
	const double Now = FPlatformTime::Seconds();
	TMap<FName, FWriteCounters> Snapshot = WriteCounters;
	auto Count = [&Snapshot, Now](FName Provider, double Started)
	{
		FWriteCounters& Totals = Snapshot.FindOrAdd(Provider);
		++Totals.Pending;
		Totals.OldestSeconds = FMath::Max(Totals.OldestSeconds, Now - Started);
	};
	for (const FQueuedWrite& Write : QueuedWrites) Count(Write.ProviderName, Write.Started);
	for (const auto& Pair : PendingWrites) Count(Pair.Value.Provider, Pair.Value.Started);
	for (const auto& Pair : Snapshot)
	{
		const FWriteCounters& Totals = Pair.Value;
		const FString Name = Pair.Key.IsNone() ? FString(TEXT("Unassigned")) : Pair.Key.ToString();
		Details.Add(TEXT("Writes / ") + Name, FString::Printf(
			TEXT("pending %d, oldest %.1fs, cancelled before dispatch %d, unknown after dispatch %d, late replies %d"),
			Totals.Pending, Totals.OldestSeconds, Totals.Cancelled, Totals.Unknown, Totals.Late));
	}
}

void UEFPlatformSubsystem::RouteWrite(const FEFPlatformWrite& What, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner)
{
	const EEFPlatformFeature Feature = What.GetFeature();
	if (QueuedWrites.ContainsByPredicate([Feature](const FQueuedWrite& Queued) { return Queued.Feature == Feature; }))
	{
		// A provider became available before the queue's next retry. Send the older writes first, so a
		// queued stat Set cannot land after this newer one and overwrite it.
		FlushQueuedWrites();
	}

	FQueuedWrite Write;
	Write.What = MakeShared<FEFPlatformWrite>(What);
	Write.Started = FPlatformTime::Seconds();
	Write.Feature = Feature;
	if (Owner) Write.Control = Owner->WriteControl;
	Write.Description = What.Describe();

	TArray<FQueuedWrite> Copies;
	for (const UEFPlatformProviderSubsystem* Extra : GetExtraProviders(Feature))
	{
		if (!Write.SentTo.IsValid())
		{
			Write.SentTo = MakeShared<TSet<FName>>();
		}
		FQueuedWrite& Copy = Copies.Add_GetRef(Write);
		Copy.bExtra = true;
		Copy.ProviderName = Extra->GetProviderName();
	}

	Write.OnDone = MoveTemp(OnDone);
	SendOrQueue(MoveTemp(Write));
	for (FQueuedWrite& Copy : Copies)
	{
		SendOrQueue(MoveTemp(Copy));
	}
}

UEFPlatformProviderSubsystem* UEFPlatformSubsystem::FindTarget(const FQueuedWrite& Write) const
{
	// Pre-login writes use the usual feature routing. Never move an account-bound
	// write to another store, even if it happens to report the same user id.
	if (Write.ProviderName.IsNone())
	{
		return GetProvider(Write.Feature);
	}
	UEFPlatformProviderSubsystem* Provider = FindProvider(Write.ProviderName);
	return Provider && Provider->IsFeatureAvailable(Write.Feature) ? Provider : nullptr;
}

bool UEFPlatformSubsystem::IsReady(const FQueuedWrite& Write) const
{
	const UEFPlatformProviderSubsystem* Provider = FindTarget(Write);
	if (!Provider || Write.UserId.IsEmpty())
	{
		return Provider != nullptr;
	}
	const FEFPlatformUser User = Provider->GetLocalUser();
	if (!User.bSignedIn || User.UserId.IsEmpty())
	{
		return false;
	}
	// With another player signed in, a write of this session is cancelled and its caller told. One from an earlier
	// session has no caller: it waits until its own player is back.
	return !Write.bRestored || User.UserId.Equals(Write.UserId, ESearchCase::CaseSensitive);
}

void UEFPlatformSubsystem::SendNow(UEFPlatformProviderSubsystem& Provider, FQueuedWrite&& Write)
{
	// Recheck after resolving the provider. A prior callback may have cancelled
	// this write while it was detached from the queue for dispatch.
	if (SkipCancelled(Write)) return;
	const FName Name = Provider.GetProviderName();
	if (Write.SentTo.IsValid())
	{
		bool bHasIt = false;
		Write.SentTo->Add(Name, &bHasIt);
		if (bHasIt)
		{
			// Twice would count a stat twice.
			AnswerLater(MoveTemp(Write.OnDone), FEFResult::Success(Name));
			return;
		}
	}

	const uint64 Id = ++NextWriteId;
	FOnResult Done = MoveTemp(Write.OnDone);
	if (Write.bExtra && !Write.bRestored)
	{
		Done = [Description = Write.Description, Name](const FEFResult& Result)
		{
			if (!Result.IsSuccess() && !Result.IsCancelled())
			{
				UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: %s went to %s as well, which answered: %s"), *Description, *Name.ToString(), *Result.ToString());
			}
		};
	}
	const auto Account = Write.bExtra ? FEFPlatformUser() : Provider.GetLocalUser();
	PendingWrites.Add(Id, FDispatchedWrite{ Name, Write.Started, Write.Control, Account.UserId });
	Done = TrackWrite(Id, Name, MoveTemp(Done));
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	auto Finish = Deferred<const FEFResult&>(MoveTemp(Done), bReturned);
	// Mirrors have no authority to announce the result of this operation.
	if (!Write.bExtra)
	{
		Finish = [Weak = TWeakObjectPtr<UEFPlatformSubsystem>(this), Store = TWeakObjectPtr<UEFPlatformProviderSubsystem>(&Provider),
			Name, Id, bSignedIn = Account.bSignedIn,
			What = Write.What, Complete = MoveTemp(Finish)](const FEFResult& Result)
		{
			auto* Self = Weak.Get();
			const auto* Source = Store.Get();
			// A late result still belongs to the caller. It is no longer a game event after
			// cancellation, provider replacement (even the same object) or an account switch.
			if (Result.IsSuccess() && Self && Source && !Self->bClosed && Self->FindProvider(Name) == Source)
			{
				const auto Current = Source->GetLocalUser();
				const FDispatchedWrite* Sent = Self->PendingWrites.Find(Id);
				if (Sent && Sent->bMayAnnounce && (!Sent->Control || Sent->Control->CanDispatch()) &&
					Current.bSignedIn == bSignedIn && Current.UserId.Equals(Sent->UserId, ESearchCase::CaseSensitive))
					Self->Announce(*What, Name);
			}
			Complete(Result);
		};
	}
	if (Write.bRestored)
	{
		Finish = FollowRestoredWrite(Id, Provider, Write, MoveTemp(Finish));
	}
	CallProvider(Provider, *Write.What, EFPlatformPrivate::OnceOnGameThread(MoveTemp(Finish)));
	*bReturned = true;
}

void UEFPlatformSubsystem::CallProvider(UEFPlatformProviderSubsystem& Provider, const FEFPlatformWrite& What, FOnResult Done) const
{
	const FName ProviderName = Provider.GetProviderName();
	switch (What.Kind)
	{
	case FEFPlatformWrite::EKind::Unlock:
		Provider.UnlockAchievement(ToProviderId(EEFPlatformCatalogKind::Achievement, What.Id, ProviderName), MoveTemp(Done));
		break;
	case FEFPlatformWrite::EKind::Progress:
		Provider.SetAchievementProgress(ToProviderId(EEFPlatformCatalogKind::Achievement, What.Id, ProviderName), What.Progress, MoveTemp(Done));
		break;
	case FEFPlatformWrite::EKind::Stats:
	{
		TArray<FEFStatUpdate> Mapped = What.Stats;
		for (FEFStatUpdate& Update : Mapped)
		{
			Update.ProviderId = ToProviderId(EEFPlatformCatalogKind::Stat, Update.Id, ProviderName);
		}
		Provider.UpdateStats(Mapped, MoveTemp(Done));
		break;
	}
	case FEFPlatformWrite::EKind::Score:
		Provider.SubmitScore(ToProviderId(EEFPlatformCatalogKind::Leaderboard, What.Id, ProviderName), What.Score, MoveTemp(Done));
		break;
	}
}

void UEFPlatformSubsystem::Announce(const FEFPlatformWrite& What, FName ProviderName)
{
	switch (What.Kind)
	{
	case FEFPlatformWrite::EKind::Unlock:
		BroadcastAchievementUnlocked(What.Id, ProviderName);
		break;
	case FEFPlatformWrite::EKind::Progress:
		if (What.Progress >= 1.f) BroadcastAchievementUnlocked(What.Id, ProviderName);
		else EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::AchievementProgressSubmitted,
			FEFAchievementProgressMessage{ ProviderName, What.Id, What.Progress });
		break;
	case FEFPlatformWrite::EKind::Stats:
	{
		TArray<FName> StatIds;
		StatIds.Reserve(What.Stats.Num());
		for (const FEFStatUpdate& Update : What.Stats) StatIds.Add(Update.Id);
		EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::StatsSubmitted, FEFStatsSubmittedMessage{ ProviderName, StatIds });
		break;
	}
	case FEFPlatformWrite::EKind::Score:
		EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::ScoreSubmitted,
			FEFScoreSubmittedMessage{ What.Id, What.Score, ProviderName });
		break;
	}
}

void UEFPlatformSubsystem::SendOrQueue(FQueuedWrite&& Write)
{
	if (SkipCancelled(Write)) return;
	if (UEFPlatformProviderSubsystem* Provider = FindTarget(Write))
	{
		SendNow(*Provider, MoveTemp(Write));
		return;
	}

	const UEFPlatformSettings* Settings = UEFPlatformSettings::Get();
	if (!Settings->bQueueWritesWhileUnavailable)
	{
		AnswerLater(MoveTemp(Write.OnDone), NoProvider(Write.Feature));
		return;
	}

	// Each extra provider has the limit to itself. One that never gets ready, such as a store the player
	// does not sign in to, must not push out the writes that the serving provider still has to get.
	const FName Extra = Write.bExtra ? Write.ProviderName : FName();
	const auto SharesLimit = [Extra](const FQueuedWrite& Queued) { return (Queued.bExtra ? Queued.ProviderName : FName()) == Extra; };
	int32 Held = 0;
	for (const FQueuedWrite& Queued : QueuedWrites)
	{
		Held += SharesLimit(Queued) ? 1 : 0;
	}
	for (; Held >= FMath::Max(Settings->MaxQueuedWrites, 1); --Held)
	{
		const int32 Oldest = QueuedWrites.IndexOfByPredicate(SharesLimit);
		FQueuedWrite Dropped = MoveTemp(QueuedWrites[Oldest]);
		QueuedWrites.RemoveAt(Oldest);
		if (Write.bExtra)
		{
			UE_LOG(LogExtendedFoundation, Verbose, TEXT("Platform: too many writes wait for %s; dropped %s."), *Extra.ToString(), *Dropped.Description);
		}
		else
		{
			UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: the write queue is full; dropped %s."), *Dropped.Description);
		}
		AnswerLater(MoveTemp(Dropped.OnDone), FEFResult::Failure(EFPlatformPrivate::Source, EFPlatformResultCodes::QueueFull,
			FString::Printf(TEXT("%s was queued and dropped because the queue is full"), *Dropped.Description)));
	}

	if (Write.bExtra)
	{
		UE_LOG(LogExtendedFoundation, Log, TEXT("Platform: %s cannot take %s now; queued %s."), *Extra.ToString(), EFPlatform::FeatureToString(Write.Feature), *Write.Description);
	}
	else
	{
		UE_LOG(LogExtendedFoundation, Log, TEXT("Platform: no provider can serve %s now; queued %s."), EFPlatform::FeatureToString(Write.Feature), *Write.Description);
	}

	// Only a store that handles this feature can own the write. A PlayFab login, for
	// example, says nothing about the account waiting for an EOS achievement.
	const auto TryBindAccount = [&Write](const UEFPlatformProviderSubsystem* Candidate)
	{
		if (!Candidate || Candidate->IsFallbackProvider() || !Candidate->SupportsFeature(Write.Feature))
		{
			return false;
		}
		const FEFPlatformUser User = Candidate->GetLocalUser();
		if (!User.bSignedIn || User.UserId.IsEmpty())
		{
			return false;
		}
		Write.ProviderName = Candidate->GetProviderName();
		Write.UserId = User.UserId;
		return true;
	};
	const FName* Preferred = Settings->FeatureProviders.Find(Write.Feature);
	if (Write.bExtra)
	{
		TryBindAccount(FindProvider(Write.ProviderName));
	}
	else if (!Preferred || !TryBindAccount(FindProvider(*Preferred)))
	{
		for (const UEFPlatformProviderSubsystem* Candidate : GetProviders())
		{
			if (!Candidate->IsCompanion() && TryBindAccount(Candidate))
			{
				break;
			}
		}
	}
	if (SkipCancelled(Write)) return;
	QueuedWrites.Add(MoveTemp(Write));
	bQueueChanged = true;
	EnsureQueueTicker();
}

void UEFPlatformSubsystem::CancelQueuedWrite(const UEFPlatformAsyncWriteBase* Owner)
{
	// Cancel/HandleTimeout already answers the node. Never cancel sibling writes.
	QueuedWrites.RemoveAll([this, Owner](const FQueuedWrite& Write)
	{
		return Write.Control == Owner->WriteControl && SkipCancelled(Write);
	});
	bQueueChanged = true;
	MarkAbandoned(Owner->WriteControl);
	StopQueueTickerWhenIdle();
}

int32 UEFPlatformSubsystem::DiscardQueuedWritesForUser(const FString& UserId)
{
	return DiscardQueuedWritesForProvider(NAME_None, UserId);
}

int32 UEFPlatformSubsystem::DiscardQueuedWritesForProvider(FName ProviderName, const FString& UserId)
{
	// A copy for an extra provider names it before anyone signed in there. No account owns that copy yet.
	const bool bNoAccount = !ProviderName.IsNone() && UserId.IsEmpty();
	if (bNoAccount) return 0;
	for (auto& Pair : PendingWrites)
	{
		FDispatchedWrite& Sent = Pair.Value;
		if ((ProviderName.IsNone() || Sent.Provider == ProviderName) && Sent.UserId.Equals(UserId, ESearchCase::CaseSensitive))
			Sent.bMayAnnounce = false;
	}
	const auto IsOfUser = [ProviderName, &UserId](const FQueuedWrite& Write)
	{
		return (ProviderName.IsNone() || Write.ProviderName == ProviderName) && Write.UserId.Equals(UserId, ESearchCase::CaseSensitive);
	};
	for (auto It = Unconfirmed.CreateIterator(); It; ++It)
	{
		if (IsOfUser(It.Value())) It.RemoveCurrent();
	}
	bQueueChanged = true;
	if (QueuedWrites.IsEmpty()) return 0;

	TArray<FQueuedWrite> Discarded;
	TArray<FQueuedWrite> Remaining;
	for (FQueuedWrite& Write : QueuedWrites)
	{
		if (IsOfUser(Write))
		{
			Discarded.Add(MoveTemp(Write));
		}
		else
		{
			Remaining.Add(MoveTemp(Write));
		}
	}
	QueuedWrites = MoveTemp(Remaining);

	for (FQueuedWrite& Write : Discarded)
	{
		RecordCancellation(Write.ProviderName);
		AnswerLater(MoveTemp(Write.OnDone), FEFResult::Cancelled(EFPlatformPrivate::Source));
	}
	StopQueueTickerWhenIdle();
	return Discarded.Num();
}

int32 UEFPlatformSubsystem::DiscardAllQueuedWrites()
{
	Unconfirmed.Reset();
	bQueueChanged = true;
	if (QueuedWrites.Num() == 0)
	{
		return 0;
	}

	TArray<FQueuedWrite> Discarded = MoveTemp(QueuedWrites);
	QueuedWrites.Reset();
	StopQueueTickerWhenIdle();
	for (FQueuedWrite& Write : Discarded)
	{
		RecordCancellation(Write.ProviderName);
		AnswerLater(MoveTemp(Write.OnDone), FEFResult::Cancelled(EFPlatformPrivate::Source));
	}
	return Discarded.Num();
}

void UEFPlatformSubsystem::FlushQueuedWrites()
{
	SendDuePresence();
	if (QueuedWrites.Num() == 0)
	{
		return;
	}

	TArray<FQueuedWrite> Pending = MoveTemp(QueuedWrites);
	TArray<FQueuedWrite> Ready;
	for (FQueuedWrite& Write : Pending)
	{
		const bool bReady = IsReady(Write);
		if (SkipCancelled(Write)) continue;
		(bReady ? Ready : QueuedWrites).Add(MoveTemp(Write));
	}

	if (Ready.Num() > 0)
	{
		// Out of the file before they go out, whatever it takes. If the game ends right after, the next session must not
		// count a stat again.
		if (!SaveQueuedWrites()) RemoveQueueFile();
		bQueueChanged = true;
	}

	for (FQueuedWrite& Write : Ready)
	{
		UEFPlatformProviderSubsystem* Provider = FindTarget(Write);
		if (SkipCancelled(Write)) continue;
		if (!Provider)
		{
			QueuedWrites.Add(MoveTemp(Write));
			continue;
		}
		if (!Write.UserId.IsEmpty())
		{
			const FEFPlatformUser CurrentUser = Provider->GetLocalUser();
			if (SkipCancelled(Write)) continue;
			if (!CurrentUser.bSignedIn || CurrentUser.UserId.IsEmpty())
			{
				QueuedWrites.Add(MoveTemp(Write));
				continue;
			}
			// Account ids are opaque and can differ only in case.
			if (!CurrentUser.UserId.Equals(Write.UserId, ESearchCase::CaseSensitive))
			{
				if (Write.bRestored)
				{
					QueuedWrites.Add(MoveTemp(Write));  // see IsReady
					continue;
				}
				UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: discarding queued %s because the active user changed."), *Write.Description);
				RecordCancellation(Write.ProviderName);
				AnswerLater(MoveTemp(Write.OnDone), FEFResult::Cancelled(EFPlatformPrivate::Source));
				continue;
			}
		}
		UE_LOG(LogExtendedFoundation, Log, TEXT("Platform: sending queued %s to %s."), *Write.Description, *Provider->GetProviderName().ToString());
		SendNow(*Provider, MoveTemp(Write));
	}

	// Back in with an achievement that the store has not answered for yet. Not before the call: one that crashes the
	// game must not do so at every start.
	if (Ready.Num() > 0 && Unconfirmed.Num() > 0) SaveQueuedWrites();

	// A cancellation while Pending was detached could have stopped the ticker
	// just before another provider deferred its write.
	if (QueuedWrites.Num() > 0) EnsureQueueTicker();
}

void UEFPlatformSubsystem::EnsureQueueTicker()
{
	if (!bClosed && !QueueTickerHandle.IsValid())
	{
		QueueTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEFPlatformSubsystem::TickQueue),
			FMath::Max(UEFPlatformSettings::Get()->QueueRetryIntervalSeconds, 0.5f));
	}
}

bool UEFPlatformSubsystem::IsQueueIdle() const
{
	// Not while the file is still about to change: what it lists may have been sent, answered or cancelled since.
	return QueuedWrites.Num() == 0 && PresenceDue.Num() == 0 && Unconfirmed.Num() == 0 && SavedQueue.IsEmpty();
}

void UEFPlatformSubsystem::StopQueueTickerWhenIdle()
{
	if (IsQueueIdle() && QueueTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(QueueTickerHandle);
		QueueTickerHandle.Reset();
	}
}

bool UEFPlatformSubsystem::TickQueue(float DeltaTime)
{
	FlushQueuedWrites();
	// Only then: something may wait all the time, for a store that the player never signs in to.
	if (bQueueChanged) SaveQueuedWrites();
	if (IsQueueIdle())
	{
		QueueTickerHandle.Reset();
		return false;
	}
	return true;
}

// The queue between sessions

FString UEFPlatformSubsystem::FindQueueFile() const
{
	const UEFPlatformSettings* Settings = UEFPlatformSettings::Get();
	UGameInstance* Game = GetGameInstance();
	if (!Settings->bQueueWritesWhileUnavailable || !Settings->bKeepQueuedWrites || !Game || Game->IsDedicatedServerInstance())
	{
		return FString();
	}
#if WITH_DEV_AUTOMATION_TESTS
	// What a test leaves waiting must never reach the developer's own stores.
	if (GIsAutomationTesting && !UEFLocalPlatformProvider::HasStorageRootForTests())
	{
		return FString();
	}
#endif
	return FPaths::Combine(UEFLocalPlatformProvider::GetStorageRoot(), TEXT("QueuedWrites.json"));
}

bool UEFPlatformSubsystem::CanKeep(const FQueuedWrite& Write) const
{
	// A node with a timeout has its own answer to a store that is not there. Its graph goes on with that.
	return !Write.Control || (!Write.Control->bCancelled && Write.Control->Deadline == 0.);
}

void UEFPlatformSubsystem::RestoreQueuedWrites()
{
	if (!FFileHelper::LoadFileToString(SavedQueue, *QueueFile) || SavedQueue.IsEmpty())
	{
		SavedQueue.Reset();
		return;
	}
	bQueueChanged = true;  // entries that cannot be used leave the file
	EnsureQueueTicker();

	TArray<FEFPlatformWaitingWrite> Waiting;
	if (!EFPlatformPrivate::WaitingWritesFromJson(SavedQueue, Waiting))
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: %s is damaged; the writes that waited in it are lost."), *QueueFile);
		return;
	}
	for (const FEFPlatformWaitingWrite& Entry : Waiting)
	{
		FQueuedWrite Write;
		Write.What = Entry.What;
		Write.Feature = Entry.What->GetFeature();
		Write.Description = Entry.What->Describe();
		Write.Started = FPlatformTime::Seconds();
		Write.bRestored = true;
		if (Entry.Targets.Num() > 1 || Entry.SentTo.Num() > 0)
		{
			Write.SentTo = MakeShared<TSet<FName>>(Entry.SentTo);
		}
		for (const FEFPlatformWaitingWrite::FTarget& Target : Entry.Targets)
		{
			FQueuedWrite& Copy = QueuedWrites.Add_GetRef(Write);
			Copy.ProviderName = Target.Provider;
			Copy.UserId = Target.UserId;
			Copy.bExtra = Target.bExtra;
		}
	}
	if (QueuedWrites.Num() > 0)
	{
		UE_LOG(LogExtendedFoundation, Log, TEXT("Platform: %d write(s) from an earlier session still wait for a store."), QueuedWrites.Num());
	}
}

UEFPlatformSubsystem::FOnResult UEFPlatformSubsystem::FollowRestoredWrite(uint64 Id, const UEFPlatformProviderSubsystem& Provider, const FQueuedWrite& Write, FOnResult Done)
{
	// Nobody is left to try again. An achievement can be unlocked twice without harm, so it stays in the file until a store
	// has answered. A stat or a score could count twice: it is sent this once.
	const FName Name = Provider.GetProviderName();
	const bool bRepeatable = Write.Feature == EEFPlatformFeature::Achievements
		&& Unconfirmed.Num() < FMath::Max(UEFPlatformSettings::Get()->MaxQueuedWrites, 1);
	if (bRepeatable)
	{
		// From here on it belongs to this store, and to whoever is signed in there.
		const FEFPlatformUser User = Provider.GetLocalUser();
		FQueuedWrite& Sent = Unconfirmed.Add(Id, Write);
		Sent.ProviderName = Name;
		Sent.UserId = User.bSignedIn ? User.UserId : FString();
	}
	return [Weak = TWeakObjectPtr<UEFPlatformSubsystem>(this), Id, bRepeatable, Description = Write.Description, Name, Done = MoveTemp(Done)](const FEFResult& Result)
	{
		const bool bAgain = bRepeatable && (Result.bRetryable || Result.HasCode(EFPlatformResultCodes::NotSignedIn) || EFPlatformPrivate::IsOutcomeUnknown(Result));
		UEFPlatformSubsystem* Self = Weak.Get();
		if (Self && !bAgain && Self->Unconfirmed.Remove(Id) > 0)
		{
			Self->bQueueChanged = true;
		}
		if (!Result.IsSuccess() && !Result.IsCancelled())
		{
			UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: %s from an earlier session went to %s, which answered: %s%s"), *Description, *Name.ToString(),
				*Result.ToString(), bAgain ? TEXT(" It is sent again in the next session.") : TEXT(""));
		}
		Done(Result);
	};
}

bool UEFPlatformSubsystem::SaveQueuedWrites()
{
	if (QueueFile.IsEmpty() || !IsInGameThread())
	{
		return false;
	}
	bQueueChanged = false;

	TArray<FEFPlatformWaitingWrite> Waiting;
	const auto Note = [&Waiting](const FQueuedWrite& Write, const bool bSent)
	{
		// The copies of one call stay together, so that no store gets it twice.
		FEFPlatformWaitingWrite* Entry = Waiting.FindByPredicate([&Write](const FEFPlatformWaitingWrite& Known) { return Known.What == Write.What; });
		if (!Entry)
		{
			Entry = &Waiting.AddDefaulted_GetRef();
			Entry->What = Write.What;
			if (Write.SentTo.IsValid()) Entry->SentTo = Write.SentTo->Array();
		}
		if (bSent) Entry->SentTo.Remove(Write.ProviderName);  // without an answer it does not count
		Entry->Targets.Add({ Write.ProviderName, Write.UserId, Write.bExtra });
	};
	for (const TPair<uint64, FQueuedWrite>& Pair : Unconfirmed)
	{
		Note(Pair.Value, true);
	}
	for (const FQueuedWrite& Write : QueuedWrites)
	{
		if (CanKeep(Write)) Note(Write, false);
	}

	const FString Text = EFPlatformPrivate::WaitingWritesToJson(Waiting);
	if (Text.Equals(SavedQueue, ESearchCase::CaseSensitive))
	{
		return true;
	}
	bool bSaved = false;
	if (Text.IsEmpty())
	{
		bSaved = RemoveQueueFile();
	}
	else
	{
		// By way of a second file, so that a game that ends in the middle of this does not leave half of one.
		const FString Staged = QueueFile + TEXT(".tmp");
		bSaved = FFileHelper::SaveStringToFile(Text, *Staged, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
			&& IFileManager::Get().Move(*QueueFile, *Staged, /*bReplace*/ true);
		if (bSaved)
		{
			SavedQueue = Text;
		}
		else
		{
			// The older file is better than none: everything in it still waits.
			IFileManager::Get().Delete(*Staged, false, true, true);
			if (!IFileManager::Get().FileExists(*QueueFile)) SavedQueue.Reset();
			UE_CLOG(!bSaveFailed, LogExtendedFoundation, Warning, TEXT("Platform: could not write %s; writes that were queued since then are lost if the game ends now."), *QueueFile);
		}
		bSaveFailed = !bSaved;
	}
	bQueueChanged = !bSaved;  // another try with the next tick
	return bSaved;
}

bool UEFPlatformSubsystem::RemoveQueueFile()
{
	if (QueueFile.IsEmpty() || (IFileManager::Get().FileExists(*QueueFile) && !IFileManager::Get().Delete(*QueueFile, false, true, true)))
	{
		return false;
	}
	SavedQueue.Reset();
	return true;
}

void UEFPlatformSubsystem::BroadcastAchievementUnlocked(FName AchievementId, FName ProviderName)
{
	OnAchievementUnlocked.Broadcast(AchievementId, ProviderName);
	if (!bClosed) EFPlatformPrivate::SendOnBus(*this, EFPlatformMessages::AchievementUnlocked, FEFAchievementUnlockedMessage{ AchievementId, ProviderName });
}

// Catalog

const UEFPlatformCatalog* UEFPlatformSubsystem::GetCatalog() const
{
	if (CatalogOverride)
	{
		return CatalogOverride.Get();
	}

	if (!bCatalogLoadAttempted)
	{
		UEFPlatformSubsystem* Mutable = const_cast<UEFPlatformSubsystem*>(this);
		Mutable->bCatalogLoadAttempted = true;

		const TSoftObjectPtr<UEFPlatformCatalog>& Configured = UEFPlatformSettings::Get()->Catalog;
		if (!Configured.IsNull())
		{
			Mutable->LoadedCatalog = EFAssets::Resolve(Configured, TEXT("UEFPlatformSubsystem::GetCatalog"));
			if (!LoadedCatalog)
			{
				UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform: the catalog %s could not be loaded; ids are sent to providers unchanged."), *Configured.ToString());
			}
			else
			{
				for (const FString& Problem : LoadedCatalog->FindProblems())
				{
					UE_LOG(LogExtendedFoundation, Warning, TEXT("Platform catalog %s: %s"), *LoadedCatalog->GetName(), *Problem);
				}
			}
		}
	}
	return LoadedCatalog.Get();
}

void UEFPlatformSubsystem::SetCatalogOverride(const UEFPlatformCatalog* InCatalog)
{
	CatalogOverride = const_cast<UEFPlatformCatalog*>(InCatalog);
}

FString UEFPlatformSubsystem::ToProviderId(EEFPlatformCatalogKind Kind, FName Id, FName ProviderName) const
{
	const UEFPlatformCatalog* Catalog = GetCatalog();
	return Catalog ? Catalog->ToProviderId(Kind, Id, ProviderName) : Id.ToString();
}

FName UEFPlatformSubsystem::FromProviderId(EEFPlatformCatalogKind Kind, const FString& ProviderId, FName ProviderName) const
{
	const UEFPlatformCatalog* Catalog = GetCatalog();
	return Catalog ? Catalog->FromProviderId(Kind, ProviderId, ProviderName) : FName(*ProviderId);
}

// Achievements

void UEFPlatformSubsystem::UnlockAchievement(FName AchievementId, FOnResult OnDone)
{
	UnlockAchievementInternal(AchievementId, MoveTemp(OnDone), nullptr);
}

void UEFPlatformSubsystem::UnlockAchievementInternal(FName AchievementId, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner)
{
	if (AchievementId.IsNone())
	{
		AnswerLater(MoveTemp(OnDone), FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("AchievementId is empty")));
		return;
	}

	FEFPlatformWrite Write;
	Write.Kind = FEFPlatformWrite::EKind::Unlock;
	Write.Id = AchievementId;
	RouteWrite(Write, MoveTemp(OnDone), Owner);
}

void UEFPlatformSubsystem::SetAchievementProgress(FName AchievementId, float Progress, FOnResult OnDone)
{
	SetAchievementProgressInternal(AchievementId, Progress, MoveTemp(OnDone), nullptr);
}

void UEFPlatformSubsystem::SetAchievementProgressInternal(FName AchievementId, float Progress, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner)
{
	if (AchievementId.IsNone())
	{
		AnswerLater(MoveTemp(OnDone), FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("AchievementId is empty")));
		return;
	}
	if (FMath::IsNaN(Progress))
	{
		// Clamp turns NaN (e.g. 0 / 0) into 1, which would unlock the achievement for good.
		AnswerLater(MoveTemp(OnDone), FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("Progress is not a number")));
		return;
	}

	FEFPlatformWrite Write;
	Write.Kind = FEFPlatformWrite::EKind::Progress;
	Write.Id = AchievementId;
	Write.Progress = FMath::Clamp(Progress, 0.f, 1.f);
	RouteWrite(Write, MoveTemp(OnDone), Owner);
}

void UEFPlatformSubsystem::QueryAchievements(FOnAchievements OnDone)
{
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::Achievements);
	if (!Provider)
	{
		Deferred<const FEFResult&, const TArray<FEFAchievementState>&>(MoveTemp(OnDone), MakeShared<bool>(false))(NoProvider(EEFPlatformFeature::Achievements), TArray<FEFAchievementState>());
		return;
	}

	const FName ProviderName = Provider->GetProviderName();
	TWeakObjectPtr<UEFPlatformSubsystem> WeakThis(this);
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->QueryAchievements(Deferred<const FEFResult&, const TArray<FEFAchievementState>&>(
		[WeakThis, ProviderName, OnDone = MoveTemp(OnDone)](const FEFResult& Result, const TArray<FEFAchievementState>& Achievements)
		{
			TArray<FEFAchievementState> Mapped = Achievements;
			if (const UEFPlatformSubsystem* This = WeakThis.Get())
			{
				const UEFPlatformCatalog* Catalog = This->GetCatalog();
				for (FEFAchievementState& State : Mapped)
				{
					State.Id = This->FromProviderId(EEFPlatformCatalogKind::Achievement, State.ProviderId, ProviderName);
					const FEFPlatformCatalogEntry* Entry = Catalog ? Catalog->FindEntry(EEFPlatformCatalogKind::Achievement, State.Id) : nullptr;
					if (State.DisplayName.IsEmpty() && Entry)
					{
						State.DisplayName = Entry->DisplayName;
					}
				}
			}
			if (OnDone)
			{
				OnDone(Result, Mapped);
			}
		}, bReturned));
	*bReturned = true;
}

// Stats

void UEFPlatformSubsystem::UpdateStat(FName StatId, int64 Value, EEFStatUpdateMode Mode, FOnResult OnDone)
{
	FEFStatUpdate Update;
	Update.Id = StatId;
	Update.Value = Value;
	Update.Mode = Mode;
	UpdateStats({ Update }, MoveTemp(OnDone));
}

void UEFPlatformSubsystem::UpdateStats(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone)
{
	UpdateStatsInternal(Updates, MoveTemp(OnDone), nullptr);
}

void UEFPlatformSubsystem::UpdateStatsInternal(const TArray<FEFStatUpdate>& Updates, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner)
{
	if (Updates.Num() == 0 || Updates.ContainsByPredicate([](const FEFStatUpdate& Update) { return Update.Id.IsNone(); }))
	{
		AnswerLater(MoveTemp(OnDone), FEFResult::InvalidArgument(EFPlatformPrivate::Source, Updates.Num() == 0 ? TEXT("no stat updates") : TEXT("a stat update has no Id")));
		return;
	}

	FEFPlatformWrite Write;
	Write.Kind = FEFPlatformWrite::EKind::Stats;
	Write.Stats = Updates;
	RouteWrite(Write, MoveTemp(OnDone), Owner);
}

void UEFPlatformSubsystem::QueryStats(const TArray<FName>& StatIds, FOnStats OnDone)
{
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::Stats);
	if (!Provider)
	{
		Deferred<const FEFResult&, const TArray<FEFStatValue>&>(MoveTemp(OnDone), MakeShared<bool>(false))(NoProvider(EEFPlatformFeature::Stats), TArray<FEFStatValue>());
		return;
	}

	const FName ProviderName = Provider->GetProviderName();
	TArray<FString> ProviderIds;
	for (const FName& Id : StatIds)
	{
		ProviderIds.Add(ToProviderId(EEFPlatformCatalogKind::Stat, Id, ProviderName));
	}

	TWeakObjectPtr<UEFPlatformSubsystem> WeakThis(this);
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->QueryStats(ProviderIds, Deferred<const FEFResult&, const TArray<FEFStatValue>&>(
		[WeakThis, ProviderName, OnDone = MoveTemp(OnDone)](const FEFResult& Result, const TArray<FEFStatValue>& Stats)
		{
			TArray<FEFStatValue> Mapped = Stats;
			if (const UEFPlatformSubsystem* This = WeakThis.Get())
			{
				for (FEFStatValue& Stat : Mapped)
				{
					Stat.Id = This->FromProviderId(EEFPlatformCatalogKind::Stat, Stat.ProviderId, ProviderName);
				}
			}
			if (OnDone)
			{
				OnDone(Result, Mapped);
			}
		}, bReturned));
	*bReturned = true;
}

// Leaderboards

void UEFPlatformSubsystem::SubmitScore(FName LeaderboardId, int64 Score, FOnResult OnDone)
{
	SubmitScoreInternal(LeaderboardId, Score, MoveTemp(OnDone), nullptr);
}

void UEFPlatformSubsystem::SubmitScoreInternal(FName LeaderboardId, int64 Score, FOnResult OnDone, UEFPlatformAsyncWriteBase* Owner)
{
	if (LeaderboardId.IsNone())
	{
		AnswerLater(MoveTemp(OnDone), FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("LeaderboardId is empty")));
		return;
	}

	FEFPlatformWrite Write;
	Write.Kind = FEFPlatformWrite::EKind::Score;
	Write.Id = LeaderboardId;
	Write.Score = Score;
	RouteWrite(Write, MoveTemp(OnDone), Owner);
}

void UEFPlatformSubsystem::QueryLeaderboard(FName LeaderboardId, EEFLeaderboardRange Range, int32 Count, FOnLeaderboard OnDone)
{
	using FDeferredLeaderboard = TFunction<void(const FEFResult&, const TArray<FEFLeaderboardEntry>&)>;
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::Leaderboards);
	if (LeaderboardId.IsNone() || !Provider)
	{
		const FEFResult Failure = LeaderboardId.IsNone() ? FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("LeaderboardId is empty")) : NoProvider(EEFPlatformFeature::Leaderboards);
		Deferred<const FEFResult&, const TArray<FEFLeaderboardEntry>&>(FDeferredLeaderboard(MoveTemp(OnDone)), MakeShared<bool>(false))(Failure, TArray<FEFLeaderboardEntry>());
		return;
	}

	const FString ProviderId = ToProviderId(EEFPlatformCatalogKind::Leaderboard, LeaderboardId, Provider->GetProviderName());
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->QueryLeaderboard(ProviderId, Range, FMath::Clamp(Count, 1, EFPlatformPrivate::MaxLeaderboardEntries),
		Deferred<const FEFResult&, const TArray<FEFLeaderboardEntry>&>(MoveTemp(OnDone), bReturned));
	*bReturned = true;
}

// Cloud storage

void UEFPlatformSubsystem::WriteCloudFile(const FString& FileName, const TArray<uint8>& Data, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::CloudStorage);
	if (FileName.IsEmpty() || !Provider)
	{
		AnswerLater(MoveTemp(OnDone), FileName.IsEmpty() ? FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("FileName is empty")) : NoProvider(EEFPlatformFeature::CloudStorage));
		return;
	}
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->WriteCloudFile(FileName, Data, Deferred<const FEFResult&>(MoveTemp(OnDone), bReturned));
	*bReturned = true;
}

void UEFPlatformSubsystem::ReadCloudFile(const FString& FileName, FOnCloudFile OnDone)
{
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::CloudStorage);
	if (FileName.IsEmpty() || !Provider)
	{
		const FEFResult Failure = FileName.IsEmpty() ? FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("FileName is empty")) : NoProvider(EEFPlatformFeature::CloudStorage);
		Deferred<const FEFResult&, const TArray<uint8>&>(MoveTemp(OnDone), MakeShared<bool>(false))(Failure, TArray<uint8>());
		return;
	}
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->ReadCloudFile(FileName, Deferred<const FEFResult&, const TArray<uint8>&>(MoveTemp(OnDone), bReturned));
	*bReturned = true;
}

void UEFPlatformSubsystem::DeleteCloudFile(const FString& FileName, FOnResult OnDone)
{
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::CloudStorage);
	if (FileName.IsEmpty() || !Provider)
	{
		AnswerLater(MoveTemp(OnDone), FileName.IsEmpty() ? FEFResult::InvalidArgument(EFPlatformPrivate::Source, TEXT("FileName is empty")) : NoProvider(EEFPlatformFeature::CloudStorage));
		return;
	}
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->DeleteCloudFile(FileName, Deferred<const FEFResult&>(MoveTemp(OnDone), bReturned));
	*bReturned = true;
}

void UEFPlatformSubsystem::ListCloudFiles(FOnCloudFiles OnDone)
{
	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::CloudStorage);
	if (!Provider)
	{
		Deferred<const FEFResult&, const TArray<FEFCloudFileInfo>&>(MoveTemp(OnDone), MakeShared<bool>(false))(NoProvider(EEFPlatformFeature::CloudStorage), TArray<FEFCloudFileInfo>());
		return;
	}
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->ListCloudFiles(Deferred<const FEFResult&, const TArray<FEFCloudFileInfo>&>(MoveTemp(OnDone), bReturned));
	*bReturned = true;
}

// Presence

void UEFPlatformSubsystem::SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone)
{
	// Only the latest presence matters, so an extra provider that is not ready gets that one, not a queue of them.
	PresenceStatus = Status;
	PresenceProperties = Properties;
	PresenceDue.Reset();
	for (const UEFPlatformProviderSubsystem* Extra : GetExtraProviders(EEFPlatformFeature::Presence))
	{
		PresenceDue.Add(Extra->GetProviderName());
	}
	SendDuePresence();
	if (PresenceDue.Num() > 0)
	{
		EnsureQueueTicker();
	}

	UEFPlatformProviderSubsystem* Provider = GetProvider(EEFPlatformFeature::Presence);
	if (!Provider)
	{
		AnswerLater(MoveTemp(OnDone), NoProvider(EEFPlatformFeature::Presence));
		return;
	}
	const TSharedRef<bool> bReturned = MakeShared<bool>(false);
	Provider->SetPresence(Status, EFPlatformPrivate::PropertiesFor(*Provider, Properties), Deferred<const FEFResult&>(MoveTemp(OnDone), bReturned));
	*bReturned = true;
}

void UEFPlatformSubsystem::SendDuePresence()
{
	const TArray<FName> Due = MoveTemp(PresenceDue);
	PresenceDue.Reset();
	for (const FName& Name : Due)
	{
		UEFPlatformProviderSubsystem* Provider = FindProvider(Name);
		if (!Provider)
		{
			continue;
		}
		if (!Provider->IsFeatureAvailable(EEFPlatformFeature::Presence))
		{
			PresenceDue.AddUnique(Name);
			continue;
		}
		Provider->SetPresence(PresenceStatus, EFPlatformPrivate::PropertiesFor(*Provider, PresenceProperties), [Name](const FEFResult& Result)
		{
			if (!Result.IsSuccess() && !Result.IsCancelled())
			{
				UE_LOG(LogExtendedFoundation, Log, TEXT("Platform: the presence went to %s as well, which answered: %s"), *Name.ToString(), *Result.ToString());
			}
		});
	}
}
