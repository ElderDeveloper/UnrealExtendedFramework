// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "EFFoundationVersion.h"
#include "EFTestMessageTypes.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/MemoryBase.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Messages/EFGameplayTrace.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#endif

namespace EFMessageBenchmark
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Channel, "EFMessageBenchmark.Publish");
	constexpr int32 Batch = 128;
	constexpr int32 Samples = 21;

	// Some engine configurations compile out allocation counters. Never report a missing
	// measurement as zero. Capture -trace=default,memory for call stacks or per-thread counts.
	template<typename T>
	auto AllocationCalls(int) -> decltype(T::GetTotalMallocCalls(), T::GetTotalReallocCalls(), int64{})
	{
		return int64(T::GetTotalMallocCalls()) + int64(T::GetTotalReallocCalls());
	}

	template<typename T>
	int64 AllocationCalls(long) { return -1; }
}

// This file can also run unchanged on 1.15. That version observes gameplay actions only,
// so enabling a trace observer produces no generic Bus rows in the baseline.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFMessageBenchmarkTest, "ExtendedFoundation.Messages.Benchmark",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFMessageBenchmarkTest::RunTest(const FString&)
{
	using namespace EFMessageBenchmark;
	const auto* LogSetting = IConsoleManager::Get().FindConsoleVariable(TEXT("Extended.Messages.Log"));
	if (EFGameplayTrace::OnRecord().IsBound() || (LogSetting && LogSetting->GetInt() != 0))
	{
		AddError(TEXT("Run the message benchmark in a clean session with no active inspectors and Extended.Messages.Log=0."));
		return false;
	}
	const FGameplayTag Tag = EFMessageBenchmark::Channel.GetTag();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const FName Module(TEXT("EFMessageBenchmark"));
	if (!TestTrue(TEXT("Benchmark contract"), EFMessages::Register<FEFTestMessage>(
		Tag.GetTagName(), Module, false, {}, 1, false, true))) return false;
	ON_SCOPE_EXIT { EFMessages::UnregisterOwner(Module); };
#endif
	const int64 BeforeProbe = AllocationCalls<FMalloc>(0);
	FMemory::Free(FMemory::Malloc(128));
	const bool bCounts = AllocationCalls<FMalloc>(0) > BeforeProbe;
	AddInfo(TEXT("MessageBench p50/p95 are ns per publish from batch averages. Memory and malloc+realloc are process-wide. Calls=-1 means unavailable."));

	TWeakPtr<int32> ShutdownProbe;
	{
		EFTest::FScopedGameInstance Game;
		UEFMessageSubsystem* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
		if (!Bus || !Game.GetWorld()) return false;
		Game.GetWorld()->SetGameInstance(Game.Get());

		for (const bool bObserve : {false, true})
		{
			int32 Rows = 0;
			FDelegateHandle Observer;
			if (bObserve)
			{
				Observer = EFGameplayTrace::OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Row)
				{
					if (Owner == Game.Get() && Row.Stage == TEXT("Bus")) ++Rows;
				});
			}
			ON_SCOPE_EXIT { if (Observer.IsValid()) EFGameplayTrace::OnRecord().Remove(Observer); };

			for (const int32 Length : {0, 16, 32768})
			{
				FEFTestMessage Data;
				Data.Label = FString::ChrN(Length, TEXT('x'));
				const auto Publish = [&]()
				{
					// Include payload construction and the public template's copy cost.
					if (Length) Bus->BroadcastMessage(Tag, Data);
					else Bus->BroadcastMessage(Tag, FInstancedStruct());
				};

				for (const int32 Count : {0, 1, 32})
				{
					int32 Calls = 0;
					TArray<FEFMessageListenerHandle> Listeners;
					for (int32 I = 0; I < Count; ++I)
						Listeners.Add(Bus->RegisterListener(Tag, [&](FGameplayTag, const FInstancedStruct&) { ++Calls; }));
					for (int32 I = 0; I < Batch; ++I) Publish();
					Calls = Rows = 0;
					TArray<double, TInlineAllocator<Samples>> Times;
					const auto Initial = FPlatformMemory::GetStats();
					const int64 Before = AllocationCalls<FMalloc>(0);
					for (int32 Sample = 0; Sample < Samples; ++Sample)
					{
						const double Start = FPlatformTime::Seconds();
						for (int32 I = 0; I < Batch; ++I) Publish();
						Times.Add((FPlatformTime::Seconds() - Start) * 1.e9 / Batch);
					}
					const int64 After = AllocationCalls<FMalloc>(0);
					const auto Final = FPlatformMemory::GetStats();
					Times.Sort();
					constexpr int32 Publications = Samples * Batch;
					const int32 ExpectedRows = EF_FOUNDATION_VERSION_AT_LEAST(1, 16) && bObserve ? Publications : 0;
					const auto& History = Bus->GetRecentMessages();
					AddInfo(FString::Printf(TEXT("MessageBench Version=%d Trace=%d Listeners=%d Chars=%d N=%d ")
						TEXT("P50=%.1f P95=%.1f Calls=%lld RSSDelta=%lld PeakRSS=%lld HistoryBytes=%lld ")
						TEXT("HistoryEvicted=%d DeliveryLoss=%d Rows=%d TraceLoss=%d"),
						EF_FOUNDATION_VERSION, int32(bObserve), Count, Length, Publications,
						Times[Samples / 2], Times[Samples * 95 / 100], bCounts && After >= Before ? After - Before : int64(-1),
						int64(Final.UsedPhysical) - int64(Initial.UsedPhysical), int64(Final.PeakUsedPhysical),
						int64(History.GetAllocatedSize()), Publications - History.Num(), Publications * Count - Calls, Rows, ExpectedRows - Rows));
					TestEqual(TEXT("No callback loss"), Calls, Publications * Count);
					TestEqual(TEXT("No observation loss"), Rows, ExpectedRows);
					TestTrue(TEXT("Bounded history"), History.Num() == 64 && History.Last().ListenerCount == Count);
					for (auto& Listener : Listeners) Listener.Unregister();
					TestEqual(TEXT("No residual listeners"), Bus->CountListeners(Tag), 0);
				}
			}
		}

		int32 Depth = 0;
		auto Loop = Bus->RegisterListener(Tag, [&](FGameplayTag, const FInstancedStruct&)
		{
			++Depth;
			Bus->BroadcastMessage(Tag, FInstancedStruct());
		});
		AddExpectedMessage(TEXT("dropped to stop a loop"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		Bus->BroadcastMessage(Tag, FInstancedStruct());
		Loop.Unregister();
		TestEqual(TEXT("Recursion is bounded"), Depth, 16);

		// The weak probe detects retained callbacks without forcing global garbage collection.
		TArray<FEFMessageListenerHandle> Handles;
		TSharedPtr<int32> Token = MakeShared<int32>(0);
		ShutdownProbe = Token;
		for (int32 I = 0; I < 512; ++I)
			Handles.Add(Bus->RegisterListener(Tag, [Token](FGameplayTag, const FInstancedStruct&) { ++*Token; }));
		Bus->BroadcastMessage(Tag, FInstancedStruct());
		TestEqual(TEXT("Fan-out after recursion"), *Token, 512);
		for (auto& Handle : Handles) Handle.Unregister();
		Token.Reset();
		TestFalse(TEXT("Unregister releases callback captures"), ShutdownProbe.IsValid());
		UObject* Owner = NewObject<UObject>();
		Token = MakeShared<int32>(0);
		ShutdownProbe = Token;
		Bus->RegisterListener(Tag, [Token](FGameplayTag, const FInstancedStruct&) { ++*Token; },
			EEFMessageMatch::ExactMatch, nullptr, Owner);
		Token.Reset();
		Owner->MarkAsGarbage();
		Bus->BroadcastMessage(Tag, FInstancedStruct());
		TestFalse(TEXT("Dead owner pruning releases its callback"), ShutdownProbe.IsValid());
		Token = MakeShared<int32>(0);
		ShutdownProbe = Token;
		Bus->RegisterListener(Tag, [Token](FGameplayTag, const FInstancedStruct&) { ++*Token; });
	}
	TestFalse(TEXT("Shutdown releases a forgotten subscription"), ShutdownProbe.IsValid());
	TestFalse(TEXT("No surviving trace observer"), EFGameplayTrace::OnRecord().IsBound());
	EFTest::FScopedGameInstance Next;
	const auto* NextBus = Next.GetSubsystem<UEFMessageSubsystem>();
	return TestTrue(TEXT("New game starts clean"), NextBus && !NextBus->CountListeners(Tag) && !NextBus->GetRecentMessages().ContainsByPredicate(
		[Tag](const auto& Row) { return Row.Channel == Tag; }));
}

#endif
