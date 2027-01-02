// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveFile.h"
#include "ESaveGameData.h"
#include "ESaveValueArchive.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "ESaveTestFixture.h"
#include "ESaveTestTypes.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Messages/EFMessageSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveValueArchiveTest, "UnrealExtendedSave.PackagedText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveValueArchiveTest::RunTest(const FString& Parameters)
{
	const auto NoReferences = [](UObject*&) {};
	const FText Pattern = NSLOCTEXT("ESaveTests", "Coins", "{0} coins");
	FText Original = FText::Format(Pattern, FText::AsNumber(27));
	TArray<uint8> Bytes;
	{
		FMemoryWriter Memory(Bytes, true);
		FESaveValueArchive Writer(Memory, NoReferences);
		TestTrue(TEXT("Editor and packaged writers filter the same fields"), Writer.IsFilterEditorOnly());
		static_cast<FArchive&>(Writer) << Original;
	}
	FESaveBuild Build = FESaveBuild::GetCurrent();
	for (const FESaveBuild* Saved : { static_cast<const FESaveBuild*>(nullptr), static_cast<const FESaveBuild*>(&Build) })
	{
		FMemoryReader Memory(Bytes, true);
		FESaveValueArchive Reader(FESaveBuild::Prepare(Memory, Saved), NoReferences);
		if (!TestTrue(TEXT("Current and recorded builds filter editor data"), Reader.IsFilterEditorOnly())) return false;
		FText Loaded;
		static_cast<FArchive&>(Reader) << Loaded;
		TestTrue(TEXT("Formatted text consumes exactly its field"), !Reader.IsError() && Reader.AtEnd());
		TestEqual(TEXT("Formatted value"), Loaded.ToString(), Original.ToString());
	}
	// Recreate an earlier build descriptor. Its own native layout must be retained.
	Build.Versions.Pop();
	FMemoryReader Legacy(Bytes, true);
	TestFalse(TEXT("Earlier build has no editor filter"), FESaveBuild::Prepare(Legacy, &Build).IsFilterEditorOnly());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveRoundTripTest, "UnrealExtendedSave.RoundTripAndBackup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveRoundTripTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		TWeakObjectPtr<AESaveTestActor> Actor;
		TWeakObjectPtr<AESaveTestActor> LateActor;
		TStrongObjectPtr<UESaveTestObject> Object;
		FEFMessageListenerHandle SavedListener;
		int32 SavedMessages = 0;
		TOptional<FEFResult> FirstSave;
		TOptional<FEFResult> Load;
		bool bLoadUsedBackup = true;
		TOptional<FEFResult> SecondSave;
		TOptional<FEFResult> BackupLoad;
		bool bBackupLoadUsedBackup = false;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<ESaveTest::FScopedSettings>();
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Slot = ESaveTest::MakeSlotName();

	UESaveSubsystem* Save = State->Game->GetSubsystem<UESaveSubsystem>();
	UEFMessageSubsystem* Messages = State->Game->GetSubsystem<UEFMessageSubsystem>();
	UWorld* World = State->Game->GetWorld();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save) || !TestNotNull(TEXT("the test world exists"), World) || !TestNotNull(TEXT("messages exist"), Messages))
	{
		return false;
	}

	// InitializeStandalone creates a world before its network actors are initialized.
	// Until that pass IsNetStartupActor treats a new spawn as part of the map.
	World->InitializeActorsForPlay(FURL());
	AESaveTestActor* Actor = World->SpawnActor<AESaveTestActor>();
	if (!TestNotNull(TEXT("the test actor spawns"), Actor))
	{
		return false;
	}
	State->Actor = Actor;
	Actor->Health = 42;
	Actor->Title = TEXT("Knight");
	Actor->Waypoint = FVector(1, 2, 3);
	Actor->Counter->Count = 5;
	Actor->SetActorLocation(FVector(100, 0, 0));
	TestFalse(TEXT("a spawned actor is not placed"), Actor->Saveable->IsPlacedInLevel());

	State->Object.Reset(NewObject<UESaveTestObject>());
	State->Object->Score = 7;
	State->Object->Unlocked = { TEXT("a"), TEXT("b") };
	Save->RegisterSaveable(State->Object.Get());
	ESaveTest::Step(Save) = TEXT("Chapter 3");

	State->SavedListener = Messages->RegisterListener<FESaveMessage>(ESaveMessages::Saved.GetTag(), [State](FGameplayTag, const FESaveMessage& Message)
	{
		if (Message.SlotName == State->Slot && Message.bSuccess)
		{
			++State->SavedMessages;
		}
	});

	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->FirstSave = Result; }, TEXT("Chapter 3"));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first save"), [State]() { return State->FirstSave.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the slot is saved"), State->FirstSave->IsSuccess());
		TestEqual(TEXT("Saved was announced on the message bus"), State->SavedMessages, 1);
		TestTrue(TEXT("the saveable object was told before saving"), State->Object->BeforeSaveCalls >= 1);
		TestTrue(TEXT("the slot exists"), LatentSave->DoesSlotExist(State->Slot));

		const TArray<FESaveSlotInfo> Slots = LatentSave->GetSlots();
		const FESaveSlotInfo* Info = Slots.FindByPredicate([State](const FESaveSlotInfo& Candidate) { return Candidate.SlotName == State->Slot; });
		if (TestNotNull(TEXT("the slot is listed"), Info))
		{
			TestEqual(TEXT("with its display name"), Info->DisplayName, FString(TEXT("Chapter 3")));
			TestEqual(TEXT("and the schema version"), Info->SchemaVersion, 1);
			TestTrue(TEXT("and a save time"), Info->SaveTimeUtc.GetTicks() > 0);
		}

		// Change everything, and spawn an actor the save does not know about.
		AESaveTestActor* LiveActor = State->Actor.Get();
		LiveActor->Health = 1;
		LiveActor->Title.Reset();
		LiveActor->Waypoint = FVector::ZeroVector;
		LiveActor->NotSaved = 99;
		LiveActor->Counter->Count = 0;
		LiveActor->SetActorLocation(FVector::ZeroVector);
		State->Object->Score = 0;
		State->Object->Unlocked.Reset();
		ESaveTest::Step(LatentSave).Reset();
		State->LateActor = State->Game->GetWorld()->SpawnActor<AESaveTestActor>();

		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool bBackup)
		{
			State->Load = Result;
			State->bLoadUsedBackup = bBackup;
		});
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Load.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the slot loads"), State->Load->IsSuccess());
		TestFalse(TEXT("from its newest copy"), State->bLoadUsedBackup);

		AESaveTestActor* LiveActor = State->Actor.Get();
		if (TestNotNull(TEXT("the saved actor still exists"), LiveActor))
		{
			TestEqual(TEXT("an int property is restored"), LiveActor->Health, 42);
			TestEqual(TEXT("a string property is restored"), LiveActor->Title, FString(TEXT("Knight")));
			TestTrue(TEXT("a struct property is restored"), LiveActor->Waypoint.Equals(FVector(1, 2, 3)));
			TestEqual(TEXT("a property not marked SaveGame keeps its value"), LiveActor->NotSaved, 99);
			TestEqual(TEXT("a component's SaveGame property is restored"), LiveActor->Counter->Count, 5);
			TestTrue(TEXT("the transform is restored"), LiveActor->GetActorLocation().Equals(FVector(100, 0, 0)));
		}
		TestEqual(TEXT("the object's score is restored"), State->Object->Score, 7);
		TestEqual(TEXT("the object's array is restored"), State->Object->Unlocked.Num(), 2);
		TestTrue(TEXT("the object was told after loading"), State->Object->AfterLoadCalls >= 1);

		TestEqual(TEXT("the save object is restored"), ESaveTest::Step(LatentSave), FString(TEXT("Chapter 3")));
		TestTrue(TEXT("an actor spawned after the save is removed"), !State->LateActor.IsValid() || State->LateActor->IsActorBeingDestroyed());

		// Save again (to the other copy), then damage that newer copy.
		State->Actor->Health = 55;
		LatentSave->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->SecondSave = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the second save"), [State]() { return State->SecondSave.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		const int32 UserIndex = GetDefault<UESaveSettings>()->UserIndex;
		TestTrue(TEXT("the second save succeeds"), State->SecondSave->IsSuccess());
		TestTrue(TEXT("both copies exist"), UGameplayStatics::DoesSaveGameExist(ESaveTest::GetFileName(State->Slot, 0), UserIndex)
			&& UGameplayStatics::DoesSaveGameExist(ESaveTest::GetFileName(State->Slot, 1), UserIndex));

		// Not a save game at all. The engine's reader must not even see it: it would take the first bytes
		// for the length of a name.
		TArray<uint8> Garbage;
		for (int32 Index = 0; Index < 1024; ++Index)
		{
			Garbage.Add(static_cast<uint8>(Index * 37 + 11));
		}
		TestTrue(TEXT("the newer copy is overwritten with something unreadable"), UGameplayStatics::SaveDataToSlot(Garbage, ESaveTest::GetFileName(State->Slot, 1), UserIndex));

		AddExpectedMessage(TEXT("could not be read"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0, false);
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool bBackup)
		{
			State->BackupLoad = Result;
			State->bBackupLoadUsedBackup = bBackup;
		});
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load from backup"), [State]() { return State->BackupLoad.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("a damaged newest copy still loads"), State->BackupLoad->IsSuccess());
		TestTrue(TEXT("from the backup"), State->bBackupLoadUsedBackup);
		TestEqual(TEXT("with the state of the previous save"), State->Actor.IsValid() ? State->Actor->Health : -1, 42);

		TestTrue(TEXT("the slot is deleted"), LatentSave->DeleteSlot(State->Slot));
		TestFalse(TEXT("and is gone"), LatentSave->DoesSlotExist(State->Slot));
		TestFalse(TEXT("and no longer listed"), LatentSave->GetSlots().ContainsByPredicate([State](const FESaveSlotInfo& Info) { return Info.SlotName == State->Slot; }));

		State->SavedListener.Unregister();
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveMigrationTest, "UnrealExtendedSave.Migration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveMigrationTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		TStrongObjectPtr<UESaveTestObject> Object;
		FString Slot;
		TOptional<FEFResult> OldSave;
		TOptional<FEFResult> AmbiguousLoad;
		TOptional<FEFResult> MigratedLoad;
		TOptional<FEFResult> NewSave;
		TOptional<FEFResult> TooNewLoad;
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

	// A save from "version 1" of the game, where the object's score was called OldScore.
	FESaveRecord Record;
	Record.Id = TEXT("ESaveTestObject");
	Save->GetActiveData()->Records.Add(Record.Id, Record);
	Save->GetActiveData()->SetSavedVariable(Record.Id, TEXT("OldScore"), TEXT("9"));
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->OldSave = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the version 1 save"), [State]() { return State->OldSave.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the version 1 save is written"), State->OldSave->IsSuccess());

		UESaveSettings* Settings = GetMutableDefault<UESaveSettings>();
		Settings->CurrentSchemaVersion = 2;
		const TSoftClassPtr<UESaveMigration> Step(UESaveTestMigration::StaticClass());
		Settings->Migrations = { Step, Step };
		AddExpectedMessage(TEXT("multiple save migrations"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		State->Game->GetSubsystem<UESaveSubsystem>()->LoadSlot(State->Slot, EESaveLoadMode::DataOnly,
			[State](const FEFResult& Result, bool) { State->AmbiguousLoad = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the ambiguous migration"), [State]() { return State->AmbiguousLoad.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("ambiguous steps stop the load"), State->AmbiguousLoad.IsSet() && State->AmbiguousLoad->HasCode(ESaveResultCodes::MigrationFailed));
		TestEqual(TEXT("the current game is unchanged"), State->Game->GetSubsystem<UESaveSubsystem>()->GetActiveData()->Info.SchemaVersion, 1);

		// "Version 2" of the game ships one migration for the rename.
		GetMutableDefault<UESaveSettings>()->Migrations = { TSoftClassPtr<UESaveMigration>(UESaveTestMigration::StaticClass()) };

		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		LatentSave->StartNewGame();
		State->Object.Reset(NewObject<UESaveTestObject>());
		LatentSave->RegisterSaveable(State->Object.Get());
		LatentSave->SetNextSaveThumbnail({ 1, 2, 3 });
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->MigratedLoad = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the migrated load"), [State]() { return State->MigratedLoad.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the old save loads"), State->MigratedLoad->IsSuccess());
		TestEqual(TEXT("the renamed property keeps its value"), State->Object->Score, 9);
		TestEqual(TEXT("the migration ran"), LatentSave->GetActiveData()->Info.Extra.FindRef(TEXT("Migrated")), FString(TEXT("yes")));
		TestEqual(TEXT("the loaded save is at the current version"), LatentSave->GetActiveData()->Info.SchemaVersion, 2);

		// Save at version 2, then pretend to be an older build that only knows version 1.
		LatentSave->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->NewSave = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the version 2 save"), [State]() { return State->NewSave.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("a pending thumbnail from before the load was discarded"),
			State->Game->GetSubsystem<UESaveSubsystem>()->GetActiveData()->Info.Thumbnail.IsEmpty());
		GetMutableDefault<UESaveSettings>()->CurrentSchemaVersion = 1;
		AddExpectedMessage(TEXT("schema version"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		State->Game->GetSubsystem<UESaveSubsystem>()->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->TooNewLoad = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the too-new load"), [State]() { return State->TooNewLoad.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("a save from a newer build is refused"), State->TooNewLoad->HasCode(ESaveResultCodes::NewerVersion));
		State->Game->GetSubsystem<UESaveSubsystem>()->DeleteSlot(State->Slot);
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveNewerFormatTest, "UnrealExtendedSave.NewerFormatIsLeftAlone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveNewerFormatTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TArray<uint8> ReadFile(int32 Copy) const
		{
			TArray<uint8> Bytes;
			UGameplayStatics::LoadDataFromSlot(Bytes, ESaveTest::GetFileName(Slot, Copy), GetDefault<UESaveSettings>()->UserIndex);
			return Bytes;
		}

		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		TArray<uint8> OlderFile;
		TArray<uint8> NewerFile;
		TOptional<FEFResult> FirstSave;
		TOptional<FEFResult> Load;
		TOptional<FEFResult> Overwrite;
		TOptional<FEFResult> SaveAfterDelete;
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
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->FirstSave = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first save"), [State]() { return State->FirstSave.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the slot is saved"), State->FirstSave->IsSuccess());
		State->OlderFile = State->ReadFile(0);

		// A newer version of the game saves the slot, in a format this build knows nothing about.
		for (int32 Index = 0; Index < 2000; ++Index)
		{
			State->NewerFile.Add(static_cast<uint8>(Index * 31 + 7));
		}
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot + 1;
		Seal.Sequence = 100;
		Seal.Revision = FGuid::NewGuid();
		Seal.TimeUtc = FDateTime::UtcNow();
		ESaveFile::Seal(State->NewerFile, Seal);
		TestTrue(TEXT("the newer file is written"), UGameplayStatics::SaveDataToSlot(State->NewerFile, ESaveTest::GetFileName(State->Slot, 1), GetDefault<UESaveSettings>()->UserIndex));

		AddExpectedMessage(TEXT("file format"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
		UESaveSubsystem* Current = State->Game->GetSubsystem<UESaveSubsystem>();
		TestNull(TEXT("a debug read cannot silently substitute the old backup"), Current->PeekSlot(State->Slot));
		TestTrue(TEXT("a save before the first load discovers the newer format"), Current->SaveNow(State->Slot).HasCode(ESaveResultCodes::NewerVersion));
		TestTrue(TEXT("the unlisted newer file is unchanged"), State->ReadFile(1) == State->NewerFile);
		State->Game->GetSubsystem<UESaveSubsystem>()->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Load = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Load.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the load is refused, not answered with the older copy"), State->Load->HasCode(ESaveResultCodes::NewerVersion));
		const TArray<FESaveSlotInfo> Slots = LatentSave->GetSlots();
		const FESaveSlotInfo* Info = Slots.FindByPredicate([State](const FESaveSlotInfo& Candidate) { return Candidate.SlotName == State->Slot; });
		TestTrue(TEXT("a load menu can tell why"), Info && UESaveSubsystem::IsFromNewerVersion(*Info));
		LatentSave->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Overwrite = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save over it"), [State]() { return State->Overwrite.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("nothing is saved over it"), State->Overwrite->HasCode(ESaveResultCodes::NewerVersion));
		TestTrue(TEXT("both files stay untouched"), State->ReadFile(0) == State->OlderFile && State->ReadFile(1) == State->NewerFile);
		TestTrue(TEXT("the player can delete the slot"), LatentSave->DeleteSlot(State->Slot));
		LatentSave->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->SaveAfterDelete = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save after the delete"), [State]() { return State->SaveAfterDelete.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("and use it again"), State->SaveAfterDelete->IsSuccess());
		State->Game->GetSubsystem<UESaveSubsystem>()->DeleteSlot(State->Slot);
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSlotNameTest, "UnrealExtendedSave.SlotNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSlotNameTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("letters, digits, spaces, - and _ are fine"), UESaveSubsystem::IsValidSlotName(TEXT("Slot 1_a-b")));
	TestFalse(TEXT("empty is refused"), UESaveSubsystem::IsValidSlotName(FString()));
	TestFalse(TEXT("folders are refused"), UESaveSubsystem::IsValidSlotName(TEXT("../Other")));
	TestFalse(TEXT("a double underscore is reserved for backups"), UESaveSubsystem::IsValidSlotName(TEXT("Slot__backup")));
	TestFalse(TEXT("and for a Steam user's files"), UESaveSubsystem::IsValidSlotName(TEXT("Steam76561198000000001__Slot")));
	TestFalse(TEXT("surrounding spaces are refused"), UESaveSubsystem::IsValidSlotName(TEXT(" Slot")));
	TestFalse(TEXT("names over 64 characters are refused"), UESaveSubsystem::IsValidSlotName(FString::ChrN(65, TEXT('a'))));
	TestEqual(TEXT("copy 0 is the slot name"), UESaveSubsystem::GetCopyFileName(TEXT("Slot"), 0), FString(TEXT("Slot")));
	TestEqual(TEXT("copy 1 is the backup"), UESaveSubsystem::GetCopyFileName(TEXT("Slot"), 1), FString(TEXT("Slot__backup")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSealTest, "UnrealExtendedSave.Seal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSealTest::RunTest(const FString& Parameters)
{
	TArray<uint8> Data;
	for (int32 Index = 0; Index < 5000; ++Index)
	{
		Data.Add(static_cast<uint8>(Index * 7));
	}

	FESaveSeal Written;
	Written.Sequence = 42;
	Written.Revision = FGuid::NewGuid();
	Written.TimeUtc = FDateTime(2026, 1, 2);
	TArray<uint8> Sealed = Data;
	ESaveFile::Seal(Sealed, Written);

	FESaveSeal Read;
	TestTrue(TEXT("a sealed file is intact"), ESaveFile::Check(Sealed, Read));
	TestTrue(TEXT("and gives back its seal"), Read.Sequence == Written.Sequence && Read.Revision == Written.Revision && Read.TimeUtc == Written.TimeUtc && !Read.bDeleted);
	TestTrue(TEXT("the engine's data stays in front of it"), Sealed.Num() > Data.Num() && FMemory::Memcmp(Sealed.GetData(), Data.GetData(), Data.Num()) == 0);
	TestFalse(TEXT("a file without a seal is not"), ESaveFile::Check(Data, Read));

	int32 Unnoticed = 0;
	for (int32 Length = 0; Length < Sealed.Num(); ++Length)
	{
		const TArray<uint8> Cut(Sealed.GetData(), Length);
		Unnoticed += ESaveFile::Check(Cut, Read) ? 1 : 0;
	}
	TestEqual(TEXT("a file cut short is never intact"), Unnoticed, 0);

	Unnoticed = 0;
	for (int32 Index = 0; Index < Sealed.Num(); ++Index)
	{
		TArray<uint8> Changed = Sealed;
		Changed[Index] ^= 0x10;
		Unnoticed += ESaveFile::Check(Changed, Read) ? 1 : 0;
	}
	TestEqual(TEXT("nor is one with a changed byte"), Unnoticed, 0);

	const int32 SealedSize = Sealed.Num();
	Written.Sequence = 43;
	Written.Format = 7;
	ESaveFile::Seal(Sealed, Written);
	TestEqual(TEXT("a new seal replaces the old one"), Sealed.Num(), SealedSize);
	TestTrue(TEXT("and counts"), ESaveFile::Check(Sealed, Read) && Read.Sequence == 43);
	TestEqual(TEXT("a file says its format, also one from later on"), Read.Format, 7);

	const TArray<uint8> Mark = ESaveFile::MakeDeletedMark(Written.Revision);
	TestTrue(TEXT("a deleted slot's mark names the save that was deleted"), ESaveFile::Check(Mark, Read) && Read.bDeleted && Read.Revision == Written.Revision);
	TestTrue(TEXT("and is told from the file of something else"), ESaveFile::IsOurs(Mark) && !ESaveFile::IsOurs(Data));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveDamageTest, "UnrealExtendedSave.CutShortAndLostList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveDamageTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		TOptional<FEFResult> Saves;
		TOptional<FEFResult> Load;
		bool bUsedBackup = false;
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

	ESaveTest::Step(Save) = TEXT("1");
	Save->SaveSlot(State->Slot, [State](const FEFResult&)
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		ESaveTest::Step(LatentSave) = TEXT("2");
		LatentSave->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saves = Result; });
	});

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("two saves"), [State]() { return State->Saves.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("both saves succeed"), State->Saves->IsSuccess());

		// The game ends and loses its list of slots.
		State->Game.Reset();
		ESaveTest::DeleteFiles(ESaveTest::GetFileName(State->Settings->IndexSlot, 0));
		State->Game = MakeShared<EFTest::FScopedGameInstance>();

		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the slot is found again"), ESaveTest::IsListed(LatentSave, State->Slot));
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool bBackup)
		{
			State->Load = Result;
			State->bUsedBackup = bBackup;
		});
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Load.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("it loads"), State->Load->IsSuccess());
		TestEqual(TEXT("from the newer of its files"), ESaveTest::Step(LatentSave), FString(TEXT("2")));
		TestFalse(TEXT("which is not a backup"), State->bUsedBackup);

		// A crash in the middle of a write leaves the first part of a file.
		const int32 UserIndex = GetDefault<UESaveSettings>()->UserIndex;
		TArray<uint8> Bytes;
		TestTrue(TEXT("the newer file is read"), UGameplayStatics::LoadDataFromSlot(Bytes, ESaveTest::GetFileName(State->Slot, 1), UserIndex));
		Bytes.SetNum(Bytes.Num() * 2 / 3);
		TestTrue(TEXT("and cut short"), UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(State->Slot, 1), UserIndex));

		State->Load.Reset();
		AddExpectedMessage(TEXT("could not be read"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0, false);
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool bBackup)
		{
			State->Load = Result;
			State->bUsedBackup = bBackup;
		});
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load of a file cut short"), [State]() { return State->Load.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the slot still loads"), State->Load->IsSuccess());
		TestTrue(TEXT("from the backup"), State->bUsedBackup);
		TestEqual(TEXT("whole, not half of the newer save"), ESaveTest::Step(LatentSave), FString(TEXT("1")));
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveOldFormatTest, "UnrealExtendedSave.OldFormatIsRefused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveOldFormatTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		TOptional<FEFResult> Load;
		TOptional<FEFResult> Save;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<ESaveTest::FScopedSettings>();
	State->Slot = ESaveTest::MakeSlotName();

	// The plugin saved in another format while it was made.
	TArray<uint8> Bytes = { 1, 2, 3, 4, 5, 6, 7, 8 };
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::OldestSlot - 1;
	Seal.Sequence = 7;
	Seal.Revision = FGuid::NewGuid();
	Seal.TimeUtc = FDateTime::UtcNow();
	ESaveFile::Seal(Bytes, Seal);
	TestTrue(TEXT("the old slot is written"), UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(State->Slot, 0), GetDefault<UESaveSettings>()->UserIndex));

	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	UESaveSubsystem* Save = State->Game->GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save))
	{
		return false;
	}
	AddExpectedMessage(TEXT("no longer read"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Save->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Load = Result; });
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Save = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load and the save"), [State]() { return State->Load.IsSet() && State->Save.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the load says why it fails"), State->Load->HasCode(ESaveResultCodes::OldFormat));
		TestTrue(TEXT("a new save may take its place"), State->Save->IsSuccess());
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveGameChangeTest, "UnrealExtendedSave.NewGameSupersedesPendingWork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveGameChangeTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Old = ESaveTest::MakeSlotName();
		FString Other = ESaveTest::MakeSlotName();
		TOptional<FEFResult> Written;
		TOptional<FEFResult> Loaded;
		TOptional<FEFResult> Queued;
		int32 LoadAnswers = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save))
	{
		return false;
	}

	ESaveTest::Step(Save) = TEXT("old");
	Save->SaveSlot(State->Old, [State](const FEFResult& Result) { State->Written = Result; });
	Save->StartNewGame();
	ESaveTest::Step(Save) = TEXT("new");
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the old write"), [State]()
	{
		return State->Written.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the previous snapshot was written"), State->Written.IsSet() && State->Written->IsSuccess() && Current->DoesSlotExist(State->Old));
		TestTrue(TEXT("its completion did not select the old slot"), Current->GetActiveSlotName().IsEmpty());
		TestEqual(TEXT("new progress survived"), ESaveTest::Step(Current), FString(TEXT("new")));

		Current->LoadSlot(State->Old, EESaveLoadMode::DataOnly, [State](const FEFResult& Result, bool)
		{
			++State->LoadAnswers;
			State->Loaded = Result;
		});
		Current->SaveSlot(State->Other, [State](const FEFResult& Result) { State->Queued = Result; });
		Current->StartNewGame();
		ESaveTest::Step(Current) = TEXT("latest");
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("superseded work"), [State]()
	{
		return State->Loaded.IsSet() && State->Queued.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestEqual(TEXT("the interrupted load was answered once"), State->LoadAnswers, 1);
		TestTrue(TEXT("the load was cancelled"), State->Loaded.IsSet() && State->Loaded->IsCancelled());
		TestTrue(TEXT("its dependent save was cancelled"), State->Queued.IsSet() && State->Queued->IsCancelled());
		TestFalse(TEXT("nothing leaked into the other slot"), Current->DoesSlotExist(State->Other));
		TestEqual(TEXT("the latest game is still active"), ESaveTest::Step(Current), FString(TEXT("latest")));

		State->Written.Reset();
		Current->SaveSlot(State->Old, [State](const FEFResult& Result) { State->Written = Result; });
		TestTrue(TEXT("a newer synchronous save succeeds"), Current->SaveNow(State->Other).IsSuccess());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the earlier save"), [State]()
	{
		return State->Written.IsSet() && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestEqual(TEXT("the older callback did not reselect its slot"), Current->GetActiveSlotName(), State->Other);
		Current->DeleteSlot(State->Old);
		Current->DeleteSlot(State->Other);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveDelayedTargetTest, "UnrealExtendedSave.DelayedSaveTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveDelayedTargetTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	UESaveSettings* Config = GetMutableDefault<UESaveSettings>();
	const TGuardValue<bool> NoCloseSave(Config->bSaveWhenGameCloses, false);
	const TGuardValue<FString> ProfileName(Config->ProfileSlotName, ESaveTest::MakeSlotName());
	const FString Slot = ESaveTest::MakeSlotName();
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		if (!TestNotNull(TEXT("the save subsystem exists"), Save)) return false;
		TestTrue(TEXT("a manual slot is active"), Save->SaveNow(Slot).IsSuccess());
		ESaveTest::Step(Save) = TEXT("last change");
		Save->RequestSave(3600.f);
		Save->StartNewGame();
		const UESaveGameData* Old = Save->PeekSlot(Slot);
		FString Step;
		TestTrue(TEXT("the previous game got the delayed change"), Old &&
			Old->GetSavedVariable(UESaveGameData::GetSaveObjectId(UESaveTestProgress::StaticClass()), TEXT("Step"), Step) && Step == TEXT("last change"));
		TestTrue(TEXT("the new game has no slot"), Save->GetActiveSlotName().IsEmpty());
	}
	TestFalse(TEXT("closing did not redirect the request into autosave"),
		UGameplayStatics::DoesSaveGameExist(ESaveTest::GetFileName(Config->AutosaveSlotName, 0), Config->UserIndex));

	// Even the shutdown path must reject a reserved autosave name. A profile is itself a readable save.
	Config->AutosaveSlotName = Config->ProfileSlotName;
	const FName Unlock(*Slot);
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		if (!TestNotNull(TEXT("the save subsystem exists"), Save)) return false;
		Save->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(Unlock);
		TestTrue(TEXT("the profile is written"), Save->SaveProfileNow().IsSuccess());
		ESaveTest::Step(Save) = TEXT("must never reach the profile");
		Save->RequestSave(3600.f);
	}
	EFTest::FScopedGameInstance Reopened;
	UESaveSubsystem* Saved = Reopened.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the game reopens"), Saved)) return false;
	TestTrue(TEXT("the profile survived a reserved closing target"), Saved->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Contains(Unlock));
	Saved->DeleteSlot(Slot);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveNowAnswersWaitingTest, "UnrealExtendedSave.SaveNowAnswersWaiting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveNowAnswersWaitingTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FString Other = ESaveTest::MakeSlotName();
		FGuid Revision;
		int32 Answers = 0;
		bool bSucceeded = false;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save)) return false;

	TestTrue(TEXT("the slot is active"), Save->SaveNow(State->Slot).IsSuccess());
	Save->SaveSlot(State->Other);
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result)
	{
		++State->Answers;
		State->bSucceeded = Result.IsSuccess();
	}, TEXT("Chapter 3"));
	Save->RequestSave(3600.f);
	ESaveTest::Step(Save) = TEXT("checkpoint");
	TestTrue(TEXT("the synchronous save succeeds"), Save->SaveNow(State->Slot).IsSuccess());
	State->Revision = Save->GetActiveData()->Info.Revision;
	ESaveTest::Step(Save) = TEXT("later");

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the outstanding saves"), [State]()
	{
		return !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestEqual(TEXT("the queued caller was answered once"), State->Answers, 1);
		TestTrue(TEXT("the queued save succeeded"), State->bSucceeded);
		Current->StartNewGame();  // flushes any delayed request that was left behind
		const UESaveGameData* Saved = Current->PeekSlot(State->Slot);
		TestTrue(TEXT("neither older request recaptured the game"), Saved && Saved->Info.Revision == State->Revision);
		TestTrue(TEXT("the queued display name was kept"), Saved && Saved->Info.DisplayName == TEXT("Chapter 3"));
		TestTrue(TEXT("the independent save completed"), Current->DoesSlotExist(State->Other));
		Current->DeleteSlot(State->Slot);
		Current->DeleteSlot(State->Other);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveReentryTest, "UnrealExtendedSave.SynchronousSaveReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveReentryTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	const TGuardValue<bool> EnableMessages(GetMutableDefault<UESaveSettings>()->bBroadcastMessages, true);
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	UEFMessageSubsystem* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save) || !TestNotNull(TEXT("messages exist"), Messages)) return false;
	const FString Slot = ESaveTest::MakeSlotName();
	const FString Nested = ESaveTest::MakeSlotName();
	GetMutableDefault<UESaveSettings>()->AutosaveSlotName = Slot;
	Save->RequestSave(3600.f);
	int32 Calls = 0;
	TOptional<FEFResult> Reentered;
	FEFMessageListenerHandle Listener = Messages->RegisterListener<FESaveMessage>(ESaveMessages::Saving.GetTag(),
		[&](FGameplayTag, const FESaveMessage& Message)
		{
			if (Message.SlotName == Slot && ++Calls == 1)
			{
				Reentered = Save->SaveNow(Nested);
				Save->RequestSave(3600.f);  // a new request merged into the ticker being answered
			}
		});
	TestTrue(TEXT("the outer save completed"), Save->SaveNow(Slot).IsSuccess());
	Listener.Unregister();
	TestTrue(TEXT("nested synchronous capture is blocked"), Reentered.IsSet() && Reentered->HasCode(ESaveResultCodes::Blocked));
	TestFalse(TEXT("no nested file was created"), Save->DoesSlotExist(Nested));
	const FGuid Before = Save->GetActiveData()->Info.Revision;
	Save->StartNewGame();
	const UESaveGameData* Updated = Save->PeekSlot(Slot);
	TestTrue(TEXT("the request made during capture was still pending"), Updated && Updated->Info.Revision != Before);
	TestTrue(TEXT("another save works after the callback"), Save->SaveNow(Nested).IsSuccess());
	Save->DeleteSlot(Slot);
	Save->DeleteSlot(Nested);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveQueueTest, "UnrealExtendedSave.DeleteAndAutosaveWhileSaving",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveQueueTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		FString AutosaveSlot;
		TOptional<FEFResult> Save;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<ESaveTest::FScopedSettings>();
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Slot = ESaveTest::MakeSlotName();
	State->AutosaveSlot = GetDefault<UESaveSettings>()->AutosaveSlotName;

	UESaveSubsystem* Save = State->Game->GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save))
	{
		return false;
	}

	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Save = Result; });
	TestTrue(TEXT("the save runs"), Save->IsBusy());
	TestTrue(TEXT("its slot can be deleted already"), Save->DeleteSlot(State->Slot));
	TestFalse(TEXT("and counts as gone at once"), ESaveTest::IsListed(Save, State->Slot) || Save->DoesSlotExist(State->Slot));
	TestFalse(TEXT("a second delete has nothing to do"), Save->DeleteSlot(State->Slot));
	Save->RequestAutosave();
	Save->RequestAutosave();

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("everything that was asked for"), [State]() { return State->Save.IsSet() && !State->Game->GetSubsystem<UESaveSubsystem>()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("the save was answered"), State->Save->IsSuccess());
		TestFalse(TEXT("and did not bring the slot back"), ESaveTest::IsListed(LatentSave, State->Slot) || LatentSave->DoesSlotExist(State->Slot));
		TestTrue(TEXT("the autosave waited its turn"), LatentSave->DoesSlotExist(State->AutosaveSlot));
		TestEqual(TEXT("two requests made one autosave"), LatentSave->GetActiveData()->Info.SaveSequence, static_cast<int64>(2));
		LatentSave->DeleteSlot(State->AutosaveSlot);
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveAutosaveTargetTest, "UnrealExtendedSave.AutosaveKeepsSlot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveAutosaveTargetTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		UESaveSubsystem* GetSave() const { return Game->GetSubsystem<UESaveSubsystem>(); }

		TSharedPtr<ESaveTest::FScopedSettings> Settings = MakeShared<ESaveTest::FScopedSettings>();
		TSharedPtr<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
		FString Slot = ESaveTest::MakeSlotName();
		FString AutosaveSlot = GetDefault<UESaveSettings>()->AutosaveSlotName;
		TOptional<FEFResult> Saved;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->GetSave();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save)) return false;
	const auto Done = [State]() { return !State->GetSave()->IsBusy(); };

	ESaveTest::Step(Save) = TEXT("first");
	Save->RequestAutosave();
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the autosave of a new game"), Done));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->GetSave();
		TestEqual(TEXT("a game without a slot goes on in its autosave"), Current->GetActiveSlotName(), State->AutosaveSlot);

		ESaveTest::Step(Current) = TEXT("manual");
		Current->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; }, TEXT("Chapter 3"));
		Current->RequestAutosave();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("a save and the autosave behind it"), [State, Done]() { return State->Saved.IsSet() && Done(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->GetSave();
		TestTrue(TEXT("the slot was saved"), State->Saved->IsSuccess());
		TestEqual(TEXT("the autosave was made after it"), Current->GetActiveData()->Info.SlotName, State->AutosaveSlot);
		TestEqual(TEXT("and leaves the player in the slot"), Current->GetActiveSlotName(), State->Slot);

		ESaveTest::Step(Current) = TEXT("requested");
		Current->RequestSave(0.f);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the requested save"), [State, Done]()
	{
		return Done() && State->GetSave()->GetActiveData()->Info.SlotName == State->Slot;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->GetSave();
		TestEqual(TEXT("a requested save goes into the slot"), ESaveTest::ReadStep(Current, State->Slot), FString(TEXT("requested")));
		TestEqual(TEXT("the autosave keeps what it had"), ESaveTest::ReadStep(Current, State->AutosaveSlot), FString(TEXT("manual")));
		TestEqual(TEXT("the slot keeps its own name"), Current->GetActiveData()->Info.DisplayName, FString(TEXT("Chapter 3")));

		// An autosave that is still looking for its files is finished as the game closes, before the requested save.
		const TGuardValue<bool> SaveOnClose(GetMutableDefault<UESaveSettings>()->bSaveWhenGameCloses, true);
		ESaveTest::Step(Current) = TEXT("last");
		Current->RequestSave(3600.f);
		Current->RequestAutosave();
		State->Game.Reset();
		State->Game = MakeShared<EFTest::FScopedGameInstance>();
		TestEqual(TEXT("closing keeps the last progress in the slot"), ESaveTest::ReadStep(State->GetSave(), State->Slot), FString(TEXT("last")));
		TestEqual(TEXT("and in the autosave"), ESaveTest::ReadStep(State->GetSave(), State->AutosaveSlot), FString(TEXT("last")));
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveStateOfTheCallTest, "UnrealExtendedSave.StateOfTheCall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveStateOfTheCallTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		UESaveSubsystem* GetSave() const { return Game.GetSubsystem<UESaveSubsystem>(); }

		/** Changes what the game has, and saves it into the slot. */
		static void SaveStep(const TSharedRef<FState>& State, const TCHAR* Step)
		{
			State->Saved.Reset();
			ESaveTest::Step(State->GetSave()) = Step;
			State->GetSave()->SetSlotExtra(TEXT("Place"), Step);
			State->GetSave()->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
		}

		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		FString Other = ESaveTest::MakeSlotName();
		TArray<uint8> Image = { 1 };
		TOptional<FEFResult> Saved;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->GetSave();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save)) return false;
	const auto Done = [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); };

	// Both files are there, so a save has to look at them before it may write.
	if (!TestTrue(TEXT("the slot has a backup"), Save->SaveNow(State->Slot).IsSuccess() && Save->SaveNow(State->Slot).IsSuccess())) return false;
	Save->SetNextSaveThumbnail(State->Image);
	FState::SaveStep(State, TEXT("door"));
	TestFalse(TEXT("the caller hears later"), State->Saved.IsSet());

	// What the next lines of the game's code do is not in that save, and does not stop it.
	ESaveTest::Step(Save) = TEXT("fight");
	Save->SetSlotExtra(TEXT("Place"), TEXT("fight"));
	const TArray<uint8> Later = { 2 };
	Save->SetNextSaveThumbnail(Later);
	Save->SetSavingBlocked(TEXT("Fight"), true);
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save before the fight"), Done));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->GetSave();
		TestTrue(TEXT("it was asked for before saving was blocked"), State->Saved->IsSuccess());
		TestEqual(TEXT("it has the state of the call"), ESaveTest::ReadStep(Current, State->Slot), FString(TEXT("door")));
		const UESaveGameData* Saved = Current->PeekSlot(State->Slot);
		TestTrue(TEXT("a load menu shows that moment too"), Saved && Saved->Info.Thumbnail == State->Image
			&& Saved->Info.Extra.FindRef(TEXT("Place")) == TEXT("door"));
		TestEqual(TEXT("the rest is for the next save"), Current->GetActiveData()->Info.Extra.FindRef(TEXT("Place")), FString(TEXT("fight")));
		TestTrue(TEXT("a save from now on is blocked"), Current->SaveNow(State->Slot).HasCode(ESaveResultCodes::Blocked));

		// Save Now does not wait until the files were looked at.
		Current->SetSavingBlocked(TEXT("Fight"), false);
		FState::SaveStep(State, TEXT("camp"));
		ESaveTest::Step(Current) = TEXT("bridge");
		TestTrue(TEXT("another slot is saved at once"), Current->SaveNow(State->Other).IsSuccess());
		TestEqual(TEXT("the first one has what it was given"), ESaveTest::ReadStep(Current, State->Slot), FString(TEXT("camp")));
		TestEqual(TEXT("and the other what came after"), ESaveTest::ReadStep(Current, State->Other), FString(TEXT("bridge")));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save in the camp"), Done));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Current = State->GetSave();
		TestTrue(TEXT("its caller was answered"), State->Saved->IsSuccess());

		// Nor does a new game, even if it may not be saved yet.
		FState::SaveStep(State, TEXT("end"));
		Current->SetSavingBlocked(TEXT("Intro"), true);
		Current->StartNewGame();
		TestEqual(TEXT("the old game was saved to its end"), ESaveTest::ReadStep(Current, State->Slot), FString(TEXT("end")));
		TestTrue(TEXT("the new one has no slot"), Current->GetActiveSlotName().IsEmpty());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the last save of the old game"), Done));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("its caller was answered as well"), State->Saved->IsSuccess());
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveInsideCallbackTest, "UnrealExtendedSave.SaveInsideCallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveInsideCallbackTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		UESaveSubsystem* GetSave() const { return Game.GetSubsystem<UESaveSubsystem>(); }

		ESaveTest::FScopedSettings Settings;
		EFTest::FScopedGameInstance Game;
		FString Slot = ESaveTest::MakeSlotName();
		TStrongObjectPtr<UESaveTestObject> Observer;
		TOptional<FEFResult> Saved;
		int32 CapturedInside = INDEX_NONE;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSubsystem* Save = State->GetSave();
	UESaveTestProgress* Progress = Save ? Save->GetSaveObject<UESaveTestProgress>() : nullptr;
	if (!TestNotNull(TEXT("the save object exists"), Progress)) return false;
	State->Observer.Reset(NewObject<UESaveTestObject>());
	Save->RegisterSaveable(State->Observer.Get(), EESaveTarget::Slot);

	// Other objects may not have heard On After Load yet. On Before Save would then write down what they still have from before.
	Progress->AfterLoad = [State]()
	{
		State->GetSave()->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
		State->CapturedInside = State->Observer->BeforeSaveCalls;
	};
	Save->StartNewGame();
	Progress->AfterLoad = nullptr;
	TestEqual(TEXT("nothing is captured inside On After Load"), State->CapturedInside, 0);
	TestTrue(TEXT("the save waits"), Save->IsBusy());
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save"), [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("it was written afterwards"), State->Saved->IsSuccess() && State->GetSave()->DoesSlotExist(State->Slot));
		TestEqual(TEXT("with one capture"), State->Observer->BeforeSaveCalls, 1);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveNowInTheQueueTest, "UnrealExtendedSave.SaveNowInTheQueue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveNowInTheQueueTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		TOptional<FEFResult> Save;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<ESaveTest::FScopedSettings>();
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Slot = ESaveTest::MakeSlotName();
	const FString Deleted = ESaveTest::MakeSlotName();

	UESaveSubsystem* Save = State->Game->GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save))
	{
		return false;
	}

	// Save Now does not wait for its turn. What was asked for before it still gets done, and does not undo it.
	TestTrue(TEXT("a slot is saved"), Save->SaveNow(Deleted).IsSuccess());
	TestTrue(TEXT("and deleted, so the list of slots is being written"), Save->DeleteSlot(Deleted));
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Save = Result; });
	TestTrue(TEXT("the delete of the other slot waits for its save"), Save->DeleteSlot(State->Slot));
	TestTrue(TEXT("that slot is saved at once"), Save->SaveNow(State->Slot).IsSuccess());
	TestTrue(TEXT("and there"), Save->DoesSlotExist(State->Slot));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save before it"), [State]() { return State->Save.IsSet() && !State->Game->GetSubsystem<UESaveSubsystem>()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		TestTrue(TEXT("was answered"), State->Save->IsSuccess());
		TestTrue(TEXT("the slot is still there"), ESaveTest::IsListed(LatentSave, State->Slot) && LatentSave->DoesSlotExist(State->Slot));
		LatentSave->DeleteSlot(State->Slot);
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESavePlayerTest, "UnrealExtendedSave.PlayerActorsAreNotRespawned",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESavePlayerTest::RunTest(const FString& Parameters)
{
	const ESaveTest::FScopedSettings Settings;
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("the test world exists"), World))
	{
		return false;
	}
	World->InitializeActorsForPlay(FURL());
	APlayerController* Player = World->SpawnActor<APlayerController>();
	AESaveTestPawn* Pawn = World->SpawnActor<AESaveTestPawn>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save) || !TestNotNull(TEXT("the player exists"), Player) || !TestNotNull(TEXT("the pawn exists"), Pawn))
	{
		return false;
	}
	Player->Player = NewObject<ULocalPlayer>(GEngine);

	TestTrue(TEXT("a pawn nobody controls is an actor like any other"), Pawn->Saveable->IsRespawnedOnLoad());
	static_cast<AController*>(Player)->SetPawn(Pawn);
	Save->IdentifyPlayer(Player);
	TestTrue(TEXT("the player's pawn is recognized"), Pawn->Saveable->BelongsToPlayer());
	TestFalse(TEXT("and never spawned by a load"), Pawn->Saveable->IsRespawnedOnLoad());
	TestEqual(TEXT("its id is the same in every session"), Pawn->Saveable->GetResolvedSaveId().ToString(), FString(TEXT("Player0:Pawn")));

	Pawn->Health = 25;
	Save->CaptureWorldState();
	const FESaveRecord* Record = Save->GetActiveData()->Records.Find(Pawn->Saveable->GetResolvedSaveId());
	if (TestNotNull(TEXT("the pawn is saved"), Record))
	{
		TestTrue(TEXT("as a player's"), Record->bPlayer && !Record->bSpawned);
	}

	// This world has not begun play, so what waits for the player is applied by hand.
	Pawn->Health = 100;
	Save->RestorePlayer(Player);
	Save->ApplyToComponent(Pawn->Saveable);
	TestEqual(TEXT("its state comes back"), Pawn->Health, 25);
	Pawn->Health = 100;
	Save->ApplyToComponent(Pawn->Saveable);
	TestEqual(TEXT("once"), Pawn->Health, 100);

	Player->Player = nullptr;
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
