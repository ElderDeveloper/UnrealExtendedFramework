// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SkeletalMeshComponent.h"
#include "Misc/AutomationTest.h"
#include "UnrealExtendedGameplay/Animation/EGAnimationTags.h"
#include "UnrealExtendedGameplay/Combat/EGMeleeTraceComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGMeleeValidationTest,
	"UnrealExtendedGameplay.Animation.Melee.ValidationAndReentrancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGMeleeValidationTest::RunTest(const FString& Parameters)
{
	UEGMeleeTraceComponent* Trace = NewObject<UEGMeleeTraceComponent>();
	USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>();
	const FGameplayTag Window = TAG_EGMelee_Window;
	FEGMeleeHitShape Shape;
	Shape.Tag = Window;
	Shape.SourceComponentName = TEXT("UnequippedSword");
	Trace->Shapes.Add(Shape);

	const auto Open = [Trace, Mesh, Window]()
	{
		return Trace->OpenWindow(Window, Mesh, FGameplayTagContainer());
	};
	TestEqual(TEXT("Missing named component never uses the default mesh"), Open(), INDEX_NONE);

	Shape.SourceComponentName = NAME_None;
	Shape.StartSocket = TEXT("MissingHilt");
	Trace->Shapes.Add(Shape);
	Shape.StartSocket = NAME_None;
	Shape.EndSocket = TEXT("MissingTip");
	Trace->Shapes.Add(Shape);
	TestEqual(TEXT("Invalid start and end sockets cannot open a window"), Open(), INDEX_NONE);

	Shape.EndSocket = NAME_None;
	Trace->Shapes.Add(Shape);
	const int32 Id = Open();
	const auto* Active = Trace->FindWindow(Id);
	TestTrue(TEXT("A valid origin shape still opens without the invalid shapes"), Active && Active->ActiveShapes.Num() == 1);
	Trace->CloseWindow(Id);

	// A single-frame trigger inside a hit notification must still close its deferred window.
	{
		TGuardValue<bool> Guard(Trace->bNotifying, true);
		Trace->CloseWindow(Open());
	}
	Trace->FlushDeferredOperations();
	TestFalse(TEXT("Deferred trigger did not leave a persistent window"), Trace->IsWindowOpen(Window));

	// Force an overflow precisely between a deferred open and its paired close.
	const int32 Unrelated = Open();
	int32 Paired = INDEX_NONE;
	{
		TGuardValue<bool> Guard(Trace->bSweeping, true);
		for (int32 Index = 0; Index < 127; ++Index)
		{
			Trace->DeferOperation([]() {});
		}
		Paired = Open();
		Trace->CloseWindow(Paired);
	}
	Trace->FlushDeferredOperations();
	TestTrue(TEXT("Overflow never leaves the paired window sweeping"), Paired != INDEX_NONE && !Trace->FindWindow(Paired));
	TestTrue(TEXT("An unrelated window survives a dropped close"), Trace->FindWindow(Unrelated) != nullptr);
	Trace->CloseWindow(Unrelated);

	// Simulate a CanHit policy that requests another window on each sweep. Each operation calls
	// FlushDeferredOperations again, just like OpenWindowWithId and CloseWindow.
	int32 Calls = 0;
	TFunction<void()> Requeue;
	Requeue = [&]()
	{
		++Calls;
		if (Calls < 12)
		{
			Trace->DeferOperation([&Requeue]() { Requeue(); });
			Trace->FlushDeferredOperations();
		}
	};
	Trace->DeferOperation([&Requeue]() { Requeue(); });
	Trace->FlushDeferredOperations();
	TestEqual(TEXT("Nested flushes share the eight pass limit"), Calls, 8);
	TestTrue(TEXT("Overflow does not survive the outer flush"), Trace->DeferredOperations.IsEmpty());
	Trace->DeferOperation([&Calls]() { ++Calls; });
	Trace->FlushDeferredOperations();
	TestEqual(TEXT("The queue is reusable after overflow"), Calls, 9);
	return true;
}

#endif
