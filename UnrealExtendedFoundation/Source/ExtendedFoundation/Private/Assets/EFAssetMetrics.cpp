// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Assets/EFAssetDiagnostics.h"

#if !UE_BUILD_SHIPPING
#include "Assets/EFAssetDiagnosticsInternal.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "Assets/EFAssetSettings.h"
#include "ExtendedFoundationModule.h"
#include "Misc/ConfigCacheIni.h"
#if WITH_EDITOR
#include "Misc/CoreDelegates.h"
#include "Misc/EngineVersionComparison.h"
#endif

namespace EFAssetMetricsPrivate
{
	static bool bEnabled = false;
	static TMap<FGuid, TMap<FName, FEFAssetMetric>> Totals;

	// PostConfigInit precedes the UObject startup phase. Read the preference without creating
	// the settings CDO, and only persist a previous opt-in once the editor is initialized.
	struct FPreference
	{
		bool bCollect = false;
		bool bMigrate = false;
	};

	static FPreference ReadPreference(TFunctionRef<bool(const TCHAR*, const TCHAR*, bool&)> Read)
	{
		const TCHAR* Section = TEXT("/Script/ExtendedFoundation.EFAssetSettings");
		bool bValue = false;
		if (Read(Section, TEXT("bEnableAssetMetrics"), bValue)) return {bValue, false};
		if (Read(Section, TEXT("bAssetMetricsPreferenceMigrated"), bValue) && bValue) return {};
		if (Read(TEXT("/Script/UnrealExtendedPerfSentinel.PerfSentinelSettings"),
			TEXT("bEnableFoundationAssetMetrics"), bValue) && bValue) return {true, true};
		return {};
	}

#if WITH_EDITOR
	static FDelegateHandle Migration;

	static FSimpleMulticastDelegate& PostEngineInit()
	{
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5, 8, 0)
		return FCoreDelegates::GetOnPostEngineInit();
#else
		return FCoreDelegates::OnPostEngineInit;
#endif
	}

	static void MigratePreference()
	{
		if (!GIsEditor || IsRunningCommandlet()) return;
		auto* Settings = GetMutableDefault<UEFAssetSettings>();
		if (Settings->bAssetMetricsPreferenceMigrated) return;
		Settings->bEnableAssetMetrics = true;
		Settings->bAssetMetricsPreferenceMigrated = true;
		if (!Settings->TryUpdateDefaultConfigFile())
		{
			UE_LOG(LogExtendedFoundation, Warning,
				TEXT("Asset metrics are enabled for this session. Could not migrate the preference to DefaultGame.ini. Check write access and save Extended Assets settings."));
		}
	}
#endif

	void Start()
	{
		const auto Preference = ReadPreference([](const TCHAR* Section, const TCHAR* Key, bool& Value)
		{
			return GConfig && GConfig->GetBool(Section, Key, Value, GGameIni);
		});
		bEnabled = Preference.bCollect;
#if WITH_EDITOR
		if (Preference.bMigrate) Migration = PostEngineInit().AddStatic(&MigratePreference);
#endif
	}

	void Stop()
	{
#if WITH_EDITOR
		if (Migration.IsValid())
		{
			PostEngineInit().Remove(Migration);
			Migration.Reset();
		}
#endif
		bEnabled = false;
		Totals.Reset();
	}

	bool Enabled() { return bEnabled; }
	void Forget(FGuid Session) { if (Session.IsValid()) Totals.Remove(Session); }

#if WITH_DEV_AUTOMATION_TESTS
	bool& TestEnabled() { return bEnabled; }
#endif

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

	static void Report(FGuid Session, FName Id, double Value, FName Unit, FName Aggregation)
	{
		auto& Metric = Totals.FindOrAdd(Session).FindOrAdd(Id);
		Metric.Unit = Unit;
		Metric.Aggregation = Aggregation;
		Metric.Value = Aggregation == TEXT("gauge") ? Value : Metric.Value + Value;
		++Metric.Samples;
		// Queue depth can also change during admission, outside the usual event broadcast.
		static bool bReporting = false;
		if (!bReporting && EFAssets::OnAssetMetric().IsBound())
		{
			TGuardValue<bool> Guard(bReporting, true);
			EFAssets::OnAssetMetric().Broadcast(Session, Id, FEFAssetMetric{Unit, Aggregation, Value, 1});
		}
	}

	void QueueDepth(FGuid Session, int32 Waiting)
	{
		if (bEnabled && Session.IsValid()) Report(Session, TEXT("QueuedRequests"), Waiting, TEXT("count"), TEXT("gauge"));
	}

	void AppendStatus(FGuid Session, TMap<FString, FString>& Details)
	{
		const auto* Metrics = Totals.Find(Session);
		if (!bEnabled || !Metrics) return;
		for (const auto& Entry : *Metrics)
		{
			const auto& Metric = Entry.Value;
			Details.Add(Entry.Key.ToString(), FString::Printf(TEXT("%.3f %s (%s, %lld samples)"),
				Metric.Value, *Metric.Unit.ToString(), *Metric.Aggregation.ToString(), Metric.Samples));
		}
	}

	void Record(const UEFAssetLoadSubsystem* Loader, const FEFAssetLoadEvent& Event)
	{
		if (!bEnabled) return;
		const bool bProcess = Event.Stage == TEXT("Sync") || Event.Stage == TEXT("Preload");
		if (bProcess ? (Loader || Event.Session.IsValid()) : (!Loader || !Event.Session.IsValid())) return;

		const FEFAssetSnapshot Snapshot = Loader ? Loader->GetAssetSnapshot() : FEFAssetSnapshot{};
		Measure(Event, Loader ? &Snapshot : nullptr, [&Event](FName Id, double Value, FName Unit, FName Aggregation)
		{
			Report(Event.Session, Id, Value, Unit, Aggregation);
		});
	}
}

EFAssets::FOnAssetMetric& EFAssets::OnAssetMetric()
{
	static FOnAssetMetric Observers;
	return Observers;
}

TMap<FName, FEFAssetMetric> EFAssets::GetMetrics(FGuid Session)
{
	check(IsInGameThread());
	return EFAssetMetricsPrivate::Totals.FindRef(Session);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetMetricsTest,
	"ExtendedFoundation.Assets.Metrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetMetricsTest::RunTest(const FString& Parameters)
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
	EFAssetMetricsPrivate::Measure(Event, &Snapshot, Capture);
	Event.Code = TEXT("Ready");
	EFAssetMetricsPrivate::Measure(Event, &Snapshot, Capture);
	TestEqual(TEXT("Repeat attempts counted"), Values.FindRef(TEXT("SyncFallbackCount")), 2.0);
	TestEqual(TEXT("Failed sync duration"), Values.FindRef(TEXT("SyncFallbackFailureMs")), 4.5);
	TestEqual(TEXT("Successful sync duration"), Values.FindRef(TEXT("SyncFallbackSuccessMs")), 4.5);
	TestFalse(TEXT("No per-game gauges on process events"), Values.Contains(TEXT("HeldPaths")));

	Event.Stage = TEXT("Completed");
	Event.Code = TEXT("TimedOut");
	EFAssetMetricsPrivate::Measure(Event, &Snapshot, Capture);
	TestFalse(TEXT("No queue sample when not measured"), Values.Contains(TEXT("QueueMs")));
	TestEqual(TEXT("Timeout counter"), Values.FindRef(TEXT("TimeoutCount")), 1.0);
	TestEqual(TEXT("Request duration"), Values.FindRef(TEXT("RequestMs")), 4.5);
	TestEqual(TEXT("Lease count"), Values.FindRef(TEXT("ActiveLeases")), 2.0);
	TestEqual(TEXT("Unique paths"), Values.FindRef(TEXT("HeldPaths")), 1.0);
	TestEqual(TEXT("Caller estimate"), Values.FindRef(TEXT("EstimatedHeldBytes")), 4096.0);
	TestEqual(TEXT("Gauge converted to ms"), Values.FindRef(TEXT("OldestWaitMs")), 250.0);
	Event.QueueMs = 0.0;
	Event.Code = Event.Owner;
	EFAssetMetricsPrivate::Measure(Event, &Snapshot, Capture);
	TestTrue(TEXT("Measured zero queue preserved"), Values.Contains(TEXT("QueueMs")));
	TestEqual(TEXT("Unknown code maps to a fixed failure counter"), Values.FindRef(TEXT("FailureCount")), 1.0);
	Event.Stage = TEXT("Preload");
	EFAssetMetricsPrivate::Measure(Event, nullptr, Capture);
	TestEqual(TEXT("Process preload measured once"), Values.FindRef(TEXT("LegacyPreloadCount")), 1.);
	Event.Stage = TEXT("Abandoned");
	EFAssetMetricsPrivate::Measure(Event, nullptr, Capture);
	TestEqual(TEXT("Lost owner mapped to abandonment"), Values.FindRef(TEXT("AbandonedCount")), 1.);

	// Verify the old ini is consulted only in the absence of a Foundation preference.
	TMap<FString, bool> Ini;
	auto Read = [&Ini](const TCHAR* Section, const TCHAR* Key, bool& Value)
	{
		const auto* Found = Ini.Find(FString(Section) + TEXT(".") + Key);
		if (Found) Value = *Found;
		return Found != nullptr;
	};
	const FString Section(TEXT("/Script/ExtendedFoundation.EFAssetSettings."));
	const FString Legacy(TEXT("/Script/UnrealExtendedPerfSentinel.PerfSentinelSettings.bEnableFoundationAssetMetrics"));
	TestFalse(TEXT("Fresh project opts out"), EFAssetMetricsPrivate::ReadPreference(Read).bCollect);
	Ini.Add(Legacy, false);
	TestFalse(TEXT("Disabled legacy setting does not trigger a file write"), EFAssetMetricsPrivate::ReadPreference(Read).bMigrate);
	Ini.Add(Legacy, true);
	const auto Imported = EFAssetMetricsPrivate::ReadPreference(Read);
	TestTrue(TEXT("Explicit legacy opt-in transferred"), Imported.bCollect && Imported.bMigrate);
	Ini.Add(Section + TEXT("bEnableAssetMetrics"), false);
	TestFalse(TEXT("Foundation opt-out wins"), EFAssetMetricsPrivate::ReadPreference(Read).bCollect);
	Ini.Add(Section + TEXT("bEnableAssetMetrics"), true);
	const auto Current = EFAssetMetricsPrivate::ReadPreference(Read);
	TestTrue(TEXT("Current preference preserved"), Current.bCollect && !Current.bMigrate);
	Ini.Remove(Section + TEXT("bEnableAssetMetrics"));
	Ini.Add(Section + TEXT("bAssetMetricsPreferenceMigrated"), true);
	const auto Disabled = EFAssetMetricsPrivate::ReadPreference(Read);
	TestTrue(TEXT("Returning to default cannot re-import"), !Disabled.bCollect && !Disabled.bMigrate);
	return true;
}
#endif
#endif
