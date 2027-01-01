// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetLoadSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Assets/EFAsyncLoadAssetGroup.h"
#include "Assets/EFAssetDiagnosticsInternal.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeExit.h"
#include "EFTestAsyncAction.h"
#include "Messages/EFGameplayTrace.h"
#include "Messages/EFMessageSubsystem.h"
#include "Status/EFServiceStatus.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

// Manual clock and transport. Complete in any order, including after a logical cancellation.
// Only unknown paths enter this transport. Resident objects and type checks use the real engine.
struct FEFAssetLoadTestAccess
{
	TArray<TFunction<void(bool)>> Replies;
	TArray<TArray<FSoftObjectPath>> Starts;
	double Now = 100.0;
	bool bAccept = true;
	EFTest::FScopedGameInstance Game;
	UEFAssetLoadSubsystem* Loader = nullptr;

	FEFAssetLoadTestAccess()
	{
		if (!Game.GetWorld()) return;
		Game.GetWorld()->SetGameInstance(Game.Get());
		Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
		if (!Loader) return;
		Loader->TestClock = [this]() { return Now; };
		Loader->TestStart = [this](const TArray<FSoftObjectPath>& Paths, TFunction<void(bool)> Reply)
		{
			Starts.Add(Paths);
			if (!bAccept) return false;
			Replies.Add(MoveTemp(Reply));
			return true;
		};
	}

	void Tick() const { Loader->PumpForTests(); }
	void CloseWorld() const { Loader->OnWorldCleanup(Game.GetWorld(), false, true); }

	static FEFAssetItem ResidentClass()
	{
		FEFAssetItem Item;
		Item.Path = FSoftObjectPath(AActor::StaticClass()->GetPathName());
		Item.bClassReference = true;
		Item.ExpectedClass = AActor::StaticClass();
		return Item;
	}

	static FEFAssetItem PendingObject()
	{
		FEFAssetItem Item;
		Item.Path = FSoftObjectPath(GetTransientPackage()->GetPathName() + TEXT(".EFAssetTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
		Item.ExpectedClass = UObject::StaticClass();
		return Item;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetMessageTest, "ExtendedFoundation.Messages.AssetResult",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetMessageTest::RunTest(const FString&)
{
	TArray<FEFAssetCompletedMessage> Results;
	FEFAssetLoadTestAccess F;
	auto* Bus = F.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!F.Loader || !Bus) return false;
	auto Handle = Bus->RegisterListener<FEFAssetCompletedMessage>(EFAssetMessages::Completed,
		[&](FGameplayTag, const FEFAssetCompletedMessage& Event) { Results.Add(Event); });
	int32 Completions = 0;
	auto Done = [&Completions](const FEFAssetBatchResult&) { ++Completions; };
	const auto Ticket = F.Loader->RequestAssets(F.Game.Get(), {}, {}, Done);
	F.Tick();
	TestTrue(TEXT("A single summary identifies the ticket"), Results.Num() == 1 && Results[0].bSuccess &&
		Results[0].Session == Ticket.Session && Results[0].RequestId == Ticket.Id);
	const auto Pending = F.Loader->RequestAssets(F.Game.Get(), {F.PendingObject()}, {}, Done);
	if (!TestTrue(TEXT("Cancellation accepted"), F.Loader->CancelRequest(Pending))) return false;
	F.Tick();
	for (auto& Reply : F.Replies) Reply(false);
	F.Tick();
	TestTrue(TEXT("Late transport cannot duplicate cancellation"), Results.Num() == 2 && Completions == 2 &&
		!Results.Last().bSuccess && Results.Last().RequestId == Pending.Id);
	Handle.Unregister();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetBatchTest, "ExtendedFoundation.Assets.Batch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetBatchTest::RunTest(const FString&)
{
	TArray<FEFAssetBatchResult> Results;
	FEFAssetLoadTestAccess F;
	auto* Loader = F.Loader;
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;
	auto Collect = [&Results](const FEFAssetBatchResult& Result) { Results.Add(Result); };
	TestFalse(TEXT("Invalid owner cannot start work"), Loader->RequestAssets(nullptr, {}, {}, Collect).IsValid());
	const auto Empty = Loader->RequestAssets(F.Game.Get(), {}, {}, Collect);
	TestTrue(TEXT("Empty group gets a ticket before completion"), Empty.IsValid() && Results.IsEmpty());
	F.Tick();
	if (!TestEqual(TEXT("One empty result"), Results.Num(), 1)) return false;
	TestTrue(TEXT("Empty success carries no retention"), Results[0].Result.IsSuccess() && !Results[0].Lease.IsValid() &&
		Results[0].RequestId.Id == Empty.Id && Results[0].Items.IsEmpty());

	const FEFAssetItem Actor = F.ResidentClass();
	FEFAssetItem WrongBase = Actor;
	WrongBase.ExpectedClass = UTexture2D::StaticClass();
	WrongBase.bRequired = false;
	FEFAssetItem Unset;
	Unset.bRequired = false;
	Loader->RequestAssets(F.Game.Get(), { Actor, WrongBase, Unset, Actor }, {}, Collect);
	TestEqual(TEXT("Resident results are also deferred"), Results.Num(), 1);
	F.Tick();
	if (!TestTrue(TEXT("One outcome per input, duplicates included"), Results.Num() == 2 && Results[1].Items.Num() == 4)) return false;
	const auto& Batch = Results[1];
	TestTrue(TEXT("Optional type error does not block"), Batch.Result.IsSuccess() && Batch.OptionalFailures == 1);
	TestTrue(TEXT("Class, incompatible type, optional null, class"), Batch.Items[0].Object.Get() == AActor::StaticClass() &&
		Batch.Items[1].Result.HasCode(TEXT("TypeMismatch")) && Batch.Items[2].bUnset &&
		Batch.Items[3].Object.Get() == Batch.Items[0].Object.Get());
	TestTrue(TEXT("Resident-only path never went to disk"), F.Starts.IsEmpty());
	TestTrue(TEXT("One group keeps a single unique path"), Loader->GetAssetSnapshot().HeldPaths == 1 && Loader->GetAssetSnapshot().ActiveLeases == 1);
	const auto Copy = Batch.Lease;
	TestTrue(TEXT("Release once"), Loader->ReleaseLease(Batch.Lease));
	TestFalse(TEXT("Copying a key does not duplicate ownership"), Loader->ReleaseLease(Copy));

	WrongBase.bRequired = true;
	Unset.bRequired = true;
	Loader->RequestAssets(F.Game.Get(), { Actor, WrongBase, Unset }, {}, Collect);
	F.Tick();
	if (!TestTrue(TEXT("Required errors returned"), Results.Num() == 3 && Results[2].Items.Num() == 3)) return false;
	TestTrue(TEXT("First required error wins in input order"), Results[2].Result.HasCode(TEXT("TypeMismatch")) &&
		Results[2].Items[2].Result.HasCode(EFResultCodes::InvalidArgument));
	TestTrue(TEXT("Partial failure grants no lease"), !Results[2].Lease.IsValid() && Loader->GetAssetSnapshot().HeldPaths == 0);

	FEFAssetItem Subobject;
	Subobject.Path = FSoftObjectPath(TEXT("/Game/ExtendedFoundationTests/Outer.Outer:Child"));
	Loader->RequestAssets(F.Game.Get(), { Subobject }, {}, Collect);
	F.Tick();
	TestTrue(TEXT("A subobject is rejected before starting the loader"), Results.Num() == 4 &&
		Results[3].Result.HasCode(EFResultCodes::InvalidArgument) && F.Starts.IsEmpty());

	// A resident guard keeps the object alive, but its original path may stop resolving before delivery.
	const auto Original = F.PendingObject();
	UObject* Resident = NewObject<UEFTestAsyncAction>(GetTransientPackage(), FName(*Original.Path.GetAssetName()), RF_Transient);
	const auto Ticket = Loader->RequestAssets(F.Game.Get(), { Original }, {}, Collect);
	if (!TestTrue(TEXT("Resident hit waits for delivery"), Ticket.IsValid() && Results.Num() == 4 && F.Starts.IsEmpty())) return false;
	const FString NewName = Original.Path.GetAssetName() + TEXT("_Moved");
	if (!TestTrue(TEXT("Rename removes the requested path"), Resident->Rename(*NewName, GetTransientPackage(),
		REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty) && !Original.Path.ResolveObject())) return false;
	F.Tick();
	TestTrue(TEXT("A renamed cache hit cannot grant a lease under the old path"), Results.Num() == 5 &&
		Results[4].RequestId == Ticket && Results[4].Result.HasCode(TEXT("NotFound")) && !Results[4].Lease.IsValid() &&
		Results[4].Items.Num() == 1 && !Results[4].Items[0].Object.IsValid() && Loader->GetAssetSnapshot().HeldPaths == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetLifetimeTest, "ExtendedFoundation.Assets.Lifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetLifetimeTest::RunTest(const FString&)
{
	TArray<FEFAssetBatchResult> A, B;
	FEFAssetLoadTestAccess F;
	auto* Loader = F.Loader;
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;
	const auto Item = F.PendingObject();
	const auto First = Loader->RequestAssets(F.Game.Get(), { Item, Item }, {}, [&A](const auto& Result) { A.Add(Result); });
	const auto Second = Loader->RequestAssets(F.Game.Get(), { Item }, {}, [&B](const auto& Result) { B.Add(Result); });
	if (!TestTrue(TEXT("Distinct transport per caller"), F.Replies.Num() == 2 && F.Starts.Num() == 2)) return false;
	TestTrue(TEXT("Duplicates collapsed before loading"), F.Starts[0].Num() == 1 && F.Starts[0][0] == Item.Path);
	TestTrue(TEXT("Cancel once"), Loader->CancelRequest(First));
	TestFalse(TEXT("Cannot cancel twice"), Loader->CancelRequest(First));
	TestTrue(TEXT("Delivery deferred, including cancellation"), A.IsEmpty() && B.IsEmpty());

	const TWeakObjectPtr<UObject> Asset(NewObject<UEFTestAsyncAction>(GetTransientPackage(), FName(*Item.Path.GetAssetName()), RF_Transient));
	if (!TestTrue(TEXT("Simulated load resolved"), Asset.IsValid() && Item.Path.ResolveObject() == Asset.Get())) return false;
	F.Replies[1](false);
	F.Replies[0](false);
	F.Tick();
	if (!TestTrue(TEXT("One callback each"), A.Num() == 1 && B.Num() == 1)) return false;
	TestTrue(TEXT("Cancellation did not disturb the second caller"), A[0].Result.IsCancelled() && !A[0].Lease.IsValid() &&
		B[0].Result.IsSuccess() && B[0].Lease.IsValid() && B[0].RequestId.Id == Second.Id);
	TestFalse(TEXT("Cancel after completion has no effect"), Loader->CancelRequest(Second));
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("Live lease owns object through GC"), Asset.IsValid());
	TestTrue(TEXT("Remaining caller can release"), Loader->ReleaseLease(B[0].Lease));
	F.Tick();
	TestTrue(TEXT("No outstanding work or retention"), Loader->GetAssetSnapshot().PendingRequests == 0 &&
		Loader->GetAssetSnapshot().ActiveLeases == 0 && Loader->GetAssetSnapshot().HeldPaths == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetEngineStreamTest, "ExtendedFoundation.Assets.EngineStream",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetEngineStreamTest::RunTest(const FString&)
{
	// No test transport or manual pump. A cold run exercises the streamable manager and game-thread ticker.
	const auto Game = MakeShared<EFTest::FScopedGameInstance>();
	if (!TestNotNull(TEXT("Test world"), Game->GetWorld())) return false;
	Game->GetWorld()->SetGameInstance(Game->Get());
	auto* Loader = Game->GetSubsystem<UEFAssetLoadSubsystem>();
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;

	FEFAssetItem Cube;
	Cube.Path = FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube"));
	Cube.ExpectedClass = UStaticMesh::StaticClass();
	const auto Results = MakeShared<TArray<FEFAssetBatchResult>>();
	const auto Ticket = Loader->RequestAssets(Game->Get(), { Cube, Cube }, {},
		[Results](const FEFAssetBatchResult& Result) { Results->Add(Result); });
	if (!TestTrue(TEXT("Engine request accepted before delivery"), Ticket.IsValid() && Results->IsEmpty())) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("tracked engine cube"), [Results] { return !Results->IsEmpty(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Game, Ticket, Results]
	{
		if (!TestEqual(TEXT("One engine result"), Results->Num(), 1)) return;
		const auto& Batch = (*Results)[0];
		TestTrue(TEXT("Cube available in both rows"), Batch.RequestId == Ticket && Batch.Result.IsSuccess() &&
			Batch.Items.Num() == 2 && Cast<UStaticMesh>(Batch.Items[0].Object.Get()) &&
			Batch.Items[0].Object == Batch.Items[1].Object);
		auto* Service = Game->GetSubsystem<UEFAssetLoadSubsystem>();
		TestTrue(TEXT("One path retained until release"), Service->GetAssetSnapshot().HeldPaths == 1 &&
			Service->ReleaseLease(Batch.Lease) && Service->GetAssetSnapshot().HeldPaths == 0);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetDeadlinesTest, "ExtendedFoundation.Assets.Deadlines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetDeadlinesTest::RunTest(const FString&)
{
	TArray<FEFAssetBatchResult> Results;
	FEFAssetLoadTestAccess F;
	auto* Loader = F.Loader;
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;
	auto Collect = [&Results](const FEFAssetBatchResult& Result) { Results.Add(Result); };
	const auto Pending = F.PendingObject();
	FEFAssetRequestOptions Options;
	Options.TimeoutSeconds = 1.f;
	Loader->RequestAssets(F.Game.Get(), { Pending }, Options, Collect);
	if (!TestEqual(TEXT("First transport"), F.Replies.Num(), 1)) return false;
	F.Now += 2.0;
	F.Replies[0](false);
	F.Tick();
	TestTrue(TEXT("Deadline wins over late transport"), Results.Num() == 1 && Results[0].Result.IsTimedOut());
	TestEqual(TEXT("One timeout"), Loader->GetAssetSnapshot().Timeouts, 1);
	F.Replies[0](true);
	F.Tick();
	TestTrue(TEXT("Late cancel ignored after timeout"), Results.Num() == 1 && Loader->GetAssetSnapshot().PendingRequests == 0 &&
		Loader->GetAssetSnapshot().ActiveLeases == 0);

	Options.TimeoutSeconds = 0.f;
	Loader->RequestAssets(F.Game.Get(), { Pending }, Options, Collect);
	if (!TestEqual(TEXT("Second transport"), F.Replies.Num(), 2)) return false;
	F.Now += 100.0;
	F.Tick();
	TestEqual(TEXT("Zero disables timeout"), Results.Num(), 1);
	F.Replies[1](false);
	F.Tick();
	TestTrue(TEXT("Transport ended without an object"), Results.Num() == 2 && Results[1].Result.HasCode(TEXT("NotFound")));

	Loader->RequestAssets(F.Game.Get(), { Pending }, Options, Collect);
	if (!TestEqual(TEXT("Third transport"), F.Replies.Num(), 3)) return false;
	F.Replies[2](true);
	F.Tick();
	TestTrue(TEXT("Backend cancellation delivered"), Results.Num() == 3 && Results[2].Result.IsCancelled());

	F.bAccept = false;
	Loader->RequestAssets(F.Game.Get(), { Pending }, Options, Collect);
	F.Tick();
	TestTrue(TEXT("No handle cannot hang"), Results.Num() == 4 && Results[3].Result.HasCode(EFResultCodes::NotAvailable));

	const auto Queued = Loader->RequestAssets(F.Game.Get(), { F.ResidentClass() }, Options, Collect);
	TestTrue(TEXT("Cancel a queued resident success before delivery"), Loader->CancelRequest(Queued));
	F.Tick();
	TestTrue(TEXT("No lease for cancelled success"), Results.Num() == 5 && Results[4].Result.IsCancelled() &&
		Loader->GetAssetSnapshot().ActiveLeases == 0 && Loader->GetAssetSnapshot().PendingRequests == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetScopeTest, "ExtendedFoundation.Assets.Scope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetScopeTest::RunTest(const FString&)
{
	FEFAssetLease Local, Persistent, Foreign;
	int32 Deliveries = 0;
	int32 Abandoned = 0;
	FEFAssetLoadTestAccess F, Other;
	if (!TestTrue(TEXT("Both game instances initialized"), F.Loader && Other.Loader)) return false;
	const auto Actor = F.ResidentClass();
	FEFAssetRequestOptions Travel;
	Travel.Scope = EEFAssetLoadScope::GameInstance;
	const auto First = F.Loader->RequestAssets(F.Game.Get(), { Actor }, {}, [&Local](const auto& Batch) { Local = Batch.Lease; });
	F.Loader->RequestAssets(F.Game.Get(), { Actor }, Travel, [&Persistent](const auto& Batch) { Persistent = Batch.Lease; });
	const auto Second = Other.Loader->RequestAssets(Other.Game.Get(), { Actor }, {}, [&Foreign](const auto& Batch) { Foreign = Batch.Lease; });
	TestTrue(TEXT("IDs isolated between instances"), First.IsValid() && Second.IsValid() && First.Session != Second.Session);
	TestFalse(TEXT("Foreign cancellation refused"), Other.Loader->CancelRequest(First));
	F.Tick();
	Other.Tick();
	TestTrue(TEXT("Separate lifetime for each group"), Local.IsValid() && Persistent.IsValid() && Foreign.IsValid() &&
		F.Loader->GetAssetSnapshot().ActiveLeases == 2 && F.Loader->GetAssetSnapshot().HeldPaths == 1);
	TestFalse(TEXT("Foreign release refused"), F.Loader->ReleaseLease(Foreign));

	const auto Pending = F.PendingObject();
	auto Reply = [&Deliveries](const FEFAssetBatchResult&) { ++Deliveries; };
	auto Abandon = [&Abandoned]() { ++Abandoned; };
	F.Loader->RequestAssets(F.Game.Get(), { Pending }, {}, Reply, Abandon);
	F.CloseWorld();
	F.Tick();
	TestTrue(TEXT("World teardown abandons only its pending work"), Deliveries == 0 && Abandoned == 1 &&
		F.Loader->GetAssetSnapshot().PendingRequests == 0);
	TestFalse(TEXT("World lease expired"), F.Loader->ReleaseLease(Local));
	TestTrue(TEXT("Game instance lease survives"), F.Loader->ReleaseLease(Persistent));
	TestTrue(TEXT("Other game survives"), Other.Loader->ReleaseLease(Foreign));

	UObject* Owner = NewObject<UEFTestAsyncAction>(Other.Game.Get());
	Other.Loader->RequestAssets(Owner, { Actor }, Travel, Reply);
	Other.Tick();
	if (!TestTrue(TEXT("Owner holds a lease"), Deliveries == 1 && Other.Loader->GetAssetSnapshot().ActiveLeases == 1)) return false;
	Other.Loader->RequestAssets(Owner, { Pending }, Travel, Reply, Abandon);
	Owner->MarkAsGarbage();
	Other.Tick();
	TestTrue(TEXT("Loss of owner ends both work and retention"), Deliveries == 1 && Abandoned == 2 &&
		Other.Loader->GetAssetSnapshot().ActiveLeases == 0 && Other.Loader->GetAssetSnapshot().PendingRequests == 0);
	for (auto& Late : Other.Replies) Late(false);
	Other.Tick();
	TestTrue(TEXT("Lost owner receives no late reply"), Deliveries == 1 && Abandoned == 2);

	UObject* Moved = NewObject<UEFTestAsyncAction>(Other.Game.Get());
	Other.Loader->RequestAssets(Moved, { Actor }, Travel, Reply, Abandon);
	if (!TestTrue(TEXT("Move the owner into a different instance"), Moved->Rename(nullptr, F.Game.Get(),
		REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty))) return false;
	Other.Tick();
	TestTrue(TEXT("Instance scope never crosses into another game"), Deliveries == 1 && Abandoned == 3 &&
		Other.Loader->GetAssetSnapshot().ActiveLeases == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetReentryTest, "ExtendedFoundation.Assets.Reentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetReentryTest::RunTest(const FString&)
{
	FEFAssetRequestId Nested;
	int32 Deliveries = 0;
	FEFAssetLoadTestAccess F;
	auto* Loader = F.Loader;
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;
	const auto First = Loader->RequestAssets(F.Game.Get(), { F.ResidentClass() }, {}, [&](const FEFAssetBatchResult& Batch)
	{
		++Deliveries;
		TestFalse(TEXT("Remove completed work before callback"), Loader->CancelRequest(Batch.RequestId));
		TestTrue(TEXT("Safe to release in callback"), Loader->ReleaseLease(Batch.Lease));
		Nested = Loader->RequestAssets(F.Game.Get(), {}, {}, [&Deliveries](const auto&) { ++Deliveries; });
	});
	F.Tick();
	TestTrue(TEXT("Reentrant work waits for another turn"), Nested.IsValid() && Nested != First && Deliveries == 1);
	TestFalse(TEXT("Old ID cannot stop new work"), Loader->CancelRequest(First));
	F.Tick();
	TestTrue(TEXT("Both callbacks invoked exactly once"), Deliveries == 2 && Loader->GetAssetSnapshot().PendingRequests == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetNodeTest, "ExtendedFoundation.Assets.Blueprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetNodeTest::RunTest(const FString&)
{
	FEFAssetLoadTestAccess F;
	if (!TestNotNull(TEXT("Asset load subsystem"), F.Loader)) return false;
	auto* Success = NewObject<UEFTestAsyncAction>();
	auto* Failure = NewObject<UEFTestAsyncAction>();
	const auto Node = [&]()
	{
		auto* Action = UEFAsyncLoadAssetGroup::LoadAssetGroup(F.Game.Get(), { F.ResidentClass() }, {});
		Action->OnSuccess.AddDynamic(Success, &UEFTestAsyncAction::ReceiveAssetGroup);
		Action->OnFailure.AddDynamic(Failure, &UEFTestAsyncAction::ReceiveAssetGroup);
		Action->Activate();
		return Action;
	};

	auto* Completed = Node();
	TestTrue(TEXT("No inline success"), Completed->IsActive() && Success->AssetReplies == 0);
	F.Tick();
	if (!TestTrue(TEXT("One successful pin"), Success->AssetReplies == 1 && Success->LastBatch.Items.Num() == 1 &&
		Completed->IsFinished() && Success->LastBatch.Result.IsSuccess())) return false;
	TestTrue(TEXT("Blueprint accessor"), UEFAssetResultLibrary::GetLoadedAsset(Success->LastBatch.Items[0]) == AActor::StaticClass());
	F.Loader->ReleaseLease(Success->LastBatch.Lease);

	auto* Cancelled = Node();
	Cancelled->Cancel();
	Cancelled->Cancel();
	F.Tick();
	TestTrue(TEXT("Cancellation emits one failure"), Failure->AssetReplies == 1 && Failure->LastBatch.Result.IsCancelled());
	auto* Destroyed = Node();
	Destroyed->MarkAsGarbage();
	Destroyed->ConditionalBeginDestroy();
	F.Tick();
	TestTrue(TEXT("Destroy suppresses both pins and releases all work"), Failure->AssetReplies == 1 && Success->AssetReplies == 1 &&
		F.Loader->GetAssetSnapshot().PendingRequests == 0 && F.Loader->GetAssetSnapshot().ActiveLeases == 0);
	return true;
}

#if !UE_BUILD_SHIPPING
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetDiagnosticsTest, "ExtendedFoundation.Assets.Diagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetDiagnosticsTest::RunTest(const FString&)
{
	TArray<FEFAssetLoadEvent> Calls;
	FEFAssetLoadTestAccess F;
	if (!TestNotNull(TEXT("Service"), F.Loader)) return false;
	const FDelegateHandle Listen = EFAssets::OnAssetEvent().AddLambda(
		[&](const UGameInstance* GI, const FEFAssetLoadEvent& Event)
		{
			if (GI == F.Game.Get()) Calls.Add(Event);
		});
	EFGameplayTrace::SetPlaytest(F.Game.Get(), TEXT("LoadTest"), 4, 2);
	FEFAssetRequestOptions Options;
	Options.Group = TEXT("Test.Asset");
	Options.TransitionId = 9007199254740993LL;
	FEFAssetLease Lease;
	TArray<FEFAssetItem> Items;
	Items.Init(F.ResidentClass(), FEFAssetLoadEvent::MaxRows + 2);
	const auto Id = F.Loader->RequestAssets(F.Game.Get(), Items, Options,
		[&Lease](const FEFAssetBatchResult& Batch) { Lease = Batch.Lease; });
	const auto HasLive = [Id](const TCHAR* Stage)
	{
		return EFAssets::GetLiveAssets().ContainsByPredicate([&](const FEFAssetLoadEvent& E)
		{
			return E.Session == Id.Session && E.RequestId == Id.Id && E.Stage == Stage;
		});
	};
	TestTrue(TEXT("Live pending request"), HasLive(TEXT("Pending")));
	EFGameplayTrace::SetPlaytest(F.Game.Get(), TEXT("OtherRun"), 1, 1);
	F.Now += .25;
	F.Tick();
	TestTrue(TEXT("Live lease replaces request"), HasLive(TEXT("LiveLease")) && !HasLive(TEXT("Pending")));
	F.Loader->ReleaseLease(Lease);
	TestFalse(TEXT("Inspector cannot extend retention"), HasLive(TEXT("LiveLease")));
	EFGameplayTrace::ClearPlaytest(F.Game.Get());
	EFAssets::OnAssetEvent().Remove(Listen);
	if (!TestEqual(TEXT("One request, completion and release"), Calls.Num(), 3)) return false;
	const auto& Done = Calls[1];
	TestTrue(TEXT("Attribution follows acceptance"), Done.Stage == TEXT("Completed") && Done.Playtest == TEXT("LoadTest") &&
		Done.Step == 2 && Done.Attempt == 4 && Done.DurationMs == 250.0 && Calls[2].LeaseId == Lease.Id);
	TestTrue(TEXT("Only diagnostic payload truncated"), Done.Items.Num() == Done.MaxRows && Done.TotalItems == Items.Num());
	const auto Json = EFAssets::ToJson(Calls, 3);
	TestTrue(TEXT("Export retains exact IDs, drops and truncation, no synthetic queue time"),
		Json.Contains(TEXT("\"9007199254740993\"")) && Json.Contains(TEXT("\"droppedEvents\":3")) &&
		Json.Contains(TEXT("\"omittedItems\":2")) && !Json.Contains(TEXT("queueMs")));
	const FString Status = FEFServiceStatusRegistry::FormatReport();
	TestTrue(TEXT("Process and instance scopes"), Status.Contains(TEXT("Assets.Process")) &&
		Status.Contains(Id.Session.ToString().Left(8)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetTraceIdentityTest, "ExtendedFoundation.Assets.TraceIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetTraceIdentityTest::RunTest(const FString&)
{
	TGuardValue<bool> Enabled(EFAssetMetricsPrivate::TestEnabled(), true);
	FEFAssetLoadEvent Previous;
	EFAssetLoadingPrivate::Stamp(Previous);
	const double Start = FPlatformTime::Seconds();
	EFAssets::BeginTraceContext(TEXT("BuildA"), TEXT("RunA"), TEXT("CaptureA"), Start);
	EFAssets::EndTraceContext(TEXT("capturea"));
	ON_SCOPE_EXIT
	{
		EFAssets::EndTraceContext(TEXT("CaptureA"));
		if (!Previous.CaptureSessionId.IsEmpty())
			EFAssets::BeginTraceContext(Previous.BuildId, Previous.RunId, Previous.CaptureSessionId,
				Previous.PlatformSeconds - Previous.CaptureElapsedSeconds);
	};

	FEFAssetLease FirstLease, SecondLease;
	FEFAssetLoadTestAccess A, B;
	if (!TestTrue(TEXT("Two initialized game instances"), A.Loader && B.Loader)) return false;
	TArray<FEFAssetLoadEvent> Events;
	int32 RequestSamples = 0;
	auto Observer = EFAssets::OnAssetEvent().AddLambda([&](const UGameInstance* Game, const FEFAssetLoadEvent& Event)
	{
		if (Game == A.Game.Get() || Game == B.Game.Get()) Events.Add(Event);
	});
	const auto MetricObserver = EFAssets::OnAssetMetric().AddLambda([&](const FGuid& Session, FName Id, const FEFAssetMetric& Sample)
	{
		if (Session.IsValid() && Id == TEXT("RequestCount") && Sample.Value == 1 && Sample.Samples == 1) ++RequestSamples;
	});
	ON_SCOPE_EXIT
	{
		if (Observer.IsValid()) EFAssets::OnAssetEvent().Remove(Observer);
		EFAssets::OnAssetMetric().Remove(MetricObserver);
	};
	const auto Actor = A.ResidentClass();
	const auto First = A.Loader->RequestAssets(A.Game.Get(), { Actor, Actor }, {}, [&](const auto& Batch) { FirstLease = Batch.Lease; });
	const auto Second = B.Loader->RequestAssets(B.Game.Get(), { Actor }, {}, [&](const auto& Batch) { SecondLease = Batch.Lease; });
	if (!TestTrue(TEXT("Same local ticket in different sessions"), First.IsValid() && Second.IsValid() &&
		First.Id == Second.Id && First.Session != Second.Session)) return false;
	A.Now += .125;
	B.Now += .25;
	A.Tick();
	B.Tick();
	TestTrue(TEXT("Releasing A leaves B's lease intact"), A.Loader->ReleaseLease(FirstLease) &&
		EFAssets::GetMetrics(First.Session).FindRef(TEXT("ActiveLeases")).Value == 0 &&
		EFAssets::GetMetrics(Second.Session).FindRef(TEXT("ActiveLeases")).Value == 1);
	B.CloseWorld();
	TestFalse(TEXT("World cleanup released second lease"), B.Loader->ReleaseLease(SecondLease));
	if (!TestEqual(TEXT("Two requests, two completions, two releases"), Events.Num(), 6)) return false;
	for (const auto& Event : Events)
	{
		TestTrue(TEXT("Capture identity independent of game instance"), Event.BuildId == TEXT("BuildA") &&
			Event.RunId == TEXT("RunA") && Event.CaptureSessionId == TEXT("CaptureA") &&
			Event.ProcessId == FPlatformProcess::GetCurrentProcessId() && Event.PlatformSeconds >= Start &&
			Event.CaptureElapsedSeconds == Event.PlatformSeconds - Start && Event.QueueMs < 0);
	}
	const auto Json = EFAssets::ToJson(Events, 2);
	TestTrue(TEXT("Partial trace carries both session IDs, loss and clock"), Json.Contains(First.Session.ToString()) &&
		Json.Contains(Second.Session.ToString()) && Json.Contains(TEXT("\"droppedEvents\":2")) &&
		Json.Contains(TEXT("\"timebase\":\"process_platform_seconds\"")) &&
		Json.Contains(TEXT("\"captureSessionId\":\"CaptureA\"")) && Json.Contains(TEXT("\"captureElapsedSeconds\":")) &&
		!Json.Contains(TEXT("\"queueMs\"")));
	TestTrue(TEXT("Two independent millisecond totals and no synthetic queue sample"),
		EFAssets::GetMetrics(First.Session).FindRef(TEXT("RequestMs")).Value == 125 &&
		EFAssets::GetMetrics(Second.Session).FindRef(TEXT("RequestMs")).Value == 250 &&
		!EFAssets::GetMetrics(First.Session).Contains(TEXT("QueueMs")) && RequestSamples == 2);

	FEFAssetLoadLimits Limits;
	Limits.MaxConcurrent = Limits.MaxQueued = 1;
	Limits.AgeSeconds = 1;
	if (!TestTrue(TEXT("Limit to one active request"), A.Loader->ConfigureLoadLimits(Limits))) return false;
	auto Ignore = [](const FEFAssetBatchResult&) {};
	const auto Active = A.Loader->RequestAssets(A.Game.Get(), { A.PendingObject() }, {}, Ignore);
	FEFAssetRequestOptions Options;
	Options.TimeoutSeconds = .25f;
	const auto Waiting = A.Loader->RequestAssets(A.Game.Get(), { A.PendingObject() }, Options, Ignore);
	if (!TestTrue(TEXT("Only the waiting group occupies queue capacity"), A.Replies.Num() == 1 &&
		EFAssets::GetMetrics(First.Session).FindRef(TEXT("QueuedRequests")).Value == 1)) return false;
	A.Now += .25;
	A.Tick();
	A.Loader->CancelRequest(Active);
	A.Tick();
	A.Replies[0](false);
	A.Tick();
	const auto Metrics = EFAssets::GetMetrics(First.Session);
	TestTrue(TEXT("Exactly one outcome per request despite late completion"), Metrics.FindRef(TEXT("RequestCount")).Value == 3 &&
		Metrics.FindRef(TEXT("RequestMs")).Samples == 3 && Metrics.FindRef(TEXT("TimeoutCount")).Value == 1 &&
		Metrics.FindRef(TEXT("CancelledCount")).Value == 1 && Metrics.FindRef(TEXT("ReadyCount")).Value == 1 &&
		Metrics.FindRef(TEXT("LeaseReleaseCount")).Value == 1 && RequestSamples == 4);
	TestTrue(TEXT("Only the real wait contributed a sample"), Metrics.FindRef(TEXT("QueueMs")).Samples == 1 &&
		Metrics.FindRef(TEXT("QueueMs")).Value == 250 && Metrics.FindRef(TEXT("QueuedRequests")).Value == 0 &&
		Events.ContainsByPredicate([&](const auto& Event)
		{
			return Event.Session == Waiting.Session && Event.RequestId == Waiting.Id &&
				Event.Stage == TEXT("Completed") && Event.QueueMs == 250;
		}));
	TestTrue(TEXT("Other instance totals unchanged"), EFAssets::GetMetrics(Second.Session).FindRef(TEXT("RequestCount")).Value == 1);
	{
		TGuardValue<bool> Disabled(EFAssetMetricsPrivate::TestEnabled(), false);
		A.Loader->RequestAssets(A.Game.Get(), {}, {}, Ignore);
		A.Tick();
		TestEqual(TEXT("Raw inspector observer does not enable metrics"), RequestSamples, 4);
	}
	EFAssets::OnAssetEvent().Remove(Observer);
	Observer.Reset();
	A.Loader->RequestAssets(A.Game.Get(), {}, {}, Ignore);
	A.Tick();
	TestTrue(TEXT("Counters work independently of the trace observer"),
		RequestSamples == 5 && EFAssets::GetMetrics(First.Session).FindRef(TEXT("ReadyCount")).Value == 2);

	EFAssets::EndTraceContext(TEXT("CaptureA"));
	FEFAssetLoadEvent Launch, Captured;
	EFAssetLoadingPrivate::Stamp(Launch);
	EFAssets::BeginTraceContext(FString(), TEXT("RunA"), TEXT("CaptureA"), Start);
	EFAssetLoadingPrivate::Stamp(Captured);
	TestTrue(TEXT("Capture without a build override retains the launch build"),
		Captured.BuildId == Launch.BuildId && Captured.RunId == TEXT("RunA"));
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetSchedulingTest, "ExtendedFoundation.Assets.Scheduling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetSchedulingTest::RunTest(const FString&)
{
	TArray<FEFAssetBatchResult> Results;
	FEFAssetLoadTestAccess F;
	auto* Loader = F.Loader;
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;
	FEFAssetLoadLimits Limits;
	Limits.MaxConcurrent = 3;
	Limits.MaxQueued = 2;
	Limits.ReservedCritical = Limits.ReservedNormal = 1;
	Limits.AgeSeconds = 1.f;
	if (!TestTrue(TEXT("Enable reservations"), Loader->ConfigureLoadLimits(Limits))) return false;
	auto Submit = [&](const FEFAssetItem& Item, EEFAssetLoadLane Lane, int32 Priority = 0, float Timeout = 0.f)
	{
		FEFAssetRequestOptions Options;
		Options.Lane = Lane;
		Options.Priority = Priority;
		Options.TimeoutSeconds = Timeout;
		return Loader->RequestAssets(F.Game.Get(), { Item }, Options, [&Results](const auto& Batch){ Results.Add(Batch); });
	};
	auto Started = [&](int32 Index, const FEFAssetItem& Item)
	{
		return F.Starts.IsValidIndex(Index) && F.Starts[Index].Num() == 1 && F.Starts[Index][0] == Item.Path;
	};
	using ELane = EEFAssetLoadLane;
	const auto Background = F.PendingObject(), Normal = F.PendingObject(), Critical = F.PendingObject();
	Submit(Background, ELane::Background);
	const auto Cancelled = Submit(F.PendingObject(), ELane::Background);
	Submit(Normal, ELane::Normal);
	const auto Expired = Submit(F.PendingObject(), ELane::Normal, 0, .25f);
	Submit(Critical, ELane::Critical);
	if (!TestTrue(TEXT("Lower lanes leave room for normal and critical work"), F.Replies.Num() == 3 &&
		Started(0, Background) && Started(1, Normal) && Started(2, Critical) && Loader->GetAssetSnapshot().QueuedRequests == 2)) return false;
	TestFalse(TEXT("No live reconfiguration"), Loader->ConfigureLoadLimits({}));
	const auto Overflow = Submit(F.PendingObject(), ELane::Normal);
	F.Tick();
	if (!TestTrue(TEXT("Overflow terminates without starting transport"), Results.Num() == 1 &&
		Results[0].RequestId == Overflow && Results[0].Result.HasCode(EFResultCodes::NotAvailable) &&
		F.Starts.Num() == 3 && Loader->GetAssetSnapshot().QueuedRequests == 2)) return false;
	Results.Reset();
	TestTrue(TEXT("Cancel waiting request"), Loader->CancelRequest(Cancelled));
	F.Now += .5;
	F.Tick();
	TestTrue(TEXT("Deadline includes time in the queue"), Results.Num() == 2 &&
		Results.ContainsByPredicate([&](const auto& R){ return R.RequestId == Cancelled && R.Result.IsCancelled(); }) &&
		Results.ContainsByPredicate([&](const auto& R){ return R.RequestId == Expired && R.Result.IsTimedOut(); }));
	for (int32 I = 0; I < 3; ++I) F.Replies[I](false);
	F.Tick();
	TestTrue(TEXT("Neither queued failure reached transport"), F.Starts.Num() == 3 && Loader->GetAssetSnapshot().PendingRequests == 0);

	F.Starts.Reset();
	F.Replies.Reset();
	Submit(Critical, ELane::Critical);
	Submit(Normal, ELane::Normal);
	Submit(Background, ELane::Background);
	if (!TestTrue(TEXT("Occupied reservations leave the shared slot available"), F.Replies.Num() == 3 &&
		Started(0, Critical) && Started(1, Normal) && Started(2, Background) && Loader->GetAssetSnapshot().QueuedRequests == 0)) return false;
	for (int32 I = 0; I < 3; ++I) F.Replies[I](false);
	F.Tick();

	Limits.MaxConcurrent = 1;
	Limits.MaxQueued = 8;
	Limits.ReservedCritical = Limits.ReservedNormal = 0;
	if (!TestTrue(TEXT("Single-slot policy"), Loader->ConfigureLoadLimits(Limits))) return false;
	Submit(F.PendingObject(), ELane::Critical);
	const auto Old = F.PendingObject(), High = F.PendingObject(), Equal = F.PendingObject();
	Submit(Old, ELane::Background);
	F.Now += .01;
	Submit(F.PendingObject(), ELane::Normal, 1);
	Submit(High, ELane::Normal, 10);
	Submit(Equal, ELane::Normal, 10);
	auto Advance = [&](int32 Index, const FEFAssetItem& Expected)
	{
		if (!F.Replies.IsValidIndex(Index)) return false;
		F.Replies[Index](false);
		F.Tick();
		F.Tick();
		return Started(Index + 1, Expected);
	};
	if (!TestTrue(TEXT("Higher priority first within a lane"), Advance(3, High))) return false;
	if (!TestTrue(TEXT("Equal priority preserves arrival order"), Advance(4, Equal))) return false;
	F.Now += 3.1;
	Submit(F.PendingObject(), ELane::Critical, 100);
	TestTrue(TEXT("Age protects the oldest request from starvation"), Advance(5, Old));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetEstimatesTest, "ExtendedFoundation.Assets.Estimates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetEstimatesTest::RunTest(const FString&)
{
	TArray<FEFAssetLease> Leases;
	FEFAssetLoadTestAccess F;
	auto* Loader = F.Loader;
	if (!TestNotNull(TEXT("Asset load subsystem"), Loader)) return false;
	FEFAssetLoadLimits Limits;
	Limits.BudgetBytes = 100;
	Limits.MaxQueued = 2;
	Limits.AgeSeconds = 1.f;
	if (!TestTrue(TEXT("Enable estimate budget independently of concurrency"), Loader->ConfigureLoadLimits(Limits))) return false;
	auto Collect = [&Leases](const FEFAssetBatchResult& Batch){ if (Batch.Lease.IsValid()) Leases.Add(Batch.Lease); };
	auto Actor = F.ResidentClass();
	Actor.EstimatedBytes = 80;
	FEFAssetItem Texture;
	Texture.Path = FSoftObjectPath(UTexture2D::StaticClass());
	Texture.bClassReference = true;
	Loader->RequestAssets(F.Game.Get(), { Actor, Actor, Texture }, {}, Collect);
	F.Tick();
	auto Snapshot = Loader->GetAssetSnapshot();
	TestTrue(TEXT("Duplicate estimates count once, unknown sizes stay separate"), Snapshot.KnownBytes == 80 &&
		Snapshot.UnknownSizePaths == 1 && !Snapshot.bOverBudget);
	F.Now += 2.0;
	Actor.EstimatedBytes = 100;
#if !UE_BUILD_SHIPPING
	AddExpectedMessage(TEXT("Foundation asset estimates reached"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
#endif
	Loader->RequestAssets(F.Game.Get(), { Actor }, {}, Collect);
	F.Tick();
	Snapshot = Loader->GetAssetSnapshot();
	if (!TestTrue(TEXT("Largest active estimate wins without evicting another lease"), Leases.Num() == 2 &&
		Snapshot.HeldPaths == 2 && Snapshot.KnownBytes == 100 && Snapshot.UnknownSizePaths == 1 &&
		Snapshot.bOverBudget && Snapshot.OldestLeaseSeconds >= 2.0)) return false;

	auto Optional = F.PendingObject();
	Optional.bRequired = false;
	const auto Required = F.PendingObject();
	Loader->RequestAssets(F.Game.Get(), { Optional }, {}, Collect);
	Loader->RequestAssets(F.Game.Get(), { Required }, {}, Collect);
	Actor.bRequired = false;
	Actor.EstimatedBytes = 80;
	Loader->RequestAssets(F.Game.Get(), { Actor }, {}, Collect);
	F.Tick();
	if (!TestTrue(TEXT("Only optional missing work waits at the budget"), Leases.Num() == 3 &&
		F.Starts.Num() == 1 && F.Starts[0].Contains(Required.Path) && Loader->GetAssetSnapshot().QueuedRequests == 1)) return false;
	F.Now += 1.1;
	F.Tick();
	TestTrue(TEXT("Budget deferral expires"), F.Starts.Num() == 2 && F.Starts[1].Contains(Optional.Path));
	Loader->RequestAssets(F.Game.Get(), { Optional }, {}, Collect);
	TestEqual(TEXT("Fresh optional group deferred"), Loader->GetAssetSnapshot().QueuedRequests, 1);
	TestTrue(TEXT("Release largest estimate"), Loader->ReleaseLease(Leases[1]));
	F.Tick();
	Snapshot = Loader->GetAssetSnapshot();
	TestTrue(TEXT("Remaining estimate restored and work admitted"), Snapshot.KnownBytes == 80 && !Snapshot.bOverBudget &&
		Snapshot.QueuedRequests == 0 && F.Starts.Num() == 3);
	for (auto& Reply : F.Replies) Reply(false);
	F.Tick();
	Loader->ReleaseLease(Leases[0]);
	Loader->ReleaseLease(Leases[2]);
	Snapshot = Loader->GetAssetSnapshot();
	TestTrue(TEXT("All estimates retired"), Snapshot.KnownBytes == 0 && Snapshot.UnknownSizePaths == 0 &&
		Snapshot.ActiveLeases == 0 && Snapshot.PendingRequests == 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
