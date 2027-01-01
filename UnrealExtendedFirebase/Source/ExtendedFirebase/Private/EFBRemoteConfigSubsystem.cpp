// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBRemoteConfigSubsystem.h"
#include "Assets/EFAssetLoading.h"

#include "Algo/Unique.h"
#include "EFBAppSubsystem.h"
#include "EFBChecks.h"
#include "EFBInstallationsSubsystem.h"
#include "EFBLog.h"
#include "EFBMessages.h"
#include "EFBSettings.h"
#include "EFBTags.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Native/EFBNativeBackends.h"
#include "Rest/EFBRestRemoteConfigBackend.h"
#include "Subsystems/EFSubsystems.h"

namespace EFBRemoteConfigPrivate
{
	constexpr double DefaultMinFetchIntervalSeconds = 43200.0; // 12 hours (§8.7)
	constexpr double MaxBackoffSeconds = 14400.0;              // 4 hours (§7.3)

	FString SanitizeFileToken(const FString& Raw)
	{
		FString Out;
		Out.Reserve(Raw.Len());
		for (const TCHAR Ch : Raw)
		{
			Out.AppendChar(FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') ? Ch : TEXT('_'));
		}
		return Out.IsEmpty() ? TEXT("default") : Out;
	}
}

UEFBRemoteConfigSubsystem* UEFBRemoteConfigSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBRemoteConfigSubsystem>(WorldContextObject);
}

void UEFBRemoteConfigSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
	Collection.InitializeDependency<UEFBInstallationsSubsystem>();

	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		ResumeDelegateHandle = App->OnClockGapOrResume.AddUObject(this, &UEFBRemoteConfigSubsystem::HandleClockGapOrResume);
		SignOutHandle = App->OnSignOutFinalize.AddUObject(this, &UEFBRemoteConfigSubsystem::CancelUpdateStream);
	}
}

void UEFBRemoteConfigSubsystem::Deinitialize()
{
	++BackendGeneration;
	bCancellingUpdates = true;
	CancelUpdateStream();
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		App->OnSignOutFinalize.Remove(SignOutHandle);
		SignOutHandle.Reset();
		if (ResumeDelegateHandle.IsValid())
		{
			App->OnClockGapOrResume.Remove(ResumeDelegateHandle);
			ResumeDelegateHandle.Reset();
		}
	}
	FlushFetchWaiters(FEFBError::Cancelled(EEFBService::RemoteConfig));
	bFetchInFlight = false;
	Backend.Reset();
	Super::Deinitialize();
}

void UEFBRemoteConfigSubsystem::FlushFetchWaiters(const FEFBError& Err)
{
	TArray<FOnFetchResult> Waiters = MoveTemp(PendingFetchWaiters);
	PendingFetchWaiters.Reset();
	for (FOnFetchResult& Cb : Waiters)
	{
		if (Cb) Cb(Err);
	}
}

void UEFBRemoteConfigSubsystem::SetBackend(TSharedPtr<IEFBRemoteConfigBackend> InBackend)
{
	if (Backend == InBackend) return;
	// Keep the old backend alive through listener removal. Cancellation callbacks may
	// immediately start a fetch on the replacement, so detach its predecessors first.
	Swap(Backend, InBackend);
	++BackendGeneration;
	bFetchInFlight = false;
	auto Cancelled = MoveTemp(PendingFetchWaiters);
	CancelUpdateStream();
	for (auto& Callback : Cancelled)
	{
		if (Callback) Callback(FEFBError::Cancelled(EEFBService::RemoteConfig));
	}
}

void UEFBRemoteConfigSubsystem::ResetCacheForTesting()
{
	const FString Path = GetCacheFilePath();
	if (!Path.IsEmpty() && IFileManager::Get().FileExists(*Path))
	{
		IFileManager::Get().Delete(*Path);
	}
	ActivatedValues.Reset();
	PendingValues.Reset();
	bHasPendingValues = false;
	LastETag.Empty();
	LastTemplateVersion.Empty();
	LastFetchTimeUtc = FDateTime();
	LastFetchMonotonic = -1.0;
	ConsecutiveThrottleFailures = 0;
	BackoffUntilUtc = FDateTime();
	BackoffUntilMonotonic = -1.0;
	bCacheLoaded = !Path.IsEmpty();
}

TSharedPtr<IEFBRemoteConfigBackend> UEFBRemoteConfigSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid())
	{
		return Backend;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady())
	{
		return nullptr;
	}
	if (App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		Backend = EFBNativeBackends::CreateRemoteConfigBackend(App->GetAppName(), ServiceCore.ToSharedRef());
	}
	if (!Backend.IsValid())
	{
		const FEFBAppOptions Opts = App->GetActiveOptions();
		Backend = MakeShared<FEFBRestRemoteConfigBackend>(Opts.ProjectId, Opts.AppId, Opts.ApiKey, App->GetRestClient());
	}
	return Backend;
}

FEFBBackendCapabilities UEFBRemoteConfigSubsystem::GetCapabilities() const
{
	if (IsInGameThread() && ServiceCore.IsValid() && ServiceCore->IsAlive())
	{
		if (auto BE = const_cast<UEFBRemoteConfigSubsystem*>(this)->GetOrCreateBackend())
		{
			return BE->GetCapabilities();
		}
	}
	return FEFBBackendCapabilities();
}

FEFBListenerHandle UEFBRemoteConfigSubsystem::ListenForUpdates(UObject* Owner, FOnConfigUpdate OnUpdate)
{
	const TWeakObjectPtr<UObject> WeakOwner(Owner);
	auto Fail = [WeakOwner, bHasOwner = Owner != nullptr, OnUpdate](const FEFBError& Error)
	{
		if (OnUpdate && (!bHasOwner || WeakOwner.IsValid())) OnUpdate(Error, {});
	};
	if (!ValidateGameThread(Fail) || (Owner && !WeakOwner.IsValid())) return {};
	if (bCancellingUpdates || !ServiceCore.IsValid() || !ServiceCore->IsAlive())
	{
		DeferError(FEFBError::Cancelled(EEFBService::RemoteConfig), MoveTemp(Fail));
		return {};
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::RemoteConfig), MoveTemp(Fail));
		return {};
	}

	const uint64 Id = ++NextListenerId;
	TWeakObjectPtr<UEFBRemoteConfigSubsystem> WeakThis(this);
	auto Listener = MakeShared<FUpdateListener>();
	Listener->Owner = Owner;
	Listener->bHasOwner = Owner != nullptr;
	Listener->Callback = MoveTemp(OnUpdate);
	FEFMessageListenerHandle Binding;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	auto* Bus = UEFMessageSubsystem::Get(this);
	if (Bus)
	{
		Binding = Bus->RegisterListenerFrom<FEFBRemoteConfigUpdatedMessage>(this, EFBTags::RemoteConfigUpdated,
			[this, Id](FGameplayTag, const FEFBRemoteConfigUpdatedMessage& Update)
			{
				// A REST fetch can use the same tag, but only a live update belongs to the stream.
				if (!ActiveUpdateStatus || !IsListenerDelivery(&Update)) return;
				const auto Active = UpdateListeners.FindRef(Id);
				if (Active && Active->CanDeliver() && Active->Callback)
					Active->Callback(*ActiveUpdateStatus, Update.UpdatedKeys);
			}, Owner);
	}
	if (!Binding.IsValid())
	{
		DeferError(FEFBError::Cancelled(EEFBService::RemoteConfig), MoveTemp(Fail));
		return {};
	}
#endif
	Listener->Handle = FEFBListenerHandle([WeakThis, Id, Binding]() mutable
	{
		Binding.Unregister();
		if (auto* Self = WeakThis.Get()) Self->RemoveUpdateListener(Id);
	});
	UpdateListeners.Add(Id, Listener);
	App->AdjustActiveListenerCount(1);
	if (UpdateListeners.Num() == 1)
	{
		// A single SDK registration per subsystem produces one Foundation message per update.
		OwnerTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &UEFBRemoteConfigSubsystem::PruneUpdateListeners), 0.1f);
		const uint64 Generation = ++StreamGeneration;
		if (App->EnsureReadyOrQueue(EEFBService::RemoteConfig,
			[WeakThis, Generation]()
			{
				if (auto* Self = WeakThis.Get(); Self && Self->StreamGeneration == Generation) Self->StartUpdateStream();
			},
			[WeakThis, Generation](const FEFBError& Error)
			{
				if (auto* Self = WeakThis.Get(); Self && Self->StreamGeneration == Generation) Self->StopUpdateStream(Error);
			}))
		{
			StartUpdateStream();
		}
	}
	return Listener->Handle;
}

void UEFBRemoteConfigSubsystem::StartUpdateStream()
{
	if (!PruneUpdateListeners(0.f)) return;
	const uint64 Generation = StreamGeneration;
	TWeakObjectPtr<UEFBRemoteConfigSubsystem> WeakThis(this);
	auto BE = GetOrCreateBackend();
	if (BE && BE->IsNativeBackend() && BE->GetCapabilities().bSupportsRealtimeConfig)
	{
		UpdateStream = BE->ListenForUpdates([WeakThis, Generation](const FEFBError& Error, const TArray<FString>& UpdatedKeys)
		{
			// Firebase may call back inline or on a worker. Only touch UObjects from the game thread.
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[WeakThis, Generation, Error, Keys = UpdatedKeys](float) mutable
				{
					if (auto* Self = WeakThis.Get(); Self && Self->StreamGeneration == Generation)
					{
						Self->DeliverUpdate(Error, MoveTemp(Keys));
					}
					return false;
				}));
		});
		if (UpdateStream.IsValid()) return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::RemoteConfig,
		TEXT("Could not start real-time Remote Config. A native Android or iOS SDK is required.")),
		[WeakThis, Generation](const FEFBError& Error)
		{
			if (auto* Self = WeakThis.Get(); Self && Self->StreamGeneration == Generation) Self->StopUpdateStream(Error);
		});
}

void UEFBRemoteConfigSubsystem::DeliverUpdate(const FEFBError& Error, TArray<FString> Keys)
{
	if (!Error.IsOk())
	{
		StopUpdateStream(Error);
		return;
	}
	if (!PruneUpdateListeners(0.f)) return;
	Keys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
	Keys.SetNum(Algo::Unique(Keys, [](const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }));

	FEFBRemoteConfigUpdatedMessage Msg;
	Msg.UpdatedKeys = MoveTemp(Keys);
	TGuardValue<const FEFBError*> Status(ActiveUpdateStatus, &Error);
	if (DispatchListenerMessage(EFBTags::RemoteConfigUpdated, Msg)) return;

	// Opt-out and pre-1.18 compatibility. SDK errors and stream cancellation stay private.
	TArray<uint64> Ids;
	UpdateListeners.GenerateKeyArray(Ids);
#if !EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	BroadcastFirebaseMessage(EFBTags::RemoteConfigUpdated, Msg);
#endif
	for (uint64 Id : Ids)
	{
		auto Listener = UpdateListeners.FindRef(Id);
		if (Listener && Listener->CanDeliver() && Listener->Callback) Listener->Callback(Error, Msg.UpdatedKeys);
	}
}

void UEFBRemoteConfigSubsystem::RemoveUpdateListener(uint64 Id)
{
	if (!UpdateListeners.Remove(Id)) return;
	if (auto* App = GetAppSubsystem()) App->AdjustActiveListenerCount(-1);
	if (UpdateListeners.IsEmpty()) CancelUpdateStream();
}

bool UEFBRemoteConfigSubsystem::PruneUpdateListeners(float)
{
	TArray<FEFBListenerHandle> Expired;
	for (const auto& Pair : UpdateListeners)
	{
		if (!Pair.Value->CanDeliver()) Expired.Add(Pair.Value->Handle);
	}
	for (auto& Handle : Expired) Handle.Remove();
	return !UpdateListeners.IsEmpty();
}

void UEFBRemoteConfigSubsystem::CancelUpdateStream()
{
	TGuardValue<bool> Guard(bCancellingUpdates, true);
	StopUpdateStream(FEFBError::Cancelled(EEFBService::RemoteConfig));
}

void UEFBRemoteConfigSubsystem::StopUpdateStream(const FEFBError& Error)
{
	++StreamGeneration;
	UpdateStream.Remove();
	FTSTicker::GetCoreTicker().RemoveTicker(OwnerTicker);
	OwnerTicker.Reset();
	auto Ending = MoveTemp(UpdateListeners);
	if (auto* App = GetAppSubsystem()) App->AdjustActiveListenerCount(-Ending.Num());
	for (auto& Pair : Ending)
	{
		FUpdateListener& Listener = *Pair.Value;
		const bool bDeliver = Listener.CanDeliver();
		Listener.Handle.Remove();
		if (bDeliver && Listener.Callback) Listener.Callback(Error, {});
	}
}

FString UEFBRemoteConfigSubsystem::GetCacheFilePath() const
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || App->GetActiveOptions().ProjectId.IsEmpty())
	{
		return FString();
	}
	return FPaths::Combine(
		FPaths::ProjectSavedDir(),
		TEXT("ExtendedFirebase"),
		FString::Printf(TEXT("RemoteConfig_%s_%s.json"),
			*EFBRemoteConfigPrivate::SanitizeFileToken(App->GetActiveOptions().ProjectId),
			*EFBRemoteConfigPrivate::SanitizeFileToken(App->GetAppName())));
}

void UEFBRemoteConfigSubsystem::EnsureLoadedInternal()
{
	if (!bDefaultsAssetLoaded)
	{
		bDefaultsAssetLoaded = true;
		// Load optional default values data asset (§8.7)
		if (const UEFBSettings* Settings = UEFBSettings::Get())
		{
			if (!Settings->DefaultValuesAsset.IsNull())
			{
				if (UEFBRemoteConfigDefaults* Asset = EFAssets::Resolve(Settings->DefaultValuesAsset, TEXT("Firebase.RemoteConfig")))
				{
					for (const auto& Pair : Asset->Values)
					{
						if (!Defaults.Contains(Pair.Key))
						{
							Defaults.Add(Pair.Key, Pair.Value);
						}
					}
				}
			}
		}
	}

	if (bCacheLoaded)
	{
		return;
	}
	const FString FilePath = GetCacheFilePath();
	if (FilePath.IsEmpty())
	{
		// App/ProjectId not initialized yet; retry loading disk cache once ready.
		return;
	}
	bCacheLoaded = true;
	LoadCacheFromDisk();
}

void UEFBRemoteConfigSubsystem::LoadCacheFromDisk()
{
	const FString FilePath = GetCacheFilePath();
	if (FilePath.IsEmpty() || !IFileManager::Get().FileExists(*FilePath))
	{
		return;
	}

	FString JsonStr;
	if (!FFileHelper::LoadFileToString(JsonStr, *FilePath) || JsonStr.IsEmpty())
	{
		return;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return;
	}

	Root->TryGetStringField(TEXT("etag"), LastETag);
	Root->TryGetStringField(TEXT("templateVersion"), LastTemplateVersion);

	double LastFetchUnix = 0.0;
	if (Root->TryGetNumberField(TEXT("lastFetchUtc"), LastFetchUnix) && LastFetchUnix > 0.0)
	{
		LastFetchTimeUtc = FDateTime::FromUnixTimestamp(static_cast<int64>(LastFetchUnix));
	}

	int32 ThrottleCount = 0;
	if (Root->TryGetNumberField(TEXT("consecutiveThrottleFailures"), ThrottleCount))
	{
		ConsecutiveThrottleFailures = FMath::Max(0, ThrottleCount);
	}

	double BackoffUnix = 0.0;
	if (Root->TryGetNumberField(TEXT("backoffUntilUtc"), BackoffUnix) && BackoffUnix > 0.0)
	{
		BackoffUntilUtc = FDateTime::FromUnixTimestamp(static_cast<int64>(BackoffUnix));
	}

	const TSharedPtr<FJsonObject>* ActivatedObj = nullptr;
	if (Root->TryGetObjectField(TEXT("activated"), ActivatedObj) && ActivatedObj && ActivatedObj->IsValid())
	{
		ActivatedValues.Reset();
		for (const auto& Pair : (*ActivatedObj)->Values)
		{
			FString Val;
			if (Pair.Value.IsValid() && Pair.Value->TryGetString(Val))
			{
				ActivatedValues.Add(FString(Pair.Key), Val);
			}
		}
	}
}

void UEFBRemoteConfigSubsystem::SaveCacheToDisk() const
{
	const FString FilePath = GetCacheFilePath();
	if (FilePath.IsEmpty())
	{
		return;
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("etag"), LastETag);
	Root->SetStringField(TEXT("templateVersion"), LastTemplateVersion);
	if (LastFetchTimeUtc.GetTicks() > 0)
	{
		Root->SetNumberField(TEXT("lastFetchUtc"), static_cast<double>(LastFetchTimeUtc.ToUnixTimestamp()));
	}
	Root->SetNumberField(TEXT("consecutiveThrottleFailures"), ConsecutiveThrottleFailures);
	if (BackoffUntilUtc.GetTicks() > 0)
	{
		Root->SetNumberField(TEXT("backoffUntilUtc"), static_cast<double>(BackoffUntilUtc.ToUnixTimestamp()));
	}

	const TSharedRef<FJsonObject> ActivatedObj = MakeShared<FJsonObject>();
	for (const auto& Pair : ActivatedValues)
	{
		ActivatedObj->SetStringField(Pair.Key, Pair.Value);
	}
	Root->SetObjectField(TEXT("activated"), ActivatedObj);

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	FFileHelper::SaveStringToFile(EFBCodecs::SerializeJsonObject(Root), *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void UEFBRemoteConfigSubsystem::SetDefaults(const TMap<FString, FString>& InDefaults)
{
	for (const auto& Pair : InDefaults)
	{
		Defaults.Add(Pair.Key, Pair.Value);
	}
}

FEFBError UEFBRemoteConfigSubsystem::SetCustomSignals(const TMap<FString, FString>& Signals)
{
	const FEFBError Check = EFBChecks::ValidateCustomSignals(Signals);
	if (!Check.IsOk())
	{
		return Check;
	}
	CustomSignals = Signals;
	return FEFBError::Ok(EEFBService::RemoteConfig);
}

void UEFBRemoteConfigSubsystem::EnsureInitialized(FOnFetchResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	EnsureLoadedInternal();
	DeferError(FEFBError::Ok(EEFBService::RemoteConfig), MoveTemp(OnDone));
}

double UEFBRemoteConfigSubsystem::ComputeEffectiveMinFetchIntervalSeconds(float OverrideSeconds) const
{
	const UEFBSettings* Settings = UEFBSettings::Get();
	double Interval = OverrideSeconds >= 0.f
		? static_cast<double>(OverrideSeconds)
		: (Settings ? static_cast<double>(Settings->MinimumFetchIntervalSeconds) : EFBRemoteConfigPrivate::DefaultMinFetchIntervalSeconds);

	// Shorter intervals than 12 hours are permitted only in builds with development features (§8.7).
	if (!EFBLog::IsDevFeaturesAllowed())
	{
		Interval = FMath::Max(Interval, EFBRemoteConfigPrivate::DefaultMinFetchIntervalSeconds);
	}
	return FMath::Max(0.0, Interval);
}

void UEFBRemoteConfigSubsystem::HandleClockGapOrResume()
{
	// On resume after long sleep, allow monotonic throttle/backoff to re-evaluate against UTC wall clock.
	LastFetchMonotonic = -1.0;
	BackoffUntilMonotonic = -1.0;
}

void UEFBRemoteConfigSubsystem::RecordThrottleBackoff()
{
	++ConsecutiveThrottleFailures;
	const UEFBAppSubsystem* App = GetAppSubsystem();
	const FDateTime NowUtc = App ? App->GetClock()->NowUtc() : FDateTime::UtcNow();
	const double NowMono = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();

	const double Base = FMath::Min(EFBRemoteConfigPrivate::MaxBackoffSeconds, FMath::Pow(2.0, static_cast<double>(FMath::Min(ConsecutiveThrottleFailures, 15))));
	const double JitterFactor = 0.5 + FMath::FRand(); // [0.5, 1.5] -> ±50% (§7.3)
	const double BackoffSec = FMath::Min(EFBRemoteConfigPrivate::MaxBackoffSeconds, Base * JitterFactor);
	BackoffUntilUtc = NowUtc + FTimespan::FromSeconds(BackoffSec);
	BackoffUntilMonotonic = NowMono + BackoffSec;
	SaveCacheToDisk();
}

void UEFBRemoteConfigSubsystem::ApplyFetchOutcome(const FEFBRemoteConfigFetchOutcome& Outcome)
{
	const UEFBAppSubsystem* App = GetAppSubsystem();
	LastFetchTimeUtc = App ? App->GetClock()->NowUtc() : FDateTime::UtcNow();
	LastFetchMonotonic = App ? App->GetClock()->NowMonotonicSeconds() : FPlatformTime::Seconds();
	ConsecutiveThrottleFailures = 0;
	BackoffUntilUtc = FDateTime();
	BackoffUntilMonotonic = -1.0;

	if (!Outcome.ETag.IsEmpty())
	{
		LastETag = Outcome.ETag;
	}
	if (!Outcome.TemplateVersion.IsEmpty())
	{
		LastTemplateVersion = Outcome.TemplateVersion;
	}

	// Native Fetch returns no entries until Activate. Treating that empty map as a template
	// would announce every active key as deleted. The SDK stream supplies the actual keys.
	if ((Backend && Backend->IsNativeBackend()) || Outcome.State.Equals(TEXT("NO_CHANGE"), ESearchCase::IgnoreCase))
	{
		SaveCacheToDisk();
		return;
	}

	TMap<FString, FString> NewEntries;
	if (Outcome.State.Equals(TEXT("UPDATE"), ESearchCase::IgnoreCase))
	{
		NewEntries = Outcome.Entries;
	}
	// NO_TEMPLATE or EMPTY_CONFIG => empty remote map

	TArray<FString> ChangedKeys;
	for (const auto& Pair : NewEntries)
	{
		const FString* Existing = ActivatedValues.Find(Pair.Key);
		if (!Existing || *Existing != Pair.Value)
		{
			ChangedKeys.Add(Pair.Key);
		}
	}
	for (const auto& Pair : ActivatedValues)
	{
		if (!NewEntries.Contains(Pair.Key))
		{
			ChangedKeys.Add(Pair.Key);
		}
	}
	ChangedKeys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });

	PendingValues = MoveTemp(NewEntries);
	bHasPendingValues = true;
	SaveCacheToDisk();

	if (ChangedKeys.Num() > 0)
	{
		FEFBRemoteConfigUpdatedMessage Msg;
		Msg.UpdatedKeys = ChangedKeys;
		BroadcastFirebaseMessage(EFBTags::RemoteConfigUpdated, Msg);
	}
}

void UEFBRemoteConfigSubsystem::Fetch(FOnFetchResult OnDone, float MinimumFetchIntervalOverrideSeconds)
{
	if (!ValidateGameThread(OnDone)) return;
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::RemoteConfig), MoveTemp(OnDone));
		return;
	}
	TWeakObjectPtr<UEFBRemoteConfigSubsystem> WeakThis(this);
	const uint64 Generation = BackendGeneration;
	if (!App->EnsureReadyOrQueue(EEFBService::RemoteConfig,
		[WeakThis, Generation, OnDone, MinimumFetchIntervalOverrideSeconds]()
		{
			if (auto* Self = WeakThis.Get(); Self && Self->BackendGeneration == Generation) Self->Fetch(OnDone, MinimumFetchIntervalOverrideSeconds);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::RemoteConfig));
		}, OnDone))
	{
		return;
	}

	EnsureLoadedInternal();

	// Coalesce concurrent fetches so only one network fetch runs at a time (§8.7).
	if (bFetchInFlight)
	{
		if (OnDone) PendingFetchWaiters.Add(MoveTemp(OnDone));
		return;
	}

	const FDateTime NowUtc = App->GetClock()->NowUtc();
	const double NowMono = App->GetClock()->NowMonotonicSeconds();

	// Persistent throttle backoff check using both monotonic and UTC clocks (§7.3, §8.7)
	const bool bMonoBackoff = (BackoffUntilMonotonic > 0.0 && NowMono < BackoffUntilMonotonic);
	const bool bUtcBackoff = (BackoffUntilUtc.GetTicks() > 0 && NowUtc < BackoffUntilUtc);
	if (bMonoBackoff || bUtcBackoff)
	{
		DeferError(FEFBError::Make(EEFBService::RemoteConfig, EFBResultCodes::ResourceExhausted,
			TEXT("Remote Config fetch is throttled; keeping currently active values."), true, 429, TEXT("RESOURCE_EXHAUSTED")), MoveTemp(OnDone));
		return;
	}

	// Minimum fetch interval check (§8.7)
	const double MinInterval = ComputeEffectiveMinFetchIntervalSeconds(MinimumFetchIntervalOverrideSeconds);
	if (MinInterval > 0.0)
	{
		bool bWithinInterval = false;
		if (LastFetchMonotonic >= 0.0 && (NowMono - LastFetchMonotonic) < MinInterval)
		{
			bWithinInterval = true;
		}
		else if (LastFetchTimeUtc.GetTicks() > 0 && (NowUtc - LastFetchTimeUtc).GetTotalSeconds() >= 0.0
			&& (NowUtc - LastFetchTimeUtc).GetTotalSeconds() < MinInterval)
		{
			bWithinInterval = true;
		}
		if (bWithinInterval)
		{
			// Firebase SDK semantics: within min fetch interval returns cached result immediately (Ok, no network fetch).
			DeferError(FEFBError::Ok(EEFBService::RemoteConfig), MoveTemp(OnDone));
			return;
		}
	}

	TSharedPtr<IEFBRemoteConfigBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::RemoteConfig), MoveTemp(OnDone));
		return;
	}

	const UEFBSettings* Settings = UEFBSettings::Get();
	const float FetchTimeout = Settings ? Settings->FetchTimeoutSeconds : 60.f;
	const FString LangCode = App->GetEffectiveLanguageCode();
	const FString PrevETag = LastETag;
	const TMap<FString, FString> SignalsCopy = CustomSignals;

	if (OnDone) PendingFetchWaiters.Add(MoveTemp(OnDone));
	bFetchInFlight = true;

	auto OnBackendFetched = [WeakThis, Generation](const FEFBError& FetchErr, const FEFBRemoteConfigFetchOutcome& Outcome)
	{
		UEFBRemoteConfigSubsystem* Inner = WeakThis.Get();
		if (!Inner || !Inner->ServiceCore->IsAlive() || Inner->BackendGeneration != Generation) return;
		if (!FetchErr.IsOk())
		{
			Inner->bFetchInFlight = false;
			if (FetchErr.HttpStatus == 429 || FetchErr.HttpStatus == 500 || FetchErr.HttpStatus == 503 || FetchErr.HttpStatus == 504
				|| FetchErr.HasCode(EFBResultCodes::QuotaExceeded) || FetchErr.HasCode(EFBResultCodes::ResourceExhausted))
			{
				Inner->RecordThrottleBackoff();
			}
			Inner->FlushFetchWaiters(FetchErr);
			return;
		}
		Inner->ApplyFetchOutcome(Outcome);
		// A RemoteConfigUpdated subscriber may have replaced the backend.
		if (Inner->BackendGeneration != Generation) return;
		Inner->bFetchInFlight = false;
		Inner->FlushFetchWaiters(FEFBError::Ok(EEFBService::RemoteConfig));
	};

	// Native C++ SDK manages its own Installations token internally; skip REST Installations on Native.
	if (BE->IsNativeBackend())
	{
		BE->Fetch(FString(), FString(), PrevETag, LangCode, SignalsCopy, FetchTimeout, MoveTemp(OnBackendFetched));
		return;
	}

	UGameInstance* GI = GetGameInstance();
	UEFBInstallationsSubsystem* Installations = GI ? GI->GetSubsystem<UEFBInstallationsSubsystem>() : nullptr;
	if (!Installations)
	{
		const FEFBError Err = FEFBError::NotConfigured(EEFBService::RemoteConfig, TEXT("Installations subsystem unavailable for Remote Config fetch."));
		DeferError(Err, [WeakThis, Generation](const FEFBError& E)
		{
			if (auto* Self = WeakThis.Get(); Self && Self->BackendGeneration == Generation)
			{
				Self->bFetchInFlight = false;
				Self->FlushFetchWaiters(E);
			}
		});
		return;
	}

	Installations->GetInstallationIdAndToken(false, [WeakThis, Generation, BE, PrevETag, LangCode, SignalsCopy, FetchTimeout, OnBackendFetched = MoveTemp(OnBackendFetched)](
		const FEFBError& FisErr, const FString& Fid, const FString& FisToken) mutable
	{
		UEFBRemoteConfigSubsystem* Self = WeakThis.Get();
		if (!Self || !Self->ServiceCore->IsAlive() || Self->BackendGeneration != Generation) return;
		if (!FisErr.IsOk())
		{
			Self->bFetchInFlight = false;
			Self->FlushFetchWaiters(FisErr);
			return;
		}
		BE->Fetch(Fid, FisToken, PrevETag, LangCode, SignalsCopy, FetchTimeout, MoveTemp(OnBackendFetched));
	});
}

void UEFBRemoteConfigSubsystem::Activate(FOnActivateResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, false); })) return;
	EnsureLoadedInternal();

	TSharedPtr<IEFBRemoteConfigBackend> BE = GetOrCreateBackend();
	if (BE.IsValid() && BE->IsNativeBackend())
	{
		TWeakObjectPtr<UEFBRemoteConfigSubsystem> WeakThis(this);
		BE->ActivateNative([WeakThis, Generation = BackendGeneration, OnDone = MoveTemp(OnDone)](const FEFBError& Err, bool bChanged, const TMap<FString, FString>& Entries) mutable
		{
			UEFBRemoteConfigSubsystem* Self = WeakThis.Get();
			if (!Self || !Self->ServiceCore->IsAlive()) return;
			if (Self->BackendGeneration != Generation)
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::RemoteConfig), false);
				return;
			}
			if (!Err.IsOk())
			{
				if (OnDone) OnDone(Err, false);
				return;
			}
			// Another game instance can already have activated the process-wide SDK template.
			Self->ActivatedValues = Entries;
			Self->PendingValues.Reset();
			Self->bHasPendingValues = false;
			Self->SaveCacheToDisk();

			FEFBRemoteConfigActivatedMessage Msg;
			Msg.bChanged = bChanged;
			Self->BroadcastFirebaseMessage(EFBTags::RemoteConfigActivated, Msg);
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::RemoteConfig), bChanged);
		});
		return;
	}

	bool bChanged = false;
	if (bHasPendingValues)
	{
		if (PendingValues.Num() != ActivatedValues.Num())
		{
			bChanged = true;
		}
		else
		{
			for (const auto& Pair : PendingValues)
			{
				const FString* Existing = ActivatedValues.Find(Pair.Key);
				if (!Existing || *Existing != Pair.Value)
				{
					bChanged = true;
					break;
				}
			}
		}

		ActivatedValues = MoveTemp(PendingValues);
		PendingValues.Reset();
		bHasPendingValues = false;
		SaveCacheToDisk();

		FEFBRemoteConfigActivatedMessage Msg;
		Msg.bChanged = bChanged;
		BroadcastFirebaseMessage(EFBTags::RemoteConfigActivated, Msg);
	}

	DeferError(FEFBError::Ok(EEFBService::RemoteConfig), [bChanged, OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
	{
		if (OnDone) OnDone(E, bChanged);
	});
}

void UEFBRemoteConfigSubsystem::FetchAndActivate(FOnActivateResult OnDone, float MinimumFetchIntervalOverrideSeconds)
{
	TWeakObjectPtr<UEFBRemoteConfigSubsystem> WeakObj(this);
	Fetch([WeakObj, OnDone = MoveTemp(OnDone)](const FEFBError& FetchErr) mutable
	{
		UEFBRemoteConfigSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (!FetchErr.IsOk())
		{
			if (OnDone) OnDone(FetchErr, false);
			return;
		}
		Self->Activate(MoveTemp(OnDone));
	}, MinimumFetchIntervalOverrideSeconds);
}

void UEFBRemoteConfigSubsystem::GetValueWithSource(const FString& Key, FString& OutValue, EEFBValueSource& OutSource) const
{
	const_cast<UEFBRemoteConfigSubsystem*>(this)->EnsureLoadedInternal();

	if (const FString* RemoteVal = ActivatedValues.Find(Key))
	{
		OutValue = *RemoteVal;
		OutSource = EEFBValueSource::Remote;
		return;
	}
	if (const FString* DefVal = Defaults.Find(Key))
	{
		OutValue = *DefVal;
		OutSource = EEFBValueSource::Default;
		return;
	}
	OutValue.Empty();
	OutSource = EEFBValueSource::Static;
}

bool UEFBRemoteConfigSubsystem::GetBool(const FString& Key, bool DefaultValue) const
{
	FString Raw;
	EEFBValueSource Source = EEFBValueSource::Static;
	GetValueWithSource(Key, Raw, Source);
	if (Source == EEFBValueSource::Static)
	{
		return DefaultValue;
	}
	const FString Lower = Raw.TrimStartAndEnd().ToLower();
	if (Lower == TEXT("1") || Lower == TEXT("true") || Lower == TEXT("t") || Lower == TEXT("yes") || Lower == TEXT("y") || Lower == TEXT("on"))
	{
		return true;
	}
	if (Lower == TEXT("0") || Lower == TEXT("false") || Lower == TEXT("f") || Lower == TEXT("no") || Lower == TEXT("n") || Lower == TEXT("off") || Lower.IsEmpty())
	{
		return false;
	}
	return DefaultValue;
}

int64 UEFBRemoteConfigSubsystem::GetInt64(const FString& Key, int64 DefaultValue) const
{
	FString Raw;
	EEFBValueSource Source = EEFBValueSource::Static;
	GetValueWithSource(Key, Raw, Source);
	if (Source == EEFBValueSource::Static)
	{
		return DefaultValue;
	}
	const FString Trimmed = Raw.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return DefaultValue;
	}
	TCHAR* EndPtr = nullptr;
	const int64 Parsed = FCString::Strtoi64(*Trimmed, &EndPtr, 10);
	return (EndPtr != *Trimmed && EndPtr && *EndPtr == TEXT('\0')) ? Parsed : DefaultValue;
}

double UEFBRemoteConfigSubsystem::GetDouble(const FString& Key, double DefaultValue) const
{
	FString Raw;
	EEFBValueSource Source = EEFBValueSource::Static;
	GetValueWithSource(Key, Raw, Source);
	if (Source == EEFBValueSource::Static)
	{
		return DefaultValue;
	}
	const FString Trimmed = Raw.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return DefaultValue;
	}
	double Parsed = 0.0;
	return (LexTryParseString(Parsed, *Trimmed) && FMath::IsFinite(Parsed)) ? Parsed : DefaultValue;
}

FString UEFBRemoteConfigSubsystem::GetString(const FString& Key, const FString& DefaultValue) const
{
	FString Raw;
	EEFBValueSource Source = EEFBValueSource::Static;
	GetValueWithSource(Key, Raw, Source);
	return Source == EEFBValueSource::Static ? DefaultValue : Raw;
}

TArray<uint8> UEFBRemoteConfigSubsystem::GetBytes(const FString& Key) const
{
	FString Raw;
	EEFBValueSource Source = EEFBValueSource::Static;
	GetValueWithSource(Key, Raw, Source);
	TArray<uint8> Out;
	if (Source == EEFBValueSource::Static || Raw.IsEmpty())
	{
		return Out;
	}
	const FTCHARToUTF8 Utf8(*Raw);
	Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	return Out;
}

TSharedPtr<FJsonObject> UEFBRemoteConfigSubsystem::GetJsonObject(const FString& Key) const
{
	FString Raw;
	EEFBValueSource Source = EEFBValueSource::Static;
	GetValueWithSource(Key, Raw, Source);
	if (Source == EEFBValueSource::Static || Raw.IsEmpty())
	{
		return nullptr;
	}
	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
	{
		return Obj;
	}
	return nullptr;
}

TArray<FString> UEFBRemoteConfigSubsystem::GetKeysByPrefix(const FString& Prefix) const
{
	const_cast<UEFBRemoteConfigSubsystem*>(this)->EnsureLoadedInternal();
	TSet<FString> Matched;
	for (const auto& Pair : Defaults)
	{
		if (Prefix.IsEmpty() || Pair.Key.StartsWith(Prefix))
		{
			Matched.Add(Pair.Key);
		}
	}
	for (const auto& Pair : ActivatedValues)
	{
		if (Prefix.IsEmpty() || Pair.Key.StartsWith(Prefix))
		{
			Matched.Add(Pair.Key);
		}
	}
	TArray<FString> Result = Matched.Array();
	Result.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
	return Result;
}
