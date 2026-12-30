// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UnrealExtendedGameplay/Targeting/EGDynamicTargetingComponent.h"
#include "UnrealExtendedGameplay/Targeting/EGTargetingComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGTargetingRegressionTest,
	"UnrealExtendedGameplay.Targeting.SwitchAndRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGTargetingRegressionTest::RunTest(const FString& Parameters)
{
	using EGTargeting::ESelection;
	const FVector2D Reference(1250, 200);
	double Score = 0;
	TestFalse(TEXT("Left of the current marker is not a right candidate"),
		EGTargeting::ScoreCandidate(ESelection::Right, FVector2D(1200, 200), Reference, 1, Score));
	TestFalse(TEXT("Same horizontal position cannot switch left"),
		EGTargeting::ScoreCandidate(ESelection::Left, FVector2D(1250, 100), Reference, 1, Score));
	TestTrue(TEXT("Left candidates use the current marker as origin"),
		EGTargeting::ScoreCandidate(ESelection::Left, FVector2D(1200, 200), Reference, 1, Score));
	TestTrue(TEXT("Right candidates use the current marker as origin"),
		EGTargeting::ScoreCandidate(ESelection::Right, FVector2D(1260, 200), Reference, 9000, Score));
	TestEqual(TEXT("Switches use squared screen distance"), Score, 100.0);
	EGTargeting::ScoreCandidate(ESelection::Nearest, FVector2D(1260, 200), Reference, 9000, Score);
	TestEqual(TEXT("Initial acquisition still uses world distance"), Score, 9000.0);

	const auto Options = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false)
		.CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Options);
	if (!TestNotNull(TEXT("Targeting test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	ACharacter* Pawn = World->SpawnActor<ACharacter>();
	AActor* Target = World->SpawnActor<AActor>();
	APlayerController* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Pawn"), Pawn) || !TestNotNull(TEXT("Target"), Target) || !TestNotNull(TEXT("Player"), Player))
	{
		return false;
	}

	UEGTargetingTargetComponent* Marker = NewObject<UEGTargetingTargetComponent>(Target);
	Target->SetRootComponent(Marker);
	Target->AddInstanceComponent(Marker);
	Marker->RegisterComponent();
	UEGTargetingComponent* Manual = NewObject<UEGTargetingComponent>(Pawn);
	UEGDynamicTargetingComponent* Dynamic = NewObject<UEGDynamicTargetingComponent>(Pawn);
	Manual->OwnerPawn = Pawn;
	Dynamic->OwnerPawn = Pawn;
	Manual->TargetLockOn(Target);
	Dynamic->TargetLockOn(Target);
	TestFalse(TEXT("No lock before possession with default pitch adjustment"),
		Manual->GetIsTargetingEnabled() || Dynamic->GetIsTargetingEnabled());

	// This isolated world has no game mode to designate the local controller. In UE 5.8
	// possession alone leaves a controller with no net driver or local player non-local.
	// Keep the viewport absent to exercise the switch fallback below.
	Player->SetAsLocalPlayerController();
	Player->Possess(Pawn);
	TestTrue(TEXT("Fixture has a locally controlled pawn"), Pawn->GetController() == Player && Player->IsLocalController());
	Pawn->bUseControllerRotationYaw = false;
	Pawn->GetCharacterMovement()->bOrientRotationToMovement = true;
	Player->SetIgnoreLookInput(true);
	Manual->bShouldControlRotation = true;
	Manual->TargetLockOn(Target);
	TestTrue(TEXT("Possessed pawn can lock"), Manual->GetIsTargetingEnabled());
	TestTrue(TEXT("Rotation is controlled during a lock"),
		Pawn->bUseControllerRotationYaw && !Pawn->GetCharacterMovement()->bOrientRotationToMovement);
	Manual->TargetActorWithAxisInput(1.f);
	TestTrue(TEXT("No view or eligible replacement preserves the target"), Manual->GetLockedOnTargetActor() == Target);
	Manual->TargetLockOff();
	Manual->TargetLockOff();
	TestTrue(TEXT("An external look-input lock survives repeated releases"), Player->IsLookInputIgnored());
	TestTrue(TEXT("Pawn rotation settings are restored"),
		!Pawn->bUseControllerRotationYaw && Pawn->GetCharacterMovement()->bOrientRotationToMovement);
	Player->SetIgnoreLookInput(false);
	TestFalse(TEXT("No remaining targeting input lock"), Player->IsLookInputIgnored());

	Dynamic->TargetLockOn(Target);
	TestTrue(TEXT("Dynamic lock acquires input"), Player->IsLookInputIgnored());
	Player->UnPossess();
	Dynamic->HandleOwnerControllerChanged(Pawn, Player, nullptr);
	TestFalse(TEXT("Controller change releases the original controller"), Player->IsLookInputIgnored());
	TestFalse(TEXT("Controller change clears the target"), Dynamic->GetIsTargetingEnabled());

	TestTrue(TEXT("Axis crossing requests a switch"), Manual->ShouldSwitchTargetActor(1.f));
	TestFalse(TEXT("Held input does not skip through multiple targets"), Manual->ShouldSwitchTargetActor(1.f));
	TestFalse(TEXT("Neutral rearms without switching"), Manual->ShouldSwitchTargetActor(0.f));
	TestTrue(TEXT("Subsequent crossing works"), Manual->ShouldSwitchTargetActor(1.f));
	Manual->ShouldSwitchTargetActor(0.f);
	Manual->bEnableStickyTarget = true;
	Manual->StickyRotationThreshold = 2.f;
	TestFalse(TEXT("Sticky mode accumulates input"), Manual->ShouldSwitchTargetActor(-1.f));
	TestTrue(TEXT("Sticky mode switches at the threshold"), Manual->ShouldSwitchTargetActor(-1.f));
	return true;
}

#endif
