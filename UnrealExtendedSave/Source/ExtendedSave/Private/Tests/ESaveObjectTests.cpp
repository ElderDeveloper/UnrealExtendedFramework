// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Check/ESaveCheckTypes.h"
#include "ESaveFile.h"
#include "ESaveSettings.h"
#include "ESaveSubsystem.h"
#include "ESaveTestFixture.h"
#include "ESaveTestTypes.h"
#include "ESaveValueList.h"
#include "ESaveValueType.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CoreDelegates.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveNumericMigrationTest, "UnrealExtendedSave.NumericMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveNumericMigrationTest::RunTest(const FString& Parameters)
{
	UESaveGameData* Data = NewObject<UESaveGameData>();
	const FName Id(TEXT("Inventory"));
	Data->Records.FindOrAdd(Id).Id = Id;
	FESaveTestMigrationFields Original;
	Original.Fraction = 1.25e-12;
	Original.Identifier = MAX_uint64 - 7;
	if (!TestTrue(TEXT("numeric fields are saved"), Data->WriteSavedVariables(Id, Original)))
	{
		return false;
	}

	// A Blueprint migration reads the exact text and puts it back into a slot.
	for (const FName Field : { FName(TEXT("Fraction")), FName(TEXT("Identifier")) })
	{
		FString Text;
		if (!TestTrue(TEXT("the numeric field exports"), Data->GetSavedVariable(Id, Field, Text))
			|| !TestTrue(TEXT("the exported text is stored"), Data->SetSavedVariable(Id, Field, Text)))
		{
			return false;
		}
	}
	TestTrue(TEXT("scientific notation is accepted for integral fields"), Data->SetSavedVariable(Id, TEXT("Score"), TEXT("-2.5E+2")));
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::Slot;
	Seal.Revision = FGuid::NewGuid();
	Seal.TimeUtc = FDateTime::UtcNow();
	TArray<uint8> Bytes = ESaveFile::Pack(*Data);
	ESaveFile::Seal(Bytes, Seal);
	const UESaveGameData* Loaded = ESaveFile::Unpack(Bytes);
	FESaveTestMigrationFields Read;
	if (!TestTrue(TEXT("saved numeric text can be restored into a struct"), Loaded && Loaded->ReadSavedVariables(Id, Read)))
	{
		return false;
	}
	TestTrue(TEXT("the exponent survived"), Read.Fraction == Original.Fraction);
	TestTrue(TEXT("the full unsigned range survived"), Read.Identifier == Original.Identifier);
	TestEqual(TEXT("the exponent is applied before integer conversion"), Read.Score, -250);

	TestTrue(TEXT("negative text replaces the identifier"), Data->SetSavedVariable(Id, TEXT("Identifier"), TEXT("-23")));
	TestTrue(TEXT("oversized text replaces the score"), Data->SetSavedVariable(Id, TEXT("Score"), TEXT("18446744073709551615")));
	TestTrue(TEXT("the converted fields can be read"), Data->ReadSavedVariables(Id, Read));
	TestTrue(TEXT("a negative integer clamps to zero"), Read.Identifier == 0);
	TestEqual(TEXT("an unsigned value clamps to the signed destination"), Read.Score, MAX_int32);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveCollectionMigrationTest, "UnrealExtendedSave.CollectionMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveCollectionMigrationTest::RunTest(const FString& Parameters)
{
	UESaveGameData* Data = NewObject<UESaveGameData>();
	const FName Id(TEXT("Test"));
	FESaveRecord& Record = Data->Records.FindOrAdd(Id);
	Record.Id = Id;
	FESaveTestCollectionFields Original;
	Original.Inventory.Add(256, TEXT("Sword"));
	Original.Inventory.Add(257, TEXT("Shield"));
	Original.Names = { TEXT("one"), TEXT("two") };
	Original.Unlocks.Add(256);
	Original.Unlocks.Add(257);
	Original.Score = 42;
	if (!TestTrue(TEXT("the collections can be written"), Data->WriteSavedVariables(Id, Original))) return false;

	FESaveTestCollectionFields Restored;
	TestTrue(TEXT("valid collections restore"), Data->ReadSavedVariables(Id, Restored));
	TestTrue(TEXT("all items remain distinct"), Restored.Inventory.Num() == 2 && Restored.Inventory.FindRef(256) == TEXT("Sword")
		&& Restored.Inventory.FindRef(257) == TEXT("Shield") && Restored.Names == Original.Names
		&& Restored.Unlocks.Num() == 2 && Restored.Unlocks.Contains(256) && Restored.Unlocks.Contains(257));

	// Both source keys would become 255. Neither value may silently replace the other.
	FESaveTestNarrowFields Narrow;
	Narrow.Inventory.Add(7, TEXT("Keep"));
	Narrow.Unlocks.Add(8);
	AddExpectedMessage(TEXT("Unlocks has distinct set elements that collide"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);
	AddExpectedMessage(TEXT("Inventory has duplicate keys after conversion"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("narrowing keys reports a collision"), Data->ReadSavedVariables(Id, Narrow));
	TestTrue(TEXT("key collisions leave the destination alone"), Narrow.Inventory.Num() == 1 && Narrow.Inventory.FindRef(7) == TEXT("Keep"));
	TestTrue(TEXT("set collisions leave the destination alone"), Narrow.Unlocks.Num() == 1 && Narrow.Unlocks.Contains(8));
	TestEqual(TEXT("the following field still loads"), Narrow.Score, 42);

	const TArray<ESaveValueList::FEntry> Entries = ESaveValueList::GetEntries(Record.Values);
	FMemoryWriter Corrupt(Record.Values, /*bIsPersistent*/ true);
	for (const FString& Name : { FString(TEXT("Inventory")), FString(TEXT("Names")), FString(TEXT("Unlocks")) })
	{
		const ESaveValueList::FEntry* Entry = ESaveValueList::FindEntry(Data->Names, Entries, Name);
		if (!TestNotNull(TEXT("the collection is present"), Entry)) return false;
		Corrupt.Seek(Entry->ValueStart);
		int32 Count = 1;
		Corrupt << Count;
		FString Text;
		TestFalse(TEXT("a short count cannot export a partial collection"), Data->GetSavedVariable(Id, FName(*Name), Text));
	}

	FESaveTestCollectionFields Kept;
	Kept.Inventory.Add(8, TEXT("Keep"));
	Kept.Names.Add(TEXT("Keep"));
	Kept.Unlocks.Add(9);
	AddExpectedMessage(TEXT("has an incomplete or inconsistent collection"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
	TestFalse(TEXT("the field sizes disagree with the counts"), Data->ReadSavedVariables(Id, Kept));
	TestTrue(TEXT("the map stays intact"), Kept.Inventory.Num() == 1 && Kept.Inventory.FindRef(8) == TEXT("Keep"));
	TestTrue(TEXT("the array stays intact"), Kept.Names.Num() == 1 && Kept.Names[0] == TEXT("Keep"));
	TestTrue(TEXT("the set stays intact"), Kept.Unlocks.Num() == 1 && Kept.Unlocks.Contains(9));
	TestEqual(TEXT("the next field remains readable"), Kept.Score, 42);

	UESaveGameData* NumericData = NewObject<UESaveGameData>();
	const FName NumericId(TEXT("Numeric"));
	FESaveRecord& NumericRecord = NumericData->Records.FindOrAdd(NumericId);
	NumericRecord.Id = NumericId;
	FESaveTestNumericCollections Numeric;
	for (int32 Index = 0; Index < 4096; ++Index)
	{
		Numeric.Unlocks.Add(Index);
		Numeric.Counters.Add(Index, MAX_int64 - Index);
	}
	Numeric.Counters.Remove(42); // The writer must skip holes in the map.
	if (!TestTrue(TEXT("large numeric collections can be written"), NumericData->WriteSavedVariables(NumericId, Numeric))) return false;
	TestTrue(TEXT("one field can be replaced before the collections"), NumericData->SetSavedVariable(NumericId, TEXT("Score"), TEXT("84")));
	FESaveTestNumericCollections Loaded;
	Loaded.Unlocks.Init(-1, Numeric.Unlocks.Num());
	TestTrue(TEXT("a partial update keeps both numeric collections"), NumericData->ReadSavedVariables(NumericId, Loaded));
	TestTrue(TEXT("the entire array and the sparse map survive compaction"), Loaded.Score == 84 && Loaded.Unlocks == Numeric.Unlocks
		&& Loaded.Counters.Num() == Numeric.Counters.Num() && !Loaded.Counters.Contains(42)
		&& Loaded.Counters.FindRef(4095) == MAX_int64 - 4095);

	const TArray<ESaveValueList::FEntry> NumericEntries = ESaveValueList::GetEntries(NumericRecord.Values);
	const ESaveValueList::FEntry* Counters = ESaveValueList::FindEntry(NumericData->Names, NumericEntries, TEXT("Counters"));
	constexpr int32 CountBytes = sizeof(int32);
	constexpr int32 PairBytes = sizeof(int32) + sizeof(int64);
	if (!TestNotNull(TEXT("the numeric map is present"), Counters)
		|| !TestTrue(TEXT("the numeric map contains two complete pairs"), Counters->End - Counters->ValueStart >= CountBytes + 2 * PairBytes))
	{
		return false;
	}
	// Make the second key identical to the first without changing the field size.
	uint8* FirstKey = NumericRecord.Values.GetData() + Counters->ValueStart + CountBytes;
	FMemory::Memcpy(FirstKey + PairBytes, FirstKey, sizeof(int32));
	Loaded.Counters.Reset();
	Loaded.Counters.Add(7, 123);
	AddExpectedMessage(TEXT("Counters has duplicate keys"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("the numeric map rejects duplicate keys"), NumericData->ReadSavedVariables(NumericId, Loaded));
	TestTrue(TEXT("the invalid map leaves its destination intact"), Loaded.Counters.Num() == 1 && Loaded.Counters.FindRef(7) == 123);

	Numeric.Unlocks = { 7, 7, 150, 256, 256 };
	Numeric.Counters.Reset();
	TestTrue(TEXT("all numeric fields can be replaced"), NumericData->WriteSavedVariables(NumericId, Numeric));
	FESaveTestNarrowFields Converted;
	TestTrue(TEXT("a saved list may repeat the exact same number"), NumericData->ReadSavedVariables(NumericId, Converted));
	TestTrue(TEXT("only equal sources deduplicate"), Converted.Unlocks.Num() == 3 && Converted.Unlocks.Contains(7)
		&& Converted.Unlocks.Contains(150) && Converted.Unlocks.Contains(255));
	Numeric.Unlocks.Add(257);
	TestTrue(TEXT("the list can be extended"), NumericData->WriteSavedVariables(NumericId, Numeric));
	Converted.Unlocks.Reset();
	Converted.Unlocks.Add(8);
	TestFalse(TEXT("distinct numbers still collide after exact repeats"), NumericData->ReadSavedVariables(NumericId, Converted));
	TestTrue(TEXT("a late collision preserves the old set"), Converted.Unlocks.Num() == 1 && Converted.Unlocks.Contains(8));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveValueBoundsTest, "UnrealExtendedSave.ValueBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveValueBoundsTest::RunTest(const FString& Parameters)
{
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, /*bIsPersistent*/ true);
	int32 Negative = -1;
	Writer << Negative;
	FMemoryReader NamesReader(Bytes, /*bIsPersistent*/ true);
	FESaveNames Names;
	Names.Serialize(NamesReader);
	TestTrue(TEXT("a negative name count is invalid"), NamesReader.IsError());
	FESaveBuild Truncated;
	Truncated.Versions = Bytes;
	FMemoryReader BuildReader(Bytes, /*bIsPersistent*/ true);
	TestTrue(TEXT("a partial version header cannot select a reader policy"), FESaveBuild::Prepare(BuildReader, &Truncated).IsError());

	FString Deep = TEXT("i32");
	for (int32 Index = 0; Index < 100; ++Index)
	{
		Deep = TEXT("list(") + Deep + TEXT(")");
	}
	TestTrue(TEXT("excessive nesting is rejected"), FESaveValueType::Parse(Deep).Kind == FESaveValueType::EKind::Unknown);
	TestTrue(TEXT("a map with no closing delimiter is rejected"), FESaveValueType::Parse(TEXT("map(name,i32")).Kind == FESaveValueType::EKind::Unknown);

	UESaveGameData* Data = NewObject<UESaveGameData>();
	const FName Id(TEXT("Test"));
	FESaveRecord& Record = Data->Records.FindOrAdd(Id);
	Record.Id = Id;
	FESaveTestMigrationFields Fields;
	Fields.Numbers = { 11 };
	Fields.Score = 42;
	if (!TestTrue(TEXT("a migration can write plain data and empty references"), Data->WriteSavedVariables(Id, Fields)))
	{
		return false;
	}
	const TArray<uint8> Original = Record.Values;
	Fields.Other = NewObject<UESaveTestObject>();
	Fields.Score = 9;
	TestFalse(TEXT("a migration cannot attach a live object without a directory"), Data->WriteSavedVariables(Id, Fields));
	TestTrue(TEXT("the failed migration leaves the record unchanged"), Original == Record.Values);

	const TArray<ESaveValueList::FEntry> Entries = ESaveValueList::GetEntries(Record.Values);
	const ESaveValueList::FEntry* Numbers = ESaveValueList::FindEntry(Data->Names, Entries, TEXT("Numbers"));
	if (!TestNotNull(TEXT("the array was written"), Numbers))
	{
		return false;
	}
	// Enough bytes in the entire record, but the field contains only one int32.
	FMemoryWriter Corrupt(Record.Values, /*bIsPersistent*/ true);
	Corrupt.Seek(Numbers->ValueStart);
	int32 Count = 2;
	Corrupt << Count;
	FString Text;
	TestFalse(TEXT("a text read stops at the end of the field"), Data->GetSavedVariable(Id, TEXT("Numbers"), Text));
	AddExpectedMessage(TEXT("Numbers has a damaged element count"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);
	FESaveTestMigrationFields Read;
	Read.Numbers = { 17 };
	TestFalse(TEXT("a typed migration reports the damaged field"), Data->ReadSavedVariables(Id, Read));
	TestTrue(TEXT("the malformed array did not replace the old value"), Read.Numbers.Num() == 1 && Read.Numbers[0] == 17);
	TestEqual(TEXT("the following field still reads independently"), Read.Score, 42);
	Corrupt.Seek(Numbers->ValueStart);
	Count = 0;
	Corrupt << Count;
	TestFalse(TEXT("a short numeric count cannot export an empty array"), Data->GetSavedVariable(Id, TEXT("Numbers"), Text));
	TestFalse(TEXT("the bulk reader also rejects a short count"), Data->ReadSavedVariables(Id, Read));
	TestTrue(TEXT("the short array did not replace the old value"), Read.Numbers.Num() == 1 && Read.Numbers[0] == 17);
	Record.Values = Original;
	Record.Values.Add(0x7f);
	TestFalse(TEXT("a typed read rejects bytes behind the row terminator"), Data->ReadSavedVariables(Id, Read));
	Record.Values.Pop();
	Record.Values.Pop();
	const TArray<uint8> Partial = Record.Values;
	TestFalse(TEXT("a migration cannot append behind a truncated terminator"), Data->SetSavedVariable(Id, TEXT("Score"), TEXT("0")));
	TestTrue(TEXT("failure preserves the original bytes"), Record.Values == Partial);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveRegistrationTest, "UnrealExtendedSave.RegistrationCallbacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveRegistrationTest::RunTest(const FString& Parameters)
{
	const ESaveTest::FScopedSettings Settings;
	EFTest::FScopedGameInstance Game;
	UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("save subsystem"), Save))
	{
		return false;
	}
	UESaveTestObject* Object = NewObject<UESaveTestObject>();
	Save->RegisterSaveable(Object);
	const FESaveReference Reference = Save->MakeReference(Object);
	Object->BeforeSave = [Object, Save]()
	{
		Object->Score = 37;
		Save->CaptureWorldState();
		Save->UnregisterSaveable(Object);
	};
	Save->CaptureWorldState();
	TestEqual(TEXT("an object can unregister during capture without recursive callbacks"), Object->BeforeSaveCalls, 1);
	TestNull(TEXT("it is no longer registered"), Save->FindReferenced(Reference));
	Object->BeforeSave = nullptr;
	Object->Score = 0;
	Save->RegisterSaveable(Object);
	TestEqual(TEXT("unregister kept the value produced by the callback"), Object->Score, 37);
	Object->Score = 55;
	Save->RegisterSaveable(Object);
	TestEqual(TEXT("duplicate registration does not discard unsaved changes"), Object->Score, 55);
	AddExpectedMessage(TEXT("is already registered as ESaveTestObject"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);
	Save->RegisterSaveable(NewObject<UESaveTestObject>());
	TestTrue(TEXT("a duplicate id does not redirect existing references"), Save->FindReferenced(Reference) == Object);
	Save->RegisterSaveable(NewObject<UESaveTestObject>(), EESaveTarget::Profile);
	TestTrue(TEXT("profile registrations share the reference directory"), Save->FindReferenced(Reference) == Object);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveObjectsTest, "UnrealExtendedSave.SaveObjects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveObjectsTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<ESaveTest::FScopedSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		TStrongObjectPtr<UESaveTestObject> Marked;
		FESaveReference ActorReference;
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
	State->Game->GetWorld()->InitializeActorsForPlay(FURL());
	AESaveTestActor* Partner = State->Game->GetWorld()->SpawnActor<AESaveTestActor>();
	if (!TestNotNull(TEXT("the saved actor exists"), Partner))
	{
		return false;
	}
	Partner->Saveable->SaveId = TEXT("Partner");
	State->ActorReference = Save->MakeReference(Partner);
	Progress->Partner = Partner;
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
		State->Game->GetWorld()->InitializeActorsForPlay(FURL());
		AESaveTestActor* OldActor = State->Game->GetWorld()->SpawnActor<AESaveTestActor>();
		if (TestNotNull(TEXT("the previous level has another actor with this id"), OldActor))
		{
			OldActor->Saveable->SaveId = TEXT("Partner");
			TestTrue(TEXT("a reference resolves before loading"), LatentSave->FindReferenced(State->ActorReference) == OldActor);
		}
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::DataOnly, [State](const FEFResult& Result, bool) { State->Load = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Load.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->Game->GetSubsystem<UESaveSubsystem>();
		UESaveTestProgress* Loaded = LatentSave->GetSaveObject<UESaveTestProgress>();
		TestTrue(TEXT("the slot loads"), State->Load->IsSuccess());
		TestNull(TEXT("data-only loads defer object references to actors in the next world"), Loaded->Partner.Get());
		TestNull(TEXT("cached references cannot resolve against the previous world"), LatentSave->FindReferenced(State->ActorReference));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveBackgroundTest, "UnrealExtendedSave.EnterBackground",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveBackgroundTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		ESaveTest::FScopedSettings Settings;
		TGuardValue<bool> ClosingSave{ GetMutableDefault<UESaveSettings>()->bSaveWhenGameCloses, true };
		TGuardValue<FString> ClosingSlot{ GetMutableDefault<UESaveSettings>()->ClosingSlotName, ESaveTest::MakeSlotName() };
		TGuardValue<FString> Profile{ GetMutableDefault<UESaveSettings>()->ProfileSlotName, ESaveTest::MakeSlotName() };
		EFTest::FScopedGameInstance Game;
		FString Played = ESaveTest::MakeSlotName();
		FString Running = ESaveTest::MakeSlotName();
		FString Between = ESaveTest::MakeSlotName();
		FString Behind = ESaveTest::MakeSlotName();
		/** In the order in which they came. */
		TArray<FString> Answers;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UESaveSettings* Config = GetMutableDefault<UESaveSettings>();
	UESaveSubsystem* Save = State->Game.GetSubsystem<UESaveSubsystem>();
	if (!TestNotNull(TEXT("the save subsystem exists"), Save))
	{
		return false;
	}
	const auto EnterBackground = []()
	{
		FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Broadcast();
		FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Broadcast();
	};
	// A variable in the slot's newest file. Not read through the subsystem, which would first finish what is still on its way.
	const auto ReadFile = [](const FString& SlotName, const FName Object, const FName Variable)
	{
		FString Value(TEXT("nothing"));
		int64 Newest = 0;
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			const FString FileName = ESaveTest::GetFileName(SlotName, Copy);
			const int32 User = GetDefault<UESaveSettings>()->UserIndex;
			TArray<uint8> Bytes;
			const UESaveGameData* Data = UGameplayStatics::DoesSaveGameExist(FileName, User) && UGameplayStatics::LoadDataFromSlot(Bytes, FileName, User)
				? ESaveFile::Unpack(Bytes) : nullptr;
			if (Data && Data->Info.SaveSequence > Newest)
			{
				Newest = Data->Info.SaveSequence;
				Data->GetSavedVariable(Object, Variable, Value);
			}
		}
		return Value;
	};
	const auto InFile = [ReadFile](const FString& SlotName)
	{
		return ReadFile(SlotName, UESaveGameData::GetSaveObjectId(UESaveTestProgress::StaticClass()), TEXT("Step"));
	};
	const auto UnlocksInFile = [ReadFile]()
	{
		return ReadFile(GetDefault<UESaveSettings>()->ProfileSlotName, UESaveGameData::GetSaveObjectId(UESaveTestUnlocks::StaticClass(), EESaveTarget::Profile), TEXT("Unlocks"));
	};
	const auto Answer = [State](const TCHAR* Request)
	{
		return [State, Request](const FEFResult& Result) { State->Answers.Add(FString(Request) + (Result.IsSuccess() ? TEXT(" ok") : TEXT(" failed"))); };
	};

	ESaveTest::Step(Save) = TEXT("in the menu");
	EnterBackground();
	TestEqual(TEXT("before there is a game, it would be written over the player's"), InFile(Config->ClosingSlotName), TEXT("nothing"));

	// What the game has asked for.
	Config->bSaveWhenGameCloses = false;
	TestTrue(TEXT("a slot is being played"), Save->SaveNow(State->Played).IsSuccess());
	ESaveTest::Step(Save) = TEXT("checkpoint");
	Save->RequestSave(3600.f);
	Save->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
	EnterBackground();
	TestEqual(TEXT("a requested save does not wait for its time"), InFile(State->Played), TEXT("checkpoint"));
	TestTrue(TEXT("nor does the profile"), UnlocksInFile().Contains(TEXT("Hat")));
	ESaveTest::Step(Save) = TEXT("not asked for");
	EnterBackground();
	TestEqual(TEXT("the request is done with"), InFile(State->Played), TEXT("checkpoint"));
	TestEqual(TEXT("without the setting nothing else is saved"), InFile(Config->ClosingSlotName), TEXT("nothing"));
	UESaveTestObject* Object = NewObject<UESaveTestObject>(Save);
	Save->RegisterSaveable(Object);
	Object->BeforeSave = [Save]() { Save->RequestSave(3600.f); };
	Save->RequestSave(3600.f);
	EnterBackground();
	Object->BeforeSave = nullptr;
	Save->UnregisterSaveable(Object);
	ESaveTest::Step(Save) = TEXT("asked for again");
	EnterBackground();
	TestEqual(TEXT("a request that comes during the save is another one"), InFile(State->Played), TEXT("asked for again"));

	// Save When Game Closes. The game may go on after this, and then does so in its own slot.
	Config->bSaveWhenGameCloses = true;
	ESaveTest::Step(Save) = TEXT("further on");
	EnterBackground();
	TestEqual(TEXT("the closing slot has the game as it is"), InFile(Config->ClosingSlotName), TEXT("further on"));
	TestEqual(TEXT("the slot being played is left alone"), InFile(State->Played), TEXT("asked for again"));
	TestEqual(TEXT("it is still the one"), Save->GetActiveSlotName(), State->Played);
	Save->RequestSave(3600.f);
	EnterBackground();
	TestEqual(TEXT("so the next request goes there"), InFile(State->Played), TEXT("further on"));

	ESaveTest::Step(Save) = TEXT("in a fight");
	Save->SetSavingBlocked(TEXT("Fight"), true);
	Save->RequestSave(3600.f);
	EnterBackground();
	TestEqual(TEXT("nothing is saved while saving is blocked"), InFile(State->Played) + TEXT(", ") + InFile(Config->ClosingSlotName), TEXT("further on, further on"));
	Save->SetSavingBlocked(TEXT("Fight"), false);
	EnterBackground();
	TestEqual(TEXT("the request has waited for that"), InFile(State->Played), TEXT("in a fight"));

	Config->bSaveWhenGameCloses = false;
	ESaveTest::Step(Save) = TEXT("on its way");
	Save->RequestSave(3600.f);
	Save->SaveSlot(State->Running, Answer(TEXT("running")));
	EnterBackground();
	TestEqual(TEXT("a save that has begun gets to the disk"), InFile(State->Running), TEXT("on its way"));
	TestEqual(TEXT("and does not name the slot that is saved after it"), Save->GetActiveData()->Info.DisplayName, State->Played);

	// Behind it stands a load. What was asked for before that is about this game, and the rest keeps its turn.
	Config->bSaveWhenGameCloses = true;
	ESaveTest::Step(Save) = TEXT("before the load");
	Save->SaveSlot(State->Played, Answer(TEXT("played")));
	Save->SaveSlot(State->Between, Answer(TEXT("between")));
	Save->SaveSlot(State->Played, Answer(TEXT("again")));
	Save->LoadSlot(State->Running, EESaveLoadMode::DataOnly, [Done = Answer(TEXT("load"))](const FEFResult& Result, bool) { Done(Result); });
	Save->SaveSlot(State->Behind, Answer(TEXT("behind")));
	Save->SetSavingBlocked(TEXT("Fight"), true);
	EnterBackground();
	TestEqual(TEXT("a block does not make a waiting save fail"), State->Answers.Num(), 0);
	Save->SetSavingBlocked(TEXT("Fight"), false);
	EnterBackground();
	TestEqual(TEXT("the saves before the load do not wait"), InFile(State->Played) + TEXT(", ") + InFile(State->Between), TEXT("before the load, before the load"));
	TestEqual(TEXT("and the last one has the slot to play on in"), Save->GetActiveSlotName(), State->Played);
	TestEqual(TEXT("the one behind it is about another game"), InFile(State->Behind), TEXT("nothing"));
	TestEqual(TEXT("and so is the closing save"), InFile(Config->ClosingSlotName), TEXT("in a fight"));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("everything that was asked for"), [State]()
	{
		return State->Answers.Num() >= 6 && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, InFile, EnterBackground, Answer]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestEqual(TEXT("each request is answered once"), FString::Join(State->Answers, TEXT(", ")), TEXT("played ok, between ok, again ok, running ok, load ok, behind ok"));
		TestEqual(TEXT("the load was not given up"), ESaveTest::Step(Current), TEXT("on its way"));
		TestEqual(TEXT("nor was the save behind it"), InFile(State->Behind), TEXT("on its way"));

		// The player gives up on this attempt and loads the slot that it was saved in.
		ESaveTest::Step(Current) = TEXT("given up");
		Current->RequestSave(3600.f);
		Current->LoadSlot(State->Behind, EESaveLoadMode::DataOnly, [Done = Answer(TEXT("second load"))](const FEFResult& Result, bool) { Done(Result); });
		EnterBackground();
		TestEqual(TEXT("what is being loaded is not written over"), InFile(State->Behind), TEXT("on its way"));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the second load"), [State]()
	{
		return State->Answers.Num() >= 7 && !State->Game.GetSubsystem<UESaveSubsystem>()->IsBusy();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, UnlocksInFile, EnterBackground]()
	{
		UESaveSubsystem* Current = State->Game.GetSubsystem<UESaveSubsystem>();
		TestEqual(TEXT("and then played"), ESaveTest::Step(Current), TEXT("on its way"));

		GetMutableDefault<UESaveSettings>()->bSaveWhenGameCloses = false;
		Current->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Coat"));
		Current->SaveProfile();
		EnterBackground();
		TestTrue(TEXT("a write that is under way gets there"), UnlocksInFile().Contains(TEXT("Coat")));
		{
			// The system ends the app there, and the player starts it again.
			EFTest::FScopedGameInstance Restarted;
			UESaveSubsystem* Next = Restarted.GetSubsystem<UESaveSubsystem>();
			TestTrue(TEXT("the next start has the profile"), Next->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Contains(TEXT("Coat")));
			TestTrue(TEXT("and every slot"), ESaveTest::IsListed(Next, State->Played) && ESaveTest::IsListed(Next, State->Running)
				&& ESaveTest::IsListed(Next, State->Behind) && ESaveTest::IsListed(Next, GetDefault<UESaveSettings>()->ClosingSlotName));
		}

		for (const FString& SlotName : { State->Played, State->Running, State->Between, State->Behind, GetDefault<UESaveSettings>()->ClosingSlotName })
		{
			Current->DeleteSlot(SlotName);
		}
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
