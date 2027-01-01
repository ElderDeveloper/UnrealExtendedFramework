// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && EXTENDED_DEBUG_ENABLED

#include "Assets/EFAssetLoadSubsystem.h"
#include "EDbgDepotExample.h"
#include "EDbgPlaytest.h"
#include "EDbgRun.h"
#include "EDbgSettings.h"
#include "EDbgSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Json/EFJsonTypes.h"
#include "Messages/EFGameplayAction.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "Misc/ScopeExit.h"
#endif
#include "Misc/Paths.h"
#include "Testing/EFTestHelpers.h"

namespace EDbgPlaytestTests
{
	// Remove only successful publications made under the random IDs owned by this test.
	struct FOutputs
	{
		TArray<FString> Runs;
		TArray<FString> Clips;
		TArray<FString> Copies;
		~FOutputs()
		{
			const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedDebug"));
			auto& Files = IFileManager::Get();
			for (const FString& Id : Runs)
			{
				const FString Directory = Root / TEXT("Runs") / Id;
				Files.Delete(*(Directory / TEXT("result.json")));
				Files.Delete(*(Directory / TEXT("gameplay-trace.json")), false, false, true);
				Files.Delete(*(Directory / TEXT("asset-trace.json")), false, false, true);
				Files.DeleteDirectory(*Directory, false, false);
			}
			for (const FString& Id : Clips) Files.Delete(*(Root / TEXT("Recordings") / (Id + TEXT(".json"))));
			for (const FString& Id : Copies) Files.Delete(*(Root / TEXT("Scenarios") / (Id + TEXT(".json"))));
		}
	};

	FEDbgTestBindings Bindings()
	{
		FEDbgTestBindings B;
		B.Map = TEXT("L_DepotTest");
		B.Profile = TEXT("DepotTemporary");
		B.Prepare = [](const FEDbgActionContext&) { return true; };
		B.Cleanup = [](const FEDbgActionContext&) { return true; };
		B.Actions.Add(TEXT("Interact"), [](const FEDbgActionContext&, FEDbgAcknowledge Ack)
		{
			Ack(true);
			return FEDbgDetach();
		});
		B.Probes.Add(TEXT("Door.Open"), FEDbgProbe{EEDbgObservationType::Boolean, [](int32)
		{
			return TOptional<FEDbgValue>(FEDbgValue::Boolean(true));
		}});
		return B;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgRunnerTest, "UnrealExtendedDebug.Runner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgRunnerTest::RunTest(const FString& Parameters)
{
	EDbgPlaytestTests::FOutputs Outputs;
	FString Error;
	for (bool bFault : {true, false})
	{
		EFTest::FScopedGameInstance Game;
		UEDbgSubsystem* Debug = Game.GetSubsystem<UEDbgSubsystem>();
		if (!TestNotNull(TEXT("Enabled subsystem"), Debug) || !TestTrue(TEXT("Create depot adapter"), EDbgDepotExample::Install(*Debug, bFault))) return false;
		auto Session = Debug->GetPlaytest();
		Session->TestMap = TEXT("L_DepotTest");
		const FEDbgScenario Draft = Session->EditDraft();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
		if (!Bus) return false;
		TGuardValue<bool> Strict(Bus->bRequireRegisteredChannels, true);
		TArray<FEDbgPlaytestFinished> Reports;
		auto Listener = Bus->RegisterListener<FEDbgPlaytestFinished>(EDbgMessages::PlaytestFinished,
			[&](FGameplayTag, const FEDbgPlaytestFinished& Summary)
			{
				TestFalse(TEXT("Result is final before notification"), Session->IsRunning());
				TestTrue(TEXT("Final write status matches the runner"), Summary.bReportWritten == Session->GetResult().bReportWritten);
				Reports.Add(Summary);
			});
		TArray<FEFGameplayTraceEntry> Trace;
		const auto Observer = EFGameplayTrace::OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Row)
		{
			if (Owner == Game.Get() && (Row.Stage == TEXT("Playtest.Finish") ||
				Row.Origin.Channel == TEXT("Extended.Debug.PlaytestFinished"))) Trace.Add(Row);
		});
		ON_SCOPE_EXIT { Listener.Unregister(); EFGameplayTrace::OnRecord().Remove(Observer); };
#endif
		if (!TestTrue(TEXT("Start depot test"), Session->Start(Draft, 0, Error))) return false;
		const FString OriginalId = Session->Result.RunId;
		TestFalse(TEXT("Reject concurrent run"), Session->Start(Draft, 0, Error));
		TestEqual(TEXT("The first run is untouched"), Session->Result.RunId, OriginalId);
		for (int32 Frame = 0; Frame < 24 && Session->IsRunning(); ++Frame) Session->Tick(FPlatformTime::Seconds());
		const auto& Result = Session->GetResult();
		if (!TestTrue(TEXT("Report published"), Result.bReportWritten)) return false;
		Outputs.Runs.Add(Result.RunId);
		TestEqual(TEXT("All attempts ran"), Result.Attempts, 3);
		TestEqual(TEXT("Single injected failure"), Result.FailedAttempts, bFault ? 1 : 0);
		TestTrue(TEXT("Aggregate outcome"), Result.Outcome == (bFault ? EEDbgOutcome::Mismatch : EEDbgOutcome::Passed));
		TestTrue(TEXT("First mismatch identifies the failed door check"), bFault
			? Result.FirstMismatch.Contains(TEXT("Attempt 2, block 2, Door.Open expected true, observed false"))
			: Result.FirstMismatch.IsEmpty());
		FString Report;
		TSharedPtr<FJsonObject> Root;
		if (!TestTrue(TEXT("Read complete report"), EDbgRun::Read(EDbgRun::EFile::Result, Result.RunId, Report, Error)
			&& EFJson::ParseObject(Report, Root))) return false;
		TestEqual(TEXT("The report carries the run id"), Root->GetStringField(TEXT("run_id")), OriginalId);
		TestEqual(TEXT("Attempt evidence"), Root->GetArrayField(TEXT("attempts")).Num(), 3);
		const auto& Attempts = Root->GetArrayField(TEXT("attempts"));
		if (Attempts.Num() != 3) return false;
		TestEqual(TEXT("Only the affected attempt records its mismatch"), Attempts[1]->AsObject()->GetStringField(TEXT("first_mismatch")), Result.FirstMismatch);
		TestTrue(TEXT("A subsequent clean attempt has no mismatch"), Attempts[2]->AsObject()->GetStringField(TEXT("first_mismatch")).IsEmpty());
		TestTrue(TEXT("Complete"), Root->GetBoolField(TEXT("complete")));
		TestFalse(TEXT("No automatic gameplay export"), Result.bGameplayTraceWritten || Root->HasField(TEXT("gameplay_trace")));
		TestFalse(TEXT("No automatic asset export"), Result.bAssetTraceWritten || Root->HasField(TEXT("asset_trace")));
		TestFalse(TEXT("Never overwrite a run"), Session->Start(Draft, 0, Error, OriginalId));
		TestFalse(TEXT("No path traversal"), Session->Start(Draft, 0, Error, TEXT("../wrong")));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		TestTrue(TEXT("One aggregate event covers all attempts and rejected starts are silent"),
			Reports.Num() == 1 && Reports[0].Outcome == Result.Outcome && Reports[0].Attempts == 3 &&
			Reports[0].FailedAttempts == Result.FailedAttempts && Reports[0].bReportWritten);
		TestTrue(TEXT("Live delivery retains its run and terminal marker"), Trace.Num() == 2 &&
			Trace[1].Stage == TEXT("Bus") && Trace[1].Playtest == OriginalId && Trace[1].Origin.ChainId == Trace[0].Id);
		if (!bFault)
		{
			// Reserve this test's fresh output after startup, before the report writer runs.
			if (!Session->Start(Draft, 0, Error)) return false;
			const FString CollisionId = Session->GetResult().RunId;
			if (!EDbgRun::Publish(EDbgRun::EFile::Result, CollisionId, TEXT("{}"), Error)) return false;
			Outputs.Runs.Add(CollisionId);
			for (int32 Frame = 0; Frame < 24 && Session->IsRunning(); ++Frame) Session->Tick(FPlatformTime::Seconds());
			TestTrue(TEXT("Failed output cannot publish a passing result"), Reports.Num() == 2 &&
				Reports.Last().Outcome == EEDbgOutcome::WriteError && !Reports.Last().bReportWritten);
		}
#endif
		const FString CopyId = TEXT("Copy_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		if (!TestTrue(TEXT("Save a new draft"), Session->SaveCopy(Draft, CopyId, Error))) return false;
		Outputs.Copies.Add(CopyId);
		FEDbgScenario Copy;
		TestTrue(TEXT("Load saved scenario"), Session->Load(CopyId, Copy, Error) && Copy.Id == CopyId && Copy.Steps.Num() == 2);
		TestFalse(TEXT("Do not overwrite a scenario"), Session->SaveCopy(Draft, CopyId, Error));
	}

	struct FCalls
	{
		bool bClean = true;
		bool bObserved = false;
		bool bSynchronous = false;
		int32 Detached = 0;
		int32 Cleaned = 0;
		int32 Finished = 0;
		FEDbgAcknowledge Reply;
	};
	const auto Calls = MakeShared<FCalls>();
	EFTest::FScopedGameInstance Game;
	UEDbgSubsystem* Debug = Game.GetSubsystem<UEDbgSubsystem>();
	if (!TestNotNull(TEXT("Game instance has debug tools"), Debug)) return false;
	auto Session = Debug->GetPlaytest();
	Session->TestMap = TEXT("L_DepotTest");
	FEDbgTestBindings Bindings = EDbgPlaytestTests::Bindings();
	Bindings.Actions.Add(TEXT("Interact"), [Calls](const FEDbgActionContext&, FEDbgAcknowledge Ack)
	{
		Calls->Reply = Ack;
		if (Calls->bSynchronous)
		{
			Ack(true);
			Ack(false);
			Calls->bObserved = true;
		}
		return FEDbgDetach([Calls]() { ++Calls->Detached; });
	});
	Bindings.Probes.Add(TEXT("Door.Open"), FEDbgProbe{EEDbgObservationType::Boolean, [Calls](int32)
	{
		return TOptional<FEDbgValue>(FEDbgValue::Boolean(Calls->bObserved));
	}});
	Bindings.Cleanup = [Calls](const FEDbgActionContext&) { ++Calls->Cleaned; return Calls->bClean; };
	Bindings.OnFinished = [Calls](const FEDbgRunResult&) { ++Calls->Finished; };
	if (!TestTrue(TEXT("Configure a project handler"), Session->Configure(Game.Get(), Bindings))) return false;
	FEDbgScenario Plan = Session->EditDraft();
	Plan.Id = TEXT("AsyncDoor");
	auto& Step = Plan.Steps.AddDefaulted_GetRef();
	Step.Action = TEXT("Interact");
	Step.Expect.Add(TEXT("Door.Open"), FEDbgValue::Boolean(true));

	auto Tick = [&]() { Session->Tick(FPlatformTime::Seconds()); };
	auto Start = [&]()
	{
		if (!TestTrue(TEXT("Start asynchronous case"), Session->Start(Plan, 0, Error))) return false;
		Outputs.Runs.Add(Session->Result.RunId);
		Tick();
		Tick();
		return true;
	};
	auto Done = [&](EEDbgOutcome Expected)
	{
		return TestTrue(TEXT("Terminal result emitted once"), !Session->IsRunning() && Session->Result.Outcome == Expected
			&& Session->Result.bReportWritten && Calls->Cleaned == Calls->Detached);
	};
	Calls->bSynchronous = true;
	if (!Start() || !Done(EEDbgOutcome::Passed)) return false;
	Calls->bSynchronous = false;
	Calls->bObserved = false;
	if (!Start()) return false;
	const auto Late = Calls->Reply;
	Session->Tick(FPlatformTime::Seconds() + 10.0);
	if (!Done(EEDbgOutcome::Timeout) || !Start()) return false;
	Late(true);
	Tick();
	TestTrue(TEXT("Late acknowledgement cannot finish the next run"), Session->IsRunning());
	Calls->Reply(false);
	Calls->Reply(true);
	Tick();
	if (!Done(EEDbgOutcome::Rejected) || !Start()) return false;
	Session->Cancel();
	Session->Cancel();
	Tick();
	if (!Done(EEDbgOutcome::Cancelled) || !Start()) return false;
	TestEqual(TEXT("Synchronous, late, rejected and cancelled callbacks publish once each"), Calls->Finished, 4);
	for (int32 I = 0; I < FEDbgRun::Capacity + 1; ++I) Session->Event(TEXT("sample"));
	Calls->Reply(true);
	Tick();
	if (!Done(EEDbgOutcome::Mismatch)) return false;
	TestTrue(TEXT("Ring loss is counted separately"), Session->Result.DroppedEvents > 0 && !Session->Result.FirstMismatch.IsEmpty());
	Step.bWait = true;
	if (!Start()) return false;
	Calls->Reply(true);
	Tick();
	TestTrue(TEXT("Wait mode tolerates transient values"), Session->IsRunning());
	Calls->bObserved = true;
	Session->Tick(FPlatformTime::Seconds() + 0.4);
	if (!Done(EEDbgOutcome::Passed)) return false;
	Calls->bClean = false;
	Plan.Repeats = 3;
	if (!Start()) return false;
	Calls->Reply(true);
	Tick();
	if (!Done(EEDbgOutcome::CleanupError)) return false;
	TestEqual(TEXT("Cleanup failure prevents retry"), Session->Result.Attempts, 1);

	Calls->bClean = true;
	Plan.Repeats = 1;
	// Simulate a probe that starts within budget but returns after it expires.
	const TWeakPtr<FEDbgPlaytest> WeakSession = Session;
	auto Overrun = Bindings;
	Overrun.Probes.Add(TEXT("Door.Open"), FEDbgProbe{EEDbgObservationType::Boolean, [WeakSession](int32)
	{
		const auto Active = WeakSession.Pin();
		if (Active && Active->Run) Active->Run->Deadline = FPlatformTime::Seconds() - 1.0;
		return TOptional<FEDbgValue>(FEDbgValue::Boolean(true));
	}});
	if (!Session->Configure(Game.Get(), MoveTemp(Overrun)) || !Start()) return false;
	Calls->Reply(true);
	Tick();
	if (!Done(EEDbgOutcome::Timeout)) return false;

	// Keep a first mismatch for each failed attempt even when the global one already exists.
	Plan.Repeats = 2;
	Step.bWait = false;
	Calls->bObserved = false;
	if (!Session->Configure(Game.Get(), Bindings) || !Start()) return false;
	Calls->Reply(true);
	Tick();
	Tick();
	Tick();
	Calls->Reply(true);
	Tick();
	if (!Done(EEDbgOutcome::Mismatch)) return false;
	FString Report;
	TSharedPtr<FJsonObject> Root;
	if (!EDbgRun::Read(EDbgRun::EFile::Result, Session->Result.RunId, Report, Error) || !EFJson::ParseObject(Report, Root)) return false;
	const auto& Attempts = Root->GetArrayField(TEXT("attempts"));
	if (!TestEqual(TEXT("Both failed attempts recorded"), Attempts.Num(), 2)) return false;
	TestTrue(TEXT("Run summary retains the first failure"), Session->Result.FirstMismatch.Contains(TEXT("Attempt 1,")));
	TestTrue(TEXT("Later failure retains its own evidence"), Attempts[1]->AsObject()->GetStringField(TEXT("first_mismatch")).Contains(TEXT("Attempt 2,")));

	Plan.Repeats = 1;
	if (!Start()) return false;
	Session->OnMapLoaded(Game.GetWorld());
	Tick();
	if (!Done(EEDbgOutcome::SetupError)) return false;
	AActor* Owner = Game.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Spawn transient owner"), Owner) || !Session->Configure(Owner, Bindings) || !Start()) return false;
	Owner->Destroy();
	Owner->MarkAsGarbage();
	Tick();
	if (!Done(EEDbgOutcome::SetupError)) return false;
	if (!Session->Configure(Game.Get(), Bindings) || !Start()) return false;
	Session->Shutdown();
	Calls->Reply(true);
	return Done(EEDbgOutcome::Cancelled);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgGameplayTraceTest, "UnrealExtendedDebug.GameplayTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgGameplayTraceTest::RunTest(const FString& Parameters)
{
	EDbgPlaytestTests::FOutputs Outputs;
	EFTest::FScopedGameInstance Game, Other;
	UEDbgSubsystem* Debug = Game.GetSubsystem<UEDbgSubsystem>();
	if (!TestNotNull(TEXT("Enabled subsystem"), Debug) || !Game.GetWorld() || !Other.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Other.GetWorld()->SetGameInstance(Other.Get());
	auto Session = Debug->GetPlaytest();
	Session->TestMap = TEXT("L_DepotTest");
	AActor* Actor = Game.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Publisher"), Actor)) return false;
	FEDbgTestBindings Project = EDbgPlaytestTests::Bindings();
	Project.Actions.Add(TEXT("Interact"), [Actor, OtherGame = Other.Get()](const FEDbgActionContext& C, FEDbgAcknowledge Ack)
	{
		if (C.Attempt == 1)
		{
			for (int32 Index = 0; Index < FEDbgRun::GameplayCapacity; ++Index)
			{
				EFGameplayTrace::Record(Actor, EFGameplayTrace::NewId(), TEXT("Burst"), EEFTraceOutcome::Info, FString::FromInt(Index));
			}
		}
		EFGameplayTrace::Record(OtherGame, EFGameplayTrace::NewId(), TEXT("Foreign"), EEFTraceOutcome::Info, TEXT("Other"));
		FEFGameplayAction Action;
		Action.ActionTag = EFGameplayActions::InteractionCompleted;
		Action.Instigator = Actor;
		Ack(Action.Publish());
		return FEDbgDetach();
	});
	if (!Session->Configure(Game.Get(), MoveTemp(Project)) || !Session->SetGameplayTraceEnabled(true)) return false;
	auto& Plan = Session->EditDraft();
	Plan.Id = TEXT("TraceDoor");
	Plan.Repeats = 2;
	auto& Step = Plan.Steps.AddDefaulted_GetRef();
	Step.Action = TEXT("Interact");
	Step.Expect.Add(TEXT("Door.Open"), FEDbgValue::Boolean(true));
	FString Error;
	if (!TestTrue(TEXT("Start trace"), Session->Start(Plan, 0, Error))) return false;
	TestFalse(TEXT("Export is fixed during a run"), Session->SetGameplayTraceEnabled(false));
	for (int32 Frame = 0; Frame < 8 && Session->IsRunning(); ++Frame) Session->Tick(FPlatformTime::Seconds());
	const auto& Result = Session->GetResult();
	Outputs.Runs.Add(Result.RunId);
	if (!TestTrue(TEXT("Report and trace published together"), Result.bGameplayTraceWritten && Result.bReportWritten
		&& Result.Outcome == EEDbgOutcome::Passed)) return false;
	FString Json;
	TArray<FEFGameplayTraceEntry> Rows;
	int32 Dropped = 0;
	if (!TestTrue(TEXT("Inspector imports the sidecar"), EDbgRun::Read(EDbgRun::EFile::GameplayTrace, Result.RunId, Json, Error)
		&& EFGameplayTrace::FromJson(Json, Rows, Dropped) && Rows.Num() == FEDbgRun::GameplayCapacity)) return false;
	TestTrue(TEXT("Trace overflow never evicts runner evidence"), Dropped > 0 && Result.DroppedGameplayEvents == Dropped && !Result.DroppedEvents);
	TestEqual(TEXT("Terminal marker is newest"), Rows.Last().Stage, FString(TEXT("Playtest.Finish")));
	TestFalse(TEXT("Only this game instance and run"), Rows.ContainsByPredicate([&Result](const FEFGameplayTraceEntry& E)
	{
		return E.Playtest != Result.RunId || E.Stage == TEXT("Foreign");
	}));
	for (int32 Attempt : {1, 2})
	{
		TestTrue(TEXT("A real dispatch keeps the attempt and block"), Rows.ContainsByPredicate([Attempt](const FEFGameplayTraceEntry& E)
		{
			return E.Attempt == Attempt && E.Step == 1 && E.Stage == TEXT("Action") && E.Detail.Contains(TEXT("InteractionCompleted"));
		}));
	}
	TestFalse(TEXT("A new export cannot overwrite evidence"), EDbgRun::CanPublish(EDbgRun::EFile::GameplayTrace, Result.RunId, Error));
	if (!TestTrue(TEXT("Start and cancel another trace"), Session->Start(Plan, 0, Error))) return false;
	Outputs.Runs.Add(Result.RunId);
	Session->Cancel();
	Session->Tick(FPlatformTime::Seconds());
	TestTrue(TEXT("Cancellation has a fresh trace and no stale actions"),
		Result.Outcome == EEDbgOutcome::Cancelled && Result.bReportWritten && Result.bGameplayTraceWritten
		&& EDbgRun::Read(EDbgRun::EFile::GameplayTrace, Result.RunId, Json, Error)
		&& EFGameplayTrace::FromJson(Json, Rows, Dropped) && Dropped == 0 && !Rows.IsEmpty()
		&& Rows.Last().Playtest == Result.RunId && Rows.Last().Detail == TEXT("cancelled")
		&& !Rows.ContainsByPredicate([](const FEFGameplayTraceEntry& E) { return E.Stage == TEXT("Action"); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgAssetTraceTest, "UnrealExtendedDebug.AssetTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgAssetTraceTest::RunTest(const FString& Parameters)
{
	EDbgPlaytestTests::FOutputs Outputs;
	EFTest::FScopedGameInstance Game, Other;
	auto* Debug = Game.GetSubsystem<UEDbgSubsystem>();
	auto* Assets = Game.GetSubsystem<UEFAssetLoadSubsystem>();
	if (!TestNotNull(TEXT("Debug subsystem"), Debug) || !TestNotNull(TEXT("Asset loader"), Assets)
		|| !Game.GetWorld() || !Other.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Other.GetWorld()->SetGameInstance(Other.Get());
	auto Session = Debug->GetPlaytest();
	Session->TestMap = TEXT("L_DepotTest");
	FEDbgTestBindings Project = EDbgPlaytestTests::Bindings();
	Project.Actions.Add(TEXT("Interact"), [Assets](const FEDbgActionContext& C, FEDbgAcknowledge Ack)
	{
		FEFAssetRequestOptions Options;
		Options.Scope = EEFAssetLoadScope::GameInstance;
		Options.TransitionId = 42;
		Options.Group = TEXT("Test.Door");
		// Empty groups give deterministic Requested and Completed events without touching disk.
		const int32 Count = C.Attempt == 1 ? FEDbgRun::AssetCapacity / 2 : 1;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Assets->RequestAssets(Assets, {}, Options, [](const FEFAssetBatchResult&) {});
		}
		Assets->PumpForTests();
		Ack(true);
		return FEDbgDetach();
	});
	if (!Session->Configure(Game.Get(), MoveTemp(Project)) || !Session->SetAssetTraceEnabled(true)) return false;
	auto& Plan = Session->EditDraft();
	Plan.Id = TEXT("AssetDoor");
	Plan.Repeats = 2;
	auto& Step = Plan.Steps.AddDefaulted_GetRef();
	Step.Action = TEXT("Interact");
	Step.Expect.Add(TEXT("Door.Open"), FEDbgValue::Boolean(true));
	FString Error, Json;
	if (!TestTrue(TEXT("Start asset-only trace"), Session->Start(Plan, 0, Error))) return false;
	const auto Active = Session->Run;
	TestTrue(TEXT("Only asset capture enabled and fixed"), Active->AssetTraceHandle.IsValid()
		&& !Active->TraceHandle.IsValid() && !Session->SetAssetTraceEnabled(false));

	FEFAssetLoadEvent Foreign;
	Foreign.Playtest = Active->Context.RunId;
	Active->ObserveAsset(nullptr, Foreign);
	Active->ObserveAsset(Other.Get(), Foreign);
	Foreign.Playtest = TEXT("PreviousRun");
	Active->ObserveAsset(Game.Get(), Foreign);
	TestTrue(TEXT("Ignore process, other PIE and stale run events"), Active->AssetEvents.IsEmpty());

	for (int32 Frame = 0; Frame < 8 && Session->IsRunning(); ++Frame) Session->Tick(FPlatformTime::Seconds());
	const auto& Result = Session->GetResult();
	Outputs.Runs.Add(Result.RunId);
	if (!TestTrue(TEXT("Asset sidecar independent of gameplay and assertions"), Result.bReportWritten
		&& Result.bAssetTraceWritten && !Result.bGameplayTraceWritten && !Result.DroppedEvents
		&& Result.Outcome == EEDbgOutcome::Passed && Result.AssetEvents == FEDbgRun::AssetCapacity
		&& Result.DroppedAssetEvents == 2)) return false;

	FString RunId;
	int32 Attempt = 0, Block = 0;
	EFGameplayTrace::GetPlaytest(Game.Get(), RunId, Attempt, Block);
	TestTrue(TEXT("Observer and context removed before publication"), !Active->AssetTraceHandle.IsValid()
		&& !Active->TraceOwner.IsValid() && RunId.IsEmpty());
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("Read local trace"), EDbgRun::Read(EDbgRun::EFile::AssetTrace, Result.RunId, Json, Error)
		&& EFJson::ParseObject(Json, Root) && Root->GetNumberField(TEXT("droppedEvents")) == 2)) return false;
	const auto& Rows = Root->GetArrayField(TEXT("events"));
	if (Rows.Num() != FEDbgRun::AssetCapacity) return false;
	const auto Last = Rows.Last()->AsObject();
	TestTrue(TEXT("Chronological rows carry request context through completion"), Last->GetStringField(TEXT("playtest")) == Result.RunId
		&& Last->GetStringField(TEXT("transitionId")) == TEXT("42") && Last->GetNumberField(TEXT("attempt")) == 2
		&& Last->GetNumberField(TEXT("step")) == 1 && Last->GetStringField(TEXT("stage")) == TEXT("Completed"));
	TestFalse(TEXT("No overwrite"), EDbgRun::CanPublish(EDbgRun::EFile::AssetTrace, Result.RunId, Error));

	if (!Session->SetGameplayTraceEnabled(true) || !Session->Start(Plan, 0, Error)) return false;
	Outputs.Runs.Add(Result.RunId);
	Session->Cancel();
	Session->Tick(FPlatformTime::Seconds());
	TestTrue(TEXT("Both traces and fresh empty asset log on cancellation"), Result.Outcome == EEDbgOutcome::Cancelled
		&& Result.bReportWritten && Result.bGameplayTraceWritten && Result.bAssetTraceWritten
		&& !Result.AssetEvents && !Result.DroppedAssetEvents
		&& EDbgRun::Read(EDbgRun::EFile::Result, Result.RunId, Json, Error) && EFJson::ParseObject(Json, Root)
		&& Root->HasField(TEXT("gameplay_trace")) && Root->HasField(TEXT("asset_trace")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgRecordingTest, "UnrealExtendedDebug.Recording",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgRecordingTest::RunTest(const FString& Parameters)
{
	EDbgPlaytestTests::FOutputs Outputs;
	EFTest::FScopedGameInstance Game;
	UEDbgSubsystem* Debug = Game.GetSubsystem<UEDbgSubsystem>();
	if (!TestNotNull(TEXT("Enabled debug subsystem"), Debug)) return false;
	auto Session = Debug->GetPlaytest();
	auto Bindings = EDbgPlaytestTests::Bindings();
	Bindings.MappingId = TEXT("Controls_v1");
	auto Received = MakeShared<TArray<FEDbgInputSample>>();
	Bindings.Inputs.Add(TEXT("Interact"), [Received](const FEDbgInputSample& Sample) { Received->Add(Sample); });
	if (!TestTrue(TEXT("Install input bindings"), Session->Configure(Game.Get(), Bindings))) return false;
	Session->TestMap = TEXT("L_DepotTest");
	Session->TestFocus = true;
	const EEDbgInputPhase Press = EEDbgInputPhase::Pressed;
	const EEDbgInputPhase Release = EEDbgInputPhase::Released;
	if (!TestTrue(TEXT("Begin explicit recording"), Session->BeginRecording(0))) return false;
	TestFalse(TEXT("Unknown input is ignored"), Session->RouteInput(TEXT("Chat"), 0, Press));
	TestTrue(TEXT("Press delivered"), Session->RouteInput(TEXT("Interact"), 0, Press));
	Session->TestFocus = false;
	Session->Tick(FPlatformTime::Seconds());
	TestTrue(TEXT("Focus loss releases held controls"), Received->Num() == 2 && Received->Last().Phase == Release);
	Session->RouteInput(TEXT("Interact"), 0, Press);
	TestEqual(TEXT("No UI text or paused input"), Received->Num(), 2);
	Session->TestFocus = true;
	Session->RouteInput(TEXT("Interact"), 0, Press);
	Session->InputStart -= 1.0;
	Session->RouteInput(TEXT("Interact"), 0, Release);
	Session->StopInput();
	if (!TestTrue(TEXT("Trim and rebase"), Session->Trim(2, 3) && Session->Samples[0].Milliseconds == 0)) return false;
	FString Error;
	const FString Id = TEXT("Clip_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (!TestTrue(TEXT("Publish recording"), Session->SaveRecording(Id, Error))) return false;
	Outputs.Clips.Add(Id);
	if (!TestTrue(TEXT("Read recording"), Session->LoadRecording(Id, Error))) return false;
	for (int32 FrameRate : {30, 60})
	{
		Received->Reset();
		if (!TestTrue(TEXT("Replay"), Session->Replay(0))) return false;
		const double Now = FPlatformTime::Seconds();
		Session->Tick(Now);
		Session->RouteInput(TEXT("Interact"), 0, Press);
		TestEqual(TEXT("Live duplicates suppressed"), Received->Num(), 1);
		for (int32 Frame = 1; Frame <= FrameRate + 2; ++Frame) Session->Tick(Now + double(Frame) / FrameRate);
		TestTrue(TEXT("Same action ordering at both frame rates"), Received->Num() == 2 && Received->Last().Phase == Release && !Session->IsReplaying());
	}
	if (!Session->Replay(0)) return false;
	Session->Tick(FPlatformTime::Seconds());
	Session->Cancel();
	TestTrue(TEXT("Cancellation releases controls"), Received->Last().Phase == Release);

	const FString Duplicate = TEXT("Clip_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString InvalidClip = TEXT("{\"version\":7,\"version\":1,\"map\":\"L_DepotTest\",\"profile\":\"DepotTemporary\",")
		TEXT("\"mapping\":\"Controls_v1\",\"player\":0,\"events\":[[0,\"Interact\",0,1]]}");
	if (!EDbgRun::Publish(EDbgRun::EFile::Recording, Duplicate, InvalidClip, Error)) return false;
	Outputs.Clips.Add(Duplicate);
	TestFalse(TEXT("Repeated recording keys cannot override a schema version"), Session->LoadRecording(Duplicate, Error));
	TestEqual(TEXT("Bad recording preserves the active clip"), Session->GetRecording().Num(), 2);

	const TWeakPtr<FEDbgPlaytest> WeakSession = Session;
	Bindings.Inputs.Add(TEXT("Interact"), [Received, WeakSession](const FEDbgInputSample& Sample)
	{
		Received->Add(Sample);
		if (const auto Active = WeakSession.Pin()) Active->TestFocus = false;
	});
	if (!Session->Configure(Game.Get(), Bindings) || !Session->LoadRecording(Id, Error)) return false;
	Received->Reset();
	Session->Samples[1] = Session->Samples[0];
	if (!Session->Replay(0)) return false;
	Session->Tick(FPlatformTime::Seconds());
	TestTrue(TEXT("A callback losing focus stops same-frame playback and releases the first press"),
		!Session->IsReplaying() && Received->Num() == 2 && Received->Last().Phase == Release);
	Bindings.MappingId = TEXT("Controls_v2");
	if (!Session->Configure(Game.Get(), MoveTemp(Bindings))) return false;
	TestFalse(TEXT("Mapping revision must match"), Session->LoadRecording(Id, Error));
	TestFalse(TEXT("No recording path input"), Session->LoadRecording(TEXT("../Clip"), Error));
	return true;
}

#endif
