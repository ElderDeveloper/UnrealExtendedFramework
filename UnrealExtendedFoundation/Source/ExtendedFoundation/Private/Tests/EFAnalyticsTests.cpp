// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Analytics/EFAnalyticsSinks.h"
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Http/EFHttpMock.h"
#include "Json/EFJsonLibrary.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"
#include "EFTestMessageTypes.h"

namespace EFAnalyticsTestPrivate
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Forwarded, "Extended.Test.Analytics");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ForwardedKill, "Extended.Test.Analytics.Kill");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ForwardedPrivate, "Extended.Test.Analytics.Private");

	/** Collects what it receives; can pretend not to be ready. */
	class FTestSink final : public IEFAnalyticsSink
	{
	public:
		virtual FName GetSinkName() const override { return Name; }
		virtual bool IsReady() const override { return bReady; }
		virtual void SendEvents(const TArray<FEFAnalyticsEvent>& Events) override
		{
			Received.Append(Events);
			++Batches;
			if (OnSend) OnSend();
		}
		virtual void DiscardPending() override
		{
			++Discards;
			if (OnDiscard) OnDiscard();
		}

		const FEFAnalyticsEvent* Find(const FString& EventName) const
		{
			return Received.FindByPredicate([&EventName](const FEFAnalyticsEvent& Event) { return Event.Name == EventName; });
		}

		FName Name = TEXT("Test");
		TFunction<void()> OnSend;
		TFunction<void()> OnDiscard;
		bool bReady = true;
		TArray<FEFAnalyticsEvent> Received;
		int32 Batches = 0;
		int32 Discards = 0;
	};

	/** Analytics settings for a test, restored afterwards. Real back-end sinks are kept out. */
	struct FScopedAnalyticsTestSettings
	{
		FScopedAnalyticsTestSettings(bool bRequireConsent, const FString& HttpEndpoint)
		{
			UEFAnalyticsSettings* Settings = GetMutableDefault<UEFAnalyticsSettings>();
			Saved.bEnabled = Settings->bEnabled;
			Saved.bRequireConsent = Settings->bRequireConsent;
			Saved.bRememberConsent = Settings->bRememberConsent;
			Saved.FlushIntervalSeconds = Settings->FlushIntervalSeconds;
			Saved.MaxBatchSize = Settings->MaxBatchSize;
			Saved.bRecordSessionEvents = Settings->bRecordSessionEvents;
			Saved.bIncludeBuildAttributes = Settings->bIncludeBuildAttributes;
			Saved.ForwardedMessageChannels = Settings->ForwardedMessageChannels;
			Saved.DisabledSinks = Settings->DisabledSinks;
			Saved.bLogSink = Settings->bLogSink;
			Saved.bFileSink = Settings->bFileSink;
			Saved.HttpEndpoint = Settings->HttpEndpoint;
			Saved.HttpHeaders = Settings->HttpHeaders;
			Saved.HttpMaxRetries = Settings->HttpMaxRetries;
			Saved.bPersistUnsentHttpBatches = Settings->bPersistUnsentHttpBatches;

			Settings->bEnabled = true;
			Settings->bRequireConsent = bRequireConsent;
			Settings->bRememberConsent = false;
			Settings->FlushIntervalSeconds = 3600.f;
			Settings->MaxBatchSize = 50;
			Settings->bRecordSessionEvents = true;
			Settings->bIncludeBuildAttributes = true;
			Settings->ForwardedMessageChannels = { Forwarded.GetTag() };
			Settings->DisabledSinks = { FName(TEXT("PlayFab")) };
			Settings->bLogSink = false;
			Settings->bFileSink = false;
			Settings->HttpEndpoint = HttpEndpoint;
			Settings->HttpHeaders.Reset();
			Settings->HttpMaxRetries = 0;
			Settings->bPersistUnsentHttpBatches = false;
		}

		~FScopedAnalyticsTestSettings()
		{
			UEFAnalyticsSettings* Settings = GetMutableDefault<UEFAnalyticsSettings>();
			Settings->bEnabled = Saved.bEnabled;
			Settings->bRequireConsent = Saved.bRequireConsent;
			Settings->bRememberConsent = Saved.bRememberConsent;
			Settings->FlushIntervalSeconds = Saved.FlushIntervalSeconds;
			Settings->MaxBatchSize = Saved.MaxBatchSize;
			Settings->bRecordSessionEvents = Saved.bRecordSessionEvents;
			Settings->bIncludeBuildAttributes = Saved.bIncludeBuildAttributes;
			Settings->ForwardedMessageChannels = Saved.ForwardedMessageChannels;
			Settings->DisabledSinks = Saved.DisabledSinks;
			Settings->bLogSink = Saved.bLogSink;
			Settings->bFileSink = Saved.bFileSink;
			Settings->HttpEndpoint = Saved.HttpEndpoint;
			Settings->HttpHeaders = Saved.HttpHeaders;
			Settings->HttpMaxRetries = Saved.HttpMaxRetries;
			Settings->bPersistUnsentHttpBatches = Saved.bPersistUnsentHttpBatches;
		}

		struct FSaved
		{
			bool bEnabled = true;
			bool bRequireConsent = false;
			bool bRememberConsent = true;
			float FlushIntervalSeconds = 15.f;
			int32 MaxBatchSize = 50;
			bool bRecordSessionEvents = true;
			bool bIncludeBuildAttributes = true;
			TArray<FGameplayTag> ForwardedMessageChannels;
			TArray<FName> DisabledSinks;
			bool bLogSink = false;
			bool bFileSink = false;
			FString HttpEndpoint;
			TMap<FString, FString> HttpHeaders;
			int32 HttpMaxRetries = 2;
			bool bPersistUnsentHttpBatches = true;
		} Saved;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAnalyticsConsentTest, "ExtendedFoundation.Analytics.ConsentAndBatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAnalyticsConsentTest::RunTest(const FString& Parameters)
{
	using namespace EFAnalyticsTestPrivate;

	FScopedAnalyticsTestSettings Settings(/*bRequireConsent*/ true, FString());
	EFTest::FScopedGameInstance Game;
	UEFAnalyticsSubsystem* Analytics = Game.GetSubsystem<UEFAnalyticsSubsystem>();
	UEFMessageSubsystem* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("the analytics subsystem exists"), Analytics) || !TestNotNull(TEXT("the message subsystem exists"), Messages))
	{
		return false;
	}

	const TSharedRef<FTestSink> Sink = MakeShared<FTestSink>();
	Analytics->AddSink(Sink);
	TestTrue(TEXT("consent starts unknown when it is required"), Analytics->GetConsent() == EEFAnalyticsConsent::Unknown);
	TestFalse(TEXT("nothing is collected before consent"), Analytics->IsCollecting());

	Analytics->SetGlobalAttribute(TEXT("mode"), TEXT("test"));
	TMap<FString, FString> LevelAttributes;
	LevelAttributes.Add(TEXT("level"), TEXT("Intro"));
	Analytics->RecordEvent(TEXT("  level_started "), LevelAttributes);
	Analytics->Flush();
	TestEqual(TEXT("events wait for consent"), Sink->Received.Num(), 0);
	TestTrue(TEXT("but are shown to debug UI"), Analytics->GetRecentEvents().ContainsByPredicate([](const FEFAnalyticsEvent& Event) { return Event.Name == TEXT("level_started"); }));

	Analytics->SetConsent(EEFAnalyticsConsent::Granted);
	const FEFAnalyticsEvent* SessionStart = Sink->Find(TEXT("session_start"));
	const FEFAnalyticsEvent* Level = Sink->Find(TEXT("level_started"));
	if (TestNotNull(TEXT("granting consent delivers what waited, session_start included"), SessionStart) && TestNotNull(TEXT("and the trimmed level_started"), Level))
	{
		TestEqual(TEXT("event attributes are kept"), Level->Attributes.FindRef(TEXT("level")), FString(TEXT("Intro")));
		TestEqual(TEXT("global attributes are added"), Level->Attributes.FindRef(TEXT("mode")), FString(TEXT("test")));
		TestTrue(TEXT("build attributes are added"), Level->Attributes.Contains(TEXT("platform")) && Level->Attributes.Contains(TEXT("config")));
		TestEqual(TEXT("events carry the session id"), Level->SessionId, Analytics->GetSessionId());
		TestTrue(TEXT("sequence numbers count up"), SessionStart->Sequence < Level->Sequence);
	}

	// A message on a forwarded channel becomes an event named after the channel.
	Messages->bRequireRegisteredChannels = false;
	FEFTestMessage Kill;
	Kill.Value = 3;
	Kill.Label = TEXT("orc");
	Messages->BroadcastMessage(ForwardedKill.GetTag(), Kill);
	Analytics->Flush();
	if (const FEFAnalyticsEvent* ForwardedEvent = Sink->Find(TEXT("Extended.Test.Analytics.Kill")))
	{
		TestEqual(TEXT("whole numbers are written without a fraction"), ForwardedEvent->Attributes.FindRef(TEXT("value")), FString(TEXT("3")));
		TestEqual(TEXT("text fields are kept"), ForwardedEvent->Attributes.FindRef(TEXT("label")), FString(TEXT("orc")));
	}
	else
	{
		AddError(TEXT("a message on a forwarded channel was not recorded"));
	}

	// A sink that is not ready keeps its events until it is.
	Sink->bReady = false;
	Analytics->RecordEvent(TEXT("waiting"), TMap<FString, FString>());
	Analytics->Flush();
	TestNull(TEXT("a sink that is not ready receives nothing"), Sink->Find(TEXT("waiting")));
	TestEqual(TEXT("its event waits"), Analytics->GetPendingEventCount(), 1);
	Sink->bReady = true;
	Analytics->Flush();
	TestNotNull(TEXT("it is delivered once the sink is ready"), Sink->Find(TEXT("waiting")));

	// Denying consent discards and stops collection.
	Analytics->SetConsent(EEFAnalyticsConsent::Denied);
	TestEqual(TEXT("sinks are told to discard what they hold"), Sink->Discards, 1);
	Analytics->RecordEvent(TEXT("after_denied"), TMap<FString, FString>());
	Analytics->Flush();
	TestNull(TEXT("nothing is sent after consent is denied"), Sink->Find(TEXT("after_denied")));

	AddExpectedMessage(TEXT("without a name"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Analytics->RecordEvent(TEXT("   "), TMap<FString, FString>());

	// A grant inside a debug callback cannot retroactively authorize a denied event.
	const auto GrantHandle = Analytics->OnEventRecorded.AddLambda([Analytics](const FEFAnalyticsEvent&)
	{
		Analytics->SetConsent(EEFAnalyticsConsent::Granted);
	});
	Analytics->RecordEvent(TEXT("before_grant"), {});
	Analytics->OnEventRecorded.Remove(GrantHandle);
	Analytics->Flush();
	TestNull(TEXT("A row recorded while denied stays blocked"), Sink->Find(TEXT("before_grant")));

	const auto RevokeAndGrant = [Analytics]()
	{
		Analytics->SetConsent(EEFAnalyticsConsent::Denied);
		Analytics->SetConsent(EEFAnalyticsConsent::Granted);
	};
	const auto RevokeHandle = Analytics->OnEventRecorded.AddLambda([RevokeAndGrant](const FEFAnalyticsEvent&) { RevokeAndGrant(); });
	Analytics->RecordEvent(TEXT("revoked"), {});
	Analytics->OnEventRecorded.Remove(RevokeHandle);
	Analytics->Flush();
	TestNull(TEXT("Revoking while recording cancels that row"), Sink->Find(TEXT("revoked")));

	const auto Later = MakeShared<FTestSink>();
	Later->Name = TEXT("Later");
	Analytics->AddSink(Later);
	TestTrue(TEXT("Registration checks sink identity"), Analytics->HasSink(TEXT("Later"), &Later.Get()) &&
		!Analytics->HasSink(TEXT("Later"), &Sink.Get()));
	Analytics->RecordEvent(TEXT("first_chunk"), {});
	Analytics->RecordEvent(TEXT("next_chunk"), {});
	Sink->OnSend = RevokeAndGrant;
	{
		TGuardValue<int32> OneAtATime(GetMutableDefault<UEFAnalyticsSettings>()->MaxBatchSize, 1);
		Analytics->Flush();
	}
	Sink->OnSend = nullptr;
	TestNotNull(TEXT("First chunk reached the revoking sink"), Sink->Find(TEXT("first_chunk")));
	TestNull(TEXT("No more chunks after revocation"), Sink->Find(TEXT("next_chunk")));
	TestEqual(TEXT("No stale delivery to later sinks"), Later->Received.Num(), 0);

	Analytics->RecordEvent(TEXT("before_unknown"), {});
	Analytics->SetConsent(EEFAnalyticsConsent::Unknown);
	Analytics->Flush();
	TestEqual(TEXT("Required unknown consent pauses delivery"), Later->Received.Num(), 0);
	Analytics->SetConsent(EEFAnalyticsConsent::Granted);
	Analytics->Flush();
	TestNotNull(TEXT("Grant resumes delivery"), Later->Find(TEXT("before_unknown")));
	Analytics->RecordEvent(TEXT("disabled"), {});
	{
		TGuardValue<bool> Disabled(GetMutableDefault<UEFAnalyticsSettings>()->bEnabled, false);
		Analytics->Flush();
	}
	Analytics->Flush();
	TestNull(TEXT("Disabled flush clears queued rows"), Later->Find(TEXT("disabled")));
	TestEqual(TEXT("No stale pending events"), Analytics->GetPendingEventCount(), 0);

	const auto Replacement = MakeShared<FTestSink>();
	Replacement->Name = Later->Name;
	Sink->OnSend = [Analytics, Replacement]() { Analytics->AddSink(Replacement); };
	Analytics->RecordEvent(TEXT("during_replacement"), {});
	Analytics->Flush();
	Sink->OnSend = nullptr;
	TestNull(TEXT("Removed sink skipped"), Later->Find(TEXT("during_replacement")));
	TestEqual(TEXT("Replacement gets no old batch"), Replacement->Received.Num(), 0);
	Analytics->RecordEvent(TEXT("fresh"), {});
	Analytics->Flush();
	TestNotNull(TEXT("Fresh events reach the replacement"), Replacement->Find(TEXT("fresh")));
	bool bInvalidated = false;
	bool bGuarded = false;
	const auto InvalidatedHandle = Analytics->OnCaptureInvalidated.AddLambda([&bInvalidated]() { bInvalidated = true; });
	Sink->OnDiscard = [Analytics, &bInvalidated, &bGuarded]()
	{
		Analytics->SetConsent(EEFAnalyticsConsent::Granted);
		bGuarded = bInvalidated && Analytics->IsInvalidatingCapture();
	};
	Analytics->SetConsent(EEFAnalyticsConsent::Denied);
	Analytics->OnCaptureInvalidated.Remove(InvalidatedHandle);
	Sink->OnDiscard = nullptr;
	TestTrue(TEXT("Capture closed before reentrant discard and guarded until return"), bGuarded && !Analytics->IsInvalidatingCapture());

	Analytics->RemoveSink(TEXT("Later"));
	Analytics->RemoveSink(TEXT("Test"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAnalyticsForwardingTest, "ExtendedFoundation.Analytics.ForwardedMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAnalyticsForwardingTest::RunTest(const FString&)
{
	using namespace EFAnalyticsTestPrivate;
	FScopedAnalyticsTestSettings Settings(true, FString());
	auto* Config = GetMutableDefault<UEFAnalyticsSettings>();
	Config->bIncludeBuildAttributes = false;
	Config->bRecordSessionEvents = false;
	TGuardValue<int32> ConsentLimit(Config->MaxEventsAwaitingConsent, 20);
	const FGameplayTag Channel = ForwardedPrivate.GetTag();
	const FGameplayTag ConsentSignal = EFAnalyticsMessages::ConsentChanged.GetTag();
	Config->ForwardedMessageChannels = { Channel, Forwarded.GetTag(), Channel, Forwarded.GetTag(), ConsentSignal, ConsentSignal.RequestDirectParent() };
	if (!TestTrue(TEXT("Register the synthetic contract"),
		EFMessages::Register<FEFTestMessage>(Channel.GetTagName(), TEXT("EFAnalyticsTest"), false, { TEXT("Value") }))) return false;
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(TEXT("EFAnalyticsTest")); };

	EFTest::FScopedGameInstance Game;
	auto* Analytics = Game.GetSubsystem<UEFAnalyticsSubsystem>();
	auto* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Analytics || !Messages) return false;
	Config->ForwardedMessageChannels.Reset();
	TestEqual(TEXT("Only two distinct roots"), Analytics->GetForwardedMessageRootCount(), 2);
	TestFalse(TEXT("Consent is excluded even under a selected parent"), Analytics->IsMessageForwarded(ConsentSignal));
	const auto Signals = MakeShared<int32>(0);
	auto SignalHandle = Messages->RegisterListener(ConsentSignal, [Signals](FGameplayTag, const FInstancedStruct& Payload)
	{
		if (!Payload.IsValid()) ++*Signals;
	});
	TestTrue(TEXT("Live policy is independent of subsequent settings edits"), Analytics->IsMessageForwarded(Channel));
	TestFalse(TEXT("An invalid channel is never forwarded"), Analytics->IsMessageForwarded(FGameplayTag()));
	const auto Sink = MakeShared<FTestSink>();
	Analytics->AddSink(Sink);
	FEFTestMessage Payload;
	Payload.Value = 7;
	Payload.Label = TEXT("synthetic-private-token");
	int32 Observed = 0;
	const auto Handle = Analytics->OnEventRecorded.AddLambda([&](const FEFAnalyticsEvent& Event)
	{
		if (Event.Name != Channel.ToString()) return;
		TestFalse(TEXT("Debug observation excludes private content"), Event.Attributes.Contains(TEXT("label")));
		if (++Observed == 1) Messages->BroadcastMessage(Channel, Payload);
	});
	Sink->OnSend = [&]() { Messages->BroadcastMessage(Channel, Payload); };

	Messages->BroadcastMessage(Channel, Payload);
	Messages->BroadcastMessage(Channel, Payload);
	TestEqual(TEXT("Distinct identical publications observed once each"), Observed, 2);
	TestEqual(TEXT("No delivery before grant"), Sink->Received.Num(), 0);
	Analytics->SetConsent(EEFAnalyticsConsent::Granted);
	Analytics->Flush();
	TestEqual(TEXT("Sink output cannot feed itself"), Observed, 2);
	TestEqual(TEXT("One delivery per permitted publication"), Sink->Received.Num(), 2);
	for (const auto& Event : Sink->Received)
	{
		TestEqual(TEXT("Only approved fields"), Event.Attributes.Num(), 1);
		TestEqual(TEXT("Approved scalar"), Event.Attributes.FindRef(TEXT("value")), FString(TEXT("7")));
		TestFalse(TEXT("JSON output omits the synthetic secret"),
			UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Event.ToJson())).Contains(Payload.Label));
	}
	Analytics->SetConsent(EEFAnalyticsConsent::Denied);
	Messages->BroadcastMessage(Channel, Payload);
	Analytics->SetConsent(EEFAnalyticsConsent::Denied);
	TestEqual(TEXT("Only changes emit an empty signal"), *Signals, 2);
	SignalHandle.Unregister();
	TestFalse(TEXT("Consent changes stay out of local analytics"), Analytics->GetRecentEvents().ContainsByPredicate(
		[ConsentSignal](const FEFAnalyticsEvent& Event) { return Event.Name == ConsentSignal.ToString(); }));
	TestEqual(TEXT("Denied events still reach the local observer"), Observed, 3);
	TestEqual(TEXT("Denied events never reach the sink"), Sink->Received.Num(), 2);
	auto Unload = Messages->RegisterListener(Channel, [](FGameplayTag, const FInstancedStruct&)
	{
		EFMessages::UnregisterOwner(TEXT("EFAnalyticsTest"));
	});
	Messages->BroadcastMessage(Channel, Payload);
	Unload.Unregister();
	TestEqual(TEXT("Contract removed mid-dispatch cannot expose private fields"), Observed, 3);
	TestTrue(TEXT("Register channel without export fields"),
		EFMessages::Register<FEFTestMessage>(Channel.GetTagName(), TEXT("EFAnalyticsTest")));
	Messages->BroadcastMessage(Channel, Payload);
	TestEqual(TEXT("Name-only observation"), Observed, 4);
	TestTrue(TEXT("No implicit field export"), !Analytics->GetRecentEvents().IsEmpty() &&
		Analytics->GetRecentEvents().Last().Attributes.IsEmpty());
	Analytics->OnEventRecorded.Remove(Handle);
	Sink->OnSend = nullptr;
	Analytics->RemoveSink(Sink->Name);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAnalyticsHttpSinkTest, "ExtendedFoundation.Analytics.HttpSink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAnalyticsHttpSinkTest::RunTest(const FString& Parameters)
{
	using namespace EFAnalyticsTestPrivate;

	struct FState
	{
		TSharedPtr<FScopedAnalyticsTestSettings> Settings;
		TSharedPtr<FEFScopedHttpMock> Mock;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<FScopedAnalyticsTestSettings>(/*bRequireConsent*/ false, TEXT("https://analytics.test/ingest"));
	State->Mock = MakeShared<FEFScopedHttpMock>();
	(*State->Mock)->AddResponse(EEFHttpVerb::Post, TEXT("/ingest"), 200, TEXT("{}"));
	State->Game = MakeShared<EFTest::FScopedGameInstance>();

	UEFAnalyticsSubsystem* Analytics = State->Game->GetSubsystem<UEFAnalyticsSubsystem>();
	if (!TestNotNull(TEXT("the analytics subsystem exists"), Analytics))
	{
		return false;
	}
	TestTrue(TEXT("the Http sink is created from the endpoint setting"), Analytics->GetSinks().ContainsByPredicate([](const TSharedRef<IEFAnalyticsSink>& Sink) { return Sink->GetSinkName() == TEXT("Http"); }));

	TMap<FString, FString> Attributes;
	Attributes.Add(TEXT("sku"), TEXT("gold_pack"));
	Analytics->RecordEvent(TEXT("purchase"), Attributes);
	Analytics->Flush();

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the analytics POST"), [State]() { return (*State->Mock)->CountRequests(TEXT("/ingest")) >= 1; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const TArray<FEFHttpMockRecordedRequest>& Requests = (*State->Mock)->GetRequests();
		if (TestTrue(TEXT("one batch was posted"), Requests.Num() >= 1))
		{
			TestTrue(TEXT("as a POST"), Requests[0].Verb == EEFHttpVerb::Post);
			FEFJsonObject Body;
			TArray<FEFJsonObject> Events;
			const bool bParsed = UEFJsonLibrary::ParseJsonObject(Requests[0].Body, Body) && UEFJsonLibrary::TryGetObjectArrayField(Body, TEXT("events"), Events);
			if (TestTrue(TEXT("the body is {\"events\": [...]}"), bParsed))
			{
				const FEFJsonObject* Purchase = Events.FindByPredicate([](const FEFJsonObject& Event)
				{
					FString EventName;
					return UEFJsonLibrary::TryGetStringField(Event, TEXT("name"), EventName) && EventName == TEXT("purchase");
				});
				FEFJsonValue Sku;
				TestTrue(TEXT("the purchase event and its attribute are in the batch"),
					Purchase && UEFJsonLibrary::TryGetFieldByPath(*Purchase, TEXT("attributes.sku"), Sku) && Sku.Value.IsValid() && Sku.Value->AsString() == TEXT("gold_pack"));
			}
		}
		State->Game.Reset();
		State->Mock.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAnalyticsHttpPersistenceTest, "ExtendedFoundation.Analytics.HttpSinkPersistsUnsentBatches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAnalyticsHttpPersistenceTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<FEFScopedHttpMock> Mock;
		TSharedPtr<FEFAnalyticsHttpSink> First;
		TSharedPtr<FEFAnalyticsHttpSink> Second;
		FString Folder;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Folder = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("EFAnalyticsPending"), FGuid::NewGuid().ToString());
	State->Mock = MakeShared<FEFScopedHttpMock>();
	(*State->Mock)->AddResponse(EEFHttpVerb::Post, TEXT("/ingest"), 503, TEXT("busy"), TMap<FString, FString>(), /*bOnce*/ true);
	(*State->Mock)->AddResponse(EEFHttpVerb::Post, TEXT("/ingest"), 200, TEXT("{}"));

	FEFAnalyticsHttpSink::FConfig Config;
	Config.Endpoint = TEXT("https://analytics.test/ingest");
	Config.MaxRetries = 0;
	Config.bPersistUnsent = true;
	Config.MaxPersistedBatches = 10;
	Config.PendingFolder = State->Folder;
	State->First = MakeShared<FEFAnalyticsHttpSink>(Config);

	FEFAnalyticsEvent Event;
	Event.Name = TEXT("offline_event");
	Event.Sequence = 1;
	State->First->SendEvents({ Event });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the failed POST"), [State]() { return State->First->GetInFlightCount() == 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Config]()
	{
		TArray<FString> Saved;
		IFileManager::Get().FindFiles(Saved, *FPaths::Combine(State->Folder, TEXT("*.json")), true, false);
		TestEqual(TEXT("a batch that got a 503 is saved for later"), Saved.Num(), 1);

		// The next run sends what the last one saved.
		State->Second = MakeShared<FEFAnalyticsHttpSink>(Config);
		State->Second->ResendPersisted();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the resent POST"), [State]() { return State->Second.IsValid() && State->Second->GetInFlightCount() == 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TArray<FString> Saved;
		IFileManager::Get().FindFiles(Saved, *FPaths::Combine(State->Folder, TEXT("*.json")), true, false);
		TestEqual(TEXT("the saved batch is deleted once delivered"), Saved.Num(), 0);
		TestEqual(TEXT("it was posted twice in all"), (*State->Mock)->CountRequests(TEXT("/ingest")), 2);
		State->First.Reset();
		State->Second.Reset();
		State->Mock.Reset();
		IFileManager::Get().DeleteDirectory(*State->Folder, false, true);
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
