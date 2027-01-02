// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedPerfSentinel.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedPerfSentinel");

#include "PerfSentinelConsoleCommands.h"
#include "PerfSentinelAnalysisManager.h"
#include "PerfSentinelSettings.h"
#include "PerfSentinelTraceController.h"
#include "PerfSentinelTelemetry.h"
#include "Misc/CoreDelegates.h"

#define LOCTEXT_NAMESPACE "FUnrealExtendedPerfSentinelModule"

FUnrealExtendedPerfSentinelModule* FUnrealExtendedPerfSentinelModule::Instance = nullptr;

FUnrealExtendedPerfSentinelModule::~FUnrealExtendedPerfSentinelModule() = default;

void FUnrealExtendedPerfSentinelModule::StartupModule()
{
	Instance = this;
	UPerfSentinelSettings::ApplyCommandLineOverrides();
	FPerfSentinelTelemetry::Get().Initialize();
	TraceController = MakeUnique<FPerfSentinelTraceController>();
	AnalysisManager = MakeShared<FPerfSentinelAnalysisManager>();
	// Finishing a capture still uses UObjects, render commands and worker threads.
	// Module unload during engine shutdown can be too late for all three.
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FUnrealExtendedPerfSentinelModule::ShutdownRuntime);

#if !WITH_EDITOR
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (!Settings || !Settings->bEnablePackagedBuildConsoleCommands)
	{
		return;
	}
#endif

	ConsoleCommands = MakeUnique<FPerfSentinelConsoleCommands>();
}

void FUnrealExtendedPerfSentinelModule::ShutdownModule()
{
	FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
	EnginePreExitHandle.Reset();
	ShutdownRuntime();
}

void FUnrealExtendedPerfSentinelModule::ShutdownRuntime()
{
	if (Instance != this) return;
	Instance = nullptr;
	ConsoleCommands.Reset();
	if (AnalysisManager)
	{
		AnalysisManager->Shutdown();
	}
	AnalysisManager.Reset();
	TraceController.Reset();
	FPerfSentinelTelemetry::Get().Shutdown();
}

TSharedPtr<FPerfSentinelAnalysisManager> FUnrealExtendedPerfSentinelModule::GetAnalysisManager()
{
	return Instance ? Instance->AnalysisManager : nullptr;
}

FPerfSentinelTraceController* FUnrealExtendedPerfSentinelModule::GetTraceController()
{
	return Instance ? Instance->TraceController.Get() : nullptr;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealExtendedPerfSentinelModule, UnrealExtendedPerfSentinel)
