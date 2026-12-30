// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "InputMappingContext.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"
#include "UnrealExtendedGameplay/Systems/Minigames/Chess/Player/EGChessPlayerComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGChessInputLifetimeTest,
	"UnrealExtendedGameplay.Chess.InputLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGChessInputLifetimeTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;
	World->SetGameInstance(Game.Get());
	auto* Controller = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Controller"), Controller)) return false;
	auto* Chess = NewObject<UEGChessPlayerComponent>(Controller);
	Chess->RegisterComponent();
	auto* OriginalInput = NewObject<UEnhancedInputComponent>(Controller);
	Controller->InputComponent = OriginalInput;
	Chess->BindInput();
	TestTrue(TEXT("Board actions bound"), OriginalInput->GetActionEventBindings().Num() > 0);
	Controller->InputComponent = NewObject<UEnhancedInputComponent>(Controller);

	// Destruction won the race with replication. Both table pointers now resolve to null.
	Chess->bInBoardMode = true;
	Controller->SetIgnoreMoveInput(true);
	Controller->SetIgnoreLookInput(true);
	Chess->OnRep_ActiveTable();
	TestFalse(TEXT("Exited even when both table pointers are null"), Chess->bInBoardMode);
	TestFalse(TEXT("Movement restored"), Controller->IsMoveInputIgnored());
	TestFalse(TEXT("Look restored"), Controller->IsLookInputIgnored());
	TestEqual(TEXT("Original input component unbound"), OriginalInput->GetActionEventBindings().Num(), 0);

	// In the opposite order, the later replication must not release another owner's input lock.
	Controller->SetIgnoreMoveInput(true);
	Controller->SetIgnoreMoveInput(true);
	Controller->SetIgnoreLookInput(true);
	Chess->bInBoardMode = true;
	Chess->HandleTableEndPlay(nullptr, EEndPlayReason::RemovedFromWorld);
	Chess->OnRep_ActiveTable();
	TestTrue(TEXT("Existing movement lock preserved"), Controller->IsMoveInputIgnored());
	TestFalse(TEXT("Look restored on EndPlay"), Controller->IsLookInputIgnored());
	Controller->SetIgnoreMoveInput(false);
	TestFalse(TEXT("Board lock removed exactly once"), Controller->IsMoveInputIgnored());

	// Use an isolated player, never the editor's live mappings. Placement shares this ownership code.
	auto* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPlayer->SwitchController(Controller);
	Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(Controller);
	auto* Input = NewObject<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer);
	auto* Project = NewObject<UInputMappingContext>();
	auto* Temporary = NewObject<UInputMappingContext>();
	Input->AddMappingContext(Project, 1);
	Chess->BoardMapping.AddIfMissing(Input, Project, 100);
	Chess->BoardMapping.Remove();
	TestTrue(TEXT("Pre-existing project context retained"), Input->HasMappingContext(Project));
	Chess->BoardMapping.AddIfMissing(Input, Temporary, 100);
	TestTrue(TEXT("Temporary mapping added"), Input->HasMappingContext(Temporary));
	Chess->BoardMapping.Remove();
	TestFalse(TEXT("Only the added mapping removed"), Input->HasMappingContext(Temporary));
	TestTrue(TEXT("Project context still active"), Input->HasMappingContext(Project));
	Input->RemoveMappingContext(Project);
	// SwitchController always assigns the incoming controller. Unlink the test pair directly.
	Controller->Player = nullptr;
	LocalPlayer->PlayerController = nullptr;
	return true;
}

#endif
