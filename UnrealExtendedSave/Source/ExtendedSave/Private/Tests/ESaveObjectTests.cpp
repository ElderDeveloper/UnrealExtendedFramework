// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Check/ESaveCheckTypes.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "ESaveTestFixture.h"
#include "ESaveTestTypes.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveObjectsTest, "UnrealExtendedSave.SaveObjects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveObjectsTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		TStrongObjectPtr<UESaveTestObject> Marked;
		FString Slot;
		TOptional<FEFResult> Save;
		TOptional<FEFResult> Load;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<ESaveTest::FScopedSettings>();
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Slot = ESaveTest::MakeSlotName();

	UESaveSubsystem* Save = State->Game->GetSubsystem<UESaveSubsystem>();
	UESaveTestProgress* Progress = Save ? Save->GetSaveObject<UESaveTestProgress>() : nullptr;
	if (!TestNotNull(TEXT("there is always a save object"), Progress))
	{
		return false;
	}
	TestTrue(TEXT("and always the same one"), Save->GetSaveObject<UESaveTestProgress>() == Progress);
	TestEqual(TEXT("with the defaults of its class"), Progress->Money, 10);
	Progress->Money = 0;
	Progress->Bag.Add(NewObject<UESaveTestItem>(Progress));
	Progress->Bag[0]->Item = TEXT("Rope");
	State->Marked.Reset(NewObject<UESaveTestObject>());
	State->Marked->Score = 42;
	Save->RegisterSaveable(State->Marked.Get());
	Save->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Save = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save"), [State]() { return State->Save.IsSet() && !State->Game->GetSubsystem<UESaveSubsystem>()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the slot is saved"), State->Save->IsSuccess());

		// The game starts again, and the player goes on.
		State->Game.Reset();
		State->Game = MakeShared<EFTest::FScopedGameInstance>();
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		State->Marked.Reset(NewObject<UESaveTestObject>());
		LatentSave->RegisterSaveable(State->Marked.Get());
		TestEqual(TEXT("before a load it is a new game"), LatentSave->GetSaveObject<UESaveTestProgress>()->Money, 10);
		TestTrue(TEXT("and the player still has the profile"), LatentSave->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Contains(TEXT("Hat")));
		LatentSave->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Scarf"));
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::DataOnly, [State](const FEFResult& Result, bool) { State->Load = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Load.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		UESaveTestProgress* Loaded = LatentSave->GetSaveObject<UESaveTestProgress>();
		TestTrue(TEXT("the slot loads"), State->Load->IsSuccess());
		TestEqual(TEXT("a marked object shares the slot with the save object"), State->Marked->Score, 42);
		TestEqual(TEXT("a value that is 0 is saved like any other"), Loaded->Money, 0);
		TestTrue(TEXT("an object that lives in it comes back"), Loaded->Bag.Num() == 1 && Loaded->Bag[0] && Loaded->Bag[0]->Item == TEXT("Rope") && Loaded->Bag[0]->GetOuter() == Loaded);
		TestTrue(TEXT("the object is told each time it gets values"), Loaded->AfterLoadCalls == 2);
		TestEqual(TEXT("an old slot takes nothing from the profile"), LatentSave->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Num(), 2);

		LatentSave->StartNewGame();
		TestTrue(TEXT("a new game keeps the object"), LatentSave->GetSaveObject<UESaveTestProgress>() == Loaded);
		TestTrue(TEXT("and gives it the defaults"), Loaded->Money == 10 && Loaded->Bag.Num() == 0);

		// What the game saved with Unreal's own functions before it had this plugin.
		UESaveTestProgress* Old = NewObject<UESaveTestProgress>();
		Old->Money = 77;
		TestTrue(TEXT("an older save is taken over"), LatentSave->AdoptSaveObject(Old) == Loaded && Loaded->Money == 77);
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveUnsavedMarksTest, "UnrealExtendedSave.UnsavedMarks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveUnsavedMarksTest::RunTest(const FString& Parameters)
{
	const ESaveTest::FScopedSettings Settings;
	TGuardValue<bool> ReportMarks(GetMutableDefault<UESaveSettings>()->bReportUnsavedMarks, true);
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("test world"), World) || !TestNotNull(TEXT("save subsystem"), Save)
		|| !TestNotNull(TEXT("actor with marks but no Saveable component"), World->SpawnActor<AESaveCheckActor>()))
	{
		return false;
	}

	AddExpectedMessage(TEXT("ESaveCheckActor is not saved, although ESaveCheckActor.Health is marked SaveGame"),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Save->CaptureWorldState();
	Save->CaptureWorldState(); // A second capture must not repeat the same warning.
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveWaysToSaveTest, "UnrealExtendedSave.RequestNowBlockedAndClosing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveWaysToSaveTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		TOptional<FEFResult> Blocked;
		int64 SequenceBefore = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<ESaveTest::FScopedSettings>();
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Slot = ESaveTest::MakeSlotName();

	UESaveSubsystem* Save = State->Game->GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save))
	{
		return false;
	}
	ESaveTest::Step(Save) = TEXT("now");
	TestTrue(TEXT("Save Now succeeds"), Save->SaveNow(State->Slot).IsSuccess());
	TestTrue(TEXT("and the file is there when it returns"), UGameplayStatics::DoesSaveGameExist(ESaveTest::GetFileName(State->Slot, 0), GetDefault<UESaveSettings>()->UserIndex));
	const UESaveGameData* Peeked = Save->PeekSlot(State->Slot);
	TestTrue(TEXT("a save can be read as text"), Peeked && Peeked->Describe().Contains(TEXT("Step = \"now\"")));

	Save->SetSavingBlocked(TEXT("Fight"), true);
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Blocked = Result; });
	State->SequenceBefore = Save->GetActiveData()->Info.SaveSequence;
	for (int32 Request = 0; Request < 5; ++Request)
	{
		Save->RequestSave(0.1f);
	}

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the answer to a save while saving is blocked"), [State]() { return State->Blocked.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("it says that saving is blocked"), State->Blocked->HasCode(ESaveResultCodes::Blocked));
		TestEqual(TEXT("and nothing is saved"), LatentSave->GetActiveData()->Info.SaveSequence, State->SequenceBefore);
		LatentSave->SetSavingBlocked(TEXT("Fight"), false);
		ESaveTest::Step(LatentSave) = TEXT("soon");
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the requested save"), [State]()
	{
		const UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		return !LatentSave->IsBusy() && LatentSave->GetActiveData()->Info.SaveSequence > State->SequenceBefore;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestEqual(TEXT("five requests became one save"), LatentSave->GetActiveData()->Info.SaveSequence, State->SequenceBefore + 1);

		// The player closes the game in the middle of it all.
		ESaveTest::Step(LatentSave) = TEXT("closing");
		LatentSave->SaveSlot(State->Slot);
		LatentSave->SaveSlot(State->Slot + TEXT(" 2"));
		LatentSave->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
		State->Game.Reset();
		State->Game = MakeShared<EFTest::FScopedGameInstance>();

		LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		for (const FString& SlotName : { State->Slot, State->Slot + TEXT(" 2") })
		{
			const UESaveGameData* Saved = LatentSave->PeekSlot(SlotName);
			FString Step;
			TestTrue(TEXT("what was asked for is saved"), Saved && Saved->GetSavedVariable(UESaveGameData::GetSaveObjectId(UESaveTestProgress::StaticClass()), TEXT("Step"), Step) && Step == TEXT("closing"));
		}
		TestTrue(TEXT("and the profile without being asked"), LatentSave->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Contains(TEXT("Hat")));
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
