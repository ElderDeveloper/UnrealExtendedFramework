// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelAssetMetrics.h"
#include "EFFoundationVersion.h"

#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 9)

#include "Assets/EFAssetDiagnostics.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/GameInstance.h"
#include "PerfSentinelSettings.h"
#include "PerfSentinelTelemetry.h"

namespace PerfSentinelAssetMetrics
{
	static FDelegateHandle Observer;

	// Only this allowlist reaches telemetry. Never convert an event label, code or path to an FName.
	using FMeasure = TFunctionRef<void(FName, double, FName, FName)>;
	static void Measure(const FEFAssetLoadEvent& Event, const FEFAssetSnapshot* Snapshot, FMeasure Report)
	{
		const auto Count = [&Report](FName Name) { Report(Name, 1, TEXT("count"), TEXT("counter")); };
		const auto Time = [&Report](FName Name, double Ms)
		{
			if (Ms >= 0 && FMath::IsFinite(Ms)) Report(Name, Ms, TEXT("ms"), TEXT("duration"));
		};
		if (Event.Stage == TEXT("Sync"))
		{
			Count(TEXT("SyncFallbackCount"));
			Time(TEXT("SyncFallbackMs"), Event.DurationMs);
			Time(Event.Code == TEXT("Ready") ? TEXT("SyncFallbackSuccessMs") : TEXT("SyncFallbackFailureMs"), Event.DurationMs);
			return;
		}
		if (Event.Stage == TEXT("Preload"))
		{
			Count(TEXT("LegacyPreloadCount"));
			return;
		}
		if (Event.Stage == TEXT("Requested"))
		{
			Count(TEXT("RequestCount"));
		}
		else if (Event.Stage == TEXT("Completed") || Event.Stage == TEXT("Abandoned"))
		{
			Time(TEXT("RequestMs"), Event.DurationMs);
			Time(TEXT("QueueMs"), Event.QueueMs);
			if (Event.Stage == TEXT("Abandoned")) Count(TEXT("AbandonedCount"));
			else if (Event.Code == TEXT("Ready")) Count(TEXT("ReadyCount"));
			else if (Event.Code == TEXT("TimedOut")) Count(TEXT("TimeoutCount"));
			else if (Event.Code == TEXT("Cancelled")) Count(TEXT("CancelledCount"));
			else Count(TEXT("FailureCount"));
		}
		else if (Event.Stage == TEXT("Released"))
		{
			Count(TEXT("LeaseReleaseCount"));
		}
		else return;

		if (Snapshot)
		{
			Report(TEXT("QueuedRequests"), Snapshot->QueuedRequests, TEXT("count"), TEXT("gauge"));
			Report(TEXT("EstimatedHeldBytes"), double(Snapshot->KnownBytes), TEXT("bytes"), TEXT("gauge"));
			Report(TEXT("UnknownSizePaths"), Snapshot->UnknownSizePaths, TEXT("count"), TEXT("gauge"));
			Report(TEXT("OldestLeaseMs"), Snapshot->OldestLeaseSeconds * 1000.0, TEXT("ms"), TEXT("gauge"));
			Report(TEXT("PendingRequests"), Snapshot->PendingRequests, TEXT("count"), TEXT("gauge"));
			Report(TEXT("ActiveLeases"), Snapshot->ActiveLeases, TEXT("count"), TEXT("gauge"));
			Report(TEXT("HeldPaths"), Snapshot->HeldPaths, TEXT("count"), TEXT("gauge"));
			Report(TEXT("OldestWaitMs"), Snapshot->OldestWaitSeconds * 1000.0, TEXT("ms"), TEXT("gauge"));
		}
	}

	static void Observe(const UGameInstance* Game, const FEFAssetLoadEvent& Event)
	{
		const bool bProcess = Event.Stage == TEXT("Sync") || Event.Stage == TEXT("Preload");
		if (!bProcess && (!IsValid(Game) || !Event.Session.IsValid())) return;
		const auto* Loader = bProcess ? nullptr : Game->GetSubsystem<UEFAssetLoadSubsystem>();
		const FEFAssetSnapshot Snapshot = Loader ? Loader->GetAssetSnapshot() : FEFAssetSnapshot{};
		Measure(Event, Loader ? &Snapshot : nullptr, [bProcess, &Event](FName Id, double Value, FName Unit, FName Aggregation)
		{
			static const FName Domain(TEXT("FoundationAssets"));
			if (bProcess)
			{
				UPerfSentinelTelemetryLibrary::ReportMetric(Id, Domain, Value, Unit, Aggregation);
			}
			else
			{
				UPerfSentinelTelemetryLibrary::ReportInstanceMetric(Id, Domain, Value, Unit, Aggregation, Event.Session);
			}
		});
	}

	void Start()
	{
		const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
		if (Settings && Settings->bEnableFoundationAssetMetrics && !Observer.IsValid())
		{
			Observer = EFAssets::OnAssetEvent().AddStatic(&Observe);
		}
	}

	void Stop()
	{
		if (Observer.IsValid())
		{
			EFAssets::OnAssetEvent().Remove(Observer);
			Observer.Reset();
		}
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerfSentinelFoundationAssetsTest,
	"PerfSentinel.Telemetry.FoundationAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelFoundationAssetsTest::RunTest(const FString& Parameters)
{
	FEFAssetLoadEvent Event;
	Event.Owner = Event.Group = Event.Items.AddDefaulted_GetRef().Path = TEXT("/Game/Private/User");
	Event.Stage = TEXT("Sync");
	Event.Code = TEXT("NotFound");
	Event.DurationMs = 4.5;
	TMap<FName, double> Values;
	auto Capture = [this, &Values](FName Name, double Value, FName Unit, FName Aggregation)
	{
		TestFalse(TEXT("No dynamic metric names"), Name.ToString().Contains(TEXT("Private")));
		TestTrue(TEXT("Known unit"), Unit == TEXT("count") || Unit == TEXT("ms") || Unit == TEXT("bytes"));
		if (Aggregation == TEXT("counter")) Values.FindOrAdd(Name) += Value;
		else Values.Add(Name, Value);
	};
	FEFAssetSnapshot Snapshot;
	Snapshot.ActiveLeases = 2;
	Snapshot.HeldPaths = 1;
	Snapshot.KnownBytes = 4096;
	Snapshot.OldestWaitSeconds = 0.25;
	PerfSentinelAssetMetrics::Measure(Event, &Snapshot, Capture);
	Event.Code = TEXT("Ready");
	PerfSentinelAssetMetrics::Measure(Event, &Snapshot, Capture);
	TestEqual(TEXT("Repeat attempts counted"), Values.FindRef(TEXT("SyncFallbackCount")), 2.0);
	TestEqual(TEXT("Failed sync duration"), Values.FindRef(TEXT("SyncFallbackFailureMs")), 4.5);
	TestEqual(TEXT("Successful sync duration"), Values.FindRef(TEXT("SyncFallbackSuccessMs")), 4.5);
	TestFalse(TEXT("No per-game gauges on process events"), Values.Contains(TEXT("HeldPaths")));

	Event.Stage = TEXT("Completed");
	Event.Code = TEXT("TimedOut");
	PerfSentinelAssetMetrics::Measure(Event, &Snapshot, Capture);
	TestFalse(TEXT("No queue sample when not measured"), Values.Contains(TEXT("QueueMs")));
	TestEqual(TEXT("Timeout counter"), Values.FindRef(TEXT("TimeoutCount")), 1.0);
	TestEqual(TEXT("Request duration"), Values.FindRef(TEXT("RequestMs")), 4.5);
	TestEqual(TEXT("Lease count"), Values.FindRef(TEXT("ActiveLeases")), 2.0);
	TestEqual(TEXT("Unique paths"), Values.FindRef(TEXT("HeldPaths")), 1.0);
	TestEqual(TEXT("Caller estimate"), Values.FindRef(TEXT("EstimatedHeldBytes")), 4096.0);
	TestEqual(TEXT("Gauge converted to ms"), Values.FindRef(TEXT("OldestWaitMs")), 250.0);
	Event.QueueMs = 0.0;
	Event.Code = Event.Owner;
	PerfSentinelAssetMetrics::Measure(Event, &Snapshot, Capture);
	TestTrue(TEXT("Measured zero queue preserved"), Values.Contains(TEXT("QueueMs")));
	TestEqual(TEXT("Unknown code maps to a fixed failure counter"), Values.FindRef(TEXT("FailureCount")), 1.0);
	return true;
}
#endif

#else
void PerfSentinelAssetMetrics::Start() {}
void PerfSentinelAssetMetrics::Stop() {}
#endif
