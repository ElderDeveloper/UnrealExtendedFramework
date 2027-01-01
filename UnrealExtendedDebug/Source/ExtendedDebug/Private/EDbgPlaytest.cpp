// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgPlaytest.h"

#if EXTENDED_DEBUG_ENABLED

#include "EDbgRun.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#endif
#include "EDbgSettings.h"
#include "EDbgSubsystem.h"
#include "ExtendedDebugModule.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/UObjectGlobals.h"

namespace EDbgRun
{
	const TCHAR* OutcomeName(EEDbgOutcome Outcome)
	{
		switch (Outcome)
		{
		case EEDbgOutcome::Passed: return TEXT("passed");
		case EEDbgOutcome::Mismatch: return TEXT("mismatch");
		case EEDbgOutcome::Timeout: return TEXT("timeout");
		case EEDbgOutcome::Rejected: return TEXT("rejected");
		case EEDbgOutcome::Cancelled: return TEXT("cancelled");
		case EEDbgOutcome::SetupError: return TEXT("setup_error");
		case EEDbgOutcome::CleanupError: return TEXT("cleanup_error");
		case EEDbgOutcome::WriteError: return TEXT("write_error");
		case EEDbgOutcome::Running: return TEXT("running");
		default: return TEXT("idle");
		}
	}

	static EEFTraceOutcome TraceOutcome(EEDbgOutcome Outcome)
	{
		if (Outcome == EEDbgOutcome::Passed) return EEFTraceOutcome::Accepted;
		return Outcome == EEDbgOutcome::Cancelled ? EEFTraceOutcome::Skipped : EEFTraceOutcome::Rejected;
	}

	static const TCHAR* Role(UWorld* World)
	{
		if (!World) return TEXT("unknown");
		switch (World->GetNetMode())
		{
		case NM_Client: return TEXT("client");
		case NM_ListenServer: return TEXT("listen");
		case NM_DedicatedServer: return TEXT("server");
		default: return TEXT("standalone");
		}
	}
}

FEDbgPlaytest::FEDbgPlaytest(UEDbgSubsystem* InDebug) : Debug(InDebug) {}

FEDbgRun::~FEDbgRun()
{
	StopTrace();
}

void FEDbgRun::UpdateTraceContext() const
{
	if (UGameInstance* Game = TraceOwner.Get())
	{
		EFGameplayTrace::SetPlaytest(Game, Context.RunId, Context.Attempt, Context.Step);
	}
}

void FEDbgRun::StopTrace()
{
	if (TraceHandle.IsValid())
	{
		EFGameplayTrace::OnRecord().Remove(TraceHandle);
		TraceHandle.Reset();
	}
	if (AssetTraceHandle.IsValid())
	{
		EFAssets::OnAssetEvent().Remove(AssetTraceHandle);
		AssetTraceHandle.Reset();
	}
	if (UGameInstance* Game = TraceOwner.Get()) EFGameplayTrace::ClearPlaytest(Game);
	TraceOwner.Reset();
}

void FEDbgRun::ObserveGameplay(const UGameInstance* Source, const FEFGameplayTraceEntry& Entry)
{
	if (!Source || Source != TraceOwner.Get() || Entry.Playtest != Context.RunId) return;
	// Keep late results on their original step. A zero step is valid for run-level markers.
	if (Entry.Attempt < 0 || Entry.Attempt > Plan.Repeats || Entry.Step < 0 || Entry.Step > Plan.Steps.Num()) return;
	if (Gameplay.Num() < GameplayCapacity) Gameplay.Add(Entry);
	else Gameplay[GameplayDropped++ % GameplayCapacity] = Entry;
}

void FEDbgRun::ObserveAsset(const UGameInstance* Source, const FEFAssetLoadEvent& Entry)
{
	// Null identifies process-wide synchronous loads. Late completions keep their original run.
	if (!Source || Source != TraceOwner.Get() || Entry.Playtest != Context.RunId) return;
	if (AssetEvents.Num() < AssetCapacity) AssetEvents.Add(Entry);
	else AssetEvents[AssetDropped++ % AssetCapacity] = Entry;
}

bool FEDbgPlaytest::SetAssetTraceEnabled(bool bEnabled)
{
	if (!IsConfigured() || Run || bAdvancing) return false;
	Bindings.bCaptureAssetEvents = bEnabled;
	return true;
}

bool FEDbgPlaytest::SetGameplayTraceEnabled(bool bEnabled)
{
	if (!IsConfigured() || Run || bAdvancing) return false;
	Bindings.bCaptureGameplayEvents = bEnabled;
	return true;
}

bool FEDbgPlaytest::Configure(UObject* InOwner, FEDbgTestBindings In)
{
	if (!IsInGameThread() || bShutdown || !UEDbgSettings::Get()->bEnabled || !Debug.IsValid()
		|| !IsValid(InOwner) || Run || bAdvancing || bRecording || bReplay || bDelivering
		|| !EDbgScenario::IsIdentifier(In.Map) || !EDbgScenario::IsIdentifier(In.Profile)
		|| !In.Prepare || !In.Cleanup || In.Actions.IsEmpty() || In.Probes.IsEmpty()
		|| In.Actions.Num() > 256 || In.Probes.Num() > 256 || In.Inputs.Num() > 256 || In.ArrivalMaps.Num() > 64)
	{
		return false;
	}
	if (const UWorld* World = InOwner->GetWorld())
	{
		if (World->GetGameInstance() != Debug->GetGameInstance()) return false;
	}
	FEDbgScenarioPolicy NewPolicy;
	NewPolicy.Map = In.Map;
	NewPolicy.Profile = In.Profile;
	NewPolicy.ArrivalMaps = In.ArrivalMaps;
	for (const FString& Name : In.ArrivalMaps)
	{
		if (!EDbgScenario::IsIdentifier(Name)) return false;
	}
	for (const auto& Pair : In.Actions)
	{
		if (!Pair.Value || !EDbgScenario::IsIdentifier(Pair.Key) || EDbgScenario::IsReservedAction(Pair.Key)) return false;
		NewPolicy.Actions.Add(Pair.Key);
	}
	for (const auto& Pair : In.Probes)
	{
		if (!Pair.Value.Read || !EDbgScenario::IsIdentifier(Pair.Key, true)) return false;
		NewPolicy.Observations.Add(Pair.Key, Pair.Value.Type);
	}
	if (!In.Inputs.IsEmpty() && !EDbgScenario::IsIdentifier(In.MappingId)) return false;
	for (const auto& Pair : In.Inputs)
	{
		if (!Pair.Value || !EDbgScenario::IsIdentifier(Pair.Key) || EDbgScenario::IsReservedAction(Pair.Key)) return false;
	}
	Owner = InOwner;
	Policy = MoveTemp(NewPolicy);
	Bindings = MoveTemp(In);
	EditorDraft = FEDbgScenario();
	EditorDraft.Map = Policy.Map;
	EditorDraft.Profile = Policy.Profile;
	Samples.Reset();
	InputStatus.Reset();
	return true;
}

bool FEDbgPlaytest::IsConfigured() const
{
	return IsInGameThread() && !bShutdown && Owner.IsValid() && Debug.IsValid() && UEDbgSettings::Get()->bEnabled;
}

bool FEDbgPlaytest::ValidPlayer(int32 Player) const
{
	const UGameInstance* GI = Debug.IsValid() ? Debug->GetGameInstance() : nullptr;
	return GI && Player >= 0 && (IsValid(LocalPlayerAt(Player))
		|| (GI->GetLocalPlayers().IsEmpty() && Player == 0));
}

ULocalPlayer* FEDbgPlaytest::LocalPlayerAt(int32 Index) const
{
	const UGameInstance* GI = Debug.IsValid() ? Debug->GetGameInstance() : nullptr;
	if (!GI || !GI->GetLocalPlayers().IsValidIndex(Index)) return nullptr;
	return GI->GetLocalPlayers()[Index];
}

bool FEDbgPlaytest::SamePlayer(int32 Index) const
{
	return ValidPlayer(Index) && !ActivePlayer.IsStale() && ActivePlayer.Get() == LocalPlayerAt(Index);
}

bool FEDbgPlaytest::RunContextValid() const
{
	return IsConfigured() && SamePlayer(Run->Context.Player) && !Run->bUnexpectedMap
		&& Run->World.IsValid() && Run->World.Get() == Debug->GetGameInstance()->GetWorld();
}

FString FEDbgPlaytest::CurrentMap() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (!TestMap.IsEmpty()) return TestMap;
#endif
	return Debug.IsValid() ? UGameplayStatics::GetCurrentLevelName(Debug->GetGameInstance(), true) : FString();
}

bool FEDbgPlaytest::Load(const FString& Id, FEDbgScenario& Out, FString& Error) const
{
	if (!IsConfigured())
	{
		Error = TEXT("No active project test bindings.");
		return false;
	}
	FString Json;
	FEDbgScenario Parsed;
	if (!EDbgRun::Read(EDbgRun::EFile::Scenario, Id, Json, Error) || !EDbgScenario::Parse(Json, Policy, Parsed, Error)) return false;
	if (!Id.Equals(Parsed.Id, ESearchCase::CaseSensitive))
	{
		Error = TEXT("The scenario id and filename must match.");
		return false;
	}
	Out = MoveTemp(Parsed);
	return true;
}

bool FEDbgPlaytest::SaveCopy(const FEDbgScenario& Draft, const FString& NewId, FString& Error) const
{
	if (!IsConfigured() || NewId.Equals(Draft.Id, ESearchCase::IgnoreCase))
	{
		Error = TEXT("Choose a new id with active project test bindings.");
		return false;
	}
	FEDbgScenario Copy = Draft;
	Copy.Id = NewId;
	const FString Json = EDbgScenario::Serialize(Copy);
	return EDbgScenario::Validate(Json, Policy, Error) && EDbgRun::Publish(EDbgRun::EFile::Scenario, NewId, Json, Error);
}

bool FEDbgPlaytest::StartFile(const FString& Id, int32 Player, FString& Error, const FString& RunId)
{
	FEDbgScenario Plan;
	return Load(Id, Plan, Error) && Start(Plan, Player, Error, RunId);
}

bool FEDbgPlaytest::Start(const FEDbgScenario& Draft, int32 Player, FString& Error, const FString& RunId)
{
	if (!IsConfigured() || Run || bRecording || bReplay || bAdvancing || bDelivering || !ValidPlayer(Player)
		|| !Debug->GetGameInstance()->GetWorld() || !CurrentMap().Equals(Policy.Map, ESearchCase::CaseSensitive))
	{
		Error = TEXT("Check test bindings, player, starting map and that no run or recording is active.");
		return false;
	}
	TGuardValue<bool> Guard(bAdvancing, true);
	TSharedRef<FEDbgRun> Next = MakeShared<FEDbgRun>();
	if (!EDbgScenario::Parse(EDbgScenario::Serialize(Draft), Policy, Next->Plan, Error)) return false;
	const FString Id = RunId.IsEmpty() ? TEXT("Run_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) : RunId;
	if (!EDbgRun::CanPublish(EDbgRun::EFile::Result, Id, Error)
		|| (Bindings.bCaptureGameplayEvents && !EDbgRun::CanPublish(EDbgRun::EFile::GameplayTrace, Id, Error))
		|| (Bindings.bCaptureAssetEvents && !EDbgRun::CanPublish(EDbgRun::EFile::AssetTrace, Id, Error))
		|| !IsConfigured()) return false;
	Next->World = Debug->GetGameInstance()->GetWorld();
	Next->Start = FPlatformTime::Seconds();
	Next->Context.RunId = Id;
	Next->Context.Player = Player;
	ActivePlayer = LocalPlayerAt(Player);
	Next->Context.Seed = Draft.Seed.IsSet() ? Draft.Seed.GetValue() : int32(FGuid::NewGuid().A & 0x7fffffff);
	Next->Events.Reserve(FEDbgRun::Capacity);
	Result = FEDbgRunResult();
	Result.RunId = Id;
	Result.Outcome = EEDbgOutcome::Running;
	Run = Next;
	// Stamp existing live inspectors even when disk export is disabled. Do not subscribe by default.
	Run->TraceOwner = Debug->GetGameInstance();
	Run->UpdateTraceContext();
	Run->bTraceRequested = Bindings.bCaptureGameplayEvents;
	if (Run->bTraceRequested)
	{
		Run->TraceHandle = EFGameplayTrace::OnRecord().AddSP(Next, &FEDbgRun::ObserveGameplay);
	}
	Run->bAssetTraceRequested = Bindings.bCaptureAssetEvents;
	if (Run->bAssetTraceRequested)
	{
		Run->AssetTraceHandle = EFAssets::OnAssetEvent().AddSP(Next, &FEDbgRun::ObserveAsset);
	}
	TravelHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddSP(AsShared(), &FEDbgPlaytest::OnMapLoaded);
	Debug->CloseMenu();
	Event(TEXT("start"), Next->Plan.Id);
	EFGameplayTrace::Record(Run->TraceOwner.Get(), EFGameplayTrace::NewId(), TEXT("Playtest.Start"),
		EEFTraceOutcome::Info, Run->Plan.Id);
	if (bShutdown || Run->bCancel)
	{
		Finish(EEDbgOutcome::Cancelled);
		return false;
	}
	Debug->SelectLocalPlayer(Player);
	return true;
}

void FEDbgPlaytest::CheckCommandLine()
{
	bCommandLineChecked = true;
	if (GIsEditor) return; // A shared PIE process can host several game instances.
	FString ScenarioId, Id;
	if (!FParse::Value(FCommandLine::Get(), TEXT("EDbgScenario="), ScenarioId)) return;
	const bool bQuit = FParse::Param(FCommandLine::Get(), TEXT("EDbgQuit"));
	if (FParse::Param(FCommandLine::Get(), TEXT("EDbgGameplayTrace"))) SetGameplayTraceEnabled(true);
	if (FParse::Param(FCommandLine::Get(), TEXT("EDbgAssetTrace"))) SetAssetTraceEnabled(true);
	FString Error;
	if (!FParse::Value(FCommandLine::Get(), TEXT("EDbgRunId="), Id) || Id.IsEmpty() || !StartFile(ScenarioId, 0, Error, Id))
	{
		UE_LOG(LogExtendedDebug, Error, TEXT("Scenario start failed. Supply a fresh EDbgRunId. %s"), *Error);
		if (bQuit) FPlatformMisc::RequestExitWithStatus(false, 2);
		return;
	}
	bQuitAfterRun = bQuit;
}

void FEDbgPlaytest::Tick(double Now)
{
	if (bAdvancing || bDelivering || bShutdown) return;
	if (!bCommandLineChecked && IsConfigured() && (GIsEditor || CurrentMap().Equals(Policy.Map, ESearchCase::CaseSensitive))) CheckCommandLine();
	if (bRecording || bReplay) TickInput(Now, HasInputFocus());
	if (!Run) return;
	TGuardValue<bool> Guard(bAdvancing, true);
	Advance(Now);
	if (Run && (Run->bCancel || bShutdown)) FinishAttempt(EEDbgOutcome::Cancelled);
}

void FEDbgPlaytest::Advance(double Now)
{
	if (Run->bCancel)
	{
		FinishAttempt(EEDbgOutcome::Cancelled);
		return;
	}
	if (!RunContextValid())
	{
		FinishAttempt(EEDbgOutcome::SetupError);
		return;
	}
	if (!Run->bPreparing)
	{
		if (!CurrentMap().Equals(Run->Plan.Map, ESearchCase::CaseSensitive))
		{
			Finish(EEDbgOutcome::SetupError);
			return;
		}
		Run->bPreparing = true;
		Run->Context.Attempt = ++Result.Attempts;
		Run->Context.Step = 0;
		Run->UpdateTraceContext();
		Run->Attempts.AddDefaulted();
		Event(TEXT("prepare"), Policy.Profile);
		if (!Bindings.Prepare(Run->Context)) FinishAttempt(EEDbgOutcome::SetupError);
		return;
	}
	if (Run->Ticket == 0)
	{
		BeginStep();
		if (Run->bCancel || !RunContextValid()) return;
		Now = FPlatformTime::Seconds();
	}
	if (Now >= Run->Deadline)
	{
		FinishStep(EEDbgOutcome::Timeout);
		return;
	}
	if (!Run->Ack.IsSet()) return;
	if (!Run->Ack.GetValue())
	{
		FinishStep(EEDbgOutcome::Rejected);
		return;
	}
	if (!Run->bArrived || Now < Run->NextPoll) return;
	const FEDbgScenarioStep& Step = Run->Step();
	FEDbgBlockResult& Block = Run->Attempts.Last().Blocks.Last();
	bool bMatches = true;
	for (FEDbgCheck& Check : Block.Checks)
	{
		if (Run->bCancel || !RunContextValid()) return;
		const FEDbgProbe& Probe = Bindings.Probes.FindChecked(Check.Id);
		const TOptional<FEDbgValue> Actual = Probe.Read(Run->Context.Player);
		// A project probe can pump a frame, travel, or consume the remaining block budget.
		if (Run->bCancel) return;
		if (!RunContextValid())
		{
			FinishStep(EEDbgOutcome::SetupError);
			return;
		}
		if (FPlatformTime::Seconds() >= Run->Deadline)
		{
			FinishStep(EEDbgOutcome::Timeout);
			return;
		}
		if (Actual.IsSet() && (Actual.GetValue().Type != Probe.Type
			|| (Probe.Type == EEDbgObservationType::Boolean && Actual.GetValue().Number != 0 && Actual.GetValue().Number != 1)))
		{
			FinishStep(EEDbgOutcome::SetupError);
			return;
		}
		if (Run->NextPoll == 0.0 || Check.Actual.IsSet() != Actual.IsSet()
			|| (Actual.IsSet() && !(Actual.GetValue() == Check.Actual.GetValue())))
		{
			Event(TEXT("observed"), Check.Id, Actual);
		}
		Check.Actual = Actual;
		bMatches &= Actual.IsSet() && Actual.GetValue() == Check.Expected;
	}
	if (bMatches) FinishStep(EEDbgOutcome::Passed);
	else if (Step.bWait) Run->NextPoll = Now + 0.2;
	else FinishStep(EEDbgOutcome::Mismatch);
}

void FEDbgPlaytest::BeginStep()
{
	++Run->Context.Step;
	Run->UpdateTraceContext();
	const FEDbgScenarioStep& Step = Run->Step();
	FEDbgBlockResult& Block = Run->Attempts.Last().Blocks.AddDefaulted_GetRef();
	Block.Step = Run->Context.Step;
	for (const auto& Pair : Step.Expect)
	{
		Block.Checks.Add(FEDbgCheck{Pair.Key, Pair.Value, {}});
	}
	Run->Ack.Reset();
	Run->bArrived = Step.ArrivalMap.IsEmpty();
	Run->NextPoll = 0.0;
	Run->Deadline = FPlatformTime::Seconds() + Step.TimeoutMs / 1000.0;
	Run->Ticket = ++NextTicket;
	Event(TEXT("action"), Step.Action);
	Run->StepTraceId = EFGameplayTrace::NewId();
	EFGameplayTrace::Record(Run->TraceOwner.Get(), Run->StepTraceId, TEXT("Playtest.Action"), EEFTraceOutcome::Info, Step.Action);
	const TWeakPtr<FEDbgPlaytest> Weak = AsShared();
	// Arm before dispatch, detach after return. Synchronous and nested callbacks cannot advance the next block.
	Run->Detach = Bindings.Actions.FindChecked(Step.Action)(Run->Context, [Weak, Ticket = Run->Ticket](bool bAccepted)
	{
		if (!IsInGameThread()) return;
		if (const TSharedPtr<FEDbgPlaytest> Self = Weak.Pin()) Self->Acknowledge(Ticket, bAccepted);
	});
}

void FEDbgPlaytest::Acknowledge(uint64 Ticket, bool bAccepted)
{
	if (!Run || bShutdown || Run->bCancel || Run->Ticket != Ticket || Run->Ack.IsSet() || FPlatformTime::Seconds() >= Run->Deadline) return;
	Run->Ack = bAccepted;
	Event(bAccepted ? TEXT("accepted") : TEXT("rejected"), Run->Step().Action);
}

void FEDbgPlaytest::OnMapLoaded(UWorld* World)
{
	if (!Run || !World || !Debug.IsValid() || World->GetGameInstance() != Debug->GetGameInstance()) return;
	if (!Run->Ticket || Run->bArrived || !Run->Step().ArrivalMap.Equals(UGameplayStatics::GetCurrentLevelName(World, true), ESearchCase::CaseSensitive))
	{
		Run->bUnexpectedMap = true;
		return;
	}
	Run->World = World;
	Run->bArrived = true;
	if (Run->bCancel || bShutdown || Run->bUnexpectedMap || FPlatformTime::Seconds() >= Run->Deadline) return;
	Event(TEXT("arrived"), Run->Step().ArrivalMap);
	if (Bindings.OnArrival && IsConfigured() && SamePlayer(Run->Context.Player))
	{
		const FEDbgActionContext Snapshot = Run->Context;
		Bindings.OnArrival(World, Snapshot);
	}
}

void FEDbgPlaytest::FinishStep(EEDbgOutcome Outcome)
{
	Run->Ticket = 0;
	if (Run->Detach)
	{
		FEDbgDetach Detach = MoveTemp(Run->Detach);
		Detach();
	}
	FEDbgBlockResult& Block = Run->Attempts.Last().Blocks.Last();
	Block.Outcome = Outcome;
	Event(EDbgRun::OutcomeName(Outcome), Run->Step().Action);
	if (EFGameplayTrace::IsEnabled())
	{
		EFGameplayTrace::Record(Run->TraceOwner.Get(), Run->StepTraceId ? Run->StepTraceId : EFGameplayTrace::NewId(),
			TEXT("Playtest.ActionResult"), EDbgRun::TraceOutcome(Outcome),
			Run->Step().Action + TEXT("  ") + EDbgRun::OutcomeName(Outcome));
	}
	if (Outcome == EEDbgOutcome::Mismatch || (Outcome == EEDbgOutcome::Timeout && Run->NextPoll > 0.0))
	{
		FString& Mismatch = Run->Attempts.Last().FirstMismatch;
		for (const FEDbgCheck& Check : Block.Checks)
		{
			if (Check.Actual.IsSet() && Check.Actual.GetValue() == Check.Expected) continue;
			Mismatch = FString::Printf(TEXT("Attempt %d, block %d, %s expected %s, observed %s"),
				Run->Context.Attempt, Block.Step, *Check.Id, *Check.Expected.ToString(),
				Check.Actual.IsSet() ? *Check.Actual.GetValue().ToString() : TEXT("unavailable"));
			if (Result.FirstMismatch.IsEmpty()) Result.FirstMismatch = Mismatch;
			break;
		}
	}
	if (Outcome != EEDbgOutcome::Passed || Run->Context.Step == Run->Plan.Steps.Num()) FinishAttempt(Outcome);
}

void FEDbgPlaytest::FinishAttempt(EEDbgOutcome Outcome)
{
	if (Run->Ticket)
	{
		FinishStep(Outcome);
		return;
	}
	if (!Run->bPreparing)
	{
		Finish(Outcome);
		return;
	}
	Run->bPreparing = false;
	FEDbgAttemptResult& Attempt = Run->Attempts.Last();
	Attempt.bCleaned = Bindings.Cleanup(Run->Context);
	if (!Attempt.bCleaned) Outcome = EEDbgOutcome::CleanupError;
	else if (Run->bCancel || bShutdown) Outcome = EEDbgOutcome::Cancelled;
	else if (!RunContextValid()) Outcome = EEDbgOutcome::SetupError;
	Attempt.Outcome = Outcome;
	Event(TEXT("cleanup"), EDbgRun::OutcomeName(Outcome));
	if (Outcome != EEDbgOutcome::Passed)
	{
		++Result.FailedAttempts;
		if (Run->FirstFailure == EEDbgOutcome::Passed) Run->FirstFailure = Outcome;
	}
	if (Outcome == EEDbgOutcome::Cancelled || Outcome == EEDbgOutcome::SetupError || Outcome == EEDbgOutcome::CleanupError)
	{
		Finish(Outcome);
	}
	else if (Run->Context.Attempt >= Run->Plan.Repeats)
	{
		Finish(Run->FirstFailure);
	}
}

void FEDbgPlaytest::Finish(EEDbgOutcome Outcome)
{
	if (Run->bFinish) return;
	Run->bFinish = true;
	const uint64 FinishId = EFGameplayTrace::NewId();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// Keep live inspectors correlated after detaching the recording. The file must end with
	// Playtest.Finish, while the public outcome can only be known after the write attempt.
	const auto Trace = EFGameplayTrace::Capture(Run->TraceOwner.Get(), FinishId);
#endif
	if (FinishId)
	{
		EFGameplayTrace::Record(Run->TraceOwner.Get(), FinishId, TEXT("Playtest.Finish"), EDbgRun::TraceOutcome(Outcome),
			EDbgRun::OutcomeName(Outcome));
	}
	Run->StopTrace();
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(TravelHandle);
	TravelHandle.Reset();
	Result.Outcome = Outcome;
	Event(TEXT("finish"), EDbgRun::OutcomeName(Outcome));
	FinalTimeline = Timeline();
	Result.bReportWritten = EDbgRun::WriteResult(*Run, Result);
	if (!Result.bReportWritten) Result.Outcome = EEDbgOutcome::WriteError;
	Run.Reset();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (!bShutdown && Debug.IsValid())
	{
		if (auto* Bus = UEFMessageSubsystem::Get(Debug.Get()))
		{
			FEDbgPlaytestFinished Event;
			Event.Outcome = Result.Outcome;
			Event.Attempts = Result.Attempts;
			Event.FailedAttempts = Result.FailedAttempts;
			Event.bReportWritten = Result.bReportWritten;
			EFGameplayTrace::FScope Scope(Trace);
			Bus->PublishFrom(Debug.Get(), EDbgMessages::PlaytestFinished, Event);
		}
	}
#endif
	if (Bindings.OnFinished && Owner.IsValid()) Bindings.OnFinished(Result);
	UE_LOG(LogExtendedDebug, Display, TEXT("Playtest %s %s"), *Result.RunId, EDbgRun::OutcomeName(Result.Outcome));
	if (bQuitAfterRun)
	{
		bQuitAfterRun = false;
		FPlatformMisc::RequestExitWithStatus(false, Result.Outcome == EEDbgOutcome::Passed ? 0 : 1);
	}
}

void FEDbgPlaytest::Cancel()
{
	if (!IsInGameThread()) return;
	if (Run && !Run->bFinish) Run->bCancel = true;
	StopInput();
}

void FEDbgPlaytest::Shutdown()
{
	if (bShutdown) return;
	bShutdown = true;
	Cancel();
	if (Run && !bAdvancing)
	{
		TGuardValue<bool> Guard(bAdvancing, true);
		FinishAttempt(EEDbgOutcome::Cancelled);
	}
}

void FEDbgPlaytest::Event(const TCHAR* Kind, const FString& Field, TOptional<FEDbgValue> Value)
{
	static_assert(sizeof(FEDbgEvent) + sizeof(TCHAR) * 128 <= 1024, "The event budget must stay under 2 MiB");
	const int32 Sequence = ++Run->Sequence;
	if (Sequence <= FEDbgRun::Capacity) Run->Events.AddDefaulted();
	else ++Result.DroppedEvents;
	FEDbgEvent& Row = Run->Events[(Sequence - 1) % FEDbgRun::Capacity];
	Row.Sequence = Sequence;
	Row.Frame = GFrameCounter;
	Row.Attempt = Run->Context.Attempt;
	Row.Step = Run->Context.Step;
	Row.Ms = (FPlatformTime::Seconds() - Run->Start) * 1000.0;
	Row.Role = EDbgRun::Role(Run->World.Get());
	Row.Kind = Kind;
	Row.Field = Field;
	Row.Value = Value;
}

FString FEDbgPlaytest::Describe() const
{
	if (Run)
	{
		FString Status = FString::Printf(TEXT("%s  |  attempt %d/%d  |  block %d/%d"), *Run->Plan.Id, Run->Context.Attempt,
			Run->Plan.Repeats, Run->Context.Step, Run->Plan.Steps.Num());
		if (Run->bTraceRequested)
		{
			Status += FString::Printf(TEXT("\nGameplay trace  |  %d rows, %d dropped"), Run->Gameplay.Num(), Run->GameplayDropped);
			if (!Run->Gameplay.IsEmpty())
			{
				const auto& Last = Run->Gameplay[(Run->Gameplay.Num() + Run->GameplayDropped - 1) % FEDbgRun::GameplayCapacity];
				Status += TEXT("  |  ") + Last.Stage + TEXT("  ") + Last.Detail.Left(120);
			}
		}
		if (Run->bAssetTraceRequested)
		{
			Status += FString::Printf(TEXT("\nAsset trace  |  %d rows, %d dropped"), Run->AssetEvents.Num(), Run->AssetDropped);
		}
		return Status;
	}
	FString Status = FString::Printf(TEXT("%s  %s  |  %d attempts, %d failed, %d dropped events\n%s"),
		*Result.RunId, EDbgRun::OutcomeName(Result.Outcome), Result.Attempts, Result.FailedAttempts,
		Result.DroppedEvents, *Result.FirstMismatch);
	if (Result.bGameplayTraceWritten)
	{
		Status += FString::Printf(TEXT("\ngameplay-trace.json  |  %d rows, %d dropped"), Result.GameplayEvents, Result.DroppedGameplayEvents);
	}
	if (Result.bAssetTraceWritten)
	{
		Status += FString::Printf(TEXT("\nasset-trace.json  |  %d rows, %d dropped"), Result.AssetEvents, Result.DroppedAssetEvents);
	}
	return Status;
}

FString FEDbgPlaytest::Timeline(int32 Lines) const
{
	if (!Run) return FinalTimeline;
	FString Text;
	for (int32 N = FMath::Max(Run->Sequence - FMath::Clamp(Lines, 0, FEDbgRun::Capacity), Result.DroppedEvents) + 1; N <= Run->Sequence; ++N)
	{
		const FEDbgEvent& E = Run->BySequence(N);
		Text += FString::Printf(TEXT("#%d  %6.0f ms  %s  %d.%d  %s %s %s\n"), N, E.Ms, E.Role, E.Attempt, E.Step,
			E.Kind, *E.Field, E.Value.IsSet() ? *E.Value.GetValue().ToString() : TEXT(""));
	}
	return Text;
}

#endif
