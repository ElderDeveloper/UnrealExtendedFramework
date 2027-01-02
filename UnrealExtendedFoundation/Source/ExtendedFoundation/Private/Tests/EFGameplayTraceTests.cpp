// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Messages/EFGameplayAction.h"
#include "EFTestMessageTypes.h"
#include "NativeGameplayTags.h"

namespace EFTraceTestTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(First, "Game.Test.GameplayTrace.First");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Second, "Game.Test.GameplayTrace.Second");
}
#include "Messages/EFGameplayTrace.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFGameplayTraceDispatchTest, "ExtendedFoundation.GameplayTrace.Dispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFGameplayTraceDispatchTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	UEFMessageSubsystem* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Test world"), World) || !TestNotNull(TEXT("Message bus"), Bus)) return false;
	World->SetGameInstance(Game.Get());
	APlayerState* Player = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("Authority actor"), Player)) return false;

	// An open editor inspector may already be listening. Never reset someone else's delegate.
	const bool bPreviouslyObserved = EFGameplayTrace::OnRecord().IsBound();
	TestTrue(TEXT("Idle tracing allocates no IDs"), bPreviouslyObserved || EFGameplayTrace::NewId() == 0);
	TArray<FEFGameplayTraceEntry> Rows;
	bool bSuppressedDuringNotification = true;
	const FDelegateHandle Observer = EFGameplayTrace::OnRecord().AddLambda(
		[&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
		{
			if (Owner != Game.Get()) return;
			Rows.Add(Entry);
			bSuppressedDuringNotification &= !EFGameplayTrace::IsEnabled() && EFGameplayTrace::NewId() == 0;
		});
	ON_SCOPE_EXIT { EFGameplayTrace::OnRecord().Remove(Observer); };
	TestTrue(TEXT("Listener enables observation"), EFGameplayTrace::IsEnabled());

	FEFGameplayAction Action;
	Action.ActionTag = EFGameplayActions::ItemCollected;
	Action.Instigator = Player;
	Action.Magnitude = 0.f;
	const int32 PriorMessages = Bus->GetRecentMessages().Num();
	AddExpectedMessage(TEXT("was not sent (InvalidMagnitude)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("Invalid action still fails"), Action.Publish());
	if (!TestEqual(TEXT("Rejection precedes delivery"), Rows.Num(), 1)) return false;
	TestTrue(TEXT("Concrete rejection reason"), Rows[0].Outcome == EEFTraceOutcome::Rejected &&
		Rows[0].Detail.Contains(TEXT("InvalidMagnitude")));
	TestTrue(TEXT("Preflight rejection has a channel but no delivery"), Rows[0].Origin.Channel ==
		EFGameplayActions::Channel.GetTag().ToString() && Rows[0].Origin.PublicationId == 0 && Rows[0].Origin.Delivered == INDEX_NONE);
	TestEqual(TEXT("No bus delivery after rejection"), Bus->GetRecentMessages().Num(), PriorMessages);

	Rows.Reset();
	Action.Magnitude = 1.f;
	Bus->BroadcastMessage(EFGameplayActions::Channel, Action);
	if (!TestEqual(TEXT("The generic bus traces both dispatch and delivery"), Rows.Num(), 2)) return false;
	TestTrue(TEXT("No listeners is distinct from a failed action"), Rows[0].Stage == TEXT("Action") &&
		Rows[1].Stage == TEXT("Bus") && Rows[1].Outcome == EEFTraceOutcome::Skipped &&
		Rows[1].Detail == TEXT("NoListeners") && Rows[0].Id != 0 && Rows[0].Id == Rows[1].Id);

	Rows.Reset();
	uint64 OuterId = 0, InnerId = 0, RestoredId = 0;
	uint64 GenericId = 0;
	TGuardValue<bool> AllowProjectTags(Bus->bRequireRegisteredChannels, false);
	FEFMessageListenerHandle Other = Bus->RegisterListener(EFGameplayActions::EnemyKilled,
		[&](FGameplayTag, const FInstancedStruct&) { GenericId = EFGameplayTrace::CurrentId(); });
	FEFMessageListenerHandle Listener = Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
		[&](FGameplayTag, const FEFGameplayAction& Received)
		{
			if (Received.ActionTag == EFGameplayActions::AbilityCommitted)
			{
				InnerId = EFGameplayTrace::CurrentId();
				return;
			}
			OuterId = EFGameplayTrace::CurrentId();
			Bus->BroadcastMessage(EFGameplayActions::EnemyKilled, FInstancedStruct());
			FEFGameplayAction Nested = Received;
			Nested.ActionTag = EFGameplayActions::AbilityCommitted;
			Nested.Publish();
			RestoredId = EFGameplayTrace::CurrentId();
		});
	const bool bPublished = Action.PublishFrom(Bus);
	Listener.Unregister();
	Other.Unregister();
	TestTrue(TEXT("Valid action still succeeds"), bPublished);
	TestTrue(TEXT("Each nested action gets a distinct ID"), OuterId && InnerId && OuterId != InnerId);
	TestTrue(TEXT("Nested generic messages cannot impersonate the action"), GenericId && GenericId != OuterId && GenericId != InnerId);
	TestEqual(TEXT("Parent ID restored inside listener"), RestoredId, OuterId);
	TestTrue(TEXT("No ID escapes the broadcast"), EFGameplayTrace::CurrentId() == 0);
	TestTrue(TEXT("Recording cannot recursively trace itself"), bSuppressedDuringNotification);
	if (!TestEqual(TEXT("Two actions and one generic delivery"), Rows.Num(), 5)) return false;
	TestTrue(TEXT("Delivery rows close in reverse dispatch order"), Rows[0].Id == OuterId && Rows[1].Id == GenericId &&
		Rows[2].Id == InnerId && Rows[3].Id == InnerId && Rows[4].Id == OuterId && Rows[4].Outcome == EEFTraceOutcome::Accepted);
	TestTrue(TEXT("One chain, distinct deliveries"), Rows[4].Origin.ChainId == OuterId && Rows[1].Origin.ChainId == OuterId &&
		Rows[2].Origin.ChainId == OuterId && Rows[0].Origin.PublicationId == Rows[4].Origin.PublicationId &&
		Rows[1].Origin.ParentPublicationId == Rows[0].Origin.PublicationId &&
		Rows[2].Origin.ParentPublicationId == Rows[0].Origin.PublicationId && Rows[4].Origin.Delivered == 1);
	TestEqual(TEXT("Explicit producer supplies the native source"), Rows[0].NativeClass, Bus->GetClass()->GetPathName());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFGameplayTraceMessagesTest, "ExtendedFoundation.GameplayTrace.Messages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFGameplayTraceMessagesTest::RunTest(const FString&)
{
	using namespace EFGameplayTrace;
	EFTest::FScopedGameInstance Game, Other;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	auto* OtherBus = Other.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !OtherBus || !Game.GetWorld() || !Other.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Other.GetWorld()->SetGameInstance(Other.Get());
	TGuardValue<bool> FirstTags(Bus->bRequireRegisteredChannels, false);
	TGuardValue<bool> SecondTags(OtherBus->bRequireRegisteredChannels, false);
	TArray<FEFGameplayTraceEntry> Rows;
	const auto Observer = OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
	{
		if (!Owner || Owner == Game.Get() || Owner == Other.Get()) Rows.Add(Entry);
	});
	ON_SCOPE_EXIT { OnRecord().Remove(Observer); ClearPlaytest(Game.Get()); ClearPlaytest(Other.Get()); };
	SetPlaytest(Game.Get(), TEXT("WindowA"), 1, 3);
	SetPlaytest(Other.Get(), TEXT("WindowB"), 2, 4);
	FContinuation First, Second;
	FEFTestMessage Payload;
	Payload.Label = TEXT("private-auth-token");
	auto Receiver = Bus->RegisterListener(EFTraceTestTags::First, [&](FGameplayTag, const FInstancedStruct&)
	{
		First = Capture();
		Bus->BroadcastMessage(EFTraceTestTags::Second, Payload);
		OtherBus->BroadcastMessage(EFTraceTestTags::First, Payload);
	});
	auto Peer = OtherBus->RegisterListener(EFTraceTestTags::First, [&](FGameplayTag, const FInstancedStruct&)
	{
		Second = Capture();
	});
	Bus->PublishFrom(Bus, EFTraceTestTags::First, Payload);
	Receiver.Unregister();
	Peer.Unregister();
	if (!TestEqual(TEXT("One delivery record per message"), Rows.Num(), 3)) return false;
	const auto Parent = Rows[2].Origin;
	TestTrue(TEXT("Outer publication known before child finishes"), Parent.PublicationId &&
		Parent.PublicationId == Rows[0].Origin.ParentPublicationId && Rows[0].Origin.Delivered == 0 &&
		Parent.Delivered == 1 && Parent.Channel == TEXT("Game.Test.GameplayTrace.First") &&
		Parent.PublisherClass == Bus->GetClass()->GetName() && Parent.PayloadType == FEFTestMessage::StaticStruct()->GetName());
	TestTrue(TEXT("No cross-PIE parent"), !Rows[1].Origin.ParentPublicationId &&
		Rows[1].Origin.ChainId != Parent.ChainId && Rows[1].Origin.Instance != Parent.Instance);
	SetPlaytest(Game.Get(), TEXT("LaterRun"), 1, 5);
	SetPlaytest(Other.Get(), TEXT("LaterPeer"), 1, 5);
	// Simulate a captured split-screen player after its original controller was replaced.
	First.Origin.Player = TEXT("Local.1");
	Second.Emit(TEXT("External"), EEFTraceOutcome::Changed, Payload.Label);
	First.Emit(TEXT("External"), EEFTraceOutcome::Changed, Payload.Label);
	{
		FScope Reply(First);
		Bus->BroadcastMessage(EFTraceTestTags::Second, Payload);
		RecordLocal(ELocalScope::Editor, TEXT("TestEditor"), TEXT("Editor.Result"), EEFTraceOutcome::Accepted);
	}
	AddExpectedMessage(TEXT("was not sent (WrongPayload)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Bus->BroadcastMessage(EFGameplayActions::Channel, Payload);
	if (!TestEqual(TEXT("Two callbacks, a child, an editor event and a refusal"), Rows.Num(), 8)) return false;
	TestTrue(TEXT("Reverse completions keep each originating world and step"),
		Rows[3].Playtest == TEXT("WindowB") && Rows[3].Step == 4 && Rows[3].World == Rows[1].World &&
		Rows[4].Playtest == TEXT("WindowA") && Rows[4].Step == 3 && Rows[4].World == Rows[2].World &&
		Rows[5].Playtest == TEXT("WindowA") && Rows[5].Origin.ParentPublicationId == Parent.PublicationId);
	TestTrue(TEXT("Only a related reply inherits the selected player"), Rows[3].Origin.Player.IsEmpty() &&
		Rows[4].Origin.Player == TEXT("Local.1") && Rows[5].Origin.Player == TEXT("Local.1") && Rows[6].Origin.Player.IsEmpty());
	TestTrue(TEXT("No editor attribution to the active game"), Rows[6].Origin.Scope == TEXT("Editor") &&
		Rows[6].Playtest.IsEmpty() && Rows[6].Origin.Channel.IsEmpty() && Rows[6].Origin.Instance.IsEmpty());
	TestTrue(TEXT("Rejection is not a zero-listener delivery"), Rows[7].Outcome == EEFTraceOutcome::Rejected &&
		Rows[7].Origin.Delivered == INDEX_NONE && !Rows[7].Origin.PublicationId);
	const FString Json = ToJson(Rows, 0);
	TestFalse(TEXT("No payload or private diagnostic content"), Json.Contains(Payload.Label));
	TArray<FEFGameplayTraceEntry> Copy;
	int32 Dropped = 0;
	TestTrue(TEXT("Round trip without another observation"), FromJson(Json, Copy, Dropped) && Rows.Num() == 8 &&
		ToJson(Copy, Dropped) == Json);
	const FString Invalid = Json.Replace(TEXT("\"originVersion\":1"), TEXT("\"originVersion\":2"));
	TestTrue(TEXT("Unsupported metadata keeps the current view"), !FromJson(Invalid, Copy, Dropped) &&
		ToJson(Copy, Dropped) == Json);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFGameplayTracePlaytestTest, "ExtendedFoundation.GameplayTrace.Playtest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFGameplayTracePlaytestTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game, Other;
	if (!TestNotNull(TEXT("First game"), Game.GetWorld()) || !TestNotNull(TEXT("Second game"), Other.GetWorld())) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Other.GetWorld()->SetGameInstance(Other.Get());
	TArray<FEFGameplayTraceEntry> Rows;
	const FDelegateHandle Observer = EFGameplayTrace::OnRecord().AddLambda(
		[&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
		{
			if (Owner == Game.Get() || Owner == Other.Get()) Rows.Add(Entry);
		});
	ON_SCOPE_EXIT
	{
		EFGameplayTrace::ClearPlaytest(Game.Get());
		EFGameplayTrace::OnRecord().Remove(Observer);
	};
	EFGameplayTrace::SetPlaytest(Game.Get(), TEXT("InventoryHarbor"), 2, 3);
	const auto Capture = [](const UObject* Context)
	{
		EFGameplayTrace::Record(Context, EFGameplayTrace::NewId(), TEXT("Test"), EEFTraceOutcome::Info, TEXT("Step"));
	};
	Capture(Game.GetWorld());
	Capture(Other.GetWorld());
	EFGameplayTrace::ClearPlaytest(Game.Get());
	Capture(Game.GetWorld());
	if (!TestEqual(TEXT("All observed worlds resolve to an owner"), Rows.Num(), 3)) return false;
	TestTrue(TEXT("Detached row retains playtest context"), Rows[0].Playtest == TEXT("InventoryHarbor") &&
		Rows[0].Attempt == 2 && Rows[0].Step == 3);
	TestTrue(TEXT("No cross-instance leakage"), Rows[1].Playtest.IsEmpty() && Rows[1].Attempt == 0 && Rows[1].Step == 0);
	TestTrue(TEXT("No stale run after cleanup"), Rows[2].Playtest.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFGameplayContinuationTest, "ExtendedFoundation.GameplayTrace.Continuation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFGameplayContinuationTest::RunTest(const FString& Parameters)
{
	using namespace EFGameplayTrace;
	EFTest::FScopedGameInstance Game, Other;
	if (!Game.GetWorld() || !Other.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Other.GetWorld()->SetGameInstance(Other.Get());
	TArray<FEFGameplayTraceEntry> Rows;
	const auto Handle = OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
	{
		if (Owner == Game.Get()) Rows.Add(Entry);
	});
	ON_SCOPE_EXIT { OnRecord().Remove(Handle); ClearPlaytest(Game.Get()); };
	SetPlaytest(Game.Get(), TEXT("FirstRun"), 1, 2);
	const FContinuation First = Capture(Game.Get());
	TestTrue(TEXT("Scoped capture needs an owning game"), First.Id && !Capture().Id);
	FContinuation Pending;
	{
		FScope FromAction(First);
		Pending = Capture();
		TestEqual(TEXT("Deferred child keeps chain"), Pending.Id, First.Id);
		TestTrue(TEXT("Concurrent requests get distinct operations"), Pending.Operation && Pending.Operation != First.Operation);
		TestTrue(TEXT("Different PIE games cannot inherit"), Capture(Other.Get()).Id != First.Id);
	}
	SetPlaytest(Game.Get(), TEXT("NextRun"), 4, 5);
	const FContinuation Next = Capture(Game.Get());
	{
		FScope Unrelated(Next);
		Pending.Emit(TEXT("SQL.Result"), EEFTraceOutcome::Accepted, TEXT("Complete"));
		{
			FScope Reply(Pending);
			Capture(Game.Get()).Emit(TEXT("Save.Request"), EEFTraceOutcome::Info, TEXT("Queued"));
		}
		TestEqual(TEXT("Outer chain restored"), CurrentId(), Next.Id);
	}
	TestEqual(TEXT("No leaked context"), CurrentId(), uint64(0));
	if (!TestEqual(TEXT("Two completions observed"), Rows.Num(), 2)) return false;
	for (const auto& Row : Rows)
		TestTrue(TEXT("Late work belongs to original run and step"), Row.Id == First.Id && Row.Operation &&
			Row.ElapsedMs >= 0 && Row.Playtest == TEXT("FirstRun") && Row.Attempt == 1 && Row.Step == 2);
	TestTrue(TEXT("Save has a separate duration"), Rows[0].Operation != Rows[1].Operation);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFGameplayTraceJsonTest, "ExtendedFoundation.GameplayTrace.Json",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFGameplayTraceJsonTest::RunTest(const FString& Parameters)
{
	FEFGameplayTraceEntry Example;
	Example.Id = 9007199254740993ULL; // A JSON number would not survive a round trip through double.
	Example.Stage = TEXT("Quest.Run");
	Example.Outcome = EEFTraceOutcome::Duplicate;
	Example.Detail = TEXT("Test \"A\"\nDuplicateEvent");
	Example.Playtest = TEXT("InventoryHarbor");
	Example.Attempt = 2;
	Example.Step = 4;
	Example.NativeClass = TEXT("/Script/Engine.PlayerState");
	Example.Asset = TEXT("/Game/Quests/Routes.Routes");
	TArray<FEFGameplayTraceEntry> Loaded;
	int32 Dropped = 0;
	const FString Json = EFGameplayTrace::ToJson({Example}, 5);
	if (!TestTrue(TEXT("Read own recording"), EFGameplayTrace::FromJson(Json, Loaded, Dropped)) ||
		!TestEqual(TEXT("One restored row"), Loaded.Num(), 1)) return false;
	TestEqual(TEXT("Exact 64-bit ID"), Loaded[0].Id, Example.Id);
	TestEqual(TEXT("Recording round trip preserves all metadata"), EFGameplayTrace::ToJson(Loaded, Dropped), Json);

	const auto Reject = [&](const FString& Input)
	{
		TestFalse(TEXT("Invalid import refused"), EFGameplayTrace::FromJson(Input, Loaded, Dropped));
		TestEqual(TEXT("Failed import preserves rows and drop count"), EFGameplayTrace::ToJson(Loaded, Dropped), Json);
	};
	FEFGameplayTraceEntry Timed = Example;
	Timed.Operation = Example.Id + 1;
	Timed.ElapsedMs = 37.25;
	TArray<FEFGameplayTraceEntry> TimedRows;
	int32 TimedDrops = 0;
	TestTrue(TEXT("Read old and new rows together"), EFGameplayTrace::FromJson(EFGameplayTrace::ToJson({Example, Timed}, 0), TimedRows, TimedDrops)
		&& TimedRows.Num() == 2 && !TimedRows[0].Operation && TimedRows[1].Operation == Timed.Operation && TimedRows[1].ElapsedMs == 37.25);
	Timed.ElapsedMs = -1;
	Reject(EFGameplayTrace::ToJson({Timed}, 0));
	Reject(Json.Replace(TEXT("\"id\":"), TEXT("\"elapsedMs\":1,\"id\":")));
	Reject(TEXT("{"));
	Reject(TEXT("{\"version\":2,\"events\":[],\"dropped\":0}"));
	Reject(EFGameplayTrace::ToJson({Example}, -1));
	Reject(TEXT("{\"version\":1,\"dropped\":0.5,\"events\":[]}"));
	Reject(TEXT("{\"version\":\"1\",\"dropped\":0,\"events\":[]}"));
	Reject(Json.Replace(TEXT("\"Duplicate\""), TEXT("\"Unknown\"")));
	FEFGameplayTraceEntry Invalid = Example;
	Invalid.Id = 0;
	Reject(EFGameplayTrace::ToJson({Example, Invalid}, 9));
	Invalid = Example;
	Invalid.Stage = FString::ChrN(129, TEXT('X'));
	Reject(EFGameplayTrace::ToJson({Example, Invalid}, 9));
	TArray<FEFGameplayTraceEntry> TooMany;
	TooMany.Init(Example, EFGameplayTrace::MaxRows + 1);
	Reject(EFGameplayTrace::ToJson(TooMany, 9));
	// UTF-8 bytes, not just TCHAR count, determine the disk budget.
	Example.Detail = FString::ChrN(2048, TCHAR(0x754C));
	TooMany.Init(Example, EFGameplayTrace::MaxRows);
	TooMany.Last().Id = 44;
	int32 Lost = 7;
	const FString Limited = EFGameplayTrace::ToBoundedJson(MoveTemp(TooMany), Lost);
	TestTrue(TEXT("Oversized exports count dropped rows and preserve newest"),
		Lost > 7 && FTCHARToUTF8(*Limited).Length() <= EFGameplayTrace::MaxFileBytes &&
		EFGameplayTrace::FromJson(Limited, Loaded, Dropped) && Dropped == Lost &&
		Loaded.Num() + Lost == EFGameplayTrace::MaxRows + 7 && Loaded.Last().Id == 44);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
