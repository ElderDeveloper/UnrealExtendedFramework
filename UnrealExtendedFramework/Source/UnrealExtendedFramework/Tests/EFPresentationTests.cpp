// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Materials/Material.h"
#include "Systems/Loading/Data/EFTransitionValidation.h"
#include "Systems/UI/EFPlayerPresentationSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPresentationQueueTest, "UnrealExtendedFramework.LoadingScreen.PlayerNotices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPresentationQueueTest::RunTest(const FString& Parameters)
{
	auto* Player = NewObject<ULocalPlayer>(GEngine);
	auto* UI = NewObject<UEFPlayerPresentationSubsystem>(Player);
	const FText Message = FText::FromString(TEXT("Loading"));
	TestFalse(TEXT("A missing presenter is reported to the caller"), UI->QueuePlayerNotice(TEXT("NoListener"), Message, 0));
	TestTrue(TEXT("Enqueue"), UI->Enqueue(TEXT("First"), Message, 0, 1));
	TestTrue(TEXT("Same priority"), UI->Enqueue(TEXT("Second"), Message, 0, 1));
	TestTrue(TEXT("High priority"), UI->Enqueue(TEXT("Failure"), Message, 10, 1));
	TestFalse(TEXT("Ignore a repeat during loading"), UI->Enqueue(TEXT("Failure"), Message, 20, 1));
	TestTrue(TEXT("An independent retry may report the same error"), UI->Enqueue(TEXT("Failure"), Message, 5, 2));
	TestEqual(TEXT("Highest priority first"), UI->Pending[0].TransitionId, int64(1));
	TestEqual(TEXT("Other attempt follows"), UI->Pending[1].TransitionId, int64(2));
	TestEqual(TEXT("Ties are stable"), UI->Pending[2].Key, FName(TEXT("First")));
	UI->Delivered.Add(UEFPlayerPresentationSubsystem::FDelivered{TEXT("Failure"), 1});
	UI->Pending.RemoveAt(0);
	TestFalse(TEXT("A delivered notification stays deduplicated"), UI->Enqueue(TEXT("Failure"), Message, 0, 1));
	UI->LoadingId = 12;
	FEFLoadingTransition Old;
	Old.TransitionId = 11;
	UI->TransitionFinished(Old);
	TestTrue(TEXT("Old completion cannot lift a newer gate"), UI->IsLoading() && UI->PendingRetry == 0);
	TestFalse(TEXT("An old window handle has no effect"), UI->PopPlayerModal(99));
	FTSTicker::GetCoreTicker().RemoveTicker(UI->DeliveryTicker);
	UI->DeliveryTicker.Reset();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFTransitionProfileTest, "UnrealExtendedFramework.LoadingScreen.ProfileValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFTransitionProfileTest::RunTest(const FString& Parameters)
{
	auto* Profile = NewObject<UEFLoadingTransitionProfile>();
	auto* Material = NewObject<UMaterial>();
	Material->MaterialDomain = MD_Surface;
	auto& Layer = Profile->MaterialLayers.AddDefaulted_GetRef();
	Layer.Material = Material;
	Layer.Size.X = 0;
	Profile->RequiredAssets.AddDefaulted();
	const auto Errors = EFTransitionValidation::Check(*Profile);
	TestEqual(TEXT("Missing required asset, invalid size and wrong domain all reported"), Errors.Num(), 3);
	Material->MaterialDomain = MD_UI;
	Layer.Size.X = 512;
	Profile->RequiredAssets.Reset();
	TestTrue(TEXT("A valid UI layer passes"), EFTransitionValidation::Check(*Profile).IsEmpty());
	return true;
}
#endif
