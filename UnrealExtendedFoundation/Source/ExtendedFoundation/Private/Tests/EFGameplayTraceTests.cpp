// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Messages/EFGameplayAction.h"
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
	TestFalse(TEXT("Invalid action still fails"), Action.Publish());
	if (!TestEqual(TEXT("Rejection precedes delivery"), Rows.Num(), 1)) return false;
	TestTrue(TEXT("Concrete rejection reason"), Rows[0].Outcome == EEFTraceOutcome::Rejected &&
		Rows[0].Detail.Contains(TEXT("InvalidMagnitude")));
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
	bool bUnrelatedHasNoId = false;
	FEFMessageListenerHandle Other = Bus->RegisterListener(EFGameplayActions::EnemyKilled,
		[&](FGameplayTag, const FInstancedStruct&) { bUnrelatedHasNoId = EFGameplayTrace::CurrentId() == 0; });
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
	TestTrue(TEXT("Unrelated nested message is isolated"), bUnrelatedHasNoId);
	TestEqual(TEXT("Parent ID restored inside listener"), RestoredId, OuterId);
	TestTrue(TEXT("No ID escapes the broadcast"), EFGameplayTrace::CurrentId() == 0);
	TestTrue(TEXT("Recording cannot recursively trace itself"), bSuppressedDuringNotification);
	if (!TestEqual(TEXT("Only gameplay actions generate rows"), Rows.Num(), 4)) return false;
	TestTrue(TEXT("Delivery rows close in reverse dispatch order"), Rows[0].Id == OuterId && Rows[1].Id == InnerId &&
		Rows[2].Id == InnerId && Rows[3].Id == OuterId && Rows[3].Outcome == EEFTraceOutcome::Accepted);
	TestEqual(TEXT("Explicit producer supplies the native source"), Rows[0].NativeClass, Bus->GetClass()->GetPathName());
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
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
