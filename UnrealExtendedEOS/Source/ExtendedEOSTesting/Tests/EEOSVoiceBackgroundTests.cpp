// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Voice/EEOSVoiceChatComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSVoiceBackgroundTest,
	"UnrealExtendedEOS.Voice.Background",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSVoiceBackgroundTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("EEOSVoiceBackgroundTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());

	// The local player's own voice point.
	APlayerController* Player = World->SpawnActor<APlayerController>();
	UEEOSVoiceChatComponent* Voice = NewObject<UEEOSVoiceChatComponent>(Player);
	Voice->ActivateVoice();
	Voice->SetInputMode(EEOSVoiceInputMode::PushToToggle);

	TestFalse(TEXT("Another window silences the player unless the game wants it otherwise"), Voice->bTransmitInBackground);
	Voice->PushToTalkPressed();
	TestTrue(TEXT("The toggle opens"), Voice->IsPushToTalkHeld());
	Voice->HandleAppFocusChanged(false);
	TestFalse(TEXT("Another window closes the toggle"), Voice->IsPushToTalkHeld());
	Voice->PushToTalkPressed();
	TestFalse(TEXT("A key pressed in another window does not open it"), Voice->IsPushToTalkHeld());
	Voice->HandleAppFocusChanged(true);
	TestFalse(TEXT("Coming back does not open it either"), Voice->IsPushToTalkHeld());

	Voice->SetTransmitInBackground(true);
	Voice->PushToTalkPressed();
	Voice->HandleAppFocusChanged(false);
	TestTrue(TEXT("With Transmit In Background, an open toggle stays open"), Voice->IsPushToTalkHeld());
	Voice->SetTransmitInBackground(false);
	TestFalse(TEXT("Turned off from the other window, it closes at once"), Voice->IsPushToTalkHeld());
	Voice->HandleAppFocusChanged(true);

	Voice->SetTransmitInBackground(true);
	Voice->SetInputMode(EEOSVoiceInputMode::PushToTalk);
	Voice->PushToTalkPressed();
	TestTrue(TEXT("The held key opens the microphone"), Voice->IsPushToTalkHeld());
	Voice->HandleAppFocusChanged(false);
	TestFalse(TEXT("A held key counts as released in another window"), Voice->IsPushToTalkHeld());

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
