// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetDiagnostics.h"

#if !UE_BUILD_SHIPPING
#include "Assets/EFAssetDiagnosticsInternal.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"

EFAssets::FOnAssetEvent& EFAssets::OnAssetEvent()
{
	static FOnAssetEvent Observers;
	return Observers;
}

namespace EFAssetLoadingPrivate
{
	static bool bEmitting = false;
	struct FCapture
	{
		FString BuildId, RunId, SessionId;
		double Started = -1;
	};
	static FCapture Current;

	static FCapture LaunchContext()
	{
		FCapture Launch;
		FParse::Value(FCommandLine::Get(), TEXT("-EFAssetBuildId="), Launch.BuildId);
		FParse::Value(FCommandLine::Get(), TEXT("-EFAssetRunId="), Launch.RunId);
		Launch.BuildId = Launch.BuildId.TrimStartAndEnd().Left(256);
		Launch.RunId = Launch.RunId.TrimStartAndEnd().Left(128);
		return Launch;
	}

	void Stamp(FEFAssetLoadEvent& Event)
	{
		static const FCapture Launch = LaunchContext();
		const bool bCapturing = !Current.SessionId.IsEmpty();
		Event.Time = FDateTime::UtcNow().ToIso8601();
		Event.ProcessId = FPlatformProcess::GetCurrentProcessId();
		Event.PlatformSeconds = FPlatformTime::Seconds();
		Event.CaptureSessionId = Current.SessionId;
		Event.CaptureElapsedSeconds = bCapturing && Event.PlatformSeconds >= Current.Started ?
			Event.PlatformSeconds - Current.Started : -1;
		Event.BuildId = bCapturing && !Current.BuildId.IsEmpty() ? Current.BuildId : Launch.BuildId;
		Event.RunId = bCapturing ? Current.RunId : Event.Playtest.IsEmpty() ? Launch.RunId : Event.Playtest;
	}

	bool Observed()
	{
		return IsInGameThread() && !bEmitting && (EFAssets::OnAssetEvent().IsBound() || EFAssetMetricsPrivate::Enabled());
	}

	void Emit(const UEFAssetLoadSubsystem* Loader, FEFAssetLoadEvent Event)
	{
		if (!Observed()) return;
		TGuardValue<bool> Guard(bEmitting, true);
		const bool bTrace = EFAssets::OnAssetEvent().IsBound();
		if (bTrace) Stamp(Event);
		EFAssetMetricsPrivate::Record(Loader, Event);
		if (bTrace) EFAssets::OnAssetEvent().Broadcast(Loader ? Loader->GetGameInstance() : nullptr, Event);
	}
}

void EFAssets::BeginTraceContext(const FString& BuildId, const FString& RunId, const FString& CaptureSessionId,
	double StartedPlatformSeconds)
{
	check(IsInGameThread());
	auto& Context = EFAssetLoadingPrivate::Current;
	Context = {};
	if (CaptureSessionId.IsEmpty() || RunId.IsEmpty() || !FMath::IsFinite(StartedPlatformSeconds) ||
		StartedPlatformSeconds < 0 || BuildId.Len() > 256 || RunId.Len() > 128 || CaptureSessionId.Len() > 128) return;
	Context = {BuildId, RunId, CaptureSessionId, StartedPlatformSeconds};
}

void EFAssets::EndTraceContext(const FString& CaptureSessionId)
{
	check(IsInGameThread());
	auto& Context = EFAssetLoadingPrivate::Current;
	if (Context.SessionId.Equals(CaptureSessionId, ESearchCase::CaseSensitive)) Context = {};
}

FString EFAssets::ToJson(const TArray<FEFAssetLoadEvent>& Events, int32 Dropped)
{
	FString Json;
	auto W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	W->WriteObjectStart();
	W->WriteValue(TEXT("schema"), TEXT("Extended.Assets.1"));
	W->WriteValue(TEXT("droppedEvents"), Dropped);
	W->WriteArrayStart(TEXT("events"));
	for (const auto& E : Events)
	{
		W->WriteObjectStart();
		W->WriteValue(TEXT("time"), E.Time);
		W->WriteValue(TEXT("stage"), E.Stage);
		W->WriteValue(TEXT("session"), E.Session.IsValid() ? E.Session.ToString() : FString());
		W->WriteValue(TEXT("buildId"), E.BuildId);
		W->WriteValue(TEXT("runId"), E.RunId);
		W->WriteValue(TEXT("captureSessionId"), E.CaptureSessionId);
		W->WriteValue(TEXT("processId"), int64(E.ProcessId));
		if (E.PlatformSeconds >= 0)
		{
			W->WriteValue(TEXT("timebase"), TEXT("process_platform_seconds"));
			W->WriteValue(TEXT("platformSeconds"), E.PlatformSeconds);
		}
		if (E.CaptureElapsedSeconds >= 0) W->WriteValue(TEXT("captureElapsedSeconds"), E.CaptureElapsedSeconds);
		// Keep counters lossless in tools that parse JSON numbers as doubles.
		W->WriteValue(TEXT("requestId"), LexToString(E.RequestId));
		W->WriteValue(TEXT("leaseId"), LexToString(E.LeaseId));
		W->WriteValue(TEXT("transitionId"), LexToString(E.TransitionId));
		W->WriteValue(TEXT("group"), E.Group);
		W->WriteValue(TEXT("world"), E.World);
		W->WriteValue(TEXT("netMode"), E.NetMode);
		W->WriteValue(TEXT("owner"), E.Owner);
		W->WriteValue(TEXT("scope"), E.Scope);
		W->WriteValue(TEXT("code"), E.Code);
		W->WriteValue(TEXT("priority"), E.Priority);
		W->WriteValue(TEXT("durationMs"), E.DurationMs);
		if (E.QueueMs >= 0) W->WriteValue(TEXT("queueMs"), E.QueueMs);
		W->WriteValue(TEXT("playtest"), E.Playtest);
		W->WriteValue(TEXT("attempt"), E.Attempt);
		W->WriteValue(TEXT("step"), E.Step);
		W->WriteValue(TEXT("totalItems"), E.TotalItems);
		W->WriteValue(TEXT("omittedItems"), FMath::Max(0, E.TotalItems - E.Items.Num()));
		W->WriteArrayStart(TEXT("items"));
		for (const auto& Row : E.Items)
		{
			W->WriteObjectStart();
			W->WriteValue(TEXT("path"), Row.Path);
			W->WriteValue(TEXT("expected"), Row.Expected);
			W->WriteValue(TEXT("actual"), Row.Actual);
			W->WriteValue(TEXT("code"), Row.Code);
			W->WriteValue(TEXT("required"), Row.bRequired);
			W->WriteValue(TEXT("classReference"), Row.bClassReference);
			W->WriteObjectEnd();
		}
		W->WriteArrayEnd();
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();
	W->WriteObjectEnd();
	W->Close();
	return Json;
}
#endif
