// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFMessageSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFTestAsyncAction.h"
#include "EFTestMessageTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageLibrary.h"
#include "Messages/EFNoticePolicy.h"
#include "Messages/EFPlayerNoticeComponent.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"

namespace EFContractTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Combat, "Game.Test.Combat");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(EnemyKilled, "Game.Test.Combat.EnemyKilled");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Changed, "Game.Test.Changed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Restricted, "Game.Test.Restricted");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageContractTest, "ExtendedFoundation.Messages.Contracts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageContractTest::RunTest(const FString&)
{
	using namespace EFContractTests;
	EFTest::FScopedGameInstance Game, Other;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !Game.GetWorld() || !Other.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Other.GetWorld()->SetGameInstance(Other.Get());
	const FName Owner(TEXT("EFContractTests"));
	const FGameplayTag Tag = EnemyKilled.GetTag();
	const FName Key = Tag.GetTagName();
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(Owner); };
	// WrongPayload on two channels, and Unregistered, WrongWorld, AuthorityRequired, InvalidInstigator and InvalidTarget on one.
	AddExpectedMessage(TEXT("was not sent ("), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 7, false);

	Bus->bRequireRegisteredChannels = false;
	TestTrue(TEXT("Unregistered legacy delivery"), Bus->PublishFrom(Game.Get(), Tag, FEFTestMessage()) == EEFMessageResult::Sent);
	Bus->bRequireRegisteredChannels = true;
	TestTrue(TEXT("Strict project setting"), Bus->PublishFrom(Game.Get(), Tag, FEFTestMessage()) == EEFMessageResult::Unregistered);
	TestTrue(TEXT("Registration"), EFMessages::Register<FEFTestMessage>(Key, Owner));
	TestTrue(TEXT("Identical registration"), EFMessages::Register<FEFTestMessage>(Key, Owner));
	AddExpectedMessage(TEXT("Conflicting message contract"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
	TestFalse(TEXT("Wrong owner"), EFMessages::Register<FEFTestMessage>(Key, TEXT("Other")));
	TestFalse(TEXT("Wrong type"), EFMessages::Register<FEFTestOtherMessage>(Key, Owner));
	TestFalse(TEXT("Wrong version"), EFMessages::Register<FEFTestMessage>(Key, Owner, false, {}, 2));
	const auto Info = UEFMessageLibrary::GetMessageChannels(Combat.GetTag());
	TestTrue(TEXT("Catalog describes first registration"), Info.Num() == 1 && Info[0].OwnerModule == Owner &&
		Info[0].PayloadType == FEFTestMessage::StaticStruct()->GetFName() && Info[0].Version == 1);
	TestTrue(TEXT("Signal"), EFMessages::RegisterSignal(Changed.GetTag().GetTagName(), Owner));
	TestTrue(TEXT("Authority"), EFMessages::RegisterSignal(Restricted.GetTag().GetTagName(), Owner, true));

	int32 Seen = 0;
	const auto Observer = Bus->OnAnyMessage.AddLambda([&](FGameplayTag, const FInstancedStruct&) { ++Seen; });
	ON_SCOPE_EXIT { Bus->OnAnyMessage.Remove(Observer); };
	const FInstancedStruct Empty;
	TestTrue(TEXT("No value"), Bus->PublishFrom(nullptr, Tag, Empty) == EEFMessageResult::WrongPayload);
	TestTrue(TEXT("Exact by default"), Bus->PublishFrom(nullptr, Tag, FEFTestChildMessage()) == EEFMessageResult::WrongPayload);
	TestTrue(TEXT("Wrong game"), Bus->PublishFrom(Other.GetWorld(), Tag, FEFTestMessage()) == EEFMessageResult::WrongWorld);
	TestTrue(TEXT("No authority context"), Bus->PublishFrom(nullptr, Restricted, Empty) == EEFMessageResult::Unauthorized);
	TestTrue(TEXT("Signals reject values"), Bus->PublishFrom(nullptr, Changed, FEFTestMessage()) == EEFMessageResult::WrongPayload);
	Bus->BroadcastMessage(Tag, FEFTestOtherMessage());
	UEFMessageLibrary::BroadcastMessage(Game.Get(), Tag, Empty);
	TestTrue(TEXT("Dynamic Blueprint type checked"), UEFMessageLibrary::TryBroadcastMessage(Game.Get(), Tag,
		FInstancedStruct::Make(FEFTestOtherMessage())) == EEFMessageResult::WrongPayload);
	FEFGameplayAction Action;
	Action.ActionTag = EFGameplayActions::EnemyKilled;
	Bus->BroadcastMessage(EFGameplayActions::Channel, Action);
	Action.Instigator = Game.GetWorld()->SpawnActor<AActor>();
	Action.Target = Other.GetWorld()->SpawnActor<AActor>();
	TestTrue(TEXT("Foreign target"), Action.Target && Action.Instigator &&
		Bus->PublishFrom(Game.Get(), EFGameplayActions::Channel, Action) == EEFMessageResult::InvalidAction);
	TestEqual(TEXT("No rejected message observed"), Seen, 0);
	TestTrue(TEXT("Successful without any channel listeners"), Bus->PublishFrom(nullptr, Tag, FEFTestMessage()) == EEFMessageResult::Sent);
	TestTrue(TEXT("Local authority"), Bus->PublishFrom(Game.GetWorld(), Restricted, Empty) == EEFMessageResult::Sent);
	TestEqual(TEXT("Two successful deliveries"), Seen, 2);
	EFMessages::UnregisterOwner(Owner);
	TestNull(TEXT("No dangling resolver"), EFMessages::Find(Key));
	TestTrue(TEXT("Re-register with opt-in inheritance"), EFMessages::Register<FEFTestMessage>(Key, Owner, false, {}, 1, true));
	TestTrue(TEXT("Derived value"), Bus->PublishFrom(nullptr, Tag, FEFTestChildMessage()) == EEFMessageResult::Sent);
	return true;
}

#if !UE_BUILD_SHIPPING
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageRefusalTest, "ExtendedFoundation.Messages.Refusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageRefusalTest::RunTest(const FString&)
{
	using namespace EFContractTests;
	const FName Owner(TEXT("EFRefusalTests"));
	if (!EFMessages::Register<FEFTestMessage>(EnemyKilled.GetTag().GetTagName(), Owner) ||
		!EFMessages::RegisterSignal(Restricted.GetTag().GetTagName(), Owner, true)) return false;
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(Owner); };

	// The log names the message, the reason and the fix. Two games report once each, however often they refuse.
	const auto Expect = [this](const TCHAR* Line, int32 Count)
	{
		AddExpectedMessage(Line, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, Count, false);
	};
	Expect(TEXT("Message Game.Test.Combat.EnemyKilled was not sent (WrongPayload): it carries EFTestOtherMessage, but this channel takes EFTestMessage. Repeats are not logged."), 2);
	Expect(TEXT("Message Game.Test.Restricted was not sent (AuthorityRequired): only the server may send it, and it names no source in a world. Use PublishFrom."), 2);
	Expect(TEXT("Message Extended.Action.ItemCollected from EFMessageSubsystem was not sent (InvalidInstigator): set Instigator to an actor that still exists. Repeats are not logged."), 2);
	// Without an instigator or a source there is no game to remember it, so each call reports.
	Expect(TEXT("Message Extended.Action.EnemyKilled was not sent (InvalidInstigator): set Instigator to an actor that still exists."), 2);

	for (int32 Run = 0; Run < 2; ++Run)
	{
		EFTest::FScopedGameInstance Game;
		auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
		if (!TestNotNull(TEXT("Message bus"), Bus)) return false;
		const int32 Before = Bus->GetRecentMessages().Num();
		FEFGameplayAction Action;
		Action.ActionTag = EFGameplayActions::ItemCollected;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Bus->BroadcastMessage(EnemyKilled, FEFTestOtherMessage());
			Bus->BroadcastMessage(Restricted, FInstancedStruct());
			TestFalse(TEXT("No instigator"), Action.PublishFrom(Bus));
		}
		Bus->BroadcastMessage(EnemyKilled, FEFTestMessage());
		TestEqual(TEXT("Only the valid message was sent"), Bus->GetRecentMessages().Num(), Before + 1);
		Action.ActionTag = EFGameplayActions::EnemyKilled;
		TestFalse(TEXT("No instigator and no source"), Action.Publish());
	}
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageSourceTest, "ExtendedFoundation.Messages.SourceRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageSourceTest::RunTest(const FString&)
{
	using namespace EFContractTests;
	EFTest::FScopedGameInstance Game, Other;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !Game.GetWorld() || !Other.Get()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	const FGameplayTag Tag = EnemyKilled.GetTag();
	const FName Module(TEXT("EFSourceTest"));
	if (!EFMessages::Register<FEFTestMessage>(Tag.GetTagName(), Module)) return false;
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(Module); };
	Bus->bRequireRegisteredChannels = true;
	auto* First = Game.GetWorld()->SpawnActor<AActor>();
	auto* Second = Game.GetWorld()->SpawnActor<AActor>();
	if (!First || !Second) return false;

	FString Seen;
	auto One = Bus->RegisterListenerFrom<FEFTestMessage>(First, Tag, [&](FGameplayTag, const FEFTestMessage& Event)
	{
		Seen += TEXT("1");
		Bus->PublishFrom(Second, Tag, Event);
	});
	auto Two = Bus->RegisterListenerFrom<FEFTestMessage>(Second, Tag,
		[&](FGameplayTag, const FEFTestMessage&) { Seen += TEXT("2"); }, First);
	auto Parent = Bus->RegisterListenerFrom(First, Combat.GetTag(),
		[&](FGameplayTag, const FInstancedStruct&) { Seen += TEXT("P"); }, nullptr, EEFMessageMatch::PartialMatch);
	TestTrue(TEXT("All live"), One.IsValid() && Two.IsValid() && Parent.IsValid());
	const auto Ignore = [](FGameplayTag, const FInstancedStruct&) {};
	TestFalse(TEXT("Foreign game rejected"), Bus->RegisterListenerFrom(Other.Get(), Tag, Ignore).IsValid());
	TestFalse(TEXT("Null is never a wildcard"), Bus->RegisterListenerFrom(nullptr, Tag, Ignore).IsValid());
	Bus->BroadcastMessage(Tag, FEFTestMessage());
	TestTrue(TEXT("Anonymous publication bypasses no source filter"), Seen.IsEmpty());
	Bus->PublishFrom(First, Tag, FEFTestMessage());
	TestEqual(TEXT("Nested delivery restores outer source and parent"), Seen, TEXT("12P"));
	TestEqual(TEXT("Only matching callbacks counted"), Bus->GetRecentMessages().Last().ListenerCount, 2);

	One.Unregister();
	auto Retire = Bus->RegisterListenerFrom<FEFTestMessage>(First, Tag,
		[First](FGameplayTag, const FEFTestMessage&) { First->Destroy(); });
	Bus->PublishFrom(First, Tag, FEFTestMessage());
	Bus->PublishFrom(Second, Tag, FEFTestMessage());
	TestEqual(TEXT("Destroy cancels remaining callbacks by source and by owner"), Seen, TEXT("12P"));
	TestEqual(TEXT("Expired registrations are removed"), Bus->CountListeners(Tag), 0);
	Parent.Unregister();
	Two.Unregister();
	Retire.Unregister();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageObservationTest, "ExtendedFoundation.Messages.Observation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageObservationTest::RunTest(const FString&)
{
	using namespace EFContractTests;
	EFTest::FScopedGameInstance Game, Other;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	auto* Second = Other.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !Second || !Game.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	const FName Owner(TEXT("EFObservationTests"));
	const FGameplayTag Tag = EnemyKilled.GetTag();
	EFMessages::Register<FEFTestMessage>(Tag.GetTagName(), Owner);
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(Owner); };
	auto* Sink = NewObject<UEFTestAsyncAction>();
	auto* Node = UEFAsyncListenForMessage::ListenForAnyMessage(Game.GetWorld());
	Node->OnMessageReceived.AddDynamic(Sink, &UEFTestAsyncAction::ReceiveMessage);
	Node->Activate();
	Node->Activate();
	FString Order;
	FEFMessageListenerHandle First, Added;
	First = Bus->RegisterListener<FEFTestMessage>(Tag, [&](FGameplayTag Actual, const FEFTestMessage&)
	{
		FEFMessageRecord Record;
		TestTrue(TEXT("Actual channel, type and producer"), UEFMessageLibrary::GetCurrentMessage(Game.Get(), Record) &&
			Actual == Record.Channel && Record.PayloadType == FEFTestMessage::StaticStruct()->GetFName() &&
			Record.SourceClass == Game.Get()->GetClass()->GetFName() && Record.OwnerModule == Owner);
		Order += TEXT("1");
		First.Unregister();
		First.Unregister();
		Added = Bus->RegisterListener(Tag, [&](FGameplayTag, const FInstancedStruct&) { Order += TEXT("3"); });
	});
	auto Exact = Bus->RegisterListener(Tag, [&](FGameplayTag, const FInstancedStruct&) { Order += TEXT("2"); });
	auto Parent = Bus->RegisterListener(Combat.GetTag(), [&](FGameplayTag, const FInstancedStruct&) { Order += TEXT("P"); },
		EEFMessageMatch::PartialMatch);
	const auto Any = Bus->OnAnyMessage.AddLambda([&](FGameplayTag, const FInstancedStruct&) { Order += TEXT("A"); });
	Second->PublishFrom(Other.Get(), Tag, FEFTestMessage());
	Bus->PublishFrom(Game.Get(), Tag, FEFTestMessage());
	UEFMessageLibrary::TryBroadcastMessage(Game.Get(), Tag, FInstancedStruct::Make(FEFTestMessage()));
	TestEqual(TEXT("Order and callback mutation"), Order, FString(TEXT("12PA23PA")));
	TestNull(TEXT("No stale callback context"), Bus->GetCurrentMessage());
	TestTrue(TEXT("One per local publication"), Sink->MessageCount == 2 && Sink->LastChannel == Tag);
	Exact.Unregister();
	Added.Unregister();
	Parent.Unregister();
	Bus->OnAnyMessage.Remove(Any);
	Bus->BroadcastMessage(Tag, FEFTestMessage());
	TestEqual(TEXT("No channel listeners required"), Sink->MessageCount, 3);
	Node->Cancel();
	Node->Cancel();
	for (int32 Index = 0; Index < 256; ++Index) Bus->BroadcastMessage(Tag, FEFTestMessage());
	TestEqual(TEXT("Cancelled"), Sink->MessageCount, 3);
	auto* WorldNode = UEFAsyncListenForMessage::ListenForAnyMessage(Game.GetWorld());
	WorldNode->Activate();
	WorldNode->OnCleanup(Other.GetWorld(), false, true);
	TestTrue(TEXT("Foreign cleanup ignored"), Bus->OnAnyMessage.IsBoundToObject(WorldNode));
	WorldNode->OnCleanup(Game.GetWorld(), false, true);
	TestFalse(TEXT("World cleanup detaches observation"), Bus->OnAnyMessage.IsBoundToObject(WorldNode));
	auto* Actor = Game.GetWorld()->SpawnActor<AActor>();
	if (!Actor) return false;
	auto* ActorNode = UEFAsyncListenForMessage::ListenForAnyMessage(Actor);
	ActorNode->Activate();
	TestTrue(TEXT("Listener installed"), Bus->OnAnyMessage.IsBoundToObject(ActorNode));
	Actor->Destroy();
	ActorNode->CheckContext();
	TestFalse(TEXT("Dead context detaches observation"), Bus->OnAnyMessage.IsBoundToObject(ActorNode));
	const auto Recent = UEFMessageLibrary::GetRecentMessages(Game.Get());
	TestTrue(TEXT("Bounded, ordered summaries"), Recent.Num() == 64 && Recent.Last().PublicationId - Recent[0].PublicationId == 63);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageNoticeTest, "ExtendedFoundation.Messages.PlayerNotice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageNoticeTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	AddExpectedMessage(TEXT("was not sent (NoticeRequiresOwnerRoute)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	const auto Tag = FGameplayTag::RequestGameplayTag(TEXT("Extended.Message.PlayerNotice"));
	auto* Component = NewObject<UEFPlayerNoticeComponent>();
	TestFalse(TEXT("No replication by default"), Component->GetIsReplicated());
	TestFalse(TEXT("No implicit network"), Component->SendPlayerNotice(Tag, 1, 100));
	TestTrue(TEXT("No arbitrary notice injection"), Bus->PublishFrom(Game.Get(), Tag, FEFPlayerNotice()) == EEFMessageResult::Unauthorized);
	TestFalse(TEXT("Unknown route"), EFNoticePolicy::Accept(true, false, 1, 1, 0));
	TestFalse(TEXT("Wrong schema"), EFNoticePolicy::Accept(true, true, 2, 1, 0));
	TestFalse(TEXT("OnRep and RPC coalesce"), EFNoticePolicy::Accept(true, true, 1, 1, 1));
	TestTrue(TEXT("New connection starts empty"), EFNoticePolicy::Accept(true, true, 1, 1, 0));
	double Start = 0.;
	int32 Count = 0;
	for (int32 I = 0; I < EFNoticePolicy::PerSecond; ++I)
		TestTrue(TEXT("Within limit"), EFNoticePolicy::Reserve(0., Start, Count));
	TestFalse(TEXT("Rate limit"), EFNoticePolicy::Reserve(.9, Start, Count));
	TestTrue(TEXT("New time window"), EFNoticePolicy::Reserve(1., Start, Count));
	return true;
}

#endif
