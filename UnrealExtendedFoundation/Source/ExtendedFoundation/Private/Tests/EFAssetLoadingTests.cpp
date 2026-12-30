// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetLoading.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/Texture2D.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetLegacyContractTest, "ExtendedFoundation.Assets.LegacyContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetLegacyContractTest::RunTest(const FString&)
{
	// A transition may re-enter the loader before the outer call returns.
	const auto Completions = MakeShared<int32>(0);
	auto Empty = EFAssets::Preload({}, [Completions]()
	{
		++*Completions;
		EFAssets::Preload({ FSoftObjectPath() }, [Completions]() { ++*Completions; }, 50);
	});
	TestFalse(TEXT("Empty list has no handle"), Empty.IsValid());
	TestEqual(TEXT("Both empty paths complete inline, exactly once"), *Completions, 2);
	TestFalse(TEXT("Null entries alone have no handle"), EFAssets::Preload({ FSoftObjectPath() }).IsValid());

	const auto Before = EFAssets::GetSyncStats();
	const TSoftObjectPtr<UTexture2D> Unset;
	const TSoftClassPtr<AActor> NoClass;
	TestNull(TEXT("No object fallback for unset reference"), EFAssets::Resolve(Unset, TEXT("Unset")));
	TestNull(TEXT("No class fallback for unset reference"), EFAssets::Resolve(NoClass, TEXT("Unset")));
	TestNull(TEXT("No class when unset"), EFAssets::TryResolve(NoClass));
	const FSoftObjectPath Missing(TEXT("/Game/ExtendedFoundationTests/Absent.Absent"));
	TestNull(TEXT("Missing object is a non-blocking miss"), EFAssets::TryResolve(TSoftObjectPtr<UTexture2D>(Missing)));
	TestNull(TEXT("Missing class is a non-blocking miss"), EFAssets::TryResolve(TSoftClassPtr<AActor>(Missing)));

	const TSoftClassPtr<AActor> NativeClass(AActor::StaticClass());
	TestTrue(TEXT("Resident class found without I/O"), EFAssets::TryResolve(NativeClass) == AActor::StaticClass());
	TestTrue(TEXT("Resolve keeps resident class"), EFAssets::Resolve(NativeClass, TEXT("ClassHit")) == AActor::StaticClass());
	TestEqual(TEXT("Null references, hits and TryResolve misses never count as fallbacks"),
		EFAssets::GetSyncStats().Attempts, Before.Attempts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetLegacyStreamTest, "ExtendedFoundation.Assets.LegacyStream",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetLegacyStreamTest::RunTest(const FString&)
{
	const TSoftObjectPtr<UTexture2D> Texture(FSoftObjectPath(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")));
	auto Replies = MakeShared<int32>(0);
	auto Keep = EFAssets::Preload({ FSoftObjectPath(), Texture.ToSoftObjectPath() }, [Replies]() { ++*Replies; }, 50);
	if (!TestTrue(TEXT("Non-empty request retains a streamable handle"), Keep.IsValid())) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("engine texture"), [Replies]() { return *Replies > 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Keep, Replies, Texture]()
	{
		TestTrue(TEXT("Streamable handle completed"), Keep->HasLoadCompleted());
		TestEqual(TEXT("One delivery for mixed input"), *Replies, 1);
		const int64 Before = EFAssets::GetSyncStats().Attempts;
		UTexture2D* Loaded = EFAssets::TryResolve(Texture);
		if (!TestNotNull(TEXT("Texture remains resident while handle is held"), Loaded)) return;
		TestTrue(TEXT("Resolve reuses prepared object"), EFAssets::Resolve(Texture, TEXT("Resident")) == Loaded);
		TestEqual(TEXT("No synchronous fallback on hit"), EFAssets::GetSyncStats().Attempts, Before);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAssetFallbackMetricsTest, "ExtendedFoundation.Assets.SyncMetrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAssetFallbackMetricsTest::RunTest(const FString&)
{
	// A real resident path of the wrong type forces the typed fallback twice, without a disk
	// dependency or version-specific "missing package" warnings from the engine.
	const FSoftObjectPath Path(AActor::StaticClass()->GetPathName());
	const TSoftObjectPtr<UTexture2D> WrongType(Path);
	TestNull(TEXT("A class is not a texture"), EFAssets::TryResolve(WrongType));

	TArray<FEFAssetSyncEvent> Events;
	const FDelegateHandle Observer = EFAssets::OnSyncLoad().AddLambda([&](const FEFAssetSyncEvent& Event)
	{
		if (Event.Path == Path) Events.Add(Event);
	});
	ON_SCOPE_EXIT { EFAssets::OnSyncLoad().Remove(Observer); };
	const auto Before = EFAssets::GetSyncStats();
	TestNull(TEXT("First typed miss"), EFAssets::Resolve(WrongType, TEXT("FirstConsumer")));
	TestNull(TEXT("Second typed miss"), EFAssets::Resolve(WrongType, TEXT("SecondConsumer")));
	const auto After = EFAssets::GetSyncStats();
	TestEqual(TEXT("Count every attempt"), After.Attempts - Before.Attempts, int64(2));
	TestEqual(TEXT("Both attempts failed"), After.Failures - Before.Failures, int64(2));
	TestEqual(TEXT("No successful fallback"), After.Successes, Before.Successes);
	TestTrue(TEXT("At most one log per path, even on a test rerun"),
		After.ReportedPaths == Before.ReportedPaths || After.ReportedPaths == Before.ReportedPaths + 1);
	if (!TestEqual(TEXT("Log suppression never suppresses measurements"), Events.Num(), 2)) return false;
	TestTrue(TEXT("Both contexts retained"), Events[0].Context == TEXT("FirstConsumer") && Events[1].Context == TEXT("SecondConsumer"));
	TestTrue(TEXT("Typed results measured"), !Events[0].bSuccess && !Events[1].bSuccess);
	const double Elapsed = Events[0].DurationMs + Events[1].DurationMs;
	TestTrue(TEXT("Duration total includes both events"), Events[0].DurationMs >= 0.0 && Events[1].DurationMs >= 0.0 &&
		FMath::IsNearlyEqual(After.TotalMs - Before.TotalMs, Elapsed, 0.001));
	return true;
}

#endif
