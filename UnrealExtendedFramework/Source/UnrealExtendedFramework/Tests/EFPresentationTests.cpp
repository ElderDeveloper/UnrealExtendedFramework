// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "InputMappingContext.h"
#include "Materials/Material.h"
#include "Systems/Input/EFInputMappingComponent.h"
#include "Systems/Loading/Data/EFTransitionValidation.h"
#include "Systems/UI/EFPlayerPresentationSubsystem.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "Testing/EFTestHelpers.h"
#endif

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
	UI->bRetryEnabled = true;
	FEFLoadingTransition Failed;
	Failed.TransitionId = 12;
	Failed.Result = FEFResult::TimedOut(TEXT("Loading"), 1.f);
	UI->TransitionFinished(Failed);
	TestEqual(TEXT("A timed out transition queues one retry"), UI->PendingRetry, int64(12));
	const double Deadline = UI->RetryDeadline;
	UI->TransitionFinished(Failed);
	TestTrue(TEXT("A duplicate cannot reset the deadline"), Deadline == UI->RetryDeadline);
	FEFLoadingTransition Superseded;
	Superseded.TransitionId = 13;
	Superseded.Result = FEFResult::Cancelled(TEXT("Loading"));
	UI->TransitionFinished(Superseded);
	TestEqual(TEXT("Completion without a preparing phase retires the previous retry"), UI->PendingRetry, int64(0));
	UI->TransitionFinished(Failed);
	TestEqual(TEXT("Late failure cannot re-arm the retry"), UI->PendingRetry, int64(0));
	FTSTicker::GetCoreTicker().RemoveTicker(UI->DeliveryTicker);
	UI->DeliveryTicker.Reset();

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFTest::FScopedGameInstance Game;
	auto* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Screen || !Bus) return false;
	auto* Bound = NewObject<UEFPlayerPresentationSubsystem>(Player);
	const int32 PhaseListeners = Bus->CountListeners(EFFrameworkMessages::LoadingPhaseChanged);
	const int32 EndListeners = Bus->CountListeners(EFFrameworkMessages::LoadingFinished);
	const int64 First = Screen->BeginLoadingTransition(TEXT("L_First"));
	Bound->ObserveLoading(*Screen);
	Bound->ObserveLoading(*Screen);
	TestTrue(TEXT("Player joining mid-transition inherits its gate"), First > 0 && Bound->LoadingId == First);
	TestEqual(TEXT("One phase subscription"), Bus->CountListeners(EFFrameworkMessages::LoadingPhaseChanged), PhaseListeners + 1);
	TestEqual(TEXT("One completion subscription"), Bus->CountListeners(EFFrameworkMessages::LoadingFinished), EndListeners + 1);
	TestFalse(TEXT("No duplicate native subscription"), Screen->OnLoadingPhaseChangedNative.IsBoundToObject(Bound)
		|| Screen->OnLoadingTransitionFinishedNative.IsBoundToObject(Bound));
	FEFLoadingMessage Late;
	Late.TransitionId = First;
	Late.Phase = EEFLoadingPhase::Finished;
	Bus->BroadcastMessage(EFFrameworkMessages::LoadingFinished, Late);
	TestEqual(TEXT("A message cannot complete a live transition"), Bound->LoadingId, First);
	Screen->CancelLoadingTransition(First);
	TestEqual(TEXT("Real cancellation releases the gate"), Bound->LoadingId, int64(0));
	const int64 Second = Screen->BeginLoadingTransition(TEXT("L_Second"));
	Bus->BroadcastMessage(EFFrameworkMessages::LoadingFinished, Late);
	TestTrue(TEXT("Late completion cannot release a new gate"), Second > First && Bound->LoadingId == Second);
	Bound->StopObservingLoading();
	TestEqual(TEXT("Phase subscription released"), Bus->CountListeners(EFFrameworkMessages::LoadingPhaseChanged), PhaseListeners);
	TestEqual(TEXT("Completion subscription released"), Bus->CountListeners(EFFrameworkMessages::LoadingFinished), EndListeners);
	Screen->CancelLoadingTransition(Second);
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFModalInputTest, "UnrealExtendedFramework.LoadingScreen.ModalInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFModalInputTest::RunTest(const FString& Parameters)
{
	// No player is attached. Registration alone must never admit a player modal.
	auto* Input = NewObject<UEFInputMappingComponent>();
	auto* Context = NewObject<UInputMappingContext>();
	FEFInputMappingHandle Existing, Temporary;
	TestTrue(TEXT("First owner registers"), Input->ApplyInputMappingOverride(Input, {FEFInputMappingSpec::Make(Context, 50)}, Existing));
	TestTrue(TEXT("Modal can register as well"), Input->ApplyInputMappingOverride(Input, {FEFInputMappingSpec::Make(Context, 5)}, Temporary));
	TestTrue(TEXT("Ticket exists"), Input->IsInputMappingHandleActive(Temporary));
	TestFalse(TEXT("Registration has no active player input"), Input->IsInputMappingOverrideApplied(Temporary));
	TestTrue(TEXT("Roll back only the new ticket"), Input->ReleaseInputMappingOverride(Temporary));
	TestTrue(TEXT("Existing owner remains registered"), Input->IsInputMappingHandleActive(Existing));
	TestFalse(TEXT("A released handle cannot be applied"), Input->IsInputMappingOverrideApplied(Temporary));
	auto* FirstPlayer = NewObject<ULocalPlayer>(GEngine);
	auto* SecondPlayer = NewObject<ULocalPlayer>(GEngine);
	auto* Presenter = NewObject<UEFPlayerPresentationSubsystem>(FirstPlayer);
	TestTrue(TEXT("High priority modal registered"), Input->ApplyInputMappingOverride(Presenter, {FEFInputMappingSpec::Make(Context, 100)}, Temporary));
	TestEqual(TEXT("Modal wins for its player"), Input->FindWinnerForPlayer(FirstPlayer), 1);
	TestEqual(TEXT("Changing the pawn's local player excludes the previous modal"), Input->FindWinnerForPlayer(SecondPlayer), 0);
	TestTrue(TEXT("The window still owns and can release its ticket"), Input->ReleaseInputMappingOverride(Temporary));
	TestEqual(TEXT("Original context wins again"), Input->FindWinnerForPlayer(FirstPlayer), 0);
	return Input->ReleaseInputMappingOverride(Existing);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFTransitionProfileTest, "UnrealExtendedFramework.LoadingScreen.ProfileValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFTransitionProfileTest::RunTest(const FString& Parameters)
{
	auto* Settings = GetMutableDefault<UEFLoadingScreenSettings>();
	TGuardValue<TArray<TSoftObjectPtr<UTexture2D>>> Images(Settings->BackgroundImages, TArray<TSoftObjectPtr<UTexture2D>>());
	TGuardValue<TSoftObjectPtr<UTexture2D>> Image(Settings->BackgroundImage, TSoftObjectPtr<UTexture2D>());
	TGuardValue<TSoftObjectPtr<UFont>> Font(Settings->LoadingTipFont, TSoftObjectPtr<UFont>());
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
