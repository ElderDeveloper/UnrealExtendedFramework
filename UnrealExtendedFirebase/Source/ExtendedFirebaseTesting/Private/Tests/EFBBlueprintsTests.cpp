// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Actions/EFBAdminAsyncActions.h"
#include "Actions/EFBAsyncActions.h"
#include "EFBAdminSettings.h"
#include "EFBAppSubsystem.h"
#include "EFBAuthSubsystem.h"
#include "EFBBlueprintLibrary.h"
#include "EFBBlueprintTestHelper.h"
#include "EFBMessagingSubsystem.h"
#include "EFBMessages.h"
#include "EFFoundationVersion.h"
#include "EFBTags.h"
#include "Messages/EFMessageSubsystem.h"
#include "EFBSettings.h"
#include "EFBTestHarness.h"
#include "Http/EFHttpMock.h"
#include "Listeners/EFBListenerActions.h"
#include "Subsystems/EFBAdminSubsystems.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBBlueprintsAsyncActionsTest,
	"UnrealExtendedFirebase.Blueprints.AsyncActionsLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBBlueprintsAsyncActionsTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	const bool bOrigPersist = UEFBSettings::Get()->bPersistRestSession;
	GetMutableDefault<UEFBSettings>()->bPersistRestSession = false;

	FEFBTestGameInstance Env;
	UEFBTestBlueprintReceiver* Recv = NewObject<UEFBTestBlueprintReceiver>(GetTransientPackage());
	Recv->AddToRoot();

	// 1. WaitForFirebase completes when app is Ready
	{
		UEFBWaitForFirebaseAction* WaitNode = UEFBWaitForFirebaseAction::WaitForFirebase(Env.GameInstance, 5.f);
		WaitNode->OnReady.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleSimpleSuccess);
		WaitNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		WaitNode->Activate();
		Env.PumpTicks(6);
		TestEqual(TEXT("WaitForFirebase fired OnReady"), Recv->SuccessCount, 1);
		TestEqual(TEXT("WaitForFirebase zero failures"), Recv->FailureCount, 0);
	}

	// 2. Pre-Activate failure is held until Activate() and delivers both FEFResult & FEFBError (§12)
	{
		Recv->SuccessCount = 0;
		Recv->FailureCount = 0;
		UEFBAuthSignInCustomTokenAction* BadTokenNode = UEFBAuthSignInCustomTokenAction::SignInWithCustomToken(Env.GameInstance, TEXT(""), FEFBSignInOptions(), 5.f);
		BadTokenNode->OnSuccess.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleUserSuccess);
		BadTokenNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		TestEqual(TEXT("Pre-Activate failure held before Activate"), Recv->FailureCount, 0);
		BadTokenNode->Activate();
		Env.PumpTicks(4);
		TestEqual(TEXT("Pre-Activate failure delivered after Activate"), Recv->FailureCount, 1);
		TestEqual(TEXT("Failure Source is Firebase"), Recv->LastResult.Source, EFBResultSources::Firebase);
		TestTrue(TEXT("Failure code is InvalidArgument"), Recv->LastError.HasCode(EFBResultCodes::InvalidArgument));
	}

	// 3. Cancel stops active action with Cancelled and suppresses double-finish
	{
		Recv->SuccessCount = 0;
		Recv->FailureCount = 0;
		Mock->AddResponse(EEFHttpVerb::Get, TEXT("documents/players/p1"), 200,
			TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/players/p1\",\"fields\":{\"score\":{\"integerValue\":\"42\"}}}"), {}, true);

		UEFBFirestoreGetDocumentAction* GetNode = UEFBFirestoreGetDocumentAction::GetDocument(Env.GameInstance, TEXT("players/p1"), FEFBGetOptions(), TEXT(""), 10.f);
		GetNode->OnSuccess.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleDocumentSuccess);
		GetNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		GetNode->Activate();
		GetNode->Cancel();
		GetNode->Cancel(); // double cancel must NOT fire twice
		Env.PumpTicks(10); // even after underlying mock response arrives, success must NOT fire!
		TestEqual(TEXT("Cancelled node fired failure exactly once"), Recv->FailureCount, 1);
		TestEqual(TEXT("Cancelled node never fired success"), Recv->SuccessCount, 0);
		TestTrue(TEXT("Cancelled result code"), Recv->LastResult.HasCode(EFResultCodes::Cancelled));
	}

	// 4. Successful Firestore GetDocument + Storage PutBytes with OnProgress pin
	{
		Recv->SuccessCount = 0;
		Recv->FailureCount = 0;
		Recv->ProgressCount = 0;
		Mock->AddResponse(EEFHttpVerb::Get, TEXT("documents/players/p2"), 200,
			TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/players/p2\",\"fields\":{\"name\":{\"stringValue\":\"Ada\"}}}"), {}, true);
		UEFBFirestoreGetDocumentAction* GetNode = UEFBFirestoreGetDocumentAction::GetDocument(Env.GameInstance, TEXT("players/p2"));
		GetNode->OnSuccess.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleDocumentSuccess);
		GetNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		GetNode->Activate();
		Env.PumpTicks(10);
		TestEqual(TEXT("GetDocument succeeded"), Recv->SuccessCount, 1);
		TestEqual(TEXT("GetDocument field value"), Recv->LastDocument.GetField(TEXT("name")).AsString(), TEXT("Ada"));

		Mock->AddResponse(EEFHttpVerb::Post, TEXT("/o"), 200, TEXT("{\"name\":\"saves/test.bin\",\"size\":\"3\"}"), {}, true);
		UEFBStoragePutBytesAction* PutNode = UEFBStoragePutBytesAction::PutBytes(Env.GameInstance, TEXT("saves/test.bin"), { 1, 2, 3 });
		PutNode->OnProgress.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleProgress);
		PutNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		PutNode->Activate();
		Env.PumpTicks(10);
		TestTrue(TEXT("Storage PutBytes broadcast OnProgress"), Recv->ProgressCount >= 1);
		TestEqual(TEXT("Storage PutBytes zero failures"), Recv->FailureCount, 0);
	}

	// 5. Timeout fires TimedOut cleanly
	{
		Recv->SuccessCount = 0;
		Recv->FailureCount = 0;
		Env.Get<UEFBAppSubsystem>()->SetStateForTesting(EEFServiceState::Starting);
		UEFBWaitForFirebaseAction* TimeoutNode = UEFBWaitForFirebaseAction::WaitForFirebase(Env.GameInstance, 0.1f);
		TimeoutNode->OnReady.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleSimpleSuccess);
		TimeoutNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		TimeoutNode->Activate();
		Env.PumpTicks(8, 0.05f);
		TestEqual(TEXT("Timeout fired OnFailure once"), Recv->FailureCount, 1);
		TestTrue(TEXT("Timeout code is TimedOut"), Recv->LastResult.HasCode(EFResultCodes::TimedOut));
		Env.Get<UEFBAppSubsystem>()->SetStateForTesting(EEFServiceState::Ready);
	}

	// 6. Admin Blueprint node answers NotAvailable cleanly where Admin subsystem does not exist (§9.1, §12)
	{
		Recv->SuccessCount = 0;
		Recv->FailureCount = 0;
		const bool bOrigAllowPie = UEFBAdminSettings::Get()->bAllowAdminInPIEClients;
		GetMutableDefault<UEFBAdminSettings>()->bAllowAdminInPIEClients = false;

		// Create a fresh GameInstance with Admin disabled in PIE/client mode -> UEFBAdminAuthSubsystem is not created!
		EFTest::FScopedGameInstance Client;

		UEFBAdminGetUserByUidAction* AdminNode = UEFBAdminGetUserByUidAction::GetUserByUid(Client.Get(), TEXT("uid_any"), 5.f);
		AdminNode->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		AdminNode->Activate();
		Env.PumpTicks(6);

		// When Admin subsystem doesn't exist OR isn't configured, it must answer cleanly with FirebaseAdmin source
		TestEqual(TEXT("Admin node failed cleanly without Admin subsystem"), Recv->FailureCount, 1);
		TestEqual(TEXT("Admin failure Source is FirebaseAdmin"), Recv->LastResult.Source, EFBResultSources::FirebaseAdmin);

		GetMutableDefault<UEFBAdminSettings>()->bAllowAdminInPIEClients = bOrigAllowPie;
	}

	Recv->RemoveFromRoot();
	GetMutableDefault<UEFBSettings>()->bPersistRestSession = bOrigPersist;
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBMessageRouteTest, "UnrealExtendedFirebase.Client.MessageRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFBMessageRouteTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	auto* Settings = GetMutableDefault<UEFBSettings>();
	TGuardValue<bool> Enabled(Settings->bBroadcastMessages, true);
	TGuardValue<bool> NoPersistence(Settings->bPersistRestSession, false);
	FEFBTestGameInstance Env;
	auto* Messaging = Env.Get<UEFBMessagingSubsystem>();
	auto* Bus = Env.Get<UEFMessageSubsystem>();
	if (!Messaging || !Bus) return false;
	const auto Channel = EFBTags::MessagingMessageReceived.GetTag();
	int32 BusCalls = 0, ConsumerCalls = 0;
	bool bReplay = false;
	auto Observer = Bus->RegisterListener(Channel, [&](FGameplayTag, const FInstancedStruct& Payload)
	{
		++BusCalls;
		if (bReplay)
		{
			bReplay = false;
			Bus->PublishFrom(Messaging, Channel, Payload); // Same source and exact same storage.
		}
	});
	auto Listener = Messaging->AddMessageListener(nullptr, [&](const FEFBRemoteMessage& Message)
	{
		++ConsumerCalls;
		const auto* Current = Bus->GetCurrentMessage();
		TestTrue(TEXT("Only the native delivery reaches a provider consumer"), Message.MessageId == TEXT("native"));
		TestTrue(TEXT("Only opt-out bypasses Foundation"), Settings->bBroadcastMessages ?
			(Current && Current->Channel == Channel && !Current->ParentPublicationId) : !Current);
	});
	FEFBMessagingReceivedMessage Fake;
	Fake.Message.MessageId = TEXT("fabricated");
	Bus->BroadcastMessage(Channel, Fake);
	Bus->PublishFrom(Messaging, Channel, Fake);
	TestEqual(TEXT("A public message cannot impersonate a provider callback"), ConsumerCalls, 0);
	BusCalls = 0;
	FEFBRemoteMessage Native;
	Native.MessageId = TEXT("native");
	Messaging->DispatchIncomingMessage(Native);
	TestEqual(TEXT("One Foundation message for the native delivery"), BusCalls, 1);
	TestEqual(TEXT("One compatibility callback"), ConsumerCalls, 1);
	bReplay = true;
	Messaging->DispatchIncomingMessage(Native);
	TestEqual(TEXT("Nested replay ignored by provider consumer"), ConsumerCalls, 2);
	TestEqual(TEXT("Replay was actually sent"), BusCalls, 3);
	Settings->bBroadcastMessages = false;
	Messaging->DispatchIncomingMessage(Native);
	TestEqual(TEXT("Private fallback"), ConsumerCalls, 3);
	TestEqual(TEXT("Opt-out prevents broadcast"), BusCalls, 3);
	Settings->bBroadcastMessages = true;
	Messaging->DispatchIncomingMessage(Native);
	TestEqual(TEXT("Re-enabled existing subscription"), ConsumerCalls, 4);
	Observer.Unregister();
	Env.Shutdown();
	TestFalse(TEXT("Shutdown detaches provider listener"), Listener.IsValid());
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBBlueprintsListenersAndLibraryTest,
	"UnrealExtendedFirebase.Blueprints.ListenersAndLibrary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBBlueprintsListenersAndLibraryTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	const bool bOrigPersist = UEFBSettings::Get()->bPersistRestSession;
	GetMutableDefault<UEFBSettings>()->bPersistRestSession = false;

	FEFBTestGameInstance Env;
	UEFBTestBlueprintReceiver* Recv = NewObject<UEFBTestBlueprintReceiver>(GetTransientPackage());
	Recv->AddToRoot();

	// A repeated installation callback should not wake game listeners a second time.
	{
		TGuardValue<bool> Enabled(GetMutableDefault<UEFBSettings>()->bBroadcastMessages, true);
		auto* Messaging = Env.Get<UEFBMessagingSubsystem>();
		auto* Bus = Env.Get<UEFMessageSubsystem>();
		if (TestNotNull(TEXT("Messaging"), Messaging) && TestNotNull(TEXT("Bus"), Bus))
		{
			TArray<bool> States;
			auto Handle = Bus->RegisterListener<FEFBMessagingRegisteredMessage>(EFBTags::MessagingRegistered,
				[&States](FGameplayTag, const FEFBMessagingRegisteredMessage& Message) { States.Add(Message.bRegistered); });
			Messaging->NotifyRegistrationChanged(true);
			Messaging->NotifyRegistrationChanged(true);
			Messaging->NotifyRegistrationChanged(false);
			Messaging->NotifyRegistrationChanged(false);
			GetMutableDefault<UEFBSettings>()->bBroadcastMessages = false;
			Messaging->NotifyRegistrationChanged(true);
			Handle.Unregister();
			TestTrue(TEXT("Only real registration edges while enabled"), States == TArray<bool>({true, false}));
		}
	}

	// 1. Listener node delivers events and stops silently on Cancel()
	{
		UEFBListenMessagesAction* MsgListener = UEFBListenMessagesAction::ListenToMessages(Env.GameInstance, Recv);
		MsgListener->OnUpdated.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleMessageUpdated);
		MsgListener->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		MsgListener->Activate();

		FEFBRemoteMessage Msg;
		Msg.MessageId = TEXT("m1");
		Msg.Title = TEXT("Hello");
		Env.Get<UEFBMessagingSubsystem>()->DispatchIncomingMessage(Msg);
		TestEqual(TEXT("Message listener delivered 1 event"), Recv->ListenerUpdateCount, 1);

		MsgListener->Cancel();
		TestFalse(TEXT("Listener inactive after Cancel"), MsgListener->IsActive());
		Env.Get<UEFBMessagingSubsystem>()->DispatchIncomingMessage(Msg);
		TestEqual(TEXT("Nothing fires after Cancel"), Recv->ListenerUpdateCount, 1);
		TestEqual(TEXT("No failure on Cancel"), Recv->FailureCount, 0);
	}

	// Cancellation and owner destruction also apply within a single delivery.
	{
		UEFBMessagingSubsystem* Messaging = Env.Get<UEFBMessagingSubsystem>();
		UEFBTestBlueprintReceiver* Owner = NewObject<UEFBTestBlueprintReceiver>(GetTransientPackage());
		int32 FirstCount = 0, RemovedCount = 0, ExpiredCount = 0, AddedCount = 0;
		FEFBListenerHandle First, Removed, Added;
		First = Messaging->AddMessageListener(nullptr, [&](const FEFBRemoteMessage&)
		{
			++FirstCount;
			First.Remove();
			Removed.Remove();
			Owner->MarkAsGarbage();
			Added = Messaging->AddMessageListener(nullptr, [&](const FEFBRemoteMessage&) { ++AddedCount; });
		});
		Removed = Messaging->AddMessageListener(nullptr, [&](const FEFBRemoteMessage&) { ++RemovedCount; });
		FEFBListenerHandle Expired = Messaging->AddMessageListener(Owner, [&](const FEFBRemoteMessage&) { ++ExpiredCount; });
		Messaging->DispatchIncomingMessage(FEFBRemoteMessage());
		TestEqual(TEXT("New listener waits for next delivery"), AddedCount, 0);
		TestFalse(TEXT("Owner expiration ends the handle"), Expired.IsValid());
		Messaging->DispatchIncomingMessage(FEFBRemoteMessage());
		TestEqual(TEXT("Self removal delivers once"), FirstCount, 1);
		TestEqual(TEXT("Removed listener skipped during delivery"), RemovedCount, 0);
		TestEqual(TEXT("Expired owner skipped during delivery"), ExpiredCount, 0);
		TestEqual(TEXT("New listener gets the next delivery"), AddedCount, 1);
		Added.Remove();
		Expired.Remove();
	}

	// 2. Listener node fires OnFailure once (last) on NotAvailable (REST Firestore listener)
	{
		Recv->FailureCount = 0;
		UEFBListenFirestoreDocumentAction* DocListener = UEFBListenFirestoreDocumentAction::ListenToFirestoreDocument(Env.GameInstance, Recv, TEXT("players/p1"));
		DocListener->OnFailure.AddDynamic(Recv, &UEFBTestBlueprintReceiver::HandleFailure);
		DocListener->Activate();
		Env.PumpTicks(6);
		TestEqual(TEXT("REST Firestore listener fired OnFailure once"), Recv->FailureCount, 1);
		TestTrue(TEXT("REST Firestore listener NotAvailable"), Recv->LastError.HasCode(EFBResultCodes::NotAvailable));
		TestFalse(TEXT("Listener inactive after terminal error"), DocListener->IsActive());
	}

	// 3. Immutable FEFBValue & Query builders
	{
		const FEFBValue Map1 = UEFBBlueprintLibrary::MakeMapValue({});
		const FEFBValue Map2 = UEFBBlueprintLibrary::WithMapField(Map1, TEXT("hp"), UEFBBlueprintLibrary::MakeInt64Value(100));
		TestEqual(TEXT("Original map stayed empty (immutable)"), UEFBBlueprintLibrary::AsMap(Map1).Num(), 0);
		TestEqual(TEXT("New map has hp=100"), UEFBBlueprintLibrary::AsInt64(UEFBBlueprintLibrary::AsMap(Map2).FindRef(TEXT("hp"))), int64(100));

		const FEFBFirestoreQuery Q1 = UEFBBlueprintLibrary::QueryCollection(TEXT("players"));
		const FEFBFirestoreQuery Q2 = UEFBBlueprintLibrary::Limit(UEFBBlueprintLibrary::OrderBy(UEFBBlueprintLibrary::WhereEqual(Q1, TEXT("active"), UEFBBlueprintLibrary::MakeBoolValue(true)), TEXT("score"), EEFBOrderDirection::Descending), 10);
		TestEqual(TEXT("Original query unmodified"), Q1.LimitCount, 0);
		TestEqual(TEXT("Chained query limit"), Q2.LimitCount, 10);
		TestEqual(TEXT("Chained query order count"), Q2.OrderByFields.Num(), 1);

		// Immutable Realtime Database query & atomic increment builders
		const FEFBDatabaseQuery DbQ1 = UEFBBlueprintLibrary::MakeDatabaseQuery();
		const FEFBDatabaseQuery DbQ2 = UEFBBlueprintLibrary::DatabaseLimitToFirst(
			UEFBBlueprintLibrary::DatabaseStartAt(
				UEFBBlueprintLibrary::DatabaseOrderByChild(DbQ1, TEXT("score")),
				UEFBBlueprintLibrary::MakeInt64Value(100)),
			5);
		TestEqual(TEXT("Original DB query unchanged"), DbQ1.OrderBy, EEFBDatabaseOrderBy::None);
		TestEqual(TEXT("Chained DB query OrderBy"), DbQ2.OrderBy, EEFBDatabaseOrderBy::Child);
		TestEqual(TEXT("Chained DB query ChildPath"), DbQ2.OrderByChildPath, TEXT("score"));
		TestTrue(TEXT("Chained DB query has StartAt"), DbQ2.bHasStartAt);
		TestEqual(TEXT("Chained DB query LimitToFirst"), DbQ2.LimitToFirst, 5);

		const FEFBValue IncInt = UEFBBlueprintLibrary::MakeDatabaseIncrementInt(7);
		const FEFBValue IncDbl = UEFBBlueprintLibrary::MakeDatabaseIncrementDouble(1.5);
		TestTrue(TEXT("DatabaseIncrementInt wraps .sv map"), IncInt.IsMap() && IncInt.AsMap().Contains(TEXT(".sv")));
		TestTrue(TEXT("DatabaseIncrementDouble wraps .sv map"), IncDbl.IsMap() && IncDbl.AsMap().Contains(TEXT(".sv")));
	}

	// 4. CustomThunk Struct <-> Firestore Document round-trip + missing doc returns NotFound (§6.1, §12)
	{
		FEFBDocument MissingDoc;
		MissingDoc.bExists = false;
		FEFBTestBlueprintProfile MissingOut;
		FEFBError MissingErr;
		TestFalse(TEXT("FirestoreDocumentToStruct returns false for missing doc"),
			UEFBBlueprintLibrary::FirestoreDocumentToStructGeneric(MissingDoc, FEFBTestBlueprintProfile::StaticStruct(), &MissingOut, MissingErr));
		TestTrue(TEXT("Missing doc error is NotFound"), MissingErr.HasCode(EFBResultCodes::NotFound));

		FEFBTestBlueprintProfile InProfile;
		InProfile.PlayerName = TEXT("Valkyrie");
		InProfile.Gold = 9876543210LL;
		InProfile.Rating = 4.75;
		InProfile.bPremium = true;
		InProfile.Rarity = EEFBTestBlueprintRarity::Legendary;
		InProfile.LastLoginUtc = FDateTime(2026, 12, 10, 15, 30, 0);

		FEFBDocument Doc;
		FEFBError Err;
		const bool bEncoded = UEFBBlueprintLibrary::StructToFirestoreDocumentGeneric(
			FEFBTestBlueprintProfile::StaticStruct(), &InProfile, Doc, Err, EEFBFieldNaming::CamelCase);
		TestTrue(TEXT("StructToFirestoreDocument succeeded"), bEncoded && Err.IsOk());
		TestTrue(TEXT("CamelCase field playerName exists"), Doc.HasField(TEXT("playerName")));
		TestEqual(TEXT("Enum serialized by authored name"), Doc.GetField(TEXT("rarity")).AsString(), TEXT("Legendary"));
		TestTrue(TEXT("FDateTime serialized as Timestamp"), Doc.GetField(TEXT("lastLoginUtc")).IsTimestamp());

		FEFBTestBlueprintProfile OutProfile;
		const bool bDecoded = UEFBBlueprintLibrary::FirestoreDocumentToStructGeneric(
			Doc, FEFBTestBlueprintProfile::StaticStruct(), &OutProfile, Err);
		TestTrue(TEXT("FirestoreDocumentToStruct succeeded"), bDecoded && Err.IsOk());
		TestEqual(TEXT("Round-trip PlayerName"), OutProfile.PlayerName, InProfile.PlayerName);
		TestEqual(TEXT("Round-trip Gold int64"), OutProfile.Gold, InProfile.Gold);
		TestEqual(TEXT("Round-trip Rating"), OutProfile.Rating, InProfile.Rating);
		TestEqual(TEXT("Round-trip bPremium"), OutProfile.bPremium, InProfile.bPremium);
		TestEqual(TEXT("Round-trip Rarity"), OutProfile.Rarity, InProfile.Rarity);
		TestEqual(TEXT("Round-trip LastLoginUtc"), OutProfile.LastLoginUtc, InProfile.LastLoginUtc);
	}

	Recv->RemoveFromRoot();
	GetMutableDefault<UEFBSettings>()->bPersistRestSession = bOrigPersist;
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
