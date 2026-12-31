// Copyright Moon Punch Games. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimMontage.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Testing/EFTestHelpers.h"
#include "UnrealExtendedGameplay/Animation/Montage/EGAsyncAction_PlayMontage.h"
#include "UnrealExtendedGameplay/Systems/Minigames/Chess/Data/EGChessTableConfig.h"
#include "UnrealExtendedGameplay/Systems/Minigames/Chess/Data/EGChessTableStyle.h"
#include "UnrealExtendedGameplay/Systems/Minigames/Chess/Table/EGChessTableActor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGMontageAssetTest, "UnrealExtendedGameplay.Assets.MontageCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEGMontageAssetTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
	auto* World = Game.GetWorld();
	if (!TestTrue(TEXT("World and loader"), World && Loader)) return false;
	World->SetGameInstance(Game.Get());
	auto* Target = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Target"), Target)) return false;
	const auto Initial = Loader->GetAssetSnapshot();
	TStrongObjectPtr<UAnimMontage> Montage(NewObject<UAnimMontage>());
	for (const bool bCancel : {true, false})
	{
		auto* Proxy = UEGAsyncAction_PlayMontage::PlayMontageAndWaitForNotify(Target, nullptr);
		Proxy->PendingMontage = Montage.Get();
		// Take the cold path with a resident fixture to control delivery without a disk race.
		Proxy->RequestMontage();
		TestTrue(TEXT("Playback waits for delivery"), Proxy->LoadRequest.IsValid() && !Proxy->Montage);
		if (bCancel) Proxy->Cancel();
		Loader->PumpForTests();
		Proxy->Activate(); // Can't restart a cancelled or finished proxy.
		TestTrue(TEXT("Only an uncancelled request reaches playback on the meshless target"),
			Proxy->bFinished && !Proxy->LoadRequest.IsValid() && Proxy->Montage.Get() == (bCancel ? nullptr : Montage.Get()));
		const auto Final = Loader->GetAssetSnapshot();
		TestTrue(TEXT("No pending request or lease"), Final.PendingRequests == Initial.PendingRequests &&
			Final.ActiveLeases == Initial.ActiveLeases);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGChessAssetTest, "UnrealExtendedGameplay.Assets.ChessContentGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEGChessAssetTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
	auto* World = Game.GetWorld();
	if (!TestTrue(TEXT("World and loader"), World && Loader)) return false;
	World->SetGameInstance(Game.Get());
	auto* Table = World->SpawnActor<AEGChessTableActor>();
	auto* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestTrue(TEXT("Table and fixture"), Table && Mesh)) return false;
	Table->Config = NewObject<UEGChessTableConfig>();
	Table->Config->TableStyle = NewObject<UEGChessTableStyle>();
	Table->Config->TableStyle->BoardMesh = Mesh;
	const auto Initial = Loader->GetAssetSnapshot();
#if WITH_EDITOR
	FWorldContext* Context = GEngine->GetWorldContextFromWorld(World);
	if (!TestNotNull(TEXT("Game instance context"), Context)) return false;
	const auto PreviousWorldType = Context->WorldType;
	const bool bWasDedicated = Context->RunAsDedicated;
	Context->WorldType = EWorldType::PIE;
	Context->RunAsDedicated = true;
	Table->ResolveConfigLoads();
	TestTrue(TEXT("Dedicated table skips the visual group"), !Table->VisualContent.IsActive() &&
		Loader->GetAssetSnapshot().PendingRequests == Initial.PendingRequests);
	Context->RunAsDedicated = bWasDedicated;
	Context->WorldType = PreviousWorldType;
#endif
	Table->ResolveConfigLoads();
	TestTrue(TEXT("Pending before detachment"), Table->VisualContent.Request.IsValid());
	World->SetGameInstance(nullptr);
	Loader->PumpForTests();
	World->SetGameInstance(Game.Get());
	TestFalse(TEXT("An abandoned request cannot block a new visual group"), Table->VisualContent.IsActive());

	Table->ResolveConfigLoads();
	Table->RequestContent({FSoftObjectPath(Mesh)}, false);
	TestTrue(TEXT("Separate tickets even for the same path"), Table->VisualContent.Request.IsValid() &&
		Table->InteractionContent.Request.IsValid() && Table->VisualContent.Request != Table->InteractionContent.Request);
	Table->VisualContent.Cancel();
	Loader->PumpForTests();
	TestTrue(TEXT("Cancelled table visuals stay closed while interaction content survives"),
		!Table->IsVisualContentReady() && !Table->VisualContent.IsActive() && Table->InteractionContent.Lease.IsValid());
	Table->InteractionContent.Cancel();
	Table->ResolveConfigLoads();
	Table->RequestContent({FSoftObjectPath(Mesh)}, false);
	Table->InteractionContent.Cancel();
	Loader->PumpForTests();
	TestTrue(TEXT("A new visual request survives interaction cancellation"), Table->IsVisualContentReady() &&
		Table->VisualContent.Lease.IsValid() && !Table->InteractionContent.IsActive());
	Table->VisualContent.Cancel();
	const auto Final = Loader->GetAssetSnapshot();
	TestTrue(TEXT("Both groups retired"), Initial.PendingRequests == Final.PendingRequests &&
		Initial.ActiveLeases == Final.ActiveLeases && Initial.HeldPaths == Final.HeldPaths);
	return true;
}

#endif
