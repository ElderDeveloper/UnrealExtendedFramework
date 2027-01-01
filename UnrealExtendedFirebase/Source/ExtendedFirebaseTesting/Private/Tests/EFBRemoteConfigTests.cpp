// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "EFBBlueprintTestHelper.h"
#include "EFBMessages.h"
#include "EFBRemoteConfigSubsystem.h"
#include "EFBSettings.h"
#include "EFBTags.h"
#include "EFBTestHarness.h"
#include "Http/EFHttpMock.h"
#include "Listeners/EFBListenerActions.h"
#include "Messages/EFMessageSubsystem.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#endif

namespace
{
	class FTestRemoteConfigStream final : public IEFBRemoteConfigBackend
	{
	public:
		int32 Starts = 0;
		int32 Stops = 0;
		int32 Fetches = 0;
		int32 Activations = 0;
		bool bSupported = true;
		bool bFailRegistration = false;
		bool bDelayFetch = false;
		TFunction<void(const FEFBError&, const FEFBRemoteConfigFetchOutcome&)> CompleteFetch;
		FOnConfigUpdate Notify;

		virtual bool IsNativeBackend() const override { return true; }

		virtual FEFBBackendCapabilities GetCapabilities() const override
		{
			FEFBBackendCapabilities Caps;
			Caps.bSupportsRealtimeConfig = bSupported;
			return Caps;
		}

		virtual FEFBListenerHandle ListenForUpdates(FOnConfigUpdate OnUpdate) override
		{
			++Starts;
			if (bFailRegistration) return {};
			Notify = MoveTemp(OnUpdate);
			// Keep the callback to simulate events racing with removal.
			return FEFBListenerHandle([this]() { ++Stops; });
		}

		virtual void Fetch(const FString&, const FString&, const FString&, const FString&,
			const TMap<FString, FString>&, float, TFunction<void(const FEFBError&, const FEFBRemoteConfigFetchOutcome&)> Done) override
		{
			++Fetches;
			if (bDelayFetch)
			{
				CompleteFetch = MoveTemp(Done);
				return;
			}
			FEFBRemoteConfigFetchOutcome Outcome;
			Outcome.State = TEXT("UPDATE");
			Done(FEFBError::Ok(EEFBService::RemoteConfig), Outcome);
		}

		virtual void ActivateNative(TFunction<void(const FEFBError&, bool, const TMap<FString, FString>&)> Done) override
		{
			++Activations;
			Done(FEFBError::Ok(EEFBService::RemoteConfig), true, {{TEXT("mode"), TEXT("new")}});
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBRemoteConfigReplacementTest,
	"UnrealExtendedFirebase.Client.RemoteConfigBackendReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRemoteConfigReplacementTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	auto* Config = Env.Get<UEFBRemoteConfigSubsystem>();
	if (!TestNotNull(TEXT("Config"), Config)) return false;
	auto First = MakeShared<FTestRemoteConfigStream>();
	auto Second = MakeShared<FTestRemoteConfigStream>();
	First->bDelayFetch = Second->bDelayFetch = true;
	Config->SetBackend(First);
	Config->ResetCacheForTesting();
	int32 Cancelled = 0;
	int32 Completed = 0;
	auto Replacement = [&](const FEFBError& Error)
	{
		TestTrue(TEXT("Replacement succeeds"), Error.IsOk());
		++Completed;
	};
	Config->Fetch([&](const FEFBError& Error)
	{
		TestTrue(TEXT("First fetch cancelled"), Error.HasCode(EFBResultCodes::Cancelled));
		++Cancelled;
		Config->Fetch(Replacement);
	});
	Config->FetchAndActivate([&](const FEFBError& Error, bool bChanged)
	{
		TestTrue(TEXT("Coalesced activation cancelled"), Error.HasCode(EFBResultCodes::Cancelled) && !bChanged);
		++Cancelled;
	});
	Config->SetBackend(First);
	TestEqual(TEXT("Same backend keeps the pending operation"), Cancelled, 0);
	Config->SetBackend(Second);
	TestEqual(TEXT("Both old waiters completed once"), Cancelled, 2);
	Config->Fetch(Replacement);
	TestEqual(TEXT("Reentrant fetch and new waiter coalesce"), Second->Fetches, 1);
	if (!TestTrue(TEXT("Both delayed requests started"), First->CompleteFetch && Second->CompleteFetch)) return false;
	FEFBRemoteConfigFetchOutcome Outcome;
	Outcome.State = TEXT("UPDATE");
	Outcome.ETag = TEXT("stale");
	First->CompleteFetch(FEFBError::Ok(EEFBService::RemoteConfig), Outcome);
	TestTrue(TEXT("Old reply cannot update the cache"), Config->GetLastETag().IsEmpty());
	TestEqual(TEXT("Old reply cannot flush new waiters"), Completed, 0);
	TestEqual(TEXT("Old reply cannot activate the replacement"), Second->Activations, 0);
	Outcome.ETag = TEXT("fresh");
	Second->CompleteFetch(FEFBError::Ok(EEFBService::RemoteConfig), Outcome);
	TestEqual(TEXT("Only current response applies"), Config->GetLastETag(), Outcome.ETag);
	TestEqual(TEXT("Both new waiters completed"), Completed, 2);
	Config->ResetCacheForTesting();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBRemoteConfigStreamTest,
	"UnrealExtendedFirebase.Client.RealtimeRemoteConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRemoteConfigStreamTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	TGuardValue<bool> Broadcast(GetMutableDefault<UEFBSettings>()->bBroadcastMessages, true);
	FEFBTestGameInstance Env;
	auto* Config = Env.Get<UEFBRemoteConfigSubsystem>();
	auto* App = Env.Get<UEFBAppSubsystem>();
	auto* Bus = Env.Get<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Config"), Config) || !TestNotNull(TEXT("App"), App) || !TestNotNull(TEXT("Messages"), Bus)) return false;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const auto* UpdateContract = EFMessages::Find(EFBTags::RemoteConfigUpdated.GetTag().GetTagName());
	TestTrue(TEXT("Updated keys stay local"), UpdateContract && UpdateContract->AnalyticsFields.IsEmpty() &&
		UpdateContract->Accepts(FEFBRemoteConfigUpdatedMessage::StaticStruct()));
	const auto* PushContract = EFMessages::Find(EFBTags::MessagingMessageReceived.GetTag().GetTagName());
	TestTrue(TEXT("Push contents stay local"), PushContract && PushContract->AnalyticsFields.IsEmpty() &&
		PushContract->Accepts(FEFBMessagingReceivedMessage::StaticStruct()));
#endif
	const int32 Baseline = App->GetActiveListenerCount();
	auto Stream = MakeShared<FTestRemoteConfigStream>();
	Config->SetBackend(Stream);
	Config->ResetCacheForTesting();
	Config->SetDefaults({{TEXT("mode"), TEXT("old")}});
	TestTrue(TEXT("Native capability before fetching"), Config->GetCapabilities().bSupportsRealtimeConfig);
	TestEqual(TEXT("Listening is opt-in"), Stream->Starts, 0);
	int32 Updates = 0;
	int32 Activations = 0;
	Bus->RegisterListener(EFBTags::RemoteConfigUpdated, [&](FGameplayTag, const FInstancedStruct& Payload)
	{
		++Updates;
		const auto* Msg = Payload.GetPtr<FEFBRemoteConfigUpdatedMessage>();
		if (TestNotNull(TEXT("Updated payload"), Msg))
			TestEqual(TEXT("Changed keys"), FString::Join(Msg->UpdatedKeys, TEXT(",")), FString(TEXT("mode,z")));
	});
	Bus->RegisterListener(EFBTags::RemoteConfigActivated, [&](FGameplayTag, const FInstancedStruct& Payload)
	{
		const auto* Msg = Payload.GetPtr<FEFBRemoteConfigActivatedMessage>();
		if (Msg && Msg->bChanged) ++Activations;
	});

	int32 Calls = 0;
	FEFBListenerHandle First;
	First = Config->ListenForUpdates(nullptr, [&](const FEFBError& Error, const TArray<FString>& Keys)
	{
		TestTrue(TEXT("Delivery on game thread"), IsInGameThread());
		TestTrue(TEXT("Worker success"), Error.IsOk());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		const auto* Current = Bus->GetCurrentMessage();
		TestTrue(TEXT("SDK success delivered inside Foundation"), Current && Current->Channel == EFBTags::RemoteConfigUpdated);
#endif
		TestEqual(TEXT("Keys sorted and unique"), FString::Join(Keys, TEXT(",")), FString(TEXT("mode,z")));
		++Calls;
		First.Remove();
	});
	int32 Errors = 0;
	int32 Successes = 0;
	FEFBListenerHandle Second;
	Second = Config->ListenForUpdates(nullptr, [&](const FEFBError& Error, const TArray<FString>& Keys)
	{
		if (!Error.IsOk())
		{
			++Errors;
			TestTrue(TEXT("Mapped SDK stream error"), Error.HasCode(EFBResultCodes::Unavailable));
			TestFalse(TEXT("Invalid before terminal callback"), Second.IsValid());
			TestTrue(TEXT("Terminal error has no keys"), Keys.IsEmpty());
		}
		else ++Successes;
	});
	TestEqual(TEXT("One SDK registration"), Stream->Starts, 1);
	const auto Ok = FEFBError::Ok(EEFBService::RemoteConfig);
	if (!TestTrue(TEXT("Registered callback"), !!Stream->Notify)) return false;
	Async(EAsyncExecution::Thread, [Notify = Stream->Notify, Ok]() { Notify(Ok, {TEXT("z"), TEXT("mode"), TEXT("z")}); }).Wait();
	TestEqual(TEXT("Worker delivery deferred"), Calls, 0);
	Env.PumpTicks(3);
	TestEqual(TEXT("Delivered once"), Calls, 1);
	TestEqual(TEXT("One global update for both listeners"), Updates, 1);
	TestFalse(TEXT("Reentrant removal"), First.IsValid());
	TestEqual(TEXT("Remaining listener keeps stream alive"), Stream->Stops, 0);
	TestEqual(TEXT("No redundant SDK fetch"), Stream->Fetches, 0);
	TestEqual(TEXT("No auto-activation"), Stream->Activations, 0);
	TestEqual(TEXT("Values unchanged"), Config->GetString(TEXT("mode")), FString(TEXT("old")));
	Config->Activate([&](const FEFBError& Error, bool bChanged) { TestTrue(TEXT("Explicit activation"), Error.IsOk() && bChanged); });
	Env.PumpTicks(3);
	TestEqual(TEXT("One activated message"), Activations, 1);
	TestEqual(TEXT("New value visible"), Config->GetString(TEXT("mode")), FString(TEXT("new")));
	Config->Fetch([&](const FEFBError& Error) { TestTrue(TEXT("Manual fetch succeeded"), Error.IsOk()); });
	Env.PumpTicks(3);
	TestEqual(TEXT("Manual fetch ran"), Stream->Fetches, 1);
	TestEqual(TEXT("Native fetch does not announce spurious deletions"), Updates, 1);

	TestEqual(TEXT("One delivery per subscriber"), Successes, 1);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	FEFBRemoteConfigUpdatedMessage Fetch;
	Fetch.UpdatedKeys = { TEXT("mode"), TEXT("z") };
	Bus->PublishFrom(Config, EFBTags::RemoteConfigUpdated, Fetch);
	TestEqual(TEXT("Same-source fetch visible to ordinary observers"), Updates, 2);
	TestEqual(TEXT("Fetch is not a native stream notification"), Successes, 1);
#endif
	const int32 BeforePrivate = Updates;
	GetMutableDefault<UEFBSettings>()->bBroadcastMessages = false;
	Stream->Notify(Ok, {TEXT("private")});
	Env.PumpTicks(3);
	TestEqual(TEXT("Opt-out keeps SDK callback"), Successes, 2);
	TestEqual(TEXT("Opt-out blocks shared delivery"), Updates, BeforePrivate);
	GetMutableDefault<UEFBSettings>()->bBroadcastMessages = true;

	const auto OldCallback = Stream->Notify;
	Stream->Notify(EFBErrorMapper::FromNativeCode(EEFBService::RemoteConfig, 1, FString()), {});
	Stream->Notify(Ok, {TEXT("late")});
	Env.PumpTicks(3);
	TestEqual(TEXT("One terminal error"), Errors, 1);
	TestEqual(TEXT("Closed native listener"), Stream->Stops, 1);
	TestEqual(TEXT("No delivery after terminal error"), Updates, BeforePrivate);

	UObject* Owner = NewObject<UEFBTestBlueprintReceiver>();
	auto CountUnexpected = [&](const FEFBError&, const TArray<FString>&) { ++Calls; };
	auto Owned = Config->ListenForUpdates(Owner, CountUnexpected);
	Owner->MarkAsGarbage();
	Env.PumpTicks(6);
	TestFalse(TEXT("Owner destruction detaches idle listener"), Owned.IsValid());
	auto Removed = Config->ListenForUpdates(nullptr, CountUnexpected);
	Stream->Notify(Ok, {TEXT("removed")});
	Removed.Remove();
	int32 Cancellations = 0;
	auto OnCancelled = [&](const FEFBError& Error, const TArray<FString>&)
	{
		TestTrue(TEXT("Cancelled on session end"), Error.HasCode(EFBResultCodes::Cancelled));
		++Cancellations;
	};
	auto Session = Config->ListenForUpdates(nullptr, OnCancelled);
	OldCallback(Ok, {TEXT("stale")});
	Env.PumpTicks(3);
	TestEqual(TEXT("No delivery to previous subscriptions"), Calls, 1);
	TestEqual(TEXT("New subscription ignores stale events"), Cancellations, 0);
	App->NotifyBeforeSignOut(false);
	TestFalse(TEXT("Sign-out invalidates handle"), Session.IsValid());
	TestEqual(TEXT("Listener count restored"), App->GetActiveListenerCount(), Baseline);
	auto Last = Config->ListenForUpdates(nullptr, OnCancelled);
	Stream->Notify(Ok, {TEXT("shutdown")});
	Config->ResetCacheForTesting();
	Env.Shutdown();
	Env.PumpTicks(3);
	TestFalse(TEXT("Shutdown invalidates handle"), Last.IsValid());
	TestEqual(TEXT("Exactly one cancellation per session"), Cancellations, 2);
	TestEqual(TEXT("Each registration detached once"), Stream->Stops, Stream->Starts);
	TestEqual(TEXT("No stale Foundation messages"), Updates, BeforePrivate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBRemoteConfigBlueprintStreamTest,
	"UnrealExtendedFirebase.Blueprints.RemoteConfigUpdates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBRemoteConfigBlueprintStreamTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	auto* Config = Env.Get<UEFBRemoteConfigSubsystem>();
	if (!TestNotNull(TEXT("Config"), Config)) return false;
	auto* Owner = NewObject<UEFBTestBlueprintReceiver>();
	auto Listen = [&]()
	{
		auto* Action = UEFBListenRemoteConfigUpdatesAction::ListenToRemoteConfigUpdates(Env.GameInstance, Owner);
		Action->OnUpdated.AddDynamic(Owner, &UEFBTestBlueprintReceiver::HandleConfigUpdated);
		Action->OnFailure.AddDynamic(Owner, &UEFBTestBlueprintReceiver::HandleFailure);
		Action->Activate();
		return Action;
	};
	auto* Rest = Listen();
	TestEqual(TEXT("REST errors are deferred"), Owner->FailureCount, 0);
	Env.PumpTicks(3);
	TestFalse(TEXT("REST listener ends"), Rest->IsActive());
	TestTrue(TEXT("REST unavailable"), Owner->LastError.HasCode(EFBResultCodes::NotAvailable));
	auto Stream = MakeShared<FTestRemoteConfigStream>();
	Stream->bSupported = false;
	Config->SetBackend(Stream);
	Listen();
	Env.PumpTicks(3);
	TestEqual(TEXT("Desktop SDK never called"), Stream->Starts, 0);
	Stream->bSupported = true;
	Stream->bFailRegistration = true;
	Listen();
	Env.PumpTicks(3);
	TestEqual(TEXT("One failure per unavailable listener"), Owner->FailureCount, 3);
	Stream->bFailRegistration = false;
	auto* Action = Listen();
	if (!TestTrue(TEXT("Registered callback"), !!Stream->Notify)) return false;
	const auto Ok = FEFBError::Ok(EEFBService::RemoteConfig);
	Stream->Notify(Ok, {TEXT("theme")});
	Env.PumpTicks(3);
	TestEqual(TEXT("Blueprint key pin"), Owner->LastString, FString(TEXT("theme")));
	Stream->Notify(Ok, {TEXT("after")});
	Action->Cancel();
	Env.PumpTicks(3);
	TestEqual(TEXT("No queued updates after Cancel"), Owner->ListenerUpdateCount, 1);
	TestEqual(TEXT("Cancel is silent"), Owner->FailureCount, 3);
	TestEqual(TEXT("Blueprint detached listener"), Stream->Stops, 1);
	return true;
}
#endif
