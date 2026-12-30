// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EDbgScenario.h"

#if EXTENDED_DEBUG_ENABLED

class UEDbgSubsystem;
class ULocalPlayer;
class UWorld;
struct FEDbgRun;
struct FEDbgRunResult;

/** The project may copy this token when binding its own world or network listener. All callbacks run on the game thread. */
struct FEDbgActionContext
{
	FString RunId;
	int32 Attempt = 0;
	int32 Step = 0;
	int32 Player = 0;
	int32 Seed = 0;
};

/**
 * Bind the result listener before dispatching the action. Return a function that detaches it.
 * The runner ignores duplicate, late and wrong-attempt acknowledgements, including synchronous replies.
 * Teardown must be safe after owner destruction. Use weak UObject references in project callbacks.
 */
using FEDbgAcknowledge = TFunction<void(bool)>;
using FEDbgDetach = TFunction<void()>;
using FEDbgAction = TFunction<FEDbgDetach(const FEDbgActionContext&, FEDbgAcknowledge)>;

struct FEDbgProbe
{
	EEDbgObservationType Type;
	/** Unavailable is distinct from false or zero. */
	TFunction<TOptional<FEDbgValue>(int32 Player)> Read;
};

enum class EEDbgInputPhase : uint8 { Pressed, Released, Axis };

struct FEDbgInputSample
{
	FString Action;
	int32 Player = 0;
	EEDbgInputPhase Phase = EEDbgInputPhase::Pressed;
	float Value = 0.f;
	int32 Milliseconds = 0;
};

/** Game-specific test surface. Only functions explicitly registered here can be called. */
struct FEDbgTestBindings
{
	FString Map;
	FString Profile;
	TSet<FString> ArrivalMaps;
	TFunction<bool(const FEDbgActionContext&)> Prepare;
	TFunction<bool(const FEDbgActionContext&)> Cleanup;
	TMap<FString, FEDbgAction> Actions;
	TMap<FString, FEDbgProbe> Probes;
	TFunction<void(UWorld*, const FEDbgActionContext&)> OnArrival;
	/** Once after publication (or a write error), while the registered owner is still valid. */
	TFunction<void(const FEDbgRunResult&)> OnFinished;

	/** Optional semantic input bridge. Route the same game action through RouteInput during normal play. */
	TMap<FString, TFunction<void(const FEDbgInputSample&)>> Inputs;
	/** Change this ID when the game's input meanings change. */
	FString MappingId;
	/** Include a local Gameplay Event Inspector artifact. Use an isolated profile with non-sensitive identifiers. */
	bool bCaptureGameplayEvents = false;
	/** Capture tracked asset events for this game instance in an independent local file. */
	bool bCaptureAssetEvents = false;
};

enum class EEDbgOutcome : uint8 { Idle, Running, Passed, Mismatch, Timeout, Rejected, Cancelled, SetupError, CleanupError, WriteError };

struct FEDbgRunResult
{
	FString RunId;
	EEDbgOutcome Outcome = EEDbgOutcome::Idle;
	int32 Attempts = 0;
	int32 FailedAttempts = 0;
	int32 DroppedEvents = 0;
	FString FirstMismatch;
	bool bReportWritten = false;
	bool bGameplayTraceWritten = false;
	int32 GameplayEvents = 0;
	int32 DroppedGameplayEvents = 0;
	bool bAssetTraceWritten = false;
	int32 AssetEvents = 0;
	int32 DroppedAssetEvents = 0;
};

/** One development-only test session per game instance. Public operations are game-thread only. */
class EXTENDEDDEBUG_API FEDbgPlaytest : public TSharedFromThis<FEDbgPlaytest>
{
public:
	explicit FEDbgPlaytest(UEDbgSubsystem* InDebug);
	bool Configure(UObject* InOwner, FEDbgTestBindings In);
	bool IsConfigured() const;
	const FEDbgScenarioPolicy& GetPolicy() const { return Policy; }
	/** Persistent menu draft. Start and SaveCopy validate a separate snapshot. */
	FEDbgScenario& EditDraft() { return EditorDraft; }
	const FEDbgRunResult& GetResult() const { return Result; }
	bool IsRunning() const { return Run.IsValid(); }
	FString Describe() const;
	FString Timeline(int32 Lines = 30) const;
	/** Changes the current profile only. The scenario file cannot enable an export. */
	bool SetGameplayTraceEnabled(bool bEnabled);
	bool IsGameplayTraceEnabled() const { return Bindings.bCaptureGameplayEvents; }
	bool SetAssetTraceEnabled(bool bEnabled);
	bool IsAssetTraceEnabled() const { return Bindings.bCaptureAssetEvents; }

	/** No paths accepted. Scenario IDs resolve under Saved/ExtendedDebug/Scenarios. Never overwrites a run. */
	bool Load(const FString& Id, FEDbgScenario& Out, FString& Error) const;
	bool SaveCopy(const FEDbgScenario& Draft, const FString& NewId, FString& Error) const;
	bool Start(const FEDbgScenario& Draft, int32 Player, FString& Error, const FString& RunId = FString());
	bool StartFile(const FString& Id, int32 Player, FString& Error, const FString& RunId = FString());
	void Cancel();

	/** True means the input was delivered or intentionally consumed during playback. Never route raw keys or UI text. */
	bool RouteInput(const FString& Action, int32 Player, EEDbgInputPhase Phase, float Axis = 0.f);
	bool BeginRecording(int32 Player);
	bool Replay(int32 Player);
	void StopInput();
	bool Trim(int32 First, int32 Last);
	bool SaveRecording(const FString& Id, FString& Error) const;
	bool LoadRecording(const FString& Id, FString& Error);
	bool IsRecording() const { return bRecording; }
	bool IsReplaying() const { return bReplay; }
	const TArray<FEDbgInputSample>& GetRecording() const { return Samples; }
	const FString& GetInputStatus() const { return InputStatus; }

private:
	friend class UEDbgSubsystem;
	friend class FEDbgRunnerTest;
	friend class FEDbgGameplayTraceTest;
	friend class FEDbgAssetTraceTest;
	friend class FEDbgRecordingTest;
	void Tick(double Now);
	void Shutdown();
	void Advance(double Now);
	void BeginStep();
	void Acknowledge(uint64 Ticket, bool bAccepted);
	void FinishStep(EEDbgOutcome Outcome);
	void FinishAttempt(EEDbgOutcome Outcome);
	void Finish(EEDbgOutcome Outcome);
	void OnMapLoaded(UWorld* World);
	void Event(const TCHAR* Kind, const FString& Field = FString(), TOptional<FEDbgValue> Value = {});
	void CheckCommandLine();
	bool HasInputFocus() const;
	void TickInput(double Now, bool bFocused);
	void ReleaseHeld();
	void Deliver(const FEDbgInputSample& Sample);
	void Record(const FEDbgInputSample& Sample);
	bool ValidPlayer(int32 Player) const;
	ULocalPlayer* LocalPlayerAt(int32 Index) const;
	bool SamePlayer(int32 Index) const;
	bool RunContextValid() const;
	FString CurrentMap() const;

	TWeakObjectPtr<UEDbgSubsystem> Debug;
	TWeakObjectPtr<UObject> Owner;
	// A split-screen player can leave and a different player can inherit that index.
	TWeakObjectPtr<ULocalPlayer> ActivePlayer;
	FEDbgTestBindings Bindings;
	FEDbgScenarioPolicy Policy;
	FEDbgScenario EditorDraft;
	TSharedPtr<FEDbgRun> Run;
	FEDbgRunResult Result;
	FString FinalTimeline;
	FDelegateHandle TravelHandle;
	uint64 NextTicket = 0;
	bool bShutdown = false;
	bool bAdvancing = false;
	bool bCommandLineChecked = false;
	bool bQuitAfterRun = false;

	TArray<FEDbgInputSample> Samples;
	TMap<FString, FEDbgInputSample> Held;
	FString InputStatus;
	int32 InputPlayer = 0;
	int32 Playhead = 0;
	double InputStart = 0.0;
	double PauseTime = -1.0;
	bool bRecording = false;
	bool bReplay = false;
	bool bDelivering = false;
	bool bStopPending = false;
	bool bStopping = false;
#if WITH_DEV_AUTOMATION_TESTS
	FString TestMap;
	TOptional<bool> TestFocus;
#endif
};

#endif // EXTENDED_DEBUG_ENABLED
