// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveTestFixture.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveWorldRestoreReentryTest, "UnrealExtendedSave.WorldRestoreReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveWorldRestoreReentryTest::RunTest(const FString& Parameters)
{
	const ESaveTest::FScopedSettings Settings;
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("the subsystem exists"), Save) || !TestNotNull(TEXT("the world exists"), World))
	{
		return false;
	}
	World->InitializeActorsForPlay(FURL());
	AESaveTestActor* Late = World->SpawnActor<AESaveTestActor>();
	AESaveTestActor* Level = World->SpawnActor<AESaveTestActor>();
	if (!TestNotNull(TEXT("the late actor exists"), Late) || !TestNotNull(TEXT("the level actor exists"), Level))
	{
		return false;
	}

	Late->Health = 73;
	Level->Health = 61;
	Save->CaptureWorldState();
	UESaveGameData* Original = Save->GetActiveData();
	Late->Health = 0;
	Level->Health = 0;
	Late->Saveable->OnLoaded.AddDynamic(Save, &UESaveSubsystem::StartNewGame);
	Level->Saveable->OnLoaded.AddDynamic(Save, &UESaveSubsystem::StartNewGame);
	AddExpectedMessage(TEXT("StartNewGame cannot reset the game during capture, restore or another reset"),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);

	// Neither call runs under LoadSlot's own restore guard.
	Save->ApplyToComponent(Late->Saveable);
	TestEqual(TEXT("the late component restored"), Late->Health, 73);
	TestTrue(TEXT("the late component callback kept the active game"), Save->GetActiveData() == Original);
	Save->HandleWorldBeginPlay(*World);
	TestEqual(TEXT("the rest of the level restored"), Level->Health, 61);
	TestTrue(TEXT("the level callback kept the active game"), Save->GetActiveData() == Original);

	Save->StartNewGame();
	TestTrue(TEXT("the guard ends after restoration"), Save->GetActiveData() != Original);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
